#pragma once

#include "extra/scenario_presets_core.h"
#include "shared/game/status_ids.h"

namespace tm {
namespace extra {
namespace scenario_detail {
    enum {
        kTechGraceFrames = 42,
        kShieldGraceFrames = 32,
        kShieldDropGraceFrames = 26,
        kLedgetechGraceFrames = 30,
        kLedgetechFailGraceFrames = 28,
        kLedgetechRecoveryFollowThrough = 135,
        kLedgetechEarlyRecoveryHold = 24,
        kTechWindowFrames = 20,
        kTechLockoutFrames = 41,
        kWallJumpWatchFrames = 7,
        kNoTechTimeoutFrames = 24,
        kNoTechMaxCapFrames = 48,
        kIdleGateMaxFrames = 45,
        kRepeatTipFrames = 180,
        kSlideOffGraceFrames = 28,
        kGrabGraceFrames = 28,
        kSdiEscapeGraceFrames = 26,
        kSdiWhiffGraceFrames = 10,
        kSdiStallCapFrames = 140,
        kLedgetechMinPercent = 50,
        kLedgetechTargetPercent = 60,
        kEdgeguardMinCpuPercent = 60,
        kEdgeguardTargetCpuPercent = 70,
        kSlideOffMinPercent = 75,
        kSlideOffTargetPercent = 95,
        kUpAirMinFrames = 5,
        kUpAirMaxFrames = 24,
        kUpAirAirborneDelay = 2,
        kCpuFlagUsedDj = 1u << 0,
        kCpuFlagFastfell = 1u << 1,
        kCpuFlagDone = 1u << 2,
        kCpuFlagShortHop = 1u << 3
    };

    static inline bool isCaptureHoldStatus(int s)
    {
        return (s >= game::kStatusCapturePulled && s <= game::kStatusCaptureDamage)
               || (s >= game::kStatusCapturePulledYoshi && s <= game::kStatusCaptureDamageYoshi);
    }

    void clearEventTelemetry(ScenarioState& st);
    void clearCycleTrackers(ScenarioState& st);
}
}
}
