// Regression tests for edge cases in Snake recovery stack clamping, timing
// meter / flow course savestate frame rewinds, and PSA wait formatting.
#include <limits.h>
#include <string.h>

#include "extra/challenge_flow_course_core.h"
#include "extra/challenge_snake_recovery_core.h"
#include "extra/psa_inspector_core.h"
#include "extra/timing_meter_core.h"
#include "host/fixtures.h"
#include "host/prop.h"
#include "host/test.h"

namespace fuzzer_edge {
using namespace tm::extra;
using host::fix::makeBfGeom;
using host::fix::makeFdGeom;
using host::prop::makeInf;
using host::prop::makeNaN;

namespace {
    ChallengeFrame makeChFrame(s32 f, int ft, s16 st)
    {
        ChallengeFrame in;
        memset(&in, 0, sizeof(in));
        in.valid = 1;
        in.frame = f;
        in.ftKind = ft;
        in.status = st;
        in.motionKind = -1;
        in.lr = 1.0f;
        return in;
    }

    void addChEv(ChallengeFrame& in, s16 prev, s16 st)
    {
        in.events[in.eventCount].prev = prev;
        in.events[in.eventCount].status = st;
        in.events[in.eventCount].motionKind = -1;
        in.eventCount++;
    }

    TimingStepInput makeTmInput(s32 f, s16 st, s16 prevSt)
    {
        TimingStepInput in;
        memset(&in, 0, sizeof(in));
        in.frame = f;
        in.status = st;
        in.prevStatus = prevSt;
        in.actIn = -1;
        in.jumpSquatLen = 4;
        in.mode = kTmModeWavedash;
        return in;
    }

    void addTmEv(TimingStepInput& in, s16 prev, s16 st, s16 lc = 0)
    {
        in.events[in.eventCount].prev = prev;
        in.events[in.eventCount].status = st;
        in.events[in.eventCount].lCancel = lc;
        in.eventCount++;
    }
}

TEST(fuzzer_edge_cases, snake_clamp_stacks_overflow_inf_and_nan)
{
    CHECK_EQ(static_cast<u8>(kSnkMaxCypherStacks), snkClampStacks(1e20f));
    CHECK_EQ(static_cast<u8>(kSnkMaxCypherStacks), snkClampStacks(3.4e38f));
    CHECK_EQ(static_cast<u8>(kSnkMaxCypherStacks), snkClampStacks(makeInf(false)));
    CHECK_EQ(static_cast<u8>(kSnkMaxCypherStacks), snkClampStacks(6.0f));
    CHECK_EQ(static_cast<u8>(kSnkMaxCypherStacks), snkClampStacks(7.0f));

    CHECK_EQ(static_cast<u8>(0), snkClampStacks(makeInf(true)));
    CHECK_EQ(static_cast<u8>(0), snkClampStacks(makeNaN()));
    CHECK_EQ(static_cast<u8>(0), snkClampStacks(-1e20f));
    CHECK_EQ(static_cast<u8>(0), snkClampStacks(-0.0f));
    CHECK_EQ(static_cast<u8>(0), snkClampStacks(0.0f));

    CHECK_EQ(static_cast<u8>(0), snkClampStacks(0.49f));
    CHECK_EQ(static_cast<u8>(1), snkClampStacks(0.50f));
    CHECK_EQ(static_cast<u8>(5), snkClampStacks(5.49f));
    CHECK_EQ(static_cast<u8>(6), snkClampStacks(5.50f));

    // Verify snakeRecoveryStep surfaces clamped stacks cleanly on extreme floats.
    StageGeometry fd = makeFdGeom();
    SnakeRecoveryState st;
    snakeRecoveryResetAll(st);

    ChallengeFrame in = makeChFrame(10, kSnkFtSnake, kSnkStCypherHang);
    in.airborne = 1;
    in.cypherStacks = 1e20f;
    snakeRecoveryStep(st, fd, in);
    CHECK_EQ(static_cast<u8>(kSnkMaxCypherStacks), st.out.cypherStacks);

    in.frame = 11;
    in.cypherStacks = makeInf(false);
    snakeRecoveryStep(st, fd, in);
    CHECK_EQ(static_cast<u8>(kSnkMaxCypherStacks), st.out.cypherStacks);

    in.frame = 12;
    in.cypherStacks = makeNaN();
    snakeRecoveryStep(st, fd, in);
    CHECK_EQ(static_cast<u8>(0), st.out.cypherStacks);
}

TEST(fuzzer_edge_cases, timing_meter_wavedash_savestate_rewind)
{
    // 1. Armed wdPhase == 2 at frame 500, then savestate rewinds to frame 100
    // with EscapeAir -> LandingFallSpecial: must NOT emit a false green hit.
    TimingSlotState st;
    tmResetSlot(st);

    TimingStepInput in = makeTmInput(497, tm::game::kStatusJumpSquat, tm::game::kStatusWait);
    addTmEv(in, tm::game::kStatusWait, tm::game::kStatusJumpSquat);
    tmStepSlot(st, in);
    CHECK_EQ(1, st.wdPhase);

    in = makeTmInput(500, tm::game::kStatusJump, tm::game::kStatusJumpSquat);
    addTmEv(in, tm::game::kStatusJumpSquat, tm::game::kStatusJump);
    tmStepSlot(st, in);
    CHECK_EQ(2, st.wdPhase);
    CHECK_EQ(500, st.wdAirStartFrame);

    in = makeTmInput(100, tm::game::kStatusLandingFallSpecial, tm::game::kStatusJump);
    addTmEv(in, tm::game::kStatusJump, tm::game::kStatusEscapeAir);
    addTmEv(in, tm::game::kStatusEscapeAir, tm::game::kStatusLandingFallSpecial);
    tmStepSlot(st, in);
    CHECK_EQ(0, st.wdPhase);
    CHECK_EQ(0u, st.wavedashHits);
    CHECK_EQ(0u, st.eventCount);
    CHECK_EQ(static_cast<int>(kTmOutcomeNone), static_cast<int>(st.lastOutcome));
    CHECK_EQ(static_cast<int>(kTmPhaseHidden), static_cast<int>(st.view.phase));

    // 2. Armed wdPhase == 2 at frame 500, savestate rewinds to frame 100 while
    // airborne in Jump with no events: wdPhase must clear rather than render
    // negative airElapsed as green.
    tmResetSlot(st);
    in = makeTmInput(500, tm::game::kStatusJump, tm::game::kStatusWait);
    addTmEv(in, tm::game::kStatusWait, tm::game::kStatusJumpSquat);
    addTmEv(in, tm::game::kStatusJumpSquat, tm::game::kStatusJump);
    tmStepSlot(st, in);
    CHECK_EQ(2, st.wdPhase);

    in = makeTmInput(100, tm::game::kStatusJump, tm::game::kStatusJump);
    tmStepSlot(st, in);
    CHECK_EQ(0, st.wdPhase);
    CHECK_EQ(static_cast<int>(kTmPhaseHidden), static_cast<int>(st.view.phase));

    // 3. Armed wdPhase == 3 at frame 501, savestate rewinds to frame 100 with
    // LandingFallSpecial: must NOT grade stale wdPhase == 3.
    tmResetSlot(st);
    in = makeTmInput(500, tm::game::kStatusJump, tm::game::kStatusWait);
    addTmEv(in, tm::game::kStatusWait, tm::game::kStatusJumpSquat);
    addTmEv(in, tm::game::kStatusJumpSquat, tm::game::kStatusJump);
    tmStepSlot(st, in);
    in = makeTmInput(501, tm::game::kStatusEscapeAir, tm::game::kStatusJump);
    addTmEv(in, tm::game::kStatusJump, tm::game::kStatusEscapeAir);
    tmStepSlot(st, in);
    CHECK_EQ(3, st.wdPhase);

    in = makeTmInput(100, tm::game::kStatusLandingFallSpecial, tm::game::kStatusEscapeAir);
    addTmEv(in, tm::game::kStatusEscapeAir, tm::game::kStatusLandingFallSpecial);
    tmStepSlot(st, in);
    CHECK_EQ(0, st.wdPhase);
    CHECK_EQ(0u, st.wavedashHits);
    CHECK_EQ(0u, st.eventCount);

    // 4. Extreme signed frame span (INT_MAX - (-10)) must not overflow to <= 12.
    tmResetSlot(st);
    in = makeTmInput(-10, tm::game::kStatusJump, tm::game::kStatusWait);
    addTmEv(in, tm::game::kStatusWait, tm::game::kStatusJumpSquat);
    addTmEv(in, tm::game::kStatusJumpSquat, tm::game::kStatusJump);
    tmStepSlot(st, in);
    CHECK_EQ(2, st.wdPhase);

    in = makeTmInput(INT_MAX, tm::game::kStatusLandingFallSpecial, tm::game::kStatusJump);
    addTmEv(in, tm::game::kStatusJump, tm::game::kStatusEscapeAir);
    addTmEv(in, tm::game::kStatusEscapeAir, tm::game::kStatusLandingFallSpecial);
    tmStepSlot(st, in);
    CHECK_EQ(0, st.wdPhase);
    CHECK_EQ(0u, st.wavedashHits);
    CHECK_EQ(0u, st.eventCount);

    // 5. Fresh complete 1-frame wavedash on a rewound frame still grades cleanly.
    in = makeTmInput(100, tm::game::kStatusLandingFallSpecial, tm::game::kStatusWait);
    addTmEv(in, tm::game::kStatusWait, tm::game::kStatusJumpSquat);
    addTmEv(in, tm::game::kStatusJumpSquat, tm::game::kStatusJump);
    addTmEv(in, tm::game::kStatusJump, tm::game::kStatusEscapeAir);
    addTmEv(in, tm::game::kStatusEscapeAir, tm::game::kStatusLandingFallSpecial);
    tmStepSlot(st, in);
    CHECK_EQ(1u, st.wavedashHits);
    CHECK_EQ(static_cast<int>(kTmOutcomeHit), static_cast<int>(st.lastOutcome));
    CHECK_EQ(1, st.lastDelta);
}

TEST(fuzzer_edge_cases, flow_course_savestate_frame_rewind)
{
    StageGeometry bf = makeBfGeom();
    FlowCourseState st;
    flowCourseResetAll(st);
    flowCourseSetGeometry(st, bf);

    // 1. Start course on Gate 0 at frame 500, then rewind to frame 100.
    ChallengeFrame in = makeChFrame(500, 0x06, tm::game::kStatusTurnDash);
    in.x = 0.0f;
    addChEv(in, tm::game::kStatusDash, tm::game::kStatusTurnDash);
    CHECK(flowCourseStep(st, in));
    CHECK_EQ(1, st.out.running);
    CHECK_EQ(1, st.out.activeGate);

    in = makeChFrame(100, 0x06, tm::game::kStatusWait);
    in.x = 0.0f;
    CHECK(!flowCourseStep(st, in));
    CHECK_EQ(0u, st.out.currentElapsed);
    CHECK_EQ(0, st.out.running);
    CHECK_EQ(0, st.out.activeGate);

    // 2. Advance through Gates 0..2 starting at frame 500, then rewind to frame
    // 100 while standing in Gate 3: must NOT wrap total or record a fake finish.
    in = makeChFrame(500, 0x06, tm::game::kStatusTurnDash);
    in.x = 0.0f;
    addChEv(in, tm::game::kStatusDash, tm::game::kStatusTurnDash);
    CHECK(flowCourseStep(st, in));

    in = makeChFrame(512, 0x06, tm::game::kStatusLandingFallSpecial);
    in.x = 35.0f;
    in.y = 27.2f;
    addChEv(in, tm::game::kStatusEscapeAir, tm::game::kStatusLandingFallSpecial);
    CHECK(flowCourseStep(st, in));
    CHECK_EQ(2, st.out.activeGate);

    in = makeChFrame(520, 0x06, tm::game::kStatusRun);
    in.x = 10.0f;
    in.vx = 2.0f;
    in.lr = 1.0f;
    flowCourseStep(st, in);
    in = makeChFrame(521, 0x06, tm::game::kStatusJump);
    in.x = 12.0f;
    in.y = 2.0f;
    in.vx = 1.7f;
    in.lr = -1.0f;
    in.airborne = 1;
    addChEv(in, tm::game::kStatusRun, tm::game::kStatusTurnRun);
    addChEv(in, tm::game::kStatusTurnRun, tm::game::kStatusJumpSquat);
    addChEv(in, tm::game::kStatusJumpSquat, tm::game::kStatusJump);
    CHECK(flowCourseStep(st, in));
    CHECK_EQ(static_cast<u8>(kFlowGateEdgeBurst), st.out.activeGate);

    in = makeChFrame(100, 0x06, tm::game::kStatusDash);
    in.x = 60.0f;
    in.vx = 2.1f;
    CHECK(!flowCourseStep(st, in));
    CHECK_EQ(0u, st.out.coursesCompleted);
    CHECK_EQ(0u, st.out.bestCourseFrames);
    CHECK_EQ(0u, st.out.currentElapsed);
    CHECK_EQ(0, st.out.running);
    CHECK_EQ(0, st.out.activeGate);

    // 3. Partial rewind between Gate 0 (500) and Gate 1 (520) back to frame 510
    // resets cleanly instead of letting gateStartFrame exceed in.frame.
    in = makeChFrame(500, 0x06, tm::game::kStatusTurnDash);
    in.x = 0.0f;
    addChEv(in, tm::game::kStatusDash, tm::game::kStatusTurnDash);
    CHECK(flowCourseStep(st, in));
    in = makeChFrame(520, 0x06, tm::game::kStatusLandingFallSpecial);
    in.x = 35.0f;
    in.y = 27.2f;
    addChEv(in, tm::game::kStatusEscapeAir, tm::game::kStatusLandingFallSpecial);
    CHECK(flowCourseStep(st, in));
    CHECK_EQ(2, st.out.activeGate);

    in = makeChFrame(510, 0x06, tm::game::kStatusWait);
    in.x = 0.0f;
    CHECK(!flowCourseStep(st, in));
    CHECK_EQ(0u, st.out.currentElapsed);
    CHECK_EQ(0, st.out.running);
    CHECK_EQ(0, st.out.activeGate);

    // 4. Stale lastRunFrame ahead of a rewound frame must NOT arm rarStage via
    // RunBrake -> TurnRun.
    in = makeChFrame(500, 0x06, tm::game::kStatusRun);
    in.x = 0.0f;
    flowCourseStep(st, in);
    in = makeChFrame(100, 0x06, tm::game::kStatusTurnRun);
    in.x = 0.0f;
    addChEv(in, tm::game::kStatusRunBrake, tm::game::kStatusTurnRun);
    flowCourseStep(st, in);
    CHECK_EQ(0, st.rarStage);

    // 5. Normal forward completion after rewind produces exact elapsed count.
    in = makeChFrame(120, 0x06, tm::game::kStatusTurnDash);
    in.x = 0.0f;
    addChEv(in, tm::game::kStatusDash, tm::game::kStatusTurnDash);
    CHECK(flowCourseStep(st, in));

    in = makeChFrame(130, 0x06, tm::game::kStatusLandingFallSpecial);
    in.x = 35.0f;
    in.y = 27.2f;
    addChEv(in, tm::game::kStatusEscapeAir, tm::game::kStatusLandingFallSpecial);
    CHECK(flowCourseStep(st, in));

    in = makeChFrame(140, 0x06, tm::game::kStatusRun);
    in.x = 10.0f;
    in.vx = 2.0f;
    in.lr = 1.0f;
    flowCourseStep(st, in);
    in = makeChFrame(145, 0x06, tm::game::kStatusJump);
    in.x = 12.0f;
    in.y = 2.0f;
    in.vx = 1.7f;
    in.lr = -1.0f;
    in.airborne = 1;
    addChEv(in, tm::game::kStatusRun, tm::game::kStatusTurnRun);
    addChEv(in, tm::game::kStatusTurnRun, tm::game::kStatusJumpSquat);
    addChEv(in, tm::game::kStatusJumpSquat, tm::game::kStatusJump);
    CHECK(flowCourseStep(st, in));

    in = makeChFrame(160, 0x06, tm::game::kStatusDash);
    in.x = 60.0f;
    in.vx = 2.1f;
    CHECK(flowCourseStep(st, in));
    CHECK_EQ(1u, st.out.coursesCompleted);
    CHECK_EQ(41u, st.out.bestCourseFrames);
    CHECK_EQ(41u, st.out.currentElapsed);
}

TEST(fuzzer_edge_cases, psa_format_wait_outsize_one_and_canary)
{
    char buf[4];

    // outSize == 1 must NUL-terminate buf[0] without touching canary buf[1].
    memcpy(buf, "XYZW", 4);
    psaFormatWait(kPsaWaitNone, 0.0f, buf, 1);
    CHECK_EQ('\0', buf[0]);
    CHECK_EQ('Y', buf[1]);

    memcpy(buf, "XYZW", 4);
    psaFormatWait(kPsaWaitSync, 4.5f, buf, 1);
    CHECK_EQ('\0', buf[0]);
    CHECK_EQ('Y', buf[1]);

    memcpy(buf, "XYZW", 4);
    psaFormatWait(kPsaWaitAsync, 12.0f, buf, 1);
    CHECK_EQ('\0', buf[0]);
    CHECK_EQ('Y', buf[1]);

    memcpy(buf, "XYZW", 4);
    psaFormatWait(99u, 0.0f, buf, 1);
    CHECK_EQ('\0', buf[0]);
    CHECK_EQ('Y', buf[1]);

    // outSize == 2 writes "-" + NUL without touching canary buf[2].
    memcpy(buf, "XYZW", 4);
    psaFormatWait(kPsaWaitNone, 0.0f, buf, 2);
    CHECK_EQ('-', buf[0]);
    CHECK_EQ('\0', buf[1]);
    CHECK_EQ('Z', buf[2]);

    // Non-positive outSize and NULL output leave canary intact and do not crash.
    memcpy(buf, "XYZW", 4);
    psaFormatWait(kPsaWaitNone, 0.0f, buf, 0);
    CHECK_EQ('X', buf[0]);
    psaFormatWait(kPsaWaitNone, 0.0f, buf, -1);
    CHECK_EQ('X', buf[0]);
    psaFormatWait(kPsaWaitSync, 4.5f, buf, -4);
    CHECK_EQ('X', buf[0]);
    psaFormatWait(kPsaWaitNone, 0.0f, NULL, 4);
}
}
