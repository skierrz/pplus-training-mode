#pragma once

#include <types.h>

#include "extra/fighter_swap_core.h"
#include "main/game/pad_inmatch.h"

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
    static inline const u8* miniCssGmKinds()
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
    static inline int miniCssRosterIndex(int cell)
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
    static inline u8 miniCssCellForRoster(u8 rosterIdx)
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
    static inline u8 miniCssMove(u8 curCell, int dCol, int dRow)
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
        float panelL, panelR, panelT, panelB;
        float hdrH;
        float gridX, gridY;
        float cellW, cellH;
        float gapX, gapY;
        float iconSize;
    };

    // Computes crisp 4:3-virtual geometry strictly inside the options pane of
    // both Category Rail (x=[196, 588], y=[69, 391]) and Top Tabs (x=[42, 588],
    // y=[80, 391]), matching Lab menu's 16:9 horizontal scale via ui::style::cx/w.
    static inline MiniCssLayout miniCssLayout(bool railMode)
    {
        MiniCssLayout lo;
        lo.panelL = railMode ? 202.0f : 72.0f;
        lo.panelR = railMode ? 582.0f : 558.0f;
        lo.panelT = railMode ? 74.0f : 84.0f;
        lo.panelB = 360.0f; // 6 px clean margin above kLabDescTop (366.0)
        lo.hdrH = 30.0f;
        lo.gapX = 4.0f;
        lo.gapY = 3.0f;
        float padX = 10.0f;
        float padTop = 5.0f;
        float padBot = 5.0f;
        float innerW = (lo.panelR - lo.panelL) - 2.0f * padX;
        float innerH = (lo.panelB - (lo.panelT + lo.hdrH)) - padTop - padBot;
        lo.cellW = (innerW - lo.gapX * static_cast<float>(kMiniCssCols - 1)) / static_cast<float>(kMiniCssCols);
        lo.cellH = (innerH - lo.gapY * static_cast<float>(kMiniCssRows - 1)) / static_cast<float>(kMiniCssRows);
        lo.gridX = lo.panelL + padX;
        lo.gridY = lo.panelT + lo.hdrH + padTop;
        float minDim = lo.cellW < lo.cellH ? lo.cellW : lo.cellH;
        lo.iconSize = minDim - 6.0f;
        if (lo.iconSize > 32.0f)
        {
            lo.iconSize = 32.0f;
        }
        return lo;
    }

    static inline void miniCssCellRect(const MiniCssLayout& lo, int cell, float& outX, float& outY)
    {
        int row = cell / kMiniCssCols;
        int col = cell % kMiniCssCols;
        outX = lo.gridX + static_cast<float>(col) * (lo.cellW + lo.gapX);
        outY = lo.gridY + static_cast<float>(row) * (lo.cellH + lo.gapY);
    }

    // Matches native Brawl CSS: X/Y cycles costumes on GCC/Classic (never L/R),
    // Wii Remote uses A, and Nunchuk uses C/2. Returns true if costume changed.
    static inline bool miniCssCostumeStep(u32 controllerType, u32 pressed, u8 maxCostume, u8& costume)
    {
        if (maxCostume == 0)
        {
            return false;
        }
        u32 prevMask = 0u;
        u32 nextMask = 0u;
        if (controllerType == game::kPadTypeWiimote)
        {
            nextMask = game::kPadWiiA;
        }
        else if (controllerType == game::kPadTypeNunchuk)
        {
            prevMask = game::kPadNunchukC;
            nextMask = game::kPadWii2;
        }
        else
        {
            prevMask = game::kPadX;
            nextMask = game::kPadY;
        }
        if ((pressed & (prevMask | nextMask)) == 0u)
        {
            return false;
        }
        bool prev = (pressed & prevMask) != 0u;
        costume = prev ? (costume == 0 ? maxCostume : static_cast<u8>(costume - 1))
                       : (costume >= maxCostume ? 0u : static_cast<u8>(costume + 1));
        return true;
    }
}
}
