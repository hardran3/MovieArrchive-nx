#include "nostr/nostr_service.hpp"

#include <json.hpp>

#include <algorithm>
#include <memory>
#include <set>

#include "core/movie_parser.hpp"
#include "nostr/defaults.hpp"
#include "nostr/nip01.hpp"

namespace moviearchive::nostr {
namespace {

void logLine(const FetchOptions& options, const std::string& text)
{
    if (options.log)
        options.log(text);
}

// The screen can go away at any time. Stop fetching as soon as it does, so no
// thread is left using sockets while the app shuts them down.
bool stopped(const FetchOptions& options)
{
    return options.isCancelled && options.isCancelled();
}

int64_t nowMs()
{
    return relayhealth::nowMs();
}

}  // namespace

void rememberProfile(std::map<std::string, Profile>& profiles, const NostrEvent& event)
{
    if (event.pubkey.empty() || event.content.empty())
        return;

    Profile& entry = profiles[event.pubkey];
    if (entry.content.empty() || event.created_at >= entry.createdAt) {
        entry.content = event.content;
        entry.createdAt = event.created_at;
    }
}

std::map<std::string, SocialCount> NostrService::fetchSocialStats(const std::vector<std::string>& eventIds,
    const FetchOptions& options, int batchSize)
{
    std::map<std::string, SocialCount> counts;
    if (eventIds.empty() || batchSize <= 0)
        return counts;

    const std::vector<std::string>& relays = options.relays.empty() ? defaultRelays() : options.relays;

    // One socket per relay for the whole pass: opened at that relay's first batch and
    // closed when the pass ends. Each relay is asked once per batch, so 11 batches
    // meant 11 TLS handshakes per relay, which was most of the cost (about 9 s a
    // batch, 100 s a pass). Everything else is the shape of `edb9e3d`, the build that
    // found the interactions every time: one relay at a time, sub id q, 50 ids,
    // poll(100), 4 s of silence, no linger, no request limit.
    std::map<std::string, std::unique_ptr<RelayClient>> sockets;

    std::vector<NostrEvent> interactions;
    std::set<std::string> seenIds;
    size_t batchIndex = 0;
    // Every ask gets its own subscription id. The kept socket sees one REQ per batch,
    // and a relay that has already closed `q` on that connection ends a second REQ
    // with the same name at once, with an empty answer: batches 1 to 10 came back
    // with 0 in 10 ms per relay until each ask had its own id.
    int subCounter = 0;

    for (size_t start = 0; start < eventIds.size(); start += static_cast<size_t>(batchSize)) {
        if (stopped(options)) {
            logLine(options, "social: stopped after " + std::to_string(batchIndex) + " batches");
            break;
        }
        const size_t end = std::min(eventIds.size(), start + static_cast<size_t>(batchSize));
        Filter filter;
        filter.kinds = {7, 9735};
        filter.eventIds.assign(eventIds.begin() + static_cast<long>(start), eventIds.begin() + static_cast<long>(end));

        size_t batchCount = 0;
        for (const auto& relayUrl : relays) {
            if (stopped(options))
                break;
            if (options.health != nullptr && !options.health->healthy(relayUrl, nowMs())) {
                logLine(options, relayUrl + ": skipped, it did not answer before");
                continue;
            }

            RelayClient* client = nullptr;
            const auto found = sockets.find(relayUrl);
            if (found != sockets.end()) {
                client = found->second.get();
            } else {
                auto fresh = std::make_unique<RelayClient>();
                if (fresh->connect(relayUrl, options.relay)) {
                    client = fresh.get();
                    sockets.emplace(relayUrl, std::move(fresh));
                } else {
                    logLine(options, relayUrl + ": " + fresh->lastError());
                }
            }
            if (client == nullptr) {
                if (options.health != nullptr && !stopped(options))
                    options.health->failed(relayUrl, nowMs());
                continue;
            }

            std::vector<NostrEvent> events;
            bool alive = true;
            const std::string subId = "q" + std::to_string(++subCounter);
            if (!client->sendText(buildReq(subId, filter))) {
                logLine(options, relayUrl + ": cannot send REQ");
                alive = false;
            } else {
                bool eose = false;
                int idleMs = 0;
                while (!eose && alive && idleMs < options.pageIdleTimeoutMs && !stopped(options)) {
                    bool sawFrame = false;
                    alive = client->poll(100, [&](const std::string& text) {
                        sawFrame = true;
                        const Frame frame = parseFrame(text);
                        if (frame.type == FrameType::Event) {
                            events.push_back(frame.event);
                        } else if (frame.type == FrameType::EndOfStoredEvents) {
                            eose = true;
                        } else if (frame.type == FrameType::Closed) {
                            logLine(options, relayUrl + ": subscription closed: " + frame.message);
                            eose = true;
                        } else if (frame.type == FrameType::Notice) {
                            logLine(options, relayUrl + ": notice: " + frame.message);
                        }
                    });
                    idleMs = sawFrame ? 0 : idleMs + 100;
                }
            }

            if (!alive) {
                const std::string error = client->lastError();
                if (options.health != nullptr && !stopped(options))
                    options.health->failed(relayUrl, nowMs());
                logLine(options, relayUrl + ": " + error);
                sockets.erase(relayUrl);  // the destructor closes the socket
                continue;
            }
            if (options.health != nullptr)
                options.health->ok(relayUrl);

            client->sendText(buildClose(subId));
            for (auto& event : events) {
                if (seenIds.insert(event.id).second) {
                    interactions.push_back(std::move(event));
                    batchCount++;
                }
            }
            logLine(options, relayUrl + ": " + std::to_string(events.size()) + " replies");
        }

        logLine(options, "social batch " + std::to_string(batchIndex++) + ": " + std::to_string(batchCount)
                + " interactions");
    }

    return summarizeInteractions(interactions);
}

std::vector<NostrEvent> NostrService::fetchNotes(const std::vector<std::string>& authors,
    const std::vector<int>& kinds, int64_t since, const FetchOptions& options, int* relaysAnswered)
{
    std::vector<NostrEvent> collected;
    std::set<std::string> seenIds;

    const std::vector<std::string>& relays = options.relays.empty() ? defaultRelays() : options.relays;
    static int subCounter = 0;

    for (const auto& relayUrl : relays) {
        if (stopped(options))
            break;
        if (options.health != nullptr && !options.health->healthy(relayUrl, nowMs())) {
            logLine(options, relayUrl + ": skipped, it did not answer before");
            continue;
        }

        // A fresh socket for this relay, closed at the end of the relay's turn.
        RelayClient client;
        if (!client.connect(relayUrl, options.relay)) {
            if (options.health != nullptr)
                options.health->failed(relayUrl, nowMs());
            logLine(options, relayUrl + ": " + client.lastError());
            continue;
        }
        if (options.health != nullptr)
            options.health->ok(relayUrl);
        logLine(options, relayUrl + ": connected");
        if (relaysAnswered != nullptr)
            (*relaysAnswered)++;

        int64_t until = 0;
        int page = 0;
        size_t totalForRelay = 0;
        const int64_t startedAt = nowMs();

        while (page < options.maxPages && !stopped(options)
            && nowMs() - startedAt < options.requestTimeoutMs) {
            Filter filter;
            filter.kinds = kinds;
            filter.authors = authors;
            filter.limit = options.pageSize;
            if (since > 0)
                filter.since = since;
            if (until > 0)
                filter.until = until;

            const std::string subId = "mv" + std::to_string(++subCounter);
            if (!client.sendText(buildReq(subId, filter))) {
                logLine(options, relayUrl + ": cannot send REQ");
                break;
            }

            std::vector<NostrEvent> pageEvents;
            bool eose = false;
            bool alive = true;
            int64_t lastFrameMs = nowMs();

            while (!eose && alive && nowMs() - lastFrameMs < options.pageIdleTimeoutMs) {
                bool sawFrame = false;
                alive = client.poll(100, [&](const std::string& text) {
                    sawFrame = true;
                    const Frame frame = parseFrame(text);
                    if (frame.type == FrameType::Event) {
                        pageEvents.push_back(frame.event);
                    } else if (frame.type == FrameType::EndOfStoredEvents) {
                        eose = true;
                    } else if (frame.type == FrameType::Closed) {
                        logLine(options, relayUrl + ": subscription closed: " + frame.message);
                        eose = true;
                    } else if (frame.type == FrameType::Notice) {
                        logLine(options, relayUrl + ": notice: " + frame.message);
                    }
                });
                if (sawFrame)
                    lastFrameMs = nowMs();
            }

            client.sendText(buildClose(subId));

            for (auto& event : pageEvents) {
                if (seenIds.insert(event.id).second) {
                    collected.push_back(std::move(event));
                    totalForRelay++;
                }
            }

            logLine(options, relayUrl + ": page " + std::to_string(page) + ", "
                    + std::to_string(pageEvents.size()) + " notes, " + (eose ? "EOSE" : "timeout"));

            if (!alive) {
                if (options.health != nullptr && !stopped(options))
                    options.health->failed(relayUrl, nowMs());
                logLine(options, relayUrl + ": " + client.lastError());
                break;
            }
            if (!eose || pageEvents.empty() || static_cast<int>(pageEvents.size()) < options.pageSize)
                break;

            int64_t oldest = pageEvents.front().created_at;
            for (const auto& event : pageEvents)
                oldest = std::min(oldest, event.created_at);
            if (oldest <= 0)
                break;
            // A full page of notes that share one second: step back by one, as the
            // TypeScript app does, so the older ones are not lost.
            if (until > 0 && oldest >= until)
                until = oldest - 1;
            else
                until = oldest;
            page++;
        }

        logLine(options, relayUrl + ": " + std::to_string(totalForRelay) + " new notes");
    }

    std::sort(collected.begin(), collected.end(), [](const NostrEvent& a, const NostrEvent& b) {
        return a.created_at > b.created_at;
    });
    return collected;
}

Library NostrService::fetchLibrary(const std::vector<std::string>& curatorPubkeys, int64_t since,
    const FetchOptions& options, int* relaysAnswered,
    const std::map<std::string, Profile>* knownProfiles)
{
    Library library;
    if (knownProfiles != nullptr)
        library.profiles = *knownProfiles;
    if (curatorPubkeys.empty()) {
        logLine(options, "no curators configured");
        return library;
    }

    const std::vector<NostrEvent> events = fetchNotes(curatorPubkeys, {1, 0}, since, options, relaysAnswered);

    for (const auto& event : events) {
        if (event.kind == 0) {
            // Newest wins: a slow relay can send an old profile after a new one.
            rememberProfile(library.profiles, event);
            continue;
        }
        if (event.kind != 1)
            continue;

        std::optional<Movie> movie = parseMovieNote(event);
        if (movie.has_value())
            library.movies.push_back(std::move(*movie));
    }

    // Attach curator profiles, like enrichMoviesWithProfiles() in the TypeScript app.
    for (auto& movie : library.movies) {
        const auto it = library.profiles.find(movie.pubkey);
        if (it == library.profiles.end())
            continue;
        try {
            const nlohmann::json profile = nlohmann::json::parse(it->second.content);
            CuratorProfile curator;
            if (profile.contains("name") && profile["name"].is_string())
                curator.name = profile["name"].get<std::string>();
            else if (profile.contains("display_name") && profile["display_name"].is_string())
                curator.name = profile["display_name"].get<std::string>();
            if (profile.contains("picture") && profile["picture"].is_string())
                curator.picture = profile["picture"].get<std::string>();
            if (profile.contains("lud16") && profile["lud16"].is_string())
                curator.lud16 = profile["lud16"].get<std::string>();
            if (profile.contains("about") && profile["about"].is_string())
                curator.about = profile["about"].get<std::string>();
            movie.curator = curator;
        } catch (const std::exception&) {
            // Broken profile JSON: leave the movie without a curator.
        }
    }

    return library;
}

}  // namespace moviearchive::nostr
