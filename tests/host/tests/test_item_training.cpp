// Comprehensive host unit tests for Item Training & Universal Lab Items pure cores
// (src/extra/item_training_core.h + src/extra/item_spawn_core.h): canonical item
// choices & Auto fighter mapping, ItemEx 0x4B / Double Cherry safety, LA-Basic[11]
// infinite fuse clamping, 4-item FIFO ring, stage-safe ground spawn pos,
// 1-active-item cap, 20f Auto-Refill non-interruption, D-Pad Right forced
// refill, AGT (f1/f2/f3/miss/chain), Grounded Glide Toss (f1/f2/f3/miss/streak),
// Plat Z-Drop & Recatch (<=45f pass vs >45f miss), Z-Juggling hit/recatch
// chains & drop resets, and Free Item Lab passive aggregation.
#include <string.h>

#include "extra/item_training_core.h"
#include "host/test.h"

using namespace tm;
using namespace tm::extra;

namespace {
    ItemTrainingFrameInput mkIn(s32 frame, u8 focus = kItemFocusFreeLab, u8 choice = kItemAuto,
                                u8 refill = kRefillOnEmpty, s16 p1Ft = 0x07 /* Fox */)
    {
        ItemTrainingFrameInput in;
        memset(&in, 0, sizeof(in));
        in.frame = frame;
        in.active = 1;
        in.focus = focus;
        in.itemChoice = choice;
        in.refillMode = refill;
        in.p1Slot = 0;
        in.p1FtKind = p1Ft;
        in.p1Status = game::kStatusWait;
        in.p1HeldKind = kItemKindNone;
        in.itemStatus = -1;
        return in;
    }

    void addEv(ItemTrainingFrameInput& in, s16 prev, s16 next)
    {
        if (in.p1EventCount < kFaMaxEvents)
        {
            in.p1Events[in.p1EventCount].prev = prev;
            in.p1Events[in.p1EventCount].status = next;
            in.p1Events[in.p1EventCount].flags = 0u;
            in.p1EventCount++;
        }
        in.p1Status = next;
    }

    void addOpp(ItemTrainingFrameInput& in, s8 slot, s16 status, s16 hitstun, u8 air, u8 act,
                u8 hitRecv = 0, u8 shieldRecv = 0, u8 hitByItem = 0, u8 oop = 0)
    {
        if (in.opponentCount < kItemMaxOpponents)
        {
            ItemOpponentInput& o = in.opponents[in.opponentCount++];
            o.slot = slot;
            o.status = status;
            o.hitstun = hitstun;
            o.airborne = air;
            o.actionable = act;
            o.outOfPlay = oop;
            o.hitReceived = hitRecv;
            o.shieldReceived = shieldRecv;
            o.hitByItem = hitByItem;
        }
    }
} // namespace

TEST(item_training, roster_and_auto_fighter_mapping)
{
    // Native item fighters under Auto resolve directly to their signature item
    // and spawn immediately (nativeArticle = 0 so Auto never no-ops).
    const int nativeFts[6] = {
        kItemFtPeach, kItemFtDiddy, kItemFtLink, kItemFtToonLink, kItemFtRob, kItemFtSnake
    };
    const s16 expectedNativeKinds[6] = {
        kItemKindPeachTurnip, kItemKindBananaPeel, kItemKindLinkBomb,
        kItemKindToonLinkBomb, kItemKindRobGyro, kItemKindSnakeGrenade
    };
    for (int i = 0; i < 6; i++)
    {
        CHECK(isNativeItemFighter(nativeFts[i]));
        for (u8 f = 0; f < kItemFocusCount; f++)
        {
            ResolvedItem r = resolveItemKind(kItemAuto, nativeFts[i], f);
            CHECK_EQ(0, r.nativeArticle);
            CHECK_EQ(expectedNativeKinds[i], r.itKind);
            CHECK_EQ(static_cast<u8>(kItemAuto), r.choice);
        }
    }

    // Non-item fighters under Auto: Home-Run Bat in Z-Juggling, Banana Peel elsewhere.
    const int nonItemFts[3] = { 0x00 /* Mario */, 0x07 /* Fox */, 0x15 /* Falco */ };
    for (int i = 0; i < 3; i++)
    {
        CHECK(!isNativeItemFighter(nonItemFts[i]));
        for (u8 f = 0; f < kItemFocusCount; f++)
        {
            ResolvedItem r = resolveItemKind(kItemAuto, nonItemFts[i], f);
            CHECK_EQ(0, r.nativeArticle);
            s16 want = (f == kItemFocusZJuggle) ? kItemKindHomeRunBat : kItemKindBananaPeel;
            CHECK_EQ(want, r.itKind);
        }
    }

    // Canonical choice enum indices match shared General Lab + Item Training order.
    CHECK_EQ(0, static_cast<int>(kItemAuto));
    CHECK_EQ(1, static_cast<int>(kItemBanana));
    CHECK_EQ(2, static_cast<int>(kItemPeachTurnip));
    CHECK_EQ(3, static_cast<int>(kItemLinkBomb));
    CHECK_EQ(4, static_cast<int>(kItemSnakeGrenade));
    CHECK_EQ(5, static_cast<int>(kItemBobOmb));
    CHECK_EQ(6, static_cast<int>(kItemMrSaturn));
    CHECK_EQ(7, static_cast<int>(kItemCapsule));
    CHECK_EQ(8, static_cast<int>(kItemBat));

    // Explicit choices override Auto even for native item fighters.
    const u8 choices[8] = {
        kItemBanana, kItemPeachTurnip, kItemLinkBomb, kItemSnakeGrenade,
        kItemBobOmb, kItemMrSaturn, kItemCapsule, kItemBat
    };
    const s16 wantKinds[8] = {
        kItemKindBananaPeel, kItemKindPeachTurnip, kItemKindLinkBomb, kItemKindSnakeGrenade,
        kItemKindBobOmb, kItemKindMrSaturn, kItemKindCapsule, kItemKindHomeRunBat
    };
    for (int i = 0; i < 8; i++)
    {
        ResolvedItem rFox = resolveItemKind(choices[i], 0x07, kItemFocusAgt);
        ResolvedItem rPeach = resolveItemKind(choices[i], kItemFtPeach, kItemFocusZJuggle);
        CHECK_EQ(0, rFox.nativeArticle);
        CHECK_EQ(wantKinds[i], rFox.itKind);
        CHECK_EQ(0, rPeach.nativeArticle);
        CHECK_EQ(wantKinds[i], rPeach.itKind);
    }

    // Out-of-range choice clamps cleanly to Auto.
    ResolvedItem bad = resolveItemKind(99, 0x07, kItemFocusZJuggle);
    CHECK_EQ(static_cast<u8>(kItemAuto), bad.choice);
    CHECK_EQ(kItemKindHomeRunBat, bad.itKind);
}

TEST(item_training, one_item_cap_auto_refill_delay_and_manual_dpad_right)
{
    ItemTrainingCoreState st;
    itemTrainingCoreReset(st);
    ItemSpawnAction act;

    // Frame 1: Initial entry in On Empty requests Banana immediately for Fox.
    ItemTrainingFrameInput in = mkIn(1, kItemFocusAgt, kItemAuto, kRefillOnEmpty, 0x07);
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(0, act.removeTrackedItem);
    CHECK_EQ(1, act.requestSpawn);
    CHECK_EQ(kItemKindBananaPeel, act.spawnKind);
    itemTrainingCoreNotifySpawned(st, 101, kItemKindBananaPeel);

    // Frames 2..60: Item thrown in air / resting on platform (not held, still alive).
    // Strict 1-active-item cap: NEVER interrupts while alive!
    for (s32 f = 2; f <= 60; f++)
    {
        in = mkIn(f, kItemFocusAgt, kItemAuto, kRefillOnEmpty, 0x07);
        in.p1HoldingItem = 0;
        in.trackedItemAlive = 1;
        in.itemStatus = kBaseItemStatusFall;
        itemTrainingCoreStep(st, in, act);
        CHECK_EQ(0, act.requestSpawn);
        CHECK_EQ(0, act.removeTrackedItem);
        CHECK_EQ(0, st.emptyFrames);
        CHECK_EQ(1, st.hud.itemAlive);
    }

    // Frame 61: Tracked item despawns past blastzone -> 20f On-Empty countdown begins.
    for (s32 k = 1; k < kItemAutoRefillDelayFrames; k++)
    {
        in = mkIn(60 + k, kItemFocusAgt, kItemAuto, kRefillOnEmpty, 0x07);
        in.trackedItemAlive = 0;
        in.p1HoldingItem = 0;
        itemTrainingCoreStep(st, in, act);
        CHECK_EQ(0, act.requestSpawn);
        CHECK_EQ(1, st.hud.refillPending);
        CHECK_EQ(static_cast<u8>(kItemAutoRefillDelayFrames - k), st.hud.refillCountdown);
    }

    // Exact 20th empty frame triggers fresh hand refill.
    in = mkIn(60 + kItemAutoRefillDelayFrames, kItemFocusAgt, kItemAuto, kRefillOnEmpty, 0x07);
    in.trackedItemAlive = 0;
    in.p1HoldingItem = 0;
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(1, act.requestSpawn);
    CHECK_EQ(kItemKindBananaPeel, act.spawnKind);
    itemTrainingCoreNotifySpawned(st, 102, kItemKindBananaPeel);

    // D-Pad Right while item 102 is alive removes stale 102 and queues immediate refill.
    in = mkIn(90, kItemFocusAgt, kItemAuto, kRefillOnEmpty, 0x07);
    in.trackedItemAlive = 1;
    in.manualRefillRequested = 1;
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(1, act.removeTrackedItem);
    CHECK_EQ(102, act.removeInstanceId);
    CHECK_EQ(1, act.requestSpawn);
    CHECK_EQ(kItemKindBananaPeel, act.spawnKind);
    itemTrainingCoreNotifySpawned(st, 103, kItemKindBananaPeel);

    // Switching ItemChoice (Auto -> Bat) removes 103 and spawns Bat.
    in = mkIn(95, kItemFocusAgt, kItemBat, kRefillOnEmpty, 0x07);
    in.trackedItemAlive = 1;
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(1, act.removeTrackedItem);
    CHECK_EQ(103, act.removeInstanceId);
    CHECK_EQ(1, act.requestSpawn);
    CHECK_EQ(kItemKindHomeRunBat, act.spawnKind);
    itemTrainingCoreNotifySpawned(st, 104, kItemKindHomeRunBat);

    // Manual refill mode: does not auto-refill after despawn, only on D-Pad Right.
    for (s32 f = 100; f < 140; f++)
    {
        in = mkIn(f, kItemFocusAgt, kItemBat, kRefillManual, 0x07);
        in.trackedItemAlive = 0;
        in.p1HoldingItem = 0;
        itemTrainingCoreStep(st, in, act);
        CHECK_EQ(0, act.requestSpawn);
    }
    in = mkIn(140, kItemFocusAgt, kItemBat, kRefillManual, 0x07);
    in.trackedItemAlive = 0;
    in.manualRefillRequested = 1;
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(1, act.requestSpawn);
    CHECK_EQ(kItemKindHomeRunBat, act.spawnKind);
    itemTrainingCoreNotifySpawned(st, 105, kItemKindHomeRunBat);

    // Switching to Peach + Auto removes managed 105 and spawns Peach Turnip immediately.
    in = mkIn(145, kItemFocusAgt, kItemAuto, kRefillOnEmpty, kItemFtPeach);
    in.trackedItemAlive = 1;
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(1, act.removeTrackedItem);
    CHECK_EQ(105, act.removeInstanceId);
    CHECK_EQ(1, act.requestSpawn);
    CHECK_EQ(kItemKindPeachTurnip, act.spawnKind);
    CHECK_EQ(0, st.hud.nativeArticle);
}

TEST(item_training, item_spawn_core_fuse_timers_and_double_cherry_safety)
{
    // Raw 0x55 var 0 is Double Cherry in P+ 3.2.1b; Link/Toon Link Bombs use ItemEx 0x4B.
    CHECK(itemKindUsesItemEx4B(kItemKindLinkBomb));
    CHECK(itemKindUsesItemEx4B(kItemKindToonLinkBomb));
    CHECK(!itemKindUsesItemEx4B(kItemKindSnakeGrenade));
    CHECK(!itemKindUsesItemEx4B(kItemKindBobOmb));
    CHECK(!itemKindUsesItemEx4B(kItemKindBananaPeel));

    CHECK_EQ(kItemFtLink, itemKindRequiredResidentFighter(kItemKindLinkBomb));
    CHECK_EQ(kItemFtToonLink, itemKindRequiredResidentFighter(kItemKindToonLinkBomb));
    CHECK_EQ(kItemFtRob, itemKindRequiredResidentFighter(kItemKindRobGyro));
    CHECK_EQ(-1, itemKindRequiredResidentFighter(kItemKindSnakeGrenade));
    CHECK_EQ(-1, itemKindRequiredResidentFighter(kItemKindBananaPeel));
    CHECK_EQ(-1, itemKindRequiredResidentFighter(kItemKindPeachTurnip));

    // ItemEx archive matching rejects raw 0x55 var 0 and matches high-word fighter archives.
    CHECK(!itemArchiveMatchesItemEx(kItemKindLinkBomb, 0u, kItemKindLinkBomb));
    CHECK(!itemArchiveMatchesItemEx(kItemKindItemEx, 0x0055u, kItemKindLinkBomb));
    CHECK(itemArchiveMatchesItemEx(kItemKindItemEx, 0x00010055u, kItemKindLinkBomb));
    CHECK(itemArchiveMatchesItemEx(kItemKindItemEx, 0x0011005Bu, kItemKindToonLinkBomb));
    CHECK(!itemArchiveMatchesItemEx(kItemKindItemEx, 0x0011005Bu, kItemKindLinkBomb));

    // Verified P+ 3.2.1b LA-Basic[11] fuse floors (never matching Double Cherry 0x55 var 0).
    CHECK_EQ(90, itemFuseMinFrames(kItemKindSnakeGrenade, 0u, false));
    CHECK_EQ(300, itemFuseMinFrames(kItemKindItemEx, 0x00010055u, false));
    CHECK_EQ(300, itemFuseMinFrames(kItemKindItemEx, 0x0011005Bu, false));
    CHECK_EQ(300, itemFuseMinFrames(kItemKindLinkBomb, 0x00010055u, false));
    CHECK_EQ(0, itemFuseMinFrames(kItemKindLinkBomb, 0u, false));
    CHECK_EQ(0, itemFuseMinFrames(kItemKindToonLinkBomb, 0u, false));
    CHECK_EQ(480, itemFuseMinFrames(kItemKindBobOmb, 0u, false));
    CHECK_EQ(240, itemFuseMinFrames(kItemKindBobOmb, 0u, true));
    CHECK_EQ(0, itemFuseMinFrames(kItemKindBananaPeel, 0u, false));
    CHECK_EQ(0, itemFuseMinFrames(kItemKindPeachTurnip, 0u, false));
    CHECK_EQ(0, itemFuseMinFrames(kItemKindHomeRunBat, 0u, false));

    // Clamp only live positive counters below floor, skipping statuses 0 (spawn), 6 (detonate), 7 (lost).
    CHECK(itemFuseShouldClamp(89, 1, 90));
    CHECK(itemFuseShouldClamp(1, 3, 90));
    CHECK(!itemFuseShouldClamp(90, 1, 90));
    CHECK(!itemFuseShouldClamp(0, 1, 90));
    CHECK(!itemFuseShouldClamp(-5, 1, 90));
    CHECK(!itemFuseShouldClamp(50, 0, 90));
    CHECK(!itemFuseShouldClamp(50, 6, 90));
    CHECK(!itemFuseShouldClamp(50, 7, 90));
    CHECK(!itemFuseShouldClamp(50, 1, 0));
}

TEST(item_training, item_spawn_core_four_item_fifo_ring_and_ground_pos)
{
    ItemFifoRing ring;
    itemFifoReset(ring);
    CHECK_EQ(0u, ring.count);

    s32 evict = 0;
    itemFifoPush(ring, 10, evict);
    CHECK_EQ(kItemNoInstanceId, evict);
    itemFifoPush(ring, 20, evict);
    CHECK_EQ(kItemNoInstanceId, evict);
    itemFifoPush(ring, 30, evict);
    CHECK_EQ(kItemNoInstanceId, evict);
    itemFifoPush(ring, 40, evict);
    CHECK_EQ(kItemNoInstanceId, evict);
    CHECK_EQ(4u, ring.count);

    // 5th item evicts strictly the oldest (10), leaving [20, 30, 40, 50].
    itemFifoPush(ring, 50, evict);
    CHECK_EQ(10, evict);
    CHECK_EQ(4u, ring.count);
    CHECK_EQ(20, ring.ids[0]);
    CHECK_EQ(30, ring.ids[1]);
    CHECK_EQ(40, ring.ids[2]);
    CHECK_EQ(50, ring.ids[3]);

    // Compact dead items (only indices 1 & 3 alive -> [30, 50]).
    itemFifoCompactAlive(ring, 0x0Au);
    CHECK_EQ(2u, ring.count);
    CHECK_EQ(30, ring.ids[0]);
    CHECK_EQ(50, ring.ids[1]);

    // Re-pushing existing ID moves it to newest without duplicating.
    itemFifoPush(ring, 30, evict);
    CHECK_EQ(kItemNoInstanceId, evict);
    CHECK_EQ(2u, ring.count);
    CHECK_EQ(50, ring.ids[0]);
    CHECK_EQ(30, ring.ids[1]);

    // Stage-safe ground spawn in front of P1.
    float gx = 0.0f, gy = 0.0f;
    computeLabItemGroundPos(10.0f, 5.0f, 1.0f, true, -60.0f, 60.0f, gx, gy);
    CHECK(gx > 19.9f && gx < 20.1f);
    CHECK(gy > 6.9f && gy < 7.1f);

    computeLabItemGroundPos(58.0f, 0.0f, 1.0f, true, -60.0f, 60.0f, gx, gy);
    CHECK(gx > 55.9f && gx < 56.1f); // clamped inside stageRightX - 4

    computeLabItemGroundPos(-59.0f, 0.0f, -1.0f, true, -60.0f, 60.0f, gx, gy);
    CHECK(gx > -56.1f && gx < -55.9f); // clamped inside stageLeftX + 4
}

TEST(item_training, agt_f1_f2_f3_chain_and_miss_on_uncanceled_airdodge)
{
    ItemTrainingCoreState st;
    itemTrainingCoreReset(st);
    ItemSpawnAction act;

    // f1 AGT (same frame Escape_Air -> Item_Throw, LA-Basic[81]=1): Emerald.
    ItemTrainingFrameInput in = mkIn(10, kItemFocusAgt, kItemBanana, kRefillManual, 0x07);
    in.p1Airborne = 1;
    in.p1HoldingItem = 1;
    in.p1LaBasic81 = 1;
    addEv(in, game::kStatusJump, game::kStatusEscapeAir);
    addEv(in, game::kStatusEscapeAir, game::kStatusItemThrow);
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(static_cast<u8>(kItemGradeEmerald), st.hud.stats.lastGrade);
    CHECK_EQ(1, st.hud.stats.lastTiming);
    CHECK_EQ(1, st.hud.stats.streak);
    CHECK_EQ(1, st.hud.stats.chain);
    CHECK_EQ(1, st.hud.stats.bestChain);

    // f2 AGT (Escape_Air on f20, Item_Throw on f21, LA-Basic[81]=2): Gold.
    in = mkIn(20, kItemFocusAgt, kItemBanana, kRefillManual, 0x07);
    in.p1Airborne = 1;
    in.p1HoldingItem = 1;
    in.p1LaBasic81 = 1;
    addEv(in, game::kStatusFall, game::kStatusEscapeAir);
    itemTrainingCoreStep(st, in, act);

    in = mkIn(21, kItemFocusAgt, kItemBanana, kRefillManual, 0x07);
    in.p1Airborne = 1;
    in.p1HoldingItem = 0;
    in.p1LaBasic81 = 2;
    addEv(in, game::kStatusEscapeAir, game::kStatusItemThrow);
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(static_cast<u8>(kItemGradeGold), st.hud.stats.lastGrade);
    CHECK_EQ(2, st.hud.stats.lastTiming);
    CHECK_EQ(2, st.hud.stats.streak);
    CHECK_EQ(2, st.hud.stats.chain);

    // f3 AGT (Escape_Air on f30, Item_Throw on f32, LA-Basic[81]=3): Amber.
    in = mkIn(30, kItemFocusAgt, kItemBanana, kRefillManual, 0x07);
    in.p1Airborne = 1;
    in.p1HoldingItem = 1;
    in.p1LaBasic81 = 2;
    addEv(in, game::kStatusFall, game::kStatusEscapeAir);
    itemTrainingCoreStep(st, in, act);

    in = mkIn(32, kItemFocusAgt, kItemBanana, kRefillManual, 0x07);
    in.p1Airborne = 1;
    in.p1HoldingItem = 0;
    in.p1LaBasic81 = 3;
    addEv(in, game::kStatusEscapeAir, game::kStatusItemThrow);
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(static_cast<u8>(kItemGradeAmber), st.hud.stats.lastGrade);
    CHECK_EQ(3, st.hud.stats.lastTiming);
    CHECK_EQ(3, st.hud.stats.streak);
    CHECK_EQ(3, st.hud.stats.bestStreak);
    CHECK_EQ(3, st.hud.stats.bestChain);

    // Landing resets LA-Basic[81] -> 0 while keeping bestChain.
    in = mkIn(40, kItemFocusAgt, kItemBanana, kRefillManual, 0x07);
    in.p1Airborne = 0;
    in.p1LaBasic81 = 0;
    addEv(in, game::kStatusFall, game::kStatusLanding);
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(1, st.agtChainResetCount);
    CHECK_EQ(0, st.hud.stats.chain);
    CHECK_EQ(3, st.hud.stats.bestChain);

    // Un-canceled airdodge while holding item -> Miss + streak reset.
    in = mkIn(50, kItemFocusAgt, kItemBanana, kRefillManual, 0x07);
    in.p1Airborne = 1;
    in.p1HoldingItem = 1;
    addEv(in, game::kStatusJump, game::kStatusEscapeAir);
    itemTrainingCoreStep(st, in, act);
    for (s32 f = 51; f <= 56; f++)
    {
        in = mkIn(f, kItemFocusAgt, kItemBanana, kRefillManual, 0x07);
        in.p1Airborne = 1;
        in.p1HoldingItem = 1;
        in.p1Status = game::kStatusEscapeAir;
        itemTrainingCoreStep(st, in, act);
    }
    CHECK_EQ(static_cast<u8>(kItemGradeMiss), st.hud.stats.lastGrade);
    CHECK_EQ(1, st.hud.stats.misses);
    CHECK_EQ(0, st.hud.stats.streak);
    CHECK_EQ(3, st.hud.stats.bestStreak);

    // Empty-handed airdodge does NOT add another AGT miss.
    in = mkIn(70, kItemFocusAgt, kItemBanana, kRefillManual, 0x07);
    in.p1Airborne = 1;
    in.p1HoldingItem = 0;
    itemTrainingCoreStep(st, in, act); // clear prevHoldingItem
    in = mkIn(71, kItemFocusAgt, kItemBanana, kRefillManual, 0x07);
    in.p1Airborne = 1;
    in.p1HoldingItem = 0;
    addEv(in, game::kStatusJump, game::kStatusEscapeAir);
    itemTrainingCoreStep(st, in, act);
    in = mkIn(76, kItemFocusAgt, kItemBanana, kRefillManual, 0x07);
    in.p1Airborne = 1;
    in.p1HoldingItem = 0;
    addEv(in, game::kStatusEscapeAir, game::kStatusFallSpecial);
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(1, st.hud.stats.misses);
}

TEST(item_training, grounded_glide_toss_f1_f2_f3_miss_and_streak)
{
    ItemTrainingCoreState st;
    itemTrainingCoreReset(st);
    ItemSpawnAction act;

    // f1 forward glide toss (Escape_F -> Item_Throw same frame): Emerald.
    ItemTrainingFrameInput in = mkIn(10, kItemFocusGlideToss, kItemBanana, kRefillManual, 0x07);
    in.p1HoldingItem = 1;
    addEv(in, game::kStatusGuard, game::kStatusEscapeF);
    addEv(in, game::kStatusEscapeF, game::kStatusItemThrow);
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(static_cast<u8>(kItemGradeEmerald), st.hud.stats.lastGrade);
    CHECK_EQ(1, st.hud.stats.lastTiming);
    CHECK_EQ(1, st.hud.stats.streak);

    // f2 back glide toss (Escape_B -> Item_Throw): Gold.
    in = mkIn(20, kItemFocusGlideToss, kItemBanana, kRefillManual, 0x07);
    in.p1HoldingItem = 1;
    addEv(in, game::kStatusGuard, game::kStatusEscapeB);
    itemTrainingCoreStep(st, in, act);
    in = mkIn(21, kItemFocusGlideToss, kItemBanana, kRefillManual, 0x07);
    in.p1HoldingItem = 0;
    addEv(in, game::kStatusEscapeB, game::kStatusItemThrow);
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(static_cast<u8>(kItemGradeGold), st.hud.stats.lastGrade);
    CHECK_EQ(2, st.hud.stats.lastTiming);
    CHECK_EQ(2, st.hud.stats.streak);

    // f3 forward glide toss: Amber.
    in = mkIn(30, kItemFocusGlideToss, kItemBanana, kRefillManual, 0x07);
    in.p1HoldingItem = 1;
    addEv(in, game::kStatusGuard, game::kStatusEscapeF);
    itemTrainingCoreStep(st, in, act);
    in = mkIn(32, kItemFocusGlideToss, kItemBanana, kRefillManual, 0x07);
    in.p1HoldingItem = 0;
    addEv(in, game::kStatusEscapeF, game::kStatusItemThrow);
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(static_cast<u8>(kItemGradeAmber), st.hud.stats.lastGrade);
    CHECK_EQ(3, st.hud.stats.lastTiming);
    CHECK_EQ(3, st.hud.stats.streak);
    CHECK_EQ(3, st.hud.stats.bestStreak);

    // Full roll while holding item (Escape_F -> Wait without Item_Throw): Miss + streak reset.
    in = mkIn(40, kItemFocusGlideToss, kItemBanana, kRefillManual, 0x07);
    in.p1HoldingItem = 1;
    addEv(in, game::kStatusGuard, game::kStatusEscapeF);
    itemTrainingCoreStep(st, in, act);
    in = mkIn(70, kItemFocusGlideToss, kItemBanana, kRefillManual, 0x07);
    in.p1HoldingItem = 1;
    addEv(in, game::kStatusEscapeF, game::kStatusWait);
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(static_cast<u8>(kItemGradeMiss), st.hud.stats.lastGrade);
    CHECK_EQ(1, st.hud.stats.misses);
    CHECK_EQ(0, st.hud.stats.streak);
    CHECK_EQ(3, st.hud.stats.bestStreak);
}

TEST(item_training, plat_zdrop_recatch_grades_boundary_and_timeout_miss)
{
    ItemTrainingCoreState st;
    itemTrainingCoreReset(st);
    itemTrainingCoreNotifySpawned(st, 200, kItemKindBananaPeel);
    ItemSpawnAction act;

    // Setup holding airborne.
    ItemTrainingFrameInput in = mkIn(10, kItemFocusPlatZDrop, kItemBanana, kRefillManual, 0x07);
    in.p1Airborne = 1;
    in.p1HoldingItem = 1;
    in.trackedItemAlive = 1;
    in.itemStatus = kBaseItemStatusHave;
    itemTrainingCoreStep(st, in, act);

    // Airborne Z-drop onto platform (no Item_Throw) -> recatch in 12f: Emerald.
    in = mkIn(11, kItemFocusPlatZDrop, kItemBanana, kRefillManual, 0x07);
    in.p1Airborne = 1;
    in.p1HoldingItem = 0;
    in.trackedItemAlive = 1;
    in.itemStatus = kBaseItemStatusFall;
    in.itemOnPlatform = 1;
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(1, st.zdropPending);

    in = mkIn(23, kItemFocusPlatZDrop, kItemBanana, kRefillManual, 0x07);
    in.p1Airborne = 1;
    in.p1HoldingItem = 1;
    in.trackedItemAlive = 1;
    in.itemStatus = kBaseItemStatusHave;
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(0, st.zdropPending);
    CHECK_EQ(static_cast<u8>(kItemGradeEmerald), st.hud.stats.lastGrade);
    CHECK_EQ(12, st.hud.stats.lastTiming);
    CHECK_EQ(1, st.hud.stats.lastOnPlat);
    CHECK_EQ(1, st.hud.stats.streak);
    CHECK_EQ(12, st.hud.stats.bestMetric);

    // Exact 45f boundary recatch -> Amber PASS.
    in = mkIn(30, kItemFocusPlatZDrop, kItemBanana, kRefillManual, 0x07);
    in.p1Airborne = 1;
    in.p1HoldingItem = 0;
    in.trackedItemAlive = 1;
    in.itemStatus = kBaseItemStatusLanding;
    in.itemOnPlatform = 1;
    itemTrainingCoreStep(st, in, act);

    in = mkIn(75, kItemFocusPlatZDrop, kItemBanana, kRefillManual, 0x07);
    in.p1Airborne = 1;
    in.p1HoldingItem = 1;
    in.trackedItemAlive = 1;
    in.itemStatus = kBaseItemStatusHave;
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(static_cast<u8>(kItemGradeAmber), st.hud.stats.lastGrade);
    CHECK_EQ(45, st.hud.stats.lastTiming);
    CHECK_EQ(2, st.hud.stats.streak);
    CHECK_EQ(12, st.hud.stats.bestMetric); // keeps fastest recatch

    // >45f without recatch -> Miss at frame 46, streak resets.
    in = mkIn(80, kItemFocusPlatZDrop, kItemBanana, kRefillManual, 0x07);
    in.p1Airborne = 1;
    in.p1HoldingItem = 0;
    in.trackedItemAlive = 1;
    in.itemStatus = kBaseItemStatusFall;
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(1, st.zdropPending);

    in = mkIn(126, kItemFocusPlatZDrop, kItemBanana, kRefillManual, 0x07);
    in.p1Airborne = 1;
    in.p1HoldingItem = 0;
    in.trackedItemAlive = 1;
    in.itemStatus = kBaseItemStatusLanding;
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(0, st.zdropPending);
    CHECK_EQ(static_cast<u8>(kItemGradeMiss), st.hud.stats.lastGrade);
    CHECK_EQ(1, st.hud.stats.misses);
    CHECK_EQ(0, st.hud.stats.streak);
    CHECK_EQ(2, st.hud.stats.bestStreak);

    // Item_Throw does NOT arm Z-drop.
    in = mkIn(130, kItemFocusPlatZDrop, kItemBanana, kRefillManual, 0x07);
    in.p1Airborne = 1;
    in.p1HoldingItem = 1;
    in.trackedItemAlive = 1;
    in.spawnedThisFrame = 1;
    itemTrainingCoreStep(st, in, act);

    in = mkIn(131, kItemFocusPlatZDrop, kItemBanana, kRefillManual, 0x07);
    in.p1Airborne = 1;
    in.p1HoldingItem = 0;
    in.trackedItemAlive = 1;
    in.itemStatus = kBaseItemStatusThrow;
    addEv(in, game::kStatusFall, game::kStatusItemThrow);
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(0, st.zdropPending);
}

TEST(item_training, z_juggling_item_assisted_chain_recatch_and_clean_drop_reset)
{
    ItemTrainingCoreState st;
    itemTrainingCoreReset(st);
    itemTrainingCoreNotifySpawned(st, 300, kItemKindHomeRunBat);
    ItemSpawnAction act;

    // Non-item-assisted hit while holding item with no prior drop must NOT start a Z-Juggle.
    ItemTrainingFrameInput in = mkIn(10, kItemFocusZJuggle, kItemBat, kRefillManual, 0x07);
    in.p1HoldingItem = 1;
    in.trackedItemAlive = 1;
    addOpp(in, 1, game::kStatusDamageAir, 20, 1, 0, 1 /* hitRecv */, 0, 0 /* hitByItem */);
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(0, st.juggleActive);
    CHECK_EQ(0, st.juggleHits);

    // Z-drop Bat -> Bat hits CPU slot 2 (multi-opponent match: slots 1 & 2) -> recatch -> follow-up hits.
    in = mkIn(20, kItemFocusZJuggle, kItemBat, kRefillManual, 0x07);
    in.p1Airborne = 1;
    in.p1HoldingItem = 0;
    in.trackedItemAlive = 1;
    in.itemStatus = kBaseItemStatusFall;
    addOpp(in, 1, game::kStatusWait, 0, 0, 1);
    addOpp(in, 2, game::kStatusFall, 0, 1, 1);
    itemTrainingCoreStep(st, in, act);

    // Hit #1: Bat connects with slot 2.
    in = mkIn(25, kItemFocusZJuggle, kItemBat, kRefillManual, 0x07);
    in.p1Airborne = 1;
    in.p1HoldingItem = 0;
    in.trackedItemAlive = 1;
    addOpp(in, 1, game::kStatusWait, 0, 0, 1);
    addOpp(in, 2, game::kStatusDamageFly, 28, 1, 0, 1, 0, 1 /* hitByItem */);
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(1, st.juggleActive);
    CHECK_EQ(2, st.juggleTargetSlot);
    CHECK_EQ(1, st.juggleHits);
    CHECK_EQ(static_cast<u8>(kItemGradeGold), st.hud.stats.lastGrade);

    // Mid-air recatch of Bat during juggle.
    in = mkIn(29, kItemFocusZJuggle, kItemBat, kRefillManual, 0x07);
    in.p1Airborne = 1;
    in.p1HoldingItem = 1;
    in.trackedItemAlive = 1;
    addOpp(in, 1, game::kStatusWait, 0, 0, 1);
    addOpp(in, 2, game::kStatusDamageFly, 24, 1, 0);
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(1, st.juggleRecatches);

    // Hit #2 & Hit #3 on slot 2 -> Emerald & bestCount == 3.
    in = mkIn(36, kItemFocusZJuggle, kItemBat, kRefillManual, 0x07);
    in.p1Airborne = 1;
    in.p1HoldingItem = 0;
    in.trackedItemAlive = 1;
    addOpp(in, 2, game::kStatusDamageFly, 30, 1, 0, 1, 0, 1);
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(2, st.juggleHits);
    CHECK_EQ(static_cast<u8>(kItemGradeEmerald), st.hud.stats.lastGrade);

    in = mkIn(42, kItemFocusZJuggle, kItemBat, kRefillManual, 0x07);
    in.p1Airborne = 1;
    in.p1HoldingItem = 1;
    in.trackedItemAlive = 1;
    addOpp(in, 2, game::kStatusDamageFly, 26, 1, 0, 1, 0, 0);
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(3, st.juggleHits);
    CHECK_EQ(2, st.juggleRecatches);
    CHECK_EQ(3, st.hud.stats.bestChain);
    CHECK_EQ(3, st.hud.stats.bestMetric);

    // Slot 2 lands grounded & actionable -> combo drops cleanly, preserving best count.
    in = mkIn(65, kItemFocusZJuggle, kItemBat, kRefillManual, 0x07);
    in.p1HoldingItem = 1;
    in.trackedItemAlive = 1;
    addOpp(in, 2, game::kStatusWait, 0, 0, 1);
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(0, st.juggleActive);
    CHECK_EQ(0, st.juggleHits);
    CHECK_EQ(1, st.juggleChainsCompleted);
    CHECK_EQ(3, st.juggleLastCount);
    CHECK_EQ(2, st.juggleLastRecatches);
    CHECK_EQ(3, st.hud.stats.bestChain);
    CHECK_EQ(3, st.hud.stats.hits); // displays last finished count cleanly
}

TEST(item_training, free_item_lab_tracks_all_detectors_passively)
{
    ItemTrainingCoreState st;
    itemTrainingCoreReset(st);
    itemTrainingCoreNotifySpawned(st, 400, kItemKindPeachTurnip);
    ItemSpawnAction act;

    // 1. Passive AGT in Free Item Lab.
    ItemTrainingFrameInput in = mkIn(10, kItemFocusFreeLab, kItemPeachTurnip, kRefillManual, 0x07);
    in.p1Airborne = 1;
    in.p1HoldingItem = 1;
    in.p1LaBasic81 = 1;
    in.trackedItemAlive = 1;
    addEv(in, game::kStatusJump, game::kStatusEscapeAir);
    addEv(in, game::kStatusEscapeAir, game::kStatusItemThrow);
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(static_cast<u8>(kItemTechAgt), st.hud.stats.lastTech);
    CHECK_EQ(static_cast<u8>(kItemGradeEmerald), st.hud.stats.lastGrade);
    CHECK_EQ(1, st.hud.stats.streak);
    CHECK_EQ(static_cast<u8>(kItemAgtWindowFrames), st.hud.timingTargetMax);

    // 2. Passive Grounded Glide Toss in Free Item Lab.
    in = mkIn(30, kItemFocusFreeLab, kItemPeachTurnip, kRefillManual, 0x07);
    in.p1HoldingItem = 1;
    in.trackedItemAlive = 1;
    addEv(in, game::kStatusGuard, game::kStatusEscapeF);
    addEv(in, game::kStatusEscapeF, game::kStatusItemThrow);
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(static_cast<u8>(kItemTechGlideToss), st.hud.stats.lastTech);
    CHECK_EQ(2, st.hud.stats.streak);

    // 3. Passive Plat Z-Drop & Recatch in Free Item Lab.
    in = mkIn(40, kItemFocusFreeLab, kItemPeachTurnip, kRefillManual, 0x07);
    in.p1Airborne = 1;
    in.p1HoldingItem = 1;
    in.trackedItemAlive = 1;
    in.spawnedThisFrame = 1;
    itemTrainingCoreStep(st, in, act);

    in = mkIn(41, kItemFocusFreeLab, kItemPeachTurnip, kRefillManual, 0x07);
    in.p1Airborne = 1;
    in.p1HoldingItem = 0;
    in.trackedItemAlive = 1;
    in.itemStatus = kBaseItemStatusFall;
    in.itemOnPlatform = 1;
    itemTrainingCoreStep(st, in, act);

    in = mkIn(51, kItemFocusFreeLab, kItemPeachTurnip, kRefillManual, 0x07);
    in.p1Airborne = 1;
    in.p1HoldingItem = 1;
    in.trackedItemAlive = 1;
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(static_cast<u8>(kItemTechPlatZDrop), st.hud.stats.lastTech);
    CHECK_EQ(static_cast<u8>(kItemGradeEmerald), st.hud.stats.lastGrade);
    CHECK_EQ(3, st.hud.stats.streak);
    CHECK_EQ(3, st.hud.stats.bestStreak);
    CHECK_EQ(static_cast<u8>(kItemZDropWindowFrames), st.hud.timingTargetMax);
}

TEST(item_training, permanent_spawn_failure_stops_retry_spin_until_item_change_or_manual_refill)
{
    ItemTrainingCoreState st;
    itemTrainingCoreReset(st);
    ItemSpawnAction act;

    // 1. On Empty auto-refill requests Link Bomb; runtime reports permanent refusal (Link not in match).
    ItemTrainingFrameInput in = mkIn(10, kItemFocusAgt, kItemLinkBomb, kRefillOnEmpty, 0x07);
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(1u, act.requestSpawn);
    CHECK_EQ(static_cast<s16>(kItemKindLinkBomb), act.spawnKind);
    itemTrainingCoreNotifySpawnFailed(st);

    // Next 60 frames must NOT spin or request spawn again while item choice stays Link Bomb.
    for (int f = 11; f < 71; f++)
    {
        in = mkIn(f, kItemFocusAgt, kItemLinkBomb, kRefillOnEmpty, 0x07);
        itemTrainingCoreStep(st, in, act);
        CHECK_EQ(0u, act.requestSpawn);
    }

    // 2. Manual refill while holding a non-tracked item also attempts once, then stops on refusal.
    in = mkIn(72, kItemFocusAgt, kItemLinkBomb, kRefillManual, 0x07);
    in.p1HoldingItem = 1;
    in.manualRefillRequested = 1;
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(1u, act.requestSpawn);
    itemTrainingCoreNotifySpawnFailed(st);

    in = mkIn(73, kItemFocusAgt, kItemLinkBomb, kRefillManual, 0x07);
    in.p1HoldingItem = 1;
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(0u, act.requestSpawn);

    // 3. Switching item choice to Banana cleanly clears suppression and requests spawn immediately.
    in = mkIn(74, kItemFocusAgt, kItemBanana, kRefillOnEmpty, 0x07);
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(1u, act.requestSpawn);
    CHECK_EQ(static_cast<s16>(kItemKindBananaPeel), act.spawnKind);
    itemTrainingCoreNotifySpawned(st, 300, kItemKindBananaPeel);

    // 4. Transient failure (e.g. hand busy / cap full) clears manual queue & resets delay,
    //    but MUST NOT permanently disable Refill: On Empty!
    for (int f = 75; f < 75 + kItemAutoRefillDelayFrames; f++)
    {
        in = mkIn(f, kItemFocusAgt, kItemBanana, kRefillOnEmpty, 0x07);
        itemTrainingCoreStep(st, in, act);
    }
    CHECK_EQ(1u, act.requestSpawn);
    itemTrainingCoreNotifySpawnFailed(st, false);
    CHECK_EQ(0u, st.spawnSuppressed);

    // Next (kItemAutoRefillDelayFrames - 1) frames stay quiet (no 60Hz spin), then cleanly retries.
    for (int f = 0; f < kItemAutoRefillDelayFrames - 1; f++)
    {
        in = mkIn(100 + f, kItemFocusAgt, kItemBanana, kRefillOnEmpty, 0x07);
        itemTrainingCoreStep(st, in, act);
        CHECK_EQ(0u, act.requestSpawn);
    }
    in = mkIn(100 + kItemAutoRefillDelayFrames, kItemFocusAgt, kItemBanana, kRefillOnEmpty, 0x07);
    itemTrainingCoreStep(st, in, act);
    CHECK_EQ(1u, act.requestSpawn);
    CHECK_EQ(static_cast<s16>(kItemKindBananaPeel), act.spawnKind);
}
