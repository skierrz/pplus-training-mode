#pragma once

#include <types.h>

#include "main/game/match.h"

class gfPadStatus;

// Break the Targets!: stage-aware 3D Brawl target challenge.
// Runtime state and streamed Brawl target texture live in Heaps::Network
// (~0 B .bss, 0 B leak on deactivate or detach).
namespace tm {
namespace extra {
    void breakTargetsAttach();
    void breakTargetsDetach();
    void breakTargetsReset();
    void breakTargetsFrame();
    u32 breakTargetsHook(u32 phase, gfPadStatus* pads);
    void breakTargetsDraw(const game::MatchState& match);
    void breakTargetsDraw3d(const game::MatchState& match);

    // Clean external API (wired into Challenges boot menu and BTT pause menu):
    // mode: 0 = Off, 1 = Timed 30s, 2 = Timed 60s, 3 = Free Practice.
    void breakTargetsSetActive(u8 mode);
    bool breakTargetsActive();
    bool breakTargetsModalOpen();
    bool breakTargetsCameraEnabled();
    bool breakTargetsCameraGoal(float& outX, float& outY);
    void breakTargetsPrepareSwap();
    void breakTargetsOnFighterSwap();
    void breakTargetsOnStageLayoutChanged();
}
}
