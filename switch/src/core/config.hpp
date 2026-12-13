#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace moviearchive::config {

// One entry of each list, with the switch that the Settings screen will turn. An
// entry that is off stays in the file, so it is easy to bring back.
struct Relay {
    std::string url;
    bool on = true;
};

struct Curator {
    std::string npub;
    bool on = true;
    std::string name;  // the kind 0 name, once it is known
};

// What one curator said in kind 10002. Kept for a week, so a normal start opens
// no extra connection (plan: nostr.md, section 5).
struct Outbox {
    std::string pubkey;  // hex, not npub
    std::vector<std::string> relays;
    int64_t savedAt = 0;  // unix seconds
};

struct Config {
    std::vector<Relay> relays;
    std::vector<Curator> curators;
    std::vector<Outbox> outbox;
    // The relays that keep metadata and not notes: kind 0 profiles and kind 10002
    // relay lists. They are asked for those two kinds only, because a note relay
    // often has no profile of a curator who never wrote there.
    std::vector<Relay> metadata;
};

// What the file gave. `fromFile` is false when the file is missing or broken;
// `error` says which, and stays empty for a missing file.
struct Loaded {
    Config config;
    bool fromFile = false;
    std::string error;
};

// sdmc:/switch/MovieArchive/config.json
const char* defaultPath();

// The five relays and four curators of nostr/defaults.cpp: what a first start
// uses, and what "Reset" brings back.
Config defaults();

// Reads the lists. A missing file gives the defaults with no error. A broken
// file gives the defaults and the reason; the file on the card is left as it is,
// because a person may be in the middle of an edit over FTP.
Loaded load(const std::string& path);

// Writes the lists with the one safe write, so the card keeps the old file or
// the new one and never half of one. A failure says why in `error`.
bool save(const std::string& path, const Config& config, std::string* error);

// The worker's view: the entries that are on, in file order.
std::vector<std::string> relayUrls(const Config& config);
std::vector<std::string> curatorNpubs(const Config& config);
std::vector<std::string> metadataUrls(const Config& config);

int countRelaysOn(const Config& config);
int countCuratorsOn(const Config& config);

// One line for the log: "5 relays (5 on), 4 curators (4 on), 0 outbox lists, 2
// metadata relays".
std::string describe(const Config& config);

// Drops an empty entry and a second copy of the same url or npub, so the code
// works with a clean list whatever the file holds.
void tidy(Config& config);

}  // namespace moviearchive::config
