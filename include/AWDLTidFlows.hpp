// The TID each AWDL data frame goes out on, and the send queues for the TIDs beside 0.
//
// macOS gives every packet a class (best effort, background, video, voice), and Apple's Broadcom driver turns it into
// the TID: 0, 1, 5 and 6 on awdl0, and 3, 2, 4 and 7 on llw0, so a peer can tell the two interfaces' packets apart
// (read from that driver on 26.7.3; an iPhone's camera video arrives here on 7). Each TID has its own queue there, with
// its access category's priority on the air. Intel firmware ties a queue to one station and one TID too, so here each
// class used with a peer gets a queue on the peer's station, its own sequence numbers and its own Block Ack agreement,
// by the same rules as TID 0's (AWDLBaTxRules.hpp). TID 0 keeps its queue in the peer's slot (AWDLPeerSlot.hpp).
// Until the peer has agreed to a TID, its frames go as before.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace ItlAWDL {

// macOS's packet classes, as kern_packet_get_traffic_class and mbuf_get_traffic_class number them.
enum : uint8_t { kPacketBestEffort = 0, kPacketBackground = 1, kPacketVideo = 2, kPacketVoice = 3 };

// lowLatency: the packet came from llw0. An unknown class counts as best effort.
inline uint8_t tidForClass(uint8_t packetClass, bool lowLatency)
{
    switch (packetClass) {
    case kPacketBackground: return lowLatency ? 2 : 1;
    case kPacketVideo: return lowLatency ? 4 : 5;
    case kPacketVoice: return lowLatency ? 7 : 6;
    default: return lowLatency ? 3 : 0;
    }
}
inline bool lowLatencyTid(uint8_t tid) { return tid == 2 || tid == 3 || tid == 4 || tid == 7; }

// How many queues beside TID 0's there can be, for all peers together. Each takes about 1.2 MB of the 32 MB pool that
// every send queue shares (BssAmsdu.hpp), so one is only added while enough stays free for the queues that matter
// more: the Wi-Fi station's other TIDs and new peers' TID 0. A class without a queue goes as before. The last few, and
// part of that memory, are only for peers macOS has a real-time session with (Sidecar, Universal Control, Continuity
// Camera), so a room full of other devices can't take them first.
constexpr unsigned kMaxTidFlows = 12, kTidFlowsForRealTime = 4;
constexpr uint32_t kFlowQueueBytes = 1280U * 1024U, kFlowPoolReserve = 6U * 1024U * 1024U,
    kFlowPoolReserveRealTime = 2U * 1024U * 1024U;
inline bool flowQueueFits(uint32_t poolFree, bool realTimePeer)
{
    return poolFree >= kFlowQueueBytes + (realTimePeer ? kFlowPoolReserveRealTime : kFlowPoolReserve);
}

struct TidFlow {
    bool used = false;
    uint8_t slot = 0, tid = 0;   // the peer's slot and the TID (1 to 7)
    uint32_t epoch = 0;          // the slot's epoch, so a flow never outlives its peer's station
    int state = 0;               // the send agreement, in the values of PeerSlot::txState (0: no queue yet)
    int queue = -1;
    bool allocating = false;     // its queue is being set up in the firmware
    bool live = false;           // its frames have started on the queue since the agreement
    uint16_t seq = 0, window = 0;
    uint8_t token = 0x40;
    uint32_t asks = 0, failStreak = 0;
    uint64_t lastUseUS = 0;      // last frame of this class for the peer, whichever way it went
    uint64_t lastAskUS = 0, restUntilUS = 0, agreedUS = 0, lastNotifUS = 0, failedUS = 0;
};

struct TidFlows {
    TidFlow flows[kMaxTidFlows];

    TidFlow *find(uint8_t slot, uint32_t epoch, uint8_t tid)
    {
        for (TidFlow &f : flows)
            if (f.used && f.slot == slot && f.epoch == epoch && f.tid == tid)
                return &f;
        return nullptr;
    }
    // The peer's flow for a TID, new when it has none. When all it may have are taken, one that never got a queue and
    // hasn't been used for ten seconds gives way (a queue only goes with its station). Null when there is none to give.
    TidFlow *get(uint8_t slot, uint32_t epoch, uint8_t tid, bool realTimePeer, uint64_t now)
    {
        if (!tid || tid > 7)
            return nullptr;
        if (TidFlow *f = find(slot, epoch, tid))
            return f;
        TidFlow *free = nullptr, *stale = nullptr;
        unsigned taken = 0;
        for (TidFlow &f : flows) {
            if (!f.used) {
                free = free ? free : &f;
                continue;
            }
            ++taken;
            if (f.queue < 0 && !f.allocating && now > f.lastUseUS && now - f.lastUseUS > 10000000ULL)
                stale = &f;
        }
        TidFlow *const pick = free && (realTimePeer || taken < kMaxTidFlows - kTidFlowsForRealTime) ? free : stale;
        if (!pick)
            return nullptr;
        *pick = TidFlow{};
        pick->used = true;
        pick->slot = slot;
        pick->epoch = epoch;
        pick->tid = tid;
        return pick;
    }
    TidFlow *forQueue(int queue)
    {
        if (queue >= 0)
            for (TidFlow &f : flows)
                if (f.used && f.queue == queue)
                    return &f;
        return nullptr;
    }
    unsigned index(const TidFlow &f) const { return unsigned(&f - flows); }
};

// When a class's frames may start on their own queue: once nothing sent before the agreement can still be on its way
// on another queue, so none is overtaken, or at the latest 50 ms after it (one packet out of order then costs less
// than a stream that never moves over while a bulk send keeps the other queue full).
constexpr uint64_t kFlowStartLimitUS = 50000;
inline bool flowMayStart(bool earlierFramesQueued, uint64_t agreedUS, uint64_t now)
{
    return !earlierFramesQueued || (now >= agreedUS && now - agreedUS >= kFlowStartLimitUS);
}

// The peer station's tid_disable_tx: a clear bit lets the firmware aggregate that TID. tid0 and each flow count once
// their agreement is up or being turned on.
template <typename Counts>
inline uint16_t tidDisableMask(const TidFlows &t, uint8_t slot, uint32_t epoch, bool tid0, Counts &&counts)
{
    uint16_t mask = uint16_t(0xffff & ~(tid0 ? 1U : 0U));
    for (const TidFlow &f : t.flows)
        if (f.used && f.slot == slot && f.epoch == epoch && counts(f))
            mask &= uint16_t(~(1U << f.tid));
    return mask;
}

}
