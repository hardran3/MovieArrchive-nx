#include "core/library_model.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>

namespace moviearchive {
namespace {

std::string lowerAscii(std::string text)
{
    for (auto& c : text)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

bool containsIgnoreCase(const std::string& haystack, const std::string& needle)
{
    if (needle.empty())
        return true;
    return lowerAscii(haystack).find(lowerAscii(needle)) != std::string::npos;
}

// Stand-in for String.prototype.localeCompare: case-insensitive first, then exact.
int compareTitles(const std::string& a, const std::string& b)
{
    const std::string left = lowerAscii(a);
    const std::string right = lowerAscii(b);
    if (left != right)
        return left < right ? -1 : 1;
    if (a != b)
        return a < b ? -1 : 1;
    return 0;
}

bool parseYear(const std::string& year, int& out)
{
    if (year.empty())
        return false;
    for (char c : year) {
        if (!std::isdigit(static_cast<unsigned char>(c)))
            return false;
    }
    out = std::atoi(year.c_str());
    return true;
}

}  // namespace

std::vector<std::string> collectGenres(const std::vector<Movie>& movies, int minimumCount)
{
    std::map<std::string, int> counts;
    for (const auto& movie : movies) {
        for (const auto& genre : movie.genres)
            counts[genre] += 1;
    }

    std::vector<std::string> genres;
    for (const auto& entry : counts) {
        if (entry.second >= minimumCount)
            genres.push_back(entry.first);
    }
    std::sort(genres.begin(), genres.end(), [](const std::string& a, const std::string& b) {
        return a < b;
    });
    return genres;
}

bool matchesFilter(const Movie& movie, const LibraryFilter& filter)
{
    if (filter.genre != "All"
        && std::find(movie.genres.begin(), movie.genres.end(), filter.genre) == movie.genres.end())
        return false;
    if (!filter.search.empty() && !containsIgnoreCase(movie.title, filter.search))
        return false;
    return true;
}

std::vector<const Movie*> filterAndSort(const std::vector<Movie>& movies,
    const LibraryFilter& filter, const std::set<std::string>* watchedKeys,
    const std::set<std::string>* favoriteKeys)
{
    std::vector<const Movie*> result;
    result.reserve(movies.size());
    for (const auto& movie : movies) {
        if (!matchesFilter(movie, filter))
            continue;
        if (filter.favoritesOnly
            && (favoriteKeys == nullptr || favoriteKeys->count(movie.id) == 0))
            continue;
        result.push_back(&movie);
    }

    std::sort(result.begin(), result.end(), [&filter](const Movie* a, const Movie* b) {
        switch (filter.sort) {
        case SortOption::Alphabetical:
            return compareTitles(a->title, b->title) < 0;
        case SortOption::ReleaseYear: {
            int yearA = 0;
            int yearB = 0;
            const bool okA = parseYear(a->year, yearA);
            const bool okB = parseYear(b->year, yearB);
            if (!okA && !okB)
                return compareTitles(a->title, b->title) < 0;
            if (!okA)
                return false;  // unknown years last, like the TypeScript
            if (!okB)
                return true;
            if (yearA != yearB)
                return yearA > yearB;
            return compareTitles(a->title, b->title) < 0;
        }
        case SortOption::Likes:
            if (a->likes != b->likes)
                return a->likes > b->likes;
            return compareTitles(a->title, b->title) < 0;
        case SortOption::Zaps:
            if (a->zapAmount != b->zapAmount)
                return a->zapAmount > b->zapAmount;
            return compareTitles(a->title, b->title) < 0;
        case SortOption::UnwatchedFirst:
        case SortOption::UploadDate:
        default:
            return a->createdAt > b->createdAt;
        }
    });

    // The latest-first order stays inside each part: unseen films first, seen
    // ones after them.
    if (filter.sort == SortOption::UnwatchedFirst && watchedKeys != nullptr) {
        std::stable_partition(result.begin(), result.end(), [watchedKeys](const Movie* movie) {
            return watchedKeys->count(movie->id) == 0;
        });
    }
    return result;
}

std::string formatSats(int sats)
{
    if (sats >= 1000) {
        const double thousands = static_cast<double>(sats) / 1000.0;
        char buffer[32];
        std::snprintf(buffer, sizeof(buffer), "%.1fk", thousands);
        return std::string(buffer) + " sats";
    }
    return std::to_string(sats) + " sats";
}

std::string normalizedCoverUrl(const std::string& url)
{
    const std::string marker = "/t/p/";
    const size_t position = url.find(marker);
    if (position == std::string::npos)
        return url;

    const size_t sizeStart = position + marker.size();
    const size_t sizeEnd = url.find('/', sizeStart);
    if (sizeEnd == std::string::npos)
        return url;

    const std::string size = url.substr(sizeStart, sizeEnd - sizeStart);
    if (size != "original" && size != "w780" && size != "w1280" && size != "h632")
        return url;

    return url.substr(0, sizeStart) + "w342" + url.substr(sizeEnd);
}

std::string coverCacheFileName(const std::string& url)
{
    uint64_t hash = 1469598103934665603ULL;
    for (unsigned char c : url) {
        hash ^= c;
        hash *= 1099511628211ULL;
    }

    char hex[17];
    std::snprintf(hex, sizeof(hex), "%016llx", static_cast<unsigned long long>(hash));

    std::string extension = ".img";
    const std::string lower = lowerAscii(url);
    for (const char* candidate : {".jpg", ".jpeg", ".png", ".webp", ".gif"}) {
        const size_t length = std::strlen(candidate);
        if (lower.size() > length && lower.compare(lower.size() - length, length, candidate) == 0) {
            extension = candidate;
            break;
        }
    }

    return std::string(hex) + extension;
}

}  // namespace moviearchive
