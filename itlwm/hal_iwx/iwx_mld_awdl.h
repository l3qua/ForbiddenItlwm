/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * AWDL's contexts on the MLD firmware API (Meteor Lake, iwlwifi-ma-b0-gf-a0-83).
 *
 * The AWDL engine describes its listener, handles and peers with the older commands: MAC_CONTEXT, BINDING,
 * ADD_STA and REMOVE_STA. This firmware has none of them. Here each one becomes MAC_CONFIG, LINK_CONFIG,
 * STA_CONFIG, STA_REMOVE, STA_DISABLE_TX or RX_BAID_CONFIG, in the order Linux uses, so the engine's own code
 * stays the same on every card.
 *
 * The link and station recipe (filters, EDCA, when the AWDL BSSID is on the link, letting a link go before its
 * PHY changes) follows NekoDrop's iwxradio (GPL-2.0), which was measured on this card (8086:7E40).
 *
 * Kept free of driver types so tests/test_mld_awdl.cpp can run it against a model of the firmware.
 */
#ifndef IWX_MLD_AWDL_H
#define IWX_MLD_AWDL_H

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "iwx_mld_mac.h"
#include "iwx_mld_data.h"
#include <AWDLLowLatency.hpp>

namespace iwx_mld_awdl {

enum : uint8_t { kMacGroup = 0x03, kDataGroup = 0x05 };
enum : uint8_t { kMacConfig = 0x08, kLinkConfig = 0x09, kStaConfig = 0x0a, kStaRemove = 0x0c, kStaDisableTx = 0x0d };
enum : uint32_t { kAdd = 1, kModify = 2, kRemove = 3 };
enum : uint32_t { kMacTypeListener = 2 };
enum : uint32_t { kStaPeer = 0, kStaBcastMgmt = 1 };
// MAC_CONFIG's filter bits. Promiscuous (bit 0) is never sent: with it this firmware hands every ACK to the
// host and neither matches them to its own unicast frames nor acknowledges frames sent to us.
enum : uint32_t { kFilterControlAndMgmt = 1U << 1, kFilterGroup = 1U << 2, kFilterBeacon = 1U << 3,
                  kFilterProbeRequest = 1U << 5 };
// The same meanings in the older MAC_CONTEXT command.
enum : uint32_t { kOldControlAndMgmt = 1U << 1, kOldGroup = 1U << 2, kOldBeacon = 1U << 6,
                  kOldProbeRequest = 1U << 12 };
enum : uint32_t { kQosUpdateEdca = 1U << 0, kQosTgn = 1U << 1 };
constexpr unsigned kMacs = 4;          // firmware MAC and link ids 0-3; 0 is the Wi-Fi station's, never touched here
constexpr unsigned kStations = 16;
constexpr uint32_t kNoPhy = 0xffffffffU;
// The AWDL BSSID stays on the listener's link this long after the last unicast data of an open receive session.
constexpr uint64_t kBssidHoldUS = 3000000ULL;

struct Mac {
    bool present, link, active;
    uint8_t addr[6];
    uint32_t type, filter, cck, ofdm, phy;
    bool edcaSet;                      // macOS's low-latency settings are in edca, else the defaults
    ItlAWDL::EdcaClass edca[ItlAWDL::kEdcaClasses];
};

struct State {
    Mac macs[kMacs];
    uint8_t staMac[kStations];         // the MAC a station belongs to, 0 when there is no station
    uint16_t staTids[kStations];       // its open receive sessions, a bit per TID
    bool bssid;                        // the AWDL BSSID is on the listener's link
    uint64_t dataUS;                   // the last unicast data to us, or the last session opened
    void reset() { *this = State{}; }
    bool anyReceiveSession() const {
        for (unsigned i = 0; i < kStations; ++i)
            if (staMac[i] && staTids[i])
                return true;
        return false;
    }
};

// What the link commands need to know about the channel under a PHY context.
struct Channel {
    bool band5;
    bool wide;                         // wider than 20 MHz
};

struct OldMac {                        // the parts of MAC_CONTEXT AWDL fills in
    uint32_t id, action, type, filter, cck, ofdm;
    uint8_t addr[6];
    bool edcaSet;                      // MAC_QOS_FLG_UPDATE_EDCA
    ItlAWDL::EdcaClass edca[ItlAWDL::kEdcaClasses];
};

struct OldStation {                    // the parts of ADD_STA AWDL fills in
    uint32_t id, mac;
    bool peer;                         // a link station with an address, else the broadcast management one
    uint8_t addr[6];
    bool twoStreams;
    bool mfp;                          // STA_EXP_MFP_SUPPORT: the broadcast management station declares it
};

static inline uint32_t newFilter(uint32_t type, uint32_t old)
{
    if (type == kMacTypeListener)
        return kFilterControlAndMgmt | kFilterGroup | kFilterBeacon;
    uint32_t filter = 0;
    if (old & kOldControlAndMgmt) filter |= kFilterControlAndMgmt;
    if (old & kOldGroup) filter |= kFilterGroup;
    if (old & kOldBeacon) filter |= kFilterBeacon;
    if (old & kOldProbeRequest) filter |= kFilterProbeRequest;
    return filter;
}

template<class Send>
static int macCommand(const Mac &m, unsigned id, uint32_t action, Send &send)
{
    struct iwx_mld_mac_v2 cmd;
    memset(&cmd, 0, sizeof(cmd));
    iwx_mld_put32(&cmd.id_and_color, id);
    iwx_mld_put32(&cmd.action, action);
    if (action != kRemove) {
        iwx_mld_put32(&cmd.mac_type, m.type);
        memcpy(cmd.local_addr, m.addr, 6);
        iwx_mld_put32(&cmd.filter_flags, m.filter);
        iwx_mld_put16(&cmd.he_support, m.type == kMacTypeListener ? 1 : 0);
    }
    return send(uint8_t(kMacGroup), uint8_t(kMacConfig), &cmd, uint16_t(sizeof(cmd)));
}

template<class Send>
static int linkCommand(const State &s, unsigned id, uint32_t action, bool active, uint32_t mask,
                       const Channel &channel, Send &send)
{
    const Mac &m = s.macs[id];
    struct iwx_mld_link_v1 cmd;
    memset(&cmd, 0, sizeof(cmd));
    iwx_mld_put32(&cmd.action, action);
    iwx_mld_put32(&cmd.link_id, id);
    iwx_mld_put32(&cmd.phy_id, action == kModify ? m.phy : kNoPhy);
    if (action != kRemove) {
        iwx_mld_put32(&cmd.mac_id, id);
        memcpy(cmd.local_addr, m.addr, 6);
    }
    if (action == kModify) {
        // Without EDCA parameters the link gets no chance to send while the Wi-Fi station shares the radio.
        if (active)
            mask |= IWX_MLD_MODIFY_QOS;
        iwx_mld_put32(&cmd.modify_mask, mask);
        iwx_mld_put32(&cmd.active, active ? 1 : 0);
        iwx_mld_put32(&cmd.cck_rates, m.cck);
        iwx_mld_put32(&cmd.ofdm_rates, m.ofdm);
        iwx_mld_put32(&cmd.slot, channel.band5 ? 1 : 0);
        iwx_mld_put32(&cmd.qos, kQosUpdateEdca | (channel.wide && channel.band5 ? kQosTgn : 0));
        for (unsigned ac = 0; ac < ItlAWDL::kEdcaClasses; ++ac) {
            const ItlAWDL::EdcaClass e = m.edcaSet ? m.edca[ac] : ItlAWDL::edcaDefault(ac);
            iwx_mld_put16(&cmd.ac[ac].cw_min, e.cwMin);
            iwx_mld_put16(&cmd.ac[ac].cw_max, e.cwMax);
            cmd.ac[ac].aifsn = e.aifsn;
            cmd.ac[ac].fifos_mask = uint8_t(1U << (ac + 1));   // IWX_GEN2_EDCA_TX_FIFO_BK to _VO
            iwx_mld_put16(&cmd.ac[ac].edca_txop, e.txopUS);
        }
        iwx_mld_put32(&cmd.bi, 100);
        iwx_mld_put32(&cmd.dtim, 100);
        if (m.type == kMacTypeListener && s.bssid) {
            // Without a BSSID the firmware matches none of the peer's data to its station, so its A-MPDUs get no
            // Block Ack and are resent forever. With it always there, no AWDL action frame comes in. So only
            // while a receive session is open (setBssid).
            static const uint8_t awdlBssid[6] = {0x00, 0x25, 0x00, 0xff, 0x94, 0x73};
            memcpy(cmd.ibss_addr, awdlBssid, 6);
        }
    }
    return send(uint8_t(kMacGroup), uint8_t(kLinkConfig), &cmd, uint16_t(sizeof(cmd)));
}

// Takes the link off its PHY context. The firmware refuses a PHY change or a removal under an active link.
template<class Send>
static int deactivate(State &s, unsigned id, const Channel &channel, Send &send)
{
    if (!s.macs[id].active)
        return 0;
    const int err = linkCommand(s, id, kModify, false, IWX_MLD_MODIFY_ACTIVE, channel, send);
    if (!err)
        s.macs[id].active = false;
    return err;
}

// Names the PHY context while the link is inactive, then activates it, as Linux does.
template<class Send>
static int activate(State &s, unsigned id, uint32_t phy, const Channel &channel, Send &send)
{
    s.macs[id].phy = phy;
    int err = linkCommand(s, id, kModify, false, 0, channel, send);
    if (!err)
        err = linkCommand(s, id, kModify, true, IWX_MLD_MODIFY_ACTIVE | IWX_MLD_MODIFY_RATES, channel, send);
    if (!err)
        s.macs[id].active = true;
    return err;
}

static inline bool sameEdca(const Mac &m, const OldMac &old)
{
    for (unsigned ac = 0; ac < ItlAWDL::kEdcaClasses; ++ac) {
        const ItlAWDL::EdcaClass a = m.edcaSet ? m.edca[ac] : ItlAWDL::edcaDefault(ac);
        const ItlAWDL::EdcaClass b = old.edcaSet ? old.edca[ac] : ItlAWDL::edcaDefault(ac);
        if (a.cwMin != b.cwMin || a.cwMax != b.cwMax || a.aifsn != b.aifsn || a.txopUS != b.txopUS)
            return false;
    }
    return true;
}

static inline void takeEdca(Mac &m, const OldMac &old)
{
    m.edcaSet = old.edcaSet;
    memcpy(m.edca, old.edca, sizeof(m.edca));
}

// MAC_CONTEXT for one of AWDL's MACs. `bad` is returned for a command that makes no sense here.
template<class Send>
static int macContext(State &s, const OldMac &old, const Channel &channel, int bad, Send &&send)
{
    if (old.id == 0 || old.id >= kMacs || old.action < kAdd || old.action > kRemove)
        return bad;
    Mac &m = s.macs[old.id];
    if (old.action == kAdd) {
        if (m.present)
            return bad;
        Mac fresh = {};
        fresh.type = old.type;
        fresh.filter = newFilter(old.type, old.filter);
        fresh.cck = old.cck;
        fresh.ofdm = old.ofdm;
        fresh.phy = kNoPhy;
        memcpy(fresh.addr, old.addr, 6);
        takeEdca(fresh, old);
        int err = macCommand(fresh, old.id, kAdd, send);
        if (err)
            return err;
        m = fresh;
        m.present = true;
        if (old.type == kMacTypeListener)
            s.bssid = false;
        err = linkCommand(s, old.id, kAdd, false, 0, channel, send);
        if (err) {
            if (!macCommand(m, old.id, kRemove, send))
                m = Mac{};
            return err;
        }
        m.link = true;
        return 0;
    }
    if (!m.present)
        return bad;
    if (old.action == kRemove) {
        int err = deactivate(s, old.id, channel, send);
        if (!err && m.link) {
            err = linkCommand(s, old.id, kRemove, false, 0, channel, send);
            if (!err)
                m.link = false;
        }
        if (!err)
            err = macCommand(m, old.id, kRemove, send);
        if (!err)
            m = Mac{};
        return err;
    }
    const uint32_t filter = newFilter(m.type, old.filter);
    const bool moved = memcmp(m.addr, old.addr, 6) != 0;
    const bool filterChanged = filter != m.filter;
    const bool ratesChanged = m.cck != old.cck || m.ofdm != old.ofdm;
    const bool edcaChanged = !sameEdca(m, old);
    const bool wasActive = m.active;
    int err = 0;
    if (moved)
        err = deactivate(s, old.id, channel, send);    // the address only changes under an inactive link
    if (err)
        return err;
    const Mac before = m;
    memcpy(m.addr, old.addr, 6);
    m.filter = filter;
    m.cck = old.cck;
    m.ofdm = old.ofdm;
    takeEdca(m, old);
    if (moved || filterChanged) {
        err = macCommand(m, old.id, kModify, send);
        if (err) {
            const bool active = m.active;
            m = before;
            m.active = active;
            return err;
        }
    }
    if (moved && wasActive)
        return activate(s, old.id, m.phy, channel, send);
    if ((ratesChanged || edcaChanged) && m.active) {   // an active link's command always carries its EDCA parameters
        err = linkCommand(s, old.id, kModify, true, ratesChanged ? IWX_MLD_MODIFY_RATES : 0, channel, send);
        if (err && edcaChanged) {
            m.edcaSet = before.edcaSet;
            memcpy(m.edca, before.edca, sizeof(m.edca));
        }
        return err;
    }
    return 0;
}

// BINDING: the listed MACs are active on the PHY context, AWDL's others leave it. The Wi-Fi station's own link
// (MAC 0) isn't handled here, so a binding that names it only says it shares the context.
template<class Send>
static int binding(State &s, uint32_t phy, uint32_t listed, const Channel &channel, Send &&send)
{
    for (unsigned id = kMacs - 1; id >= 1; --id) {
        if (!(listed & (1U << id)) && s.macs[id].active && s.macs[id].phy == phy) {
            const int err = deactivate(s, id, channel, send);
            if (err)
                return err;
        }
    }
    for (unsigned id = 1; id < kMacs; ++id) {
        if (!(listed & (1U << id)) || !s.macs[id].link || (s.macs[id].active && s.macs[id].phy == phy))
            continue;
        int err = deactivate(s, id, channel, send);
        if (!err)
            err = activate(s, id, phy, channel, send);
        if (err)
            return err;
    }
    return 0;
}

// Before a PHY context changes: lets its links go and says which ones, in `released`.
template<class Send>
static int phyRelease(State &s, uint32_t phy, const Channel &channel, uint32_t *released, Send &&send)
{
    *released = 0;
    for (unsigned id = kMacs - 1; id >= 1; --id) {
        if (!s.macs[id].active || s.macs[id].phy != phy)
            continue;
        const int err = deactivate(s, id, channel, send);
        if (err)
            return err;
        *released |= 1U << id;
    }
    return 0;
}

template<class Send>
static int phyRestore(State &s, uint32_t phy, const Channel &channel, uint32_t released, Send &&send)
{
    for (unsigned id = 1; id < kMacs; ++id) {
        if (!(released & (1U << id)) || !s.macs[id].link || s.macs[id].active)
            continue;
        if (s.macs[id].type == kMacTypeListener) {       // the old channel's band no longer says which rates answer
            s.macs[id].cck = channel.band5 ? 0 : 0x0f;
            s.macs[id].ofdm = 0x15;
        }
        const int err = activate(s, id, phy, channel, send);
        if (err)
            return err;
    }
    return 0;
}

template<class Send>
static int stationAdd(State &s, const OldStation &old, int bad, Send &&send)
{
    if (old.id == 0 || old.id >= kStations || old.mac == 0 || old.mac >= kMacs || !s.macs[old.mac].link)
        return bad;
    struct iwx_mld_sta_v1 cmd;
    memset(&cmd, 0, sizeof(cmd));
    iwx_mld_put32(&cmd.sta_id, old.id);
    iwx_mld_put32(&cmd.link_id, old.mac);
    if (old.peer) {
        memcpy(cmd.peer_mld, old.addr, 6);
        memcpy(cmd.peer_link, old.addr, 6);
        iwx_mld_put32(&cmd.type, kStaPeer);
        iwx_mld_put32(&cmd.mimo, old.twoStreams ? 1 : 0);
        iwx_mld_put32(&cmd.spacing, 6);                  // 8 us
        iwx_mld_put32(&cmd.max_size, 3);                 // 64 KiB A-MPDUs; left at 0 the firmware builds none
    } else {
        iwx_mld_put32(&cmd.type, kStaBcastMgmt);
        iwx_mld_put32(&cmd.mfp, old.mfp ? 1 : 0);
    }
    const int err = send(uint8_t(kMacGroup), uint8_t(kStaConfig), &cmd, uint16_t(sizeof(cmd)));
    if (!err) {
        s.staMac[old.id] = uint8_t(old.mac);
        s.staTids[old.id] = 0;
    }
    return err;
}

template<class Send>
static int receiveSessionRemove(State &s, unsigned station, unsigned tid, int bad, Send &&send)
{
    if (station >= kStations || tid > 15 || !s.staMac[station])
        return bad;
    if (!(s.staTids[station] & (1U << tid)))
        return 0;
    struct iwx_mld_rx_baid_cfg_cmd cmd = {};
    iwx_mld_put_le32(&cmd.action, IWX_MLD_BAID_REMOVE);
    iwx_mld_put_le32(&cmd.u.remove.sta_id_mask, 1U << station);
    iwx_mld_put_le32(&cmd.u.remove.tid, tid);
    const int err = send(uint8_t(kDataGroup), uint8_t(IWX_MLD_RX_BAID_CONFIG), &cmd, uint16_t(sizeof(cmd)));
    if (!err)
        s.staTids[station] = uint16_t(s.staTids[station] & ~(1U << tid));
    return err;
}

// The command that opens a receive session; the caller sends it, reads the BAID and calls receiveSessionAdded.
static inline bool receiveSessionBuild(const State &s, unsigned station, unsigned tid, uint16_t ssn, uint16_t window,
                                       struct iwx_mld_rx_baid_cfg_cmd *cmd)
{
    if (station >= kStations || tid > 15 || ssn > 0x0fff || !window || !s.staMac[station])
        return false;
    *cmd = iwx_mld_rx_baid_cfg_cmd{};
    iwx_mld_put_le32(&cmd->action, IWX_MLD_BAID_ADD);
    iwx_mld_put_le32(&cmd->u.alloc.sta_id_mask, 1U << station);
    cmd->u.alloc.tid = uint8_t(tid);
    iwx_mld_put_le16(&cmd->u.alloc.ssn, ssn);
    iwx_mld_put_le16(&cmd->u.alloc.win_size, window);
    return true;
}

static inline void receiveSessionAdded(State &s, unsigned station, unsigned tid, uint64_t nowUS)
{
    if (station < kStations && tid < 16) {
        s.staTids[station] = uint16_t(s.staTids[station] | (1U << tid));
        s.dataUS = nowUS;
    }
}

// The station's receive sessions, then its queues (the driver knows those), then the station, as Linux does.
template<class Queues, class Send>
static int stationRemove(State &s, unsigned station, int bad, Queues &&removeQueues, Send &&send)
{
    if (station == 0 || station >= kStations)
        return bad;
    if (!s.staMac[station])
        return 0;
    for (unsigned tid = 0; tid < 16; ++tid) {
        const int err = receiveSessionRemove(s, station, tid, bad, send);
        if (err)
            return err;
    }
    int err = removeQueues(station);
    if (err)
        return err;
    uint32_t id;
    iwx_mld_put32(&id, station);
    err = send(uint8_t(kMacGroup), uint8_t(kStaRemove), &id, uint16_t(sizeof(id)));
    if (!err)
        s.staMac[station] = 0;
    return err;
}

static inline bool wantBssid(const State &s, uint64_t nowUS)
{
    return s.anyReceiveSession() && nowUS - s.dataUS < kBssidHoldUS;
}

template<class Send>
static int setBssid(State &s, unsigned listener, bool on, const Channel &channel, Send &&send)
{
    if (listener >= kMacs || s.bssid == on)
        return 0;
    if (!s.macs[listener].active) {
        s.bssid = on;                                    // the next activation carries it
        return 0;
    }
    s.bssid = on;
    const int err = linkCommand(s, listener, kModify, true, IWX_MLD_MODIFY_RATES, channel, send);
    if (err)
        s.bssid = !on;
    return err;
}

} // namespace iwx_mld_awdl

#endif
