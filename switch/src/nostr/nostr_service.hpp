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

struct FetchOptions {
    std::vector<std::string> relays;      // empty means defaultRelays()
    RelayOptions relay;                   // TLS, CA bundle, socket timeout
    int pageSize = 500;                   // notes per REQ, like the TypeScript app
    int maxPages = 50;                    // stops long histories
    int pageIdleTimeoutMs = 6000;         // give up on a page after this much silence
    std::function<bool()> isCancelled;    // checked between relays, pages and batches
    std::function<void(const std::string&)> log;
    // When set, a relay that does not answer is skipped until its wait runs out,
    // and every answer clears its record.
    relayhealth::Health* health = nullptr;
};

struct Library {
    std::vector<Movie> movies;                   // newest first
    std::map<std::string, std::string> profiles;  // pubkey -> raw kind 0 content
};

class NostrService {
public:
    // Reads kind 1 and kind 0 notes for these curator pubkeys (hex, not npub).
    // `relaysAnswered` counts the relays that connected, so a caller can tell a
    // refresh that reached nobody from one that found no new notes. `knownProfiles`
    // is a profile list the caller already has, for example from the metadata
    // relays; a profile that the note relays send wins over it.
    Library fetchLibrary(const std::vector<std::string>& curatorPubkeys, int64_t since = 0,
        const FetchOptions& options = FetchOptions(), int* relaysAnswered = nullptr,
        const std::map<std::string, std::string>* knownProfiles = nullptr);

    // Any kinds for these authors, paged with until/since and de-duplicated by id.
    std::vector<NostrEvent> fetchNotes(const std::vector<std::string>& authors, const std::vector<int>& kinds,
        int64_t since, const FetchOptions& options, int* relaysAnswered = nullptr);

    // One REQ per relay for this filter, de-duplicated by id. No paging.
    std::vector<NostrEvent> fetchByFilter(const Filter& filter, const FetchOptions& options);

    // Likes and zaps for these event ids, in batches so relays do not choke.
    std::map<std::string, SocialCount> fetchSocialStats(const std::vector<std::string>& eventIds,
        const FetchOptions& options, int batchSize = 50);
};

}  // namespace moviearchive::nostr
