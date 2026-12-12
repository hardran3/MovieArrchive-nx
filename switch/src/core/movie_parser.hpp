#pragma once

#include <optional>
#include <string>
#include <vector>

#include "core/movie.hpp"

namespace moviearchive {

// Same rules as parseMovieNote() in movie-archive/src/services/nostr.ts.
// Returns std::nullopt when the note is not a movie note.
std::optional<Movie> parseMovieNote(const NostrEvent& event);

// Ordered like the TypeScript IGNORED_TAGS list.
const std::vector<std::string>& ignoredTags();

}  // namespace moviearchive
