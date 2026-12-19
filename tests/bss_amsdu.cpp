// Host unit tests for BSS station TX A-MSDU helpers (-itlwmamsdutx, issue #152).
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <BssAmsdu.hpp>

using namespace ItlBssAmsdu;

int main() {
    unsigned cases = 0;

    // 1. padLen: 4-byte alignment padding.
    const size_t expectedPad[8] = {0, 3, 2, 1, 0, 3, 2, 1};
    for (size_t i = 0; i < 8; ++i) {
        assert(padLen(i) == expectedPad[i]);
        ++cases;
    }

    // 2. peerMaxMpdu: VHT codes 0/1/2/3, HT with/without AMSDU7935, legacy.
    assert(peerMaxMpdu(true, 0, true, true) == 3895); ++cases;
    assert(peerMaxMpdu(true, 1, true, false) == 7991); ++cases;
    assert(peerMaxMpdu(true, 2, true, false) == 11454); ++cases;
    assert(peerMaxMpdu(true, 3, true, false) == 3895); ++cases;  // reserved code falls back to baseline
    assert(peerMaxMpdu(false, 2, true, true) == 4095); ++cases;  // HT A-MSDU inside A-MPDU max
    assert(peerMaxMpdu(false, 2, true, false) == 3839); ++cases;
    assert(peerMaxMpdu(false, 2, false, true) == 0); ++cases;    // non-HT/VHT

    // 3. maxBodyLength: minimum of TLC size, peer MPDU minus overhead, and ring buffer.
    // VHT 11454, CCMP protected (hdr 26 + CCMP 16 + FCS 4 = 46 -> 11408), TLC 11454, 12 KB ring -> 11408.
    assert(maxBodyLength(11454, 11454, 26, true, kBaMapSize) == 11408); ++cases;
    // Open network (hdr 26 + FCS 4 = 30 -> 11424).
    assert(maxBodyLength(11454, 11454, 26, false, kBaMapSize) == 11424); ++cases;
    // TLC smaller than peer MPDU: TLC wins.
    assert(maxBodyLength(7935, 11454, 26, true, kBaMapSize) == 7935); ++cases;
    // Fallback 4 KB ring map: ring buffer wins.
    assert(maxBodyLength(11454, 11454, 26, true, kMaxBodyDefault) == 4096); ++cases;
    // ringMapSize == 0 uses kMaxBodyDefault (4096).
    assert(maxBodyLength(11454, 11454, 26, true, 0) == 4096); ++cases;
    // VHT 3895 with CCMP: 3895 - 46 = 3849 < 4096.
    assert(maxBodyLength(4096, 3895, 26, true, kBaMapSize) == 3849); ++cases;
    // TLC disabled (0) or peerMpdu <= overhead -> 0.
    assert(maxBodyLength(0, 11454, 26, true, kBaMapSize) == 0); ++cases;
    assert(maxBodyLength(4096, 46, 26, true, kBaMapSize) == 0); ++cases;
    assert(maxBodyLength(4096, 0, 26, true, kBaMapSize) == 0); ++cases;

    // 4. nextSubframeFits: pack full-size 1514-byte Ethernet frames into 11408-byte CCMP HE80/VHT80 body.
    const size_t maxBody = maxBodyLength(11454, 11454, 26, true, kBaMapSize);
    size_t total = kSubHeaderLen + kLlcSnapLen + 1500;  // 1522 bytes (first subframe)
    unsigned count = 1;
    while (count < kMaxSubframes) {
        size_t pad = 99, sublen = 99;
        if (!nextSubframeFits(total, 1514, maxBody, &pad, &sublen))
            break;
        assert(pad == 2);
        assert(sublen == 1522);
        total += pad + sublen;
        ++count;
    }
    assert(count == 7);        // 6 * 1524 + 1522 = 10666 <= 11408; 8th would be 12190
    assert(total == 10666);
    ++cases;

    // Exact boundary fit and 1-byte over.
    size_t pad = 0, sublen = 0;
    assert(nextSubframeFits(1522, 1514, 1522 + 2 + 1522, &pad, &sublen));
    assert(pad == 2 && sublen == 1522); ++cases;
    assert(!nextSubframeFits(1522, 1514, 1522 + 2 + 1522 - 1, &pad, &sublen)); ++cases;
    // Short Ethernet frame (< 14) rejected.
    assert(!nextSubframeFits(100, 13, 4096, &pad, &sublen)); ++cases;
    // Overflow / oversized payload rejected.
    assert(!nextSubframeFits(100, 70000, 100000, &pad, &sublen)); ++cases;

    // 5. writeSubframePrefix: padding, DA, SA, big-endian length, LLC/SNAP + etherType.
    const uint8_t da[6] = {0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff};
    const uint8_t sa[6] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66};
    const uint16_t ethTypeIpNet = 0x0008;  // htons(0x0800) on little-endian
    for (size_t p = 0; p <= 3; ++p) {
        uint8_t buf[32];
        memset(buf, 0x5a, sizeof(buf));
        const size_t written = writeSubframePrefix(buf, p, da, sa, ethTypeIpNet, 1500);
        assert(written == p + 22);
        for (size_t z = 0; z < p; ++z)
            assert(buf[z] == 0);
        assert(memcmp(buf + p, da, 6) == 0);
        assert(memcmp(buf + p + 6, sa, 6) == 0);
        // bodyLen = 8 + 1500 = 1508 = 0x05e4
        assert(buf[p + 12] == 0x05 && buf[p + 13] == 0xe4);
        assert(buf[p + 14] == 0xaa && buf[p + 15] == 0xaa && buf[p + 16] == 0x03);
        assert(buf[p + 17] == 0x00 && buf[p + 18] == 0x00 && buf[p + 19] == 0x00);
        assert(buf[p + 20] == 0x08 && buf[p + 21] == 0x00);
        ++cases;
    }

    // 6. DMA pool budget: 12 KB buffers only while kPoolReserve stays free after the whole queue.
    const uint32_t queue = 256U * uint32_t(kBaMapSize);
    assert(bigMapsFit(queue + kPoolReserve, 256)); ++cases;
    assert(!bigMapsFit(queue + kPoolReserve - 1, 256)); ++cases;
    assert(bigMapsFit(32U * 1024U * 1024U, 256) && !bigMapsFit(0, 256)); ++cases;
    assert(!bigMapsFit(32U * 1024U * 1024U, 1024 * 2)); ++cases;
    assert(!bigMapsFit(0xffffffffU, 0xffffffffU)); ++cases;   // no 32-bit wrap

    printf("BSS A-MSDU helpers: %u cases passed (host only)\n", cases);
    return 0;
}
