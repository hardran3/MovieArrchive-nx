#pragma once

#include <string>

struct mpv_handle;

namespace moviearchive::httpstream {

// The Switch ffmpeg in devkitPro is built without TLS, so mpv cannot open
// https links. This registers a "mahttps://" protocol that libmpv reads
// through libcurl, which does have TLS and our CA bundle.
constexpr const char* kProtocol = "mahttps";

// Call after mpv_create() and before loadfile.
bool install(mpv_handle* mpv);

// https://host/path -> mahttps://host/path (other URLs are left alone).
std::string toPlayableUrl(const std::string& url);

// Headers of the streams that open after this call. YouTube links want the
// user agent of the client that made them and the page as the referer, or
// googlevideo answers 403. Empty arguments go back to our own headers.
void setRequestHeaders(const std::string& userAgent, const std::string& referer);

}  // namespace moviearchive::httpstream
