#pragma once

#include <string.h>
#include <types.h>

#include "main/game/techniques.h"
#include "main/ui/state_colors.h"

// Pure host-testable 31-frame Project+ Ledgedash HUD cell layout, phase-run
// anchoring, and deterministic 6-pass 1D collision-free slot relaxation.
// Zero Brawl headers; compiles identically on PowerPC (MWCC 4.2) and PC host.
namespace tm {
namespace ui {
    enum {
        kLedgeHudCells = 31,
        kLedgeHudSlots = 4
    };

    enum LedgeHudResultGrade {
        kLedgeGradeGood = 0,    // >= 6f GALINT (Ice-Aqua matching GALINT cells)
        kLedgeGradeWarn = 1,    // 1..5f GALINT (CVD-safe Warn Gold)
        kLedgeGradeBad = 2,     // <= 0f Vuln, No XLU, SD, Tourney Winner (CVD-safe Bad)
        kLedgeGradeNeutral = 3  // Idle / Frame Advance live Step NN / 31
    };

    enum LedgeHudSpecialOutcome {
        kLedgeSpecialNone = 0,
        kLedgeSpecialSd = 1,
        kLedgeSpecialSdFastfall = 2,
        kLedgeSpecialTourneyWinner = 3,
        kLedgeSpecialLandedNoDodge = 4
    };

    struct LedgeHudInput {
        const u8* rawCells;
        int rawCount;
        s16 galint;
        s16 ledgeFrames;
        u8 noXlu;
        u8 grabCount;
        u8 hasFastfall;
        u8 specialOutcome; // LedgeHudSpecialOutcome
        u8 liveStep;       // 0 = completed rep; 1..31 = Frame Advance in-progress step
    };

    struct LedgeHudView {
        u8 cells[kLedgeHudCells]; // LedgedashCellToken
        s8 runMin[kLedgeHudSlots]; // 0=Ledge, 1=Air, 2=Land, 3=Outcome; -1 if absent
        s8 runMax[kLedgeHudSlots];
        s16 dropFrame;  // 1-based drop frame (ledgeFrames - 1 clamped >= 1; 0 = '--')
        s16 airFrames;
        s16 landFrames;
        s16 galint;
        u8 hasFastfall;
        u8 noXlu;
        u8 grabCount;
        u8 specialOutcome;
        u8 liveStep;
        u8 resultGrade; // LedgeHudResultGrade
        u8 hasData;
    };

#if defined(TM_MODULE_EXTRA) && defined(__MWERKS__) && !defined(TM_DEFINE_LEDGEDASH_CORE)
    void buildLedgeHudView(const LedgeHudInput& in, LedgeHudView& out);
    void relaxLedgeSlotCenters(const float* desiredCx, const float* widths, int count,
                               float leftEdge, float rightEdge, float minGap, float* outCx);
#else
#ifdef TM_DEFINE_LEDGEDASH_CORE
#define TM_LEDGE_CORE_FN
#else
#define TM_LEDGE_CORE_FN static inline
#endif
    static inline u8 ledgeRawToToken(u8 rawCell, bool noXlu)
    {
        switch (rawCell)
        {
        case game::kCellLedge:    return kLedgeTokLedge;
        case game::kCellFall:     return kLedgeTokFall;
        case game::kCellFastfall: return kLedgeTokFastfall;
        case game::kCellJump:     return kLedgeTokJump;
        case game::kCellAirdodge: return kLedgeTokDodge;
        case game::kCellLanding:  return noXlu ? kLedgeTokVuln : kLedgeTokLand;
        case game::kCellAttack:   return kLedgeTokAttack;
        case game::kCellGalint:   return kLedgeTokGalint;
        default:                  return kLedgeTokLand;
        }
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    TM_LEDGE_CORE_FN void buildLedgeHudView(const LedgeHudInput& in, LedgeHudView& out)
    {
        memset(&out, 0, sizeof(out));
        for (int s = 0; s < kLedgeHudSlots; s++)
        {
            out.runMin[s] = -1;
            out.runMax[s] = -1;
        }
        if (in.rawCells == NULL || in.rawCount <= 0)
        {
            out.resultGrade = kLedgeGradeNeutral;
            return;
        }

        out.hasData = 1;
        out.galint = in.galint;
        out.noXlu = in.noXlu;
        out.grabCount = in.grabCount;
        out.specialOutcome = in.specialOutcome;
        out.liveStep = in.liveStep;

        int rawN = in.rawCount;
        if (rawN > game::kLedgeCells)
        {
            rawN = game::kLedgeCells;
        }

        // Count full-rep phase totals (never truncated by the 31-cell window).
        int nLedge = 0;
        int nAir = 0;
        int nLand = 0;
        bool sawFf = (in.hasFastfall != 0);
        for (int i = 0; i < rawN; i++)
        {
            u8 c = in.rawCells[i];
            if (c == game::kCellLedge)
            {
                nLedge++;
            }
            else if (c == game::kCellFall || c == game::kCellJump || c == game::kCellAirdodge)
            {
                nAir++;
            }
            else if (c == game::kCellFastfall)
            {
                nAir++;
                sawFf = true;
            }
            else if (c == game::kCellLanding)
            {
                nLand++;
            }
        }
        if (in.ledgeFrames > nLedge)
        {
            nLedge = in.ledgeFrames;
        }
        out.dropFrame = (in.liveStep != 0 && nAir == 0 && nLand == 0) ? 0
                        : static_cast<s16>(nLedge >= 2 ? (nLedge - 1) : (nLedge > 0 ? 1 : 0));
        out.airFrames = static_cast<s16>(nAir);
        out.landFrames = static_cast<s16>(nLand);
        out.hasFastfall = sawFf ? 1 : 0;

        // Map recorded cells into the exact 31-frame P+ invincibility budget.
        int leadLedge = 0;
        while (leadLedge < rawN && in.rawCells[leadLedge] == game::kCellLedge)
        {
            leadLedge++;
        }
        int first = 0;
        int visFrames = rawN;
        if (in.liveStep != 0)
        {
            if (visFrames > kLedgeHudCells)
            {
                first = visFrames - kLedgeHudCells;
                visFrames = kLedgeHudCells;
            }
        }
        else if (rawN > kLedgeHudCells)
        {
            if (leadLedge > 22)
            {
                first = rawN - kLedgeHudCells;
            }
            visFrames = kLedgeHudCells;
        }

        int pos = 0;
        for (int i = 0; i < visFrames && pos < kLedgeHudCells; i++)
        {
            int srcIdx = first + i;
            u8 raw = in.rawCells[srcIdx];
            u8 tok = ledgeRawToToken(raw, in.noXlu != 0);
            if (in.liveStep == 0 && in.noXlu == 0 && srcIdx >= kLedgeHudCells
                && raw == game::kCellLanding)
            {
                tok = kLedgeTokVuln;
            }
            out.cells[pos++] = tok;
        }

        if (in.liveStep == 0 && in.noXlu == 0 && in.galint > 0
            && in.specialOutcome != kLedgeSpecialSd && in.specialOutcome != kLedgeSpecialSdFastfall
            && in.specialOutcome != kLedgeSpecialTourneyWinner)
        {
            int gCount = in.galint;
            for (int i = 0; i < gCount && pos < kLedgeHudCells; i++)
            {
                out.cells[pos++] = kLedgeTokGalint;
            }
        }

        // Record contiguous [min, max] cell spans for the 4 bottom summary slots.
        for (int i = 0; i < pos; i++)
        {
            u8 tok = out.cells[i];
            int grp = 3;
            if (tok == kLedgeTokLedge)
            {
                grp = 0;
            }
            else if (tok == kLedgeTokFall || tok == kLedgeTokFastfall || tok == kLedgeTokJump
                     || tok == kLedgeTokDodge)
            {
                grp = 1;
            }
            else if (tok == kLedgeTokLand || tok == kLedgeTokVuln)
            {
                grp = 2;
            }
            else
            {
                grp = 3;
            }
            if (out.runMin[grp] < 0)
            {
                out.runMin[grp] = static_cast<s8>(i);
            }
            out.runMax[grp] = static_cast<s8>(i);
        }

        // Result text color grade.
        if (in.liveStep != 0)
        {
            out.resultGrade = kLedgeGradeNeutral;
        }
        else if (in.noXlu != 0 || in.specialOutcome == kLedgeSpecialSd
                 || in.specialOutcome == kLedgeSpecialSdFastfall
                 || in.specialOutcome == kLedgeSpecialTourneyWinner || in.galint <= 0)
        {
            out.resultGrade = kLedgeGradeBad;
        }
        else if (in.galint >= 6)
        {
            out.resultGrade = kLedgeGradeGood;
        }
        else
        {
            out.resultGrade = kLedgeGradeWarn;
        }
    }

    // Deterministic 6-pass 1D collision-free relaxation for Block-Centered bottom labels.
    // Anchors each slot beneath its contiguous color run while guaranteeing zero overlap
    // and strict containment within [leftEdge, rightEdge] across both 16:9 and 4:3.
    TM_LEDGE_CORE_FN void relaxLedgeSlotCenters(const float* desiredCx, const float* widths, int count,
                                                float leftEdge, float rightEdge, float minGap, float* outCx)
    {
        if (count <= 0 || desiredCx == NULL || widths == NULL || outCx == NULL)
        {
            return;
        }
        for (int i = 0; i < count; i++)
        {
            outCx[i] = desiredCx[i];
        }
        for (int pass = 0; pass < 6; pass++)
        {
            for (int i = 0; i < count; i++)
            {
                float hw = widths[i] * 0.5f;
                float lo = leftEdge + hw;
                float hi = rightEdge - hw;
                if (outCx[i] < lo) outCx[i] = lo;
                if (outCx[i] > hi) outCx[i] = hi;
            }
            for (int i = 0; i < count - 1; i++)
            {
                float need = (widths[i] + widths[i + 1]) * 0.5f + minGap;
                float dist = outCx[i + 1] - outCx[i];
                if (dist < need)
                {
                    float push = (need - dist) * 0.5f;
                    outCx[i] -= push;
                    outCx[i + 1] += push;
                }
            }
            float lastHi = rightEdge - widths[count - 1] * 0.5f;
            if (outCx[count - 1] > lastHi)
            {
                outCx[count - 1] = lastHi;
            }
            for (int i = count - 2; i >= 0; i--)
            {
                float need = (widths[i] + widths[i + 1]) * 0.5f + minGap;
                if (outCx[i + 1] - outCx[i] < need)
                {
                    outCx[i] = outCx[i + 1] - need;
                }
            }
            float firstLo = leftEdge + widths[0] * 0.5f;
            if (outCx[0] < firstLo)
            {
                outCx[0] = firstLo;
            }
            for (int i = 1; i < count; i++)
            {
                float need = (widths[i - 1] + widths[i]) * 0.5f + minGap;
                if (outCx[i] - outCx[i - 1] < need)
                {
                    outCx[i] = outCx[i - 1] + need;
                }
            }
        }
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
#undef TM_LEDGE_CORE_FN
#endif
}
}
