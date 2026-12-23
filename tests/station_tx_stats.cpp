// Host checks for the counters of the Mac's own sends to the router (StationTxStats.hpp, #191).
#include <StationTxStats.hpp>
#include <cassert>
#include <cstring>
#include <string>
using namespace ItlStationTx;

static std::string text(const Stats &s) {
    char out[1024];
    const size_t n = format(s, out, sizeof(out));
    assert(n == strlen(out));
    return out;
}
static bool has(const Stats &s, const char *part) { return text(s).find(part) != std::string::npos; }

int main() {
    unsigned cases = 0;
    Stats s{};
    assert(text(s) == "no session asked for; single ok=0 failed=0 retries=0; queueFull=0; rate=none (0x0)");
    ++cases;
    // Every packet alone, the case #191 looks like: no session, singles only, and their rate.
    s.single(kTids, true, 1, 0x1314);       // VHT MCS4, two streams, 80 MHz
    s.single(kTids, false, 15, 0x1314);
    assert(has(s, "no session asked for") && has(s, "single ok=1 failed=1 retries=16") && has(s, "rate=VHT MCS4 2SS 80MHz (0x1314)"));
    ++cases;
    // Asked, but the queue can't be had: the error stays readable, and asking again counts.
    s.asked(0);
    s.refused(0, -5);
    s.asked(0);
    assert(has(s, "tid0 down queue=0/0 asked=2 opened=0 failed=1(-5)") && s.tidOfQueue(0) == kTids);
    ++cases;
    // Opened: groups are counted for the queue's TID, and the rate now comes from them. A packet of that queue that
    // went alone counts there and in the total; one of another queue in the total only.
    s.opened(0, 2, 256);
    assert(s.tidOfQueue(2) == 0 && s.tidOfQueue(3) == kTids);
    s.group(s.tidOfQueue(2), 40, 38, 1, 0x1C17);   // HE MCS7, two streams, 160 MHz
    s.group(0, 12, 0, 3, 0x1C17);
    s.single(s.tidOfQueue(2), true, 0, 0x101);
    s.single(s.tidOfQueue(1), true, 0, 0x101);
    assert(has(s, "tid0 up queue=2/256") && has(s, "groups=2 sent=52 acked=38 retries=4 largest=40 noAck=1 alone=1;") && has(s, "single ok=3 failed=1"));
    assert(has(s, "rate=HE MCS7 2SS 160MHz (0x1c17)"));
    ++cases;
    // Every width the rate word can name, 320 MHz included, and one stream.
    s.group(0, 1, 1, 0, 0x250B);
    assert(has(s, "rate=EHT MCS11 1SS 320MHz (0x250b)"));
    s.group(0, 1, 1, 0, 0x0209);
    assert(has(s, "rate=HT MCS1 1SS 20MHz (0x209)"));
    ++cases;
    // A router that refused the session the firmware asked for: the queue is open, and everything leaves alone.
    Stats no{};
    no.asked(0);
    no.opened(0, 2, 256);
    for (unsigned n = 0; n < 5; ++n)
        no.single(no.tidOfQueue(2), true, 0, 0x1314);
    assert(has(no, "tid0 up queue=2/256 asked=1 opened=1 failed=0(0)") && has(no, "groups=0") && has(no, "alone=5;"));
    // The driver can still refuse after the queue was opened; then nothing uses it.
    no.refused(0, -1);
    assert(has(no, "tid0 down") && has(no, "opened=1 failed=1(-1)") && no.tidOfQueue(2) == kTids);
    ++cases;
    // A queue of nobody's, and TIDs out of range, change nothing.
    const std::string before = text(s);
    s.group(s.tidOfQueue(9), 5, 5, 0, 0x1);
    s.asked(8);
    s.opened(12, 4, 256);
    s.refused(99, -1);
    s.stopped(99);
    assert(text(s) == before);
    ++cases;
    // Ended by the router or us once; a reset ends what is up and nothing twice.
    s.opened(5, 3, 256);
    s.stopped(0);
    s.stopped(0);
    s.reset();
    s.reset();
    assert(s.tid[0].ended == 1 && s.tid[5].ended == 1 && s.tidOfQueue(2) == kTids && s.tidOfQueue(3) == kTids);
    ++cases;
    // Every TID in use still fits the driver's buffer, and a short buffer is cut, not overrun.
    Stats full{};
    for (unsigned t = 0; t < kTids; ++t) {
        full.tid[t] = {false, 0xffff, 0xffff, ~0U, ~0U, ~0U, ~0U, -2147483647, ~0U, ~0U, ~0U, ~0U, ~0U, ~0U, ~0U};
        full.tid[t].asks = ~0U;
    }
    full.singleOK = full.singleFailed = full.singleRetries = full.queueFull = ~0U;
    full.lastRate = 0xffffffff;
    char big[2048], small[64];
    const size_t n = format(full, big, sizeof(big));
    assert(n < sizeof(big) - 1 && !strcmp(big + n - 12, "(0xffffffff)"));
    memset(small, 'x', sizeof(small));
    assert(format(full, small, 40) == 39 && small[39] == 0 && small[40] == 'x');
    ++cases;
    printf("station_tx_stats: %u cases passed (longest line %zu)\n", cases, n);
}
