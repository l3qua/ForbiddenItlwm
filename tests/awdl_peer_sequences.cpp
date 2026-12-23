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
    printf("AWDL peer sequences: %u cases passed\n", cases);
    return 0;
}
