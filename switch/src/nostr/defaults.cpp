#include "nostr/defaults.hpp"

namespace moviearchive::nostr {

const std::vector<std::string>& defaultRelays()
{
    static const std::vector<std::string> relays = {
        "wss://relay.damus.io",
        "wss://relay.primal.net",
        "wss://nos.lol",
        "wss://nostr.mom",
        "wss://nostr.land",
    };
    return relays;
}

const std::vector<std::string>& defaultMetadataRelays()
{
    static const std::vector<std::string> relays = {
        "wss://purplepag.es",
        "wss://directory.yabu.me",
        "wss://indexer.coracle.social",
    };
    return relays;
}

const std::vector<std::string>& defaultNpubs()
{
    static const std::vector<std::string> npubs = {
        "npub1tn2lspfvv7g7fpulpexmjy6xt4c36h6lurq2hxgyn3sxf3drjk3qrchmc3",
        "npub1ajm4luujv3r9xskgd9dy9gjeefvydph4ujhzlluz7c5eztdzshjs6vsnez",
        "npub1nmq83muu5v0phkaew96amcwtqzle7u39ummz9nxg6dnnqt3zqjtse7vt4s",
        "npub1v8w2ghcq9pmd6mzs09qcp6sdfn4860cuvvydkauagh7trva0gt9qkxdeu2",
    };
    return npubs;
}

}  // namespace moviearchive::nostr
