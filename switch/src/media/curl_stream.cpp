#include "media/curl_stream.hpp"

#include <curl/curl.h>
#include <mpv/client.h>
#include <mpv/stream_cb.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

#include "core/log.hpp"

namespace moviearchive::httpstream {
namespace {

constexpr const char* kCaBundle = "romfs:/cacert.pem";
constexpr const char* kUserAgent = "MovieArchive/0.1 (Nintendo Switch homebrew)";

// One request asks for this much. Small pieces keep the server happy, and they
// are what the YouTube video servers send anyway (about 2.7 MB at a time).
constexpr int64_t kChunkBytes = 1024 * 1024;
// The downloaded part stays in memory. Everything is in RAM: no video data is
// written to the SD card.
constexpr int64_t kWindowBytes = 32 * 1024 * 1024;
constexpr int64_t kKeepBytes = 16 * 1024 * 1024;
// A video server sometimes closes a piece before its range is done. That is not
// the end of the file: the rest is asked for again, up to this many times.
constexpr int kMaxRetries = 6;

double nowMs()
{
    return std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

// The downloaded bytes live in one fixed block, allocated once when the stream
// opens. A trim moves an index and not the bytes, so the reader thread never
// copies megabytes, and the block never grows.
struct ByteRing {
    std::vector<char> buf;
    size_t head = 0;   // where the first byte sits in buf
    size_t used = 0;   // bytes held
    int64_t base = 0;  // file offset of the first byte held

    void reserve(size_t bytes)
    {
        buf.assign(bytes, 0);
        head = 0;
        used = 0;
        base = 0;
    }

    size_t size() const { return used; }
    bool empty() const { return used == 0; }
    size_t room() const { return buf.size() - used; }
    int64_t begin() const { return base; }
    int64_t end() const { return base + static_cast<int64_t>(used); }

    // Adds what fits and says how much it took.
    size_t append(const char* data, size_t n)
    {
        if (buf.empty())
            return 0;
        n = std::min(n, room());
        const size_t tail = (head + used) % buf.size();
        const size_t first = std::min(n, buf.size() - tail);
        std::memcpy(buf.data() + tail, data, first);
        if (n > first)
            std::memcpy(buf.data(), data + first, n - first);
        used += n;
        return n;
    }

    // Copies n bytes that start at file offset pos. The caller makes sure that
    // they are all there.
    size_t copyFrom(int64_t pos, char* out, size_t n) const
    {
        if (buf.empty() || pos < base)
            return 0;
        const size_t index = (head + static_cast<size_t>(pos - base)) % buf.size();
        const size_t first = std::min(n, buf.size() - index);
        std::memcpy(out, buf.data() + index, first);
        if (n > first)
            std::memcpy(out + first, buf.data(), n - first);
        return n;
    }

    void dropFront(size_t n)
    {
        n = std::min(n, used);
        head = (head + n) % (buf.empty() ? 1 : buf.size());
        used -= n;
        base += static_cast<int64_t>(n);
    }

    void clear(int64_t newBase)
    {
        head = 0;
        used = 0;
        base = newBase;
    }

    // Drops everything above fileEnd, for a request that must be undone.
    void truncateTo(int64_t fileEnd)
    {
        if (fileEnd >= end())
            return;
        if (fileEnd <= base) {
            used = 0;
            return;
        }
        used = static_cast<size_t>(fileEnd - base);
    }
};

struct Stream {
    CURL* easy = nullptr;
    CURLM* multi = nullptr;
    std::string url;
    std::string userAgent;
    std::string referer;
    std::string range;

    // The YouTube video servers answer every request with a 302 that points to
    // the machine that holds the data. That machine is learned once from the
    // first piece, so the other pieces skip the redirect.
    std::string target;
    bool usedTarget = false;
    int targetFailures = 0;

    int64_t windowEndAtRequest = 0;  // window end when the request started

    // The downloaded bytes, from window.begin() to window.end().
    ByteRing window;
    int64_t readPos = 0;

    int64_t totalBytes = -1;  // from Content-Range, -1 when unknown
    int64_t knownSize = -1;   // the same, kept across requests
    int64_t chunkRead = 0;    // bytes of the request in flight

    bool needsNext = false;  // the server ended a piece before the file did
    bool finished = false;   // nothing more will come
    bool failed = false;

    int retries = 0;  // pieces that were cut short and asked for again

    bool loggedError = false;
    bool loggedRequest = false;
    bool loggedResponse = false;
    int chunks = 0;
    int seeks = 0;
    double startMs = 0.0;
};

// Headers for the next streams. Guarded: the player sets them from its own
// thread, the stream opens on mpv's.
std::mutex gHeaderMutex;
std::string gUserAgent = kUserAgent;
std::string gReferer;

// Reads the full size out of "Content-Range: bytes 0-1048575/379015655".
size_t headerCallback(char* data, size_t size, size_t count, void* userdata)
{
    auto* stream = static_cast<Stream*>(userdata);
    const size_t bytes = size * count;
    const std::string line(data, bytes);
    const size_t at = line.find("Content-Range:");
    if (at != std::string::npos) {
        const size_t slash = line.find('/', at);
        if (slash != std::string::npos) {
            const size_t end = line.find_first_not_of("0123456789", slash + 1);
            const std::string total = line.substr(slash + 1, end - slash - 1);
            if (!total.empty()) {
                stream->totalBytes = std::stoll(total);
                stream->knownSize = stream->totalBytes;
            }
        }
    }
    return bytes;
}

size_t writeCallback(char* data, size_t size, size_t count, void* userdata)
{
    auto* stream = static_cast<Stream*>(userdata);
    const size_t bytes = size * count;
    // The block is fixed: if it is full the piece ends here and the rest is
    // asked for again, the same as a piece the server cuts short.
    const size_t taken = stream->window.append(data, bytes);
    stream->chunkRead += static_cast<int64_t>(taken);
    return taken;
}

// Logs the request headers once for each transfer, and the first line of the
// answer, so a refusal can be read from the log without a guess.
int debugCallback(CURL* handle, curl_infotype type, char* data, size_t size, void* userdata)
{
    (void)handle;
    auto* stream = static_cast<Stream*>(userdata);
    if (stream == nullptr)
        return 0;

    const std::string text(data, size);
    if (type == CURLINFO_HEADER_OUT && !stream->loggedRequest) {
        stream->loggedRequest = true;
        std::string picked;
        for (const char* key : { "Host:", "Range:", "User-Agent:", "Referer:", "Accept:" }) {
            const size_t at = text.find(key);
            if (at == std::string::npos)
                continue;
            size_t end = text.find("\r\n", at);
            if (end == std::string::npos)
                end = text.size();
            picked += text.substr(at, end - at) + " | ";
        }
        MA_LOG("stream: request %s", picked.c_str());
    } else if (type == CURLINFO_HEADER_IN && !stream->loggedResponse) {
        stream->loggedResponse = true;
        const size_t end = text.find("\r\n");
        MA_LOG("stream: answer %s",
            text.substr(0, end == std::string::npos ? text.size() : end).c_str());
    }
    return 0;
}

void configure(CURL* easy, const Stream& stream)
{
    curl_easy_setopt(easy, CURLOPT_URL, stream.url.c_str());
    curl_easy_setopt(easy, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(easy, CURLOPT_MAXREDIRS, 8L);
    curl_easy_setopt(easy, CURLOPT_CONNECTTIMEOUT, 20L);
    curl_easy_setopt(easy, CURLOPT_USERAGENT,
        stream.userAgent.empty() ? kUserAgent : stream.userAgent.c_str());
    if (!stream.referer.empty())
        curl_easy_setopt(easy, CURLOPT_REFERER, stream.referer.c_str());
    curl_easy_setopt(easy, CURLOPT_CAINFO, kCaBundle);
    // No FAILONERROR: a refusal carries a reason in its body, and the status
    // code is checked after the transfer instead.
    curl_easy_setopt(easy, CURLOPT_VERBOSE, 1L);
    curl_easy_setopt(easy, CURLOPT_DEBUGFUNCTION, debugCallback);
    curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, writeCallback);
    curl_easy_setopt(easy, CURLOPT_HEADERFUNCTION, headerCallback);
}

// Starts a request for the piece at "offset". The curl handle is kept between
// pieces, so the connection and its TLS session are reused: a new handshake for
// every piece is slow on the Switch.
bool startRequest(Stream* stream, int64_t offset)
{
    if (stream->easy == nullptr) {
        stream->easy = curl_easy_init();
        if (stream->easy == nullptr)
            return false;
        configure(stream->easy, *stream);
        curl_easy_setopt(stream->easy, CURLOPT_WRITEDATA, stream);
        curl_easy_setopt(stream->easy, CURLOPT_HEADERDATA, stream);
        curl_easy_setopt(stream->easy, CURLOPT_DEBUGDATA, stream);
    } else {
        curl_multi_remove_handle(stream->multi, stream->easy);
    }

    // A closed range is always sent, from offset 0 too: the YouTube video
    // servers refuse a plain GET with 403 and cut a long range off.
    stream->range = std::to_string(offset) + "-" + std::to_string(offset + kChunkBytes - 1);
    curl_easy_setopt(stream->easy, CURLOPT_RANGE, stream->range.c_str());

    // Ask the address learned from the last redirect, when there is one.
    stream->usedTarget = !stream->target.empty();
    curl_easy_setopt(stream->easy, CURLOPT_URL,
        stream->usedTarget ? stream->target.c_str() : stream->url.c_str());
    stream->windowEndAtRequest = stream->window.end();

    stream->chunkRead = 0;
    stream->totalBytes = -1;
    stream->needsNext = false;
    stream->loggedError = false;
    stream->loggedRequest = false;
    stream->loggedResponse = false;
    stream->startMs = nowMs();

    curl_multi_add_handle(stream->multi, stream->easy);
    return true;
}

void dropOldBytes(Stream* stream)
{
    const int64_t size = static_cast<int64_t>(stream->window.size());
    if (size <= kWindowBytes)
        return;

    int64_t drop = size - kKeepBytes;
    // Never drop what the reader has not passed yet.
    const int64_t unread = stream->readPos - stream->window.begin();
    if (drop > unread)
        drop = unread;
    if (drop <= 0)
        return;

    stream->window.dropFront(static_cast<size_t>(drop));
}

void pump(Stream* stream);

// Runs transfers until at least "minimum" bytes are buffered, or the data ends.
// Used once, right after the stream opens, so mpv finds the size and the first
// bytes at once instead of asking for them piece by piece.
void waitForData(Stream* stream, size_t minimum, double timeoutMs)
{
    const double until = nowMs() + timeoutMs;
    while (static_cast<size_t>(stream->window.size()) < minimum && !stream->failed
        && !stream->finished) {
        if (stream->needsNext) {
            stream->needsNext = false;
            const int64_t next = stream->window.end();
            if (!startRequest(stream, next)) {
                stream->failed = true;
                stream->finished = true;
                return;
            }
        }
        pump(stream);
        if (nowMs() > until)
            return;
        if (static_cast<size_t>(stream->window.size()) < minimum)
            curl_multi_poll(stream->multi, nullptr, 0, 50, nullptr);
    }
}

// Runs the transfer that is in flight and records how it ended.
void pump(Stream* stream)
{
    int stillRunning = 0;
    curl_multi_perform(stream->multi, &stillRunning);

    int messages = 0;
    while (CURLMsg* message = curl_multi_info_read(stream->multi, &messages)) {
        if (message->msg != CURLMSG_DONE)
            continue;

        long status = 0;
        curl_easy_getinfo(stream->easy, CURLINFO_RESPONSE_CODE, &status);
        // 416 means the request is past the end of the file: that is the end of
        // the data, not a failure.
        const bool pastEnd = status == 416;
        const bool refused = status >= 400 && !pastEnd;
        const bool transferFailed = message->data.result != CURLE_OK || refused;

        if (transferFailed && stream->usedTarget) {
            // The learned address stopped answering. Drop what arrived from it
            // and go back to the address the player gave us.
            stream->target.clear();
            stream->targetFailures++;
            // Only cut back what this request added: the window may have been
            // trimmed while it ran, and growing it would put empty bytes in
            // the middle of the video.
            stream->window.truncateTo(stream->windowEndAtRequest);
            stream->failed = false;
            stream->needsNext = true;
            MA_LOG("stream: learned address failed (http %ld), back to the given one", status);
            continue;
        }

        if (transferFailed && !refused && stream->retries < kMaxRetries) {
            // The far side closed the connection, or the network slipped. The
            // bytes that did arrive are good: ask for the rest of the piece.
            stream->retries++;
            MA_LOG("stream: piece cut short at %lld (+%lld bytes), asking for the rest (%d)",
                static_cast<long long>(stream->window.end()),
                static_cast<long long>(stream->chunkRead), stream->retries);
            stream->failed = false;
            stream->needsNext = true;
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            continue;
        }

        stream->failed = transferFailed;

        const int64_t windowEnd = stream->window.end();

        if (!stream->failed && stream->target.empty() && stream->targetFailures < 2) {
            char* effective = nullptr;
            curl_easy_getinfo(stream->easy, CURLINFO_EFFECTIVE_URL, &effective);
            if (effective != nullptr && stream->url != effective) {
                stream->target = effective;
                const size_t from = stream->target.find("://");
                const size_t host = from == std::string::npos ? 0 : from + 3;
                const size_t slash = stream->target.find('/', host);
                MA_LOG("stream: server moved us, next pieces go to %s",
                    stream->target.substr(host, slash - host).c_str());
            }
        }

        if (refused && !stream->loggedError) {
            stream->loggedError = true;
            const size_t keep = std::min<size_t>(stream->window.size(), 200);
            std::string body(keep, ' ');
            stream->window.copyFrom(stream->window.begin(), &body[0], keep);
            for (char& c : body)
                if (c < 32 || c > 126)
                    c = ' ';
            stream->window.clear(stream->readPos);
            MA_LOG("stream: refused (http %ld) %s", status, body.c_str());
        } else if (stream->failed && !stream->loggedError) {
            stream->loggedError = true;
            MA_LOG("stream: transfer failed at %lld (+%lld bytes): %s (http %ld)",
                static_cast<long long>(windowEnd), static_cast<long long>(stream->chunkRead),
                curl_easy_strerror(message->data.result), status);
        } else if (!stream->failed) {
            // The server answered but sent nothing. Asking for the same offset
            // again without a limit would spin at full speed for ever, so an
            // empty piece counts against the retry budget too.
            const bool emptyPiece = stream->chunkRead == 0 && !pastEnd
                && stream->totalBytes > 0 && windowEnd < stream->totalBytes;
            if (emptyPiece) {
                stream->retries++;
                if (stream->retries > kMaxRetries) {
                    stream->failed = true;
                    if (!stream->loggedError) {
                        stream->loggedError = true;
                        MA_LOG("stream: empty piece at %lld after %d tries, giving up (http %ld)",
                            static_cast<long long>(windowEnd), stream->retries - 1, status);
                    }
                } else {
                    MA_LOG("stream: empty piece at %lld, asking again (%d)",
                        static_cast<long long>(windowEnd), stream->retries);
                    stream->needsNext = true;
                    std::this_thread::sleep_for(std::chrono::milliseconds(300));
                }
            } else if (pastEnd || stream->totalBytes <= 0 || windowEnd >= stream->totalBytes) {
                // No size in the answer means no way to ask for more: the
                // piece that arrived is all there is.
                stream->finished = true;
            } else {
                stream->retries = 0;       // the connection is healthy again
                stream->needsNext = true;  // more of the file is there
            }

            // One line per piece would flood the log: the first and every
            // sixteenth piece are enough to see the speed.
            stream->chunks++;
            if (stream->chunks == 1 || stream->chunks % 16 == 0 || !stream->needsNext) {
                const double ms = nowMs() - stream->startMs;
                const double kbPerSecond = ms > 0
                    ? static_cast<double>(stream->chunkRead) / 1024.0 / (ms / 1000.0)
                    : 0.0;
                MA_LOG("stream: piece %d (%lld bytes in %.0f ms, %.0f KB/s, http %ld%s)",
                    stream->chunks, static_cast<long long>(stream->chunkRead), ms, kbPerSecond,
                    status, stream->needsNext ? ", more to come" : "");
            }
        }
    }
}

int64_t readCallback(void* cookie, char* buf, uint64_t nbytes)
{
    auto* stream = static_cast<Stream*>(cookie);
    if (stream == nullptr || buf == nullptr)
        return -1;

    for (;;) {
        const int64_t windowEnd = stream->window.end();
        if (stream->readPos < windowEnd)
            break;  // bytes are here

        if (stream->failed)
            return -1;
        if (stream->finished)
            return 0;

        if (stream->needsNext) {
            stream->needsNext = false;
            if (!startRequest(stream, windowEnd)) {
                stream->failed = true;
                stream->finished = true;
                return -1;
            }
            continue;
        }

        if (stream->totalBytes >= 0 && windowEnd >= stream->totalBytes) {
            stream->finished = true;
            continue;
        }

        pump(stream);
        if (!stream->finished && !stream->needsNext
            && stream->readPos >= stream->window.end())
            curl_multi_poll(stream->multi, nullptr, 0, 100, nullptr);
    }

    dropOldBytes(stream);

    const int64_t available = stream->window.end() - stream->readPos;
    const size_t take = std::min<size_t>(static_cast<size_t>(nbytes),
        static_cast<size_t>(std::max<int64_t>(available, 0)));
    if (take > 0) {
        stream->window.copyFrom(stream->readPos, buf, take);
        stream->readPos += static_cast<int64_t>(take);
    }
    return static_cast<int64_t>(take);
}

int64_t seekCallback(void* cookie, int64_t offset)
{
    auto* stream = static_cast<Stream*>(cookie);
    if (stream == nullptr || offset < 0)
        return MPV_ERROR_UNSUPPORTED;

    const int64_t windowEnd = stream->window.end();
    if (offset >= stream->window.begin() && offset <= windowEnd) {
        // Inside the memory window: no request at all.
        stream->readPos = offset;
        return offset;
    }

    // Anywhere else: leave what is buffered and ask the server for the new
    // place. The size is known, so mpv asks once for the index at the end of a
    // fragmented MP4 instead of walking there piece by piece.
    stream->seeks++;
    if (stream->seeks <= 3 || stream->seeks % 64 == 0)
        MA_LOG("stream: seek to %lld (%d seeks)", static_cast<long long>(offset), stream->seeks);

    if (stream->easy != nullptr)
        curl_multi_remove_handle(stream->multi, stream->easy);
    stream->window.clear(offset);
    stream->readPos = offset;
    stream->finished = false;
    stream->failed = false;
    stream->needsNext = false;
    if (!startRequest(stream, offset)) {
        stream->failed = true;
        return MPV_ERROR_GENERIC;
    }
    return offset;
}

int64_t sizeCallback(void* cookie)
{
    auto* stream = static_cast<Stream*>(cookie);
    // The real size, out of Content-Range. mpv needs it to jump straight to the
    // end for the index instead of reading the whole film first.
    if (stream == nullptr || stream->knownSize < 0)
        return MPV_ERROR_UNSUPPORTED;
    return stream->knownSize;
}

void closeCallback(void* cookie)
{
    auto* stream = static_cast<Stream*>(cookie);
    if (stream == nullptr)
        return;

    if (stream->easy != nullptr) {
        curl_multi_remove_handle(stream->multi, stream->easy);
        curl_easy_cleanup(stream->easy);
    }
    if (stream->multi != nullptr)
        curl_multi_cleanup(stream->multi);
    delete stream;
}

int openCallback(void* userData, char* uri, mpv_stream_cb_info* info)
{
    (void)userData;
    if (uri == nullptr || info == nullptr)
        return MPV_ERROR_LOADING_FAILED;

    const std::string prefix = std::string(kProtocol) + "://";
    std::string rest = uri;
    if (rest.rfind(prefix, 0) == 0)
        rest = rest.substr(prefix.size());

    // mpv may change a link on the way in; say what arrived.
    MA_LOG("stream: mpv gave %zu chars, head '%.70s'", rest.size(), rest.c_str());

    auto* stream = new Stream();
    // One block for the life of the stream: the window plus a piece that may
    // arrive before the reader takes the old bytes away. It never grows.
    stream->window.reserve(static_cast<size_t>(kWindowBytes + 2 * kChunkBytes));
    stream->url = "https://" + rest;
    {
        std::lock_guard<std::mutex> lock(gHeaderMutex);
        stream->userAgent = gUserAgent;
        stream->referer = gReferer;
    }
    stream->multi = curl_multi_init();
    if (stream->multi == nullptr) {
        delete stream;
        return MPV_ERROR_LOADING_FAILED;
    }

    MA_LOG("stream: opening %s", stream->url.c_str());
    if (!startRequest(stream, 0)) {
        closeCallback(stream);
        return MPV_ERROR_LOADING_FAILED;
    }

    // Wait for the first bytes here, so the caller finds the size and a little
    // data at once. This also makes the first frame come sooner.
    waitForData(stream, 64 * 1024, 5000.0);
    MA_LOG("stream: %zu bytes ready, size %lld", stream->window.size(),
        static_cast<long long>(stream->totalBytes));
    if (stream->failed || stream->window.empty()) {
        closeCallback(stream);
        return MPV_ERROR_LOADING_FAILED;
    }

    info->cookie = stream;
    info->read_fn = readCallback;
    info->seek_fn = seekCallback;
    info->size_fn = sizeCallback;
    info->close_fn = closeCallback;
    info->cancel_fn = nullptr;
    return 0;
}

}  // namespace

bool install(mpv_handle* mpv)
{
    if (mpv == nullptr)
        return false;

    curl_global_init(CURL_GLOBAL_DEFAULT);
    const int result = mpv_stream_cb_add_ro(mpv, kProtocol, nullptr, openCallback);
    if (result < 0) {
        MA_LOG("stream: cannot register %s (%s)", kProtocol, mpv_error_string(result));
        return false;
    }
    MA_LOG("stream: %s ready", kProtocol);
    return true;
}

void setRequestHeaders(const std::string& userAgent, const std::string& referer)
{
    std::lock_guard<std::mutex> lock(gHeaderMutex);
    gUserAgent = userAgent.empty() ? kUserAgent : userAgent;
    gReferer = referer;
}

std::string toPlayableUrl(const std::string& url)
{
    const std::string prefix = "https://";
    if (url.rfind(prefix, 0) == 0)
        return std::string(kProtocol) + "://" + url.substr(prefix.size());
    return url;
}

}  // namespace moviearchive::httpstream
