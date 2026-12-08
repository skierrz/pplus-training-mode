#pragma once

#include <types.h>

namespace tm {
namespace ui {
    // Version watermark at the bottom right of a match (inside a 2D pass).
    void drawWatermark();
    // Quiet bottom-left onboarding whisper retired permanently after 3 Lab Menu opens.
    void drawOnboardHint(u16 frame);
}
}
