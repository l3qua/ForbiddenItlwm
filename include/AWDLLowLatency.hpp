#ifndef AWDL_LOW_LATENCY_HPP
#define AWDL_LOW_LATENCY_HPP

#include <stddef.h>
#include <stdint.h>
#include <string.h>

// macOS's low-latency settings for a real-time peer (setLLW_PARAMS): how the TID they name competes for the air.
// Apple's own driver hands them to its firmware as that TID's EDCA parameters. Intel's firmware keeps EDCA
// parameters per MAC context and access class, so they go on AWDL's listener for the class of that TID, for as long as
// macOS has them on for some peer. The burst size and the receive settings beside them have no Intel counterpart.
namespace ItlAWDL {

// One class's parameters as Intel's commands take them: contention windows in slots, the send opportunity in us.
struct EdcaClass {
    uint16_t cwMin, cwMax;
    uint8_t aifsn;
    uint16_t txopUS;
};
constexpr unsigned kEdcaClasses = 4;   // the firmware's order: background, best effort, video, voice

// EDCA defaults (802.11-2016 table 9-137).
static inline EdcaClass edcaDefault(unsigned ac)
{
    static const EdcaClass table[kEdcaClasses] = {
        {15, 1023, 7, 0}, {15, 1023, 3, 0}, {7, 15, 2, 94 * 32}, {3, 7, 2, 47 * 32},
    };
    return table[ac & 3];
}

// The access class of a TID (802.11 table 10-1), in the firmware's order.
static inline uint8_t edcaClassOfTid(uint8_t tid)
{
    static const uint8_t table[8] = {1, 0, 0, 1, 2, 2, 3, 3};
    return table[tid & 7];
}

// What the radio should use, in one word so that it can change under its reader: 0 while macOS has set nothing,
// kLowLatencySet alone for the defaults, and kLowLatencyOn with one class's parameters beside it.
constexpr uint32_t kLowLatencySet = 1U << 31, kLowLatencyOn = 1U << 30;
constexpr uint16_t kEdcaTxopUnitsMax = 0xffff / 32;   // the command holds us in 16 bits

static inline uint32_t lowLatencyWord(uint8_t ac, uint8_t aifsn, uint8_t ecwMin, uint8_t ecwMax, uint16_t txopUnits)
{
    return kLowLatencySet | kLowLatencyOn | uint32_t(ac & 3) << 28 | uint32_t(ecwMax & 15) << 24 |
        uint32_t(ecwMin & 15) << 20 | uint32_t(aifsn & 15) << 16 | txopUnits;
}
static inline EdcaClass edcaFor(uint32_t word, unsigned ac)
{
    EdcaClass e = edcaDefault(ac);
    if (!(word & kLowLatencyOn) || (word >> 28 & 3) != ac)
        return e;
    e.cwMin = uint16_t((1U << (word >> 20 & 15)) - 1);
    e.cwMax = uint16_t((1U << (word >> 24 & 15)) - 1);
    if (!e.cwMin)
        e.cwMin = 1;   // macOS may ask for no window at all; Linux never gives this firmware less than one slot
    e.aifsn = uint8_t(word >> 16 & 15);
    e.txopUS = uint16_t((word & 0xffff) * 32);
    return e;
}

// The peers macOS has the settings on for. Several may be at once and the context holds one set, so the newest
// one's are used, and the defaults come back when the last goes. Called from macOS's requests only.
class LowLatencyPeers {
public:
    static constexpr size_t kParamsLength = 0x2c;
    static constexpr unsigned kCapacity = 8;
    enum Result : uint8_t { Applied, NotForSending, Refused };

    // macOS's struct: version (32 bits, 0), the peer, its TID, on or off, which parts are present (bit 0 sending,
    // bit 1 receiving), burst size, send opportunity in 32 us units, AIFSN from bit 3, ECWmin and ECWmax.
    Result apply(const uint8_t *p, size_t length)
    {
        if (!p || length < kParamsLength || p[0] || p[1] || p[2] || p[3])
            return Refused;
        if (!(p[0xc] & 1))
            return NotForSending;
        static const uint8_t nobody[6] = {1, 2, 3, 4, 5, 6};   // named by macOS when it has no peer
        const uint8_t *peer = p + 4;
        if (!p[0xb]) {
            if (!memcmp(peer, nobody, 6))
                clear();
            else
                drop(peer);
            return Applied;
        }
        const uint16_t txop = uint16_t(p[0x10] | p[0x11] << 8);
        const uint8_t aifsn = p[0x12] >> 3 & 15, ecwMin = p[0x14] & 15, ecwMax = p[0x14] >> 4;
        if (p[0xa] > 7 || !aifsn || !ecwMax || ecwMin > ecwMax || txop > kEdcaTxopUnitsMax)
            return Refused;
        drop(peer);
        if (count == kCapacity)
            removeAt(0);
        memcpy(entries[count].peer, peer, 6);
        entries[count++].word = lowLatencyWord(edcaClassOfTid(p[0xa]), aifsn, ecwMin, ecwMax, txop);
        return Applied;
    }
    void clear() { count = 0; }
    unsigned peers() const { return count; }
    // Once macOS has set anything the parameters stay spelled out: a command can't give the firmware's own back.
    uint32_t word() const { return count ? entries[count - 1].word : kLowLatencySet; }

private:
    void removeAt(unsigned i)
    {
        for (--count; i < count; ++i)
            entries[i] = entries[i + 1];
    }
    void drop(const uint8_t *peer)
    {
        for (unsigned i = 0; i < count;)
            if (!memcmp(entries[i].peer, peer, 6))
                removeAt(i);
            else
                ++i;
    }
    struct Entry { uint8_t peer[6]; uint32_t word; } entries[kCapacity] = {};
    unsigned count = 0;
};

}

#endif
