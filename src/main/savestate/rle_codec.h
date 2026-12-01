#pragma once

#include <stddef.h>
#include <types.h>

// Pure C++03 word-aligned RLE + XOR-baseline-diff codec for savestate records.
// Zero Wii/Brawl dependencies so host tests fuzz the exact same code compiled
// into TrainingModeMain.rel.
namespace tm {
namespace savestate {
    enum RecordEncoding {
        kEncRaw = 0,         // storedLen == rawLen; raw copy (unaligned, <16 B, or incompressible)
        kEncWordRle = 1,     // 32-bit word-aligned zero / const / literal RLE
        kEncDataDiffRle = 2  // 32-bit word-aligned RLE of (liveWord ^ baselineWord)
    };

    enum {
        kRecordHeader = 16,                     // 4 x u32; preserves 8-byte alignment for copy128()
        kMinRoom = kRecordHeader + 0x40,        // 80 B minimum before rolling to next chunk
        kRecFlagsMagic = 0x52450000u,           // "RE" in bits [31:16]
        kRecModeMask = 0x00000003u,             // bits [1:0]: RecordEncoding
        kRecBaseShift = 8,                      // bits [15:8]: baseline slice index
        kRecBaseMask = 0x0000FF00u,
        // Word-RLE 32-bit tag: [31:30] opcode, [29:0] word count (1..0x3FFFFFFF)
        kRleOpShift = 30,
        kRleCountMask = 0x3FFFFFFFu,
        kRleOpZero = 0u,                        // 1 word:  emit `count` words of 0 (break-even: >= 2)
        kRleOpConst = 1u,                       // 2 words: tag + val; emit `count` copies of `val` (>= 3)
        kRleOpLiteral = 2u                      // 1+count: tag + `count` literal words
        // op == 3 is reserved / invalid
    };

    struct RecordHeader {
        u32 addr;       // +0x00: destination virtual address
        u32 rawLen;     // +0x04: uncompressed byte length (> 0)
        u32 storedLen;  // +0x08: stored payload byte length (> 0)
        u32 flags;      // +0x0C: kRecFlagsMagic | (baseIdx << 8) | mode
    };

    struct RleEncodeResult {
        u32 inWords;
        u32 outWords;
        bool complete;
    };

    typedef void (*RleYieldFn)(void* ctx);
    typedef void (*RleTileFn)(void* ctx, u32* tileDst, u32 tileWords, bool dirty);

    inline u32 rleWordAt(const u32* src, const u32* base, u32 idx)
    {
        return base != NULL ? (src[idx] ^ base[idx]) : src[idx];
    }

    inline void rleAccountScan(u32 wordsScanned, u32* sinceYieldBytes, u32 irqYieldBytes,
                               RleYieldFn yieldFn, void* yieldCtx)
    {
        if (yieldFn == NULL || sinceYieldBytes == NULL || irqYieldBytes == 0u)
        {
            return;
        }
        u32 add = wordsScanned << 2;
        *sinceYieldBytes += add;
        if (*sinceYieldBytes >= irqYieldBytes)
        {
            yieldFn(yieldCtx);
            *sinceYieldBytes = 0u;
        }
    }

    // Single-pass bounded encoder writing directly into dst[0..dstCapWords).
    // Never writes past dstCapWords and never allocates scratch memory.
    inline RleEncodeResult encodeWordRleBounded(const u32* src, const u32* base, u32 totalWords,
                                                u32* dst, u32 dstCapWords,
                                                RleYieldFn yieldFn = NULL, void* yieldCtx = NULL,
                                                u32* sinceYieldBytes = NULL, u32 irqYieldBytes = 0u)
    {
        RleEncodeResult res = {0u, 0u, false};
        if (src == NULL || dst == NULL)
        {
            return res;
        }
        if (totalWords == 0u)
        {
            res.complete = true;
            return res;
        }

        u32 i = 0u;
        u32 outPos = 0u;
        u32 yieldChunkWords = (yieldFn != NULL && sinceYieldBytes != NULL && irqYieldBytes >= 4u)
                                  ? (irqYieldBytes >> 2)
                                  : 0u;

        while (i < totalWords)
        {
            u32 v = rleWordAt(src, base, i);
            // Measure run length capped to kRleCountMask, yielding on source bytes scanned.
            u32 run = 1u;
            u32 runCap = totalWords - i;
            if (runCap > kRleCountMask)
            {
                runCap = kRleCountMask;
            }
            u32 scanSince = 1u;
            while (run < runCap && rleWordAt(src, base, i + run) == v)
            {
                run++;
                scanSince++;
                if (yieldChunkWords != 0u && scanSince >= yieldChunkWords)
                {
                    rleAccountScan(scanSince, sinceYieldBytes, irqYieldBytes, yieldFn, yieldCtx);
                    scanSince = 0u;
                }
            }
            if (scanSince > 0u)
            {
                rleAccountScan(scanSince, sinceYieldBytes, irqYieldBytes, yieldFn, yieldCtx);
            }

            if (v == 0u && run >= 2u)
            {
                if (dstCapWords - outPos < 1u)
                {
                    break;
                }
                dst[outPos++] = (kRleOpZero << kRleOpShift) | run;
                i += run;
                continue;
            }
            if (v != 0u && run >= 3u)
            {
                if (dstCapWords - outPos < 2u)
                {
                    break;
                }
                dst[outPos++] = (kRleOpConst << kRleOpShift) | run;
                dst[outPos++] = v;
                i += run;
                continue;
            }

            // Literal run: needs at least 2 output words (1 tag + >= 1 literal).
            if (dstCapWords - outPos < 2u)
            {
                break;
            }
            u32 maxLit = dstCapWords - outPos - 1u;
            if (maxLit > kRleCountMask)
            {
                maxLit = kRleCountMask;
            }
            u32 litStart = i;
            // We already scanned `run` words (1 if v==0, 1..2 if v!=0) that did not form a compressible run.
            u32 k = i + run;
            if (k - litStart > maxLit)
            {
                k = litStart + maxLit;
            }
            u32 litScan = 0u;
            while (k < totalWords && (k - litStart) < maxLit)
            {
                u32 wk = rleWordAt(src, base, k);
                if (wk == 0u && k + 1u < totalWords && rleWordAt(src, base, k + 1u) == 0u)
                {
                    break;
                }
                if (wk != 0u && k + 2u < totalWords && rleWordAt(src, base, k + 1u) == wk
                    && rleWordAt(src, base, k + 2u) == wk)
                {
                    break;
                }
                k++;
                litScan++;
                if (yieldChunkWords != 0u && litScan >= yieldChunkWords)
                {
                    rleAccountScan(litScan, sinceYieldBytes, irqYieldBytes, yieldFn, yieldCtx);
                    litScan = 0u;
                }
            }
            if (litScan > 0u)
            {
                rleAccountScan(litScan, sinceYieldBytes, irqYieldBytes, yieldFn, yieldCtx);
            }

            u32 litCount = k - litStart;
            dst[outPos++] = (kRleOpLiteral << kRleOpShift) | litCount;
            for (u32 j = 0u; j < litCount; j++)
            {
                dst[outPos++] = rleWordAt(src, base, litStart + j);
            }
            i = k;
        }

        res.inWords = i;
        res.outWords = outPos;
        res.complete = (i == totalWords);
        return res;
    }

    // O(tokens) pre-restore validator: inspects only tag words and jumps over literals.
    // Returns true iff the stream consumes exactly storedWords and emits exactly rawWords
    // with zero reserved opcodes, zero-count tokens, or integer overflows.
    inline bool validateWordRle(const u32* src, u32 storedWords, u32 rawWords)
    {
        if (src == NULL || storedWords == 0u || rawWords == 0u)
        {
            return false;
        }
        u32 inPos = 0u;
        u32 outPos = 0u;
        while (inPos < storedWords)
        {
            u32 tag = src[inPos++];
            u32 op = tag >> kRleOpShift;
            u32 count = tag & kRleCountMask;
            if (count == 0u || count > rawWords - outPos)
            {
                return false;
            }
            if (op == kRleOpZero)
            {
                outPos += count;
            }
            else if (op == kRleOpConst)
            {
                if (inPos >= storedWords)
                {
                    return false;
                }
                inPos++;
                outPos += count;
            }
            else if (op == kRleOpLiteral)
            {
                if (count > storedWords - inPos)
                {
                    return false;
                }
                inPos += count;
                outPos += count;
            }
            else
            {
                return false;
            }
        }
        return inPos == storedWords && outPos == rawWords;
    }

    // Tiled Word-RLE / XOR-baseline-diff decoder. Processes output in <= tileWords chunks
    // (e.g., 4096 words = 16 KiB to stay L1D-hot on Broadway) and invokes tileFn per tile
    // with `dirty = false` when a kEncDataDiffRle zero-run tile matched live memory already.
    inline bool decodeWordRleTiled(const u32* src, u32 storedWords, u32* dst, const u32* base,
                                   u32 rawWords, u32 tileWords = 4096u,
                                   RleTileFn tileFn = NULL, void* tileCtx = NULL)
    {
        if (src == NULL || dst == NULL || storedWords == 0u || rawWords == 0u)
        {
            return false;
        }
        if (tileWords == 0u)
        {
            tileWords = 4096u;
        }
        u32 inPos = 0u;
        u32 outPos = 0u;
        while (inPos < storedWords)
        {
            u32 tag = src[inPos++];
            u32 op = tag >> kRleOpShift;
            u32 count = tag & kRleCountMask;
            if (count == 0u || count > rawWords - outPos)
            {
                return false;
            }
            if (op == kRleOpZero)
            {
                u32 rem = count;
                while (rem > 0u)
                {
                    u32 n = rem < tileWords ? rem : tileWords;
                    u32* d = dst + outPos;
                    bool dirty = false;
                    if (base != NULL)
                    {
                        const u32* b = base + outPos;
                        for (u32 j = 0u; j < n; j++)
                        {
                            u32 want = b[j];
                            if (d[j] != want)
                            {
                                d[j] = want;
                                dirty = true;
                            }
                        }
                    }
                    else
                    {
                        for (u32 j = 0u; j < n; j++)
                        {
                            d[j] = 0u;
                        }
                        dirty = true;
                    }
                    if (tileFn != NULL)
                    {
                        tileFn(tileCtx, d, n, dirty);
                    }
                    outPos += n;
                    rem -= n;
                }
            }
            else if (op == kRleOpConst)
            {
                if (inPos >= storedWords)
                {
                    return false;
                }
                u32 val = src[inPos++];
                u32 rem = count;
                while (rem > 0u)
                {
                    u32 n = rem < tileWords ? rem : tileWords;
                    u32* d = dst + outPos;
                    if (base != NULL)
                    {
                        const u32* b = base + outPos;
                        for (u32 j = 0u; j < n; j++)
                        {
                            d[j] = b[j] ^ val;
                        }
                    }
                    else
                    {
                        for (u32 j = 0u; j < n; j++)
                        {
                            d[j] = val;
                        }
                    }
                    if (tileFn != NULL)
                    {
                        tileFn(tileCtx, d, n, true);
                    }
                    outPos += n;
                    rem -= n;
                }
            }
            else if (op == kRleOpLiteral)
            {
                if (count > storedWords - inPos)
                {
                    return false;
                }
                u32 rem = count;
                while (rem > 0u)
                {
                    u32 n = rem < tileWords ? rem : tileWords;
                    u32* d = dst + outPos;
                    const u32* s = src + inPos;
                    if (base != NULL)
                    {
                        const u32* b = base + outPos;
                        for (u32 j = 0u; j < n; j++)
                        {
                            d[j] = b[j] ^ s[j];
                        }
                    }
                    else
                    {
                        for (u32 j = 0u; j < n; j++)
                        {
                            d[j] = s[j];
                        }
                    }
                    if (tileFn != NULL)
                    {
                        tileFn(tileCtx, d, n, true);
                    }
                    inPos += n;
                    outPos += n;
                    rem -= n;
                }
            }
            else
            {
                return false;
            }
        }
        return inPos == storedWords && outPos == rawWords;
    }
}
}
