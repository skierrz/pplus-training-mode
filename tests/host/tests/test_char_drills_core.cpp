// Host unit tests for core Character Training pure-C++03 drill cores:
//   - src/extra/char_drill_common_core.h
//   - src/extra/char_drill_luigi_misfire_core.h
//   - src/extra/char_drill_ic_handoff_core.h
//   - src/extra/char_drill_bomb_recovery_core.h
//   - src/extra/char_drill_pkt2_core.h
//   - src/extra/char_drill_yoshi_armor_core.h
#include <string.h>

#include "extra/char_drill_bomb_recovery_core.h"
#include "extra/char_drill_common_core.h"
#include "extra/char_drill_ic_handoff_core.h"
#include "extra/char_drill_luigi_misfire_core.h"
#include "extra/char_drill_pkt2_core.h"
#include "extra/char_drill_yoshi_armor_core.h"
#include "extra/fighter_tech_overlay_core.h"
#include "host/test.h"

using namespace tm;
using namespace tm::extra;

namespace {
    static StageGeometry makePs2Stage()
    {
        StageGeometry g;
        memset(&g, 0, sizeof(g));
        g.blast.left = -230.0f;
        g.blast.right = 230.0f;
        g.blast.top = 180.0f;
        g.blast.bottom = -111.0f;
        g.blast.valid = true;
        g.floor.leftX = -87.75f;
        g.floor.rightX = 87.75f;
        g.floor.leftY = 0.0f;
        g.floor.rightY = 0.0f;
        g.floor.centerY = 0.0f;
        g.floor.valid = true;
        g.hasLedges = true;
        g.leftLedge.x = -87.75f;
        g.leftLedge.y = 0.0f;
        g.leftLedge.dir = 1.0f;
        g.rightLedge.x = 87.75f;
        g.rightLedge.y = 0.0f;
        g.rightLedge.dir = -1.0f;
        g.hasWall[0] = true;
        g.hasWall[1] = true;
        g.wallXAtMid[0] = -84.0f;
        g.wallXAtMid[1] = 84.0f;
        g.wallBottomY[0] = -48.0f;
        g.wallBottomY[1] = -48.0f;
        return g;
    }

    static StageGeometry makeBattlefieldStage()
    {
        StageGeometry g;
        memset(&g, 0, sizeof(g));
        g.blast.left = -224.0f;
        g.blast.right = 224.0f;
        g.blast.top = 200.0f;
        g.blast.bottom = -108.0f;
        g.blast.valid = true;
        g.floor.leftX = -68.4f;
        g.floor.rightX = 68.4f;
        g.floor.leftY = 0.0f;
        g.floor.rightY = 0.0f;
        g.floor.centerY = 0.0f;
        g.floor.valid = true;
        g.hasLedges = true;
        g.leftLedge.x = -68.4f;
        g.leftLedge.y = 0.0f;
        g.leftLedge.dir = 1.0f;
        g.rightLedge.x = 68.4f;
        g.rightLedge.y = 0.0f;
        g.rightLedge.dir = -1.0f;
        g.hasWall[0] = false;
        g.hasWall[1] = false;
        return g;
    }

    static float makeQuietNan()
    {
        u32 bits = 0x7FC00000u;
        float out = 0.0f;
        memcpy(&out, &bits, sizeof(out));
        return out;
    }

    static float makePosInf()
    {
        u32 bits = 0x7F800000u;
        float out = 0.0f;
        memcpy(&out, &bits, sizeof(out));
        return out;
    }

    static void addEv(CharDrillStatusEvent* evs, u8& count, s16 status, s16 prev, s16 motion, u8 air)
    {
        if (count < kCharMaxEvents)
        {
            evs[count].status = status;
            evs[count].prev = prev;
            evs[count].motionKind = motion;
            evs[count].airborne = air;
            evs[count].pad = 0u;
            count++;
        }
    }

    static bool strContains(const char* haystack, const char* needle)
    {
        return haystack != NULL && needle != NULL && strstr(haystack, needle) != NULL;
    }
}

TEST(char_drills, catalog_all_9_drills_and_11_eligible_fighters)
{
    // All 11 eligible fighters (+ Nana 0x10 partner alias) map to their exact launch drill.
    CHECK_EQ(kCharDrillSnakeC4, charDrillDefaultForFighter(kCdFtSnake));
    CHECK_EQ(kCharDrillOlimarPikmin, charDrillDefaultForFighter(kCdFtOlimar));
    CHECK_EQ(kCharDrillWolfFlash, charDrillDefaultForFighter(kCdFtWolf));
    CHECK_EQ(kCharDrillLucarioAsc, charDrillDefaultForFighter(kCdFtLucario));
    CHECK_EQ(kCharDrillLuigiMisfire, charDrillDefaultForFighter(kCdFtLuigi));
    CHECK_EQ(kCharDrillIcHandoff, charDrillDefaultForFighter(kCdFtPopo));
    CHECK_EQ(kCharDrillIcHandoff, charDrillDefaultForFighter(kCdFtNana));
    CHECK_EQ(kCharDrillBombRecovery, charDrillDefaultForFighter(kCdFtLink));
    CHECK_EQ(kCharDrillBombRecovery, charDrillDefaultForFighter(kCdFtToonLink));
    CHECK_EQ(kCharDrillPkt2Recovery, charDrillDefaultForFighter(kCdFtNess));
    CHECK_EQ(kCharDrillPkt2Recovery, charDrillDefaultForFighter(kCdFtLucas));
    CHECK_EQ(kCharDrillYoshiArmor, charDrillDefaultForFighter(kCdFtYoshi));

    static const int kEligible[] = {
        kCdFtSnake, kCdFtOlimar, kCdFtWolf, kCdFtLucario, kCdFtLuigi,
        kCdFtPopo, kCdFtNana, kCdFtLink, kCdFtToonLink, kCdFtNess, kCdFtLucas, kCdFtYoshi
    };
    for (unsigned i = 0; i < sizeof(kEligible) / sizeof(kEligible[0]); i++)
    {
        CHECK(charDrillEligibleFtKind(kEligible[i]));
        CHECK(charDrillMatchesFighter(charDrillDefaultForFighter(kEligible[i]), kEligible[i]));
    }

    static const int kIneligible[] = { -1, 0x01, 0x03, 0x05, 0x07, 0x09, 0x11, 0x26, 0x27, 0xFF };
    for (unsigned i = 0; i < sizeof(kIneligible) / sizeof(kIneligible[0]); i++)
    {
        CHECK(!charDrillEligibleFtKind(kIneligible[i]));
        CHECK_EQ(kCharDrillNone, charDrillDefaultForFighter(kIneligible[i]));
    }

    // Verify metadata for all 9 core character drills: archetypes, CPU flags, plain Smash titles.
    CHECK_EQ(kCharArchE1, charDrillMeta(kCharDrillSnakeC4).archetype);
    CHECK_EQ(kCharArchE4, charDrillMeta(kCharDrillOlimarPikmin).archetype);
    CHECK_EQ(kCharArchE2, charDrillMeta(kCharDrillWolfFlash).archetype);
    CHECK_EQ(kCharArchE4, charDrillMeta(kCharDrillLucarioAsc).archetype);
    CHECK_EQ(kCharArchE4, charDrillMeta(kCharDrillLuigiMisfire).archetype);
    CHECK_EQ(kCharArchE4, charDrillMeta(kCharDrillIcHandoff).archetype);
    CHECK_EQ(kCharArchE1, charDrillMeta(kCharDrillBombRecovery).archetype);
    CHECK_EQ(kCharArchE1, charDrillMeta(kCharDrillPkt2Recovery).archetype);
    CHECK_EQ(kCharArchE3, charDrillMeta(kCharDrillYoshiArmor).archetype);

    CHECK_EQ(0u, charDrillMeta(kCharDrillLuigiMisfire).requiresCpu);
    CHECK_EQ(1u, charDrillMeta(kCharDrillIcHandoff).requiresCpu);
    CHECK_EQ(0u, charDrillMeta(kCharDrillBombRecovery).requiresCpu);
    CHECK_EQ(0u, charDrillMeta(kCharDrillPkt2Recovery).requiresCpu);
    CHECK_EQ(1u, charDrillMeta(kCharDrillYoshiArmor).requiresCpu);

    for (int id = 1; id < kCharDrillCount; id++)
    {
        const CharDrillMeta& m = charDrillMeta(static_cast<CharDrillId>(id));
        CHECK_EQ(id, static_cast<int>(m.id));
        CHECK_EQ(1u, m.autoTechOverlay);
        CHECK(m.title != NULL && m.title[0] != '\0');
        CHECK(!strContains(m.title, "/"));
        CHECK(!strContains(m.title, "Pool"));
        CHECK(!strContains(m.title, "Variance"));
        CHECK(!strContains(m.title, "Jitter"));
        CHECK(!strContains(m.title, "Consistent"));
        CHECK(!strContains(m.title, "HMN"));
    }

    // Out-of-range ID safely returns empty sentinel row.
    CHECK_EQ(kCharDrillNone, charDrillMeta(static_cast<CharDrillId>(99)).id);
    CHECK(!charDrillMatchesFighter(kCharDrillLuigiMisfire, kCdFtYoshi));
    CHECK(!charDrillMatchesFighter(kCharDrillNone, kCdFtLuigi));
}

TEST(char_drills, common_panel_b_240f_hold_streak_and_math_helpers)
{
    CharDrillPanelB p;
    charDrillPanelClear(p);
    CHECK_EQ(0u, p.valid);
    CHECK_EQ(0u, p.holdFrames);

    charDrillPanelSetRow(p, 0, "Result", "Stored!", kCharGradeEmerald);
    charDrillPanelSetRow(p, 1, "React", "10f (27%)", kCharGradeGold);
    char streakBuf[kCharPanelValueBuf];
    charDrillFormatStreak(4u, 9u, streakBuf, static_cast<int>(sizeof(streakBuf)));
    charDrillPanelSetRow(p, 2, "Streak", streakBuf, kCharGradeEmerald);
    charDrillPanelCommit(p);

    CHECK_EQ(1u, p.valid);
    CHECK_EQ(240u, p.holdFrames);
    CHECK_STR("Result", p.label[0]);
    CHECK_STR("Stored!", p.value[0]);
    CHECK_STR("4 (Best 9)", p.value[2]);
    CHECK_EQ(kCharGradeEmerald, p.grade[0]);

    for (int i = 0; i < 245; i++)
    {
        charDrillPanelTick(p);
    }
    CHECK_EQ(0u, p.holdFrames);
    CHECK_EQ(1u, p.valid);

    // Math helpers (zero <cmath>): sqrt, atan2 across all 4 quadrants, wrapSigned180.
    CHECK_NEAR(0.0, charDrillSqrtf(0.0f), 1e-4);
    CHECK_NEAR(0.0, charDrillSqrtf(-5.0f), 1e-4);
    CHECK_NEAR(5.0, charDrillSqrtf(25.0f), 1e-4);
    CHECK_NEAR(82.0, charDrillSqrtf(6724.0f), 1e-3);
    CHECK_NEAR(0.0, charDrillSqrtf(makeQuietNan()), 1e-4);

    CHECK_NEAR(0.0, charDrillAtan2Deg(0.0f, 10.0f), 0.1);
    CHECK_NEAR(45.0, charDrillAtan2Deg(10.0f, 10.0f), 0.1);
    CHECK_NEAR(90.0, charDrillAtan2Deg(10.0f, 0.0f), 0.1);
    CHECK_NEAR(135.0, charDrillAtan2Deg(10.0f, -10.0f), 0.1);
    CHECK_NEAR(-45.0, charDrillAtan2Deg(-10.0f, 10.0f), 0.1);
    CHECK_NEAR(-135.0, charDrillAtan2Deg(-10.0f, -10.0f), 0.1);
    CHECK_NEAR(0.0, charDrillAtan2Deg(makeQuietNan(), 1.0f), 0.1);

    CHECK_NEAR(-170.0, charDrillWrapSigned180(190.0f), 0.01);
    CHECK_NEAR(170.0, charDrillWrapSigned180(-190.0f), 0.01);
    CHECK_NEAR(0.0, charDrillWrapSigned180(makePosInf()), 0.01);
}

TEST(char_drills, luigi_misfire_prime_rates_and_fsm_lifecycle)
{
    u32 rng = 0x12345678u;
    for (int i = 0; i < 64; i++)
    {
        CHECK_EQ(7, luigiRollCounter(kLuigiPrimeAlways, rng));
    }

    int primedHalf = 0;
    for (int i = 0; i < 400; i++)
    {
        s32 c = luigiRollCounter(kLuigiPrimeHalf, rng);
        CHECK(c >= 4 && c <= 7);
        if (c == 7) primedHalf++;
    }
    CHECK(primedHalf > 140 && primedHalf < 260);

    int counts[4] = {0, 0, 0, 0};
    for (int i = 0; i < 400; i++)
    {
        s32 c = luigiRollCounter(kLuigiPrimeRealistic, rng);
        CHECK(c >= 4 && c <= 7);
        counts[c - 4]++;
    }
    for (int k = 0; k < 4; k++)
    {
        CHECK(counts[k] > 50);
    }

    // Verify full FSM transitions: Idle -> Setup -> Active -> Result -> Reset -> Setup.
    StageGeometry g = makeBattlefieldStage();
    LuigiMisfireState st;
    LuigiMisfireConfig cfg;
    LuigiMisfireInput in;
    LuigiMisfireAction act;
    luigiMisfireDefaults(cfg);
    cfg.primeRate = kLuigiPrimeAlways;
    cfg.position = kLuigiPosOffstage;
    cfg.side = kCharSideRight;
    luigiMisfireReset(st, 0xCAFEBABEu);
    memset(&in, 0, sizeof(in));
    in.ftKind = kLuigiFtKind;

    // Frame 1: Idle -> Setup, emits warp + LA work var writes + suppress mask.
    in.frame = 1;
    CHECK(!luigiMisfireStep(st, cfg, g, in, act));
    CHECK_EQ(kRepSetup, st.phase);
    CHECK_EQ(1u, act.requestWarp);
    CHECK_EQ(1u, act.warpAirborne);
    CHECK_EQ(1u, act.writeWorkVars);
    CHECK_EQ(7, act.setLaBasic91);
    CHECK_EQ(27, act.setLaBasic92);
    CHECK_EQ(0u, act.setLaBit113);
    CHECK(act.requestSuppressMask != 0u);
    CHECK(act.warpX > g.rightLedge.x && act.warpX < g.blast.right);
    CHECK_NEAR(-1.0, act.warpLr, 0.01);

    // Settle Setup -> Active.
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        CHECK(!luigiMisfireStep(st, cfg, g, in, act));
    }
    CHECK_EQ(kRepActive, st.phase);

    // Charge primed -> Shield Store -> Result.
    in.frame = 20;
    in.status = kLuigiStHold;
    in.laBasic91 = 7;
    in.laBasic92 = 27;
    in.laBit113 = 0u;
    CHECK(!luigiMisfireStep(st, cfg, g, in, act));
    CHECK_EQ(1u, st.sawPrimeFlash);
    CHECK_EQ(20, st.primeFrame);

    in.frame = 30;
    in.laBit113 = 1u;
    in.laBasic92 = 24;
    CHECK(luigiMisfireStep(st, cfg, g, in, act));
    CHECK_EQ(kRepResult, st.phase);
    CHECK_EQ(kCharSfxSuccess, act.sfxCue);
    CHECK_EQ(kLuigiOutStored, st.lastOutcome);
    CHECK_EQ(10, st.lastReactFrames);
    CHECK_EQ(24u, st.lastPowerPct);
    CHECK_EQ(240u, st.panelB.holdFrames);

    // Result beat -> Reset beat -> next Setup warp.
    for (int i = 0; i < kCharResultBeatFrames; i++)
    {
        in.frame++;
        CHECK(!luigiMisfireStep(st, cfg, g, in, act));
    }
    CHECK_EQ(kRepReset, st.phase);

    for (int i = 0; i < kCharResetBeatFrames; i++)
    {
        in.frame++;
        CHECK(!luigiMisfireStep(st, cfg, g, in, act));
    }
    CHECK_EQ(kRepSetup, st.phase);
    CHECK_EQ(1u, act.requestWarp);
}

TEST(char_drills, luigi_misfire_store_reaction_misfire_fired_and_false_shield)
{
    StageGeometry g = makeBattlefieldStage();
    LuigiMisfireState st;
    LuigiMisfireConfig cfg;
    LuigiMisfireInput in;
    LuigiMisfireAction act;
    luigiMisfireDefaults(cfg);
    cfg.primeRate = kLuigiPrimeAlways;
    cfg.mode = kLuigiModeStoreAndRelease;
    cfg.storePower = 2u; // 21%
    cfg.autoReset = 0u;
    luigiMisfireReset(st, 0x11112222u);
    memset(&in, 0, sizeof(in));
    in.ftKind = kLuigiFtKind;

    // Enter Active.
    for (int f = 1; f <= 1 + kCharSetupSettleFrames; f++)
    {
        in.frame = f;
        luigiMisfireStep(st, cfg, g, in, act);
    }
    CHECK_EQ(kRepActive, st.phase);

    // StoreAndRelease: store on frame 24 (14f after prime frame 10).
    // Initial normal launch (0x1D2) must NOT pass yet; subsequent stored misfire release (0x1D3) passes!
    in.frame = 10;
    in.status = kLuigiStStart;
    in.laBasic91 = 7;
    in.laBasic92 = 21;
    in.laBit113 = 0u;
    CHECK(!luigiMisfireStep(st, cfg, g, in, act));
    in.frame = 24;
    in.status = kLuigiStHold;
    in.laBit113 = 1u;
    in.laBasic92 = 18;
    CHECK(!luigiMisfireStep(st, cfg, g, in, act)); // waits for release in StoreAndRelease mode
    in.frame = 32;
    in.status = kLuigiStLaunch;
    in.motionKind = kLuigiSubNormal;
    CHECK(!luigiMisfireStep(st, cfg, g, in, act)); // normal store-launch must NOT pass yet
    in.frame = 33;
    CHECK(!luigiMisfireStep(st, cfg, g, in, act)); // second frame of normal store-launch still waits
    in.frame = 40;
    in.status = game::kStatusWait;
    CHECK(!luigiMisfireStep(st, cfg, g, in, act));
    in.frame = 50;
    in.status = kLuigiStLaunch;
    in.motionKind = kLuigiSubMisfire;
    in.laBit113 = 0u;
    CHECK(luigiMisfireStep(st, cfg, g, in, act));
    CHECK_EQ(kLuigiOutStored, st.lastOutcome);
    CHECK_EQ(14, st.lastReactFrames);
    CHECK_EQ(18u, st.lastPowerPct);
    CHECK_EQ(1u, st.streak);
    CHECK_EQ(1u, st.bestStreak);
    CHECK_STR("Stored!", st.panelB.value[0]);
    CHECK_STR("14f (18%)", st.panelB.value[1]);
    CHECK_STR("1 (Best 1)", st.panelB.value[2]);

    // RecoveryStore: storing mid-air offstage waits for safe ledge/stage recovery (not mid-charge).
    {
        LuigiMisfireState rst;
        LuigiMisfireConfig rcfg = cfg;
        rcfg.mode = kLuigiModeRecoveryStore;
        rcfg.position = kLuigiPosOffstage;
        luigiMisfireReset(rst, 0x22223333u);
        LuigiMisfireInput rin;
        memset(&rin, 0, sizeof(rin));
        rin.ftKind = kLuigiFtKind;
        rin.airborne = 1u;
        rin.x = g.leftLedge.x - 40.0f;
        rin.y = -10.0f;
        for (int f = 1; f <= 1 + kCharSetupSettleFrames; f++)
        {
            rin.frame = f;
            luigiMisfireStep(rst, rcfg, g, rin, act);
        }
        rin.frame = 12;
        rin.status = kLuigiStHold;
        rin.laBasic91 = 7;
        rin.laBasic92 = 21;
        CHECK(!luigiMisfireStep(rst, rcfg, g, rin, act));
        rin.frame = 20;
        rin.laBit113 = 1u;
        CHECK(!luigiMisfireStep(rst, rcfg, g, rin, act)); // still offstage -> wait for recovery
        rin.frame = 25;
        rin.status = kLuigiStLaunch;
        rin.motionKind = kLuigiSubNormal;
        CHECK(!luigiMisfireStep(rst, rcfg, g, rin, act)); // launching offstage -> still wait
        rin.frame = 42;
        rin.status = game::kStatusCliffCatch;
        CHECK(luigiMisfireStep(rst, rcfg, g, rin, act));  // grabbed ledge -> PASS!
        CHECK_EQ(kLuigiOutStored, rst.lastOutcome);
    }

    // Wait out Result beat back into Active (manual mode).
    in.status = game::kStatusWait;
    in.laBit113 = 0u;
    for (int i = 0; i < kCharResultBeatFrames; i++)
    {
        in.frame++;
        luigiMisfireStep(st, cfg, g, in, act);
    }
    CHECK_EQ(kRepActive, st.phase);

    // Misfire Fired via subaction 0x1D3 -> FAIL, streak resets, bestStreak kept, Panel B held 240f.
    in.frame = 100;
    in.status = kLuigiStHold;
    in.laBasic91 = 7;
    in.laBasic92 = 27;
    in.laBit113 = 0u;
    CHECK(!luigiMisfireStep(st, cfg, g, in, act));
    in.frame = 125;
    in.status = kLuigiStLaunch;
    in.motionKind = kLuigiSubMisfire;
    CHECK(luigiMisfireStep(st, cfg, g, in, act));
    CHECK_EQ(kLuigiOutMisfireFired, st.lastOutcome);
    CHECK_EQ(kCharSfxMiss, act.sfxCue);
    CHECK_EQ(0u, st.streak);
    CHECK_EQ(1u, st.bestStreak);
    CHECK_EQ(1u, st.misfiresFired);
    CHECK_EQ(240u, st.panelB.holdFrames);
    CHECK_STR("Misfire Fired", st.panelB.value[0]);
    CHECK_EQ(kCharGradeRed, st.panelB.grade[0]);

    // Advance back to Active and test False Shield when counter < 7 (decoy = 5).
    in.status = game::kStatusWait;
    in.motionKind = 0;
    for (int i = 0; i < kCharResultBeatFrames; i++)
    {
        in.frame++;
        luigiMisfireStep(st, cfg, g, in, act);
    }
    in.frame = 200;
    in.status = kLuigiStHold;
    in.laBasic91 = 5;
    in.laBit113 = 0u;
    in.buttons = 0u;
    CHECK(!luigiMisfireStep(st, cfg, g, in, act));
    in.frame = 206;
    in.buttons = kCdBtnGuard;
    CHECK(luigiMisfireStep(st, cfg, g, in, act));
    CHECK_EQ(kLuigiOutFalseShield, st.lastOutcome);
    CHECK_EQ(1u, st.falseShields);
    CHECK_EQ(240u, st.panelB.holdFrames);
    CHECK_STR("False Shield", st.panelB.value[0]);
    CHECK_STR("Decoy (5/7)", st.panelB.value[1]);

    // Advance back to Active and test clean decoy launch (counter = 4, 0x1D2).
    in.status = game::kStatusWait;
    in.buttons = 0u;
    for (int i = 0; i < kCharResultBeatFrames; i++)
    {
        in.frame++;
        luigiMisfireStep(st, cfg, g, in, act);
    }
    in.frame = 280;
    in.status = kLuigiStHold;
    in.laBasic91 = 4;
    CHECK(!luigiMisfireStep(st, cfg, g, in, act));
    in.frame = 290;
    in.status = kLuigiStLaunch;
    in.motionKind = kLuigiSubNormal;
    CHECK(luigiMisfireStep(st, cfg, g, in, act));
    CHECK_EQ(kLuigiOutDecoyClean, st.lastOutcome);
    CHECK_EQ(kCharSfxSuccess, act.sfxCue);
    CHECK_EQ(1u, st.streak);
    CHECK_STR("Normal Missile", st.panelB.value[0]);

    // Verify all 5 Luigi store power tiers.
    CHECK_EQ(27, luigiPowerForTier(0));
    CHECK_EQ(24, luigiPowerForTier(1));
    CHECK_EQ(21, luigiPowerForTier(2));
    CHECK_EQ(18, luigiPowerForTier(3));
    CHECK_EQ(15, luigiPowerForTier(4));
}

TEST(char_drills, ic_handoff_stage_zones_and_30u_boundary)
{
    StageGeometry g = makePs2Stage(); // ledges at +/-87.75
    CHECK(icIsInEdgeZone(g, 87.75f - 29.9f));
    CHECK(!icIsInEdgeZone(g, 87.75f - 30.0f));
    CHECK(icIsInEdgeZone(g, -87.75f + 15.0f));
    CHECK(!icIsInEdgeZone(g, 0.0f));

    // Edge zone (<30u) ALWAYS places Popo strictly inside <30u of nearest ledge.
    IcHandoffState st;
    IcHandoffConfig cfg;
    IcHandoffAction act;
    icHandoffDefaults(cfg);
    cfg.stageZone = kIcZoneEdge;
    cfg.side = kCharSideRandom;
    icHandoffReset(st, 0x49434531u);
    for (int i = 0; i < 80; i++)
    {
        memset(&act, 0, sizeof(act));
        icPrepareSetup(st, cfg, g, false, act);
        float d = icDistToNearestLedge(g, act.popoWarpX);
        CHECK(d < 30.0f);
        CHECK(act.popoWarpX >= g.floor.leftX + 10.0f && act.popoWarpX <= g.floor.rightX - 10.0f);
        CHECK(act.cpuWarpX >= g.floor.leftX + 10.0f && act.cpuWarpX <= g.floor.rightX - 10.0f);
        CHECK(act.nanaWarpX >= g.floor.leftX + 10.0f && act.nanaWarpX <= g.floor.rightX - 10.0f);
    }

    // Border Cross zone produces spawns on BOTH sides of the 30.0u threshold.
    cfg.stageZone = kIcZoneBorderCross;
    int sawEdge = 0;
    int sawCenter = 0;
    for (int i = 0; i < 120; i++)
    {
        memset(&act, 0, sizeof(act));
        icPrepareSetup(st, cfg, g, false, act);
        float d = icDistToNearestLedge(g, act.popoWarpX);
        CHECK(d >= 23.9f && d <= 38.1f);
        if (d < 30.0f) sawEdge++;
        else sawCenter++;
    }
    CHECK(sawEdge > 20 && sawCenter > 20);
}

TEST(char_drills, ic_handoff_alternating_chain_border_cross_drop_and_nana_repair)
{
    StageGeometry g = makePs2Stage();
    IcHandoffState st;
    IcHandoffConfig cfg;
    IcHandoffInput in;
    IcHandoffAction act;
    icHandoffDefaults(cfg);
    cfg.autoReset = 0u;
    icHandoffReset(st, 0x49434832u);
    memset(&in, 0, sizeof(in));
    in.ftKind = kIcFtPopo;
    in.hasPartner = 1u;
    in.popoX = 68.0f; // 19.75u from right ledge -> Edge zone
    in.nanaX = 64.0f;
    in.cpuX = 76.0f;

    // Idle -> Setup -> Active.
    for (int f = 1; f <= 1 + kCharSetupSettleFrames; f++)
    {
        in.frame = f;
        icHandoffStep(st, cfg, g, in, act);
    }
    CHECK_EQ(kRepActive, st.phase);

    // Popo grabs (0x35 -> 0x39 -> 0x3A pummel), then throws (0x3C) with CatchWait also in same-frame events.
    in.frame = 20;
    in.popoStatus = game::kStatusCatchPull;
    in.cpuStatus = game::kStatusCapturePulled;
    CHECK(!icHandoffStep(st, cfg, g, in, act));
    CHECK_EQ(kIcGrabberPopo, st.activeGrabber);

    in.frame = 25;
    in.popoStatus = game::kStatusCatchAttack; // pummel keeps Popo activeGrabber
    CHECK(!icHandoffStep(st, cfg, g, in, act));
    CHECK_EQ(kIcGrabberPopo, st.activeGrabber);

    in.frame = 30;
    in.popoStatus = game::kStatusThrow;
    in.popoEventCount = 0u;
    addEv(in.popoEvents, in.popoEventCount, game::kStatusCatchWait, game::kStatusCatchAttack, 0, 0);
    addEv(in.popoEvents, in.popoEventCount, game::kStatusThrow, game::kStatusCatchWait, 0, 0);
    in.cpuStatus = game::kStatusCaptureThrown;
    CHECK(!icHandoffStep(st, cfg, g, in, act));
    CHECK_EQ(kIcGrabberNone, st.activeGrabber); // same-frame CatchWait+Throw must NOT re-arm Popo
    CHECK_EQ(30, st.lastReleaseFrame);

    // Nana regrabs 14f later (frame 44) -> chainCount == 1, gap == 14f.
    in.popoEventCount = 0u;
    in.frame = 44;
    in.popoStatus = game::kStatusWait;
    in.nanaStatus = game::kStatusCatchWait;
    in.cpuStatus = game::kStatusCaptureWait;
    CHECK(!icHandoffStep(st, cfg, g, in, act));
    CHECK_EQ(1u, st.chainCount);
    CHECK_EQ(14u, st.lastGapFrames);
    CHECK_EQ(kCharSfxSuccess, act.sfxCue);

    // Nana throws on frame 52, Popo crosses 30u border (x = 50 -> 37.75u from ledge) and regrabs on frame 70.
    in.frame = 52;
    in.nanaStatus = game::kStatusThrow;
    in.cpuStatus = game::kStatusCaptureThrown;
    CHECK(!icHandoffStep(st, cfg, g, in, act));

    in.frame = 70;
    in.nanaStatus = game::kStatusWait;
    in.popoStatus = game::kStatusCatchPull;
    in.popoX = 50.0f; // >= 30u -> crosses into Center
    in.cpuStatus = game::kStatusCapturePulled;
    CHECK(!icHandoffStep(st, cfg, g, in, act));
    CHECK_EQ(2u, st.chainCount);
    CHECK_EQ(2u, st.bestChain);
    CHECK_EQ(18u, st.lastGapFrames);
    CHECK_EQ(1u, st.crossedBorder);

    // Popo throws CPU offstage -> CPU KO -> kIcOutChainKo (PASS).
    in.frame = 80;
    in.popoStatus = game::kStatusThrow;
    in.cpuStatus = game::kStatusDead;
    in.cpuOutOfPlay = 1u;
    CHECK(icHandoffStep(st, cfg, g, in, act));
    CHECK_EQ(kIcOutChainKo, st.lastOutcome);
    CHECK_EQ(kCharSfxSuccess, act.sfxCue);
    CHECK_EQ(1u, st.streak);
    CHECK_EQ(240u, st.panelB.holdFrames);
    CHECK_STR("2 (18f KO!)", st.panelB.value[1]);
    CHECK_STR("2 Regrabs", st.panelB.value[2]);

    // Advance back to Active and verify Nana KO triggers repair request without wiping Panel B.
    in.popoStatus = game::kStatusWait;
    in.cpuStatus = game::kStatusWait;
    in.cpuOutOfPlay = 0u;
    for (int i = 0; i < kCharResultBeatFrames; i++)
    {
        in.frame++;
        icHandoffStep(st, cfg, g, in, act);
    }
    CHECK_EQ(kRepActive, st.phase);
    in.frame++;
    in.nanaStatus = game::kStatusDead;
    in.nanaOutOfPlay = 1u;
    CHECK(icHandoffStep(st, cfg, g, in, act));
    CHECK_EQ(kIcOutNanaLost, st.lastOutcome);
    CHECK_EQ(1u, act.requestNanaRepair);
    CHECK_EQ(1u, st.nanaRepairs);
    CHECK_EQ(240u, st.panelB.holdFrames);
    CHECK_STR("Nana Lost", st.panelB.value[1]);
    CHECK_STR("2 Regrabs", st.panelB.value[2]); // bestChain preserved on fail

    // Advance back to Active and verify severe Nana desync (>48u for 36f) triggers repair.
    in.nanaStatus = game::kStatusWait;
    in.nanaOutOfPlay = 0u;
    for (int i = 0; i < kCharResultBeatFrames; i++)
    {
        in.frame++;
        icHandoffStep(st, cfg, g, in, act);
    }
    in.popoX = -40.0f;
    in.nanaX = 30.0f; // 70u split > 48u
    bool triggered = false;
    for (int i = 0; i < kIcDesyncTimeout; i++)
    {
        in.frame++;
        if (icHandoffStep(st, cfg, g, in, act))
        {
            triggered = true;
            break;
        }
    }
    CHECK(triggered);
    CHECK_EQ(kIcOutNanaLost, st.lastOutcome);
    CHECK_EQ(1u, act.requestNanaRepair);
}

TEST(char_drills, bomb_recovery_spawns_link_and_toon_link_and_agt_decay)
{
    StageGeometry g = makeBattlefieldStage();
    BombRecoveryState st;
    BombRecoveryConfig cfg;
    BombRecoveryAction act;
    bombRecoveryDefaults(cfg);
    cfg.depth = kBombDepthRandom;
    cfg.side = kCharSideRandom;
    cfg.startPct = kBombPctRandom;
    cfg.doubleJump = kCharDjRandom;
    cfg.startWithBomb = kBombStartPulled;
    bombRecoveryReset(st, 0x424F4D31u);

    int leftCnt = 0;
    int rightCnt = 0;
    int djYes = 0;
    int djNo = 0;
    for (int i = 0; i < 100; i++)
    {
        memset(&act, 0, sizeof(act));
        bombPrepareSetup(st, cfg, g, kBombFtLink, act);
        CHECK_EQ(1u, act.requestWarp);
        CHECK_EQ(1u, act.requestBombSpawn);
        CHECK_EQ(kBombItemLink, act.bombItemKind);
        CHECK(act.warpX >= g.blast.left + 21.9f && act.warpX <= g.blast.right - 21.9f);
        CHECK(act.warpY >= g.blast.bottom + 25.9f && act.warpY <= g.blast.top - 27.9f);
        CHECK(act.targetPct >= 0.0f && act.targetPct <= 110.0f);
        if (act.warpX < g.leftLedge.x)
        {
            leftCnt++;
            CHECK_NEAR(1.0, act.warpLr, 0.01);
        }
        else
        {
            rightCnt++;
            CHECK_NEAR(-1.0, act.warpLr, 0.01);
        }
        if (act.spendDoubleJump == 0u) djYes++;
        else djNo++;
    }
    CHECK(leftCnt > 20 && rightCnt > 20);
    CHECK(djYes > 20 && djNo > 20);

    // Toon Link spawns its own ItemEx 0x4B Toon Link Bomb (0x5B) cleanly.
    memset(&act, 0, sizeof(act));
    bombPrepareSetup(st, cfg, g, kBombFtToonLink, act);
    CHECK_EQ(1u, act.requestBombSpawn);
    CHECK_EQ(kBombItemToonLink, act.bombItemKind);

    // Exact P+ 3.2.1b AGT 0.9^N decay table.
    CHECK_EQ(100, bombAgtDecayPct(0));
    CHECK_EQ(90, bombAgtDecayPct(1));
    CHECK_EQ(81, bombAgtDecayPct(2));
    CHECK_EQ(73, bombAgtDecayPct(3));
    CHECK_EQ(66, bombAgtDecayPct(4));
    CHECK_EQ(59, bombAgtDecayPct(5));
}

TEST(char_drills, bomb_recovery_self_hit_upb_refresh_tether_and_ko_fail)
{
    StageGeometry g = makeBattlefieldStage();
    BombRecoveryState st;
    BombRecoveryConfig cfg;
    BombRecoveryInput in;
    BombRecoveryAction act;
    bombRecoveryDefaults(cfg);
    cfg.autoReset = 0u;
    bombRecoveryReset(st, 0x424F4D32u);
    memset(&in, 0, sizeof(in));
    in.ftKind = kBombFtLink;
    in.airborne = 1u;
    in.x = -125.0f;
    in.y = -40.0f;
    in.damage = 35.0f;

    for (int f = 1; f <= 1 + kCharSetupSettleFrames; f++)
    {
        in.frame = f;
        bombRecoveryStep(st, cfg, g, in, act);
    }
    CHECK_EQ(kRepActive, st.phase);

    // 1st Up-B Spin Attack (0x114 -> 0x118).
    in.frame = 10;
    in.status = kBombStSpecialHi;
    CHECK(!bombRecoveryStep(st, cfg, g, in, act));
    CHECK_EQ(1u, st.upBCount);

    // Opponent-dealt hit must NOT count as bomb self-hit!
    in.frame = 16;
    in.status = game::kStatusDamageAir;
    in.hitstun = 14;
    in.damage = 42.0f;
    in.opponentDealtHit = 1u;
    CHECK(!bombRecoveryStep(st, cfg, g, in, act));
    CHECK_EQ(0u, st.selfHitCount);
    CHECK_EQ(0u, st.upBRefreshReady);

    // Genuine airborne bomb self-hit (hitstun > 0, positive self dmg, !opponentDealtHit).
    in.frame = 24;
    in.opponentDealtHit = 0u;
    in.hitstun = 16;
    in.damage = 46.0f;
    CHECK(!bombRecoveryStep(st, cfg, g, in, act));
    CHECK_EQ(1u, st.selfHitCount);
    CHECK_EQ(1u, st.upBRefreshReady);

    // AGT chain recorded via LA-Basic[81] == 2, then refreshed 2nd Up-B, then CliffCatch.
    in.frame = 34;
    in.hitstun = 0;
    in.laBasic81 = 2;
    in.status = kBombStSpecialHiSpin;
    CHECK(!bombRecoveryStep(st, cfg, g, in, act));
    CHECK_EQ(2u, st.upBCount);
    CHECK_EQ(1u, st.usedRefreshedUpB);
    CHECK_EQ(2u, st.peakAgtChain);

    in.frame = 46;
    in.status = game::kStatusCliffCatch;
    CHECK(bombRecoveryStep(st, cfg, g, in, act));
    CHECK_EQ(kBombOutSelfHitRefresh, st.lastOutcome);
    CHECK_EQ(kCharSfxSuccess, act.sfxCue);
    CHECK_EQ(1u, st.streak);
    CHECK_EQ(240u, st.panelB.holdFrames);
    CHECK_STR("Refreshed!", st.panelB.value[0]);
    CHECK_STR("81% (x2)", st.panelB.value[1]);
    CHECK_STR("1 (Best 1)", st.panelB.value[2]);

    // Manual reset into Toon Link tether recovery -> kBombOutTetherRecover.
    in.frame = 60;
    in.ftKind = kBombFtToonLink;
    in.manualReset = 1u;
    bombRecoveryStep(st, cfg, g, in, act);
    in.manualReset = 0u;
    in.laBasic81 = 0;
    in.damage = 35.0f;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        bombRecoveryStep(st, cfg, g, in, act);
    }
    in.frame = 75;
    in.status = game::kStatusEscapeAir;
    bombRecoveryStep(st, cfg, g, in, act);
    in.frame = 76;
    in.status = game::kStatusItemThrow; // fallback AGT detect when laBasic81 == 0
    bombRecoveryStep(st, cfg, g, in, act);
    CHECK_EQ(1u, st.peakAgtChain);

    in.frame = 82;
    in.status = game::kStatusAirLassoHang;
    bombRecoveryStep(st, cfg, g, in, act);
    in.frame = 90;
    in.status = game::kStatusCliffWait;
    CHECK(bombRecoveryStep(st, cfg, g, in, act));
    CHECK_EQ(kBombOutTetherRecover, st.lastOutcome);
    CHECK_EQ(2u, st.streak);
    CHECK_STR("Tether Snap", st.panelB.value[0]);
    CHECK_STR("90% (x1)", st.panelB.value[1]);

    // KO fail resets streak, preserves bestStreak & 240f Panel B hold.
    in.frame = 100;
    in.manualReset = 1u;
    bombRecoveryStep(st, cfg, g, in, act);
    in.manualReset = 0u;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        bombRecoveryStep(st, cfg, g, in, act);
    }
    in.frame = 120;
    in.status = game::kStatusDead;
    in.outOfPlay = 1u;
    CHECK(bombRecoveryStep(st, cfg, g, in, act));
    CHECK_EQ(kBombOutKo, st.lastOutcome);
    CHECK_EQ(kCharSfxMiss, act.sfxCue);
    CHECK_EQ(0u, st.streak);
    CHECK_EQ(2u, st.bestStreak);
    CHECK_EQ(240u, st.panelB.holdFrames);
    CHECK_STR("Missed (KO)", st.panelB.value[0]);
    CHECK_STR("0 (Best 2)", st.panelB.value[2]);
}

TEST(char_drills, pkt2_reach_vector_math_and_spawns)
{
    StageGeometry ps2 = makePs2Stage();
    StageGeometry bf = makeBattlefieldStage();

    // Reach check: Ness (v0=4.10, decel=0.072, 42f, grav=0.090@f7) reaches FURTHER than Lucas
    // (v0=3.70, decel=0.080, 39f, grav=0.125@f12). At (64u out, -30u below): Ness IN reach, Lucas OUT of reach.
    float delta = 0.0f;
    float dist = 0.0f;
    u8 inReach = 0u;
    u8 aligned = 0u;
    CHECK(pkt2EvalLaunchVector(bf, kPktFtNess, bf.leftLedge.x - 64.0f, -30.0f, 3.0f, 2.8f,
                               0u, 0.0f, 0.0f, delta, dist, inReach, aligned));
    CHECK_NEAR(70.7, dist, 0.2);
    CHECK_EQ(1u, inReach);

    CHECK(pkt2EvalLaunchVector(bf, kPktFtLucas, bf.leftLedge.x - 64.0f, -30.0f, 3.0f, 2.8f,
                               0u, 0.0f, 0.0f, delta, dist, inReach, aligned));
    CHECK_EQ(0u, inReach);

    // Gravity compensation: at (65u out, -25u below) straight line is ~+21 deg, while real
    // gravity-compensated ledge sweetspot is ~+30 deg (t=23f, G=12.2u). A flat 0 deg launch
    // grades Low (delta < -25 deg), while a +30 deg upward launch grades Clean!
    CHECK(pkt2EvalLaunchVector(bf, kPktFtNess, bf.leftLedge.x - 65.0f, -25.0f, 4.1f, 0.0f,
                               0u, 0.0f, 0.0f, delta, dist, inReach, aligned));
    CHECK(delta < -25.0f);
    CHECK_EQ(0u, aligned);

    CHECK(pkt2EvalLaunchVector(bf, kPktFtNess, bf.leftLedge.x - 65.0f, -25.0f, 3.55f, 2.05f,
                               0u, 0.0f, 0.0f, delta, dist, inReach, aligned));
    CHECK(fabsf(delta) <= 5.0f);
    CHECK_EQ(1u, aligned);

    // Signed aimDeltaDeg symmetry on Left and Right ledges (+deg = steeper/higher, -deg = shallower/lower).
    CHECK(pkt2EvalLaunchVector(bf, kPktFtNess, bf.leftLedge.x - 32.0f, -32.0f, 0.5f, 4.0f,
                               0u, 0.0f, 0.0f, delta, dist, inReach, aligned));
    CHECK(delta > 20.0f);
    CHECK_EQ(0u, aligned);

    CHECK(pkt2EvalLaunchVector(bf, kPktFtNess, bf.rightLedge.x + 32.0f, -32.0f, -0.5f, 4.0f,
                               0u, 0.0f, 0.0f, delta, dist, inReach, aligned));
    CHECK(delta > 20.0f);

    CHECK(pkt2EvalLaunchVector(bf, kPktFtNess, bf.rightLedge.x + 32.0f, -32.0f, -3.8f, 1.0f,
                               0u, 0.0f, 0.0f, delta, dist, inReach, aligned));
    CHECK(delta < -20.0f);

    // Fallback launch vector from PK Thunder head uses pos.y + 5.0f when vx/vy == 0.
    CHECK(pkt2EvalLaunchVector(bf, kPktFtNess, bf.leftLedge.x - 30.0f, -30.0f, 0.0f, 0.0f,
                               1u, bf.leftLedge.x - 35.0f, -30.0f, delta, dist, inReach, aligned));
    CHECK_EQ(1u, inReach);
    CHECK_EQ(1u, aligned);

    // All 5 spawn zones on both stages stay inside blast zones with Ness DJ=No clearance >= 62u.
    Pkt2State st;
    Pkt2Config cfg;
    Pkt2Action act;
    pkt2Defaults(cfg);
    cfg.doubleJump = kCharDjNo;
    pkt2Reset(st, 0x504B5431u);
    for (u8 z = 0; z < kPktZoneCount; z++)
    {
        cfg.spawnZone = z;
        for (int s = 0; s < 20; s++)
        {
            const StageGeometry& geom = (s & 1) ? ps2 : bf;
            const int ft = (s & 2) ? kPktFtLucas : kPktFtNess;
            memset(&act, 0, sizeof(act));
            pkt2PrepareSetup(st, cfg, geom, ft, act);
            CHECK_EQ(1u, act.requestWarp);
            CHECK(act.warpX >= geom.blast.left + 21.9f && act.warpX <= geom.blast.right - 21.9f);
            const float minClear = (ft == kPktFtNess) ? 61.9f : 43.9f;
            CHECK(act.warpY >= geom.blast.bottom + minClear && act.warpY <= geom.blast.top - 27.9f);
        }
    }
}

TEST(char_drills, pkt2_sweetspot_delayed_velocity_fizzle_and_sd)
{
    StageGeometry ps2 = makePs2Stage();
    Pkt2State st;
    Pkt2Config cfg;
    Pkt2Input in;
    Pkt2Action act;
    pkt2Defaults(cfg);
    cfg.spawnZone = kPktZoneDeepLow;
    cfg.autoReset = 0u;
    pkt2Reset(st, 0x504B5433u);
    memset(&in, 0, sizeof(in));
    in.ftKind = kPktFtNess;
    in.airborne = 1u;
    in.x = -110.0f;
    in.y = -32.0f;

    for (int f = 1; f <= 1 + kCharSetupSettleFrames; f++)
    {
        in.frame = f;
        pkt2Step(st, cfg, ps2, in, act);
    }
    CHECK_EQ(kRepActive, st.phase);

    // Case A: Direct 0x114 -> 0x11A -> 0x11C with 0-speed on frame 1 (pre-energy[3])
    // followed by settled launch velocity on frame 2 -> captures true aim vector on frame 2!
    in.frame = 20;
    in.status = kPktStStart;
    pkt2Step(st, cfg, ps2, in, act);
    in.frame = 35;
    in.status = kPktStHold;
    pkt2Step(st, cfg, ps2, in, act);
    in.frame = 48;
    in.status = kPktStRocket;
    in.motionKind = kPktSubRocket;
    in.x = ps2.leftLedge.x - 30.0f;
    in.y = -30.0f;
    in.vx = 0.0f; // Frame 1 before velocity settles
    in.vy = 0.0f;
    CHECK(!pkt2Step(st, cfg, ps2, in, act));
    CHECK_EQ(1u, st.launchCount);
    CHECK_EQ(0u, st.launchVecCaptured);

    in.frame = 49;
    in.vx = 2.7f; // Frame 2 settled rocket speed aimed right at gravity-compensated sweetspot (~48 deg)
    in.vy = 3.1f;
    CHECK(!pkt2Step(st, cfg, ps2, in, act));
    CHECK_EQ(1u, st.launchCount); // still 1 launch, not double-counted
    CHECK_EQ(1u, st.launchVecCaptured);
    CHECK_EQ(1u, st.lastInReach);
    CHECK_EQ(1u, st.lastAligned);

    in.frame = 58;
    in.status = game::kStatusCliffCatch;
    in.motionKind = 0;
    CHECK(pkt2Step(st, cfg, ps2, in, act));
    CHECK_EQ(kPktOutLedgeSweetspot, st.lastOutcome);
    CHECK_EQ(kCharSfxSuccess, act.sfxCue);
    CHECK_EQ(1u, st.streak);
    CHECK_EQ(240u, st.panelB.holdFrames);
    CHECK_STR("Sweetspot!", st.panelB.value[0]);
    CHECK(strstr(st.panelB.value[1], "Clean") != NULL);

    // Case B: 0x11B (SpecialAirHiEnd) PKT1 fizzle WITHOUT 0x11C must NOT count as PKT2 launch!
    in.frame = 150;
    in.manualReset = 1u;
    pkt2Step(st, cfg, ps2, in, act);
    in.manualReset = 0u;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        pkt2Step(st, cfg, ps2, in, act);
    }
    in.frame = 160;
    in.status = kPktStStart;
    pkt2Step(st, cfg, ps2, in, act);
    in.frame = 175;
    in.status = kPktStHold;
    pkt2Step(st, cfg, ps2, in, act);
    in.frame = 185;
    in.status = kPktStEnd; // 0x11B fizzle
    pkt2Step(st, cfg, ps2, in, act);
    CHECK_EQ(0u, st.launchCount);
    CHECK_EQ(1u, st.pkt1Fizzled);

    in.frame = 200;
    in.status = game::kStatusDead;
    in.outOfPlay = 1u;
    CHECK(pkt2Step(st, cfg, ps2, in, act));
    CHECK_EQ(kPktOutSd, st.lastOutcome);
    CHECK_EQ(kCharSfxMiss, act.sfxCue);
    CHECK_EQ(0u, st.streak);
    CHECK_EQ(1u, st.bestStreak);
    CHECK_EQ(240u, st.panelB.holdFrames);
    CHECK_STR("SD", st.panelB.value[0]);
    CHECK_STR("PKT1 Whiff", st.panelB.value[1]);
}

TEST(char_drills, yoshi_armor_near_break_calibration_and_cpu_cadence_scheduler)
{
    // Verify Yoshi KB calibration around P+ 3.2.1b 120 KB threshold at weight 108.
    CHECK(yoshiEstimateKb(20.0f, 10.0f, 30.0f, 80.0f) < 120.0f);
    CHECK(yoshiEstimateKb(130.0f, 10.0f, 30.0f, 80.0f) > 120.0f);
    CHECK(yoshiEstimateKb(60.0f, 15.0f, 35.0f, 100.0f) > 120.0f);

    u32 rng = 0x594F5331u;
    for (int i = 0; i < 40; i++)
    {
        float pJab = yoshiRollPercent(kYoshiPctNearBreak, kYoshiAtkJab, rng);
        float pTilt = yoshiRollPercent(kYoshiPctNearBreak, kYoshiAtkTilt, rng);
        float pAir = yoshiRollPercent(kYoshiPctNearBreak, kYoshiAtkAerial, rng);
        float pSmash = yoshiRollPercent(kYoshiPctNearBreak, kYoshiAtkSmash, rng);
        CHECK(pJab >= 145.0f && pJab <= 185.0f);
        CHECK(pTilt >= 95.0f && pTilt <= 135.0f);
        CHECK(pAir >= 65.0f && pAir <= 105.0f);
        CHECK(pSmash >= 35.0f && pSmash <= 70.0f);
    }

    // Verify delay distributions across Off / Varied / Random.
    CHECK_EQ(0u, yoshiRollDelay(kYoshiDelayOff, rng));
    u8 maxVaried = 0u;
    u8 maxRandom = 0u;
    for (int i = 0; i < 120; i++)
    {
        u8 dv = yoshiRollDelay(kYoshiDelayVaried, rng);
        u8 dr = yoshiRollDelay(kYoshiDelayRandom, rng);
        CHECK(dv <= 24u);
        CHECK(dr <= 42u);
        if (dv > maxVaried) maxVaried = dv;
        if (dr > maxRandom) maxRandom = dr;
    }
    CHECK(maxVaried >= 18u);
    CHECK(maxRandom >= 30u);

    // Verify CPU Aerial cadence: Wait -> Jump (kCdBtnJump) -> Swing (kCdBtnAttack) -> Recover.
    StageGeometry g = makeBattlefieldStage();
    YoshiArmorState st;
    YoshiArmorConfig cfg;
    YoshiArmorInput in;
    YoshiArmorAction act;
    yoshiArmorDefaults(cfg);
    cfg.cpuAttack = kYoshiAtkAerial;
    cfg.attackDelay = kYoshiDelayOff;
    cfg.yoshiPct = kYoshiPct40;
    yoshiArmorReset(st, 0x594F5332u);
    memset(&in, 0, sizeof(in));
    in.ftKind = kYoshiFtKind;
    in.hmnX = -8.0f;
    in.cpuX = 8.0f;
    in.hmnDamage = 40.0f;

    for (int f = 1; f <= 1 + kCharSetupSettleFrames; f++)
    {
        in.frame = f;
        yoshiArmorStep(st, cfg, g, in, act);
    }
    CHECK_EQ(kRepActive, st.phase);

    bool sawJump = false;
    bool sawAttack = false;
    for (int f = 10; f < 26; f++)
    {
        in.frame = f;
        in.cpuAirborne = sawJump ? 1u : 0u;
        yoshiArmorStep(st, cfg, g, in, act);
        CHECK_EQ(1u, act.cpuCmd.active);
        if ((act.cpuCmd.buttons & kCdBtnJump) != 0u) sawJump = true;
        if ((act.cpuCmd.buttons & kCdBtnAttack) != 0u) sawAttack = true;
    }
    CHECK(sawJump);
    CHECK(sawAttack);
    CHECK_EQ(1u, st.cpuSwung);
}

TEST(char_drills, yoshi_armor_tank_djc_counter_break_no_armor_and_whiff)
{
    StageGeometry g = makeBattlefieldStage();
    YoshiArmorState st;
    YoshiArmorConfig cfg;
    YoshiArmorInput in;
    YoshiArmorAction act;
    yoshiArmorDefaults(cfg);
    cfg.cpuAttack = kYoshiAtkTilt;
    cfg.attackDelay = kYoshiDelayOff;
    cfg.yoshiPct = kYoshiPct40;
    cfg.autoReset = kYoshiResetManual;
    yoshiArmorReset(st, 0x594F5333u);
    memset(&in, 0, sizeof(in));
    in.ftKind = kYoshiFtKind;
    in.hmnX = -7.0f;
    in.cpuX = 7.0f;
    in.hmnDamage = 40.0f;

    for (int f = 1; f <= 1 + kCharSetupSettleFrames; f++)
    {
        in.frame = f;
        yoshiArmorStep(st, cfg, g, in, act);
    }
    CHECK_EQ(kRepActive, st.phase);

    // Case A: Clean armor tank (0x0C, +9%, hitstun=0) -> 6f later DJC Fair (0x33, 0x63) -> hit confirm.
    in.frame = 20;
    in.hmnStatus = kYoshiStJumpAerial;
    in.hmnAirborne = 1u;
    in.hmnDamage = 49.0f;
    in.hmnHitstun = 0;
    CHECK(!yoshiArmorStep(st, cfg, g, in, act));
    CHECK_EQ(1u, st.armorTanked);
    CHECK_EQ(20, st.tankFrame);
    CHECK_EQ(1u, st.totalArmorTanks);

    in.frame = 26;
    in.hmnStatus = kYoshiStAttackAir;
    in.hmnMotionKind = kYoshiMotionFair;
    CHECK(!yoshiArmorStep(st, cfg, g, in, act));
    CHECK_EQ(1u, st.counterStarted);
    CHECK_EQ(6, st.counterFrame);

    in.frame = 29;
    in.hmnHitDealt = 1u;
    in.cpuHitstun = 18;
    in.cpuDamage = 14.0f;
    CHECK(yoshiArmorStep(st, cfg, g, in, act));
    CHECK_EQ(kYoshiOutArmorCounter, st.lastOutcome);
    CHECK_EQ(kCharSfxSuccess, act.sfxCue);
    CHECK_EQ(1u, st.streak);
    CHECK_EQ(1u, st.totalCounters);
    CHECK_EQ(240u, st.panelB.holdFrames);
    CHECK_STR("DJC Counter", st.panelB.value[0]);
    CHECK_STR("Fair F6 Hit!", st.panelB.value[1]);
    CHECK_EQ(kCharGradeEmerald, st.panelB.grade[1]);

    // Case B: Armor Broken (>120 KB) transitioning out of 0x0C into DamageFlyHi with hitstun > 0.
    in.frame = 40;
    in.manualReset = 1u;
    in.hmnHitDealt = 0u;
    in.cpuHitstun = 0;
    in.cpuDamage = 0.0f;
    in.hmnDamage = 80.0f;
    yoshiArmorStep(st, cfg, g, in, act);
    in.manualReset = 0u;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        yoshiArmorStep(st, cfg, g, in, act);
    }
    in.frame = 50;
    in.hmnStatus = kYoshiStJumpAerial;
    in.hmnHitstun = 0;
    yoshiArmorStep(st, cfg, g, in, act);
    in.frame = 52;
    in.hmnStatus = game::kStatusDamageFly;
    in.hmnHitstun = 24;
    in.hmnDamage = 96.0f;
    CHECK(yoshiArmorStep(st, cfg, g, in, act));
    CHECK_EQ(kYoshiOutArmorBroken, st.lastOutcome);
    CHECK_EQ(kCharSfxMiss, act.sfxCue);
    CHECK_EQ(0u, st.streak);
    CHECK_EQ(1u, st.bestStreak);
    CHECK_EQ(1u, st.totalArmorBreaks);
    CHECK_EQ(240u, st.panelB.holdFrames);
    CHECK_STR("Broken!", st.panelB.value[0]);

    // Case C: Hit without armor (Wait -> DamageHi) -> kYoshiOutHitNoArmor.
    in.frame = 70;
    in.manualReset = 1u;
    in.hmnStatus = game::kStatusWait;
    in.hmnHitstun = 0;
    in.hmnDamage = 40.0f;
    yoshiArmorStep(st, cfg, g, in, act);
    in.manualReset = 0u;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        yoshiArmorStep(st, cfg, g, in, act);
    }
    in.frame = 80;
    in.hmnStatus = game::kStatusDamage;
    in.hmnHitstun = 14;
    in.hmnDamage = 48.0f;
    CHECK(yoshiArmorStep(st, cfg, g, in, act));
    CHECK_EQ(kYoshiOutHitNoArmor, st.lastOutcome);
    CHECK_STR("No Armor", st.panelB.value[0]);

    // Case D: CPU swings and whiffs for > kYoshiWhiffTimeout frames -> kYoshiOutWhiff.
    in.frame = 100;
    in.manualReset = 1u;
    in.hmnStatus = game::kStatusWait;
    in.hmnHitstun = 0;
    in.hmnDamage = 40.0f;
    yoshiArmorStep(st, cfg, g, in, act);
    in.manualReset = 0u;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        yoshiArmorStep(st, cfg, g, in, act);
    }
    bool whiffed = false;
    for (int i = 0; i < 65; i++)
    {
        in.frame++;
        if (yoshiArmorStep(st, cfg, g, in, act))
        {
            whiffed = true;
            break;
        }
    }
    CHECK(whiffed);
    CHECK_EQ(kYoshiOutWhiff, st.lastOutcome);
    CHECK_STR("Whiffed", st.panelB.value[0]);

    // Case E: OnHit auto-reset commits immediately on clean armor tank without waiting for counter.
    cfg.autoReset = kYoshiResetOnHit;
    in.frame = 200;
    in.manualReset = 1u;
    yoshiArmorStep(st, cfg, g, in, act);
    in.manualReset = 0u;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        yoshiArmorStep(st, cfg, g, in, act);
    }
    in.frame = 210;
    in.hmnStatus = kYoshiStJumpAerial;
    in.hmnDamage = 47.0f;
    in.hmnHitstun = 0;
    CHECK(yoshiArmorStep(st, cfg, g, in, act));
    CHECK_EQ(kYoshiOutArmorTank, st.lastOutcome);
    CHECK_STR("Tanked!", st.panelB.value[0]);
    CHECK_STR("Tank Only", st.panelB.value[1]);
}

TEST(char_drills, all_5_engines_deterministic_rng_edge_clamping_and_nan_safety)
{
    StageGeometry badGeom;
    memset(&badGeom, 0, sizeof(badGeom));
    badGeom.floor.valid = true;
    badGeom.floor.leftX = makeQuietNan();
    badGeom.floor.rightX = makePosInf();
    badGeom.floor.centerY = makeQuietNan();
    badGeom.blast.valid = true;
    badGeom.blast.left = 10.0f;  // inverted blast box
    badGeom.blast.right = -10.0f;
    badGeom.blast.bottom = 50.0f;
    badGeom.blast.top = -50.0f;

    // 1. Luigi deterministic + bad geometry + garbage config + NaN inputs.
    LuigiMisfireState l1, l2;
    LuigiMisfireConfig lc;
    memset(&lc, 0xFF, sizeof(lc));
    LuigiMisfireInput lin;
    memset(&lin, 0, sizeof(lin));
    lin.ftKind = kLuigiFtKind;
    lin.x = makeQuietNan();
    lin.y = makePosInf();
    LuigiMisfireAction la1, la2;
    luigiMisfireReset(l1, 0xABCDEF01u);
    luigiMisfireReset(l2, 0xABCDEF01u);
    luigiMisfireStep(l1, lc, badGeom, lin, la1);
    luigiMisfireStep(l2, lc, badGeom, lin, la2);
    CHECK_NEAR(la1.warpX, la2.warpX, 1e-6);
    CHECK_EQ(la1.setLaBasic91, la2.setLaBasic91);
    CHECK(math::isFinitef(la1.warpX) && math::isFinitef(la1.warpY));

    // 2. IC Handoff deterministic + bad geometry + NaN inputs.
    IcHandoffState ic1, ic2;
    IcHandoffConfig icc;
    memset(&icc, 0xFF, sizeof(icc));
    IcHandoffInput icin;
    memset(&icin, 0, sizeof(icin));
    icin.ftKind = kIcFtPopo;
    icin.hasPartner = 1u;
    icin.popoX = makeQuietNan();
    icin.nanaX = makePosInf();
    IcHandoffAction ica1, ica2;
    icHandoffReset(ic1, 0xABCDEF02u);
    icHandoffReset(ic2, 0xABCDEF02u);
    icHandoffStep(ic1, icc, badGeom, icin, ica1);
    icHandoffStep(ic2, icc, badGeom, icin, ica2);
    CHECK_NEAR(ica1.popoWarpX, ica2.popoWarpX, 1e-6);
    CHECK(math::isFinitef(ica1.popoWarpX) && math::isFinitef(ica1.nanaWarpX) && math::isFinitef(ica1.cpuWarpX));

    // 3. Bomb Recovery deterministic + bad geometry + NaN inputs.
    BombRecoveryState b1, b2;
    BombRecoveryConfig bc;
    memset(&bc, 0xFF, sizeof(bc));
    BombRecoveryInput bin;
    memset(&bin, 0, sizeof(bin));
    bin.ftKind = kBombFtLink;
    bin.x = makeQuietNan();
    bin.damage = makePosInf();
    BombRecoveryAction ba1, ba2;
    bombRecoveryReset(b1, 0xABCDEF03u);
    bombRecoveryReset(b2, 0xABCDEF03u);
    bombRecoveryStep(b1, bc, badGeom, bin, ba1);
    bombRecoveryStep(b2, bc, badGeom, bin, ba2);
    CHECK_NEAR(ba1.warpX, ba2.warpX, 1e-6);
    CHECK_NEAR(ba1.warpY, ba2.warpY, 1e-6);
    CHECK(math::isFinitef(ba1.warpX) && math::isFinitef(ba1.warpY));

    // 4. PKT2 deterministic + bad geometry + NaN inputs.
    Pkt2State p1, p2;
    Pkt2Config pc;
    memset(&pc, 0xFF, sizeof(pc));
    Pkt2Input pin;
    memset(&pin, 0, sizeof(pin));
    pin.ftKind = kPktFtLucas;
    pin.x = makeQuietNan();
    pin.vx = makePosInf();
    Pkt2Action pa1, pa2;
    pkt2Reset(p1, 0xABCDEF04u);
    pkt2Reset(p2, 0xABCDEF04u);
    pkt2Step(p1, pc, badGeom, pin, pa1);
    pkt2Step(p2, pc, badGeom, pin, pa2);
    CHECK_NEAR(pa1.warpX, pa2.warpX, 1e-6);
    CHECK_NEAR(pa1.warpY, pa2.warpY, 1e-6);
    CHECK(math::isFinitef(pa1.warpX) && math::isFinitef(pa1.warpY));

    // 5. Yoshi Armor deterministic + bad geometry + NaN inputs.
    YoshiArmorState y1, y2;
    YoshiArmorConfig yc;
    memset(&yc, 0xFF, sizeof(yc));
    YoshiArmorInput yin;
    memset(&yin, 0, sizeof(yin));
    yin.ftKind = kYoshiFtKind;
    yin.hmnX = makeQuietNan();
    yin.hmnDamage = makePosInf();
    YoshiArmorAction ya1, ya2;
    yoshiArmorReset(y1, 0xABCDEF05u);
    yoshiArmorReset(y2, 0xABCDEF05u);
    yoshiArmorStep(y1, yc, badGeom, yin, ya1);
    yoshiArmorStep(y2, yc, badGeom, yin, ya2);
    CHECK_NEAR(ya1.hmnWarpX, ya2.hmnWarpX, 1e-6);
    CHECK_NEAR(ya1.cpuWarpX, ya2.cpuWarpX, 1e-6);
    CHECK(math::isFinitef(ya1.hmnWarpX) && math::isFinitef(ya1.cpuWarpX));
}

TEST(char_drills, yoshi_offstage_ledge_clamp_and_luigi_setup_power_preserved)
{
    StageGeometry g = makePs2Stage();

    // 1. Yoshi Offstage: CPU at right ledge edge must stop approaching and swing
    //    instead of walking offstage into an SD.
    YoshiArmorState ys;
    yoshiArmorReset(ys, 0x1234u);
    YoshiArmorConfig ycfg;
    yoshiArmorDefaults(ycfg);
    ycfg.position = kYoshiPosOffstage;
    ycfg.side = kCharSideRight;
    ycfg.attackDelay = kYoshiDelayOff;
    ycfg.cpuAttack = kYoshiAtkTilt;
    YoshiArmorInput yin;
    memset(&yin, 0, sizeof(yin));
    yin.ftKind = kYoshiFtKind;
    yin.frame = 1;
    YoshiArmorAction yact;
    yoshiArmorStep(ys, ycfg, g, yin, yact);
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        yin.frame++;
        yoshiArmorStep(ys, ycfg, g, yin, yact);
    }
    CharDrillStageBounds b;
    charDrillStageBounds(g, b);
    yin.hmnX = b.rightX + 24.0f; // Yoshi offstage right
    yin.cpuX = b.rightX - 4.0f;  // CPU right at the edge
    yin.frame++;
    yoshiArmorStep(ys, ycfg, g, yin, yact);
    CHECK(yact.cpuCmd.active != 0u);
    CHECK_EQ(kYoshiCpuSwing, ys.cpuSwingPhase);

    // 2. Luigi Misfire fired on 0x118 frame 0 (when FitLuigi.pac resets LA-Basic[92] = 27)
    //    must report the pre-launch setupPower (18%), not post-reset 27%.
    LuigiMisfireState ls;
    luigiMisfireReset(ls, 0x5678u);
    LuigiMisfireConfig lcfg;
    luigiMisfireDefaults(lcfg);
    lcfg.primeRate = kLuigiPrimeAlways;
    lcfg.storePower = 3u; // 18%
    LuigiMisfireInput lin;
    memset(&lin, 0, sizeof(lin));
    lin.ftKind = kLuigiFtKind;
    lin.frame = 1;
    LuigiMisfireAction lact;
    luigiMisfireStep(ls, lcfg, g, lin, lact);
    CHECK_EQ(18, lact.setLaBasic92);
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        lin.frame++;
        luigiMisfireStep(ls, lcfg, g, lin, lact);
    }
    lin.frame = 20;
    lin.status = kLuigiStHold;
    lin.laBasic91 = 7;
    lin.laBasic92 = 18;
    luigiMisfireStep(ls, lcfg, g, lin, lact);
    lin.frame = 32;
    lin.status = kLuigiStLaunch;
    lin.motionKind = kLuigiSubMisfire;
    lin.laBasic91 = 2;  // already reset on frame 0 of 0x118
    lin.laBasic92 = 27; // already reset on frame 0 of 0x118
    CHECK(luigiMisfireStep(ls, lcfg, g, lin, lact));
    CHECK_EQ(kLuigiOutMisfireFired, ls.lastOutcome);
    CHECK_STR("Missed (18%)", ls.panelB.value[1]);
}

TEST(char_drills, ic_30u_ledge_boundary_floor_ticks_overlay)
{
    FighterTechOverlaySlot slot;
    FighterTechOverlayInput in;
    FighterTechOverlayFrame fr;

    // 1. Center stage grounded Popo+Nana -> 30u floor ticks at [-55, +55] in calm Beam color.
    fighterTechOverlayResetSlot(slot);
    memset(&in, 0, sizeof(in));
    in.valid = true;
    in.overlayOn = true;
    in.ftKind = kFtEvalPopo;
    in.hasPartner = true;
    in.hasFloor = true;
    in.floorLeftX = -85.0f;
    in.floorRightX = 85.0f;
    in.x = 0.0f;
    in.partnerX = 4.0f;
    stepFighterTechOverlay(slot, in, fr);
    CHECK(fr.ray.active);
    CHECK_EQ(2u, static_cast<unsigned>(fr.ray.tickCount));
    CHECK_NEAR(-55.0f, fr.ray.ox, 1e-4);
    CHECK_NEAR(55.0f, fr.ray.ex, 1e-4);
    CHECK_NEAR(0.0f, fr.ray.tickFrac[0], 1e-4);
    CHECK_NEAR(1.0f, fr.ray.tickFrac[1], 1e-4);
    CHECK_EQ(static_cast<u8>(kFtoColBeam), fr.ray.colKind);

    // 2. Inside < 30u edge throw zone (x = -70) with desynced Nana -> Good (Emerald) edge ticks + Popo sync rails preserved.
    in.x = -70.0f;
    in.partnerX = -52.0f;
    stepFighterTechOverlay(slot, in, fr);
    CHECK(fr.ray.active);
    CHECK_EQ(static_cast<u8>(kFtoColGood), fr.ray.colKind);
    CHECK_EQ(static_cast<u8>(kFtoReachFloorTicks), fr.reach.kind);

    // 3. Offstage moving platform (outside main floor bounds) -> no floor ticks drawn.
    in.x = -110.0f;
    in.partnerX = -92.0f;
    stepFighterTechOverlay(slot, in, fr);
    CHECK(!fr.ray.active);

    // 4. Solo Popo (isSopo) -> strict 0-pixel no-op.
    in.x = 0.0f;
    in.partnerX = 0.0f;
    in.isSopo = true;
    stepFighterTechOverlay(slot, in, fr);
    CHECK(!fr.ray.active);
    CHECK_EQ(static_cast<u8>(kFtoReachNone), fr.reach.kind);
}
