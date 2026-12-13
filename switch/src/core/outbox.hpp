#pragma once

#include <string>
#include <vector>

namespace moviearchive::outbox {

// The relays the app will check, with the numbers the log needs.
struct Merged {
    std::vector<std::string> relays;
    int ours = 0;          // our own list, in the check
    int fromCurators = 0;  // relays that a curator's kind 10002 brought in
    int overCap = 0;       // relays left out because the check is full
};

// A relay url in the form the rest of the app uses, or empty for one that cannot
// be used: `wss://` only, no trailing slash, no `nostr.band` (it never answers the
// app) and no space.
std::string cleanRelay(const std::string& url);

// The write relays of one kind 10002 event. A tag `["r", url]` counts as read and
// write, `["r", url, "write"]` as write, `["r", url, "read"]` is not a write relay.
// Doubles and unusable urls are dropped, so the caller can use the answer as it is.
std::vector<std::string> writeRelays(const std::vector<std::vector<std::string>>& tags);

// True for a relay that keeps metadata and not notes: a profile (kind 0) or a relay
// list (kind 10002) is found there, but a film note, a like or a zap is not. Such a
// relay stays out of the note and social lists, even when a curator names it in
// their own kind 10002.
bool metadataOnly(const std::string& url);

// Ours first, then the curators' relays, without doubles, and at most `cap` in
// total. Ours are never left out: a viewer who lists twenty relays means it, and
// the cap exists for what the curators bring.
Merged merge(const std::vector<std::string>& ours, const std::vector<std::string>& fromCurators,
    int cap = 12);

}  // namespace moviearchive::outbox
