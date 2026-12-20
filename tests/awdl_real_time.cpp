#include <AWDLRealTime.hpp>
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace ItlAWDL;
static const uint8_t P[6] = {6, 1, 1, 1, 1, 1}, Q[6] = {6, 2, 2, 2, 2, 2}, none[6] = {};
static bool parse(const uint8_t *peer, const char *service, uint32_t active, TrafficRegistration *r, int length = -1)
{
    uint8_t request[kTrafficRegistrationLength] = {};
    memcpy(request + 4, peer, 6);
    const uint32_t n = length < 0 ? uint32_t(strlen(service)) : uint32_t(length);
    memcpy(request + 0xc, &n, 4);
    memcpy(request + 0x10, service, strlen(service));
    memcpy(request + 0xa8, &active, 4);
    return parseTrafficRegistration(request, r);
}
int main()
{
    TrafficRegistration r;
    for (unsigned i = 0; i < kRealTimeServiceCount; ++i) {
        assert(kRealTimeServices[i].length == strlen(kRealTimeServices[i].name));
        assert(parse(P, kRealTimeServices[i].name, 1, &r) && r.service == i + 1 && r.active && !memcmp(r.peer, P, 6));
    }
    // a length that counts the terminator; names that only begin alike; other services; a bad length
    assert(parse(P, "sidecar", 0, &r, 8) && r.service == 1 && !r.active);
    assert(parse(P, "airplay-connectivity-check", 1, &r) && !r.service);
    assert(parse(P, "side", 1, &r) && !r.service);
    assert(parse(P, "", 1, &r) && !r.service);
    assert(parse(P, "ensemble", 0x100, &r) && r.active);   // any nonzero value
    assert(!parse(P, "sidecar", 1, &r, 0x81));
    assert(!parseTrafficRegistration(nullptr, &r));

    RealTimePeers t = {};
    auto set = [&](const uint8_t *peer, const char *service, bool on) {
        assert(parse(peer, service, on, &r));
        return t.apply(r);
    };
    assert(!t.contains(P) && !t.contains(none));
    assert(set(P, "ensemble", true) && !set(P, "ensemble", true) && t.contains(P) && !t.contains(Q) && t.count() == 1);
    // two services for one peer: it stays until both end
    assert(set(P, "sidecar", true) && set(P, "ensemble", false) && t.contains(P));
    assert(set(P, "sidecar", false) && !t.contains(P) && !set(P, "sidecar", false));
    // a group starts under its kind's name and ends as "ensemble" (Continuity Camera on 26.7.1 did this)
    assert(set(P, "RemoteCamera", true) && t.contains(P) && set(P, "ensemble", false) && !t.contains(P));
    assert(set(P, "ContinuityRealTimeGroup", true) && !set(P, "RemoteScreen", true) && t.count() == 1);
    assert(set(Q, "RemoteCamera", true) && set(P, "ensemble", false) && !t.contains(P) && t.contains(Q));
    assert(set(Q, "sidecar", true) && set(Q, "ensemble", false) && t.contains(Q) && set(Q, "sidecar", false) && !t.count());
    // a start without an address isn't kept; an end without one ends that service for everyone
    assert(!set(none, "ensemble", true) && !t.count());
    assert(set(P, "ensemble", true) && set(Q, "ensemble", true) && set(Q, "rtmode", true));
    assert(set(none, "ensemble", false) && !t.contains(P) && t.contains(Q) && t.count() == 1);
    assert(!set(P, "wifid-assisted-discovery", true));
    t.clear();
    assert(!t.count());
    // a full table refuses more and keeps what it has
    for (uint8_t i = 0; i < RealTimePeers::capacity; ++i) {
        const uint8_t a[6] = {2, 0, 0, 0, 0, uint8_t(i + 1)};
        assert(set(a, "ensemble", true));
    }
    assert(!set(P, "ensemble", true) && t.count() == RealTimePeers::capacity);

    uint8_t f[14 + 40] = {};
    f[12] = 0x86; f[13] = 0xdd;
    auto tc = [&](uint8_t c) { f[14] = uint8_t(0x60 | c >> 4); f[15] = uint8_t(c << 4); return realTimeFrame(f, sizeof(f), false); };
    assert(tc(0xc0) && tc(0xb8) && tc(0xa0) && tc(0x80) && tc(0xe0));       // control, voice, video
    assert(!tc(0x00) && !tc(0x20) && !tc(0x48) && !tc(0x60) && !tc(0x02)); // best effort, background, ECN bits
    tc(0);
    assert(realTimeFrame(f, sizeof(f), true));
    tc(0xc0);
    assert(!realTimeFrame(f, sizeof(f) - 1, false));
    f[13] = 0; assert(!realTimeFrame(f, sizeof(f), false));                  // not IPv6
    puts("real-time peers and packets: passed");
}
