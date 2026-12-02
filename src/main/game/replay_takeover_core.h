#pragma once

#include <string.h>
#include <types.h>

// Pure C++03 Replay Takeover Stage 1-3 state machine, stream cursor pack/verify,
// rolling pre-roll keyframe planner, Method B2 opponent replay-slice state
// machine, Wii/Classic + P3/P4 chords, and OSGetTick-throttled fast-forward
// planner (zero Brawl/Wii headers; compiled directly into host tests and extra).
namespace tm {
namespace game {
    enum ReplayPhase {
        kReplayOff = 0,
        kReplayWatching = 1,
        kReplayCaptureSlice = 2, // Method B2 silent burst capturing real opponent inputs
        kReplayActive = 3
    };

    enum ReplayOpponentMode {
        kReplayOppStand = 0,
        kReplayOppLabCpu = 1,
        kReplayOppGameAi = 2,
        kReplayOppReplaySlice = 3,
        kReplayOppModeCount = 4
    };

    enum ReplayRole {
        kReplayRoleNone = 0,
        kReplayRoleHuman = 1,
        kReplayRoleLabCpu = 2,
        kReplayRoleGameAi = 3,
        kReplayRoleStand = 4,
        kReplayRoleReplaySlice = 5
    };

    enum {
        kReplayMaxPlayers = 4,
        kReplayMaxPorts = 8,
        // GC button bits (gfPadButtons):
        //   L (0x40) + R (0x20) + D-Left (0x1)  -> Take Over P1
        //   L (0x40) + R (0x20) + D-Right (0x2) -> Take Over P2
        //   L (0x40) + R (0x20) + X (0x400)     -> Take Over P3 (3P/4P)
        //   L (0x40) + R (0x20) + Y (0x800)     -> Take Over P4 (4P)
        //   L (0x40) + R (0x20) + D-Up (0x8)    -> Cycle Opponent Mode (while active)
        //   L (0x40) + R (0x20) + Z (0x10)      -> Fast-Forward (watching) / Return-to-Watch (active)
        // Avoids L+R+D-Down (P+ Code Menu).
        kReplayChordHold = 0x0060u,
        kReplayChordP1 = 0x0001u,
        kReplayChordP2 = 0x0002u,
        kReplayChordDUp = 0x0008u,
        kReplayChordZ = 0x0010u,
        kReplayChordP3 = 0x0400u,
        kReplayChordP4 = 0x0800u,

        // Replay stream cursor snapshot byte counts (verified in P+ 3.2.1 mem1.bin):
        //   ipKeyRecorder (0x805BBFC0):         0x80 bytes (128 B)
        //   g_ipSwitch + 0x1C..+0x27:           0x0C bytes (12 B)
        //   Heaps::Replay->end - 0x404 tail:    0x404 bytes (1028 B)
        //   Total raw cursor state = 1,168 bytes.
        kReplayKeyRecBytes = 0x80u,
        kReplayIpSwitchTailBytes = 12u,
        kReplayScratchTailBytes = 0x404u,
        kReplayCursorRawBytes = kReplayKeyRecBytes + kReplayIpSwitchTailBytes + kReplayScratchTailBytes,
        kReplayCursorMagic = 0x52435552u, // "RCUR"

        // Rolling pre-roll keyframe & Method B2 slice defaults.
        kReplayKeyframeCount = 2,
        kReplayKeyframeInterval = 180u,  // capture rolling keyframe every 3 s while watching
        kReplayMaxPrerollFrames = 60u,   // 15f / 30f / 60f pre-roll choices
        kReplayDefaultSliceFrames = 180u, // 3 s opponent replay-slice capture
        kReplayMaxSliceFrames = 300u,    // 5 s max opponent replay-slice capture
        kReplayFastForwardMaxUs = 12000u // real-Wii 12 ms sim budget per presented frame
    };

    struct ReplayCursorSnapshot {
        u32 magic;
        u32 frame;
        u32 replayEndAddr;
        u8 valid;
        u8 pad[3];
        u8 keyRecorder[kReplayKeyRecBytes];
        u8 ipSwitchTail[kReplayIpSwitchTailBytes];
        u8 replayScratch[kReplayScratchTailBytes];
    };

    struct ReplayKeyframeEntry {
        u8 valid;
        u8 savestateSlot;
        u8 pad[2];
        u32 frame;
    };

    struct ReplayKeyframeRing {
        ReplayKeyframeEntry entries[kReplayKeyframeCount];
        u8 writeIdx;
        u8 prerollFrames; // 0, 15, 30, or 60
        u8 enabled;
        u8 pad;
        u32 lastCaptureFrame;
    };

    struct ReplaySliceState {
        u8 capturing;
        u8 active;
        u8 opponentPlayer;
        u8 handoffOnHit;
        u16 maxFrames;
        u16 capturedFrames;
        u16 playCursor;
        u16 pad;
    };

    struct ReplayTakeoverCore {
        u8 phase;
        u8 targetPlayer;
        u8 livePort;
        u8 opponentMode;
        u8 pendingSave;
        u8 fastForwardMult; // 1, 2, 4, or 8 while watching
        u8 watchSavestateSlot;
        u8 pad;
        u32 takeoverFrame;
        u32 watchFrame;
        u32 prevButtons[kReplayMaxPorts];
        ReplayKeyframeRing keyframes;
        ReplaySliceState slice;
    };

    enum ReplayAction {
        kReplayActNone = 0,
        kReplayActTakeover = 1,
        kReplayActCycleSpeed = 2,
        kReplayActCycleOppMode = 3,
        kReplayActReturnToWatch = 4
    };

    inline void replayCursorReset(ReplayCursorSnapshot& snap)
    {
        memset(&snap, 0, sizeof(snap));
    }

    inline bool replayCursorPack(ReplayCursorSnapshot& snap, u32 frame, u32 replayEndAddr,
                                 const void* keyRec, const void* ipSwitchTail, const void* replayScratch)
    {
        if (keyRec == NULL || ipSwitchTail == NULL || replayScratch == NULL || replayEndAddr < kReplayScratchTailBytes)
        {
            replayCursorReset(snap);
            return false;
        }
        snap.magic = kReplayCursorMagic;
        snap.frame = frame;
        snap.replayEndAddr = replayEndAddr;
        snap.valid = 1u;
        snap.pad[0] = snap.pad[1] = snap.pad[2] = 0u;
        memcpy(snap.keyRecorder, keyRec, kReplayKeyRecBytes);
        memcpy(snap.ipSwitchTail, ipSwitchTail, kReplayIpSwitchTailBytes);
        memcpy(snap.replayScratch, replayScratch, kReplayScratchTailBytes);
        return true;
    }

    inline bool replayCursorValidate(const ReplayCursorSnapshot& snap, u32 expectedReplayEndAddr)
    {
        return snap.valid != 0u && snap.magic == kReplayCursorMagic
               && snap.replayEndAddr == expectedReplayEndAddr && expectedReplayEndAddr >= kReplayScratchTailBytes;
    }

    inline void replayCoreReset(ReplayTakeoverCore& core, bool inSqReplay)
    {
        memset(&core, 0, sizeof(core));
        core.phase = inSqReplay ? static_cast<u8>(kReplayWatching) : static_cast<u8>(kReplayOff);
        core.opponentMode = static_cast<u8>(kReplayOppLabCpu);
        core.fastForwardMult = 1u;
        core.watchSavestateSlot = 1u;
        core.keyframes.entries[0].savestateSlot = 1u;
        core.keyframes.entries[1].savestateSlot = 2u;
        core.keyframes.prerollFrames = 30u;
        core.keyframes.enabled = 1u;
        core.slice.maxFrames = static_cast<u16>(kReplayDefaultSliceFrames);
        core.slice.handoffOnHit = 1u;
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
        if ((core.phase != kReplayWatching && core.phase != kReplayCaptureSlice) || targetPlayer < 0
            || targetPlayer >= kReplayMaxPlayers || livePort < 0 || livePort >= kReplayMaxPorts)
        {
            return false;
        }
        core.phase = static_cast<u8>(kReplayActive);
        core.targetPlayer = static_cast<u8>(targetPlayer);
        core.livePort = static_cast<u8>(livePort);
        core.opponentMode = static_cast<u8>(oppMode);
        core.takeoverFrame = frame;
        core.fastForwardMult = 1u;
        core.pendingSave = (fighterCount == 2 || fighterCount == 3) ? 1u : 0u;
        return true;
    }

    inline bool replayCoreReturnToWatch(ReplayTakeoverCore& core, u32 restoredWatchFrame)
    {
        if (core.phase != kReplayActive && core.phase != kReplayCaptureSlice)
        {
            return false;
        }
        core.phase = static_cast<u8>(kReplayWatching);
        core.watchFrame = restoredWatchFrame;
        core.pendingSave = 0u;
        core.fastForwardMult = 1u;
        core.slice.capturing = 0u;
        core.slice.active = 0u;
        core.slice.playCursor = 0u;
        return true;
    }

    inline ReplayOpponentMode replayCoreCycleOpponentMode(ReplayTakeoverCore& core, bool hasReplaySlice)
    {
        u8 next = static_cast<u8>((core.opponentMode + 1u) % kReplayOppModeCount);
        if (next == static_cast<u8>(kReplayOppReplaySlice) && !hasReplaySlice)
        {
            next = static_cast<u8>((next + 1u) % kReplayOppModeCount);
        }
        core.opponentMode = next;
        core.slice.active = (next == static_cast<u8>(kReplayOppReplaySlice) && hasReplaySlice) ? 1u : 0u;
        if (core.slice.active != 0u)
        {
            core.slice.playCursor = 0u;
        }
        return static_cast<ReplayOpponentMode>(core.opponentMode);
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
        if (core.opponentMode == kReplayOppReplaySlice && core.slice.active != 0u
            && playerNo == static_cast<int>(core.slice.opponentPlayer))
        {
            return kReplayRoleReplaySlice;
        }
        if (core.opponentMode == kReplayOppLabCpu || core.opponentMode == kReplayOppReplaySlice)
        {
            return kReplayRoleLabCpu;
        }
        if (core.opponentMode == kReplayOppGameAi)
        {
            return kReplayRoleGameAi;
        }
        return kReplayRoleStand;
    }

    // Savestates allowed after takeover in 2-fighter or 3-fighter replays.
    inline bool replaySavestateAllowed(const ReplayTakeoverCore& core, int fighterCount)
    {
        return core.phase == kReplayActive && (fighterCount == 2 || fighterCount == 3);
    }

    // Rolling pre-roll keyframe helpers (15f / 30f / 60f pre-roll before Takeover).
    inline bool replayShouldCaptureKeyframe(const ReplayKeyframeRing& ring, u32 curFrame, u32 interval)
    {
        if (ring.enabled == 0u || interval == 0u || curFrame < 60u)
        {
            return false;
        }
        if (ring.lastCaptureFrame == 0u)
        {
            return true;
        }
        return curFrame >= ring.lastCaptureFrame && (curFrame - ring.lastCaptureFrame) >= interval;
    }

    inline u8 replayRecordKeyframe(ReplayKeyframeRing& ring, u32 frame)
    {
        u8 idx = ring.writeIdx % kReplayKeyframeCount;
        ring.entries[idx].valid = 1u;
        ring.entries[idx].frame = frame;
        ring.lastCaptureFrame = frame;
        ring.writeIdx = static_cast<u8>((idx + 1u) % kReplayKeyframeCount);
        return ring.entries[idx].savestateSlot;
    }

    // Finds the newest valid keyframe at or before (curFrame - prerollFrames)
    // within `maxBurst` frames so pre-roll rewind can restore and burst forward.
    inline bool replayPlanPreroll(const ReplayKeyframeRing& ring, u32 curFrame, u32 prerollFrames,
                                  u32 maxBurst, u8& outSlot, u32& outBurstFrames)
    {
        outSlot = 0u;
        outBurstFrames = 0u;
        if (prerollFrames == 0u || curFrame <= prerollFrames)
        {
            return false;
        }
        u32 targetFrame = curFrame - prerollFrames;
        bool found = false;
        u32 bestFrame = 0u;
        u8 bestSlot = 0u;
        for (int i = 0; i < kReplayKeyframeCount; i++)
        {
            const ReplayKeyframeEntry& e = ring.entries[i];
            if (e.valid == 0u || e.frame > targetFrame)
            {
                continue;
            }
            u32 burst = targetFrame - e.frame;
            if (burst > maxBurst)
            {
                continue;
            }
            if (!found || e.frame > bestFrame)
            {
                found = true;
                bestFrame = e.frame;
                bestSlot = e.savestateSlot;
            }
        }
        if (!found)
        {
            return false;
        }
        outSlot = bestSlot;
        outBurstFrames = targetFrame - bestFrame;
        return true;
    }

    // Method B2 opponent replay-slice state machine.
    inline bool replaySliceBeginCapture(ReplayTakeoverCore& core, int targetPlayer, int livePort,
                                        int opponentPlayer, u16 maxFrames)
    {
        if (core.phase != kReplayWatching || targetPlayer < 0 || targetPlayer >= kReplayMaxPlayers
            || opponentPlayer < 0 || opponentPlayer >= kReplayMaxPlayers || opponentPlayer == targetPlayer
            || livePort < 0 || livePort >= kReplayMaxPorts)
        {
            return false;
        }
        u16 cap = maxFrames;
        if (cap == 0u)
        {
            cap = static_cast<u16>(kReplayDefaultSliceFrames);
        }
        if (cap > static_cast<u16>(kReplayMaxSliceFrames))
        {
            cap = static_cast<u16>(kReplayMaxSliceFrames);
        }
        core.phase = static_cast<u8>(kReplayCaptureSlice);
        core.targetPlayer = static_cast<u8>(targetPlayer);
        core.livePort = static_cast<u8>(livePort);
        core.opponentMode = static_cast<u8>(kReplayOppReplaySlice);
        core.slice.capturing = 1u;
        core.slice.active = 0u;
        core.slice.opponentPlayer = static_cast<u8>(opponentPlayer);
        core.slice.maxFrames = cap;
        core.slice.capturedFrames = 0u;
        core.slice.playCursor = 0u;
        return true;
    }

    // Advances capture by 1 frame. Returns true if this frame was accepted and
    // should be recorded by the caller (including the final maxFrames - 1 frame,
    // after which s.capturing transitions to 0 so subsequent calls return false).
    inline bool replaySliceRecordStep(ReplaySliceState& s, bool replayStillPlaying)
    {
        if (s.capturing == 0u)
        {
            return false;
        }
        if (!replayStillPlaying || s.capturedFrames >= s.maxFrames)
        {
            s.capturing = 0u;
            return false;
        }
        s.capturedFrames++;
        if (s.capturedFrames >= s.maxFrames)
        {
            s.capturing = 0u;
        }
        return true;
    }

    inline bool replaySliceStartPlayback(ReplayTakeoverCore& core)
    {
        if (core.slice.capturedFrames == 0u)
        {
            core.slice.active = 0u;
            core.opponentMode = static_cast<u8>(kReplayOppLabCpu);
            return false;
        }
        core.slice.capturing = 0u;
        core.slice.active = 1u;
        core.slice.playCursor = 0u;
        core.opponentMode = static_cast<u8>(kReplayOppReplaySlice);
        return true;
    }

    // Advances opponent replay-slice playback by 1 frame. Returns true and outputs
    // `outSlotFrame` while playing; returns false and hands off cleanly to Lab CPU
    // when the opponent is hit (if `handoffOnHit` is set) or the slice finishes.
    inline bool replaySliceAdvancePlayback(ReplayTakeoverCore& core, bool opponentHit, u16& outSlotFrame)
    {
        outSlotFrame = 0u;
        if (core.phase != kReplayActive || core.opponentMode != kReplayOppReplaySlice || core.slice.active == 0u)
        {
            return false;
        }
        if ((core.slice.handoffOnHit != 0u && opponentHit) || core.slice.playCursor >= core.slice.capturedFrames)
        {
            core.slice.active = 0u;
            core.opponentMode = static_cast<u8>(kReplayOppLabCpu);
            return false;
        }
        outSlotFrame = core.slice.playCursor++;
        return true;
    }

    // Dynamic OSGetTick-throttled visual fast-forward step planner (1x/2x/4x/8x).
    // Caps steps so total sim work stays <= kReplayFastForwardMaxUs (12 ms) on
    // real Wii hardware, preventing AX audio DMA underruns.
    inline u32 replayComputeFastForwardSteps(u8 desiredMult, u32 prevSingleSimUs, u32 budgetUs = kReplayFastForwardMaxUs)
    {
        u32 mult = desiredMult;
        if (mult <= 1u)
        {
            return 1u;
        }
        if (mult > 8u)
        {
            mult = 8u;
        }
        if (prevSingleSimUs == 0u || budgetUs == 0u)
        {
            return mult;
        }
        u32 maxSteps = budgetUs / prevSingleSimUs;
        if (maxSteps < 1u)
        {
            maxSteps = 1u;
        }
        return mult < maxSteps ? mult : maxSteps;
    }

    inline s32 replayStepBudgetForSteps(u32 steps)
    {
        return steps <= 1u ? 1 : (1 - 60 * static_cast<s32>(steps - 1u));
    }

    inline u8 replayCycleFastForward(u8 cur)
    {
        if (cur < 2u) return 2u;
        if (cur < 4u) return 4u;
        if (cur < 8u) return 8u;
        return 1u;
    }

    // Edge-triggered chord detector supporting GC (ports 0..3) and Wii/Classic
    // (ports 4..7), P1..P4 target selection, Watching fast-forward toggle, and
    // Active opponent-mode cycling / Return-to-Watch.
    inline ReplayAction replayPollChords(ReplayTakeoverCore& core, const u32 portButtons[kReplayMaxPorts],
                                         const bool portConnected[kReplayMaxPorts], int fighterCount,
                                         int& outTargetPlayer, int& outLivePort)
    {
        ReplayAction action = kReplayActNone;
        for (int port = 0; port < kReplayMaxPorts; port++)
        {
            u32 cur = portConnected[port] ? portButtons[port] : 0u;
            u32 prev = core.prevButtons[port];
            core.prevButtons[port] = cur;
            if (action != kReplayActNone || !portConnected[port])
            {
                continue;
            }
            if ((cur & kReplayChordHold) != kReplayChordHold)
            {
                continue;
            }
            u32 pressed = cur & ~prev;
            if (core.phase == kReplayWatching)
            {
                if ((pressed & kReplayChordP1) != 0u)
                {
                    outTargetPlayer = 0;
                    outLivePort = port;
                    action = kReplayActTakeover;
                }
                else if ((pressed & kReplayChordP2) != 0u && fighterCount >= 2)
                {
                    outTargetPlayer = 1;
                    outLivePort = port;
                    action = kReplayActTakeover;
                }
                else if ((pressed & kReplayChordP3) != 0u && fighterCount >= 3)
                {
                    outTargetPlayer = 2;
                    outLivePort = port;
                    action = kReplayActTakeover;
                }
                else if ((pressed & kReplayChordP4) != 0u && fighterCount >= 4)
                {
                    outTargetPlayer = 3;
                    outLivePort = port;
                    action = kReplayActTakeover;
                }
                else if ((pressed & kReplayChordZ) != 0u)
                {
                    outLivePort = port;
                    action = kReplayActCycleSpeed;
                }
            }
            else if (core.phase == kReplayActive && port == static_cast<int>(core.livePort))
            {
                if ((pressed & kReplayChordDUp) != 0u)
                {
                    action = kReplayActCycleOppMode;
                }
                else if ((pressed & kReplayChordZ) != 0u)
                {
                    action = kReplayActReturnToWatch;
                }
            }
        }
        return action;
    }

    // Backwards-compatible wrapper used by Stage 1 tests.
    inline bool replayCheckTriggerChord(ReplayTakeoverCore& core, const u32 portButtons[kReplayMaxPorts],
                                        const bool portConnected[kReplayMaxPorts], int& outTargetPlayer,
                                        int& outLivePort)
    {
        return replayPollChords(core, portButtons, portConnected, 2, outTargetPlayer, outLivePort)
               == kReplayActTakeover;
    }
}
}
