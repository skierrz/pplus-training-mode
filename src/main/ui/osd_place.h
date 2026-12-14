#pragma once

#include "main/ui/hud_layout.h"

// Native 640x480 screen-space placement for each player's OSD message stack.
// Pure arithmetic shared between osd.cpp and host layout tests.
namespace tm {
namespace osd {
    enum Position {
        kPositionHud = 0,      // above each player's Brawl damage readout
        kPositionSides = 1,    // four lower-screen columns inside safe area
        kPositionTopLeft = 2,  // one row per player from top-left, growing right
        kPositionTopRight = 3, // mirrored from top-right, growing left
        kPositionCount
    };

    // Newest message box centre (x, y) and per-slot step (dx, dy) toward older.
    struct StackPlace {
        float x;
        float y;
        float dx;
        float dy;
    };

    // Right edge of each player's "%" readout in 640x480 2D space, derived from
    // Brawl's info_training.pac (InfoWide SCN0 / Info SCN0 camera + InfPos_TopN).
    static const float kHudRight[4] = {144.0f, 290.0f, 436.0f, 575.0f};
    static const float kHudRight43[4] = {155.0f, 301.0f, 448.0f, 595.0f};
    static const float kDigitsTop = 415.0f;
    static const float kHudGap = 39.0f; // floor 376 px: clears portrait-docked CPU tag (y 382..395) even during glide-in

    static const float kBoxWidth = 114.0f;
    static const float kBoxHeight = 46.0f;
    static const float kBoxGap = 3.0f;
    static const float kPitch = kBoxHeight + kBoxGap; // 49.0 px vertical stack pitch

    // Starting stack offset for a newly posted OSD card's glide-in. Kept compact
    // (+4.9 px on lower stacks) so entering cards never clip Brawl's portrait row
    // (y >= 397) or the recording seek bar (y >= 365) on frame 0..kAnimFrames.
    static const float kEnterFrom = -0.10f;

    static const float kSidesX[4] = {96.0f, 245.0f, 395.0f, 544.0f};
    static const float kSidesY = 360.0f;
    static const float kTopRowGap = 10.0f;
    static const float kTopColGap = 6.0f;

    // `xs`: gfx::xScale() (0.75 on 16:9, 1.0 on 4:3). `floorY`: when positive,
    // highest allowed bottom edge for lower-screen stacks (HUD / Sides) so they
    // clear elements like the recording seek bar. `topY`: when positive, lowest
    // allowed top edge for TopLeft / TopRight rows so they clear top HUD panels.
    // `playerCount`: in 1v1 (<= 2), Sides anchors P1 to the outer left CRT-safe
    // edge and P2 to the outer right CRT-safe edge so Sides is visibly distinct
    // from HUD; in 3P/4P (> 2), Sides uses the four evenly spaced columns.
    // Unknown positions fall back to HUD.
    // Aspect-preserving OSD card width scale (matches gfx::xScale() on both 4:3 and 16:9).
    inline float widthScale(float xs)
    {
        return xs;
    }

    inline StackPlace stackPlace(int position, int player, float xs, float floorY = 0.0f, float topY = 0.0f,
                                 int playerCount = 2)
    {
        StackPlace s;
        s.dx = 0.0f;
        s.dy = -kPitch;
        if (player < 0 || player > 3)
        {
            player = 0;
        }
        float ws = widthScale(xs);
        float halfW = kBoxWidth * ws * 0.5f;
        float halfH = kBoxHeight * 0.5f;
        if (position == kPositionSides)
        {
            if (playerCount <= 2 && player < 2)
            {
                float marginX = xs < 1.0f ? 46.0f : ui::layout::kSafeMarginX;
                s.x = (player == 0) ? (marginX + halfW) : (640.0f - marginX - halfW);
            }
            else
            {
                s.x = kSidesX[player];
            }
            s.y = kSidesY;
        }
        else if (position == kPositionTopLeft || position == kPositionTopRight)
        {
            float marginX = ui::layout::kSafeMarginX;
            float rowPitch = kBoxHeight + kTopRowGap;
            float startY = topY > ui::layout::kSafeMarginY ? topY : ui::layout::kSafeMarginY;
            int rows = playerCount > (player + 1) ? playerCount : (player + 1);
            if (rows > 4)
            {
                rows = 4;
            }
            float stackH = static_cast<float>(rows - 1) * rowPitch + kBoxHeight;
            float maxStartY = (480.0f - ui::layout::kSafeMarginY) - stackH;
            if (startY > maxStartY)
            {
                startY = maxStartY;
            }
            if (startY < ui::layout::kSafeMarginY)
            {
                startY = ui::layout::kSafeMarginY;
            }
            s.y = startY + halfH + player * rowPitch;
            if (position == kPositionTopLeft)
            {
                s.x = marginX + halfW;
                s.dx = (kBoxWidth + kTopColGap) * ws;
            }
            else
            {
                s.x = 640.0f - marginX - halfW;
                s.dx = -(kBoxWidth + kTopColGap) * ws;
            }
            s.dy = 0.0f;
        }
        else
        {
            const float* right = xs < 1.0f ? kHudRight : kHudRight43;
            s.x = right[player] - halfW;
            s.y = kDigitsTop - kHudGap - halfH;
        }
        // Keep the newest box inside the 5% CRT safe area horizontally on both 4:3 and 16:9.
        {
            float minX = ui::layout::kSafeMarginX + halfW;
            float maxX = 640.0f - ui::layout::kSafeMarginX - halfW;
            if (s.x < minX)
            {
                s.x = minX;
            }
            else if (s.x > maxX)
            {
                s.x = maxX;
            }
        }
        if (floorY > 0.0f && position != kPositionTopLeft && position != kPositionTopRight)
        {
            float maxY = floorY - halfH;
            if (s.y > maxY)
            {
                s.y = maxY;
            }
        }
        return s;
    }

    // Maximum non-clipping cards per player for the active position and aspect:
    // TopLeft/TopRight cap horizontally to the 5% CRT safe span [32..608]
    // (6 cards in 16:9, 4 cards in 4:3).
    inline int maxVisibleSlots(int position, float xs, int limit)
    {
        if (limit < 1)
        {
            limit = 1;
        }
        if (position == kPositionTopLeft || position == kPositionTopRight)
        {
            float ws = widthScale(xs);
            float w = kBoxWidth * ws;
            float step = (kBoxWidth + kTopColGap) * ws;
            float avail = 640.0f - 2.0f * ui::layout::kSafeMarginX;
            int fit = (step > 0.0f && avail >= w) ? (1 + static_cast<int>((avail - w) / step)) : 1;
            if (fit < 1)
            {
                fit = 1;
            }
            if (limit > fit)
            {
                limit = fit;
            }
        }
        return limit;
    }
}
}
