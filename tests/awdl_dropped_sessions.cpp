// Host checks for sessions dropped under a peer (AWDLDroppedSessions.hpp): when a DELBA goes out, when it doesn't,
// retries, and the limits. Bookkeeping only; no firmware or radio.
#include <AWDLDroppedSessions.hpp>
#include <cassert>
#include <cstdio>
using namespace ItlAWDL;

int main() {
    unsigned cases = 0;
    const uint8_t a[6] = {2, 0, 0, 0, 0, 1}, b[6] = {2, 0, 0, 0, 0, 2}, group[6] = {0x33, 0x33, 0, 0, 0, 1};
    const auto none = [](const uint8_t *, uint8_t) { return false; };
    const auto heard = [](const uint8_t *) { return true; };
    const uint64_t t = 50000000;
    DroppedSessions::Entry *e = nullptr;
    uint8_t tid = 99;

    // Nothing noted, no sessions, or a group address: nothing to send.
    DroppedSessions d;
    d.note(a, 0, t);
    d.note(group, 1, t);
    assert(!d.next(t, none, heard, &e, &tid) && !d.noted);
    ++cases;

    // Two sessions of one peer and one of another: each is told once, lowest TID first.
    d.note(a, 0x81, t);
    d.note(b, 0x02, t);
    assert(d.noted == 3);
    assert(d.next(t, none, heard, &e, &tid) && !memcmp(e->addr, a, 6) && tid == 0);
    d.sent(*e, tid, 7, t);
    assert(d.next(t, none, heard, &e, &tid) && !memcmp(e->addr, b, 6) && tid == 1);   // a's is in flight
    d.sent(*e, tid, 8, t);
    assert(!d.next(t + 1, none, heard, &e, &tid));
    d.result(9, true);                                                                  // someone else's frame
    assert(!d.told);
    d.result(8, true);
    d.result(7, true);
    assert(d.told == 2 && d.next(t + 2, none, heard, &e, &tid) && !memcmp(e->addr, a, 6) && tid == 7);
    d.sent(*e, tid, 10, t + 2);
    d.result(10, true);
    assert(d.told == 3 && !d.next(t + 1000000, none, heard, &e, &tid) && !d.gaveUp);
    ++cases;

    // The peer opened a new session before our DELBA (or its retry) went out: it must not be ended.
    d = DroppedSessions{};
    d.note(a, 1, t);
    assert(d.next(t, none, heard, &e, &tid));
    d.sent(*e, tid, 11, t);
    d.result(11, false);   // the acknowledgement was lost, the DELBA may have arrived
    const auto reopened = [&](const uint8_t *addr, uint8_t x) { return !memcmp(addr, a, 6) && x == 0; };
    assert(!d.next(t + DroppedSessions::kRetryUS, reopened, heard, &e, &tid) && d.renewed == 1);
    assert(!d.next(t + 5000000, none, heard, &e, &tid));
    ++cases;

    // Retries: not before the gap, at most kTries, also when no completion ever comes.
    d = DroppedSessions{};
    d.note(a, 1, t);
    uint64_t now = t;
    unsigned sends = 0;
    for (unsigned i = 0; i < 40; ++i, now += DroppedSessions::kRetryUS) {
        if (!d.next(now, none, heard, &e, &tid))
            continue;
        d.sent(*e, tid, uint16_t(20 + i), now);
        ++sends;
        assert(!d.next(now + DroppedSessions::kRetryUS - 1, none, heard, &e, &tid));
        if (i & 1)
            d.result(uint16_t(20 + i), false);
    }
    assert(sends == DroppedSessions::kTries && d.gaveUp == 1 && !d.told);
    ++cases;

    // A peer that isn't heard waits, without holding back another; after the lifetime it is dropped.
    d = DroppedSessions{};
    d.note(a, 1, t);
    d.note(b, 1, t);
    const auto onlyB = [&](const uint8_t *addr) { return !memcmp(addr, b, 6); };
    assert(d.next(t, none, onlyB, &e, &tid) && !memcmp(e->addr, b, 6));
    d.sent(*e, tid, 60, t);
    d.result(60, true);
    assert(d.next(t + 1000000, none, heard, &e, &tid) && !memcmp(e->addr, a, 6));
    assert(!d.next(t + DroppedSessions::kLifetimeUS + 1, none, heard, &e, &tid) && d.gaveUp == 1);
    ++cases;

    // More peers than entries: the oldest gives way; the same peer again keeps one entry.
    d = DroppedSessions{};
    for (unsigned i = 0; i <= DroppedSessions::capacity; ++i) {
        const uint8_t m[6] = {2, 0, 0, 0, 1, uint8_t(i)};
        d.note(m, 1, t + i);
        d.note(m, 1, t + i);
    }
    assert(d.noted == DroppedSessions::capacity + 1 && d.gaveUp == 1);
    d.clear();
    assert(!d.next(t + 100, none, heard, &e, &tid));
    ++cases;

    printf("awdl_dropped_sessions: %u cases passed\n", cases);
    return 0;
}
