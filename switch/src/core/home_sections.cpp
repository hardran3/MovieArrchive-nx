#include "core/home_sections.hpp"

#include <algorithm>
#include <cstddef>
#include <map>
#include <set>
#include <utility>

namespace moviearchive::home {
namespace {

// A generator of its own, so the picks never depend on the C library and the
// same bucket gives the same shelves on every run. xorshift64*: small, fast,
// and plenty for a shuffle.
struct Rng {
    uint64_t state;

    explicit Rng(uint64_t seed)
        : state(seed == 0 ? 0x9e3779b97f4a7c15ULL : seed)
    {
    }

    uint64_t next()
    {
        state ^= state >> 12;
        state ^= state << 25;
        state ^= state >> 27;
        return state * 0x2545f4914f6cdd1dULL;
    }

    // 0 to limit - 1.
    size_t below(size_t limit) { return limit <= 1 ? 0 : static_cast<size_t>(next() % limit); }
};

// FNV-1a, so each genre row starts the shuffle at its own place.
uint64_t hashName(const std::string& name)
{
    uint64_t hash = 1469598103934665603ULL;
    for (unsigned char c : name) {
        hash ^= c;
        hash *= 1099511628211ULL;
    }
    return hash;
}

template <typename T>
void shuffle(std::vector<T>& items, Rng& rng)
{
    for (size_t left = items.size(); left > 1; left--) {
        const size_t pick = rng.below(left);
        std::swap(items[left - 1], items[pick]);
    }
}

std::string keyOf(const Movie& movie) { return watchstate::keyFor(movie); }

// One note per video: a repost must not fill a shelf twice.
std::vector<const Movie*> uniqueByKey(const std::vector<Movie>& movies)
{
    std::vector<const Movie*> result;
    std::set<std::string> seen;
    result.reserve(movies.size());
    for (const auto& movie : movies) {
        if (!seen.insert(keyOf(movie)).second)
            continue;
        result.push_back(&movie);
    }
    return result;
}

std::vector<const Movie*> continueList(const std::vector<Movie>& movies,
    const watchstate::Store& store)
{
    if (store.entries.empty())
        return {};

    std::map<std::string, const Movie*> byKey;
    for (const auto& movie : movies) {
        const std::string key = keyOf(movie);
        byKey.emplace(key, &movie);
    }

    std::vector<const watchstate::Entry*> entries;
    for (const auto& entry : store.entries) {
        // One rule for the shelf and the detail screen: a film that is here
        // offers Continue at its place.
        if (!watchstate::canResume(entry))
            continue;
        // The film can be gone from the library: the record stays, the cover
        // has nothing to show.
        if (byKey.find(entry.key) == byKey.end())
            continue;
        entries.push_back(&entry);
    }

    // The newest place first, and a fixed order for two records of the same age.
    std::sort(entries.begin(), entries.end(),
        [](const watchstate::Entry* a, const watchstate::Entry* b) {
            if (a->updatedAt != b->updatedAt)
                return a->updatedAt > b->updatedAt;
            return a->key < b->key;
        });

    std::vector<const Movie*> result;
    for (const auto* entry : entries) {
        if (static_cast<int>(result.size()) >= kShelfSize)
            break;
        result.push_back(byKey[entry->key]);
    }
    return result;
}

// The starred films, the newest place first. A star outlives the film it was
// given to: if the note has left the library, the record stays and the shelf
// has nothing to show for it.
std::vector<const Movie*> favoriteList(const std::vector<const Movie*>& unique,
    const watchstate::Store& store)
{
    std::map<std::string, const Movie*> byKey;
    for (const auto* movie : unique)
        byKey.emplace(keyOf(*movie), movie);

    std::vector<const watchstate::Entry*> entries;
    for (const auto& entry : store.entries) {
        if (!entry.favorite || byKey.find(entry.key) == byKey.end())
            continue;
        entries.push_back(&entry);
    }

    std::sort(entries.begin(), entries.end(),
        [](const watchstate::Entry* a, const watchstate::Entry* b) {
            if (a->updatedAt != b->updatedAt)
                return a->updatedAt > b->updatedAt;
            return a->key < b->key;
        });

    std::vector<const Movie*> result;
    for (const auto* entry : entries) {
        if (static_cast<int>(result.size()) >= kShelfSize)
            break;
        result.push_back(byKey[entry->key]);
    }
    return result;
}

std::vector<const Movie*> newestList(const std::vector<const Movie*>& unique)
{
    std::vector<const Movie*> sorted = unique;
    std::sort(sorted.begin(), sorted.end(), [](const Movie* a, const Movie* b) {
        if (a->createdAt != b->createdAt)
            return a->createdAt > b->createdAt;
        return a->id < b->id;
    });
    if (static_cast<int>(sorted.size()) > kShelfSize)
        sorted.resize(static_cast<size_t>(kShelfSize));
    return sorted;
}

bool byLikes(const Movie* a, const Movie* b)
{
    if (a->likes != b->likes)
        return a->likes > b->likes;
    if (a->zapAmount != b->zapAmount)
        return a->zapAmount > b->zapAmount;
    return a->id < b->id;
}

bool byZaps(const Movie* a, const Movie* b)
{
    if (a->zapAmount != b->zapAmount)
        return a->zapAmount > b->zapAmount;
    if (a->likes != b->likes)
        return a->likes > b->likes;
    return a->id < b->id;
}

// The best quarter of the films that have likes, joined with the best quarter of
// the films that have zaps, and then 10 random films of that join.
//
// A film with no like and no zap takes no part: it is not rated, and it must not
// win a place by being the only one left. For the same reason the row is not
// topped up: a short join gives a short row, and a low score never enters.
std::vector<const Movie*> topRatedList(const std::vector<const Movie*>& unique, Rng& rng)
{
    std::vector<const Movie*> liked;
    std::vector<const Movie*> zapped;
    for (const Movie* movie : unique) {
        if (movie->likes > 0)
            liked.push_back(movie);
        if (movie->zapAmount > 0)
            zapped.push_back(movie);
    }

    std::sort(liked.begin(), liked.end(), byLikes);
    std::sort(zapped.begin(), zapped.end(), byZaps);

    const size_t cutLikes = std::max<size_t>(1, liked.size() / 4);
    const size_t cutZaps = std::max<size_t>(1, zapped.size() / 4);

    std::set<std::string> seen;
    std::vector<const Movie*> pool;
    for (size_t i = 0; i < liked.size() && i < cutLikes; i++) {
        if (seen.insert(keyOf(*liked[i])).second)
            pool.push_back(liked[i]);
    }
    for (size_t i = 0; i < zapped.size() && i < cutZaps; i++) {
        if (seen.insert(keyOf(*zapped[i])).second)
            pool.push_back(zapped[i]);
    }

    // The pick of the six hours, so the row is not the same order every time.
    shuffle(pool, rng);
    if (static_cast<int>(pool.size()) > kShelfSize)
        pool.resize(static_cast<size_t>(kShelfSize));
    return pool;
}

std::vector<Shelf> genreShelves(const std::vector<const Movie*>& unique, Rng& rng)
{
    std::map<std::string, std::vector<const Movie*>> byGenre;
    for (const auto* movie : unique) {
        std::set<std::string> once;
        for (const auto& genre : movie->genres) {
            if (genre.empty() || !once.insert(genre).second)
                continue;
            byGenre[genre].push_back(movie);
        }
    }

    std::vector<std::string> names;
    for (const auto& item : byGenre) {
        if (static_cast<int>(item.second.size()) >= kMinGenreMovies)
            names.push_back(item.first);
    }

    // A fixed start order, so the bucket alone decides the rest.
    std::sort(names.begin(), names.end());
    shuffle(names, rng);
    if (static_cast<int>(names.size()) > kGenreShelves)
        names.resize(static_cast<size_t>(kGenreShelves));

    std::vector<Shelf> shelves;
    for (const auto& name : names) {
        std::vector<const Movie*> picks = byGenre[name];
        // Each row shuffles from its own start, so two genres are not in step.
        Rng rowRng(rng.next() ^ hashName(name));
        shuffle(picks, rowRng);
        if (static_cast<int>(picks.size()) > kShelfSize)
            picks.resize(static_cast<size_t>(kShelfSize));

        Shelf shelf;
        shelf.kind = ShelfKind::Genre;
        shelf.title = name;
        shelf.movies = std::move(picks);
        shelves.push_back(std::move(shelf));
    }
    return shelves;
}

}  // namespace

int64_t bucketFor(int64_t unixSeconds)
{
    if (unixSeconds < 0)
        return 0;
    return unixSeconds / kBucketSeconds;
}

std::vector<Shelf> build(const std::vector<Movie>& movies, const watchstate::Store& store,
    int64_t bucket)
{
    std::vector<Shelf> shelves;
    if (movies.empty())
        return shelves;

    const std::vector<const Movie*> unique = uniqueByKey(movies);

    // Continue first, always: the screen is there to take the viewer back to
    // the film they stopped, even if that is one film.
    std::vector<const Movie*> resume = continueList(movies, store);
    if (!resume.empty()) {
        Shelf shelf;
        shelf.kind = ShelfKind::Continue;
        shelf.title = "Continue watching";
        shelf.movies = std::move(resume);
        shelves.push_back(std::move(shelf));
    }

    // Then the stars: a favorite is the viewer's own choice.
    std::vector<const Movie*> starred = favoriteList(unique, store);
    if (!starred.empty()) {
        Shelf shelf;
        shelf.kind = ShelfKind::Favorites;
        shelf.title = "Favorites";
        shelf.movies = std::move(starred);
        shelves.push_back(std::move(shelf));
    }

    std::vector<const Movie*> newest = newestList(unique);
    if (!newest.empty()) {
        Shelf shelf;
        shelf.kind = ShelfKind::Newest;
        shelf.title = "Newest";
        shelf.movies = std::move(newest);
        shelves.push_back(std::move(shelf));
    }

    // One generator for the whole screen, started by the bucket. Every random
    // shelf takes its numbers from it in a fixed order, so the result is the
    // same each time the screen is built inside the same six hours.
    Rng rng(static_cast<uint64_t>(bucket) * 0x9e3779b97f4a7c15ULL + 0x5bf0363500000001ULL);

    std::vector<const Movie*> top = topRatedList(unique, rng);
    if (!top.empty()) {
        Shelf shelf;
        shelf.kind = ShelfKind::TopRated;
        shelf.title = "Top rated";
        shelf.movies = std::move(top);
        shelves.push_back(std::move(shelf));
    }

    for (auto& shelf : genreShelves(unique, rng))
        shelves.push_back(std::move(shelf));

    return shelves;
}

}  // namespace moviearchive::home
