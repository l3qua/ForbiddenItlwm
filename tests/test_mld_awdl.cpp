// SPDX-License-Identifier: GPL-2.0-only
// Runs the AWDL-to-MLD translation against a model of the firmware that refuses anything out of order.
#include "../itlwm/hal_iwx/iwx_mld_awdl.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
using namespace iwx_mld_awdl;

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); abort(); } } while (0)

struct Firmware {
    struct M { bool there = false; uint8_t addr[6] = {}; uint32_t type = 0, filter = 0; } mac[4];
    struct L { bool there = false, active = false; uint32_t mac = 0, phy = kNoPhy, ofdm = 0, cck = 0, qos = 0;
               uint8_t addr[6] = {}, bssid[6] = {}; ItlAWDL::EdcaClass edca[4] = {}; } link[4];
    struct S { bool there = false; uint32_t link = 0, type = 0; uint16_t tids = 0; bool queue = false; uint8_t addr[6] = {}; } sta[16];
    unsigned calls = 0, failAt = 0;
    std::vector<std::string> log;
    static uint32_t g(const void *p) { return iwx_mld_get32(p); }
    static uint16_t g16(const void *p) { uint16_t v; memcpy(&v, p, 2); return v; }
    int operator()(uint8_t group, uint8_t op, const void *data, uint16_t len) {
        if (++calls == failAt)
            return 5;
        char name[64];
        if (group == kMacGroup && op == kMacConfig) {
            CHECK(len == 52);
            auto &c = *static_cast<const iwx_mld_mac_v2 *>(data);
            const uint32_t id = g(&c.id_and_color), action = g(&c.action);
            CHECK(id >= 1 && id < 4);
            M &m = mac[id];
            if (action == kAdd) { CHECK(!m.there); m.there = true; }
            else CHECK(m.there);
            if (action == kRemove) { CHECK(!link[id].there); m = M{}; }
            else {
                // The address only changes under an inactive link.
                if (action == kModify && memcmp(m.addr, c.local_addr, 6)) CHECK(!link[id].active);
                memcpy(m.addr, c.local_addr, 6);
                m.type = g(&c.mac_type); m.filter = g(&c.filter_flags);
                CHECK(!(m.filter & 1));     // never promiscuous
            }
            snprintf(name, sizeof(name), "mac%u %s", id, action == kAdd ? "add" : action == kModify ? "modify" : "remove");
        } else if (group == kMacGroup && op == kLinkConfig) {
            CHECK(len == 208);
            auto &c = *static_cast<const iwx_mld_link_v1 *>(data);
            const uint32_t id = g(&c.link_id), action = g(&c.action), mask = g(&c.modify_mask), phy = g(&c.phy_id);
            CHECK(id >= 1 && id < 4);
            L &l = link[id];
            if (action == kAdd) {
                CHECK(!l.there && mac[id].there && g(&c.mac_id) == id && phy == kNoPhy);
                l.there = true;
            } else if (action == kRemove) {
                CHECK(l.there && !l.active);
                for (auto &s : sta) CHECK(!s.there || s.link != id);
                l = L{};
            } else {
                CHECK(l.there && g(&c.mac_id) == id);
                const bool active = g(&c.active) != 0;
                if (l.active) CHECK(phy == l.phy);                        // the PHY only changes while inactive
                if (active != l.active) CHECK(mask & IWX_MLD_MODIFY_ACTIVE);
                if (active) { CHECK(phy < 3); CHECK(mask & IWX_MLD_MODIFY_QOS); CHECK(!memcmp(c.local_addr, mac[id].addr, 6)); }
                l.active = active; l.phy = phy; l.cck = g(&c.cck_rates); l.ofdm = g(&c.ofdm_rates); l.qos = g(&c.qos);
                memcpy(l.addr, c.local_addr, 6); memcpy(l.bssid, c.ibss_addr, 6);
                for (unsigned ac = 0; ac < 4; ++ac) {
                    CHECK(c.ac[ac].fifos_mask == 1U << (ac + 1));
                    if (mask & IWX_MLD_MODIFY_QOS)
                        l.edca[ac] = {g16(&c.ac[ac].cw_min), g16(&c.ac[ac].cw_max), c.ac[ac].aifsn,
                                      g16(&c.ac[ac].edca_txop)};
                }
            }
            snprintf(name, sizeof(name), "link%u %s", id, action == kAdd ? "add" : action == kRemove ? "remove" :
                     mask & 1 ? (g(&c.active) ? "on" : "off") : "set");
        } else if (group == kMacGroup && op == kStaConfig) {
            CHECK(len == 96);
            auto &c = *static_cast<const iwx_mld_sta_v1 *>(data);
            const uint32_t id = g(&c.sta_id);
            CHECK(id >= 2 && id < 16 && !sta[id].there && link[g(&c.link_id)].there);
            sta[id].there = true; sta[id].link = g(&c.link_id); sta[id].type = g(&c.type);
            memcpy(sta[id].addr, c.peer_link, 6);
            snprintf(name, sizeof(name), "sta%u add", id);
        } else if (group == kMacGroup && op == kStaRemove) {
            CHECK(len == 4);
            const uint32_t id = g(data);
            CHECK(sta[id].there && !sta[id].tids && !sta[id].queue);      // sessions and queues first
            sta[id] = S{};
            snprintf(name, sizeof(name), "sta%u remove", id);
        } else if (group == kDataGroup && op == IWX_MLD_RX_BAID_CONFIG) {
            CHECK(len == 16);
            auto &c = *static_cast<const iwx_mld_rx_baid_cfg_cmd *>(data);
            const uint32_t action = iwx_mld_get_le32(&c.action);
            const uint32_t mask = iwx_mld_get_le32(&c.u.remove.sta_id_mask);
            const unsigned id = unsigned(__builtin_ctz(mask));
            CHECK(sta[id].there && mask == 1U << id);
            const unsigned tid = action == IWX_MLD_BAID_ADD ? c.u.alloc.tid : iwx_mld_get_le32(&c.u.remove.tid);
            if (action == IWX_MLD_BAID_ADD) { CHECK(!(sta[id].tids & (1U << tid))); sta[id].tids |= uint16_t(1U << tid); }
            else { CHECK(sta[id].tids & (1U << tid)); sta[id].tids &= uint16_t(~(1U << tid)); }
            snprintf(name, sizeof(name), "ba%u/%u %s", id, tid, action == IWX_MLD_BAID_ADD ? "add" : "remove");
        } else {
            CHECK(!"unknown command");
        }
        log.push_back(name);
        return 0;
    }
    void phyChange(uint32_t phy) { for (auto &l : link) CHECK(!l.active || l.phy != phy); log.push_back("phy"); }
};

static const Channel k149{true, true}, k6{false, false};
enum { kBad = 22, kListener = 1, kHandle = 2, kSix = 3 };

static OldMac listener(uint32_t action, uint8_t last = 1)
{
    OldMac m = {1, action, kMacTypeListener, 1U | kOldControlAndMgmt | kOldGroup, 0, 0x15, {2, 0, 0, 0, 0, last}, false, {}};
    return m;
}
static OldMac handle(uint32_t action) { return OldMac{2, action, 6, 0, 0, 0x15, {2, 0, 0, 0, 0, 2}, false, {}}; }
static OldMac six(uint32_t action) { return OldMac{3, action, 6, 1U | kOldControlAndMgmt | kOldGroup, 0x0f, 0x15, {2, 0, 0, 0, 0, 3}, false, {}}; }

static bool sameClass(const ItlAWDL::EdcaClass &a, const ItlAWDL::EdcaClass &b)
{
    return a.cwMin == b.cwMin && a.cwMax == b.cwMax && a.aifsn == b.aifsn && a.txopUS == b.txopUS;
}
// The listener with macOS's low-latency settings.
static OldMac lowLatency(uint32_t action, uint32_t word, uint8_t last = 1)
{
    OldMac m = listener(action, last);
    m.edcaSet = true;
    for (unsigned ac = 0; ac < 4; ++ac) m.edca[ac] = ItlAWDL::edcaFor(word, ac);
    return m;
}
// The state the driver keeps must always be what the firmware holds.
static void same(const State &s, const Firmware &f)
{
    for (unsigned i = 1; i < 4; ++i) {
        CHECK(s.macs[i].present == f.mac[i].there);
        CHECK(s.macs[i].link == f.link[i].there);
        CHECK(s.macs[i].active == f.link[i].active);
        if (s.macs[i].active) CHECK(s.macs[i].phy == f.link[i].phy);
        for (unsigned ac = 0; s.macs[i].active && ac < 4; ++ac)
            CHECK(sameClass(f.link[i].edca[ac], s.macs[i].edcaSet ? s.macs[i].edca[ac] : ItlAWDL::edcaDefault(ac)));
    }
    for (unsigned i = 1; i < 16; ++i) {
        CHECK((s.staMac[i] != 0) == f.sta[i].there);
        CHECK(!s.staMac[i] || s.staTids[i] == f.sta[i].tids);
    }
}

// One whole life: listener, handle, channel 6, sending stations, a peer with a session, a channel move, a new
// address, then everything away. Returns at the first failure, as the engine does.
static int life(State &s, Firmware &f)
{
    auto send = [&](uint8_t g, uint8_t o, const void *d, uint16_t l) { return f(g, o, d, l); };
    auto noQueues = [&](unsigned station) { f.sta[station].queue = false; return 0; };
    int err;
    if ((err = macContext(s, listener(kAdd), k149, kBad, send))) return err;
    if ((err = binding(s, 1, 1U << 1, k149, send))) return err;
    CHECK(f.link[1].active && f.link[1].qos == (kQosUpdateEdca | kQosTgn));
    CHECK(f.mac[1].filter == (kFilterControlAndMgmt | kFilterGroup | kFilterBeacon));
    if ((err = macContext(s, handle(kAdd), k149, kBad, send))) return err;
    if ((err = binding(s, 1, (1U << 1) | (1U << 2), k149, send))) return err;
    CHECK(f.link[2].active && f.link[2].phy == 1 && f.mac[2].filter == 0);
    if ((err = macContext(s, six(kAdd), k6, kBad, send))) return err;
    if ((err = binding(s, 2, 1U << 3, k6, send))) return err;
    CHECK(f.link[3].active && f.link[3].phy == 2 && f.link[3].cck == 0x0f && f.link[1].phy == 1);
    OldStation tx = {2, 1, false, {}, false, true}, txSix = {4, 3, false, {}, false, true};
    OldStation peer = {3, 1, true, {0xaa, 1, 2, 3, 4, 5}, true, true};
    if ((err = stationAdd(s, tx, kBad, send))) return err;
    f.sta[2].queue = true;
    if ((err = stationAdd(s, txSix, kBad, send))) return err;
    f.sta[4].queue = true;
    CHECK(f.sta[2].type == kStaBcastMgmt && f.sta[2].link == 1 && f.sta[4].link == 3);
    if ((err = stationAdd(s, peer, kBad, send))) return err;
    CHECK(f.sta[3].type == kStaPeer && f.sta[3].addr[0] == 0xaa);
    for (unsigned tid = 0; tid < 7; tid += 6) {
        iwx_mld_rx_baid_cfg_cmd ba;
        CHECK(receiveSessionBuild(s, 3, tid, 100, 64, &ba));
        if ((err = send(kDataGroup, IWX_MLD_RX_BAID_CONFIG, &ba, sizeof(ba)))) return err;
        receiveSessionAdded(s, 3, tid, 1000);
    }
    CHECK(wantBssid(s, 1000) && wantBssid(s, 2999999) && !wantBssid(s, 1000 + kBssidHoldUS));
    CHECK(!f.link[1].bssid[4]);
    if ((err = setBssid(s, kListener, true, k149, send))) return err;
    CHECK(f.link[1].bssid[4] == 0x94 && f.link[1].active && !f.link[2].bssid[4]);
    // A channel move: the handle and the listener let go, the PHY changes, both come back.
    uint32_t released = 0;
    if ((err = phyRelease(s, 1, k149, &released, send))) return err;
    CHECK(released == 6 && f.link[3].active);
    f.phyChange(1);
    if ((err = phyRestore(s, 1, k149, released, send))) return err;
    CHECK(f.link[1].active && f.link[2].active && f.link[1].bssid[4] == 0x94);
    // A failed PHY move (PHY_CONTEXT_CMD error): phyRestore still brings the released links back.
    released = 0;
    if ((err = phyRelease(s, 1, k149, &released, send))) return err;
    CHECK(released == 6 && !f.link[1].active && !f.link[2].active);
    if ((err = phyRestore(s, 1, k149, released, send))) return err;
    CHECK(f.link[1].active && f.link[2].active && f.link[1].bssid[4] == 0x94);
    // The engine repeats its MAC command after a move: nothing is different, so nothing is sent.
    unsigned before = f.calls;
    if ((err = macContext(s, listener(kModify), k149, kBad, send))) return err;
    CHECK(f.calls == before);
    // macOS's low-latency settings: one link command, only when they differ, with the link staying up.
    const uint32_t voice = ItlAWDL::lowLatencyWord(3, 2, 0, 2, 255);
    if ((err = macContext(s, lowLatency(kModify, voice), k149, kBad, send))) return err;
    CHECK(f.calls == before + 1 && f.link[1].active && f.link[1].bssid[4] == 0x94);
    CHECK(sameClass(f.link[1].edca[3], {1, 3, 2, 8160}) && sameClass(f.link[1].edca[1], {15, 1023, 3, 0}));
    CHECK(sameClass(f.link[2].edca[3], {3, 7, 2, 1504}));     // the handle keeps the defaults
    if ((err = macContext(s, lowLatency(kModify, voice), k149, kBad, send))) return err;
    CHECK(f.calls == before + 1);
    released = 0;                                             // they stay through a channel move
    if ((err = phyRelease(s, 1, k149, &released, send))) return err;
    if ((err = phyRestore(s, 1, k149, released, send))) return err;
    CHECK(sameClass(f.link[1].edca[3], {1, 3, 2, 8160}));
    before = f.calls;
    if ((err = macContext(s, lowLatency(kModify, ItlAWDL::kLowLatencySet), k149, kBad, send))) return err;
    CHECK(f.calls == before + 1 && sameClass(f.link[1].edca[3], {3, 7, 2, 1504}));
    if ((err = macContext(s, listener(kModify), k149, kBad, send))) return err;
    CHECK(f.calls == before + 1);                             // the defaults, spelled out or not, are the same
    // macOS's own address replaces the first one.
    if ((err = macContext(s, listener(kModify, 9), k149, kBad, send))) return err;
    CHECK(f.mac[1].addr[5] == 9 && f.link[1].addr[5] == 9 && f.link[1].active);
    if ((err = setBssid(s, kListener, false, k149, send))) return err;
    CHECK(!f.link[1].bssid[4]);
    if ((err = receiveSessionRemove(s, 3, 0, kBad, send))) return err;
    if ((err = receiveSessionRemove(s, 3, 0, kBad, send))) return err;       // again: nothing to do
    if ((err = stationRemove(s, 3, kBad, noQueues, send))) return err;       // still holds TID 6
    if ((err = stationRemove(s, 2, kBad, noQueues, send))) return err;
    if ((err = stationRemove(s, 4, kBad, noQueues, send))) return err;
    if ((err = binding(s, 2, 0, k6, send))) return err;
    if ((err = macContext(s, six(kRemove), k6, kBad, send))) return err;
    if ((err = binding(s, 1, 0, k149, send))) return err;
    if ((err = macContext(s, listener(kRemove), k149, kBad, send))) return err;
    if ((err = macContext(s, handle(kRemove), k149, kBad, send))) return err;
    return 0;
}

int main()
{
    State s = {};
    Firmware f;
    CHECK(life(s, f) == 0);
    same(s, f);
    for (unsigned i = 0; i < 4; ++i) CHECK(!f.mac[i].there && !f.link[i].there);
    const unsigned total = f.calls;
    // Every command refused once: the error comes back, and the driver's view stays the firmware's.
    for (unsigned n = 1; n <= total; ++n) {
        State st = {};
        Firmware fw;
        fw.failAt = n;
        CHECK(life(st, fw) == 5);
        same(st, fw);
    }
    // The shared binding: the listener on the Wi-Fi station's own PHY context, beside MAC 0.
    State sh = {};
    Firmware fs;
    auto send = [&](uint8_t g, uint8_t o, const void *d, uint16_t l) { return fs(g, o, d, l); };
    CHECK(!macContext(sh, listener(kAdd), k149, kBad, send) && !binding(sh, 0, 1U | 2U, k149, send));
    CHECK(fs.link[1].active && fs.link[1].phy == 0);
    CHECK(!binding(sh, 0, 1U, k149, send) && !fs.link[1].active);
    CHECK(!macContext(sh, listener(kRemove), k149, kBad, send));
    // What makes no sense is refused here and never reaches the firmware.
    const unsigned calls = fs.calls;
    OldMac station = listener(kAdd);
    station.id = 0;
    CHECK(macContext(sh, station, k149, kBad, send) == kBad && macContext(sh, listener(kModify), k149, kBad, send) == kBad);
    CHECK(stationAdd(sh, OldStation{2, 1, false, {}, false, true}, kBad, send) == kBad);
    CHECK(stationRemove(sh, 0, kBad, [](unsigned) { return 0; }, send) == kBad && fs.calls == calls);
    printf("MLD AWDL translation: ok (%u commands, each also refused once)\n", total);
    return 0;
}
