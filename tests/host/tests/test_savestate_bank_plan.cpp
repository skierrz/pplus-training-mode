// Host unit & adversarial property tests for savestate bank layout,
// multi-chunk spans, gap enumeration, eviction order, record validation,
// and compaction invariants (src/main/savestate/bank_plan_core.h).
#include <string.h>

#include "host/prop.h"
#include "host/test.h"
#include "main/savestate/bank_plan_core.h"

using namespace tm;
using namespace tm::savestate;
using namespace host::prop;

TEST(savestate_bank_plan, multi_chunk_spans_and_descending_gaps)
{
    const u32 lens[3] = {1000u, 2000u, 1500u};
    // Span from (0, 200) to (2, 300) = (1000 - 200) + 2000 + 300 = 3100.
    CHECK_EQ(3100u, bankSpanBytes(lens, 3u, 0u, 200u, 2u, 300u));
    // Reversed / equal / out-of-bounds spans must yield 0.
    CHECK_EQ(0u, bankSpanBytes(lens, 3u, 1u, 500u, 1u, 500u));
    CHECK_EQ(0u, bankSpanBytes(lens, 3u, 2u, 10u, 1u, 10u));
    CHECK_EQ(0u, bankSpanBytes(lens, 3u, 3u, 0u, 2u, 10u));

    // Insert 2 out-of-order used spans and verify ascending sort + descending gap order.
    BankSlotSpan used[4];
    u32 usedCount = 0u;
    BankSlotSpan b = {1u, 600u, 2u, 200u, bankSpanBytes(lens, 3u, 1u, 600u, 2u, 200u)};
    BankSlotSpan a = {0u, 400u, 0u, 900u, bankSpanBytes(lens, 3u, 0u, 400u, 0u, 900u)};
    bankInsertUsedSpan(used, usedCount, b);
    bankInsertUsedSpan(used, usedCount, a);
    REQUIRE(2u == usedCount);
    CHECK_EQ(0u, used[0].sc);
    CHECK_EQ(1u, used[1].sc);

    // Base ends at (0, 100):
    // Gap 0: (0,100)..(0,400) = 300
    // Gap 1: (0,900)..(1,600) = 100 + 600 = 700
    // Gap 2: (2,200)..(2,1500) = 1300
    BankSlotSpan gaps[5];
    u32 gapCount = 0u;
    u32 totalFree = bankEnumerateGaps(lens, 3u, 100u, used, usedCount, 64u, gaps, gapCount);
    REQUIRE(3u == gapCount);
    CHECK_EQ(2300u, totalFree);
    CHECK_EQ(1300u, gaps[0].bytes);
    CHECK_EQ(700u, gaps[1].bytes);
    CHECK_EQ(300u, gaps[2].bytes);
}

TEST(savestate_bank_plan, eviction_picks_oldest_non_zero_first_and_slot_zero_last)
{
    bool valid[8] = {true, true, false, true, true, false, false, false};
    u32 pass[8] = {10u, 50u, 0u, 20u, 40u, 0u, 0u, 0u};

    // Even though slot 0 has the lowest loopPass (10), non-zero slots evict first: 3 (20), 4 (40), 1 (50), then 0 (10).
    int v1 = bankPickEvictVictim(valid, pass, 8, 0);
    CHECK_EQ(3, v1);
    valid[v1] = false;

    int v2 = bankPickEvictVictim(valid, pass, 8, 0);
    CHECK_EQ(4, v2);
    valid[v2] = false;

    int v3 = bankPickEvictVictim(valid, pass, 8, 0);
    CHECK_EQ(1, v3);
    valid[v3] = false;

    int v4 = bankPickEvictVictim(valid, pass, 8, 0);
    CHECK_EQ(0, v4);
    valid[v4] = false;

    CHECK_EQ(-1, bankPickEvictVictim(valid, pass, 8, 0));
}

TEST(savestate_bank_plan, record_span_rejects_zero_overflow_and_oversize)
{
    u32 aligned = 999u;
    CHECK(!bankValidateRecordSpan(0u, 1024u, aligned));
    CHECK(!bankValidateRecordSpan(0xFFFFFFFAu, 0xFFFFFFFFu, aligned));
    CHECK(!bankValidateRecordSpan(0xFFFFFFF9u, 0xFFFFFFFFu, aligned));
    CHECK(!bankValidateRecordSpan(100u, 96u, aligned));
    CHECK(!bankValidateRecordSpan(100u, 100u, aligned)); // 100 aligns to 104 > 100
    CHECK(bankValidateRecordSpan(100u, 104u, aligned));
    CHECK_EQ(104u, aligned);
    CHECK(bankValidateRecordSpan(16u, 16u, aligned));
    CHECK_EQ(16u, aligned);
}

TEST(savestate_bank_plan, randomized_multi_chunk_gap_and_compaction_invariants)
{
    const int iters = envFuzzIters(150);
    Rng rng(envFuzzSeed(0x8811u));

    for (int t = 0; t < iters; t++)
    {
        u32 chunkCount = rng.u32Range(1u, 6u);
        u32 lens[6];
        u32 totalCap = 0u;
        for (u32 c = 0u; c < chunkCount; c++)
        {
            lens[c] = rng.u32Range(256u, 4096u) & ~7u;
            totalCap += lens[c];
        }
        u32 baseEnd = rng.u32Range(0u, lens[0] / 2u) & ~7u;

        // Place up to 5 non-overlapping variable-size slots across chunks.
        BankSlotSpan used[6];
        u32 usedCount = 0u;
        u32 curC = 0u;
        u32 curP = baseEnd;
        u32 totalUsed = 0u;
        u32 slotCount = rng.u32Range(0u, 5u);
        for (u32 s = 0u; s < slotCount && curC < chunkCount; s++)
        {
            u32 skip = rng.u32Range(0u, 256u) & ~7u;
            while (curC < chunkCount && skip > lens[curC] - curP)
            {
                skip -= (lens[curC] - curP);
                curC++;
                curP = 0u;
            }
            if (curC >= chunkCount)
            {
                break;
            }
            u32 sc = curC, sp = curP;
            u32 want = rng.u32Range(32u, 640u) & ~7u;
            u32 rem = want;
            while (curC < chunkCount && rem > lens[curC] - curP)
            {
                rem -= (lens[curC] - curP);
                curC++;
                curP = 0u;
            }
            if (curC >= chunkCount)
            {
                break;
            }
            curP += rem;
            BankSlotSpan span;
            span.sc = sc;
            span.sp = sp;
            span.ec = curC;
            span.ep = curP;
            span.bytes = bankSpanBytes(lens, chunkCount, sc, sp, curC, curP);
            CHECK_EQ(want, span.bytes);
            totalUsed += span.bytes;
            bankInsertUsedSpan(used, usedCount, span);
        }

        // Verify exact space conservation when minRoom == 0: baseEnd + totalUsed + totalFree == totalCap.
        BankSlotSpan gaps[8];
        u32 gapCount = 0u;
        u32 totalFree = bankEnumerateGaps(lens, chunkCount, baseEnd, used, usedCount, 1u, gaps, gapCount);
        CHECK_EQ(totalCap, baseEnd + totalUsed + totalFree);
        for (u32 g = 1u; g < gapCount; g++)
        {
            CHECK(gaps[g - 1u].bytes >= gaps[g].bytes);
        }

        // Verify compaction cursor packs records monotonically without exceeding chunk bounds.
        u32 dstC = 0u;
        u32 dstP = baseEnd;
        for (u32 r = 0u; r < 12u; r++)
        {
            u32 recLen = rng.u32Range(16u, 256u) & ~7u;
            u32 prevLin = bankLin(dstC, dstP);
            if (bankAdvanceCompactionCursor(lens, chunkCount, recLen, dstC, dstP))
            {
                CHECK(dstC < chunkCount);
                CHECK(dstP + recLen <= lens[dstC]);
                CHECK(bankLin(dstC, dstP) >= prevLin);
                dstP += recLen;
            }
            else
            {
                break;
            }
        }
    }
}
