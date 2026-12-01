#pragma once

#include <string.h>
#include <types.h>

#include "main/settings.h"
#include "main/storage/areas.h"

// Composable, CRC-16 protected, Crockford Base32 shareable lab state codec.
// Encodes any non-empty subset of main::Settings storage areas into a compact,
// copy-pasteable ASCII code (XXXX-XXXX-...) and selectively applies only
// caller-allowed areas with forward/backward length tolerance and sanitization.
// Pure C++03, zero heap allocation, zero mutable global state.
namespace tm {
namespace storage {
    enum {
        kShareMagic = 0x54u,        // 'T'
        kShareVersion = 1u,
        kShareVerMask = 0x0Fu,
        kShareFlagRle = 0x10u,
        kShareHeaderBytes = 6u,     // magic(1) + verFlags(1) + areaMask(4 BE)
        kShareTrailerBytes = 2u,    // CRC-16/CCITT-FALSE (2 BE)
        kShareAreaHeaderBytes = 3u, // id(1) + gen(1) + len(1)
        kShareMaxRaw = 800u,        // 19 areas * 3 + 712 Settings <= 769
        kShareMaxWire = 832u,       // header + max payload + trailer
        kShareMaxCodeChars = 1700u  // worst-case Base32 + hyphens + NUL
    };

    // Composable preset masks for selective export/import.
    static const u32 kShareMaskCpu = (1u << kAreaCpu) | (1u << kAreaCpuTables);
    static const u32 kShareMaskCombo = (1u << kAreaComboTrainer);
    static const u32 kShareMaskLab = kShareMaskCpu | kShareMaskCombo | (1u << kAreaStageOptions)
                                     | (1u << kAreaCharacterRng) | (1u << kAreaFighterMechanics);
    static const u32 kShareMaskVisuals = (1u << kAreaDisplay) | (1u << kAreaInfoHmn) | (1u << kAreaInfoCpu)
                                         | (1u << kAreaOsd) | (1u << kAreaOverlayHmn) | (1u << kAreaOverlayCpu)
                                         | (1u << kAreaTechInvis) | (1u << kAreaOsdPresets) | (1u << kAreaDrillOsds)
                                         | (1u << kAreaInputViewer);
    static const u32 kShareMaskAll = kAllAreas;

    enum ShareCodeResult {
        kShareOk = 0,
        kShareErrNull,
        kShareErrEmptyMask,
        kShareErrBufTooSmall,
        kShareErrBadChar,
        kShareErrBadPadding,
        kShareErrTruncated,
        kShareErrBadMagic,
        kShareErrUnsupportedVersion,
        kShareErrBadCrc,
        kShareErrBadRle,
        kShareErrBadPayload
    };

    struct ShareCodeInfo {
        u8 version;
        u8 areaCount;
        bool compressed;
        u32 areaMask;
        u32 wireBytes;
        u32 rawBytes;
    };

    struct ShareCodeStats {
        u32 codeMask;        // areas present in the share code
        u32 appliedMask;     // areas actually applied to settings
        u32 skippedMask;     // areas in code excluded by allowedMask or unknown
        u32 genMismatchMask; // allowed areas skipped due to generation mismatch
        u32 wireBytes;
        u32 rawBytes;
        u8 grownAreas;       // applied areas whose payload was shorter than current used
        bool compressed;
    };

    // CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF).
    inline u16 shareCrc16(const u8* data, u32 len)
    {
        u16 crc = 0xFFFFu;
        for (u32 i = 0u; i < len; i++)
        {
            crc ^= static_cast<u16>(static_cast<u16>(data[i]) << 8);
            for (int b = 0; b < 8; b++)
            {
                if ((crc & 0x8000u) != 0u)
                {
                    crc = static_cast<u16>((crc << 1) ^ 0x1021u);
                }
                else
                {
                    crc = static_cast<u16>(crc << 1);
                }
            }
        }
        return crc;
    }

    // Zero-run RLE: each 0x00 run of length 1..255 becomes {0x00, count};
    // non-zero bytes pass through verbatim. Returns encoded bytes, or 0 on overflow.
    inline u32 shareZeroRleEncode(const u8* in, u32 inLen, u8* out, u32 outCap)
    {
        if (in == NULL || out == NULL)
        {
            return 0u;
        }
        u32 ip = 0u;
        u32 op = 0u;
        while (ip < inLen)
        {
            if (in[ip] == 0u)
            {
                u32 run = 1u;
                while (ip + run < inLen && in[ip + run] == 0u && run < 255u)
                {
                    run++;
                }
                if (outCap - op < 2u)
                {
                    return 0u;
                }
                out[op++] = 0u;
                out[op++] = static_cast<u8>(run);
                ip += run;
            }
            else
            {
                if (op >= outCap)
                {
                    return 0u;
                }
                out[op++] = in[ip++];
            }
        }
        return op;
    }

    inline bool shareZeroRleDecode(const u8* in, u32 inLen, u8* out, u32 outCap, u32& outLen)
    {
        outLen = 0u;
        if (in == NULL || out == NULL)
        {
            return false;
        }
        u32 ip = 0u;
        u32 op = 0u;
        while (ip < inLen)
        {
            u8 b = in[ip++];
            if (b == 0u)
            {
                if (ip >= inLen)
                {
                    return false;
                }
                u32 run = in[ip++];
                if (run == 0u || run > outCap - op)
                {
                    return false;
                }
                memset(out + op, 0, run);
                op += run;
            }
            else
            {
                if (op >= outCap)
                {
                    return false;
                }
                out[op++] = b;
            }
        }
        outLen = op;
        return true;
    }

    inline int shareBase32Val(char ch)
    {
        if (ch >= '0' && ch <= '9')
        {
            return ch - '0';
        }
        if (ch >= 'a' && ch <= 'z')
        {
            ch = static_cast<char>(ch - 'a' + 'A');
        }
        if (ch == 'O')
        {
            return 0;
        }
        if (ch == 'I' || ch == 'L')
        {
            return 1;
        }
        if (ch >= 'A' && ch <= 'H')
        {
            return 10 + (ch - 'A');
        }
        if (ch == 'J' || ch == 'K')
        {
            return 18 + (ch - 'J');
        }
        if (ch == 'M' || ch == 'N')
        {
            return 20 + (ch - 'M');
        }
        if (ch >= 'P' && ch <= 'T')
        {
            return 22 + (ch - 'P');
        }
        if (ch >= 'V' && ch <= 'Z')
        {
            return 27 + (ch - 'V');
        }
        return -1;
    }

    // Encodes bytes as Crockford Base32 (uppercase, optional XXXX-XXXX hyphen grouping).
    // Returns string length excluding NUL, or 0 if buffer is too small or inputs invalid.
    inline u32 shareBase32Encode(const u8* in, u32 inLen, char* out, u32 outCap, bool hyphenGroups = true)
    {
        static const char kAlpha[32] = {
            '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'A', 'B', 'C', 'D', 'E', 'F',
            'G', 'H', 'J', 'K', 'M', 'N', 'P', 'Q', 'R', 'S', 'T', 'V', 'W', 'X', 'Y', 'Z'
        };
        if (in == NULL || out == NULL || inLen == 0u || outCap == 0u)
        {
            return 0u;
        }
        u32 acc = 0u;
        int bits = 0;
        u32 op = 0u;
        u32 emitted = 0u;
        for (u32 i = 0u; i < inLen; i++)
        {
            acc = (acc << 8) | in[i];
            bits += 8;
            while (bits >= 5)
            {
                bits -= 5;
                if (hyphenGroups && emitted > 0u && (emitted & 3u) == 0u)
                {
                    if (op + 1u >= outCap)
                    {
                        return 0u;
                    }
                    out[op++] = '-';
                }
                if (op + 1u >= outCap)
                {
                    return 0u;
                }
                out[op++] = kAlpha[(acc >> bits) & 0x1Fu];
                emitted++;
            }
        }
        if (bits > 0)
        {
            if (hyphenGroups && emitted > 0u && (emitted & 3u) == 0u)
            {
                if (op + 1u >= outCap)
                {
                    return 0u;
                }
                out[op++] = '-';
            }
            if (op + 1u >= outCap)
            {
                return 0u;
            }
            out[op++] = kAlpha[(acc << (5 - bits)) & 0x1Fu];
            emitted++;
        }
        out[op] = '\0';
        return op;
    }

    inline ShareCodeResult shareBase32Decode(const char* in, u8* out, u32 outCap, u32& outLen)
    {
        outLen = 0u;
        if (in == NULL || out == NULL)
        {
            return kShareErrNull;
        }
        u32 acc = 0u;
        int bits = 0;
        u32 op = 0u;
        for (const char* p = in; *p != '\0'; p++)
        {
            char c = *p;
            if (c == '-' || c == ' ' || c == '\t' || c == '\r' || c == '\n')
            {
                continue;
            }
            int v = shareBase32Val(c);
            if (v < 0)
            {
                return kShareErrBadChar;
            }
            acc = (acc << 5) | static_cast<u32>(v);
            bits += 5;
            if (bits >= 8)
            {
                bits -= 8;
                if (op >= outCap)
                {
                    return kShareErrBufTooSmall;
                }
                out[op++] = static_cast<u8>((acc >> bits) & 0xFFu);
            }
        }
        if (bits >= 5)
        {
            // A valid byte stream leaves 0..4 trailing zero bits after Base32 decode.
            return kShareErrBadPadding;
        }
        if (bits > 0 && (acc & ((1u << bits) - 1u)) != 0u)
        {
            return kShareErrBadPadding;
        }
        if (op == 0u)
        {
            return kShareErrTruncated;
        }
        outLen = op;
        return kShareOk;
    }

    inline u32 shareReadBe32(const u8* p)
    {
        return (static_cast<u32>(p[0]) << 24) | (static_cast<u32>(p[1]) << 16)
               | (static_cast<u32>(p[2]) << 8) | static_cast<u32>(p[3]);
    }

    inline u16 shareReadBe16(const u8* p)
    {
        return static_cast<u16>((static_cast<u16>(p[0]) << 8) | static_cast<u16>(p[1]));
    }

    inline void shareWriteBe32(u8* p, u32 v)
    {
        p[0] = static_cast<u8>((v >> 24) & 0xFFu);
        p[1] = static_cast<u8>((v >> 16) & 0xFFu);
        p[2] = static_cast<u8>((v >> 8) & 0xFFu);
        p[3] = static_cast<u8>(v & 0xFFu);
    }

    inline void shareWriteBe16(u8* p, u16 v)
    {
        p[0] = static_cast<u8>((v >> 8) & 0xFFu);
        p[1] = static_cast<u8>(v & 0xFFu);
    }

    // Decodes wire text, verifies header, CRC-16, RLE stream, and every area frame.
    inline ShareCodeResult shareDecodeAndVerify(const char* code, u8 rawOut[kShareMaxRaw], ShareCodeInfo& info)
    {
        memset(&info, 0, sizeof(info));
        if (code == NULL)
        {
            return kShareErrNull;
        }
        u8 wire[kShareMaxWire];
        u32 wireLen = 0u;
        ShareCodeResult dr = shareBase32Decode(code, wire, kShareMaxWire, wireLen);
        if (dr != kShareOk)
        {
            return dr;
        }
        if (wireLen < kShareHeaderBytes + kShareTrailerBytes)
        {
            return kShareErrTruncated;
        }
        if (wire[0] != kShareMagic)
        {
            return kShareErrBadMagic;
        }
        u8 verFlags = wire[1];
        u8 version = static_cast<u8>(verFlags & kShareVerMask);
        if (version != kShareVersion)
        {
            return kShareErrUnsupportedVersion;
        }
        if ((verFlags & static_cast<u8>(~(kShareVerMask | kShareFlagRle))) != 0u)
        {
            return kShareErrUnsupportedVersion;
        }
        u16 storedCrc = shareReadBe16(wire + wireLen - kShareTrailerBytes);
        u16 actualCrc = shareCrc16(wire, wireLen - kShareTrailerBytes);
        if (storedCrc != actualCrc)
        {
            return kShareErrBadCrc;
        }

        u32 headerMask = shareReadBe32(wire + 2u);
        if (headerMask == 0u || (headerMask & 1u) != 0u)
        {
            return kShareErrBadPayload;
        }
        bool compressed = (verFlags & kShareFlagRle) != 0u;
        const u8* pay = wire + kShareHeaderBytes;
        u32 payLen = wireLen - kShareHeaderBytes - kShareTrailerBytes;
        u32 rawLen = 0u;
        if (compressed)
        {
            if (!shareZeroRleDecode(pay, payLen, rawOut, kShareMaxRaw, rawLen))
            {
                return kShareErrBadRle;
            }
        }
        else
        {
            if (payLen > kShareMaxRaw)
            {
                return kShareErrBufTooSmall;
            }
            memcpy(rawOut, pay, payLen);
            rawLen = payLen;
        }

        // Validate area framing: strictly ascending valid ids [1..31], exact mask match, no truncation.
        u32 at = 0u;
        u32 seenMask = 0u;
        int prevId = 0;
        u8 areaCount = 0u;
        while (at < rawLen)
        {
            if (rawLen - at < kShareAreaHeaderBytes)
            {
                return kShareErrBadPayload;
            }
            u8 id = rawOut[at];
            u8 gen = rawOut[at + 1u];
            u8 len = rawOut[at + 2u];
            at += kShareAreaHeaderBytes;
            if (id < 1u || id > 31u || static_cast<int>(id) <= prevId || gen == 0u || len == 0u
                || len > rawLen - at)
            {
                return kShareErrBadPayload;
            }
            prevId = static_cast<int>(id);
            seenMask |= (1u << id);
            areaCount++;
            at += len;
        }
        if (at != rawLen || seenMask != headerMask || areaCount == 0u)
        {
            return kShareErrBadPayload;
        }

        info.version = version;
        info.areaCount = areaCount;
        info.compressed = compressed;
        info.areaMask = headerMask;
        info.wireBytes = wireLen;
        info.rawBytes = rawLen;
        return kShareOk;
    }

    // Encodes the selected areas (`areaMask & kAllAreas`) from `settings` into `outCode`.
    inline ShareCodeResult encodeShareCode(const main::Settings& settings, u32 areaMask, char* outCode, u32 outCap,
                                           ShareCodeStats* stats = NULL)
    {
        if (stats != NULL)
        {
            memset(stats, 0, sizeof(*stats));
        }
        if (outCode == NULL)
        {
            return kShareErrNull;
        }
        u32 mask = areaMask & kAllAreas;
        if (mask == 0u)
        {
            return kShareErrEmptyMask;
        }

        const u8* src = reinterpret_cast<const u8*>(&settings);
        u8 raw[kShareMaxRaw];
        u32 rawLen = 0u;
        u32 encodedMask = 0u;
        for (int id = 1; id <= kAreaLast; id++)
        {
            u32 bit = areaBit(id);
            if ((mask & bit) == 0u)
            {
                continue;
            }
            u16 offset = 0u;
            u16 size = 0u;
            u8 gen = 0u;
            u16 used = 0u;
            if (!areaBounds(id, offset, size) || !areaMeta(id, gen, used) || used == 0u || used > 255u
                || used > size || static_cast<u32>(offset) + used > sizeof(main::Settings))
            {
                return kShareErrBadPayload;
            }
            if (kShareMaxRaw - rawLen < static_cast<u32>(kShareAreaHeaderBytes) + static_cast<u32>(used))
            {
                return kShareErrBufTooSmall;
            }
            raw[rawLen++] = static_cast<u8>(id);
            raw[rawLen++] = gen;
            raw[rawLen++] = static_cast<u8>(used);
            memcpy(raw + rawLen, src + offset, used);
            rawLen += used;
            encodedMask |= bit;
        }
        if (encodedMask == 0u)
        {
            return kShareErrEmptyMask;
        }

        u8 rle[kShareMaxRaw];
        u32 rleLen = shareZeroRleEncode(raw, rawLen, rle, kShareMaxRaw);
        bool useRle = (rleLen > 0u && rleLen < rawLen);
        const u8* pay = useRle ? rle : raw;
        u32 payLen = useRle ? rleLen : rawLen;

        u32 wireLen = kShareHeaderBytes + payLen + kShareTrailerBytes;
        if (wireLen > kShareMaxWire)
        {
            return kShareErrBufTooSmall;
        }
        u8 wire[kShareMaxWire];
        wire[0] = kShareMagic;
        wire[1] = static_cast<u8>(kShareVersion | (useRle ? kShareFlagRle : 0u));
        shareWriteBe32(wire + 2u, encodedMask);
        memcpy(wire + kShareHeaderBytes, pay, payLen);
        u16 crc = shareCrc16(wire, wireLen - kShareTrailerBytes);
        shareWriteBe16(wire + wireLen - kShareTrailerBytes, crc);

        u32 chars = shareBase32Encode(wire, wireLen, outCode, outCap, true);
        if (chars == 0u)
        {
            return kShareErrBufTooSmall;
        }
        if (stats != NULL)
        {
            stats->codeMask = encodedMask;
            stats->appliedMask = encodedMask;
            stats->wireBytes = wireLen;
            stats->rawBytes = rawLen;
            stats->compressed = useRle;
        }
        return kShareOk;
    }

    // Validates a share code and returns its header metadata without mutating Settings.
    inline ShareCodeResult inspectShareCode(const char* code, ShareCodeInfo& outInfo)
    {
        u8 raw[kShareMaxRaw];
        return shareDecodeAndVerify(code, raw, outInfo);
    }

    // Atomically validates and applies only the areas in `allowedMask` to `settings`.
    // Excluded areas and areas with mismatched generations are left untouched.
    // On success, sanitizes `settings` via main::sanitizeSettings().
    inline ShareCodeResult applyShareCode(const char* code, main::Settings& settings, u32 allowedMask,
                                          ShareCodeStats* stats = NULL, const main::Settings* areaDefaults = NULL)
    {
        if (stats != NULL)
        {
            memset(stats, 0, sizeof(*stats));
        }
        u8 raw[kShareMaxRaw];
        ShareCodeInfo info;
        ShareCodeResult vr = shareDecodeAndVerify(code, raw, info);
        if (vr != kShareOk)
        {
            return vr;
        }

        u8* dst = reinterpret_cast<u8*>(&settings);
        const u8* defBytes = areaDefaults != NULL ? reinterpret_cast<const u8*>(areaDefaults) : NULL;
        u32 appliedMask = 0u;
        u32 skippedMask = 0u;
        u32 genMismatchMask = 0u;
        u8 grownAreas = 0u;

        u32 at = 0u;
        while (at < info.rawBytes)
        {
            u8 id = raw[at];
            u8 gen = raw[at + 1u];
            u8 len = raw[at + 2u];
            const u8* data = raw + at + kShareAreaHeaderBytes;
            at += kShareAreaHeaderBytes + len;

            u32 bit = (1u << id);
            if ((allowedMask & bit) == 0u)
            {
                skippedMask |= bit;
                continue;
            }
            u16 offset = 0u;
            u16 size = 0u;
            u8 curGen = 0u;
            u16 curUsed = 0u;
            if (!areaBounds(id, offset, size) || !areaMeta(id, curGen, curUsed))
            {
                skippedMask |= bit;
                continue;
            }
            if (gen != curGen)
            {
                genMismatchMask |= bit;
                continue;
            }
            u16 copyLen = static_cast<u16>(len) < curUsed ? static_cast<u16>(len) : curUsed;
            memcpy(dst + offset, data, copyLen);
            if (static_cast<u16>(len) < curUsed)
            {
                u16 tail = static_cast<u16>(curUsed - len);
                if (defBytes != NULL)
                {
                    memcpy(dst + offset + len, defBytes + offset + len, tail);
                }
                else
                {
                    memset(dst + offset + len, 0, tail);
                }
                grownAreas++;
            }
            appliedMask |= bit;
        }

        if (appliedMask != 0u)
        {
            main::sanitizeSettings(settings);
        }
        if (stats != NULL)
        {
            stats->codeMask = info.areaMask;
            stats->appliedMask = appliedMask;
            stats->skippedMask = skippedMask;
            stats->genMismatchMask = genMismatchMask;
            stats->wireBytes = info.wireBytes;
            stats->rawBytes = info.rawBytes;
            stats->grownAreas = grownAreas;
            stats->compressed = info.compressed;
        }
        return kShareOk;
    }
}
}
