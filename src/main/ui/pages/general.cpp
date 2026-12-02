#include "main/extra.h"
#include "main/lab.h"
#include "main/savestate/settings.h"
#include "main/ui/pages/page_strings.h"
#include "main/ui/pages/pages.h"

namespace tm {
namespace ui {
namespace pages {
    static void humanPercent()
    {
        lab::applyPercent(main::kSideHuman);
    }

#ifndef __MWERKS__
    TM_LABELS_BEGIN(kInfiniteShields) TM_L("Off") TM_L("Until Hit") TM_L("On") TM_LABELS_END
    TM_LABELS_BEGIN(kCamera) TM_L("Normal") TM_L("Zoom") TM_L("Fixed") TM_LABELS_END
    TM_LABELS_BEGIN(kGameSpeed) TM_L("1x") TM_L("5/6x") TM_L("2/3x") TM_L("1/2x") TM_L("1/4x") TM_LABELS_END
    TM_LABELS_ASSERT(kInfiniteShields, 3, tm_gen_shields_match);
    TM_LABELS_ASSERT(kCamera, 3, tm_gen_camera_match);
    TM_LABELS_ASSERT(kGameSpeed, 5, tm_gen_speed_match);

    static const Option kRows[] = {
        TM_TOGGLE("Frame Advance", general.frameAdvance, 0, lab::frameAdvanceChanged),
        TM_INT("P1 Damage", general.playerPercent, 0, 999, 0, "%d%%", humanPercent),
        TM_TOGGLE("Lock P1 Damage", general.lockPlayerPercent, 0, humanPercent),
        TM_INT("P1 Load Random %", recording.randomPercent[0], 0, savestate::kMaxRandomPercent, 0, "%d%%", NULL),
        TM_CHOICE_P("P1 Infinite Shield", general.playerInfiniteShields, kInfiniteShields, 3, cpu::kShieldsUntilHit, NULL),
        TM_CHOICE_P("Game Speed", general.gameSpeed, kGameSpeed, 5, 0, NULL),
        TM_CHOICE_P("Camera", general.cameraMode, kCamera, 3, 0, NULL),
        TM_TOGGLE("Move Staling", general.moveStaling, 1, NULL),
        TM_MENU("Controls", P_CONTROLS),
        TM_ROW(::tm::ui::kKindFunc, ::tm::ui::kFlagTabsOnly, 0, 0, 0, 0, "Reset Settings", lab::g_resetLabel,
               lab::resetAllPressed, NULL),
        TM_ROW(::tm::ui::kKindFunc, ::tm::ui::kFlagTabsOnly, 0, 0, 0, 0, "Brawl Training Menu", NULL,
               lab::openTrainingMenu, NULL),
        TM_ROW(::tm::ui::kKindFunc, ::tm::ui::kFlagTabsOnly | ::tm::ui::kFlagHideWhenDisabled, 0, 0, 0, 0, "Credits",
               NULL, lab::openCreditsModal, lab::creditsModalAvailable),
        TM_ROW(::tm::ui::kKindFunc, ::tm::ui::kFlagTabsOnly, 0, 0, 0, 0, "Return to Mode Select", NULL, lab::exitMatch,
               NULL)
    };
    TM_STATIC_ASSERT(TM_COUNT(kRows) == kGeneralRowCount, general_row_count);

    extern const Page kGeneral = TM_PAGE("Lab", kRows);
#else
#define TM_PAGE_GEN_GENERAL
#include "page_specs_gen.h"
#undef TM_PAGE_GEN_GENERAL
#endif
}
}
}
