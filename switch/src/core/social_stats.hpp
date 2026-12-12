#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "core/movie.hpp"

namespace moviearchive {

struct SocialCount {
    int likes = 0;
    int zaps = 0;
};

// Counts kind 7 reactions and kind 9735 zap receipts per referenced event id.
std::map<std::string, SocialCount> summarizeInteractions(const std::vector<NostrEvent>& events);

// Same rule as getBolt11Amount in the TypeScript app: only the human readable
// prefix is read (lnbc<number><m|u|n|p>), no checksum or payload.
int64_t bolt11AmountSats(const std::string& invoice);

}  // namespace moviearchive
