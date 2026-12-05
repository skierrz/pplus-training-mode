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

    // In main::TimingMeterMode order (main/settings.h).
    TM_LABELS_BEGIN(kTimingMeter) TM_L("Off") TM_L("All") TM_L("L-Cancel") TM_L("Wavedash") TM_L("Actionable") TM_LABELS_END
    TM_LABELS_ASSERT(kTimingMeter, main::kTimingMeterCount, tm_timing_meter_labels_match);

    // In main::OsdPreset order (main/settings.h).
    TM_LABELS_BEGIN(kOsdPresets) TM_L("Custom") TM_L("Essentials") TM_L("Movement") TM_L("Defense") TM_L("All Off") TM_L("Custom 1") TM_L("Custom 2") TM_L("Custom 3") TM_LABELS_END
    TM_LABELS_ASSERT(kOsdPresets, main::kOsdPresetCount, tm_osd_presets_match);

    // In Custom 1..3 save target order.
    TM_LABELS_BEGIN(kOsdSaveTargets) TM_L("Custom 1") TM_L("Custom 2") TM_L("Custom 3") TM_LABELS_END
    TM_LABELS_ASSERT(kOsdSaveTargets, main::kOsdCustomSlotCount, tm_osd_save_targets_match);

    // In main::TechSparkleMode order (main/settings.h).
    TM_LABELS_BEGIN(kTechSparkle) TM_L("Off") TM_L("Perfect Wavedash") TM_L("Short Hop") TM_L("Both") TM_LABELS_END
    TM_LABELS_ASSERT(kTechSparkle, main::kTechSparkleCount, tm_tech_sparkle_labels_match);

    // In main::TechSparkleStyle order (main/settings.h).
    TM_LABELS_BEGIN(kSparkleStyle)
        TM_L("Flash") TM_L("Starlight") TM_L("Blossom (Small)") TM_L("Blossom") TM_L("Warp Star")
    TM_LABELS_END
    TM_LABELS_ASSERT(kSparkleStyle, main::kSparkleStyleCount, tm_tech_sparkle_style_labels_match);
#endif

    static char s_osdSaveLabel[12] = "Empty";

    static void osdRowEdited()
    {
        main::settings().osd.preset = main::kOsdPresetCustom;
    }

    static u8& osdSaveSlot()
    {
        u8& slot = ui::menuScratch()[ui::kOsdSaveSlotScratchOffset];
        if (slot >= main::kOsdCustomSlotCount)
        {
            slot = 0;
        }
        return slot;
    }

    void osdSyncSaveLabel()
    {
        u32 saved = main::settings().osdPresets.customMask[osdSaveSlot()];
        if ((saved & main::kOsdCustomSavedBit) == 0u)
        {
            strcpy(s_osdSaveLabel, "Empty");
            return;
        }
        int n = 0;
        u32 m = saved & ui::kOsdMaskAll;
        for (int i = 0; i < ui::kOsdToggleCount; i++)
        {
            n += static_cast<int>((m >> i) & 1u);
        }
        snprintf(s_osdSaveLabel, sizeof(s_osdSaveLabel), "%d OSDs", n);
    }

    static void osdSavePressed()
    {
        u8 slot = osdSaveSlot();
        main::Settings& s = main::settings();
        bool extraReady = main::extraLoaded();
        u8 activeDrill = extraReady ? practiceMenuState()->activeDrill : 0;
        u8 activeScenario = extraReady ? scenarioMenuState()->preset : 0;
        u32 mask = ui::effectiveOsdMask(s, activeDrill, activeScenario);
        int count = 0;
        for (int i = 0; i < ui::kOsdToggleCount; i++)
        {
            count += static_cast<int>((mask >> i) & 1u);
        }
        s.osdPresets.customMask[slot] = main::kOsdCustomSavedBit | mask;
        if (ui::drillOsdSlot(activeDrill, activeScenario) < 0)
        {
            s.osd.preset = static_cast<u8>(main::kOsdPresetCustom1 + slot);
        }
        osdSyncSaveLabel();
        storage::notice(storage::kNoticeOk, "Saved %d OSDs to Custom %d", count, slot + 1);
    }

    bool osdApplyPresetToScope(u8 preset, u8 activeDrill, u8 activeScenario)
    {
        if (preset == main::kOsdPresetCustom || preset >= main::kOsdPresetCount)
        {
            return false;
        }
        if (preset >= main::kOsdPresetCustom1)
        {
            u8 slot = static_cast<u8>(preset - main::kOsdPresetCustom1);
            ui::menuScratch()[ui::kOsdSaveSlotScratchOffset] = slot;
            osdSyncSaveLabel();
        }
        bool valid = false;
        u32 mask = ui::osdPresetMask(preset, main::settings().osdPresets, &valid);
        if (!valid)
        {
            u8 slot = static_cast<u8>(preset - main::kOsdPresetCustom1);
            storage::notice(storage::kNoticeWarn, "Custom %d is empty: press Save Current OSDs", slot + 1);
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
        if (!osdApplyPresetToScope(s.osd.preset, activeDrill, activeScenario)
            && s.osd.preset >= main::kOsdPresetCustom1)
        {
            s.osd.preset = ui::matchOsdPresetForMask(ui::effectiveOsdMask(s, activeDrill, activeScenario),
                                                     s.osdPresets);
        }
    }

    static void osdPresetChanged()
    {
        osdApplyPreset();
    }

    static bool techSparkleStyleEnabled()
    {
        return main::extraLoaded() && main::settings().osd.techSparkle != main::kTechSparkleOff;
    }

    static char s_fighterTechRowName[24];
#ifdef __MWERKS__
    static Option* s_osdIndivRows = NULL;
    static const char* s_fighterTechDefName = NULL;
#endif
    static bool fighterTechRowEnabled();

#ifndef __MWERKS__
    static const Option kRows[] = {
        TM_CHOICE_P("OSD Preset", osd.preset, kOsdPresets, main::kOsdPresetCount, main::kOsdPresetAllOff,
                    osdPresetChanged),
        TM_ROW_CHOICE_P(::tm::ui::kFlagScratch, ui::kOsdSaveSlotScratchOffset, main::kOsdCustomSlotCount, 0,
                        "Save Target", kOsdSaveTargets, osdSyncSaveLabel, NULL),
        TM_ROW(::tm::ui::kKindFunc, 0, 0, 0, 0, 0, "Save Current OSDs", s_osdSaveLabel, osdSavePressed, NULL),
        TM_CHOICE_P("OSD Position", osd.position, kPosition, osd::kPositionCount, osd::kPositionSides,
                    lab::osdSettingsChanged),
        TM_INT("Max OSDs", osd.maxMessages, 1, osd::kPerPlayer, 4, "%d", NULL),
        TM_ROW(::tm::ui::kKindToggle, ::tm::ui::kFlagBit, TM_FIELD(osdPresets.flags), main::kOsdFlagShowCpu, 1, 0,
               "Show CPU OSDs", NULL, NULL, NULL),
        TM_ROW(::tm::ui::kKindToggle, ::tm::ui::kFlagBit, TM_FIELD(osdPresets.flags), main::kOsdFlagMissesOnly, 1, 0,
               "Only Missed Techs", NULL, NULL, NULL),
        TM_ROW_CHOICE_P(0, TM_FIELD(osd.timingMeter), main::kTimingMeterCount, main::kTimingMeterOff,
                        "Overhead Timing Bar", kTimingMeter, NULL, main::extraLoaded),
        TM_ROW_CHOICE_P(0, TM_FIELD(osd.techSparkle), main::kTechSparkleCount, main::kTechSparkleOff,
                        "Tech Sparkle", kTechSparkle, NULL, main::extraLoaded),
        TM_ROW_CHOICE_P(::tm::ui::kFlagHideWhenDisabled, TM_FIELD(osdPresets.techSparkleStyle),
                        main::kSparkleStyleCount, main::kSparkleStyleFlash, "Sparkle Style", kSparkleStyle, NULL,
                        techSparkleStyleEnabled),
        TM_ROW(::tm::ui::kKindToggle, 0, TM_FIELD(osd.suggestedOsds), 0, 1, 1, "Auto Mode OSDs", NULL, NULL,
               main::extraLoaded),
        TM_MENU("Individual OSDs", P_OSD_INDIVIDUAL)
    };

    static Option kIndivRows[] = {
        // Competitive OSDs (Lab defaults All Off; dedicated modes auto-enable relevant OSDs via Suggested OSDs).
        TM_TOGGLE("Wavedash", osd.wavedash, 0, osdRowEdited),
        TM_TOGGLE("L-Cancel", osd.lCancel, 0, osdRowEdited),
        TM_TOGGLE("Ledgedash Info", osd.ledgedashInfo, 0, osdRowEdited),
        TM_TOGGLE("Act OoS", osd.actOos, 0, osdRowEdited),
        TM_TOGGLE("Shield Advantage", osd.frameAdvantage, 0, osdRowEdited),
        TM_TOGGLE("Hit Advantage", osd.frameAdvantageOnHit, 0, osdRowEdited),
        // Remaining universal technique & defensive OSDs.
        TM_TOGGLE("Dashback", osd.dashback, 0, osdRowEdited),
        TM_TOGGLE("Powershield", osd.powershield, 0, osdRowEdited),
        TM_TOGGLE("Act OoLag", osd.actOoLag, 0, osdRowEdited),
        TM_TOGGLE("Act OoAirborne", osd.actOoAirborne, 0, osdRowEdited),
        TM_TOGGLE("Act OoHitstun", osd.actOoHitstun, 0, osdRowEdited),
        TM_TOGGLE("Jump Cancel", osd.jumpCancel, 0, osdRowEdited),
        TM_TOGGLE("Fastfall Timing", osd.fastfall, 0, osdRowEdited),
        TM_TOGGLE("Boost Grab / DACUS", osd.boostGrab, 0, osdRowEdited),
        TM_TOGGLE("SDI Inputs", osd.sdi, 0, osdRowEdited),
        TM_TOGGLE("Tech Lockout", osd.lockoutTimers, 0, osdRowEdited),
        TM_TOGGLE("Combo Counter Popup", osd.comboCounter, 0, osdRowEdited),
        TM_TOGGLE("Mash Out", osd.grabBreakout, 0, osdRowEdited),
        TM_TOGGLE("Item Throw", osd.itemThrow, 0, osdRowEdited),
        TM_ROW(kKindToggle, 0, TM_FIELD(cpu.options.techTrackerOsd), 0, 1, 0, "Fighter Tech", NULL, osdRowEdited,
               fighterTechRowEnabled),
        TM_ROW(kKindToggle, 0, TM_FIELD(osdPresets.rarOsd), 0, 1, 0, "RAR", NULL, osdRowEdited, main::extraLoaded),
        TM_ROW(kKindToggle, 0, TM_FIELD(osdPresets.bReverseOsd), 0, 1, 0, "B-Reverse / Wavebounce", NULL, osdRowEdited,
               main::extraLoaded)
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
        const char* name = NULL;
        if (tech != NULL && tech[0] != '\0')
        {
            snprintf(s_fighterTechRowName, sizeof(s_fighterTechRowName), "Fighter: %s", tech);
            name = s_fighterTechRowName;
        }
        kIndivRows[19].name = name != NULL ? name : "Fighter Tech";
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
        const char* name = NULL;
        if (tech != NULL && tech[0] != '\0')
        {
            snprintf(s_fighterTechRowName, sizeof(s_fighterTechRowName), "Fighter: %s", tech);
            name = s_fighterTechRowName;
        }
        if (s_osdIndivRows != NULL)
        {
            s_osdIndivRows[19].name = name != NULL ? name : s_fighterTechDefName;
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
