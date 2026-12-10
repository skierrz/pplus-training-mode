// Adversarial god-mode host fuzzing suite exercising IEEE-754 non-finite math,
// integer/u16 wraparound, binary/wire parsers, PSA boundary pointers, multi-step
// FSMs, and SD storage / replay / 8-port controller invariants.
//
// Scales cleanly via TM_FUZZ_ITERS and TM_FUZZ_SEED so routine `make check-host`
// stays fast while `make fuzz-host` / `make fuzz-deep` / `make fuzz-godmode`
// hammer tens of thousands of hostile inputs under ASan, UBSan, and MSVC RTC.
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "extra/action_log_core.h"
#include "extra/adaptive_cpu_core.h"
#include "extra/attack_editor_core.h"
#include "extra/challenge_flow_course_core.h"
#include "extra/challenge_reaction_techchase_core.h"
#include "extra/challenge_snake_recovery_core.h"
#include "extra/curated_isolation_core.h"
#include "extra/di_cstick_core.h"
#include "extra/di_picker_core.h"
#include "extra/di_stage_physics_core.h"
#include "extra/drill_floorhug_core.h"
#include "extra/drill_hud_core.h"
#include "extra/drill_powershield_core.h"
#include "extra/drill_practice_core.h"
#include "extra/fighter_tech_eval.h"
#include "extra/hitbox_colors_core.h"
#include "extra/hitbox_heatmap_core.h"
#include "extra/input_viewer_core.h"
#include "extra/item_training_core.h"
#include "extra/kb_solver_core.h"
#include "extra/lz77_ascii.h"
#include "extra/move_framedata_core.h"
#include "extra/net_alloc.h"
#include "extra/pplus_recovery_core.h"
#include "extra/pplus_tech_tracker_core.h"
#include "extra/scenario_presets_core.h"
#include "extra/stage_geom_math.h"
#include "extra/theme_ini_core.h"
#include "extra/timing_meter_core.h"
#include "extra/ui_assets_core.h"
#include "extra/wolf_flash_core.h"
#include "host/card.h"
#include "host/fakes.h"
#include "main/record/recording_fsm.h"
#include "main/record/slots.h"
#include "host/fixtures.h"
#include "host/prop.h"
#include "host/test.h"
#include "main/cpu/di_logic.h"
#include "main/cpu/shield_timing_logic.h"
#include "main/cpu/tech_logic.h"
#include "main/game/overlays.h"
#include "main/game/replay_takeover_core.h"
#include "main/savestate/rle_codec.h"
#include "main/savestate/settings.h"
#include "main/savestate/tms_format.h"
#include "main/settings.h"
#include "main/storage/areas.h"
#include "main/storage/block.h"
#include "main/storage/file_io.h"
#include "main/storage/format.h"
#include "main/storage/notice.h"
#include "main/storage/recording_file.h"
#include "main/storage/settings_file.h"
#include "main/storage/share_code.h"
#include "main/storage/storage.h"
#include "shared/game/pad_map.h"
#include "shared/game/stick.h"
#include "shared/math_util.h"
#include "stub/packed_file.h"

using namespace tm;
using namespace host::prop;

namespace {
    const u8 kCanary = 0xA5u;

    void fillCanary(u8* buf, u32 n)
    {
        memset(buf, kCanary, n);
    }

    bool checkCanary(const u8* buf, u32 n)
    {
        for (u32 i = 0u; i < n; i++)
        {
            if (buf[i] != kCanary)
            {
                return false;
            }
        }
        return true;
    }

    bool validShareDecodeTarget(const main::Settings& s)
    {
        if (s.recording.randomPercent[0] > savestate::kMaxRandomPercent
            || s.recording.randomPercent[1] > savestate::kMaxRandomPercent)
        {
            return false;
        }
        if (s.general.playerPercent > 999u || s.cpu.percent > 999u || s.comboTrainer.fixedDamage > 999u)
        {
            return false;
        }
        if (s.general.ledgeMaxFrames < 30u || s.general.ledgeMaxFrames > 64u)
        {
            return false;
        }
        if (s.controls.advanceDelay < 5u || s.controls.advanceDelay > 60u)
        {
            return false;
        }
        if (s.osd.maxMessages < 1u || s.osd.maxMessages > 6u || s.osd.advantageTolerance > 5u)
        {
            return false;
        }
        if (s.display.heatmapOpacity < 20u || s.display.heatmapOpacity > 100u
            || s.display.heatmapColorFrames < 1u || s.display.heatmapColorFrames > 30u)
        {
            return false;
        }
        if (s.display.hitboxColorMode >= main::kHitboxColorModeCount
            || s.display.diVectorMode >= main::kDiGuideModeCount
            || s.display.psaInspector >= main::kPsaTargetCount)
        {
            return false;
        }
        if (s.comboTrainer.comboTimerAdjustment < -60 || s.comboTrainer.comboTimerAdjustment > 60)
        {
            return false;
        }
        if ((s.comboTrainer.enabledMeters & ~main::kMeterAll) != 0u)
        {
            return false;
        }
        if ((s.osdPresets.flags & ~main::kOsdFlagsAll) != 0u)
        {
            return false;
        }
        if (s.cpu.options.tdi >= cpu::kTdiCount || s.cpu.options.shieldTiming >= cpu::kShieldTimingCount
            || s.cpu.options.recovery >= cpu::kRecoveryCount || s.cpu.options.ledgeOption >= cpu::kLedgeOptionCount
            || s.cpu.options.adaptiveMode >= cpu::kAdaptiveModeCount
            || s.cpu.options.shfflTiming >= cpu::kShfflTimingCount)
        {
            return false;
        }
        for (int side = 0; side < main::kSideCount; side++)
        {
            for (int g = 0; g < main::kOverlayGroups; g++)
            {
                if (s.overlay[side].groups[g] >= game::kOverlayChoiceCount)
                {
                    return false;
                }
            }
        }
        for (int i = 0; i < main::kDrillOsdSlotCount; i++)
        {
            if ((s.drillOsds.slots[i].addedMask & ~0x3FFFFFu) != 0u
                || (s.drillOsds.slots[i].mutedMask & ~0x3FFFFFu) != 0u
                || (s.drillOsds.slots[i].addedMask & s.drillOsds.slots[i].mutedMask) != 0u)
            {
                return false;
            }
        }
        if (s.inputViewerOpts.mode >= main::kViewerModeCount || s.inputViewerOpts.labels > 1u
            || s.inputViewerOpts.moveFrameData >= main::kStudyModeCount
            || s.inputViewerOpts.hitboxArrows >= main::kStudyModeCount)
        {
            return false;
        }
        return true;
    }
}

// =============================================================================
// 1. Adversarial IEEE-754 Math, Solver, Geometry, and Core Float Torture
// =============================================================================
TEST(fuzz_godmode, ieee754_math_and_solver_torture)
{
    const int iters = envFuzzIters(120);
    Rng rng(envFuzzSeed(0x101u));

    // Deterministic targeted probes for confirmed NaN / +Inf / huge-square bugs.
    {
        // math::clampf(NaN, -1, 1) must stay finite and within bounds.
        float c = math::clampf(makeNaN(), -1.0f, 1.0f);
        CHECK(isFiniteFloat(c));
        CHECK(c >= -1.0f && c <= 1.0f);

        // game::stickRoot on 0, negative, +Inf, NaN, and 1e20f.
        CHECK(isFiniteFloat(game::stickRoot(0.0f)));
        CHECK(game::stickRoot(0.0f) == 0.0f);
        CHECK(isFiniteFloat(game::stickRoot(-1.0f)));
        CHECK(game::stickRoot(-1.0f) == 0.0f);
        CHECK(isFiniteFloat(game::stickRoot(makeInf(false))));
        CHECK(isFiniteFloat(game::stickRoot(makeNaN())));
        float sr = game::stickRoot(1.0e20f);
        CHECK(isFiniteFloat(sr));
        CHECK(sr > 0.9e10f && sr < 1.1e10f);

        // kbClampCircle on 1e20f (x*x overflows to +Inf) and negative/NaN radius.
        float kx = 1.0e20f;
        float ky = 1.0e20f;
        extra::kbClampCircle(kx, ky, 1.0f);
        CHECK(isFiniteFloat(kx));
        CHECK(isFiniteFloat(ky));
        CHECK(kx * kx + ky * ky <= 1.01f);

        float negRx = 2.0f, negRy = 3.0f;
        extra::kbClampCircle(negRx, negRy, -1.0f);
        CHECK(isFiniteFloat(negRx) && isFiniteFloat(negRy));
        CHECK(negRx == 0.0f && negRy == 0.0f);

        // diPickerSqrt / diNormalizeUnit / resolveSurvivalDi / diQuantizeCoord
        CHECK(isFiniteFloat(extra::diPickerSqrt(makeInf(false))));
        CHECK(isFiniteFloat(extra::diPickerSqrt(makeNaN())));
        float nx = 1.0e30f, ny = 1.0e30f;
        extra::diNormalizeUnit(nx, ny);
        CHECK(isFiniteFloat(nx) && isFiniteFloat(ny));
        CHECK(nx * nx + ny * ny <= 1.01f);

        extra::DiVectorResult surv = extra::resolveSurvivalDi(1.0e30f, 1.0e30f, makeNaN(), 0.0f, 1.0f);
        CHECK(isFiniteFloat(surv.dx) && isFiniteFloat(surv.dy));
        extra::DiVectorResult survNan = extra::resolveSurvivalDi(makeNaN(), makeInf(false), 0.0f, 0.0f, 1.0f);
        CHECK(isFiniteFloat(survNan.dx) && isFiniteFloat(survNan.dy));
        s16 qNan = extra::diQuantizeCoord(makeNaN());
        CHECK_EQ(0, static_cast<int>(qNan));

        // shouldHoldFullMoveShield MUST return false on NaN / +Inf / negative distSq.
        cpu::ShieldHoldInput shi;
        memset(&shi, 0, sizeof(shi));
        shi.shieldTiming = cpu::kShieldTimingFullMove;
        shi.attackerReadable = true;
        shi.latchedStatus = game::kStatusAttack;
        shi.attackerStatus = game::kStatusAttack;
        shi.attackerHasMoreHits = true;
        shi.distSq = makeNaN();
        CHECK(!cpu::shouldHoldFullMoveShield(shi));
        shi.distSq = makeInf(false);
        CHECK(!cpu::shouldHoldFullMoveShield(shi));
        shi.distSq = -1.0f;
        CHECK(!cpu::shouldHoldFullMoveShield(shi));

        // boundsAccumulateCapsule MUST reject NaN/Inf endpoints or radius without poisoning bounds.
        extra::HitboxBounds hb;
        extra::boundsReset(hb);
        float p1[3] = {makeNaN(), 0.0f, 0.0f};
        float p2[3] = {1.0f, 2.0f, 0.0f};
        CHECK(!extra::boundsAccumulateCapsule(hb, 0.0f, 0.0f, p1, p2, 5.0f));
        CHECK_EQ(0, static_cast<int>(hb.valid));
        float pInf[3] = {1.0f, 2.0f, makeInf(false)};
        float pInf2[3] = {1.0f, 2.0f, makeInf(true)};
        CHECK(!extra::boundsAccumulateCapsule(hb, 0.0f, 0.0f, pInf, pInf2, 1.0e30f));
        CHECK_EQ(0, static_cast<int>(hb.valid));

        // wolfSqrtf on NaN / +Inf.
        CHECK(isFiniteFloat(extra::wolfSqrtf(makeNaN())));
        CHECK(isFiniteFloat(extra::wolfSqrtf(makeInf(false))));

        // stepSmoothCameraAnchor MUST NOT let a NaN goal permanently poison curX/curY.
        bool camValid = true;
        float camX = 10.0f, camY = 5.0f;
        extra::stepSmoothCameraAnchor(makeNaN(), makeInf(false), camValid, camX, camY);
        CHECK(isFiniteFloat(camX) && isFiniteFloat(camY));

        // computeHitboxLaunchArrow MUST NOT let NaN radius poison markHalf/tip.
        extra::HitboxArrowSpec sp = extra::computeHitboxLaunchArrow(45, 1.0f, 0.0f, 0.0f, makeNaN());
        CHECK(isFiniteFloat(sp.markHalf) && isFiniteFloat(sp.tipX) && isFiniteFloat(sp.tipY));

        // drillHudFormatHighlight with NULL / negative outSize.
        extra::DrillHudState dhs;
        extra::drillHudInit(dhs, drills::kDrillLedgedash, 0u);
        extra::drillHudFormatHighlight(dhs, NULL, 32);
        char tiny[8];
        fillCanary(reinterpret_cast<u8*>(tiny), sizeof(tiny));
        extra::drillHudFormatHighlight(dhs, tiny, -16);
        extra::drillHudFormatHighlight(dhs, tiny, 0);
        CHECK(checkCanary(reinterpret_cast<const u8*>(tiny), sizeof(tiny)));

        // action_log_core moveFrameCardLatch with NULL arrays and NaN floats must not crash or corrupt.
        extra::MoveFrameCard card;
        memset(&card, 0, sizeof(card));
        CHECK(extra::moveFrameCardLatch(card, game::kStatusAttack, 1, "Jab", 20, 4, NULL, NULL, NULL, 4, NULL, NULL,
                                        makeNaN()));
        CHECK_EQ(0, static_cast<int>(card.startup));
        CHECK_EQ(0, static_cast<int>(card.iasa));
        CHECK_EQ(20, static_cast<int>(card.total));
    }

    for (int i = 0; i < iters; i++)
    {
        float a = rng.hostileFloat();
        float b = rng.hostileFloat();
        float c = rng.hostileFloat();
        float d = rng.hostileFloat();

        // math::clampf
        float cf = math::clampf(a, -100.0f, 100.0f);
        CHECK(isFiniteFloat(cf) && cf >= -100.0f && cf <= 100.0f);

        // stickRoot
        float sr = game::stickRoot(a);
        CHECK(isFiniteFloat(sr) && sr >= 0.0f);

        // kb_solver_core
        float cx = a, cy = b;
        float rad = rng.coin(70u) ? rng.floatRange(0.1f, 5.0f) : c;
        extra::kbClampCircle(cx, cy, rad);
        CHECK(isFiniteFloat(cx) && isFiniteFloat(cy));
        if (isFiniteFloat(rad) && rad >= 0.0f && rad <= 1000.0f)
        {
            CHECK(cx * cx + cy * cy <= rad * rad + 0.05f);
        }

        float vx = a, vy = b;
        extra::kbApplyDi(vx, vy, c, d);
        if (isFiniteFloat(a) && isFiniteFloat(b) && fabsf(a) < 1e10f && fabsf(b) < 1e10f)
        {
            CHECK(isFiniteFloat(vx) && isFiniteFloat(vy));
        }

        // di_picker_core
        float dpx = a, dpy = b;
        extra::diNormalizeUnit(dpx, dpy);
        CHECK(isFiniteFloat(dpx) && isFiniteFloat(dpy));
        extra::DiVectorResult srRes = extra::resolveSurvivalDi(a, b, c, d, rng.coin() ? 1.0f : -1.0f);
        CHECK(isFiniteFloat(srRes.dx) && isFiniteFloat(srRes.dy));
        extra::DiVectorResult cbRes = extra::resolveMaxComboDi(a, b, c, d, rng.coin() ? 1.0f : -1.0f);
        CHECK(isFiniteFloat(cbRes.dx) && isFiniteFloat(cbRes.dy));
        s16 q = extra::diQuantizeCoord(a);
        CHECK(q >= -32760 && q <= 32760);

        // hitbox_heatmap_core
        extra::HitboxBounds hb;
        extra::boundsReset(hb);
        float p1[3] = {a, b, c};
        float p2[3] = {d, rng.hostileFloat(), rng.hostileFloat()};
        float rCap = rng.hostileFloat();
        if (extra::boundsAccumulateCapsule(hb, rng.hostileFloat(), rng.hostileFloat(), p1, p2, rCap))
        {
            CHECK(isFiniteFloat(hb.worldXMin) && isFiniteFloat(hb.worldXMax));
            CHECK(isFiniteFloat(hb.worldYMin) && isFiniteFloat(hb.worldYMax));
            CHECK(isFiniteFloat(hb.width) && isFiniteFloat(hb.height));
            CHECK(hb.width >= 0.0f && hb.height >= 0.0f);
        }

        // wolf_flash_core
        CHECK(isFiniteFloat(extra::wolfSqrtf(a)));
        extra::WolfFlashRay wray;
        extra::computeWolfFlashRay(a, b, c < 0.0f ? -1.0f : 1.0f, static_cast<u8>(rng.next() & 7u), wray);
        if (isFiniteFloat(a) && isFiniteFloat(b) && fabsf(a) < 1e6f && fabsf(b) < 1e6f)
        {
            CHECK(isFiniteFloat(wray.sweetX) && isFiniteFloat(wray.sweetY));
        }

        // hitbox_colors_core
        extra::HitboxArrowSpec sp = extra::computeHitboxLaunchArrow(rng.hostileInt(), a, b, c, d);
        CHECK(isFiniteFloat(sp.markHalf));
        if (isFiniteFloat(b) && isFiniteFloat(c) && fabsf(b) < 1e6f && fabsf(c) < 1e6f)
        {
            CHECK(isFiniteFloat(sp.tipX) && isFiniteFloat(sp.tipY));
        }

        // stage_geom_math with hostile/inverted/NaN stage bounds
        extra::StageGeometry g;
        memset(&g, 0, sizeof(g));
        g.floor.valid = 1;
        g.floor.leftX = a;
        g.floor.rightX = b;
        g.floor.centerY = c;
        g.blast.valid = 1;
        g.blast.left = d;
        g.blast.right = rng.hostileFloat();
        g.blast.bottom = rng.hostileFloat();
        g.blast.top = rng.hostileFloat();
        g.hasLedges = 1;
        g.leftLedge.x = a;
        g.leftLedge.y = c;
        g.rightLedge.x = b;
        g.rightLedge.y = c;
        u32 grng = rng.next();
        float sx = 0.0f, sy = 0.0f;
        if (extra::sampleSafeCandidate(g, grng, rng.coin(), sx, sy))
        {
            CHECK(isFiniteFloat(sx) && isFiniteFloat(sy));
            if (isFiniteFloat(g.blast.top) && isFiniteFloat(g.blast.bottom) && g.blast.top > g.blast.bottom)
            {
                CHECK(sy <= g.blast.top + 1.0f);
            }
        }
        if (extra::sampleOffstageMode(g, rng.intRange(0, 2), static_cast<u8>(rng.u32Range(0u, 5u)), grng, sx, sy))
        {
            CHECK(isFiniteFloat(sx) && isFiniteFloat(sy));
            if (isFiniteFloat(g.blast.top) && isFiniteFloat(g.blast.bottom) && g.blast.top > g.blast.bottom)
            {
                CHECK(sy <= g.blast.top + 1.0f);
            }
        }

        // drill_floorhug_core::fhFloorInt
        s32 fl = extra::fhFloorInt(a);
        (void)fl;

        // input_viewer_core::viewerFloatToStick
        s8 sv = extra::viewerFloatToStick(a);
        CHECK(sv >= -80 && sv <= 80);

        // scenario_presets_core SDI distance
        float sdiDist = extra::scenarioSdiDist(a, b);
        CHECK(isFiniteFloat(sdiDist) && sdiDist >= 0.0f);
    }
}

// =============================================================================
// 2. Multi-Frame Recovery FSM & Adaptive CPU Ring Wraparound Torture
// =============================================================================
TEST(fuzz_godmode, recovery_and_adaptive_cpu_fsm)
{
    const int iters = envFuzzIters(100);
    Rng rng(envFuzzSeed(0x202u));

    // Targeted regression: Adaptive CPU MovementTracker ring seam at idx_ == 127, offsets[i] == 0.
    {
        extra::MovementTracker mt;
        mt.reset();
        // Push kMovDash into slot 0, then advance until currentIndex() == 127 (kMovHistoryLen - 1).
        // Slot 0's predecessor in the ring IS slot 127 (currentIndex()), so zero lookback frames
        // exist before slot 0. With the wraparound bug (checking offsetTracker != idx_ before
        // wrapping -1 -> 127), calcWeight(kMovDash) self-matches slot 127..90 and returns > 0!
        mt.trackCategory(extra::kMovDash);
        mt.updateData(10, 10, 10, 10, 10, 0);
        while (mt.currentIndex() != extra::kMovHistoryLen - 1)
        {
            mt.trackCategory(extra::kMovIdle);
            mt.updateData(50, 50, 50, 50, 50, 0);
        }
        REQUIRE(extra::kMovHistoryLen - 1 == static_cast<int>(mt.currentIndex()));
        float w = mt.approxChance(extra::kMovDash);
        CHECK(isFiniteFloat(w));
        CHECK(w == 0.0f);
    }

    // Targeted regression: WeightedDie::add with NaN / -Inf / +Inf must not poison totalWeight or roll.
    {
        extra::WeightedDie die;
        die.clear();
        die.add(1, makeNaN());
        die.add(2, makeInf(false));
        die.add(3, makeInf(true));
        die.add(4, -5.0f);
        die.add(5, 1.0f);
        CHECK(isFiniteFloat(die.totalWeight()));
        CHECK(die.totalWeight() > 0.5f && die.totalWeight() < 1.5f);
        CHECK_EQ(5, die.roll(0.5f));
    }

    // Targeted regression: RecoveryState with fuzzed cliffChoice bits 5..7 must never OOB kCliffBtn[4].
    {
        extra::RecoveryState st;
        memset(&st, 0, sizeof(st));
        st.cliffChoice = 0xFFu;
        st.ledgeWaitFrames = 1;
        extra::RecoveryInput in;
        memset(&in, 0, sizeof(in));
        in.ftKind = 0; // Mario
        in.status = game::kStatusCliffWait;
        in.ledgeX = 68.0f;
        in.ledgeY = 0.0f;
        in.x = 68.0f;
        in.y = 0.0f;
        in.blastBottom = -140.0f;
        u32 recRng = 12345u;
        extra::RecoveryOutput out;
        extra::stepRecovery(in, st, recRng, out);
        CHECK(isFiniteFloat(out.stickX) && isFiniteFloat(out.stickY));
    }

    // Multi-frame Recovery FSM fuzzing across continuous 32-frame sequences with hostile floats.
    for (int trial = 0; trial < iters; trial++)
    {
        extra::RecoveryState st;
        extra::recoveryStateReset(st);
        if (rng.coin(25u))
        {
            st.cliffChoice = static_cast<u8>(rng.next() & 0xFFu);
            st.ledgeWaitFrames = static_cast<u8>(rng.u32Range(0u, 30u));
        }
        int ftKind = rng.intRange(0, 55);
        u32 recRng = rng.next();
        for (int step = 0; step < 32; step++)
        {
            extra::RecoveryInput in;
            memset(&in, 0, sizeof(in));
            in.ftKind = ftKind;
            in.status = rng.coin(20u) ? game::kStatusCliffWait : rng.intRange(0, 320);
            in.air = rng.coin(80u);
            in.canAct = rng.coin(60u);
            in.x = rng.coin(25u) ? rng.hostileFloat() : rng.floatRange(-260.0f, 260.0f);
            in.y = rng.coin(25u) ? rng.hostileFloat() : rng.floatRange(-180.0f, 180.0f);
            in.vx = rng.coin(25u) ? rng.hostileFloat() : rng.floatRange(-10.0f, 10.0f);
            in.vy = rng.coin(25u) ? rng.hostileFloat() : rng.floatRange(-10.0f, 10.0f);
            in.lr = rng.coin() ? 1.0f : -1.0f;
            in.animFrame = rng.coin(25u) ? rng.hostileFloat() : rng.floatRange(0.0f, 120.0f);
            in.jumpsLeft = rng.coin();
            in.numJumps = rng.intRange(0, 6);
            in.ledgeX = rng.coin(20u) ? rng.hostileFloat() : rng.floatRange(30.0f, 120.0f);
            in.ledgeY = rng.coin(20u) ? rng.hostileFloat() : rng.floatRange(-20.0f, 20.0f);
            in.ledgeDir = rng.coin() ? 1.0f : -1.0f;
            in.blastBottom = -140.0f;
            in.wallAhead = rng.coin(30u);
            in.wallDist = rng.coin(25u) ? rng.hostileFloat() : rng.floatRange(0.0f, 50.0f);
            in.yDistFloor = rng.coin(25u) ? rng.hostileFloat() : rng.floatRange(0.0f, 100.0f);
            in.recoveryMixup = static_cast<u8>(rng.u32Range(0u, 7u));
            extra::RecoveryOutput out;
            extra::stepRecovery(in, st, recRng, out);
            CHECK(isFiniteFloat(out.stickX) && isFiniteFloat(out.stickY));
            CHECK(out.stickX >= -1.01f && out.stickX <= 1.01f);
            CHECK(out.stickY >= -1.01f && out.stickY <= 1.01f);
        }
    }
}

// =============================================================================
// 3. Timing Meter Duplicate Press, u16 Wraparound & Challenge Core Torture
// =============================================================================
TEST(fuzz_godmode, timing_meter_and_drills_wraparound_torture)
{
    const int iters = envFuzzIters(100);
    Rng rng(envFuzzSeed(0x303u));

    // Targeted regression 1: Timing Meter MUST record a single Wavedash guardEdge ONCE, not twice.
    {
        extra::TimingSlotState st;
        extra::tmResetSlot(st);
        extra::TimingStepInput in;
        memset(&in, 0, sizeof(in));
        in.mode = extra::kTmModeWavedash;
        in.frame = 100;
        in.status = game::kStatusJumpSquat;
        in.jumpSquatLen = 4;
        in.eventCount = 1;
        in.events[0].status = game::kStatusJumpSquat;
        in.events[0].prev = game::kStatusWait;
        extra::tmStepSlot(st, in);
        CHECK_EQ(1, static_cast<int>(st.wdPhase));
        CHECK_EQ(0, static_cast<int>(st.wdPressCount));

        // Single guardEdge press on frame 101 in JumpSquat: wdPressCount MUST be 1, NOT 2!
        in.frame = 101;
        in.eventCount = 0;
        in.guardEdge = 1u;
        extra::tmStepSlot(st, in);
        CHECK_EQ(1, static_cast<int>(st.wdPressCount));
        CHECK_EQ(101, st.wdPressFrames[0]);
    }

    // Targeted regression 2: Powershield u16 guardFrames wraparound after 65,536 frames.
    {
        extra::PsSlot st;
        memset(&st, 0, sizeof(st));
        extra::psResetTransient(st);
        extra::PsInput in;
        memset(&in, 0, sizeof(in));
        in.frame = 1;
        in.guardButton = 1;
        in.status = game::kStatusGuardOn;
        in.laBasic77 = 1;
        extra::stepPowershield(in, st);
        st.guardFrames = 65535u;
        in.frame = 65536;
        in.status = game::kStatusGuard;
        in.laBasic77 = 0;
        extra::stepPowershield(in, st);
        // Must saturate at 65535, never wrap back to 0..2 and impersonate a fresh PS window!
        CHECK(st.guardFrames >= 100u);
    }

    // Targeted regression 3: Challenge Reaction/Techchase NULL frames, bad selfIdx, bad ringHead.
    {
        extra::ReactionTechchaseState st;
        u16 ring[extra::kReactionRingCap];
        extra::reactionTechchaseResetAll(st, ring, extra::kReactionRingCap);
        extra::reactionTechchaseStep(st, NULL, 2, 0);
        extra::ChallengeFrame cf[2];
        memset(cf, 0, sizeof(cf));
        extra::reactionTechchaseStep(st, cf, 2, -1);
        extra::reactionTechchaseStep(st, cf, 2, 2);
        extra::reactionTechchaseStep(st, cf, 0, 0);
        // Corrupted ringHead / rlRingCount must never OOB ring[] or stack sorted[64].
        st.ringHead = 200u;
        st.out.rlRingCount = 200u;
        extra::reactionLabPushSample(st, 12u, 1u);
        CHECK(st.ringHead < st.ringCap);
        CHECK(st.out.rlRingCount <= st.ringCap);
    }

    // Targeted regression 4: Challenge Flow Course NaN geometry & activeGate >= 4 / >= 32.
    {
        extra::FlowCourseState fc;
        extra::flowCourseResetAll(fc);
        extra::StageGeometry badG;
        memset(&badG, 0, sizeof(badG));
        badG.floor.valid = 1;
        badG.floor.leftX = makeNaN();
        badG.floor.rightX = makeInf(false);
        badG.floor.centerY = 0.0f;
        extra::flowCourseSetGeometry(fc, badG);
        CHECK_EQ(0, static_cast<int>(fc.layoutValid));

        // Now initialize valid geometry, then corrupt activeGate to 40 (would OOB gates[] & UB 1u << 40).
        badG.floor.leftX = -70.0f;
        badG.floor.rightX = 70.0f;
        extra::flowCourseSetGeometry(fc, badG);
        CHECK_EQ(1, static_cast<int>(fc.layoutValid));
        fc.out.activeGate = 40u;
        extra::ChallengeFrame cf;
        memset(&cf, 0, sizeof(cf));
        cf.frame = 100;
        extra::flowCourseStep(fc, cf);
        CHECK(fc.out.activeGate < 4u);
    }

    // Targeted regression 5: Snake C4 Recovery huge/+Inf dmgDelta & frame rewind.
    {
        extra::SnakeRecoveryState snk;
        extra::snakeRecoveryResetAll(snk);
        extra::StageGeometry g;
        memset(&g, 0, sizeof(g));
        g.floor.valid = 1;
        g.floor.leftX = -68.0f;
        g.floor.rightX = 68.0f;
        extra::ChallengeFrame cf;
        memset(&cf, 0, sizeof(cf));
        cf.frame = 500;
        cf.airborne = 1;
        cf.damage = 10.0f;
        extra::snakeRecoveryStep(snk, g, cf);
        // Rewind + +Inf damage must not trigger float-to-int UB or misclassify C4.
        cf.frame = 10;
        cf.hitstun = 10;
        cf.damage = makeInf(false);
        extra::snakeRecoveryStep(snk, g, cf);
        CHECK(isFiniteFloat(snk.out.lastSelfHitDamage));
        CHECK(isFiniteFloat(snk.out.totalSelfDamage));
        // Massive finite damage delta (65550 -> s16 wraps to 14!) must NOT misclassify as C4 (14..17).
        snk.hasPrevDamage = 1;
        snk.prevDamage = 0.0f;
        snk.prevLockout = 1;
        cf.frame = 600;
        cf.damage = 65550.0f;
        extra::snakeRecoveryStep(snk, g, cf);
        CHECK(snk.out.lastSelfHitKind != extra::kSnakeSelfHitC4);
    }

    // Randomized rewind & wraparound fuzzing across Timing Meter + Footstool/Skill Drills.
    extra::TimingSlotState tms;
    extra::tmResetSlot(tms);
    extra::DrillHudState hud;
    extra::drillHudInit(hud, drills::kDrillFootstoolAgt, 0u);
    for (int i = 0; i < iters; i++)
    {
        extra::TimingStepInput ti;
        memset(&ti, 0, sizeof(ti));
        ti.mode = static_cast<u8>(rng.u32Range(0u, 5u));
        ti.frame = rng.hostileInt();
        ti.status = static_cast<s16>(rng.intRange(-5, 320));
        ti.actIn = static_cast<s16>(rng.intRange(-2, 80));
        ti.jumpSquatLen = static_cast<s16>(rng.u32Range(0u, 10u));
        ti.guardEdge = static_cast<u8>(rng.next() & 1u);
        ti.posY = rng.coin(20u) ? rng.hostileFloat() : rng.floatRange(-50.0f, 100.0f);
        ti.eventCount = static_cast<u8>(rng.u32Range(0u, 4u));
        for (int e = 0; e < ti.eventCount; e++)
        {
            ti.events[e].status = static_cast<s16>(rng.intRange(0, 260));
            ti.events[e].prev = static_cast<s16>(rng.intRange(0, 260));
        }
        extra::tmStepSlot(tms, ti);
        CHECK(tms.wdPressCount <= 4u);
        CHECK(isFiniteFloat(tms.view.ratio));
        CHECK(isFiniteFloat(tms.view.zoneStart) && isFiniteFloat(tms.view.zoneEnd));
    }
}

// =============================================================================
// 4. Hostile Binary / Wire Parsers & Codec Torture
// =============================================================================
TEST(fuzz_godmode, binary_parsers_and_codecs_torture)
{
    const int iters = envFuzzIters(150);
    Rng rng(envFuzzSeed(0x404u));

    // 4a. Share Code: randomPercent 100..200 round-trip + full-length hostile decode + clamp exhaustiveness.
    {
        main::loadSettings(host::fakes::block());
        main::resetSettings();
        main::Settings src = main::settings();
        src.recording.randomPercent[0] = 150u;
        src.recording.randomPercent[1] = savestate::kMaxRandomPercent;
        storage::ShareCodeScratch scratch;
        char code[storage::kShareMaxCodeChars + 16];
        storage::ShareCodeResult er = storage::encodeShareCode(src, storage::areaBit(storage::kAreaRecording), code,
                                                               sizeof(code), scratch);
        REQUIRE(storage::kShareOk == er);

        main::Settings dst = main::settings();
        dst.recording.randomPercent[0] = 0u;
        dst.recording.randomPercent[1] = 0u;
        storage::ShareCodeResult ar = storage::applyShareCode(code, dst, storage::kAllAreas, scratch);
        REQUIRE(storage::kShareOk == ar);
        CHECK_EQ(150, static_cast<int>(dst.recording.randomPercent[0]));
        CHECK_EQ(static_cast<int>(savestate::kMaxRandomPercent), static_cast<int>(dst.recording.randomPercent[1]));
    }

    // Hostile full-length share codes (up to kShareMaxCodeChars + 64) + valid-CRC garbage payloads.
    {
        storage::ShareCodeScratch scratch;
        char hostile[storage::kShareMaxCodeChars + 64];
        for (int i = 0; i < iters; i++)
        {
            u32 len = rng.u32Range(0u, static_cast<u32>(sizeof(hostile) - 1u));
            for (u32 k = 0u; k < len; k++)
            {
                u8 b = static_cast<u8>(rng.next() & 0x7Fu);
                hostile[k] = b == 0u ? 'A' : static_cast<char>(b);
            }
            hostile[len] = '\0';
            storage::ShareCodeInfo info;
            (void)storage::inspectShareCode(hostile, info, scratch);

            // Valid-CRC random 19-area payload fuzzing: must NEVER leave any field out of valid bounds.
            main::Settings raw;
            rng.fillBytes(&raw, sizeof(raw));
            raw.magic = main::kSettingsMagic;
            raw.version = main::kSettingsVersion;
            raw.size = sizeof(main::Settings);
            char validCode[storage::kShareMaxCodeChars + 16];
            storage::ShareCodeResult er = storage::encodeShareCode(raw, storage::kAllAreas, validCode,
                                                                   sizeof(validCode), scratch);
            if (er == storage::kShareOk)
            {
                main::Settings target;
                main::loadSettings(host::fakes::block());
                main::resetSettings();
                target = main::settings();
                storage::ShareCodeResult ar = storage::applyShareCode(validCode, target, storage::kAllAreas, scratch);
                REQUIRE(storage::kShareOk == ar);
                CHECK(validShareDecodeTarget(target));
            }
        }
    }

    // 4b. TMS format: hostile headers, invalid slotEncoding/maxChunkBytes, NULL spans.
    {
        savestate::TmsHeader hdr;
        memset(&hdr, 0, sizeof(hdr));
        hdr.magic = savestate::kTmsMagic;
        hdr.version = savestate::kTmsVersion;
        hdr.fighterCount = 2u;
        hdr.slotEncoding = 99u; // invalid encoding!
        hdr.segmentCount = 1u;
        hdr.rawBytes = 64u;
        hdr.storedBytes = 64u;
        hdr.chunkCount = 1u;
        hdr.maxChunkBytes = 0u; // invalid maxChunkBytes == 0!
        u8 packed[savestate::kTmsHeaderBytes];
        REQUIRE(savestate::tmsPackHeader(hdr, packed));
        savestate::TmsHeader out;
        CHECK(savestate::tmsUnpackAndValidateHeader(packed, sizeof(packed), out) != savestate::kTmsOk);

        // Valid encoding, but chunkCount * maxChunkBytes < storedBytes.
        hdr.slotEncoding = savestate::kEncWordRle;
        hdr.maxChunkBytes = 32u;
        hdr.storedBytes = 64u;
        hdr.chunkCount = 1u;
        REQUIRE(savestate::tmsPackHeader(hdr, packed));
        CHECK(savestate::tmsUnpackAndValidateHeader(packed, sizeof(packed), out) != savestate::kTmsOk);

        // tmsStreamNextStep with spans == NULL MUST return false, not crash.
        savestate::TmsStreamPlan plan;
        memset(&plan, 0, sizeof(plan));
        plan.totalBytes = 64u;
        u8* p = NULL;
        u32 bytes = 0u;
        CHECK(!savestate::tmsStreamNextStep(plan, NULL, 1u, 32u, p, bytes));
    }

    // 4c. areas.cpp u32 wraparound check on table + count * sizeof(AreaEntry).
    {
        u8 dummy[64];
        memset(dummy, 0, sizeof(dummy));
        CHECK(!storage::validAreas(dummy, 0xFFFFFFFFu, 0xFFFFFFFCu, 2u));
    }

    // 4d. packed::checkHeader corrupt REL rejection (align=0, unaligned sectionInfoOffset).
    {
        u8 rel[256];
        memset(rel, 0, sizeof(rel));
        OSModuleHeader* hdr = reinterpret_cast<OSModuleHeader*>(rel);
        hdr->info.id = 1u;
        hdr->info.numSections = 2u;
        hdr->info.sectionInfoOffset = 0x60u;
        hdr->info.version = 3u;
        hdr->align = 0u; // invalid align == 0!
        hdr->bssAlign = 32u;
        hdr->impOffset = 0x80u;
        hdr->impSize = 0u;
        hdr->fixSize = 0x90u;
        hdr->prologSection = 1u;
        hdr->epilogSection = 1u;
        OSSectionInfo* secs = reinterpret_cast<OSSectionInfo*>(rel + 0x60u);
        secs[1].offset = 0x50u;
        secs[1].size = 0x10u;
        CHECK(packed::checkHeader(hdr, sizeof(rel), 1u) != NULL);

        // Now fix align=32, but make sectionInfoOffset unaligned (0x62): must be rejected!
        hdr->align = 32u;
        hdr->info.sectionInfoOffset = 0x62u;
        CHECK(packed::checkHeader(hdr, sizeof(rel), 1u) != NULL);
    }

    // 4e. ui_assets_core::parseTex0 with unknown gxFmt must return false.
    {
        u8 texBuf[128 + 32];
        memset(texBuf, 0, sizeof(texBuf));
        u8* aligned = texBuf + ((32u - (reinterpret_cast<u32>(texBuf) & 31u)) & 31u);
        math::putBe32(aligned + 0x00, extra::kTex0Magic);
        math::putBe32(aligned + 0x04, 0x60u); // blockSize
        math::putBe32(aligned + 0x10, 0x40u); // ofsData (32B aligned)
        math::putBe16(aligned + 0x1C, 16u);   // width
        math::putBe16(aligned + 0x1E, 16u);   // height
        math::putBe32(aligned + 0x20, 0xFFu); // bogus gxFmt
        extra::Tex0Info info;
        CHECK(!extra::parseTex0(aligned, 0x60u, info));
    }

    // 4f. move_framedata_core signed overflow torture.
    {
        CHECK_EQ(255, static_cast<int>(extra::moveComputeShieldStun(INT_MAX)));
        CHECK_EQ(255, static_cast<int>(extra::moveComputeShieldStun(10737414)));
        CHECK_EQ(0, static_cast<int>(extra::moveComputeShieldStun(INT_MIN)));
    }

    // 4g. attack_editor_core atkAppendStr bad pos + atkFormatDiff skipping undone patches.
    {
        u8 guard[48];
        fillCanary(guard, sizeof(guard));
        char* out = reinterpret_cast<char*>(guard + 8);
        out[0] = 'X';
        out[1] = '\0';
        // Negative pos and pos >= outSize must NOT write out of bounds!
        (void)extra::atkAppendStr(out, 16, -4, "boom");
        (void)extra::atkAppendStr(out, 16, 16, "boom");
        (void)extra::atkAppendStr(out, 16, 200, "boom");
        CHECK(checkCanary(guard, 8u));
        CHECK(checkCanary(guard + 24, 24u));

        // Undo restores original bytes -> atkFormatDiff MUST return 0 bytes (no bogus [ATKDIFF]).
        extra::PsaRawArg fakeArgs[15];
        memset(fakeArgs, 0, sizeof(fakeArgs));
        fakeArgs[1].argType = extra::kAtkArgInt;
        fakeArgs[1].data = 10u; // orig dmg = 10
        extra::PsaRawCmd fakeCmd;
        fakeCmd.header = 0x06000D00u; // Offensive Collision (13 args)
        fakeCmd.args = fakeArgs;
        extra::AttackEditorCore core;
        memset(&core, 0, sizeof(core));
        REQUIRE(extra::atkPatchFieldInt(core, &fakeCmd, 0x10u, 0u, extra::kFieldDamage, 25, false) == extra::kAtkOk);
        CHECK_EQ(1, static_cast<int>(extra::atkDirtyCount(core)));
        REQUIRE(extra::atkUndo(core));
        CHECK_EQ(0, static_cast<int>(extra::atkDirtyCount(core)));
        char diffBuf[256];
        int written = extra::atkFormatDiff(core, "Fox", NULL, NULL, diffBuf, sizeof(diffBuf));
        CHECK_EQ(0, written);
        CHECK_EQ('\0', diffBuf[0]);
    }

    // 4h. RLE codec + inter-slot delta RLE hostile bitstream & round-trip torture.
    {
        u32 rawBuf[128];
        u32 baseBuf[128];
        u32 anchorRle[160];
        u32 deltaRle[160];
        u32 decBuf[128 + 4];
        for (int i = 0; i < iters; i++)
        {
            u32 nWords = rng.u32Range(1u, 128u);
            for (u32 k = 0u; k < nWords; k++)
            {
                u32 pat = rng.next() % 5u;
                baseBuf[k] = (pat == 0u) ? 0u : (pat == 1u ? 0x11223344u : rng.next());
                rawBuf[k] = rng.coin(60u) ? baseBuf[k] : rng.next();
            }
            savestate::RleEncodeResult ar = savestate::encodeWordRleBounded(baseBuf, NULL, nWords, anchorRle, 160u);
            if (ar.complete && ar.outWords > 0u)
            {
                u32 cap = rng.u32Range(1u, 160u);
                savestate::RleEncodeResult dr = savestate::encodeWordDeltaAgainstRleBounded(
                    rawBuf, anchorRle, ar.outWords, savestate::kEncWordRle, nWords, deltaRle, cap);
                if (dr.complete)
                {
                    decBuf[nWords] = 0xDEADBEEFu;
                    u32 tile = rng.coin(30u) ? rng.u32Range(0u, 17u) : 4096u;
                    bool ok = savestate::decodeWordDeltaRleTiled(deltaRle, dr.outWords, anchorRle, ar.outWords,
                                                                 savestate::kEncWordRle, decBuf, nWords, tile);
                    CHECK(ok);
                    CHECK_EQ(0, memcmp(rawBuf, decBuf, nWords * sizeof(u32)));
                    CHECK_EQ(0xDEADBEEFu, decBuf[nWords]);
                }
            }

            // Hostile random delta/anchor streams MUST never crash or overflow decBuf.
            u32 hostileDelta[32];
            u32 hostileAnchor[32];
            rng.fillBytes(hostileDelta, sizeof(hostileDelta));
            rng.fillBytes(hostileAnchor, sizeof(hostileAnchor));
            decBuf[64] = 0xCAFEBABEu;
            (void)savestate::decodeWordDeltaRleTiled(hostileDelta, rng.u32Range(0u, 32u), hostileAnchor,
                                                     rng.u32Range(0u, 32u), static_cast<u8>(rng.u32Range(0u, 4u)),
                                                     decBuf, 64u, rng.u32Range(0u, 16u));
            CHECK_EQ(0xCAFEBABEu, decBuf[64]);
        }
    }

    // 4i. allocNetArray overflow check (count * sizeof(T) wraps u32 -> must return NULL, not small buffer).
    {
        u32* bad = extra::allocNetArray<u32>(0x40000001u);
        CHECK(bad == NULL);
    }
}

// =============================================================================
// 5. Storage .tmr Unchecksummed Trailing Bytes, Stale Area & Pre-Flight SD Torture
// =============================================================================
TEST(fuzz_godmode, storage_tmr_and_card_error_torture)
{
    host::card::reset();
    u8* block = host::fix::bootStorage();

    // 5a. Pre-flight SD hardware error paths (cardInserted == false / cardLocked == true).
    // Previously 100% unreachable dead code on host because file_io::codeIs() rejected x86!
    host::card::setPreflightInserted(false);
    CHECK(!storage::cardInserted());
    CHECK_EQ(static_cast<int>(storage::kNoCard), storage::writable());
    main::settings().general.ledgeHud = 1;
    storage::settingsMenuClosed();
    host::fix::pumpStorage(4);
    CHECK_EQ(0, host::card::fileCount());

    host::card::setPreflightInserted(true);
    host::card::setPreflightLocked(true);
    CHECK(storage::cardInserted());
    CHECK(storage::cardLocked());
    CHECK_EQ(static_cast<int>(storage::kLocked), storage::writable());
    storage::settingsMenuClosed();
    host::fix::pumpStorage(4);
    CHECK_EQ(0, host::card::fileCount());

    host::card::setPreflightLocked(false);
    CHECK_EQ(static_cast<int>(storage::kOk), storage::writable());

    // 5b. Build a valid minimal v2 .tmr with 0 areas and 0 slots (checksummed over fh->size),
    // append 64 unchecksummed trailing bytes beyond fh->size, and verify:
    //  - trailing bytes beyond fh->size are NOT trusted / parsed
    //  - omitted kRecordingAreas reset cleanly (stale recording.loop == 1 MUST NOT persist!)
    //  - cpu.percent (777) intentionally stays preserved across recording imports
    main::Settings& s = main::settings();
    s.cpu.percent = 777u;
    s.cpu.options.tdi = cpu::kTdiOutwards;
    s.recording.loop = 1u;

    u8 buf[384];
    memset(buf, 0, sizeof(buf));
    storage::FileHeader* fh = reinterpret_cast<storage::FileHeader*>(buf);
    fh->magic = storage::kRecordingMagic;
    fh->format = storage::kRecordingFormatV2;
    fh->headerSize = sizeof(storage::FileHeader);
    u32 placeOff = sizeof(storage::FileHeader) + sizeof(storage::RecordingInfo) + sizeof(storage::RecordingHead);
    fh->size = placeOff + 2u * sizeof(storage::Placement);
    storage::RecordingHead* rh = reinterpret_cast<storage::RecordingHead*>(
        buf + sizeof(storage::FileHeader) + sizeof(storage::RecordingInfo));
    rh->areaCount = 0u;
    rh->slotCount = 0u;
    rh->placements = placeOff;
    storage::Placement* pl = reinterpret_cast<storage::Placement*>(buf + placeOff);
    pl[0].lr = 1.0f;
    pl[1].lr = -1.0f;
    fh->checksum = storage::checksum(buf + storage::kChecksumFrom, fh->size - storage::kChecksumFrom);

    // Append unchecksummed trailing garbage beyond fh->size.
    memset(buf + fh->size, 0xCC, 64u);
    u32 totalOnCard = fh->size + 64u;
    host::card::put("rec/trailing.tmr", buf, totalOnCard);

    storage::Handoff* h = storage::blockHandoff(block);
    REQUIRE(h != NULL);
    h->magic = storage::kHandoffMagic;
    h->size = totalOnCard;
    snprintf(h->name, sizeof(h->name), "rec/trailing.tmr");

    storage::noticeClear();
    storage::recordingDetach();
    storage::recordingAttach(block);
    for (int step = 0; step < 16; step++)
    {
        storage::recordingUpdate();
    }
    // Import MUST succeed cleanly without trusting trailing bytes, resetting omitted
    // recording areas (recording.loop back to 0) while preserving cpu.percent (777).
    CHECK_EQ(777, static_cast<int>(s.cpu.percent));
    CHECK_EQ(0, static_cast<int>(s.recording.loop));
    CHECK_EQ(0, static_cast<int>(s.cpu.options.tdi));

    storage::recordingDetach();
    storage::detach();
    record::storageFree();
    host::card::reset();
}

// =============================================================================
// 6. 8-Port Controller + Replay Takeover + Curated Isolation Deep FSM Torture
// =============================================================================
TEST(fuzz_godmode, curated_isolation_replay_and_8port_fsm)
{
    const int iters = envFuzzIters(120);
    Rng rng(envFuzzSeed(0x606u));

    main::loadSettings(host::fakes::block());
    main::resetSettings();
    main::Settings live = main::settings();

    extra::CuratedIsolationState iso;
    extra::curatedIsolationReset(iso);
    game::ReplayTakeoverCore rep;
    game::replayCoreReset(rep, true);

    for (int i = 0; i < iters; i++)
    {
        // Interleave curated isolation enter/update/project/exit randomly.
        u32 op = rng.next() % 5u;
        if (op == 0u)
        {
            u32 flags = rng.next() & 0xFFu;
            extra::curatedIsolationEnter(iso, live, flags);
            CHECK_EQ(1, static_cast<int>(iso.active));
            CHECK_EQ(1, static_cast<int>(live.general.moveStaling));
            CHECK_EQ(0, static_cast<int>(live.general.playerPercent));
        }
        else if (op == 1u)
        {
            u32 flags = rng.next() & 0xFFu;
            extra::curatedIsolationUpdateAllow(iso, live, flags);
        }
        else if (op == 2u)
        {
            main::Settings proj = live;
            extra::curatedIsolationProjectSavedView(iso, proj);
            if (iso.active)
            {
                CHECK_EQ(iso.homeSnapshot.general.playerPercent, proj.general.playerPercent);
                CHECK_EQ(live.osd.menuAccent, proj.osd.menuAccent);
            }
        }
        else if (op == 3u)
        {
            extra::curatedIsolationExit(iso, live);
            CHECK_EQ(0, static_cast<int>(iso.active));
        }
        else
        {
            live.osd.menuAccent = static_cast<u8>(rng.u32Range(0u, main::kMenuAccentCount - 1u));
            live.display.hitboxes = static_cast<u8>(rng.u32Range(0u, 3u));
            live.general.gameSpeed = static_cast<u8>(rng.u32Range(0u, 4u));
            live.stageOptions.hazards = static_cast<u8>(rng.u32Range(0u, 2u));
        }

        // Simultaneously hammer 8-port 32-bit pads + all controller types + Replay Takeover core.
        u32 btns[game::kReplayMaxPorts];
        bool conn[game::kReplayMaxPorts];
        for (int p = 0; p < game::kReplayMaxPorts; p++)
        {
            btns[p] = rng.next();
            conn[p] = rng.coin(70u);
            const game::PadMap& pm = game::padMap(rng.u32Range(0u, 6u));
            bool reopen = game::reopenPressed(pm, btns[p], rng.next());
            if ((btns[p] & game::kPadDDown) != 0u)
            {
                CHECK(!reopen);
            }
        }

        u32 rop = rng.next() % 4u;
        if (rop == 0u)
        {
            int tp = rng.intRange(-2, 6);
            int lp = rng.intRange(-2, 10);
            int fc = rng.intRange(0, 6);
            game::ReplayOpponentMode om = static_cast<game::ReplayOpponentMode>(rng.u32Range(0u, 5u));
            bool ok = game::replayCoreActivate(rep, tp, lp, om, rng.next(), fc);
            if (tp < 0 || tp >= game::kReplayMaxPlayers || lp < 0 || lp >= game::kReplayMaxPorts)
            {
                CHECK(!ok);
            }
        }
        else if (rop == 1u)
        {
            game::replayCoreReset(rep, rng.coin(80u));
        }
        else if (rop == 2u)
        {
            int target = -1;
            int port = -1;
            if (game::replayCheckTriggerChord(rep, btns, conn, target, port))
            {
                CHECK(target == 0 || target == 1);
                CHECK(port >= 0 && port < game::kReplayMaxPorts);
                CHECK(conn[port]);
            }
        }
        else
        {
            u8 p2port[game::kReplayMaxPlayers];
            s32 port2p[game::kReplayMaxPorts];
            int tp = rng.intRange(-1, 5);
            int lp = rng.intRange(-1, 9);
            game::replayComputePadMap(tp, lp, p2port, port2p);
            int validMapped = 0;
            for (int p = 0; p < game::kReplayMaxPlayers; p++)
            {
                if (p2port[p] != 0xFFu)
                {
                    CHECK(p2port[p] < game::kReplayMaxPorts);
                    validMapped++;
                }
            }
            CHECK(validMapped <= 1);
        }
    }
    extra::curatedIsolationExit(iso, live);
    game::replayCoreReset(rep, false);
}

// =============================================================================
// 7. Theme INI Parser, Item Training Core, Stage DI Physics, and Fighter Tech
// =============================================================================
TEST(fuzz_godmode, theme_ini_parser_torture)
{
    const int iters = envFuzzIters(160);
    Rng rng(envFuzzSeed(0x707u));

    // Boundary / NULL / empty / oversize probes.
    extra::ThemeIniResult res;
    CHECK(!extra::themeIniParse(NULL, 0u, res));
    CHECK(!extra::themeIniParse("", 0u, res));
    CHECK(!extra::themeIniParse("# comment only\n[theme]\nname = Test\n", 36u, res));
    CHECK(extra::themeIniParse("name = SuperLongThemeNameExceedingTwentyFourBytes\naccent = #12AB34 ; ok\n", 71u, res));
    CHECK_EQ(1u, res.keysApplied);
    CHECK(res.name[extra::kThemeNameMax - 1] == '\0');

    static const char* const kKeys[] = {
        "name", "accent", "accent_top", "accent_bot", "accent_sheen", "accent_edge",
        "bevel_light", "header_top", "rail_bot", "base_top", "desc_text", "unknown_key"
    };
    char buf[512];
    for (int i = 0; i < iters; i++)
    {
        u32 len = rng.u32Range(0u, sizeof(buf));
        if (rng.coin(50u))
        {
            for (u32 j = 0u; j < len; j++)
            {
                buf[j] = static_cast<char>(rng.next() & 0xFFu);
            }
        }
        else
        {
            u32 pos = 0u;
            while (pos + 40u < len)
            {
                const char* key = kKeys[rng.u32Range(0u, 11u)];
                int n = snprintf(buf + pos, sizeof(buf) - pos, "%s = #%06X%s\n", key,
                                 rng.next() & 0xFFFFFFu, rng.coin(30u) ? " ; c" : "");
                if (n <= 0)
                {
                    break;
                }
                pos += static_cast<u32>(n);
            }
            len = pos;
        }
        extra::ThemeIniResult out;
        bool ok = extra::themeIniParse(buf, len, out);
        CHECK(out.name[extra::kThemeNameMax - 1] == '\0');
        CHECK(ok == (out.keysApplied > 0u));
    }
}

TEST(fuzz_godmode, item_training_core_fsm_torture)
{
    const int iters = envFuzzIters(100);
    Rng rng(envFuzzSeed(0x808u));

    for (int trial = 0; trial < iters; trial++)
    {
        extra::ItemTrainingCoreState st;
        extra::itemTrainingCoreReset(st);
        s32 frame = rng.coin(20u) ? (INT_MAX - 10) : rng.intRange(-5, 100);
        for (int step = 0; step < 32; step++)
        {
            extra::ItemTrainingFrameInput in;
            memset(&in, 0, sizeof(in));
            in.frame = frame;
            frame = (frame < INT_MAX - 8) ? (frame + rng.intRange(0, 4)) : 0;
            in.active = rng.coin(85u) ? 1u : 0u;
            in.focus = static_cast<u8>(rng.u32Range(0u, 8u));
            in.itemChoice = static_cast<u8>(rng.u32Range(0u, 15u));
            in.refillMode = static_cast<u8>(rng.u32Range(0u, 4u));
            in.p1Slot = static_cast<s8>(rng.intRange(0, 3));
            in.p1FtKind = static_cast<s16>(rng.intRange(-2, 60));
            in.p1Status = static_cast<s16>(rng.intRange(0, 320));
            in.p1Hitstun = static_cast<s16>(rng.intRange(-1, 30));
            in.p1Airborne = rng.coin(50u) ? 1u : 0u;
            in.p1OutOfPlay = rng.coin(10u) ? 1u : 0u;
            in.p1HoldingItem = rng.coin(50u) ? 1u : 0u;
            in.p1HeldKind = static_cast<s16>(rng.intRange(-1, 0x60));
            in.p1LaBasic81 = rng.intRange(-2, 8);
            in.p1EventCount = static_cast<u8>(rng.u32Range(0u, 12u));
            for (int e = 0; e < extra::kFaMaxEvents; e++)
            {
                in.p1Events[e].status = static_cast<s16>(rng.intRange(0, 320));
                in.p1Events[e].prev = static_cast<s16>(rng.intRange(0, 320));
            }
            in.trackedItemAlive = rng.coin(50u) ? 1u : 0u;
            in.itemOnPlatform = rng.coin(40u) ? 1u : 0u;
            in.itemStatus = static_cast<s8>(rng.intRange(-1, 8));
            in.manualRefillRequested = rng.coin(20u) ? 1u : 0u;
            in.spawnedThisFrame = rng.coin(20u) ? 1u : 0u;
            in.opponentCount = static_cast<u8>(rng.u32Range(0u, 6u));
            for (int o = 0; o < extra::kItemMaxOpponents; o++)
            {
                in.opponents[o].slot = static_cast<s8>(o + 1);
                in.opponents[o].status = static_cast<s16>(rng.intRange(0, 320));
                in.opponents[o].hitstun = static_cast<s16>(rng.intRange(0, 40));
                in.opponents[o].airborne = rng.coin(50u) ? 1u : 0u;
                in.opponents[o].actionable = rng.coin(50u) ? 1u : 0u;
                in.opponents[o].outOfPlay = rng.coin(15u) ? 1u : 0u;
                in.opponents[o].hitReceived = rng.coin(30u) ? 1u : 0u;
                in.opponents[o].shieldReceived = rng.coin(15u) ? 1u : 0u;
                in.opponents[o].hitByItem = rng.coin(30u) ? 1u : 0u;
            }
            extra::ItemSpawnAction act;
            extra::itemTrainingCoreStep(st, in, act);
            CHECK(st.hud.focus < extra::kItemFocusCount);
            CHECK(st.hud.itemChoice < extra::kItemChoiceCount);
            CHECK(st.hud.refillMode < extra::kRefillModeCount);
            CHECK(st.hud.refillCountdown <= extra::kItemAutoRefillDelayFrames);
        }
    }
}

TEST(fuzz_godmode, di_stage_physics_core_torture)
{
    const int iters = envFuzzIters(150);
    Rng rng(envFuzzSeed(0x909u));

    for (int i = 0; i < iters; i++)
    {
        float a = rng.hostileFloat();
        float b = rng.hostileFloat();
        float c = rng.hostileFloat();
        float d = rng.hostileFloat();

        float nx = a, ny = b;
        float nlen = extra::diStageNormalize2(nx, ny);
        CHECK(isFiniteFloat(nlen) && isFiniteFloat(nx) && isFiniteFloat(ny));

        float sn = 0.0f, cs = 0.0f;
        extra::diStageSinCos(a, sn, cs);
        CHECK(isFiniteFloat(sn) && isFiniteFloat(cs));
        CHECK(sn >= -1.05f && sn <= 1.05f);
        CHECK(cs >= -1.05f && cs <= 1.05f);

        extra::DiWhispyWind w;
        extra::initDiWhispyWind(w, static_cast<u8>(rng.u32Range(0u, 8u)), rng.coin(20u));
        w.originX = a;
        w.originY = b;
        w.maxSpeedX = c;
        w.decay = d;
        float wx = rng.hostileFloat();
        extra::diStepWhispyWindX(w, rng.hostileFloat(), rng.hostileFloat(), wx);
        CHECK(isFiniteFloat(wx));

        extra::DiMovingPlat plat = extra::makeSmashvillePlat(rng.coin(50u), a, rng.coin(20u));
        extra::DiPlatHit hit;
        if (extra::intersectSweptMovingPlat(plat, a, b, c, d, rng.hostileFloat(), rng.hostileFloat(), hit))
        {
            CHECK(isFiniteFloat(hit.u) && isFiniteFloat(hit.x) && isFiniteFloat(hit.y));
            CHECK(hit.u >= 0.0f && hit.u <= 1.0f);
        }

        extra::DiBounceChain chain;
        extra::initDiBounceChain(chain, rng.intRange(-2, 12));
        float vx = a, vy = b, g = c;
        extra::DiBounceStep bstep;
        for (int k = 0; k < 10; k++)
        {
            extra::diStepMultiBounce(chain, vx, vy, g, d, rng.hostileFloat(), rng.coin(50u),
                                     rng.hostileFloat(), rng.hostileFloat(),
                                     rng.hostileFloat(), rng.hostileFloat(), rng.hostileFloat(), bstep);
            CHECK(chain.count <= extra::kDiExtHardMaxBounces);
            if (bstep.bounced)
            {
                CHECK(isFiniteFloat(bstep.vx) && isFiniteFloat(bstep.vy));
                CHECK(isFiniteFloat(bstep.nx) && isFiniteFloat(bstep.ny));
            }
        }
    }
}

TEST(fuzz_godmode, fighter_tech_eval_and_roster_oob_torture)
{
    const int iters = envFuzzIters(140);
    Rng rng(envFuzzSeed(0xA0Au));

    // Explicitly torture out-of-range ftKinds (negative and 50..255).
    extra::FighterTechEvalState st;
    extra::fighterTechEvalReset(st);
    for (int ft = -10; ft <= 255; ft++)
    {
        extra::FighterTechEvalInput in;
        memset(&in, 0, sizeof(in));
        in.frame = ft + 100;
        in.ftKind = ft;
        in.status = game::kStatusSpecialLw;
        in.x = makeNaN();
        in.y = makeInf(false);
        in.vx = makeInf(true);
        extra::FighterTechEvent ev = extra::fighterTechEvalStep(st, in);
        if (ft < 0 || ft >= 50)
        {
            CHECK(!ev.fired);
        }
        const extra::FighterTechDef* def = NULL;
        u32 tid = extra::findFighterTechDef(ft, def);
        if (ft < 0 || ft >= 50)
        {
            CHECK_EQ(0u, tid);
            CHECK(def == NULL);
        }
    }

    // Randomized multi-frame fighter tech eval across all valid + hostile ftKinds.
    for (int trial = 0; trial < iters; trial++)
    {
        extra::fighterTechEvalReset(st);
        int ft = rng.coin(75u) ? rng.intRange(0, 49) : rng.intRange(50, 255);
        for (int step = 0; step < 24; step++)
        {
            extra::FighterTechEvalInput in;
            memset(&in, 0, sizeof(in));
            in.frame = step;
            in.ftKind = ft;
            in.status = static_cast<s16>(rng.intRange(0, 320));
            in.motionKind = static_cast<s16>(rng.intRange(0, 256));
            in.hitlag = static_cast<s16>(rng.intRange(0, 20));
            in.hitstun = static_cast<s16>(rng.intRange(0, 10));
            in.airborne = rng.coin(50u) ? 1u : 0u;
            in.actionable = rng.coin(50u) ? 1u : 0u;
            in.outOfPlay = rng.coin(10u) ? 1u : 0u;
            in.hitDealt = rng.coin(30u) ? 1u : 0u;
            in.hitSweetspot = rng.coin(20u) ? 1u : 0u;
            in.guardDamage = rng.coin(20u) ? 1u : 0u;
            in.workBit = rng.coin(50u) ? 1u : 0u;
            in.workInt = rng.intRange(-4, 16);
            in.workFloat = rng.hostileFloat();
            in.x = rng.hostileFloat();
            in.y = rng.hostileFloat();
            in.vx = rng.hostileFloat();
            in.vy = rng.hostileFloat();
            in.lr = rng.coin(50u) ? 1.0f : -1.0f;
            in.stickX = rng.hostileFloat();
            in.stickY = rng.hostileFloat();
            in.hitDamage = rng.hostileFloat();
            in.eventCount = static_cast<u8>(rng.u32Range(0u, 12u));
            for (int e = 0; e < extra::kFtTechMaxEvents; e++)
            {
                in.events[e].status = static_cast<s16>(rng.intRange(0, 320));
                in.events[e].prev = static_cast<s16>(rng.intRange(0, 320));
                in.events[e].motionKind = static_cast<s16>(rng.intRange(0, 256));
            }
            extra::FighterTechEvent ev = extra::fighterTechEvalStep(st, in);
            if (ev.fired)
            {
                CHECK(ev.grade <= extra::kFtTechGradeEmerald);
                CHECK(ev.title[extra::kFtTechTextLen - 1] == '\0');
                CHECK(ev.detail[extra::kFtTechTextLen - 1] == '\0');
            }
        }
    }
}

TEST(fuzz_godmode, replay_recording_shield_and_controls_fsm_torture)
{
    const int iters = envFuzzIters(160);
    Rng rng(envFuzzSeed(0xB0Bu));

    // 1. Controls Frame Advance / Step Back & Recording Cancel-on-Input bijections + sanitizeSettings.
    for (int adv = 0; adv < 256; adv++)
    {
        for (int dec = 0; dec < 8; dec++)
        {
            main::Settings s;
            memset(&s, 0, sizeof(s));
            s.controls.advanceButton = static_cast<u8>(adv);
            s.controls.decrementButton = static_cast<u8>(dec);
            s.recording.takeover = static_cast<u8>(adv);
            main::sanitizeSettings(s);
            CHECK(s.controls.advanceButton < main::kAdvanceButtonCount);
            CHECK(s.controls.decrementButton < main::kDecrementButtonCount);
            CHECK(s.recording.takeover <= 2u);
            u8 uiAdv = main::advanceButtonStoredToUi(s.controls.advanceButton);
            CHECK(uiAdv < main::kAdvanceButtonCount);
            CHECK_EQ(s.controls.advanceButton, main::advanceButtonUiToStored(uiAdv));
            u8 uiDec = main::decrementButtonStoredToUi(s.controls.decrementButton);
            CHECK(uiDec < main::kDecrementButtonCount);
            CHECK_EQ(s.controls.decrementButton, main::decrementButtonUiToStored(uiDec));
            // Same physical button on Frame Advance & Step Back must always be flagged as conflict.
            bool conflict = main::frameAdvRewindConflict(s.controls.advanceButton, s.controls.decrementButton);
            CHECK_EQ(s.controls.decrementButton != main::kDecrementNone && uiDec == uiAdv + 1u, conflict);
        }
    }

    // 2. RecordingPhase FSM exhaustive-style randomized invariants.
    for (int i = 0; i < iters * 4; i++)
    {
        record::PhaseSnapshot snap;
        snap.active = rng.coin(80u);
        snap.positionsSaved = rng.coin(70u);
        snap.detached = rng.coin(40u);
        snap.holding = rng.coin(30u);
        snap.recArmed = rng.coin(35u);
        snap.rawHmnMode = rng.intRange(0, 4);
        snap.rawCpuMode = rng.intRange(0, 4);
        snap.effHmnMode = rng.intRange(0, 4);
        snap.effCpuMode = rng.intRange(0, 4);
        snap.hmnCancelled = rng.coin(50u);
        snap.hmnTakenOver = rng.coin(50u);
        snap.cpuCancelled = rng.coin(50u);
        snap.cpuTakenOver = rng.coin(50u);
        record::RecordingPhase ph = record::deriveRecordingPhase(snap);
        CHECK(ph >= record::kRecPhaseIdle && ph <= record::kRecPhaseDetached);
        if (!snap.active)
        {
            CHECK_EQ(static_cast<int>(record::kRecPhaseIdle), static_cast<int>(ph));
            CHECK(!record::phaseShowsSeekbar(ph));
        }
        if (ph == record::kRecPhaseIdle || ph == record::kRecPhaseDetached)
        {
            CHECK(!record::phaseShowsSeekbar(ph));
            CHECK_EQ(static_cast<int>(record::kStopNone), static_cast<int>(record::deriveStopEscapeKind(ph)));
        }
        record::DpadLoadRoute rt = record::routeDpadLoad(snap.active, snap.positionsSaved,
                                                         snap.effHmnMode != 0 || snap.effCpuMode != 0,
                                                         rng.coin(50u), true, rng.coin(50u));
        if (snap.active && snap.positionsSaved && (snap.effHmnMode != 0 || snap.effCpuMode != 0))
        {
            CHECK_EQ(static_cast<int>(record::kDpadLoadSkip), static_cast<int>(rt));
        }
    }

    // 3. ReplayTakeoverCore multi-frame sparse-port, chord, desync, and marker-jump torture.
    for (int trial = 0; trial < iters; trial++)
    {
        game::ReplayTakeoverCore core;
        game::ReplaySourceKind src = static_cast<game::ReplaySourceKind>(1 + (trial % 3));
        game::replayCoreReset(core, true, src);
        u8 mask = static_cast<u8>(1u + (rng.next() % 15u));
        int fc = 0;
        for (int p = 0; p < 4; p++)
        {
            if ((mask & (1u << p)) != 0u) fc++;
        }
        core.armedPlayer = game::replayFirstOccupiedPort(mask, fc);
        for (int step = 0; step < 32; step++)
        {
            u32 btns[game::kReplayMaxPorts];
            bool conn[game::kReplayMaxPorts];
            for (int p = 0; p < game::kReplayMaxPorts; p++)
            {
                conn[p] = rng.coin(40u);
                btns[p] = conn[p] ? (rng.next() & 0x0FFFu) : 0u;
            }
            int target = 0, port = 0;
            game::ReplayAction act = game::replayPollChords(core, btns, conn, fc, target, port, NULL, mask);
            if (act == game::kReplayActCyclePort)
            {
                core.armedPlayer = game::replayStepOccupiedPort(core.armedPlayer, mask, target < 0 ? -1 : 1, fc);
                CHECK((mask & (1u << core.armedPlayer)) != 0u);
            }
            else if (act == game::kReplayActTakeover)
            {
                CHECK(target >= 0 && target < 4);
                CHECK((mask & (1u << target)) != 0u);
                if (fc >= 2)
                {
                    (void)game::replayCoreActivate(core, target, port,
                                                   static_cast<game::ReplayOpponentMode>(core.opponentMode),
                                                   static_cast<u32>(step * 15), fc);
                }
            }
            else if (act == game::kReplayActBookmark)
            {
                game::replayRecordMarker(core.markers, static_cast<u32>(step * 20), game::kReplayMarkBookmark,
                                         core.armedPlayer);
            }
            else if (act == game::kReplayActJumpPrevMarker || act == game::kReplayActJumpNextMarker)
            {
                u32 dest = 0u;
                (void)game::replayPlanMarkerJump(core.markers, static_cast<u32>(step * 20),
                                                 act == game::kReplayActJumpNextMarker ? 1 : -1, dest);
            }
            else if (act == game::kReplayActReturnToWatch)
            {
                (void)game::replayCoreReturnToWatch(core, static_cast<u32>(step * 10));
            }
            if (rng.coin(10u))
            {
                game::replayDesyncTrigger(core, static_cast<u32>(step * 10));
            }
            if (core.modal.desyncOpen != 0u)
            {
                (void)game::replayDesyncStep(core, rng.coin(30u), rng.coin(30u), rng.coin(20u), rng.coin(20u),
                                             rng.coin(40u), rng.coin(20u));
                CHECK(core.modal.desyncCursor <= 1u);
            }
            game::replayTickVisualTimers(core);
            game::replayTickNotice(core);
            CHECK(core.armedPlayer < game::kReplayMaxPlayers);
            CHECK(core.targetPlayer < game::kReplayMaxPlayers);
            CHECK(core.markers.count <= game::kReplayMaxMarkers);
            CHECK(core.fastForwardMult == 1u || core.fastForwardMult == 2u || core.fastForwardMult == 4u
                  || core.fastForwardMult == 8u);
        }
    }

    // 4. Shield Pressure Offense & Defense FSM torture with hostile inputs.
    for (int trial = 0; trial < iters / 2; trial++)
    {
        extra::ScenarioState st;
        memset(&st, 0, sizeof(st));
        extra::ScenarioConfig cfg;
        memset(&cfg, 0, sizeof(cfg));
        cfg.preset = extra::kScenarioShieldPressure;
        cfg.side = static_cast<u8>(rng.u32Range(0u, 3u));
        cfg.variance = static_cast<u8>(rng.u32Range(0u, 3u));
        cfg.shieldRole = static_cast<u8>(trial & 1); // Offense vs Defense
        cfg.oosAction = static_cast<u8>(rng.u32Range(0u, 11u));
        cfg.shieldDefAttack = static_cast<u8>(rng.u32Range(0u, 10u));
        cfg.shieldDefRandomDelay = rng.coin(50u) ? 1u : 0u;
        cfg.autoReset = 1u;
        main::Settings s;
        memset(&s, 0, sizeof(s));
        main::sanitizeSettings(s);
        extra::StageGeometry g;
        memset(&g, 0, sizeof(g));
        g.floor.valid = 1;
        g.floor.leftX = -68.0f;
        g.floor.rightX = 68.0f;
        g.floor.centerY = 0.0f;
        for (int step = 0; step < 32; step++)
        {
            extra::ScenarioStepInput in;
            memset(&in, 0, sizeof(in));
            in.geom = g;
            in.hmnX = rng.coin(15u) ? rng.hostileFloat() : rng.floatRange(-60.0f, 60.0f);
            in.hmnY = rng.coin(15u) ? rng.hostileFloat() : rng.floatRange(0.0f, 30.0f);
            in.hmnStatus = rng.intRange(0, 120);
            in.hmnShieldStun = rng.intRange(0, 20);
            in.hmnHitlag = rng.intRange(0, 10);
            in.hmnAir = rng.coin(30u);
            in.hmnActionable = rng.coin(50u);
            in.hmnAttackActive = rng.coin(25u);
            in.cpuX = rng.coin(15u) ? rng.hostileFloat() : -in.hmnX;
            in.cpuY = in.hmnY;
            in.cpuLr = rng.coin(50u) ? 1.0f : -1.0f;
            in.cpuStatus = rng.intRange(0, 120);
            in.cpuShieldStun = rng.intRange(0, 20);
            in.cpuHitstun = rng.intRange(0, 20);
            in.cpuAir = rng.coin(30u);
            in.cpuActionable = rng.coin(50u);
            in.lastAdvValue = static_cast<s16>(rng.intRange(-20, 20));
            in.lastAdvShield = rng.coin(50u) ? 1u : 0u;
            in.lastAdvFrame = 100 + step;
            extra::ScenarioStepAction act;
            extra::stepScenario(st, cfg, in, s, act);
            CHECK_EQ(static_cast<u8>(extra::kScenarioShieldPressure), st.activePreset);
            extra::ScenarioHudPlate plate;
            memset(&plate, 0, sizeof(plate));
            if (extra::formatScenarioStatPlate(st, cfg, plate))
            {
                CHECK(plate.count >= 0 && plate.count <= 3);
            }
        }
    }
}
