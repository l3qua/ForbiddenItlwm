#pragma once
#include <stddef.h>
#include <stdint.h>

namespace ItlAWDL {
// A per-second record of the AWDL data path, to see what stops first when a transfer stalls
// (2026-12-12: Mac to iPhone sends stop under home Wi-Fi load on every macOS version; the
// cumulative counters can't show the order). Each second keeps the change in the listed
// counters plus a few states. When a busy second is followed by a quiet one, the last
// kCaptureLen seconds are copied, kCaptureAfter seconds later, so the seconds around the stall
// survive the next transfer. The end of a normal transfer looks the same; match captures against
// sharingd's TransferResult times. Diagnostic only; it changes nothing.
struct StallTimeline {
    // Cumulative counters, sampled once a second.
    enum Counter : unsigned {
        kTx,           // data frames handed to the firmware for the peer
        kTxOk,         // unicast completions OK
        kTxFail,       // unicast completions failed
        kRx,           // unicast data frames received
        kRxRetry,      // of those, with the retry bit
        kBaTx,         // frames sent under the TX block-ack agreement
        kAway,         // gate ticks with the peer away from our channel
        kAskAway,      // block-ack asks skipped while the peer was away
        kSessions,     // follower sessions started
        kDelba,        // DELBAs, both directions
        kBaNotif,      // block-ack reports for the peer's aggregation queue
        kBaNotif80,    // of those, sent at VHT 80 MHz on two streams
        kAir,          // frames the reports say went on air, retries included
        kAcked,        // frames the reports say were acknowledged
        kFullDefer,    // sends deferred because the aggregation queue was full
        kSync,         // sync frames submitted on the listener's channel
        kSyncPresent,  // of those, while the peer's schedule had it on that channel
        kKeepalive,    // of those, keepalives sent outside a session (-itlschedkeepalive)
        kAf149,        // our frames on the listener's channel completed OK (sync and other action frames)
        kAf6,          // our channel-6 frames completed OK
        kRx80,         // unicast data heard at 80 MHz
        kTlcUpdates,   // firmware rate-control updates for the peer's station
        kCounters
    };
    // States, as they are at the sample.
    enum State : unsigned {
        kBaTxState,    // TX block-ack state
        kQueued,       // frames on the listener's TX queue
        kPlanSlots,    // entries of macOS's plan on the listener's channel
        kPlanVersion,  // macOS's plan version (low 16 bits)
        kPeer,         // 1 while the peer's station is added
        kAggQueued,    // frames on the peer's aggregation queue
        kSentWidth,    // width in MHz the second's last block-ack report was sent at, 0 without one
        kSentRate,     // that rate: streams * 100 + MCS (VHT/HT), 0 legacy
        kStates
    };
    struct Entry {
        uint32_t second;              // uptime, s
        uint32_t delta[kCounters];
        uint32_t state[kStates];
    };
    static constexpr unsigned kLen = 64;           // live seconds kept
    static constexpr unsigned kCaptureLen = 40;    // seconds kept per capture
    static constexpr unsigned kCaptureAfter = 4;   // seconds after the first quiet one
    static constexpr unsigned kCaptures = 3;
    static constexpr uint32_t kBusy = 100;         // tx + rx in a second
    static constexpr uint32_t kQuiet = 5;
    static constexpr unsigned kBusyWindow = 5;     // a quiet second within this many after a busy one
    struct Capture {
        uint32_t stalledAt;           // the first quiet second
        unsigned count;
        Entry entries[kCaptureLen];   // oldest first
    };

    Entry ring[kLen] = {};
    unsigned head = 0;                // next slot to write
    unsigned filled = 0;
    uint32_t last[kCounters] = {};
    bool primed = false;
    uint32_t lastBusySecond = 0;
    bool busySeen = false;
    uint32_t pendingAt = 0;           // capture due at this second, 0 none
    uint32_t pendingStall = 0;
    Capture captures[kCaptures] = {};
    unsigned nextCapture = 0;
    uint32_t stalls = 0;              // captures taken

    // The i-th newest entry (0 = newest); i < filled.
    const Entry &newest(unsigned i) const { return ring[(head + kLen - 1 - i) % kLen]; }

    // One sample. Returns true when a capture was taken.
    bool tick(uint32_t second, const uint32_t (&counters)[kCounters], const uint32_t (&states)[kStates]) {
        if (!primed) {
            for (unsigned i = 0; i < kCounters; ++i)
                last[i] = counters[i];
            primed = true;
            return false;
        }
        Entry &e = ring[head];
        e.second = second;
        for (unsigned i = 0; i < kCounters; ++i) {
            e.delta[i] = counters[i] - last[i];   // wraps correctly for uint32 counters
            last[i] = counters[i];
        }
        for (unsigned i = 0; i < kStates; ++i)
            e.state[i] = states[i];
        head = (head + 1) % kLen;
        if (filled < kLen)
            ++filled;
        const uint32_t traffic = e.delta[kTx] + e.delta[kRx];
        if (traffic >= kBusy) {
            busySeen = true;
            lastBusySecond = second;
        } else if (traffic < kQuiet && busySeen && !pendingAt && second - lastBusySecond <= kBusyWindow) {
            pendingAt = second + kCaptureAfter;
            pendingStall = second;
            busySeen = false;   // one capture per busy stretch
        }
        if (pendingAt && second >= pendingAt) {
            Capture &c = captures[nextCapture];
            nextCapture = (nextCapture + 1) % kCaptures;
            c.stalledAt = pendingStall;
            c.count = filled < kCaptureLen ? filled : kCaptureLen;
            for (unsigned i = 0; i < c.count; ++i)
                c.entries[i] = newest(c.count - 1 - i);
            pendingAt = 0;
            ++stalls;
            return true;
        }
        return false;
    }
};
} // namespace ItlAWDL
