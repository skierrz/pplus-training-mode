#pragma once

#include <types.h>

// Checks for reading game structures that may not exist yet.
namespace tm {
namespace game {
    // Broadway-accessible MEM2 upper bound from Revolution OS low-memory
    // OS_MEM2_END (0x80003120), clamped to [0x93000000, 0x93600000] so real
    // Wiis running 52 MiB or 54 MiB IOS never dereference Starlet-protected RAM.
    // g_mem2EndHi caches (mem2End() - 0x90000000) >> 16 once at module init so
    // hot-path isRam()/isRamWord() stay 5 instructions with zero volatile loads.
#if defined(__MWERKS__) \
    && ((defined(TM_MODULE_EXTRA) && !defined(TM_EXTRA_OUTOFLINE_IMPL)) \
        || ((defined(TM_MODULE_MAIN) || defined(TM_MODULE_MENU) || defined(TM_MODULE_STUB)) \
            && !defined(TM_MAIN_OUTOFLINE_IMPL)))
    extern u32 g_mem2EndHi;
#if !defined(TM_MODULE_STUB)
    u32 mem2End();
    bool isRamSpan(u32 addr, u32 bytes);
#endif
    void initMem2End();
    bool isRamWord(const void* base, u32 offset = 0u);
#else
#if defined(__MWERKS__) && (defined(TM_EXTRA_OUTOFLINE_IMPL) || defined(TM_MAIN_OUTOFLINE_IMPL))
    u32 g_mem2EndHi = 0x0360u;
#if defined(TM_MODULE_STUB)
    inline u32 mem2End()
#else
    u32 mem2End()
#endif
#else
    inline u32 mem2End()
#endif
    {
#ifdef __MWERKS__
        u32 end = *reinterpret_cast<const volatile u32*>(0x80003120u);
        if (end >= 0x93000000u && end <= 0x93600000u)
        {
            return end;
        }
#endif
        return 0x93600000u;
    }

#if defined(__MWERKS__) && (defined(TM_EXTRA_OUTOFLINE_IMPL) || defined(TM_MAIN_OUTOFLINE_IMPL))
    void initMem2End()
    {
        g_mem2EndHi = (mem2End() - 0x90000000u) >> 16;
    }
#else
    inline void initMem2End()
    {
    }
#endif

#if !defined(__MWERKS__) || !defined(TM_MODULE_STUB)
    // True if the non-empty byte span [addr, addr + bytes) lies completely
    // inside MEM1 (0x80000000..0x81800000) or Broadway-safe MEM2
    // (0x90000000..mem2End(), strictly below Starlet/IOS protected top MEM2)
    // without unsigned wraparound.
#if defined(__MWERKS__) && (defined(TM_EXTRA_OUTOFLINE_IMPL) || defined(TM_MAIN_OUTOFLINE_IMPL))
    bool isRamSpan(u32 addr, u32 bytes)
#else
    inline bool isRamSpan(u32 addr, u32 bytes)
#endif
    {
        if (bytes == 0u)
        {
            return false;
        }
        if (bytes <= 0x01800000u && addr >= 0x80000000u && addr <= 0x81800000u - bytes)
        {
            return true;
        }
        u32 m2End = mem2End();
        return bytes <= (m2End - 0x90000000u) && addr >= 0x90000000u && addr <= m2End - bytes;
    }
#endif

    // True if `base` and the 4-byte aligned word at `base + offset` lie within
    // the same valid RAM region (MEM1 or Broadway-safe MEM2) without wrapping
    // or running past the end of RAM.
#if defined(__MWERKS__) && (defined(TM_EXTRA_OUTOFLINE_IMPL) || defined(TM_MAIN_OUTOFLINE_IMPL))
    bool isRamWord(const void* base, u32 offset = 0u)
#else
    inline bool isRamWord(const void* base, u32 offset = 0u)
#endif
    {
        u32 b = reinterpret_cast<u32>(base);
        u32 a = b + offset;
        if (a < b || (a & 3u) != 0u)
        {
            return false;
        }
        u32 hiB = b >> 16;
        u32 hiA = a >> 16;
#if defined(__MWERKS__) && (defined(TM_EXTRA_OUTOFLINE_IMPL) || defined(TM_MAIN_OUTOFLINE_IMPL))
        u32 m2Hi = g_mem2EndHi;
#else
        u32 m2Hi = (mem2End() - 0x90000000u) >> 16;
#endif
        return ((hiB ^ 0x8000u) < 0x0180u && (hiA ^ 0x8000u) < 0x0180u)
               || ((hiB ^ 0x9000u) < m2Hi && (hiA ^ 0x9000u) < m2Hi);
    }
#endif

    // True if `p` points into MEM1 (0x80000000..0x817FFFFF) or Broadway-safe
    // MEM2 (0x90000000..mem2End()-1, staying below IOS/Starlet top MEM2).
#if defined(__MWERKS__) \
    && ((defined(TM_MODULE_EXTRA) && !defined(TM_EXTRA_OUTOFLINE_IMPL)) \
        || ((defined(TM_MODULE_MAIN) || defined(TM_MODULE_MENU) || defined(TM_MODULE_STUB)) \
            && !defined(TM_MAIN_OUTOFLINE_IMPL)))
    bool isRam(const void* p);
#else
#if defined(__MWERKS__) && (defined(TM_EXTRA_OUTOFLINE_IMPL) || defined(TM_MAIN_OUTOFLINE_IMPL))
    bool isRam(const void* p)
#else
    inline bool isRam(const void* p)
#endif
    {
        u32 hi = reinterpret_cast<u32>(p) >> 16;
#if defined(__MWERKS__) \
    && (defined(TM_MODULE_MAIN) || defined(TM_MODULE_MENU) || defined(TM_MODULE_STUB) || defined(TM_MODULE_EXTRA))
        return (hi ^ 0x8000u) < 0x0180u || (hi ^ 0x9000u) < g_mem2EndHi;
#else
        return (hi ^ 0x8000u) < 0x0180u || (hi ^ 0x9000u) < ((mem2End() - 0x90000000u) >> 16);
#endif
    }
#endif

    inline bool sameString(const char* a, const char* b)
    {
        while (*a != '\0' && *a == *b)
        {
            a++;
            b++;
        }
        return *a == *b;
    }

    // The word, byte at `offset` bytes into the object at `base`.
    inline u32 wordAt(const void* base, u32 offset)
    {
        return *reinterpret_cast<const u32*>(reinterpret_cast<u32>(base) + offset);
    }
    inline u8 byteAt(const void* base, u32 offset)
    {
        return *reinterpret_cast<const u8*>(reinterpret_cast<u32>(base) + offset);
    }
}
}
