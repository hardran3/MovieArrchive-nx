#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace moviearchive {

struct CuratorProfile {
    std::string name;
    std::string picture;
    std::string lud16;
    std::string about;
};

// One note from a curator, already parsed into what the UI needs.
struct Movie {
    std::string id;  // Nostr event id
    std::string title;
    std::string year;
    std::string coverImage;
    std::string videoUrl;
    // The 11 character YouTube id, when the note links a YouTube page. It is
    // what media/youtube resolves into a playable stream.
    std::string youtubeId;
    bool isYouTube = false;  // true when the note only links a YouTube page
    std::vector<std::string> genres;
    int64_t createdAt = 0;
    std::string pubkey;  // curator
    int likes = 0;
    int zapAmount = 0;
    std::optional<CuratorProfile> curator;
};

struct NostrEvent {
    std::string id;
    std::string pubkey;
    int64_t created_at = 0;
    int kind = 0;
    std::vector<std::vector<std::string>> tags;
    std::string content;
    std::string sig;
};

// Takes the 11 character video id out of a YouTube page URL. Returns an empty
// string when the URL holds none. Kept here so the parser, the cache and the
// player all read a page link the same way.
inline std::string youtubeIdFromUrl(const std::string& url)
{
    static const char* kMarkers[] = {"youtu.be/", "/embed/", "/shorts/", "/v/", "/live/", "v="};

    size_t idStart = std::string::npos;
    size_t markerAt = std::string::npos;
    for (const char* marker : kMarkers) {
        const std::string needle(marker);
        size_t at = url.find(needle);
        while (at != std::string::npos) {
            // "v=" needs ? or & in front of it, or it would match inside
            // another parameter name.
            const bool ok = needle != "v=" || at == 0 || url[at - 1] == '?' || url[at - 1] == '&';
            if (ok)
                break;
            at = url.find(needle, at + 1);
        }
        if (at != std::string::npos && (markerAt == std::string::npos || at < markerAt)) {
            markerAt = at;
            idStart = at + needle.size();
        }
    }

    if (idStart == std::string::npos || idStart + 11 > url.size())
        return {};

    std::string id = url.substr(idStart, 11);
    for (char c : id) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
            || (c >= '0' && c <= '9') || c == '-' || c == '_';
        if (!ok)
            return {};
    }
    return id;
}

// Returns the tag value at index i, or nullptr when the tag is too short.
inline const std::string* tagValue(const std::vector<std::string>& tag, size_t i)
{
    return i < tag.size() ? &tag[i] : nullptr;
}

}  // namespace moviearchive
