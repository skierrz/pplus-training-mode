// Host unit tests for Project+ 3.2.1 Tech Practice drivers:
//  - Powershield Projectile (Neutral B) + Physical (Jab) CPU driver
//  - Ledgedash Active Cliff-Hang Box Snap, Auto-Reset, Side & Invuln Policy
//  - L-Cancel & Float/Hover/DJC Target Driver (Stationary/Shielding/Moving/Off)
//  - Wavedash / Waveland GX Target Zone (55% - 80% real P+ wavedash distance)
//  - Solo Tech Practice CPU Standby State Machine
#include <math.h>
#include <string.h>

#include "extra/drill_float_djc_core.h"
#include "extra/drill_practice_core.h"
#include "extra/drill_practice_driver.h"
#include "extra/lcancel_hitlag_adapter.h"
#include "host/test.h"

using namespace tm::extra;

namespace {
    StageGeometry mkBattlefieldGeom()
    {
        StageGeometry g;
        memset(&g, 0, sizeof(g));
        g.floor.valid = true;
        g.floor.leftX = -68.4f;
        g.floor.rightX = 68.4f;
        g.floor.centerY = 0.0f;
        g.hasLedges = true;
        g.leftLedge.x = -68.4f;
        g.leftLedge.y = 0.0f;
        g.leftLedge.dir = 1.0f;
        g.rightLedge.x = 68.4f;
        g.rightLedge.y = 0.0f;
        g.rightLedge.dir = -1.0f;
        g.blast.valid = true;
        g.blast.left = -224.0f;
        g.blast.right = 224.0f;
        g.blast.top = 200.0f;
        g.blast.bottom = -108.0f;
        return g;
    }
}

TEST(tech_practice, config_defaults_and_sanitization)
{
    PracticeConfig cfg;
    practiceConfigDefaults(cfg);
    CHECK_EQ(static_cast<u8>(kPsAtkProjectile), cfg.psAttackMode);
    CHECK_EQ(static_cast<u8>(kPsHeightLow), cfg.psHeight);
    CHECK_EQ(static_cast<u8>(kPsCadenceMedium), cfg.psCadence);
    CHECK_EQ(static_cast<u8>(kLedgeSideSame), cfg.ledgeResetSide);
    CHECK_EQ(static_cast<u8>(1), cfg.ledgeAutoReset);
    CHECK_EQ(static_cast<u8>(kLedgeInvulnPPlus5), cfg.ledgeInvulnLimit);
    CHECK_EQ(static_cast<u8>(kTargetOff), cfg.lcancelTarget);
    CHECK_EQ(static_cast<u8>(kTargetOff), cfg.floatDjcTarget);
    CHECK_EQ(static_cast<u8>(0), cfg.wdTargetZone);
    CHECK_EQ(static_cast<u8>(kPsMoveStill), cfg.psMovement);
    CHECK_EQ(static_cast<u8>(kLedgeStartDrop), cfg.ledgeStartMode);

    // Out-of-range values sanitize cleanly back to defaults.
    cfg.psAttackMode = 99;
    cfg.psHeight = 99;
    cfg.psCadence = 99;
    cfg.ledgeResetSide = 99;
    cfg.ledgeAutoReset = 7;
    cfg.ledgeInvulnLimit = 99;
    cfg.lcancelTarget = 99;
    cfg.floatDjcTarget = 99;
    cfg.wdTargetZone = 42;
    cfg.psMovement = 7;
    cfg.ledgeStartMode = 99;
    sanitizePracticeConfig(cfg);

    CHECK_EQ(static_cast<u8>(kPsAtkProjectile), cfg.psAttackMode);
    CHECK_EQ(static_cast<u8>(kPsHeightLow), cfg.psHeight);
    CHECK_EQ(static_cast<u8>(kPsCadenceMedium), cfg.psCadence);
    CHECK_EQ(static_cast<u8>(kLedgeSideSame), cfg.ledgeResetSide);
    CHECK_EQ(static_cast<u8>(1), cfg.ledgeAutoReset);
    CHECK_EQ(static_cast<u8>(kLedgeInvulnPPlus5), cfg.ledgeInvulnLimit);
    CHECK_EQ(static_cast<u8>(kTargetOff), cfg.lcancelTarget);
    CHECK_EQ(static_cast<u8>(kTargetOff), cfg.floatDjcTarget);
    CHECK_EQ(static_cast<u8>(1), cfg.wdTargetZone);
    CHECK_EQ(static_cast<u8>(kPsMovePace), cfg.psMovement);
    CHECK_EQ(static_cast<u8>(kLedgeStartDrop), cfg.ledgeStartMode);
}

TEST(tech_practice, powershield_projectile_profiles_and_fallback)
{
    // Verified P+ 3.2.1 Neutral B projectile startup frames for spacie trio & cast.
    const ProjectileProfile* fox = findProjectileProfile(0x06);
    const ProjectileProfile* falco = findProjectileProfile(0x13);
    const ProjectileProfile* wolf = findProjectileProfile(0x2C);
    CHECK(fox != NULL && falco != NULL && wolf != NULL);
    CHECK_EQ(static_cast<u8>(8), fox->shStartup);
    CHECK_EQ(static_cast<u8>(12), falco->shStartup);
    CHECK_EQ(static_cast<u8>(14), wolf->shStartup);

    // Low laser fires later in short-hop than Mid, which fires later than High.
    CHECK(psShortHopPressDelay(*falco, kPsHeightHigh) < psShortHopPressDelay(*falco, kPsHeightMid));
    CHECK(psShortHopPressDelay(*falco, kPsHeightMid) < psShortHopPressDelay(*falco, kPsHeightLow));
    CHECK_EQ(static_cast<u8>(0), psShortHopPressDelay(*falco, kPsHeightGround));

    // Additional verified P+ projectile fighters exist.
    CHECK(hasNeutralBProjectile(0x00)); // Mario
    CHECK(hasNeutralBProjectile(0x08)); // Luigi
    CHECK(hasNeutralBProjectile(0x03)); // Samus
    CHECK(hasNeutralBProjectile(0x02)); // Link
    CHECK(hasNeutralBProjectile(0x29)); // Toon Link
    CHECK(hasNeutralBProjectile(0x17)); // Pit
    CHECK(hasNeutralBProjectile(0x07)); // Pikachu
    CHECK(hasNeutralBProjectile(0x21)); // Lucario
    CHECK(hasNeutralBProjectile(0x26)); // Mewtwo
    CHECK(hasNeutralBProjectile(0x23)); // R.O.B.
    CHECK(hasNeutralBProjectile(0x0E)); // Sheik

    // Melee-only fighters and Squirtle (Water Gun is a 0-dmg unshieldable windbox)
    // cleanly fall back to Physical (Jab), while newly added directional/2-step
    // projectile fighters (Ivysaur, Snake, Peach, Olimar, etc.) resolve to Projectile.
    CHECK(!hasNeutralBProjectile(0x11)); // Marth
    CHECK(!hasNeutralBProjectile(0x09)); // Captain Falcon
    CHECK(!hasNeutralBProjectile(0x14)); // Ganondorf
    CHECK(!hasNeutralBProjectile(0x1E)); // Squirtle (windbox-only Water Gun)
    CHECK(hasNeutralBProjectile(0x1F));  // Ivysaur (Side-B Razor Leaf)
    CHECK(hasNeutralBProjectile(0x2E));  // Snake (Neutral-B Grenade)
    CHECK(hasNeutralBProjectile(0x0C));  // Peach (Down-B Turnip -> Toss)
    CHECK(hasNeutralBProjectile(0x19));  // Olimar (Side-B Pikmin Throw)

    CHECK_EQ(static_cast<u8>(kPsAtkProjectile), resolvePsAttackMode(kPsAtkProjectile, 0x13));
    CHECK_EQ(static_cast<u8>(kPsAtkPhysical), resolvePsAttackMode(kPsAtkPhysical, 0x13));
    CHECK_EQ(static_cast<u8>(kPsAtkPhysical), resolvePsAttackMode(kPsAtkProjectile, 0x11));
    CHECK_EQ(static_cast<u8>(kPsAtkPhysical), resolvePsAttackMode(kPsAtkProjectile, 0x1E));
    CHECK_EQ(static_cast<u8>(kPsAtkProjectile), resolvePsAttackMode(kPsAtkProjectile, 0x1F));
    CHECK_EQ(static_cast<u8>(kPsAtkProjectile), resolvePsAttackMode(kPsAtkProjectile, 0x2E));

    // Charge-tap fighters (Lucario/Mewtwo/Sheik), Popo, Kirby, Bowser, Peach, Zelda,
    // and Snake force Ground fire; Samus/Link/Toon Link Side-B work both ground and SH.
    CHECK(!psMustGroundFire(*findProjectileProfile(0x03))); // Samus Side-B Missile
    CHECK(!psMustGroundFire(*findProjectileProfile(0x02))); // Link Side-B Boomerang
    CHECK(!psMustGroundFire(*findProjectileProfile(0x29))); // Toon Link Side-B Boomerang
    CHECK(psMustGroundFire(*findProjectileProfile(0x21)));  // Lucario
    CHECK(psMustGroundFire(*findProjectileProfile(0x26)));  // Mewtwo
    CHECK(psMustGroundFire(*findProjectileProfile(0x0E)));  // Sheik
    CHECK(psMustGroundFire(*findProjectileProfile(0x0F)));  // Popo
    CHECK(psMustGroundFire(*findProjectileProfile(0x05)));  // Kirby
    CHECK(psMustGroundFire(*findProjectileProfile(0x0B)));  // Bowser
    CHECK(psMustGroundFire(*findProjectileProfile(0x0C)));  // Peach
    CHECK(psMustGroundFire(*findProjectileProfile(0x0D)));  // Zelda
    CHECK(psMustGroundFire(*findProjectileProfile(0x2E)));  // Snake

    // Aerial hold-release fighters (Pit, Diddy, ZSS) always release BEFORE landing.
    const int aerialHoldKinds[3] = {0x17, 0x1B, 0x18};
    for (int i = 0; i < 3; i++)
    {
        const ProjectileProfile* p = findProjectileProfile(aerialHoldKinds[i]);
        CHECK(p != NULL && !psMustGroundFire(*p));
        u8 delay = psShortHopPressDelay(*p, kPsHeightLow);
        CHECK(static_cast<int>(delay) + static_cast<int>(p->holdBFrames) + static_cast<int>(p->shStartup)
              <= static_cast<int>(p->shAirFrames));
    }

    // Ground-only resolves to Ground height regardless of selected height.
    u32 rng = 0x12345678u;
    CHECK_EQ(static_cast<u8>(kPsHeightGround), psResolveHeight(kPsHeightLow, true, rng));
    CHECK_EQ(static_cast<u8>(kPsHeightGround), psResolveHeight(kPsHeightRandom, true, rng));

    // Cadence ordering: Fast < Medium < Slow, Random stays within [18, 68].
    CHECK(psCadenceDelay(kPsCadenceFast, rng) < psCadenceDelay(kPsCadenceMedium, rng));
    CHECK(psCadenceDelay(kPsCadenceMedium, rng) < psCadenceDelay(kPsCadenceSlow, rng));
    for (int i = 0; i < 32; i++)
    {
        u16 d = psCadenceDelay(kPsCadenceRandom, rng);
        CHECK(d >= 18u && d <= 68u);
    }
}

TEST(tech_practice, powershield_cpu_driver_shl_charge_hold_and_physical)
{
    PracticeConfig cfg;
    practiceConfigDefaults(cfg);
    cfg.psAttackMode = kPsAtkProjectile;
    cfg.psHeight = kPsHeightLow;
    cfg.psCadence = kPsCadenceMedium;

    PsCpuState st;
    memset(&st, 0, sizeof(st));
    psCpuStateReset(st);
    st.cooldown = 0u;

    PsCpuInput in;
    memset(&in, 0, sizeof(in));
    in.cpuFtKind = 0x13; // Falco
    in.cpuCanAct = true;
    in.cpuX = 20.0f;
    in.cpuLr = -1.0f;
    in.hmnX = -16.0f; // spacing = 36 (ideal)
    in.floorLeft = -68.4f;
    in.floorRight = 68.4f;

    // Frame 1: Falco taps Jump for SHL and requests CPU intangibility.
    PsCpuOutput out;
    stepPsPracticeCpu(in, cfg, st, out);
    CHECK(out.active);
    CHECK(out.wantIntangible);
    CHECK_EQ(static_cast<u32>(kPrBtnJump), out.buttons);
    CHECK_EQ(static_cast<u8>(kPsCpuJumpSquat), st.phase);

    // Jump squat frames (grounded, jump released for short-hop).
    for (int f = 0; f < 4; f++)
    {
        stepPsPracticeCpu(in, cfg, st, out);
        CHECK_EQ(0u, out.buttons);
    }

    // Airborne: counts up to airWaitTarget then fires Neutral B.
    in.cpuAir = true;
    bool fired = false;
    for (int f = 0; f < 20; f++)
    {
        stepPsPracticeCpu(in, cfg, st, out);
        if ((out.buttons & kPrBtnSpecial) != 0u)
        {
            fired = true;
            break;
        }
    }
    CHECK(fired);
    CHECK_EQ(static_cast<u8>(kPsCpuIdle), st.phase);
    CHECK_EQ(static_cast<u16>(38), st.cooldown);

    // Charge-tap fighter (Mewtwo): even when Low height is requested, forces Ground
    // fire and waits past 13f SpecialNStart (24f) before firing Shadow Ball.
    psCpuStateReset(st);
    st.cooldown = 0u;
    cfg.psHeight = kPsHeightLow;
    in.cpuFtKind = 0x26; // Mewtwo
    in.cpuAir = false;
    in.cpuX = 20.0f;
    in.hmnX = -16.0f;
    stepPsPracticeCpu(in, cfg, st, out);
    CHECK_EQ(static_cast<u8>(kPsHeightGround), st.resolvedHeight);
    CHECK_EQ(static_cast<u32>(kPrBtnSpecial), out.buttons);
    CHECK_EQ(static_cast<u8>(kPsCpuChargeWait), st.phase);
    int releaseAt = -1;
    for (int f = 1; f <= 30; f++)
    {
        stepPsPracticeCpu(in, cfg, st, out);
        if ((out.buttons & kPrBtnSpecial) != 0u)
        {
            releaseAt = f;
            break;
        }
    }
    CHECK_EQ(24, releaseAt);
    CHECK_EQ(static_cast<u8>(kPsCpuIdle), st.phase);

    // Physical mode: runs in if far, walks closer past 10.5u, jabs once <= 8u, no intangibility.
    psCpuStateReset(st);
    st.cooldown = 0u;
    cfg.psAttackMode = kPsAtkPhysical;
    in.cpuFtKind = 0x11; // Marth
    in.cpuX = 20.0f;
    in.hmnX = -10.0f;
    stepPsPracticeCpu(in, cfg, st, out);
    CHECK(out.active);
    CHECK(!out.wantIntangible);
    CHECK(out.stickX <= -0.95f);
    CHECK_EQ(0u, out.buttons);

    in.cpuX = 0.5f; // absDx = 10.5 > 8 -> still walks in instead of whiffing out of reach
    stepPsPracticeCpu(in, cfg, st, out);
    CHECK(out.stickX < -0.5f);
    CHECK_EQ(0u, out.buttons);

    in.cpuX = -2.0f; // within jab range (absDx = 8 <= 8)
    stepPsPracticeCpu(in, cfg, st, out);
    CHECK_EQ(static_cast<u32>(kPrBtnAttack), out.buttons);

    // Wide heavy fighter (Bowser 0x0B): jabs cleanly at 12.0u without pushing P1 offstage.
    psCpuStateReset(st);
    st.cooldown = 0u;
    in.cpuFtKind = 0x0B;
    in.cpuX = 2.0f; // absDx = 12.0 <= 13.0
    stepPsPracticeCpu(in, cfg, st, out);
    CHECK_EQ(static_cast<u32>(kPrBtnAttack), out.buttons);
}

TEST(tech_practice, ledgedash_cliff_box_snap_camera_and_driver)
{
    // Verified real P+ 3.2.1 scaled cliff-hang boxes (all have negative offsetX = -4.0 * scale;
    // Ledge.asm:16-52 cancels negative offsetX on front reach -> [posX + lr*offsetX, posX + lr*width]).
    const CliffHangBox boxes[6] = {
        {-4.18f,  8.88f, 11.49f,  9.40f}, // Fox
        {-4.90f, 10.41f, 13.48f, 11.03f}, // Wolf
        {-3.90f, 11.21f,  9.75f, 10.73f}, // Marth
        {-3.94f,  5.91f,  8.87f,  9.85f}, // Pikachu
        {-4.08f, 13.26f,  8.67f, 11.22f}, // Snake
        {-3.76f,  5.64f, 12.37f, 12.81f}  // Bowser
    };
    for (int i = 0; i < 6; i++)
    {
        float sx = 0.0f, sy = 0.0f;
        // Left ledge at (-68.4, 0.0), facing +1 (right).
        computeCliffSnapSpawn(-68.4f, 0.0f, 1.0f, boxes[i], sx, sy);
        CHECK(sx <= -68.4f - 4.5f); // strictly outside left stage wall lip (no wall overlap)
        CHECK(sx + boxes[i].offsetX <= -68.4f && sx + boxes[i].width >= -68.4f);
        CHECK(sy + boxes[i].offsetY <= 0.0f && sy + boxes[i].offsetY + boxes[i].height >= 0.0f);

        // Right ledge at (+68.4, 0.0), facing -1 (left).
        computeCliffSnapSpawn(68.4f, 0.0f, -1.0f, boxes[i], sx, sy);
        CHECK(sx >= 68.4f + 4.5f); // strictly outside right stage wall lip
        CHECK(sx - boxes[i].offsetX >= 68.4f && sx - boxes[i].width <= 68.4f);
        CHECK(sy + boxes[i].offsetY <= 0.0f && sy + boxes[i].offsetY + boxes[i].height >= 0.0f);
    }

    // Invalid cliff box gracefully falls back to safe default.
    CliffHangBox bad = {-99.0f, 99.0f, 0.0f, -5.0f};
    float fx = 0.0f, fy = 0.0f;
    computeCliffSnapSpawn(-68.4f, 0.0f, 1.0f, bad, fx, fy);
    CHECK(fx <= -68.4f - 4.5f && fx > -85.0f);
    CHECK(fy < -5.0f && fy > -25.0f);

    // Side selection policy.
    u32 rng = 0xA5A5A5A5u;
    CHECK_EQ(static_cast<u8>(0), pickNextLedgeSide(0, kLedgeSideSame, rng));
    CHECK_EQ(static_cast<u8>(1), pickNextLedgeSide(1, kLedgeSideSame, rng));
    CHECK_EQ(static_cast<u8>(1), pickNextLedgeSide(0, kLedgeSideOpposite, rng));
    CHECK_EQ(static_cast<u8>(0), pickNextLedgeSide(1, kLedgeSideOpposite, rng));

    // Ledgedash driver state machine: initial snap, RA-Basic[0] hold, D-Pad switch,
    // Opposite Auto-Reset, Unlimited LA-Basic[79] clear, Dead deferral, and retry cap.
    PracticeConfig cfg;
    practiceConfigDefaults(cfg);
    cfg.ledgeAutoReset = 1;
    cfg.ledgeResetSide = kLedgeSideOpposite;
    cfg.ledgeInvulnLimit = kLedgeInvulnUnlimited;

    LedgeDriverState st;
    memset(&st, 0, sizeof(st));
    ledgeDriverReset(st);

    LedgeDriverInput in;
    memset(&in, 0, sizeof(in));
    in.hmnStatus = 0x00;
    in.ledgeSeq = 0;

    // First frame triggers initial snap to Left ledge (0).
    LedgeDriverAction act;
    stepLedgeDriver(in, cfg, st, act);
    CHECK(act.doSnap);
    CHECK_EQ(static_cast<u8>(0), act.snapSide);
    CHECK(act.clearGrabCounter);

    // Fighter catches ledge (Cliff_Wait = 0x75): hold cliff timer, don't clear LA-Basic[79] while hanging.
    in.hmnStatus = 0x75;
    stepLedgeDriver(in, cfg, st, act);
    CHECK(!act.doSnap);
    CHECK(act.holdCliffTimer);
    CHECK(!act.clearGrabCounter);

    // Instant D-Pad Right switches immediately to Right ledge (1), then catches Cliff_Wait.
    in.dpadRightEdge = true;
    stepLedgeDriver(in, cfg, st, act);
    CHECK(act.doSnap);
    CHECK_EQ(static_cast<u8>(1), act.snapSide);
    CHECK_EQ(static_cast<u8>(1), st.activeSide);
    in.dpadRightEdge = false;
    in.hmnStatus = 0x75;
    stepLedgeDriver(in, cfg, st, act);
    CHECK(!act.doSnap);

    // Rep finishes (ledgedash outcome=1): Auto-Reset waits calmer 60f breathing room
    // before snapping to Opposite side (0), never yanking early at 28f.
    in.hmnStatus = 0x00;
    in.ledgeSeq = 1;
    in.lastLedgeOutcome = 1; // kLedgeOutcomeLedgedash
    bool autoSnapped = false;
    u8 autoSide = 99;
    int snapFrame = -1;
    for (int f = 0; f < 70; f++)
    {
        stepLedgeDriver(in, cfg, st, act);
        if (act.doSnap)
        {
            autoSnapped = true;
            autoSide = act.snapSide;
            snapFrame = f;
            break;
        }
    }
    CHECK(autoSnapped);
    CHECK_EQ(static_cast<u8>(0), autoSide);
    CHECK_EQ(kLedgeGraceLedgedash - 1, snapFrame);

    // While Dead (0xBD), snap is deferred until Rebirth (0xBE).
    in.hmnStatus = 0xBD;
    in.dpadLeftEdge = true;
    stepLedgeDriver(in, cfg, st, act);
    CHECK(!act.doSnap);
    in.dpadLeftEdge = false;
    in.hmnStatus = 0xBE;
    stepLedgeDriver(in, cfg, st, act);
    CHECK(act.doSnap);

    // Watchdog retries with bounded backoff (max 4 retries) if fighter never catches ledge (no infinite loop).
    in.hmnStatus = 0x00;
    int retries = 0;
    for (int f = 0; f < 320; f++)
    {
        stepLedgeDriver(in, cfg, st, act);
        if (act.doSnap)
        {
            retries++;
        }
    }
    CHECK_EQ(4, retries);

    // With Auto-Reset Off, completing a rep does NOT auto-snap and does not consume ledgeSeq.
    cfg.ledgeAutoReset = 0;
    in.hmnStatus = 0x75;
    stepLedgeDriver(in, cfg, st, act);
    in.hmnStatus = 0x00;
    in.ledgeSeq = 2;
    for (int f = 0; f < 40; f++)
    {
        stepLedgeDriver(in, cfg, st, act);
        CHECK(!act.doSnap);
    }
    CHECK_EQ(static_cast<u32>(1), st.lastSeenLedgeSeq);

    // Re-enabling Auto-Reset (Off -> On) while onstage/idle snaps immediately back to ledge.
    cfg.ledgeAutoReset = 1;
    stepLedgeDriver(in, cfg, st, act);
    CHECK(act.doSnap);
    CHECK_EQ(static_cast<u32>(2), st.lastSeenLedgeSeq);

    // Re-enabling Auto-Reset while already hanging on ledge does NOT snap prematurely.
    in.hmnStatus = 0x75;
    stepLedgeDriver(in, cfg, st, act);
    cfg.ledgeAutoReset = 0;
    in.hmnStatus = 0x00;
    in.ledgeSeq = 3;
    stepLedgeDriver(in, cfg, st, act);
    CHECK(!act.doSnap);
    in.hmnStatus = 0x75;
    stepLedgeDriver(in, cfg, st, act);
    cfg.ledgeAutoReset = 1;
    stepLedgeDriver(in, cfg, st, act);
    CHECK(!act.doSnap);
    CHECK_EQ(static_cast<u32>(3), st.lastSeenLedgeSeq);

    // Toggling Auto-Reset On -> Off mid-grace cancels the pending countdown cleanly.
    in.hmnStatus = 0x00;
    in.ledgeSeq = 4;
    stepLedgeDriver(in, cfg, st, act);
    CHECK(st.waitGrace > 0u);
    cfg.ledgeAutoReset = 0;
    for (int f = 0; f < 40; f++)
    {
        stepLedgeDriver(in, cfg, st, act);
        CHECK(!act.doSnap);
    }
    CHECK_EQ(static_cast<u8>(0), st.waitGrace);

    // Re-enabling Auto-Reset while onstage without any new ledgeSeq still snaps immediately.
    cfg.ledgeAutoReset = 1;
    stepLedgeDriver(in, cfg, st, act);
    CHECK(act.doSnap);
}

TEST(tech_practice, lcancel_and_float_target_driver_modes)
{
    StageGeometry geom = mkBattlefieldGeom();
    PracticeConfig cfg;
    practiceConfigDefaults(cfg);
    CHECK_EQ(static_cast<u8>(kTargetOff), activeTargetMode(kPracticeDrillLCancel, cfg));
    CHECK_EQ(static_cast<u8>(kTargetOff), activeTargetMode(kPracticeDrillFloatDjc, cfg));
    CHECK_EQ(static_cast<u8>(kTargetOff), activeTargetMode(kPracticeDrillWavedash, cfg));

    // Stationary CPU uses NoReaction (full P+ attacker hitlag, 0 knockback, 0 damage);
    // Shielding / Moving / Off do NOT enable NoReaction.
    CHECK(targetWantsNoReaction(kTargetStationary));
    CHECK(!targetWantsNoReaction(kTargetShielding));
    CHECK(!targetWantsNoReaction(kTargetMoving));
    CHECK(!targetWantsNoReaction(kTargetOff));

    // Target anchor places CPU in front of P1 and flips inward near stage edge.
    float ax = 0.0f, ay = 0.0f, alr = 0.0f;
    computeTargetAnchor(0.0f, 1.0f, 12.0f, geom, ax, ay, alr);
    CHECK(fabsf(ax - 12.0f) < 0.01f);
    CHECK(alr < 0.0f);

    computeTargetAnchor(62.0f, 1.0f, 12.0f, geom, ax, ay, alr);
    CHECK(ax <= geom.floor.rightX - 10.0f);
    CHECK(ax < 62.0f);

    TargetCpuState st;
    targetCpuReset(st);
    CHECK(!st.anchorValid);
    TargetCpuInput in;
    memset(&in, 0, sizeof(in));
    in.cpuCanAct = true;
    in.cpuX = 12.0f;
    in.cpuLr = 1.0f;
    in.hmnX = 0.0f;
    in.floorLeft = geom.floor.leftX;
    in.floorRight = geom.floor.rightX;

    // Stationary turns toward P1 without attacking.
    in.targetMode = kTargetStationary;
    TargetCpuOutput out;
    stepTargetCpu(in, st, out);
    CHECK(out.active);
    CHECK_EQ(0u, out.buttons);
    CHECK(out.stickX < 0.0f);

    // Shielding holds guard.
    in.targetMode = kTargetShielding;
    stepTargetCpu(in, st, out);
    CHECK(out.active);
    CHECK_EQ(static_cast<u32>(kPrBtnGuard), out.buttons);

    // Moving patrols smoothly and reverses at floor bounds.
    in.targetMode = kTargetMoving;
    in.cpuX = geom.floor.rightX - 14.0f;
    stepTargetCpu(in, st, out);
    CHECK(out.active);
    CHECK(out.stickX < 0.0f);

    in.cpuX = geom.floor.leftX + 14.0f;
    stepTargetCpu(in, st, out);
    CHECK(out.stickX > 0.0f);

    // Off disables target driver.
    in.targetMode = kTargetOff;
    stepTargetCpu(in, st, out);
    CHECK(!out.active);
}

TEST(tech_practice, wavedash_gx_target_zone_physics_and_scoring)
{
    StageGeometry geom = mkBattlefieldGeom();

    // Real P+ 3.2.1 Ground_Brake & Walk_Speed_Max ordering with AirDodge.asm 0.9x decay:
    // Luigi (0.025, 1.1) > Marth (0.055, 1.5) > Fox (0.080, 1.6) > Peach (0.100, 0.96).
    const float dLuigi = computeWavedashMaxDist(0.025f, 1.10f);
    const float dMarth = computeWavedashMaxDist(0.055f, 1.50f);
    const float dFox = computeWavedashMaxDist(0.080f, 1.60f);
    const float dPeach = computeWavedashMaxDist(0.100f, 0.96f);
    CHECK(dLuigi > dMarth);
    CHECK(dMarth > dFox);
    CHECK(dFox > dPeach);
    CHECK(dPeach > 8.0f && dLuigi < 30.0f);

    // Zone spans 55% - 80% of fighter's calibrated wavedash distance on walkable floor.
    WdZoneState z;
    wdZoneReset(z);
    CHECK(spawnWavedashZone(z, 0.0f, 0.0f, 1.0f, 0.080f, geom, 1.60f));
    CHECK_EQ(static_cast<u8>(1), z.active);
    CHECK(fabsf(z.minX - dFox * 0.55f) < 0.05f);
    CHECK(fabsf(z.maxX - dFox * 0.80f) < 0.05f);
    CHECK(z.minX >= geom.floor.leftX + 4.0f && z.maxX <= geom.floor.rightX - 4.0f);

    // Near right edge facing right: zone flips cleanly inward onto walkable floor.
    CHECK(spawnWavedashZone(z, 62.0f, 0.0f, 1.0f, 0.025f, geom, 1.10f));
    CHECK(z.dir < 0.0f);
    CHECK(z.minX >= geom.floor.leftX + 4.0f && z.maxX <= geom.floor.rightX - 4.0f);

    // Scoring keeps the attempted zone flashing for 18f before respawn triggers!
    CHECK(spawnWavedashZone(z, 0.0f, 0.0f, 1.0f, 0.080f, geom, 1.60f));
    float origMin = z.minX;
    float mid = 0.5f * (z.minX + z.maxX);
    CHECK_EQ(static_cast<u8>(kWdZoneHit), scoreWavedashZone(z, mid, true));
    CHECK_EQ(static_cast<u8>(18), z.flashFrames);
    CHECK_EQ(static_cast<u8>(1), z.respawnPending);
    for (int f = 0; f < 18; f++)
    {
        CHECK(!wdZoneTickFlash(z));
        CHECK(fabsf(z.minX - origMin) < 0.001f); // zone stays put while flashing
    }
    CHECK(wdZoneTickFlash(z)); // frame 19: ready to spawn next zone
    CHECK(!wdZoneTickFlash(z));

    CHECK_EQ(static_cast<u8>(kWdZoneHit), scoreWavedashZone(z, mid, true));
    CHECK_EQ(2u, z.hits);
    CHECK_EQ(2u, z.streak);
    CHECK_EQ(2u, z.bestStreak);

    CHECK_EQ(static_cast<u8>(kWdZoneShort), scoreWavedashZone(z, z.minX - 2.0f, true));
    CHECK_EQ(0u, z.streak);
    CHECK_EQ(2u, z.bestStreak);

    CHECK_EQ(static_cast<u8>(kWdZoneOvershoot), scoreWavedashZone(z, z.maxX + 2.0f, true));
    CHECK_EQ(4u, z.attempts);

    // Native target camera anchor initializes smoothly and clamps speed on respawn jumps.
    bool camValid = false;
    float camX = 0.0f, camY = 0.0f;
    stepSmoothCameraAnchor(-30.0f, 10.0f, camValid, camX, camY);
    CHECK(camValid);
    CHECK(fabsf(camX - (-30.0f)) < 0.01f && fabsf(camY - 10.0f) < 0.01f);
    stepSmoothCameraAnchor(50.0f, 40.0f, camValid, camX, camY);
    // Clamped to <= 1.8u/frame X and <= 1.4u/frame Y so target respawns never whip the camera.
    CHECK(camX > -30.0f && camX <= -30.0f + 1.81f);
    CHECK(camY > 10.0f && camY <= 10.0f + 1.41f);
    for (int f = 0; f < 180; f++)
    {
        stepSmoothCameraAnchor(50.0f, 40.0f, camValid, camX, camY);
    }
    CHECK(fabsf(camX - 50.0f) < 0.1f && fabsf(camY - 40.0f) < 0.1f);
}

TEST(tech_practice, solo_cpu_standby_rules_and_transitions)
{
    PracticeConfig cfg;
    practiceConfigDefaults(cfg);

    // Always Solo Standby for solo tech drills (including 1P challenges 9, 10, 13, 15).
    CHECK(shouldCpuStandby(kPracticeDrillLedgedash, cfg));
    CHECK(shouldCpuStandby(kPracticeDrillWavedash, cfg));
    CHECK(shouldCpuStandby(kPracticeDrillRar, cfg));
    CHECK(shouldCpuStandby(kPracticeDrillDacus, cfg));
    CHECK(shouldCpuStandby(kPracticeDrillBReverse, cfg));
    CHECK(shouldCpuStandby(kPracticeDrillCancelSprint, cfg));
    CHECK(shouldCpuStandby(kPracticeDrillFlowCourse, cfg));
    CHECK(shouldCpuStandby(kPracticeDrillRecoverySweetspot, cfg));
    CHECK(shouldCpuStandby(kPracticeDrillSnakeRecovery, cfg));

    // Powershield, None, and 2P challenge observers (11, 12, 14) NEVER enter Solo Standby.
    CHECK(!shouldCpuStandby(kPracticeDrillPowershield, cfg));
    CHECK(!shouldCpuStandby(kPracticeDrillNone, cfg));
    CHECK(!shouldCpuStandby(kPracticeDrillReactionLab, cfg));
    CHECK(!shouldCpuStandby(kPracticeDrillTechchaseEscape, cfg));
    CHECK(!shouldCpuStandby(kPracticeDrillCrouchCancel, cfg));

    // Practice drill ID clamp accepts 0..15 and clamps out-of-range IDs to None (0).
    for (u8 id = 0; id < kPracticeDrillCount; id++)
    {
        CHECK_EQ(static_cast<int>(id), static_cast<int>(clampPracticeDrillId(id)));
    }
    CHECK_EQ(static_cast<int>(kPracticeDrillNone), static_cast<int>(clampPracticeDrillId(16)));
    CHECK_EQ(static_cast<int>(kPracticeDrillNone), static_cast<int>(clampPracticeDrillId(17)));

    // Both L-Cancel and Float/Hover/DJC default Off (solo standby); enabling a dummy exits standby.
    CHECK(shouldCpuStandby(kPracticeDrillLCancel, cfg));
    CHECK(shouldCpuStandby(kPracticeDrillFloatDjc, cfg));
    cfg.lcancelTarget = kTargetStationary;
    cfg.floatDjcTarget = kTargetStationary;
    CHECK(!shouldCpuStandby(kPracticeDrillLCancel, cfg));
    CHECK(!shouldCpuStandby(kPracticeDrillFloatDjc, cfg));
    cfg.lcancelTarget = kTargetOff;
    cfg.floatDjcTarget = kTargetOff;
    CHECK(shouldCpuStandby(kPracticeDrillLCancel, cfg));
    CHECK(shouldCpuStandby(kPracticeDrillFloatDjc, cfg));

    // State transitions: Noop -> Enter -> Hold -> Exit -> Noop.
    bool isStandby = false;
    CHECK_EQ(static_cast<u8>(kStandbyNoop), stepStandbyState(false, isStandby));
    CHECK(!isStandby);
    CHECK_EQ(static_cast<u8>(kStandbyEnter), stepStandbyState(true, isStandby));
    CHECK(isStandby);
    CHECK_EQ(static_cast<u8>(kStandbyHold), stepStandbyState(true, isStandby));
    CHECK(isStandby);
    CHECK_EQ(static_cast<u8>(kStandbyExit), stepStandbyState(false, isStandby));

    // Powershield CPU Movement: Pace walks smoothly between shots and faces P1 before firing.
    PracticeConfig paceCfg;
    practiceConfigDefaults(paceCfg);
    paceCfg.psMovement = kPsMovePace;
    PsCpuState ps;
    psCpuStateReset(ps);
    ps.cooldown = 20;
    ps.paceDir = 1;
    PsCpuInput pi;
    memset(&pi, 0, sizeof(pi));
    pi.cpuFtKind = 0x13; // Falco
    pi.cpuCanAct = true;
    pi.cpuX = 20.0f;
    pi.cpuLr = -1.0f;
    pi.hmnX = -20.0f;
    pi.floorLeft = -68.0f;
    pi.floorRight = 68.0f;
    PsCpuOutput po;
    stepPsPracticeCpu(pi, paceCfg, ps, po);
    CHECK(fabsf(po.stickX) > 0.4f && fabsf(po.stickX) < 0.6f); // smooth walk, not dash!
    ps.cooldown = 2;
    pi.cpuLr = 1.0f; // facing away from P1
    stepPsPracticeCpu(pi, paceCfg, ps, po);
    CHECK(po.stickX < -0.2f); // turns to face P1 before shooting!
    CHECK(!isStandby);
    CHECK_EQ(static_cast<u8>(kStandbyNoop), stepStandbyState(false, isStandby));
}

TEST(tech_practice, shared_solo_standby_for_break_the_targets_and_human_shield_refill_gating)
{
    PracticeConfig cfg;
    practiceConfigDefaults(cfg);

    // External solo mode (Break the Targets!) enters shared Solo Standby even when activeDrill == None.
    CHECK(!shouldSoloCpuStandby(kPracticeDrillNone, cfg, false));
    CHECK(shouldSoloCpuStandby(kPracticeDrillNone, cfg, true));

    // Solo Wavedash and Ledgedash always request Solo Standby regardless of external flag.
    CHECK(shouldSoloCpuStandby(kPracticeDrillWavedash, cfg, false));
    CHECK(shouldSoloCpuStandby(kPracticeDrillLedgedash, cfg, false));

    // Leaving Break the Targets! (externalStandby -> false) with activeDrill == None exits standby cleanly.
    bool isStandby = false;
    CHECK_EQ(static_cast<u8>(kStandbyEnter),
             stepStandbyState(shouldSoloCpuStandby(kPracticeDrillNone, cfg, true), isStandby));
    CHECK(isStandby);
    CHECK_EQ(static_cast<u8>(kStandbyHold),
             stepStandbyState(shouldSoloCpuStandby(kPracticeDrillNone, cfg, true), isStandby));
    CHECK_EQ(static_cast<u8>(kStandbyExit),
             stepStandbyState(shouldSoloCpuStandby(kPracticeDrillNone, cfg, false), isStandby));
    CHECK(!isStandby);

    // P1 shield refill is ON in Wavedash, L-Cancel, Hover/Float, and Powershield drills...
    CHECK(shouldRefillHumanShield(kPracticeDrillWavedash));
    CHECK(shouldRefillHumanShield(kPracticeDrillLCancel));
    CHECK(shouldRefillHumanShield(kPracticeDrillFloatDjc));
    CHECK(shouldRefillHumanShield(kPracticeDrillPowershield));

    // ...and strictly OFF outside those drills (normal Lab / Scenarios / Ledgedash / RAR / DACUS / B-Reverse).
    CHECK(!shouldRefillHumanShield(kPracticeDrillNone));
    CHECK(!shouldRefillHumanShield(kPracticeDrillLedgedash));
    CHECK(!shouldRefillHumanShield(kPracticeDrillRar));
    CHECK(!shouldRefillHumanShield(kPracticeDrillDacus));
    CHECK(!shouldRefillHumanShield(kPracticeDrillBReverse));
    CHECK(!shouldRefillHumanShield(kPracticeDrillCancelSprint));
    CHECK(!shouldRefillHumanShield(kPracticeDrillFlowCourse));
    CHECK(!shouldRefillHumanShield(kPracticeDrillReactionLab));
    CHECK(!shouldRefillHumanShield(kPracticeDrillTechchaseEscape));
    CHECK(!shouldRefillHumanShield(kPracticeDrillRecoverySweetspot));
    CHECK(!shouldRefillHumanShield(kPracticeDrillCrouchCancel));
    CHECK(!shouldRefillHumanShield(kPracticeDrillSnakeRecovery));
}

TEST(tech_practice_drivers, powershield_physical_stall_jab_fires_against_wide_pushbox)
{
    PracticeConfig cfg;
    practiceConfigDefaults(cfg);
    cfg.psAttackMode = kPsAtkPhysical;
    PsCpuState st;
    memset(&st, 0, sizeof(st));
    st.rng = 0x12345678u;
    PsCpuInput in;
    memset(&in, 0, sizeof(in));
    in.cpuFtKind = 0x00; // Mario (physRange = 8.0f)
    in.cpuCanAct = true;
    in.cpuLr = -1.0f;
    in.hmnX = 0.0f;
    in.cpuX = 11.5f; // wide heavy pushbox prevents closing below 8.0u
    in.floorLeft = -60.0f;
    in.floorRight = 60.0f;

    bool swung = false;
    for (int f = 0; f < 20; f++)
    {
        PsCpuOutput out;
        stepPsPracticeCpu(in, cfg, st, out);
        if ((out.buttons & kPrBtnAttack) != 0u)
        {
            swung = true;
            break;
        }
    }
    CHECK(swung);
}

TEST(tech_practice_drivers, regression_heavy_ps_stall_edge_cancel_adapter_and_alc_djc)
{
    // 1. Heavy CPU (Giga Bowser 0x30) fires stall jab cleanly at wide pushbox separation (> 15u).
    {
        PracticeConfig cfg;
        practiceConfigDefaults(cfg);
        cfg.psAttackMode = kPsAtkPhysical;
        PsCpuState st;
        memset(&st, 0, sizeof(st));
        st.rng = 0xCAFEBABEu;
        PsCpuInput in;
        memset(&in, 0, sizeof(in));
        in.cpuFtKind = 0x30; // Giga Bowser
        in.cpuCanAct = true;
        in.cpuLr = -1.0f;
        in.hmnX = 0.0f;
        in.cpuX = 18.0f;
        in.floorLeft = -60.0f;
        in.floorRight = 60.0f;
        bool swung = false;
        for (int f = 0; f < 22; f++)
        {
            PsCpuOutput out;
            stepPsPracticeCpu(in, cfg, st, out);
            if ((out.buttons & kPrBtnAttack) != 0u)
            {
                swung = true;
                break;
            }
        }
        CHECK(swung);
    }

    // 2. L-Cancel hitlag adapter exempts same-frame edge-cancel into JumpAerial / AttackAir.
    {
        LcHitlagAdapterState as;
        lcAdapterResetAll(as);
        LcHitlagInput fin;
        memset(&fin, 0, sizeof(fin));
        fin.frame = 10;
        fin.status = tm::game::kStatusAttackAir;
        fin.eventCount = 1;
        fin.events[0].status = tm::game::kStatusAttackAir;
        fin.events[0].prev = tm::game::kStatusFall;
        CHECK(!lcHitlagAdapterStep(as, fin));

        memset(&fin, 0, sizeof(fin));
        fin.frame = 11;
        fin.status = tm::game::kStatusJumpAerial;
        fin.eventCount = 2;
        fin.events[0].status = tm::game::kStatusLandingAttackAir;
        fin.events[0].prev = tm::game::kStatusAttackAir;
        fin.events[0].lCancel = 0;
        fin.events[1].status = tm::game::kStatusJumpAerial;
        fin.events[1].prev = tm::game::kStatusLandingAttackAir;
        CHECK(!lcHitlagAdapterStep(as, fin));
        CHECK_EQ(0u, as.inAerial);
    }

    // 3. Float & DJC honors P+ Auto L-Cancel rule on DJC and Ganondorf DMF 0x18 landings.
    {
        FloatDjcSlot slot;
        floatDjcResetAll(slot);
        FloatDjcInput din;
        memset(&din, 0, sizeof(din));
        din.ftKind = kDrillFtNess;
        din.autoLCancelActive = 1u;
        din.frame = 10;
        din.status = tm::game::kStatusJumpAerial;
        din.eventCount = 1;
        din.events[0].status = tm::game::kStatusJumpAerial;
        din.events[0].prev = tm::game::kStatusFall;
        stepFloatDjc(din, slot);

        memset(&din, 0, sizeof(din));
        din.ftKind = kDrillFtNess;
        din.autoLCancelActive = 1u;
        din.frame = 11;
        din.status = tm::game::kStatusAttackAir;
        din.eventCount = 1;
        din.events[0].status = tm::game::kStatusAttackAir;
        din.events[0].prev = tm::game::kStatusJumpAerial;
        stepFloatDjc(din, slot);

        memset(&din, 0, sizeof(din));
        din.ftKind = kDrillFtNess;
        din.autoLCancelActive = 1u;
        din.frame = 18;
        din.status = tm::game::kStatusLandingAttackAir;
        din.eventCount = 1;
        din.events[0].status = tm::game::kStatusLandingAttackAir;
        din.events[0].prev = tm::game::kStatusAttackAir;
        din.events[0].lCancel = 0; // no manual press, ALC active!
        stepFloatDjc(din, slot);
        CHECK_EQ(static_cast<int>(kDjcLandLCancelOk), static_cast<int>(slot.last.djcLandOutcome));
        CHECK_EQ(1u, slot.last.djcLandedClean);
    }
}

TEST(tech_practice, wavedash_3d_zone_hit_ring_and_miss_chevron_fx)
{
    StageGeometry geom = mkBattlefieldGeom();
    WdZoneState z;
    wdZoneReset(z);

    // 1. Hit: 12f expanding emerald floor shockwave ring, monotonic alpha -> 0 and radius expansion.
    CHECK(spawnWavedashZone(z, 0.0f, 0.0f, 1.0f, 0.080f, geom, 1.60f));
    const float mid = 0.5f * (z.minX + z.maxX);
    CHECK_EQ(static_cast<u8>(kWdZoneHit), scoreWavedashZone(z, mid, true));
    CHECK_EQ(static_cast<u8>(kWdZoneHit), z.fxKind);
    CHECK_EQ(static_cast<u8>(kWdHitRingFrames), z.fxFrames);
    CHECK(fabsf(z.fxFootX - mid) < 0.001f);
    CHECK(fabsf(z.fxMissDir) < 0.001f);

    float prevAlpha = 1.1f;
    float prevOut = 0.0f;
    for (int f = 0; f < kWdHitRingFrames; f++)
    {
        float a = wdZoneFxAlpha(z.fxKind, z.fxFrames, z.fxMaxFrames);
        float rIn = 0.0f, rOut = 0.0f;
        wdZoneHitRingRadii(z.fxFrames, z.fxMaxFrames, rIn, rOut);
        CHECK(a > 0.0f && a < prevAlpha);
        CHECK(rOut > prevOut && rIn >= 0.4f && rIn < rOut);
        prevAlpha = a;
        prevOut = rOut;
        wdZoneTickFx(z);
    }
    CHECK_EQ(static_cast<u8>(0), z.fxFrames);
    CHECK_EQ(static_cast<u8>(kWdZoneNone), z.fxKind);
    CHECK_EQ(0.0f, wdZoneFxAlpha(z.fxKind, z.fxFrames, z.fxMaxFrames));

    // 2. Miss Too Short (facing right -> pad on right): chevron points +1.0f, holds 20f, fades 8f.
    CHECK_EQ(static_cast<u8>(kWdZoneShort), scoreWavedashZone(z, z.minX - 3.0f, true));
    CHECK_EQ(static_cast<u8>(kWdMissTotalFrames), z.fxFrames);
    CHECK(fabsf(z.fxMissDir - 1.0f) < 0.001f);
    for (int f = 0; f < kWdMissHoldFrames; f++)
    {
        CHECK(fabsf(wdZoneFxAlpha(z.fxKind, z.fxFrames, z.fxMaxFrames) - 1.0f) < 0.001f);
        wdZoneTickFx(z);
    }
    prevAlpha = 1.0f;
    for (int f = 0; f < kWdMissFadeFrames; f++)
    {
        float a = wdZoneFxAlpha(z.fxKind, z.fxFrames, z.fxMaxFrames);
        CHECK(a > 0.0f && a < prevAlpha);
        prevAlpha = a;
        wdZoneTickFx(z);
    }
    CHECK_EQ(static_cast<u8>(0), z.fxFrames);

    // 3. Miss Too Far (facing right -> slid past maxX): chevron points -1.0f back to pad.
    CHECK_EQ(static_cast<u8>(kWdZoneOvershoot), scoreWavedashZone(z, z.maxX + 3.0f, true));
    CHECK(fabsf(z.fxMissDir + 1.0f) < 0.001f);

    // 4. Failed wavedash inside pad X: foot-stop tick without misleading arrow (fxMissDir == 0).
    CHECK_EQ(static_cast<u8>(kWdZoneShort), scoreWavedashZone(z, mid, false));
    CHECK(fabsf(z.fxMissDir) < 0.001f);

    // 5. Left-facing pad (near right edge): Too Short points -1.0f, Too Far points +1.0f.
    CHECK(spawnWavedashZone(z, 62.0f, 0.0f, 1.0f, 0.025f, geom, 1.10f));
    CHECK(z.dir < 0.0f);
    CHECK_EQ(static_cast<u8>(kWdZoneShort), scoreWavedashZone(z, z.maxX + 2.0f, true));
    CHECK(fabsf(z.fxMissDir + 1.0f) < 0.001f);
    CHECK_EQ(static_cast<u8>(kWdZoneOvershoot), scoreWavedashZone(z, z.minX - 2.0f, true));
    CHECK(fabsf(z.fxMissDir - 1.0f) < 0.001f);
}

TEST(tech_practice, ledgedash_above_ledge_drop_spawn_and_regrab_pacing)
{
    // 1. Verified P+ 3.2.1b fighters across fast-faller, mid-weight, heavy, wide, and floaty archetypes:
    //    every fighter spawns cleanly above ledge (+5u..+18u), strictly outside floor ECB,
    //    strictly inside P+ Ledge.asm cliff-hang reach, and descends for 14-22f before grab.
    struct DropCase {
        CliffHangBox box;
        float gravity;
        float maxFall;
        float ecbHalf;
    };
    const DropCase cases[8] = {
        {{-4.18f,  8.88f, 11.49f,  9.40f}, 0.230f, 2.80f, 3.5f}, // Fox
        {{-4.20f,  8.92f, 11.55f,  9.45f}, 0.170f, 3.10f, 3.6f}, // Falco
        {{-3.96f,  9.90f, 11.88f,  9.90f}, 0.095f, 1.70f, 3.4f}, // Mario
        {{-3.90f, 11.21f,  9.75f, 10.73f}, 0.085f, 2.20f, 3.4f}, // Marth
        {{-3.76f,  5.64f, 12.37f, 12.81f}, 0.130f, 1.90f, 5.8f}, // Bowser
        {{-2.40f,  3.00f, 10.80f, 18.00f}, 0.200f, 2.80f, 8.5f}, // Giga Bowser
        {{-3.76f,  5.17f,  8.46f,  8.46f}, 0.064f, 1.30f, 3.0f}, // Jigglypuff
        {{-4.00f, 10.00f, 12.00f, 10.00f}, 0.069f, 1.60f, 3.3f}  // Luigi
    };
    for (int i = 0; i < 8; i++)
    {
        const DropCase& c = cases[i];
        float sx = 0.0f, sy = 0.0f;
        // Left ledge at (-68.4, 0.0), facing +1.
        computeCliffDropSpawn(-68.4f, 0.0f, 1.0f, c.box, c.gravity, c.maxFall, c.ecbHalf, sx, sy);
        const float dxL = -68.4f - sx;
        CHECK(dxL >= c.ecbHalf + 1.49f && dxL >= 4.99f);
        CHECK(dxL <= c.box.width + c.ecbHalf - 1.49f);
        CHECK(sy >= 5.0f && sy <= 18.0f);

        // Simulate free-fall from rest to first frame where bottom of cliff box touches ledgeY.
        float y = sy;
        float vy = 0.0f;
        int grabFrame = 0;
        for (int f = 1; f <= 40; f++)
        {
            vy += c.gravity;
            if (vy > c.maxFall) vy = c.maxFall;
            y -= vy;
            if (y + c.box.offsetY <= 0.0f)
            {
                grabFrame = f;
                break;
            }
        }
        CHECK(grabFrame >= 14 && grabFrame <= 22);

        // Right ledge mirror at (+85.56, 0.0), facing -1.
        computeCliffDropSpawn(85.56f, 0.0f, -1.0f, c.box, c.gravity, c.maxFall, c.ecbHalf, sx, sy);
        const float dxR = sx - 85.56f;
        CHECK(fabsf(dxR - dxL) < 0.001f);
        CHECK(sy >= 5.0f && sy <= 18.0f);
    }

    // Invalid inputs degrade gracefully to safe above-ledge fallback.
    CliffHangBox bad = {-99.0f, 99.0f, 0.0f, -5.0f};
    float fx = 0.0f, fy = 0.0f;
    computeCliffDropSpawn(-68.4f, 0.0f, 1.0f, bad, -1.0f, 0.0f, 99.0f, fx, fy);
    CHECK(fx <= -68.4f - 5.0f && fx >= -68.4f - 12.0f);
    CHECK(fy >= 5.0f && fy <= 18.0f);

    // 2. Drop-entry watchdog waits 40f (never interrupts a natural 14-22f fall).
    PracticeConfig cfg;
    practiceConfigDefaults(cfg);
    CHECK_EQ(static_cast<u8>(kLedgeStartDrop), cfg.ledgeStartMode);

    LedgeDriverState st;
    ledgeDriverReset(st);
    LedgeDriverInput in;
    memset(&in, 0, sizeof(in));
    in.hmnStatus = 0x0E; // Fall
    in.ledgeY = 0.0f;

    LedgeDriverAction act;
    stepLedgeDriver(in, cfg, st, act);
    CHECK(act.doSnap);
    CHECK_EQ(static_cast<u8>(kLedgeWatchdogDrop), st.snapWatchdog);
    for (int f = 0; f < 22; f++)
    {
        stepLedgeDriver(in, cfg, st, act);
        CHECK(!act.doSnap); // uninterrupted natural descent
    }
    in.hmnStatus = 0x73; // Cliff_Catch_Move
    stepLedgeDriver(in, cfg, st, act);
    CHECK(!act.doSnap);
    CHECK_EQ(static_cast<u8>(0), st.snapWatchdog);

    // 3. Mid-rep ledge regrab (including deep recovery drop below ledgeY - 48u!) NEVER force-resets.
    in.hmnStatus = 0x75; // Cliff_Wait
    stepLedgeDriver(in, cfg, st, act);
    in.hmnStatus = 0x0E; // Drop off ledge
    for (int f = 0; f < 50; f++)
    {
        in.hmnY = -12.0f - static_cast<float>(f) * 1.1f; // dips to -66u while recovering
        stepLedgeDriver(in, cfg, st, act);
        CHECK(!act.doSnap);
        CHECK_EQ(static_cast<u8>(0), st.waitGrace);
    }
    in.hmnStatus = 0x74; // Regrabs ledge cleanly!
    in.hmnY = -10.0f;
    stepLedgeDriver(in, cfg, st, act);
    CHECK(!act.doSnap);

    // 4. Regrabbing ledge (or tether reel-in) during post-rep waitGrace cancels auto-reset cleanly!
    in.hmnStatus = 0x00; // Landed ledgedash onstage
    in.ledgeSeq = 1;
    in.lastLedgeOutcome = 1; // kLedgeOutcomeLedgedash
    stepLedgeDriver(in, cfg, st, act);
    CHECK(st.waitGrace > 0u);
    for (int f = 0; f < 25; f++)
    {
        stepLedgeDriver(in, cfg, st, act);
        CHECK(!act.doSnap);
    }
    in.hmnStatus = 0x75; // Player wavedashed back to ledge before waitGrace expired
    stepLedgeDriver(in, cfg, st, act);
    CHECK_EQ(static_cast<u8>(0), st.waitGrace);
    in.hmnStatus = 0x0E; // Drops off ledge again -> must NOT snap!
    for (int f = 0; f < 50; f++)
    {
        stepLedgeDriver(in, cfg, st, act);
        CHECK(!act.doSnap);
    }

    // Tether reel-in (Air_Lasso 0x80) also cancels pending waitGrace without yanking P1.
    in.hmnStatus = 0x00;
    in.ledgeSeq = 2;
    in.lastLedgeOutcome = 3; // kLedgeOutcomeTourneyWinner -> 45f grace
    stepLedgeDriver(in, cfg, st, act);
    CHECK_EQ(static_cast<u8>(kLedgeGraceGroundedMiss - 1), st.waitGrace);
    in.hmnStatus = 0x80; // Air_Lasso_Catch
    stepLedgeDriver(in, cfg, st, act);
    CHECK_EQ(static_cast<u8>(0), st.waitGrace);
    CHECK(!act.doSnap);

    // 5. Grounded miss waits 45f; SD defers through Dead (0xBD) and snaps on Rebirth (0xBE).
    in.hmnStatus = 0x00;
    in.ledgeSeq = 3;
    in.lastLedgeOutcome = 7; // kLedgeOutcomeLandedNoDodge -> 45f grace
    int missFrame = -1;
    for (int f = 0; f < 55; f++)
    {
        stepLedgeDriver(in, cfg, st, act);
        if (act.doSnap)
        {
            missFrame = f;
            break;
        }
    }
    CHECK_EQ(kLedgeGraceGroundedMiss - 1, missFrame);

    in.hmnStatus = 0x75;
    stepLedgeDriver(in, cfg, st, act);
    in.hmnStatus = 0xBD; // Dead
    in.hmnOutOfPlay = true;
    in.ledgeSeq = 4;
    in.lastLedgeOutcome = 5; // kLedgeOutcomeSd
    for (int f = 0; f < 40; f++)
    {
        stepLedgeDriver(in, cfg, st, act);
        CHECK(!act.doSnap); // deferred during Dead
    }
    in.hmnStatus = 0xBE; // Rebirth
    stepLedgeDriver(in, cfg, st, act);
    CHECK(act.doSnap);

    // 6. On Ledge mode uses snappy 8f initial watchdog.
    cfg.ledgeStartMode = kLedgeStartOnLedge;
    ledgeDriverReset(st);
    in.hmnStatus = 0x00;
    in.hmnOutOfPlay = false;
    stepLedgeDriver(in, cfg, st, act);
    CHECK(act.doSnap);
    CHECK_EQ(static_cast<u8>(kLedgeWatchdogSnap), st.snapWatchdog);
}

TEST(tech_practice, ledgedash_no_ledge_and_single_ledge_stage_safety)
{
    PracticeConfig cfg;
    practiceConfigDefaults(cfg);
    cfg.ledgeAutoReset = 1;
    cfg.ledgeResetSide = kLedgeSideOpposite;

    // 1. No-ledge stage (missingLedgeMask = 3): never snaps, never spins watchdog,
    // even across D-Pad taps and Out-of-Play frames.
    LedgeDriverState st;
    memset(&st, 0, sizeof(st));
    ledgeDriverReset(st);

    LedgeDriverInput in;
    memset(&in, 0, sizeof(in));
    in.hmnStatus = 0x00;
    in.missingLedgeMask = 3u;
    LedgeDriverAction act;
    for (int f = 0; f < 80; f++)
    {
        in.dpadLeftEdge = (f == 10);
        in.dpadRightEdge = (f == 25);
        in.hmnOutOfPlay = (f == 40);
        stepLedgeDriver(in, cfg, st, act);
        CHECK(act.stageLacksLedges);
        CHECK(!act.doSnap);
        CHECK_EQ(static_cast<u8>(0), st.snapWatchdog);
        CHECK_EQ(0u, st.snapCount);
    }

    // 2. Single-ledge stage (right-only, e.g. Training Room Sandbag alt: missingLedgeMask = 1):
    // clamps activeSide to 1, ignores D-Pad Left, and Opposite reset stays on side 1.
    ledgeDriverReset(st);
    memset(&in, 0, sizeof(in));
    in.hmnStatus = 0x00;
    in.missingLedgeMask = 1u; // left missing, right valid
    stepLedgeDriver(in, cfg, st, act);
    CHECK(!act.stageLacksLedges);
    CHECK(act.doSnap);
    CHECK_EQ(static_cast<u8>(1), act.snapSide);

    in.hmnStatus = 0x75; // caught right ledge
    stepLedgeDriver(in, cfg, st, act);
    in.dpadLeftEdge = true; // missing side ignored
    stepLedgeDriver(in, cfg, st, act);
    CHECK(!act.doSnap);
    CHECK_EQ(static_cast<u8>(1), st.activeSide);

    // Trigger Opposite auto-reset: must stay clamped to right side (1).
    in.dpadLeftEdge = false;
    in.hmnStatus = 0x00;
    in.ledgeSeq = 1;
    in.lastLedgeOutcome = 5; // SD -> 16f grace
    bool resnapped = false;
    for (int f = 0; f < 30; f++)
    {
        stepLedgeDriver(in, cfg, st, act);
        if (act.doSnap)
        {
            resnapped = true;
            CHECK_EQ(static_cast<u8>(1), act.snapSide);
            break;
        }
    }
    CHECK(resnapped);
}

TEST(tech_practice, powershield_cast_overhaul_directional_shdl_fh_and_pull_toss)
{
    PracticeConfig cfg;
    practiceConfigDefaults(cfg);
    cfg.psAttackMode = kPsAtkProjectile;
    cfg.psCadence = kPsCadenceMedium;

    PsCpuState st;
    PsCpuInput in;
    PsCpuOutput out;

    // 1. Mewtwo stuck-in-0x117 safety release recovers even if idle in SpecialNHold.
    psCpuStateReset(st);
    st.cooldown = 0u;
    memset(&in, 0, sizeof(in));
    in.cpuFtKind = 0x26;
    in.cpuStatus = 0x117; // SpecialNHold
    in.cpuCanAct = false;
    in.cpuX = 20.0f;
    in.cpuLr = -1.0f;
    in.hmnX = -16.0f;
    in.floorLeft = -68.4f;
    in.floorRight = 68.4f;
    bool recovered = false;
    for (int f = 0; f < 20; f++)
    {
        stepPsPracticeCpu(in, cfg, st, out);
        if ((out.buttons & kPrBtnSpecial) != 0u)
        {
            recovered = true;
            break;
        }
    }
    CHECK(recovered);

    // 2. Fox SHDL (kProjFlagDoubleTap): High height fires 2 lasers in one short hop.
    psCpuStateReset(st);
    st.cooldown = 0u;
    cfg.psHeight = kPsHeightHigh;
    memset(&in, 0, sizeof(in));
    in.cpuFtKind = 0x06; // Fox
    in.cpuCanAct = true;
    in.cpuX = 20.0f;
    in.cpuLr = -1.0f;
    in.hmnX = -16.0f;
    in.floorLeft = -68.4f;
    in.floorRight = 68.4f;
    stepPsPracticeCpu(in, cfg, st, out);
    CHECK_EQ(static_cast<u32>(kPrBtnJump), out.buttons);
    in.cpuAir = true;
    int laserTaps = 0;
    for (int f = 0; f < 18; f++)
    {
        stepPsPracticeCpu(in, cfg, st, out);
        if ((out.buttons & kPrBtnSpecial) != 0u)
        {
            laserTaps++;
        }
    }
    CHECK_EQ(2, laserTaps);

    // 3. Mario Full-Hop Fireball (kProjFlagFullHop): holds Jump during jump squat until airborne.
    psCpuStateReset(st);
    st.cooldown = 0u;
    cfg.psHeight = kPsHeightMid;
    memset(&in, 0, sizeof(in));
    in.cpuFtKind = 0x00; // Mario
    in.cpuCanAct = true;
    in.cpuX = 16.0f;
    in.cpuLr = -1.0f;
    in.hmnX = -16.0f;
    in.floorLeft = -68.4f;
    in.floorRight = 68.4f;
    stepPsPracticeCpu(in, cfg, st, out);
    CHECK_EQ(static_cast<u32>(kPrBtnJump), out.buttons);
    CHECK_EQ(static_cast<u8>(kPsCpuJumpSquat), st.phase);
    for (int f = 0; f < 4; f++)
    {
        stepPsPracticeCpu(in, cfg, st, out);
        CHECK_EQ(static_cast<u32>(kPrBtnJump), out.buttons); // FH holds jump through jumpsquat
    }
    in.cpuAir = true;
    bool marioFired = false;
    for (int f = 0; f < 45; f++)
    {
        stepPsPracticeCpu(in, cfg, st, out);
        if ((out.buttons & kPrBtnSpecial) != 0u)
        {
            marioFired = true;
            break;
        }
    }
    CHECK(marioFired);

    // 4. Directional Side-B fighters (Samus, Link, Toon Link, Dedede, Ivysaur, Lucas, Ness):
    // emit Special + stickX toward P1.
    const int sideBFighters[7] = {0x03, 0x02, 0x29, 0x20, 0x1F, 0x1A, 0x0A};
    cfg.psHeight = kPsHeightGround;
    for (int i = 0; i < 7; i++)
    {
        const ProjectileProfile* p = findProjectileProfile(sideBFighters[i]);
        REQUIRE(p != NULL);
        psCpuStateReset(st);
        st.cooldown = 0u;
        memset(&in, 0, sizeof(in));
        in.cpuFtKind = sideBFighters[i];
        in.cpuCanAct = true;
        in.cpuX = static_cast<float>(p->spacing);
        in.cpuLr = -1.0f;
        in.hmnX = 0.0f;
        in.floorLeft = -68.4f;
        in.floorRight = 68.4f;
        stepPsPracticeCpu(in, cfg, st, out);
        CHECK_EQ(static_cast<u32>(kPrBtnSpecial), out.buttons);
        CHECK(out.stickX <= -0.90f);
        CHECK_NEAR(0.0f, out.stickY, 0.01f);
    }

    // 5. Up-B fighters (Yoshi aimed hold, Kirby grounded Final Cutter): emit Special + stickY > 0.9.
    const int upBFighters[2] = {0x04, 0x05};
    for (int i = 0; i < 2; i++)
    {
        const ProjectileProfile* p = findProjectileProfile(upBFighters[i]);
        REQUIRE(p != NULL);
        psCpuStateReset(st);
        st.cooldown = 0u;
        memset(&in, 0, sizeof(in));
        in.cpuFtKind = upBFighters[i];
        in.cpuCanAct = true;
        in.cpuX = static_cast<float>(p->spacing);
        in.cpuLr = -1.0f;
        in.hmnX = 0.0f;
        in.floorLeft = -68.4f;
        in.floorRight = 68.4f;
        stepPsPracticeCpu(in, cfg, st, out);
        CHECK_EQ(static_cast<u32>(kPrBtnSpecial), out.buttons);
        CHECK(out.stickY >= 0.90f);
    }

    // 6. Zelda Din's Fire hold+release & Snake Grenade hold+release steer forward during hold.
    const int holdSteerFighters[2] = {0x0D, 0x2E};
    for (int i = 0; i < 2; i++)
    {
        psCpuStateReset(st);
        st.cooldown = 0u;
        memset(&in, 0, sizeof(in));
        in.cpuFtKind = holdSteerFighters[i];
        in.cpuCanAct = true;
        in.cpuX = 36.0f;
        in.cpuLr = -1.0f;
        in.hmnX = 0.0f;
        in.floorLeft = -68.4f;
        in.floorRight = 68.4f;
        stepPsPracticeCpu(in, cfg, st, out);
        CHECK_EQ(static_cast<u32>(kPrBtnSpecial), out.buttons);
        CHECK_EQ(static_cast<u8>(kPsCpuFireHold), st.phase);
        stepPsPracticeCpu(in, cfg, st, out);
        CHECK_EQ(static_cast<u32>(kPrBtnSpecial), out.buttons);
        CHECK(out.stickX <= -0.80f);
    }

    // 7. Peach 2-step Turnip pull -> Forward Throw.
    psCpuStateReset(st);
    st.cooldown = 0u;
    memset(&in, 0, sizeof(in));
    in.cpuFtKind = 0x0C; // Peach
    in.cpuCanAct = true;
    in.cpuX = 34.0f;
    in.cpuLr = -1.0f;
    in.hmnX = 0.0f;
    in.floorLeft = -68.4f;
    in.floorRight = 68.4f;
    in.cpuHoldingItem = false;
    stepPsPracticeCpu(in, cfg, st, out);
    CHECK_EQ(static_cast<u32>(kPrBtnSpecial), out.buttons);
    CHECK(out.stickY <= -0.90f); // Step 1: Down-B pull
    CHECK_EQ(static_cast<u16>(12), st.cooldown);

    st.cooldown = 0u;
    in.cpuHoldingItem = true;
    stepPsPracticeCpu(in, cfg, st, out);
    CHECK_EQ(static_cast<u32>(kPrBtnAttack), out.buttons); // Step 2: Forward item throw
    CHECK(out.stickX <= -0.95f);

    // 8. Olimar 0-Pikmin pluck fallback -> Side-B Pikmin Throw once plucked.
    psCpuStateReset(st);
    st.cooldown = 0u;
    cfg.psHeight = kPsHeightLow;
    memset(&in, 0, sizeof(in));
    in.cpuFtKind = 0x19; // Olimar
    in.cpuCanAct = true;
    in.cpuX = 34.0f;
    in.cpuLr = -1.0f;
    in.hmnX = 0.0f;
    in.floorLeft = -68.4f;
    in.floorRight = 68.4f;
    in.cpuNeedPrep = true;
    stepPsPracticeCpu(in, cfg, st, out);
    CHECK_EQ(static_cast<u32>(kPrBtnSpecial), out.buttons); // Neutral-B pluck (ground forced)
    CHECK_NEAR(0.0f, out.stickX, 0.01f);
    CHECK_NEAR(0.0f, out.stickY, 0.01f);

    st.cooldown = 0u;
    cfg.psHeight = kPsHeightGround;
    in.cpuNeedPrep = false;
    stepPsPracticeCpu(in, cfg, st, out);
    CHECK_EQ(static_cast<u32>(kPrBtnSpecial), out.buttons); // Side-B Pikmin Throw
    CHECK(out.stickX <= -0.90f);
}
