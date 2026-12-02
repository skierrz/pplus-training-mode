#pragma once

#include <stddef.h>
#include <string.h>
#include <types.h>

// Pure C++03 word-aligned RLE + XOR-baseline-diff codec for savestate records.
// Zero Wii/Brawl dependencies so host tests fuzz the exact same code compiled
// into TrainingModeMain.rel.
namespace tm {
namespace savestate {
    enum RecordEncoding {
        kEncRaw = 0,          // storedLen == rawLen; raw copy (unaligned, <16 B, or incompressible)
        kEncWordRle = 1,      // 32-bit word-aligned zero / const / literal RLE
        kEncDataDiffRle = 2,  // 32-bit word-aligned RLE of (liveWord ^ baselineWord)
        kEncAnchorDeltaRle = 3 // 32-bit word-aligned RLE of (liveWord ^ decodedAnchorWord)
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
    typedef void (*RleCopyFn)(void* dst, const void* src, u32 bytes);

    inline u32 rleWordAt(const u32* src, const u32* base, u32 idx)
    {
        return base != NULL ? (src[idx] ^ base[idx]) : src[idx];
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    inline void rleZeroWords(u32* dst, u32 words)
    {
#ifdef __MWERKS__
        if (words >= 2u && (reinterpret_cast<u32>(dst) & 7u) != 0u)
        {
            *dst++ = 0u;
            words--;
        }
        double* d64 = reinterpret_cast<double*>(dst);
        for (u32 dwords = words >> 1; dwords > 0u; dwords--)
        {
            *d64++ = 0.0;
        }
        if ((words & 1u) != 0u)
        {
            *reinterpret_cast<u32*>(d64) = 0u;
        }
#else
        memset(dst, 0, words << 2);
#endif
    }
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
    inline u32 rleStepCap(u32 rem, u32* sinceYieldBytes, u32 irqYieldBytes, RleYieldFn yieldFn, void* yieldCtx)
    {
        u32 bud = rleYieldBudgetWords(sinceYieldBytes, irqYieldBytes, yieldFn, yieldCtx);
        return rem < bud ? rem : bud;
    }

    inline u32 rleClampRun(u32 rem)
    {
        return rem > kRleCountMask ? static_cast<u32>(kRleCountMask) : rem;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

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
        while (i < totalWords)
        {
            u32 v = rleWordAt(src, base, i);
            if (v == 0u && i + 1u < totalWords && rleWordAt(src, base, i + 1u) == 0u)
            {
                if (dstCapWords - outPos < 1u)
                {
                    break;
                }
                u32 runCap = rleClampRun(totalWords - i);
                u32 run = 2u;
                rleChargeScanWords(2u, sinceYieldBytes, irqYieldBytes, yieldFn, yieldCtx);
                while (run < runCap)
                {
                    u32 step = rleStepCap(runCap - run, sinceYieldBytes, irqYieldBytes, yieldFn, yieldCtx);
                    const u32* ps = src + i + run;
                    const u32* pe = ps + step;
                    if (base == NULL)
                    {
                        const u32* pe4 = ps + (step & ~3u);
                        while (ps < pe4 && (ps[0] | ps[1] | ps[2] | ps[3]) == 0u)
                        {
                            ps += 4;
                        }
                        while (ps < pe && *ps == 0u)
                        {
                            ps++;
                        }
                    }
                    else
                    {
                        const u32* pb = base + i + run;
                        while (ps < pe && *ps == *pb)
                        {
                            ps++;
                            pb++;
                        }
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
            if (v != 0u && i + 2u < totalWords && rleWordAt(src, base, i + 1u) == v
                && rleWordAt(src, base, i + 2u) == v)
            {
                if (dstCapWords - outPos < 2u)
                {
                    break;
                }
                u32 runCap = rleClampRun(totalWords - i);
                u32 run = 3u;
                rleChargeScanWords(3u, sinceYieldBytes, irqYieldBytes, yieldFn, yieldCtx);
                while (run < runCap)
                {
                    u32 step = rleStepCap(runCap - run, sinceYieldBytes, irqYieldBytes, yieldFn, yieldCtx);
                    u32 k = i + run;
                    u32 kEnd = k + step;
                    while (k < kEnd && rleWordAt(src, base, k) == v)
                    {
                        k++;
                    }
                    u32 got = k - (i + run);
                    run += got;
                    bool stopped = (k < kEnd);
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
            u32 maxLit = rleClampRun(dstCapWords - outPos - 1u);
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
                u32 step = rleStepCap(maxLit - lit, sinceYieldBytes, irqYieldBytes, yieldFn, yieldCtx);
                u32 k = i + lit;
                u32 kEnd = k + step;
                u32* outP = dst + outPos;
                if (base == NULL)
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
                else
                {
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

    // L1D-tiled decoder with dirty-tile skip for zero/unchanged spans.
    // For each tile of up to `tileWords` words, calls `tileFn(tileCtx, dstTile, n, dirty)`.
    // When `base != NULL`, reconstructs `dst[k] = base[k] ^ decoded[k]`; for zero runs
    // where dst already equals base, skips writing and passes dirty = false (0 cache dirtying).
    inline bool decodeWordRleTiled(const u32* src, u32 storedWords, u32* dst, const u32* base,
                                   u32 rawWords, u32 tileWords = 4096u, RleTileFn tileFn = NULL,
                                   void* tileCtx = NULL, RleCopyFn copyFn = NULL)
    {
        if (src == NULL || dst == NULL || storedWords == 0u || rawWords == 0u)
        {
            return false;
        }
        if (tileWords == 0u)
        {
            tileWords = rawWords;
        }
        u32 inPos = 0u;
        u32 outPos = 0u;
        u32 tileStart = 0u;
        bool tileDirty = false;
        while (inPos < storedWords)
        {
            u32 tag = src[inPos++];
            u32 op = tag >> kRleOpShift;
            u32 count = tag & kRleCountMask;
            if (count == 0u || count > rawWords - outPos)
            {
                return false;
            }
            if (op == kRleOpConst && inPos >= storedWords)
            {
                return false;
            }
            if (op == kRleOpLiteral && count > storedWords - inPos)
            {
                return false;
            }
            if (op > kRleOpLiteral)
            {
                return false;
            }
            u32 val = (op == kRleOpConst) ? src[inPos++] : 0u;
            u32 rem = count;
            while (rem > 0u)
            {
                u32 tileRoom = tileWords - (outPos - tileStart);
                u32 n = rem < tileRoom ? rem : tileRoom;
                u32* d = dst + outPos;
                const u32* b = base != NULL ? base + outPos : NULL;
                bool dirty = true;
                if (op == kRleOpZero)
                {
                    dirty = false;
                    if (b != NULL)
                    {
                        for (u32 j = 0u; j < n; j++)
                        {
                            if (d[j] != b[j])
                            {
                                d[j] = b[j];
                                dirty = true;
                            }
                        }
                    }
                    else
                    {
                        u32 j = 0u;
                        while (j + 4u <= n && (d[j] | d[j + 1u] | d[j + 2u] | d[j + 3u]) == 0u)
                        {
                            j += 4u;
                        }
                        while (j < n && d[j] == 0u)
                        {
                            j++;
                        }
                        if (j < n)
                        {
                            dirty = true;
                            rleZeroWords(d + j, n - j);
                        }
                    }
                }
                else if (op == kRleOpConst)
                {
                    for (u32 j = 0u; j < n; j++)
                    {
                        d[j] = b != NULL ? (b[j] ^ val) : val;
                    }
                }
                else
                {
                    const u32* s = src + inPos;
                    if (b != NULL)
                    {
                        for (u32 j = 0u; j < n; j++)
                        {
                            d[j] = b[j] ^ s[j];
                        }
                    }
                    else if (n >= 32u && copyFn != NULL)
                    {
                        copyFn(d, s, n << 2);
                    }
                    else
                    {
                        for (u32 j = 0u; j < n; j++)
                        {
                            d[j] = s[j];
                        }
                    }
                    inPos += n;
                }
                if (dirty)
                {
                    tileDirty = true;
                }
                outPos += n;
                rem -= n;
                if (outPos - tileStart == tileWords)
                {
                    if (tileFn != NULL)
                    {
                        tileFn(tileCtx, dst + tileStart, tileWords, tileDirty);
                    }
                    tileStart = outPos;
                    tileDirty = false;
                }
            }
        }
        if (outPos > tileStart && tileFn != NULL)
        {
            tileFn(tileCtx, dst + tileStart, outPos - tileStart, tileDirty);
        }
        return inPos == storedWords && outPos == rawWords;
    }

    // Zero-allocation streaming word cursor over a compressed kEncWordRle or raw
    // kEncRaw anchor record (32 bytes on stack; allows inter-slot XOR-RLE delta
    // encoding and decoding with 0 B scratch RAM).
    struct RleWordCursor {
        const u32* src;
        u32 totalStored;
        u32 pos;
        u32 runRem;
        u32 runVal;
        u8 mode;
        u8 op;
        u8 failed;
        u8 pad;

        void init(const u32* payload, u32 storedWords, u8 encMode)
        {
            src = payload;
            totalStored = storedWords;
            pos = 0u;
            runRem = 0u;
            runVal = 0u;
            mode = encMode;
            op = 0u;
            failed = (payload == NULL || storedWords == 0u
                      || (encMode != kEncRaw && encMode != kEncWordRle))
                         ? 1u
                         : 0u;
            pad = 0u;
        }

        bool nextWord(u32& out)
        {
            if (failed != 0u)
            {
                return false;
            }
            if (mode == kEncRaw)
            {
                if (pos >= totalStored)
                {
                    failed = 1u;
                    return false;
                }
                out = src[pos++];
                return true;
            }
            while (runRem == 0u)
            {
                if (pos >= totalStored)
                {
                    failed = 1u;
                    return false;
                }
                u32 tag = src[pos++];
                u32 curOp = tag >> kRleOpShift;
                u32 cnt = tag & kRleCountMask;
                if (cnt == 0u || curOp > kRleOpLiteral)
                {
                    failed = 1u;
                    return false;
                }
                if (curOp == kRleOpZero)
                {
                    op = static_cast<u8>(curOp);
                    runVal = 0u;
                    runRem = cnt;
                }
                else if (curOp == kRleOpConst)
                {
                    if (pos >= totalStored)
                    {
                        failed = 1u;
                        return false;
                    }
                    op = static_cast<u8>(curOp);
                    runVal = src[pos++];
                    runRem = cnt;
                }
                else
                {
                    if (cnt > totalStored - pos)
                    {
                        failed = 1u;
                        return false;
                    }
                    op = static_cast<u8>(curOp);
                    runRem = cnt;
                }
            }
            runRem--;
            if (op == kRleOpLiteral)
            {
                out = src[pos++];
            }
            else
            {
                out = runVal;
            }
            return true;
        }

        bool atEnd() const
        {
            return failed == 0u && runRem == 0u && pos == totalStored;
        }
    };

    // Single-pass bounded XOR-RLE delta encoder streaming anchor words from a
    // compressed kEncWordRle or kEncRaw anchor record (0 B scratch RAM).
    inline RleEncodeResult encodeWordDeltaAgainstRleBounded(const u32* src, const u32* anchorPayload,
                                                            u32 anchorStoredWords, u8 anchorMode, u32 totalWords,
                                                            u32* dst, u32 dstCapWords,
                                                            RleYieldFn yieldFn = NULL, void* yieldCtx = NULL,
                                                            u32* sinceYieldBytes = NULL, u32 irqYieldBytes = 0u)
    {
        RleEncodeResult res = {0u, 0u, false};
        if (src == NULL || dst == NULL || anchorPayload == NULL || anchorStoredWords == 0u)
        {
            return res;
        }
        if (totalWords == 0u)
        {
            res.complete = true;
            return res;
        }
        RleWordCursor anchor;
        anchor.init(anchorPayload, anchorStoredWords, anchorMode);
        if (anchor.failed != 0u)
        {
            return res;
        }

        // Maintain a 3-word lookahead ring of XOR delta values so run detection
        // stays single-pass over the anchor stream with O(1) stack.
        u32 la[3] = {0u, 0u, 0u};
        u32 laCount = 0u;
        u32 fetched = 0u;
        while (laCount < 3u && fetched < totalWords)
        {
            u32 aw = 0u;
            if (!anchor.nextWord(aw))
            {
                return res;
            }
            la[laCount++] = src[fetched++] ^ aw;
        }

        u32 i = 0u;
        u32 outPos = 0u;
        while (i < totalWords)
        {
            u32 v = la[0];
            // Zero run (>= 2 identical words to anchor)
            if (v == 0u && laCount >= 2u && la[1] == 0u)
            {
                if (dstCapWords - outPos < 1u)
                {
                    break;
                }
                u32 run = 0u;
                u32 runCap = rleClampRun(totalWords - i);
                while (run < runCap && laCount > 0u && la[0] == 0u)
                {
                    run++;
                    la[0] = la[1];
                    la[1] = la[2];
                    laCount--;
                    if (fetched < totalWords)
                    {
                        u32 aw = 0u;
                        if (!anchor.nextWord(aw))
                        {
                            return res;
                        }
                        la[laCount++] = src[fetched++] ^ aw;
                    }
                    rleChargeScanWords(1u, sinceYieldBytes, irqYieldBytes, yieldFn, yieldCtx);
                }
                dst[outPos++] = (kRleOpZero << kRleOpShift) | run;
                i += run;
                continue;
            }
            // Constant non-zero XOR run (>= 3)
            if (v != 0u && laCount >= 3u && la[1] == v && la[2] == v)
            {
                if (dstCapWords - outPos < 2u)
                {
                    break;
                }
                u32 run = 0u;
                u32 runCap = rleClampRun(totalWords - i);
                while (run < runCap && laCount > 0u && la[0] == v)
                {
                    run++;
                    la[0] = la[1];
                    la[1] = la[2];
                    laCount--;
                    if (fetched < totalWords)
                    {
                        u32 aw = 0u;
                        if (!anchor.nextWord(aw))
                        {
                            return res;
                        }
                        la[laCount++] = src[fetched++] ^ aw;
                    }
                    rleChargeScanWords(1u, sinceYieldBytes, irqYieldBytes, yieldFn, yieldCtx);
                }
                dst[outPos++] = (kRleOpConst << kRleOpShift) | run;
                dst[outPos++] = v;
                i += run;
                continue;
            }
            // Literal run
            if (dstCapWords - outPos < 2u)
            {
                break;
            }
            u32 maxLit = rleClampRun(dstCapWords - outPos - 1u);
            if (maxLit > totalWords - i)
            {
                maxLit = totalWords - i;
            }
            u32 tagPos = outPos++;
            u32 lit = 0u;
            while (lit < maxLit && laCount > 0u)
            {
                if (lit > 0u)
                {
                    u32 wk = la[0];
                    if (wk == 0u && laCount >= 2u && la[1] == 0u)
                    {
                        break;
                    }
                    if (wk != 0u && laCount >= 3u && la[1] == wk && la[2] == wk)
                    {
                        break;
                    }
                }
                dst[outPos++] = la[0];
                lit++;
                la[0] = la[1];
                la[1] = la[2];
                laCount--;
                if (fetched < totalWords)
                {
                    u32 aw = 0u;
                    if (!anchor.nextWord(aw))
                    {
                        return res;
                    }
                    la[laCount++] = src[fetched++] ^ aw;
                }
                rleChargeScanWords(1u, sinceYieldBytes, irqYieldBytes, yieldFn, yieldCtx);
            }
            dst[tagPos] = (kRleOpLiteral << kRleOpShift) | lit;
            i += lit;
        }
        res.inWords = i;
        res.outWords = outPos;
        res.complete = (i == totalWords) && anchor.atEnd();
        return res;
    }

    // L1D-tiled streaming decoder for kEncAnchorDeltaRle records against a
    // compressed kEncWordRle or kEncRaw anchor record. Zero scratch RAM; skips
    // writing unchanged words on zero-delta runs so L1D tiles stay clean.
    inline bool decodeWordDeltaRleTiled(const u32* deltaSrc, u32 deltaWords, const u32* anchorPayload,
                                        u32 anchorStoredWords, u8 anchorMode, u32* dst, u32 rawWords,
                                        u32 tileWords = 4096u, RleTileFn tileFn = NULL, void* tileCtx = NULL)
    {
        if (deltaSrc == NULL || anchorPayload == NULL || dst == NULL || deltaWords == 0u
            || anchorStoredWords == 0u || rawWords == 0u)
        {
            return false;
        }
        RleWordCursor anchor;
        anchor.init(anchorPayload, anchorStoredWords, anchorMode);
        if (anchor.failed != 0u)
        {
            return false;
        }
        if (tileWords == 0u)
        {
            tileWords = rawWords;
        }
        u32 inPos = 0u;
        u32 outPos = 0u;
        u32 tileStart = 0u;
        bool tileDirty = false;
        while (inPos < deltaWords)
        {
            u32 tag = deltaSrc[inPos++];
            u32 op = tag >> kRleOpShift;
            u32 count = tag & kRleCountMask;
            if (count == 0u || count > rawWords - outPos || op > kRleOpLiteral)
            {
                return false;
            }
            if (op == kRleOpConst && inPos >= deltaWords)
            {
                return false;
            }
            if (op == kRleOpLiteral && count > deltaWords - inPos)
            {
                return false;
            }
            u32 cval = (op == kRleOpConst) ? deltaSrc[inPos++] : 0u;
            u32 rem = count;
            while (rem > 0u)
            {
                u32 tileRoom = tileWords - (outPos - tileStart);
                u32 n = rem < tileRoom ? rem : tileRoom;
                u32* d = dst + outPos;
                bool dirty = false;
                if (op == kRleOpZero)
                {
                    for (u32 j = 0u; j < n; j++)
                    {
                        u32 aw = 0u;
                        if (!anchor.nextWord(aw))
                        {
                            return false;
                        }
                        if (d[j] != aw)
                        {
                            d[j] = aw;
                            dirty = true;
                        }
                    }
                }
                else if (op == kRleOpConst)
                {
                    for (u32 j = 0u; j < n; j++)
                    {
                        u32 aw = 0u;
                        if (!anchor.nextWord(aw))
                        {
                            return false;
                        }
                        u32 want = aw ^ cval;
                        if (d[j] != want)
                        {
                            d[j] = want;
                            dirty = true;
                        }
                    }
                }
                else
                {
                    const u32* s = deltaSrc + inPos;
                    for (u32 j = 0u; j < n; j++)
                    {
                        u32 aw = 0u;
                        if (!anchor.nextWord(aw))
                        {
                            return false;
                        }
                        u32 want = aw ^ s[j];
                        if (d[j] != want)
                        {
                            d[j] = want;
                            dirty = true;
                        }
                    }
                    inPos += n;
                }
                if (dirty)
                {
                    tileDirty = true;
                }
                outPos += n;
                rem -= n;
                if (outPos - tileStart == tileWords)
                {
                    if (tileFn != NULL)
                    {
                        tileFn(tileCtx, dst + tileStart, tileWords, tileDirty);
                    }
                    tileStart = outPos;
                    tileDirty = false;
                }
            }
        }
        if (outPos > tileStart && tileFn != NULL)
        {
            tileFn(tileCtx, dst + tileStart, outPos - tileStart, tileDirty);
        }
        return inPos == deltaWords && outPos == rawWords && anchor.atEnd();
    }
}
}
