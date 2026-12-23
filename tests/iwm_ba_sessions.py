#!/usr/bin/env python3
"""Run the driver's own ItlIwm::iwm_ba_task: a failed receive session must not keep a send session from opening."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "itlwm/hal_iwm/mac80211.cpp").read_text()
marker = "void ItlIwm::\niwm_ba_task("
start = source.index(marker)
depth = 0
for i in range(source.index("{", start), len(source)):
    depth += {"{": 1, "}": -1}.get(source[i], 0)
    if source[i] == "}" and depth == 0:
        function = source[start:i + 1]
        break

harness = r"""
#include <assert.h>
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#define XYLog(...) do {} while (0)
#define container_of(p, type, member) ((type *)((char *)(p) - offsetof(type, member)))
#define IWM_MAX_TID_COUNT 8
#define IWM_FIRST_AGG_TX_QUEUE 10
#define IWM_STATION_ID 0
#define IWM_FLAG_SHUTDOWN 1
#define IWM_STA_MODIFY_QUEUES 1
#define IWM_AGG_SSN_TO_TXQ_IDX(x) ((x) & 255)
#define IEEE80211_S_RUN 4
#define IEEE80211_STATUS_UNSPECIFIED 1
#define LINK_QUAL_AGG_FRAME_LIMIT_DEF 63
static int splnet() { return 0; }
static void splx(int) {}
struct task { int queued; };
static task *systq;
static void task_add(task *, task *t) { ++t->queued; }
static const uint8_t tid_to_mac80211_ac[8] = {};
static const uint8_t iwm_ac_to_tx_fifo[4] = {};
struct ieee80211_tx_ba { int ba_winstart; uint64_t ba_bitmap; };
struct ieee80211_rx_ba { int ba_winstart, ba_winsize, ba_timeout_val; };
struct ieee80211_node { ieee80211_tx_ba ni_tx_ba[16]; ieee80211_rx_ba ni_rx_ba[16]; uint16_t ni_qos_txseqs[16]; uint8_t ni_macaddr[6]; };
struct iwm_node { ieee80211_node in_ni; };
struct ieee80211com { ieee80211_node *ic_bss; int ic_state; };
struct iwm_tx_ring { int cur; };
struct iwm_tx_ba { iwm_node *wn; int lq_color, rate_n_flags, tpt_meas_start, tx_count, tx_count_last, tx_time; };
struct iwm_softc {
    ieee80211com sc_ic;
    int sc_flags;
    struct { uint32_t start_tidmask, stop_tidmask; } ba_rx, ba_tx;
    iwm_tx_ring txq[32];
    iwm_tx_ba sc_tx_ba[16];
    uint32_t agg_tid_disable, agg_queue_mask;
    task init_task;
};
static uint32_t accepted, refused;
static void ieee80211_addba_resp_accept(ieee80211com *, ieee80211_node *, int tid) { accepted |= 1U << tid; }
static void ieee80211_addba_resp_refuse(ieee80211com *, ieee80211_node *, int tid, int) { refused |= 1U << tid; }
static void ieee80211_output_ba_move_window(ieee80211com *, ieee80211_node *, int, int) {}
static const char *ether_sprintf(const uint8_t *) { return ""; }
static void iwl_mvm_rs_set_agg_limit(iwm_softc *, int) {}

struct ItlIwm {
    iwm_softc com;
    int rxResult, txStopResult;
    uint32_t closed;
    bool iwm_nic_lock(iwm_softc *) { return true; }
    void iwm_nic_unlock(iwm_softc *) {}
    int iwm_enable_txq(iwm_softc *, int, int, int, int, int, int) { return 0; }
    int iwm_add_sta_cmd(iwm_softc *, iwm_node *, int, int) { return 0; }
    int iwm_sta_rx_agg(iwm_softc *, ieee80211_node *, int, int, int, int, int) { return rxResult; }
    int iwm_sta_tx_agg(iwm_softc *, ieee80211_node *, int tid, int, int, int start) {
        if (start) return 0;
        if (!txStopResult) closed |= 1U << tid;
        return txStopResult;
    }
    void iwm_ampdu_txq_advance(iwm_softc *, iwm_tx_ring *, int) {}
    void iwm_clear_oactive(iwm_softc *, iwm_tx_ring *) {}
    static void iwm_ba_task(void *arg);
};
@FUNCTION@

static iwm_node node;
static ItlIwm driver;
static void fresh() {
    node = {};
    driver = {};
    accepted = refused = 0;
    driver.com.sc_ic.ic_bss = &node.in_ni;
    driver.com.sc_ic.ic_state = IEEE80211_S_RUN;
}

int main() {
    // Send sessions on two TIDs, nothing else.
    fresh();
    driver.com.ba_tx.start_tidmask = 0x9;
    ItlIwm::iwm_ba_task(&driver.com);
    assert(accepted == 0x9 && !refused && !driver.com.ba_tx.start_tidmask);
    // A receive session fails to start in the same run: the send session opens all the same.
    fresh();
    driver.rxResult = EIO;
    driver.com.ba_rx.start_tidmask = 0x20;
    driver.com.ba_tx.start_tidmask = 0x1;
    ItlIwm::iwm_ba_task(&driver.com);
    assert(accepted == 0x1 && !driver.com.ba_tx.start_tidmask && !driver.com.init_task.queued);
    // One fails to end: a send session that has to close still closes.
    fresh();
    driver.rxResult = EIO;
    driver.com.ba_rx.stop_tidmask = 0x20;
    driver.com.ba_tx.stop_tidmask = 0x1;
    ItlIwm::iwm_ba_task(&driver.com);
    assert(driver.closed == 0x1 && !driver.com.ba_tx.stop_tidmask);
    // A send session that can't be closed still resets the card, and nothing after it runs.
    fresh();
    driver.txStopResult = EIO;
    driver.com.ba_tx.stop_tidmask = 0x1;
    driver.com.ba_tx.start_tidmask = 0x8;
    ItlIwm::iwm_ba_task(&driver.com);
    assert(driver.com.init_task.queued == 1 && !accepted && driver.com.ba_tx.stop_tidmask == 0x1);
    puts("iwm_ba_sessions: 4 cases passed");
}
"""

with tempfile.TemporaryDirectory(prefix="forbiddenitlwm-iwm-ba-") as directory:
    path = Path(directory) / "test.cpp"
    path.write_text(harness.replace("@FUNCTION@", function))
    program = Path(directory) / "test"
    subprocess.run(["xcrun", "clang++", "-std=c++14", "-Wall", "-Wno-invalid-offsetof", "-Wno-unused",
                    "-fsanitize=address,undefined", str(path), "-o", str(program)], check=True)
    subprocess.run([str(program)], check=True)
