#if defined(TM_MODULE_MAIN) || defined(TM_MODULE_MENU) || defined(TM_MODULE_STUB)
#define TM_MAIN_OUTOFLINE_IMPL 1
#endif
#include "shared/game/heap.h"

#include <gf/gf_heap_manager.h>
#include <gf/gf_memory_pool.h>
#include <memory.h>
#include <string.h>

#include "shared/game/code_probe.h"
#include "shared/game/mem.h"
#include "shared/log.h"

namespace tm {
namespace game {
    // gfMemoryPool internals, read from the game's own getMaxFreeBlockSize
    // (0x8002606C), alloc (0x80025C58) and pool dump (0x800260B4):
    //  pool +0x4 start, +0x8 end, +0x14 u16 allocated blocks, +0x16 u16 peak
    //  of that, +0x18 peak of +0x1C, +0x1C bytes in allocated blocks,
    //  +0x20 -> sentinel block.
    // Free blocks form a list through block+0x8, starting at the sentinel's,
    // in address order and wrapping back to the sentinel. Each block starts
    // with a 0x20-byte header whose +0x4 is the block size including it.
    enum {
        kPoolStart = 0x4,
        kPoolEnd = 0x8,
        kPoolAllocated = 0x14,
        kPoolPeakAllocated = 0x16,
        kPoolPeakUsed = 0x18,
        kPoolUsed = 0x1C,
        kPoolSentinel = 0x20,
        kBlockSize = 0x4,
        kBlockNext = 0x8,
        kBlockHeader = 0x20,
        kMaxBlocks = 512,
        kMaxHeapIds = 0x47
    };

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static bool ramWord(u32 address, u32 offset)
    {
        return isRamWord(reinterpret_cast<const void*>(address), offset);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static u32 field(u32 address, u32 offset)
    {
        return *reinterpret_cast<const u32*>(address + offset);
    }

    static u32 half(u32 address, u32 offset)
    {
        return *reinterpret_cast<const u16*>(address + offset);
    }

    bool heapUsage(u32 id, HeapUsage& out)
    {
        if (id >= kMaxHeapIds)
        {
            return false;
        }
        u32 pool = reinterpret_cast<u32>(g_HeapInfos[id].m_memoryPool);
        if (!ramWord(pool, kPoolSentinel))
        {
            return false;
        }
        out.start = field(pool, kPoolStart);
        out.end = field(pool, kPoolEnd);
        out.freeBytes = 0;
        out.freeBlocks = 0;
        out.largest = 0;
        u32 sentinel = field(pool, kPoolSentinel);
        if (!ramWord(sentinel, kBlockNext))
        {
            return false;
        }
        u32 block = field(sentinel, kBlockNext);
        while (block >= out.start && block < out.end && out.freeBlocks < kMaxBlocks)
        {
            if (!ramWord(block, kBlockHeader - 4u))
            {
                break;
            }
            u32 rawSize = field(block, kBlockSize);
            if (rawSize < kBlockHeader)
            {
                break;
            }
            u32 bytes = rawSize - kBlockHeader;
            out.freeBytes += bytes;
            out.freeBlocks++;
            if (bytes > out.largest)
            {
                out.largest = bytes;
            }
            u32 next = field(block, kBlockNext);
            if (next <= block)
            {
                break;
            }
            block = next;
        }
        out.allocated = half(pool, kPoolAllocated);
        out.peakAllocated = half(pool, kPoolPeakAllocated);
        out.used = field(pool, kPoolUsed);
        out.peakUsed = field(pool, kPoolPeakUsed);
        return true;
    }

#if defined(__MWERKS__) && defined(TM_MODULE_MAIN)
#pragma force_active on
#endif
    const char* heapName(u32 id)
    {
        if (id >= kMaxHeapIds)
        {
            return "?";
        }
        const char* name = g_HeapInfos[id].m_name;
        return isRam(name) ? name : "?";
    }
#if defined(__MWERKS__) && defined(TM_MODULE_MAIN)
#pragma force_active reset
#endif

#if !defined(TM_MODULE_STUB)
    void logHeap(Heaps::HeapType heap)
    {
        HeapUsage usage;
        if (!heapUsage(heap, usage))
        {
            TM_LOG("heap %d: not created\n", heap);
            return;
        }
        TM_LOG("heap %s: size 0x%x, free 0x%x in %u block(s), largest free 0x%x\n",
               heapName(heap), g_HeapInfos[heap].m_size, usage.freeBytes,
               usage.freeBlocks, usage.largest);
    }
#endif

#if (defined(TM_MODULE_MAIN) || defined(TM_MODULE_MENU)) && defined(__MWERKS__)
#pragma dont_inline on
#ifdef TM_MODULE_MAIN
#pragma force_active on
#endif
    static Heaps::HeapType selectNetHeap(u32& reserve)
    {
        if (isRam(gfHeapManager::getHeap(Heaps::Network)))
        {
            return Heaps::Network;
        }
        // RAM-EX / Project REX builds destroy Heaps::Network and decompress
        // costumes in-place inside FighterXResource; fall back to persistent,
        // savestate-excluded FighterTechqniq (1.12 MiB) while leaving >= 512 KiB.
        if (reserve > kTechqniqFallbackReserve)
        {
            reserve = kTechqniqFallbackReserve;
        }
        return Heaps::FighterTechqniq;
    }

    void* allocNetworkReserve(u32 bytes, u32 reserve, bool zero)
    {
        u32 need = (bytes + 31u) & ~31u;
        if (reserve > 0xFFFFFFFFu - kPoolBlockHeader)
        {
            return NULL;
        }
        if (reserve < kMinTransientReserve)
        {
            reserve = kMinTransientReserve;
        }
        Heaps::HeapType target = selectNetHeap(reserve);
        u32 floor = reserve + kPoolBlockHeader;
        HeapUsage u;
        if (need != 0 && heapUsage(target, u) && u.largest >= floor && u.largest - floor >= need)
        {
            void* p = gfMemoryPool::alloc(gfHeapManager::getHeap(target), need, 32);
            if (isRam(p))
            {
                if (zero)
                {
                    memset(p, 0, need);
                }
                return p;
            }
        }
        return NULL;
    }
#ifdef TM_MODULE_MENU
    void* allocCssNetwork(u32 bytes, bool zero)
    {
        u32 need = (bytes + 31u) & ~31u;
        u32 reserve = kCssNetworkReserve;
        Heaps::HeapType target = selectNetHeap(reserve);
        if (target == Heaps::FighterTechqniq && reserve < kTechqniqFallbackReserve)
        {
            reserve = kTechqniqFallbackReserve;
        }
        const u32 floor = reserve + kPoolBlockHeader;
        HeapUsage u;
        if (need != 0 && heapUsage(target, u) && u.largest >= floor && u.largest - floor >= need)
        {
            void* p = gfMemoryPool::alloc(gfHeapManager::getHeap(target), need, 32);
            if (isRam(p))
            {
                if (zero)
                {
                    memset(p, 0, need);
                }
                return p;
            }
        }
        return NULL;
    }
#endif
#ifdef TM_MODULE_MAIN
#pragma force_active reset
#endif
#pragma dont_inline reset
#endif

#if defined(TM_MODULE_MAIN) && defined(__MWERKS__)
    namespace {
        // Single contiguous Heaps::Network bump slab for main's match-resident
        // allocations: eliminates scattered pool headers and prevents fragmenting
        // Heaps::Network against FitSamus27.pac (0x10BA20) and Wii HOME Menu.
        // Sized per mode via setMainSlabHint() (16 KiB Offline VS, 48 KiB
        // Training/Replay, 72 KiB Training without StockResource).
        enum {
            kMainSlabDefault = 48 * 1024,
            kMainSlabMax = 72 * 1024,
            kHeapStockResource = 0x3D
        };
        u8* s_netSlab = NULL;
        u32 s_netSlabCap = 0;
        u32 s_netSlabHint = kMainSlabDefault;
        u32 s_netSlabUsed = 0;
        u32 s_netSlabRefs = 0;
        bool s_netSlabFailed = false;
    }

    void setMainSlabHint(u32 bytes)
    {
        u32 cap = (bytes + 31u) & ~31u;
        if (cap == 0)
        {
            cap = kMainSlabDefault;
        }
        else if (cap > kMainSlabMax)
        {
            cap = kMainSlabMax;
        }
        s_netSlabHint = cap;
        if (s_netSlab == NULL)
        {
            s_netSlabFailed = false;
        }
    }

#pragma force_active on
    void* allocNetworkZero(u32 bytes)
    {
        u32 need = (bytes + 31u) & ~31u;
        if (need == 0)
        {
            return NULL;
        }
        if (s_netSlab == NULL && !s_netSlabFailed && need <= s_netSlabHint)
        {
            u32 cap = s_netSlabHint;
            s_netSlab = static_cast<u8*>(allocNetworkReserve(cap, kCostumeReserve, false));
            if (s_netSlab != NULL)
            {
                s_netSlabCap = cap;
                s_netSlabUsed = 0;
                s_netSlabRefs = 0;
            }
            else
            {
                s_netSlabFailed = true;
            }
        }
        if (s_netSlab != NULL && need <= s_netSlabCap - s_netSlabUsed)
        {
            void* p = s_netSlab + s_netSlabUsed;
            s_netSlabUsed += need;
            s_netSlabRefs++;
            memset(p, 0, need);
            return p;
        }
        return allocNetworkReserve(need, kCostumeReserve, true);
    }

    void* allocStockOrNetworkZero(u32 bytes)
    {
        u32 need = (bytes + 31u) & ~31u;
        const u32 kStockFloor = kStockPackReserve + kPoolBlockHeader;
        HeapUsage u;
        if (need != 0 && code_probe::resolve50ccStockHandle() != 0u && heapUsage(kHeapStockResource, u)
            && u.largest >= kStockFloor && u.largest - kStockFloor >= need)
        {
            const char* hn = heapName(kHeapStockResource);
            if (strcmp(hn, "StockResource") == 0)
            {
                void* p = gfMemoryPool::alloc(
                    gfHeapManager::getHeap(static_cast<Heaps::HeapType>(kHeapStockResource)), need, 32);
                if (isRam(p))
                {
                    memset(p, 0, need);
                    return p;
                }
            }
        }
        return allocNetworkZero(need);
    }

    void freeNetworkSlot(void** slot)
    {
        if (slot == NULL || *slot == NULL)
        {
            return;
        }
        void* ptr = *slot;
        *slot = NULL;
        if (s_netSlab != NULL)
        {
            u32 a = reinterpret_cast<u32>(ptr);
            u32 lo = reinterpret_cast<u32>(s_netSlab);
            if (a >= lo && a < lo + s_netSlabCap)
            {
                if (s_netSlabRefs > 0)
                {
                    s_netSlabRefs--;
                }
                if (s_netSlabRefs == 0)
                {
                    free(s_netSlab);
                    s_netSlab = NULL;
                    s_netSlabCap = 0;
                    s_netSlabUsed = 0;
                    s_netSlabFailed = false;
                }
                return;
            }
        }
        free(ptr);
    }

    float i2f(s32 v) { return static_cast<float>(v); }
    s32 f2i(float v) { return static_cast<s32>(v); }
    float i2fScale(s32 v, float s) { return static_cast<float>(v) * s; }
    float clampf(float v, float lo, float hi) { return math::clampf(v, lo, hi); }
    float floatAt(const void* base, u32 offset)
    {
        return *reinterpret_cast<const float*>(reinterpret_cast<u32>(base) + offset);
    }
#pragma force_active reset
    float u2f(u32 v) { return static_cast<float>(v); }
    float minf(float a, float b) { return math::minf(a, b); }
    float maxf(float a, float b) { return math::maxf(a, b); }
#endif
}
}
