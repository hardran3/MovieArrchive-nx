// Host test for the YouTube path: the video id out of a page link, and the
// picking of a progressive format out of a saved player response. No network.
#include <cstdio>
#include <string>

#include "core/movie.hpp"
#include "youtube/player_response.hpp"

namespace {

using namespace moviearchive;

int g_failures = 0;

void check(bool condition, const std::string& name, const std::string& detail = "")
{
    if (condition) {
        std::printf("  ok   %s\n", name.c_str());
    } else {
        std::printf("  FAIL %s%s%s\n", name.c_str(), detail.empty() ? "" : " -- ", detail.c_str());
        g_failures++;
    }
}

// An answer that offers a progressive file (both tracks in one file). Most
// videos no longer have one.
const char* kPlayerResponse = R"({
  "playabilityStatus": {"status": "OK"},
  "streamingData": {
    "adaptiveFormats": [
      {"itag": 137, "url": "https://rr1.googlevideo.com/videoplayback?itag137",
       "mimeType": "video/mp4; codecs=\"avc1.640028\"", "height": 1080},
      {"itag": 140, "url": "https://rr1.googlevideo.com/videoplayback?itag140",
       "mimeType": "audio/mp4; codecs=\"mp4a.40.2\"", "audioQuality": "AUDIO_QUALITY_MEDIUM"}
    ],
    "formats": [
      {"itag": 18, "url": "https://rr1.googlevideo.com/videoplayback?itag18",
       "mimeType": "video/mp4; codecs=\"avc1.42001E, mp4a.40.2\"", "height": 360,
       "width": 640, "audioQuality": "AUDIO_QUALITY_LOW", "audioChannels": 2}
    ]
  }
})";

const char* kLockedResponse = R"({
  "playabilityStatus": {"status": "LOGIN_REQUIRED", "reason": "Sign in to confirm your age"}
})";

// Progressive files up to 2160p: the target height must still win.
const char* kBigProgressiveResponse = R"({
  "playabilityStatus": {"status": "OK"},
  "streamingData": {
    "formats": [
      {"itag": 313, "url": "https://rr1.googlevideo.com/videoplayback?itag313",
       "mimeType": "video/mp4; codecs=\"avc1.640033, mp4a.40.2\"", "height": 2160,
       "audioQuality": "AUDIO_QUALITY_MEDIUM", "audioChannels": 2},
      {"itag": 136, "url": "https://rr1.googlevideo.com/videoplayback?itag136",
       "mimeType": "video/mp4; codecs=\"avc1.64001F, mp4a.40.2\"", "height": 720,
       "audioQuality": "AUDIO_QUALITY_MEDIUM", "audioChannels": 2},
      {"itag": 18, "url": "https://rr1.googlevideo.com/videoplayback?itag18",
       "mimeType": "video/mp4; codecs=\"avc1.42001E, mp4a.40.2\"", "height": 360,
       "audioQuality": "AUDIO_QUALITY_LOW", "audioChannels": 2}
    ]
  }
})";

// Nothing under the target: the smallest file above it is the fallback.
const char* kHugeProgressiveResponse = R"({
  "playabilityStatus": {"status": "OK"},
  "streamingData": {
    "formats": [
      {"itag": 315, "url": "https://rr1.googlevideo.com/videoplayback?itag315",
       "mimeType": "video/mp4; codecs=\"avc1.640033, mp4a.40.2\"", "height": 2160,
       "audioQuality": "AUDIO_QUALITY_MEDIUM", "audioChannels": 2},
      {"itag": 314, "url": "https://rr1.googlevideo.com/videoplayback?itag314",
       "mimeType": "video/mp4; codecs=\"avc1.640032, mp4a.40.2\"", "height": 1440,
       "audioQuality": "AUDIO_QUALITY_MEDIUM", "audioChannels": 2}
    ]
  }
})";

// The usual answer today: the picture and the sound in separate files.
const char* kSplitResponse = R"({
  "playabilityStatus": {"status": "OK"},
  "streamingData": {
    "adaptiveFormats": [
      {"itag": 137, "url": "https://rr1.googlevideo.com/videoplayback?itag137",
       "mimeType": "video/mp4; codecs=\"avc1.640028\"", "height": 1080},
      {"itag": 136, "url": "https://rr1.googlevideo.com/videoplayback?itag136",
       "mimeType": "video/mp4; codecs=\"avc1.64001F\"", "height": 720},
      {"itag": 134, "url": "https://rr1.googlevideo.com/videoplayback?itag134",
       "mimeType": "video/mp4; codecs=\"avc1.4D4015\"", "height": 360},
      {"itag": 248, "url": "https://rr1.googlevideo.com/videoplayback?itag248",
       "mimeType": "video/webm; codecs=\"vp9\"", "height": 1080},
      {"itag": 139, "url": "https://rr1.googlevideo.com/videoplayback?itag139",
       "mimeType": "audio/mp4; codecs=\"mp4a.40.5\"", "audioQuality": "AUDIO_QUALITY_LOW"},
      {"itag": 140, "url": "https://rr1.googlevideo.com/videoplayback?itag140",
       "mimeType": "audio/mp4; codecs=\"mp4a.40.2\"", "audioQuality": "AUDIO_QUALITY_MEDIUM"}
    ]
  }
})";

// Only a picture, no sound track at all.
const char* kVideoOnlyResponse = R"({
  "playabilityStatus": {"status": "OK"},
  "streamingData": {
    "adaptiveFormats": [
      {"itag": 136, "url": "https://rr1.googlevideo.com/videoplayback?itag136",
       "mimeType": "video/mp4; codecs=\"avc1.64001F\"", "height": 720}
    ]
  }
})";

void testVideoId()
{
    std::printf("youtube id\n");
    check(youtubeIdFromUrl("https://www.youtube.com/watch?v=dQw4w9WgXcQ") == "dQw4w9WgXcQ",
        "watch link");
    check(youtubeIdFromUrl("https://youtu.be/dQw4w9WgXcQ?t=30") == "dQw4w9WgXcQ", "short link");
    check(youtubeIdFromUrl("https://www.youtube.com/embed/dQw4w9WgXcQ?autoplay=1&rel=0")
            == "dQw4w9WgXcQ",
        "embed link, as the cache of the old builds holds it");
    check(youtubeIdFromUrl("https://www.youtube.com/shorts/abcdefghijk") == "abcdefghijk", "shorts");
    check(youtubeIdFromUrl("https://example.com/film.mp4").empty(), "not a YouTube link");
    check(youtubeIdFromUrl("https://www.youtube.com/watch?va=dQw4w9WgXcQ").empty(),
        "v= inside another parameter name is not the id");
}

void testPlayerResponse()
{
    std::printf("player response\n");

    const youtube::Stream picked = youtube::parsePlayerResponse(kPlayerResponse);
    check(picked.url == "https://rr1.googlevideo.com/videoplayback?itag18",
        "progressive file is picked", picked.url);
    check(picked.quality == "360p", "quality is read", picked.quality);
    check(picked.error.empty(), "no error", picked.error);

    const youtube::Stream locked = youtube::parsePlayerResponse(kLockedResponse);
    check(locked.url.empty(), "a locked video has no stream");
    check(locked.error.find("Sign in") != std::string::npos, "the reason is kept", locked.error);

    // The usual case: 720p picture and the sound in its own file.
    const youtube::Stream split = youtube::parsePlayerResponse(kSplitResponse, 720);
    check(split.url == "https://rr1.googlevideo.com/videoplayback?itag136",
        "720p AVC picture is picked", split.url);
    check(split.audioUrl == "https://rr1.googlevideo.com/videoplayback?itag140",
        "the best AAC sound is picked", split.audioUrl);
    check(split.quality == "720p", "split quality is read", split.quality);
    check(split.error.empty(), "split has no error", split.error);

    // A 2160p progressive file must not win over the target height.
    const youtube::Stream clamped = youtube::parsePlayerResponse(kBigProgressiveResponse, 720);
    check(clamped.url == "https://rr1.googlevideo.com/videoplayback?itag136",
        "progressive is kept under the target height", clamped.url);
    check(clamped.quality == "720p", "clamped quality is read", clamped.quality);

    // Everything is above the target: take the smallest, as the adaptive path does.
    const youtube::Stream over = youtube::parsePlayerResponse(kHugeProgressiveResponse, 720);
    check(over.url == "https://rr1.googlevideo.com/videoplayback?itag314",
        "smallest progressive above the target", over.url);

    // In the dock the target is 1080, so it takes the bigger picture.
    const youtube::Stream docked = youtube::parsePlayerResponse(kSplitResponse, 1080);
    check(docked.url == "https://rr1.googlevideo.com/videoplayback?itag137",
        "1080p picture in the dock", docked.url);

    // A small screen target keeps the picture under it.
    const youtube::Stream small = youtube::parsePlayerResponse(kSplitResponse, 480);
    check(small.url == "https://rr1.googlevideo.com/videoplayback?itag134",
        "360p picture for a 480 target", small.url);

    // No sound track: the picture still plays.
    const youtube::Stream silent = youtube::parsePlayerResponse(kVideoOnlyResponse, 720);
    check(!silent.url.empty() && silent.audioUrl.empty(), "picture without sound still plays");

    const youtube::Stream broken = youtube::parsePlayerResponse("<html>");
    check(broken.url.empty() && !broken.error.empty(), "unreadable data gives an error");
}

}  // namespace

int main()
{
    testVideoId();
    testPlayerResponse();

    if (g_failures == 0) {
        std::printf("all youtube tests passed\n");
        return 0;
    }
    std::printf("%d youtube test(s) failed\n", g_failures);
    return 1;
}
