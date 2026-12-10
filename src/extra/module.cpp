#include "extra/module.h"

#include <cstdio>
#include <types.h>

#include "extra/action_log.h"
#include "extra/adaptive_cpu.h"
#include "extra/brep_player.h"
#include "extra/di_display.h"
#include "extra/di_picker_core.h"
#include "extra/drill_core_engines.h"
#include "extra/drill_frame_snapshot.h"
#include "extra/drill_float_ps_engines.h"
#include "extra/drill_pplus_tech_engines.h"
#include "extra/extra2_bridge.h"
#include "extra/fighter_swap.h"
#include "extra/frame_data.h"
#include "extra/grab_visualizer.h"
#include "extra/hitbox_colors.h"
#include "extra/hitbox_heatmap.h"
#include "extra/hud_draw.h"
#include "extra/input_viewer.h"
#include "extra/menu_descriptions.h"
#include "extra/net_alloc.h"
#include "extra/pplus_recovery.h"
#include "extra/psa_inspector.h"
#include "extra/replay_hud.h"
#include "extra/replay_menu.h"
#include "extra/stage_geom.h"
#ifdef TM_ENABLE_TMS_STREAMER
#include "extra/tms_streamer.h"
#endif
#include "extra/ui_assets.h"
#include "main/cpu/script_source.h"
#include "main/extra.h"
#include "shared/game/build_profile.h"
#include "main/game/match.h"
#include "main/game/overlays.h"
#include "main/game/ready_go_skip.h"
#include "main/game/replay_takeover.h"
#include "main/game/status_names.h"
#include "main/game/tracker.h"
#include "main/gfx/draw.h"
#include "main/lab.h"
#include "main/module.h"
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
#include "main/ui/pages/page_strings.h"
#include "main/ui/pages/pages.h"
#include "shared/drill_session.h"
#include "shared/game/mem.h"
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

    enum SessionMode {
        kModeTraining = 0,
        kModeVsReadOnly = 1,
        kModeReplayWatch = 2,
        kModeReplayTakeover = 3
    };

    static bool s_logged = false;
    static SessionMode s_mode = kModeTraining;
    static bool s_replaySubsAttached = false;
    static const Extra2Bridge* s_extra2 = NULL;
    static main::ExtraHooks s_trainHooks;
    static main::ExtraHooks s_replayWatchHooks;
    static void syncReplayPromotion();

    static bool isReplayMode()
    {
        return s_mode == kModeReplayWatch || s_mode == kModeReplayTakeover;
    }

    static bool isTrainingMode()
    {
        return s_mode == kModeTraining;
    }

    static void onReplayStepPads(u32 phase, gfPadStatus* pads, const game::MatchState& match)
    {
        game::replayStepPads(phase, pads, match);
        if (isReplayMode())
        {
            syncReplayPromotion();
        }
    }

    bool extra2CpuInStandby()
    {
        return s_extra2 != NULL && s_extra2->query != NULL && s_extra2->query(kE2CpuInStandby, NULL) != 0u;
    }

    bool extra2BreakTargetsActive()
    {
        return s_extra2 != NULL && s_extra2->query != NULL && s_extra2->query(kE2BreakTargetsActive, NULL) != 0u;
    }

    int extra2DrillHudActiveId()
    {
        return (s_extra2 != NULL && s_extra2->query != NULL) ? static_cast<int>(s_extra2->query(kE2DrillHudId, NULL)) : 0;
    }

    bool extra2ScenarioWantsDraw(const game::MatchState& match)
    {
        return s_extra2 != NULL && s_extra2->query != NULL && s_extra2->query(kE2ScenarioWantsDraw, &match) != 0u;
    }

    int extra2ScenarioPlateRows(const game::MatchState& match)
    {
        return (s_extra2 != NULL && s_extra2->query != NULL)
                   ? static_cast<int>(s_extra2->query(kE2ScenarioPlateRows, &match))
                   : 0;
    }

    void extra2SwapOp(u32 op, const void* argA, const void* argB)
    {
        if (s_extra2 != NULL && s_extra2->onSwapOp != NULL)
        {
            s_extra2->onSwapOp(op, argA, argB);
        }
    }

    void extra2StageOptionsDiState(void* outState)
    {
        if (outState != NULL && s_extra2 != NULL && s_extra2->query != NULL)
        {
            s_extra2->query(kE2StageDiState, outState);
        }
    }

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
        if (isReplayMode())
        {
            brepPlayerRestorePads();
            syncReplayPromotion();
        }
        if (isTrainingMode())
        {
            fighterSwapTick(match);
            if (s_extra2 != NULL && s_extra2->onPreRender != NULL)
            {
                s_extra2->onPreRender(match);
            }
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
        const bool inTraining = isTrainingMode();
        const bool inReplay = isReplayMode();
        const bool modalUp = inTraining && s_extra2 != NULL && s_extra2->query != NULL
                             && s_extra2->query(kE2SettingsModalOpen, NULL) != 0u;
        const bool replayModal = inReplay && game::replayModalOpen();
        const bool liveHud = !modalUp && !match.paused && !lab::menuOpen() && !replayModal;
        const bool liveTrain = inTraining && liveHud;
        bool drawExtra2 = inTraining && s_extra2 != NULL && s_extra2->wantsRender2d != NULL
                          && s_extra2->wantsRender2d(match, modalUp, liveTrain);
        bool drawAdap = (liveTrain || (s_mode == kModeReplayTakeover && liveHud)) && !extra2CpuInStandby()
                        && main::settings().cpu.options.control == cpu::kControlLab
                        && main::settings().cpu.options.adaptiveMode != cpu::kAdaptiveOff;
        bool drawLog = liveHud && main::settings().general.actionLog != main::kActionLogOff;
        bool drawCpuTag = liveTrain && match.training;
        bool drawReplay = inReplay && replayHudWantsDraw(match);
        if (drawExtra2 || drawAdap || drawLog || drawCpuTag || drawReplay)
        {
            gfx::begin();
            if (drawExtra2 && s_extra2->onRender2d != NULL)
            {
                s_extra2->onRender2d(match, modalUp, liveTrain, 0u);
            }
            if (drawAdap)
            {
                adaptiveCpuDraw(match);
            }
            if (drawExtra2 && s_extra2->onRender2d != NULL)
            {
                s_extra2->onRender2d(match, modalUp, liveTrain, 1u);
            }
            if (drawLog)
            {
                actionLogDraw(match);
            }
            if (drawCpuTag)
            {
                drawCpuStatusTag(match, lab::menuOpen());
            }
            if (drawExtra2 && s_extra2->onRender2d != NULL)
            {
                s_extra2->onRender2d(match, modalUp, liveTrain, 2u);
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
        if (!isTrainingMode())
        {
            if (isReplayMode())
            {
                syncReplayPromotion();
                game::replayOnFrame();
            }
            extraFrameSnapshotCapture();
            frameDataFrame();
            coreDrillEnginesFrame();
            floatPsFrame();
            pplusTechFrame();
            actionLogFrame();
            if (s_mode == kModeReplayTakeover)
            {
                adaptiveCpuFrame();
                storage::recordingUpdate();
            }
            return;
        }
        fighterSwapTick(game::matchState());
        frameDataFrame();
        extraFrameSnapshotCapture();
        coreDrillEnginesFrame();
        floatPsFrame();
        pplusTechFrame();
        if (s_extra2 != NULL && s_extra2->onFrame != NULL)
        {
            s_extra2->onFrame();
        }
        heatmapTick();
        adaptiveCpuFrame();
        actionLogFrame();
    }

    static void onVsReadOnlyReset()
    {
        extraFrameSnapshotReset();
        frameDataReset();
        coreDrillEnginesSavestateReset();
        ui::ledgedashHudReset();
        floatPsResetTransient();
        pplusTechReset();
        actionLogReset();
    }

    static void onReplayTakeoverReset()
    {
        onVsReadOnlyReset();
        pplusRecoveryReset(-1);
        adaptiveCpuReset();
    }

    static void onComboReset()
    {
        extraFrameSnapshotReset();
        frameDataReset();
        pplusRecoveryReset(-1);
        coreDrillEnginesSavestateReset();
        ui::ledgedashHudReset();
        floatPsResetTransient();
        pplusTechReset();
        if (s_extra2 != NULL && s_extra2->onComboReset != NULL)
        {
            s_extra2->onComboReset();
        }
        actionLogReset();
    }

    static float osdTopStartYHook(bool isTopRight)
    {
        return hudOsdTopStartY(isTopRight, !isTrainingMode());
    }

    static bool onCpuStep(const cpu::Owner& who, const cpu::View& v, Fighter* f, cpu::Frame& out, u32 lastButtons)
    {
        if (s_extra2 != NULL && s_extra2->onCpuStep != NULL)
        {
            return s_extra2->onCpuStep(who, v, f, out, lastButtons);
        }
        return false;
    }

    static void onTimingAndPracticeDraw(const game::MatchState& match)
    {
        if (s_extra2 != NULL && s_extra2->onTimingAndPracticeDraw != NULL)
        {
            s_extra2->onTimingAndPracticeDraw(match);
        }
    }

    static u32 onDrillHook(u32 phase, gfPadStatus* pads)
    {
        if (pads != NULL)
        {
            return (s_extra2 != NULL && s_extra2->onDrillHook != NULL) ? s_extra2->onDrillHook(phase, pads) : 0u;
        }
        u32 bits = (s_extra2 != NULL && s_extra2->onDrillHook != NULL) ? s_extra2->onDrillHook(phase, pads) : 0u;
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
        if (pageId == ui::pages::P_COUNT && row == 10u && s_extra2 != NULL && s_extra2->creditsDesc != NULL)
        {
            return s_extra2->creditsDesc();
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

    static void onSavedView(main::Settings& out)
    {
        if (s_extra2 != NULL && s_extra2->onSavedView != NULL)
        {
            s_extra2->onSavedView(out);
        }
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
        if (op == 6u)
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
        else if (op == 16u)
        {
            return fighterSwapGrid(arg, static_cast<const main::MenuPad*>(ptr));
        }
#if TM_TEST_TELEMETRY
        else if (op == 5u && ptr != NULL)
        {
            cpu::scriptClaim(*static_cast<const cpu::Owner*>(ptr));
        }
#endif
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
    // lifecycle queries (ops 6..12) and rejects all training-only ops.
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
        psaInspectorDraw,   NULL,               NULL,
        osdTopStartYHook,  NULL,               NULL,               NULL,
        NULL,              NULL,               ui::drawDebugOverlay,
        NULL,              NULL,               NULL,
        NULL,              onVsReadOnlyBackendHook, onReplayStepPads,
        NULL,              record::storageAllocate,
        record::storageFree, onRecordStorageBase, record::slotWrite, record::slotRead,
        record::slotDropFront, NULL, NULL, NULL, NULL, NULL
    };

    static const main::ExtraHooks kHooks = {
        main::kExtraHooksMagic, main::kExtraHooksVersion, static_cast<u16>(sizeof(main::ExtraHooks)),
        onRender,          NULL,               NULL,               diDraw,
        diReset,           diHideDrawDi,       framesUntilActionable, onFrame,
        frameDataMeasured, frameDataShieldHoldFullMove, NULL,      NULL,
        pplusRecoveryStep, pplusRecoveryReset, NULL,               onComboReset,
        heatmapDraw,       heatmapReset,       adaptiveCpuBias,    adaptiveCpuReset,
        NULL,              onCpuStep,          onSavedView,        grabVizDraw,
        fighterSwapRow,    fighterSwapChanged, fighterSwapApply,   fighterSwapBusy,
        onOptionDesc,      uiAssetsDrawPageOverlay,
        ui::infoWanted,    ui::infoStep,       ui::drawInfo,       ui::infoReset,
        ui::applyInfoPreset, inputViewerDraw,  drawColoredHitboxes, diCompassDraw,
        psaInspectorDraw,   onTimingAndPracticeDraw, onDrillHook,
        osdTopStartYHook,  NULL,               NULL,               NULL,
        onLedgeHud,        NULL,               ui::drawDebugOverlay,
        NULL,              onMatchHud,         NULL,
        onRecordingFile,   onBackendHook,      onReplayStepPads,
        onPerCharBestsOp,  record::storageAllocate,
        record::storageFree, onRecordStorageBase, record::slotWrite, record::slotRead,
        record::slotDropFront, onMenuDraw,     NULL,               NULL,
        NULL,              onOverlaysOp
    };

#ifdef __MWERKS__
#pragma force_active on
#endif
    bool registerExtra2(const Extra2Bridge* bridge)
    {
        if (!isTrainingMode())
        {
            return false;
        }
        if (bridge == NULL)
        {
            fighterSwapSetCastFilter(NULL);
            s_mode = kModeTraining;
            s_extra2 = NULL;
            s_trainHooks = kHooks;
            main::setExtra2Exclusion(false);
            TM_LOG("extra: extra2 detached\n");
            return true;
        }
        if (bridge->abiMagic != kExtra2BridgeMagic || bridge->abiVersion != kExtra2BridgeVersion
            || bridge->abiSize != static_cast<u16>(sizeof(Extra2Bridge)))
        {
            TM_LOG("extra: extra2 ABI mismatch (%08x/%u/%u)\n", bridge->abiMagic,
                   static_cast<u32>(bridge->abiVersion), static_cast<u32>(bridge->abiSize));
            return false;
        }
        s_extra2 = bridge;
        s_trainHooks = kHooks;
        s_trainHooks.alterRow = bridge->alterRow;
        s_trainHooks.alterEdited = bridge->alterEdited;
        s_trainHooks.characterRng = bridge->characterRng;
        s_trainHooks.comboDraw = bridge->comboDraw;
        s_trainHooks.scenarioCall = bridge->scenarioCall;
        s_trainHooks.olimarAction = bridge->olimarAction;
        s_trainHooks.submenuSummary = bridge->submenuSummary;
        s_trainHooks.creditsHook = bridge->creditsHook;
        s_trainHooks.fighterTechName = bridge->fighterTechName;
        s_trainHooks.stageOptions = bridge->stageOptions;
        s_trainHooks.settingsModal = bridge->settingsModal;
        s_trainHooks.recordHudDraw = bridge->recordHudDraw;
        s_trainHooks.codeMenuSync = bridge->codeMenuSync;
        s_trainHooks.labMenuStep = bridge->labMenuStep;
        s_trainHooks.trainingDamageStep = bridge->trainingDamageStep;
        main::setExtra2Exclusion(true);
        TM_LOG("extra: extra2 registered\n");
        return true;
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif

    static void fillReplayWatchHooks(main::ExtraHooks& dst)
    {
        dst = kVsReadOnlyHooks;
        dst.optionDesc = onOptionDesc;
        dst.ledgeHud = onLedgeHud;
        dst.matchHud = onMatchHud;
        dst.menuDraw = onMenuDraw;
        dst.overlaysOp = onOverlaysOp;
    }

    static void fillReplayPromotedHooks(main::ExtraHooks& dst)
    {
        fillReplayWatchHooks(dst);
        dst.pplusRecovery = pplusRecoveryStep;
        dst.pplusRecoveryReset = pplusRecoveryReset;
        dst.comboReset = onReplayTakeoverReset;
        dst.adaptiveBias = adaptiveCpuBias;
        dst.adaptiveReset = adaptiveCpuReset;
        dst.recordingFile = onRecordingFile;
        dst.backendHook = onBackendHook;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void resetReplaySubsystems()
    {
        storage::recordingDetach();
        record::liteStartState().clear();
        adaptiveCpuReset();
        pplusRecoveryReset(-1);
    }

    static void detachReplaySubsystems()
    {
        storage::recordingDetach();
        record::liteStartState().clear();
        if (s_replaySubsAttached)
        {
            adaptiveCpuDetach();
            pplusRecoveryDetach();
            s_replaySubsAttached = false;
        }
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static void demoteReplayTakeover()
    {
        if (s_mode != kModeReplayTakeover)
        {
            return;
        }
        resetReplaySubsystems();
        s_mode = kModeReplayWatch;
        main::setExtraHooks(&s_replayWatchHooks);
        TM_LOG("extra: replay takeover demoted to passive watch\n");
    }

    static void syncReplayPromotion()
    {
        if (!isReplayMode())
        {
            return;
        }
        bool want = game::replayActive();
        if (want && s_mode == kModeReplayWatch)
        {
            if (!s_replaySubsAttached)
            {
                pplusRecoveryAttach();
                adaptiveCpuAttach();
                s_replaySubsAttached = true;
            }
            else
            {
                pplusRecoveryReset(-1);
                adaptiveCpuReset();
            }
            record::liteStartState().clear();
            storage::recordingAttach(main::services().settings());
            fillReplayPromotedHooks(s_trainHooks);
            if (main::setExtraHooks(&s_trainHooks))
            {
                s_mode = kModeReplayTakeover;
                TM_LOG("extra: replay takeover promoted\n");
            }
            else
            {
                resetReplaySubsystems();
            }
        }
        else if (!want && s_mode == kModeReplayTakeover)
        {
            demoteReplayTakeover();
        }
    }

    static void detach();

    static bool attach(iface::Interface* iface)
    {
        game::initMem2End();
        if (iface->version != iface::kVersion || main::kModule.magic != iface::kModuleMagic)
        {
            return false;
        }
        s_logged = false;
        game::build_profile::logSummary(game::build_profile::refreshCurrent());
        bool isTraining = game::trainingGameMode();
        s_replaySubsAttached = false;
        if (!isTraining)
        {
            bool isSqReplay = game::sequenceIs("sqReplay");
            bool isSdBrep = isSqReplay && replay::bridgeSdBrepArmed(main::services().settings());
            bool isExtReplay = game::sequenceIs("sqVsMelee")
                               && replay::bridgeOfflinePlaybackArmed(main::services().settings())
                               && !replay::bridgeSdBrepArmed(main::services().settings());
            bool isReplay = isSqReplay || isExtReplay;
            if (!isSqReplay)
            {
                brepPlayerDiscardOrphan(main::services().settings());
            }
            s_mode = isReplay ? kModeReplayWatch : kModeVsReadOnly;
#if TM_TEST_TELEMETRY
            setArenaHint(isSdBrep ? (136u * 1024u) : (isReplay ? (80u * 1024u) : (60u * 1024u)));
#else
            setArenaHint(isSdBrep ? (132u * 1024u) : (isReplay ? (76u * 1024u) : (56u * 1024u)));
#endif
            game::readyGoSkipRestore();
            game::statusNamesAttach();
#ifdef __MWERKS__
            if (isReplay)
            {
                ui::pages::pageStringsAttach();
            }
#endif
            extraFrameSnapshotAttach();
            stageGeomAttach();
            coreDrillEnginesAttach();
            ui::ledgedashHudReset();
            floatPsAttach();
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
                game::overlaysAttach();
                menuDescAttach();
                brepPlayerAttach(main::services().settings());
                replayMenuAttach();
                game::replayAttach(true);
                fillReplayWatchHooks(s_replayWatchHooks);
            }
            if (!main::setExtraHooks(isReplay ? &s_replayWatchHooks : &kVsReadOnlyHooks))
            {
                detach();
                return false;
            }
            TM_LOG("extra: attached (%s) v%s\n",
                   isExtReplay ? "ext-replay" : (isSqReplay ? "sqReplay" : "read-only VS"), main::kModule.buildVersion);
            return true;
        }
        s_mode = kModeTraining;
        s_extra2 = NULL;
        brepPlayerDiscardOrphan(main::services().settings());
#if TM_TEST_TELEMETRY
        setArenaHint(68u * 1024u);
#else
        setArenaHint(60u * 1024u);
#endif
        game::statusNamesAttach();
        game::overlaysAttach();
#ifdef __MWERKS__
        ui::pages::pageStringsAttach();
#endif
        extraFrameSnapshotAttach();
        // In Training Mode, extra2 binds its MEM2 .bss for MenuDescNet right
        // after extra attaches (0 B in StockResource/Network). If extra2 does
        // not load, optionDesc()/extraString() attach lazily.
        stageGeomAttach();
        pplusRecoveryAttach();
        coreDrillEnginesAttach();
        ui::ledgedashHudReset();
        floatPsAttach();
        pplusTechAttach();
        adaptiveCpuAttach();
        diAttach();
        frameDataAttach();
        heatmapAttach();
        grabVizAttach();
        fighterSwapAttach();
        uiAssetsAttach();
        inputViewerAttach();
        hitboxColorsAttach();
        psaInspectorAttach();
        actionLogAttach();
        record::liteStartState().clear();
        const drills::Session* ds = drills::sessionIn(main::services().settings());
        game::readyGoSkipApply(game::readyGoSkipAllowed(true, main::settings().controls.skipReadyGo,
                                                        ds != NULL ? ds->drill : 0));
        storage::recordingAttach(main::services().settings());
#if TM_TEST_TELEMETRY
        cpu::scriptAttach();
#endif
        s_trainHooks = kHooks;
        if (!main::setExtraHooks(&s_trainHooks))
        {
            detach();
            return false;
        }
        TM_LOG("extra: attached next to match module v%s\n", main::kModule.buildVersion);
        return true;
    }

    static void detach()
    {
        if (!isTrainingMode())
        {
            const bool wasReplay = isReplayMode();
            demoteReplayTakeover();
            detachReplaySubsystems();
#ifdef TM_ENABLE_TMS_STREAMER
            tmsStreamerDetach();
#endif
            game::replayDetach();
            replayMenuDetach();
            brepPlayerDetach(main::services().settings());
            menuDescDetach();
            if (wasReplay)
            {
                game::overlaysDetach();
            }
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
            floatPsDetach();
            coreDrillEnginesDetach();
            stageGeomDetach();
            extraFrameSnapshotDetach();
#ifdef __MWERKS__
            if (wasReplay)
            {
                ui::pages::pageStringsDetach();
            }
#endif
            game::statusNamesDetach();
            main::setExtraHooks(NULL);
            s_mode = kModeTraining;
            TM_LOG("extra: detaching\n");
            return;
        }
        s_mode = kModeTraining;
        s_extra2 = NULL;
        main::setExtra2Exclusion(false);
        game::readyGoSkipRestore();
#if TM_TEST_TELEMETRY
        cpu::scriptDetach();
#endif
        storage::recordingDetach();
#ifdef TM_ENABLE_TMS_STREAMER
        tmsStreamerDetach();
#endif
        record::liteStartState().clear();
        record::storageFree();
        actionLogDetach();
        psaInspectorDetach();
        hitboxColorsDetach();
        inputViewerDetach();
        uiAssetsDetach();
        pplusTechDetach();
        fighterSwapDetach();
        // Project+'s own Draw DI is put back as it was.
        diHideDrawDi(false);
        diDetach();
        frameDataDetach();
        heatmapDetach();
        grabVizDetach();
        adaptiveCpuDetach();
        coreDrillEnginesDetach();
        floatPsDetach();
        pplusRecoveryDetach();
        stageGeomDetach();
        menuDescDetach();
        extraFrameSnapshotDetach();
#ifdef __MWERKS__
        ui::pages::pageStringsDetach();
#endif
        game::statusNamesDetach();
        game::overlaysDetach();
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
