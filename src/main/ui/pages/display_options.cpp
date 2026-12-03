#include "main/display/display.h"
#include "main/extra.h"
#include "main/ui/pages/page_strings.h"
#include "main/ui/pages/pages.h"

namespace tm {
namespace ui {
namespace pages {
#ifndef __MWERKS__
    TM_LABELS_BEGIN(kWho) TM_L("Off") TM_L("P1") TM_L("CPU") TM_L("Both") TM_LABELS_END
    TM_LABELS_BEGIN(kPsaTargets) TM_L("Off") TM_L("P1") TM_L("CPU") TM_LABELS_END
    TM_LABELS_BEGIN(kFrameMeterModes) TM_L("Off") TM_L("P1 Top") TM_L("CPU Top") TM_LABELS_END
    TM_LABELS_BEGIN(kViewerModes) TM_L("Actions") TM_L("Raw Pad") TM_LABELS_END
    TM_LABELS_BEGIN(kHitboxColors) TM_L("Default") TM_L("Property") TM_L("Priority") TM_LABELS_END
    TM_LABELS_BEGIN(kDiVectors)
        TM_L("Live Stick") TM_L("No DI") TM_L("In") TM_L("Out") TM_L("Up-In")
        TM_L("Up-Out") TM_L("Down-In") TM_L("Down-Out") TM_L("Survival")
    TM_LABELS_END
    TM_LABELS_ASSERT(kWho, 4, tm_disp_who_match);
    TM_LABELS_ASSERT(kPsaTargets, 3, tm_disp_psa_match);
    TM_LABELS_ASSERT(kFrameMeterModes, 3, tm_disp_fm_match);
    TM_LABELS_ASSERT(kViewerModes, 2, tm_disp_ivmode_match);
    TM_LABELS_ASSERT(kHitboxColors, 3, tm_disp_hbcol_match);
    TM_LABELS_ASSERT(kDiVectors, 9, tm_disp_divec_match);
#endif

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
        const MenuScope* sc = menuScope();
        return (sc != NULL && sc->soloP1Values) ? ((val & display::kWhoHuman) != 0) : (val != 0);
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

    static bool diVectorEnabled()
    {
        return dispActive(main::extraDiRow(), main::settings().general.diDisplay);
    }

#ifndef __MWERKS__
    static const Option kRows[] = {
        TM_ROW_CHOICE_P(0, TM_FIELD(general.actionLog), 3, 0, "Frame Meter", kFrameMeterModes, NULL, main::extraLoaded),
        TM_ROW_CHOICE_P(0, TM_FIELD(display.inputViewer), 4, 0, "Input Viewer", kWho, NULL, main::extraLoaded),
        TM_ROW_CHOICE_P(::tm::ui::kFlagHideWhenDisabled, TM_FIELD(inputViewerOpts.mode), 2, 0,
                        "Input Mapping", kViewerModes, NULL, inputViewerChildEnabled),
        TM_ROW(::tm::ui::kKindToggle, ::tm::ui::kFlagHideWhenDisabled, TM_FIELD(inputViewerOpts.labels), 0, 1, 0,
               "Button Labels", NULL, NULL, inputViewerChildEnabled),
        TM_TOGGLE("Combo Counter", general.comboCounter, 0, NULL),
        TM_CHOICE_P("Hitboxes", display.hitboxes, kWho, 4, 0, NULL),
        TM_ROW_CHOICE_P(::tm::ui::kFlagHideWhenDisabled, TM_FIELD(display.hitboxColorMode), 3, 0,
                        "Hitbox Colors", kHitboxColors, NULL, hitboxColorsEnabled),
        TM_ROW(::tm::ui::kKindToggle, TM_HALF(general.diDisplay), TM_FIELD(general.diDisplay), 0, 1, 0, "DI Display",
               NULL, NULL, main::extraDiRow),
        TM_ROW_CHOICE_P(::tm::ui::kFlagHideWhenDisabled, TM_FIELD(display.diVectorMode), 9, 0,
                        "DI Vector", kDiVectors, NULL, diVectorEnabled),
        TM_MENU("Boxes & Heatmap", P_COLLISION),
        TM_MENU("Overlays & Meters", P_HUD_OVERLAYS),
        TM_MENU("Theme", P_THEME),
        TM_MENU("Lab Debug", P_DEBUG)
    };

    static const Option kCollisionRows[] = {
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
        TM_TOGGLE("Stage Collision", display.envCollision, 0, NULL)
    };

    static const Option kHudOverlaysRows[] = {
        TM_MENU("P1 Overlays", P_HMN_OVERLAYS),
        TM_MENU("CPU Overlays", P_CPU_OVERLAYS),
        TM_MENU_IF("Floating Meters", P_COMBO_METERS, main::extraLoaded),
        TM_MENU("Ledgedash HUD", P_LEDGEDASH_HUD),
        TM_TOGGLE("Offline VS Displays", general.offlineVersus, 0, NULL)
    };

    static const Option kDebugRows[] = {
        TM_MENU("P1 Info Display", P_HMN_INFO),
        TM_MENU("CPU Info Display", P_CPU_INFO),
        TM_ROW_CHOICE_P(0, TM_FIELD(display.psaInspector), 3, 0, "PSA Debugger", kPsaTargets, NULL, main::extraLoaded),
        TM_TOGGLE("Debug Overlay", display.debugOverlay, 0, NULL),
        TM_TOGGLE("Match HUD", display.hud, 1, NULL),
        TM_CHOICE_P("Fighter Models", display.models, kWho, 4, 3, NULL),
        TM_TOGGLE("Stage Model", display.stageModel, 1, NULL),
        TM_TOGGLE("Effects", display.effects, 1, NULL)
    };
    TM_STATIC_ASSERT(TM_COUNT(kRows) + TM_COUNT(kCollisionRows) + TM_COUNT(kHudOverlaysRows) + TM_COUNT(kDebugRows)
                         == kDisplayRowCount,
                     display_row_count);

    extern const Page kDisplayOptions = TM_PAGE("Display", kRows);
    extern const Page kCollision = TM_PAGE("Boxes & Heatmap", kCollisionRows);
    extern const Page kHudOverlays = TM_PAGE("Overlays & Meters", kHudOverlaysRows);
    extern const Page kDebug = TM_PAGE("Lab Debug", kDebugRows);
#else
#define TM_PAGE_GEN_DISPLAY_OPTIONS
#include "page_specs_gen.h"
#undef TM_PAGE_GEN_DISPLAY_OPTIONS
#endif
}
}
}
