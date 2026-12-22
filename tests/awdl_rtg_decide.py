#!/usr/bin/env python3
"""Regression test for awdlCoexRtgDecide (extracted from ItlIwx.cpp) under ASan/UBSan.

Verifies that a held RTG-share want state never returns RtgStep::Share when `why` is non-zero
(e.g. station disconnect / null in_phyctxt / failed generation / unusable channel).
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
src = (root / "itlwm/hal_iwx/ItlIwx.cpp").read_text()

start_sig = "static RtgStep awdlCoexRtgDecide(struct iwx_softc *sc, uint64_t now, bool *safety)"
start = src.index(start_sig)
depth = 0
end = start
for i in range(start, len(src)):
    if src[i] == "{":
        depth += 1
    elif src[i] == "}":
        depth -= 1
        if depth == 0:
            end = i + 1
            break
assert end > start, "failed to extract awdlCoexRtgDecide"
body = src[start:end]

# Also pin the defensive null-check in awdlCoexRetarget and hold resets in awdlCoexRtgTransition.
assert "if (!stationNode || !stationNode->in_phyctxt || !stationNode->in_phyctxt->channel)" in src
assert src.count("awdlCoexRtgHold.reset();") >= 2

harness = f'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <AWDLRtgShare.hpp>
#include <AWDLRealTime.hpp>

enum class RtgStep {{ Normal, Share, Hold, Unshare }};
enum {{ IEEE80211_S_INIT = 0, IEEE80211_S_RUN = 4 }};

struct ieee80211_channel {{ unsigned ch; }};
struct iwx_phy_ctxt {{ ieee80211_channel *channel; }};
struct iwx_node {{ iwx_phy_ctxt *in_phyctxt; }};
struct ieee80211com {{
    iwx_node *ic_bss;
    int ic_state;
}};
struct iwx_softc {{
    ieee80211com sc_ic;
    int sc_generation;
}};

static bool awdlCoexRtgShareOff = false;
static bool awdlCoexMulti = true;
static int awdlCoexRtgFailedGen = -1;
static int awdlCoexChannel = 149;
static int awdlCoexOwnWidth = 80;
static bool awdlCoexPhyShared = false;
static uint32_t awdlCoexRtgWhy = 0;
static uint32_t awdlCoexRtgPlanEntries = 0;
static uint64_t awdlCoexRtgLastUS = 0;
static ItlAWDL::RtgShareHold awdlCoexRtgHold;
static unsigned publishCalls = 0;
static ItlAWDL::RealTimePeers awdlRealTimePeers;
static void session(bool open) {{
    ItlAWDL::TrafficRegistration r{{}};
    const uint8_t peer[6] = {{2, 0, 0, 0, 0, 1}};
    memcpy(r.peer, peer, 6);
    r.service = ItlAWDL::kRealTimeGroupService;
    r.active = open;
    (void)awdlRealTimePeers.apply(r);
}}

static int mockRtgWidth = 80;
static bool mockChannelUsable = true;
static bool mockPlanOk = true;
static uint8_t mockPlan[16];

static unsigned ieee80211_chan2ieee(ieee80211com *, ieee80211_channel *c) {{ return c->ch; }}
static int awdlCoexRtgWidth(ieee80211com *, unsigned) {{ return mockRtgWidth; }}
static bool awdlCoexChannelUsable(ieee80211com *, unsigned) {{ return mockChannelUsable; }}
static bool awdlCoexPlanSnapshot(uint8_t out[16]) {{
    if (!mockPlanOk) return false;
    memcpy(out, mockPlan, 16);
    return true;
}}
static void awdlCoexPublish() {{ ++publishCalls; }}

namespace ItlAWDL {{
static bool fixedScheduleChannel(uint8_t ch) {{ return ch != 0; }}
}}

{body}

static void resetState() {{
    awdlCoexRtgShareOff = false;
    awdlCoexMulti = true;
    awdlCoexRtgFailedGen = -1;
    awdlCoexChannel = 149;
    awdlCoexOwnWidth = 80;
    awdlCoexPhyShared = false;
    awdlCoexRtgWhy = 0;
    awdlCoexRtgPlanEntries = 0;
    awdlCoexRtgLastUS = 0;
    awdlCoexRtgHold.reset();
    session(true);
    mockRtgWidth = 80;
    mockChannelUsable = true;
    mockPlanOk = true;
    memset(mockPlan, 36, sizeof(mockPlan));
}}

int main() {{
    ieee80211_channel ch36{{36}};
    iwx_phy_ctxt phy{{&ch36}};
    iwx_node bss{{&phy}};
    iwx_softc sc{{{{&bss, IEEE80211_S_RUN}}, 1}};
    bool safety = false;

    // 0. Router on AirDrop's channel: the plan of a plain AirDrop (2026-12-22) doesn't move the listener, however
    // long it holds; the same plan with a real-time session does; and once shared, the session's end moves it back.
    resetState();
    session(false);
    ch36.ch = 149;
    const uint8_t airdrop149[16] = {{149, 149, 149, 149, 149, 149, 149, 149, 6, 149, 149, 149, 149, 149, 149, 149}};
    memcpy(mockPlan, airdrop149, 16);
    for (uint64_t t = 1000000ULL; t < 60000000ULL; t += 100000ULL)
        assert(awdlCoexRtgDecide(&sc, t, &safety) == RtgStep::Normal);
    assert(awdlCoexRtgWhy == ItlAWDL::kRtgWhySession && awdlCoexRtgPlanEntries == 11);
    session(true);
    assert(awdlCoexRtgDecide(&sc, 60000000ULL, &safety) == RtgStep::Normal);
    assert(awdlCoexRtgDecide(&sc, 60000000ULL + ItlAWDL::kRtgShareEnterUS, &safety) == RtgStep::Share);
    awdlCoexPhyShared = true;
    session(false);
    assert(awdlCoexRtgDecide(&sc, 70000000ULL, &safety) == RtgStep::Hold);
    assert(awdlCoexRtgDecide(&sc, 70000000ULL + ItlAWDL::kRtgShareLeaveUS, &safety) == RtgStep::Unshare && !safety);
    ch36.ch = 36;

    // 1. Prime awdlCoexRtgHold to want == true while gapOk is false (deferred share).
    resetState();
    awdlCoexRtgLastUS = 1000000ULL;
    assert(awdlCoexRtgDecide(&sc, 1000000ULL, &safety) == RtgStep::Normal);
    assert(awdlCoexRtgDecide(&sc, 1000000ULL + ItlAWDL::kRtgShareEnterUS + 1000ULL, &safety) == RtgStep::Normal);
    assert(awdlCoexRtgHold.want);

    // Now gapOk becomes true, but station disconnects (in_phyctxt == nullptr) inside the 3 s hold window.
    bss.in_phyctxt = nullptr;
    const uint64_t afterGap = 1000000ULL + ItlAWDL::kRtgShareGapUS + 1000ULL;
    assert(awdlCoexRtgDecide(&sc, afterGap, &safety) == RtgStep::Normal);
    assert((awdlCoexRtgWhy & ItlAWDL::kRtgWhyStation) != 0);

    // Also test ic_bss == nullptr and ic_state != RUN while want is still held.
    sc.sc_ic.ic_bss = nullptr;
    assert(awdlCoexRtgDecide(&sc, afterGap + 1000ULL, &safety) == RtgStep::Normal);
    sc.sc_ic.ic_bss = &bss;
    bss.in_phyctxt = &phy;
    sc.sc_ic.ic_state = IEEE80211_S_INIT;
    assert(awdlCoexRtgDecide(&sc, afterGap + 2000ULL, &safety) == RtgStep::Normal);

    // 2. Held want == true with kRtgWhyOff (failed generation) or kRtgWhyUnusable must return Normal.
    sc.sc_ic.ic_state = IEEE80211_S_RUN;
    awdlCoexRtgFailedGen = sc.sc_generation;
    assert(awdlCoexRtgDecide(&sc, afterGap + 3000ULL, &safety) == RtgStep::Normal);
    assert((awdlCoexRtgWhy & ItlAWDL::kRtgWhyOff) != 0);

    awdlCoexRtgFailedGen = -1;
    mockChannelUsable = false;
    assert(awdlCoexRtgDecide(&sc, afterGap + 4000ULL, &safety) == RtgStep::Normal);
    assert((awdlCoexRtgWhy & ItlAWDL::kRtgWhyUnusable) != 0);

    // 3. When everything is valid and gapOk is true, Share is returned.
    mockChannelUsable = true;
    assert(awdlCoexRtgDecide(&sc, afterGap + 5000ULL, &safety) == RtgStep::Share);
    assert(!safety);

    // 4. While shared: Hold while matching, Unshare with safety=true on channel/station loss.
    awdlCoexPhyShared = true;
    awdlCoexChannel = 36;
    awdlCoexOwnWidth = 80;
    assert(awdlCoexRtgDecide(&sc, afterGap + 6000ULL, &safety) == RtgStep::Hold);
    assert(!safety);

    bss.in_phyctxt = nullptr;
    assert(awdlCoexRtgDecide(&sc, afterGap + 7000ULL, &safety) == RtgStep::Unshare);
    assert(safety);

    std::puts("awdl_rtg_decide: null-station, failed-gen, unusable-ch, share/hold/unshare passed (host mocks only)");
    return 0;
}}
'''

with tempfile.TemporaryDirectory(prefix="forbidden-rtg-decide-") as d:
    cpp = Path(d) / "test.cpp"
    exe = Path(d) / "test"
    cpp.write_text(harness)
    subprocess.run([
        "xcrun", "clang++", "-std=c++14", "-fsanitize=address,undefined",
        "-I" + str(root / "include"), str(cpp), "-o", str(exe),
    ], check=True)
    subprocess.run([str(exe)], check=True)
