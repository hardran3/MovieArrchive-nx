#pragma once

#include <string>
#include <vector>

namespace moviearchive::nostr {

// Same relays as RELAYS in movie-archive/src/services/nostr.ts.
const std::vector<std::string>& defaultRelays();

// Same curators as DEFAULT_NPUBS in the TypeScript app.
const std::vector<std::string>& defaultNpubs();

}  // namespace moviearchive::nostr
