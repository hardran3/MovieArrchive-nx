#include "media/cover_cache.hpp"

#include <curl/curl.h>

#include <chrono>
#include <cstdio>
#include <sys/stat.h>
#include <thread>

#include "core/library_model.hpp"
#include "core/log.hpp"
#include "media/cover_texture.hpp"
#include <exception>

namespace moviearchive {
namespace {

const char* kUserAgent = "MovieArchive/0.1 (Nintendo Switch homebrew)";
const long kMaxBytes = 8L * 1024L * 1024L;

// Creates every level of the path, so sdmc:/switch/MovieArchive/covers works
// on a fresh SD card.
void makeDirectories(const std::string& path)
{
    std::string current;
    size_t start = 0;
    while (start <= path.size()) {
        const size_t slash = path.find('/', start);
        const std::string part = path.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
        if (!part.empty()) {
            current += part;
            mkdir(current.c_str(), 0777);
        }
        if (slash == std::string::npos)
            break;
        current += "/";
        start = slash + 1;
    }
}

size_t writeToFile(void* data, size_t size, size_t count, void* stream)
{
    return std::fwrite(data, size, count, static_cast<FILE*>(stream));
}

bool fileExists(const std::string& path)
{
    struct stat info;
    return stat(path.c_str(), &info) == 0 && info.st_size > 0;
}

}  // namespace

CoverCache& CoverCache::instance()
{
    static CoverCache cache;
    return cache;
}

CoverCache::~CoverCache()
{
    running_ = false;
    if (worker_.joinable())
        worker_.join();
}

void CoverCache::configure(const std::string& directory)
{
    std::lock_guard<std::mutex> lock(mutex_);
    directory_ = directory;
    makeDirectories(directory_);
}

size_t CoverCache::pending() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return queue_.size() + waiters_.size();
}

std::string CoverCache::cachedPath(const std::string& url)
{
    if (url.empty())
        return {};

    std::string directory;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto known = done_.find(url);
        if (known != done_.end())
            return known->second;
        directory = directory_;
    }

    const std::string path = directory + "/" + coverCacheFileName(normalizedCoverUrl(url));
    if (!fileExists(path))
        return {};

    std::lock_guard<std::mutex> lock(mutex_);
    done_[url] = path;
    return path;
}

void CoverCache::setDownloader(Downloader downloader)
{
    std::lock_guard<std::mutex> lock(mutex_);
    downloader_ = std::move(downloader);
}

void CoverCache::request(const std::string& url, ReadyCallback onReady)
{
    if (url.empty()) {
        onReady({});
        return;
    }
    if (!cachedPath(url).empty()) {
        onReady(cachedPath(url));
        return;
    }

    bool startWorkerNow = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_.load())
            return;
        waiters_[url].push_back(std::move(onReady));
        if (queued_.insert(url).second)
            queue_.push_back(url);
        if (!running_.load() && !starting_.load()) {
            starting_ = true;
            startWorkerNow = true;
        }
    }
    if (startWorkerNow)
        startWorker();
}

void CoverCache::startWorker()
{
    MA_STEP("cover: start worker thread");

    // The last worker returned when the queue ran empty, but its std::thread is
    // still joinable. Overwriting it would call std::terminate ("no active
    // exception"), which is the crash seen when scrolling to new rows.
    if (worker_.joinable()) {
        worker_.join();
        MA_LOG("cover: previous worker joined");
    }

    workerDone_ = false;
    running_ = true;
    starting_ = false;

    try {
        worker_ = std::thread([this]() { workerLoop(); });
    } catch (const std::exception& error) {
        MA_LOG("cover: cannot start the worker thread: %s", error.what());
        running_ = false;
        workerDone_ = true;
    }
}

void CoverCache::workerLoop()
{
    MA_STEP("cover: worker start");
    curl_global_init(CURL_GLOBAL_DEFAULT);
    MA_LOG("cover: worker started");

    for (;;) {
        std::string url;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!running_.load() || queue_.empty()) {
                running_ = false;
                workerDone_ = true;
                return;
            }
            url = queue_.front();
            queue_.pop_front();
        }

        std::string directory;
        Downloader downloader;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            directory = directory_;
            downloader = downloader_;
        }
        makeDirectories(directory);

        const std::string path = directory + "/" + coverCacheFileName(normalizedCoverUrl(url));
        MA_STEP("cover: download");
        bool ok = false;
        try {
            if (fileExists(path))
                ok = true;
            else if (downloader)
                ok = downloader(url, path);
            else
                ok = defaultDownload(url, path);
        } catch (const std::exception& error) {
            MA_LOG("cover: exception: %s", error.what());
            ok = false;
        }

        std::vector<ReadyCallback> callbacks;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const auto it = waiters_.find(url);
            if (it != waiters_.end()) {
                callbacks = std::move(it->second);
                waiters_.erase(it);
            }
            queued_.erase(url);
            if (ok)
                done_[url] = path;
        }

        if (!running_.load()) {
            workerDone_ = true;
            return;
        }

        MA_LOG("cover: done ok=%d", ok ? 1 : 0);

        const std::string result = ok ? path : std::string();
        for (auto& callback : callbacks) {
            if (callback)
                callback(result);
        }
    }
}

namespace {

// Used when the file service refuses the rename: the bytes go straight into the
// final file, so the cover is not fetched again.
bool copyIntoPlace(const std::string& from, const std::string& to)
{
    std::FILE* source = std::fopen(from.c_str(), "rb");
    if (source == nullptr)
        return false;
    std::FILE* target = std::fopen(to.c_str(), "wb");
    if (target == nullptr) {
        std::fclose(source);
        return false;
    }

    char buffer[8192];
    size_t read = 0;
    bool ok = true;
    while ((read = std::fread(buffer, 1, sizeof(buffer), source)) > 0) {
        if (std::fwrite(buffer, 1, read, target) != read) {
            ok = false;
            break;
        }
    }
    if (ok && std::fflush(target) != 0)
        ok = false;
    std::fclose(source);
    std::fclose(target);
    if (!ok)
        std::remove(to.c_str());
    return ok;
}

// One GET, written to a file. The fallback below calls it twice.
bool downloadToFile(const std::string& url, const std::string& localPath)
{
    CURL* curl = curl_easy_init();
    if (curl == nullptr)
        return false;

    const std::string tempPath = localPath + ".part";
    FILE* file = std::fopen(tempPath.c_str(), "wb");
    if (file == nullptr) {
        curl_easy_cleanup(curl);
        return false;
    }

    const std::string target = normalizedCoverUrl(url);
    curl_easy_setopt(curl, CURLOPT_URL, target.c_str());
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, kUserAgent);
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXFILESIZE, kMaxBytes);
    curl_easy_setopt(curl, CURLOPT_CAINFO, "romfs:/cacert.pem");
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeToFile);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, file);

    const CURLcode code = curl_easy_perform(curl);
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    std::fclose(file);
    curl_easy_cleanup(curl);

    if (code != CURLE_OK || status < 200 || status >= 300) {
        MA_LOG("cover: failed code=%d status=%ld url=%s", static_cast<int>(code), status, target.c_str());
        std::remove(tempPath.c_str());
        return false;
    }
    // The console refuses a rename onto a file that is already there, so the old
    // cover goes first. A refused rename still gets the bytes into place.
    std::remove(localPath.c_str());
    if (std::rename(tempPath.c_str(), localPath.c_str()) != 0 && !copyIntoPlace(tempPath, localPath)) {
        MA_LOG("cover: cannot save url=%s", target.c_str());
        std::remove(tempPath.c_str());
        return false;
    }
    std::remove(tempPath.c_str());
    MA_LOG("cover: saved %s", localPath.c_str());

    // Make the small copy now, on this worker thread, so the grid never has to
    // decode the big picture when the cover scrolls in.
    covertexture::ensureSmall(localPath);
    return true;
}

}  // namespace

bool CoverCache::defaultDownload(const std::string& url, const std::string& localPath)
{
    if (downloadToFile(url, localPath))
        return true;

    // YouTube does not keep a maxres picture for every video, but the hq one is
    // always there, so the note still gets a cover.
    const std::string marker = "/maxresdefault.jpg";
    const size_t at = url.find(marker);
    if (at == std::string::npos || url.find("img.youtube.com/") == std::string::npos)
        return false;

    const std::string smaller = url.substr(0, at) + "/hqdefault.jpg";
    MA_LOG("cover: no maxres picture, trying %s", smaller.c_str());
    return downloadToFile(smaller, localPath);
}

void CoverCache::clear()
{
    std::lock_guard<std::mutex> lock(mutex_);
    done_.clear();
}

void CoverCache::stop()
{
    stopping_ = true;
    running_ = false;

    if (!worker_.joinable())
        return;

    for (int i = 0; i < 20 && !workerDone_.load(); i++)
        std::this_thread::sleep_for(std::chrono::milliseconds(50));

    if (workerDone_.load()) {
        worker_.join();
        MA_LOG("cover: worker stopped");
    } else {
        // detach() does not work on this platform: libnx has no implementation
        // for it, so std::thread throws "Function not implemented". Move the
        // thread to the heap instead: it is never joined or destroyed, so it
        // keeps running until the app closes.
        new std::thread(std::move(worker_));
        MA_LOG("cover: worker still downloading, left running");
    }
}

}  // namespace moviearchive
