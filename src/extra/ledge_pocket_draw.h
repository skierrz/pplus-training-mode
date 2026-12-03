#pragma once

#include <string.h>
#include <types.h>

#include "extra/stage_geom_math.h"
#include "main/game/match.h"

// Pure host-testable cliff-hang box geometry + 3D GX world-space renderer for
// Display > Boxes & Heatmap > Ledge-Grab Box (P+ 3.2.1 grCollStatus +0x3C..+0x4C).
namespace tm {
namespace extra {
    struct CliffHangParams {
        float offX;
        float offY;
        float width;
        float height;
        float back;
    };

    struct LedgeRect2D {
        float minX;
        float maxX;
        float minY;
        float maxY;
    };

    struct LedgePocketSide {
        float lipX;
        float lipY;
        LedgeRect2D snapBox;
    };

    struct LedgePocketGeom {
        u8 valid;
        LedgePocketSide sides[2];
    };

    struct FighterCliffBoxes {
        u8 hasForward;
        u8 hasReverse;
        LedgeRect2D forward;
        LedgeRect2D reverse;
    };

    static inline void sanitizeCliffHangParams(const CliffHangParams& raw, CliffHangParams& out)
    {
        out.offX = (raw.offX >= -24.0f && raw.offX <= 24.0f) ? raw.offX : -4.0f;
        out.offY = (raw.offY >= -10.0f && raw.offY <= 32.0f) ? raw.offY : 9.0f;
        out.width = (raw.width >= 2.0f && raw.width <= 40.0f) ? raw.width : 10.0f;
        out.height = (raw.height >= 2.0f && raw.height <= 40.0f) ? raw.height : 10.0f;
        out.back = (raw.back >= 0.0f && raw.back <= 40.0f) ? raw.back : 0.0f;
    }

    // Stage-anchored origin snap pocket for both ledges (where a fighter facing
    // the stage with `raw` cliff-hang parameters snaps to the lip).
    static inline bool computeLedgePocketGeom(const StageGeometry& g, const CliffHangParams& raw, LedgePocketGeom& out)
    {
        memset(&out, 0, sizeof(out));
        if (!g.floor.valid || !g.hasLedges)
        {
            return false;
        }
        CliffHangParams p;
        sanitizeCliffHangParams(raw, p);
        for (int s = 0; s < 2; s++)
        {
            const LedgeInfo& lip = (s == 0) ? g.leftLedge : g.rightLedge;
            LedgePocketSide& d = out.sides[s];
            float outDir = (lip.dir >= 0.0f) ? -1.0f : 1.0f;
            float gx0 = lip.x + outDir * p.offX;
            float gx1 = lip.x + outDir * p.width;
            d.lipX = lip.x;
            d.lipY = lip.y;
            d.snapBox.minX = gx0 < gx1 ? gx0 : gx1;
            d.snapBox.maxX = gx0 < gx1 ? gx1 : gx0;
            d.snapBox.minY = lip.y - (p.offY + p.height);
            d.snapBox.maxY = lip.y - p.offY;
        }
        out.valid = 1;
        return true;
    }

    // Live fighter-attached forward (and optional reverse) cliff-hang boxes.
    static inline void computeFighterCliffBoxes(float posX, float posY, float lr, const CliffHangParams& raw,
                                                FighterCliffBoxes& out)
    {
        memset(&out, 0, sizeof(out));
        CliffHangParams p;
        sanitizeCliffHangParams(raw, p);
        float dir = (lr < 0.0f) ? -1.0f : 1.0f;
        float x0 = posX + dir * p.offX;
        float x1 = posX + dir * p.width;
        out.hasForward = 1;
        out.forward.minX = x0 < x1 ? x0 : x1;
        out.forward.maxX = x0 < x1 ? x1 : x0;
        out.forward.minY = posY + p.offY;
        out.forward.maxY = posY + p.offY + p.height;
        if (p.back > 0.05f)
        {
            float rx0 = posX;
            float rx1 = posX - dir * p.back;
            out.hasReverse = 1;
            out.reverse.minX = rx0 < rx1 ? rx0 : rx1;
            out.reverse.maxX = rx0 < rx1 ? rx1 : rx0;
            out.reverse.minY = out.forward.minY;
            out.reverse.maxY = out.forward.maxY;
        }
    }

    // Draws 3D GX ledge-grab pockets and fighter cliff-hang boxes when enabled.
    void ledgePocketDraw3d(const game::MatchState& match);
}
}
