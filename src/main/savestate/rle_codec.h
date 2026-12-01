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

    inline u32 rleYieldBudgetWords(u32* sinceYieldBytes, u32 irqYieldBytes, RleYieldFn yieldFn, void* yieldCtx)
    {
        if (yieldFn == NULL || sinceYieldBytes == NULL || irqYieldBytes < 4u)
        {
            return 0x3FFFFFFFu;
        }
        if (*sinceYieldBytes >= irqYieldBytes)
        {
            yieldFn(yieldCtx);
            *sinceYieldBytes = 0u;
        }
        u32 rem = (irqYieldBytes - *sinceYieldBytes) >> 2;
        return rem > 0u ? rem : 1u;
    }

    inline void rleChargeScanWords(u32 words, u32* sinceYieldBytes, u32 irqYieldBytes,
                                   RleYieldFn yieldFn, void* yieldCtx)
    {
        if (yieldFn == NULL || sinceYieldBytes == NULL || irqYieldBytes < 4u)
        {
            return;
        }
        *sinceYieldBytes += (words << 2);
        if (*sinceYieldBytes >= irqYieldBytes)
        {
            yieldFn(yieldCtx);
            *sinceYieldBytes = 0u;
        }
    }

    // Specialized fast path for plain Word-RLE (base == NULL): single-pass direct
    // write into dst with chunked IRQ-yield bounds (0 per-word yield checks).
    inline RleEncodeResult encodeWordRlePlain(const u32* src, u32 totalWords, u32* dst, u32 dstCapWords,
                                              RleYieldFn yieldFn, void* yieldCtx,
                                              u32* sinceYieldBytes, u32 irqYieldBytes)
    {
        RleEncodeResult res = {0u, 0u, false};
        u32 i = 0u;
        u32 outPos = 0u;
        while (i < totalWords)
        {
            u32 v = src[i];
            if (v == 0u && i + 1u < totalWords && src[i + 1u] == 0u)
            {
                if (dstCapWords - outPos < 1u)
                {
                    break;
                }
                u32 runCap = totalWords - i;
                if (runCap > kRleCountMask)
                {
                    runCap = kRleCountMask;
                }
                u32 run = 2u;
                rleChargeScanWords(2u, sinceYieldBytes, irqYieldBytes, yieldFn, yieldCtx);
                while (run < runCap)
                {
                    u32 bud = rleYieldBudgetWords(sinceYieldBytes, irqYieldBytes, yieldFn, yieldCtx);
                    u32 step = runCap - run;
                    if (step > bud)
                    {
                        step = bud;
                    }
                    const u32* p = src + i + run;
                    const u32* e = p + step;
                    const u32* e4 = p + (step & ~3u);
                    while (p < e4 && (p[0] | p[1] | p[2] | p[3]) == 0u)
                    {
                        p += 4;
                    }
                    while (p < e && *p == 0u)
                    {
                        p++;
                    }
                    u32 got = static_cast<u32>(p - (src + i + run));
                    run += got;
                    bool stopped = (p < e);
                    rleChargeScanWords(got + (stopped ? 1u : 0u), sinceYieldBytes, irqYieldBytes, yieldFn, yieldCtx);
                    if (stopped)
                    {
                        break;
                    }
                }
                dst[outPos++] = (kRleOpZero << kRleOpShift) | run;
                i += run;
                continue;
            }
            if (v != 0u && i + 2u < totalWords && src[i + 1u] == v && src[i + 2u] == v)
            {
                if (dstCapWords - outPos < 2u)
                {
                    break;
                }
                u32 runCap = totalWords - i;
                if (runCap > kRleCountMask)
                {
                    runCap = kRleCountMask;
                }
                u32 run = 3u;
                rleChargeScanWords(3u, sinceYieldBytes, irqYieldBytes, yieldFn, yieldCtx);
                while (run < runCap)
                {
                    u32 bud = rleYieldBudgetWords(sinceYieldBytes, irqYieldBytes, yieldFn, yieldCtx);
                    u32 step = runCap - run;
                    if (step > bud)
                    {
                        step = bud;
                    }
                    const u32* p = src + i + run;
                    const u32* e = p + step;
                    while (p < e && *p == v)
                    {
                        p++;
                    }
                    u32 got = static_cast<u32>(p - (src + i + run));
                    run += got;
                    bool stopped = (p < e);
                    rleChargeScanWords(got + (stopped ? 1u : 0u), sinceYieldBytes, irqYieldBytes, yieldFn, yieldCtx);
                    if (stopped)
                    {
                        break;
                    }
                }
                dst[outPos++] = (kRleOpConst << kRleOpShift) | run;
                dst[outPos++] = v;
                i += run;
                continue;
            }

            if (dstCapWords - outPos < 2u)
            {
                break;
            }
            u32 maxLit = dstCapWords - outPos - 1u;
            if (maxLit > kRleCountMask)
            {
                maxLit = kRleCountMask;
            }
            if (maxLit > totalWords - i)
            {
                maxLit = totalWords - i;
            }
            u32 tagPos = outPos++;
            u32 lit = 1u;
            dst[outPos++] = v;
            rleChargeScanWords(1u, sinceYieldBytes, irqYieldBytes, yieldFn, yieldCtx);
            while (lit < maxLit)
            {
                u32 bud = rleYieldBudgetWords(sinceYieldBytes, irqYieldBytes, yieldFn, yieldCtx);
                u32 step = maxLit - lit;
                if (step > bud)
                {
                    step = bud;
                }
                u32 k = i + lit;
                u32 kEnd = k + step;
                u32 safeEnd = (totalWords >= 2u && kEnd > totalWords - 2u) ? (totalWords - 2u) : kEnd;
                u32* outP = dst + outPos;
                const u32* sp = src + k;
                const u32* spSafe = src + safeEnd;
                while (sp < spSafe)
                {
                    u32 w0 = sp[0];
                    u32 w1 = sp[1];
                    if (w0 == w1 && (w0 == 0u || sp[2] == w0))
                    {
                        break;
                    }
                    *outP++ = w0;
                    sp++;
                }
                k = static_cast<u32>(sp - src);
                if (sp == spSafe)
                {
                    while (k < kEnd)
                    {
                        u32 wk = src[k];
                        if (wk == 0u)
                        {
                            if (k + 1u < totalWords && src[k + 1u] == 0u)
                            {
                                break;
                            }
                        }
                        else if (k + 2u < totalWords && src[k + 1u] == wk && src[k + 2u] == wk)
                        {
                            break;
                        }
                        *outP++ = wk;
                        k++;
                    }
                }
                u32 got = k - (i + lit);
                outPos += got;
                lit += got;
                rleChargeScanWords(got, sinceYieldBytes, irqYieldBytes, yieldFn, yieldCtx);
                if (k < kEnd)
                {
                    break;
                }
            }
            dst[tagPos] = (kRleOpLiteral << kRleOpShift) | lit;
            i += lit;
        }
        res.inWords = i;
        res.outWords = outPos;
        res.complete = (i == totalWords);
        return res;
    }

    // Specialized fast path for XOR-baseline-diff Word-RLE (base != NULL).
    inline RleEncodeResult encodeWordRleDiff(const u32* src, const u32* base, u32 totalWords,
                                             u32* dst, u32 dstCapWords,
                                             RleYieldFn yieldFn, void* yieldCtx,
                                             u32* sinceYieldBytes, u32 irqYieldBytes)
    {
        RleEncodeResult res = {0u, 0u, false};
        u32 i = 0u;
        u32 outPos = 0u;
        while (i < totalWords)
        {
            u32 v = src[i] ^ base[i];
            if (v == 0u && i + 1u < totalWords && src[i + 1u] == base[i + 1u])
            {
                if (dstCapWords - outPos < 1u)
                {
                    break;
                }
                u32 runCap = totalWords - i;
                if (runCap > kRleCountMask)
                {
                    runCap = kRleCountMask;
                }
                u32 run = 2u;
                rleChargeScanWords(2u, sinceYieldBytes, irqYieldBytes, yieldFn, yieldCtx);
                while (run < runCap)
                {
                    u32 bud = rleYieldBudgetWords(sinceYieldBytes, irqYieldBytes, yieldFn, yieldCtx);
                    u32 step = runCap - run;
                    if (step > bud)
                    {
                        step = bud;
                    }
                    const u32* ps = src + i + run;
                    const u32* pb = base + i + run;
                    const u32* pe = ps + step;
                    const u32* pe4 = ps + (step & ~3u);
                    while (ps < pe4 && ((ps[0] ^ pb[0]) | (ps[1] ^ pb[1]) | (ps[2] ^ pb[2]) | (ps[3] ^ pb[3])) == 0u)
                    {
                        ps += 4;
                        pb += 4;
                    }
                    while (ps < pe && *ps == *pb)
                    {
                        ps++;
                        pb++;
                    }
                    u32 got = static_cast<u32>(ps - (src + i + run));
                    run += got;
                    bool stopped = (ps < pe);
                    rleChargeScanWords(got + (stopped ? 1u : 0u), sinceYieldBytes, irqYieldBytes, yieldFn, yieldCtx);
                    if (stopped)
                    {
                        break;
                    }
                }
                dst[outPos++] = (kRleOpZero << kRleOpShift) | run;
                i += run;
                continue;
            }
            if (v != 0u && i + 2u < totalWords && (src[i + 1u] ^ base[i + 1u]) == v
                && (src[i + 2u] ^ base[i + 2u]) == v)
            {
                if (dstCapWords - outPos < 2u)
                {
                    break;
                }
                u32 runCap = totalWords - i;
                if (runCap > kRleCountMask)
                {
                    runCap = kRleCountMask;
                }
                u32 run = 3u;
                rleChargeScanWords(3u, sinceYieldBytes, irqYieldBytes, yieldFn, yieldCtx);
                while (run < runCap)
                {
                    u32 bud = rleYieldBudgetWords(sinceYieldBytes, irqYieldBytes, yieldFn, yieldCtx);
                    u32 step = runCap - run;
                    if (step > bud)
                    {
                        step = bud;
                    }
                    const u32* ps = src + i + run;
                    const u32* pb = base + i + run;
                    const u32* pe = ps + step;
                    while (ps < pe && (*ps ^ *pb) == v)
                    {
                        ps++;
                        pb++;
                    }
                    u32 got = static_cast<u32>(ps - (src + i + run));
                    run += got;
                    bool stopped = (ps < pe);
                    rleChargeScanWords(got + (stopped ? 1u : 0u), sinceYieldBytes, irqYieldBytes, yieldFn, yieldCtx);
                    if (stopped)
                    {
                        break;
                    }
                }
                dst[outPos++] = (kRleOpConst << kRleOpShift) | run;
                dst[outPos++] = v;
                i += run;
                continue;
            }

            if (dstCapWords - outPos < 2u)
            {
                break;
            }
            u32 maxLit = dstCapWords - outPos - 1u;
            if (maxLit > kRleCountMask)
            {
                maxLit = kRleCountMask;
            }
            if (maxLit > totalWords - i)
            {
                maxLit = totalWords - i;
            }
            u32 tagPos = outPos++;
            u32 lit = 1u;
            dst[outPos++] = v;
            rleChargeScanWords(1u, sinceYieldBytes, irqYieldBytes, yieldFn, yieldCtx);
            while (lit < maxLit)
            {
                u32 bud = rleYieldBudgetWords(sinceYieldBytes, irqYieldBytes, yieldFn, yieldCtx);
                u32 step = maxLit - lit;
                if (step > bud)
                {
                    step = bud;
                }
                u32 k = i + lit;
                u32 kEnd = k + step;
                u32* outP = dst + outPos;
                while (k < kEnd)
                {
                    u32 wk = src[k] ^ base[k];
                    if (wk == 0u)
                    {
                        if (k + 1u < totalWords && src[k + 1u] == base[k + 1u])
                        {
                            break;
                        }
                    }
                    else if (k + 2u < totalWords && (src[k + 1u] ^ base[k + 1u]) == wk
                             && (src[k + 2u] ^ base[k + 2u]) == wk)
                    {
                        break;
                    }
                    *outP++ = wk;
                    k++;
                }
                u32 got = k - (i + lit);
                outPos += got;
                lit += got;
                rleChargeScanWords(got, sinceYieldBytes, irqYieldBytes, yieldFn, yieldCtx);
                if (k < kEnd)
                {
                    break;
                }
            }
            dst[tagPos] = (kRleOpLiteral << kRleOpShift) | lit;
            i += lit;
        }
        res.inWords = i;
        res.outWords = outPos;
        res.complete = (i == totalWords);
        return res;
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
        if (base != NULL)
        {
            return encodeWordRleDiff(src, base, totalWords, dst, dstCapWords,
                                     yieldFn, yieldCtx, sinceYieldBytes, irqYieldBytes);
        }
        return encodeWordRlePlain(src, totalWords, dst, dstCapWords,
                                  yieldFn, yieldCtx, sinceYieldBytes, irqYieldBytes);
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
                        u32 j = 0u;
                        for (; j < n; j++)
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
                        u32* p = d;
                        u32 w = n;
                        for (; w >= 8u; w -= 8u, p += 8)
                        {
                            p[0] = 0u; p[1] = 0u; p[2] = 0u; p[3] = 0u;
                            p[4] = 0u; p[5] = 0u; p[6] = 0u; p[7] = 0u;
                        }
                        for (; w > 0u; w--)
                        {
                            *p++ = 0u;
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
                        u32* p = d;
                        u32 w = n;
                        for (; w >= 8u; w -= 8u, p += 8)
                        {
                            p[0] = val; p[1] = val; p[2] = val; p[3] = val;
                            p[4] = val; p[5] = val; p[6] = val; p[7] = val;
                        }
                        for (; w > 0u; w--)
                        {
                            *p++ = val;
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
                        u32* p = d;
                        const u32* q = s;
                        u32 w = n;
                        for (; w >= 8u; w -= 8u, p += 8, q += 8)
                        {
                            u32 a0 = q[0], a1 = q[1], a2 = q[2], a3 = q[3];
                            u32 a4 = q[4], a5 = q[5], a6 = q[6], a7 = q[7];
                            p[0] = a0; p[1] = a1; p[2] = a2; p[3] = a3;
                            p[4] = a4; p[5] = a5; p[6] = a6; p[7] = a7;
                        }
                        for (; w > 0u; w--)
                        {
                            *p++ = *q++;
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
