#pragma once

#include <types.h>

#include "main/game/match.h"

struct gfPadStatus;

namespace tm {
namespace extra {
    void replayMenuAttach();
    void replayMenuDetach();

    bool replayMenuOpen(int ownerPort, const gfPadStatus* pads, const game::MatchState& match, int fighterCount);
    void replayMenuClose(bool playCloseSound);
    bool replayMenuIsOpen();

    // Steps the 3-tab Replay Pause Menu on kPadsSystem. Returns true while menu
    // owns input (open); returns false once closed.
    bool replayMenuStep(gfPadStatus* pads, const game::MatchState& match, int fighterCount);

    // Draws the open menu (or its 4f non-blocking closing animation) inside gfx::begin()/end().
    void replayMenuDraw();
    bool replayMenuWantsDraw();
    // Replay-scoped right-aligned submenu summaries (wired via ExtraReplayBridge op 25u).
    bool replayMenuSubmenuSummary(u8 targetPageId, char* buf, u32 cap);
}
}
