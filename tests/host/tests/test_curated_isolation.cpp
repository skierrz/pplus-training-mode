// Pure host tests for curated-mode bidirectional settings isolation
// (src/extra/curated_isolation_core.h and src/extra/curated_isolation.cpp).
#include <string.h>

#include "extra/curated_isolation.cpp"
#include "extra/curated_menu.h"
#include "extra/scenario_presets_core.h"
#include "host/card.h"
#include "host/fakes.h"
#include "host/fixtures.h"
#include "host/test.h"
#include "main/display/display.h"
#include "main/extra.h"
#include "main/game/overlays.h"
#include "main/settings.h"
#include "main/storage/format.h"
#include "main/storage/settings_file.h"
#include "main/storage/storage.h"

using namespace tm;
using namespace host::fix;

namespace {
    void populateDirtyHomeLab(main::Settings& s)
    {
        main::loadSettings(host::fakes::block());
        main::resetSettings();
        s = main::settings();

        // Tier-3 General Lab gameplay/physics/CPU/RNG/stage/mechanics overrides.
        s.general.playerPercent = 123;
        s.general.lockPlayerPercent = 1;
        s.general.frameAdvance = 1;
        s.general.gameSpeed = 3; // 1/2x
        s.general.cameraMode = 2; // Fixed
        s.general.moveStaling = 0; // Off
        s.general.playerInfiniteShields = 2;
        s.cpu.percent = 87;
        s.cpu.lockPercent = 1;
        s.cpu.options.control = 1; // Lab
        s.cpu.options.adaptiveMode = 2;
        s.cpu.options.infiniteShields = 2;
        s.cpu.options.techTrackerOsd = 1; // OSD bit: must survive!
        s.techInvis.mode = main::kTechInvisAll;
        s.techInvis.preTechDrift = main::kPreTechDriftIn;
        s.comboTrainer.enabled = 1;
        s.comboTrainer.recoveryTrainer = 1;
        s.recording.randomPercent[0] = 35;
        s.recording.hmnMode = 2;
        s.recording.cpuMode = 1;
        s.characterRng.peachTurnip = main::kTurnipStitchFace;
        s.characterRng.luigiMisfire = 1;
        s.fighterMechanics.peachFloat = 1;
        s.fighterMechanics.robAirBoosts = 1;
        s.fighterMechanics.olimarColorMatAndMode = (main::kOlimarDpadPresets << 10);
        s.fighterKits.bowserFireball = main::kBowserFireAlwaysReady;
        s.fighterKits.icNanaState = main::kIcNanaSoloPopo;
        s.fighterKits.startHoldingItem = 1;
        s.stageOptions.hazards = 2;
        s.stageOptions.platformMode = 1;
        s.stageOptions.fodLeft = 4;
        s.stageOptions.wolfFlashGuide = 1; // Visual guide: must survive!

        // Tier-2 Home Lab visual selections.
        s.display.inputViewer = display::kWhoBoth;
        s.display.hitboxes = display::kWhoBoth;
        s.display.models = display::kWhoBoth;
        s.general.frameMeter = main::kFrameMeterOn;

        // Tier-1 Global Personal Prefs.
        s.osd.menuAccent = main::kMenuAccentViolet;
        s.osd.colorblindMode = main::kColorblindDeuteran;
        s.osd.position = 2;
        s.controls.menuStyle = main::kMenuStyleTabs;
        s.inputViewerOpts.labels = 1;
        s.drillOsds.slots[16].addedMask = 0x3u;
    }
}

TEST(curated_isolation, enter_neutralizes_lab_cheats_and_exit_restores_home_lab)
{
    main::Settings live;
    populateDirtyHomeLab(live);
    main::Settings originalHome = live;

    extra::CuratedIsolationState iso;
    extra::curatedIsolationReset(iso);
    extra::curatedIsolationEnter(iso, live, extra::kCuratedAllowNone);

    // All Tier-3 Lab cheats neutralized cleanly.
    CHECK_EQ(1, static_cast<int>(iso.active));
    CHECK_EQ(0, static_cast<int>(live.general.playerPercent));
    CHECK_EQ(0, static_cast<int>(live.general.lockPlayerPercent));
    CHECK_EQ(0, static_cast<int>(live.general.frameAdvance));
    CHECK_EQ(0, static_cast<int>(live.general.gameSpeed));
    CHECK_EQ(0, static_cast<int>(live.general.cameraMode));
    CHECK_EQ(1, static_cast<int>(live.general.moveStaling));
    CHECK_EQ(0, static_cast<int>(live.general.playerInfiniteShields));
    CHECK_EQ(0, static_cast<int>(live.cpu.percent));
    CHECK_EQ(0, static_cast<int>(live.cpu.options.control));
    CHECK_EQ(0, static_cast<int>(live.cpu.options.adaptiveMode));
    CHECK_EQ(1, static_cast<int>(live.cpu.options.techTrackerOsd));
    CHECK_EQ(0, static_cast<int>(live.techInvis.mode));
    CHECK_EQ(0, static_cast<int>(live.techInvis.preTechDrift));
    CHECK_EQ(0, static_cast<int>(live.comboTrainer.enabled));
    CHECK_EQ(0, static_cast<int>(live.comboTrainer.recoveryTrainer));
    CHECK_EQ(0, static_cast<int>(live.recording.randomPercent[0]));
    CHECK_EQ(0, static_cast<int>(live.recording.hmnMode));
    CHECK_EQ(0, static_cast<int>(live.characterRng.peachTurnip));
    CHECK_EQ(0, static_cast<int>(live.fighterMechanics.peachFloat));
    CHECK_EQ(0, static_cast<int>(live.fighterMechanics.robAirBoosts));
    CHECK_EQ(0, static_cast<int>(live.fighterMechanics.olimarColorMatAndMode));
    CHECK_EQ(main::kOlimarPullPoolAll, static_cast<int>(live.fighterMechanics.olimarPullAndWhistle));
    CHECK_EQ(0, static_cast<int>(live.fighterKits.bowserFireball));
    CHECK_EQ(0, static_cast<int>(live.fighterKits.icNanaState));
    CHECK_EQ(0, static_cast<int>(live.fighterKits.startHoldingItem));
    CHECK_EQ(0, static_cast<int>(live.stageOptions.hazards));
    CHECK_EQ(0, static_cast<int>(live.stageOptions.platformMode));
    CHECK_EQ(1, static_cast<int>(live.stageOptions.wolfFlashGuide));

    // Tier-1 Global Prefs untouched on entry.
    CHECK_EQ(main::kMenuAccentViolet, static_cast<int>(live.osd.menuAccent));
    CHECK_EQ(main::kColorblindDeuteran, static_cast<int>(live.osd.colorblindMode));
    CHECK_EQ(main::kMenuStyleTabs, static_cast<int>(live.controls.menuStyle));
    CHECK_EQ(1, static_cast<int>(live.inputViewerOpts.labels));

    // Exit restores Home Lab bit-for-bit.
    extra::curatedIsolationExit(iso, live);
    CHECK_EQ(0, static_cast<int>(iso.active));
    CHECK_EQ(0, memcmp(&originalHome, &live, sizeof(live)));
}

TEST(curated_isolation, sd_projection_blocks_mode_clobber_but_persists_global_prefs)
{
    main::Settings live;
    populateDirtyHomeLab(live);
    main::Settings originalHome = live;

    extra::CuratedIsolationState iso;
    extra::curatedIsolationReset(iso);
    extra::curatedIsolationEnter(iso, live, extra::kCuratedAllowStageOptions | extra::kCuratedAllowGameSpeed);

    // Permitted flags stay live on entry.
    CHECK_EQ(2, static_cast<int>(live.stageOptions.hazards));
    CHECK_EQ(3, static_cast<int>(live.general.gameSpeed));

    // Player edits mode-local / visual toggles inside the curated mode.
    live.display.inputViewer = display::kWhoHuman; // Was kWhoBoth in Home Lab
    live.display.hitboxes = display::kWhoNone;     // Was kWhoBoth in Home Lab
    live.display.models = display::kWhoCpu;        // Toggled P1 model off in solo mode
    live.general.frameMeter = main::kFrameMeterOff;
    live.stageOptions.hazards = 1;
    live.general.gameSpeed = 4;

    // Player also edits Tier-1 Global Personal Prefs inside the curated mode.
    live.osd.menuAccent = main::kMenuAccentCrimson;
    live.osd.colorblindMode = main::kColorblindProtan;
    live.controls.menuStyle = main::kMenuStyleRail;
    live.inputViewerOpts.labels = 0;
    live.drillOsds.slots[16].addedMask = 0x7u;

    // SD save projection MUST keep Home Lab's displays/gameplay/stage intact
    // while persisting ONLY the Tier-1 Global Pref changes.
    main::Settings projected = live;
    extra::curatedIsolationProjectSavedView(iso, projected);
    CHECK_EQ(display::kWhoBoth, static_cast<int>(projected.display.inputViewer));
    CHECK_EQ(display::kWhoBoth, static_cast<int>(projected.display.hitboxes));
    CHECK_EQ(display::kWhoBoth, static_cast<int>(projected.display.models));
    CHECK_EQ(main::kFrameMeterOn, static_cast<int>(projected.general.frameMeter));
    CHECK_EQ(2, static_cast<int>(projected.stageOptions.hazards));
    CHECK_EQ(3, static_cast<int>(projected.general.gameSpeed));
    CHECK_EQ(1, static_cast<int>(projected.fighterMechanics.peachFloat));
    CHECK_EQ(main::kMenuAccentCrimson, static_cast<int>(projected.osd.menuAccent));
    CHECK_EQ(main::kColorblindProtan, static_cast<int>(projected.osd.colorblindMode));
    CHECK_EQ(main::kMenuStyleRail, static_cast<int>(projected.controls.menuStyle));
    CHECK_EQ(0, static_cast<int>(projected.inputViewerOpts.labels));
    CHECK_EQ(0x7u, projected.drillOsds.slots[16].addedMask);

    // Dynamic allow-flag tightening (e.g., BTT switching Infinite -> Timed) immediately neutralizes speed/FA.
    extra::curatedIsolationUpdateAllow(iso, live, extra::kCuratedAllowStageOptions);
    CHECK_EQ(0, static_cast<int>(live.general.gameSpeed));
    CHECK_EQ(0, static_cast<int>(live.general.frameAdvance));

    // Exiting restores Home Lab gameplay/visuals while retaining the Tier-1 Global Prefs edited in-mode.
    extra::curatedIsolationExit(iso, live);
    CHECK_EQ(display::kWhoBoth, static_cast<int>(live.display.inputViewer));
    CHECK_EQ(originalHome.general.playerPercent, live.general.playerPercent);
    CHECK_EQ(originalHome.fighterMechanics.peachFloat, live.fighterMechanics.peachFloat);
    CHECK_EQ(main::kMenuAccentCrimson, static_cast<int>(live.osd.menuAccent));
    CHECK_EQ(main::kColorblindProtan, static_cast<int>(live.osd.colorblindMode));
    CHECK_EQ(main::kMenuStyleRail, static_cast<int>(live.controls.menuStyle));
    CHECK_EQ(0x7u, live.drillOsds.slots[16].addedMask);
}

namespace {
    static extra::ScenarioState* s_layeredScenario = NULL;

    static void combinedSavedViewHook(main::Settings& out)
    {
        if (s_layeredScenario != NULL)
        {
            extra::projectScenarioSavedView(*s_layeredScenario, out);
        }
        extra::curatedIsolationSavedView(out);
    }
}

TEST(curated_isolation, runtime_bridge_sd_round_trip_blocks_clobber_and_persists_global_prefs)
{
    host::card::reset();
    bootStorage();

    main::ExtraHooks hooks;
    main::initExtraHooks(hooks);
    hooks.scenarioSavedView = combinedSavedViewHook;
    s_layeredScenario = NULL;
    CHECK(main::setExtraHooks(&hooks));
    extra::curatedIsolationAttach();
    CHECK(!extra::curatedIsolationIsActive());

    // Populate persisted Home Lab settings and save baseline to settings-a.bin.
    main::Settings& live = main::settings();
    populateDirtyHomeLab(live);
    storage::settingsMenuClosed();
    pumpStorage(6);

    REQUIRE(host::card::has("settings-a.bin"));
    CHECK(!host::card::has("settings-b.bin"));
    u32 baselineSeq = reinterpret_cast<storage::FileHeader*>(host::card::data("settings-a.bin"))->sequence;

    // Enter isolated curated mode with stage + speed allowed.
    CHECK(extra::curatedIsolationEnterRuntime(extra::kCuratedAllowStageOptions | extra::kCuratedAllowGameSpeed));
    CHECK(extra::curatedIsolationIsActive());
    CHECK_EQ(1, static_cast<int>(live.general.moveStaling));
    CHECK_EQ(0, static_cast<int>(live.fighterMechanics.peachFloat));
    CHECK_EQ(0, static_cast<int>(live.techInvis.mode));
    CHECK_EQ(2, static_cast<int>(live.stageOptions.hazards));
    CHECK_EQ(3, static_cast<int>(live.general.gameSpeed));

    // Mutate mode-local visuals and allowed stage/speed options; closing menu must NOT write to SD.
    live.display.inputViewer = display::kWhoHuman;
    live.display.hitboxes = display::kWhoNone;
    live.display.models = display::kWhoCpu;
    live.general.frameMeter = main::kFrameMeterOff;
    live.stageOptions.hazards = 1;
    live.general.gameSpeed = 4;
    storage::settingsMenuClosed();
    pumpStorage(6);
    CHECK(!host::card::has("settings-b.bin"));
    CHECK_EQ(baselineSeq, reinterpret_cast<storage::FileHeader*>(host::card::data("settings-a.bin"))->sequence);

    // Edit Tier-1 Global Prefs while isolated; closing menu writes settings-b.bin.
    live.osd.menuAccent = main::kMenuAccentCrimson;
    live.osd.colorblindMode = main::kColorblindProtan;
    live.controls.menuStyle = main::kMenuStyleRail;
    live.inputViewerOpts.labels = 0;
    live.drillOsds.slots[16].addedMask = 0x7u;
    storage::settingsMenuClosed();
    pumpStorage(6);
    REQUIRE(host::card::has("settings-b.bin"));

    // Reboot from SD: Home Lab persisted visuals/prefs are intact, Tier-1 prefs persisted,
    // and session-only overrides (hitboxes, stageOptions, techInvis, RNG/mechanics/kits) return to defaults.
    extra::curatedIsolationExitRuntime();
    CHECK(!extra::curatedIsolationIsActive());
    main::setExtraHooks(NULL);
    bootStorage();
    const main::Settings& reloaded = main::settings();
    CHECK_EQ(display::kWhoBoth, static_cast<int>(reloaded.display.inputViewer));
    CHECK_EQ(display::kWhoNone, static_cast<int>(reloaded.display.hitboxes));
    CHECK_EQ(main::kFrameMeterOn, static_cast<int>(reloaded.general.frameMeter));
    CHECK_EQ(main::kStageHazardDefault, static_cast<int>(reloaded.stageOptions.hazards));
    CHECK_EQ(0, static_cast<int>(reloaded.fighterMechanics.peachFloat));
    CHECK_EQ(main::kTurnipDefault, static_cast<int>(reloaded.characterRng.peachTurnip));
    CHECK_EQ(main::kTechInvisOff, static_cast<int>(reloaded.techInvis.mode));
    CHECK_EQ(main::kMenuAccentCrimson, static_cast<int>(reloaded.osd.menuAccent));
    CHECK_EQ(main::kColorblindProtan, static_cast<int>(reloaded.osd.colorblindMode));
    CHECK_EQ(main::kMenuStyleRail, static_cast<int>(reloaded.controls.menuStyle));
    CHECK_EQ(0, static_cast<int>(reloaded.inputViewerOpts.labels));
    CHECK_EQ(0x7u, reloaded.drillOsds.slots[16].addedMask);

    storage::detach();
    host::card::reset();
}

TEST(curated_isolation, detach_order_and_scenario_layering_flush_clean_home_lab)
{
    host::card::reset();
    bootStorage();

    extra::ScenarioState sc;
    extra::scenarioStateInit(sc);
    s_layeredScenario = &sc;

    main::ExtraHooks hooks;
    main::initExtraHooks(hooks);
    hooks.scenarioSavedView = combinedSavedViewHook;
    CHECK(main::setExtraHooks(&hooks));
    extra::curatedIsolationAttach();

    main::Settings& live = main::settings();
    populateDirtyHomeLab(live);
    live.cpu.options.tdi = cpu::kTdiOutwards;
    live.comboTrainer.fixedDamage = 55;
    storage::settingsMenuClosed();
    pumpStorage(6);
    REQUIRE(host::card::has("settings-a.bin"));

    // Enter curated isolation, then layer a scenario preset mutation on top.
    CHECK(extra::curatedIsolationEnterRuntime(extra::kCuratedAllowNone));
    extra::ScenarioConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.preset = extra::kScenarioComboLab;
    extra::applyScenarioConfig(sc, cfg, live);
    live.display.inputViewer = display::kWhoNone;

    // Delay async card writes so a second Tier-1 edit queues s_again before Wii detach order runs.
    host::card::setDelay(2);
    live.osd.menuAccent = main::kMenuAccentNavy;
    storage::settingsMenuClosed();
    live.osd.colorblindMode = main::kColorblindTritan;
    storage::settingsMenuClosed();

    // Exact Wii unload order: extra detaches (scenario -> curated -> setExtraHooks(NULL)), then storage::detach().
    extra::restoreScenarioSnapshot(sc, live);
    extra::curatedIsolationDetach();
    CHECK(!extra::curatedIsolationIsActive());
    s_layeredScenario = NULL;
    main::setExtraHooks(NULL);
    storage::detach();

    // Reboot from SD: both queued Layer-1 prefs persisted (including bit-safe P1
    // Input Viewer clear preserving Home Lab's CPU bit 1 -> kWhoCpu); Home Lab
    // Layer-2/3 visuals, CPU TDI, and Combo Trainer remain intact.
    host::card::setDelay(0);
    bootStorage();
    const main::Settings& reloaded = main::settings();
    CHECK_EQ(main::kMenuAccentNavy, static_cast<int>(reloaded.osd.menuAccent));
    CHECK_EQ(main::kColorblindTritan, static_cast<int>(reloaded.osd.colorblindMode));
    CHECK_EQ(display::kWhoCpu, static_cast<int>(reloaded.display.inputViewer));
    CHECK_EQ(cpu::kTdiOutwards, static_cast<int>(reloaded.cpu.options.tdi));
    CHECK_EQ(55, static_cast<int>(reloaded.comboTrainer.fixedDamage));
    CHECK_EQ(0, static_cast<int>(reloaded.comboTrainer.fixPosition));
    CHECK_EQ(0, static_cast<int>(reloaded.fighterMechanics.peachFloat));

    storage::detach();
    host::card::reset();
}

TEST(curated_isolation, three_layer_whitelist_and_layer2_clean_entry)
{
    main::Settings live;
    populateDirtyHomeLab(live);
    // Home Lab has Layer-1 personal prefs AND Layer-2 inspection goggles set.
    live.controls.dpadUp = main::kUpNone;
    live.osd.timingBar = main::kTimingBarWavedash;
    live.osd.movementFx = main::kMovementFxBoth;
    live.osd.wavedash = 1;
    live.osd.frameAdvantage = 1; // Opponent OSD: must survive untouched in Home Lab!
    live.overlay[main::kSideHuman].groups[game::kGroupActionable] = game::kOverlayGreen;
    live.overlay[main::kSideCpu].groups[game::kGroupHitstun] = game::kOverlayRed;
    live.display.inputViewer = display::kWhoBoth;
    live.display.hitboxes = display::kWhoBoth;
    live.display.heatmap = display::kWhoBoth;
    live.display.envCollision = 1;
    live.display.models = display::kWhoNone;
    live.display.stageModel = 0;
    live.display.effects = 0;
    live.display.hud = 0;
    live.general.frameMeter = main::kFrameMeterOn;
    live.general.comboCounter = 1;
    live.general.ledgeHud = 1;
    live.comboTrainer.enabledMeters = main::kMeterAll;
    live.info[main::kSideHuman].rows[0] = 3;

    extra::CuratedIsolationState iso;
    extra::curatedIsolationReset(iso);
    u32 allowInf = extra::kCuratedAllowStageOptions | extra::kCuratedAllowGameSpeed | extra::kCuratedResetLayer2;
    extra::curatedIsolationEnter(iso, live, allowInf);

    // Layer-2 goggles reset clean on initial entry; CPU Input Viewer bit & CPU Overlays cleared on live.
    CHECK_EQ(display::kWhoHuman, static_cast<int>(live.display.inputViewer));
    CHECK_EQ(0, static_cast<int>(live.display.hitboxes));
    CHECK_EQ(0, static_cast<int>(live.display.heatmap));
    CHECK_EQ(0, static_cast<int>(live.display.envCollision));
    CHECK_EQ(display::kWhoBoth, static_cast<int>(live.display.models));
    CHECK_EQ(1, static_cast<int>(live.display.stageModel));
    CHECK_EQ(1, static_cast<int>(live.display.effects));
    CHECK_EQ(static_cast<int>(main::kMatchHudOn), static_cast<int>(live.display.hud));
    CHECK_EQ(0, static_cast<int>(live.general.frameMeter));
    CHECK_EQ(0, static_cast<int>(live.general.comboCounter));
    CHECK_EQ(0, static_cast<int>(live.general.ledgeHud));
    CHECK_EQ(0, static_cast<int>(live.comboTrainer.enabledMeters));
    CHECK_EQ(0, static_cast<int>(live.info[main::kSideHuman].rows[0]));
    CHECK_EQ(0, static_cast<int>(live.stageOptions.hazards));
    CHECK_EQ(0, static_cast<int>(live.stageOptions.wolfFlashGuide));
    CHECK_EQ(0, static_cast<int>(live.overlay[main::kSideCpu].groups[game::kGroupHitstun]));

    // Layer-1 personal setup carried cleanly into the mode.
    CHECK_EQ(main::kUpNone, static_cast<int>(live.controls.dpadUp));
    CHECK_EQ(main::kTimingBarWavedash, static_cast<int>(live.osd.timingBar));
    CHECK_EQ(main::kMovementFxBoth, static_cast<int>(live.osd.movementFx));
    CHECK_EQ(1, static_cast<int>(live.osd.wavedash));
    CHECK_EQ(1, static_cast<int>(live.osd.frameAdvantage));
    CHECK_EQ(game::kOverlayGreen, static_cast<int>(live.overlay[main::kSideHuman].groups[game::kGroupActionable]));

    // In-session Layer-2 edits survive dynamic allow tightening (Infinite -> Timed), while speed/FA drop.
    live.display.hitboxes = display::kWhoHuman;
    live.general.frameMeter = main::kFrameMeterOn;
    live.stageOptions.hazards = 2;
    live.general.gameSpeed = 4;
    live.general.frameAdvance = 1;
    extra::curatedIsolationUpdateAllow(iso, live, extra::kCuratedAllowStageOptions | extra::kCuratedResetLayer2);
    CHECK_EQ(0, static_cast<int>(live.general.gameSpeed));
    CHECK_EQ(0, static_cast<int>(live.general.frameAdvance));
    CHECK_EQ(display::kWhoHuman, static_cast<int>(live.display.hitboxes));
    CHECK_EQ(main::kFrameMeterOn, static_cast<int>(live.general.frameMeter));
    CHECK_EQ(2, static_cast<int>(live.stageOptions.hazards));

    // Edit Layer-1 prefs inside mode: L-Cancel ON, D-Pad Up Taunt, P1 Overlay IASA Cyan, P1 Input Viewer OFF.
    live.osd.lCancel = 1;
    live.controls.dpadUp = main::kUpTaunt;
    live.overlay[main::kSideHuman].groups[game::kGroupIasa] = game::kOverlayCyan;
    live.display.inputViewer = display::kWhoNone;

    // Exit restores Layer-2/3 Home Lab bit-for-bit while persisting Layer-1 edits & Home Lab CPU bits.
    extra::curatedIsolationExit(iso, live);
    CHECK_EQ(1, static_cast<int>(live.osd.lCancel));
    CHECK_EQ(1, static_cast<int>(live.osd.wavedash));
    CHECK_EQ(1, static_cast<int>(live.osd.frameAdvantage));
    CHECK_EQ(main::kUpTaunt, static_cast<int>(live.controls.dpadUp));
    CHECK_EQ(game::kOverlayCyan, static_cast<int>(live.overlay[main::kSideHuman].groups[game::kGroupIasa]));
    CHECK_EQ(game::kOverlayRed, static_cast<int>(live.overlay[main::kSideCpu].groups[game::kGroupHitstun]));
    CHECK_EQ(display::kWhoCpu, static_cast<int>(live.display.inputViewer));
    CHECK_EQ(display::kWhoBoth, static_cast<int>(live.display.hitboxes));
    CHECK_EQ(display::kWhoNone, static_cast<int>(live.display.models));
    CHECK_EQ(1, static_cast<int>(live.general.comboCounter));
    CHECK_EQ(main::kMeterAll, static_cast<int>(live.comboTrainer.enabledMeters));
}

TEST(curated_isolation, clears_cpu_tables_resets_di_vector_and_preserves_all_tier1_prefs)
{
    main::Settings live;
    populateDirtyHomeLab(live);
    live.cpuTables.hits[0].logic = 1;
    live.cpuTables.hits[0].action[0] = 7;
    live.cpuTables.customDiX = 80;
    live.cpuTables.customDiY = -40;
    live.display.diVectorMode = 3;
    live.display.hitboxColorMode = 1;
    live.controls.dpadDown = 1;
    live.controls.dpadLeft = 1;
    live.controls.dpadRight = 1;
    live.controls.skipReadyGo = 1;
    live.controls.replayTakeover = 1;
    live.comboTrainer.meterNumbers = main::kStudyFrameAdv;
    live.inputViewerOpts.moveFrameData = main::kStudyFrameAdv;
    live.inputViewerOpts.hitboxArrows = main::kStudyFrameAdv;

    extra::CuratedIsolationState iso;
    extra::curatedIsolationReset(iso);
    extra::curatedIsolationEnter(iso, live, extra::kCuratedResetLayer2);

    // Home Lab cpuTables (Per-Hit Counters & Custom DI) and diVectorMode must never
    // bleed into curated modes, while non-zero defaults (`shieldHealth`, `autoLCancel`,
    // `info[].size`, `recording` slots) and Custom Mix pools (`poolReady`/`poolBits`) survive!
    CHECK_EQ(0, static_cast<int>(live.cpuTables.hits[0].logic));
    CHECK_EQ(0, static_cast<int>(live.cpuTables.hits[0].action[0]));
    CHECK_EQ(0, static_cast<int>(live.cpuTables.customDiX));
    CHECK_EQ(0, static_cast<int>(live.cpuTables.customDiY));
    CHECK_EQ(1, static_cast<int>(live.cpuTables.poolReady));
    CHECK(live.cpuTables.poolBits[cpu::kListShield][0] != 0 || live.cpuTables.poolBits[cpu::kListShield][1] != 0);
    CHECK_EQ(static_cast<int>(cpu::kShieldFull), static_cast<int>(live.cpu.options.shieldHealth));
    CHECK_EQ(1, static_cast<int>(live.cpu.options.autoLCancel));
    CHECK_EQ(static_cast<int>(main::kInfoMedium), static_cast<int>(live.info[main::kSideHuman].size));
    CHECK_EQ(static_cast<int>(main::kInfoMedium), static_cast<int>(live.info[main::kSideCpu].size));
    CHECK_EQ(1, static_cast<int>(live.recording.hmnSlot));
    CHECK_EQ(1, static_cast<int>(live.recording.cpuSlot));
    CHECK_EQ(0, static_cast<int>(live.display.diVectorMode));

    // Edit Custom Mix pool inside curated mode and verify SD projection + exit persist it.
    u8 editedShieldPool0 = static_cast<u8>(live.cpuTables.poolBits[cpu::kListShield][0] ^ 0x04u);
    live.cpuTables.poolBits[cpu::kListShield][0] = editedShieldPool0;

    // Edit newly classified Tier-1 personal prefs inside the curated mode.
    live.display.hitboxColorMode = 2;
    live.controls.dpadDown = 0;
    live.controls.dpadLeft = 0;
    live.controls.dpadRight = 0;
    live.controls.skipReadyGo = 0;
    live.controls.replayTakeover = 0;
    live.comboTrainer.meterNumbers = main::kStudyAlways;
    live.inputViewerOpts.moveFrameData = main::kStudyAlways;
    live.inputViewerOpts.hitboxArrows = main::kStudyAlways;

    main::Settings projected = live;
    extra::curatedIsolationProjectSavedView(iso, projected);
    CHECK_EQ(static_cast<int>(editedShieldPool0), static_cast<int>(projected.cpuTables.poolBits[cpu::kListShield][0]));
    CHECK_EQ(1, static_cast<int>(projected.cpuTables.hits[0].logic));

    // Exit restores Home Lab cpuTables (hits & customDi) & diVectorMode while keeping Tier-1 pref & Custom Mix edits.
    extra::curatedIsolationExit(iso, live);
    CHECK_EQ(1, static_cast<int>(live.cpuTables.hits[0].logic));
    CHECK_EQ(7, static_cast<int>(live.cpuTables.hits[0].action[0]));
    CHECK_EQ(80, static_cast<int>(live.cpuTables.customDiX));
    CHECK_EQ(-40, static_cast<int>(live.cpuTables.customDiY));
    CHECK_EQ(static_cast<int>(editedShieldPool0), static_cast<int>(live.cpuTables.poolBits[cpu::kListShield][0]));
    CHECK_EQ(3, static_cast<int>(live.display.diVectorMode));
    CHECK_EQ(2, static_cast<int>(live.display.hitboxColorMode));
    CHECK_EQ(0, static_cast<int>(live.controls.dpadDown));
    CHECK_EQ(0, static_cast<int>(live.controls.dpadLeft));
    CHECK_EQ(0, static_cast<int>(live.controls.dpadRight));
    CHECK_EQ(0, static_cast<int>(live.controls.skipReadyGo));
    CHECK_EQ(0, static_cast<int>(live.controls.replayTakeover));
    CHECK_EQ(static_cast<int>(main::kStudyAlways), static_cast<int>(live.comboTrainer.meterNumbers));
    CHECK_EQ(static_cast<int>(main::kStudyAlways), static_cast<int>(live.inputViewerOpts.moveFrameData));
    CHECK_EQ(static_cast<int>(main::kStudyAlways), static_cast<int>(live.inputViewerOpts.hitboxArrows));
}

TEST(curated_isolation, combo_lab_and_warmup_playlist_isolate_character_rng_mechanics_and_kits)
{
    // 1. Combo Lab no longer carries kCuratedAllowFighterMech -> RNG/mechanics/kits never leak in.
    CHECK_EQ(0u, extra::curatedMenuIsolationAllow(extra::kCurModeComboLab, true) & extra::kCuratedAllowFighterMech);
    main::Settings live;
    populateDirtyHomeLab(live);
    live.stageOptions.kirbyCopyHat = main::kKirbyCopyOpponent;
    extra::CuratedIsolationState iso;
    extra::curatedIsolationReset(iso);
    extra::curatedIsolationEnter(iso, live, extra::curatedMenuIsolationAllow(extra::kCurModeComboLab, true));
    CHECK_EQ(0, static_cast<int>(live.characterRng.peachTurnip));
    CHECK_EQ(0, static_cast<int>(live.characterRng.luigiMisfire));
    CHECK_EQ(0, static_cast<int>(live.fighterMechanics.peachFloat));
    CHECK_EQ(main::kOlimarPullPoolAll, static_cast<int>(live.fighterMechanics.olimarPullAndWhistle));
    CHECK_EQ(0, static_cast<int>(live.fighterKits.bowserFireball));
    CHECK_EQ(0, static_cast<int>(live.fighterKits.startHoldingItem));
    CHECK_EQ(0, static_cast<int>(live.stageOptions.kirbyCopyHat));
    extra::curatedIsolationExit(iso, live);
    CHECK_EQ(main::kTurnipStitchFace, static_cast<int>(live.characterRng.peachTurnip));
    CHECK_EQ(1, static_cast<int>(live.fighterKits.startHoldingItem));
    CHECK_EQ(static_cast<int>(main::kKirbyCopyOpponent), static_cast<int>(live.stageOptions.kirbyCopyHat));

    // 2. Warm-Up Playlist isolator clears RNG/mechanics/kits cleanly, stays idempotent on restart,
    //    and restores General Lab's session-local overrides on exit.
    extra::WarmupMechIsolator wIso;
    memset(&wIso, 0, sizeof(wIso));
    extra::warmupMechIsolateEnter(wIso, live);
    CHECK_EQ(1u, static_cast<unsigned>(wIso.active));
    CHECK_EQ(0, static_cast<int>(live.characterRng.peachTurnip));
    CHECK_EQ(0, static_cast<int>(live.fighterMechanics.peachFloat));
    CHECK_EQ(main::kOlimarPullPoolAll, static_cast<int>(live.fighterMechanics.olimarPullAndWhistle));
    CHECK_EQ(0, static_cast<int>(live.fighterKits.startHoldingItem));
    CHECK_EQ(0, static_cast<int>(live.stageOptions.kirbyCopyHat));

    // Re-entering (switching preset mid-warmup) must NOT clobber the saved General Lab snapshot.
    live.characterRng.gnwHammer = 9;
    extra::warmupMechIsolateEnter(wIso, live);
    CHECK_EQ(0, static_cast<int>(live.characterRng.gnwHammer));

    extra::warmupMechIsolateExit(wIso, live);
    CHECK_EQ(0u, static_cast<unsigned>(wIso.active));
    CHECK_EQ(main::kTurnipStitchFace, static_cast<int>(live.characterRng.peachTurnip));
    CHECK_EQ(0, static_cast<int>(live.characterRng.gnwHammer));
    CHECK_EQ(1, static_cast<int>(live.fighterMechanics.peachFloat));
    CHECK_EQ(1, static_cast<int>(live.fighterKits.startHoldingItem));
    CHECK_EQ(static_cast<int>(main::kKirbyCopyOpponent), static_cast<int>(live.stageOptions.kirbyCopyHat));

    // Reset All Settings mid-warmup discards the saved snapshot so stopping/detaching
    // Warm-Up Playlist never resurrects pre-reset overrides.
    extra::warmupMechIsolateEnter(wIso, live);
    CHECK_EQ(1u, static_cast<unsigned>(wIso.active));
    extra::warmupMechIsolateDiscard(wIso);
    CHECK_EQ(0u, static_cast<unsigned>(wIso.active));
    extra::warmupMechIsolateExit(wIso, live);
    CHECK_EQ(0, static_cast<int>(live.characterRng.peachTurnip));
    CHECK_EQ(0, static_cast<int>(live.fighterMechanics.peachFloat));
    CHECK_EQ(0, static_cast<int>(live.fighterKits.startHoldingItem));
    CHECK_EQ(0, static_cast<int>(live.stageOptions.kirbyCopyHat));
}

TEST(curated_isolation, preserves_layer1_recording_and_controls_prefs)
{
    main::Settings live;
    populateDirtyHomeLab(live);
    live.controls.hideShortReplays = 0;
    live.controls.snapbackFilter = 1;
    live.recording.respawnAutoDrop = 1;
    live.recording.savestateRng = 1;

    extra::CuratedIsolationState iso;
    extra::curatedIsolationReset(iso);
    extra::curatedIsolationEnter(iso, live, extra::kCuratedAllowNone);

    // Entering curated mode clears session recording slots/modes but preserves
    // Layer-1 recording/control preferences.
    CHECK_EQ(0, static_cast<int>(live.recording.hmnMode));
    CHECK_EQ(1, static_cast<int>(live.recording.hmnSlot));
    CHECK_EQ(1, static_cast<int>(live.recording.cpuSlot));
    CHECK_EQ(1, static_cast<int>(live.recording.respawnAutoDrop));
    CHECK_EQ(1, static_cast<int>(live.recording.savestateRng));
    CHECK_EQ(0, static_cast<int>(live.controls.hideShortReplays));
    CHECK_EQ(1, static_cast<int>(live.controls.snapbackFilter));

    // Edits to Layer-1 prefs inside curated mode project into SD savedView and
    // survive curated exit back into Home Lab.
    live.controls.hideShortReplays = 1;
    live.controls.snapbackFilter = 0;
    live.recording.respawnAutoDrop = 0;
    live.recording.savestateRng = 0;

    main::Settings projected = live;
    extra::curatedIsolationProjectSavedView(iso, projected);
    CHECK_EQ(1, static_cast<int>(projected.controls.hideShortReplays));
    CHECK_EQ(0, static_cast<int>(projected.controls.snapbackFilter));
    CHECK_EQ(0, static_cast<int>(projected.recording.respawnAutoDrop));
    CHECK_EQ(0, static_cast<int>(projected.recording.savestateRng));

    extra::curatedIsolationExit(iso, live);
    CHECK_EQ(1, static_cast<int>(live.controls.hideShortReplays));
    CHECK_EQ(0, static_cast<int>(live.controls.snapbackFilter));
    CHECK_EQ(0, static_cast<int>(live.recording.respawnAutoDrop));
    CHECK_EQ(0, static_cast<int>(live.recording.savestateRng));
}

TEST(curated_isolation, olimar_preserved_only_in_olimar_enabled_curated_modes)
{
    static const u8 kOlimarModes[8] = {
        extra::kCurModeBtt, extra::kCurModeComboLab, extra::kCurModeTechchase, extra::kCurModeEdgeguard,
        extra::kCurModeSlideOff, extra::kCurModeCc, extra::kCurModeShieldPressure, extra::kCurModeFootstool
    };
    static const u8 kNonOlimarModes[11] = {
        extra::kCurModeLedgedash, extra::kCurModeWavedash, extra::kCurModeLCancel, extra::kCurModeFloatDjc,
        extra::kCurModePowershield, extra::kCurModeSdi, extra::kCurModeLedgetech, extra::kCurModeShieldDrop,
        extra::kCurModeGrabDefense, extra::kCurModeItemTraining, extra::kCurModeCharTraining
    };

    for (int i = 0; i < 8; i++)
    {
        u32 allow = extra::curatedMenuIsolationAllow(kOlimarModes[i], true);
        CHECK((allow & extra::kCuratedAllowOlimar) != 0u);
        CHECK_EQ(0u, allow & extra::kCuratedAllowFighterMech);

        main::Settings live;
        populateDirtyHomeLab(live);
        live.fighterMechanics.olimarPikmin = main::kPikminPurple;
        live.fighterMechanics.olimarMaturity = main::kPikminRandom;
        live.fighterMechanics.olimarPullAndWhistle = 0x52u; // Yellow+Purple pull + Blue lead
        live.fighterMechanics.olimarColorMatAndMode = (main::kOlimarDpadPresets << 10) | 0x3000u;
        live.fighterMechanics.olimarStartLineup = 0x1543u;
        live.fighterMechanics.olimarDpadPresets = 0x6789u;
        live.fighterKits.olimarShuffleOnReset = 1u;
        main::Settings originalHome = live;

        extra::CuratedIsolationState iso;
        extra::curatedIsolationReset(iso);
        extra::curatedIsolationEnter(iso, live, allow);

        // Olimar Pikmin settings survive entry, while non-Olimar cheats are neutralized.
        CHECK_EQ(main::kPikminPurple, static_cast<int>(live.fighterMechanics.olimarPikmin));
        CHECK_EQ(main::kPikminRandom, static_cast<int>(live.fighterMechanics.olimarMaturity));
        CHECK_EQ(0x52u, static_cast<unsigned>(live.fighterMechanics.olimarPullAndWhistle));
        CHECK_EQ(static_cast<unsigned>((main::kOlimarDpadPresets << 10) | 0x3000u),
                 static_cast<unsigned>(live.fighterMechanics.olimarColorMatAndMode));
        CHECK_EQ(0x1543u, static_cast<unsigned>(live.fighterMechanics.olimarStartLineup));
        CHECK_EQ(0x6789u, static_cast<unsigned>(live.fighterMechanics.olimarDpadPresets));
        CHECK_EQ(1, static_cast<int>(live.fighterKits.olimarShuffleOnReset));
        CHECK_EQ(0, static_cast<int>(live.characterRng.peachTurnip));
        CHECK_EQ(0, static_cast<int>(live.fighterMechanics.peachFloat));
        CHECK_EQ(0, static_cast<int>(live.fighterKits.bowserFireball));
        CHECK_EQ(0, static_cast<int>(live.fighterKits.startHoldingItem));

        // Dynamic allow update (e.g. BTT Timed <-> Infinite) also retains Olimar edits.
        live.fighterMechanics.olimarMaturity = main::kPikminFlower;
        extra::curatedIsolationUpdateAllow(iso, live, extra::curatedMenuIsolationAllow(kOlimarModes[i], false));
        CHECK_EQ(main::kPikminFlower, static_cast<int>(live.fighterMechanics.olimarMaturity));

        // Exit still restores Home Lab bit-for-bit.
        extra::curatedIsolationExit(iso, live);
        CHECK_EQ(0, memcmp(&originalHome, &live, sizeof(live)));
    }

    for (int i = 0; i < 11; i++)
    {
        u32 allow = extra::curatedMenuIsolationAllow(kNonOlimarModes[i], true);
        CHECK_EQ(0u, allow & extra::kCuratedAllowOlimar);
        main::Settings live;
        populateDirtyHomeLab(live);
        live.fighterMechanics.olimarMaturity = main::kPikminRandom;
        live.fighterMechanics.olimarStartLineup = 0x0543u;
        live.fighterKits.olimarShuffleOnReset = 1u;
        extra::CuratedIsolationState iso;
        extra::curatedIsolationReset(iso);
        extra::curatedIsolationEnter(iso, live, allow);
        CHECK_EQ(0, static_cast<int>(live.fighterMechanics.olimarMaturity));
        CHECK_EQ(0u, static_cast<unsigned>(live.fighterMechanics.olimarStartLineup));
        CHECK_EQ(0, static_cast<int>(live.fighterKits.olimarShuffleOnReset));
        CHECK_EQ(main::kOlimarPullPoolAll, static_cast<int>(live.fighterMechanics.olimarPullAndWhistle));
        extra::curatedIsolationExit(iso, live);
    }
}
