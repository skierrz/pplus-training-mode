// Pure host tests for curated-mode bidirectional settings isolation
// (src/extra/curated_isolation_core.h).
#include <string.h>

#include "extra/curated_isolation_core.h"
#include "host/fakes.h"
#include "host/test.h"
#include "main/display/display.h"
#include "main/settings.h"

using namespace tm;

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
        s.stageOptions.hazards = 2;
        s.stageOptions.platformMode = 1;
        s.stageOptions.fodLeft = 4;
        s.stageOptions.wolfFlashGuide = 1; // Visual guide: must survive!

        // Tier-2 Home Lab visual selections.
        s.display.inputViewer = display::kWhoBoth;
        s.display.hitboxes = display::kWhoBoth;
        s.display.models = display::kWhoBoth;
        s.general.actionLog = main::kActionLogP1;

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
    live.general.actionLog = main::kActionLogOff;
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
    CHECK_EQ(main::kActionLogP1, static_cast<int>(projected.general.actionLog));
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
