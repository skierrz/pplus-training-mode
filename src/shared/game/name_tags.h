#pragma once

#include <string.h>
#include <types.h>

#ifdef __MWERKS__
#include "shared/game/mem.h"
#include "shared/pplus_addrs.h"
#endif

// Brawl save-file name tag records (gmGlobalRecord::NameData, verified in
// doldecomp/brawl and P+ 3.2.1b Source/LegacyTE/TagsControls.asm):
// g_GameGlobal (+0x28) points at name data holding 120 records of 0x124 bytes
// starting at +0xE0. Each record stores:
//   +0x00..0x0B: 5 UTF-16BE chars + NUL (leading 0 = unused slot)
//   +0x0C:       rumble byte (0 = Off, 1 = On)
//   +0x14..0x40: 45-byte control layout matching ipPadConfig::setPlayer
namespace tm {
namespace game {
namespace tags {
    enum {
        kSlots = 120,
        kRecordSize = 0x124,
        kRecordsOff = 0xE0,
        kNameChars = 5,
        kRumbleOff = 0x0C,
        kLayoutOff = 0x14,
        kLayoutBytes = 45
    };

#ifndef __MWERKS__
    inline const u8*& testRecordsSlot()
    {
        static const u8* s_records = NULL;
        return s_records;
    }
#endif

    inline const u8* liveRecords()
    {
#ifdef __MWERKS__
        const u8* gg = *reinterpret_cast<const u8* const*>(addrs::dol::kGameGlobalPtr);
        if (!isRam(gg))
        {
            return NULL;
        }
        const u8* nameData = reinterpret_cast<const u8*>(wordAt(gg, 0x28u));
        return isRam(nameData) ? (nameData + kRecordsOff) : NULL;
#else
        return testRecordsSlot();
#endif
    }

    inline u16 nameChar(const u8* rec, int i)
    {
        return static_cast<u16>((static_cast<u32>(rec[i * 2]) << 8) | rec[i * 2 + 1]);
    }

    inline const u8* record(const u8* records, int i)
    {
        if (records == NULL || i < 0 || i >= kSlots)
        {
            return NULL;
        }
        const u8* r = records + i * kRecordSize;
        return nameChar(r, 0) != 0u ? r : NULL;
    }

    inline void nameOf(const u8* rec, u16 out[kNameChars])
    {
        int k = 0;
        for (; k < kNameChars && rec != NULL && nameChar(rec, k) != 0u; k++)
        {
            out[k] = nameChar(rec, k);
        }
        for (; k < kNameChars; k++)
        {
            out[k] = 0u;
        }
    }

    inline bool sameName(const u8* rec, const u16 name[kNameChars])
    {
        for (int k = 0; k < kNameChars; k++)
        {
            u16 c = nameChar(rec, k);
            if (c != name[k])
            {
                return false;
            }
            if (c == 0u)
            {
                return true;
            }
        }
        return true;
    }

    inline int find(const u8* records, const u16 name[kNameChars])
    {
        if (records == NULL || name == NULL || name[0] == 0u)
        {
            return -1;
        }
        for (int i = 0; i < kSlots; i++)
        {
            const u8* r = record(records, i);
            if (r != NULL && sameName(r, name))
            {
                return i;
            }
        }
        return -1;
    }

    inline int count(const u8* records)
    {
        if (records == NULL)
        {
            return 0;
        }
        int n = 0;
        for (int i = 0; i < kSlots; i++)
        {
            if (record(records, i) != NULL)
            {
                n++;
            }
        }
        return n;
    }

    // 1-based ordinal among non-empty tag slots; 0 means "Replay" (none / not found).
    inline int findIndex(const u8* records, const u16 name[kNameChars])
    {
        if (records == NULL || name == NULL || name[0] == 0u)
        {
            return 0;
        }
        int ord = 1;
        for (int i = 0; i < kSlots; i++)
        {
            const u8* r = record(records, i);
            if (r == NULL)
            {
                continue;
            }
            if (sameName(r, name))
            {
                return ord;
            }
            ord++;
        }
        return 0;
    }

    // Returns the record for 1-based ordinal `idx` (1..count), or NULL for 0 / out of range.
    inline const u8* recordAtIndex(const u8* records, int idx)
    {
        if (records == NULL || idx <= 0)
        {
            return NULL;
        }
        int ord = 1;
        for (int i = 0; i < kSlots; i++)
        {
            const u8* r = record(records, i);
            if (r == NULL)
            {
                continue;
            }
            if (ord == idx)
            {
                return r;
            }
            ord++;
        }
        return NULL;
    }

    inline bool rumbleOf(const u8* rec)
    {
        return rec != NULL && rec[kRumbleOff] != 0u;
    }

    inline const u8* layoutOf(const u8* rec)
    {
        return rec != NULL ? (rec + kLayoutOff) : NULL;
    }

    // Formats a 5-char UTF-16BE Brawl tag into printable ASCII for menu value display.
    inline void formatNameAscii(const u16 name[kNameChars], char* out, int cap)
    {
        if (out == NULL || cap <= 0)
        {
            return;
        }
        int n = 0;
        for (int k = 0; k < kNameChars && n + 1 < cap; k++)
        {
            u16 c = name[k];
            if (c == 0u)
            {
                break;
            }
            if (c >= 0xFF01u && c <= 0xFF5Eu)
            {
                c = static_cast<u16>(c - 0xFEE0u);
            }
            else if (c == 0x3000u)
            {
                c = ' ';
            }
            else if (c == 0x00D7u)
            {
                c = '*';
            }
            else if (c == 0x2190u)
            {
                c = '<';
            }
            else if (c == 0x2192u)
            {
                c = '>';
            }
            out[n++] = (c >= 0x20u && c <= 0x7Eu) ? static_cast<char>(c) : '?';
        }
        out[n] = '\0';
    }

    inline const char* formatChoiceLabel(const u8* records, int idx, char* out, int cap)
    {
        if (out == NULL || cap <= 0)
        {
            return "From Replay";
        }
        const u8* rec = recordAtIndex(records, idx);
        if (rec == NULL)
        {
            if (cap > 11)
            {
                strcpy(out, "From Replay");
                return out;
            }
            out[0] = '\0';
            return "From Replay";
        }
        u16 name[kNameChars];
        nameOf(rec, name);
        formatNameAscii(name, out, cap);
        if (out[0] == '\0')
        {
            return "From Replay";
        }
        return out;
    }
}
}
}
