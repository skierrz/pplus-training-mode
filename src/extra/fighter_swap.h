#pragma once

#include <types.h>

#include "extra/fighter_swap_core.h"
#include "main/game/match.h"

// Mid-session fighter swap runtime (src/extra/): runs a complete pre-swap
// teardown barrier, writes gmPlayerInitData + gmSelCharData (and clears P+
// AltZ/AltR), and lets Brawl's stLoaderPlayer + stOperatorFighterChange
// execute the async remove/load/spawn pipeline.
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
    void fighterSwapDrawPageOverlay(u8 pageId, bool railMode);
    u8 fighterSwapMaxCostume(int side);
    bool fighterSwapCellEligible(int side, u8 gmKind);

    // Inactive cast-restriction predicate seam for curated modes (NULL = allow all).
    void fighterSwapSetCastFilter(FighterSwapAllowFn filter);
    FighterSwapAllowFn fighterSwapCastFilter();
    // Requests a live CPU-only swap to the canonical fighter `gmKind`.
    // Returns true if already on `gmKind` or if the async swap was queued.
    bool fighterSwapRequestCpu(u8 gmKind, bool closeMenu = true);
    // Requests a live CPU-only swap to a random eligible roster fighter != current CPU.
    bool fighterSwapRandomCpu(bool closeMenu = true);
    // Zero-alloc canonical fighter display name lookup for gmCharacterKind or match slot (or "Fighter").
    const char* fighterNameForKind(u8 gmKind);
    const char* fighterNameForPlayer(int playerNo);
}
}
