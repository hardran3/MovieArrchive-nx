#include "nostr/ws_handshake.hpp"

#include <algorithm>
#include <cctype>

namespace moviearchive::nostr {
namespace {

const char* kAlphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string lowerAscii(std::string text)
{
    for (auto& c : text)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

bool hasHeader(const std::string& headers, const std::string& name, const std::string& expectedValue)
{
    size_t pos = 0;
    while (pos < headers.size()) {
        size_t end = headers.find("\r\n", pos);
        if (end == std::string::npos)
            end = headers.size();
        const std::string line = lowerAscii(headers.substr(pos, end - pos));
        const size_t colon = line.find(':');
        if (colon != std::string::npos) {
            std::string key = line.substr(0, colon);
            std::string value = line.substr(colon + 1);
            while (!key.empty() && key.back() == ' ')
                key.pop_back();
            const size_t valueStart = value.find_first_not_of(' ');
            value = valueStart == std::string::npos ? std::string() : value.substr(valueStart);
            if (key == name && (expectedValue.empty() || value.find(expectedValue) != std::string::npos))
                return true;
        }
        pos = end + 2;
    }
    return false;
}

}  // namespace

std::string base64Encode(const uint8_t* data, size_t length)
{
    std::string out;
    out.reserve(((length + 2) / 3) * 4);
    size_t i = 0;
    for (; i + 2 < length; i += 3) {
        const uint32_t v = (uint32_t(data[i]) << 16) | (uint32_t(data[i + 1]) << 8) | data[i + 2];
        out.push_back(kAlphabet[(v >> 18) & 63]);
        out.push_back(kAlphabet[(v >> 12) & 63]);
        out.push_back(kAlphabet[(v >> 6) & 63]);
        out.push_back(kAlphabet[v & 63]);
    }
    if (i + 1 == length) {
        const uint32_t v = uint32_t(data[i]) << 16;
        out.push_back(kAlphabet[(v >> 18) & 63]);
        out.push_back(kAlphabet[(v >> 12) & 63]);
        out += "==";
    } else if (i + 2 == length) {
        const uint32_t v = (uint32_t(data[i]) << 16) | (uint32_t(data[i + 1]) << 8);
        out.push_back(kAlphabet[(v >> 18) & 63]);
        out.push_back(kAlphabet[(v >> 12) & 63]);
        out.push_back(kAlphabet[(v >> 6) & 63]);
        out.push_back('=');
    }
    return out;
}

std::string webSocketKeyFromBytes(const uint8_t* data, size_t length)
{
    return base64Encode(data, length);
}

std::string buildHandshakeRequest(const std::string& host, const std::string& path, const std::string& key)
{
    std::string request = "GET ";
    request += path.empty() ? "/" : path;
    request += " HTTP/1.1\r\nHost: ";
    request += host;
    request += "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: ";
    request += key;
    // A browser sends Origin, and a relay that filters by it takes us for a client
    // without one. The name is ours and means nothing to the relay.
    request += "\r\nSec-WebSocket-Version: 13\r\nUser-Agent: MovieArchive/0.1"
               "\r\nOrigin: https://moviearchive.local\r\n\r\n";
    return request;
}

bool parseHandshakeResponse(const std::string& response, std::string& error)
{
    const size_t headerEnd = response.find("\r\n\r\n");
    if (headerEnd == std::string::npos) {
        error = "handshake response is incomplete";
        return false;
    }

    const std::string headers = response.substr(0, headerEnd);
    const size_t lineEnd = headers.find("\r\n");
    const std::string statusLine = headers.substr(0, lineEnd);

    if (statusLine.find(" 101") == std::string::npos) {
        error = "relay refused the upgrade: " + statusLine;
        return false;
    }
    if (!hasHeader(headers, "upgrade", "websocket")) {
        error = "missing Upgrade: websocket header";
        return false;
    }
    if (!hasHeader(headers, "connection", "upgrade")) {
        error = "missing Connection: Upgrade header";
        return false;
    }
    if (!hasHeader(headers, "sec-websocket-accept", "")) {
        error = "missing Sec-WebSocket-Accept header";
        return false;
    }
    return true;
}

}  // namespace moviearchive::nostr
