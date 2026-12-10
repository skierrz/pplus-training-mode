#pragma once

#include <types.h>

#include "main/ui/menu.h"

// Frame Editor (Recording > Recording Slots > Modify Inputs). The page and its rows are
// here in the match module; the code that reads and writes the slot behind
// them is in the extra module (extra/lab_tools.cpp), reached through the
// extra hooks (main/extra.h). The rows' values are this copy of one frame
// of the managed slot, kept in the menu's scratch bytes (ui/menu.h).
namespace tm {
namespace ui {
namespace pages {
    enum {
        kFrameEditAxes = 6,   // stick x, y, C-stick x, y, analog L, R
        kFrameEditButtons = 9 // attack, special, jump, shield, smash, C-stick, taunts up, side, down
    };

    struct FrameEditCopy {
        u16 frame; // 1-based: frame n is the run's step n - 1
        s16 axis[kFrameEditAxes];
        u8 button[kFrameEditButtons];
    };
    TM_STATIC_ASSERT(sizeof(FrameEditCopy) <= kScratchBytes, tm_alter_copy_fits);

    // The page's Frame row: its range follows the slot (NULL when detached).
    Option* frameEditorFrameRow();
}
}
}
