#pragma once

#include <types.h>

#include "shared/math_util.h"

// Bounds-checked NW4R BRRES ResDic lookup shared by match (match_hud.cpp) and
// extra (ui_assets_core.h) and host unit tests.
namespace tm {
namespace brres {
    inline u32 readBe32(const u8* p)
    {
#ifdef __MWERKS__
        // Wii PowerPC is big-endian; fall back to byte reads if a custom asset is unaligned.
        if ((reinterpret_cast<u32>(p) & 3u) == 0u)
        {
            return *reinterpret_cast<const u32*>(p);
        }
        return math::be32(p);
#else
        return math::be32(p);
#endif
    }

    inline bool equalsBounded(const u8* str, u32 maxBytes, const char* target)
    {
        if (str == NULL || target == NULL)
        {
            return false;
        }
        for (u32 i = 0u; i < maxBytes; i++)
        {
            char a = static_cast<char>(str[i]);
            if (a != target[i])
            {
                return false;
            }
            if (a == '\0')
            {
                return true;
            }
        }
        return false;
    }

    // Linear scan over a ResDic at `dictOff` (entries 1..numData, skipping the
    // sentinel node 0). Returns the non-zero byte offset of the matched data
    // entry from `base`, or 0 if not found / malformed. When `checkDictSize` is
    // true, also validates the ResDic byte-size header field against `numData`.
    inline u32 dictLookup(const u8* base, u32 fileSize, u32 dictOff, const char* name, u32 maxEntries,
                          bool checkDictSize)
    {
        if (base == NULL || name == NULL || dictOff >= fileSize || fileSize - dictOff < 0x18u)
        {
            return 0u;
        }
        const u8* dict = base + dictOff;
        u32 numData = readBe32(dict + 0x04u);
        if (numData == 0u || numData > maxEntries)
        {
            return 0u;
        }
        u32 needed = 8u + (numData + 1u) * 16u;
        if (needed > fileSize - dictOff || (checkDictSize && readBe32(dict + 0x00u) < needed))
        {
            return 0u;
        }
        for (u32 i = 1u; i <= numData; i++)
        {
            const u8* node = dict + 8u + i * 16u;
            s32 strRel = static_cast<s32>(readBe32(node + 0x08u));
            s32 dataRel = static_cast<s32>(readBe32(node + 0x0Cu));
            if (strRel == 0 || dataRel == 0)
            {
                continue;
            }
            if ((strRel < 0 ? (0u - static_cast<u32>(strRel)) >= dictOff
                            : static_cast<u32>(strRel) >= fileSize - dictOff)
                || (dataRel < 0 ? (0u - static_cast<u32>(dataRel)) >= dictOff
                                : static_cast<u32>(dataRel) >= fileSize - dictOff))
            {
                continue;
            }
            u32 strOff = dictOff + static_cast<u32>(strRel);
            const char* entryName = reinterpret_cast<const char*>(base + strOff);
            u32 rem = fileSize - strOff;
            u32 j = 0u;
            while (j < rem && entryName[j] == name[j])
            {
                if (name[j] == '\0')
                {
                    return dictOff + static_cast<u32>(dataRel);
                }
                j++;
            }
        }
        return 0u;
    }
}
}
