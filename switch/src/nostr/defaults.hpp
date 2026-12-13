#pragma once

#include <string>
#include <vector>

namespace moviearchive::nostr {

// Same relays as RELAYS in movie-archive/src/services/nostr.ts.
const std::vector<std::string>& defaultRelays();

// Same curators as DEFAULT_NPUBS in the TypeScript app.
const std::vector<std::string>& defaultNpubs();

// The relays that keep metadata and not notes: kind 0 profiles and kind 10002
// relay lists. The TypeScript app has no list of its own for these, so this is the
// common pair of the clients that do (Lumilumi, Nos Haiku and others).
const std::vector<std::string>& defaultMetadataRelays();

}  // namespace moviearchive::nostr
