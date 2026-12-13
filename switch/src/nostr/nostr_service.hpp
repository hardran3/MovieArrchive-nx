#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "core/movie.hpp"
#include "core/relay_health.hpp"
#include "core/social_stats.hpp"
#include "nostr/nip01.hpp"
#include "nostr/relay_client.hpp"

namespace moviearchive::nostr {

// A kind 0 profile with the time it was written. The time matters: a slow relay
// can send an old copy of a profile after a new one, and the old copy must not
// win. This is the `_created_at` rule of the TypeScript app.
struct Profile {
    std::string content;    // the raw kind 0 content
    int64_t createdAt = 0;  // when the profile was written
};

// Keeps the newer of two copies of the same profile.
void rememberProfile(std::map<std::string, Profile>& profiles, const NostrEvent& event);

struct FetchOptions {
    std::vector<std::string> relays;      // empty means defaultRelays()
    RelayOptions relay;                   // TLS, CA bundle, socket timeout
    int pageSize = 500;                   // notes per REQ, like the TypeScript app
    int maxPages = 50;                    // stops long histories
    int pageIdleTimeoutMs = 6000;         // give up on a page after this much silence
    int requestTimeoutMs = 15000;         // hard limit for one request, REQ to CLOSE
    int lingerMs = 0;                     // extra read after EOSE, for a late reply
    std::function<bool()> isCancelled;    // checked between relays, pages and batches
    std::function<void(const std::string&)> log;
    // When set, a relay that does not answer is skipped until its wait runs out,
    // and every answer clears its record.
    relayhealth::Health* health = nullptr;
};

struct Library {
    std::vector<Movie> movies;                   // newest first
    std::map<std::string, Profile> profiles;     // pubkey -> profile
};

class NostrService {
public:
    NostrService() = default;
    NostrService(const NostrService&) = delete;
    NostrService& operator=(const NostrService&) = delete;

    // Reads kind 1 and kind 0 notes for these curator pubkeys (hex, not npub).
    // `relaysAnswered` counts the relays that connected, so a caller can tell a
    // refresh that reached nobody from one that found no new notes. `knownProfiles`
    // is a profile list the caller already has, for example from the metadata
    // relays; the newer copy of a profile wins, wherever it came from.
    Library fetchLibrary(const std::vector<std::string>& curatorPubkeys, int64_t since = 0,
        const FetchOptions& options = FetchOptions(), int* relaysAnswered = nullptr,
        const std::map<std::string, Profile>* knownProfiles = nullptr);

    // Any kinds for these authors, paged with until/since and de-duplicated by id.
    // Relays are asked one after another, because each one pages on its own.
    std::vector<NostrEvent> fetchNotes(const std::vector<std::string>& authors, const std::vector<int>& kinds,
        int64_t since, const FetchOptions& options, int* relaysAnswered = nullptr);

    // One REQ per relay for this filter, all relays at once, de-duplicated by id.
    // No paging. This is the shape the browser pool has: every relay gets the same
    // filter, the answers arrive together, and a slow relay holds only itself.
    // Each relay gets its own socket, opened for this call and closed at its end:
    // a kept socket goes silent after one subscription on these relays, and its
    // close can block for half a minute.
    std::vector<NostrEvent> fetchByFilter(const Filter& filter, const FetchOptions& options);

    // Likes and zaps for these event ids, in batches so relays do not choke.
    std::map<std::string, SocialCount> fetchSocialStats(const std::vector<std::string>& eventIds,
        const FetchOptions& options, int batchSize = 50);
};

}  // namespace moviearchive::nostr
