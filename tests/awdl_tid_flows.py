"""The send queues for the TIDs beside 0 (AWDLTidFlows.hpp): the driver's real functions with buffers, firmware
commands and iwx_tx mocked. Checks the class to TID rules, each class's order through a full, paused and ended queue,
the queue's and agreement's steps, and that nothing is lost or freed twice. No firmware, radio or timing."""
from pathlib import Path
import subprocess, tempfile
root = Path(__file__).resolve().parents[1]
source = (root / 'itlwm/hal_iwx/ItlIwx.cpp').read_text()


def between(start, end):
    a = source.index(start)
    return source[a:source.index(end, a)]


def body(signature):
    a = source.index(signature)
    return source[a:source.index('\n}\n', a) + 3]


rx = between("                        ItlAWDL::TidFlow *const flow = parsed && answerSlot", "                        if (matches) {")
delba = between("                            if (flow->state == kCoexBaTxAgreed || flow->state == kCoexBaTxEnabling) {",
                "                        }\n                    } else {\n                        ItlAWDL::AddbaAnswer answer;")
state = between("constexpr unsigned kAwdlFlowHoldMax = 128;", "// While a slot's management frames are being sent (RAII).")
helpers = between("static bool awdlFlowReady(", "// iface160: one path, in order")
helpers = helpers[:helpers.rindex('\n}\n') + 3]
functions = between("// Whether one more frame may go on a flow's queue now", "// One DELBA for a receive session the driver dropped")
remove = body("int ItlIwx::\nawdlCoexBaRemovePeer(")
hold = body("static void awdlPeerHoldFree(unsigned slot)")

program = r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <vector>
#include <AWDLObservation.hpp>
#include <AWDLBlockAck.hpp>
#include <AWDLPeerSlot.hpp>
#include <AWDLBaTxRules.hpp>
#include <AWDLTxPass.hpp>
#include <AWDLTidFlows.hpp>
#define AIRPORT_VTD 1
#define htole16(x) (x)
#define htole32(x) (x)
#define nitems(a) (sizeof(a) / sizeof((a)[0]))
#define IWX_FW_CMD_ID_AND_COLOR(id, c) ((id) | ((c) << 8))
enum { MBUF_DONTWAIT = 0, EDCA_AC_BE = 0, IWX_ADD_STA = 0x18, IWX_REMOVE_STA = 0x19, IWX_STA_MODE_MODIFY = 1,
    IWX_STA_MODIFY_TID_DISABLE_TX = 2, IWX_ADD_STA_SUCCESS = 1, IWX_ADD_STA_STATUS_MASK = 0xff,
    IWX_DEFAULT_QUEUE_SIZE = 256, IWX_FW_CTXT_ACTION_MODIFY = 2, kAwdlCoexMacId = 1, kCoexSlotBaAsk = 4 };
enum { kCoexBaTxOff, kCoexBaTxAsking, kCoexBaTxAgreed, kCoexBaTxFailed, kCoexBaTxEnabling };
constexpr uint8_t kAwdlBaTxTid = 0;
constexpr uint32_t kAwdlBaTxAsksMax = 40, kAwdlCoexBaTxQueuedMax = 128, kAwdlPeerAggFailFallback = 8;
constexpr uint64_t kAwdlBaTxRestUS = 20000000, kAwdlCoexBaIdleAskUS = 30000000, kAwdlPeerTxRetryUS = 30000000;
struct Packet { std::vector<uint8_t> bytes; size_t length = 0; int id = 0; };
using mbuf_t = Packet *;
static int live;   // buffers not yet freed
static bool noBuffers;
static Packet *make(size_t cap) { auto *p = new Packet; p->bytes.resize(cap); ++live; return p; }
static int mbuf_getpacket(int, mbuf_t *m) { if (noBuffers) return 1; *m = make(2048); return 0; }
static void *mbuf_data(mbuf_t m) { return m->bytes.data(); }
static size_t mbuf_len(mbuf_t m) { return m->length; }
static size_t mbuf_maxlen(mbuf_t m) { return m->bytes.size(); }
static void mbuf_setlen(mbuf_t m, size_t n) { m->length = n; }
static void mbuf_pkthdr_setlen(mbuf_t, size_t) {}
static void mbuf_freem(mbuf_t m) { --live; delete m; }   // ASan reports a second free
struct ieee80211_node {}; static ieee80211_node bssNode;
struct ieee80211com { ieee80211_node *ic_bss = &bssNode; };
static int refs;
static ieee80211_node *ieee80211_ref_node(ieee80211_node *n) { ++refs; return n; }
static void ieee80211_release_node(ieee80211com *, ieee80211_node *) { --refs; }
struct Arena { uint32_t free = 20U << 20; uint32_t freeBytes() { return free; } } arena;
struct iwx_tx_ring { int queued = 0, cur = 0; };
struct iwx_softc { ieee80211com sc_ic; int sc_generation = 7; iwx_tx_ring txq[32]; Arena *sc_dmat = &arena; };
struct iwx_add_sta_cmd { uint8_t add_modify; uint16_t tid_disable_tx; uint32_t mac_id_n_color; uint8_t sta_id, modify_mask; };
struct iwx_rm_sta_cmd { uint8_t sta_id; };
static ItlAWDL::PeerSlot awdlPeers[ItlAWDL::kMaxPeerSlots];
static ItlAWDL::BoundedFifo<mbuf_t, 128> awdlPeerHold[ItlAWDL::kMaxPeerSlots];
static uint8_t awdlPeerIndex(const ItlAWDL::PeerSlot &slot) { return uint8_t(&slot - awdlPeers); }
static uint8_t awdlCoexSendingPeer;
struct AwdlSendingPeer {
    explicit AwdlSendingPeer(const ItlAWDL::PeerSlot &slot) { awdlCoexSendingPeer = awdlPeerIndex(slot); }
    ~AwdlSendingPeer() { awdlCoexSendingPeer = 0; }
};
static int awdlCoexQueue = 1, awdlCoexGeneration = 7, awdlCoexBaFailedGen = -1, awdlCoexBaTxResetting = -1;
static bool awdlCoexAdded = true, awdlCoexBaSendingAgg, awdlUnassoc, awdlSlotDiag, awdlCoexBaFilterOff;
static uint32_t awdlCoexToken = 5, awdlCoexBaTxSubmitErrors, awdlCoexDataTx, awdlPeerSlotRemoves;
static unsigned awdlCoexRateStep;
static uint32_t awdlCoexRateWindowOK, awdlCoexRateWindowFailed;
static uint16_t awdlCoexBaSequence;
static uint8_t awdlCoexAddr[6] = {2, 9, 9, 9, 9, 9};
static uint64_t awdlCoexLastDataUS, awdlCoexTxPauseUntilUS, clockUS = 100000000ULL;
static uint64_t awdlUptimeUS() { return clockUS; }
static ItlAWDL::TxPassList awdlSchedSecondPass;
static bool awdlSchedSecond;
static void *awdlSchedSecondTuned;
static bool gateClosed, realTime, peerAway;
static bool awdlPeerGateClosed(ItlAWDL::PeerSlot &, uint64_t) { return gateClosed; }
static bool awdlRealTimePeer(const uint8_t *) { return realTime; }
static bool awdlBaPeerAway(const ItlAWDL::PeerSlot &, uint64_t) { return peerAway; }
static bool awdlPeerAnyAdded() { return true; }
static void awdlNoteDropped(const ItlAWDL::PeerSlot &) {}
static struct { void noteEvent(uint64_t, char, uint8_t) {} } awdlSlotDiagState;
static struct { bool applied, restorePending; } awdlCoexSameChannelProbe;
static ItlAWDL::BaFilterState awdlCoexBaFilter;
static bool awdlCoexBaQueueCurrent(int gen, uint32_t tok, uint32_t epoch, uint8_t slot) {
    return gen == awdlCoexGeneration && tok == awdlCoexToken && awdlPeers[slot].added && awdlPeers[slot].epoch == epoch;
}
static void awdlCoexBaFail(ItlAWDL::PeerSlot &, int) {}
// Frames sent, in order: the queue, the TID and sequence in the header, and the frame's id. TID -1: singly.
struct Sent { int queue, tid, seq, id; };
static std::vector<Sent> sent;
struct Command { int id, station; unsigned value; };
static std::vector<Command> commands;
static std::vector<std::vector<uint8_t>> asks;
static std::vector<int> freed;
static int txFail, nextQueue = 10, queueFail, commandFail;
static void (*duringQueue)() = nullptr;   // runs while the firmware is asked for a queue
''' + hold + state + helpers + r'''
class ItlIwx {
public:
    struct CoexBaQueueOwner { int generation; uint32_t listener, peer; uint8_t slot; };
    static constexpr int IWX_QID_MGMT = 2;
    int iwx_tx(iwx_softc *sc, mbuf_t m, ieee80211_node *, int, int queue) {
        const uint8_t *f = m->bytes.data();
        const ItlAWDL::TidFlow *flow = awdlFlows.forQueue(queue);
        assert(flow && flow->state == kCoexBaTxAgreed && awdlCoexBaSendingAgg && f[0] == 0x88 && f[24] == flow->tid);
        if (txFail) { --txFail; mbuf_freem(m); return 5; }
        sent.push_back({queue, f[24] & 15, f[22] >> 4 | f[23] << 4, f[26]});
        ++sc->txq[queue].queued;
        mbuf_freem(m);
        return 0;
    }
    bool awdlCoexPeerSendSingle(iwx_softc *sc, mbuf_t m) {
        sent.push_back({awdlCoexQueue, -1, 0, m->bytes[24]});
        ++sc->txq[awdlCoexQueue].queued;
        mbuf_freem(m);
        return true;
    }
    int iwx_tvqm_enable_txq(iwx_softc *sc, int tid, int, uint32_t, int station, const CoexBaQueueOwner *) {
        commands.push_back({0x40, station, unsigned(tid)});
        if (duringQueue) duringQueue();
        if (queueFail) return -5;
        sc->txq[nextQueue].cur = 0x1ffe;   // the firmware picks where numbering starts
        return nextQueue++;
    }
    int iwx_send_cmd_pdu_status(iwx_softc *, int id, size_t, const void *data, uint32_t *status) {
        const auto *c = static_cast<const iwx_add_sta_cmd *>(data);
        assert(c->modify_mask == IWX_STA_MODIFY_TID_DISABLE_TX && c->add_modify == IWX_STA_MODE_MODIFY);
        commands.push_back({id, c->sta_id, c->tid_disable_tx});
        *status = commandFail ? 4 : IWX_ADD_STA_SUCCESS;
        return 0;
    }
    int iwx_send_cmd_pdu(iwx_softc *, int id, int, size_t, const void *data) {
        commands.push_back({id, static_cast<const iwx_rm_sta_cmd *>(data)->sta_id, 0});
        return 0;
    }
    int iwx_flush_sta_tids(iwx_softc *, int station, int tids) { commands.push_back({0x1e, station, unsigned(tids)}); return 0; }
    void iwx_reset_tx_ring(iwx_softc *sc, iwx_tx_ring *r) { assert(awdlCoexBaTxResetting == int(r - sc->txq)); r->queued = 0; }
    void iwx_free_tx_ring(iwx_softc *sc, iwx_tx_ring *r) { freed.push_back(int(r - sc->txq)); }
    int awdlCoexMacSend(iwx_softc *, uint32_t) { return 0; }
    bool awdlCoexSendMgmt(iwx_softc *, const uint8_t *f, size_t n, uint8_t kind) {
        assert(kind == kCoexSlotBaAsk);
        asks.push_back(std::vector<uint8_t>(f, f + n));
        return true;
    }
    int awdlCoexBaRemovePeer(iwx_softc *, ItlAWDL::PeerSlot &);
    bool awdlFlowTransmit(iwx_softc *, ItlAWDL::TidFlow &, mbuf_t);
    bool awdlFlowTake(iwx_softc *, ItlAWDL::PeerSlot &, uint8_t tid, mbuf_t);
    void awdlFlowDrain(iwx_softc *, unsigned &);
    void awdlFlowAskPass(iwx_softc *, ItlAWDL::PeerSlot &, ItlAWDL::TidFlow &, uint64_t);
    bool awdlFlowTask(iwx_softc *, int, uint32_t);
};
''' + functions + remove + r'''
// What the receive path does with an answer to our request, and with a peer's DELBA for a session of ours.
static void answered(const ItlAWDL::AddbaAnswer &answer, ItlAWDL::PeerSlot *answerSlot, bool parsed = true) {
''' + rx + r'''
}
static void ended(ItlAWDL::TidFlow *flow) {
''' + delba + r'''
}
static ItlIwx d;
static iwx_softc sc;
static const uint8_t addr[3][6] = {{2, 1, 1, 1, 1, 1}, {2, 2, 2, 2, 2, 2}, {2, 3, 3, 3, 3, 3}};
static Packet *frame(int id) {
    Packet *p = make(2048);
    p->bytes[0] = 0x08; p->bytes[24] = uint8_t(id); p->length = 200; p->id = id;
    return p;
}
static ItlAWDL::PeerSlot &peer(unsigned i) {
    ItlAWDL::PeerSlot &p = awdlPeers[i];
    if (!p.added) {
        const uint32_t epoch = p.epoch + 1;
        p = ItlAWDL::PeerSlot{};
        p.epoch = epoch; p.added = true; p.station = ItlAWDL::stationForSlot(i); memcpy(p.addr, addr[i], 6);
        p.txState = kCoexBaTxAgreed; p.txQueue = int(3 + i);
    }
    return p;
}
static void reset() {
    for (unsigned i = 0; i < 3; ++i) (void)d.awdlCoexBaRemovePeer(&sc, awdlPeers[i]);
    sent.clear(); commands.clear(); asks.clear(); freed.clear();
    txFail = queueFail = commandFail = 0; noBuffers = gateClosed = realTime = peerAway = false; duringQueue = nullptr;
    nextQueue = 10; arena.free = 20U << 20; awdlSchedSecond = false; awdlSchedSecondTuned = nullptr;
    for (auto &r : sc.txq) r = iwx_tx_ring{};
    clockUS += 60000000;
    assert(!live && !awdlFlowHeldNow);
}
static bool give(unsigned slot, uint8_t tid, int id) {
    Packet *p = frame(id);
    if (d.awdlFlowTake(&sc, peer(slot), tid, p)) return true;
    mbuf_freem(p);   // the pump sends it as before
    return false;
}
static bool task() { return d.awdlFlowTask(&sc, 7, awdlCoexToken); }
static ItlAWDL::TidFlow &flow(unsigned slot, uint8_t tid) {
    auto *f = awdlFlows.find(uint8_t(slot), awdlPeers[slot].epoch, tid);
    assert(f);
    return *f;
}
static ItlAWDL::AddbaAnswer answerTo(const std::vector<uint8_t> &ask, uint16_t status = 0) {
    ItlAWDL::AddbaAnswer a{};
    a.token = ask[26];
    a.tid = uint8_t((ask[27] | ask[28] << 8) >> 2 & 15);
    a.status = status; a.immediate = true; a.window = 64;
    return a;
}
// A class's first frame to an agreement: queue, request, the peer's answer, aggregation on, frames on the queue.
static ItlAWDL::TidFlow &open(unsigned slot, uint8_t tid) {
    (void)peer(slot);
    assert(!give(slot, tid, 0));
    assert(!task() && commands.back().id == 0x40);
    const size_t before = asks.size();
    assert(task() && asks.size() == before + 1);
    answered(answerTo(asks.back()), &awdlPeers[slot]);
    assert(!task() && flow(slot, tid).state == kCoexBaTxAgreed);
    return flow(slot, tid);
}
static std::vector<int> ids() { std::vector<int> v; for (auto &s : sent) v.push_back(s.id); return v; }
int main() {
    using namespace ItlAWDL;
    {   // Apple's TIDs: awdl0's best effort, background, video and voice, then llw0's
        const uint8_t awdl[4] = {0, 1, 5, 6}, llw[4] = {3, 2, 4, 7};
        for (uint8_t c = 0; c < 4; ++c) {
            assert(tidForClass(c, false) == awdl[c] && tidForClass(c, true) == llw[c]);
            assert(!lowLatencyTid(awdl[c]) && lowLatencyTid(llw[c]));
        }
        assert(tidForClass(9, false) == 0 && tidForClass(9, true) == 3);
    }
    {   // setup: the frame goes as before until the peer agreed, then on its own queue with that queue's numbers
        reset(); peer(0);
        assert(!give(0, 6, 1) && commands.empty());
        assert(!task() && commands.size() == 1 && commands[0].station == 3 && commands[0].value == 6);
        assert(!give(0, 6, 2) && flow(0, 6).queue == 10 && flow(0, 6).seq == 0xffe);
        assert(task() && asks.size() == 1 && isAddbaFrame(asks[0].data(), asks[0].size()));
        assert((asks[0][27] >> 2 & 15) == 6 && !(asks[0][27] & 1) && !memcmp(asks[0].data() + 4, addr[0], 6));
        assert((asks[0][31] | asks[0][32] << 8) >> 4 == 0xffe);   // the first sequence number we will use
        assert(!give(0, 6, 3));
        answered(answerTo(asks[0]), &awdlPeers[0]);
        assert(flow(0, 6).state == kCoexBaTxEnabling && !give(0, 6, 4));
        assert(!task() && commands.back().id == IWX_ADD_STA && commands.back().value == (0xffffU & ~0x41U));
        assert(sent.empty());
        for (int i = 5; i < 8; ++i) assert(give(0, 6, i));
        assert(ids() == std::vector<int>({5, 6, 7}) && sent[0].queue == 10 && sent[0].tid == 6);
        assert(sent[0].seq == 0xffe && sent[1].seq == 0xfff && sent[2].seq == 0);   // numbers wrap at 4096
        assert(!peer(0).txLastAggUS && awdlFlowTx[6] == 3);
        assert(task() && asks.size() == 1);   // settled: no more requests
    }
    {   // each class and each peer has its own queue; the mask names every agreed TID of that station only
        reset(); open(1, 7); open(1, 5); open(2, 1);
        assert(flow(1, 7).queue != flow(1, 5).queue && commands.back().station == awdlPeers[2].station);
        assert(commands.back().value == (0xffffU & ~3U) && awdlTidDisable(awdlPeers[1]) == (0xffffU & ~0xa1U));
        awdlPeers[1].txState = kCoexBaTxAsking;
        assert(awdlTidDisable(awdlPeers[1]) == (0xffffU & ~0xa0U));
        assert(awdlFlowsQueued(&sc, awdlPeers[1]) == false && give(1, 7, 1) && awdlFlowsQueued(&sc, awdlPeers[1]));
        assert(!awdlFlowsQueued(&sc, awdlPeers[1], true) && give(1, 5, 2) && awdlFlowsQueued(&sc, awdlPeers[1], true));
        assert(!awdlFlowsQueued(&sc, awdlPeers[2]));
    }
    {   // a start waits for earlier frames on the other queues, at most 50 ms
        reset(); auto &f = open(0, 6);
        sc.txq[awdlPeers[0].txQueue].queued = 4;
        assert(!give(0, 6, 1) && !f.live);
        clockUS += 49999; assert(!give(0, 6, 2));
        clockUS += 1; assert(give(0, 6, 3) && f.live);
        reset(); auto &g = open(0, 6); sc.txq[awdlCoexQueue].queued = 1;
        assert(!give(0, 6, 1)); sc.txq[awdlCoexQueue].queued = 0; assert(give(0, 6, 2) && g.live);
        sc.txq[awdlCoexQueue].queued = 5; assert(give(0, 6, 3));   // once started it stays
    }
    {   // a full queue: later frames wait, in order, and go when it drains; the peer's window counts
        reset(); auto &f = open(1, 5); f.window = 2;
        for (int i = 1; i <= 5; ++i) assert(give(1, 5, i));
        assert(ids() == std::vector<int>({1, 2}) && awdlFlowHeldNow == 3 && awdlFlowsHeld(awdlPeers[1]) && !awdlFlowsHeld(awdlPeers[2]));
        unsigned budget = ~0U; d.awdlFlowDrain(&sc, budget); assert(sent.size() == 2);
        sc.txq[f.queue].queued = 1; assert(give(1, 5, 6) && sent.size() == 2);   // room, but older ones wait
        budget = 10; d.awdlFlowDrain(&sc, budget); assert(sent.size() == 3 && budget == 9);
        sc.txq[f.queue].queued = 0; budget = 1; d.awdlFlowDrain(&sc, budget); assert(sent.size() == 4 && !budget);
        f.window = 64; sc.txq[f.queue].queued = 0; budget = ~0U; d.awdlFlowDrain(&sc, budget);
        assert(ids() == std::vector<int>({1, 2, 3, 4, 5, 6}) && !awdlFlowHeldNow);
        assert(sc.txq[f.queue].queued == 2);
    }
    {   // a paused station and a further slot's closed gate hold it; a bulk send opens the gate; slot 0's gate is the pump's
        reset(); open(1, 6); open(0, 6);
        awdlPeers[1].pause.paused = true; assert(give(1, 6, 1) && sent.empty());
        awdlPeers[1].pause.paused = false; gateClosed = true;
        unsigned budget = ~0U; d.awdlFlowDrain(&sc, budget); assert(sent.empty());
        assert(give(0, 6, 2) && sent.size() == 1);
        awdlPeers[1].txBulk.bulk = true; d.awdlFlowDrain(&sc, budget); assert(ids() == std::vector<int>({2, 1}));
    }
    {   // the drain takes voice first, and on a visit to the second channel only the peers that are there
        reset(); auto &bk = open(1, 1); auto &vo = open(1, 6); auto &far = open(2, 7);
        awdlPeers[1].pause.paused = awdlPeers[2].pause.paused = true;
        assert(give(1, 1, 1) && give(1, 6, 2) && give(2, 7, 3) && give(1, 6, 4));
        awdlPeers[1].pause.paused = awdlPeers[2].pause.paused = false;
        int there; awdlSchedSecond = true; awdlSchedSecondTuned = &there; awdlSchedSecondPass.clear(); awdlSchedSecondPass.add(addr[1]);
        unsigned budget = ~0U; d.awdlFlowDrain(&sc, budget); assert(ids() == std::vector<int>({2, 4, 1}) && awdlFlowHeldNow == 1);
        awdlSchedSecondTuned = nullptr; d.awdlFlowDrain(&sc, budget); assert(ids().back() == 3);
        assert(bk.tid == 1 && vo.tid == 6 && far.tid == 7);
    }
    {   // a send that fails keeps the frame for the next pump; after eight in a row it goes singly
        reset(); auto &f = open(1, 6); txFail = 1;
        assert(give(1, 6, 1) && sent.empty() && awdlFlowHeldNow == 1);
        unsigned budget = ~0U; d.awdlFlowDrain(&sc, budget); assert(ids() == std::vector<int>({1}) && sent[0].tid == 6);
        noBuffers = true; Packet *p = make(2048); p->bytes[24] = 2; p->length = 100;
        assert(d.awdlFlowTake(&sc, awdlPeers[1], 6, p));
        for (int i = 0; i < 7; ++i) d.awdlFlowDrain(&sc, budget);
        assert(sent.size() == 1);
        sc.txq[awdlCoexQueue].queued = 64; d.awdlFlowDrain(&sc, budget); assert(sent.size() == 1 && awdlFlowHeldNow == 1);
        sc.txq[awdlCoexQueue].queued = 0; f.failStreak = 7; d.awdlFlowDrain(&sc, budget);
        assert(sent.size() == 2 && sent[1].tid == -1 && !awdlFlowHeldNow && !f.failStreak);
    }
    {   // the peer ends the agreement: frames still on the queue go first, then the waiting ones singly, then as before
        reset(); auto &f = open(1, 7); f.window = 1;
        assert(give(1, 7, 1) && give(1, 7, 2)); f.lastNotifUS = clockUS;
        const uint8_t token = f.token;
        ended(&f); assert(f.state == kCoexBaTxAsking && f.token == uint8_t(token + 1) && awdlFlowDelbas == 1);
        assert(give(1, 7, 3)); unsigned budget = ~0U; d.awdlFlowDrain(&sc, budget); assert(sent.size() == 1);
        sc.txq[f.queue].queued = 0; d.awdlFlowDrain(&sc, budget);
        assert(ids() == std::vector<int>({1, 2, 3}) && sent[1].tid == -1 && sent[2].tid == -1);
        assert(!give(1, 7, 4));
        assert(task() && asks.size() == 2); answered(answerTo(asks[1]), &awdlPeers[1]);
        assert(!task() && !give(1, 7, 5));   // the frames sent singly come first
        sc.txq[awdlCoexQueue].queued = 0; assert(give(1, 7, 6) && sent.back().tid == 7);
        ended(&f); f.state = kCoexBaTxFailed; ended(&f); assert(f.state == kCoexBaTxFailed && awdlFlowDelbas == 2);
    }
    {   // a queue that stopped reporting a second ago doesn't hold frames for ever after its agreement ended
        reset(); auto &f = open(1, 7); assert(give(1, 7, 1)); f.lastNotifUS = clockUS; ended(&f);
        assert(give(1, 7, 2)); clockUS += 1000000;
        unsigned budget = ~0U; d.awdlFlowDrain(&sc, budget); assert(sent.size() == 2 && sent[1].tid == -1);
    }
    {   // answers: refused rests, a stale token, another TID or an unknown peer change nothing
        reset(); peer(1); assert(!give(1, 5, 1) && !task() && task());
        auto &f = flow(1, 5); auto good = answerTo(asks[0]), bad = good;
        bad.token ^= 1; answered(bad, &awdlPeers[1]); bad = good; bad.tid = 6; answered(bad, &awdlPeers[1]);
        answered(good, nullptr); answered(good, &awdlPeers[1], false); answered(good, &awdlPeers[2]);
        assert(f.state == kCoexBaTxAsking && f.asks == 1);
        good.status = 37; answered(good, &awdlPeers[1]);
        assert(f.state == kCoexBaTxAsking && !f.asks && f.restUntilUS == clockUS + kAwdlBaTxRestUS && awdlFlowRefusals == 1);
        clockUS += 1000000; f.lastUseUS = clockUS; assert(task() && asks.size() == 1);
        clockUS += kAwdlBaTxRestUS; f.lastUseUS = clockUS; assert(task() && asks.size() == 2);
    }
    {   // unanswered: a request every 200 ms, 40 to a round, then a rest; none while the peer is away or idle
        reset(); peer(1); assert(!give(1, 5, 1) && !task()); auto &f = flow(1, 5);
        for (int i = 0; i < 400; ++i) { f.lastUseUS = clockUS; assert(task()); clockUS += 50000; }
        assert(asks.size() == 40 && f.restUntilUS);
        clockUS += kAwdlBaTxRestUS; f.lastUseUS = clockUS; peerAway = true; assert(task() && asks.size() == 40);
        peerAway = false; assert(task() && asks.size() == 41);
        clockUS += kAwdlCoexBaIdleAskUS + 1; assert(task() && asks.size() == 41 && !f.asks);
        awdlCoexTxPauseUntilUS = clockUS + 1000; f.lastUseUS = clockUS; assert(task() && asks.size() == 41); awdlCoexTxPauseUntilUS = 0;
    }
    {   // no queue: none until the peer's TID 0 has one; a failed one is tried again after 30 s of use
        reset(); auto &p = peer(1); p.txQueue = -1; p.txState = kCoexBaTxOff;
        assert(!give(1, 6, 1) && task() && commands.empty());
        p.txQueue = 4; p.txState = kCoexBaTxFailed; assert(task() && commands.empty());
        p.txState = kCoexBaTxAsking; queueFail = 1; assert(!task() && flow(1, 6).state == kCoexBaTxFailed && !p.queueAllocPending);
        queueFail = 0; clockUS += 29000000; assert(!give(1, 6, 2) && task() && commands.size() == 1);
        clockUS += 1000000; assert(!give(1, 6, 3) && !task() && flow(1, 6).queue == 10);
        commandFail = 1; flow(1, 6).state = kCoexBaTxEnabling; assert(!task() && flow(1, 6).state == kCoexBaTxFailed && !give(1, 6, 4));
    }
    {   // memory: a queue needs room to spare, less of it for a peer macOS has a real-time session with
        reset(); peer(1); arena.free = kFlowQueueBytes + kFlowPoolReserve - 1;
        const uint32_t none = awdlFlowNoRoom;
        assert(!give(1, 6, 1) && task() && commands.empty() && awdlFlowNoRoom == none + 1);
        reset(); peer(1); realTime = true; arena.free = kFlowQueueBytes + kFlowPoolReserveRealTime;
        assert(!give(1, 6, 1) && !task() && commands.size() == 1);
        reset(); peer(1); realTime = true; arena.free = kFlowQueueBytes + kFlowPoolReserveRealTime - 1;
        assert(!give(1, 6, 1) && task() && commands.empty());
    }
    {   // the table: eight for any peer, four more for real-time ones; a stale one without a queue gives way, others don't
        TidFlows t;
        for (uint8_t i = 0; i < 8; ++i) { auto *f = t.get(i, 1, 1, false, 1000); assert(f); f->lastUseUS = 1000; f->queue = i ? 20 + i : -1; }
        assert(!t.get(9, 1, 1, false, 2000) && t.get(3, 1, 1, false, 2000) == &t.flows[3]);
        for (uint8_t i = 8; i < 12; ++i) { auto *f = t.get(i, 1, 7, true, 2000); assert(f && f->tid == 7); f->queue = 20 + i; }
        assert(!t.get(12, 1, 7, true, 2000));
        assert(!t.get(12, 1, 7, true, 10001000) && t.get(12, 1, 7, false, 10001001) == &t.flows[0] && t.flows[0].slot == 12);
        t.flows[0].allocating = true; assert(!t.get(13, 1, 7, true, 90000000));
        assert(!t.get(1, 1, 0, true, 0) && !t.get(1, 1, 8, true, 0) && !t.find(1, 2, 1) && !t.forQueue(-1) && t.forQueue(21) == &t.flows[1]);
    }
    {   // the station goes: its flows' queues are flushed and freed with TID 0's, waiting frames freed, other peers' kept
        reset(); auto &f = open(1, 6); open(1, 7); open(2, 6); f.window = 1;
        assert(give(1, 6, 1) && give(1, 6, 2) && give(2, 6, 3) && awdlFlowHeldNow == 1);
        const int kept = flow(2, 6).queue; commands.clear();
        assert(!d.awdlCoexBaRemovePeer(&sc, awdlPeers[1]));
        assert(freed == std::vector<int>({10, 11, 4}) && commands[0].id == 0x1e && commands[1].id == IWX_REMOVE_STA);
        assert(!awdlFlowHeldNow && !live && awdlFlows.forQueue(kept) && !awdlFlows.forQueue(10));
        peer(1); assert(!awdlFlows.find(1, awdlPeers[1].epoch, 6));   // the next peer in the slot starts afresh
    }
    {   // the station goes while the firmware is asked for the queue: the pass ends and nothing is left behind
        reset(); peer(1); assert(!give(1, 6, 1));
        duringQueue = [] { (void)d.awdlCoexBaRemovePeer(&sc, awdlPeers[1]); };
        assert(!task()); for (auto &f : awdlFlows.flows) assert(!f.used && f.queue < 0 && !f.state);
        assert(!awdlPeers[1].queueAllocPending);
    }
    {   // a hold that is full drops the newest (the pump parks that peer's frames before it comes to this)
        reset(); auto &f = open(1, 6); f.window = 1; const uint32_t drops = awdlFlowHoldDrops;
        for (int i = 0; i < 130; ++i) assert(give(1, 6, i));
        assert(awdlFlowHoldDrops == drops + 1 && awdlFlowHeldNow == kAwdlFlowHoldMax);
        reset();
    }
    puts("AWDL TID flows: class to TID, setup, order when full, paused, failing and ended, limits, removal PASS");
}
'''
# What the test can't run: the pump hands over every such frame, the TX guard checks that TID's own agreement, and each
# place that tells AWDL's queues from the Wi-Fi station's knows these too.
pump = body('void ItlIwx::\nawdlCoexDataPump(struct iwx_softc *sc, unsigned budget)')
take = pump.index('if (awdlFlowTake(sc, *to, tid, next))')
assert take < pump.index('awdlPeerTxReady(*own, sc)'), 'the TID is chosen before any frame goes to TID 0'
assert 'awdlFlowDrain(sc, budget);' in pump and pump.index('awdlFlowDrain(sc, budget);') < pump.index('itlAWDLBuildTransmit('), \
    'waiting frames go before newer ones'
assert '!awdlNoRealTime' in pump[take - 900:take], '-itlawdlnortprio turns the flows off'
tx = body('int ItlIwx::\niwx_tx(struct iwx_softc *sc, mbuf_t m,')
assert '(aggFlow ? aggFlow->state : awdlPeer.txState) != kCoexBaTxAgreed' in tx and 'aggSlot && !aggFlow && awdlAmsduTx' in tx
for name, count in (('iwx_reset_tx_ring', 1), ('iwx_tvqm_enable_txq', 2), ('iwx_rx_tx_cmd_single', 1), ('iwx_rx_tx_cmd', 1),
                    ('iwx_rx_tx_ba_notif', 1)):
    at = [i for i in range(len(source)) if source.startswith('\n' + name + '(', i)]
    text = ''.join(source[i:source.index('\n}\n', i)] for i in at)
    assert text.count('awdlFlowForTxQueueInGen(') >= count, name
assert source.count('(void)awdlFlowsDrop(') == 3, 'every generation reset forgets the flows'
with tempfile.TemporaryDirectory(prefix='forbidden-tid-flows-') as directory:
    path = Path(directory) / 'test.cpp'
    path.write_text(program)
    binary = Path(directory) / 'test'
    subprocess.run(['xcrun', 'clang++', '-std=c++17', '-g', '-fsanitize=address,undefined', '-Wno-c99-designator',
                    '-I', str(root / 'include'), str(path), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
