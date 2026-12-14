#include "main/ui/pages/cpu_rows.h"
#include "main/ui/pages/page_strings.h"
#include "main/ui/pages/pages.h"

namespace tm {
namespace ui {
namespace pages {
#ifndef __MWERKS__
    TM_LABELS_EXTERN_BEGIN(kTechInvisLabels, 4)
        TM_L("Off") TM_L("Hide CPU") TM_L(TM_UNAVAILABLE_LABEL "All") TM_L("Flash")
    TM_LABELS_END
    TM_LABELS_EXTERN_BEGIN(kPreTechDriftLabels, 6)
        TM_L("Off") TM_L("Random") TM_L("In") TM_L("Out") TM_L("Toward Tech") TM_L("Away From Tech")
    TM_LABELS_END
    TM_LABELS_BEGIN(kTech)
        TM_L("Random") TM_L("In Place") TM_L("Away") TM_L("Toward") TM_L("Miss") TM_L("To Center") TM_L("To Ledge")
    TM_LABELS_END
    TM_LABELS_BEGIN(kGetUp)
        TM_L("Random") TM_L("Stand") TM_L("Roll Away") TM_L("Roll Toward") TM_L("Attack") TM_L("To Center") TM_L("To Ledge")
    TM_LABELS_END
    TM_LABELS_ASSERT(kTechInvisLabels, 4, tm_tech_invis_match);
    TM_LABELS_ASSERT(kPreTechDriftLabels, 6, tm_pre_drift_match);
    TM_LABELS_ASSERT(kTech, cpu::kTechCount, tm_tech_match);
    TM_LABELS_ASSERT(kGetUp, cpu::kGetupCount, tm_getup_match);
#endif

    static bool techInvisDelayActive()
    {
        return cpuLabControl() && main::settings().techInvis.mode == main::kTechInvisCpu;
    }

    static bool techCanMiss()
    {
        const cpu::CpuOptions& c = main::settings().cpu.options;
        return cpuLabControl()
               && (c.tech == cpu::kTechNone || (c.tech == cpu::kTechRandom && c.techChance[3] > 0));
    }

    static bool techNotMiss()
    {
        return cpuLabControl() && main::settings().cpu.options.tech != cpu::kTechNone;
    }

    static bool techRandom()
    {
        return cpuLabControl() && main::settings().cpu.options.tech == cpu::kTechRandom;
    }

    static bool getupRandom()
    {
        return cpuLabControl() && main::settings().cpu.options.getup == cpu::kGetupRandom;
    }

    static void techSoundChanged()
    {
        if (main::settings().cpu.options.techSound != 0)
        {
            ui::auditionAudioCue();
        }
    }

    static void rebalanceRow()
    {
        int r = ui::activeRow();
        if (r >= 0 && r < 4)
        {
            main::rebalanceWeights(main::settings().cpu.options.techChance, 4, 0xFu, r);
        }
        else if (r >= 4 && r < 8)
        {
            main::rebalanceWeights(main::settings().cpu.options.getupChance, 4, 0xFu, r - 4);
        }
    }

#ifndef __MWERKS__
#define TM_CHANCE(name, f, onChange, enabled) \
    TM_ROW(::tm::ui::kKindInt, 0, TM_FIELD(f), 0, 100, 25, name, "%d%%", onChange, enabled)

    static const Option kRows[] = {
        TM_CPU_CHOICE_P("Tech", cpu.options.tech, kTech, cpu::kTechCount, 0),
        TM_CPU_CHOICE_P("Getup", cpu.options.getup, kGetUp, cpu::kGetupCount, 0),
        TM_CPU_CHOICE_P("Tech Invisibility", techInvis.mode, kTechInvisLabels, 4, 0),
        TM_ROW(::tm::ui::kKindInt, ::tm::ui::kFlagHideWhenDisabled, TM_FIELD(techInvis.delay), 0, 15, 0,
               "Invisibility Delay", "%df", NULL, techInvisDelayActive),
        TM_ROW(::tm::ui::kKindToggle, 0, TM_FIELD(cpu.options.techSound), 0, 1, 0, "Tech Sound Cue", NULL,
               techSoundChanged, techNotMiss),
        TM_ROW(::tm::ui::kKindToggle, 0, TM_FIELD(cpu.options.techTrap), 0, 1, 0, "Simulate Tech Trap", NULL, NULL,
               techNotMiss),
        TM_CPU_CHOICE_P("Tumble Drift", techInvis.preTechDrift, kPreTechDriftLabels, 6, 0),
        TM_MENU_IF("Mixup Weights", P_TECH_WEIGHTS, cpuLabControl)
    };

    static const Option kWeightRows[] = {
        TM_CHANCE("Tech In Place %", cpu.options.techChance[0], rebalanceRow, techRandom),
        TM_CHANCE("Tech Away %", cpu.options.techChance[1], rebalanceRow, techRandom),
        TM_CHANCE("Tech Toward %", cpu.options.techChance[2], rebalanceRow, techRandom),
        TM_CHANCE("Miss Tech %", cpu.options.techChance[3], rebalanceRow, techRandom),
        TM_CHANCE("Stand %", cpu.options.getupChance[0], rebalanceRow, getupRandom),
        TM_CHANCE("Roll Away %", cpu.options.getupChance[1], rebalanceRow, getupRandom),
        TM_CHANCE("Roll Toward %", cpu.options.getupChance[2], rebalanceRow, getupRandom),
        TM_CHANCE("Getup Attack %", cpu.options.getupChance[3], rebalanceRow, getupRandom),
        TM_ROW(::tm::ui::kKindInt, ::tm::ui::kFlagHideWhenDisabled, TM_FIELD(cpu.options.missTechWait), 0, 100, 0,
               "Knockdown Wait %", "%d%%", NULL, techCanMiss)
    };
#undef TM_CHANCE
    TM_STATIC_ASSERT(TM_COUNT(kRows) + TM_COUNT(kWeightRows) == kTechOptionsRowCount, tech_options_row_count);

    extern const Page kTechOptions = TM_PAGE("Tech & Getup", kRows);
    extern const Page kTechWeights = TM_PAGE("Mixup Weights", kWeightRows);
#else
#define TM_PAGE_GEN_TECH_OPTIONS
#include "page_specs_gen.h"
#undef TM_PAGE_GEN_TECH_OPTIONS
#endif
}
}
}
