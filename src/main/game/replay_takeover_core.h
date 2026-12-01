#pragma once

#include <types.h>

// Pure C++03 Replay Takeover state machine, pad-rebind math, and safety gates
// (zero Brawl/Wii headers; compiled directly into host tests and main module).
namespace tm {
namespace game {
    enum ReplayPhase {
        kReplayOff = 0,
        kReplayWatching = 1,
        kReplayActive = 2
    };

    enum ReplayOpponentMode {
        kReplayOppStand = 0,
        kReplayOppLabCpu = 1,
        kReplayOppGameAi = 2
    };

    enum ReplayRole {
        kReplayRoleNone = 0,
        kReplayRoleHuman = 1,
        kReplayRoleLabCpu = 2,
        kReplayRoleGameAi = 3,
        kReplayRoleStand = 4
    };

    enum {
        kReplayMaxPlayers = 4,
        kReplayMaxPorts = 8,
        // GC button bits (gfPadButtons): L(0x40) + R(0x20) + D-Left(0x1) / D-Right(0x2).
        // Avoids L+R+D-Down (P+ Code Menu) and L+R+D-Up (debug chords).
        kReplayChordHold = 0x0060u,
        kReplayChordP1 = 0x0001u,
        kReplayChordP2 = 0x0002u
    };

    struct ReplayTakeoverCore {
        u8 phase;
        u8 targetPlayer;
        u8 livePort;
        u8 opponentMode;
        u8 pendingSave;
        u8 pad[3];
        u32 takeoverFrame;
        u32 prevButtons[kReplayMaxPorts];
    };

    inline void replayCoreReset(ReplayTakeoverCore& core, bool inSqReplay)
    {
        core.phase = inSqReplay ? static_cast<u8>(kReplayWatching) : static_cast<u8>(kReplayOff);
        core.targetPlayer = 0;
        core.livePort = 0;
        core.opponentMode = static_cast<u8>(kReplayOppLabCpu);
        core.pendingSave = 0;
        core.pad[0] = core.pad[1] = core.pad[2] = 0;
        core.takeoverFrame = 0;
        for (int i = 0; i < kReplayMaxPorts; i++)
        {
            core.prevButtons[i] = 0;
        }
    }

    // Strict preconditions before switching from Passive Watching to Active Takeover:
    // match must be running (past Ready...GO! and Fit*Entry.pac), unpaused,
    // no async file loads active, and valid target/port indices.
    inline bool replayCanTakeover(const ReplayTakeoverCore& core, bool matchRunning, bool matchPaused,
                                  bool loadingFiles, int fighterCount, int targetPlayer, int livePort)
    {
        if (core.phase != kReplayWatching)
        {
            return false;
        }
        if (!matchRunning || matchPaused || loadingFiles || fighterCount < 2)
        {
            return false;
        }
        if (targetPlayer < 0 || targetPlayer >= kReplayMaxPlayers)
        {
            return false;
        }
        if (livePort < 0 || livePort >= kReplayMaxPorts)
        {
            return false;
        }
        return true;
    }

    // Computes ipPadConfig +0xB5..+0xB8 (player->port) and +0x18C..+0x1A8
    // (reverse port->player) so a single physical controller on `livePort`
    // controls `targetPlayer` cleanly with zero bleed onto other fighters.
    inline void replayComputePadMap(int targetPlayer, int livePort, u8 outPlayerToPort[kReplayMaxPlayers],
                                    s32 outPortToPlayer[kReplayMaxPorts])
    {
        for (int p = 0; p < kReplayMaxPlayers; p++)
        {
            outPlayerToPort[p] = (p == targetPlayer && livePort >= 0 && livePort < kReplayMaxPorts)
                                     ? static_cast<u8>(livePort)
                                     : static_cast<u8>(0xFFu);
        }
        for (int port = 0; port < kReplayMaxPorts; port++)
        {
            outPortToPlayer[port] = (port == livePort && targetPlayer >= 0 && targetPlayer < kReplayMaxPlayers)
                                        ? static_cast<s32>(targetPlayer)
                                        : -1;
        }
    }

    inline bool replayCoreActivate(ReplayTakeoverCore& core, int targetPlayer, int livePort,
                                   ReplayOpponentMode oppMode, u32 frame, int fighterCount)
    {
        if (core.phase != kReplayWatching || targetPlayer < 0 || targetPlayer >= kReplayMaxPlayers || livePort < 0
            || livePort >= kReplayMaxPorts)
        {
            return false;
        }
        core.phase = static_cast<u8>(kReplayActive);
        core.targetPlayer = static_cast<u8>(targetPlayer);
        core.livePort = static_cast<u8>(livePort);
        core.opponentMode = static_cast<u8>(oppMode);
        core.takeoverFrame = frame;
        core.pendingSave = (fighterCount == 2) ? 1u : 0u;
        return true;
    }

    inline ReplayRole replayRoleForPlayer(const ReplayTakeoverCore& core, int playerNo)
    {
        if (core.phase != kReplayActive || playerNo < 0 || playerNo >= kReplayMaxPlayers)
        {
            return kReplayRoleNone;
        }
        if (playerNo == static_cast<int>(core.targetPlayer))
        {
            return kReplayRoleHuman;
        }
        if (core.opponentMode == kReplayOppLabCpu)
        {
            return kReplayRoleLabCpu;
        }
        if (core.opponentMode == kReplayOppGameAi)
        {
            return kReplayRoleGameAi;
        }
        return kReplayRoleStand;
    }

    // 1v1 savestates (Fighter3/4Resource) are permitted only after takeover in 2-fighter replays.
    inline bool replaySavestateAllowed(const ReplayTakeoverCore& core, int fighterCount)
    {
        return core.phase == kReplayActive && fighterCount == 2;
    }

    // Edge-triggered chord detector for headless Stage 1 takeover:
    // L + R + D-Pad Left -> fighter 0, L + R + D-Pad Right -> fighter 1 (from any connected GC port).
    inline bool replayCheckTriggerChord(ReplayTakeoverCore& core, const u32 portButtons[kReplayMaxPorts],
                                        const bool portConnected[kReplayMaxPorts], int& outTargetPlayer,
                                        int& outLivePort)
    {
        bool fired = false;
        for (int port = 0; port < kReplayMaxPorts; port++)
        {
            u32 cur = portConnected[port] ? portButtons[port] : 0u;
            u32 prev = core.prevButtons[port];
            core.prevButtons[port] = cur;
            if (fired || core.phase != kReplayWatching || !portConnected[port])
            {
                continue;
            }
            if ((cur & kReplayChordHold) != kReplayChordHold)
            {
                continue;
            }
            u32 pressed = cur & ~prev;
            if ((pressed & kReplayChordP1) != 0u)
            {
                outTargetPlayer = 0;
                outLivePort = port;
                fired = true;
            }
            else if ((pressed & kReplayChordP2) != 0u)
            {
                outTargetPlayer = 1;
                outLivePort = port;
                fired = true;
            }
        }
        return fired;
    }
}
}
