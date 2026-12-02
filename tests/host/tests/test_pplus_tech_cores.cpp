#include <string.h>

#include "extra/pplus_tech_cores.h"
#include "host/test.h"

namespace {
using namespace tm::extra;
using namespace tm::game;

MoonwalkFrameInput makeMwIn(s32 frame, s16 status, float lr, float x, float vx, float sx, float sy)
{
    MoonwalkFrameInput in;
    memset(&in, 0, sizeof(in));
    in.frame = frame;
    in.status = status;
    in.lr = lr;
    in.x = x;
    in.vx = vx;
    in.stickX = sx;
    in.stickY = sy;
    return in;
}

ShieldDropFrameInput makeSdIn(s32 frame, s16 status, u8 onPlat, float sx, float sy)
{
    ShieldDropFrameInput in;
    memset(&in, 0, sizeof(in));
    in.frame = frame;
    in.status = status;
    in.onPlatform = onPlat;
    in.stickX = sx;
    in.stickY = sy;
    return in;
}

EdgeNilFrameInput makeEnIn(s32 frame, s16 status, u8 airborne, float vy, u8 expectedLag = 0)
{
    EdgeNilFrameInput in;
    memset(&in, 0, sizeof(in));
    in.frame = frame;
    in.status = status;
    in.airborne = airborne;
    in.vy = vy;
    in.expectedLandingLag = expectedLag;
    return in;
}

MeteorCancelFrameInput makeMcIn(
    s32 frame,
    s16 status,
    s16 hitlag,
    s16 hitstun,
    u8 meteorFlag)
{
    MeteorCancelFrameInput in;
    memset(&in, 0, sizeof(in));
    in.frame = frame;
    in.status = status;
    in.hitlag = hitlag;
    in.hitstun = hitstun;
    in.airborne = 1;
    in.meteorFlag = meteorFlag;
    return in;
}

bool nearf(float a, float b, float eps = 0.001f)
{
    return tm::math::absf(a - b) <= eps;
}

// =============================================================================
// Core 1: Moonwalk / Sticky Walk / Charlie Walk (4 tests)
// =============================================================================

TEST(pplus_tech_cores, moonwalk_lower_semicircle_backward_slide_and_metrics)
{
    MoonwalkState st;
    moonwalkReset(st);

    CHECK(!moonwalkStep(st, makeMwIn(1, kStatusWait, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f)));
    // Initial forward Dash frames
    CHECK(!moonwalkStep(st, makeMwIn(2, kStatusDash, 1.0f, 1.8f, 1.8f, 1.0f, 0.0f)));
    CHECK(!moonwalkStep(st, makeMwIn(3, kStatusDash, 1.0f, 3.0f, 1.2f, 0.2f, -0.40f)));
    // Sweep backward through lower semicircle (stickY <= -0.375f)
    CHECK(!moonwalkStep(st, makeMwIn(4, kStatusDash, 1.0f, 2.2f, -0.8f, -0.9f, -0.42f)));
    CHECK(!moonwalkStep(st, makeMwIn(5, kStatusDash, 1.0f, 0.6f, -1.6f, -0.95f, -0.40f)));
    CHECK(!moonwalkStep(st, makeMwIn(6, kStatusDash, 1.0f, -0.4f, -1.0f, -0.95f, -0.40f)));

    // Exit Dash to Wait -> emits kMwMoonwalk
    CHECK(moonwalkStep(st, makeMwIn(7, kStatusWait, 1.0f, -0.4f, 0.0f, 0.0f, 0.0f)));
    CHECK_EQ(static_cast<int>(kMwMoonwalk), static_cast<int>(st.lastResult.outcome));
    CHECK_EQ(1, static_cast<int>(st.lastResult.chainCount));
    CHECK_EQ(3, static_cast<int>(st.lastResult.backFrames));
    CHECK_EQ(0, static_cast<int>(st.lastResult.enteredFromTurnDash));
    CHECK(nearf(1.6f, st.lastResult.peakBackVx));
    CHECK(nearf(3.4f, st.lastResult.backDistance));
    CHECK(nearf(-0.42f, st.lastResult.minStickY));
    CHECK_EQ(1u, st.successes);
}

TEST(pplus_tech_cores, sticky_walk_via_turndash_5f_lockout)
{
    MoonwalkState st;
    moonwalkReset(st);

    CHECK(!moonwalkStep(st, makeMwIn(10, kStatusTurnDash, 1.0f, 10.0f, 0.0f, 1.0f, 0.0f)));
    // TurnDash -> Dash with RA-Basic[8] = 5..1 allows immediate backward slide without low stickY.
    MoonwalkFrameInput f1 = makeMwIn(11, kStatusDash, 1.0f, 9.5f, -0.5f, -1.0f, 0.0f);
    f1.raBasic8 = 5;
    CHECK(!moonwalkStep(st, f1));

    MoonwalkFrameInput f2 = makeMwIn(12, kStatusDash, 1.0f, 8.1f, -1.4f, -1.0f, 0.0f);
    f2.raBasic8 = 4;
    CHECK(!moonwalkStep(st, f2));

    CHECK(moonwalkStep(st, makeMwIn(13, kStatusWait, 1.0f, 8.1f, 0.0f, 0.0f, 0.0f)));
    CHECK_EQ(static_cast<int>(kMwStickyWalk), static_cast<int>(st.lastResult.outcome));
    CHECK_EQ(1, static_cast<int>(st.lastResult.enteredFromTurnDash));
    CHECK_EQ(2, static_cast<int>(st.lastResult.backFrames));
    CHECK(nearf(1.4f, st.lastResult.peakBackVx));
}

TEST(pplus_tech_cores, charlie_walk_consecutive_moonwalk_chain)
{
    MoonwalkState st;
    moonwalkReset(st);

    // Moonwalk 1: frames 1..4, finishes frame 5
    CHECK(!moonwalkStep(st, makeMwIn(1, kStatusDash, 1.0f, 0.0f, 1.0f, 1.0f, 0.0f)));
    CHECK(!moonwalkStep(st, makeMwIn(2, kStatusDash, 1.0f, -0.5f, -0.9f, -0.9f, -0.45f)));
    CHECK(!moonwalkStep(st, makeMwIn(3, kStatusDash, 1.0f, -1.6f, -1.1f, -0.9f, -0.45f)));
    CHECK(moonwalkStep(st, makeMwIn(4, kStatusWait, 1.0f, -1.6f, 0.0f, 0.0f, 0.0f)));
    CHECK_EQ(static_cast<int>(kMwMoonwalk), static_cast<int>(st.lastResult.outcome));
    CHECK_EQ(1, static_cast<int>(st.lastResult.chainCount));

    // Moonwalk 2 starts 4 frames later (frame 8 <= 4 + 8) and lasts 6 frames -> Charlie Walk!
    CHECK(!moonwalkStep(st, makeMwIn(8, kStatusDash, 1.0f, -1.6f, 1.0f, 1.0f, 0.0f)));
    CHECK(!moonwalkStep(st, makeMwIn(9, kStatusDash, 1.0f, -2.5f, -0.9f, -0.9f, -0.50f)));
    CHECK(!moonwalkStep(st, makeMwIn(10, kStatusDash, 1.0f, -3.7f, -1.2f, -0.9f, -0.50f)));
    CHECK(!moonwalkStep(st, makeMwIn(11, kStatusDash, 1.0f, -5.0f, -1.3f, -0.9f, -0.50f)));
    CHECK(!moonwalkStep(st, makeMwIn(12, kStatusDash, 1.0f, -6.2f, -1.2f, -0.9f, -0.50f)));
    CHECK(moonwalkStep(st, makeMwIn(13, kStatusWait, 1.0f, -6.2f, 0.0f, 0.0f, 0.0f)));
    CHECK_EQ(static_cast<int>(kMwCharlieWalk), static_cast<int>(st.lastResult.outcome));
    CHECK_EQ(2, static_cast<int>(st.lastResult.chainCount));
}

TEST(pplus_tech_cores, moonwalk_fail_turndash_above_threshold_and_hitstun_abort)
{
    MoonwalkState st;
    moonwalkReset(st);

    CHECK(!moonwalkStep(st, makeMwIn(1, kStatusDash, 1.0f, 0.0f, 1.5f, 1.0f, 0.0f)));
    // Pull back above -0.375f -> triggers TurnDash failure diagnostic
    CHECK(moonwalkStep(st, makeMwIn(2, kStatusTurnDash, 1.0f, 1.5f, 0.5f, -0.8f, -0.30f)));
    CHECK_EQ(static_cast<int>(kMwFailTurnDash), static_cast<int>(st.lastResult.outcome));
    CHECK_EQ(0u, st.successes);
    CHECK_EQ(1u, st.attempts);

    // Hitstun during an active backward slide aborts cleanly without emitting.
    CHECK(!moonwalkStep(st, makeMwIn(10, kStatusDash, 1.0f, 0.0f, 1.0f, 1.0f, 0.0f)));
    CHECK(!moonwalkStep(st, makeMwIn(11, kStatusDash, 1.0f, -1.0f, -1.0f, -0.9f, -0.45f)));
    MoonwalkFrameInput hit = makeMwIn(12, kStatusDamage, 1.0f, -1.5f, -2.0f, 0.0f, 0.0f);
    hit.hitstun = 15;
    CHECK(!moonwalkStep(st, hit));
    CHECK_EQ(0u, st.successes);
    CHECK_EQ(1u, st.attempts);
}

// =============================================================================
// Core 2: UCF Shield Drop & Shai Drop (4 tests)
// =============================================================================

TEST(pplus_tech_cores, ucf_rim_math_and_4frame_boundary)
{
    CHECK(!sdUcfWindowActive(3, 0.68f, -0.68f));
    CHECK(sdUcfWindowActive(4, 0.68f, -0.68f));
    CHECK(sdUcfWindowActive(4, -0.68f, -0.68f));
    // Inner stick (0.3, -0.68): (0.425)^2 + (0.805)^2 = 0.82865 < 1.0
    CHECK(!sdUcfWindowActive(4, 0.30f, -0.68f));
    CHECK(!sdUcfWindowActive(8, 0.0f, -0.68f));
}

TEST(pplus_tech_cores, shield_drop_base_vs_axe_ucf_and_frame1_aerial)
{
    ShieldDropState st;
    shieldDropReset(st);

    // Base straight-down shield drop (no UCF)
    CHECK(!shieldDropStep(st, makeSdIn(1, kStatusGuardOn, 1, 0.0f, 0.0f)));
    CHECK(!shieldDropStep(st, makeSdIn(2, kStatusGuard, 1, 0.0f, 0.0f)));
    ShieldDropFrameInput dropBase = makeSdIn(3, kStatusPass, 1, 0.0f, -0.72f);
    dropBase.airborne = 1;
    CHECK(shieldDropStep(st, dropBase));
    CHECK_EQ(static_cast<int>(kSdSuccessBase), static_cast<int>(st.lastResult.outcome));
    CHECK_EQ(0, static_cast<int>(st.lastResult.ucfActive));
    CHECK_EQ(2, static_cast<int>(st.lastResult.dropDelayFrames));

    // Frame-1 shield-drop aerial on frame 4
    ShieldDropFrameInput air1 = makeSdIn(4, kStatusAttackAir, 0, 0.0f, -0.72f);
    air1.airborne = 1;
    CHECK(!shieldDropStep(st, air1));
    CHECK_EQ(1, static_cast<int>(st.lastResult.aerialDelayFrames));

    // UCF 2.1 Axe-Method shield drop (4 frames on right X side + rim notch -0.68f)
    shieldDropReset(st);
    CHECK(!shieldDropStep(st, makeSdIn(10, kStatusGuardOn, 1, 0.85f, 0.0f)));
    CHECK(!shieldDropStep(st, makeSdIn(11, kStatusGuard, 1, 0.85f, -0.10f)));
    CHECK(!shieldDropStep(st, makeSdIn(12, kStatusGuard, 1, 0.80f, -0.35f)));
    CHECK(!shieldDropStep(st, makeSdIn(13, kStatusGuard, 1, 0.72f, -0.60f)));
    ShieldDropFrameInput dropUcf = makeSdIn(14, kStatusPass, 1, 0.68f, -0.68f);
    dropUcf.airborne = 1;
    CHECK(shieldDropStep(st, dropUcf));
    CHECK_EQ(static_cast<int>(kSdSuccessAxeUcf), static_cast<int>(st.lastResult.outcome));
    CHECK_EQ(1, static_cast<int>(st.lastResult.ucfActive));
    CHECK(nearf(-0.68f, st.lastResult.stickYAtDrop));
}

TEST(pplus_tech_cores, shai_drop_from_dash_and_shieldstun_flag)
{
    ShieldDropState st;
    shieldDropReset(st);

    // Shai Drop: Dash -> GuardOn (2f) -> Pass
    CHECK(!shieldDropStep(st, makeSdIn(1, kStatusDash, 1, 1.0f, 0.0f)));
    CHECK(!shieldDropStep(st, makeSdIn(2, kStatusGuardOn, 1, 0.6f, -0.4f)));
    CHECK(!shieldDropStep(st, makeSdIn(3, kStatusGuardOn, 1, 0.3f, -0.65f)));
    ShieldDropFrameInput shai = makeSdIn(4, kStatusPass, 1, 0.0f, -0.75f);
    shai.airborne = 1;
    CHECK(shieldDropStep(st, shai));
    CHECK_EQ(static_cast<int>(kSdSuccessShai), static_cast<int>(st.lastResult.outcome));
    CHECK_EQ(0, static_cast<int>(st.lastResult.fromShieldStun));

    // Shield-drop out of shieldstun sets fromShieldStun = 1
    shieldDropReset(st);
    CHECK(!shieldDropStep(st, makeSdIn(10, kStatusGuard, 1, 0.0f, 0.0f)));
    CHECK(!shieldDropStep(st, makeSdIn(11, kStatusGuardDamage, 1, 0.0f, 0.0f)));
    CHECK(!shieldDropStep(st, makeSdIn(12, kStatusGuard, 1, 0.0f, -0.50f)));
    ShieldDropFrameInput stunDrop = makeSdIn(13, kStatusPass, 1, 0.0f, -0.72f);
    stunDrop.airborne = 1;
    CHECK(shieldDropStep(st, stunDrop));
    CHECK_EQ(static_cast<int>(kSdSuccessBase), static_cast<int>(st.lastResult.outcome));
    CHECK_EQ(1, static_cast<int>(st.lastResult.fromShieldStun));
}

TEST(pplus_tech_cores, shield_drop_fail_spotdodge_roll_and_guardoff)
{
    ShieldDropState st;
    shieldDropReset(st);

    // Spotdodge fail on platform
    CHECK(!shieldDropStep(st, makeSdIn(1, kStatusGuard, 1, 0.0f, 0.0f)));
    CHECK(shieldDropStep(st, makeSdIn(2, kStatusEscape, 1, 0.0f, -0.85f)));
    CHECK_EQ(static_cast<int>(kSdFailSpotdodge), static_cast<int>(st.lastResult.outcome));

    // Roll fail on platform
    CHECK(!shieldDropStep(st, makeSdIn(10, kStatusGuard, 1, 0.5f, 0.0f)));
    CHECK(shieldDropStep(st, makeSdIn(11, kStatusEscapeF, 1, 0.7f, -0.55f)));
    CHECK_EQ(static_cast<int>(kSdFailRoll), static_cast<int>(st.lastResult.outcome));

    // GuardOff fail on platform
    CHECK(!shieldDropStep(st, makeSdIn(20, kStatusGuard, 1, 0.0f, 0.0f)));
    CHECK(shieldDropStep(st, makeSdIn(21, kStatusGuardOff, 1, 0.0f, -0.60f)));
    CHECK_EQ(static_cast<int>(kSdFailGuardOff), static_cast<int>(st.lastResult.outcome));

    // Grounded (onPlatform == 0) never emits
    const u32 prevAttempts = st.attempts;
    CHECK(!shieldDropStep(st, makeSdIn(30, kStatusGuard, 0, 0.0f, 0.0f)));
    CHECK(!shieldDropStep(st, makeSdIn(31, kStatusEscape, 0, 0.0f, -0.90f)));
    CHECK_EQ(prevAttempts, st.attempts);
}

// =============================================================================
// Core 3: Edge Cancel, Teeter Cancel, Taunt Cancel & NIL (4 tests)
// =============================================================================

TEST(pplus_tech_cores, edge_cancel_aerial_waveland_and_landing_lag_saved)
{
    EdgeNilState st;
    edgeNilReset(st);

    // LandingAttackAir (expectedLag = 12) -> Fall on frame 4 after 3 lag frames
    CHECK(!edgeNilStep(st, makeEnIn(1, kStatusLandingAttackAir, 0, 0.0f, 12)));
    CHECK(!edgeNilStep(st, makeEnIn(2, kStatusLandingAttackAir, 0, 0.0f, 12)));
    CHECK(!edgeNilStep(st, makeEnIn(3, kStatusLandingAttackAir, 0, 0.0f, 12)));
    CHECK(edgeNilStep(st, makeEnIn(4, kStatusFall, 1, -0.1f, 0)));
    CHECK_EQ(static_cast<int>(kEnEdgeCancelAerial), static_cast<int>(st.lastResult.outcome));
    CHECK_EQ(3, static_cast<int>(st.lastResult.lagFramesSpent));
    CHECK_EQ(9, static_cast<int>(st.lastResult.lagFramesSaved));
    CHECK_EQ(static_cast<int>(kStatusLandingAttackAir), static_cast<int>(st.lastResult.sourceStatus));

    // LandingFallSpecial (default waveland 10f) -> Fall after 2 lag frames
    CHECK(!edgeNilStep(st, makeEnIn(10, kStatusLandingFallSpecial, 0, 0.0f, 0)));
    CHECK(!edgeNilStep(st, makeEnIn(11, kStatusLandingFallSpecial, 0, 0.0f, 0)));
    CHECK(edgeNilStep(st, makeEnIn(12, kStatusFall, 1, -0.1f, 0)));
    CHECK_EQ(static_cast<int>(kEnEdgeCancelWaveland), static_cast<int>(st.lastResult.outcome));
    CHECK_EQ(2, static_cast<int>(st.lastResult.lagFramesSpent));
    CHECK_EQ(8, static_cast<int>(st.lastResult.lagFramesSaved));
    CHECK_EQ(2u, st.edgeCancels);
}

TEST(pplus_tech_cores, teeter_cancel_and_taunt_cancel)
{
    EdgeNilState st;
    edgeNilReset(st);

    // Teeter cancel from aerial landing lag
    CHECK(!edgeNilStep(st, makeEnIn(1, kStatusLandingAttackAir, 0, 0.0f, 10)));
    CHECK(!edgeNilStep(st, makeEnIn(2, kStatusLandingAttackAir, 0, 0.0f, 10)));
    CHECK(edgeNilStep(st, makeEnIn(3, kStatusOttoto, 0, 0.0f, 0)));
    CHECK_EQ(static_cast<int>(kEnTeeterCancel), static_cast<int>(st.lastResult.outcome));
    CHECK_EQ(8, static_cast<int>(st.lastResult.lagFramesSaved));
    CHECK_EQ(1u, st.teeterCancels);

    // Taunt cancel from Dash -> Appeal -> Ottoto
    CHECK(!edgeNilStep(st, makeEnIn(10, kStatusDash, 0, 0.0f, 0)));
    CHECK(!edgeNilStep(st, makeEnIn(11, kStatusAppeal, 0, 0.0f, 0)));
    CHECK(edgeNilStep(st, makeEnIn(12, kStatusOttoto, 0, 0.0f, 0)));
    CHECK_EQ(static_cast<int>(kEnTauntCancel), static_cast<int>(st.lastResult.outcome));
    CHECK_EQ(static_cast<int>(kStatusAppeal), static_cast<int>(st.lastResult.sourceStatus));
    CHECK_EQ(1u, st.tauntCancels);

    // Standing Wait -> Appeal -> Ottoto is NOT a taunt cancel
    CHECK(!edgeNilStep(st, makeEnIn(20, kStatusWait, 0, 0.0f, 0)));
    CHECK(!edgeNilStep(st, makeEnIn(21, kStatusAppeal, 0, 0.0f, 0)));
    CHECK(!edgeNilStep(st, makeEnIn(22, kStatusOttoto, 0, 0.0f, 0)));
    CHECK_EQ(1u, st.tauntCancels);
}

TEST(pplus_tech_cores, no_impact_land_success_and_near_miss_margin)
{
    EdgeNilState st;
    edgeNilReset(st);

    // Successful NIL: Fall with vy = -0.85f (> -1.0f) -> Wait
    CHECK(!edgeNilStep(st, makeEnIn(1, kStatusFall, 1, -0.85f, 0)));
    CHECK(edgeNilStep(st, makeEnIn(2, kStatusWait, 0, 0.0f, 0)));
    CHECK_EQ(static_cast<int>(kEnNoImpactLand), static_cast<int>(st.lastResult.outcome));
    CHECK(nearf(-0.85f, st.lastResult.vyAtLand));
    CHECK(nearf(0.15f, st.lastResult.nilMargin));
    CHECK_EQ(1u, st.nils);

    // Near-miss NIL: Fall with vy = -1.12f (in [-1.45, -1.0]) -> Landing
    CHECK(!edgeNilStep(st, makeEnIn(10, kStatusFall, 1, -1.12f, 0)));
    CHECK(edgeNilStep(st, makeEnIn(11, kStatusLanding, 0, 0.0f, 4)));
    CHECK_EQ(static_cast<int>(kEnMissNilNear), static_cast<int>(st.lastResult.outcome));
    CHECK(nearf(-1.12f, st.lastResult.vyAtLand));
    CHECK(nearf(-0.12f, st.lastResult.nilMargin));
    CHECK_EQ(1u, st.nils);
}

TEST(pplus_tech_cores, attack_air_landing_never_misclassified_as_nil)
{
    EdgeNilState st;
    edgeNilReset(st);

    // AttackAir (0x33) autocancelling with gentle vy must NOT emit NIL or near-miss NIL.
    CHECK(!edgeNilStep(st, makeEnIn(1, kStatusAttackAir, 1, -0.50f, 0)));
    CHECK(!edgeNilStep(st, makeEnIn(2, kStatusLanding, 0, 0.0f, 4)));
    CHECK(!edgeNilStep(st, makeEnIn(5, kStatusAttackAir, 1, -0.50f, 0)));
    CHECK(!edgeNilStep(st, makeEnIn(6, kStatusWait, 0, 0.0f, 0)));
    CHECK_EQ(0u, st.nils);
}

// =============================================================================
// Core 4: Meteor Cancel (4 tests)
// =============================================================================

TEST(pplus_tech_cores, meteor_cancel_frame_perfect_jump_and_upb_after_16f_delay)
{
    MeteorCancelState st;
    meteorCancelReset(st);

    s32 f = 1;
    // 4 hitlag frames (timer stays frozen at 16)
    for (int i = 0; i < 4; i++, f++)
    {
        CHECK(!meteorCancelStep(st, makeMcIn(f, kStatusDamageFly, static_cast<s16>(4 - i), 30, 1)));
    }
    CHECK_EQ(16, static_cast<int>(st.delayRemaining));

    // 16 non-hitlag frames in DamageFly
    for (int i = 0; i < 16; i++, f++)
    {
        CHECK(!meteorCancelStep(st, makeMcIn(f, kStatusDamageFly, 0, static_cast<s16>(30 - i), 1)));
    }
    CHECK_EQ(0, static_cast<int>(st.delayRemaining));

    // Frame 17: JumpAerial with hitstun = 14 -> frame-perfect Jump meteor cancel
    CHECK(meteorCancelStep(st, makeMcIn(f, kStatusJumpAerial, 0, 14, 1)));
    CHECK_EQ(static_cast<int>(kMcSuccessJump), static_cast<int>(st.lastResult.outcome));
    CHECK_EQ(1, static_cast<int>(st.lastResult.cancelFrame));
    CHECK_EQ(14, static_cast<int>(st.lastResult.hitstunSaved));
    CHECK_EQ(0, static_cast<int>(st.lastResult.belowTumble));

    // Repeat for SpecialHi (Up-B) cancel
    meteorCancelReset(st);
    f = 100;
    for (int i = 0; i < 16; i++, f++)
    {
        CHECK(!meteorCancelStep(st, makeMcIn(f, kStatusDamageFly, 0, static_cast<s16>(28 - i), 1)));
    }
    CHECK(meteorCancelStep(st, makeMcIn(f, kStatusSpecialHi, 0, 12, 1)));
    CHECK_EQ(static_cast<int>(kMcSuccessUpB), static_cast<int>(st.lastResult.outcome));
    CHECK_EQ(1, static_cast<int>(st.lastResult.cancelFrame));
    CHECK_EQ(12, static_cast<int>(st.lastResult.hitstunSaved));
}

TEST(pplus_tech_cores, meteor_cancel_below_tumble_damage_air_and_wallbounce_preservation)
{
    MeteorCancelState st;
    meteorCancelReset(st);

    s32 f = 1;
    // Below-tumble DamageAir (0x44) for 8 frames, wall bounce (0x47) for 4 frames, then 4 more frames
    for (int i = 0; i < 8; i++, f++)
    {
        CHECK(!meteorCancelStep(st, makeMcIn(f, kStatusDamageAir, 0, static_cast<s16>(24 - i), 1)));
    }
    for (int i = 0; i < 4; i++, f++)
    {
        CHECK(!meteorCancelStep(st, makeMcIn(f, kMcStatusWallBounce, 0, static_cast<s16>(16 - i), 1)));
    }
    for (int i = 0; i < 4; i++, f++)
    {
        CHECK(!meteorCancelStep(st, makeMcIn(f, kStatusDamageAir, 0, static_cast<s16>(12 - i), 1)));
    }
    // Countdown preserved across wall bounce -> opens right on frame 17!
    CHECK(meteorCancelStep(st, makeMcIn(f, kStatusFly, 0, 8, 1)));
    CHECK_EQ(static_cast<int>(kMcSuccessJump), static_cast<int>(st.lastResult.outcome));
    CHECK_EQ(1, static_cast<int>(st.lastResult.belowTumble));
    CHECK_EQ(1, static_cast<int>(st.lastResult.hitWallBounce));
    CHECK_EQ(1, static_cast<int>(st.lastResult.cancelFrame));
    CHECK_EQ(8, static_cast<int>(st.lastResult.hitstunSaved));
}

TEST(pplus_tech_cores, meteor_cancel_early_press_40f_lockout_diagnostic)
{
    MeteorCancelState st;
    meteorCancelReset(st);

    s32 f = 1;
    for (int i = 0; i < 11; i++, f++)
    {
        CHECK(!meteorCancelStep(st, makeMcIn(f, kStatusDamageFly, 0, static_cast<s16>(40 - i), 1)));
    }

    // Non-hitlag frame 12 (4 frames early): Jump trigger -> early lockout diagnostic!
    MeteorCancelFrameInput early = makeMcIn(f++, kStatusDamageFly, 0, 29, 1);
    early.triggerButtons = kMcBtnJump;
    CHECK(meteorCancelStep(st, early));
    CHECK_EQ(static_cast<int>(kMcFailEarlyLockout), static_cast<int>(st.lastResult.outcome));
    CHECK_EQ(4, static_cast<int>(st.lastResult.earlyByFrames));
    CHECK_EQ(1, static_cast<int>(st.lockedOut));
    CHECK_EQ(40, static_cast<int>(st.lockoutRemaining));

    // Also verify Up+B early trigger on frame 12
    meteorCancelReset(st);
    f = 50;
    for (int i = 0; i < 11; i++, f++)
    {
        CHECK(!meteorCancelStep(st, makeMcIn(f, kStatusDamageFly, 0, static_cast<s16>(40 - i), 1)));
    }
    MeteorCancelFrameInput earlyUpB = makeMcIn(f++, kStatusDamageFly, 0, 29, 1);
    earlyUpB.triggerButtons = kMcBtnSpecial;
    earlyUpB.stickY = 0.60f;
    CHECK(meteorCancelStep(st, earlyUpB));
    CHECK_EQ(static_cast<int>(kMcFailEarlyLockout), static_cast<int>(st.lastResult.outcome));
    CHECK_EQ(4, static_cast<int>(st.lastResult.earlyByFrames));
    CHECK_EQ(40, static_cast<int>(st.lockoutRemaining));
}

TEST(pplus_tech_cores, meteor_cancel_non_meteor_hit_and_expired_ko)
{
    MeteorCancelState st;
    meteorCancelReset(st);

    // Non-meteor hit (meteorFlag == 0) never arms
    for (s32 f = 1; f <= 20; f++)
    {
        CHECK(!meteorCancelStep(st, makeMcIn(f, kStatusDamageFly, 0, 25, 0)));
    }
    CHECK_EQ(0, static_cast<int>(st.active));
    CHECK(!meteorCancelStep(st, makeMcIn(21, kStatusDead, 0, 0, 0)));
    CHECK_EQ(0u, st.attempts);

    // Meteor hit that reaches Dead (0xBD) emits kMcFailExpired
    CHECK(!meteorCancelStep(st, makeMcIn(30, kStatusDamageFly, 0, 30, 1)));
    CHECK_EQ(1, static_cast<int>(st.active));
    CHECK(meteorCancelStep(st, makeMcIn(31, kStatusDead, 0, 0, 1)));
    CHECK_EQ(static_cast<int>(kMcFailExpired), static_cast<int>(st.lastResult.outcome));
    CHECK_EQ(1u, st.attempts);
    CHECK_EQ(0u, st.successes);
}

TEST(pplus_tech_cores, live_delay_open_frames_single_attempt_and_same_frame_edge_nil)
{
    // 1. Live LA-Basic[57] delay tracks late cancelFrame accurately (cancelFrame == 3 on 2f-late cancel).
    MeteorCancelState mc;
    meteorCancelReset(mc);
    s32 f = 1;
    for (int i = 15; i >= 0; i--, f++)
    {
        MeteorCancelFrameInput in = makeMcIn(f, kStatusDamageFly, 0, 35, 1);
        in.hasLiveDelay = 1;
        in.laBasic57 = i;
        CHECK(!meteorCancelStep(mc, in));
    }
    // 2 extra open frames in DamageFly with laBasic57 == 0 -> openFrames reaches 2 -> cancelFrame == 3.
    for (int i = 0; i < 2; i++, f++)
    {
        MeteorCancelFrameInput in = makeMcIn(f, kStatusDamageFly, 0, 18, 1);
        in.hasLiveDelay = 1;
        in.laBasic57 = 0;
        CHECK(!meteorCancelStep(mc, in));
    }
    MeteorCancelFrameInput cancelIn = makeMcIn(f++, kStatusJumpAerial, 0, 16, 1);
    cancelIn.hasLiveDelay = 1;
    cancelIn.laBasic57 = 0;
    CHECK(meteorCancelStep(mc, cancelIn));
    CHECK_EQ(static_cast<int>(kMcSuccessJump), static_cast<int>(mc.lastResult.outcome));
    CHECK_EQ(3, static_cast<int>(mc.lastResult.cancelFrame));

    // 2. Early lockout followed by KO must count as 1 attempt, not 2.
    meteorCancelReset(mc);
    f = 50;
    for (int i = 0; i < 11; i++, f++)
    {
        CHECK(!meteorCancelStep(mc, makeMcIn(f, kStatusDamageFly, 0, 35, 1)));
    }
    MeteorCancelFrameInput early = makeMcIn(f++, kStatusDamageFly, 0, 24, 1);
    early.triggerButtons = kMcBtnJump;
    CHECK(meteorCancelStep(mc, early));
    CHECK_EQ(1u, mc.attempts);
    CHECK(meteorCancelStep(mc, makeMcIn(f++, kStatusDead, 0, 0, 1)));
    CHECK_EQ(static_cast<int>(kMcFailExpired), static_cast<int>(mc.lastResult.outcome));
    CHECK_EQ(1u, mc.attempts);

    // 3. Same-frame buffered NIL (Fall -> Wait -> Dash in events[]) and 0-frame Edge Cancel.
    EdgeNilState en;
    edgeNilReset(en);
    CHECK(!edgeNilStep(en, makeEnIn(1, kStatusFall, 1, -0.80f, 0)));
    EdgeNilFrameInput nilDash = makeEnIn(2, kStatusDash, 0, 0.0f, 0);
    nilDash.eventCount = 2;
    nilDash.events[0].prev = kStatusFall;
    nilDash.events[0].status = kStatusWait;
    nilDash.events[1].prev = kStatusWait;
    nilDash.events[1].status = kStatusDash;
    CHECK(edgeNilStep(en, nilDash));
    CHECK_EQ(static_cast<int>(kEnNoImpactLand), static_cast<int>(en.lastResult.outcome));
    CHECK_EQ(1u, en.nils);

    EdgeNilFrameInput zeroEc = makeEnIn(10, kStatusFall, 1, -0.1f, 12);
    zeroEc.eventCount = 2;
    zeroEc.events[0].prev = kStatusAttackAir;
    zeroEc.events[0].status = kStatusLandingAttackAir;
    zeroEc.events[1].prev = kStatusLandingAttackAir;
    zeroEc.events[1].status = kStatusFall;
    CHECK(edgeNilStep(en, zeroEc));
    CHECK_EQ(static_cast<int>(kEnEdgeCancelAerial), static_cast<int>(en.lastResult.outcome));
    CHECK_EQ(0, static_cast<int>(en.lastResult.lagFramesSpent));
    CHECK_EQ(12, static_cast<int>(en.lastResult.lagFramesSaved));
}
}
