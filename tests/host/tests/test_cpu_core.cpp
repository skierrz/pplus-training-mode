// CPU actions, tech, reversals, SHFFL, and adaptive/ledge AI core tests.
#ifndef TM_CPU_BRAIN_PURE_ONLY
#define TM_CPU_BRAIN_PURE_ONLY
#endif
#include "extra/adaptive_cpu_core.h"
#include "extra/menu_descriptions.h"
#include "host/card.h"
#include "host/fakes.h"
#include "host/log.h"
#include "host/fixtures.h"
#include "host/test.h"
#include "main/cpu/actions.h"
#include "main/cpu/brain.h"
#include "main/cpu/clatter_logic.h"
#include "main/cpu/cpu_settings.h"
#include "main/cpu/di_logic.h"
#include "main/cpu/fighter_input.h"
#include "main/cpu/ledge_logic.h"
#include "main/cpu/shffl_core.h"
#include "main/cpu/tech_logic.h"
#include "main/game/status_ids.h"
#include "main/settings.h"
#include "main/storage/areas.h"
#include "main/storage/file_io.h"
#include "main/storage/format.h"
#include "main/storage/settings_file.h"
#include "main/storage/storage.h"
#include "main/ui/pages/cpu_rows.h"
#include "main/ui/pages/pages.h"
#include <math.h>
#include <stddef.h>
#include <string.h>

using namespace host::fix;

// ---- test_stage3f.cpp ----
namespace s3f_unit {
using namespace tm;
using namespace tm::cpu;
using namespace tm::extra;

// ---- 1. On-Ledge Reversal / CPU Ledge Option (ledge_logic.h) ----------------

TEST(stage3f_ledge, default_passes_through_and_non_cliff_statuses_ignore)
{
    LedgeState st;
    ledgeStateReset(st);
    LedgeInput out;

    // kLedgeDefault (0) must never claim the frame, even on Cliff_Wait (0x75).
    CHECK(!stepLedgeOption(kLedgeDefault, 0, game::kStatusCliffWait, 1.0f, 123u, st, out));
    CHECK(!out.active);
    CHECK_EQ(0u, out.buttons);
    CHECK_EQ(0.0f, out.x);
    CHECK_EQ(0.0f, out.y);

    // Non-cliff statuses (Wait 0x00, Fall 0x0E, Cliff_Jump1 0x79) must not fire.
    CHECK(!stepLedgeOption(kLedgeNeutral, 0, 0x00, 1.0f, 1u, st, out));
    CHECK(!stepLedgeOption(kLedgeNeutral, 0, 0x0E, 1.0f, 1u, st, out));
    CHECK(!stepLedgeOption(kLedgeDrop, 0, game::kStatusCliffJump1, -1.0f, 1u, st, out));
    CHECK(!st.active);
}

TEST(stage3f_ledge, all_concrete_options_and_facing_signs)
{
    // Left ledge (lr = +1.0f facing right toward stage) and right ledge (lr = -1.0f).
    const float facings[2] = {1.0f, -1.0f};
    for (int f = 0; f < 2; f++)
    {
        float lr = facings[f];
        LedgeState st;
        LedgeInput out;

        // Neutral (Cliff_Climb): stick toward stage (+lr, 0).
        ledgeStateReset(st);
        CHECK(stepLedgeOption(kLedgeNeutral, 0, game::kStatusCliffWait, lr, 0u, st, out));
        CHECK(out.active);
        CHECK_EQ(0u, out.buttons);
        CHECK_EQ(lr, out.x);
        CHECK_EQ(0.0f, out.y);

        // Roll (Cliff_Escape): guard button.
        ledgeStateReset(st);
        CHECK(stepLedgeOption(kLedgeRoll, 0, game::kStatusCliffWait, lr, 0u, st, out));
        CHECK(out.active);
        CHECK_EQ(static_cast<u32>(button::kGuard), out.buttons);
        CHECK_EQ(0.0f, out.x);
        CHECK_EQ(0.0f, out.y);

        // Attack (Cliff_Attack): attack button.
        ledgeStateReset(st);
        CHECK(stepLedgeOption(kLedgeAttack, 0, game::kStatusCliffWait, lr, 0u, st, out));
        CHECK(out.active);
        CHECK_EQ(static_cast<u32>(button::kAttack), out.buttons);
        CHECK_EQ(0.0f, out.x);
        CHECK_EQ(0.0f, out.y);

        // Jump (Cliff_Jump1..3): jump button.
        ledgeStateReset(st);
        CHECK(stepLedgeOption(kLedgeJump, 0, game::kStatusCliffWait, lr, 0u, st, out));
        CHECK(out.active);
        CHECK_EQ(static_cast<u32>(button::kJump), out.buttons);
        CHECK_EQ(0.0f, out.x);
        CHECK_EQ(0.0f, out.y);

        // Drop (Fall without fastfall): stick away (-lr, 0).
        ledgeStateReset(st);
        CHECK(stepLedgeOption(kLedgeDrop, 0, game::kStatusCliffWait, lr, 0u, st, out));
        CHECK(out.active);
        CHECK_EQ(0u, out.buttons);
        CHECK_EQ(-lr, out.x);
        CHECK_EQ(0.0f, out.y);
    }
}

TEST(stage3f_ledge, cliff_catch_startup_and_counter_delay)
{
    LedgeState st;
    ledgeStateReset(st);
    LedgeInput out;

    // During Cliff_Catch (0x74) startup frames, output stays neutral and delay
    // does not tick down until Cliff_Wait (0x75) begins.
    for (int i = 0; i < 4; i++)
    {
        CHECK(stepLedgeOption(kLedgeAttack, 3, game::kStatusCliffCatch, -1.0f, 7u, st, out));
        CHECK(out.active);
        CHECK_EQ(0u, out.buttons);
        CHECK_EQ(0.0f, out.x);
        CHECK(!st.active);
    }

    // First 3 frames of Cliff_Wait (counterDelay = 3) remain neutral.
    for (int i = 0; i < 3; i++)
    {
        CHECK(stepLedgeOption(kLedgeAttack, 3, game::kStatusCliffWait, -1.0f, 7u, st, out));
        CHECK(out.active);
        CHECK_EQ(0u, out.buttons);
        CHECK(st.active);
    }

    // Frame 4 of Cliff_Wait fires Attack immediately.
    CHECK(stepLedgeOption(kLedgeAttack, 3, game::kStatusCliffWait, -1.0f, 7u, st, out));
    CHECK_EQ(static_cast<u32>(button::kAttack), out.buttons);

    // Next frame pulses neutral so fresh edge retries work if still hanging.
    CHECK(stepLedgeOption(kLedgeAttack, 3, game::kStatusCliffWait, -1.0f, 7u, st, out));
    CHECK_EQ(0u, out.buttons);
    CHECK(stepLedgeOption(kLedgeAttack, 3, game::kStatusCliffWait, -1.0f, 7u, st, out));
    CHECK_EQ(static_cast<u32>(button::kAttack), out.buttons);
}

TEST(stage3f_ledge, random_covers_all_five_options_and_locks_per_grab)
{
    bool seen[kLedgeOptionCount];
    memset(seen, 0, sizeof(seen));
    for (u32 seed = 0; seed < 5; seed++)
    {
        LedgeState st;
        ledgeStateReset(st);
        LedgeInput out;
        CHECK(stepLedgeOption(kLedgeRandom, 0, game::kStatusCliffWait, 1.0f, seed, st, out));
        CHECK(st.chosen >= kLedgeNeutral && st.chosen <= kLedgeDrop);
        seen[st.chosen] = true;
        u8 locked = st.chosen;
        // Different RNG value on subsequent frames of the same grab keeps the choice locked.
        CHECK(stepLedgeOption(kLedgeRandom, 0, game::kStatusCliffWait, 1.0f, seed + 999u, st, out));
        CHECK_EQ(static_cast<int>(locked), static_cast<int>(st.chosen));
    }
    for (int opt = kLedgeNeutral; opt <= kLedgeDrop; opt++)
    {
        CHECK(seen[opt]);
    }
}

// ---- 2. Clatter / Mash-Rate Engine (clatter_logic.h) ------------------------

TEST(stage3f_clatter, classifies_all_four_clatter_families_and_excludes_exits)
{
    // Active clatter statuses (verified against BrawlHeaders ft/fighter.h).
    CHECK_EQ(static_cast<int>(kClatterBury), clatterKind(0xC7));      // Bury
    CHECK_EQ(static_cast<int>(kClatterBury), clatterKind(0xC8));      // Bury_Wait
    CHECK_EQ(static_cast<int>(kClatterIce), clatterKind(0xCA));       // Ice
    CHECK_EQ(static_cast<int>(kClatterFuraFura), clatterKind(0x59));  // FuraFura_Stand
    CHECK_EQ(static_cast<int>(kClatterFuraFura), clatterKind(0x5A));  // FuraFura
    CHECK_EQ(static_cast<int>(kClatterSleep), clatterKind(0x5C));     // Damage_Song_Start
    CHECK_EQ(static_cast<int>(kClatterSleep), clatterKind(0x5D));     // Damage_Song

    // Exit animations must NOT keep mashing.
    CHECK(!isClatterStatus(0xC9)); // Bury_Jump
    CHECK(!isClatterStatus(0xCB)); // Ice_Jump
    CHECK(!isClatterStatus(0x5B)); // FuraFura_End
    CHECK(!isClatterStatus(0x5E)); // Damage_Song_End
    CHECK(isClatterExitStatus(0xC9));
    CHECK(isClatterExitStatus(0xCB));
    CHECK(isClatterExitStatus(0x5B));
    CHECK(isClatterExitStatus(0x5E));

    // Ordinary statuses must not classify as clatter.
    CHECK(!isClatterStatus(0x00)); // Wait
    CHECK(!isClatterStatus(0x43)); // Damage
    CHECK(!isClatterStatus(0x3D)); // Capture_Pulled (handled by Grab Escape)
    CHECK(!isClatterStatus(0x75)); // Cliff_Wait
}

TEST(stage3f_clatter, mash_tiers_alternation_and_none_noop)
{
    CHECK_EQ(0, clatterMashChance(kMashNone));
    CHECK_EQ(40, clatterMashChance(kMashMedium));
    CHECK_EQ(65, clatterMashChance(kMashHigh));
    CHECK_EQ(100, clatterMashChance(kMashPerfect));

    bool flip = false;
    u32 btn = 0;
    float sx = 0.0f, sy = 0.0f;

    // kMashNone is always a no-op.
    CHECK(!stepClatterMash(kMashNone, 0xC8, 0, 0, 0, flip, btn, sx, sy));
    CHECK_EQ(0u, btn);
    CHECK_EQ(0.0f, sx);

    // Hitlag suppresses mashing.
    CHECK(!stepClatterMash(kMashPerfect, 0xC8, 4, 0, 0, flip, btn, sx, sy));

    // Threshold gating for Medium (40) and High (65).
    CHECK(stepClatterMash(kMashMedium, 0xC8, 0, 0, 39, flip, btn, sx, sy));
    CHECK(!stepClatterMash(kMashMedium, 0xC8, 0, 0, 40, flip, btn, sx, sy));
    CHECK(stepClatterMash(kMashHigh, 0x5A, 0, 0, 64, flip, btn, sx, sy));
    CHECK(!stepClatterMash(kMashHigh, 0x5A, 0, 0, 65, flip, btn, sx, sy));

    // Max (100) alternates A/B and +1.0/-1.0 stick X every single frame.
    flip = false;
    u32 prevBtn = 0;
    float prevX = 0.0f;
    for (int f = 0; f < 6; f++)
    {
        CHECK(stepClatterMash(kMashPerfect, 0x5D, 0, prevBtn, 99, flip, btn, sx, sy));
        CHECK(btn == button::kAttack || btn == button::kSpecial);
        if (f > 0)
        {
            CHECK(btn != prevBtn);
            CHECK(sx == -prevX);
        }
        CHECK(fabsf(sx) == 1.0f);
        CHECK_EQ(0.0f, sy);
        prevBtn = btn;
        prevX = sx;
    }
}

// ---- 3. fudgepop01 Adaptive CPU Backend (adaptive_cpu_core.h) ----

TEST(stage3f_adaptive, movement_tracker_ring_wrap_and_markov_probabilities)
{
    MovementTracker mt;
    mt.reset();
    CHECK_EQ(0u, mt.sampleCount());
    CHECK_EQ(static_cast<int>(kMovNone), static_cast<int>(mt.currentMov()));
    CHECK_EQ(0.0f, mt.approxChance(kMovAttack));
    CHECK_EQ(0.0f, mt.approxCommit());

    // Push > 128 alternating Idle -> Attack sequences to exercise circular wrap.
    for (int i = 0; i < 80; i++)
    {
        mt.trackStatus(0x00); // Wait -> kMovIdle
        mt.incrementTimer();
        mt.updateData(0, 128, 20, 100, 20, kMovIdle);

        mt.trackStatus(0x24); // Attack -> kMovAttack
        mt.incrementTimer();
        mt.updateData(0, 128, 20, 100, 20, kMovIdle);
    }
    // 160 pushes wraps 128-entry ring cleanly: idx == 160 % 128 == 32.
    CHECK_EQ(32u, static_cast<u32>(mt.currentIndex()));
    CHECK_EQ(160u, mt.sampleCount());
    CHECK_EQ(static_cast<int>(kMovAttack), static_cast<int>(mt.currentMov()));

    float atkProb = mt.approxChance(kMovAttack);
    float shdProb = mt.approxChance(kMovShield);
    float commit = mt.approxCommit();
    CHECK(atkProb > 0.25f);
    CHECK_EQ(0.0f, shdProb);
    CHECK(commit >= atkProb);
    CHECK(commit <= 1.0f);

    // Status-to-RPS mapping checks.
    CHECK_EQ(static_cast<int>(kRpsAttack), static_cast<int>(statusToRps(0x24)));  // Jab
    CHECK_EQ(static_cast<int>(kRpsAttack), static_cast<int>(statusToRps(0x112))); // SpecialN
    CHECK_EQ(static_cast<int>(kRpsGrab), static_cast<int>(statusToRps(0x34)));    // Catch
    CHECK_EQ(static_cast<int>(kRpsDefend), static_cast<int>(statusToRps(0x1B)));  // Guard
    CHECK_EQ(static_cast<int>(kRpsDefend), static_cast<int>(statusToRps(0x1E)));  // Escape
    CHECK_EQ(static_cast<int>(kRpsNull), static_cast<int>(statusToRps(0x00)));    // Wait
}

TEST(stage3f_adaptive, pattern_manager_fixes_slot14_wrap_and_latest_entry_start)
{
    PatternManager pm;
    pm.clearAll();

    // Push 14 Defends (slots 0..13), then 1 Attack into slot 14!
    // Upstream bug 1 wrapped at index 14 (skipping slot 14); our fix MUST
    // write slot 14 and wrap nextIndex to 0 on the 15th push.
    for (int i = 0; i < 14; i++)
    {
        pm.pushNew(0, kRpsDefend);
    }
    CHECK_EQ(14u, static_cast<u32>(pm.nextIndex(0)));
    pm.pushNew(0, kRpsAttack); // MUST land in slot 14!
    CHECK_EQ(0u, static_cast<u32>(pm.nextIndex(0)));
    CHECK_EQ(static_cast<int>(kRpsAttack), static_cast<int>(pm.entryAt(0, 14)));
    CHECK_EQ(15u, pm.count(0));

    // Upstream bug 2 started runCalc at nextIdx (slot 0, oldest/unwritten)
    // instead of (nextIdx + 14) % 15 (slot 14, most recent!).
    // With lookAmount = 1, runCalc MUST read ONLY slot 14 (the Attack)!
    int atk = 0, grab = 0, def = 0;
    pm.runCalc(0, 1, atk, grab, def);
    CHECK_EQ(1, atk);
    CHECK_EQ(0, grab);
    CHECK_EQ(0, def);
    CHECK_EQ(static_cast<int>(kRpsAttack), static_cast<int>(pm.dominantRps(0, 1)));
    CHECK(fabsf(pm.confidence(0, 1) - 1.0f) < 0.001f);

    // Full 15-slot confidence: 15 identical Grabs -> confidence == 1.0.
    pm.clear(1);
    for (int i = 0; i < 15; i++)
    {
        pm.pushNew(1, kRpsGrab);
    }
    CHECK_EQ(static_cast<int>(kRpsGrab), static_cast<int>(pm.dominantRps(1)));
    CHECK(fabsf(pm.confidence(1) - 1.0f) < 0.001f);

    // 6 identical Attacks -> (15+14+13+12+11+10)/120 = 75/120 = 0.625 >= 0.55.
    pm.clear(2);
    for (int i = 0; i < 6; i++)
    {
        pm.pushNew(2, kRpsAttack);
    }
    CHECK_EQ(static_cast<int>(kRpsAttack), static_cast<int>(pm.dominantRps(2)));
    CHECK(fabsf(pm.confidence(2) - 0.625f) < 0.001f);
}

TEST(stage3f_adaptive, rps_counter_bias_mapping_and_mode_gating)
{
    // Off and Track modes never bias CPU actions.
    CHECK_EQ(static_cast<int>(kBiasNone),
             static_cast<int>(chooseAdaptiveBias(kAdaptiveOff, kRpsAttack, 1.0f, false, 0)));
    CHECK_EQ(static_cast<int>(kBiasNone),
             static_cast<int>(chooseAdaptiveBias(kAdaptiveTrack, kRpsAttack, 1.0f, false, 0)));

    // Below confidence threshold (0.55) never biases.
    CHECK_EQ(static_cast<int>(kBiasNone),
             static_cast<int>(chooseAdaptiveBias(kAdaptiveActive, kRpsAttack, 0.54f, false, 0)));

    // Attack habit -> defensive response (Shield / Spotdodge / Grab).
    u8 atkBias0 = chooseAdaptiveBias(kAdaptiveActive, kRpsAttack, 0.70f, false, 0);
    u8 atkBias1 = chooseAdaptiveBias(kAdaptiveActive, kRpsAttack, 0.70f, false, 1);
    u8 atkBiasOos = chooseAdaptiveBias(kAdaptiveActive, kRpsAttack, 0.70f, true, 0);
    CHECK_EQ(static_cast<int>(kBiasShield), static_cast<int>(atkBias0));
    CHECK_EQ(static_cast<int>(kBiasSpotdodge), static_cast<int>(atkBias1));
    CHECK_EQ(static_cast<int>(kBiasGrab), static_cast<int>(atkBiasOos));

    // Grab habit -> evasive / interrupt response (Spotdodge / Jab / Jump).
    CHECK_EQ(static_cast<int>(kBiasSpotdodge),
             static_cast<int>(chooseAdaptiveBias(kAdaptiveActive, kRpsGrab, 0.75f, false, 0)));
    CHECK_EQ(static_cast<int>(kBiasJab),
             static_cast<int>(chooseAdaptiveBias(kAdaptiveActive, kRpsGrab, 0.75f, false, 1)));
    CHECK_EQ(static_cast<int>(kBiasJump),
             static_cast<int>(chooseAdaptiveBias(kAdaptiveActive, kRpsGrab, 0.75f, false, 2)));

    // Defend (Shield) habit -> Grab response.
    CHECK_EQ(static_cast<int>(kBiasGrab),
             static_cast<int>(chooseAdaptiveBias(kAdaptiveActive, kRpsDefend, 0.80f, false, 0)));
    CHECK_EQ(static_cast<int>(kBiasGrab),
             static_cast<int>(chooseAdaptiveBias(kAdaptiveActive, kRpsDefend, 0.80f, true, 0)));

    // Verify action index mapping matches actions.cpp kGround (0) and kShieldList (2).
    CHECK_EQ(2, adaptiveBiasToActionIndex(kBiasShield, 0));
    CHECK_EQ(1, adaptiveBiasToActionIndex(kBiasSpotdodge, 0));
    CHECK_EQ(3, adaptiveBiasToActionIndex(kBiasGrab, 0));
    CHECK_EQ(13, adaptiveBiasToActionIndex(kBiasJab, 0));
    CHECK_EQ(18, adaptiveBiasToActionIndex(kBiasJump, 0));
    CHECK_EQ(1, adaptiveBiasToActionIndex(kBiasGrab, 2));
    CHECK_EQ(4, adaptiveBiasToActionIndex(kBiasSpotdodge, 2));
    CHECK_EQ(2, adaptiveBiasToActionIndex(kBiasJump, 2));
}

TEST(stage3f_adaptive, lazy_weights_and_stationary_timer_do_not_inflate_samples)
{
    MovementTracker mt;
    mt.reset();
    CHECK(!mt.weightsDirty());

    mt.trackStatus(0x00); // Wait -> kMovIdle
    mt.updateData(0, 128, 20, 0, 0, kMovIdle);
    mt.trackStatus(0x24); // Attack -> kMovAttack
    mt.updateData(0, 128, 20, 0, 0, kMovIdle);
    mt.trackStatus(0x00);
    mt.updateData(0, 128, 20, 0, 0, kMovIdle);
    mt.trackStatus(0x24);
    mt.updateData(0, 128, 20, 0, 0, kMovIdle);

    // updateData marks weights dirty lazily without eager calcWeight computation.
    CHECK(mt.weightsDirty());
    CHECK_EQ(4u, mt.sampleCount());

    // Standing still for 100 frames increments duration without rolling over or
    // inflating sampleCount().
    for (int f = 0; f < 100; f++)
    {
        CHECK(!mt.incrementTimer());
    }
    CHECK_EQ(4u, mt.sampleCount());
    CHECK_EQ(100u, static_cast<u32>(mt.currentDuration()));
    CHECK(mt.weightsDirty());

    // First approxChance query computes weights lazily and clears weightsDirty.
    float atkProb = mt.approxChance(kMovAttack);
    CHECK(!mt.weightsDirty());
    CHECK(atkProb > 0.0f);

    // Continuing to 254 frames triggers rollover exactly once.
    bool sawRollover = false;
    for (int f = 100; f < 254; f++)
    {
        if (mt.incrementTimer())
        {
            sawRollover = true;
            CHECK_EQ(253, f);
        }
    }
    CHECK(sawRollover);
    CHECK(mt.weightsDirty());
}

TEST(stage3f_adaptive, peek_commit_semantics_and_guard_neutral_gating)
{
    u32 mix = 0;
    u16 cooldown = 0;
    u32 biasAction = 0;
    u32 biasTriggers = 0;

    // Peek in counter does not mutate mix, cooldown, biasAction, or biasTriggers.
    int peekIdx = selectAdaptiveAction(kAdaptiveActive, kRpsAttack, 0.80f, 0, true, false, 15.0f, 65.0f, false, mix,
                                       cooldown, 28, biasAction, biasTriggers);
    CHECK_EQ(2, peekIdx); // Shield (mix == 0)
    CHECK_EQ(0u, mix);
    CHECK_EQ(0u, static_cast<u32>(cooldown));
    CHECK_EQ(0u, biasAction);
    CHECK_EQ(0u, biasTriggers);

    // Repeated peeks return the same candidate without skipping mixup steps.
    int peekIdx2 = selectAdaptiveAction(kAdaptiveActive, kRpsAttack, 0.80f, 0, true, false, 15.0f, 65.0f, false, mix,
                                        cooldown, 28, biasAction, biasTriggers);
    CHECK_EQ(2, peekIdx2);
    CHECK_EQ(0u, mix);
    CHECK_EQ(0u, biasTriggers);

    // Commit advances mixCounter and increments biasTriggers exactly once.
    int commitIdx = selectAdaptiveAction(kAdaptiveActive, kRpsAttack, 0.80f, 0, true, false, 15.0f, 65.0f, true, mix,
                                         cooldown, 28, biasAction, biasTriggers);
    CHECK_EQ(2, commitIdx);
    CHECK_EQ(1u, mix);
    CHECK_EQ(static_cast<u32>(kBiasShield), biasAction);
    CHECK_EQ(1u, biasTriggers);

    // Guarding CPU in neutral idle (inCounter=false, inGuard=true) must NOT drop
    // shield to run a grounded neutral script.
    int guardIdle = selectAdaptiveAction(kAdaptiveActive, kRpsAttack, 0.80f, 0, false, true, 15.0f, 65.0f, true, mix,
                                         cooldown, 28, biasAction, biasTriggers);
    CHECK_EQ(-1, guardIdle);
    CHECK_EQ(1u, mix);
    CHECK_EQ(1u, biasTriggers);

    // Unguarded neutral idle commits once and arms neutralCooldown.
    int neutralIdx = selectAdaptiveAction(kAdaptiveActive, kRpsAttack, 0.80f, 0, false, false, 15.0f, 65.0f, true, mix,
                                          cooldown, 28, biasAction, biasTriggers);
    CHECK_EQ(1, neutralIdx); // Spotdodge (mix == 1)
    CHECK_EQ(2u, mix);
    CHECK_EQ(28u, static_cast<u32>(cooldown));
    CHECK_EQ(static_cast<u32>(kBiasSpotdodge), biasAction);
    CHECK_EQ(2u, biasTriggers);

    // Active cooldown suppresses further neutral triggers, while counters still work.
    CHECK_EQ(-1, selectAdaptiveAction(kAdaptiveActive, kRpsAttack, 0.80f, 0, false, false, 15.0f, 65.0f, false, mix,
                                      cooldown, 28, biasAction, biasTriggers));
    CHECK_EQ(1, selectAdaptiveAction(kAdaptiveActive, kRpsAttack, 0.80f, 2, true, true, 15.0f, 65.0f, false, mix,
                                     cooldown, 28, biasAction, biasTriggers)); // Grab OoS
}

TEST(stage3f, adaptive_hud_view_and_layout_box)
{
    PatternManager pm;
    pm.clearAll();
    AdaptiveHudView v;

    // Off mode zeroes view.
    adaptiveBuildHudView(kAdaptiveOff, pm, 0, kBiasNone, v);
    CHECK_EQ(0u, v.rpsCount);
    CHECK_EQ(0, static_cast<int>(v.atkPct + v.grabPct + v.defPct));

    // Track mode with zero samples -> waiting state.
    adaptiveBuildHudView(kAdaptiveTrack, pm, 0, kBiasNone, v);
    CHECK_EQ(0u, v.rpsCount);
    CHECK(!v.confident);
    CHECK_EQ(static_cast<int>(kBiasNone), static_cast<int>(v.biasAction));

    // Feed heavy Attack habit -> percentages sum to 100%, confident read, Adaptive shows Shield/Spotdodge bias.
    for (int i = 0; i < 10; i++)
    {
        pm.pushNew(0, (i % 5 == 0) ? kRpsGrab : kRpsAttack);
    }
    adaptiveBuildHudView(kAdaptiveTrack, pm, 0, kBiasShield, v);
    CHECK_EQ(10u, v.rpsCount);
    CHECK_EQ(100, static_cast<int>(v.atkPct + v.grabPct + v.defPct));
    CHECK(v.atkPct > v.grabPct && v.atkPct >= 70);
    CHECK_EQ(static_cast<int>(kRpsAttack), static_cast<int>(v.dominantRps));
    CHECK(v.confident);
    CHECK_EQ(static_cast<int>(kBiasNone), static_cast<int>(v.biasAction)); // Track never fires bias

    adaptiveBuildHudView(kAdaptiveActive, pm, 0, kBiasNone, v);
    CHECK(v.confident);
    CHECK(v.biasAction == kBiasShield || v.biasAction == kBiasSpotdodge);
    CHECK(strcmp(adaptiveRpsLabel(kRpsAttack), "Attack") == 0);
    CHECK(strcmp(adaptiveRpsLabel(kRpsGrab), "Grab") == 0);
    CHECK(strcmp(adaptiveRpsLabel(kRpsDefend), "Defend") == 0);
    CHECK(strcmp(adaptiveBiasLabel(kBiasShield), "Shield") == 0);
    CHECK(strcmp(adaptiveBiasLabel(kBiasSpotdodge), "Spotdodge") == 0);
    CHECK(strcmp(adaptiveBiasLabel(kBiasJump), "Short Hop") == 0);
}
} // namespace s3f_unit

// ---- test_cpu_actions.cpp ----
namespace cpu_act_unit {
using namespace tm::cpu;

namespace {
    enum {
        kMario = 0x0,
        kFox = 0x6,
        kNess = 0xA,
        kPeach = 0xC,
        kGanon = 0x14,
        kLucas = 0x1A,
        kMewtwo = 0x26
    };

    const Step* lastStep(const Action* a)
    {
        const Step* s = a->steps;
        while (s[1].frames != 0)
        {
            s++;
        }
        return s;
    }
}

TEST(cpu_actions, fits_kind_for_float_and_djc)
{
    const int lists[2] = {kListGround, kListShield};
    const int floatStarts[2] = {kGroundFloatNair, kShieldFloatNair};

    for (int l = 0; l < 2; l++)
    {
        for (int i = 0; i < 5; i++)
        {
            const Action* f = action(lists[l], floatStarts[l] + i);
            CHECK(f != NULL);
            CHECK((f->flags & kForFloat) != 0);
            CHECK(fitsKind(f, kPeach));
            CHECK(fitsKind(f, kMewtwo));
            CHECK(fitsKind(f, kGanon));
            CHECK(!fitsKind(f, kMario));
            CHECK(!fitsKind(f, kFox));
            CHECK(!fitsKind(f, kNess));
            CHECK(!fitsKind(f, kLucas));

            const Action* d = action(lists[l], floatStarts[l] - 5 + i);
            CHECK(d != NULL);
            CHECK((d->flags & kForDjc) != 0);
            CHECK(fitsKind(d, kNess));
            CHECK(fitsKind(d, kLucas));
            CHECK(fitsKind(d, kMewtwo));
            CHECK(!fitsKind(d, kGanon));
            CHECK(!fitsKind(d, kPeach));
            CHECK(!fitsKind(d, kFox));
        }
    }
}

TEST(cpu_actions, action_for_returns_ganon_float_scripts_vs_peach_mewtwo)
{
    const int lists[2] = {kListGround, kListShield};
    const s8 wantX[5] = {0, 100, -100, 0, 0};
    const s8 wantY[5] = {0, 0, 0, 100, -100};
    const u8 wantRef[5] = {kRefAbs, kRefForward, kRefForward, kRefAbs, kRefAbs};
    const u16 wantBtn[5] = {
        button::kAttack,
        button::kAttack | button::kSmash | button::kCStick,
        button::kAttack | button::kSmash | button::kCStick,
        button::kAttack | button::kSmash | button::kCStick,
        button::kAttack | button::kSmash | button::kCStick
    };

    const int floatStarts[2] = {kGroundFloatNair, kShieldFloatNair};
    for (int l = 0; l < 2; l++)
    {
        int list = lists[l];
        int float0 = floatStarts[l];

        // Non-technique action passes through identically for all fighters.
        const Action* plain = action(list, 1);
        CHECK(plain != NULL);
        CHECK(actionFor(list, 1, kGanon) == plain);
        CHECK(actionFor(list, 1, kPeach) == plain);
        CHECK(actionFor(list, 1, kMario) == plain);

        // None / out-of-range returns NULL.
        CHECK(actionFor(list, 0, kGanon) == NULL);
        CHECK(actionFor(list, actionCount(list), kGanon) == NULL);

        for (int i = 0; i < 5; i++)
        {
            int idx = float0 + i;
            const Action* base = action(list, idx);
            const Action* peach = actionFor(list, idx, kPeach);
            const Action* mewtwo = actionFor(list, idx, kMewtwo);
            const Action* ganon = actionFor(list, idx, kGanon);

            // Peach and Mewtwo get the table's jump+down float scripts.
            CHECK(peach == base);
            CHECK(mewtwo == base);
            CHECK_EQ(kUntilSpecial, peach->steps[1].until);
            CHECK_EQ(-100, peach->steps[1].y);

            // Characters without float get NULL.
            CHECK(actionFor(list, idx, kMario) == NULL);
            CHECK(actionFor(list, idx, kFox) == NULL);
            CHECK(actionFor(list, idx, kNess) == NULL);

            // Ganondorf gets his airborne Neutral B Dead Man's Float scripts.
            CHECK(ganon != NULL);
            CHECK(ganon != base);
            CHECK((ganon->flags & kForFloat) != 0);
            CHECK_EQ(button::kJump, ganon->steps[0].buttons);
            CHECK_EQ(kUntilTakeoff, ganon->steps[1].until);
            CHECK_EQ(button::kSpecial, ganon->steps[2].buttons);
            CHECK_EQ(1, ganon->steps[2].frames);
            CHECK_EQ(0, ganon->steps[2].x);
            CHECK_EQ(0, ganon->steps[2].y);
            // Neutral wait through async frame 5 before the aerial.
            CHECK_EQ(0, ganon->steps[3].buttons);
            CHECK_EQ(0, ganon->steps[3].x);
            CHECK_EQ(0, ganon->steps[3].y);
            CHECK_EQ(5, ganon->steps[3].frames);
            CHECK_EQ(kUntilNone, ganon->steps[3].until);

            // Final step is the expected aerial without holding Jump.
            const Step* aerial = lastStep(ganon);
            CHECK(aerial == &ganon->steps[4]);
            CHECK_EQ(wantBtn[i], aerial->buttons);
            CHECK_EQ(wantX[i], aerial->x);
            CHECK_EQ(wantY[i], aerial->y);
            CHECK_EQ(wantRef[i], aerial->ref);
            CHECK_EQ(1, aerial->frames);
        }
    }
}

TEST(cpu_actions, custom_counter_pool_defaults_sanitize_and_pick)
{
    for (int list = 0; list < kListCount; list++)
    {
        int idx = customPoolIndex(list);
        CHECK(idx > 0 && idx < actionCount(list));
        CHECK_EQ(static_cast<int>(kActionCustomPool), actionKind(list, idx));

        u8 bits[8];
        poolDefaults(list, bits);
        int pick = randomPoolAction(list, bits, kMario, 0);
        CHECK(pick > 0 && pick < idx);

        // Restrict Ground/Air/Shield pool strictly to two chosen actions and verify picks stay in subset.
        memset(bits, 0, sizeof(bits));
        int a1 = 1;
        int a2 = (list == kListAir) ? 11 : 3;
        bits[a1 >> 3] |= static_cast<u8>(1u << (a1 & 7));
        bits[a2 >> 3] |= static_cast<u8>(1u << (a2 & 7));
        // Set out-of-range / meta bit (idx itself) and verify poolSanitize strips it.
        bits[idx >> 3] |= static_cast<u8>(1u << (idx & 7));
        poolSanitize(list, bits);
        CHECK_EQ(0, bits[idx >> 3] & (1u << (idx & 7)));

        bool saw1 = false, saw2 = false;
        for (u32 r = 0; r < 16; r++)
        {
            int p = randomPoolAction(list, bits, kMario, r);
            CHECK(p == a1 || p == a2);
            if (p == a1) saw1 = true;
            if (p == a2) saw2 = true;
        }
        CHECK(saw1 && saw2);

        // Empty pool returns 0 (None).
        memset(bits, 0, sizeof(bits));
        CHECK_EQ(0, randomPoolAction(list, bits, kMario, 5));
    }
}

TEST(cpu_actions, tdi_ten_modes_custom_vector_and_just_out_damage_air)
{
    // Stable 0..4 indices preserved.
    CHECK_EQ(0, static_cast<int>(kTdiRandom));
    CHECK_EQ(4, static_cast<int>(kTdiNone));
    CHECK_EQ(9, static_cast<int>(kTdiCustom));
    CHECK_EQ(10, static_cast<int>(kTdiCount));

    // resolveRandomTdi cycles through 7 dynamic modes (never Random or Custom).
    for (u32 r = 0; r < 14; r++)
    {
        int k = resolveRandomTdi(r);
        CHECK(k != kTdiRandom && k != kTdiCustom && k < kTdiCount);
    }

    // Slight Away has ~0.42x magnitude; Down & Away points away and down; Custom normalizes >1 vectors.
    float ox = 0.0f, oy = 0.0f;
    computeTdiStick(kTdiSlightAway, 0.7071f, 0.7071f, 1.0f, 1.0f, 0, 0.0f, 0.0f, ox, oy);
    float mag = sqrtf(ox * ox + oy * oy);
    CHECK(fabsf(mag - 0.42f) < 0.02f);

    computeTdiStick(kTdiDownAway, 0.0f, 1.0f, 1.0f, 1.0f, 0, 0.0f, 0.0f, ox, oy);
    CHECK(ox < -0.65f && oy < -0.65f);

    computeTdiStick(kTdiCustom, 0.0f, 1.0f, 1.0f, 1.0f, 0, 1.0f, 1.0f, ox, oy);
    CHECK(fabsf(ox - 0.7071f) < 0.01f && fabsf(oy - 0.7071f) < 0.01f);

    // cpuJustOut: handles CC hitstun >1 -> 0 skips, but NEVER triggers during Landing/LandingLight lag.
    CHECK(cpuJustOut(true, 1, 0, 0, false, tm::game::kStatusDamage));
    CHECK(cpuJustOut(true, 3, 0, 0, false, tm::game::kStatusDamage));
    CHECK(!cpuJustOut(true, 1, 0, 0, false, tm::game::kStatusLanding));
    CHECK(!cpuJustOut(true, 2, 0, 0, false, tm::game::kStatusLandingLight));
    CHECK(!cpuJustOut(true, 1, 0, 1, false, tm::game::kStatusDamage));
    CHECK(!cpuJustOut(false, 1, 0, 0, false, tm::game::kStatusDamage));
}

TEST(cpu_actions, zero_dropped_labels_and_oos_aerial_specials_exposed)
{
    const char* const* const kLabels[kListCount] = {
        tm::ui::pages::kCounterGround, tm::ui::pages::kCounterAir, tm::ui::pages::kCounterShield
    };
    const int kSizes[kListCount] = {
        tm::ui::pages::kCounterGroundSize, tm::ui::pages::kCounterAirSize, tm::ui::pages::kCounterShieldSize
    };

    CHECK_EQ(63, kSizes[kListGround]);
    CHECK_EQ(39, kSizes[kListAir]);
    CHECK_EQ(53, kSizes[kListShield]);

    // Every label across Ground, Air, and Shield is non-empty, has no legacy
    // DROPPED (\002) marker, and every non-zero index maps to a valid action kind.
    for (int list = 0; list < kListCount; list++)
    {
        CHECK_EQ(kSizes[list], actionCount(list));
        for (int idx = 0; idx < kSizes[list]; idx++)
        {
            const char* lbl = kLabels[list][idx];
            REQUIRE(lbl != NULL);
            CHECK(lbl[0] != '\0');
            CHECK(lbl[0] != '\002');
            if (idx == 0)
            {
                CHECK_EQ(static_cast<int>(kActionNone), actionKind(list, idx));
                CHECK(strcmp(lbl, "None") == 0);
            }
            else if ((list == kListGround && idx == kGroundRandomCustom)
                     || (list == kListAir && idx == kAirRandomCustom)
                     || (list == kListShield && idx == kShieldRandomCustom))
            {
                // Hidden ABI-reserved RandomCustom placeholder slots map to kActionNone.
                CHECK(lbl[0] == '\001');
                CHECK_EQ(static_cast<int>(kActionNone), actionKind(list, idx));
            }
            else
            {
                int ak = actionKind(list, idx);
                CHECK(ak != kActionNone);
                if (ak == kActionScript)
                {
                    const Action* a = action(list, idx);
                    REQUIRE(a != NULL && a->steps != NULL);
                    CHECK(a->steps[0].frames > 0);
                }
            }
        }
    }

    // Verify the 3 exposed jump-cancel OoS aerial specials (Side B Away, Side B Toward, Neutral B).
    struct OosSpecialExpect {
        int idx;
        const char* label;
        s8 x;
        u8 ref;
    };
    static const OosSpecialExpect kSpecs[3] = {
        {kShieldSideBAway, "Side B Away", 100, kRefAway},
        {kShieldSideBToward, "Side B Toward", 100, kRefToward},
        {kShieldNeutralB, "Neutral B", 0, kRefAbs}
    };
    u8 poolBits[8];
    memset(poolBits, 0, sizeof(poolBits));
    for (int i = 0; i < 3; i++)
    {
        const OosSpecialExpect& e = kSpecs[i];
        CHECK(strcmp(tm::ui::pages::kCounterShield[e.idx], e.label) == 0);
        CHECK_EQ(static_cast<int>(kActionScript), actionKind(kListShield, e.idx));
        const Action* a = actionFor(kListShield, e.idx, kMario);
        REQUIRE(a != NULL && a->steps != NULL);
        // Step 0: Jump press (1f), Step 1: wait kUntilTakeoff, Step 2: B + stick dir (1f), Step 3: end.
        CHECK_EQ(button::kJump, a->steps[0].buttons);
        CHECK_EQ(1, a->steps[0].frames);
        CHECK_EQ(kUntilTakeoff, a->steps[1].until);
        CHECK_EQ(button::kSpecial, a->steps[2].buttons);
        CHECK_EQ(e.x, a->steps[2].x);
        CHECK_EQ(0, a->steps[2].y);
        CHECK_EQ(e.ref, a->steps[2].ref);
        CHECK_EQ(1, a->steps[2].frames);
        CHECK_EQ(0, a->steps[3].frames);

        poolBits[e.idx >> 3] |= static_cast<u8>(1u << (e.idx & 7));
    }

    // All 3 survive poolSanitize and roll cleanly from Custom Counter Pool.
    poolSanitize(kListShield, poolBits);
    for (int i = 0; i < 3; i++)
    {
        int idx = kSpecs[i].idx;
        CHECK((poolBits[idx >> 3] & (1u << (idx & 7))) != 0);
        CHECK_EQ(idx, randomPoolAction(kListShield, poolBits, kMario, static_cast<u32>(i)));
    }
}
} // namespace cpu_act_unit

// ---- test_cpu_tech.cpp ----
namespace cpu_tech_unit {
using namespace tm::cpu;

TEST(cpu_tech, roll_stick_waits_until_landing_window_and_never_wiggles)
{
    const float roll = 0.2f;
    const float wiggle = 0.75f;
    const float mag = 0.5f * (roll + wiggle);

    // Airborne far from landing (Earliest=15 or Latest=5): stay neutral so no air drift.
    for (int n = 2; n <= 15; n++)
    {
        CHECK_NEAR(0.0f, techRollStickX(kTechAway, 1.0f, n, true, 0, true, roll, wiggle), 1e-6f);
        CHECK_NEAR(0.0f, techRollStickX(kTechTowards, 1.0f, n, true, 0, true, roll, wiggle), 1e-6f);
    }
    // No ground predicted (e.g. wall tech): stay neutral.
    CHECK_NEAR(0.0f, techRollStickX(kTechAway, 1.0f, -1, true, 0, true, roll, wiggle), 1e-6f);
    // Guard not yet pressed or In Place / None: stay neutral even on landing frame.
    CHECK_NEAR(0.0f, techRollStickX(kTechAway, 1.0f, 0, false, 0, true, roll, wiggle), 1e-6f);
    CHECK_NEAR(0.0f, techRollStickX(kTechInPlace, 1.0f, 0, true, 0, true, roll, wiggle), 1e-6f);
    CHECK_NEAR(0.0f, techRollStickX(kTechNone, 1.0f, 0, true, 0, true, roll, wiggle), 1e-6f);
    // Hitlag: never overwrite ASDI/SDI stick.
    CHECK_NEAR(0.0f, techRollStickX(kTechAway, 1.0f, 0, true, 1, true, roll, wiggle), 1e-6f);

    // Within landing window (0..1 frames) outside hitlag: roll in chosen direction,
    // magnitude strictly between roll (0.2) and wiggle (0.75).
    CHECK_NEAR(-mag, techRollStickX(kTechAway, 1.0f, 1, true, 0, true, roll, wiggle), 1e-6f);
    CHECK_NEAR(-mag, techRollStickX(kTechAway, 1.0f, 0, true, 0, true, roll, wiggle), 1e-6f);
    CHECK_NEAR(mag, techRollStickX(kTechTowards, 1.0f, 0, true, 0, true, roll, wiggle), 1e-6f);
    CHECK_NEAR(mag, techRollStickX(kTechAway, -1.0f, 0, true, 0, true, roll, wiggle), 1e-6f);
    CHECK(mag > roll && mag < wiggle);

    // Low spike landing during kDiHold (allowStick=false): frame before landing
    // preserves TDI, landing frame (n==0) applies tech roll stick.
    CHECK_NEAR(0.0f, techRollStickX(kTechAway, 1.0f, 1, true, 0, false, roll, wiggle), 1e-6f);
    CHECK_NEAR(-mag, techRollStickX(kTechAway, 1.0f, 0, true, 0, false, roll, wiggle), 1e-6f);
}

TEST(cpu_tech, slip_tech_countdown_matches_pplus_frame_20_threshold)
{
    // P+ MoveDef/Items.asm:10-39 enables Passive/Passive_Fb when IC_Basic[0] >= 20.0.
    CHECK_EQ(-1, framesToSlipTech(10.0f, 0.0f));
    CHECK_EQ(-1, framesToSlipTech(10.0f, -1.0f));
    CHECK_EQ(19, framesToSlipTech(0.0f, 1.0f));
    CHECK_EQ(15, framesToSlipTech(4.0f, 1.0f));  // Earliest (lead 15) presses guard here
    CHECK_EQ(5, framesToSlipTech(14.0f, 1.0f));  // Latest (lead 5) presses guard here
    CHECK_EQ(1, framesToSlipTech(18.0f, 1.0f));  // Roll stick window starts here
    CHECK_EQ(0, framesToSlipTech(19.0f, 1.0f));  // Coming frame plays 20.0 (tech fires)
    CHECK_EQ(0, framesToSlipTech(20.0f, 1.0f));  // Past 20.0: still techable if lockout clears
    CHECK_EQ(0, framesToSlipTech(30.0f, 1.0f));
    // Faster animation speed scales countdown cleanly.
    CHECK_EQ(9, framesToSlipTech(0.0f, 2.0f));
    CHECK_EQ(0, framesToSlipTech(18.0f, 2.0f));
}

TEST(cpu_tech, tumble_landing_inside_tech_window_keeps_tech_over_air_counter)
{
    // Hitstun ending 3 to 14 frames above the floor (Pit down throw on Fox):
    // the tech options decide, not the air counter.
    CHECK(tumbleLandingKeepsTech(true, false, 0));
    CHECK(tumbleLandingKeepsTech(true, false, 10));
    CHECK(tumbleLandingKeepsTech(true, false, kTechPressWindow - 1));
    // Too far from the floor for a tech press to count, or no floor predicted.
    CHECK(!tumbleLandingKeepsTech(true, false, kTechPressWindow));
    CHECK(!tumbleLandingKeepsTech(true, false, -1));
    // Not tumble, or Combo Lab's post-hitstun escape.
    CHECK(!tumbleLandingKeepsTech(false, false, 5));
    CHECK(!tumbleLandingKeepsTech(true, true, 5));
}

TEST(cpu_tech, slip_and_down_status_classification)
{
    // Techable slips: Slip (0x89) and Slip_Down (0x8A) only.
    CHECK(isSlipTechStatus(0x89));
    CHECK(isSlipTechStatus(0x8A));
    CHECK(!isSlipTechStatus(0x8B));
    CHECK(!isSlipTechStatus(0x8C));
    CHECK(!isSlipTechStatus(0x8D));

    // Down / slip recovery statuses (0x4A..0x53 and 0x8B..0x91).
    CHECK(!isDownStatus(0x89));
    CHECK(!isDownStatus(0x8A));
    for (int s = 0x4A; s <= 0x53; s++)
    {
        CHECK(isDownStatus(s));
    }
    for (int s = 0x8B; s <= 0x91; s++)
    {
        CHECK(isDownStatus(s));
    }
    CHECK(!isDownStatus(0x92));

    // Get-up wait statuses accepting Stand / Roll / Attack inputs.
    CHECK(isGetupWaitStatus(0x4D)); // Down_Wait
    CHECK(isGetupWaitStatus(0x4E)); // Down_Wait_Continue
    CHECK(isGetupWaitStatus(0x50)); // Lay_Down
    CHECK(isGetupWaitStatus(0x8D)); // Slip_Wait
    CHECK(!isGetupWaitStatus(0x89));
    CHECK(!isGetupWaitStatus(0x8A));
    CHECK(!isGetupWaitStatus(0x8E));
}

TEST(cpu_tech, downward_ground_ray_has_zero_horizontal_lean)
{
    float dx = 99.0f;
    float dy = 99.0f;
    groundRayDir(400.0f, dx, dy);
    CHECK_NEAR(0.0f, dx, 1e-6f);
    CHECK_NEAR(-400.0f, dy, 1e-6f);

    // At any near-edge horizontal position and height, ray (start + t * dir)
    // stays vertically aligned at startX with zero outward lean.
    const float startX = 85.0f;
    const float startY = 30.0f;
    const float floorY = 0.0f;
    const float t = (floorY - startY) / dy;
    CHECK_NEAR(startX, startX + t * dx, 1e-6f);
}

TEST(cpu_tech, multijump_fly_counts_as_jumped_and_started)
{
    CHECK(isJumpStatus(tm::game::kStatusJump));
    CHECK(isJumpStatus(tm::game::kStatusJumpAerial));
    CHECK(isJumpStatus(tm::game::kStatusFly));
    CHECK(!isJumpStatus(tm::game::kStatusJumpSquat));
    CHECK(!isJumpStatus(tm::game::kStatusFall));
    CHECK(!isJumpStatus(tm::game::kStatusFallAerial));
    CHECK(!isJumpStatus(tm::game::kStatusWait));

    // Multi-jumper Fly (0x0D) must be recognized as started alongside Jump and
    // JumpAerial for both air/ground and shield counters.
    CHECK(counterActionStarted(tm::game::kStatusFly, false));
    CHECK(counterActionStarted(tm::game::kStatusFly, true));
    CHECK(counterActionStarted(tm::game::kStatusJumpAerial, false));
    CHECK(counterActionStarted(tm::game::kStatusJump, false));
    CHECK(counterActionStarted(tm::game::kStatusJumpSquat, false));
    CHECK(counterActionStarted(tm::game::kStatusDash, false));
    CHECK(counterActionStarted(tm::game::kStatusEscapeAir, false));
    CHECK(counterActionStarted(tm::game::kStatusAttackAirFirst, false));
    CHECK(counterActionStarted(tm::game::kStatusLandingFallSpecial, false));

    // Waiting, falling, landing, guard-off, and hit statuses remain not started.
    CHECK(!counterActionStarted(tm::game::kStatusWait, false));
    CHECK(!counterActionStarted(tm::game::kStatusFall, false));
    CHECK(!counterActionStarted(tm::game::kStatusFallAerial, false));
    CHECK(!counterActionStarted(tm::game::kStatusLanding, false));
    CHECK(!counterActionStarted(tm::game::kStatusGuardOff, false));
    CHECK(!counterActionStarted(tm::game::kStatusDamage, false));
    CHECK(!counterActionStarted(0x49, false)); // Damage_Fall
    CHECK(!counterActionStarted(tm::game::kStatusGuard, true));
    CHECK(counterActionStarted(tm::game::kStatusGuard, false));
}

TEST(cpu_tech, pre_tech_drift_modes_and_safety_guards)
{
    const float wiggle = 0.75f;
    // Off stays neutral everywhere.
    CHECK_NEAR(0.0f, preTechDriftStickX(kDriftOff, kTechAway, 1.0f, 2, 8, 0, true, wiggle), 1e-6f);
    // Hitlag and !allowStick (TDI hold) stay neutral.
    CHECK_NEAR(0.0f, preTechDriftStickX(kDriftIn, kTechAway, 1.0f, 0, 8, 1, true, wiggle), 1e-6f);
    CHECK_NEAR(0.0f, preTechDriftStickX(kDriftIn, kTechAway, 1.0f, 0, 8, 0, false, wiggle), 1e-6f);
    // Landing window (0..kTechRollLead) defers to techRollStickX.
    CHECK_NEAR(0.0f, preTechDriftStickX(kDriftIn, kTechAway, 1.0f, 0, 0, 0, true, wiggle), 1e-6f);
    CHECK_NEAR(0.0f, preTechDriftStickX(kDriftIn, kTechAway, 1.0f, 0, 1, 0, true, wiggle), 1e-6f);

    // In / Out drift toward or away from opponent, strictly below wiggle threshold.
    float inX = preTechDriftStickX(kDriftIn, kTechNone, 1.0f, 0, 10, 0, true, wiggle);
    float outX = preTechDriftStickX(kDriftOut, kTechNone, 1.0f, 0, -1, 0, true, wiggle);
    CHECK(inX > 0.0f && inX < wiggle);
    CHECK(outX < 0.0f && -outX < wiggle);
    CHECK_NEAR(-inX, outX, 1e-6f);
    CHECK_NEAR(-inX, preTechDriftStickX(kDriftIn, kTechNone, -1.0f, 0, 10, 0, true, wiggle), 1e-6f);

    // Random cycles Out (0), Neutral (1), In (2).
    CHECK_NEAR(-inX, preTechDriftStickX(kDriftRandom, kTechInPlace, 1.0f, 0, 8, 0, true, wiggle), 1e-6f);
    CHECK_NEAR(0.0f, preTechDriftStickX(kDriftRandom, kTechInPlace, 1.0f, 1, 8, 0, true, wiggle), 1e-6f);
    CHECK_NEAR(inX, preTechDriftStickX(kDriftRandom, kTechInPlace, 1.0f, 2, 8, 0, true, wiggle), 1e-6f);

    // Toward Tech / Away From Tech follow roll direction; neutral for In Place / Miss.
    CHECK_NEAR(-inX, preTechDriftStickX(kDriftTowardTech, kTechAway, 1.0f, 0, 8, 0, true, wiggle), 1e-6f);
    CHECK_NEAR(inX, preTechDriftStickX(kDriftAwayTech, kTechAway, 1.0f, 0, 8, 0, true, wiggle), 1e-6f);
    CHECK_NEAR(inX, preTechDriftStickX(kDriftTowardTech, kTechTowards, 1.0f, 0, 8, 0, true, wiggle), 1e-6f);
    CHECK_NEAR(-inX, preTechDriftStickX(kDriftAwayTech, kTechTowards, 1.0f, 0, 8, 0, true, wiggle), 1e-6f);
    CHECK_NEAR(0.0f, preTechDriftStickX(kDriftTowardTech, kTechInPlace, 1.0f, 0, 8, 0, true, wiggle), 1e-6f);
    CHECK_NEAR(0.0f, preTechDriftStickX(kDriftAwayTech, kTechNone, 1.0f, 0, 8, 0, true, wiggle), 1e-6f);
}
} // namespace cpu_tech_unit

// ---- CPU brain helpers & slot weights ----
namespace cpu_w2_unit {
#ifndef TM_CPU_BRAIN_PURE_ONLY
#define TM_CPU_BRAIN_PURE_ONLY
#endif

using namespace tm;
using namespace tm::cpu;

namespace {
    CpuOptions makeBaseOptions()
    {
        CpuOptions c;
        memset(&c, 0, sizeof(c));
        c.tech = kTechInPlace;
        c.techTrap = kTrapOff;
        c.techChance[0] = 25;
        c.techChance[1] = 25;
        c.techChance[2] = 25;
        c.techChance[3] = 25;
        return c;
    }
}

TEST(cpu_brain_ext, shield_hit_refreshed_detects_multihit_shieldstun_without_hitlag_rise)
{
    const int kGD = game::kStatusGuardDamage;
    const int kGuard = game::kStatusGuard;

    // First hit entering Guard_Damage from Guard always registers.
    CHECK(shieldHitRefreshed(kGD, 3, 0, 5, 0, kGuard));
    CHECK(shieldHitRefreshed(kGD, 0, 0, 3, 0, kGuard));

    // Consecutive hit in Guard_Damage with rising hitlag registers.
    CHECK(shieldHitRefreshed(kGD, 4, 0, 4, 2, kGD));
    CHECK(shieldHitRefreshed(kGD, 3, 1, 3, 3, kGD));

    // Consecutive 0-hitlag hit (e.g. Aura Sphere charge / laser) refreshing
    // shieldStun while hitlag stays 0 registers via shieldStun > prevShieldStun.
    CHECK(shieldHitRefreshed(kGD, 0, 0, 3, 2, kGD));
    CHECK(shieldHitRefreshed(kGD, 0, 0, 3, 1, kGD));

    // Consecutive hit with lower or equal hitlag whose shieldStun rises registers.
    CHECK(shieldHitRefreshed(kGD, 2, 4, 6, 4, kGD));
    CHECK(shieldHitRefreshed(kGD, 3, 3, 5, 3, kGD));

    // Normal hitlag and shieldStun countdown in Guard_Damage never false-triggers.
    CHECK(!shieldHitRefreshed(kGD, 2, 3, 5, 5, kGD));
    CHECK(!shieldHitRefreshed(kGD, 1, 2, 5, 5, kGD));
    CHECK(!shieldHitRefreshed(kGD, 0, 1, 4, 5, kGD));
    CHECK(!shieldHitRefreshed(kGD, 0, 0, 3, 4, kGD));
    CHECK(!shieldHitRefreshed(kGD, 0, 0, 1, 2, kGD));
    CHECK(!shieldHitRefreshed(kGD, 0, 0, 3, 3, kGD));

    // Non-Guard_Damage statuses never trigger shieldHitRefreshed.
    CHECK(!shieldHitRefreshed(kGuard, 0, 0, 5, 0, kGuard));
    CHECK(!shieldHitRefreshed(game::kStatusDamage, 5, 0, 5, 0, kGuard));
}

TEST(cpu_brain_ext, wall_tech_spoof_gates_ledge_onstage_lockout_and_miss_random)
{
    CpuOptions c = makeBaseOptions();

    // Valid offstage recovery with active tech option and no lockout allows spoof.
    CHECK(canSpoofWallTech(false, false, c, 200, -1000));
    c.tech = kTechAway;
    CHECK(canSpoofWallTech(false, false, c, 200, -1000));
    c.tech = kTechTowards;
    CHECK(canSpoofWallTech(false, false, c, 200, -1000));
    c.tech = kTechInPlace;

    // 1) Hanging on ledge (onCliff) blocks spoof.
    CHECK(!canSpoofWallTech(true, false, c, 200, -1000));
    CHECK(!canSpoofWallTech(true, true, c, 200, -1000));

    // 2) Onstage floor below fighter (hasFloor) blocks spoof.
    CHECK(!canSpoofWallTech(false, true, c, 200, -1000));

    // 3) Tech None or Simulate Tech Trap blocks spoof.
    c.tech = kTechNone;
    CHECK(!canSpoofWallTech(false, false, c, 200, -1000));
    c.tech = kTechInPlace;
    c.techTrap = kTrapEarliest;
    CHECK(!canSpoofWallTech(false, false, c, 200, -1000));
    c.techTrap = kTrapLatest;
    CHECK(!canSpoofWallTech(false, false, c, 200, -1000));
    c.techTrap = kTrapOff;

    // 4) Active techFrom window blocks spoof until now >= techFrom.
    CHECK(!canSpoofWallTech(false, false, c, 199, 200));
    CHECK(canSpoofWallTech(false, false, c, 200, 200));
    CHECK(canSpoofWallTech(false, false, c, 210, 200));

    // 5) Tech: Random with 100% miss weight blocks spoof; any non-miss weight
    // or all-zero uniform fallback still allows spoof.
    c.tech = kTechRandom;
    c.techChance[0] = 0;
    c.techChance[1] = 0;
    c.techChance[2] = 0;
    c.techChance[3] = 100;
    CHECK(!canSpoofWallTech(false, false, c, 200, -1000));

    c.techChance[3] = 1;
    CHECK(!canSpoofWallTech(false, false, c, 200, -1000));

    // All-zero falls back to uniform 25% each in cpuWeighted -> not 100% miss.
    c.techChance[3] = 0;
    CHECK(canSpoofWallTech(false, false, c, 200, -1000));

    // Any positive non-miss chance allows spoof.
    c.techChance[0] = 1;
    c.techChance[3] = 99;
    CHECK(canSpoofWallTech(false, false, c, 200, -1000));

    c.techChance[0] = 0;
    c.techChance[2] = 20;
    c.techChance[3] = 80;
    CHECK(canSpoofWallTech(false, false, c, 200, -1000));
}

TEST(cpu_brain_ext, savestate_frame_rebasing_preserves_sentinels_and_step_alignment)
{
    // nextTrackerStep accounts for render owed and savestate pending hand-over.
    const s32 saveNext = nextTrackerStep(100, true, false);  // normal save: next step is 101
    const s32 loadNext = nextTrackerStep(160, true, true);   // normal load: pending load + owed -> next step 162
    const s32 delta = loadNext - saveNext;
    CHECK_EQ(101, saveNext);
    CHECK_EQ(162, loadNext);
    CHECK_EQ(61, delta);

    // Frame-advance load (no owed, no pending) aligns directly to current frame.
    CHECK_EQ(161, nextTrackerStep(161, false, false));

    // Valid Brain timestamps rebase by exact delta while -1000 sentinels stay intact.
    s32 lastPress = 96;
    s32 techFrom = 117;
    s32 sentinelPress = -1000;
    s32 sentinelTechFrom = -1000;
    rebaseFrame(lastPress, delta);
    rebaseFrame(techFrom, delta);
    rebaseFrame(sentinelPress, delta);
    rebaseFrame(sentinelTechFrom, delta);
    CHECK_EQ(157, lastPress);       // 162 - 157 == 5 == 101 - 96
    CHECK_EQ(178, techFrom);        // 178 - 162 == 16 == 117 - 101
    CHECK_EQ(-1000, sentinelPress);
    CHECK_EQ(-1000, sentinelTechFrom);

    // Zero timestamp (frame 0) is valid and rebases cleanly.
    s32 frameZero = 0;
    rebaseFrame(frameZero, delta);
    CHECK_EQ(61, frameZero);

    // Inactive kCueNone (zero-initialized 0, 0) must NEVER be corrupted.
    s32 qFrame = 0;
    s32 qStart = 0;
    rebaseCueFrames(kCueNone, qFrame, qStart, delta);
    CHECK_EQ(0, qFrame);
    CHECK_EQ(0, qStart);

    // Waiting cue with explicit target frame: rebases frame, keeps start == -1.
    qFrame = 125;
    qStart = -1;
    rebaseCueFrames(kCueWaiting, qFrame, qStart, delta);
    CHECK_EQ(186, qFrame); // 186 - 162 == 24 == 125 - 101
    CHECK_EQ(-1, qStart);

    // Waiting cue with kCueAsap (-1): preserves both sentinels.
    qFrame = kCueAsap;
    qStart = -1;
    rebaseCueFrames(kCueWaiting, qFrame, qStart, delta);
    CHECK_EQ(static_cast<s32>(kCueAsap), qFrame);
    CHECK_EQ(-1, qStart);

    // Running / Done / Missed cues rebase start (and non-ASAP frame).
    qFrame = kCueAsap;
    qStart = 90;
    rebaseCueFrames(kCueRunning, qFrame, qStart, delta);
    CHECK_EQ(static_cast<s32>(kCueAsap), qFrame);
    CHECK_EQ(151, qStart);

    qFrame = 85;
    qStart = 88;
    rebaseCueFrames(kCueDone, qFrame, qStart, delta);
    CHECK_EQ(146, qFrame);
    CHECK_EQ(149, qStart);
}

TEST(cpu_brain_ext, reset_action_state_clears_powershield_and_shield_kind)
{
    int state = 0; // kIdle
    bool shieldKind = true;
    int powershield = 3;

    resetActionState(state, shieldKind, powershield, 7); // kGrabbed
    CHECK_EQ(7, state);
    CHECK(!shieldKind);
    CHECK_EQ(0, powershield);

    shieldKind = true;
    powershield = 5;
    resetActionState(state, shieldKind, powershield, 1); // kHit
    CHECK_EQ(1, state);
    CHECK(!shieldKind);
    CHECK_EQ(0, powershield);

    shieldKind = true;
    powershield = 2;
    resetActionState(state, shieldKind, powershield, 4); // kCounter (handedCounter)
    CHECK_EQ(4, state);
    CHECK(!shieldKind);
    CHECK_EQ(0, powershield);
}
} // namespace cpu_w2_unit

// ---- test_cpu_shffl.cpp ----
namespace cpu_shffl_unit {
using namespace tm;

namespace {
    enum {
        kMario = 0x0,
        kLink = 0x2,
        kSamus = 0x3,
        kFox = 0x6,
        kNess = 0xA,
        kPeach = 0xC,
        kGanon = 0x14,
        kLucas = 0x1A,
        kMewtwo = 0x26
    };

    cpu::AutoLCancelInput baseLCancel()
    {
        cpu::AutoLCancelInput in;
        in.enabled = true;
        in.status = game::kStatusAttackAirFirst;
        in.air = true;
        in.canActNow = false;
        in.actInFrames = 10;
        in.hitlag = 0;
        in.lCancelTimer = 0;
        in.prevGuardHeld = false;
        in.attackPressed = false;
        in.vy = -1.5f;
        in.framesToLand = 3;
        in.hasGround = true;
        in.heightAboveGround = 4.5f;
        return in;
    }


    int findStep(const cpu::Step* steps, int count, u16 buttons, u8 until)
    {
        for (int i = 0; i < count && steps[i].frames != 0; i++)
        {
            if (steps[i].buttons == buttons && steps[i].until == until)
            {
                return i;
            }
        }
        return -1;
    }
}

// ---- Auto L-Cancel eligibility (shffl_core.h) -------------------------------

TEST(cpu_shffl, auto_lcancel_eligibility_and_safety_guardrails)
{
    // Active AttackAir approaching landing: eligible for lCancelTimer == 0 and
    // negative values (P+'s decInt decrements LA-Basic[90] below 0).
    cpu::AutoLCancelInput in = baseLCancel();
    CHECK(cpu::shouldAutoLCancel(in));
    in.lCancelTimer = -12;
    CHECK(cpu::shouldAutoLCancel(in));

    // Boundary of framesToLand (0..5 inclusive accepted, 6 rejected when high).
    in = baseLCancel();
    in.heightAboveGround = 12.0f;
    in.framesToLand = 0;
    CHECK(cpu::shouldAutoLCancel(in));
    in.framesToLand = cpu::kAutoLCancelLead;
    CHECK(cpu::shouldAutoLCancel(in));
    in.framesToLand = cpu::kAutoLCancelLead + 1;
    CHECK(!cpu::shouldAutoLCancel(in));
    in.framesToLand = -1;
    CHECK(!cpu::shouldAutoLCancel(in));

    // Near-ground fallback when descending or on final hitlag frame (hitlag == 1).
    in = baseLCancel();
    in.framesToLand = -1;
    in.vy = -0.4f;
    in.heightAboveGround = 3.5f;
    CHECK(cpu::shouldAutoLCancel(in));
    in.vy = 0.0f;
    CHECK(cpu::shouldAutoLCancel(in));
    // Rising high or near ground with no predicted landing: rejected.
    in.vy = 0.8f;
    CHECK(!cpu::shouldAutoLCancel(in));
    // Final hitlag frame (hitlag == 1) near ground: allowed (execStop sets 8).
    in.vy = 0.0f;
    in.hitlag = 1;
    CHECK(cpu::shouldAutoLCancel(in));
    // Offstage (no floor below, real ground rays miss -> framesToLand == -1
    // even while descending across y = groundY): must never fire or trigger
    // 40f tech lockout.
    in = baseLCancel();
    in.framesToLand = -1;
    in.hasGround = false;
    in.vy = -2.2f;
    in.heightAboveGround = 0.5f;
    CHECK(!cpu::shouldAutoLCancel(in));
    in.hitlag = 1;
    in.vy = 0.0f;
    CHECK(!cpu::shouldAutoLCancel(in));
    // Moving horizontally from offstage onto the stage edge where a real
    // forward ground ray hits within kAutoLCancelLead still L-cancels cleanly.
    in = baseLCancel();
    in.hasGround = false;
    in.framesToLand = 2;
    CHECK(cpu::shouldAutoLCancel(in));

    // Guardrail: Auto L-Cancel Off never fires.
    in = baseLCancel();
    in.enabled = false;
    CHECK(!cpu::shouldAutoLCancel(in));

    // Guardrail: never outside AttackAir (Fall, Jump, JumpAerial, LandingAttackAir).
    static const int kBadStatuses[] = {game::kStatusWait, game::kStatusJump, game::kStatusJumpAerial,
                                       game::kStatusFall, game::kStatusFallAerial, game::kStatusLandingAttackAir,
                                       game::kStatusEscapeAir};
    for (u32 i = 0; i < sizeof(kBadStatuses) / sizeof(kBadStatuses[0]); i++)
    {
        in = baseLCancel();
        in.status = kBadStatuses[i];
        CHECK(!cpu::shouldAutoLCancel(in));
    }

    // Guardrail: never when grounded.
    in = baseLCancel();
    in.air = false;
    CHECK(!cpu::shouldAutoLCancel(in));

    // Guardrail: never during IASA or the frame IASA opens (prevents airdodge/Zair).
    in = baseLCancel();
    in.canActNow = true;
    CHECK(!cpu::shouldAutoLCancel(in));
    in = baseLCancel();
    in.actInFrames = 0;
    CHECK(!cpu::shouldAutoLCancel(in));
    in.actInFrames = 1;
    CHECK(!cpu::shouldAutoLCancel(in));
    in.actInFrames = 2;
    CHECK(cpu::shouldAutoLCancel(in));
    in.actInFrames = -1; // extra module absent: falls back to canActNow/groups
    CHECK(cpu::shouldAutoLCancel(in));

    // Guardrail: never while hitlag > 1, while LA-Basic[90] > 0, while Guard is
    // already held (needs fresh rising edge), or while Attack is pressed.
    in = baseLCancel();
    in.hitlag = 2;
    CHECK(!cpu::shouldAutoLCancel(in));
    in = baseLCancel();
    in.lCancelTimer = 1;
    CHECK(!cpu::shouldAutoLCancel(in));
    in.lCancelTimer = 7;
    CHECK(!cpu::shouldAutoLCancel(in));
    in = baseLCancel();
    in.prevGuardHeld = true;
    CHECK(!cpu::shouldAutoLCancel(in));
    in = baseLCancel();
    in.attackPressed = true;
    CHECK(!cpu::shouldAutoLCancel(in));

    // Hitlag vertical velocity collapse: effectiveAutoLCancelVy recovers real
    // kinetic gravity / pre-hitlag fall speed when v.vy collapses to 0.
    CHECK_NEAR(-3.4f, cpu::effectiveAutoLCancelVy(0.0f, -3.4f, true, -3.4f, 1, 2), 0.001f);
    CHECK_NEAR(-3.4f, cpu::effectiveAutoLCancelVy(0.0f, -3.4f, true, -3.4f, 0, 1), 0.001f);
    CHECK_NEAR(-3.2f, cpu::effectiveAutoLCancelVy(0.0f, -3.2f, true, -1.8f, 1, 2), 0.001f);
    CHECK_NEAR(-3.4f, cpu::effectiveAutoLCancelVy(-1.6f, -1.6f, true, -3.4f, 0, 0), 0.001f);
    CHECK_NEAR(-1.6f, cpu::effectiveAutoLCancelVy(-1.6f, -1.6f, false, 0.0f, 0, 0), 0.001f);
    CHECK_NEAR(0.9f, cpu::effectiveAutoLCancelVy(0.9f, 0.9f, true, 1.2f, 0, 0), 0.001f);
}

// ---- SHFFL Timing presets & script builder (shffl_core.h) -------------------

TEST(cpu_shffl, timing_resolution_random_bounds_and_script_builder)
{
    CHECK_EQ(cpu::kShfflFramePerfect, cpu::resolveShfflTiming(cpu::kShfflFramePerfect, 99));
    CHECK_EQ(cpu::kShfflEarly, cpu::resolveShfflTiming(cpu::kShfflEarly, 99));
    CHECK_EQ(cpu::kShfflNormal, cpu::resolveShfflTiming(cpu::kShfflNormal, 99));
    CHECK_EQ(cpu::kShfflLate, cpu::resolveShfflTiming(cpu::kShfflLate, 99));
    // Invalid setting falls back to Frame-Perfect.
    CHECK_EQ(cpu::kShfflFramePerfect, cpu::resolveShfflTiming(99, 3));

    // Random covers all 4 deterministic timings within 0..3.
    int seen[4] = {0, 0, 0, 0};
    for (u32 r = 0; r < 64; r++)
    {
        u8 t = cpu::resolveShfflTiming(cpu::kShfflRandom, r);
        REQUIRE(t < 4);
        seen[t]++;
    }
    for (int i = 0; i < 4; i++)
    {
        CHECK_EQ(16, seen[i]);
    }

    const cpu::Step nair = cpu::makeStep(cpu::button::kAttack, 0, 0, cpu::kRefAbs, 1, cpu::kUntilNone);
    const cpu::Step fair =
        cpu::makeStep(cpu::button::kAttack | cpu::button::kSmash | cpu::button::kCStick, 100, 0, cpu::kRefForward, 1,
                      cpu::kUntilNone);
    cpu::Step buf[cpu::kMaxShfflSteps];

    // Guard invalid buffer args.
    CHECK_EQ(0, cpu::buildShfflScript(NULL, cpu::kMaxShfflSteps, nair, true, cpu::kShfflFramePerfect, 0));
    CHECK_EQ(0, cpu::buildShfflScript(buf, 1, nair, true, cpu::kShfflFramePerfect, 0));

    // 1) Frame-Perfect SHFFL: takeoff -> immediate aerial -> kUntilFalling -> immediate fastfall.
    int nFp = cpu::buildShfflScript(buf, cpu::kMaxShfflSteps, nair, true, cpu::kShfflFramePerfect, 0);
    REQUIRE(nFp > 4 && nFp <= cpu::kMaxShfflSteps);
    CHECK_EQ(0, buf[nFp - 1].frames);
    CHECK_EQ(cpu::button::kJump, buf[0].buttons);
    CHECK_EQ(cpu::kUntilTakeoff, buf[1].until);
    CHECK_EQ(cpu::button::kAttack, buf[2].buttons);
    CHECK_EQ(cpu::kUntilFalling, buf[3].until);
    CHECK_EQ(-100, buf[4].y);
    CHECK_EQ(cpu::kUntilFastfall, buf[4].until);

    // 2) Early SHFFL: takeoff -> 2f delay -> aerial -> kUntilFalling -> 1f delay -> fastfall.
    int nEarly = cpu::buildShfflScript(buf, cpu::kMaxShfflSteps, fair, true, cpu::kShfflEarly, 0);
    REQUIRE(nEarly > 6 && nEarly <= cpu::kMaxShfflSteps);
    CHECK_EQ(0, buf[nEarly - 1].frames);
    CHECK_EQ(cpu::kShfflEarlyAerialDelay, buf[2].frames);
    CHECK_EQ(0, buf[2].buttons);
    CHECK_EQ(fair.buttons, buf[3].buttons);
    CHECK_EQ(100, buf[3].x);
    CHECK_EQ(cpu::kRefForward, buf[3].ref);
    CHECK_EQ(cpu::kUntilFalling, buf[4].until);
    CHECK_EQ(cpu::kShfflEarlyFfDelay, buf[5].frames);
    CHECK_EQ(cpu::kUntilFastfall, buf[6].until);

    // 3) Normal SHFFL: takeoff -> 4f delay -> aerial -> kUntilFalling -> 2f delay -> fastfall.
    int nNorm = cpu::buildShfflScript(buf, cpu::kMaxShfflSteps, nair, true, cpu::kShfflNormal, 0);
    REQUIRE(nNorm > 6 && nNorm <= cpu::kMaxShfflSteps);
    CHECK_EQ(0, buf[nNorm - 1].frames);
    CHECK_EQ(cpu::kShfflNormalAerialDelay, buf[2].frames);
    CHECK_EQ(cpu::button::kAttack, buf[3].buttons);
    CHECK_EQ(cpu::kUntilFalling, buf[4].until);
    CHECK_EQ(cpu::kShfflNormalFfDelay, buf[5].frames);
    CHECK_EQ(cpu::kUntilFastfall, buf[6].until);

    // 4) Late SHFFL: takeoff -> neutral -> kUntilFalling -> late apex aerial -> immediate fastfall!
    int nLate = cpu::buildShfflScript(buf, cpu::kMaxShfflSteps, fair, true, cpu::kShfflLate, 0);
    REQUIRE(nLate > 6 && nLate <= cpu::kMaxShfflSteps);
    CHECK_EQ(0, buf[nLate - 1].frames);
    int fallIdx = findStep(buf, nLate, 0, cpu::kUntilFalling);
    int aerIdx = findStep(buf, nLate, fair.buttons, cpu::kUntilNone);
    int ffIdx = findStep(buf, nLate, 0, cpu::kUntilFastfall);
    CHECK(fallIdx >= 2);
    CHECK_EQ(fallIdx + 1, aerIdx);
    CHECK_EQ(aerIdx + 1, ffIdx);

    // 5) FFL (shortHop = false): no jump step; Late delays post-apex then aerial then FF.
    int nFflFp = cpu::buildShfflScript(buf, cpu::kMaxShfflSteps, nair, false, cpu::kShfflFramePerfect, 0);
    REQUIRE(nFflFp > 3 && nFflFp <= cpu::kMaxShfflSteps);
    CHECK_EQ(cpu::button::kAttack, buf[0].buttons);
    CHECK_EQ(cpu::kUntilFalling, buf[1].until);
    CHECK_EQ(cpu::kUntilFastfall, buf[2].until);

    int nFflLate = cpu::buildShfflScript(buf, cpu::kMaxShfflSteps, nair, false, cpu::kShfflLate, 0);
    REQUIRE(nFflLate > 4 && nFflLate <= cpu::kMaxShfflSteps);
    CHECK_EQ(cpu::kUntilFalling, buf[0].until);
    CHECK_EQ(cpu::kShfflLateTumbleDelay, buf[1].frames);
    CHECK_EQ(cpu::button::kAttack, buf[2].buttons);
    CHECK_EQ(cpu::kUntilFastfall, buf[3].until);

    // 6) Random writes resolvedTimingOut in 0..3.
    u8 resolved = 99;
    int nRand = cpu::buildShfflScript(buf, cpu::kMaxShfflSteps, nair, true, cpu::kShfflRandom, 2, &resolved);
    CHECK(nRand > 4 && nRand <= cpu::kMaxShfflSteps);
    CHECK_EQ(cpu::kShfflNormal, resolved);
}

// ---- Action tables, Ganon floats, menu rows & descriptions ------------------

TEST(cpu_shffl, action_tables_preserve_indices_fix_ganon_floats_and_expose_shffl_ffl)
{
    // Action counts match UI label tables exactly.
    CHECK_EQ(ui::pages::kCounterGroundSize, cpu::actionCount(cpu::kListGround));
    CHECK_EQ(ui::pages::kCounterAirSize, cpu::actionCount(cpu::kListAir));
    CHECK_EQ(ui::pages::kCounterShieldSize, cpu::actionCount(cpu::kListShield));
    CHECK_EQ(63, cpu::actionCount(cpu::kListGround));
    CHECK_EQ(39, cpu::actionCount(cpu::kListAir));
    CHECK_EQ(53, cpu::actionCount(cpu::kListShield));

    // Random at kGroundRandom (40), kAirRandom (26), kShieldRandom (30);
    // DJC at 41..45 (ground), 31..35 (shield); Float at 46..50 (ground), 36..40 (shield).
    CHECK_EQ(cpu::kActionRandom, cpu::actionKind(cpu::kListGround, cpu::kGroundRandom));
    CHECK_EQ(cpu::kActionRandom, cpu::actionKind(cpu::kListAir, cpu::kAirRandom));
    CHECK_EQ(cpu::kActionRandom, cpu::actionKind(cpu::kListShield, cpu::kShieldRandom));

    const int floatStarts[2] = {cpu::kGroundFloatNair, cpu::kShieldFloatNair};
    const int shfflStarts[2] = {cpu::kGroundShfflNair, cpu::kShieldShfflNair};
    const int lists[2] = {cpu::kListGround, cpu::kListShield};
    const s8 wantX[5] = {0, 100, -100, 0, 0};
    const s8 wantY[5] = {0, 0, 0, 100, -100};
    const u8 wantRef[5] = {cpu::kRefAbs, cpu::kRefForward, cpu::kRefForward, cpu::kRefAbs, cpu::kRefAbs};
    const u16 wantBtn[5] = {
        cpu::button::kAttack,
        cpu::button::kAttack | cpu::button::kSmash | cpu::button::kCStick,
        cpu::button::kAttack | cpu::button::kSmash | cpu::button::kCStick,
        cpu::button::kAttack | cpu::button::kSmash | cpu::button::kCStick,
        cpu::button::kAttack | cpu::button::kSmash | cpu::button::kCStick
    };

    for (int l = 0; l < 2; l++)
    {
        for (int i = 0; i < 5; i++)
        {
            // Ganon float mapping MUST still point to kGanonFloats[0..4] after SHFFL append!
            const cpu::Action* ganon = cpu::actionFor(lists[l], floatStarts[l] + i, kGanon);
            REQUIRE(ganon != NULL);
            CHECK((ganon->flags & cpu::kForFloat) != 0);
            CHECK_EQ(cpu::button::kSpecial, ganon->steps[2].buttons);
            CHECK_EQ(wantBtn[i], ganon->steps[4].buttons);
            CHECK_EQ(wantX[i], ganon->steps[4].x);
            CHECK_EQ(wantY[i], ganon->steps[4].y);
            CHECK_EQ(wantRef[i], ganon->steps[4].ref);

            // SHFFL actions sit at 51..55 (ground) / 44..48 (shield) and fit ALL fighters.
            const cpu::Action* shffl = cpu::actionFor(lists[l], shfflStarts[l] + i, kFox);
            REQUIRE(shffl != NULL);
            CHECK((shffl->flags & cpu::kForShffl) != 0);
            CHECK((shffl->flags & cpu::kEndsWithSteps) != 0);
            CHECK(cpu::actionFor(lists[l], shfflStarts[l] + i, kGanon) == shffl);
            CHECK(cpu::actionFor(lists[l], shfflStarts[l] + i, kSamus) == shffl);
            CHECK(cpu::actionFor(lists[l], shfflStarts[l] + i, kLink) == shffl);
            CHECK_EQ(cpu::button::kJump, shffl->steps[0].buttons);
            CHECK_EQ(cpu::kUntilTakeoff, shffl->steps[1].until);
            CHECK_EQ(wantBtn[i], shffl->steps[2].buttons);
            CHECK_EQ(wantX[i], shffl->steps[2].x);
            CHECK_EQ(wantY[i], shffl->steps[2].y);
            CHECK_EQ(wantRef[i], shffl->steps[2].ref);
            CHECK_EQ(cpu::kUntilFalling, shffl->steps[3].until);
        }
    }

    // FFL actions sit at kAirFflNair (27..31) in kListAir and fit ALL fighters.
    for (int i = 0; i < 5; i++)
    {
        const cpu::Action* ffl = cpu::actionFor(cpu::kListAir, cpu::kAirFflNair + i, kMario);
        REQUIRE(ffl != NULL);
        CHECK((ffl->flags & cpu::kForFfl) != 0);
        CHECK((ffl->flags & cpu::kEndsWithSteps) != 0);
        CHECK(cpu::actionFor(cpu::kListAir, cpu::kAirFflNair + i, kLink) == ffl);
        CHECK_EQ(wantBtn[i], ffl->steps[0].buttons);
        CHECK_EQ(wantX[i], ffl->steps[0].x);
        CHECK_EQ(wantY[i], ffl->steps[0].y);
        CHECK_EQ(wantRef[i], ffl->steps[0].ref);
        CHECK_EQ(cpu::kUntilFalling, ffl->steps[1].until);
    }

    // Menu rows live on CPU > Counters & Reversals (P_CPU_COUNTERS), with matching descriptions.
    const ui::Page& page = ui::pages::kCpuCounters;
    REQUIRE(page.count == 10);
    CHECK(strcmp(page.options[0].name, "Counter Mode") == 0);
    CHECK(strcmp(page.options[4].name, "OoS Counter Timing") == 0);
    CHECK_EQ(ui::kKindChoice, page.options[4].kind);
    CHECK_EQ(0, page.options[4].def); // Leftmost default UI index 0 = Full Move (stored kShieldTimingFullMove)
    CHECK(strcmp(page.options[6].name, "Edit Counter Mix") == 0);
    CHECK(strcmp(page.options[7].name, "Per-Hit Counters") == 0);
    CHECK(strcmp(page.options[8].name, "Adaptive CPU") == 0);
    CHECK(strcmp(page.options[9].name, "SHFFL Timing") == 0);
    CHECK_EQ(ui::kKindChoice, page.options[9].kind);
    CHECK_EQ(cpu::kShfflFramePerfect, page.options[9].def);
    CHECK_EQ(cpu::kShfflTimingCount - 1, page.options[9].max);

    for (int r = 0; r < page.count; r++)
    {
        const char* desc = extra::optionDesc(ui::pages::P_CPU_COUNTERS, static_cast<u8>(r));
        CHECK(desc != NULL && desc[0] != '\0');
    }
}

// ---- SD Backward-Compatible Storage Migration -------------------------------

TEST(cpu_shffl, storage_migration_from_44_byte_cpu_options_and_round_trip)
{
    CHECK_EQ(61u, sizeof(cpu::CpuOptions));
    CHECK_EQ(64u, sizeof(main::CpuSettings));
    CHECK_EQ(744u, sizeof(main::Settings));

    host::card::reset();
    bootStorage();
    // Fresh defaults: Auto L-Cancel = On (1), SHFFL Timing = Frame-Perfect (0).
    CHECK_EQ(1, static_cast<int>(main::settings().cpu.options.autoLCancel));
    CHECK_EQ(static_cast<int>(cpu::kShfflFramePerfect), static_cast<int>(main::settings().cpu.options.shfflTiming));

    // Persist non-default values (Off + Late) and verify round-trip.
    main::settings().cpu.options.dualStickSdi = 1;
    main::settings().cpu.options.autoLCancel = 0;
    main::settings().cpu.options.shfflTiming = cpu::kShfflLate;
    storage::settingsMenuClosed();
    for (int i = 0; i < 4; i++)
    {
        storage::settingsUpdate();
    }
    storage::detach();

    bootStorage();
    CHECK_EQ(1, static_cast<int>(main::settings().cpu.options.dualStickSdi));
    CHECK_EQ(0, static_cast<int>(main::settings().cpu.options.autoLCancel));
    CHECK_EQ(static_cast<int>(cpu::kShfflLate), static_cast<int>(main::settings().cpu.options.shfflTiming));

    // Persist Random (4) + On (1) and verify round-trip.
    main::settings().cpu.options.autoLCancel = 1;
    main::settings().cpu.options.shfflTiming = cpu::kShfflRandom;
    storage::settingsMenuClosed();
    for (int i = 0; i < 4; i++)
    {
        storage::settingsUpdate();
    }
    storage::detach();

    bootStorage();
    CHECK_EQ(1, static_cast<int>(main::settings().cpu.options.autoLCancel));
    CHECK_EQ(static_cast<int>(cpu::kShfflRandom), static_cast<int>(main::settings().cpu.options.shfflTiming));
    storage::detach();

    // Simulate a pre-SHFFL 44-byte CpuOptions file (kAreaCpu.used == 47) where
    // the truncated bytes on disk are zeroed: loading MUST migrate to defaults
    // (autoLCancel = 1, shfflTiming = 0) while keeping earlier fields intact!
    const char* file = host::card::has("settings-b.bin") ? "settings-b.bin" : "settings-a.bin";
    REQUIRE(host::card::has(file));
    u8* raw = host::card::data(file);
    storage::SettingsHead* head = reinterpret_cast<storage::SettingsHead*>(raw + sizeof(storage::FileHeader));
    storage::AreaEntry* table =
        reinterpret_cast<storage::AreaEntry*>(raw + sizeof(storage::FileHeader) + sizeof(storage::SettingsHead));
    storage::AreaEntry* cpuArea = NULL;
    for (int i = 0; i < head->areaCount; i++)
    {
        if (table[i].id == storage::kAreaCpu)
        {
            cpuArea = &table[i];
            break;
        }
    }
    REQUIRE(cpuArea != NULL);
    CHECK_EQ(64u, static_cast<u32>(cpuArea->used));
    const u32 preShfflUsed = offsetof(main::CpuSettings, options) + offsetof(cpu::CpuOptions, autoLCancel);
    CHECK_EQ(47u, preShfflUsed);
    // Zero the two bytes past used = 47 on disk to prove defaults come from
    // applyMenuDefaults(), not leftover file bytes.
    raw[cpuArea->offset + 47] = 0;
    raw[cpuArea->offset + 48] = 3;
    cpuArea->used = static_cast<u8>(preShfflUsed);
    storage::FileHeader* fh = reinterpret_cast<storage::FileHeader*>(raw);
    fh->checksum = storage::checksum(raw + storage::kChecksumFrom, fh->size - storage::kChecksumFrom);

    bootStorage();
    CHECK_LOG("22 areas, 1 with new fields, 0 at defaults, 0 unknown");
    CHECK_EQ(1, static_cast<int>(main::settings().cpu.options.dualStickSdi));
    CHECK_EQ(1, static_cast<int>(main::settings().cpu.options.autoLCancel));
    CHECK_EQ(static_cast<int>(cpu::kShfflFramePerfect), static_cast<int>(main::settings().cpu.options.shfflTiming));
    storage::detach();
}

TEST(cpu_brain_ext, record_slot_weights_use_ext_for_slots_6_to_11_and_safe_kb_guards_subnormals)
{
    main::RecordingSettings r;
    memset(&r, 0, sizeof(r));
    for (int i = 0; i < 6; i++)
    {
        r.cpuChance[i] = static_cast<u8>(10 + i);
        r.cpuChanceExt[i] = static_cast<u8>(60 + i);
    }
    r.manageSide = 1;
    r.manageSlot = 7;
    r.manageCopyTo = 9;
    r.startOnFirstInput = 1;
    for (int i = 0; i < 6; i++)
    {
        r.hmnChanceExt[i] = 99;
    }
    for (int s = 0; s < 6; s++)
    {
        CHECK_EQ(static_cast<u32>(10 + s), static_cast<u32>(cpu::cpuRecordSlotWeight(r.cpuChance, r.cpuChanceExt, s)));
    }
    for (int s = 6; s < 12; s++)
    {
        CHECK_EQ(static_cast<u32>(60 + (s - 6)),
                 static_cast<u32>(cpu::cpuRecordSlotWeight(r.cpuChance, r.cpuChanceExt, s)));
    }
    CHECK_EQ(0u, static_cast<u32>(cpu::cpuRecordSlotWeight(r.cpuChance, r.cpuChanceExt, -1)));
    CHECK_EQ(0u, static_cast<u32>(cpu::cpuRecordSlotWeight(r.cpuChance, r.cpuChanceExt, 12)));

    // Subnormal, zero, and NaN knockback vectors must normalize cleanly without NaN/Inf.
    float ux = 0.0f, uy = 0.0f, len = 0.0f;
    const u32 nanBits = 0x7FC00000u;
    float nanVal = 0.0f;
    memcpy(&nanVal, &nanBits, sizeof(nanVal));
    const float subnormal = 1e-30f;
    cpu::safeNormalizeKb(subnormal, 0.0f, -1.0f, 1.0f, ux, uy, len);
    CHECK(ux == ux && uy == uy && len == len);
    CHECK(len > 1.0f);
    CHECK_NEAR(-0.707106f, ux, 0.01f);
    CHECK_NEAR(0.707106f, uy, 0.01f);

    cpu::safeNormalizeKb(nanVal, 1.0f, 1.0f, 0.0f, ux, uy, len);
    CHECK(ux == ux && uy == uy && len == len);
    CHECK_NEAR(1.0f, ux, 0.01f);
    CHECK_NEAR(0.0f, uy, 0.01f);

    cpu::safeNormalizeKb(3.0f, 4.0f, 0.0f, 1.0f, ux, uy, len);
    CHECK_NEAR(5.0f, len, 0.01f);
    CHECK_NEAR(0.6f, ux, 0.01f);
    CHECK_NEAR(0.8f, uy, 0.01f);
}

TEST(cpu_core, combo_escape_delay_and_random_spread_resolution)
{
    CHECK_EQ(0, cpu::comboEscapeRandomSpread(cpu::kComboEscRandOff));
    CHECK_EQ(1, cpu::comboEscapeRandomSpread(cpu::kComboEscRand1f));
    CHECK_EQ(2, cpu::comboEscapeRandomSpread(cpu::kComboEscRand2f));
    CHECK_EQ(3, cpu::comboEscapeRandomSpread(cpu::kComboEscRand3f));
    CHECK_EQ(5, cpu::comboEscapeRandomSpread(cpu::kComboEscRand5f));
    CHECK_EQ(0, cpu::comboEscapeRandomSpread(99u));

    // Default 0f + Off stays strictly Frame-1 (0f).
    for (u32 r = 0; r < 16; r++)
    {
        CHECK_EQ(0, cpu::resolveComboEscapeDelay(0, cpu::kComboEscRandOff, r));
        CHECK_EQ(3, cpu::resolveComboEscapeDelay(3, cpu::kComboEscRandOff, r));
    }

    // 0f + +-2f covers {0, 1, 2} uniformly without negative delays.
    u32 mask0 = 0u;
    for (u32 r = 0; r < 12; r++)
    {
        int d = cpu::resolveComboEscapeDelay(0, cpu::kComboEscRand2f, r);
        CHECK(d >= 0 && d <= 2);
        mask0 |= (1u << d);
    }
    CHECK_EQ(0x7u, mask0);

    // 3f + +-2f covers {1, 2, 3, 4, 5} uniformly.
    u32 mask3 = 0u;
    for (u32 r = 0; r < 20; r++)
    {
        int d = cpu::resolveComboEscapeDelay(3, cpu::kComboEscRand2f, r);
        CHECK(d >= 1 && d <= 5);
        mask3 |= (1u << d);
    }
    CHECK_EQ(0x3Eu, mask3);

    // 15f + +-5f covers [10, 20], and high Counter Delay + Escape Delay clamps inside [0, 99].
    for (u32 r = 0; r < 25; r++)
    {
        int d = cpu::resolveComboEscapeDelay(15, cpu::kComboEscRand5f, r);
        CHECK(d >= 10 && d <= 20);
        int hi = cpu::resolveComboEscapeDelay(97, cpu::kComboEscRand5f, r);
        CHECK(hi >= 92 && hi <= 99);
    }

    // CPU Options > Counters > Counter Delay is honored under Combo Lab Dodge, Jump, Custom Mix,
    // and Counter, composes with Escape Delay / Random Delay, and stays 0 when Combo Escape is None.
    CHECK_EQ(15, cpu::cpuComboEscapeDelay(15, 0, cpu::kComboEscRandOff, false, 0u));
    CHECK_EQ(20, cpu::cpuComboEscapeDelay(15, 5, cpu::kComboEscRandOff, false, 0u));
    CHECK_EQ(99, cpu::cpuComboEscapeDelay(95, 10, cpu::kComboEscRandOff, false, 0u));
    CHECK_EQ(0, cpu::cpuComboEscapeDelay(15, 5, cpu::kComboEscRand5f, true, 3u));
    u32 mask15 = 0u;
    for (u32 r = 0; r < 20; r++)
    {
        int d = cpu::cpuComboEscapeDelay(10, 5, cpu::kComboEscRand2f, false, r);
        CHECK(d >= 13 && d <= 17);
        mask15 |= (1u << (d - 13));
    }
    CHECK_EQ(0x1Fu, mask15);
}

TEST(cpu_core, footstool_victim_detection_tumble_fall_and_recovery_hold)
{
    // Victim statuses: Tread_Damage (0x6E), Tread_Damage_Rv (0x6F), Tread_Damage_Air (0x70), Tread_Fall (0x71).
    CHECK(cpu::isFootstoolVictimStatus(game::kStatusTreadDamage));
    CHECK(cpu::isFootstoolVictimStatus(game::kStatusTreadDamageRv));
    CHECK(cpu::isFootstoolVictimStatus(game::kStatusTreadDamageAir));
    CHECK(cpu::isFootstoolVictimStatus(game::kStatusTreadFall));
    // Attacker (Tread_Jump 0x6D) and adjacent/other statuses must be excluded.
    CHECK(!cpu::isFootstoolVictimStatus(game::kStatusTreadJump));
    CHECK(!cpu::isFootstoolVictimStatus(game::kStatusPass));
    CHECK(!cpu::isFootstoolVictimStatus(game::kStatusDamageFall));
    CHECK(!cpu::isFootstoolVictimStatus(game::kStatusWait));

    // Tread_Fall (0x71) joins DamageFly..DamageFall as a ground-techable tumble status.
    CHECK(cpu::isTumbleOrFootstoolFall(game::kStatusDamageFly));
    CHECK(cpu::isTumbleOrFootstoolFall(game::kStatusDamageFall));
    CHECK(cpu::isTumbleOrFootstoolFall(game::kStatusTreadFall));
    CHECK(!cpu::isTumbleOrFootstoolFall(game::kStatusTreadDamage));
    CHECK(!cpu::isTumbleOrFootstoolFall(game::kStatusTreadDamageAir));
    CHECK(!cpu::isTumbleOrFootstoolFall(game::kStatusFall));

    // Fresh entry into any footstool victim status triggers kCounter (including out of hitstun),
    // while in-animation transitions (0x6E->0x6F, 0x70->0x71) or simultaneous hits do not re-trigger.
    CHECK(cpu::cpuFootstoolEntered(game::kStatusTreadDamage, game::kStatusWait, false));
    CHECK(cpu::cpuFootstoolEntered(game::kStatusTreadDamageAir, game::kStatusDamageFly, false));
    CHECK(cpu::cpuFootstoolEntered(game::kStatusTreadFall, game::kStatusFall, false));
    CHECK(!cpu::cpuFootstoolEntered(game::kStatusTreadDamageRv, game::kStatusTreadDamage, false));
    CHECK(!cpu::cpuFootstoolEntered(game::kStatusTreadFall, game::kStatusTreadDamageAir, false));
    CHECK(!cpu::cpuFootstoolEntered(game::kStatusTreadDamageAir, game::kStatusFall, true));
    CHECK(!cpu::cpuFootstoolEntered(game::kStatusTreadJump, game::kStatusFall, false));

    // Offstage airborne kCounter stays protected during footstool animations, then yields once exited.
    CHECK(!cpu::cpuCounterActiveWork(true, true, 0, 0, false, false, -1, false));
    CHECK(cpu::cpuCounterActiveWork(true, true, 0, 0, false, false, -1, true));
    CHECK(!cpu::cpuCounterActiveWork(false, true, 0, 0, false, false, -1, true));
}

TEST(cpu_core, independent_mixup_weights_normalize_and_pick_proportionally)
{
    const u8 eq[4] = {25, 25, 25, 25};
    for (int i = 0; i < 4; i++)
    {
        CHECK_EQ(25, cpu::cpuWeightPercent(eq, i));
    }

    // Non-100 sum (75): three equal weights -> 33% each, zero weight -> 0%.
    const u8 threeWay[4] = {25, 25, 25, 0};
    CHECK_EQ(33, cpu::cpuWeightPercent(threeWay, 0));
    CHECK_EQ(33, cpu::cpuWeightPercent(threeWay, 1));
    CHECK_EQ(33, cpu::cpuWeightPercent(threeWay, 2));
    CHECK_EQ(0, cpu::cpuWeightPercent(threeWay, 3));

    // Arbitrary sum > 100 (200): {100, 100, 0, 0} -> 50% / 50% / 0% / 0%.
    const u8 twoMax[4] = {100, 100, 0, 0};
    CHECK_EQ(50, cpu::cpuWeightPercent(twoMax, 0));
    CHECK_EQ(50, cpu::cpuWeightPercent(twoMax, 1));
    CHECK_EQ(0, cpu::cpuWeightPercent(twoMax, 2));

    // All-zero falls back to uniform 25% each and uniform picks.
    const u8 zeros[4] = {0, 0, 0, 0};
    for (int i = 0; i < 4; i++)
    {
        CHECK_EQ(25, cpu::cpuWeightPercent(zeros, i));
        CHECK_EQ(i, cpu::cpuWeightedPick(zeros, static_cast<u32>(i)));
    }
    CHECK_EQ(0, cpu::cpuWeightPercent(eq, -1));
    CHECK_EQ(0, cpu::cpuWeightPercent(eq, 4));

    // Proportional pick distribution for arbitrary non-100 weights {10, 30, 0, 20} (sum 60).
    const u8 skew[4] = {10, 30, 0, 20};
    int counts[4] = {0, 0, 0, 0};
    for (u32 r = 0; r < 60u; r++)
    {
        int pick = cpu::cpuWeightedPick(skew, r);
        REQUIRE(pick >= 0 && pick < 4);
        counts[pick]++;
    }
    CHECK_EQ(10, counts[0]);
    CHECK_EQ(30, counts[1]);
    CHECK_EQ(0, counts[2]);
    CHECK_EQ(20, counts[3]);
}
} // namespace cpu_shffl_unit
