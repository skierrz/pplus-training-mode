#pragma once

#include <stddef.h>
#include <string.h>
#include <types.h>

#include "main/cpu/actions.h"
#include "main/display/display.h"
#include "main/settings.h"
#include "main/ui/suggested_osds.h"

// Pure host-testable 3-layer bidirectional settings isolation for curated modes
// (Minigames, Tech Practice Drills, Scenarios, Character Drills).
//
// Guarantees:
//  1. Entering a curated mode captures a complete Home Lab snapshot, resets
//     Layer-2 inspection goggles when `kCuratedResetLayer2` is set, and
//     neutralizes non-permitted Layer-3 General Lab gameplay/physics/CPU/RNG
//     overrides so Home Lab state cannot silently bleed into curated modes.
//  2. Projecting SD saves (`curatedIsolationProjectSavedView`) writes Home
//     Lab's snapshot plus ONLY Layer-1 Global Personal Setup prefs (`Theme`,
//     `Colorblind`, `Menu Style`, `Controls`, `OSD Position/Max`, 22 OSD
//     toggles, `Input Timing Bar`, `Movement FX`, bit-safe P1 `Input Viewer`
//     + mapping/labels, `Move Frame Data`, `Fighter Bar Frame Numbers`,
//     `Launch-Angle Arrows`, `P1 Action Overlays`, `drillOsds`, `osdPresets`,
//     `offlineVersus`), so tweaking Layer-2/3 mode-local options never
//     clobbers Home Lab's SD config or CPU visual bits.
//  3. Exiting a curated mode restores Home Lab bit-for-bit while retaining any
//     Layer-1 Personal Setup prefs the player intentionally changed.
namespace tm {
namespace extra {
    enum CuratedAllowFlag {
        kCuratedAllowNone         = 0u,
        kCuratedAllowStageOptions = 1u << 0, // Stage Hazards, Platforms, FoD heights
        kCuratedAllowGameSpeed    = 1u << 1, // Game Speed & Frame Advance (e.g. Infinite/Freeplay)
        kCuratedAllowCpuOptions   = 1u << 2, // Mode intentionally owns/exposes CPU options
        kCuratedAllowComboTrainer = 1u << 3, // Mode intentionally uses Combo Trainer
        kCuratedAllowRecording    = 1u << 4, // Mode intentionally uses Recording
        kCuratedAllowCameraMode   = 1u << 5, // Mode intentionally uses Lab camera choice
        kCuratedAllowFighterMech  = 1u << 6, // Mode intentionally allows Fighter Mechanics/RNG
        kCuratedResetLayer2       = 1u << 7, // Reset Layer-2 inspection goggles clean on initial entry
        kCuratedAllowOlimar       = 1u << 8  // Preserve Olimar Pikmin lineup/maturity/shuffle overrides
    };

    struct CuratedIsolationState {
        main::Settings homeSnapshot;
        u32 allowFlags;
        u8 active;
        u8 pad[3];
    };

    inline void curatedIsolationReset(CuratedIsolationState& iso)
    {
        memset(&iso, 0, sizeof(iso));
    }

    // Resets Layer-2 session-local inspection goggles and mode-local stage
    // defaults on `live` while preserving all Layer-1 Personal Setup prefs
    // (Theme, Controls, OSDs, Timing Bar, Tech Sparkle, P1 Input Viewer bit,
    // and P1 Overlays). Clears CPU-only visual bits on `live` so solo modes
    // never draw dead CPU pads or overlays.
    inline void curatedIsolationResetLayer2(main::Settings& live)
    {
        live.display.debugOverlay = 0;
        live.display.hud = main::kMatchHudOn;
        live.display.hitboxes = 0;
        live.display.models = display::kWhoBoth;
        live.display.envCollision = 0;
        live.display.stageModel = 1;
        live.display.effects = 1;
        live.display.heatmap = 0;
        live.display.grabVisualizer = 0;
        live.display.psaInspector = 0;
        live.display.diVectorMode = 0;
        live.display.inputViewer &= static_cast<u8>(display::kWhoHuman);
        live.general.frameMeter = main::kFrameMeterOff;
        live.general.ledgeHud = 0;
        live.general.comboCounter = 0;
        live.general.diDisplay = 0;
        live.comboTrainer.enabledMeters = 0;
        live.inputViewerOpts.threatRange = 0;
        live.inputViewerOpts.threatTrigger = 0;
        memset(live.info, 0, sizeof(live.info));
        live.info[main::kSideHuman].size = main::kInfoMedium;
        live.info[main::kSideCpu].size = main::kInfoMedium;
        memset(&live.overlay[main::kSideCpu], 0, sizeof(live.overlay[main::kSideCpu]));
        memset(&live.stageOptions, 0, sizeof(live.stageOptions));
    }

    // Resets session-local CPU options and tech-invisibility back to clean
    // vanilla P+ defaults while preserving OSD bits (`techTrackerOsd`) and
    // user Custom Mixes (`cpuTables.poolReady`/`poolBits`, seeding defaults
    // if uninitialized). Clears Home Lab Per-Hit Counter overrides and Custom DI.
    inline void curatedResetCpuOptions(main::Settings& live)
    {
        u8 savedTechOsd = live.cpu.options.techTrackerOsd;
        memset(&live.cpu, 0, sizeof(live.cpu));
        live.cpu.options.techTrackerOsd = savedTechOsd;
        live.cpu.options.shieldHealth = cpu::kShieldFull;
        live.cpu.options.autoLCancel = 1;
        for (int i = 0; i < 4; i++)
        {
            live.cpu.options.techChance[i] = 25;
            live.cpu.options.getupChance[i] = 25;
        }
        memset(&live.techInvis, 0, sizeof(live.techInvis));
        live.cpuTables.ready = 0;
        memset(live.cpuTables.hits, 0, sizeof(live.cpuTables.hits));
        live.cpuTables.customDiX = 0;
        live.cpuTables.customDiY = 0;
        if (live.cpuTables.poolReady == 0)
        {
            for (int list = 0; list < cpu::kListCount; list++)
            {
                cpu::poolDefaults(list, live.cpuTables.poolBits[list]);
            }
            live.cpuTables.poolReady = 1;
        }
    }

    // Clears session-local Character RNG, Fighter Mechanics, and Fighter Kits
    // overrides back to clean vanilla P+ defaults (preserving Olimar's full 5-color pull pool).
    inline void curatedClearFighterMechOverrides(main::Settings& live)
    {
        memset(&live.characterRng, 0, sizeof(live.characterRng));
        memset(&live.fighterMechanics, 0, sizeof(live.fighterMechanics));
        live.fighterMechanics.olimarPullAndWhistle = main::kOlimarPullPoolAll;
        memset(&live.fighterKits, 0, sizeof(live.fighterKits));
        live.stageOptions.kirbyCopyHat = 0;
    }

    // Lightweight snapshot isolator for General Lab's Warm-Up Playlist so
    // session-only RNG/mechanics/kit overrides never leak into warm-up stages.
    struct WarmupMechIsolator {
        main::CharacterRngSettings savedRng;
        main::FighterMechanicsSettings savedMech;
        main::FighterKitsSettings savedKits;
        u8 active;
        u8 savedKirbyCopyHat;
        u8 pad[2];
    };

    inline void warmupMechIsolateEnter(WarmupMechIsolator& iso, main::Settings& live)
    {
        if (iso.active == 0u)
        {
            iso.savedRng = live.characterRng;
            iso.savedMech = live.fighterMechanics;
            iso.savedKits = live.fighterKits;
            iso.savedKirbyCopyHat = live.stageOptions.kirbyCopyHat;
            iso.active = 1u;
        }
        curatedClearFighterMechOverrides(live);
    }

    inline void warmupMechIsolateExit(WarmupMechIsolator& iso, main::Settings& live)
    {
        if (iso.active != 0u)
        {
            live.characterRng = iso.savedRng;
            live.fighterMechanics = iso.savedMech;
            live.fighterKits = iso.savedKits;
            live.stageOptions.kirbyCopyHat = iso.savedKirbyCopyHat;
            iso.active = 0u;
        }
    }

    inline void warmupMechIsolateDiscard(WarmupMechIsolator& iso)
    {
        iso.active = 0u;
    }

    // Neutralizes non-permitted Layer-3 General Lab gameplay/physics/CPU/RNG/
    // mechanics settings on `live` so they cannot bleed into a curated mode run.
    inline void curatedIsolationSanitizeLive(main::Settings& live, u32 allowFlags)
    {
        live.general.playerPercent = 0;
        live.general.lockPlayerPercent = 0;
        live.general.playerInfiniteShields = 0;
        live.general.moveStaling = 1; // Vanilla P+ move staling ON

        if ((allowFlags & kCuratedAllowGameSpeed) == 0u)
        {
            live.general.gameSpeed = 0; // 1x
            live.general.frameAdvance = 0;
        }
        if ((allowFlags & kCuratedAllowCameraMode) == 0u)
        {
            live.general.cameraMode = 0; // Normal
        }
        if ((allowFlags & kCuratedAllowCpuOptions) == 0u)
        {
            curatedResetCpuOptions(live);
            live.inputViewerOpts.threatTrigger = 0;
        }
        if ((allowFlags & kCuratedAllowComboTrainer) == 0u)
        {
            live.comboTrainer.enabled = 0;
            live.comboTrainer.recoveryTrainer = 0;
        }
        if ((allowFlags & kCuratedAllowRecording) == 0u)
        {
            u8 savedRespawnDrop = live.recording.respawnAutoDrop;
            u8 savedSsRng = live.recording.savestateRng;
            memset(&live.recording, 0, sizeof(live.recording));
            live.recording.hmnSlot = 1;
            live.recording.cpuSlot = 1;
            live.recording.respawnAutoDrop = savedRespawnDrop;
            live.recording.savestateRng = savedSsRng;
        }
        if ((allowFlags & kCuratedAllowFighterMech) == 0u)
        {
            if ((allowFlags & kCuratedAllowOlimar) != 0u)
            {
                u8 savedOli[9];
                TM_STATIC_ASSERT(offsetof(main::FighterMechanicsSettings, olimarDpadPresets) + sizeof(u16)
                                     - offsetof(main::FighterMechanicsSettings, olimarPikmin) == sizeof(savedOli),
                                 tm_olimar_mech_block_is_9_bytes);
                memcpy(savedOli, &live.fighterMechanics.olimarPikmin, sizeof(savedOli));
                u8 savedOliShuffle = live.fighterKits.olimarShuffleOnReset;
                curatedClearFighterMechOverrides(live);
                memcpy(&live.fighterMechanics.olimarPikmin, savedOli, sizeof(savedOli));
                live.fighterKits.olimarShuffleOnReset = savedOliShuffle;
            }
            else
            {
                curatedClearFighterMechOverrides(live);
            }
        }
        if ((allowFlags & kCuratedAllowStageOptions) == 0u)
        {
            u8 savedWolfGuide = live.stageOptions.wolfFlashGuide;
            u8 savedLedgeBox = live.stageOptions.ledgeGrabBox;
            u8 savedKirbyCopy = (allowFlags & kCuratedAllowFighterMech) != 0u ? live.stageOptions.kirbyCopyHat : 0u;
            memset(&live.stageOptions, 0, sizeof(live.stageOptions));
            live.stageOptions.wolfFlashGuide = savedWolfGuide;
            live.stageOptions.ledgeGrabBox = savedLedgeBox;
            live.stageOptions.kirbyCopyHat = savedKirbyCopy;
        }
    }

    // Begins an isolated curated-mode session. Captures `homeSnapshot` only on
    // initial entry (idempotent if already active), optionally resets Layer-2
    // inspection goggles on initial entry, and sanitizes Layer-3 for `allowFlags`.
    inline void curatedIsolationEnter(CuratedIsolationState& iso, main::Settings& live, u32 allowFlags)
    {
        bool firstEnter = (iso.active == 0u);
        if (firstEnter)
        {
            memcpy(&iso.homeSnapshot, &live, sizeof(live));
            iso.active = 1u;
            if ((allowFlags & kCuratedResetLayer2) != 0u)
            {
                curatedIsolationResetLayer2(live);
            }
        }
        iso.allowFlags = allowFlags;
        curatedIsolationSanitizeLive(live, allowFlags);
    }

    // Dynamically updates `allowFlags` while already inside a curated mode
    // (for example, toggling BTT between Timed and Infinite mode) without
    // wiping in-session Layer-2 inspection toggles the player turned on.
    inline void curatedIsolationUpdateAllow(CuratedIsolationState& iso, main::Settings& live, u32 allowFlags)
    {
        if (iso.active == 0u)
        {
            return;
        }
        iso.allowFlags = allowFlags;
        curatedIsolationSanitizeLive(live, allowFlags);
    }

    struct CuratedGlobalPrefs {
        u8 startOpensMenu;
        u8 allowCodeMenu;
        u8 menuStyle;
        u8 advanceButton;
        u8 advanceDelay;
        u8 rewindButton;
        u8 dpadUp;
        u8 dpadDown;
        u8 dpadLeft;
        u8 dpadRight;
        u8 skipReadyGo;
        u8 replayTakeover;
        u8 hideShortReplays;
        u8 snapbackFilter;
        u8 drillSuccessSound;
        u8 drillMissSound;
        u8 respawnAutoDrop;
        u8 savestateRng;
        u8 osdPosition;
        u8 osdMaxMessages;
        u8 osdBgColor;
        u8 osdBgAlpha;
        u8 osdMenuAccent;
        u8 osdInfoBgColor;
        u8 osdInfoBgAlpha;
        u8 osdColorblindMode;
        u8 osdSuggestedOsds;
        u8 osdTimingBar;
        u8 osdTechSparkle;
        u8 osdPreset;
        u8 comboMeterNumbers;
        u8 hitboxColorMode;
        u8 inputViewerP1;
        u8 offlineVersus;
        u32 osdMask;
        main::OverlaySettings hmnOverlay;
        main::OsdPresetsSettings osdPresets;
        main::DrillOsdSettings drillOsds;
        main::InputViewerSettings inputViewerOpts;
        main::InputHistorySettings inputHistory;
        u8 cpuPoolReady;
        u8 cpuPoolBits[cpu::kListCount][8];
    };

    inline void curatedIsolationSaveGlobalPrefs(CuratedGlobalPrefs& dst, const main::Settings& src)
    {
        dst.startOpensMenu = src.controls.startOpensMenu;
        dst.allowCodeMenu = src.controls.allowCodeMenu;
        dst.menuStyle = src.controls.menuStyle;
        dst.advanceButton = src.controls.advanceButton;
        dst.advanceDelay = src.controls.advanceDelay;
        dst.rewindButton = src.controls.rewindButton;
        dst.dpadUp = src.controls.dpadUp;
        dst.dpadDown = src.controls.dpadDown;
        dst.dpadLeft = src.controls.dpadLeft;
        dst.dpadRight = src.controls.dpadRight;
        dst.skipReadyGo = src.controls.skipReadyGo;
        dst.replayTakeover = src.controls.replayTakeover;
        dst.hideShortReplays = src.controls.hideShortReplays;
        dst.snapbackFilter = src.controls.snapbackFilter;
        dst.drillSuccessSound = src.controls.drillSuccessSound;
        dst.drillMissSound = src.controls.drillMissSound;
        dst.respawnAutoDrop = src.recording.respawnAutoDrop;
        dst.savestateRng = src.recording.savestateRng;
        dst.osdPosition = src.osd.position;
        dst.osdMaxMessages = src.osd.maxMessages;
        dst.osdBgColor = src.osd.bgColor;
        dst.osdBgAlpha = src.osd.bgAlpha;
        dst.osdMenuAccent = src.osd.menuAccent;
        dst.osdInfoBgColor = src.osd.infoBgColor;
        dst.osdInfoBgAlpha = src.osd.infoBgAlpha;
        dst.osdColorblindMode = src.osd.colorblindMode;
        dst.osdSuggestedOsds = src.osd.suggestedOsds;
        dst.osdTimingBar = src.osd.timingBar;
        dst.osdTechSparkle = src.osd.movementFx;
        dst.osdPreset = src.osd.preset;
        dst.comboMeterNumbers = src.comboTrainer.meterNumbers;
        dst.hitboxColorMode = src.display.hitboxColorMode;
        dst.inputViewerP1 = static_cast<u8>(src.display.inputViewer & display::kWhoHuman);
        dst.offlineVersus = src.general.offlineVersus;
        dst.osdMask = ui::homeLabOsdMask(src);
        dst.hmnOverlay = src.overlay[main::kSideHuman];
        dst.osdPresets = src.osdPresets;
        dst.drillOsds = src.drillOsds;
        u8 homeThreatRange = dst.inputViewerOpts.threatRange;
        u8 homeThreatTrigger = dst.inputViewerOpts.threatTrigger;
        dst.inputViewerOpts = src.inputViewerOpts;
        dst.inputViewerOpts.threatRange = homeThreatRange;
        dst.inputViewerOpts.threatTrigger = homeThreatTrigger;
        dst.inputHistory = src.inputHistory;
        dst.cpuPoolReady = src.cpuTables.poolReady;
        memcpy(dst.cpuPoolBits, src.cpuTables.poolBits, sizeof(dst.cpuPoolBits));
    }

    inline void curatedIsolationApplyGlobalPrefs(main::Settings& dst, const CuratedGlobalPrefs& src)
    {
        dst.controls.startOpensMenu = src.startOpensMenu;
        dst.controls.allowCodeMenu = src.allowCodeMenu;
        dst.controls.menuStyle = src.menuStyle;
        dst.controls.advanceButton = src.advanceButton;
        dst.controls.advanceDelay = src.advanceDelay;
        dst.controls.rewindButton = src.rewindButton;
        dst.controls.dpadUp = src.dpadUp;
        dst.controls.dpadDown = src.dpadDown;
        dst.controls.dpadLeft = src.dpadLeft;
        dst.controls.dpadRight = src.dpadRight;
        dst.controls.skipReadyGo = src.skipReadyGo;
        dst.controls.replayTakeover = src.replayTakeover;
        dst.controls.hideShortReplays = src.hideShortReplays;
        dst.controls.snapbackFilter = src.snapbackFilter;
        dst.controls.drillSuccessSound = src.drillSuccessSound;
        dst.controls.drillMissSound = src.drillMissSound;
        dst.recording.respawnAutoDrop = src.respawnAutoDrop;
        dst.recording.savestateRng = src.savestateRng;
        dst.osd.position = src.osdPosition;
        dst.osd.maxMessages = src.osdMaxMessages;
        dst.osd.bgColor = src.osdBgColor;
        dst.osd.bgAlpha = src.osdBgAlpha;
        dst.osd.menuAccent = src.osdMenuAccent;
        dst.osd.infoBgColor = src.osdInfoBgColor;
        dst.osd.infoBgAlpha = src.osdInfoBgAlpha;
        dst.osd.colorblindMode = src.osdColorblindMode;
        dst.osd.suggestedOsds = src.osdSuggestedOsds;
        dst.osd.timingBar = src.osdTimingBar;
        dst.osd.movementFx = src.osdTechSparkle;
        dst.osd.preset = src.osdPreset;
        dst.comboTrainer.meterNumbers = src.comboMeterNumbers;
        dst.display.hitboxColorMode = src.hitboxColorMode;
        dst.display.inputViewer = static_cast<u8>((dst.display.inputViewer & ~display::kWhoHuman)
                                                  | (src.inputViewerP1 & display::kWhoHuman));
        dst.general.offlineVersus = src.offlineVersus;
        ui::writeHomeLabOsdMask(dst, src.osdMask);
        dst.overlay[main::kSideHuman] = src.hmnOverlay;
        dst.osdPresets = src.osdPresets;
        dst.drillOsds = src.drillOsds;
        u8 homeThreatRange = dst.inputViewerOpts.threatRange;
        u8 homeThreatTrigger = dst.inputViewerOpts.threatTrigger;
        dst.inputViewerOpts = src.inputViewerOpts;
        dst.inputViewerOpts.threatRange = homeThreatRange;
        dst.inputViewerOpts.threatTrigger = homeThreatTrigger;
        dst.inputHistory = src.inputHistory;
        if (src.cpuPoolReady != 0)
        {
            dst.cpuTables.poolReady = src.cpuPoolReady;
            memcpy(dst.cpuTables.poolBits, src.cpuPoolBits, sizeof(src.cpuPoolBits));
        }
    }

    // Projects `out` (initially a copy of `live` inside storage::savedView) back
    // to Home Lab's snapshot plus any Tier-1 Global Prefs edited in this session.
    inline void curatedIsolationProjectSavedView(const CuratedIsolationState& iso, main::Settings& out)
    {
        if (iso.active == 0u)
        {
            return;
        }
        CuratedGlobalPrefs prefs;
        memset(&prefs, 0, sizeof(prefs));
        curatedIsolationSaveGlobalPrefs(prefs, out);
        memcpy(&out, &iso.homeSnapshot, sizeof(out));
        curatedIsolationApplyGlobalPrefs(out, prefs);
    }

    // Restores Home Lab's exact settings into `live` while retaining any Tier-1
    // Global Personal Prefs changed during the curated session.
    inline void curatedIsolationExit(CuratedIsolationState& iso, main::Settings& live)
    {
        if (iso.active == 0u)
        {
            return;
        }
        CuratedGlobalPrefs prefs;
        memset(&prefs, 0, sizeof(prefs));
        curatedIsolationSaveGlobalPrefs(prefs, live);
        memcpy(&live, &iso.homeSnapshot, sizeof(live));
        curatedIsolationApplyGlobalPrefs(live, prefs);
        iso.active = 0u;
        iso.allowFlags = kCuratedAllowNone;
    }
}
}
