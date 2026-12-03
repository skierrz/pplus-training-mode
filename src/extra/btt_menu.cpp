#include "extra/btt_menu.h"

#include <stddef.h>
#include <string.h>

#include "main/extra.h"
#include "main/game/overlays.h"
#include "main/lab.h"
#include "main/settings.h"
#include "main/ui/lab_menu.h"

namespace tm {
namespace extra {
    namespace {
        enum {
            kBttCatCount = 5,
            kBttUtilCount = 3,
            kBttMainCount = 5,
            kBttVisCount = 16,
            kBttPrefCount = 8,
            kBttModeScratchInfinite = 2 // 0 = Timed 30s, 1 = Timed 60s, 2 = Infinite
        };

        struct RowRef {
            u8 page;
            u8 row;
        };

        static const BttMenuCallbacks* s_cb = NULL;
        static bool s_installed = false;
        static char s_resetLabel[12];
        static const ui::Page* s_pages[kBttPageCount];
        static ui::Option s_mainOpts[kBttMainCount];
        static ui::Option s_visOpts[kBttVisCount];
        static ui::Option s_prefOpts[kBttPrefCount];

        bool isInfiniteMode()
        {
            return ui::menuScratch()[ui::kBttModeScratchOffset] == kBttModeScratchInfinite;
        }

        void modeChanged()
        {
            u8 idx = ui::menuScratch()[ui::kBttModeScratchOffset];
            if (idx > 2u)
            {
                idx = 2u;
                ui::menuScratch()[ui::kBttModeScratchOffset] = idx;
            }
            if (s_cb != NULL && s_cb->onModeChanged != NULL)
            {
                s_cb->onModeChanged(static_cast<u8>(idx + 1u));
            }
        }

        void cameraChanged()
        {
            u8 cam = ui::menuScratch()[ui::kBttCameraScratchOffset] != 0u ? 1u : 0u;
            ui::menuScratch()[ui::kBttCameraScratchOffset] = cam;
            if (s_cb != NULL && s_cb->onCameraChanged != NULL)
            {
                s_cb->onCameraChanged(cam);
            }
        }

        void restartFromRow()
        {
            lab::closeMenu();
            if (s_cb != NULL && s_cb->onRestartRun != NULL)
            {
                s_cb->onRestartRun();
            }
        }

        void restartFromZ()
        {
            if (s_cb != NULL && s_cb->onRestartRun != NULL)
            {
                s_cb->onRestartRun();
            }
        }

        void clearResetConfirm()
        {
            s_resetLabel[0] = '\0';
        }

        void resetSettingsPressed()
        {
            if (s_resetLabel[0] == '\0')
            {
                strcpy(s_resetLabel, "A: Confirm");
                return;
            }
            s_resetLabel[0] = '\0';
            if (s_cb != NULL && s_cb->onResetSettings != NULL)
            {
                s_cb->onResetSettings();
            }
        }

        const char* nulStrAt(const char* p, int idx)
        {
            while (idx > 0)
            {
                while (*p++ != '\0') {}
                idx--;
            }
            return p;
        }

        TM_LABELS_BEGIN(kBttModes) TM_L("Timed 30s") TM_L("Timed 60s") TM_L("Infinite") TM_LABELS_END
        TM_LABELS_BEGIN(kBttCameras) TM_L("Targets") TM_L("Follow P1") TM_LABELS_END
        TM_LABELS_ASSERT(kBttModes, 3, tm_btt_modes_count);
        TM_LABELS_ASSERT(kBttCameras, 2, tm_btt_cameras_count);

        static const ui::Option kCustomMain[3] = {
            TM_ROW_CHOICE_P(ui::kFlagScratch, ui::kBttModeScratchOffset, 3, kBttModeScratchInfinite,
                            "Mode", kBttModes, modeChanged, NULL),
            TM_ROW_CHOICE_P(ui::kFlagScratch, ui::kBttCameraScratchOffset, 2, 0,
                            "Camera", kBttCameras, cameraChanged, NULL),
            TM_FUNC("Restart Run", restartFromRow)
        };

        static const ui::Option kCustomResetRow =
            TM_ROW(ui::kKindFunc, ui::kFlagTabsOnly, 0, 0, 0, 0, "Reset BTT Settings", s_resetLabel,
                   resetSettingsPressed, NULL);

        // Canonical (page, row) sources reused directly from match's kPages (zero
        // duplicate strings, labels, descriptions, or pointer relocations in extra).
        static const RowRef kMainSrc[2] = {
            {ui::pages::P_GENERAL, 5}, // Game Speed (Infinite only)
            {ui::pages::P_GENERAL, 0}  // Frame Advance (Infinite only)
        };

        static const RowRef kVisSrc[kBttVisCount] = {
            {ui::pages::P_DISPLAY, 1},      // Input Viewer
            {ui::pages::P_DISPLAY, 2},      // Input Mapping
            {ui::pages::P_DISPLAY, 3},      // Button Labels
            {ui::pages::P_DISPLAY, 0},      // Frame Meter
            {ui::pages::P_DISPLAY, 5},      // Hitboxes
            {ui::pages::P_DISPLAY, 6},      // Hitbox Colors
            {ui::pages::P_HUD_OVERLAYS, 0}, // P1 Overlays
            {ui::pages::P_OSD_MENU, 5},     // Overhead Timing Bar
            {ui::pages::P_OSD_MENU, 6},     // Tech Sparkle
            {ui::pages::P_OSD_MENU, 7},     // Sparkle Style
            {ui::pages::P_DISPLAY, 9},      // Boxes & Heatmap
            {ui::pages::P_DEBUG, 0},        // P1 Info Display
            {ui::pages::P_DEBUG, 5},        // Fighter Models
            {ui::pages::P_DEBUG, 6},        // Stage Model
            {ui::pages::P_DEBUG, 7},        // Effects
            {ui::pages::P_DEBUG, 4}         // Match HUD
        };

        static const RowRef kPrefSrc[kBttPrefCount] = {
            {ui::pages::P_DISPLAY, 11},  // Theme
            {ui::pages::P_CONTROLS, 8},  // Menu Style
            {ui::pages::P_CONTROLS, 3},  // D-Pad Up
            {ui::pages::P_CONTROLS, 0},  // Advance Button (Infinite only)
            {ui::pages::P_CONTROLS, 1},  // Hold Repeat Delay (Infinite only)
            {0xFFu, 0},                  // Reset BTT Settings (custom)
            {ui::pages::P_GENERAL, 11},  // Credits (Top Tabs parity)
            {ui::pages::P_GENERAL, 12}   // Return to Mode Select (Top Tabs parity)
        };

        static const ui::Page kMainPage = {"Break the Targets", s_mainOpts, kBttMainCount, {0, 0, 0}};
        static const ui::Page kVisualPage = {"Visuals", s_visOpts, kBttVisCount, {0, 0, 0}};
        static const ui::Page kPrefPage = {"Preferences", s_prefOpts, kBttPrefCount, {0, 0, 0}};

        static const u8 kCategoryPages[kBttCatCount] = {
            kBttPageMain, kBttPageVisuals, ui::pages::P_OSD_MENU, ui::pages::P_STAGE_CAST, kBttPagePrefs
        };

        static const char* const kTabLabels[kBttCatCount] = {
            "Targets", "Visuals", "OSDs", "Stage/Cast", "Prefs"
        };

        static const ui::MenuAction kRailUtils[kBttUtilCount] = {
            {"Reset BTT Settings", s_resetLabel, resetSettingsPressed},
            {"Credits", NULL, lab::openCreditsModal},
            {"Return to Mode Select", NULL, lab::exitMatch}
        };

        void populateComposedPages(const ui::Page* const* base)
        {
            for (int i = 0; i < 3; i++)
            {
                s_mainOpts[i] = kCustomMain[i];
            }
            for (int i = 0; i < 2; i++)
            {
                ui::Option o = base[kMainSrc[i].page]->options[kMainSrc[i].row];
                o.flags |= ui::kFlagHideWhenDisabled;
                o.enabled = isInfiniteMode;
                s_mainOpts[3 + i] = o;
            }
            for (int i = 0; i < kBttVisCount; i++)
            {
                s_visOpts[i] = base[kVisSrc[i].page]->options[kVisSrc[i].row];
            }
            for (int i = 0; i < kBttPrefCount; i++)
            {
                if (kPrefSrc[i].page == 0xFFu)
                {
                    s_prefOpts[i] = kCustomResetRow;
                }
                else
                {
                    ui::Option o = base[kPrefSrc[i].page]->options[kPrefSrc[i].row];
                    if (i == 3 || i == 4)
                    {
                        o.flags |= ui::kFlagHideWhenDisabled;
                        o.enabled = isInfiniteMode;
                    }
                    s_prefOpts[i] = o;
                }
            }
        }

        bool bttHideOption(u8 pageId, const ui::Option& o)
        {
            using namespace ui::pages;
            if (pageId == P_HMN_OVERLAYS)
            {
                u16 off = o.offset;
                return (o.flags & ui::kFlagScratch) == 0
                       && (off == TM_FIELD(overlay[0].groups[game::kGroupHitstun])
                           || off == TM_FIELD(overlay[0].groups[game::kGroupShieldStun])
                           || off == TM_FIELD(overlay[0].groups[game::kGroupJumps]));
            }
            if (pageId == P_COLLISION)
            {
                return (o.flags & ui::kFlagScratch) == 0 && o.offset == TM_FIELD(display.grabVisualizer);
            }
            if (pageId == P_OSD_MENU)
            {
                if (o.kind == ui::kKindMenu && o.max == P_OSD_INDIVIDUAL)
                {
                    return false;
                }
                return (o.flags & ui::kFlagScratch) != 0
                       || (o.offset != TM_FIELD(osd.position) && o.offset != TM_FIELD(osd.maxMessages));
            }
            if (pageId == P_OSD_INDIVIDUAL)
            {
                if ((o.flags & ui::kFlagScratch) != 0 || o.kind != ui::kKindToggle)
                {
                    return true;
                }
                int bit = ui::osdBitForOffset(o.offset);
                return bit < 0 || ((kBttAllowedOsdMask & (1u << bit)) == 0u);
            }
            if (pageId == P_STAGE_CAST)
            {
                if (o.kind == ui::kKindMenu && o.max == P_FIGHTER_SWAP)
                {
                    return false;
                }
                if ((o.flags & ui::kFlagScratch) != 0)
                {
                    return true;
                }
                u16 off = o.offset;
                return off != TM_FIELD(stageOptions.hazards)
                       && off != TM_FIELD(stageOptions.platformMode)
                       && off != TM_FIELD(stageOptions.fodLeft)
                       && off != TM_FIELD(stageOptions.fodRight)
                       && off != TM_FIELD(stageOptions.wolfFlashGuide);
            }
            return false;
        }

        // Single packed NUL-separated table for BTT-specific descriptions (0 pointer relocs).
        static const char kBttCustomDescs[] =
            // 0..4: Sidebar categories
            "Mode, camera, run restart, and Infinite practice tools.\0"
            "Solo P1 visual aids, overlays, hitboxes, and stage visibility.\0"
            "Position, limit, and solo movement OSD toggles (shared with Lab).\0"
            "Swap P1 fighter, adjust stage hazards/platforms, or toggle guides.\0"
            "Menu theme, layout style, D-Pad Up, and Infinite frame controls.\0"
            // 5: Reset BTT Settings
            "Reset BTT mode, camera, stage, and visual goggles (keeps Lab & PBs).\0"
            // 6..8: Tab 0 custom rows (Mode, Camera, Restart Run)
            "Timed 30s/60s chases PB scores; Infinite unlocks speed & frame tools.\0"
            "Targets frames P1 and active targets; Follow P1 uses solo 1P camera.\0"
            "Fast-reset targets, timer, and P1 spawn immediately (or press Z).\0"
            // 9: Fighter Swap warning
            "Warning: Swapping characters resets your current BTT run.\0";

        const char* bttOptionDesc(u8 pageId, u8 row, const ui::Option*)
        {
            if (pageId == 0xFFu)
            {
                if (row < kBttCatCount)
                {
                    return nulStrAt(kBttCustomDescs, row);
                }
                int u = static_cast<int>(row) - kBttCatCount;
                if (u == 0)
                {
                    return nulStrAt(kBttCustomDescs, 5);
                }
                bool hasCredits = lab::creditsModalAvailable();
                if (hasCredits && u == 1)
                {
                    return main::extraOptionDesc(ui::pages::P_COUNT, 10u);
                }
                if ((!hasCredits && u == 1) || (hasCredits && u == 2))
                {
                    return main::extraOptionDesc(ui::pages::P_COUNT, 9u);
                }
                return NULL;
            }
            if (pageId == ui::pages::P_FIGHTER_SWAP)
            {
                return nulStrAt(kBttCustomDescs, 9);
            }
            if (pageId == kBttPageMain)
            {
                if (row < 3)
                {
                    return nulStrAt(kBttCustomDescs, 6 + row);
                }
                if (row < kBttMainCount)
                {
                    return main::extraOptionDesc(kMainSrc[row - 3].page, kMainSrc[row - 3].row);
                }
                return NULL;
            }
            if (pageId == kBttPageVisuals && row < kBttVisCount)
            {
                return main::extraOptionDesc(kVisSrc[row].page, kVisSrc[row].row);
            }
            if (pageId == kBttPagePrefs && row < kBttPrefCount)
            {
                if (kPrefSrc[row].page == 0xFFu)
                {
                    return nulStrAt(kBttCustomDescs, 5);
                }
                return main::extraOptionDesc(kPrefSrc[row].page, kPrefSrc[row].row);
            }
            return NULL;
        }

        // Defense-in-depth page hide mask for non-BTT pages.
        static const u32 kBttHiddenLo =
            (1u << ui::pages::P_GENERAL) | (1u << ui::pages::P_SCENARIOS) | (1u << ui::pages::P_CPU)
            | (1u << ui::pages::P_RECORDING) | (1u << ui::pages::P_DISPLAY) | (1u << ui::pages::P_CONTROLS)
            | (1u << ui::pages::P_DEBUG) | (1u << ui::pages::P_COMBO_TRAINER) | (1u << ui::pages::P_COMBO_METERS)
            | (1u << ui::pages::P_CPU_OVERLAYS) | (1u << ui::pages::P_CPU_INFO)
            | (1u << ui::pages::P_LEDGEDASH_HUD) | (1u << ui::pages::P_OLIMAR);

        static const u32 kBttHiddenHi =
            (1u << (ui::pages::P_HUD_OVERLAYS - 32)) | (1u << (ui::pages::P_RESET_DATA - 32));

        static const ui::MenuScope kBttScope = {
            kBttHiddenLo,
            kBttHiddenHi,
            bttHideOption,
            kBttAllowedOsdMask,
            "Restart",
            restartFromZ,
            bttOptionDesc,
            clearResetConfirm,
            true,  // soloP1Values
            true,  // hideBrawlTraining
            false, // hideCredits
            true,  // directGlobalOsds (Layer-1 global OSDs directly, masked by kBttAllowedOsdMask)
            true   // blockDpadDownFa (protect PB runs from accidental D-Pad Down FA)
        };
    }

    void bttMenuSyncState(u8 rushMode, u8 camMode)
    {
        u8 idx = (rushMode >= 1u && rushMode <= 3u) ? static_cast<u8>(rushMode - 1u)
                                                    : static_cast<u8>(kBttModeScratchInfinite);
        ui::menuScratch()[ui::kBttModeScratchOffset] = idx;
        ui::menuScratch()[ui::kBttCameraScratchOffset] = camMode != 0u ? 1u : 0u;
    }

    bool bttMenuInstall(const BttMenuCallbacks* callbacks, u8 rushMode, u8 camMode)
    {
        s_cb = callbacks;
        bttMenuSyncState(rushMode, camMode);
        if (ui::labMenu().pages != s_pages)
        {
            const ui::Page* const* base = ui::labMenu().pages;
            for (int i = 0; i < ui::pages::P_COUNT; i++)
            {
                s_pages[i] = base[i];
            }
            populateComposedPages(base);
            s_pages[kBttPageMain] = &kMainPage;
            s_pages[kBttPageVisuals] = &kVisualPage;
            s_pages[kBttPagePrefs] = &kPrefPage;
        }
        bool newly = !s_installed;
        s_installed = true;
        s_resetLabel[0] = '\0';
        ui::setLabMenuPages(s_pages, kBttPageCount);
        ui::setLabMenuLayout(kBttCatCount, kCategoryPages, kTabLabels, kBttUtilCount, kRailUtils);
        ui::setMenuScope(&kBttScope);
        return newly;
    }

    bool bttMenuUninstall()
    {
        bool was = s_installed;
        s_installed = false;
        s_cb = NULL;
        s_resetLabel[0] = '\0';
        if (ui::menuScope() == &kBttScope)
        {
            ui::setMenuScope(NULL);
        }
        if (ui::labMenu().pages == s_pages)
        {
            ui::resetLabMenuLayout();
        }
        return was;
    }

    bool bttMenuInstalled()
    {
        return s_installed;
    }

    const ui::MenuScope& bttMenuScope()
    {
        return kBttScope;
    }

    void bttMenuClearResetConfirm()
    {
        clearResetConfirm();
    }
}
}
