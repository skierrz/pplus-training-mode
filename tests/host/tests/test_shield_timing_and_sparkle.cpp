// Host unit tests for CPU Shield Timing (First Gap vs Full Move), FrameRecord
// multi-hit wave tracking (frameDataMoreHits), and Tech Sparkle cue logic.
#include <string.h>

#include "extra/frame_data.h"
#include "extra/movement_fx_core.h"
#include "host/test.h"
#include "main/cpu/shield_timing_logic.h"
#include "main/game/status_ids.h"
#include "main/settings.h"

using namespace tm;

namespace {
    cpu::ShieldHoldInput baseHold()
    {
        cpu::ShieldHoldInput in;
        in.shieldTiming = cpu::kShieldTimingFullMove;
        in.attackerReadable = true;
        in.latchedStatus = game::kStatusAttackAirFirst;
        in.attackerStatus = game::kStatusAttackAirFirst;
        in.attackerHitstun = 0;
        in.attackerDamageHitlag = false;
        in.attackerCanAct = false;
        in.attackerHasMoreHits = true;
        in.distSq = 100.0f;
        in.holdFrames = 0;
        return in;
    }

    extra::MovementFxInput mkInput(s32 frame, u8 mode)
    {
        extra::MovementFxInput in;
        memset(&in, 0, sizeof(in));
        in.frame = frame;
        in.mode = mode;
        return in;
    }

    void addEv(extra::MovementFxInput& in, s16 status, s16 prev, u32 flags = 0)
    {
        extra::MovementFxEvent& e = in.events[in.eventCount++];
        e.status = status;
        e.prev = prev;
        e.flags = flags;
    }
}

TEST(shield_timing, full_move_holds_through_gaps_and_releases_on_every_exit_condition)
{
    cpu::ShieldHoldInput in = baseHold();
    CHECK(cpu::shouldHoldFullMoveShield(in));

    // First Gap mode never holds past shieldstun.
    in.shieldTiming = cpu::kShieldTimingFirstGap;
    CHECK(!cpu::shouldHoldFullMoveShield(in));
    in.shieldTiming = cpu::kShieldTimingFullMove;

    // Attacker finishes hits (e.g. single-hit move or after final wave).
    in.attackerHasMoreHits = false;
    CHECK(!cpu::shouldHoldFullMoveShield(in));
    in.attackerHasMoreHits = true;

    // Attacker lands into LandingAttackAir (status changes).
    in.attackerStatus = game::kStatusLandingAttackAir;
    CHECK(!cpu::shouldHoldFullMoveShield(in));
    in.attackerStatus = game::kStatusAttackAirFirst;

    // Attacker hits IASA / becomes actionable.
    in.attackerCanAct = true;
    CHECK(!cpu::shouldHoldFullMoveShield(in));
    in.attackerCanAct = false;

    // Attacker takes damage or hitstun.
    in.attackerHitstun = 5;
    CHECK(!cpu::shouldHoldFullMoveShield(in));
    in.attackerHitstun = 0;
    in.attackerDamageHitlag = true;
    CHECK(!cpu::shouldHoldFullMoveShield(in));
    in.attackerDamageHitlag = false;

    // Attacker drifts out of melee range (> 45 units).
    in.distSq = 50.0f * 50.0f;
    CHECK(!cpu::shouldHoldFullMoveShield(in));
    in.distSq = 100.0f;

    // Safety cap stops infinite rapid-jab locks.
    in.holdFrames = cpu::kFullMoveMaxHold;
    CHECK(!cpu::shouldHoldFullMoveShield(in));
    in.holdFrames = cpu::kFullMoveMaxHold - 1;
    CHECK(cpu::shouldHoldFullMoveShield(in));

    // Non-attack statuses are rejected (prevents projectile mis-latch).
    CHECK(cpu::isAttackerMoveStatus(game::kStatusAttackAirFirst));
    CHECK(cpu::isAttackerMoveStatus(game::kStatusSpecialN));
    CHECK(!cpu::isAttackerMoveStatus(game::kStatusWait));
    CHECK(!cpu::isAttackerMoveStatus(game::kStatusLanding));
    CHECK(!cpu::isAttackerMoveStatus(game::kStatusEscape));
}

TEST(shield_timing, frame_data_more_hits_distinguishes_single_hit_multihit_and_rehit)
{
    extra::FrameRecord rec;
    memset(&rec, 0, sizeof(rec));
    rec.flags = extra::kFdValid;

    // Single-hit move (e.g. Mario F-Smash or Fox Nair): hitWaves == 1 -> never delays OoS.
    rec.hitWaves = 1;
    rec.lastHitOn = 6.0f;
    rec.lastHitOff = 9.0f;
    CHECK(!extra::frameDataMoreHits(rec, 6.0f, true, false));
    CHECK(!extra::frameDataMoreHits(rec, 8.0f, true, false));

    // Meta Knight Fair (3 hits: f6-7, f10-11, f13-14): holds in f8-9 and f12 gaps,
    // releases once clock reaches lastHitOff (f14).
    rec.hitWaves = 3;
    rec.lastHitOn = 12.0f;
    rec.lastHitOff = 14.0f;
    CHECK(extra::frameDataMoreHits(rec, 7.0f, true, false));
    CHECK(extra::frameDataMoreHits(rec, 9.0f, true, false));
    CHECK(extra::frameDataMoreHits(rec, 11.0f, true, false));
    CHECK(extra::frameDataMoreHits(rec, 13.0f, true, false));
    CHECK(!extra::frameDataMoreHits(rec, 14.0f, true, false));
    CHECK(!extra::frameDataMoreHits(rec, 20.0f, true, false));

    // Lucas Nair (5 hits ending at f19, IASA at f39): releases immediately at f19
    // instead of waiting through 20f of airborne endlag.
    rec.hitWaves = 5;
    rec.lastHitOn = 16.0f;
    rec.lastHitOff = 19.0f;
    CHECK(extra::frameDataMoreHits(rec, 15.0f, true, false));
    CHECK(!extra::frameDataMoreHits(rec, 19.0f, true, false));

    // Fox Dair (7 hits, past kFdMaxHit=6): still tracks all 7 waves accurately.
    rec.hitWaves = 7;
    rec.lastHitOn = 23.0f;
    rec.lastHitOff = 24.0f;
    CHECK(extra::frameDataMoreHits(rec, 21.0f, true, false));
    CHECK(!extra::frameDataMoreHits(rec, 24.0f, true, false));

    // Active rehit hitbox (0x0615 SpecialOffensiveCollision with m_serialHitFrame > 0):
    // holds even with hitWaves == 1 while hitbox remains open.
    rec.hitWaves = 1;
    rec.lastHitOn = 4.0f;
    rec.lastHitOff = -1.0f;
    CHECK(extra::frameDataMoreHits(rec, 12.0f, true, true));
    CHECK(!extra::frameDataMoreHits(rec, 12.0f, true, false));

    // Infinite loop (Attack100 rapid jab): holds while kFdLoop is set.
    rec.flags = extra::kFdValid | extra::kFdLoop;
    CHECK(extra::frameDataMoreHits(rec, 25.0f, true, false));
}

TEST(tech_sparkle, modes_cover_perfect_wavedash_shorthop_both_and_no_duplicate)
{
    extra::MovementFxSlot slot;

    // 1. Perfect Wavedash mode (default): fires on f1 wavedash, silent on f2 wavedash and shorthop.
    extra::movementFxResetSlot(slot);
    extra::MovementFxInput in = mkInput(10, main::kMovementFxWavedash);
    addEv(in, game::kStatusJumpSquat, game::kStatusWait);
    CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, in));

    in = mkInput(13, main::kMovementFxWavedash);
    addEv(in, game::kStatusJump, game::kStatusJumpSquat, extra::kTsShortHopFlag);
    addEv(in, game::kStatusEscapeAir, game::kStatusJump);
    addEv(in, game::kStatusLandingFallSpecial, game::kStatusEscapeAir);
    CHECK_EQ(static_cast<u8>(extra::kMovementFxPerfectWavedash), extra::stepMovementFx(slot, in));

    // Late f2 wavedash does NOT sparkle.
    in = mkInput(20, main::kMovementFxWavedash);
    addEv(in, game::kStatusJumpSquat, game::kStatusWait);
    CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, in));
    in = mkInput(23, main::kMovementFxWavedash);
    addEv(in, game::kStatusJump, game::kStatusJumpSquat, extra::kTsShortHopFlag);
    CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, in));
    in = mkInput(24, main::kMovementFxWavedash);
    addEv(in, game::kStatusEscapeAir, game::kStatusJump);
    addEv(in, game::kStatusLandingFallSpecial, game::kStatusEscapeAir);
    CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, in));

    // 2. Shorthop mode: fires on clean shorthop (including SH aerial), silent on fullhop.
    extra::movementFxResetSlot(slot);
    in = mkInput(30, main::kMovementFxShorthop);
    addEv(in, game::kStatusJumpSquat, game::kStatusWait);
    CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, in));
    in = mkInput(33, main::kMovementFxShorthop);
    addEv(in, game::kStatusJump, game::kStatusJumpSquat, extra::kTsShortHopFlag);
    CHECK_EQ(static_cast<u8>(extra::kMovementFxShorthop), extra::stepMovementFx(slot, in));

    // Fullhop (no kTsShortHopFlag) is silent.
    in = mkInput(40, main::kMovementFxShorthop);
    addEv(in, game::kStatusJumpSquat, game::kStatusWait);
    extra::stepMovementFx(slot, in);
    in = mkInput(43, main::kMovementFxShorthop);
    addEv(in, game::kStatusJump, game::kStatusJumpSquat, 0);
    CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, in));

    // 3. Both mode: shorthop-button Frame-1 wavedash landing next frame fires ONLY Perfect Wavedash (no duplicate!).
    extra::movementFxResetSlot(slot);
    in = mkInput(50, main::kMovementFxBoth);
    addEv(in, game::kStatusJumpSquat, game::kStatusWait);
    CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, in));
    in = mkInput(53, main::kMovementFxBoth);
    addEv(in, game::kStatusJump, game::kStatusJumpSquat, extra::kTsShortHopFlag);
    addEv(in, game::kStatusEscapeAir, game::kStatusJump);
    CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, in));
    in = mkInput(54, main::kMovementFxBoth);
    addEv(in, game::kStatusLandingFallSpecial, game::kStatusEscapeAir);
    CHECK_EQ(static_cast<u8>(extra::kMovementFxPerfectWavedash), extra::stepMovementFx(slot, in));

    // 4. Off mode: always silent.
    extra::movementFxResetSlot(slot);
    in = mkInput(60, main::kMovementFxOff);
    addEv(in, game::kStatusJumpSquat, game::kStatusWait);
    extra::stepMovementFx(slot, in);
    in = mkInput(63, main::kMovementFxOff);
    addEv(in, game::kStatusJump, game::kStatusJumpSquat, extra::kTsShortHopFlag);
    addEv(in, game::kStatusEscapeAir, game::kStatusJump);
    addEv(in, game::kStatusLandingFallSpecial, game::kStatusEscapeAir);
    CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, in));
}

TEST(tech_sparkle, isolation_across_multiframe_wavedashes_and_modes)
{
    extra::MovementFxSlot slot;

    // 1. Perfect Wavedash mode: NEVER fires Shorthop on clean shorthop, SH aerial,
    //    or 2f/3f shorthop-button wavedashes.
    extra::movementFxResetSlot(slot);
    extra::MovementFxInput in = mkInput(100, main::kMovementFxWavedash);
    addEv(in, game::kStatusJumpSquat, game::kStatusWait);
    CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, in));
    in = mkInput(103, main::kMovementFxWavedash);
    addEv(in, game::kStatusJump, game::kStatusJumpSquat, extra::kTsShortHopFlag);
    CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, in));
    for (int f = 104; f <= 110; f++)
    {
        in = mkInput(f, main::kMovementFxWavedash);
        CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, in));
    }

    // 3f shorthop-button wavedash in Perfect Wavedash mode -> completely silent.
    extra::movementFxResetSlot(slot);
    in = mkInput(120, main::kMovementFxWavedash);
    addEv(in, game::kStatusJumpSquat, game::kStatusWait);
    extra::stepMovementFx(slot, in);
    in = mkInput(123, main::kMovementFxWavedash);
    addEv(in, game::kStatusJump, game::kStatusJumpSquat, extra::kTsShortHopFlag);
    CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, in));
    in = mkInput(125, main::kMovementFxWavedash);
    addEv(in, game::kStatusEscapeAir, game::kStatusJump);
    CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, in));
    in = mkInput(126, main::kMovementFxWavedash);
    addEv(in, game::kStatusLandingFallSpecial, game::kStatusEscapeAir);
    CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, in));

    // 2. Both mode: 2f and 3f shorthop-button wavedashes NEVER fire Shorthop sparkle.
    for (int delay = 1; delay <= 2; delay++)
    {
        extra::movementFxResetSlot(slot);
        in = mkInput(200, main::kMovementFxBoth);
        addEv(in, game::kStatusJumpSquat, game::kStatusWait);
        CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, in));
        in = mkInput(203, main::kMovementFxBoth);
        addEv(in, game::kStatusJump, game::kStatusJumpSquat, extra::kTsShortHopFlag);
        CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, in));
        for (int f = 1; f < delay; f++)
        {
            in = mkInput(203 + f, main::kMovementFxBoth);
            CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, in));
        }
        in = mkInput(203 + delay, main::kMovementFxBoth);
        addEv(in, game::kStatusEscapeAir, game::kStatusJump);
        CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, in));
        in = mkInput(204 + delay, main::kMovementFxBoth);
        addEv(in, game::kStatusLandingFallSpecial, game::kStatusEscapeAir);
        CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, in));
        // Subsequent idle frames stay silent (no delayed Shorthop leak).
        for (int f = 205 + delay; f <= 210 + delay; f++)
        {
            in = mkInput(f, main::kMovementFxBoth);
            CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, in));
        }
    }

    // 3. Both mode: clean shorthop emits Shorthop once after the 3f defer window.
    extra::movementFxResetSlot(slot);
    in = mkInput(300, main::kMovementFxBoth);
    addEv(in, game::kStatusJumpSquat, game::kStatusWait);
    CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, in));
    in = mkInput(303, main::kMovementFxBoth);
    addEv(in, game::kStatusJump, game::kStatusJumpSquat, extra::kTsShortHopFlag);
    CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, in));
    CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, mkInput(304, main::kMovementFxBoth)));
    CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, mkInput(305, main::kMovementFxBoth)));
    CHECK_EQ(static_cast<u8>(extra::kMovementFxShorthop), extra::stepMovementFx(slot, mkInput(306, main::kMovementFxBoth)));
    CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, mkInput(307, main::kMovementFxBoth)));

    // 4. Both mode: immediate SH aerial emits Shorthop right away (no extra lag) and only once.
    extra::movementFxResetSlot(slot);
    in = mkInput(400, main::kMovementFxBoth);
    addEv(in, game::kStatusJumpSquat, game::kStatusWait);
    extra::stepMovementFx(slot, in);
    in = mkInput(403, main::kMovementFxBoth);
    addEv(in, game::kStatusJump, game::kStatusJumpSquat, extra::kTsShortHopFlag);
    CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, in));
    in = mkInput(404, main::kMovementFxBoth);
    addEv(in, game::kStatusAttackAirFirst, game::kStatusJump);
    CHECK_EQ(static_cast<u8>(extra::kMovementFxShorthop), extra::stepMovementFx(slot, in));
    CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, mkInput(407, main::kMovementFxBoth)));

    // 5. Both mode: instant SH DJC (JumpAerial) and SH Zair (AirLasso) emit Shorthop immediately.
    extra::movementFxResetSlot(slot);
    in = mkInput(420, main::kMovementFxBoth);
    addEv(in, game::kStatusJumpSquat, game::kStatusWait);
    extra::stepMovementFx(slot, in);
    in = mkInput(423, main::kMovementFxBoth);
    addEv(in, game::kStatusJump, game::kStatusJumpSquat, extra::kTsShortHopFlag);
    CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, in));
    in = mkInput(424, main::kMovementFxBoth);
    addEv(in, game::kStatusJumpAerial, game::kStatusJump);
    CHECK_EQ(static_cast<u8>(extra::kMovementFxShorthop), extra::stepMovementFx(slot, in));

    extra::movementFxResetSlot(slot);
    in = mkInput(440, main::kMovementFxBoth);
    addEv(in, game::kStatusJumpSquat, game::kStatusWait);
    extra::stepMovementFx(slot, in);
    in = mkInput(443, main::kMovementFxBoth);
    addEv(in, game::kStatusJump, game::kStatusJumpSquat, extra::kTsShortHopFlag);
    CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, in));
    in = mkInput(444, main::kMovementFxBoth);
    addEv(in, game::kStatusAirLasso, game::kStatusJump);
    CHECK_EQ(static_cast<u8>(extra::kMovementFxShorthop), extra::stepMovementFx(slot, in));

    // 6. Repeated frame (pause / frame-advance freeze) keeps state intact; rewind clears pendingShorthop.
    extra::movementFxResetSlot(slot);
    in = mkInput(480, main::kMovementFxBoth);
    addEv(in, game::kStatusJumpSquat, game::kStatusWait);
    extra::stepMovementFx(slot, in);
    in = mkInput(483, main::kMovementFxBoth);
    addEv(in, game::kStatusJump, game::kStatusJumpSquat, extra::kTsShortHopFlag);
    CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, in));
    // Frozen frame 483 repeated does not lose pendingShorthop.
    CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, mkInput(483, main::kMovementFxBoth)));
    CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, mkInput(485, main::kMovementFxBoth)));
    CHECK_EQ(static_cast<u8>(extra::kMovementFxShorthop), extra::stepMovementFx(slot, mkInput(486, main::kMovementFxBoth)));

    // 7. Savestate rewind clears pendingShorthop cleanly.
    extra::movementFxResetSlot(slot);
    in = mkInput(500, main::kMovementFxBoth);
    addEv(in, game::kStatusJumpSquat, game::kStatusWait);
    extra::stepMovementFx(slot, in);
    in = mkInput(503, main::kMovementFxBoth);
    addEv(in, game::kStatusJump, game::kStatusJumpSquat, extra::kTsShortHopFlag);
    extra::stepMovementFx(slot, in);
    CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, mkInput(450, main::kMovementFxBoth)));
    CHECK_EQ(static_cast<u8>(extra::kMovementFxNone), extra::stepMovementFx(slot, mkInput(455, main::kMovementFxBoth)));
}

TEST(tech_sparkle, resolve_effect_covers_all_five_finite_styles)
{
    extra::MovementFxEffectSpec wdFlash = extra::resolveMovementFxEffect(extra::kMovementFxPerfectWavedash, main::kMovementFxStyleFlash);
    extra::MovementFxEffectSpec shFlash = extra::resolveMovementFxEffect(extra::kMovementFxShorthop, main::kMovementFxStyleFlash);
    CHECK_EQ(static_cast<u32>(extra::kTsEfSpFlash), wdFlash.effectId);
    CHECK_EQ(static_cast<u32>(extra::kTsEfSmashFlash), shFlash.effectId);

    extra::MovementFxEffectSpec wdStar = extra::resolveMovementFxEffect(extra::kMovementFxPerfectWavedash, main::kMovementFxStyleStarlight);
    extra::MovementFxEffectSpec shStar = extra::resolveMovementFxEffect(extra::kMovementFxShorthop, main::kMovementFxStyleStarlight);
    CHECK_EQ(static_cast<u32>(extra::kTsEfStarRodShot), wdStar.effectId);
    CHECK_EQ(static_cast<u32>(extra::kTsEfStarRodShibuki), shStar.effectId);
    CHECK(wdStar.scale < 0.5f);

    extra::MovementFxEffectSpec wdBlSm = extra::resolveMovementFxEffect(extra::kMovementFxPerfectWavedash, main::kMovementFxStyleBlossomSmall);
    extra::MovementFxEffectSpec wdBl = extra::resolveMovementFxEffect(extra::kMovementFxPerfectWavedash, main::kMovementFxStyleBlossom);
    CHECK_EQ(static_cast<u32>(extra::kTsEfRipStick), wdBlSm.effectId);
    CHECK_EQ(static_cast<u32>(extra::kTsEfRipStick), wdBl.effectId);
    CHECK(wdBlSm.scale < wdBl.scale);

    extra::MovementFxEffectSpec wdWs = extra::resolveMovementFxEffect(extra::kMovementFxPerfectWavedash, main::kMovementFxStyleWarpStar);
    extra::MovementFxEffectSpec shWs = extra::resolveMovementFxEffect(extra::kMovementFxShorthop, main::kMovementFxStyleWarpStar);
    CHECK_EQ(static_cast<u32>(extra::kTsEfWarpStarBreak), wdWs.effectId);
    CHECK_EQ(static_cast<u32>(extra::kTsEfStarRodShot), shWs.effectId);
    CHECK(wdWs.scale > wdStar.scale);

    // Out-of-range style falls back to Flash.
    extra::MovementFxEffectSpec fb = extra::resolveMovementFxEffect(extra::kMovementFxPerfectWavedash, 99);
    CHECK_EQ(static_cast<u32>(extra::kTsEfSpFlash), fb.effectId);
}
