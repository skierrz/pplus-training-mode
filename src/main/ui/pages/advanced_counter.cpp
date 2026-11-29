#include "main/cpu/options.h"
#include "main/ui/pages/cpu_rows.h"
#include "main/ui/pages/page_strings.h"
#include "main/ui/pages/pages.h"

namespace tm {
namespace ui {
namespace pages {
    enum { kLogicCount = 3 };
#ifndef __MWERKS__
    TM_LABELS_BEGIN(kLogic) TM_L("Default") TM_L("Off") TM_L("Custom") TM_LABELS_END
    TM_LABELS_ASSERT(kLogic, kLogicCount, tm_adv_logic_labels_match);
#endif

    static void hitChanged()
    {
        cpu::advancedHitChanged();
    }

    static void valueChanged()
    {
        cpu::advancedValueChanged();
    }

    static bool custom()
    {
        return counterLabels() && main::settings().cpu.options.advLogic == cpu::kLogicCustom;
    }

#ifndef __MWERKS__
#define TM_ADV_CHOICE(name, f, labels, count, def) \
    TM_ROW_CHOICE_P(0, TM_FIELD(f), count, def, name, labels, valueChanged, custom)
#define TM_ADV_DELAY(name, f) \
    TM_ROW(::tm::ui::kKindInt, 0, TM_FIELD(f), 0, 99, 0, name, "%df", valueChanged, custom)

    static const Option kRows[] = {
        TM_ROW(::tm::ui::kKindInt, 0, TM_FIELD(cpu.options.advHit), 1, cpu::kAdvancedHits, 1, "Hit Index", "%d",
               hitChanged, cpuLabControl),
        TM_ROW_CHOICE_P(0, TM_FIELD(cpu.options.advLogic), kLogicCount, 0, "Hit Rule",
                        kLogic, valueChanged, cpuLabControl),
        TM_ADV_CHOICE("Ground Action", cpu.options.advGround, kCounterGround, kCounterGroundSize, 1),
        TM_ROW_CHOICE_P(0, TM_FIELD(cpu.options.advAir), kCounterAirSize, 4, "Air Action",
                        kCounterAir, valueChanged, custom),
        TM_ADV_CHOICE("Shield Action", cpu.options.advShield, kCounterShield, kCounterShieldSize, 1),
        TM_ADV_DELAY("Ground Delay", cpu.options.advDelayGround),
        TM_ADV_DELAY("Air Delay", cpu.options.advDelayAir),
        TM_ADV_DELAY("Shield Delay", cpu.options.advDelayShield)
    };
#undef TM_ADV_CHOICE
#undef TM_ADV_DELAY
    TM_STATIC_ASSERT(TM_COUNT(kRows) == kAdvCounterRowCount, adv_counter_row_count);

    extern const Page kAdvancedCounter = TM_PAGE("Per-Hit Counters", kRows);
#else
#define TM_PAGE_GEN_ADVANCED_COUNTER
#include "main/ui/pages/page_specs_gen.h"
#undef TM_PAGE_GEN_ADVANCED_COUNTER
#endif
}
}
}
