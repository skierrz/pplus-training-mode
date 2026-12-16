#pragma once

#include <OS/OSCache.h>
#include <types.h>

namespace tm {
namespace savestate {
    // Writes modified cache lines back to main RAM through Revolution OS
    // DCStoreRange (0x801D7718: dcbst + sync). Keeps lines warm in Broadway L1
    // without discarding adjacent dirty lines on unaligned boundaries, and
    // triggers OS cache hooks on runtimes that track GPU-visible RAM writes
    // (such as EmissaryRecomp). Splits exact 640x480 RGBA8 spans so a restored
    // segment never matches Brawl's screen-picture readback heuristic.
    enum {
        kScreenPictureBytes = 640u * 480u * 4u
    };

    static inline void storeCacheRange(const void* ptr, u32 len)
    {
        if (ptr == NULL || len == 0u)
        {
            return;
        }
        if (len == kScreenPictureBytes)
        {
            u32 half = len >> 1;
            const u8* base = static_cast<const u8*>(ptr);
            DCStoreRange(base, half);
            DCStoreRange(base + half, len - half);
            return;
        }
        DCStoreRange(ptr, len);
    }
}
}
