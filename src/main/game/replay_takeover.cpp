#include "main/game/replay_takeover.h"

#ifdef __MWERKS__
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
#include "main/game/pad_inmatch.h"
#include "main/record/slots.h"
#include "main/savestate/savestate.h"
#include "main/savestate/snapshot.h"
#include "shared/game/heap.h"
#include "shared/game/mem.h"
#include "shared/game/pad_bits.h"
#include "shared/game/scene.h"
#include "shared/log.h"
#include "shared/pplus_addrs.h"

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
        kFighterInputButtonsOff = 0x0Cu
    };

    static ReplayTakeoverCore s_core;
#ifdef __MWERKS__
    static ReplayCursorSnapshot* s_watchCursor = NULL;
    static bool s_padCfgSaved = false;
    static u8 s_savedPlayerToPort[kReplayMaxPlayers];
    static s32 s_savedPortToPlayer[kReplayMaxPorts];
    static u32 s_lastPassTick = 0u;
    static u32 s_avgSimUs = 2500u;
    static u32 s_lastFfSteps = 1u;
    static bool s_ffBurstRan = false;
    static bool s_sliceStorageMine = false;
    static int s_lastWatchCursorIdx = -1;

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
        memcpy(reinterpret_cast<void*>(addrs::pplus::kReplayModeAddr), snap.keyRecorder, kReplayKeyRecBytes);
        memcpy(reinterpret_cast<u8*>(ipSwitch) + kIpSwitchTailOff, snap.ipSwitchTail, kReplayIpSwitchTailBytes);
        memcpy(reinterpret_cast<void*>(replayEnd - kReplayScratchTailBytes), snap.replayScratch,
               kReplayScratchTailBytes);
        return true;
    }

    static void forgetPadFrames()
    {
        gfPadSystem* pads = g_gfPadSystem;
        if (isRam(pads))
        {
            *reinterpret_cast<s32*>(reinterpret_cast<u32>(pads) + kPadSysFramesOff) = 0;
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

    void replayAttach(bool inSqReplay)
    {
#ifdef __MWERKS__
        s_padCfgSaved = false;
        s_lastPassTick = 0u;
        s_avgSimUs = 2500u;
        s_ffBurstRan = false;
        s_sliceStorageMine = false;
        s_lastWatchCursorIdx = -1;
        extra::freeNetPtr(s_watchCursor);
        if (inSqReplay)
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
        replayCoreReset(s_core, inSqReplay);
        if (inSqReplay)
        {
            TM_LOG("replay: passive watch attached (sqReplay Stage 2/3)\n");
        }
    }

    void replayDetach()
    {
#ifdef __MWERKS__
        restorePadConfigIfSaved();
        releaseSliceStorageIfMine();
        extra::freeNetPtr(s_watchCursor);
#endif
        if (s_core.phase != kReplayOff)
        {
            TM_LOG("replay: detached (phase=%u)\n", static_cast<unsigned>(s_core.phase));
        }
        replayCoreReset(s_core, false);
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

    bool replayIsLabCpu(int playerNo)
    {
        return replayRoleForPlayer(s_core, playerNo) == kReplayRoleLabCpu;
    }

    int replayTargetPlayer()
    {
        return s_core.phase == kReplayActive ? static_cast<int>(s_core.targetPlayer) : -1;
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

    static bool applyWiiHandover(int targetPlayer, int livePort, ReplayOpponentMode oppMode)
    {
        // 1. Disengage ipKeyRecorder and all 5 Replays.asm hooks via ipSwitch::stopPlay().
        void* ipSwitch = *reinterpret_cast<void* const*>(addrs::dol::kIpSwitchPtr);
        if (!isRam(ipSwitch))
        {
            return false;
        }
        typedef u32 (*StopPlayFn)(void*);
        reinterpret_cast<StopPlayFn>(addrs::dol::kIpSwitchStopPlay)(ipSwitch);
        reinterpret_cast<u8*>(ipSwitch)[kIpSwitchFlagsOff] &= static_cast<u8>(~kIpSwitchReplayMask);

        // 2. Rebind ipPadConfig player->port (+0xB5..+0xB8) and reverse port->player (+0x18C..+0x1A8).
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

        // 3. Rebind each fighter's 32-bit aiInput+0x08 (m_contNo), +0x28 (m_humanPadFlag),
        //    and g_aiMgr+0x84+slot.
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

        // 4. Suppress stock/time match-end and disarm PauseDelayRequest replay bit.
        suppressReplayMatchEnd();
        return true;
    }

    static bool startMethodB2SliceCapture(int targetPlayer, int livePort, int opponentPlayer)
    {
        ReplayTakeoverCore& core = s_core;
        // Allocate recording storage BEFORE capturing kSlotRecording so
        // s_own[0] matches between captureDirect() and restoreDirect().
        bool hadStorage = record::storageReady();
        if (!hadStorage && !record::storageAllocate(true))
        {
            return false;
        }
        s_sliceStorageMine = !hadStorage;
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
        if (applyWiiHandover(core.targetPlayer, core.livePort, mode))
        {
            u32 frame = *reinterpret_cast<const u32*>(addrs::dol::kGameFrameCounter);
            replayCoreActivate(core, core.targetPlayer, core.livePort, mode, frame, fighterCount);
            if (captured > 0u)
            {
                replaySliceStartPlayback(core);
            }
            TM_LOG("replay: Method B2 handover complete (%u opponent frames -> %s)\n",
                   static_cast<unsigned>(captured), captured > 0u ? "Replay Slice" : "Lab CPU");
        }
        else
        {
            replayCoreReturnToWatch(core, core.watchFrame);
        }
    }

    static bool tryReturnToWatch()
    {
        if (s_watchCursor == NULL || s_lastWatchCursorIdx < 0 || s_lastWatchCursorIdx >= kReplayKeyframeCount)
        {
            return false;
        }
        ReplayTakeoverCore& core = s_core;
        const ReplayKeyframeEntry& kf = core.keyframes.entries[s_lastWatchCursorIdx];
        const ReplayCursorSnapshot& cur = s_watchCursor[s_lastWatchCursorIdx];
        u32 replayEnd = replayHeapEndAddr();
        void* ipSwitch = *reinterpret_cast<void* const*>(addrs::dol::kIpSwitchPtr);
        if (kf.valid == 0u || cur.valid == 0u || !isRam(ipSwitch) || !replayCursorValidate(cur, replayEnd))
        {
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
        replayCoreReturnToWatch(core, kf.frame);
        TM_LOG("replay: returned to passive watch at frame %u (slot %u)\n", kf.frame,
               static_cast<unsigned>(kf.savestateSlot));
        return true;
    }
#endif

    bool replayTriggerTakeover(int targetPlayer, int livePort, ReplayOpponentMode oppMode, const MatchState& match)
    {
        ReplayTakeoverCore& core = s_core;
        FighterRef refs[kMaxFighters];
        int fighterCount = listFighters(refs, kMaxFighters);
        if (!replayCanTakeover(core, match.running, match.paused, savestate::loadingFiles(), fighterCount,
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
        if (oppMode == kReplayOppReplaySlice && fighterCount == 2 && opponentPlayer >= 0
            && startMethodB2SliceCapture(targetPlayer, livePort, opponentPlayer))
        {
            return true;
        }
        if (oppMode == kReplayOppReplaySlice)
        {
            oppMode = kReplayOppLabCpu;
        }
        if (!applyWiiHandover(targetPlayer, livePort, oppMode))
        {
            return false;
        }
        u32 frame = *reinterpret_cast<const u32*>(addrs::dol::kGameFrameCounter);
#else
        u32 frame = 0;
#endif
        if (!replayCoreActivate(core, targetPlayer, livePort, oppMode, frame, fighterCount))
        {
            return false;
        }
        TM_LOG("replay: takeover active (P%d <- port %d, opp=%u, fighters=%d, frame=%u)\n", targetPlayer + 1,
               livePort + 1, static_cast<unsigned>(oppMode), fighterCount, frame);
        return true;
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
            bool oppHit = (st >= 0x43 && st <= 0x4B); // Brawl Damage* / hitstun statuses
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

    void replayStepPads(u32 phase, gfPadStatus* pads, const MatchState& match)
    {
        ReplayTakeoverCore& core = s_core;
        if (core.phase == kReplayOff || phase != iface::kPadsSystem)
        {
            return;
        }
#ifdef __MWERKS__
        u32 nowTick = OSGetTick();
        if (s_lastPassTick != 0u && s_ffBurstRan && s_lastFfSteps > 1u)
        {
            // Only raise per-step estimate when a multi-step fast-forward pass
            // actually overran one 60 Hz VSync period (~16,667 us); never treat
            // idle VSync wait at 1x as active simulation CPU time.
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

        if (core.phase == kReplayCaptureSlice)
        {
            bool stillPlaying = (*reinterpret_cast<const u32*>(addrs::pplus::kReplayModeAddr) == 1u);
            if (core.slice.capturing != 0u && stillPlaying && match.running && !match.paused)
            {
                u32 rem = static_cast<u32>(core.slice.maxFrames - core.slice.capturedFrames);
                u32 burstN = rem < 30u ? rem : 30u;
                forgetPadFrames();
                setStepBudget(burstN);
                return;
            }
            FighterRef refs[kMaxFighters];
            finishMethodB2SliceCapture(listFighters(refs, kMaxFighters));
            return;
        }

        if (core.phase == kReplayWatching && match.running && !match.paused && !savestate::loadingFiles())
        {
            u32 curFrame = *reinterpret_cast<const u32*>(addrs::dol::kGameFrameCounter);
            core.watchFrame = curFrame;
            FighterRef kfRefs[kMaxFighters];
            int kfCount = listFighters(kfRefs, kMaxFighters);
            if (kfCount == 2 && replayShouldCaptureKeyframe(core.keyframes, curFrame, kReplayKeyframeInterval))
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
                    // Never retry a failed keyframe capture every frame at 60 Hz.
                    core.keyframes.lastCaptureFrame = curFrame;
                }
            }
            if (core.fastForwardMult > 1u)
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
        FighterRef refs[kMaxFighters];
        int fighterCount = listFighters(refs, kMaxFighters);
        int target = 0;
        int port = 0;
        ReplayAction act = replayPollChords(core, btns, conn, fighterCount, target, port);
        if (act == kReplayActTakeover)
        {
            replayTriggerTakeover(target, port, kReplayOppLabCpu, match);
        }
        else if (act == kReplayActCycleSpeed)
        {
            core.fastForwardMult = replayCycleFastForward(core.fastForwardMult);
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
