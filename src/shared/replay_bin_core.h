#pragma once

#include <string.h>
#include <types.h>

// Pure C++03 parser and validator for plaintext Brawl / Project+ / Brawlback
// SD replay `.bin` containers (`0x20`-byte outer header with 0xDEADBEEF
// CRC-32 + Nintendo LZ11 payload containing 52 B wrapper + 32 B "PR05" header
// + gmGlobalModeMelee+0x08). Zero heap allocation, zero Brawl/Wii headers.
namespace tm {
namespace replay {
    enum {
        kBinOuterHdrSize = 0x20u,
        kBinMaxCompLen = 0x80000u,     // 512 KiB (matches 0x80153504 limit)
        kBinMaxDecompLen = 0x200000u,  // 2 MiB decompression safety cap
        kBinWrapperLen = 0x34u,        // ReplayCollectionDataHeader (52 B)
        kBinPr05HdrLen = 0x20u,        // ipKeyRecorder "PR05" header (32 B)
        kBinModeMeleeOff = 0x54u,      // gmGlobalModeMelee + 0x08
        kBinPlayersOff = 0xE4u,        // gmPlayerInitData[0] (+0x90 from +0x54)
        kBinPlayerStride = 0x5Cu,
        kBinMinDecompLen = 0x36Cu,     // 0x54 + 0x318 (end of 4th player record)
        kBinTagMax = 12u
    };

    struct BinHeaderInfo {
        u32 crc32;
        u32 decompLen;
        u32 compLen;
        u8 kind;
        u8 subKind;
        u8 isLz11;
        u8 pad;
    };

    struct BinMeta {
        u16 stageKind;
        u16 frameCount;
        u32 timeLimit;
        u8 gameMode;
        u8 playerCount;
        u8 activeMask;
        u8 pad;
        u8 charKind[4];
        u8 playerState[4];
        u8 costume[4];
        u8 colorFile[4];
        char tag[4][kBinTagMax];
    };

    static inline u16 binReadBe16(const u8* p)
    {
        return static_cast<u16>((static_cast<u16>(p[0]) << 8) | static_cast<u16>(p[1]));
    }

    static inline u32 binReadBe32(const u8* p)
    {
        return (static_cast<u32>(p[0]) << 24) | (static_cast<u32>(p[1]) << 16)
               | (static_cast<u32>(p[2]) << 8) | static_cast<u32>(p[3]);
    }

    static inline u32 crc32UpdateByte(u32 crc, u8 b)
    {
        crc ^= static_cast<u32>(b);
        for (int bit = 0; bit < 8; bit++)
        {
            crc = (crc >> 1) ^ ((crc & 1u) != 0 ? 0xEDB88320u : 0u);
        }
        return crc;
    }

    static inline u32 crc32Update(u32 crc, const u8* data, u32 len)
    {
        for (u32 i = 0; i < len; i++)
        {
            crc = crc32UpdateByte(crc, data[i]);
        }
        return crc;
    }

    static inline u32 crc32Compute(const u8* data, u32 len)
    {
        return crc32Update(0xFFFFFFFFu, data, len) ^ 0xFFFFFFFFu;
    }

    // Standard Brawl outer `.bin` CRC-32: covers `0x20 + compLen` bytes with
    // u32[0x10..0x13] substituted as big-endian 0xDEADBEEF (verified against
    // 0x80153504 / 0x80153818 and 3/3 real Brawlback `.bin` files).
    static inline u32 binComputeOuterCrc(const u8* buf, u32 coveredLen)
    {
        if (buf == NULL || coveredLen < kBinOuterHdrSize)
        {
            return 0u;
        }
        u32 crc = crc32Update(0xFFFFFFFFu, buf, 0x10u);
        crc = crc32UpdateByte(crc, 0xDEu);
        crc = crc32UpdateByte(crc, 0xADu);
        crc = crc32UpdateByte(crc, 0xBEu);
        crc = crc32UpdateByte(crc, 0xEFu);
        crc = crc32Update(crc, buf + 0x14u, coveredLen - 0x14u);
        return crc ^ 0xFFFFFFFFu;
    }

    static inline bool binParseOuterHeader(const u8* buf, u32 fileSize, BinHeaderInfo& out)
    {
        memset(&out, 0, sizeof(out));
        if (buf == NULL || fileSize < kBinOuterHdrSize)
        {
            return false;
        }
        // Brawl replay container tag at +0x14..+0x17: 21 02 00 DB (kind=2).
        if (buf[0x17] != 0xDBu || buf[0x15] != 2u || buf[0x16] >= 4u)
        {
            return false;
        }
        u32 decompLen = binReadBe32(buf + 0x18u);
        u32 compLen = binReadBe32(buf + 0x1Cu);
        if (compLen == 0u || compLen >= kBinMaxCompLen)
        {
            return false;
        }
        if (decompLen < kBinMinDecompLen || decompLen > kBinMaxDecompLen)
        {
            return false;
        }
        if (compLen > fileSize - kBinOuterHdrSize)
        {
            return false;
        }
        bool compressed = (compLen != decompLen);
        if (compressed)
        {
            // Plaintext Nintendo LZ11 stream starts with 0x11 and 24-bit LE size.
            if (compLen < 4u || buf[kBinOuterHdrSize] != 0x11u)
            {
                return false;
            }
            u32 lzSize = static_cast<u32>(buf[kBinOuterHdrSize + 1u])
                         | (static_cast<u32>(buf[kBinOuterHdrSize + 2u]) << 8)
                         | (static_cast<u32>(buf[kBinOuterHdrSize + 3u]) << 16);
            if (lzSize != decompLen)
            {
                return false;
            }
        }
        out.crc32 = binReadBe32(buf + 0x10u);
        out.decompLen = decompLen;
        out.compLen = compLen;
        out.kind = buf[0x15];
        out.subKind = buf[0x16];
        out.isLz11 = compressed ? 1u : 0u;
        return true;
    }

    static inline bool binVerifyOuterCrc(const u8* buf, u32 fileSize, const BinHeaderInfo& hdr)
    {
        if (buf == NULL || fileSize < kBinOuterHdrSize || hdr.compLen == 0u
            || hdr.compLen > fileSize - kBinOuterHdrSize)
        {
            return false;
        }
        return binComputeOuterCrc(buf, kBinOuterHdrSize + hdr.compLen) == hdr.crc32;
    }

    // Pure host-testable Nintendo LZ11 decompressor (0x11 header). On Wii,
    // CXUncompressLZ (0x80206018) may be used directly; this portable version
    // also lets host tests and strict bounds-checked callers decode `.bin`.
    static inline bool binLz11Decompress(const u8* src, u32 srcLen, u8* dst, u32 dstCap, u32& outLen)
    {
        outLen = 0u;
        if (src == NULL || dst == NULL || srcLen < 4u || src[0] != 0x11u)
        {
            return false;
        }
        u32 expect = static_cast<u32>(src[1]) | (static_cast<u32>(src[2]) << 8) | (static_cast<u32>(src[3]) << 16);
        u32 sp = 4u;
        if (expect == 0u)
        {
            if (srcLen < 8u)
            {
                return false;
            }
            expect = static_cast<u32>(src[4]) | (static_cast<u32>(src[5]) << 8)
                     | (static_cast<u32>(src[6]) << 16) | (static_cast<u32>(src[7]) << 24);
            sp = 8u;
        }
        if (expect == 0u || expect > dstCap)
        {
            return false;
        }
        u32 dp = 0u;
        while (dp < expect)
        {
            if (sp >= srcLen)
            {
                return false;
            }
            u8 flags = src[sp++];
            for (int bit = 0; bit < 8 && dp < expect; bit++)
            {
                if ((flags & (0x80u >> bit)) == 0u)
                {
                    if (sp >= srcLen)
                    {
                        return false;
                    }
                    dst[dp++] = src[sp++];
                }
                else
                {
                    if (sp >= srcLen)
                    {
                        return false;
                    }
                    u8 b0 = src[sp++];
                    u32 ind = static_cast<u32>(b0 >> 4);
                    u32 len = 0u;
                    u32 disp = 0u;
                    if (ind == 0u)
                    {
                        if (srcLen - sp < 2u)
                        {
                            return false;
                        }
                        u8 b1 = src[sp++];
                        u8 b2 = src[sp++];
                        len = ((static_cast<u32>(b0 & 0x0Fu) << 4) | static_cast<u32>(b1 >> 4)) + 0x11u;
                        disp = ((static_cast<u32>(b1 & 0x0Fu) << 8) | static_cast<u32>(b2)) + 1u;
                    }
                    else if (ind == 1u)
                    {
                        if (srcLen - sp < 3u)
                        {
                            return false;
                        }
                        u8 b1 = src[sp++];
                        u8 b2 = src[sp++];
                        u8 b3 = src[sp++];
                        len = ((static_cast<u32>(b0 & 0x0Fu) << 12) | (static_cast<u32>(b1) << 4)
                               | static_cast<u32>(b2 >> 4))
                              + 0x111u;
                        disp = ((static_cast<u32>(b2 & 0x0Fu) << 8) | static_cast<u32>(b3)) + 1u;
                    }
                    else
                    {
                        if (sp >= srcLen)
                        {
                            return false;
                        }
                        u8 b1 = src[sp++];
                        len = ind + 1u;
                        disp = ((static_cast<u32>(b0 & 0x0Fu) << 8) | static_cast<u32>(b1)) + 1u;
                    }
                    if (disp == 0u || disp > dp || len > expect - dp)
                    {
                        return false;
                    }
                    for (u32 k = 0u; k < len; k++)
                    {
                        dst[dp] = dst[dp - disp];
                        dp++;
                    }
                }
            }
        }
        outLen = dp;
        return true;
    }

    static inline void binDecodeUtf16Tag(const u8* src10, char out[kBinTagMax])
    {
        u32 n = 0u;
        for (u32 i = 0u; i < 5u && n + 1u < kBinTagMax; i++)
        {
            u16 ch = binReadBe16(src10 + i * 2u);
            if (ch == 0u)
            {
                break;
            }
            if (ch >= 0x20u && ch <= 0x7Eu && ch != '%')
            {
                out[n++] = static_cast<char>(ch);
            }
            else
            {
                out[n++] = ' ';
            }
        }
        while (n > 0u && out[n - 1u] == ' ')
        {
            n--;
        }
        out[n] = '\0';
    }

    // Extracts matchup, stage, frame count, and tags from decompressed `.bin`.
    // Layout verified against P+ 3.2.1b Brawlback `.bin` files:
    //   dec[0x34..0x53]: "PR05" header (+0x06 u16 frameCount)
    //   dec[0x54..0x36B]: gmGlobalModeMelee + 0x08 (+0x12 stageKind, +0x18 timeLimit,
    //                     +0x90 + i*0x5C gmPlayerInitData[i]).
    static inline bool binParseDecompressedMeta(const u8* dec, u32 decLen, BinMeta& out)
    {
        memset(&out, 0, sizeof(out));
        if (dec == NULL || decLen < kBinMinDecompLen)
        {
            return false;
        }
        if (dec[kBinWrapperLen + 0u] != 'P' || dec[kBinWrapperLen + 1u] != 'R'
            || dec[kBinWrapperLen + 2u] != '0' || dec[kBinWrapperLen + 3u] != '5')
        {
            return false;
        }
        out.frameCount = binReadBe16(dec + kBinWrapperLen + 6u);
        out.gameMode = static_cast<u8>(dec[kBinModeMeleeOff] >> 2);
        out.stageKind = binReadBe16(dec + kBinModeMeleeOff + 0x12u);
        out.timeLimit = binReadBe32(dec + kBinModeMeleeOff + 0x18u);
        for (int i = 0; i < 4; i++)
        {
            const u8* pl = dec + kBinPlayersOff + static_cast<u32>(i) * kBinPlayerStride;
            out.charKind[i] = pl[0x00];
            out.playerState[i] = pl[0x01];
            out.costume[i] = pl[0x02];
            out.colorFile[i] = pl[0x05];
            if (pl[0x01] == 0u || pl[0x01] == 1u)
            {
                out.playerCount++;
                out.activeMask |= static_cast<u8>(1u << i);
                binDecodeUtf16Tag(pl + 0x0Cu, out.tag[i]);
            }
            else
            {
                out.tag[i][0] = '\0';
            }
        }
        return true;
    }

    static inline char binAsciiLower(char c)
    {
        return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : c;
    }

    static inline bool binHasSuffixCi(const char* name, const char* suffix)
    {
        if (name == NULL || suffix == NULL)
        {
            return false;
        }
        u32 nLen = static_cast<u32>(strlen(name));
        u32 sLen = static_cast<u32>(strlen(suffix));
        if (sLen == 0u || nLen < sLen)
        {
            return false;
        }
        const char* tail = name + (nLen - sLen);
        for (u32 i = 0u; i < sLen; i++)
        {
            if (binAsciiLower(tail[i]) != binAsciiLower(suffix[i]))
            {
                return false;
            }
        }
        return true;
    }

    // Explicitly detect Brawlback `.npr` netplay raw logs ("BBNPR\0\r\n") so
    // the scanner skips them cleanly.
    static inline bool binIsNprMagic(const u8* hdr, u32 len)
    {
        return hdr != NULL && len >= 8u && hdr[0] == 'B' && hdr[1] == 'B' && hdr[2] == 'N'
               && hdr[3] == 'P' && hdr[4] == 'R' && hdr[5] == 0x00u && hdr[6] == 0x0Du && hdr[7] == 0x0Au;
    }

    static inline bool binIsBrepMagic(const u8* hdr, u32 len)
    {
        return hdr != NULL && len >= 8u && hdr[0] == 0x89u && hdr[1] == 'B' && hdr[2] == 'R'
               && hdr[3] == 'P' && hdr[4] == 0x0Du && hdr[5] == 0x0Au && hdr[6] == 0x1Au && hdr[7] == 0x0Au;
    }

    // Accept safe 1-level subdirectory names (e.g. "2026-12"), rejecting "."/".."
    // and path separators or oversized folder names.
    static inline bool binIsScannableSubdir(const char* name)
    {
        if (name == NULL || name[0] == '\0' || name[0] == '.')
        {
            return false;
        }
        u32 n = 0u;
        for (; name[n] != '\0'; n++)
        {
            if (n >= 32u || name[n] == '/' || name[n] == '\\' || name[n] == ':')
            {
                return false;
            }
        }
        return n > 0u;
    }
}
}
