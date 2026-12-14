#pragma once

#include <types.h>

#include "extra/input_timing_bar_core.h"
#include "main/game/match.h"

// Top-center 2D Input Timing Bar (L-Cancel and Wavedash) plus 3D overlay dispatch hook.
namespace tm {
namespace extra {
    void inputTimingBarAttach();
    void inputTimingBarDetach();
    void inputTimingBarReset();
    void inputTimingBarFrame();
    void inputTimingBarDraw(const game::MatchState& match);
    void inputTimingBarDraw2d(const game::MatchState& match);
}
}
