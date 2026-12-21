#include "main/game/replay_takeover.h"

#ifdef __MWERKS__
#include <GX/GXTypes.h>
#include <OS/OSCache.h>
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
#include <gm/gm_global.h>
#include <so/color/so_color_blend_module_impl.h>
#include <so/so_module_accesser.h>
#include <sr/sr_common.h>
#endif

#include "extra/brep_orphan.h"
#include "extra/brep_player.h"
#include "extra/net_alloc.h"
#include "extra/replay_menu.h"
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
#include "main/settings.h"
#include "main/storage/recording_file.h"
#include "shared/brep_core.h"
#include "shared/game/heap.h"
#include "shared/game/code_probe.h"
#include "shared/game/mem.h"
#include "shared/game/menu_sound.h"
#include "shared/game/name_tags.h"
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
        kPadCfgLayoutsBytes = 0xB4u,   // GC 4 x 0x0C + Wii 4 x 0x21 controller layouts
        kAiInputContNoOff = 0x08u,     // 32-bit s32 IpHuman::m_contNo (0x10..0x13 in replays)
        kAiInputHumanFlagOff = 0x28u,  // bool IpHuman::m_rumbleEnabled (doldecomp/brawl ip_human.h)
        kAiMgrFlagsOff = 0x84u,
        kSceneRuleOff = 0x54u,
        kSceneInfoOff = 0x68u,
        kRuleHasTimeLimitOff = 0xD0u,
        kRuleCheckStockEndOff = 0xD1u,
        kRuleEndCheckOff = 0xD5u,
        kInfoReplayFlagOff = 0xC0u,
        kInfoEnabledOff = 0x11Bu, // bit 0x80 running, bit 0x20 quit/No-Contest requested (scMelee 0x806D41D4)
        kAppStepBudgetOff = 0xFCu,
        kPadSysFramesOff = 0x30u,
        kFighterInputStickXOff = 0x10u,
        kFighterInputStickYOff = 0x14u,
        kFighterInputButtonsOff = 0x0Cu,
        kWorkInstanceOff = 0x20u,
        kWorkIntsOff = 0x0Cu,
        kWorkIntCountOff = 0x10u,
        kWorkFloatsOff = 0x14u,
        kWorkFloatCountOff = 0x18u,
        kPpCStickX = 34u,
        kPpPress = 77u,
        kSndSeVolOff = 0x70Cu,
        kModalRepeatStart = 18u,
        kModalRepeatEvery = 5u,
        // Buttons owned by Watch ergonomics (stripped from P+ Replays.asm during Watch).
        kWatchStripMask = kPadA | kPadB | kPadX | kPadY | kPadZ | kPadR | kPadDUp | kPadDDown | kPadDRight
    };

    struct ReplaySliceExpect {
        float x;
        float y;
        s16 status;
        u8 valid;
        u8 pad;
    };

    struct ReplayNet {
        ReplayTakeoverCore core;
#ifdef __MWERKS__
        ReplaySliceExpect sliceExpect[kReplayMaxSliceFrames];
        ReplayCursorSnapshot* watchCursor;
        replay::SliceFrame* extSliceBuf;
        Fighter* flashFighter;
        int flashEntryId;
        float savedSeVol;
        bool sfxMuted;
        u8 seVolRestoreFrames;
        bool padCfgSaved;
        u8 savedPlayerToPort[kReplayMaxPlayers];
        s32 savedPortToPlayer[kReplayMaxPorts];
        bool layoutsSaved;
        u8 savedLayouts[kPadCfgLayoutsBytes];
        u32 lastPassTick;
        u32 avgSimUs;
        u32 lastFfSteps;
        u16 captureTicks;
        bool ffBurstRan;
        bool sliceStorageMine;
        int lastWatchCursorIdx;
        u32 lastHostSeq;
        u32 startPrevMask;
        u32 closeReleaseMask[iface::kPadCount];
        bool vanillaPauseInjectGame;
        bool menuActionCloseHandled;
        bool swallowGameOnce;
        u8 swallowFighterMask;
        u32 brepKfFileOff[kReplayKeyframeCount];
        u32 brepKfReplayIdx[kReplayKeyframeCount];
        u8 exitVaultPhase;
        u8 exitVaultTimer;
        u8 exitVaultPort;
        u32 exitVaultCurBits;
        u32 exitVaultPressBits;
        u8 pendingTakeoverTicks;
        u8 pendingTakeoverTarget;
        u8 pendingTakeoverPort;
        u16 seekBurstRemaining;
        bool seekBurstSync;
        bool desyncWasOpen;
        u8 viewerControllerType;
        u8 quickExitPrevMask;
        bool quickExitReady;
        u32 desyncPrevBtns;
        u32 brepMultiStartIdx;
        u16 multiCursor;
        u8 connectedPortsMask;
        bool brepMultiValid;
        bool suppressReapplyOnLoad;
#endif
    };

#ifdef __MWERKS__
    static ReplayNet* s_net = NULL;
    static const ReplayTakeoverCore kEmptyCore = {};
#else
    static ReplayNet s_hostNet;
    static ReplayNet* s_net = &s_hostNet;
#endif

    static inline ReplayTakeoverCore* liveCore()
    {
        return s_net != NULL ? &s_net->core : NULL;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void resetCore(bool inSession, ReplaySourceKind src)
    {
        if (s_net != NULL)
        {
#ifdef __MWERKS__
            s_net->brepMultiValid = false;
#endif
            replayCoreReset(s_net->core, inSession, src);
        }
    }

    static void returnToWatch(u32 frame)
    {
        if (s_net != NULL)
        {
#ifdef __MWERKS__
            s_net->seekBurstRemaining = 0u;
            s_net->seekBurstSync = false;
            s_net->brepMultiValid = false;
#endif
            replayCoreReturnToWatch(s_net->core, frame);
        }
    }

#ifdef __MWERKS__
    static u32 curReplayFrame(const ReplayTakeoverCore& core)
    {
        if (core.sourceKind == kReplaySrcExternalBridge)
        {
            return core.watchFrame;
        }
        return (core.sourceKind == kReplaySrcSdBrep)
                   ? extra::brepPlayerCurFrame()
                   : *reinterpret_cast<const u32*>(addrs::dol::kGameFrameCounter);
    }

    static void armSeekBurst(u32 curFrame, u32 targetFrame)
    {
        u32 delta = targetFrame - curFrame;
        s_net->seekBurstRemaining = static_cast<u16>(delta < 1200u ? delta : 1200u);
        s_net->seekBurstSync = true;
    }

    static void* replaySndSystem(float& outSeVol)
    {
        void* snd = *reinterpret_cast<void* const*>(addrs::dol::kSndSystemPtr);
        if (!isRam(snd) || !isRamSpan(reinterpret_cast<u32>(snd) + kSndSeVolOff, 4u))
        {
            return NULL;
        }
        outSeVol = *reinterpret_cast<const float*>(reinterpret_cast<u32>(snd) + kSndSeVolOff);
        return snd;
    }

    static void setReplaySfxMuted(bool mute)
    {
        if (s_net == NULL || s_net->sfxMuted == mute)
        {
            return;
        }
        float cur = 0.0f;
        void* snd = replaySndSystem(cur);
        if (snd == NULL)
        {
            return;
        }
        typedef void (*SetSeVolFn)(void*, bool, float);
        SetSeVolFn setSeVol = reinterpret_cast<SetSeVolFn>(addrs::dol::kSndSetSeVol);
        if (mute)
        {
            if (cur > 0.0f || s_net->savedSeVol <= 0.0f)
            {
                s_net->savedSeVol = cur;
            }
            setSeVol(snd, true, 0.0f);
            s_net->sfxMuted = true;
            s_net->seVolRestoreFrames = 0u;
        }
        else
        {
            setSeVol(snd, true, s_net->savedSeVol);
            s_net->sfxMuted = false;
            if (s_net->savedSeVol > 0.0f)
            {
                // Outlast Wii HOME Menu's ~10f SE fade-in if HBM opened during a muted seek.
                s_net->seVolRestoreFrames = 30u;
            }
        }
    }

    static void tickReplaySfxRestore()
    {
        if (s_net == NULL || s_net->sfxMuted || s_net->seVolRestoreFrames == 0u || s_net->savedSeVol <= 0.0f)
        {
            return;
        }
        s_net->seVolRestoreFrames--;
        float cur = 0.0f;
        void* snd = replaySndSystem(cur);
        if (snd != NULL && cur + 0.001f < s_net->savedSeVol)
        {
            typedef void (*SetSeVolFn)(void*, bool, float);
            reinterpret_cast<SetSeVolFn>(addrs::dol::kSndSetSeVol)(snd, true, s_net->savedSeVol);
        }
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static void clearTakeoverBodyFlash()
    {
        if (s_net == NULL || s_net->flashFighter == NULL)
        {
            return;
        }
        FighterRef refs[kMaxFighters];
        int n = listFighters(refs, kMaxFighters);
        for (int i = 0; i < n; i++)
        {
            if (refs[i].entryId == s_net->flashEntryId && refs[i].fighter == s_net->flashFighter)
            {
                const soModuleEnumeration* m = fighterModules(refs[i].fighter);
                if (m != NULL && isRam(m->m_colorBlendModule))
                {
                    static const GXColor kClear = {0, 0, 0, 0};
                    m->m_colorBlendModule->setSubColor(kClear, 0);
                }
                break;
            }
        }
        s_net->flashFighter = NULL;
        s_net->flashEntryId = -1;
    }

    static void updateTakeoverBodyFlash()
    {
        if (s_net == NULL)
        {
            return;
        }
        ReplayTakeoverCore& core = s_net->core;
        if (core.phase != kReplayActive || core.bodyFlashTimer == 0u)
        {
            clearTakeoverBodyFlash();
            return;
        }
        FighterRef refs[kMaxFighters];
        int n = listFighters(refs, kMaxFighters);
        for (int i = 0; i < n; i++)
        {
            if (refs[i].playerNo == static_cast<int>(core.targetPlayer) && refs[i].fighter != NULL)
            {
                if (s_net->flashFighter != NULL && s_net->flashFighter != refs[i].fighter)
                {
                    clearTakeoverBodyFlash();
                }
                const soModuleEnumeration* m = fighterModules(refs[i].fighter);
                if (m != NULL && isRam(m->m_colorBlendModule))
                {
                    u8 a = static_cast<u8>((static_cast<u32>(core.bodyFlashTimer) * 180u) / kReplayBodyFlashFrames);
                    GXColor gold = {0xFFu, 0xD4u, 0x38u, a};
                    m->m_colorBlendModule->setSubColor(gold, 1);
                    s_net->flashFighter = refs[i].fighter;
                    s_net->flashEntryId = refs[i].entryId;
                }
                return;
            }
        }
    }

#pragma dont_inline on
    static void setModalFreeze(bool frozen)
    {
        setFrozen(frozen);
        setGameplayPaused(frozen);
        setCameraPaused(frozen);
    }
#pragma dont_inline reset

    static u8 collectOccupiedMask(const FighterRef* refs, int n)
    {
        u8 mask = 0u;
        for (int i = 0; i < n; i++)
        {
            if (refs[i].playerNo >= 0 && refs[i].playerNo < kReplayMaxPlayers)
            {
                mask |= static_cast<u8>(1u << refs[i].playerNo);
            }
        }
        return mask;
    }

    static void refreshTeamMetadata(ReplayTakeoverCore& core)
    {
        core.isTeams = 0u;
        for (int p = 0; p < kReplayMaxPlayers; p++)
        {
            core.teamOf[p] = 0xFFu;
        }
        const gmGlobalModeMelee* mm =
            (isRam(g_GameGlobal) && isRam(g_GameGlobal->m_modeMelee)) ? g_GameGlobal->m_modeMelee : NULL;
        if (mm == NULL || !mm->m_meleeInitData.m_isTeams)
        {
            return;
        }
        core.isTeams = 1u;
        for (int p = 0; p < kReplayMaxPlayers; p++)
        {
            s8 t = mm->m_playersInitData[p].m_teamNo;
            if (t >= 0 && t < 4)
            {
                core.teamOf[p] = static_cast<u8>(t);
            }
        }
    }

    static int findOpponentPlayer(const FighterRef* refs, int n, int targetPlayer)
    {
        if (s_net != NULL)
        {
            refreshTeamMetadata(s_net->core);
            int opp = replayFindPrimaryOpponent(s_net->core, targetPlayer, collectOccupiedMask(refs, n));
            if (opp >= 0)
            {
                return opp;
            }
        }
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
        if (s_net == NULL)
        {
            return;
        }
        for (int p = 0; p < iface::kPadCount; p++)
        {
            if (s_net->closeReleaseMask[p] == 0u)
            {
                continue;
            }
            if (!padConnectedInMatch(p, pads[p]))
            {
                s_net->closeReleaseMask[p] = 0u;
                continue;
            }
            u32 still = pads[p].m_buttonsCurrentFrame.bits & s_net->closeReleaseMask[p];
            s_net->closeReleaseMask[p] = still;
            if (still != 0u)
            {
                clearPadBits(pads[p], still);
            }
        }
    }

    static void latchModalCloseRelease(const u32 preBtns[iface::kPadCount], const gfPadStatus* pads)
    {
        if (s_net == NULL)
        {
            return;
        }
        s_net->startPrevMask = 0u;
        for (int p = 0; p < iface::kPadCount; p++)
        {
            s_net->closeReleaseMask[p] = preBtns[p];
            if (pads != NULL && padConnectedInMatch(p, pads[p])
                && (preBtns[p] & inMatchPad(pads[p].m_controllerType).start) != 0u)
            {
                s_net->startPrevMask |= (1u << p);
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

    static inline void flushBridge(replay::ExternalReplayBridge* ext)
    {
        if (ext != NULL)
        {
            DCFlushRange(ext, sizeof(*ext));
        }
    }

    static replay::ExternalReplayBridge* activeBridge()
    {
        u8* blk = main::services().settings();
        if (blk == NULL)
        {
            return NULL;
        }
        replay::ExternalReplayBridge* ext = replay::bridgeIn(blk);
        // Flush/invalidate the 64-byte mailbox lines before reading so external
        // host writes (hostSeq, hostCmd, sliceCount, flags) are always visible
        // under Broadway L1D cache emulation.
        flushBridge(ext);
        return (extra::brepBridgeOfflineArmed(blk) && !extra::brepBridgeSdArmed(blk)) ? ext : NULL;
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

#pragma dont_inline on
    static u32 runStepBurst(u32 rem)
    {
        u32 burstN = rem < 30u ? rem : 30u;
        forgetPadFrames();
        setStepBudget(burstN);
        return burstN;
    }
#pragma dont_inline reset

    static void restorePadConfigIfSaved()
    {
        if (s_net == NULL || !s_net->padCfgSaved)
        {
            return;
        }
        u8* padCfg = *reinterpret_cast<u8* const*>(addrs::dol::kIpPadConfigPtr);
        if (isRam(padCfg))
        {
            memcpy(padCfg + kPadCfgPlayerPortsOff, s_net->savedPlayerToPort, sizeof(s_net->savedPlayerToPort));
            memcpy(padCfg + kPadCfgRevMapOff, s_net->savedPortToPlayer, sizeof(s_net->savedPortToPlayer));
            if (s_net->layoutsSaved)
            {
                memcpy(padCfg, s_net->savedLayouts, kPadCfgLayoutsBytes);
            }
        }
        s_net->padCfgSaved = false;
        s_net->layoutsSaved = false;
    }

    static const u8* resolveTakeoverTagRecord()
    {
        const u8* records = tags::liveRecords();
        int slot = tags::find(records, main::settings().replayControls.tag);
        return slot >= 0 ? tags::record(records, slot) : NULL;
    }

    // Applies the selected Brawl save tag's 45-byte control layout to the
    // taking-over controller (across both .brep and .bin replays), or restores
    // the replay's original layout when Takeover Controls is set to "Replay".
    static void applyTakeoverControls(u8* padCfg, int targetPlayer, int livePort, const u8* p2port,
                                      const s32* port2p)
    {
        if (s_net == NULL || !isRam(padCfg))
        {
            return;
        }
        const u8* rec = resolveTakeoverTagRecord();
        if (rec == NULL)
        {
            if (s_net->layoutsSaved)
            {
                memcpy(padCfg, s_net->savedLayouts, kPadCfgLayoutsBytes);
            }
            return;
        }
        if (!s_net->layoutsSaved)
        {
            memcpy(s_net->savedLayouts, padCfg, kPadCfgLayoutsBytes);
            s_net->layoutsSaved = true;
        }
        else
        {
            memcpy(padCfg, s_net->savedLayouts, kPadCfgLayoutsBytes);
        }
        u8 pv[brep::kPortValuesBytes];
        memset(pv, 0, sizeof(pv));
        pv[0] = 1u;
        memcpy(pv + 0x0Cu, tags::layoutOf(rec), tags::kLayoutBytes);
        u8 sanitized[brep::kPadLayoutBytes];
        brep::sanitizePortLayout(pv, reinterpret_cast<const u8*>(addrs::dol::kDefaultPadLayout), sanitized);
        typedef void (*SetPlayerPadFn)(void*, int, int, const u8*);
        reinterpret_cast<SetPlayerPadFn>(addrs::dol::kIpPadConfigSetPlayer)(padCfg, targetPlayer, livePort, sanitized);
        // setPlayer rewrites player/port maps; restore takeover's explicit mapping.
        memcpy(padCfg + kPadCfgPlayerPortsOff, p2port, kReplayMaxPlayers);
        memcpy(padCfg + kPadCfgRevMapOff, port2p, kReplayMaxPorts * sizeof(s32));
        TM_LOG("replay: takeover controls applied on port %d (rumble=%u)\n", livePort,
               tags::rumbleOf(rec) ? 1u : 0u);
    }

    static bool resolveTakeoverRumble()
    {
        const u8* rec = resolveTakeoverTagRecord();
        return rec != NULL ? tags::rumbleOf(rec) : true;
    }

    static void sendBridgeCmd(replay::ExternalReplayBridge* ext, u8 cmd)
    {
        if (ext == NULL) return;
        ext->guestCmd = cmd;
        ext->guestSeq++;
        flushBridge(ext);
    }

    static void clearSliceState(ReplayTakeoverCore& core)
    {
        core.slice.capturing = 0u;
        core.slice.active = 0u;
        core.slice.capturedFrames = 0u;
        core.slice.playCursor = 0u;
    }

    static void applyFighterInputsAndRumble(const ReplayTakeoverCore& core, bool setContNo)
    {
        ftEntryManager* entries = g_ftEntryManager;
        if (!isRam(entries))
        {
            return;
        }
        u8 primaryRumble = resolveTakeoverRumble() ? 1u : 0u;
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
            int p = refs[i].playerNo;
            bool isHum = replayIsHumanFighter(core, p) && core.humanPort[p] < kReplayMaxPorts;
            if (setContNo)
            {
                *reinterpret_cast<s32*>(aiInput + kAiInputContNoOff) = isHum ? static_cast<s32>(core.humanPort[p]) : -1;
            }
            aiInput[kAiInputHumanFlagOff] = isHum ? ((p == static_cast<int>(core.targetPlayer)) ? primaryRumble : 1u) : 0u;
        }
    }

    static void applyTakeoverRumble(const ReplayTakeoverCore& core)
    {
        applyFighterInputsAndRumble(core, false);
    }

    static void restartBrepMultiSlice(ReplayTakeoverCore& core, u8 occ)
    {
        if (s_net == NULL || core.sourceKind != kReplaySrcSdBrep || !s_net->brepMultiValid)
        {
            return;
        }
        if (extra::brepPlayerStartMultiSlice(s_net->brepMultiStartIdx, kReplayMaxSliceFrames))
        {
            s_net->multiCursor = 1u;
            core.multiSliceMask = static_cast<u8>(occ & ~core.targetMask);
        }
    }

    static void stripPadStartAndRetry(gfPadStatus& pad, bool stripRetry)
    {
        u32 cur = pad.m_buttonsCurrentFrame.bits;
        u32 ctype = static_cast<u32>(pad.m_controllerType);
        u32 chordHold = ctype == gfPadType::WIIMOTE ? kReplayChordHoldWiimote
                        : (ctype == gfPadType::NUNCHUK ? kReplayChordHoldNunchuk : kReplayChordHold);
        u32 startBits = inMatchPad(ctype).start;
        if ((cur & startBits) != 0u && (cur & chordHold) == 0u)
        {
            clearPadBits(pad, startBits);
        }
        if (stripRetry && (cur & kPadDLeft) != 0u)
        {
            bool retryStrip = ctype == gfPadType::WIIMOTE ? ((cur & kPadWiiMinus) != 0u) : ((cur & chordHold) == 0u);
            if (retryStrip)
            {
                clearPadBits(pad, kPadDLeft);
            }
        }
    }

    static void releaseSliceStorageIfMine()
    {
        if (s_net != NULL && s_net->sliceStorageMine)
        {
            record::storageFree();
            s_net->sliceStorageMine = false;
        }
    }
#endif

    void replayAttach(bool inSession)
    {
        ReplaySourceKind src = kReplaySrcSqReplay;
#ifdef __MWERKS__
        replayDetach();
        if (!inSession)
        {
            return;
        }
        s_net = extra::allocNetArray<ReplayNet>(1);
        if (s_net == NULL)
        {
            TM_LOG("replay: ReplayNet alloc failed (%u B)\n", static_cast<unsigned>(sizeof(ReplayNet)));
            return;
        }
        s_net->flashEntryId = -1;
        s_net->avgSimUs = 2500u;
        s_net->lastFfSteps = 1u;
        s_net->lastWatchCursorIdx = -1;

        if (extra::brepPlayerActive())
        {
            src = kReplaySrcSdBrep;
        }
        else
        {
            replay::ExternalReplayBridge* ext = activeBridge();
            if (ext == NULL && !code_probe::hasReplaysHook())
            {
                TM_LOG("replay: Replays.asm hook not found; native sqReplay disabled\n");
                replayDetach();
                resetCore(false, kReplaySrcSqReplay);
                return;
            }
            if (ext != NULL)
            {
                src = kReplaySrcExternalBridge;
                s_net->lastHostSeq = ext->hostSeq;
                s_net->extSliceBuf = extra::allocNetArray<replay::SliceFrame>(replay::kSliceMaxFrames);
                if (s_net->extSliceBuf != NULL)
                {
                    // Flush zero-init lines out of L1D so later eviction cannot clobber
                    // external host / DMA writes to sliceBufAddr under strict cache emulation.
                    DCFlushRange(s_net->extSliceBuf,
                                 static_cast<u32>(replay::kSliceMaxFrames * sizeof(replay::SliceFrame)));
                }
                ext->sliceBufAddr = s_net->extSliceBuf != NULL ? reinterpret_cast<u32>(s_net->extSliceBuf) : 0u;
                ext->sliceCapacity = s_net->extSliceBuf != NULL ? static_cast<u16>(replay::kSliceMaxFrames) : 0u;
                ext->guestCmd = static_cast<u8>(replay::kCmdNone);
                flushBridge(ext);
            }
            else
            {
                s_net->watchCursor = extra::allocNetArray<ReplayCursorSnapshot>(kReplayKeyframeCount);
                if (s_net->watchCursor != NULL)
                {
                    for (int i = 0; i < kReplayKeyframeCount; i++)
                    {
                        replayCursorReset(s_net->watchCursor[i]);
                    }
                }
            }
        }
#endif
        resetCore(inSession, src);
#ifdef __MWERKS__
        if (inSession && src == kReplaySrcSdBrep)
        {
            s_net->core.extSourceSubKind = static_cast<u8>(replay::kSrcSdBrep);
            s_net->core.totalFrames = extra::brepPlayerTotalFrames();
            if (extra::brepPlayerTakeoverAtLaunch() == 0u)
            {
                main::settings().controls.replayTakeover = 0u;
            }
            if (main::settings().controls.replayTakeover == 0)
            {
                s_net->core.hudHidden = 1u;
            }
            TM_LOG("replay: passive watch attached (SD .brep total=%u)\n", s_net->core.totalFrames);
        }
        else if (inSession && src == kReplaySrcExternalBridge)
        {
            replay::ExternalReplayBridge* ext = activeBridge();
            if (ext != NULL)
            {
                s_net->core.extSourceSubKind = ext->sourceKind;
                s_net->core.totalFrames = ext->totalFrames;
            }
            TM_LOG("replay: passive watch attached (TMRB external bridge src=%u total=%u)\n",
                   static_cast<unsigned>(s_net->core.extSourceSubKind), s_net->core.totalFrames);
        }
        else if (inSession)
        {
            if (main::settings().controls.replayTakeover == 0)
            {
                s_net->core.hudHidden = 1u;
            }
            TM_LOG("replay: passive watch attached (sqReplay)\n");
        }
        if (inSession)
        {
            refreshTeamMetadata(s_net->core);
        }
#endif
    }

#ifdef __MWERKS__
#pragma dont_inline on
    static void closeActiveReplay()
    {
        if (s_net == NULL)
        {
            return;
        }
        setReplaySfxMuted(false);
        clearTakeoverBodyFlash();
        if (s_net->core.modal.open != 0u || s_net->core.modal.desyncOpen != 0u || s_net->core.watchPaused != 0u)
        {
            s_net->core.modal.open = 0u;
            s_net->core.modal.desyncOpen = 0u;
            s_net->core.watchPaused = 0u;
            setModalFreeze(false);
        }
        s_net->swallowGameOnce = false;
        s_net->swallowFighterMask = 0u;
        extra::brepPlayerStopMultiSlice();
        record::liteStartState().clear();
        restorePadConfigIfSaved();
        releaseSliceStorageIfMine();
        resetCore(false, kReplaySrcNone);
    }
#pragma dont_inline reset
#endif

    void replayDetach()
    {
#ifdef __MWERKS__
        replay::ExternalReplayBridge* ext = activeBridge();
        if (ext != NULL)
        {
            ext->sliceBufAddr = 0u;
            ext->sliceCapacity = 0u;
            ext->guestCmd = static_cast<u8>(replay::kCmdNone);
            flushBridge(ext);
        }
        if (s_net == NULL)
        {
            return;
        }
        memset(s_net->closeReleaseMask, 0, sizeof(s_net->closeReleaseMask));
        s_net->startPrevMask = 0u;
        if (s_net->core.phase != kReplayOff)
        {
            TM_LOG("replay: detached (phase=%u)\n", static_cast<unsigned>(s_net->core.phase));
            // sqReplay::setNext (0x806F20AC..0x806F20D4) only transitions back to
            // scMemoryChange(13) -> scReplay on return codes 1 and 3; return codes
            // 0 and 2 (standard VS No Contest) loop infinitely in state 6.
            if (sequenceIs("sqReplay"))
            {
                gfSceneManager* sm = gfSceneManager::getInstance();
                if (isRam(sm))
                {
                    u32* ret = reinterpret_cast<u32*>(reinterpret_cast<u8*>(sm) + 0x284u);
                    if (*ret != 1u && *ret != 3u)
                    {
                        *ret = 3u;
                    }
                }
            }
        }
        closeActiveReplay();
        extra::freeNetPtr(s_net->watchCursor);
        extra::freeNetPtr(s_net->extSliceBuf);
        extra::freeNetPtr(s_net);
#else
        if (s_net != NULL && s_net->core.phase != kReplayOff)
        {
            TM_LOG("replay: detached (phase=%u)\n", static_cast<unsigned>(s_net->core.phase));
        }
        resetCore(false, kReplaySrcNone);
#endif
    }

    bool replaySession()
    {
        return s_net != NULL && s_net->core.phase != kReplayOff;
    }

    bool replayWatching()
    {
        return s_net != NULL && s_net->core.phase == kReplayWatching;
    }

    bool replayActive()
    {
        return s_net != NULL && s_net->core.phase == kReplayActive;
    }

    bool replayModalOpen()
    {
        if (s_net == NULL || s_net->core.phase == kReplayOff)
        {
            return false;
        }
        if (s_net->core.modal.open != 0u || s_net->core.modal.desyncOpen != 0u)
        {
            return true;
        }
#ifdef __MWERKS__
        return extra::replayMenuIsOpen();
#else
        return false;
#endif
    }

    bool replayIsLabCpu(int playerNo)
    {
        return s_net != NULL && replayRoleForPlayer(s_net->core, playerNo) == kReplayRoleLabCpu;
    }

    int replayTargetPlayer()
    {
        return (s_net != NULL && s_net->core.phase == kReplayActive) ? static_cast<int>(s_net->core.targetPlayer) : -1;
    }

    int replayPrimaryPlayer()
    {
        if (s_net == NULL || s_net->core.phase == kReplayOff)
        {
            return -1;
        }
        const ReplayTakeoverCore& core = s_net->core;
        return static_cast<int>(core.phase == kReplayActive ? core.targetPlayer : core.armedPlayer);
    }

    bool replayWatchPaused()
    {
        return s_net != NULL && s_net->core.phase == kReplayWatching && s_net->core.watchPaused != 0u;
    }

    u8 replayViewerControllerType()
    {
#ifdef __MWERKS__
        return s_net != NULL ? s_net->viewerControllerType : 0u;
#else
        return 0u;
#endif
    }

    const ReplayTakeoverCore& replayCoreState()
    {
#ifdef __MWERKS__
        return s_net != NULL ? s_net->core : kEmptyCore;
#else
        return s_net->core;
#endif
    }

#ifdef __MWERKS__
    static void triggerInstantRetry();
    static void syncAiFlagsForMode(const ReplayTakeoverCore& core);
#endif

    void replayOnFrame()
    {
#ifdef __MWERKS__
        if (s_net == NULL)
        {
            return;
        }
        ReplayTakeoverCore& core = s_net->core;
        if (core.phase == kReplayOff)
        {
            return;
        }
        replayTickNotice(core);
        replayTickVisualTimers(core);
        updateTakeoverBodyFlash();
        if (core.sourceKind == kReplaySrcSdBrep)
        {
            extra::brepPlayerPostStep(core);
            if (core.modal.desyncOpen != 0u)
            {
                setModalFreeze(true);
            }
        }
        u32 curFrame = curReplayFrame(core);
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
        else if (core.phase == kReplayActive && core.modal.open == 0u && !matchState().paused)
        {
            core.tryElapsedFrames++;
            if (core.sourceKind == kReplaySrcSdBrep && core.multiSliceMask != 0u)
            {
                if (!extra::brepPlayerStepMultiSlice(s_net->multiCursor))
                {
                    core.multiSliceMask = 0u;
                    core.slice.active = 0u;
                    syncAiFlagsForMode(core);
                }
                else if (s_net->multiCursor < 0xFFFFu)
                {
                    s_net->multiCursor++;
                }
            }
            if (core.tryEndMode != kReplayTryManual)
            {
                FighterRef refs[kMaxFighters];
                int n = listFighters(refs, kMaxFighters);
                if (core.sourceKind == kReplaySrcExternalBridge || replaySavestateAllowed(core, n))
                {
                    bool oppInHitstun = false;
                    for (int i = 0; i < n; i++)
                    {
                        int p = refs[i].playerNo;
                        if (!replayIsHumanFighter(core, p)
                            && !replayIsSameTeam(core, static_cast<int>(core.targetPlayer), p))
                        {
                            FighterState fs;
                            if (readState(refs[i], fs) && replayIsComboExtensionStatus(fs.status, fs.hitstun))
                            {
                                oppInHitstun = true;
                            }
                        }
                    }
                    if (replayTryEndTriggered(core.tryEndMode, core.tryElapsedFrames, oppInHitstun, core.tryWasInCombo))
                    {
                        triggerInstantRetry();
                    }
                }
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

    static void syncAiFlagsForMode(const ReplayTakeoverCore& core)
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
            ReplayRole role = replayRoleForPlayer(core, refs[i].playerNo);
            aiMgr[kAiMgrFlagsOff + ent->m_slotIndex] = (role == kReplayRoleGameAi) ? 1u : 0u;
        }
    }

    static bool applyWiiTakeoverMulti(const ReplayTakeoverCore& core, bool stopIpSwitch)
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
        replayComputePadMapMulti(core.targetMask, core.humanPort, p2port, port2p);
        u8* padCfg = *reinterpret_cast<u8* const*>(addrs::dol::kIpPadConfigPtr);
        if (isRam(padCfg))
        {
            if (!s_net->padCfgSaved)
            {
                memcpy(s_net->savedPlayerToPort, padCfg + kPadCfgPlayerPortsOff, sizeof(s_net->savedPlayerToPort));
                memcpy(s_net->savedPortToPlayer, padCfg + kPadCfgRevMapOff, sizeof(s_net->savedPortToPlayer));
                s_net->padCfgSaved = true;
            }
            memcpy(padCfg + kPadCfgPlayerPortsOff, p2port, sizeof(p2port));
            memcpy(padCfg + kPadCfgRevMapOff, port2p, sizeof(port2p));
            applyTakeoverControls(padCfg, static_cast<int>(core.targetPlayer), static_cast<int>(core.livePort),
                                  p2port, port2p);
        }

        applyFighterInputsAndRumble(core, true);
        syncAiFlagsForMode(core);
        suppressReplayMatchEnd();
        return true;
    }

    static bool replayPpVars(int entryId, float*& floats, s32*& ints)
    {
        ftEntryManager* entries = g_ftEntryManager;
        if (!isRam(entries))
        {
            return false;
        }
        ftEntry* ent = entries->getEntity(entryId);
        if (!isRam(ent) || ent->m_activeInstanceIndex < 0 || ent->m_activeInstanceIndex >= 4)
        {
            return false;
        }
        const soModuleEnumeration* m = fighterModules(ent->m_instances[ent->m_activeInstanceIndex].m_fighter);
        if (m == NULL || !isRam(m->m_workManageModule))
        {
            return false;
        }
        const void* work = reinterpret_cast<const void*>(wordAt(m->m_workManageModule, kWorkInstanceOff));
        if (!isRam(work) || wordAt(work, kWorkFloatCountOff) <= kPpCStickX + 3u
            || wordAt(work, kWorkIntCountOff) <= kPpPress)
        {
            return false;
        }
        floats = reinterpret_cast<float*>(wordAt(work, kWorkFloatsOff));
        ints = reinterpret_cast<s32*>(wordAt(work, kWorkIntsOff));
        return isRam(floats) && isRam(ints);
    }

    static void dropOlderWatchKeyframes(ReplayTakeoverCore& core)
    {
        if (s_net == NULL)
        {
            return;
        }
        for (int i = 0; i < kReplayKeyframeCount; i++)
        {
            if (i != s_net->lastWatchCursorIdx && core.keyframes.entries[i].valid != 0u)
            {
                savestate::dropDirectSlot(core.keyframes.entries[i].savestateSlot);
                core.keyframes.entries[i].valid = 0u;
                s_net->brepKfFileOff[i] = 0u;
                s_net->brepKfReplayIdx[i] = 0u;
                if (s_net->watchCursor != NULL)
                {
                    replayCursorReset(s_net->watchCursor[i]);
                }
            }
        }
    }

    static void latchTakeoverActionButtons(int livePort)
    {
        if (s_net == NULL || livePort < 0 || livePort >= iface::kPadCount)
        {
            return;
        }
        gfPadSystem* ps = g_gfPadSystem;
        if (!isRam(ps))
        {
            return;
        }
        u32 held = ps->m_systemPads[livePort].m_buttonsCurrentFrame.bits;
        s_net->closeReleaseMask[livePort] |=
            (held & (kPadA | kPadB | kPadX | kPadY | kPadZ | 0x00020000u | 0x00040000u));
    }

    static void abortPendingTakeoverTransition()
    {
        if (s_net == NULL)
        {
            return;
        }
        ReplayTakeoverCore& core = s_net->core;
        s_net->pendingTakeoverTicks = 0u;
        s_net->seekBurstRemaining = 0u;
        s_net->seekBurstSync = false;
        if (core.phase == kReplayCaptureSlice)
        {
            setReplaySfxMuted(false);
            forgetPadFrames();
            savestate::restoreDirect(savestate::kSlotRecording);
            savestate::dropDirectSlot(savestate::kSlotRecording);
            releaseSliceStorageIfMine();
            returnToWatch(core.watchFrame);
        }
        else if (core.phase == kReplayPrerollBurst || core.phase == kReplayPrerollCountdown)
        {
            setReplaySfxMuted(false);
            forgetPadFrames();
            returnToWatch(core.watchFrame);
        }
    }

    static bool startMethodB2SliceCapture(int targetPlayer, int livePort, int opponentPlayer)
    {
        if (s_net == NULL) return false;
        ReplayTakeoverCore& core = s_net->core;
        bool hadStorage = record::storageReady();
        if (!hadStorage && !record::storageAllocate(true))
        {
            return false;
        }
        if (!hadStorage)
        {
            s_net->sliceStorageMine = true;
        }
        if (!savestate::captureDirect(savestate::kSlotRecording))
        {
            releaseSliceStorageIfMine();
            return false;
        }
        record::runLogClear(1);
        memset(s_net->sliceExpect, 0, sizeof(s_net->sliceExpect));
        if (!replaySliceBeginCapture(core, targetPlayer, livePort, opponentPlayer, kReplayDefaultSliceFrames))
        {
            savestate::dropDirectSlot(savestate::kSlotRecording);
            releaseSliceStorageIfMine();
            return false;
        }
        s_net->captureTicks = 0u;
        TM_LOG("replay: Method B2 slice capture started (opp P%d, up to %u frames)\n", opponentPlayer + 1,
               static_cast<unsigned>(core.slice.maxFrames));
        return true;
    }

    static void finishMethodB2SliceCapture(int fighterCount)
    {
        if (s_net == NULL) return;
        ReplayTakeoverCore& core = s_net->core;
        setReplaySfxMuted(false);
        forgetPadFrames();
        if (!savestate::restoreDirect(savestate::kSlotRecording))
        {
            TM_LOG("replay: Method B2 restore failed; falling back to Lab CPU\n");
            core.slice.capturedFrames = 0u;
        }
        savestate::dropDirectSlot(savestate::kSlotRecording);
        u16 captured = core.slice.capturedFrames;
        ReplayOpponentMode mode = captured > 0u ? kReplayOppReplaySlice : kReplayOppLabCpu;
        u32 frame = *reinterpret_cast<const u32*>(addrs::dol::kGameFrameCounter);
        if (!replayCoreActivate(core, core.targetPlayer, core.livePort, mode, frame, fighterCount))
        {
            releaseSliceStorageIfMine();
            returnToWatch(core.watchFrame);
            return;
        }
        if (applyWiiTakeoverMulti(core, true))
        {
            dropOlderWatchKeyframes(core);
            latchTakeoverActionButtons(core.livePort);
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
        if (s_net == NULL) return;
        ReplayTakeoverCore& core = s_net->core;
        if (s_net->extSliceBuf == NULL || ext.sliceCount == 0u)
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
            s_net->sliceStorageMine = true;
        }
        record::runLogClear(1);
        memset(s_net->sliceExpect, 0, sizeof(s_net->sliceExpect));
        // Flush/invalidate the 32-byte-aligned extSliceBuf allocation (dcbf + sync)
        // before reading host-written SliceFrame records so Broadway L1D never returns
        // stale cached lines (zero-init lines were already flushed on attach).
        DCFlushRange(s_net->extSliceBuf,
                     static_cast<u32>(replay::kSliceMaxFrames * sizeof(replay::SliceFrame)));
        for (u16 i = 0u; i < count; i++)
        {
            record::Input in;
            memset(&in, 0, sizeof(in));
            in.buttons = replayGfToIpButtons(s_net->extSliceBuf[i].buttons);
            in.x = replayNormStick(s_net->extSliceBuf[i].stickX);
            in.y = replayNormStick(s_net->extSliceBuf[i].stickY);
            in.cx = replayNormStick(s_net->extSliceBuf[i].cStickX);
            in.cy = replayNormStick(s_net->extSliceBuf[i].cStickY);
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
        if (s_net == NULL) return false;
        ReplayTakeoverCore& core = s_net->core;
        clearTakeoverBodyFlash();
        setReplaySfxMuted(false);
        if (core.sourceKind == kReplaySrcExternalBridge)
        {
            sendBridgeCmd(activeBridge(), replay::kCmdReturnToWatch);
            releaseSliceStorageIfMine();
            restorePadConfigIfSaved();
            returnToWatch(core.watchFrame);
            TM_LOG("replay: ext return-to-watch\n");
            return true;
        }
        if (core.sourceKind == kReplaySrcSdBrep)
        {
            if (s_net->lastWatchCursorIdx < 0 || s_net->lastWatchCursorIdx >= kReplayKeyframeCount)
            {
                replaySetNotice(core, kReplayNoticeNoKeyframe);
                return false;
            }
            const ReplayKeyframeEntry& kf = core.keyframes.entries[s_net->lastWatchCursorIdx];
            if (kf.valid == 0u || s_net->brepKfFileOff[s_net->lastWatchCursorIdx] == 0u)
            {
                replaySetNotice(core, kReplayNoticeNoKeyframe);
                return false;
            }
            s_net->suppressReapplyOnLoad = true;
            bool restored = savestate::restoreDirect(kf.savestateSlot);
            s_net->suppressReapplyOnLoad = false;
            if (!restored
                || !extra::brepPlayerRestoreCursor(s_net->brepKfFileOff[s_net->lastWatchCursorIdx],
                                                   s_net->brepKfReplayIdx[s_net->lastWatchCursorIdx]))
            {
                replaySetNotice(core, kReplayNoticeNoKeyframe);
                return false;
            }
            releaseSliceStorageIfMine();
            extra::brepPlayerStopMultiSlice();
            record::liteStartState().clear();
            restorePadConfigIfSaved();
            extra::brepPlayerSetWatching(true);
            returnToWatch(kf.frame);
            TM_LOG("replay: sd-brep returned to passive watch at frame %u\n", kf.frame);
            return true;
        }
        if (s_net->watchCursor == NULL || s_net->lastWatchCursorIdx < 0
            || s_net->lastWatchCursorIdx >= kReplayKeyframeCount)
        {
            replaySetNotice(core, kReplayNoticeNoKeyframe);
            return false;
        }
        const ReplayKeyframeEntry& kf = core.keyframes.entries[s_net->lastWatchCursorIdx];
        const ReplayCursorSnapshot& cur = s_net->watchCursor[s_net->lastWatchCursorIdx];
        u32 replayEnd = replayHeapEndAddr();
        void* ipSwitch = *reinterpret_cast<void* const*>(addrs::dol::kIpSwitchPtr);
        if (kf.valid == 0u || cur.valid == 0u || !isRam(ipSwitch) || !replayCursorValidate(cur, replayEnd))
        {
            replaySetNotice(core, kReplayNoticeNoKeyframe);
            return false;
        }
        s_net->suppressReapplyOnLoad = true;
        bool restored = savestate::restoreDirect(kf.savestateSlot);
        s_net->suppressReapplyOnLoad = false;
        if (!restored)
        {
            return false;
        }
        if (!restoreReplayCursor(cur))
        {
            return false;
        }
        releaseSliceStorageIfMine();
        extra::brepPlayerStopMultiSlice();
        record::liteStartState().clear();
        restorePadConfigIfSaved();
        returnToWatch(kf.frame);
        TM_LOG("replay: returned to passive watch at frame %u (slot %u)\n", kf.frame,
               static_cast<unsigned>(kf.savestateSlot));
        return true;
    }

    static bool engageTakeoverNow(int targetPlayer, int livePort, ReplayOpponentMode oppMode, int fighterCount,
                                  int opponentPlayer)
    {
        if (s_net == NULL || targetPlayer < 0 || targetPlayer >= kReplayMaxPlayers || livePort < 0
            || livePort >= kReplayMaxPorts)
        {
            return false;
        }
        ReplayTakeoverCore& core = s_net->core;
        setReplaySfxMuted(false);
        setModalFreeze(false);
        s_net->seekBurstRemaining = 0u;
        s_net->seekBurstSync = false;
        if (core.phase == kReplayActive && static_cast<int>(core.targetPlayer) != targetPlayer)
        {
            // Switching target mid-takeover invalidates any pre-takeover opponent slice.
            clearSliceState(core);
            core.multiSliceMask = 0u;
            s_net->brepMultiValid = false;
            extra::brepPlayerStopMultiSlice();
        }
        refreshTeamMetadata(core);
        FighterRef allRefs[kMaxFighters];
        int allN = listFighters(allRefs, kMaxFighters);
        u8 occupiedMask = collectOccupiedMask(allRefs, allN);
        u8 nextMultiMask = 0u;
        if (core.sourceKind == kReplaySrcSdBrep)
        {
            bool wasWatching = (core.phase != kReplayActive);
            extra::brepPlayerSetWatching(false);
            if (wasWatching)
            {
                u32 startIdx = extra::brepPlayerCurFrame();
                // True 4-port .brep Original Inputs streaming (0 extra heap):
                if (extra::brepPlayerStartMultiSlice(startIdx, kReplayMaxSliceFrames))
                {
                    s_net->brepMultiStartIdx = startIdx;
                    s_net->multiCursor = 1u;
                    s_net->brepMultiValid = true;
                    nextMultiMask = static_cast<u8>(occupiedMask & ~static_cast<u8>(1u << targetPlayer));
                }
                // Also fill primary opponent slice in runLog(1) so Export Moment works cleanly.
                if (oppMode == kReplayOppReplaySlice && opponentPlayer >= 0)
                {
                    bool hadStorage = record::storageReady();
                    if (!hadStorage && record::storageAllocate(true))
                    {
                        s_net->sliceStorageMine = true;
                        hadStorage = true;
                    }
                    if (hadStorage)
                    {
                        record::runLogClear(1);
                        memset(s_net->sliceExpect, 0, sizeof(s_net->sliceExpect));
                        u16 filled = extra::brepPlayerFillOpponentSlice(opponentPlayer, startIdx,
                                                                        kReplayMaxSliceFrames);
                        core.slice.opponentPlayer = static_cast<u8>(opponentPlayer);
                        core.slice.capturedFrames = filled;
                        if (filled > 0u)
                        {
                            FighterRef oppRef;
                            FighterState fs;
                            if (findFighterByPlayer(opponentPlayer, oppRef) && readState(oppRef, fs))
                            {
                                s_net->sliceExpect[0].x = fs.x;
                                s_net->sliceExpect[0].y = fs.y;
                                s_net->sliceExpect[0].status = static_cast<s16>(fs.status);
                                s_net->sliceExpect[0].valid = 1u;
                            }
                        }
                    }
                }
            }
        }
        if (core.sourceKind == kReplaySrcSqReplay && oppMode == kReplayOppReplaySlice && fighterCount == 2
            && opponentPlayer >= 0 && core.phase != kReplayActive
            && startMethodB2SliceCapture(targetPlayer, livePort, opponentPlayer))
        {
            return true;
        }
        if (core.slice.capturedFrames > 0u && static_cast<int>(core.slice.opponentPlayer) == targetPlayer)
        {
            clearSliceState(core);
        }
        core.multiSliceMask = nextMultiMask;
        if (oppMode == kReplayOppReplaySlice && !replaySliceValidForTarget(core, targetPlayer))
        {
            oppMode = kReplayOppLabCpu;
        }
        u32 frame = curReplayFrame(core);
        if (!replayCoreActivate(core, targetPlayer, livePort, oppMode, frame, fighterCount))
        {
            return false;
        }
        // Apply pre-armed 2v2 Co-Op partner immediately on Frame 1 when selected in Watch/Menu.
        if (core.coopPartnerPort == static_cast<u8>(livePort))
        {
            core.coopPartnerPort = 0xFFu;
        }
        else if (core.isTeams != 0u && core.coopPartnerPort < kReplayMaxPorts)
        {
            int mateP = replayFindTeammate(core, targetPlayer, occupiedMask);
            if (mateP >= 0 && replayCoopJoin(core, mateP, static_cast<int>(core.coopPartnerPort)))
            {
                latchTakeoverActionButtons(static_cast<int>(core.coopPartnerPort));
            }
        }
        // In 4P local replays (no full-RAM savestate headroom), capture an instant
        // 4-fighter Lite Position Reset snapshot (< 0.1 ms, 0 SD writes).
        core.liteResetReady = 0u;
        record::liteStartState().clear();
        if (core.sourceKind != kReplaySrcExternalBridge && !replaySavestateAllowed(core, fighterCount)
            && fighterCount >= 2 && opponentPlayer >= 0)
        {
            record::Players who;
            who.hmn = targetPlayer;
            who.cpu = opponentPlayer;
            const char* why = NULL;
            if (record::liteStartState().save(who, why))
            {
                core.liteResetReady = 1u;
            }
        }
        bool stopSwitch = (core.sourceKind == kReplaySrcSqReplay);
        if (!applyWiiTakeoverMulti(core, stopSwitch))
        {
            return false;
        }
        // Free older Watch keyframe slots (keeping only the latest Return-to-Watch anchor)
        // so Takeover's initial Retry checkpoint (slot 0) always fits inside the 12.5 MB bank.
        dropOlderWatchKeyframes(core);
        latchTakeoverActionButtons(livePort);
        if (core.sourceKind != kReplaySrcSdBrep && oppMode == kReplayOppReplaySlice
            && replaySliceValidForTarget(core, targetPlayer))
        {
            replaySliceStartPlayback(core);
        }
        TM_LOG("replay: takeover active (P%d <- port %d, mask=0x%x, opp=%u, fighters=%d, lite=%u, frame=%u)\n",
               targetPlayer + 1, livePort + 1, static_cast<unsigned>(core.targetMask), static_cast<unsigned>(oppMode),
               fighterCount, static_cast<unsigned>(core.liteResetReady), frame);
        return true;
    }

    static void triggerInstantRetry()
    {
        if (s_net == NULL || s_net->core.phase != kReplayActive)
        {
            return;
        }
        ReplayTakeoverCore& core = s_net->core;
        bool useLiteReset = false;
        if (core.sourceKind != kReplaySrcExternalBridge)
        {
            FighterRef refs[kMaxFighters];
            int fighterCount = listFighters(refs, kMaxFighters);
            if (!replaySavestateAllowed(core, fighterCount))
            {
                if (core.liteResetReady != 0u && record::liteStartState().saved())
                {
                    useLiteReset = true;
                }
                else
                {
                    playMenuSound(kSoundError);
                    return;
                }
            }
            else if (core.pendingSave != 0u)
            {
                playMenuSound(kSoundError);
                return;
            }
        }
        ReplayNoticeKind notice = kReplayNoticeRetry;
        if (core.sourceKind == kReplaySrcExternalBridge)
        {
            replay::ExternalReplayBridge* ext = activeBridge();
            if (ext != NULL)
            {
                s_net->lastHostSeq = ext->hostSeq;
                ext->targetPlayer = core.targetPlayer;
                ext->livePort = core.livePort;
                ext->oppMode = core.opponentMode;
                ext->prerollFrames = 0u;
                sendBridgeCmd(ext, replay::kCmdTakeover);
            }
        }
        else if (useLiteReset)
        {
            static const int kZeroExtra[2] = {0, 0};
            const char* why = NULL;
            record::liteSetHumanMaskOverride(core.targetMask);
            bool ok = record::liteStartState().restore(false, kZeroExtra, why);
            record::liteSetHumanMaskOverride(0u);
            if (!ok)
            {
                playMenuSound(kSoundError);
                return;
            }
            FighterRef refs[kMaxFighters];
            int n = listFighters(refs, kMaxFighters);
            restartBrepMultiSlice(core, collectOccupiedMask(refs, n));
            applyWiiTakeoverMulti(core, false);
            notice = kReplayNoticeLiteReset;
        }
        else
        {
            savestate::requestLoad();
            FighterRef refs[kMaxFighters];
            int n = listFighters(refs, kMaxFighters);
            restartBrepMultiSlice(core, collectOccupiedMask(refs, n));
            if (core.sourceKind != kReplaySrcSdBrep && core.opponentMode == kReplayOppReplaySlice
                && core.slice.capturedFrames > 0u)
            {
                replaySliceStartPlayback(core);
            }
        }
        for (int p = 0; p < kReplayMaxPlayers; p++)
        {
            if ((core.targetMask & (1u << p)) != 0u && core.humanPort[p] < kReplayMaxPorts)
            {
                latchTakeoverActionButtons(static_cast<int>(core.humanPort[p]));
            }
        }
        if (core.tryCount < 999u) core.tryCount++;
        core.tryElapsedFrames = 0u;
        core.tryWasInCombo = 0u;
        core.divergenceFrames = 0u;
        core.lockRingTimer = static_cast<u8>(kReplayLockRingFrames);
        core.bodyFlashTimer = static_cast<u8>(kReplayBodyFlashFrames);
        core.youTagTimer = static_cast<u8>(kReplayYouRetryFrames);
        replaySetNotice(core, notice);
        playMenuSound(kSoundConfirm);
        TM_LOG("replay: instant retry (Try %u, lite=%u)\n", static_cast<unsigned>(core.tryCount),
               useLiteReset ? 1u : 0u);
    }
#endif

    void replayExitToVault()
    {
#ifdef __MWERKS__
        if (s_net == NULL) return;
        ReplayTakeoverCore& core = s_net->core;
        s_net->menuActionCloseHandled = true;
        core.modal.open = 0u;
        core.modal.desyncOpen = 0u;
        core.watchPaused = 0u;
        setReplaySfxMuted(false);
        setModalFreeze(false);
        if (core.sourceKind == kReplaySrcSdBrep)
        {
            extra::brepPlayerSetWatching(false);
        }
        restorePadConfigIfSaved();
        // Trigger scMelee's native No-Contest / quit path directly via
        // stOperatorInfoMelee + 0x11B (clear running bit 0x80, set quit bit 0x20,
        // handled by scMelee 0x806D41D4 -> 0x806D4540 -> sqReplay -> scReplay).
        // Works with zero pause flash across sqReplay, SD .brep, Live Takeover,
        // Desync Dialog, and Pause: Off (0x80584084 == 2) matches.
        gfScene* sc = currentScene();
        if (sceneIs(sc, "scMelee"))
        {
            u8* rule = reinterpret_cast<u8*>(wordAt(sc, kSceneRuleOff));
            if (isRam(rule))
            {
                rule[kRuleEndCheckOff] = 1u;
            }
            u8* info = reinterpret_cast<u8*>(wordAt(sc, kSceneInfoOff));
            if (isRam(info))
            {
                info[kInfoReplayFlagOff] &= static_cast<u8>(~0x80u);
                info[kInfoEnabledOff] = static_cast<u8>((info[kInfoEnabledOff] & ~0x80u) | 0x20u);
            }
        }
        s_net->exitVaultPhase = 1u;
        s_net->exitVaultTimer = 0u;
        s_net->exitVaultPort = core.modal.ownerPort < iface::kPadCount ? core.modal.ownerPort : 0u;
        s_net->exitVaultCurBits = 0u;
        s_net->exitVaultPressBits = 0u;
        TM_LOG("replay: returning to Vault\n");
#endif
    }

    bool replayExportMoment()
    {
#ifdef __MWERKS__
        if (s_net == NULL || s_net->core.phase != kReplayActive)
        {
            if (s_net != NULL) replaySetNotice(s_net->core, kReplayNoticeExportFail);
            return false;
        }
        ReplayTakeoverCore& core = s_net->core;
        FighterRef refs[kMaxFighters];
        int fighterCount = listFighters(refs, kMaxFighters);
        record::Players who;
        who.hmn = static_cast<int>(core.targetPlayer);
        who.cpu = findOpponentPlayer(refs, fighterCount, who.hmn);
        const char* why = NULL;
        bool savedLite = (core.liteResetReady != 0u && record::liteStartState().saved())
                         || record::liteStartState().save(who, why);
        if (!savedLite)
        {
            why = (why != NULL) ? why : "save";
        }
        else
        {
            record::Slot* dst = record::slotAt(1, 0);
            if (dst != NULL)
            {
                record::slotClear(*dst);
            }
            if (core.slice.capturedFrames > 0u && dst != NULL)
            {
                const record::Slot* src = record::runLogSlot(1);
                if (src != NULL && !record::slotEmpty(*src))
                {
                    record::slotCopy(*dst, *src);
                }
            }
            if (storage::exportRecording(true))
            {
                replaySetNotice(core, kReplayNoticeExported);
                TM_LOG("replay: exported moment (.tmr)\n");
                return true;
            }
            why = "storage";
        }
        replaySetNotice(core, kReplayNoticeExportFail);
        TM_LOG("replay: export moment failed (%s)\n", why);
        return false;
#else
        return false;
#endif
    }

    bool replayTriggerTakeover(int targetPlayer, int livePort, ReplayOpponentMode oppMode, const MatchState& match)
    {
        if (s_net == NULL || main::settings().controls.replayTakeover == 0u)
        {
            return false;
        }
        ReplayTakeoverCore& core = s_net->core;
        FighterRef refs[kMaxFighters];
        int fighterCount = listFighters(refs, kMaxFighters);
        if (!replayCanTakeover(core, match.running, match.paused, savestate::loadingFiles(), fighterCount,
                               targetPlayer, livePort)
            && !replayCanSwitchTarget(core, match.running, match.paused, savestate::loadingFiles(), fighterCount,
                                      targetPlayer, livePort))
        {
            TM_LOG("replay: takeover blocked (phase=%u run=%d pause=%d load=%d fc=%d tp=%d lp=%d stop=%x)\n",
                   static_cast<unsigned>(core.phase), match.running ? 1 : 0, match.paused ? 1 : 0,
                   savestate::loadingFiles() ? 1 : 0, fighterCount, targetPlayer, livePort,
                   static_cast<unsigned>(otherStopBits()));
            return false;
        }
        bool targetPresent = false;
        for (int i = 0; i < fighterCount; i++)
        {
            if (refs[i].playerNo == targetPlayer)
            {
                targetPresent = true;
                break;
            }
        }
        if (!targetPresent)
        {
            return false;
        }
#ifdef __MWERKS__
        int opponentPlayer = findOpponentPlayer(refs, fighterCount, targetPlayer);
        core.watchPaused = 0u;
        core.hudHidden = 0u;
        setModalFreeze(false);
        if (core.sourceKind == kReplaySrcExternalBridge)
        {
            replay::ExternalReplayBridge* ext = activeBridge();
            if (ext != NULL)
            {
                s_net->lastHostSeq = ext->hostSeq;
                ext->targetPlayer = static_cast<u8>(targetPlayer);
                ext->livePort = static_cast<u8>(livePort);
                ext->oppMode = static_cast<u8>(oppMode);
                ext->prerollFrames = core.keyframes.prerollFrames;
                sendBridgeCmd(ext, replay::kCmdTakeover);
                TM_LOG("replay: TMRB takeover requested (P%d <- port %d, preroll=%uf)\n", targetPlayer + 1,
                       livePort + 1, static_cast<unsigned>(core.keyframes.prerollFrames));
                return true;
            }
        }

        if (core.phase == kReplayWatching && core.keyframes.prerollFrames > 0u)
        {
            u32 curFrame = (core.sourceKind == kReplaySrcSdBrep)
                               ? extra::brepPlayerCurFrame()
                               : *reinterpret_cast<const u32*>(addrs::dol::kGameFrameCounter);
            u8 kfIdx = 0u;
            u8 kfSlot = 0u;
            u32 burst = 0u;
            if (replayPlanPrerollEx(core.keyframes, curFrame, core.keyframes.prerollFrames, 360u, kfIdx, kfSlot,
                                    burst)
                && kfIdx < kReplayKeyframeCount)
            {
                bool restored = false;
                if (core.sourceKind == kReplaySrcSdBrep)
                {
                    restored = (s_net->brepKfFileOff[kfIdx] != 0u) && savestate::restoreDirect(kfSlot)
                               && extra::brepPlayerRestoreCursor(s_net->brepKfFileOff[kfIdx],
                                                                 s_net->brepKfReplayIdx[kfIdx]);
                }
                else if (s_net->watchCursor != NULL && s_net->watchCursor[kfIdx].valid != 0u
                         && replayCursorValidate(s_net->watchCursor[kfIdx], replayHeapEndAddr()))
                {
                    restored = savestate::restoreDirect(kfSlot) && restoreReplayCursor(s_net->watchCursor[kfIdx]);
                }
                if (restored)
                {
                    core.keyframes.lastCaptureFrame = core.keyframes.entries[kfIdx].frame;
                    s_net->lastWatchCursorIdx = static_cast<int>(kfIdx);
                    replayBeginPreroll(core, targetPlayer, livePort, oppMode, burst, core.keyframes.prerollFrames);
                    TM_LOG("replay: pre-roll started (kf slot %u, burst=%uf, countdown=%uf)\n",
                           static_cast<unsigned>(kfSlot), burst, static_cast<unsigned>(core.keyframes.prerollFrames));
                    return true;
                }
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
        if (s_net == NULL || call == NULL || !isRam(call->input))
        {
            return;
        }
        ReplayTakeoverCore& core = s_net->core;
        if (core.phase != kReplayCaptureSlice && core.phase != kReplayActive)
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
                float* ppF = NULL;
                s32* ppI = NULL;
                if (replayPpVars(who.entryId, ppF, ppI))
                {
                    in.cx = ppF[kPpCStickX];
                    in.cy = ppF[kPpCStickX + 1u];
                    in.l = ppF[kPpCStickX + 2u];
                    in.r = ppF[kPpCStickX + 3u];
                    in.press = static_cast<u8>(ppI[kPpPress]);
                }
                record::runLogWrite(1, static_cast<int>(idx), in);
                if (idx < kReplayMaxSliceFrames)
                {
                    FighterRef refs[kMaxFighters];
                    int n = listFighters(refs, kMaxFighters);
                    for (int i = 0; i < n; i++)
                    {
                        if (refs[i].entryId == who.entryId)
                        {
                            FighterState fs;
                            if (readState(refs[i], fs))
                            {
                                s_net->sliceExpect[idx].x = fs.x;
                                s_net->sliceExpect[idx].y = fs.y;
                                s_net->sliceExpect[idx].status = static_cast<s16>(fs.status);
                                s_net->sliceExpect[idx].valid = 1u;
                            }
                            break;
                        }
                    }
                }
            }
            return;
        }
        if (core.phase == kReplayActive)
        {
            ReplayRole role = replayRoleForPlayer(core, who.playerNo);
            if (role != kReplayRoleReplaySlice)
            {
                return;
            }
            bool useMulti = (core.sourceKind == kReplaySrcSdBrep
                             && (core.multiSliceMask & (1u << who.playerNo)) != 0u);
            FighterRef refs[kMaxFighters];
            int n = listFighters(refs, kMaxFighters);
            int st = -1;
            int shStun = 0;
            float curX = 0.0f, curY = 0.0f;
            bool haveState = false;
            for (int i = 0; i < n; i++)
            {
                if (refs[i].entryId == who.entryId && refs[i].fighter != NULL)
                {
                    FighterState fs;
                    if (readState(refs[i], fs))
                    {
                        st = fs.status;
                        shStun = fs.shieldStun;
                        curX = fs.x;
                        curY = fs.y;
                        haveState = true;
                    }
                    break;
                }
            }
            bool oppHit = (st >= 0x43 && st <= 0x4B) || (st >= 0xDB && st <= 0xE0) || shStun > 0;
            record::Input in;
            bool haveIn = false;
            if (useMulti)
            {
                if (oppHit)
                {
                    core.multiSliceMask &= static_cast<u8>(~(1u << who.playerNo));
                    if (who.playerNo == static_cast<int>(core.slice.opponentPlayer))
                    {
                        core.slice.active = 0u;
                    }
                    syncAiFlagsForMode(core);
                    return;
                }
                haveIn = extra::brepPlayerReadSliceInput(who.playerNo, in);
            }
            else
            {
                if (!oppHit && haveState && core.slice.playCursor < kReplayMaxSliceFrames)
                {
                    const ReplaySliceExpect& exp = s_net->sliceExpect[core.slice.playCursor];
                    if (exp.valid != 0u
                        && replayCheckSliceDivergence(core.divergenceFrames, curX - exp.x, curY - exp.y, st,
                                                      static_cast<int>(exp.status)))
                    {
                        oppHit = true; // 2-frame divergence defense -> hand off cleanly to Lab CPU
                    }
                }
                u16 frameIdx = 0u;
                haveIn = replaySliceAdvancePlayback(core, oppHit, frameIdx) && record::runLogRead(1, frameIdx, in);
            }
            if (haveIn)
            {
                *reinterpret_cast<float*>(reinterpret_cast<u32>(call->input) + kFighterInputStickXOff) = in.x;
                *reinterpret_cast<float*>(reinterpret_cast<u32>(call->input) + kFighterInputStickYOff) = in.y;
                *reinterpret_cast<u32*>(reinterpret_cast<u32>(call->input) + kFighterInputButtonsOff) = in.buttons;
                float* ppF = NULL;
                s32* ppI = NULL;
                if (replayPpVars(who.entryId, ppF, ppI))
                {
                    ppF[kPpCStickX] = in.cx;
                    ppF[kPpCStickX + 1u] = in.cy;
                    ppF[kPpCStickX + 2u] = in.l;
                    ppF[kPpCStickX + 3u] = in.r;
                    ppI[kPpPress] = in.press;
                }
            }
        }
#else
        (void)call;
#endif
    }

#ifdef __MWERKS__
    static bool replayPlaybackActive(const ReplayTakeoverCore& core)
    {
        if (core.sourceKind == kReplaySrcSdBrep)
        {
            return extra::brepPlayerWatching();
        }
        return *reinterpret_cast<const u32*>(addrs::pplus::kReplayModeAddr) == 1u;
    }

    static void openPauseModal(int port, u32 startBits, const MatchState& match, int fighterCount,
                               const gfPadStatus* viewerPads)
    {
        ReplayTakeoverCore& core = s_net->core;
        bool opened = extra::replayMenuOpen(port, viewerPads, match, fighterCount);
        if (!opened)
        {
            return;
        }
        s_net->closeReleaseMask[port] |= startBits;
        s_net->menuActionCloseHandled = false;
        core.holdStartTicks = 0u;
        core.stepOneFrame = 0u;
        core.modal.open = 1u;
        core.modal.ownerPort = static_cast<u8>(port);
        core.modal.cursor = 0u;
        setReplaySfxMuted(false);
        setModalFreeze(true);
        TM_LOG("replay: 3-tab menu opened (port %d)\n", port + 1);
    }

    static void stripWatchPads(gfPadStatus* pads)
    {
        for (int p = 0; p < iface::kPadCount; p++)
        {
            if (!padConnectedInMatch(p, pads[p]))
            {
                continue;
            }
            u32 cur = pads[p].m_buttonsCurrentFrame.bits;
            u32 startBits = inMatchPad(pads[p].m_controllerType).start;
            // Preserve L+R+A+Start No Contest cleanly; strip all other Watch controls from P+ Replays.asm.
            if ((cur & kReplayChordHold) == kReplayChordHold && (cur & startBits) != 0u)
            {
                continue;
            }
            clearPadBits(pads[p], kWatchStripMask);
        }
    }

    static void pollExternalBridge(const MatchState& match)
    {
        if (s_net == NULL) return;
        ReplayTakeoverCore& core = s_net->core;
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
        if (ext->hostSeq == s_net->lastHostSeq)
        {
            return;
        }
        s_net->lastHostSeq = ext->hostSeq;
        if (ext->hostCmd == replay::kAckTakeoverReady && core.phase != kReplayOff)
        {
            u16 prevTries = core.phase == kReplayActive ? core.tryCount : 0u;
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
            if (engageTakeoverNow(tp, lp, want, fighterCount, opp) && prevTries > 0u)
            {
                core.tryCount = prevTries;
                core.youTagTimer = static_cast<u8>(kReplayYouRetryFrames);
            }
        }
        else if (ext->hostCmd == replay::kAckRefused)
        {
            replaySetNotice(core, kReplayNoticeNoKeyframe);
            TM_LOG("replay: ext refused\n");
        }
        else if (ext->hostCmd == replay::kAckWatching && core.phase == kReplayActive)
        {
            clearTakeoverBodyFlash();
            releaseSliceStorageIfMine();
            restorePadConfigIfSaved();
            returnToWatch(ext->curFrame);
        }
        (void)match;
    }

    // Competitive matches & Brawl Online .brep replays have Pause: Off, so P+'s
    // Hold-Start-to-Pause hook (RSBE01.TXT:280, HOOK @ 0x801E6D24) strips Start
    // (0x1000) inside PADRead for 50 frames before gfPadSystem sees it. Reading
    // the raw SI GC status buffer (0x804DE4B0 + p*8, same source as CodeMenu.asm:641)
    // gives instant 1-tap Start for our 3-Tab Replay Pause Menu on GC ports 0..3
    // without touching P+'s pause or simulation state.
#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static u32 livePadCurWithRawStart(int p, const gfPadStatus& pad, u32& outStartBits)
    {
        u32 ctype = static_cast<u32>(pad.m_controllerType);
        outStartBits = inMatchPad(ctype).start;
        u32 cur = pad.m_buttonsCurrentFrame.bits;
        if (p >= 0 && p < 4 && ctype == gfPadType::GCC)
        {
            u16 raw = *reinterpret_cast<const volatile u16*>(addrs::dol::kPadRawSiButtons + static_cast<u32>(p) * 8u);
            if (raw < 0x2000u && (static_cast<u32>(raw) & 0x1000u) != 0u)
            {
                cur |= outStartBits;
            }
        }
        return cur;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static void stepPauseModal(gfPadStatus* pads, const gfPadStatus* viewerPads, bool brepSwapped,
                               const MatchState& match, int fighterCount)
    {
        if (s_net == NULL || pads == NULL || viewerPads == NULL)
        {
            return;
        }
        ReplayTakeoverCore& core = s_net->core;
        // Inject 1 frame of Start into Brawl's vanilla pause if requested by Brawl Pause row.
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
            s_net->vanillaPauseInjectGame = true;
            return;
        }
        if (core.modal.open == 0u)
        {
            if (!brepSwapped)
            {
                applyCloseReleaseWait(pads);
            }
            else
            {
                // Update closeReleaseMask against live physical pads without touching .brep m_systemPads.
                for (int p = 0; p < iface::kPadCount; p++)
                {
                    if (s_net->closeReleaseMask[p] == 0u) continue;
                    if (!padConnectedInMatch(p, viewerPads[p]))
                    {
                        s_net->closeReleaseMask[p] = 0u;
                        continue;
                    }
                    u32 startBits = 0u;
                    s_net->closeReleaseMask[p] &= livePadCurWithRawStart(p, viewerPads[p], startBits);
                }
            }
            const bool canOpen = match.running && !match.paused;
            for (int p = 0; p < iface::kPadCount; p++)
            {
                if (!padConnectedInMatch(p, viewerPads[p]))
                {
                    s_net->startPrevMask &= ~(1u << p);
                    continue;
                }
                u32 startBits = 0u;
                u32 cur = livePadCurWithRawStart(p, viewerPads[p], startBits);
                if (canOpen)
                {
                    cur &= ~s_net->closeReleaseMask[p];
                }
                bool down = (cur & startBits) != 0u;
                bool wasDown = (s_net->startPrevMask & (1u << p)) != 0u;
                if (down) s_net->startPrevMask |= (1u << p);
                else s_net->startPrevMask &= ~(1u << p);
                if (canOpen && down && !wasDown)
                {
                    u32 ctype = static_cast<u32>(viewerPads[p].m_controllerType);
                    u32 chordHold = ctype == gfPadType::WIIMOTE ? kReplayChordHoldWiimote
                                    : (ctype == gfPadType::NUNCHUK ? kReplayChordHoldNunchuk : kReplayChordHold);
                    if ((cur & chordHold) == 0u)
                    {
                        openPauseModal(p, startBits, match, fighterCount, viewerPads);
                        return;
                    }
                }
            }
            return;
        }

        // 3-Tab Replay Pause Menu is open: freeze simulation & camera, restore SFX, and delegate input to replay_menu.
        setReplaySfxMuted(false);
        tickReplaySfxRestore();
        setModalFreeze(true);
        u32 preBtns[iface::kPadCount];
        s_net->startPrevMask = 0u;
        for (int p = 0; p < iface::kPadCount; p++)
        {
            if (padConnectedInMatch(p, pads[p]))
            {
                u32 startBits = 0u;
                u32 cur = livePadCurWithRawStart(p, pads[p], startBits);
                pads[p].m_buttonsCurrentFrame.bits = cur;
                preBtns[p] = cur;
                if ((preBtns[p] & startBits) != 0u)
                {
                    s_net->startPrevMask |= (1u << p);
                }
            }
            else
            {
                preBtns[p] = 0u;
            }
        }
        bool stillOpen = extra::replayMenuStep(pads, match, fighterCount);
        swallowAllPads(pads);
        if (!stillOpen)
        {
            core.modal.open = 0u;
            s_net->swallowGameOnce = true;
            s_net->swallowFighterMask = 0xFFu;
            latchModalCloseRelease(preBtns, pads);
            if (!s_net->menuActionCloseHandled)
            {
                setModalFreeze(core.phase == kReplayWatching && core.watchPaused != 0u);
            }
            s_net->menuActionCloseHandled = false;
        }
    }

    static void requestMarkerSeek(u32 targetFrame)
    {
        if (s_net == NULL) return;
        ReplayTakeoverCore& core = s_net->core;
        bool sought = false;
        if (core.sourceKind == kReplaySrcExternalBridge)
        {
            replay::ExternalReplayBridge* ext = activeBridge();
            if (ext != NULL && (ext->flags & replay::kFlagSeekSupported) != 0u)
            {
                ext->seekTargetFrame = targetFrame;
                sendBridgeCmd(ext, replay::kCmdSeekToFrame);
                sought = true;
            }
        }
        else if (core.sourceKind == kReplaySrcSdBrep || s_net->watchCursor != NULL)
        {
            const bool isBrep = (core.sourceKind == kReplaySrcSdBrep);
            u32 curFrame = curReplayFrame(core);
            u8 bestIdx = 0u;
            bool found = false;
            u32 bestFrame = 0u;
            for (int i = 0; i < kReplayKeyframeCount; i++)
            {
                const ReplayKeyframeEntry& e = core.keyframes.entries[i];
                if (e.valid == 0u || e.frame > targetFrame || (found && e.frame <= bestFrame))
                {
                    continue;
                }
                bool slotOk = isBrep ? (s_net->brepKfFileOff[i] != 0u)
                                     : (s_net->watchCursor[i].valid != 0u
                                        && replayCursorValidate(s_net->watchCursor[i], replayHeapEndAddr()));
                if (slotOk)
                {
                    found = true;
                    bestFrame = e.frame;
                    bestIdx = static_cast<u8>(i);
                }
            }
            if (targetFrame > curFrame && (!found || bestFrame <= curFrame))
            {
                armSeekBurst(curFrame, targetFrame);
                sought = true;
            }
            else if (found && savestate::restoreDirect(core.keyframes.entries[bestIdx].savestateSlot)
                     && (isBrep
                             ? extra::brepPlayerRestoreCursor(s_net->brepKfFileOff[bestIdx],
                                                              s_net->brepKfReplayIdx[bestIdx])
                             : restoreReplayCursor(s_net->watchCursor[bestIdx])))
            {
                s_net->seekBurstRemaining = 0u;
                s_net->seekBurstSync = false;
                core.watchFrame = bestFrame;
                core.keyframes.lastCaptureFrame = bestFrame;
                s_net->lastWatchCursorIdx = static_cast<int>(bestIdx);
                sought = true;
            }
        }
        if (sought)
        {
            core.pendingSeekFrame = targetFrame;
            core.pendingSeekTimer = static_cast<u8>(kReplayPendingSeekFrames);
            replaySetNotice(core, kReplayNoticeJumped);
            playMenuSound(kSoundConfirm);
        }
        else
        {
            core.pendingSeekTimer = 0u;
            replaySetNotice(core, kReplayNoticeNoKeyframe);
            playMenuSound(kSoundError);
        }
    }
#endif

    void replayStepPads(u32 phase, gfPadStatus* pads, const MatchState& match)
    {
        if (s_net == NULL)
        {
            return;
        }
        ReplayTakeoverCore& core = s_net->core;
        if (core.phase == kReplayOff)
        {
            return;
        }
        if ((phase & 0x1000u) != 0u)
        {
#ifdef __MWERKS__
            u32 p = phase & 0xFFFu;
            if (pads == NULL || p >= iface::kPadCount || s_net->exitVaultPhase != 0u)
            {
                return;
            }
            if (core.sourceKind == kReplaySrcSdBrep && core.phase == kReplayWatching && core.modal.open == 0u
                && core.modal.desyncOpen == 0u)
            {
                return;
            }
            u8 pBit = static_cast<u8>(1u << p);
            if (core.modal.open != 0u || core.modal.desyncOpen != 0u || (s_net->swallowFighterMask & pBit) != 0u)
            {
                s_net->swallowFighterMask &= static_cast<u8>(~pBit);
                clearPadBits(*pads, 0xFFFFFFFFu);
                pads->m_stickX = 0;
                pads->m_stickY = 0;
                pads->m_subStickX = 0;
                pads->m_subStickY = 0;
                pads->m_lTriggerAnalog = 0;
                pads->m_rTriggerAnalog = 0;
                return;
            }
            if (!padConnectedInMatch(static_cast<int>(p), *pads))
            {
                return;
            }
            if (s_net->closeReleaseMask[p] != 0u)
            {
                clearPadBits(*pads, s_net->closeReleaseMask[p]);
            }
            if (core.phase == kReplayActive)
            {
                stripPadStartAndRetry(*pads, replayPortHasHuman(core, static_cast<int>(p)));
            }
#endif
            return;
        }
        if (phase == iface::kPadsGame)
        {
#ifdef __MWERKS__
            if (pads != NULL)
            {
                if (s_net->exitVaultPhase != 0u)
                {
                    u8 ep = s_net->exitVaultPort < iface::kPadCount ? s_net->exitVaultPort : 0u;
                    pads[ep].m_buttonsCurrentFrame.bits |= s_net->exitVaultCurBits;
                    pads[ep].m_buttonsPressedThisFrame.bits |= s_net->exitVaultPressBits;
                    if ((s_net->exitVaultCurBits & kPadL) != 0u) pads[ep].m_lTriggerAnalog = 255;
                    if ((s_net->exitVaultCurBits & kPadR) != 0u) pads[ep].m_rTriggerAnalog = 255;
                    return;
                }
                if (s_net->vanillaPauseInjectGame)
                {
                    u8 p = core.modal.ownerPort;
                    if (p < iface::kPadCount && padConnectedInMatch(p, pads[p]))
                    {
                        u32 startBits = inMatchPad(pads[p].m_controllerType).start;
                        pads[p].m_buttonsCurrentFrame.bits |= startBits;
                        pads[p].m_buttonsPressedThisFrame.bits |= startBits;
                    }
                    s_net->vanillaPauseInjectGame = false;
                }
                else if (core.modal.open != 0u || core.modal.desyncOpen != 0u)
                {
                    setModalFreeze(true);
                    swallowAllPads(pads);
                }
                else if (s_net->swallowGameOnce)
                {
                    s_net->swallowGameOnce = false;
                    if (core.sourceKind != kReplaySrcSdBrep || core.phase != kReplayWatching)
                    {
                        s_net->swallowFighterMask = 0xFFu;
                        swallowAllPads(pads);
                    }
                }
                else
                {
                    s_net->swallowFighterMask = 0u;
                    if (core.phase == kReplayWatching)
                    {
                        // Only strip kPadsGame in native sqReplay where ipKeyRecorder feeds fighters separately.
                        // In SD .brep, kPadsGame holds recorded replay inputs; in external host playback, suppress
                        // only held menu-close buttons until released so closing the menu never bleeds an attack.
                        if (core.sourceKind == kReplaySrcSqReplay)
                        {
                            applyCloseReleaseWait(pads);
                            if (main::settings().controls.replayTakeover != 0)
                            {
                                stripWatchPads(pads);
                            }
                            else
                            {
                                // Even with Takeover Off, keep bare Start routed to our 3-Tab Replay Menu.
                                for (int p = 0; p < iface::kPadCount; p++)
                                {
                                    if (padConnectedInMatch(p, pads[p])) stripPadStartAndRetry(pads[p], false);
                                }
                            }
                        }
                        else if (core.sourceKind == kReplaySrcExternalBridge)
                        {
                            applyCloseReleaseWait(pads);
                        }
                    }
                    else if (core.phase == kReplayActive)
                    {
                        applyCloseReleaseWait(pads);
                        // Hide bare Start (opens 3-Tab Menu) and bare D-Pad Left on human ports (Instant Retry).
                        for (int p = 0; p < iface::kPadCount; p++)
                        {
                            if (padConnectedInMatch(p, pads[p]))
                            {
                                stripPadStartAndRetry(pads[p], replayPortHasHuman(core, p));
                            }
                        }
                    }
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
        if (s_net->exitVaultPhase != 0u && pads != NULL)
        {
            u8 ep = s_net->exitVaultPort < iface::kPadCount ? s_net->exitVaultPort : 0u;
            if (!padConnectedInMatch(ep, pads[ep]))
            {
                for (int p = 0; p < iface::kPadCount; p++)
                {
                    if (padConnectedInMatch(p, pads[p]))
                    {
                        ep = static_cast<u8>(p);
                        s_net->exitVaultPort = ep;
                        break;
                    }
                }
            }
            u32 startBits = inMatchPad(pads[ep].m_controllerType).start;
            s_net->exitVaultCurBits = 0u;
            s_net->exitVaultPressBits = 0u;
            if (s_net->exitVaultPhase == 1u)
            {
                // Phase 1: wait cleanly for stOperatorInfoMelee + 0x11B quit (zero pause flash).
                // Keep re-asserting the quit bit on frames 0..4 in case an async transition overwrites it.
                if (s_net->exitVaultTimer <= 4u)
                {
                    gfScene* sc = currentScene();
                    if (sceneIs(sc, "scMelee"))
                    {
                        u8* info = reinterpret_cast<u8*>(wordAt(sc, kSceneInfoOff));
                        if (isRam(info))
                        {
                            info[kInfoEnabledOff] = static_cast<u8>((info[kInfoEnabledOff] & ~0x80u) | 0x20u);
                        }
                    }
                }
                swallowAllPads(pads);
                s_net->exitVaultTimer++;
                if (s_net->exitVaultTimer >= 45u)
                {
                    // Distant fallback: direct L+R+A+Start only if scMelee did not honor +0x11B.
                    s_net->exitVaultPhase = 2u;
                    s_net->exitVaultTimer = 0u;
                }
            }
            else if (s_net->exitVaultPhase == 2u)
            {
                u32 lras = kPadL | kPadR | kPadA | startBits;
                if (s_net->exitVaultTimer == 0u)
                {
                    s_net->exitVaultCurBits = lras;
                    s_net->exitVaultPressBits = lras;
                }
                else if (s_net->exitVaultTimer <= 6u)
                {
                    s_net->exitVaultCurBits = lras;
                }
                s_net->exitVaultTimer++;
                if (s_net->exitVaultTimer > 30u)
                {
                    s_net->exitVaultPhase = 1u;
                    s_net->exitVaultTimer = 0u;
                }
            }
            pads[ep].m_buttonsCurrentFrame.bits |= s_net->exitVaultCurBits;
            pads[ep].m_buttonsPressedThisFrame.bits |= s_net->exitVaultPressBits;
            if ((s_net->exitVaultCurBits & kPadL) != 0u) pads[ep].m_lTriggerAnalog = 255;
            if ((s_net->exitVaultCurBits & kPadR) != 0u) pads[ep].m_rTriggerAnalog = 255;
            // Mirror into m_lowPads (0x805BAD00) as well so Magus's input lag fix
            // (getPad -> m_lowPads) and stOperatorNoContest both observe the chord.
            if (ep < 4u && s_net->exitVaultCurBits != 0u)
            {
                gfPadStatus* low = reinterpret_cast<gfPadStatus*>(addrs::dol::kPadGcBuffers) + ep;
                low->m_buttonsCurrentFrame.bits |= s_net->exitVaultCurBits;
                low->m_buttonsPressedThisFrame.bits |= s_net->exitVaultPressBits;
                if ((s_net->exitVaultCurBits & kPadL) != 0u) low->m_lTriggerAnalog = 255;
                if ((s_net->exitVaultCurBits & kPadR) != 0u) low->m_rTriggerAnalog = 255;
            }
            return;
        }
        const gfPadStatus* brepLive = (core.sourceKind == kReplaySrcSdBrep) ? extra::brepPlayerLivePads() : NULL;
        const gfPadStatus* viewerPads = brepLive != NULL ? brepLive : pads;
        const bool brepSwapped = (brepLive != NULL);
        if (viewerPads != NULL)
        {
            u8 curMask = 0u;
            int exitPort = -1;
            for (int p = 0; p < iface::kPadCount; p++)
            {
                if (!padConnectedInMatch(p, viewerPads[p]))
                {
                    continue;
                }
                u32 ctype = static_cast<u32>(viewerPads[p].m_controllerType);
                u32 startBits = 0u;
                u32 held = livePadCurWithRawStart(p, viewerPads[p], startBits);
                if (quickExitChordHeld(ctype, held))
                {
                    u8 bit = static_cast<u8>(1u << p);
                    curMask |= bit;
                    if (s_net->quickExitReady && (s_net->quickExitPrevMask & bit) == 0u && exitPort < 0)
                    {
                        exitPort = p;
                    }
                }
            }
            s_net->quickExitPrevMask = curMask;
            s_net->quickExitReady = true;
            if (exitPort >= 0)
            {
                if (extra::replayMenuIsOpen())
                {
                    extra::replayMenuClose(false);
                }
                s_net->desyncWasOpen = false;
                core.modal.ownerPort = static_cast<u8>(exitPort);
                playMenuSound(kSoundBack);
                replayExitToVault();
                if (pads != NULL)
                {
                    swallowAllPads(pads);
                }
                return;
            }
        }
        if (core.modal.desyncOpen != 0u && pads != NULL)
        {
            setModalFreeze(true);
            u32 preBtns[iface::kPadCount];
            u32 curAll = 0u;
            bool up = false, dn = false, lt = false, rt = false, ok = false, bk = false;
            for (int p = 0; p < iface::kPadCount; p++)
            {
                if (!padConnectedInMatch(p, pads[p]))
                {
                    preBtns[p] = 0u;
                    continue;
                }
                u32 c = pads[p].m_buttonsCurrentFrame.bits;
                preBtns[p] = c;
                if (c != 0u)
                {
                    s_net->viewerControllerType = pads[p].m_controllerType;
                }
                if (pads[p].m_stickY > 40) c |= kPadDUp;
                else if (pads[p].m_stickY < -40) c |= kPadDDown;
                if (pads[p].m_stickX < -40) c |= kPadDLeft;
                else if (pads[p].m_stickX > 40) c |= kPadDRight;
                curAll |= c;
            }
            if (!s_net->desyncWasOpen)
            {
                s_net->desyncWasOpen = true;
                s_net->desyncPrevBtns = curAll;
                swallowAllPads(pads);
                return;
            }
            u32 edge = curAll & ~s_net->desyncPrevBtns;
            s_net->desyncPrevBtns = curAll;
            up = (edge & kPadDUp) != 0u;
            dn = (edge & kPadDDown) != 0u;
            lt = (edge & kPadDLeft) != 0u;
            rt = (edge & kPadDRight) != 0u;
            ok = (edge & kPadA) != 0u;
            bk = (edge & kPadB) != 0u;
            u8 prevCur = core.modal.desyncCursor;
            ReplayDesyncCmd dcmd = replayDesyncStep(core, up, dn, lt, rt, ok, bk);
            swallowAllPads(pads);
            if (dcmd == kReplayDesyncCmdContinue)
            {
                s_net->desyncWasOpen = false;
                s_net->swallowGameOnce = true;
                s_net->swallowFighterMask = 0xFFu;
                latchModalCloseRelease(preBtns, pads);
                setModalFreeze(core.phase == kReplayWatching && core.watchPaused != 0u);
                playMenuSound(kSoundConfirm);
            }
            else if (dcmd == kReplayDesyncCmdExit)
            {
                s_net->desyncWasOpen = false;
                playMenuSound(kSoundBack);
                replayExitToVault();
            }
            else if (core.modal.desyncCursor != prevCur)
            {
                playMenuSound(kSoundMove);
            }
            return;
        }
        s_net->desyncWasOpen = false;
        s_net->desyncPrevBtns = 0u;
        pollExternalBridge(match);
        FighterRef refs[kMaxFighters];
        int fighterCount = listFighters(refs, kMaxFighters);
        u8 occupiedMask = 0u;
        for (int i = 0; i < fighterCount; i++)
        {
            if (refs[i].playerNo >= 0 && refs[i].playerNo < kReplayMaxPlayers)
            {
                occupiedMask |= static_cast<u8>(1u << refs[i].playerNo);
            }
        }
        if (occupiedMask != 0u && (core.armedPlayer >= kReplayMaxPlayers || (occupiedMask & (1u << core.armedPlayer)) == 0u))
        {
            core.armedPlayer = replayFirstOccupiedPort(occupiedMask, fighterCount);
        }

        if (viewerPads != NULL)
        {
            u8 connMask = 0u;
            for (int p = 0; p < iface::kPadCount; p++)
            {
                if (padConnectedInMatch(p, viewerPads[p]))
                {
                    connMask |= static_cast<u8>(1u << p);
                }
            }
            s_net->connectedPortsMask = connMask;
            if (core.phase == kReplayActive && core.livePort < iface::kPadCount
                && padConnectedInMatch(core.livePort, viewerPads[core.livePort]))
            {
                s_net->viewerControllerType = viewerPads[core.livePort].m_controllerType;
            }
            else
            {
                bool sawActive = false;
                u8 firstConnType = s_net->viewerControllerType;
                bool haveConn = false;
                for (int p = 0; p < iface::kPadCount; p++)
                {
                    if (!padConnectedInMatch(p, viewerPads[p])) continue;
                    if (!haveConn)
                    {
                        firstConnType = viewerPads[p].m_controllerType;
                        haveConn = true;
                    }
                    if (viewerPads[p].m_buttonsCurrentFrame.bits != 0u)
                    {
                        s_net->viewerControllerType = viewerPads[p].m_controllerType;
                        sawActive = true;
                        break;
                    }
                }
                if (!sawActive && haveConn && s_net->viewerControllerType == 0u)
                {
                    s_net->viewerControllerType = firstConnType;
                }
            }
        }

        // Handle Start Takeover Pause Modal / Live Start Tap-vs-Hold first.
        stepPauseModal(pads, viewerPads, brepSwapped, match, fighterCount);
        if (core.modal.open != 0u)
        {
            return;
        }

        // Auto-mute choppy SFX during FF, Watch Pause, or silent burst; restore at 1x/Live/Modal.
        bool wantMute = (core.phase == kReplayPrerollBurst || core.phase == kReplayCaptureSlice
                         || s_net->seekBurstRemaining > 0u
                         || (core.phase == kReplayWatching
                             && (core.watchPaused != 0u || core.fastForwardMult > 1u || core.ffHoldActive != 0u)));
        setReplaySfxMuted(wantMute);
        tickReplaySfxRestore();

        u32 nowTick = OSGetTick();
        if (s_net->lastPassTick != 0u && s_net->ffBurstRan && s_net->lastFfSteps > 1u)
        {
            u32 deltaUs = static_cast<u32>((nowTick - s_net->lastPassTick) / 61u);
            if (deltaUs > 17500u && deltaUs < 100000u)
            {
                u32 perStep = deltaUs / s_net->lastFfSteps;
                s_net->avgSimUs = (s_net->avgSimUs * 3u + perStep) >> 2;
            }
            else if (deltaUs <= 17500u && s_net->avgSimUs > 2500u)
            {
                s_net->avgSimUs = (s_net->avgSimUs * 3u + 2500u) >> 2;
            }
        }
        s_net->lastPassTick = nowTick;

        if (main::settings().controls.replayTakeover == 0u)
        {
            abortPendingTakeoverTransition();
        }

        // Handle queued menu Take Over deferred while async SD/DVD I/O (e.g. settings save) finishes.
        if (s_net->pendingTakeoverTicks > 0u)
        {
            s_net->pendingTakeoverTicks--;
            if (!savestate::loadingFiles())
            {
                u8 tp = s_net->pendingTakeoverTarget;
                u8 lp = s_net->pendingTakeoverPort;
                s_net->pendingTakeoverTicks = 0u;
                replayTriggerTakeover(static_cast<int>(tp), static_cast<int>(lp),
                                      static_cast<ReplayOpponentMode>(core.opponentMode), match);
            }
        }

        if (core.phase == kReplayPrerollBurst)
        {
            bool stillPlaying = replayPlaybackActive(core);
            if (stillPlaying && match.running && !match.paused && core.prerollBurstRemaining > 0u)
            {
                core.prerollBurstRemaining =
                    static_cast<u16>(core.prerollBurstRemaining - runStepBurst(core.prerollBurstRemaining));
                return;
            }
            forgetPadFrames();
            core.phase = static_cast<u8>(kReplayPrerollCountdown);
            return;
        }

        if (core.phase == kReplayPrerollCountdown)
        {
            bool stillPlaying = replayPlaybackActive(core);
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
            bool stillPlaying = replayPlaybackActive(core);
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
                if (++s_net->captureTicks > 600u)
                {
                    TM_LOG("replay: Method B2 slice capture safety cap hit (%u frames captured)\n",
                           static_cast<unsigned>(core.slice.capturedFrames));
                    finishMethodB2SliceCapture(fighterCount);
                    return;
                }
                runStepBurst(static_cast<u32>(core.slice.maxFrames - core.slice.capturedFrames));
                return;
            }
            finishMethodB2SliceCapture(fighterCount);
            return;
        }

        if (core.phase == kReplayWatching && s_net->seekBurstRemaining > 0u && match.running && !match.paused)
        {
            bool stillPlaying = replayPlaybackActive(core);
            if (stillPlaying)
            {
                setModalFreeze(false);
                s_net->seekBurstRemaining =
                    static_cast<u16>(s_net->seekBurstRemaining - runStepBurst(s_net->seekBurstRemaining));
                s_net->seekBurstSync = true;
                if (core.sourceKind != kReplaySrcExternalBridge)
                {
                    core.watchFrame = curReplayFrame(core);
                }
                return;
            }
            s_net->seekBurstRemaining = 0u;
            forgetPadFrames();
            setModalFreeze(core.watchPaused != 0u);
        }

        if (core.phase == kReplayWatching && match.running && !match.paused && !savestate::loadingFiles())
        {
            bool steppedOne = (core.stepOneFrame != 0u);
            if (steppedOne)
            {
                core.stepOneFrame = 0u;
                setModalFreeze(true);
            }
            else
            {
                setModalFreeze(core.watchPaused != 0u);
            }
            u32 curFrame = curReplayFrame(core);
            if (core.sourceKind != kReplaySrcExternalBridge)
            {
                if (core.watchPaused == 0u || s_net->seekBurstSync)
                {
                    core.watchFrame = curFrame;
                    s_net->seekBurstSync = false;
                }
                else if (steppedOne)
                {
                    core.watchFrame++;
                }
            }
            if (core.watchPaused == 0u && (fighterCount == 2 || fighterCount == 3)
                && (core.keyframes.entries[0].valid != 0u || (curFrame & 7u) == 0u)
                && replayShouldCaptureKeyframe(core.keyframes, curFrame, kReplayKeyframeInterval))
            {
                u8 idx = core.keyframes.writeIdx % kReplayKeyframeCount;
                u8 slot = core.keyframes.entries[idx].savestateSlot;
                if (core.sourceKind == kReplaySrcSdBrep && extra::brepPlayerWatching())
                {
                    u32 kfOff = 0u, kfIdx = 0u;
                    if (extra::brepPlayerSaveCursor(kfOff, kfIdx) && savestate::captureDirect(slot))
                    {
                        s_net->brepKfFileOff[idx] = kfOff;
                        s_net->brepKfReplayIdx[idx] = kfIdx;
                        replayRecordKeyframe(core.keyframes, curFrame);
                        s_net->lastWatchCursorIdx = static_cast<int>(idx);
                    }
                }
                else if (core.sourceKind == kReplaySrcSqReplay)
                {
                    void* ipSwitch = *reinterpret_cast<void* const*>(addrs::dol::kIpSwitchPtr);
                    if (s_net->watchCursor != NULL && replayHeapEndAddr() != 0u && isRam(ipSwitch)
                        && savestate::captureDirect(slot) && captureReplayCursor(s_net->watchCursor[idx], curFrame))
                    {
                        replayRecordKeyframe(core.keyframes, curFrame);
                        s_net->lastWatchCursorIdx = static_cast<int>(idx);
                    }
                    else if (core.keyframes.entries[0].valid != 0u)
                    {
                        core.keyframes.lastCaptureFrame = curFrame > 0u ? curFrame : 1u;
                    }
                }
            }
            bool stillPlaying = replayPlaybackActive(core);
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
            u8 effMult = (core.watchPaused != 0u) ? 1u : (core.ffHoldActive != 0u ? 4u : core.fastForwardMult);
            bool localSource = (core.sourceKind == kReplaySrcSqReplay || core.sourceKind == kReplaySrcSdBrep);
            if (localSource
                && replayShouldClampFastForward(effMult, stillPlaying, ruleRunning, curFrame, core.totalFrames))
            {
                core.fastForwardMult = 1u;
                effMult = 1u;
            }
            if (localSource && effMult > 1u && stillPlaying && ruleRunning)
            {
                u32 steps = replayComputeFastForwardSteps(effMult, s_net->avgSimUs);
                forgetPadFrames();
                setStepBudget(steps);
                s_net->lastFfSteps = steps;
                s_net->ffBurstRan = true;
            }
            else if (s_net->ffBurstRan)
            {
                forgetPadFrames();
                s_net->lastFfSteps = 1u;
                s_net->avgSimUs = 2500u;
                s_net->ffBurstRan = false;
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
        if (core.phase == kReplayWatching && main::settings().controls.replayTakeover == 0)
        {
            // Pure vanilla viewing mode while Replay Takeover is toggled Off mid-replay.
            for (int p = 0; p < kReplayMaxPorts; p++)
            {
                core.prevButtons[p] = (p < iface::kPadCount && padConnectedInMatch(p, viewerPads[p]))
                                          ? viewerPads[p].m_buttonsCurrentFrame.bits
                                          : 0u;
            }
            core.ffHoldActive = 0u;
            return;
        }
        u32 btns[kReplayMaxPorts];
        u32 holds[kReplayMaxPorts];
        u8 ctypes[kReplayMaxPorts];
        bool conn[kReplayMaxPorts];
        for (int p = 0; p < kReplayMaxPorts; p++)
        {
            conn[p] = (p < iface::kPadCount) && padConnectedInMatch(p, viewerPads[p]);
            btns[p] = conn[p] ? (viewerPads[p].m_buttonsCurrentFrame.bits & ~s_net->closeReleaseMask[p]) : 0u;
            u32 ctype = conn[p] ? static_cast<u32>(viewerPads[p].m_controllerType) : 0u;
            ctypes[p] = static_cast<u8>(ctype);
            holds[p] = ctype == gfPadType::WIIMOTE ? static_cast<u32>(kReplayChordHoldWiimote)
                       : (ctype == gfPadType::NUNCHUK ? static_cast<u32>(kReplayChordHoldNunchuk)
                                                      : static_cast<u32>(kReplayChordHold));
        }
        u8 prevFfHold = core.ffHoldActive;
        int target = 0;
        int port = 0;
        ReplayAction act =
            replayPollChords(core, btns, conn, fighterCount, target, port, holds, occupiedMask, ctypes);
        if (core.phase == kReplayWatching)
        {
            if (!brepSwapped)
            {
                stripWatchPads(pads);
            }
            if (core.sourceKind == kReplaySrcExternalBridge && core.ffHoldActive != prevFfHold)
            {
                replay::ExternalReplayBridge* ext = activeBridge();
                if (ext != NULL)
                {
                    ext->fastForwardMult = core.ffHoldActive != 0u ? 4u : core.fastForwardMult;
                    sendBridgeCmd(ext, replay::kCmdSetSpeed);
                }
            }
        }
        if (act == kReplayActStepOneFrame && core.phase == kReplayWatching && core.watchPaused != 0u)
        {
            core.stepOneFrame = 1u;
            forgetPadFrames();
            setModalFreeze(false);
        }
        else if (act == kReplayActRetry && core.phase == kReplayActive)
        {
            if (port >= 0 && port < iface::kPadCount)
            {
                clearPadBits(pads[port], kPadDLeft);
            }
            triggerInstantRetry();
        }
        else if (act == kReplayActTakeover)
        {
            replayTriggerTakeover(target, port, static_cast<ReplayOpponentMode>(core.opponentMode), match);
        }
        else if (act == kReplayActCoopJoin && core.phase == kReplayActive)
        {
            if (replayCoopJoin(core, target, port))
            {
                if (core.isTeams != 0u && replayIsSameTeam(core, static_cast<int>(core.targetPlayer), target))
                {
                    core.coopPartnerPort = static_cast<u8>(port);
                }
                applyWiiTakeoverMulti(core, false);
                latchTakeoverActionButtons(port);
                playMenuSound(kSoundConfirm);
                TM_LOG("replay: co-op joined (P%d <- port %d, mask=0x%x)\n", target + 1, port + 1,
                       static_cast<unsigned>(core.targetMask));
            }
        }
        else if (act == kReplayActCyclePort)
        {
            core.armedPlayer = replayStepOccupiedPort(core.armedPlayer, occupiedMask, target < 0 ? -1 : 1, fighterCount);
            core.switchPopTimer = static_cast<u8>(kReplaySwitchPopFrames);
            playMenuSound(kSoundMove);
        }
        else if (act == kReplayActJumpPrevMarker || act == kReplayActJumpNextMarker)
        {
            u32 curF = core.pendingSeekTimer > 0u ? core.pendingSeekFrame : core.watchFrame;
            u32 destF = 0u;
            if (replayPlanMarkerJump(core.markers, curF, act == kReplayActJumpNextMarker ? 1 : -1, destF))
            {
                requestMarkerSeek(destF);
            }
        }
        else if (act == kReplayActTogglePlayPause)
        {
            core.watchPaused = core.watchPaused != 0u ? 0u : 1u;
            setModalFreeze(core.watchPaused != 0u);
            replaySetNotice(core, core.watchPaused != 0u ? kReplayNoticePaused : kReplayNoticePlaying);
            playMenuSound(kSoundConfirm);
        }
        else if (act == kReplayActToggleHud)
        {
            core.hudHidden = core.hudHidden != 0u ? 0u : 1u;
            if (core.hudHidden != 0u)
            {
                core.whisperTimer = static_cast<u8>(kReplayWhisperFrames);
            }
            playMenuSound(kSoundMove);
        }
        else if (act == kReplayActBookmark)
        {
            u32 f = curReplayFrame(core);
            replayRecordMarker(core.markers, f, kReplayMarkBookmark, core.armedPlayer);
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
                sendBridgeCmd(ext, replay::kCmdSetSpeed);
            }
            TM_LOG("replay: visual fast-forward %ux\n", static_cast<unsigned>(core.fastForwardMult));
        }
        else if (act == kReplayActCycleOppMode)
        {
            ReplayOpponentMode nm = replayCoreCycleOpponentMode(core, core.slice.capturedFrames > 0u
                                                                          || core.multiSliceMask != 0u);
            syncAiFlagsForMode(core);
            TM_LOG("replay: opponent mode -> %u\n", static_cast<unsigned>(nm));
        }
        else if (act == kReplayActReturnToWatch)
        {
            tryReturnToWatch();
        }
#endif
    }

    void replayMenuSetArmedPlayer(u8 playerNo)
    {
        if (s_net == NULL || playerNo >= kReplayMaxPlayers) return;
        s_net->core.armedPlayer = playerNo;
        s_net->core.switchPopTimer = static_cast<u8>(kReplaySwitchPopFrames);
    }

    void replayMenuActionTakeover(int targetPlayer, int ownerPort, const MatchState& match)
    {
        if (s_net == NULL) return;
#ifdef __MWERKS__
        s_net->menuActionCloseHandled = true;
        setModalFreeze(false);
        MatchState fresh = matchState();
        (void)match;
        s_net->core.modal.open = 0u;
        if (!replayTriggerTakeover(targetPlayer, ownerPort, static_cast<ReplayOpponentMode>(s_net->core.opponentMode),
                                   fresh)
            && savestate::loadingFiles())
        {
            s_net->pendingTakeoverTicks = 60u;
            s_net->pendingTakeoverTarget = static_cast<u8>(targetPlayer >= 0 ? targetPlayer : 0);
            s_net->pendingTakeoverPort = static_cast<u8>(ownerPort >= 0 ? ownerPort : 0);
        }
#else
        s_net->core.modal.open = 0u;
        replayTriggerTakeover(targetPlayer, ownerPort, static_cast<ReplayOpponentMode>(s_net->core.opponentMode),
                              match);
#endif
    }

    void replayMenuActionRetry()
    {
        if (s_net == NULL) return;
#ifdef __MWERKS__
        s_net->menuActionCloseHandled = true;
        setModalFreeze(false);
        triggerInstantRetry();
#endif
        s_net->core.modal.open = 0u;
    }

    void replayMenuActionReturnWatch()
    {
        if (s_net == NULL) return;
#ifdef __MWERKS__
        s_net->menuActionCloseHandled = true;
        setModalFreeze(false);
        tryReturnToWatch();
#endif
        s_net->core.modal.open = 0u;
    }

    bool replayCanReturnToWatch()
    {
        if (s_net == NULL || s_net->core.phase != kReplayActive)
        {
            return false;
        }
        const ReplayTakeoverCore& core = s_net->core;
        if (core.sourceKind == kReplaySrcExternalBridge)
        {
            return true;
        }
#ifdef __MWERKS__
        if (s_net->lastWatchCursorIdx < 0 || s_net->lastWatchCursorIdx >= kReplayKeyframeCount)
        {
            return false;
        }
        const ReplayKeyframeEntry& kf = core.keyframes.entries[s_net->lastWatchCursorIdx];
        if (kf.valid == 0u)
        {
            return false;
        }
        if (core.sourceKind == kReplaySrcSdBrep)
        {
            return s_net->brepKfFileOff[s_net->lastWatchCursorIdx] != 0u;
        }
        return s_net->watchCursor != NULL && s_net->watchCursor[s_net->lastWatchCursorIdx].valid != 0u;
#else
        for (int i = 0; i < kReplayKeyframeCount; i++)
        {
            if (core.keyframes.entries[i].valid != 0u)
            {
                return true;
            }
        }
        return false;
#endif
    }

    void replayApplyTakeoverControlsLive()
    {
#ifdef __MWERKS__
        if (s_net == NULL || s_net->core.phase != kReplayActive || s_net->suppressReapplyOnLoad)
        {
            return;
        }
        applyWiiTakeoverMulti(s_net->core, false);
#endif
    }

    void replayMenuActionBookmark()
    {
        if (s_net == NULL) return;
        ReplayTakeoverCore& core = s_net->core;
        core.modal.open = 0u;
#ifdef __MWERKS__
        u32 f = curReplayFrame(core);
        replayRecordMarker(core.markers, f, kReplayMarkBookmark,
                           core.phase == kReplayActive ? core.targetPlayer : core.armedPlayer);
        replaySetNotice(core, kReplayNoticeBookmarked);
#endif
    }

    void replayMenuActionExport()
    {
        if (s_net == NULL) return;
        s_net->core.modal.open = 0u;
#ifdef __MWERKS__
        s_net->menuActionCloseHandled = true;
        setModalFreeze(false);
#endif
        replayExportMoment();
    }

    void replayMenuActionVanillaPause()
    {
        if (s_net == NULL) return;
        ReplayTakeoverCore& core = s_net->core;
        core.modal.open = 0u;
#ifdef __MWERKS__
        bool allowPause = true;
        if (isRam(g_GameGlobal) && isRam(g_GameGlobal->m_modeMelee))
        {
            allowPause = g_GameGlobal->m_modeMelee->m_meleeInitData.m_allowPause;
        }
        if (!allowPause)
        {
            s_net->menuActionCloseHandled = true;
            setModalFreeze(core.phase == kReplayWatching && core.watchPaused != 0u);
            playMenuSound(kSoundError);
            return;
        }
        core.watchPaused = 0u;
        core.modal.vanillaPauseInject = 1u;
        s_net->menuActionCloseHandled = true;
        setModalFreeze(false);
#else
        core.watchPaused = 0u;
        core.modal.vanillaPauseInject = 1u;
#endif
    }

    bool replayMenuSyncSettings(u8 oppMode, u8 prerollFrames, u8 tryEndMode, u8 ffMult, bool takeoverOn)
    {
        if (s_net == NULL) return false;
        bool shouldClose = false;
        ReplayTakeoverCore& core = s_net->core;
        if (oppMode < kReplayOppModeCount && oppMode != core.opponentMode)
        {
            core.opponentMode = oppMode;
            core.slice.active = (core.sourceKind != kReplaySrcSdBrep && oppMode == kReplayOppReplaySlice
                                 && replaySliceValidForTarget(core, core.targetPlayer))
                                    ? 1u
                                    : 0u;
            if (core.slice.active != 0u)
            {
                core.slice.playCursor = 0u;
            }
#ifdef __MWERKS__
            if (core.phase == kReplayActive)
            {
                syncAiFlagsForMode(core);
            }
#endif
        }
        core.keyframes.prerollFrames = prerollFrames;
        if (tryEndMode < kReplayTryEndCount)
        {
            core.tryEndMode = tryEndMode;
        }
        if (ffMult != core.fastForwardMult && (ffMult == 1u || ffMult == 2u || ffMult == 4u || ffMult == 8u))
        {
            core.fastForwardMult = ffMult;
#ifdef __MWERKS__
            replay::ExternalReplayBridge* ext = activeBridge();
            if (ext != NULL)
            {
                ext->fastForwardMult = core.fastForwardMult;
                sendBridgeCmd(ext, replay::kCmdSetSpeed);
            }
#endif
        }
        u8 wantTk = takeoverOn ? 1u : 0u;
        if (main::settings().controls.replayTakeover != wantTk)
        {
            if (wantTk == 0u)
            {
                bool allowOff = true;
                if (core.phase == kReplayActive)
                {
#ifdef __MWERKS__
                    if (replayCanReturnToWatch())
                    {
                        allowOff = tryReturnToWatch();
                        if (allowOff)
                        {
                            s_net->menuActionCloseHandled = true;
                            setModalFreeze(false);
                            shouldClose = true;
                        }
                        else
                        {
                            playMenuSound(kSoundError);
                        }
                    }
#else
                    if (replayCanReturnToWatch())
                    {
                        returnToWatch(core.watchFrame);
                        shouldClose = true;
                    }
#endif
                }
                else if (core.phase == kReplayPrerollBurst || core.phase == kReplayPrerollCountdown
                         || core.phase == kReplayCaptureSlice)
                {
#ifdef __MWERKS__
                    abortPendingTakeoverTransition();
                    s_net->menuActionCloseHandled = true;
                    setModalFreeze(false);
#else
                    returnToWatch(core.watchFrame);
#endif
                    shouldClose = true;
                }
                if (allowOff)
                {
#ifdef __MWERKS__
                    s_net->pendingTakeoverTicks = 0u;
                    s_net->seekBurstRemaining = 0u;
                    s_net->seekBurstSync = false;
#endif
                    main::settings().controls.replayTakeover = 0u;
                    core.hudHidden = 1u;
                    core.whisperTimer = 0u;
                }
            }
            else
            {
                main::settings().controls.replayTakeover = 1u;
                core.hudHidden = 0u;
            }
        }
        return shouldClose;
    }

    void replayMenuSyncTeammate(u8 mateMode, u8 coopPort)
    {
        if (s_net == NULL) return;
        ReplayTakeoverCore& core = s_net->core;
        if (mateMode < kReplayMateModeCount)
        {
            core.teammateMode = mateMode;
        }
        core.coopPartnerPort = (coopPort < kReplayMaxPorts) ? coopPort : 0xFFu;
#ifdef __MWERKS__
        if (core.phase == kReplayActive && core.isTeams != 0u)
        {
            FighterRef refs[kMaxFighters];
            int n = listFighters(refs, kMaxFighters);
            u8 occ = collectOccupiedMask(refs, n);
            int mateP = replayFindTeammate(core, static_cast<int>(core.targetPlayer), occ);
            if (mateP >= 0)
            {
                replayCoopLeave(core, mateP);
                if (core.coopPartnerPort < kReplayMaxPorts && core.coopPartnerPort != core.livePort)
                {
                    if (replayCoopJoin(core, mateP, static_cast<int>(core.coopPartnerPort)))
                    {
                        latchTakeoverActionButtons(static_cast<int>(core.coopPartnerPort));
                    }
                    else
                    {
                        core.coopPartnerPort = 0xFFu;
                    }
                }
                applyWiiTakeoverMulti(core, false);
            }
        }
#endif
    }

    u8 replayConnectedPortsMask()
    {
#ifdef __MWERKS__
        return s_net != NULL ? s_net->connectedPortsMask : 0u;
#else
        return 0u;
#endif
    }
}
}
