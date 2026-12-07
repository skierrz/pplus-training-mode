#pragma once

#include <types.h>

// Checks for reading game structures that may not exist yet.
namespace tm {
namespace game {
    // True if `p` points into MEM1 (0x80000000..0x817FFFFF) or Broadway-safe
    // MEM2 (0x90000000..0x935FFFFF, staying below IOS/Starlet top MEM2).
    inline bool isRam(const void* p)
    {
        u32 hi = reinterpret_cast<u32>(p) >> 16;
        return (hi ^ 0x8000u) < 0x0180u || (hi ^ 0x9000u) < 0x0360u;
    }

    // True if the non-empty byte span [addr, addr + bytes) lies completely
    // inside MEM1 (0x80000000..0x81800000) or Broadway-safe MEM2
    // (0x90000000..0x93600000, strictly below Starlet/IOS protected top MEM2)
    // without unsigned wraparound.
#if defined(__MWERKS__) && ((defined(TM_MODULE_EXTRA) && !defined(TM_EXTRA_OUTOFLINE_IMPL)) \
                            || ((defined(TM_MODULE_MAIN) || defined(TM_MODULE_MENU)) && !defined(TM_MAIN_OUTOFLINE_IMPL)))
    bool isRamSpan(u32 addr, u32 bytes);
    bool isRamWord(const void* base, u32 offset = 0u);
#else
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
        return bytes <= 0x03600000u && addr >= 0x90000000u && addr <= 0x93600000u - bytes;
    }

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
        return ((hiB ^ 0x8000u) < 0x0180u && (hiA ^ 0x8000u) < 0x0180u)
               || ((hiB ^ 0x9000u) < 0x0360u && (hiA ^ 0x9000u) < 0x0360u);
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
