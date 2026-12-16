// Comprehensive host unit tests for pure C++03 fighter kits
// (src/extra/fighter_kits_core.h) and Start Holding Item FSM
// (src/extra/start_item_core.h). Also includes sibling pure core headers
// in the same translation unit to verify zero enum/symbol collisions.
#include <string.h>

#include "extra/fighter_kits_core.h"
#include "extra/fighter_mechanics_logic.h"
#include "extra/item_training_core.h"
#include "extra/olimar_pikmin_logic.h"
#include "extra/start_item_core.h"
#include "host/test.h"

namespace {
    using namespace tm;
    using namespace tm::extra;

    FighterKitsConfig defaultCfg()
    {
        FighterKitsConfig c;
        memset(&c, 0, sizeof(c));
        return c;
    }

    FighterKitFrameIn mkIn(s16 ftKind, s16 status = game::kStatusWait, u8 resetEdge = 0, u32 seed = 12345u)
    {
        FighterKitFrameIn in;
        memset(&in, 0, sizeof(in));
        in.ftKind = ftKind;
        in.status = status;
        in.resetEdge = resetEdge;
        in.popoLr = 1.0f;
        in.stageLeftX = -68.0f;
        in.stageRightX = 68.0f;
        in.floorY = 0.0f;
        in.rngSeed = seed;
        return in;
    }

    const VarWrite* findWrite(const FighterKitPlan& plan, u8 kind, u32 id, u8 target = kVarTargetSelf)
    {
        for (u8 i = 0; i < plan.writeCount; i++)
        {
            if (plan.writes[i].kind == kind && plan.writes[i].id == id && plan.writes[i].target == target)
            {
                return &plan.writes[i];
            }
        }
        return NULL;
    }

    const VarWrite* findWriteById(const FighterKitPlan& plan, u32 id)
    {
        for (u8 i = 0; i < plan.writeCount; i++)
        {
            if (plan.writes[i].id == id)
            {
                return &plan.writes[i];
            }
        }
        return NULL;
    }

    StartItemConfig defaultItemCfg(u8 enabled = 1)
    {
        StartItemConfig c;
        memset(&c, 0, sizeof(c));
        c.enabled = enabled;
        return c;
    }

    StartItemFrameIn mkItemIn(s16 ftKind, s16 status = game::kStatusWait)
    {
        StartItemFrameIn in;
        memset(&in, 0, sizeof(in));
        in.ftKind = ftKind;
        in.status = status;
        return in;
    }
} // namespace

TEST(fighter_kits_core, defaults_corrupt_values_and_out_of_play_emit_nothing)
{
    static const s16 kAllKitFighters[] = {
        kKitFtKirby, kKitFtBowser, kKitFtWarioMan, kKitFtZss, kKitFtIke, kKitFtKnuckles, kKitFtMetaKnight, kKitFtPit,
        kKitFtCharizard, kKitFtOlimar, kKitFtPopo, kKitFtNana, kKitFtLuigi, kKitFtGameWatch, kKitFtSnake
    };
    const int n = static_cast<int>(sizeof(kAllKitFighters) / sizeof(kAllKitFighters[0]));

    FighterKitsConfig cfg = defaultCfg();
    FighterKitState st;
    FighterKitPlan plan;

    // Unsupported fighters return false and emit nothing.
    CHECK(!fighterHasKitSupport(0x00)); // Mario
    CHECK(!fighterHasKitSupport(0x07)); // Fox
    CHECK(!fighterHasKitSupport(-1));
    CHECK(!fighterHasKitSupport(0x7F));

    for (int i = 0; i < n; i++)
    {
        CHECK(fighterHasKitSupport(kAllKitFighters[i]));
        fighterKitStateReset(st);
        FighterKitFrameIn in = mkIn(kAllKitFighters[i], kKitStatusIkeQdHold, 1, 77u);
        fighterKitPlanStep(cfg, in, st, plan);
        CHECK_EQ(0u, plan.writeCount);
        CHECK_EQ(0u, plan.revivePartner);
        CHECK_EQ(0u, plan.despawnPartner);
        CHECK_EQ(0u, plan.warpPartner);
        CHECK_EQ(0u, plan.freezePartnerAi);
        CHECK_EQ(0u, plan.clearPartnerLinkBit);
        CHECK_EQ(0u, plan.triggerOlimarShuffle);
    }

    // Corrupt / out-of-range enum bytes clamp cleanly to Default (0) except Olimar bool flag.
    memset(&cfg, 0xFF, sizeof(cfg));
    cfg.olimarRandomizeOnReset = 0;
    for (int i = 0; i < n; i++)
    {
        fighterKitStateReset(st);
        FighterKitFrameIn in = mkIn(kAllKitFighters[i], kKitStatusIkeQdHold, 1, 88u);
        fighterKitPlanStep(cfg, in, st, plan);
        CHECK_EQ(0u, plan.writeCount);
        CHECK_EQ(0u, plan.warpPartner);
        CHECK_EQ(0u, plan.freezePartnerAi);
        CHECK_EQ(0u, plan.triggerOlimarShuffle);
    }

    // outOfPlay suppresses all writes and side-effect flags even with active configs.
    cfg = defaultCfg();
    cfg.bowserFireball = kBowserFireAlwaysReady;
    cfg.pitGlide = kKitToggleOn;
    cfg.olimarRandomizeOnReset = 1;
    cfg.icNanaAi = kIcAiHoldSpot;
    cfg.icNanaOffset = kIcOffsetSplitMid;
    cfg.luigiMisfire = kKitLuigiMisfireStoredReady;
    cfg.gnwJudge = kKitGnwJudge9;
    cfg.snakeCypher = kKitSnakeCypherUnlimited;
    for (int i = 0; i < n; i++)
    {
        fighterKitStateReset(st);
        FighterKitFrameIn in = mkIn(kAllKitFighters[i], game::kStatusDead, 1, 99u);
        in.outOfPlay = 1;
        fighterKitPlanStep(cfg, in, st, plan);
        CHECK_EQ(0u, plan.writeCount);
        CHECK_EQ(0u, plan.warpPartner);
        CHECK_EQ(0u, plan.freezePartnerAi);
        CHECK_EQ(0u, plan.triggerOlimarShuffle);
    }
}

TEST(fighter_kits_core, eight_verified_single_knobs)
{
    FighterKitState st;
    FighterKitPlan plan;
    const VarWrite* w = NULL;

    // 1. Bowser (0x0B): Always Ready = exact 50.0f; Empty = 37.0f + LA-Bit[119]=false.
    {
        FighterKitsConfig cfg = defaultCfg();
        fighterKitStateReset(st);
        cfg.bowserFireball = kBowserFireAlwaysReady;
        fighterKitPlanStep(cfg, mkIn(kKitFtBowser), st, plan);
        CHECK_EQ(1u, plan.writeCount);
        REQUIRE((w = findWrite(plan, kVarLaFloat, 0x11000013u)) != NULL);
        CHECK(w->floatVal == 50.0f);
        CHECK(findWriteById(plan, 0x12000077u) == NULL);

        cfg.bowserFireball = kBowserFireEmpty;
        fighterKitPlanStep(cfg, mkIn(kKitFtBowser), st, plan);
        CHECK_EQ(2u, plan.writeCount);
        REQUIRE((w = findWrite(plan, kVarLaFloat, 0x11000013u)) != NULL);
        CHECK(w->floatVal == 37.0f);
        REQUIRE((w = findWrite(plan, kVarLaBit, 0x12000077u)) != NULL);
        CHECK_EQ(0u, w->boolVal);
    }

    // 2. Wario-Man (0x31): LA-Basic[65] = 0 / 60 / 120 ONLY; never LA-Basic[66] or LA-Bit[63].
    {
        FighterKitsConfig cfg = defaultCfg();
        fighterKitStateReset(st);
        static const s32 kExpected[3] = { 0, 60, 120 };
        for (int m = 1; m <= 3; m++)
        {
            cfg.warioManWaft = static_cast<u8>(m);
            fighterKitPlanStep(cfg, mkIn(kKitFtWarioMan), st, plan);
            CHECK_EQ(1u, plan.writeCount);
            REQUIRE((w = findWrite(plan, kVarLaBasic, 0x10000041u)) != NULL);
            CHECK_EQ(kExpected[m - 1], w->intVal);
            CHECK(findWriteById(plan, 0x10000042u) == NULL); // never LA-Basic[66]
            CHECK(findWriteById(plan, 0x1200003Fu) == NULL); // never LA-Bit[63]
        }
    }

    // 3. Zero Suit Samus (0x18): LA-Bit[113] = false every frame.
    {
        FighterKitsConfig cfg = defaultCfg();
        fighterKitStateReset(st);
        cfg.zssFlipJump = kKitToggleOn;
        fighterKitPlanStep(cfg, mkIn(kKitFtZss, game::kStatusFall), st, plan);
        CHECK_EQ(1u, plan.writeCount);
        REQUIRE((w = findWrite(plan, kVarLaBit, 0x12000071u)) != NULL);
        CHECK_EQ(0u, w->boolVal);
    }

    // 4. Ike (0x22): Holdable Full vs Instant Full + 0x11A auto-launch trap guard.
    {
        FighterKitsConfig cfg = defaultCfg();
        fighterKitStateReset(st);
        cfg.ikeQdCharge = kIkeQdHoldableFull;

        // Outside 0x113 / 0x11A / 0x11B: zero writes (RA vars are status-scoped).
        static const s16 kOutside[] = {
            game::kStatusWait, game::kStatusFall, 0x119, 0x11C
        };
        for (int i = 0; i < 4; i++)
        {
            fighterKitPlanStep(cfg, mkIn(kKitFtIke, kOutside[i]), st, plan);
            CHECK_EQ(0u, plan.writeCount);
        }

        // Holdable Full on 0x113 (SpecialSStart) & 0x11A (Hold): RA-Basic[11]=148, RA-Basic[2]=40, RA-Bit[34]=false
        // (explicitly clearing RA-Bit[34] prevents a 0x113 release-and-rehold from auto-launching on 0x11A frame 0).
        static const s16 kHoldStatuses[] = { game::kStatusSpecialS, 0x11A };
        for (int i = 0; i < 2; i++)
        {
            fighterKitPlanStep(cfg, mkIn(kKitFtIke, kHoldStatuses[i]), st, plan);
            CHECK_EQ(3u, plan.writeCount);
            REQUIRE((w = findWrite(plan, kVarRaBasic, 0x2000000Bu)) != NULL);
            CHECK_EQ(148, w->intVal);
            REQUIRE((w = findWrite(plan, kVarRaBasic, 0x20000002u)) != NULL);
            CHECK_EQ(40, w->intVal);
            REQUIRE((w = findWrite(plan, kVarRaBit, 0x22000022u)) != NULL);
            CHECK_EQ(0u, w->boolVal);
        }

        // Holdable Full on 0x11B: RA-Basic[11]=150, RA-Basic[2]=40, RA-Bit[34]=true.
        fighterKitPlanStep(cfg, mkIn(kKitFtIke, 0x11B), st, plan);
        CHECK_EQ(3u, plan.writeCount);
        REQUIRE((w = findWrite(plan, kVarRaBasic, 0x2000000Bu)) != NULL);
        CHECK_EQ(150, w->intVal);
        REQUIRE((w = findWrite(plan, kVarRaBasic, 0x20000002u)) != NULL);
        CHECK_EQ(40, w->intVal);
        REQUIRE((w = findWrite(plan, kVarRaBit, 0x22000022u)) != NULL);
        CHECK_EQ(1u, w->boolVal);

        // Instant Full on 0x113, 0x11A, AND 0x11B: RA-Basic[11]=150, RA-Basic[2]=40, RA-Bit[34]=true.
        cfg.ikeQdCharge = kIkeQdInstantFull;
        static const s16 kInstStatuses[] = { game::kStatusSpecialS, 0x11A, 0x11B };
        for (int i = 0; i < 3; i++)
        {
            fighterKitPlanStep(cfg, mkIn(kKitFtIke, kInstStatuses[i]), st, plan);
            CHECK_EQ(3u, plan.writeCount);
            REQUIRE((w = findWrite(plan, kVarRaBasic, 0x2000000Bu)) != NULL);
            CHECK_EQ(150, w->intVal);
            REQUIRE((w = findWrite(plan, kVarRaBasic, 0x20000002u)) != NULL);
            CHECK_EQ(40, w->intVal);
            REQUIRE((w = findWrite(plan, kVarRaBit, 0x22000022u)) != NULL);
            CHECK_EQ(1u, w->boolVal);
        }
        fighterKitPlanStep(cfg, mkIn(kKitFtIke, game::kStatusWait), st, plan);
        CHECK_EQ(0u, plan.writeCount);
    }

    // 5. Knuckles (0x2D): LA-Basic[89]=0 AND LA-Bit[70]=false.
    {
        FighterKitsConfig cfg = defaultCfg();
        fighterKitStateReset(st);
        cfg.knucklesGlide = kKitToggleOn;
        fighterKitPlanStep(cfg, mkIn(kKitFtKnuckles), st, plan);
        CHECK_EQ(2u, plan.writeCount);
        REQUIRE((w = findWrite(plan, kVarLaBasic, 0x10000059u)) != NULL);
        CHECK_EQ(0, w->intVal);
        REQUIRE((w = findWrite(plan, kVarLaBit, 0x12000046u)) != NULL);
        CHECK_EQ(0u, w->boolVal);
    }

    // 6. Meta Knight (0x16): LA-Bit[22] (Flag_No_Glide)=false AND LA-Bit[115]=false.
    {
        FighterKitsConfig cfg = defaultCfg();
        fighterKitStateReset(st);
        cfg.mkGlide = kKitToggleOn;
        fighterKitPlanStep(cfg, mkIn(kKitFtMetaKnight), st, plan);
        CHECK_EQ(2u, plan.writeCount);
        REQUIRE((w = findWrite(plan, kVarLaBit, 0x12000016u)) != NULL);
        CHECK_EQ(0u, w->boolVal);
        REQUIRE((w = findWrite(plan, kVarLaBit, 0x12000073u)) != NULL);
        CHECK_EQ(0u, w->boolVal);
    }

    // 7. Pit (0x17): LA-Float[53]=75.0f, LA-Bit[22] (Flag_No_Glide)=false, AND LA-Bit[113]=false.
    {
        FighterKitsConfig cfg = defaultCfg();
        fighterKitStateReset(st);
        cfg.pitGlide = kKitToggleOn;
        fighterKitPlanStep(cfg, mkIn(kKitFtPit), st, plan);
        CHECK_EQ(3u, plan.writeCount);
        REQUIRE((w = findWrite(plan, kVarLaFloat, 0x11000035u)) != NULL);
        CHECK(w->floatVal == 75.0f);
        REQUIRE((w = findWrite(plan, kVarLaBit, 0x12000016u)) != NULL);
        CHECK_EQ(0u, w->boolVal);
        REQUIRE((w = findWrite(plan, kVarLaBit, 0x12000071u)) != NULL);
        CHECK_EQ(0u, w->boolVal);
    }

    // 8. Charizard (0x1D): LA-Bit[22] (Flag_No_Glide)=false AND LA-Bit[113]=false.
    {
        FighterKitsConfig cfg = defaultCfg();
        fighterKitStateReset(st);
        cfg.charizardGlide = kKitToggleOn;
        fighterKitPlanStep(cfg, mkIn(kKitFtCharizard), st, plan);
        CHECK_EQ(2u, plan.writeCount);
        REQUIRE((w = findWrite(plan, kVarLaBit, 0x12000016u)) != NULL);
        CHECK_EQ(0u, w->boolVal);
        REQUIRE((w = findWrite(plan, kVarLaBit, 0x12000071u)) != NULL);
        CHECK_EQ(0u, w->boolVal);
    }
}

TEST(fighter_kits_core, olimar_deterministic_shuffle_pull_pool_and_maturity)
{
    // Determinism: identical inputs produce identical 4-Pikmin lineup & maturities.
    u8 a[4], b[4];
    s8 ma[4], mb[4];
    olimarShuffleLineup(0x1Fu, kKitOliMatBud, 0u, 0x12345678u, a, ma);
    olimarShuffleLineup(0x1Fu, kKitOliMatBud, 0u, 0x12345678u, b, mb);
    for (int i = 0; i < 4; i++)
    {
        CHECK_EQ(a[i], b[i]);
        CHECK_EQ(ma[i], mb[i]);
        CHECK_EQ(1, ma[i]); // global Bud -> 1
    }

    // Pull pool mask == 0 (and 0xE0 with zero low 5 bits) falls back to all-5 colors.
    u8 seenAll = 0;
    for (u32 s = 0; s < 64u; s++)
    {
        u8 line[4];
        s8 mat[4];
        olimarShuffleLineup(s < 32u ? 0u : 0xE0u, kKitOliMatDefault, 0u, s, line, mat);
        for (int i = 0; i < 4; i++)
        {
            CHECK(line[i] < 5u);
            CHECK_EQ(-1, mat[i]);
            seenAll |= static_cast<u8>(1u << line[i]);
        }
    }
    CHECK_EQ(0x1Fu, seenAll);

    // Single-color mask (Purple = bit 4 = 0x10) locks all 4 slots to Purple.
    for (u32 s = 0; s < 16u; s++)
    {
        u8 line[4];
        s8 mat[4];
        // Global Leaf (1), Purple override Flower (3 -> bits 8..9 = 0x0300).
        olimarShuffleLineup(0x10u, kKitOliMatLeaf, static_cast<u16>(3u << 8), s, line, mat);
        for (int i = 0; i < 4; i++)
        {
            CHECK_EQ(4u, line[i]);
            CHECK_EQ(2, mat[i]); // Purple per-color Flower overrides global Leaf
        }
    }

    // Two-color mask (Yellow=1, Purple=4 -> 0x12) draws strictly from {1, 4}
    // and resolves mixed per-color + global fallback maturity.
    u8 seenSub = 0;
    const u16 perColor = static_cast<u16>(3u << (4 * 2)); // Purple=Flower (2), Yellow=0 (inherit global Bud=1)
    for (u32 s = 0; s < 40u; s++)
    {
        u8 line[4];
        s8 mat[4];
        olimarShuffleLineup(0x12u, kKitOliMatBud, perColor, s, line, mat);
        for (int i = 0; i < 4; i++)
        {
            CHECK(line[i] == 1u || line[i] == 4u);
            seenSub |= static_cast<u8>(1u << line[i]);
            CHECK_EQ(line[i] == 4u ? 2 : 1, mat[i]);
        }
    }
    CHECK_EQ(0x12u, seenSub);

    // Planner integration: fires ONLY on resetEdge when olimarRandomizeOnReset != 0.
    FighterKitsConfig cfg = defaultCfg();
    cfg.olimarRandomizeOnReset = 1;
    cfg.olimarPullPoolMask = 0x12u;
    cfg.olimarGlobalMaturity = kKitOliMatLeaf;
    cfg.olimarColorMaturity = perColor;

    FighterKitState st;
    fighterKitStateReset(st);
    FighterKitPlan plan;

    fighterKitPlanStep(cfg, mkIn(kKitFtOlimar, game::kStatusWait, 0, 500u), st, plan);
    CHECK_EQ(0u, plan.triggerOlimarShuffle);

    fighterKitPlanStep(cfg, mkIn(kKitFtOlimar, game::kStatusWait, 1, 500u), st, plan);
    CHECK_EQ(1u, plan.triggerOlimarShuffle);
    for (int i = 0; i < 4; i++)
    {
        CHECK(plan.olimarLineup[i] == 1u || plan.olimarLineup[i] == 4u);
        CHECK_EQ(plan.olimarLineup[i] == 4u ? 2 : 0, plan.olimarMaturity[i]);
    }

    // Global kKitOliMatRandom (4): kitOlimarResolveMaturity returns -1 (never invalid 3),
    // while olimarShuffleLineup rolls independent Leaf/Bud/Flower (0..2) per slot,
    // still honoring any explicit per-color maturity override.
    CHECK_EQ(-1, static_cast<int>(kitOlimarResolveMaturity(kKitOliMatRandom, 0u, 0u)));
    CHECK_EQ(2, static_cast<int>(kitOlimarResolveMaturity(kKitOliMatRandom, perColor, 4u)));
    u8 seenStages = 0u;
    bool sawMixedInOneRep = false;
    for (u32 s = 1u; s <= 48u; s++)
    {
        u8 line[4], line2[4];
        s8 mat[4], mat2[4];
        olimarShuffleLineup(0x1Fu, kKitOliMatRandom, 0u, s * 7919u, line, mat);
        olimarShuffleLineup(0x1Fu, kKitOliMatRandom, 0u, s * 7919u, line2, mat2);
        for (int i = 0; i < 4; i++)
        {
            CHECK_EQ(line[i], line2[i]);
            CHECK_EQ(mat[i], mat2[i]);
            CHECK(mat[i] >= 0 && mat[i] <= 2);
            seenStages |= static_cast<u8>(1u << mat[i]);
        }
        if (mat[0] != mat[1] || mat[1] != mat[2] || mat[2] != mat[3])
        {
            sawMixedInOneRep = true;
        }
    }
    CHECK_EQ(0x07u, seenStages);
    CHECK(sawMixedInOneRep);

    // Planner integration with kKitOliMatRandom + per-color Purple Flower override.
    cfg.olimarGlobalMaturity = kKitOliMatRandom;
    cfg.olimarColorMaturity = perColor;
    fighterKitPlanStep(cfg, mkIn(kKitFtOlimar, game::kStatusWait, 1, 1337u), st, plan);
    CHECK_EQ(1u, plan.triggerOlimarShuffle);
    for (int i = 0; i < 4; i++)
    {
        CHECK(plan.olimarLineup[i] == 1u || plan.olimarLineup[i] == 4u);
        if (plan.olimarLineup[i] == 4u)
        {
            CHECK_EQ(2, plan.olimarMaturity[i]);
        }
        else
        {
            CHECK(plan.olimarMaturity[i] >= 0 && plan.olimarMaturity[i] <= 2);
        }
    }
}

TEST(fighter_kits_core, ice_climbers_state_offset_clamping_and_hold_spot_yields)
{
    FighterKitsConfig cfg = defaultCfg();
    FighterKitState st;
    fighterKitStateReset(st);
    FighterKitPlan plan;

    // Auto-Revive: triggers on Dead (0xBD), Standby (0x10B), -1, or partnerOutOfPlay;
    // does NOT trigger on live Wait, Rebirth (0xBE), Entry (0x10E), or non-Dead 0xBC.
    cfg.icNanaState = kIcNanaAutoRevive;
    {
        FighterKitFrameIn in = mkIn(kKitFtPopo);
        in.partnerStatus = game::kStatusWait;
        fighterKitPlanStep(cfg, in, st, plan);
        CHECK_EQ(0u, plan.revivePartner);

        in.partnerStatus = 0xBC; // SwimDrownOut, NOT Dead (0xBD)
        fighterKitPlanStep(cfg, in, st, plan);
        CHECK_EQ(0u, plan.revivePartner);

        in.partnerStatus = game::kStatusDead; // 0xBD
        fighterKitPlanStep(cfg, in, st, plan);
        CHECK_EQ(1u, plan.revivePartner);

        in.partnerStatus = game::kStatusStandby; // 0x10B
        fighterKitPlanStep(cfg, in, st, plan);
        CHECK_EQ(1u, plan.revivePartner);

        in.partnerStatus = game::kStatusRebirth; // 0xBE (already reviving)
        in.partnerOutOfPlay = 1;
        fighterKitPlanStep(cfg, in, st, plan);
        CHECK_EQ(0u, plan.revivePartner);

        in.partnerStatus = game::kStatusEntry; // 0x10E (already entering)
        fighterKitPlanStep(cfg, in, st, plan);
        CHECK_EQ(0u, plan.revivePartner);
    }

    // Solo Popo despawns live Nana and suppresses warp & Hold Spot freeze.
    cfg = defaultCfg();
    cfg.icNanaState = kIcNanaSoloPopo;
    cfg.icNanaOffset = kIcOffsetSplitMid;
    cfg.icNanaAi = kIcAiHoldSpot;
    {
        FighterKitFrameIn in = mkIn(kKitFtPopo, game::kStatusWait, 1);
        in.partnerStatus = game::kStatusWait;
        fighterKitPlanStep(cfg, in, st, plan);
        CHECK_EQ(1u, plan.despawnPartner);
        CHECK_EQ(0u, plan.warpPartner);
        CHECK_EQ(0u, plan.freezePartnerAi);
        CHECK_EQ(0u, plan.clearPartnerLinkBit);
        CHECK_EQ(0u, plan.writeCount);

        // Already dead: no redundant despawn.
        in.partnerStatus = game::kStatusDead;
        fighterKitPlanStep(cfg, in, st, plan);
        CHECK_EQ(0u, plan.despawnPartner);
    }

    // Offsets on resetEdge: Close (14u behind), Split Mid (32u behind), Split Edge,
    // all strictly clamped to [stageLeftX + 6, stageRightX - 6] with partnerY = floorY.
    cfg = defaultCfg();
    {
        FighterKitFrameIn in = mkIn(kKitFtPopo, game::kStatusWait, 0);
        in.stageLeftX = -68.0f;
        in.stageRightX = 68.0f;
        in.floorY = 1.5f;
        in.popoX = 10.0f;
        in.popoLr = 1.0f;

        // No resetEdge -> no warp.
        cfg.icNanaOffset = kIcOffsetDesyncClose;
        fighterKitPlanStep(cfg, in, st, plan);
        CHECK_EQ(0u, plan.warpPartner);

        // Close facing right: 10 - 14 = -4.
        in.resetEdge = 1;
        fighterKitPlanStep(cfg, in, st, plan);
        CHECK_EQ(1u, plan.warpPartner);
        CHECK_NEAR(-4.0f, plan.partnerX, 0.001f);
        CHECK_NEAR(1.5f, plan.partnerY, 0.001f);

        // Close facing left: 10 + 14 = 24.
        in.popoLr = -1.0f;
        fighterKitPlanStep(cfg, in, st, plan);
        CHECK_NEAR(24.0f, plan.partnerX, 0.001f);

        // Split Mid facing right near left edge: -50 - 32 = -82 -> clamped to -68 + 6 = -62.
        cfg.icNanaOffset = kIcOffsetSplitMid;
        in.popoX = -50.0f;
        in.popoLr = 1.0f;
        fighterKitPlanStep(cfg, in, st, plan);
        CHECK_EQ(1u, plan.warpPartner);
        CHECK_NEAR(-62.0f, plan.partnerX, 0.001f);

        // Split Mid facing left near right edge: 50 + 32 = 82 -> clamped to 68 - 6 = 62.
        in.popoX = 50.0f;
        in.popoLr = -1.0f;
        fighterKitPlanStep(cfg, in, st, plan);
        CHECK_NEAR(62.0f, plan.partnerX, 0.001f);

        // Split Edge: Popo right of center -> left safe edge (-62); left of center -> right safe edge (+62);
        // exact center -> edge behind facing direction.
        cfg.icNanaOffset = kIcOffsetSplitEdge;
        in.popoX = 20.0f;
        fighterKitPlanStep(cfg, in, st, plan);
        CHECK_NEAR(-62.0f, plan.partnerX, 0.001f);

        in.popoX = -20.0f;
        fighterKitPlanStep(cfg, in, st, plan);
        CHECK_NEAR(62.0f, plan.partnerX, 0.001f);

        in.popoX = 0.0f;
        in.popoLr = 1.0f;
        fighterKitPlanStep(cfg, in, st, plan);
        CHECK_NEAR(-62.0f, plan.partnerX, 0.001f);

        in.popoLr = -1.0f;
        fighterKitPlanStep(cfg, in, st, plan);
        CHECK_NEAR(62.0f, plan.partnerX, 0.001f);

        // Dead partner without Auto-Revive does NOT warp; with Auto-Revive DOES warp.
        in.partnerStatus = game::kStatusDead;
        fighterKitPlanStep(cfg, in, st, plan);
        CHECK_EQ(0u, plan.warpPartner);
        cfg.icNanaState = kIcNanaAutoRevive;
        fighterKitPlanStep(cfg, in, st, plan);
        CHECK_EQ(1u, plan.revivePartner);
        CHECK_EQ(1u, plan.warpPartner);

        // Narrow/degenerate stage (lo > hi) safely falls back to midpoint.
        CHECK_NEAR(5.0f, icComputeSafePartnerX(kIcOffsetSplitEdge, 0.0f, 1.0f, 0.0f, 10.0f), 0.001f);
    }

    // Hold Spot AI freeze + Nana LA-Bit[113] (0x12000071) clear + every yield guard.
    cfg = defaultCfg();
    cfg.icNanaAi = kIcAiHoldSpot;
    {
        // Active Hold Spot on normal Nana statuses: sets freezePartnerAi + clearPartnerLinkBit + partner LA-Bit[113]=0.
        static const s16 kHoldOk[] = {
            game::kStatusWait, game::kStatusWalk, game::kStatusDash, game::kStatusFall,
            game::kStatusGuard, game::kStatusAttack, game::kStatusSpecialN, game::kStatusSpecialLw
        };
        for (int i = 0; i < static_cast<int>(sizeof(kHoldOk) / sizeof(kHoldOk[0])); i++)
        {
            FighterKitFrameIn in = mkIn(kKitFtPopo);
            in.partnerStatus = kHoldOk[i];
            fighterKitPlanStep(cfg, in, st, plan);
            CHECK_EQ(1u, plan.freezePartnerAi);
            CHECK_EQ(1u, plan.clearPartnerLinkBit);
            const VarWrite* w = findWrite(plan, kVarLaBit, 0x12000071u, kVarTargetPartner);
            REQUIRE(w != NULL);
            CHECK_EQ(0u, w->boolVal);
        }

        // Must yield on Catch*/Throw (0x34..0x3C), Capture* (0x3D..0x42), Damage/Down (0x43..0x5F),
        // Slip (0x89..0x91), Dead (0xBD), Rebirth (0xBE), command grabs (0xCC..0xFF),
        // Standby (0x10B), Entry (0x10E), Squall Hammer (0x113), Belay (0x114),
        // and co-op specials (0x117..0x11F).
        static const s16 kYieldStatuses[] = {
            0x34, 0x35, 0x39, 0x3B, 0x3C, // Catch* / Throw
            0x3D, 0x3E, 0x40, 0x42,       // Capture*
            0x43, 0x45, 0x4A, 0x55, 0x5F, // Damage / Down / Bind
            0x89, 0x8C, 0x91,             // Slip / SlipWait / SlipStandB
            0xBD, 0xBE,                   // Dead (0xBD!), Rebirth (0xBE)
            0xCC, 0xD4, 0xE2, 0xFF,       // command grabs / swallow / cargo
            0x10B, 0x10E,                 // Standby, Entry
            0x113, 0x114,                 // Squall Hammer, Belay start
            0x117, 0x118, 0x119, 0x11A, 0x11B, 0x11C, 0x11D, 0x11E, 0x11F // co-op specials
        };
        for (int i = 0; i < static_cast<int>(sizeof(kYieldStatuses) / sizeof(kYieldStatuses[0])); i++)
        {
            FighterKitFrameIn in = mkIn(kKitFtPopo);
            in.partnerStatus = kYieldStatuses[i];
            fighterKitPlanStep(cfg, in, st, plan);
            CHECK_EQ(0u, plan.freezePartnerAi);
            CHECK_EQ(0u, plan.clearPartnerLinkBit);
            CHECK_EQ(0u, plan.writeCount);
        }

        // Also yields when partnerHurtOrGrabbed, partnerOutOfPlay, or Popo enters Belay/co-op special.
        FighterKitFrameIn in = mkIn(kKitFtPopo);
        in.partnerHurtOrGrabbed = 1;
        fighterKitPlanStep(cfg, in, st, plan);
        CHECK_EQ(0u, plan.freezePartnerAi);

        in = mkIn(kKitFtPopo);
        in.partnerOutOfPlay = 1;
        fighterKitPlanStep(cfg, in, st, plan);
        CHECK_EQ(0u, plan.freezePartnerAi);

        in = mkIn(kKitFtPopo, game::kStatusSpecialHi);
        fighterKitPlanStep(cfg, in, st, plan);
        CHECK_EQ(0u, plan.freezePartnerAi);

        in = mkIn(kKitFtPopo, 0x119);
        fighterKitPlanStep(cfg, in, st, plan);
        CHECK_EQ(0u, plan.freezePartnerAi);

        // Direct Nana (0x10) evaluation emits self-targeted LA-Bit[113]=false and yields on 0xBD/0x117.
        FighterKitFrameIn nanaIn = mkIn(kKitFtNana, game::kStatusWait);
        fighterKitPlanStep(cfg, nanaIn, st, plan);
        CHECK_EQ(1u, plan.freezePartnerAi);
        CHECK_EQ(1u, plan.clearPartnerLinkBit);
        REQUIRE(findWrite(plan, kVarLaBit, 0x12000071u, kVarTargetSelf) != NULL);

        nanaIn.status = game::kStatusDead; // 0xBD
        fighterKitPlanStep(cfg, nanaIn, st, plan);
        CHECK_EQ(0u, plan.freezePartnerAi);
        CHECK_EQ(0u, plan.writeCount);
    }
}

TEST(fighter_kits_core, luigi_misfire_modes_power_and_cyclone)
{
    FighterKitState st;
    FighterKitPlan plan;
    const VarWrite* w = NULL;

    // Always: LA-Basic[91]=7 only (leaves LA-Bit[113] alone).
    FighterKitsConfig cfg = defaultCfg();
    fighterKitStateReset(st);
    cfg.luigiMisfire = kKitLuigiMisfireAlways;
    fighterKitPlanStep(cfg, mkIn(kKitFtLuigi), st, plan);
    CHECK_EQ(1u, plan.writeCount);
    REQUIRE((w = findWrite(plan, kVarLaBasic, 0x1000005Bu)) != NULL);
    CHECK_EQ(7, w->intVal);
    CHECK(findWriteById(plan, 0x12000071u) == NULL);

    // Never: LA-Basic[91]=6.
    cfg.luigiMisfire = kKitLuigiMisfireNever;
    fighterKitPlanStep(cfg, mkIn(kKitFtLuigi), st, plan);
    CHECK_EQ(1u, plan.writeCount);
    REQUIRE((w = findWrite(plan, kVarLaBasic, 0x1000005Bu)) != NULL);
    CHECK_EQ(6, w->intVal);

    // Stored Ready: LA-Basic[91]=7 AND LA-Bit[113]=false.
    cfg.luigiMisfire = kKitLuigiMisfireStoredReady;
    fighterKitPlanStep(cfg, mkIn(kKitFtLuigi), st, plan);
    CHECK_EQ(2u, plan.writeCount);
    REQUIRE((w = findWrite(plan, kVarLaBasic, 0x1000005Bu)) != NULL);
    CHECK_EQ(7, w->intVal);
    REQUIRE((w = findWrite(plan, kVarLaBit, 0x12000071u)) != NULL);
    CHECK_EQ(0u, w->boolVal);

    // Random 4-7 on resetEdge: writes ONLY on resetEdge, covers all of {4,5,6,7}.
    cfg.luigiMisfire = kKitLuigiMisfireRandom4To7;
    fighterKitStateReset(st);
    fighterKitPlanStep(cfg, mkIn(kKitFtLuigi, game::kStatusWait, 0, 1u), st, plan);
    CHECK_EQ(0u, plan.writeCount);
    CHECK_EQ(0u, plan.luigiRolledCount);

    u8 seenRolls = 0;
    for (u32 i = 0; i < 120u; i++)
    {
        fighterKitPlanStep(cfg, mkIn(kKitFtLuigi, game::kStatusWait, 1, 100u + i), st, plan);
        REQUIRE((w = findWrite(plan, kVarLaBasic, 0x10000035u)) != NULL);
        CHECK_EQ(1, w->intVal);
        REQUIRE((w = findWrite(plan, kVarLaBasic, 0x1000005Bu)) != NULL);
        CHECK(w->intVal >= 4 && w->intVal <= 7);
        CHECK_EQ(static_cast<u8>(w->intVal), plan.luigiRolledCount);
        seenRolls |= static_cast<u8>(1u << (w->intVal - 4));
    }
    CHECK_EQ(0x0Fu, seenRolls);

    // Non-reset frame after roll leaves LA-Basic[91] untouched so Side-B increments naturally.
    fighterKitPlanStep(cfg, mkIn(kKitFtLuigi, game::kStatusWait, 0, 999u), st, plan);
    CHECK(findWriteById(plan, 0x1000005Bu) == NULL);

    // Misfire Power: 27 / 24 / 21 / 18 / 15 -> LA-Basic[92] (0x1000005C).
    cfg = defaultCfg();
    static const s32 kExpectedPwr[5] = { 27, 24, 21, 18, 15 };
    for (int p = 1; p <= 5; p++)
    {
        cfg.luigiMisfirePower = static_cast<u8>(p);
        fighterKitPlanStep(cfg, mkIn(kKitFtLuigi), st, plan);
        CHECK_EQ(1u, plan.writeCount);
        REQUIRE((w = findWrite(plan, kVarLaBasic, 0x1000005Cu)) != NULL);
        CHECK_EQ(kExpectedPwr[p - 1], w->intVal);
    }

    // Cyclone Charge: clears BOTH LA-Bit[61] (0x1200003D) AND LA-Bit[115] (0x12000073).
    cfg = defaultCfg();
    cfg.luigiMisfire = kKitLuigiMisfireStoredReady;
    cfg.luigiMisfirePower = kKitLuigiPower15;
    cfg.luigiCycloneCharge = kKitToggleOn;
    fighterKitPlanStep(cfg, mkIn(kKitFtLuigi), st, plan);
    CHECK_EQ(5u, plan.writeCount);
    REQUIRE((w = findWrite(plan, kVarLaBit, 0x1200003Du)) != NULL);
    CHECK_EQ(0u, w->boolVal);
    REQUIRE((w = findWrite(plan, kVarLaBit, 0x12000073u)) != NULL);
    CHECK_EQ(0u, w->boolVal);
    REQUIRE((w = findWrite(plan, kVarLaBasic, 0x1000005Cu)) != NULL);
    CHECK_EQ(15, w->intVal);
}

TEST(fighter_kits_core, gnw_judge_fixed_random_modes_and_bucket_power)
{
    FighterKitState st;
    FighterKitPlan plan;
    const VarWrite* w = NULL;

    // Fixed 1..9: LA-Basic[67] = n - 1, LA-Basic[68] = n % 9 outside 0x113;
    // during 0x113 (SpecialS), LA-Basic[68] is left untouched.
    FighterKitsConfig cfg = defaultCfg();
    fighterKitStateReset(st);
    for (int j = 1; j <= 9; j++)
    {
        cfg.gnwJudge = static_cast<u8>(j);
        fighterKitPlanStep(cfg, mkIn(kKitFtGameWatch, game::kStatusWait), st, plan);
        CHECK_EQ(2u, plan.writeCount);
        CHECK_EQ(static_cast<u8>(j), plan.gnwActiveJudge);
        REQUIRE((w = findWrite(plan, kVarLaBasic, 0x10000043u)) != NULL);
        CHECK_EQ(j - 1, w->intVal);
        REQUIRE((w = findWrite(plan, kVarLaBasic, 0x10000044u)) != NULL);
        CHECK_EQ(j % 9, w->intVal);
        CHECK(w->intVal != (j - 1));

        fighterKitPlanStep(cfg, mkIn(kKitFtGameWatch, game::kStatusSpecialS), st, plan);
        CHECK_EQ(1u, plan.writeCount);
        REQUIRE((w = findWrite(plan, kVarLaBasic, 0x10000043u)) != NULL);
        CHECK_EQ(j - 1, w->intVal);
        CHECK(findWriteById(plan, 0x10000044u) == NULL);
    }

    // Random Odd: strictly {1, 3, 5, 7, 9}, hits all 5 across resets, latches across frames.
    cfg = defaultCfg();
    cfg.gnwJudge = kKitGnwJudgeRandomOdd;
    fighterKitStateReset(st);
    u16 seenOdd = 0;
    for (u32 i = 0; i < 200u; i++)
    {
        fighterKitPlanStep(cfg, mkIn(kKitFtGameWatch, game::kStatusWait, 1, 700u + i), st, plan);
        CHECK(plan.gnwActiveJudge >= 1u && plan.gnwActiveJudge <= 9u);
        CHECK((plan.gnwActiveJudge & 1u) == 1u);
        seenOdd |= static_cast<u16>(1u << plan.gnwActiveJudge);
    }
    const u16 wantOdd = static_cast<u16>((1u << 1) | (1u << 3) | (1u << 5) | (1u << 7) | (1u << 9));
    CHECK_EQ(wantOdd, seenOdd);
    const u8 latchedOdd = plan.gnwActiveJudge;
    fighterKitPlanStep(cfg, mkIn(kKitFtGameWatch, game::kStatusSpecialS, 0, 1u), st, plan);
    CHECK_EQ(latchedOdd, plan.gnwActiveJudge);
    CHECK(findWriteById(plan, 0x10000044u) == NULL);

    // Switching Random Odd -> Random Even drops stale odd latch until resetEdge.
    cfg.gnwJudge = kKitGnwJudgeRandomEven;
    fighterKitPlanStep(cfg, mkIn(kKitFtGameWatch, game::kStatusWait, 0, 1u), st, plan);
    CHECK_EQ(0u, plan.gnwActiveJudge);
    CHECK_EQ(0u, plan.writeCount);

    // Random Even: strictly {2, 4, 6, 8}, hits all 4 across resets.
    u16 seenEven = 0;
    for (u32 i = 0; i < 200u; i++)
    {
        fighterKitPlanStep(cfg, mkIn(kKitFtGameWatch, game::kStatusWait, 1, 900u + i), st, plan);
        CHECK(plan.gnwActiveJudge >= 2u && plan.gnwActiveJudge <= 8u);
        CHECK((plan.gnwActiveJudge & 1u) == 0u);
        seenEven |= static_cast<u16>(1u << plan.gnwActiveJudge);
    }
    const u16 wantEven = static_cast<u16>((1u << 2) | (1u << 4) | (1u << 6) | (1u << 8));
    CHECK_EQ(wantEven, seenEven);

    // Random Fresh: rolls 1..9 across 300 resets, NEVER repeats immediate previous value!
    cfg.gnwJudge = kKitGnwJudgeRandomFresh;
    fighterKitStateReset(st);
    u16 seenFresh = 0;
    u8 prev = 0;
    for (u32 i = 0; i < 300u; i++)
    {
        // Deliberately reuse a constant seed on half the iterations to verify prngStep advancement.
        const u32 seed = (i < 150u) ? (1000u + i) : 42u;
        fighterKitPlanStep(cfg, mkIn(kKitFtGameWatch, game::kStatusWait, 1, seed), st, plan);
        CHECK(plan.gnwActiveJudge >= 1u && plan.gnwActiveJudge <= 9u);
        if (prev != 0u)
        {
            CHECK(plan.gnwActiveJudge != prev);
        }
        prev = plan.gnwActiveJudge;
        seenFresh |= static_cast<u16>(1u << plan.gnwActiveJudge);
    }
    CHECK_EQ(0x03FEu, seenFresh); // bits 1..9 all set

    // Bucket Power: Low 12 / Mid 24 / Heavy 36 / Max 60 -> LA-Float[20] (0x11000014).
    cfg = defaultCfg();
    static const float kExpectedBp[4] = { 12.0f, 24.0f, 36.0f, 60.0f };
    for (int bp = 1; bp <= 4; bp++)
    {
        cfg.gnwBucketPower = static_cast<u8>(bp);
        fighterKitPlanStep(cfg, mkIn(kKitFtGameWatch), st, plan);
        CHECK_EQ(1u, plan.writeCount);
        REQUIRE((w = findWrite(plan, kVarLaFloat, 0x11000014u)) != NULL);
        CHECK(w->floatVal == kExpectedBp[bp - 1]);
    }
}

TEST(fighter_kits_core, snake_cypher_unlimited_and_decay_levels)
{
    FighterKitsConfig cfg = defaultCfg();
    FighterKitState st;
    fighterKitStateReset(st);
    FighterKitPlan plan;
    const VarWrite* w = NULL;

    // Unlimited: LA-Float[52] = 0.0f AND LA-Bit[61] = false.
    cfg.snakeCypher = kKitSnakeCypherUnlimited;
    fighterKitPlanStep(cfg, mkIn(kKitFtSnake), st, plan);
    CHECK_EQ(2u, plan.writeCount);
    REQUIRE((w = findWrite(plan, kVarLaFloat, 0x11000034u)) != NULL);
    CHECK(w->floatVal == 0.0f);
    REQUIRE((w = findWrite(plan, kVarLaBit, 0x1200003Du)) != NULL);
    CHECK_EQ(0u, w->boolVal);

    // Decay 1..6: LA-Float[52] = 1.0f..6.0f ONLY (LA-Bit[61] left alone).
    for (int d = 1; d <= 6; d++)
    {
        cfg.snakeCypher = static_cast<u8>(kKitSnakeCypherDecay1 + d - 1);
        fighterKitPlanStep(cfg, mkIn(kKitFtSnake), st, plan);
        CHECK_EQ(1u, plan.writeCount);
        REQUIRE((w = findWrite(plan, kVarLaFloat, 0x11000034u)) != NULL);
        CHECK(w->floatVal == static_cast<float>(d));
        CHECK(findWriteById(plan, 0x1200003Du) == NULL);
    }
}

TEST(start_item_core, fighter_mapping_and_peach_turnip_face_coordination)
{
    CHECK_EQ(kStartItemKindLinkBomb, startItemKindForFighter(kStartItemFtLink));
    CHECK_EQ(kStartItemKindBanana, startItemKindForFighter(kStartItemFtDiddy));
    CHECK_EQ(kStartItemKindPeachTurnip, startItemKindForFighter(kStartItemFtPeach));
    CHECK_EQ(kStartItemKindSnakeGrenade, startItemKindForFighter(kStartItemFtSnake));
    CHECK(startItemFighterSupported(kStartItemFtLink));
    CHECK(startItemFighterSupported(kStartItemFtDiddy));
    CHECK(startItemFighterSupported(kStartItemFtPeach));
    CHECK(startItemFighterSupported(kStartItemFtSnake));

    // Non-supported fighters (Mario, Fox, R.O.B., Toon Link) never map to an item.
    CHECK_EQ(kStartItemKindNone, startItemKindForFighter(0x00));
    CHECK_EQ(kStartItemKindNone, startItemKindForFighter(0x07));
    CHECK_EQ(kStartItemKindNone, startItemKindForFighter(0x23));
    CHECK_EQ(kStartItemKindNone, startItemKindForFighter(0x29));
    CHECK(!startItemFighterSupported(0x07));

    // Peach Turnip face override coordination across Default, 8 faces, Mr. Saturn, and invalid.
    static const s8 kPowers[8] = { 2, 2, 2, 2, 2, 6, 12, 22 };
    StartItemState st;
    StartItemAction act;
    for (u8 choice = 0; choice < kStartItemTurnipCount + 2u; choice++)
    {
        startItemCoreReset(st);
        StartItemConfig cfg = defaultItemCfg(1);
        cfg.peachTurnipChoice = choice;
        StartItemFrameIn in = mkItemIn(kStartItemFtPeach, game::kStatusWait);
        in.resetEdge = 1;
        startItemCoreStep(st, cfg, in, act);
        CHECK_EQ(1u, act.requestSpawn);
        CHECK_EQ(kStartItemKindPeachTurnip, act.spawnKind);
        if (choice >= kStartItemTurnipSmile && choice <= kStartItemTurnipStitchFace)
        {
            CHECK_EQ(1u, act.applyTurnipFace);
            CHECK_EQ(static_cast<s8>(choice - 1), act.turnipFace);
            CHECK_EQ(kPowers[choice - 1], act.turnipPower);
        }
        else
        {
            CHECK_EQ(0u, act.applyTurnipFace);
            CHECK_EQ(-1, act.turnipFace);
            CHECK_EQ(0, act.turnipPower);
        }
    }
}

TEST(start_item_core, edges_suppressions_and_already_holding_disarm)
{
    StartItemState st;
    StartItemConfig cfg = defaultItemCfg(1);
    StartItemAction act;

    // Idle without an arming edge does not spuriously spawn.
    startItemCoreReset(st);
    startItemCoreStep(st, cfg, mkItemIn(kStartItemFtLink), act);
    CHECK_EQ(0u, act.requestSpawn);
    CHECK_EQ(static_cast<u8>(kStartItemFsmIdle), st.fsmState);

    // respawnEdge while outOfPlay arms FSM, suppresses without burning retries,
    // then spawns cleanly on first safe frame.
    StartItemFrameIn in = mkItemIn(kStartItemFtDiddy, game::kStatusRebirth);
    in.respawnEdge = 1;
    in.outOfPlay = 1;
    startItemCoreStep(st, cfg, in, act);
    CHECK_EQ(0u, act.requestSpawn);
    CHECK_EQ(1u, act.suppressed);
    CHECK_EQ(static_cast<u8>(kStartItemSuppressOutOfPlay), act.suppressReason);
    CHECK_EQ(static_cast<u8>(kStartItemFsmArmed), st.fsmState);
    CHECK_EQ(0u, st.retryCount);

    // Suppression across Grab, Hurt, hitstun, and Special keeps FSM Armed with 0 retries burned.
    struct SuppressCase {
        s16 status;
        s16 hitstun;
        u8 hurtFlag;
        u8 expectReason;
    };
    static const SuppressCase kCases[] = {
        { game::kStatusDead, 0, 0, kStartItemSuppressOutOfPlay },
        { game::kStatusEntry, 0, 0, kStartItemSuppressOutOfPlay },
        { game::kStatusStandby, 0, 0, kStartItemSuppressOutOfPlay },
        { game::kStatusCatch, 0, 0, kStartItemSuppressGrab },
        { game::kStatusThrow, 0, 0, kStartItemSuppressGrab },
        { game::kStatusCaptureWait, 0, 0, kStartItemSuppressGrab },
        { game::kStatusAirLasso, 0, 0, kStartItemSuppressGrab },
        { game::kStatusDamageAir, 0, 0, kStartItemSuppressHurt },
        { game::kStatusDownWait, 0, 0, kStartItemSuppressHurt },
        { game::kStatusBury, 0, 0, kStartItemSuppressHurt },
        { game::kStatusWait, 12, 0, kStartItemSuppressHurt },
        { game::kStatusWait, 0, 1, kStartItemSuppressHurt },
        { game::kStatusSpecialN, 0, 0, kStartItemSuppressSpecial },
        { game::kStatusSpecialLw, 0, 0, kStartItemSuppressSpecial },
        { game::kStatusFinal, 0, 0, kStartItemSuppressSpecial },
        { 0x11E, 0, 0, kStartItemSuppressSpecial }
    };
    for (int i = 0; i < static_cast<int>(sizeof(kCases) / sizeof(kCases[0])); i++)
    {
        in = mkItemIn(kStartItemFtDiddy, kCases[i].status);
        in.hitstun = kCases[i].hitstun;
        in.hurtOrGrabbed = kCases[i].hurtFlag;
        startItemCoreStep(st, cfg, in, act);
        CHECK_EQ(0u, act.requestSpawn);
        CHECK_EQ(1u, act.suppressed);
        CHECK_EQ(kCases[i].expectReason, act.suppressReason);
        CHECK_EQ(static_cast<u8>(kStartItemFsmArmed), st.fsmState);
        CHECK_EQ(0u, st.retryCount);
    }

    // First safe Wait frame fires Banana spawn!
    startItemCoreStep(st, cfg, mkItemIn(kStartItemFtDiddy, game::kStatusWait), act);
    CHECK_EQ(1u, act.requestSpawn);
    CHECK_EQ(kStartItemKindBanana, act.spawnKind);
    startItemCoreNotifySpawnOk(st, kStartItemKindBanana, false);
    CHECK_EQ(static_cast<u8>(kStartItemFsmIdle), st.fsmState);
    CHECK_EQ(1u, st.totalSpawnSuccesses);

    // Already holding item on resetEdge suppresses AND disarms so dropping it later does not spawn.
    in = mkItemIn(kStartItemFtSnake, game::kStatusWait);
    in.resetEdge = 1;
    in.holdingItem = 1;
    startItemCoreStep(st, cfg, in, act);
    CHECK_EQ(0u, act.requestSpawn);
    CHECK_EQ(1u, act.suppressed);
    CHECK_EQ(static_cast<u8>(kStartItemSuppressHolding), act.suppressReason);
    CHECK_EQ(static_cast<u8>(kStartItemFsmIdle), st.fsmState);

    in = mkItemIn(kStartItemFtSnake, game::kStatusWait);
    in.holdingItem = 0;
    startItemCoreStep(st, cfg, in, act);
    CHECK_EQ(0u, act.requestSpawn);
}

TEST(start_item_core, retry_cap_cooldown_and_zero_infinite_spin)
{
    StartItemState st;
    startItemCoreReset(st);
    StartItemConfig cfg = defaultItemCfg(1);
    cfg.maxRetries = 3;
    cfg.retryCooldownFrames = 4;
    StartItemAction act;

    // Arm via resetEdge on Link.
    StartItemFrameIn in = mkItemIn(kStartItemFtLink, game::kStatusWait);
    in.resetEdge = 1;
    startItemCoreStep(st, cfg, in, act);
    CHECK_EQ(1u, act.requestSpawn);
    CHECK_EQ(kStartItemKindLinkBomb, act.spawnKind);
    startItemCoreNotifySpawnFailed(st, cfg, kStartItemKindLinkBomb, true);
    CHECK_EQ(1u, st.retryCount);
    CHECK_EQ(static_cast<u8>(kStartItemFsmCooldown), st.fsmState);

    // Exact 4-frame cooldown gap: frames 1..3 suppressed, frame 4 retries!
    in = mkItemIn(kStartItemFtLink, game::kStatusWait);
    for (int f = 1; f <= 3; f++)
    {
        startItemCoreStep(st, cfg, in, act);
        CHECK_EQ(0u, act.requestSpawn);
        CHECK_EQ(static_cast<u8>(kStartItemSuppressCooldown), act.suppressReason);
    }
    startItemCoreStep(st, cfg, in, act);
    CHECK_EQ(1u, act.requestSpawn);
    startItemCoreNotifySpawnFailed(st, cfg, kStartItemKindLinkBomb, true);
    CHECK_EQ(2u, st.retryCount);

    // Second cooldown -> 3rd and final attempt fails -> Exhausted!
    for (int f = 1; f <= 3; f++)
    {
        startItemCoreStep(st, cfg, in, act);
        CHECK_EQ(0u, act.requestSpawn);
    }
    startItemCoreStep(st, cfg, in, act);
    CHECK_EQ(1u, act.requestSpawn);
    startItemCoreNotifySpawnFailed(st, cfg, kStartItemKindLinkBomb, true);
    CHECK_EQ(3u, st.retryCount);
    CHECK_EQ(static_cast<u8>(kStartItemFsmExhausted), st.fsmState);

    // 500 frames in Exhausted state NEVER spin or request another spawn!
    for (int f = 0; f < 500; f++)
    {
        startItemCoreStep(st, cfg, in, act);
        CHECK_EQ(0u, act.requestSpawn);
        CHECK_EQ(static_cast<u8>(kStartItemSuppressExhausted), act.suppressReason);
    }
    CHECK_EQ(3u, st.totalSpawnRequests);
    CHECK_EQ(3u, st.totalSpawnFailures);

    // New swapEdge re-arms and succeeds cleanly.
    in.swapEdge = 1;
    startItemCoreStep(st, cfg, in, act);
    CHECK_EQ(1u, act.requestSpawn);
    CHECK_EQ(0u, st.retryCount);
    startItemCoreNotifySpawnOk(st, kStartItemKindLinkBomb, true);
    CHECK_EQ(static_cast<u8>(kStartItemFsmIdle), st.fsmState);

    // Implicit failure path (caller forgets to call NotifySpawnFailed) still bounds retries!
    startItemCoreReset(st);
    cfg.maxRetries = 2;
    cfg.retryCooldownFrames = 3;
    in = mkItemIn(kStartItemFtSnake, game::kStatusWait);
    in.resetEdge = 1;
    int reqCount = 0;
    for (int f = 0; f < 60; f++)
    {
        in.resetEdge = (f == 0) ? 1 : 0;
        startItemCoreStep(st, cfg, in, act);
        if (act.requestSpawn != 0)
        {
            reqCount++;
        }
    }
    CHECK_EQ(2, reqCount);
    CHECK_EQ(static_cast<u8>(kStartItemFsmExhausted), st.fsmState);
}

TEST(start_item_core, temp_archive_release_predicate_and_leak_prevention)
{
    StartItemState st;
    StartItemConfig cfg = defaultItemCfg(1);
    StartItemAction act;

    // 1. Native/Common archive (usedTempArchive = false) NEVER triggers Temp release.
    startItemCoreReset(st);
    StartItemFrameIn in = mkItemIn(kStartItemFtPeach, game::kStatusWait);
    in.resetEdge = 1;
    startItemCoreStep(st, cfg, in, act);
    CHECK_EQ(1u, act.requestSpawn);
    startItemCoreNotifySpawnOk(st, kStartItemKindPeachTurnip, false);
    CHECK(!startItemShouldReleaseTempArchive(st, true, kStartItemFtPeach, false));
    CHECK(!startItemShouldReleaseTempArchive(st, false, kStartItemFtPeach, false));
    CHECK(!startItemShouldReleaseTempArchive(st, true, 0x07, true));

    // 2. Tracked Temp archive stays cached across resets for the same fighter.
    startItemCoreReset(st);
    in = mkItemIn(kStartItemFtLink, game::kStatusWait);
    in.resetEdge = 1;
    startItemCoreStep(st, cfg, in, act);
    startItemCoreNotifySpawnOk(st, kStartItemKindLinkBomb, true);
    CHECK(!startItemShouldReleaseTempArchive(st, true, kStartItemFtLink, false));
    CHECK(!startItemCanSafeReleaseTempNow(st, true, kStartItemFtLink, 0, false));

    // 3. Swapping Link -> Snake triggers Temp release for Link Bomb (0x55) AND spawns Snake Grenade (0x59).
    in = mkItemIn(kStartItemFtSnake, game::kStatusWait);
    in.swapEdge = 1;
    startItemCoreStep(st, cfg, in, act);
    CHECK_EQ(1u, act.releaseTempArchive);
    CHECK_EQ(kStartItemKindLinkBomb, act.releaseTempKind);
    CHECK_EQ(1u, act.requestSpawn);
    CHECK_EQ(kStartItemKindSnakeGrenade, act.spawnKind);
    startItemCoreNotifyTempReleased(st);
    startItemCoreNotifySpawnOk(st, kStartItemKindSnakeGrenade, true);
    CHECK(!startItemShouldReleaseTempArchive(st, true, kStartItemFtSnake, false));

    // 4. Disabling Start Holding Item triggers Temp release; CanSafeReleaseTempNow respects live instances.
    CHECK(startItemShouldReleaseTempArchive(st, false, kStartItemFtSnake, false));
    CHECK(!startItemCanSafeReleaseTempNow(st, false, kStartItemFtSnake, 1, false));
    CHECK(startItemCanSafeReleaseTempNow(st, false, kStartItemFtSnake, 0, false));
    CHECK(startItemCanSafeReleaseTempNow(st, true, kStartItemFtSnake, 1, true)); // detaching always releases

    cfg.enabled = 0;
    in = mkItemIn(kStartItemFtSnake, game::kStatusWait);
    startItemCoreStep(st, cfg, in, act);
    CHECK_EQ(1u, act.releaseTempArchive);
    CHECK_EQ(kStartItemKindSnakeGrenade, act.releaseTempKind);
    CHECK_EQ(0u, act.requestSpawn);
    startItemCoreNotifyTempReleased(st);

    // 5. Failed spawn after Temp preload still tracks and releases on swap to non-item fighter (Fox) or detach.
    cfg.enabled = 1;
    in = mkItemIn(kStartItemFtLink, game::kStatusWait);
    in.resetEdge = 1;
    startItemCoreStep(st, cfg, in, act);
    startItemCoreNotifySpawnFailed(st, cfg, kStartItemKindLinkBomb, true);
    CHECK(startItemShouldReleaseTempArchive(st, true, 0x07 /* Fox */, false));
    CHECK(startItemShouldReleaseTempArchive(st, true, kStartItemFtLink, true /* detaching */));
}

TEST(start_item_core, universal_override_arms_all_fighters_and_keeps_temp_archive_alive)
{
    StartItemState st;
    StartItemConfig cfg = defaultItemCfg(1);
    StartItemAction act;

    // Non-signature fighters (e.g. Fox 0x06, Mario 0x00, Marth 0x11) arm and spawn when
    // given a resolved universal overrideKind (e.g. Banana 0x02 or Bob-omb 0x06).
    static const s16 kNonSigFighters[] = { 0x00, 0x06, 0x11, 0x26, 0x2F };
    for (int i = 0; i < 5; i++)
    {
        startItemCoreReset(st);
        StartItemFrameIn in = mkItemIn(kNonSigFighters[i], game::kStatusWait);
        in.resetEdge = 1;
        startItemCoreStep(st, cfg, in, act, 0x06 /* Bob-omb */);
        CHECK_EQ(1u, act.requestSpawn);
        CHECK_EQ(static_cast<s16>(0x06), act.spawnKind);
        CHECK_EQ(0u, act.releaseTempArchive);
        startItemCoreNotifySpawnOk(st, 0x06, true);

        // Frame 2 with the same overrideKind MUST NOT release the tracked Temp archive!
        in.resetEdge = 0;
        in.holdingItem = 1;
        startItemCoreStep(st, cfg, in, act, 0x06);
        CHECK_EQ(0u, act.releaseTempArchive);
        CHECK_EQ(0u, act.requestSpawn);
    }

    // Signature fighters (Link/Peach/Diddy/Snake) holding a universal override item (e.g. Bob-omb 0x06)
    // must NOT have their Temp archive GC'd on frame 2, and MUST release it when switching item choice!
    static const s16 kSigFighters[] = { kStartItemFtLink, kStartItemFtPeach, kStartItemFtDiddy, kStartItemFtSnake };
    for (int i = 0; i < 4; i++)
    {
        startItemCoreReset(st);
        StartItemFrameIn in = mkItemIn(kSigFighters[i], game::kStatusWait);
        in.resetEdge = 1;
        startItemCoreStep(st, cfg, in, act, 0x06 /* Bob-omb */);
        CHECK_EQ(1u, act.requestSpawn);
        CHECK_EQ(static_cast<s16>(0x06), act.spawnKind);
        startItemCoreNotifySpawnOk(st, 0x06, true);

        // Frame 2: same overrideKind (0x06) keeps Temp archive alive.
        in.resetEdge = 0;
        in.holdingItem = 1;
        startItemCoreStep(st, cfg, in, act, 0x06);
        CHECK_EQ(0u, act.releaseTempArchive);
        CHECK(!startItemShouldReleaseTempArchive(st, true, kSigFighters[i], false, 0x06));

        // Frame 3: switching overrideKind to Home-Run Bat (0x21) or back to Auto releases Bob-omb Temp archive.
        startItemCoreStep(st, cfg, in, act, 0x21);
        CHECK_EQ(1u, act.releaseTempArchive);
        CHECK_EQ(static_cast<s16>(0x06), act.releaseTempKind);
        startItemCoreNotifyTempReleased(st);
    }
}

TEST(fighter_kits_core, kirby_copy_kind_filter_and_status_guards)
{
    CHECK(fighterHasKitSupport(kKitFtKirby));

    // Reject self (Kirby), Pokemon Trainer background, unused slots, Alloys, and out-of-range kinds.
    static const int kRejected[] = { -1, 0x05, 0x1C, 0x28, 0x2A, 0x2B, 0x32, 0x33, 0x34, 0x35, 0x37, 0x7F };
    for (int i = 0; i < static_cast<int>(sizeof(kRejected) / sizeof(kRejected[0])); i++)
    {
        CHECK(!kirbyCopyKindAllowed(kRejected[i]));
    }

    // Allow playable cast including clones, transforms, IC, and all 6 full-body swap fighters.
    static const int kAllowed[] = {
        0x00, 0x01, 0x06, 0x0D, 0x0E, 0x0F, 0x10, 0x12, 0x13, 0x19, 0x1D, 0x1E, 0x1F,
        0x25, 0x26, 0x27, 0x2D, 0x2E, 0x30, 0x31
    };
    for (int i = 0; i < static_cast<int>(sizeof(kAllowed) / sizeof(kAllowed[0])); i++)
    {
        CHECK(kirbyCopyKindAllowed(kAllowed[i]));
    }

    // Exactly the 6 FT_KIRBY.REL full-body swap fighters match kirbyCopyUsesFullBodySwap.
    for (int k = -1; k <= kKirbyFtKindCount; k++)
    {
        const bool wantFull = (k == 0x01 || k == 0x12 || k == 0x13 || k == 0x19 || k == 0x25 || k == 0x2E);
        CHECK_EQ(wantFull, kirbyCopyUsesFullBodySwap(k));
    }

    // Unsafe statuses block copy mutations; normal play statuses allow them.
    CHECK(kirbyStatusBlocksCopyChange(-1));
    CHECK(kirbyStatusBlocksCopyChange(game::kStatusEntry));
    CHECK(kirbyStatusBlocksCopyChange(game::kStatusDead));
    CHECK(kirbyStatusBlocksCopyChange(game::kStatusRebirth));
    CHECK(kirbyStatusBlocksCopyChange(game::kStatusStandby));
    CHECK(kirbyStatusBlocksCopyChange(game::kStatusAppeal));
    CHECK(kirbyStatusBlocksCopyChange(game::kStatusSmashAppeal));
    CHECK(kirbyStatusBlocksCopyChange(game::kStatusCaptureWait));
    CHECK(kirbyStatusBlocksCopyChange(game::kStatusDamageFly));
    CHECK(kirbyStatusBlocksCopyChange(game::kStatusCaptureWaitYoshi));
    CHECK(kirbyStatusBlocksCopyChange(game::kStatusSpecialN));
    CHECK(kirbyStatusBlocksCopyChange(game::kStatusSpecialLw));
    CHECK(kirbyStatusBlocksCopyChange(game::kStatusFinal));
    CHECK(kirbyStatusBlocksCopyChange(kKirbyStatusSpecFirst));
    CHECK(kirbyStatusBlocksCopyChange(0x145)); // copy-special mid-range
    CHECK(kirbyStatusBlocksCopyChange(kKirbyStatusSpecLast));

    CHECK(!kirbyStatusBlocksCopyChange(game::kStatusWait));
    CHECK(!kirbyStatusBlocksCopyChange(game::kStatusDash));
    CHECK(!kirbyStatusBlocksCopyChange(game::kStatusFall));
    CHECK(!kirbyStatusBlocksCopyChange(game::kStatusGuard));
    CHECK(!kirbyStatusBlocksCopyChange(game::kStatusAttack));
    CHECK(!kirbyStatusBlocksCopyChange(game::kStatusAttackAir));
}

TEST(fighter_kits_core, kirby_copy_opponent_selection_2p_mirror_and_4p)
{
    s16 kind = -1, slot = -1;

    // 1. P1 Kirby vs CPU Fox -> Fox (slot 1); CPU Kirby vs P1 Fox -> Fox (slot 0).
    KirbyCopyCandidate p1vCpu[2] = {
        { 0, kKitFtKirby, 0, 0, 0 },
        { 1, 0x06 /* Fox */, 1, 1, 0 }
    };
    CHECK(kirbyCopyPickOpponent(0, 0, p1vCpu, 2, kind, slot));
    CHECK_EQ(static_cast<s16>(0x06), kind);
    CHECK_EQ(static_cast<s16>(1), slot);

    KirbyCopyCandidate cpuVP1[2] = {
        { 0, 0x06 /* Fox */, 0, 0, 0 },
        { 1, kKitFtKirby, 1, 1, 0 }
    };
    CHECK(kirbyCopyPickOpponent(1, 1, cpuVP1, 2, kind, slot));
    CHECK_EQ(static_cast<s16>(0x06), kind);
    CHECK_EQ(static_cast<s16>(0), slot);

    // 2. Kirby vs Kirby mirror -> clean no-op.
    KirbyCopyCandidate mirror[2] = {
        { 0, kKitFtKirby, 0, 0, 0 },
        { 1, kKitFtKirby, 1, 1, 0 }
    };
    CHECK(!kirbyCopyPickOpponent(0, 0, mirror, 2, kind, slot));
    CHECK_EQ(static_cast<s16>(-1), kind);
    CHECK_EQ(static_cast<s16>(-1), slot);

    // 3. 4P mixed: P1 Fox, P2 Kirby, CPU1 Kirby, CPU2 Marth -> P2 Kirby prefers opposite side (CPU2 Marth).
    KirbyCopyCandidate fourP[4] = {
        { 0, 0x06 /* Fox */, 0, 0, 0 },
        { 1, kKitFtKirby, 1, 0, 0 },
        { 2, kKitFtKirby, 2, 1, 0 },
        { 3, 0x11 /* Marth */, 3, 1, 0 }
    };
    CHECK(kirbyCopyPickOpponent(1, 0, fourP, 4, kind, slot));
    CHECK_EQ(static_cast<s16>(0x11), kind);
    CHECK_EQ(static_cast<s16>(3), slot);

    // 4. 4P fallback: opposite side all Kirbys -> falls back to lowest other copyable fighter (P1 Fox).
    fourP[3].ftKind = kKitFtKirby;
    CHECK(kirbyCopyPickOpponent(1, 0, fourP, 4, kind, slot));
    CHECK_EQ(static_cast<s16>(0x06), kind);
    CHECK_EQ(static_cast<s16>(0), slot);

    // 5. Rejects uncopyable opponent (Alloy / invalid slotNo).
    KirbyCopyCandidate badOpp[2] = {
        { 0, kKitFtKirby, 0, 0, 0 },
        { 1, 0x32 /* Alloy Red */, 1, 1, 0 }
    };
    CHECK(!kirbyCopyPickOpponent(0, 0, badOpp, 2, kind, slot));
    badOpp[1].ftKind = 0x06;
    badOpp[1].slotNo = -1;
    CHECK(!kirbyCopyPickOpponent(0, 0, badOpp, 2, kind, slot));
}

TEST(fighter_kits_core, kirby_copy_plan_transitions_safety_and_resource_gating)
{
    KirbyCopyState st;
    kirbyCopyStateReset(st);
    KirbyCopyAction act;

    KirbyCopyFrameIn in;
    memset(&in, 0, sizeof(in));
    in.status = game::kStatusWait;
    in.wantCopyKind = 0x06; // Fox
    in.wantOppSlotNo = 1;
    in.liveCopyKind = -1;
    in.liveOppSlotNo = -1;
    in.liveAbilityKind = -1;
    in.mode = kKitKirbyCopyDefault;
    in.liveHasCopy = 0;
    in.resourceReady = 1;

    // 1. Default leaves vanilla and manually-inhaled hats completely untouched.
    kirbyCopyPlanStep(in, st, act);
    CHECK_EQ(static_cast<u8>(kKirbyActNone), act.kind);
    in.liveHasCopy = 1;
    in.liveCopyKind = 0x06;
    in.liveOppSlotNo = 1;
    in.liveAbilityKind = 0x06;
    kirbyCopyPlanStep(in, st, act);
    CHECK_EQ(static_cast<u8>(kKirbyActNone), act.kind);

    // 2. Corrupt mode byte clamps safely to Default (no action).
    in.mode = 0xFF;
    kirbyCopyPlanStep(in, st, act);
    CHECK_EQ(static_cast<u8>(kKirbyActNone), act.kind);

    // 3. Hatless -> Opponent emits Setup (and respects Entry / outOfPlay / hitstun / resourceReady gates).
    kirbyCopyStateReset(st);
    in.mode = kKitKirbyCopyOpponent;
    in.liveHasCopy = 0;
    in.liveCopyKind = -1;
    in.liveOppSlotNo = -1;
    in.liveAbilityKind = -1;

    in.status = game::kStatusEntry;
    kirbyCopyPlanStep(in, st, act);
    CHECK_EQ(static_cast<u8>(kKirbyActNone), act.kind);

    in.status = game::kStatusWait;
    in.resourceReady = 0;
    kirbyCopyPlanStep(in, st, act);
    CHECK_EQ(static_cast<u8>(kKirbyActNone), act.kind);

    in.resourceReady = 1;
    in.hurtOrGrabbed = 1;
    kirbyCopyPlanStep(in, st, act);
    CHECK_EQ(static_cast<u8>(kKirbyActNone), act.kind);

    in.hurtOrGrabbed = 0;
    kirbyCopyPlanStep(in, st, act);
    CHECK_EQ(static_cast<u8>(kKirbyActSetup), act.kind);
    CHECK_EQ(static_cast<s16>(0x06), act.copyKind);
    CHECK_EQ(static_cast<s16>(1), act.oppSlotNo);

    // 4. Steady-state matching hat is a clean no-op.
    in.liveHasCopy = 1;
    in.liveCopyKind = 0x06;
    in.liveOppSlotNo = 1;
    in.liveAbilityKind = 0x06;
    kirbyCopyPlanStep(in, st, act);
    CHECK_EQ(static_cast<u8>(kKirbyActNone), act.kind);

    // 5. Opponent transform (e.g. Zelda -> Sheik) defers if resourceReady==0 without cancelling old hat,
    //    then emits CancelAndSetup once ready so changeCopy never leaks the previous ability.
    in.wantCopyKind = 0x0E; // Sheik
    in.resourceReady = 0;
    kirbyCopyPlanStep(in, st, act);
    CHECK_EQ(static_cast<u8>(kKirbyActNone), act.kind);

    in.resourceReady = 1;
    kirbyCopyPlanStep(in, st, act);
    CHECK_EQ(static_cast<u8>(kKirbyActCancelAndSetup), act.kind);
    CHECK_EQ(static_cast<s16>(0x0E), act.copyKind);
    CHECK_EQ(static_cast<s16>(1), act.oppSlotNo);

    // 6. Opponent -> Default during copy-special defers Cancel until safe status, then cancels once.
    in.liveCopyKind = 0x0E;
    in.liveAbilityKind = 0x0E;
    in.mode = kKitKirbyCopyDefault;
    in.status = 0x145; // active copy-special
    kirbyCopyPlanStep(in, st, act);
    CHECK_EQ(static_cast<u8>(kKirbyActNone), act.kind);
    CHECK_EQ(1u, st.pendingCancel);

    in.status = game::kStatusWait;
    kirbyCopyPlanStep(in, st, act);
    CHECK_EQ(static_cast<u8>(kKirbyActCancel), act.kind);
    CHECK_EQ(0u, st.pendingCancel);

    // Next frame after cancel: remains no-op even if Kirby later inhales a new hat manually.
    kirbyCopyPlanStep(in, st, act);
    CHECK_EQ(static_cast<u8>(kKirbyActNone), act.kind);
}
