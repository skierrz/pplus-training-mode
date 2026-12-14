#pragma once

#include "main/game/match.h"

// Brawl/P+ Live State Strip (Display > Frame Meter): tracks the last 8 fighter
// state transitions and exact frame durations in Heaps::Network and renders a
// CRT-safe double-framed pill strip.
namespace tm {
namespace extra {
    void frameMeterAttach();
    void frameMeterDetach();
    void frameMeterReset();
    void frameMeterFrame();
    void frameMeterDraw(const game::MatchState& match);
}
}
