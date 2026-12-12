#pragma once

#include <cstdint>
#include <string>

namespace moviearchive::nostr {

std::string base64Encode(const uint8_t* data, size_t length);

// RFC 6455 wants 16 random bytes in base64 for Sec-WebSocket-Key.
std::string webSocketKeyFromBytes(const uint8_t* data, size_t length);

std::string buildHandshakeRequest(const std::string& host, const std::string& path, const std::string& key);

// True when the response is a 101 with the WebSocket upgrade headers.
// On failure, `error` describes what is wrong.
bool parseHandshakeResponse(const std::string& response, std::string& error);

}  // namespace moviearchive::nostr
