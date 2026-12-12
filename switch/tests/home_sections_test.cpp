// Host test for core/home_sections: the shelf order, the caps, one note per
// video, the Continue shelf, the top cut, the genre threshold and the six hour
// bucket.
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>

#include "core/home_sections.hpp"

using namespace moviearchive;

namespace {

Movie makeMovie(const std::string& id, int64_t createdAt, int likes, int zaps,
    const std::vector<std::string>& genres = {}, const std::string& youtubeId = "")
{
    Movie movie;
    movie.id = id;
    movie.createdAt = createdAt;
    movie.likes = likes;
    movie.zapAmount = zaps;
    movie.genres = genres;
    movie.youtubeId = youtubeId;
    if (youtubeId.empty())
        movie.videoUrl = "https://example.test/" + id + ".mp4";
    movie.title = id;
    return movie;
}

watchstate::Entry makeEntry(const std::string& key, double position, int64_t updatedAt,
    bool watched = false)
{
    watchstate::Entry entry;
    entry.key = key;
    entry.position = position;
    entry.duration = 3600.0;
    entry.updatedAt = updatedAt;
    entry.watched = watched;
    return entry;
}

// Every shelf title and the ids in it, so two builds can be compared.
std::string signature(const std::vector<home::Shelf>& shelves)
{
    std::string text;
    for (const auto& shelf : shelves) {
        text += "[" + shelf.title + "]";
        for (const auto* movie : shelf.movies)
            text += movie->id + ",";
    }
    return text;
}

int countKind(const std::vector<home::Shelf>& shelves, home::ShelfKind kind)
{
    int count = 0;
    for (const auto& shelf : shelves) {
        if (shelf.kind == kind)
            count += 1;
    }
    return count;
}

const home::Shelf* findShelf(const std::vector<home::Shelf>& shelves, home::ShelfKind kind)
{
    for (const auto& shelf : shelves) {
        if (shelf.kind == kind)
            return &shelf;
    }
    return nullptr;
}

bool shelfHas(const home::Shelf& shelf, const std::string& id)
{
    for (const auto* movie : shelf.movies) {
        if (movie->id == id)
            return true;
    }
    return false;
}

std::vector<std::string> idsOf(const home::Shelf& shelf)
{
    std::vector<std::string> ids;
    for (const auto* movie : shelf.movies)
        ids.push_back(movie->id);
    return ids;
}

}  // namespace

int main()
{
    // The bucket is six hours long and never negative.
    assert(home::bucketFor(0) == 0);
    assert(home::bucketFor(21599) == 0);
    assert(home::bucketFor(21600) == 1);
    assert(home::bucketFor(-5) == 0);
    std::printf("home: the bucket is six hours\n");

    // An empty library has no shelves, so the screen shows nothing.
    assert(home::build({}, {}, 0).empty());
    std::printf("home: an empty library gives no shelves\n");

    // 30 films in one genre: Newest, then Top rated, then the genre shelf.
    std::vector<Movie> movies;
    for (int i = 0; i < 30; i++)
        movies.push_back(makeMovie("m" + std::to_string(i), i, i, i, {"Action"}));

    const std::vector<home::Shelf> shelves = home::build(movies, {}, 100);
    assert(shelves.size() == 3);
    assert(shelves[0].kind == home::ShelfKind::Newest);
    assert(shelves[1].kind == home::ShelfKind::TopRated);
    assert(shelves[2].kind == home::ShelfKind::Genre);
    assert(shelves[0].title == "Newest");
    assert(shelves[1].title == "Top rated");
    assert(shelves[2].title == "Action");
    std::printf("home: Newest, Top rated, then the genre shelves\n");

    // No Continue shelf without a saved place, and the fixed order holds.
    assert(countKind(shelves, home::ShelfKind::Continue) == 0);

    // Every shelf holds 10 covers at most. Top rated can be shorter: likes and
    // zaps point at the same 7 films here, so its join holds 7.
    for (const auto& shelf : shelves)
        assert(static_cast<int>(shelf.movies.size()) <= home::kShelfSize);
    assert(static_cast<int>(shelves[0].movies.size()) == home::kShelfSize);
    assert(static_cast<int>(shelves[2].movies.size()) == home::kShelfSize);
    assert(static_cast<int>(shelves[1].movies.size()) == 7);
    std::printf("home: 10 covers a shelf, at most\n");

    // Newest is the 10 newest, newest first.
    assert(shelves[0].movies.front()->id == "m29");
    assert(shelves[0].movies.back()->id == "m20");
    std::printf("home: Newest is the 10 newest notes\n");

    // The genre shelf holds only films of that genre.
    for (const auto* movie : shelves[2].movies) {
        bool found = false;
        for (const auto& genre : movie->genres)
            found = found || genre == "Action";
        assert(found);
    }
    std::printf("home: a genre shelf holds that genre only\n");

    // One video, one cover: a repost does not fill the shelf twice.
    {
        std::vector<Movie> reposted;
        for (int i = 0; i < 11; i++)
            reposted.push_back(makeMovie("n" + std::to_string(i), i, i, i, {}, "yt" + std::to_string(i)));
        // A newer note with the same video as n0.
        reposted.push_back(makeMovie("n0copy", 1000, 0, 0, {}, "yt0"));

        const std::vector<home::Shelf> picked = home::build(reposted, {}, 100);
        const home::Shelf* newest = findShelf(picked, home::ShelfKind::Newest);
        assert(newest != nullptr);
        assert(static_cast<int>(newest->movies.size()) == home::kShelfSize);

        for (size_t i = 0; i < newest->movies.size(); i++) {
            for (size_t j = i + 1; j < newest->movies.size(); j++) {
                assert(watchstate::keyFor(*newest->movies[i])
                    != watchstate::keyFor(*newest->movies[j]));
            }
        }
        std::printf("home: a reposted video shows once\n");
    }

    // The Continue shelf: the newest place first, and nothing useless.
    {
        std::vector<Movie> library;
        for (int i = 0; i < 12; i++)
            library.push_back(makeMovie("c" + std::to_string(i), i, 0, 0));

        watchstate::Store store;
        store.entries.push_back(makeEntry("https://example.test/c0.mp4", 100.0, 500));
        store.entries.push_back(makeEntry("https://example.test/c1.mp4", 40.0, 900));
        // A place of 16 s counts: there is no minimum, because the whole point
        // of the shelf is to get back to the film.
        store.entries.push_back(makeEntry("https://example.test/c2.mp4", 16.0, 600));
        store.entries.push_back(makeEntry("https://example.test/c3.mp4", 300.0, 800, true));  // seen
        store.entries.push_back(makeEntry("https://example.test/gone.mp4", 300.0, 900));  // left
        store.entries.push_back(makeEntry("https://example.test/c4.mp4", 2000.0, 700));
        store.entries.push_back(makeEntry("https://example.test/c5.mp4", 0.0, 950));  // no place
        // 99% of a 3600 s film: nearly done, so the detail screen starts it again
        // and the shelf must not offer it.
        store.entries.push_back(makeEntry("https://example.test/c6.mp4", 3590.0, 990));

        // The shelf and the detail screen ask the same rule, so every film here
        // offers Continue at its place.
        const std::vector<home::Shelf> picked = home::build(library, store, 100);
        assert(picked[0].kind == home::ShelfKind::Continue);
        assert(picked[0].title == "Continue watching");
        assert(idsOf(picked[0]) == (std::vector<std::string> {"c1", "c4", "c2", "c0"}));
        for (const auto* movie : picked[0].movies) {
            const std::string key = watchstate::keyFor(*movie);
            const watchstate::Entry* entry = watchstate::find(store, key);
            assert(entry != nullptr);
            assert(watchstate::resumePosition(store, key) == entry->position);
        }
        assert(watchstate::resumePosition(store, "https://example.test/c6.mp4") == 0.0);
        std::printf("home: Continue is the newest place first, and skips seen, empty and the near end\n");

        // The cap holds when more films are in progress.
        watchstate::Store many;
        for (int i = 0; i < 12; i++)
            many.entries.push_back(makeEntry("https://example.test/c" + std::to_string(i) + ".mp4",
                100.0 + i, 100 + i));
        const std::vector<home::Shelf> capped = home::build(library, many, 100);
        assert(capped[0].kind == home::ShelfKind::Continue);
        assert(static_cast<int>(capped[0].movies.size()) == home::kShelfSize);
        assert(capped[0].movies.front()->id == "c11");
        std::printf("home: Continue stops at 10 covers\n");
    }

    // The Favorites shelf: at the top, the newest star first, and a star whose
    // film has left the library is skipped.
    {
        std::vector<Movie> library;
        for (int i = 0; i < 14; i++)
            library.push_back(makeMovie("f" + std::to_string(i), i, 1, 1));

        watchstate::Store store;
        for (int i = 0; i < 14; i++) {
            watchstate::Entry entry = makeEntry(
                "https://example.test/f" + std::to_string(i) + ".mp4", 100.0, 1000 + i);
            entry.favorite = i % 2 == 0;  // f0, f2, ... f12
            store.entries.push_back(entry);
        }
        // The newest star, and a star whose film is gone from the library.
        store.entries[13].favorite = true;
        store.entries[13].updatedAt = 100000;
        watchstate::Entry gone = makeEntry("https://example.test/gone.mp4", 0.0, 200000);
        gone.favorite = true;
        store.entries.push_back(gone);

        // Continue is always first; Favorites sits right after it.
        const std::vector<home::Shelf> picked = home::build(library, store, 100);
        assert(picked[0].kind == home::ShelfKind::Continue);
        assert(picked[1].kind == home::ShelfKind::Favorites);
        assert(picked[1].title == "Favorites");
        assert(picked[1].movies.front()->id == "f13");
        assert(picked[1].movies.size() == 8);
        assert(!shelfHas(picked[1], "f1"));  // not starred
        std::printf("home: Favorites follows Continue, with the newest star first\n");

        // 10 covers at most.
        watchstate::Store manyStars;
        for (int i = 0; i < 14; i++) {
            watchstate::Entry entry = makeEntry(
                "https://example.test/f" + std::to_string(i) + ".mp4", 100.0, 100 + i);
            entry.favorite = true;
            manyStars.entries.push_back(entry);
        }
        const std::vector<home::Shelf> capped = home::build(library, manyStars, 100);
        const home::Shelf* cappedStars = findShelf(capped, home::ShelfKind::Favorites);
        assert(cappedStars != nullptr);
        assert(static_cast<int>(cappedStars->movies.size()) == home::kShelfSize);
        assert(cappedStars->movies.front()->id == "f13");

        // No stars, no shelf.
        const std::vector<home::Shelf> plain = home::build(library, {}, 100);
        assert(findShelf(plain, home::ShelfKind::Favorites) == nullptr);
        std::printf("home: no stars, no Favorites shelf\n");
    }

    // A film with no like and no zap is never in the top rated row, even when
    // that leaves the row nearly empty.
    {
        std::vector<Movie> small;
        for (int i = 0; i < 8; i++)
            small.push_back(makeMovie("s" + std::to_string(i), i, i * 10, 0));
        const std::vector<home::Shelf> picked = home::build(small, {}, 100);
        const home::Shelf* top = findShelf(picked, home::ShelfKind::TopRated);
        assert(top != nullptr);
        // Seven films have likes, so the top quarter is one film: s7.
        assert(top->movies.size() == 1);
        assert(top->movies.front()->id == "s7");
        assert(!shelfHas(*top, "s0"));
        std::printf("home: Top rated skips a film with no like and no zap\n");
    }

    // 40 films: only the best quarter by likes or by zaps can be picked.
    {
        std::vector<Movie> many;
        for (int i = 0; i < 40; i++)
            many.push_back(makeMovie("t" + std::to_string(i), i, i, i < 20 ? i : 0));

        const std::vector<home::Shelf> picked = home::build(many, {}, 100);
        const home::Shelf* top = findShelf(picked, home::ShelfKind::TopRated);
        assert(top != nullptr);
        assert(static_cast<int>(top->movies.size()) == home::kShelfSize);
        // 39 films have likes, so its quarter is 9: t39 down to t31. 19 films
        // have zaps, so its quarter is 4: t19 down to t16.
        for (const auto* movie : top->movies) {
            const bool topLikes = movie->likes >= 31;
            const bool topZaps = movie->zapAmount >= 16;
            assert(topLikes || topZaps);
        }
        // The film with no like and no zap never shows, and neither does a low
        // score, which used to come in when the row was topped up.
        assert(!shelfHas(*top, "t0"));
        assert(!shelfHas(*top, "t5"));
        std::printf("home: Top rated is the top quarter by likes and by zaps, joined\n");
    }

    // The genre shelves: 10 films needed, 6 shelves at most.
    {
        std::vector<Movie> many;
        int counter = 0;
        for (int genre = 0; genre < 8; genre++) {
            const std::string name = "G" + std::to_string(genre);
            for (int i = 0; i < 10; i++) {
                many.push_back(makeMovie("cat" + std::to_string(counter), counter, 0, 0, {name}));
                counter += 1;
            }
        }
        const std::vector<home::Shelf> picked = home::build(many, {}, 100);
        assert(countKind(picked, home::ShelfKind::Genre) == home::kGenreShelves);
        for (const auto& shelf : picked) {
            if (shelf.kind != home::ShelfKind::Genre)
                continue;
            assert(static_cast<int>(shelf.movies.size()) == home::kShelfSize);
            for (const auto* movie : shelf.movies) {
                bool found = false;
                for (const auto& genre : movie->genres)
                    found = found || genre == shelf.title;
                assert(found);
            }
        }
        std::printf("home: 6 genre shelves, each with 10 covers of that genre\n");

        // A row of only rated films: with two of them the join is two, and the
        // row stays two rather than fill up with unrated films.
        std::vector<Movie> fewRated;
        for (int i = 0; i < 20; i++)
            fewRated.push_back(makeMovie("u" + std::to_string(i), i, i < 18 ? 0 : 10 + i, 0));
        const std::vector<home::Shelf> rated = home::build(fewRated, {}, 100);
        const home::Shelf* ratedTop = findShelf(rated, home::ShelfKind::TopRated);
        assert(ratedTop != nullptr);
        // Two films have likes, and a quarter of two is 0, so the cut is one.
        assert(ratedTop->movies.size() == 1);
        assert(shelfHas(*ratedTop, "u19"));
        assert(!shelfHas(*ratedTop, "u0"));
        std::printf("home: a short Top rated row stays short\n");

        // Nine films in a genre is not enough for a shelf.
        std::vector<Movie> few;
        for (int i = 0; i < 9; i++)
            few.push_back(makeMovie("r" + std::to_string(i), i, 0, 0, {"Rare"}));
        const std::vector<home::Shelf> without = home::build(few, {}, 100);
        assert(countKind(without, home::ShelfKind::Genre) == 0);
        std::printf("home: a genre under %d films gets no shelf\n", home::kMinGenreMovies);
    }

    // The same bucket gives the same shelves, and a later bucket moves them.
    {
        std::vector<Movie> many;
        for (int i = 0; i < 60; i++)
            many.push_back(makeMovie("b" + std::to_string(i), i, i % 7, i % 5, {"Action", "Drama"}));

        const std::string first = signature(home::build(many, {}, 7));
        const std::string again = signature(home::build(many, {}, 7));
        assert(first == again);
        std::printf("home: one bucket gives the same shelves every time\n");

        bool moved = false;
        for (int bucket = 8; bucket <= 13; bucket++) {
            if (signature(home::build(many, {}, bucket)) != first)
                moved = true;
        }
        assert(moved);
        std::printf("home: the next bucket moves the random shelves\n");
    }

    std::printf("all home section tests passed\n");
    return 0;
}
