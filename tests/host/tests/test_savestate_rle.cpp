// Host unit & adversarial fuzz tests for src/main/savestate/rle_codec.h
#include <string.h>

#include "host/fakes.h"
#include "host/test.h"
#include "main/savestate/cache_ops.h"
#include "main/savestate/rle_codec.h"
#include "main/savestate/snd_reconcile.h"

using namespace tm::savestate;

namespace {
    struct RleRng {
        u32 s;
        u32 next()
        {
            s ^= s << 13;
            s ^= s >> 17;
            s ^= s << 5;
            return s;
        }
    };

    struct YieldCounter {
        int yields;
    };

    static void countYield(void* ctx)
    {
        static_cast<YieldCounter*>(ctx)->yields++;
    }

    struct TileStats {
        int totalTiles;
        int dirtyTiles;
        int cleanTiles;
        u32 totalWords;
    };

    static void recordTile(void* ctx, u32*, u32 words, bool dirty)
    {
        TileStats* st = static_cast<TileStats*>(ctx);
        st->totalTiles++;
        if (dirty)
        {
            st->dirtyTiles++;
        }
        else
        {
            st->cleanTiles++;
        }
        st->totalWords += words;
    }
}

TEST(savestate_rle, deterministic_patterns_and_run_thresholds)
{
    static u32 src[8192];
    static u32 enc[8200];
    static u32 dec[8192];

    // 1. All zeros: 64 KiB (16384 B -> 4096 words) collapses to 1 word (4 B).
    memset(src, 0, 4096u * 4u);
    RleEncodeResult r = encodeWordRleBounded(src, NULL, 4096u, enc, 4096u);
    CHECK(r.complete);
    CHECK_EQ(4096u, r.inWords);
    CHECK_EQ(1u, r.outWords);
    CHECK(validateWordRle(enc, r.outWords, 4096u));
    memset(dec, 0xA5, 4096u * 4u);
    CHECK(decodeWordRleTiled(enc, r.outWords, dec, NULL, 4096u));
    CHECK(memcmp(src, dec, 4096u * 4u) == 0);

    // 2. All constant non-zero (0xCCCCCCCC Brawl poison) collapses to 2 words (8 B).
    for (u32 i = 0; i < 1024u; i++)
    {
        src[i] = 0xCCCCCCCCu;
    }
    r = encodeWordRleBounded(src, NULL, 1024u, enc, 1024u);
    CHECK(r.complete);
    CHECK_EQ(2u, r.outWords);
    CHECK(validateWordRle(enc, r.outWords, 1024u));
    memset(dec, 0, 1024u * 4u);
    CHECK(decodeWordRleTiled(enc, r.outWords, dec, NULL, 1024u));
    CHECK(memcmp(src, dec, 1024u * 4u) == 0);

    // 3. Mixed threshold cases: 1 zero (literal), 2 zeros (zero-run), 2 consts (literal),
    // 3 consts (const-run), embedded single zero inside literals.
    const u32 mixed[] = {
        0x11111111u, 0u, 0x22222222u, 0x33333333u, 0x33333333u, // 5 literals (no split!)
        0u, 0u,                                                 // zero run (2)
        0x44444444u, 0x44444444u, 0x44444444u,                  // const run (3)
        0x55555555u                                             // 1 trailing literal
    };
    const u32 nMixed = sizeof(mixed) / sizeof(mixed[0]);
    r = encodeWordRleBounded(mixed, NULL, nMixed, enc, 64u);
    CHECK(r.complete);
    CHECK_EQ(nMixed, r.inWords);
    // 1+5 (lit) + 1 (zero2) + 2 (const3) + 1+1 (lit1) = 11 words.
    CHECK_EQ(11u, r.outWords);
    CHECK(validateWordRle(enc, r.outWords, nMixed));
    memset(dec, 0xEE, sizeof(mixed));
    CHECK(decodeWordRleTiled(enc, r.outWords, dec, NULL, nMixed));
    CHECK(memcmp(mixed, dec, sizeof(mixed)) == 0);
}

TEST(savestate_rle, worst_case_incompressible_bounds_and_canary_safety)
{
    static u32 src[2048];
    static u32 enc[2064];
    static u32 dec[2048];
    const u32 kCanary = 0xDEADBEEFu;

    RleRng rng = {0x12345678u};
    for (u32 i = 0; i < 2048u; i++)
    {
        src[i] = rng.next();
    }

    // Worst-case bound: random noise fits within W + 1 words.
    RleEncodeResult r = encodeWordRleBounded(src, NULL, 2048u, enc, 2049u);
    CHECK(r.complete);
    CHECK(r.outWords <= 2049u);
    CHECK(validateWordRle(enc, r.outWords, 2048u));
    CHECK(decodeWordRleTiled(enc, r.outWords, dec, NULL, 2048u));
    CHECK(memcmp(src, dec, 2048u * 4u) == 0);

    // Strict raw-fallback cap: cap = W - 1 forces incomplete abort without touching canary!
    for (u32 cap = 1u; cap <= 64u; cap += 7u)
    {
        for (u32 j = 0; j < 80u; j++)
        {
            enc[j] = kCanary;
        }
        RleEncodeResult br = encodeWordRleBounded(src, NULL, 128u, enc, cap);
        CHECK(!br.complete);
        CHECK(br.outWords <= cap);
        for (u32 j = cap; j < 80u; j++)
        {
            CHECK_EQ(kCanary, enc[j]);
        }
        if (br.inWords > 0u)
        {
            CHECK(validateWordRle(enc, br.outWords, br.inWords));
            CHECK(decodeWordRleTiled(enc, br.outWords, dec, NULL, br.inWords));
            CHECK(memcmp(src, dec, br.inWords * 4u) == 0);
        }
    }
}

TEST(savestate_rle, data_baseline_xor_diff_and_dirty_tile_skip)
{
    enum { kWords = 16384 }; // 64 KiB (4 x 16 KiB tiles)
    static u32 base[kWords];
    static u32 liveA[kWords];
    static u32 liveB[kWords];
    static u32 enc[kWords + 8];

    RleRng rng = {0xCAFEBABEu};
    for (u32 i = 0; i < kWords; i++)
    {
        base[i] = rng.next();
        liveA[i] = base[i];
        liveB[i] = base[i];
    }
    // Mutate only 32 words in tile 1 of liveA (99.8% unchanged vs baseline).
    for (u32 i = 4200u; i < 4232u; i++)
    {
        liveA[i] ^= 0x00FF00AAu;
    }
    // Mutate DIFFERENT words in tile 3 of liveB (so restoring liveA over liveB must
    // rewrite those tile-3 words back to `base` even though liveA's delta there is 0!).
    for (u32 i = 13000u; i < 13010u; i++)
    {
        liveB[i] = 0x13572468u;
    }

    RleEncodeResult r = encodeWordRleBounded(liveA, base, kWords, enc, kWords);
    CHECK(r.complete);
    CHECK(r.outWords < 64u); // massive compression over 16384 words!
    CHECK(validateWordRle(enc, r.outWords, kWords));

    // Restore liveA directly over mutated liveB; verify bit-exact recovery AND clean-tile skips.
    TileStats st;
    memset(&st, 0, sizeof(st));
    CHECK(decodeWordRleTiled(enc, r.outWords, liveB, base, kWords, 4096u, recordTile, &st));
    CHECK(memcmp(liveA, liveB, sizeof(liveA)) == 0);
    CHECK_EQ(static_cast<u32>(kWords), st.totalWords);
    CHECK(st.cleanTiles >= 1); // Tile 0 and Tile 2 were already equal to base -> skipped cache dirtying!
    CHECK(st.dirtyTiles >= 2); // Tile 1 (delta) and Tile 3 (restored to base) were dirty!
}

TEST(savestate_rle, source_byte_irq_yield_cadence_on_all_zero_input)
{
    enum { kWords = 65536 }; // 256 KiB of zeros -> 4 x 64 KiB IRQ yields
    static u32 zeros[kWords];
    static u32 enc[16];
    memset(zeros, 0, sizeof(zeros));

    YieldCounter yc = {0};
    u32 since = 0u;
    RleEncodeResult r = encodeWordRleBounded(zeros, NULL, kWords, enc, 16u, countYield, &yc, &since, 65536u);
    CHECK(r.complete);
    CHECK_EQ(1u, r.outWords);
    CHECK(yc.yields >= 4); // Must yield on source bytes scanned even when output is 4 bytes!
}

TEST(savestate_rle, adversarial_corrupt_streams_rejected_with_zero_oob)
{
    enum { kCanaryWords = 16, kDstWords = 128 };
    static u32 guardBuf[kCanaryWords + kDstWords + kCanaryWords];
    u32* dst = guardBuf + kCanaryWords;
    const u32 kCanary = 0x5A5AA5A5u;

    // Explicit edge-case corrupt streams
    const u32 badOp3[] = {(3u << kRleOpShift) | 1u};
    const u32 badZeroCount[] = {(kRleOpZero << kRleOpShift) | 0u};
    const u32 badOverflow[] = {(kRleOpZero << kRleOpShift) | 10u, (kRleOpZero << kRleOpShift) | kRleCountMask};
    const u32 badTruncConst[] = {(kRleOpConst << kRleOpShift) | 4u};
    const u32 badTruncLit[] = {(kRleOpLiteral << kRleOpShift) | 4u, 1u, 2u};
    const u32 badTrailing[] = {(kRleOpZero << kRleOpShift) | 4u, 0x12345678u};
    CHECK(!validateWordRle(badOp3, 1u, 1u));
    CHECK(!validateWordRle(badZeroCount, 1u, 1u));
    CHECK(!validateWordRle(badOverflow, 2u, 16u));
    CHECK(!validateWordRle(badTruncConst, 1u, 4u));
    CHECK(!validateWordRle(badTruncLit, 3u, 4u));
    CHECK(!validateWordRle(badTrailing, 2u, 4u));

    // 10,000 deterministic PRNG fuzz cases: random buffers + mutated valid streams.
    RleRng rng = {0x9E3779B9u};
    u32 stream[64];
    u32 rawSrc[kDstWords];
    for (int iter = 0; iter < 10000; iter++)
    {
        u32 rawWords = 1u + (rng.next() % kDstWords);
        u32 storedWords = 1u + (rng.next() % 64u);
        if ((iter & 3) == 0)
        {
            // Mutate a real encoded stream (bit flip or truncation).
            for (u32 j = 0; j < rawWords; j++)
            {
                rawSrc[j] = (rng.next() & 3u) == 0u ? 0u : rng.next();
            }
            RleEncodeResult er = encodeWordRleBounded(rawSrc, NULL, rawWords, stream, 64u);
            if (er.complete && er.outWords > 0u)
            {
                storedWords = er.outWords;
                if ((iter & 4) != 0 && storedWords > 1u)
                {
                    storedWords = rng.next() % storedWords; // truncate
                }
                else
                {
                    u32 idx = rng.next() % storedWords;
                    stream[idx] ^= (1u << (rng.next() & 31u)); // bit flip
                }
            }
        }
        else
        {
            for (u32 j = 0; j < storedWords; j++)
            {
                stream[j] = rng.next();
            }
        }

        for (u32 j = 0; j < kCanaryWords; j++)
        {
            guardBuf[j] = kCanary;
            guardBuf[kCanaryWords + kDstWords + j] = kCanary;
        }
        bool valid = validateWordRle(stream, storedWords, rawWords);
        bool decoded = decodeWordRleTiled(stream, storedWords, dst, NULL, rawWords, 32u);
        CHECK_EQ(valid, decoded);
        for (u32 j = 0; j < kCanaryWords; j++)
        {
            CHECK_EQ(kCanary, guardBuf[j]);
            CHECK_EQ(kCanary, guardBuf[kCanaryWords + kDstWords + j]);
        }
    }
}

TEST(savestate_rle, sound_group_reconciliation_handles_respawn_eviction_and_unique_claims)
{
    SndGroupEntry live[kMaxSndEntries];
    memset(live, 0, sizeof(live));

    // Entry 0: static sound heap (heapIdx 1, non-dynamic), Entry 1..2: Pokemon dynamic groups (heapIdx 3, 4).
    live[0].inUse = 1; live[0].heapIdx = 1; live[0].sndGroupId = 0x10; live[0].handle = 0x00010100;
    live[1].inUse = 1; live[1].heapIdx = 3; live[1].sndGroupId = 0xA1; live[1].handle = 0x00020301;
    live[2].inUse = 1; live[2].heapIdx = 4; live[2].sndGroupId = 0xA2; live[2].handle = 0x00050401;
    CHECK_EQ(2, countDynSndGroups(live));

    // 1. Respawned Pokemon A1 moved to a new handle (0x00020301 vs saved 0x00010301);
    //    non-owner archive referencing A2 keeps -1.
    SavedSndArc arcs[2];
    arcs[0].arcAddr = 0x81200000u; arcs[0].sndGroup = 0xA1; arcs[0].handle = 0x00010301;
    arcs[1].arcAddr = 0x81200040u; arcs[1].sndGroup = 0xA2; arcs[1].handle = -1;
    s32 resolved[kMaxSavedSndArcs];
    CHECK(resolveSndArcHandles(live, 2, arcs, 2, false, resolved));
    CHECK_EQ(0x00020301, resolved[0]);
    CHECK_EQ(-1, resolved[1]);

    // 2. Dynamic count mismatch (extra Pokemon loaded since save) refuses cleanly.
    live[3].inUse = 1; live[3].heapIdx = 5; live[3].sndGroupId = 0xA3; live[3].handle = 0x00060501;
    CHECK(!resolveSndArcHandles(live, 2, arcs, 2, false, resolved));
    live[3].inUse = 0;

    // 3. Evicted sound group refuses cleanly even if another group replaced it at same count.
    live[1].sndGroupId = 0xB9;
    CHECK(!resolveSndArcHandles(live, 2, arcs, 2, false, resolved));
    live[1].sndGroupId = 0xA1;

    // 4. Two owners of the same sndGroupId must never double-claim the single live handle.
    arcs[1].sndGroup = 0xA1;
    arcs[1].handle = 0x00010302;
    CHECK(!resolveSndArcHandles(live, 2, arcs, 2, false, resolved));
    // With two live entries for 0xA1, each owner gets a distinct handle (preferring exact match
    // even when the second owner's exact handle appears first in the live table).
    live[1].handle = 0x00010302;
    live[2].sndGroupId = 0xA1;
    live[2].handle = 0x00020301;
    CHECK(resolveSndArcHandles(live, 2, arcs, 2, false, resolved));
    CHECK_EQ(0x00020301, resolved[0]);
    CHECK_EQ(0x00010302, resolved[1]);

    // 5. Overflowed capture fails closed.
    CHECK(!resolveSndArcHandles(live, 2, arcs, 2, true, resolved));
}

TEST(savestate_rle, inter_slot_xor_rle_delta_roundtrip_ratio_and_hostile_streams)
{
    enum { kWords = 8192 }; // 32 KiB simulated gameplay heap
    static u32 anchorRaw[kWords];
    static u32 anchorRle[kWords + 16];
    static u32 slot1Raw[kWords];
    static u32 deltaRle[kWords + 16];
    static u32 decoded[kWords];

    // Simulate realistic match heap: mixed zero runs, poison runs, and live structs.
    RleRng rng = {0x9E3779B9u};
    for (u32 i = 0; i < kWords; i++)
    {
        if ((i & 0x3Fu) < 24u)
        {
            anchorRaw[i] = 0u;
        }
        else if ((i & 0x3Fu) < 32u)
        {
            anchorRaw[i] = 0xCCCCCCCCu;
        }
        else
        {
            anchorRaw[i] = rng.next();
        }
        slot1Raw[i] = anchorRaw[i];
    }
    // Mutate ~5% of words between Anchor Slot 0 and Slot 1 (typical multi-frame delta).
    for (u32 i = 0; i < kWords; i += 20u)
    {
        slot1Raw[i] ^= (0x00010001u * (i + 1u));
    }

    // 1. Compress Anchor Slot 0 with standard kEncWordRle.
    RleEncodeResult ar = encodeWordRleBounded(anchorRaw, NULL, kWords, anchorRle, kWords + 16u);
    CHECK(ar.complete);
    CHECK(ar.outWords < kWords);

    // 2. Encode Slot 1 directly as streaming XOR-RLE delta against compressed Anchor Slot 0 (0 B scratch!).
    YieldCounter yc = {0};
    u32 since = 0u;
    RleEncodeResult dr = encodeWordDeltaAgainstRleBounded(
        slot1Raw, anchorRle, ar.outWords, kEncWordRle, kWords,
        deltaRle, kWords + 16u, countYield, &yc, &since, 4096u);
    CHECK(dr.complete);
    CHECK_EQ(static_cast<u32>(kWords), dr.inWords);
    CHECK(yc.yields > 0);
    // Delta must compress dramatically smaller than standalone Anchor RLE (< 25% of raw!).
    CHECK(dr.outWords * 4u < kWords);
    CHECK(validateWordRle(deltaRle, dr.outWords, kWords));

    // 3. Streaming L1D-tiled decode over cold buffer verifies 100% bit-exact reconstruction.
    memset(decoded, 0x5A, sizeof(decoded));
    TileStats ts = {0, 0, 0, 0u};
    CHECK(decodeWordDeltaRleTiled(deltaRle, dr.outWords, anchorRle, ar.outWords, kEncWordRle,
                                  decoded, kWords, 2048u, recordTile, &ts));
    CHECK_EQ(4, ts.totalTiles);
    CHECK_EQ(static_cast<u32>(kWords), ts.totalWords);
    CHECK(memcmp(slot1Raw, decoded, sizeof(decoded)) == 0);

    // 4. Second restore over already-matching buffer skips dirtying unchanged tiles!
    // Make tile 2 (words 4096..6143) completely identical to anchorRaw, re-encode, and re-decode.
    for (u32 i = 4096u; i < 6144u; i++)
    {
        slot1Raw[i] = anchorRaw[i];
    }
    dr = encodeWordDeltaAgainstRleBounded(slot1Raw, anchorRle, ar.outWords, kEncWordRle, kWords, deltaRle, kWords + 16u);
    CHECK(dr.complete);
    memcpy(decoded, slot1Raw, sizeof(decoded));
    ts.totalTiles = ts.dirtyTiles = ts.cleanTiles = 0;
    ts.totalWords = 0u;
    CHECK(decodeWordDeltaRleTiled(deltaRle, dr.outWords, anchorRle, ar.outWords, kEncWordRle,
                                  decoded, kWords, 2048u, recordTile, &ts));
    CHECK_EQ(4, ts.totalTiles);
    CHECK_EQ(0, ts.dirtyTiles);
    CHECK_EQ(4, ts.cleanTiles);

    // 5. Raw-encoded anchor mode (kEncRaw) works identically.
    memset(decoded, 0, sizeof(decoded));
    RleEncodeResult drRaw = encodeWordDeltaAgainstRleBounded(
        slot1Raw, anchorRaw, kWords, kEncRaw, kWords, deltaRle, kWords + 16u);
    CHECK(drRaw.complete);
    CHECK(decodeWordDeltaRleTiled(deltaRle, drRaw.outWords, anchorRaw, kWords, kEncRaw, decoded, kWords, 1024u));
    CHECK(memcmp(slot1Raw, decoded, sizeof(decoded)) == 0);

    // 6. Hostile / truncated delta and anchor streams fail closed without writing past dst.
    static u32 smallOut[64 + 8];
    const u32 kCanary = 0xFEEDFACEu;
    for (int t = 0; t < 200; t++)
    {
        u32 junkDelta[16];
        u32 junkAnchor[16];
        u32 dLen = 1u + (rng.next() % 16u);
        u32 aLen = 1u + (rng.next() % 16u);
        for (u32 j = 0; j < dLen; j++) junkDelta[j] = rng.next();
        for (u32 j = 0; j < aLen; j++) junkAnchor[j] = rng.next();
        for (u32 j = 0; j < 8u; j++) smallOut[64u + j] = kCanary;
        (void)decodeWordDeltaRleTiled(junkDelta, dLen, junkAnchor, aLen,
                                      static_cast<u8>(rng.next() & 3u), smallOut, 64u, 16u);
        for (u32 j = 0; j < 8u; j++)
        {
            CHECK_EQ(kCanary, smallOut[64u + j]);
        }
    }
}

TEST(savestate_rle, store_cache_range_uses_os_dcstorerange_and_splits_screen_picture_size)
{
    static u8 buf[64];
    host::fakes::clearCacheOps();

    // Zero length and NULL pointer are clean no-ops.
    storeCacheRange(NULL, 64u);
    storeCacheRange(buf, 0u);
    CHECK_EQ(0, host::fakes::cacheOpCount());

    // Normal tile issues one DCStoreRange call with exact length.
    storeCacheRange(buf, 16384u);
    REQUIRE(host::fakes::cacheOpCount() == 1);
    CHECK(!host::fakes::cacheOps()[0].icache);
    CHECK_EQ(16384u, host::fakes::cacheOps()[0].bytes);

    // Exact 640x480 RGBA8 span splits into two halves so a restored tile never
    // collides with Brawl's screen-picture readback size check.
    host::fakes::clearCacheOps();
    storeCacheRange(buf, kScreenPictureBytes);
    REQUIRE(host::fakes::cacheOpCount() == 2);
    CHECK(!host::fakes::cacheOps()[0].icache);
    CHECK(!host::fakes::cacheOps()[1].icache);
    CHECK_EQ(kScreenPictureBytes / 2u, host::fakes::cacheOps()[0].bytes);
    CHECK_EQ(kScreenPictureBytes / 2u, host::fakes::cacheOps()[1].bytes);
    CHECK_EQ(host::fakes::cacheOps()[0].addr + (kScreenPictureBytes / 2u), host::fakes::cacheOps()[1].addr);
}
