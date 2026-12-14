// Pure C++03 host unit tests for General Lab aids and defense backend cores:
//   1. Techchase Defense FSM + Human-Realistic Chaser AI (techchase_defense_core.h)
//   2. Threat Range 2D Geometry + Proximity & Ledge-Trap Triggers (threat_range_core.h)
//   3. Warm-Up Playlists + Auto-Fade Aids (warmup_playlist_core.h)
//   4. < 4 KiB P+ 3.2.1b Tech Encyclopedia (tech_encyclopedia_core.h)
#include "extra/curated_isolation_core.h"
#include "extra/tech_encyclopedia_core.h"
#include "extra/techchase_defense_core.h"
#include "extra/threat_range_core.h"
#include "extra/warmup_playlist_core.h"
#include "host/fakes.h"
#include "host/test.h"
#include "main/settings.h"
#include "main/ui/osd.h"
#include "main/ui/pages/pages.h"
#include "main/ui/pages/scenarios.h"
#include "shared/per_char_bests.h"
#include <math.h>
#include <string.h>

namespace lab_aids_unit {
using namespace tm::extra;

namespace {
    TechchaseDefInput makeTcdIn(s32 frame, s16 hmnSt, float hmnX, float cpuX)
    {
        TechchaseDefInput in;
        memset(&in, 0, sizeof(in));
        in.frame = frame;
        in.hmnStatus = hmnSt;
        in.hmnPrevStatus = hmnSt;
        in.hmnMotionKind = -1;
        in.hmnX = hmnX;
        in.hmnLr = 1.0f;
        in.cpuX = cpuX;
        in.cpuLr = (hmnX >= cpuX) ? 1.0f : -1.0f;
        in.cpuCanAct = 1u;
        in.floorLeft = -68.0f;
        in.floorRight = 68.0f;
        return in;
    }

    void addTcdEv(TechchaseDefInput& in, s16 prev, s16 st, s16 mk = -1)
    {
        if (in.hmnEventCount < kTechMaxEvents)
        {
            in.hmnEvents[in.hmnEventCount].prev = prev;
            in.hmnEvents[in.hmnEventCount].status = st;
            in.hmnEvents[in.hmnEventCount].motionKind = mk;
            in.hmnEventCount++;
        }
    }

    ThreatAttackerPhysics makeFoxPhys(float x, float y, float facing)
    {
        ThreatAttackerPhysics p;
        p.x = x;
        p.y = y;
        p.dashSpeed = 2.2f;
        p.runSpeed = 2.2f;
        p.airSpeed = 0.83f;
        p.jumpHeight = 28.0f;
        p.groundReach = 14.0f;
        p.aerialReach = 10.0f;
        p.facing = facing;
        p.bodyHeight = 14.0f;
        return p;
    }

    bool hasNoSlash(const char* s)
    {
        if (s == NULL)
        {
            return false;
        }
        for (int i = 0; s[i] != '\0'; i++)
        {
            if (s[i] == '/')
            {
                return false;
            }
        }
        return true;
    }

    bool isPlainAscii(const char* s)
    {
        if (s == NULL)
        {
            return false;
        }
        for (int i = 0; s[i] != '\0'; i++)
        {
            unsigned char ch = static_cast<unsigned char>(s[i]);
            if (ch < 0x20u || ch > 0x7Eu)
            {
                return false;
            }
        }
        return true;
    }
}

TEST(lab_aids, techchase_def_full_fsm_and_escape_grades)
{
    TechchaseDefState st;
    TechchaseDefConfig cfg;
    TechchaseDefOutput out;
    techchaseDefReset(st, 0x12345678u);
    techchaseDefDefaultConfig(cfg);
    CHECK_EQ(kTcdIdle, st.phase);
    CHECK_EQ(16u, cfg.reactionDelay);

    // Idle -> Stage -> Launch -> Chase -> Result -> Reset -> Stage.
    techchaseDefStartRep(st);
    CHECK_EQ(kTcdStage, st.phase);

    TechchaseDefInput in = makeTcdIn(10, tm::game::kStatusWait, 0.0f, -12.0f);
    in.stageReady = 1u;
    techchaseDefStep(st, cfg, in, out);
    CHECK_EQ(kTcdLaunch, out.phase);
    CHECK_EQ(1u, out.requestLaunch);
    CHECK_EQ(static_cast<u32>(kTcdSuppressAllReset), out.suppressMask);

    // Rep 1: Throw -> Tech In-Place -> 0f Spotdodge -> Escaped (Clean).
    in = makeTcdIn(11, tm::game::kStatusCaptureThrown, 2.0f, -10.0f);
    addTcdEv(in, tm::game::kStatusCaptureWait, tm::game::kStatusCaptureThrown);
    techchaseDefStep(st, cfg, in, out);
    CHECK_EQ(kTcdChase, out.phase);

    in = makeTcdIn(20, tm::game::kStatusPassive, 8.0f, -10.0f);
    addTcdEv(in, tm::game::kStatusDamageFall, tm::game::kStatusPassive);
    techchaseDefStep(st, cfg, in, out);
    CHECK_EQ(kTcdOptInPlace, st.activeOption);
    CHECK_EQ(kTcdChase, out.phase);

    in = makeTcdIn(28, tm::game::kStatusEscape, 8.0f, -2.0f);
    in.hmnActionable = 1u;
    addTcdEv(in, tm::game::kStatusPassive, tm::game::kStatusEscape);
    techchaseDefStep(st, cfg, in, out);
    CHECK_EQ(1u, out.completedThisFrame);
    CHECK_EQ(kTcdResult, out.phase);
    CHECK_EQ(kTcdGradeEscapedClean, st.lastGrade);
    CHECK_EQ(kTcToolSpotdodge, st.lastTool);
    CHECK_EQ(0u, st.lastEscapeGap);
    CHECK_EQ(1u, st.streak);
    CHECK_EQ(1u, st.bestStreak);
    CHECK_EQ(1u, st.cleanEscapes);
    CHECK(techchaseDefPanelFrozen(st));
    CHECK_EQ(static_cast<u16>(kTcdPanelHoldFrames), st.panel.holdFrames);
    CHECK_STR("Result", st.panel.rows[0].label);
    CHECK_STR("Escaped (Clean)", st.panel.rows[0].value);
    CHECK_STR("Spotdodge +0f", st.panel.rows[1].value);
    CHECK_STR("1 (Best 1)", st.panel.rows[2].value);

    // Advance through Result hold -> Reset -> Stage.
    for (int f = 0; f < kTcdResultHoldFrames; f++)
    {
        in = makeTcdIn(29 + f, tm::game::kStatusWait, 8.0f, -2.0f);
        techchaseDefStep(st, cfg, in, out);
    }
    CHECK_EQ(kTcdReset, out.phase);
    CHECK_EQ(1u, out.requestReset);
    CHECK_EQ(static_cast<u32>(kTcdSuppressAllReset), out.suppressMask);

    in = makeTcdIn(60, tm::game::kStatusWait, 0.0f, -12.0f);
    in.stageReady = 1u;
    techchaseDefStep(st, cfg, in, out);
    CHECK_EQ(kTcdStage, out.phase);
    CHECK_EQ(0u, out.requestReset); // single-pulse reset fired on Result -> Reset entry above
    // Panel B remains frozen across Reset -> Stage.
    CHECK(techchaseDefPanelFrozen(st));
    CHECK_STR("Escaped (Clean)", st.panel.rows[0].value);

    // Rep 2: Escaped (Tight) with +4f Jump gap.
    techchaseDefStep(st, cfg, in, out); // Stage -> Launch
    CHECK_EQ(kTcdLaunch, out.phase);
    in = makeTcdIn(62, tm::game::kStatusDown, 4.0f, -12.0f);
    techchaseDefStep(st, cfg, in, out); // Launch -> Chase
    in = makeTcdIn(70, tm::game::kStatusWait, 4.0f, -6.0f);
    in.hmnActionable = 1u;
    techchaseDefStep(st, cfg, in, out); // firstActionableFrame = 70
    in = makeTcdIn(74, tm::game::kStatusJumpSquat, 4.0f, -4.0f);
    in.hmnActionable = 1u;
    addTcdEv(in, tm::game::kStatusWait, tm::game::kStatusJumpSquat);
    techchaseDefStep(st, cfg, in, out);
    CHECK_EQ(kTcdGradeEscapedTight, st.lastGrade);
    CHECK_EQ(kTcToolJump, st.lastTool);
    CHECK_EQ(4u, st.lastEscapeGap);
    CHECK_EQ(2u, st.streak);
    CHECK_EQ(2u, st.bestStreak);
    CHECK_EQ(1u, st.tightEscapes);
    CHECK_STR("Escaped (Tight)", st.panel.rows[0].value);
    CHECK_STR("Jump +4f", st.panel.rows[1].value);

    // Rep 3: Re-Grabbed breaks streak, freezes Panel B for full 240f across reset.
    techchaseDefStartRep(st);
    in = makeTcdIn(100, tm::game::kStatusWait, 0.0f, -12.0f);
    in.stageReady = 1u;
    techchaseDefStep(st, cfg, in, out); // Stage -> Launch
    in = makeTcdIn(101, tm::game::kStatusPassiveFb, 6.0f, -12.0f);
    in.hmnMotionKind = kRtMotPassiveStandF;
    techchaseDefStep(st, cfg, in, out); // Launch -> Chase
    in = makeTcdIn(115, tm::game::kStatusPassiveFb, 20.0f, 8.0f);
    in.hmnMotionKind = kRtMotPassiveStandF;
    techchaseDefStep(st, cfg, in, out);
    CHECK_EQ(kTcdOptRollRight, st.activeOption);
    in = makeTcdIn(120, tm::game::kStatusCapturePulled, 20.0f, 12.0f);
    addTcdEv(in, tm::game::kStatusWait, tm::game::kStatusCapturePulled);
    techchaseDefStep(st, cfg, in, out);
    CHECK_EQ(kTcdGradeReGrabbed, st.lastGrade);
    CHECK_EQ(0u, st.streak);
    CHECK_EQ(2u, st.bestStreak);
    CHECK_EQ(1u, st.reGrabbedCount);
    CHECK_EQ(static_cast<u16>(kTcdPanelHoldFrames), st.panel.holdFrames);
    CHECK_STR("Re-Grabbed", st.panel.rows[0].value);
    CHECK_STR("Roll Right", st.panel.rows[1].value);
    CHECK_STR("0 (Best 2)", st.panel.rows[2].value);

    // Advance 30 frames (past Result -> Reset -> Stage): Panel B still frozen!
    for (int f = 0; f < 30; f++)
    {
        in = makeTcdIn(121 + f, tm::game::kStatusWait, 0.0f, -12.0f);
        techchaseDefStep(st, cfg, in, out);
    }
    CHECK(techchaseDefPanelFrozen(st));
    CHECK_EQ(static_cast<u16>(kTcdPanelHoldFrames - 30), st.panel.holdFrames);
    CHECK_STR("Re-Grabbed", st.panel.rows[0].value);

    // Rep 4: Punished (hitstun) + manual reset edge hygiene check.
    techchaseDefStartRep(st);
    in = makeTcdIn(200, tm::game::kStatusWait, 0.0f, -12.0f);
    in.stageReady = 1u;
    techchaseDefStep(st, cfg, in, out); // Stage -> Launch
    in = makeTcdIn(201, tm::game::kStatusDownWait, 4.0f, -8.0f);
    techchaseDefStep(st, cfg, in, out); // Launch -> Chase
    in = makeTcdIn(210, tm::game::kStatusDownDamage, 4.0f, -2.0f);
    in.hmnHitstun = 14;
    techchaseDefStep(st, cfg, in, out);
    CHECK_EQ(kTcdGradePunished, st.lastGrade);
    CHECK_EQ(1u, st.punishedCount);
    CHECK_STR("Punished", st.panel.rows[0].value);

    in = makeTcdIn(211, tm::game::kStatusWait, 0.0f, -12.0f);
    in.manualResetEdge = 1u;
    techchaseDefStep(st, cfg, in, out);
    CHECK_EQ(kTcdReset, out.phase);
    CHECK_EQ(1u, out.requestReset);
    CHECK_EQ(static_cast<u32>(kTcdSuppressAllReset), out.suppressMask);
    CHECK_STR("Punished", st.panel.rows[0].value);
}

TEST(lab_aids, techchase_def_chaser_ai_reaction_delay_and_styles)
{
    // Verify all 6 P1 option classifications.
    CHECK_EQ(kTcdOptInPlace, tcdClassifyP1Option(tm::game::kStatusPassive, -1, 1.0f, 0.0f));
    CHECK_EQ(kTcdOptRollRight, tcdClassifyP1Option(tm::game::kStatusPassiveFb, kRtMotPassiveStandF, 1.0f, 0.0f));
    CHECK_EQ(kTcdOptRollLeft, tcdClassifyP1Option(tm::game::kStatusPassiveFb, kRtMotPassiveStandB, 1.0f, 0.0f));
    CHECK_EQ(kTcdOptRollLeft, tcdClassifyP1Option(tm::game::kStatusPassiveFb, kRtMotPassiveStandF, -1.0f, 0.0f));
    CHECK_EQ(kTcdOptMissedNeutral, tcdClassifyP1Option(tm::game::kStatusDownStand, -1, 1.0f, 0.0f));
    CHECK_EQ(kTcdOptGetupAttack, tcdClassifyP1Option(tm::game::kStatusDownStandAttack, -1, 1.0f, 0.0f));
    CHECK_EQ(kTcdOptMissedRoll, tcdClassifyP1Option(tm::game::kStatusDownStandFb, -1, 1.0f, 0.0f));

    // Verify reaction delay clamping (14..22).
    CHECK_EQ(14u, tcdClampReactionDelay(5u));
    CHECK_EQ(16u, tcdClampReactionDelay(16u));
    CHECK_EQ(22u, tcdClampReactionDelay(40u));

    // 1. Reaction Grab: exact 16f human reaction delay before moving, then ChaseRun -> Grab.
    TechchaseDefState st;
    TechchaseDefConfig cfg;
    TechchaseDefOutput out;
    techchaseDefReset(st, 0xCAFEBABEu);
    techchaseDefDefaultConfig(cfg);
    cfg.chaserStyle = kTcdStyleReactionGrab;
    cfg.reactionDelay = 16u;

    techchaseDefStartRep(st);
    TechchaseDefInput in = makeTcdIn(10, tm::game::kStatusWait, 0.0f, -10.0f);
    in.stageReady = 1u;
    techchaseDefStep(st, cfg, in, out); // Stage -> Launch
    in = makeTcdIn(11, tm::game::kStatusDamageFall, 0.0f, -10.0f);
    techchaseDefStep(st, cfg, in, out); // Launch -> Chase

    // P1 rolls right at frame 12: CPU must stay idle for exact 16 frames (12..27).
    for (int f = 0; f < 16; f++)
    {
        in = makeTcdIn(12 + f, tm::game::kStatusPassiveFb, 28.0f, -10.0f);
        in.hmnMotionKind = kRtMotPassiveStandF;
        techchaseDefStep(st, cfg, in, out);
        CHECK_EQ(kTcdChase, out.phase);
        CHECK_EQ(kTcdIntentIdle, out.chaser.intent);
        CHECK_EQ(0u, out.chaser.buttons);
        CHECK_NEAR(0.0f, out.chaser.stickX, 0.001f);
    }

    // Frame 28 (+16f): CPU reacts -> ChaseRun right toward P1 (dist 38 > 13).
    in = makeTcdIn(28, tm::game::kStatusPassiveFb, 28.0f, -10.0f);
    in.hmnMotionKind = kRtMotPassiveStandF;
    techchaseDefStep(st, cfg, in, out);
    CHECK_EQ(kTcdIntentChaseRun, out.chaser.intent);
    CHECK_NEAR(1.0f, out.chaser.stickX, 0.001f);

    // Once CPU closes inside grab range (dist 8 <= 13), CPU outputs Grab!
    in = makeTcdIn(29, tm::game::kStatusPassiveFb, 28.0f, 20.0f);
    in.hmnMotionKind = kRtMotPassiveStandF;
    techchaseDefStep(st, cfg, in, out);
    CHECK_EQ(kTcdIntentGrab, out.chaser.intent);
    CHECK_EQ(static_cast<u32>(kTcdBtnGrab), out.chaser.buttons);

    // 2. Delayed Regrab: waits extra 4f in WaitPunish once inside grab range.
    techchaseDefReset(st, 0x11223344u);
    cfg.chaserStyle = kTcdStyleDelayedRegrab;
    cfg.reactionDelay = 14u;
    techchaseDefStartRep(st);
    in = makeTcdIn(10, tm::game::kStatusWait, 0.0f, -6.0f);
    in.stageReady = 1u;
    techchaseDefStep(st, cfg, in, out); // Launch
    in = makeTcdIn(11, tm::game::kStatusDamageFall, 0.0f, -6.0f);
    techchaseDefStep(st, cfg, in, out); // Chase
    for (int f = 0; f < 14; f++)
    {
        in = makeTcdIn(12 + f, tm::game::kStatusPassive, 0.0f, -6.0f);
        techchaseDefStep(st, cfg, in, out);
        CHECK_EQ(kTcdIntentIdle, out.chaser.intent);
    }
    for (int w = 0; w < kTcdDelayedRegrabExtra; w++)
    {
        in = makeTcdIn(26 + w, tm::game::kStatusPassive, 0.0f, -6.0f);
        techchaseDefStep(st, cfg, in, out);
        CHECK_EQ(kTcdIntentWaitPunish, out.chaser.intent);
        CHECK_EQ(0u, out.chaser.buttons);
    }
    in = makeTcdIn(30, tm::game::kStatusPassive, 0.0f, -6.0f);
    techchaseDefStep(st, cfg, in, out);
    CHECK_EQ(kTcdIntentGrab, out.chaser.intent);
    CHECK_EQ(static_cast<u32>(kTcdBtnGrab), out.chaser.buttons);

    // 3. Punish Attack + Getup Attack respect (shields during active getup attack).
    techchaseDefReset(st, 0x22334455u);
    cfg.chaserStyle = kTcdStylePunishAttack;
    cfg.reactionDelay = 14u;
    techchaseDefStartRep(st);
    in = makeTcdIn(10, tm::game::kStatusWait, 0.0f, -8.0f);
    in.stageReady = 1u;
    techchaseDefStep(st, cfg, in, out);
    in = makeTcdIn(11, tm::game::kStatusDownWait, 0.0f, -8.0f);
    techchaseDefStep(st, cfg, in, out);
    for (int f = 0; f < 14; f++)
    {
        in = makeTcdIn(12 + f, tm::game::kStatusDownStandAttack, 0.0f, -8.0f);
        techchaseDefStep(st, cfg, in, out);
        CHECK_EQ(kTcdIntentIdle, out.chaser.intent);
    }
    // WaitPunish + Guard while getup attack is active.
    for (int w = 0; w < kTcdGetupAttackWaitExtra; w++)
    {
        in = makeTcdIn(26 + w, tm::game::kStatusDownStandAttack, 0.0f, -8.0f);
        techchaseDefStep(st, cfg, in, out);
        CHECK_EQ(kTcdIntentWaitPunish, out.chaser.intent);
        CHECK_EQ(static_cast<u32>(kTcdBtnGuard), out.chaser.buttons);
    }
    // After getup attack window passes, commits Punish Attack.
    in = makeTcdIn(34, tm::game::kStatusDownStandAttack, 0.0f, -8.0f);
    techchaseDefStep(st, cfg, in, out);
    CHECK_EQ(kTcdIntentAttack, out.chaser.intent);
    CHECK_EQ(static_cast<u32>(kTcdBtnAttack), out.chaser.buttons);
    CHECK(out.chaser.stickX > 0.5f);

    // 4. Mixup style resolves deterministically across all 3 concrete styles.
    techchaseDefReset(st, 0x99887766u);
    cfg.chaserStyle = kTcdStyleMixup;
    u32 seenMask = 0u;
    for (int r = 0; r < 18; r++)
    {
        techchaseDefStartRep(st);
        in = makeTcdIn(10 + r * 4, tm::game::kStatusWait, 0.0f, -10.0f);
        in.stageReady = 1u;
        techchaseDefStep(st, cfg, in, out);
        CHECK(st.resolvedStyle < kTcdStyleMixup);
        seenMask |= (1u << st.resolvedStyle);
    }
    CHECK_EQ(0x7u, seenMask);

    // 5. DamageFall with hmnActionable==1 must NOT prematurely latch p1ActionableSeen;
    //    lying flat in DownWait triggers delayed down-tilt attack after reactionDelay.
    techchaseDefReset(st, 0x33445566u);
    cfg.chaserStyle = kTcdStyleReactionGrab;
    cfg.reactionDelay = 14u;
    techchaseDefStartRep(st);
    in = makeTcdIn(10, tm::game::kStatusWait, 0.0f, -10.0f);
    in.stageReady = 1u;
    techchaseDefStep(st, cfg, in, out); // Stage -> Launch
    for (int f = 0; f < 30; f++)
    {
        in = makeTcdIn(11 + f, tm::game::kStatusDamageFall, 0.0f, -10.0f);
        in.hmnActionable = 1u; // Brawl reports canAct() == true during DamageFall tumble
        techchaseDefStep(st, cfg, in, out);
        CHECK_EQ(kTcdChase, out.phase);
        CHECK_EQ(0u, st.p1ActionableSeen);
    }
    // P1 misses tech -> lies flat in DownWait -> CPU waits 14f reaction delay then swings low attack.
    for (int f = 0; f < 14; f++)
    {
        in = makeTcdIn(41 + f, tm::game::kStatusDownWait, 0.0f, -10.0f);
        in.hmnActionable = 1u;
        techchaseDefStep(st, cfg, in, out);
        CHECK_EQ(kTcdChase, out.phase);
        CHECK_EQ(0u, st.p1ActionableSeen);
        CHECK_EQ(kTcdIntentIdle, out.chaser.intent);
    }
    in = makeTcdIn(55, tm::game::kStatusDownWait, 0.0f, -10.0f);
    in.hmnActionable = 1u;
    techchaseDefStep(st, cfg, in, out);
    CHECK_EQ(kTcdIntentAttack, out.chaser.intent);
    CHECK_EQ(static_cast<u32>(kTcdBtnAttack), out.chaser.buttons);
    CHECK(out.chaser.stickY < -0.5f);
}

TEST(lab_aids, threat_range_2d_bubbles_and_facing_symmetry)
{
    ThreatAttackerPhysics rightFox = makeFoxPhys(0.0f, 0.0f, 1.0f);
    ThreatAttackerPhysics leftFox = makeFoxPhys(0.0f, 0.0f, -1.0f);
    ThreatBubbleSet rSet;
    ThreatBubbleSet lSet;
    CHECK(computeThreatBubbles(rightFox, rSet));
    CHECK(computeThreatBubbles(leftFox, lSet));
    CHECK_EQ(1u, rSet.valid);
    CHECK_EQ(1u, rSet.poke.valid);
    CHECK_EQ(1u, rSet.burst.valid);
    CHECK_EQ(1u, rSet.antiAir.valid);
    CHECK_EQ(kThreatShapeCapsule, rSet.poke.shape);
    CHECK_EQ(kThreatShapeCapsule, rSet.burst.shape);
    CHECK_EQ(kThreatShapeCircle, rSet.antiAir.shape);

    // Burst extends strictly farther ahead than Poke; AntiAir sits above Poke.
    CHECK(rSet.burst.box.maxX > rSet.poke.box.maxX + 10.0f);
    CHECK(rSet.antiAir.circle.cy > rSet.poke.capsule.ay + 12.0f);

    // Exact left/right mirror symmetry around x = 0.
    CHECK_NEAR(-rSet.poke.box.maxX, lSet.poke.box.minX, 0.001f);
    CHECK_NEAR(-rSet.burst.box.maxX, lSet.burst.box.minX, 0.001f);
    CHECK_NEAR(-rSet.antiAir.circle.cx, lSet.antiAir.circle.cx, 0.001f);

    // Semantic classification for right-facing attacker.
    CHECK_EQ(kThreatPoke, inThreatZone(rSet, 10.0f, 7.0f));
    CHECK_EQ(kThreatBurst, inThreatZone(rSet, 28.0f, 7.0f));
    CHECK_EQ(kThreatAntiAir, inThreatZone(rSet, 8.0f, 28.0f));
    CHECK_EQ(kThreatNone, inThreatZone(rSet, -12.0f, 7.0f));
    CHECK_EQ(kThreatNone, inThreatZone(rSet, 80.0f, 7.0f));

    // Mirror checks for left-facing attacker.
    CHECK_EQ(kThreatPoke, inThreatZone(lSet, -10.0f, 7.0f));
    CHECK_EQ(kThreatBurst, inThreatZone(lSet, -28.0f, 7.0f));
    CHECK_EQ(kThreatAntiAir, inThreatZone(lSet, -8.0f, 28.0f));
    CHECK_EQ(kThreatNone, inThreatZone(lSet, 12.0f, 7.0f));

    // Convenience overload + overlap mask check.
    CHECK_EQ(kThreatPoke, inThreatZone(rightFox, 10.0f, 7.0f));
    u32 mask = threatZoneMask(rSet, 10.0f, 7.0f);
    CHECK((mask & kThreatMaskPoke) != 0u);
    CHECK((mask & kThreatMaskBurst) != 0u);

    // Out-of-range coordinates safely return kThreatNone.
    CHECK_EQ(kThreatNone, inThreatZone(rSet, 1.0e9f, 0.0f));
    ThreatAttackerPhysics badPhys = rightFox;
    badPhys.x = 1.0e9f;
    CHECK(!computeThreatBubbles(badPhys, rSet));
}

TEST(lab_aids, threat_range_proximity_hysteresis_delay_and_ledge_trap)
{
    ThreatTriggerState st;
    ThreatTriggerConfig cfg;
    ThreatTriggerInput in;
    ThreatTriggerOutput out;

    threatTriggerReset(st);
    threatTriggerDefaultConfig(cfg);
    memset(&in, 0, sizeof(in));
    in.cpuPhys = makeFoxPhys(0.0f, 0.0f, 1.0f);
    in.cpuCanAct = 1u;
    in.playerX = 10.0f;
    in.playerY = 7.0f;

    // 1. Off preset never fires.
    cfg.preset = kTrigOff;
    threatTriggerStep(st, cfg, in, out);
    CHECK_EQ(0u, out.fired);
    CHECK_EQ(0u, st.fireCount);

    // 2. Approach Poke with 0f delay fires immediately, respects hysteresis & cooldown.
    cfg.preset = kTrigApproachPoke;
    cfg.reactionDelay = 0u;
    cfg.cooldownFrames = 10u;
    cfg.hysteresisMargin = 4.0f;
    threatTriggerStep(st, cfg, in, out);
    CHECK_EQ(1u, out.fired);
    CHECK_EQ(kTrigActPoke, out.action);
    CHECK_EQ(kThreatPoke, out.activeZone);
    CHECK_EQ(1u, st.fireCount);

    // Staying inside or jittering just outside poke (within 4u hysteresis) does not re-fire.
    ThreatBubbleSet bubbles;
    computeThreatBubbles(in.cpuPhys, bubbles);
    const float pokeEdge = bubbles.poke.box.maxX;
    for (int f = 0; f < 15; f++)
    {
        in.playerX = (f & 1) ? (pokeEdge - 0.5f) : (pokeEdge + 1.5f);
        threatTriggerStep(st, cfg, in, out);
        CHECK_EQ(0u, out.fired);
    }
    CHECK_EQ(1u, st.fireCount);

    // Exit cleanly past hysteresis margin, then re-enter after cooldown -> fires again!
    in.playerX = pokeEdge + 6.0f;
    threatTriggerStep(st, cfg, in, out);
    CHECK_EQ(0u, st.zoneEntered);
    in.playerX = 10.0f;
    threatTriggerStep(st, cfg, in, out);
    CHECK_EQ(1u, out.fired);
    CHECK_EQ(2u, st.fireCount);

    // 3. Burst Dash with 8f reaction delay: pending for 8 frames, fires on frame 8.
    threatTriggerReset(st);
    cfg.preset = kTrigBurstDash;
    cfg.reactionDelay = 8u;
    cfg.cooldownFrames = 20u;
    in.playerX = 28.0f;
    in.playerY = 7.0f;
    for (int f = 0; f < 8; f++)
    {
        threatTriggerStep(st, cfg, in, out);
        CHECK_EQ(0u, out.fired);
        CHECK_EQ(1u, out.pending);
        CHECK_EQ(kTrigActBurstApproach, out.action);
    }
    threatTriggerStep(st, cfg, in, out);
    CHECK_EQ(1u, out.fired);
    CHECK_EQ(kTrigActBurstApproach, out.action);
    CHECK_EQ(1u, st.fireCount);

    // 4. Anti-Air Jump fires only when target is airborne/elevated in AntiAir zone.
    threatTriggerReset(st);
    cfg.preset = kTrigAntiAirJump;
    cfg.reactionDelay = 0u;
    in.playerX = 8.0f;
    in.playerY = 4.0f;
    in.playerAirborne = 0u;
    threatTriggerStep(st, cfg, in, out);
    CHECK_EQ(0u, out.fired);

    in.playerY = 28.0f;
    in.playerAirborne = 1u;
    threatTriggerStep(st, cfg, in, out);
    CHECK_EQ(1u, out.fired);
    CHECK_EQ(kTrigActAntiAir, out.action);
    CHECK((out.buttons & kTrigBtnJump) != 0u);

    // 5. Ledge Trap: covers Roll, Jump, and Normal Getup cleanly on right ledge (dir = -1).
    threatTriggerReset(st);
    cfg.preset = kTrigLedgeTrap;
    cfg.reactionDelay = 4u;
    cfg.cooldownFrames = 6u;
    in.hasLedge = 1u;
    in.ledgeX = 68.0f;
    in.ledgeY = 0.0f;
    in.ledgeDir = -1.0f;
    in.cpuPhys = makeFoxPhys(54.0f, 0.0f, 1.0f);

    // Step 5a: Player hangs on ledge -> arms trap, does NOT fire prematurely.
    in.playerOnLedge = 1u;
    in.playerLedgeCue = kLedgeCueHanging;
    in.playerX = 68.0f;
    in.playerY = -2.0f;
    in.playerAirborne = 0u;
    threatTriggerStep(st, cfg, in, out);
    CHECK_EQ(1u, st.ledgeTrapArmed);
    CHECK_EQ(0u, out.fired);

    // Step 5b: Player chooses Roll -> 4f delay -> covers Roll spot (68 - 24 = 44).
    in.playerOnLedge = 0u;
    in.playerLedgeCue = kLedgeCueRoll;
    for (int f = 0; f < 4; f++)
    {
        threatTriggerStep(st, cfg, in, out);
        CHECK_EQ(0u, out.fired);
        CHECK_EQ(1u, out.pending);
    }
    threatTriggerStep(st, cfg, in, out);
    CHECK_EQ(1u, out.fired);
    CHECK_EQ(kTrigActCoverLedgeRoll, out.action);
    CHECK_NEAR(44.0f, out.aimX, 0.01f);

    // Step 5c: Cooldown clears, player re-grabs ledge, then Jumps -> covers Jump!
    cfg.reactionDelay = 0u;
    for (int f = 0; f < 6; f++)
    {
        in.playerOnLedge = 1u;
        in.playerLedgeCue = kLedgeCueHanging;
        threatTriggerStep(st, cfg, in, out);
    }
    in.playerOnLedge = 0u;
    in.playerLedgeCue = kLedgeCueNone; // verify position-based inference too!
    in.playerAirborne = 1u;
    in.playerX = 60.0f;
    in.playerY = 18.0f;
    threatTriggerStep(st, cfg, in, out);
    CHECK_EQ(1u, out.fired);
    CHECK_EQ(kTrigActCoverLedgeJump, out.action);
    CHECK_NEAR(24.0f, out.aimY, 0.01f);

    // Step 5d: Cooldown clears, player re-grabs ledge, then Normal Getup -> covers Normal!
    for (int f = 0; f < 6; f++)
    {
        in.playerOnLedge = 1u;
        in.playerLedgeCue = kLedgeCueHanging;
        threatTriggerStep(st, cfg, in, out);
    }
    in.playerOnLedge = 0u;
    in.playerLedgeCue = kLedgeCueNormal;
    in.playerAirborne = 0u;
    in.playerX = 60.0f;
    in.playerY = 0.0f;
    threatTriggerStep(st, cfg, in, out);
    CHECK_EQ(1u, out.fired);
    CHECK_EQ(kTrigActCoverLedgeNormal, out.action);
    CHECK_EQ(static_cast<u32>(kTrigBtnGrab), out.buttons);
}

TEST(lab_aids, warmup_playlists_and_smooth_stage_advance)
{
    // Verify all 4 built-in presets are plain Smash English with zero slashes.
    for (u8 p = 0u; p < kWarmupPresetCount; p++)
    {
        const WarmupPlaylistDef& def = warmupPresetDef(p);
        CHECK(def.name != NULL && def.name[0] != '\0');
        CHECK(hasNoSlash(def.name));
        CHECK(isPlainAscii(def.name));
        CHECK_EQ(4u, def.stageCount);
        for (u8 s = 0u; s < def.stageCount; s++)
        {
            CHECK(def.stages[s].title != NULL && def.stages[s].title[0] != '\0');
            CHECK(hasNoSlash(def.stages[s].title));
            CHECK(isPlainAscii(def.stages[s].title));
            CHECK(def.stages[s].targetReps > 0u || def.stages[s].targetFrames > 0u);
        }
    }
    CHECK_STR("Movement & L-Cancel", warmupPresetName(kWarmupMovementLCancel));
    CHECK_STR("Defense & Out of Shield", warmupPresetName(kWarmupDefenseOos));
    CHECK_STR("Recovery & Edgeguard", warmupPresetName(kWarmupRecoveryEdgeguard));
    CHECK_STR("Custom 4-Stage", warmupPresetName(kWarmupCustom4Stage));

    // Walk a custom 2-stage playlist: Stage 0 finishes by reps, Stage 1 finishes by timer.
    WarmupStageDef custom[2] = {
        {"Wavedash Flow",   kWarmupModeSkillDrill, tm::drills::kDrillWavedash, 5u, 600u},
        {"L-Cancel Rhythm", kWarmupModeSkillDrill, tm::drills::kDrillLCancel,  0u, 120u}
    };
    WarmupPlaylistState st;
    warmupStartCustom(st, custom, 2u);
    CHECK_EQ(kWarmupRunning, st.phase);
    CHECK_EQ(0u, st.stageIndex);
    CHECK_EQ(2u, st.stageCount);

    // 4 reps (3 pass, 1 miss) + 10 frames -> still in Stage 0 (75% pass rate).
    for (int f = 0; f < 10; f++)
    {
        warmupStepFrame(st, true);
    }
    warmupRecordRep(st, true);
    warmupRecordRep(st, true);
    warmupRecordRep(st, false);
    warmupRecordRep(st, true);
    CHECK_EQ(kWarmupRunning, st.phase);
    CHECK_EQ(75u, warmupStagePassRatePct(st));

    // 5th rep completes Stage 0 -> smooth kWarmupAdvancing (zero nag popup!).
    warmupRecordRep(st, true);
    CHECK_EQ(kWarmupAdvancing, st.phase);
    CHECK_EQ(static_cast<u8>(kWarmupTransitionFrames), st.transitionTimer);
    CHECK_EQ(1u, st.history[0].completed);
    CHECK_EQ(5u, st.history[0].repsCompleted);
    CHECK_EQ(4u, st.history[0].repsPassed);
    CHECK_EQ(10u, st.history[0].elapsedFrames);

    // Step smooth transition countdown to Stage 1.
    for (int f = 0; f < kWarmupTransitionFrames - 1; f++)
    {
        warmupStepFrame(st, true);
        CHECK_EQ(kWarmupAdvancing, st.phase);
        CHECK_EQ(0u, st.stageChangedThisFrame);
    }
    warmupStepFrame(st, true);
    CHECK_EQ(kWarmupRunning, st.phase);
    CHECK_EQ(1u, st.stageIndex);
    CHECK_EQ(1u, st.stageChangedThisFrame);
    CHECK_EQ(0u, st.stageRepsDone);
    CHECK_EQ(0u, st.stageElapsedFrames);

    // Stage 1: finish via 120-frame timer target with 3/3 passes.
    warmupRecordRep(st, true);
    warmupRecordRep(st, true);
    warmupRecordRep(st, true);
    for (int f = 0; f < 119; f++)
    {
        warmupStepFrame(st, true);
        CHECK_EQ(kWarmupRunning, st.phase);
    }
    warmupStepFrame(st, true);
    CHECK_EQ(kWarmupComplete, st.phase);
    CHECK_EQ(1u, st.playlistFinishedThisFrame);
    CHECK_EQ(8u, st.totalRepsDone);
    CHECK_EQ(7u, st.totalRepsPassed);
    CHECK_EQ(87u, warmupTotalPassRatePct(st)); // 700 / 8 = 87

    // Test manual skip on built-in preset.
    warmupStartPreset(st, kWarmupDefenseOos);
    CHECK_EQ(0u, st.stageIndex);
    warmupSkipStage(st);
    CHECK_EQ(1u, st.stageIndex);
    CHECK_EQ(1u, st.stageChangedThisFrame);
    CHECK_EQ(0u, st.history[0].completed);
}

TEST(lab_aids, auto_fade_tiers_and_hysteresis)
{
    AutoFadeState st;
    AutoFadeConfig cfg;
    autoFadeReset(st);
    autoFadeDefaultConfig(cfg);

    // Verify boolean HUD/audio flags for each tier.
    AutoFadeFlags fFull = autoFadeFlagsForTier(kAutoFadeFullAids);
    CHECK(fFull.showOverlay && fFull.showTimingBar && fFull.showOsd && fFull.playCue);
    AutoFadeFlags fRed = autoFadeFlagsForTier(kAutoFadeReducedAids);
    CHECK(!fRed.showOverlay && !fRed.showTimingBar && fRed.showOsd && fRed.playCue);
    AutoFadeFlags fBlind = autoFadeFlagsForTier(kAutoFadeBlindFlow);
    CHECK(!fBlind.showOverlay && !fBlind.showTimingBar && !fBlind.showOsd && !fBlind.playCue);

    // Disabled config always exposes Full Aids.
    cfg.enabled = 0u;
    st.tier = kAutoFadeBlindFlow;
    AutoFadeFlags fOff = autoFadeFlags(st, cfg);
    CHECK(fOff.showOverlay && fOff.showTimingBar && fOff.showOsd && fOff.playCue);

    // Re-enable and reset.
    autoFadeReset(st);
    autoFadeDefaultConfig(cfg);
    CHECK_EQ(kAutoFadeFullAids, st.tier);

    // First 9 passes: rolling window not full yet (need 10 reps) -> stays Full Aids.
    for (int i = 0; i < 9; i++)
    {
        CHECK(!autoFadeRecordRep(st, cfg, true));
        CHECK_EQ(kAutoFadeFullAids, st.tier);
    }

    // 10th rep pass -> 100% >= 85% -> steps down Full Aids -> Reduced Aids.
    CHECK(autoFadeRecordRep(st, cfg, true));
    CHECK_EQ(kAutoFadeReducedAids, st.tier);
    CHECK_EQ(kAutoFadeTransSteppedDown, st.lastTransition);

    // Next 4 passes stay in Reduced Aids due to minRepsPerTier dwell (5).
    for (int i = 0; i < 4; i++)
    {
        CHECK(!autoFadeRecordRep(st, cfg, true));
        CHECK_EQ(kAutoFadeReducedAids, st.tier);
    }
    // 5th pass in Reduced Aids -> steps down Reduced Aids -> Blind Flow!
    CHECK(autoFadeRecordRep(st, cfg, true));
    CHECK_EQ(kAutoFadeBlindFlow, st.tier);
    CHECK_EQ(kAutoFadeTransSteppedDown, st.lastTransition);

    // Deadband hysteresis check: alternating 70-80% in Blind Flow never oscillates!
    for (int i = 0; i < 30; i++)
    {
        bool ok = (i % 4) != 0; // 75% pass rate (inside 55%..85% deadband)
        CHECK(!autoFadeRecordRep(st, cfg, ok));
        CHECK_EQ(kAutoFadeBlindFlow, st.tier);
    }

    // Drop below 55%: 5 consecutive misses in Blind Flow -> gently restores ONE tier to Reduced Aids.
    for (int i = 0; i < 5; i++)
    {
        bool changed = autoFadeRecordRep(st, cfg, false);
        if (st.tier == kAutoFadeReducedAids)
        {
            CHECK(changed);
            CHECK_EQ(kAutoFadeTransRestored, st.lastTransition);
            break;
        }
    }
    CHECK_EQ(kAutoFadeReducedAids, st.tier);

    // Directional gating: hitting 5 passes right after restoring NEVER falsely drops to Full Aids!
    for (int i = 0; i < 5; i++)
    {
        autoFadeRecordRep(st, cfg, true);
        CHECK(st.tier != kAutoFadeFullAids);
    }

    // Sustained misses (5+ misses with rate < 55%) gently restores Reduced Aids -> Full Aids.
    bool restoredToFull = false;
    for (int i = 0; i < 10; i++)
    {
        if (autoFadeRecordRep(st, cfg, false) && st.tier == kAutoFadeFullAids)
        {
            restoredToFull = true;
            break;
        }
    }
    CHECK(restoredToFull);
    CHECK_EQ(kAutoFadeFullAids, st.tier);

    // Inverted config thresholds sanitize with >= 10% hysteresis deadband.
    AutoFadeConfig badCfg = {1u, 70u, 90u, 0u};
    autoFadeSanitizeConfig(badCfg);
    CHECK_EQ(70u, badCfg.stepDownPct);
    CHECK_EQ(60u, badCfg.restorePct);
    CHECK_EQ(1u, badCfg.minRepsPerTier);
}

TEST(lab_aids, tech_encyclopedia_budget_entries_and_filters)
{
    // Exact <= 4096 B footprint verification.
    const u32 bytes = techEncTableBytes();
    CHECK(bytes > 0u);
    CHECK(bytes <= 4096u);
    NOTE("tech_encyclopedia_core footprint = %u / 4096 B", static_cast<unsigned>(bytes));

    CHECK_EQ(22, techEncCount());
    CHECK_EQ(16, techEncCountUniversal());
    CHECK_EQ(6, techEncCountCharTech());

    // Verify all 16 Universal P+ Tech titles and representative Character Tech entries exist.
    static const char* const kRequiredTitles[] = {
        "Wavedash", "Ledgedash", "L-Cancel", "Powershield",
        "Crouch Cancel", "ASDI Down", "SDI", "Shield Drop",
        "DACUS", "RAR", "B-Reverse", "Wavebounce",
        "Pivot Grab", "Slide-Off", "Footstool", "AGT",
        "Shine Jump Cancel", "Float Cancel", "Double-Jump Cancel",
        "Aura Sphere Cancel", "Wolf Flash Shorten", "Snake C4 Recovery"
    };
    const int reqCount = static_cast<int>(sizeof(kRequiredTitles) / sizeof(kRequiredTitles[0]));
    CHECK_EQ(techEncCount(), reqCount);

    for (int i = 0; i < techEncCount(); i++)
    {
        TechEncEntry e;
        CHECK(techEncAt(i, e));
        CHECK_EQ(static_cast<u8>(i), e.index);
        CHECK(e.category >= kTechCatMovement && e.category < kTechCatCount);
        CHECK_STR(kRequiredTitles[i], e.title);
        CHECK(e.title[0] != '\0');
        CHECK(e.window[0] != '\0');
        CHECK(e.input[0] != '\0');
        CHECK(e.note[0] != '\0');
        CHECK(hasNoSlash(e.title));
        CHECK(isPlainAscii(e.title));
        CHECK(isPlainAscii(e.window));
        CHECK(isPlainAscii(e.input));
        CHECK(isPlainAscii(e.note));
        CHECK_EQ(static_cast<u8>(i >= 16 ? 1u : 0u), e.isCharTech);
    }

    // Verify category labels and filtering consistency.
    CHECK_STR("All", techEncCategoryName(kTechCatAll));
    CHECK_STR("Movement", techEncCategoryName(kTechCatMovement));
    CHECK_STR("Defense", techEncCategoryName(kTechCatDefense));
    CHECK_STR("Offense", techEncCategoryName(kTechCatOffense));
    CHECK_STR("Recovery", techEncCategoryName(kTechCatRecovery));
    CHECK_STR("Items & Ledge", techEncCategoryName(kTechCatItemsLedge));

    int sumByCat = 0;
    for (u8 cat = kTechCatMovement; cat < kTechCatCount; cat++)
    {
        int cnt = techEncCountByCategory(cat);
        CHECK(cnt > 0);
        sumByCat += cnt;
        for (int k = 0; k < cnt; k++)
        {
            TechEncEntry e;
            CHECK(techEncAtFiltered(cat, k, e));
            CHECK_EQ(cat, e.category);
        }
        TechEncEntry oob;
        CHECK(!techEncAtFiltered(cat, cnt, oob));
    }
    CHECK_EQ(techEncCount(), sumByCat);
    CHECK_EQ(techEncCount(), techEncCountByCategory(kTechCatAll));
    CHECK_EQ(0, techEncCountByCategory(99u));

    TechEncEntry bad;
    CHECK(!techEncAt(-1, bad));
    CHECK(!techEncAt(techEncCount(), bad));
    CHECK(!techEncAtFiltered(kTechCatAll, -1, bad));
    CHECK(!techEncAtFiltered(kTechCatCount, 0, bad));

    // Verify packed kStrings holds exact kTechEncCount * 4 NUL-terminated entries.
    int nulCount = 0;
    for (size_t b = 0; b < sizeof(tech_enc_detail::kStrings); b++)
    {
        if (tech_enc_detail::kStrings[b] == '\0')
        {
            nulCount++;
        }
    }
    CHECK_EQ(kTechEncCount * 4, nulCount);
}

TEST(lab_aids, edge_cases_and_stack_footprint_bounds)
{
    // Confirm all pure POD state and I/O structs stay lean for < 1 KB Wii stack ceilings.
    CHECK(sizeof(TechchaseDefState) <= 384u);
    CHECK(sizeof(TechchaseDefInput) <= 256u);
    CHECK(sizeof(TechchaseDefOutput) <= 64u);
    CHECK(sizeof(ThreatBubbleSet) <= 256u);
    CHECK(sizeof(ThreatTriggerState) <= 64u);
    CHECK(sizeof(WarmupPlaylistState) <= 256u);
    CHECK(sizeof(AutoFadeState) <= 64u);
    CHECK(sizeof(TechEncEntry) <= 32u);

    // 1. Techchase Defense: Launch timeout resets cleanly as no-contest (preserves streak),
    //    30f actionable timeout grades Punished, and autoReset=0 returns to kTcdIdle.
    {
        TechchaseDefState st;
        TechchaseDefConfig cfg;
        TechchaseDefOutput out;
        techchaseDefReset(st, 0xABCD1234u);
        techchaseDefDefaultConfig(cfg);
        st.streak = 3u;
        st.bestStreak = 5u;

        techchaseDefStartRep(st);
        TechchaseDefInput in = makeTcdIn(10, tm::game::kStatusWait, 0.0f, -10.0f);
        in.stageReady = 1u;
        techchaseDefStep(st, cfg, in, out); // Stage -> Launch
        CHECK_EQ(kTcdLaunch, out.phase);

        for (int f = 0; f < kTcdLaunchTimeoutFrames; f++)
        {
            in = makeTcdIn(11 + f, tm::game::kStatusWait, 0.0f, -10.0f);
            techchaseDefStep(st, cfg, in, out);
        }
        CHECK_EQ(kTcdReset, out.phase);
        CHECK_EQ(1u, out.requestReset);
        CHECK_EQ(3u, st.streak); // preserved across no-contest launch timeout

        // 30f actionable timeout without escape -> Punished, autoReset=0 -> Idle.
        cfg.autoReset = 0u;
        techchaseDefStartRep(st);
        in = makeTcdIn(200, tm::game::kStatusWait, 0.0f, -10.0f);
        in.stageReady = 1u;
        techchaseDefStep(st, cfg, in, out); // Launch
        in = makeTcdIn(201, tm::game::kStatusPassive, 0.0f, -10.0f);
        techchaseDefStep(st, cfg, in, out); // Chase
        in = makeTcdIn(205, tm::game::kStatusWait, 0.0f, -10.0f);
        in.hmnActionable = 1u;
        techchaseDefStep(st, cfg, in, out); // firstActionableFrame = 205
        in = makeTcdIn(235, tm::game::kStatusWait, 0.0f, -10.0f);
        in.hmnActionable = 1u;
        techchaseDefStep(st, cfg, in, out); // 30f elapsed -> Punished
        CHECK_EQ(kTcdGradePunished, st.lastGrade);
        CHECK_EQ(0u, st.streak);
        CHECK_EQ(kTcdResult, out.phase);
        for (int f = 0; f < kTcdResultHoldFrames; f++)
        {
            in = makeTcdIn(236 + f, tm::game::kStatusWait, 0.0f, -10.0f);
            techchaseDefStep(st, cfg, in, out);
        }
        CHECK_EQ(kTcdIdle, out.phase);
        CHECK_EQ(1u, st.awaitingManualReset);
        // Auto-Reset=Off MUST stay in kTcdIdle across subsequent frames even with stageReady=1 until manual reset.
        for (int f = 0; f < 120; f++)
        {
            in = makeTcdIn(260 + f, tm::game::kStatusWait, 0.0f, -10.0f);
            in.stageReady = 1u;
            techchaseDefStep(st, cfg, in, out);
            CHECK_EQ(kTcdIdle, out.phase);
            CHECK_EQ(0u, out.requestLaunch);
            CHECK_EQ(0u, out.requestReset);
        }
        in = makeTcdIn(400, tm::game::kStatusWait, 0.0f, -10.0f);
        in.stageReady = 1u;
        in.manualResetEdge = 1u;
        techchaseDefStep(st, cfg, in, out);
        CHECK_EQ(kTcdReset, out.phase);
        CHECK_EQ(1u, out.requestReset);
        CHECK_EQ(0u, st.awaitingManualReset);

        // Holding Shield does NOT auto-win against Reaction Grab; CPU can still re-grab!
        techchaseDefReset(st, 0x55667788u);
        cfg.autoReset = 1u;
        cfg.chaserStyle = kTcdStyleReactionGrab;
        techchaseDefStartRep(st);
        in = makeTcdIn(500, tm::game::kStatusWait, 0.0f, -6.0f);
        in.stageReady = 1u;
        techchaseDefStep(st, cfg, in, out); // Launch
        in = makeTcdIn(501, tm::game::kStatusPassive, 0.0f, -6.0f);
        techchaseDefStep(st, cfg, in, out); // Chase
        in = makeTcdIn(505, tm::game::kStatusGuardOn, 0.0f, -6.0f);
        techchaseDefStep(st, cfg, in, out);
        CHECK_EQ(kTcdChase, out.phase);
        CHECK_EQ(0u, out.completedThisFrame);
        in = makeTcdIn(506, tm::game::kStatusCapturePulled, 0.0f, -6.0f);
        techchaseDefStep(st, cfg, in, out);
        CHECK_EQ(kTcdResult, out.phase);
        CHECK_EQ(kTcdGradeReGrabbed, st.lastGrade);
        CHECK_STR("Option", st.panel.rows[1].label);

        // Authentic DamageFly knockdown launch (hitstun > 0) enters Chase without
        // false-grading Punished during airborne fall or same-frame tech transition,
        // and grades Escaped Clean once P1 techs and spotdodges on frame 0.
        techchaseDefReset(st, 0x33445566u);
        cfg.autoReset = 1u;
        cfg.chaserStyle = kTcdStyleReactionGrab;
        techchaseDefStartRep(st);
        in = makeTcdIn(700, tm::game::kStatusWait, 0.0f, -12.0f);
        in.stageReady = 1u;
        techchaseDefStep(st, cfg, in, out); // Stage -> Launch
        in = makeTcdIn(701, tm::game::kStatusDamageFly, 0.0f, -12.0f);
        in.hmnHitstun = 20;
        techchaseDefStep(st, cfg, in, out); // Launch -> Chase (sawPostLaunchTechOrAct == 0)
        CHECK_EQ(kTcdChase, out.phase);
        CHECK_EQ(0u, st.sawPostLaunchTechOrAct);
        in = makeTcdIn(702, tm::game::kStatusDamageFly, 0.0f, -12.0f);
        in.hmnHitstun = 19;
        techchaseDefStep(st, cfg, in, out); // still falling in hitstun: NOT Punished!
        CHECK_EQ(kTcdChase, out.phase);
        CHECK_EQ(0u, out.completedThisFrame);
        in = makeTcdIn(705, tm::game::kStatusPassive, 0.0f, -12.0f);
        in.hmnHitstun = 16; // Brawl leaves raw LA-Basic[56] non-zero when DamageFly enters Passive/Down
        in.hmnEventCount = 2u;
        in.hmnEvents[0].status = tm::game::kStatusDamageFly;
        in.hmnEvents[0].motionKind = -1;
        in.hmnEvents[1].status = tm::game::kStatusPassive;
        in.hmnEvents[1].motionKind = -1;
        techchaseDefStep(st, cfg, in, out); // same-frame [DamageFly, Passive] -> NOT Punished!
        CHECK_EQ(kTcdChase, out.phase);
        CHECK_EQ(0u, out.completedThisFrame);
        CHECK_EQ(1u, st.sawPostLaunchTechOrAct);
        CHECK_EQ(kTcdOptInPlace, st.activeOption);
        in = makeTcdIn(725, tm::game::kStatusEscape, 0.0f, -12.0f);
        in.hmnActionable = 1u;
        techchaseDefStep(st, cfg, in, out);
        CHECK_EQ(kTcdResult, out.phase);
        CHECK_EQ(1u, out.completedThisFrame);
        CHECK_EQ(kTcdGradeEscapedClean, st.lastGrade);
        CHECK_EQ(1u, st.streak);

        // Air tumble wiggle-out before touching floor resets cleanly without penalizing streak.
        techchaseDefReset(st, 0x778899AAu);
        st.streak = 2u;
        techchaseDefStartRep(st);
        in = makeTcdIn(600, tm::game::kStatusWait, 0.0f, -10.0f);
        in.stageReady = 1u;
        techchaseDefStep(st, cfg, in, out); // Launch
        in = makeTcdIn(601, tm::game::kStatusDamageFall, 0.0f, -10.0f);
        techchaseDefStep(st, cfg, in, out); // Chase (sawPostLaunchTechOrAct == 0)
        in = makeTcdIn(602, tm::game::kStatusJumpAerial, 0.0f, -10.0f);
        techchaseDefStep(st, cfg, in, out);
        CHECK_EQ(kTcdReset, out.phase);
        CHECK_EQ(1u, out.requestReset);
        CHECK_EQ(0u, out.completedThisFrame);
        CHECK_EQ(2u, st.streak);
    }

    // 2. Threat Range: Left ledge (ledgeDir = +1), cpuCanAct hold, cooldown vs re-entry.
    {
        ThreatTriggerState st;
        ThreatTriggerConfig cfg;
        ThreatTriggerInput in;
        ThreatTriggerOutput out;
        threatTriggerReset(st);
        threatTriggerDefaultConfig(cfg);
        memset(&in, 0, sizeof(in));

        cfg.preset = kTrigLedgeTrap;
        cfg.reactionDelay = 0u;
        cfg.cooldownFrames = 8u;
        in.cpuPhys = makeFoxPhys(-54.0f, 0.0f, -1.0f);
        in.hasLedge = 1u;
        in.ledgeX = -68.0f;
        in.ledgeY = 0.0f;
        in.ledgeDir = 1.0f;
        in.cpuCanAct = 0u; // busy on frame Roll cue arrives

        in.playerOnLedge = 1u;
        in.playerLedgeCue = kLedgeCueHanging;
        threatTriggerStep(st, cfg, in, out);
        CHECK_EQ(1u, st.ledgeTrapArmed);

        in.playerOnLedge = 0u;
        in.playerLedgeCue = kLedgeCueRoll;
        threatTriggerStep(st, cfg, in, out);
        CHECK_EQ(0u, out.fired);
        CHECK_EQ(1u, out.pending); // waits while cpuCanAct == 0

        in.cpuCanAct = 1u;
        threatTriggerStep(st, cfg, in, out);
        CHECK_EQ(1u, out.fired);
        CHECK_EQ(kTrigActCoverLedgeRoll, out.action);
        CHECK_NEAR(-44.0f, out.aimX, 0.01f); // -68 + 24

        // Cooldown blocks immediate re-fire even if player re-grabs & rolls next frame.
        in.playerOnLedge = 1u;
        in.playerLedgeCue = kLedgeCueHanging;
        threatTriggerStep(st, cfg, in, out);
        in.playerOnLedge = 0u;
        in.playerLedgeCue = kLedgeCueNormal;
        threatTriggerStep(st, cfg, in, out);
        CHECK_EQ(0u, out.fired);
    }

    // 3. Warm-Up Custom fallback, pause freeze, and Auto-Fade Aids 100-rep ring stability.
    {
        WarmupPlaylistState wst;
        warmupStartCustom(wst, NULL, 0u);
        CHECK_EQ(kWarmupCustom4Stage, wst.presetId);
        CHECK_EQ(4u, wst.stageCount);

        warmupStepFrame(wst, false); // paused frame must not advance elapsed timer
        CHECK_EQ(0u, wst.stageElapsedFrames);
        warmupStepFrame(wst, true);
        CHECK_EQ(1u, wst.stageElapsedFrames);

        AutoFadeState ac;
        AutoFadeConfig acCfg;
        autoFadeReset(ac);
        autoFadeDefaultConfig(acCfg);
        for (int i = 0; i < 100; i++)
        {
            autoFadeRecordRep(ac, acCfg, true);
        }
        CHECK_EQ(100u, ac.totalReps);
        CHECK_EQ(100u, autoFadeRollingPct(ac));
        CHECK_EQ(kAutoFadeBlindFlow, ac.tier);
        CHECK_EQ(2u, ac.tierChanges); // Full -> Reduced -> Blind, then steady
    }
}

TEST(lab_aids, menu_doors_curated_isolation_pb_slot_and_sanitization)
{
    // 1. Settings ABI size unchanged and lab aids fields default strictly to 0 (Sensible Defaults).
    tm::main::Settings s;
    tm::main::resetSettings();
    s = tm::main::settings();
    CHECK_EQ(728u, sizeof(tm::main::Settings));
    CHECK_EQ(0u, s.inputViewerOpts.threatRange);
    CHECK_EQ(0u, s.inputViewerOpts.autoFade);
    CHECK_EQ(0u, s.inputViewerOpts.threatTrigger);

    // Out-of-range lab aids fields clamp cleanly to their max bounds.
    s.inputViewerOpts.threatRange = 99u;
    s.inputViewerOpts.autoFade = 99u;
    s.inputViewerOpts.threatTrigger = 99u;
    tm::main::sanitizeSettings(s);
    CHECK_EQ(static_cast<u8>(tm::display::kWhoBoth), s.inputViewerOpts.threatRange);
    CHECK_EQ(static_cast<u8>(tm::main::kAutoFadeOn), s.inputViewerOpts.autoFade);
    CHECK_EQ(static_cast<u8>(tm::main::kThreatTrigLedgeTrap), s.inputViewerOpts.threatTrigger);

    // Valid lab aids values survive sanitization intact.
    s.inputViewerOpts.threatRange = static_cast<u8>(tm::display::kWhoBoth);
    s.inputViewerOpts.autoFade = static_cast<u8>(tm::main::kAutoFadeOn);
    s.inputViewerOpts.threatTrigger = static_cast<u8>(tm::main::kThreatTrigLedgeTrap);
    tm::main::sanitizeSettings(s);
    CHECK_EQ(static_cast<u8>(tm::display::kWhoBoth), s.inputViewerOpts.threatRange);
    CHECK_EQ(static_cast<u8>(tm::main::kAutoFadeOn), s.inputViewerOpts.autoFade);
    CHECK_EQ(static_cast<u8>(tm::main::kThreatTrigLedgeTrap), s.inputViewerOpts.threatTrigger);

    // 2. Curated isolation: Layer 2 strips Lab-only threatRange/threatTrigger on curated entry,
    //    while preserving Home Lab's values and carrying Layer 1 autoFade across modes.
    CuratedIsolationState iso;
    memset(&iso, 0, sizeof(iso));
    tm::main::Settings live = s;
    curatedIsolationEnter(iso, live, kCuratedResetLayer2);
    CHECK_EQ(0u, live.inputViewerOpts.threatRange);
    CHECK_EQ(0u, live.inputViewerOpts.threatTrigger);
    CHECK_EQ(static_cast<u8>(tm::main::kAutoFadeOn), live.inputViewerOpts.autoFade);

    // Toggling autoFade Off inside curated propagates back to Home Lab without wiping threatRange/threatTrigger.
    live.inputViewerOpts.autoFade = static_cast<u8>(tm::main::kAutoFadeOff);
    curatedIsolationExit(iso, live);
    CHECK_EQ(static_cast<u8>(tm::main::kAutoFadeOff), live.inputViewerOpts.autoFade);
    CHECK_EQ(static_cast<u8>(tm::display::kWhoBoth), live.inputViewerOpts.threatRange);
    CHECK_EQ(static_cast<u8>(tm::main::kThreatTrigLedgeTrap), live.inputViewerOpts.threatTrigger);

    // 3. Dedicated Techchase Defense PB slot (slot 30) and Character Training alt slot (slot 31).
    CHECK_EQ(30, static_cast<int>(tm::drills::kBestSlotTechchaseDefense));
    CHECK_EQ(31, static_cast<int>(tm::drills::kBestSlotCharTrainingAlt));
    CHECK_EQ(32, static_cast<int>(tm::drills::kBestSlotUsedCount));
    CHECK_EQ(static_cast<int>(tm::drills::kBestSlotTechchase), tm::drills::scenarioBestSlot(2, 0));
    CHECK_EQ(static_cast<int>(tm::drills::kBestSlotTechchaseDefense), tm::drills::scenarioBestSlot(2, 1));

    // 4. Exact menu door placements & Sensible Defaults.
    CHECK(strcmp(tm::ui::pages::kHudOverlays.options[tm::ui::pages::kHudOverlaysThreatRangeRow].name, "Threat Range")
          == 0);
    CHECK_EQ(0, static_cast<int>(tm::ui::pages::kHudOverlays.options[tm::ui::pages::kHudOverlaysThreatRangeRow].def));
    CHECK(strcmp(tm::ui::pages::kOsdMenu.options[11].name, "Fade Aids on Streak") == 0);
    CHECK_EQ(0, static_cast<int>(tm::ui::pages::kOsdMenu.options[11].def));
    CHECK(strcmp(tm::ui::pages::kCpuOptions.options[19].name, "Proximity Trigger") == 0);
    CHECK_EQ(0, static_cast<int>(tm::ui::pages::kCpuOptions.options[19].def));
    CHECK(strcmp(tm::ui::pages::kGeneral.options[10].name, "Warm-Up Playlist") == 0);
    CHECK(strcmp(tm::ui::pages::kGeneral.options[11].name, "Tech Guide") == 0);

    // 5. Auto-Fade OSD suppression hides normal OSDs in Blind Flow while keeping kIdAutoFade
    //    and critical kIdSavestate error/refusal toasts visible.
    host::fakes::reset();
    tm::osd::setAutoFadeSuppress(true);
    tm::osd::post(0, tm::osd::kIdWavedash, tm::osd::kGreen, "Wavedash\n0f");
    CHECK_EQ(0, host::fakes::osdCount());
    tm::osd::post(0, tm::osd::kIdAutoFade, tm::osd::kGreen, "Fade Aids\nBlind Flow");
    CHECK_EQ(1, host::fakes::osdCount());
    tm::osd::post(0, tm::osd::kIdSavestate, tm::osd::kRed, "Save failed\nout of memory");
    CHECK_EQ(2, host::fakes::osdCount());
    tm::osd::setAutoFadeSuppress(false);
    tm::osd::post(0, tm::osd::kIdWavedash, tm::osd::kGreen, "Wavedash\n0f");
    CHECK_EQ(3, host::fakes::osdCount());
    host::fakes::reset();
}

TEST(lab_aids, proximity_shield_yield_jumpsquat_upair_and_hvh_hot_rim)
{
    // 1. Proximity Trigger MUST yield during GuardOn/Guard/GuardDamage/GuardOff so
    //    CPU Behavior: Shield never drops into 15f Guard_Off lag or burns cooldown.
    CHECK(threatCpuShouldYield(tm::game::kStatusGuardOn, false, false, 0, 0));
    CHECK(threatCpuShouldYield(tm::game::kStatusGuard, false, false, 0, 0));
    CHECK(threatCpuShouldYield(tm::game::kStatusGuardDamage, false, false, 0, 0));
    CHECK(threatCpuShouldYield(tm::game::kStatusGuardOff, false, false, 0, 0));
    CHECK(threatCpuShouldYield(tm::game::kStatusDead, false, false, 0, 0));
    CHECK(threatCpuShouldYield(tm::game::kStatusWait, false, true, 0, 0));
    CHECK(threatCpuShouldYield(tm::game::kStatusWait, false, false, 12, 0));
    CHECK(threatCpuShouldYield(tm::game::kStatusWait, false, false, 0, 6));
    CHECK(!threatCpuShouldYield(tm::game::kStatusWait, false, false, 0, 0));
    CHECK(!threatCpuShouldYield(tm::game::kStatusWalk, false, false, 0, 0));
    CHECK(!threatCpuShouldYield(tm::game::kStatusDash, false, false, 0, 0));

    // 2. Anti-Air Jump / Ledge Trap Jump follow-up waits for actual `air == true`
    //    across 3f, 5f, 6f, and 8f jumpsquats without ever firing a grounded Up-Smash.
    static const int kJumpSquats[4] = { 3, 5, 6, 8 };
    for (int qi = 0; qi < 4; qi++)
    {
        int jsFrames = kJumpSquats[qi];
        u8 followFrames = kThreatJumpFollowMaxFrames;
        u8 followAction = kTrigActAntiAir;
        float ox = 0.0f, oy = 0.0f;
        u32 btns = 0u;
        for (int f = 0; f < jsFrames; f++)
        {
            CHECK(followFrames > 0u);
            followFrames--;
            threatStepJumpFollowUp(followFrames, followAction, 1.0f, false, tm::game::kStatusJumpSquat,
                                   ox, oy, btns, 0x01u);
            CHECK_EQ(0u, btns);
            CHECK_NEAR(0.0f, oy, 1e-4f);
            CHECK_NEAR(0.45f, ox, 1e-4f);
            CHECK_EQ(static_cast<u8>(kTrigActAntiAir), followAction);
        }
        // First airborne frame fires rising Up-Air cleanly and clears follow state.
        CHECK(followFrames > 0u);
        followFrames--;
        threatStepJumpFollowUp(followFrames, followAction, 1.0f, true, tm::game::kStatusJump,
                               ox, oy, btns, 0x01u);
        CHECK_EQ(0x01u, btns);
        CHECK_NEAR(0.85f, oy, 1e-4f);
        CHECK_EQ(0u, followFrames);
        CHECK_EQ(static_cast<u8>(kTrigActNone), followAction);
    }

    // Blocked jump (never leaves ground / exits JumpSquat) aborts cleanly without grounded Up-Smash.
    {
        u8 followFrames = kThreatJumpFollowMaxFrames;
        u8 followAction = kTrigActCoverLedgeJump;
        float ox = 0.0f, oy = 0.0f;
        u32 btns = 0u;
        for (int f = 0; f < 6 && followFrames > 0u; f++)
        {
            followFrames--;
            threatStepJumpFollowUp(followFrames, followAction, -1.0f, false, tm::game::kStatusWait,
                                   ox, oy, btns, 0x01u);
            CHECK_EQ(0u, btns);
            CHECK_NEAR(0.0f, oy, 1e-4f);
        }
        CHECK_EQ(0u, followFrames);
        CHECK_EQ(static_cast<u8>(kTrigActNone), followAction);
    }

    // 3. Threat Range hot-rim opponent predicate works in Human vs Human (FFA / Local VS),
    //    Human vs CPU, and Team Battle (skipping same-team allies only when isTeams == true).
    CHECK(!threatIsOpponent(0, 0, true, false, -1, -1));  // self
    CHECK(!threatIsOpponent(0, 1, false, false, -1, -1)); // invalid/out-of-play
    CHECK(threatIsOpponent(0, 1, true, false, -1, -1));   // Human vs Human or Human vs CPU
    CHECK(!threatIsOpponent(0, 1, true, true, 0, 0));     // Teams: same-team ally excluded
    CHECK(threatIsOpponent(0, 2, true, true, 0, 1));      // Teams: enemy team included
}

}
