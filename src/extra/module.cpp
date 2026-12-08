#include "extra/module.h"

#include <cstdio>
#include <types.h>

#include "extra/action_log.h"
#include "extra/adaptive_cpu.h"
#include "extra/btt_menu.h"
#include "extra/character_rng.h"
#include "extra/combo_break_rush.h"
#include "extra/combo_trainer.h"
#include "extra/credits_modal.h"
#include "extra/curated_isolation.h"
#include "extra/di_display.h"
#include "extra/di_picker_core.h"
#include "extra/drill_core_engines.h"
#include "extra/drill_frame_snapshot.h"
#include "extra/drill_hover_ps_engines.h"
#include "extra/drill_hud.h"
#include "extra/drill_pplus_tech_engines.h"
#include "extra/drill_practice_driver.h"
#include "extra/fighter_swap.h"
#include "extra/frame_data.h"
#include "extra/grab_visualizer.h"
#include "extra/hitbox_colors.h"
#include "extra/hitbox_heatmap.h"
#include "extra/hud_draw.h"
#include "extra/input_viewer.h"
#include "extra/lab_tools.h"
#include "extra/ledge_pocket_draw.h"
#include "extra/menu_descriptions.h"
#include "extra/menu_summaries.h"
#include "extra/olimar_lab.h"
#include "extra/pplus_recovery.h"
#include "extra/pplus_tech_tracker.h"
#include "extra/psa_inspector.h"
#include "extra/replay_hud.h"
#include "extra/reversal_slots.h"
#include "extra/scenario_presets.h"
#include "extra/stage_geom.h"
#include "extra/stage_options.h"
#ifdef TM_ENABLE_TMS_STREAMER
#include "extra/tms_streamer.h"
#endif
#include "extra/tech_sparkle.h"
#include "extra/timing_meter.h"
#include "extra/ui_assets.h"
#include "extra/wolf_flash.h"
#include "main/cpu/script_source.h"
#include "main/extra.h"
#include "main/game/code_menu.h"
#include "shared/game/build_profile.h"
#include "main/game/match.h"
#include "main/game/overlays.h"
#include "main/game/ready_go_skip.h"
#include "main/game/replay_takeover.h"
#include "main/game/status_names.h"
#include "main/game/tracker.h"
#include "main/game/training_controller.h"
#include "main/game/training_damage.h"
#include "main/gfx/draw.h"
#include "main/lab.h"
#include "main/module.h"
#include "main/record/hud.h"
#include "main/record/slots.h"
#include "main/record/start_state.h"
#include "main/services.h"
#include "main/settings.h"
#include "main/storage/recording_file.h"
#include "main/ui/debug_overlay.h"
#include "main/ui/hud_layout.h"
#include "main/ui/info_display.h"
#include "main/ui/ledgedash_hud.h"
#include "main/ui/match_hud.h"
#include "main/ui/menu.h"
#include "main/ui/pages/pages.h"
#include "main/ui/settings_modal.h"
#include "shared/drill_session.h"
#include "shared/game/scene.h"
#include "shared/log.h"
#include "shared/per_char_bests.h"
#include "shared/replay_bridge.h"
#include "shared/version.h"

// The extra module: loaded next to the match module, into another heap, and
// linked against it (the Makefile hands elf2rel the match module's symbols),
// so it calls and reads the match module directly. It registers its services
// with the extra hooks, and logs one line per match from what it reads in the
// match module.

namespace tm {
namespace extra {
    enum {
        kLogAtFrame = 120, // tracker frame of the one log line per match
        kLineSize = 96
    };

    static bool s_logged = false;
    static bool s_vsReadOnly = false;
    static bool s_replaySession = false;
    static bool s_replayPromoted = false;
    static void syncReplayPromotion();

    // The match module's version and interface version (its data), the
    // tracker's frame and slot 0's status (its functions), and the trace
    // switch (its zero-filled data).
    static void describe(char* out, u32 cap)
    {
        const iface::ModuleInfo& match = main::kModule;
        const game::Tracked* t = game::tracked(0);
#if TM_TEST_TELEMETRY
        u32 traceFlag = game::g_trackerTrace;
#else
        u32 traceFlag = 0u;
#endif
        snprintf(out, cap, "extra: match v%s/%u, frame %d, slot 0 status %d, trace %u", match.buildVersion,
                 match.version, game::trackerFrame(), t != NULL ? t->cur.status : -1, traceFlag);
    }

    static void onRender(u32 call, const game::MatchState& match)
    {
        if (s_replaySession)
        {
            syncReplayPromotion();
        }
        if (!s_vsReadOnly)
        {
            fighterSwapTick(match);
            scenarioPresetsOnRender(match);
            drillPracticeApplyHudVisibility(match);
        }
        if (!match.running)
        {
            return;
        }
        char line[kLineSize];
        if (!s_logged && game::trackerFrame() >= kLogAtFrame)
        {
            s_logged = true;
            describe(line, sizeof(line));
            TM_LOG("%s (render call %u)\n", line, call);
        }
        const bool vsRo = s_vsReadOnly;
        const bool modalUp = ui::settingsModalOpen();
        const bool replayModal = s_replaySession && game::replayModalOpen();
        const bool liveHud = !modalUp && !match.paused && !lab::menuOpen() && !replayModal;
        const bool liveTrain = !vsRo && liveHud;
        bool drawDrill = !vsRo && !modalUp && (drillHudHook(0, NULL) & 1u) != 0u;
        bool drawAdap = (liveTrain || (s_replayPromoted && liveHud)) && !drillPracticeCpuInStandby()
                        && main::settings().cpu.options.control == cpu::kControlLab
                        && main::settings().cpu.options.adaptiveMode != cpu::kAdaptiveOff;
        bool drawScen = liveTrain && scenarioPresetsWantsDraw(match);
        bool drawRush = liveTrain && comboBreakRushActive();
        bool drawMeters = liveTrain && main::settings().comboTrainer.enabledMeters != 0u;
        bool drawTiming = liveTrain && main::settings().osd.timingMeter != main::kTimingMeterOff;
        bool drawLog = liveHud && main::settings().general.actionLog != main::kActionLogOff;
        bool drawCpuTag = liveTrain && match.training;
        bool drawCredits = creditsModalVisible();
        bool drawReplay = s_replaySession && replayHudWantsDraw(match);
        if (drawDrill || drawAdap || drawScen || drawRush || drawMeters || drawTiming || drawLog || drawCpuTag
            || drawCredits || drawReplay)
        {
            gfx::begin();
            if (drawMeters)
            {
                comboTrainerDraw2d(match);
            }
            if (drawTiming)
            {
                timingMeterDraw2d(match);
            }
            if (drawDrill)
            {
                drillHudDraw(match);
            }
            if (drawAdap)
            {
                adaptiveCpuDraw(match);
            }
            if (drawScen)
            {
                scenarioPresetsDraw(match);
            }
            if (drawRush)
            {
                comboBreakRushDraw(match);
            }
            if (drawLog)
            {
                actionLogDraw(match);
            }
            if (drawCpuTag)
            {
                drawCpuStatusTag(match, lab::menuOpen());
            }
            if (drawCredits)
            {
                creditsModalDraw();
            }
            if (drawReplay)
            {
                replayHudDraw(match);
            }
            gfx::end();
        }
    }

    // Once per finished tracker frame.
    static void onFrame()
    {
        if (s_vsReadOnly)
        {
            if (s_replaySession)
            {
                syncReplayPromotion();
                game::replayOnFrame();
            }
            extraFrameSnapshotCapture();
            frameDataFrame();
            coreDrillEnginesFrame();
            hoverPsFrame();
            pplusTechFrame();
            actionLogFrame();
            if (s_replayPromoted)
            {
                adaptiveCpuFrame();
                storage::recordingUpdate();
            }
            return;
        }
        fighterSwapTick(game::matchState());
        frameDataFrame();
        scenarioPresetsFrame();
        comboTrainerFrame();
        extraFrameSnapshotCapture();
        coreDrillEnginesFrame();
        hoverPsFrame();
        pplusTechFrame();
        drillPracticeFrame();
        drillHudFrame();
        techTrackerFrame();
        techSparkleFrame();
        wolfFlashFrame();
        timingMeterFrame();
        heatmapTick();
        adaptiveCpuFrame();
        comboBreakRushFrame();
        actionLogFrame();
    }

    static void onVsReadOnlyReset()
    {
        extraFrameSnapshotReset();
        frameDataReset();
        coreDrillEnginesSavestateReset();
        hoverPsResetTransient();
        pplusTechReset();
        actionLogReset();
    }

    static void onComboReset()
    {
        extraFrameSnapshotReset();
        frameDataReset();
        pplusRecoveryReset(-1);
        comboTrainerReset();
        coreDrillEnginesSavestateReset();
        hoverPsResetTransient();
        pplusTechReset();
        drillHudSavestateReset();
        drillPracticeReset();
        techTrackerReset();
        techSparkleReset();
        wolfFlashReset();
        timingMeterReset();
        comboBreakRushReset();
        actionLogReset();
    }

    static float osdTopStartYHook(bool isTopRight)
    {
        return hudOsdTopStartY(isTopRight, s_vsReadOnly);
    }

    static bool onCpuStep(const cpu::Owner& who, const cpu::View& v, Fighter* f, cpu::Frame& out, u32 lastButtons)
    {
        if (drillPracticeCpuStep(who, v, f, out, lastButtons))
        {
            return true;
        }
        return scenarioPresetsCpuStep(who, v, f, out, lastButtons);
    }

    static void onTimingAndPracticeDraw(const game::MatchState& match)
    {
        timingMeterDraw(match);
        wolfFlashDraw3d(match);
        drillPracticeDraw(match);
        comboBreakRushDraw3d(match);
        ledgePocketDraw3d(match);
        scenarioPresetsDraw3d(match);
    }

    static u32 onDrillHook(u32 phase, gfPadStatus* pads)
    {
        if (pads != NULL)
        {
            u32 rushBits = comboBreakRushHook(phase, pads);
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
        if (comboBreakRushActive())
        {
            if (phase == 2u && !comboBreakRushModalOpen())
            {
                ui::layout::setLabBand(ui::layout::comboBreakHudBox(gfx::widescreen()));
            }
            bits |= 1u | 8u;
            if (comboBreakRushModalOpen())
            {
                bits |= 2u;
            }
        }
        if (pads == NULL && phase == 2u && main::settings().general.actionLog != main::kActionLogOff)
        {
            int maxP = 2;
            for (int i = 0; i < game::kMaxTracked; i++)
            {
                const game::Tracked* t = game::tracked(i);
                if (t != NULL && t->used && !t->partner && t->playerNo + 1 > maxP)
                {
                    maxP = t->playerNo + 1;
                }
            }
            if (maxP > 2)
            {
                bool wide = gfx::widescreen();
                bool timerOn = (bits & 1u) == 0u;
                ui::layout::Box cur = ui::layout::topBand();
                ui::layout::Box strip = ui::layout::actionLogBox(wide, maxP, timerOn);
                ui::layout::Box merged = cur;
                if (merged.x1 <= merged.x0 || merged.y1 <= merged.y0)
                {
                    merged = strip;
                }
                else
                {
                    if (strip.x0 < merged.x0) merged.x0 = strip.x0;
                    if (strip.y0 < merged.y0) merged.y0 = strip.y0;
                    if (strip.x1 > merged.x1) merged.x1 = strip.x1;
                    if (strip.y1 > merged.y1) merged.y1 = strip.y1;
                }
                ui::layout::setLabBand(merged);
            }
        }
        return bits;
    }

    static const char* onOptionDesc(u8 pageId, u8 row)
    {
        if (pageId == ui::pages::P_COUNT && row == 11u)
        {
            return creditsMenuDesc();
        }
        return optionDesc(pageId, row);
    }

    static int onLedgeHud(bool draw)
    {
        if (draw)
        {
            ui::drawLedgedashHud();
            return 1;
        }
        return ui::ledgedashHudVisible() ? ui::ledgedashCells() : 0;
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

    static void onSavedView(main::Settings& out)
    {
        scenarioPresetsSavedView(out);
        curatedIsolationSavedView(out);
    }

    static void onMatchHud(u32 op, s32 arg, const game::MatchState* match)
    {
        if (op == 0u)
        {
            ui::showMatchTimer(arg);
        }
        else if (op == 1u)
        {
            ui::showComboCounter(arg);
        }
        else if (op == 2u)
        {
            ui::matchHudResetCounterCache();
        }
        else if (op == 3u && match != NULL)
        {
            ui::matchHudApply(*match);
        }
        else if (op == 4u)
        {
            for (int p = 0; p < 4; p++)
            {
                ui::hidePlayerDamageHud(p);
            }
        }
    }

    static void onOverlaysApply(bool live, const game::OverlayConfig* config)
    {
        if (config == NULL)
        {
            game::overlaysClear();
        }
        else
        {
            game::overlaysApply(live, *config);
        }
    }

    static u32 onRecordingFile(u32 op)
    {
        if (op == 0u)
        {
            storage::recordingUpdate();
        }
        else if (op == 1u)
        {
            storage::exportRecording();
        }
        else if (op == 2u)
        {
            return storage::exportAvailable() ? 1u : 0u;
        }
        return 0u;
    }

    static u32 onBackendHook(u32 op, u32 arg, const void* ptr)
    {
        if (op == 0u && ptr != NULL)
        {
            game::trainingDamageStep(*static_cast<const game::MatchState*>(ptr));
        }
        else if (op == 1u)
        {
            game::trainingDamageRestore();
        }
        else if (op == 2u)
        {
            game::trainingControllerSuppress(arg, ptr != NULL);
        }
        else if (op == 3u)
        {
            return game::trainingControllerOwners();
        }
        else if (op == 4u)
        {
            game::trainingControllerRestore();
        }
#if TM_TEST_TELEMETRY
        else if (op == 5u && ptr != NULL)
        {
            cpu::scriptClaim(*static_cast<const cpu::Owner*>(ptr));
        }
#endif
        else if (op == 6u)
        {
            game::replayAttach(arg != 0u);
        }
        else if (op == 7u)
        {
            game::replayDetach();
        }
        else if (op == 8u)
        {
            return game::replaySession() ? 1u : 0u;
        }
        else if (op == 9u)
        {
            return game::replayActive() ? 1u : 0u;
        }
        else if (op == 10u)
        {
            return game::replayIsLabCpu(static_cast<int>(arg)) ? 1u : 0u;
        }
        else if (op == 11u)
        {
            return game::replayModalOpen() ? 1u : 0u;
        }
        else if (op == 12u)
        {
            game::replayOnFighterInput(static_cast<const iface::FighterInput*>(ptr));
        }
#ifdef TM_ENABLE_TMS_STREAMER
        else if (op == 13u && ptr != NULL)
        {
            const TmsStreamRequest* req = static_cast<const TmsStreamRequest*>(ptr);
            if (req->hdr == NULL)
            {
                return static_cast<u32>(savestate::kTmsErrInvalidArg);
            }
            return static_cast<u32>(tmsSaveSpansToSd(req->fileName, *req->hdr, req->spans, req->spanCount));
        }
        else if (op == 14u && ptr != NULL)
        {
            const TmsStreamRequest* req = static_cast<const TmsStreamRequest*>(ptr);
            if (req->hdr == NULL)
            {
                return static_cast<u32>(savestate::kTmsErrInvalidArg);
            }
            return static_cast<u32>(tmsInspectFileOnSd(req->fileName, *req->hdr));
        }
        else if (op == 15u && ptr != NULL)
        {
            const TmsStreamRequest* req = static_cast<const TmsStreamRequest*>(ptr);
            if (req->hdr == NULL || req->compat == NULL)
            {
                return static_cast<u32>(savestate::kTmsErrInvalidArg);
            }
            return static_cast<u32>(
                tmsLoadSpansFromSd(req->fileName, *req->compat, req->spans, req->spanCount, *req->hdr));
        }
#endif
        return 0u;
    }

    // Read-only VS / passive Replay Watch backend hook: ONLY exposes replay
    // lifecycle queries (ops 6..12) and rejects all training-only damage,
    // controller suppression, script claim, and TMS SD streaming ops.
    static u32 onVsReadOnlyBackendHook(u32 op, u32 arg, const void* ptr)
    {
        if (op >= 6u && op <= 12u)
        {
            return onBackendHook(op, arg, ptr);
        }
        return 0u;
    }

    static void onPerCharBestsOp(u32 op, u32 arg)
    {
        drills::Session* sess = drills::sessionIn(main::services().settings());
        if (op == 0u)
        {
            if (sess != NULL)
            {
                drills::recordPerCharBest(sess, drills::kBestSlotMaxCombo, drills::liveHumanGmKind(),
                                          static_cast<u16>(arg));
            }
        }
        else if (op == 1u)
        {
            drills::resetAllBests(sess);
        }
    }

    static bool onLiteSave(const record::Players& who, const char*& why)
    {
        return record::liteStartState().save(who, why);
    }

    static bool onLiteRestore(bool mirror, const int* extra, const char*& why)
    {
        return record::liteStartState().restore(mirror, extra, why);
    }

    static void onLiteClear()
    {
        record::liteStartState().clear();
    }

    static bool onLiteSaved()
    {
        return record::liteStartState().saved();
    }

    static void onLitePlayers(record::Players& out)
    {
        out = record::liteStartState().players();
    }

    static record::Slot* onRecordStorageBase()
    {
        return const_cast<record::Slot*>(static_cast<const record::Slot*>(record::storageAddress()));
    }

    static void onMenuDraw(const ui::MenuDef* def, ui::MenuState* state)
    {
        if (def != NULL && state != NULL)
        {
            ui::menuDraw(*def, *state);
        }
        else
        {
            ui::menuDrawClosing();
        }
    }

    // Dedicated read-only / sqReplay hook table: leaves every mutating
    // training-only hook (characterRng, stageOptions, scenario, fighterSwap,
    // drill, olimar, etc.) NULL so read-only VS and sqReplay savestate loads
    // can never mutate persistent ItmCommonParam.pac or unattached subsystems.
    static const main::ExtraHooks kVsReadOnlyHooks = {
        main::kExtraHooksMagic, main::kExtraHooksVersion, static_cast<u16>(sizeof(main::ExtraHooks)),
        onRender,          NULL,               NULL,               diDraw,
        diReset,           diHideDrawDi,       framesUntilActionable, onFrame,
        frameDataMeasured, frameDataShieldHoldFullMove, NULL,      NULL,
        NULL,              NULL,               NULL,               onVsReadOnlyReset,
        heatmapDraw,       heatmapReset,       NULL,               NULL,
        NULL,              NULL,               NULL,               grabVizDraw,
        NULL,              NULL,               NULL,               NULL,
        NULL,              NULL,
        ui::infoWanted,    ui::infoStep,       ui::drawInfo,       ui::infoReset,
        ui::applyInfoPreset, inputViewerDraw,  drawColoredHitboxes, diCompassDraw,
        NULL,              psaInspectorDraw,   NULL,               NULL,
        osdTopStartYHook,  NULL,               NULL,               NULL,
        NULL,              NULL,               ui::drawDebugOverlay,
        record::hudDraw,   NULL,               NULL,
        NULL,              NULL,               NULL,
        NULL,              onVsReadOnlyBackendHook, game::replayStepPads,
        NULL,              NULL,               NULL,               NULL,
        NULL,              NULL,               NULL,               record::storageAllocate,
        record::storageFree, onRecordStorageBase, record::slotWrite, record::slotRead,
        record::slotDropFront, NULL, NULL
    };

    static const main::ExtraHooks kHooks = {
        main::kExtraHooksMagic, main::kExtraHooksVersion, static_cast<u16>(sizeof(main::ExtraHooks)),
        onRender,          alterRow,           alterEdited,        diDraw,
        diReset,           diHideDrawDi,       framesUntilActionable, onFrame,
        frameDataMeasured, frameDataShieldHoldFullMove, characterRng, stageOptions,
        pplusRecoveryStep, pplusRecoveryReset, comboTrainerDraw,   onComboReset,
        heatmapDraw,       heatmapReset,       adaptiveCpuBias,    adaptiveCpuReset,
        scenarioPresetsCall, onCpuStep,        onSavedView,        grabVizDraw,
        fighterSwapRow,    fighterSwapChanged, fighterSwapApply,   fighterSwapBusy,
        onOptionDesc,      uiAssetsDrawPageOverlay,
        ui::infoWanted,    ui::infoStep,       ui::drawInfo,       ui::infoReset,
        ui::applyInfoPreset, inputViewerDraw,  drawColoredHitboxes, diCompassDraw,
        reversalSlotsPick, psaInspectorDraw,   onTimingAndPracticeDraw, onDrillHook,
        osdTopStartYHook,  olimarLabAction,    menuSubmenuSummary, creditsModalHook,
        onLedgeHud,        onSettingsModal,    ui::drawDebugOverlay,
        record::hudDraw,   onMatchHud,         game::codeMenuSync,
        onOverlaysApply,   game::overlaysFixCamera, game::overlayShowsCollision,
        onRecordingFile,   onBackendHook,      game::replayStepPads,
        onPerCharBestsOp,  onLiteSave,         onLiteRestore,      record::liteSet,
        onLiteClear,       onLiteSaved,        onLitePlayers,      record::storageAllocate,
        record::storageFree, onRecordStorageBase, record::slotWrite, record::slotRead,
        record::slotDropFront, onMenuDraw,     techTrackerHumanFighterLabel
    };

    // Two-phase promoted hook table for Active Replay Takeover: unlocks
    // Lab CPU recovery/adaptive/reversals, fighter overlays, and moment export
    // while keeping persistent-ROM mutators (characterRng, stageOptions,
    // scenario, fighterSwap, drill, olimar, perCharBests) strictly NULL.
    static const main::ExtraHooks kReplayActiveHooks = {
        main::kExtraHooksMagic, main::kExtraHooksVersion, static_cast<u16>(sizeof(main::ExtraHooks)),
        onRender,          NULL,               NULL,               diDraw,
        diReset,           diHideDrawDi,       framesUntilActionable, onFrame,
        frameDataMeasured, frameDataShieldHoldFullMove, NULL,      NULL,
        pplusRecoveryStep, pplusRecoveryReset, NULL,               onVsReadOnlyReset,
        heatmapDraw,       heatmapReset,       adaptiveCpuBias,    adaptiveCpuReset,
        NULL,              NULL,               NULL,               grabVizDraw,
        NULL,              NULL,               NULL,               NULL,
        NULL,              NULL,
        ui::infoWanted,    ui::infoStep,       ui::drawInfo,       ui::infoReset,
        ui::applyInfoPreset, inputViewerDraw,  drawColoredHitboxes, diCompassDraw,
        reversalSlotsPick, psaInspectorDraw,   NULL,               NULL,
        osdTopStartYHook,  NULL,               NULL,               NULL,
        NULL,              NULL,               ui::drawDebugOverlay,
        record::hudDraw,   NULL,               NULL,
        onOverlaysApply,   game::overlaysFixCamera, game::overlayShowsCollision,
        onRecordingFile,   onBackendHook,      game::replayStepPads,
        NULL,              onLiteSave,         onLiteRestore,      record::liteSet,
        onLiteClear,       onLiteSaved,        onLitePlayers,      record::storageAllocate,
        record::storageFree, onRecordStorageBase, record::slotWrite, record::slotRead,
        record::slotDropFront, onMenuDraw,     NULL
    };

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void detachReplaySubsystems()
    {
        storage::recordingDetach();
        record::liteStartState().clear();
        game::overlaysDetach();
        adaptiveCpuDetach();
        reversalSlotsReset();
        pplusRecoveryDetach();
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static void demoteReplayTakeover()
    {
        if (!s_replayPromoted)
        {
            return;
        }
        detachReplaySubsystems();
        s_replayPromoted = false;
        main::setExtraHooks(&kVsReadOnlyHooks);
        TM_LOG("extra: replay takeover demoted to passive watch\n");
    }

    static void syncReplayPromotion()
    {
        bool want = s_replaySession && game::replayActive();
        if (want && !s_replayPromoted)
        {
            pplusRecoveryAttach();
            reversalSlotsAttach();
            adaptiveCpuAttach();
            game::overlaysAttach();
            record::liteStartState().clear();
            storage::recordingAttach(main::services().settings());
            if (main::setExtraHooks(&kReplayActiveHooks))
            {
                s_replayPromoted = true;
                TM_LOG("extra: replay takeover promoted\n");
            }
            else
            {
                detachReplaySubsystems();
            }
        }
        else if (!want && s_replayPromoted)
        {
            demoteReplayTakeover();
        }
    }

    static void detach();

    static bool attach(iface::Interface* iface)
    {
        if (iface->version != iface::kVersion || main::kModule.magic != iface::kModuleMagic)
        {
            return false;
        }
        s_logged = false;
        game::build_profile::logSummary(game::build_profile::refreshCurrent());
        s_vsReadOnly = !game::trainingGameMode();
        s_replaySession = false;
        s_replayPromoted = false;
        if (s_vsReadOnly)
        {
            bool isSqReplay = game::sequenceIs("sqReplay");
            bool isExtReplay = game::sequenceIs("sqVsMelee")
                               && replay::bridgeOfflinePlaybackArmed(main::services().settings());
            bool isReplay = isSqReplay || isExtReplay;
            s_replaySession = isReplay;
            game::readyGoSkipRestore();
            game::statusNamesAttach();
            extraFrameSnapshotAttach();
            stageGeomAttach();
            coreDrillEnginesAttach();
            hoverPsAttach();
            pplusTechAttach();
            diAttach();
            frameDataAttach();
            heatmapAttach();
            grabVizAttach();
            uiAssetsAttach();
            inputViewerAttach();
            hitboxColorsAttach();
            psaInspectorAttach();
            actionLogAttach();
            ui::infoReset();
            if (isReplay)
            {
                game::replayAttach(true);
            }
            if (!main::setExtraHooks(&kVsReadOnlyHooks))
            {
                detach();
                return false;
            }
            TM_LOG("extra: attached (%s) v%s\n",
                   isExtReplay ? "ext-replay" : (isSqReplay ? "sqReplay" : "read-only VS"), main::kModule.buildVersion);
            return true;
        }
        game::statusNamesAttach();
        extraFrameSnapshotAttach();
        menuDescAttach();
        stageGeomAttach();
        pplusRecoveryAttach();
        comboTrainerAttach();
        coreDrillEnginesAttach();
        hoverPsAttach();
        pplusTechAttach();
        techTrackerAttach();
        adaptiveCpuAttach();
        curatedIsolationAttach();
        scenarioPresetsAttach();
        diAttach();
        frameDataAttach();
        characterRngAttach();
        stageOptionsAttach();
        heatmapAttach();
        grabVizAttach();
        fighterSwapAttach();
        uiAssetsAttach();
        inputViewerAttach();
        hitboxColorsAttach();
        reversalSlotsAttach();
        techSparkleAttach();
        wolfFlashAttach();
        psaInspectorAttach();
        timingMeterAttach();
        drillPracticeAttach();
        drillHudAttach();
        comboBreakRushAttach();
        actionLogAttach();
        creditsModalAttach();
        ui::settingsModalAttach();
        game::codeMenuMatchAttach();
        game::overlaysAttach();
        record::liteStartState().clear();
        const drills::Session* ds = drills::sessionIn(main::services().settings());
        game::readyGoSkipApply(game::readyGoSkipAllowed(true, main::settings().controls.skipReadyGo,
                                                        ds != NULL ? ds->drill : 0));
        storage::recordingAttach(main::services().settings());
#if TM_TEST_TELEMETRY
        cpu::scriptAttach();
#endif
        if (!main::setExtraHooks(&kHooks))
        {
            detach();
            return false;
        }
        TM_LOG("extra: attached next to match module v%s\n", main::kModule.buildVersion);
        return true;
    }

    static void detach()
    {
        if (s_vsReadOnly)
        {
            demoteReplayTakeover();
            s_replaySession = false;
#ifdef TM_ENABLE_TMS_STREAMER
            tmsStreamerDetach();
#endif
            game::replayDetach();
            actionLogDetach();
            psaInspectorDetach();
            hitboxColorsDetach();
            inputViewerDetach();
            uiAssetsDetach();
            grabVizDetach();
            heatmapDetach();
            frameDataDetach();
            diHideDrawDi(false);
            diDetach();
            pplusTechDetach();
            hoverPsDetach();
            coreDrillEnginesDetach();
            stageGeomDetach();
            extraFrameSnapshotDetach();
            game::statusNamesDetach();
            main::setExtraHooks(NULL);
            s_vsReadOnly = false;
            TM_LOG("extra: detaching\n");
            return;
        }
        game::readyGoSkipRestore();
        game::trainingDamageRestore();
        game::trainingControllerRestore();
#if TM_TEST_TELEMETRY
        cpu::scriptDetach();
#endif
        storage::recordingDetach();
#ifdef TM_ENABLE_TMS_STREAMER
        tmsStreamerDetach();
#endif
        record::liteStartState().clear();
        record::storageFree();
        game::overlaysDetach();
        game::codeMenuMatchDetach();
        creditsModalDetach();
        actionLogDetach();
        comboBreakRushDetach();
        drillHudDetach();
        drillPracticeDetach();
        timingMeterDetach();
        psaInspectorDetach();
        wolfFlashDetach();
        techSparkleDetach();
        reversalSlotsReset();
        hitboxColorsDetach();
        inputViewerDetach();
        uiAssetsDetach();
        techTrackerDetach();
        pplusTechDetach();
        fighterSwapDetach();
        // Restore any active Scenario Preset settings snapshot before unloading,
        // then uninstall any curated menu buffer and restore Home Lab on top.
        scenarioPresetsDetach();
        curatedMenuUninstall();
        curatedIsolationDetach();
        // Project+'s own Draw DI is put back as it was.
        diHideDrawDi(false);
        diDetach();
        frameDataDetach();
        // Peach's item odds go back to the file's value.
        characterRngDetach();
        stageOptionsDetach();
        heatmapDetach();
        grabVizDetach();
        adaptiveCpuDetach();
        coreDrillEnginesDetach();
        hoverPsDetach();
        comboTrainerDetach();
        pplusRecoveryDetach();
        stageGeomDetach();
        menuDescDetach();
        extraFrameSnapshotDetach();
        game::statusNamesDetach();
        main::setExtraHooks(NULL);
        TM_LOG("extra: detaching\n");
    }

    const iface::ModuleInfo kModule = {
        iface::kModuleMagic,
        iface::kVersion,
        iface::kKindExtra,
        TM_VERSION,
        attach,
        detach
    };
}
}
