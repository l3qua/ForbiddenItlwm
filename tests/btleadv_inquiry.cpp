// BTLEAdvInquiry.hpp: a Create Connection never reaches the controller while a search still runs, and bluetoothd
// sees the events a controller would send.
#include <BTLEAdvInquiry.hpp>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
using namespace BTLEAdv;
using Event = std::vector<uint8_t>;
static const uint64_t ms = 1000000ULL;

static Event cancelAnswer(uint8_t status) { return {0x0e, 4, 2, 0x02, 0x04, status}; }
static Event pass(InquiryState &s, Event e, uint64_t now, bool *changed = nullptr) {
    size_t n = e.size();
    const bool c = onInquiryEvent(s, e.data(), &n, now);
    if (changed) *changed = c;
    assert(n <= e.size());
    e.resize(n);
    return e;
}

// A controller as recorded: a connect is refused unless every cancel ahead of it has taken effect.
struct Controller {
    bool inquiry = false;
    int refused = 0, accepted = 0;
    Event command(uint16_t op) {
        if (op == kOpInquiry) { inquiry = true; return {0x0f, 4, 0, 1, 0x01, 0x04}; }
        if (op == kOpInquiryCancel) { const bool was = inquiry; inquiry = false; return cancelAnswer(was ? 0 : 0x0c); }
        assert(op == kOpCreateConnection);
        inquiry ? ++refused : ++accepted;
        return {0x0f, 4, 0, 1, 0x05, 0x04};
    }
};

// One click during a search. order: C connect, S bluetoothd's stop, I a new search, a = the answer to everything sent so far reaches the driver.
static std::vector<Event> click(const std::string &order, Controller &c, InquiryState &s, uint64_t &now) {
    std::vector<Event> seen, pending;
    auto deliver = [&] { for (auto &e : pending) seen.push_back(pass(s, e, now)); pending.clear(); };
    auto send = [&](uint16_t op) { pending.push_back(c.command(op)); };
    onInquiryCommand(s, kOpInquiry, now); send(kOpInquiry); deliver(); seen.clear();
    for (char o : order) {
        now += ms;
        if (o == 'S') { onInquiryCommand(s, kOpInquiryCancel, now); send(kOpInquiryCancel); }
        else if (o == 'I') { onInquiryCommand(s, kOpInquiry, now); send(kOpInquiry); }
        else if (o == 'a') deliver();
        else {
            const ConnectStep step = onConnect(s, now);
            if (step == ConnectStep::CancelFirst) send(kOpInquiryCancel);
            if (step != ConnectStep::Send) { now += 2 * ms; deliver(); assert(cancelsAnswered(s)); }
            send(kOpCreateConnection);
        }
    }
    deliver();
    return seen;
}
static int count(const std::vector<Event> &v, const Event &e) { int n = 0; for (auto &x : v) n += x == e; return n; }

int main() {
    const Event ended{0x01, 1, 0}, stopped = cancelAnswer(0), refusedStop = cancelAnswer(0x0c), connectOk{0x0f, 4, 0, 1, 0x05, 0x04};
    uint64_t now = 5000 * ms;
    // The orders recorded on hardware (connect first; stop first but unanswered; stop answered).
    for (const char *order : {"CS", "SC", "SaC"}) {
        Controller c; InquiryState s{};
        const auto seen = click(order, c, s, now);
        assert(c.refused == 0 && c.accepted == 1);
        assert(count(seen, connectOk) == 1 && count(seen, stopped) == 1 && count(seen, refusedStop) == 0);
        // Only when the driver stopped the search itself does bluetoothd get the end of a search it didn't stop yet.
        assert(count(seen, ended) == (std::string(order) == "CS" ? 1 : 0));
        assert(!inquiryActive(s) && !s.endedForThem);
    }
    // The added cancel overtaken by bluetoothd's own on the way: still one end of search and one success.
    {
        InquiryState s{};
        onInquiryCommand(s, kOpInquiry, now);
        assert(onConnect(s, now) == ConnectStep::CancelFirst);
        onInquiryCommand(s, kOpInquiryCancel, now);
        assert(pass(s, cancelAnswer(0), now) == ended && !cancelsAnswered(s));
        assert(pass(s, cancelAnswer(0x0c), now) == stopped && cancelsAnswered(s) && !inquiryActive(s));
    }
    // bluetoothd never stops the search itself: it is told that it ended, and nothing is left behind.
    {
        Controller c; InquiryState s{};
        const auto seen = click("C", c, s, now);
        assert(c.accepted == 1 && count(seen, ended) == 1 && count(seen, stopped) == 0);
        // The next search and its cancel are its own again.
        onInquiryCommand(s, kOpInquiry, now);
        assert(!s.endedForThem);
        onInquiryCommand(s, kOpInquiryCancel, now);
        bool changed = true;
        assert(pass(s, cancelAnswer(0), now, &changed) == stopped && !changed && !inquiryActive(s));
    }
    // No search, or one that ended by itself: nothing is added and nothing waits.
    {
        InquiryState s{};
        assert(onConnect(s, now) == ConnectStep::Send);
        onInquiryCommand(s, kOpInquiry, now);
        bool changed = true;
        assert(pass(s, {0x01, 1, 0}, now, &changed) == ended && !changed);
        assert(onConnect(s, now) == ConnectStep::Send);
        // A search the controller refused never ran.
        onInquiryCommand(s, kOpInquiry, now);
        pass(s, {0x0f, 4, 0x0c, 1, 0x01, 0x04}, now, &changed);
        assert(!changed && onConnect(s, now) == ConnectStep::Send);
        // An accepted one does, and another command's status says nothing about it.
        onInquiryCommand(s, kOpInquiry, now);
        pass(s, {0x0f, 4, 0, 1, 0x01, 0x04}, now);
        pass(s, {0x0f, 4, 0x0c, 1, 0x05, 0x04}, now);
        assert(s.running);
        // USB refused the command.
        onInquiryCommandFailed(s, kOpInquiry);
        assert(!s.running);
        onInquiryCommand(s, kOpInquiryCancel, now);
        onInquiryCommandFailed(s, kOpInquiryCancel);
        assert(cancelsAnswered(s) && s.running);
    }
    // A new search started before the old one's cancel was answered: ended too.
    {
        Controller c; InquiryState s{};
        const auto seen = click("SIC", c, s, now);
        assert(!c.refused && c.accepted == 1 && count(seen, stopped) == 1 && count(seen, ended) == 1);
    }
    // A refusal that isn't the driver's doing reaches bluetoothd unchanged.
    {
        InquiryState s{};
        onInquiryCommand(s, kOpInquiryCancel, now);
        bool changed = true;
        assert(pass(s, cancelAnswer(0x0c), now, &changed) == refusedStop && !changed);
        // Also when it isn't "disallowed".
        onInquiryCommand(s, kOpInquiry, now);
        onConnect(s, now);
        pass(s, cancelAnswer(0), now);
        onInquiryCommand(s, kOpInquiryCancel, now);
        assert(pass(s, cancelAnswer(0x1f), now, &changed) == cancelAnswer(0x1f) && !changed);
    }
    // The added cancel didn't go out: the connect isn't held up, and bluetoothd's own cancel stays its own.
    {
        InquiryState s{};
        onInquiryCommand(s, kOpInquiry, now);
        assert(onConnect(s, now) == ConnectStep::CancelFirst);
        onOwnCancelFailed(s);
        assert(cancelsAnswered(s) && s.running);
        onInquiryCommand(s, kOpInquiryCancel, now);
        assert(pass(s, cancelAnswer(0), now) == stopped);
    }
    // A second connect waits for the same cancel instead of adding another.
    {
        InquiryState s{};
        onInquiryCommand(s, kOpInquiry, now);
        assert(onConnect(s, now) == ConnectStep::CancelFirst && onConnect(s, now) == ConnectStep::Wait);
        assert(s.ours == 1);
    }
    // An answer that never came is forgotten, so it can't take a later one of bluetoothd's.
    {
        InquiryState s{};
        onInquiryCommand(s, kOpInquiry, now);
        assert(onConnect(s, now) == ConnectStep::CancelFirst);
        const uint64_t later = now + kInquiryCancelExpiryNs + ms;
        onInquiryCommand(s, kOpInquiryCancel, later);
        assert(!s.ours && s.theirs == 1);
        assert(pass(s, cancelAnswer(0), later) == stopped);
        // One that comes late, but within that time, is still the driver's.
        onInquiryCommand(s, kOpInquiry, later);
        assert(onConnect(s, later) == ConnectStep::CancelFirst);
        assert(pass(s, cancelAnswer(0), later + 900 * ms) == ended);
    }
    // Other events, short ones and missing arguments are left alone.
    {
        InquiryState s{};
        onInquiryCommand(s, kOpInquiry, now);
        onConnect(s, now);
        const InquiryState before = s;
        for (Event e : {Event{0x0e, 4, 2, 0x05, 0x20, 0}, Event{0x0e, 4, 2, 0x02, 0x04}, Event{0x0e, 4}, Event{0x3e, 4, 2, 0x02, 0x04, 0},
                        Event{0x2f, 4, 2, 0x02, 0x04, 0}, Event{0x01, 1}, Event{0x0f, 4, 0x0c, 1, 0x01}}) {
            bool changed = true;
            assert(pass(s, e, now, &changed) == e && !changed && !memcmp(&s, &before, sizeof(s)));
        }
        size_t n = 6;
        uint8_t e[6] = {0x0e, 4, 2, 0x02, 0x04, 0};
        assert(!onInquiryEvent(s, nullptr, &n, now) && !onInquiryEvent(s, e, nullptr, now));
        assert(inquiryEventKind(0x01) && inquiryEventKind(0x0e) && inquiryEventKind(0x0f));
        assert(!inquiryEventKind(0x3e) && !inquiryEventKind(0x2f) && !inquiryEventKind(0x13));
    }
    // The counter of unanswered cancels never wraps.
    {
        InquiryState s{};
        for (int i = 0; i < 300; ++i) onInquiryCommand(s, kOpInquiryCancel, now);
        assert(s.theirs == 0xff);
    }
    // Every order of 6 steps out of search, stop, connect and answers: never a connect during a search, and every
    // stop of bluetoothd's gets an answer of its own.
    int orders = 0;
    for (int code = 0; code < 4 * 4 * 4 * 4 * 4 * 4; ++code) {
        Controller c; InquiryState s{};
        std::vector<Event> pending;
        int stops = 0, answers = 0, connects = 0;
        uint64_t t = now;
        auto deliver = [&] {
            for (auto &e : pending) {
                const Event got = pass(s, e, t);
                if (got.size() == 6 && got[0] == 0x0e) ++answers;
            }
            pending.clear();
        };
        for (int i = 0, v = code; i < 6; ++i, v /= 4) {
            t += ms;
            switch (v % 4) {
            case 0: onInquiryCommand(s, kOpInquiry, t); pending.push_back(c.command(kOpInquiry)); break;
            case 1: onInquiryCommand(s, kOpInquiryCancel, t); pending.push_back(c.command(kOpInquiryCancel)); ++stops; break;
            case 2: {
                const ConnectStep step = onConnect(s, t);
                if (step == ConnectStep::CancelFirst) pending.push_back(c.command(kOpInquiryCancel));
                if (step != ConnectStep::Send) deliver();
                pending.push_back(c.command(kOpCreateConnection)); ++connects;
                break;
            }
            default: deliver();
            }
        }
        deliver();
        assert(c.refused == 0 && c.accepted == connects && answers == stops && cancelsAnswered(s));
        ++orders;
    }
    assert(orders == 4096);
    puts("btleadv inquiry: ok");
}
