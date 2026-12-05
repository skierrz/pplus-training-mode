#pragma once

#include "main/game/match.h"

namespace tm {
namespace extra {
    // Draws the whisper-quiet peripheral Replay Takeover Timeline HUD (during
    // watching, pre-roll, and active takeover) or the grounded Brawl/P+ Start
    // Takeover Pause Modal when open. Runs inside gfx::begin()/end().
    void replayHudDraw(const game::MatchState& match);
    bool replayHudWantsDraw(const game::MatchState& match);
}
}
