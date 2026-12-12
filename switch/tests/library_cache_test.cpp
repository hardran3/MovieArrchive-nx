// Host test for core/library_cache: round trip, merge and the age text.
#include <cassert>
#include <cstdio>
#include <string>

#include "core/library_cache.hpp"

using namespace moviearchive;

namespace {

Movie makeMovie(const std::string& id, const std::string& title, int64_t createdAt, int likes)
{
    Movie movie;
    movie.id = id;
    movie.title = title;
    movie.year = "2003";
    movie.coverImage = "https://archive.org/cover.jpg";
    movie.videoUrl = "https://archive.org/video.mp4";
    movie.isYouTube = false;
    movie.genres = {"Documentary", "History"};
    movie.createdAt = createdAt;
    movie.pubkey = "abc123";
    movie.likes = likes;
    movie.zapAmount = 21;
    movie.curator = CuratorProfile{"curator", "https://p/b.jpg", "curator@getalby.com", "about text"};
    return movie;
}

}  // namespace

int main()
{
    const std::string path = "build/test-library.json";
    std::remove(path.c_str());

    librarycache::Snapshot missing;
    assert(!librarycache::load(path, missing));

    librarycache::Snapshot saved;
    saved.movies = {makeMovie("a", "Alpha", 100, 3), makeMovie("b", "Beta", 200, 0)};
    saved.profiles["abc123"] = "{\"name\":\"Curator\"}";
    saved.newestNote = 200;
    saved.savedAt = 1000;
    assert(librarycache::save(path, saved));

    librarycache::Snapshot loaded;
    assert(librarycache::load(path, loaded));
    assert(loaded.movies.size() == 2);
    assert(loaded.movies[0].id == "a");
    assert(loaded.movies[0].title == "Alpha");
    assert(loaded.movies[0].genres.size() == 2);
    assert(loaded.movies[0].genres[1] == "History");
    assert(loaded.movies[0].likes == 3);
    assert(loaded.movies[0].zapAmount == 21);
    assert(loaded.movies[0].curator.has_value());
    assert(loaded.movies[0].curator->lud16 == "curator@getalby.com");
    assert(loaded.profiles.at("abc123") == "{\"name\":\"Curator\"}");
    assert(loaded.savedAt == 1000);
    assert(loaded.newestNote == 200);
    std::printf("cache: round trip keeps every field\n");

    // A newer fetch with one note keeps the older ones and sorts newest first.
    librarycache::Snapshot older;
    older.movies = {makeMovie("c", "Gamma", 50, 1)};
    older.profiles["other"] = "{}";
    older.newestNote = 50;

    librarycache::Snapshot newer;
    newer.movies = {makeMovie("d", "Delta", 300, 9)};
    newer.newestNote = 300;

    librarycache::merge(older, newer);
    assert(newer.movies.size() == 2);
    assert(newer.movies[0].id == "d");
    assert(newer.movies[1].id == "c");
    assert(newer.profiles.count("other") == 1);
    assert(newer.newestNote == 300);
    std::printf("cache: merge keeps old notes and sorts by date\n");

    // The same id from the network wins over the cached copy.
    librarycache::Snapshot oldCopy;
    oldCopy.movies = {makeMovie("a", "Old title", 100, 1)};
    oldCopy.newestNote = 100;

    librarycache::Snapshot freshCopy;
    freshCopy.movies = {makeMovie("a", "New title", 100, 7)};
    freshCopy.newestNote = 100;

    librarycache::merge(oldCopy, freshCopy);
    assert(freshCopy.movies.size() == 1);
    assert(freshCopy.movies[0].title == "New title");
    assert(freshCopy.movies[0].likes == 7);
    std::printf("cache: merge keeps the new copy of the same note\n");

    assert(librarycache::describeAge(0, 5000) == "never");
    assert(librarycache::describeAge(4990, 5000) == "just now");
    assert(librarycache::describeAge(4700, 5000) == "5 min ago");
    assert(librarycache::describeAge(1400, 5000) == "1 h ago");
    assert(librarycache::describeAge(1, 172801) == "2 d ago");
    std::printf("cache: age text\n");

    // A second save over the file that is there keeps the new list. The console
    // refuses a rename onto an existing file, so this is the case that matters.
    librarycache::Snapshot second;
    second.movies = {makeMovie("e", "Echo", 400, 2)};
    second.newestNote = 400;
    second.savedAt = 2000;
    assert(librarycache::save(path, second));
    librarycache::Snapshot reloaded;
    assert(librarycache::load(path, reloaded));
    assert(reloaded.movies.size() == 1);
    assert(reloaded.movies[0].id == "e");
    assert(reloaded.movies[0].title == "Echo");
    assert(reloaded.savedAt == 2000);
    std::printf("cache: a second save over the old file keeps the new list\n");

    // A broken file must not take the app down.
    std::FILE* broken = std::fopen(path.c_str(), "wb");
    assert(broken != nullptr);
    std::fputs("{ not json", broken);
    std::fclose(broken);
    librarycache::Snapshot fromBroken;
    assert(!librarycache::load(path, fromBroken));
    std::printf("cache: broken file is refused\n");

    std::remove(path.c_str());
    std::printf("library_cache: all checks passed\n");
    return 0;
}
