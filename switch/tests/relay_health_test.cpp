// Host test for core/relay_health: the three failures, the 30 s / 5 min / 30 min
// waits, the answer that clears the record, and two relays that do not touch.
#include <cassert>
#include <cstdio>
#include <string>

#include "core/relay_health.hpp"

using namespace moviearchive;

int main()
{
    const std::string a = "wss://a.example";
    const std::string b = "wss://b.example";
    relayhealth::Health table;
    const int64_t t0 = 1'000'000;

    assert(table.healthy(a, t0));
    assert(table.status(a, t0).empty());
    assert(table.skippedCount(t0) == 0);
    std::printf("relay health: a relay that was never tried is healthy\n");

    // One failure costs 30 s.
    table.failed(a, t0);
    assert(!table.healthy(a, t0));
    assert(table.status(a, t0) == "skipped for 30 s");
    assert(table.failures(a) == 1);
    assert(table.skippedCount(t0) == 1);
    assert(!table.healthy(a, t0 + 29'000));
    assert(table.healthy(a, t0 + 30'000));
    assert(table.status(a, t0 + 30'000).empty());
    assert(table.skippedCount(t0 + 30'000) == 0);
    std::printf("relay health: one failure costs 30 s\n");

    // A second failure costs 5 min.
    const int64_t t1 = t0 + 30'000;
    table.failed(a, t1);
    assert(table.failures(a) == 2);
    assert(!table.healthy(a, t1 + 4 * 60'000));
    assert(table.status(a, t1) == "skipped for 5 min");
    assert(table.healthy(a, t1 + 5 * 60'000));
    std::printf("relay health: a second failure costs 5 min\n");

    // From the third failure on, the relay is out for 30 min.
    const int64_t t2 = t1 + 5 * 60'000;
    table.failed(a, t2);
    assert(table.failures(a) == 3);
    assert(!table.healthy(a, t2 + 29 * 60'000));
    assert(table.status(a, t2) == "skipped for 30 min");
    assert(table.healthy(a, t2 + 30 * 60'000));
    std::printf("relay health: three failures cost 30 min\n");

    // A fourth failure is still 30 min, and the count keeps going.
    const int64_t t3 = t2 + 30 * 60'000;
    table.failed(a, t3);
    assert(table.failures(a) == 4);
    assert(!table.healthy(a, t3 + 29 * 60'000));
    assert(table.healthy(a, t3 + 30 * 60'000));
    std::printf("relay health: the wait stops at 30 min\n");

    // One answer clears the record, however many failures there were.
    table.failed(b, t3);
    table.failed(b, t3);
    table.ok(b);
    assert(table.healthy(b, t3));
    assert(table.failures(b) == 0);
    assert(table.status(b, t3).empty());
    assert(table.healthy(a, t3 + 30 * 60'000));
    std::printf("relay health: one answer clears the record\n");

    // The two relays do not touch each other.
    const int64_t t4 = t3 + 30 * 60'000;
    table.failed(b, t4);
    assert(!table.healthy(b, t4));
    assert(table.healthy(a, t4));
    assert(table.skippedCount(t4) == 1);
    table.ok(b);
    assert(table.skippedCount(t4) == 0);
    std::printf("relay health: one relay does not touch another\n");

    // The status counts up while the wait runs: a minute later it is shorter.
    const int64_t t5 = t4 + 60'000;
    table.failed(b, t5);
    assert(table.status(b, t5) == "skipped for 30 s");
    assert(table.status(b, t5 + 10'000) == "skipped for 20 s");
    std::printf("relay health: the status counts down\n");

    std::printf("relay_health_test: all checks passed\n");
    return 0;
}
