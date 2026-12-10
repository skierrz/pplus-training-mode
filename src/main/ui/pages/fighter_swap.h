#pragma once

#include <types.h>

#include "main/ui/menu.h"
#include "main/ui/pages/frame_editor.h"

// Session-only Fighter Swap menu values, stored in ui::menuScratch() after
// FrameEditCopy so they are never persisted to the SD card and never touch
// main::Settings.
namespace tm {
namespace ui {
namespace pages {
    enum {
        kFighterSwapScratchOffset = kFighterSwapScratchOffsetBase
    };

    struct FighterSwapMenuState {
        u8 p1Fighter;        // 0..kFighterSwapCount-1
        u8 p1Costume;        // 0..numColors-1
        u8 cpuFighter;       // 0..kFighterSwapCount-1
        u8 cpuCostume;       // 0..numColors-1
        u8 gridOpen;         // 0 = closed, 1 = picking P1, 2 = picking CPU
        u8 gridCursor;       // 0..44 cell index in 8x6 Mini-CSS order
        u8 gridSavedFighter; // previous fighter index for B-cancel restore
        u8 gridSavedCostume; // previous costume index for B-cancel restore
    };

    TM_STATIC_ASSERT(kFighterSwapScratchOffset >= sizeof(FrameEditCopy),
                     tm_fighter_swap_scratch_after_alter_copy);
    TM_STATIC_ASSERT(kFighterSwapScratchOffset + sizeof(FighterSwapMenuState) <= kShieldSizeScratchOffset,
                     tm_fighter_swap_scratch_before_shield_size);

    inline FighterSwapMenuState* fighterSwapMenuState()
    {
        return reinterpret_cast<FighterSwapMenuState*>(menuScratch() + kFighterSwapScratchOffset);
    }
}
}
}
