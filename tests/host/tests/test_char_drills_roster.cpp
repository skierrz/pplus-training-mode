// Host unit tests for expanded roster Character Training pure-C++03 drill cores:
//   - src/extra/char_drill_common_core.h (expanded roster catalog + dual-drill helpers)
//   - src/extra/char_drill_spacie_shorten_core.h
//   - src/extra/char_drill_tether_survival_core.h
//   - src/extra/char_drill_bowser_armor_core.h
//   - src/extra/char_drill_ganon_reflect_core.h
//   - src/extra/char_drill_gnw_core.h (Bucket Brake + Judge Parity)
//   - src/extra/char_drill_wall_recovery_core.h (Mario Up-B WJ + Knuckles Climb)
//   - src/extra/char_drill_ic_belay_core.h
#include <string.h>

#include "extra/char_drill_bowser_armor_core.h"
#include "extra/char_drill_common_core.h"
#include "extra/char_drill_ganon_reflect_core.h"
#include "extra/char_drill_gnw_core.h"
#include "extra/char_drill_ic_belay_core.h"
#include "extra/char_drill_ic_handoff_core.h"
#include "extra/char_drill_lucario_asc_core.h"
#include "extra/char_drill_lucas_magnet_core.h"
#include "extra/char_drill_pika_qac_core.h"
#include "extra/char_drill_luigi_misfire_core.h"
#include "extra/char_drill_spacie_shorten_core.h"
#include "extra/char_drill_tether_survival_core.h"
#include "extra/char_drill_wall_recovery_core.h"
#include "host/test.h"

using namespace tm;
using namespace tm::extra;

namespace {
    static StageGeometry makePs2StageW2()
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

    static StageGeometry makeBattlefieldStageW2()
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

    static float makeQuietNanW2()
    {
        u32 bits = 0x7FC00000u;
        float out = 0.0f;
        memcpy(&out, &bits, sizeof(out));
        return out;
    }

    static float makePosInfW2()
    {
        u32 bits = 0x7F800000u;
        float out = 0.0f;
        memcpy(&out, &bits, sizeof(out));
        return out;
    }

    static void addEvW2(CharDrillStatusEvent* evs, u8& count, s16 status, s16 prev, s16 motion, u8 air)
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

    static bool isPlainAsciiStr(const char* s)
    {
        if (s == NULL)
        {
            return false;
        }
        for (int i = 0; s[i] != '\0'; i++)
        {
            const unsigned char c = static_cast<unsigned char>(s[i]);
            if (c < 0x20u || c > 0x7Eu)
            {
                return false;
            }
        }
        return true;
    }

    static bool checkPanelBConcise(const CharDrillPanelB& p)
    {
        if (p.valid != 1u || p.holdFrames != kCharPanelHoldFrames)
        {
            return false;
        }
        for (int r = 0; r < kCharPanelRows; r++)
        {
            const size_t lLen = strlen(p.label[r]);
            const size_t vLen = strlen(p.value[r]);
            if (!isPlainAsciiStr(p.label[r]) || !isPlainAsciiStr(p.value[r]))
            {
                return false;
            }
            if (lLen == 0u || lLen > 10u)
            {
                return false;
            }
            // Rows 0 & 1 stay <= 11 chars to avoid any squeeze inside 114px Panel B; row 2 streak <= 14 chars.
            const size_t vCap = (r < 2) ? 11u : 14u;
            if (vLen == 0u || vLen > vCap)
            {
                return false;
            }
        }
        return true;
    }
}

TEST(char_drills_roster, catalog_expanded_9_drills_dual_drill_helpers_and_titles)
{
    CHECK_EQ(21, kCharDrillCount);

    // Verify all 11 expanded-roster fighter IDs and primary drill assignments.
    CHECK_EQ(0x00, kCdFtMario);
    CHECK_EQ(0x06, kCdFtFox);
    CHECK_EQ(0x07, kCdFtPikachu);
    CHECK_EQ(0x0B, kCdFtBowser);
    CHECK_EQ(0x12, kCdFtGnw);
    CHECK_EQ(0x13, kCdFtFalco);
    CHECK_EQ(0x14, kCdFtGanondorf);
    CHECK_EQ(0x18, kCdFtZss);
    CHECK_EQ(0x1F, kCdFtIvysaur);
    CHECK_EQ(0x2D, kCdFtKnuckles);
    CHECK_EQ(0x30, kCdFtGigaBowser);

    CHECK_EQ(kCharDrillSpacieShorten, charDrillForFighter(kCdFtFox));
    CHECK_EQ(kCharDrillSpacieShorten, charDrillForFighter(kCdFtFalco));
    CHECK_EQ(kCharDrillTetherSurvival, charDrillForFighter(kCdFtZss));
    CHECK_EQ(kCharDrillTetherSurvival, charDrillForFighter(kCdFtIvysaur));
    CHECK_EQ(kCharDrillBowserArmor, charDrillForFighter(kCdFtBowser));
    CHECK_EQ(kCharDrillBowserArmor, charDrillForFighter(kCdFtGigaBowser));
    CHECK_EQ(kCharDrillGanonReflect, charDrillForFighter(kCdFtGanondorf));
    CHECK_EQ(kCharDrillGnwBucketBrake, charDrillForFighter(kCdFtGnw));
    CHECK_EQ(kCharDrillMarioWallJump, charDrillForFighter(kCdFtMario));
    CHECK_EQ(kCharDrillKnucklesClimb, charDrillForFighter(kCdFtKnuckles));
    CHECK_EQ(kCharDrillIcHandoff, charDrillForFighter(kCdFtPopo));
    CHECK_EQ(kCharDrillIcHandoff, charDrillForFighter(kCdFtNana));
    CHECK_EQ(kCharDrillPikaQac, charDrillForFighter(kCdFtPikachu));
    CHECK_EQ(1u, charDrillCountForFighter(kCdFtPikachu));
    CHECK(charDrillMatchesFighter(kCharDrillPikaQac, kCdFtPikachu));
    CHECK_EQ(kCharArchE2, charDrillMeta(kCharDrillPikaQac).archetype);
    CHECK_EQ(0u, charDrillMeta(kCharDrillPikaQac).requiresCpu);

    // Dual-drill fighters: G&W (Bucket Brake / Judge Parity), ICs (Handoff / Belay), Lucas (PKT2 / Magnet Juggling).
    CHECK_EQ(2u, charDrillCountForFighter(kCdFtGnw));
    CHECK_EQ(2u, charDrillCountForFighter(kCdFtPopo));
    CHECK_EQ(2u, charDrillCountForFighter(kCdFtNana));
    CHECK_EQ(2u, charDrillCountForFighter(kCdFtLucas));
    CHECK_EQ(1u, charDrillCountForFighter(kCdFtNess));
    CHECK_EQ(1u, charDrillCountForFighter(kCdFtFox));
    CHECK_EQ(1u, charDrillCountForFighter(kCdFtMario));
    CHECK_EQ(1u, charDrillCountForFighter(kCdFtKnuckles));
    CHECK_EQ(0u, charDrillCountForFighter(0x01));
    CHECK_EQ(0u, charDrillCountForFighter(-1));

    CHECK_EQ(kCharDrillGnwBucketBrake, charDrillForFighterVariant(kCdFtGnw, 0u));
    CHECK_EQ(kCharDrillGnwJudge, charDrillForFighterVariant(kCdFtGnw, 1u));
    CHECK_EQ(kCharDrillGnwBucketBrake, charDrillForFighterVariant(kCdFtGnw, 7u));
    CHECK_EQ(kCharDrillIcHandoff, charDrillForFighterVariant(kCdFtPopo, 0u));
    CHECK_EQ(kCharDrillIcBelay, charDrillForFighterVariant(kCdFtPopo, 1u));
    CHECK_EQ(kCharDrillIcBelay, charDrillForFighterVariant(kCdFtNana, 1u));
    CHECK_EQ(kCharDrillPkt2Recovery, charDrillForFighterVariant(kCdFtLucas, 0u));
    CHECK_EQ(kCharDrillLucasMagnet, charDrillForFighterVariant(kCdFtLucas, 1u));
    CHECK_EQ(kCharDrillMarioWallJump, charDrillForFighterVariant(kCdFtMario, 1u));
    CHECK_EQ(kCharDrillNone, charDrillForFighterVariant(0x01, 1u));

    CHECK_EQ(kCharDrillGnwJudge, charDrillAlternateForFighter(kCdFtGnw, kCharDrillGnwBucketBrake));
    CHECK_EQ(kCharDrillGnwBucketBrake, charDrillAlternateForFighter(kCdFtGnw, kCharDrillGnwJudge));
    CHECK_EQ(kCharDrillIcBelay, charDrillAlternateForFighter(kCdFtPopo, kCharDrillIcHandoff));
    CHECK_EQ(kCharDrillIcHandoff, charDrillAlternateForFighter(kCdFtPopo, kCharDrillIcBelay));
    CHECK_EQ(kCharDrillIcBelay, charDrillAlternateForFighter(kCdFtNana, kCharDrillIcHandoff));
    CHECK_EQ(kCharDrillLucasMagnet, charDrillAlternateForFighter(kCdFtLucas, kCharDrillPkt2Recovery));
    CHECK_EQ(kCharDrillPkt2Recovery, charDrillAlternateForFighter(kCdFtLucas, kCharDrillLucasMagnet));
    CHECK_EQ(kCharDrillMarioWallJump, charDrillAlternateForFighter(kCdFtMario, kCharDrillMarioWallJump));
    CHECK_EQ(kCharDrillNone, charDrillAlternateForFighter(0x01, 0u));

    // Match checks for dual drills & paired fighters.
    CHECK(charDrillMatchesFighter(kCharDrillGnwBucketBrake, kCdFtGnw));
    CHECK(charDrillMatchesFighter(kCharDrillGnwJudge, kCdFtGnw));
    CHECK(charDrillMatchesFighter(kCharDrillIcHandoff, kCdFtPopo));
    CHECK(charDrillMatchesFighter(kCharDrillIcBelay, kCdFtPopo));
    CHECK(charDrillMatchesFighter(kCharDrillIcBelay, kCdFtNana));
    CHECK(charDrillMatchesFighter(kCharDrillSpacieShorten, kCdFtFox));
    CHECK(charDrillMatchesFighter(kCharDrillSpacieShorten, kCdFtFalco));
    CHECK(charDrillMatchesFighter(kCharDrillTetherSurvival, kCdFtZss));
    CHECK(charDrillMatchesFighter(kCharDrillTetherSurvival, kCdFtIvysaur));
    CHECK(charDrillMatchesFighter(kCharDrillBowserArmor, kCdFtBowser));
    CHECK(charDrillMatchesFighter(kCharDrillBowserArmor, kCdFtGigaBowser));
    CHECK(!charDrillMatchesFighter(kCharDrillGnwJudge, kCdFtMario));
    CHECK(!charDrillMatchesFighter(kCharDrillIcBelay, kCdFtFox));

    // Archetypes & CPU flags for all 9 expanded-roster drills.
    CHECK_EQ(kCharArchE2, charDrillMeta(kCharDrillSpacieShorten).archetype);
    CHECK_EQ(kCharArchE1, charDrillMeta(kCharDrillTetherSurvival).archetype);
    CHECK_EQ(kCharArchE3, charDrillMeta(kCharDrillBowserArmor).archetype);
    CHECK_EQ(kCharArchE3, charDrillMeta(kCharDrillGanonReflect).archetype);
    CHECK_EQ(kCharArchE3, charDrillMeta(kCharDrillGnwBucketBrake).archetype);
    CHECK_EQ(kCharArchE4, charDrillMeta(kCharDrillGnwJudge).archetype);
    CHECK_EQ(kCharArchE1, charDrillMeta(kCharDrillMarioWallJump).archetype);
    CHECK_EQ(kCharArchE1, charDrillMeta(kCharDrillKnucklesClimb).archetype);
    CHECK_EQ(kCharArchE1, charDrillMeta(kCharDrillIcBelay).archetype);

    CHECK_EQ(0u, charDrillMeta(kCharDrillSpacieShorten).requiresCpu);
    CHECK_EQ(1u, charDrillMeta(kCharDrillTetherSurvival).requiresCpu);
    CHECK_EQ(1u, charDrillMeta(kCharDrillBowserArmor).requiresCpu);
    CHECK_EQ(1u, charDrillMeta(kCharDrillGanonReflect).requiresCpu);
    CHECK_EQ(0u, charDrillMeta(kCharDrillGnwBucketBrake).requiresCpu);
    CHECK_EQ(1u, charDrillMeta(kCharDrillGnwJudge).requiresCpu);
    CHECK_EQ(0u, charDrillMeta(kCharDrillMarioWallJump).requiresCpu);
    CHECK_EQ(0u, charDrillMeta(kCharDrillKnucklesClimb).requiresCpu);
    CHECK_EQ(0u, charDrillMeta(kCharDrillIcBelay).requiresCpu);

    for (int id = 10; id < kCharDrillCount; id++)
    {
        const CharDrillMeta& m = charDrillMeta(static_cast<CharDrillId>(id));
        CHECK_EQ(id, static_cast<int>(m.id));
        CHECK_EQ(1u, m.autoTechOverlay);
        CHECK(isPlainAsciiStr(m.title) && m.title[0] != '\0');
    }
}

TEST(char_drills_roster, spacie_shorten_distances_tiers_and_fsm_fox_and_falco)
{
    // Verified P+ 3.2.1b travel tables (FitFoxMotionEtc / FitFalcoMotionEtc).
    CHECK_NEAR(19.62, spacieExpectedDistance(kSpacieFtFox, false, kSpacieTierShort), 0.01);
    CHECK_NEAR(39.25, spacieExpectedDistance(kSpacieFtFox, false, kSpacieTierMid), 0.01);
    CHECK_NEAR(58.87, spacieExpectedDistance(kSpacieFtFox, false, kSpacieTierFull), 0.01);
    CHECK_NEAR(28.80, spacieExpectedDistance(kSpacieFtFox, true, kSpacieTierShort), 0.01);
    CHECK_NEAR(48.43, spacieExpectedDistance(kSpacieFtFox, true, kSpacieTierMid), 0.01);
    CHECK_NEAR(68.05, spacieExpectedDistance(kSpacieFtFox, true, kSpacieTierLong), 0.01);
    CHECK_NEAR(87.67, spacieExpectedDistance(kSpacieFtFox, true, kSpacieTierFull), 0.01);

    CHECK_NEAR(17.57, spacieExpectedDistance(kSpacieFtFalco, false, kSpacieTierShort), 0.01);
    CHECK_NEAR(35.14, spacieExpectedDistance(kSpacieFtFalco, false, kSpacieTierMid), 0.01);
    CHECK_NEAR(52.71, spacieExpectedDistance(kSpacieFtFalco, false, kSpacieTierFull), 0.01);
    CHECK_NEAR(28.80, spacieExpectedDistance(kSpacieFtFalco, true, kSpacieTierShort), 0.01);
    CHECK_NEAR(46.37, spacieExpectedDistance(kSpacieFtFalco, true, kSpacieTierMid), 0.01);
    CHECK_NEAR(63.94, spacieExpectedDistance(kSpacieFtFalco, true, kSpacieTierLong), 0.01);
    CHECK_NEAR(81.51, spacieExpectedDistance(kSpacieFtFalco, true, kSpacieTierFull), 0.01);

    CHECK_EQ(19, spacieEarliestCheckFrame(kSpacieFtFox));
    CHECK_EQ(15, spacieEarliestCheckFrame(kSpacieFtFalco));

    // Tier classification from |x - dashStartX| and dashFrames fallback.
    CHECK_EQ(kSpacieTierShort, spacieClassifyTier(kSpacieFtFox, true, 28.8f, 0u, true));
    CHECK_EQ(kSpacieTierMid, spacieClassifyTier(kSpacieFtFox, true, 48.4f, 1u, true));
    CHECK_EQ(kSpacieTierLong, spacieClassifyTier(kSpacieFtFox, true, 68.0f, 2u, true));
    CHECK_EQ(kSpacieTierFull, spacieClassifyTier(kSpacieFtFox, true, 87.6f, 3u, false));
    CHECK_EQ(kSpacieTierShort, spacieClassifyTier(kSpacieFtFalco, false, 17.6f, 1u, true));
    CHECK_EQ(kSpacieTierMid, spacieClassifyTier(kSpacieFtFalco, false, 35.1f, 2u, true));
    CHECK_EQ(kSpacieTierFull, spacieClassifyTier(kSpacieFtFalco, false, 52.7f, 3u, false));
    CHECK_EQ(kSpacieTierMid, spacieClassifyTier(kSpacieFtFox, true, 0.2f, 1u, true));

    // Full FSM: Fox offstage Mid shorten -> ledge sweetspot -> PASS.
    StageGeometry bf = makeBattlefieldStageW2();
    SpacieShortenState st;
    SpacieShortenConfig cfg;
    SpacieShortenInput in;
    SpacieShortenAction act;
    spacieShortenDefaults(cfg);
    cfg.targetMode = kSpacieTargetMid;
    cfg.position = kSpaciePosOffstage;
    cfg.side = kCharSideLeft;
    cfg.autoReset = 0u;
    spacieShortenReset(st, 0x53503131u);
    memset(&in, 0, sizeof(in));
    in.ftKind = kSpacieFtFox;
    in.airborne = 1u;

    for (int f = 1; f <= 1 + kCharSetupSettleFrames; f++)
    {
        in.frame = f;
        spacieShortenStep(st, cfg, bf, in, act);
    }
    CHECK_EQ(kRepActive, st.phase);
    CHECK_EQ(kSpacieTierMid, st.activeTargetTier);

    // Start (0) -> Dash 1f (1, RA-Bit[17]=1) -> End (2) -> CliffCatch at 48.4u displacement.
    in.frame = 10;
    in.status = kSpacieStSpecialS;
    in.motionKind = kSpacieSubAirStart;
    in.raBasic0 = kSpaciePhaseStart;
    in.x = bf.leftLedge.x - 48.4f;
    in.y = -2.0f;
    CHECK(!spacieShortenStep(st, cfg, bf, in, act));

    in.frame = 29;
    in.raBasic0 = kSpaciePhaseDash;
    in.raBit17 = 1u;
    in.x = bf.leftLedge.x - 28.8f;
    CHECK(!spacieShortenStep(st, cfg, bf, in, act));
    CHECK_EQ(1u, st.dashFrames);
    CHECK_EQ(1u, st.sawShortenBit);

    in.frame = 34;
    in.raBasic0 = kSpaciePhaseEnd;
    in.x = bf.leftLedge.x - 1.0f;
    CHECK(!spacieShortenStep(st, cfg, bf, in, act));

    in.frame = 36;
    in.status = game::kStatusCliffCatch;
    in.x = bf.leftLedge.x;
    CHECK(spacieShortenStep(st, cfg, bf, in, act));
    CHECK_EQ(kSpacieOutExactLedge, st.lastOutcome);
    CHECK_EQ(kSpacieTierMid, st.lastTier);
    CHECK_EQ(kCharSfxSuccess, act.sfxCue);
    CHECK_EQ(1u, st.streak);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("Sweetspot!", st.panelB.value[0]);

    // Falco grounded stage Short target -> Full overshoot (no B) -> FAIL, streak resets.
    cfg.targetMode = kSpacieTargetShort;
    cfg.position = kSpaciePosStage;
    cfg.side = kCharSideRight;
    in.ftKind = kSpacieFtFalco;
    in.airborne = 0u;
    in.raBit17 = 0u;
    in.frame = 50;
    in.manualReset = 1u;
    spacieShortenStep(st, cfg, bf, in, act);
    in.manualReset = 0u;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        spacieShortenStep(st, cfg, bf, in, act);
    }

    in.frame = 60;
    in.status = kSpacieStSpecialS;
    in.motionKind = kSpacieSubGndStart;
    in.raBasic0 = kSpaciePhaseStart;
    in.x = -50.0f;
    spacieShortenStep(st, cfg, bf, in, act);
    for (int d = 0; d < 3; d++)
    {
        in.frame++;
        in.raBasic0 = kSpaciePhaseDash;
        in.x += 17.57f;
        spacieShortenStep(st, cfg, bf, in, act);
    }
    in.frame++;
    in.status = game::kStatusWait;
    CHECK(spacieShortenStep(st, cfg, bf, in, act));
    CHECK_EQ(kSpacieOutFullOvershoot, st.lastOutcome);
    CHECK_EQ(kSpacieTierFull, st.lastTier);
    CHECK_EQ(0u, st.streak);
    CHECK_EQ(1u, st.bestStreak);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("Full (No B)", st.panelB.value[0]);

    // Wrong tier: ground Mid when Short was requested.
    in.frame = 90;
    in.manualReset = 1u;
    spacieShortenStep(st, cfg, bf, in, act);
    in.manualReset = 0u;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        spacieShortenStep(st, cfg, bf, in, act);
    }
    in.frame = 100;
    in.status = kSpacieStSpecialS;
    in.motionKind = kSpacieSubGndStart;
    in.raBasic0 = kSpaciePhaseStart;
    in.x = -50.0f;
    spacieShortenStep(st, cfg, bf, in, act);
    in.frame = 115;
    in.raBasic0 = kSpaciePhaseDash;
    in.raBit17 = 1u;
    in.x = -14.86f; // 35.14u = Falco ground Mid
    spacieShortenStep(st, cfg, bf, in, act);
    in.frame = 120;
    in.status = game::kStatusWait;
    CHECK(spacieShortenStep(st, cfg, bf, in, act));
    CHECK_EQ(kSpacieOutWrongTier, st.lastOutcome);
    CHECK_EQ(kSpacieTierMid, st.lastTier);
    CHECK(checkPanelBConcise(st.panelB));

    // 0-step air shorten (28.80u, dashFrames == 0) + full auto-reset FSM lifecycle.
    cfg.targetMode = kSpacieTargetShort;
    cfg.position = kSpaciePosOffstage;
    cfg.side = kCharSideLeft;
    cfg.autoReset = 1u;
    in.ftKind = kSpacieFtFox;
    in.airborne = 1u;
    in.raBit17 = 0u;
    in.frame = 150;
    in.manualReset = 1u;
    spacieShortenStep(st, cfg, bf, in, act);
    in.manualReset = 0u;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        spacieShortenStep(st, cfg, bf, in, act);
    }
    in.frame = 160;
    in.status = kSpacieStSpecialS;
    in.motionKind = kSpacieSubAirStart;
    in.raBasic0 = kSpaciePhaseStart;
    in.x = bf.leftLedge.x - 28.8f;
    spacieShortenStep(st, cfg, bf, in, act);
    in.frame = 179; // 0-step air shorten directly 0 -> 2 (End)
    in.raBasic0 = kSpaciePhaseEnd;
    in.raBit17 = 1u;
    in.x = bf.leftLedge.x - 2.0f;
    spacieShortenStep(st, cfg, bf, in, act);
    in.frame = 182;
    in.status = game::kStatusCliffCatch;
    in.x = bf.leftLedge.x;
    CHECK(spacieShortenStep(st, cfg, bf, in, act));
    CHECK_EQ(kSpacieOutExactLedge, st.lastOutcome);
    CHECK_EQ(kSpacieTierShort, st.lastTier);
    CHECK_EQ(0u, st.dashFrames);
    CHECK_EQ(kRepResult, st.phase);
    for (int i = 0; i < kCharResultBeatFrames; i++)
    {
        in.frame++;
        spacieShortenStep(st, cfg, bf, in, act);
    }
    CHECK_EQ(kRepReset, st.phase);
    for (int i = 0; i < kCharResetBeatFrames; i++)
    {
        in.frame++;
        spacieShortenStep(st, cfg, bf, in, act);
    }
    CHECK_EQ(kRepSetup, st.phase);
    CHECK_EQ(1u, act.requestWarp);
}

TEST(char_drills_roster, tether_survival_boxes_hog_pop_mix_yield_and_0x83_fail)
{
    // Verified P+ 3.2.1b tether ledge-grab boxes (Section 5 corrections).
    // ZSS Side-B / Zair: X[0..57], Y[-10..38].
    CHECK(tetherInLedgeBox(kTetherFtZss, kTetherMoveSideOrZair, -57.0f, -38.0f, 1.0f, 0.0f, 0.0f));
    CHECK(!tetherInLedgeBox(kTetherFtZss, kTetherMoveSideOrZair, -58.0f, -10.0f, 1.0f, 0.0f, 0.0f));
    CHECK(!tetherInLedgeBox(kTetherFtZss, kTetherMoveSideOrZair, 1.0f, 0.0f, 1.0f, 0.0f, 0.0f));
    // ZSS Up-B: X[-15..37], Y[10..67].
    CHECK(tetherInLedgeBox(kTetherFtZss, kTetherMoveUpB, -37.0f, -67.0f, 1.0f, 0.0f, 0.0f));
    CHECK(tetherInLedgeBox(kTetherFtZss, kTetherMoveUpB, 14.0f, -20.0f, 1.0f, 0.0f, 0.0f));
    CHECK(!tetherInLedgeBox(kTetherFtZss, kTetherMoveUpB, -38.0f, -20.0f, 1.0f, 0.0f, 0.0f));
    CHECK(!tetherInLedgeBox(kTetherFtZss, kTetherMoveUpB, -10.0f, -5.0f, 1.0f, 0.0f, 0.0f));
    // Ivysaur Up-B: X[-10..+50], Y[-15..+50] (NOT +60!).
    CHECK(tetherInLedgeBox(kTetherFtIvysaur, kTetherMoveUpB, -50.0f, -50.0f, 1.0f, 0.0f, 0.0f));
    CHECK(!tetherInLedgeBox(kTetherFtIvysaur, kTetherMoveUpB, -51.0f, -20.0f, 1.0f, 0.0f, 0.0f));
    CHECK(!tetherInLedgeBox(kTetherFtIvysaur, kTetherMoveUpB, -59.0f, -20.0f, 1.0f, 0.0f, 0.0f));

    // Case A: CPU Ledge-Hog Always -> ZSS reels into occupied ledge -> 0x7A pop (30f lag) -> lands onstage -> PASS.
    StageGeometry ps2 = makePs2StageW2();
    TetherSurvivalState st;
    TetherSurvivalConfig cfg;
    TetherSurvivalInput in;
    TetherSurvivalAction act;
    tetherSurvivalDefaults(cfg);
    cfg.hogMode = kTetherHogAlways;
    cfg.side = kCharSideLeft;
    cfg.autoReset = 0u;
    tetherSurvivalReset(st, 0x54453131u);
    memset(&in, 0, sizeof(in));
    in.ftKind = kTetherFtZss;
    in.hmnAirborne = 1u;
    in.hmnX = ps2.leftLedge.x - 36.0f;
    in.hmnY = -20.0f;
    in.cpuStatus = game::kStatusCliffWait;

    in.frame = 1;
    tetherSurvivalStep(st, cfg, ps2, in, act);
    CHECK_EQ(1u, act.requestWarp);
    CHECK_EQ(1u, act.cpuWarpToLedge);
    CHECK_EQ(1u, act.resetTetherVar);
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        tetherSurvivalStep(st, cfg, ps2, in, act);
    }
    CHECK_EQ(kRepActive, st.phase);

    in.frame = 15;
    in.hmnStatus = kTetherStHang;
    in.laBasic62 = 1;
    CHECK(!tetherSurvivalStep(st, cfg, ps2, in, act));
    CHECK_EQ(1u, st.sawTetherAttach);
    CHECK_EQ(1u, act.cpuCmd.hoggingLedge);
    CHECK_EQ(0u, act.cpuCmd.buttons); // CPU holds ledge calmly

    in.frame = 20;
    in.hmnStatus = kTetherStHogPop; // 0x7A Cliff_Jump2
    in.hmnMotionKind = kTetherSubHogPop;
    in.laFloat7 = -3.0f;
    in.laFloat0 = 30.0f;
    CHECK(!tetherSurvivalStep(st, cfg, ps2, in, act));
    CHECK_EQ(1u, st.sawHogPop);
    CHECK_EQ(30u, st.lastLagFrames);

    in.frame = 36;
    in.hmnStatus = kTetherStHeavyLand; // 0x19 LandingFallSpecial
    in.hmnAirborne = 0u;
    in.hmnX = ps2.leftLedge.x + 18.0f;
    in.hmnY = 0.0f;
    CHECK(tetherSurvivalStep(st, cfg, ps2, in, act));
    CHECK_EQ(kTetherOutHogSurvived, st.lastOutcome);
    CHECK_EQ(1u, st.sawHeavyLand);
    CHECK_EQ(1u, st.totalHogSurvivals);
    CHECK_EQ(1u, st.streak);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("Pop Saved", st.panelB.value[0]);
    CHECK_STR("Pop (30f)", st.panelB.value[1]);

    // Case B: Mix mode yield roll -> open ledge -> Ivysaur clean tether sweetspot.
    cfg.hogMode = kTetherHogMix;
    in.ftKind = kTetherFtIvysaur;
    in.hmnMotionKind = 0;
    in.hmnAirborne = 1u;
    in.hmnX = ps2.leftLedge.x - 32.0f;
    in.hmnY = -18.0f;
    in.laFloat0 = 0.0f;
    in.laFloat7 = 0.0f;
    // Find a yield rep deterministically in Mix mode.
    bool gotYieldRep = false;
    for (int tries = 0; tries < 16; tries++)
    {
        in.frame += 5;
        in.manualReset = 1u;
        tetherSurvivalStep(st, cfg, ps2, in, act);
        in.manualReset = 0u;
        if (st.repHogActive == 0u)
        {
            gotYieldRep = true;
            break;
        }
    }
    CHECK(gotYieldRep);
    // While CPU is still falling toward the ledge (not yet grabbed), Mixup must NOT
    // press Guard (midair airdodge) and must re-request cpuWarpToLedge on watchdog expiry.
    in.cpuStatus = game::kStatusFall;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        tetherSurvivalStep(st, cfg, ps2, in, act);
        CHECK_EQ(0u, act.cpuCmd.buttons);
    }
    bool sawCpuRetry = false;
    for (int i = 0; i < 6; i++)
    {
        in.frame++;
        in.hmnStatus = game::kStatusFall;
        tetherSurvivalStep(st, cfg, ps2, in, act);
        CHECK_EQ(0u, act.cpuCmd.buttons);
        if (act.cpuWarpToLedge != 0u)
        {
            sawCpuRetry = true;
            break;
        }
    }
    CHECK(sawCpuRetry);
    // During 7f CliffCatch (0x74), Mix-yield must wait for CliffWait (0x75) before pressing Guard.
    in.cpuStatus = game::kStatusCliffCatch;
    in.frame++;
    in.hmnStatus = kTetherStSpecialHi;
    tetherSurvivalStep(st, cfg, ps2, in, act);
    CHECK_EQ(0u, act.cpuCmd.yieldTriggered);
    CHECK_EQ(0u, act.cpuCmd.buttons);
    // Once CPU reaches CliffWait (0x75), Ivysaur Vine Whip triggers clean ledge-roll yield.
    in.cpuStatus = game::kStatusCliffWait;
    in.frame++;
    in.hmnStatus = kTetherStSpecialHi; // Ivysaur Vine Whip starts tether -> CPU yields with roll
    tetherSurvivalStep(st, cfg, ps2, in, act);
    CHECK_EQ(1u, act.cpuCmd.yieldTriggered);
    CHECK((act.cpuCmd.buttons & kCdBtnGuard) != 0u);

    in.frame++;
    in.hmnStatus = kTetherStRewind;
    in.laBasic62 = 2;
    tetherSurvivalStep(st, cfg, ps2, in, act);
    in.frame++;
    in.hmnStatus = game::kStatusCliffCatch;
    CHECK(tetherSurvivalStep(st, cfg, ps2, in, act));
    CHECK_EQ(kTetherOutLedgeSweetspot, st.lastOutcome);
    CHECK_EQ(2u, st.streak);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("Sweetspot!", st.panelB.value[0]);
    CHECK_STR("Tether #2", st.panelB.value[1]);

    // Case C: 0x83 AirLassoFailure -> SD -> kTetherOutTetherFail (FAIL).
    cfg.hogMode = kTetherHogOff;
    in.frame += 10;
    in.manualReset = 1u;
    tetherSurvivalStep(st, cfg, ps2, in, act);
    in.manualReset = 0u;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        tetherSurvivalStep(st, cfg, ps2, in, act);
    }
    in.frame++;
    in.hmnStatus = kTetherStFailure;
    in.laBasic62 = 3;
    tetherSurvivalStep(st, cfg, ps2, in, act);
    CHECK_EQ(0u, act.cpuCmd.active);
    CHECK_EQ(1u, st.sawTetherFail);

    in.frame++;
    in.hmnStatus = game::kStatusDead;
    in.hmnOutOfPlay = 1u;
    CHECK(tetherSurvivalStep(st, cfg, ps2, in, act));
    CHECK_EQ(kTetherOutTetherFail, st.lastOutcome);
    CHECK_EQ(1u, st.totalTetherFails);
    CHECK_EQ(0u, st.streak);
    CHECK_EQ(2u, st.bestStreak);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("Tether Fail", st.panelB.value[0]);
    CHECK_STR("Too Far", st.panelB.value[1]);
}

TEST(char_drills_roster, bowser_armor_verified_move_table_live_modes_and_punish)
{
    // Verified Bowser (0x0B) armored moves ONLY:
    CHECK(bowserMoveHasVerifiedArmor(kBowserFtBowser, game::kStatusSquatWait, 0));
    CHECK(bowserMoveHasVerifiedArmor(kBowserFtBowser, game::kStatusSquatF, 0));
    CHECK(bowserMoveHasVerifiedArmor(kBowserFtBowser, game::kStatusSquatB, 0));
    CHECK(bowserMoveHasVerifiedArmor(kBowserFtBowser, game::kStatusAttackDash, 0));
    CHECK(bowserMoveHasVerifiedArmor(kBowserFtBowser, game::kStatusAttackS4Hold, 0));
    CHECK(bowserMoveHasVerifiedArmor(kBowserFtBowser, game::kStatusAttackLw4Hold, 0));
    CHECK(bowserMoveHasVerifiedArmor(kBowserFtBowser, game::kStatusAttackHi4Hold, 0));
    CHECK(bowserMoveHasVerifiedArmor(kBowserFtBowser, game::kStatusAttackS4, 0));
    CHECK(bowserMoveHasVerifiedArmor(kBowserFtBowser, game::kStatusAttackLw4, 0));
    CHECK(bowserMoveHasVerifiedArmor(kBowserFtBowser, game::kStatusAttackHi4, 0));
    CHECK(bowserMoveHasVerifiedArmor(kBowserFtBowser, game::kStatusAttackAir, kBowserMotionNair));
    CHECK(bowserMoveHasVerifiedArmor(kBowserFtBowser, game::kStatusThrow, 0));
    CHECK(bowserMoveHasVerifiedArmor(kBowserFtBowser, game::kStatusSpecialLw, 0));
    CHECK(bowserMoveHasVerifiedArmor(kBowserFtBowser, kBowserStSpecialLwLand, 0));

    // Strictly NO armor on Bowser Tilts, Fair/Bair/Uair/Dair, Side-B, or Up-B!
    CHECK(!bowserMoveHasVerifiedArmor(kBowserFtBowser, game::kStatusAttackS3, 0));
    CHECK(!bowserMoveHasVerifiedArmor(kBowserFtBowser, game::kStatusAttackHi3, 0));
    CHECK(!bowserMoveHasVerifiedArmor(kBowserFtBowser, game::kStatusAttackLw3, 0));
    CHECK(!bowserMoveHasVerifiedArmor(kBowserFtBowser, game::kStatusAttackAir, kBowserMotionFair));
    CHECK(!bowserMoveHasVerifiedArmor(kBowserFtBowser, game::kStatusAttackAir, kBowserMotionBair));
    CHECK(!bowserMoveHasVerifiedArmor(kBowserFtBowser, game::kStatusAttackAir, kBowserMotionUair));
    CHECK(!bowserMoveHasVerifiedArmor(kBowserFtBowser, game::kStatusAttackAir, kBowserMotionDair));
    CHECK(!bowserMoveHasVerifiedArmor(kBowserFtBowser, game::kStatusSpecialS, 0));
    CHECK(!bowserMoveHasVerifiedArmor(kBowserFtBowser, game::kStatusSpecialHi, 0));

    // Giga Bowser (0x30) carries armor across Dash/Run, Tilts, Smashes, ALL Aerials, and Specials.
    CHECK(bowserMoveHasVerifiedArmor(kBowserFtGiga, game::kStatusRun, 0));
    CHECK(bowserMoveHasVerifiedArmor(kBowserFtGiga, game::kStatusAttackS3, 0));
    CHECK(bowserMoveHasVerifiedArmor(kBowserFtGiga, game::kStatusAttackAir, kBowserMotionFair));
    CHECK(bowserMoveHasVerifiedArmor(kBowserFtGiga, game::kStatusSpecialS, 0));
    CHECK(bowserMoveHasVerifiedArmor(kBowserFtGiga, game::kStatusSpecialHi, 0));

    // Giga Bowser (wt 140) takes strictly less KB than Bowser (wt 113) at same %.
    CHECK(bowserEstimateKb(kBowserFtGiga, 80.0f, 12.0f, 30.0f, 90.0f)
          < bowserEstimateKb(kBowserFtBowser, 80.0f, 12.0f, 30.0f, 90.0f));

    StageGeometry bf = makeBattlefieldStageW2();
    BowserArmorState st;
    BowserArmorConfig cfg;
    BowserArmorInput in;
    BowserArmorAction act;
    bowserArmorDefaults(cfg);
    cfg.cpuAttack = kBowserAtkTilt;
    cfg.attackDelay = kBowserDelayOff;
    cfg.bowserPct = kBowserPct50;
    cfg.autoReset = kBowserResetManual;
    bowserArmorReset(st, 0x424F3131u);
    memset(&in, 0, sizeof(in));
    in.ftKind = kBowserFtBowser;
    in.hmnX = -9.0f;
    in.cpuX = 9.0f;
    in.hmnDamage = 50.0f;

    for (int f = 1; f <= 1 + kCharSetupSettleFrames; f++)
    {
        in.frame = f;
        bowserArmorStep(st, cfg, bf, in, act);
    }
    CHECK_EQ(kRepActive, st.phase);

    // Case A: Heavy Armor (mode=2, Tol=140) Fsmash tank -> 3f later counter-hit -> PASS.
    in.frame = 20;
    in.hmnStatus = game::kStatusAttackS4;
    in.noReactionActive = 1u;
    in.noReactionMode = kBowserArmorHeavy;
    in.noReactionTol = 140.0f;
    in.hmnDamage = 59.0f;
    in.hmnHitstun = 0;
    CHECK(!bowserArmorStep(st, cfg, bf, in, act));
    CHECK_EQ(1u, st.armorTanked);
    CHECK_EQ(kBowserArmorHeavy, st.tankArmorMode);

    in.frame = 23;
    in.hmnHitDealt = 1u;
    in.cpuHitstun = 24;
    in.cpuDamage = 22.0f;
    CHECK(bowserArmorStep(st, cfg, bf, in, act));
    CHECK_EQ(kBowserOutArmorPunish, st.lastOutcome);
    CHECK_EQ(3, st.punishFrame);
    CHECK_EQ(1u, st.streak);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("Punish!", st.panelB.value[0]);
    CHECK_STR("Fsmash f3", st.panelB.value[1]);

    // Case B: Giga Bowser Subtractive Armor (mode=4, Tol=80) tank-only on Tilt -> PASS.
    cfg.autoReset = kBowserResetOnTank;
    in.ftKind = kBowserFtGiga;
    in.hmnHitDealt = 0u;
    in.cpuHitstun = 0;
    in.cpuDamage = 0.0f;
    in.hmnDamage = 50.0f;
    in.frame = 40;
    in.manualReset = 1u;
    bowserArmorStep(st, cfg, bf, in, act);
    in.manualReset = 0u;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        bowserArmorStep(st, cfg, bf, in, act);
    }
    in.frame = 50;
    in.hmnStatus = game::kStatusAttackS3; // Giga Tilt has verified armor
    in.noReactionActive = 1u;
    in.noReactionMode = kBowserArmorSubtractive;
    in.noReactionTol = 80.0f;
    in.hmnDamage = 58.0f;
    CHECK(bowserArmorStep(st, cfg, bf, in, act));
    CHECK_EQ(kBowserOutArmorTank, st.lastOutcome);
    CHECK_EQ(2u, st.streak);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("Tanked!", st.panelB.value[0]);
    CHECK_STR("Light 80", st.panelB.value[1]);

    // Case C: Armor Broken (KB > Tol 80 during Dash Attack) -> FAIL.
    cfg.autoReset = kBowserResetManual;
    in.ftKind = kBowserFtBowser;
    in.frame = 70;
    in.manualReset = 1u;
    in.hmnDamage = 90.0f;
    bowserArmorStep(st, cfg, bf, in, act);
    in.manualReset = 0u;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        bowserArmorStep(st, cfg, bf, in, act);
    }
    in.frame = 80;
    in.hmnStatus = game::kStatusAttackDash;
    in.noReactionActive = 1u;
    in.noReactionMode = kBowserArmorHeavy;
    in.noReactionTol = 80.0f;
    bowserArmorStep(st, cfg, bf, in, act);
    in.frame = 81;
    in.hmnStatus = game::kStatusDamageFly;
    in.noReactionActive = 0u;
    in.hmnHitstun = 24;
    in.hmnDamage = 106.0f;
    CHECK(bowserArmorStep(st, cfg, bf, in, act));
    CHECK_EQ(kBowserOutArmorBroken, st.lastOutcome);
    CHECK_EQ(0u, st.streak);
    CHECK_EQ(2u, st.bestStreak);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("Over 80 KB", st.panelB.value[1]);

    // Case D: Unarmored Bowser move (Up-B 0x114) hit -> kBowserOutNoArmor.
    in.frame = 100;
    in.manualReset = 1u;
    in.hmnStatus = game::kStatusWait;
    in.hmnHitstun = 0;
    in.hmnDamage = 50.0f;
    bowserArmorStep(st, cfg, bf, in, act);
    in.manualReset = 0u;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        bowserArmorStep(st, cfg, bf, in, act);
    }
    in.frame = 110;
    in.hmnStatus = game::kStatusSpecialHi; // NOT armored on Bowser!
    in.noReactionActive = 1u;
    in.noReactionMode = kBowserArmorHeavy;
    bowserArmorStep(st, cfg, bf, in, act);
    in.frame = 111;
    in.hmnStatus = game::kStatusDamage;
    in.hmnHitstun = 14;
    in.hmnDamage = 58.0f;
    CHECK(bowserArmorStep(st, cfg, bf, in, act));
    CHECK_EQ(kBowserOutNoArmor, st.lastOutcome);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("No Armor", st.panelB.value[0]);
}

TEST(char_drills_roster, ganon_reflect_window_f3_20_float_bonus_and_return_hit)
{
    // Exact 18-frame reflect bubble window: f3..f20 only.
    CHECK(!ganonInReflectBubbleWindow(0u));
    CHECK(!ganonInReflectBubbleWindow(1u));
    CHECK(!ganonInReflectBubbleWindow(2u));
    CHECK(ganonInReflectBubbleWindow(3u));
    CHECK(ganonInReflectBubbleWindow(16u));
    CHECK(ganonInReflectBubbleWindow(20u));
    CHECK(!ganonInReflectBubbleWindow(21u));

    StageGeometry bf = makeBattlefieldStageW2();
    GanonReflectState st;
    GanonReflectConfig cfg;
    GanonReflectInput in;
    GanonReflectAction act;
    ganonReflectDefaults(cfg);
    cfg.cpuTiming = kGanonTimingSteady;
    cfg.mode = kGanonModeAny;
    cfg.autoReset = 0u;
    ganonReflectReset(st, 0x47413131u);
    memset(&in, 0, sizeof(in));
    in.ftKind = kGanonFtKind;

    for (int f = 1; f <= 1 + kCharSetupSettleFrames; f++)
    {
        in.frame = f;
        ganonReflectStep(st, cfg, bf, in, act);
    }
    CHECK_EQ(kRepActive, st.phase);

    // Case A: Air 0x112 Dead Man's Float -> 0x117 f6 live projectile vx+team flip -> Float Reflect bonus!
    in.frame = 20;
    in.projActive = 1u;
    in.projOwnedByHmn = 0u;
    in.projVx = -2.4f;
    in.hmnStatus = kGanonStSpecialN;
    in.hmnMotionKind = kGanonSubFloat;
    in.hmnAirborne = 1u;
    CHECK(!ganonReflectStep(st, cfg, bf, in, act));
    CHECK_EQ(1u, st.sawFloat);

    // Enter 0x117 frames 1..5 (no reflect on f1..2 even if reflectorTriggered=1!).
    in.hmnStatus = kGanonStVolley;
    in.hmnMotionKind = kGanonSubVolleyAir;
    for (int vf = 1; vf <= 5; vf++)
    {
        in.frame++;
        in.reflectorTriggered = (vf == 2) ? 1u : 0u; // f2 is startup (< f3): MUST NOT accept!
        CHECK(!ganonReflectStep(st, cfg, bf, in, act));
    }
    in.frame++; // volleyFrame == 6 (inside f3..20)
    in.reflectorTriggered = 0u;
    in.projOwnedByHmn = 1u; // team flipped
    in.projVx = 3.6f;       // 1.5x speed sign flip
    CHECK(ganonReflectStep(st, cfg, bf, in, act));
    CHECK_EQ(kGanonOutFloatReflect, st.lastOutcome);
    CHECK_EQ(6u, st.lastReflectFrame);
    CHECK_EQ(1u, st.lastUsedFloat);
    CHECK_EQ(1u, st.totalFloatReflects);
    CHECK_EQ(1u, st.streak);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("Air Reflect", st.panelB.value[0]);
    CHECK_STR("f6 (3-20)", st.panelB.value[1]);

    // Case B: FloatOnly mode rejects grounded reflect as kGanonOutNoFloat.
    cfg.mode = kGanonModeFloatOnly;
    in.frame = 60;
    in.manualReset = 1u;
    in.hmnStatus = game::kStatusWait;
    in.hmnAirborne = 0u;
    in.projActive = 1u;
    in.projOwnedByHmn = 0u;
    in.projVx = -2.0f;
    ganonReflectStep(st, cfg, bf, in, act);
    in.manualReset = 0u;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        ganonReflectStep(st, cfg, bf, in, act);
    }
    in.frame++;
    ganonReflectStep(st, cfg, bf, in, act); // observe enemy projectile
    in.hmnStatus = kGanonStVolley;
    in.hmnMotionKind = kGanonSubVolleyGnd;
    for (int vf = 1; vf <= 3; vf++)
    {
        in.frame++;
        if (vf == 3)
        {
            in.projVx = 3.0f; // vxFlipped only
        }
        bool done = ganonReflectStep(st, cfg, bf, in, act);
        if (vf < 3) CHECK(!done);
        else CHECK(done);
    }
    CHECK_EQ(kGanonOutNoFloat, st.lastOutcome);
    CHECK_EQ(0u, st.streak);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("Need Float", st.panelB.value[0]);

    // Case C: ReturnHit mode waits for reflected projectile to hit CPU -> kGanonOutReturnHit.
    cfg.mode = kGanonModeReturnHit;
    in.frame = 100;
    in.manualReset = 1u;
    in.hmnStatus = game::kStatusWait;
    in.projActive = 1u;
    in.projOwnedByHmn = 0u;
    in.projVx = -2.2f;
    ganonReflectStep(st, cfg, bf, in, act);
    in.manualReset = 0u;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        ganonReflectStep(st, cfg, bf, in, act);
    }
    in.frame++;
    ganonReflectStep(st, cfg, bf, in, act);
    in.hmnStatus = kGanonStVolley;
    for (int vf = 1; vf <= 4; vf++)
    {
        in.frame++;
        if (vf == 4)
        {
            in.projOwnedByHmn = 1u;
            in.projVx = 3.3f;
        }
        CHECK(!ganonReflectStep(st, cfg, bf, in, act));
    }
    CHECK_EQ(1u, st.reflected);
    in.frame += 10;
    in.cpuHitstun = 16;
    in.cpuDamage = 12.0f;
    CHECK(ganonReflectStep(st, cfg, bf, in, act));
    CHECK_EQ(kGanonOutReturnHit, st.lastOutcome);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("Return Hit!", st.panelB.value[0]);

    // Case D: Hit after bubble expires (> f20) -> kGanonOutTooEarly.
    cfg.mode = kGanonModeAny;
    in.frame = 150;
    in.manualReset = 1u;
    in.cpuHitstun = 0;
    in.cpuDamage = 0.0f;
    in.hmnStatus = game::kStatusWait;
    in.projActive = 1u;
    in.projOwnedByHmn = 0u;
    in.projVx = -2.0f;
    ganonReflectStep(st, cfg, bf, in, act);
    in.manualReset = 0u;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        ganonReflectStep(st, cfg, bf, in, act);
    }
    in.hmnStatus = kGanonStVolley;
    for (int vf = 1; vf <= 21; vf++)
    {
        in.frame++;
        CHECK(!ganonReflectStep(st, cfg, bf, in, act));
    }
    in.frame++;
    in.hmnStatus = game::kStatusDamage;
    in.hmnHitstun = 14;
    in.hmnDamage = 10.0f;
    CHECK(ganonReflectStep(st, cfg, bf, in, act));
    CHECK_EQ(kGanonOutTooEarly, st.lastOutcome);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("Too Early", st.panelB.value[0]);
    CHECK_STR("Past f20", st.panelB.value[1]);

    // Case E: Hit out of 0x117 startup f2 into kStatusDamage -> kGanonOutTooLate ("f2 (3-20)").
    in.frame = 200;
    in.manualReset = 1u;
    in.hmnStatus = game::kStatusWait;
    in.hmnHitstun = 0;
    in.hmnDamage = 0.0f;
    ganonReflectStep(st, cfg, bf, in, act);
    in.manualReset = 0u;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        ganonReflectStep(st, cfg, bf, in, act);
    }
    in.hmnStatus = kGanonStVolley;
    for (int vf = 1; vf <= 2; vf++)
    {
        in.frame++;
        CHECK(!ganonReflectStep(st, cfg, bf, in, act));
    }
    in.frame++;
    in.hmnStatus = game::kStatusDamage;
    in.hmnHitstun = 14;
    in.hmnDamage = 11.0f;
    CHECK(ganonReflectStep(st, cfg, bf, in, act));
    CHECK_EQ(kGanonOutTooLate, st.lastOutcome);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("Too Late", st.panelB.value[0]);
    CHECK_STR("f2 (3-20)", st.panelB.value[1]);
}

TEST(char_drills_roster, gnw_bucket_brake_060x_cut_vert_lockout_and_full_3_lockout)
{
    CHECK_NEAR(3.0, gnwBucketExpectedVx(5.0f), 0.01);
    CHECK(gnwBucketVerifyCut(5.0f, 3.0f));
    CHECK(!gnwBucketVerifyCut(5.0f, 4.6f));
    CHECK(!gnwBucketIsFull(0.0f));
    CHECK(!gnwBucketIsFull(2.0f));
    CHECK(gnwBucketIsFull(3.0f));

    StageGeometry bf = makeBattlefieldStageW2();
    GnwBucketState st;
    GnwBucketConfig cfg;
    GnwBucketInput in;
    GnwBucketAction act;
    gnwBucketDefaults(cfg);
    cfg.launchPower = kGnwLaunchLethal;
    cfg.bucketFill = kGnwFillTwo;
    cfg.side = kCharSideRight;
    cfg.autoReset = 0u;
    gnwBucketReset(st, 0x474E3131u);
    memset(&in, 0, sizeof(in));
    in.ftKind = kGnwFtKind;
    in.airborne = 1u;
    in.laFloat19 = 2.0f;
    in.x = bf.rightLedge.x + 20.0f;
    in.y = 24.0f;
    in.vx = 5.0f;

    in.frame = 1;
    gnwBucketStep(st, cfg, bf, in, act);
    CHECK_EQ(1u, act.applyLaunchVel);
    CHECK_EQ(1u, act.writeWorkVars);
    CHECK_NEAR(2.0, act.setLaFloat19, 0.01);
    CHECK_EQ(0u, act.fullBucketWarn);
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        gnwBucketStep(st, cfg, bf, in, act);
    }
    CHECK_EQ(kRepActive, st.phase);

    // Frame 1 airborne 0x119 cuts vx 5.0 -> 3.0 (0.60x) and sets LA-Bit[114].
    in.frame = 10;
    in.status = game::kStatusDamageFly;
    in.vx = 5.0f;
    gnwBucketStep(st, cfg, bf, in, act);

    in.frame = 11;
    in.status = kGnwStBucketAir;
    in.motionKind = kGnwSubBucketAir;
    in.vx = 3.0f;
    in.laBit114 = 1u;
    CHECK(!gnwBucketStep(st, cfg, bf, in, act));
    CHECK_EQ(1u, st.verifiedVxCut);
    CHECK_EQ(60u, st.lastCutPct);
    CHECK_EQ(1u, st.usedVertFloat);
    CHECK_EQ(0u, st.vertFloatLocked);

    // Second airborne 0x119 in same airtime (LA-Bit[114] already set): horizontal 0.60x STILL works, vert float locked!
    in.frame = 20;
    in.status = game::kStatusFall;
    in.vx = 3.0f;
    gnwBucketStep(st, cfg, bf, in, act);
    in.frame = 21;
    in.status = kGnwStBucketAir;
    in.vx = 1.8f;
    gnwBucketStep(st, cfg, bf, in, act);
    CHECK_EQ(2u, st.brakeCount);
    CHECK_EQ(1u, st.vertFloatLocked);

    // Grab ledge -> PASS.
    in.frame = 35;
    in.status = game::kStatusCliffCatch;
    CHECK(gnwBucketStep(st, cfg, bf, in, act));
    CHECK_EQ(kGnwBucketOutSaved, st.lastOutcome);
    CHECK_EQ(1u, st.streak);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("Braked!", st.panelB.value[0]);
    CHECK_STR("60% Cut", st.panelB.value[1]);

    // Case B: Full 3/3 Bucket -> act.fullBucketWarn == 1 -> 0x11B -> KO -> kGnwBucketOutFullLockout.
    cfg.bucketFill = kGnwFillFullWarn;
    in.frame = 60;
    in.manualReset = 1u;
    in.laFloat19 = 3.0f;
    in.laBit114 = 0u;
    in.status = game::kStatusDamageFly;
    gnwBucketStep(st, cfg, bf, in, act);
    CHECK_EQ(1u, act.fullBucketWarn);
    CHECK_NEAR(3.0, act.setLaFloat19, 0.01);
    in.manualReset = 0u;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        gnwBucketStep(st, cfg, bf, in, act);
    }
    in.frame = 72;
    in.status = kGnwStBucketShoot; // 0x11B full bucket lockout (P+ clears LA-Float[19] on dump!)
    in.laFloat19 = 0.0f;
    gnwBucketStep(st, cfg, bf, in, act);
    CHECK_EQ(1u, st.sawFullLockout);

    in.frame = 80;
    in.status = game::kStatusDead;
    in.outOfPlay = 1u;
    CHECK(gnwBucketStep(st, cfg, bf, in, act));
    CHECK_EQ(kGnwBucketOutFullLockout, st.lastOutcome);
    CHECK_EQ(1u, st.totalFullLockouts);
    CHECK_EQ(0u, st.streak);
    CHECK_EQ(1u, st.bestStreak);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("Full Lock!", st.panelB.value[0]);
    CHECK_STR("3/3 Full!", st.panelB.value[1]);

    // Case C: P+ 3.2.1b fresh airborne 0x119 vertical float stall (LA-Bit[114]=0 -> 1, Damage id4 intact) -> "Braked!" / "Float OK".
    cfg.bucketFill = kGnwFillEmpty;
    in.frame = 100;
    in.manualReset = 1u;
    in.outOfPlay = 0u;
    in.laFloat19 = 0.0f;
    in.laBit114 = 0u;
    in.status = game::kStatusDamageFly;
    in.vx = 2.8f;
    gnwBucketStep(st, cfg, bf, in, act);
    in.manualReset = 0u;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        gnwBucketStep(st, cfg, bf, in, act);
    }
    in.frame = 110;
    in.status = kGnwStBucketAir;
    in.motionKind = kGnwSubBucketAir;
    in.vx = 2.75f; // Damage id4 preserved in P+ 3.2.1b; vertical float + gravity reset fires via !LA-Bit[114].
    in.laBit114 = 1u;
    CHECK(!gnwBucketStep(st, cfg, bf, in, act));
    CHECK_EQ(1u, st.usedVertFloat);
    CHECK_EQ(0u, st.vertFloatLocked);
    in.frame = 130;
    in.status = game::kStatusCliffCatch;
    CHECK(gnwBucketStep(st, cfg, bf, in, act));
    CHECK_EQ(kGnwBucketOutSaved, st.lastOutcome);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("Braked!", st.panelB.value[0]);
    CHECK_STR("Float OK", st.panelB.value[1]);
    CHECK_STR("Brake", st.panelB.label[1]);
}

TEST(char_drills_roster, gnw_judge_parity_dots_f16_window_modes_and_nine_hunt)
{
    // Exhaustive verified parity dot check for LA-Basic[67] = 0..8 (#1..#9).
    // {0, 2, 4, 6, 8} (#1, #3, #5, #7, #9) -> 1 dot ODD; {1, 3, 5, 7} (#2, #4, #6, #8) -> 2 dots EVEN.
    static const u8 kExpectedDots[9] = {1u, 2u, 1u, 2u, 1u, 2u, 1u, 2u, 1u};
    for (s32 raw = 0; raw < 9; raw++)
    {
        CHECK_EQ(kExpectedDots[raw], gnwJudgeDotCount(raw));
        CHECK_EQ(static_cast<u8>(raw + 1), gnwJudgeDisplayNum(raw));
    }

    // No-repeat roll invariant across all bias modes.
    u32 rng = 0x474E5739u;
    for (u8 b = 0; b < kGnwBiasCount; b++)
    {
        for (int i = 0; i < 60; i++)
        {
            s32 cur = 0, nxt = 0;
            gnwJudgeRollPair(kGnwJudgeModeAny, b, rng, cur, nxt);
            CHECK(cur >= 0 && cur <= 8);
            CHECK(nxt >= 0 && nxt <= 8);
            CHECK(cur != nxt);
        }
    }

    StageGeometry bf = makeBattlefieldStageW2();
    GnwJudgeState st;
    GnwJudgeConfig cfg;
    GnwJudgeInput in;
    GnwJudgeAction act;
    gnwJudgeDefaults(cfg);
    cfg.mode = kGnwJudgeModeParityRead;
    cfg.autoReset = 0u;
    gnwJudgeReset(st, 0x474A3131u);
    memset(&in, 0, sizeof(in));
    in.ftKind = kGnwFtKind;

    for (int f = 1; f <= 1 + kCharSetupSettleFrames; f++)
    {
        in.frame = f;
        gnwJudgeStep(st, cfg, bf, in, act);
    }
    CHECK_EQ(kRepActive, st.phase);

    // Case A: Parity Read 1-dot ODD (LA-Basic[67] = 8 -> #9 NEXT) -> attack react at +14f -> PASS.
    in.hmnStatus = kGnwStJudge;
    in.laBasic68 = 2; // CURRENT #3
    in.laBasic67 = 8; // NEXT #9 -> 1 dot ODD
    for (int jf = 1; jf <= 16; jf++)
    {
        in.frame = 10 + jf;
        in.raBit19 = (jf == 16) ? 1u : 0u;
        in.raBit33 = (jf == 16) ? 1u : 0u;
        CHECK(!gnwJudgeStep(st, cfg, bf, in, act));
    }
    CHECK_EQ(1u, st.cueLatched);
    CHECK_EQ(1u, st.latchedDots);
    CHECK_EQ(26, st.cueFrame);

    in.frame = 40; // +14f within 34f window (f16..50)
    in.triggerButtons = kCdBtnAttack;
    CHECK(gnwJudgeStep(st, cfg, bf, in, act));
    CHECK_EQ(kGnwJudgeOutParityRead, st.lastOutcome);
    CHECK_EQ(14, st.lastReactFrames);
    CHECK_EQ(1u, st.streak);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("Parity Hit", st.panelB.value[0]);
    CHECK_STR("14f (1 Dot)", st.panelB.value[1]);
    CHECK_STR("React", st.panelB.label[1]);

    // Case B: Parity Read 2-dot EVEN (LA-Basic[67] = 3 -> #4 NEXT) -> wrong offensive press -> FAIL.
    in.frame = 60;
    in.manualReset = 1u;
    in.triggerButtons = 0u;
    in.hmnStatus = game::kStatusWait;
    gnwJudgeStep(st, cfg, bf, in, act);
    in.manualReset = 0u;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        gnwJudgeStep(st, cfg, bf, in, act);
    }
    in.hmnStatus = kGnwStJudge;
    in.laBasic68 = 0; // #1
    in.laBasic67 = 3; // #4 -> 2 dots EVEN
    for (int jf = 1; jf <= 16; jf++)
    {
        in.frame++;
        in.raBit33 = (jf == 16) ? 1u : 0u;
        gnwJudgeStep(st, cfg, bf, in, act);
    }
    CHECK_EQ(2u, st.latchedDots);
    in.frame += 10;
    // Grab (Z) sets both Attack | Guard in Brawl ip/input.h -> must grade strictly offensive (Wrong Read on 2-dot EVEN).
    in.triggerButtons = kCdBtnAttack | kCdBtnGuard;
    CHECK(gnwJudgeStep(st, cfg, bf, in, act));
    CHECK_EQ(kGnwJudgeOutWrongRead, st.lastOutcome);
    CHECK_EQ(0u, st.streak);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("Wrong Read", st.panelB.value[0]);

    // Case C: Nine Hunt mode -> swing #1 burns low roll (LA-Basic[67] at setup < 8), while 0x113 f1..14
    // writes writeNextOnly=1 / setLaBasic67=8 after P+'s 0x11AE0 shift so swing #2 rolls #9!
    cfg.mode = kGnwJudgeModeNineHunt;
    in.frame = 120;
    in.manualReset = 1u;
    in.triggerButtons = 0u;
    in.raBit19 = 0u;
    in.raBit33 = 0u;
    in.hmnStatus = game::kStatusWait;
    gnwJudgeStep(st, cfg, bf, in, act);
    CHECK(act.setLaBasic67 >= 0 && act.setLaBasic67 < 8);
    CHECK(act.setLaBasic68 != act.setLaBasic67);
    in.manualReset = 0u;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        gnwJudgeStep(st, cfg, bf, in, act);
    }
    // 1st Judge: #3 (low roll), no hit -> verify writeNextOnly primes LA-Basic[67]=8 during f1..14!
    in.hmnStatus = kGnwStJudge;
    in.laBasic68 = 2;
    in.laBasic67 = 8;
    for (int jf = 1; jf <= 16; jf++)
    {
        in.frame++;
        gnwJudgeStep(st, cfg, bf, in, act);
        if (jf < 16)
        {
            CHECK_EQ(1u, act.writeNextOnly);
            CHECK_EQ(8, act.setLaBasic67);
        }
    }
    in.frame++;
    in.hmnStatus = game::kStatusWait;
    gnwJudgeStep(st, cfg, bf, in, act);
    // 2nd Judge now rolls #9 (CURRENT = 8).
    in.hmnStatus = kGnwStJudge;
    in.laBasic68 = 8;
    in.laBasic67 = 1;
    for (int jf = 1; jf <= 16; jf++)
    {
        in.frame++;
        in.hmnHitDealt = (jf == 16) ? 1u : 0u;
        bool done = gnwJudgeStep(st, cfg, bf, in, act);
        if (jf < 16) CHECK(!done);
        else CHECK(done);
    }
    CHECK_EQ(kGnwJudgeOutNineHit, st.lastOutcome);
    CHECK_EQ(1u, st.totalNines);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("#9 Hit!", st.panelB.value[0]);

    // Case D: High Roll #7 hit -> stale cpuHitstun after 0x113 MUST NOT confirm until real follow-up hit!
    cfg.mode = kGnwJudgeModeHighRoll;
    in.frame = 200;
    in.manualReset = 1u;
    in.hmnHitDealt = 0u;
    in.cpuHitstun = 0;
    in.cpuDamage = 0.0f;
    in.hmnStatus = game::kStatusWait;
    gnwJudgeStep(st, cfg, bf, in, act);
    in.manualReset = 0u;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        gnwJudgeStep(st, cfg, bf, in, act);
    }
    in.hmnStatus = kGnwStJudge;
    in.laBasic68 = 6; // #7 high roll
    in.laBasic67 = 2; // #3 next (1-dot ODD)
    for (int jf = 1; jf <= 16; jf++)
    {
        in.frame++;
        if (jf == 16)
        {
            in.hmnHitDealt = 1u;
            in.cpuHitstun = 40;
            in.cpuDamage = 14.0f;
        }
        CHECK(!gnwJudgeStep(st, cfg, bf, in, act));
    }
    // Exit Judge with stale cpuHitstun still > 0: must NOT commit yet!
    in.frame += 34;
    in.hmnStatus = game::kStatusWait;
    in.hmnHitDealt = 0u;
    in.cpuHitstun = 6;
    CHECK(!gnwJudgeStep(st, cfg, bf, in, act));
    // Land follow-up aerial hit -> commits kGnwJudgeOutHighConfirm!
    in.frame += 4;
    in.hmnStatus = game::kStatusAttackAir;
    in.hmnHitDealt = 1u;
    in.cpuDamage = 26.0f;
    CHECK(gnwJudgeStep(st, cfg, bf, in, act));
    CHECK_EQ(kGnwJudgeOutHighConfirm, st.lastOutcome);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("#7 Confirm", st.panelB.value[0]);
}

TEST(char_drills_roster, mario_upb_wall_jump_f16_20_window_bit117_and_bit113_lockout)
{
    // Exact 5-frame Up-B wall jump window: f16..20 only.
    CHECK(!marioInWallJumpWindow(15u));
    CHECK(marioInWallJumpWindow(16u));
    CHECK(marioInWallJumpWindow(18u));
    CHECK(marioInWallJumpWindow(20u));
    CHECK(!marioInWallJumpWindow(21u));

    StageGeometry ps2 = makePs2StageW2();
    StageGeometry bf = makeBattlefieldStageW2();

    MarioWallJumpState st;
    MarioWallJumpConfig cfg;
    MarioWallJumpInput in;
    MarioWallJumpAction act;
    marioWallJumpDefaults(cfg);
    cfg.side = kCharSideLeft;
    cfg.autoReset = 0u;
    marioWallJumpReset(st, 0x4D413131u);
    memset(&in, 0, sizeof(in));
    in.ftKind = kMarioFtKind;
    in.airborne = 1u;

    // Wallless stage flags stageLacksWall == 1; walled PS2 sets 0.
    marioPrepareSetup(st, cfg, bf, act);
    CHECK_EQ(1u, act.stageLacksWall);
    marioPrepareSetup(st, cfg, ps2, act);
    CHECK_EQ(0u, act.stageLacksWall);
    CHECK_EQ(1u, act.clearLaBit113);

    marioWallJumpReset(st, 0x4D413132u);
    for (int f = 1; f <= 1 + kCharSetupSettleFrames; f++)
    {
        in.frame = f;
        marioWallJumpStep(st, cfg, ps2, in, act);
    }
    CHECK_EQ(kRepActive, st.phase);

    // Case A: 0x114 with LA-Bit[117]=1 for 17f -> 0x67 WallJump on exact frame 18 -> CliffCatch -> PASS!
    in.x = ps2.leftLedge.x - 10.0f;
    in.y = -30.0f;
    in.status = kMarioStSpecialHi;
    in.laBit113 = 0u;
    in.laBit117 = 1u;
    for (int uf = 1; uf <= 17; uf++)
    {
        in.frame = 10 + uf;
        CHECK(!marioWallJumpStep(st, cfg, ps2, in, act));
    }
    in.frame = 28;
    in.status = kMarioStWallJump; // 0x67 (NOT 0x4E!) on frame 18
    in.laBit113 = 1u;
    CHECK(!marioWallJumpStep(st, cfg, ps2, in, act));
    CHECK_EQ(1u, st.sawUpbWallJump);
    CHECK_EQ(18u, st.lastWjFrame);

    in.frame = 40;
    in.status = game::kStatusCliffCatch;
    CHECK(marioWallJumpStep(st, cfg, ps2, in, act));
    CHECK_EQ(kMarioOutUpbWjRecover, st.lastOutcome);
    CHECK_EQ(1u, st.totalUpbWallJumps);
    CHECK_EQ(1u, st.streak);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("Wall Jump!", st.panelB.value[0]);
    CHECK_STR("f18 (16-20)", st.panelB.value[1]);

    // Case A2: Exact lower boundary frame 16 (15f in 0x114 -> 0x67 on f16) accepted; f15 rejected.
    in.frame = 45;
    in.manualReset = 1u;
    in.status = game::kStatusFall;
    marioWallJumpStep(st, cfg, ps2, in, act);
    in.manualReset = 0u;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        marioWallJumpStep(st, cfg, ps2, in, act);
    }
    in.status = kMarioStSpecialHi;
    in.laBit113 = 0u;
    in.laBit117 = 1u;
    for (int uf = 1; uf <= 15; uf++)
    {
        in.frame++;
        marioWallJumpStep(st, cfg, ps2, in, act);
    }
    in.frame++;
    in.status = kMarioStWallJump; // exact f16 boundary
    marioWallJumpStep(st, cfg, ps2, in, act);
    CHECK_EQ(1u, st.sawUpbWallJump);
    CHECK_EQ(16u, st.lastWjFrame);

    // Case B: Status 0x4E (DownWaitContinue) MUST NOT count as Up-B Wall Jump; LA-Bit[113]=1 lockout -> FAIL.
    in.frame = 60;
    in.manualReset = 1u;
    in.status = game::kStatusFall;
    marioWallJumpStep(st, cfg, ps2, in, act);
    in.manualReset = 0u;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        marioWallJumpStep(st, cfg, ps2, in, act);
    }
    in.frame = 70;
    in.status = kMarioStSpecialHi;
    in.laBit113 = 1u; // already spent in this airtime!
    in.laBit117 = 0u;
    for (int uf = 1; uf <= 18; uf++)
    {
        in.frame++;
        marioWallJumpStep(st, cfg, ps2, in, act);
    }
    in.frame++;
    in.status = game::kStatusDownWaitContinue; // 0x4E is NOT WallJump!
    marioWallJumpStep(st, cfg, ps2, in, act);
    CHECK_EQ(0u, st.sawUpbWallJump);

    in.frame++;
    in.status = game::kStatusDead;
    in.outOfPlay = 1u;
    CHECK(marioWallJumpStep(st, cfg, ps2, in, act));
    CHECK_EQ(kMarioOutBit113Locked, st.lastOutcome);
    CHECK_EQ(0u, st.streak);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("Air Locked", st.panelB.value[0]);
    CHECK_STR("Used Once", st.panelB.value[1]);

    // Case C: Missing wall contact (LA-Bit[117] == 0) -> SD -> kMarioOutNoWallContact.
    in.frame = 110;
    in.manualReset = 1u;
    in.outOfPlay = 0u;
    in.status = game::kStatusFall;
    marioWallJumpStep(st, cfg, ps2, in, act);
    in.manualReset = 0u;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        marioWallJumpStep(st, cfg, ps2, in, act);
    }
    in.frame++;
    in.status = kMarioStSpecialHi;
    in.laBit113 = 0u;
    in.laBit117 = 0u;
    marioWallJumpStep(st, cfg, ps2, in, act);
    in.frame++;
    in.status = game::kStatusDead;
    in.outOfPlay = 1u;
    CHECK(marioWallJumpStep(st, cfg, ps2, in, act));
    CHECK_EQ(kMarioOutNoWallContact, st.lastOutcome);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("No Wall", st.panelB.value[0]);
    CHECK_STR("Need Wall", st.panelB.value[1]);
}

TEST(char_drills_roster, knuckles_glide_50f_climb_180f_stamina_and_exits)
{
    StageGeometry ps2 = makePs2StageW2();
    KnucklesClimbState st;
    KnucklesClimbConfig cfg;
    KnucklesClimbInput in;
    KnucklesClimbAction act;
    knucklesClimbDefaults(cfg);
    cfg.spawnMode = kKnuxSpawnGlideWall;
    cfg.side = kCharSideRight;
    cfg.autoReset = 0u;
    knucklesClimbReset(st, 0x4B4E3131u);
    memset(&in, 0, sizeof(in));
    in.ftKind = kKnuxFtKind;
    in.airborne = 1u;
    in.x = ps2.rightLedge.x + 50.0f;
    in.y = -15.0f;

    in.frame = 1;
    knucklesClimbStep(st, cfg, ps2, in, act);
    CHECK_EQ(1u, act.clearLatches);
    CHECK_EQ(0u, act.stageLacksWall);
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        knucklesClimbStep(st, cfg, ps2, in, act);
    }
    CHECK_EQ(kRepActive, st.phase);

    // Case A: Glide (0x113) 24f -> Wall Cling/Climb (0x117, climb Up, 72f stamina) -> WallJump (0x67) -> CliffCatch.
    in.status = kKnuxStGlide;
    in.raBasic2 = 2;
    in.raBasic3 = 26;
    for (int g = 0; g < 24; g++)
    {
        in.frame++;
        CHECK(!knucklesClimbStep(st, cfg, ps2, in, act));
    }
    CHECK_EQ(1u, st.sawGlide);
    CHECK_EQ(24u, st.glideFrames);

    in.status = kKnuxStWallClimb;
    in.raBasic2 = 1; // Climb Up
    in.raBasic5 = 72;
    in.laBit70 = 1u;
    in.frame++;
    CHECK(!knucklesClimbStep(st, cfg, ps2, in, act));
    CHECK_EQ(1u, st.sawCling);
    CHECK_EQ(1u, st.sawClimbUp);
    CHECK_EQ(72u, st.peakStamina);
    CHECK_EQ(0u, act.staminaWarn);

    in.frame++;
    in.status = kKnuxStWallJump; // 0x67 exit
    CHECK(!knucklesClimbStep(st, cfg, ps2, in, act));
    CHECK_EQ(kKnuxExitWallJump, st.exitKind);

    in.frame++;
    in.status = game::kStatusCliffCatch;
    CHECK(knucklesClimbStep(st, cfg, ps2, in, act));
    CHECK_EQ(kKnuxOutGlideClimbRecover, st.lastOutcome);
    CHECK_EQ(1u, st.totalClimbs);
    CHECK_EQ(1u, st.streak);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("Glide Climb", st.panelB.value[0]);
    CHECK_STR("72/180f", st.panelB.value[1]);

    // Case B: Stamina ceiling (>= 180f) forces 0x0E Fall -> SD -> kKnuxOutStaminaDrop (FAIL).
    in.frame = 80;
    in.manualReset = 1u;
    in.status = game::kStatusFall;
    in.raBasic5 = 0;
    knucklesClimbStep(st, cfg, ps2, in, act);
    in.manualReset = 0u;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        knucklesClimbStep(st, cfg, ps2, in, act);
    }
    in.frame++;
    in.status = kKnuxStWallClimb;
    in.raBasic2 = 7; // Wait on wall
    in.raBasic5 = 150;
    knucklesClimbStep(st, cfg, ps2, in, act);
    CHECK_EQ(1u, act.staminaWarn);

    in.frame++;
    in.raBasic5 = 180; // hits 3.0s ceiling!
    knucklesClimbStep(st, cfg, ps2, in, act);
    in.frame++;
    in.status = kKnuxStFall; // 0x0E forced fall
    knucklesClimbStep(st, cfg, ps2, in, act);
    CHECK_EQ(kKnuxExitStaminaFall, st.exitKind);
    CHECK_EQ(1u, st.sawStaminaDrop);

    in.frame++;
    in.status = game::kStatusDead;
    in.outOfPlay = 1u;
    CHECK(knucklesClimbStep(st, cfg, ps2, in, act));
    CHECK_EQ(kKnuxOutStaminaDrop, st.lastOutcome);
    CHECK_EQ(1u, st.totalStaminaDrops);
    CHECK_EQ(0u, st.streak);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("Ran Out!", st.panelB.value[0]);
    CHECK_STR("180/180f", st.panelB.value[1]);
}

TEST(char_drills_roster, ic_belay_70u_radius_partnered_cliff_pull_solo_fail_and_nana_repair)
{
    // Verified P+ 3.2.1b Belay radius: strictly < 70.0u (NOT 36.0u!).
    CHECK(icBelayInLinkRange(36.0f));
    CHECK(icBelayInLinkRange(69.9f));
    CHECK(!icBelayInLinkRange(70.0f));
    CHECK(!icBelayInLinkRange(85.0f));
    CHECK(!icBelayInLinkRange(makeQuietNanW2()));

    StageGeometry ps2 = makePs2StageW2();
    IcBelayState st;
    IcBelayConfig cfg;
    IcBelayInput in;
    IcBelayAction act;
    icBelayDefaults(cfg);
    cfg.autoReset = 0u;
    icBelayReset(st, 0x42453131u);

    // Verify Near (<70u), Edge (<70u), and Far (>70u) split spawns stay inside blast zones.
    for (u8 m = 0; m < 3u; m++)
    {
        cfg.splitMode = m;
        for (int i = 0; i < 20; i++)
        {
            memset(&act, 0, sizeof(act));
            icBelayPrepareSetup(st, cfg, ps2, false, act);
            CHECK(act.popoWarpX >= ps2.blast.left + 21.9f && act.popoWarpX <= ps2.blast.right - 21.9f);
            CHECK(act.popoWarpY >= ps2.blast.bottom + 25.9f && act.popoWarpY <= ps2.blast.top - 27.9f);
            const float d = icBelayDist2D(act.popoWarpX, act.popoWarpY, act.nanaWarpX, act.nanaWarpY);
            if (m == kBelaySplitNear) CHECK(d >= 40.0f && d <= 52.0f);
            else if (m == kBelaySplitEdge) CHECK(d >= 58.0f && d < 70.0f);
            else CHECK(d > 70.0f);
        }
    }

    // Case A: Split Far (85u) -> Popo drifts inside 70u (58u) before f4 -> RA-Bit[16] + 0x11A -> 0x119 -> Ledge -> PASS.
    cfg.splitMode = kBelaySplitFar;
    cfg.side = kCharSideLeft;
    icBelayReset(st, 0x42453132u);
    memset(&in, 0, sizeof(in));
    in.ftKind = kBelayFtPopo;
    in.hasPartner = 1u;
    in.popoAirborne = 1u;
    in.nanaX = ps2.leftLedge.x + 14.0f;
    in.nanaY = 0.0f;
    in.popoX = in.nanaX - 46.4f;
    in.popoY = -34.8f; // 58.0u 2D distance (< 70.0u!)

    for (int f = 1; f <= 1 + kCharSetupSettleFrames; f++)
    {
        in.frame = f;
        icBelayStep(st, cfg, ps2, in, act);
    }
    CHECK_EQ(kRepActive, st.phase);

    in.popoStatus = kBelayStStart; // 0x114
    for (int bf = 1; bf <= 17; bf++)
    {
        in.frame = 10 + bf;
        if (bf >= 4)
        {
            in.raBit16 = 1u;
            in.nanaStatus = kBelayStNanaLink; // 0x11A
        }
        CHECK(!icBelayStep(st, cfg, ps2, in, act));
    }
    CHECK_EQ(1u, st.sawRaBit16);
    CHECK_EQ(1u, st.sawNanaLink);
    CHECK_NEAR(58.0, st.distAtLinkCheck, 0.2);

    in.frame = 28;
    in.popoStatus = kBelayStPartnered; // 0x119
    CHECK(!icBelayStep(st, cfg, ps2, in, act));
    CHECK_EQ(1u, st.sawPartnered);

    in.frame = 40;
    in.popoStatus = game::kStatusCliffCatch;
    CHECK(icBelayStep(st, cfg, ps2, in, act));
    CHECK_EQ(kBelayOutPartnered, st.lastOutcome);
    CHECK_EQ(1u, st.totalPartnered);
    CHECK_EQ(1u, st.streak);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("Partnered!", st.panelB.value[0]);
    CHECK_STR("58u (In)", st.panelB.value[1]);

    // Case B: Nana Cliff-Pull (0x11E -> Popo 0x11F) -> kBelayOutCliffPull.
    in.frame = 60;
    in.manualReset = 1u;
    in.raBit16 = 0u;
    in.popoStatus = game::kStatusFall;
    in.nanaStatus = game::kStatusWait;
    icBelayStep(st, cfg, ps2, in, act);
    in.manualReset = 0u;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        icBelayStep(st, cfg, ps2, in, act);
    }
    in.frame = 70;
    in.popoStatus = kBelayStStart;
    in.raBit16 = 1u;
    icBelayStep(st, cfg, ps2, in, act);
    in.frame = 87;
    in.nanaStatus = kBelayStNanaCliffPull; // 0x11E
    in.popoStatus = kBelayStPopoPulled;    // 0x11F
    icBelayStep(st, cfg, ps2, in, act);
    CHECK_EQ(1u, st.sawCliffPull);
    in.frame = 96;
    in.popoStatus = game::kStatusWait;
    in.popoAirborne = 0u;
    in.popoX = ps2.leftLedge.x + 12.0f;
    in.popoY = 0.0f;
    CHECK(icBelayStep(st, cfg, ps2, in, act));
    CHECK_EQ(kBelayOutCliffPull, st.lastOutcome);
    CHECK_EQ(2u, st.streak);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("Cliff Pull!", st.panelB.value[0]);

    // Case C: Popo stays at 82u (>= 70u) at f4 -> 0x118 Solo Fail -> SD -> kBelayOutSoloFailSd.
    in.frame = 110;
    in.manualReset = 1u;
    in.popoAirborne = 1u;
    in.raBit16 = 0u;
    in.popoStatus = game::kStatusFall;
    in.nanaStatus = game::kStatusWait;
    in.popoX = in.nanaX - 65.6f;
    in.popoY = -49.2f; // 82.0u > 70.0u
    icBelayStep(st, cfg, ps2, in, act);
    in.manualReset = 0u;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        icBelayStep(st, cfg, ps2, in, act);
    }
    in.popoStatus = kBelayStStart;
    for (int bf = 1; bf <= 4; bf++)
    {
        in.frame++;
        icBelayStep(st, cfg, ps2, in, act);
    }
    in.frame++;
    in.popoStatus = kBelayStSoloFail; // 0x118
    icBelayStep(st, cfg, ps2, in, act);
    CHECK_EQ(1u, st.sawSoloFail);

    in.frame++;
    in.popoStatus = game::kStatusDead;
    in.popoOutOfPlay = 1u;
    CHECK(icBelayStep(st, cfg, ps2, in, act));
    CHECK_EQ(kBelayOutSoloFailSd, st.lastOutcome);
    CHECK_EQ(1u, st.totalSoloFails);
    CHECK_EQ(0u, st.streak);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("Solo Fail!", st.panelB.value[0]);
    CHECK_STR("82u (Far)", st.panelB.value[1]);

    // Case D: Nana lost before Belay -> kBelayOutNanaLost + requestNanaRepair == 1.
    in.frame = 150;
    in.manualReset = 1u;
    in.popoOutOfPlay = 0u;
    in.popoStatus = game::kStatusFall;
    icBelayStep(st, cfg, ps2, in, act);
    in.manualReset = 0u;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        icBelayStep(st, cfg, ps2, in, act);
    }
    in.frame++;
    in.hasPartner = 0u;
    in.nanaOutOfPlay = 1u;
    CHECK(icBelayStep(st, cfg, ps2, in, act));
    CHECK_EQ(kBelayOutNanaLost, st.lastOutcome);
    CHECK_EQ(1u, act.requestNanaRepair);
    CHECK_EQ(1u, st.nanaRepairs);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("Nana Lost", st.panelB.value[0]);
    CHECK_STR("--", st.panelB.value[1]);

    // Case D: Hold-L Sopo (partnerMissingForever == 1) stays calm on "Need Nana" without looping fails.
    IcBelayState sopoSt;
    icBelayReset(sopoSt, 0x534F504Fu);
    IcBelayInput sopoIn;
    memset(&sopoIn, 0, sizeof(sopoIn));
    sopoIn.ftKind = kBelayFtPopo;
    sopoIn.partnerMissingForever = 1u;
    for (int i = 0; i < 60; i++)
    {
        sopoIn.frame = i;
        CHECK(!icBelayStep(sopoSt, cfg, ps2, sopoIn, act));
        CHECK_EQ(0u, act.requestWarp);
        CHECK_EQ(0u, act.sfxCue);
    }
    CHECK_EQ(0u, sopoSt.attempts);
    CHECK_STR("Need Nana", sopoSt.panelB.value[0]);

    // Case E: Nana KO animation during kRepSetup holds setup without spurious Nana Lost commit.
    IcBelayState koSt;
    icBelayReset(koSt, 0x4E414B4Fu);
    IcBelayInput koIn;
    memset(&koIn, 0, sizeof(koIn));
    koIn.ftKind = kBelayFtPopo;
    koIn.hasPartner = 0u;
    koIn.nanaStatus = game::kStatusDead;
    koIn.nanaOutOfPlay = 1u;
    icBelayStep(koSt, cfg, ps2, koIn, act); // kRepIdle -> kRepSetup
    for (int i = 1; i <= 15; i++)
    {
        koIn.frame = i;
        CHECK(!icBelayStep(koSt, cfg, ps2, koIn, act));
        CHECK_EQ(static_cast<u8>(kRepSetup), koSt.phase);
        CHECK_EQ(1u, act.requestNanaRepair);
    }
    CHECK_EQ(0u, koSt.attempts);
}

TEST(char_drills_roster, all_9_expanded_cores_panel_b_budget_determinism_and_nan_safety)
{
    // 1. Exhaustive Panel B width-budget check across EVERY outcome of ALL 9 expanded-roster drills.
    {
        SpacieShortenState st;
        spacieShortenReset(st);
        st.streak = 9u;
        st.bestStreak = 12u;
        st.lastTier = kSpacieTierShort;
        st.lastDispX = 87.67f;
        for (u8 o = 0; o <= kSpacieOutSd; o++)
        {
            st.lastOutcome = o;
            spacieShortenFormatPanelB(st);
            CHECK(checkPanelBConcise(st.panelB));
        }
        st.lastDispX = 125.0f;
        st.lastTier = kSpacieTierFull;
        spacieShortenFormatPanelB(st);
        CHECK(checkPanelBConcise(st.panelB));
    }
    {
        TetherSurvivalState st;
        tetherSurvivalReset(st);
        st.streak = 5u;
        st.bestStreak = 15u;
        st.sawHogPop = 1u;
        st.lastLagFrames = 30u;
        for (u8 o = 0; o <= kTetherOutSd; o++)
        {
            st.lastOutcome = o;
            tetherSurvivalFormatPanelB(st);
            CHECK(checkPanelBConcise(st.panelB));
        }
        st.sawHogPop = 0u;
        st.sawTetherFail = 1u;
        tetherSurvivalFormatPanelB(st);
        CHECK(checkPanelBConcise(st.panelB));
    }
    {
        BowserArmorState st;
        bowserArmorReset(st);
        st.streak = 4u;
        st.bestStreak = 11u;
        st.tankStatus = game::kStatusAttackS4;
        st.tankArmorMode = kBowserArmorHeavy;
        st.tankArmorTol = 200.0f;
        st.punishFrame = 18;
        for (u8 o = 0; o <= kBowserOutKo; o++)
        {
            st.lastOutcome = o;
            bowserArmorFormatPanelB(st);
            CHECK(checkPanelBConcise(st.panelB));
        }
    }
    {
        GanonReflectState st;
        ganonReflectReset(st);
        st.streak = 7u;
        st.bestStreak = 20u;
        st.lastReflectFrame = 20u;
        for (u8 o = 0; o <= kGanonOutKo; o++)
        {
            st.lastOutcome = o;
            ganonReflectFormatPanelB(st);
            CHECK(checkPanelBConcise(st.panelB));
        }
    }
    {
        GnwBucketState st;
        gnwBucketReset(st);
        st.streak = 6u;
        st.bestStreak = 14u;
        st.verifiedVxCut = 1u;
        st.lastCutPct = 60u;
        for (u8 o = 0; o <= kGnwBucketOutKo; o++)
        {
            st.lastOutcome = o;
            gnwBucketFormatPanelB(st);
            CHECK(checkPanelBConcise(st.panelB));
        }
        st.sawFullLockout = 1u;
        st.lastOutcome = kGnwBucketOutFullLockout;
        gnwBucketFormatPanelB(st);
        CHECK(checkPanelBConcise(st.panelB));
    }
    {
        GnwJudgeState st;
        gnwJudgeReset(st);
        st.streak = 8u;
        st.bestStreak = 19u;
        st.latchedCur = 8u;
        st.latchedDots = 1u;
        st.lastReactFrames = 34;
        for (u8 o = 0; o <= kGnwJudgeOutKo; o++)
        {
            st.lastOutcome = o;
            gnwJudgeFormatPanelB(st);
            CHECK(checkPanelBConcise(st.panelB));
        }
    }
    {
        MarioWallJumpState st;
        marioWallJumpReset(st);
        st.streak = 3u;
        st.bestStreak = 10u;
        st.sawUpbWallJump = 1u;
        st.lastWjFrame = 20u;
        for (u8 o = 0; o <= kMarioOutSd; o++)
        {
            st.lastOutcome = o;
            marioWallJumpFormatPanelB(st);
            CHECK(checkPanelBConcise(st.panelB));
        }
        st.sawUpbWallJump = 0u;
        st.sawUpB = 1u;
        st.sawWindowArmed = 1u;
        st.lastOutcome = kMarioOutMissedWindow;
        marioWallJumpFormatPanelB(st);
        CHECK(checkPanelBConcise(st.panelB));
    }
    {
        KnucklesClimbState st;
        knucklesClimbReset(st);
        st.streak = 5u;
        st.bestStreak = 12u;
        st.sawCling = 1u;
        st.peakStamina = 180u;
        for (u8 o = 0; o <= kKnuxOutSd; o++)
        {
            st.lastOutcome = o;
            knucklesClimbFormatPanelB(st);
            CHECK(checkPanelBConcise(st.panelB));
        }
    }
    {
        IcBelayState st;
        icBelayReset(st);
        st.streak = 4u;
        st.bestStreak = 9u;
        st.sawUpBStart = 1u;
        st.distAtLinkCheck = 125.0f;
        for (u8 o = 0; o <= kBelayOutSd; o++)
        {
            st.lastOutcome = o;
            icBelayFormatPanelB(st);
            CHECK(checkPanelBConcise(st.panelB));
        }
    }

    // 2. Deterministic RNG + bad geometry + garbage configs + NaN/Inf inputs across all 9 cores.
    StageGeometry badGeom;
    memset(&badGeom, 0, sizeof(badGeom));
    badGeom.floor.valid = true;
    badGeom.floor.leftX = makeQuietNanW2();
    badGeom.floor.rightX = makePosInfW2();
    badGeom.floor.centerY = makeQuietNanW2();
    badGeom.blast.valid = true;
    badGeom.blast.left = 20.0f;
    badGeom.blast.right = -20.0f;
    badGeom.blast.bottom = 40.0f;
    badGeom.blast.top = -40.0f;

    // 1) Spacie Shorten
    SpacieShortenState sp1, sp2;
    SpacieShortenConfig spc;
    memset(&spc, 0xFF, sizeof(spc));
    SpacieShortenInput spin;
    memset(&spin, 0, sizeof(spin));
    spin.ftKind = kSpacieFtFox;
    spin.x = makeQuietNanW2();
    spin.y = makePosInfW2();
    SpacieShortenAction spa1, spa2;
    spacieShortenReset(sp1, 0xCAFE0001u);
    spacieShortenReset(sp2, 0xCAFE0001u);
    spacieShortenStep(sp1, spc, badGeom, spin, spa1);
    spacieShortenStep(sp2, spc, badGeom, spin, spa2);
    CHECK_NEAR(spa1.warpX, spa2.warpX, 1e-6);
    CHECK(math::isFinitef(spa1.warpX) && math::isFinitef(spa1.warpY));

    // 2) Tether Survival
    TetherSurvivalState ts1, ts2;
    TetherSurvivalConfig tsc;
    memset(&tsc, 0xFF, sizeof(tsc));
    TetherSurvivalInput tsin;
    memset(&tsin, 0, sizeof(tsin));
    tsin.ftKind = kTetherFtZss;
    tsin.hmnX = makeQuietNanW2();
    tsin.laFloat0 = makePosInfW2();
    TetherSurvivalAction tsa1, tsa2;
    tetherSurvivalReset(ts1, 0xCAFE0002u);
    tetherSurvivalReset(ts2, 0xCAFE0002u);
    tetherSurvivalStep(ts1, tsc, badGeom, tsin, tsa1);
    tetherSurvivalStep(ts2, tsc, badGeom, tsin, tsa2);
    CHECK_NEAR(tsa1.hmnWarpX, tsa2.hmnWarpX, 1e-6);
    CHECK(math::isFinitef(tsa1.hmnWarpX) && math::isFinitef(tsa1.cpuWarpX));

    // 3) Bowser Armor
    BowserArmorState ba1, ba2;
    BowserArmorConfig bac;
    memset(&bac, 0xFF, sizeof(bac));
    BowserArmorInput bain;
    memset(&bain, 0, sizeof(bain));
    bain.ftKind = kBowserFtBowser;
    bain.noReactionTol = makeQuietNanW2();
    bain.hmnDamage = makePosInfW2();
    BowserArmorAction baa1, baa2;
    bowserArmorReset(ba1, 0xCAFE0003u);
    bowserArmorReset(ba2, 0xCAFE0003u);
    bowserArmorStep(ba1, bac, badGeom, bain, baa1);
    bowserArmorStep(ba2, bac, badGeom, bain, baa2);
    CHECK_NEAR(baa1.hmnWarpX, baa2.hmnWarpX, 1e-6);
    CHECK(math::isFinitef(baa1.hmnWarpX) && math::isFinitef(baa1.hmnTargetPct));

    // 4) Ganon Reflect
    GanonReflectState gr1, gr2;
    GanonReflectConfig grc;
    memset(&grc, 0xFF, sizeof(grc));
    GanonReflectInput grin;
    memset(&grin, 0, sizeof(grin));
    grin.ftKind = kGanonFtKind;
    grin.projVx = makeQuietNanW2();
    GanonReflectAction gra1, gra2;
    ganonReflectReset(gr1, 0xCAFE0004u);
    ganonReflectReset(gr2, 0xCAFE0004u);
    ganonReflectStep(gr1, grc, badGeom, grin, gra1);
    ganonReflectStep(gr2, grc, badGeom, grin, gra2);
    CHECK_NEAR(gra1.hmnWarpX, gra2.hmnWarpX, 1e-6);
    CHECK(math::isFinitef(gra1.hmnWarpX) && math::isFinitef(gra1.cpuWarpX));

    // 5) G&W Bucket Brake
    GnwBucketState gb1, gb2;
    GnwBucketConfig gbc;
    memset(&gbc, 0xFF, sizeof(gbc));
    GnwBucketInput gbin;
    memset(&gbin, 0, sizeof(gbin));
    gbin.ftKind = kGnwFtKind;
    gbin.vx = makeQuietNanW2();
    gbin.laFloat19 = makePosInfW2();
    GnwBucketAction gba1, gba2;
    gnwBucketReset(gb1, 0xCAFE0005u);
    gnwBucketReset(gb2, 0xCAFE0005u);
    gnwBucketStep(gb1, gbc, badGeom, gbin, gba1);
    gnwBucketStep(gb2, gbc, badGeom, gbin, gba2);
    CHECK_NEAR(gba1.warpX, gba2.warpX, 1e-6);
    CHECK(math::isFinitef(gba1.warpX) && math::isFinitef(gba1.launchVx));

    // 6) G&W Judge Parity
    GnwJudgeState gj1, gj2;
    GnwJudgeConfig gjc;
    memset(&gjc, 0xFF, sizeof(gjc));
    GnwJudgeInput gjin;
    memset(&gjin, 0, sizeof(gjin));
    gjin.ftKind = kGnwFtKind;
    gjin.cpuDamage = makeQuietNanW2();
    GnwJudgeAction gja1, gja2;
    gnwJudgeReset(gj1, 0xCAFE0006u);
    gnwJudgeReset(gj2, 0xCAFE0006u);
    gnwJudgeStep(gj1, gjc, badGeom, gjin, gja1);
    gnwJudgeStep(gj2, gjc, badGeom, gjin, gja2);
    CHECK_EQ(gja1.setLaBasic67, gja2.setLaBasic67);
    CHECK_EQ(gja1.setLaBasic68, gja2.setLaBasic68);
    CHECK(math::isFinitef(gja1.hmnWarpX) && math::isFinitef(gja1.cpuWarpX));

    // 7) Mario Up-B Wall Jump
    MarioWallJumpState mw1, mw2;
    MarioWallJumpConfig mwc;
    memset(&mwc, 0xFF, sizeof(mwc));
    MarioWallJumpInput mwin;
    memset(&mwin, 0, sizeof(mwin));
    mwin.ftKind = kMarioFtKind;
    mwin.animFrame = makeQuietNanW2();
    MarioWallJumpAction mwa1, mwa2;
    marioWallJumpReset(mw1, 0xCAFE0007u);
    marioWallJumpReset(mw2, 0xCAFE0007u);
    marioWallJumpStep(mw1, mwc, badGeom, mwin, mwa1);
    marioWallJumpStep(mw2, mwc, badGeom, mwin, mwa2);
    CHECK_NEAR(mwa1.warpX, mwa2.warpX, 1e-6);
    CHECK(math::isFinitef(mwa1.warpX) && math::isFinitef(mwa1.warpY));

    // 8) Knuckles Wall Climb
    KnucklesClimbState kc1, kc2;
    KnucklesClimbConfig kcc;
    memset(&kcc, 0xFF, sizeof(kcc));
    KnucklesClimbInput kcin;
    memset(&kcin, 0, sizeof(kcin));
    kcin.ftKind = kKnuxFtKind;
    kcin.x = makeQuietNanW2();
    KnucklesClimbAction kca1, kca2;
    knucklesClimbReset(kc1, 0xCAFE0008u);
    knucklesClimbReset(kc2, 0xCAFE0008u);
    knucklesClimbStep(kc1, kcc, badGeom, kcin, kca1);
    knucklesClimbStep(kc2, kcc, badGeom, kcin, kca2);
    CHECK_NEAR(kca1.warpX, kca2.warpX, 1e-6);
    CHECK(math::isFinitef(kca1.warpX) && math::isFinitef(kca1.warpY));

    // 9) IC Split-Nana Belay
    IcBelayState ib1, ib2;
    IcBelayConfig ibc;
    memset(&ibc, 0xFF, sizeof(ibc));
    IcBelayInput ibin;
    memset(&ibin, 0, sizeof(ibin));
    ibin.ftKind = kBelayFtPopo;
    ibin.hasPartner = 1u;
    ibin.popoX = makeQuietNanW2();
    ibin.nanaY = makePosInfW2();
    IcBelayAction iba1, iba2;
    icBelayReset(ib1, 0xCAFE0009u);
    icBelayReset(ib2, 0xCAFE0009u);
    icBelayStep(ib1, ibc, badGeom, ibin, iba1);
    icBelayStep(ib2, ibc, badGeom, ibin, iba2);
    CHECK_NEAR(iba1.popoWarpX, iba2.popoWarpX, 1e-6);
    CHECK(math::isFinitef(iba1.popoWarpX) && math::isFinitef(iba1.nanaWarpX));
}

TEST(char_drills_roster, lucas_magnet_juggling_all_goals_djc_and_nan_safety)
{
    StageGeometry bf = makeBattlefieldStageW2();
    LucasMagnetState st;
    LucasMagnetConfig cfg;
    LucasMagnetInput in;
    LucasMagnetAction act;
    lucasMagnetDefaults(cfg);
    cfg.goal = kLucasGoalJcCancel;
    cfg.cpuPct = kLucasPct30;
    cfg.side = kCharSideRight;
    cfg.autoReset = 0u;
    lucasMagnetReset(st, 0x4C553131u);
    memset(&in, 0, sizeof(in));
    in.ftKind = kLucasFtKind;
    in.cpuDamage = 30.0f;

    for (int f = 1; f <= 1 + kCharSetupSettleFrames; f++)
    {
        in.frame = f;
        lucasMagnetStep(st, cfg, bf, in, act);
    }
    CHECK_EQ(kRepActive, st.phase);
    CHECK_EQ(1u, st.hasPrevDamage);

    // Goal 0 (JC Cancel): Magnet hit f10 -> 4f hitlag + 2f delay -> Jump f16 -> Clean JC f2 (PASS).
    in.frame = 10;
    in.hmnStatus = kLucasStMagRelease;
    in.hmnHitDealt = 1u;
    in.cpuDamage = 34.0f;
    in.cpuHitstun = 42;
    CHECK(!lucasMagnetStep(st, cfg, bf, in, act));
    CHECK_EQ(1u, st.sawMagHit);
    CHECK_EQ(1u, st.magnetHits);

    in.frame = 16;
    in.hmnStatus = game::kStatusJumpSquat;
    in.hmnHitDealt = 0u;
    CHECK(lucasMagnetStep(st, cfg, bf, in, act));
    CHECK_EQ(kLucasOutCleanJc, st.lastOutcome);
    CHECK_EQ(2u, st.lastJcFrames);
    CHECK_EQ(kCharSfxSuccess, act.sfxCue);
    CHECK_EQ(1u, st.streak);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("Clean JC!", st.panelB.value[0]);
    CHECK_STR("JC f2", st.panelB.value[1]);

    // Auto-Reset: Off cleanly clears transient flags when returning to kRepActive.
    for (int i = 0; i < kCharResultBeatFrames; i++)
    {
        in.frame++;
        in.hmnStatus = game::kStatusWait;
        in.cpuHitstun = 0;
        lucasMagnetStep(st, cfg, bf, in, act);
    }
    CHECK_EQ(kRepActive, st.phase);
    CHECK_EQ(0u, st.sawMagHit);
    CHECK_EQ(0u, st.sawJc);
    CHECK_EQ(0u, st.magnetHits);

    // Goal 1 (Magnet -> Aerial with RA-Bit[33] DJC): Magnet -> JC -> DJC Aerial hit -> PASS.
    cfg.goal = kLucasGoalMagAerial;
    in.frame += 5;
    in.hmnStatus = kLucasStMagRelease;
    in.hmnHitDealt = 1u;
    in.cpuDamage = 38.0f;
    in.cpuHitstun = 44;
    CHECK(!lucasMagnetStep(st, cfg, bf, in, act));

    in.frame += 5;
    in.hmnStatus = game::kStatusJumpAerial;
    in.hmnHitDealt = 0u;
    in.raBit33 = 1u;
    CHECK(!lucasMagnetStep(st, cfg, bf, in, act));
    CHECK_EQ(1u, st.sawJc);
    CHECK_EQ(1u, st.sawDjc);

    in.frame += 4;
    in.hmnStatus = game::kStatusAttackAir;
    in.hmnHitDealt = 1u;
    in.cpuDamage = 48.0f;
    CHECK(lucasMagnetStep(st, cfg, bf, in, act));
    CHECK_EQ(kLucasOutDjcAerial, st.lastOutcome);
    CHECK_EQ(2u, st.streak);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("JC -> DJC!", st.panelB.value[0]);

    // Goal 2 (Magnet Chain): single Magnet + Aerial must NOT pass Chain; 2nd Magnet passes.
    cfg.goal = kLucasGoalMagChain;
    in.frame += 5;
    in.manualReset = 1u;
    in.hmnHitDealt = 0u;
    in.raBit33 = 0u;
    lucasMagnetStep(st, cfg, bf, in, act);
    in.manualReset = 0u;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        lucasMagnetStep(st, cfg, bf, in, act);
    }
    // 1st Magnet -> JC -> Aerial -> CPU escapes (only 1 Magnet -> FAIL/Late JC, not ChainPass).
    in.frame++;
    in.hmnStatus = kLucasStMagRelease;
    in.hmnHitDealt = 1u;
    in.cpuDamage = 34.0f;
    in.cpuHitstun = 38;
    lucasMagnetStep(st, cfg, bf, in, act);
    in.frame += 5;
    in.hmnStatus = game::kStatusJump;
    in.hmnHitDealt = 0u;
    lucasMagnetStep(st, cfg, bf, in, act);
    in.frame += 4;
    in.hmnStatus = game::kStatusAttackAir;
    in.hmnHitDealt = 1u;
    in.cpuDamage = 44.0f;
    lucasMagnetStep(st, cfg, bf, in, act);
    in.hmnHitDealt = 0u;
    in.hmnStatus = game::kStatusWait;
    in.cpuHitstun = 0;
    in.cpuStatus = game::kStatusWait;
    bool committed = false;
    for (int i = 0; i < kLucasIdleEndFrames; i++)
    {
        in.frame++;
        if (lucasMagnetStep(st, cfg, bf, in, act))
        {
            committed = true;
            break;
        }
    }
    CHECK(committed);
    CHECK_EQ(kLucasOutLateJc, st.lastOutcome);
    CHECK_EQ(0u, st.streak);

    // 2 Magnets -> CPU exits hitstun -> Chain x2! PASS.
    in.frame += 5;
    in.manualReset = 1u;
    lucasMagnetStep(st, cfg, bf, in, act);
    in.manualReset = 0u;
    for (int i = 0; i < kCharSetupSettleFrames; i++)
    {
        in.frame++;
        lucasMagnetStep(st, cfg, bf, in, act);
    }
    in.frame++;
    in.hmnStatus = kLucasStMagRelease;
    in.hmnHitDealt = 1u;
    in.cpuDamage = 34.0f;
    in.cpuHitstun = 40;
    lucasMagnetStep(st, cfg, bf, in, act);
    in.frame += 5;
    in.hmnStatus = game::kStatusJump;
    in.hmnHitDealt = 0u;
    lucasMagnetStep(st, cfg, bf, in, act);
    in.frame += 4;
    in.hmnStatus = kLucasStMagRelease;
    in.hmnHitDealt = 1u;
    in.cpuDamage = 38.0f;
    in.cpuHitstun = 40;
    lucasMagnetStep(st, cfg, bf, in, act);
    in.hmnHitDealt = 0u;
    in.hmnStatus = game::kStatusWait;
    in.cpuHitstun = 0;
    in.cpuStatus = game::kStatusWait;
    committed = false;
    for (int i = 0; i < kLucasIdleEndFrames; i++)
    {
        in.frame++;
        if (lucasMagnetStep(st, cfg, bf, in, act))
        {
            committed = true;
            break;
        }
    }
    CHECK(committed);
    CHECK_EQ(kLucasOutChainPass, st.lastOutcome);
    CHECK_EQ(2u, st.magnetHits);
    CHECK_EQ(1u, st.streak);
    CHECK(checkPanelBConcise(st.panelB));
    CHECK_STR("Chain x2!", st.panelB.value[0]);

    // Exhaustive Panel B conciseness & NaN/Inf safety.
    for (u8 o = 0; o <= kLucasOutKo; o++)
    {
        st.lastOutcome = o;
        lucasMagnetFormatPanelB(st);
        CHECK(checkPanelBConcise(st.panelB));
    }
    LucasMagnetState l1, l2;
    LucasMagnetConfig lc;
    memset(&lc, 0xFF, sizeof(lc));
    LucasMagnetInput lin;
    memset(&lin, 0, sizeof(lin));
    lin.ftKind = kLucasFtKind;
    lin.cpuDamage = makeQuietNanW2();
    lin.hmnX = makePosInfW2();
    LucasMagnetAction la1, la2;
    lucasMagnetReset(l1, 0xCAFE0010u);
    lucasMagnetReset(l2, 0xCAFE0010u);
    lucasMagnetStep(l1, lc, bf, lin, la1);
    lucasMagnetStep(l2, lc, bf, lin, la2);
    CHECK_NEAR(la1.hmnWarpX, la2.hmnWarpX, 1e-6);
    CHECK(math::isFinitef(la1.hmnWarpX) && math::isFinitef(la1.cpuTargetPct));
}

TEST(char_drills_roster, regression_guards_spacie_mario_f20_and_ic_handoff)
{
    // 1. Spacie Shorten: !sawShortenBit ALWAYS classifies as Full even when wall/ledge stops displacement short.
    CHECK_EQ(kSpacieTierFull, spacieClassifyTier(kSpacieFtFox, true, 28.8f, 0u, false));
    CHECK_EQ(kSpacieTierFull, spacieClassifyTier(kSpacieFtFalco, false, 17.5f, 1u, false));

    // 2. Mario Up-B Wall Jump: animFrame 19.6f / 20.0f floors without off-by-one round-up to f21.
    StageGeometry ps2 = makePs2StageW2();
    MarioWallJumpState ms;
    MarioWallJumpConfig mc;
    MarioWallJumpInput mi;
    MarioWallJumpAction ma;
    marioWallJumpDefaults(mc);
    mc.autoReset = 0u;
    marioWallJumpReset(ms, 0x4D413230u);
    memset(&mi, 0, sizeof(mi));
    mi.ftKind = kMarioFtKind;
    mi.airborne = 1u;
    for (int f = 1; f <= 1 + kCharSetupSettleFrames; f++)
    {
        mi.frame = f;
        marioWallJumpStep(ms, mc, ps2, mi, ma);
    }
    mi.frame = 10;
    mi.status = game::kStatusSpecialHi;
    mi.animFrame = 19.6f;
    mi.laBit117 = 1u;
    marioWallJumpStep(ms, mc, ps2, mi, ma);
    mi.frame = 11;
    mi.status = game::kStatusWallJump;
    mi.animFrame = 20.0f;
    marioWallJumpStep(ms, mc, ps2, mi, ma);
    CHECK_EQ(1u, ms.sawUpbWallJump);
    CHECK_EQ(20u, ms.lastWjFrame);
    mi.frame = 16;
    mi.status = game::kStatusCliffCatch;
    CHECK(marioWallJumpStep(ms, mc, ps2, mi, ma));
    CHECK_EQ(kMarioOutUpbWjRecover, ms.lastOutcome);
    CHECK(checkPanelBConcise(ms.panelB));
    CHECK_STR("f20 (16-20)", ms.panelB.value[1]);

    // 3. IC Handoff: partnerMissingForever stays calm on "Need Nana", and kIcOutChainEnded >= 1 passes & bumps streak.
    IcHandoffState ic;
    IcHandoffConfig icc;
    IcHandoffInput ici;
    IcHandoffAction ica;
    icHandoffDefaults(icc);
    icc.autoReset = 0u;
    icHandoffReset(ic, 0x49433131u);
    memset(&ici, 0, sizeof(ici));
    ici.ftKind = kCdFtPopo;
    ici.partnerMissingForever = 1u;
    for (int f = 1; f <= 20; f++)
    {
        ici.frame = f;
        CHECK(!icHandoffStep(ic, icc, ps2, ici, ica));
        CHECK_EQ(0u, ica.sfxCue);
        CHECK_EQ(0u, ica.requestWarp);
    }
    CHECK_STR("--", ic.panelB.value[0]);
    CHECK_STR("Need Nana", ic.panelB.value[1]);

    // Real chainCount >= 1 ending cleanly -> kIcOutChainEnded increments streak & emits kCharSfxSuccess.
    icHandoffReset(ic, 0x49433232u);
    memset(&ici, 0, sizeof(ici));
    ici.ftKind = kCdFtPopo;
    ici.hasPartner = 1u;
    for (int f = 1; f <= 1 + kCharSetupSettleFrames; f++)
    {
        ici.frame = f;
        icHandoffStep(ic, icc, ps2, ici, ica);
    }
    ici.frame = 10;
    ici.popoStatus = game::kStatusCatchWait;
    ici.popoX = -65.0f;
    icHandoffStep(ic, icc, ps2, ici, ica);
    ici.frame = 14;
    ici.popoStatus = game::kStatusThrow;
    ici.cpuStatus = game::kStatusCaptureThrown;
    icHandoffStep(ic, icc, ps2, ici, ica);
    ici.frame = 22;
    ici.popoStatus = game::kStatusWait;
    ici.nanaStatus = game::kStatusCatchWait;
    ici.cpuStatus = game::kStatusCaptureWait;
    ici.nanaX = -70.0f;
    icHandoffStep(ic, icc, ps2, ici, ica);
    CHECK_EQ(1u, ic.chainCount);
    ici.frame = 28;
    ici.nanaStatus = game::kStatusWait;
    ici.cpuStatus = game::kStatusWait;
    ici.cpuHitstun = 0;
    bool icDone = false;
    for (int f = 29; f <= 90; f++)
    {
        ici.frame = f;
        if (icHandoffStep(ic, icc, ps2, ici, ica))
        {
            icDone = true;
            break;
        }
    }
    CHECK(icDone);
    CHECK_EQ(kIcOutChainEnded, ic.lastOutcome);
    CHECK_EQ(1u, ic.streak);
    CHECK_EQ(kCharSfxSuccess, ica.sfxCue);
    CHECK(checkPanelBConcise(ic.panelB));
}

TEST(char_drills_roster, regression_guards_lucas_bowser_lucario_luigi_and_cpu_ko)
{
    StageGeometry bf = makeBattlefieldStageW2();

    // 1. Lucario ASC: ascIsFullSphere strictly checks LA-Basic[65] >= 4 (ignores LA-Bit[62] Pass-Frame & LA-Basic[66]).
    CHECK(!ascIsFullSphere(0, 4, 1u));
    CHECK(!ascIsFullSphere(3, 4, 1u));
    CHECK(ascIsFullSphere(4, 0, 0u));

    // 2. Lucas Magnet: 0x11F pull + 0x121 release in one cast counts as 1 hit (never double-counted),
    //    hitlag freezes postMagNonLagFrames monotonically, and 1-magnet KO in Chain goal does NOT pass.
    {
        LucasMagnetState st;
        LucasMagnetConfig cfg;
        LucasMagnetInput in;
        LucasMagnetAction act;
        lucasMagnetDefaults(cfg);
        cfg.goal = kLucasGoalMagChain;
        cfg.autoReset = 0u;
        lucasMagnetReset(st, 0x4C4D3031u);
        memset(&in, 0, sizeof(in));
        in.ftKind = kLucasFtKind;
        for (int f = 1; f <= 1 + kCharSetupSettleFrames; f++)
        {
            in.frame = f;
            lucasMagnetStep(st, cfg, bf, in, act);
        }
        in.frame = 10;
        in.hmnStatus = kLucasStMagHold; // 0x11F pull hit (must NOT count as release!)
        in.hmnHitDealt = 1u;
        in.cpuDamage = 35.0f;
        in.cpuHitstun = 12;
        lucasMagnetStep(st, cfg, bf, in, act);
        CHECK_EQ(0u, st.magnetHits);

        in.frame = 12;
        in.hmnStatus = kLucasStMagRelease; // 0x121 release hit -> counts ONCE
        in.hmnHitDealt = 1u;
        in.hmnHitlag = 5;
        in.cpuDamage = 43.0f;
        in.cpuHitstun = 24;
        lucasMagnetStep(st, cfg, bf, in, act);
        CHECK_EQ(1u, st.magnetHits);

        // Second frame inside same 0x121 cast with hitlag -> still 1 hit and JC timer stays 0 during hitlag.
        in.frame = 13;
        in.hmnHitDealt = 1u;
        in.hmnHitlag = 4;
        lucasMagnetStep(st, cfg, bf, in, act);
        CHECK_EQ(1u, st.magnetHits);
        CHECK_EQ(0u, st.postMagNonLagFrames);

        // Hitlag ends -> 2 non-hitlag frames -> Jump-Cancel -> exact 2f JC timing.
        in.hmnHitDealt = 0u;
        in.hmnHitlag = 0;
        in.frame = 14;
        lucasMagnetStep(st, cfg, bf, in, act);
        in.frame = 15;
        lucasMagnetStep(st, cfg, bf, in, act);
        in.frame = 16;
        in.hmnStatus = game::kStatusJumpSquat;
        lucasMagnetStep(st, cfg, bf, in, act);
        CHECK_EQ(1u, st.sawJc);
        CHECK_EQ(2, st.lastJcFrames);

        // CPU dies after only 1 magnet in Chain goal -> neutral/miss, NEVER "Chain x1!" pass!
        in.frame = 22;
        in.cpuStatus = game::kStatusDead;
        in.cpuOutOfPlay = 1u;
        CHECK(lucasMagnetStep(st, cfg, bf, in, act));
        CHECK(st.lastOutcome != kLucasOutChainPass);
        CHECK_EQ(0u, st.streak);
    }

    // 3. Bowser Armor: verified P+ 3.2.1b armor statuses (0x119, 0x11A, Giga 0x11C, 0x118, 0x18) + stage-edge CPU guard.
    {
        CHECK(bowserMoveHasVerifiedArmor(kBowserFtBowser, 0x119, 0));
        CHECK(bowserMoveHasVerifiedArmor(kBowserFtBowser, 0x11A, 0));
        CHECK(bowserMoveHasVerifiedArmor(kBowserFtGiga, 0x118, 0));
        CHECK(bowserMoveHasVerifiedArmor(kBowserFtGiga, game::kStatusLandingAttackAir, 0));
        CHECK(bowserMoveHasVerifiedArmor(kBowserFtGiga, 0x11C, 0));
        CHECK(!bowserMoveHasVerifiedArmor(kBowserFtBowser, 0x11C, 0));

        BowserArmorState bs;
        BowserArmorInput bi;
        BowserArmorAction ba;
        bowserArmorReset(bs, 0x424F3939u);
        CharDrillStageBounds b;
        charDrillStageBounds(bf, b);
        memset(&bi, 0, sizeof(bi));
        bi.ftKind = kBowserFtBowser;
        bi.cpuX = b.rightX - 4.0f;
        bi.hmnX = b.rightX + 18.0f; // Bowser offstage right -> CPU must NOT walk off right edge!
        bs.phase = kRepActive;
        bs.cpuSwingPhase = kBowserCpuApproach;
        bowserStepCpuCadence(bs, b, bi, ba.cpuCmd);
        CHECK(ba.cpuCmd.stickX <= 0.0f);
    }

    // 4. Luigi Misfire: prime flash anchors strictly on 0x117 (not 0x113), and Store & Release ignores 2nd normal launch.
    {
        LuigiMisfireState ls;
        LuigiMisfireConfig lc;
        LuigiMisfireInput li;
        LuigiMisfireAction la;
        luigiMisfireDefaults(lc);
        lc.mode = kLuigiModeStoreAndRelease;
        lc.primeRate = kLuigiPrimeAlways;
        lc.autoReset = 0u;
        luigiMisfireReset(ls, 0x4C553031u);
        memset(&li, 0, sizeof(li));
        li.ftKind = kLuigiFtKind;
        for (int f = 1; f <= 1 + kCharSetupSettleFrames; f++)
        {
            li.frame = f;
            luigiMisfireStep(ls, lc, bf, li, la);
        }
        li.frame = 10;
        li.status = kLuigiStStart; // 0x113 startup: prime flash NOT visible yet!
        li.laBasic91 = 7;
        luigiMisfireStep(ls, lc, bf, li, la);
        CHECK_EQ(0u, ls.sawPrimeFlash);

        li.frame = 18;
        li.status = kLuigiStHold; // 0x117 hold: prime flash begins here!
        luigiMisfireStep(ls, lc, bf, li, la);
        CHECK_EQ(1u, ls.sawPrimeFlash);
        CHECK_EQ(18, ls.primeFrame);

        li.frame = 26;
        li.laBit113 = 1u; // stored in 8f
        luigiMisfireStep(ls, lc, bf, li, la);
        li.frame = 32;
        li.status = kLuigiStLaunch;
        li.motionKind = kLuigiSubNormal; // 1st launch (store exit)
        CHECK(!luigiMisfireStep(ls, lc, bf, li, la));
        li.frame = 40;
        li.status = game::kStatusWait;
        luigiMisfireStep(ls, lc, bf, li, la);
        li.frame = 46;
        li.status = kLuigiStLaunch;
        li.motionKind = kLuigiSubNormal; // 2nd launch is STILL normal -> must NOT pass!
        CHECK(!luigiMisfireStep(ls, lc, bf, li, la));
        li.frame = 52;
        li.status = game::kStatusWait;
        luigiMisfireStep(ls, lc, bf, li, la);
        li.frame = 58;
        li.status = kLuigiStLaunch;
        li.motionKind = kLuigiSubMisfire; // real stored misfire release -> PASS with 8f react!
        li.laBit113 = 0u;
        CHECK(luigiMisfireStep(ls, lc, bf, li, la));
        CHECK_EQ(kLuigiOutStored, ls.lastOutcome);
        CHECK_EQ(8, ls.lastReactFrames);
    }

    // 5. Mario Up-B Wall Jump: slanted wall X interpolates along spawnY.
    {
        StageGeometry slanted = bf;
        slanted.hasWall[0] = true;
        slanted.wallXAtMid[0] = slanted.leftLedge.x + 8.0f;
        slanted.wallBottomY[0] = -80.0f;
        MarioWallJumpState ms;
        MarioWallJumpConfig mc;
        MarioWallJumpInput mi;
        MarioWallJumpAction ma;
        marioWallJumpDefaults(mc);
        mc.side = kCharSideLeft;
        mc.depth = kMarioDepthDeep;
        marioWallJumpReset(ms, 0x4D413939u);
        memset(&mi, 0, sizeof(mi));
        mi.ftKind = kMarioFtKind;
        mi.frame = 1;
        marioWallJumpStep(ms, mc, slanted, mi, ma);
        CHECK(ma.requestWarp != 0u);
        const float wallAtY = stageWallXAt(slanted, 0, ma.warpY);
        CHECK(ma.warpX < wallAtY && ma.warpX >= wallAtY - 14.0f);
    }

    // 6. IC Handoff kRepSetup waits for Nana revival (nanaWaitFrames) instead of firing instant Nana Lost.
    {
        IcHandoffState hs;
        IcHandoffConfig hc;
        IcHandoffInput hi;
        IcHandoffAction ha;
        icHandoffDefaults(hc);
        icHandoffReset(hs, 0x49433838u);
        memset(&hi, 0, sizeof(hi));
        hi.ftKind = kCdFtPopo;
        hi.frame = 1;
        hi.hasPartner = 1u;
        hi.nanaOutOfPlay = 1u;
        hi.nanaStatus = game::kStatusDead;
        icHandoffStep(hs, hc, bf, hi, ha); // kRepIdle -> kRepSetup
        for (int f = 0; f < 10; f++)
        {
            hi.frame++;
            CHECK(!icHandoffStep(hs, hc, bf, hi, ha));
            CHECK_EQ(kRepSetup, hs.phase);
            CHECK_EQ(1u, ha.requestNanaRepair);
        }
        hi.nanaOutOfPlay = 0u;
        hi.nanaStatus = game::kStatusWait;
        for (int f = 0; f < kCharSetupSettleFrames + 1; f++)
        {
            hi.frame++;
            icHandoffStep(hs, hc, bf, hi, ha);
        }
        CHECK_EQ(kRepActive, hs.phase);
    }

    // 7. Auto-Reset Off CPU KO resets Bowser/Yoshi/Ganon/Tether CPU cadence back to Wait / HoldLedge.
    {
        BowserArmorState bs;
        BowserArmorConfig bc;
        BowserArmorInput bi;
        BowserArmorAction ba;
        bowserArmorDefaults(bc);
        bc.autoReset = kBowserResetManual;
        bowserArmorReset(bs, 0x42573737u);
        memset(&bi, 0, sizeof(bi));
        bi.ftKind = kCdFtBowser;
        for (int f = 1; f <= 1 + kCharSetupSettleFrames; f++)
        {
            bi.frame = f;
            bowserArmorStep(bs, bc, bf, bi, ba);
        }
        bs.cpuSwingPhase = kBowserCpuRecover;
        bs.cpuSwung = 1u;
        bi.frame++;
        bi.cpuStatus = game::kStatusDead;
        bi.cpuOutOfPlay = 1u;
        CHECK(!bowserArmorStep(bs, bc, bf, bi, ba));
        CHECK_EQ(kBowserCpuWait, bs.cpuSwingPhase);
        CHECK_EQ(0u, bs.cpuSwung);
    }
}

TEST(char_drills_roster, pikachu_qac_setups_cancels_2zip_edge_ledge_and_nan_safety)
{
    StageGeometry bf = makeBattlefieldStageW2();
    bf.platformCount = 3;
    bf.platforms[0].leftX = -57.6f; bf.platforms[0].rightX = -20.0f; bf.platforms[0].y = 27.2f; bf.platforms[0].valid = true;
    bf.platforms[1].leftX = 20.0f;  bf.platforms[1].rightX = 57.6f;  bf.platforms[1].y = 27.2f; bf.platforms[1].valid = true;
    bf.platforms[2].leftX = -18.8f; bf.platforms[2].rightX = 18.8f;  bf.platforms[2].y = 54.4f; bf.platforms[2].valid = true;
    StageGeometry fd = makePs2StageW2();

    // 1. Platform QAC on Battlefield aims at a real platform surface; on FD falls back to floor cross-up.
    {
        PikaQacState st;
        PikaQacConfig cfg;
        PikaQacInput in;
        PikaQacAction act;
        pikaQacDefaults(cfg);
        cfg.setup = kPikaSetupPlatform;
        cfg.side = kCharSideRight;
        pikaQacReset(st, 0x50494B01u);
        memset(&in, 0, sizeof(in));
        in.ftKind = kPikaFtKind;
        in.frame = 1;
        CHECK(!pikaQacStep(st, cfg, bf, in, act));
        CHECK_EQ(1u, act.requestWarp);
        CHECK_EQ(0u, act.warpAirborne);
        CHECK(act.targetY > bf.floor.centerY + 10.0f); // platform surface target

        pikaQacReset(st, 0x50494B02u);
        CHECK(!pikaQacStep(st, cfg, fd, in, act));
        CHECK_EQ(1u, act.requestWarp);
        CHECK_EQ(1u, act.warpAirborne); // FD flat fallback -> cross-up air spawn
        CHECK_NEAR(fd.floor.centerY, act.targetY, 0.01);
    }

    // 2. QAC f2 -> Aerial (Nair) passes with Emerald + "Cancel f2 / 7"; QAC -> Wavedash same-frame via events passes.
    {
        PikaQacState st;
        PikaQacConfig cfg;
        PikaQacInput in;
        PikaQacAction act;
        pikaQacDefaults(cfg);
        cfg.setup = kPikaSetupCrossUp;
        cfg.goal = kPikaGoalAny;
        pikaQacReset(st, 0x50494B03u);
        memset(&in, 0, sizeof(in));
        in.ftKind = kPikaFtKind;
        for (int f = 1; f <= 1 + kCharSetupSettleFrames; f++)
        {
            in.frame = f;
            pikaQacStep(st, cfg, bf, in, act);
        }
        CHECK_EQ(kRepActive, st.phase);

        // 0x114 -> 0x117 Zip 1 -> 0x118 (RA-Bit[28]=1 for 2f) -> 0x33 AttackAir
        in.frame++; in.status = kPikaStSpecialHi; in.raBasic0 = 0; in.raBit28 = 0;
        CHECK(!pikaQacStep(st, cfg, bf, in, act));
        in.frame++; in.status = kPikaStWarp; in.raBasic0 = 0;
        CHECK(!pikaQacStep(st, cfg, bf, in, act));
        in.frame++; in.status = kPikaStEnd; in.raBasic0 = 1; in.raBit28 = 1;
        CHECK(!pikaQacStep(st, cfg, bf, in, act));
        in.frame++; in.status = kPikaStEnd; in.raBasic0 = 1; in.raBit28 = 1;
        CHECK(!pikaQacStep(st, cfg, bf, in, act));
        in.frame++; in.status = game::kStatusAttackAir; in.airborne = 1; in.raBit28 = 0;
        CHECK(pikaQacStep(st, cfg, bf, in, act));
        CHECK_EQ(kPikaOutQacAerial, st.lastOutcome);
        CHECK_EQ(2u, st.lastCancelFrame);
        CHECK_EQ(1u, st.streak);
        CHECK_EQ(kCharSfxSuccess, act.sfxCue);
        CHECK(strstr(st.panelB.value[0], "Aerial") != NULL);
        CHECK(strstr(st.panelB.value[1], "f2 / 7") != NULL);

        // Next rep: QAC -> Wavedash (1-frame EscapeAir -> LandingLight reported via events[]).
        cfg.goal = kPikaGoalWavedash;
        in.manualReset = 1;
        in.frame++;
        pikaQacStep(st, cfg, bf, in, act);
        in.manualReset = 0;
        for (int f = 0; f < kCharSetupSettleFrames; f++)
        {
            in.frame++;
            pikaQacStep(st, cfg, bf, in, act);
        }
        in.frame++; in.status = kPikaStWarp; in.raBasic0 = 0; in.eventCount = 0;
        pikaQacStep(st, cfg, bf, in, act);
        in.frame++; in.status = kPikaStEnd; in.raBasic0 = 1; in.raBit28 = 1;
        pikaQacStep(st, cfg, bf, in, act);
        in.frame++; in.status = game::kStatusLandingLight; in.airborne = 0; in.raBit28 = 0;
        in.eventCount = 1;
        in.events[0].status = game::kStatusEscapeAir;
        CHECK(pikaQacStep(st, cfg, bf, in, act));
        CHECK_EQ(kPikaOutQacWavedash, st.lastOutcome);
        CHECK_EQ(1u, st.lastCancelFrame);
        CHECK_EQ(2u, st.streak);
        CHECK_EQ(kCharSfxSuccess, act.sfxCue);
    }

    // 3. Missed QAC (0x118 -> 0x10 FallSpecial 24f lag) breaks streak; Goal mismatch grades Wrong Cancel;
    //    QAC -> Jump -> Aerial within 8f grace satisfies QAC -> Aerial goal.
    {
        PikaQacState st;
        PikaQacConfig cfg;
        PikaQacInput in;
        PikaQacAction act;
        pikaQacDefaults(cfg);
        cfg.goal = kPikaGoalAerial;
        pikaQacReset(st, 0x50494B04u);
        memset(&in, 0, sizeof(in));
        in.ftKind = kPikaFtKind;
        for (int f = 1; f <= 1 + kCharSetupSettleFrames; f++)
        {
            in.frame = f;
            pikaQacStep(st, cfg, bf, in, act);
        }
        // QAC -> JumpAerial -> 3f later AttackAir -> passes Goal: Aerial!
        in.frame++; in.status = kPikaStEnd; in.raBasic0 = 1; in.raBit28 = 1;
        pikaQacStep(st, cfg, bf, in, act);
        in.frame++; in.status = game::kStatusJumpAerial; in.airborne = 1; in.raBit28 = 0;
        CHECK(!pikaQacStep(st, cfg, bf, in, act));
        CHECK_EQ(1u, st.pendingJump);
        in.frame++; in.status = game::kStatusJumpAerial;
        CHECK(!pikaQacStep(st, cfg, bf, in, act));
        in.frame++; in.status = game::kStatusAttackAir;
        CHECK(pikaQacStep(st, cfg, bf, in, act));
        CHECK_EQ(kPikaOutQacAerial, st.lastOutcome);
        CHECK_EQ(1u, st.streak);

        // Next rep: Missed QAC -> FallSpecial resets streak to 0.
        in.manualReset = 1; in.frame++;
        pikaQacStep(st, cfg, bf, in, act);
        in.manualReset = 0;
        for (int f = 0; f < kCharSetupSettleFrames; f++) { in.frame++; pikaQacStep(st, cfg, bf, in, act); }
        in.frame++; in.status = kPikaStEnd; in.raBasic0 = 1; in.raBit28 = 1;
        pikaQacStep(st, cfg, bf, in, act);
        in.frame++; in.status = game::kStatusFallSpecial; in.airborne = 1; in.raBit28 = 0;
        CHECK(pikaQacStep(st, cfg, bf, in, act));
        CHECK_EQ(kPikaOutMissedQac, st.lastOutcome);
        CHECK_EQ(0u, st.streak);
        CHECK_EQ(kCharSfxMiss, act.sfxCue);
        CHECK(strstr(st.panelB.value[1], "24f") != NULL);
    }

    // 4. 2-Zip Ledge & 2-Zip Edge-Cancel + NaN hostile input safety.
    {
        PikaQacState st;
        PikaQacConfig cfg;
        PikaQacInput in;
        PikaQacAction act;
        pikaQacDefaults(cfg);
        cfg.setup = kPikaSetupTwoZipLedge;
        cfg.side = kCharSideLeft;
        pikaQacReset(st, 0x50494B05u);
        memset(&in, 0, sizeof(in));
        in.ftKind = kPikaFtKind;
        in.frame = 1;
        pikaQacStep(st, cfg, bf, in, act);
        CHECK_EQ(1u, act.requestWarp);
        CHECK_EQ(1u, act.warpAirborne);
        CHECK(act.warpX < bf.leftLedge.x - 20.0f && act.warpX > bf.blast.left + 20.0f);
        CHECK_NEAR(bf.leftLedge.x, act.targetX, 0.01);
        for (int f = 0; f < kCharSetupSettleFrames; f++) { in.frame++; pikaQacStep(st, cfg, bf, in, act); }

        // Zip 1 (raBasic0=0) -> Zip 2 (raBasic0=1) -> CliffCatch = 2-Zip Ledge!
        in.frame++; in.status = kPikaStWarp; in.raBasic0 = 0;
        pikaQacStep(st, cfg, bf, in, act);
        in.frame++; in.status = kPikaStWarp; in.raBasic0 = 1;
        pikaQacStep(st, cfg, bf, in, act);
        in.frame++; in.status = game::kStatusCliffCatch;
        CHECK(pikaQacStep(st, cfg, bf, in, act));
        CHECK_EQ(kPikaOutTwoZipLedge, st.lastOutcome);
        CHECK_EQ(1u, st.streak);

        // Next rep: 2-Zip Edge Cancel (raBasic0=2, raBit28=0, 0x118 -> 0x0E Fall airborne).
        in.manualReset = 1; in.frame++;
        pikaQacStep(st, cfg, bf, in, act);
        in.manualReset = 0;
        for (int f = 0; f < kCharSetupSettleFrames; f++) { in.frame++; pikaQacStep(st, cfg, bf, in, act); }
        in.frame++; in.status = kPikaStWarp; in.raBasic0 = 1;
        pikaQacStep(st, cfg, bf, in, act);
        in.frame++; in.status = kPikaStEnd; in.raBasic0 = 2; in.raBit28 = 0;
        pikaQacStep(st, cfg, bf, in, act);
        in.frame++; in.status = game::kStatusFall; in.airborne = 1;
        CHECK(pikaQacStep(st, cfg, bf, in, act));
        CHECK_EQ(kPikaOutTwoZipEdge, st.lastOutcome);
        CHECK_EQ(2u, st.streak);

        // NaN / Inf hostile float input never crashes or corrupts coordinates.
        in.x = makeQuietNanW2();
        in.y = makePosInfW2();
        in.vx = makeQuietNanW2();
        in.vy = makePosInfW2();
        in.frame++;
        pikaQacStep(st, cfg, bf, in, act);
        CHECK(math::isFinitef(st.targetX) && math::isFinitef(st.targetY));
    }
}
