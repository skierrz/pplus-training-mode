#include "main/game/replay_takeover.h"

#ifdef __MWERKS__
#include <ai/ai_mgr.h>
#include <ft/ft_entry.h>
#include <ft/ft_entry_manager.h>
#include <gf/gf_pad_status.h>
#include <gf/gf_scene.h>
#endif

#include "main/game/fighters.h"
#include "main/savestate/savestate.h"
#include "shared/game/mem.h"
#include "shared/game/scene.h"
#include "shared/interface.h"
#include "shared/log.h"
#include "shared/pplus_addrs.h"

namespace tm {
namespace game {
    enum {
        kIpSwitchFlagsOff = 0x24u,
        kIpSwitchReplayMask = 0x90u, // armed (0x80) | paused (0x10)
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
        kInfoReplayFlagOff = 0xC0u
    };

    static ReplayTakeoverCore s_core;
#ifdef __MWERKS__
    static bool s_padCfgSaved = false;
    static u8 s_savedPlayerToPort[kReplayMaxPlayers];
    static s32 s_savedPortToPlayer[kReplayMaxPorts];

    static void restorePadConfigIfSaved()
    {
        if (!s_padCfgSaved)
        {
            return;
        }
        u8* padCfg = *reinterpret_cast<u8* const*>(addrs::dol::kIpPadConfigPtr);
        if (isRam(padCfg))
        {
            for (int p = 0; p < kReplayMaxPlayers; p++)
            {
                padCfg[kPadCfgPlayerPortsOff + p] = s_savedPlayerToPort[p];
            }
            s32* rev = reinterpret_cast<s32*>(padCfg + kPadCfgRevMapOff);
            for (int port = 0; port < kReplayMaxPorts; port++)
            {
                rev[port] = s_savedPortToPlayer[port];
            }
        }
        s_padCfgSaved = false;
    }
#endif

    void replayAttach(bool inSqReplay)
    {
#ifdef __MWERKS__
        s_padCfgSaved = false;
#endif
        replayCoreReset(s_core, inSqReplay);
        if (inSqReplay)
        {
            TM_LOG("replay: passive watch attached (sqReplay)\n");
        }
    }

    void replayDetach()
    {
#ifdef __MWERKS__
        restorePadConfigIfSaved();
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
            s32* rev = reinterpret_cast<s32*>(padCfg + kPadCfgRevMapOff);
            if (!s_padCfgSaved)
            {
                for (int p = 0; p < kReplayMaxPlayers; p++)
                {
                    s_savedPlayerToPort[p] = padCfg[kPadCfgPlayerPortsOff + p];
                }
                for (int port = 0; port < kReplayMaxPorts; port++)
                {
                    s_savedPortToPlayer[port] = rev[port];
                }
                s_padCfgSaved = true;
            }
            for (int p = 0; p < kReplayMaxPlayers; p++)
            {
                padCfg[kPadCfgPlayerPortsOff + p] = p2port[p];
            }
            for (int port = 0; port < kReplayMaxPorts; port++)
            {
                rev[port] = port2p[port];
            }
        }

        // 3. Rebind each fighter's 32-bit aiInput+0x08 (m_contNo), +0x28 (m_humanPadFlag),
        //    and g_aiMgr+0x84+slot.
        ftEntryManager* entries = g_ftEntryManager;
        u8* aiMgr = reinterpret_cast<u8*>(g_aiMgr);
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
                if (isRam(aiMgr) && ent->m_slotIndex >= 0 && ent->m_slotIndex < 8)
                {
                    u8 aiOn = (!isTarget && oppMode == kReplayOppGameAi) ? 1u : 0u;
                    aiMgr[kAiMgrFlagsOff + ent->m_slotIndex] = aiOn;
                }
            }
        }

        // 4. Suppress stock/time match-end and disarm PauseDelayRequest replay bit.
        suppressReplayMatchEnd();
        return true;
    }
#endif

    bool replayTriggerTakeover(int targetPlayer, int livePort, ReplayOpponentMode oppMode, const MatchState& match)
    {
        FighterRef refs[kMaxFighters];
        int fighterCount = listFighters(refs, kMaxFighters);
        if (!replayCanTakeover(s_core, match.running, match.paused, savestate::loadingFiles(), fighterCount,
                               targetPlayer, livePort))
        {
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
        if (!applyWiiHandover(targetPlayer, livePort, oppMode))
        {
            return false;
        }
        u32 frame = *reinterpret_cast<const u32*>(addrs::dol::kGameFrameCounter);
#else
        u32 frame = 0;
#endif
        if (!replayCoreActivate(s_core, targetPlayer, livePort, oppMode, frame, fighterCount))
        {
            return false;
        }
        TM_LOG("replay: takeover active (P%d <- port %d, opp=%u, fighters=%d, frame=%u)\n", targetPlayer + 1,
               livePort + 1, static_cast<unsigned>(oppMode), fighterCount, frame);
        return true;
    }

    void replayStepPads(u32 phase, gfPadStatus* pads, const MatchState& match)
    {
        if (s_core.phase == kReplayOff || phase != iface::kPadsSystem)
        {
            return;
        }
        if (s_core.phase == kReplayActive)
        {
#ifdef __MWERKS__
            suppressReplayMatchEnd();
#endif
            if (s_core.pendingSave != 0u && match.running && !match.paused && !savestate::loadingFiles())
            {
                s_core.pendingSave = 0u;
                savestate::requestSave();
            }
            return;
        }
#ifdef __MWERKS__
        if (!isRam(pads) || !match.running || match.paused)
        {
            return;
        }
        u32 buttons[kReplayMaxPorts];
        bool connected[kReplayMaxPorts];
        for (int port = 0; port < kReplayMaxPorts; port++)
        {
            // Raw GC chord mask (L+R+D-Left/Right = 0x0060 + 0x0001/0x0002) applies to GC ports 0..3 only.
            connected[port] = (port < 4) && (pads[port].m_error == gfPadError::NONE);
            buttons[port] = connected[port] ? pads[port].m_buttonsCurrentFrame.bits : 0u;
        }
        int slotChoice = 0;
        int livePort = 0;
        if (replayCheckTriggerChord(s_core, buttons, connected, slotChoice, livePort))
        {
            FighterRef refs[kMaxFighters];
            int fighterCount = listFighters(refs, kMaxFighters);
            if (slotChoice >= 0 && slotChoice < fighterCount)
            {
                replayTriggerTakeover(refs[slotChoice].playerNo, livePort, kReplayOppLabCpu, match);
            }
        }
#else
        (void)pads;
#endif
    }
}
}
