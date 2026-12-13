#pragma once

#include <optional>
#include <string>
#include <vector>

#include "core/movie.hpp"

namespace moviearchive::nostr {

// NIP-01 subscription filter, limited to the fields the app uses.
struct Filter {
    std::vector<int> kinds;
    std::vector<std::string> authors;
    std::vector<std::string> eventIds;  // "#e" tag filter
    std::optional<int64_t> since;
    std::optional<int64_t> until;
    std::optional<int> limit;
};

std::string buildFilterJson(const Filter& filter);

// ["REQ","<subId>",{...}]
std::string buildReq(const std::string& subId, const Filter& filter);

// ["REQ","<subId>",{...},{...},...]. NIP-01 joins the filters with OR, so one
// request can ask for several lists of ids at once.
std::string buildReq(const std::string& subId, const std::vector<Filter>& filters);

// ["CLOSE","<subId>"]
std::string buildClose(const std::string& subId);

enum class FrameType {
    Unknown,
    Event,
    EndOfStoredEvents,  // EOSE
    Notice,
    Closed,
    Ok,
    Auth,
    Count,
};

struct Frame {
    FrameType type = FrameType::Unknown;
    std::string subId;
    std::string message;  // notice text, CLOSED reason, AUTH challenge
    NostrEvent event;
};

// Parses one relay text frame. Unknown or broken frames come back as FrameType::Unknown.
Frame parseFrame(const std::string& frame);

NostrEvent eventFromJson(const std::string& eventJson);

}  // namespace moviearchive::nostr
