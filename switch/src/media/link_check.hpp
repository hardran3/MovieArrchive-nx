#pragma once

#include <atomic>
#include <cstdint>
#include <string>

#include "core/movie.hpp"

namespace moviearchive::linkcheck {

// A link that is ready for the player: the media links, the headers that belong
// to them, and where the player must start. The detail screen keeps one and
// hands it over when Play is pressed, so the player skips the resolve.
struct Preload {
    std::string url;
    std::string audioUrl;
    std::string userAgent;
    std::string referer;
    std::string quality;
    double takenAtMs = 0.0;  // steady clock, for the age test
};

// What the check found.
struct Result {
    bool ok = false;
    std::string status;  // "Ready (720p)", "Checking the link" or the reason
    Preload preload;
};

// Milliseconds of a steady clock, for the 30 s age test.
double nowMs();

// Checks one note: for a YouTube page it resolves the stream the same way the
// player does, then asks the media link for its first bytes with a closed
// range. A direct link gets only the byte request. Blocking, so call it on a
// worker thread; `cancel` stops it early.
Result check(const Movie& movie, const std::atomic<bool>* cancel = nullptr);

}  // namespace moviearchive::linkcheck
