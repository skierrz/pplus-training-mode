#pragma once

#include <string.h>
#include <types.h>

#include "shared/replay_bin_core.h"

// Pure C++03 Brawl Online `.brep` container, `INFO` / `SETP` JSON, `MatchSeeds`,
// `SetupKey` / Code Menu validator, `CountdownSlots`, `FRMS` delta-XOR pad
// decoder, `record::Input` converter, and PowerPC-endian-safe `ComputeFrameChecksum`.
// Zero STL, zero `<random>`, zero heap allocations, zero Brawl/Wii headers.
namespace tm {
namespace brep {
    enum {
        kFileHdrSize = 32u,
        kChunkHdrSize = 20u,
        kTrailerSize = 16u,
        kChunkFlagDeflate = 1u << 0,
        kPadBytes = 64u,
        kMaxFrmsCount = 600u,
        kMaxSimVersion = 5u,
        kMaxStartFrame = 600u,
        kMaxCdFrames = 600u,
        kMaxTaskLists = 71u,
        kMaxSetupKeyBytes = 640u,
        kPortValuesBytes = 60u,
        kPadLayoutBytes = 45u,
        kMaxCodeMenuLines = 96u,
        kMaxJsonDepth = 16,
        kTagMax = 16u,
        kHoldButtonsMask = 0x0F7Fu,
        kHoldTypeMask = 0x3000u,
        kHoldTypeShift = 12u,
        kCodeMenuClassCompared = 0u,
        kCodeMenuClassOurs = 1u,
        kCodeMenuClassRecorded = 2u
    };

    struct FileHeader {
        u16 major;
        u16 minor;
        u32 hdrSize;
        u8 gameUid[16];
    };

    struct ChunkHeader {
        char tag[4];
        u32 flags;
        u32 storedLen;
        u32 rawLen;
        u32 crc32;
    };

    struct Trailer {
        u32 endgOff;
        u32 lastFrame;
        u32 crc32;
    };

    struct InfoMeta {
        u16 stageId;
        u16 asl;
        u8 isTeams;
        u8 playerCount;
        u8 activeMask;
        u8 pad;
        u8 charKind[4];
        u8 costume[4];
        u8 team[4];
        char tag[4][kTagMax];
        // INFO `startTime` (UTC minutes since 2000-01-01) and `utcOffsetMin`
        // (recorder offset east of UTC); hasStart is 0 when absent.
        u32 startUtcMin;
        s32 utcOffsetMin;
        u8 hasStart;
    };

    // Proleptic Gregorian civil date <-> days since 1970-01-01.
    static inline s32 daysFromCivil(s32 y, u32 m, u32 d)
    {
        y -= m <= 2u ? 1 : 0;
        const s32 era = (y >= 0 ? y : y - 399) / 400;
        const u32 yoe = static_cast<u32>(y - era * 400);
        const u32 doy = (153u * (m > 2u ? m - 3u : m + 9u) + 2u) / 5u + d - 1u;
        const u32 doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
        return era * 146097 + static_cast<s32>(doe) - 719468;
    }

    static inline void civilFromDays(s32 z, s32& y, u32& m, u32& d)
    {
        z += 719468;
        const s32 era = (z >= 0 ? z : z - 146096) / 146097;
        const u32 doe = static_cast<u32>(z - era * 146097);
        const u32 yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
        const u32 doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
        const u32 mp = (5u * doy + 2u) / 153u;
        d = doy - (153u * mp + 2u) / 5u + 1u;
        m = mp < 10u ? mp + 3u : mp - 9u;
        y = static_cast<s32>(yoe) + era * 400 + (m <= 2u ? 1 : 0);
    }

    enum { kDays1970To2000 = 10957 };

    // Parses "YYYY-MM-DDTHH:MM..." (UTC) as minutes since 2000-01-01 00:00.
    static inline bool parseIsoMinutes(const char* s, u32& outMin)
    {
        u32 f[5] = {0u, 0u, 0u, 0u, 0u};
        static const u8 kWidth[5] = {4u, 2u, 2u, 2u, 2u};
        static const char kSep[5] = {'-', '-', 'T', ':', '\0'};
        for (int i = 0; i < 5; i++)
        {
            for (u32 k = 0u; k < kWidth[i]; k++, s++)
            {
                if (*s < '0' || *s > '9') return false;
                f[i] = f[i] * 10u + static_cast<u32>(*s - '0');
            }
            if (kSep[i] != '\0' && *s++ != kSep[i]) return false;
        }
        if (f[0] < 2000u || f[1] < 1u || f[1] > 12u || f[2] < 1u || f[2] > 31u || f[3] > 23u || f[4] > 59u)
        {
            return false;
        }
        s32 days = daysFromCivil(static_cast<s32>(f[0]), f[1], f[2]) - kDays1970To2000;
        outMin = static_cast<u32>(days) * 1440u + f[3] * 60u + f[4];
        return true;
    }

    struct SetpPlayer {
        u8 present;
        u8 charKind;
        u8 costume;      // low 5 bits (0..31)
        u8 altFlags;     // 0x40 (Z-alt, m_colorNo 62) or 0x80 (R-alt, m_colorNo 61)
        u8 team;         // 0xFF when FFA
        u8 hasPortValues;
        u8 pad[2];
        u8 portValues[kPortValuesBytes];
    };

    struct SetpData {
        u32 v;
        u32 sim;
        u32 seed;
        u32 matchIndex;
        u32 startFrame;
        u16 stageKind;
        u16 aslButtons;
        u16 gameIndex;
        u16 holds[4];
        u16 setupKeyLen;
        u16 cdFrom;
        u16 cdCount;
        u8 ports;
        u8 syncTaskOrder;
        u8 hasInit;
        u8 hasSetupKey;
        u8 hasSync;
        u8 hasStartPos;
        u8 hasCd;
        u8 pad;
        u8 init[32];
        u8 setupKey[kMaxSetupKeyBytes];
        SetpPlayer players[4];
        u8 syncGameFrame[24];
        u32 syncApp;
        u32 syncRng[3];
        u32 syncSerial;
        u32 syncStartPos[4];
        u16 cdButtons[kMaxCdFrames][4];
    };

    struct SetupKeyInfo {
        u8 isTeams;
        u8 hasStockControl;
        u8 hazardsOff;
        u8 hasRestoreTail;
        u16 ruleOff;
        u16 hazOff;
        u16 itemOff;
        u16 cmOff;
        u16 codeMenuCount;
        u16 extraTailBytes;
    };

    struct CodeMenuLine {
        u32 addr;
        u32 value;
        u8 cls; // kCodeMenuClass*
        u8 isAutosave;
        u8 pad[2];
    };

    struct FrmsHeader {
        u32 firstFrame;
        u16 count;
        u8 ports;
        u8 reserved;
    };

    struct BrepRecordInput {
        float x;
        float y;
        float cx;
        float cy;
        float l;
        float r;
        u32 buttons;
        u8 press;
        u8 pad[3];
    };

    static inline u16 readLe16(const u8* p)
    {
        return static_cast<u16>(static_cast<u16>(p[0]) | (static_cast<u16>(p[1]) << 8));
    }

    static inline u32 readLe32(const u8* p)
    {
        return static_cast<u32>(p[0]) | (static_cast<u32>(p[1]) << 8)
               | (static_cast<u32>(p[2]) << 16) | (static_cast<u32>(p[3]) << 24);
    }

    static inline u32 readBe32(const u8* p)
    {
        return (static_cast<u32>(p[0]) << 24) | (static_cast<u32>(p[1]) << 16)
               | (static_cast<u32>(p[2]) << 8) | static_cast<u32>(p[3]);
    }

    static inline u16 readBe16(const u8* p)
    {
        return static_cast<u16>((static_cast<u16>(p[0]) << 8) | static_cast<u16>(p[1]));
    }

    static inline bool tagEquals(const char tag[4], const char* four)
    {
        return tag[0] == four[0] && tag[1] == four[1] && tag[2] == four[2] && tag[3] == four[3];
    }

    static inline bool parseFileHeader(const u8* buf, u32 len, FileHeader& out)
    {
        memset(&out, 0, sizeof(out));
        if (buf == NULL || len < kFileHdrSize || !replay::binIsBrepMagic(buf, len))
        {
            return false;
        }
        out.major = readLe16(buf + 8u);
        out.minor = readLe16(buf + 10u);
        out.hdrSize = readLe32(buf + 12u);
        if (out.major != 1u || out.hdrSize < kFileHdrSize || out.hdrSize > 256u)
        {
            return false;
        }
        memcpy(out.gameUid, buf + 16u, 16u);
        return true;
    }

    static inline bool parseChunkHeader(const u8* buf, u32 len, ChunkHeader& out)
    {
        memset(&out, 0, sizeof(out));
        if (buf == NULL || len < kChunkHdrSize)
        {
            return false;
        }
        memcpy(out.tag, buf, 4u);
        out.flags = readLe32(buf + 4u);
        out.storedLen = readLe32(buf + 8u);
        out.rawLen = readLe32(buf + 12u);
        out.crc32 = readLe32(buf + 16u);
        return true;
    }

    static inline bool parseTrailer(const u8* buf, u32 len, Trailer& out)
    {
        memset(&out, 0, sizeof(out));
        if (buf == NULL || len < kTrailerSize)
        {
            return false;
        }
        if (buf[0] != 'B' || buf[1] != 'R' || buf[2] != 'P' || buf[3] != 'T')
        {
            return false;
        }
        out.endgOff = readLe32(buf + 4u);
        out.lastFrame = readLe32(buf + 8u);
        out.crc32 = readLe32(buf + 12u);
        return true;
    }

    // Exact ISO C++ [rand.util.seedseq] for std::seed_seq{seed, matchIndex, "PP+1"}
    // -> generate(out, out+3) with out[0], out[1] masked to 31 bits (verified across
    // MSVC STL, GCC libstdc++, and 2,137/2,137 live CRC-32 frames).
    static inline u32 seedT(u32 x)
    {
        return x ^ (x >> 27);
    }

    static inline void matchSeeds(u32 seed, u32 matchIndex, u32 out[3])
    {
        u32 v[3];
        v[0] = seed;
        v[1] = matchIndex;
        v[2] = 0x50502B31u; // "PP+1"
        out[0] = 0x8B8B8B8Bu;
        out[1] = 0x8B8B8B8Bu;
        out[2] = 0x8B8B8B8Bu;
        for (u32 k = 0u; k < 4u; k++)
        {
            u32 r1 = 1664525u * seedT(out[0] ^ out[1] ^ out[2]);
            u32 r2 = r1 + (k == 0u ? 3u : ((k % 3u) + v[k - 1u]));
            out[(k + 1u) % 3u] += r1;
            out[(k + 2u) % 3u] += r2;
            out[k % 3u] = r2;
        }
        for (u32 k = 4u; k < 7u; k++)
        {
            u32 r3 = 1566083941u * seedT(out[0] + out[1] + out[2]);
            u32 r4 = r3 - (k % 3u);
            out[(k + 1u) % 3u] ^= r3;
            out[(k + 2u) % 3u] ^= r4;
            out[k % 3u] = r4;
        }
        out[0] &= 0x7FFFFFFFu;
        out[1] &= 0x7FFFFFFFu;
    }

    // Endian-independent IEEE 802.3 CRC-32 over u32 words serialized as 4
    // little-endian bytes each (matches Dolphin x86-64/ARM64 host-order CRC).
    static inline u32 crc32LeWords(const u32* words, u32 count)
    {
        u32 crc = 0xFFFFFFFFu;
        for (u32 i = 0u; i < count; i++)
        {
            u32 w = words[i];
            crc = replay::crc32UpdateByte(crc, static_cast<u8>(w & 0xFFu));
            crc = replay::crc32UpdateByte(crc, static_cast<u8>((w >> 8) & 0xFFu));
            crc = replay::crc32UpdateByte(crc, static_cast<u8>((w >> 16) & 0xFFu));
            crc = replay::crc32UpdateByte(crc, static_cast<u8>((w >> 24) & 0xFFu));
        }
        return crc ^ 0xFFFFFFFFu;
    }

    static inline u32 computeFrameChecksum(u32 gameFrame, const u32 rng[3], const u32 fighterFields[4][6])
    {
        u32 fightersCrc = crc32LeWords(&fighterFields[0][0], 24u);
        u32 top[5];
        top[0] = gameFrame;
        top[1] = rng[0];
        top[2] = rng[1];
        top[3] = rng[2];
        top[4] = fightersCrc;
        return crc32LeWords(top, 5u);
    }

    // Walks live P+ Code Menu buffer (`0x804E0000`, `0x2520` B) using Brawl Online's
    // exact 6-rule scanner (excluding "Character Select"), returning 81 lines for
    // P+ 3.2.1 `data.cmnu` / `dnet.cmnu`.
    static inline bool strStartsWith(const char* s, u32 len, const char* prefix)
    {
        u32 i = 0u;
        while (prefix[i] != '\0')
        {
            if (i >= len || s[i] != prefix[i])
            {
                return false;
            }
            i++;
        }
        return true;
    }

    static inline bool strContains(const char* s, u32 len, const char* needle)
    {
        u32 nLen = static_cast<u32>(strlen(needle));
        if (nLen == 0u || nLen > len)
        {
            return false;
        }
        for (u32 i = 0u; i <= len - nLen; i++)
        {
            u32 k = 0u;
            while (k < nLen && s[i + k] == needle[k])
            {
                k++;
            }
            if (k == nLen)
            {
                return true;
            }
        }
        return false;
    }

    static inline u32 scanCodeMenuLines(const u8* base, u32 baseAddr, u32 regionSize,
                                        const u32 slotColourAddrs[4],
                                        CodeMenuLine* out, u32 maxOut)
    {
        if (base == NULL || regionSize < 0x20u)
        {
            return 0u;
        }
        u32 count = 0u;
        for (u32 o = 0u; o + 0x20u <= regionSize; o += 4u)
        {
            const u8* l = base + o;
            u16 size = readBe16(l);
            u8 type = l[2];
            u8 text = l[6];
            if ((size & 3u) != 0u || size < 0x20u || size > 0x400u || o + static_cast<u32>(size) > regionSize)
            {
                continue;
            }
            if (type > 2u || text < 0x1Cu || text >= size)
            {
                continue;
            }
            if (type == 0u)
            {
                u32 options = readBe32(l + 0x18u);
                if (options < baseAddr || options >= baseAddr + regionSize)
                {
                    continue;
                }
            }
            else if (text != 0x20u)
            {
                continue;
            }
            const char* t = reinterpret_cast<const char*>(l + text);
            u32 maxText = static_cast<u32>(size - text);
            if (maxText == 0u)
            {
                continue;
            }
            char c0 = t[0];
            if (!((c0 >= 'A' && c0 <= 'Z') || (c0 >= 'a' && c0 <= 'z')))
            {
                continue;
            }
            u32 pct = 0u;
            bool ok = false;
            for (u32 k = 0u; k < maxText; k++)
            {
                unsigned char ch = static_cast<unsigned char>(t[k]);
                if (ch == '%')
                {
                    pct = k;
                    ok = true;
                    break;
                }
                if (ch < 0x20u || ch > 0x7Eu)
                {
                    break;
                }
            }
            if (!ok || pct == 0u || strContains(t, pct, "Character Select"))
            {
                continue;
            }
            if (out != NULL && count < maxOut)
            {
                u32 lineAddr = baseAddr + o;
                u8 cls = kCodeMenuClassCompared;
                u8 isAuto = 0u;
                if (slotColourAddrs != NULL)
                {
                    for (int p = 0; p < 4; p++)
                    {
                        if (slotColourAddrs[p] == lineAddr)
                        {
                            cls = kCodeMenuClassRecorded;
                            break;
                        }
                    }
                }
                if (strStartsWith(t, pct, "Autosave Replays:"))
                {
                    cls = kCodeMenuClassOurs;
                    isAuto = 1u;
                }
                else if (strStartsWith(t, pct, "Code Menu Activation:"))
                {
                    cls = kCodeMenuClassOurs;
                }
                out[count].addr = lineAddr;
                out[count].value = readBe32(l + 8u);
                out[count].cls = cls;
                out[count].isAutosave = isAuto;
                out[count].pad[0] = 0u;
                out[count].pad[1] = 0u;
            }
            count++;
        }
        return count;
    }

    // Validates `SETP.setup_key` structure and same-build compatibility against
    // `liveCodeMenuCount` (81 on P+ 3.2.1). Returns false on cross-build mismatch.
    static inline bool parseSetupKey(const u8* key, u32 keyLen, u32 liveCodeMenuCount, SetupKeyInfo& out)
    {
        memset(&out, 0, sizeof(out));
        if (key == NULL || keyLen < 0x85u || liveCodeMenuCount == 0u || liveCodeMenuCount > kMaxCodeMenuLines)
        {
            return false;
        }
        u8 isTeams = key[0x0B] != 0u ? 1u : 0u;
        u32 o = 0x20u + 4u * (isTeams != 0u ? 5u : 4u);
        o += 52u; // g_PadConfig (4*12 + 4)
        if (o + 16u > keyLen)
        {
            return false;
        }
        u32 ruleOff = o;
        o += 16u;
        u8 stockCtrl = (key[ruleOff + 5u] == 2u) ? 1u : 0u;
        if (stockCtrl != 0u)
        {
            o += 8u;
        }
        if (o + 17u > keyLen)
        {
            return false;
        }
        u32 hazOff = o;
        u8 hazOffFlag = (key[hazOff] & 0x20u) != 0u ? 1u : 0u;
        o += 1u;
        u32 itemOff = o;
        o += 16u;
        u32 cmOff = o;
        u32 cmBytes = liveCodeMenuCount * 4u;
        if (cmOff > keyLen || cmBytes > keyLen - cmOff)
        {
            return false;
        }
        u32 tail = keyLen - (cmOff + cmBytes);
        // Valid tails: 0 (normal), 24 (desync restore), 84 (special rules),
        // 108 (restore + special), or +1088 All-Star tables.
        bool tailOk = (tail == 0u || tail == 24u || tail == 84u || tail == 108u
                       || tail == 84u + 1088u || tail == 108u + 1088u);
        if (!tailOk)
        {
            return false;
        }
        out.isTeams = isTeams;
        out.hasStockControl = stockCtrl;
        out.hazardsOff = hazOffFlag;
        out.hasRestoreTail = (tail == 24u || tail == 108u || tail == 108u + 1088u) ? 1u : 0u;
        out.ruleOff = static_cast<u16>(ruleOff);
        out.hazOff = static_cast<u16>(hazOff);
        out.itemOff = static_cast<u16>(itemOff);
        out.cmOff = static_cast<u16>(cmOff);
        out.codeMenuCount = static_cast<u16>(liveCodeMenuCount);
        out.extraTailBytes = static_cast<u16>(tail);
        return true;
    }

    static inline void sanitizePortLayout(const u8 portValues[kPortValuesBytes],
                                          const u8 defaultLayout[kPadLayoutBytes],
                                          u8 outLayout[kPadLayoutBytes])
    {
        if ((portValues[0] & 1u) == 0u)
        {
            memcpy(outLayout, defaultLayout, kPadLayoutBytes);
            return;
        }
        for (u32 k = 0u; k < kPadLayoutBytes; k++)
        {
            u8 v = portValues[0x0Cu + k];
            if (k == 0x0Bu || k == 0x2Cu)
            {
                outLayout[k] = static_cast<u8>(v & 0xF0u);
            }
            else if (k == 0x1Fu)
            {
                outLayout[k] = static_cast<u8>(v & 0xC3u);
            }
            else
            {
                outLayout[k] = (v <= 0x0Eu) ? v : defaultLayout[k];
            }
        }
    }

    static inline void sanitizeGcLayoutOnly(const u8 gcLayout[12],
                                            const u8 defaultLayout[kPadLayoutBytes],
                                            u8 outLayout[kPadLayoutBytes])
    {
        memcpy(outLayout, defaultLayout, kPadLayoutBytes);
        for (u32 k = 0u; k < 12u; k++)
        {
            u8 v = gcLayout[k];
            if (k == 0x0Bu)
            {
                outLayout[k] = static_cast<u8>(v & 0xF0u);
            }
            else
            {
                outLayout[k] = (v <= 0x0Eu) ? v : defaultLayout[k];
            }
        }
    }

    // Populates stageKind and missing player slots from SETP.init + SETP.setup_key
    // for `.brep` files recorded without a room `match_setup` block. Sets
    // `hasPortValues = 2` for a 12-byte GC layout slice at +0x0C, or `3` for a
    // Wii Remote pad (setup_key stores a truncated XXH3 hash, not a GC layout).
    static inline void fillMissingSetupFromKey(const SetupKeyInfo& skInfo, SetpData& setp)
    {
        if (setp.stageKind == 0u && setp.hasInit != 0u)
        {
            setp.stageKind = readBe16(setp.init + 0x12u);
        }
        u32 pStride = skInfo.isTeams != 0u ? 5u : 4u;
        u32 cfgBase = 0x20u + 4u * pStride;
        if (cfgBase > setp.setupKeyLen)
        {
            return;
        }
        for (int i = 0; i < 4; i++)
        {
            if (setp.players[i].present != 0u)
            {
                continue;
            }
            const u8* kp = setp.setupKey + 0x20u + static_cast<u32>(i) * pStride;
            if ((setp.ports & (1u << i)) == 0u || kp[0] >= 0x3Eu || kp[1] > 1u)
            {
                continue;
            }
            SetpPlayer& pl = setp.players[i];
            pl.present = 1u;
            pl.charKind = kp[0];
            // setup_key holds raw gmPlayerInitData::m_colorNo (AltZ = 62, AltR = 61 per AltCostume.asm).
            if (kp[3] == 62u)
            {
                pl.costume = 0u;
                pl.altFlags = 0x40u;
            }
            else if (kp[3] == 61u)
            {
                pl.costume = 0u;
                pl.altFlags = 0x80u;
            }
            else
            {
                pl.costume = kp[3];
                pl.altFlags = 0u;
            }
            pl.team = (skInfo.isTeams != 0u) ? kp[4] : 0xFFu;
            if (cfgBase + 52u <= setp.setupKeyLen)
            {
                u8 padByte = setp.setupKey[cfgBase + 48u + static_cast<u32>(i)];
                memset(pl.portValues, 0, sizeof(pl.portValues));
                if (padByte < 4u)
                {
                    pl.portValues[0] = 1u;
                    memcpy(pl.portValues + 0x0Cu, setp.setupKey + cfgBase + static_cast<u32>(padByte) * 12u, 12u);
                    pl.hasPortValues = 2u;
                }
                else if (padByte < 8u)
                {
                    pl.portValues[0x3Bu] = 1u;
                    pl.hasPortValues = 3u;
                }
            }
        }
    }

    static inline bool simVersionSupported(u32 sim)
    {
        return sim >= 1u && sim <= kMaxSimVersion;
    }

    static inline void buildCountdownSlots(u8 ports, const u16 holds[4], u8 outPads[4][kPadBytes])
    {
        memset(outPads, 0, 4u * kPadBytes);
        for (int p = 0; p < 4; p++)
        {
            u8* pad = outPads[p];
            if ((ports & (1u << p)) == 0u)
            {
                pad[0x38] = 0xFFu;
                continue;
            }
            u16 h = static_cast<u16>(holds[p] & kHoldButtonsMask);
            pad[0x02] = static_cast<u8>(h >> 8);
            pad[0x03] = static_cast<u8>(h & 0xFFu);
            pad[0x06] = pad[0x02];
            pad[0x07] = pad[0x03];
            pad[0x38] = 0x00u;
            pad[0x3F] = static_cast<u8>((holds[p] & kHoldTypeMask) >> kHoldTypeShift);
        }
    }

    // ORs per-frame SIM_VERSION 5 live countdown buttons (SETP "cd") into
    // already-built barrier-hold countdown pads for game frame `frame`.
    static inline void applyCountdownLive(u8 ports, u16 cdFrom, u16 cdCount,
                                          const u16 cdButtons[][4], u32 frame,
                                          u8 outPads[4][kPadBytes])
    {
        if (cdFrom == 0u || cdButtons == NULL || frame < static_cast<u32>(cdFrom))
        {
            return;
        }
        u32 idx = frame - static_cast<u32>(cdFrom);
        if (idx >= static_cast<u32>(cdCount))
        {
            return;
        }
        for (int p = 0; p < 4; p++)
        {
            if ((ports & (1u << p)) == 0u)
            {
                continue;
            }
            u16 live = static_cast<u16>(cdButtons[idx][p] & kHoldButtonsMask);
            if (live != 0u)
            {
                u8 hi = static_cast<u8>(live >> 8);
                u8 lo = static_cast<u8>(live & 0xFFu);
                outPads[p][0x02] = static_cast<u8>(outPads[p][0x02] | hi);
                outPads[p][0x03] = static_cast<u8>(outPads[p][0x03] | lo);
                outPads[p][0x06] = static_cast<u8>(outPads[p][0x06] | hi);
                outPads[p][0x07] = static_cast<u8>(outPads[p][0x07] | lo);
            }
        }
    }

    static inline void sanitizeBrepPad(u8 pad[kPadBytes], bool maskStart)
    {
        if (pad[0x39] == 'G' && pad[0x3A] == 'O' && pad[0x3B] == 'N')
        {
            memset(pad, 0, kPadBytes);
            return;
        }
        if ((pad[0x3C] | pad[0x3D] | pad[0x3E]) != 0u || pad[0x3F] > 3u)
        {
            pad[0x3C] = 0u;
            pad[0x3D] = 0u;
            pad[0x3E] = 0u;
            pad[0x3F] = 0u;
        }
        u8 err = pad[0x38];
        if (err != 0x00u && err != 0xFFu && err != 0xFEu && err != 0xFDu)
        {
            pad[0x38] = 0u;
        }
        // Sanitize 6 BE floats at +0x18..+0x2F (non-finite or |f| > 1e6).
        for (u32 off = 0x18u; off <= 0x2Cu; off += 4u)
        {
            u32 bits = readBe32(pad + off);
            u32 exp = (bits >> 23) & 0xFFu;
            // 1e6f = 0x49742400 -> exp >= 0x92 and abs > 0x49742400, or NaN/Inf (exp == 0xFF).
            if (exp == 0xFFu || (bits & 0x7FFFFFFFu) > 0x49742400u)
            {
                pad[off + 0u] = 0u;
                pad[off + 1u] = 0u;
                pad[off + 2u] = 0u;
                pad[off + 3u] = 0u;
            }
        }
        if (maskStart)
        {
            pad[0x02] = static_cast<u8>(pad[0x02] & ~0x10u);
            pad[0x06] = static_cast<u8>(pad[0x06] & ~0x10u);
        }
    }

    static inline bool isWiiBrepPad(const u8 pad[kPadBytes])
    {
        return pad[0x3C] == 0u && pad[0x3D] == 0u && pad[0x3E] == 0u
               && pad[0x3F] >= 1u && pad[0x3F] <= 3u;
    }

    // Decodes an inflated `FRMS` payload (port-major XOR-delta 64 B pads + LE
    // checksums) into frame-major `outPads[frame * 4 * 64 + port * 64]`.
    static inline bool decodeFrmsChunk(const u8* raw, u32 rawLen, FrmsHeader& hdr,
                                       u8* outPads, u32 maxFrames, u32* outChecksums)
    {
        memset(&hdr, 0, sizeof(hdr));
        if (raw == NULL || outPads == NULL || rawLen < 8u)
        {
            return false;
        }
        hdr.firstFrame = readLe32(raw + 0u);
        hdr.count = readLe16(raw + 4u);
        hdr.ports = raw[6];
        hdr.reserved = raw[7];
        if (hdr.count == 0u || hdr.count > maxFrames || hdr.count > kMaxFrmsCount
            || hdr.ports == 0u || (hdr.ports & ~0x0Fu) != 0u)
        {
            return false;
        }
        u32 activePorts = 0u;
        for (int p = 0; p < 4; p++)
        {
            if ((hdr.ports & (1u << p)) != 0u)
            {
                activePorts++;
            }
        }
        u32 padBytesTotal = activePorts * static_cast<u32>(hdr.count) * kPadBytes;
        u32 crcBytesTotal = static_cast<u32>(hdr.count) * 4u;
        if (padBytesTotal > rawLen - 8u || crcBytesTotal > (rawLen - 8u) - padBytesTotal)
        {
            return false;
        }
        u32 off = 8u;
        for (int p = 0; p < 4; p++)
        {
            if ((hdr.ports & (1u << p)) == 0u)
            {
                for (u32 f = 0u; f < static_cast<u32>(hdr.count); f++)
                {
                    u8* dst = outPads + (f * 4u + static_cast<u32>(p)) * kPadBytes;
                    memset(dst, 0, kPadBytes);
                    dst[0x38] = 0xFFu;
                }
                continue;
            }
            for (u32 f = 0u; f < static_cast<u32>(hdr.count); f++)
            {
                u8* dst = outPads + (f * 4u + static_cast<u32>(p)) * kPadBytes;
                if (f == 0u)
                {
                    memcpy(dst, raw + off, kPadBytes);
                }
                else
                {
                    const u8* prev = outPads + ((f - 1u) * 4u + static_cast<u32>(p)) * kPadBytes;
                    for (u32 k = 0u; k < kPadBytes; k++)
                    {
                        dst[k] = static_cast<u8>(raw[off + k] ^ prev[k]);
                    }
                }
                off += kPadBytes;
            }
        }
        if (outChecksums != NULL)
        {
            for (u32 f = 0u; f < static_cast<u32>(hdr.count); f++)
            {
                outChecksums[f] = readLe32(raw + off + f * 4u);
            }
        }
        return true;
    }

    // Computes the next unconsumed .brep FRMS index matching Watch playback's
    // `nextFc = curFc + 1; replayIdx = nextFc - startFrame` convention.
    static inline u32 nextReplayIdx(u32 curFc, u32 startFrame)
    {
        u32 nextFc = curFc + 1u;
        return nextFc >= startFrame ? (nextFc - startFrame) : 0u;
    }

    // Maps fighter slot playerNo (0..3) to its recorded FRMS chunk slot (0..3)
    // via SETP portPad[playerNo] (& 3), or -1 if absent/out of range.
    static inline int resolveBrepChunkSlot(int playerNo, const u8 portPad[4])
    {
        if (playerNo < 0 || playerNo >= 4)
        {
            return -1;
        }
        if (portPad == NULL)
        {
            return playerNo;
        }
        u8 pp = portPad[playerNo];
        return (pp < 8u) ? static_cast<int>(pp & 3u) : -1;
    }

    // Collision-free player <-> hardware/virtual pad slot assignment during
    // .brep Takeover so non-human Original Inputs fighters run natively through
    // Brawl's gfPadSystem / ipSwitch / ipPadConfig / IpHuman pipeline.
    struct TakeoverPadPlan {
        u8 playerToPort[4]; // ipPadConfig +0xB5 (0..7, or 0xFF if none)
        s32 portToPlayer[8]; // ipPadConfig +0x18C (0..3, or -1 if none)
        u8 replayMask;      // bit p = fighter p fed natively from .brep pads
        u8 replaySlot[4];   // virtual pad slot (0..7) per replay fighter, else 0xFF
        u8 replaySlotMask;  // bit s (0..7) = pad buffer slot s is .brep-injected
    };

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static inline void planTakeoverPadMap(u8 targetMask, const u8 humanPort[4], u8 replayWantMask,
                                          const u8 recPortPad[4], TakeoverPadPlan& out)
    {
        memset(&out, 0xFF, sizeof(out));
        out.replayMask = 0u;
        out.replaySlotMask = 0u;
        u8 usedSlots = 0u;
        for (int p = 0; p < 4; p++)
        {
            if ((targetMask & (1u << p)) != 0u && humanPort[p] < 8u && out.portToPlayer[humanPort[p]] < 0)
            {
                u8 s = humanPort[p];
                out.playerToPort[p] = s;
                out.portToPlayer[s] = static_cast<s32>(p);
                usedSlots |= static_cast<u8>(1u << s);
            }
        }
        for (int p = 0; p < 4; p++)
        {
            if ((replayWantMask & (1u << p)) == 0u || (targetMask & (1u << p)) != 0u
                || out.playerToPort[p] != 0xFFu)
            {
                continue;
            }
            u8 rp = (recPortPad != NULL) ? recPortPad[p] : static_cast<u8>(p);
            if (rp >= 8u)
            {
                continue;
            }
            u8 base = (rp >= 4u) ? 4u : 0u;
            u8 slot = ((usedSlots & (1u << rp)) == 0u) ? rp : 0xFFu;
            for (u8 cand = base; slot == 0xFFu && cand < base + 4u; cand++)
            {
                if ((usedSlots & (1u << cand)) == 0u)
                {
                    slot = cand;
                }
            }
            if (slot < 8u)
            {
                usedSlots |= static_cast<u8>(1u << slot);
                out.playerToPort[p] = slot;
                out.portToPlayer[slot] = static_cast<s32>(p);
                out.replayMask |= static_cast<u8>(1u << p);
                out.replaySlot[p] = slot;
                out.replaySlotMask |= static_cast<u8>(1u << slot);
            }
        }
    }

    static inline float brepNormStick(s8 v)
    {
        // Brawl GC hardware stick deadzone (|v| < 15 -> 0).
        if (v > -15 && v < 15) return 0.0f;
        if (v >= 80) return 1.0f;
        if (v <= -80) return -1.0f;
        return static_cast<float>(v) * 0.0125f;
    }

    static inline float brepNormTrig(u8 a, bool dig)
    {
        if (a == 0u) return dig ? 1.0f : 0.0f;
        return a >= 150u ? 1.0f : (static_cast<float>(a) * (1.0f / 150.0f));
    }

    // Namespace-scope lookup tables (never inside inline functions, avoiding
    // weak @LOCAL@ symbols under MWCC).
    static const u16 kBrepActionBits[13] = {
        0x0001u, // 0x00 Attack
        0x0002u, // 0x01 Special
        0x0004u, // 0x02 Jump
        0x0008u, // 0x03 Shield / Guard
        0x0009u, // 0x04 Grab (Attack | Guard)
        0x0000u, // 0x05 Smash (C-Stick only)
        0x0000u, // 0x06 Up Smash (Nunchuk)
        0x0000u, // 0x07 Side Smash (Nunchuk)
        0x0000u, // 0x08 Down Smash (Nunchuk)
        0x0000u, // 0x09 Taunt (Wiimote)
        0x0400u, // 0x0A Up Taunt
        0x0800u, // 0x0B Side Taunt
        0x1000u  // 0x0C Down Taunt
    };
    static const u8 kBrepDefaultGcLayout[12] = {
        0x03u, 0x03u, 0x04u, 0x0Au, 0x0Bu, 0x0Cu, 0x00u, 0x01u, 0x05u, 0x02u, 0x02u, 0x80u
    };
    static const u16 kBrepGcRawBit[9] = {
        0x0010u, 0x0008u, 0x0001u, 0x0002u, 0x0004u, 0x0100u, 0x0200u, 0x0800u, 0x0400u
    };
    static const u8 kBrepGcLayIdx[9] = {2u, 3u, 4u, 4u, 5u, 6u, 7u, 9u, 10u};

    // Maps Brawl/P+ GC padLayout action code (0x00..0x0E) to ipPadButton bitmask.
    static inline u32 brepActionToIpButton(u8 action, u32 sideTauntBit)
    {
        if (action == 0x0Bu)
        {
            return sideTauntBit;
        }
        return (action <= 0x0Cu) ? static_cast<u32>(kBrepActionBits[action]) : 0u;
    }

    // Direct 64 B `gfPadStatus` -> `record::Input` conversion (used for Export
    // Moment .tmr slices). When `gcLayout` is non-NULL, applies Brawl/P+'s
    // 12-byte GC custom control mapping (0=L, 1=R, 2=Z, 3=DUp, 4=DL/DR,
    // 5=DDown, 6=A, 7=B, 8=C-Stick, 9=Y, 10=X, 11=Tap Jump flag 0x80).
    static inline void brepPadToRecordInput(const u8 pad[kPadBytes], bool& prevCActive,
                                            float& prevL, float& prevR, BrepRecordInput& out,
                                            const u8* gcLayout = NULL)
    {
        memset(&out, 0, sizeof(out));
        if (pad[0x38] != 0u)
        {
            prevCActive = false;
            prevL = 0.0f;
            prevR = 0.0f;
            return;
        }
        const u8* lay = (gcLayout != NULL) ? gcLayout : kBrepDefaultGcLayout;
        u32 raw = readBe32(pad);
        s8 cx = static_cast<s8>(pad[0x32]);
        s8 cy = static_cast<s8>(pad[0x33]);
        bool digL = (raw & 0x0040u) != 0u;
        bool digR = (raw & 0x0020u) != 0u;

        out.x = brepNormStick(static_cast<s8>(pad[0x30]));
        out.y = brepNormStick(static_cast<s8>(pad[0x31]));
        out.cx = brepNormStick(static_cast<s8>(pad[0x32]));
        out.cy = brepNormStick(static_cast<s8>(pad[0x33]));
        u8 actL = lay[0];
        u8 actR = lay[1];
        out.l = (actL == 0x03u) ? brepNormTrig(pad[0x34], digL) : 0.0f;
        out.r = (actR == 0x03u) ? brepNormTrig(pad[0x35], digR) : 0.0f;

        // Tap Jump flag (ipPadButton::MASK_FLICK_JUMP, CSSCustomControls.asm:388,564).
        u32 btns = ((lay[11] & 0x80u) != 0u) ? 0x8000u : 0u;
        // Light L/R presses (>= 45 when not Shield, ButtonPresses.asm:141-162).
        if (digL || pad[0x34] >= (actL == 0x03u ? 1u : 45u))
        {
            btns |= brepActionToIpButton(actL, 0x0800u);
        }
        if (digR || pad[0x35] >= (actR == 0x03u ? 1u : 45u))
        {
            btns |= brepActionToIpButton(actR, 0x0800u);
        }
        for (int i = 0; i < 9; i++)
        {
            if ((raw & kBrepGcRawBit[i]) != 0u)
            {
                u32 side = (i == 2) ? 0x2800u : ((i == 3) ? 0x4800u : 0x0800u);
                btns |= brepActionToIpButton(lay[kBrepGcLayIdx[i]], side);
            }
        }
        // P+ C-Stick radius^2 >= 2500 threshold (CStick.asm:378) and custom C-Stick modes.
        s32 cMag2 = static_cast<s32>(cx) * static_cast<s32>(cx) + static_cast<s32>(cy) * static_cast<s32>(cy);
        bool cAct = (cMag2 >= 2500);
        bool cEdge = cAct && !prevCActive;
        u8 cActCode = lay[8];
        if (cAct)
        {
            float ovScale = 0.0f;
            if (cActCode == 0x05u) // Smash (default)
            {
                btns |= cEdge ? 0x0121u : 0x0100u;
                ovScale = 1.0f;
            }
            else if (cActCode == 0x0Cu || cActCode == 0x00u) // Tilt / Attack (CStick.asm:265-285)
            {
                if (cEdge)
                {
                    btns |= 0x0001u;
                    ovScale = (cActCode == 0x0Cu) ? 0.502f : 0.35f;
                }
            }
            else if (cActCode == 0x0Bu) // Charge Smash (CStick.asm:250-263)
            {
                btns |= 0x0021u;
                ovScale = 1.0f;
            }
            else if (cActCode == 0x0Au) // Taunt Stick (CStick.asm:221-248)
            {
                btns |= (cx >= 75) ? 0x49C0u : ((cx <= -75) ? 0x2940u : ((cy >= 0) ? 0x0580u : 0x1100u));
            }
            else if (cActCode != 0x0Eu)
            {
                if (cActCode == 0x01u) ovScale = 1.0f;
                btns |= brepActionToIpButton(cActCode, 0x0800u);
            }
            if (cEdge && ovScale > 0.0f)
            {
                out.x = out.cx * ovScale;
                out.y = out.cy * ovScale;
            }
        }
        prevCActive = cAct;
        out.buttons = btns;

        bool lOn = (out.l >= 0.3f);
        bool rOn = (out.r >= 0.3f);
        out.press = (!lOn && !rOn) ? 0u : (((lOn && prevL < 0.3f) || (rOn && prevR < 0.3f)) ? 1u : 2u);
        prevL = out.l;
        prevR = out.r;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // --- Minimal zero-alloc, non-recursive JSON scanner for INFO & SETP ---
    struct JsonCursor {
        const char* p;
        const char* end;
    };

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static inline void jsonSkipWs(JsonCursor& c)
    {
        while (c.p < c.end)
        {
            char ch = *c.p;
            if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n')
            {
                c.p++;
            }
            else
            {
                break;
            }
        }
    }

    static inline bool jsonReadString(JsonCursor& c, char* out, u32 cap, u32* outLen)
    {
        jsonSkipWs(c);
        if (c.p >= c.end || *c.p != '"')
        {
            return false;
        }
        c.p++;
        u32 n = 0u;
        while (c.p < c.end)
        {
            char ch = *c.p++;
            if (ch == '"')
            {
                if (out != NULL && cap > 0u)
                {
                    out[n < cap ? n : cap - 1u] = '\0';
                }
                if (outLen != NULL)
                {
                    *outLen = n;
                }
                return true;
            }
            if (ch == '\\')
            {
                if (c.p >= c.end)
                {
                    return false;
                }
                char esc = *c.p++;
                if (esc == 'u')
                {
                    if (c.end - c.p < 4)
                    {
                        return false;
                    }
                    c.p += 4;
                    ch = '?';
                }
                else if (esc == 'n') ch = '\n';
                else if (esc == 'r') ch = '\r';
                else if (esc == 't') ch = '\t';
                else ch = esc;
            }
            if (out != NULL && n + 1u < cap)
            {
                out[n] = ch;
            }
            n++;
        }
        return false;
    }

    static inline bool jsonReadStringSpan(JsonCursor& c, const char*& outStart, u32& outLen)
    {
        jsonSkipWs(c);
        if (c.p >= c.end || *c.p != '"')
        {
            return false;
        }
        c.p++;
        outStart = c.p;
        while (c.p < c.end)
        {
            char ch = *c.p++;
            if (ch == '"')
            {
                outLen = static_cast<u32>((c.p - 1) - outStart);
                return true;
            }
            if (ch == '\\')
            {
                if (c.p >= c.end)
                {
                    return false;
                }
                c.p++;
            }
        }
        return false;
    }

    static inline bool jsonReadU32(JsonCursor& c, u32& out)
    {
        jsonSkipWs(c);
        if (c.p >= c.end || *c.p < '0' || *c.p > '9')
        {
            return false;
        }
        u32 v = 0u;
        while (c.p < c.end && *c.p >= '0' && *c.p <= '9')
        {
            u32 d = static_cast<u32>(*c.p - '0');
            if (v > 429496729u || (v == 429496729u && d > 5u))
            {
                return false;
            }
            v = v * 10u + d;
            c.p++;
        }
        // Accept exact integer floats (e.g. "6.0"); reject non-zero fractions or exponents.
        if (c.p < c.end && *c.p == '.')
        {
            c.p++;
            if (c.p >= c.end || *c.p < '0' || *c.p > '9')
            {
                return false;
            }
            while (c.p < c.end && *c.p == '0') c.p++;
            if (c.p < c.end && *c.p >= '1' && *c.p <= '9')
            {
                return false;
            }
        }
        if (c.p < c.end && (*c.p == 'e' || *c.p == 'E'))
        {
            return false;
        }
        out = v;
        return true;
    }

    // Signed 32-bit JSON integer reader (used for signed fields such as utcOffsetMin).
    static inline bool jsonReadS32(JsonCursor& c, s32& out)
    {
        jsonSkipWs(c);
        bool neg = false;
        if (c.p < c.end && *c.p == '-')
        {
            neg = true;
            c.p++;
            if (c.p >= c.end || *c.p < '0' || *c.p > '9')
            {
                return false;
            }
        }
        u32 mag = 0u;
        if (!jsonReadU32(c, mag))
        {
            return false;
        }
        if (neg)
        {
            if (mag > 0x80000000u)
            {
                return false;
            }
            out = (mag == 0x80000000u) ? static_cast<s32>(0x80000000u) : -static_cast<s32>(mag);
        }
        else
        {
            if (mag > 0x7FFFFFFFu)
            {
                return false;
            }
            out = static_cast<s32>(mag);
        }
        return true;
    }

    static inline bool jsonReadBool(JsonCursor& c, u8& out)
    {
        jsonSkipWs(c);
        if (c.end - c.p >= 4 && c.p[0] == 't' && c.p[1] == 'r' && c.p[2] == 'u' && c.p[3] == 'e')
        {
            c.p += 4;
            out = 1u;
            return true;
        }
        if (c.end - c.p >= 5 && c.p[0] == 'f' && c.p[1] == 'a' && c.p[2] == 'l' && c.p[3] == 's' && c.p[4] == 'e')
        {
            c.p += 5;
            out = 0u;
            return true;
        }
        return false;
    }

    // Iterative (non-recursive) JSON value skipper with strict nesting cap so
    // deeply nested adversarial input can never overflow the PowerPC stack.
    static inline bool jsonSkipValue(JsonCursor& c)
    {
        jsonSkipWs(c);
        if (c.p >= c.end)
        {
            return false;
        }
        char ch = *c.p;
        if (ch == '"')
        {
            return jsonReadString(c, NULL, 0u, NULL);
        }
        if (ch != '{' && ch != '[')
        {
            // Primitive: number, true, false, null.
            const char* start = c.p;
            while (c.p < c.end)
            {
                char t = *c.p;
                if (t == ',' || t == '}' || t == ']' || t == ' ' || t == '\t' || t == '\r' || t == '\n')
                {
                    break;
                }
                c.p++;
            }
            return c.p > start;
        }
        int depth = 0;
        while (c.p < c.end)
        {
            char t = *c.p;
            if (t == '"')
            {
                if (!jsonReadString(c, NULL, 0u, NULL))
                {
                    return false;
                }
                continue;
            }
            c.p++;
            if (t == '{' || t == '[')
            {
                depth++;
                if (depth > kMaxJsonDepth)
                {
                    return false;
                }
            }
            else if (t == '}' || t == ']')
            {
                depth--;
                if (depth == 0)
                {
                    return true;
                }
                if (depth < 0)
                {
                    return false;
                }
            }
        }
        return false;
    }

    static inline int hexNibble(char ch)
    {
        if (ch >= '0' && ch <= '9') return ch - '0';
        if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
        if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
        return -1;
    }

    static inline bool parseHexSpan(const char* hex, u32 hexLen, u8* out, u32 outCap, u32& outLen)
    {
        outLen = 0u;
        if (hex == NULL || out == NULL || (hexLen & 1u) != 0u || (hexLen >> 1) > outCap)
        {
            return false;
        }
        u32 n = hexLen >> 1;
        for (u32 i = 0u; i < n; i++)
        {
            int hi = hexNibble(hex[i * 2u]);
            int lo = hexNibble(hex[i * 2u + 1u]);
            if (hi < 0 || lo < 0)
            {
                return false;
            }
            out[i] = static_cast<u8>((hi << 4) | lo);
        }
        outLen = n;
        return true;
    }

    static inline bool jsonConsumeChar(JsonCursor& c, char want)
    {
        jsonSkipWs(c);
        if (c.p >= c.end || *c.p != want)
        {
            return false;
        }
        c.p++;
        return true;
    }

    // Returns 1 before next object/array item, 0 on closing `closeCh`, -1 on error/EOF.
    static inline int jsonNextItem(JsonCursor& c, bool& first, char closeCh)
    {
        jsonSkipWs(c);
        if (c.p >= c.end) return -1;
        if (*c.p == closeCh)
        {
            c.p++;
            return 0;
        }
        if (!first && !jsonConsumeChar(c, ',')) return -1;
        first = false;
        return 1;
    }

    // Returns 1 when key+':' was read, 0 on closing '}', -1 on error/EOF.
    static inline int jsonNextKey(JsonCursor& c, bool& first, char* key, u32 cap)
    {
        int st = jsonNextItem(c, first, '}');
        if (st <= 0) return st;
        return (jsonReadString(c, key, cap, NULL) && jsonConsumeChar(c, ':')) ? 1 : -1;
    }

    // Returns 1 before next array element, 0 on closing ']', -1 on error/EOF.
    static inline int jsonNextElem(JsonCursor& c, bool& first)
    {
        return jsonNextItem(c, first, ']');
    }

    static inline bool jsonReadU32Array(JsonCursor& c, u32* dst, u32 count)
    {
        if (!jsonConsumeChar(c, '[')) return false;
        for (u32 i = 0u; i < count; i++)
        {
            if (i > 0u && !jsonConsumeChar(c, ',')) return false;
            if (!jsonReadU32(c, dst[i])) return false;
        }
        return jsonConsumeChar(c, ']');
    }

    static inline void sanitizeAsciiTag(const char* in, char out[kTagMax])
    {
        u32 n = 0u;
        for (u32 i = 0u; in[i] != '\0' && n + 1u < kTagMax; i++)
        {
            unsigned char ch = static_cast<unsigned char>(in[i]);
            if (ch >= 0x20u && ch <= 0x7Eu && ch != '%')
            {
                out[n++] = static_cast<char>(ch);
            }
        }
        while (n > 0u && out[n - 1u] == ' ')
        {
            n--;
        }
        out[n] = '\0';
    }

    // Brawl's overhead fighter name tag (gmPlayerInitData +0x0C) holds 5 UTF-16BE chars + NUL.
    enum {
        kNameTagChars = 5u,
        kNameTagBytes = 12u
    };

    // Maps characters absent from font_hira (which otherwise render as white cells) to
    // fullwidth forms or lookalikes present in Brawl's font; strips '%' and control chars.
    static inline u16 nameTagChar(u16 c)
    {
        switch (c)
        {
            case '#': case '$': case '(': case ')': case '^': case '_':
                return static_cast<u16>(c + 0xFEE0u);
            case '*': return 0x00D7u;
            case '[': case '{': return 0xFF08u;
            case ']': case '}': return 0xFF09u;
            case '<': return 0x2190u;
            case '>': return 0x2192u;
            case '|': return 'l';
            case '\\': return '/';
            case '`': return '\'';
            default:
                return (c < 0x20u || c == '%' || c == 0x7Fu) ? static_cast<u16>(' ') : c;
        }
    }

    // Writes UTF-16BE overhead name tag: played tag from portValues (flags bit 0, UTF-16BE
    // at +0x02) when present, else first 5 ASCII chars of INFO displayName.
    static inline void writeNameTag(u8 out[kNameTagBytes], const u8* portValues, u8 hasPortValues, const char* name)
    {
        memset(out, 0, kNameTagBytes);
        u32 n = 0u;
        if (hasPortValues == 1u && portValues != NULL && (portValues[0] & 1u) != 0u)
        {
            for (; n < kNameTagChars; n++)
            {
                u16 c = readBe16(portValues + 0x02u + n * 2u);
                if (c == 0u) break;
                c = nameTagChar(c);
                out[n * 2u] = static_cast<u8>(c >> 8);
                out[n * 2u + 1u] = static_cast<u8>(c);
            }
            if (n > 0u) return;
        }
        for (n = 0u; name != NULL && n < kNameTagChars && name[n] != '\0'; n++)
        {
            u8 ch = static_cast<u8>(name[n]);
            u16 c = nameTagChar(ch <= 0x7Eu ? ch : static_cast<u16>(' '));
            out[n * 2u] = static_cast<u8>(c >> 8);
            out[n * 2u + 1u] = static_cast<u8>(c);
        }
    }

    // Parses `.brep` `INFO` chunk JSON for fast Vault metadata listing.
    static inline bool parseInfoJson(const char* json, u32 len, InfoMeta& out)
    {
        memset(&out, 0, sizeof(out));
        memset(out.team, 0xFF, sizeof(out.team));
        if (json == NULL || len == 0u)
        {
            return false;
        }
        JsonCursor c;
        c.p = json;
        c.end = json + len;
        if (!jsonConsumeChar(c, '{'))
        {
            return false;
        }
        bool first = true;
        char key[24];
        int st;
        while ((st = jsonNextKey(c, first, key, sizeof(key))) > 0)
        {
            if (strcmp(key, "stageId") == 0)
            {
                u32 v = 0u;
                if (!jsonReadU32(c, v)) return false;
                out.stageId = static_cast<u16>(v);
            }
            else if (strcmp(key, "asl") == 0)
            {
                u32 v = 0u;
                if (!jsonReadU32(c, v)) return false;
                out.asl = static_cast<u16>(v);
            }
            else if (strcmp(key, "startTime") == 0)
            {
                char iso[32];
                if (!jsonReadString(c, iso, sizeof(iso), NULL)) return false;
                out.hasStart = parseIsoMinutes(iso, out.startUtcMin) ? 1u : 0u;
            }
            else if (strcmp(key, "utcOffsetMin") == 0)
            {
                s32 off = 0;
                if (!jsonReadS32(c, off)) return false;
                out.utcOffsetMin = (off >= -14 * 60 && off <= 14 * 60) ? off : 0;
            }
            else if (strcmp(key, "isTeams") == 0)
            {
                if (!jsonReadBool(c, out.isTeams)) return false;
            }
            else if (strcmp(key, "players") == 0)
            {
                if (!jsonConsumeChar(c, '[')) return false;
                bool pFirst = true;
                u32 fallbackIdx = 0u;
                int pst;
                while ((pst = jsonNextElem(c, pFirst)) > 0)
                {
                    if (!jsonConsumeChar(c, '{')) return false;
                    u32 portNum = fallbackIdx + 1u;
                    u32 charId = 0u;
                    u32 cost = 0u;
                    u8 teamVal = 0xFFu;
                    char nameBuf[kTagMax];
                    nameBuf[0] = '\0';
                    bool fFirst = true;
                    char pk[20];
                    int fst;
                    while ((fst = jsonNextKey(c, fFirst, pk, sizeof(pk))) > 0)
                    {
                        if (strcmp(pk, "port") == 0)
                        {
                            if (!jsonReadU32(c, portNum)) return false;
                        }
                        else if (strcmp(pk, "characterId") == 0)
                        {
                            if (!jsonReadU32(c, charId)) return false;
                        }
                        else if (strcmp(pk, "costume") == 0)
                        {
                            if (!jsonReadU32(c, cost)) return false;
                        }
                        else if (strcmp(pk, "displayName") == 0)
                        {
                            char tmp[kTagMax];
                            if (!jsonReadString(c, tmp, sizeof(tmp), NULL)) return false;
                            sanitizeAsciiTag(tmp, nameBuf);
                        }
                        else if (strcmp(pk, "teamId") == 0)
                        {
                            jsonSkipWs(c);
                            if (c.p < c.end && *c.p >= '0' && *c.p <= '9')
                            {
                                u32 tv = 0u;
                                if (!jsonReadU32(c, tv)) return false;
                                teamVal = static_cast<u8>(tv);
                            }
                            else if (!jsonSkipValue(c))
                            {
                                return false;
                            }
                        }
                        else if (!jsonSkipValue(c))
                        {
                            return false;
                        }
                    }
                    if (fst < 0) return false;
                    u32 slot = (portNum >= 1u && portNum <= 4u) ? (portNum - 1u) : fallbackIdx;
                    if (slot < 4u && (out.activeMask & (1u << slot)) == 0u)
                    {
                        out.activeMask |= static_cast<u8>(1u << slot);
                        out.charKind[slot] = static_cast<u8>(charId);
                        out.costume[slot] = static_cast<u8>(cost);
                        out.team[slot] = teamVal;
                        memcpy(out.tag[slot], nameBuf, kTagMax);
                        out.playerCount++;
                    }
                    fallbackIdx++;
                }
                if (pst < 0) return false;
            }
            else if (!jsonSkipValue(c))
            {
                return false;
            }
        }
        return st == 0 && out.playerCount > 0u;
    }

    static inline bool parseSetpMatchSetup(JsonCursor& c, SetpData& out)
    {
        if (!jsonConsumeChar(c, '{')) return false;
        bool first = true;
        char k[16];
        int st;
        while ((st = jsonNextKey(c, first, k, sizeof(k))) > 0)
        {
            if (strcmp(k, "asl") == 0)
            {
                u32 v = 0u;
                if (!jsonReadU32(c, v)) return false;
                out.aslButtons = static_cast<u16>(v);
            }
            else if (strcmp(k, "stage") == 0)
            {
                u32 v = 0u;
                if (!jsonReadU32(c, v)) return false;
                out.stageKind = static_cast<u16>(v);
            }
            else if (strcmp(k, "game") == 0)
            {
                u32 v = 0u;
                if (!jsonReadU32(c, v)) return false;
                out.gameIndex = static_cast<u16>(v);
            }
            else if (strcmp(k, "players") == 0)
            {
                if (!jsonConsumeChar(c, '[')) return false;
                bool pFirst = true;
                u32 idx = 0u;
                int pst;
                while ((pst = jsonNextElem(c, pFirst)) > 0)
                {
                    if (!jsonConsumeChar(c, '[')) return false;
                    u32 charId = 0u, costAlt = 0u, teamVal = 0xFFu, portIdx = idx;
                    const char* pvSpan = NULL;
                    u32 pvSpanLen = 0u;
                    if (!jsonReadU32(c, charId) || !jsonConsumeChar(c, ',')
                        || !jsonReadU32(c, costAlt) || !jsonConsumeChar(c, ',')
                        || !jsonReadStringSpan(c, pvSpan, pvSpanLen))
                    {
                        return false;
                    }
                    jsonSkipWs(c);
                    if (c.p < c.end && *c.p == ',')
                    {
                        c.p++;
                        if (!jsonReadU32(c, teamVal) || !jsonConsumeChar(c, ',') || !jsonReadU32(c, portIdx))
                        {
                            return false;
                        }
                    }
                    if (!jsonConsumeChar(c, ']')) return false;
                    if (portIdx < 4u)
                    {
                        SetpPlayer& pl = out.players[portIdx];
                        pl.present = 1u;
                        pl.charKind = static_cast<u8>(charId);
                        pl.costume = static_cast<u8>(costAlt & 0x1Fu);
                        pl.altFlags = static_cast<u8>(costAlt & 0xC0u);
                        pl.team = static_cast<u8>(teamVal);
                        u32 pvLen = 0u;
                        if (pvSpanLen == kPortValuesBytes * 2u
                            && parseHexSpan(pvSpan, pvSpanLen, pl.portValues, kPortValuesBytes, pvLen)
                            && pvLen == kPortValuesBytes)
                        {
                            pl.hasPortValues = 1u;
                        }
                    }
                    idx++;
                }
                if (pst < 0) return false;
            }
            else if (!jsonSkipValue(c))
            {
                return false;
            }
        }
        return st == 0;
    }

    static inline bool parseSetpSync(JsonCursor& c, SetpData& out)
    {
        if (!jsonConsumeChar(c, '{')) return false;
        bool first = true;
        bool gotGf = false, gotRng = false;
        char k[16];
        int st;
        while ((st = jsonNextKey(c, first, k, sizeof(k))) > 0)
        {
            if (strcmp(k, "app") == 0)
            {
                if (!jsonReadU32(c, out.syncApp)) return false;
            }
            else if (strcmp(k, "serial") == 0)
            {
                if (!jsonReadU32(c, out.syncSerial)) return false;
            }
            else if (strcmp(k, "game_frame") == 0)
            {
                const char* sp = NULL;
                u32 sl = 0u, dec = 0u;
                if (!jsonReadStringSpan(c, sp, sl)
                    || !parseHexSpan(sp, sl, out.syncGameFrame, sizeof(out.syncGameFrame), dec) || dec != 24u)
                {
                    return false;
                }
                gotGf = true;
            }
            else if (strcmp(k, "rng") == 0)
            {
                if (!jsonReadU32Array(c, out.syncRng, 3u)) return false;
                gotRng = true;
            }
            else if (strcmp(k, "start_pos") == 0)
            {
                if (!jsonReadU32Array(c, out.syncStartPos, 4u)) return false;
                out.hasStartPos = 1u;
            }
            else if (!jsonSkipValue(c))
            {
                return false;
            }
        }
        if (st < 0) return false;
        out.hasSync = (gotGf && gotRng) ? 1u : 0u;
        return true;
    }

    // Parses SETP "cd" live countdown buttons: {"from": N, "a": [[v,n,...], ...]}.
    // Final range checks against start_frame run at the end of parseSetpJson since
    // keys may appear in any order ("cd" sorts before "start_frame").
    static inline bool parseSetpCd(JsonCursor& c, SetpData& out)
    {
        if (out.hasCd != 0u || !jsonConsumeChar(c, '{')) return false;
        bool first = true;
        bool gotFrom = false, gotA = false;
        u32 fromVal = 0u;
        char k[12];
        int st;
        while ((st = jsonNextKey(c, first, k, sizeof(k))) > 0)
        {
            if (strcmp(k, "from") == 0)
            {
                if (gotFrom || !jsonReadU32(c, fromVal)) return false;
                gotFrom = true;
            }
            else if (strcmp(k, "a") == 0)
            {
                if (gotA || !jsonConsumeChar(c, '[')) return false;
                for (int p = 0; p < 4; p++)
                {
                    if (p > 0 && !jsonConsumeChar(c, ',')) return false;
                    if (!jsonConsumeChar(c, '[')) return false;
                    u32 fIdx = 0u;
                    bool rFirst = true;
                    int rst;
                    while ((rst = jsonNextElem(c, rFirst)) > 0)
                    {
                        u32 val = 0u, cnt = 0u;
                        if (!jsonReadU32(c, val) || val > 0xFFFFu
                            || !jsonConsumeChar(c, ',')
                            || !jsonReadU32(c, cnt) || cnt == 0u || cnt > kMaxCdFrames - fIdx)
                        {
                            return false;
                        }
                        u16 masked = static_cast<u16>(val & kHoldButtonsMask);
                        for (u32 r = 0u; r < cnt; r++)
                        {
                            out.cdButtons[fIdx++][p] = masked;
                        }
                    }
                    if (rst < 0) return false;
                    if (p == 0) out.cdCount = static_cast<u16>(fIdx);
                    else if (fIdx != static_cast<u32>(out.cdCount)) return false;
                }
                if (!jsonConsumeChar(c, ']')) return false;
                gotA = true;
            }
            else if (!jsonSkipValue(c))
            {
                return false;
            }
        }
        if (st < 0 || !gotFrom || !gotA || fromVal == 0u || fromVal > 0xFFFFu)
        {
            return false;
        }
        out.cdFrom = static_cast<u16>(fromVal);
        out.hasCd = 1u;
        return true;
    }

    // Parses `.brep` `SETP` JSON into `SetpData` (zero allocs, non-recursive).
    static inline bool parseSetpJson(const char* json, u32 len, SetpData& out)
    {
        memset(&out, 0, sizeof(out));
        out.startFrame = 120u;
        for (int i = 0; i < 4; i++)
        {
            out.players[i].team = 0xFFu;
        }
        if (json == NULL || len == 0u)
        {
            return false;
        }
        JsonCursor c;
        c.p = json;
        c.end = json + len;
        if (!jsonConsumeChar(c, '{'))
        {
            return false;
        }
        bool first = true;
        char key[24];
        int st;
        while ((st = jsonNextKey(c, first, key, sizeof(key))) > 0)
        {
            if (strcmp(key, "v") == 0)
            {
                if (!jsonReadU32(c, out.v)) return false;
            }
            else if (strcmp(key, "sim") == 0)
            {
                if (!jsonReadU32(c, out.sim)) return false;
            }
            else if (strcmp(key, "seed") == 0)
            {
                if (!jsonReadU32(c, out.seed)) return false;
            }
            else if (strcmp(key, "match_index") == 0)
            {
                if (!jsonReadU32(c, out.matchIndex)) return false;
            }
            else if (strcmp(key, "ports") == 0)
            {
                u32 v = 0u;
                if (!jsonReadU32(c, v)) return false;
                out.ports = static_cast<u8>(v);
            }
            else if (strcmp(key, "start_frame") == 0)
            {
                if (!jsonReadU32(c, out.startFrame)) return false;
            }
            else if (strcmp(key, "sync_task_order") == 0)
            {
                if (!jsonReadBool(c, out.syncTaskOrder)) return false;
            }
            else if (strcmp(key, "init") == 0)
            {
                const char* sp = NULL;
                u32 sl = 0u, dec = 0u;
                if (!jsonReadStringSpan(c, sp, sl) || !parseHexSpan(sp, sl, out.init, 32u, dec) || dec != 32u)
                {
                    return false;
                }
                out.hasInit = 1u;
            }
            else if (strcmp(key, "setup_key") == 0)
            {
                const char* sp = NULL;
                u32 sl = 0u, dec = 0u;
                if (!jsonReadStringSpan(c, sp, sl)
                    || !parseHexSpan(sp, sl, out.setupKey, kMaxSetupKeyBytes, dec) || dec == 0u)
                {
                    return false;
                }
                out.setupKeyLen = static_cast<u16>(dec);
                out.hasSetupKey = 1u;
            }
            else if (strcmp(key, "holds") == 0)
            {
                if (!jsonConsumeChar(c, '[')) return false;
                bool hFirst = true;
                int hi = 0;
                int hst;
                while ((hst = jsonNextElem(c, hFirst)) > 0)
                {
                    u32 v = 0u;
                    if (!jsonReadU32(c, v)) return false;
                    if (hi < 4)
                    {
                        out.holds[hi] = static_cast<u16>(v);
                    }
                    hi++;
                }
                if (hst < 0) return false;
            }
            else if (strcmp(key, "cd") == 0)
            {
                if (!parseSetpCd(c, out)) return false;
            }
            else if (strcmp(key, "match_setup") == 0)
            {
                if (!parseSetpMatchSetup(c, out)) return false;
            }
            else if (strcmp(key, "sync") == 0)
            {
                if (!parseSetpSync(c, out)) return false;
            }
            else if (!jsonSkipValue(c))
            {
                return false;
            }
        }
        if (st < 0) return false;
        if (out.hasInit != 0u && out.stageKind == 0u)
        {
            out.stageKind = readBe16(out.init + 0x12u);
        }
        if (out.hasCd != 0u)
        {
            if (out.startFrame > kMaxStartFrame || out.cdFrom == 0u
                || static_cast<u32>(out.cdFrom) >= out.startFrame
                || static_cast<u32>(out.cdCount) > out.startFrame - static_cast<u32>(out.cdFrom))
            {
                return false;
            }
        }
        return out.hasInit != 0u && out.hasSetupKey != 0u && out.ports != 0u && (out.ports & ~0x0Fu) == 0u;
    }

    // Streaming zero-alloc walker over `SETP.tasks` (71 scheduler lists).
    // Calls `onTask(listIdx, name, ctx)` for each name, then `onListEnd(listIdx, ctx)`.
    typedef void (*TaskNameFn)(u32 listIdx, const char* name, void* ctx);
    typedef void (*TaskListEndFn)(u32 listIdx, void* ctx);

    static inline bool walkSetpTasks(const char* json, u32 len, TaskNameFn onTask,
                                     TaskListEndFn onListEnd, void* ctx)
    {
        if (json == NULL || len == 0u)
        {
            return false;
        }
        JsonCursor c;
        c.p = json;
        c.end = json + len;
        if (!jsonConsumeChar(c, '{'))
        {
            return false;
        }
        bool first = true;
        char key[24];
        int st;
        while ((st = jsonNextKey(c, first, key, sizeof(key))) > 0)
        {
            if (strcmp(key, "tasks") != 0)
            {
                if (!jsonSkipValue(c)) return false;
                continue;
            }
            if (!jsonConsumeChar(c, '[')) return false;
            bool lFirst = true;
            u32 listIdx = 0u;
            int lst;
            while ((lst = jsonNextElem(c, lFirst)) > 0)
            {
                if (!jsonConsumeChar(c, '[')) return false;
                bool nFirst = true;
                int nst;
                while ((nst = jsonNextElem(c, nFirst)) > 0)
                {
                    char name[48];
                    if (!jsonReadString(c, name, sizeof(name), NULL)) return false;
                    if (listIdx < kMaxTaskLists && onTask != NULL)
                    {
                        onTask(listIdx, name, ctx);
                    }
                }
                if (nst < 0) return false;
                if (listIdx < kMaxTaskLists && onListEnd != NULL)
                {
                    onListEnd(listIdx, ctx);
                }
                listIdx++;
            }
            return lst == 0 && listIdx > 0u;
        }
        return false;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
}
}
