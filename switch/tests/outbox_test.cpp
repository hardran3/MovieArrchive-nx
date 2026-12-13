// Host test for core/outbox: the write relays of a kind 10002 event, and the list
// the worker checks, with the cap.
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>

#include "core/outbox.hpp"

using namespace moviearchive;

int main()
{
    // A url that cannot be used comes back empty, one that can comes back tidy.
    assert(outbox::cleanRelay("wss://relay.damus.io/") == "wss://relay.damus.io");
    assert(outbox::cleanRelay("wss://relay.damus.io///") == "wss://relay.damus.io");
    assert(outbox::cleanRelay("wss://relay.damus.io") == "wss://relay.damus.io");
    assert(outbox::cleanRelay("ws://relay.damus.io").empty());
    assert(outbox::cleanRelay("https://relay.damus.io").empty());
    assert(outbox::cleanRelay("wss://").empty());
    assert(outbox::cleanRelay("wss://nostr.band").empty());
    assert(outbox::cleanRelay("wss://nos.lol/ ").empty());
    std::printf("outbox: one url is cleaned or refused\n");

    // The tags of a relay list, with every marker the plan names.
    const std::vector<std::vector<std::string>> tags = {
        { "r", "wss://both.example" },                    // no marker: read and write
        { "r", "wss://write.example/", "write" },         // a write relay, with a slash
        { "r", "wss://readonly.example", "read" },        // not a place this curator writes
        { "r", "ws://plain.example", "write" },           // not wss
        { "r", "wss://nostr.band", "write" },             // never answers the app
        { "r", "wss://both.example", "write" },           // a second copy
        { "p", "abc123" },                                // not a relay tag
        { "r" },                                          // too short to be a relay
    };
    const auto relays = outbox::writeRelays(tags);
    assert(relays.size() == 2);
    assert(relays[0] == "wss://both.example");
    assert(relays[1] == "wss://write.example");
    std::printf("outbox: only the write relays survive\n");

    // An empty event gives nothing, and the caller caches nothing.
    assert(outbox::writeRelays({}).empty());
    assert(outbox::writeRelays({ { "r", "wss://x.example", "read" } }).empty());
    std::printf("outbox: a list with no write relay is empty\n");

    // Ours first, the curators' after, no doubles, and the cap on what they add.
    std::vector<std::string> ours = { "wss://relay.damus.io", "wss://nos.lol" };
    std::vector<std::string> theirs;
    for (int i = 0; i < 8; i++)
        theirs.push_back("wss://curator" + std::to_string(i) + ".example/");
    theirs.push_back("wss://nos.lol");  // one of ours, said again

    const outbox::Merged plan = outbox::merge(ours, theirs, 6);
    assert(plan.ours == 2);
    assert(plan.fromCurators == 4);
    assert(plan.overCap == 4);
    assert(plan.relays.size() == 6);
    assert(plan.relays[0] == "wss://relay.damus.io");
    assert(plan.relays[1] == "wss://nos.lol");
    assert(plan.relays[2] == "wss://curator0.example");
    std::printf("outbox: ours first, the curators' after, the cap holds\n");

    // Our own relays are never left out, even when there are more than the cap.
    std::vector<std::string> many;
    for (int i = 0; i < 20; i++)
        many.push_back("wss://mine" + std::to_string(i) + ".example");
    const outbox::Merged wide = outbox::merge(many, theirs, 12);
    assert(wide.relays.size() == 20);
    assert(wide.ours == 20);
    assert(wide.fromCurators == 0);
    // The nine curator relays are all over the cap now, and one of them is a
    // relay that is in nobody's list here.
    assert(wide.overCap == 9);
    std::printf("outbox: a viewer's own long list is kept whole\n");

    // No curators: the list is ours, and nothing is counted twice.
    const outbox::Merged alone = outbox::merge(ours, {}, 12);
    assert(alone.relays.size() == 2);
    assert(alone.fromCurators == 0 && alone.overCap == 0);
    std::printf("outbox: no curator relays changes nothing\n");

    // A relay that keeps metadata and not notes is named, with or without a slash
    // and in any letter case. Every other relay is a note relay.
    assert(outbox::metadataOnly("wss://purplepag.es"));
    assert(outbox::metadataOnly("WSS://PurplePag.ES/"));
    assert(outbox::metadataOnly("wss://directory.yabu.me/"));
    assert(outbox::metadataOnly("wss://indexer.coracle.social"));
    assert(outbox::metadataOnly("wss://user.kindpag.es"));
    assert(!outbox::metadataOnly("wss://relay.damus.io"));
    assert(!outbox::metadataOnly("wss://nos.lol"));
    assert(!outbox::metadataOnly("ws://purplepag.es"));
    assert(!outbox::metadataOnly(""));
    std::printf("outbox: the metadata relays are known by name\n");

    std::printf("outbox_test: all checks passed\n");
    return 0;
}
