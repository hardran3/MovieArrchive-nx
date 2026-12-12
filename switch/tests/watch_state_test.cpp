// Host test for core/watch_state: the key, a good file, a broken file, a
// missing file, the resume rule and the size cap.
#include <cassert>
#include <cstdio>
#include <string>

#include "core/watch_state.hpp"

using namespace moviearchive;

namespace {

void writeFile(const std::string& path, const std::string& text)
{
    std::FILE* file = std::fopen(path.c_str(), "wb");
    assert(file != nullptr);
    std::fwrite(text.data(), 1, text.size(), file);
    std::fclose(file);
}

Movie makeMovie(const std::string& id, const std::string& video, const std::string& ytid)
{
    Movie movie;
    movie.id = id;
    movie.videoUrl = video;
    movie.youtubeId = ytid;
    return movie;
}

}  // namespace

int main()
{
    const std::string path = "build/test-watch-state.json";
    std::remove(path.c_str());

    // The key: YouTube id first, then the link, then the note id.
    assert(watchstate::keyFor(makeMovie("note1", "https://a/f.mp4", "dQw4w9WgXcQ"))
        == "dQw4w9WgXcQ");
    assert(watchstate::keyFor(makeMovie("note1", "https://a/f.mp4", "")) == "https://a/f.mp4");
    assert(watchstate::keyFor(makeMovie("note1", "", "")) == "note1");
    std::printf("watch: key prefers the video id, then the link, then the note\n");

    // Missing file: no error text, just an empty store.
    watchstate::Store missing;
    assert(!watchstate::load(path, missing));
    assert(missing.entries.empty());
    std::printf("watch: a missing file loads as an empty store\n");

    // Round trip of every field.
    watchstate::Store saved;
    watchstate::Entry& first = watchstate::findOrAdd(saved, "dQw4w9WgXcQ", 1000);
    first.position = 754.5;
    first.duration = 3600.0;
    first.favorite = true;
    watchstate::Entry& second = watchstate::findOrAdd(saved, "https://a/f.mp4", 2000);
    second.position = 3590.0;
    second.duration = 3600.0;
    second.watched = true;
    assert(saved.entries.size() == 2);
    assert(watchstate::save(path, saved));

    watchstate::Store loaded;
    assert(watchstate::load(path, loaded));
    assert(loaded.entries.size() == 2);
    const watchstate::Entry* loadedFirst = watchstate::find(loaded, "dQw4w9WgXcQ");
    assert(loadedFirst != nullptr);
    assert(loadedFirst->position == 754.5);
    assert(loadedFirst->duration == 3600.0);
    assert(loadedFirst->favorite);
    assert(!loadedFirst->watched);
    assert(loadedFirst->updatedAt == 1000);
    const watchstate::Entry* loadedSecond = watchstate::find(loaded, "https://a/f.mp4");
    assert(loadedSecond != nullptr && loadedSecond->watched);
    std::printf("watch: round trip keeps every field\n");

    // A second save over the file that is already there: the place moves on.
    watchstate::findOrAdd(loaded, "dQw4w9WgXcQ", 3000).position = 900.0;
    assert(watchstate::save(path, loaded));
    assert(watchstate::lastSaveError().empty());
    watchstate::Store resaved;
    assert(watchstate::load(path, resaved));
    assert(watchstate::find(resaved, "dQw4w9WgXcQ")->position == 900.0);
    std::printf("watch: a save over the old file keeps the new place\n");

    // Broken file: a load fails and leaves nothing behind.
    writeFile(path, "{ this is not json");
    watchstate::Store broken;
    assert(!watchstate::load(path, broken));
    assert(broken.entries.empty());
    std::printf("watch: a broken file loads as an empty store\n");

    // A file from another version, and a record with no key, are skipped
    // without losing the good records.
    writeFile(path,
        "{\"v\":1,\"entries\":["
        "{\"key\":\"\",\"position\":10},"
        "{\"key\":\"good\",\"position\":120,\"duration\":600,\"favorite\":true},"
        "{\"key\":\"neg\",\"position\":-50,\"duration\":-1},"
        "{\"position\":5}]}");
    watchstate::Store mixed;
    assert(watchstate::load(path, mixed));
    assert(mixed.entries.size() == 2);
    const watchstate::Entry* good = watchstate::find(mixed, "good");
    assert(good != nullptr && good->position == 120.0 && good->favorite);
    const watchstate::Entry* neg = watchstate::find(mixed, "neg");
    assert(neg != nullptr && neg->position == 0.0 && neg->duration == 0.0);
    std::printf("watch: records without a key are skipped, bad numbers are cut\n");

    writeFile(path, "{\"v\":2,\"entries\":[{\"key\":\"x\"}]}");
    watchstate::Store otherVersion;
    assert(!watchstate::load(path, otherVersion));
    std::printf("watch: a file from another version is not read\n");

    // The resume rule.
    watchstate::Store rule;
    watchstate::Entry& shortOne = watchstate::findOrAdd(rule, "short", 1);
    shortOne.position = 20.0;
    shortOne.duration = 3600.0;
    watchstate::Entry& middle = watchstate::findOrAdd(rule, "middle", 1);
    middle.position = 900.0;
    middle.duration = 3600.0;
    watchstate::Entry& almostDone = watchstate::findOrAdd(rule, "almost", 1);
    almostDone.position = 3500.0;
    almostDone.duration = 3600.0;
    watchstate::Entry& done = watchstate::findOrAdd(rule, "done", 1);
    done.position = 900.0;
    done.duration = 3600.0;
    done.watched = true;

    watchstate::Entry& none = watchstate::findOrAdd(rule, "none", 1);
    none.position = 0.0;
    none.duration = 3600.0;

    // Any place above 0 s resumes, however early: the Continue shelf shows the
    // same films, so the two must agree.
    assert(watchstate::resumePosition(rule, "short") == 20.0);
    assert(watchstate::resumePosition(rule, "middle") == 900.0);
    assert(watchstate::resumePosition(rule, "almost") == 0.0);
    assert(watchstate::resumePosition(rule, "done") == 0.0);
    assert(watchstate::resumePosition(rule, "none") == 0.0);
    assert(watchstate::resumePosition(rule, "nothere") == 0.0);

    assert(watchstate::canResume(*watchstate::find(rule, "short")));
    assert(watchstate::canResume(*watchstate::find(rule, "middle")));
    assert(!watchstate::canResume(*watchstate::find(rule, "almost")));
    assert(!watchstate::canResume(*watchstate::find(rule, "done")));
    assert(!watchstate::canResume(*watchstate::find(rule, "none")));
    std::printf("watch: resume takes any place above 0, and skips the near end and seen films\n");

    // findOrAdd gives one record per key and moves its time.
    watchstate::Store one;
    watchstate::findOrAdd(one, "k", 10);
    watchstate::Entry& again = watchstate::findOrAdd(one, "k", 30);
    again.favorite = true;
    assert(one.entries.size() == 1);
    assert(one.entries[0].updatedAt == 30);
    assert(one.entries[0].favorite);
    std::printf("watch: one record per key, with the newer time\n");

    // The cap keeps the newest records.
    watchstate::Store many;
    for (int i = 0; i < watchstate::kMaxEntries + 20; i++)
        watchstate::findOrAdd(many, "k" + std::to_string(i), i);
    watchstate::prune(many);
    assert(static_cast<int>(many.entries.size()) == watchstate::kMaxEntries);
    assert(watchstate::find(many, "k0") == nullptr);
    assert(watchstate::find(many, "k" + std::to_string(watchstate::kMaxEntries + 19)) != nullptr);
    std::printf("watch: the cap keeps the %d newest records\n", watchstate::kMaxEntries);

    // An old favorite survives the cap, and the other old records still fall
    // away, so a star outlives the place it was saved with.
    watchstate::Store starred;
    for (int i = 0; i < watchstate::kMaxEntries + 20; i++)
        watchstate::findOrAdd(starred, "old" + std::to_string(i), i);
    watchstate::findOrAdd(starred, "old0", 0).favorite = true;
    watchstate::findOrAdd(starred, "old1", 1).favorite = true;
    // The newest movie is not a favorite: it keeps its place.
    watchstate::findOrAdd(starred, "new", 100000);
    watchstate::prune(starred);

    assert(static_cast<int>(starred.entries.size()) == watchstate::kMaxEntries);
    assert(watchstate::find(starred, "old0") != nullptr);
    assert(watchstate::find(starred, "old1") != nullptr);
    assert(watchstate::find(starred, "old0")->favorite);
    assert(watchstate::find(starred, "new") != nullptr);
    // The oldest record that is not a star is gone: the cap still bites.
    assert(watchstate::find(starred, "old2") == nullptr);
    std::printf("watch: the cap keeps every starred film\n");

    // More stars than the cap: all of them stay.
    watchstate::Store allStarred;
    for (int i = 0; i < watchstate::kMaxEntries + 5; i++)
        watchstate::findOrAdd(allStarred, "s" + std::to_string(i), i).favorite = true;
    watchstate::prune(allStarred);
    assert(static_cast<int>(allStarred.entries.size()) == watchstate::kMaxEntries + 5);
    std::printf("watch: a file of only stars keeps them all\n");

    std::remove(path.c_str());
    std::remove((path + ".tmp").c_str());
    std::printf("all watch state tests passed\n");
    return 0;
}
