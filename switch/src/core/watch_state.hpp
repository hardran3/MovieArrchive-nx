#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/movie.hpp"

namespace moviearchive::watchstate {

// What the app remembers about one movie: where the viewer stopped, whether it
// is done, and whether it is a favorite. It is not part of library.json: that
// file is a cache of the relays and a refresh rewrites it.
struct Entry {
    std::string key;
    double position = 0.0;  // seconds
    double duration = 0.0;  // seconds, 0 while it is not known
    bool watched = false;
    bool favorite = false;
    int64_t updatedAt = 0;  // unix seconds
};

struct Store {
    std::vector<Entry> entries;
};

// The file is small and holds only these records. Older ones fall away, but a
// starred film stays: favorites are never pruned.
constexpr int kMaxEntries = 500;
// Past this part of the film it counts as seen. The player marks the record as
// seen at this point, and canResume() refuses a place past it, so the two agree.
constexpr double kWatchedFraction = 0.9;

// sdmc:/switch/MovieArchive/state.json
const char* defaultPath();

// One key for one movie: the YouTube id when there is one, else the video
// link, else the note id. A reposted note with the same video keeps its place.
std::string keyFor(const Movie& movie);

// Reads the whole file. A missing or broken file returns false and leaves `out`
// empty, so the app starts with a clean store.
bool load(const std::string& path, Store& out);

// Writes to <path>.tmp, then puts it in place of <path> with safewrite, so a
// file that is already there is replaced and not kept. The card can lose power
// mid write. A save that fails says why through lastSaveError().
bool save(const std::string& path, const Store& store);

// Why the last save() failed: empty after a save that worked.
const std::string& lastSaveError();

const Entry* find(const Store& store, const std::string& key);

// The record for the key, made when it is missing. `now` is unix seconds.
Entry& findOrAdd(Store& store, const std::string& key, int64_t now);

// The one rule for a film in progress: not seen, a place above 0 s, and not
// past kWatchedFraction (that starts again from the top). The Continue shelf,
// the watching badge and the detail screen all ask this, so a film in Continue
// always offers Continue at its place. There is no minimum: the player writes
// 1 s or more.
bool canResume(const Entry& entry);

// The place to start the player at: 0 when canResume() says no. It is the same
// rule, so a film the shelf offers always resumes.
double resumePosition(const Store& store, const std::string& key);

// Keeps every favorite, then the newest records up to kMaxEntries in all.
void prune(Store& store);

// The one store of the app, read from defaultPath() on first use. A missing or
// broken file starts it empty.
Store& sharedStore();

// Unix seconds, for updatedAt.
int64_t nowSeconds();

// Prunes and writes sharedStore() to defaultPath(). Called after a change.
bool flush();

}  // namespace moviearchive::watchstate
