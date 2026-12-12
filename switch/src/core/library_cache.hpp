#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "core/movie.hpp"

namespace moviearchive::librarycache {

// Everything the grid can show, plus the two times we need to update it in
// small steps: when we wrote the file and how new the newest note is.
struct Snapshot {
    std::vector<Movie> movies;                    // newest first
    std::map<std::string, std::string> profiles;  // pubkey -> raw kind 0 content
    int64_t savedAt = 0;     // unix seconds, 0 means never saved
    int64_t newestNote = 0;  // created_at of the newest note in movies
};

// sdmc:/switch/MovieArchive/library.json
const char* defaultPath();

// sdmc:/switch/MovieArchive/offline: while this file exists the app does not
// touch the network, so tests only wait for the card.
const char* offlineFlagPath();
bool offlineMode();

// Reads the whole file. A missing or broken file returns false and leaves `out`
// empty, so the app only has to fall back to the network.
bool load(const std::string& path, Snapshot& out);

// Writes to <path>.tmp, then puts it in place of <path>. The card can lose
// power mid write. It uses the same write as state.json: the old file goes
// first, and a refused rename falls back to a plain write.
bool save(const std::string& path, const Snapshot& snapshot);

// Adds the movies and profiles that `newer` does not have yet. On the same id
// the newer movie wins. Sorts newest first and updates newestNote.
void merge(const Snapshot& older, Snapshot& newer);

int64_t newestCreatedAt(const std::vector<Movie>& movies);

// "just now", "5 min ago", "3 h ago", "2 d ago". Empty when `when` is 0.
std::string describeAge(int64_t when, int64_t now);

}  // namespace moviearchive::librarycache
