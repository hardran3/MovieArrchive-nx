#include "core/social_stats.hpp"

#include <cctype>
#include <cstdlib>
#include <json.hpp>

namespace moviearchive {
namespace {

const std::string* firstTag(const NostrEvent& event, const std::string& name, size_t valueIndex = 1)
{
    for (const auto& tag : event.tags) {
        if (!tag.empty() && tag[0] == name && tag.size() > valueIndex)
            return &tag[valueIndex];
    }
    return nullptr;
}

}  // namespace

int64_t bolt11AmountSats(const std::string& invoice)
{
    // ^lnbc(\d+)([munp]?)
    if (invoice.size() < 5 || invoice.compare(0, 4, "lnbc") != 0)
        return 0;

    size_t i = 4;
    size_t digitsStart = i;
    while (i < invoice.size() && std::isdigit(static_cast<unsigned char>(invoice[i])))
        i++;
    if (i == digitsStart)
        return 0;

    const int64_t value = std::atoll(invoice.substr(digitsStart, i - digitsStart).c_str());
    const char multiplier = i < invoice.size() ? invoice[i] : '\0';

    // The TypeScript returns 0 when there is no multiplier at all.
    switch (multiplier) {
    case 'm':
        return value * 100000;  // 1 mBTC = 100000 sats
    case 'u':
        return value * 100;
    case 'n':
        return (value * 100) / 1000;
    case 'p':
        return value / 10000;
    default:
        return 0;
    }
}

std::map<std::string, SocialCount> summarizeInteractions(const std::vector<NostrEvent>& events)
{
    std::map<std::string, SocialCount> counts;

    for (const auto& event : events) {
        if (event.kind != 7 && event.kind != 9735)
            continue;

        const std::string* target = firstTag(event, "e");
        if (target == nullptr)
            continue;

        SocialCount& count = counts[*target];

        if (event.kind == 7) {
            count.likes += 1;
            continue;
        }

        int64_t sats = 0;
        const std::string* description = firstTag(event, "description");
        if (description != nullptr) {
            try {
                const nlohmann::json request = nlohmann::json::parse(*description);
                if (request.contains("tags") && request["tags"].is_array()) {
                    for (const auto& tag : request["tags"]) {
                        if (tag.is_array() && tag.size() >= 2 && tag[0].is_string()
                            && tag[0].get<std::string>() == "amount" && tag[1].is_string()) {
                            sats = std::atoll(tag[1].get<std::string>().c_str()) / 1000;
                            break;
                        }
                    }
                }
            } catch (const std::exception&) {
                // Broken zap request: fall back to the invoice.
            }
        }

        if (sats == 0) {
            const std::string* bolt11 = firstTag(event, "bolt11");
            if (bolt11 != nullptr)
                sats = bolt11AmountSats(*bolt11);
        }

        count.zaps += static_cast<int>(sats);
    }

    return counts;
}

}  // namespace moviearchive
