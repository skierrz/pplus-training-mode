// Olimar Pikmin warp pure logic unit tests (src/main/game/olimar_warp_logic.h).
#include "host/test.h"
#include "main/game/olimar_warp_logic.h"

namespace {
    using namespace tm::game;
}

TEST(olimar_warp, status_filtering_reset_vs_move_drag)
{
    // Invalid / out-of-range statuses are always rejected.
    CHECK(!olimarPikminCanWarp(-1, kOlimarWarpReset));
    CHECK(!olimarPikminCanWarp(kPikminStatusCount, kOlimarWarpReset));
    CHECK(!olimarPikminCanWarp(99, kOlimarWarpMoveDrag));

    // Dying (30 Death, 31 PreDeath, 44 DrownDeath) and legacy Brawl tether
    // (46..48) are never warped in any mode.
    const int neverWarp[] = {
        kPikminStatusDeath, kPikminStatusPreDeath, kPikminStatusDrownDeath,
        kPikminStatusSpHiComp, kPikminStatusSpHiConnect, kPikminStatusSpHiExhaust
    };
    for (int i = 0; i < 6; i++)
    {
        CHECK(!olimarPikminCanWarp(neverWarp[i], kOlimarWarpReset));
        CHECK(!olimarPikminCanWarp(neverWarp[i], kOlimarWarpMoveDrag));
    }

    // Passive squad/follow/idle/whistle/landed/hidden statuses warp in both modes.
    const int passive[] = {
        kPikminStatusWait, kPikminStatusTurn, kPikminStatusWalk,
        kPikminStatusSpNLanding, kPikminStatusGroundFollow, kPikminStatusWalkSlow,
        kPikminStatusAirFollow, kPikminStatusLanding, kPikminStatusFall,
        kPikminStatusJumpStart, kPikminStatusJump, kPikminStatusJumpAir,
        kPikminStatusSpSLanding, kPikminStatusSpLwRespond, kPikminStatusSpLwComp,
        kPikminStatusWaterWait, kPikminStatusWaterNotDrown, kPikminStatusWaterFollow,
        kPikminStatusHidden
    };
    for (int i = 0; i < 19; i++)
    {
        CHECK(olimarPikminCanWarp(passive[i], kOlimarWarpReset));
        CHECK(olimarPikminCanWarp(passive[i], kOlimarWarpMoveDrag));
    }

    // Active pluck/attack/thrown/clinging/catch/damage statuses recall cleanly
    // on full rep/Place-CPU reset, but are left uninterrupted during Move CPU drag.
    const int activeOnlyReset[] = {
        kPikminStatusSpNTakenOutStart, kPikminStatusSpNTakenOut,
        14, 15, 16, 17, 18, 19,
        kPikminStatusSpSThrownStart, kPikminStatusSpSThrown,
        kPikminStatusSpSCling, kPikminStatusSpSRemoved,
        27, 28, 29, 32, 33, 35, 38, 49, 50
    };
    for (int i = 0; i < 21; i++)
    {
        CHECK(olimarPikminCanWarp(activeOnlyReset[i], kOlimarWarpReset));
        CHECK(!olimarPikminCanWarp(activeOnlyReset[i], kOlimarWarpMoveDrag));
    }
}

TEST(olimar_warp, facing_history_and_target_status)
{
    CHECK_EQ(1.0f, olimarNormalizeFacing(1.0f, -1.0f));
    CHECK_EQ(-1.0f, olimarNormalizeFacing(-0.5f, 1.0f));
    CHECK_EQ(-1.0f, olimarNormalizeFacing(0.0f, -1.0f));
    CHECK_EQ(1.0f, olimarNormalizeFacing(0.0f, 1.0f));
    CHECK_EQ(1.0f, olimarNormalizeFacing(0.0f, 0.0f));

    CHECK_EQ(0, olimarHistoryOwnerAct(false));
    CHECK_EQ(4, olimarHistoryOwnerAct(true));
    CHECK_EQ(0u, olimarHistoryPackedFlags(false));
    CHECK_EQ(0x20000000u, olimarHistoryPackedFlags(true));

    CHECK_EQ(static_cast<int>(kPikminStatusWait), olimarWarpTargetStatus(false, true));
    CHECK_EQ(static_cast<int>(kPikminStatusFall), olimarWarpTargetStatus(false, false));
    CHECK_EQ(static_cast<int>(kPikminStatusAirFollow), olimarWarpTargetStatus(true, false));
    CHECK_EQ(static_cast<int>(kPikminStatusAirFollow), olimarWarpTargetStatus(true, true));
}

TEST(olimar_warp, formation_behind_facing_and_airborne_grouping)
{
    // Grounded facing right (+1): lineup extends to -X behind Olimar.
    float prevX = 10.0f;
    for (int i = 0; i < kOlimarMaxPikmin; i++)
    {
        float sx = olimarDesiredSlotX(10.0f, 1.0f, i, false);
        CHECK(sx < prevX);
        prevX = sx;
    }
    CHECK_EQ(6.0f, olimarDesiredSlotX(10.0f, 1.0f, 0, false));
    CHECK_EQ(2.5f, olimarDesiredSlotX(10.0f, 1.0f, 1, false));

    // Grounded facing left (-1): lineup extends to +X behind Olimar
    // (e.g. Edgeguard Trainer left side facing offstage left -> Pikmin inward).
    prevX = -50.0f;
    for (int i = 0; i < kOlimarMaxPikmin; i++)
    {
        float sx = olimarDesiredSlotX(-50.0f, -1.0f, i, false);
        CHECK(sx > prevX);
        prevX = sx;
    }
    CHECK_EQ(-46.0f, olimarDesiredSlotX(-50.0f, -1.0f, 0, false));

    // Out-of-range slot index clamps cleanly rather than drifting infinitely.
    CHECK_EQ(olimarSlotBackOffset(kOlimarMaxPikmin - 1, false), olimarSlotBackOffset(20, false));
    CHECK_EQ(0.0f, olimarSlotBackOffset(-1, false));

    // Airborne warps tightly group all Pikmin at Olimar's verified-safe X.
    for (int i = 0; i < kOlimarMaxPikmin; i++)
    {
        CHECK_EQ(-82.5f, olimarDesiredSlotX(-82.5f, 1.0f, i, true));
        CHECK_EQ(82.5f, olimarDesiredSlotX(82.5f, -1.0f, i, true));
    }
}

TEST(olimar_warp, ground_slot_ledge_slope_and_wall_safety)
{
    float outX = 0.0f;
    float outY = 0.0f;

    // Normal sloped floor behind Olimar (facing left, so behind is +X).
    olimarResolveGroundSlot(-40.0f, 0.0f, -1.0f, 7.5f, false, 0.0f, true, 2.5f, -36.0f, 1.0f, outX, outY);
    CHECK_EQ(-32.5f, outX);
    CHECK_EQ(2.5f, outY);

    // Back near a ledge (no floor found): falls back to lastSafe instead of void.
    olimarResolveGroundSlot(-60.0f, 0.0f, 1.0f, 11.0f, false, 0.0f, false, 0.0f, -64.0f, 0.0f, outX, outY);
    CHECK_EQ(-64.0f, outX);
    CHECK_EQ(0.0f, outY);

    // Ground hit is way below (> 8u drop onto lower tier): falls back to lastSafe.
    olimarResolveGroundSlot(0.0f, 30.0f, 1.0f, 7.5f, false, 0.0f, true, 0.0f, -4.0f, 30.0f, outX, outY);
    CHECK_EQ(-4.0f, outX);
    CHECK_EQ(30.0f, outY);

    // Wall hit at 6.0u behind Olimar clamps slot to 4.0u (2.0u clearance).
    olimarResolveGroundSlot(20.0f, 0.0f, 1.0f, 11.0f, true, 6.0f, true, 0.0f, 16.0f, 0.0f, outX, outY);
    CHECK_EQ(16.0f, outX);
    CHECK_EQ(0.0f, outY);

    // Wall hit closer than 2.0u falls back directly to lastSafe.
    olimarResolveGroundSlot(20.0f, 0.0f, 1.0f, 4.0f, true, 1.5f, true, 0.0f, 20.0f, 0.0f, outX, outY);
    CHECK_EQ(20.0f, outX);
    CHECK_EQ(0.0f, outY);

    // Attach snap guard catches bad floor-snaps far from target.
    CHECK(!olimarAttachSnappedFar(10.0f, 2.0f, 10.0f, 0.0f));
    CHECK(olimarAttachSnappedFar(20.0f, 0.0f, 10.0f, 0.0f));
    CHECK(olimarAttachSnappedFar(10.0f, -20.0f, 10.0f, 0.0f));
}

TEST(olimar_warp, manager_pointer_dedup_and_cap)
{
    int dummy[8] = {0, 1, 2, 3, 4, 5, 6, 7};
    void* ptrs[kOlimarMaxPikmin];
    u8 lists[kOlimarMaxPikmin];
    int count = 0;

    CHECK(!olimarAppendUniquePtr(NULL, ptrs, lists, 0u, count, kOlimarMaxPikmin));
    CHECK_EQ(0, count);

    CHECK(olimarAppendUniquePtr(&dummy[0], ptrs, lists, 0u, count, kOlimarMaxPikmin));
    CHECK(olimarAppendUniquePtr(&dummy[1], ptrs, lists, 0u, count, kOlimarMaxPikmin));
    // Duplicate pointer in List 2 is rejected cleanly.
    CHECK(!olimarAppendUniquePtr(&dummy[1], ptrs, lists, 2u, count, kOlimarMaxPikmin));
    CHECK_EQ(2, count);

    for (int i = 2; i < 6; i++)
    {
        CHECK(olimarAppendUniquePtr(&dummy[i], ptrs, lists, 2u, count, kOlimarMaxPikmin));
    }
    CHECK_EQ(6, count);
    // 7th distinct pointer respects kOlimarMaxPikmin cap.
    CHECK(!olimarAppendUniquePtr(&dummy[6], ptrs, lists, 2u, count, kOlimarMaxPikmin));
    CHECK_EQ(6, count);
    CHECK_EQ(0u, static_cast<u32>(lists[0]));
    CHECK_EQ(2u, static_cast<u32>(lists[2]));
}
