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
        kBttPageCount = ui::pages::P_COUNT + 4,
        kBttPageScene = ui::pages::P_SCENE_VIS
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
        kCurModeCount = 18
    };

    // 1-click visual inspection presets on curated Visuals tab.
    enum BttDisplayPreset {
        kBttDispDefault = 0,
        kBttDispHitboxes = 1,
        kBttDispEnvironment = 2,
        kBttDispCustom = 3,
        kBttDispPresetCount = 4
    };

    // 22-bit allowed OSD masks per curated mode class:
    //  - Solo (14 OSDs): movement & tech OSDs only (all 8 opponent OSDs masked)
    //  - Dynamic 2P (17 OSDs): Solo14 + Shield Advantage, Hit Advantage, Combo Counter
    //  - 2P Non-Grab (21 OSDs): all 22 except Mash Out (bit 17)
    //  - All 22 OSDs (Combo Lab): 0x3FFFFFu
    enum {
        kBttAllowedOsdMask =
            ui::kSugWavedash | ui::kSugLCancel | ui::kSugLedgedashInfo | ui::kSugActOos
            | ui::kSugDashback | ui::kSugActOoLag | ui::kSugActOoAirborne | ui::kSugJumpCancel
            | ui::kSugFastfall | ui::kSugBoostGrab | ui::kSugItemThrow | ui::kSugTechTracker
            | ui::kSugRar | ui::kSugBReverse,
        kCurOsdMaskDyn2p =
            kBttAllowedOsdMask | ui::kSugFrameAdvantage | ui::kSugFrameAdvantageHit | ui::kSugComboCounter,
        kCurOsdMask2pNoGrab = ui::kOsdMaskAll & ~ui::kSugGrabBreakout,
        kCurOsdMaskAll = ui::kOsdMaskAll
    };

    TM_STATIC_ASSERT(kBttAllowedOsdMask == 0x3C3B4Fu, tm_btt_allowed_osd_mask_exact);
    TM_STATIC_ASSERT(kCurOsdMaskDyn2p == 0x3D3B7Fu, tm_cur_osd_mask_dyn2p_exact);
    TM_STATIC_ASSERT(kCurOsdMask2pNoGrab == 0x3DFFFFu, tm_cur_osd_mask_2p_nograb_exact);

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

    // Re-syncs dynamic solo/2P flags, OSD mask, D-Pad Down FA guard, and
    // Display Preset scratch for the active curated mode.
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

    // Pure preset matcher for live Settings (solo P1 or 2P bit-safe).
    u8 curatedMatchDisplayPreset(const main::Settings& s, bool solo);
    u8 bttMatchDisplayPreset(const main::Settings& s);

    // Break the Targets! compatibility wrappers (hosted on the shared engine).
    bool bttMenuInstall(const BttMenuCallbacks* callbacks, u8 rushMode, u8 camMode);
    bool bttMenuUninstall();
    void bttMenuSyncState(u8 rushMode, u8 camMode);
    bool bttMenuInstalled();
    const ui::MenuScope& bttMenuScope();
    void bttMenuClearResetConfirm();

    // Shared curated-mode boundary guard for scenarios without bespoke 4-tab menus yet.
    // Never overrides an active bespoke curated menu scope.
    void curatedGuardSet(bool active, bool hidePresetRow, bool blockDpadDownFa);
    bool curatedGuardActive();
}
}
