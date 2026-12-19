#pragma once

#include <string.h>
#include <types.h>

// Brawl's name tags in the save, the list the character select's name button
// shows: g_GameGlobal (addrs::dol::kGameGlobalPtr) +0x28 points at the save's
// name data, with 120 records of 0x124 bytes from +0xE0. A record is the name
// (5 UTF-16 characters and a 0; an empty name is an unused slot), the rumble
// byte at +0x0C and the tag's controls at +0x14: a 45-byte layout in the
// format ipPadConfig::setPlayer takes (the format of a replay's pad layouts).
namespace tm {
namespace game {
namespace tags {
    enum
    {
        kSlots = 120,
        kRecordSize = 0x124,
        kRecordsOff = 0xE0,
        kNameChars = 5,
        kLayoutOff = 0x14,
        kLayoutBytes = 45
    };

    inline u16 nameChar(const u8* rec, int i)
    {
        return static_cast<u16>((static_cast<u32>(rec[i * 2]) << 8) | rec[i * 2 + 1]);
    }

    // Record `i`, or NULL when the slot is unused or out of range.
    inline const u8* record(const u8* records, int i)
    {
        if (records == NULL || i < 0 || i >= kSlots)
        {
            return NULL;
        }
        const u8* r = records + i * kRecordSize;
        return nameChar(r, 0) != 0u ? r : NULL;
    }

    // The name of a record (zero-filled after its end).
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

    // The first record with this name (the list's order), -1 for none or an empty name.
    inline int find(const u8* records, const u16 name[kNameChars])
    {
        if (name[0] == 0u)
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

    // The used slots in the list's order into `out` (up to `cap`); their count.
    inline int list(const u8* records, u8* out, int cap)
    {
        int n = 0;
        for (int i = 0; i < kSlots && n < cap; i++)
        {
            if (record(records, i) != NULL)
            {
                out[n++] = static_cast<u8>(i);
            }
        }
        return n;
    }
}
}
}
