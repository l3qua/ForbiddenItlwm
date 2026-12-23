// The 16-slot channel sequence (TLV 18) of each nearby AWDL device, kept per device, and which of them the listener's
// channel choice follows (#68).
//
// There was one slot for all of them. Until a peer had a station, every device's sync frame overwrote it, so with an
// iPad on 149 and an iPhone that also names 44 nearby, the choice alternated with whichever was heard last: the
// listener moved every few seconds, a choice of 44 never held for the minute a move needs, and a passer-by's sequence
// could skip that wait. Now the peer macOS is talking to decides. While macOS talks to nobody, the devices nearby
// decide together, so the answer doesn't depend on the order their frames arrive in.
#pragma once
#include <stdint.h>
#include <string.h>
#include <AWDLElection.hpp>
#include <AWDLPeerCache.hpp>
#include <AWDLPeerSchedule.hpp>

namespace ItlAWDL {

struct PeerSequences {
    static constexpr unsigned kEntries = 12;
    struct Entry {
        uint8_t addr[6];
        bool used;
        uint8_t seq[16];
        uint64_t heardUS;
    };
    Entry entries[kEntries] = {};

    static uint64_t age(const Entry &e, uint64_t nowUS) { return nowUS > e.heardUS ? nowUS - e.heardUS : 0; }

    const Entry *find(const uint8_t *addr) const {
        for (const Entry &e : entries)
            if (addr && e.used && !memcmp(e.addr, addr, 6))
                return &e;
        return nullptr;
    }

    // A device's sequence, from its sync frame. A new device takes a free entry, else the one heard longest ago.
    void note(const uint8_t *addr, const uint8_t seq[16], uint64_t nowUS) {
        Entry *slot = const_cast<Entry *>(find(addr));
        for (Entry &e : entries) {
            if (slot && slot->used && !memcmp(slot->addr, addr, 6))
                break;
            if (!slot || (slot->used && (!e.used || e.heardUS < slot->heardUS)))
                slot = &e;
        }
        memcpy(slot->addr, addr, 6);
        slot->used = true;
        memcpy(slot->seq, seq, sizeof(slot->seq));
        slot->heardUS = nowUS;
    }

    // Whether `test(seq)` holds for the device followed: `talk` (the peer macOS is talking to, or null) when its
    // sequence was heard within lifeUS. Otherwise whether it holds for any device heard within nearbyUS, or, with none
    // that recent, for the one heard last, within lifeUS.
    template <typename Test>
    bool any(const uint8_t *talk, uint64_t nowUS, uint64_t nearbyUS, uint64_t lifeUS, Test test) const {
        const Entry *t = find(talk);
        if (t && age(*t, nowUS) < lifeUS)
            return test(t->seq);
        const Entry *last = nullptr;
        for (const Entry &e : entries) {
            if (!e.used || age(e, nowUS) >= lifeUS)
                continue;
            if (!last || e.heardUS > last->heardUS)
                last = &e;
            if (age(e, nowUS) < nearbyUS && test(e.seq))
                return true;
        }
        return last && test(last->seq);   // already false when it was heard within nearbyUS
    }

    // Whether a device other than `but`, heard within withinUS, has `channel` in `entry` of its sequence.
    bool otherOn(const uint8_t *but, uint64_t nowUS, uint64_t withinUS, unsigned entry, uint8_t channel) const {
        for (const Entry &e : entries)
            if (e.used && age(e, nowUS) < withinUS && e.seq[entry % 16] == channel && (!but || memcmp(e.addr, but, 6)))
                return true;
        return false;
    }
};

// Whether a sync frame sent at `nowUS` would find every known device nearby tuned to another channel, so it should
// wait for one of them. Apple's peer code judges a peer by the average signal of its action frames and drops it after
// 12 s below its edge (-65 dBm). An iPhone whose Wi-Fi is on 153 or 157 stays in the same 80 MHz block as 149, where a
// frame on 149 probably still reaches it, only much weaker. On 2026-12-12 an iPhone read the Mac at -46 dBm during a
// transfer and at -63 to -70 while idle, when two thirds of the listener's time was in entries the iPhone spent on
// its Wi-Fi channel, and it dropped the Mac in the middle of a send. `peer` is the followed peer's schedule; the other
// devices share the cluster's clock. Never holds when the peer's timing isn't known, when it is never on our channel,
// or for longer than about one sequence (1.049 s).
constexpr uint64_t kSyncAwayMaxUS = 1000000;
constexpr uint64_t kSyncNearbyUS = 10000000;
inline bool syncFindsNobody(const PeerSchedule &peer, const uint8_t *peerAddr, const PeerSequences &nearby,
                            const Clock &cluster, uint64_t nowUS, uint64_t sinceSyncUS) {
    if (sinceSyncUS >= kSyncAwayMaxUS || !cluster.eawUS || !peer.presentEntries() || !peer.shouldPause(nowUS))
        return false;
    return !nearby.otherOn(peerAddr, nowUS, kSyncNearbyUS, clockEawAt(cluster, nowUS, nullptr), peer.ourChannel);
}

// The peer macOS is talking to: from `peers`, the ones unicast data went to or came from lately. The first peer with a
// station (`first`, or null) while it is among them, else the one with the newest data; `first` again when there is no
// recent data at all. Null when there is neither.
inline const uint8_t *talkingPeer(const DataPeer *peers, unsigned count, const uint8_t *first) {
    const DataPeer *newest = nullptr;
    const auto last = [](const DataPeer &p) { return p.rxUS > p.txUS ? p.rxUS : p.txUS; };
    for (unsigned i = 0; i < count; ++i) {
        if (first && !memcmp(peers[i].addr, first, 6))
            return first;
        if (!newest || last(peers[i]) > last(*newest))
            newest = &peers[i];
    }
    return newest ? newest->addr : first;
}

}  // namespace ItlAWDL
