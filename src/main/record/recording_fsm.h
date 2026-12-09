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
}
}
