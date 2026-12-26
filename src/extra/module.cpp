#include "extra/module.h"

#include <cstdio>
#include <string.h>
#ifdef __MWERKS__
#include <gm/gm_global.h>
#include <memory.h>
#endif
#include <types.h>

#include "extra/frame_meter.h"
#include "extra/brep_orphan.h"
#include "extra/di_display.h"
#include "extra/di_picker_core.h"
#include "extra/drill_core_engines.h"
#include "extra/drill_frame_snapshot.h"
#include "extra/drill_pplus_tech_engines.h"
#include "extra/extra2_bridge.h"
#include "extra/extra_replay_bridge.h"
#include "extra/fighter_tech_overlay.h"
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
#include "extra/stage_geom.h"
#include "main/savestate/tms_format.h"
#include "extra/ui_assets.h"
#include "main/cpu/script_source.h"
#include "main/display/debug_draw.h"
#include "main/extra.h"
#include "shared/game/build_profile.h"
#include "shared/game/heap.h"
#include "main/game/match.h"
#include "main/game/ready_go_skip.h"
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
#include "shared/game/code_menu.h"
#include "shared/game/mem.h"
#include "shared/game/scene.h"
#include "shared/log.h"
#include "shared/per_char_bests.h"
#include "shared/pplus_addrs.h"
#include "shared/replay_bridge.h"
#include "shared/version.h"
#include "stub/load_policy_core.h"

// The extra module: loaded next to the match module, into another heap, and
// linked against it (the Makefile hands elf2rel the match module's symbols),
// so it calls and reads the match module directly. It registers its services
// with the extra hooks, and logs one line per match from what it reads in the
// match module.

#ifndef TM_STUB_MODULE_ID
#define TM_STUB_MODULE_ID 21581
#endif

namespace tm {
namespace display {
    void drawHitboxPass();
}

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
    static const ExtraReplayBridge* s_extraReplay = NULL;
    static main::ExtraHooks s_trainHooks;
    static main::ExtraHooks s_replayWatchHooks;
    static void syncReplayPromotion();
    static void demoteReplayTakeover();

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
        if (s_extraReplay != NULL && s_extraReplay->stepPads != NULL)
        {
            s_extraReplay->stepPads(phase, pads, match);
        }
        if (isReplayMode())
        {
            syncReplayPromotion();
        }
    }

#ifdef __MWERKS__
#pragma force_active on
#endif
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

    int extra2ScenarioPlateRows(const game::MatchState& match)
    {
        return (s_extra2 != NULL && s_extra2->query != NULL)
                   ? static_cast<int>(s_extra2->query(kE2ScenarioPlateRows, &match))
                   : 0;
    }

    void extra2SwapOp(u32 op, const void* argA, const void* argB)
    {
        if (op == kE2PrepareSwap)
        {
            extraFrameSnapshotReset();
            frameMeterReset();
            inputHistoryReset();
            diReset();
            coreDrillEnginesSavestateReset();
            pplusTechReset();
            fighterTechOverlayReset();
            heatmapReset();
            frameDataReset();
            pplusRecoveryReset(-1);
            ui::ledgedashHudReset();
        }
        if (s_extra2 != NULL && s_extra2->onSwapOp != NULL)
        {
            s_extra2->onSwapOp(op, argA, argB);
        }
    }

    void brepRestoreViewerGlobals(const replay::SdBrepHandoff* ho)
    {
#ifdef __MWERKS__
        if (ho == NULL || ho->savedValid == 0u)
        {
            return;
        }
        if (game::isRam(g_GameGlobal))
        {
            if (game::isRam(g_GameGlobal->m_selCharData))
            {
                u8* selChar = reinterpret_cast<u8*>(g_GameGlobal->m_selCharData);
                memcpy(selChar + 0xB8u, ho->savedSelChar, replay::kSdBrepSelCharBytes);
                selChar[0x33u] = ho->savedSelTeams;
            }
            if (game::isRam(g_GameGlobal->m_setRule))
            {
                u8* rule = reinterpret_cast<u8*>(g_GameGlobal->m_setRule);
                memcpy(rule, ho->savedRule, 16u);
                memcpy(rule + 0x18u, ho->savedRuleSpecial, 8u);
            }
            if (game::isRam(g_GameGlobal->m_selStageData))
            {
                reinterpret_cast<u8*>(g_GameGlobal->m_selStageData)[0x25u] = ho->savedHazardByte;
            }
            if (game::isRam(g_GameGlobal->m_record))
            {
                u8* rec = reinterpret_cast<u8*>(g_GameGlobal->m_record);
                memcpy(rec + 0x810u, ho->savedMenuRec, 16u);
                rec[0x838u] = ho->savedAspectByte;
            }
        }
        if (ho->savedAslAddr != 0u && game::isRamSpan(ho->savedAslAddr, 2u))
        {
            *reinterpret_cast<volatile u16*>(ho->savedAslAddr) = ho->savedAslButtons;
        }
        for (int i = 0; i < 4; i++)
        {
            *reinterpret_cast<volatile u32*>(addrs::pplus::kAltCostumeWords + i * 0x5Cu) = ho->savedAltCostumes[i];
        }
        typedef void* (*ScreenMgrFn)();
        typedef void (*SetAspectFn)(void*, int);
        void* sm = reinterpret_cast<ScreenMgrFn>(addrs::dol::kScreenMgrGetInstance)();
        if (game::isRam(sm))
        {
            reinterpret_cast<SetAspectFn>(addrs::dol::kScreenMgrSetAspect)(sm, ho->savedAspectWide != 0u ? 0 : 1);
        }
        if (game::codeMenuLoaded())
        {
            u32 nCm = ho->savedCodeMenuCount <= replay::kSdBrepCodeMenuMax ? ho->savedCodeMenuCount
                                                                           : replay::kSdBrepCodeMenuMax;
            for (u32 i = 0u; i < nCm; i++)
            {
                u32 addr = ho->savedCodeMenuAddr[i];
                if (addr >= addrs::pplus::kCodeMenuBase && addr < addrs::pplus::kCodeMenuBase + 0x2520u)
                {
                    *reinterpret_cast<u32*>(addr + 8u) = ho->savedCodeMenuVal[i];
                }
            }
        }
#else
        (void)ho;
#endif
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif

    void brepPlayerDiscardOrphan(u8* settingsBlock)
    {
#ifdef __MWERKS__
        if (!replay::bridgeSdBrepArmed(settingsBlock))
        {
            return;
        }
        const replay::ExternalReplayBridge* br = replay::bridgeIn(settingsBlock);
        replay::SdBrepHandoff* ho = br != NULL ? reinterpret_cast<replay::SdBrepHandoff*>(br->pad0) : NULL;
        replay::bridgeClearSdBrep(settingsBlock);
        if (game::isRam(ho) && ho->magic == replay::kSdBrepMagic)
        {
            brepRestoreViewerGlobals(ho);
            free(ho);
        }
#else
        (void)settingsBlock;
#endif
    }

#ifdef __MWERKS__
#pragma force_active on
#endif
    bool brepBridgeOfflineArmed(const u8* settingsBlock)
    {
        return replay::bridgeOfflinePlaybackArmed(settingsBlock);
    }

    bool brepBridgeSdArmed(const u8* settingsBlock)
    {
        return replay::bridgeSdBrepArmed(settingsBlock);
    }

    void brepBridgeClearSd(u8* settingsBlock)
    {
        replay::bridgeClearSdBrep(settingsBlock);
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif

    void extra2StageOptionsDiState(void* outState)
    {
        if (outState != NULL && s_extra2 != NULL && s_extra2->query != NULL)
        {
            s_extra2->query(kE2StageDiState, outState);
        }
    }

    void extra2OlimarWarp(Fighter* olimar, u32 flags)
    {
        if (s_extra2 != NULL && s_extra2->olimarWarpOp != NULL)
        {
            s_extra2->olimarWarpOp(olimar, flags);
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
            if (s_extraReplay != NULL && s_extraReplay->onRenderPre != NULL)
            {
                s_extraReplay->onRenderPre(match);
            }
            syncReplayPromotion();
        }
        if (isTrainingMode())
        {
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
        const bool replayModal = inReplay && s_extraReplay != NULL && s_extraReplay->isModalOpen != NULL
                                 && s_extraReplay->isModalOpen();
        const bool liveHud = !modalUp && !match.paused && !lab::menuOpen() && !replayModal;
        const bool liveTrain = inTraining && liveHud;
        bool drawExtra2 = inTraining && s_extra2 != NULL && s_extra2->wantsRender2d != NULL
                          && s_extra2->wantsRender2d(match, modalUp, liveTrain);
        bool drawLog = liveHud && main::settings().general.frameMeter != main::kFrameMeterOff;
        bool drawHist = liveHud && main::settings().inputHistory.mode != main::kInputHistOff;
        bool drawTechOv = liveHud && fighterTechOverlayWants2d();
        bool drawReplay = inReplay && s_extraReplay != NULL && s_extraReplay->wantsRender2d != NULL
                          && s_extraReplay->wantsRender2d(match);
        if (drawExtra2 || drawLog || drawHist || drawTechOv || drawReplay)
        {
            gfx::begin();
            if (drawExtra2 && s_extra2->onRender2d != NULL)
            {
                s_extra2->onRender2d(match, modalUp, liveTrain, 0u);
            }
            if (drawTechOv)
            {
                fighterTechOverlayDraw2d(match);
            }
            if (drawExtra2 && s_extra2->onRender2d != NULL)
            {
                s_extra2->onRender2d(match, modalUp, liveTrain, 1u);
            }
            if (drawLog)
            {
                frameMeterDraw(match);
            }
            if (drawHist)
            {
                inputHistoryDraw(match);
            }
            if (drawExtra2 && s_extra2->onRender2d != NULL)
            {
                s_extra2->onRender2d(match, modalUp, liveTrain, 2u);
            }
            if (drawReplay && s_extraReplay->onRender2d != NULL)
            {
                s_extraReplay->onRender2d(match);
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
                if (s_extraReplay != NULL && s_extraReplay->onFrame != NULL)
                {
                    s_extraReplay->onFrame();
                }
            }
            extraFrameSnapshotCapture();
            frameDataFrame();
            coreDrillEnginesFrame();
            pplusTechFrame();
            fighterTechOverlayFrame();
            frameMeterFrame();
            inputHistoryFrame();
            if (s_mode == kModeReplayTakeover)
            {
                storage::recordingUpdate();
            }
            return;
        }
        frameDataFrame();
        extraFrameSnapshotCapture();
        coreDrillEnginesFrame();
        pplusTechFrame();
        fighterTechOverlayFrame();
        if (s_extra2 != NULL && s_extra2->onFrame != NULL)
        {
            s_extra2->onFrame();
        }
        heatmapTick();
        frameMeterFrame();
        inputHistoryFrame();
    }

    static void onVsReadOnlyReset()
    {
        extraFrameSnapshotReset();
        frameDataReset();
        coreDrillEnginesSavestateReset();
        ui::ledgedashHudReset();
        pplusTechReset();
        fighterTechOverlayReset();
        frameMeterReset();
        inputHistoryReset();
    }

    static void onReplayTakeoverReset()
    {
        onVsReadOnlyReset();
        pplusRecoveryReset(-1);
        if (s_extraReplay != NULL && s_extraReplay->backendOp != NULL)
        {
            s_extraReplay->backendOp(27u, 0u, NULL);
        }
    }

    static void onComboReset()
    {
        stageGeomReset();
        extraFrameSnapshotReset();
        frameDataReset();
        pplusRecoveryReset(-1);
        coreDrillEnginesSavestateReset();
        ui::ledgedashHudReset();
        pplusTechReset();
        fighterTechOverlayReset();
        if (s_extra2 != NULL && s_extra2->onComboReset != NULL)
        {
            s_extra2->onComboReset();
        }
        frameMeterReset();
        inputHistoryReset();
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

    static void onVsReadOnly3dDraw(const game::MatchState& match)
    {
        fighterTechOverlayDraw3d(match);
    }

    static void onTimingAndPracticeDraw(const game::MatchState& match)
    {
        fighterTechOverlayDraw3d(match);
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
        if (pads == NULL && phase == 2u && main::settings().general.frameMeter != main::kFrameMeterOff)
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
                ui::layout::Box strip = ui::layout::frameMeterBox(wide, maxP, timerOn);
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
        storage::recordingSavedView(out);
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

    static u32 onDebugDrawOp(u32 subOp, const void* ptr)
    {
        switch (subOp)
        {
        case 0u: display::debugDrawCheck(); break;
        case 1u: display::debugDrawBegin(); break;
        case 2u: display::debugDrawEnd(); break;
        case 3u: display::drawBoxes(static_cast<Fighter*>(const_cast<void*>(ptr))); break;
        case 4u: display::drawStageCollision(); break;
        case 5u: return display::boxesAvailable() ? 1u : 0u;
        case 6u: return display::collisionAvailable() ? 1u : 0u;
        case 7u: display::drawEcb(static_cast<Fighter*>(const_cast<void*>(ptr))); break;
        case 8u: display::drawHitboxPass(); break;
        default: break;
        }
        return 0u;
    }

    static u32 onBackendHook(u32 op, u32 arg, const void* ptr)
    {
        if ((op >= 6u && op <= 12u) || op == 23u || op == 24u)
        {
            return (s_extraReplay != NULL && s_extraReplay->backendOp != NULL)
                       ? s_extraReplay->backendOp(op, arg, ptr)
                       : 0u;
        }
        else if (op == 16u)
        {
            return (s_extra2 != NULL && s_extra2->fighterSwapGrid != NULL)
                       ? s_extra2->fighterSwapGrid(arg, static_cast<const main::MenuPad*>(ptr))
                       : 0u;
        }
#if TM_TEST_TELEMETRY
        else if (op == 5u && ptr != NULL)
        {
            cpu::scriptClaim(*static_cast<const cpu::Owner*>(ptr));
        }
#endif
        else if (op >= 13u && op <= 15u)
        {
            return (s_extra2 != NULL && s_extra2->tmsOp != NULL)
                       ? s_extra2->tmsOp(op, ptr)
                       : static_cast<u32>(savestate::kTmsErrIoOpen);
        }
        else if (op >= 17u && op <= 20u)
        {
            return (s_extra2 != NULL && s_extra2->trainingControllerOp != NULL)
                       ? s_extra2->trainingControllerOp(op - 17u, arg)
                       : 0u;
        }
        else if (op == 21u || op == 22u)
        {
            return (s_extra2 != NULL && s_extra2->fighterKitsInputOp != NULL)
                       ? s_extra2->fighterKitsInputOp(op - 21u, static_cast<int>(arg))
                       : 0u;
        }
        else if (op == 26u)
        {
            extra2OlimarWarp(static_cast<Fighter*>(const_cast<void*>(ptr)), arg);
        }
        return 0u;
    }

    // Read-only VS / passive Replay Watch backend hook: ONLY exposes replay
    // lifecycle queries (ops 6..12, 23..24) and rejects all training-only ops.
    static u32 onVsReadOnlyBackendHook(u32 op, u32 arg, const void* ptr)
    {
        if ((op >= 6u && op <= 12u) || op == 23u || op == 24u)
        {
            return onBackendHook(op, arg, ptr);
        }
        if (op >= 13u && op <= 15u)
        {
            return static_cast<u32>(savestate::kTmsErrIoOpen);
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

    static void onDrawPageOverlay(u8 pageId, bool railMode)
    {
        uiAssetsDrawPageOverlay(pageId, railMode);
        if (s_extra2 != NULL && s_extra2->drawPageOverlay != NULL)
        {
            s_extra2->drawPageOverlay(pageId, railMode);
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
        ui::applyInfoPreset, inputViewerDraw,  onDebugDrawOp,       diCompassDraw,
        psaInspectorDraw,   onVsReadOnly3dDraw, NULL,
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
        heatmapDraw,       heatmapReset,       NULL,               NULL,
        NULL,              onCpuStep,          onSavedView,        grabVizDraw,
        NULL,              NULL,               NULL,               NULL,
        onOptionDesc,      onDrawPageOverlay,
        ui::infoWanted,    ui::infoStep,       ui::drawInfo,       ui::infoReset,
        ui::applyInfoPreset, inputViewerDraw,  onDebugDrawOp,       diCompassDraw,
        psaInspectorDraw,   onTimingAndPracticeDraw, onDrillHook,
        osdTopStartYHook,  NULL,               NULL,               NULL,
        onLedgeHud,        NULL,               ui::drawDebugOverlay,
        NULL,              onMatchHud,         NULL,
        onRecordingFile,   onBackendHook,      onReplayStepPads,
        onPerCharBestsOp,  record::storageAllocate,
        record::storageFree, onRecordStorageBase, record::slotWrite, record::slotRead,
        record::slotDropFront, onMenuDraw,     NULL,               NULL,
        NULL,              NULL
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
            s_mode = kModeTraining;
            s_extra2 = NULL;
            memcpy(&s_trainHooks, &kHooks, sizeof(s_trainHooks));
            main::setSlot2Exclusion(0u);
            TM_LOG("extra: extra2 detached\n");
            return true;
        }
        if (bridge->abiMagic != kExtra2BridgeMagic || bridge->abiVersion != kExtra2BridgeVersion
            || bridge->abiSize != static_cast<u16>(sizeof(Extra2Bridge))
            || bridge->moduleId < static_cast<u32>(TM_STUB_MODULE_ID + 5)
            || bridge->moduleId > static_cast<u32>(TM_STUB_MODULE_ID + 8))
        {
            TM_LOG("extra: extra2 ABI/id mismatch (%08x/%u/%u id=%u)\n", bridge->abiMagic,
                   static_cast<u32>(bridge->abiVersion), static_cast<u32>(bridge->abiSize), bridge->moduleId);
            return false;
        }
        s_extra2 = bridge;
        memcpy(&s_trainHooks, &kHooks, sizeof(s_trainHooks));
        s_trainHooks.alterRow = bridge->alterRow;
        s_trainHooks.alterEdited = bridge->alterEdited;
        s_trainHooks.characterLab = bridge->characterLab;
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
        s_trainHooks.overlaysOp = bridge->overlaysOp;
        s_trainHooks.fighterSwapRow = bridge->fighterSwapRow;
        s_trainHooks.fighterSwapChanged = bridge->fighterSwapChanged;
        s_trainHooks.fighterSwapApply = bridge->fighterSwapApply;
        s_trainHooks.fighterSwapBusy = bridge->fighterSwapBusy;
        s_trainHooks.adaptiveBias = bridge->adaptiveBias;
        s_trainHooks.adaptiveReset = bridge->adaptiveReset;
        main::setSlot2Exclusion(bridge->moduleId);
        TM_LOG("extra: extra2 registered (id %u)\n", bridge->moduleId);
        return true;
    }

    bool registerExtraReplay(const ExtraReplayBridge* bridge)
    {
        if (!isReplayMode())
        {
            return false;
        }
        if (bridge == NULL)
        {
            demoteReplayTakeover();
            s_extraReplay = NULL;
            main::setSlot2Exclusion(0u);
            TM_LOG("extra: extra_replay detached\n");
            return true;
        }
        if (bridge->abiMagic != kExtraReplayBridgeMagic || bridge->abiVersion != kExtraReplayBridgeVersion
            || bridge->abiSize != static_cast<u16>(sizeof(ExtraReplayBridge)))
        {
            TM_LOG("extra: extra_replay ABI mismatch (%08x/%u/%u)\n", bridge->abiMagic,
                   static_cast<u32>(bridge->abiVersion), static_cast<u32>(bridge->abiSize));
            return false;
        }
        s_extraReplay = bridge;
        main::setSlot2Exclusion(TM_STUB_MODULE_ID + 4);
#ifdef __MWERKS__
        // On stock 50CC P+, claim StockResource for MenuDescNet right after
        // extra_replay attaches (after BrepRuntime claims s_arena) and before
        // the first rolling Watch keyframe harvests StockResource.
        {
#include "menu_descriptions_size.inc"
            game::HeapUsage su;
            const u32 kNeed = game::kStockPackReserve + game::kPoolBlockHeader + kMenuDescBackingBytes;
            if (game::code_probe::resolve50ccStockHandle() != 0u && game::heapUsage(0x3Du, su) && su.largest >= kNeed
                && strcmp(game::heapName(0x3Du), "StockResource") == 0)
            {
                menuDescAttach();
            }
        }
#endif
        TM_LOG("extra: extra_replay registered\n");
        return true;
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif

    static const char* onReplaySubmenuSummary(u8 targetPageId, char* buf, u32 cap)
    {
        return (s_extraReplay != NULL && s_extraReplay->backendOp != NULL
                && s_extraReplay->backendOp(25u, static_cast<u32>(targetPageId) | (cap << 8), buf) != 0u)
                   ? buf
                   : NULL;
    }

    static void fillReplayWatchHooks(main::ExtraHooks& dst)
    {
        memcpy(&dst, &kVsReadOnlyHooks, sizeof(dst));
        dst.optionDesc = onOptionDesc;
        dst.submenuSummary = onReplaySubmenuSummary;
        dst.ledgeHud = onLedgeHud;
        dst.matchHud = onMatchHud;
        dst.menuDraw = onMenuDraw;
    }

    static void fillReplayPromotedHooks(main::ExtraHooks& dst)
    {
        fillReplayWatchHooks(dst);
        dst.pplusRecovery = pplusRecoveryStep;
        dst.pplusRecoveryReset = pplusRecoveryReset;
        dst.comboReset = onReplayTakeoverReset;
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
        pplusRecoveryReset(-1);
    }

    static void detachReplaySubsystems()
    {
        storage::recordingDetach();
        record::liteStartState().clear();
        if (s_replaySubsAttached)
        {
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
        bool want = s_extraReplay != NULL && s_extraReplay->isActive != NULL && s_extraReplay->isActive();
        if (want && s_mode == kModeReplayWatch)
        {
            if (!s_replaySubsAttached)
            {
                pplusRecoveryAttach();
                s_replaySubsAttached = true;
            }
            else
            {
                pplusRecoveryReset(-1);
            }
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
        s_extraReplay = NULL;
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
            setArenaHint(isSdBrep ? (108u * 1024u) : (isReplay ? (68u * 1024u) : (64u * 1024u)));
#else
            setArenaHint(isSdBrep ? (104u * 1024u) : (isReplay ? (64u * 1024u) : (60u * 1024u)));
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
            pplusTechAttach();
            fighterTechOverlayAttach();
            diAttach();
            frameDataAttach();
            if (!isReplay)
            {
                heatmapAttach();
            }
            grabVizAttach();
            uiAssetsAttach();
            inputViewerAttach();
            hitboxColorsAttach();
            psaInspectorAttach();
            frameMeterAttach();
            display::debugDrawCheck();
            ui::infoReset();
            if (isReplay)
            {
                // Leave MenuDescNet lazy (optionDesc/extraString) so BrepRuntime
                // always claims Heaps::Network first on non-50CC builds.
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
        const bool isExtraLab = policy::trainingSlot2Kind(main::services().settings()) == iface::kKindExtraLab;
#if TM_TEST_TELEMETRY
        setArenaHint(isExtraLab ? (92u * 1024u) : (76u * 1024u));
#else
        setArenaHint(isExtraLab ? (84u * 1024u) : (68u * 1024u));
#endif
        game::statusNamesAttach();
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
        pplusTechAttach();
        fighterTechOverlayAttach();
        diAttach();
        frameDataAttach();
        heatmapAttach();
        grabVizAttach();
        uiAssetsAttach();
        inputViewerAttach();
        hitboxColorsAttach();
        psaInspectorAttach();
        frameMeterAttach();
        display::debugDrawCheck();
        record::liteStartState().clear();
        const drills::Session* ds = drills::sessionIn(main::services().settings());
        game::readyGoSkipApply(game::readyGoSkipAllowed(true, main::settings().controls.skipReadyGo,
                                                        ds != NULL ? ds->drill : 0));
        storage::recordingAttach(main::services().settings());
#if TM_TEST_TELEMETRY
        cpu::scriptAttach();
#endif
        memcpy(&s_trainHooks, &kHooks, sizeof(s_trainHooks));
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
            s_extraReplay = NULL;
            main::setSlot2Exclusion(0u);
            if (wasReplay)
            {
                brepPlayerDiscardOrphan(main::services().settings());
            }
            menuDescDetach();
            frameMeterDetach();
            psaInspectorDetach();
            hitboxColorsDetach();
            inputViewerDetach();
            uiAssetsDetach();
            grabVizDetach();
            heatmapDetach();
            frameDataDetach();
            diHideDrawDi(false);
            diDetach();
            fighterTechOverlayDetach();
            pplusTechDetach();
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
        main::setSlot2Exclusion(0u);
        game::readyGoSkipRestore();
#if TM_TEST_TELEMETRY
        cpu::scriptDetach();
#endif
        storage::recordingDetach();
        record::liteStartState().clear();
        record::storageFree();
        frameMeterDetach();
        psaInspectorDetach();
        hitboxColorsDetach();
        inputViewerDetach();
        uiAssetsDetach();
        fighterTechOverlayDetach();
        pplusTechDetach();
        // Project+'s own Draw DI is put back as it was.
        diHideDrawDi(false);
        diDetach();
        frameDataDetach();
        heatmapDetach();
        grabVizDetach();
        coreDrillEnginesDetach();
        pplusRecoveryDetach();
        stageGeomDetach();
        menuDescDetach();
        extraFrameSnapshotDetach();
#ifdef __MWERKS__
        ui::pages::pageStringsDetach();
#endif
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
