// Host unit tests for compact stage-aware DI trajectory physics core
// (src/extra/di_stage_physics_core.h) and Dream Land Whispy wind lock +
// Randall/Smashville target-frame verification (src/extra/stage_options_logic.h).
#include <math.h>
#include <string.h>

#include "extra/di_stage_physics_core.h"
#include "extra/stage_options_logic.h"
#include "host/test.h"

namespace {
    using namespace tm;
    using namespace tm::extra;

    // Minimal P+ free-flight stepper matching di_display.cpp::step (decay 0.051).
    struct SimpleFlight {
        float x, y;
        float vx, vy;
        float g;
        float wx;
        float accel;
        float maxFall;
    };

    void stepFlight(SimpleFlight& s, const DiWhispyWind* wind)
    {
        float len = diStageSqrt(s.vx * s.vx + s.vy * s.vy);
        float k = len > kDiStageDecay ? (len - kDiStageDecay) / len : 0.0f;
        s.vx *= k;
        s.vy *= k;
        s.g += s.accel;
        if (s.g < -s.maxFall) s.g = -s.maxFall;
        if (wind != NULL)
        {
            diStepWhispyWindX(*wind, s.x, s.y, s.wx);
        }
        s.x += s.vx + s.wx;
        s.y += s.vy + s.g;
    }

    SimpleFlight makeFoxFlight(float x, float y, float vx, float vy)
    {
        SimpleFlight s;
        s.x = x;
        s.y = y;
        s.vx = vx;
        s.vy = vy;
        s.g = 0.0f;
        s.wx = 0.0f;
        s.accel = -0.23f;
        s.maxFall = 2.8f;
        return s;
    }
}

// ---- 1. Dream Land Whispy Wind Trajectories --------------------------------

TEST(di_stage_physics, whispy_wind_accel_states_hazards_off_and_trajectories)
{
    // Verified P+ 3.2.1b STDT[20] force = 0.07 at 10 deg (+X) / 170 deg (-X).
    const float expectedAx = 0.07f * kDiWhispyCos10;
    const float expectedAy = 0.07f * kDiWhispySin10;

    float ax = 0.0f, ay = 0.0f;
    CHECK(diWhispyWindAccel(kWhispyStateBlowRight, false, ax, ay));
    CHECK_NEAR(expectedAx, ax, 1.0e-5f);
    CHECK_NEAR(expectedAy, ay, 1.0e-5f);
    CHECK_NEAR(0.07f, diStageSqrt(ax * ax + ay * ay), 1.0e-5f);
    CHECK_NEAR(expectedAx, diWhispyWindAccelX(kWhispyStateBlowRight, false), 1.0e-5f);

    CHECK(diWhispyWindAccel(kWhispyStateBlowLeft, false, ax, ay));
    CHECK_NEAR(-expectedAx, ax, 1.0e-5f);
    CHECK_NEAR(expectedAy, ay, 1.0e-5f);
    CHECK_NEAR(-expectedAx, diWhispyWindAccelX(kWhispyStateBlowLeft, false), 1.0e-5f);

    // Idle, prep, recovery, shake, and reseed states produce zero wind.
    static const u8 kInactiveStates[] = {
        kWhispyStateWait0, kWhispyStateWait1, kWhispyStatePrepRight, kWhispyStatePrepLeft,
        kWhispyStateEndRight, kWhispyStateEndLeft, kWhispyStateShake, kWhispyStateReseed
    };
    for (u32 i = 0; i < sizeof(kInactiveStates) / sizeof(kInactiveStates[0]); i++)
    {
        CHECK(!diWhispyWindAccel(kInactiveStates[i], false, ax, ay));
        CHECK_NEAR(0.0f, ax, 1.0e-6f);
        CHECK_NEAR(0.0f, ay, 1.0e-6f);
        CHECK_NEAR(0.0f, diWhispyWindAccelX(kInactiveStates[i], false), 1.0e-6f);
    }

    // Hazards OFF (STDT[21]) always yields 0.0f even if state bytes read 4 or 5.
    CHECK(!diWhispyWindAccel(kWhispyStateBlowRight, true, ax, ay));
    CHECK_NEAR(0.0f, diWhispyWindAccelX(kWhispyStateBlowRight, true), 1.0e-6f);
    CHECK(!diWhispyWindAccel(kWhispyStateBlowLeft, true, ax, ay));
    CHECK_NEAR(0.0f, diWhispyWindAccelX(kWhispyStateBlowLeft, true), 1.0e-6f);

    // Spatial STDT[20] wind box: [0, +76] x [-10, 40] BlowRight, [-76, 0] x [-10, 40] BlowLeft.
    DiWhispyWind wRight;
    initDiWhispyWind(wRight, kWhispyStateBlowRight, false);
    CHECK(diWhispyInBounds(wRight, 38.0f, 15.0f));
    CHECK(!diWhispyInBounds(wRight, -10.0f, 15.0f)); // behind Whispy
    CHECK(!diWhispyInBounds(wRight, 80.0f, 15.0f));  // past +76 span
    CHECK(!diWhispyInBounds(wRight, 38.0f, 45.0f));  // above +40 maxY
    CHECK(!diWhispyInBounds(wRight, 38.0f, -15.0f)); // below -10 minY

    DiWhispyWind wLeft;
    initDiWhispyWind(wLeft, kWhispyStateBlowLeft, false);
    CHECK(diWhispyInBounds(wLeft, -38.0f, 15.0f));
    CHECK(!diWhispyInBounds(wLeft, 10.0f, 15.0f));
    CHECK(!diWhispyInBounds(wLeft, -80.0f, 15.0f));

    // Trajectory comparison: BlowRight pushes right, BlowLeft pulls left, idle & HazOff match baseline.
    DiWhispyWind wIdle, wHazOff;
    initDiWhispyWind(wIdle, kWhispyStateWait0, false);
    initDiWhispyWind(wHazOff, kWhispyStateBlowRight, true);
    wRight.useBounds = false;
    wLeft.useBounds = false;

    SimpleFlight fBase = makeFoxFlight(10.0f, 20.0f, 3.0f, 3.0f);
    SimpleFlight fIdle = fBase;
    SimpleFlight fHazOff = fBase;
    SimpleFlight fRight = fBase;
    SimpleFlight fLeft = fBase;

    for (int f = 0; f < 50; f++)
    {
        stepFlight(fBase, NULL);
        stepFlight(fIdle, &wIdle);
        stepFlight(fHazOff, &wHazOff);
        stepFlight(fRight, &wRight);
        stepFlight(fLeft, &wLeft);
    }
    CHECK_NEAR(fBase.x, fIdle.x, 1.0e-5f);
    CHECK_NEAR(fBase.x, fHazOff.x, 1.0e-5f);
    CHECK(fRight.x > fBase.x + 35.0f);
    CHECK(fLeft.x < fBase.x - 35.0f);
    CHECK_NEAR(fRight.x - fBase.x, fBase.x - fLeft.x, 1.0e-3f);

    // Velocity cap at maxSpeedX (1.8) and decay after exiting wind box.
    wRight.useBounds = true;
    float wx = 0.0f;
    for (int f = 0; f < 60; f++)
    {
        CHECK(diStepWhispyWindX(wRight, 20.0f, 10.0f, wx));
    }
    CHECK_NEAR(kWhispyWindMaxSpeed, wx, 1.0e-5f);
    // Stepping outside box decays wx linearly to 0.
    for (int f = 0; f < 50; f++)
    {
        CHECK(!diStepWhispyWindX(wRight, 120.0f, 10.0f, wx));
    }
    CHECK_NEAR(0.0f, wx, 1.0e-6f);

    // NaN safety.
    float zero = 0.0f;
    float nanVal = zero / zero;
    wx = nanVal;
    CHECK(!diStepWhispyWindX(wRight, nanVal, 0.0f, wx));
    CHECK(math::isFinitef(wx));
    CHECK_NEAR(0.0f, wx, 1.0e-6f);
}

// ---- 2. Moving Platform Swept Landing (Smashville & FoD) -------------------

TEST(di_stage_physics, moving_platform_swept_landing_smashville_fod_and_frozen_parity)
{
    // Verify Smashville 1200f oscillation endpoints (HazOn vs HazOff).
    DiMovingPlat svOn = makeSmashvillePlat(false, 0.0f, false);
    DiMovingPlat svOff = makeSmashvillePlat(true, 0.0f, false);
    DiPlatPose pose;
    CHECK(evalMovingPlat(svOn, 0.0f, pose));
    CHECK_NEAR(105.735f, 0.5f * (pose.x0 + pose.x1), 0.01f);
    CHECK_NEAR(28.86f, pose.y, 0.01f);
    CHECK(evalMovingPlat(svOn, 600.0f, pose));
    CHECK_NEAR(-102.565f, 0.5f * (pose.x0 + pose.x1), 0.01f);
    CHECK(evalMovingPlat(svOff, 0.0f, pose));
    CHECK_NEAR(68.0f, 0.5f * (pose.x0 + pose.x1), 0.01f);
    CHECK(evalMovingPlat(svOff, 300.0f, pose));
    CHECK_NEAR(0.0f, 0.5f * (pose.x0 + pose.x1), 0.01f);
    CHECK(evalMovingPlat(svOff, 600.0f, pose));
    CHECK_NEAR(-68.0f, 0.5f * (pose.x0 + pose.x1), 0.01f);

    // Launch straight up from (0, 5) through Smashville platform Y = 28.86 and back down.
    SimpleFlight probe = makeFoxFlight(0.0f, 5.0f, 0.0f, 4.5f);
    int downFrame = -1;
    for (int f = 1; f <= 80; f++)
    {
        float py = probe.y;
        stepFlight(probe, NULL);
        if (py >= 28.86f && probe.y < 28.86f)
        {
            downFrame = f;
            break;
        }
    }
    REQUIRE(downFrame > 10 && downFrame < 70);

    // Platform moving TOWARD X = 0 arrives at center right on downFrame -> catches on descent,
    // while passing upward through it on ascent!
    DiMovingPlat svCatch = makeSmashvillePlat(true, 300.0f - static_cast<float>(downFrame), false);
    SimpleFlight s = makeFoxFlight(0.0f, 5.0f, 0.0f, 4.5f);
    int hitFrame = -1;
    DiPlatHit hit;
    for (int f = 1; f <= 80; f++)
    {
        float x0 = s.x, y0 = s.y;
        stepFlight(s, NULL);
        if (intersectSweptMovingPlat(svCatch, static_cast<float>(f - 1), static_cast<float>(f), x0, y0, s.x, s.y, hit))
        {
            hitFrame = f;
            break;
        }
    }
    CHECK_EQ(downFrame, hitFrame);
    CHECK_NEAR(0.0f, hit.x, 0.05f);
    CHECK_NEAR(28.86f, hit.y, 0.01f);
    CHECK(hit.platVx < -0.2f); // moving leftward through center

    // Platform moving AWAY (shifted past half-width 21.1u at downFrame) -> misses cleanly.
    DiMovingPlat svMiss = makeSmashvillePlat(true, 230.0f - static_cast<float>(downFrame), false);
    s = makeFoxFlight(0.0f, 5.0f, 0.0f, 4.5f);
    bool missed = true;
    for (int f = 1; f <= 80; f++)
    {
        float x0 = s.x, y0 = s.y;
        stepFlight(s, NULL);
        if (intersectSweptMovingPlat(svMiss, static_cast<float>(f - 1), static_cast<float>(f), x0, y0, s.x, s.y, hit))
        {
            missed = false;
            break;
        }
    }
    CHECK(missed);

    // Frozen Smashville platform reduces cleanly to static landing (platVx == 0, platVy == 0).
    DiMovingPlat svFrozen = makeSmashvillePlat(true, 300.0f, true);
    DiPlatHit frozenHit;
    CHECK(intersectSweptMovingPlat(svFrozen, 10.0f, 11.0f, 0.0f, 30.86f, 0.0f, 26.86f, frozenHit));
    CHECK_NEAR(0.5f, frozenHit.u, 1.0e-5f);
    CHECK_NEAR(28.86f, frozenHit.y, 1.0e-5f);
    CHECK_NEAR(0.0f, frozenHit.platVx, 1.0e-6f);
    CHECK_NEAR(0.0f, frozenHit.platVy, 1.0e-6f);

    // FoD vertical swept landing: static vs rising vs falling vs submerged.
    DiMovingPlat fodStatic = makeFodPlat(true, 20.625f, 20.625f, 0.0f);
    DiMovingPlat fodRise = makeFodPlat(true, 20.625f, 27.375f, 0.4f);
    DiMovingPlat fodFall = makeFodPlat(true, 20.625f, 13.875f, 0.4f);
    DiMovingPlat fodSub = makeFodPlat(true, -0.75f, -0.75f, 0.0f);

    int fStatic = -1, fRise = -1, fFall = -1;
    DiPlatHit hStatic, hRise, hFall;
    SimpleFlight d0 = makeFoxFlight(36.5f, 45.0f, 0.0f, 0.0f);
    SimpleFlight d1 = d0, d2 = d0, d3 = d0;
    bool hitSub = false;
    for (int f = 1; f <= 60; f++)
    {
        float t0 = static_cast<float>(f - 1), t1 = static_cast<float>(f);
        float y0 = d0.y; stepFlight(d0, NULL);
        if (fStatic < 0 && intersectSweptMovingPlat(fodStatic, t0, t1, d0.x, y0, d0.x, d0.y, hStatic)) fStatic = f;

        y0 = d1.y; stepFlight(d1, NULL);
        if (fRise < 0 && intersectSweptMovingPlat(fodRise, t0, t1, d1.x, y0, d1.x, d1.y, hRise)) fRise = f;

        y0 = d2.y; stepFlight(d2, NULL);
        if (fFall < 0 && intersectSweptMovingPlat(fodFall, t0, t1, d2.x, y0, d2.x, d2.y, hFall)) fFall = f;

        y0 = d3.y; stepFlight(d3, NULL);
        DiPlatHit tmp;
        if (intersectSweptMovingPlat(fodSub, t0, t1, d3.x, y0, d3.x, d3.y, tmp)) hitSub = true;
    }
    REQUIRE(fStatic > 0 && fRise > 0 && fFall > 0);
    CHECK(fRise < fStatic);
    CHECK(hRise.y > hStatic.y + 3.0f);
    CHECK(hRise.y <= 27.375f + 0.01f);
    CHECK(fFall > fStatic);
    CHECK(hFall.y < hStatic.y - 3.0f);
    CHECK(hFall.y >= 13.875f - 0.01f);
    CHECK(!hitSub);

    // NaN safety on swept intersection.
    float zero = 0.0f;
    float nanVal = zero / zero;
    CHECK(!intersectSweptMovingPlat(fodStatic, nanVal, 1.0f, 36.5f, 25.0f, 36.5f, 15.0f, hStatic));
    CHECK(!intersectSweptMovingPlat(fodStatic, 0.0f, 1.0f, nanVal, 25.0f, 36.5f, 15.0f, hStatic));
}

// ---- 3. Slope & Corner Multi-Bounce Reflection -----------------------------

TEST(di_stage_physics, slope_corner_reflection_multi_bounce_cap_and_nan_safety)
{
    // Exact 2D normal bounce decomposition across Yoshi's Story slope (11.77 deg),
    // 20 deg slope, and Yoshi's Story slanted underside wall (30.7 deg).
    static const float kAnglesDeg[] = {11.77f, 20.0f, 30.7f};
    for (int i = 0; i < 3; i++)
    {
        float rad = kAnglesDeg[i] * (kDiStagePi / 180.0f);
        float tx = cosf(rad), ty = sinf(rad);
        float nx = -ty, ny = tx;
        float inVx = 2.0f, inVy = -4.5f;
        float outVx = 0.0f, outVy = 0.0f;
        CHECK(diReflectVelocity(inVx, inVy, nx, ny, 0.8f, 1.0f, outVx, outVy));
        float inN = inVx * nx + inVy * ny;
        float outN = outVx * nx + outVy * ny;
        float inT = inVx * tx + inVy * ty;
        float outT = outVx * tx + outVy * ty;
        CHECK(inN < 0.0f);
        CHECK_NEAR(-0.8f * inN, outN, 1.0e-5f);
        CHECK_NEAR(inT, outT, 1.0e-5f);

        // Isotropic Brawl scaling (tangentialMul = 0.8).
        float isoVx = 0.0f, isoVy = 0.0f;
        CHECK(diReflectVelocity(inVx, inVy, nx, ny, 0.8f, 0.8f, isoVx, isoVy));
        CHECK_NEAR(-0.8f * inN, isoVx * nx + isoVy * ny, 1.0e-5f);
        CHECK_NEAR(0.8f * inT, isoVx * tx + isoVy * ty, 1.0e-5f);
    }

    // Yoshi's Story slanted left underside wall (-52.67,-12.25)->(-56.00,-6.65):
    // outward normal points left-down; fighter moving right-up bounces outward-left.
    float ysNx = -( -6.65f - (-12.25f) ); // -5.60
    float ysNy = (-56.00f) - (-52.67f);   // -3.33
    float rvX = 0.0f, rvY = 0.0f;
    CHECK(diReflectVelocity(3.2f, 1.0f, ysNx, ysNy, 0.8f, 0.8f, rvX, rvY));
    CHECK(rvX < 0.0f);
    CHECK(rvY < 0.0f);

    // Concave 90-degree corner (right wall (-1,0) + ceiling (0,-1)): exits both walls.
    float ox = 0.0f, oy = 0.0f, onx = 0.0f, ony = 0.0f;
    CHECK(diResolveCornerBounce(3.0f, 3.0f, -1.0f, 0.0f, 0.0f, -1.0f, 0.8f, 1.0f, ox, oy, onx, ony));
    CHECK(math::isFinitef(ox) && math::isFinitef(oy));
    CHECK(ox < 0.0f && oy < 0.0f);

    // Acute 45-degree wedge corner: post-bounce velocity exits both half-spaces.
    float wAx = -1.0f, wAy = 0.0f;
    float wBx = 0.70710678f, wBy = -0.70710678f;
    CHECK(diResolveCornerBounce(2.0f, 4.0f, wAx, wAy, wBx, wBy, 0.8f, 1.0f, ox, oy, onx, ony));
    CHECK(math::isFinitef(ox) && math::isFinitef(oy));
    CHECK(ox * wAx + oy * wAy >= -1.0e-4f);
    CHECK(ox * wBx + oy * wBy >= -1.0e-4f);

    // Anti-parallel pinch ((-1,0) vs (+1,0)): zeroes cleanly with no NaN.
    CHECK(diResolveCornerBounce(5.0f, 0.0f, -1.0f, 0.0f, 1.0f, 0.0f, 0.8f, 1.0f, ox, oy, onx, ony));
    CHECK_NEAR(0.0f, ox, 1.0e-6f);
    CHECK_NEAR(0.0f, oy, 1.0e-6f);

    // Collinear normals do not trigger corner clamp.
    CHECK(!diResolveCornerBounce(3.0f, 0.0f, -1.0f, 0.0f, -1.0f, 0.0f, 0.8f, 1.0f, ox, oy, onx, ony));

    // Multi-bounce cap: default strictly caps at kDiExtDefaultMaxBounces (4), resets gravity,
    // and never allows a 5th bounce in a tight parallel-wall shaft.
    DiBounceChain chain;
    initDiBounceChain(chain);
    CHECK_EQ(4, chain.maxBounces);
    float vx = 20.0f, vy = 0.5f, g = -1.5f;
    DiBounceStep st;
    for (int b = 0; b < 6; b++)
    {
        float wallNx = (vx > 0.0f) ? -1.0f : 1.0f;
        bool ok = diStepMultiBounce(chain, vx, vy, g, wallNx, 0.0f, false, 0.0f, 0.0f, 0.9f, 1.0f, 1.0f, st);
        if (b < 4)
        {
            CHECK(ok);
            CHECK(st.bounced);
            CHECK_NEAR(0.0f, g, 1.0e-6f);
            g = -0.5f; // re-add gravity before next bounce
        }
        else
        {
            CHECK(!ok);
            CHECK(chain.capped);
        }
    }
    CHECK_EQ(4, chain.count);

    // Absurd maxBounces (999) clamps strictly to kDiExtHardMaxBounces (8).
    DiBounceChain hard;
    initDiBounceChain(hard, 999);
    CHECK_EQ(static_cast<int>(kDiExtHardMaxBounces), hard.maxBounces);

    // Zero-normal and NaN safety: never bounces, never emits NaN, never mutates count.
    DiBounceChain safeChain;
    initDiBounceChain(safeChain);
    float zero = 0.0f;
    float nanVal = zero / zero;
    float svx = 5.0f, svy = 0.0f, sg = 0.0f;
    CHECK(!diStepMultiBounce(safeChain, svx, svy, sg, 0.0f, 0.0f, false, 0.0f, 0.0f, 0.8f, 1.0f, 1.0f, st));
    CHECK(!diStepMultiBounce(safeChain, svx, svy, sg, nanVal, 0.0f, false, 0.0f, 0.0f, 0.8f, 1.0f, 1.0f, st));
    svx = nanVal;
    CHECK(!diStepMultiBounce(safeChain, svx, svy, sg, -1.0f, 0.0f, false, 0.0f, 0.0f, 0.8f, 1.0f, 1.0f, st));
    CHECK_EQ(0, safeChain.count);
}

// ---- 4. Whispy Lock State Machine & Randall/Smashville Target Frames -------

TEST(di_stage_physics, whispy_wind_lock_resolver_and_constants)
{
    // Verified P+ 3.2.1b grDxGreensWhispy struct offsets & STDT[20] constants.
    CHECK_EQ(0x150, static_cast<int>(kWhispyOffSubState));
    CHECK_EQ(0x154, static_cast<int>(kWhispyOffTimer));
    CHECK_EQ(0x158, static_cast<int>(kWhispyOffEfId));
    CHECK_EQ(0x15C, static_cast<int>(kWhispyOffState));
    CHECK_EQ(0x160, static_cast<int>(kWhispyOffPrevFrame));
    CHECK_EQ(0x164, static_cast<int>(kWhispyOffAnimWork));
    CHECK_EQ(0x168, static_cast<int>(kWhispyOffBlowLoops));
    CHECK_EQ(0x16C, static_cast<int>(kWhispyOffTrigger));
    CHECK_EQ(0x7FC00000u, kWhispyQuietNaNBits);
    CHECK_NEAR(800.0f, kWhispyCooldownMin, 0.001f);
    CHECK_NEAR(1800.0f, kWhispyCooldownMax, 0.001f);
    CHECK_NEAR(0.07f, kWhispyWindForce, 0.0001f);
    CHECK_NEAR(10.0f, kWhispyAngleRightDeg, 0.001f);
    CHECK_NEAR(170.0f, kWhispyAngleLeftDeg, 0.001f);
    CHECK_NEAR(76.0f, kWhispyWindSpanX, 0.001f);
    CHECK_NEAR(-10.0f, kWhispyWindMinY, 0.001f);
    CHECK_NEAR(40.0f, kWhispyWindMaxY, 0.001f);
    CHECK_NEAR(1.8f, kWhispyWindMaxSpeed, 0.001f);

    CHECK(presetHasWhispy(kPresetDreamLand));
    CHECK(!presetHasWhispy(kPresetSmashville));
    CHECK(!presetHasWhispy(kPresetYoshisStory));
    CHECK_EQ(static_cast<int>(kWhispyNormal), clampWhispyMode(-1));
    CHECK_EQ(static_cast<int>(kWhispyBlowRight), clampWhispyMode(kWhispyBlowRight));
    CHECK_EQ(static_cast<int>(kWhispyNormal), clampWhispyMode(99));
    CHECK(whispyTimerIsNaN(kWhispyQuietNaNBits));
    CHECK(!whispyTimerIsNaN(0x00000000u));
    CHECK(!whispyTimerIsNaN(0x7F800000u)); // +inf is not NaN

    // Normal -> no override when Hazards ON.
    WhispyLockDecision norm = resolveWhispyLock(kWhispyNormal, kWhispyStateWait0, false);
    CHECK(!norm.overrideActive);
    CHECK(!norm.forceAbort);
    CHECK(!norm.triggerBlow);

    // Off while idle -> hold quiet NaN, no abort.
    WhispyLockDecision offIdle = resolveWhispyLock(kWhispyOff, kWhispyStateWait0, false);
    CHECK(offIdle.overrideActive);
    CHECK(offIdle.holdQuietNaN);
    CHECK_EQ(kWhispyQuietNaNBits, offIdle.timerBits);
    CHECK(!offIdle.forceAbort);
    CHECK(!offIdle.clearActiveWind);
    CHECK_EQ(static_cast<int>(kWhispyStateWait0), static_cast<int>(offIdle.targetState));

    // Off mid-blow -> abort and clear trigger/quake/effect.
    WhispyLockDecision offBlowL = resolveWhispyLock(kWhispyOff, kWhispyStateBlowLeft, false);
    CHECK(offBlowL.overrideActive);
    CHECK(offBlowL.holdQuietNaN);
    CHECK(offBlowL.forceAbort);
    CHECK(offBlowL.clearActiveWind);

    // Hazards OFF overrides even BlowRight lock to Off (STDT[21] has 0 wind force).
    WhispyLockDecision hazOffOverride = resolveWhispyLock(kWhispyBlowRight, kWhispyStateBlowRight, true);
    CHECK(hazOffOverride.overrideActive);
    CHECK(hazOffOverride.holdQuietNaN);
    CHECK(hazOffOverride.forceAbort);
    CHECK(hazOffOverride.clearActiveWind);
    CHECK_EQ(0, static_cast<int>(hazOffOverride.blowDir));

    // BlowLeft from idle -> triggers PrepLeft (3, TurnBlowR, -X 170 deg).
    WhispyLockDecision blIdle = resolveWhispyLock(kWhispyBlowLeft, kWhispyStateWait1, false);
    CHECK(blIdle.overrideActive);
    CHECK(blIdle.triggerBlow);
    CHECK(blIdle.writeTimer);
    CHECK(!blIdle.forceAbort);
    CHECK_EQ(static_cast<int>(kWhispyStatePrepLeft), static_cast<int>(blIdle.targetState));
    CHECK_EQ(-1, static_cast<int>(blIdle.blowDir));

    // BlowLeft while already blowing left -> keepBlowing = true, no abort/retrigger.
    WhispyLockDecision blKeep = resolveWhispyLock(kWhispyBlowLeft, kWhispyStateBlowLeft, false);
    CHECK(blKeep.overrideActive);
    CHECK(blKeep.keepBlowing);
    CHECK(!blKeep.forceAbort);
    CHECK(!blKeep.triggerBlow);

    // BlowLeft while blowing right -> abort + clearActiveWind + trigger PrepLeft.
    WhispyLockDecision blFlip = resolveWhispyLock(kWhispyBlowLeft, kWhispyStateBlowRight, false);
    CHECK(blFlip.forceAbort);
    CHECK(blFlip.clearActiveWind);
    CHECK(blFlip.triggerBlow);
    CHECK_EQ(static_cast<int>(kWhispyStatePrepLeft), static_cast<int>(blFlip.targetState));

    // BlowRight from idle -> triggers PrepRight (2, TurnBlowL, +X 10 deg).
    WhispyLockDecision brIdle = resolveWhispyLock(kWhispyBlowRight, kWhispyStateWait0, false);
    CHECK(brIdle.triggerBlow);
    CHECK_EQ(static_cast<int>(kWhispyStatePrepRight), static_cast<int>(brIdle.targetState));
    CHECK_EQ(1, static_cast<int>(brIdle.blowDir));

    // BlowRight while in EndLeft (7) -> abort without clearActiveWind, re-trigger PrepRight.
    WhispyLockDecision brEnd = resolveWhispyLock(kWhispyBlowRight, kWhispyStateEndLeft, false);
    CHECK(brEnd.forceAbort);
    CHECK(!brEnd.clearActiveWind);
    CHECK(brEnd.triggerBlow);
    CHECK_EQ(static_cast<int>(kWhispyStatePrepRight), static_cast<int>(brEnd.targetState));
}

TEST(di_stage_physics, randall_and_smashville_target_frame_crosscheck)
{
    // Verified P+ 3.2.1b STGYOSHISTORY.pac ModelData[2] Randall (1199f):
    //   mode 2 (Left Out)  = f0.0   (X = -95.795, Y_world = -19.660)
    //   mode 3 (Right Out) = f600.0 (X = +95.800, Y_world = -39.260)
    //   mode 4 (Hidden)    = f340.0 (X =   0.000, Y_world = -39.260)
    CHECK(platformTargetFrame(kPresetYoshisStory, 0, false) < 0.0f);
    CHECK(platformTargetFrame(kPresetYoshisStory, 1, false) < 0.0f);
    CHECK_NEAR(0.0f, platformTargetFrame(kPresetYoshisStory, 2, false), 0.001f);
    CHECK_NEAR(600.0f, platformTargetFrame(kPresetYoshisStory, 3, false), 0.001f);
    CHECK_NEAR(340.0f, platformTargetFrame(kPresetYoshisStory, 4, false), 0.001f);
    CHECK_NEAR(0.0f, platformTargetFrame(kPresetYoshisStory, 2, true), 0.001f);
    CHECK_NEAR(600.0f, platformTargetFrame(kPresetYoshisStory, 3, true), 0.001f);
    CHECK_NEAR(340.0f, platformTargetFrame(kPresetYoshisStory, 4, true), 0.001f);

    // Verified P+ 3.2.1b STGSMASHVILLE_00_MORNING.pac ModelData[80] (1200f):
    //   mode 2 (Center) = f304.0 HazOn (X=+0.180) / f291.0 HazOff (X=+0.062)
    //   mode 3 (Left)   = f600.0 (X=-102.563 HazOn / -68.000 HazOff)
    //   mode 4 (Right)  = f0.0   (X=+105.734 HazOn / +68.000 HazOff)
    CHECK(platformTargetFrame(kPresetSmashville, 0, false) < 0.0f);
    CHECK(platformTargetFrame(kPresetSmashville, 1, false) < 0.0f);
    CHECK_NEAR(304.0f, platformTargetFrame(kPresetSmashville, 2, false), 0.001f);
    CHECK_NEAR(291.0f, platformTargetFrame(kPresetSmashville, 2, true), 0.001f);
    CHECK_NEAR(600.0f, platformTargetFrame(kPresetSmashville, 3, false), 0.001f);
    CHECK_NEAR(600.0f, platformTargetFrame(kPresetSmashville, 3, true), 0.001f);
    CHECK_NEAR(0.0f, platformTargetFrame(kPresetSmashville, 4, false), 0.001f);
    CHECK_NEAR(0.0f, platformTargetFrame(kPresetSmashville, 4, true), 0.001f);
}
