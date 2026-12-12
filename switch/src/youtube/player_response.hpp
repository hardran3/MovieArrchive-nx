#pragma once

#include <string>

namespace moviearchive::youtube {

// One playable set of links, plus why it is missing when it is not playable.
struct Stream {
    std::string url;       // video, direct link on googlevideo.com
    std::string audioUrl;  // sound in its own file; empty when url has sound
    std::string quality;   // "720p" and the like
    std::string error;     // set when url is empty
    // The client that made these links. The video server refuses them to any
    // other user agent, so it is filled by resolve(), not by the parser.
    std::string userAgent;
};

// Reads an answer of the player API and picks a playable set:
// 1. a progressive format (video and sound in one file) when the video has one,
// 2. else an AVC video track of about targetHeight and an AAC sound track.
// Pure: no network, no log, so the host test can call it.
Stream parsePlayerResponse(const std::string& body, int targetHeight = 720);

}  // namespace moviearchive::youtube
