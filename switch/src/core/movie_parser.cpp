#include "core/movie_parser.hpp"

#include <algorithm>
#include <cctype>
#include <regex>

namespace moviearchive {
namespace {

// Tags that are never a genre. "kinostr" is the name of the network, not a
// kind of film, so it is hidden everywhere.
const std::vector<std::string> kIgnoredTags = {
    "480p", "720p", "1080p", "tvstr", "kinostr", "cinema archive", "untitled curation"};
const std::vector<std::string> kResolutionTags = {"480p", "720p", "1080p"};

const char* kPlaceholderCover = "https://placehold.co/400x600/050505/cyan?text=Cinema+Archive";

// JavaScript \s and String.trim() both treat these ASCII bytes as space.
bool isAsciiSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

std::string trimCopy(const std::string& s)
{
    size_t begin = 0;
    size_t end = s.size();
    while (begin < end && isAsciiSpace(s[begin]))
        begin++;
    while (end > begin && isAsciiSpace(s[end - 1]))
        end--;
    return s.substr(begin, end - begin);
}

std::string lowerAscii(std::string s)
{
    for (auto& c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool equalsIgnoreCase(const std::string& a, const std::string& b)
{
    return lowerAscii(a) == lowerAscii(b);
}

bool listHasIgnoreCase(const std::vector<std::string>& list, const std::string& value)
{
    const std::string lower = lowerAscii(value);
    for (const auto& item : list) {
        if (lowerAscii(item) == lower)
            return true;
    }
    return false;
}

// Matches /(.*?)\s+\((\d{4})\)/ for one line: the first "(dddd)" with a space before it.
bool matchTitleYear(const std::string& line, std::string& title, std::string& year)
{
    for (size_t i = 1; i + 5 < line.size(); i++) {
        if (line[i] != '(' || line[i + 5] != ')')
            continue;
        bool digits = true;
        for (size_t k = 1; k <= 4; k++) {
            if (!std::isdigit(static_cast<unsigned char>(line[i + k]))) {
                digits = false;
                break;
            }
        }
        if (!digits || !isAsciiSpace(line[i - 1]))
            continue;

        size_t end = i;
        while (end > 0 && isAsciiSpace(line[end - 1]))
            end--;
        title = trimCopy(line.substr(0, end));
        year = line.substr(i + 1, 4);
        return true;
    }
    return false;
}

bool schemeAt(const std::string& text, size_t pos, const char* scheme)
{
    for (size_t k = 0; scheme[k] != '\0'; k++) {
        if (pos + k >= text.size())
            return false;
        if (std::tolower(static_cast<unsigned char>(text[pos + k])) != scheme[k])
            return false;
    }
    return true;
}

// Port of /https?:\/\/[^\s\/$.?#].[^\s]*/gi -- note the single "." which must
// consume one character after the scheme.
std::vector<std::string> extractUrls(const std::string& content)
{
    std::vector<std::string> urls;
    size_t i = 0;
    while (i < content.size()) {
        size_t schemeLen = 0;
        if (schemeAt(content, i, "https://"))
            schemeLen = 8;
        else if (schemeAt(content, i, "http://"))
            schemeLen = 7;

        if (schemeLen == 0) {
            i++;
            continue;
        }

        const size_t j = i + schemeLen;
        if (j >= content.size() || j + 1 >= content.size()) {
            i++;
            continue;
        }

        const char first = content[j];
        const char second = content[j + 1];
        if (isAsciiSpace(first) || first == '/' || first == '$' || first == '.' || first == '?' || first == '#'
            || second == '\n' || second == '\r') {
            i++;
            continue;
        }

        size_t end = j + 1;
        while (end < content.size() && !isAsciiSpace(content[end]))
            end++;

        urls.push_back(content.substr(i, end - i));
        i = end;
    }
    return urls;
}

bool endsWithExtension(const std::string& url, const std::vector<std::string>& extensions)
{
    std::string base = url;
    const size_t query = base.find('?');
    if (query != std::string::npos)
        base = base.substr(0, query);
    const std::string lower = lowerAscii(base);

    for (const auto& ext : extensions) {
        if (lower.size() >= ext.size() && lower.compare(lower.size() - ext.size(), ext.size(), ext) == 0)
            return true;
    }
    return false;
}

const std::regex& youtubeRegex()
{
    // Port of the TypeScript YouTube regex, shorts and youtu.be included.
    static const std::regex re(
        R"((?:youtube\.com/(?:shorts/|embed/|v/|watch\?v=|.*[?&]v=)|youtu\.be/)([^"&?/\s]{11}))",
        std::regex::ECMAScript | std::regex::icase);
    return re;
}

bool youtubeVideoId(const std::string& url, std::string& id)
{
    std::smatch match;
    if (std::regex_search(url, match, youtubeRegex()) && match.size() > 1) {
        id = match[1].str();
        return true;
    }
    return false;
}

bool contains(const std::string& haystack, const std::string& needle)
{
    return haystack.find(needle) != std::string::npos;
}

bool containsString(const std::vector<std::string>& list, const std::string& value)
{
    return std::find(list.begin(), list.end(), value) != list.end();
}

std::string titleCase(const std::string& word)
{
    if (word.empty())
        return word;
    std::string out = word;
    out[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(out[0])));
    for (size_t i = 1; i < out.size(); i++)
        out[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(out[i])));
    return out;
}

void pushUnique(std::vector<std::string>& list, const std::string& value)
{
    if (!containsString(list, value))
        list.push_back(value);
}

// Port of the /#(\w+)/g hashtag scan.
void collectHashtagGenres(const std::string& content, std::vector<std::string>& genres)
{
    size_t i = 0;
    while (i < content.size()) {
        if (content[i] != '#') {
            i++;
            continue;
        }
        size_t end = i + 1;
        while (end < content.size()
            && (std::isalnum(static_cast<unsigned char>(content[end])) || content[end] == '_'))
            end++;
        if (end > i + 1) {
            const std::string tag = lowerAscii(content.substr(i + 1, end - i - 1));
            if (!listHasIgnoreCase(kIgnoredTags, tag) && !listHasIgnoreCase(kResolutionTags, tag))
                genres.push_back(titleCase(tag));
        }
        i = end;
    }
}

std::string stripTitlePrefix(const std::string& title)
{
    static const std::string prefix = "title:";
    if (title.size() >= prefix.size() && equalsIgnoreCase(title.substr(0, prefix.size()), prefix)) {
        size_t i = prefix.size();
        while (i < title.size() && isAsciiSpace(title[i]))
            i++;
        return title.substr(i);
    }
    return title;
}

}  // namespace

const std::vector<std::string>& ignoredTags() { return kIgnoredTags; }

std::optional<Movie> parseMovieNote(const NostrEvent& event)
{
    const std::string content = trimCopy(event.content);
    if (content.empty())
        return std::nullopt;

    // Skip replies: an "e" tag marked as reply or root means this note has a parent.
    for (const auto& tag : event.tags) {
        if (tag.empty() || tag[0] != "e")
            continue;
        const std::string* marker = tagValue(tag, 3);
        if (marker && (*marker == "reply" || *marker == "root"))
            return std::nullopt;
    }

    std::vector<std::string> lines;
    {
        size_t start = 0;
        while (start <= content.size()) {
            size_t next = content.find('\n', start);
            if (next == std::string::npos) {
                lines.push_back(trimCopy(content.substr(start)));
                break;
            }
            lines.push_back(trimCopy(content.substr(start, next - start)));
            start = next + 1;
        }
    }
    if (lines.empty())
        return std::nullopt;

    std::string title;
    std::string year;
    for (const auto& line : lines) {
        if (matchTitleYear(line, title, year))
            break;
    }

    if (title.empty()) {
        for (const auto& line : lines) {
            if (line.empty())
                continue;
            if (line.rfind("http", 0) == 0 || line.rfind("#", 0) == 0 || line.rfind("nostr:", 0) == 0)
                continue;
            title = line;
            year = "Unknown";
            break;
        }
    }

    const std::vector<std::string> urls = extractUrls(content);

    std::vector<std::string> imageUrls;
    std::vector<std::string> videoUrls;
    std::vector<std::string> youtubeUrls;
    for (const auto& url : urls) {
        if (endsWithExtension(url, {".jpg", ".jpeg", ".png", ".webp", ".gif", ".avif"}))
            imageUrls.push_back(url);
        if (endsWithExtension(url, {".mp4", ".mov", ".mkv", ".webm", ".m4v"})
            || contains(url, "archive.org/download/"))
            videoUrls.push_back(url);
        std::string id;
        if (youtubeVideoId(url, id))
            youtubeUrls.push_back(url);
    }

    std::string videoUrl = videoUrls.empty() ? std::string() : videoUrls.front();
    bool isYouTube = false;
    std::string youtubeId;
    std::string autoThumbnail;

    if (videoUrl.empty() && !youtubeUrls.empty()) {
        std::string videoId;
        if (youtubeVideoId(youtubeUrls.front(), videoId)) {
            videoUrl = "https://www.youtube.com/embed/" + videoId + "?autoplay=1&rel=0";
            isYouTube = true;
            youtubeId = videoId;
            autoThumbnail = "https://img.youtube.com/vi/" + videoId + "/maxresdefault.jpg";
        }
    }

    if (title.empty() && !videoUrl.empty()) {
        title = "Untitled Curation";
        year = "Unknown";
    }

    if (videoUrl.empty())
        return std::nullopt;

    std::string imageUrl = imageUrls.empty() ? std::string() : imageUrls.front();
    if (imageUrl.empty()) {
        if (isYouTube && !autoThumbnail.empty()) {
            imageUrl = autoThumbnail;
        } else {
            for (const auto& url : urls) {
                if (url == videoUrl || containsString(videoUrls, url) || containsString(youtubeUrls, url))
                    continue;
                imageUrl = url;
                break;
            }
        }
    }

    if (imageUrl.empty())
        imageUrl = kPlaceholderCover;

    std::vector<std::string> genres;
    for (const auto& tag : event.tags) {
        if (tag.empty() || tag[0] != "t" || tag.size() < 2)
            continue;
        const std::string& value = tag[1];
        if (listHasIgnoreCase(kIgnoredTags, value) || listHasIgnoreCase(kResolutionTags, value))
            continue;
        genres.push_back(titleCase(value));
    }

    for (const auto& tag : event.tags) {
        if (!tag.empty() && tag[0] == "title" && tag.size() >= 2) {
            title = tag[1];
            break;
        }
    }

    title = stripTitlePrefix(title);

    if (genres.empty())
        collectHashtagGenres(content, genres);

    Movie movie;
    movie.id = event.id;
    movie.title = title;
    movie.year = year;
    movie.coverImage = imageUrl;
    movie.videoUrl = videoUrl;
    movie.youtubeId = youtubeId;
    movie.isYouTube = isYouTube;
    movie.createdAt = event.created_at;
    movie.pubkey = event.pubkey;
    for (const auto& genre : genres)
        pushUnique(movie.genres, genre);

    return movie;
}

}  // namespace moviearchive
