#pragma once

#include <types.h>

// Neutral monochrome P+ recording/playback status bar drawn at the bottom
// centre above Brawl's damage HUD: decodes all live states in <200ms via
// color, shape, and concise side/slot cues with zero box bloat or side-tabs.
namespace tm {
namespace record {
    enum HudMode {
        kHudHidden = 0,
        kHudRecord,
        kHudArmed,
        kHudPlayback,
        kHudControl,
        kHudWaitInput,
        kHudReRecordPlay,
        kHudLiveCancelled
    };

    struct HudInfo {
        int mode;            // HudMode
        int frame;           // frames since positions were restored
        int end;             // playback length (0: nothing to play)
        bool random;         // Random Mix: length shown as "?", no marker
        const char* message; // transient status/refusal message, or NULL
        u8 sideMask;         // bit 0 = P1, bit 1 = CPU (active recording side)
        u8 slotNum;          // 1..12 active recording slot (0 = omit)
    };

    // Inside a gfx::begin()/end() pass.
    void hudDraw(const HudInfo& info);
}
}
