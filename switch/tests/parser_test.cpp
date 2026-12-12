// Host test for the ported logic. It compares the C++ parser with the output of
// the untouched TypeScript parseMovieNote() (tests/fixtures/reference.json).
#include <json.hpp>

#include <cstdio>
#include <fstream>
#include <sstream>
#include <set>
#include <string>
#include <vector>

#include "core/bech32.hpp"
#include "core/library_model.hpp"
#include "core/movie_parser.hpp"
#include "core/social_stats.hpp"
#include "nostr/nip01.hpp"
#include "nostr/ws_handshake.hpp"

namespace {

using json = nlohmann::json;
using namespace moviearchive;

int g_failures = 0;

void check(bool condition, const std::string& name, const std::string& detail = "")
{
    if (condition) {
        std::printf("  ok   %s\n", name.c_str());
    } else {
        std::printf("  FAIL %s%s%s\n", name.c_str(), detail.empty() ? "" : " -- ", detail.c_str());
        g_failures++;
    }
}

std::string readFile(const std::string& path)
{
    std::ifstream in(path);
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

std::string joinGenres(const std::vector<std::string>& genres)
{
    std::string out;
    for (size_t i = 0; i < genres.size(); i++) {
        if (i > 0)
            out += ",";
        out += genres[i];
    }
    return out;
}

void expectEqual(const std::string& field, const std::string& expected, const std::string& actual, size_t index,
    const json& event, std::vector<std::string>& problems)
{
    if (expected == actual)
        return;

    std::string preview = event.value("content", "");
    if (preview.size() > 90)
        preview = preview.substr(0, 90) + "...";
    for (auto& c : preview) {
        if (c == '\n')
            c = ' ';
    }
    problems.push_back("event " + std::to_string(index) + " " + field + ": expected [" + expected + "] got ["
        + actual + "] note=[" + preview + "]");
}

NostrEvent eventFromFixture(const json& item)
{
    NostrEvent event;
    event.id = item.value("id", "");
    event.pubkey = item.value("pubkey", "");
    event.created_at = item.value("created_at", 0LL);
    event.kind = item.value("kind", 0);
    event.content = item.value("content", "");
    if (item.contains("tags")) {
        for (const auto& tag : item["tags"]) {
            std::vector<std::string> values;
            for (const auto& value : tag)
                values.push_back(value.get<std::string>());
            event.tags.push_back(values);
        }
    }
    return event;
}

void testParserAgainstTypeScript()
{
    std::printf("parser vs TypeScript reference\n");

    json fixtures;
    json reference;
    try {
        fixtures = json::parse(readFile("fixtures/events.json"));
        reference = json::parse(readFile("fixtures/reference.json"));
    } catch (const std::exception& error) {
        std::printf("  FAIL cannot read fixtures: %s\n", error.what());
        std::printf("       run gen_fixtures.py and gen_reference.ts first\n");
        g_failures++;
        return;
    }

    const auto& events = fixtures["events"];
    std::vector<std::string> problems;
    size_t parsed = 0;
    size_t expectedParsed = 0;

    for (size_t i = 0; i < events.size(); i++) {
        const NostrEvent event = eventFromFixture(events[i]);
        const std::optional<Movie> movie = parseMovieNote(event);

        if (movie.has_value())
            parsed++;

        const json& expected = reference.at(i).at("movie");
        if (!expected.is_null())
            expectedParsed++;

        if (expected.is_null()) {
            if (movie.has_value())
                problems.push_back("event " + std::to_string(i) + " should be skipped but became movie ["
                    + movie->title + "]");
            continue;
        }

        if (!movie.has_value()) {
            problems.push_back("event " + std::to_string(i) + " should be a movie [" + expected.value("title", "")
                + "] but was skipped");
            continue;
        }

        const std::string videoType = movie->isYouTube ? "youtube" : "file";
        expectEqual("title", expected.value("title", ""), movie->title, i, events[i], problems);
        expectEqual("year", expected.value("year", ""), movie->year, i, events[i], problems);
        expectEqual("coverImage", expected.value("coverImage", ""), movie->coverImage, i, events[i], problems);
        expectEqual("videoUrl", expected.value("videoUrl", ""), movie->videoUrl, i, events[i], problems);
        expectEqual("videoType", expected.value("videoType", "file"), videoType, i, events[i], problems);

        std::string genres;
        if (expected.contains("genres")) {
            for (const auto& genre : expected["genres"]) {
                if (!genres.empty())
                    genres += ",";
                genres += genre.get<std::string>();
            }
        }
        expectEqual("genres", genres, joinGenres(movie->genres), i, events[i], problems);
        expectEqual("pubkey", expected.value("pubkey", ""), movie->pubkey, i, events[i], problems);
        expectEqual("createdAt", std::to_string(expected.value("createdAt", 0LL)),
            std::to_string(movie->createdAt), i, events[i], problems);
    }

    const size_t shown = problems.size() < 15 ? problems.size() : 15;
    for (size_t i = 0; i < shown; i++)
        std::printf("  diff %s\n", problems[i].c_str());
    if (problems.size() > shown)
        std::printf("  ... %zu more differences\n", problems.size() - shown);

    check(problems.empty(),
        "all " + std::to_string(events.size()) + " notes match the TypeScript parser",
        std::to_string(problems.size()) + " differences");
    std::printf("  info %zu of %zu notes become movies (%zu expected)\n", parsed, events.size(), expectedParsed);
}

void testNpubDecoding()
{
    std::printf("npub decoding\n");
    json fixtures;
    try {
        fixtures = json::parse(readFile("fixtures/events.json"));
    } catch (const std::exception&) {
        check(false, "fixtures/events.json readable");
        return;
    }

    for (const auto& vector : fixtures["npubs"]) {
        const std::string npub = vector.value("npub", "");
        const std::string expected = vector.value("hex", "");
        const auto decoded = npubToHex(npub);
        check(decoded.has_value() && *decoded == expected, npub.substr(0, 20) + "...",
            decoded.has_value() ? *decoded : std::string("decode failed"));

        if (decoded.has_value()) {
            const auto roundTrip = hexToNpub(*decoded);
            check(roundTrip.has_value() && *roundTrip == npub, "  round trip back to npub");
        }
    }

    check(!npubToHex("npub1invalid").has_value(), "broken npub is rejected");
    check(!npubToHex("nsec1tn2lspfvv7g7fpulpexmjy6xt4c36h6lurq2hxgyn3sxf3drjk3qrchmc3").has_value(),
        "nsec prefix is rejected");
    check(!npubToHex("").has_value(), "empty npub is rejected");
}

void testNip01()
{
    std::printf("NIP-01 messages\n");
    using namespace moviearchive::nostr;

    Filter filter;
    filter.kinds = {1, 0};
    filter.authors = {"aa"};
    filter.since = 100;
    filter.limit = 500;
    check(buildFilterJson(filter) == R"({"authors":["aa"],"kinds":[1,0],"limit":500,"since":100})",
        "filter json", buildFilterJson(filter));
    check(buildReq("sub1", filter) == R"(["REQ","sub1",{"authors":["aa"],"kinds":[1,0],"limit":500,"since":100}])",
        "REQ frame", buildReq("sub1", filter));
    check(buildClose("sub1") == R"(["CLOSE","sub1"])", "CLOSE frame");

    Filter tagFilter;
    tagFilter.kinds = {7, 9735};
    tagFilter.eventIds = {"ee"};
    check(buildFilterJson(tagFilter) == R"({"#e":["ee"],"kinds":[7,9735]})", "#e filter json",
        buildFilterJson(tagFilter));

    const Frame event = parseFrame(
        R"(["EVENT","sub1",{"id":"abc","pubkey":"def","created_at":1234,"kind":1,"tags":[["t","comedy"]],"content":"hi","sig":"ff"}])");
    check(event.type == FrameType::Event, "EVENT frame type");
    check(event.subId == "sub1", "EVENT subscription id");
    check(event.event.id == "abc" && event.event.pubkey == "def" && event.event.kind == 1, "EVENT fields");
    check(event.event.created_at == 1234 && event.event.content == "hi", "EVENT content");
    check(event.event.tags.size() == 1 && event.event.tags[0][1] == "comedy", "EVENT tags");

    check(parseFrame(R"(["EOSE","sub1"])").type == FrameType::EndOfStoredEvents, "EOSE frame");
    check(parseFrame(R"(["NOTICE","slow down"])").message == "slow down", "NOTICE frame");

    const Frame closed = parseFrame(R"(["CLOSED","sub1","auth-required: please authenticate"])");
    check(closed.type == FrameType::Closed && closed.subId == "sub1"
            && closed.message == "auth-required: please authenticate",
        "CLOSED frame");

    const Frame ok = parseFrame(R"(["OK","eventid",true,""])");
    check(ok.type == FrameType::Ok && ok.subId == "eventid", "OK frame");

    check(parseFrame(R"(["AUTH","challenge"])").type == FrameType::Auth, "AUTH frame");
    check(parseFrame("not json").type == FrameType::Unknown, "broken frame is Unknown");
    check(parseFrame(R"(["WEIRD"])").type == FrameType::Unknown, "unknown frame type is Unknown");
}

Movie makeMovie(const std::string& id, const std::string& title, const std::string& year,
    const std::vector<std::string>& genres, int64_t createdAt, int likes, int zaps)
{
    Movie movie;
    movie.id = id;
    movie.title = title;
    movie.year = year;
    movie.genres = genres;
    movie.createdAt = createdAt;
    movie.likes = likes;
    movie.zapAmount = zaps;
    return movie;
}

std::string joinIds(const std::vector<const Movie*>& movies)
{
    std::string out;
    for (const auto* movie : movies) {
        if (!out.empty())
            out += ",";
        out += movie->id;
    }
    return out;
}

void testLibraryModel()
{
    std::printf("library model\n");

    std::vector<Movie> movies;
    movies.push_back(makeMovie("m1", "Alien", "1979", {"Horror", "Sci-Fi"}, 100, 5, 0));
    movies.push_back(makeMovie("m2", "alien nation", "1988", {"Sci-Fi"}, 300, 9, 500));
    movies.push_back(makeMovie("m3", "Zodiac", "2007", {"Thriller"}, 200, 1, 1200));
    movies.push_back(makeMovie("m4", "Unknown Thing", "Unknown", {"Horror"}, 400, 0, 0));
    movies.push_back(makeMovie("m5", "The Thing", "1982", {"Horror", "Sci-Fi"}, 50, 5, 300));
    movies.push_back(makeMovie("m6", "Nosferatu", "1922", {"Horror"}, 60, 3, 0));

    const auto genres4 = collectGenres(movies, 4);
    check(genres4.size() == 1 && genres4[0] == "Horror", "genres with 4 or more movies",
        std::to_string(genres4.size()));
    const auto genres2 = collectGenres(movies, 2);
    check(genres2.size() == 2 && genres2[0] == "Horror" && genres2[1] == "Sci-Fi", "genres sorted",
        std::to_string(genres2.size()));

    LibraryFilter filter;
    filter.sort = SortOption::Alphabetical;
    check(joinIds(filterAndSort(movies, filter)) == "m1,m2,m6,m5,m4,m3", "sort A-Z ignores case",
        joinIds(filterAndSort(movies, filter)));

    filter.sort = SortOption::ReleaseYear;
    check(joinIds(filterAndSort(movies, filter)) == "m3,m2,m5,m1,m6,m4", "sort by year, unknown last",
        joinIds(filterAndSort(movies, filter)));

    filter.sort = SortOption::Likes;
    check(joinIds(filterAndSort(movies, filter)) == "m2,m1,m5,m6,m3,m4", "sort by likes with title ties",
        joinIds(filterAndSort(movies, filter)));

    filter.sort = SortOption::Zaps;
    check(joinIds(filterAndSort(movies, filter)) == "m3,m2,m5,m1,m6,m4", "sort by zaps with title ties",
        joinIds(filterAndSort(movies, filter)));

    filter.sort = SortOption::UploadDate;
    check(joinIds(filterAndSort(movies, filter)) == "m4,m2,m3,m1,m6,m5", "sort by upload date",
        joinIds(filterAndSort(movies, filter)));

    // The favorites filter keeps only the starred films, and the sort still holds.
    filter.favoritesOnly = true;
    const std::set<std::string> favoriteKeys {"m1", "m4"};
    check(joinIds(filterAndSort(movies, filter, nullptr, &favoriteKeys)) == "m4,m1",
        "favorites only", joinIds(filterAndSort(movies, filter, nullptr, &favoriteKeys)));
    check(filterAndSort(movies, filter).empty(), "favorites filter without a watch state shows nothing");
    filter.favoritesOnly = false;

    // Unwatched first: the seen films go last, and each part keeps the date order.
    filter.sort = SortOption::UnwatchedFirst;
    const std::set<std::string> watchedKeys {"m2", "m3"};
    check(joinIds(filterAndSort(movies, filter, &watchedKeys)) == "m4,m1,m6,m5,m2,m3",
        "unwatched first, seen films last",
        joinIds(filterAndSort(movies, filter, &watchedKeys)));
    check(joinIds(filterAndSort(movies, filter)) == "m4,m2,m3,m1,m6,m5",
        "without a watch state every film counts as unseen",
        joinIds(filterAndSort(movies, filter)));
    filter.sort = SortOption::UploadDate;

    filter.genre = "Horror";
    filter.search = "thing";
    check(joinIds(filterAndSort(movies, filter)) == "m4,m5", "genre and search together",
        joinIds(filterAndSort(movies, filter)));

    LibraryFilter empty;
    empty.genre = "Musical";
    check(filterAndSort(movies, empty).empty(), "unknown genre gives an empty grid");

    check(formatSats(0) == "0 sats", "format 0 sats", formatSats(0));
    check(formatSats(500) == "500 sats", "format 500 sats", formatSats(500));
    check(formatSats(1500) == "1.5k sats", "format 1500 sats", formatSats(1500));
    check(formatSats(3400) == "3.4k sats", "format 3400 sats", formatSats(3400));

    check(normalizedCoverUrl("https://image.tmdb.org/t/p/original/abc.jpg")
            == "https://image.tmdb.org/t/p/w342/abc.jpg",
        "tmdb original becomes w342", normalizedCoverUrl("https://image.tmdb.org/t/p/original/abc.jpg"));
    check(normalizedCoverUrl("https://image.tmdb.org/t/p/w1280/abc.jpg")
            == "https://image.tmdb.org/t/p/w342/abc.jpg",
        "tmdb w1280 becomes w342");
    check(normalizedCoverUrl("https://image.tmdb.org/t/p/w342/abc.jpg")
            == "https://image.tmdb.org/t/p/w342/abc.jpg",
        "tmdb w342 stays");
    check(normalizedCoverUrl("https://archive.org/covers/x.jpg") == "https://archive.org/covers/x.jpg",
        "other hosts stay");

    const std::string nameA = coverCacheFileName("https://image.tmdb.org/t/p/original/abc.jpg");
    const std::string nameB = coverCacheFileName("https://image.tmdb.org/t/p/original/abc.jpg");
    const std::string nameC = coverCacheFileName("https://image.tmdb.org/t/p/original/other.jpg");
    check(nameA == nameB, "cover file name is stable", nameA);
    check(nameA != nameC, "different covers get different names");
    check(nameA.size() == 20 && nameA.compare(16, 4, ".jpg") == 0, "cover file name keeps the extension",
        nameA);
    check(coverCacheFileName("https://x/y.PNG").compare(16, 4, ".png") == 0, "extension is lower case",
        coverCacheFileName("https://x/y.PNG"));
}

void testSocialStats()
{
    std::printf("social stats\n");

    json fixtures;
    json reference;
    try {
        fixtures = json::parse(readFile("fixtures/social.json"));
        reference = json::parse(readFile("fixtures/reference_social.json"));
    } catch (const std::exception& error) {
        check(false, "social fixtures readable", error.what());
        return;
    }

    std::vector<NostrEvent> events;
    for (const auto& item : fixtures["events"])
        events.push_back(eventFromFixture(item));

    const auto counts = summarizeInteractions(events);
    const auto movie1 = counts.find("movie1");
    check(movie1 != counts.end() && movie1->second.likes == 2 && movie1->second.zaps == 31,
        "movie1: 2 likes, 31 sats",
        movie1 == counts.end() ? std::string("missing")
                              : std::to_string(movie1->second.likes) + "/" + std::to_string(movie1->second.zaps));

    const auto movie2 = counts.find("movie2");
    // 1000 sats from the amount tag, then 1000 sats from lnbc10u because the zap request is broken.
    check(movie2 != counts.end() && movie2->second.likes == 0 && movie2->second.zaps == 2000,
        "movie2: invoice fallback when the zap request is broken",
        movie2 == counts.end() ? std::string("missing")
                              : std::to_string(movie2->second.likes) + "/" + std::to_string(movie2->second.zaps));

    check(counts.find("movie3") == counts.end(), "kind 1 notes are not interactions");
    check(counts.size() == 2, "notes without an e tag are ignored", std::to_string(counts.size()));

    for (const auto& expected : reference) {
        const std::string invoice = expected.value("invoice", "");
        const int64_t sats = expected.value("sats", 0LL);
        const int64_t ours = bolt11AmountSats(invoice);
        check(ours == sats, "invoice \"" + invoice.substr(0, 16) + (invoice.size() > 16 ? "..." : "") + "\"",
            std::to_string(ours) + " vs TypeScript " + std::to_string(sats));
    }
}

void testWebSocketHandshake()
{
    std::printf("WebSocket handshake\n");
    using namespace moviearchive::nostr;

    check(base64Encode(reinterpret_cast<const uint8_t*>("hello"), 5) == "aGVsbG8=", "base64 of hello");
    const uint8_t zeros[16] = {0};
    check(webSocketKeyFromBytes(zeros, 16) == "AAAAAAAAAAAAAAAAAAAAAA==", "base64 of 16 zero bytes");

    const std::string request = buildHandshakeRequest("relay.damus.io", "/", "key123");
    check(request.rfind("GET / HTTP/1.1\r\n", 0) == 0, "request line");
    check(request.find("Host: relay.damus.io\r\n") != std::string::npos, "Host header");
    check(request.find("Sec-WebSocket-Key: key123\r\n") != std::string::npos, "key header");
    check(request.find("Sec-WebSocket-Version: 13\r\n") != std::string::npos, "version header");
    check(request.find("Upgrade: websocket\r\n") != std::string::npos, "upgrade header");

    const std::string good = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\n"
                             "Connection: Upgrade\r\nSec-WebSocket-Accept: abc=\r\n\r\n";
    std::string error;
    check(parseHandshakeResponse(good, error), "101 response accepted", error);

    const std::string refused = "HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\n\r\n";
    error.clear();
    check(!parseHandshakeResponse(refused, error) && !error.empty(), "400 response rejected", error);

    const std::string noAccept = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\n"
                                 "Connection: Upgrade\r\n\r\n";
    error.clear();
    check(!parseHandshakeResponse(noAccept, error), "missing accept header rejected", error);

    error.clear();
    check(!parseHandshakeResponse("HTTP/1.1 101 Swit", error), "cut response rejected", error);
}

}  // namespace

int main()
{
    testParserAgainstTypeScript();
    testNpubDecoding();
    testNip01();
    testLibraryModel();
    testSocialStats();
    testWebSocketHandshake();

    if (g_failures > 0) {
        std::printf("\n%d check(s) failed\n", g_failures);
        return 1;
    }
    std::printf("\nall checks passed\n");
    return 0;
}
