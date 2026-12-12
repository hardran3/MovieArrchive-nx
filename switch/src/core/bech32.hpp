#pragma once

#include <optional>
#include <string>

namespace moviearchive {

// Turns "npub1..." into the 64 character lowercase hex public key.
// Returns std::nullopt for broken input, a wrong checksum or a wrong prefix.
std::optional<std::string> npubToHex(const std::string& npub);

// Turns a 64 character hex public key back into "npub1...".
std::optional<std::string> hexToNpub(const std::string& hex);

}  // namespace moviearchive
