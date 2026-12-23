"""Run the driver's -itlawdlfakeranging code (#85) against host stubs.

The signal check decides whether an Apple Watch unlocks the Mac, so every way it must refuse is covered, along
with the session and lifetime rules. It tests the driver's logic, not macOS or a Watch.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "ForbiddenItlwm/AirportItlwmV2.cpp").read_text()
start = source.index("namespace AutoUnlockRanging {\nstruct RssiEntry")
end = source.index("} // namespace AutoUnlockRanging")
body = source[start:end] + "}\n"

program = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <strings.h>
#include <vector>
#define __MAC_26_0 260000
#define __IO80211_TARGET __MAC_26_0
#define AIRPORT_WCL
#define APPLE80211_M_AWDL_AVAILABILITY_WINDOW_START 41
typedef int IOReturn;
enum { kIOReturnSuccess = 0, kIOReturnUnsupported = 1, kIOReturnInvalid = 2, kIOReturnBadArgument = 3 };
struct IOLock { bool held; };
static int locks;
static IOLock *IOLockAlloc() { ++locks; return new IOLock{false}; }
static void IOLockFree(IOLock *l) { assert(!l->held); --locks; delete l; }
static void IOLockLock(IOLock *l) { assert(!l->held); l->held = true; }
static void IOLockUnlock(IOLock *l) { assert(l->held); l->held = false; }
struct OSObject { int refs = 1; virtual ~OSObject() {} void retain() { ++refs; } void release() { --refs; } };
struct IOService : OSObject {
    std::map<std::string, std::string> props;
    void setProperty(const char *k, const char *v) { props[k] = v; }
};
struct IOTimerEventSource : OSObject {
    typedef void (*Action)(OSObject *, IOTimerEventSource *);
    OSObject *owner; Action action; int due = 0; bool attached = false;
    static IOTimerEventSource *timerEventSource(OSObject *o, Action a) {
        auto t = new IOTimerEventSource; t->owner = o; t->action = a; return t;
    }
    void setTimeoutMS(int ms) { due = ms; }
    void cancelTimeout() { due = 0; }
};
static IOTimerEventSource *timer;
struct IO80211WorkQueue {
    int addEventSource(IOTimerEventSource *t) { timer = t; t->attached = true; return kIOReturnSuccess; }
    void removeEventSource(IOTimerEventSource *t) { assert(t->attached); t->attached = false; }
};
static IO80211WorkQueue queue;
static IO80211WorkQueue *_fWorkloop = &queue;
struct IO80211SkywalkInterface : OSObject {};
struct IO80211VirtualInterface : IO80211SkywalkInterface {};
struct Posted { unsigned message; std::vector<uint8_t> data; bool null; };
static std::vector<Posted> posted;
struct AirportItlwm : IOService {
    IO80211VirtualInterface awdl;
    IO80211VirtualInterface *awdlRangingInterface() { return &awdl; }
    void postMessage(IO80211SkywalkInterface *, unsigned m, void *p, unsigned long n, bool) {
        auto b = static_cast<uint8_t *>(p);
        posted.push_back({m, b ? std::vector<uint8_t>(b, b + n) : std::vector<uint8_t>(), !p});
    }
};
#define OSDynamicCast(T, x) dynamic_cast<T *>(x)
#define OSSafeReleaseNULL(x) do { if (x) (x)->release(); (x) = nullptr; } while (0)
static bool OSCompareAndSwapPtr(void *o, void *n, void *volatile *p) { if (*p != o) return false; *p = n; return true; }
static int ml_at_interrupt_context() { return 0; }
static uint64_t nowUS = 100000000;
static uint64_t itlAWDLUptimeUS() { return nowUS; }
static bool verified = true;
static bool itlAWDLBuildVerified() { return verified; }
static std::map<std::string, int> args;
static bool PE_parse_boot_argn(const char *n, void *v, int) {
    auto i = args.find(n); if (i == args.end()) return false; *static_cast<int *>(v) = i->second; return true;
}
''' + body + r'''
using namespace AutoUnlockRanging;
static const uint8_t watch[6] = {2, 1, 2, 3, 4, 5}, other[6] = {2, 9, 9, 9, 9, 9};
static void run() { while (timer && timer->due) { timer->due = 0; timer->action(timer->owner, timer); } }
static IOReturn authenticate(IOService *s, uint32_t role = 3, uint16_t keyLen = 64) {
    uint8_t d[0x1c8] = {}; memcpy(d + 4, &role, 4); memcpy(d + 0x22, watch, 6); memcpy(d + 0x70, &keyLen, 2);
    posted.clear(); auto r = handleAuthenticate(s, d); run(); return r;
}
// macOS gets a distance only from message 85 with a measurement in it.
static bool unlocked() {
    for (auto &p : posted) if (p.message == 85) { assert(posted.back().message == 85 && posted.back().null); return true; }
    return false;
}
static IOReturn session(IOService *s, uint32_t on) {
    uint8_t d[0x718] = {}; uint32_t need = 1; memcpy(d + 4, &on, 4); memcpy(d + 0x14, &need, 4); memcpy(d + 0x32, watch, 6);
    return handleStart(s, d);
}
static IOReturn enable(IOService *s, uint32_t on) {
    uint8_t d[0x710] = {}; memcpy(d + 4, &on, 4); return handleEnable(s, d);
}
int main() {
    uint8_t zero[0x718] = {};
    { AirportItlwm d; init(&d);   // without the flag: nothing is made and macOS is refused, as before
      assert(!enabled() && !locks && handleEnable(&d, zero) == kIOReturnUnsupported); cleanup(&d); }
    args["-itlawdlfakeranging"] = 1;
    { AirportItlwm d; init(&d); assert(enabled());
      verified = false; assert(!enabled() && authenticate(&d) == kIOReturnUnsupported && !unlocked()); verified = true;
      assert(authenticate(&d) == kIOReturnSuccess && !unlocked());               // never heard
      notePeerRssi(other, -30, 6); authenticate(&d); assert(!unlocked());        // only another device is near
      notePeerRssi(watch, -69, 6); authenticate(&d); assert(!unlocked());        // one below the limit
      notePeerRssi(watch, -68, 6); authenticate(&d); assert(unlocked());         // on the limit
      auto &m = posted[posted.size() - 2];
      assert(m.data.size() == 0x1c0 && !memcmp(m.data.data() + 0x1a, watch, 6));
      notePeerRssi(watch, -80, 6); authenticate(&d); assert(!unlocked());        // walked away: the newest one counts
      notePeerRssi(watch, 0, 6); notePeerRssi(watch, 5, 6); authenticate(&d); assert(!unlocked());   // not a reading
      notePeerRssi(watch, -40, 6); nowUS += 20000001; authenticate(&d); assert(!unlocked());         // too old
      for (int i = 0; i < 40; ++i) { uint8_t a[6] = {2, 7, 7, 7, 7, uint8_t(i)}; ++nowUS; notePeerRssi(a, -30, 6); }
      authenticate(&d); assert(!unlocked());                                     // a full table keeps nothing of it
      notePeerRssi(watch, -40, 6);
      assert(authenticate(&d, 3, 0) == kIOReturnInvalid && !unlocked());         // no key
      authenticate(&d, 4); assert(!unlocked());                                  // the other role
      // Sessions, as Apple's driver keeps them.
      assert(enable(&d, 1) == 0 && session(&d, 1) == 0 && session(&d, 1) == kIOReturnBadArgument);
      assert(session(&d, 0) == 0 && session(&d, 0) == kIOReturnBadArgument);
      assert(session(&d, 1) == 0 && enable(&d, 0) == 0 && enable(&d, 1) == 0);
      assert(session(&d, 1) == 0);                                               // disabling ended the open one
      { AirportItlwm second; init(&second); stop(&second); cleanup(&second); }   // a losing probe instance
      assert(enabled() && locks == 1); authenticate(&d); assert(unlocked());
      uint8_t a[0x1c8] = {}; uint32_t role = 3; uint16_t n = 64; memcpy(a + 4, &role, 4); memcpy(a + 0x22, watch, 6); memcpy(a + 0x70, &n, 2);
      posted.clear(); handleAuthenticate(&d, a); auto pending = timer; stop(&d);
      assert(!pending->attached && !pending->due && !enabled()); pending->action(&d, pending); assert(posted.empty());
      cleanup(&d); assert(!locks && d.refs == 1); cleanup(&d); }
    timer = nullptr; args["itlrange_min_rssi"] = -120;                           // the documented way to turn it off
    { AirportItlwm d; init(&d); authenticate(&d); assert(unlocked()); cleanup(&d); assert(!locks); }
    timer = nullptr; args["itlrange_min_rssi"] = 40;                             // clamped to -20, not to "always"
    { AirportItlwm d; init(&d); notePeerRssi(watch, -21, 6); authenticate(&d); assert(!unlocked()); cleanup(&d); }
    puts("auto unlock ranging: gate, sessions and lifetime OK");
}
'''
with tempfile.TemporaryDirectory(prefix="forbidden-ranging-") as directory:
    src, out = Path(directory) / "test.cpp", Path(directory) / "test"
    src.write_text(program)
    subprocess.run(["xcrun", "clang++", "-std=c++14", "-Wno-unused-function", "-fsanitize=address,undefined",
                    str(src), "-o", str(out)], check=True)
    subprocess.run([str(out)], check=True, env={"ASAN_OPTIONS": "detect_leaks=0"})
