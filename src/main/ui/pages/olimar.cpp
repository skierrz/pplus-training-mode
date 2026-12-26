#include "main/ui/pages/olimar.h"

#include <stddef.h>

#include "extra/olimar_pikmin_logic.h"
#include "main/extra.h"
#include "main/settings.h"
#include "main/ui/pages/page_strings.h"
#include "main/ui/pages/pages.h"

// Stage & Cast > Olimar submenu (P_OLIMAR): bit-packed storage in
// FighterMechanicsSettings bytes 455..463 mirrored into OlimarMenuState
// scratch bytes while open, plus 5 direct kFlagBit Pull Pool toggles.
namespace tm {
namespace ui {
namespace pages {
#define TM_OLI_SCR(f) static_cast<u16>(kOlimarScratchOffset + offsetof(OlimarMenuState, f))

    void olimarSyncFromSettings()
    {
        const main::FighterMechanicsSettings& fm = main::settings().fighterMechanics;
        OlimarMenuState* st = olimarMenuState();
        st->dpadMode = extra::olimarDpadMode(fm);
        st->whistleColor = extra::olimarWhistleColor(fm);
        u8 common = extra::olimarEffectiveColorMaturityChoice(fm, 0);
        bool allSame = true;
        for (int c = 0; c < extra::kOliColorCount; c++)
        {
            u8 v = extra::olimarEffectiveColorMaturityChoice(fm, c);
            if (v != common)
            {
                allSame = false;
            }
        }
        st->allMaturity = allSame ? common : 0u;
        st->pad = 0u;
        for (int i = 0; i < 4; i++)
        {
            st->slotMat[i] = extra::olimarSlotMaturityRaw(fm, i);
            st->startSlot[i] = extra::olimarStartSlot(fm, i);
            st->dpadPreset[i] = extra::olimarDpadPreset(fm, i);
        }
    }

    static void olimarPullChanged()
    {
        // User explicitly edited the 5-bit Pull Pool: retire legacy single-color override.
        main::settings().fighterMechanics.olimarPikmin = main::kPikminDefault;
        main::extraCharacterLab();
    }

    static void olimarScratchChanged()
    {
        main::FighterMechanicsSettings& fm = main::settings().fighterMechanics;
        const OlimarMenuState* st = olimarMenuState();
        const u16 prevStart = fm.olimarStartLineup;
        const u16 prevSlotHi = static_cast<u16>(fm.olimarColorMatAndMode & 0xF000u);
        extra::olimarSetDpadMode(fm, st->dpadMode);
        extra::olimarSetWhistleColor(fm, st->whistleColor);
        for (int i = 0; i < 4; i++)
        {
            extra::olimarSetStartSlot(fm, i, st->startSlot[i]);
            extra::olimarSetSlotMaturityRaw(fm, i, st->slotMat[i]);
            extra::olimarSetDpadPreset(fm, i, st->dpadPreset[i]);
        }
        if (fm.olimarStartLineup != prevStart || (fm.olimarColorMatAndMode & 0xF000u) != prevSlotHi)
        {
            main::extraOlimarAction(main::kOlimarApplyStartLineup, 0u, 0u);
        }
        main::extraCharacterLab();
    }

    static void olimarAllMatChanged()
    {
        main::FighterMechanicsSettings& fm = main::settings().fighterMechanics;
        const u8 prev = fm.olimarMaturity;
        const OlimarMenuState* st = olimarMenuState();
        u8 v = st->allMaturity < main::kOlimarGlobalMaturityCount ? st->allMaturity : 0u;
        fm.olimarMaturity = v;
        for (int c = 0; c < extra::kOliColorCount; c++)
        {
            extra::olimarSetColorMaturityRaw(fm, c, v);
        }
        if (prev == main::kPikminRandom || v == main::kPikminRandom)
        {
            main::extraOlimarAction(main::kOlimarApplyStartLineup, 0u, 0u);
        }
        main::extraCharacterLab();
    }

    static void olimarShuffleChanged()
    {
        if (main::settings().fighterKits.olimarShuffleOnReset != 0u)
        {
            main::extraOlimarAction(main::kOlimarApplyStartLineup, 0u, 0u);
        }
        main::extraCharacterLab();
    }

    static bool olimarDpadPresets()
    {
        return olimarMenuState()->dpadMode == main::kOlimarDpadPresets;
    }

    static bool olimarSlot0Stage() { return olimarMenuState()->startSlot[0] != main::kStartSlotEmpty; }
    static bool olimarSlot1Stage() { return olimarMenuState()->startSlot[1] != main::kStartSlotEmpty; }
    static bool olimarSlot2Stage() { return olimarMenuState()->startSlot[2] != main::kStartSlotEmpty; }
    static bool olimarSlot3Stage() { return olimarMenuState()->startSlot[3] != main::kStartSlotEmpty; }

#ifndef __MWERKS__
    TM_LABELS_BEGIN(kOlimarDpadMode) TM_L("Off") TM_L("B+D-Pad Pluck") TM_L("Lineup Presets") TM_LABELS_END
    TM_LABELS_BEGIN(kOlimarColor)
        TM_L("Default") TM_L("Red") TM_L("Yellow") TM_L("Blue") TM_L("White") TM_L("Purple")
    TM_LABELS_END
    TM_LABELS_BEGIN(kOlimarMaturity) TM_L("Default") TM_L("Leaf") TM_L("Bud") TM_L("Flower") TM_L("Random") TM_LABELS_END
    TM_LABELS_BEGIN(kOlimarStartSlot)
        TM_L("Default") TM_L("Red") TM_L("Yellow") TM_L("Blue") TM_L("White") TM_L("Purple") TM_L("Empty")
    TM_LABELS_END
    TM_LABELS_BEGIN(kOlimarPresets)
        TM_L("Start Lineup") TM_L("4 Red") TM_L("4 Yellow") TM_L("4 Blue")
        TM_L("4 White") TM_L("4 Purple") TM_L("2Y + 2P") TM_L("2P + 2W")
        TM_L("2R + 2P") TM_L("2B + 2P") TM_L("P+Y+W+R") TM_L("Y+P+B+R")
        TM_L("Y + P") TM_L("P + W") TM_L("1 Purple") TM_L("1 Yellow")
    TM_LABELS_END

    TM_LABELS_ASSERT(kOlimarDpadMode, main::kOlimarDpadModeCount, tm_olimar_dpad_mode_labels_match);
    TM_LABELS_ASSERT(kOlimarColor, main::kOlimarPikminCount, tm_olimar_color_labels_match);
    TM_LABELS_ASSERT(kOlimarMaturity, main::kOlimarGlobalMaturityCount, tm_olimar_maturity_labels_match);
    TM_LABELS_ASSERT(kOlimarStartSlot, main::kOlimarStartSlotCount, tm_olimar_start_slot_labels_match);
    TM_LABELS_ASSERT(kOlimarPresets, main::kOlimarPresetCount, tm_olimar_presets_labels_match);

#define TM_OLI_BIT(name, bit)                                                                                  \
    TM_ROW(::tm::ui::kKindToggle, ::tm::ui::kFlagBit, TM_FIELD(fighterMechanics.olimarPullAndWhistle),         \
           bit, 1, 1, name, NULL, olimarPullChanged, NULL)
#define TM_OLI_SCR_CHOICE(name, off, labels, count, cb)                                                        \
    TM_ROW_CHOICE_P(::tm::ui::kFlagScratch, off, count, 0, name, labels, cb, NULL)
#define TM_OLI_STAGE_CHOICE(name, off, gate)                                                                   \
    TM_ROW_CHOICE_P(::tm::ui::kFlagScratch | ::tm::ui::kFlagHideWhenDisabled, off, main::kOlimarMaturityCount, \
                    0, name, kOlimarMaturity, olimarScratchChanged, gate)
#define TM_OLI_PRESET_CHOICE(name, off)                                                                        \
    TM_ROW_CHOICE_P(::tm::ui::kFlagScratch | ::tm::ui::kFlagHideWhenDisabled, off, main::kOlimarPresetCount, 0,\
                    name, kOlimarPresets, olimarScratchChanged, olimarDpadPresets)

    static const Option kRows[] = {
        TM_OLI_SCR_CHOICE("Pikmin Maturity", TM_OLI_SCR(allMaturity), kOlimarMaturity, main::kOlimarGlobalMaturityCount, olimarAllMatChanged),
        TM_OLI_SCR_CHOICE("Start Slot 1", TM_OLI_SCR(startSlot) + 0, kOlimarStartSlot, main::kOlimarStartSlotCount, olimarScratchChanged),
        TM_OLI_STAGE_CHOICE("Slot 1 Stage", TM_OLI_SCR(slotMat) + 0, olimarSlot0Stage),
        TM_OLI_SCR_CHOICE("Start Slot 2", TM_OLI_SCR(startSlot) + 1, kOlimarStartSlot, main::kOlimarStartSlotCount, olimarScratchChanged),
        TM_OLI_STAGE_CHOICE("Slot 2 Stage", TM_OLI_SCR(slotMat) + 1, olimarSlot1Stage),
        TM_OLI_SCR_CHOICE("Start Slot 3", TM_OLI_SCR(startSlot) + 2, kOlimarStartSlot, main::kOlimarStartSlotCount, olimarScratchChanged),
        TM_OLI_STAGE_CHOICE("Slot 3 Stage", TM_OLI_SCR(slotMat) + 2, olimarSlot2Stage),
        TM_OLI_SCR_CHOICE("Start Slot 4", TM_OLI_SCR(startSlot) + 3, kOlimarStartSlot, main::kOlimarStartSlotCount, olimarScratchChanged),
        TM_OLI_STAGE_CHOICE("Slot 4 Stage", TM_OLI_SCR(slotMat) + 3, olimarSlot3Stage),
        TM_ROW(::tm::ui::kKindToggle, 0, TM_FIELD(fighterKits.olimarShuffleOnReset),
               0, 1, 0, "Shuffle on Reset", NULL, olimarShuffleChanged, NULL),
        TM_OLI_SCR_CHOICE("Whistle Lead", TM_OLI_SCR(whistleColor), kOlimarColor, main::kOlimarPikminCount, olimarScratchChanged),
        TM_OLI_BIT("Pull: Red", 0x01),
        TM_OLI_BIT("Pull: Yellow", 0x02),
        TM_OLI_BIT("Pull: Blue", 0x04),
        TM_OLI_BIT("Pull: White", 0x08),
        TM_OLI_BIT("Pull: Purple", 0x10),
        TM_OLI_SCR_CHOICE("D-Pad Mode", TM_OLI_SCR(dpadMode), kOlimarDpadMode, main::kOlimarDpadModeCount, olimarScratchChanged),
        TM_OLI_PRESET_CHOICE("Preset D-Pad Up", TM_OLI_SCR(dpadPreset) + 0),
        TM_OLI_PRESET_CHOICE("Preset D-Pad Down", TM_OLI_SCR(dpadPreset) + 1),
        TM_OLI_PRESET_CHOICE("Preset D-Pad Left", TM_OLI_SCR(dpadPreset) + 2),
        TM_OLI_PRESET_CHOICE("Preset D-Pad Right", TM_OLI_SCR(dpadPreset) + 3)
    };
#undef TM_OLI_BIT
#undef TM_OLI_SCR_CHOICE
#undef TM_OLI_STAGE_CHOICE
#undef TM_OLI_PRESET_CHOICE
    TM_STATIC_ASSERT(TM_COUNT(kRows) == kOlimarRowCount, olimar_row_count);

    extern const Page kOlimar = TM_PAGE("Olimar", kRows);
#else
#define TM_PAGE_GEN_OLIMAR
#include "page_specs_gen.h"
#undef TM_PAGE_GEN_OLIMAR
#endif
#undef TM_OLI_SCR
}
}
}
