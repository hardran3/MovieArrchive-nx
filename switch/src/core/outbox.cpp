#include "core/outbox.hpp"

#include <algorithm>
#include <cctype>

namespace moviearchive::outbox {
namespace {

bool seen(const std::vector<std::string>& list, const std::string& url)
{
    return std::find(list.begin(), list.end(), url) != list.end();
}

}  // namespace

std::string cleanRelay(const std::string& url)
{
    std::string out = url;

    // A relay list often ends its urls with a slash, and the app compares urls as
    // they are: one slash would make a second copy of a relay we already have.
    while (!out.empty() && out.back() == '/')
        out.pop_back();

    if (out.rfind("wss://", 0) != 0)
        return {};
    if (out.size() <= 6)
        return {};
    if (out.find("nostr.band") != std::string::npos)
        return {};

    for (char c : out) {
        if (std::isspace(static_cast<unsigned char>(c)) != 0)
            return {};
    }
    return out;
}

bool metadataOnly(const std::string& url)
{
    // The profile and relay-list relays that the clients agree on. They are asked
    // for kinds 0 and 10002, and for nothing else.
    static const char* kRelays[] = {
        "wss://purplepag.es",
        "wss://directory.yabu.me",
        "wss://indexer.coracle.social",
        "wss://user.kindpag.es",
    };

    // A relay list can write the scheme in capitals, and cleanRelay() wants it in
    // small letters, so the whole url goes down first.
    std::string lower = url;
    for (auto& c : lower)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    const std::string clean = cleanRelay(lower);
    if (clean.empty())
        return false;

    for (const char* relay : kRelays) {
        if (clean == relay)
            return true;
    }
    return false;
}

std::vector<std::string> writeRelays(const std::vector<std::vector<std::string>>& tags)
{
    std::vector<std::string> relays;

    for (const auto& tag : tags) {
        if (tag.size() < 2 || tag[0] != "r")
            continue;
        // No marker means the relay is read and write; "read" alone is not a
        // place this curator writes.
        if (tag.size() >= 3 && tag[2] == "read")
            continue;

        const std::string url = cleanRelay(tag[1]);
        if (url.empty() || seen(relays, url))
            continue;
        relays.push_back(url);
    }
    return relays;
}

Merged merge(const std::vector<std::string>& ours, const std::vector<std::string>& fromCurators,
    int cap)
{
    Merged out;

    for (const auto& url : ours) {
        if (url.empty() || seen(out.relays, url))
            continue;
        out.relays.push_back(url);
        out.ours++;
    }

    for (const auto& url : fromCurators) {
        const std::string clean = cleanRelay(url);
        if (clean.empty() || seen(out.relays, clean))
            continue;
        if (cap > 0 && static_cast<int>(out.relays.size()) >= cap) {
            out.overCap++;
            continue;
        }
        out.relays.push_back(clean);
        out.fromCurators++;
    }

    return out;
}

}  // namespace moviearchive::outbox
