#include "youtube/player_response.hpp"

#include <json.hpp>

namespace moviearchive::youtube {
namespace {

using Json = nlohmann::json;

std::string stringAt(const Json& object, const char* name)
{
    const auto it = object.find(name);
    if (it == object.end() || !it->is_string())
        return {};
    return it->get<std::string>();
}

int intAt(const Json& object, const char* name)
{
    const auto it = object.find(name);
    if (it == object.end() || !it->is_number())
        return 0;
    return it->get<int>();
}

bool hasUrl(const Json& format) { return !stringAt(format, "url").empty(); }

// Video and sound in one file. Many videos no longer offer this.
bool isProgressiveMp4(const Json& format)
{
    if (!hasUrl(format))
        return false;
    const std::string mime = stringAt(format, "mimeType");
    if (mime.find("video/mp4") == std::string::npos)
        return false;
    if (intAt(format, "height") <= 0)
        return false;
    const bool hasSound = !stringAt(format, "audioQuality").empty()
        || intAt(format, "audioChannels") > 0;
    return hasSound;
}

// AVC is the codec the Switch hardware decoder handles best.
bool isAvcVideo(const Json& format)
{
    if (!hasUrl(format) || intAt(format, "height") <= 0)
        return false;
    const std::string mime = stringAt(format, "mimeType");
    return mime.find("video/mp4") != std::string::npos
        && mime.find("avc1") != std::string::npos;
}

bool isAacAudio(const Json& format)
{
    if (!hasUrl(format))
        return false;
    const std::string mime = stringAt(format, "mimeType");
    return mime.find("audio/mp4") != std::string::npos
        && mime.find("mp4a") != std::string::npos;
}

int audioRank(const Json& format)
{
    const std::string quality = stringAt(format, "audioQuality");
    if (quality == "AUDIO_QUALITY_HIGH")
        return 4;
    if (quality == "AUDIO_QUALITY_MEDIUM")
        return 3;
    if (quality == "AUDIO_QUALITY_LOW")
        return 2;
    if (quality == "AUDIO_QUALITY_ULTRALOW")
        return 1;
    return 0;
}

const auto formatsOf(const Json& streaming, const char* name)
{
    const auto it = streaming.find(name);
    if (it == streaming.end() || !it->is_array())
        return Json::array();
    return *it;
}

}  // namespace

Stream parsePlayerResponse(const std::string& body, int targetHeight)
{
    Stream stream;

    const Json root = Json::parse(body, nullptr, false);
    if (root.is_discarded() || !root.is_object()) {
        stream.error = "YouTube answered with unreadable data";
        return stream;
    }

    // A private, age-locked or removed video says why here.
    const Json playability = root.value("playabilityStatus", Json::object());
    const std::string status = stringAt(playability, "status");
    if (!status.empty() && status != "OK") {
        const std::string reason = stringAt(playability, "reason");
        stream.error = "YouTube: " + (reason.empty() ? status : reason);
        return stream;
    }

    const Json streaming = root.value("streamingData", Json::object());
    if (streaming.is_null() || !streaming.is_object() || streaming.empty()) {
        stream.error = "YouTube sent no stream for this video";
        return stream;
    }

    // One file with picture and sound is simpler and seeks better, so it wins.
    // The same height limit as the adaptive path applies here: a 2160p file is
    // far too big for this console to decode.
    Json bestProgressive;
    Json progressiveAbove;
    for (const auto& format : formatsOf(streaming, "formats")) {
        if (!format.is_object() || !isProgressiveMp4(format))
            continue;
        const int height = intAt(format, "height");
        if (height <= targetHeight) {
            if (bestProgressive.is_null() || height > intAt(bestProgressive, "height"))
                bestProgressive = format;
        } else if (progressiveAbove.is_null()
            || height < intAt(progressiveAbove, "height")) {
            progressiveAbove = format;
        }
    }
    // Nothing under the limit: take the smallest that is above it.
    if (bestProgressive.is_null())
        bestProgressive = progressiveAbove;

    if (!bestProgressive.is_null()) {
        stream.url = stringAt(bestProgressive, "url");
        const int height = intAt(bestProgressive, "height");
        if (height > 0)
            stream.quality = std::to_string(height) + "p";
        return stream;
    }

    // Most videos only offer the picture and the sound apart. Take the largest
    // AVC picture up to the target, and the best AAC sound.
    Json chosenVideo;
    Json smallestAbove;
    Json chosenAudio;
    for (const auto& format : formatsOf(streaming, "adaptiveFormats")) {
        if (!format.is_object())
            continue;

        if (isAvcVideo(format)) {
            const int height = intAt(format, "height");
            if (height <= targetHeight) {
                if (chosenVideo.is_null() || height > intAt(chosenVideo, "height"))
                    chosenVideo = format;
            } else if (smallestAbove.is_null()
                || height < intAt(smallestAbove, "height")) {
                smallestAbove = format;
            }
        } else if (isAacAudio(format)) {
            const bool better = chosenAudio.is_null()
                || audioRank(format) > audioRank(chosenAudio)
                || (audioRank(format) == audioRank(chosenAudio)
                    && stringAt(format, "audioTrack").empty()
                    && !stringAt(chosenAudio, "audioTrack").empty());
            if (better)
                chosenAudio = format;
        }
    }

    if (chosenVideo.is_null())
        chosenVideo = smallestAbove;
    if (chosenVideo.is_null()) {
        stream.error = "YouTube offered no video this console can decode";
        return stream;
    }

    stream.url = stringAt(chosenVideo, "url");
    const int height = intAt(chosenVideo, "height");
    if (height > 0)
        stream.quality = std::to_string(height) + "p";
    if (!chosenAudio.is_null())
        stream.audioUrl = stringAt(chosenAudio, "url");
    return stream;
}

}  // namespace moviearchive::youtube
