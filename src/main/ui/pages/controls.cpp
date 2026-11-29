#include <string.h>

#include "main/game/code_menu.h"
#include "main/lab.h"
#include "main/savestate/settings.h"
#include "main/services.h"
#include "main/storage/notice.h"
#include "main/ui/pages/page_strings.h"
#include "main/ui/pages/pages.h"
#include "shared/per_char_bests.h"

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
            drills::resetAllBests(drills::sessionIn(main::services().settings()));
        }
        static const char* const kNotices[3] = {
            "Settings reset to defaults (PBs & recordings kept)",
            "Personal Bests cleared (recordings kept)",
            "Settings & Personal Bests reset (recordings kept)"
        };
        storage::notice(storage::kNoticeOk, "%s", kNotices[idx]);
    }
#pragma dont_inline reset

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
    TM_LABELS_BEGIN(kDpadDown) TM_L("None") TM_L("Frame Advance") TM_LABELS_END
    TM_LABELS_BEGIN(kDpadLeft) TM_L("Load State") TM_L("None") TM_LABELS_END
    TM_LABELS_BEGIN(kDpadRight) TM_L("Save State") TM_L("None") TM_LABELS_END
    TM_LABELS_BEGIN(kMenuButton) TM_L("Z in Pause") TM_L("Start") TM_LABELS_END
    TM_LABELS_BEGIN(kMenuStyle) TM_L("Category Rail") TM_L("Top Tabs") TM_LABELS_END
    TM_LABELS_ASSERT(kAdvanceButton, main::kAdvanceButtonCount, tm_adv_btn_labels_match);
    TM_LABELS_ASSERT(kDecrementButton, main::kDecrementButtonCount, tm_dec_btn_labels_match);
    TM_LABELS_ASSERT(kMenuStyle, main::kMenuStyleCount, tm_menu_style_labels_match);

    static const Option kRows[] = {
        TM_CHOICE_P("Advance Button", controls.advanceButton, kAdvanceButton, main::kAdvanceButtonCount, main::kAdvanceL, NULL),
        TM_INT("Hold Repeat Delay", controls.advanceDelay, 5, 60, 30, "%df", NULL),
        TM_CHOICE_P("Rewind Button", controls.decrementButton, kDecrementButton, main::kDecrementButtonCount, main::kDecrementNone, NULL),
        TM_CHOICE_P("D-Pad Up", controls.dpadUp, kDpadUp, 2, main::kUpTaunt, NULL),
        TM_CHOICE_P("D-Pad Down", controls.dpadDown, kDpadDown, 2, main::kDownNone, NULL),
        TM_CHOICE_P("D-Pad Left", controls.dpadLeft, kDpadLeft, 2, savestate::kLeftLoadState, NULL),
        TM_CHOICE_P("D-Pad Right", controls.dpadRight, kDpadRight, 2, savestate::kRightSaveState, NULL),
        TM_CHOICE_P("Menu Open", controls.startOpensMenu, kMenuButton, 2, main::kDefaultStartOpensMenu, NULL),
        TM_TOGGLE("P+ Code Menu Shortcut", controls.allowCodeMenu, 0, game::codeMenuSync),
        TM_CHOICE_P("Menu Style", controls.menuStyle, kMenuStyle, main::kMenuStyleCount, main::kMenuStyleRail, NULL),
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
#include "main/ui/pages/page_specs_gen.h"
#undef TM_PAGE_GEN_CONTROLS
#endif
}
}
}
