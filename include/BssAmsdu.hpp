// BSS station TX A-MSDU helpers (-itlwmamsdutx): pack multiple queued Ethernet frames for the same TID into one
// QoS data MPDU on a Block Ack queue, bounded by the firmware's TLC A-MSDU size, the AP's advertised max MPDU
// length, and the TX ring's DMA buffer capacity. Pure helpers, host-tested.
#ifndef BssAmsdu_hpp
#define BssAmsdu_hpp

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace ItlBssAmsdu {

constexpr size_t kSubHeaderLen = 14;         // DA (6) + SA (6) + big-endian length (2)
constexpr size_t kLlcSnapLen = 8;            // LLC/SNAP header
constexpr size_t kCcmpOverhead = 16;         // CCMP ExtIV (8) + MIC (8)
constexpr size_t kFcsLen = 4;                // 802.11 FCS
constexpr size_t kMaxBodyDefault = 4096;     // Default TX bounce buffer (VTD)
constexpr size_t kBaMapSize = 12288;         // 12 KB TX bounce buffer on BSS BA queues
// What 12 KB buffers must leave free of the 32 MB DMA pool. A queue of 256 takes about 3.2 MB with them and 1.2 MB
// without; this keeps room for the station's other TIDs and for AWDL's listener, channel 6 and peer queues.
constexpr uint32_t kPoolReserve = 12U * 1024U * 1024U;
constexpr unsigned kMaxSubframes = 8;        // Max MSDUs per BSS A-MSDU

inline size_t padLen(size_t subframeLen) {
    return (4U - (subframeLen & 3U)) & 3U;
}

// Whether a queue of `slots` frames may take kBaMapSize buffers with `poolFree` bytes left in the DMA pool.
// If not, the whole queue uses 4 KB buffers: A-MSDUs stay possible, only shorter.
inline bool bigMapsFit(uint32_t poolFree, uint32_t slots) {
    return uint64_t(slots) * kBaMapSize + kPoolReserve <= poolFree;
}

// The AP's own maximum MPDU length (what Linux iwlwifi sends as TLC max_mpdu_len).
// For VHT (and 5/6 GHz HE APs carrying VHT caps), use the peer's un-intersected VHT max MPDU code (0..2).
// For HT-only (or 2.4 GHz HE without VHT), IEEE 802.11n limits A-MSDU inside A-MPDU to 4095 bytes (or 3839).
inline uint16_t peerMaxMpdu(bool isVht, uint8_t vhtPeerMaxMpdu, bool isHt, bool htAmsdu7935) {
    if (isVht) {
        switch (vhtPeerMaxMpdu & 0x3U) {
        case 2: return 11454;
        case 1: return 7991;
        default: return 3895;
        }
    }
    if (isHt)
        return htAmsdu7935 ? 4095 : 3839;
    return 0;
}

// Maximum A-MSDU body length (bytes after the 802.11 QoS header, before FCS/MIC) that satisfies:
// - firmware's TLC amsdu_size,
// - AP's maximum MPDU length (subtracting MAC header, CCMP IV+MIC if protected, and FCS),
// - the TX ring's per-slot DMA buffer size (ringMapSize, defaulting to kMaxBodyDefault).
inline size_t maxBodyLength(uint32_t tlcSize, uint16_t maxMpdu, size_t hdrlen,
                            bool isProtected, size_t ringMapSize) {
    const size_t overhead = hdrlen + (isProtected ? kCcmpOverhead : 0U) + kFcsLen;
    if (!tlcSize || maxMpdu <= overhead)
        return 0;
    const size_t peerBody = size_t(maxMpdu) - overhead;
    const size_t bufCap = ringMapSize ? ringMapSize : kMaxBodyDefault;
    size_t limit = size_t(tlcSize);
    if (peerBody < limit)
        limit = peerBody;
    if (bufCap < limit)
        limit = bufCap;
    return limit;
}

// Whether an Ethernet frame of `nextEthLen` bytes (including 14-byte Ethernet header) can be appended
// to an A-MSDU whose body is currently `currentBody` bytes without exceeding `maxBody`.
inline bool nextSubframeFits(size_t currentBody, size_t nextEthLen, size_t maxBody,
                             size_t *padOut, size_t *sublenOut) {
    if (nextEthLen < kSubHeaderLen)
        return false;
    const size_t payload = nextEthLen - kSubHeaderLen;
    const size_t body = kLlcSnapLen + payload;
    if (body > 0xffffU)
        return false;
    const size_t pad = padLen(currentBody);
    const size_t sublen = kSubHeaderLen + body;   // == nextEthLen + kLlcSnapLen
    if (pad + sublen > maxBody || currentBody > maxBody - pad - sublen)
        return false;
    if (padOut)
        *padOut = pad;
    if (sublenOut)
        *sublenOut = sublen;
    return true;
}

// Writes [0..pad-1] zero padding, 14-byte A-MSDU subframe header (DA, SA, big-endian body length),
// and 8-byte LLC/SNAP header (with network-order etherType) into `out` (caller provides >= 25 bytes).
inline size_t writeSubframePrefix(uint8_t *out, size_t pad, const uint8_t da[6], const uint8_t sa[6],
                                  uint16_t etherTypeNet, size_t ethPayloadLen) {
    if (pad)
        memset(out, 0, pad);
    uint8_t *p = out + pad;
    memcpy(p, da, 6);
    memcpy(p + 6, sa, 6);
    const size_t bodyLen = kLlcSnapLen + ethPayloadLen;
    p[12] = uint8_t((bodyLen >> 8) & 0xffU);
    p[13] = uint8_t(bodyLen & 0xffU);
    p[14] = 0xaa;
    p[15] = 0xaa;
    p[16] = 0x03;
    p[17] = 0x00;
    p[18] = 0x00;
    p[19] = 0x00;
    memcpy(p + 20, &etherTypeNet, 2);
    return pad + kSubHeaderLen + kLlcSnapLen;
}

}  // namespace ItlBssAmsdu

#endif
