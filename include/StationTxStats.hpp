// What the Mac's own sends to the router did (ITLStationTx, #191): whether each traffic class got a Block Ack session
// and a queue of its own, how many packets went out per group, how many had to be sent again, and at which rate.
// Without a session every packet goes out alone on the management queue, which caps uploads at a small part of the link
// rate while downloads stay fast, so this tells that case apart from a low rate or a weak link.
// The firmware asks the router for the session itself and doesn't pass on the answer: "opened" means that the firmware
// gave the driver the queue. A router that said no can only show in how the queue's packets leave: alone, not in groups.
// Counts only, always on, from the block-ack reports and transmit responses the firmware sends anyway. Every frame is
// in one or the other, never in both; with -itlwmamsdutx one frame carries several packets.
// "acked" is not a measure of loss: on an AX211 it stayed 3% below what was sent during an upload whose TCP connections
// sent only 0.2% again. The reports leave out some frames that did arrive.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#ifdef KERNEL
#include <libkern/libkern.h>   // snprintf
#else
#include <stdio.h>
#endif

namespace ItlStationTx {

constexpr unsigned kTids = 8;

struct TidStats {
    bool up;                  // the queue is open and in use
    uint16_t queue, size;     // the firmware's queue number, and its slots
    uint32_t asks, opened, failed, ended;
    int lastError;            // of the last time the firmware or the driver refused
    uint32_t groups, sent, acked, retries, largest;   // block-ack reports: frames per group on the air, and acknowledged
    uint32_t noAck;           // groups that got no block ack at all
    uint32_t alone;           // frames of this queue that went out alone
};

struct Stats {
    TidStats tid[kTids];
    uint32_t singleOK, singleFailed, singleRetries;   // data frames sent alone, on any queue (alone included)
    uint32_t queueFull;       // times a station queue reached its limit
    uint32_t lastRate;        // of the last group, or the last single packet while no group was sent
    bool lastRateFromGroup;

    void asked(unsigned t) { if (t < kTids) ++tid[t].asks; }
    void opened(unsigned t, int queue, unsigned size) {
        if (t >= kTids) return;
        ++tid[t].opened;
        tid[t].up = true;
        tid[t].queue = uint16_t(queue);
        tid[t].size = uint16_t(size);
    }
    void refused(unsigned t, int error) {
        if (t >= kTids) return;
        ++tid[t].failed;
        tid[t].up = false;
        tid[t].lastError = error;
    }
    void stopped(unsigned t) {
        if (t >= kTids || !tid[t].up) return;
        tid[t].up = false;
        ++tid[t].ended;
    }
    // The firmware's queues are gone (disconnect, firmware restart): every session with them.
    void reset() { for (unsigned t = 0; t < kTids; ++t) stopped(t); }
    // The TID whose session uses this queue, or kTids.
    unsigned tidOfQueue(unsigned queue) const {
        for (unsigned t = 0; t < kTids; ++t)
            if (tid[t].up && tid[t].queue == queue) return t;
        return kTids;
    }
    void group(unsigned t, uint32_t sent, uint32_t acked, uint32_t retries, uint32_t rate) {
        if (t >= kTids) return;
        TidStats &s = tid[t];
        ++s.groups;
        s.sent += sent;
        s.acked += acked;
        s.retries += retries;
        if (sent > s.largest) s.largest = sent;
        if (sent && !acked) ++s.noAck;
        lastRate = rate;
        lastRateFromGroup = true;
    }
    void single(unsigned t, bool ok, uint32_t retries, uint32_t rate) {
        if (t < kTids) ++tid[t].alone;
        ++(ok ? singleOK : singleFailed);
        singleRetries += retries;
        if (!lastRateFromGroup) lastRate = rate;
    }
};

// The firmware's rate word, version 2 (the TX_CMD response is version 7 in every iwx firmware the driver carries).
inline void describeRate(uint32_t rate, char *out, size_t size) {
    static const char *const kinds[] = {"CCK", "OFDM", "HT", "VHT", "HE", "EHT", "?", "?"};
    static const unsigned widths[] = {20, 40, 80, 160, 320, 0, 0, 0};
    const unsigned kind = (rate >> 8) & 7, width = widths[(rate >> 11) & 7], streams = ((rate >> 4) & 1) + 1;
    if (!rate)
        snprintf(out, size, "none");
    else if (kind < 2)
        snprintf(out, size, "%s index %u", kinds[kind], unsigned(rate & 0xf));
    else
        snprintf(out, size, "%s MCS%u %uSS %uMHz", kinds[kind], unsigned(rate & (kind == 2 ? 0x7 : 0xf)), streams, width);
}

// One line. TIDs that never asked for a session are left out; "no session asked for" when none did.
inline size_t format(const Stats &s, char *out, size_t size) {
    if (!size) return 0;
    size_t used = 0;
    auto took = [&](int n) { used = n < 0 ? used : (used + size_t(n) < size ? used + size_t(n) : size - 1); };
    out[0] = 0;
    bool any = false;
    for (unsigned t = 0; t < kTids; ++t) {
        const TidStats &v = s.tid[t];
        if (!v.asks && !v.opened && !v.failed)
            continue;
        any = true;
        took(snprintf(out + used, size - used,
                      "tid%u %s queue=%u/%u asked=%u opened=%u failed=%u(%d) ended=%u groups=%u sent=%u acked=%u retries=%u "
                      "largest=%u noAck=%u alone=%u; ",
                      t, v.up ? "up" : "down", unsigned(v.queue), unsigned(v.size), v.asks, v.opened, v.failed, v.lastError,
                      v.ended, v.groups, v.sent, v.acked, v.retries, v.largest, v.noAck, v.alone));
    }
    if (!any)
        took(snprintf(out + used, size - used, "no session asked for; "));
    char rate[40];
    describeRate(s.lastRate, rate, sizeof(rate));
    took(snprintf(out + used, size - used, "single ok=%u failed=%u retries=%u; queueFull=%u; rate=%s (0x%x)", s.singleOK,
                  s.singleFailed, s.singleRetries, s.queueFull, rate, s.lastRate));
    return used;
}

} // namespace ItlStationTx
