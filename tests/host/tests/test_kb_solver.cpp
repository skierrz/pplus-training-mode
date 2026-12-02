// Host unit tests for Project+ 3.2.1 knockback, trajectory, optimal survival
// DI, kill-percent, CC/floorhug/ASDI-down cutoff, and escape cone solver
// (src/extra/kb_solver_core.h).
#include <math.h>
#include <string.h>

#include "extra/kb_solver_core.h"
#include "host/test.h"

using namespace tm;
using namespace tm::extra;

namespace {
    // Standard Final Destination-like blastzones for reproducible benchmarks.
    static KbBlastZones fdBlastZones()
    {
        return kbMakeBlastZones(-246.0f, 246.0f, 188.0f, -140.0f);
    }

    // Project+ 3.2.1 Fox physics (measured in src/extra/di_display.cpp:48).
    static KbDefenderParams foxDefender(float startPct = 0.0f, float x = 0.0f, float y = 0.0f, bool facingRight = true)
    {
        KbDefenderParams d = kbDefaultDefender();
        d.weight = 75.0f;
        d.gravity = 0.23f;
        d.maxFallSpeed = 2.8f;
        d.airFriction = 0.02f;
        d.startX = x;
        d.startY = y;
        d.startPct = startPct;
        d.facingRight = facingRight;
        d.asdiDist = 3.0f;
        d.sdiDist = 6.0f;
        d.kbDecay = 0.051f;
        return d;
    }

    // Project+ 3.2.1 Captain Falcon physics.
    static KbDefenderParams falconDefender(float startPct = 0.0f)
    {
        KbDefenderParams d = kbDefaultDefender();
        d.weight = 104.0f;
        d.gravity = 0.13f;
        d.maxFallSpeed = 3.5f;
        d.airFriction = 0.01f;
        d.startPct = startPct;
        return d;
    }

    // Fox Up Smash (clean sweetspot): 18%, 80 deg, 112 KBG, 30 BKB.
    static KbHitboxParams foxUpSmash()
    {
        KbHitboxParams h = kbDefaultHitbox();
        h.damage = 18.0f;
        h.angleDeg = 80.0f;
        h.kbg = 112.0f;
        h.bkb = 30.0f;
        h.hitlagMult = 1.0f;
        h.sdiMult = 1.0f;
        h.staleMult = 1.0f;
        return h;
    }

    // Marth Tipper Forward Smash: 20%, Sakurai 361, 80 KBG, 70 BKB.
    static KbHitboxParams marthTipperFSmash()
    {
        KbHitboxParams h = kbDefaultHitbox();
        h.damage = 20.0f;
        h.angleDeg = 361.0f;
        h.kbg = 80.0f;
        h.bkb = 70.0f;
        h.hitlagMult = 1.0f;
        h.sdiMult = 1.0f;
        h.staleMult = 1.0f;
        return h;
    }

    // Captain Falcon Sweetspot Knee: 18%, 32 deg, 100 KBG, 30 BKB, 1.5x electric hitlag.
    static KbHitboxParams falconKnee()
    {
        KbHitboxParams h = kbDefaultHitbox();
        h.damage = 18.0f;
        h.angleDeg = 32.0f;
        h.kbg = 100.0f;
        h.bkb = 30.0f;
        h.hitlagMult = 1.5f;
        h.sdiMult = 1.0f;
        h.staleMult = 1.0f;
        return h;
    }

    // Fox Nair clean hit: 12%, Sakurai 361, 100 KBG, 10 BKB.
    static KbHitboxParams foxNair()
    {
        KbHitboxParams h = kbDefaultHitbox();
        h.damage = 12.0f;
        h.angleDeg = 361.0f;
        h.kbg = 100.0f;
        h.bkb = 10.0f;
        return h;
    }

    static float makeQuietNan()
    {
        volatile float z = 0.0f;
        return z / z;
    }

    static float makePosInf()
    {
        volatile float z = 0.0f;
        return 1.0f / z;
    }
}

TEST(kb_solver, math_helpers_accuracy_and_special_values)
{
    CHECK(!kbIsFinite(makeQuietNan()));
    CHECK(!kbIsFinite(makePosInf()));
    CHECK(!kbIsFinite(-makePosInf()));
    CHECK(kbIsFinite(0.0f));
    CHECK(kbIsFinite(-12345.6f));

    // kbSqrt across tiny, normal, large, zero, negative, and non-finite inputs.
    static const float kVals[] = {1.0e-8f, 0.0025f, 0.5f, 1.0f, 2.0f, 17.5f, 2500.0f, 1.0e8f};
    for (int i = 0; i < static_cast<int>(sizeof(kVals) / sizeof(kVals[0])); i++)
    {
        float v = kVals[i];
        float expected = static_cast<float>(sqrt(static_cast<double>(v)));
        float tol = expected * 1.0e-5f + 1.0e-7f;
        CHECK_NEAR(expected, kbSqrt(v), tol);
    }
    CHECK_EQ(0.0f, kbSqrt(0.0f));
    CHECK_EQ(0.0f, kbSqrt(-4.0f));
    CHECK_EQ(0.0f, kbSqrt(makeQuietNan()));
    CHECK_EQ(0.0f, kbSqrt(makePosInf()));

    // Exact cardinals for kbSinCosDeg.
    float sn = 0.0f, cs = 0.0f;
    kbSinCosDeg(0.0f, sn, cs);
    CHECK_NEAR(0.0f, sn, 1.0e-6f);
    CHECK_NEAR(1.0f, cs, 1.0e-6f);
    kbSinCosDeg(90.0f, sn, cs);
    CHECK_NEAR(1.0f, sn, 1.0e-6f);
    CHECK_NEAR(0.0f, cs, 1.0e-6f);
    kbSinCosDeg(180.0f, sn, cs);
    CHECK_NEAR(0.0f, sn, 1.0e-6f);
    CHECK_NEAR(-1.0f, cs, 1.0e-6f);
    kbSinCosDeg(270.0f, sn, cs);
    CHECK_NEAR(-1.0f, sn, 1.0e-6f);
    CHECK_NEAR(0.0f, cs, 1.0e-6f);

    // Dense 360-degree sweep for sin/cos and atan2 round-trip.
    for (int deg = -360; deg <= 720; deg += 7)
    {
        float d = static_cast<float>(deg);
        kbSinCosDeg(d, sn, cs);
        double rad = static_cast<double>(d) * (3.14159265358979323846 / 180.0);
        CHECK_NEAR(sin(rad), sn, 1.0e-5);
        CHECK_NEAR(cos(rad), cs, 1.0e-5);

        float back = kbAtan2Deg360(sn, cs);
        float want = kbWrapAngleDeg(d);
        float diff = kbWrapSigned180(back - want);
        CHECK_NEAR(0.0f, diff, 0.02f);
    }

    CHECK_EQ(3, kbFloorInt(3.9f));
    CHECK_EQ(-4, kbFloorInt(-3.1f));
    CHECK_EQ(-3, kbFloorInt(-3.0f));
    CHECK_EQ(0, kbFloorInt(makeQuietNan()));
}

TEST(kb_solver, known_pplus_launch_benchmarks)
{
    // 1. Fox Up Smash vs Fox at 80%:
    // p = 98, dmgTerm = 9.8 + 88.2 = 98.0, weightScale = 200/175,
    // kb = ((98 * (200/175) * 1.4) + 18) * 1.12 + 30 = 225.776.
    KbLaunchResult foxUs = kbComputeLaunch(foxUpSmash(), foxDefender(80.0f));
    CHECK_NEAR(225.776f, foxUs.kb, 0.05f);
    CHECK_NEAR(80.0f, foxUs.launchAngleDeg, 0.01f);
    CHECK_NEAR(225.776f * 0.03f, foxUs.speed, 0.005f);
    CHECK_EQ(90, foxUs.hitstunFrames);
    CHECK_EQ(9, foxUs.hitlagFrames);
    CHECK_EQ(10, foxUs.shieldstunFrames);
    CHECK(foxUs.tumble);
    CHECK(!foxUs.sakuraiResolved);

    // 2. Marth Tipper FSmash vs Fox at 60%:
    // p = 80, dmgTerm = 8 + 80 = 88, inner = 88 * 1.6 + 18 = 158.8,
    // kb = 158.8 * 0.8 + 70 = 197.04; Sakurai 361 grounded high KB -> 44 deg.
    KbLaunchResult tipper = kbComputeLaunch(marthTipperFSmash(), foxDefender(60.0f));
    CHECK_NEAR(197.04f, tipper.kb, 0.05f);
    CHECK_NEAR(44.0f, tipper.launchAngleDeg, 0.01f);
    CHECK_EQ(78, tipper.hitstunFrames);
    CHECK_EQ(9, tipper.hitlagFrames);
    CHECK_EQ(10, tipper.shieldstunFrames);
    CHECK(tipper.tumble);
    CHECK(tipper.sakuraiResolved);

    // 3. Captain Falcon Knee vs Fox at 60%:
    // p = 78, dmgTerm = 7.8 + 70.2 = 78, inner = 78 * 1.6 + 18 = 142.8,
    // kb = 142.8 * 1.0 + 30 = 172.8; electric hitlagMult 1.5 -> floor(9 * 1.5) = 13.
    KbLaunchResult knee = kbComputeLaunch(falconKnee(), foxDefender(60.0f));
    CHECK_NEAR(172.8f, knee.kb, 0.05f);
    CHECK_NEAR(32.0f, knee.launchAngleDeg, 0.01f);
    CHECK_EQ(69, knee.hitstunFrames);
    CHECK_EQ(13, knee.hitlagFrames);
    CHECK(knee.tumble);
    CHECK(!knee.sakuraiResolved);

    // 4. Facing left mirrors X velocity and launch angle across vertical axis.
    KbLaunchResult kneeLeft = kbComputeLaunch(falconKnee(), foxDefender(60.0f, 0.0f, 0.0f, false));
    CHECK_NEAR(knee.kb, kneeLeft.kb, 1.0e-4f);
    CHECK_NEAR(148.0f, kneeLeft.launchAngleDeg, 0.01f);
    CHECK_NEAR(-knee.vx, kneeLeft.vx, 1.0e-4f);
    CHECK_NEAR(knee.vy, kneeLeft.vy, 1.0e-4f);
}

TEST(kb_solver, wbkb_set_knockback_throws_and_shine)
{
    // Fox Shine (WDSK/WBKB = 80, KBG = 100, BKB = 0, damage = 5):
    // dmgTerm = 1 + 80 * 0.5 = 41; independent of startPct, dependent on weight.
    KbHitboxParams shine = kbDefaultHitbox();
    shine.damage = 5.0f;
    shine.angleDeg = 361.0f;
    shine.kbg = 100.0f;
    shine.bkb = 0.0f;
    shine.wbkb = 80.0f;

    KbLaunchResult fox0 = kbComputeLaunch(shine, foxDefender(0.0f));
    KbLaunchResult fox150 = kbComputeLaunch(shine, foxDefender(150.0f));
    KbLaunchResult fox999 = kbComputeLaunch(shine, foxDefender(999.0f));
    CHECK_NEAR(83.6f, fox0.kb, 0.02f);
    CHECK_NEAR(fox0.kb, fox150.kb, 1.0e-4f);
    CHECK_NEAR(fox0.kb, fox999.kb, 1.0e-4f);
    CHECK(fox0.tumble); // Knocks down Fox (w = 75) at 0%!

    // Captain Falcon (w = 104): 41 * (200/204) * 1.4 + 18 = 74.2745 < 80 -> no tumble!
    KbLaunchResult falc0 = kbComputeLaunch(shine, falconDefender(0.0f));
    KbLaunchResult falc300 = kbComputeLaunch(shine, falconDefender(300.0f));
    CHECK_NEAR(74.2745f, falc0.kb, 0.05f);
    CHECK_NEAR(falc0.kb, falc300.kb, 1.0e-4f);
    CHECK(!falc0.tumble);
    CHECK(fox0.kb > falc0.kb);

    // WBKB jab / set-knockback throw (e.g. wbkb = 25, kbg = 60, bkb = 10).
    KbHitboxParams jab = kbDefaultHitbox();
    jab.damage = 3.0f;
    jab.angleDeg = 361.0f;
    jab.kbg = 60.0f;
    jab.bkb = 10.0f;
    jab.wbkb = 25.0f;
    KbLaunchResult jab0 = kbComputeLaunch(jab, foxDefender(0.0f));
    KbLaunchResult jab200 = kbComputeLaunch(jab, foxDefender(200.0f));
    CHECK_NEAR(jab0.kb, jab200.kb, 1.0e-4f);
    CHECK(jab0.kb > 32.1f);
}

TEST(kb_solver, sakurai_angle_361_grounded_airborne_and_ramp)
{
    KbDefenderParams fox = foxDefender(0.0f);

    // 1. Grounded low KB (<= 32.0): resolves to 0 deg.
    KbHitboxParams low = kbDefaultHitbox();
    low.damage = 2.0f;
    low.angleDeg = 361.0f;
    low.kbg = 20.0f;
    low.bkb = 15.0f;
    low.groundedDefender = true;
    KbLaunchResult rLow = kbComputeLaunch(low, fox);
    CHECK(rLow.sakuraiResolved);
    CHECK(rLow.kb <= 32.0f);
    CHECK_NEAR(0.0f, rLow.launchAngleDeg, 1.0e-4f);
    CHECK_NEAR(0.0f, rLow.vy, 1.0e-5f);
    CHECK(rLow.vx > 0.0f);

    // 2. Grounded low KB facing left: resolves to 180 deg.
    KbDefenderParams foxLeft = foxDefender(0.0f, 0.0f, 0.0f, false);
    KbLaunchResult rLowL = kbComputeLaunch(low, foxLeft);
    CHECK_NEAR(180.0f, rLowL.launchAngleDeg, 1.0e-4f);
    CHECK(rLowL.vx < 0.0f);
    CHECK_NEAR(0.0f, rLowL.vy, 1.0e-5f);

    // 3. Airborne low KB: ALWAYS resolves to 45 deg (ignores 32.0 threshold).
    KbHitboxParams airLow = low;
    airLow.groundedDefender = false;
    KbLaunchResult rAirLow = kbComputeLaunch(airLow, fox);
    CHECK(rAirLow.sakuraiResolved);
    CHECK(rAirLow.kb <= 32.0f);
    CHECK_NEAR(45.0f, rAirLow.launchAngleDeg, 0.01f);
    CHECK(rAirLow.vy > 0.0f);

    // 4. Grounded mid-transition (32.0 < kb < 32.1): linear interpolation.
    KbHitboxParams mid = kbDefaultHitbox();
    mid.damage = 0.0f;
    mid.angleDeg = 361.0f;
    mid.kbg = 0.0f;
    mid.bkb = 32.05f;
    mid.groundedDefender = true;
    KbLaunchResult rMid = kbComputeLaunch(mid, fox);
    CHECK(rMid.sakuraiResolved);
    CHECK_NEAR(32.05f, rMid.kb, 1.0e-4f);
    CHECK_NEAR(22.0f, rMid.launchAngleDeg, 0.1f);

    // 5. Grounded high KB (>= 32.1): resolves to 44 deg; airborne high KB -> 45 deg.
    KbHitboxParams high = foxNair();
    high.groundedDefender = true;
    KbLaunchResult rHighG = kbComputeLaunch(high, foxDefender(60.0f));
    CHECK(rHighG.sakuraiResolved);
    CHECK(rHighG.kb >= 32.1f);
    CHECK_NEAR(44.0f, rHighG.launchAngleDeg, 0.01f);

    high.groundedDefender = false;
    KbLaunchResult rHighA = kbComputeLaunch(high, foxDefender(60.0f));
    CHECK(rHighA.sakuraiResolved);
    CHECK_NEAR(45.0f, rHighA.launchAngleDeg, 0.01f);

    // Airborne facing left -> 135 deg.
    KbLaunchResult rHighAL = kbComputeLaunch(high, foxDefender(60.0f, 0.0f, 0.0f, false));
    CHECK_NEAR(135.0f, rHighAL.launchAngleDeg, 0.01f);
}

TEST(kb_solver, stale_move_queue_and_crouch_cancel_scaling)
{
    // Stale queue multipliers: 9 slots {0.09..0.01}, no 1.05x freshness bonus.
    CHECK_NEAR(1.00f, kbStaleConsecutiveMult(0), 1.0e-5f);
    CHECK_NEAR(0.91f, kbStaleConsecutiveMult(1), 1.0e-5f);
    CHECK_NEAR(0.83f, kbStaleConsecutiveMult(2), 1.0e-5f);
    CHECK_NEAR(0.76f, kbStaleConsecutiveMult(3), 1.0e-5f);
    CHECK_NEAR(0.55f, kbStaleConsecutiveMult(9), 1.0e-5f);
    CHECK_NEAR(0.90f, kbStaleQueueMult(static_cast<u16>((1u << 0) | (1u << 8))), 1.0e-5f);

    // Staling monotonically reduces KB and stun frames.
    KbDefenderParams fox = foxDefender(80.0f);
    float prevKb = 1.0e9f;
    for (int s = 0; s <= 9; s++)
    {
        KbHitboxParams h = foxUpSmash();
        h.staleMult = kbStaleConsecutiveMult(s);
        KbLaunchResult r = kbComputeLaunch(h, fox);
        CHECK(r.kb < prevKb);
        prevKb = r.kb;
    }

    // Grounded crouch cancel applies exact 2/3 KB and 2/3 hitlag.
    KbHitboxParams stand = foxUpSmash();
    stand.groundedDefender = true;
    stand.crouching = false;
    KbHitboxParams cc = stand;
    cc.crouching = true;

    KbLaunchResult rStand = kbComputeLaunch(stand, foxDefender(10.0f));
    KbLaunchResult rCc = kbComputeLaunch(cc, foxDefender(10.0f));
    CHECK_NEAR(rStand.kb * (2.0f / 3.0f), rCc.kb, 0.01f);
    CHECK_EQ(9, rStand.hitlagFrames);
    CHECK_EQ(6, rCc.hitlagFrames);
    CHECK(rStand.tumble); // ~100.3 KB -> tumbles standing
    CHECK(!rCc.tumble);   // ~66.9 KB -> CC avoids tumble!

    // Airborne defender with crouching flag does NOT receive CC reduction.
    KbHitboxParams airStand = stand;
    airStand.groundedDefender = false;
    airStand.crouching = false;
    KbHitboxParams airCrouch = airStand;
    airCrouch.crouching = true;
    KbLaunchResult rAirS = kbComputeLaunch(airStand, foxDefender(10.0f));
    KbLaunchResult rAirC = kbComputeLaunch(airCrouch, foxDefender(10.0f));
    CHECK_NEAR(rAirS.kb, rAirC.kb, 1.0e-4f);
    CHECK_EQ(rAirS.hitlagFrames, rAirC.hitlagFrames);

    // CC can push a grounded Sakurai move below 32.0 KB (44 deg -> 0 deg).
    KbHitboxParams sak = foxNair();
    sak.groundedDefender = true;
    sak.crouching = false;
    KbLaunchResult sakS = kbComputeLaunch(sak, foxDefender(0.0f)); // kb ~ 41.4 -> 44 deg
    sak.crouching = true;
    KbLaunchResult sakCc = kbComputeLaunch(sak, foxDefender(0.0f)); // kb ~ 27.6 -> 0 deg
    CHECK_NEAR(44.0f, sakS.launchAngleDeg, 0.01f);
    CHECK_NEAR(0.0f, sakCc.launchAngleDeg, 0.01f);
}

TEST(kb_solver, trajectory_parity_with_di_display_stepper_and_sdi_asdi)
{
    KbHitboxParams h = falconKnee();
    KbDefenderParams d = foxDefender(45.0f, 10.0f, 5.0f);
    KbBlastZones bz = fdBlastZones();

    // Independent reference simulation replicating di_display.cpp:379-417.
    KbLaunchResult launch = kbComputeLaunch(h, d);
    float sx = -0.6f, sy = 0.8f; // unit magnitude
    float vx = launch.vx, vy = launch.vy;
    float len0 = static_cast<float>(sqrt(static_cast<double>(vx * vx + vy * vy)));
    float c = (vx * sy - vy * sx) / len0;
    float a = 0.31415927f * c * (c < 0.0f ? -c : c);
    float sn = static_cast<float>(sin(static_cast<double>(a)));
    float cs = static_cast<float>(cos(static_cast<double>(a)));
    float nvx = vx * cs - vy * sn;
    vy = vx * sn + vy * cs;
    vx = nvx;

    float rx = d.startX, ry = d.startY, rg = 0.0f;
    for (int f = 1; f <= launch.hitstunFrames; f++)
    {
        float l = static_cast<float>(sqrt(static_cast<double>(vx * vx + vy * vy)));
        float k = l > 0.051f ? (l - 0.051f) / l : 0.0f;
        vx *= k;
        vy *= k;
        rg -= 0.23f;
        if (rg < -2.8f) rg = -2.8f;
        rx += vx;
        ry += vy + rg;
    }

    KbTrajectoryResult tr = kbSimulateTrajectory(h, d, bz, sx, sy);
    CHECK(!tr.killed);
    CHECK_EQ(-1, tr.killFrame);
    CHECK_EQ(static_cast<int>(kKbZoneNone), tr.killZone);
    CHECK_EQ(launch.hitstunFrames, tr.framesSimulated);
    CHECK_NEAR(rx, tr.endX, 0.02f);
    CHECK_NEAR(ry, tr.endY, 0.02f);
    CHECK(tr.minBlastMargin > 0.0f);

    // SDI + ASDI shifts: 2 pulses left (-12u) + ASDI left (-3u) = -15u exact shift in X!
    KbDiInput diShift = kbMakeDiInput(sx, sy, -1.0f, 0.0f, -1.0f, 0.0f, 2);
    KbTrajectoryResult trShift = kbSimulateTrajectory(h, d, bz, diShift);
    CHECK_NEAR(tr.endX - 15.0f, trShift.endX, 0.02f);
    CHECK_NEAR(tr.endY, trShift.endY, 0.02f);

    // Below 0.7 threshold ASDI/SDI sticks are ignored.
    KbDiInput diSubThresh = kbMakeDiInput(sx, sy, -0.5f, 0.0f, -0.5f, 0.0f, 3);
    KbTrajectoryResult trSub = kbSimulateTrajectory(h, d, bz, diSubThresh);
    CHECK_NEAR(tr.endX, trSub.endX, 1.0e-4f);
    CHECK_NEAR(tr.endY, trSub.endY, 1.0e-4f);

    // Grounded ASDI-down keeps low-vertical launch anchored on floor (di_display.cpp:1075).
    KbHitboxParams nair = foxNair();
    nair.groundedDefender = true;
    KbDefenderParams lowFox = foxDefender(30.0f, 0.0f, 0.0f);
    KbTrajectoryResult noAsdi = kbSimulateTrajectory(nair, lowFox, bz, kbMakeDiInput(0.0f, 0.0f));
    KbTrajectoryResult asdiDown = kbSimulateTrajectory(nair, lowFox, bz, kbMakeDiInput(0.0f, 0.0f, 0.0f, -1.0f));
    CHECK(asdiDown.endY < noAsdi.endY); // launch vy zeroed by floorhug retention
}

TEST(kb_solver, kill_percent_monotonicity_across_all_four_blastzones)
{
    KbBlastZones bz = fdBlastZones();

    struct Scenario {
        KbHitboxParams hit;
        KbDefenderParams def;
        int expectedZone;
    };

    Scenario cases[4];
    // 1. Top blastzone: Fox Up Smash from center stage.
    cases[0].hit = foxUpSmash();
    cases[0].def = foxDefender(0.0f, 0.0f, 0.0f, true);
    cases[0].expectedZone = kKbZoneTop;

    // 2. Right blastzone: Falcon Knee facing right from x = 30.
    cases[1].hit = falconKnee();
    cases[1].def = foxDefender(0.0f, 30.0f, 10.0f, true);
    cases[1].expectedZone = kKbZoneRight;

    // 3. Left blastzone: Falcon Knee facing left from x = -30.
    cases[2].hit = falconKnee();
    cases[2].def = foxDefender(0.0f, -30.0f, 10.0f, false);
    cases[2].expectedZone = kKbZoneLeft;

    // 4. Bottom blastzone: Airborne 270-deg spike offstage at (110, -20).
    cases[3].hit = kbDefaultHitbox();
    cases[3].hit.damage = 14.0f;
    cases[3].hit.angleDeg = 270.0f;
    cases[3].hit.kbg = 100.0f;
    cases[3].hit.bkb = 25.0f;
    cases[3].hit.groundedDefender = false;
    cases[3].def = foxDefender(0.0f, 110.0f, -20.0f, true);
    cases[3].expectedZone = kKbZoneBottom;

    for (int i = 0; i < 4; i++)
    {
        KbKillPercentResult kp = kbSolveKillPercent(cases[i].hit, cases[i].def, bz, 0, 0.1f);
        CHECK(kp.killsNoDi);
        CHECK(kp.killsOptimalSurvival);
        CHECK(kp.killsWorstCombo);
        CHECK_EQ(cases[i].expectedZone, kp.noDiZone);
        CHECK(kp.noDiPct >= 0.0f && kp.noDiPct <= 999.0f);
        CHECK(kp.worstComboDiPct <= kp.noDiPct + 0.15f);
        CHECK(kp.noDiPct <= kp.optimalSurvivalDiPct + 0.15f);

        // Verify No-DI boundary: killPct kills, killPct - 1 survives.
        KbDefenderParams dKill = cases[i].def;
        dKill.startPct = kp.noDiPct;
        CHECK(kbSimulateTrajectory(cases[i].hit, dKill, bz, 0.0f, 0.0f).killed);
        if (kp.noDiPct >= 1.0f)
        {
            dKill.startPct = kp.noDiPct - 1.0f;
            CHECK(!kbSimulateTrajectory(cases[i].hit, dKill, bz, 0.0f, 0.0f).killed);
        }

        // Verify Optimal Survival DI boundary: killPct kills, killPct - 1 survives.
        dKill.startPct = kp.optimalSurvivalDiPct;
        CHECK(kbSolveOptimalSurvivalDi(cases[i].hit, dKill, bz, 0).traj.killed);
        if (kp.optimalSurvivalDiPct >= 1.0f)
        {
            dKill.startPct = kp.optimalSurvivalDiPct - 1.0f;
            CHECK(!kbSolveOptimalSurvivalDi(cases[i].hit, dKill, bz, 0).traj.killed);
        }

        // Verify Worst Combo DI boundary: killPct kills, killPct - 1 survives.
        dKill.startPct = kp.worstComboDiPct;
        CHECK(kbSolveWorstComboDi(cases[i].hit, dKill, bz, 0).traj.killed);
        if (kp.worstComboDiPct >= 1.0f)
        {
            dKill.startPct = kp.worstComboDiPct - 1.0f;
            CHECK(!kbSolveWorstComboDi(cases[i].hit, dKill, bz, 0).traj.killed);
        }
    }

    // Symmetry check: left-facing and right-facing Falcon Knee have identical kill percents.
    KbKillPercentResult kpRight = kbSolveKillPercent(cases[1].hit, cases[1].def, bz, 0, 0.1f);
    KbKillPercentResult kpLeft = kbSolveKillPercent(cases[2].hit, cases[2].def, bz, 0, 0.1f);
    CHECK_NEAR(kpRight.noDiPct, kpLeft.noDiPct, 0.2f);
    CHECK_NEAR(kpRight.optimalSurvivalDiPct, kpLeft.optimalSurvivalDiPct, 0.2f);
    CHECK_NEAR(kpRight.worstComboDiPct, kpLeft.worstComboDiPct, 0.2f);
}

TEST(kb_solver, kill_percent_sdi_pulses_and_wbkb_edges)
{
    KbBlastZones bz = fdBlastZones();

    // Falcon Knee with 2 SDI pulses strictly raises optimal survival kill %.
    KbHitboxParams knee = falconKnee();
    KbDefenderParams fox = foxDefender(0.0f, 20.0f, 0.0f, true);
    KbKillPercentResult kp0 = kbSolveKillPercent(knee, fox, bz, 0, 0.1f);
    KbKillPercentResult kp2 = kbSolveKillPercent(knee, fox, bz, 2, 0.1f);
    CHECK(kp0.killsOptimalSurvival && kp2.killsOptimalSurvival);
    CHECK(kp2.optimalSurvivalDiPct > kp0.optimalSurvivalDiPct + 1.0f);
    CHECK(kp2.worstComboDiPct < kp0.worstComboDiPct - 1.0f);
    CHECK_NEAR(kp0.noDiPct, kp2.noDiPct, 0.01f);

    // Non-lethal WBKB shine never kills from center stage.
    KbHitboxParams shine = kbDefaultHitbox();
    shine.damage = 5.0f;
    shine.angleDeg = 361.0f;
    shine.kbg = 100.0f;
    shine.bkb = 0.0f;
    shine.wbkb = 80.0f;
    KbKillPercentResult kpShine = kbSolveKillPercent(shine, foxDefender(0.0f), bz, 0, 0.5f);
    CHECK(!kpShine.killsNoDi);
    CHECK(!kpShine.killsOptimalSurvival);
    CHECK_EQ(-1.0f, kpShine.noDiPct);

    // Extremely strong WBKB kills immediately at 0%.
    KbHitboxParams megaWbkb = shine;
    megaWbkb.wbkb = 400.0f;
    megaWbkb.bkb = 200.0f;
    KbKillPercentResult kpMega = kbSolveKillPercent(megaWbkb, foxDefender(0.0f), bz, 0, 0.5f);
    CHECK(kpMega.killsNoDi);
    CHECK_NEAR(0.0f, kpMega.noDiPct, 1.0e-4f);
}

TEST(kb_solver, corner_blastzone_optimal_survival_di_beats_naive_perpendicular)
{
    // Upper-right corner geometry: Fox at (60, 40) inside [-200, 200] x [-140, 180].
    // With Fox's heavy gravity (0.23), the true corner-threading launch angle is
    // ~69.47 deg. Both a 60-deg hit (needs ~+9.47 deg CCW) and a 75-deg hit
    // (needs ~-5.52 deg CW) kill on BOTH naive +/-18 deg perpendiculars AND No-DI,
    // while true Optimal Survival DI threads the corner and survives cleanly!
    KbBlastZones cornerBz = kbMakeBlastZones(-200.0f, 200.0f, 180.0f, -140.0f);
    KbHitboxParams cornerHit = kbDefaultHitbox();
    cornerHit.damage = 16.0f;
    cornerHit.kbg = 100.0f;
    cornerHit.bkb = 40.0f;
    cornerHit.groundedDefender = false;

    static const float kTestAngles[2] = {60.0f, 75.0f};
    float resolvedAngles[2] = {0.0f, 0.0f};
    for (int i = 0; i < 2; i++)
    {
        cornerHit.angleDeg = kTestAngles[i];
        KbDefenderParams def = foxDefender(96.0f, 60.0f, 40.0f, true);
        KbLaunchResult launch = kbComputeLaunch(cornerHit, def);

        float ccwSy = 0.0f, ccwSx = 1.0f;
        float cwSy = 0.0f, cwSx = 1.0f;
        kbSinCosDeg(launch.launchAngleDeg + 90.0f, ccwSy, ccwSx);
        kbSinCosDeg(launch.launchAngleDeg - 90.0f, cwSy, cwSx);

        KbTrajectoryResult trCcw = kbSimulateTrajectory(cornerHit, def, cornerBz, ccwSx, ccwSy);
        KbTrajectoryResult trCw = kbSimulateTrajectory(cornerHit, def, cornerBz, cwSx, cwSy);
        KbTrajectoryResult trNo = kbSimulateTrajectory(cornerHit, def, cornerBz, 0.0f, 0.0f);
        KbDiSolveResult opt = kbSolveOptimalSurvivalDi(cornerHit, def, cornerBz, 0);

        CHECK(trCcw.killed);
        CHECK_EQ(static_cast<int>(kKbZoneTop), trCcw.killZone);
        CHECK(trCw.killed);
        CHECK_EQ(static_cast<int>(kKbZoneRight), trCw.killZone);
        CHECK(trNo.killed);
        CHECK(!opt.traj.killed);
        CHECK(opt.traj.minBlastMargin > 7.0f);
        CHECK(math::absf(opt.diDeltaDeg) < 16.0f);
        resolvedAngles[i] = launch.launchAngleDeg + opt.diDeltaDeg;
    }
    // Both 60 deg and 75 deg converge to the same true corner-threading angle (~69.47 deg).
    CHECK_NEAR(resolvedAngles[0], resolvedAngles[1], 0.1f);

    // Upper-left mirror symmetry: facingLeft at (-60, 40) yields identical survival margin.
    cornerHit.angleDeg = 60.0f;
    KbDiSolveResult optR = kbSolveOptimalSurvivalDi(cornerHit, foxDefender(96.0f, 60.0f, 40.0f, true), cornerBz, 0);
    KbDiSolveResult optL = kbSolveOptimalSurvivalDi(cornerHit, foxDefender(96.0f, -60.0f, 40.0f, false), cornerBz, 0);
    CHECK(!optL.traj.killed);
    CHECK_NEAR(optR.traj.minBlastMargin, optL.traj.minBlastMargin, 0.05f);
    CHECK_NEAR(-optR.diDeltaDeg, optL.diDeltaDeg, 0.1f);

    // Exhaustive angle sweep: optimalSurvival ALWAYS >= max(CCW, CW, NoDI),
    // and worstCombo ALWAYS <= min(CCW, CW, NoDI).
    KbBlastZones bz = fdBlastZones();
    for (int ang = 0; ang < 360; ang += 30)
    {
        KbHitboxParams h = kbDefaultHitbox();
        h.damage = 15.0f;
        h.angleDeg = static_cast<float>(ang);
        h.kbg = 100.0f;
        h.bkb = 30.0f;
        h.groundedDefender = false;
        KbDefenderParams d = foxDefender(75.0f, 35.0f, 15.0f, true);
        KbLaunchResult l = kbComputeLaunch(h, d);

        float ccwY = 0.0f, ccwX = 1.0f;
        float cwY = 0.0f, cwX = 1.0f;
        kbSinCosDeg(l.launchAngleDeg + 90.0f, ccwY, ccwX);
        kbSinCosDeg(l.launchAngleDeg - 90.0f, cwY, cwX);

        float mNo = kbSimulateTrajectory(h, d, bz, 0.0f, 0.0f).minBlastMargin;
        float mCcw = kbSimulateTrajectory(h, d, bz, ccwX, ccwY).minBlastMargin;
        float mCw = kbSimulateTrajectory(h, d, bz, cwX, cwY).minBlastMargin;

        KbDiSolveResult opt = kbSolveOptimalSurvivalDi(h, d, bz, 0);
        KbDiSolveResult worst = kbSolveWorstComboDi(h, d, bz, 0);

        float hiRef = math::maxf(mNo, math::maxf(mCcw, mCw));
        float loRef = math::minf(mNo, math::minf(mCcw, mCw));
        CHECK(opt.traj.minBlastMargin >= hiRef - 1.0e-3f);
        CHECK(worst.traj.minBlastMargin <= loRef + 1.0e-3f);
        CHECK(worst.traj.minBlastMargin <= opt.traj.minBlastMargin + 1.0e-4f);
    }
}

TEST(kb_solver, cutoff_percents_cc_floorhug_and_asdi_down)
{
    KbDefenderParams fox = foxDefender(0.0f);

    // 1. Fox Up Smash vs Fox:
    // floorhugTumblePct = 0%, asdiDownBreakPct ~ 15.02%, ccTumblePct ~ 20.97%.
    KbCutoffResult usCut = kbSolveCutoffPercents(foxUpSmash(), fox, 0.05f);
    CHECK(usCut.hasFloorhugTumble);
    CHECK(usCut.hasAsdiDownBreak);
    CHECK(usCut.hasCcTumble);
    CHECK_NEAR(0.0f, usCut.floorhugTumblePct, 0.1f);
    CHECK_NEAR(15.02f, usCut.asdiDownBreakPct, 0.2f);
    CHECK_NEAR(20.97f, usCut.ccTumblePct, 0.2f);

    // 2. Fox Nair (Sakurai 361) vs Fox:
    // floorhugTumblePct ~ 34.43%, ccTumblePct ~ 70.14%, asdiDownBreakPct ~ 101.38%.
    KbCutoffResult nairCut = kbSolveCutoffPercents(foxNair(), fox, 0.05f);
    CHECK(nairCut.hasFloorhugTumble);
    CHECK(nairCut.hasCcTumble);
    CHECK(nairCut.hasAsdiDownBreak);
    CHECK_NEAR(34.43f, nairCut.floorhugTumblePct, 0.2f);
    CHECK_NEAR(70.14f, nairCut.ccTumblePct, 0.2f);
    CHECK_NEAR(101.38f, nairCut.asdiDownBreakPct, 0.25f);
    CHECK(nairCut.floorhugTumblePct < nairCut.ccTumblePct);
    CHECK(nairCut.ccTumblePct < nairCut.asdiDownBreakPct);

    // Verify exact boundary crossings for Fox Nair.
    KbHitboxParams nairStand = foxNair();
    nairStand.groundedDefender = true;
    nairStand.crouching = false;
    CHECK(!kbComputeLaunch(nairStand, foxDefender(nairCut.floorhugTumblePct - 0.5f)).tumble);
    CHECK(kbComputeLaunch(nairStand, foxDefender(nairCut.floorhugTumblePct + 0.5f)).tumble);

    KbHitboxParams nairCc = nairStand;
    nairCc.crouching = true;
    CHECK(!kbComputeLaunch(nairCc, foxDefender(nairCut.ccTumblePct - 0.5f)).tumble);
    CHECK(kbComputeLaunch(nairCc, foxDefender(nairCut.ccTumblePct + 0.5f)).tumble);

    KbLaunchResult belowBreak = kbComputeLaunch(nairStand, foxDefender(nairCut.asdiDownBreakPct - 0.5f));
    KbLaunchResult aboveBreak = kbComputeLaunch(nairStand, foxDefender(nairCut.asdiDownBreakPct + 0.5f));
    CHECK(belowBreak.vy - 0.23f <= 3.0f);
    CHECK(aboveBreak.vy - 0.23f > 3.0f);

    // 3. Horizontal (0 deg) and meteor (270 deg) hits NEVER break ASDI-down vertically.
    KbHitboxParams flat = kbDefaultHitbox();
    flat.damage = 14.0f;
    flat.angleDeg = 0.0f;
    flat.kbg = 100.0f;
    flat.bkb = 20.0f;
    KbCutoffResult flatCut = kbSolveCutoffPercents(flat, fox, 0.1f);
    CHECK(flatCut.hasFloorhugTumble);
    CHECK(flatCut.hasCcTumble);
    CHECK(!flatCut.hasAsdiDownBreak);
    CHECK_EQ(-1.0f, flatCut.asdiDownBreakPct);

    // 4. sdiMult = 0 reduces ASDI-down sink to 0, breaking immediately once vy > gravity.
    KbHitboxParams noSdi = foxNair();
    noSdi.sdiMult = 0.0f;
    KbCutoffResult noSdiCut = kbSolveCutoffPercents(noSdi, fox, 0.1f);
    CHECK(noSdiCut.hasAsdiDownBreak);
    CHECK(noSdiCut.asdiDownBreakPct < nairCut.asdiDownBreakPct - 50.0f);
}

TEST(kb_solver, escape_cone_symmetry_bounds_and_9_vs_17_superset)
{
    // Verify compact struct size for Wii PowerPC stack budgets.
    CHECK(sizeof(KbEscapeCone) <= 224u);

    KbBlastZones bz = fdBlastZones();

    // 1. Symmetric vertical launch (90 deg) at x = 0 produces exact X mirror symmetry.
    KbHitboxParams up = kbDefaultHitbox();
    up.damage = 12.0f;
    up.angleDeg = 90.0f;
    up.kbg = 100.0f;
    up.bkb = 40.0f;
    KbDefenderParams fox = foxDefender(45.0f, 0.0f, 0.0f, true);

    KbEscapeCone cone9;
    KbEscapeCone cone17;
    kbSolveEscapeCone(up, fox, bz, kKbEscapeConePoints9, cone9);
    kbSolveEscapeCone(up, fox, bz, kKbEscapeConePoints17, cone17);

    CHECK_EQ(9, cone9.count);
    CHECK_EQ(17, cone17.count);
    CHECK_EQ(9, cone9.aliveCount);
    CHECK_EQ(17, cone17.aliveCount);
    CHECK_NEAR(0.0f, cone17.noDiX, 1.0e-4f);
    CHECK_NEAR(-cone17.minX, cone17.maxX, 1.0e-3f);
    CHECK(cone17.spanX > 10.0f);
    CHECK(cone17.maxRadius > 5.0f);

    // Max-Right (idx 1) and Max-Left (idx 5 in 9-pt, idx 9 in 17-pt) mirror exactly.
    CHECK_NEAR(-cone9.endX[1], cone9.endX[5], 1.0e-3f);
    CHECK_NEAR(cone9.endY[1], cone9.endY[5], 1.0e-3f);
    CHECK_NEAR(-cone17.endX[1], cone17.endX[9], 1.0e-3f);
    CHECK_NEAR(cone17.endY[1], cone17.endY[9], 1.0e-3f);

    // 17-point cone contains all 9-point cone endpoints (indices 0, 1, 3, 5, ..., 15).
    CHECK_NEAR(cone9.endX[0], cone17.endX[0], 1.0e-5f);
    CHECK_NEAR(cone9.endY[0], cone17.endY[0], 1.0e-5f);
    for (int k = 1; k < 9; k++)
    {
        int idx17 = 1 + (k - 1) * 2;
        CHECK_NEAR(cone9.endX[k], cone17.endX[idx17], 1.0e-4f);
        CHECK_NEAR(cone9.endY[k], cone17.endY[idx17], 1.0e-4f);
    }
    CHECK(cone17.minX <= cone9.minX + 1.0e-4f);
    CHECK(cone17.maxX >= cone9.maxX - 1.0e-4f);
    CHECK(cone17.minY <= cone9.minY + 1.0e-4f);
    CHECK(cone17.maxY >= cone9.maxY - 1.0e-4f);

    // 2. Facing left vs right mirror symmetry for a 45-deg launcher at x = 0.
    KbHitboxParams diag = foxNair();
    KbEscapeCone coneR;
    KbEscapeCone coneL;
    kbSolveEscapeCone(diag, foxDefender(45.0f, 0.0f, 0.0f, true), bz, kKbEscapeConePoints17, coneR);
    kbSolveEscapeCone(diag, foxDefender(45.0f, 0.0f, 0.0f, false), bz, kKbEscapeConePoints17, coneL);
    CHECK_NEAR(-coneR.noDiX, coneL.noDiX, 1.0e-3f);
    CHECK_NEAR(coneR.noDiY, coneL.noDiY, 1.0e-3f);
    CHECK_NEAR(-coneR.maxX, coneL.minX, 1.0e-3f);
    CHECK_NEAR(-coneR.minX, coneL.maxX, 1.0e-3f);
    CHECK_NEAR(coneR.minY, coneL.minY, 1.0e-3f);
    CHECK_NEAR(coneR.maxY, coneL.maxY, 1.0e-3f);
}

TEST(kb_solver, extreme_and_nan_inputs_stay_finite_and_safe)
{
    KbBlastZones bz = fdBlastZones();

    // 1. weight = 0, weight = -100 (would divide by zero without clamp!), damage = 0, pct = 999.
    {
        KbHitboxParams h = kbDefaultHitbox();
        h.damage = 0.0f;
        h.kbg = 100.0f;
        h.bkb = 20.0f;
        KbDefenderParams d = foxDefender(999.0f);
        d.weight = 0.0f;
        KbLaunchResult r0 = kbComputeLaunch(h, d);
        CHECK(kbIsFinite(r0.kb) && r0.kb > 0.0f && r0.kb <= kKbMaxValue);
        CHECK(kbIsFinite(r0.vx) && kbIsFinite(r0.vy));
        CHECK_EQ(0, r0.shieldstunFrames);

        d.weight = -100.0f; // Must NOT divide by zero!
        KbLaunchResult rNeg = kbComputeLaunch(h, d);
        CHECK(kbIsFinite(rNeg.kb) && rNeg.kb <= kKbMaxValue);
        CHECK_NEAR(r0.kb, rNeg.kb, 1.0e-4f);
    }

    // 2. Inert zero hitbox (damage=0, kbg=0, bkb=0, wbkb=0).
    {
        KbHitboxParams zero = kbDefaultHitbox();
        zero.damage = 0.0f;
        zero.kbg = 0.0f;
        zero.bkb = 0.0f;
        zero.wbkb = 0.0f;
        KbDefenderParams d = foxDefender(999.0f);
        KbLaunchResult r = kbComputeLaunch(zero, d);
        CHECK_EQ(0.0f, r.kb);
        CHECK_EQ(0.0f, r.speed);
        CHECK_EQ(0, r.hitstunFrames);
        CHECK_EQ(0, r.hitlagFrames);
        CHECK_EQ(0, r.shieldstunFrames);
        CHECK(!r.tumble);

        KbDiSolveResult opt = kbSolveOptimalSurvivalDi(zero, d, bz, 0);
        CHECK(!opt.traj.killed);
        CHECK_EQ(0.0f, opt.stickX);
        CHECK_EQ(0.0f, opt.stickY);

        KbKillPercentResult kp = kbSolveKillPercent(zero, d, bz, 0, 1.0f);
        CHECK(!kp.killsNoDi && !kp.killsOptimalSurvival && !kp.killsWorstCombo);
        CHECK_EQ(-1.0f, kp.noDiPct);
    }

    // 3. NaN / Inf pollution in every field.
    {
        float nan = makeQuietNan();
        float inf = makePosInf();
        KbHitboxParams h;
        h.damage = nan;
        h.angleDeg = inf;
        h.kbg = nan;
        h.bkb = -inf;
        h.wbkb = nan;
        h.hitlagMult = nan;
        h.sdiMult = inf;
        h.staleMult = nan;
        h.shieldDmg = nan;
        h.groundedDefender = true;
        h.crouching = true;

        KbDefenderParams d;
        d.weight = nan;
        d.gravity = -inf;
        d.maxFallSpeed = nan;
        d.airFriction = nan;
        d.startX = nan;
        d.startY = inf;
        d.startPct = nan;
        d.facingRight = false;
        d.asdiDist = nan;
        d.sdiDist = -inf;
        d.kbDecay = nan;

        KbLaunchResult r = kbComputeLaunch(h, d);
        CHECK(kbIsFinite(r.kb) && kbIsFinite(r.vx) && kbIsFinite(r.vy) && kbIsFinite(r.launchAngleDeg));

        KbTrajectoryResult tr = kbSimulateTrajectory(h, d, bz, nan, inf);
        CHECK(kbIsFinite(tr.minBlastMargin) && kbIsFinite(tr.endX) && kbIsFinite(tr.endY));

        KbDiSolveResult opt = kbSolveOptimalSurvivalDi(h, d, bz, 3);
        CHECK(kbIsFinite(opt.stickX) && kbIsFinite(opt.stickY) && kbIsFinite(opt.traj.minBlastMargin));

        KbCutoffResult cut = kbSolveCutoffPercents(h, d, nan);
        CHECK(kbIsFinite(cut.ccTumblePct) && kbIsFinite(cut.floorhugTumblePct) && kbIsFinite(cut.asdiDownBreakPct));

        KbEscapeCone cone;
        kbSolveEscapeCone(h, d, bz, 17, cone);
        CHECK(kbIsFinite(cone.minX) && kbIsFinite(cone.maxX) && kbIsFinite(cone.maxRadius));
    }

    // 4. Degenerate / inverted / NaN blastzones.
    {
        KbHitboxParams h = foxUpSmash();
        KbDefenderParams d = foxDefender(120.0f);
        KbBlastZones badZones[4] = {
            kbMakeBlastZones(100.0f, -100.0f, 180.0f, -140.0f), // left > right
            kbMakeBlastZones(-200.0f, 200.0f, -50.0f, 50.0f),   // top < bottom
            kbMakeBlastZones(0.0f, 0.0f, 0.0f, 0.0f),           // zero area
            kbMakeBlastZones(makeQuietNan(), 200.0f, 180.0f, -140.0f)
        };
        for (int i = 0; i < 4; i++)
        {
            CHECK(!kbBlastZonesValid(badZones[i]));
            KbTrajectoryResult tr = kbSimulateTrajectory(h, d, badZones[i], 0.0f, 0.0f);
            CHECK(!tr.killed);
            CHECK_EQ(static_cast<int>(kKbZoneNone), tr.killZone);
            CHECK(kbIsFinite(tr.minBlastMargin));

            KbKillPercentResult kp = kbSolveKillPercent(h, d, badZones[i], 0, 1.0f);
            CHECK(!kp.killsNoDi && !kp.killsOptimalSurvival && !kp.killsWorstCombo);
            CHECK_EQ(-1.0f, kp.noDiPct);

            KbDiSolveResult opt = kbSolveOptimalSurvivalDi(h, d, badZones[i], 0);
            CHECK(!opt.traj.killed);
            CHECK(kbIsFinite(opt.stickX) && kbIsFinite(opt.stickY));
        }
    }
}
