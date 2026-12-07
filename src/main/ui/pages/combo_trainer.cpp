#include "main/extra.h"
#include "main/ui/pages/cpu_rows.h"
#include "main/ui/pages/page_strings.h"
#include "main/ui/pages/pages.h"

namespace tm {
namespace ui {
namespace pages {
#ifndef __MWERKS__
    TM_LABELS_BEGIN(kResetDamageMode) TM_L("Use CPU %") TM_L("Custom %") TM_LABELS_END
    TM_LABELS_ASSERT(kResetDamageMode, main::kComboDmgModeCount, tm_combo_dmg_mode_labels_match);
#endif

    static bool comboActive()
    {
        return cpuLabControl() && main::extraLoaded();
    }

    static bool comboOptionEnabled()
    {
        return comboActive() && main::settings().comboTrainer.enabled != 0;
    }

    static bool comboFixPosChildEnabled()
    {
        return comboOptionEnabled() && main::settings().comboTrainer.fixPosition != 0;
    }

    static bool comboRandGroundEnabled()
    {
        return comboFixPosChildEnabled() && main::settings().comboTrainer.randomizePosition != 0;
    }

    static bool comboDamageSourceEnabled()
    {
        return comboFixPosChildEnabled() && main::settings().comboTrainer.randomizeDamage == 0;
    }

    static bool comboFixedDmgEnabled()
    {
        return comboDamageSourceEnabled() && main::settings().comboTrainer.fixedDamageMode == main::kComboDmgCustom;
    }

#ifndef __MWERKS__
#define TM_COMBO_TOGGLE(name, f, def, en) \
    TM_ROW(::tm::ui::kKindToggle, TM_HALF(f), TM_FIELD(f), 0, 1, def, name, NULL, NULL, en)
#define TM_COMBO_INT(name, f, lo, hi, def, format, en) \
    TM_ROW(::tm::ui::kKindInt, TM_HALF(f) | TM_SIGNED(lo), TM_FIELD(f), lo, hi, def, name, format, NULL, en)

    static const Option kRows[] = {
        TM_COMBO_TOGGLE("Reset CPU Position", comboTrainer.fixPosition, 0, comboOptionEnabled),
        TM_COMBO_TOGGLE("Random Position", comboTrainer.randomizePosition, 0, comboFixPosChildEnabled),
        TM_COMBO_TOGGLE("Random On Ground", comboTrainer.randOnGround, 0, comboRandGroundEnabled),
        TM_COMBO_TOGGLE("Random Damage", comboTrainer.randomizeDamage, 0, comboFixPosChildEnabled),
        TM_ROW_CHOICE_P(0, TM_FIELD(comboTrainer.fixedDamageMode), main::kComboDmgModeCount,
                        main::kComboDmgCpu, "Reset Damage", kResetDamageMode, NULL, comboDamageSourceEnabled),
        TM_ROW(::tm::ui::kKindInt, TM_HALF(comboTrainer.fixedDamage) | ::tm::ui::kFlagHideWhenDisabled,
               TM_FIELD(comboTrainer.fixedDamage), 0, 999, 0, "Fixed Damage", "%d%%", NULL, comboFixedDmgEnabled),
        TM_COMBO_INT("Reset Delay +/-", comboTrainer.comboTimerAdjustment, -60, 60, 0, "%+df", comboFixPosChildEnabled)
    };
#undef TM_COMBO_INT
#undef TM_COMBO_TOGGLE

    TM_STATIC_ASSERT(TM_COUNT(kRows) == kComboTrainerRowCount, combo_trainer_row_count);

    extern const Page kComboTrainer = TM_PAGE("Advanced Resets", kRows);
#else
#define TM_PAGE_GEN_COMBO_TRAINER
#include "page_specs_gen.h"
#undef TM_PAGE_GEN_COMBO_TRAINER
#endif
}
}
}
