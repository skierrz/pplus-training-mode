#pragma once

#include <string.h>
#include <types.h>

// Pure C++03 Replay Takeover state machine: unified multi-source backend
// (native sqReplay Vault + ExternalReplayBridge TMRB for Brawl Online .brep /
// Brawlback), 1,168 B stream cursor pack/verify, rolling pre-roll keyframes +
// pre-roll countdown, Method B2 opponent replay-slice capture & playback,
// auto stock/heavy-hit event markers + 1-tap bookmarks, discoverable Pause
// Modal state machine, and OSGetTick-throttled 2x-8x visual fast-forward.
// Zero Brawl/Wii headers; compiled directly into host tests and extra.
namespace tm {
namespace game {
    enum ReplayPhase {
        kReplayOff = 0,
        kReplayWatching = 1,
        kReplayCaptureSlice = 2,     // Method B2 silent burst capturing real opponent inputs
        kReplayActive = 3,           // Live Takeover active
        kReplayPrerollBurst = 4,     // Silent burst from keyframe to (target - preroll)
        kReplayPrerollCountdown = 5  // Live 1x visual pre-roll lead-in before takeover
    };

    enum ReplaySourceKind {
        kReplaySrcNone = 0,
        kReplaySrcSqReplay = 1,
        kReplaySrcExternalBridge = 2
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

    enum ReplayMarkerKind {
        kReplayMarkNone = 0,
        kReplayMarkStock = 1,    // Crimson: auto-detected stock loss
        kReplayMarkHeavyHit = 2, // Amber: auto-detected >= 12% single-hit delta
        kReplayMarkBookmark = 3, // Gold: 1-tap user bookmark
        kReplayMarkTakeover = 4  // Cyan/Gold: takeover anchor frame
    };

    enum ReplayNoticeKind {
        kReplayNoticeNone = 0,
        kReplayNoticeBookmarked = 1,
        kReplayNoticeExported = 2,
        kReplayNoticeExportFail = 3,
        kReplayNoticeReturned = 4,
        kReplayNoticeTakeover = 5,
        kReplayNoticeNoKeyframe = 6
    };

    enum ReplayModalRow {
        kReplayRowTakeoverP1 = 0,
        kReplayRowTakeoverP2 = 1,
        kReplayRowOpponent = 2,
        kReplayRowPreroll = 3,
        kReplayRowSpeed = 4,
        kReplayRowBookmark = 5,
        kReplayRowReturnWatch = 6,
        kReplayRowExportMoment = 7,
        kReplayRowVanillaPause = 8,
        kReplayModalRowCount = 9
    };

    enum ReplayModalCmd {
        kReplayModalCmdNone = 0,
        kReplayModalCmdClose = 1,
        kReplayModalCmdTakeoverP1 = 2,
        kReplayModalCmdTakeoverP2 = 3,
        kReplayModalCmdOpponentChanged = 4,
        kReplayModalCmdSpeedChanged = 5,
        kReplayModalCmdBookmark = 6,
        kReplayModalCmdReturnWatch = 7,
        kReplayModalCmdExportMoment = 8,
        kReplayModalCmdVanillaPause = 9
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
        kReplayKeyframeInterval = 180u,   // capture rolling keyframe every 3 s while watching
        kReplayMaxPrerollFrames = 60u,    // 0 / 15f / 30f / 60f pre-roll choices
        kReplayDefaultSliceFrames = 180u, // 3 s opponent replay-slice capture
        kReplayMaxSliceFrames = 300u,     // 5 s max opponent replay-slice capture
        kReplayFastForwardMaxUs = 12000u, // real-Wii 12 ms sim budget per presented frame
        kReplayMaxMarkers = 16,
        kReplayHeavyHitDelta = 12,        // >= 12% damage delta emits amber event marker
        kReplayEventCooldown = 20u,
        kReplayNoticeDuration = 120u      // 2.0 s subtle status toast on timeline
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

    struct ReplayMarker {
        u32 frame;
        u8 kind;
        u8 playerNo;
        u8 slot;
        u8 pad;
    };

    struct ReplayMarkerRing {
        ReplayMarker items[kReplayMaxMarkers];
        u8 count;
        u8 writeIdx;
        u8 bookmarkCount;
        u8 eventInit;
        u8 prevStocks[kReplayMaxPlayers];
        u16 prevPercent[kReplayMaxPlayers];
        u32 lastHeavyFrame[kReplayMaxPlayers];
    };

    struct ReplayModalState {
        u8 open;
        u8 cursor;
        u8 ownerPort;
        u8 vanillaPauseInject;
        u8 noticeKind;
        u8 noticeTimer;
        u8 pad[2];
    };

    struct ReplayTakeoverCore {
        u8 phase;
        u8 targetPlayer;
        u8 livePort;
        u8 opponentMode;
        u8 pendingSave;
        u8 fastForwardMult; // 1, 2, 4, or 8 while watching
        u8 watchSavestateSlot;
        u8 sourceKind;      // ReplaySourceKind
        u8 extSourceSubKind;
        u8 prerollTargetPlayer;
        u8 prerollLivePort;
        u8 prerollOppMode;
        u16 prerollBurstRemaining;
        u16 prerollCountdown;
        u32 takeoverFrame;
        u32 watchFrame;
        u32 totalFrames; // 0 if unknown (sqReplay grows dynamically)
        u32 watchTicks;
        u32 prevButtons[kReplayMaxPorts];
        ReplayKeyframeRing keyframes;
        ReplaySliceState slice;
        ReplayMarkerRing markers;
        ReplayModalState modal;
    };

    enum ReplayAction {
        kReplayActNone = 0,
        kReplayActTakeover = 1,
        kReplayActCycleSpeed = 2,
        kReplayActCycleOppMode = 3,
        kReplayActReturnToWatch = 4,
        kReplayActBookmark = 5
    };

    static inline void replayCursorReset(ReplayCursorSnapshot& snap)
    {
        memset(&snap, 0, sizeof(snap));
    }

    static inline bool replayCursorPack(ReplayCursorSnapshot& snap, u32 frame, u32 replayEndAddr,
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

    static inline bool replayCursorValidate(const ReplayCursorSnapshot& snap, u32 expectedReplayEndAddr)
    {
        return snap.valid != 0u && snap.magic == kReplayCursorMagic
               && snap.replayEndAddr == expectedReplayEndAddr && expectedReplayEndAddr >= kReplayScratchTailBytes;
    }

    static inline void replayCoreReset(ReplayTakeoverCore& core, bool inSession,
                                       ReplaySourceKind src = kReplaySrcSqReplay)
    {
        memset(&core, 0, sizeof(core));
        core.phase = inSession ? static_cast<u8>(kReplayWatching) : static_cast<u8>(kReplayOff);
        core.sourceKind = inSession ? static_cast<u8>(src) : static_cast<u8>(kReplaySrcNone);
        core.opponentMode = static_cast<u8>(kReplayOppReplaySlice);
        core.fastForwardMult = 1u;
        core.watchSavestateSlot = 1u;
        core.keyframes.entries[0].savestateSlot = 1u;
        core.keyframes.entries[1].savestateSlot = 2u;
        core.keyframes.prerollFrames = 30u;
        core.keyframes.enabled = 1u;
        core.slice.maxFrames = static_cast<u16>(kReplayDefaultSliceFrames);
        core.slice.handoffOnHit = 1u;
    }

    static inline void replaySetNotice(ReplayTakeoverCore& core, ReplayNoticeKind kind)
    {
        core.modal.noticeKind = static_cast<u8>(kind);
        core.modal.noticeTimer = (kind != kReplayNoticeNone) ? static_cast<u8>(kReplayNoticeDuration) : 0u;
    }

    static inline void replayTickNotice(ReplayTakeoverCore& core)
    {
        if (core.modal.noticeTimer > 0u)
        {
            core.modal.noticeTimer--;
            if (core.modal.noticeTimer == 0u)
            {
                core.modal.noticeKind = static_cast<u8>(kReplayNoticeNone);
            }
        }
    }

    static inline bool replayRecordMarker(ReplayMarkerRing& ring, u32 frame, ReplayMarkerKind kind,
                                          u8 playerNo, u8 slot = 0u)
    {
        if (kind == kReplayMarkNone)
        {
            return false;
        }
        if (kind == kReplayMarkHeavyHit && playerNo < kReplayMaxPlayers)
        {
            if (ring.lastHeavyFrame[playerNo] != 0u && frame >= ring.lastHeavyFrame[playerNo]
                && (frame - ring.lastHeavyFrame[playerNo]) < kReplayEventCooldown)
            {
                return false;
            }
            ring.lastHeavyFrame[playerNo] = frame;
        }
        u8 idx = static_cast<u8>(ring.writeIdx % kReplayMaxMarkers);
        ring.items[idx].frame = frame;
        ring.items[idx].kind = static_cast<u8>(kind);
        ring.items[idx].playerNo = playerNo;
        ring.items[idx].slot = slot;
        ring.items[idx].pad = 0u;
        ring.writeIdx = static_cast<u8>((idx + 1u) % kReplayMaxMarkers);
        if (ring.count < kReplayMaxMarkers)
        {
            ring.count++;
        }
        if (kind == kReplayMarkBookmark && ring.bookmarkCount < 99u)
        {
            ring.bookmarkCount++;
        }
        return true;
    }

    // Passive event detector run during watching (zero game mutations).
    static inline void replayDetectEvents(ReplayTakeoverCore& core, u32 frame, const u8 stocks[kReplayMaxPlayers],
                                          const u16 percents[kReplayMaxPlayers], int fighterCount)
    {
        if (fighterCount <= 0)
        {
            return;
        }
        if (fighterCount > kReplayMaxPlayers)
        {
            fighterCount = kReplayMaxPlayers;
        }
        ReplayMarkerRing& r = core.markers;
        if (r.eventInit == 0u)
        {
            for (int i = 0; i < fighterCount; i++)
            {
                r.prevStocks[i] = stocks[i];
                r.prevPercent[i] = percents[i];
            }
            r.eventInit = 1u;
            return;
        }
        for (int i = 0; i < fighterCount; i++)
        {
            if (stocks[i] < r.prevStocks[i])
            {
                replayRecordMarker(r, frame, kReplayMarkStock, static_cast<u8>(i));
            }
            else if (percents[i] >= r.prevPercent[i] + kReplayHeavyHitDelta)
            {
                replayRecordMarker(r, frame, kReplayMarkHeavyHit, static_cast<u8>(i));
            }
            r.prevStocks[i] = stocks[i];
            r.prevPercent[i] = percents[i];
        }
    }

    static inline u8 replayCyclePreroll(u8 cur, int delta)
    {
        int idx = 0;
        if (cur >= 60u) idx = 3;
        else if (cur >= 30u) idx = 2;
        else if (cur >= 15u) idx = 1;
        idx += delta;
        if (idx < 0) idx = 3;
        else if (idx > 3) idx = 0;
        if (idx == 1) return 15u;
        if (idx == 2) return 30u;
        if (idx == 3) return 60u;
        return 0u;
    }

    // Strict preconditions before switching from Passive Watching / Pre-Roll to Active Takeover.
    static inline bool replayCanTakeover(const ReplayTakeoverCore& core, bool matchRunning, bool matchPaused,
                                         bool loadingFiles, int fighterCount, int targetPlayer, int livePort)
    {
        if (core.phase != kReplayWatching && core.phase != kReplayPrerollCountdown)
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

    // Allows switching live control to a different player while Takeover is already active.
    static inline bool replayCanSwitchTarget(const ReplayTakeoverCore& core, bool matchRunning, bool matchPaused,
                                             bool loadingFiles, int fighterCount, int targetPlayer, int livePort)
    {
        if (core.phase != kReplayActive || targetPlayer == static_cast<int>(core.targetPlayer))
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
    static inline void replayComputePadMap(int targetPlayer, int livePort, u8 outPlayerToPort[kReplayMaxPlayers],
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

    static inline bool replayCoreActivate(ReplayTakeoverCore& core, int targetPlayer, int livePort,
                                          ReplayOpponentMode oppMode, u32 frame, int fighterCount)
    {
        if ((core.phase != kReplayWatching && core.phase != kReplayCaptureSlice
             && core.phase != kReplayPrerollCountdown && core.phase != kReplayActive)
            || targetPlayer < 0 || targetPlayer >= kReplayMaxPlayers || livePort < 0 || livePort >= kReplayMaxPorts)
        {
            return false;
        }
        core.phase = static_cast<u8>(kReplayActive);
        core.targetPlayer = static_cast<u8>(targetPlayer);
        core.livePort = static_cast<u8>(livePort);
        core.opponentMode = static_cast<u8>(oppMode);
        core.takeoverFrame = frame;
        core.fastForwardMult = 1u;
        core.prerollBurstRemaining = 0u;
        core.prerollCountdown = 0u;
        core.pendingSave = (fighterCount == 2 || fighterCount == 3) ? 1u : 0u;
        replayRecordMarker(core.markers, frame, kReplayMarkTakeover, static_cast<u8>(targetPlayer));
        replaySetNotice(core, kReplayNoticeTakeover);
        return true;
    }

    static inline bool replayCoreReturnToWatch(ReplayTakeoverCore& core, u32 restoredWatchFrame)
    {
        if (core.phase != kReplayActive && core.phase != kReplayCaptureSlice
            && core.phase != kReplayPrerollBurst && core.phase != kReplayPrerollCountdown)
        {
            return false;
        }
        core.phase = static_cast<u8>(kReplayWatching);
        core.watchFrame = restoredWatchFrame;
        core.pendingSave = 0u;
        core.fastForwardMult = 1u;
        core.prerollBurstRemaining = 0u;
        core.prerollCountdown = 0u;
        core.slice.capturing = 0u;
        core.slice.active = 0u;
        core.slice.playCursor = 0u;
        replaySetNotice(core, kReplayNoticeReturned);
        return true;
    }

    static inline ReplayOpponentMode replayCoreCycleOpponentMode(ReplayTakeoverCore& core, bool hasReplaySlice,
                                                                 int delta = 1)
    {
        int cur = static_cast<int>(core.opponentMode);
        for (int tries = 0; tries < kReplayOppModeCount; tries++)
        {
            cur = (cur + delta + kReplayOppModeCount) % kReplayOppModeCount;
            if (cur == static_cast<int>(kReplayOppReplaySlice) && !hasReplaySlice
                && core.phase == kReplayActive)
            {
                continue;
            }
            break;
        }
        core.opponentMode = static_cast<u8>(cur);
        core.slice.active = (cur == static_cast<int>(kReplayOppReplaySlice) && hasReplaySlice) ? 1u : 0u;
        if (core.slice.active != 0u)
        {
            core.slice.playCursor = 0u;
        }
        return static_cast<ReplayOpponentMode>(core.opponentMode);
    }

    static inline ReplayRole replayRoleForPlayer(const ReplayTakeoverCore& core, int playerNo)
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
    static inline bool replaySavestateAllowed(const ReplayTakeoverCore& core, int fighterCount)
    {
        return core.phase == kReplayActive && (fighterCount == 2 || fighterCount == 3);
    }

    // Rolling pre-roll keyframe helpers (15f / 30f / 60f pre-roll before Takeover).
    static inline bool replayShouldCaptureKeyframe(const ReplayKeyframeRing& ring, u32 curFrame, u32 interval)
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

    static inline u8 replayRecordKeyframe(ReplayKeyframeRing& ring, u32 frame)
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
    static inline bool replayPlanPrerollEx(const ReplayKeyframeRing& ring, u32 curFrame, u32 prerollFrames,
                                           u32 maxBurst, u8& outIdx, u8& outSlot, u32& outBurstFrames)
    {
        outIdx = 0u;
        outSlot = 0u;
        outBurstFrames = 0u;
        if (prerollFrames == 0u || curFrame <= prerollFrames)
        {
            return false;
        }
        u32 targetFrame = curFrame - prerollFrames;
        bool found = false;
        u32 bestFrame = 0u;
        u8 bestIdx = 0u;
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
                bestIdx = static_cast<u8>(i);
                bestSlot = e.savestateSlot;
            }
        }
        if (!found)
        {
            return false;
        }
        outIdx = bestIdx;
        outSlot = bestSlot;
        outBurstFrames = targetFrame - bestFrame;
        return true;
    }

    static inline bool replayPlanPreroll(const ReplayKeyframeRing& ring, u32 curFrame, u32 prerollFrames,
                                         u32 maxBurst, u8& outSlot, u32& outBurstFrames)
    {
        u8 idx = 0u;
        return replayPlanPrerollEx(ring, curFrame, prerollFrames, maxBurst, idx, outSlot, outBurstFrames);
    }

    // Begins pre-roll burst/countdown transition toward takeover.
    static inline bool replayBeginPreroll(ReplayTakeoverCore& core, int targetPlayer, int livePort,
                                          ReplayOpponentMode oppMode, u32 burstFrames, u16 countdownFrames)
    {
        if (core.phase != kReplayWatching || countdownFrames == 0u)
        {
            return false;
        }
        core.prerollTargetPlayer = static_cast<u8>(targetPlayer);
        core.prerollLivePort = static_cast<u8>(livePort);
        core.prerollOppMode = static_cast<u8>(oppMode);
        core.prerollBurstRemaining = static_cast<u16>(burstFrames);
        core.prerollCountdown = countdownFrames;
        core.fastForwardMult = 1u;
        core.phase = static_cast<u8>(burstFrames > 0u ? kReplayPrerollBurst : kReplayPrerollCountdown);
        return true;
    }

    // Steps pre-roll countdown by 1 game frame; returns true on the exact frame
    // countdown hits 0 and takeover should engage.
    static inline bool replayStepPrerollCountdown(ReplayTakeoverCore& core)
    {
        if (core.phase != kReplayPrerollCountdown)
        {
            return false;
        }
        if (core.prerollCountdown > 1u)
        {
            core.prerollCountdown--;
            return false;
        }
        core.prerollCountdown = 0u;
        return true;
    }

    // Method B2 opponent replay-slice state machine.
    static inline bool replaySliceBeginCapture(ReplayTakeoverCore& core, int targetPlayer, int livePort,
                                               int opponentPlayer, u16 maxFrames)
    {
        if ((core.phase != kReplayWatching && core.phase != kReplayPrerollCountdown)
            || targetPlayer < 0 || targetPlayer >= kReplayMaxPlayers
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

    static inline bool replaySliceRecordStep(ReplaySliceState& s, bool replayStillPlaying)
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

    static inline bool replaySliceStartPlayback(ReplayTakeoverCore& core)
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

    static inline bool replaySliceAdvancePlayback(ReplayTakeoverCore& core, bool opponentHit, u16& outSlotFrame)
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
    static inline u32 replayComputeFastForwardSteps(u8 desiredMult, u32 prevSingleSimUs,
                                                    u32 budgetUs = kReplayFastForwardMaxUs)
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

    static inline s32 replayStepBudgetForSteps(u32 steps)
    {
        return steps <= 1u ? 1 : (1 - 60 * static_cast<s32>(steps - 1u));
    }

    static inline u8 replayCycleFastForward(u8 cur, int delta = 1)
    {
        int idx = 0;
        if (cur >= 8u) idx = 3;
        else if (cur >= 4u) idx = 2;
        else if (cur >= 2u) idx = 1;
        idx = (idx + delta + 4) % 4;
        if (idx == 1) return 2u;
        if (idx == 2) return 4u;
        if (idx == 3) return 8u;
        return 1u;
    }

    static inline bool replayModalRowEnabled(const ReplayTakeoverCore& core, int row, int fighterCount)
    {
        if (row == kReplayRowTakeoverP2) return fighterCount >= 2;
        if (row == kReplayRowSpeed) return core.phase == kReplayWatching;
        if (row == kReplayRowReturnWatch) return core.phase == kReplayActive;
        if (row == kReplayRowExportMoment) return core.phase == kReplayActive;
        return row >= 0 && row < kReplayModalRowCount;
    }

    // Pure host-testable step for the discoverable Start Takeover Pause Modal.
    static inline ReplayModalCmd replayModalStep(ReplayTakeoverCore& core, bool up, bool down, bool left, bool right,
                                                 bool a, bool b, int fighterCount)
    {
        if (core.modal.open == 0u)
        {
            return kReplayModalCmdNone;
        }
        if (b)
        {
            core.modal.open = 0u;
            return kReplayModalCmdClose;
        }
        if (up || down)
        {
            int dir = up ? -1 : 1;
            int cur = static_cast<int>(core.modal.cursor);
            for (int tries = 0; tries < kReplayModalRowCount; tries++)
            {
                cur = (cur + dir + kReplayModalRowCount) % kReplayModalRowCount;
                if (replayModalRowEnabled(core, cur, fighterCount))
                {
                    core.modal.cursor = static_cast<u8>(cur);
                    break;
                }
            }
            return kReplayModalCmdNone;
        }
        int row = static_cast<int>(core.modal.cursor);
        if (left || right)
        {
            int d = right ? 1 : -1;
            if (row == kReplayRowOpponent)
            {
                replayCoreCycleOpponentMode(core, core.slice.capturedFrames > 0u, d);
                return kReplayModalCmdOpponentChanged;
            }
            if (row == kReplayRowPreroll)
            {
                core.keyframes.prerollFrames = replayCyclePreroll(core.keyframes.prerollFrames, d);
                return kReplayModalCmdNone;
            }
            if (row == kReplayRowSpeed && core.phase == kReplayWatching)
            {
                core.fastForwardMult = replayCycleFastForward(core.fastForwardMult, d);
                return kReplayModalCmdSpeedChanged;
            }
            return kReplayModalCmdNone;
        }
        if (a && replayModalRowEnabled(core, row, fighterCount))
        {
            if (row == kReplayRowTakeoverP1)
            {
                core.modal.open = 0u;
                return (core.phase == kReplayActive && core.targetPlayer == 0u) ? kReplayModalCmdClose
                                                                                : kReplayModalCmdTakeoverP1;
            }
            if (row == kReplayRowTakeoverP2)
            {
                core.modal.open = 0u;
                return (core.phase == kReplayActive && core.targetPlayer == 1u) ? kReplayModalCmdClose
                                                                                : kReplayModalCmdTakeoverP2;
            }
            if (row == kReplayRowOpponent)
            {
                replayCoreCycleOpponentMode(core, core.slice.capturedFrames > 0u, 1);
                return kReplayModalCmdOpponentChanged;
            }
            if (row == kReplayRowPreroll)
            {
                core.keyframes.prerollFrames = replayCyclePreroll(core.keyframes.prerollFrames, 1);
                return kReplayModalCmdNone;
            }
            if (row == kReplayRowSpeed)
            {
                core.fastForwardMult = replayCycleFastForward(core.fastForwardMult, 1);
                return kReplayModalCmdSpeedChanged;
            }
            if (row == kReplayRowBookmark) { core.modal.open = 0u; return kReplayModalCmdBookmark; }
            if (row == kReplayRowReturnWatch) { core.modal.open = 0u; return kReplayModalCmdReturnWatch; }
            if (row == kReplayRowExportMoment) { core.modal.open = 0u; return kReplayModalCmdExportMoment; }
            if (row == kReplayRowVanillaPause) { core.modal.open = 0u; return kReplayModalCmdVanillaPause; }
        }
        return kReplayModalCmdNone;
    }

    // Edge-triggered chord detector supporting GC (ports 0..3) and Wii/Classic
    // (ports 4..7), P1..P4 takeover, Watching 1-tap bookmark (D-Up) & FF, and
    // Active opponent-mode cycling / Return-to-Watch.
    static inline ReplayAction replayPollChords(ReplayTakeoverCore& core, const u32 portButtons[kReplayMaxPorts],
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
            u32 pressed = cur & ~prev;
            // Bare D-Up tap while watching drops a 1-tap user bookmark.
            if (core.phase == kReplayWatching && (cur & kReplayChordHold) == 0u && (pressed & kReplayChordDUp) != 0u)
            {
                outLivePort = port;
                action = kReplayActBookmark;
                continue;
            }
            if ((cur & kReplayChordHold) != kReplayChordHold)
            {
                continue;
            }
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

    // Clamp fast-forward back to 1x when playback ends, match-end triggers
    // (ruleState != 1), or a known total frame count is within 60f of the end.
    static inline bool replayShouldClampFastForward(u8 fastForwardMult, bool playbackActive,
                                                    bool matchRunningState, u32 curFrame, u32 totalFrames)
    {
        if (fastForwardMult <= 1u)
        {
            return false;
        }
        if (!playbackActive || !matchRunningState)
        {
            return true;
        }
        return totalFrames > 0u && (totalFrames <= 60u || curFrame >= totalFrames - 60u);
    }

    static inline bool replayCheckTriggerChord(ReplayTakeoverCore& core, const u32 portButtons[kReplayMaxPorts],
                                               const bool portConnected[kReplayMaxPorts], int& outTargetPlayer,
                                               int& outLivePort)
    {
        return replayPollChords(core, portButtons, portConnected, 2, outTargetPlayer, outLivePort)
               == kReplayActTakeover;
    }
}
}
