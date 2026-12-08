#pragma once

#include <types.h>

#include "main/ui/menu.h"
#include "main/ui/pages/pages.h"
#include "main/ui/suggested_osds.h"

// Shared data-driven 4-category curated pause menu engine hosted in extra so
// match stays lean and zero Home Lab / gen_page_strings ABI bytes change.
// Every curated mode shares a 48-byte zero-relocation CuratedModeDesc table
// with 4 consistent tabs ([Mode] | Visuals | OSDs | Prefs), optional overflow
// subpage, dynamic solo/2P visuals/OSDs, and scoped reset isolation.
// Zero Brawl headers so host tests compile and exercise the exact production
// menu tables, visibility filters, display presets, descriptions, and callbacks.
namespace tm {
namespace extra {
    enum BttPageId {
        kBttPageMain = ui::pages::P_COUNT,
        kBttPageVisuals = ui::pages::P_COUNT + 1,
        kBttPagePrefs = ui::pages::P_COUNT + 2,
        kCurPageSub = ui::pages::P_COUNT + 3,
        kBttPageCount = ui::pages::P_COUNT + 4
    };

    TM_STATIC_ASSERT(kBttPageCount <= ui::kMaxPages, tm_btt_pages_fit_menu_state);

    enum CuratedModeId {
        kCurModeNone = 0,
        kCurModeBtt = 1,
        kCurModeLedgedash = 2,
        kCurModeWavedash = 3,
        kCurModeLCancel = 4,
        kCurModeHoverFloat = 5,
        kCurModePowershield = 6,
        kCurModeComboLab = 7,
        kCurModeTechchase = 8,
        kCurModeEdgeguard = 9,
        kCurModeSdi = 10,
        kCurModeLedgetech = 11,
        kCurModeSlideOff = 12,
        kCurModeCc = 13,
        kCurModeShieldDrop = 14,
        kCurModeShieldPressure = 15,
        kCurModeGrabDefense = 16,
        kCurModeFootstoolAgt = 17,
        kCurModeItemTraining = 18,
        kCurModeCount = 19
    };

    // Tight per-mode allowed OSD bitmasks (Combo Summary bit 16 excluded everywhere).
    enum {
        kOsdMaskBtt =
            ui::kSugWavedash | ui::kSugLCancel | ui::kSugLedgedashInfo | ui::kSugDashback
            | ui::kSugActOoLag | ui::kSugActOoAirborne | ui::kSugJumpCancel | ui::kSugFastfall
            | ui::kSugBoostGrab | ui::kSugTechTracker | ui::kSugRar | ui::kSugBReverse,
        kBttAllowedOsdMask = kOsdMaskBtt,
        kOsdMaskLedgedash =
            ui::kSugLedgedashInfo | ui::kSugWavedash | ui::kSugActOoLag | ui::kSugActOoAirborne
            | ui::kSugFastfall | ui::kSugTechTracker,
        kOsdMaskWavedash =
            ui::kSugWavedash | ui::kSugDashback | ui::kSugActOoLag | ui::kSugActOoAirborne
            | ui::kSugJumpCancel | ui::kSugFastfall | ui::kSugRar | ui::kSugTechTracker,
        kOsdMaskLCancelSolo =
            ui::kSugLCancel | ui::kSugFastfall | ui::kSugActOoLag | ui::kSugActOoAirborne
            | ui::kSugWavedash | ui::kSugTechTracker,
        kOsdMaskLCancel2p = kOsdMaskLCancelSolo | ui::kSugFrameAdvantage | ui::kSugFrameAdvantageHit,
        kOsdMaskPowershield =
            ui::kSugPowershield | ui::kSugActOos | ui::kSugFrameAdvantage | ui::kSugWavedash
            | ui::kSugJumpCancel | ui::kSugActOoLag | ui::kSugTechTracker,
        kOsdMaskFootstool =
            ui::kSugActOoLag | ui::kSugActOoAirborne | ui::kSugFastfall | ui::kSugWavedash
            | ui::kSugJumpCancel | ui::kSugTechTracker,
        kOsdMaskItemTraining =
            ui::kSugItemThrow | ui::kSugWavedash | ui::kSugLCancel | ui::kSugFastfall
            | ui::kSugActOoLag | ui::kSugActOoAirborne | ui::kSugTechTracker,
        kOsdMaskTechchase =
            ui::kSugLockoutTimers | ui::kSugDashback | ui::kSugWavedash | ui::kSugLCancel
            | ui::kSugActOoLag | ui::kSugFrameAdvantageHit | ui::kSugJumpCancel | ui::kSugRar
            | ui::kSugTechTracker,
        kOsdMaskEdgeguard =
            ui::kSugLedgedashInfo | ui::kSugLCancel | ui::kSugWavedash | ui::kSugFastfall
            | ui::kSugActOoLag | ui::kSugActOoAirborne | ui::kSugFrameAdvantageHit | ui::kSugTechTracker,
        kOsdMaskSdi =
            ui::kSugSdi | ui::kSugActOoHitstun | ui::kSugLockoutTimers | ui::kSugActOoLag,
        kOsdMaskLedgetech =
            ui::kSugSdi | ui::kSugLockoutTimers | ui::kSugActOoHitstun | ui::kSugLedgedashInfo
            | ui::kSugActOoLag,
        kOsdMaskSlideOff =
            ui::kSugSdi | ui::kSugActOoHitstun | ui::kSugActOoLag | ui::kSugActOoAirborne | ui::kSugWavedash,
        kOsdMaskCc =
            ui::kSugSdi | ui::kSugActOoHitstun | ui::kSugActOoLag | ui::kSugFrameAdvantageHit
            | ui::kSugFrameAdvantage | ui::kSugWavedash,
        kOsdMaskShieldDrop =
            ui::kSugActOos | ui::kSugFrameAdvantage | ui::kSugLCancel | ui::kSugFastfall
            | ui::kSugWavedash | ui::kSugActOoLag | ui::kSugActOoAirborne | ui::kSugTechTracker,
        kOsdMaskShieldPressure =
            ui::kSugFrameAdvantage | ui::kSugFrameAdvantageHit | ui::kSugActOos | ui::kSugLCancel
            | ui::kSugFastfall | ui::kSugWavedash | ui::kSugPowershield | ui::kSugActOoLag
            | ui::kSugTechTracker,
        kOsdMaskGrabDefense =
            ui::kSugGrabBreakout | ui::kSugSdi | ui::kSugActOoHitstun | ui::kSugActOoLag
            | ui::kSugJumpCancel | ui::kSugBoostGrab,
        kCurOsdMaskAll = ui::kOsdMaskAll & ~ui::kSugComboCounter
    };

    struct BttMenuCallbacks {
        void (*onModeChanged)(u8 rushMode);   // 1 = Timed 30s, 2 = Timed 60s, 3 = Infinite
        void (*onCameraChanged)(u8 camMode);  // 0 = Targets, 1 = Follow P1
        void (*onRestartRun)();               // fast in-place restart (no Ready... Go!)
        void (*onResetSettings)();            // scoped BTT reset (keeps Home Lab & PBs)
    };

    struct CuratedModeCallbacks {
        void (*onRestartRun)();    // Tab-0 Restart row & Z quick-restart
        void (*onResetSettings)(); // 2-tap Reset <Mode> Settings (keeps Home Lab & PBs)
        void (*onPsMoveChanged)(); // Powershield CPU Movement scratch change
        bool (*isCanonicalCpuLoaded)(); // optional: true if live CPU matches canonical preset
    };

    // Installs a bespoke 4-tab curated menu for any CuratedModeId (1..kCurModeCount-1).
    // Returns true if transitioned into a newly installed mode.
    bool curatedMenuInstall(u8 modeId, const CuratedModeCallbacks* callbacks);

    // Restores the standard 7-category Home Lab menu layout and clears MenuScope
    // if a curated mode currently owns it. Returns true if uninstalled.
    bool curatedMenuUninstall();

    // Re-syncs dynamic solo/2P flags, OSD mask, and D-Pad Down FA guard for the active curated mode.
    void curatedMenuSyncDynamic();

    // Returns the active CuratedModeId (kCurModeNone when Home Lab is active).
    u8 curatedMenuActiveMode();

    // Computes CuratedAllowFlag bitmask for a curated mode (freeMode = Free/Infinite).
    u32 curatedMenuIsolationAllow(u8 modeId, bool freeMode);
    bool curatedMenuBlocksSavestates(u8 modeId);
    bool curatedMenuSanitizesCpuOnInit(u8 modeId);

    // Maps active Skill Drill (1..5) or Scenario (1..10) to a CuratedModeId (0 if none).
    u8 curatedModeForDrill(u8 drillId);
    u8 curatedModeForScenario(u8 scenarioId);

    // Break the Targets! compatibility wrappers (hosted on the shared engine).
    bool bttMenuInstall(const BttMenuCallbacks* callbacks, u8 rushMode, u8 camMode);
    bool bttMenuUninstall();
    void bttMenuSyncState(u8 rushMode, u8 camMode);
    bool bttMenuInstalled();
    const ui::MenuScope& bttMenuScope();
    void bttMenuClearResetConfirm();
}
}
