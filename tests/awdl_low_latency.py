"""macOS's low-latency settings (setLLW_PARAMS) on the listener's MAC context: the driver's real state, command and task
step with the firmware mocked. The bytes are what macOS builds. No firmware, radio or timing."""
from pathlib import Path
import re, subprocess, tempfile
root = Path(__file__).resolve().parents[1]
source = (root / 'itlwm/hal_iwx/ItlIwx.cpp').read_text()
native = (root / 'ForbiddenItlwm/AirportItlwmV2.cpp').read_text()


def between(start, end):
    a = source.index(start)
    return source[a:source.index(end, a)]


state = between("static ItlAWDL::LowLatencyPeers awdlLowLatencyPeers;", "// Unicast data frames to this Mac by TID")
send = 'int ItlIwx::\n' + between('awdlCoexMacSend(struct iwx_softc *sc, uint32_t action)\n', '\n// The listener')
step = between("    if (awdlLowLatencyWanted() != awdlLowLatencySent) {", "    // ---- Send BA (only with")

program = r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <AWDLLowLatency.hpp>
#include <AWDLObservation.hpp>
#include <AWDLSameChannelProbe.hpp>
#define htole16(x) (x)
#define htole32(x) (x)
#define IEEE80211_ADDR_COPY(a, b) memcpy(a, b, 6)
#define IWX_FW_CMD_ID_AND_COLOR(a, b) ((a) | ((b) << 8))
#define IEEE80211_IS_CHAN_2GHZ(p) ((p)->number < 15)
enum { IWX_FW_CTXT_ACTION_ADD = 1, IWX_FW_CTXT_ACTION_MODIFY, IWX_FW_CTXT_ACTION_REMOVE, IWX_FW_MAC_TYPE_LISTENER = 4,
    IWX_TSF_ID_B = 1, IWX_MAC_CONTEXT_CMD = 0x28, kAwdlCoexMacId = 1, IWX_GEN2_EDCA_TX_FIFO_BK = 1,
    IWX_MAC_QOS_FLG_UPDATE_EDCA = 1, IWX_MAC_FILTER_IN_PROMISC = 1, IWX_MAC_FILTER_IN_CONTROL_AND_MGMT = 2,
    IWX_MAC_FILTER_ACCEPT_GRP = 4, IWX_MAC_FILTER_IN_BEACON = 64, IWX_MAC_FILTER_IN_PROBE_REQUEST = 4096 };
struct ieee80211_channel { unsigned number = 149; };
struct Phy { ieee80211_channel *channel = nullptr; };
struct ieee80211_node {};
struct iwx_node { Phy *in_phyctxt = nullptr; };
struct ieee80211com { ieee80211_node *ic_bss = nullptr; uint8_t ic_myaddr[6] = {0, 1, 2, 3, 4, 5}; };
struct iwx_softc { ieee80211com sc_ic; int sc_generation = 1; };
static unsigned ieee80211_chan2ieee(ieee80211com *, const ieee80211_channel *c) { return c->number; }
struct iwx_mac_ctx_cmd {
    uint32_t id_and_color, action, mac_type, tsf_id;
    uint8_t node_addr[6], bssid_addr[6];
    uint32_t cck_rates, ofdm_rates, filter_flags, qos_flags;
    struct { uint16_t cw_min, cw_max; uint8_t aifsn, fifos_mask; uint16_t edca_txop; } ac[5];
};
static bool awdlNoRealTime, awdlUnassoc, awdlSlotDiag, awdlCoexAddrKnown = true, awdlCoexBaFilterOff, awdlCoexPromiscLive,
    awdlCoexPromiscUncertain;
static struct { void noteEvent(uint64_t, char, uint8_t) {} } awdlSlotDiagState;
static uint32_t awdlCoexToken = 1;
static unsigned awdlCoexFilter = 3;
static uint8_t awdlCoexAddr[6] = {2, 1, 2, 3, 4, 6}, etherbroadcastaddr[6] = {255, 255, 255, 255, 255, 255};
static ieee80211_channel own, *awdlCoexOwnChan = &own;
static ItlAWDL::SameChannelProbe awdlCoexSameChannelProbe;
static bool awdlCoexSameChannelProbeWanted(iwx_softc *, uint64_t) { return false; }
static uint64_t awdlUptimeUS() { return 1000000; }
static bool iwx_mld_api(const iwx_softc *) { return false; }
static void iwx_ack_rates(iwx_softc *, iwx_node *, int *cck, int *ofdm) { *cck = 15; *ofdm = 21; }
static unsigned commands;
static iwx_mac_ctx_cmd submitted;
static int fail;   // 1: refused, 2: the firmware restarts on it, 3: the listener changes meanwhile
class ItlIwx {
public:
    int iwx_send_cmd_pdu(iwx_softc *sc, int id, int flags, unsigned size, const void *cmd) {
        assert(id == IWX_MAC_CONTEXT_CMD && !flags && size == sizeof(submitted));
        memcpy(&submitted, cmd, size);
        ++commands;
        if (fail == 2) ++sc->sc_generation;
        if (fail == 3) ++awdlCoexToken;
        return fail == 1 ? 5 : 0;
    }
    int awdlCoexMacSend(iwx_softc *, uint32_t);
    void task(iwx_softc *, bool &ended);
};
''' + state + send + r'''
void ItlIwx::task(iwx_softc *sc, bool &ended) {
    const int gen = sc->sc_generation;
    const uint32_t tok = awdlCoexToken;
    auto stillOurs = [&] { return gen == sc->sc_generation && tok == awdlCoexToken; };
    ended = true;
''' + step + r'''
    ended = false;
}
static ItlIwx d;
static iwx_softc sc;
static bool task() { bool ended; d.task(&sc, ended); return !ended; }
struct Params {
    uint8_t b[0x2c] = {};
    Params(uint8_t peer, bool on, uint16_t txop = 62, uint8_t ecw = 0x32) {
        for (unsigned i = 0x18; i < sizeof(b); ++i) b[i] = 0xaa;   // macOS leaves these unset
        const uint8_t none[6] = {1, 2, 3, 4, 5, 6}, to[6] = {0xaa, 1, 1, 1, 1, peer};
        memcpy(b + 4, peer ? to : none, 6);
        b[0xa] = 7; b[0xb] = on; b[0xc] = 3; b[0xe] = 60; b[0x10] = uint8_t(txop); b[0x11] = uint8_t(txop >> 8);
        b[0x12] = 0x13; b[0x13] = 0xaa; b[0x14] = ecw; b[0x15] = 0x10; b[0x16] = 0x0a;
    }
    Params &set(unsigned at, uint8_t v) { b[at] = v; return *this; }
    bool send() const { return itlAWDLSetLowLatency(b, sizeof(b)); }
};
static bool has(unsigned ac, unsigned min, unsigned max, unsigned aifsn, unsigned txop) {
    const auto &a = submitted.ac[ac];
    return a.cw_min == min && a.cw_max == max && a.aifsn == aifsn && a.edca_txop == txop && a.fifos_mask == 1U << (ac + 1);
}
static bool defaults(unsigned classes) {
    return has(0, 15, 1023, 7, 0) && has(1, 15, 1023, 3, 0) && has(2, 7, 15, 2, 3008) && (classes < 4 || has(3, 3, 7, 2, 1504));
}
static void reset() {
    awdlLowLatencyPeers.clear(); awdlLowLatencyWord = awdlLowLatencySent = awdlLowLatencyBad = 0;
    awdlLowLatencySets = awdlLowLatencyRefused = awdlLowLatencyCommands = awdlLowLatencyErrors = 0;
    commands = 0; fail = 0; awdlNoRealTime = false; submitted = {};
}
int main() {
    using namespace ItlAWDL;
    {   // the classes of the eight TIDs, in the firmware's order
        const uint8_t want[8] = {1, 0, 0, 1, 2, 2, 3, 3};
        for (uint8_t t = 0; t < 8; ++t) assert(edcaClassOfTid(t) == want[t]);
    }
    {   // until macOS sets something the command is as before: no parameters and no update flag
        reset();
        assert(!d.awdlCoexMacSend(&sc, IWX_FW_CTXT_ACTION_ADD) && !submitted.qos_flags);
        for (auto &a : submitted.ac) assert(!a.cw_min && !a.cw_max && !a.aifsn && !a.fifos_mask && !a.edca_txop);
        assert(task() && commands == 1);
    }
    {   // a camera session as macOS runs it: off for no peer, on for the iPhone, off again
        reset();
        assert(Params(0, false).send() && task() && commands == 1 && submitted.action == IWX_FW_CTXT_ACTION_MODIFY);
        assert(submitted.qos_flags == IWX_MAC_QOS_FLG_UPDATE_EDCA && defaults(4));
        assert(Params(9, true).send() && task() && commands == 2 && defaults(3) && has(3, 3, 7, 2, 1984));
        assert(task() && commands == 2);   // once
        assert(!d.awdlCoexMacSend(&sc, IWX_FW_CTXT_ACTION_MODIFY) && has(3, 3, 7, 2, 1984));   // and with every later command
        assert(!d.awdlCoexMacSend(&sc, IWX_FW_CTXT_ACTION_REMOVE) && !submitted.qos_flags && !submitted.ac[3].aifsn);
        assert(!d.awdlCoexMacSend(&sc, IWX_FW_CTXT_ACTION_ADD) && has(3, 3, 7, 2, 1984) && task() && commands == 5);
        assert(Params(9, false).send() && task() && commands == 6 && defaults(4));
        assert(awdlLowLatencySets == 3 && awdlLowLatencyCommands == 3 && !awdlLowLatencyErrors);
    }
    {   // macOS's other two sets; the one without a window gets the smallest
        reset(); assert(Params(9, true, 255, 0x20).send() && task() && has(3, 1, 3, 2, 8160));
        assert(Params(9, true, 47, 0x32).send() && task() && has(3, 3, 7, 2, 1504) && awdlLowLatencyPeers.peers() == 1);
        assert(Params(9, true).set(0xa, 5).send() && task() && has(2, 3, 7, 2, 1984) && has(3, 3, 7, 2, 1504));   // TID 5: video
    }
    {   // several peers: the newest one's, then the other's, then the defaults; no peer named ends them all
        reset(); assert(Params(1, true, 47).send() && Params(2, true, 62).send() && task() && has(3, 3, 7, 2, 1984));
        assert(Params(2, false).send() && task() && has(3, 3, 7, 2, 1504) && awdlLowLatencyPeers.peers() == 1);
        assert(Params(7, false).send() && task() && commands == 2);   // one that never had them
        assert(Params(2, true, 62).send() && Params(0, false).send() && !awdlLowLatencyPeers.peers() && task() && defaults(4));
        for (uint8_t i = 1; i <= 9; ++i) assert(Params(i, true, i).send());
        assert(awdlLowLatencyPeers.peers() == 8);   // the oldest gave way
        for (uint8_t i = 9; i >= 2; --i) { assert(task() && has(3, 3, 7, 2, i * 32U)); assert(Params(i, false).send()); }
        assert(task() && defaults(4));
        assert(Params(3, true).send()); itlAWDLLowLatencyClear(); assert(task() && defaults(4) && !awdlLowLatencyPeers.peers());
        reset(); itlAWDLLowLatencyClear(); assert(task() && !commands);   // AWDL off before any were set: as before
    }
    {   // what can't be right changes nothing; a request without the sending part isn't for this
        reset(); assert(Params(1, true).send() && task() && commands == 1);
        for (unsigned at = 0; at < 4; ++at) assert(!Params(1, true, 47).set(at, 1).send());
        assert(!Params(1, true, 47).set(0xa, 8).send() && !Params(1, true, 47).set(0x12, 0x03).send());
        assert(!Params(1, true, 47).set(0x14, 0x23).send() && !Params(1, true, 47).set(0x14, 0).send());
        assert(!Params(1, true, 2048).send() && !itlAWDLSetLowLatency(nullptr, 0x2c) && !itlAWDLSetLowLatency(Params(1, true).b, 0x2b));
        assert(awdlLowLatencyRefused == 11);
        assert(!Params(1, false).set(0xc, 2).send() && awdlLowLatencyRefused == 11 && awdlLowLatencySets == 1);
        assert(task() && commands == 1 && has(3, 3, 7, 2, 1984));
        assert(Params(1, true, 2047).send() && task() && has(3, 3, 7, 2, 65504));
    }
    {   // refused by the firmware: not repeated, the ones before stay; macOS's next request is tried again
        reset(); assert(Params(1, true, 47).send() && task());
        fail = 1; assert(Params(1, true, 62).send() && task() && commands == 2 && awdlLowLatencyErrors == 1);
        fail = 0; assert(task() && commands == 2);
        assert(!d.awdlCoexMacSend(&sc, IWX_FW_CTXT_ACTION_MODIFY) && has(3, 3, 7, 2, 1504) && task() && commands == 3);
        assert(Params(1, true, 62).send() && task() && commands == 4 && has(3, 3, 7, 2, 1984) && task() && commands == 4);
    }
    {   // the firmware restarts on them: the pass ends, and the listener comes back without them
        reset(); fail = 2; assert(Params(1, true).send() && !task() && commands == 1); fail = 0;
        assert(!d.awdlCoexMacSend(&sc, IWX_FW_CTXT_ACTION_ADD) && !submitted.qos_flags && task() && commands == 2);
        // a restart for another reason, on settings that worked: they come back with the listener
        reset(); assert(Params(1, true).send() && task()); ++sc.sc_generation;
        assert(!d.awdlCoexMacSend(&sc, IWX_FW_CTXT_ACTION_ADD) && has(3, 3, 7, 2, 1984) && task() && commands == 2);
        // nor does a command that fails later blame them
        fail = 1; assert(d.awdlCoexMacSend(&sc, IWX_FW_CTXT_ACTION_MODIFY) == 5 && !awdlLowLatencyBad && !awdlLowLatencyErrors);
        // refused with a new listener: it is tried without them next
        reset(); fail = 1; assert(Params(1, true).send() && d.awdlCoexMacSend(&sc, IWX_FW_CTXT_ACTION_ADD) == 5); fail = 0;
        assert(!d.awdlCoexMacSend(&sc, IWX_FW_CTXT_ACTION_ADD) && !submitted.qos_flags);
    }
    {   // the listener changes while the command waits: the new one is asked again
        reset(); fail = 3; assert(Params(1, true).send() && !task()); fail = 0;
        assert(!awdlLowLatencyErrors && task() && commands == 2 && has(3, 3, 7, 2, 1984) && task() && commands == 2);
        // a removal that fails is no verdict on the settings
        fail = 1; assert(d.awdlCoexMacSend(&sc, IWX_FW_CTXT_ACTION_REMOVE) == 5 && !awdlLowLatencyErrors && !awdlLowLatencyBad);
    }
    {   // -itlawdlnortprio
        reset(); awdlNoRealTime = true; assert(Params(1, true).send() && task() && !commands);
        assert(!d.awdlCoexMacSend(&sc, IWX_FW_CTXT_ACTION_ADD) && !submitted.qos_flags && task() && commands == 1);
    }
    puts("low-latency settings: macOS's bytes to EDCA, several peers, refusals, restarts and removal PASS");
}
'''
setter = native[native.index('IOReturn ItlAWDLInterface::setLLW_PARAMS('):]
assert '(void)itlAWDLSetLowLatency(llwParamsStorage, sizeof(llwParamsStorage));' in setter[:setter.index('\n}\n')]
assert re.search(r'if \(!data->enabled\) \{\s+itlAWDLTrafficRegistrationClear\(\);\s+itlAWDLLowLatencyClear\(\);\s+\}', native), \
    'AWDL going off, and only that, ends them'
handle = source.index('\nawdlCoexBaHandle(struct')
assert source.index(step) < source.index('if (!awdlCoexBaTxEnabled)', handle), 'the step runs without send sessions too'
with tempfile.TemporaryDirectory(prefix='forbidden-low-latency-') as directory:
    path = Path(directory) / 'test.cpp'
    path.write_text(program)
    binary = Path(directory) / 'test'
    subprocess.run(['xcrun', 'clang++', '-std=c++17', '-g', '-fsanitize=address,undefined', '-Wno-c99-designator',
                    '-I', str(root / 'include'), str(path), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
