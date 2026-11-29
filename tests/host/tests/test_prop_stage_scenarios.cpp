// Property-based tests turning historical stage geometry, scenario preset
// snapshot/SD-projection noninterference, Ledgetech streak, Combo Trainer
// noclip/landed-safe, and Break the Targets! bugs (B23-B28) into randomized
// and exhaustive executable invariants.
#include <math.h>
#include <string.h>

#include "extra/combo_break_rush_core.h"
#include "extra/combo_trainer_core.h"
#include "extra/scenario_presets_core.h"
#include "extra/stage_geom_math.h"
#include "host/fakes.h"
#include "host/prop.h"
#include "host/test.h"
#include "main/settings.h"

using namespace tm;
using host::prop::isFiniteFloat;
using host::prop::makeNaN;
using host::prop::Rng;

namespace {
    extra::StageGeometry makeRandomStage(Rng& rng)
    {
        extra::StageGeometry g;
        memset(&g, 0, sizeof(g));
        bool walkOff = rng.coin(25u);
        bool steepLedge = rng.coin(20u);

        float halfW = rng.floatRange(35.0f, 110.0f);
        float floorY = rng.floatRange(-10.0f, 10.0f);
        g.floor.valid = true;
        g.floor.leftX = -halfW;
        g.floor.rightX = halfW;
        g.floor.centerY = floorY;

        float blastPadX = walkOff ? rng.floatRange(0.0f, 20.0f) : rng.floatRange(55.0f, 130.0f);
        g.blast.valid = true;
        g.blast.left = -halfW - blastPadX;
        g.blast.right = halfW + blastPadX;
        g.blast.bottom = floorY - rng.floatRange(70.0f, 140.0f);
        g.blast.top = floorY + rng.floatRange(110.0f, 220.0f);

        g.hasLedges = true;
        g.leftLedge.x = -halfW;
        g.leftLedge.y = steepLedge ? (floorY - rng.floatRange(20.0f, 45.0f)) : floorY;
        g.leftLedge.dir = 1.0f;
        g.rightLedge.x = halfW;
        g.rightLedge.y = steepLedge ? (floorY - rng.floatRange(20.0f, 45.0f)) : floorY;
        g.rightLedge.dir = -1.0f;

        int plats = rng.intRange(0, extra::kMaxStagePlatforms);
        g.platformCount = plats;
        for (int i = 0; i < plats; i++)
        {
            float pw = rng.floatRange(2.0f, 45.0f);
            float cx = rng.floatRange(-halfW * 1.15f, halfW * 1.15f);
            g.platforms[i].valid = true;
            g.platforms[i].leftX = cx - pw * 0.5f;
            g.platforms[i].rightX = cx + pw * 0.5f;
            g.platforms[i].y = floorY + rng.floatRange(18.0f, 75.0f);
        }
        return g;
    }

    extra::ScenarioConfig makeRandomScenarioConfig(Rng& rng, u8 preset)
    {
        extra::ScenarioConfig cfg;
        rng.fillBytes(&cfg, sizeof(cfg));
        cfg.preset = preset;
        return cfg;
    }

    void initSettingsForScenario(main::Settings& s, Rng& rng)
    {
        u8 tmp[iface::kSettingsBlockSize];
        memset(tmp, 0, sizeof(tmp));
        main::loadSettings(tmp);
        s = main::settings();
        s.general.playerPercent = static_cast<u8>(rng.u32Range(0u, 150u));
        s.general.lockPlayerPercent = static_cast<u8>(rng.u32Range(0u, 1u));
        s.general.comboCounter = static_cast<u8>(rng.u32Range(0u, 1u));
        s.cpu.percent = static_cast<u8>(rng.u32Range(0u, 150u));
        s.cpu.lockPercent = static_cast<u8>(rng.u32Range(0u, 1u));
        s.cpu.options.control = static_cast<u8>(rng.u32Range(0u, 1u));
        s.cpu.options.tdi = static_cast<u8>(rng.u32Range(0u, 8u));
        s.cpu.options.tech = static_cast<u8>(rng.u32Range(0u, 4u));
        s.cpu.options.recovery = static_cast<u8>(rng.u32Range(0u, 2u));
        s.comboTrainer.enabled = static_cast<u8>(rng.u32Range(0u, 1u));
        s.comboTrainer.resetTarget = static_cast<u8>(rng.u32Range(0u, main::kComboResetTargetCount - 1u));
        s.comboTrainer.fixedDamageMode = static_cast<u8>(rng.u32Range(0u, 2u));
        s.osd.grabBreakout = static_cast<u8>(rng.u32Range(0u, 1u));
        s.techInvis.mode = static_cast<u8>(rng.u32Range(0u, 3u));
    }
}

// B23, B25: Random stage geometry (including walk-offs, steep ledges, narrow/0..4 plats)
// across all 9 scenarios: finite blast-safe spawns, Edgeguard launch clamping, frame 0/1
// proactive-warp suppression, and stepTechPosition bounds.
TEST(prop_scenarios, stage_geom_and_scenario_spawns_walkoff_walled)
{
    Rng rng(0x57A6E001u);
    u32 spRng = 0xCAFEBABEu;

    // 1. Exhaustive stepTechPosition bounds for platformCount in 0..4.
    for (u8 pc = 0; pc <= 4; pc++)
    {
        for (u8 cur = 0; cur <= 6; cur++)
        {
            u8 up = extra::stepTechPosition(cur, pc, +1);
            u8 dn = extra::stepTechPosition(cur, pc, -1);
            CHECK(up <= pc);
            CHECK(dn <= pc);
        }
    }

    // 2. 300 randomized stages x all 9 scenarios.
    for (int trial = 0; trial < 300; trial++)
    {
        extra::StageGeometry g = makeRandomStage(rng);
        for (u8 preset = extra::kScenarioComboLab; preset < extra::kScenarioCount; preset++)
        {
            extra::ScenarioConfig cfg = makeRandomScenarioConfig(rng, preset);
            int cpuFt = rng.intRange(-1, 0x31);
            extra::ScenarioSpawns sp;
            memset(&sp, 0, sizeof(sp));
            extra::computeScenarioSpawnsEx(cfg, cpuFt, spRng, g, sp);
            if (sp.valid)
            {
                CHECK(isFiniteFloat(sp.hmnX) && isFiniteFloat(sp.hmnY));
                CHECK(isFiniteFloat(sp.cpuX) && isFiniteFloat(sp.cpuY));
                CHECK(sp.hmnX >= g.blast.left && sp.hmnX <= g.blast.right);
                CHECK(sp.cpuX >= g.blast.left && sp.cpuX <= g.blast.right);
                CHECK(sp.hmnY >= g.blast.bottom && sp.hmnY <= g.blast.top);
                CHECK(sp.cpuY >= g.blast.bottom && sp.cpuY <= g.blast.top);
            }
        }

        // Edgeguard launch + blast clamp stays inside blast margins with speed >= 0.8f.
        float outward = rng.coin(50u) ? 1.0f : -1.0f;
        const extra::LedgeInfo& ledge = outward > 0.0f ? g.rightLedge : g.leftLedge;
        extra::EdgeguardLaunchParams lp;
        extra::computeEdgeguardLaunch(static_cast<u8>(rng.u32Range(0u, extra::kEgStrCount - 1u)),
                                      ledge, outward, spRng, lp);
        extra::clampEdgeguardLaunchToBlast(g, outward, lp);
        CHECK(isFiniteFloat(lp.startX) && isFiniteFloat(lp.startY) && isFiniteFloat(lp.speed));
        CHECK(lp.speed >= 0.8f);
        if (g.blast.valid && (g.blast.right - g.blast.left) > 56.0f)
        {
            CHECK(lp.startX >= g.blast.left + 27.9f && lp.startX <= g.blast.right - 27.9f);
        }

        // Platform classification & slot selection never produce invalid indices.
        int slotIdx[3];
        extra::classifyPlatforms(g, slotIdx);
        for (int k = 0; k < 3; k++)
        {
            CHECK(slotIdx[k] >= -1 && slotIdx[k] < g.platformCount);
        }
        for (u8 slot = 0; slot < 4; slot++)
        {
            extra::StagePlatform picked;
            u8 actualSlot = 0xFFu;
            if (extra::selectPlatformBySlot(g, slot, spRng, picked, &actualSlot))
            {
                CHECK(picked.valid);
                CHECK(actualSlot < 3u);
            }
        }
    }

    // 3. stepScenario NEVER fires proactive blastzone reset on sinceResetFrames < 2 (B23).
    for (u8 preset = extra::kScenarioComboLab; preset < extra::kScenarioCount; preset++)
    {
        extra::ScenarioState st;
        extra::scenarioStateInit(st);
        main::Settings s;
        initSettingsForScenario(s, rng);
        extra::ScenarioConfig cfg;
        memset(&cfg, 0, sizeof(cfg));
        cfg.preset = preset;
        cfg.autoReset = 1;
        extra::applyScenarioConfig(st, cfg, s);
        st.pendingReset = false;
        st.sinceResetFrames = 0u;

        extra::ScenarioStepInput in;
        memset(&in, 0, sizeof(in));
        in.hmnOutOfPlay = true;
        in.cpuOutOfPlay = true;
        in.hmnX = 999.0f;
        in.cpuX = -999.0f;
        extra::ScenarioStepAction act;
        extra::stepScenario(st, cfg, in, s, act);
        CHECK(!act.warpHmn && !act.warpCpu); // Frame 0 after reset must NOT immediately re-warp!
    }
}

// B24 + Lens 11 Hyperproperty (Self-Composition Noninterference):
// Across arbitrary preset transition walks Off -> P1 -> ... -> Pk -> Off,
// projectScenarioSavedView NEVER leaks snapshotted overrides to SD, and returning
// to Off restores initial General Lab settings bit-for-bit!
TEST(prop_scenarios, scenario_snapshot_noninterference_and_sd_projection)
{
    Rng rng(0x50A95002u);

    // 1. sanitizeScenarioConfig idempotence across 200 raw byte-fuzzed configs.
    for (int trial = 0; trial < 200; trial++)
    {
        extra::ScenarioConfig raw;
        rng.fillBytes(&raw, sizeof(raw));
        extra::ScenarioConfig c1, c2;
        extra::sanitizeScenarioConfigInto(raw, c1);
        extra::sanitizeScenarioConfigInto(c1, c2);
        CHECK_EQ(0, memcmp(&c1, &c2, sizeof(extra::ScenarioConfig)));
        CHECK(c1.preset < extra::kScenarioCount);
    }

    // 2. 120 random walks of length 6..18 over presets 0..9.
    for (int trial = 0; trial < 120; trial++)
    {
        main::Settings s0;
        initSettingsForScenario(s0, rng);
        main::Settings live = s0;

        extra::ScenarioState st;
        extra::scenarioStateInit(st);

        int steps = rng.intRange(6, 18);
        for (int k = 0; k < steps; k++)
        {
            u8 nextPreset = static_cast<u8>(rng.u32Range(1u, extra::kScenarioCount - 1u));
            extra::ScenarioConfig cfg = makeRandomScenarioConfig(rng, nextPreset);
            extra::applyScenarioConfig(st, cfg, live);
            CHECK(st.snapshotActive);
            CHECK_EQ(static_cast<int>(nextPreset), static_cast<int>(st.activePreset));

            // Occasionally re-apply overrides (simulating pause return).
            if (rng.coin(40u))
            {
                extra::reapplyActiveScenarioOverrides(st, cfg, live);
            }

            // Hyperproperty: projected SD view MUST equal s0 on ALL snapshotted fields!
            main::Settings projected = live;
            extra::projectScenarioSavedView(st, projected);
            CHECK_EQ(0, memcmp(&s0.cpu.options, &projected.cpu.options, sizeof(s0.cpu.options)));
            CHECK_EQ(0, memcmp(&s0.comboTrainer, &projected.comboTrainer, sizeof(s0.comboTrainer)));
            CHECK_EQ(0, memcmp(&s0.techInvis, &projected.techInvis, sizeof(s0.techInvis)));
            CHECK_EQ(s0.general.playerPercent, projected.general.playerPercent);
            CHECK_EQ(s0.general.lockPlayerPercent, projected.general.lockPlayerPercent);
            CHECK_EQ(s0.general.comboCounter, projected.general.comboCounter);
            CHECK_EQ(s0.cpu.percent, projected.cpu.percent);
            CHECK_EQ(s0.cpu.lockPercent, projected.cpu.lockPercent);
            CHECK_EQ(s0.osd.grabBreakout, projected.osd.grabBreakout);
        }

        // Return to Off (General Lab): live MUST restore bit-for-bit to s0!
        extra::ScenarioConfig offCfg;
        memset(&offCfg, 0, sizeof(offCfg));
        offCfg.preset = extra::kScenarioOff;
        extra::applyScenarioConfig(st, offCfg, live);
        CHECK(!st.snapshotActive);
        CHECK_EQ(static_cast<int>(extra::kScenarioOff), static_cast<int>(st.activePreset));
        CHECK_EQ(0, memcmp(&s0, &live, sizeof(main::Settings)));
    }
}

// B25, B26, B27, B28: Scenario streaks & Ledgetech rep-2 reset, Combo Trainer
// landed-safe / noclip 1-frame restore / 7 meter ratios, and Break the Targets!
// moving-platform clamp, capsule symmetry + NaN guard, and milestone hitEvent.
TEST(prop_scenarios, scenario_streaks_ledgetech_combo_trainer_and_break_targets)
{
    Rng rng(0xC04B0003u);

    // 1. Edgeguard & Ledgetech streak monotonicity + sawWallTech reset on rep warp (B25).
    for (int trial = 0; trial < 80; trial++)
    {
        extra::ScenarioState st;
        extra::scenarioStateInit(st);
        st.activePreset = extra::kScenarioEdgeguard;
        u16 peak = 0u;
        for (int rep = 0; rep < 30; rep++)
        {
            bool clear = rng.coin(65u);
            extra::scenarioRecordEdgeguardResult(st, clear);
            CHECK(st.scenarioBest >= peak);
            CHECK(st.scenarioStreak <= st.scenarioBest);
            peak = st.scenarioBest;
        }

        // Ledgetech rep-2 streak check: sawWallTech must clear when resetCount increments!
        extra::scenarioStateInit(st);
        st.activePreset = extra::kScenarioLedgetech;
        st.scenarioRepArmed = true;
        for (int rep = 1; rep <= 5; rep++)
        {
            u32 prevComp = st.completionCount;
            u32 prevResets = st.resetCount;
            u16 prevTB = st.techBest, prevSB = st.scenarioBest;
            st.sawWallTech = true;
            st.completionCount++;
            st.resetCount++;
            extra::scenarioSyncStreakAfterStep(st, extra::kScenarioLedgetech, prevComp, prevResets, prevTB, prevSB);
            CHECK(!st.sawWallTech); // Must clear for next rep!
            CHECK_EQ(rep, static_cast<int>(st.scenarioStreak));
            CHECK_EQ(rep, static_cast<int>(st.scenarioBest));
        }
    }

    // 2. Exhaustive isLandedSafeOnStage status sweep (B26: rejects Landing 0x16..0x19).
    for (int status = 0; status <= 0x130; status++)
    {
        for (int air = 0; air < 2; air++)
        {
            for (int act = 0; act < 2; act++)
            {
                bool got = extra::isLandedSafeOnStage(status, air != 0, act != 0, 0, 0, 0.0f, -68.0f, 68.0f);
                if (air != 0 || (status >= 0x16 && status <= 0x19))
                {
                    CHECK(!got);
                }
                if (air == 0 && (status == 0x7C || status == 0x7D))
                {
                    CHECK(got); // Teeter always counts even if !actionable
                }
                if (air == 0 && act == 0 && status != 0x7C && status != 0x7D)
                {
                    CHECK(!got);
                }
            }
        }
    }

    // 3. Combo Trainer noclip 1-frame restore & 7-meter [0, 1] ratio bounds (B26).
    for (int trial = 0; trial < 80; trial++)
    {
        main::ComboTrainerSettings cfg;
        memset(&cfg, 0, sizeof(cfg));
        cfg.enabled = 1;
        cfg.fixPosition = 1;
        cfg.resetTarget = static_cast<u8>(rng.u32Range(0u, main::kComboResetTargetCount - 1u));
        cfg.resetDelay = static_cast<u8>(rng.u32Range(0u, main::kComboDelayCount - 1u));
        cfg.enabledMeters = main::kMeterAll;

        extra::ComboSlotState st;
        extra::comboSlotReset(st);
        bool mustRestoreNext = false;
        for (int f = 0; f < 50; f++)
        {
            extra::ComboStepInput in;
            memset(&in, 0, sizeof(in));
            in.status = rng.coin(30u) ? 0x43 : 0x00;
            in.hitlag = rng.intRange(0, 12);
            in.hitstun = rng.coin(35u) ? rng.intRange(1, 30) : 0;
            in.shieldStun = rng.intRange(0, 15);
            in.framesUntilIasa = rng.intRange(-1, 20);
            in.xluFrames = rng.intRange(0, 30);
            in.invFrames = rng.intRange(0, 20);
            in.bodyIntangible = rng.coin(20u);
            in.air = rng.coin(40u);
            in.outOfPlay = rng.coin(10u);
            in.hasQuickSavestate = rng.coin(50u);
            in.stickX = rng.floatRange(-1.0f, 1.0f);
            in.stickY = rng.floatRange(-1.0f, 1.0f);

            extra::ComboMeterValues mv;
            extra::computeComboMeters(cfg.enabledMeters, in, st, mv);
            CHECK(mv.hitlagRatio >= 0.0f && mv.hitlagRatio <= 1.0f);
            CHECK(mv.hitstunRatio >= 0.0f && mv.hitstunRatio <= 1.0f);
            CHECK(mv.shieldStunRatio >= 0.0f && mv.shieldStunRatio <= 1.0f);
            CHECK(mv.iasaRatio >= 0.0f && mv.iasaRatio <= 1.0f);
            CHECK(mv.ledgeIntangRatio >= 0.0f && mv.ledgeIntangRatio <= 1.0f);
            CHECK(mv.intangRatio >= 0.0f && mv.intangRatio <= 1.0f);

            extra::ComboStepAction act;
            extra::stepComboTrainer(cfg, in, st, act);
            if (mustRestoreNext && !act.setCorrectNone)
            {
                CHECK(act.restoreCorrect);
            }
            mustRestoreNext = act.setCorrectNone;
        }
    }

    // 4. Break the Targets! extreme moving-platform spawn clamping, capsule symmetry,
    //    NaN rejection, and same-frame milestone hitEvent monotonicity (B27, B28).
    for (int trial = 0; trial < 150; trial++)
    {
        extra::StageGeometry g = makeRandomStage(rng);
        // Push moving platforms well outside safe floor bounds to stress pr < pl clamping!
        if (g.platformCount > 0)
        {
            g.platforms[0].leftX = g.floor.rightX + 30.0f;
            g.platforms[0].rightX = g.floor.rightX + 70.0f;
            g.platforms[0].y = g.floor.centerY + 25.0f;
        }
        extra::ComboBreakState rush;
        extra::rushInit(rush, extra::kRushFree, 0u, rng.next());

        float safeL = g.floor.leftX + 10.0f;
        float safeR = g.floor.rightX - 10.0f;
        if (g.blast.valid)
        {
            if (g.blast.left + 28.0f > safeL) safeL = g.blast.left + 28.0f;
            if (g.blast.right - 28.0f < safeR) safeR = g.blast.right - 28.0f;
        }
        if (safeR <= safeL + 8.0f) { safeL = g.floor.leftX; safeR = g.floor.rightX; }
        float minY = g.floor.centerY + 12.0f;
        float maxY = g.floor.centerY + 46.0f;
        if (g.blast.valid && g.blast.top - 32.0f < maxY) maxY = g.blast.top - 32.0f;
        if (maxY < minY + 10.0f) maxY = minY + 10.0f;

        for (int s = 0; s < extra::kRushActiveSlots; s++)
        {
            REQUIRE(extra::rushSpawnOne(rush, s, g, 0.0f, g.floor.centerY));
            const extra::RushTarget& t = rush.targets[s];
            CHECK(isFiniteFloat(t.x) && isFiniteFloat(t.y));
            CHECK(t.x >= safeL - 0.01f && t.x <= safeR + 0.01f);
            CHECK(t.y >= minY - 0.01f && t.y <= maxY + 0.01f);
        }

        // Capsule intersection symmetry + NaN / non-positive radius rejection.
        extra::RushTarget t = rush.targets[0];
        float p1[3] = {rng.floatRange(-100.0f, 100.0f), rng.floatRange(-20.0f, 80.0f), 0.0f};
        float p2[3] = {rng.floatRange(-100.0f, 100.0f), rng.floatRange(-20.0f, 80.0f), 0.0f};
        float pNaN[3] = {makeNaN(), p1[1], 0.0f};
        float r = rng.floatRange(0.5f, 12.0f);
        CHECK_EQ(extra::rushHitboxHitsTarget(p1, p2, r, t),
                 extra::rushHitboxHitsTarget(p2, p1, r, t));
        CHECK(!extra::rushHitboxHitsTarget(p1, p2, 0.0f, t));
        CHECK(!extra::rushHitboxHitsTarget(p1, p2, -3.0f, t));
        CHECK(!extra::rushHitboxHitsTarget(pNaN, p2, r, t));
        CHECK(!extra::rushHitboxHitsTarget(p1, p2, makeNaN(), t));

        // Multi-break on same frame: hitEvent never decreases & multiplier stays in [1, 8].
        rush.hitEvent = 0;
        rush.multiplier = 3;
        rush.chainFrames = 60;
        u8 prevEv = 0;
        for (int s = 0; s < extra::kRushActiveSlots; s++)
        {
            extra::rushBreakTarget(rush, s);
            CHECK(rush.hitEvent >= prevEv);
            CHECK(rush.multiplier >= 1 && rush.multiplier <= extra::kRushMaxMult);
            prevEv = rush.hitEvent;
        }
    }
}
