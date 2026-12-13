#pragma once

#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>

namespace moviearchive::relayhealth {

// The relay health table: a relay that does not answer waits before the next try,
// so one dead relay cannot hold every refresh and every social batch.
//
// The numbers are the ones of the web app, so the behaviour does not surprise
// anyone who knows it: a failure costs 30 s, a second one 5 min, and from the third
// on the relay is out for 30 min. One answer clears the record.
//
// The table lives in memory for one run. A new start gives every relay one more
// try, and nothing is written to the card.
class Health {
public:
    static constexpr int kMaxFailures = 3;

    // True when the relay may be tried now.
    bool healthy(const std::string& url, int64_t nowMs);

    // Records a try that did not answer, and a try that did.
    void failed(const std::string& url, int64_t nowMs);
    void ok(const std::string& url);

    int failures(const std::string& url);

    // Empty when the relay may be tried now; else "skipped for 4 min".
    std::string status(const std::string& url, int64_t nowMs);

    // How many relays are in a wait now, for the Settings screen and the log.
    int skippedCount(int64_t nowMs);

private:
    struct Entry {
        int failures = 0;
        int64_t lastTryMs = 0;
    };

    static int64_t waitMs(int failures);

    std::mutex mutex_;
    std::unordered_map<std::string, Entry> entries_;
};

// The one table of the app: the worker writes it and the Settings screen reads it.
Health& shared();

// Milliseconds of a steady clock, for the calls above.
int64_t nowMs();

}  // namespace moviearchive::relayhealth
