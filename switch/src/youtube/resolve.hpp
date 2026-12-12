#pragma once

#include <atomic>
#include <string>

#include "youtube/player_response.hpp"

namespace moviearchive::youtube {

// Android client used for the player API. YouTube retires these versions now
// and then; when playback stops, look here first.
constexpr const char* kClientName = "ANDROID";
constexpr const char* kClientVersion = "20.10.38";
constexpr const char* kAndroidSdk = "30";

// The user agent that belongs to the client above. googlevideo checks it.
const char* userAgent();

// The page of the video. Used as the referer of the stream.
std::string watchUrl(const std::string& videoId);

// Asks the player API for the playable links of one video. Blocking, so call
// it on a worker thread. When cancel becomes true the transfer stops early.
Stream resolve(const std::string& videoId, const std::atomic<bool>* cancel = nullptr);

}  // namespace moviearchive::youtube
