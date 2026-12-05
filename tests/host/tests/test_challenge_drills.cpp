// Challenge drill and Combo-Break Rush tests.
#include "extra/challenge_backends.h"
#include "extra/combo_break_rush_core.h"
#include "host/fixtures.h"
#include "host/test.h"
#include "shared/drill_session.h"
#include <stddef.h>
#include <string.h>

using namespace host::fix;

// ---- test_stage4c.cpp ----
namespace s4c_unit {
using namespace tm::extra;

namespace {


    ChallengeFrame makeFrame(s32 f, int ft, s16 st, u32 groups = 0, s16 mk = -1)
    {
        ChallengeFrame in;
        memset(&in, 0, sizeof(in));
        in.valid = 1;
        in.frame = f;
        in.ftKind = ft;
        in.status = st;
        in.motionKind = mk;
        in.groups = groups;
        in.lr = 1.0f;
        return in;
    }

    void addEv(ChallengeFrame& in, s16 prev, s16 st, s16 mk = -1)
    {
        in.events[in.eventCount].prev = prev;
        in.events[in.eventCount].status = st;
        in.events[in.eventCount].motionKind = mk;
        in.eventCount++;
    }
}

TEST(stage4c, cancel_sprint_spacies_shine_fox_falco_wolf)
{
    const u32 kJumpGrp = 1u << kCsGroupJumpGround;

    // Fox: 0x115 -> 0x11A (frame 4), same-frame JC -> 1f perfect, then 3f cancel, then miss.
    CancelSprintState fox;
    cancelSprintResetAll(fox);
    {
        ChallengeFrame in = makeFrame(10, kCsFtFox, tm::game::kStatusSpecialLw);
        addEv(in, 0x00, tm::game::kStatusSpecialLw);
        CHECK(!cancelSprintStep(fox, in));
        CHECK_EQ(1, fox.out.active);

        in = makeFrame(13, kCsFtFox, tm::game::kStatusJumpSquat, kJumpGrp);
        addEv(in, tm::game::kStatusSpecialLw, kCsStSpacieShineLoop);
        addEv(in, kCsStSpacieShineLoop, tm::game::kStatusJumpSquat);
        CHECK(cancelSprintStep(fox, in));
        CHECK_EQ(1u, fox.out.attempts);
        CHECK_EQ(1u, fox.out.totalCancels);
        CHECK_EQ(1u, fox.out.perfectCount);
        CHECK_EQ(1u, fox.out.bestFrames);
        CHECK_EQ(1u, fox.out.lastFrames);
        CHECK_EQ(1u, fox.out.streak);

        // 2nd shine: 0x11A opens at 23, JC at 25 -> 3f.
        in = makeFrame(20, kCsFtFox, tm::game::kStatusSpecialLw);
        addEv(in, 0x00, tm::game::kStatusSpecialLw);
        cancelSprintStep(fox, in);
        in = makeFrame(23, kCsFtFox, kCsStSpacieShineLoop, kJumpGrp);
        addEv(in, tm::game::kStatusSpecialLw, kCsStSpacieShineLoop);
        cancelSprintStep(fox, in);
        cancelSprintStep(fox, makeFrame(24, kCsFtFox, kCsStSpacieShineLoop, kJumpGrp));
        in = makeFrame(25, kCsFtFox, tm::game::kStatusJumpSquat, kJumpGrp);
        addEv(in, kCsStSpacieShineLoop, tm::game::kStatusJumpSquat);
        CHECK(cancelSprintStep(fox, in));
        CHECK_EQ(2u, fox.out.totalCancels);
        CHECK_EQ(1u, fox.out.perfectCount);
        CHECK_EQ(3u, fox.out.lastFrames);
        CHECK_EQ(2u, fox.out.streak);
        CHECK_NEAR(2.0f, cancelSprintAvgFrames(fox), 0.001f);

        // 3rd shine: dropped into 0x11C without JC -> miss.
        in = makeFrame(30, kCsFtFox, tm::game::kStatusSpecialLw);
        addEv(in, 0x00, tm::game::kStatusSpecialLw);
        cancelSprintStep(fox, in);
        in = makeFrame(33, kCsFtFox, kCsStSpacieShineEnd);
        addEv(in, kCsStSpacieShineLoop, kCsStSpacieShineEnd);
        CHECK(cancelSprintStep(fox, in));
        CHECK_EQ(3u, fox.out.attempts);
        CHECK_EQ(2u, fox.out.totalCancels);
        CHECK_EQ(0u, fox.out.streak);
        CHECK_EQ(2u, fox.out.bestStreak);
        CHECK_EQ(66u, cancelSprintRatePct(fox));
    }

    // Falco: stays in 0x115 (FitFalco.pac 0x2842c), jump group opens at frame 4.
    CancelSprintState falco;
    cancelSprintResetAll(falco);
    {
        ChallengeFrame in = makeFrame(50, kCsFtFalco, tm::game::kStatusSpecialLw, 0);
        addEv(in, 0x00, tm::game::kStatusSpecialLw);
        cancelSprintStep(falco, in);
        cancelSprintStep(falco, makeFrame(51, kCsFtFalco, tm::game::kStatusSpecialLw, 0));
        cancelSprintStep(falco, makeFrame(52, kCsFtFalco, tm::game::kStatusSpecialLw, 0));
        cancelSprintStep(falco, makeFrame(53, kCsFtFalco, tm::game::kStatusSpecialLw, kJumpGrp));
        in = makeFrame(54, kCsFtFalco, tm::game::kStatusJumpSquat, kJumpGrp);
        addEv(in, tm::game::kStatusSpecialLw, tm::game::kStatusJumpSquat);
        CHECK(cancelSprintStep(falco, in));
        CHECK_EQ(1u, falco.out.totalCancels);
        CHECK_EQ(2u, falco.out.lastFrames);
        CHECK_EQ(kCancelKindShine, falco.out.lastKind);
    }

    // Wolf: 0x115 -> 0x11A -> JumpAerial.
    CancelSprintState wolf;
    cancelSprintResetAll(wolf);
    {
        ChallengeFrame in = makeFrame(70, kCsFtWolf, tm::game::kStatusSpecialLw);
        addEv(in, 0x0E, tm::game::kStatusSpecialLw);
        cancelSprintStep(wolf, in);
        in = makeFrame(73, kCsFtWolf, tm::game::kStatusJumpAerial, 1u << kCsGroupJumpAir);
        addEv(in, tm::game::kStatusSpecialLw, kCsStSpacieShineLoop);
        addEv(in, kCsStSpacieShineLoop, tm::game::kStatusJumpAerial);
        CHECK(cancelSprintStep(wolf, in));
        CHECK_EQ(1u, wolf.out.perfectCount);
        CHECK_EQ(1u, wolf.out.lastFrames);
    }
}

TEST(stage4c, cancel_sprint_pk_magnet_mewtwo_hover_lucario_asc)
{
    const u32 kJumpGrp = 1u << kCsGroupJumpGround;

    // Ness Magnet: 0x115 -> 0x11E -> 0x0A.
    CancelSprintState ness;
    cancelSprintResetAll(ness);
    {
        ChallengeFrame in = makeFrame(10, kCsFtNess, tm::game::kStatusSpecialLw);
        addEv(in, 0x00, tm::game::kStatusSpecialLw);
        cancelSprintStep(ness, in);
        in = makeFrame(14, kCsFtNess, kCsStNessMagnetHold, 0);
        addEv(in, tm::game::kStatusSpecialLw, kCsStNessMagnetHold);
        cancelSprintStep(ness, in);
        cancelSprintStep(ness, makeFrame(16, kCsFtNess, kCsStNessMagnetHold, kJumpGrp));
        in = makeFrame(16, kCsFtNess, tm::game::kStatusJumpSquat, kJumpGrp);
        addEv(in, kCsStNessMagnetHold, tm::game::kStatusJumpSquat);
        CHECK(cancelSprintStep(ness, in));
        CHECK_EQ(kCancelKindMagnet, ness.out.lastKind);
        CHECK_EQ(1u, ness.out.perfectCount);
    }

    // Lucas Magnet: 0x115 -> 0x11F -> 0x121 (FitLucas.pac 0x281d4) -> 0x0A.
    CancelSprintState lucas;
    cancelSprintResetAll(lucas);
    {
        ChallengeFrame in = makeFrame(20, kCsFtLucas, tm::game::kStatusSpecialLw);
        addEv(in, 0x00, tm::game::kStatusSpecialLw);
        cancelSprintStep(lucas, in);
        in = makeFrame(24, kCsFtLucas, kCsStLucasMagnetHold, 0);
        addEv(in, tm::game::kStatusSpecialLw, kCsStLucasMagnetHold);
        cancelSprintStep(lucas, in);
        in = makeFrame(28, kCsFtLucas, kCsStLucasMagnetEnd, 0);
        addEv(in, kCsStLucasMagnetHold, kCsStLucasMagnetEnd);
        cancelSprintStep(lucas, in);
        cancelSprintStep(lucas, makeFrame(29, kCsFtLucas, kCsStLucasMagnetEnd, kJumpGrp));
        in = makeFrame(30, kCsFtLucas, tm::game::kStatusJumpSquat, kJumpGrp);
        addEv(in, kCsStLucasMagnetEnd, tm::game::kStatusJumpSquat);
        CHECK(cancelSprintStep(lucas, in));
        CHECK_EQ(kCancelKindMagnet, lucas.out.lastKind);
        CHECK_EQ(1u, lucas.out.totalCancels);
        CHECK_EQ(2u, lucas.out.lastFrames);
    }

    // Mewtwo Hover Cancel: 0x120 + AttackAirN (0x62) -> Landing (0x16).
    CancelSprintState m2;
    cancelSprintResetAll(m2);
    {
        ChallengeFrame in = makeFrame(40, kCsFtMewtwo, kCsStMewtwoHover, 0, -1);
        addEv(in, 0x0B, kCsStMewtwoHover);
        cancelSprintStep(m2, in);
        cancelSprintStep(m2, makeFrame(42, kCsFtMewtwo, kCsStMewtwoHover, 0, kCsMotAttackAirN));
        in = makeFrame(44, kCsFtMewtwo, tm::game::kStatusLanding, 0, 0x16);
        addEv(in, kCsStMewtwoHover, tm::game::kStatusLanding, kCsMotAttackAirN);
        CHECK(cancelSprintStep(m2, in));
        CHECK_EQ(kCancelKindHover, m2.out.lastKind);
        CHECK_EQ(1u, m2.out.totalCancels);
        CHECK_EQ(3u, m2.out.lastFrames);
    }

    // Lucario ASC: 0x117 -> 0x11E (shield, 1f), 0x117 -> 0x1F (roll, 2f), 0x117 -> 0x119 (miss).
    CancelSprintState luc;
    cancelSprintResetAll(luc);
    {
        ChallengeFrame in = makeFrame(60, kCsFtLucario, kCsStLucarioCharge);
        addEv(in, tm::game::kStatusSpecialN, kCsStLucarioCharge);
        cancelSprintStep(luc, in);
        in = makeFrame(60, kCsFtLucario, kCsStLucarioAscCancel);
        addEv(in, kCsStLucarioCharge, kCsStLucarioAscCancel);
        CHECK(cancelSprintStep(luc, in));
        CHECK_EQ(kCancelKindAsc, luc.out.lastKind);
        CHECK_EQ(1u, luc.out.perfectCount);
        CHECK_EQ(1u, luc.out.streak);

        in = makeFrame(70, kCsFtLucario, kCsStLucarioCharge);
        addEv(in, tm::game::kStatusSpecialN, kCsStLucarioCharge);
        cancelSprintStep(luc, in);
        in = makeFrame(71, kCsFtLucario, tm::game::kStatusEscapeF);
        addEv(in, kCsStLucarioCharge, tm::game::kStatusEscapeF);
        CHECK(cancelSprintStep(luc, in));
        CHECK_EQ(2u, luc.out.totalCancels);
        CHECK_EQ(2u, luc.out.lastFrames);
        CHECK_EQ(2u, luc.out.streak);

        in = makeFrame(80, kCsFtLucario, kCsStLucarioCharge);
        addEv(in, tm::game::kStatusSpecialN, kCsStLucarioCharge);
        cancelSprintStep(luc, in);
        in = makeFrame(85, kCsFtLucario, kCsStLucarioShoot);
        addEv(in, kCsStLucarioCharge, kCsStLucarioShoot);
        CHECK(cancelSprintStep(luc, in));
        CHECK_EQ(3u, luc.out.attempts);
        CHECK_EQ(2u, luc.out.totalCancels);
        CHECK_EQ(0u, luc.out.streak);
        CHECK_EQ(2u, luc.out.bestStreak);
    }
}

TEST(stage4c, flow_course_dynamic_battlefield_and_fd_completion)
{
    StageGeometry bf = makeBfGeom();
    FlowCourseState st;
    flowCourseResetAll(st);
    flowCourseSetGeometry(st, bf);
    CHECK_EQ(1, st.layoutValid);
    CHECK_EQ(1, st.out.hasPlatformGate);
    CHECK_NEAR(27.2f, st.gates[kFlowGateWaveland].y, 0.01f);

    // Gate 0: Dash-dance turnaround near center.
    ChallengeFrame in = makeFrame(10, kCsFtFox, tm::game::kStatusDash);
    in.x = 0.0f;
    in.vx = 1.8f;
    in.lr = 1.0f;
    CHECK(!flowCourseStep(st, in));
    in = makeFrame(14, kCsFtFox, tm::game::kStatusTurnDash);
    in.x = 5.0f;
    in.vx = -1.2f;
    in.lr = -1.0f;
    addEv(in, tm::game::kStatusDash, tm::game::kStatusTurnDash);
    CHECK(flowCourseStep(st, in));
    CHECK_EQ(1, st.out.activeGate);
    CHECK_EQ(1, st.out.running);
    CHECK_NEAR(27.2f, st.out.gateY, 0.01f);

    // Gate 1: Platform waveland on right platform (x=35, y=27.2).
    in = makeFrame(26, kCsFtFox, tm::game::kStatusEscapeAir);
    in.x = 35.0f;
    in.y = 29.0f;
    in.airborne = 1;
    addEv(in, 0x0B, tm::game::kStatusEscapeAir);
    CHECK(!flowCourseStep(st, in));
    in = makeFrame(28, kCsFtFox, tm::game::kStatusLandingFallSpecial);
    in.x = 36.0f;
    in.y = 27.2f;
    addEv(in, tm::game::kStatusEscapeAir, tm::game::kStatusLandingFallSpecial);
    CHECK(flowCourseStep(st, in));
    CHECK_EQ(2, st.out.activeGate);
    CHECK_EQ(14u, st.out.splitFrames[kFlowGateWaveland]);

    // Gate 2: RAR takeoff moving right (facing left, lr = -1, vx = +1.7).
    in = makeFrame(35, kCsFtFox, tm::game::kStatusRun);
    in.x = 10.0f;
    in.vx = 2.0f;
    in.lr = 1.0f;
    flowCourseStep(st, in);
    in = makeFrame(36, kCsFtFox, tm::game::kStatusTurnRun);
    in.x = 12.0f;
    in.vx = 1.8f;
    in.lr = -1.0f;
    addEv(in, tm::game::kStatusRun, tm::game::kStatusTurnRun);
    flowCourseStep(st, in);
    in = makeFrame(37, kCsFtFox, tm::game::kStatusJumpSquat);
    in.x = 13.0f;
    in.vx = 1.7f;
    in.lr = -1.0f;
    addEv(in, tm::game::kStatusTurnRun, tm::game::kStatusJumpSquat);
    flowCourseStep(st, in);
    in = makeFrame(40, kCsFtFox, tm::game::kStatusJump);
    in.x = 14.0f;
    in.y = 2.0f;
    in.vx = 1.7f;
    in.lr = -1.0f;
    in.airborne = 1;
    addEv(in, tm::game::kStatusJumpSquat, tm::game::kStatusJump);
    CHECK(flowCourseStep(st, in));
    CHECK_EQ(3, st.out.activeGate);
    CHECK(st.gates[kFlowGateEdgeBurst].maxX >= bf.floor.rightX);

    // Gate 3: Opposite-edge horizontal burst near right edge.
    in = makeFrame(55, kCsFtFox, tm::game::kStatusDash);
    in.x = 60.0f;
    in.vx = 2.1f;
    CHECK(flowCourseStep(st, in));
    CHECK_EQ(1, st.courseCompletedThisFrame);
    CHECK_EQ(1u, st.out.coursesCompleted);
    CHECK_EQ(42u, st.out.bestCourseFrames);
    CHECK_EQ(1u, st.out.flowStreak);
    CHECK_EQ(0, st.out.activeGate);

    // Final Destination: flat stage fallback (floor wavedash instead of platform).
    StageGeometry fd = makeFdGeom();
    FlowCourseState fdSt;
    flowCourseResetAll(fdSt);
    flowCourseSetGeometry(fdSt, fd);
    CHECK_EQ(1, fdSt.layoutValid);
    CHECK_EQ(0, fdSt.out.hasPlatformGate);
    CHECK_NEAR(0.0f, fdSt.gates[kFlowGateWaveland].y, 0.01f);

    // Hitstun mid-course resets transient progress and breaks streak.
    in = makeFrame(100, kCsFtFox, tm::game::kStatusTurnDash);
    addEv(in, tm::game::kStatusDash, tm::game::kStatusTurnDash);
    CHECK(flowCourseStep(st, in));
    CHECK_EQ(1, st.out.activeGate);
    in = makeFrame(105, kCsFtFox, 0x44);
    in.hitstun = 12;
    flowCourseStep(st, in);
    CHECK_EQ(0, st.out.activeGate);
    CHECK_EQ(0u, st.out.flowStreak);
    CHECK_EQ(1u, st.out.bestFlowStreak);
}

TEST(stage4c, reaction_lab_cues_exact_median_mean_and_ring_wrap)
{
    u16 ring[kReactionRingCap];
    ReactionTechchaseState st;
    reactionTechchaseResetAll(st, ring, kReactionRingCap);

    ChallengeFrame frames[2];
    frames[0] = makeFrame(10, kCsFtFox, 0x00);
    frames[0].entryId = 0;
    frames[0].actionable = 1;
    frames[1] = makeFrame(10, kCsFtFox, tm::game::kStatusPassiveFb);
    frames[1].entryId = 1;
    frames[1].lr = 1.0f;
    addEv(frames[1], tm::game::kStatusDamageFall, tm::game::kStatusPassiveFb, kRtMotPassiveStandF);

    reactionTechchaseStep(st, frames, 2, 0);
    CHECK_EQ(1, st.out.rlCueActive);
    CHECK_EQ(kCueTechRollRight, st.cueKind);

    frames[0] = makeFrame(24, kCsFtFox, tm::game::kStatusDash);
    frames[0].entryId = 0;
    frames[0].actionable = 1;
    addEv(frames[0], 0x00, tm::game::kStatusDash);
    frames[1] = makeFrame(24, kCsFtFox, 0x00);
    frames[1].entryId = 1;

    reactionTechchaseStep(st, frames, 2, 0);
    CHECK_EQ(1, st.sampledThisFrame);
    CHECK_EQ(1u, st.out.rlCount);
    CHECK_EQ(14u, st.out.rlMinFrames);
    CHECK_EQ(14u, st.out.rlMaxFrames);
    CHECK_NEAR(14.0f, st.out.rlMeanFrames, 0.001f);
    CHECK_NEAR(14.0f, st.out.rlMedianFrames, 0.001f);
    CHECK_EQ(kCueTechRollRight, st.out.rlLastCueKind);

    // {14, 20, 12, 30} -> min=12, max=30, mean=19.0, even median=17.0.
    reactionLabPushSample(st, 20, kCueTechNeutral);
    reactionLabPushSample(st, 12, kCueLedgeOption);
    reactionLabPushSample(st, 30, kCueGetupAttack);
    CHECK_EQ(4u, st.out.rlCount);
    CHECK_EQ(4u, st.out.rlRingCount);
    CHECK_EQ(12u, st.out.rlMinFrames);
    CHECK_EQ(30u, st.out.rlMaxFrames);
    CHECK_NEAR(19.0f, st.out.rlMeanFrames, 0.001f);
    CHECK_NEAR(17.0f, st.out.rlMedianFrames, 0.001f);

    // 5th sample -> {12, 14, 16, 20, 30}: odd median = 16.0.
    reactionLabPushSample(st, 16, kCueAttackStartup);
    CHECK_EQ(5u, st.out.rlCount);
    CHECK_NEAR(16.0f, st.out.rlMedianFrames, 0.001f);

    // Ring wrap-around past 64 samples.
    for (int i = 0; i < kReactionRingCap; i++)
    {
        reactionLabPushSample(st, 15, kCueTechNeutral);
    }
    CHECK_EQ(static_cast<u32>(5 + kReactionRingCap), st.out.rlCount);
    CHECK_EQ(static_cast<u32>(kReactionRingCap), st.out.rlRingCount);
    CHECK_EQ(15u, st.out.rlMinFrames);
    CHECK_EQ(15u, st.out.rlMaxFrames);
    CHECK_NEAR(15.0f, st.out.rlMeanFrames, 0.001f);
    CHECK_NEAR(15.0f, st.out.rlMedianFrames, 0.001f);
}

TEST(stage4c, universal_techchase_escape_perfect_delayed_and_caught)
{
    u16 ring[kReactionRingCap];
    ReactionTechchaseState st;
    reactionTechchaseResetAll(st, ring, kReactionRingCap);

    ChallengeFrame f;

    // 1. Throw -> Passive_Fb -> 0f frame-perfect Spotdodge escape.
    f = makeFrame(10, kCsFtFox, tm::game::kStatusCaptureThrown);
    addEv(f, tm::game::kStatusCaptureWait, tm::game::kStatusCaptureThrown);
    reactionTechchaseStep(st, &f, 1, 0);
    CHECK_EQ(kTcPhaseVulnerable, st.out.tcPhase);

    f = makeFrame(25, kCsFtFox, tm::game::kStatusPassiveFb);
    reactionTechchaseStep(st, &f, 1, 0);

    f = makeFrame(30, kCsFtFox, tm::game::kStatusEscape);
    f.actionable = 1;
    addEv(f, tm::game::kStatusPassiveFb, tm::game::kStatusEscape);
    reactionTechchaseStep(st, &f, 1, 0);
    CHECK_EQ(1, st.tcCompletedThisFrame);
    CHECK_EQ(1u, st.out.tcEscapes);
    CHECK_EQ(1u, st.out.tcPerfectEscapes);
    CHECK_EQ(kTcToolSpotdodge, st.out.tcLastTool);
    CHECK_EQ(0u, st.out.tcLastTightness);
    CHECK_EQ(1u, st.out.tcStreak);

    // 2. Capture_Cut -> 3f delayed Jump escape.
    f = makeFrame(50, kCsFtFox, tm::game::kStatusCaptureCut);
    addEv(f, tm::game::kStatusCaptureWait, tm::game::kStatusCaptureCut);
    reactionTechchaseStep(st, &f, 1, 0);

    f = makeFrame(55, kCsFtFox, 0x00);
    f.actionable = 1;
    reactionTechchaseStep(st, &f, 1, 0);
    CHECK_EQ(kTcPhaseActionableWait, st.out.tcPhase);

    f = makeFrame(58, kCsFtFox, tm::game::kStatusJumpSquat);
    f.actionable = 1;
    addEv(f, 0x00, tm::game::kStatusJumpSquat);
    reactionTechchaseStep(st, &f, 1, 0);
    CHECK_EQ(2u, st.out.tcEscapes);
    CHECK_EQ(1u, st.out.tcPerfectEscapes);
    CHECK_EQ(kTcToolJump, st.out.tcLastTool);
    CHECK_EQ(3u, st.out.tcLastTightness);
    CHECK_EQ(0u, st.out.tcBestTightness);
    CHECK_EQ(2u, st.out.tcStreak);

    // 3. Knockdown -> actionable -> re-grabbed before escaping -> caughtCount++.
    f = makeFrame(70, kCsFtFox, tm::game::kStatusDown);
    reactionTechchaseStep(st, &f, 1, 0);
    f = makeFrame(75, kCsFtFox, 0x00);
    f.actionable = 1;
    reactionTechchaseStep(st, &f, 1, 0);
    f = makeFrame(77, kCsFtFox, tm::game::kStatusCapturePulled);
    addEv(f, 0x00, tm::game::kStatusCapturePulled);
    reactionTechchaseStep(st, &f, 1, 0);
    CHECK_EQ(1u, st.out.tcCaughtCount);
    CHECK_EQ(0u, st.out.tcStreak);
    CHECK_EQ(2u, st.out.tcBestStreak);
}

TEST(stage4c, recovery_sweetspot_and_floorhug_challenge)
{
    StageGeometry fd = makeFdGeom();
    RecoveryFloorhugState rf;
    recoveryFloorhugResetAll(rf);

    // 1. Clean sweetspot from below right ledge.
    ChallengeFrame ri = makeFrame(10, kCsFtFox, 0x114);
    ri.airborne = 1;
    ri.x = 100.0f;
    ri.y = -20.0f;
    CHECK(!recoverySweetspotStep(rf, fd, ri));
    CHECK_EQ(1, rf.offstageActive);

    ri.frame = 18;
    ri.x = 88.0f;
    ri.y = -2.0f;
    CHECK(!recoverySweetspotStep(rf, fd, ri));

    // Cliff_Catch_Move (0x73) and Cliff_Catch (0x74) precede Ledge.asm's
    // LA-Basic[79]/XLU update on Cliff_Wait (0x75) and must not grade early.
    ri = makeFrame(19, kCsFtFox, tm::game::kStatusCliffCatch);
    ri.x = 85.0f;
    ri.y = -1.0f;
    addEv(ri, 0x114, tm::game::kStatusCliffCatch);
    CHECK(!recoverySweetspotStep(rf, fd, ri));

    ri = makeFrame(20, kCsFtFox, tm::game::kStatusCliffWait);
    ri.ledgeGrabs = 1;
    ri.xluFrames = 31;
    ri.x = 85.0f;
    ri.y = -1.0f;
    addEv(ri, tm::game::kStatusCliffCatch, tm::game::kStatusCliffWait);
    CHECK(recoverySweetspotStep(rf, fd, ri));
    CHECK_EQ(kRecGradeSweetspot, rf.out.recLastGrade);
    CHECK_EQ(1u, rf.out.recSweetspots);
    CHECK_EQ(1u, rf.out.recStreak);
    CHECK_EQ(1, rf.out.recLastGrabs);
    CHECK_EQ(31, rf.out.recLastXlu);

    // 2. High overshoot (peaked y=18 near ledge, then landed onstage).
    ri = makeFrame(40, kCsFtFox, 0x114);
    ri.airborne = 1;
    ri.x = -100.0f;
    ri.y = -10.0f;
    recoverySweetspotStep(rf, fd, ri);
    ri.frame = 46;
    ri.x = -84.0f;
    ri.y = 18.0f;
    recoverySweetspotStep(rf, fd, ri);
    ri = makeFrame(52, kCsFtFox, 0x19);
    ri.x = -70.0f;
    ri.y = 0.0f;
    CHECK(recoverySweetspotStep(rf, fd, ri));
    CHECK_EQ(kRecGradeHighOvershoot, rf.out.recLastGrade);
    CHECK_EQ(1u, rf.out.recHighCount);
    CHECK_EQ(0u, rf.out.recStreak);

    // 3. P+ 5-ledge-grab limit exceeded (LA-Basic[79] = 6, xlu = 0).
    ri = makeFrame(70, kCsFtFox, 0x0E);
    ri.airborne = 1;
    ri.x = 95.0f;
    ri.y = -10.0f;
    recoverySweetspotStep(rf, fd, ri);
    ri = makeFrame(75, kCsFtFox, tm::game::kStatusCliffWait);
    ri.ledgeGrabs = 6;
    ri.xluFrames = 0;
    ri.x = 85.0f;
    ri.y = -1.0f;
    CHECK(recoverySweetspotStep(rf, fd, ri));
    CHECK_EQ(kRecGradeNoInvulnLimit, rf.out.recLastGrade);
    CHECK_EQ(1u, rf.out.recNoInvulnCount);

    // 4. SD (Dead 0xBD).
    ri = makeFrame(90, kCsFtFox, 0x0E);
    ri.airborne = 1;
    ri.x = 120.0f;
    ri.y = -90.0f;
    recoverySweetspotStep(rf, fd, ri);
    ri = makeFrame(96, kCsFtFox, tm::game::kStatusDead);
    ri.outOfPlay = 1;
    ri.x = 125.0f;
    ri.y = -145.0f;
    CHECK(recoverySweetspotStep(rf, fd, ri));
    CHECK_EQ(kRecGradeSd, rf.out.recLastGrade);
    CHECK_EQ(1u, rf.out.recSdCount);

    // Floorhug / ASDI-Down Challenge composing with FloorhugState.
    FloorhugState fh;
    floorhugReset(fh);
    FloorhugFrameInput fi;
    memset(&fi, 0, sizeof(fi));
    fi.frame = 100;
    fi.status = tm::game::kStatusDamageAir;
    fi.hitlag = 1;
    fi.hitstun = 14;
    fi.hitReceived = 1;
    fi.attackerSlot = 1;
    fi.cStickY = -1.0f;
    fi.landingFrame = 4.0f;
    fi.eventCount = 1;
    fi.events[0].prev = tm::game::kStatusWait;
    fi.events[0].status = tm::game::kStatusDamageAir;
    floorhugStep(fh, fi);
    floorhugChallengeObserve(rf, fh);

    memset(&fi, 0, sizeof(fi));
    fi.frame = 101;
    fi.status = tm::game::kStatusLanding;
    fi.prevHitlag = 1;
    fi.hitstun = 14;
    fi.prevHitstun = 14;
    fi.cStickY = -1.0f;
    fi.landingFrame = 4.0f;
    fi.eventCount = 1;
    fi.events[0].prev = tm::game::kStatusDamageAir;
    fi.events[0].status = tm::game::kStatusLanding;
    floorhugStep(fh, fi);
    CHECK(floorhugChallengeObserve(rf, fh));
    CHECK_EQ(1u, rf.out.fhReps);
    CHECK_EQ(1u, rf.out.fhSuccesses);
    CHECK_EQ(9, rf.lastHitstunSaved);
    CHECK_EQ(9u, rf.totalHitstunSaved);
    CHECK_EQ(1u, rf.out.fhStreak);
    CHECK_EQ(1, rf.lastAsdiFromCStick);
}

TEST(stage4c, snake_infinite_recovery_c4_and_grenade_loops)
{
    StageGeometry fd = makeFdGeom();
    SnakeRecoveryState st;
    snakeRecoveryResetAll(st);

    ChallengeFrame in = makeFrame(10, kSnkFtSnake, kSnkStCypherStart);
    in.airborne = 1;
    in.cypherLockout = 1;
    in.cypherStacks = 1.0f;
    in.damage = 20.0f;
    in.x = 115.0f;
    in.y = -40.0f;
    addEv(in, 0x0E, kSnkStCypherStart);
    CHECK(!snakeRecoveryStep(st, fd, in));
    CHECK_EQ(1, st.out.offstage);
    CHECK_EQ(1u, st.out.totalCyphers);
    CHECK_EQ(1, st.out.cypherStacks);
    CHECK_EQ(1, st.out.cypherLockout);

    // Air C4 drop (0x11D) then Detonate (0x119).
    in = makeFrame(30, kSnkFtSnake, kSnkStC4AirDrop);
    in.airborne = 1;
    in.cypherLockout = 1;
    in.cypherStacks = 1.0f;
    in.damage = 20.0f;
    in.x = 120.0f;
    in.y = -25.0f;
    addEv(in, kSnkStCypherCut, kSnkStC4AirDrop);
    snakeRecoveryStep(st, fd, in);

    in = makeFrame(45, kSnkFtSnake, kSnkStC4Detonate);
    in.airborne = 1;
    in.cypherLockout = 1;
    in.cypherStacks = 1.0f;
    in.damage = 20.0f;
    in.x = 120.0f;
    in.y = -35.0f;
    addEv(in, 0x0E, kSnkStC4Detonate);
    snakeRecoveryStep(st, fd, in);

    // Frame 73: C4 self-hit (+15% dmg, clears LA-Bit[61]).
    in = makeFrame(73, kSnkFtSnake, tm::game::kStatusDamageFly);
    in.hitstun = 18;
    in.airborne = 1;
    in.cypherLockout = 0;
    in.cypherStacks = 1.0f;
    in.damage = 35.0f;
    in.x = 122.0f;
    in.y = -60.0f;
    addEv(in, kSnkStC4Detonate, tm::game::kStatusDamageFly);
    CHECK(snakeRecoveryStep(st, fd, in));
    CHECK_EQ(1u, st.out.refreshCount);
    CHECK_EQ(1u, st.out.loopChain);
    CHECK_EQ(kSnakeSelfHitC4, st.out.lastSelfHitKind);
    CHECK_NEAR(15.0f, st.out.lastSelfHitDamage, 0.01f);

    // 2nd Cypher climbs from y=-60 to y=-5 -> altitudeRecovered = 55.0, stacks = 2.
    in = makeFrame(95, kSnkFtSnake, kSnkStCypherStart);
    in.airborne = 1;
    in.cypherLockout = 1;
    in.cypherStacks = 2.0f;
    in.damage = 35.0f;
    in.x = 105.0f;
    in.y = -5.0f;
    addEv(in, 0x49, kSnkStCypherStart);
    snakeRecoveryStep(st, fd, in);
    CHECK_EQ(2u, st.out.totalCyphers);
    CHECK_EQ(2, st.out.cypherStacks);
    CHECK_NEAR(55.0f, st.out.altitudeRecovered, 0.01f);

    // Grenade pull + 12% self-hit -> 2nd loop in chain!
    in = makeFrame(110, kSnkFtSnake, tm::game::kStatusSpecialN);
    in.airborne = 1;
    in.cypherLockout = 1;
    in.cypherStacks = 2.0f;
    in.damage = 35.0f;
    in.x = 102.0f;
    in.y = -20.0f;
    addEv(in, 0x0E, tm::game::kStatusSpecialN);
    snakeRecoveryStep(st, fd, in);

    in = makeFrame(140, kSnkFtSnake, tm::game::kStatusDamageFly);
    in.hitstun = 16;
    in.airborne = 1;
    in.cypherLockout = 0;
    in.cypherStacks = 2.0f;
    in.damage = 47.0f;
    in.x = 102.0f;
    in.y = -20.0f;
    addEv(in, 0x0E, tm::game::kStatusDamageFly);
    CHECK(snakeRecoveryStep(st, fd, in));
    CHECK_EQ(2u, st.out.refreshCount);
    CHECK_EQ(2u, st.out.loopChain);
    CHECK_EQ(2u, st.out.bestLoopChain);
    CHECK_EQ(kSnakeSelfHitGrenade, st.out.lastSelfHitKind);
    CHECK_NEAR(27.0f, st.out.totalSelfDamage, 0.01f);

    // Opponent-dealt hit must NOT increment self-hit refreshCount.
    in.frame = 155;
    in.damage = 59.0f;
    in.opponentDealtHit = 1;
    CHECK(!snakeRecoveryStep(st, fd, in));
    CHECK_EQ(2u, st.out.refreshCount);

    // Grab ledge -> completes recovery chain, resets transient loopChain.
    in = makeFrame(170, kSnkFtSnake, 0x74);
    in.airborne = 1;
    in.damage = 59.0f;
    in.x = 85.0f;
    in.y = 0.0f;
    addEv(in, kSnkStCypherHang, 0x74);
    snakeRecoveryStep(st, fd, in);
    CHECK_EQ(1u, st.out.completedRecoveries);
    CHECK_EQ(0u, st.out.loopChain);
    CHECK_EQ(2u, st.out.bestLoopChain);
    CHECK_EQ(6, snkClampStacks(7.0f));
    CHECK_EQ(0, snkClampStacks(-1.0f));
}

TEST(stage4c, debug_block_layout_and_multi_slot_independence)
{
    CHECK_EQ(0x544D3458u, static_cast<u32>(kChallengeDebugMagic));
    CHECK_EQ(200u, static_cast<u32>(sizeof(ChallengeDebugSlot)));
    CHECK_EQ(816u, static_cast<u32>(sizeof(ChallengeDebugBlock)));
    CHECK_EQ(0u, static_cast<u32>(offsetof(ChallengeDebugSlot, used)));
    CHECK_EQ(8u, static_cast<u32>(offsetof(ChallengeDebugSlot, cs)));
    CHECK_EQ(36u, static_cast<u32>(offsetof(ChallengeDebugSlot, fc)));
    CHECK_EQ(72u, static_cast<u32>(offsetof(ChallengeDebugSlot, rt)));
    CHECK_EQ(120u, static_cast<u32>(offsetof(ChallengeDebugSlot, rf)));
    CHECK_EQ(168u, static_cast<u32>(offsetof(ChallengeDebugSlot, snk)));

    // Exercise 4 independent fighter slots concurrently (no 2-fighter assumption).
    CancelSprintState slots[4];
    for (int i = 0; i < 4; i++)
    {
        cancelSprintResetAll(slots[i]);
    }
    const int kinds[4] = {kCsFtFox, kCsFtFalco, kCsFtLucario, kCsFtWolf};
    for (int i = 0; i < 4; i++)
    {
        ChallengeFrame in = makeFrame(10, kinds[i], (i == 2) ? kCsStLucarioCharge : tm::game::kStatusSpecialLw);
        addEv(in, 0x00, in.status);
        cancelSprintStep(slots[i], in);
    }
    {
        ChallengeFrame in = makeFrame(10, kCsFtLucario, kCsStLucarioAscCancel);
        addEv(in, kCsStLucarioCharge, kCsStLucarioAscCancel);
        CHECK(cancelSprintStep(slots[2], in));
        in = makeFrame(13, kCsFtWolf, tm::game::kStatusJumpSquat, 1u << kCsGroupJumpGround);
        addEv(in, tm::game::kStatusSpecialLw, kCsStSpacieShineLoop);
        addEv(in, kCsStSpacieShineLoop, tm::game::kStatusJumpSquat);
        CHECK(cancelSprintStep(slots[3], in));
    }
    CHECK_EQ(0u, slots[0].out.totalCancels);
    CHECK_EQ(0u, slots[1].out.totalCancels);
    CHECK_EQ(1u, slots[2].out.totalCancels);
    CHECK_EQ(1u, slots[3].out.totalCancels);
}

TEST(stage4c, regressions_cancel_sprint_falco_upb_and_reflect_hitlag)
{
    const u32 kJumpGrp = 1u << kCsGroupJumpGround;

    // 1a. Falco Fire Bird End shares action 0x118 with Shine Reflect Hit:
    // 0x114 -> 0x117 -> 0x118 -> 0x10 must NEVER start or miss a Shine attempt.
    CancelSprintState falco;
    cancelSprintResetAll(falco);
    {
        ChallengeFrame in = makeFrame(10, kCsFtFalco, 0x114);
        addEv(in, 0x0E, 0x114);
        CHECK(!cancelSprintStep(falco, in));
        in = makeFrame(25, kCsFtFalco, 0x117);
        addEv(in, 0x114, 0x117);
        CHECK(!cancelSprintStep(falco, in));
        in = makeFrame(40, kCsFtFalco, kCsStFalcoShineHit);
        addEv(in, 0x117, kCsStFalcoShineHit);
        CHECK(!cancelSprintStep(falco, in));
        CHECK_EQ(0, falco.out.active);
        in = makeFrame(46, kCsFtFalco, 0x10);
        addEv(in, kCsStFalcoShineHit, 0x10);
        CHECK(!cancelSprintStep(falco, in));
        CHECK_EQ(0u, falco.out.attempts);
        CHECK_EQ(0u, falco.out.totalCancels);
    }

    // 1b. Fox Shine reflect hit-lag (0x11B) does not enable jump cancel;
    // windowOpenFrame must wait until 0x11A opens (not premature on 0x11B).
    CancelSprintState fox;
    cancelSprintResetAll(fox);
    {
        ChallengeFrame in = makeFrame(10, kCsFtFox, tm::game::kStatusSpecialLw, 0);
        addEv(in, 0x00, tm::game::kStatusSpecialLw);
        cancelSprintStep(fox, in);
        in = makeFrame(12, kCsFtFox, kCsStSpacieShineHit, 0);
        addEv(in, tm::game::kStatusSpecialLw, kCsStSpacieShineHit);
        cancelSprintStep(fox, in);
        CHECK_EQ(1, fox.out.active);
        CHECK_EQ(0, fox.windowOpen);
        in = makeFrame(16, kCsFtFox, tm::game::kStatusJumpSquat, kJumpGrp);
        addEv(in, kCsStSpacieShineHit, kCsStSpacieShineLoop);
        addEv(in, kCsStSpacieShineLoop, tm::game::kStatusJumpSquat);
        CHECK(cancelSprintStep(fox, in));
        CHECK_EQ(1u, fox.out.totalCancels);
        CHECK_EQ(1u, fox.out.lastFrames);
        CHECK_EQ(1u, fox.out.perfectCount);
    }

    // 1c. Lucas Magnet hit-lag (0x120) must not open window before 0x121.
    CancelSprintState lucas;
    cancelSprintResetAll(lucas);
    {
        ChallengeFrame in = makeFrame(20, kCsFtLucas, tm::game::kStatusSpecialLw, 0);
        addEv(in, 0x00, tm::game::kStatusSpecialLw);
        cancelSprintStep(lucas, in);
        in = makeFrame(24, kCsFtLucas, kCsStLucasMagnetHold, 0);
        addEv(in, tm::game::kStatusSpecialLw, kCsStLucasMagnetHold);
        cancelSprintStep(lucas, in);
        in = makeFrame(26, kCsFtLucas, kCsStLucasMagnetHit, 0);
        addEv(in, kCsStLucasMagnetHold, kCsStLucasMagnetHit);
        cancelSprintStep(lucas, in);
        CHECK_EQ(0, lucas.windowOpen);
        in = makeFrame(30, kCsFtLucas, kCsStLucasMagnetEnd, 0);
        addEv(in, kCsStLucasMagnetHit, kCsStLucasMagnetEnd);
        cancelSprintStep(lucas, in);
        in = makeFrame(31, kCsFtLucas, tm::game::kStatusJumpSquat, kJumpGrp);
        addEv(in, kCsStLucasMagnetEnd, tm::game::kStatusJumpSquat);
        CHECK(cancelSprintStep(lucas, in));
        CHECK_EQ(1u, lucas.out.lastFrames);
        CHECK_EQ(1u, lucas.out.perfectCount);
    }
}

TEST(stage4c, regressions_reaction_lab_and_techchase_accuracy)
{
    u16 ring[kReactionRingCap];
    ReactionTechchaseState st;
    reactionTechchaseResetAll(st, ring, kReactionRingCap);

    // 2a & 2b. Stale StatusEvent::motionKind = 0x29 (Damage_Fall) while live
    // ov.motionKind = 0xC0 (Passive_Stand_B), facing right with positive launch
    // vx -> must use 0xC0 (rolling LEFT) AND same-frame dash on P1 must NOT
    // push a bogus 1f sample.
    ChallengeFrame frames[2];
    frames[0] = makeFrame(10, kCsFtFox, tm::game::kStatusDash);
    frames[0].entryId = 0;
    frames[0].actionable = 1;
    frames[0].triggerButtons = 1u;
    addEv(frames[0], 0x00, tm::game::kStatusDash);

    frames[1] = makeFrame(10, kCsFtFox, tm::game::kStatusPassiveFb, 0, kRtMotPassiveStandB);
    frames[1].entryId = 1;
    frames[1].lr = 1.0f;
    frames[1].vx = 1.8f; // opposite roll direction
    addEv(frames[1], tm::game::kStatusDamageFall, tm::game::kStatusPassiveFb, 0x29); // stale Damage_Fall subaction

    reactionTechchaseStep(st, frames, 2, 0);
    CHECK_EQ(1, st.out.rlCueActive);
    CHECK_EQ(kCueTechRollLeft, st.cueKind);
    CHECK_EQ(0u, st.out.rlCount); // no same-frame 1f false sample

    // Real response 12 frames later produces an exact 12f sample.
    frames[0] = makeFrame(22, kCsFtFox, tm::game::kStatusJumpSquat);
    frames[0].entryId = 0;
    frames[0].actionable = 1;
    addEv(frames[0], 0x00, tm::game::kStatusJumpSquat);
    frames[1] = makeFrame(22, kCsFtFox, 0x00);
    frames[1].entryId = 1;
    reactionTechchaseStep(st, frames, 2, 0);
    CHECK_EQ(1u, st.out.rlCount);
    CHECK_EQ(12u, st.out.rlLastFrames);
    CHECK_EQ(kCueTechRollLeft, st.out.rlLastCueKind);

    // 3. Techchase: Damage_Fall actionable -> lands into Passive_Fb (no hit/grab)
    // must return to kTcPhaseVulnerable WITHOUT incrementing tcCaughtCount or
    // resetting tcStreak; subsequent escape after tech increments streak.
    st.out.tcStreak = 2;
    st.out.tcBestStreak = 2;
    frames[0] = makeFrame(50, kCsFtFox, tm::game::kStatusDamageFall);
    frames[0].entryId = 0;
    frames[0].hitstun = 4;
    addEv(frames[0], 0x45, tm::game::kStatusDamageFall);
    frames[1] = makeFrame(50, kCsFtFox, 0x00);
    frames[1].entryId = 1;
    reactionTechchaseStep(st, frames, 2, 0);
    CHECK_EQ(kTcPhaseVulnerable, st.out.tcPhase);

    // Hitstun ends in Damage_Fall -> actionable wait.
    frames[0] = makeFrame(54, kCsFtFox, tm::game::kStatusDamageFall);
    frames[0].entryId = 0;
    frames[0].hitstun = 0;
    frames[0].actionable = 1;
    frames[1].frame = 54;
    reactionTechchaseStep(st, frames, 2, 0);
    CHECK_EQ(kTcPhaseActionableWait, st.out.tcPhase);

    // Defender lands and tech-rolls (0x61) without being hit/grabbed -> NOT caught!
    frames[0] = makeFrame(56, kCsFtFox, tm::game::kStatusPassiveFb);
    frames[0].entryId = 0;
    frames[0].hitstun = 0;
    frames[0].actionable = 0;
    addEv(frames[0], tm::game::kStatusDamageFall, tm::game::kStatusPassiveFb);
    frames[1].frame = 56;
    reactionTechchaseStep(st, frames, 2, 0);
    CHECK_EQ(kTcPhaseVulnerable, st.out.tcPhase);
    CHECK_EQ(0u, st.out.tcCaughtCount);
    CHECK_EQ(2u, st.out.tcStreak);

    // Tech roll ends -> frame-0 spotdodge escape -> streak bumps to 3!
    frames[0] = makeFrame(70, kCsFtFox, tm::game::kStatusEscape);
    frames[0].entryId = 0;
    frames[0].actionable = 1;
    addEv(frames[0], tm::game::kStatusPassiveFb, tm::game::kStatusEscape);
    frames[1].frame = 70;
    reactionTechchaseStep(st, frames, 2, 0);
    CHECK_EQ(1u, st.out.tcEscapes);
    CHECK_EQ(3u, st.out.tcStreak);
    CHECK_EQ(0u, st.out.tcCaughtCount);

    // True re-grab (0x3D) during ActionableWait DOES count as caught and breaks streak.
    frames[0] = makeFrame(90, kCsFtFox, tm::game::kStatusPassive);
    frames[0].entryId = 0;
    addEv(frames[0], tm::game::kStatusDamageFall, tm::game::kStatusPassive);
    frames[1].frame = 90;
    reactionTechchaseStep(st, frames, 2, 0);
    frames[0] = makeFrame(100, kCsFtFox, 0x00);
    frames[0].entryId = 0;
    frames[0].actionable = 1;
    frames[1].frame = 100;
    reactionTechchaseStep(st, frames, 2, 0);
    CHECK_EQ(kTcPhaseActionableWait, st.out.tcPhase);
    frames[0] = makeFrame(102, kCsFtFox, tm::game::kStatusCapturePulled);
    frames[0].entryId = 0;
    addEv(frames[0], 0x00, tm::game::kStatusCapturePulled);
    frames[1].frame = 102;
    reactionTechchaseStep(st, frames, 2, 0);
    CHECK_EQ(1u, st.out.tcCaughtCount);
    CHECK_EQ(0u, st.out.tcStreak);
    CHECK_EQ(kTcPhaseVulnerable, st.out.tcPhase);
}

TEST(stage4c, regressions_recovery_snake_and_flow_course)
{
    StageGeometry fd = makeFdGeom();

    // 4. Recovery Sweetspot: outward launch high over lip (hitstun > 0) and
    // jumping out past 18 units must NOT poison peak height for low sweetspot.
    RecoveryFloorhugState rf;
    recoveryFloorhugResetAll(rf);
    {
        ChallengeFrame in = makeFrame(10, kCsFtFox, 0x45);
        in.airborne = 1;
        in.hitstun = 20;
        in.x = 90.0f;
        in.y = 26.0f; // high above lip during outward launch
        recoverySweetspotStep(rf, fd, in);
        CHECK_EQ(1, rf.offstageActive);
        CHECK_EQ(0, rf.sawPeakNearLip);

        // Actionable high jump going outward, then crossing outside 18-unit zone.
        in = makeFrame(30, kCsFtFox, 0x0C);
        in.airborne = 1;
        in.hitstun = 0;
        in.x = 92.0f;
        in.y = 20.0f;
        recoverySweetspotStep(rf, fd, in);
        CHECK_EQ(1, rf.sawPeakNearLip);

        in = makeFrame(36, kCsFtFox, 0x0E);
        in.airborne = 1;
        in.x = 112.0f; // |dx| = 27 > 18 -> resets peak
        in.y = 5.0f;
        recoverySweetspotStep(rf, fd, in);
        CHECK_EQ(0, rf.sawPeakNearLip);

        // Clean low approach into lip and Cliff_Wait (0x75) -> Sweetspot!
        in = makeFrame(46, kCsFtFox, 0x114);
        in.airborne = 1;
        in.x = 89.0f;
        in.y = -3.0f;
        recoverySweetspotStep(rf, fd, in);
        in = makeFrame(50, kCsFtFox, tm::game::kStatusCliffWait);
        in.ledgeGrabs = 1;
        in.xluFrames = 31;
        in.x = 85.0f;
        in.y = -1.0f;
        addEv(in, tm::game::kStatusCliffCatch, tm::game::kStatusCliffWait);
        CHECK(recoverySweetspotStep(rf, fd, in));
        CHECK_EQ(kRecGradeSweetspot, rf.out.recLastGrade);
        CHECK_EQ(1u, rf.out.recSweetspots);
    }

    // 5. Snake Infinite Recovery: non-flinching Fox laser (+3%) and heavy-armor
    // absorbed hit (+8%) with cypherLockout == 1 must NOT count as refresh!
    SnakeRecoveryState snk;
    snakeRecoveryResetAll(snk);
    {
        ChallengeFrame in = makeFrame(10, kSnkFtSnake, kSnkStCypherHang);
        in.airborne = 1;
        in.cypherLockout = 1;
        in.cypherStacks = 1.0f;
        in.damage = 20.0f;
        in.x = 110.0f;
        in.y = -20.0f;
        addEv(in, kSnkStCypherStart, kSnkStCypherHang);
        snakeRecoveryStep(snk, fd, in);

        // Fox laser (non-flinching, kByElimination -> opponentDealtHit = 0, hitstun = 0).
        in = makeFrame(18, kSnkFtSnake, kSnkStCypherHang);
        in.airborne = 1;
        in.cypherLockout = 1;
        in.cypherStacks = 1.0f;
        in.damage = 23.0f;
        in.x = 110.0f;
        in.y = -15.0f;
        CHECK(!snakeRecoveryStep(snk, fd, in));
        CHECK_EQ(0u, snk.out.refreshCount);

        // <10% hit absorbed by Cypher Hang heavy armor (still locked, no hitstun).
        in = makeFrame(24, kSnkFtSnake, kSnkStCypherHang);
        in.airborne = 1;
        in.cypherLockout = 1;
        in.cypherStacks = 1.0f;
        in.damage = 31.0f;
        in.x = 110.0f;
        in.y = -10.0f;
        CHECK(!snakeRecoveryStep(snk, fd, in));
        CHECK_EQ(0u, snk.out.refreshCount);

        // Real C4 self-hit (+15%, Damage_Fly + hitstun > 0, LA-Bit[61] cleared) -> counts!
        in = makeFrame(35, kSnkFtSnake, tm::game::kStatusDamageFly);
        in.airborne = 1;
        in.hitstun = 18;
        in.cypherLockout = 0;
        in.cypherStacks = 1.0f;
        in.damage = 46.0f;
        in.x = 112.0f;
        in.y = -25.0f;
        addEv(in, kSnkStC4Detonate, tm::game::kStatusDamageFly);
        CHECK(snakeRecoveryStep(snk, fd, in));
        CHECK_EQ(1u, snk.out.refreshCount);
        CHECK_EQ(kSnakeSelfHitC4, snk.out.lastSelfHitKind);
    }

    // 6a & 6b. Flow Course: missed airdodge followed by Up-B LandingFallSpecial
    // must NOT false-positive Gate 1; moving platforms update Gate 1 live; and
    // Gate 3 opposite-edge target is preserved while running on Gate 3.
    StageGeometry sv = makeFdGeom();
    sv.platformCount = 1;
    sv.platforms[0].leftX = -20.0f;
    sv.platforms[0].rightX = 20.0f;
    sv.platforms[0].y = 25.0f;
    sv.platforms[0].valid = true;

    FlowCourseState fc;
    flowCourseResetAll(fc);
    flowCourseSetGeometry(fc, sv);
    CHECK_NEAR(0.0f, fc.gates[kFlowGateWaveland].minX + 23.0f, 0.01f);

    // Move Smashville platform horizontally to [30, 70] -> Gate 1 updates live!
    sv.platforms[0].leftX = 30.0f;
    sv.platforms[0].rightX = 70.0f;
    sv.platforms[0].y = 28.0f;
    flowCourseSetGeometry(fc, sv);
    CHECK_NEAR(27.0f, fc.gates[kFlowGateWaveland].minX, 0.01f);
    CHECK_NEAR(73.0f, fc.gates[kFlowGateWaveland].maxX, 0.01f);
    CHECK_NEAR(28.0f, fc.gates[kFlowGateWaveland].y, 0.01f);

    // Advance Gate 0 -> Gate 1.
    ChallengeFrame in = makeFrame(10, kCsFtFox, tm::game::kStatusTurnDash);
    in.x = 0.0f;
    addEv(in, tm::game::kStatusDash, tm::game::kStatusTurnDash);
    CHECK(flowCourseStep(fc, in));
    CHECK_EQ(1, fc.out.activeGate);
    CHECK_NEAR(50.0f, fc.out.gateX, 0.01f);
    CHECK_NEAR(28.0f, fc.out.gateY, 0.01f);

    // Missed mid-air airdodge -> Fall -> Up-B -> LandingFallSpecial on platform:
    // sawEscapeAir must have been cleared, so Gate 1 must NOT advance.
    in = makeFrame(20, kCsFtFox, tm::game::kStatusEscapeAir);
    in.airborne = 1;
    in.x = 50.0f;
    in.y = 45.0f;
    addEv(in, 0x0B, tm::game::kStatusEscapeAir);
    flowCourseStep(fc, in);
    in = makeFrame(35, kCsFtFox, 0x114);
    in.airborne = 1;
    in.x = 50.0f;
    in.y = 32.0f;
    addEv(in, 0x0E, 0x114);
    flowCourseStep(fc, in);
    in = makeFrame(42, kCsFtFox, tm::game::kStatusLandingFallSpecial);
    in.x = 50.0f;
    in.y = 28.0f;
    addEv(in, 0x114, tm::game::kStatusLandingFallSpecial);
    CHECK(!flowCourseStep(fc, in));
    CHECK_EQ(1, fc.out.activeGate);

    // Preserve Gate 3 opposite-edge bounds when platform visibility toggles mid-Gate 3.
    fc.out.activeGate = kFlowGateEdgeBurst;
    fc.out.running = 1;
    fc.gates[kFlowGateEdgeBurst].minX = sv.floor.rightX - fc.edgeWidth;
    fc.gates[kFlowGateEdgeBurst].maxX = sv.floor.rightX;
    sv.platformCount = 0; // e.g., Fountain of Dreams platform disappears
    flowCourseSetGeometry(fc, sv);
    CHECK_NEAR(sv.floor.rightX, fc.gates[kFlowGateEdgeBurst].maxX, 0.01f);
    CHECK_NEAR(sv.floor.rightX - fc.edgeWidth, fc.gates[kFlowGateEdgeBurst].minX, 0.01f);
}

TEST(stage4c, recovery_sweetspot_3d_gx_guide_geometry_and_clamping)
{
    // Final Destination ledges (-85, 0) and (+85, 0) with custom cliff-hang box.
    StageGeometry fd = makeFdGeom();
    RecoveryGuideGeom g;
    CHECK(computeRecoveryGuideGeom(fd, 0.0f, 8.0f, 14.0f, 12.0f, g));
    CHECK_EQ(1, g.valid);

    // Left ledge (dir = +1 -> outward = -1): offstage pocket extends left of lip (-85 - 14 = -99).
    CHECK_NEAR(-85.0f, g.sides[0].lipX, 0.01f);
    CHECK_NEAR(0.0f, g.sides[0].lipY, 0.01f);
    CHECK_NEAR(-1.0f, g.sides[0].outward, 0.01f);
    CHECK_NEAR(-99.0f, g.sides[0].grabMinX, 0.01f);
    CHECK_NEAR(-85.0f, g.sides[0].grabMaxX, 0.01f);
    CHECK_NEAR(-20.0f, g.sides[0].grabMinY, 0.01f);
    CHECK_NEAR(-8.0f, g.sides[0].grabMaxY, 0.01f);
    CHECK_NEAR(kRecSweetspotMaxPeakAboveLip, g.sides[0].sweetCeilY, 0.01f);
    CHECK_NEAR(-85.0f - kRecNearLedgeHorizWindow, g.sides[0].sweetMinX, 0.01f);
    CHECK_NEAR(-85.0f, g.sides[0].sweetMaxX, 0.01f);

    // Right ledge (dir = -1 -> outward = +1): offstage pocket extends right of lip (+85 + 14 = +99).
    CHECK_NEAR(85.0f, g.sides[1].lipX, 0.01f);
    CHECK_NEAR(1.0f, g.sides[1].outward, 0.01f);
    CHECK_NEAR(85.0f, g.sides[1].grabMinX, 0.01f);
    CHECK_NEAR(99.0f, g.sides[1].grabMaxX, 0.01f);
    CHECK_NEAR(85.0f, g.sides[1].sweetMinX, 0.01f);
    CHECK_NEAR(85.0f + kRecNearLedgeHorizWindow, g.sides[1].sweetMaxX, 0.01f);

    // Zero / out-of-range cliff-hang dimensions clamp cleanly to safe defaults (w=10, offY=9, h=10).
    RecoveryGuideGeom gClamp;
    CHECK(computeRecoveryGuideGeom(fd, 0.0f, 0.0f, 0.0f, 999.0f, gClamp));
    CHECK_NEAR(10.0f, gClamp.sides[1].grabMaxX - gClamp.sides[1].grabMinX, 0.01f);
    CHECK_NEAR(-19.0f, gClamp.sides[1].grabMinY, 0.01f);
    CHECK_NEAR(-9.0f, gClamp.sides[1].grabMaxY, 0.01f);

    // Stage without ledges returns false / invalid.
    StageGeometry noLedge = fd;
    noLedge.hasLedges = false;
    RecoveryGuideGeom gInvalid;
    CHECK(!computeRecoveryGuideGeom(noLedge, 0.0f, 8.0f, 14.0f, 12.0f, gInvalid));
    CHECK_EQ(0, gInvalid.valid);
}

TEST(stage4c, floorhug_meta_knight_sticky_taunt_reset_guard)
{
    CHECK(floorhugIsTauntStatus(tm::game::kStatusAppeal));
    CHECK(floorhugIsTauntStatus(tm::game::kStatusSmashAppeal));
    CHECK(!floorhugIsTauntStatus(0x00));
    CHECK(!floorhugIsTauntStatus(0x43));

    // 1. Non-Floorhug, non-taunt savestate loads leave Meta Knight (0x16) and
    //    all other fighters completely untouched (neither taunt interrupt nor
    //    visibility/hurtbox module wipe).
    CHECK(!floorhugNeedsTauntInterrupt(kFhFtMetaKnight, 0x00, kFhTauntGuardFrames, false, false));
    CHECK(!floorhugNeedsTauntInterrupt(kFhFtMetaKnight, tm::game::kStatusAppeal, kFhTauntGuardFrames, false, false));
    CHECK(!floorhugNeedsMetaKnightModuleRestore(kFhFtMetaKnight, true, false, false));
    CHECK(!floorhugNeedsMetaKnightModuleRestore(kCsFtFox, true, false, false));

    // 2. Non-Floorhug savestate loads that interrupted an active Meta Knight
    //    AppealHi (wasInTaunt == true) DO repair Meta Knight's taunt & modules.
    CHECK(floorhugNeedsTauntInterrupt(kFhFtMetaKnight, tm::game::kStatusAppeal, kFhTauntGuardFrames, false, true));
    CHECK(floorhugNeedsTauntInterrupt(kFhFtMetaKnight, tm::game::kStatusSmashAppeal, 1, false, true));
    CHECK(floorhugNeedsMetaKnightModuleRestore(kFhFtMetaKnight, true, false, true));
    CHECK(!floorhugNeedsMetaKnightModuleRestore(kFhFtMetaKnight, false, false, true));

    // 3. Non-Floorhug savestate loads of another fighter (e.g. Luigi 0x09 or
    //    Snake 0x2A) in taunt do NOT cancel their taunt or restore modules.
    CHECK(!floorhugNeedsTauntInterrupt(0x09, tm::game::kStatusAppeal, kFhTauntGuardFrames, false, true));
    CHECK(!floorhugNeedsTauntInterrupt(kSnkFtSnake, tm::game::kStatusAppeal, kFhTauntGuardFrames, false, true));
    CHECK(!floorhugNeedsMetaKnightModuleRestore(0x09, true, false, true));
    CHECK(!floorhugNeedsMetaKnightModuleRestore(kSnkFtSnake, true, false, true));

    // 4. Active Floorhug resets (floorhugActive == true) protect Meta Knight
    //    and other fighters during the 6-frame guard window, and stop at 0.
    CHECK(floorhugNeedsTauntInterrupt(kFhFtMetaKnight, tm::game::kStatusAppeal, kFhTauntGuardFrames, true, false));
    CHECK(floorhugNeedsTauntInterrupt(kCsFtFox, tm::game::kStatusAppeal, 3, true, false));
    CHECK(floorhugNeedsMetaKnightModuleRestore(kFhFtMetaKnight, true, true, false));
    CHECK(!floorhugNeedsMetaKnightModuleRestore(kCsFtFox, true, true, false));
    CHECK(!floorhugNeedsTauntInterrupt(kFhFtMetaKnight, 0x00, kFhTauntGuardFrames, true, true));
    CHECK(!floorhugNeedsTauntInterrupt(kFhFtMetaKnight, tm::game::kStatusAppeal, 0, true, true));

    // 5. Taunt mask bit keys by HUD playerNo (0..15) + partner bit (distinct non-zero bits).
    CHECK_EQ(1u << 0, floorhugTauntMaskBit(0, false));
    CHECK_EQ(1u << 1, floorhugTauntMaskBit(0, true));
    CHECK_EQ(1u << 2, floorhugTauntMaskBit(1, false));
    CHECK_EQ(1u << 7, floorhugTauntMaskBit(3, true));
    CHECK_EQ(0u, floorhugTauntMaskBit(-1, false));
    CHECK_EQ(0u, floorhugTauntMaskBit(16, false));
}
} // namespace s4c_unit

// ---- test_combo_break_rush.cpp ----
namespace cbr_unit {
namespace {

}

TEST(combo_break_rush, spawns_inside_fd_and_bf_stage_airspace)
{
    using namespace tm::extra;
    StageGeometry fd = makeFdGeom();
    StageGeometry bf = makeBfGeom();

    ComboBreakState st;
    rushInit(st, kRushTimed30, 0u, 0x12345678u);
    CHECK_EQ(static_cast<int>(kRushTimed30), static_cast<int>(st.mode));
    CHECK_EQ(static_cast<int>(kRushTimed30Frames), static_cast<int>(st.timerFrames));
    CHECK_EQ(1, static_cast<int>(st.multiplier));

    for (int i = 0; i < kRushActiveSlots; i++)
    {
        CHECK(rushSpawnOne(st, i, fd, 0.0f, 0.0f));
        const RushTarget& t = st.targets[i];
        CHECK_EQ(1, static_cast<int>(t.active));
        CHECK(t.x >= fd.floor.leftX + 9.0f && t.x <= fd.floor.rightX - 9.0f);
        CHECK(t.y >= fd.floor.centerY + 7.0f && t.y <= fd.floor.centerY + 60.0f);
        CHECK(t.radius >= 3.5f && t.radius <= 5.5f);
    }
    CHECK_EQ(static_cast<int>(kRushActiveSlots), static_cast<int>(rushCountLive(st)));

    // Battlefield spawns include both side-platform and top-platform (y=54.4) arcs.
    rushInit(st, kRushFree, 0u, 0x87654321u);
    int sawPlatformArc = 0;
    int sawTopPlatformArc = 0;
    float bfMaxY = rushSpawnMaxY(bf);
    CHECK_NEAR(54.4f + 14.5f, bfMaxY, 0.01f);
    CHECK_NEAR(46.0f, rushSpawnMaxY(fd), 0.01f);
    for (int trial = 0; trial < 48; trial++)
    {
        int slot = trial % kRushActiveSlots;
        CHECK(rushSpawnOne(st, slot, bf, -20.0f, 0.0f));
        const RushTarget& t = st.targets[slot];
        CHECK(t.x >= bf.floor.leftX && t.x <= bf.floor.rightX);
        CHECK(t.y >= bf.floor.centerY + 11.9f && t.y <= bfMaxY + 0.1f);
        if (t.y > 32.0f)
        {
            sawPlatformArc++;
        }
        if (t.y >= 54.4f + 7.4f && t.y <= 54.4f + 14.6f && t.x >= -18.8f && t.x <= 18.8f)
        {
            sawTopPlatformArc++;
        }
    }
    CHECK(sawPlatformArc > 0);
    CHECK(sawTopPlatformArc > 0);

    // Legal tri-plat top heights (Dream Land 51.4, Yoshi's 42.0, FoD 42.75) are eligible,
    // while unreachable sky ledges (y=95) and sunken under-stage ledges (y=-15) are excluded.
    StageGeometry tri = makeFdGeom();
    tri.platforms[0].leftX = -20.0f; tri.platforms[0].rightX = 20.0f; tri.platforms[0].y = 51.4f; tri.platforms[0].valid = true;
    tri.platforms[1].leftX = -20.0f; tri.platforms[1].rightX = 20.0f; tri.platforms[1].y = 42.0f; tri.platforms[1].valid = true;
    tri.platforms[2].leftX = -20.0f; tri.platforms[2].rightX = 20.0f; tri.platforms[2].y = 42.75f; tri.platforms[2].valid = true;
    tri.platforms[3].leftX = -20.0f; tri.platforms[3].rightX = 20.0f; tri.platforms[3].y = 95.0f; tri.platforms[3].valid = true;
    tri.platformCount = 4;
    float limY = rushSpawnPlatLimitY(tri);
    CHECK(rushPlatformEligible(tri, tri.platforms[0], limY));
    CHECK(rushPlatformEligible(tri, tri.platforms[1], limY));
    CHECK(rushPlatformEligible(tri, tri.platforms[2], limY));
    CHECK(!rushPlatformEligible(tri, tri.platforms[3], limY));
    StagePlatform sunken;
    sunken.leftX = -20.0f; sunken.rightX = 20.0f; sunken.y = -15.0f; sunken.valid = true;
    CHECK(!rushPlatformEligible(tri, sunken, limY));
    CHECK_NEAR(51.4f + 14.5f, rushSpawnMaxY(tri), 0.01f);
}

TEST(combo_break_rush, hitbox_capsule_intersection_detects_direct_and_swept_hits)
{
    using namespace tm::extra;
    RushTarget t;
    memset(&t, 0, sizeof(t));
    t.x = 20.0f;
    t.y = 14.0f;
    t.radius = 4.8f;
    t.active = 1;

    // Direct overlap.
    float p1[3] = {22.0f, 15.0f, 0.0f};
    float p2[3] = {22.0f, 15.0f, 0.0f};
    CHECK(rushHitboxHitsTarget(p1, p2, 3.5f, t));

    // Swept capsule segment crossing through target even though endpoints are outside.
    float s1[3] = {10.0f, 14.0f, 0.0f};
    float s2[3] = {30.0f, 14.0f, 0.0f};
    CHECK(rushHitboxHitsTarget(s1, s2, 2.0f, t));

    // Clear miss.
    float m1[3] = {-10.0f, 14.0f, 0.0f};
    float m2[3] = {-4.0f, 14.0f, 0.0f};
    CHECK(!rushHitboxHitsTarget(m1, m2, 3.0f, t));

    // Inactive / breaking target never re-triggers.
    t.active = 2;
    CHECK(!rushHitboxHitsTarget(p1, p2, 6.0f, t));
}

TEST(combo_break_rush, combo_multiplier_chain_timer_and_modes)
{
    using namespace tm::extra;
    StageGeometry fd = makeFdGeom();
    ComboBreakState st;
    rushInit(st, kRushTimed30, 500u, 0xCAFEBABEu);
    CHECK_EQ(500u, st.bestScore);

    // Every spawned target uses the uniform 4.8u bullseye size (no random gold bonus RNG).
    for (int i = 0; i < 60; i++)
    {
        CHECK(rushSpawnOne(st, 0, fd, 0.0f, 0.0f));
        CHECK_NEAR(4.8f, st.targets[0].radius, 1e-4f);
        CHECK(st.targets[0].tier <= 1u);
    }

    // 10 consecutive breaks inside chain window climb multiplier x1 -> x8 and stay capped at x8.
    for (int i = 0; i < 10; i++)
    {
        st.targets[0].active = 1;
        st.targets[0].tier = 0; // 100 base pts
        rushBreakTarget(st, 0);
        int expectedMult = (i + 1) < kRushMaxMult ? (i + 1) : kRushMaxMult;
        CHECK_EQ(expectedMult, static_cast<int>(st.multiplier));
        CHECK_EQ(static_cast<int>(kRushChainMaxFrames), static_cast<int>(st.chainFrames));
    }
    // Score = 100*(1+2+3+4+5+6+7+8+8+8) = 5200.
    CHECK_EQ(5200u, st.score);
    CHECK_EQ(5200u, st.bestScore);
    CHECK_EQ(10, static_cast<int>(st.breaks));
    CHECK_EQ(10, static_cast<int>(st.streak));

    // Stepping past chain decay window resets multiplier to x1 and streak to 0.
    for (int f = 0; f < kRushChainMaxFrames; f++)
    {
        rushStepFrame(st, fd, 0.0f, 0.0f);
    }
    CHECK_EQ(0, static_cast<int>(st.chainFrames));
    CHECK_EQ(1, static_cast<int>(st.multiplier));
    CHECK_EQ(0, static_cast<int>(st.streak));
    CHECK_EQ(10, static_cast<int>(st.bestStreak));

    // Timed 30s finishes cleanly at 0 frames left.
    st.timerFrames = 2;
    rushStepFrame(st, fd, 0.0f, 0.0f);
    CHECK_EQ(0, static_cast<int>(st.finished));
    rushStepFrame(st, fd, 0.0f, 0.0f);
    CHECK_EQ(1, static_cast<int>(st.finished));
    CHECK_EQ(3, static_cast<int>(st.hitEvent));

    // Free Practice never times out and best-slot matches kDrillComboBreakRush (17).
    CHECK_EQ(static_cast<int>(tm::drills::kDrillComboBreakRush), static_cast<int>(kRushBestSlot));
    CHECK(kRushBestSlot < tm::drills::kBestSlots);
    CHECK_EQ(static_cast<int>(kRushTimed30), static_cast<int>(rushNextMode(kRushFree)));
    CHECK_EQ(static_cast<int>(kRushTimed60), static_cast<int>(rushNextMode(kRushTimed30)));
    CHECK_EQ(static_cast<int>(kRushFree), static_cast<int>(rushNextMode(kRushTimed60)));
    rushInit(st, kRushFree, st.bestScore, 0x11112222u);
    CHECK_EQ(0, static_cast<int>(st.timerFrames));
    for (int f = 0; f < 300; f++)
    {
        rushStepFrame(st, fd, 0.0f, 0.0f);
    }
    CHECK_EQ(0, static_cast<int>(st.finished));
    CHECK_EQ(static_cast<int>(kRushActiveSlots), static_cast<int>(rushCountLive(st)));
}

TEST(combo_break_rush, moving_platform_clamp_and_same_frame_milestone_sfx)
{
    using namespace tm::extra;
    StageGeometry sv = makeFdGeom();
    sv.floor.leftX = -70.0f;
    sv.floor.rightX = 70.0f;
    // Moving platform drifted off the right edge of safe floor bounds (pr < pl).
    sv.platforms[0].leftX = 85.0f;
    sv.platforms[0].rightX = 115.0f;
    sv.platforms[0].y = 22.0f;
    sv.platforms[0].valid = true;
    sv.platformCount = 1;

    ComboBreakState st;
    rushInit(st, kRushFree, 0u, 0x55AA1234u);
    for (int i = 0; i < 20; i++)
    {
        CHECK(rushSpawnOne(st, i % kRushActiveSlots, sv, 0.0f, 0.0f));
        const RushTarget& t = st.targets[i % kRushActiveSlots];
        CHECK(t.x >= sv.floor.leftX + 10.0f - 0.01f && t.x <= sv.floor.rightX - 10.0f + 0.01f);
    }

    // Breaking a x4 milestone target and a x5 normal target on the same frame keeps milestone chime (2).
    st.multiplier = 3;
    st.chainFrames = 100;
    st.hitEvent = 0;
    st.targets[0].active = 1;
    st.targets[1].active = 1;
    rushBreakTarget(st, 0); // x4 -> hitEvent = 2
    CHECK_EQ(4, static_cast<int>(st.multiplier));
    CHECK_EQ(2, static_cast<int>(st.hitEvent));
    rushBreakTarget(st, 1); // x5 -> normal break (1) must not downgrade milestone chime (2)
    CHECK_EQ(5, static_cast<int>(st.multiplier));
    CHECK_EQ(2, static_cast<int>(st.hitEvent));
    // Infinite / Free Practice must never overwrite Timed PB (Game Speed & FA are unlocked here).
    CHECK_EQ(0u, st.bestScore);

    // Native target camera goal averages the 2 live targets (and returns false when none are live).
    float gx = 0.0f, gy = 0.0f;
    CHECK(!rushCameraGoal(st, gx, gy));
    st.targets[0].active = 1;
    st.targets[0].x = -20.0f;
    st.targets[0].y = 14.0f;
    st.targets[1].active = 1;
    st.targets[1].x = 40.0f;
    st.targets[1].y = 30.0f;
    CHECK(rushCameraGoal(st, gx, gy));
    CHECK(fabsf(gx - 10.0f) < 0.01f && fabsf(gy - 22.0f) < 0.01f);
}

TEST(combo_break_rush, break_the_targets_arc_header_and_streaming_lz77_cmpr_tex0)
{
    using namespace tm::extra;

    // 1. Outer ARC Entry 1 parser validates header and locates stream offset 0xA0.
    u8 arcHdr[256];
    memset(arcHdr, 0, sizeof(arcHdr));
    arcHdr[0] = 'A';
    arcHdr[1] = 'R';
    arcHdr[2] = 'C';
    arcHdr[3] = 0;
    arcHdr[7] = 3;      // 3 entries
    arcHdr[0x47] = 24;  // entry 0 size = 24 -> padded 32 -> entry 1 header at 0x80, stream at 0xA0
    arcHdr[0x85] = 0x01;
    arcHdr[0x86] = 0x00; // entry 1 compSize = 0x010000
    u32 streamOff = 0u, compSize = 0u;
    CHECK(rushParseOuterArcEntry1(arcHdr, sizeof(arcHdr), streamOff, compSize));
    CHECK_EQ(0xA0u, streamOff);
    CHECK_EQ(0x10000u, compSize);

    // Rejects corrupt magic / single-entry ARC / u32 wrap size0 headers.
    arcHdr[0] = 'X';
    CHECK(!rushParseOuterArcEntry1(arcHdr, sizeof(arcHdr), streamOff, compSize));
    arcHdr[0] = 'A';
    arcHdr[7] = 1;
    CHECK(!rushParseOuterArcEntry1(arcHdr, sizeof(arcHdr), streamOff, compSize));
    arcHdr[7] = 3;
    const u32 wrapSizes[3] = {0xFFFFFFE0u, 0xFFFFFFA0u, 0xFFFFFFC0u};
    for (int wi = 0; wi < 3; wi++)
    {
        u32 ws = wrapSizes[wi];
        arcHdr[0x44] = static_cast<u8>((ws >> 24) & 0xFFu);
        arcHdr[0x45] = static_cast<u8>((ws >> 16) & 0xFFu);
        arcHdr[0x46] = static_cast<u8>((ws >> 8) & 0xFFu);
        arcHdr[0x47] = static_cast<u8>(ws & 0xFFu);
        CHECK(!rushParseOuterArcEntry1(arcHdr, sizeof(arcHdr), streamOff, compSize));
    }

    // 2. Streaming LZ77 + TEX0 extractor skips a decoy TEX0 (wrong format) and
    //    extracts the 128x128 GX_TF_CMPR mip 1 (8,192 B) from a mipped 256x256
    //    CMPR TEX0 across chunk boundaries and LZ77 back-references!
    static u8 rawStream[48000];
    memset(rawStream, 0x33, sizeof(rawStream));
    // Decoy TEX0 at offset 32 with fmt = 4 (RGB565) - must be skipped.
    rawStream[32] = 'T'; rawStream[33] = 'E'; rawStream[34] = 'X'; rawStream[35] = '0';
    rawStream[32 + 35] = 4;
    // Valid mipped 256x256 CMPR TEX0 at offset 256 (ofsData = 64, blkSz = 0xAA40 = 43584).
    u32 tOff = 256u;
    memset(rawStream + tOff, 0, 64u);
    rawStream[tOff + 0] = 'T'; rawStream[tOff + 1] = 'E'; rawStream[tOff + 2] = 'X'; rawStream[tOff + 3] = '0';
    rawStream[tOff + 6] = 0xAA; rawStream[tOff + 7] = 0x40;   // blkSz = 43584
    rawStream[tOff + 19] = 64;                                 // ofsData = 64
    rawStream[tOff + 28] = 1; rawStream[tOff + 29] = 0;        // width = 256
    rawStream[tOff + 30] = 1; rawStream[tOff + 31] = 0;        // height = 256
    rawStream[tOff + 35] = kRushTexFmtCmpr;                    // fmt = 14 (GX_TF_CMPR)
    // Pattern for mip 0 (skipped) and mip 1 (8,192 B) exercising LZ77 back-ref.
    u32 mip1Off = tOff + 64u + kRushTexMip0Bytes;
    memset(rawStream + tOff + 64u, 0x55, kRushTexMip0Bytes);
    for (u32 i = 0; i < kRushTexMip1Bytes; i++)
    {
        rawStream[mip1Off + i] = static_cast<u8>((i < 128u) ? (i ^ 0x5Au) : ((i & 7u) + 0xA0u));
    }

    // Encode rawStream[0..mip1Off+8192) as valid Wii LZ77 (0x10).
    static u8 lzBuf[56000];
    u32 totalRaw = mip1Off + kRushTexMip1Bytes;
    lzBuf[0] = 0x10;
    lzBuf[1] = static_cast<u8>(totalRaw & 0xFFu);
    lzBuf[2] = static_cast<u8>((totalRaw >> 8) & 0xFFu);
    lzBuf[3] = static_cast<u8>((totalRaw >> 16) & 0xFFu);
    u32 lp = 4u;
    u32 rp = 0u;
    while (rp < totalRaw)
    {
        u32 flagPos = lp++;
        u8 flags = 0u;
        for (int bit = 0; bit < 8 && rp < totalRaw; bit++)
        {
            if (((rp >= tOff + 64u + 16u && rp + 18u <= mip1Off)
                 || (rp >= mip1Off + 136u && rp + 18u <= totalRaw)))
            {
                flags |= static_cast<u8>(0x80u >> bit);
                u32 count = 18u;
                u32 disp = 8u;
                lzBuf[lp++] = static_cast<u8>(((count - 3u) << 4) | ((disp - 1u) >> 8));
                lzBuf[lp++] = static_cast<u8>((disp - 1u) & 0xFFu);
                rp += count;
            }
            else
            {
                lzBuf[lp++] = rawStream[rp++];
            }
        }
        lzBuf[flagPos] = flags;
    }

    static u8 ring[kRushLzRingSize];
    static u8 outTex[kRushTexMip1Bytes];
    memset(outTex, 0, sizeof(outTex));
    RushTexStream ts;
    rushTexStreamInit(ts, ring, outTex);
    // Feed in odd 73-byte chunks to stress split 2-byte LZ77 tokens across calls.
    for (u32 off = 0u; off < lp && !ts.done; off += 73u)
    {
        u32 n = (lp - off) < 73u ? (lp - off) : 73u;
        rushTexStreamFeed(ts, lzBuf + off, n);
    }
    CHECK_EQ(1, static_cast<int>(ts.done));
    CHECK_EQ(0, static_cast<int>(ts.failed));
    CHECK_EQ(static_cast<u32>(kRushTexMip1Bytes), ts.texCopied);
    CHECK(memcmp(outTex, rawStream + mip1Off, kRushTexMip1Bytes) == 0);

    // Non-LZ77 stream fails cleanly.
    u8 badLz[8] = {0x11, 0x00, 0x80, 0x00, 0, 0, 0, 0};
    rushTexStreamInit(ts, ring, outTex);
    rushTexStreamFeed(ts, badLz, sizeof(badLz));
    CHECK_EQ(1, static_cast<int>(ts.failed));
    CHECK_EQ(0, static_cast<int>(ts.done));
}

TEST(combo_break_rush, default_mode_knockback_filter_2d_plane_and_live_pb_honesty)
{
    using namespace tm::extra;
    // Default mode is Timed 60s; 60s and 30s map to distinct per-char PB slots.
    CHECK_EQ(static_cast<int>(kRushTimed60), static_cast<int>(kRushDefaultMode));
    CHECK_EQ(static_cast<int>(tm::drills::kBestSlotBreakTargets), rushBestSlotForMode(kRushTimed60));
    CHECK_EQ(static_cast<int>(tm::drills::kBestSlotBreakTargets30), rushBestSlotForMode(kRushTimed30));
    CHECK_EQ(-1, rushBestSlotForMode(kRushFree));
    CHECK_EQ(-1, rushBestSlotForMode(kRushOff));

    // Lossless /100 packing handles scores far above u16 (65,535) up to 6,553,500.
    CHECK_EQ(0u, static_cast<u32>(tm::drills::packBreakTargetsBest(0u)));
    CHECK_EQ(252u, static_cast<u32>(tm::drills::packBreakTargetsBest(25200u)));
    CHECK_EQ(25200u, tm::drills::unpackBestDisplayValue(kRushBestSlot, 252u));
    CHECK_EQ(1284u, static_cast<u32>(tm::drills::packBreakTargetsBest(128400u)));
    CHECK_EQ(128400u, tm::drills::unpackBestDisplayValue(kRushBestSlot30, 1284u));
    CHECK_EQ(65535u, static_cast<u32>(tm::drills::packBreakTargetsBest(9999900u)));
    CHECK_EQ(6553500u, tm::drills::unpackBestDisplayValue(kRushBestSlot, 65535u));
    // Non-BTT slots unpack 1:1.
    CHECK_EQ(42u, tm::drills::unpackBestDisplayValue(tm::drills::kDrillLedgedash, 42u));

    // Knockback filter accepts Lucas PK Freeze, Falco laser, Snake grenade, Fox shine;
    // rejects 0-KB flinchless Fox laser, Attribute_Flinchless, windboxes, and catch boxes.
    CHECK(rushAttackPartHasKnockback(12, 80, 0, 60, 0x04u, 0u));       // Lucas PK Freeze (Ice)
    CHECK(rushAttackPartHasKnockback(3, 0, 20, 0, 0x00u, 0u));         // Falco laser (FKB)
    CHECK(rushAttackPartHasKnockback(5, 0, 0, 80, 0x03u, 0u));         // Fox Shine (BKB)
    CHECK(!rushAttackPartHasKnockback(3, 0, 0, 0, 0x00u, 0u));         // Fox laser (0 KB)
    CHECK(!rushAttackPartHasKnockback(3, 50, 0, 30, 0x18u, 0u));       // Attribute_Flinchless
    CHECK(!rushAttackPartHasKnockback(3, 50, 0, 30, 0x00u, 0x20u));    // m_noTransaction
    CHECK(!rushAttackPartHasKnockback(0, 80, 0, 60, 0x00u, 0u));       // 0-damage windbox
    CHECK(!rushAttackPartHasKnockback(10, 80, 0, 60, 0x00u, 0x200u));  // m_isCatch

    // Pure 2D XY collision ignores Z-axis offset completely.
    RushTarget tgt;
    memset(&tgt, 0, sizeof(tgt));
    tgt.x = 20.0f;
    tgt.y = 15.0f;
    tgt.radius = 4.8f;
    tgt.active = 1;
    const float p1[3] = {22.0f, 16.0f, 35.0f};
    const float p2[3] = {18.0f, 14.0f, -25.0f};
    CHECK(rushHitboxHitsTarget(p1, p2, 3.0f, tgt));

    // Timed 60s updates bestScore & newBest LIVE as soon as score surpasses prior PB.
    ComboBreakState st;
    rushInit(st, kRushTimed60, 200u, 0x12345678u);
    CHECK_EQ(200u, st.bestScore);
    CHECK_EQ(200u, st.startBestScore);
    CHECK_EQ(0u, static_cast<u32>(st.newBest));
    st.targets[0] = tgt;
    rushBreakTarget(st, 0); // +100 -> 100 <= 200
    CHECK_EQ(100u, st.score);
    CHECK_EQ(200u, st.bestScore);
    CHECK_EQ(0u, static_cast<u32>(st.newBest));
    st.targets[0] = tgt;
    rushBreakTarget(st, 0); // +200 -> 300 > 200 => live PB update!
    CHECK_EQ(300u, st.score);
    CHECK_EQ(300u, st.bestScore);
    CHECK_EQ(1u, static_cast<u32>(st.newBest));

    // Infinite (kRushFree) never displays or updates a frozen Timed PB.
    rushInit(st, kRushFree, 9900u, 0x12345678u);
    CHECK_EQ(0u, st.bestScore);
    st.targets[0] = tgt;
    rushBreakTarget(st, 0);
    CHECK_EQ(100u, st.score);
    CHECK_EQ(0u, st.bestScore);
    CHECK_EQ(0u, static_cast<u32>(st.newBest));
}
} // namespace cbr_unit
