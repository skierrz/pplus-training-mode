#pragma once

#include <string.h>
#include <types.h>

// Brawl save-file name tag records (gmGlobalRecord::NameData, verified in
// doldecomp/brawl): g_GameGlobal +0x28 points at name data holding 120 records
// of 0x124 bytes starting at +0xE0. Each record stores the tag name (5 UTF-16BE
// chars + NUL; leading 0 = unused slot), rumble byte at +0x0C, and a 45-byte
// control layout at +0x14 matching ipPadConfig::setPlayer.
namespace tm {
namespace game {
namespace tags {
    enum {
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

    // Validated 16-byte SD record for persisted takeover tag choice:
    //   [0..3]  magic "TMC1"
    //   [4..13] 5x UTF-16BE tag chars
    //   [14..15] big-endian 16-bit folded FNV-1a checksum over bytes [0..13]
    // Also decodes legacy raw 10-byte UTF-16BE files cleanly.
    enum {
        kTagFileLegacyBytes = kNameChars * 2,
        kTagFileBytes = 16
    };

    inline u16 tagChecksum16(const u8* buf, int len)
    {
        u32 h = 0x811C9DC5u;
        for (int i = 0; i < len; i++)
        {
            h = (h ^ buf[i]) * 0x01000193u;
        }
        return static_cast<u16>((h ^ (h >> 16)) & 0xFFFFu);
    }

    inline void encodeTagFile(const u16 name[kNameChars], u8 out[kTagFileBytes])
    {
        out[0] = 'T';
        out[1] = 'M';
        out[2] = 'C';
        out[3] = '1';
        for (int k = 0; k < kNameChars; k++)
        {
            out[4 + k * 2] = static_cast<u8>(name[k] >> 8);
            out[5 + k * 2] = static_cast<u8>(name[k]);
        }
        u16 cs = tagChecksum16(out, 14);
        out[14] = static_cast<u8>(cs >> 8);
        out[15] = static_cast<u8>(cs);
    }

    inline bool decodeTagFile(const u8* buf, int len, u16 out[kNameChars])
    {
        if (buf == NULL)
        {
            return false;
        }
        if (len == kTagFileBytes && buf[0] == 'T' && buf[1] == 'M' && buf[2] == 'C' && buf[3] == '1')
        {
            u16 want = static_cast<u16>((static_cast<u32>(buf[14]) << 8) | buf[15]);
            if (tagChecksum16(buf, 14) != want)
            {
                return false;
            }
            for (int k = 0; k < kNameChars; k++)
            {
                out[k] = static_cast<u16>((static_cast<u32>(buf[4 + k * 2]) << 8) | buf[5 + k * 2]);
            }
            return true;
        }
        if (len == kTagFileLegacyBytes)
        {
            for (int k = 0; k < kNameChars; k++)
            {
                out[k] = static_cast<u16>((static_cast<u32>(buf[k * 2]) << 8) | buf[k * 2 + 1]);
            }
            return true;
        }
        return false;
    }
}
}
}
