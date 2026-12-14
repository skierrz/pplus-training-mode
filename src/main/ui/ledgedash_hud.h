#pragma once

#include <types.h>

#include "main/ui/ledgedash_hud_core.h"

// Frameless open-sky 31-frame Project+ Ledgedash HUD with Block-Centered
// phase summary labels beneath each contiguous color run. Shared across
// General Lab and Ledgedash Drill.
namespace tm {
namespace ui {
    void ledgedashHudReset();
#if defined(__MWERKS__) && defined(TM_DEFINE_LEDGEDASH_CORE)
#pragma force_active reset
#endif
    void ledgedashHudDismiss();
#if defined(__MWERKS__) && defined(TM_DEFINE_LEDGEDASH_CORE)
#pragma force_active on
#endif
    void ledgedashHudSyncDismiss();
    bool ledgedashHudVisible();
    // Fixed 31-cell P+ ledge invincibility budget (IC-Basic[23051] = 31).
    int ledgedashCells();
    // Shared 31-cell frameless bar + Block-Centered summary renderer (inside gfx::begin/end).
    void drawLedgedashBar31(const LedgeHudView& view, bool wide, float alpha, u8 cbMode);
    // General Lab Ledgedash HUD draw entry point (inside gfx::begin/end).
    void drawLedgedashHud();
}
}
