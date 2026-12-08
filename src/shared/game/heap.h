#pragma once

#include <sr/sr_common.h>
#include <types.h>

#include "shared/math_util.h"

namespace tm {
namespace game {
    // One gfMemoryPool, read from its header and free list.
    struct HeapUsage {
        u32 start;      // first and one-past-last address the pool manages
        u32 end;
        u32 freeBytes;  // sum of free blocks, headers excluded
        u32 freeBlocks;
        u32 largest;    // largest free block, header excluded
        u32 allocated;  // allocated blocks now, and the most there ever were
        u32 peakAllocated;
        u32 used;       // bytes in allocated blocks (headers included), now and peak
        u32 peakUsed;
    };

    // Fills `out` for heap `id` (an index into g_HeapInfos); false if that
    // heap does not exist right now.
    bool heapUsage(u32 id, HeapUsage& out);

    // The heap's name from g_HeapInfos, or "?" if it has none.
    const char* heapName(u32 id);

    // Logs one heap's size, free bytes, free-block count and largest block.
    void logHeap(Heaps::HeapType heap);

    enum {
        // Reserve 0x110000 B (1,088 KiB) contiguous in Heaps::Network so P+'s
        // costume decompression (FitSamus27.pac = 0x10BA20 B) and Wii HOME Menu
        // (~949 KiB) never fragment or fail.
        kCostumeReserve = 0x110000u,
        // Minimum reserve for strictly transient pause/CSS-only recording I/O
        // buffers (<= 192 KiB) freed before gameplay or fighter loads resume.
        kMinTransientReserve = 0x80000u,
        // Reserve enforced in Heaps::FighterTechqniq (MEM2, 1.12 MiB, excluded
        // from savestates) when RAM-EX / Project REX builds destroy Heaps::Network.
        kTechqniqFallbackReserve = 0x80000u,
        // Reserve enforced on Training CSS (TM_MODULE_MENU) where P+ 3.2.1 can
        // retain a 971 KiB scVsResult buffer in Heaps::Network (~353 KiB free)
        // and no fighter costumes are decompressing.
        kCssNetworkReserve = 0x10000u,
        kPoolBlockHeader = 0x20u,
        // Custom HD stock-icon pack margin inside Heaps::StockResource (0x3D).
        kStockPackReserve = 0x8000u
    };

    // Centralized guarded Heaps::Network allocator (compiled into MAIN and MENU;
    // exported from MAIN for EXTRA/EXTRA2; implemented in host fakes on PC).
    // Enforces `reserve >= kMinTransientReserve` plus pool block header overhead
    // against Heaps::Network largest free block.
    void* allocNetworkReserve(u32 bytes, u32 reserve, bool zero);

    // Training CSS-only guarded Heaps::Network allocator (enforces kCssNetworkReserve).
    // Only compiled into TM_MODULE_MENU on Wii so match-time code cannot bypass
    // kCostumeReserve / kMinTransientReserve.
    void* allocCssNetwork(u32 bytes, bool zero);

#ifdef __MWERKS__
    // Shared MAIN-resident Heaps::Network pooled allocator (kCostumeReserve)
    // and StockResource fallback, plus compact FP/mem helpers.
    void setMainSlabHint(u32 bytes);
    void* allocNetworkZero(u32 bytes);
    void* allocStockOrNetworkZero(u32 bytes);
    void freeNetworkSlot(void** slot);
    float i2f(s32 v);
    float u2f(u32 v);
    s32 f2i(float v);
    float i2fScale(s32 v, float s);
    float minf(float a, float b);
    float maxf(float a, float b);
    float clampf(float v, float lo, float hi);
    float floatAt(const void* base, u32 offset);
#else
    inline float i2f(s32 v) { return static_cast<float>(v); }
    inline float u2f(u32 v) { return static_cast<float>(v); }
    inline s32 f2i(float v) { return static_cast<s32>(v); }
    inline float i2fScale(s32 v, float s) { return static_cast<float>(v) * s; }
    inline float minf(float a, float b) { return math::minf(a, b); }
    inline float maxf(float a, float b) { return math::maxf(a, b); }
    inline float clampf(float v, float lo, float hi) { return math::clampf(v, lo, hi); }
    inline float floatAt(const void* base, u32 offset)
    {
        return *reinterpret_cast<const float*>(static_cast<const u8*>(base) + offset);
    }
#endif
}
}
