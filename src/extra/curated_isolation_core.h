#pragma once

#include <string.h>
#include <types.h>

#include "main/settings.h"

// Pure host-testable bidirectional settings isolation for curated modes
// (Minigames, Tech Practice Drills, Scenarios, Character Drills).
//
// Guarantees:
//  1. Entering a curated mode captures a complete Home Lab snapshot and
//     neutralizes non-permitted General Lab gameplay/physics/CPU/RNG/mechanics
//     overrides so Home Lab state cannot silently bleed into curated modes.
//  2. Projecting SD saves (`curatedIsolationProjectSavedView`) writes Home
//     Lab's snapshot plus ONLY Tier-1 Global Personal Prefs (`Theme`,
//     `Colorblind`, `Menu Style`, `Menu Open`, `OSD Position/Max`, `drillOsds`,
//     `osdPresets`, `Input Mapping/Labels`, `offlineVersus`), so tweaking
//     mode-local or visual options inside a curated mode never clobbers Home
//     Lab's SD config.
//  3. Exiting a curated mode restores Home Lab bit-for-bit while keeping any
//     Tier-1 Global Personal Prefs the player intentionally changed.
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
        kCuratedAllowFighterMech  = 1u << 6  // Mode intentionally allows Fighter Mechanics/RNG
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

    // Copies ONLY Tier-1 Global Personal / Accessibility preferences from `src`
    // into `dst` (never touching gameplay, CPU, stage, RNG, or Home Lab visual
    // target selections like `Input Viewer = Both` or `Hitboxes = Both`).
    inline void curatedIsolationSyncGlobalPrefs(main::Settings& dst, const main::Settings& src)
    {
        dst.controls.startOpensMenu = src.controls.startOpensMenu;
        dst.controls.allowCodeMenu = src.controls.allowCodeMenu;
        dst.controls.menuStyle = src.controls.menuStyle;
        dst.controls.advanceButton = src.controls.advanceButton;
        dst.controls.advanceDelay = src.controls.advanceDelay;
        dst.controls.decrementButton = src.controls.decrementButton;

        dst.osd.position = src.osd.position;
        dst.osd.maxMessages = src.osd.maxMessages;
        dst.osd.bgColor = src.osd.bgColor;
        dst.osd.bgAlpha = src.osd.bgAlpha;
        dst.osd.menuAccent = src.osd.menuAccent;
        dst.osd.infoBgColor = src.osd.infoBgColor;
        dst.osd.infoBgAlpha = src.osd.infoBgAlpha;
        dst.osd.colorblindMode = src.osd.colorblindMode;
        dst.osd.suggestedOsds = src.osd.suggestedOsds;

        dst.osdPresets = src.osdPresets;
        dst.drillOsds = src.drillOsds;
        dst.inputViewerOpts = src.inputViewerOpts;
        dst.general.offlineVersus = src.general.offlineVersus;
    }

    // Neutralizes non-permitted General Lab gameplay/physics/CPU/RNG/mechanics
    // settings on `live` so they cannot bleed into a curated mode run.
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
            u8 savedTechOsd = live.cpu.options.techTrackerOsd;
            memset(&live.cpu, 0, sizeof(live.cpu));
            live.cpu.options.techTrackerOsd = savedTechOsd;
            memset(&live.techInvis, 0, sizeof(live.techInvis));
        }
        if ((allowFlags & kCuratedAllowComboTrainer) == 0u)
        {
            live.comboTrainer.enabled = 0;
            live.comboTrainer.recoveryTrainer = 0;
        }
        if ((allowFlags & kCuratedAllowRecording) == 0u)
        {
            memset(&live.recording, 0, sizeof(live.recording));
        }
        if ((allowFlags & kCuratedAllowFighterMech) == 0u)
        {
            memset(&live.characterRng, 0, sizeof(live.characterRng));
            memset(&live.fighterMechanics, 0, sizeof(live.fighterMechanics));
            live.fighterMechanics.olimarPullAndWhistle = main::kOlimarPullPoolAll;
        }
        if ((allowFlags & kCuratedAllowStageOptions) == 0u)
        {
            u8 savedWolfGuide = live.stageOptions.wolfFlashGuide;
            memset(&live.stageOptions, 0, sizeof(live.stageOptions));
            live.stageOptions.wolfFlashGuide = savedWolfGuide;
        }
    }

    // Begins an isolated curated-mode session. Captures `homeSnapshot` only on
    // initial entry (idempotent if already active) and sanitizes `live` for `allowFlags`.
    inline void curatedIsolationEnter(CuratedIsolationState& iso, main::Settings& live, u32 allowFlags)
    {
        if (iso.active == 0u)
        {
            memcpy(&iso.homeSnapshot, &live, sizeof(live));
            iso.active = 1u;
        }
        iso.allowFlags = allowFlags;
        curatedIsolationSanitizeLive(live, allowFlags);
    }

    // Dynamically updates `allowFlags` while already inside a curated mode
    // (for example, toggling BTT between Timed and Infinite mode).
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
        u8 decrementButton;
        u8 osdPosition;
        u8 osdMaxMessages;
        u8 osdBgColor;
        u8 osdBgAlpha;
        u8 osdMenuAccent;
        u8 osdInfoBgColor;
        u8 osdInfoBgAlpha;
        u8 osdColorblindMode;
        u8 osdSuggestedOsds;
        u8 offlineVersus;
        main::OsdPresetsSettings osdPresets;
        main::DrillOsdSettings drillOsds;
        main::InputViewerSettings inputViewerOpts;
    };

    inline void curatedIsolationSaveGlobalPrefs(CuratedGlobalPrefs& dst, const main::Settings& src)
    {
        dst.startOpensMenu = src.controls.startOpensMenu;
        dst.allowCodeMenu = src.controls.allowCodeMenu;
        dst.menuStyle = src.controls.menuStyle;
        dst.advanceButton = src.controls.advanceButton;
        dst.advanceDelay = src.controls.advanceDelay;
        dst.decrementButton = src.controls.decrementButton;
        dst.osdPosition = src.osd.position;
        dst.osdMaxMessages = src.osd.maxMessages;
        dst.osdBgColor = src.osd.bgColor;
        dst.osdBgAlpha = src.osd.bgAlpha;
        dst.osdMenuAccent = src.osd.menuAccent;
        dst.osdInfoBgColor = src.osd.infoBgColor;
        dst.osdInfoBgAlpha = src.osd.infoBgAlpha;
        dst.osdColorblindMode = src.osd.colorblindMode;
        dst.osdSuggestedOsds = src.osd.suggestedOsds;
        dst.offlineVersus = src.general.offlineVersus;
        dst.osdPresets = src.osdPresets;
        dst.drillOsds = src.drillOsds;
        dst.inputViewerOpts = src.inputViewerOpts;
    }

    inline void curatedIsolationApplyGlobalPrefs(main::Settings& dst, const CuratedGlobalPrefs& src)
    {
        dst.controls.startOpensMenu = src.startOpensMenu;
        dst.controls.allowCodeMenu = src.allowCodeMenu;
        dst.controls.menuStyle = src.menuStyle;
        dst.controls.advanceButton = src.advanceButton;
        dst.controls.advanceDelay = src.advanceDelay;
        dst.controls.decrementButton = src.decrementButton;
        dst.osd.position = src.osdPosition;
        dst.osd.maxMessages = src.osdMaxMessages;
        dst.osd.bgColor = src.osdBgColor;
        dst.osd.bgAlpha = src.osdBgAlpha;
        dst.osd.menuAccent = src.osdMenuAccent;
        dst.osd.infoBgColor = src.osdInfoBgColor;
        dst.osd.infoBgAlpha = src.osdInfoBgAlpha;
        dst.osd.colorblindMode = src.osdColorblindMode;
        dst.osd.suggestedOsds = src.osdSuggestedOsds;
        dst.general.offlineVersus = src.offlineVersus;
        dst.osdPresets = src.osdPresets;
        dst.drillOsds = src.drillOsds;
        dst.inputViewerOpts = src.inputViewerOpts;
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
        curatedIsolationSaveGlobalPrefs(prefs, live);
        memcpy(&live, &iso.homeSnapshot, sizeof(live));
        curatedIsolationApplyGlobalPrefs(live, prefs);
        iso.active = 0u;
        iso.allowFlags = kCuratedAllowNone;
    }
}
}
