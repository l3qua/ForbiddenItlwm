// Host checks for the per-device channel sequences (AWDLPeerSequences.hpp, #68). No firmware or radio.
#include <AWDLPeerSequences.hpp>
#include <cassert>
#include <cstdio>
using namespace ItlAWDL;

static bool names(const uint8_t *s, uint8_t ch) {   // as awdlCoexPeerVisits: in any slot
    for (unsigned n = 0; n < 16; ++n)
        if (s[n] == ch)
            return true;
    return false;
}

int main() {
    unsigned cases = 0;
    const uint64_t S = 1000000ULL, nearby = 120 * S, life = 600 * S;
    // #68's two devices, as Demodom-wkk posted them: the iPhone names 44 and 149, the iPad 149 only.
    const uint8_t iphone[16] = {0x2c, 0x2c, 0x95, 0, 0, 0, 0, 0x2c, 6, 0x2c, 0x95, 0x2c, 0, 0, 0, 0x2c};
    const uint8_t ipad[16] = {0x95, 0, 0x95, 0, 0, 0, 0, 0, 6, 0x95, 0x95, 0, 0, 0, 0, 0};
    const uint8_t only44[16] = {44, 44, 44, 0, 0, 0, 0, 0, 6, 44, 44, 0, 0, 0, 0, 0};
    const uint8_t a[6] = {2, 0, 0, 0, 0, 1}, b[6] = {2, 0, 0, 0, 0, 2}, c[6] = {2, 0, 0, 0, 0, 3};
    const auto on = [](uint8_t ch) { return [ch](const uint8_t *s) { return names(s, ch); }; };
    const auto heard = [](const uint8_t *) { return true; };

    {   // Nothing heard: no answer to anything, with or without a peer.
        PeerSequences t;
        assert(!t.any(nullptr, S, nearby, life, heard) && !t.any(a, S, nearby, life, heard)), ++cases;
    }
    {   // Two devices in turn, 200 ms apart, for a minute: the answers never change. The one shared slot flipped on
        // every frame.
        PeerSequences t;
        unsigned flips = 0, sharedFlips = 0;
        uint8_t shared[16] = {};
        bool last44 = false, lastShared = false;
        for (unsigned n = 0; n < 300; ++n) {
            const uint64_t now = S + n * 200000ULL;
            const uint8_t *seq = n % 2 ? ipad : iphone;
            t.note(n % 2 ? b : a, seq, now);
            memcpy(shared, seq, 16);
            const bool n44 = t.any(nullptr, now, nearby, life, on(44)), s44 = names(shared, 44);
            flips += n && n44 != last44;
            sharedFlips += n && s44 != lastShared;
            last44 = n44, lastShared = s44;
            assert(t.any(nullptr, now, nearby, life, on(149)));
        }
        assert(last44 && !flips && sharedFlips == 299), ++cases;
        // Talking to the iPad, only the iPad's sequence counts, whoever was heard last; the same for the iPhone.
        const uint64_t now = 62 * S;
        t.note(a, iphone, now);
        assert(!t.any(b, now, nearby, life, on(44)) && t.any(b, now, nearby, life, on(149))), ++cases;
        t.note(b, ipad, now);
        assert(t.any(a, now, nearby, life, on(44)) && t.any(a, now, nearby, life, on(149))), ++cases;
        // A peer whose sequence was never heard: the devices nearby answer.
        assert(t.any(c, now, nearby, life, on(44))), ++cases;
    }
    {   // A device that left stops counting after nearbyUS while others are heard, and is remembered for lifeUS alone.
        PeerSequences t;
        t.note(a, only44, S);
        t.note(b, ipad, 100 * S);
        assert(t.any(nullptr, 120 * S, nearby, life, on(44))), ++cases;
        assert(!t.any(nullptr, 122 * S, nearby, life, on(44))), ++cases;
        assert(t.any(nullptr, 122 * S, nearby, life, on(149))), ++cases;
        // Nobody within nearbyUS: the last one heard, alone.
        assert(t.any(nullptr, 300 * S, nearby, life, on(149)) && !t.any(nullptr, 300 * S, nearby, life, on(44))), ++cases;
        assert(!t.any(nullptr, 701 * S, nearby, life, heard)), ++cases;
        // The same with the last one heard first in the table.
        PeerSequences u;
        u.note(b, ipad, 100 * S);
        u.note(a, only44, S);
        assert(u.any(nullptr, 300 * S, nearby, life, on(149)) && !u.any(nullptr, 300 * S, nearby, life, on(44))), ++cases;
        // The peer macOS talks to, silent for less than lifeUS, still decides; after that the others do.
        assert(t.any(a, 500 * S, nearby, life, on(44)) && !t.any(a, 500 * S, nearby, life, on(149))), ++cases;
        assert(!t.any(a, 602 * S, nearby, life, on(44)) && t.any(a, 602 * S, nearby, life, on(149))), ++cases;
        // A frame stamped just after `now` was taken counts as heard now.
        assert(t.any(nullptr, 99 * S, nearby, life, on(149))), ++cases;
    }
    {   // One entry per device; a new sequence replaces its old one.
        PeerSequences t;
        t.note(a, iphone, S);
        t.note(a, ipad, 2 * S);
        unsigned used = 0;
        for (const auto &e : t.entries)
            used += e.used;
        assert(used == 1 && t.find(a)->heardUS == 2 * S && !t.any(nullptr, 2 * S, nearby, life, on(44))), ++cases;
        // Full: the one heard longest ago makes room, not another.
        PeerSequences f;
        for (unsigned n = 0; n < PeerSequences::kEntries; ++n) {
            const uint8_t m[6] = {2, 0, 0, 0, 1, uint8_t(n)};
            f.note(m, ipad, (n == 5 ? 1 : 10 + n) * S);
        }
        f.note(a, only44, 50 * S);
        const uint8_t gone[6] = {2, 0, 0, 0, 1, 5}, kept[6] = {2, 0, 0, 0, 1, 0};
        assert(f.find(a) && !f.find(gone) && f.find(kept)), ++cases;
        f.note(kept, iphone, 51 * S);          // a known device never takes another's entry
        assert(f.find(a) && !memcmp(f.find(kept)->seq, iphone, 16)), ++cases;
    }
    {   // Whom macOS is talking to.
        DataPeer p[3] = {{{2, 0, 0, 0, 0, 1}, 5 * S, 1 * S}, {{2, 0, 0, 0, 0, 2}, 0, 9 * S}, {{2, 0, 0, 0, 0, 3}, 7 * S, 0}};
        assert(!memcmp(talkingPeer(p, 3, nullptr), b, 6)), ++cases;      // the newest data, sent or received
        assert(!memcmp(talkingPeer(p, 1, nullptr), a, 6)), ++cases;
        const DataPeer q[2] = {{{2, 0, 0, 0, 0, 1}, 0, 5 * S}, {{2, 0, 0, 0, 0, 2}, 6 * S, 1 * S}};
        assert(!memcmp(talkingPeer(q, 2, nullptr), b, 6)), ++cases;      // received counts as much as sent
        assert(!memcmp(talkingPeer(p, 3, c), c, 6)), ++cases;            // the first peer with a station, while in use
        const uint8_t idle[6] = {2, 0, 0, 0, 0, 9};
        assert(!memcmp(talkingPeer(p, 3, idle), b, 6)), ++cases;         // not while only others have data
        assert(!memcmp(talkingPeer(p, 0, idle), idle, 6)), ++cases;      // nobody has: as before
        assert(!talkingPeer(p, 0, nullptr)), ++cases;
    }
    {   // Sync frames wait while every device nearby is on another channel. The iPhone of 2026-12-12: Idle, its Wi-Fi
        // on 157, with the listener on 149 in every entry but 6 (the AW extension takes the 0 entries).
        const uint8_t idle[16] = {149, 149, 149, 0, 0, 0, 0, 0, 6, 149, 149, 0, 0, 0, 0, 0};
        const uint8_t quiet[16] = {157, 157, 149, 0, 0, 0, 0, 157, 6, 157, 149, 157, 0, 0, 0, 157};   // Infra Priority
        const uint8_t bulk[16] = {149, 149, 149, 149, 149, 149, 157, 157, 6, 149, 149, 149, 149, 149, 157, 157};
        const uint64_t E = 65536;
        const Clock cluster{100 * E, 99, E};   // entry 100 starts at 100 E
        // The peer's schedule as its sync frame sets it, heard in the middle of entry `eaw`.
        const auto hear = [&](PeerSchedule &p, const uint8_t *seq, uint32_t eaw) {
            PeerSyncInfo i{};
            i.awPeriodTU = 16, i.awCounter = uint16_t(eaw * 4 + 2), i.downCounterTU = 32;
            memcpy(i.channels, seq, 16);
            p.note(i, uint64_t(eaw) * E + E / 2, 149);
        };
        PeerSchedule p{};
        p.assumeZero = true;
        PeerSequences none;
        // A minute of idle sending, every 45 ms where the listener is: what the iPhone's average (1/8 of each new
        // frame) is over that minute, if a frame it hears from 157 reads 29 dB weaker. Without the wait it is where the
        // iPhone's log had it (-63 to -70), under the -65 edge; with it every frame is heard on 149.
        struct Run { unsigned there, away; double mean; uint64_t gapUS; };
        const auto minute = [&](const uint8_t *seq, bool wait) {
            Run r{0, 0, 0, 0};
            double average = -46;
            uint64_t lastUS = 1600 * E;
            for (uint64_t t = 1600 * E; t < 2512 * E; t += 1000) {
                const uint32_t eaw = uint32_t(t / E);
                if (t % E < 1000)
                    hear(p, seq, eaw - 1);
                if (eaw % 16 == 8 || t - lastUS < 45000 || (wait && syncFindsNobody(p, a, none, cluster, t, t - lastUS)))
                    continue;
                const bool there = seq[eaw % 16] == 149;
                ++(there ? r.there : r.away);
                average += ((there ? -46 : -75) - average) / 8;
                r.mean += average;
                if (t - lastUS > r.gapUS)
                    r.gapUS = t - lastUS;
                lastUS = t;
            }
            r.mean /= r.there + r.away;
            return r;
        };
        const Run before = minute(idle, false), after = minute(idle, true);
        assert(before.away > 2 * before.there && before.mean < -65 && before.mean > -70), ++cases;
        assert(!after.away && after.there >= before.there && after.mean > -47), ++cases;
        assert(after.gapUS < 600000), ++cases;
        // Two entries a sequence: still two or more sync frames a second, none of them while it is away.
        const Run rare = minute(quiet, true);
        assert(!rare.away && rare.there >= 2 * 57 && rare.gapUS < 600000), ++cases;
        // In a transfer: only the four entries on its Wi-Fi channel are left out.
        const Run busy = minute(bulk, true);
        assert(!busy.away && busy.there > 57 * 11), ++cases;

        hear(p, idle, 3200);   // entry 0 of a sequence
        const auto at = [&](unsigned entry) { return (3200 + uint64_t(entry)) * E + E / 2; };
        const uint64_t since = 45000;
        assert(!syncFindsNobody(p, a, none, cluster, at(1), since) && syncFindsNobody(p, a, none, cluster, at(4), since)), ++cases;
        // The last 3 ms before it leaves count as away: the frame would reach the air too late.
        assert(syncFindsNobody(p, a, none, cluster, 3203 * E - 2000, since)), ++cases;
        assert(!syncFindsNobody(p, a, none, cluster, 3203 * E - 4000, since)), ++cases;
        // Never longer than about a sequence.
        assert(syncFindsNobody(p, a, none, cluster, at(4), kSyncAwayMaxUS - 1) &&
               !syncFindsNobody(p, a, none, cluster, at(4), kSyncAwayMaxUS)), ++cases;
        // Another device that is there gets its frame. Its own entry in the table doesn't count as another device.
        PeerSequences near;
        near.note(a, bulk, at(4));
        assert(syncFindsNobody(p, a, near, cluster, at(4), since)), ++cases;
        near.note(b, bulk, at(4));
        assert(!syncFindsNobody(p, a, near, cluster, at(4), since)), ++cases;
        assert(!syncFindsNobody(p, a, near, cluster, at(5), since)), ++cases;   // its last entry before it leaves too
        assert(syncFindsNobody(p, a, near, cluster, at(6), since)), ++cases;    // neither is
        assert(!syncFindsNobody(p, nullptr, near, cluster, at(4), since)), ++cases;
        near.entries[1].heardUS = at(4) - kSyncNearbyUS;                         // and that one left
        assert(syncFindsNobody(p, a, near, cluster, at(4), since)), ++cases;
        near.entries[1].heardUS += 1;
        assert(!syncFindsNobody(p, a, near, cluster, at(4), since)), ++cases;
        // Nothing is held on a guess: no cluster clock, a peer not heard for 2 s, a schedule its frames contradict,
        // or a peer whose sequence never names this channel.
        assert(!syncFindsNobody(p, a, none, Clock{0, 0, 0}, at(4), since)), ++cases;
        assert(!syncFindsNobody(p, a, none, cluster, at(4 + 32), since)), ++cases;
        p.refuted = true;
        assert(!syncFindsNobody(p, a, none, cluster, at(4), since)), ++cases;
        p.refuted = false;
        PeerSchedule other{};
        other.assumeZero = true;
        hear(other, only44, 3200);
        assert(!syncFindsNobody(other, a, none, cluster, at(4), since)), ++cases;
        assert(!syncFindsNobody(PeerSchedule{}, a, none, cluster, at(4), since)), ++cases;
        printf("sync frames to an idle iPhone in a minute: %u there, %u away (average %.0f dBm), now %u and %u (%.0f)\n",
               before.there, before.away, before.mean, after.there, after.away, after.mean);
    }
    printf("AWDL peer sequences: %u cases passed\n", cases);
    return 0;
}
