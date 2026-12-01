#pragma once

#include <types.h>

#include "extra/fighter_swap_core.h"

// Pure, host-testable 8x6 Mini-CSS roster grid order, navigation, and layout
// geometry for mid-match Stage & Cast > Fighter Swap.
namespace tm {
namespace extra {
    enum {
        kMiniCssCols = 8,
        kMiniCssRows = 6,
        kMiniCssSlots = kMiniCssCols * kMiniCssRows, // 48 slots for 45 fighters
        kMiniCssCount = kFighterSwapCount            // 45 fighters
    };

    // Authentic P+ 3.2.1 CSS visual order (row-by-row, left-to-right), with
    // Hold-L variants (Sopo, Giga Bowser, Wario-Man) placed neatly on row 5.
    inline const u8* miniCssGmKinds()
    {
        static const u8 kOrder[kMiniCssCount] = {
            // Row 0: Mario .. Diddy Kong
            0x00, 0x09, 0x0D, 0x17, 0x05, 0x0C, 0x01, 0x1C,
            // Row 1: Captain Falcon .. Sheik
            0x0A, 0x07, 0x15, 0x29, 0x02, 0x28, 0x0E, 0x0F,
            // Row 2: Ganondorf .. Lucario
            0x16, 0x08, 0x27, 0x33, 0x20, 0x22, 0x1E, 0x24,
            // Row 3: Samus .. Marth
            0x03, 0x04, 0x0B, 0x1B, 0x06, 0x18, 0x23, 0x13,
            // Row 4: Roy .. Snake
            0x32, 0x25, 0x14, 0x26, 0x10, 0x19, 0x1A, 0x2A,
            // Row 5: Sonic, Knuckles, Sopo, Giga Bowser, Wario-Man
            0x2B, 0x35, 0x11, 0x2C, 0x2D
        };
        return kOrder;
    }

    // Maps grid cell 0..44 -> alphabetical fighterSwapRoster() index 0..44.
    inline int miniCssRosterIndex(int cell)
    {
        if (cell < 0 || cell >= kMiniCssCount)
        {
            return 0;
        }
        u8 gm = miniCssGmKinds()[cell];
        const FighterSwapEntry* r = fighterSwapRoster();
        for (int i = 0; i < kFighterSwapCount; i++)
        {
            if (r[i].gmKind == gm)
            {
                return i;
            }
        }
        return 0;
    }

    // Reverse lookup: alphabetical fighterSwapRoster() index -> grid cell 0..44.
    inline u8 miniCssCellForRoster(u8 rosterIdx)
    {
        const FighterSwapEntry* e = fighterSwapAt(static_cast<int>(rosterIdx));
        if (e == NULL)
        {
            return 0;
        }
        const u8* order = miniCssGmKinds();
        for (int i = 0; i < kMiniCssCount; i++)
        {
            if (order[i] == e->gmKind)
            {
                return static_cast<u8>(i);
            }
        }
        return 0;
    }

    // Moves cursor across the 8x6 grid with clean wraparound, never landing on
    // empty trailing cells (45..47). Supports arbitrary offsets and diagonals.
    inline u8 miniCssMove(u8 curCell, int dCol, int dRow)
    {
        int idx = curCell < kMiniCssCount ? static_cast<int>(curCell) : 0;
        int row = idx / kMiniCssCols;
        int col = idx % kMiniCssCols;

        if (dCol != 0)
        {
            int rowStart = row * kMiniCssCols;
            int rowLen = kMiniCssCount - rowStart;
            if (rowLen > kMiniCssCols)
            {
                rowLen = kMiniCssCols;
            }
            col = ((col + dCol) % rowLen + rowLen) % rowLen;
        }

        if (dRow != 0)
        {
            int dir = dRow > 0 ? 1 : -1;
            row = ((row + dRow) % kMiniCssRows + kMiniCssRows) % kMiniCssRows;
            for (int step = 0; step < kMiniCssRows; step++)
            {
                int cand = row * kMiniCssCols + col;
                if (cand < kMiniCssCount)
                {
                    return static_cast<u8>(cand);
                }
                row = (row + dir + kMiniCssRows) % kMiniCssRows;
            }
        }
        return static_cast<u8>(row * kMiniCssCols + col);
    }

    struct MiniCssLayout {
        float panelL;
        float panelT;
        float panelR;
        float panelB;
        float hdrH;
        float gridX;
        float gridY;
        float cellW;
        float cellH;
        float gapX;
        float gapY;
        float iconSize;
    };

    // Virtual 640x480 layout inside the active Lab Menu content pane (caller
    // scales X via ui::style::cx() / ui::style::w() for dual 16:9 + 4:3).
    inline MiniCssLayout miniCssLayout(bool railMode)
    {
        MiniCssLayout lo;
        if (railMode)
        {
            lo.panelL = 204.0f;
            lo.panelR = 590.0f;
            lo.panelT = 70.0f;
            lo.panelB = 360.0f;
            lo.hdrH = 28.0f;
            lo.cellW = 44.0f;
            lo.cellH = 38.0f;
            lo.gapX = 3.0f;
            lo.gapY = 4.0f;
            lo.iconSize = 26.0f;
        }
        else
        {
            lo.panelL = 52.0f;
            lo.panelR = 588.0f;
            lo.panelT = 92.0f;
            lo.panelB = 360.0f;
            lo.hdrH = 28.0f;
            lo.cellW = 62.0f;
            lo.cellH = 34.0f;
            lo.gapX = 4.0f;
            lo.gapY = 4.0f;
            lo.iconSize = 24.0f;
        }
        float totalW = static_cast<float>(kMiniCssCols) * lo.cellW + static_cast<float>(kMiniCssCols - 1) * lo.gapX;
        float totalH = static_cast<float>(kMiniCssRows) * lo.cellH + static_cast<float>(kMiniCssRows - 1) * lo.gapY;
        lo.gridX = lo.panelL + ((lo.panelR - lo.panelL) - totalW) * 0.5f;
        float bodyTop = lo.panelT + lo.hdrH;
        lo.gridY = bodyTop + ((lo.panelB - bodyTop) - totalH) * 0.5f;
        return lo;
    }

    inline void miniCssCellRect(const MiniCssLayout& lo, int cell, float& x, float& y)
    {
        int row = cell / kMiniCssCols;
        int col = cell % kMiniCssCols;
        x = lo.gridX + static_cast<float>(col) * (lo.cellW + lo.gapX);
        y = lo.gridY + static_cast<float>(row) * (lo.cellH + lo.gapY);
    }
}
}
