#pragma once

#include <string.h>
#include <types.h>

#include "extra/input_viewer_core.h"
#include "main/ui/hud_layout.h"

// Pure C++03 fighting-game style Input History ring buffer, P+ 3.2.1b deadzone
// 8-way stick/C-stick quantizer, analog/digital trigger bucketing, and 4:3/16:9
// safe-area layout math. Zero Brawl/GX headers, zero heap allocations, zero
// double-quoted string literals so host tests exercise the exact code and
// text_rules.py stays clean.
namespace tm {
namespace extra {
    enum InputHistoryConst {
        kInputHistCap = 16,
        kInputHistVisible = 10,
        kInputHistMaxFrames = 99,
        // Verified P+ 3.2.1b stick deadzones (0.28f scaled to raw GCC 0..100 / C-Stick 0..85).
        kInputHistMainDeadzone = 27,
        kInputHistCStickDeadzone = 24,
        kInputHistRowH = 20,
        kInputHistPadY = 4
    };

    // 8-way quantized direction (0 = Neutral, 1..8 CCW starting at East).
    enum InputHistoryDir {
        kHistDirNeutral = 0,
        kHistDirE = 1,
        kHistDirNE = 2,
        kHistDirN = 3,
        kHistDirNW = 4,
        kHistDirW = 5,
        kHistDirSW = 6,
        kHistDirS = 7,
        kHistDirSE = 8
    };

    enum InputHistoryTrigBit {
        kHistTrigLLight = 1u << 0,
        kHistTrigRLight = 1u << 1,
        kHistTrigLHard = 1u << 2,
        kHistTrigRHard = 1u << 3
    };

    // Combat/movement action buttons shown in Input History (per controller family,
    // excluding Start/Plus/Minus/D-Pad and Classic's kPadZ alias bit).
    static const u32 kInputHistBtnMaskGcc =
        game::kPadA | game::kPadB | game::kPadX | game::kPadY | game::kPadZ;
    static const u32 kInputHistBtnMaskClassic =
        game::kPadA | game::kPadB | game::kPadX | game::kPadY | game::kPadClassicZL | game::kPadClassicZR;
    static const u32 kInputHistBtnMaskNunchuk =
        game::kPadA | game::kPadB | game::kPadWiiA | game::kPadWiiB | game::kPadNunchukC
        | game::kPadZ | game::kPadWii1 | game::kPadWii2;
    static const u32 kInputHistBtnMaskWiimote =
        game::kPadWii2 | game::kPadWii1 | game::kPadWiiA | game::kPadWiiB;

    struct InputHistorySample {
        u32 buttons;       // masked combat buttons (L/R triggers live in trigState)
        u8 mainDir;        // InputHistoryDir (0..8)
        u8 cDir;           // InputHistoryDir (0..8)
        u8 trigState;      // InputHistoryTrigBit mask
        u8 controllerType; // ViewerLayoutKind (0..3)
    };

    struct InputHistoryEntry {
        u32 buttons;
        u8 mainDir;
        u8 cDir;
        u8 trigState;
        u8 frames; // 1..99 saturated continuous hold duration
        u8 controllerType;
        u8 pad[3];
    };

    struct InputHistoryRing {
        InputHistoryEntry entries[kInputHistCap];
        u8 head;
        u8 count;
        u8 hasLastFrame;
        s8 lastPlayer;
        s32 lastFrame;
    };

    inline void inputHistoryClear(InputHistoryRing& ring)
    {
        memset(&ring, 0, sizeof(ring));
        ring.lastPlayer = -1;
    }

    // Quantizes raw analog stick coordinates (s8) into 0 (Neutral) or 1..8 (E..SE)
    // using an exact 45-deg octant boundary (tan(22.5 deg) = 0.41421356 -> 414/1000).
    inline u8 inputHistoryQuantizeDir(s8 rawX, s8 rawY, int deadzone)
    {
        const int x = static_cast<int>(rawX);
        const int y = static_cast<int>(rawY);
        const int dz = deadzone > 0 ? deadzone : 1;
        if (x * x + y * y < dz * dz)
        {
            return kHistDirNeutral;
        }
        const int ax = x < 0 ? -x : x;
        const int ay = y < 0 ? -y : y;
        if (ay * 1000 < ax * 414)
        {
            return x > 0 ? static_cast<u8>(kHistDirE) : static_cast<u8>(kHistDirW);
        }
        if (ax * 1000 < ay * 414)
        {
            return y > 0 ? static_cast<u8>(kHistDirN) : static_cast<u8>(kHistDirS);
        }
        if (x > 0)
        {
            return y > 0 ? static_cast<u8>(kHistDirNE) : static_cast<u8>(kHistDirSE);
        }
        return y > 0 ? static_cast<u8>(kHistDirNW) : static_cast<u8>(kHistDirSW);
    }

    inline u8 inputHistoryDpadToDir(u32 buttons)
    {
        int dx = 0;
        int dy = 0;
        viewerDpadDir(buttons, dx, dy);
        if (dx == 0 && dy == 0) return kHistDirNeutral;
        if (dx > 0 && dy == 0) return kHistDirE;
        if (dx > 0 && dy > 0)  return kHistDirNE;
        if (dx == 0 && dy > 0) return kHistDirN;
        if (dx < 0 && dy > 0)  return kHistDirNW;
        if (dx < 0 && dy == 0) return kHistDirW;
        if (dx < 0 && dy < 0)  return kHistDirSW;
        if (dx == 0 && dy < 0) return kHistDirS;
        return kHistDirSE;
    }

    // Buckets analog + digital triggers into Off / Light Shield (>= 0.30f) / Hard Shield.
    inline u8 inputHistoryTrigState(u8 lTrig, u8 rTrig, u32 buttons, u8 controllerType)
    {
        const u8 minAnalog = (controllerType == kViewerClassic) ? 57u : 45u;
        u8 mask = 0u;
        if ((buttons & game::kPadL) != 0u)
        {
            mask |= kHistTrigLHard;
        }
        else if (lTrig >= minAnalog)
        {
            mask |= kHistTrigLLight;
        }
        if ((buttons & game::kPadR) != 0u)
        {
            mask |= kHistTrigRHard;
        }
        else if (rTrig >= minAnalog)
        {
            mask |= kHistTrigRLight;
        }
        return mask;
    }

    inline void inputHistorySampleFromPad(const display::ViewerPad& pad, InputHistorySample& out)
    {
        out.controllerType = pad.controllerType < 4u ? pad.controllerType : static_cast<u8>(kViewerGcc);
        if (out.controllerType == kViewerWiimote)
        {
            out.mainDir = inputHistoryDpadToDir(pad.buttons);
            out.cDir = kHistDirNeutral;
            out.trigState = 0u;
            out.buttons = pad.buttons & kInputHistBtnMaskWiimote;
        }
        else if (out.controllerType == kViewerNunchuk)
        {
            out.mainDir = inputHistoryQuantizeDir(pad.sx, pad.sy, kInputHistMainDeadzone);
            out.cDir = kHistDirNeutral;
            out.trigState = 0u;
            out.buttons = pad.buttons & kInputHistBtnMaskNunchuk;
        }
        else
        {
            out.mainDir = inputHistoryQuantizeDir(pad.sx, pad.sy, kInputHistMainDeadzone);
            out.cDir = inputHistoryQuantizeDir(pad.cx, pad.cy, kInputHistCStickDeadzone);
            out.trigState = inputHistoryTrigState(pad.lTrig, pad.rTrig, pad.buttons, out.controllerType);
            out.buttons = pad.buttons
                          & (out.controllerType == kViewerClassic ? kInputHistBtnMaskClassic : kInputHistBtnMaskGcc);
        }
    }

    // Commits one simulated frame into the ring buffer. Duplicate calls on the
    // same frame are ignored (Frame Advance / pause safe); unchanged signatures
    // increment the newest row's hold duration up to 99.
    inline bool inputHistoryPush(InputHistoryRing& ring, const InputHistorySample& sample, s32 frame)
    {
        if (ring.hasLastFrame != 0u && frame == ring.lastFrame)
        {
            return false;
        }
        ring.hasLastFrame = 1u;
        ring.lastFrame = frame;

        if (ring.count > 0u)
        {
            InputHistoryEntry& cur = ring.entries[ring.head];
            if (cur.mainDir == sample.mainDir && cur.cDir == sample.cDir
                && cur.trigState == sample.trigState && cur.buttons == sample.buttons
                && cur.controllerType == sample.controllerType)
            {
                if (cur.frames < kInputHistMaxFrames)
                {
                    cur.frames++;
                }
                return false;
            }
        }

        if (ring.count > 0u)
        {
            ring.head = static_cast<u8>((ring.head + 1u) % kInputHistCap);
        }
        else
        {
            ring.head = 0u;
        }
        InputHistoryEntry& dst = ring.entries[ring.head];
        dst.buttons = sample.buttons;
        dst.mainDir = sample.mainDir;
        dst.cDir = sample.cDir;
        dst.trigState = sample.trigState;
        dst.frames = 1u;
        dst.controllerType = sample.controllerType;
        dst.pad[0] = 0u;
        dst.pad[1] = 0u;
        dst.pad[2] = 0u;
        if (ring.count < kInputHistCap)
        {
            ring.count++;
        }
        return true;
    }

    // Returns entry at `age` (0 = newest top row, count - 1 = oldest), or NULL if out of range.
    inline const InputHistoryEntry* inputHistoryAt(const InputHistoryRing& ring, int age)
    {
        if (age < 0 || age >= static_cast<int>(ring.count) || ring.count > kInputHistCap)
        {
            return NULL;
        }
        int idx = static_cast<int>(ring.head) - age;
        while (idx < 0)
        {
            idx += kInputHistCap;
        }
        return &ring.entries[idx % kInputHistCap];
    }

    // Computes the exact horizontal width (in 4:3 units; multiply by xs for 16:9) of a single row's glyphs.
    // Base 49.0 = 6px outer pad + 18px frames + 6px gap + 13px stick + 6px opposite pad.
    // Each button's advance carries ~3px trailing gap, so non-empty button runs add btnW + 3px.
    inline float inputHistoryRowContentW43(const InputHistoryEntry& e, bool showLabels)
    {
        float btnW = 0.0f;
        if (e.cDir != kHistDirNeutral)
        {
            btnW += showLabels ? 34.0f : 19.0f;
        }
        const u8 ct = e.controllerType;
        if (ct == kViewerWiimote)
        {
            if ((e.buttons & game::kPadWii2) != 0u) btnW += 17.5f;
            if ((e.buttons & game::kPadWii1) != 0u) btnW += 17.5f;
            if ((e.buttons & game::kPadWiiA) != 0u) btnW += 17.5f;
            if ((e.buttons & game::kPadWiiB) != 0u) btnW += 22.5f;
        }
        else if (ct == kViewerNunchuk)
        {
            if ((e.buttons & (game::kPadA | game::kPadWiiA)) != 0u) btnW += 18.5f;
            if ((e.buttons & (game::kPadB | game::kPadWiiB)) != 0u) btnW += 22.5f;
            if ((e.buttons & game::kPadNunchukC) != 0u) btnW += 22.5f;
            if ((e.buttons & game::kPadZ) != 0u) btnW += 22.5f;
            if ((e.buttons & game::kPadWii1) != 0u) btnW += 17.0f;
            if ((e.buttons & game::kPadWii2) != 0u) btnW += 17.0f;
        }
        else
        {
            // GameCube & Classic (and all Action-Normalized frames)
            if ((e.buttons & game::kPadA) != 0u) btnW += 19.5f;
            if ((e.buttons & game::kPadB) != 0u) btnW += 17.5f;
            if ((e.buttons & game::kPadY) != 0u) btnW += 20.5f;
            if ((e.buttons & game::kPadX) != 0u) btnW += 15.0f;
            if (ct != kViewerClassic && (e.buttons & game::kPadZ) != 0u) btnW += 23.5f;
            if (ct == kViewerClassic && (e.buttons & game::kPadClassicZL) != 0u) btnW += 25.0f;
            if (ct == kViewerClassic && (e.buttons & game::kPadClassicZR) != 0u) btnW += 25.0f;
            if ((e.trigState & (kHistTrigLHard | kHistTrigLLight)) != 0u) btnW += 25.0f;
            if ((e.trigState & (kHistTrigRHard | kHistTrigRLight)) != 0u) btnW += 25.0f;
        }
        return btnW > 0.0f ? (49.0f + btnW + 3.0f) : 49.0f;
    }

    // Computes the outer bounding box for Input History inside the 5% SMPTE/Wii CRT safe area,
    // stepping below `avoidTop` (e.g. Brawl's Match Timer or top Timing/Ledgedash band) when
    // horizontally intersecting it (such as Right-docked beside Brawl's Help sidebar).
    inline ui::layout::Box inputHistoryBounds(bool rightSide, bool wide, float topClearY,
                                              float rightSidebarLeft, float maxRowW43, int visibleRows,
                                              float maxBottomY = 456.0f,
                                              const ui::layout::Box* avoidTop = NULL)
    {
        const float xs = ui::layout::xsOf(wide);
        const int rows = visibleRows < 1 ? 1 : (visibleRows > kInputHistVisible ? kInputHistVisible : visibleRows);
        const float w = maxRowW43 * xs;
        const float h = static_cast<float>(rows * kInputHistRowH + kInputHistPadY * 2);
        const float botLim = (maxBottomY >= 120.0f && maxBottomY <= 456.0f) ? maxBottomY : 456.0f;
        float x0;
        if (rightSide)
        {
            float rightEdge = 608.0f - 4.0f * xs;
            if (rightSidebarLeft > 0.0f && rightEdge > rightSidebarLeft - 8.0f * xs)
            {
                rightEdge = rightSidebarLeft - 8.0f * xs;
            }
            x0 = rightEdge - w;
        }
        else
        {
            x0 = 36.0f;
        }
        if (avoidTop != NULL && !ui::layout::empty(*avoidTop)
            && x0 < avoidTop->x1 + 6.0f * xs && x0 + w > avoidTop->x0 - 6.0f * xs)
        {
            const float avoidY = avoidTop->y1 + 6.0f;
            if (topClearY < avoidY)
            {
                topClearY = avoidY;
            }
        }
        float y0 = topClearY > 36.0f ? topClearY : 36.0f;
        if (y0 + h > botLim)
        {
            y0 = botLim - h;
            if (y0 < 24.0f)
            {
                y0 = 24.0f;
            }
        }
        return ui::layout::box(x0, y0, w, h);
    }
}
}
