// Host test for core/config: a good file, a broken file and a missing file.
#include <cassert>
#include <cstdio>
#include <string>

#include "core/config.hpp"

using namespace moviearchive;

namespace {

std::string readAll(const std::string& path)
{
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr)
        return {};
    std::string text;
    char buffer[512];
    size_t read = 0;
    while ((read = std::fread(buffer, 1, sizeof(buffer), file)) > 0)
        text.append(buffer, read);
    std::fclose(file);
    return text;
}

void writeAll(const std::string& path, const std::string& text)
{
    std::FILE* file = std::fopen(path.c_str(), "wb");
    assert(file != nullptr);
    std::fwrite(text.data(), 1, text.size(), file);
    std::fclose(file);
}

}  // namespace

int main()
{
    const std::string path = "build/test-config.json";
    std::remove(path.c_str());

    // A missing file gives the defaults, and it is not called an error.
    const config::Loaded missing = config::load(path);
    assert(!missing.fromFile);
    assert(missing.error.empty());
    assert(missing.config.relays.size() == 5);
    assert(missing.config.curators.size() == 4);
    assert(missing.config.outbox.empty());
    assert(missing.config.relays[0].url == "wss://relay.damus.io");
    assert(missing.config.relays[0].on);
    assert(missing.config.curators[0].npub.rfind("npub1", 0) == 0);
    assert(config::countRelaysOn(missing.config) == 5);
    assert(config::countCuratorsOn(missing.config) == 4);
    std::printf("config: a missing file gives the defaults\n");

    // The defaults can be written and read back.
    std::string error = "not cleared";
    assert(config::save(path, missing.config, &error));
    assert(error.empty());

    const config::Loaded saved = config::load(path);
    assert(saved.fromFile);
    assert(saved.error.empty());
    assert(saved.config.relays.size() == 5);
    assert(saved.config.curators.size() == 4);
    assert(saved.config.curators[1].npub == missing.config.curators[1].npub);
    std::printf("config: the defaults go to the card and come back\n");

    // A name, a switch and an outbox list survive the round trip.
    config::Config full;
    full.relays = { { "wss://a.example", true }, { "wss://b.example", false } };
    full.curators = { { "npub1aaa", false, "KinoStr" }, { "npub1bbb", true, {} } };
    full.outbox = { { "hexabc", { "wss://own.example", "wss://other.example" }, 1765670400 } };
    assert(config::save(path, full, &error));

    const config::Loaded again = config::load(path);
    assert(again.fromFile);
    assert(again.config.relays.size() == 2);
    assert(again.config.relays[1].url == "wss://b.example");
    assert(!again.config.relays[1].on);
    assert(again.config.curators.size() == 2);
    assert(again.config.curators[0].name == "KinoStr");
    assert(!again.config.curators[0].on);
    assert(again.config.outbox.size() == 1);
    assert(again.config.outbox[0].pubkey == "hexabc");
    assert(again.config.outbox[0].relays.size() == 2);
    assert(again.config.outbox[0].savedAt == 1765670400);
    std::printf("config: entries, switches and outbox lists round trip\n");

    // Only the entries that are on go to the worker, in file order.
    const auto urls = config::relayUrls(again.config);
    assert(urls.size() == 1);
    assert(urls[0] == "wss://a.example");
    const auto npubs = config::curatorNpubs(again.config);
    assert(npubs.size() == 1);
    assert(npubs[0] == "npub1bbb");
    assert(config::countRelaysOn(again.config) == 1);
    assert(config::countCuratorsOn(again.config) == 1);
    assert(config::describe(again.config)
        == "2 relays (1 on), 2 curators (1 on), 1 outbox lists, 3 metadata relays");
    // The metadata relays come with the defaults, and a file from before them
    // still gets them.
    assert(again.config.metadata.size() == 3);
    assert(again.config.metadata[0].url == "wss://purplepag.es");
    assert(again.config.metadata[2].url == "wss://indexer.coracle.social");
    assert(config::metadataUrls(again.config).size() == 3);
    std::printf("config: the switches choose what the worker gets\n");

    // A hand-written file: no "on", a second copy of one relay, an empty url and
    // a field we do not know. The list is cleaned, and the unknown field costs
    // nothing.
    writeAll(path,
        "{\n"
        "  \"v\": 1,\n"
        "  \"relays\": [\n"
        "    { \"url\": \"wss://a.example\" },\n"
        "    { \"url\": \"wss://a.example\", \"on\": true },\n"
        "    { \"url\": \"\" },\n"
        "    { \"url\": \"wss://c.example\", \"on\": false }\n"
        "  ],\n"
        "  \"curators\": [\n"
        "    { \"npub\": \"npub1aaa\", \"name\": \"Someone\" },\n"
        "    { \"npub\": \"npub1aaa\" }\n"
        "  ],\n"
        "  \"comment\": \"written by hand\"\n"
        "}\n");
    const config::Loaded handMade = config::load(path);
    assert(handMade.fromFile);
    assert(handMade.error.empty());
    assert(handMade.config.relays.size() == 2);
    assert(handMade.config.relays[0].on);
    assert(!handMade.config.relays[1].on);
    assert(handMade.config.curators.size() == 1);
    assert(handMade.config.curators[0].name == "Someone");
    assert(handMade.config.outbox.empty());
    std::printf("config: a hand-written file is cleaned, not refused\n");

    // A broken file gives the defaults and the reason, and the file is left as
    // it is: a person may be editing it over FTP.
    const std::string broken = "{ not json";
    writeAll(path, broken);
    const config::Loaded bad = config::load(path);
    assert(!bad.fromFile);
    assert(!bad.error.empty());
    assert(bad.config.relays.size() == 5);
    assert(readAll(path) == broken);
    std::printf("config: a broken file gives the defaults and is not overwritten\n");

    // A file of the wrong version is refused the same way.
    writeAll(path, "{ \"v\": 7, \"relays\": [] }");
    const config::Loaded wrongVersion = config::load(path);
    assert(!wrongVersion.fromFile);
    assert(!wrongVersion.error.empty());
    std::printf("config: another version is refused\n");

    // A file that names no relay is refused too, because an empty list would
    // look like the network is down.
    writeAll(path, "{ \"v\": 1, \"relays\": [] }");
    const config::Loaded noRelay = config::load(path);
    assert(!noRelay.fromFile);
    assert(!noRelay.error.empty());
    assert(noRelay.config.relays.size() == 5);
    std::printf("config: a file with no relay is refused\n");

    // A metadata list that names one relay keeps it and gets the ones that come
    // with the defaults, so a card file from an older build is not stuck with two.
    writeAll(path,
        "{\n"
        "  \"v\": 1,\n"
        "  \"relays\": [ { \"url\": \"wss://a.example\" } ],\n"
        "  \"metadata\": [ { \"url\": \"wss://purplepag.es\" }, { \"url\": \"wss://mine.example\" } ]\n"
        "}\n");
    const config::Loaded older = config::load(path);
    assert(older.fromFile);
    assert(older.config.metadata.size() == 4);
    assert(older.config.metadata[0].url == "wss://purplepag.es");
    assert(older.config.metadata[1].url == "wss://mine.example");
    assert(older.config.metadata[3].url == "wss://indexer.coracle.social");
    assert(config::metadataUrls(older.config).size() == 4);
    std::printf("config: a metadata list from an older build gets the defaults\n");

    std::remove(path.c_str());
    std::printf("config_test: all checks passed\n");
    return 0;
}
