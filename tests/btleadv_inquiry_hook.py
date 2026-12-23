#!/usr/bin/env python3
"""The Create Connection hold in BTLEAdvFixup/kern_start.cpp, run as it is in the source.

Takes endInquiryBeforeConnect() and rewriteCompletion()'s inquiry block out of kern_start.cpp and compiles them
with a simulated USB layer and controller, then checks where patched_device_request calls them.
"""
import subprocess
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
src = (root / "BTLEAdvFixup/kern_start.cpp").read_text()


def braces(text: str, start: int) -> str:
    depth = 0
    for i in range(text.index("{", start), len(text)):
        depth += {"{": 1, "}": -1}.get(text[i], 0)
        if depth == 0:
            return text[start:i + 1]
    raise RuntimeError("unbalanced")


def function(signature: str) -> str:
    pos = 0
    while True:
        start = src.index(signature, pos)
        if src.index("{", start) < src.index(";", start):
            return braces(src, start)
        pos = start + 1


hold = function("static void endInquiryBeforeConnect(")
completion = function("static void rewriteCompletion(")
block = braces(completion, completion.index("if (held && bytesTransferred >= 3) {"))
request = function("static IOReturn patched_device_request(")
pipe = function("static IOReturn patched_pipe_io(")

harness = r'''
#include <BTLEAdvInquiry.hpp>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include <algorithm>
using std::min;
typedef int IOReturn;
static const IOReturn kIOReturnSuccess = 0;
struct IOService {};
namespace StandardUSB { struct DeviceRequest {}; }
static int locked = 0;
struct IOSimpleLock {} lockObject, *lengthLock = &lockObject;
static void IOSimpleLockLock(IOSimpleLock *) { assert(!locked); locked = 1; }
static void IOSimpleLockUnlock(IOSimpleLock *) { assert(locked); locked = 0; }
static std::map<std::string, uint32_t> notes;
static void noteHook(const char *key, uint32_t value) { assert(!locked); notes[key] = value; }
static uint32_t bumpCounter(uint32_t &c) { return ++c; }
static uint64_t now = 7000000000ULL;
static uint64_t nowNanoseconds() { return now; }
static BTLEAdv::InquiryState inquiryState {};
static uint32_t inquiryHolds {}, inquiryCancels {}, inquiryTimeouts {}, extraFailures {};

struct IOMemoryDescriptor {
    std::vector<uint8_t> d;
    size_t readBytes(size_t o, void *p, size_t n) { assert(!locked && o + n <= d.size()); memcpy(p, &d[o], n); return n; }
    size_t writeBytes(size_t o, const void *p, size_t n) { assert(!locked && o + n <= d.size()); memcpy(&d[o], p, n); return n; }
};
// One interrupt read, as rewriteCompletion sees it.
static std::vector<uint8_t> complete(std::vector<uint8_t> event, bool held = true) {
    IOMemoryDescriptor storage {event}, *buffer = &storage;
    storage.d.resize(64);
    uint32_t bytesTransferred = uint32_t(event.size());
    (void)buffer;
    BLOCK
    storage.d.resize(bytesTransferred);
    return storage.d;
}

static bool searching = false, usbFails = false, readOpen = true;
static int cancelTakesMS = 2, cancelLeft = -1, slept = 0;
static std::vector<std::vector<uint8_t>> toMac;
static void IOSleep(unsigned ms) {
    assert(!locked && ms == 1);
    ++slept; now += 1000000ULL;
    if (cancelLeft > 0 && --cancelLeft == 0) {
        searching = false;
        if (readOpen) toMac.push_back(complete({0x0e, 4, 2, 0x02, 0x04, 0}));
    }
}
static IOReturn sendExtra(void *, IOService *, const StandardUSB::DeviceRequest &, const uint8_t *bytes, size_t size, uint32_t) {
    assert(!locked && size == 3 && bytes[0] == 0x02 && bytes[1] == 0x04 && bytes[2] == 0);
    if (usbFails) return 5;
    cancelLeft = cancelTakesMS;
    return kIOReturnSuccess;
}
HOLD

static void connect() { slept = 0; toMac.clear(); notes.clear(); endInquiryBeforeConnect(nullptr, nullptr, StandardUSB::DeviceRequest {}, 0); }
static void search() { inquiryState = {}; BTLEAdv::onInquiryCommand(inquiryState, BTLEAdv::kOpInquiry, now); searching = true; cancelLeft = -1; }
int main() {
    typedef std::vector<uint8_t> E;
    // No search: no wait, nothing published.
    connect();
    assert(!slept && notes.empty());
    // Connect during a search: ended first, macOS told that it ended.
    search(); connect();
    assert(!searching && slept == 2 && toMac.size() == 1 && toMac[0] == (E {1, 1, 0}));
    assert(notes["BTLEAdvInquiryHolds"] == 1 && notes["BTLEAdvInquiryCancels"] == 1 && !notes.count("BTLEAdvInquiryTimeouts"));
    // macOS's own cancel after it, refused by the controller because nothing runs any more: answered with success.
    BTLEAdv::onInquiryCommand(inquiryState, BTLEAdv::kOpInquiryCancel, now);
    assert(complete({0x0e, 4, 2, 0x02, 0x04, 0x0c}) == (E {0x0e, 4, 2, 0x02, 0x04, 0}));
    // macOS's cancel is out but unanswered: only waited for.
    search();
    BTLEAdv::onInquiryCommand(inquiryState, BTLEAdv::kOpInquiryCancel, now); cancelLeft = 3;
    connect();
    assert(!searching && slept == 3 && toMac.size() == 1 && toMac[0] == (E {0x0e, 4, 2, 0x02, 0x04, 0}));
    assert(notes["BTLEAdvInquiryHolds"] == 2 && !notes.count("BTLEAdvInquiryCancels"));
    // The answer isn't seen in time: the wait ends, after the search has, and the late answer is still turned.
    search(); readOpen = false; connect();
    assert(!searching && slept == int(BTLEAdv::kInquiryWaitMS) && notes["BTLEAdvInquiryTimeouts"] == 1);
    assert(complete({0x0e, 4, 2, 0x02, 0x04, 0}) == (E {1, 1, 0}));
    readOpen = true;
    // USB refuses the added cancel: the connect isn't held up.
    search(); usbFails = true; connect();
    assert(!slept && notes["BTLEAdvExtraFailures"] == 1 && inquiryState.running && !inquiryState.ours);
    // Everything else passes unchanged, whatever its length, and so does a read this call has no hold on.
    for (E e : {E {1, 1, 0}, E {0x3e, 4, 2, 2, 4, 0x0c}, E {0x0e, 4, 2, 5, 4, 0x0c}, E {0x0e, 1}, E {0x0e, 4, 2, 2, 4}, E {0x0f, 4, 0, 1, 1, 4, 9, 9}})
        assert(complete(e) == e);
    search(); BTLEAdv::onConnect(inquiryState, now);
    assert(complete({0x0e, 4, 2, 0x02, 0x04, 0}, false) == (E {0x0e, 4, 2, 0x02, 0x04, 0}) && inquiryState.ours == 1);
    puts("btleadv inquiry hook: ok");
}
'''
with tempfile.TemporaryDirectory() as tmp:
    cpp = Path(tmp) / "inquiry_hook.cpp"
    cpp.write_text(harness.replace("BLOCK", block).replace("HOLD", hold))
    exe = Path(tmp) / "inquiry_hook"
    subprocess.run(["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-Wno-unused-const-variable",
                    "-fsanitize=address,undefined", "-I" + str(root / "BTLEAdvFixup"), str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)

# The state is changed before the command goes out, since its answer can arrive before the call returns.
forward = request.index("const IOReturn result = FunctionCast(patched_device_request, orig_device_request)")
for before in ("onInquiryCommand(inquiryState", "endInquiryBeforeConnect(that", "inquiryState = BTLEAdv::InquiryState{};"):
    assert 0 <= request.index(before) < forward, before
assert request.index("onInquiryCommandFailed(inquiryState") > forward
# Every read that can carry these events is wrapped, with or without the scanning patch.
assert "if (bufferLength >= BTLEAdv::kDataLengthEventLength)\n            wrap = true;\n        if (wrap)" in pipe
# Advertising reports, most of what arrives, are told apart before the lock is taken.
assert block.index("inquiryEventKind(event[0])") < block.index("IOSimpleLockLock(lengthLock)")
