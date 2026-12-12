#include "core/library_cache.hpp"

#include <json.hpp>

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <sys/stat.h>
#include <unistd.h>

namespace moviearchive::librarycache {
namespace {

using Json = nlohmann::json;

constexpr int kFormatVersion = 1;

void makeParentDirectories(const std::string& path)
{
    const size_t lastSlash = path.rfind('/');
    if (lastSlash == std::string::npos || lastSlash == 0)
        return;

    std::string current;
    size_t start = 0;
    while (start <= lastSlash) {
        const size_t slash = path.find('/', start);
        if (slash == std::string::npos || slash > lastSlash)
            break;

        current = path.substr(0, slash);
        if (!current.empty() && current.back() != ':')
            mkdir(current.c_str(), 0777);
        start = slash + 1;
    }
}

Json movieToJson(const Movie& movie)
{
    Json j;
    j["id"] = movie.id;
    j["title"] = movie.title;
    j["year"] = movie.year;
    j["cover"] = movie.coverImage;
    j["video"] = movie.videoUrl;
    j["ytid"] = movie.youtubeId;
    j["yt"] = movie.isYouTube;
    j["genres"] = movie.genres;
    j["created"] = movie.createdAt;
    j["pubkey"] = movie.pubkey;
    j["likes"] = movie.likes;
    j["zaps"] = movie.zapAmount;
    if (movie.curator.has_value()) {
        const CuratorProfile& curator = *movie.curator;
        j["curator"] = {
            {"name", curator.name},
            {"picture", curator.picture},
            {"lud16", curator.lud16},
            {"about", curator.about},
        };
    }
    return j;
}

std::string stringField(const Json& j, const char* name)
{
    auto it = j.find(name);
    if (it == j.end() || !it->is_string())
        return {};
    return it->get<std::string>();
}

int64_t intField(const Json& j, const char* name)
{
    auto it = j.find(name);
    if (it == j.end() || !it->is_number_integer())
        return 0;
    return it->get<int64_t>();
}

Movie movieFromJson(const Json& j)
{
    Movie movie;
    movie.id = stringField(j, "id");
    movie.title = stringField(j, "title");
    movie.year = stringField(j, "year");
    movie.coverImage = stringField(j, "cover");
    movie.videoUrl = stringField(j, "video");
    movie.isYouTube = j.value("yt", false);
    movie.youtubeId = stringField(j, "ytid");
    // Cache files from before the id was saved hold only the page URL.
    if (movie.youtubeId.empty() && movie.isYouTube)
        movie.youtubeId = youtubeIdFromUrl(movie.videoUrl);
    auto genres = j.find("genres");
    if (genres != j.end() && genres->is_array()) {
        for (const auto& genre : *genres) {
            if (genre.is_string())
                movie.genres.push_back(genre.get<std::string>());
        }
    }
    movie.createdAt = intField(j, "created");
    movie.pubkey = stringField(j, "pubkey");
    movie.likes = static_cast<int>(intField(j, "likes"));
    movie.zapAmount = static_cast<int>(intField(j, "zaps"));

    auto curator = j.find("curator");
    if (curator != j.end() && curator->is_object()) {
        CuratorProfile profile;
        profile.name = stringField(*curator, "name");
        profile.picture = stringField(*curator, "picture");
        profile.lud16 = stringField(*curator, "lud16");
        profile.about = stringField(*curator, "about");
        movie.curator = profile;
    }
    return movie;
}

}  // namespace

const char* defaultPath() { return "sdmc:/switch/MovieArchive/library.json"; }

const char* offlineFlagPath() { return "sdmc:/switch/MovieArchive/offline"; }

bool offlineMode()
{
    struct stat info;
    return stat(offlineFlagPath(), &info) == 0;
}

int64_t newestCreatedAt(const std::vector<Movie>& movies)
{
    int64_t newest = 0;
    for (const auto& movie : movies)
        newest = std::max(newest, movie.createdAt);
    return newest;
}

bool load(const std::string& path, Snapshot& out)
{
    out = Snapshot();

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

    auto movies = j.find("movies");
    if (movies == j.end() || !movies->is_array())
        return false;

    out.movies.reserve(movies->size());
    for (const auto& entry : *movies) {
        if (!entry.is_object())
            continue;
        Movie movie = movieFromJson(entry);
        if (!movie.id.empty())
            out.movies.push_back(std::move(movie));
    }

    auto profiles = j.find("profiles");
    if (profiles != j.end() && profiles->is_object()) {
        for (auto it = profiles->begin(); it != profiles->end(); ++it) {
            if (it.value().is_string())
                out.profiles[it.key()] = it.value().get<std::string>();
        }
    }

    out.savedAt = intField(j, "savedAt");
    out.newestNote = intField(j, "newestNote");
    if (out.newestNote == 0)
        out.newestNote = newestCreatedAt(out.movies);

    return !out.movies.empty();
}

bool save(const std::string& path, const Snapshot& snapshot)
{
    makeParentDirectories(path);

    Json j;
    j["v"] = kFormatVersion;
    j["savedAt"] = snapshot.savedAt;
    j["newestNote"] = snapshot.newestNote;
    j["profiles"] = snapshot.profiles;

    Json movies = Json::array();
    for (const auto& movie : snapshot.movies)
        movies.push_back(movieToJson(movie));
    j["movies"] = std::move(movies);

    const std::string tmpPath = path + ".tmp";
    std::FILE* file = std::fopen(tmpPath.c_str(), "wb");
    if (file == nullptr)
        return false;

    const std::string text = j.dump();
    const size_t written = std::fwrite(text.data(), 1, text.size(), file);
    const bool flushed = std::fflush(file) == 0;
    std::fclose(file);

    if (written != text.size() || !flushed) {
        remove(tmpPath.c_str());
        return false;
    }

    remove(path.c_str());
    if (std::rename(tmpPath.c_str(), path.c_str()) != 0) {
        remove(tmpPath.c_str());
        return false;
    }
    return true;
}

void merge(const Snapshot& older, Snapshot& newer)
{
    for (const auto& [key, content] : older.profiles) {
        if (newer.profiles.find(key) == newer.profiles.end())
            newer.profiles[key] = content;
    }

    if (!older.movies.empty()) {
        std::vector<std::string> known;
        known.reserve(newer.movies.size());
        for (const auto& movie : newer.movies)
            known.push_back(movie.id);

        for (const auto& movie : older.movies) {
            if (std::find(known.begin(), known.end(), movie.id) != known.end())
                continue;
            newer.movies.push_back(movie);
        }

        std::stable_sort(newer.movies.begin(), newer.movies.end(),
            [](const Movie& a, const Movie& b) { return a.createdAt > b.createdAt; });
    }

    newer.newestNote = std::max(older.newestNote, newestCreatedAt(newer.movies));
}

std::string describeAge(int64_t when, int64_t now)
{
    if (when <= 0)
        return "never";

    int64_t seconds = now - when;
    if (seconds < 0)
        seconds = 0;

    if (seconds < 60)
        return "just now";
    if (seconds < 3600)
        return std::to_string(seconds / 60) + " min ago";
    if (seconds < 86400)
        return std::to_string(seconds / 3600) + " h ago";
    return std::to_string(seconds / 86400) + " d ago";
}

}  // namespace moviearchive::librarycache
