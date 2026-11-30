#pragma once

#include "main/game/match.h"

// Live 3D Wolf Flash (SpecialS) angle trajectory, shorten checkpoints,
// sweetspot target ring, and post-flash result ghost (Stage & Cast > Wolf Flash Guide).
namespace tm {
namespace extra {
    void wolfFlashAttach();
    void wolfFlashDetach();
    void wolfFlashFrame();
    void wolfFlashReset();
    void wolfFlashDraw3d(const game::MatchState& match);
}
}
