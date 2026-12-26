#include "extra2/module.h"

#include <string.h>
#include <types.h>

#ifndef TM_STUB_MODULE_ID
#define TM_STUB_MODULE_ID 21581
#endif

#if defined(TM_MODULE_EXTRA_LAB)
#define TM_E2_HAS_LAB 1
#define TM_E2_HAS_CHAR_LAB 1
#define TM_E2_HAS_SCEN 0
#define TM_E2_HAS_DRILLS 0
#define TM_E2_HAS_CHAR 0
#define TM_E2_KIND iface::kKindExtraLab
#define TM_E2_MOD_ID (TM_STUB_MODULE_ID + 5)
#define TM_E2_TAG "extra_lab"
#elif defined(TM_MODULE_EXTRA_SCEN)
#define TM_E2_HAS_LAB 0
#define TM_E2_HAS_CHAR_LAB 0
#define TM_E2_HAS_SCEN 1
#define TM_E2_HAS_DRILLS 0
#define TM_E2_HAS_CHAR 0
#define TM_E2_KIND iface::kKindExtraScen
#define TM_E2_MOD_ID (TM_STUB_MODULE_ID + 6)
#define TM_E2_TAG "extra_scen"
#elif defined(TM_MODULE_EXTRA_DRILLS)
#define TM_E2_HAS_LAB 0
#define TM_E2_HAS_CHAR_LAB 0
#define TM_E2_HAS_SCEN 0
#define TM_E2_HAS_DRILLS 1
#define TM_E2_HAS_CHAR 0
#define TM_E2_KIND iface::kKindExtraDrills
#define TM_E2_MOD_ID (TM_STUB_MODULE_ID + 7)
#define TM_E2_TAG "extra_drills"
#elif defined(TM_MODULE_EXTRA_CHAR)
#define TM_E2_HAS_LAB 0
#define TM_E2_HAS_CHAR_LAB 0
#define TM_E2_HAS_SCEN 0
#define TM_E2_HAS_DRILLS 0
#define TM_E2_HAS_CHAR 1
#define TM_E2_KIND iface::kKindExtraChar
#define TM_E2_MOD_ID (TM_STUB_MODULE_ID + 8)
#define TM_E2_TAG "extra_char"
#else
#error "extra2/module.cpp requires TM_MODULE_EXTRA_LAB, TM_MODULE_EXTRA_SCEN, TM_MODULE_EXTRA_DRILLS, or TM_MODULE_EXTRA_CHAR"
#endif

#define TM_E2_HAS_CURATED (TM_E2_HAS_SCEN || TM_E2_HAS_DRILLS || TM_E2_HAS_CHAR)

#include "extra/auto_fade.h"
#include "extra/combo_lab.h"
#include "extra/credits_modal.h"
#include "extra/extra2_bridge.h"
#include "extra/fighter_swap.h"
#include "extra/ledge_pocket_draw.h"
#include "extra/menu_descriptions.h"
#include "extra/menu_summaries.h"
#include "extra/module.h"
#include "extra/movement_fx.h"
#include "extra/pplus_tech_tracker.h"
#include "extra/stage_options.h"
#include "extra/theme_ini.h"
#include "extra/input_timing_bar.h"
#if TM_E2_HAS_LAB
#include "extra/adaptive_cpu.h"
#include "extra/hud_draw.h"
#include "extra/lab_tools.h"
#include "extra/study_tools.h"
#include "extra/tms_streamer.h"
#include "extra/lab_aids.h"
#include "main/record/hud.h"
#endif
#if TM_E2_HAS_CHAR_LAB
#include "extra/character_lab.h"
#include "extra/fighter_kits.h"
#include "extra/fighter_mechanics.h"
#include "extra/item_spawn.h"
#include "extra/olimar_lab.h"
#endif
#if TM_E2_HAS_CURATED
#include "extra/curated_isolation.h"
#include "extra/curated_menu.h"
#endif
#if TM_E2_HAS_SCEN || TM_E2_HAS_DRILLS
#include <so/so_module_accesser.h>

#include "extra/fighter_mechanics_logic.h"
#include "extra/olimar_lab.h"
#include "main/game/fighters.h"
#include "shared/game/mem.h"
#endif
#if TM_E2_HAS_SCEN
#include "extra/scenario_presets.h"
#endif
#if TM_E2_HAS_DRILLS
#include "extra/break_targets.h"
#include "extra/drill_core_engines.h"
#include "extra/drill_float_ps_engines.h"
#include "extra/drill_hud.h"
#include "extra/drill_practice_driver.h"
#include "extra/item_training.h"
#include "main/storage/notice.h"
#include "main/ui/scratch_layout.h"
#include "main/ui/suggested_osds.h"
#include "shared/drill_session.h"
#endif
#if TM_E2_HAS_CHAR
#include "extra/char_training.h"
#include "extra/olimar_lab.h"
#endif
#include "main/extra.h"
#include "main/game/code_menu.h"
#include "main/game/olimar_warp.h"
#include "main/game/overlays.h"
#include "main/game/training_controller.h"
#include "main/game/training_damage.h"
#include "main/gfx/draw.h"
#include "main/lab_internal.h"
#include "main/module.h"
#include "main/savestate/snapshot.h"
#include "main/services.h"
#include "main/settings.h"
#include "main/ui/hud_layout.h"
#include "main/ui/pages/olimar.h"
#include "main/ui/pages/pages.h"
#include "main/ui/pages/scenarios.h"
#include "main/ui/settings_modal.h"
#include "shared/game/scene.h"
#include "shared/log.h"
#include "shared/version.h"

// Training mode-family Slot-2 module compiled into four packed modules:
//   extra_lab    ("XLAB", ID 21586): General Training Lab
//   extra_scen   ("XSCN", ID 21587): Curated Scenarios (1..10)
//   extra_drills ("XDRL", ID 21588): Curated Skill Drills, BTT, Item Training
//   extra_char   ("XCHR", ID 21589): Character Training (per-fighter drills)
// Exactly one loads at scMelee::start in PokemonResource right after `extra`
// (AssistFigureResource fallback on custom modpacks) and unloads strictly LIFO.
namespace tm {
namespace extra2 {
    using namespace extra;

    static void onPreRender(const game::MatchState& match)
    {
        fighterSwapTick(match);
        themeIniStep();
#if TM_E2_HAS_SCEN
        scenarioPresetsOnRender(match);
#endif
#if TM_E2_HAS_DRILLS
        drillPracticeApplyHudVisibility(match);
#endif
#if TM_E2_HAS_CHAR
        charTrainingOnRender(match);
#endif
#if !TM_E2_HAS_SCEN && !TM_E2_HAS_DRILLS && !TM_E2_HAS_CHAR
        (void)match;
#endif
    }

    static bool wantsRender2d(const game::MatchState& match, bool modalUp, bool liveTrain)
    {
#if TM_E2_HAS_DRILLS
        bool drawDrill = !modalUp && (drillHudHook(0, NULL) & 1u) != 0u;
        bool drawBtt = liveTrain && breakTargetsActive();
#else
        (void)modalUp;
        bool drawDrill = false;
        bool drawBtt = false;
#endif
#if TM_E2_HAS_SCEN
        bool drawScen = liveTrain && scenarioPresetsWantsDraw(match);
#elif TM_E2_HAS_CHAR
        bool drawScen = liveTrain && charTrainingWantsDraw(match);
#else
        (void)match;
        bool drawScen = false;
#endif
        bool drawMeters = liveTrain && main::settings().comboTrainer.enabledMeters != 0u;
        bool drawTiming = liveTrain && main::settings().osd.timingBar != main::kTimingBarOff;
        bool drawCredits = creditsModalVisible();
#if TM_E2_HAS_LAB
        bool drawAdap = liveTrain && !extra2CpuInStandby()
                        && main::settings().cpu.options.control == cpu::kControlLab
                        && main::settings().cpu.options.adaptiveMode != cpu::kAdaptiveOff;
        drawCredits = drawCredits || drawAdap || studyToolsVisible() || labAidsWants2dDraw(match) || (liveTrain && match.training);
#endif
#if TM_E2_HAS_CHAR
        drawCredits = drawCredits || charTrainingPickerOpen();
#endif
        return drawDrill || drawScen || drawBtt || drawMeters || drawTiming || drawCredits;
    }

    static void onRender2d(const game::MatchState& match, bool modalUp, bool liveTrain, u32 layer)
    {
        if (layer == 0u)
        {
            if (liveTrain && main::settings().comboTrainer.enabledMeters != 0u)
            {
                comboLabDraw2d(match);
            }
            if (liveTrain && main::settings().osd.timingBar != main::kTimingBarOff)
            {
                inputTimingBarDraw2d(match);
            }
#if TM_E2_HAS_DRILLS
            if (!modalUp && (drillHudHook(0, NULL) & 1u) != 0u)
            {
                drillHudDraw(match);
            }
#else
            (void)modalUp;
#endif
            return;
        }
        if (layer == 1u)
        {
#if TM_E2_HAS_LAB
            if (liveTrain && match.training)
            {
                if (!extra2CpuInStandby() && main::settings().cpu.options.control == cpu::kControlLab
                    && main::settings().cpu.options.adaptiveMode != cpu::kAdaptiveOff)
                {
                    adaptiveCpuDraw(match);
                }
                drawCpuStatusTag(match, lab::menuOpen());
                labAidsDraw2d(match);
            }
#endif
#if TM_E2_HAS_SCEN
            if (liveTrain && scenarioPresetsWantsDraw(match))
            {
                scenarioPresetsDraw(match);
            }
#endif
#if TM_E2_HAS_CHAR
            if (liveTrain && charTrainingWantsDraw(match))
            {
                charTrainingDraw(match);
            }
#endif
#if TM_E2_HAS_DRILLS
            if (liveTrain && breakTargetsActive())
            {
                breakTargetsDraw(match);
            }
#endif
            return;
        }
#if TM_E2_HAS_LAB
        if (studyToolsVisible())
        {
            studyToolsDraw();
            return;
        }
#endif
        if (creditsModalVisible())
        {
            creditsModalDraw();
            return;
        }
#if TM_E2_HAS_CHAR
        if (charTrainingPickerOpen())
        {
            charTrainingDrawPicker(match);
        }
#endif
    }

    static void onFrame()
    {
        fighterSwapTick(game::matchState());
#if TM_E2_HAS_SCEN
        scenarioPresetsFrame();
#endif
        comboLabFrame();
#if TM_E2_HAS_DRILLS
        floatPsFrame();
        itemTrainingStep();
        drillPracticeFrame();
        drillHudFrame();
#endif
        techTrackerFrame();
        movementFxFrame();
        inputTimingBarFrame();
        autoFadeFrame();
#if TM_E2_HAS_LAB
        adaptiveCpuFrame();
        labItemFrame();
        studyToolsFrame();
        labAidsFrame();
#endif
#if TM_E2_HAS_DRILLS
        breakTargetsFrame();
#endif
#if TM_E2_HAS_CHAR
        charTrainingFrame();
#endif
    }

    static void onComboReset()
    {
        comboLabReset();
#if TM_E2_HAS_DRILLS
        floatPsResetTransient();
        drillHudSavestateReset();
        drillPracticeReset();
        itemTrainingOnSavestateLoad();
#endif
#if TM_E2_HAS_CHAR_LAB
        fighterMechanicsOnSavestateLoad();
        fighterKitsOnSavestateLoad();
        labItemOnSavestateLoad();
#endif
        techTrackerReset();
        movementFxReset();
        inputTimingBarReset();
        autoFadeResetRuntime();
#if TM_E2_HAS_LAB
        adaptiveCpuReset();
        labAidsResetTransient();
#endif
#if TM_E2_HAS_DRILLS
        breakTargetsReset();
#endif
#if TM_E2_HAS_CHAR
        charTrainingReset();
#endif
    }

    static void onTimingAndPracticeDraw(const game::MatchState& match)
    {
        inputTimingBarDraw(match);
#if TM_E2_HAS_DRILLS
        drillPracticeDraw(match);
        breakTargetsDraw3d(match);
#endif
        ledgePocketDraw3d(match);
#if TM_E2_HAS_LAB
        labAidsDraw3d(match);
#endif
#if TM_E2_HAS_SCEN
        scenarioPresetsDraw3d(match);
#endif
#if TM_E2_HAS_CHAR
        charTrainingDraw3d(match);
#endif
    }

    static u32 onDrillHook(u32 phase, gfPadStatus* pads)
    {
#if TM_E2_HAS_DRILLS
        if (pads != NULL)
        {
            u32 bttBits = breakTargetsHook(phase, pads);
            return bttBits | drillHudHook(phase, pads);
        }
        u32 bits = drillHudHook(phase, pads);
        if (main::settings().stageOptions.ledgeGrabBox != 0u)
        {
            bits |= 8u;
        }
        if (breakTargetsActive())
        {
            if (phase == 2u && !breakTargetsModalOpen())
            {
                ui::layout::setLabBand(ui::layout::breakTargetsHudBox(gfx::widescreen()));
            }
            bits |= 1u | 8u;
            if (breakTargetsModalOpen())
            {
                bits |= 2u;
            }
        }
        return bits;
#elif TM_E2_HAS_SCEN
        if (pads != NULL)
        {
            return 0u;
        }
        u32 bits = 0u;
        if (scenarioPresetsWantsTopBand(game::matchState()))
        {
            if (phase == 2u)
            {
                ui::layout::setLabBand(ui::layout::drillHudBox(gfx::widescreen()));
            }
            bits |= 1u;
        }
        if (scenarioPresetsWantsCpuPreempt())
        {
            bits |= 128u;
        }
        if (main::settings().stageOptions.ledgeGrabBox != 0u || scenarioPresetsWants3dDraw())
        {
            bits |= 8u;
        }
        return bits;
#elif TM_E2_HAS_CHAR
        if (pads != NULL)
        {
            return charTrainingHook(phase, pads);
        }
        u32 bits = charTrainingHook(phase, pads);
        if (main::settings().stageOptions.ledgeGrabBox != 0u)
        {
            bits |= 8u;
        }
        return bits;
#else
        if (pads != NULL)
        {
            return 0u;
        }
        if (phase == 2u)
        {
            const game::MatchState& match = game::matchState();
            if (labAidsWants2dDraw(match))
            {
                ui::layout::Box wb = labAidsTopBandBox(match, gfx::widescreen());
                ui::layout::Box cur = ui::layout::topBand();
                if (!ui::layout::empty(wb))
                {
                    if (ui::layout::empty(cur))
                    {
                        cur = wb;
                    }
                    else
                    {
                        if (wb.x0 < cur.x0) cur.x0 = wb.x0;
                        if (wb.y0 < cur.y0) cur.y0 = wb.y0;
                        if (wb.x1 > cur.x1) cur.x1 = wb.x1;
                        if (wb.y1 > cur.y1) cur.y1 = wb.y1;
                    }
                    ui::layout::setLabBand(cur);
                }
            }
        }
        u32 bits = main::settings().stageOptions.ledgeGrabBox != 0u ? 8u : 0u;
        if (labAidsWants3dDraw())
        {
            bits |= 8u;
        }
        if (labAidsWantsCpuPreempt())
        {
            bits |= 128u;
        }
        return bits;
#endif
    }

#if TM_E2_HAS_LAB || TM_E2_HAS_SCEN || TM_E2_HAS_DRILLS || TM_E2_HAS_CHAR
    static bool onCpuStep(const cpu::Owner& who, const cpu::View& v, Fighter* f, cpu::Frame& out, u32 lastButtons)
    {
#if TM_E2_HAS_LAB
        return labAidsCpuStep(who, v, f, out, lastButtons);
#elif TM_E2_HAS_DRILLS
        return drillPracticeCpuStep(who, v, f, out, lastButtons);
#elif TM_E2_HAS_CHAR
        return charTrainingCpuStep(who, v, f, out, lastButtons);
#else
        return scenarioPresetsCpuStep(who, v, f, out, lastButtons);
#endif
    }
#endif

#if TM_E2_HAS_CURATED
    static void onSavedView(main::Settings& out)
    {
#if TM_E2_HAS_SCEN
        scenarioPresetsSavedView(out);
#endif
#if TM_E2_HAS_CHAR
        charTrainingSavedView(out);
#endif
        curatedIsolationSavedView(out);
    }
#endif

    static void onSwapOp(u32 op, const void* argA, const void* argB)
    {
        if (op == kE2PrepareSwap)
        {
#if TM_E2_HAS_SCEN
            scenarioPresetsPrepareSwap();
#endif
#if TM_E2_HAS_DRILLS
            floatPsResetTransient();
            itemTrainingPrepareSwap();
            drillHudPrepareSwap();
            breakTargetsPrepareSwap();
            drillPracticeReset();
#endif
#if TM_E2_HAS_CHAR
            charTrainingPrepareSwap();
#endif
            comboLabReset();
            techTrackerReset();
            movementFxReset();
#if TM_E2_HAS_LAB
            adaptiveCpuReset();
            studyToolsPrepareSwap();
            labAidsResetTransient();
#endif
            autoFadeResetRuntime();
#if TM_E2_HAS_CHAR_LAB
            characterLabPrepareSwap();
            labItemPrepareSwap();
#elif TM_E2_HAS_SCEN || TM_E2_HAS_DRILLS
            olimarLabPrepareSwap();
#endif
            inputTimingBarReset();
        }
#if TM_E2_HAS_SCEN
        else if (op == kE2RestoreSwap && argA != NULL && argB != NULL)
        {
            scenarioPresetsRestoreAfterSwap(*static_cast<const ui::pages::ScenarioMenuState*>(argA),
                                            *static_cast<const ui::pages::ScenarioExtMenuState*>(argB));
        }
#endif
#if TM_E2_HAS_DRILLS
        else if (op == kE2PostSwapDone)
        {
            if (argA != NULL)
            {
                drillHudOnFighterSwap();
                breakTargetsOnFighterSwap();
            }
            if (drillHudActiveId() != 0)
            {
                drillPracticeReset();
            }
        }
        else if (op == kE2StageLayoutChanged)
        {
            if (breakTargetsActive())
            {
                breakTargetsOnStageLayoutChanged();
            }
            if (drillHudActiveId() != 0)
            {
                drillPracticeReset();
            }
        }
#elif TM_E2_HAS_CHAR
        else if (op == kE2PostSwapDone)
        {
            (void)argA;
            (void)argB;
            charTrainingOnFighterSwap();
        }
        else if (op == kE2StageLayoutChanged)
        {
            (void)argA;
            (void)argB;
            if (charTrainingActive())
            {
                charTrainingReset();
            }
        }
#else
        (void)argA;
        (void)argB;
#endif
    }

    static u32 onQuery(u32 q, const void* arg)
    {
#if TM_E2_HAS_DRILLS
        if (q == kE2CpuInStandby)
        {
            return drillPracticeCpuInStandby() ? 1u : 0u;
        }
        if (q == kE2BreakTargetsActive)
        {
            return breakTargetsActive() ? 1u : 0u;
        }
        if (q == kE2DrillHudId)
        {
            return static_cast<u32>(drillHudActiveId());
        }
#elif TM_E2_HAS_CHAR
        if (q == kE2CpuInStandby)
        {
            return charTrainingCpuInStandby() ? 1u : 0u;
        }
        if (q == kE2ScenarioWantsDraw && arg != NULL)
        {
            return charTrainingWantsDraw(*static_cast<const game::MatchState*>(arg)) ? 1u : 0u;
        }
        if (q == kE2ScenarioPlateRows && arg != NULL)
        {
            return static_cast<u32>(charTrainingPlateRows(*static_cast<const game::MatchState*>(arg)));
        }
#endif
#if TM_E2_HAS_SCEN
        if (q == kE2ScenarioWantsDraw && arg != NULL)
        {
            return scenarioPresetsWantsDraw(*static_cast<const game::MatchState*>(arg)) ? 1u : 0u;
        }
        if (q == kE2ScenarioPlateRows && arg != NULL)
        {
            return static_cast<u32>(scenarioPresetsPlateRows(*static_cast<const game::MatchState*>(arg)));
        }
#endif
        if (q == kE2StageDiState && arg != NULL)
        {
            stageOptionsDiState(*static_cast<DiStageLiveState*>(const_cast<void*>(arg)));
            return 1u;
        }
        if (q == kE2SettingsModalOpen)
        {
            return ui::settingsModalOpen() ? 1u : 0u;
        }
        return 0u;
    }

    static u32 onSettingsModal(u32 op, const void* arg)
    {
        if (op == 0u && arg != NULL)
        {
            return ui::settingsModalStep(*static_cast<const ui::SettingsModalInput*>(arg)) ? 1u : 0u;
        }
        if (op == 1u)
        {
            ui::settingsModalDraw();
        }
        return 0u;
    }

#if TM_E2_HAS_LAB
    static u32 onTmsOp(u32 op, const void* ptr)
    {
        if (ptr == NULL)
        {
            return static_cast<u32>(savestate::kTmsErrInvalidArg);
        }
        const savestate::TmsOpArgs* args = static_cast<const savestate::TmsOpArgs*>(ptr);
        return savestate::tmsSlotOp(op, args->arg, args->loopPass, args->outMsg, args->notify);
    }
#endif

#if TM_E2_HAS_LAB || TM_E2_HAS_CHAR
    static void onLabScenarioCall(int call)
    {
        if (call == main::kScenarioComboReposition)
        {
            comboLabRepositionCpu();
        }
#if TM_E2_HAS_LAB
        else if (call == main::kScenarioSettingsReset)
        {
            labAidsDiscardMechIso();
            labAidsResetTransient();
        }
        else if (call == main::kScenarioLabGiveItem)
        {
            labItemRequestGive();
        }
        else if (call == main::kScenarioLabClearItems)
        {
            labItemClearAll();
        }
#endif
    }
#endif

#if TM_E2_HAS_DRILLS
    static void onDrillsScenarioCall(int call)
    {
        if (call == main::kScenarioComboReposition)
        {
            comboLabRepositionCpu();
        }
        else if (call == main::kScenarioLabGiveItem)
        {
            if (ui::pages::practiceMenuState()->activeDrill == drills::kDrillItemTraining)
            {
                itemTrainingRequestRefill();
            }
        }
        else if (call == main::kScenarioPracticeChanged)
        {
            drillPracticeApplyMenu();
            if (ui::pages::practiceMenuState()->activeDrill == drills::kDrillItemTraining)
            {
                drillHudSyncItemConfig();
            }
            curatedMenuSyncDynamic();
        }
        else if (call == main::kScenarioStartFloatDjcDrill)
        {
            drillHudStartDrill(static_cast<u8>(drills::kDrillFloatDjc));
        }
        else if (call == main::kScenarioStopDrill)
        {
            drillHudDisable();
            if (drills::Session* sess = drills::sessionIn(main::services().settings()))
            {
                sess->drill = drills::kDrillNone;
                sess->drillRan = 0;
            }
        }
        else if (call == main::kScenarioResetDrillSettings)
        {
            ui::pages::PracticeMenuState* pm = ui::pages::practiceMenuState();
            u8 cur = pm->activeDrill;
            if (cur != drills::kDrillNone)
            {
                ui::resetDrillOsdSlot(main::settings(), cur, ui::pages::kPresetOff);
                PracticeConfig defCfg;
                practiceConfigDefaults(defCfg);
                pm->mode = 0u;
                memcpy(&pm->psAttackMode, &defCfg.psAttackMode, 9);
                ui::menuScratch()[ui::kPsMoveScratchOffset] = defCfg.psMovement;
                ui::menuScratch()[ui::kLedgeStartScratchOffset] = defCfg.ledgeStartMode;
                drillPracticeApplyMenu();
                coreDrillEnginesRepReset();
                floatPsResetTransient();
                drillPracticeReset();
                if (cur == drills::kDrillItemTraining)
                {
                    memset(ui::pages::itemMenuState(), 0, sizeof(ui::pages::ItemMenuState));
                    ui::menuScratch()[ui::kItemFuseScratchOffset] = 0u;
                    drillHudSyncItemConfig();
                }
                storage::notice(storage::kNoticeOk, "Drill settings reset");
            }
        }
    }
#endif

    static void onOverlaysOp(u32 op, bool live, const void* arg)
    {
        if (op == 0u && arg != NULL)
        {
            game::overlaysApply(live, *static_cast<const game::OverlayConfig*>(arg));
        }
        else if (op == 1u)
        {
            game::overlaysClear();
        }
        else if (op == 2u)
        {
            game::overlaysFixCamera(const_cast<void*>(arg));
        }
    }

    static u32 onTrainingControllerOp(u32 op, u32 arg)
    {
        if (op == 0u || op == 1u)
        {
            game::trainingControllerSuppress(arg, op == 0u);
            return 0u;
        }
        if (op == 2u)
        {
            return game::trainingControllerOwners();
        }
        if (op == 3u)
        {
            game::trainingControllerRestore();
        }
        return 0u;
    }

    static u32 onCreditsModal(u32 op, const main::MenuPad* pad)
    {
        u32 cmd = op & 0xFFu;
        u8 ctrlType = static_cast<u8>((op >> 8) & 0xFFu);
        u8 modalKind = static_cast<u8>((op >> 16) & 0xFFu);
#if TM_E2_HAS_LAB
        if (cmd == main::kCreditsAvailable && modalKind == 0xFFu)
        {
            return studyToolsVisible() ? 1u : 0u;
        }
        if (cmd == main::kCreditsForceClose)
        {
            studyToolsModalHook(cmd, 0u, ctrlType, pad);
            return creditsModalHook(op & 0xFFFFu, pad);
        }
        if (modalKind != 0u)
        {
            return studyToolsModalHook(cmd, modalKind, ctrlType, pad);
        }
        if (cmd == main::kCreditsStep && studyToolsVisible())
        {
            u32 sr = studyToolsModalHook(cmd, 0u, ctrlType, pad);
            if (sr != 0u)
            {
                return sr;
            }
        }
#else
        if (modalKind != 0u)
        {
            (void)ctrlType;
            return 0u;
        }
#endif
        return creditsModalHook(op & 0xFFFFu, pad);
    }

#if TM_E2_HAS_SCEN || TM_E2_HAS_DRILLS
    static bool curatedCharacterLab(int call)
    {
        if (!curatedMenuAllowsOlimar(curatedMenuActiveMode()))
        {
            if (call == main::kCharLabApply)
            {
                olimarLabNoOlimarFrame();
            }
            return false;
        }
        if (call == main::kCharLabApply && fighterSwapBusy())
        {
            return false;
        }
        if (call == main::kCharLabApply)
        {
            olimarLabSync();
        }
        else if (call != main::kCharLabOlimar && call != main::kCharLabOlimarP1)
        {
            return false;
        }
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        bool anyOlimar = false;
        bool p1Olimar = false;
        for (int i = 0; i < n; i++)
        {
            if (game::fighterKind(refs[i].entryId, false) != kFtOlimar)
            {
                continue;
            }
            anyOlimar = true;
            if (!refs[i].cpu)
            {
                p1Olimar = true;
            }
            if (call == main::kCharLabApply)
            {
                const soModuleEnumeration* m = game::fighterModules(refs[i].fighter);
                if (m != NULL && game::isRam(m->m_workManageModule))
                {
                    olimarLabApplyFighter(refs[i].fighter, m, game::fighterStatus(m), refs[i].playerNo, refs[i].cpu);
                }
            }
        }
        if (call == main::kCharLabApply)
        {
            if (!anyOlimar)
            {
                olimarLabNoOlimarFrame();
            }
            return false;
        }
        return call == main::kCharLabOlimar ? anyOlimar : p1Olimar;
    }

    static void curatedOlimarAction(u32 action, u32 dpadHeld, u32 dpadPressed)
    {
        if (action == main::kOlimarSavestateLoaded || curatedMenuAllowsOlimar(curatedMenuActiveMode()))
        {
            olimarLabAction(action, dpadHeld, dpadPressed);
        }
    }
#endif

    static const Extra2Bridge kBridge = {
        kExtra2BridgeMagic,
        kExtra2BridgeVersion,
        static_cast<u16>(sizeof(Extra2Bridge)),
        static_cast<u32>(TM_E2_MOD_ID),
        onPreRender,
        wantsRender2d,
        onRender2d,
        onFrame,
        onComboReset,
        onTimingAndPracticeDraw,
        onDrillHook,
#if TM_E2_HAS_LAB || TM_E2_HAS_SCEN || TM_E2_HAS_DRILLS || TM_E2_HAS_CHAR
        onCpuStep,
#else
        NULL,
#endif
#if TM_E2_HAS_CURATED
        onSavedView,
#else
        NULL,
#endif
        onSwapOp,
        onQuery,
        creditsMenuDesc,
#if TM_E2_HAS_LAB
        alterRow,
        alterEdited,
#else
        NULL,
        NULL,
#endif
#if TM_E2_HAS_CHAR_LAB
        characterLab,
#elif TM_E2_HAS_SCEN || TM_E2_HAS_DRILLS
        curatedCharacterLab,
#else
        NULL,
#endif
        comboLabDraw,
#if TM_E2_HAS_SCEN
        scenarioPresetsCall,
#elif TM_E2_HAS_DRILLS
        onDrillsScenarioCall,
#else
        onLabScenarioCall,
#endif
#if TM_E2_HAS_CHAR_LAB || TM_E2_HAS_CHAR
        olimarLabAction,
#elif TM_E2_HAS_SCEN || TM_E2_HAS_DRILLS
        curatedOlimarAction,
#else
        NULL,
#endif
        menuSubmenuSummary,
        onCreditsModal,
        techTrackerHumanFighterLabel,
        stageOptions,
        onSettingsModal,
#if TM_E2_HAS_LAB
        record::hudDraw,
#else
        NULL,
#endif
        game::codeMenuSync,
        lab::detail::stepMenuHook,
        game::trainingDamageStep,
#if TM_E2_HAS_LAB
        onTmsOp,
#else
        NULL,
#endif
        onOverlaysOp,
        onTrainingControllerOp,
        fighterSwapRow,
        fighterSwapChanged,
        fighterSwapApply,
        fighterSwapBusy,
        fighterSwapGrid,
        fighterSwapDrawPageOverlay,
#if TM_E2_HAS_CHAR_LAB
        fighterKitsInputOp,
#else
        NULL,
#endif
        game::warpOlimarPikminOp,
#if TM_E2_HAS_LAB
        adaptiveCpuBias,
        adaptiveCpuReset
#else
        NULL,
        NULL
#endif
    };

    // Training-only backing buffer for MenuDescNet inside the loaded Slot-2
    // module's MEM2 .bss (already excluded from savestates by Slot 2), keeping
    // StockResource and Heaps::Network completely free.
#include "menu_descriptions_size.inc"
    static u32 s_menuDescBacking[kMenuDescBackingWords];

    static void detach();

#if TM_E2_HAS_LAB
    static void onLabPageSync(u32 op)
    {
        if (op == 0u)
        {
            ui::pages::olimarSyncFromSettings();
        }
        else if (op == 1u)
        {
            ui::pages::autoSelectSlotOddsSide();
        }
        else if (op == 2u)
        {
            ui::pages::syncSlotOddsSide();
        }
    }
#elif TM_E2_HAS_SCEN || TM_E2_HAS_DRILLS
    static void onCuratedPageSync(u32 op)
    {
        if (op == 0u)
        {
            ui::pages::olimarSyncFromSettings();
        }
    }
#endif

    static void clearPageRows(ui::Page& pg)
    {
        pg.options = NULL;
        pg.count = 0;
    }

    static bool attach(iface::Interface* iface)
    {
        if (iface->version != iface::kVersion || main::kModule.magic != iface::kModuleMagic
            || !game::trainingGameMode())
        {
            return false;
        }
        menuDescBindBacking(reinterpret_cast<u8*>(s_menuDescBacking), static_cast<u32>(sizeof(s_menuDescBacking)));
        if (ui::Option* scenBuf = ui::pages::extra2ScenRowsBase())
        {
            ui::pages::initScenariosPage(scenBuf);
        }
#if TM_E2_HAS_LAB
        if (ui::Option* labBuf = ui::pages::extra2LabRowsBase())
        {
            ui::Option* p = labBuf;
            p = ui::pages::initRecordingPage(p);
            p = ui::pages::initFrameEditorPage(p);
            p = ui::pages::initRecordingSlotsPage(p);
            p = ui::pages::initSlotOddsPages(p);
            p = ui::pages::initOlimarPage(p);
            (void)p;
            ui::pages::setLabPageSync(onLabPageSync);
        }
#elif TM_E2_HAS_SCEN || TM_E2_HAS_DRILLS
        if (ui::Option* labBuf = ui::pages::extra2LabRowsBase())
        {
            ui::pages::initOlimarPage(labBuf);
            ui::pages::setLabPageSync(onCuratedPageSync);
        }
#endif
        game::overlaysAttach();
        comboLabAttach();
        techTrackerAttach();
#if TM_E2_HAS_CURATED
        curatedIsolationAttach();
#endif
#if TM_E2_HAS_SCEN || TM_E2_HAS_DRILLS
        olimarLabAttach();
#endif
#if TM_E2_HAS_SCEN
        scenarioPresetsAttach();
#endif
        stageOptionsAttach();
#if TM_E2_HAS_CHAR_LAB
        characterLabAttach();
        labItemAttach();
#endif
        movementFxAttach();
        themeIniAttach();
        inputTimingBarAttach();
        autoFadeAttach();
        fighterSwapAttach();
#if TM_E2_HAS_DRILLS
        floatPsAttach();
        itemTrainingAttach();
        drillPracticeAttach();
        drillHudAttach();
        breakTargetsAttach();
#endif
#if TM_E2_HAS_CHAR
        olimarLabAttach();
        charTrainingAttach();
#endif
        creditsModalAttach();
#if TM_E2_HAS_LAB
        adaptiveCpuAttach();
        studyToolsAttach();
        labAidsAttach();
#endif
        ui::settingsModalAttach();
        game::codeMenuMatchAttach();
        if (!registerExtra2(&kBridge))
        {
            detach();
            return false;
        }
        TM_LOG(TM_E2_TAG ": attached v%s\n", main::kModule.buildVersion);
        return true;
    }

    static void detach()
    {
        registerExtra2(NULL);
        game::trainingControllerRestore();
        game::trainingDamageRestore();
        game::codeMenuMatchDetach();
#if TM_E2_HAS_LAB
        labAidsDetach();
        studyToolsDetach();
        adaptiveCpuDetach();
#endif
        creditsModalDetach();
#if TM_E2_HAS_DRILLS
        breakTargetsDetach();
        drillHudDetach();
        drillPracticeDetach();
        itemTrainingDetach();
        floatPsDetach();
#endif
#if TM_E2_HAS_CHAR
        charTrainingDetach();
        olimarLabDetach();
#endif
        fighterSwapDetach();
        autoFadeDetach();
        inputTimingBarDetach();
#if TM_E2_HAS_LAB
        tmsStreamerDetach();
#endif
        themeIniDetach();
        movementFxDetach();
        techTrackerDetach();
#if TM_E2_HAS_SCEN
        scenarioPresetsDetach();
#endif
#if TM_E2_HAS_SCEN || TM_E2_HAS_DRILLS
        olimarLabDetach();
#endif
#if TM_E2_HAS_CURATED
        curatedMenuDetach();
        curatedIsolationDetach();
#endif
#if TM_E2_HAS_CHAR_LAB
        labItemDetach();
        characterLabDetach();
#endif
        stageOptionsDetach();
        comboLabDetach();
        game::overlaysDetach();
#if TM_E2_HAS_LAB
        ui::pages::setLabPageSync(NULL);
        ui::pages::detachRecordingPage();
        ui::pages::detachFrameEditorPage();
        ui::pages::detachSlotOddsPage();
        clearPageRows(ui::pages::kRecording);
        clearPageRows(ui::pages::kFrameEditor);
        clearPageRows(ui::pages::kRecordingSlots);
        clearPageRows(ui::pages::kSlotOdds);
        clearPageRows(ui::pages::kOlimar);
#elif TM_E2_HAS_SCEN || TM_E2_HAS_DRILLS
        ui::pages::setLabPageSync(NULL);
        clearPageRows(ui::pages::kOlimar);
#endif
        clearPageRows(ui::pages::kScenarios);
        menuDescUnbindBacking();
        TM_LOG(TM_E2_TAG ": detaching\n");
    }

    const iface::ModuleInfo kModule = {
        iface::kModuleMagic,
        iface::kVersion,
        TM_E2_KIND,
        TM_VERSION,
        attach,
        detach
    };
}
}
