#include "main/extra.h"
#include "main/ui/pages/cpu_rows.h"
#include "main/ui/pages/page_strings.h"
#include "main/ui/pages/pages.h"

namespace tm {
namespace ui {
namespace pages {
#ifndef __MWERKS__
    TM_LABELS_BEGIN(kResetTargets) TM_L("P1 + CPU") TM_L("CPU Only") TM_L("Savestate") TM_LABELS_END
    TM_LABELS_ASSERT(kResetTargets, main::kComboResetTargetCount, tm_combo_reset_target_labels_match);
    TM_LABELS_BEGIN(kResetDamageMode) TM_L("Use CPU %") TM_L("Custom %") TM_LABELS_END
    TM_LABELS_ASSERT(kResetDamageMode, main::kComboDmgModeCount, tm_combo_dmg_mode_labels_match);
    TM_LABELS_BEGIN(kResetDelays) TM_L("Instant") TM_L("15f") TM_L("30f") TM_L("45f") TM_L("60f") TM_LABELS_END
    TM_LABELS_ASSERT(kResetDelays, main::kComboDelayCount, tm_combo_delay_labels_match);
    TM_LABELS_BEGIN(kPostEscapes) TM_L("Dodge") TM_L("Jump Out") TM_L("Counter") TM_L("Custom Pool") TM_L("None") TM_LABELS_END
    TM_LABELS_ASSERT(kPostEscapes, main::kComboEscapeCount, tm_combo_escape_labels_match);
    TM_LABELS_BEGIN(kRecMixups) TM_L("Mixed") TM_L("Low (Sweetspot)") TM_L("High") TM_L("Direct") TM_LABELS_END
    TM_LABELS_ASSERT(kRecMixups, main::kRecMixupCount, tm_rec_mixup_labels_match);
#endif

    static bool comboActive()
    {
        return cpuLabControl() && main::extraLoaded();
    }

    static bool comboOptionEnabled()
    {
        return comboActive() && main::settings().comboTrainer.enabled != 0;
    }

    static bool comboAnyResetEnabled()
    {
        const main::ComboTrainerSettings& c = main::settings().comboTrainer;
        return comboOptionEnabled() && (c.fixPosition != 0 || c.recoveryTrainer != 0);
    }

    static bool comboFixPosEligible()
    {
        return comboOptionEnabled() && main::settings().comboTrainer.recoveryTrainer == 0;
    }

    static bool comboFixPosChildEnabled()
    {
        const main::ComboTrainerSettings& c = main::settings().comboTrainer;
        return comboFixPosEligible() && c.fixPosition != 0;
    }

    static bool comboRandGroundEnabled()
    {
        return comboFixPosChildEnabled() && main::settings().comboTrainer.randomizePosition != 0;
    }

    static bool comboDamageSourceEnabled()
    {
        return comboAnyResetEnabled() && main::settings().comboTrainer.randomizeDamage == 0;
    }

    static bool comboFixedDmgEnabled()
    {
        return comboDamageSourceEnabled() && main::settings().comboTrainer.fixedDamageMode == main::kComboDmgCustom;
    }

    static bool comboRecChildEnabled()
    {
        return comboOptionEnabled() && main::settings().comboTrainer.recoveryTrainer != 0;
    }

#ifndef __MWERKS__
#define TM_COMBO_TOGGLE(name, f, def, en) \
    TM_ROW(::tm::ui::kKindToggle, TM_HALF(f), TM_FIELD(f), 0, 1, def, name, NULL, NULL, en)
#define TM_COMBO_INT(name, f, lo, hi, def, format, en) \
    TM_ROW(::tm::ui::kKindInt, TM_HALF(f) | TM_SIGNED(lo), TM_FIELD(f), lo, hi, def, name, format, NULL, en)
#define TM_COMBO_BIT(name, f, bit) \
    TM_ROW(::tm::ui::kKindToggle, ::tm::ui::kFlagBit, TM_FIELD(f), (bit), 1, 0, name, NULL, NULL, main::extraLoaded)

    static const Option kRows[] = {
        TM_COMBO_TOGGLE("Enabled", comboTrainer.enabled, 0, comboActive),
        TM_COMBO_TOGGLE("Reset CPU Position", comboTrainer.fixPosition, 0, comboFixPosEligible),
        TM_ROW_CHOICE_P(0, TM_FIELD(comboTrainer.resetTarget), main::kComboResetTargetCount,
                        main::kComboResetBoth, "Reset Target", kResetTargets, NULL, comboFixPosChildEnabled),
        TM_ROW_CHOICE_P(0, TM_FIELD(comboTrainer.resetDelay), main::kComboDelayCount,
                        main::kComboDelay30, "Reset Delay", kResetDelays, NULL, comboFixPosChildEnabled),
        TM_ROW_CHOICE_P(0, TM_FIELD(comboTrainer.postHitstunEscape), main::kComboEscapeCount,
                        main::kComboEscapeDodge, "Combo Escape", kPostEscapes, NULL, comboFixPosChildEnabled),
        TM_MENU_IF("DI & SDI", P_CPU_DI, comboFixPosChildEnabled),
        TM_COMBO_TOGGLE("Random Position", comboTrainer.randomizePosition, 0, comboFixPosChildEnabled),
        TM_COMBO_TOGGLE("Random On Ground", comboTrainer.randOnGround, 0, comboRandGroundEnabled),
        TM_COMBO_TOGGLE("Random Damage", comboTrainer.randomizeDamage, 0, comboAnyResetEnabled),
        TM_ROW_CHOICE_P(0, TM_FIELD(comboTrainer.fixedDamageMode), main::kComboDmgModeCount,
                        main::kComboDmgCpu, "Reset Damage", kResetDamageMode, NULL, comboDamageSourceEnabled),
        TM_ROW(::tm::ui::kKindInt, TM_HALF(comboTrainer.fixedDamage) | ::tm::ui::kFlagHideWhenDisabled,
               TM_FIELD(comboTrainer.fixedDamage), 0, 999, 0, "Fixed Damage", "%d%%", NULL, comboFixedDmgEnabled),
        TM_COMBO_INT("Reset Delay +/-", comboTrainer.comboTimerAdjustment, -60, 60, 0, "%+df", comboFixPosChildEnabled),
        TM_COMBO_TOGGLE("Recovery Trainer", comboTrainer.recoveryTrainer, 0, comboOptionEnabled),
        TM_ROW_CHOICE_P(::tm::ui::kFlagHideWhenDisabled, TM_FIELD(comboTrainer.recoveryMixup), main::kRecMixupCount,
                        main::kRecMixupMixed, "Recovery Mixup", kRecMixups, NULL, comboRecChildEnabled)
    };

    static const Option kMeterRows[] = {
        TM_COMBO_BIT("Hitlag", comboTrainer.enabledMeters, main::kMeterHitlag),
        TM_COMBO_BIT("Hitstun", comboTrainer.enabledMeters, main::kMeterHitstun),
        TM_COMBO_BIT("Shieldstun", comboTrainer.enabledMeters, main::kMeterShieldstun),
        TM_COMBO_BIT("DI Ring", comboTrainer.enabledMeters, main::kMeterDi),
        TM_COMBO_BIT("IASA", comboTrainer.enabledMeters, main::kMeterIasa),
        TM_COMBO_BIT("Ledge Invincibility", comboTrainer.enabledMeters, main::kMeterLedgeIntang),
        TM_COMBO_BIT("Invincibility", comboTrainer.enabledMeters, main::kMeterIntang)
    };

#undef TM_COMBO_TOGGLE
#undef TM_COMBO_INT
#undef TM_COMBO_BIT
    TM_STATIC_ASSERT(TM_COUNT(kRows) + TM_COUNT(kMeterRows) == kComboTrainerRowCount, combo_trainer_row_count);

    extern const Page kComboTrainer = TM_PAGE("Combo Trainer", kRows);
    extern const Page kComboMeters = TM_PAGE("Floating Meters", kMeterRows);
#else
#define TM_PAGE_GEN_COMBO_TRAINER
#include "main/ui/pages/page_specs_gen.h"
#undef TM_PAGE_GEN_COMBO_TRAINER
#endif
}
}
}
