#include "core/config.hpp"

#include <json.hpp>

#include "core/safe_write.hpp"
#include "nostr/defaults.hpp"

#include <algorithm>
#include <cstdio>

namespace moviearchive::config {
namespace {

using Json = nlohmann::json;

constexpr int kFormatVersion = 1;

std::string stringField(const Json& j, const char* name)
{
    auto it = j.find(name);
    if (it == j.end() || !it->is_string())
        return {};
    return it->get<std::string>();
}

// A switch that is missing counts as on: a hand-written file may leave it out.
bool boolField(const Json& j, const char* name, bool fallback)
{
    auto it = j.find(name);
    if (it == j.end() || !it->is_boolean())
        return fallback;
    return it->get<bool>();
}

int64_t intField(const Json& j, const char* name)
{
    auto it = j.find(name);
    if (it == j.end() || !it->is_number_integer())
        return 0;
    return it->get<int64_t>();
}

Json relayToJson(const Relay& relay)
{
    return Json { { "url", relay.url }, { "on", relay.on } };
}

Json curatorToJson(const Curator& curator)
{
    Json j { { "npub", curator.npub }, { "on", curator.on } };
    if (!curator.name.empty())
        j["name"] = curator.name;
    return j;
}

Json outboxToJson(const Outbox& outbox)
{
    return Json { { "pubkey", outbox.pubkey }, { "relays", outbox.relays },
        { "savedAt", outbox.savedAt } };
}

}  // namespace

const char* defaultPath() { return "sdmc:/switch/MovieArchive/config.json"; }

Config defaults()
{
    Config config;
    for (const auto& url : nostr::defaultRelays())
        config.relays.push_back(Relay { url, true });
    for (const auto& npub : nostr::defaultNpubs())
        config.curators.push_back(Curator { npub, true, {} });
    // The two relays that keep metadata: a profile and a relay list are found
    // there when the curator never wrote the note on a note relay.
    for (const auto& url : nostr::defaultMetadataRelays())
        config.metadata.push_back(Relay { url, true });
    return config;
}

void tidy(Config& config)
{
    std::vector<std::string> seenRelays;
    std::vector<Relay> relays;
    for (auto& relay : config.relays) {
        if (relay.url.empty())
            continue;
        if (std::find(seenRelays.begin(), seenRelays.end(), relay.url) != seenRelays.end())
            continue;
        seenRelays.push_back(relay.url);
        relays.push_back(std::move(relay));
    }
    config.relays = std::move(relays);

    std::vector<std::string> seenMetadata;
    std::vector<Relay> metadata;
    for (auto& relay : config.metadata) {
        if (relay.url.empty())
            continue;
        if (std::find(seenMetadata.begin(), seenMetadata.end(), relay.url) != seenMetadata.end())
            continue;
        seenMetadata.push_back(relay.url);
        metadata.push_back(std::move(relay));
    }
    config.metadata = std::move(metadata);

    std::vector<std::string> seenCurators;
    std::vector<Curator> curators;
    for (auto& curator : config.curators) {
        if (curator.npub.empty())
            continue;
        if (std::find(seenCurators.begin(), seenCurators.end(), curator.npub) != seenCurators.end())
            continue;
        seenCurators.push_back(curator.npub);
        curators.push_back(std::move(curator));
    }
    config.curators = std::move(curators);
}

Loaded load(const std::string& path)
{
    Loaded out;
    out.config = defaults();

    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr)
        return out;  // missing: the defaults, and the caller may write them

    std::string text;
    char buffer[4096];
    size_t read = 0;
    while ((read = std::fread(buffer, 1, sizeof(buffer), file)) > 0)
        text.append(buffer, read);
    std::fclose(file);

    const Json j = Json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object()) {
        out.error = "the file is not JSON";
        return out;
    }
    if (j.value("v", 0) != kFormatVersion) {
        out.error = "the file is not version " + std::to_string(kFormatVersion);
        return out;
    }

    Config config;
    // A file from before the metadata relays existed still gets them.
    config.metadata = defaults().metadata;

    auto relays = j.find("relays");
    if (relays == j.end() || !relays->is_array()) {
        out.error = "the file has no relay list";
        return out;
    }
    for (const auto& entry : *relays) {
        if (!entry.is_object())
            continue;
        Relay relay;
        relay.url = stringField(entry, "url");
        relay.on = boolField(entry, "on", true);
        config.relays.push_back(std::move(relay));
    }

    auto curators = j.find("curators");
    if (curators != j.end() && curators->is_array()) {
        for (const auto& entry : *curators) {
            if (!entry.is_object())
                continue;
            Curator curator;
            curator.npub = stringField(entry, "npub");
            curator.on = boolField(entry, "on", true);
            curator.name = stringField(entry, "name");
            config.curators.push_back(std::move(curator));
        }
    }

    auto metadata = j.find("metadata");
    if (metadata != j.end() && metadata->is_array()) {
        config.metadata.clear();
        for (const auto& entry : *metadata) {
            if (!entry.is_object())
                continue;
            Relay relay;
            relay.url = stringField(entry, "url");
            relay.on = boolField(entry, "on", true);
            config.metadata.push_back(std::move(relay));
        }
        // An empty list reads as "none named", not "use none": the defaults come
        // back, as they do for the relay list.
        if (config.metadata.empty())
            config.metadata = defaults().metadata;
    }

    auto outbox = j.find("outbox");
    if (outbox != j.end() && outbox->is_array()) {
        for (const auto& entry : *outbox) {
            if (!entry.is_object())
                continue;
            Outbox lists;
            lists.pubkey = stringField(entry, "pubkey");
            lists.savedAt = intField(entry, "savedAt");
            auto urls = entry.find("relays");
            if (urls != entry.end() && urls->is_array()) {
                for (const auto& url : *urls) {
                    if (url.is_string())
                        lists.relays.push_back(url.get<std::string>());
                }
            }
            if (!lists.pubkey.empty())
                config.outbox.push_back(std::move(lists));
        }
    }

    // A metadata relay that the file does not name is still a default: that list
    // has no rows on the Settings screen, so an older file must not hide a relay
    // that the app now knows to ask.
    for (const auto& url : nostr::defaultMetadataRelays()) {
        bool named = false;
        for (const auto& relay : config.metadata) {
            if (relay.url == url)
                named = true;
        }
        if (!named)
            config.metadata.push_back(Relay { url, true });
    }

    tidy(config);
    if (config.relays.empty()) {
        out.error = "the file names no relay";
        return out;
    }

    out.config = std::move(config);
    out.fromFile = true;
    return out;
}

bool save(const std::string& path, const Config& config, std::string* error)
{
    Json j;
    j["v"] = kFormatVersion;

    Json relays = Json::array();
    for (const auto& relay : config.relays)
        relays.push_back(relayToJson(relay));
    j["relays"] = std::move(relays);

    Json curators = Json::array();
    for (const auto& curator : config.curators)
        curators.push_back(curatorToJson(curator));
    j["curators"] = std::move(curators);

    Json outbox = Json::array();
    for (const auto& lists : config.outbox)
        outbox.push_back(outboxToJson(lists));
    j["outbox"] = std::move(outbox);

    Json metadata = Json::array();
    for (const auto& relay : config.metadata)
        metadata.push_back(relayToJson(relay));
    j["metadata"] = std::move(metadata);

    // Two spaces of indent, so the file can be read and edited over FTP.
    std::string reason;
    if (!safewrite::writeText(path, j.dump(2) + "\n", &reason)) {
        if (error != nullptr)
            *error = reason;
        return false;
    }
    if (error != nullptr)
        error->clear();
    return true;
}

std::vector<std::string> relayUrls(const Config& config)
{
    std::vector<std::string> urls;
    urls.reserve(config.relays.size());
    for (const auto& relay : config.relays) {
        if (relay.on)
            urls.push_back(relay.url);
    }
    return urls;
}

std::vector<std::string> metadataUrls(const Config& config)
{
    std::vector<std::string> urls;
    urls.reserve(config.metadata.size());
    for (const auto& relay : config.metadata) {
        if (relay.on)
            urls.push_back(relay.url);
    }
    return urls;
}

std::vector<std::string> curatorNpubs(const Config& config)
{
    std::vector<std::string> npubs;
    npubs.reserve(config.curators.size());
    for (const auto& curator : config.curators) {
        if (curator.on)
            npubs.push_back(curator.npub);
    }
    return npubs;
}

int countRelaysOn(const Config& config)
{
    return static_cast<int>(std::count_if(config.relays.begin(), config.relays.end(),
        [](const Relay& relay) { return relay.on; }));
}

int countCuratorsOn(const Config& config)
{
    return static_cast<int>(std::count_if(config.curators.begin(), config.curators.end(),
        [](const Curator& curator) { return curator.on; }));
}

std::string describe(const Config& config)
{
    return std::to_string(config.relays.size()) + " relays (" + std::to_string(countRelaysOn(config))
        + " on), " + std::to_string(config.curators.size()) + " curators ("
        + std::to_string(countCuratorsOn(config)) + " on), " + std::to_string(config.outbox.size())
        + " outbox lists, " + std::to_string(config.metadata.size()) + " metadata relays";
}

}  // namespace moviearchive::config
