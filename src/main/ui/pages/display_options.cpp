#include "main/display/display.h"
#include "main/extra.h"
#include "main/lab.h"
#include "main/ui/pages/page_strings.h"
#include "main/ui/pages/pages.h"

namespace tm {
namespace ui {
namespace pages {
#ifndef __MWERKS__
    TM_LABELS_BEGIN(kWho) TM_L("Off") TM_L("P1") TM_L("CPU") TM_L("Both") TM_LABELS_END
    TM_LABELS_BEGIN(kPsaTargets) TM_L("Off") TM_L("P1") TM_L("CPU") TM_LABELS_END
    TM_LABELS_BEGIN(kFrameMeterModes) TM_L("Off") TM_L("On") TM_LABELS_END
    TM_LABELS_BEGIN(kComboCounterModes) TM_L("Off") TM_L("True") TM_L("String (45f)") TM_LABELS_END
    TM_LABELS_BEGIN(kMatchHudModes) TM_L("On") TM_L("Timer Only") TM_L("Off") TM_LABELS_END
    TM_LABELS_BEGIN(kViewerModes) TM_L("Show Action") TM_L("Show Button") TM_LABELS_END
    TM_LABELS_BEGIN(kInputHistoryModes) TM_L("Off") TM_L("Left") TM_L("Right") TM_LABELS_END
    TM_LABELS_BEGIN(kHitboxColors)
        TM_L("Classic") TM_L("Sweetspots") TM_L("Priority")
    TM_LABELS_END
    TM_LABELS_BEGIN(kDiDisplayChoices)
        TM_L("Off") TM_L("Live DI") TM_L("Survival Guide") TM_L("Surv + Combo") TM_L("All (+ No DI)")
    TM_LABELS_END
    TM_LABELS_BEGIN(kStudyModes) TM_L("Off") TM_L("Frame Adv") TM_L("Always") TM_LABELS_END
    // In main::TimingBarMode order (main/settings.h).
    TM_LABELS_BEGIN(kTimingBar)
        TM_L("Off") TM_L("L-Cancel") TM_L("Wavedash")
    TM_LABELS_END
    // In main::MovementFxMode order (main/settings.h).
    TM_LABELS_BEGIN(kTechSparkle) TM_L("Off") TM_L("Perfect Wavedash") TM_L("Short Hop") TM_L("Both") TM_LABELS_END
    // In main::MovementFxStyle order (main/settings.h).
    TM_LABELS_BEGIN(kSparkleStyle)
        TM_L("Flash") TM_L("Starlight") TM_L("Blossom (Small)") TM_L("Blossom") TM_L("Warp Star")
    TM_LABELS_END
    // In main::ColorblindMode order (main/settings.h).
    TM_LABELS_BEGIN(kColorblindLabels)
        TM_L("Off") TM_L("Deuteran") TM_L("Protan") TM_L("Tritan")
    TM_LABELS_END
    TM_LABELS_ASSERT(kWho, 4, tm_disp_who_match);
    TM_LABELS_ASSERT(kPsaTargets, 3, tm_disp_psa_match);
    TM_LABELS_ASSERT(kFrameMeterModes, 2, tm_disp_fm_match);
    TM_LABELS_ASSERT(kComboCounterModes, main::kComboCounterModeCount, tm_disp_combo_match);
    TM_LABELS_ASSERT(kMatchHudModes, main::kMatchHudModeCount, tm_disp_hud_match);
    TM_LABELS_ASSERT(kViewerModes, 2, tm_disp_ivmode_match);
    TM_LABELS_ASSERT(kInputHistoryModes, main::kInputHistCount, tm_disp_ih_match);
    TM_LABELS_ASSERT(kHitboxColors, main::kHitboxColorModeCount, tm_disp_hbcol_match);
    TM_LABELS_ASSERT(kDiDisplayChoices, main::kDiGuideModeCount + 1, tm_disp_di_match);
    TM_LABELS_ASSERT(kStudyModes, main::kStudyModeCount, tm_disp_study_match);
    TM_LABELS_ASSERT(kTimingBar, main::kTimingBarCount, tm_timing_meter_labels_match);
    TM_LABELS_ASSERT(kTechSparkle, main::kMovementFxCount, tm_tech_sparkle_labels_match);
    TM_LABELS_ASSERT(kSparkleStyle, main::kMovementFxStyleCount, tm_tech_sparkle_style_labels_match);
    TM_LABELS_ASSERT(kColorblindLabels, main::kColorblindCount, tm_colorblind_labels_match);
#endif

    static bool isSoloDisplayScope()
    {
        const MenuScope* sc = menuScope();
        return sc != NULL && sc->soloP1Values;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static bool dispChildGate(u16 fieldOff, bool whoCheck)
    {
        if (!main::extraLoaded())
        {
            return false;
        }
        u8 val = reinterpret_cast<const u8*>(&main::settings())[fieldOff];
        return (whoCheck && isSoloDisplayScope()) ? ((val & display::kWhoHuman) != 0) : (val != 0);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static bool frameMeterChildEnabled()
    {
        if (!main::extraLoaded())
        {
            return false;
        }
        u8 val = main::settings().general.frameMeter;
        return isSoloDisplayScope() ? (val == main::kFrameMeterOn) : (val != 0);
    }

    static bool inputHistoryChildEnabled()
    {
        return dispChildGate(TM_FIELD(inputHistory.mode), false);
    }

    static bool inputViewerChildEnabled()
    {
        return dispChildGate(TM_FIELD(display.inputViewer), true)
               || dispChildGate(TM_FIELD(inputHistory.mode), false);
    }

    static bool hitboxColorsEnabled()
    {
        return dispChildGate(TM_FIELD(display.hitboxes), true);
    }

    static bool heatmapChildEnabled()
    {
        return dispChildGate(TM_FIELD(display.heatmap), true);
    }

    static bool movementFxStyleEnabled()
    {
        return dispChildGate(TM_FIELD(osd.movementFx), false);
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

    static void fighterTechOverlayChanged()
    {
        main::settings().stageOptions.wolfFlashGuide = main::kWolfFlashOff;
    }

    static bool ledgeHudChildEnabled()
    {
        return main::settings().general.ledgeHud != 0;
    }

    static void stunBarChanged()
    {
        u8& m = main::settings().comboTrainer.enabledMeters;
        if ((m & main::kMeterHitstun) != 0)
        {
            m |= static_cast<u8>(main::kMeterHitlag | main::kMeterShieldstun);
        }
        else
        {
            m &= static_cast<u8>(~(main::kMeterHitlag | main::kMeterShieldstun));
        }
    }

    static void invulnBarChanged()
    {
        u8& m = main::settings().comboTrainer.enabledMeters;
        if ((m & main::kMeterIntang) != 0)
        {
            m |= main::kMeterLedgeIntang;
        }
        else
        {
            m &= static_cast<u8>(~main::kMeterLedgeIntang);
        }
    }

    static bool debugOverlayGate()
    {
#if TM_TEST_TELEMETRY
        return true;
#else
        return false;
#endif
    }

#ifndef __MWERKS__
#define TM_METER_BIT(name, bit, cb)                                                                         \
    TM_ROW(::tm::ui::kKindToggle, ::tm::ui::kFlagBit, TM_FIELD(comboTrainer.enabledMeters), (bit), 1, 0,    \
           name, NULL, cb, main::extraLoaded)

    static const Option kRows[] = {
        TM_CHOICE_P("Hitboxes", display.hitboxes, kWho, 4, 0, NULL),
        TM_ROW_CHOICE_P(::tm::ui::kFlagHideWhenDisabled, TM_FIELD(display.hitboxColorMode), main::kHitboxColorModeCount, 0,
                        "Hitbox Colors", kHitboxColors, NULL, hitboxColorsEnabled),
        TM_ROW_CHOICE_P(::tm::ui::kFlagScratch, kDiDisplayScratchOffset, main::kDiGuideModeCount + 1, 0,
                        "DI Display", kDiDisplayChoices, diDisplayRowChanged, diDisplayRowGate),
        TM_MENU("Overlays & Cues", P_HUD_OVERLAYS),
        TM_CHOICE_P("Combo Counter", general.comboCounter, kComboCounterModes, main::kComboCounterModeCount, 0, NULL),
        TM_ROW_CHOICE_P(0, TM_FIELD(display.inputViewer), 4, 0, "Input Viewer", kWho, NULL, main::extraLoaded),
        TM_ROW_CHOICE_P(0, TM_FIELD(inputHistory.mode), main::kInputHistCount, main::kInputHistOff,
                        "Input History", kInputHistoryModes, NULL, main::extraLoaded),
        TM_ROW(::tm::ui::kKindToggle, ::tm::ui::kFlagHideWhenDisabled, TM_FIELD(inputHistory.bg), 0, 1, 1,
               "Background", NULL, NULL, inputHistoryChildEnabled),
        TM_ROW_CHOICE_P(::tm::ui::kFlagHideWhenDisabled, TM_FIELD(inputViewerOpts.mode), 2, 0,
                        "Remapped Buttons", kViewerModes, NULL, inputViewerChildEnabled),
        TM_ROW(::tm::ui::kKindToggle, ::tm::ui::kFlagHideWhenDisabled, TM_FIELD(inputViewerOpts.labels), 0, 1, 1,
               "Button Labels", NULL, NULL, inputViewerChildEnabled),
        TM_ROW_CHOICE_P(0, TM_FIELD(general.frameMeter), 2, 0, "Frame Meter", kFrameMeterModes, NULL, main::extraLoaded),
        TM_ROW_CHOICE_P(::tm::ui::kFlagHideWhenDisabled, TM_FIELD(inputViewerOpts.moveFrameData),
                        main::kStudyModeCount, main::kStudyOff, "Move Frame Data", kStudyModes, NULL,
                        frameMeterChildEnabled),
        TM_CHOICE_P("Match HUD", display.hud, kMatchHudModes, main::kMatchHudModeCount, main::kMatchHudOn, NULL),
        TM_CHOICE_P("Colorblind Mode", osd.colorblindMode, kColorblindLabels, main::kColorblindCount,
                    main::kColorblindOff, NULL),
        TM_MENU("Debug & Collision", P_DEBUG)
    };

    static const Option kHudOverlaysRows[] = {
        TM_MENU("Player Color Overlays", P_P1_OVERLAYS),
        TM_MENU("CPU Color Overlays", P_CPU_OVERLAYS),
        TM_ROW_CHOICE_P(0, TM_FIELD(osd.timingBar), main::kTimingBarCount, main::kTimingBarOff,
                        "Input Timing Bar", kTimingBar, NULL, main::extraLoaded),
        TM_ROW_CHOICE_P(0, TM_FIELD(osd.movementFx), main::kMovementFxCount, main::kMovementFxOff,
                        "Movement FX", kTechSparkle, NULL, main::extraLoaded),
        TM_ROW_CHOICE_P(::tm::ui::kFlagHideWhenDisabled, TM_FIELD(osdPresets.movementFxStyle),
                        main::kMovementFxStyleCount, main::kMovementFxStyleFlash, "Effect Style", kSparkleStyle, NULL,
                        movementFxStyleEnabled),
        TM_MENU("Overhead Indicators", P_COMBO_METERS),
        TM_TOGGLE("Ledgedash HUD", general.ledgeHud, 0, NULL),
        TM_ROW(::tm::ui::kKindToggle, ::tm::ui::kFlagHideWhenDisabled, TM_FIELD(general.ledgePanel), 0, 1, 1,
               "Show Summary", NULL, NULL, ledgeHudChildEnabled),
        TM_ROW(::tm::ui::kKindToggle, 0, TM_FIELD(inputViewerOpts.fighterTechOverlay), 0, 1, 0,
               "Fighter-Specific Tech", NULL, fighterTechOverlayChanged, main::extraLoaded),
        TM_ROW_CHOICE_P(::tm::ui::kFlagHideWhenDisabled, TM_FIELD(inputViewerOpts.threatRange), 4, 0,
                        "Threat Range", kWho, NULL, lab::studyModalAvailable)
    };

    static const Option kComboMetersRows[] = {
        TM_METER_BIT("Stun & Hitlag", main::kMeterHitstun, stunBarChanged),
        TM_METER_BIT("Actionable (IASA)", main::kMeterIasa, NULL),
        TM_METER_BIT("Invincibility", main::kMeterIntang, invulnBarChanged),
        TM_METER_BIT("DI Stick Ring", main::kMeterDi, NULL),
        TM_ROW_CHOICE_P(0, TM_FIELD(comboTrainer.meterNumbers), main::kStudyModeCount, main::kStudyOff,
                        "Frame Numbers", kStudyModes, NULL, main::extraLoaded)
    };

    static const Option kDebugRows[] = {
        TM_ROW_CHOICE_P(0, TM_FIELD(inputViewerOpts.hitboxArrows), main::kStudyModeCount, main::kStudyOff,
                        "Launch-Angle Arrows", kStudyModes, NULL, main::extraLoaded),
        TM_ROW_CHOICE_P(0, TM_FIELD(display.heatmap), 4, 0, "Hitbox Heatmap", kWho, NULL, main::extraLoaded),
        TM_ROW(::tm::ui::kKindToggle, ::tm::ui::kFlagHideWhenDisabled, TM_FIELD(display.heatmapBounds), 0, 1, 0,
               "Heatmap Bounds", NULL, NULL, heatmapChildEnabled),
        TM_ROW_CHOICE_P(0, TM_FIELD(display.grabVisualizer), 4, 0, "Grab / Tether Boxes", kWho, NULL,
                        main::extraLoaded),
        TM_ROW_CHOICE_P(0, TM_FIELD(stageOptions.ledgeGrabBox), 4, 0, "Ledge-Grab Box", kWho, NULL,
                        main::extraLoaded),
        TM_TOGGLE("Stage Collision", display.envCollision, 0, NULL),
        TM_CHOICE_P("Fighter Models", display.models, kWho, 4, 3, NULL),
        TM_TOGGLE("Stage Model", display.stageModel, 1, NULL),
        TM_TOGGLE("Effects", display.effects, 1, NULL),
        TM_ROW_CHOICE_P(0, TM_FIELD(display.psaInspector), 3, 0, "Move Script (PSA)", kPsaTargets, NULL, main::extraLoaded),
        TM_MENU("P1 Info Display", P_P1_INFO),
        TM_MENU("CPU Info Display", P_CPU_INFO),
        TM_ROW(::tm::ui::kKindFunc, ::tm::ui::kFlagHideWhenDisabled, 0, 0, 0, 0, "Move & Kill % Lab", NULL,
               lab::openMoveKbModal, lab::studyModalAvailable),
        TM_ROW(::tm::ui::kKindFunc, ::tm::ui::kFlagHideWhenDisabled, 0, 0, 0, 0, "Attack Stat Editor", NULL,
               lab::openAttackEditorModal, lab::studyModalAvailable),
        TM_ROW(::tm::ui::kKindToggle, ::tm::ui::kFlagHideWhenDisabled, TM_FIELD(display.debugOverlay), 0, 1, 0,
               "Debug Overlay", NULL, NULL, debugOverlayGate)
    };
#undef TM_METER_BIT
    TM_STATIC_ASSERT(TM_COUNT(kHudOverlaysRows) - 2 == kHudOverlaysFighterTechRow, hud_overlays_fto_row);
    TM_STATIC_ASSERT(TM_COUNT(kHudOverlaysRows) - 1 == kHudOverlaysThreatRangeRow, hud_overlays_threat_row);
    TM_STATIC_ASSERT(TM_COUNT(kRows) + TM_COUNT(kHudOverlaysRows) + TM_COUNT(kComboMetersRows) + TM_COUNT(kDebugRows)
                         == kDisplayRowCount,
                     display_row_count);

    extern const Page kDisplayOptions = TM_PAGE("Display", kRows);
    extern const Page kHudOverlays = TM_PAGE("Overlays & Cues", kHudOverlaysRows);
    extern const Page kComboMeters = TM_PAGE("Overhead Indicators", kComboMetersRows);
    extern const Page kDebug = TM_PAGE("Debug & Collision", kDebugRows);
#else
#define TM_PAGE_GEN_DISPLAY_OPTIONS
#include "page_specs_gen.h"
#undef TM_PAGE_GEN_DISPLAY_OPTIONS
#endif
}
}
}
