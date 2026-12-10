#include "extra2/module.h"

#include <types.h>

#include "extra/curated_menu.h"
#include "extra/character_rng.h"
#include "extra/break_targets.h"
#include "extra/combo_trainer.h"
#include "extra/credits_modal.h"
#include "extra/curated_isolation.h"
#include "extra/drill_hud.h"
#include "extra/drill_practice_driver.h"
#include "extra/extra2_bridge.h"
#include "extra/fighter_mechanics.h"
#include "extra/item_training.h"
#include "extra/lab_tools.h"
#include "extra/ledge_pocket_draw.h"
#include "extra/menu_descriptions.h"
#include "extra/menu_summaries.h"
#include "extra/module.h"
#include "extra/olimar_lab.h"
#include "extra/pplus_tech_tracker.h"
#include "extra/scenario_presets.h"
#include "extra/stage_options.h"
#include "extra/movement_fx.h"
#include "extra/theme_ini.h"
#include "extra/timing_meter.h"
#include "extra/tms_streamer.h"
#include "extra/wolf_flash.h"
#include "main/extra.h"
#include "main/game/code_menu.h"
#include "main/game/overlays.h"
#include "main/game/training_controller.h"
#include "main/game/training_damage.h"
#include "main/gfx/draw.h"
#include "main/lab_internal.h"
#include "main/module.h"
#include "main/record/hud.h"
#include "main/savestate/snapshot.h"
#include "main/settings.h"
#include "main/ui/hud_layout.h"
#include "main/ui/pages/scenarios.h"
#include "main/ui/settings_modal.h"
#include "shared/game/scene.h"
#include "shared/log.h"
#include "shared/version.h"

// The Training-only extra2 module (kind "XTR2", ID 21585): co-located in
// Heaps::PokemonResource strictly in Training Mode right after `extra`
// (with AssistFigureResource fallback on custom modpacks), linked against
// `match` and `extra`, and unloaded first (LIFO: extra2 -> extra -> match)
// before scMelee::exit. Keeps core `extra` lean enough for both Offline VS
// Poke-Ball-on fallback (AssistFigureResource) and sqReplay (PokemonResource
// >= 636.5 KiB free floor).
namespace tm {
namespace extra2 {
    using namespace extra;

    static void onPreRender(const game::MatchState& match)
    {
        themeIniStep();
        scenarioPresetsOnRender(match);
        drillPracticeApplyHudVisibility(match);
    }

    static bool wantsRender2d(const game::MatchState& match, bool modalUp, bool liveTrain)
    {
        bool drawDrill = !modalUp && (drillHudHook(0, NULL) & 1u) != 0u;
        bool drawScen = liveTrain && scenarioPresetsWantsDraw(match);
        bool drawRush = liveTrain && breakTargetsActive();
        bool drawMeters = liveTrain && main::settings().comboTrainer.enabledMeters != 0u;
        bool drawTiming = liveTrain && main::settings().osd.timingMeter != main::kTimingMeterOff;
        bool drawCredits = creditsModalVisible();
        return drawDrill || drawScen || drawRush || drawMeters || drawTiming || drawCredits;
    }

    static void onRender2d(const game::MatchState& match, bool modalUp, bool liveTrain, u32 layer)
    {
        if (layer == 0u)
        {
            if (liveTrain && main::settings().comboTrainer.enabledMeters != 0u)
            {
                comboTrainerDraw2d(match);
            }
            if (liveTrain && main::settings().osd.timingMeter != main::kTimingMeterOff)
            {
                timingMeterDraw2d(match);
            }
            if (!modalUp && (drillHudHook(0, NULL) & 1u) != 0u)
            {
                drillHudDraw(match);
            }
            return;
        }
        if (layer == 1u)
        {
            if (liveTrain && scenarioPresetsWantsDraw(match))
            {
                scenarioPresetsDraw(match);
            }
            if (liveTrain && breakTargetsActive())
            {
                breakTargetsDraw(match);
            }
            return;
        }
        if (creditsModalVisible())
        {
            creditsModalDraw();
        }
    }

    static void onFrame()
    {
        scenarioPresetsFrame();
        comboTrainerFrame();
        itemTrainingStep();
        drillPracticeFrame();
        drillHudFrame();
        techTrackerFrame();
        movementFxFrame();
        wolfFlashFrame();
        timingMeterFrame();
        breakTargetsFrame();
    }

    static void onComboReset()
    {
        comboTrainerReset();
        drillHudSavestateReset();
        drillPracticeReset();
        itemTrainingOnSavestateLoad();
        fighterMechanicsOnSavestateLoad();
        techTrackerReset();
        movementFxReset();
        wolfFlashReset();
        timingMeterReset();
        breakTargetsReset();
    }

    static void onTimingAndPracticeDraw(const game::MatchState& match)
    {
        timingMeterDraw(match);
        wolfFlashDraw3d(match);
        drillPracticeDraw(match);
        breakTargetsDraw3d(match);
        ledgePocketDraw3d(match);
        scenarioPresetsDraw3d(match);
    }

    static u32 onDrillHook(u32 phase, gfPadStatus* pads)
    {
        if (pads != NULL)
        {
            u32 rushBits = breakTargetsHook(phase, pads);
            return rushBits | drillHudHook(phase, pads);
        }
        u32 bits = drillHudHook(phase, pads);
        if (scenarioPresetsWantsCpuPreempt())
        {
            bits |= 128u;
        }
        if (main::settings().stageOptions.ledgeGrabBox != 0u || scenarioPresetsWants3dDraw())
        {
            bits |= 8u;
        }
        if (breakTargetsActive())
        {
            if (phase == 2u && !breakTargetsModalOpen())
            {
                ui::layout::setLabBand(ui::layout::comboBreakHudBox(gfx::widescreen()));
            }
            bits |= 1u | 8u;
            if (breakTargetsModalOpen())
            {
                bits |= 2u;
            }
        }
        return bits;
    }

    static bool onCpuStep(const cpu::Owner& who, const cpu::View& v, Fighter* f, cpu::Frame& out, u32 lastButtons)
    {
        if (drillPracticeCpuStep(who, v, f, out, lastButtons))
        {
            return true;
        }
        return scenarioPresetsCpuStep(who, v, f, out, lastButtons);
    }

    static void onSavedView(main::Settings& out)
    {
        scenarioPresetsSavedView(out);
        curatedIsolationSavedView(out);
    }

    static void onSwapOp(u32 op, const void* argA, const void* argB)
    {
        if (op == kE2PrepareSwap)
        {
            scenarioPresetsPrepareSwap();
            drillHudPrepareSwap();
            breakTargetsPrepareSwap();
            itemTrainingPrepareSwap();
            comboTrainerReset();
            drillPracticeReset();
            techTrackerReset();
            movementFxReset();
            wolfFlashReset();
            timingMeterReset();
            characterRngPrepareSwap();
        }
        else if (op == kE2RestoreSwap && argA != NULL && argB != NULL)
        {
            scenarioPresetsRestoreAfterSwap(*static_cast<const ui::pages::ScenarioMenuState*>(argA),
                                            *static_cast<const ui::pages::ScenarioExtMenuState*>(argB));
        }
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
        }
    }

    static u32 onQuery(u32 q, const void* arg)
    {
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
        if (q == kE2ScenarioWantsDraw && arg != NULL)
        {
            return scenarioPresetsWantsDraw(*static_cast<const game::MatchState*>(arg)) ? 1u : 0u;
        }
        if (q == kE2ScenarioPlateRows && arg != NULL)
        {
            return static_cast<u32>(scenarioPresetsPlateRows(*static_cast<const game::MatchState*>(arg)));
        }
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

    static u32 onTmsOp(u32 op, const void* ptr)
    {
        if (ptr == NULL)
        {
            return static_cast<u32>(savestate::kTmsErrInvalidArg);
        }
        const savestate::TmsOpArgs* args = static_cast<const savestate::TmsOpArgs*>(ptr);
        return savestate::tmsSlotOp(op, args->arg, args->loopPass, args->outMsg, args->notify);
    }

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

    static const Extra2Bridge kBridge = {
        kExtra2BridgeMagic,
        kExtra2BridgeVersion,
        static_cast<u16>(sizeof(Extra2Bridge)),
        onPreRender,
        wantsRender2d,
        onRender2d,
        onFrame,
        onComboReset,
        onTimingAndPracticeDraw,
        onDrillHook,
        onCpuStep,
        onSavedView,
        onSwapOp,
        onQuery,
        creditsMenuDesc,
        alterRow,
        alterEdited,
        characterRng,
        comboTrainerDraw,
        scenarioPresetsCall,
        olimarLabAction,
        menuSubmenuSummary,
        creditsModalHook,
        techTrackerHumanFighterLabel,
        stageOptions,
        onSettingsModal,
        record::hudDraw,
        game::codeMenuSync,
        lab::detail::stepMenuHook,
        game::trainingDamageStep,
        onTmsOp,
        onOverlaysOp,
        onTrainingControllerOp
    };

    // Training-only backing buffer for MenuDescNet (~42.9 KiB) inside extra2's
    // MEM2 .bss (already excluded from savestates by Slot 2), keeping
    // StockResource and Heaps::Network completely free of menu strings.
    static u32 s_menuDescBacking[(48 * 1024) / 4];

    static void detach();

    static bool attach(iface::Interface* iface)
    {
        if (iface->version != iface::kVersion || main::kModule.magic != iface::kModuleMagic
            || !game::trainingGameMode())
        {
            return false;
        }
        menuDescBindBacking(reinterpret_cast<u8*>(s_menuDescBacking), static_cast<u32>(sizeof(s_menuDescBacking)));
        game::overlaysAttach();
        comboTrainerAttach();
        techTrackerAttach();
        curatedIsolationAttach();
        scenarioPresetsAttach();
        stageOptionsAttach();
        characterRngAttach();
        movementFxAttach();
        themeIniAttach();
        wolfFlashAttach();
        timingMeterAttach();
        itemTrainingAttach();
        drillPracticeAttach();
        drillHudAttach();
        breakTargetsAttach();
        creditsModalAttach();
        ui::settingsModalAttach();
        game::codeMenuMatchAttach();
        if (!registerExtra2(&kBridge))
        {
            detach();
            return false;
        }
        TM_LOG("extra2: attached (Training curated modes) v%s\n", main::kModule.buildVersion);
        return true;
    }

    static void detach()
    {
        registerExtra2(NULL);
        game::trainingControllerRestore();
        game::trainingDamageRestore();
        game::codeMenuMatchDetach();
        creditsModalDetach();
        breakTargetsDetach();
        drillHudDetach();
        drillPracticeDetach();
        itemTrainingDetach();
        timingMeterDetach();
        tmsStreamerDetach();
        wolfFlashDetach();
        themeIniDetach();
        movementFxDetach();
        techTrackerDetach();
        scenarioPresetsDetach();
        curatedMenuUninstall();
        curatedIsolationDetach();
        characterRngDetach();
        stageOptionsDetach();
        comboTrainerDetach();
        game::overlaysDetach();
        menuDescUnbindBacking();
        TM_LOG("extra2: detaching\n");
    }

    const iface::ModuleInfo kModule = {
        iface::kModuleMagic,
        iface::kVersion,
        iface::kKindExtra2,
        TM_VERSION,
        attach,
        detach
    };
}
}
