#pragma once

#include <types.h>

#include "main/gfx/draw.h"
#include "main/ui/style.h"

namespace tm {
namespace game {
    struct PadMap;
}
namespace menu {
    struct Repeat {
        u16 held;
        u16 next;
    };

    int stepRepeat(Repeat& r, bool down);

    // Out-of-line padMap wrappers so menu TUs share one PadMap table and string pool.
    const game::PadMap& menuPadMap(u32 controllerType);
    bool menuReopenPressed(const game::PadMap& map, u32 held, u32 pressed);

    struct BtnGlyphs {
        const char* ok;       // "2" (Wiimote) or "A"
        const char* back;     // "1" (Wiimote) or "B"
        const char* alt;      // "A" (Wiimote), "C" (Nunchuk), or "X"
        const char* prev;     // "-" (Wiimote/Nunchuk) or "L"
        const char* next;     // "+" (Wiimote/Nunchuk) or "R"
        const char* pagePair; // "-/+" (Wiimote/Nunchuk) or "L/R"
    };

    BtnGlyphs btnGlyphs(u32 controllerType);

    // Draws twin glossy light shoulder pills (L/R or -/+) at screen x leftX and rightX centered on midY.
    void drawHeaderShoulderPills(float leftX, float rightX, float midY, float pillW, float pillH, u32 controllerType);

    // Compile-time static geometry for a sliding list (stored in .rodata, zero runtime init).
    struct SlideListGeom {
        int visibleRows;
        float hlLeft43;
        float hlRight43;
        float rowBaseTop;
        float rowH;
        float rowPitch;
        float cursorSize;
        float clipLeft43;
        float clipTopBase;
        float clipRight43;
        float clipBotBase;
        float sbX43;
    };

    // Per-frame dynamic state for drawSlidingList.
    struct SlideListDyn {
        int count;
        int cursor;
        int scroll;
        float dy;
        float sxOff;
        float stripeRight43;
        float paneAlpha;
        float slide43;
        u8 openTick;
        ui::style::ModalAnim* anim;
    };

    typedef void (*SlideRowDrawFn)(int drawStart, int drawEnd, float drawScrollY, const float* rowOffPx,
                                   int passMode, float lensTop, float lensBot, void* ctx);

    // Draws a scissor-clipped 2-pass sliding list with unselected slate plates,
    // gliding Solo-Gold focus lens, row callback, and right-edge scrollbar.
    void drawSlidingList(const SlideListGeom& g, const SlideListDyn& d, SlideRowDrawFn drawRows, void* ctx);
}
}
