"""Exercise production AWDL queue generation guards, iwx_reset_tx_ring and iwx_stop reset (#147).

Host mocks only; does not exercise DMA, interrupts, or firmware.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "itlwm/hal_iwx/ItlIwx.cpp").read_text()

def extract_fn(signature: str) -> str:
    start = source.index(signature)
    end = source.index("\n}\n", start) + 3
    return source[start:end]

# Extract the real production helpers
helper_start = source.index("static inline bool awdlGenMatches(")
helper_end = source.index("// Set by setup just before it asks for the queue:", helper_start)
helpers = source[helper_start:helper_end]

# Extract the real production iwx_reset_tx_ring
reset_fn = extract_fn("void ItlIwx::\niwx_reset_tx_ring(")

# Extract the real production iwx_stop AWDL reset block
stop_fn = extract_fn("void ItlIwx::\niwx_stop(")
stop_reset_start = stop_fn.index("/* Firmware reset dropped all AWDL stations")
stop_reset_end = stop_fn.index("/* Reset soft state. */", stop_reset_start)
stop_reset_block = stop_fn[stop_reset_start:stop_reset_end]

# Extract the real production iwx_rx_tx_cmd queue classification + sc_tx_timer reset
rx_tx_fn = extract_fn("void ItlIwx::\niwx_rx_tx_cmd(")
rx_timer_start = rx_tx_fn.index("const bool coexQueue = awdlCoexQueueMatches(")
rx_timer_end = rx_tx_fn.index("if (respFlow && ", rx_timer_start)
rx_timer_block = rx_tx_fn[rx_timer_start:rx_timer_end]

# Verify no unguarded AWDL queue checks remain in TX response / BA notif / TVQM ownership paths
for sig in ("void ItlIwx::\niwx_rx_tx_cmd_single(",
            "void ItlIwx::\niwx_rx_tx_ba_notif(",
            "void ItlIwx::\niwx_rx_tx_cmd(",
            "int ItlIwx::\niwx_tvqm_enable_txq("):
    body = extract_fn(sig)
    for forbidden in ("== awdlCh6TxQueue", "== awdlCoexQueue", "== awdlCoexOrphanQueue",
                      "awdlPeerForTxQueue(", "awdlFlows.forQueue("):
        assert forbidden not in body, f"{sig.strip()} still has unguarded {forbidden!r}"

program = r"""
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <AWDLTidFlows.hpp>

#define IWX_FLAG_SHUTDOWN 0x100
#define IWX_DQA_CMD_QUEUE 0
#define IWX_TXDATA_FLAG_CMD_PENDING 0x1
#define IWX_INVALID_QUEUE -1
#define kCoexBaTxOff 0

struct Packet { unsigned frees = 0; };
using mbuf_t = Packet *;
static void mbuf_freem(Packet *p) { assert(p && !p->frees); ++p->frees; }

struct ieee80211_node { unsigned references = 0; };
struct iwx_node { ieee80211_node in_ni; };
struct ieee80211com {};
static void ieee80211_release_node(ieee80211com *, ieee80211_node *n) {
    assert(n && n->references > 0);
    --n->references;
}

struct Gate { void commandWakeup(void *) {} };
struct QFull { void clear(int) {} };
struct DmaBuf { void *vaddr = nullptr; size_t size = 0; };
struct iwx_tx_data {
    Packet *m = nullptr;
    iwx_node *in = nullptr;
    uint32_t flags = 0;
};
struct iwx_tx_ring {
    int qid = 0;
    int ring_count = 0;
    int queued = 0;
    int cur = 0;
    int tail = 0;
    iwx_tx_data data[4];
    uint8_t *desc = nullptr;
    DmaBuf desc_dma;
    DmaBuf bc_tbl;
};
struct iwx_softc {
    ieee80211com sc_ic;
    int sc_generation = 1;
    int sc_flags = 0;
    int sc_tx_timer = 0;
    QFull qfullmsk;
    void *sc_cmd_resp_pkt[4] = {};
    size_t sc_cmd_resp_len[4] = {};
};

namespace ItlAWDL {
constexpr unsigned kMaxPeerSlots = 4;
struct PeerSlot {
    int txQueue = -1;
    bool added = false;
    int txState = kCoexBaTxOff;
};
}

static unsigned awdlPeerSlotsUsable = ItlAWDL::kMaxPeerSlots;
static ItlAWDL::PeerSlot awdlPeers[ItlAWDL::kMaxPeerSlots];
static unsigned peerHoldFreed[ItlAWDL::kMaxPeerSlots];
static void awdlPeerHoldFree(unsigned slot) { ++peerHoldFreed[slot]; }
static ItlAWDL::TidFlows awdlFlows;
static unsigned awdlFlowsDrop(unsigned slot) {
    for (auto &f : awdlFlows.flows)
        if (f.used && f.slot == slot)
            f = ItlAWDL::TidFlow{};
    return 0;
}
static ItlAWDL::PeerSlot *awdlPeerForTxQueue(int qid)
{
    if (qid < 0)
        return nullptr;
    for (unsigned i = 0; i < awdlPeerSlotsUsable; ++i)
        if (awdlPeers[i].txQueue == qid)
            return &awdlPeers[i];
    return nullptr;
}

static int awdlCh6TxQueue = -1, awdlCh6TxGen = -1;
static bool awdlCh6TxStaAdded = false, awdlCh6TxSending = false;
static uint64_t awdlCh6TxTplUS = 0;
static int awdlCoexQueue = -1, awdlCoexBaTxResetting = -1;
static bool awdlCoexTxStaAdded = false, awdlCoexInFlight = false;
static int awdlCoexPendingSlot = -1;
static int awdlCoexOrphanQueue = -1, awdlCoexOrphanGen = -1;
static int awdlCoexGeneration = -1, awdlCoexBaGen = -1;
static int awdlBaTxQueue = -1;
static bool awdlSchedCh6Added = false, awdlSchedHandleAdded = false;
static bool awdlSchedSpActive = false, awdlSchedSpAwaitStart = false;
static void awdlTxLog(const char *, ...) {}

// HELPERS

class ItlIwx {
public:
    Gate gate;
    iwx_tx_data *awdlMonitorPending = nullptr;
    Gate *getMainCommandGate() { return &gate; }
    void iwx_reset_tx_ring(struct iwx_softc *sc, struct iwx_tx_ring *ring);
    void runRxTimerCheck(struct iwx_softc *sc, int qid) {
        // RX_TIMER
    }
    void runStopReset() {
        // STOP_RESET
    }
};

// RESET_FN

static void resetGlobals()
{
    awdlCh6TxQueue = -1; awdlCh6TxGen = -1;
    awdlCh6TxStaAdded = false; awdlCh6TxSending = false; awdlCh6TxTplUS = 0;
    awdlCoexQueue = -1; awdlCoexGeneration = -1;
    awdlCoexTxStaAdded = false; awdlCoexInFlight = false; awdlCoexPendingSlot = -1;
    awdlCoexOrphanQueue = -1; awdlCoexOrphanGen = -1;
    awdlCoexBaGen = -1; awdlCoexBaTxResetting = -1;
    awdlBaTxQueue = -1;
    awdlSchedCh6Added = awdlSchedHandleAdded = awdlSchedSpActive = awdlSchedSpAwaitStart = false;
    for (unsigned i = 0; i < ItlAWDL::kMaxPeerSlots; ++i) {
        awdlPeers[i] = ItlAWDL::PeerSlot{};
        peerHoldFreed[i] = 0;
    }
    awdlFlows = ItlAWDL::TidFlows{};
}

int main()
{
    ItlIwx driver;
    uint8_t descBuf[16] = {}, bcBuf[16] = {};

    // 1. Stale AWDL queue numbers from generation 1 must NOT match in generation 2
    //    (must not swallow station sc_tx_timer reset, nor release station node refs in iwx_reset_tx_ring).
    for (int kind = 0; kind < 5; ++kind) {
        resetGlobals();
        iwx_softc sc;
        sc.sc_generation = 2;
        sc.sc_flags = 0;
        sc.sc_tx_timer = 5;

        if (kind == 0) { awdlCh6TxQueue = 2; awdlCh6TxGen = 1; }
        if (kind == 1) { awdlCoexQueue = 2; awdlCoexGeneration = 1; }
        if (kind == 2) { awdlCoexOrphanQueue = 2; awdlCoexOrphanGen = 1; }
        if (kind == 3) { awdlPeers[0].txQueue = 2; awdlCoexBaGen = 1; }
        if (kind == 4) { auto *f = awdlFlows.get(0, 1, 6, false, 0); f->queue = 2; awdlCoexBaGen = 1; }

        assert(!awdlCh6TxQueueMatches(&sc, 2));
        assert(!awdlCoexQueueMatches(&sc, 2));
        assert(!awdlCoexOrphanMatches(&sc, 2));
        assert(awdlPeerForTxQueueInGen(&sc, 2) == nullptr && awdlFlowForTxQueueInGen(&sc, 2) == nullptr);

        driver.runRxTimerCheck(&sc, 2);
        assert(sc.sc_tx_timer == 0);

        iwx_tx_ring ring;
        ring.qid = 2; ring.ring_count = 1; ring.queued = 1;
        ring.desc = descBuf; ring.desc_dma = {descBuf, sizeof(descBuf)};
        ring.bc_tbl = {bcBuf, sizeof(bcBuf)};
        Packet pkt; iwx_node node; node.in_ni.references = 1;
        ring.data[0].m = &pkt; ring.data[0].in = &node;
        driver.iwx_reset_tx_ring(&sc, &ring);
        assert(pkt.frees == 1);
        assert(node.in_ni.references == 1); // station node ref NOT erroneously dropped
        if (kind == 2) assert(awdlCoexOrphanQueue == 2); // stale orphan not cleared by station ring reset
    }

    // 2. Current generation queues MUST match (keep sc_tx_timer untouched; release AWDL node ref on reset).
    for (int kind = 0; kind < 5; ++kind) {
        resetGlobals();
        iwx_softc sc;
        sc.sc_generation = 2;
        sc.sc_flags = 0;
        sc.sc_tx_timer = 5;

        if (kind == 0) { awdlCh6TxQueue = 2; awdlCh6TxGen = 2; }
        if (kind == 1) { awdlCoexQueue = 2; awdlCoexGeneration = 2; }
        if (kind == 2) { awdlCoexOrphanQueue = 2; awdlCoexOrphanGen = 2; }
        if (kind == 3) { awdlPeers[1].txQueue = 2; awdlCoexBaGen = 2; }
        if (kind == 4) { auto *f = awdlFlows.get(1, 1, 6, false, 0); f->queue = 2; awdlCoexBaGen = 2; }

        driver.runRxTimerCheck(&sc, 2);
        assert(sc.sc_tx_timer == 5);

        iwx_tx_ring ring;
        ring.qid = 2; ring.ring_count = 1; ring.queued = 1;
        ring.desc = descBuf; ring.desc_dma = {descBuf, sizeof(descBuf)};
        ring.bc_tbl = {bcBuf, sizeof(bcBuf)};
        Packet pkt; iwx_node node; node.in_ni.references = 1;
        ring.data[0].m = &pkt; ring.data[0].in = &node;
        driver.iwx_reset_tx_ring(&sc, &ring);
        assert(pkt.frees == 1);
        assert(node.in_ni.references == 0);
        if (kind == 2) assert(awdlCoexOrphanQueue == -1 && awdlCoexOrphanGen == -1);
    }

    // 3. During iwx_stop() (IWX_FLAG_SHUTDOWN set and sc_generation just incremented 1 -> 2),
    //    queues from sc_generation - 1 MUST release their node refs, while older generations (0) MUST NOT.
    for (int kind = 0; kind < 5; ++kind) {
        resetGlobals();
        iwx_softc sc;
        sc.sc_generation = 2;
        sc.sc_flags = IWX_FLAG_SHUTDOWN;
        if (kind == 0) { awdlCh6TxQueue = 2; awdlCh6TxGen = 1; }
        if (kind == 1) { awdlCoexQueue = 2; awdlCoexGeneration = 1; }
        if (kind == 2) { awdlCoexOrphanQueue = 2; awdlCoexOrphanGen = 1; }
        if (kind == 3) { awdlPeers[0].txQueue = 2; awdlCoexBaGen = 1; }
        if (kind == 4) { auto *f = awdlFlows.get(0, 1, 6, false, 0); f->queue = 2; awdlCoexBaGen = 1; }

        iwx_tx_ring ring;
        ring.qid = 2; ring.ring_count = 1; ring.queued = 1;
        ring.desc = descBuf; ring.desc_dma = {descBuf, sizeof(descBuf)};
        ring.bc_tbl = {bcBuf, sizeof(bcBuf)};
        Packet pkt; iwx_node node; node.in_ni.references = 1;
        ring.data[0].m = &pkt; ring.data[0].in = &node;
        driver.iwx_reset_tx_ring(&sc, &ring);
        assert(pkt.frees == 1 && node.in_ni.references == 0);

        // Even older generation (gen 1 when shutting down gen 2 -> 3) must NOT release a station ref.
        resetGlobals();
        sc.sc_generation = 3;
        sc.sc_flags = IWX_FLAG_SHUTDOWN;
        if (kind == 0) { awdlCh6TxQueue = 2; awdlCh6TxGen = 1; }
        if (kind == 1) { awdlCoexQueue = 2; awdlCoexGeneration = 1; }
        if (kind == 2) { awdlCoexOrphanQueue = 2; awdlCoexOrphanGen = 1; }
        if (kind == 3) { awdlPeers[0].txQueue = 2; awdlCoexBaGen = 1; }
        if (kind == 4) { auto *f = awdlFlows.get(0, 1, 6, false, 0); f->queue = 2; awdlCoexBaGen = 1; }

        Packet pkt2; iwx_node node2; node2.in_ni.references = 1;
        ring.queued = 1; ring.data[0].m = &pkt2; ring.data[0].in = &node2;
        driver.iwx_reset_tx_ring(&sc, &ring);
        assert(pkt2.frees == 1 && node2.in_ni.references == 1);
    }

    // 4. iwx_stop() AWDL reset block clears all firmware-side queue/station/session globals.
    resetGlobals();
    awdlCh6TxQueue = 2; awdlCh6TxStaAdded = true; awdlCh6TxSending = true; awdlCh6TxTplUS = 42;
    awdlCoexQueue = 3; awdlCoexTxStaAdded = true; awdlCoexInFlight = true; awdlCoexPendingSlot = 5;
    awdlCoexOrphanQueue = 4; awdlCoexOrphanGen = 1; awdlBaTxQueue = 5;
    awdlSchedCh6Added = awdlSchedHandleAdded = awdlSchedSpActive = awdlSchedSpAwaitStart = true;
    awdlPeers[0].txQueue = 6; awdlPeers[0].added = true; awdlPeers[0].txState = 3;
    driver.runStopReset();
    assert(awdlCh6TxQueue == -1 && !awdlCh6TxStaAdded && !awdlCh6TxSending && awdlCh6TxTplUS == 0);
    assert(awdlCoexQueue == -1 && !awdlCoexTxStaAdded && !awdlCoexInFlight && awdlCoexPendingSlot == -1);
    assert(awdlCoexOrphanQueue == -1 && awdlCoexOrphanGen == -1 && awdlBaTxQueue == -1);
    assert(!awdlSchedCh6Added && !awdlSchedHandleAdded && !awdlSchedSpActive && !awdlSchedSpAwaitStart);
    assert(awdlPeers[0].txQueue == -1 && !awdlPeers[0].added && awdlPeers[0].txState == kCoexBaTxOff);
    assert(peerHoldFreed[0] == 1);

    std::puts("AWDL queue generation guards and iwx_stop reset: passed (host mocks only)");
    return 0;
}
"""

program = (program
           .replace("// HELPERS", helpers)
           .replace("// RESET_FN", reset_fn)
           .replace("// RX_TIMER", rx_timer_block)
           .replace("// STOP_RESET", stop_reset_block))

with tempfile.TemporaryDirectory(prefix="forbiddenitlwm-qgen-") as directory:
    src = Path(directory) / "test.cpp"
    src.write_text(program)
    out = Path(directory) / "test"
    subprocess.run(["xcrun", "clang++", "-std=c++14", "-fsanitize=address,undefined",
                    "-I" + str(root / "include"), str(src), "-o", str(out)], check=True)
    subprocess.run([str(out)], check=True)
