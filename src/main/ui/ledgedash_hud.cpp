#include "main/ui/ledgedash_hud.h"

#include <cstdio>

#ifdef TM_MODULE_EXTRA
#include "extra/hud_draw.h"
#include "extra/net_alloc.h"
#endif
#include "main/game/freeze.h"
#include "main/game/techniques.h"
#include "main/game/tracker.h"
#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/settings.h"
#include "main/ui/hud_layout.h"
#include "main/ui/match_hud.h"
#include "main/ui/menu.h"
#include "main/ui/state_colors.h"
#include "main/ui/style.h"
#include "shared/game/scene.h"

// Minimal neutral Ledgedash HUD: displays a per-frame bar for the last
// ledgedash (kept for 300 frames), a standardized top summary strip (GALINT,
// hang frames, and airdodge angle), and a compact 1-line color legend.
namespace tm {
namespace ui {
    using main::settings;

    enum { kLifetime = 240, kFadeInFrames = 2, kFadeOutFrames = 20, kMaxCells = 64, kFixedCells = 50 };

    static u8 s_seenDismissGen = 0;
    static s32 s_dismissedDone = game::kNoFrame;
    static u32 s_dismissedSeq = 0;

    void ledgedashHudReset()
    {
        s_seenDismissGen = menuScratch()[kLedgeDismissScratchOffset];
        s_dismissedDone = game::kNoFrame;
        s_dismissedSeq = 0;
    }

    void ledgedashHudDismiss()
    {
        s_seenDismissGen = menuScratch()[kLedgeDismissScratchOffset];
        const game::Ledgedash* lp = game::lastLedgedash();
        if (lp != NULL)
        {
            s_dismissedDone = lp->done;
            s_dismissedSeq = lp->seq;
        }
    }

    // Maps Ledgedash cell types to unified Layer 2 ActionStateColor tokens.
    static const u8 kCellStates[game::kCellTypes] = {
        kStateColorLedge,      // ledge
        kStateColorDrop,       // fall / drop
        kStateColorActionable, // jump
        kStateColorDodge,      // airdodge
        kStateColorLag,        // landing (flat matte dead ash-slate)
        kStateColorStrike,     // attack
        kStateColorLag,        // other
        kStateColorGalint      // GALINT (ice-aqua)
    };

#ifndef TM_MODULE_EXTRA
#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void drawOutlined(float x, float y, const char* s, gfx::Rgba col, gfx::Rgba outCol, float sx, float sy,
                             float xs)
    {
        gfx::textOutlined(x, y, s, col, outCol, sx, sy, xs, 1.0f);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
#endif

    void ledgedashHudSyncDismiss()
    {
        u8 gen = menuScratch()[kLedgeDismissScratchOffset];
        if (gen != s_seenDismissGen)
        {
            s_seenDismissGen = gen;
            const game::Ledgedash* lp = game::lastLedgedash();
            if (lp != NULL)
            {
                s_dismissedDone = lp->done;
                s_dismissedSeq = lp->seq;
            }
        }
    }

    bool ledgedashHudVisible()
    {
        const game::Ledgedash* lp = game::lastLedgedash();
        if (lp == NULL)
        {
            return false;
        }
        const game::Ledgedash& l = *lp;
        u8 gen = menuScratch()[kLedgeDismissScratchOffset];
        if (gen != s_seenDismissGen)
        {
            s_seenDismissGen = gen;
            s_dismissedDone = l.done;
            s_dismissedSeq = l.seq;
        }
        if (l.seq != 0u)
        {
            if (l.seq == s_dismissedSeq)
            {
                return false;
            }
        }
        else if (l.done == s_dismissedDone)
        {
            return false;
        }
        s32 now = game::trackerFrame();
        return settings().general.ledgeHud && l.done != game::kNoFrame && now >= l.done
               && now - l.done < kLifetime && l.count > 0;
    }

    int ledgedashCells()
    {
        return kFixedCells;
    }

    void drawLedgedashHud()
    {
        const game::Ledgedash* lp = game::lastLedgedash();
        if (lp == NULL)
        {
            return;
        }
        const game::Ledgedash& l = *lp;
        const main::GeneralSettings& g = settings().general;
        int galint = !l.noXlu && l.galint > 0 ? l.galint : 0;
        int max = ledgedashCells();
        int frames = l.count;
        int first = 0;
        if (frames + galint > max)
        {
            // Keep the end of the ledgedash: the oldest cells (on the ledge) go.
            int over = frames + galint - max;
            first = over < frames ? over : frames;
            frames -= first;
            if (frames + galint > max)
            {
                galint = max - frames;
            }
        }
        int n = frames + galint;
        if (n <= 0)
        {
            return;
        }
        s32 now = game::trackerFrame();
        s32 age = now - l.done;
        float alpha = 1.0f;
        if (!game::frozen())
        {
            if (age < kFadeInFrames)
            {
#ifdef TM_MODULE_EXTRA
                alpha = style::easeOutCubic(extra::i2f(age + 1) / static_cast<float>(kFadeInFrames));
#else
                alpha = style::easeOutCubic(static_cast<float>(age + 1) / static_cast<float>(kFadeInFrames));
#endif
            }
            else if (age >= kLifetime - kFadeOutFrames)
            {
                s32 rem = kLifetime - age;
                if (rem <= 0)
                {
                    return;
                }
#ifdef TM_MODULE_EXTRA
                float u = extra::i2f(rem) / static_cast<float>(kFadeOutFrames + 1);
#else
                float u = static_cast<float>(rem) / static_cast<float>(kFadeOutFrames + 1);
#endif
                alpha = u * (0.4f + 0.6f * u);
            }
        }
        bool wide = gfx::widescreen();
        u8 cbMode = activeColorblindMode();
#ifdef TM_MODULE_EXTRA
        gfx::Rgba cells[kMaxCells];
        for (int k = 0; k < n; k++)
        {
            u8 type = static_cast<u8>(k < frames ? l.cells[first + k] : game::kCellGalint);
            u8 stCol = type < game::kCellTypes ? kCellStates[type] : static_cast<u8>(kStateColorLag);
            cells[k] = stateColor(stCol, cbMode);
        }
        int ptrCell = frames < n ? frames : (n - 1);
        const bool showLegend = g.ledgePanel != 0 && (game::frozen() || g.frameAdvance != 0);
        extra::TimingLegendItem leg[6];
        char capBuf[20];
        if (showLegend)
        {
            static const char kLegNames[] = "Ledge\0Drop\0Jump\0Dodge\0Land\0GALINT";
            static const u8 kLegCells[6] = {
                game::kCellLedge, game::kCellFall, game::kCellJump,
                game::kCellAirdodge, game::kCellLanding, game::kCellGalint
            };
            const char* p = kLegNames;
            for (int i = 0; i < 6; i++)
            {
                leg[i].swatch = stateColor(kCellStates[kLegCells[i]], cbMode);
                leg[i].label = p;
                while (*p++ != '\0') {}
            }
        }
        else if (l.noXlu)
        {
            if (l.grabCount > 5) snprintf(capBuf, sizeof(capBuf), "LIMIT %d/5", l.grabCount);
            else snprintf(capBuf, sizeof(capBuf), "NO GALINT");
        }
        else if (l.galint > 0)
        {
            snprintf(capBuf, sizeof(capBuf), "GALINT +%df", l.galint);
        }
        else
        {
            snprintf(capBuf, sizeof(capBuf), "NO GALINT");
        }
        extra::drawTimingBar(cells, n, ptrCell, showLegend ? leg : NULL, showLegend ? 6 : 0,
                             showLegend ? NULL : capBuf, wide, NULL, NULL, NULL, alpha);
        if (g.ledgePanel)
        {
            char galintBuf[20];
            char ledgeBuf[16];
            char angleBuf[20];
            gfx::Rgba galintCol = gradeColor(kGradeBad, cbMode);
            if (l.noXlu)
            {
                galintCol = gradeColor(kGradeOkay, cbMode);
                if (l.grabCount > 5)
                {
                    snprintf(galintBuf, sizeof(galintBuf), "None (%d/5)", l.grabCount);
                }
                else
                {
                    snprintf(galintBuf, sizeof(galintBuf), "None");
                }
            }
            else
            {
                galintCol = gradeColor(l.galint > 0 ? kGradeGood : kGradeBad, cbMode);
                snprintf(galintBuf, sizeof(galintBuf), l.galint > 0 ? "+%df" : "%df", l.galint);
            }
            snprintf(ledgeBuf, sizeof(ledgeBuf), "%df", l.ledgeFrames);
            if (l.hasAngle)
            {
                snprintf(angleBuf, sizeof(angleBuf), "%.1f deg", l.angle);
            }
            else
            {
                snprintf(angleBuf, sizeof(angleBuf), "--");
            }
            extra::StatPlateRow rows[3] = {
                {"GALINT", galintBuf, galintCol},
                {"On Ledge", ledgeBuf, style::kHudTextValue},
                {"Angle", angleBuf, style::kHudTextValue}
            };
            extra::drawStatPlate(rows, 3, extra::hudViewerColumnBottom(wide), wide, alpha);
        }
#else
        float xs = layout::xsOf(wide);
        layout::Box bar = layout::frameBarBox(n, wide);
        float barW = bar.x1 - bar.x0;
        float barH = bar.y1 - bar.y0;
        float barCx = (bar.x0 + bar.x1) * 0.5f;
        gfx::Rgba troughCol = style::scaleAlpha(style::kHudTroughBg, alpha);
        gfx::Rgba outCol = style::scaleAlpha(style::kHudOutlineEdge, alpha);
        gfx::Rgba primCol = style::scaleAlpha(style::kHudTextPrimary, alpha);
        gfx::Rgba sheenCol = style::scaleAlpha(style::kHudCellSheen, alpha);

        // Zone 1: 6-swatch legend only during Frame Advance; crisp GALINT token during live 60 fps play.
        if (g.ledgePanel && (game::frozen() || g.frameAdvance != 0))
        {
            static const char* const kLegNames[6] = {"Ledge", "Drop", "Jump", "Dodge", "Land", "GALINT"};
            static const u8 kLegCells[6] = {
                game::kCellLedge, game::kCellFall, game::kCellJump,
                game::kCellAirdodge, game::kCellLanding, game::kCellGalint
            };
            float lScale = style::scaleForCap(layout::kKeyCap);
            float swW = layout::kKeySwatch * xs;
            float swGap = 3.5f * xs;
            float itemGap = 7.0f * xs;
            float lWidths[6];
            float totalW = 0.0f;
            for (int i = 0; i < 6; i++)
            {
                lWidths[i] = gfx::textWidth(kLegNames[i], lScale);
                totalW += swW + swGap + lWidths[i] + (i < 5 ? itemGap : 0.0f);
            }
            layout::Box hdrBox = layout::ledgeHeaderBox(wide);
            float availW = (hdrBox.x1 - hdrBox.x0) - 4.0f * xs;
            float sx = (totalW > availW && totalW > 0.0f) ? (lScale * availW / totalW) : lScale;
            float drawTotalW = totalW > availW ? availW : totalW;
            float lx0 = barCx - drawTotalW * 0.5f;
            if (lx0 + drawTotalW > hdrBox.x1 - 2.0f * xs)
            {
                lx0 = hdrBox.x1 - 2.0f * xs - drawTotalW;
            }
            if (lx0 < hdrBox.x0 + 2.0f * xs)
            {
                lx0 = hdrBox.x0 + 2.0f * xs;
            }
            float ratio = lScale > 0.0f ? (sx / lScale) : 1.0f;
            float swY = layout::kKeyLabelTop + (layout::kKeyCap - layout::kKeySwatch) * 0.5f;
            float curX = lx0;
            for (int i = 0; i < 6; i++)
            {
                gfx::fillRect(curX - 1.0f * xs, swY - 1.0f, swW + 2.0f * xs, layout::kKeySwatch + 2.0f, troughCol);
                gfx::fillRect(curX, swY, swW, layout::kKeySwatch,
                              style::scaleAlpha(stateColor(kCellStates[kLegCells[i]], cbMode), alpha));
                curX += (swW + swGap + lWidths[i] + itemGap) * ratio;
            }
            curX = lx0;
            float ly = style::textYForCap(layout::kKeyLabelTop, lScale);
            for (int i = 0; i < 6; i++)
            {
                float tx = curX + (swW + swGap) * ratio;
                drawOutlined(tx, ly, kLegNames[i], primCol, outCol, sx, lScale, xs);
                curX += (swW + swGap + lWidths[i] + itemGap) * ratio;
            }
        }
        else
        {
            char capBuf[20];
            if (l.noXlu)
            {
                if (l.grabCount > 5) snprintf(capBuf, sizeof(capBuf), "LIMIT %d/5", l.grabCount);
                else snprintf(capBuf, sizeof(capBuf), "NO GALINT");
            }
            else if (l.galint > 0)
            {
                snprintf(capBuf, sizeof(capBuf), "GALINT +%df", l.galint);
            }
            else
            {
                snprintf(capBuf, sizeof(capBuf), "NO GALINT");
            }
            float cScale = style::scaleForCap(layout::kKeyCap);
            float cw = gfx::textWidth(capBuf, cScale);
            layout::Box hdrBox = layout::ledgeHeaderBox(wide);
            float availW = (hdrBox.x1 - hdrBox.x0) - 4.0f * xs;
            float sx = (cw > availW && cw > 0.0f) ? (cScale * availW / cw) : cScale;
            float drawW = cw > availW ? availW : cw;
            float cx = barCx - drawW * 0.5f;
            if (cx + drawW > hdrBox.x1 - 2.0f * xs) cx = hdrBox.x1 - 2.0f * xs - drawW;
            if (cx < hdrBox.x0 + 2.0f * xs) cx = hdrBox.x0 + 2.0f * xs;
            float cy = style::textYForCap(layout::kKeyLabelTop, cScale);
            drawOutlined(cx, cy, capBuf, primCol, outCol, sx, cScale, xs);
        }

        // Unified square-pixel chronological frame cells in a matte dark trough.
        gfx::fillRect(bar.x0, bar.y0, barW, barH, troughCol);
        float innerPadX = 2.0f * xs;
        float gap = layout::kCellGap * xs;
        float cellW = (barW - 2.0f * innerPadX - (n - 1) * gap) / n;
        if (cellW < 3.0f * xs)
        {
            gap = 1.0f * xs;
            cellW = (barW - 2.0f * innerPadX - (n - 1) * gap) / n;
            if (cellW < 1.2f)
            {
                cellW = 1.2f;
            }
        }
        float cellH = barH - 4.0f;
        for (int k = 0; k < n; k++)
        {
            u8 type = static_cast<u8>(k < frames ? l.cells[first + k] : game::kCellGalint);
            u8 stCol = type < game::kCellTypes ? kCellStates[type] : static_cast<u8>(kStateColorLag);
            gfx::Rgba col = style::scaleAlpha(stateColor(stCol, cbMode), alpha);
            float cx = bar.x0 + innerPadX + k * (cellW + gap);
            gfx::fillRect(cx, bar.y0 + 2.0f, cellW, cellH, col);
        }

        // Bold black-outlined white upward pointer arrow (^) at first actionable frame.
        {
            int ptrCell = frames < n ? frames : (n - 1);
            float halfBase = 4.4f * xs;
            float outPad = 1.4f * xs;
            float px = bar.x0 + innerPadX + ptrCell * (cellW + gap) + cellW * 0.5f;
            if (px - halfBase - outPad < bar.x0)
            {
                px = bar.x0 + halfBase + outPad;
            }
            if (px + halfBase + outPad > bar.x1)
            {
                px = bar.x1 - halfBase - outPad;
            }
            float tipY = bar.y1 + 1.5f;
            float baseY = bar.y1 + 7.5f;
            gfx::fillTri(px, tipY - 0.5f, px - halfBase - outPad, baseY + 1.0f, px + halfBase + outPad,
                         baseY + 1.0f, style::scaleAlpha(style::kHudOutlineHeavy, alpha));
            gfx::fillTri(px, tipY, px - halfBase, baseY, px + halfBase, baseY,
                         style::scaleAlpha(style::kLabWhiteText, alpha));
        }

        // Zone 2: Quiet borderless translucent plate on right margin under Option A GC controller.
        if (g.ledgePanel)
        {
            char galintBuf[20];
            char ledgeBuf[16];
            char angleBuf[20];
            gfx::Rgba galintCol = gradeColor(kGradeBad, cbMode);
            if (l.noXlu)
            {
                galintCol = gradeColor(kGradeOkay, cbMode);
                if (l.grabCount > 5)
                {
                    snprintf(galintBuf, sizeof(galintBuf), "None (%d/5)", l.grabCount);
                }
                else
                {
                    snprintf(galintBuf, sizeof(galintBuf), "None");
                }
            }
            else
            {
                galintCol = gradeColor(l.galint > 0 ? kGradeGood : kGradeBad, cbMode);
                snprintf(galintBuf, sizeof(galintBuf), l.galint > 0 ? "+%df" : "%df", l.galint);
            }
            snprintf(ledgeBuf, sizeof(ledgeBuf), "%df", l.ledgeFrames);
            if (l.hasAngle)
            {
                snprintf(angleBuf, sizeof(angleBuf), "%.1f deg", l.angle);
            }
            else
            {
                snprintf(angleBuf, sizeof(angleBuf), "--");
            }

            int vSlots = layout::inputViewerSlotCount(settings().display.inputViewer);
            bool sidebar = game::trainingGameMode() && settings().display.hud != main::kMatchHudOff && ui::matchHudCounterShown();
            float aboveBot = sidebar ? layout::trainingSidebarRoom(wide).y1 : 0.0f;
            float sbLeft = sidebar ? layout::trainingSidebarRoom(wide).x0 : 0.0f;
            if (vSlots > 0)
            {
                layout::Box band = layout::topBand();
                for (int s = 0; s < vSlots; s++)
                {
                    layout::Box vb = layout::inputViewerCardBox(s, band, wide, sidebar);
                    if ((!sidebar || vb.x1 > sbLeft) && vb.y1 > aboveBot)
                    {
                        aboveBot = vb.y1;
                    }
                }
            }
            layout::Box plate = layout::drillStatPlateBox(3, aboveBot, wide, sidebar);
            float pw = plate.x1 - plate.x0;
            float ph = plate.y1 - plate.y0;
            float pcx = (plate.x0 + plate.x1) * 0.5f;
            float maxW = pw - 2.0f * style::kFibGap * xs;
            // Pass 1: lean monochrome smoked plate + seam-centered neutral dividers batched before text pass.
            const float cellH = ph / 3.0f;
            gfx::fillRect(plate.x0, plate.y0, pw, ph, style::scaleAlpha(0x10101090u, alpha));
            gfx::Rgba divCol = style::scaleAlpha(style::kSmokedDivider, alpha);
            for (int r = 1; r < 3; r++)
            {
                float seamY = plate.y0 + r * cellH;
                gfx::fillRect(plate.x0 + 8.0f * xs, seamY - 1.0f, pw - 16.0f * xs, 2.0f, divCol);
            }

            // Pass 2: crisp 1px drop-shadow labels and tabular values symmetrically centered in each cell.
            static const char* const kRowLabels[3] = {"GALINT", "On Ledge", "Angle"};
            const char* rowVals[3] = {galintBuf, ledgeBuf, angleBuf};
            const gfx::Rgba rowCols[3] = {galintCol, style::kHudTextValue, style::kHudTextValue};
            const float kLabelCap = style::kTypeMicro;
            const float kValueCap = 12.0f;
            const float kInnerGap = 4.5f;
            const float kBlockH = kLabelCap + kInnerGap + kValueCap;
            float lblSc = style::scaleForCap(kLabelCap);
            float valSc = style::scaleForCap(kValueCap);
            gfx::Rgba lblCol = style::scaleAlpha(style::kHudTextLabel, alpha);
            gfx::Rgba shCol = style::scaleAlpha(0x000000D4u, alpha);
            for (int r = 0; r < 3; r++)
            {
                float cellTop = plate.y0 + r * cellH;
                float blockTop = cellTop + (cellH - kBlockH) * 0.5f;
                float lw = gfx::textWidth(kRowLabels[r], lblSc);
                float lsx = (lw > maxW && lw > 0.0f) ? (lblSc * maxW / lw) : lblSc;
                float lx = pcx - (lw > maxW ? maxW : lw) * 0.5f;
                float ly = style::textYForCap(blockTop, lblSc);
                gfx::textShadow(lx, ly, kRowLabels[r], lblCol, shCol, lsx, lblSc, xs, 1.0f);

                float vw = gfx::textTabularWidth(rowVals[r], valSc);
                float sx = (vw > maxW && vw > 0.0f) ? (valSc * maxW / vw) : valSc;
                float vx = pcx - (vw > maxW ? maxW : vw) * 0.5f;
                float vy = style::textYForCap(blockTop + kLabelCap + kInnerGap, valSc);
                gfx::textTabular(vx + xs, vy + 1.0f, rowVals[r], shCol, sx, valSc);
                gfx::textTabular(vx, vy, rowVals[r], style::scaleAlpha(rowCols[r], alpha), sx, valSc);
            }
        }
#endif
    }
}
}
