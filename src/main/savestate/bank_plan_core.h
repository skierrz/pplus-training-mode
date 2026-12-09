#pragma once

#include <types.h>

// Pure C++03 savestate bank layout, interval-span, gap-enumeration,
// eviction-order, and compaction-cursor geometry. Zero Brawl headers,
// zero allocations; shared between `snapshot_bank.cpp` on PowerPC and
// adversarial host property tests.
namespace tm {
namespace savestate {
    struct BankSlotSpan {
        u32 sc;
        u32 sp;
        u32 ec;
        u32 ep;
        u32 bytes;
    };

    inline u32 bankLin(u32 chunk, u32 pos)
    {
        return (chunk << 28) + pos;
    }

    inline u32 bankSpanBytes(const u32* chunkLens, u32 chunkCount, u32 sc, u32 sp, u32 lc, u32 lp)
    {
        if (chunkLens == NULL || chunkCount == 0u || sc >= chunkCount || lc >= chunkCount
            || bankLin(sc, sp) >= bankLin(lc, lp))
        {
            return 0u;
        }
        if (sp > chunkLens[sc])
        {
            sp = chunkLens[sc];
        }
        if (lp > chunkLens[lc])
        {
            lp = chunkLens[lc];
        }
        if (sc == lc)
        {
            return lp > sp ? (lp - sp) : 0u;
        }
        u32 total = chunkLens[sc] - sp;
        for (u32 c = sc + 1u; c < lc; c++)
        {
            total += chunkLens[c];
        }
        return total + lp;
    }

    inline bool bankSlotFirst(const u32* lo, const u32* hi, u32 chunkCount, u32& chunk, u32& pos)
    {
        for (u32 c = 0u; c < chunkCount; c++)
        {
            if (hi[c] > lo[c])
            {
                chunk = c;
                pos = lo[c];
                return true;
            }
        }
        return false;
    }

    inline bool bankSlotLast(const u32* lo, const u32* hi, u32 chunkCount, u32& chunk, u32& pos)
    {
        for (u32 c = chunkCount; c-- > 0u;)
        {
            if (hi[c] > lo[c])
            {
                chunk = c;
                pos = hi[c];
                return true;
            }
        }
        return false;
    }

    // Inserts `span` into `used[0..usedCount)` sorted ascending by start linear offset.
    inline void bankInsertUsedSpan(BankSlotSpan* used, u32& usedCount, const BankSlotSpan& span)
    {
        u32 fl = bankLin(span.sc, span.sp);
        u32 ins = usedCount++;
        while (ins > 0u && bankLin(used[ins - 1u].sc, used[ins - 1u].sp) > fl)
        {
            used[ins] = used[ins - 1u];
            ins--;
        }
        used[ins] = span;
    }

    // Enumerates free gaps in [(0, baseEndPos), (chunkCount - 1, chunkLens[chunkCount - 1]))
    // of size >= `minRoom`, sorted descending by capacity so callers probe the largest gap first.
    // Returns total free bytes across those gaps.
    inline u32 bankEnumerateGaps(const u32* chunkLens, u32 chunkCount, u32 baseEndPos,
                                 const BankSlotSpan* used, u32 usedCount, u32 minRoom,
                                 BankSlotSpan* gapsOut, u32& gapCountOut)
    {
        gapCountOut = 0u;
        if (chunkLens == NULL || chunkCount == 0u || gapsOut == NULL)
        {
            return 0u;
        }
        u32 endChunk = chunkCount - 1u;
        u32 endPos = chunkLens[endChunk];
        u32 totalFree = 0u;
        u32 curC = 0u;
        u32 curP = baseEndPos <= chunkLens[0] ? baseEndPos : chunkLens[0];
        for (u32 i = 0u; i <= usedCount; i++)
        {
            u32 limC = i < usedCount ? used[i].sc : endChunk;
            u32 limP = i < usedCount ? used[i].sp : endPos;
            u32 gb = bankSpanBytes(chunkLens, chunkCount, curC, curP, limC, limP);
            if (gb >= minRoom)
            {
                totalFree += gb;
                u32 ins = gapCountOut++;
                while (ins > 0u && gapsOut[ins - 1u].bytes < gb)
                {
                    gapsOut[ins] = gapsOut[ins - 1u];
                    ins--;
                }
                gapsOut[ins].sc = curC;
                gapsOut[ins].sp = curP;
                gapsOut[ins].ec = limC;
                gapsOut[ins].ep = limP;
                gapsOut[ins].bytes = gb;
            }
            if (i < usedCount && bankLin(used[i].ec, used[i].ep) > bankLin(curC, curP))
            {
                curC = used[i].ec;
                curP = used[i].ep;
            }
        }
        return totalFree;
    }

    // Picks the next quick slot to evict when freeing room for the recording start state:
    // oldest non-quickSlotIdx quick slot first (lowest loopPass), quickSlotIdx (slot 0) last.
    inline int bankPickEvictVictim(const bool* valid, const u32* loopPass, int maxQuickSlots, int quickSlotIdx)
    {
        if (valid == NULL || loopPass == NULL || maxQuickSlots <= 0)
        {
            return -1;
        }
        int victim = -1;
        for (int s = 0; s < maxQuickSlots; s++)
        {
            if (s == quickSlotIdx)
            {
                continue;
            }
            if (valid[s] && (victim < 0 || loopPass[s] < loopPass[victim]))
            {
                victim = s;
            }
        }
        if (victim < 0 && quickSlotIdx >= 0 && quickSlotIdx < maxQuickSlots && valid[quickSlotIdx])
        {
            victim = quickSlotIdx;
        }
        return victim;
    }

    // Validates a packed record's `storedLen` against remaining bytes `avail` in the source
    // chunk, rejecting zero-length records and u32 8-byte alignment wraparound.
    inline bool bankValidateRecordSpan(u32 storedLen, u32 avail, u32& alignedOut)
    {
        if (storedLen == 0u || storedLen > 0xFFFFFFF8u || storedLen > avail)
        {
            return false;
        }
        u32 aligned = (storedLen + 7u) & ~7u;
        if (aligned > avail)
        {
            return false;
        }
        alignedOut = aligned;
        return true;
    }

    // Advances compaction cursor (dstC, dstPos) across chunk boundaries until `recTotal`
    // bytes fit in chunk `dstC`. Returns false if the bank runs out of space.
    inline bool bankAdvanceCompactionCursor(const u32* chunkLens, u32 chunkCount, u32 recTotal,
                                            u32& dstC, u32& dstPos)
    {
        if (chunkLens == NULL || recTotal == 0u)
        {
            return false;
        }
        while (dstC < chunkCount && (dstPos > chunkLens[dstC] || recTotal > chunkLens[dstC] - dstPos))
        {
            dstC++;
            dstPos = 0u;
        }
        return dstC < chunkCount;
    }
}
}
