#include "core/watch_state.hpp"

#include <json.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <ctime>
#include <iterator>
#include <sys/stat.h>

namespace moviearchive::watchstate {
namespace {

using Json = nlohmann::json;

constexpr int kFormatVersion = 1;

// Why the last save() gave up, for the log. A save that fails in silence loses
// every place the viewer left.
std::string gLastSaveError;

void makeParentDirectories(const std::string& path)
{
    const size_t lastSlash = path.rfind('/');
    if (lastSlash == std::string::npos || lastSlash == 0)
        return;

    size_t start = 0;
    while (start <= lastSlash) {
        const size_t slash = path.find('/', start);
        if (slash == std::string::npos || slash > lastSlash)
            break;

        const std::string current = path.substr(0, slash);
        if (!current.empty() && current.back() != ':')
            mkdir(current.c_str(), 0777);
        start = slash + 1;
    }
}

std::string stringField(const Json& j, const char* name)
{
    const auto it = j.find(name);
    if (it == j.end() || !it->is_string())
        return {};
    return it->get<std::string>();
}

double numberField(const Json& j, const char* name)
{
    const auto it = j.find(name);
    if (it == j.end() || !it->is_number())
        return 0.0;
    return it->get<double>();
}

bool boolField(const Json& j, const char* name)
{
    const auto it = j.find(name);
    if (it == j.end() || !it->is_boolean())
        return false;
    return it->get<bool>();
}

Entry entryFromJson(const Json& j)
{
    Entry entry;
    entry.key = stringField(j, "key");
    entry.position = numberField(j, "position");
    entry.duration = numberField(j, "duration");
    entry.watched = boolField(j, "watched");
    entry.favorite = boolField(j, "favorite");

    const auto updated = j.find("updated");
    if (updated != j.end() && updated->is_number_integer())
        entry.updatedAt = updated->get<int64_t>();

    // A broken record must not put the player at a negative or silly place.
    if (entry.position < 0.0)
        entry.position = 0.0;
    if (entry.duration < 0.0)
        entry.duration = 0.0;
    return entry;
}

}  // namespace

const char* defaultPath() { return "sdmc:/switch/MovieArchive/state.json"; }

std::string keyFor(const Movie& movie)
{
    if (!movie.youtubeId.empty())
        return movie.youtubeId;
    if (!movie.videoUrl.empty())
        return movie.videoUrl;
    return movie.id;
}

bool load(const std::string& path, Store& out)
{
    out = Store();

    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr)
        return false;

    std::string text;
    char buffer[8192];
    size_t read = 0;
    while ((read = std::fread(buffer, 1, sizeof(buffer), file)) > 0)
        text.append(buffer, read);
    std::fclose(file);

    if (text.empty())
        return false;

    const Json j = Json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object())
        return false;
    if (j.value("v", 0) != kFormatVersion)
        return false;

    const auto entries = j.find("entries");
    if (entries == j.end() || !entries->is_array())
        return false;

    for (const auto& item : *entries) {
        if (!item.is_object())
            continue;
        Entry entry = entryFromJson(item);
        if (entry.key.empty())
            continue;
        out.entries.push_back(std::move(entry));
    }
    return true;
}

bool save(const std::string& path, const Store& store)
{
    makeParentDirectories(path);
    gLastSaveError.clear();

    Json j;
    j["v"] = kFormatVersion;
    j["entries"] = Json::array();
    for (const auto& entry : store.entries) {
        Json item;
        item["key"] = entry.key;
        item["position"] = entry.position;
        item["duration"] = entry.duration;
        item["watched"] = entry.watched;
        item["favorite"] = entry.favorite;
        item["updated"] = entry.updatedAt;
        j["entries"].push_back(std::move(item));
    }

    const std::string text = j.dump();
    const std::string temp = path + ".tmp";
    std::FILE* file = std::fopen(temp.c_str(), "wb");
    if (file == nullptr) {
        gLastSaveError = "cannot open " + temp;
        return false;
    }

    const size_t written = std::fwrite(text.data(), 1, text.size(), file);
    std::fclose(file);

    if (written != text.size()) {
        std::remove(temp.c_str());
        gLastSaveError = "short write to " + temp;
        return false;
    }

    // The file service of the console refuses to rename a file onto one that is
    // already there, so the old file goes first. The state is small, so this
    // costs one write.
    std::remove(path.c_str());
    if (std::rename(temp.c_str(), path.c_str()) == 0)
        return true;

    // Still refused: write the file straight, so the place is not lost.
    std::remove(temp.c_str());
    std::FILE* direct = std::fopen(path.c_str(), "wb");
    if (direct == nullptr) {
        gLastSaveError = "cannot open " + path;
        return false;
    }
    const size_t again = std::fwrite(text.data(), 1, text.size(), direct);
    std::fclose(direct);
    if (again != text.size()) {
        gLastSaveError = "short write to " + path;
        return false;
    }
    return true;
}

const Entry* find(const Store& store, const std::string& key)
{
    for (const auto& entry : store.entries) {
        if (entry.key == key)
            return &entry;
    }
    return nullptr;
}

Entry& findOrAdd(Store& store, const std::string& key, int64_t now)
{
    for (auto& entry : store.entries) {
        if (entry.key == key) {
            entry.updatedAt = now;
            return entry;
        }
    }

    Entry entry;
    entry.key = key;
    entry.updatedAt = now;
    store.entries.push_back(std::move(entry));
    return store.entries.back();
}

bool canResume(const Entry& entry)
{
    // Not seen, a place above 0 s, and not nearly done: a film that is nearly
    // done starts again from the top.
    return !entry.watched && entry.position > 0.0
        && (entry.duration <= 0.0 || entry.position <= entry.duration * kWatchedFraction);
}

double resumePosition(const Store& store, const std::string& key)
{
    const Entry* entry = find(store, key);
    return entry != nullptr && canResume(*entry) ? entry->position : 0.0;
}

const std::string& lastSaveError() { return gLastSaveError; }

Store& sharedStore()
{
    static Store store;
    static bool read = false;
    if (!read) {
        read = true;  // one try only: a broken file stays an empty store
        load(defaultPath(), store);
    }
    return store;
}

int64_t nowSeconds() { return static_cast<int64_t>(std::time(nullptr)); }

bool flush()
{
    Store& store = sharedStore();
    prune(store);
    return save(defaultPath(), store);
}

void prune(Store& store)
{
    if (static_cast<int>(store.entries.size()) <= kMaxEntries)
        return;

    // A starred film never falls away: the star is the viewer's choice, and age
    // does not change it. The cap falls on the records that only hold a place,
    // so the file stays at about kMaxEntries records.
    Store kept;
    std::vector<Entry> rest;
    for (auto& entry : store.entries) {
        if (entry.favorite)
            kept.entries.push_back(std::move(entry));
        else
            rest.push_back(std::move(entry));
    }

    std::sort(rest.begin(), rest.end(),
        [](const Entry& a, const Entry& b) { return a.updatedAt > b.updatedAt; });

    // A file with more stars than the cap keeps them all, and no place.
    const int room = kMaxEntries - static_cast<int>(kept.entries.size());
    if (room > 0) {
        const size_t take = std::min(static_cast<size_t>(room), rest.size());
        kept.entries.insert(kept.entries.end(), std::make_move_iterator(rest.begin()),
            std::make_move_iterator(rest.begin() + static_cast<std::ptrdiff_t>(take)));
    }

    store.entries = std::move(kept.entries);
}

}  // namespace moviearchive::watchstate
