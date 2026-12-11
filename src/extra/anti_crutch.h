#pragma once

#include <types.h>

#include "extra/warmup_playlist_core.h"

// Shared Training Slot-2 Anti-Crutch Withdrawal runtime (compiled into all 4
// Slot-2 families via EXTRA2_SHARED_CORE_SRCS so General Lab, Scenarios,
// Drills, and Character Training share one consistent auto-fade engine with
// 0 B overhead in match or extra).
namespace tm {
namespace extra {
    void antiCrutchAttach();
    void antiCrutchDetach();
    void antiCrutchResetRuntime();
    void antiCrutchFrame();

    // Records one graded rep outcome (pass/fail) when Auto-Fade Aids is active.
    void antiCrutchNotifyRep(bool passed);

    // Current effective aid visibility/audio flags (all true when Off).
    AntiCrutchFlags antiCrutchCurrentFlags();

    // Current tier (0 = Full Aids, 1 = Reduced Aids, 2 = Blind Flow) and rolling %.
    u8 antiCrutchCurrentTier();
    u8 antiCrutchCurrentPct();
}
}
