#!/usr/bin/env python3
"""Run the driver's own ItlIwx::iwx_ba_task: Block Ack sessions opened in one run must not affect each other (#191)."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "itlwm/hal_iwx/ItlIwx.cpp").read_text()


def extract(marker):
    start = source.index(marker)
    depth = 0
    for i in range(source.index("{", start), len(source)):
        depth += {"{": 1, "}": -1}.get(source[i], 0)
        if source[i] == "}" and depth == 0:
            return source[start:i + 1]
    raise RuntimeError(f"unclosed function {marker}")


harness = r"""
#include <StationTxStats.hpp>
#include <assert.h>
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#define XYLog(...) do {} while (0)
#define container_of(p, type, member) ((type *)((char *)(p) - offsetof(type, member)))
#define IWX_MAX_TID_COUNT 8
#define IWX_STATION_ID 0
#define IWX_INVALID_QUEUE 0xffff
#define IWX_FLAG_SHUTDOWN 1
#define IWX_FLAG_HW_ERR 2
#define IWX_MLD_QUEUE_OWNER_PEER_DATA 3
#define IWX_AGG_SSN_TO_TXQ_IDX(x, n) ((x) & ((n) - 1))
#define IEEE80211_S_RUN 4
#define IEEE80211_STATUS_UNSPECIFIED 1
#define IEEE80211_BA_INIT 0
#define IEEE80211_BA_REQUESTED 1
#define IEEE80211_BA_AGREED 2
typedef int IOReturn;
#define kIOReturnSuccess 0
struct OSObject {};
static int splnet() { return 0; }
static void splx(int) {}
struct task {};
static task *systq;
static void task_add(task *, task *) {}
struct ieee80211_tx_ba { int ba_state, ba_winstart, ba_winend, ba_winsize, ba_timeout_val; };
struct ieee80211_rx_ba { int ba_winstart, ba_winsize, ba_timeout_val; };
struct ieee80211_node { ieee80211_tx_ba ni_tx_ba[16]; ieee80211_rx_ba ni_rx_ba[16]; };
struct ieee80211com { ieee80211_node *ic_bss; int ic_state; struct { int is_ht_tx_ba_agreements; } ic_stats; };
struct iwx_tx_ring { int cur, ring_count; };
struct iwx_softc {
    ieee80211com sc_ic;
    int sc_generation, sc_flags, ns_nstate;
    struct { uint32_t start_tidmask, stop_tidmask; } ba_rx, ba_tx;
    iwx_tx_ring txq[16];
    struct { int qid; } sc_tid_data[16];
    task init_task;
};
static void ieee80211_addba_resp_accept(ieee80211com *, ieee80211_node *ni, int tid) { ni->ni_tx_ba[tid].ba_state = IEEE80211_BA_AGREED; }
static void ieee80211_addba_resp_refuse(ieee80211com *, ieee80211_node *ni, int tid, int) { ni->ni_tx_ba[tid].ba_state = IEEE80211_BA_INIT; }
static bool iwx_mld_api(const iwx_softc *) { return false; }
static ItlStationTx::Stats stationTx;

struct Loop { bool inGate() { return true; } };
struct Gate { template <typename F> int runAction(F, void *) { return 0; } };
struct ItlIwx {
    iwx_softc com;
    Loop loop; Gate gate;
    bool lockWorks[8];
    int queue[8];          // what the firmware answers for this TID: a queue, or an error
    int rxResult;          // of a receive session's start or end
    bool restartInAlloc;
    int locks = 0, asked = 0, turn = 0;
    Loop *getMainWorkLoop() { return &loop; }
    Gate *getMainCommandGate() { return &gate; }
    bool iwx_nic_lock(iwx_softc *) { const bool ok = lockWorks[turn++]; locks += ok; return ok; }
    void iwx_nic_unlock(iwx_softc *) { if (locks) --locks; }
    int iwx_tvqm_alloc_txq(iwx_softc *sc, int tid, int) {
        ++asked;
        if (restartInAlloc) ++sc->sc_generation;
        return queue[tid];
    }
    int iwx_sta_rx_agg(iwx_softc *, ieee80211_node *, int, int, int, int, int) { return rxResult; }
    int iwx_flush_sta_tids(iwx_softc *, int, unsigned) { return 0; }
    int iwx_mld_remove_txqs(iwx_softc *, int, int, int) { return 0; }
    static void iwx_ba_task(void *arg);
};
@FUNCTION@

static ieee80211_node node;
static ItlIwx driver;
static void fresh(uint32_t askedTids) {
    node = {};
    driver = {};
    stationTx = {};
    driver.com.sc_ic.ic_bss = &node;
    driver.com.sc_ic.ic_state = driver.com.ns_nstate = IEEE80211_S_RUN;
    for (int i = 0; i < 16; ++i) driver.com.txq[i].ring_count = 256;
    for (int i = 0; i < 8; ++i) { driver.lockWorks[i] = true; driver.queue[i] = i + 2; }
    driver.com.ba_tx.start_tidmask = askedTids;
    for (int t = 0; t < 8; ++t)
        if (askedTids & (1U << t)) node.ni_tx_ba[t].ba_state = IEEE80211_BA_REQUESTED;
}
static int state(int tid) { return node.ni_tx_ba[tid].ba_state; }
static const ItlStationTx::TidStats &count(int tid) { return stationTx.tid[tid]; }

int main() {
    // Two sessions, both fine.
    fresh(0x9);
    ItlIwx::iwx_ba_task(&driver.com);
    assert(state(0) == IEEE80211_BA_AGREED && state(3) == IEEE80211_BA_AGREED && !driver.com.ba_tx.start_tidmask);
    assert(count(0).up && count(3).up && !count(0).failed && !count(3).failed && !driver.locks);
    // The firmware has no queue for the first: the second keeps the one it got.
    fresh(0x9);
    driver.queue[0] = -ENOMEM;
    ItlIwx::iwx_ba_task(&driver.com);
    assert(state(0) == IEEE80211_BA_INIT && count(0).failed == 1 && count(0).lastError == -ENOMEM && !count(0).opened);
    assert(state(3) == IEEE80211_BA_AGREED && count(3).up && !count(3).failed);
    // A receive session that could not be ended says nothing about a send session.
    fresh(0x1);
    driver.com.ba_rx.stop_tidmask = 0x20;
    driver.rxResult = EIO;
    ItlIwx::iwx_ba_task(&driver.com);
    assert(state(0) == IEEE80211_BA_AGREED && count(0).up && !count(0).failed);
    // Card not reachable for the first, fine for the second.
    fresh(0x3);
    driver.lockWorks[0] = false;
    ItlIwx::iwx_ba_task(&driver.com);
    assert(driver.asked == 1 && state(0) == IEEE80211_BA_INIT && count(0).failed == 1 && count(0).lastError == -1);
    assert(state(1) == IEEE80211_BA_AGREED && !count(1).failed);
    // Both refused, each for its own reason.
    fresh(0x3);
    driver.queue[0] = -ENOMEM;
    driver.lockWorks[1] = false;
    ItlIwx::iwx_ba_task(&driver.com);
    assert(state(0) == IEEE80211_BA_INIT && state(1) == IEEE80211_BA_INIT);
    assert(count(0).lastError == -ENOMEM && count(1).lastError == -1);
    // The firmware restarted meanwhile: the task stops and leaves the new start alone.
    fresh(0x3);
    driver.restartInAlloc = true;
    ItlIwx::iwx_ba_task(&driver.com);
    assert(driver.asked == 1 && driver.com.ba_tx.start_tidmask == 0x3 && state(1) == IEEE80211_BA_REQUESTED);
    puts("iwx_ba_sessions: 6 cases passed");
}
"""

with tempfile.TemporaryDirectory(prefix="forbiddenitlwm-ba-") as directory:
    path = Path(directory) / "test.cpp"
    path.write_text(harness.replace("@FUNCTION@", extract("void ItlIwx::\niwx_ba_task(")))
    program = Path(directory) / "test"
    subprocess.run(["xcrun", "clang++", "-std=c++14", "-Wall", "-Wno-invalid-offsetof", "-Wno-unused",
                    "-fsanitize=address,undefined", f"-I{root / 'include'}", str(path), "-o", str(program)], check=True)
    subprocess.run([str(program)], check=True)
