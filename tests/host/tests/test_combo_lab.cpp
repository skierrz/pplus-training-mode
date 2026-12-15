// Host unit tests for the Combo Trainer core
// (src/extra/combo_lab_core.h): 1-frame Correct_None -> Correct_Air
// restore, comboTimerAdjustment, recoveryTrainer loop, and 7-meter ratios.
#include <math.h>
#include <string.h>

#include "extra/combo_lab_core.h"
#include "host/test.h"

using namespace tm;
using namespace tm::extra;

namespace {
    main::ComboTrainerSettings defaultCfg()
    {
        main::ComboTrainerSettings c;
        memset(&c, 0, sizeof(c));
        c.enabled = 1;
        c.enabledMeters = main::kMeterAll;
        return c;
    }

    ComboStepInput baseInput()
    {
        ComboStepInput in;
        memset(&in, 0, sizeof(in));
        in.status = 0x00;
        in.x = 20.0f;
        in.y = 0.0f;
        return in;
    }
}

TEST(combo_lab, noclip_sets_correct_none_on_reset_and_restores_grounded_correct_next_frame)
{
    main::ComboTrainerSettings cfg = defaultCfg();
    cfg.fixPosition = 1;
    cfg.fixedDamage = 42;

    ComboSlotState st;
    comboSlotReset(st);
    ComboStepAction act;

    // Frame 1: idle captures anchor.
    ComboStepInput in = baseInput();
    stepComboTrainer(cfg, in, st, act);
    CHECK(st.anchorValid);
    CHECK(!act.doWarp);

    // Frame 2: fighter enters hitstun.
    in.status = 0x45;
    in.hitstun = 10;
    in.air = true;
    stepComboTrainer(cfg, in, st, act);
    CHECK_EQ(static_cast<int>(kCrInCombo), static_cast<int>(st.comboPhase));
    CHECK(!act.doWarp);

    // Frame 3: hitstun drops to 0 -> triggers unified grounded warp directly to Correct_Ground_Cliff_Stop (2).
    in.status = 0x0E;
    in.hitstun = 0;
    stepComboTrainer(cfg, in, st, act);
    CHECK(act.doWarp);
    CHECK(!act.warpFalling);
    CHECK(act.applyFixedDamage);
    CHECK_EQ(static_cast<int>(kCorrectGroundCliffStop), static_cast<int>(st.lastCorrectWritten));
    CHECK_EQ(1u, st.resetCount);

    // Frame 4: steady state, no extra warp or restore needed.
    stepComboTrainer(cfg, in, st, act);
    CHECK(!act.doWarp);
    CHECK_EQ(static_cast<int>(kCorrectGroundCliffStop), static_cast<int>(st.lastCorrectWritten));
}

TEST(combo_lab, combo_timer_adjustment_negative_and_positive)
{
    // Negative adjustment (-5): resets 5 frames BEFORE hitstun hits 0.
    main::ComboTrainerSettings cfg = defaultCfg();
    cfg.fixPosition = 1;
    cfg.comboTimerAdjustment = -5;

    ComboSlotState st;
    comboSlotReset(st);
    ComboStepAction act;
    ComboStepInput in = baseInput();
    in.status = 0x45;
    in.hitstun = 10;
    stepComboTrainer(cfg, in, st, act); // eff = 5 -> armed
    CHECK_EQ(static_cast<int>(kCrInCombo), static_cast<int>(st.comboPhase));
    CHECK(!act.doWarp);

    in.hitstun = 5; // eff = 0 -> triggers reset early!
    stepComboTrainer(cfg, in, st, act);
    CHECK(act.doWarp);
    CHECK_EQ(1u, st.resetCount);

    // Positive adjustment (+3): delays reset 3 frames AFTER CPU escapes onstage.
    cfg.comboTimerAdjustment = 3;
    comboSlotReset(st);
    in.hitstun = 1;
    stepComboTrainer(cfg, in, st, act); // eff = 4 -> comboTimer = 4
    CHECK(!act.doWarp);

    // Mid-air non-escaping Fall must wait for escape before ticking reset delay.
    in.hitstun = 0;
    in.status = 0x0E;
    in.air = true;
    for (int f = 0; f < 5; f++)
    {
        stepComboTrainer(cfg, in, st, act);
        CHECK(!act.doWarp);
    }
    // Escapes via airdodge XLU -> ticks full 3f delay then warps!
    in.bodyIntangible = true;
    for (int f = 0; f < 3; f++)
    {
        stepComboTrainer(cfg, in, st, act);
        CHECK(!act.doWarp);
    }
    stepComboTrainer(cfg, in, st, act); // 4th frame: timer reaches 0 -> warps!
    CHECK(act.doWarp);
    CHECK_EQ(1u, st.resetCount);
}

TEST(combo_lab, recovery_trainer_loops_offstage_and_restores_correct)
{
    main::ComboTrainerSettings cfg = defaultCfg();
    cfg.recoveryTrainer = 1;
    cfg.randomizeDamage = 1;

    ComboSlotState st;
    comboSlotReset(st);
    ComboStepAction act;

    // Grounded on stage initially -> warps offstage immediately.
    ComboStepInput in = baseInput();
    in.landedSafeOnStage = true;
    stepComboTrainer(cfg, in, st, act);
    CHECK(act.doWarp);
    CHECK(act.warpFalling);
    CHECK(act.pickOffstagePos);
    CHECK(act.pickRandomDamage);
    CHECK_EQ(static_cast<int>(kCorrectAir), static_cast<int>(st.lastCorrectWritten));
    CHECK_EQ(1u, st.recoveryResets);

    // Next frame airborne offstage -> stays cleanly in Correct_Air (5) without re-warping.
    in.landedSafeOnStage = false;
    in.air = true;
    stepComboTrainer(cfg, in, st, act);
    CHECK_EQ(static_cast<int>(kCorrectAir), static_cast<int>(st.lastCorrectWritten));
    CHECK(!act.doWarp);

    // Drops below reset threshold -> warps offstage again.
    in.belowRecoveryReset = true;
    stepComboTrainer(cfg, in, st, act);
    CHECK(act.doWarp);
    CHECK(act.pickOffstagePos);
    CHECK_EQ(2u, st.recoveryResets);
}

TEST(combo_lab, seven_floating_meters_compute_exact_ratios_and_mask)
{
    ComboSlotState st;
    comboSlotReset(st);
    ComboMeterValues mv;
    ComboStepInput in = baseInput();

    // 1. Hitlag + Hitstun + DI
    in.hitlag = 8;
    in.hitstun = 20;
    in.stickX = 0.75f;
    in.stickY = -0.50f;
    computeComboMeters(main::kMeterAll, in, st, mv);
    CHECK((mv.activeMask & main::kMeterHitlag) != 0);
    CHECK((mv.activeMask & main::kMeterHitstun) != 0);
    CHECK((mv.activeMask & main::kMeterDi) != 0);
    CHECK(fabsf(mv.hitlagRatio - 1.0f) < 0.001f);
    CHECK(fabsf(mv.hitstunRatio - 1.0f) < 0.001f);
    CHECK(fabsf(mv.diX - 0.75f) < 0.001f);
    CHECK(fabsf(mv.diY + 0.50f) < 0.001f);

    // Halfway through hitlag & hitstun: ratios drop to 0.5 and DI stays latched.
    in.hitlag = 4;
    in.hitstun = 10;
    in.stickX = 0.0f;
    in.stickY = 0.0f;
    computeComboMeters(main::kMeterAll, in, st, mv);
    CHECK(fabsf(mv.hitlagRatio - 0.5f) < 0.001f);
    CHECK(fabsf(mv.hitstunRatio - 0.5f) < 0.001f);

    // 2. Shieldstun
    in.hitlag = 0;
    in.hitstun = 0;
    in.shieldStun = 12;
    computeComboMeters(main::kMeterAll, in, st, mv);
    CHECK((mv.activeMask & main::kMeterShieldstun) != 0);
    CHECK(fabsf(mv.shieldStunRatio - 1.0f) < 0.001f);
    in.shieldStun = 6;
    computeComboMeters(main::kMeterAll, in, st, mv);
    CHECK(fabsf(mv.shieldStunRatio - 0.5f) < 0.001f);

    // 3. Time until IASA
    in.shieldStun = 0;
    in.framesUntilIasa = 16;
    computeComboMeters(main::kMeterAll, in, st, mv);
    CHECK((mv.activeMask & main::kMeterIasa) != 0);
    CHECK(fabsf(mv.iasaRatio - 1.0f) < 0.001f);
    in.framesUntilIasa = 4;
    computeComboMeters(main::kMeterAll, in, st, mv);
    CHECK(fabsf(mv.iasaRatio - 0.25f) < 0.001f);

    // 4. Ledge intangibility (starts on ledge, persists after leaving ledge)
    in.framesUntilIasa = 0;
    in.onLedge = true;
    in.xluFrames = 30;
    computeComboMeters(main::kMeterAll, in, st, mv);
    CHECK((mv.activeMask & main::kMeterLedgeIntang) != 0);
    CHECK((mv.activeMask & main::kMeterIntang) == 0);
    in.onLedge = false;
    in.xluFrames = 15;
    computeComboMeters(main::kMeterAll, in, st, mv);
    CHECK((mv.activeMask & main::kMeterLedgeIntang) != 0);
    CHECK(fabsf(mv.ledgeIntangRatio - 0.5f) < 0.001f);

    // 5. General intangibility / invincibility (invFrames)
    in.xluFrames = 0;
    in.invFrames = 10;
    computeComboMeters(main::kMeterAll, in, st, mv);
    CHECK((mv.activeMask & main::kMeterIntang) != 0);
    CHECK(fabsf(mv.intangRatio - 1.0f) < 0.001f);

    // 6. Mask filtering: disabling a meter suppresses it cleanly.
    computeComboMeters(main::kMeterHitstun, in, st, mv);
    CHECK_EQ(0u, static_cast<unsigned>(mv.activeMask));
}

TEST(combo_lab, post_hitstun_delay_frame_trap_cancel_ko_reset_and_reset_p1)
{
    main::ComboTrainerSettings cfg = defaultCfg();
    cfg.fixPosition = 1;
    cfg.resetTarget = main::kComboResetBoth;
    cfg.resetDelay = main::kComboDelay30; // 30f post-hitstun escape window

    ComboSlotState st;
    comboSlotReset(st);
    ComboStepAction act;
    ComboStepInput in = baseInput();

    // Frame 0: capture anchor.
    stepComboTrainer(cfg, in, st, act);
    CHECK(st.anchorValid);

    // Hit 1: enter hitstun.
    in.status = 0x45;
    in.hitstun = 10;
    stepComboTrainer(cfg, in, st, act);
    CHECK(st.comboPhase == kCrInCombo && !act.doWarp);

    // Hitstun ends and CPU lands safely onstage: must NOT warp on frame 0; counts down 30f delay.
    in.status = 0x00;
    in.hitstun = 0;
    in.landedSafeOnStage = true;
    for (int f = 0; f < 10; f++)
    {
        stepComboTrainer(cfg, in, st, act);
        CHECK(!act.doWarp);
    }

    // Frame-trap hit during the 30f window cancels the timer and continues the string!
    in.status = 0x45;
    in.hitstun = 8;
    in.landedSafeOnStage = false;
    stepComboTrainer(cfg, in, st, act);
    CHECK(!act.doWarp);
    CHECK_EQ(static_cast<int>(kCrInCombo), static_cast<int>(st.comboPhase));

    // Hitstun ends again and CPU lands safe: wait full 30f delay -> warps on frame 31 with resetP1 = true.
    in.status = 0x00;
    in.hitstun = 0;
    in.landedSafeOnStage = true;
    for (int f = 0; f < 30; f++)
    {
        stepComboTrainer(cfg, in, st, act);
        CHECK(!act.doWarp);
    }
    stepComboTrainer(cfg, in, st, act);
    CHECK(act.doWarp);
    CHECK(act.resetP1);
    CHECK_EQ(1u, st.resetCount);

    // KO (Rebirth 0xBE) bypasses the 30f delay and resets immediately!
    in.status = 0x45;
    in.hitstun = 12;
    in.landedSafeOnStage = false;
    stepComboTrainer(cfg, in, st, act);
    in.status = 0xBE; // Rebirth
    in.hitstun = 0;
    stepComboTrainer(cfg, in, st, act);
    CHECK(act.doWarp);
    CHECK(act.resetP1);
    CHECK_EQ(2u, st.resetCount);

    // Yoshi tongue grab (0x107..0x10A) holds combo active without resetting.
    CHECK(isDownOrGrabStatus(0x107));
    CHECK(isDownOrGrabStatus(0x10A));
}

TEST(combo_lab, edgeguard_landed_safe_rejects_landing_lag_accepts_teeter_and_uses_grace)
{
    // Landing (0x16..0x18) and LandingFallSpecial (0x19) must NEVER count as landed safe.
    for (int st = 0x16; st <= 0x19; st++)
    {
        CHECK(!isLandedSafeOnStage(st, false, true, 0, 0, 0.0f, -68.0f, 68.0f));
    }
    // Non-actionable Wait/Guard, airborne, hitstun, hitlag, or offstage must be rejected.
    CHECK(!isLandedSafeOnStage(0x00, false, false, 0, 0, 0.0f, -68.0f, 68.0f));
    CHECK(!isLandedSafeOnStage(0x00, true, true, 0, 0, 0.0f, -68.0f, 68.0f));
    CHECK(!isLandedSafeOnStage(0x00, false, true, 4, 0, 0.0f, -68.0f, 68.0f));
    CHECK(!isLandedSafeOnStage(0x00, false, true, 0, 2, 0.0f, -68.0f, 68.0f));
    CHECK(!isLandedSafeOnStage(0x00, false, true, 0, 0, 75.0f, -68.0f, 68.0f));

    // Actionable grounded neutral / guard / crouch and Teeter (Ottoto 0x7C / 0x7D) are accepted.
    CHECK(isLandedSafeOnStage(0x00, false, true, 0, 0, 0.0f, -68.0f, 68.0f));
    CHECK(isLandedSafeOnStage(0x03, false, true, 0, 0, 10.0f, -68.0f, 68.0f));
    CHECK(isLandedSafeOnStage(0x12, false, true, 0, 0, 10.0f, -68.0f, 68.0f));
    CHECK(isLandedSafeOnStage(0x1B, false, true, 0, 0, 10.0f, -68.0f, 68.0f));
    CHECK(isLandedSafeOnStage(0x7C, false, false, 0, 0, 66.0f, -68.0f, 68.0f));
    CHECK(isLandedSafeOnStage(0x7D, false, false, 0, 0, -66.0f, -68.0f, 68.0f));

    // Grace delay after becoming actionable onstage, and cancellation if P1 lands a punish.
    main::ComboTrainerSettings cfg = defaultCfg();
    cfg.recoveryTrainer = 1;
    ComboSlotState st;
    comboSlotReset(st);
    ComboStepAction act;
    ComboStepInput in = baseInput();

    // Initial warp is immediate.
    in.landedSafeOnStage = true;
    stepComboTrainer(cfg, in, st, act);
    CHECK(act.doWarp);
    CHECK_EQ(1u, st.recoveryResets);

    // Spend 15 frames airborne offstage.
    in.landedSafeOnStage = false;
    in.air = true;
    for (int f = 0; f < 15; f++)
    {
        stepComboTrainer(cfg, in, st, act);
        CHECK(!act.doWarp);
    }

    // Lands in actionable Wait: must hold for kRecoveryGraceFrames before warping.
    in.air = false;
    in.landedSafeOnStage = true;
    for (int f = 0; f < 10; f++)
    {
        stepComboTrainer(cfg, in, st, act);
        CHECK(!act.doWarp);
    }
    // P1 punishes during grace: hitstun cancels the grace countdown cleanly.
    in.hitstun = 8;
    in.landedSafeOnStage = false;
    stepComboTrainer(cfg, in, st, act);
    CHECK(!act.doWarp);
    CHECK_EQ(0, static_cast<int>(st.recoveryGraceFrames));

    // Ledge grab triggers full kRecoveryGraceFrames countdown before next rep.
    in.hitstun = 0;
    in.onLedge = true;
    for (int f = 0; f < kRecoveryGraceFrames; f++)
    {
        stepComboTrainer(cfg, in, st, act);
        CHECK(!act.doWarp);
    }
    stepComboTrainer(cfg, in, st, act);
    CHECK(act.doWarp);
    CHECK_EQ(2u, st.recoveryResets);

    // KO -> Rebirth (0xBE) warps promptly (2f grace) for snappy Edgeguard flow.
    in.onLedge = false;
    in.outOfPlay = true;
    in.status = 0xBE;
    stepComboTrainer(cfg, in, st, act);
    CHECK(!act.doWarp);
    stepComboTrainer(cfg, in, st, act);
    CHECK(act.doWarp);
    CHECK_EQ(3u, st.recoveryResets);
}

TEST(combo_lab, edgeguard_ledge_trap_continuity_waits_for_stage_safe)
{
    main::ComboTrainerSettings cfg = defaultCfg();
    cfg.recoveryTrainer = 1;
    ComboSlotState st;
    comboSlotReset(st);
    ComboStepAction act;
    ComboStepInput in = baseInput();
    in.ignoreLedgeReset = true;

    // Rep 0 still warps offstage immediately even when ignoreLedgeReset is true.
    in.landedSafeOnStage = true;
    stepComboTrainer(cfg, in, st, act);
    CHECK(act.doWarp);
    CHECK_EQ(1u, st.recoveryResets);

    // Spend 15 frames airborne offstage.
    in.landedSafeOnStage = false;
    in.air = true;
    for (int f = 0; f < 15; f++)
    {
        stepComboTrainer(cfg, in, st, act);
        CHECK(!act.doWarp);
    }

    // Grabbing ledge and hanging for 60 frames must NOT trigger a reset.
    in.air = false;
    in.onLedge = true;
    in.status = 0x75; // CliffWait
    for (int f = 0; f < 60; f++)
    {
        stepComboTrainer(cfg, in, st, act);
        CHECK(!act.doWarp);
        CHECK_EQ(0, static_cast<int>(st.recoveryGraceFrames));
    }

    // Executing Cliff_Climb (0x77) or LandingFallSpecial (0x19) must NOT trigger reset.
    in.status = 0x77;
    for (int f = 0; f < 10; f++)
    {
        stepComboTrainer(cfg, in, st, act);
        CHECK(!act.doWarp);
    }
    in.onLedge = false;
    in.status = 0x19; // LandingFallSpecial
    for (int f = 0; f < 10; f++)
    {
        stepComboTrainer(cfg, in, st, act);
        CHECK(!act.doWarp);
    }

    // Becoming actionable onstage (Wait 0x00, landedSafeOnStage) ticks grace,
    // hitstun cancels grace, and full grace completes the reset cleanly.
    in.status = 0x00;
    in.landedSafeOnStage = true;
    for (int f = 0; f < 10; f++)
    {
        stepComboTrainer(cfg, in, st, act);
        CHECK(!act.doWarp);
    }
    in.hitstun = 6;
    in.landedSafeOnStage = false;
    stepComboTrainer(cfg, in, st, act);
    CHECK(!act.doWarp);
    CHECK_EQ(0, static_cast<int>(st.recoveryGraceFrames));

    in.hitstun = 0;
    in.landedSafeOnStage = true;
    for (int f = 0; f < kRecoveryGraceFrames; f++)
    {
        stepComboTrainer(cfg, in, st, act);
        CHECK(!act.doWarp);
    }
    stepComboTrainer(cfg, in, st, act);
    CHECK(act.doWarp);
    CHECK_EQ(2u, st.recoveryResets);

    // Rep 1 placed directly offstage by Edgeguard scenario (recoveryResets == 0 after
    // comboLabReset, recoveryAirFrames >= 12): ledge grab with ignoreLedgeReset must
    // NOT fire initialPlace or reset on ledge, and must wait for onstage safe + grace.
    comboSlotReset(st);
    in = baseInput();
    in.ignoreLedgeReset = true;
    in.air = true;
    for (int f = 0; f < 15; f++)
    {
        stepComboTrainer(cfg, in, st, act);
        CHECK(!act.doWarp);
    }
    in.air = false;
    in.onLedge = true;
    in.status = 0x74;
    for (int f = 0; f < 40; f++)
    {
        stepComboTrainer(cfg, in, st, act);
        CHECK(!act.doWarp);
    }
    in.onLedge = false;
    in.status = 0x00;
    in.landedSafeOnStage = true;
    for (int f = 0; f < kRecoveryGraceFrames; f++)
    {
        stepComboTrainer(cfg, in, st, act);
        CHECK(!act.doWarp);
    }
    stepComboTrainer(cfg, in, st, act);
    CHECK(act.doWarp);
    CHECK_EQ(1u, st.recoveryResets);
}

TEST(combo_lab, reset_target_both_cpu_only_savestate_fallback_and_no_reload_loop)
{
    // 1. P1 + CPU (default = 0): warps both P1 and CPU directly to Correct_Ground_Cliff_Stop.
    main::ComboTrainerSettings cfg = defaultCfg();
    cfg.fixPosition = 1;
    cfg.resetTarget = main::kComboResetBoth;
    ComboSlotState st;
    comboSlotReset(st);
    ComboStepAction act;
    ComboStepInput in = baseInput();

    stepComboTrainer(cfg, in, st, act);
    in.status = 0x45;
    in.hitstun = 6;
    stepComboTrainer(cfg, in, st, act);
    in.status = 0x00;
    in.hitstun = 0;
    stepComboTrainer(cfg, in, st, act);
    CHECK(act.doWarp);
    CHECK(act.resetP1);
    CHECK(!act.requestSavestateLoad);
    CHECK_EQ(static_cast<int>(kCorrectGroundCliffStop), static_cast<int>(st.lastCorrectWritten));
    stepComboTrainer(cfg, in, st, act);
    CHECK(!act.doWarp);

    // 2. CPU Only (1): warps CPU only (resetP1 == false) directly to Correct_Ground_Cliff_Stop.
    cfg.resetTarget = main::kComboResetCpuOnly;
    comboSlotReset(st);
    in = baseInput();
    stepComboTrainer(cfg, in, st, act);
    in.status = 0x45;
    in.hitstun = 6;
    stepComboTrainer(cfg, in, st, act);
    in.status = 0x00;
    in.hitstun = 0;
    stepComboTrainer(cfg, in, st, act);
    CHECK(act.doWarp);
    CHECK(!act.resetP1);
    CHECK(!act.requestSavestateLoad);
    CHECK_EQ(static_cast<int>(kCorrectGroundCliffStop), static_cast<int>(st.lastCorrectWritten));
    stepComboTrainer(cfg, in, st, act);
    CHECK(!act.doWarp);

    // 3. Savestate (2) with hasQuickSavestate == true: requests savestate load (no warp),
    //    clears drop state immediately, and NEVER loops after savestate load completes.
    cfg.resetTarget = main::kComboResetSavestate;
    comboSlotReset(st);
    in = baseInput();
    in.hasQuickSavestate = true;
    stepComboTrainer(cfg, in, st, act);
    in.status = 0x45;
    in.hitstun = 8;
    stepComboTrainer(cfg, in, st, act);
    CHECK_EQ(static_cast<int>(kCrInCombo), static_cast<int>(st.comboPhase));
    in.status = 0x00;
    in.hitstun = 0;
    stepComboTrainer(cfg, in, st, act);
    CHECK(act.requestSavestateLoad);
    CHECK(!act.doWarp);
    CHECK(!act.resetP1);
    CHECK_EQ(static_cast<int>(kCrIdle), static_cast<int>(st.comboPhase));
    CHECK_EQ(1u, st.resetCount);

    // Next frame before savestate load even finishes must NOT double-trigger.
    stepComboTrainer(cfg, in, st, act);
    CHECK(!act.requestSavestateLoad);
    CHECK(!act.doWarp);

    // Simulate lab::savestateLoaded() -> comboLabReset() completing:
    // neutral frames AND Rebirth (0xBE) frames must NOT trigger a reload loop!
    comboSlotReset(st);
    for (int f = 0; f < 10; f++)
    {
        stepComboTrainer(cfg, in, st, act);
        CHECK(!act.requestSavestateLoad);
        CHECK(!act.doWarp);
    }
    in.status = 0xBE;
    in.outOfPlay = true;
    stepComboTrainer(cfg, in, st, act);
    CHECK(!act.requestSavestateLoad);
    CHECK(!act.doWarp);

    // KO (Rebirth 0xBE) after hitstun with Savestate + hasQuickSavestate == true requests load cleanly.
    comboSlotReset(st);
    in = baseInput();
    in.hasQuickSavestate = true;
    stepComboTrainer(cfg, in, st, act);
    in.status = 0x45;
    in.hitstun = 10;
    stepComboTrainer(cfg, in, st, act);
    in.status = 0xBE;
    in.outOfPlay = true;
    in.hitstun = 0;
    stepComboTrainer(cfg, in, st, act);
    CHECK(act.requestSavestateLoad);
    CHECK(!act.doWarp);

    // 4. Savestate (2) with hasQuickSavestate == false: falls back cleanly to P1 + CPU warp!
    comboSlotReset(st);
    in = baseInput();
    in.hasQuickSavestate = false;
    stepComboTrainer(cfg, in, st, act);
    in.status = 0x45;
    in.hitstun = 6;
    stepComboTrainer(cfg, in, st, act);
    in.status = 0x00;
    in.hitstun = 0;
    stepComboTrainer(cfg, in, st, act);
    CHECK(!act.requestSavestateLoad);
    CHECK(act.doWarp);
    CHECK(act.resetP1);
    CHECK_EQ(static_cast<int>(kCorrectGroundCliffStop), static_cast<int>(st.lastCorrectWritten));
    stepComboTrainer(cfg, in, st, act);
    CHECK(!act.doWarp);
}

TEST(combo_lab, meter_toggle_off_clears_ledge_intang_and_peaks)
{
    ComboSlotState st;
    comboSlotReset(st);
    ComboMeterValues mv;
    ComboStepInput in = baseInput();

    // Acquire ledge intangibility and active meter peaks while meters are enabled.
    in.onLedge = true;
    in.xluFrames = 24;
    in.hitlag = 6;
    in.hitstun = 18;
    in.shieldStun = 9;
    in.framesUntilIasa = 12;
    in.stickX = 0.75f;
    in.stickY = -0.5f;
    computeComboMeters(main::kMeterAll, in, st, mv);
    CHECK(st.hadLedgeIntang);
    CHECK_EQ(24, st.maxLedgeIntang);
    CHECK_EQ(18, st.maxHitstun);
    CHECK((mv.activeMask & main::kMeterLedgeIntang) != 0);

    // Toggling enabledMeters off (trainer idle early-out) clears all 9 meter-tracking fields.
    comboSlotClearMeters(st);
    CHECK(!st.hadLedgeIntang);
    CHECK_EQ(0, st.maxHitlag);
    CHECK_EQ(0, st.maxHitstun);
    CHECK_EQ(0, st.maxShieldStun);
    CHECK_EQ(0, st.maxIasa);
    CHECK_EQ(0, st.maxLedgeIntang);
    CHECK_EQ(0, st.maxIntang);
    CHECK(st.diX == 0.0f && st.diY == 0.0f);

    // Re-enabling meters during respawn invincibility (xluFrames > 0, not on ledge)
    // must classify as general intangibility, NOT stale ledge intangibility.
    in = baseInput();
    in.onLedge = false;
    in.xluFrames = 60;
    computeComboMeters(main::kMeterAll, in, st, mv);
    CHECK(!st.hadLedgeIntang);
    CHECK((mv.activeMask & main::kMeterLedgeIntang) == 0);
    CHECK((mv.activeMask & main::kMeterIntang) != 0);
    CHECK_EQ(60, static_cast<int>(mv.intangFrames));
}

TEST(combo_lab, pplus_escape_triggered_combo_lab_pauses_extensions_offstage_and_ko_beat)
{
    main::ComboTrainerSettings cfg = defaultCfg();
    cfg.fixPosition = 1;
    cfg.resetTarget = main::kComboResetBoth;
    cfg.resetDelay = main::kComboDelay15; // 15f escape window

    ComboSlotState st;
    comboSlotReset(st);
    ComboStepAction act;
    ComboStepInput in = baseInput();
    stepComboTrainer(cfg, in, st, act);

    // Enter hitstun.
    in.status = 0x45;
    in.hitstun = 8;
    stepComboTrainer(cfg, in, st, act);
    CHECK_EQ(static_cast<int>(kCrInCombo), static_cast<int>(st.comboPhase));

    // Every P+ combo-extension state must pause reset completely (zero countdown).
    static const int kExtStatuses[] = {
        0x3E, // CaptureWait
        0x4A, // Down
        0x5A, // FuraFura (ShieldBreak)
        0x5D, // DamageSong (Sleep)
        0x5F, // Bind (Paralyze)
        0x61, // PassiveFb (Tech)
        0x6E, // TreadDamage (Footstool)
        0x71, // TreadFall (Footstool fall)
        0x7E, // MissFoot
        0x89, // Slip (Trip)
        0xC7, // Bury
        0xCA, // Ice (Freeze)
        0xD0, // Command grab
        0x108 // Yoshi capture
    };
    in.hitstun = 0;
    for (u32 i = 0; i < sizeof(kExtStatuses) / sizeof(kExtStatuses[0]); i++)
    {
        CHECK(isComboExtensionStatus(kExtStatuses[i]));
        in.status = kExtStatuses[i];
        in.landedSafeOnStage = true; // even if grounded, extension state pauses reset
        for (int f = 0; f < 25; f++)
        {
            stepComboTrainer(cfg, in, st, act);
            CHECK(!act.doWarp);
        }
    }

    // Offstage and P+ recovery states (Tether, Glide, Wall-Cling, Ledge) pause reset too!
    static const int kOffstageStatuses[] = { 0x68, 0x75, 0x80, 0x85 };
    in.landedSafeOnStage = false;
    for (u32 i = 0; i < sizeof(kOffstageStatuses) / sizeof(kOffstageStatuses[0]); i++)
    {
        CHECK(isOffstageRecoveryStatus(kOffstageStatuses[i]));
        in.status = kOffstageStatuses[i];
        in.hasActiveHitbox = true; // even hitbox during glide/wall/ledge pauses offstage edgeguard
        for (int f = 0; f < 25; f++)
        {
            stepComboTrainer(cfg, in, st, act);
            CHECK(!act.doWarp);
        }
    }
    in.status = 0x0E;
    in.offstage = true;
    in.hasActiveHitbox = true;
    for (int f = 0; f < 25; f++)
    {
        stepComboTrainer(cfg, in, st, act);
        CHECK(!act.doWarp);
    }

    // Onstage landing lag (0x16..0x19) and tumble (0x49) pause reset.
    in.offstage = false;
    in.hasActiveHitbox = false;
    in.status = 0x18; // LandingAttackAir
    for (int f = 0; f < 25; f++)
    {
        stepComboTrainer(cfg, in, st, act);
        CHECK(!act.doWarp);
    }

    // Active hitbox onstage triggers escape countdown (and persists even after hitbox ends!).
    in.status = 0x24; // Attack
    in.hasActiveHitbox = true;
    stepComboTrainer(cfg, in, st, act); // arms postResetTimer=15 -> decrements to 14
    CHECK_EQ(static_cast<int>(kCrEscapeWait), static_cast<int>(st.comboPhase));
    CHECK(!act.doWarp);
    in.hasActiveHitbox = false;
    for (int f = 0; f < 14; f++)
    {
        stepComboTrainer(cfg, in, st, act);
        CHECK(!act.doWarp);
    }
    stepComboTrainer(cfg, in, st, act);
    CHECK(act.doWarp);
    CHECK_EQ(1u, st.resetCount);

    // Super armor onstage triggers escape countdown.
    in = baseInput();
    in.status = 0x45;
    in.hitstun = 6;
    stepComboTrainer(cfg, in, st, act);
    in.status = 0x112;
    in.hitstun = 0;
    in.hasSuperArmor = true;
    for (int f = 0; f < 15; f++)
    {
        stepComboTrainer(cfg, in, st, act);
        CHECK(!act.doWarp);
    }
    stepComboTrainer(cfg, in, st, act);
    CHECK(act.doWarp);
    CHECK_EQ(2u, st.resetCount);

    // KO (0xBD Dead / 0x10B Standby, outOfPlay=true) defers warp until Rebirth (0xBE)
    // so Brawl's KO coroutine finishes cleanly and never strands CPU on angel platform.
    in = baseInput();
    in.status = 0x45;
    in.hitstun = 10;
    stepComboTrainer(cfg, in, st, act);
    in.status = 0xBD;
    in.hitstun = 0;
    in.outOfPlay = true;
    for (int f = 0; f < kComboKoResetFrames + 10; f++)
    {
        stepComboTrainer(cfg, in, st, act);
        CHECK(!act.doWarp);
    }
    in.status = 0x10B; // Standby
    stepComboTrainer(cfg, in, st, act);
    CHECK(!act.doWarp);
    in.status = 0xBE; // Rebirth -> fires warp immediately on frame 1
    stepComboTrainer(cfg, in, st, act);
    CHECK(act.doWarp);
    CHECK_EQ(3u, st.resetCount);
}

TEST(combo_lab, ness_high_dj_pkt2_safe_landing_and_lip_never_wedge_edgeguard)
{
    main::ComboTrainerSettings cfg = defaultCfg();
    cfg.recoveryTrainer = 1;
    ComboSlotState st;
    comboSlotReset(st);
    ComboStepAction act;

    // Simulate Rep 0 -> Rep 1 where Ness recovers onto the 2.0u cliff lip (floorLeftX - 1.5u)
    // in < 12 air frames with zero hits taken, then suffers a 1-frame flicker onstage.
    ComboStepInput in = baseInput();
    in.landedSafeOnStage = true;
    in.air = false;
    stepComboTrainer(cfg, in, st, act); // initial placement (recoveryResets == 1)
    CHECK(act.doWarp);
    CHECK_EQ(1u, st.recoveryResets);

    // Rep 1: Ness lands in just 6 air frames onto ledge lip (-69.5 on -68.0 floor -> within 2.5u lip!).
    CHECK(isLandedSafeOnStage(0x00, false, true, 0, 0, -69.5f, -68.0f, 68.0f));
    CHECK(isLandedSafeOnStage(0x86, false, true, 0, 0, 0.0f, -68.0f, 68.0f));  // GlideLanding
    CHECK(isLandedSafeOnStage(0x11D, false, true, 0, 0, 0.0f, -68.0f, 68.0f)); // grounded fighter-specific
    in.air = true;
    in.landedSafeOnStage = false;
    for (int f = 0; f < 6; f++)
    {
        stepComboTrainer(cfg, in, st, act);
        CHECK(!act.doWarp);
    }
    // Landed safely on cliff lip; even with < 12 air frames and a 1-frame unactionable flicker, MUST respawn!
    in.air = false;
    in.landedSafeOnStage = true;
    bool respawned = false;
    for (int f = 0; f < 60; f++)
    {
        in.landedSafeOnStage = (f != 25); // 1-frame status flicker onstage
        stepComboTrainer(cfg, in, st, act);
        if (act.doWarp)
        {
            respawned = true;
            break;
        }
    }
    CHECK(respawned);
    CHECK_EQ(2u, st.recoveryResets);

    // Unconditional 600f rep watchdog guarantees no fighter/stage combination can ever wedge Edgeguard.
    in.air = true;
    in.landedSafeOnStage = false;
    in.belowRecoveryReset = false;
    in.onLedge = false;
    respawned = false;
    for (int f = 0; f < kRecoveryRepWatchdog + 2; f++)
    {
        stepComboTrainer(cfg, in, st, act);
        if (act.doWarp)
        {
            respawned = true;
            break;
        }
    }
    CHECK(respawned);

    // Combo Lab: kCrEscapeWait MUST NOT wipe back to kCrInCombo on Landing (0x16..0x19),
    // and idle ceiling (180f) clears ledge/lip/unresponsive stalls cleanly.
    cfg.recoveryTrainer = 0;
    cfg.fixPosition = 1;
    cfg.resetDelay = main::kComboDelay15; // 15f
    comboSlotReset(st);
    in = baseInput();
    in.status = 0x45;
    in.hitstun = 10;
    stepComboTrainer(cfg, in, st, act);
    in.status = 0x24;
    in.hitstun = 0;
    in.hasActiveHitbox = true;
    stepComboTrainer(cfg, in, st, act);
    CHECK_EQ(static_cast<int>(kCrEscapeWait), static_cast<int>(st.comboPhase));
    in.hasActiveHitbox = false;
    in.status = 0x19; // LandingFallSpecial during escape wait MUST keep ticking down!
    bool labReset = false;
    for (int f = 0; f < 20; f++)
    {
        stepComboTrainer(cfg, in, st, act);
        if (act.doWarp)
        {
            labReset = true;
            break;
        }
    }
    CHECK(labReset);
}

TEST(combo_lab, overhead_bar_geometry_enlarged_clamped_and_whole_pixel_snapped)
{
    const float rawWidths[5] = {12.0f, 36.0f, 54.0f, 68.0f, 120.0f};
    const float xscales[2] = {0.75f, 1.0f}; // 16:9 and 4:3
    for (int xi = 0; xi < 2; xi++)
    {
        float xs = xscales[xi];
        float prevW = 0.0f;
        float prevH = 0.0f;
        for (int wi = 0; wi < 5; wi++)
        {
            OverheadBarGeom g;
            computeOverheadBarGeom(rawWidths[wi], xs, g);
            // Whole-pixel snapped invariants (480i CRT crispness).
            CHECK(fabsf(g.barW - floorf(g.barW + 0.5f)) < 0.001f);
            CHECK(fabsf(g.barH - floorf(g.barH + 0.5f)) < 0.001f);
            CHECK(fabsf(g.intangStackedH - floorf(g.intangStackedH + 0.5f)) < 0.001f);
            CHECK(fabsf(g.intangSoloH - floorf(g.intangSoloH + 0.5f)) < 0.001f);
            // Clamped enlarged bounds: 50..74 * xs wide, 10..12 main, 5..6 stacked + 2px gap, 8..9 solo.
            CHECK(g.barW >= floorf(50.0f * xs) && g.barW <= ceilf(74.0f * xs));
            CHECK(g.barH >= 10.0f && g.barH <= 12.0f);
            CHECK(g.intangStackedH >= 5.0f && g.intangStackedH <= 6.0f);
            CHECK(g.intangSoloH >= 8.0f && g.intangSoloH <= 9.0f);
            CHECK(fabsf(g.intangGap - 2.0f) < 0.001f);
            // Monotonic zoom proportionality within clamped bounds.
            CHECK(g.barW >= prevW);
            CHECK(g.barH >= prevH);
            prevW = g.barW;
            prevH = g.barH;
        }
    }
    // Extremes hit both ends of the enlarged range cleanly.
    OverheadBarGeom gMin, gMax;
    computeOverheadBarGeom(10.0f, 1.0f, gMin);
    computeOverheadBarGeom(120.0f, 1.0f, gMax);
    CHECK(fabsf(gMin.barW - 50.0f) < 0.001f);
    CHECK(fabsf(gMin.barH - 10.0f) < 0.001f);
    CHECK(fabsf(gMin.intangStackedH - 5.0f) < 0.001f);
    CHECK(fabsf(gMin.intangSoloH - 8.0f) < 0.001f);
    CHECK(fabsf(gMax.barW - 74.0f) < 0.001f);
    CHECK(fabsf(gMax.barH - 12.0f) < 0.001f);
    CHECK(fabsf(gMax.intangStackedH - 6.0f) < 0.001f);
    CHECK(fabsf(gMax.intangSoloH - 9.0f) < 0.001f);
}

TEST(combo_lab, overhead_bar_unified_flash_and_monotonic_fade_out)
{
    OverheadBarFadeState st;
    resetOverheadBarFade(st);
    CHECK(fabsf(overheadMainFadeAlpha(st.mainFadeRem, false)) < 0.001f);
    CHECK(fabsf(overheadIntangFadeAlpha(st.intangFadeRem, false)) < 0.001f);

    // Active main bar (IASA) + intang bar.
    u8 bothMask = static_cast<u8>(main::kMeterIasa | main::kMeterIntang);
    stepOverheadBarFade(st, bothMask, 0.75f, false);
    CHECK_EQ(1, static_cast<int>(st.mainWasActive));
    CHECK_EQ(0, static_cast<int>(st.mainFadeRem));
    CHECK(fabsf(st.lastIntangRatio - 0.75f) < 0.001f);

    // Main bar completes -> 3f emerald flash at full alpha, then 5f monotonic unified fade-out to 0!
    stepOverheadBarFade(st, 0u, 0.0f, false);
    CHECK_EQ(static_cast<int>(kOverheadCompleteTotal), static_cast<int>(st.mainFadeRem));
    CHECK_EQ(static_cast<int>(kOverheadFadeFrames), static_cast<int>(st.intangFadeRem));
    CHECK(fabsf(overheadMainFadeAlpha(st.mainFadeRem, false) - 1.0f) < 0.001f);
    CHECK(fabsf(overheadIntangFadeAlpha(st.intangFadeRem, false) - (5.0f / 6.0f)) < 0.001f);

    // Frame Advance freeze holds emerald flash clean and snaps fading bars cleanly to 0.
    CHECK(fabsf(overheadMainFadeAlpha(st.mainFadeRem, true) - 1.0f) < 0.001f);
    CHECK(fabsf(overheadIntangFadeAlpha(st.intangFadeRem, true)) < 0.001f);

    // Remaining 2 flash frames hold full 1.0f alpha (mainFadeRem = 7, 6).
    for (int f = 0; f < 2; f++)
    {
        stepOverheadBarFade(st, 0u, 0.0f, false);
        CHECK(st.mainFadeRem > kOverheadFadeFrames);
        CHECK(fabsf(overheadMainFadeAlpha(st.mainFadeRem, false) - 1.0f) < 0.001f);
    }

    // 5 unified fade frames decrease strictly monotonically to 0 (mainFadeRem = 5..1).
    float prevA = 1.0f;
    for (int f = 0; f < kOverheadFadeFrames; f++)
    {
        stepOverheadBarFade(st, 0u, 0.0f, false);
        CHECK(st.mainFadeRem > 0u && st.mainFadeRem <= kOverheadFadeFrames);
        float a = overheadMainFadeAlpha(st.mainFadeRem, false);
        CHECK(a > 0.0f && a < prevA);
        CHECK(fabsf(overheadMainFadeAlpha(st.mainFadeRem, true)) < 0.001f); // snaps to 0 when frozen
        prevA = a;
    }
    // Next frame settles completely at 0 (zero orphaned dark trough box).
    stepOverheadBarFade(st, 0u, 0.0f, false);
    CHECK_EQ(0, static_cast<int>(st.mainFadeRem));
    CHECK(fabsf(overheadMainFadeAlpha(st.mainFadeRem, false)) < 0.001f);
    CHECK(fabsf(overheadIntangFadeAlpha(st.intangFadeRem, false)) < 0.001f);

    // Out-of-play clears active fade immediately.
    stepOverheadBarFade(st, bothMask, 0.5f, false);
    stepOverheadBarFade(st, 0u, 0.0f, true);
    CHECK_EQ(0, static_cast<int>(st.mainFadeRem));
    CHECK_EQ(0, static_cast<int>(st.intangFadeRem));
}
