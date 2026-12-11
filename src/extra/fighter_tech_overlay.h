#pragma once

#include "main/game/match.h"

// Universal Fighter-Specific Tech visual overlay (Display > Overlays & Bars >
// Fighter-Specific Tech), living in core `extra` so it works identically across
// General Lab, Curated Modes, Replay Takeover, and opt-in Offline Versus.
namespace tm {
namespace extra {
    void fighterTechOverlayAttach();
    void fighterTechOverlayDetach();
    void fighterTechOverlayReset();
    void fighterTechOverlayFrame();
    bool fighterTechOverlayWants2d();
    void fighterTechOverlayDraw3d(const game::MatchState& match);
    void fighterTechOverlayDraw2d(const game::MatchState& match);
    const char* fighterTechOverlayHumanDesc();
}
}
