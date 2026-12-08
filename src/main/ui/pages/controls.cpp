#include <string.h>

#include "main/extra.h"
#include "main/lab.h"
#include "main/savestate/settings.h"
#include "main/services.h"
#include "main/storage/notice.h"
#include "main/ui/pages/page_strings.h"
#include "main/ui/pages/pages.h"

namespace tm {
namespace ui {
namespace pages {
    static u8 s_resetDataArmed = 0; // 0 = idle, 1..3 = row 0..2 armed for confirm
    static char s_resetDataLabels[3][12];

    void clearResetDataConfirm()
    {
        s_resetDataArmed = 0;
        s_resetDataLabels[0][0] = '\0';
        s_resetDataLabels[1][0] = '\0';
        s_resetDataLabels[2][0] = '\0';
    }

    static bool armOrFireResetData(int idx)
    {
        if (s_resetDataArmed != static_cast<u8>(idx + 1))
        {
            clearResetDataConfirm();
            s_resetDataArmed = static_cast<u8>(idx + 1);
            strcpy(s_resetDataLabels[idx], "A: Confirm");
            return false;
        }
        clearResetDataConfirm();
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

    static void advanceButtonChanged()
    {
        main::ControlSettings& c = main::settings().controls;
        if (main::frameAdvRewindConflict(c.advanceButton, c.decrementButton))
        {
            c.decrementButton = main::kDecrementNone;
            storage::notice(storage::kNoticeOk, "Frame Rewind cleared (same button)");
        }
    }

    static u8 s_prevDecrement = main::kDecrementNone;

    static void decrementButtonChanged()
    {
        main::ControlSettings& c = main::settings().controls;
        if (main::frameAdvRewindConflict(c.advanceButton, c.decrementButton))
        {
            int dir = (c.decrementButton > s_prevDecrement
                       && !(s_prevDecrement == 0 && c.decrementButton == main::kDecrementButtonCount - 1))
                          || (s_prevDecrement == main::kDecrementButtonCount - 1 && c.decrementButton == 0)
                          ? 1
                          : -1;
            int next = (static_cast<int>(c.decrementButton) + dir + main::kDecrementButtonCount)
                       % main::kDecrementButtonCount;
            c.decrementButton = static_cast<u8>(next);
            if (main::frameAdvRewindConflict(c.advanceButton, c.decrementButton))
            {
                c.decrementButton = main::kDecrementNone;
            }
        }
        s_prevDecrement = c.decrementButton;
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
    TM_LABELS_BEGIN(kAdvanceButton) TM_L("L") TM_L("Z") TM_L("X") TM_L("Y") TM_L("R") TM_LABELS_END
    TM_LABELS_BEGIN(kDecrementButton) TM_L("None") TM_L("Z") TM_L("L") TM_L("R") TM_L("X") TM_L("Y") TM_LABELS_END
    TM_LABELS_BEGIN(kDpadUp) TM_L("Taunt") TM_L("None") TM_LABELS_END
    TM_LABELS_BEGIN(kDpadDown) TM_L("Place CPU") TM_L("Frame Advance") TM_L("None") TM_LABELS_END
    TM_LABELS_BEGIN(kDpadLeft) TM_L("Load State") TM_L("None") TM_LABELS_END
    TM_LABELS_BEGIN(kDpadRight) TM_L("Save State") TM_L("None") TM_LABELS_END
    TM_LABELS_BEGIN(kMenuStyle) TM_L("Sidebar") TM_L("Top Tabs") TM_LABELS_END
    TM_LABELS_BEGIN(kMenuAccentLabels)
        TM_L("P+ Teal") TM_L("Brawl Navy") TM_L("Subspace Violet") TM_L("Crimson Steel") TM_L("SD Custom")
    TM_LABELS_END
    TM_LABELS_ASSERT(kAdvanceButton, main::kAdvanceButtonCount, tm_adv_btn_labels_match);
    TM_LABELS_ASSERT(kDecrementButton, main::kDecrementButtonCount, tm_dec_btn_labels_match);
    TM_LABELS_ASSERT(kDpadDown, main::kDownCount, tm_dpad_down_labels_match);
    TM_LABELS_ASSERT(kMenuStyle, main::kMenuStyleCount, tm_menu_style_labels_match);
    TM_LABELS_ASSERT(kMenuAccentLabels, main::kMenuAccentCount, tm_menu_accent_labels_match);

    static const Option kRows[] = {
        TM_CHOICE_P("Frame Advance Button", controls.advanceButton, kAdvanceButton, main::kAdvanceButtonCount, main::kAdvanceL, advanceButtonChanged),
        TM_CHOICE_P("Frame Rewind Button", controls.decrementButton, kDecrementButton, main::kDecrementButtonCount, main::kDecrementNone, decrementButtonChanged),
        TM_CHOICE_P("D-Pad Up", controls.dpadUp, kDpadUp, 2, main::kUpTaunt, NULL),
        TM_CHOICE_P("D-Pad Down", controls.dpadDown, kDpadDown, main::kDownCount, main::kDownPlaceCpu, NULL),
        TM_CHOICE_P("D-Pad Left", controls.dpadLeft, kDpadLeft, 2, savestate::kLeftLoadState, NULL),
        TM_CHOICE_P("D-Pad Right", controls.dpadRight, kDpadRight, 2, savestate::kRightSaveState, NULL),
        TM_CHOICE_P("Menu Style", controls.menuStyle, kMenuStyle, main::kMenuStyleCount, main::kMenuStyleRail, NULL),
        TM_CHOICE_P("Menu Accent", osd.menuAccent, kMenuAccentLabels, main::kMenuAccentCount, main::kMenuAccentTeal, NULL),
        TM_TOGGLE("Skip Ready... Go!", controls.skipReadyGo, 0, NULL),
        TM_TOGGLE("Replay Takeover", controls.replayTakeover, 0, NULL),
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
