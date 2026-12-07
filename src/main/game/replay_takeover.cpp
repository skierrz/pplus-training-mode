#include "main/game/replay_takeover.h"

#ifdef __MWERKS__
#include <OS/OSInterrupt.h>
#include <OS/OSTime.h>
#include <ai/ai_mgr.h>
#include <ft/ft_entry.h>
#include <ft/ft_entry_manager.h>
#include <gf/gf_application.h>
#include <gf/gf_heap_manager.h>
#include <gf/gf_pad_status.h>
#include <gf/gf_pad_system.h>
#include <gf/gf_scene.h>
#include <sr/sr_common.h>
#endif

#include "extra/net_alloc.h"
#include "main/cpu/driver.h"
#include "main/cpu/fighter_input.h"
#include "main/game/fighters.h"
#include "main/game/freeze.h"
#include "main/game/pad_inmatch.h"
#include "main/game/tracker.h"
#include "main/record/slots.h"
#include "main/record/start_state.h"
#include "main/savestate/savestate.h"
#include "main/savestate/snapshot.h"
#include "main/services.h"
#include "main/storage/recording_file.h"
#include "shared/game/heap.h"
#include "shared/game/mem.h"
#include "shared/game/menu_sound.h"
#include "shared/game/pad_bits.h"
#include "shared/game/scene.h"
#include "shared/log.h"
#include "shared/pplus_addrs.h"
#include "shared/replay_bridge.h"

namespace tm {
namespace game {
    enum {
        kIpSwitchTailOff = 0x1Cu,
        kIpSwitchFlagsOff = 0x24u,
        kIpSwitchReplayMask = 0x90u,   // armed (0x80) | paused (0x10)
        kPadCfgPlayerPortsOff = 0xB5u,
        kPadCfgRevMapOff = 0x18Cu,
        kAiInputContNoOff = 0x08u,     // 32-bit s32 m_contNo (0x10..0x13 in replays)
        kAiInputHumanFlagOff = 0x28u,  // u8 m_humanPadFlag
        kAiMgrFlagsOff = 0x84u,
        kSceneRuleOff = 0x54u,
        kSceneInfoOff = 0x68u,
        kRuleHasTimeLimitOff = 0xD0u,
        kRuleCheckStockEndOff = 0xD1u,
        kRuleEndCheckOff = 0xD5u,
        kInfoReplayFlagOff = 0xC0u,
        kAppStepBudgetOff = 0xFCu,
        kPadSysFramesOff = 0x30u,
        kFighterInputStickXOff = 0x10u,
        kFighterInputStickYOff = 0x14u,
        kFighterInputButtonsOff = 0x0Cu,
        kModalRepeatStart = 18u,
        kModalRepeatEvery = 5u
    };

    static ReplayTakeoverCore s_core;
#ifdef __MWERKS__
    static ReplayCursorSnapshot* s_watchCursor = NULL;
    static replay::SliceFrame* s_extSliceBuf = NULL;
    static bool s_padCfgSaved = false;
    static u8 s_savedPlayerToPort[kReplayMaxPlayers];
    static s32 s_savedPortToPlayer[kReplayMaxPorts];
    static u32 s_lastPassTick = 0u;
    static u32 s_avgSimUs = 2500u;
    static u32 s_lastFfSteps = 1u;
    static bool s_ffBurstRan = false;
    static bool s_sliceStorageMine = false;
    static int s_lastWatchCursorIdx = -1;
    static u32 s_lastHostSeq = 0u;
    static u32 s_modalPrevBtns = 0u;
    static s8 s_modalHoldDir = 0;
    static u8 s_modalHoldFrames = 0u;
    static s8 s_modalPrevHDir = 0;
    static u32 s_startPrevMask = 0u;
    static u32 s_closeReleaseMask[iface::kPadCount];
    static bool s_vanillaPauseInjectGame = false;
#endif

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void resetCore(bool inSession, ReplaySourceKind src)
    {
        replayCoreReset(s_core, inSession, src);
    }

    static void returnToWatch(u32 frame)
    {
        replayCoreReturnToWatch(s_core, frame);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

#ifdef __MWERKS__
    static void setModalFreeze(bool frozen)
    {
        setFrozen(frozen);
        setGameplayPaused(frozen);
        setCameraPaused(frozen);
    }

    static int findOpponentPlayer(const FighterRef* refs, int n, int targetPlayer)
    {
        for (int i = 0; i < n; i++)
        {
            if (refs[i].playerNo != targetPlayer)
            {
                return refs[i].playerNo;
            }
        }
        return (targetPlayer == 0) ? 1 : 0;
    }

    static void applyCloseReleaseWait(gfPadStatus* pads)
    {
        for (int p = 0; p < iface::kPadCount; p++)
        {
            if (s_closeReleaseMask[p] == 0u)
            {
                continue;
            }
            if (!padConnectedInMatch(p, pads[p]))
            {
                s_closeReleaseMask[p] = 0u;
                continue;
            }
            u32 still = pads[p].m_buttonsCurrentFrame.bits & s_closeReleaseMask[p];
            s_closeReleaseMask[p] = still;
            if (still != 0u)
            {
                clearPadBits(pads[p], still);
            }
        }
    }

    static void latchModalCloseRelease(const u32 preBtns[iface::kPadCount], const gfPadStatus* pads)
    {
        s_startPrevMask = 0u;
        for (int p = 0; p < iface::kPadCount; p++)
        {
            s_closeReleaseMask[p] = preBtns[p];
            if (pads != NULL && padConnectedInMatch(p, pads[p])
                && (preBtns[p] & inMatchPad(pads[p].m_controllerType).start) != 0u)
            {
                s_startPrevMask |= (1u << p);
            }
        }
    }

    static void swallowAllPads(gfPadStatus* pads)
    {
        for (int p = 0; p < iface::kPadCount; p++)
        {
            clearPadBits(pads[p], 0xFFFFFFFFu);
            pads[p].m_stickX = 0;
            pads[p].m_stickY = 0;
            pads[p].m_subStickX = 0;
            pads[p].m_subStickY = 0;
            pads[p].m_lTriggerAnalog = 0;
            pads[p].m_rTriggerAnalog = 0;
        }
    }

    static replay::ExternalReplayBridge* activeBridge()
    {
        u8* blk = main::services().settings();
        return replay::bridgeOfflinePlaybackArmed(blk) ? replay::bridgeIn(blk) : NULL;
    }

    static u32 replayHeapEndAddr()
    {
        HeapUsage u;
        if (!heapUsage(Heaps::Replay, u))
        {
            return 0u;
        }
        if (u.end < u.start + kReplayScratchTailBytes)
        {
            return 0u;
        }
        return isRam(reinterpret_cast<void*>(u.end - kReplayScratchTailBytes)) ? u.end : 0u;
    }

    static bool captureReplayCursor(ReplayCursorSnapshot& out, u32 frame)
    {
        u32 replayEnd = replayHeapEndAddr();
        void* ipSwitch = *reinterpret_cast<void* const*>(addrs::dol::kIpSwitchPtr);
        if (replayEnd == 0u || !isRam(ipSwitch))
        {
            replayCursorReset(out);
            return false;
        }
        const void* keyRec = reinterpret_cast<const void*>(addrs::pplus::kReplayModeAddr);
        const void* swTail = reinterpret_cast<const u8*>(ipSwitch) + kIpSwitchTailOff;
        const void* scratch = reinterpret_cast<const void*>(replayEnd - kReplayScratchTailBytes);
        return replayCursorPack(out, frame, replayEnd, keyRec, swTail, scratch);
    }

    static bool restoreReplayCursor(const ReplayCursorSnapshot& snap)
    {
        u32 replayEnd = replayHeapEndAddr();
        void* ipSwitch = *reinterpret_cast<void* const*>(addrs::dol::kIpSwitchPtr);
        if (!isRam(ipSwitch) || !replayCursorValidate(snap, replayEnd))
        {
            return false;
        }
        BOOL irq = OSDisableInterrupts();
        memcpy(reinterpret_cast<void*>(addrs::pplus::kReplayModeAddr), snap.keyRecorder, kReplayKeyRecBytes);
        memcpy(reinterpret_cast<u8*>(ipSwitch) + kIpSwitchTailOff, snap.ipSwitchTail, kReplayIpSwitchTailBytes);
        memcpy(reinterpret_cast<void*>(replayEnd - kReplayScratchTailBytes), snap.replayScratch,
               kReplayScratchTailBytes);
        OSRestoreInterrupts(irq);
        return true;
    }

    static void forgetPadFrames()
    {
        gfPadSystem* pads = g_gfPadSystem;
        if (isRam(pads))
        {
            BOOL irq = OSDisableInterrupts();
            *reinterpret_cast<s32*>(reinterpret_cast<u32>(pads) + kPadSysFramesOff) = 0;
            OSRestoreInterrupts(irq);
        }
    }

    static void setStepBudget(u32 steps)
    {
        gfApplication* app = g_gfApplication;
        if (isRam(app))
        {
            *reinterpret_cast<s32*>(reinterpret_cast<u32>(app) + kAppStepBudgetOff) = replayStepBudgetForSteps(steps);
        }
    }

    static void restorePadConfigIfSaved()
    {
        if (!s_padCfgSaved)
        {
            return;
        }
        u8* padCfg = *reinterpret_cast<u8* const*>(addrs::dol::kIpPadConfigPtr);
        if (isRam(padCfg))
        {
            memcpy(padCfg + kPadCfgPlayerPortsOff, s_savedPlayerToPort, sizeof(s_savedPlayerToPort));
            memcpy(padCfg + kPadCfgRevMapOff, s_savedPortToPlayer, sizeof(s_savedPortToPlayer));
        }
        s_padCfgSaved = false;
    }

    static void releaseSliceStorageIfMine()
    {
        if (s_sliceStorageMine)
        {
            record::storageFree();
            s_sliceStorageMine = false;
        }
    }
#endif

    void replayAttach(bool inSession)
    {
        ReplaySourceKind src = kReplaySrcSqReplay;
#ifdef __MWERKS__
        s_padCfgSaved = false;
        s_lastPassTick = 0u;
        s_avgSimUs = 2500u;
        s_ffBurstRan = false;
        s_sliceStorageMine = false;
        s_lastWatchCursorIdx = -1;
        s_lastHostSeq = 0u;
        s_modalPrevBtns = 0u;
        s_modalHoldDir = 0;
        s_modalHoldFrames = 0u;
        s_modalPrevHDir = 0;
        s_startPrevMask = 0u;
        memset(s_closeReleaseMask, 0, sizeof(s_closeReleaseMask));
        s_vanillaPauseInjectGame = false;
        extra::freeNetPtr(s_watchCursor);
        extra::freeNetPtr(s_extSliceBuf);

        replay::ExternalReplayBridge* ext = activeBridge();
        if (inSession && ext != NULL)
        {
            src = kReplaySrcExternalBridge;
            s_lastHostSeq = ext->hostSeq;
            s_extSliceBuf = extra::allocNetArray<replay::SliceFrame>(replay::kSliceMaxFrames);
            ext->sliceBufAddr = s_extSliceBuf != NULL ? reinterpret_cast<u32>(s_extSliceBuf) : 0u;
            ext->sliceCapacity = s_extSliceBuf != NULL ? static_cast<u16>(replay::kSliceMaxFrames) : 0u;
            ext->guestCmd = static_cast<u8>(replay::kCmdNone);
        }
        else if (inSession)
        {
            s_watchCursor = extra::allocNetArray<ReplayCursorSnapshot>(kReplayKeyframeCount);
            if (s_watchCursor != NULL)
            {
                for (int i = 0; i < kReplayKeyframeCount; i++)
                {
                    replayCursorReset(s_watchCursor[i]);
                }
            }
        }
#endif
        resetCore(inSession, src);
#ifdef __MWERKS__
        if (inSession && src == kReplaySrcExternalBridge)
        {
            replay::ExternalReplayBridge* ext = activeBridge();
            if (ext != NULL)
            {
                s_core.extSourceSubKind = ext->sourceKind;
                s_core.totalFrames = ext->totalFrames;
            }
            TM_LOG("replay: passive watch attached (TMRB external bridge src=%u total=%u)\n",
                   static_cast<unsigned>(s_core.extSourceSubKind), s_core.totalFrames);
        }
        else if (inSession)
        {
            TM_LOG("replay: passive watch attached (sqReplay)\n");
        }
#endif
    }

#ifdef __MWERKS__
#pragma dont_inline on
    static void closeActiveReplay()
    {
        if (s_core.modal.open != 0u)
        {
            s_core.modal.open = 0u;
            setModalFreeze(false);
        }
        restorePadConfigIfSaved();
        releaseSliceStorageIfMine();
        resetCore(false, kReplaySrcNone);
    }
#pragma dont_inline reset
#endif

    void replayDetach()
    {
#ifdef __MWERKS__
        memset(s_closeReleaseMask, 0, sizeof(s_closeReleaseMask));
        s_startPrevMask = 0u;
        replay::ExternalReplayBridge* ext = activeBridge();
        if (ext != NULL)
        {
            ext->sliceBufAddr = 0u;
            ext->sliceCapacity = 0u;
            ext->guestCmd = static_cast<u8>(replay::kCmdNone);
        }
        if (s_core.phase != kReplayOff)
        {
            TM_LOG("replay: detached (phase=%u)\n", static_cast<unsigned>(s_core.phase));
        }
        closeActiveReplay();
        extra::freeNetPtr(s_watchCursor);
        extra::freeNetPtr(s_extSliceBuf);
#else
        if (s_core.phase != kReplayOff)
        {
            TM_LOG("replay: detached (phase=%u)\n", static_cast<unsigned>(s_core.phase));
        }
        resetCore(false, kReplaySrcNone);
#endif
    }

    bool replaySession()
    {
        return s_core.phase != kReplayOff;
    }

    bool replayWatching()
    {
        return s_core.phase == kReplayWatching;
    }

    bool replayActive()
    {
        return s_core.phase == kReplayActive;
    }

    bool replayModalOpen()
    {
        return s_core.phase != kReplayOff && s_core.modal.open != 0u;
    }

    bool replayIsLabCpu(int playerNo)
    {
        return replayRoleForPlayer(s_core, playerNo) == kReplayRoleLabCpu;
    }

    int replayTargetPlayer()
    {
        return s_core.phase == kReplayActive ? static_cast<int>(s_core.targetPlayer) : -1;
    }

    const ReplayTakeoverCore& replayCoreState()
    {
        return s_core;
    }

    void replayOnFrame()
    {
#ifdef __MWERKS__
        ReplayTakeoverCore& core = s_core;
        if (core.phase == kReplayOff)
        {
            return;
        }
        replayTickNotice(core);
        u32 curFrame = (core.sourceKind == kReplaySrcExternalBridge)
                           ? core.watchFrame
                           : *reinterpret_cast<const u32*>(addrs::dol::kGameFrameCounter);
        if (core.phase == kReplayWatching || core.phase == kReplayPrerollCountdown)
        {
            if (core.sourceKind != kReplaySrcExternalBridge)
            {
                core.watchFrame = curFrame;
            }
            if (core.watchTicks < 0xFFFFFFFFu)
            {
                core.watchTicks++;
            }
            u8 alive[kReplayMaxPlayers] = {1, 1, 1, 1};
            u16 pcts[kReplayMaxPlayers] = {0, 0, 0, 0};
            FighterRef refs[kMaxFighters];
            int n = listFighters(refs, kMaxFighters);
            int count = 0;
            for (int i = 0; i < n; i++)
            {
                int p = refs[i].playerNo;
                if (p < 0 || p >= kReplayMaxPlayers)
                {
                    continue;
                }
                FighterState fs;
                if (!readState(refs[i], fs))
                {
                    continue;
                }
                alive[p] = (fs.status == kStatusDead) ? 0u : 1u;
                int dmg = static_cast<int>(fs.damage);
                pcts[p] = static_cast<u16>(dmg > 0 ? (dmg > 999 ? 999 : dmg) : 0);
                if (p + 1 > count)
                {
                    count = p + 1;
                }
            }
            if (core.phase == kReplayWatching && count >= 2)
            {
                replayDetectEvents(core, curFrame, alive, pcts, count);
            }
        }
#endif
    }

#ifdef __MWERKS__
    static void suppressReplayMatchEnd()
    {
        gfScene* sc = currentScene();
        if (!sceneIs(sc, "scMelee"))
        {
            return;
        }
        u8* rule = reinterpret_cast<u8*>(wordAt(sc, kSceneRuleOff));
        if (isRam(rule))
        {
            rule[kRuleHasTimeLimitOff] = 0;
            rule[kRuleCheckStockEndOff] = 0;
            rule[kRuleEndCheckOff] = 0;
        }
        u8* info = reinterpret_cast<u8*>(wordAt(sc, kSceneInfoOff));
        if (isRam(info))
        {
            info[kInfoReplayFlagOff] &= static_cast<u8>(~0x80u);
        }
    }

    static void syncAiFlagsForMode(int targetPlayer, ReplayOpponentMode oppMode)
    {
        ftEntryManager* entries = g_ftEntryManager;
        u8* aiMgr = reinterpret_cast<u8*>(g_aiMgr);
        if (!isRam(entries) || !isRam(aiMgr))
        {
            return;
        }
        FighterRef refs[kMaxFighters];
        int n = listFighters(refs, kMaxFighters);
        for (int i = 0; i < n; i++)
        {
            ftEntry* ent = entries->getEntity(refs[i].entryId);
            if (!isRam(ent) || ent->m_slotIndex < 0 || ent->m_slotIndex >= 8)
            {
                continue;
            }
            bool isTarget = (refs[i].playerNo == targetPlayer);
            aiMgr[kAiMgrFlagsOff + ent->m_slotIndex] = (!isTarget && oppMode == kReplayOppGameAi) ? 1u : 0u;
        }
    }

    static bool applyWiiTakeover(int targetPlayer, int livePort, ReplayOpponentMode oppMode, bool stopIpSwitch)
    {
        if (stopIpSwitch)
        {
            void* ipSwitch = *reinterpret_cast<void* const*>(addrs::dol::kIpSwitchPtr);
            if (!isRam(ipSwitch))
            {
                return false;
            }
            typedef u32 (*StopPlayFn)(void*);
            reinterpret_cast<StopPlayFn>(addrs::dol::kIpSwitchStopPlay)(ipSwitch);
            reinterpret_cast<u8*>(ipSwitch)[kIpSwitchFlagsOff] &= static_cast<u8>(~kIpSwitchReplayMask);
        }

        u8 p2port[kReplayMaxPlayers];
        s32 port2p[kReplayMaxPorts];
        replayComputePadMap(targetPlayer, livePort, p2port, port2p);
        u8* padCfg = *reinterpret_cast<u8* const*>(addrs::dol::kIpPadConfigPtr);
        if (isRam(padCfg))
        {
            if (!s_padCfgSaved)
            {
                memcpy(s_savedPlayerToPort, padCfg + kPadCfgPlayerPortsOff, sizeof(s_savedPlayerToPort));
                memcpy(s_savedPortToPlayer, padCfg + kPadCfgRevMapOff, sizeof(s_savedPortToPlayer));
                s_padCfgSaved = true;
            }
            memcpy(padCfg + kPadCfgPlayerPortsOff, p2port, sizeof(p2port));
            memcpy(padCfg + kPadCfgRevMapOff, port2p, sizeof(port2p));
        }

        ftEntryManager* entries = g_ftEntryManager;
        if (isRam(entries))
        {
            FighterRef refs[kMaxFighters];
            int n = listFighters(refs, kMaxFighters);
            for (int i = 0; i < n; i++)
            {
                ftEntry* ent = entries->getEntity(refs[i].entryId);
                if (!isRam(ent) || !isRam(ent->m_input))
                {
                    continue;
                }
                u8* aiInput = reinterpret_cast<u8*>(wordAt(ent->m_input, 0x0Cu));
                if (!isRam(aiInput))
                {
                    continue;
                }
                bool isTarget = (refs[i].playerNo == targetPlayer);
                *reinterpret_cast<s32*>(aiInput + kAiInputContNoOff) = isTarget ? static_cast<s32>(livePort) : -1;
                aiInput[kAiInputHumanFlagOff] = isTarget ? 1u : 0u;
            }
        }
        syncAiFlagsForMode(targetPlayer, oppMode);
        suppressReplayMatchEnd();
        return true;
    }

    static bool startMethodB2SliceCapture(int targetPlayer, int livePort, int opponentPlayer)
    {
        ReplayTakeoverCore& core = s_core;
        bool hadStorage = record::storageReady();
        if (!hadStorage && !record::storageAllocate(true))
        {
            return false;
        }
        if (!hadStorage)
        {
            s_sliceStorageMine = true;
        }
        if (!savestate::captureDirect(savestate::kSlotRecording))
        {
            releaseSliceStorageIfMine();
            return false;
        }
        record::runLogClear(1);
        if (!replaySliceBeginCapture(core, targetPlayer, livePort, opponentPlayer, kReplayDefaultSliceFrames))
        {
            releaseSliceStorageIfMine();
            return false;
        }
        TM_LOG("replay: Method B2 slice capture started (opp P%d, up to %u frames)\n", opponentPlayer + 1,
               static_cast<unsigned>(core.slice.maxFrames));
        return true;
    }

    static void finishMethodB2SliceCapture(int fighterCount)
    {
        ReplayTakeoverCore& core = s_core;
        forgetPadFrames();
        if (!savestate::restoreDirect(savestate::kSlotRecording))
        {
            TM_LOG("replay: Method B2 restore failed; falling back to Lab CPU\n");
            core.slice.capturedFrames = 0u;
        }
        u16 captured = core.slice.capturedFrames;
        ReplayOpponentMode mode = captured > 0u ? kReplayOppReplaySlice : kReplayOppLabCpu;
        if (applyWiiTakeover(core.targetPlayer, core.livePort, mode, true))
        {
            u32 frame = *reinterpret_cast<const u32*>(addrs::dol::kGameFrameCounter);
            replayCoreActivate(core, core.targetPlayer, core.livePort, mode, frame, fighterCount);
            if (captured > 0u)
            {
                replaySliceStartPlayback(core);
            }
            TM_LOG("replay: Method B2 takeover complete (%u opponent frames -> %s)\n",
                   static_cast<unsigned>(captured), captured > 0u ? "Replay Slice" : "Lab CPU");
        }
        else
        {
            releaseSliceStorageIfMine();
            returnToWatch(core.watchFrame);
        }
    }

    static void ingestExternalSlice(const replay::ExternalReplayBridge& ext)
    {
        ReplayTakeoverCore& core = s_core;
        if (s_extSliceBuf == NULL || ext.sliceCount == 0u)
        {
            core.slice.capturedFrames = 0u;
            return;
        }
        u16 count = ext.sliceCount;
        if (count > static_cast<u16>(replay::kSliceMaxFrames))
        {
            count = static_cast<u16>(replay::kSliceMaxFrames);
        }
        bool hadStorage = record::storageReady();
        if (!hadStorage && !record::storageAllocate(true))
        {
            core.slice.capturedFrames = 0u;
            return;
        }
        if (!hadStorage)
        {
            s_sliceStorageMine = true;
        }
        record::runLogClear(1);
        for (u16 i = 0u; i < count; i++)
        {
            record::Input in;
            memset(&in, 0, sizeof(in));
            in.buttons = replayGfToIpButtons(s_extSliceBuf[i].buttons);
            in.x = replayNormStick(s_extSliceBuf[i].stickX);
            in.y = replayNormStick(s_extSliceBuf[i].stickY);
            in.cx = replayNormStick(s_extSliceBuf[i].cStickX);
            in.cy = replayNormStick(s_extSliceBuf[i].cStickY);
            if ((in.cx > 0.25f || in.cx < -0.25f || in.cy > 0.25f || in.cy < -0.25f)
                && (in.buttons & 0x0001u) == 0u)
            {
                in.buttons |= 0x0001u;
                if (in.x > -0.15f && in.x < 0.15f && in.y > -0.15f && in.y < 0.15f)
                {
                    in.x = in.cx;
                    in.y = in.cy;
                }
            }
            record::runLogWrite(1, static_cast<int>(i), in);
        }
        core.slice.opponentPlayer = ext.sliceOpponent < kReplayMaxPlayers ? ext.sliceOpponent : 1u;
        core.slice.capturedFrames = count;
    }

    static bool tryReturnToWatch()
    {
        ReplayTakeoverCore& core = s_core;
        if (core.sourceKind == kReplaySrcExternalBridge)
        {
            replay::ExternalReplayBridge* ext = activeBridge();
            if (ext != NULL)
            {
                ext->guestCmd = static_cast<u8>(replay::kCmdReturnToWatch);
                ext->guestSeq++;
            }
            releaseSliceStorageIfMine();
            restorePadConfigIfSaved();
            returnToWatch(core.watchFrame);
            TM_LOG("replay: ext return-to-watch\n");
            return true;
        }
        if (s_watchCursor == NULL || s_lastWatchCursorIdx < 0 || s_lastWatchCursorIdx >= kReplayKeyframeCount)
        {
            replaySetNotice(core, kReplayNoticeNoKeyframe);
            return false;
        }
        const ReplayKeyframeEntry& kf = core.keyframes.entries[s_lastWatchCursorIdx];
        const ReplayCursorSnapshot& cur = s_watchCursor[s_lastWatchCursorIdx];
        u32 replayEnd = replayHeapEndAddr();
        void* ipSwitch = *reinterpret_cast<void* const*>(addrs::dol::kIpSwitchPtr);
        if (kf.valid == 0u || cur.valid == 0u || !isRam(ipSwitch) || !replayCursorValidate(cur, replayEnd))
        {
            replaySetNotice(core, kReplayNoticeNoKeyframe);
            return false;
        }
        releaseSliceStorageIfMine();
        if (!savestate::restoreDirect(kf.savestateSlot))
        {
            return false;
        }
        if (!restoreReplayCursor(cur))
        {
            return false;
        }
        restorePadConfigIfSaved();
        returnToWatch(kf.frame);
        TM_LOG("replay: returned to passive watch at frame %u (slot %u)\n", kf.frame,
               static_cast<unsigned>(kf.savestateSlot));
        return true;
    }

    static bool engageTakeoverNow(int targetPlayer, int livePort, ReplayOpponentMode oppMode, int fighterCount,
                                  int opponentPlayer)
    {
        if (targetPlayer < 0 || targetPlayer >= kReplayMaxPlayers || livePort < 0 || livePort >= kReplayMaxPorts)
        {
            return false;
        }
        ReplayTakeoverCore& core = s_core;
        if (core.sourceKind == kReplaySrcSqReplay && oppMode == kReplayOppReplaySlice && fighterCount == 2
            && opponentPlayer >= 0 && core.phase != kReplayActive
            && startMethodB2SliceCapture(targetPlayer, livePort, opponentPlayer))
        {
            return true;
        }
        if (oppMode == kReplayOppReplaySlice && core.slice.capturedFrames == 0u)
        {
            oppMode = kReplayOppLabCpu;
        }
        bool stopSwitch = (core.sourceKind == kReplaySrcSqReplay);
        if (!applyWiiTakeover(targetPlayer, livePort, oppMode, stopSwitch))
        {
            return false;
        }
        u32 frame = (core.sourceKind == kReplaySrcExternalBridge)
                        ? core.watchFrame
                        : *reinterpret_cast<const u32*>(addrs::dol::kGameFrameCounter);
        if (!replayCoreActivate(core, targetPlayer, livePort, oppMode, frame, fighterCount))
        {
            return false;
        }
        if (oppMode == kReplayOppReplaySlice && core.slice.capturedFrames > 0u)
        {
            replaySliceStartPlayback(core);
        }
        TM_LOG("replay: takeover active (P%d <- port %d, opp=%u, fighters=%d, frame=%u)\n", targetPlayer + 1,
               livePort + 1, static_cast<unsigned>(oppMode), fighterCount, frame);
        return true;
    }
#endif

    bool replayExportMoment()
    {
#ifdef __MWERKS__
        if (s_core.phase != kReplayActive)
        {
            replaySetNotice(s_core, kReplayNoticeExportFail);
            return false;
        }
        FighterRef refs[kMaxFighters];
        int fighterCount = listFighters(refs, kMaxFighters);
        record::Players who;
        who.hmn = static_cast<int>(s_core.targetPlayer);
        who.cpu = findOpponentPlayer(refs, fighterCount, who.hmn);
        const char* why = NULL;
        if (!record::liteStartState().save(who, why))
        {
            why = (why != NULL) ? why : "save";
        }
        else
        {
            if (s_core.slice.capturedFrames > 0u)
            {
                const record::Slot* src = record::runLogSlot(1);
                record::Slot* dst = record::slotAt(1, 0);
                if (src != NULL && dst != NULL && !record::slotEmpty(*src))
                {
                    record::slotCopy(*dst, *src);
                }
            }
            if (storage::exportRecording())
            {
                replaySetNotice(s_core, kReplayNoticeExported);
                TM_LOG("replay: exported moment (.tmr)\n");
                return true;
            }
            why = "storage";
        }
        replaySetNotice(s_core, kReplayNoticeExportFail);
        TM_LOG("replay: export moment failed (%s)\n", why);
        return false;
#else
        return false;
#endif
    }

    bool replayTriggerTakeover(int targetPlayer, int livePort, ReplayOpponentMode oppMode, const MatchState& match)
    {
        ReplayTakeoverCore& core = s_core;
        FighterRef refs[kMaxFighters];
        int fighterCount = listFighters(refs, kMaxFighters);
        if (!replayCanTakeover(core, match.running, match.paused, savestate::loadingFiles(), fighterCount,
                               targetPlayer, livePort)
            && !replayCanSwitchTarget(core, match.running, match.paused, savestate::loadingFiles(), fighterCount,
                                      targetPlayer, livePort))
        {
            return false;
        }
        bool targetPresent = false;
        int opponentPlayer = -1;
        for (int i = 0; i < fighterCount; i++)
        {
            if (refs[i].playerNo == targetPlayer)
            {
                targetPresent = true;
            }
            else if (opponentPlayer < 0)
            {
                opponentPlayer = refs[i].playerNo;
            }
        }
        if (!targetPresent)
        {
            return false;
        }
#ifdef __MWERKS__
        // External Replay Bridge (Brawl Online .brep / Brawlback / Harness):
        // Ask the host emulator to seek back prerollFrames, copy opponent FRMS
        // inputs into sliceBufAddr, and un-neutralize livePort.
        if (core.sourceKind == kReplaySrcExternalBridge)
        {
            replay::ExternalReplayBridge* ext = activeBridge();
            if (ext != NULL)
            {
                s_lastHostSeq = ext->hostSeq;
                ext->targetPlayer = static_cast<u8>(targetPlayer);
                ext->livePort = static_cast<u8>(livePort);
                ext->oppMode = static_cast<u8>(oppMode);
                ext->prerollFrames = core.keyframes.prerollFrames;
                ext->guestCmd = static_cast<u8>(replay::kCmdTakeover);
                ext->guestSeq++;
                TM_LOG("replay: TMRB takeover requested (P%d <- port %d, preroll=%uf)\n", targetPlayer + 1,
                       livePort + 1, static_cast<unsigned>(core.keyframes.prerollFrames));
                return true;
            }
        }

        // Native sqReplay Pre-Roll: if enabled and a rolling keyframe + cursor
        // covers (curFrame - prerollFrames), restore and play the visual lead-in!
        if (core.phase == kReplayWatching && core.keyframes.prerollFrames > 0u && s_watchCursor != NULL)
        {
            u32 curFrame = *reinterpret_cast<const u32*>(addrs::dol::kGameFrameCounter);
            u8 kfIdx = 0u;
            u8 kfSlot = 0u;
            u32 burst = 0u;
            if (replayPlanPrerollEx(core.keyframes, curFrame, core.keyframes.prerollFrames, 360u, kfIdx, kfSlot,
                                    burst)
                && kfIdx < kReplayKeyframeCount && s_watchCursor[kfIdx].valid != 0u
                && replayCursorValidate(s_watchCursor[kfIdx], replayHeapEndAddr())
                && savestate::restoreDirect(kfSlot) && restoreReplayCursor(s_watchCursor[kfIdx]))
            {
                replayBeginPreroll(core, targetPlayer, livePort, oppMode, burst, core.keyframes.prerollFrames);
                TM_LOG("replay: pre-roll started (kf slot %u, burst=%uf, countdown=%uf)\n",
                       static_cast<unsigned>(kfSlot), burst, static_cast<unsigned>(core.keyframes.prerollFrames));
                return true;
            }
        }
        return engageTakeoverNow(targetPlayer, livePort, oppMode, fighterCount, opponentPlayer);
#else
        if (!replayCoreActivate(core, targetPlayer, livePort, oppMode, 0u, fighterCount))
        {
            return false;
        }
        return true;
#endif
    }

    void replayOnFighterInput(const iface::FighterInput* call)
    {
#ifdef __MWERKS__
        ReplayTakeoverCore& core = s_core;
        if (call == NULL || !isRam(call->input)
            || (core.phase != kReplayCaptureSlice && core.phase != kReplayActive))
        {
            return;
        }
        cpu::Owner who;
        if (!cpu::findOwner(call->input, call->entryId, who) || who.sub)
        {
            return;
        }
        if (core.phase == kReplayCaptureSlice)
        {
            if (who.playerNo != static_cast<int>(core.slice.opponentPlayer))
            {
                return;
            }
            bool stillPlaying = (*reinterpret_cast<const u32*>(addrs::pplus::kReplayModeAddr) == 1u);
            u16 idx = core.slice.capturedFrames;
            if (replaySliceRecordStep(core.slice, stillPlaying))
            {
                record::Input in;
                memset(&in, 0, sizeof(in));
                in.x = *reinterpret_cast<const float*>(reinterpret_cast<u32>(call->input) + kFighterInputStickXOff);
                in.y = *reinterpret_cast<const float*>(reinterpret_cast<u32>(call->input) + kFighterInputStickYOff);
                in.buttons = *reinterpret_cast<const u32*>(reinterpret_cast<u32>(call->input) + kFighterInputButtonsOff);
                record::runLogWrite(1, static_cast<int>(idx), in);
            }
            return;
        }
        if (core.phase == kReplayActive && core.opponentMode == kReplayOppReplaySlice && core.slice.active != 0u
            && who.playerNo == static_cast<int>(core.slice.opponentPlayer))
        {
            FighterRef refs[kMaxFighters];
            int n = listFighters(refs, kMaxFighters);
            int st = -1;
            for (int i = 0; i < n; i++)
            {
                if (refs[i].entryId == who.entryId && refs[i].fighter != NULL)
                {
                    const soModuleEnumeration* m = fighterModules(refs[i].fighter);
                    if (m != NULL)
                    {
                        st = fighterStatus(m);
                    }
                    break;
                }
            }
            bool oppHit = (st >= 0x43 && st <= 0x4B);
            u16 frameIdx = 0u;
            record::Input in;
            if (replaySliceAdvancePlayback(core, oppHit, frameIdx) && record::runLogRead(1, frameIdx, in))
            {
                *reinterpret_cast<float*>(reinterpret_cast<u32>(call->input) + kFighterInputStickXOff) = in.x;
                *reinterpret_cast<float*>(reinterpret_cast<u32>(call->input) + kFighterInputStickYOff) = in.y;
                *reinterpret_cast<u32*>(reinterpret_cast<u32>(call->input) + kFighterInputButtonsOff) = in.buttons;
            }
        }
#else
        (void)call;
#endif
    }

#ifdef __MWERKS__
    static void pollExternalBridge(const MatchState& match)
    {
        ReplayTakeoverCore& core = s_core;
        if (core.sourceKind != kReplaySrcExternalBridge)
        {
            return;
        }
        replay::ExternalReplayBridge* ext = activeBridge();
        if (ext == NULL)
        {
            closeActiveReplay();
            return;
        }
        core.watchFrame = ext->curFrame;
        if (ext->totalFrames != 0u)
        {
            core.totalFrames = ext->totalFrames;
        }
        if (ext->hostSeq == s_lastHostSeq)
        {
            return;
        }
        s_lastHostSeq = ext->hostSeq;
        if (ext->hostCmd == replay::kAckTakeoverReady && core.phase != kReplayOff)
        {
            ingestExternalSlice(*ext);
            FighterRef refs[kMaxFighters];
            int fighterCount = listFighters(refs, kMaxFighters);
            int tp = static_cast<int>(ext->targetPlayer);
            int lp = static_cast<int>(ext->livePort);
            int opp = findOpponentPlayer(refs, fighterCount, tp);
            ReplayOpponentMode want = static_cast<ReplayOpponentMode>(
                ext->oppMode < kReplayOppModeCount ? ext->oppMode : kReplayOppLabCpu);
            if (want == kReplayOppReplaySlice && core.slice.capturedFrames == 0u)
            {
                want = kReplayOppLabCpu;
            }
            engageTakeoverNow(tp, lp, want, fighterCount, opp);
        }
        else if (ext->hostCmd == replay::kAckRefused)
        {
            replaySetNotice(core, kReplayNoticeNoKeyframe);
            TM_LOG("replay: ext refused\n");
        }
        else if (ext->hostCmd == replay::kAckWatching && core.phase == kReplayActive)
        {
            releaseSliceStorageIfMine();
            restorePadConfigIfSaved();
            returnToWatch(ext->curFrame);
        }
        (void)match;
    }

    static void stepPauseModal(gfPadStatus* pads, const MatchState& match, int fighterCount)
    {
        ReplayTakeoverCore& core = s_core;
        if (pads == NULL)
        {
            return;
        }
        // Inject 1 frame of Start into Brawl's vanilla pause if requested by Row 8.
        if (core.modal.vanillaPauseInject != 0u)
        {
            u8 p = core.modal.ownerPort;
            if (p < iface::kPadCount && padConnectedInMatch(p, pads[p]))
            {
                u32 startBits = inMatchPad(pads[p].m_controllerType).start;
                pads[p].m_buttonsCurrentFrame.bits |= startBits;
                pads[p].m_buttonsPressedThisFrame.bits |= startBits;
            }
            core.modal.vanillaPauseInject = 0u;
            s_vanillaPauseInjectGame = true;
            return;
        }
        if (core.modal.open == 0u)
        {
            applyCloseReleaseWait(pads);
            // Check fresh Start press on any connected port to open our Takeover Pause Modal.
            if (!match.running || match.paused)
            {
                return;
            }
            for (int p = 0; p < iface::kPadCount; p++)
            {
                if (!padConnectedInMatch(p, pads[p]))
                {
                    s_startPrevMask &= ~(1u << p);
                    continue;
                }
                u32 startBits = inMatchPad(pads[p].m_controllerType).start;
                bool down = (pads[p].m_buttonsCurrentFrame.bits & startBits) != 0u;
                bool wasDown = (s_startPrevMask & (1u << p)) != 0u;
                if (down) s_startPrevMask |= (1u << p);
                else s_startPrevMask &= ~(1u << p);
                if (down && !wasDown && (pads[p].m_buttonsCurrentFrame.bits & kReplayChordHold) == 0u)
                {
                    // Consume Start on both System and Game pad passes so Brawl's
                    // vanilla replay pause/exit does not steal focus.
                    s_modalPrevBtns = pads[p].m_buttonsCurrentFrame.bits;
                    clearPadBits(pads[p], startBits);
                    s_closeReleaseMask[p] |= startBits;
                    core.modal.open = 1u;
                    core.modal.ownerPort = static_cast<u8>(p);
                    core.modal.cursor = 0u;
                    s_modalHoldDir = 0;
                    s_modalHoldFrames = 0u;
                    s_modalPrevHDir = 0;
                    setModalFreeze(true);
                    playMenuSound(kSoundOpen);
                    TM_LOG("replay: modal opened (port %d)\n", p + 1);
                    return;
                }
            }
            return;
        }

        // Modal is open: freeze simulation & camera and consume all owner inputs cleanly.
        setModalFreeze(true);
        u32 preBtns[iface::kPadCount];
        s_startPrevMask = 0u;
        for (int p = 0; p < iface::kPadCount; p++)
        {
            if (padConnectedInMatch(p, pads[p]))
            {
                preBtns[p] = pads[p].m_buttonsCurrentFrame.bits;
                if ((preBtns[p] & inMatchPad(pads[p].m_controllerType).start) != 0u)
                {
                    s_startPrevMask |= (1u << p);
                }
            }
            else
            {
                preBtns[p] = 0u;
            }
        }
        u8 op = core.modal.ownerPort;
        if (op >= iface::kPadCount || !padConnectedInMatch(op, pads[op]))
        {
            core.modal.open = 0u;
            latchModalCloseRelease(preBtns, pads);
            setModalFreeze(false);
            return;
        }
        u32 startBits = inMatchPad(pads[op].m_controllerType).start;
        u32 cur = preBtns[op];
        u32 pressed = cur & ~s_modalPrevBtns;
        s_modalPrevBtns = cur;

        s8 stickX = pads[op].m_stickX;
        s8 stickY = pads[op].m_stickY;
        s8 vDir = 0;
        if ((cur & kPadDUp) != 0u || stickY > 56) vDir = -1;
        else if ((cur & kPadDDown) != 0u || stickY < -56) vDir = 1;
        bool stepUp = false;
        bool stepDown = false;
        if (vDir == 0)
        {
            s_modalHoldDir = 0;
            s_modalHoldFrames = 0u;
        }
        else if (vDir != s_modalHoldDir)
        {
            s_modalHoldDir = vDir;
            s_modalHoldFrames = 0u;
            stepUp = (vDir < 0);
            stepDown = (vDir > 0);
        }
        else
        {
            s_modalHoldFrames++;
            if (s_modalHoldFrames >= kModalRepeatStart
                && ((s_modalHoldFrames - kModalRepeatStart) % kModalRepeatEvery) == 0u)
            {
                stepUp = (vDir < 0);
                stepDown = (vDir > 0);
            }
        }
        s8 hDir = 0;
        if (stickX < -64) hDir = -1;
        else if (stickX > 64) hDir = 1;
        bool stepLeft = (pressed & kPadDLeft) != 0u || (hDir < 0 && s_modalPrevHDir >= 0);
        bool stepRight = (pressed & kPadDRight) != 0u || (hDir > 0 && s_modalPrevHDir <= 0);
        s_modalPrevHDir = hDir;
        bool btnA = (pressed & kPadA) != 0u;
        bool btnB = (pressed & (kPadB | startBits)) != 0u;

        // Swallow controller inputs while modal is open so game never sees them.
        swallowAllPads(pads);

        if (stepUp || stepDown || stepLeft || stepRight)
        {
            playMenuSound(kSoundMove);
        }
        ReplayModalCmd cmd = replayModalStep(core, stepUp, stepDown, stepLeft, stepRight, btnA, btnB, fighterCount);
        if (cmd == kReplayModalCmdClose)
        {
            latchModalCloseRelease(preBtns, pads);
            setModalFreeze(false);
            playMenuSound(kSoundBack);
        }
        else if (cmd == kReplayModalCmdTakeoverP1 || cmd == kReplayModalCmdTakeoverP2)
        {
            latchModalCloseRelease(preBtns, pads);
            setModalFreeze(false);
            playMenuSound(kSoundConfirm);
            int target = (cmd == kReplayModalCmdTakeoverP1) ? 0 : 1;
            replayTriggerTakeover(target, static_cast<int>(op),
                                  static_cast<ReplayOpponentMode>(core.opponentMode), match);
        }
        else if (cmd == kReplayModalCmdOpponentChanged)
        {
            syncAiFlagsForMode(core.targetPlayer, static_cast<ReplayOpponentMode>(core.opponentMode));
            playMenuSound(kSoundConfirm);
        }
        else if (cmd == kReplayModalCmdSpeedChanged)
        {
            replay::ExternalReplayBridge* ext = activeBridge();
            if (ext != NULL)
            {
                ext->fastForwardMult = core.fastForwardMult;
                ext->guestCmd = static_cast<u8>(replay::kCmdSetSpeed);
                ext->guestSeq++;
            }
            playMenuSound(kSoundConfirm);
        }
        else if (cmd == kReplayModalCmdBookmark)
        {
            latchModalCloseRelease(preBtns, pads);
            setModalFreeze(false);
            u32 f = (core.sourceKind == kReplaySrcExternalBridge)
                        ? core.watchFrame
                        : *reinterpret_cast<const u32*>(addrs::dol::kGameFrameCounter);
            replayRecordMarker(core.markers, f, kReplayMarkBookmark, core.targetPlayer);
            replaySetNotice(core, kReplayNoticeBookmarked);
            playMenuSound(kSoundConfirm);
        }
        else if (cmd == kReplayModalCmdReturnWatch)
        {
            latchModalCloseRelease(preBtns, pads);
            setModalFreeze(false);
            playMenuSound(kSoundConfirm);
            tryReturnToWatch();
        }
        else if (cmd == kReplayModalCmdExportMoment)
        {
            latchModalCloseRelease(preBtns, pads);
            setModalFreeze(false);
            playMenuSound(kSoundConfirm);
            replayExportMoment();
        }
        else if (cmd == kReplayModalCmdVanillaPause)
        {
            latchModalCloseRelease(preBtns, pads);
            setModalFreeze(false);
            core.modal.vanillaPauseInject = 1u;
            playMenuSound(kSoundConfirm);
        }
    }
#endif

    void replayStepPads(u32 phase, gfPadStatus* pads, const MatchState& match)
    {
        ReplayTakeoverCore& core = s_core;
        if (core.phase == kReplayOff)
        {
            return;
        }
        if (phase == iface::kPadsGame)
        {
#ifdef __MWERKS__
            if (pads != NULL)
            {
                if (s_vanillaPauseInjectGame)
                {
                    u8 p = core.modal.ownerPort;
                    if (p < iface::kPadCount && padConnectedInMatch(p, pads[p]))
                    {
                        u32 startBits = inMatchPad(pads[p].m_controllerType).start;
                        pads[p].m_buttonsCurrentFrame.bits |= startBits;
                        pads[p].m_buttonsPressedThisFrame.bits |= startBits;
                    }
                    s_vanillaPauseInjectGame = false;
                }
                else if (core.modal.open != 0u)
                {
                    setModalFreeze(true);
                    swallowAllPads(pads);
                }
                else
                {
                    applyCloseReleaseWait(pads);
                }
            }
#endif
            return;
        }
        if (phase != iface::kPadsSystem)
        {
            return;
        }
#ifdef __MWERKS__
        pollExternalBridge(match);
        FighterRef refs[kMaxFighters];
        int fighterCount = listFighters(refs, kMaxFighters);

        // Handle Start Takeover Pause Modal first.
        stepPauseModal(pads, match, fighterCount);
        if (core.modal.open != 0u)
        {
            return;
        }

        u32 nowTick = OSGetTick();
        if (s_lastPassTick != 0u && s_ffBurstRan && s_lastFfSteps > 1u)
        {
            u32 deltaUs = static_cast<u32>((nowTick - s_lastPassTick) / 61u);
            if (deltaUs > 17500u && deltaUs < 100000u)
            {
                u32 perStep = deltaUs / s_lastFfSteps;
                s_avgSimUs = (s_avgSimUs * 3u + perStep) >> 2;
            }
            else if (deltaUs <= 17500u && s_avgSimUs > 2500u)
            {
                s_avgSimUs = (s_avgSimUs * 3u + 2500u) >> 2;
            }
        }
        s_lastPassTick = nowTick;

        // Pre-Roll Phase 1: silent burst forward from keyframe to (target - preroll).
        if (core.phase == kReplayPrerollBurst)
        {
            bool stillPlaying = (*reinterpret_cast<const u32*>(addrs::pplus::kReplayModeAddr) == 1u);
            if (stillPlaying && match.running && !match.paused && core.prerollBurstRemaining > 0u)
            {
                u32 burstN = core.prerollBurstRemaining < 30u ? core.prerollBurstRemaining : 30u;
                core.prerollBurstRemaining = static_cast<u16>(core.prerollBurstRemaining - burstN);
                forgetPadFrames();
                setStepBudget(burstN);
                return;
            }
            forgetPadFrames();
            core.phase = static_cast<u8>(kReplayPrerollCountdown);
            return;
        }

        // Pre-Roll Phase 2: live 1x visual countdown before takeover engages.
        if (core.phase == kReplayPrerollCountdown)
        {
            bool stillPlaying = (*reinterpret_cast<const u32*>(addrs::pplus::kReplayModeAddr) == 1u);
            if (!stillPlaying)
            {
                returnToWatch(core.watchFrame);
                return;
            }
            if (!match.running || match.paused)
            {
                return;
            }
            if (replayStepPrerollCountdown(core))
            {
                int opp = findOpponentPlayer(refs, fighterCount, static_cast<int>(core.prerollTargetPlayer));
                engageTakeoverNow(static_cast<int>(core.prerollTargetPlayer),
                                  static_cast<int>(core.prerollLivePort),
                                  static_cast<ReplayOpponentMode>(core.prerollOppMode),
                                  fighterCount, opp);
            }
            return;
        }

        if (core.phase == kReplayCaptureSlice)
        {
            bool stillPlaying = (*reinterpret_cast<const u32*>(addrs::pplus::kReplayModeAddr) == 1u);
            if (!stillPlaying)
            {
                finishMethodB2SliceCapture(fighterCount);
                return;
            }
            if (!match.running || match.paused)
            {
                return;
            }
            if (core.slice.capturing != 0u)
            {
                u32 rem = static_cast<u32>(core.slice.maxFrames - core.slice.capturedFrames);
                u32 burstN = rem < 30u ? rem : 30u;
                forgetPadFrames();
                setStepBudget(burstN);
                return;
            }
            finishMethodB2SliceCapture(fighterCount);
            return;
        }

        if (core.phase == kReplayWatching && match.running && !match.paused && !savestate::loadingFiles())
        {
            u32 curFrame = *reinterpret_cast<const u32*>(addrs::dol::kGameFrameCounter);
            if (core.sourceKind != kReplaySrcExternalBridge)
            {
                core.watchFrame = curFrame;
            }
            if (core.sourceKind == kReplaySrcSqReplay && fighterCount == 2
                && replayShouldCaptureKeyframe(core.keyframes, curFrame, kReplayKeyframeInterval))
            {
                u8 idx = core.keyframes.writeIdx % kReplayKeyframeCount;
                u8 slot = core.keyframes.entries[idx].savestateSlot;
                void* ipSwitch = *reinterpret_cast<void* const*>(addrs::dol::kIpSwitchPtr);
                if (s_watchCursor != NULL && replayHeapEndAddr() != 0u && isRam(ipSwitch)
                    && savestate::captureDirect(slot) && captureReplayCursor(s_watchCursor[idx], curFrame))
                {
                    replayRecordKeyframe(core.keyframes, curFrame);
                    s_lastWatchCursorIdx = static_cast<int>(idx);
                }
                else
                {
                    core.keyframes.lastCaptureFrame = curFrame;
                }
            }
            bool stillPlaying = (*reinterpret_cast<const u32*>(addrs::pplus::kReplayModeAddr) == 1u);
            bool ruleRunning = true;
            gfScene* sc = currentScene();
            if (sceneIs(sc, "scMelee"))
            {
                const u8* rule = reinterpret_cast<const u8*>(wordAt(sc, kSceneRuleOff));
                if (isRamWord(rule, 0x40u))
                {
                    ruleRunning = (rule[0x40u] == 1u);
                }
            }
            if (core.sourceKind == kReplaySrcSqReplay
                && replayShouldClampFastForward(core.fastForwardMult, stillPlaying, ruleRunning, curFrame,
                                                core.totalFrames))
            {
                // Drop back to 1x once playback ends, match-end triggers, or within 1s of known end.
                core.fastForwardMult = 1u;
            }
            if (core.sourceKind == kReplaySrcSqReplay && core.fastForwardMult > 1u && stillPlaying && ruleRunning)
            {
                u32 steps = replayComputeFastForwardSteps(core.fastForwardMult, s_avgSimUs);
                forgetPadFrames();
                setStepBudget(steps);
                s_lastFfSteps = steps;
                s_ffBurstRan = true;
            }
            else if (s_ffBurstRan)
            {
                forgetPadFrames();
                s_lastFfSteps = 1u;
                s_avgSimUs = 2500u;
                s_ffBurstRan = false;
            }
        }
#endif
        if (core.phase == kReplayActive)
        {
#ifdef __MWERKS__
            suppressReplayMatchEnd();
#endif
            if (core.pendingSave != 0u && match.running && !match.paused && !savestate::loadingFiles())
            {
                core.pendingSave = 0u;
                savestate::requestSave();
            }
        }
        if (pads == NULL)
        {
            return;
        }
#ifdef __MWERKS__
        u32 btns[kReplayMaxPorts];
        bool conn[kReplayMaxPorts];
        for (int p = 0; p < kReplayMaxPorts; p++)
        {
            conn[p] = (p < iface::kPadCount) && padConnectedInMatch(p, pads[p]);
            btns[p] = conn[p] ? pads[p].m_buttonsCurrentFrame.bits : 0u;
        }
        int target = 0;
        int port = 0;
        ReplayAction act = replayPollChords(core, btns, conn, fighterCount, target, port);
        if (act == kReplayActTakeover)
        {
            replayTriggerTakeover(target, port, static_cast<ReplayOpponentMode>(core.opponentMode), match);
        }
        else if (act == kReplayActBookmark)
        {
            u32 f = (core.sourceKind == kReplaySrcExternalBridge)
                        ? core.watchFrame
                        : *reinterpret_cast<const u32*>(addrs::dol::kGameFrameCounter);
            replayRecordMarker(core.markers, f, kReplayMarkBookmark, 0u);
            replaySetNotice(core, kReplayNoticeBookmarked);
            playMenuSound(kSoundConfirm);
        }
        else if (act == kReplayActCycleSpeed)
        {
            core.fastForwardMult = replayCycleFastForward(core.fastForwardMult);
            replay::ExternalReplayBridge* ext = activeBridge();
            if (ext != NULL)
            {
                ext->fastForwardMult = core.fastForwardMult;
                ext->guestCmd = static_cast<u8>(replay::kCmdSetSpeed);
                ext->guestSeq++;
            }
            TM_LOG("replay: visual fast-forward %ux\n", static_cast<unsigned>(core.fastForwardMult));
        }
        else if (act == kReplayActCycleOppMode)
        {
            ReplayOpponentMode nm = replayCoreCycleOpponentMode(core, core.slice.capturedFrames > 0u);
            syncAiFlagsForMode(core.targetPlayer, nm);
            TM_LOG("replay: opponent mode -> %u\n", static_cast<unsigned>(nm));
        }
        else if (act == kReplayActReturnToWatch)
        {
            tryReturnToWatch();
        }
#endif
    }
}
}
