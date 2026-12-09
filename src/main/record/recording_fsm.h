#pragma once

#include <types.h>

// Explicit finite state machine core for Recording & Playback (host-testable,
// zero Brawl headers). Derives live recording phase, seekbar visibility, and
// smart D-Pad Left/Right savestate routing from a single source of truth.
namespace tm {
namespace record {
    enum Side { kHmn = 0, kCpu = 1 };
    enum Mode { kModeOff, kModeControl, kModeRecord, kModePlayback, kModeReRecord };
    enum Counter { kCounterOff, kCounterEnds, kCounterCpuHit, kCounterHmnHit, kCounterAnyHit };
    enum AutoRestore { kAutoOff, kAutoPlaybackEnds, kAutoCounter };
    enum Takeover { kTakeHmn, kTakeCpu, kTakeNone };
    enum Mirror { kMirrorOff, kMirrorOn, kMirrorRandom };

    enum RecordingPhase {
        kRecPhaseIdle = 0,
        kRecPhaseControlOnly,
        kRecPhaseWaitInput,
        kRecPhaseArmed,
        kRecPhaseRecording,
        kRecPhaseReRecordPlay,
        kRecPhasePlayback,
        kRecPhaseLiveCancelled,
        kRecPhaseDetached
    };

    enum DpadLoadRoute {
        kDpadLoadQuick = 0,
        kDpadLoadRecordingExact,
        kDpadLoadRecordingLite,
        kDpadLoadSkip
    };

    enum StopEscapeKind {
        kStopNone = 0,
        kStopPlayback,
        kStopRecording,
        kStopCpuControl
    };

    struct PhaseSnapshot {
        bool active;
        bool positionsSaved;
        bool detached;
        bool holding;
        bool recArmed;
        int rawHmnMode;
        int rawCpuMode;
        int effHmnMode;
        int effCpuMode;
        bool hmnCancelled;
        bool hmnTakenOver;
        bool cpuCancelled;
        bool cpuTakenOver;
    };

    inline bool modeRequiresPositions(int m)
    {
        return m != kModeOff && m != kModeControl;
    }

    inline RecordingPhase deriveRecordingPhase(const PhaseSnapshot& s)
    {
        if (!s.active)
        {
            return kRecPhaseIdle;
        }
        const int hm = s.effHmnMode;
        const int cm = s.effCpuMode;
        if (hm == kModeOff && cm == kModeOff)
        {
            if (s.detached && s.positionsSaved && (s.rawHmnMode != kModeOff || s.rawCpuMode != kModeOff))
            {
                return kRecPhaseDetached;
            }
            return kRecPhaseIdle;
        }
        if (s.holding)
        {
            return kRecPhaseWaitInput;
        }
        const bool activeRec = hm == kModeRecord || cm == kModeRecord
                               || (hm == kModeReRecord && s.hmnCancelled)
                               || (cm == kModeReRecord && s.cpuCancelled);
        if (activeRec)
        {
            return s.recArmed ? kRecPhaseArmed : kRecPhaseRecording;
        }
        const bool reRecordPrePunch = (hm == kModeReRecord && !s.hmnCancelled)
                                      || (cm == kModeReRecord && !s.cpuCancelled);
        if (reRecordPrePunch)
        {
            return kRecPhaseReRecordPlay;
        }
        if (hm == kModePlayback || cm == kModePlayback)
        {
            const bool hmnStillPlaying = (hm == kModePlayback && !s.hmnCancelled);
            const bool cpuStillPlaying = (cm == kModePlayback && !s.cpuCancelled);
            const bool anyTakenOver = (hm == kModePlayback && s.hmnTakenOver)
                                      || (cm == kModePlayback && s.cpuTakenOver);
            if (anyTakenOver && !hmnStillPlaying && !cpuStillPlaying)
            {
                return kRecPhaseLiveCancelled;
            }
            return kRecPhasePlayback;
        }
        return kRecPhaseControlOnly;
    }

    inline bool phaseShowsSeekbar(RecordingPhase phase)
    {
        return phase != kRecPhaseIdle && phase != kRecPhaseDetached;
    }

    inline DpadLoadRoute routeDpadLoad(bool active, bool positionsSaved, bool anyModeActive,
                                       bool hasInGenCheckpoint, bool busySavingOrRewinding,
                                       bool exactRecordingValid)
    {
        if (!active || !positionsSaved || !anyModeActive)
        {
            return kDpadLoadQuick;
        }
        if (busySavingOrRewinding)
        {
            return kDpadLoadSkip;
        }
        if (hasInGenCheckpoint)
        {
            return kDpadLoadQuick;
        }
        return exactRecordingValid ? kDpadLoadRecordingExact : kDpadLoadRecordingLite;
    }

    inline StopEscapeKind deriveStopEscapeKind(RecordingPhase phase)
    {
        if (phase == kRecPhaseRecording || phase == kRecPhaseArmed || phase == kRecPhaseReRecordPlay)
        {
            return kStopRecording;
        }
        if (phase == kRecPhaseControlOnly)
        {
            return kStopCpuControl;
        }
        if (phase == kRecPhasePlayback || phase == kRecPhaseWaitInput || phase == kRecPhaseLiveCancelled)
        {
            return kStopPlayback;
        }
        return kStopNone;
    }

    inline int popcount12(u32 mask)
    {
        int n = 0;
        for (int i = 0; i < 12; i++)
        {
            n += (mask >> i) & 1u;
        }
        return n;
    }

    // Stored RecordingSettings slot encoding: 0 = Random Mix, 1..12 = Slot 1..12.
    // UI wheel order: 0..11 = Slot 1..12 (leftmost default Slot 1), 12 = Random Mix.
    inline u8 slotStoredToUi(u8 stored)
    {
        return stored == 0 ? 12u : (stored <= 12u ? static_cast<u8>(stored - 1u) : 0u);
    }

    inline u8 slotUiToStored(u8 uiIdx)
    {
        return uiIdx >= 12u ? 0u : static_cast<u8>(uiIdx + 1u);
    }

    inline u8 firstOccupiedSlotStored(u32 occupiedMask)
    {
        for (int i = 0; i < 12; i++)
        {
            if ((occupiedMask & (1u << i)) != 0u)
            {
                return static_cast<u8>(i + 1);
            }
        }
        return 1u;
    }

    // Slot wheel ergonomics:
    // - Record / Re-Record: clamp right bound strictly at Slot 12 (Random Mix unreachable -> crisp wall-tap).
    // - Playback: skip empty slots cleanly; Random Mix appears only when >= 2 slots are occupied.
    // - Off / Control: allow Slot 1..12 so players can target a slot before recording; Random Mix when >= 2 occupied.
    inline bool recSlotChoiceSkipped(int mode, u32 occupiedMask, int uiIdx)
    {
        if (uiIdx < 0 || uiIdx > 12)
        {
            return true;
        }
        const int cnt = popcount12(occupiedMask);
        if (mode == kModeRecord || mode == kModeReRecord)
        {
            return uiIdx >= 12;
        }
        if (mode == kModePlayback)
        {
            if (cnt == 0)
            {
                return uiIdx >= 12;
            }
            if (uiIdx >= 12)
            {
                return cnt < 2;
            }
            return (occupiedMask & (1u << uiIdx)) == 0u;
        }
        return uiIdx >= 12 && cnt < 2;
    }
}
}
