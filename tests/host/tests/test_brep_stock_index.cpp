#include <string.h>

#include "host/test.h"
#include "main/game/replay_takeover_core.h"
#include "shared/brep_stock_index.h"

using namespace tm;

namespace {
    static void putLe32(u8* p, u32 n)
    {
        for (int i = 0; i < 4; ++i)
        {
            p[i] = static_cast<u8>(n >> (8 * i));
        }
    }

    // Two active ports, P1 and P3. Other module fields are irrelevant.
    static u32 makeChunk(u8* raw, u32 first, u32 stride, u8 p1Start, u8 p1End, u8 p3Start, u8 p3End)
    {
        u32 len = 16 + 4 * stride;
        memset(raw, 0, len);
        putLe32(raw, first);
        putLe32(raw + 4, 2);
        putLe32(raw + 8, 5);
        putLe32(raw + 12, stride);
        u8* low = raw + 16 + 180 + 3; // low byte of the big-endian counter
        low[0] = p1Start;
        low[stride] = static_cast<u8>(p1Start ^ p1End);
        low[stride * 2] = p3Start;
        low[stride * 3] = static_cast<u8>(p3Start ^ p3End);
        return len;
    }

    enum { kSize = 16 + 4 * 2256 };
}

TEST(brep_stock_index, sparse_ports_reset_deltas_and_keep_previous_across_chunks)
{
    CHECK_EQ(0u, brep::stockBufferSize(0));
    CHECK_EQ(0u, brep::stockBufferSize(16));
    CHECK_EQ(270736u, brep::stockBufferSize(5));
    CHECK_EQ(541456u, brep::stockBufferSize(15));
    u8 raw[kSize];
    for (u32 stride = 2248; stride <= 2256; stride += 8)
    {
        brep::StockScan scan = {};
        replay::StockIndex index = {};
        u32 len = makeChunk(raw, 0, stride, 4, 4, 4, 3);
        CHECK(brep::appendStockChunk(scan, index, 5, 3, raw, len));
        CHECK_EQ(2u, scan.nextFrame);
        CHECK_EQ(1u, index.count);
        CHECK_EQ((1u << 2) | 2u, index.losses[0]);

        // The first absolute value on P1 has dropped from the previous chunk.
        len = makeChunk(raw, 2, stride, 3, 3, 3, 2);
        CHECK(brep::appendStockChunk(scan, index, 5, 3, raw, len));
        CHECK_EQ(4u, scan.nextFrame);
        CHECK_EQ(3u, index.count);
        CHECK_EQ(2u << 2, index.losses[1]);
        CHECK_EQ((3u << 2) | 2u, index.losses[2]);
    }
}

TEST(brep_stock_index, malformed_or_over_capacity_data_cannot_complete)
{
    u8 raw[kSize];
    brep::StockScan scan = {};
    replay::StockIndex index = {};
    u32 len = makeChunk(raw, 0, 2256, 4, 4, 4, 3);
    CHECK(!brep::appendStockChunk(scan, index, 5, 3, NULL, len));
    CHECK(!brep::appendStockChunk(scan, index, 5, 3, raw, 8));
    CHECK(!brep::appendStockChunk(scan, index, 5, 3, raw, len - 1));
    CHECK(!brep::appendStockChunk(scan, index, 3, 3, raw, len));
    CHECK(!brep::appendStockChunk(scan, index, 5, 0, raw, len));
    CHECK(!brep::appendStockChunk(scan, index, 5, 0xFFFFFFFFu, raw, len));
    putLe32(raw, 1);
    CHECK(!brep::appendStockChunk(scan, index, 5, 3, raw, len));
    putLe32(raw, 0);
    putLe32(raw + 4, 0xFFFFFFFFu);
    CHECK(!brep::appendStockChunk(scan, index, 5, 3, raw, len));
    putLe32(raw + 4, 2);
    putLe32(raw + 12, 2048);
    CHECK(!brep::appendStockChunk(scan, index, 5, 3, raw, len));
    len = makeChunk(raw, 0, 2256, 255, 4, 4, 3);
    CHECK(!brep::appendStockChunk(scan, index, 5, 3, raw, len));
    len = makeChunk(raw, 0, 2256, 4, 4, 4, 3);
    index.count = replay::kMaxStockLosses;
    CHECK(!brep::appendStockChunk(scan, index, 5, 3, raw, len));
    CHECK_EQ(0u, scan.nextFrame);
}

TEST(brep_stock_index, gaps_and_stride_changes_discard_partial_index)
{
    u8 raw[kSize];
    brep::StockScan scan = {};
    replay::StockIndex index = {};
    u32 len = makeChunk(raw, 0, 2256, 4, 3, 4, 4);
    CHECK(brep::appendStockChunk(scan, index, 5, 5, raw, len));
    len = makeChunk(raw, 3, 2256, 3, 3, 3, 3);
    CHECK(!brep::appendStockChunk(scan, index, 5, 5, raw, len));
    len = makeChunk(raw, 2, 2248, 3, 3, 3, 3);
    CHECK(!brep::appendStockChunk(scan, index, 5, 5, raw, len));
    CHECK_EQ(2u, scan.nextFrame);
}

TEST(brep_stock_index, rewatches_and_bookmarks_preserve_indexed_slots)
{
    game::ReplayMarkerRing ring = {};
    for (u32 i = 0; i < replay::kMaxStockLosses; ++i)
    {
        CHECK(game::replayRecordMarker(ring, (i + 1) * 300, game::kReplayMarkStock, 0));
    }
    ring.indexedStocks = ring.count;
    CHECK(!game::replayRecordMarker(ring, 300, game::kReplayMarkStock, 0));
    u32 target = 0;
    CHECK(game::replayPlanMarkerJump(ring, 0, 1, target));
    CHECK_EQ(240u, target);
    for (u32 j = 0; j < 3 * game::kReplayMaxMarkers; ++j)
    {
        CHECK(game::replayRecordMarker(ring, 9000 + j, game::kReplayMarkBookmark, 2));
    }
    CHECK_EQ(static_cast<u32>(game::kReplayMaxMarkers - replay::kMaxStockLosses),
             static_cast<u32>(ring.bookmarkCount));
    for (u32 i = 0; i < replay::kMaxStockLosses; ++i)
    {
        CHECK_EQ(static_cast<u8>(game::kReplayMarkStock), ring.items[i].kind);
        CHECK_EQ((i + 1) * 300, ring.items[i].frame);
    }
}
