#!/usr/bin/env python3
"""Exercise production ItlDmaArena recycling/retire/reclaim under ASan/UBSan and pin ItlIwx TX ring cleanup.

Host test only; mocks IOKit PCI/lock/property primitives.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
dma_cpp = (root / "itl80211/ItlDma.cpp").read_text()
iwx_cpp = (root / "itlwm/hal_iwx/ItlIwx.cpp").read_text()


def extract_fn(src: str, signature: str) -> str:
    start = src.index(signature)
    end = src.index("\n}\n", start) + 3
    return src[start:end]


# 1. Source invariants on ItlDma.cpp and ItlIwx.cpp.
assert 'DMA_LOG("DMA pool exhausted' in dma_cpp, "DMA exhaustion must log via DMA_LOG so it reaches ITLAWDLLog"

stop_fn = extract_fn(iwx_cpp, "void ItlIwx::\niwx_stop_device(")
assert "if (qid > IWX_QID_MGMT)\n            iwx_free_tx_ring(sc, &sc->txq[qid]);" in stop_fn, (
    "iwx_stop_device must free dynamic TVQM TX rings after disabling bus mastering"
)

tvqm_fn = extract_fn(iwx_cpp, "int ItlIwx::\niwx_tvqm_enable_txq(")
assert "deferRecycling()" not in tvqm_fn, (
    "iwx_tvqm_enable_txq must not poison the entire DMA arena with deferRecycling()"
)
assert "iwx_dma_contig_retire(&ring->desc_dma);" in tvqm_fn
assert "iwx_dma_contig_retire(&ring->bc_tbl);" in tvqm_fn

for fn_sig in (
    "int ItlIwx::\nawdlCoexTxTeardown(",
    "void ItlIwx::\nawdlCh6TxTeardown(",
):
    fn_body = extract_fn(iwx_cpp, fn_sig)
    assert "iwx_free_tx_ring(" in fn_body, f"{fn_sig} must free dynamic TX ring after clean firmware teardown"

# 2. Extract and run production ItlDmaArena methods under ASan/UBSan.
methods = "\n".join([
    extract_fn(dma_cpp, "bool ItlDmaArena::allocate("),
    extract_fn(dma_cpp, "void ItlDmaArena::deallocate("),
    extract_fn(dma_cpp, "void ItlDmaArena::retire("),
    extract_fn(dma_cpp, "void ItlDmaArena::deferRecycling("),
    extract_fn(dma_cpp, "void ItlDmaArena::reclaim("),
    extract_fn(dma_cpp, "uint32_t ItlDmaArena::freeBytes("),
    extract_fn(dma_cpp, "void ItlDmaArena::publishStats("),
])

program = r"""
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include <BssAmsdu.hpp>

static int dmaLogCount = 0;
#define DMA_LOG(...) do { ++dmaLogCount; } while (0)
#define kIOPCIConfigCommand 4
#define kIOPCICommandBusMaster 0x4
static const bool kOSBooleanTrue = true;
static const bool kOSBooleanFalse = false;
static void panic(const char *msg) { std::fprintf(stderr, "PANIC: %s\n", msg); std::abort(); }
struct IOSimpleLock {};
static void IOSimpleLockLock(IOSimpleLock *) {}
static void IOSimpleLockUnlock(IOSimpleLock *) {}

struct IOPCIDevice {
    uint16_t cmd = kIOPCICommandBusMaster;
    uint16_t configRead16(int) const { return cmd; }
};
struct IOService {
    std::map<std::string, uint64_t> props;
    unsigned setCount = 0;
    void setProperty(const char *k, uint32_t v, unsigned) { props[k] = v; ++setCount; }
    void setProperty(const char *k, bool v) { props[k] = v ? 1 : 0; ++setCount; }
};

class ItlDmaArena;
struct ItlDmaBuffer {
    ItlDmaArena *arena = nullptr;
    void *vaddr = nullptr;
    uint64_t address = 0;
    uint32_t size = 0;
    uint16_t block = 0;
    uint16_t page = 0;
    uint16_t pages = 0;
};

class ItlDmaArena {
public:
    bool allocate(uint32_t size, uint32_t alignment, ItlDmaBuffer &buffer);
    void deallocate(ItlDmaBuffer &buffer);
    void retire(ItlDmaBuffer &buffer);
    void deferRecycling();
    void reclaim();
    uint32_t freeBytes();
    void publishStats();

    enum : uint32_t {
        PageSize = 4096,
        PagesPerBlock = 256,
        BlockSize = PageSize * PagesPerBlock,
        BlockCount = 32,
        Occupied = 0xffff,
        Retired = 0x8000
    };
    struct Block {
        void *vaddr = nullptr;
        uint64_t address = 0;
        uint16_t runs[PagesPerBlock] = {};
    };
    Block blocks[BlockCount];
    IOSimpleLock lockStorage;
    IOSimpleLock *lock = &lockStorage;
    IOPCIDevice *device = nullptr;
    IOService *owner = nullptr;
    uint32_t usedPages = 0;
    uint32_t highWaterPages = 0;
    uint32_t retiredPages = 0;
    uint32_t failures = 0;
    uint32_t publishedUsedPages = 0;
    uint32_t publishedHighWaterPages = 0;
    uint32_t publishedRetiredPages = 0;
    uint32_t publishedFailures = 0;
    bool recyclingDeferred = false;
    bool publishedDeferred = false;
    bool statsPublished = false;

    std::vector<uint8_t> backing;
    void initHost(IOPCIDevice *dev, IOService *own) {
        device = dev;
        owner = own;
        backing.assign(size_t(BlockCount) * BlockSize, 0);
        for (uint32_t b = 0; b < BlockCount; ++b) {
            blocks[b].vaddr = backing.data() + size_t(b) * BlockSize;
            blocks[b].address = 0x10000000ULL + uint64_t(b) * BlockSize;
        }
    }
};

// METHODS

int main() {
    IOPCIDevice pci;
    IOService owner;
    ItlDmaArena arena;
    arena.initHost(&pci, &owner);

    // 1. Per-buffer retire() pins ONLY the retired buffer; other deallocations recycle normally.
    //    Simulate 100 failed TX ring allocations where desc (32 KB) + bc (4 KB) are retired,
    //    while cmd (96 KB) + 256 packet maps (1 MB) are freed normally.
    //    With global deferRecycling() this would exhaust 32 MB after ~28 iterations;
    //    with per-buffer retire() it uses only 100 * 36 KB = 3.6 MB and never fails!
    for (int iter = 0; iter < 100; ++iter) {
        ItlDmaBuffer desc{}, bc{}, cmd{};
        std::vector<ItlDmaBuffer> maps(256);
        assert(arena.allocate(32768, 256, desc));
        assert(arena.allocate(4096, 1, bc));
        assert(arena.allocate(98304, 64, cmd));
        for (auto &m : maps)
            assert(arena.allocate(4096, 4096, m));

        arena.retire(desc);
        arena.retire(bc);
        assert(desc.arena == nullptr && bc.arena == nullptr);
        assert(!arena.recyclingDeferred);

        arena.deallocate(cmd);
        for (auto &m : maps)
            arena.deallocate(m);
    }
    assert(arena.failures == 0);
    assert(arena.retiredPages == 100 * 9); // 8 pages desc + 1 page bc per iteration
    assert(arena.usedPages == 100 * 9);
    assert(!arena.recyclingDeferred);

    // 2. publishStats() publishes once and is a no-op when unchanged.
    arena.publishStats();
    assert(owner.props["ItlwmDMAUsedBytes"] == 100 * 9 * 4096);
    assert(owner.props["ItlwmDMARetiredBytes"] == 100 * 9 * 4096);
    assert(owner.props["ItlwmDMAFailures"] == 0);
    assert(owner.props["ItlwmDMADeferred"] == 0);
    unsigned setsAfterFirst = owner.setCount;
    arena.publishStats();
    assert(owner.setCount == setsAfterFirst);

    // 3. reclaim() refuses while PCI bus mastering is enabled, and frees all retired pages once disabled.
    arena.reclaim();
    assert(arena.usedPages == 100 * 9 && arena.retiredPages == 100 * 9);
    pci.cmd = 0;
    arena.reclaim();
    assert(arena.usedPages == 0 && arena.retiredPages == 0 && !arena.recyclingDeferred);
    assert(owner.props["ItlwmDMAUsedBytes"] == 0);
    assert(owner.props["ItlwmDMARetiredBytes"] == 0);

    // 4. deferRecycling() still works for device-wide unknown states and clears on reclaim().
    pci.cmd = kIOPCICommandBusMaster;
    ItlDmaBuffer a{};
    assert(arena.allocate(8192, 4096, a));
    arena.deferRecycling();
    arena.deallocate(a);
    assert(arena.recyclingDeferred && arena.usedPages == 2 && arena.retiredPages == 2);
    pci.cmd = 0;
    arena.reclaim();
    assert(!arena.recyclingDeferred && arena.usedPages == 0 && arena.retiredPages == 0);

    // 5. Exhaustion logs via DMA_LOG.
    std::vector<ItlDmaBuffer> fill;
    for (uint32_t i = 0; i < ItlDmaArena::BlockCount; ++i) {
        ItlDmaBuffer blk{};
        assert(arena.allocate(ItlDmaArena::BlockSize, 4096, blk));
        fill.push_back(blk);
    }
    ItlDmaBuffer extra{};
    assert(!arena.allocate(4096, 4096, extra));
    assert(arena.failures == 1 && dmaLogCount == 1);
    for (auto &blk : fill)
        arena.deallocate(blk);
    assert(arena.usedPages == 0);

    // 6. -itlwmamsdutx (#152): from the 14 MB in use measured on hardware, all eight Wi-Fi TIDs get a queue by the
    //    production budget rule and four AWDL queues still fit; with 12 KB buffers for every TID they don't.
    const uint32_t failuresBefore = arena.failures;
    for (int budgeted = 1; budgeted >= 0; --budgeted) {
        std::vector<ItlDmaBuffer> held;
        bool ok = true;
        unsigned bigQueues = 0;
        auto take = [&](uint32_t size, uint32_t align) {
            ItlDmaBuffer b{};
            if (arena.allocate(size, align, b)) held.push_back(b);
            else ok = false;
        };
        auto queue = [&](uint32_t mapSize) {
            take(65536, 256); take(4096, 1); take(98304, 64);
            for (int i = 0; i < 256; ++i) take(mapSize, 4096);
        };
        for (int i = 0; i < 14; ++i) take(ItlDmaArena::BlockSize, 4096);
        assert(arena.freeBytes() == 18U * 1024U * 1024U);
        for (int tid = 0; tid < 8; ++tid) {
            const bool big = !budgeted || ItlBssAmsdu::bigMapsFit(arena.freeBytes(), 256);
            bigQueues += big;
            queue(big ? uint32_t(ItlBssAmsdu::kBaMapSize) : 4096);
        }
        for (int i = 0; i < 4; ++i) queue(4096);
        assert(ok == bool(budgeted));
        if (budgeted) assert(bigQueues >= 1 && arena.failures == failuresBefore);
        for (auto &b : held) arena.deallocate(b);
        assert(arena.usedPages == 0 && arena.freeBytes() == 32U * 1024U * 1024U);
    }

    std::puts("ItlDmaArena retire/recycle/reclaim/stats: passed (host mocks only)");
    return 0;
}
""".replace("// METHODS", methods)

with tempfile.TemporaryDirectory(prefix="forbiddenitlwm-dma-") as directory:
    src = Path(directory) / "test.cpp"
    src.write_text(program)
    out = Path(directory) / "test"
    subprocess.run(["xcrun", "clang++", "-std=c++14", "-fsanitize=address,undefined",
                    "-I" + str(root / "include"), str(src), "-o", str(out)], check=True)
    subprocess.run([str(out)], check=True)
