#define TM_DEFINE_LEDGEDASH_CORE 1
#ifdef __MWERKS__
#pragma force_active on
#endif
#include "main/ui/ledgedash_hud.h"
#ifdef __MWERKS__
#pragma force_active reset
#endif

#include <cstdio>

#ifdef TM_MODULE_EXTRA
#include "extra/drill_core_engines.h"
#include "extra/hud_draw.h"
#include "extra/net_alloc.h"
#include "main/ui/osd.h"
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

namespace tm {
namespace ui {
    using main::settings;

    enum { kLifetime = 240, kFadeInFrames = 2, kFadeOutFrames = 20 };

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

#ifdef TM_MODULE_EXTRA
    static const extra::LedgeCoreState* activeFrozenLedgeState()
    {
        if (!game::frozen())
        {
            return NULL;
        }
        for (int i = 0; i < game::kMaxTracked; i++)
        {
            const game::Tracked* t = game::tracked(i);
            if (t != NULL && !t->partner && !t->cpu)
            {
                const extra::LedgeCoreState* st = extra::coreDrillLedgeState(i);
                if (st != NULL && st->phase != extra::kLedgePhaseOff && st->cellCount > 0u)
                {
                    return st;
                }
                break;
            }
        }
        return NULL;
    }
#endif

    bool ledgedashHudVisible()
    {
        if (!settings().general.ledgeHud)
        {
            return false;
        }
#ifdef TM_MODULE_EXTRA
        if (activeFrozenLedgeState() != NULL)
        {
            return true;
        }
#endif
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
        return l.done != game::kNoFrame && now >= l.done && now - l.done < kLifetime && l.count > 0;
    }

    int ledgedashCells()
    {
        return kLedgeHudCells;
    }

    static inline float lhI2f(int v)
    {
#ifdef TM_MODULE_EXTRA
        return extra::i2f(v);
#else
        return static_cast<float>(v);
#endif
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static gfx::Rgba ledgeResultColor(u8 resultGrade, u8 cbMode)
    {
        if (resultGrade == kLedgeGradeGood)
        {
            return ledgedashCellColor(kLedgeTokGalint, cbMode);
        }
        if (resultGrade == kLedgeGradeWarn)
        {
            return gradeColor(kGradeOkay, cbMode);
        }
        if (resultGrade == kLedgeGradeBad)
        {
            return gradeColor(kGradeBad, cbMode);
        }
        return 0xDCDCDCFFu;
    }

    static void formatLedgeSummary(const LedgeHudView& v, char out[4][20])
    {
        const char* f0 = v.dropFrame > 0 ? "f%d" : "--";
        snprintf(out[0], 20, f0, static_cast<int>(v.dropFrame));
        const char* f1 = v.airFrames > 0 ? (v.hasFastfall != 0 ? "%df FF" : "%df") : "--";
        snprintf(out[1], 20, f1, static_cast<int>(v.airFrames));
        const char* f2 = v.landFrames > 0 ? "%df" : "--";
        snprintf(out[2], 20, f2, static_cast<int>(v.landFrames));

        const char* f3 = "%df Vuln";
        int a3 = static_cast<int>(v.galint);
        if (v.liveStep != 0)
        {
            f3 = "Step %02d / 31";
            a3 = static_cast<int>(v.liveStep);
        }
        else if (v.specialOutcome == kLedgeSpecialSdFastfall) { f3 = "SD (FF)"; }
        else if (v.specialOutcome == kLedgeSpecialSd) { f3 = "SD"; }
        else if (v.specialOutcome == kLedgeSpecialTourneyWinner) { f3 = "Tourney W."; }
        else if (v.noXlu != 0)
        {
            f3 = v.grabCount > 5 ? "No XLU %d/5" : "No XLU";
            a3 = static_cast<int>(v.grabCount);
        }
        else if (v.galint > 0)
        {
            f3 = "+%df GALINT";
        }
        snprintf(out[3], 20, f3, a3);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

#ifdef TM_MODULE_EXTRA
#pragma force_active on
#endif
#ifdef __MWERKS__
#pragma dont_inline on
#endif
    void drawLedgedashBar31(const LedgeHudView& v, bool wide, float alpha, u8 cbMode)
    {
        const float xs = layout::xsOf(wide);
        const layout::Box bar = layout::ledgedashBarBox(wide);
#ifdef TM_MODULE_EXTRA
        alpha *= osd::fighterOcclusionAlpha(bar.x0, bar.y0, bar.x1, bar.y1 + 17.0f);
#endif
        if (alpha <= 0.01f)
        {
            return;
        }
        const float bw = bar.x1 - bar.x0;
        const float bh = bar.y1 - bar.y0;
        const float borderX = 2.0f * xs;
        const float borderY = 2.0f;
        const float padX = 2.0f * xs;
        const float padY = 2.0f;
        const float gap = wide ? (2.0f * xs) : 1.0f;
        const float cellW = wide ? (12.0f * xs) : 10.0f;
        const float cellH = bh - 2.0f * (borderY + padY);
        const float innerX = bar.x0 + borderX + padX;
        const float innerY = bar.y0 + borderY + padY;

        // Pass 1: Frameless open-sky 2px 16:9-compensated obsidian border + smoked trough + 31 cells.
#ifdef TM_MODULE_EXTRA
        extra::drawTroughFrame(bar.x0, bar.y0, bw, bh, borderX, borderY, alpha);
#else
        const gfx::Rgba edgeCol = style::scaleAlpha(0x080808FFu, alpha);
        const gfx::Rgba troughCol = style::scaleAlpha(style::kHudTroughBg, alpha);
        gfx::fillRect(bar.x0, bar.y0, bw, borderY, edgeCol);
        gfx::fillRect(bar.x0, bar.y1 - borderY, bw, borderY, edgeCol);
        gfx::fillRect(bar.x0, bar.y0 + borderY, borderX, bh - 2.0f * borderY, edgeCol);
        gfx::fillRect(bar.x1 - borderX, bar.y0 + borderY, borderX, bh - 2.0f * borderY, edgeCol);
        gfx::fillRect(bar.x0 + borderX, bar.y0 + borderY, bw - 2.0f * borderX, bh - 2.0f * borderY, troughCol);
#endif

        const float pitch = cellW + gap;
        for (int k = 0; k < kLedgeHudCells; k++)
        {
            u8 tok = v.hasData != 0 ? v.cells[k] : static_cast<u8>(kLedgeTokEmpty);
            gfx::Rgba col = style::scaleAlpha(ledgedashCellColor(tok, cbMode), alpha);
            gfx::fillRect(innerX + lhI2f(k) * pitch, innerY, cellW, cellH, col);
        }

        if (v.hasData == 0)
        {
            return;
        }

        // Pass 2: Frameless open-sky Block-Centered 4-run summary directly beneath the bar.
        char valBuf[4][20];
        formatLedgeSummary(v, valBuf);
        static const char* const kKeys[4] = {"Drop", "Air", "Land", NULL};

        const float keyCap = 8.0f;
        const float valCap = 9.0f;
        const float keySc = style::scaleForCap(keyCap);
        const float valSc = style::scaleForCap(valCap);
        const float kvGap = (wide ? 4.0f : 3.0f) * xs;
        const float minGap = wide ? (8.0f * xs) : 6.0f;
        const float leftEdge = bar.x0 + 2.0f * xs;
        const float rightEdge = bar.x1 - 2.0f * xs;
        const float availW = rightEdge - leftEdge;

        float keyW[4], slotW[4];
        float totalW = 0.0f;
        for (int i = 0; i < 4; i++)
        {
            keyW[i] = kKeys[i] != NULL ? gfx::textWidth(kKeys[i], keySc) : 0.0f;
            float vw = gfx::textWidth(valBuf[i], valSc);
            slotW[i] = (keyW[i] > 0.0f ? (keyW[i] + kvGap) : 0.0f) + vw;
            totalW += slotW[i];
        }
        float fit = 1.0f;
        float needAll = totalW + 3.0f * minGap;
        if (needAll > availW && needAll > 0.0f)
        {
            fit = availW / needAll;
            for (int i = 0; i < 4; i++)
            {
                keyW[i] *= fit;
                slotW[i] *= fit;
            }
        }

        float desiredCx[4];
        for (int i = 0; i < 4; i++)
        {
            if (v.runMax[i] >= 0)
            {
                float mid = (lhI2f(v.runMin[i] + v.runMax[i]) + 1.0f) * 0.5f;
                desiredCx[i] = innerX + mid * pitch - gap * 0.5f;
            }
            else if (i == 3)
            {
                desiredCx[i] = rightEdge - slotW[i] * 0.5f;
            }
            else
            {
                desiredCx[i] = bar.x0 + (lhI2f(i) + 0.5f) * (bw * 0.25f);
            }
        }

        float cx[4];
        relaxLedgeSlotCenters(desiredCx, slotW, 4, leftEdge, rightEdge, minGap * fit, cx);

        const gfx::Rgba resCol = ledgeResultColor(v.resultGrade, cbMode);
        const float valTop = bar.y1 + 4.0f;
        const float keyY = style::textYForCap(valTop + (valCap - keyCap), keySc);
        const float valY = style::textYForCap(valTop, valSc);

        for (int i = 0; i < 4; i++)
        {
            float sx0 = style::snapPx(cx[i] - slotW[i] * 0.5f);
            if (kKeys[i] != NULL)
            {
#ifdef TM_MODULE_EXTRA
                extra::drawOutlinedText(sx0, keyY, kKeys[i], 0xDCDCDCFFu, keySc * fit, keySc, alpha);
#else
                gfx::textOutlined(sx0, keyY, kKeys[i], style::scaleAlpha(0xDCDCDCFFu, alpha),
                                  style::scaleAlpha(style::kHudOutlineEdge, alpha), keySc * fit, keySc, xs, 1.0f);
#endif
                sx0 = style::snapPx(sx0 + keyW[i] + kvGap * fit);
            }
            gfx::Rgba vc = (i == 3) ? resCol : 0xFFFFFFFFu;
#ifdef TM_MODULE_EXTRA
            extra::drawOutlinedText(sx0, valY, valBuf[i], vc, valSc * fit, valSc, alpha);
#else
            gfx::textOutlined(sx0, valY, valBuf[i], style::scaleAlpha(vc, alpha),
                              style::scaleAlpha(style::kHudOutlineEdge, alpha), valSc * fit, valSc, xs, 1.0f);
#endif
        }
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
#ifdef TM_MODULE_EXTRA
#pragma force_active reset
#endif

    void drawLedgedashHud()
    {
        const main::GeneralSettings& g = settings().general;
        if (!g.ledgeHud)
        {
            return;
        }
        bool wide = gfx::widescreen();
        u8 cbMode = activeColorblindMode();

        LedgeHudInput in;
        memset(&in, 0, sizeof(in));
        float alpha = 1.0f;
        const game::Ledgedash* lp = game::lastLedgedash();

#ifdef TM_MODULE_EXTRA
        const extra::LedgeCoreState* liveSt = activeFrozenLedgeState();
        if (liveSt != NULL)
        {
            in.rawCells = liveSt->cells;
            in.rawCount = static_cast<int>(liveSt->cellCount);
            in.ledgeFrames = liveSt->waitFrames;
            in.noXlu = liveSt->hangXlu == 0 ? 1 : 0;
            in.grabCount = liveSt->grabCount;
            in.hasFastfall = (liveSt->failFlags & extra::kLedgeFailFastfallDrop) != 0 ? 1 : 0;
            in.liveStep = liveSt->cellCount > kLedgeHudCells ? static_cast<u8>(kLedgeHudCells)
                                                             : static_cast<u8>(liveSt->cellCount);
        }
        else
#endif
        {
            if (lp == NULL || lp->count == 0)
            {
                return;
            }
            const game::Ledgedash& l = *lp;
            s32 now = game::trackerFrame();
            s32 age = now - l.done;
            if (!game::frozen())
            {
                if (age < kFadeInFrames)
                {
                    alpha = style::easeOutCubic(lhI2f(age + 1) / static_cast<float>(kFadeInFrames));
                }
                else if (age >= kLifetime - kFadeOutFrames)
                {
                    s32 rem = kLifetime - age;
                    if (rem <= 0)
                    {
                        return;
                    }
                    float u = lhI2f(rem) / static_cast<float>(kFadeOutFrames + 1);
                    alpha = u * (0.4f + 0.6f * u);
                }
            }
            in.rawCells = l.cells;
            in.rawCount = l.count;
            in.galint = l.galint;
            in.ledgeFrames = l.ledgeFrames;
            in.noXlu = l.noXlu;
            in.grabCount = l.grabCount;
        }

        LedgeHudView view;
        buildLedgeHudView(in, view);
        drawLedgedashBar31(view, wide, alpha, cbMode);

        if (g.ledgePanel && lp != NULL && in.liveStep == 0)
        {
            const game::Ledgedash& l = *lp;
            char galintBuf[20];
            char ledgeBuf[16];
            char angleBuf[20];
            gfx::Rgba galintCol = ledgeResultColor(view.resultGrade, cbMode);
            const char* gf = l.noXlu ? (l.grabCount > 5 ? "None (%d/5)" : "None") : (l.galint > 0 ? "+%df" : "%df");
            snprintf(galintBuf, sizeof(galintBuf), gf, l.noXlu ? static_cast<int>(l.grabCount) : static_cast<int>(l.galint));
            snprintf(ledgeBuf, sizeof(ledgeBuf), view.hasFastfall != 0 ? "%df (FF)" : "%df", l.ledgeFrames);
            if (l.hasAngle)
            {
                snprintf(angleBuf, sizeof(angleBuf), "%.1f deg", l.angle);
            }
            else
            {
                angleBuf[0] = '-';
                angleBuf[1] = '-';
                angleBuf[2] = '\0';
            }
#ifdef TM_MODULE_EXTRA
            extra::StatPlateRow rows[3] = {
                {"GALINT", galintBuf, galintCol},
                {"On Ledge", ledgeBuf, style::kHudTextValue},
                {"Angle", angleBuf, style::kHudTextValue}
            };
            extra::drawStatPlate(rows, 3, extra::hudViewerColumnBottom(wide), wide, alpha);
#else
            float xs = layout::xsOf(wide);
            int vSlots = layout::inputViewerSlotCount(settings().display.inputViewer);
            bool sidebar = game::trainingGameMode() && settings().display.hud != main::kMatchHudOff
                           && ui::matchHudCounterShown();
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
            const float cellH = ph / 3.0f;
            gfx::fillRect(plate.x0, plate.y0, pw, ph, style::scaleAlpha(0x10101090u, alpha));
            gfx::Rgba divCol = style::scaleAlpha(style::kSmokedDivider, alpha);
            for (int r = 1; r < 3; r++)
            {
                float seamY = plate.y0 + r * cellH;
                gfx::fillRect(plate.x0 + 8.0f * xs, seamY - 1.0f, pw - 16.0f * xs, 2.0f, divCol);
            }
            static const char* const kRowLabels[3] = {"GALINT", "On Ledge", "Angle"};
            const char* rowVals[3] = {galintBuf, ledgeBuf, angleBuf};
            const gfx::Rgba rowCols[3] = {galintCol, style::kHudTextValue, style::kHudTextValue};
            const float kLabelCap = style::kTypeMicro;
            const float kValueCap = 12.0f;
            const float kInnerGap = 5.5f;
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
                gfx::textShadow(lx, style::textYForCap(blockTop, lblSc), kRowLabels[r], lblCol, shCol, lsx, lblSc, xs,
                                1.0f);
                float vw = gfx::textTabularWidth(rowVals[r], valSc);
                float sx = (vw > maxW && vw > 0.0f) ? (valSc * maxW / vw) : valSc;
                float vx = pcx - (vw > maxW ? maxW : vw) * 0.5f;
                float vy = style::textYForCap(blockTop + kLabelCap + kInnerGap, valSc);
                gfx::textTabular(vx + xs, vy + 1.0f, rowVals[r], shCol, sx, valSc);
                gfx::textTabular(vx, vy, rowVals[r], style::scaleAlpha(rowCols[r], alpha), sx, valSc);
            }
#endif
        }
    }
}
}
