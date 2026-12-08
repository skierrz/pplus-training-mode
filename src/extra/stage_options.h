#pragma once

#include <types.h>

// P+ 3.2.1 Stage Options backend: dynamic stage/module/Ground detection,
// CHR0 moving-platform freeze and positioning, Fountain of Dreams platform
// heights, and live Hazards ON/OFF transitions for _ht stage modules.
namespace tm {
namespace extra {
    struct DiStageLiveState {
        u8 whispyState;     // 0 unless Dream Land Hazards ON & actively blowing (4/5)
        u8 svMoving;        // 1 when Smashville platform is actively oscillating
        u8 svHazardOff;
        u8 fodMovingMask;   // bit 0 = left spout moving, bit 1 = right spout moving
        float svPhase;
        float fodCurY[2];
        float fodTgtY[2];
    };

    void stageOptionsAttach();
    // main::StageOptionsCall dispatcher.
    bool stageOptions(int call);
    void stageOptionsDetach();
    // Live stage physics snapshot for DI Display (zero di_stage_physics_core dep).
    void stageOptionsDiState(DiStageLiveState& out);
}
}
