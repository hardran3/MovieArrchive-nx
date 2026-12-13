#include "nostr/nostr_service.hpp"

#include <json.hpp>

#include <algorithm>
#include <chrono>
#include <set>
#include <thread>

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

NostrService::NostrService() = default;

// The pool closes its sockets here, when the run is over.
NostrService::~NostrService() = default;

RelayClient* NostrService::acquire(const std::string& url, const RelayOptions& relayOptions, std::string& error)
{
    const auto it = pool_.find(url);
    if (it != pool_.end()) {
        // A kept socket may be one the relay already hung up on. A zero-wait read
        // says so now, before a request goes into it and waits for an answer that
        // never comes.
        bool alive = it->second->isConnected();
        if (alive)
            alive = it->second->poll(0, [](const std::string&) {});
        if (alive) {
            error.clear();
            return it->second.get();
        }
        pool_.erase(it);
    }

    auto client = std::make_unique<RelayClient>();
    if (!client->connect(url, relayOptions)) {
        error = client->lastError();
        return nullptr;
    }

    RelayClient* raw = client.get();
    pool_[url] = std::move(client);
    error.clear();
    return raw;
}

void NostrService::drop(const std::string& url)
{
    pool_.erase(url);
}

std::vector<NostrEvent> NostrService::fetchByFilter(const Filter& filter, const FetchOptions& options)
{
    std::vector<NostrEvent> collected;
    std::set<std::string> seenIds;

    const std::vector<std::string>& relays = options.relays.empty() ? defaultRelays() : options.relays;

    struct Slot {
        std::string url;
        RelayClient* client = nullptr;
        int64_t lastFrameMs = 0;
        int count = 0;
        bool eose = false;
        bool dead = false;
        bool retried = false;
    };
    std::vector<Slot> slots;
    // One id for this request, and never one that was used before on these sockets.
    const std::string subId = "q" + std::to_string(++subCounter_);

    // Every relay gets the same REQ at once, like subscribeMany() in the browser:
    // the answers arrive together and a slow relay holds only itself.
    for (const auto& relayUrl : relays) {
        if (stopped(options))
            break;
        if (options.health != nullptr && !options.health->healthy(relayUrl, nowMs())) {
            logLine(options, relayUrl + ": skipped, it did not answer before");
            continue;
        }

        std::string error;
        RelayClient* client = acquire(relayUrl, options.relay, error);
        if (client == nullptr) {
            if (options.health != nullptr)
                options.health->failed(relayUrl, nowMs());
            logLine(options, relayUrl + ": " + error);
            continue;
        }
        if (!client->sendText(buildReq(subId, filter))) {
            logLine(options, relayUrl + ": cannot send REQ");
            drop(relayUrl);
            continue;
        }
        if (options.health != nullptr)
            options.health->ok(relayUrl);

        Slot slot;
        slot.url = relayUrl;
        slot.client = client;
        slot.lastFrameMs = nowMs();
        slots.push_back(std::move(slot));
    }

    auto readSlot = [&](Slot& slot) {
        bool sawFrame = false;
        const bool alive = slot.client->poll(0, [&](const std::string& text) {
            sawFrame = true;
            const Frame frame = parseFrame(text);
            if (frame.type == FrameType::Event) {
                if (seenIds.insert(frame.event.id).second) {
                    collected.push_back(frame.event);
                    slot.count++;
                }
            } else if (frame.type == FrameType::EndOfStoredEvents) {
                slot.eose = true;
            } else if (frame.type == FrameType::Closed) {
                logLine(options, slot.url + ": subscription closed: " + frame.message);
                slot.eose = true;
            } else if (frame.type == FrameType::Notice) {
                logLine(options, slot.url + ": notice: " + frame.message);
            }
        });

        if (!alive) {
            // A socket that dies before it said one thing was probably hung up by
            // the relay already: that costs the relay nothing, and one new socket
            // gets the request.
            const bool stale = slot.count == 0 && !slot.eose && !slot.retried;
            const std::string why = slot.client->lastError();
            drop(slot.url);
            slot.client = nullptr;

            if (stale && !stopped(options)) {
                slot.retried = true;
                std::string error;
                RelayClient* fresh = acquire(slot.url, options.relay, error);
                if (fresh != nullptr && fresh->sendText(buildReq(subId, filter))) {
                    slot.client = fresh;
                    slot.lastFrameMs = nowMs();
                    logLine(options, slot.url + ": tried again on a new socket");
                    return;
                }
                if (fresh != nullptr)
                    drop(slot.url);
                logLine(options, slot.url + ": " + (error.empty() ? std::string("cannot send REQ") : error));
                return;
            }

            slot.dead = true;
            if (options.health != nullptr && !stopped(options))
                options.health->failed(slot.url, nowMs());
            logLine(options, slot.url + ": " + why);
            return;
        }
        if (sawFrame)
            slot.lastFrameMs = nowMs();
    };

    const int64_t startedAt = nowMs();
    bool timedOut = false;

    for (;;) {
        if (stopped(options))
            break;

        bool anyOpen = false;
        for (auto& slot : slots) {
            if (slot.dead || slot.eose)
                continue;
            anyOpen = true;
            readSlot(slot);
        }
        if (!anyOpen)
            break;

        if (nowMs() - startedAt >= options.requestTimeoutMs) {
            timedOut = true;
            break;
        }

        // A relay that says nothing for this long gives up on this request only:
        // the socket stays open for the next one.
        for (auto& slot : slots) {
            if (slot.dead || slot.eose)
                continue;
            if (nowMs() - slot.lastFrameMs >= options.pageIdleTimeoutMs)
                slot.eose = true;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    if (timedOut) {
        for (auto& slot : slots) {
            if (!slot.dead && !slot.eose)
                logLine(options, slot.url + ": request timeout");
        }
    }

    // A late reply is a reply: keep reading for a moment after the first EOSE, all
    // relays together. This is the linger of the browser app.
    if (options.lingerMs > 0 && !stopped(options)) {
        const int64_t lingerStart = nowMs();
        while (nowMs() - lingerStart < options.lingerMs) {
            bool anyAlive = false;
            for (auto& slot : slots) {
                if (slot.dead || slot.client == nullptr)
                    continue;
                anyAlive = true;
                readSlot(slot);
            }
            if (!anyAlive)
                break;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }

    for (auto& slot : slots) {
        if (slot.dead || slot.client == nullptr)
            continue;
        slot.client->sendText(buildClose(subId));
        logLine(options, slot.url + ": " + std::to_string(slot.count) + " replies");
    }

    return collected;
}

std::map<std::string, SocialCount> NostrService::fetchSocialStats(const std::vector<std::string>& eventIds,
    const FetchOptions& options, int batchSize)
{
    std::map<std::string, SocialCount> counts;
    if (eventIds.empty() || batchSize <= 0)
        return counts;

    std::vector<NostrEvent> interactions;
    size_t batchIndex = 0;

    for (size_t start = 0; start < eventIds.size(); start += static_cast<size_t>(batchSize)) {
        if (stopped(options)) {
            logLine(options, "social: stopped after " + std::to_string(batchIndex) + " batches");
            break;
        }
        const size_t end = std::min(eventIds.size(), start + static_cast<size_t>(batchSize));
        Filter filter;
        filter.kinds = {7, 9735};
        filter.eventIds.assign(eventIds.begin() + static_cast<long>(start), eventIds.begin() + static_cast<long>(end));

        const std::vector<NostrEvent> events = fetchByFilter(filter, options);
        interactions.insert(interactions.end(), events.begin(), events.end());
        logLine(options, "social batch " + std::to_string(batchIndex++) + ": " + std::to_string(events.size())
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

    for (const auto& relayUrl : relays) {
        if (stopped(options))
            break;
        if (options.health != nullptr && !options.health->healthy(relayUrl, nowMs())) {
            logLine(options, relayUrl + ": skipped, it did not answer before");
            continue;
        }

        std::string error;
        RelayClient* client = acquire(relayUrl, options.relay, error);
        if (client == nullptr) {
            if (options.health != nullptr)
                options.health->failed(relayUrl, nowMs());
            logLine(options, relayUrl + ": " + error);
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

            const std::string subId = "mv" + std::to_string(++subCounter_);
            if (!client->sendText(buildReq(subId, filter))) {
                logLine(options, relayUrl + ": cannot send REQ");
                break;
            }

            std::vector<NostrEvent> pageEvents;
            bool eose = false;
            bool alive = true;
            int64_t lastFrameMs = nowMs();

            while (!eose && alive && nowMs() - lastFrameMs < options.pageIdleTimeoutMs) {
                bool sawFrame = false;
                alive = client->poll(100, [&](const std::string& text) {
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

            client->sendText(buildClose(subId));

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
                logLine(options, relayUrl + ": " + client->lastError());
                drop(relayUrl);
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
