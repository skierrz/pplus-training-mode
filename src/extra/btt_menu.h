#pragma once

#include <types.h>

#include "main/ui/menu.h"
#include "main/ui/pages/pages.h"
#include "main/ui/suggested_osds.h"

// Curated 4-category Break the Targets! (BTT) pause menu hosted in extra so
// match stays lean and zero Home Lab / gen_page_strings ABI bytes change.
// Zero Brawl headers so host tests compile and exercise the exact production
// menu tables, visibility filters, display presets, descriptions, and callbacks.
namespace tm {
namespace extra {
    enum BttPageId {
        kBttPageMain = ui::pages::P_COUNT,
        kBttPageVisuals = ui::pages::P_COUNT + 1,
        kBttPagePrefs = ui::pages::P_COUNT + 2,
        kBttPageScene = ui::pages::P_COUNT + 3,
        kBttPageCount = ui::pages::P_COUNT + 4
    };

    TM_STATIC_ASSERT(kBttPageCount <= ui::kMaxPages, tm_btt_pages_fit_menu_state);

    // 1-click visual inspection presets on BTT Visuals.
    enum BttDisplayPreset {
        kBttDispDefault = 0,
        kBttDispHitboxes = 1,
        kBttDispEnvironment = 2,
        kBttDispCustom = 3,
        kBttDispPresetCount = 4
    };

    // 14 solo movement & tech OSDs permitted in Break the Targets!
    // (All 8 opponent-dependent OSDs stay hidden and masked from firing without
    // modifying Home Lab's saved opponent OSD bits.)
    enum {
        kBttAllowedOsdMask =
            ui::kSugWavedash | ui::kSugLCancel | ui::kSugLedgedashInfo | ui::kSugActOos
            | ui::kSugDashback | ui::kSugActOoLag | ui::kSugActOoAirborne | ui::kSugJumpCancel
            | ui::kSugFastfall | ui::kSugBoostGrab | ui::kSugItemThrow | ui::kSugTechTracker
            | ui::kSugRar | ui::kSugBReverse
    };

    TM_STATIC_ASSERT(kBttAllowedOsdMask == 0x3C3B4Fu, tm_btt_allowed_osd_mask_exact);

    struct BttMenuCallbacks {
        void (*onModeChanged)(u8 rushMode);   // 1 = Timed 30s, 2 = Timed 60s, 3 = Infinite
        void (*onCameraChanged)(u8 camMode);  // 0 = Targets, 1 = Follow P1
        void (*onRestartRun)();               // fast in-place restart (no Ready... Go!)
        void (*onResetSettings)();            // scoped BTT reset (keeps Home Lab & PBs)
    };

    // Installs the 4-category BTT menu layout, extra page slots, and MenuScope.
    // Returns true if transitioned from uninstalled -> installed.
    bool bttMenuInstall(const BttMenuCallbacks* callbacks, u8 rushMode, u8 camMode);

    // Restores the standard 7-category Home Lab menu layout and clears MenuScope
    // if BTT currently owns it. Returns true if uninstalled.
    bool bttMenuUninstall();

    // Keeps BTT's Mode, Camera, and Display Preset scratch rows synced.
    void bttMenuSyncState(u8 rushMode, u8 camMode);

    // Pure preset matcher for live Settings (solo P1 bit-safe).
    u8 bttMatchDisplayPreset(const main::Settings& s);

    bool bttMenuInstalled();
    const ui::MenuScope& bttMenuScope();
    void bttMenuClearResetConfirm();

    // Shared curated-mode boundary guard for Skill Drills (1..15) and
    // Boot-Menu-launched Scenarios before bespoke curated menus replace them.
    // Never overrides an active BTT menu scope.
    void curatedGuardSet(bool active, bool hidePresetRow, bool blockDpadDownFa);
    bool curatedGuardActive();
}
}
