#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/movie.hpp"
#include "core/watch_state.hpp"

namespace moviearchive::home {

// One row of the home screen.
enum class ShelfKind {
    Favorites,  // the starred films, newest place first
    Continue,   // films with a saved place
    Newest,     // by createdAt
    TopRated,   // a random pick of the best liked and the best zapped films
    Genre,      // a random pick of one genre
};

struct Shelf {
    ShelfKind kind = ShelfKind::Newest;
    std::string title;  // "Continue watching", "Newest", "Top rated", or the genre
    // Pointers into the movie list given to build(). They stay valid while that
    // list lives.
    std::vector<const Movie*> movies;
};

// The home screen: 10 covers in a shelf, 6 genre shelves.
constexpr int kShelfSize = 10;
constexpr int kGenreShelves = 6;
// A genre needs this many films before it gets a shelf.
constexpr int kMinGenreMovies = 10;

// The random picks change every six hours: 00, 06, 12 and 18.
constexpr int64_t kBucketSeconds = 21600;

// The bucket of a unix time. Negative times count as the first bucket.
int64_t bucketFor(int64_t unixSeconds);

// The shelves for the home screen, in this order: Continue watching, Favorites,
// Newest, Top rated, then up to 6 genre shelves. A shelf with no films is left
// out, so the list is empty when the library is empty.
//
// Continue comes first and it needs no minimum: getting back to the film you
// stopped is the first thing the screen is for.
//
// The same movies, the same watch store and the same bucket always give the
// same shelves. Only the Continue shelf follows the watch store, so a refresh
// after playback moves nothing else.
std::vector<Shelf> build(const std::vector<Movie>& movies, const watchstate::Store& store,
    int64_t bucket);

}  // namespace moviearchive::home
