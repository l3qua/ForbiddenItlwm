// Create Connection while a Bluetooth search (HCI Inquiry) runs, kept free of kernel types for host tests.
//
// When a device is clicked in Bluetooth settings, bluetoothd stops its search and connects at the same moment, from
// two threads, without waiting for the stop. The Intel controller refuses a Create Connection that reaches it before
// the Inquiry Cancel has been answered (Connection Complete with status 0x0c), so the click fails about half the time.
// Recorded on an AX211: 3 of 3 connects sent ahead of the cancel were refused, 1 of 4 sent after it but before its
// answer, and none sent after the answer. The cancel is answered within 1 to 3 ms.
//
// So the connect waits until the search has really ended. If bluetoothd's cancel isn't out yet it can't be waited for
// (it may be queued behind this very connect), so an Inquiry Cancel is sent for it, as Linux does. Its answer reaches
// bluetoothd as Inquiry Complete, which is what a controller sends when a search ends. bluetoothd's own cancel then
// finds no search and would be refused, and is answered with success, since the search is over as it asked.
#pragma once
#include <stdint.h>
#include <stddef.h>
namespace BTLEAdv {
enum : uint16_t { kOpInquiry = 0x0401, kOpInquiryCancel = 0x0402, kOpCreateConnection = 0x0405 };
enum : uint8_t { kEvtInquiryComplete = 0x01, kEvtCmdComplete = 0x0e, kEvtCmdStatus = 0x0f, kHciDisallowed = 0x0c };
static const uint8_t kInquiryCancel[3] = {0x02, 0x04, 0x00};
// How long a connect waits for the answer. The driver may not see it in time: bluetoothd keeps one event read open and
// opens the next only after handling the last event, which can need a lock the waiting thread holds. The cancel has
// taken effect in the controller long before this, so the connect can go out then too.
static constexpr uint32_t kInquiryWaitMS = 50;
// A cancel without an answer is forgotten after this, so a lost answer can't be mistaken for a later one.
static constexpr uint64_t kInquiryCancelExpiryNs = 1000000000ULL;

struct InquiryState {
    bool running;           // Inquiry sent, no cancel sent after it, and it hasn't ended by itself
    bool endedForThem;      // ended by the added cancel; bluetoothd's own one may still come
    uint8_t theirs, ours;   // Inquiry Cancels without an answer yet
    uint64_t cancelNs;      // when the last one went out
};

enum class ConnectStep { Send, Wait, CancelFirst };

// Whether an event can matter to this. Cheap, so most events (advertising reports) need no lock.
inline bool inquiryEventKind(uint8_t kind) {
    return kind == kEvtInquiryComplete || kind == kEvtCmdComplete || kind == kEvtCmdStatus;
}
inline bool inquiryActive(const InquiryState &s) { return s.running || s.theirs || s.ours; }
inline void expireCancels(InquiryState &s, uint64_t nowNs) {
    if ((s.theirs || s.ours) && nowNs - s.cancelNs > kInquiryCancelExpiryNs)
        s.theirs = s.ours = 0;
}

// Before one of bluetoothd's commands goes out; onInquiryCommandFailed takes it back when USB refused it.
inline void onInquiryCommand(InquiryState &s, uint16_t op, uint64_t nowNs) {
    expireCancels(s, nowNs);
    if (op == kOpInquiry) {
        s.running = true;
        s.endedForThem = false;
    } else if (op == kOpInquiryCancel) {
        s.running = false;
        if (s.theirs < 0xff)
            ++s.theirs;
        s.cancelNs = nowNs;
    }
}
inline void onInquiryCommandFailed(InquiryState &s, uint16_t op) {
    if (op == kOpInquiry) {
        s.running = false;
    } else if (op == kOpInquiryCancel) {
        s.running = true;       // it may still run: the next connect then ends it
        if (s.theirs)
            --s.theirs;
    }
}

// Before a Create Connection. CancelFirst: the caller sends kInquiryCancel, then waits like Wait.
inline ConnectStep onConnect(InquiryState &s, uint64_t nowNs) {
    expireCancels(s, nowNs);
    if (!s.running)
        return s.theirs || s.ours ? ConnectStep::Wait : ConnectStep::Send;
    s.running = false;
    if (s.ours < 0xff)
        ++s.ours;
    s.cancelNs = nowNs;
    return ConnectStep::CancelFirst;
}
inline void onOwnCancelFailed(InquiryState &s) {
    s.running = true;
    if (s.ours)
        --s.ours;
}
inline bool cancelsAnswered(const InquiryState &s) { return !s.theirs && !s.ours; }

// Every event from the controller, in order. Returns true when event was changed; *length is then its new length.
inline bool onInquiryEvent(InquiryState &s, uint8_t *event, size_t *length, uint64_t nowNs) {
    if (!event || !length || *length < 3)
        return false;
    if (event[0] == kEvtInquiryComplete) {
        s.running = false;
        return false;
    }
    if (*length < 6)
        return false;
    if (event[0] == kEvtCmdStatus) {
        if (event[2] && uint16_t(event[4] | event[5] << 8) == kOpInquiry)
            s.running = false;
        return false;
    }
    if (event[0] != kEvtCmdComplete || uint16_t(event[3] | event[4] << 8) != kOpInquiryCancel)
        return false;
    expireCancels(s, nowNs);
    if (s.ours) {
        // The first answer counts as the added cancel's, whichever of the two reached the controller first.
        --s.ours;
        s.endedForThem = true;
        event[0] = kEvtInquiryComplete;
        event[1] = 1;
        event[2] = 0;
        *length = 3;
        return true;
    }
    if (s.theirs)
        --s.theirs;
    const bool ended = s.endedForThem;
    s.endedForThem = false;
    if (event[5] == kHciDisallowed && ended) {
        event[5] = 0;
        return true;
    }
    return false;
}
}
