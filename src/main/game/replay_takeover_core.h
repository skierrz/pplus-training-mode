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
        kReplaySrcExternalBridge = 2,
        kReplaySrcSdBrep = 3
    };

    enum ReplayDesyncCmd {
        kReplayDesyncCmdNone = 0,
        kReplayDesyncCmdContinue = 1,
        kReplayDesyncCmdExit = 2
    };

    enum ReplayOpponentMode {
        kReplayOppStand = 0,
        kReplayOppLabCpu = 1,
        kReplayOppGameAi = 2,
        kReplayOppReplaySlice = 3,
        kReplayOppModeCount = 4
    };

    enum ReplayTeammateMode {
        kReplayMateReplaySlice = 0, // .brep multi-port Original Inputs (falls back to Match AI in .bin)
        kReplayMateGameAi = 1,      // Native Brawl Team Match AI
        kReplayMateStand = 2,
        kReplayMateLabCpu = 3,
        kReplayMateModeCount = 4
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

    enum ReplayTryEndMode {
        kReplayTryManual = 0,
        kReplayTryComboDrops = 1,
        kReplayTry10s = 2,
        kReplayTry20s = 3,
        kReplayTryEndCount = 4
    };

    enum ReplayNoticeKind {
        kReplayNoticeNone = 0,
        kReplayNoticeBookmarked = 1,
        kReplayNoticeExported = 2,
        kReplayNoticeExportFail = 3,
        kReplayNoticeReturned = 4,
        kReplayNoticeTakeover = 5,
        kReplayNoticeNoKeyframe = 6,
        kReplayNoticeRetry = 7,
        kReplayNoticeJumped = 8,
        kReplayNoticePaused = 9,
        kReplayNoticePlaying = 10,
        kReplayNoticeLiteReset = 11,
        kReplayNoticeCoopJoined = 12
    };

    enum ReplayModalRow {
        kReplayRowTakeoverP1 = 0,
        kReplayRowTakeoverP2 = 1,
        kReplayRowOpponent = 2,
        kReplayRowPreroll = 3,
        kReplayRowTryEnds = 4,
        kReplayRowSpeed = 5,
        kReplayRowBookmark = 6,
        kReplayRowReturnWatch = 7,
        kReplayRowExportMoment = 8,
        kReplayRowVanillaPause = 9,
        kReplayModalRowCount = 10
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
        kReplayChordHoldWiimote = 0x00080000u,  // Sideways Wiimote: Minus (-)
        kReplayChordHoldNunchuk = 0x00080000u,  // Wiimote + Nunchuk: Minus (-) (avoids C=kPadX / Z=kPadZ)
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
        kReplayNoticeDuration = 100u,     // ~1.7 s subtle status toast on top-right
        kReplayHoldStartFrames = 36u,     // 0.6 s Hold Start -> Return to Watch
        kReplayYouBeaconFrames = 108u,    // 1.8 s YOU beacon on Takeover handoff
        kReplayYouRetryFrames = 90u,      // 1.5 s YOU beacon on Tap-Start Retry
        kReplayLockRingFrames = 18u,      // 18f contracting Solo-Gold locator ring
        kReplayBodyFlashFrames = 10u,     // 10f soColorBlendModule fighter flash
        kReplaySwitchPopFrames = 8u,      // 8f pop & ring pulse on D-Up/Dn port switch
        kReplayWhisperFrames = 120u,      // 2.0 s hidden-HUD whisper
        kReplayPendingSeekFrames = 35u,   // cyan pending seek tick on timeline
        kReplayShortGameFrames = 1800u,   // 30 s Hide Short Games browser filter threshold
        kReplayMarkerLeadFrames = 60u,    // -1 s (-60f) jump lead before stock/bookmark
        kReplayPrevRuleFrames = 240u      // 4 s music-player Prev Stock rule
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
        u8 desyncOpen;
        u8 desyncCursor;
        u8 desyncIgnored;
        u8 desyncPad[3];
        u32 desyncFrame;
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
        u8 armedPlayer;
        u8 watchPaused;
        u8 hudHidden;
        u8 tryEndMode;
        u8 switchPopTimer;
        u8 lockRingTimer;
        u8 bodyFlashTimer;
        u8 youTagTimer;
        u8 whisperTimer;
        u8 pendingSeekTimer;
        u8 holdStartTicks;
        u8 ffHoldActive;
        u8 stepOneFrame;
        u8 divergenceFrames;
        u8 tryWasInCombo;
        u16 tryCount;
        u32 tryElapsedFrames;
        u32 pendingSeekFrame;
        // 2v2 Co-Op multi-human & team-aware state:
        u8 targetMask;                        // bit p = fighter p is human-controlled
        u8 humanPort[kReplayMaxPlayers];      // physical controller port (0..7) for human fighter p, else 0xFF
        u8 isTeams;                           // 1 when match is a Teams match
        u8 teamOf[kReplayMaxPlayers];         // Brawl team index (0..3) per fighter, else 0xFF
        u8 teammateMode;                      // ReplayTeammateMode for non-human teammate in Teams
        u8 coopPartnerPort;                   // Pre-armed / active co-op partner controller port (0..7), else 0xFF
        u8 multiSliceMask;                    // bit p = fighter p streaming 4-port .brep Original Inputs
        u8 liteResetReady;                    // 1 when 4P local Lite Position Reset snapshot is saved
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
        kReplayActBookmark = 5,
        kReplayActCyclePort = 6,
        kReplayActJumpPrevMarker = 7,
        kReplayActJumpNextMarker = 8,
        kReplayActTogglePlayPause = 9,
        kReplayActToggleHud = 10,
        kReplayActRetry = 11,
        kReplayActStepOneFrame = 12,
        kReplayActCoopJoin = 13
    };

    // Menu ordering puts default Original Inputs leftmost (index 0):
    // 0 = Original Inputs (kReplayOppReplaySlice), 1 = Training CPU (kReplayOppLabCpu),
    // 2 = Match AI (kReplayOppGameAi), 3 = Stand (kReplayOppStand).
    static inline u8 replayOppModeToMenuIdx(u8 oppMode)
    {
        if (oppMode == kReplayOppReplaySlice) return 0u;
        if (oppMode == kReplayOppLabCpu) return 1u;
        if (oppMode == kReplayOppGameAi) return 2u;
        return 3u;
    }

    static inline u8 replayMenuIdxToOppMode(u8 menuIdx)
    {
        if (menuIdx == 0u) return static_cast<u8>(kReplayOppReplaySlice);
        if (menuIdx == 1u) return static_cast<u8>(kReplayOppLabCpu);
        if (menuIdx == 2u) return static_cast<u8>(kReplayOppGameAi);
        return static_cast<u8>(kReplayOppStand);
    }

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
        core.tryCount = 1u;
        core.targetMask = 0u;
        for (int p = 0; p < kReplayMaxPlayers; p++)
        {
            core.humanPort[p] = 0xFFu;
            core.teamOf[p] = 0xFFu;
        }
        core.teammateMode = static_cast<u8>(kReplayMateReplaySlice);
        core.coopPartnerPort = 0xFFu;
    }

    static inline void replayTickVisualTimers(ReplayTakeoverCore& core)
    {
        if (core.switchPopTimer > 0u) core.switchPopTimer--;
        if (core.lockRingTimer > 0u) core.lockRingTimer--;
        if (core.bodyFlashTimer > 0u) core.bodyFlashTimer--;
        if (core.youTagTimer > 0u) core.youTagTimer--;
        if (core.whisperTimer > 0u) core.whisperTimer--;
        if (core.pendingSeekTimer > 0u) core.pendingSeekTimer--;
    }

    static inline u8 replayCycleTryEnd(u8 cur, int delta)
    {
        int next = (static_cast<int>(cur) + delta + kReplayTryEndCount) % kReplayTryEndCount;
        return static_cast<u8>(next);
    }

    // Hide Short Games (<30s) filter for external/Vault replay browsers (never applied to .tmr clips).
    static inline bool replayShouldShowInBrowser(u32 totalFrames, bool hideShort)
    {
        return !hideShort || totalFrames == 0u || totalFrames >= kReplayShortGameFrames;
    }

    // Filters scanned browser entries into `outVisible[0..outVisCount)` while counting
    // ready entries hidden for being < 30s (`kReplayShortGameFrames`) and preserving
    // selection on `keepEntryIdx` when still visible.
    static inline int replayFilterBrowserEntries(const u8* readyFlags, const u32* frameCounts, int count,
                                                 bool hideShort, int keepEntryIdx, int prevRow, u8* outVisible,
                                                 int& outVisCount, int& outHiddenShort)
    {
        outVisCount = 0;
        outHiddenShort = 0;
        int keptRow = -1;
        for (int i = 0; i < count; i++)
        {
            bool isShort = readyFlags[i] != 0u && !replayShouldShowInBrowser(frameCounts[i], hideShort);
            if (isShort)
            {
                outHiddenShort++;
                continue;
            }
            if (i == keepEntryIdx)
            {
                keptRow = outVisCount;
            }
            outVisible[outVisCount++] = static_cast<u8>(i);
        }
        if (outVisCount <= 0)
        {
            return 0;
        }
        if (keptRow >= 0)
        {
            return keptRow;
        }
        if (prevRow < 0)
        {
            return 0;
        }
        return prevRow < outVisCount ? prevRow : (outVisCount - 1);
    }

    // Jumps -60f (-1s) before the prev/next stock loss or bookmark marker using the 4s music-player prev rule.
    static inline bool replayPlanMarkerJump(const ReplayMarkerRing& ring, u32 curFrame, int dir, u32& outTargetFrame)
    {
        u32 frames[kReplayMaxMarkers];
        int n = 0;
        for (int i = 0; i < static_cast<int>(ring.count) && i < kReplayMaxMarkers; i++)
        {
            u8 k = ring.items[i].kind;
            if (k == kReplayMarkStock || k == kReplayMarkBookmark)
            {
                frames[n++] = ring.items[i].frame;
            }
        }
        if (n == 0)
        {
            return false;
        }
        // Insertion sort ascending (n <= 16).
        for (int i = 1; i < n; i++)
        {
            u32 key = frames[i];
            int j = i - 1;
            while (j >= 0 && frames[j] > key)
            {
                frames[j + 1] = frames[j];
                j--;
            }
            frames[j + 1] = key;
        }
        if (dir > 0)
        {
            for (int i = 0; i < n; i++)
            {
                u32 lead = frames[i] > kReplayMarkerLeadFrames ? (frames[i] - kReplayMarkerLeadFrames) : 0u;
                if (lead > curFrame + 15u)
                {
                    outTargetFrame = lead;
                    return true;
                }
            }
            outTargetFrame = frames[0] > kReplayMarkerLeadFrames ? (frames[0] - kReplayMarkerLeadFrames) : 0u;
            return true;
        }
        int curIdx = -1;
        for (int i = n - 1; i >= 0; i--)
        {
            u32 lead = frames[i] > kReplayMarkerLeadFrames ? (frames[i] - kReplayMarkerLeadFrames) : 0u;
            if (lead <= curFrame)
            {
                curIdx = i;
                break;
            }
        }
        if (curIdx < 0)
        {
            outTargetFrame = frames[n - 1] > kReplayMarkerLeadFrames ? (frames[n - 1] - kReplayMarkerLeadFrames) : 0u;
            return true;
        }
        u32 curLead = frames[curIdx] > kReplayMarkerLeadFrames ? (frames[curIdx] - kReplayMarkerLeadFrames) : 0u;
        if ((curFrame - curLead) > kReplayPrevRuleFrames)
        {
            outTargetFrame = curLead;
            return true;
        }
        int pick = curIdx > 0 ? (curIdx - 1) : (n - 1);
        outTargetFrame = frames[pick] > kReplayMarkerLeadFrames ? (frames[pick] - kReplayMarkerLeadFrames) : 0u;
        return true;
    }

    // 2-frame divergence defense: >0.5u position drift or status mismatch hands Replay Slice off to Lab CPU.
    static inline bool replayCheckSliceDivergence(u8& divFrames, float dx, float dy, int actualStatus,
                                                  int expectedStatus)
    {
        bool diverged = (dx * dx + dy * dy) > 0.25f || (expectedStatus >= 0 && actualStatus != expectedStatus);
        if (!diverged)
        {
            divFrames = 0u;
            return false;
        }
        if (divFrames < 255u)
        {
            divFrames++;
        }
        return divFrames >= 2u;
    }

    // Optional Try Ends auto-retry trigger during Live Takeover.
    static inline bool replayTryEndTriggered(u8 mode, u32 elapsedFrames, bool oppInHitstun, u8& wasInCombo)
    {
        if (mode == kReplayTryComboDrops)
        {
            if (oppInHitstun)
            {
                wasInCombo = 1u;
                return false;
            }
            return wasInCombo != 0u && elapsedFrames >= 15u;
        }
        if (mode == kReplayTry10s)
        {
            return elapsedFrames >= 600u;
        }
        if (mode == kReplayTry20s)
        {
            return elapsedFrames >= 1200u;
        }
        return false;
    }

    // Live Takeover Start tap (< 36f -> instant Retry) vs hold (>= 36f -> Return to Watch).
    static inline ReplayAction replayLiveStartStep(ReplayTakeoverCore& core, bool startDown, bool chordHeld)
    {
        if (core.phase != kReplayActive)
        {
            core.holdStartTicks = 0u;
            return kReplayActNone;
        }
        if (chordHeld)
        {
            core.holdStartTicks = 0u;
            return kReplayActNone;
        }
        if (startDown)
        {
            if (core.holdStartTicks < kReplayHoldStartFrames)
            {
                core.holdStartTicks++;
            }
            if (core.holdStartTicks >= kReplayHoldStartFrames)
            {
                core.holdStartTicks = 0u;
                return kReplayActReturnToWatch;
            }
            return kReplayActNone;
        }
        if (core.holdStartTicks > 0u)
        {
            core.holdStartTicks = 0u;
            return kReplayActRetry;
        }
        return kReplayActNone;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static inline void replaySetNotice(ReplayTakeoverCore& core, ReplayNoticeKind kind)
    {
        core.modal.noticeKind = static_cast<u8>(kind);
        core.modal.noticeTimer = (kind != kReplayNoticeNone) ? static_cast<u8>(kReplayNoticeDuration) : 0u;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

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
        bool advanceWrite = true;
        if (ring.count >= kReplayMaxMarkers)
        {
            // Never let invisible heavy-hit markers evict stock losses or bookmarks.
            if (kind == kReplayMarkHeavyHit)
            {
                int heavySlot = -1;
                for (int off = 0; off < kReplayMaxMarkers; off++)
                {
                    int cand = (static_cast<int>(idx) + off) % kReplayMaxMarkers;
                    if (ring.items[cand].kind == static_cast<u8>(kReplayMarkHeavyHit))
                    {
                        heavySlot = cand;
                        break;
                    }
                }
                if (heavySlot < 0)
                {
                    return false;
                }
                idx = static_cast<u8>(heavySlot);
                advanceWrite = false;
            }
            else
            {
                // Prefer displacing a heavy-hit slot before evicting a stock/bookmark.
                for (int off = 0; off < kReplayMaxMarkers; off++)
                {
                    int cand = (static_cast<int>(idx) + off) % kReplayMaxMarkers;
                    if (ring.items[cand].kind == static_cast<u8>(kReplayMarkHeavyHit))
                    {
                        idx = static_cast<u8>(cand);
                        advanceWrite = false;
                        break;
                    }
                }
            }
            if (ring.items[idx].kind == static_cast<u8>(kReplayMarkBookmark) && ring.bookmarkCount > 0u)
            {
                ring.bookmarkCount--;
            }
        }
        ring.items[idx].frame = frame;
        ring.items[idx].kind = static_cast<u8>(kind);
        ring.items[idx].playerNo = playerNo;
        ring.items[idx].slot = slot;
        ring.items[idx].pad = 0u;
        if (advanceWrite)
        {
            ring.writeIdx = static_cast<u8>((idx + 1u) % kReplayMaxMarkers);
        }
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

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    // Computes ipPadConfig +0xB5..+0xB8 (player->port) and +0x18C..+0x1A8
    // (reverse port->player) for 1..4 simultaneous human fighters with zero bleed.
    static inline void replayComputePadMapMulti(u8 targetMask, const u8 humanPort[kReplayMaxPlayers],
                                                u8 outPlayerToPort[kReplayMaxPlayers],
                                                s32 outPortToPlayer[kReplayMaxPorts])
    {
        for (int p = 0; p < kReplayMaxPlayers; p++)
        {
            outPlayerToPort[p] = static_cast<u8>(0xFFu);
        }
        for (int port = 0; port < kReplayMaxPorts; port++)
        {
            outPortToPlayer[port] = -1;
        }
        for (int p = 0; p < kReplayMaxPlayers; p++)
        {
            if ((targetMask & (1u << p)) != 0u && humanPort[p] < kReplayMaxPorts
                && outPortToPlayer[humanPort[p]] < 0)
            {
                outPlayerToPort[p] = humanPort[p];
                outPortToPlayer[humanPort[p]] = static_cast<s32>(p);
            }
        }
    }

    // Single-human wrapper preserved for compatibility.
    static inline void replayComputePadMap(int targetPlayer, int livePort, u8 outPlayerToPort[kReplayMaxPlayers],
                                           s32 outPortToPlayer[kReplayMaxPorts])
    {
        u8 mask = (targetPlayer >= 0 && targetPlayer < kReplayMaxPlayers) ? static_cast<u8>(1u << targetPlayer) : 0u;
        u8 hPort[kReplayMaxPlayers] = {0xFFu, 0xFFu, 0xFFu, 0xFFu};
        if (mask != 0u && livePort >= 0 && livePort < kReplayMaxPorts)
        {
            hPort[targetPlayer] = static_cast<u8>(livePort);
        }
        replayComputePadMapMulti(mask, hPort, outPlayerToPort, outPortToPlayer);
    }

    static inline int replayHumanCount(const ReplayTakeoverCore& core)
    {
        int n = 0;
        for (int p = 0; p < kReplayMaxPlayers; p++)
        {
            if ((core.targetMask & (1u << p)) != 0u)
            {
                n++;
            }
        }
        return n;
    }

    static inline bool replayIsHumanFighter(const ReplayTakeoverCore& core, int playerNo)
    {
        if (playerNo < 0 || playerNo >= kReplayMaxPlayers)
        {
            return false;
        }
        if (core.targetMask != 0u)
        {
            return (core.targetMask & (1u << playerNo)) != 0u;
        }
        return core.phase == kReplayActive && playerNo == static_cast<int>(core.targetPlayer);
    }

    static inline int replayPlayerForPort(const ReplayTakeoverCore& core, int port)
    {
        if (core.phase != kReplayActive || port < 0 || port >= kReplayMaxPorts)
        {
            return -1;
        }
        if (core.targetMask != 0u)
        {
            for (int p = 0; p < kReplayMaxPlayers; p++)
            {
                if ((core.targetMask & (1u << p)) != 0u && static_cast<int>(core.humanPort[p]) == port)
                {
                    return p;
                }
            }
            return -1;
        }
        return (port == static_cast<int>(core.livePort)) ? static_cast<int>(core.targetPlayer) : -1;
    }

    static inline bool replayPortHasHuman(const ReplayTakeoverCore& core, int port)
    {
        return replayPlayerForPort(core, port) >= 0;
    }

    static inline bool replayIsSameTeam(const ReplayTakeoverCore& core, int pA, int pB)
    {
        if (core.isTeams == 0u || pA < 0 || pA >= kReplayMaxPlayers || pB < 0 || pB >= kReplayMaxPlayers)
        {
            return false;
        }
        return core.teamOf[pA] != 0xFFu && core.teamOf[pA] == core.teamOf[pB];
    }

    static inline int replayFindTeammate(const ReplayTakeoverCore& core, int playerNo, u8 occupiedMask)
    {
        if (core.isTeams == 0u || playerNo < 0 || playerNo >= kReplayMaxPlayers || core.teamOf[playerNo] == 0xFFu)
        {
            return -1;
        }
        for (int p = 0; p < kReplayMaxPlayers; p++)
        {
            if (p != playerNo && (occupiedMask & (1u << p)) != 0u && core.teamOf[p] == core.teamOf[playerNo])
            {
                return p;
            }
        }
        return -1;
    }

    // Finds the primary opposing fighter (strictly different team when isTeams != 0,
    // never selecting your own teammate in 2v2).
    static inline int replayFindPrimaryOpponent(const ReplayTakeoverCore& core, int targetPlayer, u8 occupiedMask)
    {
        int fallback = -1;
        for (int p = 0; p < kReplayMaxPlayers; p++)
        {
            if (p == targetPlayer || (occupiedMask & (1u << p)) == 0u)
            {
                continue;
            }
            if (!replayIsSameTeam(core, targetPlayer, p))
            {
                return p;
            }
            if (fallback < 0)
            {
                fallback = p;
            }
        }
        return fallback;
    }

    static inline bool replayCoopJoin(ReplayTakeoverCore& core, int playerNo, int port)
    {
        if (core.phase != kReplayActive || playerNo < 0 || playerNo >= kReplayMaxPlayers || port < 0
            || port >= kReplayMaxPorts)
        {
            return false;
        }
        if ((core.targetMask & (1u << playerNo)) != 0u || replayPortHasHuman(core, port))
        {
            return false;
        }
        core.targetMask |= static_cast<u8>(1u << playerNo);
        core.humanPort[playerNo] = static_cast<u8>(port);
        core.multiSliceMask &= static_cast<u8>(~(1u << playerNo));
        if (core.slice.capturedFrames > 0u && static_cast<int>(core.slice.opponentPlayer) == playerNo)
        {
            core.slice.active = 0u;
            core.slice.capturing = 0u;
            core.slice.capturedFrames = 0u;
            core.slice.playCursor = 0u;
        }
        core.lockRingTimer = static_cast<u8>(kReplayLockRingFrames);
        core.bodyFlashTimer = static_cast<u8>(kReplayBodyFlashFrames);
        core.youTagTimer = static_cast<u8>(kReplayYouBeaconFrames);
        replaySetNotice(core, kReplayNoticeCoopJoined);
        return true;
    }

    static inline bool replayCoopLeave(ReplayTakeoverCore& core, int playerNo)
    {
        if (core.phase != kReplayActive || playerNo < 0 || playerNo >= kReplayMaxPlayers
            || playerNo == static_cast<int>(core.targetPlayer) || (core.targetMask & (1u << playerNo)) == 0u)
        {
            return false;
        }
        core.targetMask &= static_cast<u8>(~(1u << playerNo));
        core.humanPort[playerNo] = 0xFFu;
        return true;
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
        core.armedPlayer = static_cast<u8>(targetPlayer);
        core.livePort = static_cast<u8>(livePort);
        core.targetMask = static_cast<u8>(1u << targetPlayer);
        for (int p = 0; p < kReplayMaxPlayers; p++)
        {
            core.humanPort[p] = 0xFFu;
        }
        core.humanPort[targetPlayer] = static_cast<u8>(livePort);
        if (core.slice.capturedFrames > 0u && static_cast<int>(core.slice.opponentPlayer) == targetPlayer)
        {
            // Never let a stale opponent slice hijack the newly selected Human fighter.
            core.slice.capturing = 0u;
            core.slice.active = 0u;
            core.slice.capturedFrames = 0u;
            core.slice.playCursor = 0u;
            if (oppMode == kReplayOppReplaySlice && core.multiSliceMask == 0u)
            {
                oppMode = kReplayOppLabCpu;
            }
        }
        core.opponentMode = static_cast<u8>(oppMode);
        core.takeoverFrame = frame;
        core.fastForwardMult = 1u;
        core.ffHoldActive = 0u;
        core.watchPaused = 0u;
        core.hudHidden = 0u;
        core.holdStartTicks = 0u;
        core.divergenceFrames = 0u;
        core.tryWasInCombo = 0u;
        core.tryElapsedFrames = 0u;
        core.tryCount = 1u;
        core.lockRingTimer = static_cast<u8>(kReplayLockRingFrames);
        core.bodyFlashTimer = static_cast<u8>(kReplayBodyFlashFrames);
        core.youTagTimer = static_cast<u8>(kReplayYouBeaconFrames);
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
        core.targetMask = 0u;
        for (int p = 0; p < kReplayMaxPlayers; p++)
        {
            core.humanPort[p] = 0xFFu;
        }
        core.multiSliceMask = 0u;
        core.liteResetReady = 0u;
        core.pendingSave = 0u;
        core.fastForwardMult = 1u;
        core.ffHoldActive = 0u;
        core.holdStartTicks = 0u;
        core.lockRingTimer = 0u;
        core.bodyFlashTimer = 0u;
        core.youTagTimer = 0u;
        core.divergenceFrames = 0u;
        core.tryWasInCombo = 0u;
        core.tryElapsedFrames = 0u;
        core.prerollBurstRemaining = 0u;
        core.prerollCountdown = 0u;
        core.slice.capturing = 0u;
        core.slice.active = 0u;
        core.slice.playCursor = 0u;
        replaySetNotice(core, kReplayNoticeReturned);
        return true;
    }

    static inline bool replaySliceValidForTarget(const ReplayTakeoverCore& core, int targetPlayer)
    {
        if (core.sourceKind == kReplaySrcSdBrep)
        {
            return (core.multiSliceMask & static_cast<u8>(~(1u << targetPlayer))) != 0u;
        }
        return core.slice.capturedFrames > 0u && core.slice.opponentPlayer < kReplayMaxPlayers
               && static_cast<int>(core.slice.opponentPlayer) != targetPlayer;
    }

    static inline ReplayOpponentMode replayCoreCycleOpponentMode(ReplayTakeoverCore& core, bool hasReplaySlice,
                                                                 int delta = 1)
    {
        const bool sliceUsable =
            hasReplaySlice
            && (core.phase != kReplayActive || replaySliceValidForTarget(core, core.targetPlayer));
        int cur = static_cast<int>(core.opponentMode);
        for (int tries = 0; tries < kReplayOppModeCount; tries++)
        {
            cur = (cur + delta + kReplayOppModeCount) % kReplayOppModeCount;
            if (cur == static_cast<int>(kReplayOppReplaySlice) && !sliceUsable
                && core.phase == kReplayActive)
            {
                continue;
            }
            break;
        }
        core.opponentMode = static_cast<u8>(cur);
        core.slice.active = (core.sourceKind != kReplaySrcSdBrep
                             && cur == static_cast<int>(kReplayOppReplaySlice) && sliceUsable)
                                ? 1u
                                : 0u;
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
        if (replayIsHumanFighter(core, playerNo))
        {
            return kReplayRoleHuman;
        }
        bool hasMulti = (core.multiSliceMask & (1u << playerNo)) != 0u;
        if (replayIsSameTeam(core, static_cast<int>(core.targetPlayer), playerNo))
        {
            if (core.teammateMode == kReplayMateReplaySlice)
            {
                return hasMulti ? kReplayRoleReplaySlice : kReplayRoleGameAi;
            }
            if (core.teammateMode == kReplayMateStand)
            {
                return kReplayRoleStand;
            }
            if (core.teammateMode == kReplayMateLabCpu)
            {
                return kReplayRoleLabCpu;
            }
            return kReplayRoleGameAi;
        }
        if (core.opponentMode == kReplayOppReplaySlice
            && (hasMulti || (core.slice.active != 0u && playerNo == static_cast<int>(core.slice.opponentPlayer))))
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
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // True while the opponent is still locked in hitstun, damage, grab/throw,
    // knockdown, bury/ice/sleep, footstool, or shield break (for Combo Drops Auto-Retry).
    static inline bool replayIsComboExtensionStatus(int status, int hitstun)
    {
        if (hitstun > 0)
        {
            return true;
        }
        if (status >= 0x3D && status <= 0x42) // CapturePulled..CaptureThrown
        {
            return true;
        }
        if (status >= 0x43 && status <= 0x4E) // Damage..DownWaitContinue
        {
            return true;
        }
        if (status == 0x54 || status == 0x55 || status == 0x56) // DownDamage/Reflect, ShieldBreakFly
        {
            return true;
        }
        if ((status >= 0x59 && status <= 0x5F) // FuraFura, Sleep/Song, Bind
            || (status >= 0x6E && status <= 0x71) // TreadDamage..TreadFall (footstool)
            || (status >= 0xC7 && status <= 0xCB) // Bury..IceJump
            || (status >= 0x107 && status <= 0x10A)) // Yoshi Capture
        {
            return true;
        }
        return false;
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
        if (!replaySliceValidForTarget(core, core.targetPlayer))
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
        if (core.phase != kReplayActive || core.opponentMode != kReplayOppReplaySlice || core.slice.active == 0u
            || !replaySliceValidForTarget(core, core.targetPlayer))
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
            if (row == kReplayRowTryEnds)
            {
                core.tryEndMode = replayCycleTryEnd(core.tryEndMode, d);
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
            if (row == kReplayRowTryEnds)
            {
                core.tryEndMode = replayCycleTryEnd(core.tryEndMode, 1);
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

    // Occupied-port helpers for sparse/non-contiguous replays (e.g. P1+P3 or P2+P4).
    static inline u8 replayEffectiveOccupiedMask(u8 occupiedMask, int fighterCount)
    {
        u8 mask = static_cast<u8>(occupiedMask & 0x0Fu);
        if (mask != 0u)
        {
            return mask;
        }
        int n = fighterCount > 0 ? (fighterCount > kReplayMaxPlayers ? kReplayMaxPlayers : fighterCount) : 2;
        return static_cast<u8>((1u << n) - 1u);
    }

    static inline u8 replayFirstOccupiedPort(u8 occupiedMask, int fighterCount = 2)
    {
        u8 mask = replayEffectiveOccupiedMask(occupiedMask, fighterCount);
        for (u8 p = 0u; p < kReplayMaxPlayers; p++)
        {
            if ((mask & (1u << p)) != 0u)
            {
                return p;
            }
        }
        return 0u;
    }

    static inline u8 replayStepOccupiedPort(u8 curPort, u8 occupiedMask, int dir, int fighterCount = 2)
    {
        u8 mask = replayEffectiveOccupiedMask(occupiedMask, fighterCount);
        u8 slots[kReplayMaxPlayers];
        int count = 0;
        int curIdx = -1;
        for (u8 p = 0u; p < kReplayMaxPlayers; p++)
        {
            if ((mask & (1u << p)) != 0u)
            {
                if (p == curPort)
                {
                    curIdx = count;
                }
                slots[count++] = p;
            }
        }
        if (count <= 0)
        {
            return 0u;
        }
        if (curIdx < 0)
        {
            return slots[0];
        }
        int step = dir < 0 ? -1 : 1;
        return slots[(curIdx + step + count) % count];
    }

    // Edge-triggered Watch & Chord detector supporting GC (ports 0..3) and Wii/Classic
    // (ports 4..7): Watch 1-button ergonomics (A takeover armed port, D-Up/Dn cycle port,
    // X/Y marker jump, Z play/pause, B hide HUD, D-Right bookmark, hold R 4x FF) plus
    // all L+R+... power chords for P1..P4 takeover, speed, opponent cycle, and Return-to-Watch.
#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static inline ReplayAction replayPollChords(ReplayTakeoverCore& core, const u32 portButtons[kReplayMaxPorts],
                                                const bool portConnected[kReplayMaxPorts], int fighterCount,
                                                int& outTargetPlayer, int& outLivePort,
                                                const u32 portChordHold[kReplayMaxPorts] = NULL,
                                                u8 occupiedMask = 0u,
                                                const u8 portControllerTypes[kReplayMaxPorts] = NULL)
    {
        ReplayAction action = kReplayActNone;
        bool anyRHeld = false;
        u8 effMask = replayEffectiveOccupiedMask(occupiedMask, fighterCount);
        for (int port = 0; port < kReplayMaxPorts; port++)
        {
            u32 cur = portConnected[port] ? portButtons[port] : 0u;
            u32 prev = core.prevButtons[port];
            core.prevButtons[port] = cur;
            if (!portConnected[port])
            {
                continue;
            }
            u32 chordHold = (portChordHold != NULL && portChordHold[port] != 0u)
                                ? portChordHold[port]
                                : static_cast<u32>(kReplayChordHold);
            // Hold R (without L) while watching (and unpaused) engages temporary 4x fast-forward.
            if (core.phase == kReplayWatching && core.watchPaused == 0u && (cur & 0x0020u) != 0u && (cur & 0x0040u) == 0u)
            {
                anyRHeld = true;
            }
            if (action != kReplayActNone)
            {
                continue;
            }
            u32 pressed = cur & ~prev;
            if ((cur & chordHold) == chordHold)
            {
                if (core.phase == kReplayWatching)
                {
                    if ((pressed & kReplayChordP1) != 0u && (effMask & (1u << 0)) != 0u)
                    {
                        outTargetPlayer = 0;
                        outLivePort = port;
                        action = kReplayActTakeover;
                    }
                    else if ((pressed & kReplayChordP2) != 0u && (effMask & (1u << 1)) != 0u)
                    {
                        outTargetPlayer = 1;
                        outLivePort = port;
                        action = kReplayActTakeover;
                    }
                    else if ((pressed & kReplayChordP3) != 0u && (effMask & (1u << 2)) != 0u)
                    {
                        outTargetPlayer = 2;
                        outLivePort = port;
                        action = kReplayActTakeover;
                    }
                    else if ((pressed & kReplayChordP4) != 0u && (effMask & (1u << 3)) != 0u)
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
                else if (core.phase == kReplayActive)
                {
                    if (replayPortHasHuman(core, port))
                    {
                        const bool isWiimote = (portControllerTypes != NULL && portControllerTypes[port] == 2u);
                        if (isWiimote && (pressed & 0x0001u) != 0u)
                        {
                            // Sideways Wiimote uses bare D-Pad Left to walk: require `- + D-Left` for Retry.
                            outLivePort = port;
                            action = kReplayActRetry;
                        }
                        else if ((pressed & kReplayChordDUp) != 0u)
                        {
                            action = kReplayActCycleOppMode;
                        }
                        else if ((pressed & kReplayChordZ) != 0u)
                        {
                            action = kReplayActReturnToWatch;
                        }
                    }
                    else
                    {
                        // Secondary controller Co-Op drop-in onto any unclaimed occupied fighter.
                        int joinP = -1;
                        if ((pressed & kReplayChordP1) != 0u) joinP = 0;
                        else if ((pressed & kReplayChordP2) != 0u) joinP = 1;
                        else if ((pressed & kReplayChordP3) != 0u) joinP = 2;
                        else if ((pressed & kReplayChordP4) != 0u) joinP = 3;
                        if (joinP >= 0 && (effMask & (1u << joinP)) != 0u && !replayIsHumanFighter(core, joinP))
                        {
                            outTargetPlayer = joinP;
                            outLivePort = port;
                            action = kReplayActCoopJoin;
                        }
                    }
                }
                continue;
            }
            if (core.phase == kReplayActive && (cur & chordHold) == 0u && replayPortHasHuman(core, port))
            {
                const bool isWiimote = (portControllerTypes != NULL && portControllerTypes[port] == 2u);
                // Live Takeover: bare D-Pad Left -> Instant Retry / 4P Reset Pos (non-Wiimote only).
                if (!isWiimote && (pressed & 0x0001u) != 0u)
                {
                    outLivePort = port;
                    action = kReplayActRetry;
                }
                continue;
            }
            if (core.phase == kReplayWatching && core.watchPaused != 0u
                && (pressed & 0x0020u) != 0u && (cur & 0x0040u) == 0u)
            {
                // R tap (without L) while Watch-paused -> +1f single-frame advance.
                outLivePort = port;
                action = kReplayActStepOneFrame;
                continue;
            }
            if (core.phase == kReplayWatching && (cur & chordHold) == 0u)
            {
                if ((pressed & 0x0100u) != 0u) // A -> Take over armed port
                {
                    outTargetPlayer = (core.armedPlayer < kReplayMaxPlayers && (effMask & (1u << core.armedPlayer)) != 0u)
                                          ? static_cast<int>(core.armedPlayer)
                                          : static_cast<int>(replayFirstOccupiedPort(effMask, fighterCount));
                    outLivePort = port;
                    action = kReplayActTakeover;
                }
                else if ((pressed & kReplayChordDUp) != 0u) // D-Up -> prev armed port
                {
                    outTargetPlayer = -1;
                    outLivePort = port;
                    action = kReplayActCyclePort;
                }
                else if ((pressed & 0x0004u) != 0u) // D-Down -> next armed port
                {
                    outTargetPlayer = 1;
                    outLivePort = port;
                    action = kReplayActCyclePort;
                }
                else if ((pressed & 0x0002u) != 0u) // D-Right -> 1-tap bookmark
                {
                    outLivePort = port;
                    action = kReplayActBookmark;
                }
                else if ((pressed & 0x0400u) != 0u) // X -> Prev Stock/Bookmark (-1s)
                {
                    outLivePort = port;
                    action = kReplayActJumpPrevMarker;
                }
                else if ((pressed & 0x0800u) != 0u) // Y -> Next Stock/Bookmark (-1s)
                {
                    outLivePort = port;
                    action = kReplayActJumpNextMarker;
                }
                else if ((pressed & 0x0010u) != 0u) // Z -> Play/Pause
                {
                    outLivePort = port;
                    action = kReplayActTogglePlayPause;
                }
                else if ((pressed & 0x0200u) != 0u) // B -> Hide/Show HUD
                {
                    outLivePort = port;
                    action = kReplayActToggleHud;
                }
            }
        }
        core.ffHoldActive = (core.phase == kReplayWatching && anyRHeld) ? 1u : 0u;
        return action;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // Native Brawl-style mid-replay desync dialog state machine (zero permanent
    // HUD widgets; pops only on unexpected same-build checksum divergence).
    static inline void replayDesyncTrigger(ReplayTakeoverCore& core, u32 replayFrame)
    {
        if (core.modal.desyncIgnored != 0u || core.modal.desyncOpen != 0u)
        {
            return;
        }
        core.modal.open = 0u;
        core.modal.desyncOpen = 1u;
        core.modal.desyncCursor = 0u; // default: Continue Watching
        core.modal.desyncFrame = replayFrame;
    }

    static inline ReplayDesyncCmd replayDesyncStep(ReplayTakeoverCore& core, bool upEdge, bool downEdge,
                                                   bool leftEdge, bool rightEdge, bool okEdge, bool backEdge)
    {
        if (core.modal.desyncOpen == 0u)
        {
            return kReplayDesyncCmdNone;
        }
        if (upEdge || downEdge || leftEdge || rightEdge)
        {
            core.modal.desyncCursor = core.modal.desyncCursor == 0u ? 1u : 0u;
        }
        if (backEdge)
        {
            core.modal.desyncOpen = 0u;
            core.modal.desyncIgnored = 1u;
            return kReplayDesyncCmdContinue;
        }
        if (okEdge)
        {
            core.modal.desyncOpen = 0u;
            if (core.modal.desyncCursor == 0u)
            {
                core.modal.desyncIgnored = 1u;
                return kReplayDesyncCmdContinue;
            }
            return kReplayDesyncCmdExit;
        }
        return kReplayDesyncCmdNone;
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
