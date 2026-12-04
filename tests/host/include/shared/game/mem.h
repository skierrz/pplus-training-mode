#pragma once

#include <types.h>

#include "host/mem.h"

// The PC build's shared/game/mem.h: the same helpers as the mod's
// (src/shared/game/mem.h), over the memory image and the arena of
// tests/host/host/mem.h. This file is found first because tests/host/include
// comes before src on the include path. tests/host/tests/test_mem.cpp
// compares it with the mod's own file, so a helper added there and not here
// is noticed.
//
// What differs, and why:
//  - isRam is also true for the arena, where host objects that stand in for
//    game objects live.
//  - byteAt looks where the byte is in the image (kept as words in the PC's
//    byte order). In the arena it reads the address as given.
namespace tm {
namespace game {
    inline bool isRam(const void* p)
    {
        u32 a = reinterpret_cast<u32>(p);
        return (a >= host::mem::kMem1 && a < host::mem::kMem1 + host::mem::kMem1Size)
               || (a >= host::mem::kMem2 && a < 0x93600000u) || host::mem::inArena(a);
    }

    static inline bool isRamSpan(u32 addr, u32 bytes)
    {
        if (bytes == 0u)
        {
            return false;
        }
        if (bytes <= host::mem::kMem1Size && addr >= host::mem::kMem1
            && addr <= host::mem::kMem1 + host::mem::kMem1Size - bytes)
        {
            return true;
        }
        if (bytes <= 0x03600000u && addr >= host::mem::kMem2 && addr <= 0x93600000u - bytes)
        {
            return true;
        }
        return addr <= 0xFFFFFFFFu - (bytes - 1u) && host::mem::inArena(addr)
               && host::mem::inArena(addr + bytes - 1u);
    }

    inline bool isRamWord(const void* base, u32 offset = 0u)
    {
        u32 b = reinterpret_cast<u32>(base);
        u32 a = b + offset;
        if (a < b || (a & 3u) != 0u)
        {
            return false;
        }
        bool m1 = b >= host::mem::kMem1 && b < host::mem::kMem1 + host::mem::kMem1Size
                  && a < host::mem::kMem1 + host::mem::kMem1Size;
        bool m2 = b >= host::mem::kMem2 && b < 0x93600000u && a < 0x93600000u;
        bool ar = host::mem::inArena(b) && host::mem::inArena(a) && host::mem::inArena(a + 3u);
        return m1 || m2 || ar;
    }

    inline bool sameString(const char* a, const char* b)
    {
        while (*a != '\0' && *a == *b)
        {
            a++;
            b++;
        }
        return *a == *b;
    }

    inline u32 wordAt(const void* base, u32 offset)
    {
        return *reinterpret_cast<const u32*>(reinterpret_cast<u32>(base) + offset);
    }
    inline u8 byteAt(const void* base, u32 offset)
    {
        u32 a = reinterpret_cast<u32>(base) + offset;
        return host::mem::inImage(a) ? host::mem::byte(a) : *reinterpret_cast<const u8*>(a);
    }
}
}
