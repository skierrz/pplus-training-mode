// Host unit tests for the Unified P+ Lab Scenario Preset engine
// (src/extra/scenario_presets_core.h / .cpp) and its session-only menu page.
#include <math.h>
#include <string.h>

#include "extra/curated_isolation_core.h"
#include "extra/fighter_mechanics_logic.h"
#include "extra/ledge_pocket_draw.h"
#include "extra/scenario_presets_core.h"
#include "extra/techchase_defense_core.h"
#include "shared/select_rules.h"
#include "host/card.h"
#include "host/fakes.h"
#include "host/log.h"
#include "host/fixtures.h"
#include "host/test.h"
#include "main/cpu/fighter_input.h"
#include "main/extra.h"
#include "main/settings.h"
#include "main/storage/format.h"
#include "main/storage/settings_file.h"
#include "main/storage/storage.h"
#include "main/ui/pages/cpu_rows.h"
#include "main/ui/pages/pages.h"
#include "main/ui/pages/scenarios.h"
#include "main/ui/suggested_osds.h"
#include "shared/drill_session.h"

using namespace host::fix;

using namespace tm;
using namespace tm::extra;

namespace {
    StageGeometry makeFdGeometry()
    {
        StageGeometry g;
        memset(&g, 0, sizeof(g));
        g.blast.left = -246.0f;
        g.blast.right = 246.0f;
        g.blast.top = 188.0f;
        g.blast.bottom = -140.0f;
        g.blast.valid = true;
        g.floor.leftX = -85.5f;
        g.floor.rightX = 85.5f;
        g.floor.leftY = 0.0f;
        g.floor.rightY = 0.0f;
        g.floor.centerY = 0.0f;
        g.floor.valid = true;
        g.leftLedge.x = -85.5f;
        g.leftLedge.y = 0.0f;
        g.leftLedge.dir = 1.0f;
        g.rightLedge.x = 85.5f;
        g.rightLedge.y = 0.0f;
        g.rightLedge.dir = -1.0f;
        g.hasLedges = true;
        g.platformCount = 0;
        return g;
    }

    StageGeometry makeBattlefieldGeometry()
    {
        StageGeometry g;
        memset(&g, 0, sizeof(g));
        g.blast.left = -224.0f;
        g.blast.right = 224.0f;
        g.blast.top = 200.0f;
        g.blast.bottom = -108.0f;
        g.blast.valid = true;
        g.floor.leftX = -68.4f;
        g.floor.rightX = 68.4f;
        g.floor.leftY = 0.0f;
        g.floor.rightY = 0.0f;
        g.floor.centerY = 0.0f;
        g.floor.valid = true;
        g.leftLedge.x = -68.4f;
        g.leftLedge.y = 0.0f;
        g.leftLedge.dir = 1.0f;
        g.rightLedge.x = 68.4f;
        g.rightLedge.y = 0.0f;
        g.rightLedge.dir = -1.0f;
        g.hasLedges = true;
        g.platformCount = 3;
        g.platforms[0].leftX = -57.6f;
        g.platforms[0].rightX = -20.0f;
        g.platforms[0].y = 27.2f;
        g.platforms[0].valid = true;
        g.platforms[1].leftX = 20.0f;
        g.platforms[1].rightX = 57.6f;
        g.platforms[1].y = 27.2f;
        g.platforms[1].valid = true;
        g.platforms[2].leftX = -18.8f;
        g.platforms[2].rightX = 18.8f;
        g.platforms[2].y = 54.4f;
        g.platforms[2].valid = true;
        return g;
    }

    cpu::CpuOptions makeCustomCpuOpts()
    {
        cpu::CpuOptions o;
        memset(&o, 0, sizeof(o));
        o.control = cpu::kControlTraining;
        o.behavior = cpu::kBehaviorCrouch;
        o.tdi = cpu::kTdiOutwards;
        o.sdiAmount = 3;
        o.sdiDir = cpu::kSdiAway;
        o.counterGround = 9;
        o.counterAir = 11;
        o.counterShield = 4;
        o.counterDelay = 5;
        o.infiniteShields = cpu::kShieldsOff;
        o.shieldHealth = 42;
        o.tech = cpu::kTechInPlace;
        o.getup = cpu::kGetupAttack;
        o.grabEscape = cpu::kMashMedium;
        o.recovery = cpu::kRecoveryGame;
        return o;
    }

    main::ComboTrainerSettings makeCustomComboCfg()
    {
        main::ComboTrainerSettings c;
        memset(&c, 0, sizeof(c));
        c.enabled = 0;
        c.resetTarget = main::kComboResetCpuOnly;
        c.fixPosition = 0;
        c.randomizePosition = 1;
        c.randOnGround = 1;
        c.randomizeDamage = 1;
        c.recoveryTrainer = 0;
        c.comboTimerAdjustment = 7;
        c.fixedDamage = 55;
        c.enabledMeters = main::kMeterHitstun | main::kMeterDi;
        return c;
    }

    ScenarioStepInput makeIdleInput(const StageGeometry& g)
    {
        ScenarioStepInput in;
        memset(&in, 0, sizeof(in));
        in.hmnStatus = 0x00;
        in.hmnActionable = true;
        in.cpuStatus = 0x00;
        in.cpuActionable = true;
        in.geom = g;
        return in;
    }

    ScenarioConfig makeCfg(u8 preset, u8 autoReset = 1, u8 side = kScenarioSideRight, u8 move = kMultiHitAuto)
    {
        ScenarioConfig c;
        memset(&c, 0, sizeof(c));
        c.preset = preset;
        c.autoReset = autoReset;
        c.side = side;
        c.multiHitMove = move;
        c.oosAction = kOosGrab;
        c.ledgetechSpawn = kLtSpawnCloseLow;
        c.ledgetechDj = kLtDjAvailable;
        c.ledgetechAttack = kLtAtkDtilt;
        c.shieldDropPlat = side == kScenarioSideLeft ? kSdPlatLeft : kSdPlatRight;
        c.shieldDropSpacing = kSdSpaceClose;
        c.shieldDropFacing = kSdFaceToward;
        c.leniency = ui::pages::kLeniencyNormal;
        return c;
    }

    main::Settings packSettings(const cpu::CpuOptions& cpuOpts, const main::ComboTrainerSettings& comboCfg,
                                const main::GeneralSettings* gen, const main::CpuSettings* cpuSet,
                                const main::OsdSettings* osd, const main::TechInvisSettings* techInvis)
    {
        main::Settings s;
        memset(&s, 0, sizeof(s));
        s.cpu.options = cpuOpts;
        s.comboTrainer = comboCfg;
        if (gen != NULL) s.general = *gen;
        if (cpuSet != NULL)
        {
            s.cpu.percent = cpuSet->percent;
            s.cpu.lockPercent = cpuSet->lockPercent;
        }
        if (osd != NULL) s.osd = *osd;
        if (techInvis != NULL) s.techInvis = *techInvis;
        return s;
    }

    void unpackSettings(const main::Settings& s, cpu::CpuOptions& cpuOpts, main::ComboTrainerSettings& comboCfg,
                        main::GeneralSettings* gen, main::CpuSettings* cpuSet, main::OsdSettings* osd,
                        main::TechInvisSettings* techInvis)
    {
        cpuOpts = s.cpu.options;
        comboCfg = s.comboTrainer;
        if (gen != NULL) *gen = s.general;
        if (cpuSet != NULL)
        {
            cpuSet->percent = s.cpu.percent;
            cpuSet->lockPercent = s.cpu.lockPercent;
        }
        if (osd != NULL) *osd = s.osd;
        if (techInvis != NULL) *techInvis = s.techInvis;
    }

    bool applyScenarioConfig(ScenarioState& st, const ScenarioConfig& rawCfg, cpu::CpuOptions& cpuOpts,
                             main::ComboTrainerSettings& comboCfg, main::GeneralSettings* gen = NULL,
                             main::CpuSettings* cpuSet = NULL, main::OsdSettings* osd = NULL,
                             main::TechInvisSettings* techInvis = NULL)
    {
        main::Settings s = packSettings(cpuOpts, comboCfg, gen, cpuSet, osd, techInvis);
        bool r = tm::extra::applyScenarioConfig(st, rawCfg, s);
        unpackSettings(s, cpuOpts, comboCfg, gen, cpuSet, osd, techInvis);
        return r;
    }

    void reapplyActiveScenarioOverrides(const ScenarioState& st, const ScenarioConfig& rawCfg,
                                        cpu::CpuOptions& cpuOpts, main::ComboTrainerSettings& comboCfg,
                                        main::GeneralSettings* gen = NULL, main::CpuSettings* cpuSet = NULL,
                                        main::OsdSettings* osd = NULL, main::TechInvisSettings* techInvis = NULL)
    {
        main::Settings s = packSettings(cpuOpts, comboCfg, gen, cpuSet, osd, techInvis);
        tm::extra::reapplyActiveScenarioOverrides(st, rawCfg, s);
        unpackSettings(s, cpuOpts, comboCfg, gen, cpuSet, osd, techInvis);
    }

    void restoreScenarioSnapshot(ScenarioState& st, cpu::CpuOptions& cpuOpts, main::ComboTrainerSettings& comboCfg,
                                 main::GeneralSettings* gen = NULL, main::CpuSettings* cpuSet = NULL,
                                 main::OsdSettings* osd = NULL, main::TechInvisSettings* techInvis = NULL)
    {
        main::Settings s = packSettings(cpuOpts, comboCfg, gen, cpuSet, osd, techInvis);
        tm::extra::restoreScenarioSnapshot(st, s);
        unpackSettings(s, cpuOpts, comboCfg, gen, cpuSet, osd, techInvis);
    }

    void projectScenarioSavedView(const ScenarioState& st, cpu::CpuOptions& cpuOpts,
                                  main::ComboTrainerSettings& comboCfg, main::GeneralSettings* gen = NULL,
                                  main::CpuSettings* cpuSet = NULL, main::OsdSettings* osd = NULL,
                                  main::TechInvisSettings* techInvis = NULL)
    {
        main::Settings s = packSettings(cpuOpts, comboCfg, gen, cpuSet, osd, techInvis);
        tm::extra::projectScenarioSavedView(st, s);
        unpackSettings(s, cpuOpts, comboCfg, gen, cpuSet, osd, techInvis);
    }

    void stepScenario(ScenarioState& st, const ScenarioConfig& rawCfg, const ScenarioStepInput& in,
                      cpu::CpuOptions& cpuOpts, main::ComboTrainerSettings& comboCfg, ScenarioStepAction& act,
                      main::GeneralSettings* gen = NULL, main::CpuSettings* cpuSet = NULL,
                      main::OsdSettings* osd = NULL, main::TechInvisSettings* techInvis = NULL)
    {
        main::Settings s = packSettings(cpuOpts, comboCfg, gen, cpuSet, osd, techInvis);
        tm::extra::stepScenario(st, rawCfg, in, s, act);
        unpackSettings(s, cpuOpts, comboCfg, gen, cpuSet, osd, techInvis);
    }
}

TEST(scenario_presets, all_nine_presets_map_settings_and_snapshot_restores_cleanly)
{
    cpu::CpuOptions origCpu = makeCustomCpuOpts();
    origCpu.counterDelay = 12;
    main::ComboTrainerSettings origCombo = makeCustomComboCfg();
    origCombo.enabledMeters = 0;
    cpu::CpuOptions cpuOpts = origCpu;
    main::ComboTrainerSettings comboCfg = origCombo;
    main::GeneralSettings gen;
    memset(&gen, 0, sizeof(gen));
    gen.playerPercent = 10;
    gen.lockPlayerPercent = 0;
    gen.playerInfiniteShields = cpu::kShieldsUntilHit;
    const main::GeneralSettings origGen = gen;
    main::CpuSettings cpuSet;
    memset(&cpuSet, 0, sizeof(cpuSet));
    cpuSet.percent = 0;
    cpuSet.lockPercent = 0;
    const main::CpuSettings origCpuSet = cpuSet;
    ScenarioState st;
    scenarioStateInit(st);

    // 1. Combo Lab (resets stale comboTrainer/counterDelay fields cleanly and sets Hitstun | DI Ring starter meters)
    applyScenarioConfig(st, makeCfg(kScenarioComboLab), cpuOpts, comboCfg, &gen, &cpuSet);
    CHECK(st.snapshotActive);
    CHECK_EQ(1, comboCfg.enabled);
    CHECK_EQ(1, comboCfg.fixPosition);
    CHECK_EQ(static_cast<int>(main::kComboResetBoth), static_cast<int>(comboCfg.resetTarget));
    CHECK_EQ(static_cast<int>(main::kMeterHitstun | main::kMeterDi), static_cast<int>(comboCfg.enabledMeters));
    CHECK_EQ(0, comboCfg.comboTimerAdjustment);
    CHECK_EQ(0, comboCfg.recoveryTrainer);
    CHECK_EQ(cpu::kControlLab, cpuOpts.control);
    CHECK_EQ(cpu::kBehaviorStand, cpuOpts.behavior);
    CHECK_EQ(cpu::kTdiRandom, cpuOpts.tdi);
    CHECK_EQ(cpu::kRecoveryPPlusAi, cpuOpts.recovery);
    CHECK_EQ(cpu::kTechRandom, cpuOpts.tech);
    CHECK_EQ(static_cast<int>(cpu::kGroundSpotdodge), static_cast<int>(cpuOpts.counterGround));
    CHECK_EQ(static_cast<int>(cpu::kAirAirdodge), static_cast<int>(cpuOpts.counterAir));
    CHECK_EQ(0, static_cast<int>(cpuOpts.counterShield));
    CHECK_EQ(0, static_cast<int>(cpuOpts.counterDelay));

    // 2. Techchase (transition A -> B must restore snapshot first: comboTrainer.enabled back to 0!)
    applyScenarioConfig(st, makeCfg(kScenarioTechchase), cpuOpts, comboCfg, &gen, &cpuSet);
    CHECK(st.snapshotActive);
    CHECK_EQ(0, comboCfg.enabled);
    CHECK_EQ(0, comboCfg.fixPosition);
    CHECK_EQ(7, comboCfg.comboTimerAdjustment);
    CHECK_EQ(cpu::kControlLab, cpuOpts.control);
    CHECK_EQ(cpu::kBehaviorStand, cpuOpts.behavior);
    CHECK_EQ(cpu::kTechRandom, cpuOpts.tech);
    CHECK_EQ(cpu::kGetupRandom, cpuOpts.getup);
    CHECK_EQ(cpu::kTdiRandom, cpuOpts.tdi);
    CHECK_EQ(origCpu.recovery, cpuOpts.recovery); // not leaked from Combo Lab

    // 3. Edgeguard (seeds CPU 70% when < 60%, leaving lockPercent = 0 so hits accumulate)
    applyScenarioConfig(st, makeCfg(kScenarioEdgeguard), cpuOpts, comboCfg, &gen, &cpuSet);
    CHECK_EQ(1, comboCfg.enabled);
    CHECK_EQ(1, comboCfg.recoveryTrainer);
    CHECK_EQ(cpu::kControlLab, cpuOpts.control);
    CHECK_EQ(cpu::kRecoveryPPlusAi, cpuOpts.recovery);
    CHECK_EQ(cpu::kTdiSurvival, cpuOpts.tdi);
    CHECK_EQ(70, static_cast<int>(cpuSet.percent));
    CHECK_EQ(0, static_cast<int>(cpuSet.lockPercent));

    // 4. Unified Shield Pressure / OoS (CPU OoS defaults to Grab, updates live on change)
    ScenarioConfig spCfg = makeCfg(kScenarioShieldPressure);
    applyScenarioConfig(st, spCfg, cpuOpts, comboCfg, &gen, &cpuSet);
    CHECK_EQ(0, comboCfg.enabled);
    CHECK_EQ(0, comboCfg.recoveryTrainer);
    CHECK_EQ(0, static_cast<int>(cpuSet.percent)); // restored from Edgeguard!
    CHECK_EQ(cpu::kControlLab, cpuOpts.control);
    CHECK_EQ(cpu::kBehaviorShield, cpuOpts.behavior);
    CHECK_EQ(cpu::kShieldsOn, cpuOpts.infiniteShields);
    CHECK_EQ(kCounterShieldGrab, cpuOpts.counterShield);
    CHECK_EQ(kCounterGroundJab, cpuOpts.counterGround);
    CHECK_EQ(kCounterAirJumpNeutral, cpuOpts.counterAir);
    spCfg.oosAction = kOosUpB;
    applyScenarioConfig(st, spCfg, cpuOpts, comboCfg, &gen, &cpuSet);
    CHECK_EQ(kCounterShieldUpB, cpuOpts.counterShield);

    // 5. Shield Drop (enables Player Infinite Shields = On while active)
    applyScenarioConfig(st, makeCfg(kScenarioShieldDrop), cpuOpts, comboCfg, &gen, &cpuSet);
    CHECK_EQ(cpu::kControlLab, cpuOpts.control);
    CHECK_EQ(cpu::kBehaviorStand, cpuOpts.behavior);
    CHECK_EQ(origCpu.counterShield, cpuOpts.counterShield); // no leak from Shield Pressure / OoS
    CHECK_EQ(cpu::kShieldsOn, gen.playerInfiniteShields);

    // 6. Ledgetech (seeds P1 60% when < 50% and restores Infinite Shields from Shield Drop)
    applyScenarioConfig(st, makeCfg(kScenarioLedgetech), cpuOpts, comboCfg, &gen, &cpuSet);
    CHECK_EQ(cpu::kControlLab, cpuOpts.control);
    CHECK_EQ(cpu::kTechNone, cpuOpts.tech);
    CHECK_EQ(60, static_cast<int>(gen.playerPercent));
    CHECK_EQ(1, static_cast<int>(gen.lockPlayerPercent));
    CHECK_EQ(cpu::kShieldsUntilHit, gen.playerInfiniteShields);

    // 7. Slide-Off
    applyScenarioConfig(st, makeCfg(kScenarioSlideOff), cpuOpts, comboCfg, &gen, &cpuSet);
    CHECK_EQ(cpu::kControlLab, cpuOpts.control);
    CHECK_EQ(cpu::kBehaviorStand, cpuOpts.behavior);
    CHECK_EQ(95, static_cast<int>(gen.playerPercent));

    // 8. Grab Defense / Throw DI (default Hold preserves CPU grabEscape; Stand sets kMashHigh)
    ScenarioConfig grabStand = makeCfg(kScenarioGrabDefense);
    grabStand.grabAction = kGrabActStand;
    applyScenarioConfig(st, grabStand, cpuOpts, comboCfg, &gen, &cpuSet);
    CHECK_EQ(cpu::kControlLab, cpuOpts.control);
    CHECK_EQ(cpu::kBehaviorStand, cpuOpts.behavior);
    CHECK_EQ(cpu::kMashHigh, cpuOpts.grabEscape);
    CHECK_EQ(10, static_cast<int>(gen.playerPercent));

    // 9. P+ Multi-Hit SDI
    applyScenarioConfig(st, makeCfg(kScenarioMultiHitSdi), cpuOpts, comboCfg, &gen, &cpuSet);
    CHECK_EQ(cpu::kControlLab, cpuOpts.control);
    CHECK_EQ(cpu::kBehaviorStand, cpuOpts.behavior);
    CHECK_EQ(origCpu.grabEscape, cpuOpts.grabEscape); // no leak from Grab Escape

    // Back to Off: exact byte-for-byte restore of original user settings!
    applyScenarioConfig(st, makeCfg(kScenarioOff), cpuOpts, comboCfg, &gen, &cpuSet);
    CHECK(!st.snapshotActive);
    CHECK(memcmp(&origCpu, &cpuOpts, sizeof(origCpu)) == 0);
    CHECK(memcmp(&origCombo, &comboCfg, sizeof(origCombo)) == 0);
    CHECK(memcmp(&origGen, &gen, sizeof(origGen)) == 0);
    CHECK(memcmp(&origCpuSet, &cpuSet, sizeof(origCpuSet)) == 0);

    // Detach restore while preset active also restores byte-for-byte.
    applyScenarioConfig(st, makeCfg(kScenarioEdgeguard), cpuOpts, comboCfg, &gen, &cpuSet);
    CHECK(st.snapshotActive);
    restoreScenarioSnapshot(st, cpuOpts, comboCfg, &gen, &cpuSet);
    CHECK(!st.snapshotActive);
    CHECK(memcmp(&origCpu, &cpuOpts, sizeof(origCpu)) == 0);
    CHECK(memcmp(&origCombo, &comboCfg, sizeof(origCombo)) == 0);
    CHECK(memcmp(&origGen, &gen, sizeof(origGen)) == 0);
    CHECK(memcmp(&origCpuSet, &cpuSet, sizeof(origCpuSet)) == 0);
}

TEST(scenario_presets, platform_selection_and_fd_fallback_for_shield_drop_and_slide_off)
{
    StageGeometry bf = makeBattlefieldGeometry();
    StageGeometry fd = makeFdGeometry();
    ScenarioSpawns sp;

    // Battlefield Right Side -> right side platform (x in [20, 57.6], y = 27.2)
    computeScenarioSpawns(kScenarioShieldDrop, kScenarioSideRight, kMultiHitUpAir, bf, sp);
    CHECK(sp.valid);
    CHECK(sp.hasPlatform);
    CHECK(sp.hmnX > 20.0f && sp.hmnX < 57.6f);
    CHECK(fabsf(sp.hmnY - 27.2f) < 0.1f);
    CHECK(fabsf(sp.cpuY - 0.0f) < 0.1f);

    // Battlefield Left Side -> left side platform (x in [-57.6, -20], y = 27.2)
    computeScenarioSpawns(kScenarioShieldDrop, kScenarioSideLeft, kMultiHitUpAir, bf, sp);
    CHECK(sp.valid);
    CHECK(sp.hasPlatform);
    CHECK(sp.hmnX < -20.0f && sp.hmnX > -57.6f);
    CHECK(fabsf(sp.hmnY - 27.2f) < 0.1f);

    // FD (platless) -> hasPlatform == false, safe center stage fallback
    computeScenarioSpawns(kScenarioShieldDrop, kScenarioSideRight, kMultiHitUpAir, fd, sp);
    CHECK(sp.valid);
    CHECK(!sp.hasPlatform);
    CHECK(fabsf(sp.hmnY) < 0.1f);
    CHECK(fabsf(sp.cpuY) < 0.1f);

    // Slide-Off on Battlefield defaults to Marth U-Air (Under-Platform Up Air):
    // HMN at 9u from inner platform lip (20.0 + 9.0 = 29.0) in brief landing lag,
    // CPU synced mid-jump rising below platform for ~10-14f reaction window.
    computeScenarioSpawns(kScenarioSlideOff, kScenarioSideRight, kMultiHitUpAir, bf, sp);
    CHECK(sp.valid);
    CHECK(sp.hasPlatform);
    CHECK(sp.hmnX >= 27.0f && sp.hmnX <= 31.0f);
    CHECK(fabsf(sp.hmnY - 27.2f) < 0.1f);
    CHECK(sp.hmnSlideLag);
    CHECK(sp.cpuFalling && sp.cpuSlideRise);
    CHECK(sp.cpuY > 2.0f && sp.cpuY < sp.hmnY);

    // Slide-Off Custom + On-Plat Ftilt places CPU on the platform beside HMN.
    ScenarioConfig onPlatSlide = makeCfg(kScenarioSlideOff, 1, kScenarioSideRight, kMultiHitUpAir);
    onPlatSlide.slideOffPreset = kSlidePresetCustom;
    onPlatSlide.slideOffAttack = kSlideAtkOnPlatFtilt;
    u32 slideRng = 77u;
    computeScenarioSpawnsEx(onPlatSlide, -1, slideRng, bf, sp);
    CHECK(sp.valid);
    CHECK(sp.hasPlatform);
    CHECK(sp.cpuX > sp.hmnX && sp.cpuX <= 57.6f);
    CHECK(fabsf(sp.cpuY - 27.2f) < 0.1f);

    // Slide-Off on FD falls back to main stage lip (9u inward from 85.5 -> 76.5)
    computeScenarioSpawns(kScenarioSlideOff, kScenarioSideRight, kMultiHitUpAir, fd, sp);
    CHECK(sp.valid);
    CHECK(!sp.hasPlatform);
    CHECK(sp.hmnX > 74.0f && sp.hmnX < 80.0f);
    CHECK(sp.cpuX < sp.hmnX);

    // Shield Pressure spacing is exactly 12.0 units
    computeScenarioSpawns(kScenarioShieldPressure, kScenarioSideRight, kMultiHitUpAir, fd, sp);
    CHECK(fabsf((sp.cpuX - sp.hmnX) - 12.0f) < 0.1f);
}

TEST(scenario_presets, noclip_one_frame_restore_for_grounded_and_airborne_spawns)
{
    StageGeometry fd = makeFdGeometry();
    cpu::CpuOptions cpuOpts = makeCustomCpuOpts();
    main::ComboTrainerSettings comboCfg = makeCustomComboCfg();
    ScenarioState st;
    scenarioStateInit(st);
    ScenarioStepInput in = makeIdleInput(fd);
    ScenarioStepAction act;

    // Grounded spawns (Combo Lab): both HMN & CPU warp directly to Correct_Ground_Cliff_Stop (2) with zero Correct_None.
    stepScenario(st, makeCfg(kScenarioComboLab), in, cpuOpts, comboCfg, act);
    CHECK(act.warpHmn && act.warpCpu);
    CHECK_EQ(kCorrectGroundCliffStop, st.lastCorrectWritten[0]);
    CHECK_EQ(kCorrectGroundCliffStop, st.lastCorrectWritten[1]);

    stepScenario(st, makeCfg(kScenarioComboLab), in, cpuOpts, comboCfg, act);
    CHECK(!act.warpHmn && !act.warpCpu);
    CHECK_EQ(kCorrectGroundCliffStop, st.lastCorrectWritten[0]);
    CHECK_EQ(kCorrectGroundCliffStop, st.lastCorrectWritten[1]);

    // Mixed spawns (Ledgetech): HMN is airborne -> Correct_Air (5), CPU is grounded -> Correct_Ground_Cliff_Stop (2).
    stepScenario(st, makeCfg(kScenarioLedgetech), in, cpuOpts, comboCfg, act);
    CHECK(act.warpHmn && act.warpCpu);
    CHECK(act.spawns.hmnFalling);
    CHECK(!act.spawns.cpuFalling);
    CHECK_EQ(kCorrectAir, st.lastCorrectWritten[0]);
    CHECK_EQ(kCorrectGroundCliffStop, st.lastCorrectWritten[1]);

    // Switching straight to Off on the very next frame requires no deferred noclip restore.
    stepScenario(st, makeCfg(kScenarioOff), in, cpuOpts, comboCfg, act);
    CHECK(!act.warpHmn && !act.warpCpu);
    CHECK_EQ(kCorrectAir, st.lastCorrectWritten[0]);
    CHECK_EQ(kCorrectGroundCliffStop, st.lastCorrectWritten[1]);
}

TEST(scenario_presets, auto_reset_machines_for_techchase_shield_drop_ledgetech_slideoff_grab)
{
    StageGeometry bf = makeBattlefieldGeometry();
    cpu::CpuOptions cpuOpts = makeCustomCpuOpts();
    main::ComboTrainerSettings comboCfg = makeCustomComboCfg();
    ScenarioState st;
    ScenarioStepAction act;

    // 1. Techchase: CPU enters Down (0x4A) -> returns to Wait (0x00) -> grace -> auto-reset.
    scenarioStateInit(st);
    ScenarioStepInput in = makeIdleInput(bf);
    stepScenario(st, makeCfg(kScenarioTechchase), in, cpuOpts, comboCfg, act); // initial warp
    CHECK_EQ(1u, st.resetCount);
    in.cpuStatus = 0x4A; // Down
    stepScenario(st, makeCfg(kScenarioTechchase), in, cpuOpts, comboCfg, act);
    in.cpuStatus = 0x60; // Passive tech
    stepScenario(st, makeCfg(kScenarioTechchase), in, cpuOpts, comboCfg, act);
    in.cpuStatus = 0x00; // Wait
    for (int f = 0; f < 50 && !act.warpCpu; f++)
    {
        stepScenario(st, makeCfg(kScenarioTechchase), in, cpuOpts, comboCfg, act);
    }
    CHECK(act.warpCpu);
    CHECK_EQ(1u, st.completionCount);
    CHECK_EQ(2u, st.resetCount);

    // 2. Shield Drop: HMN Guard (0x1B) -> Pass (0x72) -> lands on floor -> auto-reset.
    scenarioStateInit(st);
    in = makeIdleInput(bf);
    stepScenario(st, makeCfg(kScenarioShieldDrop), in, cpuOpts, comboCfg, act); // initial warp
    CHECK(st.hasPlatform);
    in.hmnStatus = 0x1B; // Guard
    in.hmnY = 27.2f;
    stepScenario(st, makeCfg(kScenarioShieldDrop), in, cpuOpts, comboCfg, act);
    in.hmnStatus = 0x72; // Pass (Fighter::Status::Pass)
    in.hmnAir = true;
    stepScenario(st, makeCfg(kScenarioShieldDrop), in, cpuOpts, comboCfg, act);
    CHECK(st.sawShieldDrop);
    CHECK_EQ(1u, st.completionCount);
    in.hmnStatus = 0x00;
    in.hmnAir = false;
    in.hmnY = 0.0f;
    for (int f = 0; f < 40 && !act.warpHmn; f++)
    {
        stepScenario(st, makeCfg(kScenarioShieldDrop), in, cpuOpts, comboCfg, act);
    }
    CHECK(act.warpHmn);
    CHECK_EQ(2u, st.resetCount);

    // 3. Ledgetech: HMN enters PassiveWall (0x62) -> sawWallTech -> recovers to ledge -> early auto-reset.
    scenarioStateInit(st);
    in = makeIdleInput(bf);
    stepScenario(st, makeCfg(kScenarioLedgetech), in, cpuOpts, comboCfg, act);
    in.hmnStatus = 0x62; // PassiveWall
    in.hmnAir = true;
    stepScenario(st, makeCfg(kScenarioLedgetech), in, cpuOpts, comboCfg, act);
    CHECK(st.sawWallTech);
    CHECK_EQ(1u, st.completionCount);
    in.hmnStatus = 0x75; // CliffWait (safe recovery -> 24f early reset)
    for (int f = 0; f < 40 && !act.warpHmn; f++)
    {
        stepScenario(st, makeCfg(kScenarioLedgetech), in, cpuOpts, comboCfg, act);
    }
    CHECK(act.warpHmn);

    // 4. Slide-Off: grounded -> hitstun across lip -> kStatusFall (genuine slide-off) -> auto-reset.
    scenarioStateInit(st);
    in = makeIdleInput(bf);
    stepScenario(st, makeCfg(kScenarioSlideOff), in, cpuOpts, comboCfg, act);
    in.hmnAir = false;
    in.hmnStatus = 0x00;
    in.hmnX = st.slideTargetEdgeX - st.slideOutDir * 8.0f;
    in.hmnY = st.slideTargetPlatY;
    stepScenario(st, makeCfg(kScenarioSlideOff), in, cpuOpts, comboCfg, act); // arms slideOffArmed
    in.hmnAir = true;
    in.hmnStatus = 0x45; // DamageFly
    in.hmnHitstun = 18;
    in.hmnX = st.slideTargetEdgeX + st.slideOutDir * 2.0f;
    stepScenario(st, makeCfg(kScenarioSlideOff), in, cpuOpts, comboCfg, act);
    CHECK(!st.sawSlideOff); // Launching in mid-air without Fall MUST NOT pass!
    in.hmnStatus = 0x0E; // Fall (genuine slide-off!)
    in.hmnEnteredFall = true;
    in.hmnHitstun = 10;
    stepScenario(st, makeCfg(kScenarioSlideOff), in, cpuOpts, comboCfg, act);
    CHECK(st.sawSlideOff);
    CHECK_EQ(1u, st.completionCount);
    in.hmnAir = false;
    in.hmnStatus = 0x00;
    in.hmnEnteredFall = false;
    in.hmnHitstun = 0;
    for (int f = 0; f < 100 && !act.warpHmn; f++)
    {
        stepScenario(st, makeCfg(kScenarioSlideOff), in, cpuOpts, comboCfg, act);
    }
    CHECK(act.warpHmn);

    // 5. Grab Escape: CapturePulled (0x3D) -> CaptureWait (0x3E) x5 -> CaptureCut (0x40) -> auto-reset.
    scenarioStateInit(st);
    in = makeIdleInput(bf);
    stepScenario(st, makeCfg(kScenarioGrabDefense), in, cpuOpts, comboCfg, act);
    in.cpuStatus = 0x3D;
    stepScenario(st, makeCfg(kScenarioGrabDefense), in, cpuOpts, comboCfg, act);
    in.cpuStatus = 0x3E;
    for (int f = 0; f < 5; f++)
    {
        stepScenario(st, makeCfg(kScenarioGrabDefense), in, cpuOpts, comboCfg, act);
    }
    CHECK_EQ(6u, st.grabEscapeFrames);
    in.cpuStatus = 0x40; // CaptureCut
    stepScenario(st, makeCfg(kScenarioGrabDefense), in, cpuOpts, comboCfg, act);
    CHECK(st.sawGrabEscape);
    CHECK_EQ(1u, st.completionCount);
    in.cpuStatus = 0x00;
    for (int f = 0; f < 40 && !act.warpCpu; f++)
    {
        stepScenario(st, makeCfg(kScenarioGrabDefense), in, cpuOpts, comboCfg, act);
    }
    CHECK(act.warpCpu);
}

TEST(scenario_presets, multi_hit_sdi_tracks_cumulative_displacement_and_escape_and_cpu_scripts)
{
    StageGeometry fd = makeFdGeometry();
    cpu::CpuOptions cpuOpts = makeCustomCpuOpts();
    main::ComboTrainerSettings comboCfg = makeCustomComboCfg();
    ScenarioState st;
    scenarioStateInit(st);
    ScenarioStepInput in = makeIdleInput(fd);
    ScenarioStepAction act;

    ScenarioConfig cfg = makeCfg(kScenarioMultiHitSdi, 1, kScenarioSideRight, kMultiHitSideB);
    cfg.sdiPreset = kSdiPresetCustom;
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act); // initial warp
    CHECK_EQ(1u, st.resetCount);

    // Settle 1 frame after warp
    in.hmnX = 7.0f;
    in.hmnY = 0.0f;
    in.cpuX = -7.0f;
    in.cpuY = 0.0f;
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act);

    // Hit 1: 3 frames of hitlag, HMN SDI shifts +3.0x, +1.5y during interior hitlag frame
    in.hmnStatus = 0x43;
    in.hmnDamageHitlag = true;
    in.hmnHitlag = 3;
    in.hmnHitstun = 14;
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    in.hmnHitlag = 2;
    in.hmnX += 3.0f;
    in.hmnY += 1.5f;
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    in.hmnHitlag = 1;
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act);

    // Hit 2: 2 frames of hitlag, landing frame establishes baseline, next frame shifts +4.0x, +2.0y
    in.hmnHitlag = 2;
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    in.hmnHitlag = 1;
    in.hmnX += 4.0f;
    in.hmnY += 2.0f;
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act);

    CHECK_EQ(2u, st.sdiHitCount);
    CHECK_EQ(5u, st.sdiHitlagFrames);
    CHECK(fabsf(st.sdiLiveDispX - 7.0f) < 0.01f);
    CHECK(fabsf(st.sdiLiveDispY - 3.5f) < 0.01f);
    CHECK_EQ(2u, static_cast<unsigned>(st.sdiTotalInputs));

    // Hitlag ends, HMN has displaced far enough to escape (> 16 units from CPU)
    in.hmnHitlag = 0;
    in.hmnDamageHitlag = false;
    in.hmnX = 12.0f; // sepX = 19.0 > 16.0
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    CHECK(st.sdiEscaped);
    CHECK_EQ(1u, st.completionCount);
    CHECK_EQ(2u, st.sdiDispHitCount);
    CHECK(fabsf(st.sdiDispX - 7.0f) < 0.01f);
    CHECK(fabsf(st.sdiDispY - 3.5f) < 0.01f);

    // Grace expires -> auto-resets: live rep trackers wipe cleanly (zero Rep 2 stale-grade loop)
    // while frozen Panel B snapshot persists across the warp for relaxed post-rep inspection!
    for (int f = 0; f < 35 && !act.warpHmn; f++)
    {
        stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    }
    CHECK(act.warpHmn);
    CHECK_EQ(2u, st.resetCount);
    CHECK_EQ(0u, st.sdiHitCount);
    CHECK(!st.sdiEscaped);
    CHECK_EQ(2u, st.sdiDispHitCount);
    CHECK(st.sdiDispEscaped);

    // Verify CPU pressure scripts: Off produces active == false; SideB fires Special + toward.
    ScenarioCpuState cs;
    scenarioCpuStateReset(cs);
    ScenarioCpuInput ci;
    memset(&ci, 0, sizeof(ci));
    ci.preset = kScenarioOff;
    ci.cpuCanAct = true;
    ScenarioCpuOutput co;
    stepScenarioCpu(ci, cs, co);
    CHECK(!co.active);

    ci.preset = kScenarioMultiHitSdi;
    ci.sdiPreset = kSdiPresetCustom;
    ci.multiHitMove = kMultiHitSideB;
    ci.cpuX = -7.0f;
    ci.hmnX = 7.0f;
    stepScenarioCpu(ci, cs, co);
    CHECK(co.active);
    CHECK_EQ(static_cast<u32>(cpu::button::kSpecial), co.buttons);
    CHECK(co.stickX > 0.5f);
}

TEST(scenario_presets, clamps_out_of_range_inputs_and_general_row_index_is_12)
{
    ScenarioConfig bad;
    memset(&bad, 0xFF, sizeof(bad));
    ScenarioConfig clean = sanitizeScenarioConfig(bad);
    CHECK_EQ(static_cast<int>(kScenarioOff), static_cast<int>(clean.preset));
    CHECK_EQ(1, static_cast<int>(clean.autoReset));
    CHECK_EQ(static_cast<int>(kScenarioSideRight), static_cast<int>(clean.side));
    CHECK_EQ(static_cast<int>(kMultiHitAuto), static_cast<int>(clean.multiHitMove));
    CHECK_EQ(static_cast<int>(kOosGrab), static_cast<int>(clean.oosAction));
    CHECK_EQ(static_cast<int>(kLtSpawnCloseLow), static_cast<int>(clean.ledgetechSpawn));
    CHECK_EQ(static_cast<int>(kLtDjAvailable), static_cast<int>(clean.ledgetechDj));
    CHECK_EQ(static_cast<int>(kLtAtkFsmash), static_cast<int>(clean.ledgetechAttack));
    CHECK_EQ(static_cast<int>(kSdPlatLeft), static_cast<int>(clean.shieldDropPlat));
    CHECK_EQ(static_cast<int>(kSdSpaceClose), static_cast<int>(clean.shieldDropSpacing));
    CHECK_EQ(static_cast<int>(kSdFaceToward), static_cast<int>(clean.shieldDropFacing));
    CHECK_EQ(static_cast<int>(kSlideStartStanding), static_cast<int>(clean.slideOffStart));
    CHECK_EQ(static_cast<int>(kEgResetStageSafe), static_cast<int>(clean.edgeguardReset));

    // Lab (kGeneral) has 15 rows (Controls is top-level category 6 of 7).
    const ui::Page& gen = ui::pages::kGeneral;
    REQUIRE(gen.count == 15);
    CHECK(strcmp(gen.options[6].name, "Move Staling") == 0);
    const ui::Page& disp = ui::pages::kDisplayOptions;
    REQUIRE(disp.count == 15);
    CHECK(strcmp(disp.options[0].name, "Hitboxes") == 0);
    CHECK(strcmp(disp.options[1].name, "Hitbox Colors") == 0);
    CHECK(strcmp(disp.options[3].name, "Overlays & Cues") == 0);
    CHECK_EQ(ui::pages::P_HUD_OVERLAYS, disp.options[3].max);
    CHECK(strcmp(disp.options[4].name, "Combo Counter") == 0);
    CHECK(strcmp(disp.options[6].name, "Input History") == 0);
    CHECK(strcmp(disp.options[7].name, "Background") == 0);
    CHECK(strcmp(disp.options[10].name, "Frame Meter") == 0);
    CHECK(strcmp(disp.options[11].name, "Move Frame Data") == 0);
    CHECK(strcmp(disp.options[12].name, "Match HUD") == 0);
    CHECK(strcmp(disp.options[13].name, "Colorblind Mode") == 0);
    CHECK(strcmp(disp.options[14].name, "Debug & Collision") == 0);
    CHECK_EQ(ui::pages::P_DEBUG, disp.options[14].max);
    const ui::Page& hudOvl = ui::pages::kHudOverlays;
    REQUIRE(hudOvl.count == 10);
    CHECK(strcmp(hudOvl.options[2].name, "Input Timing Bar") == 0);
    CHECK(strcmp(hudOvl.options[3].name, "Movement FX") == 0);
    CHECK(strcmp(hudOvl.options[5].name, "Overhead Indicators") == 0);
    CHECK(strcmp(hudOvl.options[6].name, "Ledgedash HUD") == 0);
    CHECK(strcmp(hudOvl.options[8].name, "Fighter-Specific Tech") == 0);
    CHECK(strcmp(hudOvl.options[9].name, "Threat Range") == 0);
    const ui::Page& bars = ui::pages::kComboMeters;
    REQUIRE(bars.count == 5);
    CHECK(strcmp(bars.options[0].name, "Stun & Hitlag") == 0);
    CHECK(strcmp(bars.options[4].name, "Frame Numbers") == 0);
    const ui::Page& scen = ui::pages::kScenarios;
    REQUIRE(scen.count == 58);
    CHECK(strcmp(scen.options[0].name, "Preset") == 0);
    CHECK_EQ(kScenarioCount - 1, scen.options[0].max);
    CHECK(strcmp(scen.options[2].name, "Side") == 0);
    CHECK_EQ(kScenarioSideCount - 1, scen.options[2].max);
    CHECK(strcmp(scen.options[3].name, "Random Spacing") == 0);
    CHECK_EQ(kScenarioVarCount - 1, scen.options[3].max);
    CHECK(strcmp(scen.options[4].name, "Combo Escape") == 0);
    CHECK(strcmp(scen.options[5].name, "Edit Escape Mix") == 0);
    CHECK_EQ(ui::pages::P_COUNTER_POOL, scen.options[5].max);
    CHECK(strcmp(scen.options[6].name, "Reset Delay") == 0);
    CHECK(strcmp(scen.options[7].name, "DI") == 0);
    CHECK(strcmp(scen.options[8].name, "Tech Option") == 0);
    CHECK(strcmp(scen.options[9].name, "Combo Reset") == 0);
    CHECK(strcmp(scen.options[10].name, "Setup") == 0);
    CHECK(strcmp(scen.options[11].name, "Position") == 0);
    CHECK(strcmp(scen.options[12].name, "Escape") == 0);
    CHECK(strcmp(scen.options[24].name, "Reset On") == 0);
    CHECK(strcmp(scen.options[25].name, "Role") == 0);
    CHECK(strcmp(scen.options[26].name, "CPU OoS") == 0);
    CHECK_EQ(kOosCount - 1, scen.options[26].max);
    CHECK(strcmp(scen.options[27].name, "Edit OoS Mix") == 0);
    CHECK_EQ(ui::pages::P_COUNTER_POOL, scen.options[27].max);
    CHECK(strcmp(scen.options[28].name, "CPU Attack") == 0);
    CHECK(strcmp(scen.options[29].name, "Start") == 0);
    CHECK(strcmp(scen.options[30].name, "CPU Swing") == 0);
    CHECK(strcmp(scen.options[31].name, "Spawn Position") == 0);
    CHECK(strcmp(scen.options[32].name, "P1 Double Jump") == 0);
    CHECK(strcmp(scen.options[33].name, "CPU Attack") == 0);
    CHECK_EQ(static_cast<int>(kLtAtkFsmash), static_cast<int>(scen.options[33].def));
    CHECK(strcmp(scen.options[34].name, "Platform") == 0);
    CHECK(strcmp(scen.options[35].name, "CPU Attack") == 0);
    CHECK(strcmp(scen.options[36].name, "CPU Spacing") == 0);
    CHECK(strcmp(scen.options[37].name, "CPU Facing") == 0);
    CHECK(strcmp(scen.options[38].name, "P1 Start") == 0);
    CHECK(strcmp(scen.options[39].name, "CPU Attack") == 0);
    CHECK(strcmp(scen.options[40].name, "CPU Action") == 0);
    CHECK(strcmp(scen.options[41].name, "P1 Damage") == 0);
    CHECK(strcmp(scen.options[42].name, "Multi-Hit Move") == 0);
    CHECK(strcmp(scen.options[43].name, "Reset Rep") == 0);
    CHECK(strcmp(scen.options[44].name, "Reset Scenario Settings") == 0);
    CHECK(strcmp(scen.options[45].name, "Attack Mode") == 0);
    CHECK(strcmp(scen.options[53].name, "Target Zone") == 0);
    CHECK(strcmp(scen.options[54].name, "Randomize Position") == 0);
    CHECK(strcmp(scen.options[55].name, "Randomize Damage") == 0);
    CHECK(strcmp(scen.options[56].name, "Reset Drill Settings") == 0);
    CHECK(strcmp(scen.options[57].name, "Exit Drill") == 0);

    // Auto-Mirror (Alternate) side flips cleanly Right -> Left -> Right and resets on preset switch.
    u8 toggle = 0u;
    u32 rng = 0x12345678u;
    CHECK_EQ(static_cast<int>(kScenarioSideRight), static_cast<int>(resolveScenarioSide(kScenarioSideAlternate, toggle, rng)));
    CHECK_EQ(static_cast<int>(kScenarioSideLeft), static_cast<int>(resolveScenarioSide(kScenarioSideAlternate, toggle, rng)));
    CHECK_EQ(static_cast<int>(kScenarioSideRight), static_cast<int>(resolveScenarioSide(kScenarioSideAlternate, toggle, rng)));
    CHECK_EQ(static_cast<int>(kScenarioSideLeft), static_cast<int>(resolveScenarioSide(kScenarioSideLeft, toggle, rng)));

    // Percent variance respects Off/Low/Med/High spread and 0..999 clamp ceiling.
    CHECK_EQ(40.0f, applyScenarioPercentVariance(kScenarioVarOff, 40.0f, rng));
    bool sawDelta = false;
    for (int i = 0; i < 40; i++)
    {
        float v = applyScenarioPercentVariance(kScenarioVarMed, 50.0f, rng);
        CHECK(v >= 36.0f && v <= 64.0f);
        if (v != 50.0f) sawDelta = true;
    }
    CHECK(sawDelta);
    for (int i = 0; i < 20; i++)
    {
        float hi = applyScenarioPercentVariance(kScenarioVarHigh, 200.0f, rng);
        CHECK(hi >= 175.0f && hi <= 225.0f);
        float top = applyScenarioPercentVariance(kScenarioVarHigh, 995.0f, rng);
        CHECK(top >= 970.0f && top <= 999.0f);
    }
    CHECK(scenarioVarianceTargetsCpu(kScenarioComboLab, kShieldRoleOffense, kGrabActHold));
    CHECK(!scenarioVarianceTargetsCpu(kScenarioShieldPressure, kShieldRoleDefense, kGrabActHold));
    CHECK(scenarioVarianceTargetsCpu(kScenarioGrabDefense, kShieldRoleOffense, kGrabActStand));
    CHECK(!scenarioVarianceTargetsCpu(kScenarioGrabDefense, kShieldRoleOffense, kGrabActHold));
}

TEST(scenario_presets, multi_hit_sdi_ignores_attacker_hitlag)
{
    StageGeometry fd = makeFdGeometry();
    cpu::CpuOptions cpuOpts = makeCustomCpuOpts();
    main::ComboTrainerSettings comboCfg = makeCustomComboCfg();
    ScenarioState st;
    scenarioStateInit(st);
    ScenarioStepInput in = makeIdleInput(fd);
    ScenarioStepAction act;

    ScenarioConfig cfg = makeCfg(kScenarioMultiHitSdi, 1, kScenarioSideRight, kMultiHitSideB);
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act); // initial warp
    CHECK_EQ(1u, st.resetCount);

    in.hmnX = 7.0f;
    in.hmnY = 0.0f;
    in.cpuX = -7.0f;
    in.cpuY = 0.0f;
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act);

    // Human hits CPU: attacker hitlag has hmnHitlag > 0, hmnDamageHitlag == false,
    // and attack status 0x24. None of the victim SDI counters may advance.
    in.hmnStatus = 0x24;
    in.hmnDamageHitlag = false;
    for (int lag = 5; lag >= 1; lag--)
    {
        in.hmnHitlag = lag;
        in.hmnX += 1.5f;
        in.hmnY += 0.5f;
        stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    }
    in.hmnHitlag = 0;
    in.hmnStatus = 0x00;
    in.hmnActionable = true;
    for (int f = 0; f < 30; f++)
    {
        stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    }

    CHECK_EQ(0u, st.sdiHitCount);
    CHECK_EQ(0u, st.sdiHitlagFrames);
    CHECK(fabsf(st.sdiDispX) < 0.001f);
    CHECK(fabsf(st.sdiDispY) < 0.001f);
    CHECK(!st.sdiEscaped);
    CHECK_EQ(static_cast<int>(kSdiWaitHit), static_cast<int>(st.sdiPhase));
    CHECK_EQ(0u, st.completionCount);
    CHECK_EQ(1u, st.resetCount);
}

namespace {
    ScenarioState* s_savedViewState = NULL;

    void testSavedViewHook(main::Settings& out)
    {
        if (s_savedViewState != NULL)
        {
            projectScenarioSavedView(*s_savedViewState, out.cpu.options, out.comboTrainer);
        }
    }

    void pumpStorageFrames(int count = 4)
    {
        for (int i = 0; i < count; i++)
        {
            storage::onRender(host::fakes::match());
        }
    }

}

TEST(scenario_presets, saved_view_projects_snapshot_and_prevents_preset_leak_to_sd)
{
    host::card::reset();
    bootStorage();

    ScenarioState st;
    scenarioStateInit(st);
    s_savedViewState = &st;
    main::ExtraHooks hooks;
    main::initExtraHooks(hooks);
    hooks.scenarioSavedView = testSavedViewHook;
    CHECK(main::setExtraHooks(&hooks));

    // Establish distinctive persisted user settings and save baseline to SD.
    main::Settings& s = main::settings();
    s.general.cameraMode = 1;
    s.general.moveStaling = 1;
    s.cpu.options = makeCustomCpuOpts();
    s.comboTrainer = makeCustomComboCfg();
    storage::settingsMenuClosed();
    pumpStorageFrames();

    REQUIRE(host::card::has("settings-a.bin"));
    CHECK(!host::card::has("settings-b.bin"));
    u32 seqAfterBaseline = reinterpret_cast<storage::FileHeader*>(host::card::data("settings-a.bin"))->sequence;

    // Activate Combo Lab preset (mutates live cpu.options + comboTrainer).
    applyScenarioConfig(st, makeCfg(kScenarioComboLab), s.cpu.options, s.comboTrainer);
    CHECK(st.snapshotActive);
    CHECK_EQ(1, s.comboTrainer.fixPosition);
    CHECK_EQ(cpu::kBehaviorStand, s.cpu.options.behavior);

    // Closing the menu with only a preset active must NOT trigger an SD write.
    storage::settingsMenuClosed();
    pumpStorageFrames();
    CHECK(!host::card::has("settings-b.bin"));
    CHECK_EQ(seqAfterBaseline,
             reinterpret_cast<storage::FileHeader*>(host::card::data("settings-a.bin"))->sequence);

    // Edit an unrelated persisted user setting while preset is still active and close menu.
    s.general.diDisplay = 1;
    storage::settingsMenuClosed();
    pumpStorageFrames();
    REQUIRE(host::card::has("settings-b.bin"));

    // Reboot from SD: unrelated user edit persisted, preset overrides did NOT leak!
    main::setExtraHooks(NULL);
    s_savedViewState = NULL;
    bootStorage();
    const main::Settings& reloaded = main::settings();
    CHECK_EQ(0, reloaded.general.cameraMode); // cameraMode is session-only
    CHECK_EQ(1, reloaded.general.diDisplay);
    CHECK_EQ(cpu::kBehaviorCrouch, reloaded.cpu.options.behavior);
    CHECK_EQ(cpu::kTdiOutwards, reloaded.cpu.options.tdi);
    CHECK_EQ(cpu::kTechInPlace, reloaded.cpu.options.tech);
    CHECK_EQ(0, reloaded.comboTrainer.fixPosition);
    CHECK_EQ(7, reloaded.comboTrainer.comboTimerAdjustment);
    CHECK_EQ(55, reloaded.comboTrainer.fixedDamage);

    // After Reset Settings (discardScenarioSnapshot), closing menu writes clean defaults.
    s_savedViewState = &st;
    main::setExtraHooks(&hooks);
    discardScenarioSnapshot(st);
    CHECK(!st.snapshotActive);
    main::Settings& afterReset = main::settings();
    afterReset.cpu.options.behavior = cpu::kBehaviorStand;
    afterReset.comboTrainer.comboTimerAdjustment = 0;
    storage::settingsMenuClosed();
    pumpStorageFrames();

    main::setExtraHooks(NULL);
    s_savedViewState = NULL;
    bootStorage();
    CHECK_EQ(cpu::kBehaviorStand, main::settings().cpu.options.behavior);
    CHECK_EQ(0, main::settings().comboTrainer.comboTimerAdjustment);

    storage::detach();
    host::card::reset();
}

TEST(scenario_presets, tightened_spawn_spacings_for_grab_ledgetech_slideoff_and_multihit)
{
    StageGeometry fd = makeFdGeometry();
    StageGeometry bf = makeBattlefieldGeometry();
    ScenarioSpawns sp;

    // Grab Escape: close enough (~6.5u) for short-arm standing grabs (Pikachu, Lucas).
    computeScenarioSpawns(kScenarioGrabDefense, kScenarioSideRight, kMultiHitUpAir, fd, sp);
    CHECK(sp.valid);
    float grabDx = fabsf(sp.cpuX - sp.hmnX);
    CHECK(grabDx >= 5.5f && grabDx <= 7.0f);

    // Ledgetech: CPU spawns right at the ledge lip (4.0 - 6.0u inward for default F-Smash), facing offstage.
    computeScenarioSpawns(kScenarioLedgetech, kScenarioSideRight, kMultiHitUpAir, fd, sp);
    CHECK(sp.valid);
    float rightLipDist = fd.rightLedge.x - sp.cpuX;
    CHECK(rightLipDist >= 3.8f && rightLipDist <= 6.0f);
    CHECK(sp.cpuLr > 0.0f);

    computeScenarioSpawns(kScenarioLedgetech, kScenarioSideLeft, kMultiHitUpAir, fd, sp);
    CHECK(sp.valid);
    float leftLipDist = sp.cpuX - fd.leftLedge.x;
    CHECK(leftLipDist >= 3.8f && leftLipDist <= 6.0f);
    CHECK(sp.cpuLr < 0.0f);

    // Slide-Off: tightened spacing (~8.5 - 9.5u) on both FD floor and Battlefield platform.
    computeScenarioSpawns(kScenarioSlideOff, kScenarioSideRight, kMultiHitUpAir, fd, sp);
    CHECK(sp.valid);
    float slideFdDx = fabsf(sp.cpuX - sp.hmnX);
    CHECK(slideFdDx >= 8.0f && slideFdDx <= 9.6f);

    ScenarioConfig slideOnPlat = makeCfg(kScenarioSlideOff, 1, kScenarioSideRight, kMultiHitUpAir);
    slideOnPlat.slideOffPreset = kSlidePresetCustom;
    slideOnPlat.slideOffAttack = kSlideAtkOnPlatFtilt;
    u32 slideSpRng = 55u;
    computeScenarioSpawnsEx(slideOnPlat, -1, slideSpRng, bf, sp);
    CHECK(sp.valid);
    CHECK(sp.hasPlatform);
    float slideBfDx = fabsf(sp.cpuX - sp.hmnX);
    CHECK(slideBfDx >= 8.0f && slideBfDx <= 9.6f);

    // P+ Multi-Hit SDI: per-move spacing so aerials, rapid jab, and side-B connect cleanly.
    computeScenarioSpawns(kScenarioMultiHitSdi, kScenarioSideRight, kMultiHitUpAir, fd, sp);
    float uairDx = fabsf(sp.cpuX - sp.hmnX);
    CHECK(uairDx >= 4.8f && uairDx <= 6.2f);

    computeScenarioSpawns(kScenarioMultiHitSdi, kScenarioSideRight, kMultiHitDownAir, fd, sp);
    float dairDx = fabsf(sp.cpuX - sp.hmnX);
    CHECK(dairDx >= 4.3f && dairDx <= 5.7f);

    computeScenarioSpawns(kScenarioMultiHitSdi, kScenarioSideRight, kMultiHitRapidJab, fd, sp);
    float jabDx = fabsf(sp.cpuX - sp.hmnX);
    CHECK(jabDx >= 6.3f && jabDx <= 7.7f);

    computeScenarioSpawns(kScenarioMultiHitSdi, kScenarioSideRight, kMultiHitSideB, fd, sp);
    float sideBDx = fabsf(sp.cpuX - sp.hmnX);
    CHECK(sideBDx >= 9.8f && sideBDx <= 11.2f);
}

TEST(scenario_presets, multihit_aerial_cpu_steers_horizontally_and_ledgetech_waits_for_proximity)
{
    ScenarioCpuState cs;
    ScenarioCpuInput ci;
    ScenarioCpuOutput co;

    // Multi-Hit SDI Down Air: jump & airborne frames steer horizontally toward HMN,
    // scaled by dx so CPU does not overshoot, while C-stick frame keeps stickX == 0.
    scenarioCpuStateReset(cs);
    memset(&ci, 0, sizeof(ci));
    ci.preset = kScenarioMultiHitSdi;
    ci.sdiPreset = kSdiPresetCustom;
    ci.multiHitMove = kMultiHitDownAir;
    ci.cpuCanAct = true;
    ci.cpuX = -2.5f;
    ci.hmnX = 2.5f;
    stepScenarioCpu(ci, cs, co);
    CHECK(co.active);
    CHECK_EQ(static_cast<u32>(cpu::button::kJump), co.buttons);
    CHECK(co.stickX > 0.3f);

    // Jump squat continues steering toward HMN.
    ci.cpuCanAct = false;
    ci.cpuAir = false;
    stepScenarioCpu(ci, cs, co);
    CHECK(co.active);
    CHECK(co.stickX > 0.3f);

    // First airborne frame triggers C-stick Down Air with clean vertical stick.
    ci.cpuAir = true;
    stepScenarioCpu(ci, cs, co);
    CHECK(co.active);
    CHECK_EQ(static_cast<u32>(cpu::button::kAttack | cpu::button::kSmash | cpu::button::kCStick), co.buttons);
    CHECK(fabsf(co.stickX) < 0.01f);
    CHECK(co.stickY < -0.9f);

    // Subsequent airborne frames track HMN X (both sides) and taper near zero delta.
    ci.cpuX = -1.0f;
    ci.hmnX = 2.0f;
    stepScenarioCpu(ci, cs, co);
    CHECK(co.active);
    CHECK(co.stickX > 0.2f);

    ci.cpuX = 3.0f;
    ci.hmnX = 0.0f;
    stepScenarioCpu(ci, cs, co);
    CHECK(co.active);
    CHECK(co.stickX < -0.2f);

    ci.cpuX = 2.0f;
    ci.hmnX = 2.1f;
    stepScenarioCpu(ci, cs, co);
    CHECK(co.active);
    CHECK(fabsf(co.stickX) < 0.2f);

    // Multi-Hit SDI Up Air: short-hop steers toward HMN and delays C-stick Up slightly
    // after takeoff so rising/falling arcs hit grounded short and tall fighters alike.
    scenarioCpuStateReset(cs);
    memset(&ci, 0, sizeof(ci));
    ci.preset = kScenarioMultiHitSdi;
    ci.sdiPreset = kSdiPresetCustom;
    ci.multiHitMove = kMultiHitUpAir;
    ci.cpuCanAct = true;
    ci.cpuX = -2.75f;
    ci.hmnX = 2.75f;
    stepScenarioCpu(ci, cs, co);
    CHECK_EQ(static_cast<u32>(cpu::button::kJump), co.buttons);
    CHECK(co.stickX > 0.3f);

    ci.cpuCanAct = false;
    ci.cpuAir = true;
    bool firedUpAir = false;
    for (int f = 0; f < 10; f++)
    {
        stepScenarioCpu(ci, cs, co);
        if ((co.buttons & cpu::button::kCStick) != 0)
        {
            CHECK(fabsf(co.stickX) < 0.01f);
            CHECK(co.stickY > 0.9f);
            firedUpAir = true;
            break;
        }
        CHECK(co.stickX > 0.3f);
    }
    CHECK(firedUpAir);

    // Ledgetech Timed Swing: CPU waits while HMN is still at far spawn offset (13.5u out, -12u low)
    // and throws dtilt as soon as HMN enters ledge recovery proximity.
    scenarioCpuStateReset(cs);
    memset(&ci, 0, sizeof(ci));
    ci.preset = kScenarioLedgetech;
    ci.ledgetechPreset = kLtBelowCustom;
    ci.ledgetechAttack = kLtAtkDtilt;
    ci.leniency = ui::pages::kLeniencyNormal;
    ci.ledgetechTiming = kLtTimeTimed;
    ci.cpuCanAct = true;
    ci.cpuLr = 1.0f;
    ci.cpuX = 81.0f;
    ci.cpuY = 0.0f;
    ci.hmnX = 94.5f;
    ci.hmnY = -12.0f;
    ci.hmnAir = true;
    stepScenarioCpu(ci, cs, co);
    CHECK(!co.active);

    ci.hmnX = 90.0f;
    ci.hmnY = -8.0f;
    stepScenarioCpu(ci, cs, co);
    CHECK(co.active);
    CHECK_EQ(static_cast<u32>(cpu::button::kAttack), co.buttons);
    CHECK(co.stickY < -0.3f);
}

TEST(scenario_presets, proactive_blastzone_reset_and_defer_warp_while_dead)
{
    StageGeometry bf = makeBattlefieldGeometry();
    cpu::CpuOptions cpuOpts = makeCustomCpuOpts();
    main::ComboTrainerSettings comboCfg = makeCustomComboCfg();
    ScenarioState st;
    scenarioStateInit(st);
    ScenarioStepInput in = makeIdleInput(bf);
    ScenarioStepAction act;

    // Activate Ledgetech on Battlefield (bottom blast zone = -108.0).
    stepScenario(st, makeCfg(kScenarioLedgetech), in, cpuOpts, comboCfg, act);
    CHECK(act.warpHmn);
    CHECK_EQ(1u, st.resetCount);

    // 1-frame noclip restore while HMN falls safely above guard threshold.
    in.hmnAir = true;
    in.hmnStatus = 0x0E; // Fall
    in.hmnX = 77.4f;
    in.hmnY = -40.0f;
    stepScenario(st, makeCfg(kScenarioLedgetech), in, cpuOpts, comboCfg, act);
    CHECK(!act.warpHmn);

    // HMN approaches bottom blast zone (-82.0 < -108.0 + 28.0): reset proactively
    // BEFORE crossing the blast zone (hmnOutOfPlay is still false).
    in.hmnY = -82.0f;
    stepScenario(st, makeCfg(kScenarioLedgetech), in, cpuOpts, comboCfg, act);
    CHECK(act.warpHmn);
    CHECK_EQ(2u, st.resetCount);

    // Switching presets while HMN is already in Dead (0xBD) or Standby (0x10B)
    // must defer the warp until Rebirth (0xBE) so no residual KO respawn timer fires later.
    in.hmnStatus = 0xBD; // kStatusDead
    in.hmnOutOfPlay = true;
    stepScenario(st, makeCfg(kScenarioGrabDefense), in, cpuOpts, comboCfg, act);
    CHECK(!act.warpHmn);
    CHECK(st.pendingReset);

    in.hmnStatus = 0x10B; // kStatusStandby
    stepScenario(st, makeCfg(kScenarioGrabDefense), in, cpuOpts, comboCfg, act);
    CHECK(!act.warpHmn);
    CHECK(st.pendingReset);

    in.hmnStatus = 0xBE; // kStatusRebirth
    stepScenario(st, makeCfg(kScenarioGrabDefense), in, cpuOpts, comboCfg, act);
    CHECK(act.warpHmn);
    CHECK(!st.pendingReset);
    CHECK_EQ(3u, st.resetCount);
}

TEST(scenario_presets, slideoff_temporarily_sets_tumble_percent_and_restores_without_sd_leak)
{
    StageGeometry fd = makeFdGeometry();
    cpu::CpuOptions cpuOpts = makeCustomCpuOpts();
    main::ComboTrainerSettings comboCfg = makeCustomComboCfg();
    main::GeneralSettings gen;
    memset(&gen, 0, sizeof(gen));
    gen.playerPercent = 12;
    gen.lockPlayerPercent = 0;

    ScenarioState st;
    scenarioStateInit(st);
    ScenarioStepInput in = makeIdleInput(fd);
    ScenarioStepAction act;

    // Activating Slide-Off below 75% sets playerPercent = 95, lockPlayerPercent = 1,
    // and requests applyHmnPercent so live HMN tumbles immediately on Frame 1.
    stepScenario(st, makeCfg(kScenarioSlideOff), in, cpuOpts, comboCfg, act, &gen);
    CHECK(st.snapshotActive);
    CHECK_EQ(95, static_cast<int>(gen.playerPercent));
    CHECK_EQ(1, static_cast<int>(gen.lockPlayerPercent));
    CHECK(act.applyHmnPercent);

    // Saved-settings view projects back the original pre-preset damage & lock flag.
    cpu::CpuOptions projCpu = cpuOpts;
    main::ComboTrainerSettings projCombo = comboCfg;
    main::GeneralSettings projGen = gen;
    projectScenarioSavedView(st, projCpu, projCombo, &projGen);
    CHECK_EQ(12, static_cast<int>(projGen.playerPercent));
    CHECK_EQ(0, static_cast<int>(projGen.lockPlayerPercent));

    // Switching Slide-Off -> Grab Escape restores original playerPercent & lock flag.
    stepScenario(st, makeCfg(kScenarioGrabDefense), in, cpuOpts, comboCfg, act, &gen);
    CHECK_EQ(12, static_cast<int>(gen.playerPercent));
    CHECK_EQ(0, static_cast<int>(gen.lockPlayerPercent));
    CHECK(act.applyHmnPercent);

    // Switching back to Slide-Off -> Off also restores bit-for-bit.
    stepScenario(st, makeCfg(kScenarioSlideOff), in, cpuOpts, comboCfg, act, &gen);
    CHECK_EQ(95, static_cast<int>(gen.playerPercent));
    CHECK_EQ(1, static_cast<int>(gen.lockPlayerPercent));
    stepScenario(st, makeCfg(kScenarioOff), in, cpuOpts, comboCfg, act, &gen);
    CHECK(!st.snapshotActive);
    CHECK_EQ(12, static_cast<int>(gen.playerPercent));
    CHECK_EQ(0, static_cast<int>(gen.lockPlayerPercent));
    CHECK(act.applyHmnPercent);

    // If user already set >= 75%, Custom Slide-Off preserves their chosen percent.
    gen.playerPercent = 80;
    gen.lockPlayerPercent = 1;
    ScenarioConfig slideCustom = makeCfg(kScenarioSlideOff);
    slideCustom.slideOffPreset = kSlidePresetCustom;
    stepScenario(st, slideCustom, in, cpuOpts, comboCfg, act, &gen);
    CHECK_EQ(80, static_cast<int>(gen.playerPercent));
    CHECK_EQ(1, static_cast<int>(gen.lockPlayerPercent));
    CHECK(!act.applyHmnPercent);
    restoreScenarioSnapshot(st, cpuOpts, comboCfg, &gen);
    CHECK_EQ(80, static_cast<int>(gen.playerPercent));
    CHECK_EQ(1, static_cast<int>(gen.lockPlayerPercent));
}

TEST(scenario_presets, techchase_resets_on_air_escape_but_keeps_platform_tumble_intact)
{
    StageGeometry bf = makeBattlefieldGeometry();
    cpu::CpuOptions cpuOpts = makeCustomCpuOpts();
    main::ComboTrainerSettings comboCfg = makeCustomComboCfg();
    ScenarioState st;
    scenarioStateInit(st);
    ScenarioStepInput in = makeIdleInput(bf);
    ScenarioStepAction act;

    stepScenario(st, makeCfg(kScenarioTechchase), in, cpuOpts, comboCfg, act);
    CHECK_EQ(1u, st.resetCount);

    // CPU is launched into tumble (DamageFly 0x45) onto a platform: must engage
    // techchase WITHOUT advancing graceFrames while tumbling!
    in.cpuAir = true;
    in.cpuStatus = 0x45; // DamageFly
    in.cpuHitstun = 15;
    in.cpuActionable = false;
    for (int f = 0; f < 50; f++)
    {
        stepScenario(st, makeCfg(kScenarioTechchase), in, cpuOpts, comboCfg, act);
        CHECK(!act.warpCpu);
        CHECK_EQ(0u, static_cast<u32>(st.graceFrames));
    }
    // Even after hitstun ends while still in DamageFall (0x49) heading to platform:
    in.cpuHitstun = 0;
    in.cpuStatus = 0x49; // DamageFall
    for (int f = 0; f < 50; f++)
    {
        stepScenario(st, makeCfg(kScenarioTechchase), in, cpuOpts, comboCfg, act);
        CHECK(!act.warpCpu);
        CHECK_EQ(0u, static_cast<u32>(st.graceFrames));
    }

    // Now CPU jumps out into the air (JumpAerial 0x0C, hitstun == 0): MUST auto-reset!
    in.cpuStatus = 0x0C; // JumpAerial
    in.cpuActionable = true;
    for (int f = 0; f < 50 && !act.warpCpu; f++)
    {
        stepScenario(st, makeCfg(kScenarioTechchase), in, cpuOpts, comboCfg, act);
    }
    CHECK(act.warpCpu);
    CHECK_EQ(2u, st.resetCount);
}

TEST(scenario_presets, edgeguard_side_control_ledgetech_options_shield_drop_and_44_fighter_multihit)
{
    StageGeometry bf = makeBattlefieldGeometry();
    StageGeometry ps2 = bf;
    ps2.platformCount = 2; // Left + Right only, no Top platform

    // 1. Edgeguard sampleRecoveryCandidate respects explicit Right (0) vs Left (1) vs Random (2).
    u32 rng = 12345u;
    for (int i = 0; i < 20; i++)
    {
        float x = 0.0f, y = 0.0f;
        CHECK(sampleRecoveryCandidate(bf, rng, x, y, kScenarioSideRight));
        CHECK(x > bf.rightLedge.x);
        CHECK(sampleRecoveryCandidate(bf, rng, x, y, kScenarioSideLeft));
        CHECK(x < bf.leftLedge.x);
    }

    // 2. Shield Pressure / OoS counter indices match exact kCounterShield labels!
    CHECK(strcmp(ui::pages::kCounterShield[resolveOosCounterShield(kOosGrab)], "Grab") == 0);
    CHECK(strcmp(ui::pages::kCounterShield[resolveOosCounterShield(kOosUpB)], "Up B") == 0);
    CHECK(strcmp(ui::pages::kCounterShield[resolveOosCounterShield(kOosSpotdodge)], "Spotdodge") == 0);
    CHECK(strcmp(ui::pages::kCounterShield[resolveOosCounterShield(kOosRollAway)], "Roll Away") == 0);
    CHECK(strcmp(ui::pages::kCounterShield[resolveOosCounterShield(kOosShNair)], "SH Nair") == 0);
    CHECK(strcmp(ui::pages::kCounterShield[resolveOosCounterShield(kOosWavedash)], "Wavedash Away") == 0);
    CHECK(strcmp(ui::pages::kCounterShield[resolveOosCounterShield(kOosRandom)], "Random") == 0);

    // 3. Shield Drop Platform (Left / Right / Top) + PS2 absent-Top fallback + Under/Close/Far spacing + Facing.
    ScenarioConfig sd = makeCfg(kScenarioShieldDrop);
    sd.shieldDropPlat = kSdPlatTop;
    sd.shieldDropSpacing = kSdSpaceUnder;
    sd.shieldDropFacing = kSdFaceAway;
    ScenarioSpawns sp;
    computeScenarioSpawnsEx(sd, -1, rng, bf, sp);
    CHECK(sp.hasPlatform);
    CHECK_EQ(static_cast<u8>(kPlatSlotTop), sp.resolvedPlatformSlot);
    CHECK(fabsf(sp.hmnY - 54.4f) < 0.1f);
    CHECK(fabsf(sp.cpuX - sp.hmnX) < 0.1f); // Directly Under!

    // On 2-platform stage (no Top), requesting Top cleanly falls back to Left!
    computeScenarioSpawnsEx(sd, -1, rng, ps2, sp);
    CHECK(sp.hasPlatform);
    CHECK_EQ(static_cast<u8>(kPlatSlotLeft), sp.resolvedPlatformSlot);

    // 4. Ledgetech 4 Spawn Positions + Double Jump Spent + CPU Edgeguard attacks.
    ScenarioConfig lt = makeCfg(kScenarioLedgetech);
    lt.ledgetechSpawn = kLtSpawnDeepLow;
    lt.ledgetechDj = kLtDjSpent;
    computeScenarioSpawnsEx(lt, -1, rng, bf, sp);
    CHECK(sp.hmnFalling);
    CHECK(sp.hmnY < bf.rightLedge.y - 30.0f);
    lt.ledgetechSpawn = kLtSpawnHigh;
    computeScenarioSpawnsEx(lt, -1, rng, bf, sp);
    CHECK(sp.hmnY > bf.rightLedge.y + 5.0f);
    lt.ledgetechSpawn = kLtSpawnFarOut;
    computeScenarioSpawnsEx(lt, -1, rng, bf, sp);
    CHECK(sp.hmnX > bf.rightLedge.x + 20.0f);

    // 5. Complete P+ 3.2.1 Multi-Hit SDI Auto table key matchups!
    CHECK_EQ(static_cast<u8>(kMultiHitNair), bestMultiHitMoveForFighter(0x1F));  // Ivysaur -> Nair
    CHECK_EQ(static_cast<u8>(kMultiHitUpB), bestMultiHitMoveForFighter(0x15));   // Wario -> Up B
    CHECK_EQ(static_cast<u8>(kMultiHitSideB), bestMultiHitMoveForFighter(0x16)); // Meta Knight -> Side B
    CHECK_EQ(static_cast<u8>(kMultiHitDownAir), bestMultiHitMoveForFighter(0x06)); // Fox -> Dair
    CHECK_EQ(static_cast<u8>(kMultiHitNair), bestMultiHitMoveForFighter(0x1A));  // Lucas -> Nair
    CHECK_EQ(static_cast<u8>(kMultiHitFair), bestMultiHitMoveForFighter(0x07));  // Pikachu -> Fair
    CHECK_EQ(static_cast<u8>(kMultiHitFair), bestMultiHitMoveForFighter(0x03));  // Samus -> Fair (4 waves, 4-7f HL)
    CHECK_EQ(static_cast<u8>(kMultiHitDownAir), bestMultiHitMoveForFighter(0x0C)); // Peach -> Dair
    CHECK_EQ(static_cast<u8>(kMultiHitNair), bestMultiHitMoveForFighter(0x26));  // Mewtwo -> Nair
    CHECK_EQ(static_cast<u8>(kMultiHitDownB), bestMultiHitMoveForFighter(0x08)); // Luigi -> Down B
    CHECK_EQ(static_cast<u8>(kMultiHitRapidJab), bestMultiHitMoveForFighter(0x0E)); // Sheik -> Rapid Jab
    CHECK_EQ(static_cast<u8>(kMultiHitSideB), bestMultiHitMoveForFighter(0x18)); // ZSS -> Side B (Plasma Whip)
    CHECK_EQ(static_cast<u8>(kMultiHitFair), bestMultiHitMoveForFighter(0x02));  // Link -> Fair (2-hit)

    // Verify Auto resolves and fires Up B for Wario (0x15) and Nair for Ivysaur (0x1F).
    ScenarioCpuState cs;
    ScenarioCpuInput ci;
    ScenarioCpuOutput co;
    scenarioCpuStateReset(cs);
    memset(&ci, 0, sizeof(ci));
    ci.preset = kScenarioMultiHitSdi;
    ci.sdiPreset = kSdiPresetCustom;
    ci.multiHitMove = kMultiHitAuto;
    ci.cpuFtKind = 0x15; // Wario -> Up B
    ci.cpuCanAct = true;
    ci.cpuLr = 1.0f;
    ci.cpuX = -2.5f;
    ci.hmnX = 2.5f;
    stepScenarioCpu(ci, cs, co);
    CHECK(co.active);
    CHECK_EQ(static_cast<u32>(cpu::button::kSpecial), co.buttons);
    CHECK(co.stickY > 0.9f);

    scenarioCpuStateReset(cs);
    ci.cpuFtKind = 0x1F; // Ivysaur -> Nair (jump then neutral A in air)
    stepScenarioCpu(ci, cs, co);
    CHECK(co.active);
    CHECK_EQ(static_cast<u32>(cpu::button::kJump), co.buttons);
    ci.cpuAir = true;
    ci.cpuCanAct = false;
    stepScenarioCpu(ci, cs, co);
    CHECK_EQ(static_cast<u32>(cpu::button::kAttack), co.buttons);
    CHECK(fabsf(co.stickX) < 0.01f && fabsf(co.stickY) < 0.01f);

    // 6. Unified Shield Pressure / OoS auto-resets after CPU Up-B returns to Guard.
    ScenarioState stOos;
    scenarioStateInit(stOos);
    ScenarioConfig oosCfg = makeCfg(kScenarioShieldPressure);
    oosCfg.oosAction = kOosUpB;
    cpu::CpuOptions oosCpu = makeCustomCpuOpts();
    main::ComboTrainerSettings oosCombo = makeCustomComboCfg();
    ScenarioStepInput oosIn = makeIdleInput(bf);
    ScenarioStepAction oosAct;
    stepScenario(stOos, oosCfg, oosIn, oosCpu, oosCombo, oosAct); // initial warp
    CHECK_EQ(1u, stOos.resetCount);
    oosIn.cpuStatus = 0x1D; // GuardDamage
    oosIn.cpuShieldStun = 6;
    stepScenario(stOos, oosCfg, oosIn, oosCpu, oosCombo, oosAct);
    oosIn.cpuStatus = 0x114; // SpecialHi (Up B OoS)
    oosIn.cpuShieldStun = 0;
    stepScenario(stOos, oosCfg, oosIn, oosCpu, oosCombo, oosAct);
    CHECK(stOos.spOffCpuActedOos);
    oosIn.cpuStatus = 0x1B; // Back in Guard (Behavior Shield)
    for (int f = 0; f < 40 && !oosAct.warpHmn; f++)
    {
        stepScenario(stOos, oosCfg, oosIn, oosCpu, oosCombo, oosAct);
    }
    CHECK(oosAct.warpHmn);
    CHECK_EQ(2u, stOos.resetCount);
}

TEST(scenario_presets, grab_defense_cpu_approach_delay_hold_throw_and_yoshi)
{
    // 1. CPU approach + 40..99f randomized pre-grab delay + Hold (zero pummel) vs Throw.
    ScenarioCpuState cs;
    ScenarioCpuInput ci;
    ScenarioCpuOutput co;
    scenarioCpuStateReset(cs);
    memset(&ci, 0, sizeof(ci));
    ci.preset = kScenarioGrabDefense;
    ci.grabAction = kGrabActHold;
    ci.cpuCanAct = true;
    ci.cpuX = 12.0f;
    ci.hmnX = -12.0f;
    ci.cpuLr = -1.0f;

    // First frame sets a randomized 15..40f delay and does not grab immediately.
    ci.rng = 12345u;
    stepScenarioCpu(ci, cs, co);
    CHECK(co.active);
    CHECK_EQ(0u, co.buttons);
    CHECK(cs.delay >= 15 && cs.delay <= 40);

    // While counting down delay, CPU stays neutral/non-grabbing.
    int delay = cs.delay;
    for (int f = 1; f < delay; f++)
    {
        stepScenarioCpu(ci, cs, co);
        CHECK_EQ(0u, co.buttons);
    }

    // Once delay finishes and far (>5.5u), CPU approaches toward P1.
    stepScenarioCpu(ci, cs, co);
    CHECK(co.stickX < -0.5f && co.buttons == 0);

    // Within tight grab range (<=5.5u) facing P1: presses Grab (Guard | Attack).
    ci.cpuX = -7.0f;
    ci.hmnX = -12.0f;
    stepScenarioCpu(ci, cs, co);
    CHECK((co.buttons & (cpu::button::kGuard | cpu::button::kAttack)) == (cpu::button::kGuard | cpu::button::kAttack));

    // In Hold mode while CPU holds P1 (CatchWait 0x39): zero buttons/stick (no pummel!).
    ci.cpuStatus = 0x39;
    stepScenarioCpu(ci, cs, co);
    CHECK(co.active && co.buttons == 0 && fabsf(co.stickX) < 0.01f && fabsf(co.stickY) < 0.01f);

    // In U-Throw mode during CatchWait after brief hold: inputs stickY = +1.0f.
    ci.grabAction = kGrabActUThrow;
    cs.timer = 10;
    stepScenarioCpu(ci, cs, co);
    CHECK(co.stickY > 0.9f);

    // In Stand mode (P1 Grabs CPU): CPU driver stays inactive.
    ci.grabAction = kGrabActStand;
    stepScenarioCpu(ci, cs, co);
    CHECK(!co.active);

    // 2. Grab Defense tracks P1 grabbed (including Yoshi tongue 0x107..0x10A) and resets on escape.
    StageGeometry fd = makeFdGeometry();
    cpu::CpuOptions cpuOpts = makeCustomCpuOpts();
    main::ComboTrainerSettings comboCfg = makeCustomComboCfg();
    main::GeneralSettings gen;
    main::CpuSettings cpuSet;
    main::OsdSettings osd;
    memset(&gen, 0, sizeof(gen));
    memset(&cpuSet, 0, sizeof(cpuSet));
    memset(&osd, 0, sizeof(osd));
    ScenarioState st;
    scenarioStateInit(st);
    ScenarioConfig gCfg = makeCfg(kScenarioGrabDefense);
    gCfg.grabAction = kGrabActHold;
    gCfg.grabPctMode = kGrabPctRandom;
    applyScenarioConfig(st, gCfg, cpuOpts, comboCfg, &gen, &cpuSet, &osd);
    // J1/S4: Grab Defense leaves Home Lab s.osd.grabBreakout untouched and relies on Suggested OSDs.
    CHECK_EQ(0, static_cast<int>(osd.grabBreakout));
    {
        main::Settings gs;
        memset(&gs, 0, sizeof(gs));
        gs.osd.suggestedOsds = 1;
        CHECK((ui::effectiveOsdMask(gs, drills::kDrillNone, kScenarioGrabDefense) & ui::kSugGrabBreakout) != 0u);
        CHECK_EQ(static_cast<int>(ui::kOsdDispAuto),
                 static_cast<int>(ui::osdDisplayState(gs, drills::kDrillNone, kScenarioGrabDefense, 17)));
        gs.osd.suggestedOsds = 0;
        CHECK_EQ(0u, ui::effectiveOsdMask(gs, drills::kDrillNone, kScenarioGrabDefense) & ui::kSugGrabBreakout);
    }

    ScenarioStepInput in = makeIdleInput(fd);
    ScenarioStepAction act;
    stepScenario(st, gCfg, in, cpuOpts, comboCfg, act); // initial warp
    in.hmnStatus = 0x108; // Yoshi SwallowCapture
    stepScenario(st, gCfg, in, cpuOpts, comboCfg, act);
    CHECK_EQ(1u, st.grabEscapeFrames);
    in.hmnStatus = 0x00; // escaped
    stepScenario(st, gCfg, in, cpuOpts, comboCfg, act);
    CHECK(st.sawGrabEscape);
    CHECK_EQ(1u, st.completionCount);

    // J5: reapplyActiveScenarioOverrides restores overridden CPU/General settings even if cfg is unchanged.
    cpuOpts.grabEscape = cpu::kMashHigh;
    reapplyActiveScenarioOverrides(st, gCfg, cpuOpts, comboCfg, &gen, &cpuSet, &osd);
    CHECK_EQ(static_cast<int>(cpu::kMashNone), static_cast<int>(cpuOpts.grabEscape));

    // Restore snapshot keeps osd.grabBreakout at 0.
    restoreScenarioSnapshot(st, cpuOpts, comboCfg, &gen, &cpuSet, &osd);
    CHECK_EQ(0, static_cast<int>(osd.grabBreakout));
}

TEST(scenario_presets, techchase_platforms_tumble_drop_timing_streak_and_inline_invis)
{
    StageGeometry bf = makeBattlefieldGeometry();
    // 1. Dynamic platform sorting: lowest-first, left-to-right (BF: Left -> Right -> Top).
    StagePlatform sorted[kMaxStagePlatforms];
    int nPlats = sortPlatformsLowestLeftToRight(bf, sorted);
    CHECK_EQ(3, nPlats);
    CHECK(sorted[0].leftX < 0.0f && fabsf(sorted[0].y - 27.2f) < 0.1f);
    CHECK(sorted[1].leftX > 0.0f && fabsf(sorted[1].y - 27.2f) < 0.1f);
    CHECK(fabsf(sorted[2].y - 54.4f) < 0.1f);

    // Position stepping cycles Ground -> Platform 1 -> 2 -> 3 -> Ground cleanly.
    CHECK_EQ(1, static_cast<int>(stepTechPosition(0, 3, 1)));
    CHECK_EQ(3, static_cast<int>(stepTechPosition(0, 3, -1)));
    CHECK_EQ(0, static_cast<int>(stepTechPosition(3, 3, 1)));
    CHECK_EQ(0, static_cast<int>(stepTechPosition(0, 0, 1)));

    // 2. Tumble Drop spawns CPU airborne in DamageFall above ground or chosen platform.
    ScenarioConfig tc = makeCfg(kScenarioTechchase);
    tc.techSetup = kTechSetupTumbleDrop;
    tc.techPosition = 2; // BF right side platform
    tc.techEscape = kTechEscIntangFlash;
    tc.techInvisMode = main::kTechInvisFlash;
    tc.techInvisDelay = 2;
    tc.techSound = 1;
    tc.techPreDrift = main::kPreTechDriftAwayTech;
    tc.techTdi = kTechTdiSurvival;
    u32 rng = 777u;
    ScenarioSpawns sp;
    computeScenarioSpawnsEx(tc, -1, rng, bf, sp);
    CHECK(sp.valid && sp.hasPlatform && sp.cpuFalling && sp.cpuTumbleDrop);
    CHECK_EQ(2, static_cast<int>(sp.resolvedTechPos));
    CHECK(sp.cpuY > 40.0f); // above right platform (27.2 + 18)
    CHECK(fabsf(sp.hmnY) < 0.1f);

    // Inline Tech Invisibility / Pre-Tech Drift / Launch DI snapshot & restore without leak.
    ScenarioState st;
    scenarioStateInit(st);
    cpu::CpuOptions cpuOpts = makeCustomCpuOpts();
    main::ComboTrainerSettings comboCfg = makeCustomComboCfg();
    main::TechInvisSettings invis = {main::kTechInvisOff, 0, main::kPreTechDriftOff, 0};
    applyScenarioConfig(st, tc, cpuOpts, comboCfg, NULL, NULL, NULL, &invis);
    CHECK_EQ(static_cast<int>(main::kTechInvisFlash), static_cast<int>(invis.mode));
    CHECK_EQ(2, static_cast<int>(invis.delay));
    CHECK_EQ(static_cast<int>(main::kPreTechDriftAwayTech), static_cast<int>(invis.preTechDrift));
    CHECK_EQ(1, static_cast<int>(cpuOpts.techSound));
    CHECK_EQ(cpu::kTdiSurvival, cpuOpts.tdi);
    CHECK_EQ(0, cpuOpts.counterGround); // Intangible Flash leaves counterGround passive

    // Counter escape responses map cleanly to exact kCounterGround indices.
    CHECK(strcmp(ui::pages::kCounterGround[resolveTechEscapeCounter(kTechEscSpotdodge)], "Spotdodge") == 0);
    CHECK(strcmp(ui::pages::kCounterGround[resolveTechEscapeCounter(kTechEscJab)], "Jab") == 0);
    CHECK(strcmp(ui::pages::kCounterGround[resolveTechEscapeCounter(kTechEscJump)], "Short Hop") == 0);
    CHECK(strcmp(ui::pages::kCounterGround[resolveTechEscapeCounter(kTechEscShield)], "Shield") == 0);
    CHECK(strcmp(ui::pages::kCounterGround[resolveTechEscapeCounter(kTechEscRoll)], "Roll Random") == 0);

    // 3. True cover via launching airborne hit (DamageFly 0x45, cpuAir = true) increments
    //    streak/best + computes Reaction Frame; missed-tech knockdown cover leaves REACT = -1;
    //    late cover triggers Intangible Flash + resets streak.
    ScenarioStepInput in = makeIdleInput(bf);
    in.cpuTechDist = 4; // Fox distinguishable frame 4
    ScenarioStepAction act;
    stepScenario(st, tc, in, cpuOpts, comboCfg, act, NULL, NULL, NULL, &invis); // initial warp
    in.cpuStatus = 0x60; // Passive tech for 20 frames
    for (int f = 0; f < 20; f++)
    {
        stepScenario(st, tc, in, cpuOpts, comboCfg, act, NULL, NULL, NULL, &invis);
    }
    // P1 hits CPU cleanly with a launching move (DamageFly 0x45, cpuAir = true) -> COVER, REACT = 16f, STREAK = 1!
    in.cpuStatus = 0x45;
    in.cpuAir = true;
    in.cpuHitstun = 14;
    stepScenario(st, tc, in, cpuOpts, comboCfg, act, NULL, NULL, NULL, &invis);
    CHECK_EQ(static_cast<int>(kTechResCover), static_cast<int>(st.techResult));
    CHECK_EQ(16, static_cast<int>(st.techReactionFrames));
    CHECK_EQ(1, static_cast<int>(st.techStreak));
    CHECK_EQ(1, static_cast<int>(st.techBest));

    // Missed-tech knockdown (Down_Wait 0x4D -> Down_Stand 0x4F) covered by airborne launch:
    // increments streak to 2 and keeps techReactionFrames == -1 (never corrupted by Down frames).
    requestScenarioManualReset(st);
    in.cpuAir = false;
    in.cpuHitstun = 0;
    in.cpuStatus = 0x00;
    stepScenario(st, tc, in, cpuOpts, comboCfg, act, NULL, NULL, NULL, &invis); // warp
    in.cpuStatus = 0x4D; // Down_Wait for 12 frames
    for (int f = 0; f < 12; f++)
    {
        stepScenario(st, tc, in, cpuOpts, comboCfg, act, NULL, NULL, NULL, &invis);
    }
    in.cpuStatus = 0x45;
    in.cpuAir = true;
    in.cpuHitstun = 14;
    stepScenario(st, tc, in, cpuOpts, comboCfg, act, NULL, NULL, NULL, &invis);
    CHECK_EQ(static_cast<int>(kTechResCover), static_cast<int>(st.techResult));
    CHECK_EQ(-1, static_cast<int>(st.techReactionFrames));
    CHECK_EQ(2, static_cast<int>(st.techStreak));
    CHECK_EQ(2, static_cast<int>(st.techBest));

    // Next tech: P1 is 3 frames late -> triggers techFlashCpu on frame 1 actionable, records 3f Late, resets streak!
    requestScenarioManualReset(st);
    in.cpuAir = false;
    in.cpuHitstun = 0;
    in.cpuStatus = 0x00;
    stepScenario(st, tc, in, cpuOpts, comboCfg, act, NULL, NULL, NULL, &invis); // warp
    in.cpuStatus = 0x61; // Passive_Fb
    stepScenario(st, tc, in, cpuOpts, comboCfg, act, NULL, NULL, NULL, &invis);
    in.cpuStatus = 0x00; // Wait (actionable)
    stepScenario(st, tc, in, cpuOpts, comboCfg, act, NULL, NULL, NULL, &invis);
    CHECK(act.techFlashCpu);
    stepScenario(st, tc, in, cpuOpts, comboCfg, act, NULL, NULL, NULL, &invis);
    in.hmnStatus = 0x24; // Attack (3rd actionable frame)
    stepScenario(st, tc, in, cpuOpts, comboCfg, act, NULL, NULL, NULL, &invis);
    CHECK_EQ(static_cast<int>(kTechResLate), static_cast<int>(st.techResult));
    CHECK_EQ(3, static_cast<int>(st.techDeltaFrames));
    CHECK_EQ(0, static_cast<int>(st.techStreak));
    CHECK_EQ(2, static_cast<int>(st.techBest)); // best preserved!

    // Missed-tech Down_Wait (25f) -> Down_Roll with 7 live intangible frames left:
    // P1 swings while cpuIntangible is true -> exact delta is 7f Early (NOT clamped 21-26 = 1!).
    requestScenarioManualReset(st);
    in.cpuAir = false;
    in.cpuHitstun = 0;
    in.cpuStatus = 0x00;
    in.hmnStatus = 0x00;
    in.cpuIntangible = false;
    stepScenario(st, tc, in, cpuOpts, comboCfg, act, NULL, NULL, NULL, &invis); // warp
    in.cpuStatus = 0x4D; // Down_Wait for 25 frames
    for (int f = 0; f < 25; f++)
    {
        stepScenario(st, tc, in, cpuOpts, comboCfg, act, NULL, NULL, NULL, &invis);
    }
    in.cpuStatus = 0x51; // Down_Roll (intangible for 7 frames, then 3 vulnerable)
    in.cpuIntangible = true;
    in.hmnStatus = 0x24; // P1 active hitbox on frame 1 of Down_Roll!
    in.hmnAttackActive = true;
    stepScenario(st, tc, in, cpuOpts, comboCfg, act, NULL, NULL, NULL, &invis);
    in.hmnAttackActive = false;
    for (int f = 1; f < 7; f++)
    {
        stepScenario(st, tc, in, cpuOpts, comboCfg, act, NULL, NULL, NULL, &invis);
    }
    in.cpuIntangible = false;
    for (int f = 0; f < 3; f++)
    {
        stepScenario(st, tc, in, cpuOpts, comboCfg, act, NULL, NULL, NULL, &invis);
    }
    in.cpuStatus = 0x00; // Wait -> grace expires -> records kTechResEarly = 7f!
    in.hmnStatus = 0x00;
    for (int f = 0; f < 50 && !act.warpCpu; f++)
    {
        stepScenario(st, tc, in, cpuOpts, comboCfg, act, NULL, NULL, NULL, &invis);
    }
    CHECK(act.warpCpu);
    CHECK_EQ(static_cast<int>(kTechResEarly), static_cast<int>(st.techResult));
    CHECK_EQ(7, static_cast<int>(st.techDeltaFrames));

    // Restore snapshot restores TechInvisSettings byte-for-byte.
    restoreScenarioSnapshot(st, cpuOpts, comboCfg, NULL, NULL, NULL, &invis);
    CHECK_EQ(static_cast<int>(main::kTechInvisOff), static_cast<int>(invis.mode));
    CHECK_EQ(0, static_cast<int>(invis.delay));
    CHECK_EQ(static_cast<int>(main::kPreTechDriftOff), static_cast<int>(invis.preTechDrift));
}

TEST(scenario_presets, edgeguard_ledgetech_shield_defense_shield_drop_and_underplat_slideoff)
{
    StageGeometry bf = makeBattlefieldGeometry();
    u32 rng = 2468u;

    // 1. Edgeguard Knockback Launch speeds scale Weak < Normal < Strong, and Offstage Spawn honors Mid/Deep/High.
    EdgeguardLaunchParams w, n, s;
    computeEdgeguardLaunch(kEgStrWeak, bf.rightLedge, 1.0f, rng, w);
    computeEdgeguardLaunch(kEgStrNormal, bf.rightLedge, 1.0f, rng, n);
    computeEdgeguardLaunch(kEgStrStrong, bf.rightLedge, 1.0f, rng, s);
    CHECK(w.speed < n.speed && n.speed < s.speed);
    CHECK(w.kbX > 0.0f && w.kbY > 0.0f);
    CHECK(w.hitstun < n.hitstun && n.hitstun < s.hitstun);

    float dx = 0.0f, dy = 0.0f, hx = 0.0f, hy = 0.0f;
    CHECK(sampleEdgeguardSpawn(bf, kEgDistDeep, kScenarioSideRight, rng, dx, dy));
    CHECK(sampleEdgeguardSpawn(bf, kEgDistHigh, kScenarioSideRight, rng, hx, hy));
    CHECK(dy < bf.rightLedge.y - 10.0f);
    CHECK(hy > bf.rightLedge.y + 10.0f);

    // 2. Ledgetech Revival Platform + Hold Active predicate + Down Smash default spacing.
    ScenarioConfig lt = makeCfg(kScenarioLedgetech);
    lt.ledgetechPreset = kLtBelowCustom;
    lt.ledgetechStart = kLtStartRevival;
    lt.ledgetechTiming = kLtTimeHoldActive;
    lt.ledgetechAttack = kLtAtkDsmash;
    ScenarioSpawns sp;
    computeScenarioSpawnsEx(lt, -1, rng, bf, sp);
    CHECK(sp.hmnRevivalPlat);
    CHECK(fabsf((bf.rightLedge.x - sp.cpuX) - 4.5f) < 0.1f);
    CHECK(shouldHoldLedgetechActive(kLtTimeHoldActive, true, false, false, false));
    CHECK(!shouldHoldLedgetechActive(kLtTimeHoldActive, true, true, false, false));  // hit releases freeze
    CHECK(!shouldHoldLedgetechActive(kLtTimeHoldActive, true, false, true, false));  // ledge grab releases freeze
    CHECK(!shouldHoldLedgetechActive(kLtTimeTimed, true, false, false, false));

    // 3. Shield Pressure: Offense Custom Mix == 46 (11 choices); Defense CPU gated by shieldDefCpuCanAct.
    CHECK_EQ(kCounterShieldCustomPool, resolveOosCounterShield(kOosCustomPool));
    CHECK_EQ(kCounterShieldUSmash, resolveOosCounterShield(kOosUpSmash));
    CHECK_EQ(kCounterShieldDownB, resolveOosCounterShield(kOosDownB));
    CHECK_EQ(kCounterShieldShBair, resolveOosCounterShield(kOosShBair));
    ScenarioCpuState cs;
    ScenarioCpuInput ci;
    ScenarioCpuOutput co;
    scenarioCpuStateReset(cs);
    memset(&ci, 0, sizeof(ci));
    ci.preset = kScenarioShieldPressure;
    ci.shieldRole = kShieldRoleDefense;
    ci.shieldDefAttack = kShieldDefShfflDair;
    ci.shieldDefCpuCanAct = false;
    ci.cpuCanAct = true;
    ci.cpuLr = -1.0f;
    ci.cpuX = 6.0f;
    ci.hmnX = -4.0f;
    ci.rng = 1001u;
    stepScenarioCpu(ci, cs, co);
    CHECK(co.active && co.buttons == 0);
    // Once Defense FSM enters kSpDefAttack (shieldDefCpuCanAct == true), CPU immediately jumps for SHFFL Dair!
    ci.shieldDefCpuCanAct = true;
    stepScenarioCpu(ci, cs, co);
    CHECK_EQ(static_cast<u32>(cpu::button::kJump), co.buttons);

    // 4. Active Shield Drop CPU attacks (Full-Hop U-Air) vs Off.
    scenarioCpuStateReset(cs);
    memset(&ci, 0, sizeof(ci));
    ci.preset = kScenarioShieldDrop;
    ci.shieldDropAttack = kSdAtkFullHopUair;
    ci.targetPlatY = 27.2f;
    ci.cpuCanAct = true;
    ci.cpuX = 35.0f;
    ci.cpuY = 0.0f;
    ci.hmnX = 35.0f;
    ci.hmnY = 27.2f;
    ci.rng = 333u;
    stepScenarioCpu(ci, cs, co);
    CHECK(co.active && cs.delay >= 18 && cs.delay <= 39);
    int sdDelay = cs.delay;
    for (int f = 1; f < sdDelay; f++)
    {
        stepScenarioCpu(ci, cs, co);
    }
    stepScenarioCpu(ci, cs, co);
    CHECK_EQ(static_cast<u32>(cpu::button::kJump), co.buttons);
    ci.cpuAir = true;
    ci.cpuCanAct = false;
    bool firedSdUair = false;
    for (int f = 0; f < 10; f++)
    {
        ci.cpuY += 3.0f;
        stepScenarioCpu(ci, cs, co);
        if ((co.buttons & cpu::button::kCStick) != 0 && co.stickY > 0.9f)
        {
            firedSdUair = true;
            break;
        }
    }
    CHECK(firedSdUair);

    ci.shieldDropAttack = kSdAtkOff;
    stepScenarioCpu(ci, cs, co);
    CHECK(!co.active);

    // 5. Under-Platform Slide-Off: full-hop from main floor + Up Air up through platform.
    scenarioCpuStateReset(cs);
    memset(&ci, 0, sizeof(ci));
    ci.preset = kScenarioSlideOff;
    ci.slideOffAttack = kSlideAtkUnderUair;
    ci.hasPlatform = true;
    ci.cpuCanAct = true;
    ci.cpuX = 26.0f;
    ci.cpuY = 0.0f;
    ci.hmnX = 24.0f;
    ci.hmnY = 27.2f;
    stepScenarioCpu(ci, cs, co);
    CHECK(co.active && co.buttons == static_cast<u32>(cpu::button::kJump));
    ci.cpuAir = true;
    ci.cpuCanAct = false;
    bool firedUnderUair = false;
    for (int f = 0; f < 12; f++)
    {
        ci.cpuY += 3.0f;
        stepScenarioCpu(ci, cs, co);
        if ((co.buttons & cpu::button::kCStick) != 0 && co.stickY > 0.9f)
        {
            firedUnderUair = true;
            break;
        }
    }
    CHECK(firedUnderUair);

    // 6. Shield Pressure Defense explicit FSM with Auto-Reset Off returns cleanly to kSpDefWaitShield and clears flash/XLU.
    ScenarioState defSt;
    scenarioStateInit(defSt);
    main::Settings defSettings;
    memset(&defSettings, 0, sizeof(defSettings));
    ScenarioConfig defCfg = makeCfg(kScenarioShieldPressure, 0);
    defCfg.shieldRole = kShieldRoleDefense;
    defCfg.shieldDefRandomDelay = 0; // fixed 10f beat
    ScenarioStepInput defIn = makeIdleInput(bf);
    ScenarioStepAction defAct;
    tm::extra::stepScenario(defSt, defCfg, defIn, defSettings, defAct); // initial warp
    CHECK_EQ(static_cast<int>(kSpDefWaitShield), static_cast<int>(defSt.spDefPhase));
    // Hold shield -> kSpDefWindup (10f) -> kSpDefAttack
    defIn.hmnStatus = game::kStatusGuard;
    tm::extra::stepScenario(defSt, defCfg, defIn, defSettings, defAct);
    CHECK_EQ(static_cast<int>(kSpDefWindup), static_cast<int>(defSt.spDefPhase));
    for (int f = 0; f < 10; f++) tm::extra::stepScenario(defSt, defCfg, defIn, defSettings, defAct);
    CHECK_EQ(static_cast<int>(kSpDefAttack), static_cast<int>(defSt.spDefPhase));
    // Block hit -> kSpDefPunishWin -> CPU actionable flash -> Late swing -> kSpDefResolved -> returns to kSpDefWaitShield
    defIn.hmnStatus = game::kStatusGuardDamage;
    defIn.hmnShieldStun = 6;
    defIn.cpuStatus = game::kStatusAttackAir;
    defIn.cpuActionable = false;
    tm::extra::stepScenario(defSt, defCfg, defIn, defSettings, defAct);
    CHECK_EQ(static_cast<int>(kSpDefPunishWin), static_cast<int>(defSt.spDefPhase));
    defIn.hmnStatus = game::kStatusGuard;
    defIn.hmnShieldStun = 0;
    defIn.cpuStatus = game::kStatusWait;
    defIn.cpuActionable = true;
    tm::extra::stepScenario(defSt, defCfg, defIn, defSettings, defAct);
    CHECK(defAct.techFlashCpu && defSt.spDefFlashed);
    defIn.hmnStatus = game::kStatusAttack;
    tm::extra::stepScenario(defSt, defCfg, defIn, defSettings, defAct);
    CHECK_EQ(static_cast<int>(kSpDefResolved), static_cast<int>(defSt.spDefPhase));
    CHECK_EQ(static_cast<int>(kOosOutLate), static_cast<int>(defSt.oosLastResult));
    for (int f = 0; f < 24; f++)
    {
        tm::extra::stepScenario(defSt, defCfg, defIn, defSettings, defAct);
        CHECK(!defAct.warpCpu);
    }
    CHECK_EQ(static_cast<int>(kSpDefWaitShield), static_cast<int>(defSt.spDefPhase));
    CHECK(!defSt.spDefFlashed);

    // 7. Leaving Grab Defense (which writes explicit rolled hmnDmg without changing Settings)
    //    forces applyHmnPercent = true so live RAM damage restores cleanly to 0%.
    ScenarioState grSt;
    scenarioStateInit(grSt);
    main::Settings grSettings;
    memset(&grSettings, 0, sizeof(grSettings));
    ScenarioConfig grCfg = makeCfg(kScenarioGrabDefense, 1);
    grCfg.grabAction = kGrabActHold;
    grCfg.grabPctMode = kGrabPctRandom;
    ScenarioStepInput grIn = makeIdleInput(bf);
    ScenarioStepAction grAct;
    tm::extra::stepScenario(grSt, grCfg, grIn, grSettings, grAct);
    CHECK(grAct.useExplicitHmnDmg);
    ScenarioConfig offCfg = makeCfg(kScenarioOff, 1);
    tm::extra::stepScenario(grSt, offCfg, grIn, grSettings, grAct);
    CHECK(grAct.applyHmnPercent && grAct.applyCpuPercent);
}

namespace {
    void checkPlateAsciiAndBounds(const ScenarioHudPlate& plate, int expectedCount = 3)
    {
        CHECK_EQ(expectedCount, plate.count);
        for (int i = 0; i < plate.count; i++)
        {
            REQUIRE(plate.rows[i].label != NULL);
            CHECK(plate.rows[i].label[0] != '\0');
            CHECK(plate.rows[i].value[0] != '\0');
            CHECK(strlen(plate.rows[i].value) < static_cast<size_t>(kScenarioPlateValBuf));
            for (const char* p = plate.rows[i].label; *p != '\0'; p++)
            {
                unsigned char ch = static_cast<unsigned char>(*p);
                CHECK(ch >= 0x20u && ch < 0x7Fu);
            }
            for (const char* p = plate.rows[i].value; *p != '\0'; p++)
            {
                unsigned char ch = static_cast<unsigned char>(*p);
                CHECK(ch >= 0x20u && ch < 0x7Fu);
            }
        }
    }
}

TEST(scenario_presets, panel_b_stat_plates_cover_all_seven_remaining_scenarios)
{
    // Top-band claim belongs exclusively to Techchase; Combo Lab & Off stay quiet;
    // Techchase + all 7 remaining scenarios expose a 3-row Panel B stat plate.
    CHECK(!scenarioHasTopBand(kScenarioOff));
    CHECK(!scenarioHasTopBand(kScenarioComboLab));
    CHECK(scenarioHasTopBand(kScenarioTechchase));
    CHECK(!scenarioHasStatPlate(kScenarioOff));
    CHECK(!scenarioHasStatPlate(kScenarioComboLab));
    CHECK(scenarioHasStatPlate(kScenarioTechchase));
    for (u8 p = kScenarioEdgeguard; p < kScenarioCount; p++)
    {
        CHECK(!scenarioHasTopBand(p));
        CHECK(scenarioHasStatPlate(p));
    }

    ScenarioState st;
    ScenarioHudPlate plate;
    scenarioStateInit(st);

    // Off, Combo Lab, Techchase, and out-of-range return false from formatScenarioStatPlate.
    static const u8 kExcluded[4] = {kScenarioOff, kScenarioComboLab, kScenarioTechchase, kScenarioCount};
    for (int i = 0; i < 4; i++)
    {
        st.activePreset = kExcluded[i];
        CHECK(!formatScenarioStatPlate(st, makeCfg(kExcluded[i]), plate));
        CHECK_EQ(0, plate.count);
    }

    // 1. Edgeguard Offense: 3-row live plate (Result | Cleared | Streak).
    scenarioStateInit(st);
    st.activePreset = kScenarioEdgeguard;
    st.resetCount = 1;
    st.resolvedSide = kScenarioSideRight;
    ScenarioConfig egCfg = makeCfg(kScenarioEdgeguard);
    egCfg.edgeguardSetup = kEgSetupLaunch;
    CHECK(formatScenarioStatPlate(st, egCfg, plate));
    checkPlateAsciiAndBounds(plate, 3);
    CHECK(strcmp(plate.rows[0].label, "Result") == 0 && strcmp(plate.rows[0].value, "Ready") == 0);
    CHECK_EQ(kScenarioPlateMuted, plate.rows[0].valueColor);
    CHECK(strcmp(plate.rows[1].label, "Cleared") == 0 && strcmp(plate.rows[1].value, "0 / 1") == 0);
    CHECK_EQ(kScenarioPlateWhite, plate.rows[1].valueColor);
    CHECK(strcmp(plate.rows[2].label, "Streak") == 0 && strcmp(plate.rows[2].value, "0") == 0);

    egCfg.edgeguardSetup = kEgSetupSpawn;
    egCfg.edgeguardDist = kEgDistDeep;
    egCfg.edgeguardDj = kEgDjSpent;
    st.resolvedSide = kScenarioSideLeft;
    st.egLastOutcome = kEgOutKoClear;
    st.completionCount = 2;
    st.resetCount = 3;
    st.scenarioStreak = 2;
    st.scenarioBest = 2;
    CHECK(formatScenarioStatPlate(st, egCfg, plate));
    checkPlateAsciiAndBounds(plate, 3);
    CHECK(strcmp(plate.rows[0].label, "Result") == 0 && strcmp(plate.rows[0].value, "Edgeguard!") == 0);
    CHECK_EQ(kScenarioPlateGreen, plate.rows[0].valueColor);
    CHECK(strcmp(plate.rows[1].label, "Cleared") == 0 && strcmp(plate.rows[1].value, "2 / 3") == 0);
    CHECK_EQ(kScenarioPlateGreen, plate.rows[1].valueColor);
    CHECK(strcmp(plate.rows[2].label, "Streak") == 0 && strcmp(plate.rows[2].value, "2 (Best 2)") == 0);

    // 2. Shield Pressure: Offense uses 3-row Result | Gap/Adv | String (Best) plate; Defense uses 3-row Result | CPU | Streak plate.
    scenarioStateInit(st);
    st.activePreset = kScenarioShieldPressure;
    ScenarioConfig spCfg = makeCfg(kScenarioShieldPressure);
    spCfg.shieldRole = kShieldRoleOffense;
    spCfg.oosAction = kOosWavedash;
    CHECK(formatScenarioStatPlate(st, spCfg, plate));
    checkPlateAsciiAndBounds(plate);
    CHECK(strcmp(plate.rows[0].label, "Result") == 0 && strcmp(plate.rows[0].value, "Ready") == 0);
    CHECK(strcmp(plate.rows[1].label, "Adv") == 0 && strcmp(plate.rows[1].value, "--") == 0);
    CHECK(strcmp(plate.rows[2].label, "String") == 0 && strcmp(plate.rows[2].value, "0") == 0);

    spCfg.oosAction = kOosCustomPool;
    st.spOffResult = kSpOffOutPunished;
    st.spOffDispHasGap = true;
    st.spOffDispGap = 3;
    st.spOffDispString = 4;
    st.spOffBestString = 4;
    CHECK(formatScenarioStatPlate(st, spCfg, plate));
    checkPlateAsciiAndBounds(plate);
    CHECK(strcmp(plate.rows[0].value, "Punished") == 0);
    CHECK_EQ(kScenarioPlateRed, plate.rows[0].valueColor);
    CHECK(strcmp(plate.rows[1].label, "Gap") == 0 && strcmp(plate.rows[1].value, "3f") == 0);
    CHECK(strcmp(plate.rows[2].value, "4 (Best 4)") == 0);

    spCfg.shieldRole = kShieldRoleDefense;
    spCfg.shieldDefAttack = kShieldDefRandom;
    st.resetCount = 1;
    st.resolvedShieldDefAtk = kShieldDefGetup;
    CHECK(formatScenarioStatPlate(st, spCfg, plate));
    checkPlateAsciiAndBounds(plate);
    CHECK(strcmp(plate.rows[0].label, "Result") == 0 && strcmp(plate.rows[0].value, "Hold Shield") == 0);
    CHECK(strcmp(plate.rows[1].value, "Getup Attack") == 0);

    // 3. Shield Drop: Exit / Plat / Streak diagnostic plate.
    scenarioStateInit(st);
    st.activePreset = kScenarioShieldDrop;
    st.resetCount = 1;
    st.hasPlatform = false;
    CHECK(formatScenarioStatPlate(st, makeCfg(kScenarioShieldDrop), plate));
    checkPlateAsciiAndBounds(plate);
    CHECK(strcmp(plate.rows[0].label, "Exit") == 0 && strcmp(plate.rows[0].value, "Ready") == 0);
    CHECK_EQ(kScenarioPlateMuted, plate.rows[0].valueColor);
    CHECK(strcmp(plate.rows[1].label, "Plat") == 0 && strcmp(plate.rows[1].value, "No Plat") == 0);
    CHECK_EQ(kScenarioPlateAmber, plate.rows[1].valueColor);
    CHECK(strcmp(plate.rows[2].label, "Streak") == 0 && strcmp(plate.rows[2].value, "0") == 0);

    st.hasPlatform = true;
    st.resolvedPlatformSlot = 2; // Top -> Plat 3
    st.sawShieldDrop = true;
    st.completionCount = 1;
    st.scenarioStreak = 1;
    CHECK(formatScenarioStatPlate(st, makeCfg(kScenarioShieldDrop), plate));
    checkPlateAsciiAndBounds(plate);
    CHECK(strcmp(plate.rows[0].value, "Dropped") == 0);
    CHECK_EQ(kScenarioPlateGreen, plate.rows[0].valueColor);
    CHECK(strcmp(plate.rows[1].value, "Plat 3") == 0);
    CHECK_EQ(kScenarioPlateWhite, plate.rows[1].valueColor);
    CHECK(strcmp(plate.rows[2].value, "1") == 0);
    CHECK_EQ(kScenarioPlateGold, plate.rows[2].valueColor);

    // 4. Ledgetech: Ready vs Wall Tech green, Preset/Attack label, Streak (Best).
    scenarioStateInit(st);
    st.activePreset = kScenarioLedgetech;
    ScenarioConfig ltCfg = makeCfg(kScenarioLedgetech);
    ltCfg.ledgetechPreset = kLtBelowCustom;
    ltCfg.ledgetechAttack = kLtAtkRandom;
    CHECK(formatScenarioStatPlate(st, ltCfg, plate));
    checkPlateAsciiAndBounds(plate);
    CHECK(strcmp(plate.rows[0].value, "Ready") == 0);
    CHECK(strcmp(plate.rows[1].label, "Attack") == 0 && strcmp(plate.rows[1].value, "CPU Rand") == 0);

    st.resetCount = 4;
    st.completionCount = 3;
    st.scenarioStreak = 3;
    st.scenarioBest = 5;
    st.liveCpuFtKind = 0x13; // Falco
    st.resolvedLedgetechAttack = kLtAtkDsmash;
    st.sawWallTech = true;
    CHECK(formatScenarioStatPlate(st, ltCfg, plate));
    checkPlateAsciiAndBounds(plate);
    CHECK(strcmp(plate.rows[0].value, "Wall Tech") == 0);
    CHECK_EQ(kScenarioPlateGreen, plate.rows[0].valueColor);
    CHECK(strcmp(plate.rows[1].value, "Falco D-Sm") == 0);
    CHECK(strcmp(plate.rows[2].label, "Streak") == 0 && strcmp(plate.rows[2].value, "3 (Best 5)") == 0);

    // 5. Slide-Off: Ready vs Slide-Off green, Plat %u vs No Plat amber, Cleared.
    scenarioStateInit(st);
    st.activePreset = kScenarioSlideOff;
    st.resetCount = 1;
    st.hasPlatform = false;
    CHECK(formatScenarioStatPlate(st, makeCfg(kScenarioSlideOff), plate));
    checkPlateAsciiAndBounds(plate);
    CHECK(strcmp(plate.rows[0].value, "Ready") == 0);
    CHECK(strcmp(plate.rows[1].value, "No Plat") == 0);
    CHECK_EQ(kScenarioPlateAmber, plate.rows[1].valueColor);

    st.hasPlatform = true;
    st.resolvedPlatformSlot = 0;
    st.slideEdgeDist = 9.0f;
    st.sawSlideOff = true;
    st.completionCount = 1;
    CHECK(formatScenarioStatPlate(st, makeCfg(kScenarioSlideOff), plate));
    checkPlateAsciiAndBounds(plate);
    CHECK(strcmp(plate.rows[0].value, "Slid Off!") == 0);
    CHECK_EQ(kScenarioPlateGreen, plate.rows[0].valueColor);
    CHECK(strcmp(plate.rows[1].value, "9u  P1") == 0);

    // 6. Grab Defense: Mash Out (Breakout / Speed / Streak) and Throw DI (Throw DI / Goal / Streak).
    scenarioStateInit(st);
    st.activePreset = kScenarioGrabDefense;
    st.resetCount = 2;
    ScenarioConfig grCfg = makeCfg(kScenarioGrabDefense);
    grCfg.grabAction = kGrabActHold;
    CHECK(formatScenarioStatPlate(st, grCfg, plate));
    checkPlateAsciiAndBounds(plate);
    CHECK(strcmp(plate.rows[0].value, "Ready") == 0);
    CHECK(strcmp(plate.rows[1].label, "Speed") == 0 && strcmp(plate.rows[1].value, "Hold") == 0);

    st.gdPhase = kGdHeld;
    st.grabEscapeFrames = 14;
    CHECK(formatScenarioStatPlate(st, grCfg, plate));
    checkPlateAsciiAndBounds(plate);
    CHECK(strcmp(plate.rows[0].value, "14f Held") == 0);
    CHECK_EQ(kScenarioPlateGold, plate.rows[0].valueColor);

    st.gdPhase = kGdResolved;
    st.sawGrabEscape = true;
    st.grabEscapeFrames = 22;
    st.completionCount = 1;
    CHECK(formatScenarioStatPlate(st, grCfg, plate));
    checkPlateAsciiAndBounds(plate);
    CHECK(strcmp(plate.rows[0].value, "22f Out") == 0);
    CHECK_EQ(kScenarioPlateGreen, plate.rows[0].valueColor);
    // Rep 2 held counter MUST NOT be shadowed by Rep 1 sawGrabEscape!
    st.gdPhase = kGdHeld;
    st.grabEscapeFrames = 9;
    CHECK(formatScenarioStatPlate(st, grCfg, plate));
    CHECK(strcmp(plate.rows[0].value, "9f Held") == 0);
    st.gdPhase = kGdResolved;

    grCfg.grabAction = kGrabActRandThrow;
    grCfg.grabDiGoal = kGrabDiSurvival;
    st.grabDiGrade = kGrabDiGood;
    CHECK(formatScenarioStatPlate(st, grCfg, plate));
    checkPlateAsciiAndBounds(plate);
    CHECK(strcmp(plate.rows[0].label, "Throw DI") == 0 && strcmp(plate.rows[0].value, "Good DI") == 0);
    CHECK_EQ(kScenarioPlateGreen, plate.rows[0].valueColor);
    CHECK(strcmp(plate.rows[1].label, "Goal") == 0 && strcmp(plate.rows[1].value, "Survival") == 0);

    // 7. Multi-Hit SDI: Ready/-- -> %u Hits / displacement -> Escaped green + clamp.
    scenarioStateInit(st);
    st.activePreset = kScenarioMultiHitSdi;
    st.resetCount = 1;
    CHECK(formatScenarioStatPlate(st, makeCfg(kScenarioMultiHitSdi), plate));
    checkPlateAsciiAndBounds(plate);
    CHECK(strcmp(plate.rows[0].value, "Ready") == 0);
    CHECK(strcmp(plate.rows[1].label, "SDI") == 0 && strcmp(plate.rows[1].value, "--") == 0);

    st.sdiDispOutcome = kSdiOutHit2;
    st.sdiDispHitRecCount = 1u;
    st.sdiDispHits[0].inputs = 0u;
    st.sdiDispHits[0].possible = 3u;
    CHECK(formatScenarioStatPlate(st, makeCfg(kScenarioMultiHitSdi), plate));
    checkPlateAsciiAndBounds(plate);
    CHECK(strcmp(plate.rows[0].value, "Hit 2") == 0);
    CHECK_EQ(kScenarioPlateRed, plate.rows[0].valueColor);
    CHECK(strcmp(plate.rows[1].value, "Hit 1: 0/3") == 0);

    st.sdiDispOutcome = kSdiOutEscaped;
    st.sdiDispTotalInputs = 2u;
    st.sdiDispTotalPossible = 4u;
    st.sdiDispX = 7.0f;
    st.sdiDispY = 3.5f;
    CHECK(formatScenarioStatPlate(st, makeCfg(kScenarioMultiHitSdi), plate));
    checkPlateAsciiAndBounds(plate);
    CHECK(strcmp(plate.rows[0].value, "Escaped") == 0);
    CHECK_EQ(kScenarioPlateGreen, plate.rows[0].valueColor);
    CHECK(strcmp(plate.rows[1].value, "2/4  7.8u") == 0);
    CHECK_EQ(kScenarioPlateWhite, plate.rows[1].valueColor);

    st.sdiDispOutcome = kSdiOutNone;
    st.sdiDispTotalPossible = 0u;
    st.sdiDispHitCount = 3u;
    st.sdiDispEscaped = true;
    st.completionCount = 1;
    st.scenarioStreak = 1;
    st.scenarioBest = 2;
    st.sdiDispX = 150.0f;
    st.sdiDispY = 0.0f;
    CHECK(formatScenarioStatPlate(st, makeCfg(kScenarioMultiHitSdi), plate));
    checkPlateAsciiAndBounds(plate);
    CHECK(strcmp(plate.rows[0].value, "Escaped") == 0);
    CHECK_EQ(kScenarioPlateGreen, plate.rows[0].valueColor);
    CHECK(strcmp(plate.rows[1].value, "99.9u") == 0);
    CHECK(strcmp(plate.rows[2].label, "Streak") == 0 && strcmp(plate.rows[2].value, "1 (Best 2)") == 0);
}

TEST(scenario_presets, slideoff_start_modes_attack_tuning_and_layout_flags)
{
    StageGeometry bf = makeBattlefieldGeometry();
    u32 rng = 0x1234u;
    ScenarioSpawns sp;

    // 1. Knockdown [default] sets hmnDownWait && !hmnFalling on platform.
    ScenarioConfig cfg = makeCfg(kScenarioSlideOff, 1, kScenarioSideRight);
    cfg.slideOffStart = kSlideStartKnockdown;
    computeScenarioSpawnsEx(cfg, -1, rng, bf, sp);
    CHECK(sp.valid && sp.hasPlatform);
    CHECK(sp.hmnDownWait && !sp.hmnFalling && !sp.hmnTumbleDrop);
    CHECK(fabsf(sp.hmnY - 27.2f) < 0.1f);

    // 2. Tumble sets hmnTumbleDrop && hmnFalling && hmnY == plat.y + 12.0f.
    cfg.slideOffStart = kSlideStartTumble;
    computeScenarioSpawnsEx(cfg, -1, rng, bf, sp);
    CHECK(sp.valid && sp.hasPlatform);
    CHECK(sp.hmnTumbleDrop && sp.hmnFalling && !sp.hmnDownWait);
    CHECK(fabsf(sp.hmnY - (27.2f + 12.0f)) < 0.1f);

    // 3. Standing sets neither hmnDownWait nor hmnTumbleDrop / hmnFalling.
    cfg.slideOffStart = kSlideStartStanding;
    computeScenarioSpawnsEx(cfg, -1, rng, bf, sp);
    CHECK(sp.valid && sp.hasPlatform);
    CHECK(!sp.hmnDownWait && !sp.hmnTumbleDrop && !sp.hmnFalling);
    CHECK(fabsf(sp.hmnY - 27.2f) < 0.1f);

    // 4. Under Fair / Under Nair wait until cpuY >= hmnY - 9.0f before swinging.
    for (int m = 0; m < 2; m++)
    {
        ScenarioCpuState cs;
        ScenarioCpuInput ci;
        ScenarioCpuOutput co;
        scenarioCpuStateReset(cs);
        memset(&ci, 0, sizeof(ci));
        ci.preset = kScenarioSlideOff;
        ci.slideOffAttack = m == 0 ? kSlideAtkUnderFair : kSlideAtkUnderNair;
        ci.hasPlatform = true;
        ci.cpuCanAct = true;
        ci.cpuLr = -1.0f;
        ci.cpuX = 28.0f;
        ci.cpuY = 0.0f;
        ci.cpuVy = 2.0f;
        ci.hmnX = 24.0f;
        ci.hmnY = 27.2f;
        stepScenarioCpu(ci, cs, co);
        CHECK_EQ(static_cast<u32>(cpu::button::kJump), co.buttons);

        ci.cpuAir = true;
        ci.cpuCanAct = false;
        bool swungTooLow = false;
        bool swungInRange = false;
        for (int f = 0; f < 14; f++)
        {
            ci.cpuY += 2.2f;
            stepScenarioCpu(ci, cs, co);
            bool didAtk = (co.buttons & (cpu::button::kAttack | cpu::button::kCStick)) != 0;
            if (didAtk)
            {
                if (ci.cpuY < ci.hmnY - 9.0f) swungTooLow = true;
                else swungInRange = true;
                break;
            }
        }
        CHECK(!swungTooLow);
        CHECK(swungInRange);
    }

    // 4b. Low-platform Slide-Off (e.g. Yoshi's Story dh = 13.1 < 20): CPU latches short-hop
    //     phase (4), releases Jump during jumpsquat, and fires aerial cleanly without overshooting.
    {
        ScenarioCpuState cs;
        ScenarioCpuInput ci;
        ScenarioCpuOutput co;
        scenarioCpuStateReset(cs);
        memset(&ci, 0, sizeof(ci));
        ci.preset = kScenarioSlideOff;
        ci.slideOffAttack = kSlideAtkUnderUair;
        ci.hasPlatform = true;
        ci.cpuCanAct = true;
        ci.cpuLr = -1.0f;
        ci.cpuX = 34.4f;
        ci.cpuY = 5.4f;
        ci.hmnX = 32.1f;
        ci.hmnY = 18.5f;
        stepScenarioCpu(ci, cs, co);
        CHECK_EQ(static_cast<u32>(cpu::button::kJump), co.buttons);
        CHECK_EQ(4, static_cast<int>(cs.phase));

        // Jumpsquat frame: Jump button MUST be released for a short hop!
        ci.cpuCanAct = false;
        ci.cpuAir = false;
        stepScenarioCpu(ci, cs, co);
        CHECK_EQ(0u, co.buttons);

        // Airborne rise: fires Up Air smoothly under platform height.
        ci.cpuAir = true;
        ci.cpuY = 8.5f;
        stepScenarioCpu(ci, cs, co);
        CHECK((co.buttons & cpu::button::kCStick) != 0 && co.stickY > 0.9f);
    }

    // 5. On-Plat Ftilt approaches when absDx > 9.5f and emits down-angled stick when in range.
    {
        ScenarioCpuState cs;
        ScenarioCpuInput ci;
        ScenarioCpuOutput co;
        scenarioCpuStateReset(cs);
        memset(&ci, 0, sizeof(ci));
        ci.preset = kScenarioSlideOff;
        ci.slideOffAttack = kSlideAtkOnPlatFtilt;
        ci.hasPlatform = true;
        ci.cpuCanAct = true;
        ci.cpuLr = -1.0f;
        ci.cpuX = 36.0f;
        ci.cpuY = 27.2f;
        ci.hmnX = 24.0f;
        ci.hmnY = 27.2f;
        stepScenarioCpu(ci, cs, co);
        CHECK(co.active);
        CHECK_EQ(0u, co.buttons);
        CHECK(co.stickX < -0.4f);

        ci.cpuX = 32.0f; // absDx = 8.0 <= 9.5
        stepScenarioCpu(ci, cs, co);
        CHECK(co.active);
        CHECK_EQ(static_cast<u32>(cpu::button::kAttack), co.buttons);
        CHECK(co.stickX < -0.5f);
        CHECK(co.stickY < -0.15f);
    }

    // 6. Changing slideOffStart (byte 33) sets pendingReset = true, while
    //    changing edgeguardReset (byte 34) is live non-layout and does NOT.
    ScenarioState st;
    scenarioStateInit(st);
    main::Settings s;
    memset(&s, 0, sizeof(s));
    ScenarioConfig slideCfg = makeCfg(kScenarioSlideOff);
    applyScenarioConfig(st, slideCfg, s);
    st.pendingReset = false;
    slideCfg.slideOffStart = kSlideStartTumble;
    applyScenarioConfig(st, slideCfg, s);
    CHECK(st.pendingReset);

    ScenarioConfig egCfg = makeCfg(kScenarioEdgeguard);
    applyScenarioConfig(st, egCfg, s);
    st.pendingReset = false;
    egCfg.edgeguardReset = kEgResetLedgeGrab;
    applyScenarioConfig(st, egCfg, s);
    CHECK(!st.pendingReset);
}

TEST(scenario_presets, ledgetech_spacing_offset_clamps_to_stage_floor_and_widens_timed_swing)
{
    StageGeometry bf = makeBattlefieldGeometry();
    StageGeometry ps2 = makeFdGeometry();
    ps2.floor.leftX = -87.75f;
    ps2.floor.rightX = 87.75f;
    ps2.leftLedge.x = -87.75f;
    ps2.rightLedge.x = 87.75f;
    StageGeometry ys = makeFdGeometry();
    ys.floor.leftX = -56.0f;
    ys.floor.rightX = 56.0f;
    ys.leftLedge.x = -56.0f;
    ys.rightLedge.x = 56.0f;

    const StageGeometry* stages[3] = {&bf, &ps2, &ys};
    u32 rng = 0x9999u;
    for (int si = 0; si < 3; si++)
    {
        const StageGeometry& g = *stages[si];
        float halfW = 0.5f * (g.floor.rightX - g.floor.leftX);
        float maxInward = 22.0f < halfW * 0.45f ? 22.0f : halfW * 0.45f;

        for (int off = -8; off <= 12; off += 2)
        {
            ScenarioConfig cfg = makeCfg(kScenarioLedgetech, 1, kScenarioSideRight);
            cfg.ledgetechAttack = kLtAtkDtilt; // base 4.0u -> hits lower clamp 1.8 at -8
            cfg.spacingOffset = static_cast<s8>(off);
            ScenarioSpawns sp;
            computeScenarioSpawnsEx(cfg, -1, rng, g, sp);
            CHECK(sp.valid);
            float inward = g.rightLedge.x - sp.cpuX;
            CHECK(inward >= 1.79f && inward <= maxInward + 0.01f);
            CHECK(sp.cpuX >= g.floor.leftX + 1.79f && sp.cpuX <= g.floor.rightX - 1.79f);

            // Farther inward offset shifts CPU strictly more inward until clamped.
            cfg.ledgetechAttack = kLtAtkFsmash; // base 5.5u (medium)
            computeScenarioSpawnsEx(cfg, -1, rng, g, sp);
            float expected = 5.5f + static_cast<float>(off);
            if (expected < 1.8f) expected = 1.8f;
            if (expected > maxInward) expected = maxInward;
            CHECK(fabsf((g.rightLedge.x - sp.cpuX) - expected) < 0.05f);
        }
    }

    // Timed Swing proximity maxX widens by max(0, spacingOffset) so spaced CPU still swings.
    ScenarioCpuState cs;
    ScenarioCpuInput ci;
    ScenarioCpuOutput co;
    scenarioCpuStateReset(cs);
    memset(&ci, 0, sizeof(ci));
    ci.preset = kScenarioLedgetech;
    ci.ledgetechPreset = kLtBelowCustom;
    ci.leniency = ui::pages::kLeniencyNormal;
    ci.ledgetechAttack = kLtAtkDsmash;
    ci.ledgetechTiming = kLtTimeTimed;
    ci.cpuCanAct = true;
    ci.cpuLr = 1.0f;
    ci.cpuX = 56.0f;
    ci.cpuY = 0.0f;
    ci.hmnX = 71.0f; // absDx = 15.0 > 12.4 default maxX
    ci.hmnY = -2.0f;
    ci.spacingOffset = 0;
    stepScenarioCpu(ci, cs, co);
    CHECK(!co.active);

    ci.spacingOffset = 4; // maxX = 12.4 + 4.0 = 16.4 >= 15.0
    stepScenarioCpu(ci, cs, co);
    CHECK(co.active);
    CHECK((co.buttons & cpu::button::kCStick) != 0);
}

TEST(scenario_presets, walkoff_and_steep_drop_stages_clamp_spawns_and_never_warp_loop)
{
    // Walk-off stage (e.g. Flat Zone 2 / Onett / Mario Circuit / Dinosaur Land):
    // ledge sits just 5u inside the horizontal blast zone.
    StageGeometry walkoff;
    memset(&walkoff, 0, sizeof(walkoff));
    walkoff.blast.left = -133.0f;
    walkoff.blast.right = 133.0f;
    walkoff.blast.top = 150.0f;
    walkoff.blast.bottom = -120.0f;
    walkoff.blast.valid = true;
    walkoff.floor.leftX = -128.0f;
    walkoff.floor.rightX = 128.0f;
    walkoff.floor.leftY = -51.8f;
    walkoff.floor.rightY = -51.8f;
    walkoff.floor.centerY = -51.8f;
    walkoff.floor.valid = true;
    walkoff.leftLedge.x = -128.0f;
    walkoff.leftLedge.y = -51.8f;
    walkoff.leftLedge.dir = 1.0f;
    walkoff.rightLedge.x = 128.0f;
    walkoff.rightLedge.y = -51.8f;
    walkoff.rightLedge.dir = -1.0f;
    walkoff.hasLedges = true;

    u32 rng = 0xCAFEu;
    for (u8 preset = kScenarioComboLab; preset < kScenarioCount; preset++)
    {
        for (u8 side = 0; side < 2; side++)
        {
            ScenarioConfig cfg = makeCfg(preset, 1, side);
            ScenarioSpawns sp;
            computeScenarioSpawnsEx(cfg, 0x06, rng, walkoff, sp);
            CHECK(sp.valid);
            CHECK(sp.hmnX >= walkoff.blast.left + 23.9f && sp.hmnX <= walkoff.blast.right - 23.9f);
            CHECK(sp.cpuX >= walkoff.blast.left + 23.9f && sp.cpuX <= walkoff.blast.right - 23.9f);
            CHECK(sp.hmnY >= walkoff.blast.bottom + 31.9f && sp.hmnY <= walkoff.blast.top - 23.9f);
            CHECK(sp.cpuY >= walkoff.blast.bottom + 31.9f && sp.cpuY <= walkoff.blast.top - 23.9f);

            // Step 5 frames at the spawned coordinates: noclip MUST restore on frame 1
            // and proactive blast-zone auto-reset MUST NOT loop!
            ScenarioState st;
            scenarioStateInit(st);
            cpu::CpuOptions cpuOpts = makeCustomCpuOpts();
            main::ComboTrainerSettings comboCfg = makeCustomComboCfg();
            ScenarioStepInput in = makeIdleInput(walkoff);
            ScenarioStepAction act;
            stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
            CHECK_EQ(1u, st.resetCount);
            in.hmnX = act.spawns.hmnX;
            in.hmnY = act.spawns.hmnY;
            in.hmnAir = act.spawns.hmnFalling;
            in.cpuX = act.spawns.cpuX;
            in.cpuY = act.spawns.cpuY;
            in.cpuAir = act.spawns.cpuFalling;
            stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
            CHECK(!act.warpHmn && !act.warpCpu);
            for (int f = 0; f < 4; f++)
            {
                stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
                CHECK(!act.warpHmn && !act.warpCpu);
            }
            CHECK_EQ(1u, st.resetCount);
        }
    }

    // Steep-drop asymmetric stage (e.g. Venom: high center bridge, low right wing ledge at -47.8):
    // Ledgetech spawns HMN at y = -67.8 without tripping nearBlastZone!
    StageGeometry venom = makeFdGeometry();
    venom.blast.bottom = -135.0f;
    venom.floor.centerY = 30.0f;
    venom.rightLedge.x = 81.6f;
    venom.rightLedge.y = -47.8f;
    ScenarioConfig lt = makeCfg(kScenarioLedgetech, 1, kScenarioSideRight);
    ScenarioState vst;
    scenarioStateInit(vst);
    cpu::CpuOptions vCpu = makeCustomCpuOpts();
    main::ComboTrainerSettings vCombo = makeCustomComboCfg();
    ScenarioStepInput vin = makeIdleInput(venom);
    ScenarioStepAction vact;
    stepScenario(vst, lt, vin, vCpu, vCombo, vact);
    CHECK_EQ(1u, vst.resetCount);
    vin.hmnX = vact.spawns.hmnX;
    vin.hmnY = vact.spawns.hmnY;
    vin.hmnAir = true;
    vin.cpuX = vact.spawns.cpuX;
    vin.cpuY = vact.spawns.cpuY;
    stepScenario(vst, lt, vin, vCpu, vCombo, vact);
    CHECK(!vact.warpHmn && !vact.warpCpu);
    for (int f = 0; f < 4; f++)
    {
        stepScenario(vst, lt, vin, vCpu, vCombo, vact);
        CHECK(!vact.warpHmn && !vact.warpCpu);
    }
    CHECK_EQ(1u, vst.resetCount);

    // Edgeguard Launch clamp: unchanged on FD (plenty of offstage room),
    // safely pulled inward & horizontally scaled on walk-offs so CPU never dies instantly.
    StageGeometry fd = makeFdGeometry();
    u32 lrng = 0x1234u;
    EdgeguardLaunchParams fdLp, fdOrig;
    computeEdgeguardLaunch(kEgStrStrong, fd.rightLedge, 1.0f, lrng, fdLp);
    fdOrig = fdLp;
    clampEdgeguardLaunchToBlast(fd, 1.0f, fdLp);
    CHECK(fabsf(fdLp.startX - fdOrig.startX) < 0.001f);
    CHECK(fabsf(fdLp.kbX - fdOrig.kbX) < 0.001f);

    for (int side = 0; side < 2; side++)
    {
        float outward = side == 0 ? 1.0f : -1.0f;
        const LedgeInfo& ledge = side == 0 ? walkoff.rightLedge : walkoff.leftLedge;
        for (u8 str = kEgStrWeak; str <= kEgStrStrong; str++)
        {
            EdgeguardLaunchParams wlp;
            computeEdgeguardLaunch(str, ledge, outward, lrng, wlp);
            clampEdgeguardLaunchToBlast(walkoff, outward, wlp);
            CHECK(wlp.startX >= walkoff.blast.left + 27.9f && wlp.startX <= walkoff.blast.right - 27.9f);
            float travel = (wlp.kbX * wlp.kbX) / (2.0f * 0.051f);
            float endX = wlp.startX + outward * travel;
            CHECK(endX > walkoff.blast.left + 20.0f && endX < walkoff.blast.right - 20.0f);
        }
    }
}

TEST(scenario_presets, combo_lab_combo_counter_snapshot_and_saved_view)
{
    main::Settings s;
    memset(&s, 0, sizeof(s));
    s.general.comboCounter = 0;

    ScenarioState st;
    scenarioStateInit(st);

    // Entering Combo Lab from General Lab (comboCounter=0) auto-enables comboCounter=1,
    // while projectScenarioSavedView keeps the General Lab value (0) so SD saves never leak.
    ScenarioConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.preset = kScenarioComboLab;
    cfg.autoReset = 1;
    CHECK(applyScenarioConfig(st, cfg, s));
    CHECK_EQ(1, static_cast<int>(s.general.comboCounter));

    main::Settings saved = s;
    projectScenarioSavedView(st, saved);
    CHECK_EQ(0, static_cast<int>(saved.general.comboCounter));

    // User can toggle Combo Counter Off live inside Combo Lab; switching to another
    // scenario (Techchase) restores the pre-scenario snapshot (0).
    s.general.comboCounter = 0;
    cfg.preset = kScenarioTechchase;
    CHECK(applyScenarioConfig(st, cfg, s));
    CHECK_EQ(0, static_cast<int>(s.general.comboCounter));

    // Leaving scenarios back to Off restores General Lab's 0.
    cfg.preset = kScenarioOff;
    CHECK(applyScenarioConfig(st, cfg, s));
    CHECK_EQ(0, static_cast<int>(s.general.comboCounter));

    // If user enabled Combo Counter in General Lab (1), entering Techchase or Combo Lab
    // and later returning to General Lab preserves their saved General Lab On (1).
    s.general.comboCounter = 1;
    cfg.preset = kScenarioComboLab;
    CHECK(applyScenarioConfig(st, cfg, s));
    CHECK_EQ(1, static_cast<int>(s.general.comboCounter));

    main::Settings savedOn = s;
    projectScenarioSavedView(st, savedOn);
    CHECK_EQ(1, static_cast<int>(savedOn.general.comboCounter));

    s.general.comboCounter = 0; // turned off temporarily inside Combo Lab
    cfg.preset = kScenarioOff;
    CHECK(applyScenarioConfig(st, cfg, s));
    CHECK_EQ(1, static_cast<int>(s.general.comboCounter));
}

TEST(scenario_presets, scenario_spec_descriptor_table)
{
    CHECK_EQ(0u, static_cast<unsigned>(scenarioPresetFlags(kScenarioOff)));
    CHECK_EQ(0u, static_cast<unsigned>(scenarioPresetFlags(kScenarioCount)));
    CHECK_EQ(0u, static_cast<unsigned>(scenarioPresetFlags(255u)));

    for (u8 p = 0; p < kScenarioCount; p++)
    {
        CHECK_EQ(p == kScenarioTechchase, scenarioHasTopBand(p));
        CHECK_EQ(p >= kScenarioTechchase && p < kScenarioCount, scenarioHasStatPlate(p));
        CHECK_EQ(p == kScenarioEdgeguard || (p >= kScenarioShieldDrop && p <= kScenarioCrouchCancel),
                 scenarioUsesPassFailStreak(p));
        const ScenarioSpec& sp = kScenarioSpecs[p];
        if (sp.minPctSide != kMinPctNone)
        {
            CHECK(sp.targetPct >= sp.minPct);
        }
        if (sp.floorSpan4 != 0u)
        {
            CHECK(sp.floorRatio20 > 0u);
        }
    }
    CHECK_EQ(static_cast<int>(kMinPctCpu), static_cast<int>(kScenarioSpecs[kScenarioEdgeguard].minPctSide));
    CHECK_EQ(static_cast<int>(kMinPctHmn), static_cast<int>(kScenarioSpecs[kScenarioLedgetech].minPctSide));
    CHECK_EQ(static_cast<int>(kMinPctHmn), static_cast<int>(kScenarioSpecs[kScenarioSlideOff].minPctSide));
    CHECK(kScenarioSpecs[kScenarioTechchase].graceFrames == 42u);
    CHECK(kScenarioSpecs[kScenarioShieldPressure].graceFrames == 32u);
    CHECK(kScenarioSpecs[kScenarioMultiHitSdi].graceFrames == 26u);
}

TEST(scenario_presets, slide_off_random_rolls_all_four_attacks)
{
    ScenarioConfig cfg = makeCfg(kScenarioSlideOff, 1, kScenarioSideRight);
    cfg.slideOffPreset = kSlidePresetCustom;
    cfg.slideOffAttack = kSlideAtkRandom;
    ScenarioConfig clean;
    sanitizeScenarioConfigInto(cfg, clean);
    CHECK_EQ(static_cast<int>(kSlideAtkRandom), static_cast<int>(clean.slideOffAttack));

    ScenarioState st;
    scenarioStateInit(st);
    cpu::CpuOptions cpuOpts;
    memset(&cpuOpts, 0, sizeof(cpuOpts));
    main::ComboTrainerSettings comboCfg;
    memset(&comboCfg, 0, sizeof(comboCfg));

    ScenarioStepInput in;
    memset(&in, 0, sizeof(in));
    in.geom = makeBfGeom();
    in.hmnStatus = game::kStatusWait;
    in.cpuStatus = game::kStatusWait;

    u32 seenMask = 0u;
    bool sawOnPlatSpawn = false;
    bool sawUnderSpawn = false;
    for (int rep = 0; rep < 32; rep++)
    {
        st.pendingReset = true;
        ScenarioStepAction act;
        stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
        CHECK(act.warpHmn && act.warpCpu);
        CHECK(st.resolvedSlideOffAtk < kSlideAtkRandom);
        seenMask |= (1u << st.resolvedSlideOffAtk);
        if (st.resolvedSlideOffAtk == kSlideAtkOnPlatFtilt)
        {
            CHECK(act.spawns.cpuY > 20.0f);
            sawOnPlatSpawn = true;
        }
        else
        {
            CHECK(act.spawns.cpuY < act.spawns.hmnY && act.spawns.cpuSlideRise);
            sawUnderSpawn = true;
        }
    }
    CHECK_EQ(0xFu, seenMask);
    CHECK(sawOnPlatSpawn && sawUnderSpawn);
}

TEST(scenario_presets, crouch_cancel_scenario10_passes_grounded_cc_and_preserves_slot14_pb)
{
    CHECK_EQ(static_cast<int>(drills::kDrillCrouchCancel), drills::scenarioBestSlot(kScenarioCrouchCancel));

    ScenarioState st;
    scenarioStateInit(st);
    ScenarioConfig cfg = makeCfg(kScenarioCrouchCancel);
    cfg.ccPercent = kCcPct15;
    main::Settings s;
    memset(&s, 0, sizeof(s));
    CHECK(applyScenarioConfig(st, cfg, s));
    CHECK_EQ(15, static_cast<int>(s.general.playerPercent));
    CHECK_EQ(0, static_cast<int>(s.general.lockPlayerPercent));

    ScenarioStepInput in;
    memset(&in, 0, sizeof(in));
    in.geom = makeBfGeom();
    in.hmnStatus = game::kStatusWait;
    in.cpuStatus = game::kStatusWait;
    in.hmnActionable = true;
    in.cpuActionable = true;

    ScenarioStepAction act;
    stepScenario(st, cfg, in, s, act); // initial warp
    CHECK_EQ(1u, st.resetCount);
    CHECK(act.warpHmn && act.warpCpu);
    stepScenario(st, cfg, in, s, act); // baseline sync (ccDetHitCount = 0)
    CHECK_EQ(0u, st.completionCount);

    // Outcome 3 (kCcDetGroundedCc) absorbs via True CC; full CC -> Punish increments completionCount!
    in.ccDetHitCount = 1u;
    in.ccDetLastOutcome = 3u;
    in.ccDetLastSaved = 6;
    in.cpuActionable = false;
    stepScenario(st, cfg, in, s, act);
    CHECK_EQ(0u, st.completionCount);
    CHECK_EQ(static_cast<int>(kCcAbsorbedHit), static_cast<int>(st.ccPhase));
    CHECK_EQ(static_cast<int>(kCcMethodTrueCc), static_cast<int>(st.ccMethod));
    in.cpuStatus = game::kStatusDamage;
    in.cpuHitstun = 12;
    stepScenario(st, cfg, in, s, act);
    CHECK_EQ(1u, st.completionCount);
    CHECK_EQ(static_cast<int>(kCcPunished), static_cast<int>(st.ccPhase));

    ScenarioHudPlate plate;
    CHECK(formatScenarioStatPlate(st, cfg, plate));
    CHECK_EQ(3, plate.count);
    CHECK(strcmp(plate.rows[0].value, "Punished!") == 0);
    CHECK(strcmp(plate.rows[1].value, "True CC") == 0);

    // Character-accurate 3D Ledge-Grab Box geometry (stage snap pocket + fighter forward & reverse boxes).
    CliffHangParams foxCp = {-4.18f, 8.88f, 11.49f, 9.40f, 5.50f};
    LedgePocketGeom pocket;
    CHECK(computeLedgePocketGeom(in.geom, foxCp, pocket));
    CHECK_EQ(1, static_cast<int>(pocket.valid));
    // Left ledge at -68.4 (dir=+1, outDir=-1): snap X spans [-68.4 - 11.49, -68.4 + 4.18].
    CHECK_NEAR(in.geom.leftLedge.x - 11.49f, pocket.sides[0].snapBox.minX, 0.02f);
    CHECK_NEAR(in.geom.leftLedge.x + 4.18f, pocket.sides[0].snapBox.maxX, 0.02f);

    FighterCliffBoxes fcb;
    computeFighterCliffBoxes(10.0f, 5.0f, 1.0f, foxCp, fcb);
    CHECK_EQ(1, static_cast<int>(fcb.hasForward));
    CHECK_EQ(1, static_cast<int>(fcb.hasReverse));
    CHECK_NEAR(5.82f, fcb.forward.minX, 0.02f);
    CHECK_NEAR(21.49f, fcb.forward.maxX, 0.02f);
    CHECK_NEAR(4.50f, fcb.reverse.minX, 0.02f);
    CHECK_NEAR(10.0f, fcb.reverse.maxX, 0.02f);
}

TEST(scenario_presets, m3_primitives_css_defaults_lucas_override_staling_idle_gate_and_tips)
{
    // 1. Soft CSS default CPU icon table: SDI -> Fox (0x07), Ledgetech -> Marth (0x11), others -> 0xFF.
    CHECK_EQ(0x07, static_cast<int>(drills::scenarioDefaultCpuIcon(kScenarioMultiHitSdi)));
    CHECK_EQ(0x11, static_cast<int>(drills::scenarioDefaultCpuIcon(kScenarioLedgetech)));
    CHECK_EQ(0xFF, static_cast<int>(drills::scenarioDefaultCpuIcon(kScenarioComboLab)));
    CHECK_EQ(0xFF, static_cast<int>(drills::scenarioDefaultCpuIcon(kScenarioOff)));

    // 2. CPU-only Lucas Offense Up override + 0x2A..0x32 (AttackHi4) visual guard.
    main::FighterMechanicsSettings fm;
    memset(&fm, 0, sizeof(fm));
    fm.lucasOffenseUp = 0; // User Lab setting is Default.
    FighterPlan planNoOvr, planForced, planUsmash, planOther;
    buildFighterPlan(kFtLucas, 0x00, false, fm, planNoOvr, false, 0xFFu);
    CHECK_EQ(0, planNoOvr.count);
    buildFighterPlan(kFtLucas, 0x00, false, fm, planForced, false, main::kOffenseCharged);
    CHECK_EQ(2, planForced.count);
    CHECK_EQ(static_cast<int>(kVisLucasOffense), static_cast<int>(planForced.customVisual));
    CHECK_EQ(1, static_cast<int>(planForced.customTier));
    // During U-Smash (0x32 kStatusAttackHi4), Offense Up flag stays charged while customVisual pauses to avoid fighting FitLucas.pac.
    buildFighterPlan(kFtLucas, game::kStatusAttackHi4, false, fm, planUsmash, false, main::kOffenseCharged);
    CHECK_EQ(2, planUsmash.count);
    CHECK_EQ(0, static_cast<int>(planUsmash.customVisual));
    buildFighterPlan(0x06, 0x00, false, fm, planOther, false, main::kOffenseCharged); // Non-Lucas unaffected
    CHECK_EQ(0, planOther.count);

    // 3. Move Staling snapshot/restore: SDI & Ledgetech force moveStaling = 0 and restore on exit.
    ScenarioState st;
    scenarioStateInit(st);
    main::Settings s;
    memset(&s, 0, sizeof(s));
    s.general.moveStaling = 1;
    ScenarioConfig sdiCfg = makeCfg(kScenarioMultiHitSdi);
    CHECK(applyScenarioConfig(st, sdiCfg, s));
    CHECK_EQ(0, static_cast<int>(s.general.moveStaling));
    ScenarioConfig offCfg = makeCfg(kScenarioOff);
    CHECK(applyScenarioConfig(st, offCfg, s));
    CHECK_EQ(1, static_cast<int>(s.general.moveStaling));

    // 4. Idle-input reset gate: holds CPU neutral while P1 holds stick/buttons, except Fox U-Throw Phase 0 grab.
    ScenarioCpuState cs;
    ScenarioCpuInput ci;
    ScenarioCpuOutput co;
    scenarioCpuStateReset(cs);
    memset(&ci, 0, sizeof(ci));
    ci.preset = kScenarioMultiHitSdi;
    ci.sdiRoutineId = kSdiRtLucasUsmash;
    ci.cpuFtKind = 0x1A;
    ci.leniency = ui::pages::kLeniencyNormal;
    ci.cpuCanAct = true;
    ci.cpuLr = 1.0f;
    ci.cpuX = -5.0f;
    ci.hmnX = 5.0f;
    ci.idleGateActive = true;
    stepScenarioCpu(ci, cs, co);
    CHECK(co.active);
    CHECK_EQ(0u, co.buttons); // Held neutral while idleGateActive!

    scenarioCpuStateReset(cs);
    ci.sdiRoutineId = kSdiRtFoxUthrow;
    ci.cpuFtKind = 0x06;
    ci.cpuX = -2.0f;
    ci.hmnX = 2.0f;
    stepScenarioCpu(ci, cs, co);
    CHECK(co.active);
    CHECK_EQ(static_cast<u32>(cpu::button::kAttack | cpu::button::kGuard), co.buttons); // Fox grabs immediately!

    // 5. Matchup Preset canonical CPU mapping covers all 10 curated SDI presets and Ledgetech stays universal.
    ScenarioConfig c = makeCfg(kScenarioMultiHitSdi);
    for (u8 idx = 0u; idx < kSdiMatchupPresetCount; idx++)
    {
        const SdiMatchupPresetDesc* pd = sdiMatchupPresetAt(idx);
        REQUIRE(pd != NULL);
        c.sdiMatchupPreset = idx;
        CHECK_EQ(static_cast<int>(pd->gmKind), static_cast<int>(scenarioCanonicalCpuGmKind(c)));
        CHECK_EQ(static_cast<int>(pd->routineId),
                 static_cast<int>(sdiResolveRoutine(static_cast<int>(pd->ftKind), pd->routineSlot)));
        CHECK_EQ(static_cast<int>(idx),
                 static_cast<int>(sdiMatchupPresetForFighterRoutine(static_cast<int>(pd->ftKind), pd->routineSlot)));
    }
    c.sdiMatchupPreset = 0xFFu;
    CHECK_EQ(0xFF, static_cast<int>(scenarioCanonicalCpuGmKind(c)));

    // Every one of the 45 playable P+ fighters gets >= 1 truthful Routine with zero foreign fighter names.
    static const char* const kForeignNames[] = {
        "Fox", "Lucas", "Squirtle", "Sonic", "Peach", "Pikachu", "MK", "Ness", "Marth", "Falco"
    };
    for (int ft = 0; ft <= 0x31; ft++)
    {
        if (ft == 0x1C || ft == 0x24 || ft == 0x28 || ft == 0x2A || ft == 0x2B) continue;
        u8 rts[kSdiMaxFighterRoutines];
        int cnt = sdiRoutinesForFighter(ft, rts, kSdiMaxFighterRoutines);
        CHECK(cnt >= 1 && cnt <= kSdiMaxFighterRoutines);
        for (int i = 0; i < cnt; i++)
        {
            const char* lbl = sdiRoutineLabel(rts[i]);
            REQUIRE(lbl != NULL && lbl[0] != '\0');
            for (int f = 0; f < 10; f++)
            {
                CHECK(strstr(lbl, kForeignNames[f]) == NULL);
            }
        }
    }

    // New matchup preset CPU scripts (Peach D-Smash, Pikachu U-Air, MK Tornado, Ness PK Fire) emit cleanly.
    {
        ScenarioCpuState s2;
        ScenarioCpuInput i2;
        ScenarioCpuOutput o2;
        memset(&i2, 0, sizeof(i2));
        i2.preset = kScenarioMultiHitSdi;
        i2.cpuCanAct = true;
        i2.cpuLr = 1.0f;
        i2.cpuX = -3.0f;
        i2.hmnX = 3.0f;
        // Peach D-Smash
        scenarioCpuStateReset(s2);
        s2.phase = 1;
        i2.cpuFtKind = 0x0C;
        i2.sdiRoutineId = kSdiRtPeachDsmash;
        stepScenarioCpu(i2, s2, o2);
        CHECK(o2.active && (o2.buttons & cpu::button::kCStick) != 0u && o2.stickY < -0.5f);
        // Meta Knight Mach Tornado (Neutral B)
        scenarioCpuStateReset(s2);
        s2.phase = 1;
        i2.cpuFtKind = 0x16;
        i2.sdiRoutineId = kSdiRtMkTornado;
        stepScenarioCpu(i2, s2, o2);
        CHECK(o2.active && o2.buttons == cpu::button::kSpecial);
        // Ness PK Fire (Side B at mid spacing)
        scenarioCpuStateReset(s2);
        s2.phase = 1;
        i2.cpuFtKind = 0x0A;
        i2.sdiRoutineId = kSdiRtNessPkFire;
        i2.cpuX = -6.0f;
        i2.hmnX = 6.0f;
        stepScenarioCpu(i2, s2, o2);
        CHECK(o2.active && o2.buttons == cpu::button::kSpecial && o2.stickX > 0.5f);
    }

    // Ledgetech uses whatever CPU fighter is loaded across all 45 fighters (no hardcoded canonical CPU).
    c = makeCfg(kScenarioLedgetech);
    c.ledgetechAttack = kLtAtkFsmash;
    CHECK_EQ(0xFF, static_cast<int>(scenarioCanonicalCpuGmKind(c)));
    c.ledgetechAttack = kLtAtkOffDair;
    CHECK_EQ(0xFF, static_cast<int>(scenarioCanonicalCpuGmKind(c)));
}

TEST(scenario_presets, m3_sdi_hitlag_strict_counter_all_presets_and_repeat_tips)
{
    StageGeometry fd = makeFdGeometry();
    cpu::CpuOptions cpuOpts = makeCustomCpuOpts();
    main::ComboTrainerSettings comboCfg = makeCustomComboCfg();
    ScenarioState st;
    ScenarioStepInput in;
    ScenarioStepAction act;

    // 1. Zero false positive + hitlag-strict (x, y) counter:
    //    landing frame shift & moving floor delta & non-flick drift MUST NOT count!
    scenarioStateInit(st);
    ScenarioConfig cfg = makeCfg(kScenarioMultiHitSdi);
    cfg.sdiPreset = kSdiPresetCustom;
    in = makeIdleInput(fd);
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act); // initial warp

    in.hmnStatus = 0x43;
    in.hmnDamageHitlag = true;
    in.hmnHitlag = 5;
    in.hmnHitstun = 14;
    in.hmnActionable = false;
    in.hmnX = 10.0f;
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act); // landing frame (excluded)

    // Interior frame with pure moving-floor motion (dx - floorDx == 0, touchDown == 1) -> 0 SDI inputs!
    in.hmnHitlag = 4;
    in.hmnX = 12.0f;
    in.sdiFloorDx = 2.0f;
    in.sdiTouchDown = 1u;
    in.sdiSampleValid = 1u;
    in.sdiFlickX = 254u;
    in.sdiFlickY = 254u;
    in.sdiFlickNoResetX = 0u;
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    CHECK_EQ(0u, static_cast<unsigned>(st.sdiTotalInputs));

    // Interior frame with sdiSampleValid == 1 and flickX/Y == 0 (held stick, no flick) -> 0 SDI inputs!
    in.hmnHitlag = 3;
    in.hmnX = 15.0f;
    in.sdiFloorDx = 0.0f;
    in.sdiTouchDown = 0u;
    in.sdiSampleValid = 1u;
    in.sdiFlickX = 0u;
    in.sdiFlickY = 0u;
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    CHECK_EQ(0u, static_cast<unsigned>(st.sdiTotalInputs));

    // Exit hitlag with 0 SDI inputs -> MUST grade No SDI (FAIL, completionCount == 0)!
    in.hmnHitlag = 0;
    in.hmnDamageHitlag = false;
    in.hmnHitstun = 0;
    in.hmnActionable = true;
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    CHECK(!st.sdiEscaped);
    CHECK_EQ(static_cast<int>(kSdiOutNoSdi), static_cast<int>(st.sdiOutcome));
    CHECK_EQ(0u, st.completionCount);
    CHECK_EQ(static_cast<int>(kFailSdiNoSdi), static_cast<int>(st.lastFailReason));
    CHECK_EQ(1u, static_cast<unsigned>(st.consecutiveSameFail));
    CHECK_EQ(0u, static_cast<unsigned>(st.activeTipReason)); // 1st fail does not trigger tip yet

    // Repeat identical fail on reps 2 & 3 -> SDI coaching tip triggers on 3rd identical miss!
    for (int rep = 2; rep <= 3; rep++)
    {
        st.pendingReset = true;
        stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
        in.hmnStatus = 0x43;
        in.hmnDamageHitlag = true;
        in.hmnHitlag = 4;
        in.hmnHitstun = 10;
        in.hmnActionable = false;
        stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
        in.hmnHitlag = 0;
        in.hmnDamageHitlag = false;
        in.hmnHitstun = 0;
        in.hmnActionable = true;
        stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
        CHECK_EQ(static_cast<unsigned>(rep), static_cast<unsigned>(st.consecutiveSameFail));
        if (rep == 2)
        {
            CHECK_EQ(0u, static_cast<unsigned>(st.activeTipReason));
        }
    }
    CHECK_EQ(static_cast<int>(kFailSdiNoSdi), static_cast<int>(st.activeTipReason));
    CHECK(st.tipTimer == 180u);
    CHECK(scenarioRepeatTipText(st.activeTipReason) != NULL);

    // 2. Fox U-Throw -> U-Air routine: Hit 1 with genuine dual-flick SDI escapes (PASS),
    //    Hit 2 grades kSdiOutHit2 (FAIL), and whiffed U-Air grades kSdiOutWhiffed (no-contest).
    scenarioStateInit(st);
    cfg = makeCfg(kScenarioMultiHitSdi);
    cfg.sdiRoutine = 0u; // Fox slot 0 = U-Throw -> U-Air
    in = makeIdleInput(fd);
    in.cpuFtKind = 0x06; // Fox
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    // U-Air Hit 1 lands (4f hitlag) + 1 genuine dual-reset SDI flick on interior frame -> escapes!
    in.cpuStatus = game::kStatusAttackAir;
    in.hmnStatus = 0x43;
    in.hmnDamageHitlag = true;
    in.hmnHitlag = 4;
    in.hmnHitstun = 12;
    in.hmnActionable = false;
    in.hmnX = 0.0f;
    in.sdiSampleValid = 1u;
    in.sdiFlickX = 0u;
    in.sdiFlickY = 0u;
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    in.hmnHitlag = 3;
    in.hmnX = 3.5f;
    in.sdiSampleValid = 1u;
    in.sdiFlickX = 254u;
    in.sdiFlickY = 254u;
    in.sdiFlickNoResetX = 0u;
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    in.hmnHitlag = 0;
    in.hmnDamageHitlag = false;
    in.cpuStatus = game::kStatusFall; // U-Air ended without Hit 2!
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    CHECK(st.sdiEscaped);
    CHECK_EQ(static_cast<int>(kSdiOutEscaped), static_cast<int>(st.sdiOutcome));
    CHECK_EQ(1u, st.completionCount);
    CHECK_EQ(1u, static_cast<unsigned>(st.sdiHits[0].inputs));
    CHECK_EQ(3u, static_cast<unsigned>(st.sdiHits[0].possible));

    // Lucas Offense Up U-Smash: survival with SDI grades kSdiOutSurvived!
    scenarioStateInit(st);
    cfg = makeCfg(kScenarioMultiHitSdi);
    cfg.sdiRoutine = 0u; // Lucas slot 0 = Offense U-Smash
    in = makeIdleInput(fd);
    in.cpuFtKind = 0x1A; // Lucas
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    in.cpuStatus = game::kStatusAttackHi4;
    in.hmnStatus = 0x45; // DamageFly
    in.hmnDamageHitlag = true;
    in.hmnHitlag = 8;
    in.hmnHitstun = 35;
    in.hmnActionable = false;
    in.hmnX = 0.0f;
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    in.hmnHitlag = 7;
    in.hmnX = 3.0f;
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    in.hmnHitlag = 6;
    in.hmnX = 6.0f;
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    in.hmnHitlag = 0;
    in.hmnDamageHitlag = false;
    in.hmnY = 120.0f;
    in.hmnVy = -0.2f; // Peaked safely below top blast zone
    for (int f = 0; f < 26 && st.sdiPhase != kSdiGraded; f++)
    {
        stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    }
    CHECK_EQ(static_cast<int>(kSdiGraded), static_cast<int>(st.sdiPhase));
    CHECK(st.sdiEscaped);
    CHECK_EQ(static_cast<int>(kSdiOutSurvived), static_cast<int>(st.sdiOutcome));

    // Fox Drill -> Shine: getting hit by Shine grades kSdiOutHitShine (FAIL).
    scenarioStateInit(st);
    cfg = makeCfg(kScenarioMultiHitSdi);
    cfg.sdiRoutine = 1u; // Fox slot 1 = Drill -> Shine
    in = makeIdleInput(fd);
    in.cpuFtKind = 0x06; // Fox
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    in.cpuStatus = game::kStatusAttackAir;
    in.hmnDamageHitlag = true;
    in.hmnHitlag = 4;
    in.hmnHitstun = 10;
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    in.cpuStatus = game::kStatusSpecialLw; // Shine connects!
    in.hmnHitlag = 5;
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    in.hmnHitlag = 0;
    in.hmnDamageHitlag = false;
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    CHECK_EQ(static_cast<int>(kSdiGraded), static_cast<int>(st.sdiPhase));
    CHECK(!st.sdiEscaped);
    CHECK_EQ(static_cast<int>(kSdiOutHitShine), static_cast<int>(st.sdiOutcome));
}

TEST(scenario_presets, m3_ledgetech_offstage_spike_and_press_vs_wall_diagnostics)
{
    StageGeometry bf = makeBattlefieldGeometry();
    cpu::CpuOptions cpuOpts = makeCustomCpuOpts();
    main::ComboTrainerSettings comboCfg = makeCustomComboCfg();
    ScenarioState st;
    ScenarioStepInput in;
    ScenarioStepAction act;

    // 1. Mode 1 (Offstage Spike): revival spawn capped <= 50u from ledge, Hold Active hovers CPU offstage,
    //    Timed Swing runs offstage -> fires D-Air -> sets kCpuFlagDone to hand off recovery to PPlusAi!
    ScenarioConfig spCfg = makeCfg(kScenarioLedgetech);
    spCfg.ledgetechAttack = kLtAtkOffDair;
    spCfg.ledgetechTiming = kLtTimeHoldActive;
    spCfg.ledgetechStart = kLtStartRevival;
    ScenarioSpawns sp;
    u32 rng = 77u;
    computeScenarioSpawnsEx(spCfg, -1, rng, bf, sp);
    CHECK(sp.valid);
    CHECK(sp.hmnRevivalPlat);
    CHECK(fabsf(sp.hmnX - bf.rightLedge.x) <= 50.0f);
    CHECK(sp.cpuFalling); // Hold Active spawns CPU airborne offstage!

    ScenarioCpuState cs;
    ScenarioCpuInput ci;
    ScenarioCpuOutput co;
    scenarioCpuStateReset(cs);
    memset(&ci, 0, sizeof(ci));
    ci.preset = kScenarioLedgetech;
    ci.ledgetechAttack = kLtAtkOffDair;
    ci.ledgetechTiming = kLtTimeTimed;
    ci.leniency = ui::pages::kLeniencyNormal;
    ci.cpuCanAct = true;
    ci.cpuLr = 1.0f;
    ci.outward = 1.0f;
    ci.ledgeX = bf.rightLedge.x;
    ci.ledgeY = bf.rightLedge.y;
    ci.cpuX = bf.rightLedge.x - 4.0f;
    ci.cpuY = 0.0f;
    ci.hmnX = bf.rightLedge.x + 12.0f;
    ci.hmnY = -12.0f;
    ci.hmnVx = -0.3f;
    ci.hmnVy = 0.4f;
    ci.hmnAir = true;
    // Phase 0 -> triggers run-off toward outward.
    stepScenarioCpu(ci, cs, co);
    CHECK(co.active && co.stickX > 0.5f);
    // Phase 1 -> crosses offstage into airborne Phase 2.
    ci.cpuAir = true;
    ci.cpuCanAct = false;
    ci.cpuX = bf.rightLedge.x + 10.0f;
    stepScenarioCpu(ci, cs, co);
    CHECK(co.active);
    // Phase 2 -> fires C-Stick D-Air when aligned over HMN.
    stepScenarioCpu(ci, cs, co);
    CHECK(co.active && (co.buttons & cpu::button::kCStick) != 0 && co.stickY < -0.9f);
    // Phase 3 -> once hitstun lands on HMN, hands off (!co.active) for PPlusAi recovery!
    ci.hmnHitstun = 20;
    stepScenarioCpu(ci, cs, co);
    CHECK(!co.active);

    // 2. PassiveWall -> PassiveWallJump within 7f upgrades outcome WITHOUT double-incrementing completionCount!
    scenarioStateInit(st);
    ScenarioConfig cfg = makeCfg(kScenarioLedgetech);
    in = makeIdleInput(bf);
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act); // initial warp
    in.hmnStatus = game::kStatusPassiveWall;
    in.hmnAir = true;
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    CHECK_EQ(static_cast<int>(kLtOutWallTech), static_cast<int>(st.ltOutcome));
    CHECK_EQ(1u, st.completionCount);

    in.hmnStatus = game::kStatusPassiveWallJump; // PassiveWallJump 1 frame later!
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    CHECK_EQ(static_cast<int>(kLtOutWallJumpTech), static_cast<int>(st.ltOutcome));
    CHECK_EQ(1u, st.completionCount); // NO double-count!
    // Recover to ledge for 24f -> early auto-reset triggers cleanly!
    in.hmnStatus = 0x75; // CliffWait
    for (int f = 0; f < 30 && !act.warpHmn; f++)
    {
        stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    }
    CHECK(act.warpHmn);
    CHECK_EQ(1u, st.completionCount);

    // 3. Diagnostic WallBounce timing: mashing L/R inside 41f lockout -> Lockout: N!
    scenarioStateInit(st);
    in = makeIdleInput(bf);
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    in.hmnAir = true;
    in.hmnStatus = 0x0E; // Fall
    in.hmnButtons = cpu::button::kGuard;
    in.hmnTriggerButtons = cpu::button::kGuard;
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act); // 1st guard press
    in.hmnButtons = 0u;
    in.hmnTriggerButtons = 0u;
    for (int f = 0; f < 10; f++)
    {
        stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    }
    in.hmnButtons = cpu::button::kGuard;
    in.hmnTriggerButtons = cpu::button::kGuard;
    in.hmnHitlag = 4;
    in.hmnDamageHitlag = true;
    in.hmnHitstun = 25;
    in.hmnStatus = 0x45; // DamageFly
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act); // 2nd guard press inside 41f lockout + hit lands
    in.hmnHitlag = 0;
    in.hmnDamageHitlag = false;
    in.hmnButtons = 0u;
    in.hmnTriggerButtons = 0u;
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    in.hmnStatus = game::kStatusDamageFlyReflectLr; // WallBounce (0x4B)
    in.hmnTouchWall = true;
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    CHECK_EQ(static_cast<int>(kLtOutWallBounce), static_cast<int>(st.ltOutcome));
    CHECK(st.ltLockoutLeft > 0u);
    CHECK_EQ(0u, st.completionCount);

    ScenarioHudPlate plate;
    CHECK(formatScenarioStatPlate(st, cfg, plate));
    CHECK(strcmp(plate.rows[0].value, "Wall Bounce") == 0);
    CHECK(strncmp(plate.rows[1].value, "Lockout:", 8) == 0);

    // 4. Diagnostic NoTech: pressed shield within 20f of KO without hitting wall -> X/20 No Wall!
    scenarioStateInit(st);
    in = makeIdleInput(bf);
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    in.hmnHitlag = 4;
    in.hmnDamageHitlag = true;
    in.hmnHitstun = 20;
    in.hmnStatus = 0x45;
    in.hmnAir = true;
    in.hmnButtons = cpu::button::kGuard;
    in.hmnTriggerButtons = cpu::button::kGuard;
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act); // hit lands + tech press
    in.hmnHitlag = 0;
    in.hmnDamageHitlag = false;
    in.hmnButtons = 0u;
    in.hmnTriggerButtons = 0u;
    for (int f = 0; f < 5; f++)
    {
        stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    }
    in.hmnOutOfPlay = true; // Missed wall & died
    stepScenario(st, cfg, in, cpuOpts, comboCfg, act);
    CHECK_EQ(static_cast<int>(kLtOutNoTech), static_cast<int>(st.ltOutcome));
    CHECK(!st.ltTouchedWall);
    CHECK(formatScenarioStatPlate(st, cfg, plate));
    CHECK(strcmp(plate.rows[0].value, "No Tech") == 0);
    CHECK(strstr(plate.rows[1].value, "No Wall") != NULL);
}

TEST(scenario_presets, m4_slideoff_real_pass_multihit_techroll_tip_and_punish_shield)
{
    StageGeometry bf = makeBattlefieldGeometry();
    main::Settings s;
    memset(&s, 0, sizeof(s));
    ScenarioState st;
    ScenarioStepInput in;
    ScenarioStepAction act;

    // 1. Canonical CSS default CPU icon: Slide-Off -> Marth (0x11), CC -> Fox (0x07).
    CHECK_EQ(0x11, static_cast<int>(drills::scenarioDefaultCpuIcon(kScenarioSlideOff)));
    CHECK_EQ(0x07, static_cast<int>(drills::scenarioDefaultCpuIcon(kScenarioCrouchCancel)));

    // 2. Slide-Off Preset 0 (Marth U-Air): Standing default, 9u edge dist, D-Pad spacing offset 5..14u,
    //    genuine Fall across edgeX in hitstun passes & opens 75f punish shield window,
    //    Tech Roll (PassiveFb) fails & triggers repeat coaching tip after 2 consecutive misses.
    scenarioStateInit(st);
    ScenarioConfig cfg = makeCfg(kScenarioSlideOff);
    cfg.slideOffPreset = kSlidePresetMarth;
    cfg.slideOffStart = kSlideStartStanding;
    cfg.spacingOffset = -3; // 9 - 3 = 6u from lip
    CHECK_EQ(0x13, static_cast<int>(scenarioCanonicalCpuGmKind(cfg))); // Marth
    in = makeIdleInput(bf);
    stepScenario(st, cfg, in, s, act);
    CHECK(act.warpHmn && act.warpCpu);
    CHECK(!act.spawns.hmnDownWait && !act.spawns.hmnTumbleDrop);
    CHECK_NEAR(6.0f, st.slideEdgeDist, 0.25f);

    // Genuine Slide-Off: hitstun -> cross edgeX -> kStatusFall -> PASS + 75f punish shield!
    in.hmnAir = false;
    in.hmnStatus = game::kStatusWait;
    in.hmnX = st.slideTargetEdgeX - st.slideOutDir * 6.0f;
    in.hmnY = st.slideTargetPlatY;
    stepScenario(st, cfg, in, s, act);
    in.hmnAir = true;
    in.hmnStatus = game::kStatusDamageFly;
    in.hmnHitstun = 18;
    in.hmnX = st.slideTargetEdgeX + st.slideOutDir * 1.5f;
    stepScenario(st, cfg, in, s, act);
    CHECK(!st.sawSlideOff);
    in.hmnStatus = game::kStatusFall;
    in.hmnEnteredFall = true;
    in.hmnHitstun = 10;
    stepScenario(st, cfg, in, s, act);
    CHECK(st.sawSlideOff);
    CHECK_EQ(static_cast<int>(kSlideOutPass), static_cast<int>(st.slideOutcome));
    CHECK_EQ(45, static_cast<int>(st.slidePunishFrames));
    CHECK_EQ(1u, st.completionCount);

    // CPU driver holds Guard while holdShieldWin is active.
    ScenarioCpuState cs;
    ScenarioCpuInput ci;
    ScenarioCpuOutput co;
    scenarioCpuStateReset(cs);
    memset(&ci, 0, sizeof(ci));
    ci.preset = kScenarioSlideOff;
    ci.holdShieldWin = true;
    stepScenarioCpu(ci, cs, co);
    CHECK(co.active && co.buttons == static_cast<u32>(cpu::button::kGuard));

    // Tech Roll on platform fails with kSlideOutTechRoll and fires kFailSlideTechRoll tip on 2nd fail.
    for (int rep = 0; rep < 2; rep++)
    {
        st.pendingReset = true;
        in = makeIdleInput(bf);
        stepScenario(st, cfg, in, s, act);
        in.hmnStatus = game::kStatusDamage;
        in.hmnHitstun = 12;
        in.hmnAir = false;
        stepScenario(st, cfg, in, s, act);
        in.hmnStatus = game::kStatusPassiveFb;
        in.hmnEnteredTechRoll = true;
        in.hmnHitstun = 0;
        stepScenario(st, cfg, in, s, act);
        CHECK_EQ(static_cast<int>(kSlideOutTechRoll), static_cast<int>(st.slideOutcome));
    }
    CHECK_EQ(static_cast<int>(kFailSlideTechRoll), static_cast<int>(st.activeTipReason));
    CHECK(scenarioRepeatTipText(kFailSlideTechRoll) != NULL);

    // 3. Grounded non-tumble slide-off (0x43 -> 0x44), Punished! upgrade, self-teaching Panel B, & Timing Cue FSM.
    scenarioStateInit(st);
    cfg = makeCfg(kScenarioSlideOff);
    cfg.slideTimingCue = 1u;
    in = makeIdleInput(bf);
    stepScenario(st, cfg, in, s, act);
    CHECK(act.spawns.cpuSlideRise && act.spawns.hmnSlideLag);
    CHECK_EQ(static_cast<int>(kSlideCueReady), static_cast<int>(st.slideCuePhase));

    // Grounded 0x43 hit triggers NOW! (18f: 12f hold + 6f fade) and grades 0x43 -> 0x44 slide-off cleanly!
    in.hmnAir = false;
    in.hmnStatus = game::kStatusDamage;
    in.hmnDamageHitlag = true;
    in.hmnHitlag = 5;
    in.hmnHitstun = 16;
    in.hmnX = st.slideTargetEdgeX - st.slideOutDir * 2.0f;
    in.hmnY = st.slideTargetPlatY;
    stepScenario(st, cfg, in, s, act);
    CHECK_EQ(static_cast<int>(kSlideCueNow), static_cast<int>(st.slideCuePhase));
    CHECK_EQ(18u, static_cast<unsigned>(st.slideCueTimer));

    // While in hitlag, NOW! holds at 18 without ticking down prematurely.
    in.hmnHitlag = 4;
    stepScenario(st, cfg, in, s, act);
    CHECK_EQ(18u, static_cast<unsigned>(st.slideCueTimer));

    // Slide off platform edge from 0x43 -> 0x44 (grounded non-tumble slide-off!) -> Slid Off! + Saved 15f Lag!
    in.hmnDamageHitlag = false;
    in.hmnHitlag = 0;
    in.hmnAir = true;
    in.hmnStatus = game::kStatusDamageAir;
    in.hmnHitstun = 15;
    in.hmnX = st.slideTargetEdgeX + st.slideOutDir * 1.5f;
    stepScenario(st, cfg, in, s, act);
    CHECK_EQ(static_cast<int>(kSlideOutPass), static_cast<int>(st.slideOutcome));
    CHECK_EQ(15u, static_cast<unsigned>(st.slideSavedLag));
    ScenarioHudPlate plate;
    CHECK(formatScenarioStatPlate(st, cfg, plate));
    CHECK(strcmp(plate.rows[0].value, "Slid Off!") == 0);
    CHECK(strcmp(plate.rows[1].value, "Saved 15f Lag") == 0);

    // Punish CPU during punish window -> upgrades cleanly to Punished! + Punish +Nf!
    in.cpuHitstun = 12;
    stepScenario(st, cfg, in, s, act);
    CHECK_EQ(static_cast<int>(kSlideOutPunished), static_cast<int>(st.slideOutcome));
    CHECK(formatScenarioStatPlate(st, cfg, plate));
    CHECK(strcmp(plate.rows[0].value, "Punished!") == 0);
    CHECK(strcmp(plate.rows[1].value, "Punish +1f") == 0);

    // Self-teaching Panel B coaching cues on all 3 fail outcomes:
    st.slideOutcome = kSlideOutLaunched;
    CHECK(formatScenarioStatPlate(st, cfg, plate));
    CHECK(strcmp(plate.rows[0].value, "No ASDI-Down") == 0);
    CHECK(strcmp(plate.rows[1].value, "Hold C-Down") == 0);
    st.slideOutcome = kSlideOutTechRoll;
    CHECK(formatScenarioStatPlate(st, cfg, plate));
    CHECK(strcmp(plate.rows[0].value, "Tech Rolled") == 0);
    CHECK(strcmp(plate.rows[1].value, "No L/R") == 0);
    st.slideOutcome = kSlideOutStuck;
    CHECK(formatScenarioStatPlate(st, cfg, plate));
    CHECK(strcmp(plate.rows[0].value, "Stopped Short") == 0);
    CHECK(strcmp(plate.rows[1].value, "DI Out") == 0);

    // Timing Cue: Off hides the cue completely.
    cfg.slideTimingCue = 0u;
    stepScenario(st, cfg, in, s, act);
    CHECK_EQ(static_cast<int>(kSlideCueHidden), static_cast<int>(st.slideCuePhase));
}

TEST(scenario_presets, m4_cc_presets_percents_punish_and_intang_flash)
{
    StageGeometry bf = makeBattlefieldGeometry();
    main::Settings s;
    memset(&s, 0, sizeof(s));
    ScenarioState st;
    ScenarioStepInput in;
    ScenarioStepAction act;

    // 1. Crouch Cancel respects user's chosen opponent (no forced Fox/Marth/Sheik),
    //    sets P1 Damage tiers without locking Random %, and enables CPU auto L-Cancel.
    ScenarioConfig cfg = makeCfg(kScenarioCrouchCancel);
    cfg.ccPreset = kCcSitStanding;
    cfg.ccPercent = kCcPct30;
    CHECK_EQ(0xFFu, static_cast<unsigned>(scenarioCanonicalCpuGmKind(cfg)));
    scenarioStateInit(st);
    CHECK(applyScenarioConfig(st, cfg, s));
    CHECK_EQ(30, static_cast<int>(s.general.playerPercent));
    CHECK_EQ(0, static_cast<int>(s.general.lockPlayerPercent));
    CHECK_EQ(1, static_cast<int>(s.cpu.options.autoLCancel));
    cfg.ccPreset = kCcSitRunUp;
    CHECK_EQ(0xFFu, static_cast<unsigned>(scenarioCanonicalCpuGmKind(cfg)));
    cfg.ccPreset = kCcSitVsGrab;
    CHECK_EQ(0xFFu, static_cast<unsigned>(scenarioCanonicalCpuGmKind(cfg)));

    // 2. Floorhug pass followed by clean punish before CPU acts grades kCcOutPunished (full CC -> Punish);
    //    late swing after CPU becomes actionable triggers techFlashCpu + kCcOutLate!
    cfg.ccPreset = kCcSitStanding;
    cfg.ccPercent = kCcPct15;
    scenarioStateInit(st);
    in = makeIdleInput(bf);
    stepScenario(st, cfg, in, s, act); // initial warp
    stepScenario(st, cfg, in, s, act); // baseline sync (ccDetHitCount = 0)
    in.ccDetHitCount = 1u;
    in.ccDetLastOutcome = 3u; // kCcDetGroundedCc
    in.ccDetLastSaved = 5;
    in.cpuActionable = false;
    stepScenario(st, cfg, in, s, act);
    CHECK_EQ(static_cast<int>(kCcAbsorbedHit), static_cast<int>(st.ccPhase));
    CHECK_EQ(static_cast<int>(kCcMethodTrueCc), static_cast<int>(st.ccMethod));
    CHECK_EQ(0u, st.completionCount); // Streak/completion requires full CC -> Punish!
    // P1 punishes CPU before CPU becomes actionable -> Punished!
    in.cpuHitstun = 12;
    in.cpuStatus = game::kStatusDamage;
    stepScenario(st, cfg, in, s, act);
    CHECK_EQ(static_cast<int>(kCcPunished), static_cast<int>(st.ccPhase));
    CHECK_EQ(static_cast<int>(kCcOutPunished), static_cast<int>(st.ccOutcome));
    CHECK_EQ(1u, st.completionCount);

    // Next rep: CPU becomes actionable first -> techFlashCpu fires, late P1 attack grades kCcOutLate!
    st.pendingReset = true;
    in = makeIdleInput(bf);
    in.ccDetHitCount = 1u;
    stepScenario(st, cfg, in, s, act);
    stepScenario(st, cfg, in, s, act); // baseline sync (ccDetHitCount = 1)
    in.ccDetHitCount = 2u;
    in.ccDetLastOutcome = 3u;
    in.ccDetLastSaved = 5;
    in.cpuActionable = false;
    stepScenario(st, cfg, in, s, act);
    in.cpuActionable = true;
    in.cpuAir = false;
    stepScenario(st, cfg, in, s, act);
    CHECK(act.techFlashCpu);
    CHECK_EQ(static_cast<int>(kCcLateFlashed), static_cast<int>(st.ccPhase));
    stepScenario(st, cfg, in, s, act);
    in.hmnStatus = game::kStatusAttack;
    in.hmnAttackActive = true;
    stepScenario(st, cfg, in, s, act);
    CHECK_EQ(static_cast<int>(kCcOutLate), static_cast<int>(st.ccOutcome));
    CHECK(st.ccLateFrames >= 1u);
}

TEST(scenario_presets, m4_shield_drop_height_matched_and_all_exit_diagnostics)
{
    StageGeometry bf = makeBattlefieldGeometry();
    main::Settings s;
    memset(&s, 0, sizeof(s));
    ScenarioState st;
    ScenarioStepInput in;
    ScenarioStepAction act;

    // 1. On-Plat attack spawns CPU directly on the chosen platform beside P1.
    ScenarioConfig onCfg = makeCfg(kScenarioShieldDrop);
    onCfg.shieldDropAttack = kSdAtkOnPlat;
    onCfg.shieldDropPlat = kSdPlatLeft;
    u32 rng = 99u;
    ScenarioSpawns sp;
    computeScenarioSpawnsEx(onCfg, -1, rng, bf, sp);
    CHECK(sp.hasPlatform);
    CHECK_NEAR(27.2f, sp.cpuY, 0.1f);
    CHECK_NEAR(27.2f, sp.hmnY, 0.1f);

    // 2. Clean Shield Drop reports exact Drop fN + Axe/UCF method;
    //    Spotdodge x3 triggers kFailSdSpotDodge coaching tip; MissFoot grades kSdExitSlidOff (Unscored).
    scenarioStateInit(st);
    ScenarioConfig cfg = makeCfg(kScenarioShieldDrop);
    in = makeIdleInput(bf);
    stepScenario(st, cfg, in, s, act);
    in.hmnStatus = game::kStatusGuardDamage;
    in.hmnShieldStun = 6;
    in.hmnY = 27.2f;
    stepScenario(st, cfg, in, s, act);
    in.hmnStatus = game::kStatusGuard;
    in.hmnShieldStun = 0;
    stepScenario(st, cfg, in, s, act); // 1f after shieldstun
    in.hmnStatus = game::kStatusPass;
    in.hmnEnteredPass = true;
    in.sdDroppedNow = true;
    in.sdMethod = kSdMethodAxe;
    in.hmnAir = true;
    stepScenario(st, cfg, in, s, act);
    CHECK(st.sawShieldDrop);
    CHECK_EQ(static_cast<int>(kSdExitPass), static_cast<int>(st.sdExitKind));
    CHECK_EQ(static_cast<int>(kSdMethodAxe), static_cast<int>(st.sdMethod));
    CHECK_EQ(2, static_cast<int>(st.sdDropFrames));

    // Spotdodge x3 triggers kFailSdSpotDodge tip cleanly.
    for (int rep = 0; rep < 3; rep++)
    {
        st.pendingReset = true;
        in = makeIdleInput(bf);
        stepScenario(st, cfg, in, s, act);
        in.hmnStatus = game::kStatusGuard;
        in.hmnY = 27.2f;
        stepScenario(st, cfg, in, s, act);
        in.hmnStatus = game::kStatusEscape;
        stepScenario(st, cfg, in, s, act);
        CHECK_EQ(static_cast<int>(kSdExitSpotDodge), static_cast<int>(st.sdExitKind));
    }
    CHECK_EQ(static_cast<int>(kFailSdSpotDodge), static_cast<int>(st.activeTipReason));

    // MissFoot (0x7E) grades Unscored Slid Off (never counts as failure).
    st.pendingReset = true;
    in = makeIdleInput(bf);
    stepScenario(st, cfg, in, s, act);
    in.hmnStatus = game::kStatusGuard;
    in.hmnY = 27.2f;
    stepScenario(st, cfg, in, s, act);
    in.hmnStatus = game::kStatusMissFoot;
    in.hmnEnteredMissFoot = true;
    stepScenario(st, cfg, in, s, act);
    CHECK_EQ(static_cast<int>(kSdExitSlidOff), static_cast<int>(st.sdExitKind));
}

TEST(scenario_presets, m4_shield_pressure_getup_late_shffl_and_oos_punish)
{
    StageGeometry bf = makeBattlefieldGeometry();
    main::Settings s;
    memset(&s, 0, sizeof(s));
    ScenarioState st;
    ScenarioStepInput in;
    ScenarioStepAction act;

    // 1. Defense Getup Attack spawns CPU with cpuDownWait = true, and CPU driver presses Attack from DownWait (0x4D)
    //    once Defense FSM enters kSpDefAttack (shieldDefCpuCanAct == true).
    ScenarioConfig cfg = makeCfg(kScenarioShieldPressure);
    cfg.shieldRole = kShieldRoleDefense;
    cfg.shieldDefAttack = kShieldDefGetup;
    cfg.shieldDefRandomDelay = 0; // deterministic 10f windup
    scenarioStateInit(st);
    in = makeIdleInput(bf);
    stepScenario(st, cfg, in, s, act);
    CHECK(act.cpuDownWait);

    ScenarioCpuState cs;
    ScenarioCpuInput ci;
    ScenarioCpuOutput co;
    scenarioCpuStateReset(cs);
    memset(&ci, 0, sizeof(ci));
    ci.preset = kScenarioShieldPressure;
    ci.shieldRole = kShieldRoleDefense;
    ci.shieldDefAttack = kShieldDefGetup;
    ci.shieldDefCpuCanAct = false;
    ci.cpuStatus = game::kStatusDownWait;
    ci.rng = 42u;
    stepScenarioCpu(ci, cs, co);
    CHECK(co.active && co.buttons == 0u);
    ci.shieldDefCpuCanAct = true;
    stepScenarioCpu(ci, cs, co);
    CHECK_EQ(static_cast<u32>(cpu::button::kAttack), co.buttons);

    // 2. Defense FSM: WaitShield -> Windup (10f) -> Attack -> Block -> PunishWin (exact Act OoS f2) -> Punished (f2).
    in.hmnStatus = game::kStatusGuard;
    stepScenario(st, cfg, in, s, act); // WaitShield -> Windup (timer = 10)
    CHECK_EQ(static_cast<int>(kSpDefWindup), static_cast<int>(st.spDefPhase));
    for (int f = 0; f < 10; f++) stepScenario(st, cfg, in, s, act);
    CHECK_EQ(static_cast<int>(kSpDefAttack), static_cast<int>(st.spDefPhase));
    in.hmnStatus = game::kStatusGuardDamage;
    in.hmnShieldStun = 8;
    in.cpuStatus = game::kStatusDownStandAttack;
    in.cpuActionable = false;
    stepScenario(st, cfg, in, s, act);
    CHECK_EQ(static_cast<int>(kSpDefPunishWin), static_cast<int>(st.spDefPhase));
    CHECK_EQ(static_cast<int>(kOosOutBlocked), static_cast<int>(st.oosLastResult));
    // Frame 1 post-shieldstun still in Guard, Frame 2 acts OoS (JumpSquat) -> Act OoS = f2!
    in.hmnStatus = game::kStatusGuard;
    in.hmnShieldStun = 0;
    stepScenario(st, cfg, in, s, act);
    in.hmnStatus = game::kStatusJumpSquat;
    stepScenario(st, cfg, in, s, act);
    in.cpuStatus = game::kStatusDamage;
    in.cpuHitstun = 14;
    stepScenario(st, cfg, in, s, act);
    CHECK_EQ(static_cast<int>(kSpDefResolved), static_cast<int>(st.spDefPhase));
    CHECK_EQ(static_cast<int>(kOosOutPunished), static_cast<int>(st.oosLastResult));
    CHECK_EQ(2, static_cast<int>(st.oosActFrame));
    CHECK_EQ(1u, st.completionCount);
    CHECK_EQ(1u, st.scenarioStreak);
    ScenarioHudPlate defPlate;
    CHECK(formatScenarioStatPlate(st, cfg, defPlate));
    CHECK(strcmp(defPlate.rows[0].value, "Punished (f2)") == 0);
}

TEST(scenario_presets, pass_c_shield_pressure_offense_and_defense_fsms_and_autoreset_off)
{
    StageGeometry bf = makeBattlefieldGeometry();
    main::Settings s;
    memset(&s, 0, sizeof(s));
    ScenarioState st;
    ScenarioStepInput in;
    ScenarioStepAction act;
    ScenarioHudPlate plate;

    // 1. Offense FSM: 2-hit string with 2f gap -> Punished freezes Gap=2f & String=2 (NEVER zeroed on fail!),
    //    and frozen Panel B survives auto-reset warp until next rep's first shield hit!
    ScenarioConfig cfg = makeCfg(kScenarioShieldPressure, 1);
    cfg.shieldRole = kShieldRoleOffense;
    cfg.oosAction = kOosGrab;
    scenarioStateInit(st);
    in = makeIdleInput(bf);
    stepScenario(st, cfg, in, s, act); // initial warp
    CHECK_EQ(static_cast<int>(kSpOffReady), static_cast<int>(st.spOffPhase));
    // Hit 1 on shield
    in.cpuStatus = game::kStatusGuardDamage;
    in.cpuShieldStun = 4;
    stepScenario(st, cfg, in, s, act);
    CHECK_EQ(static_cast<int>(kSpOffPressure), static_cast<int>(st.spOffPhase));
    CHECK_EQ(1u, st.spOffStringHits);
    // 2f actionable gap on CPU
    in.cpuStatus = game::kStatusGuard;
    in.cpuShieldStun = 0;
    in.cpuActionable = true;
    stepScenario(st, cfg, in, s, act);
    stepScenario(st, cfg, in, s, act);
    // Hit 2 on shield -> records 2f gap, String = 2
    in.cpuStatus = game::kStatusGuardDamage;
    in.cpuShieldStun = 4;
    in.cpuActionable = false;
    stepScenario(st, cfg, in, s, act);
    CHECK_EQ(2u, st.spOffStringHits);
    CHECK(st.spOffHasGap && st.spOffLastGap == 2u);
    // CPU Grab OoS punishes P1!
    in.cpuStatus = game::kStatusCatch;
    in.cpuShieldStun = 0;
    in.hmnStatus = game::kStatusCapturePulled;
    stepScenario(st, cfg, in, s, act);
    CHECK_EQ(static_cast<int>(kSpOffResolved), static_cast<int>(st.spOffPhase));
    CHECK_EQ(static_cast<int>(kSpOffOutPunished), static_cast<int>(st.spOffResult));
    CHECK_EQ(2u, st.spOffDispString);
    CHECK_EQ(2u, st.spOffBestString);
    // Bounded 26f feel beat -> clean auto-reset warp while keeping frozen Panel B!
    for (int f = 0; f < 26; f++) stepScenario(st, cfg, in, s, act);
    CHECK(act.warpHmn && act.warpCpu);
    CHECK_EQ(static_cast<int>(kSpOffReady), static_cast<int>(st.spOffPhase));
    CHECK(formatScenarioStatPlate(st, cfg, plate));
    CHECK(strcmp(plate.rows[0].value, "Punished") == 0);
    CHECK(strcmp(plate.rows[2].value, "2 (Best 2)") == 0);

    // 2. Offense FSM: Cross-up vs Safe with honest Adv on Row 2!
    in = makeIdleInput(bf);
    in.cpuStatus = game::kStatusGuardDamage;
    in.cpuShieldStun = 4;
    in.lastAdvShield = 1;
    in.lastAdvValue = -2;
    in.lastAdvFrame = 99;
    stepScenario(st, cfg, in, s, act);
    in.cpuStatus = game::kStatusCatch; // CPU swings Grab OoS
    in.cpuShieldStun = 0;
    stepScenario(st, cfg, in, s, act);
    // CPU whiffs while P1 crossed up behind CPU (hmnX > cpuX, cpuLr = -1 -> (hmnX-cpuX)*cpuLr < 0)
    in.cpuStatus = game::kStatusGuard;
    in.cpuActionable = true;
    in.cpuLr = -1.0f;
    in.cpuX = 0.0f;
    in.hmnX = 10.0f;
    for (int f = 0; f < 6; f++) stepScenario(st, cfg, in, s, act);
    CHECK_EQ(static_cast<int>(kSpOffResolved), static_cast<int>(st.spOffPhase));
    CHECK_EQ(static_cast<int>(kSpOffOutCrossUp), static_cast<int>(st.spOffResult));
    CHECK(formatScenarioStatPlate(st, cfg, plate));
    CHECK(strcmp(plate.rows[0].value, "Cross-up") == 0);
    CHECK(strcmp(plate.rows[1].label, "Adv") == 0 && strcmp(plate.rows[1].value, "-2f") == 0);

    // 3. Defense FSM: dropping shield early during windup returns cleanly to kSpDefWaitShield;
    //    Random Delay = On rolls 8..36f; raw Hit -> kOosOutHit & Streak = 0.
    ScenarioConfig dCfg = makeCfg(kScenarioShieldPressure, 1);
    dCfg.shieldRole = kShieldRoleDefense;
    dCfg.shieldDefRandomDelay = 1;
    scenarioStateInit(st);
    in = makeIdleInput(bf);
    stepScenario(st, dCfg, in, s, act);
    in.hmnStatus = game::kStatusGuard;
    stepScenario(st, dCfg, in, s, act);
    CHECK_EQ(static_cast<int>(kSpDefWindup), static_cast<int>(st.spDefPhase));
    CHECK(st.spDefTimer >= 8u && st.spDefTimer <= 36u);
    in.hmnStatus = game::kStatusWait; // drop shield early!
    stepScenario(st, dCfg, in, s, act);
    CHECK_EQ(static_cast<int>(kSpDefWaitShield), static_cast<int>(st.spDefPhase));

    // 3b. Defense FSM idle gate: carried-over held shield button across reset stays in kSpDefWaitShield until release,
    //     while persistent Tap Jump bit (0x8000 MASK_FLICK_JUMP) does NOT block neutral release!
    scenarioStateInit(st);
    in = makeIdleInput(bf);
    stepScenario(st, dCfg, in, s, act);
    in.hmnStatus = game::kStatusGuard;
    in.hmnButtons = 0x8000u | (1u << 3); // Tap Jump flag + carried-over L/R shield still held
    stepScenario(st, dCfg, in, s, act);
    CHECK(st.idleGatePending);
    CHECK_EQ(static_cast<int>(kSpDefWaitShield), static_cast<int>(st.spDefPhase));
    in.hmnButtons = 0x8000u; // shield released (only persistent Tap Jump bit remains) -> clears immediately
    stepScenario(st, dCfg, in, s, act);
    CHECK(!st.idleGatePending);
    CHECK_EQ(static_cast<int>(kSpDefWindup), static_cast<int>(st.spDefPhase));

    // 4. Crouch Cancel Auto-Reset Off: Rep 1 Pass -> cooldown -> Rep 2 does NOT inherit false Pass/XLU!
    ScenarioConfig ccCfg = makeCfg(kScenarioCrouchCancel, 0);
    scenarioStateInit(st);
    in = makeIdleInput(bf);
    stepScenario(st, ccCfg, in, s, act); // initial warp
    stepScenario(st, ccCfg, in, s, act); // baseline sync
    in.ccDetHitCount = 1u;
    in.ccDetLastOutcome = 3u;
    in.cpuActionable = false;
    stepScenario(st, ccCfg, in, s, act);
    CHECK_EQ(static_cast<int>(kCcAbsorbedHit), static_cast<int>(st.ccPhase));
    in.cpuActionable = true;
    for (int f = 0; f < 60; f++) stepScenario(st, ccCfg, in, s, act);
    CHECK_EQ(static_cast<int>(kCcWaitHit), static_cast<int>(st.ccPhase));
    CHECK(!act.warpCpu);
}

TEST(scenario_presets, m4_grab_defense_clatter_speed_mixup_and_throw_di_grading)
{
    StageGeometry fd = makeFdGeometry();
    main::Settings s;
    memset(&s, 0, sizeof(s));
    ScenarioState st;
    ScenarioStepInput in;
    ScenarioStepAction act;

    // 1. Throw DI mode auto-enables DI Display and restores it cleanly on exit.
    ScenarioConfig cfg = makeCfg(kScenarioGrabDefense);
    cfg.grabAction = kGrabActFThrow;
    cfg.grabDiGoal = kGrabDiSurvival;
    cfg.grabMixup = kGrabMixPummel;
    s.general.diDisplay = 0;
    scenarioStateInit(st);
    CHECK(applyScenarioConfig(st, cfg, s));
    CHECK_EQ(1, static_cast<int>(s.general.diDisplay));
    CHECK(applyScenarioConfig(st, makeCfg(kScenarioOff), s));
    CHECK_EQ(0, static_cast<int>(s.general.diDisplay));

    // 2. Pure Throw DI angle grading: Survival up-in vs F-Throw right grades Good DI; opposite grades Bad DI.
    CHECK_EQ(static_cast<int>(kGrabDiGood),
             static_cast<int>(gradeGrabThrowDi(1.5f, 1.2f, -0.7f, 0.7f, 20.0f, 14.0f, 0.0f, 80.0f, kGrabDiSurvival)));
    CHECK_EQ(static_cast<int>(kGrabDiBad),
             static_cast<int>(gradeGrabThrowDi(1.5f, 1.2f, 0.9f, -0.4f, 20.0f, 14.0f, 0.0f, 80.0f, kGrabDiSurvival)));
    CHECK_EQ(static_cast<int>(kGrabDiGood),
             static_cast<int>(gradeGrabThrowDi(0.2f, 1.8f, 0.9f, 0.0f, 20.0f, 14.0f, 0.0f, 30.0f, kGrabDiAway)));

    // 3. Mash Out clatter efficiency computes optimal frames + speed % cleanly.
    ScenarioConfig holdCfg = makeCfg(kScenarioGrabDefense);
    holdCfg.grabAction = kGrabActHold;
    scenarioStateInit(st);
    in = makeIdleInput(fd);
    stepScenario(st, holdCfg, in, s, act);
    in.hmnStatus = game::kStatusCapturePulled;
    in.hmnClatter = 100.0f;
    in.hmnClatterPerFrame = 1.0f;
    in.hmnClatterPerMash = 8.0f;
    stepScenario(st, holdCfg, in, s, act);
    in.hmnStatus = game::kStatusCaptureWait;
    for (int f = 0; f < 19; f++) stepScenario(st, holdCfg, in, s, act);
    in.hmnStatus = game::kStatusCaptureCut;
    stepScenario(st, holdCfg, in, s, act);
    CHECK(st.sawGrabEscape);
    CHECK_EQ(20u, st.grabEscapeFrames);
    CHECK(st.grabOptFrames > 0u);
    CHECK(st.grabSpeedPct > 0u && st.grabSpeedPct <= 100u);

    // 4. Throw Mixup Pummel inputs kAttack during CatchWait before throwing.
    ScenarioCpuState cs;
    ScenarioCpuInput ci;
    ScenarioCpuOutput co;
    scenarioCpuStateReset(cs);
    memset(&ci, 0, sizeof(ci));
    ci.preset = kScenarioGrabDefense;
    ci.grabAction = kGrabActFThrow;
    ci.grabMixup = kGrabMixPummel;
    ci.cpuLr = 1.0f;
    ci.cpuStatus = game::kStatusCatchWait;
    ci.rng = 0u;
    stepScenarioCpu(ci, cs, co);
    CHECK(cs.pummelLeft >= 1u);
    stepScenarioCpu(ci, cs, co);
    stepScenarioCpu(ci, cs, co);
    CHECK_EQ(static_cast<u32>(cpu::button::kAttack), co.buttons);
}

TEST(scenario_presets, curated_layer1_study_prefs_and_tech_osd_survive_all_10_scenarios)
{
    for (int preset = kScenarioComboLab; preset < kScenarioCount; preset++)
    {
        main::Settings live;
        memset(&live, 0, sizeof(live));
        live.general.moveStaling = 1;
        live.display.hitboxes = display::kWhoHuman;
        live.comboTrainer.meterNumbers = main::kStudyOff;
        live.inputViewerOpts.moveFrameData = main::kStudyOff;
        live.inputViewerOpts.hitboxArrows = main::kStudyOff;
        live.cpu.options.techTrackerOsd = 0;

        CuratedIsolationState iso;
        curatedIsolationReset(iso);
        curatedIsolationEnter(iso, live, kCuratedAllowCpuOptions | kCuratedAllowComboTrainer | kCuratedResetLayer2);

        ScenarioState st;
        scenarioStateInit(st);
        ScenarioConfig cfg = makeCfg(preset);
        CHECK(applyScenarioConfig(st, cfg, live));

        // Player edits Layer-1 prefs inside the curated scenario.
        live.comboTrainer.meterNumbers = main::kStudyAlways;
        live.inputViewerOpts.moveFrameData = main::kStudyFrameAdv;
        live.inputViewerOpts.hitboxArrows = main::kStudyFrameAdv;
        live.cpu.options.techTrackerOsd = 1;

        // 1. SD savedView projection (module.cpp order: scenarioPresetsSavedView BEFORE curatedIsolationSavedView).
        main::Settings saved;
        memcpy(&saved, &live, sizeof(saved));
        projectScenarioSavedView(st, saved);
        curatedIsolationProjectSavedView(iso, saved);
        CHECK_EQ(static_cast<int>(main::kStudyAlways), static_cast<int>(saved.comboTrainer.meterNumbers));
        CHECK_EQ(static_cast<int>(main::kStudyFrameAdv), static_cast<int>(saved.inputViewerOpts.moveFrameData));
        CHECK_EQ(static_cast<int>(main::kStudyFrameAdv), static_cast<int>(saved.inputViewerOpts.hitboxArrows));
        CHECK_EQ(1, static_cast<int>(saved.cpu.options.techTrackerOsd));
        CHECK_EQ(static_cast<int>(display::kWhoHuman), static_cast<int>(saved.display.hitboxes));

        // 2. Scenario knob reapply (simulates editing a scenario option or resetting scenario settings).
        reapplyActiveScenarioOverrides(st, cfg, live);
        CHECK_EQ(static_cast<int>(main::kStudyAlways), static_cast<int>(live.comboTrainer.meterNumbers));
        CHECK_EQ(1, static_cast<int>(live.cpu.options.techTrackerOsd));

        // 3. Match exit detach order (scenarioPresetsDetach BEFORE curatedIsolationDetach).
        CHECK(applyScenarioConfig(st, makeCfg(kScenarioOff), live));
        curatedIsolationExit(iso, live);
        CHECK_EQ(static_cast<int>(main::kStudyAlways), static_cast<int>(live.comboTrainer.meterNumbers));
        CHECK_EQ(static_cast<int>(main::kStudyFrameAdv), static_cast<int>(live.inputViewerOpts.moveFrameData));
        CHECK_EQ(static_cast<int>(main::kStudyFrameAdv), static_cast<int>(live.inputViewerOpts.hitboxArrows));
        CHECK_EQ(1, static_cast<int>(live.cpu.options.techTrackerOsd));
        CHECK_EQ(static_cast<int>(display::kWhoHuman), static_cast<int>(live.display.hitboxes));
    }
}

TEST(scenario_presets, scenario_silent_bug_fixes)
{
    StageGeometry fd = makeFdGeometry();
    u32 rng = 77u;

    // 1. Offstage Spike spawn coordinates honestly match Close Low / Deep Low / Far Out / High.
    ScenarioSpawns sp[4];
    for (u8 i = 0; i < 4u; i++)
    {
        ScenarioConfig cfg = makeCfg(kScenarioLedgetech);
        cfg.ledgetechMode = kLtModeOffstageSpike;
        cfg.ledgetechSpawn = i;
        cfg.side = kScenarioSideRight;
        computeScenarioSpawnsEx(cfg, 0x13, rng, fd, sp[i]);
    }
    CHECK(sp[1].hmnY < sp[0].hmnY); // Deep Low is strictly lower than Close Low
    CHECK(sp[2].hmnX > sp[3].hmnX); // Far Out is strictly farther out than High
    CHECK(sp[2].hmnX > sp[1].hmnX && sp[1].hmnX > sp[0].hmnX);
    CHECK(sp[3].hmnY > fd.rightLedge.y); // High is strictly above the ledge

    // 2. Crouch Cancel 4 concrete tiers (0% / 15% / 30% / 50%) with lockPlayerPercent unlocked so Random % works.
    static const u16 kWantCc[4] = {0u, 15u, 30u, 50u};
    for (u8 i = 0; i < 4u; i++)
    {
        main::Settings s;
        memset(&s, 0, sizeof(s));
        ScenarioState st;
        scenarioStateInit(st);
        ScenarioConfig cfg = makeCfg(kScenarioCrouchCancel);
        cfg.ccPercent = i;
        CHECK(applyScenarioConfig(st, cfg, s));
        CHECK_EQ(kWantCc[i], s.general.playerPercent);
        CHECK_EQ(0, static_cast<int>(s.general.lockPlayerPercent));
    }

    // 3. Grab Defense 4 concrete tiers (Random 0-79% / Low 20% / Mid 65% / Kill 110%).
    static const float kWantGrab[3] = {20.0f, 65.0f, 110.0f};
    for (u8 m = 1u; m <= 3u; m++)
    {
        main::Settings s;
        memset(&s, 0, sizeof(s));
        ScenarioState st;
        scenarioStateInit(st);
        ScenarioConfig cfg = makeCfg(kScenarioGrabDefense);
        cfg.grabAction = kGrabActRandThrow;
        cfg.grabPctMode = m;
        CHECK(applyScenarioConfig(st, cfg, s));
        CHECK_EQ(static_cast<u16>(kWantGrab[m - 1u]), s.general.playerPercent);
        ScenarioStepInput in = makeIdleInput(fd);
        ScenarioStepAction act;
        stepScenario(st, cfg, in, s, act);
        CHECK(act.useExplicitHmnDmg);
        CHECK_EQ(kWantGrab[m - 1u], act.hmnDmg);
    }

    // 4. Shield Pressure Offense restores kShieldTimingFullMove even after zeroing shieldTiming.
    {
        main::Settings s;
        memset(&s, 0, sizeof(s));
        s.cpu.options.shieldTiming = cpu::kShieldTimingFirstGap;
        ScenarioState st;
        scenarioStateInit(st);
        ScenarioConfig cfg = makeCfg(kScenarioShieldPressure);
        cfg.shieldRole = kShieldRoleOffense;
        CHECK(applyScenarioConfig(st, cfg, s));
        CHECK_EQ(static_cast<int>(cpu::kShieldTimingFullMove), static_cast<int>(s.cpu.options.shieldTiming));
    }
}

TEST(scenario_presets, techchase_custom_pin_anchor_clamp_and_step)
{
    StageGeometry bf = makeBattlefieldGeometry();
    // 1. Asymmetric snap: HMN directly under left platform stays on main floor,
    //    CPU above left platform snaps cleanly to left platform surface.
    float hx = 0.0f, hy = 0.0f, cx = 0.0f, cy = 0.0f;
    CHECK(snapTechCustomAnchor(bf, -38.0f, 1.0f, hx, hy));
    CHECK_NEAR(-38.0f, hx, 0.01f);
    CHECK_NEAR(bf.floor.centerY, hy, 0.01f);

    CHECK(snapTechCustomAnchor(bf, -38.0f, bf.platforms[0].y + 8.0f, cx, cy));
    CHECK_NEAR(-38.0f, cx, 0.01f);
    CHECK_NEAR(bf.platforms[0].y, cy, 0.01f);

    // 2. Corner clamp: raw X far beyond right ledge clamps safely inside stage edge & blastzones.
    float rx = 0.0f, ry = 0.0f;
    CHECK(snapTechCustomAnchor(bf, bf.floor.rightX + 50.0f, 0.0f, rx, ry));
    CHECK(rx <= bf.floor.rightX - 2.9f);
    CHECK(rx >= bf.floor.leftX + 2.9f);

    // 3. computeScenarioSpawnsEx honors TechCustomSpot in both Tumble Drop (+18y) and Free Hit (exact y).
    TechCustomSpot spot;
    memset(&spot, 0, sizeof(spot));
    spot.valid = true;
    spot.hmnX = hx;
    spot.hmnY = hy;
    spot.hmnLr = -1.0f;
    spot.cpuX = cx;
    spot.cpuY = cy;

    ScenarioConfig cfg = makeCfg(kScenarioTechchase);
    cfg.techPosition = kTechPosCustom;
    cfg.techSetup = kTechSetupTumbleDrop;
    ScenarioSpawns sp;
    u32 rng = 123u;
    computeScenarioSpawnsEx(cfg, -1, rng, bf, sp, &spot);
    CHECK(sp.valid);
    CHECK_EQ(static_cast<int>(kTechPosCustom), static_cast<int>(sp.resolvedTechPos));
    CHECK_NEAR(hx, sp.hmnX, 0.01f);
    CHECK_NEAR(hy, sp.hmnY, 0.01f);
    CHECK_NEAR(-1.0f, sp.hmnLr, 0.01f);
    CHECK_NEAR(cx, sp.cpuX, 0.01f);
    CHECK_NEAR(cy + 18.0f, sp.cpuY, 0.01f);
    CHECK(sp.cpuFalling && sp.cpuTumbleDrop);

    cfg.techSetup = kTechSetupFreeHit;
    computeScenarioSpawnsEx(cfg, -1, rng, bf, sp, &spot);
    CHECK_NEAR(cy, sp.cpuY, 0.01f);
    CHECK(!sp.cpuFalling);

    // 4. D-Up / D-Down exits Custom (5) cleanly back to Ground (0) / Platform N.
    CHECK_EQ(0, static_cast<int>(stepTechPosition(kTechPosCustom, 3, 1)));
    CHECK_EQ(3, static_cast<int>(stepTechPosition(kTechPosCustom, 3, -1)));
    CHECK_EQ(0, static_cast<int>(stepTechPosition(kTechPosCustom, 0, -1)));
}

TEST(scenario_presets, shield_defense_hit_in_punish_window_ledgetech_no_autoreset_and_role_clear)
{
    StageGeometry bf = makeBattlefieldGeometry();
    cpu::CpuOptions cpuOpts;
    main::ComboTrainerSettings comboCfg;
    memset(&cpuOpts, 0, sizeof(cpuOpts));
    memset(&comboCfg, 0, sizeof(comboCfg));

    // 1. Shield Pressure Defense: blocking hit 1 -> getting hit in kSpDefPunishWin grades as Hit, NOT Blocked!
    ScenarioState st;
    scenarioStateInit(st);
    ScenarioConfig spDef = makeCfg(kScenarioShieldPressure);
    spDef.shieldRole = kShieldRoleDefense;
    spDef.shieldDefAttack = kShieldDefShfflDair;
    applyScenarioConfig(st, spDef, cpuOpts, comboCfg);

    ScenarioStepInput in = makeIdleInput(bf);
    in.hmnX = -10.0f;
    in.cpuX = 10.0f;
    in.hmnActionable = true;
    in.cpuActionable = true;
    ScenarioStepAction act;
    stepScenario(st, spDef, in, cpuOpts, comboCfg, act); // initial warp -> kSpDefWaitShield
    in.hmnStatus = 0x1A; // GuardOn -> WaitShield transitions to kSpDefDelay / kSpDefAttack
    for (int f = 0; f < 16 && st.spDefPhase != kSpDefAttack; f++)
    {
        stepScenario(st, spDef, in, cpuOpts, comboCfg, act);
    }
    CHECK_EQ(static_cast<int>(kSpDefAttack), static_cast<int>(st.spDefPhase));
    // Hit 1 hits shield -> enters kSpDefPunishWin
    in.hmnStatus = 0x1D; // GuardDamage
    stepScenario(st, spDef, in, cpuOpts, comboCfg, act);
    CHECK_EQ(static_cast<int>(kSpDefPunishWin), static_cast<int>(st.spDefPhase));
    // Player drops shield early and eats hit 2 -> MUST immediately grade Hit!
    in.hmnStatus = 0x45; // DamageHi1
    in.hmnHitstun = 14;
    stepScenario(st, spDef, in, cpuOpts, comboCfg, act);
    CHECK_EQ(static_cast<int>(kSpDefResolved), static_cast<int>(st.spDefPhase));
    CHECK_EQ(static_cast<int>(kOosOutHit), static_cast<int>(st.oosLastResult));
    CHECK_EQ(0, static_cast<int>(st.scenarioStreak));

    // 2. Switching Shield Pressure Role Offense <-> Defense clears stale Panel B event telemetry!
    ScenarioConfig spOff = spDef;
    spOff.shieldRole = kShieldRoleOffense;
    applyScenarioConfig(st, spOff, cpuOpts, comboCfg);
    CHECK_EQ(static_cast<int>(kOosOutNone), static_cast<int>(st.oosLastResult));
    CHECK_EQ(static_cast<int>(kSpOffOutNone), static_cast<int>(st.spOffResult));
    CHECK(!st.spOffDispHasAdv);

    // 3. Shield Pressure Offense predicted -> measured shield advantage refinement on same hitFrame
    in.hmnStatus = 0x00;
    in.hmnHitstun = 0;
    in.cpuStatus = 0x1B; // Guard
    stepScenario(st, spOff, in, cpuOpts, comboCfg, act); // warp -> kSpOffReady
    in.cpuStatus = 0x1D; // GuardDamage
    in.lastAdvShield = 1u;
    in.lastAdvValue = -21;
    in.lastAdvFrame = 44;
    stepScenario(st, spOff, in, cpuOpts, comboCfg, act);
    CHECK(st.spOffHasAdv);
    CHECK_EQ(-21, static_cast<int>(st.spOffLastAdv));
    in.cpuStatus = 0x1B;
    in.lastAdvValue = -19; // measured refinement on same hitFrame 44
    stepScenario(st, spOff, in, cpuOpts, comboCfg, act);
    CHECK_EQ(-19, static_cast<int>(st.spOffLastAdv));

    // 4. Ledgetech with Auto-Reset: Off clears sawWallTech when returning from kLtGradedPass -> kLtApproach
    scenarioStateInit(st);
    ScenarioConfig lt = makeCfg(kScenarioLedgetech);
    lt.autoReset = 0u;
    applyScenarioConfig(st, lt, cpuOpts, comboCfg);
    in = makeIdleInput(bf);
    in.hmnX = bf.rightLedge.x + 8.0f;
    in.hmnY = bf.rightLedge.y - 12.0f;
    in.hmnAir = true;
    in.cpuX = bf.rightLedge.x - 4.0f;
    in.cpuY = 0.0f;
    in.hmnActionable = true;
    in.cpuActionable = true;
    stepScenario(st, lt, in, cpuOpts, comboCfg, act); // initial warp
    for (int rep = 1; rep <= 2; rep++)
    {
        in.hmnStatus = 0x45; // Damage
        in.hmnHitstun = 15;
        in.hmnActionable = false;
        stepScenario(st, lt, in, cpuOpts, comboCfg, act);
        in.hmnStatus = 0x62; // PassiveWall
        in.hmnHitstun = 0;
        stepScenario(st, lt, in, cpuOpts, comboCfg, act);
        CHECK_EQ(static_cast<int>(kLtGradedPass), static_cast<int>(st.ltPhase));
        CHECK_EQ(rep, static_cast<int>(st.completionCount));
        // Hold ledge long enough for Auto-Reset: Off to return to kLtApproach
        in.hmnStatus = game::kStatusCliffWait;
        in.hmnActionable = true;
        for (int f = 0; f < 30 && st.ltPhase != kLtApproach; f++)
        {
            stepScenario(st, lt, in, cpuOpts, comboCfg, act);
        }
        CHECK_EQ(static_cast<int>(kLtApproach), static_cast<int>(st.ltPhase));
        CHECK(!st.sawWallTech);
    }
}

TEST(scenario_presets, explicit_fsm_deadlock_regressions_across_all_scenarios)
{
    StageGeometry bf = makeBattlefieldGeometry();
    main::Settings s;
    memset(&s, 0, sizeof(s));
    ScenarioState st;
    ScenarioStepInput in;
    ScenarioStepAction act;

    // 1. Multi-Hit SDI: Lucas D-Air -> U-Smash where player SDI's out of D-Air (so U-Smash misses)
    //    must grade Escaped instead of hanging forever; 0-hit whiff must resolve kSdiWhiffed.
    scenarioStateInit(st);
    ScenarioConfig sdi = makeCfg(kScenarioMultiHitSdi);
    sdi.sdiPreset = kSdiPresetLucasUsmash;
    sdi.sdiLucasSetup = kSdiLucasDairConfirm;
    sdi.autoReset = 1;
    in = makeIdleInput(bf);
    stepScenario(st, sdi, in, s, act); // initial warp
    in.hmnHitlag = 5;
    in.hmnDamageHitlag = true;
    in.hmnHitstun = 12;
    in.hmnStatus = 0x45;
    in.hmnX = 0.0f;
    stepScenario(st, sdi, in, s, act);
    in.hmnX = 6.0f; // SDI shift 1 during D-Air
    stepScenario(st, sdi, in, s, act);
    in.hmnX = 11.0f; // SDI shift 2 during D-Air
    stepScenario(st, sdi, in, s, act);
    in.hmnHitlag = 0;
    in.hmnDamageHitlag = false;
    in.hmnHitstun = 0;
    in.hmnStatus = game::kStatusWait;
    in.cpuStatus = game::kStatusWait;
    in.cpuAir = false;
    in.cpuActionable = true;
    bool sdiResolved = false;
    for (int f = 0; f < 90; f++)
    {
        stepScenario(st, sdi, in, s, act);
        if (st.sdiPhase == kSdiGraded || act.warpHmn)
        {
            sdiResolved = true;
            break;
        }
    }
    CHECK(sdiResolved);
    CHECK_EQ(static_cast<int>(kSdiOutEscaped), static_cast<int>(st.sdiOutcome));

    // 2. Shield Drop: dropping onto a side platform (above floor.centerY + 4.0) must settle & reset,
    //    and missed block 1 must release kSdCpuFlashed intangibility cleanly.
    scenarioStateInit(st);
    ScenarioConfig sd = makeCfg(kScenarioShieldDrop);
    sd.shieldDropPlat = kPlatSlotTop;
    sd.autoReset = 1;
    in = makeIdleInput(bf);
    stepScenario(st, sd, in, s, act);
    in.hmnStatus = game::kStatusGuard;
    stepScenario(st, sd, in, s, act);
    in.hmnStatus = game::kStatusPass;
    in.hmnEnteredPass = true;
    in.hmnAir = true;
    stepScenario(st, sd, in, s, act);
    CHECK_EQ(static_cast<int>(kSdExitPass), static_cast<int>(st.sdExitKind));
    // Land on side platform at y = 27 (well above floor.centerY = 0) -> must still settle & reset!
    in.hmnEnteredPass = false;
    in.hmnAir = false;
    in.hmnStatus = game::kStatusWait;
    in.hmnY = 27.0f;
    in.hmnActionable = true;
    bool sdReset = false;
    for (int f = 0; f < 50; f++)
    {
        stepScenario(st, sd, in, s, act);
        if (act.warpHmn) { sdReset = true; break; }
    }
    CHECK(sdReset);

    // 3. Slide-Off: frame-1 ASDI-Down instant cancel into EscapeAir (without kStatusFall) must pass,
    //    and grabbing ledge afterwards must settle & reset.
    scenarioStateInit(st);
    ScenarioConfig sl = makeCfg(kScenarioSlideOff);
    sl.autoReset = 1;
    in = makeIdleInput(bf);
    stepScenario(st, sl, in, s, act);
    in.hmnAir = false;
    in.hmnStatus = game::kStatusWait;
    in.hmnX = st.slideTargetEdgeX - st.slideOutDir * 5.0f;
    in.hmnY = st.slideTargetPlatY;
    stepScenario(st, sl, in, s, act);
    in.hmnHitstun = 16;
    in.hmnStatus = game::kStatusDamage;
    stepScenario(st, sl, in, s, act);
    // Slide off into direct frame-1 EscapeAir cancel (no kStatusFall!)
    in.hmnAir = true;
    in.hmnHitstun = 0;
    in.hmnStatus = game::kStatusEscapeAir;
    in.hmnX = st.slideTargetEdgeX + st.slideOutDir * 2.0f;
    stepScenario(st, sl, in, s, act);
    CHECK_EQ(static_cast<int>(kSlideOutPass), static_cast<int>(st.slideOutcome));
    CHECK(st.sawSlideOff);

    // 4. Shield Pressure Offense: grabbing CPU out of shield from kSpOffReady must grade Stuffed & reset.
    scenarioStateInit(st);
    ScenarioConfig spOff = makeCfg(kScenarioShieldPressure);
    spOff.shieldRole = kShieldRoleOffense;
    spOff.autoReset = 1;
    in = makeIdleInput(bf);
    stepScenario(st, spOff, in, s, act);
    in.cpuStatus = game::kStatusCaptureWait;
    stepScenario(st, spOff, in, s, act);
    CHECK_EQ(static_cast<int>(kSpOffResolved), static_cast<int>(st.spOffPhase));
    CHECK_EQ(static_cast<int>(kSpOffOutStuffed), static_cast<int>(st.spOffResult));

    // 5. Ledgetech Offstage Spike Hold Active must NOT hover CPU while CPU itself is in hitstun.
    CHECK(shouldHoverLedgetechSpike(kLtModeOffstageSpike, kLtTimeHoldActive, true, false, false, false, false));
    CHECK(!shouldHoverLedgetechSpike(kLtModeOffstageSpike, kLtTimeHoldActive, true, false, false, false, true));

    // 6. Grab Defense: direct CaptureWait -> DamageFly throw must NOT misgrade as Grab Escape!
    scenarioStateInit(st);
    ScenarioConfig gd = makeCfg(kScenarioGrabDefense);
    gd.autoReset = 1;
    in = makeIdleInput(bf);
    stepScenario(st, gd, in, s, act);
    in.hmnStatus = game::kStatusCaptureWait;
    stepScenario(st, gd, in, s, act);
    CHECK_EQ(static_cast<int>(kGdHeld), static_cast<int>(st.gdPhase));
    in.hmnStatus = game::kStatusDamageFly;
    in.hmnHitstun = 24;
    stepScenario(st, gd, in, s, act);
    CHECK(!st.sawGrabEscape);
    CHECK_EQ(static_cast<int>(kGdThrownEval), static_cast<int>(st.gdPhase));
}

TEST(scenario_presets, pass_d_ledgetech_wall_geom_trigger_lockout_sdi_and_smart_cpu)
{
    // 1. Sloped/undercut wall geometry: wallXAt interpolates inward; Ness/Lucas get >=16u clearance;
    //    Yoshi DJ-spent Deep Low clamps above ledge.y - 20; wallBottomY clamps Deep Low spawn Y.
    StageGeometry sloped = makeBattlefieldGeometry();
    sloped.hasWall[0] = true;
    sloped.wallXAtMid[0] = sloped.leftLedge.x + 10.0f; // undercut 10u inward at y = -16
    sloped.wallBottomY[0] = -20.0f;
    CHECK_NEAR(sloped.leftLedge.x + 10.0f, stageWallXAt(sloped, 0, -16.0f), 0.01f);

    ScenarioConfig lt = makeCfg(kScenarioLedgetech);
    lt.side = kScenarioSideLeft;
    lt.ledgetechMode = kLtModeBelowLedge;
    lt.ledgetechPreset = kLtBelowCustom;
    lt.ledgetechSpawn = kLtSpawnDeepLow;
    lt.ledgetechDj = kLtDjSpent;
    u32 rng = 0x12345u;
    ScenarioSpawns sp;
    // Ness (0x0A): >= 16u outward from ledge (never pulled inward under an undercut stage lip!),
    // and hy clamped by wallBottomY - 8 = -28.
    computeScenarioSpawnsEx(lt, 0x06, rng, sloped, sp, NULL, 0x0A);
    CHECK(sp.valid);
    CHECK(sp.hmnY >= -28.05f);
    CHECK(sloped.leftLedge.x - sp.hmnX >= 15.9f);
    // Outward-protruding wall pushes spawn >= 16u past the protruding wall too.
    StageGeometry jut = sloped;
    jut.wallXAtMid[0] = jut.leftLedge.x - 6.0f;
    computeScenarioSpawnsEx(lt, 0x06, rng, jut, sp, NULL, 0x0A);
    CHECK(stageWallXAt(jut, 0, sp.hmnY) - sp.hmnX >= 15.9f);

    // Yoshi (0x04) with DJ spent: clamped >= ledge.y - 20.0.
    computeScenarioSpawnsEx(lt, 0x06, rng, sloped, sp, NULL, 0x04);
    CHECK(sp.hmnY >= sloped.leftLedge.y - 20.05f);

    // 2. Real engine m_triggerData[4] lockout & SDI count on Panel B + No Contest clears stale outcome.
    main::Settings s;
    memset(&s, 0, sizeof(s));
    ScenarioState st;
    scenarioStateInit(st);
    ScenarioStepInput in = makeIdleInput(sloped);
    ScenarioStepAction act;
    lt.autoReset = 0;
    stepScenario(st, lt, in, s, act); // initial warp

    // Press Z/L while engine reports prev = 25 (< 40) -> true 15f lockout!
    in.hmnTechValid = 1u;
    in.hmnTechPrev = 25u;
    in.hmnTechCount = 0u;
    in.hmnButtons = 1u << 3;
    stepScenario(st, lt, in, s, act);
    CHECK_EQ(15u, static_cast<unsigned>(st.ltLockoutLeft));

    // With hmnTechValid==1 on Wii/Dolphin, lockout still expires across kLtApproach frames.
    in.hmnButtons = 0u;
    in.hmnTechCount = 1u;
    stepScenario(st, lt, in, s, act);
    CHECK_EQ(14u, static_cast<unsigned>(st.ltLockoutLeft));
    in.hmnTechCount = 40u;
    stepScenario(st, lt, in, s, act);
    CHECK_EQ(0u, static_cast<unsigned>(st.ltLockoutLeft));

    // Re-trigger lockout, then take hit with valid press (prev = 60 >= 40)
    // and 2 SDI inputs -> PassiveWall -> Panel B shows SDI count ("f.../20  SDI 2").
    in.hmnTechPrev = 25u;
    in.hmnTechCount = 0u;
    in.hmnButtons = 1u << 3;
    stepScenario(st, lt, in, s, act);
    CHECK_EQ(15u, static_cast<unsigned>(st.ltLockoutLeft));
    in.hmnButtons = 0u;
    in.hmnTechCount = 1u;
    stepScenario(st, lt, in, s, act);
    in.hmnTechPrev = 60u;
    in.hmnTechCount = 0u;
    in.hmnHitlag = 6;
    in.hmnDamageHitlag = true;
    in.hmnHitstun = 30;
    in.hmnAir = true;
    in.hmnX = sloped.leftLedge.x - 4.0f;
    in.hmnY = -12.0f;
    stepScenario(st, lt, in, s, act); // enter kLtHitTaken + clear lockout via prev >= 40
    CHECK_EQ(0u, static_cast<unsigned>(st.ltLockoutLeft));
    in.hmnTechCount = 1u;
    in.hmnX += 3.0f; // SDI 1
    stepScenario(st, lt, in, s, act);
    in.hmnX += 3.0f; // SDI 2
    stepScenario(st, lt, in, s, act);
    in.hmnHitlag = 0;
    in.hmnDamageHitlag = false;
    in.hmnStatus = game::kStatusPassiveWall;
    stepScenario(st, lt, in, s, act);
    CHECK_EQ(static_cast<int>(kLtOutWallTech), static_cast<int>(st.ltOutcome));
    CHECK_EQ(2u, static_cast<unsigned>(st.ltDispSdiCount));
    ScenarioHudPlate plate;
    CHECK(formatScenarioStatPlate(st, lt, plate));
    CHECK(strstr(plate.rows[1].value, "SDI 2") != NULL);

    // Dynamic hitstun-aware No Tech timeout: while in airborne hitstun at 28f post-launch, do NOT grade No Tech yet;
    // grade No Tech once hitstun expires (or at 48f cap).
    scenarioStateInit(st);
    in = makeIdleInput(sloped);
    stepScenario(st, lt, in, s, act);
    in.hmnHitlag = 4;
    in.hmnDamageHitlag = true;
    in.hmnHitstun = 35;
    in.hmnAir = true;
    stepScenario(st, lt, in, s, act);
    in.hmnHitlag = 0;
    in.hmnDamageHitlag = false;
    for (int f = 0; f < 30; f++)
    {
        stepScenario(st, lt, in, s, act);
    }
    CHECK_EQ(static_cast<int>(kLtHitTaken), static_cast<int>(st.ltPhase)); // still flying in hitstun
    in.hmnHitstun = 0;
    stepScenario(st, lt, in, s, act);
    CHECK_EQ(static_cast<int>(kLtGradedFail), static_cast<int>(st.ltPhase));
    CHECK_EQ(static_cast<int>(kLtOutNoTech), static_cast<int>(st.ltOutcome));

    // Entering kLtNoContest via ledge grab clears stale ltOutcome on Panel B.
    scenarioStateInit(st);
    st.ltOutcome = kLtOutWallBounce;
    in = makeIdleInput(sloped);
    stepScenario(st, lt, in, s, act);
    st.ltOutcome = kLtOutWallBounce;
    in.hmnStatus = game::kStatusCliffCatchMove;
    stepScenario(st, lt, in, s, act);
    CHECK_EQ(static_cast<int>(kLtNoContest), static_cast<int>(st.ltPhase));
    CHECK_EQ(static_cast<int>(kLtOutNone), static_cast<int>(st.ltOutcome));
    CHECK(formatScenarioStatPlate(st, lt, plate));
    CHECK(strcmp(plate.rows[0].value, "No Contest") == 0);

    // 3. Smart Timed Ledgetech CPU: triggers immediately on tether reel-in (0x82) and Up-B charge,
    //    auto re-spaces when drifted >2.5u, and Offstage Spike clears kCpuFlagDone on landing.
    ScenarioCpuState cst;
    scenarioCpuStateReset(cst);
    ScenarioCpuInput cin;
    memset(&cin, 0, sizeof(cin));
    cin.preset = kScenarioLedgetech;
    cin.ledgetechMode = kLtModeBelowLedge;
    cin.ledgetechPreset = kLtBelowMarthFsmash;
    cin.ledgetechTiming = kLtTimeTimed;
    cin.ledgeX = 68.4f;
    cin.ledgeY = 0.0f;
    cin.outward = 1.0f;
    cin.cpuCanAct = true;
    cin.cpuLr = 1.0f;
    cin.cpuX = 62.0f;
    cin.cpuY = 0.0f;
    cin.hmnX = 92.0f;
    cin.hmnY = -28.0f;
    cin.hmnStatus = game::kStatusAirLassoRewind; // 0x82 tether reel-in!
    ScenarioCpuOutput cout;
    stepScenarioCpu(cin, cst, cout);
    CHECK(cout.active);
    CHECK(cout.stickX > 0.5f || cout.buttons != 0u);

    // Auto re-space when CPU drifted inland (>2.5u from anchor).
    scenarioCpuStateReset(cst);
    cin.hmnStatus = game::kStatusFall;
    cin.hmnX = 120.0f;
    cin.hmnY = -50.0f;
    cin.cpuX = 48.0f; // far inland from ledge anchor (~64.2)
    stepScenarioCpu(cin, cst, cout);
    CHECK(cout.active);
    CHECK(cout.stickX > 0.2f); // walks back toward ledge anchor

    // Offstage D-Air Timed clears kCpuFlagDone when CPU lands onstage.
    scenarioCpuStateReset(cst);
    cst.flags = 1u << 2; // kCpuFlagDone
    cin.ledgetechAttack = kLtAtkOffDair;
    cin.cpuAir = false;
    cin.cpuCanAct = true;
    stepScenarioCpu(cin, cst, cout);
    CHECK_EQ(0u, static_cast<unsigned>(cst.flags & (1u << 2)));
}

TEST(scenario_presets, pass_d_edgeguard_defense_fsm_overrides_5_styles_and_panel_b)
{
    StageGeometry bf = makeBattlefieldGeometry();
    main::Settings s;
    memset(&s, 0, sizeof(s));
    s.general.playerPercent = 20;
    s.cpu.percent = 15;
    ScenarioState st;
    scenarioStateInit(st);

    // 1. Overrides: Defense disables comboTrainer.recoveryTrainer, seeds P1% to 70 (not CPU%),
    //    flips scenarioVarianceTargetsCpu to false, and maps PB slot to kBestSlotRecovery (28).
    ScenarioConfig egDef = makeCfg(kScenarioEdgeguard);
    egDef.edgeguardRole = kEgRoleDefense;
    egDef.edgeguardSetup = kEgSetupSpawn;
    egDef.edgeguardCpuGuard = kEgCpuMix;
    egDef.edgeguardReset = kEgResetStageSafe;
    egDef.autoReset = 1;
    applyScenarioConfig(st, egDef, s);
    CHECK_EQ(0, static_cast<int>(s.comboTrainer.enabled));
    CHECK_EQ(0, static_cast<int>(s.comboTrainer.recoveryTrainer));
    CHECK_EQ(70u, static_cast<unsigned>(s.general.playerPercent));
    CHECK_EQ(15u, static_cast<unsigned>(s.cpu.percent));
    CHECK(!scenarioVarianceTargetsCpu(kScenarioEdgeguard, 0, 0, kEgRoleDefense));
    CHECK(scenarioVarianceTargetsCpu(kScenarioEdgeguard, 0, 0, kEgRoleOffense));
    CHECK_EQ(static_cast<int>(drills::kBestSlotRecovery),
             drills::scenarioBestSlot(kScenarioEdgeguard, kEgRoleDefense));
    CHECK_EQ(static_cast<int>(drills::kBestSlotEdgeguard),
             drills::scenarioBestSlot(kScenarioEdgeguard, kEgRoleOffense));

    // 2. Explicit EdgeguardDefPhase FSM: Launch -> Recovering -> Stage Safe (12f) -> Resolved -> Auto-Reset.
    ScenarioStepInput in = makeIdleInput(bf);
    ScenarioStepAction act;
    stepScenario(st, egDef, in, s, act); // initial warp
    CHECK(act.warpHmn && act.warpCpu);
    CHECK(act.spawns.hmnFalling && !act.spawns.cpuFalling);
    CHECK_EQ(static_cast<int>(kEgDefLaunch), static_cast<int>(st.egDefPhase));
    CHECK(st.egResolvedCpuGuard >= kEgCpuHoldLedge && st.egResolvedCpuGuard <= kEgCpuStageControl);

    // Advance 12f offstage -> enters kEgDefRecovering.
    in.hmnAir = true;
    in.hmnX = bf.rightLedge.x + 30.0f;
    in.hmnY = -10.0f;
    for (int f = 0; f < 12; f++)
    {
        stepScenario(st, egDef, in, s, act);
    }
    CHECK_EQ(static_cast<int>(kEgDefRecovering), static_cast<int>(st.egDefPhase));

    // Land onstage safely for 12f -> grades kEgOutRecovered & increments completionCount.
    in.hmnAir = false;
    in.hmnX = 10.0f;
    in.hmnY = bf.floor.centerY;
    in.hmnStatus = game::kStatusWait;
    in.hmnActionable = true;
    for (int f = 0; f < 12; f++)
    {
        stepScenario(st, egDef, in, s, act);
    }
    CHECK_EQ(static_cast<int>(kEgDefResolved), static_cast<int>(st.egDefPhase));
    CHECK_EQ(static_cast<int>(kEgOutRecovered), static_cast<int>(st.egLastOutcome));
    CHECK_EQ(1u, st.completionCount);

    // Panel B Defense 3 rows: Result (Recovered), CPU (active guard style), Streak.
    ScenarioHudPlate plate;
    CHECK(formatScenarioStatPlate(st, egDef, plate));
    CHECK_EQ(3, plate.count);
    CHECK(strcmp(plate.rows[0].label, "Result") == 0 && strcmp(plate.rows[0].value, "Recovered") == 0);
    CHECK(strcmp(plate.rows[1].label, "CPU") == 0);
    CHECK(strcmp(plate.rows[2].label, "Streak") == 0);

    // Hold beat (36f) triggers auto-reset.
    bool autoWarped = false;
    for (int f = 0; f < 40; f++)
    {
        stepScenario(st, egDef, in, s, act);
        if (act.warpHmn) { autoWarped = true; break; }
    }
    CHECK(autoWarped);

    // 3. Ledge Grab reset mode: occupied-edge tether hop (0x7A) does NOT count, CliffWait (0x75) for 6f DOES count.
    egDef.edgeguardReset = kEgResetLedgeGrab;
    in.hmnAir = true;
    in.hmnX = bf.rightLedge.x + 25.0f;
    in.hmnY = -10.0f;
    for (int f = 0; f < 13; f++) stepScenario(st, egDef, in, s, act);
    CHECK_EQ(static_cast<int>(kEgDefRecovering), static_cast<int>(st.egDefPhase));
    in.hmnStatus = game::kStatusCliffJump2; // 0x7A tether hop must NOT grade safe ledge
    for (int f = 0; f < 10; f++) stepScenario(st, egDef, in, s, act);
    CHECK_EQ(static_cast<int>(kEgDefRecovering), static_cast<int>(st.egDefPhase));
    in.hmnStatus = game::kStatusCliffWait;
    for (int f = 0; f < 6; f++) stepScenario(st, egDef, in, s, act);
    CHECK_EQ(static_cast<int>(kEgDefResolved), static_cast<int>(st.egDefPhase));
    CHECK_EQ(static_cast<int>(kEgOutLedge), static_cast<int>(st.egLastOutcome));

    // 4. All 4 concrete Defense CPU styles produce active edgeguard inputs and yield offstage to recovery.
    ScenarioCpuState cst;
    ScenarioCpuOutput cout;
    for (u8 style = kEgCpuHoldLedge; style <= kEgCpuStageControl; style++)
    {
        scenarioCpuStateReset(cst);
        ScenarioCpuInput cin;
        memset(&cin, 0, sizeof(cin));
        cin.preset = kScenarioEdgeguard;
        cin.edgeguardRole = kEgRoleDefense;
        cin.edgeguardCpuGuard = style;
        cin.ledgeX = 68.4f;
        cin.ledgeY = 0.0f;
        cin.outward = 1.0f;
        cin.cpuCanAct = true;
        cin.cpuLr = 1.0f;
        cin.cpuX = 60.0f;
        cin.cpuY = 0.0f;
        cin.hmnX = 82.0f;
        cin.hmnY = -6.0f;
        cin.hmnVx = -1.2f;
        cin.hmnStatus = game::kStatusFall;
        stepScenarioCpu(cin, cst, cout);
        CHECK(cout.active);

        // When CPU is offstage in phase 0 (or after Done), CPU yields (active == false) to extraPPlusRecovery.
        scenarioCpuStateReset(cst);
        cin.cpuAir = true;
        cin.cpuX = 85.0f;
        cin.cpuY = -12.0f;
        stepScenarioCpu(cin, cst, cout);
        CHECK(!cout.active);
    }

    // 5. Role flip resets telemetry and switches back cleanly to Offense Panel B.
    egDef.edgeguardRole = kEgRoleOffense;
    CHECK(applyScenarioConfig(st, egDef, s));
    CHECK_EQ(1, static_cast<int>(s.comboTrainer.recoveryTrainer));
    CHECK_EQ(static_cast<int>(kEgOutNone), static_cast<int>(st.egLastOutcome));
    CHECK(st.pendingReset);

    // 6. Auto-Reset: Off Defense re-arm resets 600f timer, clears streak on KO, and ignores dead/rebirth offstage.
    egDef.edgeguardRole = kEgRoleDefense;
    egDef.autoReset = 0;
    CHECK(applyScenarioConfig(st, egDef, s));
    in = makeIdleInput(bf);
    in.hmnX = bf.rightLedge.x + 25.0f;
    in.hmnY = -8.0f;
    in.hmnAir = true;
    stepScenario(st, egDef, in, s, act); // initial warp -> kEgDefLaunch
    for (int f = 0; f < 14; f++) stepScenario(st, egDef, in, s, act); // -> kEgDefRecovering
    CHECK_EQ(static_cast<int>(kEgDefRecovering), static_cast<int>(st.egDefPhase));
    // Recover on stage to build streak = 1, wait >600 frames total, then jump offstage again.
    in.hmnX = 0.0f;
    in.hmnY = 0.0f;
    in.hmnAir = false;
    in.hmnStatus = game::kStatusWait;
    in.hmnActionable = true;
    u32 prevComp = st.completionCount, prevRes = st.resetCount;
    for (int f = 0; f < 14; f++) stepScenario(st, egDef, in, s, act);
    scenarioSyncStreakAfterStep(st, st.activePreset, prevComp, prevRes, st.techBest, st.scenarioBest);
    CHECK_EQ(static_cast<int>(kEgDefResolved), static_cast<int>(st.egDefPhase));
    CHECK_EQ(1u, static_cast<unsigned>(st.scenarioStreak));
    st.sinceResetFrames = 700u;
    st.egDefTimer = 40u;
    // Offstage while dead/outOfPlay must NOT re-arm.
    in.hmnX = bf.rightLedge.x + 25.0f;
    in.hmnY = -8.0f;
    in.hmnAir = true;
    in.hmnOutOfPlay = true;
    stepScenario(st, egDef, in, s, act);
    CHECK_EQ(static_cast<int>(kEgDefResolved), static_cast<int>(st.egDefPhase));
    // Live offstage re-arms cleanly and resets sinceResetFrames so next frame is NOT instant KO.
    in.hmnOutOfPlay = false;
    stepScenario(st, egDef, in, s, act);
    CHECK_EQ(static_cast<int>(kEgDefRecovering), static_cast<int>(st.egDefPhase));
    CHECK_EQ(0u, static_cast<unsigned>(st.sinceResetFrames));
    stepScenario(st, egDef, in, s, act);
    CHECK_EQ(static_cast<int>(kEgDefRecovering), static_cast<int>(st.egDefPhase));
    // KO with Auto-Reset: Off must zero scenarioStreak immediately.
    in.hmnStatus = game::kStatusDead;
    in.hmnOutOfPlay = true;
    stepScenario(st, egDef, in, s, act);
    CHECK_EQ(static_cast<int>(kEgDefResolved), static_cast<int>(st.egDefPhase));
    CHECK_EQ(static_cast<int>(kEgOutKoFail), static_cast<int>(st.egLastOutcome));
    CHECK_EQ(0u, static_cast<unsigned>(st.scenarioStreak));
}

TEST(scenario_presets, bair_direction_auto_reset_off_streaks_and_weird_recovery_spawns)
{
    StageGeometry bf = makeBattlefieldGeometry();
    main::Settings s;
    memset(&s, 0, sizeof(s));

    // 1. Ledgetech Ledge-Drop B-Air & Edgeguard Defense Aerial emit BAIR (-cpuLr), not Fair (+cpuLr).
    ScenarioCpuState cs;
    scenarioCpuStateReset(cs);
    ScenarioCpuInput ci;
    memset(&ci, 0, sizeof(ci));
    ci.preset = kScenarioLedgetech;
    ci.ledgetechAttack = kLtAtkLedgeBair;
    ci.cpuLr = 1.0f; // facing right -> Bair must push C-Stick LEFT (-1.0)
    ci.cpuAir = true;
    ci.outward = 1.0f;
    cs.phase = 3;
    ScenarioCpuOutput co;
    stepScenarioCpu(ci, cs, co);
    CHECK(co.active);
    CHECK(co.stickX < -0.5f);
    CHECK((co.buttons & cpu::button::kCStick) != 0u);

    // Edgeguard Defense Style 3 (Aerial): P1 behind CPU (toward=-1, cpuLr=+1) emits Bair (-1.0).
    scenarioCpuStateReset(cs);
    memset(&ci, 0, sizeof(ci));
    ci.preset = kScenarioEdgeguard;
    ci.edgeguardRole = kEgRoleDefense;
    ci.edgeguardCpuGuard = kEgCpuAerial;
    ci.cpuX = 80.0f;
    ci.cpuY = 0.0f;
    ci.hmnX = 72.0f; // behind CPU facing right (+1.0)
    ci.hmnY = 0.0f;
    ci.cpuLr = 1.0f;
    ci.cpuAir = true;
    ci.outward = 1.0f;
    cs.phase = 2;
    stepScenarioCpu(ci, cs, co);
    CHECK(co.active);
    CHECK(co.stickX < -0.5f);
    CHECK((co.buttons & cpu::button::kCStick) != 0u);

    // 2. PKT2 (0x11C only for Ness/Lucas, NOT 0x114/0x11A/0x11B/0x11D/0x11E) and generic 0x11A/Glide trigger swing.
    scenarioCpuStateReset(cs);
    memset(&ci, 0, sizeof(ci));
    ci.preset = kScenarioEdgeguard;
    ci.edgeguardRole = kEgRoleDefense;
    ci.edgeguardCpuGuard = kEgCpuSmashLedge;
    ci.ledgeX = bf.rightLedge.x;
    ci.ledgeY = bf.rightLedge.y;
    ci.outward = 1.0f;
    ci.cpuX = bf.rightLedge.x - 10.0f;
    ci.cpuY = bf.rightLedge.y;
    ci.cpuLr = 1.0f;
    ci.cpuCanAct = true;
    ci.hmnX = bf.rightLedge.x + 22.0f;
    ci.hmnY = bf.rightLedge.y - 20.0f;
    ci.hmnFtKind = 0x0A; // Ness
    static const int kNoTrigPkt[] = {0x114, 0x11A, 0x11B, 0x11D, 0x11E};
    for (int i = 0; i < 5; i++)
    {
        scenarioCpuStateReset(cs);
        ci.hmnStatus = kNoTrigPkt[i];
        stepScenarioCpu(ci, cs, co);
        CHECK_EQ(0u, co.buttons);
        ci.hmnFtKind = 0x1A; // Lucas
        stepScenarioCpu(ci, cs, co);
        CHECK_EQ(0u, co.buttons);
        ci.hmnFtKind = 0x0A;
    }
    scenarioCpuStateReset(cs);
    ci.hmnFtKind = 0x0A; // Ness active PKT2 rocket (0x11C) triggers D-Smash!
    ci.hmnStatus = 0x11C;
    stepScenarioCpu(ci, cs, co);
    CHECK(co.active);
    CHECK(co.stickY < -0.5f);

    // Ledgetech Timed re-space uses fighter-aware initial inset (Marth F-Smash = 7.5u)
    // and honors calibrated ledgetechInset for all fighters; capsule pocket helper works on both ledges.
    {
        ScenarioCpuState lts;
        scenarioCpuStateReset(lts);
        ScenarioCpuInput lti;
        memset(&lti, 0, sizeof(lti));
        lti.preset = kScenarioLedgetech;
        lti.cpuFtKind = 0x11; // Marth
        lti.ledgetechAttack = kLtAtkFsmash;
        lti.ledgetechTiming = kLtTimeTimed;
        lti.ledgeX = bf.rightLedge.x;
        lti.ledgeY = bf.rightLedge.y;
        lti.outward = 1.0f;
        lti.cpuX = bf.rightLedge.x - 3.5f; // too close to ledge (Marth F-Smash target is 7.5u inward)
        lti.cpuY = bf.rightLedge.y;
        lti.cpuLr = 1.0f;
        lti.cpuCanAct = true;
        lti.hmnX = bf.rightLedge.x + 30.0f;
        lti.hmnY = bf.rightLedge.y - 35.0f;
        ScenarioCpuOutput lto;
        stepScenarioCpu(lti, lts, lto);
        CHECK(lto.active);
        CHECK(lto.stickX < -0.1f); // walks back inward toward 7.5u anchor

        CHECK(fabsf(ledgetechInitialInwardOffset(0x11, kLtAtkFsmash) - 7.5f) < 0.01f);
        CHECK(fabsf(ledgetechInitialInwardOffset(0x11, kLtAtkDtilt) - 4.5f) < 0.01f);
        CHECK(fabsf(ledgetechInitialInwardOffset(0x13, kLtAtkDsmash) - 4.5f) < 0.01f);
        CHECK(fabsf(ledgetechInitialInwardOffset(0x25, kLtAtkFsmash) - 4.0f) < 0.01f);
        CHECK(ledgetechCapsuleOverlapsPocket(bf.rightLedge.x + 2.0f, bf.rightLedge.x + 8.0f, -6.0f, 6.0f,
                                             bf.rightLedge.x, 0.0f, 1.0f));
        CHECK(!ledgetechCapsuleOverlapsPocket(bf.rightLedge.x - 10.0f, bf.rightLedge.x - 1.0f, -6.0f, 6.0f,
                                              bf.rightLedge.x, 0.0f, 1.0f));
        CHECK(ledgetechCapsuleOverlapsPocket(bf.leftLedge.x - 8.0f, bf.leftLedge.x - 2.0f, -6.0f, 6.0f,
                                             bf.leftLedge.x, 0.0f, -1.0f));
        CHECK(ledgetechComputeCalibratedInset(5.0f, 22.0f) >= 15.0f);
    }

    // 3. SDI Training Auto-Reset: Off clears streak on fail and resets sinceResetFrames cleanly.
    ScenarioState st;
    scenarioStateInit(st);
    ScenarioConfig sdi;
    memset(&sdi, 0, sizeof(sdi));
    sdi.preset = kScenarioMultiHitSdi;
    sdi.sdiPreset = kSdiPresetLucasUsmash;
    sdi.sdiLucasSetup = kSdiLucasDirect;
    sdi.autoReset = 0; // Off
    ScenarioStepInput in = makeIdleInput(bf);
    ScenarioStepAction act;
    stepScenario(st, sdi, in, s, act); // initial warp
    st.scenarioStreak = 3u;
    st.scenarioRepArmed = true;
    st.scenarioRepCleared = false;
    st.sdiPhase = kSdiGraded;
    st.sdiOutcome = kSdiOutKo;
    st.sinceResetFrames = 300u;
    u32 prevComp = st.completionCount, prevRes = st.resetCount, prevAuto = st.autoResetRepDone;
    for (int f = 0; f < 40 && st.autoResetRepDone == prevAuto; f++)
    {
        stepScenario(st, sdi, in, s, act);
    }
    CHECK(st.autoResetRepDone > prevAuto);
    CHECK_EQ(0u, static_cast<unsigned>(st.sinceResetFrames));
    scenarioSyncStreakAfterStep(st, st.activePreset, prevComp, prevRes, st.techBest, st.scenarioBest, prevAuto);
    CHECK_EQ(0u, static_cast<unsigned>(st.scenarioStreak));

    // 4. Grab Defense (Stand / P1 Grabs): P1 throwing CPU is unscored (sdiNoContest=true, no miss),
    //    while P1 holding CPU until CPU breaks free (CaptureCut) records grabEscapeFrames & sawGrabEscape.
    scenarioStateInit(st);
    ScenarioConfig gd;
    memset(&gd, 0, sizeof(gd));
    gd.preset = kScenarioGrabDefense;
    gd.grabAction = kGrabActStand;
    in = makeIdleInput(bf);
    stepScenario(st, gd, in, s, act); // warp
    in.cpuStatus = game::kStatusCaptureThrown;
    stepScenario(st, gd, in, s, act);
    CHECK_EQ(static_cast<int>(kGdResolved), static_cast<int>(st.gdPhase));
    CHECK(st.sdiNoContest);

    scenarioStateInit(st);
    in = makeIdleInput(bf);
    stepScenario(st, gd, in, s, act); // warp
    in.cpuStatus = game::kStatusCaptureWait;
    stepScenario(st, gd, in, s, act);
    stepScenario(st, gd, in, s, act);
    CHECK_EQ(2u, static_cast<unsigned>(st.grabEscapeFrames));
    in.cpuStatus = game::kStatusCaptureCut;
    stepScenario(st, gd, in, s, act);
    CHECK(st.sawGrabEscape);
    CHECK_EQ(2u, static_cast<unsigned>(st.grabEscapeFrames));
    CHECK_EQ(static_cast<int>(kGdResolved), static_cast<int>(st.gdPhase));

    // 5. Edgeguard Offense & Defense pendingReset pass real fighter kind (Yoshi lift & PKT wall clearance).
    scenarioStateInit(st);
    ScenarioConfig egOff;
    memset(&egOff, 0, sizeof(egOff));
    egOff.preset = kScenarioEdgeguard;
    egOff.edgeguardRole = kEgRoleOffense;
    egOff.edgeguardSetup = kEgSetupSpawn;
    egOff.side = kScenarioSideRight;
    egOff.edgeguardDj = kEgDjSpent;
    egOff.edgeguardDist = kEgDistDeep;
    in = makeIdleInput(bf);
    in.cpuFtKind = 0x04; // Yoshi
    stepScenario(st, egOff, in, s, act);
    CHECK(act.warpCpu);
    CHECK(act.spawns.cpuY >= bf.rightLedge.y - 20.01f);

    // Defense pendingReset uses in.hmnFtKind (Ness PKT 16u wall clearance).
    scenarioStateInit(st);
    ScenarioConfig egDef2 = egOff;
    egDef2.edgeguardRole = kEgRoleDefense;
    in = makeIdleInput(bf);
    in.hmnFtKind = 0x0A; // Ness
    stepScenario(st, egDef2, in, s, act);
    CHECK(act.warpHmn);
    CHECK(act.spawns.hmnX >= bf.rightLedge.x + 15.99f);
}

TEST(scenario_presets, edgeguard_offense_autoreset_launch_variance_save_spot_and_hmn_sd)
{
    StageGeometry bf = makeBattlefieldGeometry();
    main::Settings s;
    memset(&s, 0, sizeof(s));

    // 1. Auto-Reset live toggle in Edgeguard Offense drives comboTrainer.enabled & recoveryTrainer.
    ScenarioState st;
    scenarioStateInit(st);
    ScenarioConfig cfg = makeCfg(kScenarioEdgeguard, 1, kScenarioSideRight);
    cfg.edgeguardRole = kEgRoleOffense;
    cfg.autoReset = 1;
    applyScenarioConfig(st, cfg, s);
    CHECK_EQ(1, static_cast<int>(s.comboTrainer.enabled));
    CHECK_EQ(1, static_cast<int>(s.comboTrainer.recoveryTrainer));

    cfg.autoReset = 0;
    CHECK(applyScenarioConfig(st, cfg, s));
    CHECK_EQ(0, static_cast<int>(s.comboTrainer.enabled));
    CHECK_EQ(0, static_cast<int>(s.comboTrainer.recoveryTrainer));

    cfg.autoReset = 1;
    CHECK(applyScenarioConfig(st, cfg, s));
    CHECK_EQ(1, static_cast<int>(s.comboTrainer.enabled));
    CHECK_EQ(1, static_cast<int>(s.comboTrainer.recoveryTrainer));

    // 2. applyEdgeguardLaunchVariance leaves Off untouched and varies Low/Med/High cleanly inside angle/blast bounds.
    u32 rng = 0x13572468u;
    EdgeguardLaunchParams baseLp;
    computeEdgeguardLaunch(kEgStrNormal, bf.rightLedge, 1.0f, rng, baseLp);
    EdgeguardLaunchParams offLp = baseLp;
    applyEdgeguardLaunchVariance(kScenarioVarOff, 1.0f, rng, offLp);
    CHECK(fabsf(offLp.startX - baseLp.startX) < 0.0001f);
    CHECK(fabsf(offLp.startY - baseLp.startY) < 0.0001f);
    CHECK(fabsf(offLp.angleDeg - baseLp.angleDeg) < 0.0001f);

    bool sawDiff = false;
    for (u8 v = kScenarioVarLow; v <= kScenarioVarHigh; v++)
    {
        for (int i = 0; i < 16; i++)
        {
            EdgeguardLaunchParams lp = baseLp;
            applyEdgeguardLaunchVariance(v, 1.0f, rng, lp);
            clampEdgeguardLaunchToBlast(bf, 1.0f, lp);
            CHECK(lp.angleDeg >= 12.0f && lp.angleDeg <= 44.0f);
            CHECK(lp.startX < bf.blast.right - 20.0f);
            CHECK(lp.startY > bf.blast.bottom + 30.0f && lp.startY < bf.blast.top - 20.0f);
            if (fabsf(lp.startX - baseLp.startX) > 0.25f || fabsf(lp.angleDeg - baseLp.angleDeg) > 0.25f)
            {
                sawDiff = true;
            }
        }
    }
    CHECK(sawDiff);

    // 3. captureEdgeguardCustomHmnSpot + resolveEdgeguardHmnSpawn mirrors floor & platform spots across Left/Right.
    EdgeguardCustomHmnSpot spot;
    memset(&spot, 0, sizeof(spot));
    // Save on right side platform facing inward (-1.0f) relative to right ledge.
    CHECK(captureEdgeguardCustomHmnSpot(bf, kScenarioSideRight, 38.0f, 27.2f, -1.0f, spot));
    CHECK(spot.valid);
    CHECK(spot.relFacing < 0.0f);

    float rx = 0.0f, ry = 0.0f, rlr = 0.0f;
    resolveEdgeguardHmnSpawn(bf, kScenarioSideRight, kScenarioVarOff, &spot, rng, rx, ry, rlr);
    CHECK(fabsf(rx - 38.0f) < 0.1f);
    CHECK(fabsf(ry - 27.2f) < 0.1f);
    CHECK(rlr < 0.0f); // still facing inward on right side

    float lx = 0.0f, ly = 0.0f, llr = 0.0f;
    resolveEdgeguardHmnSpawn(bf, kScenarioSideLeft, kScenarioVarOff, &spot, rng, lx, ly, llr);
    CHECK(fabsf(lx - (-38.0f)) < 0.5f); // mirrored onto left side platform
    CHECK(fabsf(ly - 27.2f) < 0.1f);
    CHECK(llr > 0.0f); // facing inward (+1) on left side

    // With Random Spacing enabled on a saved platform spot (even right at the platform lip),
    // HMN stays clamped on its supporting platform and never drops onto the main floor.
    EdgeguardCustomHmnSpot lipSpot;
    memset(&lipSpot, 0, sizeof(lipSpot));
    const StagePlatform& rPlat = bf.platforms[1];
    CHECK(captureEdgeguardCustomHmnSpot(bf, kScenarioSideRight, rPlat.rightX - 3.0f, rPlat.y, 1.0f, lipSpot));
    bool sawPlatVar = false;
    for (int i = 0; i < 32; i++)
    {
        float vx = 0.0f, vy = 0.0f, vlr = 0.0f;
        resolveEdgeguardHmnSpawn(bf, kScenarioSideRight, kScenarioVarHigh, &lipSpot, rng, vx, vy, vlr);
        CHECK(fabsf(vy - rPlat.y) < 0.1f);
        CHECK(vx >= rPlat.leftX + 2.9f && vx <= rPlat.rightX - 2.9f);
        if (fabsf(vx - (rPlat.rightX - 3.0f)) > 0.25f) sawPlatVar = true;
    }
    CHECK(sawPlatVar);

    // computeScenarioSpawnsEx honors egCustom spot cleanly on both sides.
    ScenarioConfig spCfg = makeCfg(kScenarioEdgeguard, 1, kScenarioSideLeft);
    spCfg.edgeguardRole = kEgRoleOffense;
    spCfg.variance = kScenarioVarOff;
    ScenarioSpawns sp;
    computeScenarioSpawnsEx(spCfg, -1, rng, bf, sp, NULL, -1, &spot);
    CHECK(sp.valid);
    CHECK(fabsf(sp.hmnX - lx) < 0.1f);
    CHECK(fabsf(sp.hmnY - ly) < 0.1f);
    CHECK(sp.hmnLr > 0.0f);

    // 4. HMN SD (hmnDanger) in Edgeguard Offense resets BOTH HMN and CPU cleanly.
    scenarioStateInit(st);
    ScenarioConfig sdCfg = makeCfg(kScenarioEdgeguard, 1, kScenarioSideRight);
    sdCfg.edgeguardRole = kEgRoleOffense;
    sdCfg.autoReset = 1;
    ScenarioStepInput in = makeIdleInput(bf);
    ScenarioStepAction act;
    stepScenario(st, sdCfg, in, s, act); // initial warp
    CHECK_EQ(1u, st.resetCount);
    stepScenario(st, sdCfg, in, s, act); // frame 1 onscreen
    in.hmnX = bf.blast.right - 4.0f; // near blastzone -> hmnDanger on frame 2
    in.hmnY = bf.blast.bottom + 4.0f;
    in.hmnAir = true;
    stepScenario(st, sdCfg, in, s, act);
    CHECK_EQ(2u, st.resetCount);
    CHECK(act.warpHmn);
    CHECK(act.warpCpu);
}

TEST(scenario_presets, crouch_cancel_situations_cutoff_grab_delay_random_pct_and_method)
{
    StageGeometry bf = makeBattlefieldGeometry();
    main::Settings s;
    memset(&s, 0, sizeof(s));
    ScenarioState st;
    ScenarioStepInput in;
    ScenarioStepAction act;

    // 1. All 4 Situations produce distinct, sensible spawn spacings (Run-Up wider than Standing).
    {
        u32 rng = 0x13579BDFu;
        ScenarioConfig cStand = makeCfg(kScenarioCrouchCancel);
        cStand.ccPreset = kCcSitStanding;
        ScenarioSpawns spStand;
        computeScenarioSpawnsEx(cStand, -1, rng, bf, spStand);

        ScenarioConfig cRun = makeCfg(kScenarioCrouchCancel);
        cRun.ccPreset = kCcSitRunUp;
        ScenarioSpawns spRun;
        computeScenarioSpawnsEx(cRun, -1, rng, bf, spRun);

        CHECK(spStand.valid && spRun.valid);
        CHECK(fabsf(spRun.cpuX - spRun.hmnX) > fabsf(spStand.cpuX - spStand.hmnX) + 6.0f);
    }

    // 2. CC Only (floorhug without punish within grace window) grades kCcOutCcOnly and does not increment completionCount.
    {
        ScenarioConfig cfg = makeCfg(kScenarioCrouchCancel);
        cfg.ccPreset = kCcSitStanding;
        cfg.ccPercent = kCcPct15;
        scenarioStateInit(st);
        in = makeIdleInput(bf);
        stepScenario(st, cfg, in, s, act); // initial warp
        stepScenario(st, cfg, in, s, act); // baseline sync
        in.ccDetHitCount = 1u;
        in.ccDetLastOutcome = 2u; // kCcDetStandingAsdiDown (ASDI-Down)
        in.ccDetLastSaved = 4;
        in.cpuActionable = false;
        stepScenario(st, cfg, in, s, act);
        CHECK_EQ(static_cast<int>(kCcMethodAsdiDown), static_cast<int>(st.ccMethod));
        in.cpuActionable = true;
        stepScenario(st, cfg, in, s, act); // enters kCcLateFlashed
        for (int f = 0; f < 46; f++)
        {
            stepScenario(st, cfg, in, s, act);
        }
        CHECK_EQ(static_cast<int>(kCcOutCcOnly), static_cast<int>(st.ccOutcome));
        CHECK_EQ(0u, st.completionCount);
        ScenarioHudPlate plate;
        CHECK(formatScenarioStatPlate(st, cfg, plate));
        CHECK(strcmp(plate.rows[0].value, "CC Only") == 0);
        CHECK(strcmp(plate.rows[1].value, "ASDI-Down") == 0);
        // ASDI Tech differentiates Result ("Ground Tech") from Method ("ASDI Tech") with zero duplicate text.
        st.ccOutcome = kCcOutAsdiTech;
        st.ccMethod = kCcMethodAsdiTech;
        CHECK(formatScenarioStatPlate(st, cfg, plate));
        CHECK(strcmp(plate.rows[0].value, "Ground Tech") == 0);
        CHECK(strcmp(plate.rows[1].value, "ASDI Tech") == 0);
    }

    // 3. CC vs Grab: getting grabbed fails with kCcOutGrabbed; hitting/dodging CPU grab passes!
    {
        ScenarioConfig cfg = makeCfg(kScenarioCrouchCancel);
        cfg.ccPreset = kCcSitVsGrab;
        scenarioStateInit(st);
        in = makeIdleInput(bf);
        stepScenario(st, cfg, in, s, act);
        stepScenario(st, cfg, in, s, act);
        in.cpuStatus = game::kStatusCatch;
        in.hmnStatus = game::kStatusCapturePulled;
        stepScenario(st, cfg, in, s, act);
        CHECK_EQ(static_cast<int>(kCcOutGrabbed), static_cast<int>(st.ccOutcome));
        CHECK_EQ(0u, st.completionCount);

        // Next rep: CPU tries to grab, player stuffs/hits CPU -> Punished!
        st.pendingReset = true;
        in = makeIdleInput(bf);
        stepScenario(st, cfg, in, s, act);
        stepScenario(st, cfg, in, s, act);
        in.cpuStatus = game::kStatusCatch;
        stepScenario(st, cfg, in, s, act);
        CHECK_EQ(1u, static_cast<unsigned>(st.ccSawCpuGrab));
        in.cpuStatus = game::kStatusDamage;
        in.cpuHitstun = 10;
        stepScenario(st, cfg, in, s, act);
        CHECK_EQ(static_cast<int>(kCcOutPunished), static_cast<int>(st.ccOutcome));
        CHECK_EQ(1u, st.completionCount);
    }

    // 4. Cutoff Read: rolls safe (<= cutoff) vs above-cutoff (> cutoff), formats "Breaks @ 42%",
    //    and grades shielding above cutoff as kCcOutGoodRead ("Good Read!").
    {
        ScenarioConfig cfg = makeCfg(kScenarioCrouchCancel);
        cfg.ccPreset = kCcSitCutoffRead;
        cfg.ccMove = kCcAtkDTilt;
        scenarioStateInit(st);
        bool sawBelow = false;
        bool sawAbove = false;
        for (int r = 0; r < 16; r++)
        {
            in = makeIdleInput(bf);
            in.ccLiveCutoffPct = 42u;
            in.ccLiveCutoffValid = 1u;
            if (r > 0) st.pendingReset = true;
            stepScenario(st, cfg, in, s, act);
            CHECK(act.useExplicitHmnDmg);
            CHECK_EQ(42u, static_cast<unsigned>(st.ccCutoffPct));
            CHECK_EQ(1u, static_cast<unsigned>(st.ccCutoffValid));
            if (st.ccCutoffAbove != 0u)
            {
                sawAbove = true;
                CHECK(act.hmnDmg > 42.0f);
            }
            else
            {
                sawBelow = true;
                CHECK(act.hmnDmg <= 42.0f);
            }
        }
        CHECK(sawBelow && sawAbove);

        // Force an above-cutoff rep and verify shielding passes as Good Read!
        st.ccCutoffAbove = 1u;
        st.ccPhase = kCcWaitHit;
        in = makeIdleInput(bf);
        in.ccLiveCutoffPct = 42u;
        in.ccLiveCutoffValid = 1u;
        in.hmnShieldReceived = true;
        in.hmnShieldStun = 6;
        stepScenario(st, cfg, in, s, act);
        CHECK_EQ(static_cast<int>(kCcOutGoodRead), static_cast<int>(st.ccOutcome));
        ScenarioHudPlate plate;
        CHECK(formatScenarioStatPlate(st, cfg, plate));
        CHECK(strcmp(plate.rows[0].value, "Good Read!") == 0);
        CHECK(strcmp(plate.rows[1].label, "Cutoff") == 0);
        CHECK(strcmp(plate.rows[1].value, "Over 42%") == 0);
        st.ccCutoffAbove = 0u;
        CHECK(formatScenarioStatPlate(st, cfg, plate));
        CHECK(strcmp(plate.rows[1].value, "Under 42%") == 0);
    }

    // 5. Random % varies explicit act.hmnDmg cleanly across reps.
    {
        ScenarioConfig cfg = makeCfg(kScenarioCrouchCancel);
        cfg.ccPreset = kCcSitStanding;
        cfg.ccPercent = kCcPct30;
        cfg.randomPercent = kScenarioVarHigh;
        scenarioStateInit(st);
        float minPct = 999.0f;
        float maxPct = -1.0f;
        for (int r = 0; r < 16; r++)
        {
            in = makeIdleInput(bf);
            if (r > 0) st.pendingReset = true;
            stepScenario(st, cfg, in, s, act);
            CHECK(act.useExplicitHmnDmg);
            if (act.hmnDmg < minPct) minPct = act.hmnDmg;
            if (act.hmnDmg > maxPct) maxPct = act.hmnDmg;
        }
        CHECK(maxPct - minPct >= 8.0f);
    }

    // 6. CPU Attacks driver + Random Delay (Off vs Varied) runs cleanly with zero sticky flags.
    {
        ScenarioCpuState cpuSt;
        scenarioCpuStateReset(cpuSt);
        ScenarioCpuInput cin;
        memset(&cin, 0, sizeof(cin));
        cin.preset = kScenarioCrouchCancel;
        cin.ccPreset = kCcSitStanding;
        cin.ccMove = kCcAtkShfflAir;
        cin.ccResolvedAtk = kCcResShfflNair;
        cin.ccRandomDelay = 0u;
        cin.hmnX = -6.0f;
        cin.cpuX = 4.0f;
        cin.cpuLr = -1.0f;
        cin.cpuCanAct = true;
        cin.rng = 0x12345678u;
        ScenarioCpuOutput out;
        bool sawJump = false;
        bool sawAirAtk = false;
        for (int f = 0; f < 80; f++)
        {
            cin.cpuAir = (f >= 20 && f <= 38);
            cin.cpuVy = (f >= 20 && f <= 26) ? 1.2f : -0.8f;
            stepScenarioCpu(cin, cpuSt, out);
            if ((out.buttons & (1u << 2)) != 0u) sawJump = true; // kBtnJump
            if (cin.cpuAir && ((out.buttons & (1u << 0)) != 0u)) sawAirAtk = true; // kBtnAttack
        }
        CHECK(sawJump);
        CHECK(sawAirAtk);

        // Varied delay widens initial delay distribution beyond fixed 14..16f.
        cin.ccMove = kCcAtkDTilt;
        cin.ccResolvedAtk = kCcResDTilt;
        cin.ccRandomDelay = 1u;
        cin.cpuAir = false;
        u8 minD = 255u, maxD = 0u;
        for (int t = 0; t < 24; t++)
        {
            scenarioCpuStateReset(cpuSt);
            cin.rng = 0x10203040u + static_cast<u32>(t) * 0x9E3779B9u;
            stepScenarioCpu(cin, cpuSt, out);
            if (cpuSt.delay < minD) minD = cpuSt.delay;
            if (cpuSt.delay > maxD) maxD = cpuSt.delay;
        }
        CHECK(maxD - minD >= 12u);
    }

    // 7. Run-Up CC pokes NEVER press Attack in Dash (0x03) / Run (0x04) / RunBrake (0x05),
    //    initiate crouch-brake (0, -0.8) in Run/RunBrake, and fire exact pokes on Squat (0x11).
    {
        ScenarioCpuState cpuSt;
        ScenarioCpuInput cin;
        ScenarioCpuOutput out;
        memset(&cin, 0, sizeof(cin));
        cin.preset = kScenarioCrouchCancel;
        cin.ccPreset = kCcSitRunUp;
        cin.ccMove = kCcAtkDTilt;
        cin.ccResolvedAtk = kCcResDTilt;
        cin.hmnX = -14.0f;
        cin.cpuX = 2.0f; // absDx = 16
        cin.cpuLr = -1.0f;
        cin.cpuVx = -1.8f;
        cin.cpuCanAct = true;

        // Dash (0x03) inside reach: must NOT press A (would emit AttackDash).
        scenarioCpuStateReset(cpuSt);
        cpuSt.phase = 1;
        cin.cpuStatus = game::kStatusDash;
        cin.cpuX = -6.0f; // absDx = 8 < reach(11.2)
        stepScenarioCpu(cin, cpuSt, out);
        CHECK_EQ(0u, out.buttons & cpu::button::kAttack);

        // Run (0x04) within brakeDist (11.2 + 1.8*3.5 = 17.5): initiates crouch-brake (0, -0.80), no A.
        scenarioCpuStateReset(cpuSt);
        cpuSt.phase = 1;
        cin.cpuStatus = game::kStatusRun;
        cin.cpuX = 2.0f; // absDx = 16 <= 17.5
        stepScenarioCpu(cin, cpuSt, out);
        CHECK_EQ(0u, out.buttons);
        CHECK(fabsf(out.stickX) < 0.01f);
        CHECK(out.stickY <= -0.75f);

        // RunBrake (0x05): holds crouch-brake (0, -0.80), no A.
        cin.cpuStatus = game::kStatusRunBrake;
        stepScenarioCpu(cin, cpuSt, out);
        CHECK_EQ(0u, out.buttons);
        CHECK(out.stickY <= -0.75f);

        // Squat (0x11): fires D-Tilt immediately (kAttack + stickY = -0.70).
        cin.cpuStatus = game::kStatusSquat;
        cin.cpuX = -4.0f; // absDx = 10
        stepScenarioCpu(cin, cpuSt, out);
        CHECK((out.buttons & cpu::button::kAttack) != 0u);

        // 8. CPU Dash-In Marth Dash Attack spacing: 32u spawn runway, fighter-aware trigger (~21.5u + |vx|),
        //    and lower-bound guard prevents pressing A too close and sliding past P1!
        {
            ScenarioConfig cDash = makeCfg(kScenarioCrouchCancel);
            cDash.ccPreset = kCcSitRunUp;
            cDash.ccMove = kCcAtkDash;
            ScenarioSpawns spDash;
            u32 dRng = 17u;
            computeScenarioSpawnsEx(cDash, 0x11, dRng, bf, spDash);
            CHECK(spDash.valid);
            CHECK(fabsf(spDash.cpuX - spDash.hmnX) >= 31.5f);

            ScenarioCpuState ds;
            ScenarioCpuInput di;
            ScenarioCpuOutput dout;
            memset(&di, 0, sizeof(di));
            di.preset = kScenarioCrouchCancel;
            di.ccPreset = kCcSitRunUp;
            di.ccMove = kCcAtkDash;
            di.ccResolvedAtk = kCcResDash;
            di.cpuFtKind = 0x11; // Marth
            di.cpuStatus = game::kStatusRun;
            di.cpuLr = -1.0f;
            di.cpuVx = -1.8f;
            di.cpuCanAct = true;
            di.hmnX = -15.0f;

            // Far (absDx = 28 > 21.5 + 1.8): keeps dashing in without premature swing.
            scenarioCpuStateReset(ds);
            ds.phase = 1;
            di.cpuX = 13.0f;
            stepScenarioCpu(di, ds, dout);
            CHECK_EQ(0u, dout.buttons & cpu::button::kAttack);
            CHECK(dout.stickX < -0.5f);

            // Sweetspot lunge (absDx = 21 <= 21.5 + 1.8 and >= 12 * 0.75 = 9): fires Dash Attack!
            scenarioCpuStateReset(ds);
            ds.phase = 1;
            di.cpuX = 6.0f;
            stepScenarioCpu(di, ds, dout);
            CHECK((dout.buttons & cpu::button::kAttack) != 0u);

            // Too close (absDx = 6 < 9): backs off instead of pressing A and sliding behind P1!
            scenarioCpuStateReset(ds);
            ds.phase = 1;
            di.cpuX = -9.0f;
            stepScenarioCpu(di, ds, dout);
            CHECK_EQ(0u, dout.buttons & cpu::button::kAttack);
            CHECK(dout.stickX > 0.5f);
        }
        CHECK(out.stickY <= -0.65f);

        // Squat (0x11) for F-Tilt: fires kAttack + stickX toward + stickY = -0.25 (not D-Tilt!).
        scenarioCpuStateReset(cpuSt);
        cpuSt.phase = 1;
        cin.ccResolvedAtk = kCcResFTilt;
        stepScenarioCpu(cin, cpuSt, out);
        CHECK((out.buttons & cpu::button::kAttack) != 0u);
        CHECK(out.stickX < -0.5f);
        CHECK(out.stickY > -0.4f);

        // Dash Attack (kCcResDash): never fires while facing away; respects live ccAttackReach & backs off below minReach.
        scenarioCpuStateReset(cpuSt);
        cpuSt.phase = 1;
        cin.ccResolvedAtk = kCcResDash;
        cin.ccAttackReach = 22.0f;
        cin.ccAttackMinReach = 12.0f;
        cin.cpuStatus = game::kStatusDash;
        cin.cpuX = 5.0f; // absDx = 19 <= 22
        cin.cpuLr = 1.0f; // facing AWAY from hmnX (-14)
        stepScenarioCpu(cin, cpuSt, out);
        CHECK_EQ(0u, out.buttons & cpu::button::kAttack);

        cin.cpuLr = -1.0f; // facing hmnX (-14), absDx = 19 <= 22 -> fires Dash Attack!
        stepScenarioCpu(cin, cpuSt, out);
        CHECK((out.buttons & cpu::button::kAttack) != 0u);

        // Too close in neutral (< ccAttackMinReach = 12): backs off away from P1 before dashing in.
        scenarioCpuStateReset(cpuSt);
        cpuSt.phase = 1;
        cin.cpuStatus = game::kStatusWait;
        cin.cpuX = -6.0f; // absDx = 8 < 12
        stepScenarioCpu(cin, cpuSt, out);
        CHECK_EQ(0u, out.buttons);
        CHECK(out.stickX > 0.5f); // backs away (+X away from hmnX=-14)
    }
}

TEST(scenario_presets, regression_combo_lab_grab_defense_and_techchase_fixes)
{
    StageGeometry fd = makeFdGeometry();

    // 1. Combo Lab honors Auto-Reset: Off and preserves user-tuned trainer/CPU knobs across Random % changes.
    {
        main::Settings s;
        memset(&s, 0, sizeof(s));
        ScenarioState st;
        scenarioStateInit(st);
        ScenarioConfig cfg = makeCfg(kScenarioComboLab);
        cfg.autoReset = 0;
        CHECK(applyScenarioConfig(st, cfg, s));
        CHECK_EQ(0u, s.comboTrainer.fixPosition);

        s.comboTrainer.resetDelay = main::kComboDelay60;
        s.cpu.options.tdi = cpu::kTdiSurvival;
        cfg.randomPercent = kScenarioVarMed;
        applyScenarioConfig(st, cfg, s);
        CHECK_EQ(static_cast<u8>(main::kComboDelay60), s.comboTrainer.resetDelay);
        CHECK_EQ(static_cast<u8>(cpu::kTdiSurvival), s.cpu.options.tdi);
        CHECK_EQ(0u, s.comboTrainer.fixPosition);

        cfg.autoReset = 1;
        applyScenarioConfig(st, cfg, s);
        CHECK_EQ(1u, s.comboTrainer.fixPosition);
        CHECK_EQ(static_cast<u8>(main::kComboDelay60), s.comboTrainer.resetDelay);
    }

    // 2. Grab Defense: heavy CPU (DK 0x01) grabs at wide pushbox contact (~12u), Back-Throw Away DI uses
    //    launch velocity direction, vertical Survival DI accepts full horizontal, and mash-out shows escape on Panel B.
    {
        ScenarioCpuState cs;
        ScenarioCpuInput ci;
        ScenarioCpuOutput co;
        scenarioCpuStateReset(cs);
        memset(&ci, 0, sizeof(ci));
        ci.preset = kScenarioGrabDefense;
        ci.grabAction = kGrabActFThrow;
        ci.cpuFtKind = 0x01; // Donkey Kong (heavy pushbox)
        ci.cpuStatus = game::kStatusWait;
        ci.cpuCanAct = true;
        ci.cpuLr = -1.0f;
        ci.hmnX = 0.0f;
        ci.cpuX = 12.0f;
        ci.rng = 0x13579BDFu;
        bool grabbed = false;
        for (int f = 0; f < 30; f++)
        {
            stepScenarioCpu(ci, cs, co);
            if ((co.buttons & (cpu::button::kAttack | cpu::button::kGuard))
                == (cpu::button::kAttack | cpu::button::kGuard))
            {
                grabbed = true;
                break;
            }
        }
        CHECK(grabbed);

        // Back-Throw launches LEFT (kbVx=-1.5, kbVy=1.2) while hmnX=20 > cpuX=14: DI Left-Down (-0.62, -0.78) is Away!
        CHECK_EQ(static_cast<int>(kGrabDiGood),
                 static_cast<int>(gradeGrabThrowDi(-1.5f, 1.2f, -0.62f, -0.78f, 20.0f, 14.0f, 0.0f, 30.0f, kGrabDiAway)));
        // Pure vertical up-throw under explicit Survival: full horizontal L/R grades Good DI.
        CHECK_EQ(static_cast<int>(kGrabDiGood),
                 static_cast<int>(gradeGrabThrowDi(0.0f, 2.0f, -0.95f, 0.0f, 10.0f, 10.0f, 0.0f, 95.0f, kGrabDiSurvival)));

        // Mash-out in a Throw mode displays escape frames instead of "Throw DI: Ready".
        ScenarioState st;
        scenarioStateInit(st);
        st.activePreset = kScenarioGrabDefense;
        st.resetCount = 1;
        st.gdPhase = kGdResolved;
        st.sawGrabEscape = true;
        st.grabDiGrade = kGrabDiNone;
        st.grabEscapeFrames = 18;
        ScenarioConfig grCfg = makeCfg(kScenarioGrabDefense);
        grCfg.grabAction = kGrabActFThrow;
        ScenarioHudPlate plate;
        CHECK(formatScenarioStatPlate(st, grCfg, plate));
        CHECK(strcmp(plate.rows[0].value, "18f Out") == 0);
    }

    // 3. Techchase Offense: Free Hit non-knockdown light hit does NOT flash or wipe streak; pre-started swing grades Late.
    {
        main::Settings s;
        memset(&s, 0, sizeof(s));
        ScenarioState st;
        scenarioStateInit(st);
        ScenarioConfig tcCfg = makeCfg(kScenarioTechchase);
        tcCfg.techSetup = kTechSetupFreeHit;
        tcCfg.techEscape = kTechEscIntangFlash;
        ScenarioStepInput in = makeIdleInput(fd);
        ScenarioStepAction act;
        stepScenario(st, tcCfg, in, s, act);
        st.techStreak = 4;

        // Brief DamageFly followed by grounded neutral without knockdown/tech -> calm WaitDrop, streak preserved, no flash.
        in.cpuAir = true;
        in.cpuStatus = game::kStatusDamageFly;
        in.cpuHitstun = 10;
        in.cpuActionable = false;
        stepScenario(st, tcCfg, in, s, act);
        CHECK_EQ(kTcAirborne, st.tcPhase);
        in.cpuAir = false;
        in.cpuStatus = game::kStatusWait;
        in.cpuHitstun = 0;
        in.cpuActionable = true;
        stepScenario(st, tcCfg, in, s, act);
        CHECK(!act.techFlashCpu);
        CHECK_EQ(4u, st.techStreak);
        CHECK_EQ(kTcWaitDrop, st.tcPhase);

        // Pre-started attack already in Attack status on CPU's first actionable frame grades Late!
        in.cpuStatus = game::kStatusPassive;
        in.cpuActionable = false;
        in.hmnStatus = game::kStatusAttackS4;
        stepScenario(st, tcCfg, in, s, act); // enters kTcTechWindow while P1 already mid-swing
        in.cpuStatus = game::kStatusWait;
        in.cpuActionable = true;
        stepScenario(st, tcCfg, in, s, act);
        CHECK_EQ(kTcMissed, st.tcPhase);
        CHECK_EQ(kTechResLate, st.techResult);
    }

    // 4. Techchase Defense: single-pulse kTcdReset & zero launch while Dead/OutOfPlay.
    {
        TechchaseDefState tcdSt;
        techchaseDefReset(tcdSt);
        TechchaseDefConfig tcdCfg;
        techchaseDefDefaultConfig(tcdCfg);
        TechchaseDefInput tin;
        memset(&tin, 0, sizeof(tin));
        tin.hmnStatus = game::kStatusWait;
        tin.hmnActionable = 1u;
        tin.cpuCanAct = 1u;
        tin.floorLeft = -60.0f;
        tin.floorRight = 60.0f;
        TechchaseDefOutput tout;

        // Manual reset emits requestReset strictly once on entry, not again on subsequent kTcdReset frames.
        tin.manualResetEdge = 1u;
        techchaseDefStep(tcdSt, tcdCfg, tin, tout);
        CHECK_EQ(1u, tout.requestReset);
        tin.manualResetEdge = 0u;
        tin.stageReady = 0u;
        techchaseDefStep(tcdSt, tcdCfg, tin, tout);
        CHECK_EQ(0u, tout.requestReset);

        // In kTcdStage while HMN is OutOfPlay/Dead: never emits requestLaunch even past settle frames!
        tcdSt.phase = kTcdStage;
        tcdSt.phaseTimer = 0u;
        tin.hmnOutOfPlay = 1u;
        tin.stageReady = 0u;
        for (int f = 0; f < 40; f++)
        {
            techchaseDefStep(tcdSt, tcdCfg, tin, tout);
            CHECK_EQ(0u, tout.requestLaunch);
        }
    }

    // 5. Edgeguard & Techchase preserve user-edited percents / Ledge Option / Mixup Weights across Random % / Auto-Reset.
    {
        main::Settings s;
        memset(&s, 0, sizeof(s));
        ScenarioState st;
        scenarioStateInit(st);
        ScenarioConfig egCfg = makeCfg(kScenarioEdgeguard);
        applyScenarioConfig(st, egCfg, s);
        s.cpu.percent = 115;
        s.cpu.options.ledgeOption = cpu::kLedgeRoll;
        egCfg.randomPercent = kScenarioVarMed;
        egCfg.autoReset = 0;
        applyScenarioConfig(st, egCfg, s);
        CHECK_EQ(115u, static_cast<u32>(s.cpu.percent));
        CHECK_EQ(static_cast<int>(cpu::kLedgeRoll), static_cast<int>(s.cpu.options.ledgeOption));

        ScenarioState tcSt;
        scenarioStateInit(tcSt);
        ScenarioConfig tcCfg = makeCfg(kScenarioTechchase);
        applyScenarioConfig(tcSt, tcCfg, s);
        s.cpu.options.techChance[0] = 70;
        s.cpu.options.techChance[1] = 25;
        s.cpu.options.techChance[2] = 25;
        s.cpu.options.techChance[3] = 0;
        s.cpu.options.getupChance[0] = 50;
        s.cpu.options.getupChance[1] = 50;
        s.cpu.options.getupChance[2] = 0;
        s.cpu.options.getupChance[3] = 50;
        tcCfg.randomPercent = kScenarioVarLow;
        tcCfg.techSound = 1;
        applyScenarioConfig(tcSt, tcCfg, s);
        CHECK_EQ(70u, static_cast<u32>(s.cpu.options.techChance[0]));
        CHECK_EQ(25u, static_cast<u32>(s.cpu.options.techChance[1]));
        CHECK_EQ(0u, static_cast<u32>(s.cpu.options.techChance[3]));
        CHECK_EQ(50u, static_cast<u32>(s.cpu.options.getupChance[0]));
        CHECK_EQ(50u, static_cast<u32>(s.cpu.options.getupChance[3]));
    }

    // 6. Ledgetech Offstage D-Air / Leniency & Multi-Hit SDI Leniency re-apply required P1 percent/lock overrides.
    {
        main::Settings s;
        memset(&s, 0, sizeof(s));
        ScenarioState ltSt;
        scenarioStateInit(ltSt);
        ScenarioConfig ltCfg = makeCfg(kScenarioLedgetech);
        ltCfg.ledgetechAttack = kLtAtkFsmash;
        ltCfg.leniency = 1u; // Normal
        applyScenarioConfig(ltSt, ltCfg, s);
        CHECK_EQ(1u, static_cast<u32>(s.general.lockPlayerPercent));
        CHECK_EQ(60u, static_cast<u32>(s.general.playerPercent));

        ltCfg.ledgetechAttack = kLtAtkOffDair;
        applyScenarioConfig(ltSt, ltCfg, s);
        CHECK_EQ(1u, static_cast<u32>(s.general.lockPlayerPercent));
        CHECK_EQ(75u, static_cast<u32>(s.general.playerPercent));

        ltCfg.leniency = 2u; // Strict
        applyScenarioConfig(ltSt, ltCfg, s);
        CHECK_EQ(90u, static_cast<u32>(s.general.playerPercent));

        ltCfg.ledgetechAttack = kLtAtkFsmash;
        applyScenarioConfig(ltSt, ltCfg, s);
        CHECK_EQ(1u, static_cast<u32>(s.general.lockPlayerPercent));
        CHECK_EQ(60u, static_cast<u32>(s.general.playerPercent));

        ScenarioState sdiSt;
        scenarioStateInit(sdiSt);
        ScenarioConfig sdiCfg = makeCfg(kScenarioMultiHitSdi);
        sdiCfg.sdiPreset = kSdiPresetFoxUthrow;
        sdiCfg.leniency = 1u; // Normal
        applyScenarioConfig(sdiSt, sdiCfg, s);
        CHECK_EQ(0u, static_cast<u32>(s.general.lockPlayerPercent));
        CHECK_EQ(45u, static_cast<u32>(s.general.playerPercent));
        sdiCfg.leniency = 2u; // Strict
        applyScenarioConfig(sdiSt, sdiCfg, s);
        CHECK_EQ(35u, static_cast<u32>(s.general.playerPercent));
        sdiCfg.leniency = 0u; // Forgiving
        applyScenarioConfig(sdiSt, sdiCfg, s);
        CHECK_EQ(55u, static_cast<u32>(s.general.playerPercent));
    }
}

TEST(scenario_presets, shield_drop_tilts_upsmash_custom_mix_and_shield_health)
{
    StageGeometry bf = makeBattlefieldGeometry();
    main::Settings s;
    memset(&s, 0, sizeof(s));
    s.cpu.options.shieldHealth = 0; // stale 0 must never cause bogus shield-break animation
    ScenarioState st;
    scenarioStateInit(st);

    // 1. Shield Drop and Slide-Off both keep CPU shieldHealth full when infiniteShields is On.
    ScenarioConfig cfg = makeCfg(kScenarioShieldDrop);
    cfg.shieldDropAttack = kSdAtkUpTilt;
    applyScenarioConfig(st, cfg, s);
    CHECK_EQ(static_cast<int>(cpu::kShieldsOn), static_cast<int>(s.cpu.options.infiniteShields));
    CHECK_EQ(static_cast<int>(cpu::kShieldFull), static_cast<int>(s.cpu.options.shieldHealth));

    // 2. Resolved attack mapping covers all 8 CPU Attack choices and u8 Custom Mix bitmask.
    u32 rng = 7u;
    CHECK_EQ(static_cast<int>(kSdResBelowUair), static_cast<int>(resolveShieldDropRepAttack(kSdAtkFullHopUair, 0u, rng)));
    CHECK_EQ(static_cast<int>(kSdResBelowShffl), static_cast<int>(resolveShieldDropRepAttack(kSdAtkShfflAerial, 0u, rng)));
    CHECK_EQ(static_cast<int>(kSdResBelowUtilt), static_cast<int>(resolveShieldDropRepAttack(kSdAtkUpTilt, 0u, rng)));
    CHECK_EQ(static_cast<int>(kSdResBelowUsmash), static_cast<int>(resolveShieldDropRepAttack(kSdAtkUpSmash, 0u, rng)));
    CHECK_EQ(static_cast<int>(kSdResOff), static_cast<int>(resolveShieldDropRepAttack(kSdAtkOff, 0x3Fu, rng)));

    // Single-bit custom mix resolves deterministically to that exact move.
    CHECK_EQ(static_cast<int>(kSdResBelowUtilt),
             static_cast<int>(resolveShieldDropRepAttack(kSdAtkCustomMix, kSdMixBelowUtilt, rng)));
    CHECK_EQ(static_cast<int>(kSdResBelowUsmash),
             static_cast<int>(resolveShieldDropRepAttack(kSdAtkCustomMix, kSdMixBelowUsmash, rng)));
    CHECK_EQ(static_cast<int>(kSdResOnPlatDair),
             static_cast<int>(resolveShieldDropRepAttack(kSdAtkCustomMix, kSdMixOnPlatDair, rng)));
    CHECK_EQ(static_cast<int>(kSdResOnPlatFtilt),
             static_cast<int>(resolveShieldDropRepAttack(kSdAtkCustomMix, kSdMixOnPlatFtilt, rng)));
    // Empty mask safely resolves to Off (CPU stands idle rather than surprising the player).
    CHECK_EQ(static_cast<int>(kSdResOff),
             static_cast<int>(resolveShieldDropRepAttack(kSdAtkCustomMix, 0u, rng)));

    // Custom Mix with only On-Plat F-Tilt spawns CPU on the platform; Below U-Smash spawns on the floor.
    ScenarioConfig mixOn = makeCfg(kScenarioShieldDrop);
    mixOn.shieldDropAttack = kSdAtkCustomMix;
    mixOn.shieldDropMixMask = kSdMixOnPlatFtilt;
    mixOn.shieldDropPlat = kSdPlatLeft;
    ScenarioStepInput in = makeIdleInput(bf);
    ScenarioStepAction act;
    scenarioStateInit(st);
    stepScenario(st, mixOn, in, s, act);
    CHECK(act.warpHmn && act.warpCpu);
    CHECK_EQ(static_cast<int>(kSdResOnPlatFtilt), static_cast<int>(st.resolvedShieldDropAtk));
    CHECK_NEAR(27.2f, act.spawns.cpuY, 0.1f);

    ScenarioConfig mixUnder = makeCfg(kScenarioShieldDrop);
    mixUnder.shieldDropAttack = kSdAtkCustomMix;
    mixUnder.shieldDropMixMask = kSdMixBelowUsmash;
    mixUnder.shieldDropPlat = kSdPlatLeft;
    scenarioStateInit(st);
    stepScenario(st, mixUnder, in, s, act);
    CHECK(act.warpHmn && act.warpCpu);
    CHECK_EQ(static_cast<int>(kSdResBelowUsmash), static_cast<int>(st.resolvedShieldDropAtk));
    CHECK_NEAR(0.0f, act.spawns.cpuY, 0.1f);

    // 3. CPU input scripts: Up-Tilt holds up + A; Up-Smash flicks C-Stick Up; neither presses Guard in air.
    ScenarioCpuInput cin;
    memset(&cin, 0, sizeof(cin));
    cin.preset = kScenarioShieldDrop;
    cin.hasPlatform = true;
    cin.targetPlatY = 27.2f;
    cin.hmnX = -38.8f;
    cin.hmnY = 27.2f;
    cin.cpuX = -38.8f;
    cin.cpuY = 0.0f;
    cin.cpuStatus = 0x00;
    cin.cpuCanAct = true;
    cin.hmnStatus = game::kStatusGuard;
    cin.shieldDropAttack = kSdResBelowUtilt;
    ScenarioCpuState cpuSt;
    ScenarioCpuOutput cpuOut;
    scenarioCpuStateReset(cpuSt);
    cpuSt.phase = 1; // past initial wait delay
    stepScenarioCpu(cin, cpuSt, cpuOut);
    CHECK(cpuOut.active);
    CHECK(cpuOut.stickY > 0.5f && cpuOut.stickY < 0.7f);
    CHECK((cpuOut.buttons & cpu::button::kAttack) != 0u);
    CHECK((cpuOut.buttons & cpu::button::kGuard) == 0u);

    scenarioCpuStateReset(cpuSt);
    cpuSt.phase = 1;
    cin.shieldDropAttack = kSdResBelowUsmash;
    stepScenarioCpu(cin, cpuSt, cpuOut);
    CHECK(cpuOut.active);
    CHECK(cpuOut.stickY > 0.9f);
    CHECK((cpuOut.buttons & (cpu::button::kAttack | cpu::button::kSmash)) == (cpu::button::kAttack | cpu::button::kSmash));
    CHECK((cpuOut.buttons & cpu::button::kGuard) == 0u);

    // Airborne CPU after shield drop never presses Guard even when holdShieldWin is true.
    cin.holdShieldWin = true;
    cin.cpuAir = true;
    cin.cpuY = 12.0f;
    cin.cpuStatus = 0x0E; // Fall
    cin.cpuCanAct = true;
    stepScenarioCpu(cin, cpuSt, cpuOut);
    CHECK((cpuOut.buttons & cpu::button::kGuard) == 0u);
}

TEST(scenario_presets, ledgetech_loaded_cpu_attacks_panel_b_and_calibration_across_45_fighters)
{
    StageGeometry bf = makeBattlefieldGeometry();
    main::Settings s;
    memset(&s, 0, sizeof(s));
    ScenarioState st;
    ScenarioStepInput in;
    ScenarioStepAction act;
    ScenarioHudPlate plate;

    // 1. Every playable P+ 3.2.1b ftKind (0x00..0x31) renders an honest "<LiveCPU> <Move>" Panel B
    //    value fitting cleanly inside the 24-byte row buffer with zero mismatched fighter names.
    static const u8 kUnusedKinds[] = {0x1C, 0x24, 0x28, 0x2A, 0x2B};
    for (int fk = 0; fk <= 0x31; fk++)
    {
        bool unused = false;
        for (int u = 0; u < 5; u++) if (fk == kUnusedKinds[u]) unused = true;
        if (unused) continue;
        const char* nm = scenarioShortFighterName(fk);
        REQUIRE(nm != NULL && nm[0] != '\0');
        CHECK(strcmp(nm, "CPU") != 0);
        CHECK(strlen(nm) <= 8u);
        for (u8 atk = 0; atk < kLtAtkRandom; atk++)
        {
            scenarioStateInit(st);
            ScenarioConfig cfg = makeCfg(kScenarioLedgetech);
            cfg.ledgetechAttack = atk;
            in = makeIdleInput(bf);
            in.cpuFtKind = fk;
            stepScenario(st, cfg, in, s, act);
            CHECK(act.warpCpu);
            CHECK_EQ(fk, static_cast<int>(st.liveCpuFtKind));
            CHECK(formatScenarioStatPlate(st, cfg, plate));
            CHECK(strncmp(plate.rows[1].value, nm, strlen(nm)) == 0);
            CHECK(strlen(plate.rows[1].value) <= 15u);
        }
    }

    // Spot-check exact honest labels across distinct fighters.
    scenarioStateInit(st);
    ScenarioConfig marthFsm = makeCfg(kScenarioLedgetech);
    marthFsm.ledgetechAttack = kLtAtkFsmash;
    in = makeIdleInput(bf);
    in.cpuFtKind = 0x11; // Marth
    stepScenario(st, marthFsm, in, s, act);
    CHECK(formatScenarioStatPlate(st, marthFsm, plate));
    CHECK(strcmp(plate.rows[1].value, "Marth F-Sm") == 0);
    // Live capsule calibration overrides Rep 2+ spawn inset unconditionally for ALL fighters (no preset gate!).
    in.ltCalibInset = 11.2f;
    st.pendingReset = true;
    stepScenario(st, marthFsm, in, s, act);
    CHECK_NEAR(bf.rightLedge.x - 11.2f, act.spawns.cpuX, 0.05f);

    // Falco D-Smash, DK Offstage D-Air, Puff Ledge-Drop B-Air.
    marthFsm.ledgetechAttack = kLtAtkDsmash;
    in.cpuFtKind = 0x13; // Falco
    in.ltCalibInset = 0.0f;
    st.pendingReset = true;
    stepScenario(st, marthFsm, in, s, act);
    CHECK(formatScenarioStatPlate(st, marthFsm, plate));
    CHECK(strcmp(plate.rows[1].value, "Falco D-Sm") == 0);

    marthFsm.ledgetechAttack = kLtAtkOffDair;
    in.cpuFtKind = 0x01; // Donkey Kong
    st.pendingReset = true;
    stepScenario(st, marthFsm, in, s, act);
    CHECK(formatScenarioStatPlate(st, marthFsm, plate));
    CHECK(strcmp(plate.rows[1].value, "DK D-Air") == 0);

    marthFsm.ledgetechAttack = kLtAtkLedgeBair;
    in.cpuFtKind = 0x25; // Jigglypuff
    st.pendingReset = true;
    stepScenario(st, marthFsm, in, s, act);
    CHECK(formatScenarioStatPlate(st, marthFsm, plate));
    CHECK(strcmp(plate.rows[1].value, "Puff B-Air") == 0);
}

TEST(scenario_presets, sdi_hardening_ballistic_solver_liveness_overflow_and_honest_grading)
{
    StageGeometry fd = makeFdGeometry();
    StageGeometry bf = makeBattlefieldGeometry();
    main::Settings s;
    memset(&s, 0, sizeof(s));
    ScenarioState st;
    ScenarioStepInput in;
    ScenarioStepAction act;
    ScenarioHudPlate plate;

    // 1. Rep 2+ stale-telemetry guard: finishing Rep 1 and warping MUST NEVER fake-grade
    //    on Frame 1 of Rep 2 across Fox U-Throw, Lucas U-Smash, Sonic U-Smash, and Fox Drill->Shine!
    static const struct { int ft; u8 slot; } kRts[4] = {
        {0x06, 0u}, {0x1A, 0u}, {0x2F, 0u}, {0x06, 1u}
    };
    for (int r = 0; r < 4; r++)
    {
        scenarioStateInit(st);
        ScenarioConfig cfg = makeCfg(kScenarioMultiHitSdi);
        cfg.sdiRoutine = kRts[r].slot;
        in = makeIdleInput(fd);
        in.cpuFtKind = kRts[r].ft;
        stepScenario(st, cfg, in, s, act); // initial warp
        // Simulate a complete hit + fail on Rep 1.
        in.cpuStatus = (kRts[r].ft == 0x06) ? game::kStatusAttackAir : game::kStatusAttackHi4;
        in.hmnStatus = 0x43;
        in.hmnDamageHitlag = true;
        in.hmnHitlag = 5;
        in.hmnHitstun = 14;
        in.hmnActionable = false;
        stepScenario(st, cfg, in, s, act);
        in.hmnHitlag = 0;
        in.hmnDamageHitlag = false;
        in.hmnHitstun = 0;
        in.hmnActionable = true;
        in.cpuStatus = game::kStatusWait;
        for (int f = 0; f < 30 && st.sdiPhase != kSdiGraded; f++)
        {
            stepScenario(st, cfg, in, s, act);
        }
        CHECK_EQ(static_cast<int>(kSdiGraded), static_cast<int>(st.sdiPhase));
        // Advance through grace until Rep 2 warp fires.
        for (int f = 0; f < 35 && !act.warpHmn; f++)
        {
            stepScenario(st, cfg, in, s, act);
        }
        CHECK(act.warpHmn);
        CHECK_EQ(2u, st.resetCount);
        // Step 15 neutral frames on Rep 2: MUST stay in kSdiWaitHit (zero Frame-1 fake grade!).
        in = makeIdleInput(fd);
        in.cpuFtKind = kRts[r].ft;
        for (int f = 0; f < 15; f++)
        {
            stepScenario(st, cfg, in, s, act);
            CHECK_EQ(static_cast<int>(kSdiWaitHit), static_cast<int>(st.sdiPhase));
        }
        // Frozen Panel B snapshot from Rep 1 still visible calmly across Rep 2 neutral!
        CHECK(formatScenarioStatPlate(st, cfg, plate));
        CHECK(strcmp(plate.rows[0].value, "Ready") != 0);
    }

    // 2. Fox U-Throw laser hits are completely ignored; LandingAttackAir after AttackAir counts;
    //    Low SDI (0 < inputs < minIn) formats honestly without lying "No SDI (0/N)".
    scenarioStateInit(st);
    ScenarioConfig foxCfg = makeCfg(kScenarioMultiHitSdi);
    foxCfg.sdiRoutine = 0u;
    foxCfg.leniency = 2u; // Strict: minIn = 2 on Fox U-Throw -> U-Air
    in = makeIdleInput(fd);
    in.cpuFtKind = 0x06;
    stepScenario(st, foxCfg, in, s, act);
    // U-Throw laser hit (cpuStatus == kStatusThrow) must NOT enter tracking or clear sdiNoContest.
    in.cpuStatus = game::kStatusThrow;
    in.hmnStatus = game::kStatusCaptureThrown;
    in.hmnDamageHitlag = true;
    in.hmnHitlag = 2;
    stepScenario(st, foxCfg, in, s, act);
    CHECK_EQ(static_cast<int>(kSdiWaitHit), static_cast<int>(st.sdiPhase));
    CHECK_EQ(0u, st.sdiHitCount);
    // Now U-Air Hit 1 lands on LandingAttackAir transition with prevCpuStatus == AttackAir + 1 SDI shift!
    in.cpuStatus = game::kStatusAttackAir;
    in.hmnDamageHitlag = false;
    in.hmnHitlag = 0;
    stepScenario(st, foxCfg, in, s, act);
    in.cpuStatus = game::kStatusLandingAttackAir;
    in.hmnStatus = 0x43;
    in.hmnDamageHitlag = true;
    in.hmnHitlag = 4;
    in.hmnHitstun = 12;
    in.hmnX = 0.0f;
    in.sdiSampleValid = 1u;
    in.sdiFlickX = 0u;
    in.sdiFlickY = 0u;
    stepScenario(st, foxCfg, in, s, act);
    CHECK_EQ(1u, static_cast<unsigned>(st.sdiUairHits));
    in.hmnHitlag = 3;
    in.hmnX = 3.5f;
    in.sdiFlickX = 254u;
    in.sdiFlickY = 254u;
    in.sdiFlickNoResetX = 0u;
    stepScenario(st, foxCfg, in, s, act);
    in.hmnHitlag = 0;
    in.hmnDamageHitlag = false;
    in.cpuStatus = game::kStatusWait;
    stepScenario(st, foxCfg, in, s, act);
    CHECK_EQ(static_cast<int>(kSdiOutLowSdi), static_cast<int>(st.sdiDispOutcome));
    CHECK(formatScenarioStatPlate(st, foxCfg, plate));
    CHECK(strcmp(plate.rows[0].value, "Low SDI") == 0);
    CHECK(strcmp(plate.rows[1].value, "1/3 (Need 2)") == 0);

    // 3. Multi-hit equal-hitlag + 6-hit non-overflow invariant: sdiTotalInputs <= sdiTotalPossible always!
    scenarioStateInit(st);
    ScenarioConfig drillCfg = makeCfg(kScenarioMultiHitSdi);
    drillCfg.sdiRoutine = 1u; // Fox Drill -> Shine
    in = makeIdleInput(fd);
    in.cpuFtKind = 0x06;
    stepScenario(st, drillCfg, in, s, act);
    in.cpuStatus = game::kStatusAttackAir;
    in.hmnStatus = 0x43;
    in.hmnDamageHitlag = true;
    in.hmnHitstun = 12;
    in.hmnX = 0.0f;
    in.hmnDamage = 35.0f;
    for (int hit = 0; hit < 6; hit++)
    {
        in.hmnDamage += 2.0f;
        in.hmnHitlag = 3; // Equal 3f hitlag every hit!
        in.hmnHitThisFrame = true;
        in.sdiSampleValid = 1u;
        in.sdiFlickX = 0u;
        in.sdiFlickY = 0u;
        stepScenario(st, drillCfg, in, s, act);
        in.hmnHitThisFrame = false;
        in.hmnHitlag = 2;
        in.hmnX += 3.0f;
        in.sdiFlickX = 254u;
        in.sdiFlickY = 254u;
        in.sdiFlickNoResetX = 0u;
        stepScenario(st, drillCfg, in, s, act);
    }
    CHECK_EQ(6u, st.sdiHitCount);
    CHECK(st.sdiTotalInputs <= st.sdiTotalPossible);
    for (u8 i = 0; i < st.sdiHitRecCount; i++)
    {
        CHECK(st.sdiHits[i].inputs <= st.sdiHits[i].possible);
    }

    // 4. Sonic U-Smash Hit-1 escape passes with 1 SDI even on Strict; eating Hit 2 grades Hit 2!
    scenarioStateInit(st);
    ScenarioConfig sonicCfg = makeCfg(kScenarioMultiHitSdi);
    sonicCfg.sdiRoutine = 0u;
    sonicCfg.leniency = 2u; // Strict
    in = makeIdleInput(fd);
    in.cpuFtKind = 0x2F; // Sonic
    stepScenario(st, sonicCfg, in, s, act);
    in.cpuStatus = game::kStatusAttackHi4;
    in.hmnStatus = 0x43;
    in.hmnDamageHitlag = true;
    in.hmnHitlag = 2; // 1 possible SDI frame on Hit 1
    in.hmnHitstun = 6;
    in.hmnX = 0.0f;
    stepScenario(st, sonicCfg, in, s, act);
    in.hmnHitlag = 1;
    in.hmnX = 3.0f;
    stepScenario(st, sonicCfg, in, s, act);
    in.hmnHitlag = 0;
    in.hmnDamageHitlag = false;
    in.cpuStatus = game::kStatusWait;
    in.hmnHitstun = 0;
    stepScenario(st, sonicCfg, in, s, act);
    CHECK_EQ(static_cast<int>(kSdiOutEscaped), static_cast<int>(st.sdiDispOutcome));
    CHECK(st.sdiDispEscaped);

    // 5. Knockdown (DownWait) ends Peach D-Smash immediately instead of hanging 300f;
    //    universal stall cap grades CPU Whiffed within kSdiStallCapFrames.
    scenarioStateInit(st);
    ScenarioConfig peachCfg = makeCfg(kScenarioMultiHitSdi);
    peachCfg.sdiRoutine = 0u;
    in = makeIdleInput(fd);
    in.cpuFtKind = 0x0C; // Peach D-Smash
    stepScenario(st, peachCfg, in, s, act);
    in.cpuStatus = game::kStatusAttackLw4;
    in.hmnStatus = 0x43;
    in.hmnDamageHitlag = true;
    in.hmnHitlag = 4;
    in.hmnHitstun = 10;
    in.hmnActionable = false;
    stepScenario(st, peachCfg, in, s, act);
    in.hmnHitlag = 0;
    in.hmnDamageHitlag = false;
    in.hmnHitstun = 0;
    in.hmnStatus = game::kStatusDownWait;
    in.hmnActionable = false; // DownWait has canAct == false!
    stepScenario(st, peachCfg, in, s, act);
    CHECK_EQ(static_cast<int>(kSdiGraded), static_cast<int>(st.sdiPhase));

    scenarioStateInit(st);
    ScenarioConfig univCfg = makeCfg(kScenarioMultiHitSdi);
    in = makeIdleInput(fd);
    in.cpuFtKind = 0x11; // Marth universal
    stepScenario(st, univCfg, in, s, act);
    for (int f = 0; f < 145 && st.sdiPhase != kSdiWhiffed; f++)
    {
        stepScenario(st, univCfg, in, s, act);
    }
    CHECK_EQ(static_cast<int>(kSdiWhiffed), static_cast<int>(st.sdiPhase));
    CHECK(formatScenarioStatPlate(st, univCfg, plate));
    CHECK(strcmp(plate.rows[0].value, "CPU Whiffed") == 0);
    CHECK(strcmp(plate.rows[1].value, "--") == 0);

    // 6. Fox U-Throw -> U-Air ballistic solver across Diddy, Bowser, Fox, Marth, Jigglypuff
    //    (Neutral DI + Full Horizontal DI) and Phase 1 idleGateActive immunity!
    {
        ScenarioCpuState cs;
        ScenarioCpuInput ci;
        ScenarioCpuOutput co;
        // Phase 1 must throw crisply even when idleGateActive == true (P1 holding Throw DI).
        scenarioCpuStateReset(cs);
        memset(&ci, 0, sizeof(ci));
        ci.preset = kScenarioMultiHitSdi;
        ci.sdiRoutineId = kSdiRtFoxUthrow;
        ci.cpuFtKind = 0x06;
        ci.cpuStatus = game::kStatusCatchWait;
        ci.hmnStatus = game::kStatusCaptureWait;
        ci.idleGateActive = true;
        ci.leniency = 1u;
        cs.phase = 1;
        bool threw = false;
        for (int f = 0; f < 22; f++)
        {
            ci.rng = static_cast<u32>(f * 13);
            stepScenarioCpu(ci, cs, co);
            if (co.stickY > 0.5f) { threw = true; break; }
        }
        CHECK(threw);

        // Full DI Dash Underneath: Phase 3 MUST dash on ground instead of jumping early on hmnY > 24!
        scenarioCpuStateReset(cs);
        cs.phase = 3;
        memset(&ci, 0, sizeof(ci));
        ci.preset = kScenarioMultiHitSdi;
        ci.sdiRoutineId = kSdiRtFoxUthrow;
        ci.cpuFtKind = 0x06;
        ci.cpuCanAct = true;
        ci.cpuX = 0.0f;
        ci.cpuY = 0.0f;
        ci.hmnX = 18.0f;
        ci.hmnY = 38.0f;
        ci.hmnVx = 0.8f;
        ci.hmnVy = -0.5f;
        ci.hmnGrav = 0.12f; // Diddy
        ci.hmnMaxFall = 2.0f;
        ci.floorLeftX = -68.0f;
        ci.floorRightX = 68.0f;
        ci.floorY = 0.0f;
        ci.floorValid = true;
        stepScenarioCpu(ci, cs, co);
        CHECK_EQ(3u, static_cast<unsigned>(cs.phase)); // stayed grounded dashing!
        CHECK(co.stickX > 0.9f);
        CHECK_EQ(0u, co.buttons & cpu::button::kJump);

        // Ballistic swing check on Diddy (45% falling) & Bowser (45% falling): fires C-Stick Up on frame 1 of Full Hop!
        static const struct { float hy, hvy, grav, mf; } kTargets[2] = {
            {38.0f, -0.5f, 0.12f, 2.0f}, // Diddy
            {36.0f, -0.5f, 0.13f, 2.0f}  // Bowser
        };
        for (int ti = 0; ti < 2; ti++)
        {
            scenarioCpuStateReset(cs);
            cs.phase = 4;
            cs.timer = 3;
            memset(&ci, 0, sizeof(ci));
            ci.preset = kScenarioMultiHitSdi;
            ci.sdiRoutineId = kSdiRtFoxUthrow;
            ci.cpuFtKind = 0x06;
            ci.cpuAir = true;
            ci.cpuX = 0.0f;
            ci.cpuY = 1.0f;
            ci.cpuVy = 3.91f;
            ci.hmnX = 0.0f;
            ci.hmnY = kTargets[ti].hy;
            ci.hmnVy = kTargets[ti].hvy;
            ci.hmnGrav = kTargets[ti].grav;
            ci.hmnMaxFall = kTargets[ti].mf;
            ci.hmnHitstun = 16;
            ci.floorValid = true;
            ci.floorY = 0.0f;
            stepScenarioCpu(ci, cs, co);
            CHECK_EQ(5u, static_cast<unsigned>(cs.phase));
            CHECK((co.buttons & cpu::button::kCStick) != 0u);
            CHECK(co.stickY > 0.5f);
        }

        // Platform-aware sdiFloorY forces Full Hop (never Short Hop) when victim is falling onto a side platform.
        scenarioCpuStateReset(cs);
        cs.phase = 3;
        memset(&ci, 0, sizeof(ci));
        ci.preset = kScenarioMultiHitSdi;
        ci.sdiRoutineId = kSdiRtFoxUthrow;
        ci.cpuFtKind = 0x06;
        ci.cpuCanAct = true;
        ci.cpuX = -22.0f;
        ci.cpuY = 0.0f;
        ci.hmnX = -29.0f;
        ci.hmnY = 26.0f;
        ci.hmnVx = -0.3f;
        ci.hmnVy = -1.2f;
        ci.hmnGrav = 0.12f;
        ci.hmnMaxFall = 2.0f;
        ci.floorValid = true;
        ci.floorY = 0.0f;
        ci.sdiFloorY = 27.2f; // Battlefield side platform
        stepScenarioCpu(ci, cs, co);
        CHECK_EQ(4u, static_cast<unsigned>(cs.phase));
        // On jumpsquat frame 1 (!cpuAir), Full Hop holds kJump while Short Hop releases kJump.
        stepScenarioCpu(ci, cs, co);
        CHECK((co.buttons & cpu::button::kJump) != 0u);

        // Double Jump requires rising edge ((lastButtons & kJump) == 0) so held Full Hop never burns DJ flag.
        scenarioCpuStateReset(cs);
        cs.phase = 4;
        cs.timer = 5;
        memset(&ci, 0, sizeof(ci));
        ci.preset = kScenarioMultiHitSdi;
        ci.sdiRoutineId = kSdiRtFoxUthrow;
        ci.cpuFtKind = 0x06;
        ci.cpuAir = true;
        ci.cpuX = 0.0f;
        ci.cpuY = 10.0f;
        ci.cpuVy = 2.5f;
        ci.hmnX = 0.0f;
        ci.hmnY = 62.0f;
        ci.hmnVy = 0.0f;
        ci.hmnGrav = 0.06f;
        ci.hmnMaxFall = 1.4f;
        ci.hmnHitstun = 12;
        ci.floorValid = true;
        ci.floorY = 0.0f;
        ci.lastButtons = cpu::button::kJump; // still held from Full Hop!
        stepScenarioCpu(ci, cs, co);
        CHECK_EQ(0u, co.buttons & cpu::button::kJump);
        ci.lastButtons = 0u; // released -> clean rising-edge Double Jump fires!
        stepScenarioCpu(ci, cs, co);
        CHECK((co.buttons & cpu::button::kJump) != 0u);

        // Offstage airborne CPU hands control back to extraPPlusRecovery (out.active == false).
        scenarioCpuStateReset(cs);
        memset(&ci, 0, sizeof(ci));
        ci.preset = kScenarioMultiHitSdi;
        ci.sdiRoutineId = kSdiRtNessPkFire;
        ci.cpuAir = true;
        ci.cpuX = 80.0f;
        ci.floorLeftX = -68.0f;
        ci.floorRightX = 68.0f;
        ci.floorValid = true;
        stepScenarioCpu(ci, cs, co);
        CHECK(!co.active);
    }

    // 7. Manual D-Pad Left reset preserves scenarioStreak via wasManualReset.
    scenarioStateInit(st);
    st.activePreset = kScenarioMultiHitSdi;
    st.scenarioStreak = 4u;
    st.scenarioBest = 4u;
    st.scenarioRepArmed = true;
    st.scenarioRepCleared = false;
    st.resetCount = 2u;
    scenarioSyncStreakAfterStep(st, kScenarioMultiHitSdi, 0u, 1u, 0u, 4u, 0u, true);
    CHECK_EQ(4u, static_cast<unsigned>(st.scenarioStreak));

    // 8. Random Spacing preserves SDI half-span and avoids low overhead platforms on Battlefield-like stages.
    {
        u32 rng = 0xCAFEBABEu;
        ScenarioConfig sc = makeCfg(kScenarioMultiHitSdi);
        sc.sdiRoutine = 0u;
        sc.variance = kScenarioVarHigh;
        ScenarioSpawns sp0, sp1;
        ScenarioConfig sc0 = sc;
        sc0.variance = kScenarioVarOff;
        computeScenarioSpawnsEx(sc0, 0x06, rng, bf, sp0);
        float baseDist = fabsf(sp0.cpuX - sp0.hmnX);
        for (int k = 0; k < 20; k++)
        {
            computeScenarioSpawnsEx(sc, 0x06, rng, bf, sp1);
            CHECK(fabsf(fabsf(sp1.cpuX - sp1.hmnX) - baseDist) < 0.05f);
        }
    }

    // 9. User-edited P1 Damage is preserved across Difficulty changes and restored cleanly on routine switch.
    {
        main::Settings s2;
        memset(&s2, 0, sizeof(s2));
        scenarioStateInit(st);
        ScenarioConfig cfg = makeCfg(kScenarioMultiHitSdi);
        cfg.sdiRoutine = 0u;
        cfg.leniency = 1u;
        in = makeIdleInput(fd);
        in.cpuFtKind = 0x06;
        stepScenario(st, cfg, in, s2, act);
        CHECK_EQ(45u, static_cast<u32>(s2.general.playerPercent));
        s2.general.playerPercent = 80u; // user edits P1 Damage on Tab 0
        cfg.leniency = 2u; // Strict
        stepScenario(st, cfg, in, s2, act);
        CHECK_EQ(80u, static_cast<u32>(s2.general.playerPercent)); // preserved!
        cfg.sdiRoutine = 1u; // switch routine -> loads new routine's recommended %
        stepScenario(st, cfg, in, s2, act);
        CHECK_EQ(35u, static_cast<u32>(s2.general.playerPercent));
    }
}

TEST(scenario_presets, techchase_consecutive_chains_with_residual_hitstun_and_jab_reset_guard)
{
    StageGeometry bf = makeBattlefieldGeometry();
    main::Settings s;
    memset(&s, 0, sizeof(s));
    ScenarioState st;
    ScenarioStepAction act;

    // 1. Drop setup: 3 consecutive chained techchases WITHOUT resetting (Passive -> Capture ->
    //    CaptureThrown -> DamageFly -> PassiveFb with residual Brawl LA-Int[0x38] hitstun > 0 ->
    //    DamageFly -> Down with residual hitstun > 0 -> Capture) must tick techStreak & techBest
    //    1 -> 2 -> 3 live and flag PB improvement on each cover.
    scenarioStateInit(st);
    ScenarioConfig tc = makeCfg(kScenarioTechchase);
    tc.autoReset = 1;
    ScenarioStepInput in = makeIdleInput(bf);
    in.cpuTechDist = 4;
    stepScenario(st, tc, in, s, act); // initial warp (resetCount == 1)
    CHECK_EQ(1u, st.resetCount);

    // Tech #1: drop lands in Passive (0x60), grabbed on frame 15.
    in.cpuAir = false;
    in.cpuStatus = game::kStatusPassive;
    in.cpuHitstun = 0;
    for (int f = 0; f < 15; f++) stepScenario(st, tc, in, s, act);
    CHECK_EQ(static_cast<int>(kTcTechWindow), static_cast<int>(st.tcPhase));

    u16 prevBest = st.techBest;
    in.cpuStatus = game::kStatusCapturePulled;
    stepScenario(st, tc, in, s, act);
    CHECK_EQ(static_cast<int>(kTcCovered), static_cast<int>(st.tcPhase));
    CHECK_EQ(1u, static_cast<unsigned>(st.techStreak));
    CHECK_EQ(1u, static_cast<unsigned>(st.techBest));
    CHECK(scenarioSyncStreakAfterStep(st, kScenarioTechchase, st.completionCount, st.resetCount, prevBest,
                                      st.scenarioBest));

    // Chain into Tech #2 WITHOUT resetting: CaptureWait -> CaptureThrown -> DamageFly -> PassiveFb
    // with Brawl's un-cleared LA-Int[0x38] residual hitstun (25) still set!
    in.cpuStatus = game::kStatusCaptureWait;
    for (int f = 0; f < 8; f++) stepScenario(st, tc, in, s, act);
    in.cpuStatus = game::kStatusCaptureThrown;
    for (int f = 0; f < 4; f++) stepScenario(st, tc, in, s, act);
    in.cpuStatus = game::kStatusDamageFly;
    in.cpuAir = true;
    in.cpuHitstun = 32;
    for (int f = 0; f < 7; f++) stepScenario(st, tc, in, s, act);

    in.cpuAir = false;
    in.cpuStatus = game::kStatusPassiveFb;
    in.cpuHitstun = 25; // residual LA-Int[0x38] left by Brawl!
    for (int f = 0; f < 18; f++) stepScenario(st, tc, in, s, act);
    CHECK_EQ(static_cast<int>(kTcTechWindow), static_cast<int>(st.tcPhase));
    CHECK_EQ(1u, st.resetCount); // still zero resets!

    prevBest = st.techBest;
    in.cpuStatus = game::kStatusDamageFly;
    in.cpuAir = true;
    in.cpuHitlag = 5;
    in.cpuHitstun = 28;
    stepScenario(st, tc, in, s, act);
    CHECK_EQ(static_cast<int>(kTcCovered), static_cast<int>(st.tcPhase));
    CHECK_EQ(2u, static_cast<unsigned>(st.techStreak));
    CHECK_EQ(2u, static_cast<unsigned>(st.techBest));
    CHECK_EQ(14, static_cast<int>(st.techReactionFrames)); // 18 - 4
    CHECK(scenarioSyncStreakAfterStep(st, kScenarioTechchase, st.completionCount, st.resetCount, prevBest,
                                      st.scenarioBest));

    // Chain into Tech #3 WITHOUT resetting: DamageFly -> missed tech Down (0x4A -> 0x4D) with
    // residual hitstun (18) -> CapturePulled -> streak/best ticks to 3!
    in.cpuHitlag = 0;
    for (int f = 0; f < 6; f++) stepScenario(st, tc, in, s, act);
    in.cpuAir = false;
    in.cpuStatus = game::kStatusDown;
    in.cpuHitstun = 18; // residual LA-Int[0x38]!
    for (int f = 0; f < 6; f++) stepScenario(st, tc, in, s, act);
    in.cpuStatus = game::kStatusDownWait;
    for (int f = 0; f < 8; f++) stepScenario(st, tc, in, s, act);
    CHECK_EQ(static_cast<int>(kTcTechWindow), static_cast<int>(st.tcPhase));

    prevBest = st.techBest;
    in.cpuStatus = game::kStatusCapturePulled;
    in.cpuHitstun = 0;
    stepScenario(st, tc, in, s, act);
    CHECK_EQ(static_cast<int>(kTcCovered), static_cast<int>(st.tcPhase));
    CHECK_EQ(3u, static_cast<unsigned>(st.techStreak));
    CHECK_EQ(3u, static_cast<unsigned>(st.techBest));
    CHECK_EQ(1u, st.resetCount); // all 3 consecutive covers counted with zero resets!
    CHECK(scenarioSyncStreakAfterStep(st, kScenarioTechchase, st.completionCount, st.resetCount, prevBest,
                                      st.scenarioBest));

    // 2. Jab-reset guard: DownWait -> DownDamage (0x54, counts cover #1) -> forced DownStand (0x51)
    //    must NOT re-enter kTcTechWindow and double-count on follow-up punish!
    scenarioStateInit(st);
    in = makeIdleInput(bf);
    stepScenario(st, tc, in, s, act);
    in.cpuStatus = game::kStatusDownWait;
    for (int f = 0; f < 10; f++) stepScenario(st, tc, in, s, act);
    in.cpuStatus = game::kStatusDownDamage; // jab reset
    in.cpuHitstun = 12;
    stepScenario(st, tc, in, s, act);
    CHECK_EQ(1u, static_cast<unsigned>(st.techStreak));
    CHECK_EQ(static_cast<int>(kTcCovered), static_cast<int>(st.tcPhase));

    in.cpuStatus = game::kStatusDownStand; // forced standup after jab reset
    in.cpuHitstun = 8; // residual hitstun
    for (int f = 0; f < 10; f++) stepScenario(st, tc, in, s, act);
    CHECK_EQ(static_cast<int>(kTcCovered), static_cast<int>(st.tcPhase));
    in.cpuStatus = game::kStatusDamageFly; // follow-up F-Smash out of jab-reset standup
    in.cpuAir = true;
    in.cpuHitstun = 30;
    stepScenario(st, tc, in, s, act);
    CHECK_EQ(1u, static_cast<unsigned>(st.techStreak)); // still 1 (not double-counted!)

    // After the F-Smash knockdown lands into Passive (0x60), Tech #2 DOES count cleanly.
    in.cpuAir = false;
    in.cpuStatus = game::kStatusPassive;
    in.cpuHitstun = 20;
    for (int f = 0; f < 12; f++) stepScenario(st, tc, in, s, act);
    CHECK_EQ(static_cast<int>(kTcTechWindow), static_cast<int>(st.tcPhase));
    in.cpuStatus = game::kStatusCapturePulled;
    stepScenario(st, tc, in, s, act);
    CHECK_EQ(2u, static_cast<unsigned>(st.techStreak));

    // 3. Escape with residual LA-Int[0x38] hitstun still grades grounded settlement and resets streak.
    in.cpuStatus = game::kStatusDamageFly;
    in.cpuAir = true;
    in.cpuHitstun = 25;
    for (int f = 0; f < 5; f++) stepScenario(st, tc, in, s, act);
    in.cpuAir = false;
    in.cpuStatus = game::kStatusPassiveFb;
    in.cpuHitstun = 15;
    for (int f = 0; f < 12; f++) stepScenario(st, tc, in, s, act);
    in.cpuStatus = game::kStatusWait; // actionable with residual hitstun still in LA-Int[0x38]
    in.cpuActionable = true;
    in.cpuHitstun = 15;
    stepScenario(st, tc, in, s, act);
    CHECK(act.techFlashCpu);
    for (int f = 0; f < 45 && !act.warpCpu; f++) stepScenario(st, tc, in, s, act);
    CHECK(act.warpCpu);
    CHECK_EQ(0u, static_cast<unsigned>(st.techStreak));
    CHECK_EQ(2u, static_cast<unsigned>(st.techBest));
}

TEST(scenario_presets, edgeguard_offense_tdi_defaults_survival_and_preserves_user_edits)
{
    ScenarioState st;
    scenarioStateInit(st);
    main::Settings s;
    memset(&s, 0, sizeof(s));
    s.cpu.options.tdi = cpu::kTdiNone; // General Lab baseline before entering Edgeguard

    // 1. Entering Edgeguard Offense initializes CPU DI to Survival.
    ScenarioConfig eg = makeCfg(kScenarioEdgeguard);
    eg.edgeguardRole = kEgRoleOffense;
    CHECK(applyScenarioConfig(st, eg, s));
    CHECK_EQ(static_cast<int>(cpu::kTdiSurvival), static_cast<int>(s.cpu.options.tdi));

    // 2. Player picks a custom DI (e.g. Random / Outwards / Custom) and tweaks
    //    Recovery Mixup, Auto-Reset, Launch Strength, Setup, Side, and Reset On:
    //    their chosen CPU DI must NOT be clobbered back to Survival.
    s.cpu.options.tdi = cpu::kTdiRandom;
    eg.edgeguardMixup = main::kRecMixupLow;
    CHECK(applyScenarioConfig(st, eg, s));
    CHECK_EQ(static_cast<int>(cpu::kTdiRandom), static_cast<int>(s.cpu.options.tdi));

    s.cpu.options.tdi = cpu::kTdiOutwards;
    eg.autoReset = 0u;
    CHECK(applyScenarioConfig(st, eg, s));
    CHECK_EQ(static_cast<int>(cpu::kTdiOutwards), static_cast<int>(s.cpu.options.tdi));

    s.cpu.options.tdi = cpu::kTdiCustom;
    eg.edgeguardSetup = kEgSetupSpawn;
    eg.edgeguardDist = kEgDistDeep;
    eg.edgeguardReset = kEgResetLedgeGrab;
    CHECK(applyScenarioConfig(st, eg, s));
    CHECK_EQ(static_cast<int>(cpu::kTdiCustom), static_cast<int>(s.cpu.options.tdi));

    // 3. Pause return (reapplyActiveScenarioOverrides) also preserves user-chosen Edgeguard DI.
    tm::extra::reapplyActiveScenarioOverrides(st, eg, s);
    CHECK_EQ(static_cast<int>(cpu::kTdiCustom), static_cast<int>(s.cpu.options.tdi));

    // 4. Saved SD projection never leaks Edgeguard DI into General Lab settings.
    main::Settings saved = s;
    projectScenarioSavedView(st, saved);
    CHECK_EQ(static_cast<int>(cpu::kTdiNone), static_cast<int>(saved.cpu.options.tdi));

    // 5. Switching Role Offense -> Defense -> Offense resets Offense DI cleanly to Survival.
    eg.edgeguardRole = kEgRoleDefense;
    CHECK(applyScenarioConfig(st, eg, s));
    CHECK_EQ(static_cast<int>(cpu::kTdiNone), static_cast<int>(s.cpu.options.tdi));
    eg.edgeguardRole = kEgRoleOffense;
    CHECK(applyScenarioConfig(st, eg, s));
    CHECK_EQ(static_cast<int>(cpu::kTdiSurvival), static_cast<int>(s.cpu.options.tdi));

    // 6. Leaving Edgeguard restores General Lab's original DI cleanly.
    s.cpu.options.tdi = cpu::kTdiCombo;
    CHECK(applyScenarioConfig(st, makeCfg(kScenarioOff), s));
    CHECK_EQ(static_cast<int>(cpu::kTdiNone), static_cast<int>(s.cpu.options.tdi));
}
