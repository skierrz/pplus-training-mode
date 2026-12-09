#include <cstdio>
#include <string.h>

#include "main/extra.h"
#include "main/lab.h"
#include "main/storage/notice.h"
#include "main/ui/osd.h"
#include "main/ui/osd_place.h"
#include "main/ui/pages/page_strings.h"
#include "main/ui/pages/pages.h"
#include "main/ui/suggested_osds.h"

namespace tm {
namespace ui {
namespace pages {
#ifndef __MWERKS__
    // In osd::Position order (main/ui/osd_place.h).
    TM_LABELS_BEGIN(kPosition) TM_L("HUD") TM_L("Sides") TM_L("Top Left") TM_L("Top Right") TM_LABELS_END
    TM_LABELS_ASSERT(kPosition, osd::kPositionCount, tm_osd_positions_match);

    // In main::OsdPreset order (main/settings.h).
    TM_LABELS_BEGIN(kOsdPresets) TM_L("Off") TM_L("Essentials") TM_L("Movement") TM_L("Defense") TM_L("Custom") TM_LABELS_END
    TM_LABELS_ASSERT(kOsdPresets, main::kOsdPresetCount, tm_osd_presets_match);

    // In main::OsdStyle order (main/settings.h).
    TM_LABELS_BEGIN(kOsdStyles) TM_L("Bare Text") TM_L("Smoked") TM_L("Solid") TM_LABELS_END
    TM_LABELS_ASSERT(kOsdStyles, main::kOsdStyleCount, tm_osd_styles_match);

    TM_LABELS_BEGIN(kTimingOsdFilter) TM_L("All") TM_L("Misses Only") TM_LABELS_END
    TM_LABELS_ASSERT(kTimingOsdFilter, 2, tm_timing_osd_filter_match);

    TM_LABELS_BEGIN(kOsdStacking) TM_L("Pinned") TM_L("Rolling") TM_LABELS_END
    TM_LABELS_ASSERT(kOsdStacking, 2, tm_osd_stacking_match);
#endif

    static void osdRowEdited()
    {
        main::Settings& s = main::settings();
        s.osd.preset = ui::matchOsdPresetForMask(ui::homeLabOsdMask(s), s.osdPresets);
    }

    bool osdApplyPresetToScope(u8 preset, u8 activeDrill, u8 activeScenario)
    {
        if (preset == main::kOsdPresetCustom || preset >= main::kOsdPresetCount)
        {
            return false;
        }
        bool valid = false;
        u32 mask = ui::osdPresetMask(preset, main::settings().osdPresets, &valid);
        if (!valid)
        {
            return false;
        }
        if (const ui::MenuScope* sc = ui::menuScope())
        {
            if (sc->allowedOsdMask != 0u)
            {
                mask &= sc->allowedOsdMask;
            }
        }
        ui::applyOsdMaskToScope(main::settings(), activeDrill, activeScenario, mask);
        return true;
    }

    void osdApplyPreset()
    {
        main::Settings& s = main::settings();
        bool extraReady = main::extraLoaded();
        u8 activeDrill = extraReady ? practiceMenuState()->activeDrill : 0;
        u8 activeScenario = extraReady ? scenarioMenuState()->preset : 0;
        osdApplyPresetToScope(s.osd.preset, activeDrill, activeScenario);
    }

    static void osdPresetChanged()
    {
        osdApplyPreset();
    }

    static char s_fighterTechRowName[24];
#ifdef __MWERKS__
    static Option* s_osdIndivRows = NULL;
    static const char* s_fighterTechDefName = NULL;
#endif
    static bool fighterTechRowEnabled();

#ifndef __MWERKS__
    static const Option kRows[] = {
        TM_CHOICE_P("OSD Preset", osd.preset, kOsdPresets, main::kOsdPresetCount, main::kOsdPresetOff,
                    osdPresetChanged),
        TM_MENU("Individual OSDs", P_OSD_INDIVIDUAL),
        TM_ROW(::tm::ui::kKindChoice, ::tm::ui::kFlagBit, TM_FIELD(osdPresets.flags), main::kOsdFlagMissesOnly, 1, 0,
               "Timing OSDs", kTimingOsdFilter, NULL, NULL),
        TM_ROW(::tm::ui::kKindToggle, ::tm::ui::kFlagBit, TM_FIELD(osdPresets.flags), main::kOsdFlagShowCpu, 1, 0,
               "Show CPU OSDs", NULL, NULL, NULL),
        TM_ROW(::tm::ui::kKindToggle, 0, TM_FIELD(osd.suggestedOsds), 0, 1, 1, "Drill Auto OSDs", NULL, NULL,
               main::extraLoaded),
        TM_ROW(::tm::ui::kKindChoice, ::tm::ui::kFlagBit, TM_FIELD(osdPresets.flags), main::kOsdFlagRolling, 1, 0,
               "OSD Stacking", kOsdStacking, NULL, NULL),
        TM_CHOICE_P("OSD Position", osd.position, kPosition, osd::kPositionCount, osd::kPositionSides,
                    lab::osdSettingsChanged),
        TM_CHOICE_P("OSD Style", osd.bgAlpha, kOsdStyles, main::kOsdStyleCount, main::kDefaultOsdAlpha, NULL),
        TM_INT("Max OSDs", osd.maxMessages, 1, osd::kPerPlayer, 3, "%d", NULL),
        TM_ROW(::tm::ui::kKindToggle, ::tm::ui::kFlagBit, TM_FIELD(osdPresets.flags), main::kOsdFlagFadeOverFighters, 1,
               0, "Fade Over Fighters", NULL, NULL, NULL)
    };

    static Option kIndivRows[] = {
        // Page 1 Core (0..9): top competitive training OSDs visible zero-scroll.
        TM_TOGGLE("Wavedash", osd.wavedash, 0, osdRowEdited),
        TM_TOGGLE("L-Cancel", osd.lCancel, 0, osdRowEdited),
        TM_TOGGLE("Fastfall", osd.fastfall, 0, osdRowEdited),
        TM_TOGGLE("Ledgedash", osd.ledgedashInfo, 0, osdRowEdited),
        TM_ROW(kKindToggle, 0, TM_FIELD(cpu.options.techTrackerOsd), 0, 1, 0, "Fighter Tech", NULL, osdRowEdited,
               fighterTechRowEnabled),
        TM_TOGGLE("Act OoS", osd.actOos, 0, osdRowEdited),
        TM_TOGGLE("Shield Advantage", osd.frameAdvantage, 0, osdRowEdited),
        TM_TOGGLE("Hit Advantage", osd.frameAdvantageOnHit, 0, osdRowEdited),
        TM_TOGGLE("Act Out of Lag", osd.actOoLag, 0, osdRowEdited),
        TM_TOGGLE("Act Out of Air", osd.actOoAirborne, 0, osdRowEdited),
        // Defense & Advanced Tech (10..20).
        TM_TOGGLE("Powershield", osd.powershield, 0, osdRowEdited),
        TM_TOGGLE("SDI", osd.sdi, 0, osdRowEdited),
        TM_TOGGLE("Act Out of Hitstun", osd.actOoHitstun, 0, osdRowEdited),
        TM_TOGGLE("Tech Lockout", osd.lockoutTimers, 0, osdRowEdited),
        TM_TOGGLE("Mash Out", osd.grabBreakout, 0, osdRowEdited),
        TM_TOGGLE("Dashback", osd.dashback, 0, osdRowEdited),
        TM_ROW(kKindToggle, 0, TM_FIELD(osdPresets.rarOsd), 0, 1, 0, "RAR", NULL, osdRowEdited, main::extraLoaded),
        TM_ROW(kKindToggle, 0, TM_FIELD(osdPresets.bReverseOsd), 0, 1, 0, "B-Reverse / Wavebounce", NULL, osdRowEdited,
               main::extraLoaded),
        TM_TOGGLE("JC / Pivot Grab", osd.jumpCancel, 0, osdRowEdited),
        TM_TOGGLE("Boost Grab / DACUS", osd.boostGrab, 0, osdRowEdited),
        TM_TOGGLE("Glide Toss / Items", osd.itemThrow, 0, osdRowEdited)
    };
    TM_STATIC_ASSERT(TM_COUNT(kRows) + TM_COUNT(kIndivRows) == kOsdMenuRowCount, osd_menu_row_count);

    extern const Page kOsdMenu = TM_PAGE("OSDs", kRows);
    extern const Page kOsdIndividual = TM_PAGE("Individual OSDs", kIndivRows);

    static bool fighterTechRowEnabled()
    {
        if (!main::extraLoaded())
        {
            return false;
        }
        const char* tech = main::extraFighterTechName();
        if (tech != NULL && tech[0] == '\0')
        {
            kIndivRows[4].name = "Fighter Tech: N/A";
            return false;
        }
        const char* name = NULL;
        if (tech != NULL)
        {
            snprintf(s_fighterTechRowName, sizeof(s_fighterTechRowName), "Fighter: %s", tech);
            name = s_fighterTechRowName;
        }
        kIndivRows[4].name = name != NULL ? name : "Fighter Tech";
        return true;
    }
#else
    static bool fighterTechRowEnabled()
    {
        if (!main::extraLoaded())
        {
            return false;
        }
        const char* tech = main::extraFighterTechName();
        if (tech != NULL && tech[0] == '\0')
        {
            if (s_osdIndivRows != NULL)
            {
                s_osdIndivRows[4].name = "Fighter Tech: N/A";
            }
            return false;
        }
        const char* name = NULL;
        if (tech != NULL)
        {
            snprintf(s_fighterTechRowName, sizeof(s_fighterTechRowName), "Fighter: %s", tech);
            name = s_fighterTechRowName;
        }
        if (s_osdIndivRows != NULL)
        {
            s_osdIndivRows[4].name = name != NULL ? name : s_fighterTechDefName;
        }
        return true;
    }
#define TM_PAGE_GEN_OSD_MENU
#include "page_specs_gen.h"
#undef TM_PAGE_GEN_OSD_MENU

    void detachOsdMenuPage()
    {
        s_osdIndivRows = NULL;
        s_fighterTechDefName = NULL;
    }
#endif
}
}
}
