// Property-based tests turning historical CPU AI, reversal, SHFFL, shield timing,
// TDI/pre-tech, recording start-state, port mapping, and 44-fighter PPlusAI
// recovery bugs (B11-B22, B28) into randomized & exhaustive invariants.
#define TM_CPU_BRAIN_PURE_ONLY
#include <math.h>
#include <string.h>

#include "extra/pplus_recovery_core.h"
#include "extra/reversal_slots_core.h"
#include "host/fakes.h"
#include "host/prop.h"
#include "host/test.h"
#include "main/cpu/actions.h"
#include "main/cpu/brain.h"
#include "main/cpu/di_logic.h"
#include "main/cpu/lab_data.h"
#include "main/cpu/shffl_core.h"
#include "main/cpu/shield_timing_logic.h"
#include "main/cpu/tech_logic.h"
#include "main/game/fighters.h"
#include "main/game/status_ids.h"
#include "main/record/start_input.h"
#include "main/record/start_state.h"
#include "main/settings.h"

using namespace tm;
using host::prop::isFiniteFloat;
using host::prop::makeInf;
using host::prop::makeNaN;
using host::prop::Rng;

// B11-B16, B32: Pure CPU brain predicates, wall-tech spoof, savestate frame
// rebasing, action state reset, Start Paused, LiteStartState, and port mapping.
TEST(prop_cpu, brain_predicates_shield_walltech_rebase_reset)
{
    Rng rng(0xC90B0001u);

    // 1. shieldHitRefreshed (B13): exact biconditional across status/hitlag/shieldstun grid.
    static const int kStatuses[] = {
        game::kStatusWait, game::kStatusGuardOn, game::kStatusGuard,
        game::kStatusGuardDamage, game::kStatusAttack, game::kStatusDamage
    };
    for (u32 s = 0; s < 6; s++)
    {
        for (u32 ps = 0; ps < 6; ps++)
        {
            for (int i = 0; i < 40; i++)
            {
                int hl = rng.intRange(0, 12);
                int phl = rng.intRange(0, 12);
                int ss = rng.intRange(0, 15);
                int pss = rng.intRange(0, 15);
                bool reentry = rng.coin(35u);
                bool expected = (kStatuses[s] == game::kStatusGuardDamage)
                                && (reentry || kStatuses[ps] != game::kStatusGuardDamage || hl > phl || ss > pss);
                CHECK_EQ(expected, cpu::shieldHitRefreshed(kStatuses[s], hl, phl, ss, pss, kStatuses[ps], reentry));
            }
        }
    }

    // 2. canSpoofWallTech (B14): exhaustive flags + edge-biased techChance and techFrom.
    static const u8 kTechChances[][4] = {
        {0, 0, 0, 0}, {0, 0, 0, 1}, {0, 0, 0, 100}, {1, 0, 0, 99},
        {25, 25, 25, 25}, {100, 0, 0, 0}, {0, 50, 50, 0}
    };
    for (int trial = 0; trial < 800; trial++)
    {
        bool onCliff = rng.coin(30u);
        bool hasFloor = rng.coin(30u);
        cpu::CpuOptions c;
        memset(&c, 0, sizeof(c));
        c.tech = static_cast<u8>(rng.u32Range(0u, 5u));
        c.techTrap = static_cast<u8>(rng.u32Range(0u, 2u));
        if (rng.coin(60u))
        {
            u32 ci = rng.next() % 7u;
            memcpy(c.techChance, kTechChances[ci], 4);
        }
        else
        {
            for (int k = 0; k < 4; k++)
            {
                c.techChance[k] = static_cast<u8>(rng.u32Range(0u, 100u));
            }
        }
        s32 techFrom = rng.coin(20u) ? -1000 : rng.intRange(0, 5000);
        s32 now = techFrom == -1000 ? rng.intRange(0, 5000) : techFrom + rng.intRange(-20, 20);

        bool allMiss = (c.tech == cpu::kTechRandom) && ((c.techChance[0] | c.techChance[1] | c.techChance[2]) == 0)
                       && (c.techChance[3] > 0);
        bool expected = !onCliff && !hasFloor && c.tech != cpu::kTechNone && c.techTrap == cpu::kTrapOff && !allMiss
                        && now >= techFrom;
        CHECK_EQ(expected, cpu::canSpoofWallTech(onCliff, hasFloor, c, now, techFrom));
    }

    // 3. Savestate frame rebasing (B15): preserves relative age for t>=0, leaves sentinels <0 untouched.
    for (int trial = 0; trial < 500; trial++)
    {
        s32 saveF = rng.intRange(0, 100000);
        s32 loadF = rng.intRange(0, 100000);
        bool owedS = rng.coin(50u), pendS = rng.coin(50u);
        bool owedL = rng.coin(50u), pendL = rng.coin(50u);
        s32 nextSave = cpu::nextTrackerStep(saveF, owedS, pendS);
        s32 nextLoad = cpu::nextTrackerStep(loadF, owedL, pendL);
        s32 delta = nextLoad - nextSave;

        static const s32 kSentinels[] = {-1000, -1};
        for (int k = 0; k < 2; k++)
        {
            s32 s = kSentinels[k];
            cpu::rebaseFrame(s, delta);
            CHECK_EQ(kSentinels[k], s);
        }

        s32 t = rng.intRange(0, 100000);
        s32 ageBefore = nextSave - t;
        cpu::rebaseFrame(t, delta);
        CHECK_EQ(ageBefore, nextLoad - t);

        u8 cueState = static_cast<u8>(rng.u32Range(0u, 3u));
        s32 cf = rng.coin(25u) ? -1 : rng.intRange(0, 50000);
        s32 cs = rng.coin(25u) ? -1000 : rng.intRange(0, 50000);
        s32 origCf = cf, origCs = cs;
        cpu::rebaseCueFrames(cueState, cf, cs, delta);
        if (cueState == cpu::kCueNone)
        {
            CHECK_EQ(origCf, cf);
            CHECK_EQ(origCs, cs);
        }
        else
        {
            CHECK_EQ(origCf >= 0 ? origCf + delta : origCf, cf);
            if (cueState >= cpu::kCueRunning)
            {
                CHECK_EQ(origCs >= 0 ? origCs + delta : origCs, cs);
            }
            else
            {
                CHECK_EQ(origCs, cs);
            }
        }
    }

    // 4. resetActionState (B16): always clears shieldKind and powershield.
    for (int trial = 0; trial < 200; trial++)
    {
        int st = rng.intRange(0, 10);
        bool sh = rng.coin(50u);
        int ps = rng.intRange(-10, 500);
        int nextSt = rng.intRange(0, 10);
        cpu::resetActionState(st, sh, ps, nextSt);
        CHECK_EQ(nextSt, st);
        CHECK(!sh);
        CHECK_EQ(0, ps);
    }

    // 5. Start Paused exhaustive 16-state truth table + neutrality boundaries (B11).
    for (int bits = 0; bits < 16; bits++)
    {
        bool holding = (bits & 1) != 0;
        bool enabled = (bits & 2) != 0;
        bool live = (bits & 4) != 0;
        bool busy = (bits & 8) != 0;
        bool rel = false;
        bool hold = record::shouldHoldStartPaused(holding, enabled, live, busy, rel);
        CHECK_EQ(holding && enabled && !live && !busy, hold);
        CHECK_EQ(holding && (live || !enabled), rel);
    }
    for (int trial = 0; trial < 200; trial++)
    {
        record::Input in;
        memset(&in, 0, sizeof(in));
        in.buttons = rng.coin(30u) ? static_cast<u32>(cpu::button::kFlickJump) : (rng.next() & 0xFFFFu);
        in.x = rng.floatRange(-0.25f, 0.25f);
        in.y = rng.floatRange(-0.25f, 0.25f);
        in.l = rng.floatRange(0.0f, 0.35f);
        in.r = rng.floatRange(0.0f, 0.35f);
        bool nonFlickBtn = (in.buttons & ~static_cast<u32>(cpu::button::kFlickJump)) != 0u;
        bool stickActive = fabsf(in.x) >= record::kNeutralStickThreshold
                           || fabsf(in.y) >= record::kNeutralStickThreshold;
        bool trigActive = in.l >= record::kNeutralTriggerThreshold || in.r >= record::kNeutralTriggerThreshold;
        CHECK_EQ(!nonFlickBtn && !stickActive && !trigActive, record::isNeutralInput(in));
    }

    // 6. LiteStartState exhaustive (B12) and resolveFighterPort exhaustive (B32).
    for (int sa = 0; sa < 2; sa++)
    {
        for (int ok = 0; ok < 2; ok++)
        {
            for (s32 j = -5; j <= 10; j++)
            {
                int outSt = 0;
                u32 outCor = 0u;
                s32 outJ = 0;
                record::resolveLiteRestore(sa != 0, ok != 0, j, outSt, outCor, outJ);
                bool air = (sa != 0) || (ok == 0);
                CHECK_EQ(air ? static_cast<int>(game::kStatusFall) : static_cast<int>(game::kStatusWait), outSt);
                CHECK_EQ(air ? static_cast<u32>(record::kLiteCorrectAir)
                             : static_cast<u32>(record::kLiteCorrectGroundCliffStop),
                         outCor);
                CHECK_EQ(air ? (j > 0 ? j : 1) : 0, outJ);
            }
        }
    }
    for (int cpuFlag = 0; cpuFlag < 2; cpuFlag++)
    {
        for (int pno = 0; pno < 4; pno++)
        {
            for (int mp = -5; mp <= 255; mp++)
            {
                int got = game::resolveFighterPort(cpuFlag != 0, pno, mp);
                int exp = (cpuFlag != 0) ? -1 : ((mp >= 0 && mp < 8) ? mp : pno);
                CHECK_EQ(exp, got);
            }
        }
    }
}

// B17, B20: Multi-slot reversal picker exact empirical weight distribution,
// On-Ledge 0xFE sentinel, delay clamps, and fighter-legal custom counter pools.
TEST(prop_cpu, reversal_slots_and_custom_pool_exact_weights)
{
    Rng rng(0x4E5E4002u);

    // 1. Direct pickReversalSlot exact empirical distribution across 200 random tables.
    for (int trial = 0; trial < 200; trial++)
    {
        extra::ReversalSlot slots[extra::kRevSlotsPerTrigger];
        u32 total = 0u;
        u32 expectedCounts[extra::kRevSlotsPerTrigger] = {0, 0, 0, 0};
        for (int i = 0; i < extra::kRevSlotsPerTrigger; i++)
        {
            slots[i].action = static_cast<u8>(rng.coin(20u) ? 0u : rng.u32Range(1u, 30u));
            slots[i].delay = static_cast<u8>(rng.u32Range(0u, 30u));
            slots[i].weight = static_cast<u8>(rng.coin(20u) ? 0u : rng.u32Range(1u, 25u));
            slots[i].flags = rng.coin(75u) ? static_cast<u8>(extra::kRevFlagEnabled) : 0u;
            if ((slots[i].flags & extra::kRevFlagEnabled) != 0 && slots[i].weight > 0 && slots[i].action != 0)
            {
                // Make actions distinct per slot so we can verify exact hit counts.
                slots[i].action = static_cast<u8>(10 + i);
                expectedCounts[i] = slots[i].weight;
                total += slots[i].weight;
            }
        }

        if (total == 0u)
        {
            int act = -1, del = -1;
            CHECK(!extra::pickReversalSlot(slots, extra::kRevSlotsPerTrigger, rng.next(), act, del));
        }
        else
        {
            u32 observed[extra::kRevSlotsPerTrigger] = {0, 0, 0, 0};
            for (u32 r = 0; r < total; r++)
            {
                int act = -1, del = -1;
                REQUIRE(extra::pickReversalSlot(slots, extra::kRevSlotsPerTrigger, r, act, del));
                int idx = act - 10;
                REQUIRE(idx >= 0 && idx < extra::kRevSlotsPerTrigger);
                CHECK_EQ(static_cast<int>(slots[idx].delay), del);
                CHECK((slots[idx].flags & extra::kRevFlagEnabled) != 0);
                CHECK(slots[idx].weight > 0);
                observed[idx]++;
            }
            for (int i = 0; i < extra::kRevSlotsPerTrigger; i++)
            {
                CHECK_EQ(expectedCounts[i], observed[i]);
            }
        }
    }

    // 2. Full pickConfiguredReversal invariants (multiReversal=0, no secondary, 0xFE sentinel, delay caps).
    for (int trial = 0; trial < 200; trial++)
    {
        cpu::CpuOptions opts;
        memset(&opts, 0, sizeof(opts));
        opts.multiReversal = rng.coin(75u) ? 1u : 0u;
        opts.counterGround = static_cast<u8>(rng.u32Range(0u, 15u));
        opts.counterShield = static_cast<u8>(rng.u32Range(0u, 15u));
        opts.getup = static_cast<u8>(rng.u32Range(0u, 5u));
        opts.ledgeOption = static_cast<u8>(rng.u32Range(0u, 8u));
        opts.counterDelay = static_cast<u8>(rng.u32Range(0u, 120u));
        for (int k = 0; k < 4; k++)
        {
            opts.getupChance[k] = static_cast<u8>(rng.u32Range(0u, 50u));
        }

        extra::ReversalTable tbl;
        extra::reversalTableClear(tbl);
        for (int tr = 0; tr < cpu::kRevTriggerCount; tr++)
        {
            for (int s = 0; s < extra::kRevSlotsPerTrigger; s++)
            {
                tbl.slots[tr][s].action = static_cast<u8>(rng.u32Range(0u, 20u));
                tbl.slots[tr][s].delay = static_cast<u8>(rng.u32Range(0u, 60u));
                tbl.slots[tr][s].weight = static_cast<u8>(rng.coin(30u) ? 0u : rng.u32Range(1u, 120u));
                tbl.slots[tr][s].flags = rng.coin(60u) ? static_cast<u8>(extra::kRevFlagEnabled) : 0u;
            }
        }

        for (int tr = 0; tr < cpu::kRevTriggerCount; tr++)
        {
            int act = -1, del = -1;
            bool picked = extra::pickConfiguredReversal(tr, opts, &tbl, rng.next(), act, del);
            if (opts.multiReversal == 0 || !extra::hasSecondaryReversal(tr, opts, &tbl))
            {
                CHECK(!picked);
            }
            if (picked)
            {
                CHECK(act != 0);
                CHECK(act != extra::kRevActionDefault);
                CHECK(del >= 0 && del <= extra::kRevMaxPrimaryDelay);
            }
        }
    }

    // 3. Exhaustive fighter-legal custom counter pool sanitization & picks across all 50 ftKinds (B20).
    for (int list = 0; list < cpu::kListCount; list++)
    {
        for (int trial = 0; trial < 80; trial++)
        {
            u8 bits[8];
            if (trial == 0)
            {
                memset(bits, 0, 8);
            }
            else if (trial == 1)
            {
                memset(bits, 0xFF, 8);
            }
            else
            {
                rng.fillBytes(bits, 8);
            }
            cpu::poolSanitize(list, bits);
            // Sanitizing twice must be strictly idempotent.
            u8 once[8];
            memcpy(once, bits, 8);
            cpu::poolSanitize(list, bits);
            CHECK_EQ(0, memcmp(once, bits, 8));

            for (int ft = 0; ft < 0x32; ft++)
            {
                int pick = cpu::randomPoolAction(list, bits, ft, rng.next());
                if (pick > 0)
                {
                    CHECK(cpu::actionFor(list, pick, ft) != NULL);
                }
            }
        }
    }
}

// B18, B19, B22, B28: Auto L-Cancel, SHFFL script builder, Full Move Shield Timing
// (with NaN distSq guard), TDI unit-circle bound, pre-tech drift & slip tech monotonicity.
TEST(prop_cpu, auto_lcancel_shffl_shield_timing_tdi_pretech)
{
    Rng rng(0x54FF1003u);

    // 1. Auto L-Cancel guardrails across 800 random states (B19).
    for (int trial = 0; trial < 800; trial++)
    {
        cpu::AutoLCancelInput in;
        in.enabled = rng.coin(80u);
        in.status = rng.coin(75u) ? static_cast<int>(game::kStatusAttackAirFirst) : rng.intRange(0, 0x60);
        in.air = rng.coin(80u);
        in.canActNow = rng.coin(25u);
        in.actInFrames = rng.intRange(-1, 10);
        in.hitlag = rng.intRange(0, 4);
        in.lCancelTimer = rng.intRange(0, 5);
        in.prevGuardHeld = rng.coin(25u);
        in.attackPressed = rng.coin(25u);
        in.vy = rng.floatRange(-3.0f, 3.0f);
        in.framesToLand = rng.coin(50u) ? rng.intRange(-1, 8) : -1;
        in.hasGround = rng.coin(60u);
        in.heightAboveGround = rng.coin(5u) ? makeNaN() : rng.floatRange(-3.0f, 10.0f);

        bool got = cpu::shouldAutoLCancel(in);
        if (!in.enabled || in.status != game::kStatusAttackAirFirst || !in.air || in.canActNow
            || in.actInFrames == 0 || in.actInFrames == 1 || in.hitlag > 1 || in.lCancelTimer > 0
            || in.prevGuardHeld || in.attackPressed)
        {
            CHECK(!got);
        }
        if (in.framesToLand < 0 && !in.hasGround)
        {
            CHECK(!got); // Phantom ground fallback must NEVER fire offstage!
        }
        if (in.framesToLand < 0 && !isFiniteFloat(in.heightAboveGround))
        {
            CHECK(!got);
        }
    }

    // 2. buildShfflScript exhaustive (shortHop, timing, cap) bounds & termination (B19).
    cpu::Step aerial = cpu::makeStep(cpu::button::kAttack, 0, -100, cpu::kRefAbs, 1, cpu::kUntilNone);
    for (int sh = 0; sh < 2; sh++)
    {
        for (int timing = 0; timing <= 6; timing++)
        {
            for (int cap = 0; cap <= 24; cap++)
            {
                cpu::Step buf[24];
                memset(buf, 0xAA, sizeof(buf));
                u8 resolved = 0xFFu;
                int n = cpu::buildShfflScript(cap == 0 ? NULL : buf, cap, aerial, sh != 0,
                                              static_cast<u8>(timing), rng.next(), &resolved);
                CHECK(resolved <= 3u);
                if (cap < 2)
                {
                    CHECK_EQ(0, n);
                }
                else
                {
                    CHECK(n >= 1 && n <= cap);
                    CHECK_EQ(0, static_cast<int>(buf[n - 1].frames)); // Always terminated!
                }
            }
        }
    }

    // 3. Full Move Shield Timing across randomized states + NaN / Inf / negative distSq (B18, B28).
    const int shieldTrials = host::prop::envFuzzIters(800);
    for (int trial = 0; trial < shieldTrials; trial++)
    {
        cpu::ShieldHoldInput in;
        in.shieldTiming = static_cast<u8>(rng.coin(80u) ? cpu::kShieldTimingFullMove : rng.u32Range(0u, 3u));
        in.attackerReadable = rng.coin(85u);
        in.latchedStatus = rng.coin(80u) ? rng.intRange(0x23, 0x34) : rng.intRange(-2, 0x120);
        in.attackerStatus = rng.coin(75u) ? in.latchedStatus : rng.intRange(0, 0x120);
        in.attackerHitstun = rng.coin(20u) ? rng.intRange(1, 20) : 0;
        in.attackerDamageHitlag = rng.coin(20u);
        in.attackerCanAct = rng.coin(20u);
        in.attackerHasMoreHits = rng.coin(75u);
        in.distSq = rng.coin(15u) ? rng.hostileFloat() : rng.floatRange(0.0f, 3000.0f);
        in.holdFrames = static_cast<u8>(rng.u32Range(0u, 80u));

        bool hold = cpu::shouldHoldFullMoveShield(in);
        if (in.shieldTiming != cpu::kShieldTimingFullMove || !in.attackerReadable || in.latchedStatus < 0
            || in.holdFrames >= cpu::kFullMoveMaxHold
            || !(in.distSq >= 0.0f && in.distSq <= cpu::kFullMoveMaxDistSq)
            || in.attackerStatus != in.latchedStatus || !cpu::isAttackerMoveStatus(in.attackerStatus)
            || in.attackerHitstun > 0 || in.attackerDamageHitlag || in.attackerCanAct || !in.attackerHasMoreHits)
        {
            CHECK(!hold);
        }
    }

    // 4. TDI stick unit-circle bound across all 10 modes + random non-unit custom vectors (B22).
    for (int trial = 0; trial < 600; trial++)
    {
        float ang = rng.floatRange(0.0f, 6.2831853f);
        float ux = cosf(ang), uy = sinf(ang);
        float toward = rng.coin(50u) ? 1.0f : -1.0f;
        float surv = rng.coin(50u) ? 1.0f : -1.0f;
        float cx = rng.coin(15u) ? 0.0f : rng.floatRange(-10.0f, 10.0f);
        float cy = rng.coin(15u) ? 0.0f : rng.floatRange(-10.0f, 10.0f);
        int kind = rng.intRange(0, 12);
        if (kind == cpu::kTdiRandom)
        {
            kind = cpu::resolveRandomTdi(rng.next());
        }
        float ox = 0.0f, oy = 0.0f;
        cpu::computeTdiStick(kind, ux, uy, toward, surv, rng.next(), cx, cy, ox, oy);
        CHECK(isFiniteFloat(ox) && isFiniteFloat(oy));
        CHECK(ox * ox + oy * oy <= 1.15f); // Combo mode horizontal (1.0, -0.35) -> 1.1225; all others <= 1.001
        if (kind == cpu::kTdiCustom)
        {
            CHECK(ox * ox + oy * oy <= 1.002f);
        }
    }

    // 5. Pre-tech drift magnitude strictly < wiggleParam and zero in landing window (B22).
    for (int trial = 0; trial < 600; trial++)
    {
        int driftMode = rng.intRange(0, 5);
        int tech = rng.intRange(0, 5);
        float toward = rng.coin(50u) ? 1.0f : -1.0f;
        int nLand = rng.intRange(-2, 12);
        int hitlag = rng.coin(20u) ? rng.intRange(1, 5) : 0;
        bool allowStick = rng.coin(75u);
        float wiggle = rng.floatRange(0.25f, 0.90f);

        float sx = cpu::preTechDriftStickX(driftMode, tech, toward, rng.next(), nLand, hitlag, allowStick, wiggle);
        CHECK(isFiniteFloat(sx));
        CHECK(fabsf(sx) < wiggle);
        if (driftMode == cpu::kDriftOff || hitlag > 0 || !allowStick || (nLand >= 0 && nLand <= cpu::kTechRollLead))
        {
            CHECK_EQ(0.0f, sx);
        }
    }

    // 6. framesToSlipTech non-increasing in motionFrame for any motionRate > 0 (B22).
    for (int trial = 0; trial < 80; trial++)
    {
        float rate = rng.floatRange(0.25f, 2.5f);
        int prev = cpu::framesToSlipTech(0.0f, rate);
        for (int mf = 1; mf <= 25; mf++)
        {
            int cur = cpu::framesToSlipTech(static_cast<float>(mf), rate);
            CHECK(cur <= prev);
            CHECK(cur >= 0);
            prev = cur;
        }
    }
}

// B21, B28: 44-fighter PPlusAI recovery safety across all 50 ftKinds, all 4 mixups,
// Wario-Man non-tether spec, ceiling-above safety, Jigglypuff Sing block, Spacie/Falcon/Ganon
// Side-B guards, and WeightedDie edge rolls.
TEST(prop_cpu, pplus_recovery_44_fighters_safety_and_weighted_die)
{
    Rng rng(0x4EC0B004u);

    // 1. Wario-Man (0x31) non-tether spec + valid family bounds for all ftKinds [-3..0x38].
    const extra::FighterRecoverySpec& wm = extra::recoverySpec(0x31);
    CHECK_EQ(static_cast<int>(extra::kFamCharged), static_cast<int>(wm.family));
    CHECK_EQ(0u, wm.flags & extra::kRfTether);
    for (int ft = -3; ft <= 0x38; ft++)
    {
        const extra::FighterRecoverySpec& sp = extra::recoverySpec(ft);
        CHECK(sp.family < extra::kFamCount);
    }

    // 2. WeightedDie edge rolls (negative, 0, interior, 0.999999, 1.0, >1.0, empty).
    extra::WeightedDie emptyDie;
    CHECK_EQ(42, emptyDie.roll(0.5f, 42));
    for (int trial = 0; trial < 100; trial++)
    {
        extra::WeightedDie die;
        int n = rng.intRange(1, extra::kWeightedDieCap);
        bool addedAny = false;
        for (int i = 0; i < n; i++)
        {
            float w = rng.coin(20u) ? rng.floatRange(-2.0f, 0.0f) : rng.floatRange(0.01f, 100.0f);
            die.add(100 + i, w);
            if (w > 0.0f)
            {
                addedAny = true;
            }
        }
        static const float kProbes[] = {-0.5f, 0.0f, 0.25f, 0.5f, 0.999999f, 1.0f, 2.5f};
        for (u32 p = 0; p < 7; p++)
        {
            int r = die.roll(kProbes[p], 999);
            if (!addedAny)
            {
                CHECK_EQ(999, r);
            }
            else
            {
                CHECK(r >= 100 && r < 100 + n);
            }
        }
    }

    // 3. 2,500 randomized offstage recovery steps across all 50 ftKinds & 4 mixups.
    u32 recRng = 0x12345678u;
    for (int trial = 0; trial < 2500; trial++)
    {
        extra::RecoveryInput in;
        memset(&in, 0, sizeof(in));
        in.ftKind = rng.intRange(-2, 0x35);
        in.status = rng.coin(85u) ? static_cast<int>(game::kStatusFall) : rng.intRange(0x0A, 0x120);
        in.x = rng.coin(50u) ? rng.floatRange(-180.0f, -65.0f) : rng.floatRange(65.0f, 180.0f);
        in.y = rng.floatRange(-100.0f, 80.0f);
        in.vx = rng.floatRange(-3.0f, 3.0f);
        in.vy = rng.floatRange(-3.0f, 2.0f);
        in.lr = in.x < 0.0f ? 1.0f : -1.0f;
        in.stageLeftX = -68.0f;
        in.stageRightX = 68.0f;
        in.stageY = 0.0f;
        in.ledgeX = in.x < 0.0f ? -68.0f : 68.0f;
        in.ledgeY = 0.0f;
        in.ledgeDir = in.x < 0.0f ? 1.0f : -1.0f;
        in.blastBottom = -120.0f;
        in.air = true;
        in.canAct = rng.coin(80u);
        in.jumpsLeft = rng.coin(50u);
        in.numJumps = in.jumpsLeft ? rng.intRange(1, 5) : 0;
        in.ledgeOccupied = rng.coin(20u);
        in.ceilingAbove = rng.coin(20u);
        in.wallAhead = rng.coin(20u);
        in.wallDist = rng.floatRange(1.0f, 40.0f);
        in.floorBelow = false;
        in.yDistFloor = 999.0f;
        in.recoveryMixup = static_cast<u8>(rng.u32Range(0u, 3u));

        extra::RecoveryState st;
        extra::recoveryStateReset(st);
        extra::RecoveryOutput out;
        extra::stepRecovery(in, st, recRng, out);

        CHECK(isFiniteFloat(out.stickX) && isFiniteFloat(out.stickY));
        CHECK(out.stickX >= -1.01f && out.stickX <= 1.01f);
        CHECK(out.stickY >= -1.01f && out.stickY <= 1.01f);

        // Ceiling directly above: never press Special upward into stage underside!
        if (in.ceilingAbove && in.status == game::kStatusFall && in.canAct)
        {
            CHECK_EQ(0u, out.buttons & extra::kRecBtnSpecial);
        }
        // Jigglypuff (0x25) must NEVER select Up-B (Sing) to recover!
        if (in.ftKind == 0x25)
        {
            CHECK(st.option != extra::kOptUpB && st.option != extra::kOptUpBHigh);
        }
        // Spacies (0x07 Fox, 0x13 Falco, 0x2B Wolf) / Falcon (0x09) / Ganon (0x14) deep below ledge
        // must NEVER pick freefall Side-B!
        if ((in.ftKind == 0x07 || in.ftKind == 0x13 || in.ftKind == 0x2B || in.ftKind == 0x09 || in.ftKind == 0x14)
            && in.status == game::kStatusFall && in.canAct && !in.ceilingAbove && (in.ledgeY - in.y) > 15.0f)
        {
            CHECK(st.option != extra::kOptSideB && st.option != extra::kOptSideBShort);
        }
    }

    // J8: Partial/migrated CpuTables with ready == 0 and poolReady == 1 must initialize
    // hits without wiping customized poolBits or customDiX/Y on advancedAttach().
    {
        host::fakes::reset();
        main::loadSettings(host::fakes::block());
        cpu::CpuTables& t = main::settings().cpuTables;
        memset(&t, 0, sizeof(t));
        t.ready = 0;
        t.poolReady = 1;
        t.poolBits[cpu::kListGround][0] = 0x05u;
        t.poolBits[cpu::kListAir][0] = 0x03u;
        t.poolBits[cpu::kListShield][0] = 0x11u;
        t.customDiX = -70;
        t.customDiY = 71;

        cpu::advancedAttach();

        CHECK_EQ(1, static_cast<int>(t.ready));
        CHECK_EQ(1, static_cast<int>(t.poolReady));
        CHECK_EQ(1, static_cast<int>(t.hits[0].action[0]));
        CHECK_EQ(4, static_cast<int>(t.hits[0].action[1]));
        CHECK_EQ(1, static_cast<int>(t.hits[0].action[2]));
        CHECK_EQ(0x05u, static_cast<u32>(t.poolBits[cpu::kListGround][0]));
        CHECK_EQ(0x03u, static_cast<u32>(t.poolBits[cpu::kListAir][0]));
        CHECK_EQ(0x11u, static_cast<u32>(t.poolBits[cpu::kListShield][0]));
        CHECK_EQ(-70, static_cast<int>(t.customDiX));
        CHECK_EQ(71, static_cast<int>(t.customDiY));
    }
}
