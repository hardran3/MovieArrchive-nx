#include "core/bech32.hpp"

#include <cctype>
#include <cstdint>
#include <vector>

namespace moviearchive {
namespace {

const char* kCharset = "qpzry9x8gf2tvdw0s3jn54khce6mua7l";
const char kHexDigits[] = "0123456789abcdef";

uint32_t polymod(const std::vector<int>& values)
{
    static const uint32_t generators[5] = {0x3b6a57b2, 0x26508e6d, 0x1ea119fa, 0x3d4233dd, 0x2a1462b3};
    uint32_t chk = 1;
    for (int value : values) {
        const uint32_t top = chk >> 25;
        chk = ((chk & 0x1ffffff) << 5) ^ static_cast<uint32_t>(value);
        for (int i = 0; i < 5; i++) {
            if ((top >> i) & 1)
                chk ^= generators[i];
        }
    }
    return chk;
}

std::vector<int> expandHrp(const std::string& hrp)
{
    std::vector<int> out;
    out.reserve(hrp.size() * 2 + 1);
    for (char c : hrp)
        out.push_back(static_cast<unsigned char>(c) >> 5);
    out.push_back(0);
    for (char c : hrp)
        out.push_back(static_cast<unsigned char>(c) & 31);
    return out;
}

int charsetIndex(char c)
{
    for (int i = 0; i < 32; i++) {
        if (kCharset[i] == c)
            return i;
    }
    return -1;
}

// 5 bit words to 8 bit bytes; pad=false rejects leftover bits, like BIP-173.
bool convertBits(const std::vector<int>& in, int fromBits, int toBits, bool pad, std::vector<uint8_t>& out)
{
    int acc = 0;
    int bits = 0;
    const int maxv = (1 << toBits) - 1;
    for (int value : in) {
        if (value < 0 || (value >> fromBits) != 0)
            return false;
        acc = (acc << fromBits) | value;
        bits += fromBits;
        while (bits >= toBits) {
            bits -= toBits;
            out.push_back(static_cast<uint8_t>((acc >> bits) & maxv));
        }
    }
    if (pad) {
        if (bits > 0)
            out.push_back(static_cast<uint8_t>((acc << (toBits - bits)) & maxv));
    } else if (bits >= fromBits || ((acc << (toBits - bits)) & maxv) != 0) {
        return false;
    }
    return true;
}

}  // namespace

std::optional<std::string> npubToHex(const std::string& npub)
{
    if (npub.size() < 8 || npub.size() > 90)
        return std::nullopt;

    bool hasLower = false;
    bool hasUpper = false;
    for (char c : npub) {
        if (std::islower(static_cast<unsigned char>(c)))
            hasLower = true;
        if (std::isupper(static_cast<unsigned char>(c)))
            hasUpper = true;
        if (c < 33 || c > 126)
            return std::nullopt;
    }
    if (hasLower && hasUpper)
        return std::nullopt;

    std::string data = npub;
    for (auto& c : data)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    const size_t sep = data.rfind('1');
    if (sep == std::string::npos || sep == 0 || sep + 7 > data.size())
        return std::nullopt;

    const std::string hrp = data.substr(0, sep);
    if (hrp != "npub")
        return std::nullopt;

    std::vector<int> values = expandHrp(hrp);
    for (size_t i = sep + 1; i < data.size(); i++) {
        const int v = charsetIndex(data[i]);
        if (v < 0)
            return std::nullopt;
        values.push_back(v);
    }
    if (polymod(values) != 1)
        return std::nullopt;

    std::vector<int> payload;
    for (size_t i = sep + 1; i + 6 < data.size(); i++)
        payload.push_back(charsetIndex(data[i]));

    std::vector<uint8_t> bytes;
    if (!convertBits(payload, 5, 8, false, bytes) || bytes.size() != 32)
        return std::nullopt;

    std::string hex;
    hex.reserve(64);
    for (uint8_t b : bytes) {
        hex.push_back(kHexDigits[b >> 4]);
        hex.push_back(kHexDigits[b & 0x0f]);
    }
    return hex;
}

std::optional<std::string> hexToNpub(const std::string& hex)
{
    if (hex.size() != 64)
        return std::nullopt;

    std::vector<int> bytes;
    bytes.reserve(32);
    for (size_t i = 0; i < hex.size(); i += 2) {
        int value = 0;
        for (int k = 0; k < 2; k++) {
            const char c = static_cast<char>(std::tolower(static_cast<unsigned char>(hex[i + k])));
            int digit = -1;
            if (c >= '0' && c <= '9')
                digit = c - '0';
            else if (c >= 'a' && c <= 'f')
                digit = c - 'a' + 10;
            if (digit < 0)
                return std::nullopt;
            value = (value << 4) | digit;
        }
        bytes.push_back(value);
    }

    std::vector<uint8_t> input;
    input.reserve(32);
    for (int b : bytes)
        input.push_back(static_cast<uint8_t>(b));

    std::vector<int> words;
    int acc = 0;
    int bits = 0;
    for (uint8_t byte : input) {
        acc = (acc << 8) | byte;
        bits += 8;
        while (bits >= 5) {
            bits -= 5;
            words.push_back((acc >> bits) & 31);
        }
    }
    if (bits > 0)
        words.push_back((acc << (5 - bits)) & 31);

    std::vector<int> values = expandHrp("npub");
    for (int w : words)
        values.push_back(w);
    for (int i = 0; i < 6; i++)
        values.push_back(0);
    const uint32_t mod = polymod(values) ^ 1;

    std::string out = "npub1";
    for (int w : words)
        out.push_back(kCharset[w]);
    for (int i = 0; i < 6; i++)
        out.push_back(kCharset[(mod >> (5 * (5 - i))) & 31]);
    return out;
}

}  // namespace moviearchive
