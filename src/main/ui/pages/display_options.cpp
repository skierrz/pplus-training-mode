#include "main/display/display.h"
#include "main/extra.h"
#include "main/ui/pages/page_strings.h"
#include "main/ui/pages/pages.h"

namespace tm {
namespace ui {
namespace pages {
    enum {
        kDispPresetDefault = 0,
        kDispPresetHitboxes = 1,
        kDispPresetEnvironment = 2,
        kDispPresetCustom = 3,
        kDispPresetCount = 4
    };

#ifndef __MWERKS__
    TM_LABELS_BEGIN(kDisplayPresets) TM_L("Default") TM_L("Hitboxes") TM_L("Environment") TM_L("Custom") TM_LABELS_END
    TM_LABELS_BEGIN(kWho) TM_L("Off") TM_L("P1") TM_L("CPU") TM_L("Both") TM_LABELS_END
    TM_LABELS_BEGIN(kPsaTargets) TM_L("Off") TM_L("P1") TM_L("CPU") TM_LABELS_END
    TM_LABELS_BEGIN(kFrameMeterModes) TM_L("Off") TM_L("P1 Top") TM_L("CPU Top") TM_LABELS_END
    TM_LABELS_BEGIN(kComboCounterModes) TM_L("Off") TM_L("True") TM_L("String (45f)") TM_LABELS_END
    TM_LABELS_BEGIN(kMatchHudModes) TM_L("Off") TM_L("On") TM_L("Timer Only") TM_LABELS_END
    TM_LABELS_BEGIN(kViewerModes) TM_L("Show Action") TM_L("Show Button") TM_LABELS_END
    TM_LABELS_BEGIN(kHitboxColors)
        TM_L("Classic") TM_L("Sweetspots") TM_L("Priority")
    TM_LABELS_END
    TM_LABELS_BEGIN(kDiDisplayChoices)
        TM_L("Off") TM_L("Live DI") TM_L("Survival Guide") TM_L("Surv + Combo") TM_L("All (+ No DI)")
    TM_LABELS_END
    TM_LABELS_BEGIN(kStudyModes) TM_L("Off") TM_L("Frame Adv") TM_L("Always") TM_LABELS_END
    // In main::TimingMeterMode order (main/settings.h): specific-first.
    TM_LABELS_BEGIN(kTimingMeter) TM_L("Off") TM_L("L-Cancel") TM_L("Wavedash") TM_L("Actionable") TM_L("All") TM_LABELS_END
    // In main::TechSparkleMode order (main/settings.h).
    TM_LABELS_BEGIN(kTechSparkle) TM_L("Off") TM_L("Perfect Wavedash") TM_L("Short Hop") TM_L("Both") TM_LABELS_END
    // In main::TechSparkleStyle order (main/settings.h).
    TM_LABELS_BEGIN(kSparkleStyle)
        TM_L("Flash") TM_L("Starlight") TM_L("Blossom (Small)") TM_L("Blossom") TM_L("Warp Star")
    TM_LABELS_END
    TM_LABELS_ASSERT(kDisplayPresets, kDispPresetCount, tm_disp_presets_match);
    TM_LABELS_ASSERT(kWho, 4, tm_disp_who_match);
    TM_LABELS_ASSERT(kPsaTargets, 3, tm_disp_psa_match);
    TM_LABELS_ASSERT(kFrameMeterModes, 3, tm_disp_fm_match);
    TM_LABELS_ASSERT(kComboCounterModes, main::kComboCounterModeCount, tm_disp_combo_match);
    TM_LABELS_ASSERT(kMatchHudModes, main::kMatchHudModeCount, tm_disp_hud_match);
    TM_LABELS_ASSERT(kViewerModes, 2, tm_disp_ivmode_match);
    TM_LABELS_ASSERT(kHitboxColors, main::kHitboxColorModeCount, tm_disp_hbcol_match);
    TM_LABELS_ASSERT(kDiDisplayChoices, main::kDiGuideModeCount + 1, tm_disp_di_match);
    TM_LABELS_ASSERT(kStudyModes, main::kStudyModeCount, tm_disp_study_match);
    TM_LABELS_ASSERT(kTimingMeter, main::kTimingMeterCount, tm_timing_meter_labels_match);
    TM_LABELS_ASSERT(kTechSparkle, main::kTechSparkleCount, tm_tech_sparkle_labels_match);
    TM_LABELS_ASSERT(kSparkleStyle, main::kSparkleStyleCount, tm_tech_sparkle_style_labels_match);
#endif

    static bool isSoloDisplayScope()
    {
        const MenuScope* sc = menuScope();
        return sc != NULL && sc->soloP1Values;
    }

    u8 matchDisplayPreset(const main::Settings& s, bool solo)
    {
        bool hb = solo ? ((s.display.hitboxes & display::kWhoHuman) != 0) : (s.display.hitboxes == display::kWhoBoth);
        bool hbOff = solo ? ((s.display.hitboxes & display::kWhoHuman) == 0) : (s.display.hitboxes == 0);
        bool env = s.display.envCollision != 0;
        bool mdl = solo ? ((s.display.models & display::kWhoHuman) != 0) : (s.display.models == display::kWhoBoth);
        bool mdlOff = solo ? ((s.display.models & display::kWhoHuman) == 0) : (s.display.models == 0);
        bool stg = s.display.stageModel != 0;
        bool fx = s.display.effects != 0;
        bool hud = s.display.hud == main::kMatchHudOn;
        if (hbOff && !env && mdl && stg && fx && hud)
        {
            return static_cast<u8>(kDispPresetDefault);
        }
        if (hb && !env && mdlOff && stg && !fx && hud)
        {
            return static_cast<u8>(kDispPresetHitboxes);
        }
        if (hbOff && env && mdl && !stg && !fx && hud)
        {
            return static_cast<u8>(kDispPresetEnvironment);
        }
        return static_cast<u8>(kDispPresetCustom);
    }

    void applyDisplayPreset(main::Settings& s, u8 preset, bool solo)
    {
        main::DisplaySettings& d = s.display;
        u8 whoMask = solo ? static_cast<u8>(display::kWhoHuman) : static_cast<u8>(display::kWhoBoth);
        if (preset == kDispPresetHitboxes)
        {
            d.hitboxes = solo ? static_cast<u8>(d.hitboxes | whoMask) : whoMask;
            d.envCollision = 0;
            d.models = solo ? static_cast<u8>(d.models & ~whoMask) : 0;
            d.stageModel = 1;
            d.effects = 0;
            d.hud = 1;
        }
        else if (preset == kDispPresetEnvironment)
        {
            d.hitboxes = solo ? static_cast<u8>(d.hitboxes & ~whoMask) : 0;
            d.envCollision = 1;
            d.models = solo ? static_cast<u8>(d.models | whoMask) : whoMask;
            d.stageModel = 0;
            d.effects = 0;
            d.hud = 1;
        }
        else
        {
            d.hitboxes = solo ? static_cast<u8>(d.hitboxes & ~whoMask) : 0;
            d.envCollision = 0;
            d.models = solo ? static_cast<u8>(d.models | whoMask) : whoMask;
            d.stageModel = 1;
            d.effects = 1;
            d.hud = 1;
        }
    }

    void syncDisplayPresetScratch()
    {
        menuScratch()[kBttDispPresetScratchOffset] = matchDisplayPreset(main::settings(), isSoloDisplayScope());
    }

    static bool displayPresetGate()
    {
        syncDisplayPresetScratch();
        return true;
    }

    static void displayPresetChanged()
    {
        bool solo = isSoloDisplayScope();
        u8 v = menuScratch()[kBttDispPresetScratchOffset];
        if (v >= kDispPresetCustom)
        {
            if (matchDisplayPreset(main::settings(), solo) == kDispPresetCustom)
            {
                return;
            }
            v = kDispPresetDefault;
        }
        applyDisplayPreset(main::settings(), v, solo);
        menuScratch()[kBttDispPresetScratchOffset] = v;
    }

    static bool dispActive(bool on, u8 val)
    {
        return on && val != 0;
    }

    static bool dispActiveWho(bool on, u8 val)
    {
        if (!on)
        {
            return false;
        }
        return isSoloDisplayScope() ? ((val & display::kWhoHuman) != 0) : (val != 0);
    }

    static bool frameMeterChildEnabled()
    {
        return main::extraLoaded() && main::settings().general.actionLog != 0;
    }

    static bool inputViewerChildEnabled()
    {
        return dispActiveWho(main::extraLoaded(), main::settings().display.inputViewer);
    }

    static bool hitboxColorsEnabled()
    {
        return dispActiveWho(main::extraLoaded(), main::settings().display.hitboxes);
    }

    static bool heatmapChildEnabled()
    {
        return dispActiveWho(main::extraLoaded(), main::settings().display.heatmap);
    }

    static bool movementFxStyleEnabled()
    {
        return main::extraLoaded() && main::settings().osd.techSparkle != main::kTechSparkleOff;
    }

    static bool diDisplayRowGate()
    {
        const main::Settings& s = main::settings();
        u8 v = s.general.diDisplay != 0
                   ? static_cast<u8>((s.display.diVectorMode < main::kDiGuideModeCount ? s.display.diVectorMode : 0) + 1)
                   : 0u;
        menuScratch()[kDiDisplayScratchOffset] = v;
        return main::extraDiRow();
    }

    static void diDisplayRowChanged()
    {
        u8 v = menuScratch()[kDiDisplayScratchOffset];
        main::Settings& s = main::settings();
        if (v == 0)
        {
            s.general.diDisplay = 0;
            s.display.diVectorMode = 0;
        }
        else
        {
            s.general.diDisplay = 1;
            s.display.diVectorMode = static_cast<u8>(v - 1 < main::kDiGuideModeCount ? v - 1 : 0);
        }
    }

    static bool ledgeHudChildEnabled()
    {
        return main::settings().general.ledgeHud != 0;
    }

#ifndef __MWERKS__
#define TM_METER_BIT(name, bit)                                                                             \
    TM_ROW(::tm::ui::kKindToggle, ::tm::ui::kFlagBit, TM_FIELD(comboTrainer.enabledMeters), (bit), 1, 0,    \
           name, NULL, NULL, main::extraLoaded)

    static const Option kRows[] = {
        TM_ROW_CHOICE_P(::tm::ui::kFlagScratch, kBttDispPresetScratchOffset, kDispPresetCount, kDispPresetDefault,
                        "Display Preset", kDisplayPresets, displayPresetChanged, displayPresetGate),
        TM_ROW_CHOICE_P(0, TM_FIELD(general.actionLog), 3, 0, "Frame Meter", kFrameMeterModes, NULL, main::extraLoaded),
        TM_ROW_CHOICE_P(::tm::ui::kFlagHideWhenDisabled, TM_FIELD(inputViewerOpts.moveFrameData),
                        main::kStudyModeCount, main::kStudyOff, "Move Frame Data", kStudyModes, NULL,
                        frameMeterChildEnabled),
        TM_ROW_CHOICE_P(0, TM_FIELD(display.inputViewer), 4, 0, "Input Viewer", kWho, NULL, main::extraLoaded),
        TM_ROW_CHOICE_P(::tm::ui::kFlagHideWhenDisabled, TM_FIELD(inputViewerOpts.mode), 2, 0,
                        "Remapped Buttons", kViewerModes, NULL, inputViewerChildEnabled),
        TM_ROW(::tm::ui::kKindToggle, ::tm::ui::kFlagHideWhenDisabled, TM_FIELD(inputViewerOpts.labels), 0, 1, 0,
               "Button Labels", NULL, NULL, inputViewerChildEnabled),
        TM_CHOICE_P("Combo Counter", general.comboCounter, kComboCounterModes, main::kComboCounterModeCount, 0, NULL),
        TM_CHOICE_P("Hitboxes", display.hitboxes, kWho, 4, 0, syncDisplayPresetScratch),
        TM_ROW_CHOICE_P(::tm::ui::kFlagHideWhenDisabled, TM_FIELD(display.hitboxColorMode), main::kHitboxColorModeCount, 0,
                        "Hitbox Colors", kHitboxColors, NULL, hitboxColorsEnabled),
        TM_ROW_CHOICE_P(::tm::ui::kFlagScratch, kDiDisplayScratchOffset, main::kDiGuideModeCount + 1, 0,
                        "DI Display", kDiDisplayChoices, diDisplayRowChanged, diDisplayRowGate),
        TM_MENU("Overlays & Bars", P_HUD_OVERLAYS),
        TM_MENU("Models & Stage", P_SCENE_VIS),
        TM_MENU("Theme", P_THEME),
        TM_MENU("Debug & Collision", P_DEBUG)
    };

    static const Option kHudOverlaysRows[] = {
        TM_MENU("P1 Action Overlays", P_HMN_OVERLAYS),
        TM_MENU("CPU Action Overlays", P_CPU_OVERLAYS),
        TM_ROW_CHOICE_P(0, TM_FIELD(osd.timingMeter), main::kTimingMeterCount, main::kTimingMeterOff,
                        "Input Timing Bar", kTimingMeter, NULL, main::extraLoaded),
        TM_ROW_CHOICE_P(0, TM_FIELD(osd.techSparkle), main::kTechSparkleCount, main::kTechSparkleOff,
                        "Movement FX", kTechSparkle, NULL, main::extraLoaded),
        TM_ROW_CHOICE_P(::tm::ui::kFlagHideWhenDisabled, TM_FIELD(osdPresets.techSparkleStyle),
                        main::kSparkleStyleCount, main::kSparkleStyleFlash, "Effect Style", kSparkleStyle, NULL,
                        movementFxStyleEnabled),
        TM_MENU("Fighter Bars", P_COMBO_METERS),
        TM_TOGGLE("Ledgedash HUD", general.ledgeHud, 0, NULL),
        TM_ROW(::tm::ui::kKindInt, ::tm::ui::kFlagHideWhenDisabled, TM_FIELD(general.ledgeMaxFrames), 30, 64, 50,
               "Max Frames", "%df", NULL, ledgeHudChildEnabled),
        TM_ROW(::tm::ui::kKindToggle, ::tm::ui::kFlagHideWhenDisabled, TM_FIELD(general.ledgeGalint), 0, 1, 1,
               "Show GALINT", NULL, NULL, ledgeHudChildEnabled),
        TM_ROW(::tm::ui::kKindToggle, ::tm::ui::kFlagHideWhenDisabled, TM_FIELD(general.ledgePanel), 0, 1, 1,
               "Show Summary", NULL, NULL, ledgeHudChildEnabled)
    };

    static const Option kComboMetersRows[] = {
        TM_METER_BIT("Hitlag Bar", main::kMeterHitlag),
        TM_METER_BIT("Hitstun Bar", main::kMeterHitstun),
        TM_METER_BIT("Shieldstun Bar", main::kMeterShieldstun),
        TM_METER_BIT("DI Stick Ring", main::kMeterDi),
        TM_METER_BIT("IASA Bar", main::kMeterIasa),
        TM_METER_BIT("Ledge Invincibility", main::kMeterLedgeIntang),
        TM_METER_BIT("Invincibility Bar", main::kMeterIntang),
        TM_ROW_CHOICE_P(0, TM_FIELD(comboTrainer.meterNumbers), main::kStudyModeCount, main::kStudyOff,
                        "Frame Numbers", kStudyModes, NULL, main::extraLoaded)
    };

    static const Option kSceneVisRows[] = {
        TM_CHOICE_P("Fighter Models", display.models, kWho, 4, 3, syncDisplayPresetScratch),
        TM_TOGGLE("Stage Model", display.stageModel, 1, syncDisplayPresetScratch),
        TM_TOGGLE("Effects", display.effects, 1, syncDisplayPresetScratch),
        TM_CHOICE_P("Match HUD", display.hud, kMatchHudModes, main::kMatchHudModeCount, main::kMatchHudOn,
                    syncDisplayPresetScratch)
    };

    static const Option kDebugRows[] = {
        TM_ROW_CHOICE_P(0, TM_FIELD(inputViewerOpts.hitboxArrows), main::kStudyModeCount, main::kStudyOff,
                        "Launch-Angle Arrows", kStudyModes, NULL, main::extraLoaded),
        TM_ROW_CHOICE_P(0, TM_FIELD(display.heatmap), 4, 0, "Hitbox Heatmap", kWho, NULL, main::extraLoaded),
        TM_ROW(::tm::ui::kKindToggle, ::tm::ui::kFlagHideWhenDisabled, TM_FIELD(display.heatmapBounds), 0, 1, 0,
               "Heatmap Bounds", NULL, NULL, heatmapChildEnabled),
        TM_ROW(::tm::ui::kKindInt, ::tm::ui::kFlagHideWhenDisabled, TM_FIELD(display.heatmapOpacity), 20, 100, 60,
               "Heatmap Opacity", "%d%%", NULL, heatmapChildEnabled),
        TM_ROW(::tm::ui::kKindInt, ::tm::ui::kFlagHideWhenDisabled, TM_FIELD(display.heatmapColorFrames), 1, 30, 5,
               "Heatmap Color Step", "%df", NULL, heatmapChildEnabled),
        TM_ROW_CHOICE_P(0, TM_FIELD(display.grabVisualizer), 4, 0, "Grab / Tether Boxes", kWho, NULL,
                        main::extraLoaded),
        TM_ROW_CHOICE_P(0, TM_FIELD(stageOptions.ledgeGrabBox), 4, 0, "Ledge-Grab Box", kWho, NULL,
                        main::extraLoaded),
        TM_TOGGLE("Stage Collision", display.envCollision, 0, syncDisplayPresetScratch),
        TM_ROW_CHOICE_P(0, TM_FIELD(display.psaInspector), 3, 0, "Move Script (PSA)", kPsaTargets, NULL, main::extraLoaded),
        TM_MENU("P1 Info Display", P_HMN_INFO),
        TM_MENU("CPU Info Display", P_CPU_INFO),
        TM_TOGGLE("Debug Overlay", display.debugOverlay, 0, NULL)
    };
#undef TM_METER_BIT
    TM_STATIC_ASSERT(TM_COUNT(kRows) + TM_COUNT(kHudOverlaysRows) + TM_COUNT(kComboMetersRows)
                         + TM_COUNT(kSceneVisRows) + TM_COUNT(kDebugRows)
                         == kDisplayRowCount,
                     display_row_count);

    extern const Page kDisplayOptions = TM_PAGE("Display", kRows);
    extern const Page kHudOverlays = TM_PAGE("Overlays & Bars", kHudOverlaysRows);
    extern const Page kComboMeters = TM_PAGE("Fighter Bars", kComboMetersRows);
    extern const Page kSceneVis = TM_PAGE("Models & Stage", kSceneVisRows);
    extern const Page kDebug = TM_PAGE("Debug & Collision", kDebugRows);
#else
#define TM_PAGE_GEN_DISPLAY_OPTIONS
#include "page_specs_gen.h"
#undef TM_PAGE_GEN_DISPLAY_OPTIONS
#endif
}
}
}
