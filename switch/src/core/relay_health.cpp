#include "core/relay_health.hpp"

#include <chrono>

namespace moviearchive::relayhealth {
namespace {

// "30 s", "5 min", "1 h": short enough for a row, clear enough to act on.
std::string durationText(int64_t ms)
{
    if (ms <= 0)
        return "0 s";
    if (ms < 60 * 1000)
        return std::to_string((ms + 999) / 1000) + " s";
    if (ms < 60 * 60 * 1000)
        return std::to_string((ms + 59999) / 60000) + " min";
    return std::to_string((ms + 3599999) / 3600000) + " h";
}

}  // namespace

int64_t nowMs()
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

int64_t Health::waitMs(int failures)
{
    if (failures <= 1)
        return 30 * 1000;
    if (failures == 2)
        return 5 * 60 * 1000;
    return 30 * 60 * 1000;
}

bool Health::healthy(const std::string& url, int64_t nowMs)
{
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = entries_.find(url);
    if (it == entries_.end())
        return true;
    return nowMs - it->second.lastTryMs >= waitMs(it->second.failures);
}

void Health::failed(const std::string& url, int64_t nowMs)
{
    std::lock_guard<std::mutex> lock(mutex_);
    Entry& entry = entries_[url];
    entry.failures++;
    entry.lastTryMs = nowMs;
}

void Health::ok(const std::string& url)
{
    std::lock_guard<std::mutex> lock(mutex_);
    entries_.erase(url);
}

int Health::failures(const std::string& url)
{
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = entries_.find(url);
    return it == entries_.end() ? 0 : it->second.failures;
}

std::string Health::status(const std::string& url, int64_t nowMs)
{
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = entries_.find(url);
    if (it == entries_.end())
        return {};
    const int64_t wait = waitMs(it->second.failures);
    const int64_t waited = nowMs - it->second.lastTryMs;
    if (waited >= wait)
        return {};
    return "skipped for " + durationText(wait - waited);
}

int Health::skippedCount(int64_t nowMs)
{
    std::lock_guard<std::mutex> lock(mutex_);
    int skipped = 0;
    for (const auto& [url, entry] : entries_) {
        if (nowMs - entry.lastTryMs < waitMs(entry.failures))
            skipped++;
    }
    return skipped;
}

Health& shared()
{
    static Health table;
    return table;
}

}  // namespace moviearchive::relayhealth
