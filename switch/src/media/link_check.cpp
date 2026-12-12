#include "media/link_check.hpp"

#include <curl/curl.h>

#include <chrono>

#include "core/log.hpp"
#include "youtube/resolve.hpp"

namespace moviearchive::linkcheck {
namespace {

// Enough to prove the server holds the file without moving a megabyte.
constexpr long kProbeBytes = 64 * 1024;
constexpr const char* kCaBundle = "romfs:/cacert.pem";
constexpr const char* kDefaultUserAgent = "MovieArchive/0.1 (Nintendo Switch homebrew)";
constexpr long kConnectTimeoutSeconds = 8;
constexpr long kTotalTimeoutSeconds = 12;

size_t countBytes(char* data, size_t size, size_t count, void* userdata)
{
    (void)data;
    auto* total = static_cast<long*>(userdata);
    *total += static_cast<long>(size * count);
    return size * count;
}

int shouldStop(void* userdata, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
    const auto* cancel = static_cast<const std::atomic<bool>*>(userdata);
    return cancel != nullptr && cancel->load() ? 1 : 0;
}

// Asks for the first bytes. A 200 or 206 with bytes means the link is alive.
bool probe(const std::string& url, const std::string& userAgent, const std::string& referer,
    const std::atomic<bool>* cancel, std::string& reason, long& statusOut, long& bytesOut,
    double& msOut)
{
    bytesOut = 0;
    statusOut = 0;

    CURL* curl = curl_easy_init();
    if (curl == nullptr) {
        reason = "Cannot start the check";
        return false;
    }

    const double startedAt = nowMs();
    const std::string range = "0-" + std::to_string(kProbeBytes - 1);
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 8L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, kConnectTimeoutSeconds);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, kTotalTimeoutSeconds);
    curl_easy_setopt(curl, CURLOPT_CAINFO, kCaBundle);
    curl_easy_setopt(curl, CURLOPT_RANGE, range.c_str());
    curl_easy_setopt(curl, CURLOPT_USERAGENT,
        userAgent.empty() ? kDefaultUserAgent : userAgent.c_str());
    if (!referer.empty())
        curl_easy_setopt(curl, CURLOPT_REFERER, referer.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, countBytes);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &bytesOut);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, shouldStop);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, cancel);

    const CURLcode code = curl_easy_perform(curl);
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &statusOut);
    curl_easy_cleanup(curl);
    msOut = nowMs() - startedAt;

    if (cancel != nullptr && cancel->load()) {
        reason = "The check stopped";
        return false;
    }
    if (code != CURLE_OK) {
        reason = std::string("The server did not answer: ") + curl_easy_strerror(code);
        return false;
    }
    if (statusOut != 200 && statusOut != 206) {
        reason = "The server refused the file (http " + std::to_string(statusOut) + ")";
        return false;
    }
    if (bytesOut <= 0) {
        reason = "The server sent no data";
        return false;
    }
    return true;
}

}  // namespace

double nowMs()
{
    return std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

Result check(const Movie& movie, const std::atomic<bool>* cancel)
{
    Result result;
    result.status = "Checking the link";

    std::string url;
    std::string userAgent;
    std::string referer;

    if (movie.isYouTube) {
        if (movie.youtubeId.empty()) {
            result.status = "This note links a YouTube page, but the video id is missing";
            return result;
        }
        const youtube::Stream stream = youtube::resolve(movie.youtubeId, cancel);
        if (cancel != nullptr && cancel->load())
            return result;
        if (stream.url.empty()) {
            result.status = stream.error.empty() ? "YouTube sent no playable stream" : stream.error;
            MA_LOG("check: '%s': %s", movie.title.c_str(), result.status.c_str());
            return result;
        }
        url = stream.url;
        userAgent = stream.userAgent;
        referer = youtube::watchUrl(movie.youtubeId);
        result.preload.url = stream.url;
        result.preload.audioUrl = stream.audioUrl;
        result.preload.userAgent = stream.userAgent;
        result.preload.referer = referer;
        result.preload.quality = stream.quality;
    } else if (!movie.videoUrl.empty()) {
        url = movie.videoUrl;
        result.preload.url = movie.videoUrl;
    } else {
        result.status = "This note has no video link";
        return result;
    }

    std::string reason;
    long status = 0;
    long bytes = 0;
    double ms = 0.0;
    if (!probe(url, userAgent, referer, cancel, reason, status, bytes, ms)) {
        result.status = reason;
        MA_LOG("check: '%s': %s (http %ld)", movie.title.c_str(), reason.c_str(), status);
        return result;
    }

    result.ok = true;
    result.preload.takenAtMs = nowMs();
    result.status = result.preload.quality.empty()
        ? "Ready"
        : "Ready (" + result.preload.quality + ")";
    MA_LOG("check: '%s': %s in %.0f ms (%ld bytes, http %ld)", movie.title.c_str(),
        result.status.c_str(), ms, bytes, status);
    return result;
}

}  // namespace moviearchive::linkcheck
