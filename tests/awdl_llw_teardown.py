#!/usr/bin/env python3
"""Regression test for ItlLLWInterface teardown serialization and property throttling.

Extracts the real production methods from ForbiddenItlwm/AirportItlwmV2.cpp and runs them
under ASan/UBSan to verify:
- destroyCompanionLLW detaches companionLLW inside queueWorkLoop->runAction before stop/release
- ItlLLWInterface::releaseNetworkResources disables packetQueues[0] and drains inside runAction
- deliverDataFrame throttles ItlwmLLWRxLastError with rxQueueFail
- acceptTransmit does not spam setProperty when txAccepted is 0 or unchanged
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
src = (root / "ForbiddenItlwm/AirportItlwmV2.cpp").read_text()

def extract(sig: str) -> str:
    start = src.index(sig)
    depth = 0
    for i in range(start, len(src)):
        if src[i] == "{":
            depth += 1
        elif src[i] == "}":
            depth -= 1
            if depth == 0:
                return src[start:i + 1]
    raise RuntimeError(f"failed to extract {sig}")

bodies = "\n\n".join([
    extract("bool ItlLLWInterface::deliverDataFrame("),
    extract("UInt32 ItlLLWInterface::acceptTransmit("),
    extract("void ItlLLWInterface::releaseNetworkResources()"),
    extract("void ItlAWDLInterface::destroyCompanionLLW()"),
    extract("IOReturn ItlAWDLInterface::setMacAddress("),
])

# Also verify setCOMPANION_SKYWALK_IF_CREATE publishes companionLLW inside queueWorkLoop->runAction.
create_body = extract("IOReturn ItlAWDLInterface::setCOMPANION_SKYWALK_IF_CREATE(")
assert "self->companionLLW = static_cast<ItlLLWInterface *>(arg);" in create_body

harness = f'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <AWDLDataFrame.hpp>

using IOReturn = int;
using UInt32 = uint32_t;
static constexpr IOReturn kIOReturnSuccess = 0;
static constexpr IOReturn kIOReturnNoResources = -1;
static constexpr IOReturn kIOReturnNoMemory = -2;
struct ether_addr {{ uint8_t octet[6]; }};
struct IOLock {{ bool held = false; }};
static void IOLockLock(IOLock *l) {{ l->held = true; }}
static void IOLockUnlock(IOLock *l) {{ l->held = false; }}

struct OSObject {{}};
struct IOService : OSObject {{}};
struct IOSkywalkPacket {{}};
struct IOSkywalkPacketBufferPool : OSObject {{
    unsigned releases = 0;
    void release() {{ ++releases; }}
}};
struct IOEventSource : OSObject {{
    unsigned disables = 0;
    unsigned disablesInGate = 0;
    unsigned releases = 0;
    bool *gateFlag = nullptr;
    void disable() {{
        ++disables;
        if (gateFlag && *gateFlag) ++disablesInGate;
    }}
    void release() {{ ++releases; }}
}};
struct IOWorkLoop : OSObject {{
    bool gate = false;
    unsigned runActions = 0;
    unsigned removes = 0;
    unsigned releases = 0;
    bool inGate() const {{ return gate; }}
    using Action = IOReturn (*)(OSObject *, void *, void *, void *, void *);
    IOReturn runAction(Action fn, OSObject *target, void *a0 = nullptr, void *a1 = nullptr,
                       void *a2 = nullptr, void *a3 = nullptr) {{
        ++runActions;
        const bool prev = gate;
        gate = true;
        const IOReturn r = fn(target, a0, a1, a2, a3);
        gate = prev;
        return r;
    }}
    void removeEventSource(IOEventSource *) {{ ++removes; }}
    void release() {{ ++releases; }}
}};

template <typename T>
static void OSSafeReleaseNULL(T *&p) {{
    if (p) {{ p->release(); p = nullptr; }}
}}

static volatile uint32_t itlAWDLLlwActive = 1;
static std::vector<std::string> events;
static unsigned rxEnqueueCalls = 0;
static IOReturn mockRxEnqueueReturn = kIOReturnNoResources;
static bool mockEnqueueTxOk = false;

struct ItlSkywalkPacketView {{
    uint8_t buf[256]{{}};
    unsigned len = 0;
    IOReturn prepareWithQueue(IOEventSource *, int, int) {{ return kIOReturnSuccess; }}
    unsigned getPacketBufferCount() {{ return 1; }}
    IOReturn setDataLength(unsigned n) {{ len = n; return kIOReturnSuccess; }}
    unsigned getDataLength() {{ return len; }}
    void *getDataVirtualAddress() {{ return buf; }}
    void completeWithQueue(IOEventSource *, int, int) {{}}
}};
struct ItlSkywalkPoolView {{
    ItlSkywalkPacketView pkt;
    IOReturn allocatePacket(int, ItlSkywalkPacketView **out, int) {{ *out = &pkt; return kIOReturnSuccess; }}
    void deallocatePacket(ItlSkywalkPacketView *) {{}}
}};

static IOReturn itlPacketSetHeadroom(ItlSkywalkPacketView *, int) {{ return kIOReturnSuccess; }}
static IOReturn itlPacketSetLinkHeaderLength(ItlSkywalkPacketView *, int) {{ return kIOReturnSuccess; }}
static IOReturn itlRxEnqueue(IOEventSource *, ItlSkywalkPacketView **, int, int) {{
    ++rxEnqueueCalls;
    return mockRxEnqueueReturn;
}}
static unsigned itlPacketGetTrafficClass(ItlSkywalkPacketView *) {{ return 7; }}
static const uint8_t *itlPacketFrame(ItlSkywalkPacketView *p, UInt32 *len) {{
    static const uint8_t dummy[32]{{}};
    *len = 32;
    return p ? dummy : nullptr;
}}

struct ItlAWDLInterface;
struct ItlLLWInterface;
static void itlVirtualSetCompanionLLW(ItlAWDLInterface *, ItlLLWInterface *) {{
    events.push_back("setCompanionNull");
}}

struct ItlLLWInterface : OSObject {{
    ItlAWDLInterface *parentAWDL = nullptr;
    IOWorkLoop *queueWorkLoop = nullptr;
    IOSkywalkPacketBufferPool *txPool = nullptr;
    IOSkywalkPacketBufferPool *rxPool = nullptr;
    IOEventSource *packetQueues[4]{{}};
    UInt32 addedQueues = 0;
    bool nativeStarted = false;
    bool registrationAttempted = false;
    bool dataTransmitEnabled = false;
    static constexpr unsigned transmitDoneCapacity = 256;
    IOSkywalkPacket *transmitDone[transmitDoneCapacity]{{}};
    unsigned transmitDoneCount = 0;
    uint32_t rxDelivered = 0, rxAllocFail = 0, rxPrepFail = 0, rxQueueFail = 0;
    uint32_t txOffered = 0, txAccepted = 0, txDropped = 0;
    unsigned drainCalls = 0, drainInGate = 0;
    unsigned setPropCalls = 0, lastErrProps = 0, txProps = 0;
    unsigned macUpdates = 0, macUpdatesInGate = 0;
    IOService provider;

    void updateMacAddress(const ether_addr &) {{
        ++macUpdates;
        if (queueWorkLoop && queueWorkLoop->inGate()) ++macUpdatesInGate;
    }}

    IOService *getProvider() {{ return &provider; }}
    void stop(IOService *) {{ events.push_back("llwStop"); }}
    void detach(IOService *) {{ events.push_back("llwDetach"); }}
    void release() {{ events.push_back("llwRelease"); }}
    void deregisterEthernetInterface(int) {{ events.push_back("llwDeregister"); }}
    void drainTransmitDone() {{
        ++drainCalls;
        if (queueWorkLoop && queueWorkLoop->inGate()) ++drainInGate;
        transmitDoneCount = 0;
    }}
    void setProperty(const char *k, uint32_t, unsigned) {{
        ++setPropCalls;
        if (strcmp(k, "ItlwmLLWRxLastError") == 0) ++lastErrProps;
        if (strcmp(k, "ItlwmLLWTxOffered") == 0) ++txProps;
    }}
    bool deliverDataFrame(const ItlAWDL::DataFrameView &view);
    UInt32 acceptTransmit(IOSkywalkPacket *const *packets, UInt32 count);
    void releaseNetworkResources();
}};

struct ItlAWDLInterface : OSObject {{
    IOWorkLoop *queueWorkLoop = nullptr;
    ItlLLWInterface *companionLLW = nullptr;
    IOLock cfgLock;
    uint8_t localFrameAddress[6]{{}};
    uint32_t addressSetCalls = 0;
    IOLock *ensureConfigurationLock() {{ return &cfgLock; }}
    bool enqueueLowLatencyTransmit(const uint8_t *, size_t, uint8_t packetClass) {{
        assert(packetClass == 3);   // macOS's class for the packet, cut to its two bits
        return mockEnqueueTxOk;
    }}
    void setProperty(const char *, bool) {{ events.push_back("awdlSetActiveFalse"); }}
    void setProperty(const char *, uint32_t, unsigned) {{}}
    void destroyCompanionLLW();
    IOReturn setMacAddress(ether_addr &address);
}};

{bodies}

int main() {{
    IOWorkLoop wl;
    IOEventSource qs[4];
    for (auto &q : qs) q.gateFlag = &wl.gate;
    ItlSkywalkPoolView rxPoolView;
    IOSkywalkPacketBufferPool txPool;

    // 1. setMacAddress updates companionLLW strictly inside queueWorkLoop->runAction.
    ItlLLWInterface llw;
    ItlAWDLInterface awdl;
    llw.queueWorkLoop = &wl;
    awdl.queueWorkLoop = &wl;
    awdl.companionLLW = &llw;
    ether_addr newMac{{{{0x02, 0x11, 0x22, 0x33, 0x44, 0x55}}}};
    assert(awdl.setMacAddress(newMac) == kIOReturnSuccess);
    assert(llw.macUpdates == 1 && llw.macUpdatesInGate == 1 && wl.runActions == 1);

    // 1b. destroyCompanionLLW clears companionLLW inside queueWorkLoop before stop/detach/release.
    wl.runActions = 0;
    events.clear();
    awdl.destroyCompanionLLW();
    assert(awdl.companionLLW == nullptr);
    assert(itlAWDLLlwActive == 0);
    assert(wl.runActions == 1);
    assert(events.size() == 5);
    assert(events[0] == "setCompanionNull" && events[1] == "llwStop" &&
           events[2] == "llwDetach" && events[3] == "llwRelease" && events[4] == "awdlSetActiveFalse");
    // setMacAddress after destroyCompanionLLW does not touch freed llw.
    assert(awdl.setMacAddress(newMac) == kIOReturnSuccess);
    assert(llw.macUpdates == 1);

    // 2. ItlLLWInterface::releaseNetworkResources disables packetQueues[0] and drains inside runAction.
    llw.queueWorkLoop = &wl;
    llw.addedQueues = 4;
    for (int i = 0; i < 4; ++i) llw.packetQueues[i] = &qs[i];
    llw.txPool = &txPool;
    llw.rxPool = reinterpret_cast<IOSkywalkPacketBufferPool *>(&rxPoolView);
    llw.nativeStarted = true;
    llw.dataTransmitEnabled = true;
    llw.registrationAttempted = true;
    wl.runActions = 0;
    llw.releaseNetworkResources();
    assert(wl.runActions == 1);
    assert(qs[0].disablesInGate == 1);
    assert(llw.drainCalls == 1 && llw.drainInGate == 1);
    assert(!llw.nativeStarted && !llw.dataTransmitEnabled && llw.addedQueues == 0 && llw.queueWorkLoop == nullptr);

    // 3. deliverDataFrame throttles ItlwmLLWRxLastError along with rxQueueFail.
    ItlLLWInterface llw2;
    wl.gate = true;
    llw2.nativeStarted = true;
    llw2.queueWorkLoop = &wl;
    llw2.addedQueues = 4;
    for (int i = 0; i < 4; ++i) llw2.packetQueues[i] = &qs[i];
    llw2.rxPool = reinterpret_cast<IOSkywalkPacketBufferPool *>(&rxPoolView);
    uint8_t ip[40]{{}};
    ip[0] = 0x60;
    const uint8_t mac[6] = {{0x02, 0x00, 0x00, 0x00, 0x00, 0x01}};
    ItlAWDL::DataFrameView view{{}};
    view.source = mac;
    view.destination = mac;
    view.ip.bytes = ip;
    view.ip.length = sizeof(ip);
    view.ip.lowLatency = true;
    mockRxEnqueueReturn = kIOReturnNoResources;
    for (int i = 0; i < 16; ++i)
        assert(!llw2.deliverDataFrame(view));
    // Published on fail #1 and #16 only (2 times, not 16).
    assert(llw2.rxQueueFail == 16 && llw2.lastErrProps == 2);

    // 4. acceptTransmit does not spam setProperty when txAccepted stays 0 (all dropped).
    IOSkywalkPacket pkt;
    IOSkywalkPacket *pkts[1] = {{&pkt}};
    llw2.parentAWDL = &awdl;
    mockEnqueueTxOk = false;
    for (int i = 0; i < 10; ++i) {{
        llw2.transmitDoneCount = 0;
        llw2.acceptTransmit(pkts, 1);
    }}
    assert(llw2.txAccepted == 0 && llw2.txDropped == 10 && llw2.txProps == 0);
    // Once one packet is accepted, it publishes once (at txAccepted == 1), then not on subsequent drops.
    mockEnqueueTxOk = true;
    llw2.transmitDoneCount = 0;
    llw2.acceptTransmit(pkts, 1);
    assert(llw2.txAccepted == 1 && llw2.txProps == 1);
    mockEnqueueTxOk = false;
    llw2.transmitDoneCount = 0;
    llw2.acceptTransmit(pkts, 1);
    assert(llw2.txAccepted == 1 && llw2.txProps == 1);

    std::puts("awdl_llw_teardown: workloop serialization and property throttling passed (host mocks only)");
    return 0;
}}
'''

with tempfile.TemporaryDirectory(prefix="forbidden-llw-teardown-") as d:
    cpp = Path(d) / "test.cpp"
    exe = Path(d) / "test"
    cpp.write_text(harness)
    subprocess.run([
        "xcrun", "clang++", "-std=c++14", "-fsanitize=address,undefined",
        "-I" + str(root / "include"), str(cpp), "-o", str(exe),
    ], check=True)
    subprocess.run([str(exe)], check=True)
