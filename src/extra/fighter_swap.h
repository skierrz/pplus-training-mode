#pragma once

#include <types.h>

#include "main/game/match.h"

namespace tm {
namespace main {
    struct MenuPad;
}
namespace extra {
    void fighterSwapAttach();
    void fighterSwapDetach();
    void fighterSwapTick(const game::MatchState& match);

    // ExtraHooks callbacks (main/extra.h).
    bool fighterSwapRow();
    void fighterSwapChanged();
    void fighterSwapApply();
    bool fighterSwapBusy();
    u32 fighterSwapGrid(u32 op, const main::MenuPad* pad);
    u8 fighterSwapMaxCostume(int side);
}
}
