#pragma once

#include <set>
#include <string>
#include <vector>

#include "core/movie.hpp"

namespace moviearchive {

enum class SortOption {
    UploadDate,
    Alphabetical,
    ReleaseYear,
    Likes,
    Zaps,
    UnwatchedFirst,
};

struct LibraryFilter {
    std::string genre = "All";
    std::string search;
    SortOption sort = SortOption::UploadDate;
    bool favoritesOnly = false;  // the header button: only the starred films
};

// Genres that appear more than `minimumCount` times, sorted alphabetically.
// Same rule as allGenres in App.tsx (count > 3).
std::vector<std::string> collectGenres(const std::vector<Movie>& movies, int minimumCount = 4);

bool matchesFilter(const Movie& movie, const LibraryFilter& filter);

// Pointers into `movies`, ordered like filteredMovies in App.tsx.
// `watchedKeys` is used by SortOption::UnwatchedFirst: those movies go last,
// and the rest keep the latest-first order. Without it nothing counts as seen.
// `favoriteKeys` is used by filter.favoritesOnly; without it that filter shows
// nothing, because nothing counts as a favorite.
std::vector<const Movie*> filterAndSort(const std::vector<Movie>& movies,
    const LibraryFilter& filter, const std::set<std::string>* watchedKeys = nullptr,
    const std::set<std::string>* favoriteKeys = nullptr);

// 500 -> "500 sats", 3400 -> "3.4k sats". Same shape as the TypeScript tile.
std::string formatSats(int sats);

// The archive covers come from tmdb at /original/, which is many megabytes.
// Ask for the small version instead, the tile is 200 pixels wide.
std::string normalizedCoverUrl(const std::string& url);

// File name for a cover on the SD card: FNV-1a hash plus the original extension.
// Same URL always gives the same name, so the cache survives restarts.
std::string coverCacheFileName(const std::string& url);

}  // namespace moviearchive
