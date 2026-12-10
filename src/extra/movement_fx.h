#pragma once

// Native Brawl ef_common particle sparkle cues for Frame-1 Perfect
// Wavedash and clean Shorthop (controlled by main::settings().osd.movementFx).
namespace tm {
namespace extra {
    void movementFxAttach();
    void movementFxDetach();
    void movementFxFrame();
    void movementFxReset();
}
}
