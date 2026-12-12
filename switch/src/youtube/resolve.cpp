#include "youtube/resolve.hpp"

#include <curl/curl.h>

#include <json.hpp>

#include <chrono>
#include <random>
#include <vector>

#ifdef __SWITCH__
#include <switch.h>
#endif

#include "core/log.hpp"

namespace moviearchive::youtube {
namespace {

constexpr const char* kPlayerApiUrl = "https://www.youtube.com/youtubei/v1/player?prettyPrint=false";
constexpr const char* kVisitorUrl = "https://www.youtube.com/sw.js_data";

// One user agent and one set of client headers for each client. They must
// match the client that made the links, or the video servers refuse them.
constexpr const char* kAndroidUserAgent = "com.google.android.youtube/20.10.38 (Linux; U; Android 11) gzip";
constexpr const char* kVisionOsUserAgent = "com.google.visionos.youtube/1.02 (iPhone15,3; iOS 18.0) gzip";
constexpr const char* kWebUserAgent = "Mozilla/5.0 (Windows NT 10.0; Win64; x64)"
                                      " AppleWebKit/537.36 (KHTML, like Gecko) Chrome/126.0 Safari/537.36";
constexpr const char* kCaBundle = "romfs:/cacert.pem";
constexpr long kConnectTimeoutSeconds = 6;
constexpr long kTotalTimeoutSeconds = 10;
constexpr size_t kMaxAnswerBytes = 4 * 1024 * 1024;

struct Reply {
    long status = 0;
    CURLcode code = CURLE_OK;
    std::string body;
};

size_t writeCallback(char* data, size_t size, size_t count, void* userdata)
{
    auto* reply = static_cast<Reply*>(userdata);
    const size_t bytes = size * count;
    if (reply->body.size() + bytes > kMaxAnswerBytes)
        return 0;
    reply->body.append(data, bytes);
    return bytes;
}

Reply request(const std::string& url, const std::vector<std::string>& headerLines,
    const std::string* postBody, const std::atomic<bool>* cancel)
{
    Reply reply;
    CURL* curl = curl_easy_init();
    if (curl == nullptr) {
        reply.code = CURLE_FAILED_INIT;
        return reply;
    }

    curl_slist* headers = nullptr;
    for (const auto& line : headerLines)
        headers = curl_slist_append(headers, line.c_str());

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, kConnectTimeoutSeconds);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, kTotalTimeoutSeconds);
    curl_easy_setopt(curl, CURLOPT_CAINFO, kCaBundle);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &reply);
    if (postBody != nullptr) {
        curl_easy_setopt(curl, CURLOPT_POST, 1L);
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, postBody->c_str());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(postBody->size()));
    }

    reply.code = curl_easy_perform(curl);
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &reply.status);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (cancel != nullptr && cancel->load())
        reply.code = CURLE_ABORTED_BY_CALLBACK;
    return reply;
}

// The 11 character cookie value YouTube gives to a new visitor.
std::string newVisitorId()
{
    constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::seed_seq seed { static_cast<uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count()),
        static_cast<uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count() >> 32) };
    std::mt19937 random(seed);
    std::string id(11, 'A');
    for (char& c : id)
        c = kAlphabet[random() % 62];
    return id;
}

// The visionOS client only answers once it has a visitor id.
std::string fetchVisitorData(const std::atomic<bool>* cancel)
{
    const std::vector<std::string> headers {
        "Accept: */*",
        "Accept-Language: en-US",
        "Referer: https://www.youtube.com/sw.js",
        std::string("Cookie: PREF=tz=UTC;VISITOR_INFO1_LIVE=") + newVisitorId() + ";",
        std::string("User-Agent: ") + kWebUserAgent,
    };

    const Reply reply = request(kVisitorUrl, headers, nullptr, cancel);
    if (reply.code != CURLE_OK || reply.status != 200) {
        MA_LOG("youtube: visitor request failed (%s, http %ld)", curl_easy_strerror(reply.code),
            reply.status);
        return {};
    }

    const size_t start = reply.body.find('[');
    if (start == std::string::npos)
        return {};

    const nlohmann::json data = nlohmann::json::parse(reply.body.substr(start), nullptr, false);
    if (data.is_discarded() || !data.is_array())
        return {};
    try {
        const auto& device = data.at(0).at(2).at(0).at(0);
        if (device.is_array() && device.size() > 13 && device.at(13).is_string())
            return device.at(13).get<std::string>();
    } catch (const nlohmann::json::exception&) {
    }
    return {};
}

std::string requestBody(const std::string& clientName, const std::string& clientVersion,
    const std::string& videoId, const std::string& visitorData, bool android)
{
    nlohmann::json client;
    client["clientName"] = clientName;
    client["clientVersion"] = clientVersion;
    client["hl"] = "en";
    client["gl"] = "US";
    if (android) {
        client["androidSdkVersion"] = 30;
    } else {
        client["deviceMake"] = "Apple";
        client["deviceModel"] = "RealityDevice17,1";
        client["osName"] = "visionOS";
        client["osVersion"] = "26.5.23O471";
        client["visitorData"] = visitorData;
    }

    nlohmann::json body;
    body["context"]["client"] = client;
    body["videoId"] = videoId;
    body["contentCheckOk"] = true;
    body["racyCheckOk"] = true;
    return body.dump();
}

// The screen decides the size: 1080 in the dock, 720 in the hand.
int targetHeight()
{
#ifdef __SWITCH__
    return appletGetOperationMode() == AppletOperationMode_Console ? 1080 : 720;
#else
    return 720;
#endif
}

// Video and sound links from one client. 101 is visionOS, 3 is Android.
Stream fromClient(const std::string& videoId, int clientNumber, bool android,
    const std::string& visitorData, const std::atomic<bool>* cancel)
{
    const bool vision = !android;
    const std::string version = android ? kClientVersion : "1.02";
    const std::string userAgent = android ? kAndroidUserAgent : kVisionOsUserAgent;

    const std::vector<std::string> headers {
        "Content-Type: application/json",
        "Accept: */*",
        std::string("User-Agent: ") + userAgent,
        "X-Youtube-Client-Name: " + std::to_string(clientNumber),
        "X-Youtube-Client-Version: " + version,
        "Origin: https://www.youtube.com",
    };

    const std::string body = requestBody(android ? kClientName : "VISIONOS", version, videoId,
        visitorData, android);
    const Reply reply = request(kPlayerApiUrl, headers, &body, cancel);

    Stream stream;
    if (reply.code != CURLE_OK) {
        stream.error = std::string("YouTube: ") + curl_easy_strerror(reply.code);
        return stream;
    }
    if (reply.status != 200) {
        stream.error = "YouTube: http " + std::to_string(reply.status);
        return stream;
    }

    stream = parsePlayerResponse(reply.body, targetHeight());
    stream.userAgent = userAgent;
    MA_LOG("youtube: %s client -> %s %s%s (%zu bytes)", vision ? "visionOS" : "Android",
        stream.url.empty() ? "no stream" : "stream", stream.quality.c_str(),
        stream.audioUrl.empty() ? "" : " + sound in its own file", reply.body.size());
    return stream;
}

}  // namespace

const char* userAgent() { return kAndroidUserAgent; }

std::string watchUrl(const std::string& videoId)
{
    return "https://www.youtube.com/watch?v=" + videoId;
}

Stream resolve(const std::string& videoId, const std::atomic<bool>* cancel)
{
    if (videoId.empty()) {
        Stream stream;
        stream.error = "no YouTube video id";
        return stream;
    }

    // The visionOS links stream from any position, which is what a film needs.
    // The Android links stop after about 2 MB, so they are only a fallback.
    const std::string visitorData = fetchVisitorData(cancel);
    if (!visitorData.empty()) {
        const Stream vision = fromClient(videoId, 101, false, visitorData, cancel);
        if (!vision.url.empty())
            return vision;
        MA_LOG("youtube: visionOS failed: %s", vision.error.c_str());
    }

    return fromClient(videoId, 3, true, visitorData, cancel);
}

}  // namespace moviearchive::youtube
