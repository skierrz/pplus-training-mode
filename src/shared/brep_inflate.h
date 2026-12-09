#pragma once

#include <string.h>
#include <types.h>

// Minimal, strict RFC 1950 (zlib) + RFC 1951 (DEFLATE) decompressor in pure
// C++03. Zero heap allocations, zero recursion, and caller-supplied scratch
// (`InflateWork`, 1,024 B) so every PowerPC call frame stays <128 B.
namespace tm {
namespace brep {
    enum {
        kInflateMaxBits = 15,
        kInflateMaxLitLen = 288,
        kInflateMaxDist = 32,
        kInflateMaxCodeLen = 19
    };

    struct LitLenTable {
        u16 count[kInflateMaxBits + 1];
        u16 symbol[kInflateMaxLitLen];
    };

    struct DistTable {
        u16 count[kInflateMaxBits + 1];
        u16 symbol[kInflateMaxDist];
    };

    struct InflateWork {
        LitLenTable litLen;
        DistTable dist;
        u8 lengths[kInflateMaxLitLen + kInflateMaxDist];
    };

    // Namespace-scope lookup tables (never inside inline functions, avoiding
    // weak @LOCAL@ symbols under MWCC).
    static const u8 kInflateClOrder[kInflateMaxCodeLen] = {
        16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15
    };
    static const u16 kInflateLenBase[29] = {
        3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
        35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258
    };
    static const u8 kInflateLenExtra[29] = {
        0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
        3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0
    };
    static const u16 kInflateDistBase[30] = {
        1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
        257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577
    };
    static const u8 kInflateDistExtra[30] = {
        0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
        7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13
    };

    struct InflateBitReader {
        const u8* src;
        u32 len;
        u32 pos;
        u32 bitBuf;
        int bitCount;
    };

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static inline bool inflateReadBits(InflateBitReader& br, int n, u32& out)
    {
        while (br.bitCount < n)
        {
            if (br.pos >= br.len)
            {
                return false;
            }
            br.bitBuf |= static_cast<u32>(br.src[br.pos++]) << br.bitCount;
            br.bitCount += 8;
        }
        out = br.bitBuf & ((1u << n) - 1u);
        br.bitBuf >>= n;
        br.bitCount -= n;
        return true;
    }

    static inline void inflateAlignByte(InflateBitReader& br)
    {
        int drop = br.bitCount & 7;
        br.bitBuf >>= drop;
        br.bitCount -= drop;
    }

    static inline bool inflateReadAlignedByte(InflateBitReader& br, u8& out)
    {
        if (br.bitCount >= 8)
        {
            out = static_cast<u8>(br.bitBuf & 0xFFu);
            br.bitBuf >>= 8;
            br.bitCount -= 8;
            return true;
        }
        if (br.pos >= br.len)
        {
            return false;
        }
        out = br.src[br.pos++];
        return true;
    }

    static inline bool inflateBuildHuff(const u8* lens, u32 numSyms, u16 count[kInflateMaxBits + 1],
                                        u16* sym, u32 symCap, bool allowIncomplete)
    {
        memset(count, 0, sizeof(u16) * (kInflateMaxBits + 1));
        for (u32 i = 0u; i < numSyms; i++)
        {
            if (lens[i] > kInflateMaxBits)
            {
                return false;
            }
            count[lens[i]]++;
        }
        if (count[0] == numSyms)
        {
            return allowIncomplete;
        }
        int left = 1;
        for (int len = 1; len <= kInflateMaxBits; len++)
        {
            left <<= 1;
            left -= static_cast<int>(count[len]);
            if (left < 0)
            {
                return false;
            }
        }
        if (left > 0 && !allowIncomplete)
        {
            return false;
        }
        u16 offs[kInflateMaxBits + 1];
        offs[0] = 0u;
        offs[1] = 0u;
        for (int len = 1; len < kInflateMaxBits; len++)
        {
            offs[len + 1] = static_cast<u16>(offs[len] + count[len]);
        }
        for (u32 i = 0u; i < numSyms; i++)
        {
            u8 l = lens[i];
            if (l != 0u)
            {
                u16 slot = offs[l]++;
                if (slot >= symCap)
                {
                    return false;
                }
                sym[slot] = static_cast<u16>(i);
            }
        }
        return true;
    }

    static inline bool inflateDecodeHuff(InflateBitReader& br, const u16 count[kInflateMaxBits + 1],
                                         const u16* sym, u32 symCap, u32& outSym)
    {
        u32 code = 0u;
        u32 first = 0u;
        u32 index = 0u;
        for (int len = 1; len <= kInflateMaxBits; len++)
        {
            u32 bit = 0u;
            if (!inflateReadBits(br, 1, bit))
            {
                return false;
            }
            code |= bit;
            u32 c = static_cast<u32>(count[len]);
            if (code < first + c)
            {
                u32 idx = index + (code - first);
                if (idx >= symCap)
                {
                    return false;
                }
                outSym = static_cast<u32>(sym[idx]);
                return true;
            }
            index += c;
            first = (first + c) << 1;
            code <<= 1;
        }
        return false;
    }

    static inline bool inflateBuildFixed(InflateWork& w)
    {
        for (u32 i = 0u; i <= 143u; i++) w.lengths[i] = 8u;
        for (u32 i = 144u; i <= 255u; i++) w.lengths[i] = 9u;
        for (u32 i = 256u; i <= 279u; i++) w.lengths[i] = 7u;
        for (u32 i = 280u; i <= 287u; i++) w.lengths[i] = 8u;
        if (!inflateBuildHuff(w.lengths, 288u, w.litLen.count, w.litLen.symbol, kInflateMaxLitLen, false))
        {
            return false;
        }
        for (u32 i = 0u; i < 32u; i++) w.lengths[i] = 5u;
        return inflateBuildHuff(w.lengths, 32u, w.dist.count, w.dist.symbol, kInflateMaxDist, false);
    }

    static inline bool inflateBuildDynamic(InflateBitReader& br, InflateWork& w)
    {
        u32 hlit = 0u, hdist = 0u, hclen = 0u;
        if (!inflateReadBits(br, 5, hlit) || !inflateReadBits(br, 5, hdist) || !inflateReadBits(br, 4, hclen))
        {
            return false;
        }
        hlit += 257u;
        hdist += 1u;
        hclen += 4u;
        if (hlit > 286u || hdist > 30u || hclen > kInflateMaxCodeLen)
        {
            return false;
        }
        u8 clLens[kInflateMaxCodeLen];
        memset(clLens, 0, sizeof(clLens));
        for (u32 i = 0u; i < hclen; i++)
        {
            u32 v = 0u;
            if (!inflateReadBits(br, 3, v))
            {
                return false;
            }
            clLens[kInflateClOrder[i]] = static_cast<u8>(v);
        }
        // Temporarily reuse w.litLen for the 19-symbol code-length tree.
        if (!inflateBuildHuff(clLens, kInflateMaxCodeLen, w.litLen.count, w.litLen.symbol, kInflateMaxLitLen, false))
        {
            return false;
        }
        u32 total = hlit + hdist;
        u32 idx = 0u;
        while (idx < total)
        {
            u32 sym = 0u;
            if (!inflateDecodeHuff(br, w.litLen.count, w.litLen.symbol, kInflateMaxLitLen, sym))
            {
                return false;
            }
            if (sym < 16u)
            {
                w.lengths[idx++] = static_cast<u8>(sym);
            }
            else
            {
                u8 fill = 0u;
                u32 rep = 0u;
                if (sym == 16u)
                {
                    if (idx == 0u || !inflateReadBits(br, 2, rep))
                    {
                        return false;
                    }
                    fill = w.lengths[idx - 1u];
                    rep += 3u;
                }
                else if (sym == 17u)
                {
                    if (!inflateReadBits(br, 3, rep))
                    {
                        return false;
                    }
                    rep += 3u;
                }
                else if (sym == 18u)
                {
                    if (!inflateReadBits(br, 7, rep))
                    {
                        return false;
                    }
                    rep += 11u;
                }
                else
                {
                    return false;
                }
                if (rep > total - idx)
                {
                    return false;
                }
                for (u32 k = 0u; k < rep; k++)
                {
                    w.lengths[idx++] = fill;
                }
            }
        }
        if (w.lengths[256] == 0u)
        {
            return false;
        }
        if (!inflateBuildHuff(w.lengths, hlit, w.litLen.count, w.litLen.symbol, kInflateMaxLitLen, false))
        {
            return false;
        }
        // RFC 1951 permits 0 or 1 distance code in dynamic blocks.
        return inflateBuildHuff(w.lengths + hlit, hdist, w.dist.count, w.dist.symbol, kInflateMaxDist, true);
    }

    static inline bool inflateDecodeCodes(InflateBitReader& br, const InflateWork& w,
                                          u8* dst, u32 dstCap, u32& dp)
    {
        for (;;)
        {
            u32 sym = 0u;
            if (!inflateDecodeHuff(br, w.litLen.count, w.litLen.symbol, kInflateMaxLitLen, sym))
            {
                return false;
            }
            if (sym < 256u)
            {
                if (dp >= dstCap)
                {
                    return false;
                }
                dst[dp++] = static_cast<u8>(sym);
            }
            else if (sym == 256u)
            {
                return true;
            }
            else if (sym <= 285u)
            {
                u32 li = sym - 257u;
                u32 extra = 0u;
                if (kInflateLenExtra[li] > 0u && !inflateReadBits(br, kInflateLenExtra[li], extra))
                {
                    return false;
                }
                u32 matchLen = static_cast<u32>(kInflateLenBase[li]) + extra;
                u32 dSym = 0u;
                if (!inflateDecodeHuff(br, w.dist.count, w.dist.symbol, kInflateMaxDist, dSym) || dSym >= 30u)
                {
                    return false;
                }
                u32 dExtra = 0u;
                if (kInflateDistExtra[dSym] > 0u && !inflateReadBits(br, kInflateDistExtra[dSym], dExtra))
                {
                    return false;
                }
                u32 dist = static_cast<u32>(kInflateDistBase[dSym]) + dExtra;
                if (dist == 0u || dist > dp || matchLen > dstCap - dp)
                {
                    return false;
                }
                for (u32 k = 0u; k < matchLen; k++)
                {
                    dst[dp] = dst[dp - dist];
                    dp++;
                }
            }
            else
            {
                return false;
            }
        }
    }

    static inline u32 adler32Compute(const u8* data, u32 len)
    {
        u32 s1 = 1u;
        u32 s2 = 0u;
        for (u32 i = 0u; i < len; i++)
        {
            s1 += static_cast<u32>(data[i]);
            if (s1 >= 65521u) s1 -= 65521u;
            s2 += s1;
            if (s2 >= 65521u) s2 -= 65521u;
        }
        return (s2 << 16) | s1;
    }

    // Inflates a zlib-wrapped (RFC 1950) stream into `dst[0..dstCap)` using
    // caller-provided `work` scratch, verifying the trailing Adler-32 checksum.
    static inline bool zlibInflate(const u8* src, u32 srcLen, u8* dst, u32 dstCap,
                                   InflateWork* work, u32& outLen)
    {
        outLen = 0u;
        if (src == NULL || dst == NULL || work == NULL || srcLen < 6u)
        {
            return false;
        }
        u8 cmf = src[0];
        u8 flg = src[1];
        if ((cmf & 0x0Fu) != 8u || (cmf >> 4) > 7u)
        {
            return false;
        }
        if ((((static_cast<u32>(cmf) << 8) | static_cast<u32>(flg)) % 31u) != 0u)
        {
            return false;
        }
        if ((flg & 0x20u) != 0u)
        {
            return false; // preset dictionary unsupported
        }

        InflateBitReader br;
        br.src = src + 2u;
        br.len = srcLen - 2u;
        br.pos = 0u;
        br.bitBuf = 0u;
        br.bitCount = 0;

        u32 dp = 0u;
        u32 bfinal = 0u;
        do
        {
            u32 btype = 0u;
            if (!inflateReadBits(br, 1, bfinal) || !inflateReadBits(br, 2, btype))
            {
                return false;
            }
            if (btype == 0u)
            {
                inflateAlignByte(br);
                u8 hdr[4];
                for (int i = 0; i < 4; i++)
                {
                    if (!inflateReadAlignedByte(br, hdr[i]))
                    {
                        return false;
                    }
                }
                u16 slen = static_cast<u16>(static_cast<u16>(hdr[0]) | (static_cast<u16>(hdr[1]) << 8));
                u16 nlen = static_cast<u16>(static_cast<u16>(hdr[2]) | (static_cast<u16>(hdr[3]) << 8));
                if (static_cast<u16>(slen ^ nlen) != 0xFFFFu)
                {
                    return false;
                }
                if (slen > dstCap - dp)
                {
                    return false;
                }
                for (u32 k = 0u; k < static_cast<u32>(slen); k++)
                {
                    if (!inflateReadAlignedByte(br, dst[dp++]))
                    {
                        return false;
                    }
                }
            }
            else if (btype == 1u)
            {
                if (!inflateBuildFixed(*work) || !inflateDecodeCodes(br, *work, dst, dstCap, dp))
                {
                    return false;
                }
            }
            else if (btype == 2u)
            {
                if (!inflateBuildDynamic(br, *work) || !inflateDecodeCodes(br, *work, dst, dstCap, dp))
                {
                    return false;
                }
            }
            else
            {
                return false;
            }
        } while (bfinal == 0u);

        inflateAlignByte(br);
        u8 adl[4];
        for (int i = 0; i < 4; i++)
        {
            if (!inflateReadAlignedByte(br, adl[i]))
            {
                return false;
            }
        }
        u32 wantAdler = (static_cast<u32>(adl[0]) << 24) | (static_cast<u32>(adl[1]) << 16)
                        | (static_cast<u32>(adl[2]) << 8) | static_cast<u32>(adl[3]);
        if (adler32Compute(dst, dp) != wantAdler)
        {
            return false;
        }
        outLen = dp;
        return true;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
}
}
