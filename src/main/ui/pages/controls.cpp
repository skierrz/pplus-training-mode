#include <string.h>

#include "main/extra.h"
#include "main/lab.h"
#include "main/savestate/settings.h"
#include "main/services.h"
#include "main/storage/notice.h"
#include "main/ui/pages/page_strings.h"
#include "main/ui/pages/pages.h"
#include "shared/game/menu_sound.h"
#include "shared/game/name_tags.h"

namespace tm {
namespace ui {
namespace pages {
    static u8 s_resetDataArmed = 0; // 0 = idle, 1..3 = row 0..2 armed for confirm
    static char s_resetDataLabels[3][12];

    void clearResetDataConfirmOnly()
    {
        s_resetDataArmed = 0;
        s_resetDataLabels[0][0] = '\0';
        s_resetDataLabels[1][0] = '\0';
        s_resetDataLabels[2][0] = '\0';
    }

    void clearResetDataConfirm()
    {
        clearResetDataConfirmOnly();
        clearCounterPoolConfirm();
    }

    static bool armOrFireResetData(int idx)
    {
        if (s_resetDataArmed != static_cast<u8>(idx + 1))
        {
            clearResetDataConfirmOnly();
            s_resetDataArmed = static_cast<u8>(idx + 1);
            strcpy(s_resetDataLabels[idx], "A: Confirm");
            return false;
        }
        clearResetDataConfirmOnly();
        return true;
    }

#pragma dont_inline on
    static void runResetDataAction(int idx)
    {
        if (!armOrFireResetData(idx))
        {
            return;
        }
        if (idx != 1)
        {
            lab::resetLabSettings();
        }
        if (idx != 0)
        {
            main::extraResetAllBests();
        }
        static const char* const kNotices[3] = {
            "Settings reset to defaults (PBs & recordings kept)",
            "Personal Bests cleared (recordings kept)",
            "Settings & Personal Bests reset (recordings kept)"
        };
        storage::notice(storage::kNoticeOk, "%s", kNotices[idx]);
    }
#pragma dont_inline reset

    static bool advanceButtonGate()
    {
        menuScratch()[kCtrlAdvScratchOffset] =
            main::advanceButtonStoredToUi(main::settings().controls.advanceButton);
        return true;
    }

    static void advanceButtonChanged()
    {
        main::ControlSettings& c = main::settings().controls;
        c.advanceButton = main::advanceButtonUiToStored(menuScratch()[kCtrlAdvScratchOffset]);
        if (main::frameAdvRewindConflict(c.advanceButton, c.rewindButton))
        {
            c.rewindButton = main::kRewindNone;
            menuScratch()[kCtrlRewindScratchOffset] = 0u;
            if (!menuResettingDefaults())
            {
                storage::notice(storage::kNoticeOk, "Frame Rewind cleared (same button)");
            }
        }
    }

    static bool rewindButtonGate()
    {
        menuScratch()[kCtrlRewindScratchOffset] =
            main::rewindButtonStoredToUi(main::settings().controls.rewindButton);
        return true;
    }

    static void rewindButtonChanged()
    {
        main::ControlSettings& c = main::settings().controls;
        u8 next = main::rewindButtonUiToStored(menuScratch()[kCtrlRewindScratchOffset]);
        if (main::frameAdvRewindConflict(c.advanceButton, next))
        {
            next = main::kRewindNone;
            menuScratch()[kCtrlRewindScratchOffset] = 0u;
        }
        c.rewindButton = next;
    }

    static void drillSuccessSoundChanged()
    {
        int id = -1;
        float vol = 1.0f;
        if (game::drillSuccessCueSpec(main::settings().controls.drillSuccessSound, id, vol))
        {
            ui::auditionAudioCueStyled(id, vol, 0);
        }
    }

    static void drillMissSoundChanged()
    {
        int id = -1;
        int autoStop = 0;
        if (game::drillMissCueSpec(main::settings().controls.drillMissSound, id, autoStop))
        {
            ui::auditionAudioCueStyled(id, 1.0f, autoStop);
        }
    }

    static bool takeoverControlsGate()
    {
        menuScratch()[kReplayControlsScratchOffset] = static_cast<u8>(
            game::tags::findIndex(game::tags::liveRecords(), main::settings().replayControls.tag));
        return true;
    }

    static void takeoverControlsChanged()
    {
        u8 idx = menuScratch()[kReplayControlsScratchOffset];
        u16* dst = main::settings().replayControls.tag;
        const u8* rec = game::tags::recordAtIndex(game::tags::liveRecords(), static_cast<int>(idx));
        if (rec != NULL)
        {
            game::tags::nameOf(rec, dst);
        }
        else
        {
            memset(dst, 0, sizeof(main::settings().replayControls.tag));
        }
    }

    static void resetSettingsOnlyPressed()
    {
        runResetDataAction(0);
    }

    static void resetBestsOnlyPressed()
    {
        runResetDataAction(1);
    }

    static void resetAllDataPressed()
    {
        runResetDataAction(2);
    }

#ifndef __MWERKS__
    TM_LABELS_BEGIN(kAdvanceButton) TM_L("L") TM_L("R") TM_L("Z") TM_L("X") TM_L("Y") TM_LABELS_END
    TM_LABELS_BEGIN(kRewindButton) TM_L("Off") TM_L("L") TM_L("R") TM_L("Z") TM_L("X") TM_L("Y") TM_LABELS_END
    TM_LABELS_BEGIN(kDpadUp) TM_L("Taunt") TM_L("None") TM_L("Give Item") TM_L("Random CPU") TM_LABELS_END
    TM_LABELS_BEGIN(kDpadDown) TM_L("Place CPU") TM_L("Frame Advance") TM_L("None") TM_L("Give Item") TM_L("Random CPU") TM_LABELS_END
    TM_LABELS_BEGIN(kDpadLeft) TM_L("Load State") TM_L("None") TM_LABELS_END
    TM_LABELS_BEGIN(kDpadRight) TM_L("Save State") TM_L("None") TM_LABELS_END
    TM_LABELS_BEGIN(kMenuStyle) TM_L("Sidebar") TM_L("Top Tabs") TM_LABELS_END
    TM_LABELS_BEGIN(kMenuAccentLabels)
        TM_L("P+ Teal") TM_L("Brawl Navy") TM_L("Subspace Violet") TM_L("Crimson Steel") TM_L("SD Custom")
    TM_LABELS_END
    TM_LABELS_BEGIN(kDrillSuccessSfx)
        TM_L("Off") TM_L("Confirm") TM_L("Chime") TM_L("Clang") TM_L("Snap")
    TM_LABELS_END
    TM_LABELS_BEGIN(kDrillMissSfx)
        TM_L("Off") TM_L("Beep") TM_L("Tick") TM_L("Buzz")
    TM_LABELS_END
    TM_LABELS_BEGIN(kTakeoverCtrlFallback)
        TM_L("From Replay")
    TM_LABELS_END
    TM_LABELS_ASSERT(kAdvanceButton, main::kAdvanceButtonCount, tm_adv_btn_labels_match);
    TM_LABELS_ASSERT(kRewindButton, main::kRewindButtonCount, tm_dec_btn_labels_match);
    TM_LABELS_ASSERT(kDpadUp, main::kUpCount, tm_dpad_up_labels_match);
    TM_LABELS_ASSERT(kDpadDown, main::kDownCount, tm_dpad_down_labels_match);
    TM_LABELS_ASSERT(kMenuStyle, main::kMenuStyleCount, tm_menu_style_labels_match);
    TM_LABELS_ASSERT(kMenuAccentLabels, main::kMenuAccentCount, tm_menu_accent_labels_match);
    TM_LABELS_ASSERT(kDrillSuccessSfx, game::kDrillSfxSuccessCount, tm_drill_succ_sfx_labels_match);
    TM_LABELS_ASSERT(kDrillMissSfx, game::kDrillSfxMissCount, tm_drill_miss_sfx_labels_match);

    static const Option kRows[] = {
        TM_ROW_CHOICE_P(::tm::ui::kFlagScratch, kCtrlAdvScratchOffset, main::kAdvanceButtonCount, 0,
                        "Frame Advance Button", kAdvanceButton, advanceButtonChanged, advanceButtonGate),
        TM_ROW_CHOICE_P(::tm::ui::kFlagScratch, kCtrlRewindScratchOffset, main::kRewindButtonCount, 0,
                        "Frame Rewind Button", kRewindButton, rewindButtonChanged, rewindButtonGate),
        TM_CHOICE_P("D-Pad Up", controls.dpadUp, kDpadUp, main::kUpCount, main::kUpTaunt, NULL),
        TM_CHOICE_P("D-Pad Down", controls.dpadDown, kDpadDown, main::kDownCount, main::kDownPlaceCpu, NULL),
        TM_CHOICE_P("D-Pad Left", controls.dpadLeft, kDpadLeft, 2, savestate::kLeftLoadState, NULL),
        TM_CHOICE_P("D-Pad Right", controls.dpadRight, kDpadRight, 2, savestate::kRightSaveState, NULL),
        TM_CHOICE_P("Menu Style", controls.menuStyle, kMenuStyle, main::kMenuStyleCount, main::kMenuStyleRail, NULL),
        TM_CHOICE_P("Menu Accent", osd.menuAccent, kMenuAccentLabels, main::kMenuAccentCount, main::kMenuAccentTeal, NULL),
        TM_CHOICE_P("Drill Success Sound", controls.drillSuccessSound, kDrillSuccessSfx, game::kDrillSfxSuccessCount, game::kDrillSfxSuccessConfirm, drillSuccessSoundChanged),
        TM_CHOICE_P("Drill Miss Sound", controls.drillMissSound, kDrillMissSfx, game::kDrillSfxMissCount, game::kDrillSfxMissBeep, drillMissSoundChanged),
        TM_TOGGLE("Skip Ready... Go!", controls.skipReadyGo, 0, NULL),
        TM_TOGGLE("Replay Takeover", controls.replayTakeover, 1, NULL),
        TM_ROW_CHOICE_P(::tm::ui::kFlagScratch, kReplayControlsScratchOffset, 1, 0,
                        "Takeover Controls", kTakeoverCtrlFallback, takeoverControlsChanged, takeoverControlsGate),
        TM_TOGGLE("Hide Short Replays", controls.hideShortReplays, 1, NULL),
        TM_TOGGLE("Snapback Filter", controls.snapbackFilter, 0, NULL),
        TM_TOGGLE("Offline VS Displays", general.offlineVersus, 0, NULL),
        TM_TOGGLE("Allow P+ Code Menu", controls.allowCodeMenu, 0, main::extraCodeMenuSync),
        TM_MENU("Reset Data", P_RESET_DATA)
    };

    static const Option kResetRows[] = {
        TM_ROW(ui::kKindFunc, 0, 0, 0, 0, 0, "Reset Settings", s_resetDataLabels[0], resetSettingsOnlyPressed, NULL),
        TM_ROW(ui::kKindFunc, 0, 0, 0, 0, 0, "Reset Personal Bests", s_resetDataLabels[1], resetBestsOnlyPressed, NULL),
        TM_ROW(ui::kKindFunc, 0, 0, 0, 0, 0, "Reset All P+TMM Data", s_resetDataLabels[2], resetAllDataPressed, NULL)
    };
    TM_STATIC_ASSERT(TM_COUNT(kRows) + TM_COUNT(kResetRows) == kControlsRowCount, controls_row_count);

    extern const Page kControls = TM_PAGE("Controls", kRows);
    extern const Page kResetData = TM_PAGE("Reset Data", kResetRows);
#else
#define TM_PAGE_GEN_CONTROLS
#include "page_specs_gen.h"
#undef TM_PAGE_GEN_CONTROLS
#endif
}
}
}
