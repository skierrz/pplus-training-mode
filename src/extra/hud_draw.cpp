#include "extra/hud_draw.h"

#include <GX/GXGeometry.h>
#include <GX/GXTypes.h>
#include <gf/gf_camera.h>
#include <ip/ip_padconfig.h>
#include <string.h>

#include "extra/combo_break_rush.h"
#include "extra/di_cstick_core.h"
#include "extra/drill_hud.h"
#include "extra/drill_practice_driver.h"
#include "extra/menu_descriptions.h"
#include "extra/net_alloc.h"
#include "extra/scenario_presets.h"
#include "main/cpu/cpu_settings.h"
#include "main/display/display.h"
#include "main/display/input_display.h"
#include "main/game/freeze.h"
#include "main/game/match.h"
#include "main/gfx/text.h"
#include "main/settings.h"
#include "main/ui/match_hud.h"
#include "main/ui/osd.h"
#include "main/ui/pages/scenarios.h"
#include "main/ui/state_colors.h"
#include "main/ui/style.h"
#include "shared/drill_session.h"
#include "shared/game/mem.h"
#include "shared/game/scene.h"

namespace tm {
namespace extra {
    static const float kCosQ[5] = {1.0f, 0.92388f, 0.70711f, 0.38268f, 0.0f};

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static gfx::Rgba fadeRgba(gfx::Rgba c, float a)
    {
        return ui::style::scaleAlpha(c, a);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    void drawShadowText(float x, float y, const char* text, gfx::Rgba color, float scale)
    {
        gfx::text(x + gfx::xScale(), y + 1.0f, text, 0x000000D4u, scale);
        gfx::text(x, y, text, color, scale);
    }

    void drawShadowCapText(float x, float capY, const char* text, gfx::Rgba color, float cap, bool rightAlign)
    {
        float sc = ui::style::scaleForCap(cap);
        float dx = rightAlign ? (x - gfx::textWidth(text, sc)) : x;
        drawShadowText(dx, ui::style::textYForCap(capY, sc), text, color, sc);
    }

    enum {
        kCapShadow = 0,
        kCapShadowAlpha = 1,
        kCapOutlined = 2,
        kCapShadowSnap = 3
    };

    static void drawFitCapCenter(float cx, float capY, const char* text, gfx::Rgba color, float cap, float maxW,
                                 float alpha, u8 style)
    {
        float sc = ui::style::scaleForCap(cap);
        float tw = gfx::textWidth(text, sc);
        float sx = sc;
        if (maxW > 0.0f && tw > maxW && tw > 0.0f)
        {
            sx = sc * maxW / tw;
            tw = maxW;
        }
        float dx = cx - tw * 0.5f;
        float dy = ui::style::textYForCap(capY, sc);
        if (style == kCapOutlined)
        {
            drawOutlinedText(dx, dy, text, color, sx, sc, alpha);
            return;
        }
        if (style == kCapShadowSnap)
        {
            dx = ui::style::snapPx(dx);
            dy = ui::style::snapPx(dy);
        }
        gfx::Rgba sh = style == kCapShadow ? 0x000000D0u
                                           : fadeRgba(style == kCapShadowSnap ? 0x000000D8u : 0x000000D4u,
                                                                   alpha);
        gfx::Rgba fg = style == kCapShadow ? color : fadeRgba(color, alpha);
        gfx::text(dx + gfx::xScale(), dy + 1.0f, text, sh, sx, sc);
        gfx::text(dx, dy, text, fg, sx, sc);
    }

    void drawShadowCapCenter(float cx, float capY, const char* text, gfx::Rgba color, float cap, float maxW)
    {
        drawFitCapCenter(cx, capY, text, color, cap, maxW, 1.0f, kCapShadow);
    }

    void drawSmokedPlate(float x, float y, float w, float h, gfx::Rgba bg)
    {
        // Matte airy translucent backing plate: zero top accent/sheen bar colliding with text.
        if (w > 0.0f && h > 0.0f)
        {
            gfx::fillRect(x, y, w, h, bg);
        }
    }

    void drawPlateDivider(float x, float y, float w, float xs, float alpha)
    {
        float inset = 8.0f * xs;
        if (w > 2.0f * inset)
        {
            gfx::fillRect(x + inset, y, w - 2.0f * inset, 2.0f, fadeRgba(0xCCCCCC2Cu, alpha));
        }
    }

    static void drawShadowCapCenterAlpha(float cx, float capY, const char* text, gfx::Rgba color, float cap,
                                         float maxW, float alpha)
    {
        drawFitCapCenter(cx, capY, text, color, cap, maxW, alpha, kCapShadowAlpha);
    }

    void drawOutlinedText(float x, float y, const char* text, gfx::Rgba color, float sx, float sy, float alpha)
    {
        float dx = gfx::xScale();
        const gfx::Rgba edge = fadeRgba(kHudOutlineEdge, alpha);
        gfx::text(x - dx, y, text, edge, sx, sy);
        gfx::text(x + dx, y, text, edge, sx, sy);
        gfx::text(x, y - 1.0f, text, edge, sx, sy);
        gfx::text(x, y + 1.0f, text, edge, sx, sy);
        gfx::text(x, y, text, fadeRgba(color, alpha), sx, sy);
    }

#ifdef __MWERKS__
#pragma force_active on
#endif
    void drawOutlinedCapCenter(float cx, float capY, const char* text, gfx::Rgba color, float cap, float maxW,
                               float alpha)
    {
        drawFitCapCenter(cx, capY, text, color, cap, maxW, alpha, kCapOutlined);
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif

    ui::layout::Box drawTimingBar(const gfx::Rgba* cells, int count, int pointerCell, const TimingLegendItem* legend,
                                  int legendCount, const char* caption, bool wide, const char* leftLabel,
                                  const char* rightLabel, const TimingBarFx* fx, float alpha)
    {
        using namespace ui::layout;
        float xs = xsOf(wide);
        float barScale = wide ? 0.90f : 1.0f;
        int n = count > 0 ? count : 1;
        Box bar = frameBarBox(n, wide);
        alpha *= osd::fighterOcclusionAlpha(bar.x0, kKeyY, bar.x1, bar.y1 + 11.0f);
        float yOff = fx != NULL ? fx->yOffset : 0.0f;
        bar.y0 += yOff;
        bar.y1 += yOff;
        float bw = bar.x1 - bar.x0;
        float bh = bar.y1 - bar.y0;
        float barCx = (bar.x0 + bar.x1) * 0.5f;
        float maxRight = kViewerRight - kViewerWidth * xs - kStepGap;
        bool repStrip = (fx != NULL && fx->isRepStrip);

        // Precompute header / legend layout so all quads (scrim pills, swatches, cells, pointer)
        // batch cleanly before any text draws.
        float capSize = kKeyCap;
        float sc = ui::style::scaleForCap(capSize);
        float ty = ui::style::textYForCap(kKeyLabelTop + yOff, sc);
        bool has3Zone = (leftLabel != NULL && leftLabel[0] != '\0') || (rightLabel != NULL && rightLabel[0] != '\0');
        bool hasRepHdr = !has3Zone && repStrip && fx->repTag != NULL && fx->repTag[0] != '\0'
                         && caption != NULL && caption[0] != '\0';

        int lCount = (!has3Zone && !hasRepHdr && legend != NULL) ? (legendCount < 8 ? legendCount : 8) : 0;
        float swW = kKeySwatch * xs;
        float swGap = 4.0f * xs;
        float itemGap = 9.0f * xs;
        float widths[8];
        float hdrSx = sc;
        float hdrRatio = 1.0f;
        float lw = 0.0f, cw = 0.0f, rw = 0.0f;
        float lx0 = bar.x0;
        float drawTotalW = bw;
        float pillX0 = bar.x0;
        float pillX1 = bar.x1;
        bool hasHeader = false;

        if (has3Zone)
        {
            hasHeader = true;
            lw = (leftLabel != NULL && leftLabel[0] != '\0') ? gfx::textWidth(leftLabel, sc) : 0.0f;
            cw = (caption != NULL && caption[0] != '\0') ? gfx::textWidth(caption, sc) : 0.0f;
            rw = (rightLabel != NULL && rightLabel[0] != '\0') ? gfx::textWidth(rightLabel, sc) : 0.0f;
            float padX = 6.0f * xs;
            float minGap = 14.0f * xs;
            float need = lw + cw + rw + (lw > 0.0f ? minGap : 0.0f) + (rw > 0.0f ? minGap : 0.0f);
            float hdrSpan = bw;
            if (need + 2.0f * padX > hdrSpan)
            {
                hdrSpan = need + 2.0f * padX;
            }
            float avail = maxRight - kSafeMarginX;
            if (hdrSpan > avail)
            {
                hdrSpan = avail;
            }
            pillX0 = barCx - hdrSpan * 0.5f;
            pillX1 = barCx + hdrSpan * 0.5f;
            if (pillX1 > maxRight)
            {
                pillX0 -= (pillX1 - maxRight);
                pillX1 = maxRight;
            }
            if (pillX0 < kSafeMarginX)
            {
                pillX0 = kSafeMarginX;
            }
            float innerW = (pillX1 - pillX0) - 2.0f * padX;
            hdrSx = (need > innerW && need > 0.0f) ? (sc * innerW / need) : sc;
            hdrRatio = sc > 0.0f ? (hdrSx / sc) : 1.0f;
        }
        else if (hasRepHdr)
        {
            hasHeader = true;
            lw = gfx::textWidth(caption, sc);
            rw = gfx::textWidth(fx->repTag, sc);
            float padX = 6.0f * xs;
            float minGap = 10.0f * xs;
            float need = lw + rw + minGap;
            float pillMinW = bw;
            if (need + 2.0f * padX > pillMinW)
            {
                pillMinW = need + 2.0f * padX;
            }
            float avail = maxRight - kSafeMarginX;
            if (pillMinW > avail)
            {
                pillMinW = avail;
            }
            pillX0 = barCx - pillMinW * 0.5f;
            pillX1 = barCx + pillMinW * 0.5f;
            if (pillX1 > maxRight)
            {
                pillX0 -= (pillX1 - maxRight);
                pillX1 = maxRight;
            }
            if (pillX0 < kSafeMarginX)
            {
                pillX0 = kSafeMarginX;
            }
            float innerW = (pillX1 - pillX0) - 2.0f * padX;
            hdrSx = (need > innerW && need > 0.0f) ? (sc * innerW / need) : sc;
            hdrRatio = sc > 0.0f ? (hdrSx / sc) : 1.0f;
        }
        else if (lCount > 0)
        {
            hasHeader = true;
            float totalW = 0.0f;
            for (int i = 0; i < lCount; i++)
            {
                widths[i] = gfx::textWidth(legend[i].label, sc);
                totalW += (legend[i].swatch != 0u ? (swW + swGap) : 0.0f) + widths[i]
                          + (i + 1 < lCount ? itemGap : 0.0f);
            }
            float padX = 6.0f * xs;
            float availW = (maxRight - kSafeMarginX) - 2.0f * padX;
            hdrSx = (totalW > availW && totalW > 0.0f) ? (sc * availW / totalW) : sc;
            drawTotalW = totalW > availW ? availW : totalW;
            hdrRatio = (sc > 0.0f) ? (hdrSx / sc) : 1.0f;
            lx0 = barCx - drawTotalW * 0.5f;
            if (lx0 + drawTotalW + padX > maxRight)
            {
                lx0 = maxRight - padX - drawTotalW;
            }
            if (lx0 - padX < kSafeMarginX)
            {
                lx0 = kSafeMarginX + padX;
            }
        }
        else if (caption != NULL && caption[0] != '\0')
        {
            hasHeader = true;
            cw = gfx::textWidth(caption, sc);
            float padX = 8.0f * xs;
            float maxCapW = bw + 60.0f * xs;
            if (maxCapW > maxRight - kSafeMarginX - 2.0f * padX)
            {
                maxCapW = maxRight - kSafeMarginX - 2.0f * padX;
            }
            hdrSx = (cw > maxCapW && cw > 0.0f) ? (sc * maxCapW / cw) : sc;
            drawTotalW = cw > maxCapW ? maxCapW : cw;
        }

        // Cell geometry shared across cells, hit flash, pointer, and end ticks.
        float gap = (repStrip ? 3.0f : kCellGap) * barScale;
        float innerPadX = (repStrip ? 4.0f : 2.0f) * barScale;
        float cellW = (bw - 2.0f * innerPadX - i2f(n - 1) * gap) / i2f(n);
        if (cellW < 1.5f)
        {
            gap = 1.0f * xs;
            cellW = (bw - 2.0f * innerPadX - i2f(n - 1) * gap) / i2f(n);
            if (cellW < 1.2f)
            {
                cellW = 1.2f;
            }
        }
        float cellTop = repStrip ? (bar.y0 + 3.0f) : (bar.y0 + 2.0f);
        float cellH = repStrip ? (bh - 6.0f) : (bh - 4.0f);

        // Determine pointer position (continuous glide when fx->pointerPos >= 0, else integer pointerCell).
        bool drawPtr = false;
        float ptrIdx = -1.0f;
        if (!repStrip)
        {
            if (fx != NULL && fx->pointerPos >= 0.0f)
            {
                ptrIdx = fx->pointerPos;
                if (ptrIdx > i2f(n - 1)) ptrIdx = i2f(n - 1);
                drawPtr = true;
            }
            else if (pointerCell >= 0 && pointerCell < n)
            {
                ptrIdx = i2f(pointerCell);
                drawPtr = true;
            }
        }
        float ptrPx = 0.0f;
        if (drawPtr)
        {
            float halfBase = 4.4f * xs;
            float outPad = 1.4f * xs;
            ptrPx = bar.x0 + innerPadX + ptrIdx * (cellW + gap) + cellW * 0.5f;
            if (ptrPx - halfBase - outPad < bar.x0)
            {
                ptrPx = bar.x0 + halfBase + outPad;
            }
            if (ptrPx + halfBase + outPad > bar.x1)
            {
                ptrPx = bar.x1 - halfBase - outPad;
            }
            ptrPx = i2f(f2i(ptrPx + 0.5f));
        }

        // Precompute optional L-Cancel / window end-tick markers ("7f" / "1f", >= 8.0 px cap).
        bool hasTicks = !repStrip && fx != NULL && fx->tickStartLabel != NULL && fx->tickEndLabel != NULL
                        && fx->tickStartCell >= 0 && fx->tickEndCell >= fx->tickStartCell && fx->tickEndCell < n;
        float tickSc = ui::style::scaleForCap(ui::style::kTypeMicro);
        float tick0X = 0.0f, tick1X = 0.0f, tick0W = 0.0f, tick1W = 0.0f;
        float tickEdge0 = 0.0f, tickEdge1 = 0.0f;
        if (hasTicks)
        {
            tick0W = gfx::textWidth(fx->tickStartLabel, tickSc);
            tick1W = gfx::textWidth(fx->tickEndLabel, tickSc);
            tickEdge0 = bar.x0 + innerPadX + i2f(fx->tickStartCell) * (cellW + gap);
            tickEdge1 = bar.x0 + innerPadX + i2f(fx->tickEndCell) * (cellW + gap) + cellW;
            // Default aligned inside the green zone edges; nudge outside if pointer sits right on that edge.
            tick0X = tickEdge0;
            tick1X = tickEdge1 - tick1W;
            if (drawPtr && ptrPx >= tick0X - 5.0f * xs && ptrPx <= tick0X + tick0W + 5.0f * xs)
            {
                tick0X = tickEdge0 - tick0W - 3.0f * xs;
            }
            if (drawPtr && ptrPx >= tick1X - 5.0f * xs && ptrPx <= tick1X + tick1W + 5.0f * xs)
            {
                tick1X = tickEdge1 + 3.0f * xs;
            }
            float minTickX = bar.x0 + 3.0f * xs;
            float maxTickX = bar.x1 - 3.0f * xs;
            if (tick0X < minTickX) tick0X = minTickX;
            if (tick0X + tick0W > maxTickX) tick0X = maxTickX - tick0W;
            if (tick1X < minTickX) tick1X = minTickX;
            if (tick1X + tick1W > maxTickX) tick1X = maxTickX - tick1W;
            tick0X = i2f(f2i(tick0X + 0.5f));
            tick1X = i2f(f2i(tick1X + 0.5f));
        }

        // ---- PASS 1: ALL QUADS & TRIANGLES (zero shape<->text GX flushes) ----
        // Headers float cleanly as 4-way outlined text above the matte recessed trough (zero boxed header card).
        gfx::Rgba troughCol = fadeRgba(kHudTroughBg, alpha);
        gfx::Rgba sheenCol = fadeRgba(kHudCellSheen, alpha);
        if (lCount > 0)
        {
            float curX = lx0;
            float swY = (kKeyLabelTop + yOff) + (capSize - kKeySwatch) * 0.5f;
            for (int i = 0; i < lCount; i++)
            {
                if (legend[i].swatch != 0u)
                {
                    gfx::fillRect(curX - 1.2f * xs, swY - 1.2f, swW + 2.4f * xs, kKeySwatch + 2.4f, troughCol);
                    gfx::fillRect(curX, swY, swW, kKeySwatch, fadeRgba(legend[i].swatch | 0xFFu, alpha));
                    curX += (swW + swGap) * hdrRatio;
                }
                curX += (widths[i] + itemGap) * hdrRatio;
            }
        }

        // Single matte neutral obsidian trough with clean matte cells (no 2px top sheen or empty-pip glint).
        gfx::fillRect(bar.x0, bar.y0, bw, bh, troughCol);
        for (int k = 0; k < n; k++)
        {
            gfx::Rgba rawCol = (cells != NULL && k < count) ? cells[k] : kHudCellEmpty;
            bool isEmpty = (cells == NULL || k >= count
                            || (rawCol & 0xFFFFFF00u) == (kHudCellEmpty & 0xFFFFFF00u));
            gfx::Rgba col = fadeRgba(isEmpty ? rawCol : (rawCol | 0xFFu), alpha);
            float cx = bar.x0 + innerPadX + i2f(k) * (cellW + gap);
            gfx::Rgba fillCol = (repStrip && isEmpty) ? fadeRgba(0x262626D0u, alpha) : col;
            gfx::fillRect(cx, cellTop, cellW, cellH, fillCol);
            if (!repStrip && fx != NULL && k < 32)
            {
                const u32 fbit = 1u << k;
                if ((fx->frostMask & fbit) != 0u || (fx->dimFrostMask & fbit) != 0u)
                {
                    // 2px top & bottom Ice-White frost caps (480i CRT-safe, luminance+shape CVD-proof).
                    gfx::Rgba fc = fadeRgba((fx->frostMask & fbit) != 0u ? 0xF4FAFFFFu : 0xF4FAFF70u, alpha);
                    gfx::fillRect(cx, cellTop, cellW, 2.0f, fc);
                    gfx::fillRect(cx, cellTop + cellH - 2.0f, cellW, 2.0f, fc);
                }
            }
            if (!repStrip && fx != NULL && fx->flashCell == k && fx->flashAlpha > 0.01f)
            {
                u32 fa = static_cast<u32>(math::clampFloatToS32(fx->flashAlpha * 185.0f * alpha, 0, 220));
                gfx::fillRect(cx, cellTop, cellW, cellH, 0xFFF29A00u | fa);
            }
        }

        // Crisp flush vertical Landing / Release seam divider on the left edge of `fx->seamCell`.
        if (!repStrip && fx != NULL && fx->seamCell > 0 && fx->seamCell < n)
        {
            float sx = i2f(f2i(bar.x0 + innerPadX + i2f(fx->seamCell) * (cellW + gap) - gap * 0.5f + 0.5f));
            gfx::fillRect(sx - 1.5f * xs, bar.y0, 3.0f * xs, bh, fadeRgba(0x080808E8u, alpha));
            gfx::fillRect(sx - 0.75f * xs, cellTop, 1.5f * xs, cellH, fadeRgba(0xF8FCFFFFu, alpha));
        }

        // Slim icy-white Hitlag freeze underline beneath ONLY the frames frozen in hitlag
        // (distinct from red/green Early/Window colors so there is zero double-bar confusion).
        float subBarBot = bar.y1;
        if (!repStrip && fx != NULL && fx->hitlagBits != 0u && fx->hitlagCount > 0u)
        {
            const float hlY = bar.y1 + 1.0f;
            const float hlH = 2.5f;
            int maxHl = fx->hitlagCount > 16u ? 16 : static_cast<int>(fx->hitlagCount);
            gfx::Rgba hlCol = fadeRgba(ui::timingTerrainColor(ui::kTimingHitlag, ui::activeColorblindMode()), alpha);
            for (int b = 0; b < maxHl; b++)
            {
                int cellIdx = static_cast<int>(fx->hitlagEndCell) - b;
                if (cellIdx < 0 || cellIdx >= n) break;
                if ((fx->hitlagBits & (1u << b)) != 0u)
                {
                    float hx = bar.x0 + innerPadX + i2f(cellIdx) * (cellW + gap);
                    gfx::fillRect(hx - 0.5f * xs, hlY - 0.5f, cellW + xs, hlH + 1.0f, troughCol);
                    gfx::fillRect(hx, hlY, cellW, hlH, hlCol);
                }
            }
            subBarBot = hlY + hlH;
        }

        // Crisp boundary ticks for green-window end markers ("7f" ... "1f") with floating outlined labels.
        if (hasTicks)
        {
            gfx::Rgba tickCol = fadeRgba(ui::timingTerrainColor(ui::kTimingWindow, ui::activeColorblindMode()), alpha);
            gfx::fillRect(tickEdge0, bar.y1 - 2.0f, 2.0f * xs, 3.0f, tickCol);
            gfx::fillRect(tickEdge1 - 2.0f * xs, bar.y1 - 2.0f, 2.0f * xs, 3.0f, tickCol);
        }

        // Bold black-outlined white upward pointer arrow(s) (^) centered under press cells.
        if (drawPtr)
        {
            float halfBase = 4.2f * xs;
            float outPad = 1.4f * xs;
            float tipY = subBarBot + 1.5f;
            float baseY = subBarBot + 7.2f;
            gfx::fillTri(ptrPx, tipY - 0.5f, ptrPx - halfBase - outPad, baseY + 1.0f, ptrPx + halfBase + outPad,
                         baseY + 1.0f, fadeRgba(ui::style::kHudOutlineHeavy, alpha));
            gfx::fillTri(ptrPx, tipY, ptrPx - halfBase, baseY, ptrPx + halfBase, baseY,
                         fadeRgba(0xFFFFFFFFu, alpha));
            if (fx != NULL && fx->extraPtrCount > 0u)
            {
                int ec = fx->extraPtrCount > 3u ? 3 : static_cast<int>(fx->extraPtrCount);
                for (int e = 0; e < ec; e++)
                {
                    float eIdx = math::clampf(fx->extraPtrPos[e], 0.0f, i2f(n - 1));
                    float ex = bar.x0 + innerPadX + eIdx * (cellW + gap) + cellW * 0.5f;
                    if (ex - halfBase - outPad < bar.x0) ex = bar.x0 + halfBase + outPad;
                    if (ex + halfBase + outPad > bar.x1) ex = bar.x1 - halfBase - outPad;
                    ex = i2f(f2i(ex + 0.5f));
                    float stOff = i2f(fx->extraPtrStack[e]) * 6.5f;
                    gfx::fillTri(ex, tipY + stOff - 0.5f, ex - halfBase - outPad, baseY + stOff + 1.0f,
                                 ex + halfBase + outPad, baseY + stOff + 1.0f,
                                 fadeRgba(ui::style::kHudOutlineHeavy, alpha));
                    gfx::fillTri(ex, tipY + stOff, ex - halfBase, baseY + stOff, ex + halfBase, baseY + stOff,
                                 fadeRgba(0xFFFFFFFFu, alpha));
                }
            }
        }

        // ---- PASS 2: ALL TEXT (single uninterrupted font pass) ----
        if (has3Zone)
        {
            float padX = 6.0f * xs;
            if (lw > 0.0f)
            {
                drawOutlinedText(pillX0 + padX, ty, leftLabel, kHudTextPrimary, hdrSx, sc, alpha);
            }
            if (cw > 0.0f)
            {
                drawOutlinedText(barCx - cw * hdrRatio * 0.5f, ty, caption, kHudTextPrimary, hdrSx, sc, alpha);
            }
            if (rw > 0.0f)
            {
                drawOutlinedText(pillX1 - padX - rw * hdrRatio, ty, rightLabel, kHudTextPrimary, hdrSx, sc, alpha);
            }
        }
        else if (hasRepHdr)
        {
            float padX = 6.0f * xs;
            drawOutlinedText(pillX0 + padX, ty, caption, kHudTextPrimary, hdrSx, sc, alpha);
            drawOutlinedText(pillX1 - padX - rw * hdrRatio, ty, fx->repTag, 0x8CE8D8FFu, hdrSx, sc, alpha);
        }
        else if (lCount > 0)
        {
            float curX = lx0;
            for (int i = 0; i < lCount; i++)
            {
                if (legend[i].swatch != 0u)
                {
                    curX += (swW + swGap) * hdrRatio;
                }
                drawOutlinedText(curX, ty, legend[i].label, kHudTextPrimary, hdrSx, sc, alpha);
                curX += (widths[i] + itemGap) * hdrRatio;
            }
        }
        else if (hasHeader)
        {
            drawOutlinedText(barCx - drawTotalW * 0.5f, ty, caption, kHudTextPrimary, hdrSx, sc, alpha);
        }

        if (hasTicks)
        {
            float tickCapY = bar.y1 + 2.0f;
            float tickTy = ui::style::textYForCap(tickCapY, tickSc);
            drawOutlinedText(tick0X, tickTy, fx->tickStartLabel, kHudTextPrimary, tickSc, tickSc, alpha);
            drawOutlinedText(tick1X, tickTy, fx->tickEndLabel, kHudTextPrimary, tickSc, tickSc, alpha);
        }

        Box out = {bar.x0, kKeyY + yOff, bar.x1, hasTicks ? (bar.y1 + 11.0f) : (bar.y1 + 9.0f)};
        return out;
    }

    static bool hudTrainingSidebarShown()
    {
        return game::trainingGameMode() && main::settings().display.hud != 0 && ui::matchHudCounterShown();
    }

    void drawStatPlate(const StatPlateRow* rows, int count, float aboveBottom, bool wide, float alpha)
    {
        if (rows == NULL || count <= 0)
        {
            return;
        }
        using namespace ui::layout;
        float xs = xsOf(wide);
        Box b = drillStatPlateBox(count, aboveBottom, wide, hudTrainingSidebarShown());
        alpha *= osd::fighterOcclusionAlpha(b.x0, b.y0, b.x1, b.y1);
        float bw = b.x1 - b.x0;
        float bh = b.y1 - b.y0;
        float cx = (b.x0 + b.x1) * 0.5f;
        float maxW = bw - 2.0f * ui::style::kFibTight * xs;

        // Pass 1: all quads (equal cell heights bh / count, seam-centered 2px dividers).
        const float cellH = bh / i2f(count);
        drawSmokedPlate(b.x0, b.y0, bw, bh, fadeRgba(0x10101090u, alpha));
        for (int i = 1; i < count; i++)
        {
            float seamY = b.y0 + i2f(i) * cellH;
            drawPlateDivider(b.x0, seamY - 1.0f, bw, xs, alpha);
        }
        // Pass 2: crisp 1px drop-shadow labels and values symmetrically centered in each cell
        // (8px label + 4.5px gap + 12px value = 24.5px block -> equal top/mid/bottom margins).
        const float kLabelCap = 8.0f;
        const float kValueCap = 12.0f;
        const float kInnerGap = 4.5f;
        const float kBlockH = kLabelCap + kInnerGap + kValueCap;
        for (int i = 0; i < count; i++)
        {
            float cellTop = b.y0 + i2f(i) * cellH;
            float blockTop = cellTop + (cellH - kBlockH) * 0.5f;
            if (rows[i].label != NULL && rows[i].label[0] != '\0')
            {
                drawShadowCapCenterAlpha(cx, blockTop, rows[i].label, 0xCCCCCCFFu, kLabelCap, maxW, alpha);
            }
            if (rows[i].value != NULL && rows[i].value[0] != '\0')
            {
                gfx::Rgba vc = rows[i].valueColor != 0u ? rows[i].valueColor : kHudTextValue;
                const char* val = rows[i].value;
                float sc = ui::style::scaleForCap(kValueCap);
                float tw = gfx::textTabularWidth(val, sc);
                float sx = (maxW > 0.0f && tw > maxW && tw > 0.0f) ? (sc * maxW / tw) : sc;
                float drawW = (maxW > 0.0f && tw > maxW) ? maxW : tw;
                float dx = cx - drawW * 0.5f;
                float dy = ui::style::textYForCap(blockTop + kLabelCap + kInnerGap, sc);
                gfx::textTabular(dx + xs, dy + 1.0f, val, fadeRgba(0x000000D4u, alpha), sx, sc);
                gfx::textTabular(dx, dy, val, fadeRgba(vc, alpha), sx, sc);
            }
        }
    }

    static bool cpuIsPassiveDefault(const cpu::CpuOptions& o)
    {
        // Untouched Lab defaults (cpu_options.cpp): Lab control, Stand behavior, Random/No DI,
        // no SDI/intangible/mash/adaptive/multi-reversal, shield not forced Always On,
        // and default counter slots (Ground=1 Spotdodge, Air=4 Jump Neutral, Shield=1 Grab, or None=0).
        bool defCounters = (o.counterGround == 0 || o.counterGround == 1)
                           && (o.counterAir == 0 || o.counterAir == 4)
                           && (o.counterShield == 0 || o.counterShield == 1);
        return o.control == cpu::kControlLab && o.behavior == cpu::kBehaviorStand
               && (o.tdi == cpu::kTdiRandom || o.tdi == cpu::kTdiNone)
               && o.adaptiveMode == cpu::kAdaptiveOff && o.sdiAmount == 0 && o.intangible == cpu::kIntangibleOff
               && o.infiniteShields != cpu::kShieldsOn && o.grabEscape == cpu::kMashNone
               && o.clatterEscape == cpu::kMashNone && o.controlledBy == 0 && o.multiReversal == 0 && defCounters;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static const char* hudNthStr(const char* p, int idx)
    {
        while (idx > 0)
        {
            while (*p++ != '\0') {}
            idx--;
        }
        return p;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static const char* cpuStatusLabel(const cpu::CpuOptions& o)
    {
        if (cpuIsPassiveDefault(o))
        {
            return NULL;
        }
#ifndef TM_MODULE_EXTRA
        static const char kCpuLbl[] =
            "CPU: Port 1\0"     // 0
            "CPU: Port 2\0"     // 1
            "CPU: Port 3\0"     // 2
            "CPU: Port 4\0"     // 3
            "CPU: Game AI\0"    // 4
            "CPU: Adaptive\0"   // 5
            "CPU: Tracking\0"   // 6
            "CPU: Shield/OoS\0" // 7
            "CPU: Shield\0"     // 8
            "CPU: P-Shield\0"   // 9
            "CPU: Crouch\0"     // 10
            "CPU: Jump\0"       // 11
            "CPU: Intang\0"     // 12
            "CPU: No KB\0"      // 13
            "CPU: Surv DI\0"    // 14
            "CPU: Combo DI\0"   // 15
            "CPU: Rand DI\0"    // 16
            "CPU: DI In\0"      // 17
            "CPU: DI Out\0"     // 18
            "CPU: Custom DI\0"  // 19
            "CPU: Counter\0"    // 20
            "CPU: SDI\0"        // 21
            "CPU: Mash\0"       // 22
            "CPU: Inf Shield\0" // 23
            "CPU: Stand";       // 24
#endif
        static const u8 kTdiLbl[cpu::kTdiCount] = {0, 17, 18, 14, 0, 15, 16, 18, 18, 19};
        int idx = 24;
        if (o.control == cpu::kControlTraining) idx = 4;
        else if (o.controlledBy != 0) idx = o.controlledBy <= 4 ? static_cast<int>(o.controlledBy - 1) : 0;
        else if (o.adaptiveMode == cpu::kAdaptiveActive) idx = 5;
        else if (o.adaptiveMode == cpu::kAdaptiveTrack) idx = 6;
        else if (o.behavior == cpu::kBehaviorShield) idx = o.counterShield != 0 ? 7 : 8;
        else if (o.behavior == cpu::kBehaviorPerfectShield) idx = 9;
        else if (o.behavior == cpu::kBehaviorCrouch) idx = 10;
        else if (o.behavior == cpu::kBehaviorJump) idx = 11;
        else if (o.intangible != cpu::kIntangibleOff) idx = o.intangible == cpu::kIntangiblePassThrough ? 12 : 13;
        else if (o.tdi < cpu::kTdiCount && kTdiLbl[o.tdi] != 0u) idx = kTdiLbl[o.tdi];
        else if ((o.counterGround != 0 && o.counterGround != 1) || (o.counterAir != 0 && o.counterAir != 4)
                 || (o.counterShield != 0 && o.counterShield != 1) || o.multiReversal != 0) idx = 20;
        else if (o.sdiAmount != 0) idx = 21;
        else if (o.grabEscape != cpu::kMashNone || o.clatterEscape != cpu::kMashNone) idx = 22;
        else if (o.infiniteShields == cpu::kShieldsOn) idx = 23;
        else if (o.tdi == cpu::kTdiRandom) idx = 16;
#ifdef TM_MODULE_EXTRA
        return extraString(kExtraStrHudCpu, static_cast<u8>(idx));
#else
        return hudNthStr(kCpuLbl, idx);
#endif
    }

    static u16 s_cpuTagTimer = 0;
    static const char* s_cpuTagLastLabel = NULL;
    static bool s_cpuTagWasMenu = false;

    void drawCpuStatusTag(const game::MatchState& match, bool menuOpen)
    {
        if (menuOpen)
        {
            s_cpuTagWasMenu = true;
            return;
        }
        if (!match.running || !match.training || match.paused || !display::hudShown()
#if defined(__MWERKS__) && defined(TM_MODULE_EXTRA) && !defined(TM_MODULE_EXTRA2)
            || extra2DrillHudActiveId() != 0 || extra2RushActive() || extra2CpuInStandby()
            || ui::pages::scenarioMenuState()->preset != ui::pages::kPresetOff || extra2ScenarioWantsDraw(match)
#else
            || drillHudActiveId() != 0 || comboBreakRushActive() || drillPracticeCpuInStandby()
            || ui::pages::scenarioMenuState()->preset != ui::pages::kPresetOff || scenarioPresetsWantsDraw(match)
#endif
            || gfx::lineHeight(0.5f) <= 0.0f)
        {
            s_cpuTagTimer = 0;
            s_cpuTagLastLabel = NULL;
            return;
        }
        const char* label = cpuStatusLabel(main::settings().cpu.options);
        if (label == NULL)
        {
            s_cpuTagTimer = 0;
            s_cpuTagLastLabel = NULL;
            s_cpuTagWasMenu = false;
            return;
        }
        if (s_cpuTagWasMenu || label != s_cpuTagLastLabel)
        {
            s_cpuTagTimer = 150u; // ~2.5s whisper confirmation after menu close or setting change
            s_cpuTagLastLabel = label;
            s_cpuTagWasMenu = false;
        }
        if (s_cpuTagTimer == 0u)
        {
            return;
        }
        float alpha = s_cpuTagTimer < 20u ? (i2f(s_cpuTagTimer) / 20.0f) : 1.0f;
        if (!game::frozen())
        {
            s_cpuTagTimer--;
        }
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        int cpuSlot = -1;
        for (int i = 0; i < n; i++)
        {
            if (display::cpuPlayer(refs[i]))
            {
                cpuSlot = refs[i].playerNo;
                break;
            }
        }
        if (cpuSlot < 0)
        {
            return;
        }
        bool wide = gfx::widescreen();
        float xs = ui::layout::xsOf(wide);
        ui::layout::Box b = ui::layout::cpuStatusTagBox(cpuSlot, wide);
        float bw = b.x1 - b.x0;
        float bh = b.y1 - b.y0;
        float cap = 9.0f;
        float sc = ui::style::scaleForCap(cap);
        float padX = 6.0f * xs;
        float maxW = bw - 2.0f * padX;
        float tw = gfx::textWidth(label, sc);
        float sx = (tw > maxW && tw > 0.0f) ? (sc * maxW / tw) : sc;
        float drawW = tw > maxW ? maxW : tw;
        // Clean floating 1px-shadowed tag above the CPU portrait (auto-fades after 2.5s).
        float tx = (b.x0 + b.x1) * 0.5f - drawW * 0.5f;
        float ty = ui::style::textYForCap(b.y0 + (bh - cap) * 0.5f, sc);
        gfx::text(tx + xs, ty + 1.0f, label, fadeRgba(0x000000E4u, alpha), sx, sc);
        gfx::text(tx, ty, label, fadeRgba(kHudTextPrimary, alpha), sx, sc);
    }

    void drawDialRayDot(float cx, float cy, float rx, float ry, float vx, float vy, float rayScale, float dotR,
                        float xs, gfx::Rgba rayCol, gfx::Rgba dotCol, u8 lineW, bool drawRay)
    {
        float tx = cx + vx * rx * rayScale;
        float ty = cy - vy * ry * rayScale;
        if (drawRay)
        {
            gfx::lineBegin(GX_LINES, 2, lineW);
            gfx::vertex(cx, cy, rayCol);
            gfx::vertex(tx, ty, rayCol);
        }
        gfx::fillEllipse(tx, ty, (dotR + 0.9f) * xs, dotR + 0.9f, 0x080808E8u);
        gfx::fillEllipse(tx, ty, dotR * xs, dotR, dotCol);
    }

    int extraHumanPort(const game::FighterRef& ref)
    {
        const u8* cfg = reinterpret_cast<const u8*>(ipPadConfig::getInstance());
        if (game::isRam(cfg) && ref.playerNo >= 0 && ref.playerNo < game::kMaxFighters)
        {
            int c = cfg[kPadConfigPorts + ref.playerNo] & 0xF;
            if (c >= 0 && c < display::kPortPads)
            {
                return c;
            }
        }
        return ref.port;
    }

    void clipTextToWidth(char* buf, float scale, float maxW)
    {
        if (gfx::textWidth(buf, scale) <= maxW)
        {
            return;
        }
        int len = static_cast<int>(strlen(buf));
        while (len > 3)
        {
            len--;
            buf[len - 2] = '.';
            buf[len - 1] = '.';
            buf[len] = '\0';
            if (gfx::textWidth(buf, scale) <= maxW)
            {
                return;
            }
        }
    }

    static u8 effectiveViewerWho()
    {
        u8 who = main::settings().display.inputViewer;
        if (drillPracticeCpuInStandby())
        {
            who &= static_cast<u8>(~display::kWhoCpu);
        }
        return who;
    }

    int countInputViewerSlots(const game::FighterRef* refs, int n)
    {
        u8 who = effectiveViewerWho();
        if (who == display::kWhoNone)
        {
            return 0;
        }
        int slots = 0;
        for (int i = 0; i < n && slots < 2; i++)
        {
            bool cpu = display::cpuPlayer(refs[i]);
            if ((who & (cpu ? display::kWhoCpu : display::kWhoHuman)) != 0)
            {
                slots++;
            }
        }
        return slots;
    }

    void unitPoint16(int idx, float& ox, float& oy)
    {
        int i = idx & 15;
        int q = i >> 2;
        int k = i & 3;
        float a = kCosQ[k];
        float b = kCosQ[4 - k];
        if (q == 0)
        {
            ox = a;
            oy = b;
        }
        else if (q == 1)
        {
            ox = -b;
            oy = a;
        }
        else if (q == 2)
        {
            ox = -a;
            oy = -b;
        }
        else
        {
            ox = b;
            oy = -a;
        }
    }

    static float viewerColumnBottomFor(int vSlots, const ui::layout::Box& band, bool wide, bool sidebar)
    {
        float bottom = sidebar ? ui::layout::trainingSidebarRoom(wide).y1 : 0.0f;
        float sbLeft = sidebar ? ui::layout::trainingSidebarRoom(wide).x0 : 0.0f;
        for (int s = 0; s < vSlots; s++)
        {
            ui::layout::Box vb = ui::layout::inputViewerCardBox(s, band, wide, sidebar);
            if ((!sidebar || vb.x1 > sbLeft) && vb.y1 > bottom)
            {
                bottom = vb.y1;
            }
        }
        return bottom;
    }

    static int hudInfoRowCount(const main::InfoSettings& info)
    {
        int n = 0;
        for (int r = 0; r < main::kInfoRows; r++)
        {
            if (info.rows[r] != 0)
            {
                n = r + 1;
            }
        }
        return n;
    }

    static bool overlapsNativeComboCounter(float x0, float x1, bool wide)
    {
        float cX0 = wide ? 106.0f : 31.0f;
        float cX1 = wide ? 183.0f : 130.0f;
        return x0 < cX1 && cX0 < x1;
    }

    float hudInfoStackBottom(bool wide)
    {
        using namespace ui::layout;
        const main::Settings& s = main::settings();
        int hr = hudInfoRowCount(s.info[0]);
        int cr = drillPracticeCpuInStandby() ? 0 : hudInfoRowCount(s.info[1]);
        if (hr <= 0 && cr <= 0)
        {
            return 0.0f;
        }
        float wH = hr > 0 ? infoWidth(s.info[0].size, wide) : 0.0f;
        float wC = cr > 0 ? infoWidth(s.info[1].size, wide) : 0.0f;
        float w = wH > wC ? wH : wC;
        bool counter = game::trainingGameMode() && s.display.hud != 0
                       && (ui::matchHudCounterShown() || ui::matchHudComboCounterShown());
        Box band = topBand();
        float top = infoTop(band, w, wide);
        if (counter && overlapsNativeComboCounter(kInfoLeft, kInfoLeft + w, wide) && 77.0f + kStepGap > top)
        {
            top = 77.0f + kStepGap;
        }
        float bot = hr > 0 ? top + infoHeight(hr, s.info[0].size) : top;
        if (cr > 0)
        {
            bot = infoCpuTop(top, bot) + infoHeight(cr, s.info[1].size);
        }
        return bot;
    }

    float hudViewerColumnBottom(bool wide)
    {
        if (!game::trainingGameMode())
        {
            return 0.0f;
        }
        int vSlots = ui::layout::inputViewerSlotCount(effectiveViewerWho());
        return viewerColumnBottomFor(vSlots, ui::layout::topBand(), wide, hudTrainingSidebarShown());
    }

    ui::layout::Box hudRightCardBox(int kind, bool wide, int viewerSlotsOverride, int hasCompOverride)
    {
        (void)hasCompOverride;
        using namespace ui::layout;
        Box band = topBand();
        int vSlots = viewerSlotsOverride >= 0 ? viewerSlotsOverride : inputViewerSlotCount(effectiveViewerWho());
        bool sidebar = hudTrainingSidebarShown();
        if (kind == kHudCardPsa)
        {
            float infoBot = hudInfoStackBottom(wide);
            Box b = psaInspectorBox(band, vSlots, false, wide, infoBot);
            if (infoBot <= 0.0f && (sidebar || ui::matchHudComboCounterShown())
                && overlapsNativeComboCounter(b.x0, b.x1, wide) && 77.0f + kStepGap > b.y0)
            {
                float h = b.y1 - b.y0;
                b.y0 = 77.0f + kStepGap;
                b.y1 = b.y0 + h;
            }
            return b;
        }
        if (kind == kHudCardAdaptive)
        {
            return adaptiveHudBox(band, vSlots, false, false, wide, 0.0f, sidebar);
        }
        return drillHudBox(wide);
    }

    ui::layout::Box hudViewerCardBox(int slot, bool wide)
    {
        return ui::layout::inputViewerCardBox(slot, ui::layout::topBand(), wide, hudTrainingSidebarShown());
    }

    float hudOsdTopStartY(bool isTopRight, bool vsReadOnly)
    {
        using namespace ui::layout;
        const main::Settings& s = main::settings();
        bool wide = gfx::widescreen();
        Box band = topBand();
        float sideBot = 0.0f;
        if (!isTopRight)
        {
            sideBot = hudInfoStackBottom(wide);
            if (ui::matchHudComboCounterShown() && sideBot < 77.0f)
            {
                sideBot = 77.0f;
            }
            if (s.display.psaInspector != main::kPsaOff)
            {
                Box psa = hudRightCardBox(kHudCardPsa, wide);
                if (psa.x0 < 320.0f && psa.y1 > sideBot)
                {
                    sideBot = psa.y1;
                }
            }
        }
        else
        {
            bool training = game::trainingGameMode();
            bool cpuStandby = drillPracticeCpuInStandby();
            int vSlots = training ? inputViewerSlotCount(effectiveViewerWho()) : 0;
            bool hasAdaptive = training && !cpuStandby && s.cpu.options.control == cpu::kControlLab
                               && s.cpu.options.adaptiveMode != cpu::kAdaptiveOff;
            int plateRows = 0;
            if (!vsReadOnly && training)
            {
#if defined(__MWERKS__) && defined(TM_MODULE_EXTRA) && !defined(TM_MODULE_EXTRA2)
                plateRows = extra2DrillHudActiveId() != 0 ? 3 : extra2ScenarioPlateRows(game::matchState());
#else
                plateRows = drillHudActiveId() != 0 ? 3 : scenarioPresetsPlateRows(game::matchState());
#endif
            }
            sideBot = rightColumnBottom(band, vSlots, false, false, wide, hasAdaptive, plateRows,
                                        hudTrainingSidebarShown());
            if (s.display.psaInspector != main::kPsaOff)
            {
                Box psa = hudRightCardBox(kHudCardPsa, wide);
                if (psa.x1 > 320.0f && psa.y1 > sideBot)
                {
                    sideBot = psa.y1;
                }
            }
        }
        float y = kSafeMarginY;
        if (band.x1 > band.x0 && band.y1 > band.y0 && band.y1 + kStepGap > y)
        {
            y = band.y1 + kStepGap;
        }
        if (sideBot > 0.0f && sideBot + kStepGap > y)
        {
            y = sideBot + kStepGap;
        }
        return y > 345.0f ? 345.0f : y;
    }

#ifdef __MWERKS__
#pragma force_active on
#endif
    const char* shortcutHintLabel(u8 activeDrill, u8 activeScenario, u8 shieldRole, bool dpadDownIsFa)
    {
#ifndef TM_MODULE_EXTRA
        static const char kHints[] =
            "D-Left: Reset   L+Up: Mode\0"             // 0
            "D-Left: Reset   D-Down: Move CPU\0"       // 1
            "D-Left/Right: Snap Ledge   L+Up: Mode\0"  // 2
            "L+D-Pad: CPU %\0"                         // 3
            "L+D-Pad: CPU %   D-Down: Move CPU\0"      // 4
            "D-Up: Plat   D-Right: Pin Spot   D-Left: Reset\0"    // 5
            "D-Up/Dn: Plat   D-Right: Pin Spot   D-Left: Reset\0" // 6
            "D-Up: Platform   D-Left/Right: Spacing\0" // 7
            "D-Left/Right: Spacing\0"                  // 8
            "D-Left/Right: Edge Dist\0"                // 9
            "D-Left: Reset\0"                          // 10
            "L+Left: Reset   L+Up: Mode\0"             // 11
            "L+Up: Focus   D-Right: Give Item";        // 12
#endif
        int idx = -1;
        if (activeDrill != 0)
        {
            if (activeDrill == drills::kDrillLCancel || activeDrill == drills::kDrillHoverFloat)
            {
                idx = dpadDownIsFa ? 0 : 1;
            }
            else if (activeDrill == drills::kDrillLedgedash)
            {
                idx = 2;
            }
            else if (activeDrill == drills::kDrillFootstoolAgt)
            {
                idx = 11;
            }
            else if (activeDrill == drills::kDrillItemTraining)
            {
                idx = 12;
            }
            else
            {
                idx = 0;
            }
        }
        else if (activeScenario == ui::pages::kPresetComboLab) idx = dpadDownIsFa ? 3 : 4;
        else if (activeScenario == ui::pages::kPresetTechchase) idx = dpadDownIsFa ? 5 : 6;
        else if (activeScenario == ui::pages::kPresetShieldDrop) idx = 7;
        else if (activeScenario == ui::pages::kPresetLedgetech
                 || (activeScenario == ui::pages::kPresetShieldPressure && shieldRole == 1)) idx = 8;
        else if (activeScenario == ui::pages::kPresetSlideOff) idx = 9;
        else if (activeScenario >= ui::pages::kPresetEdgeguard && activeScenario <= ui::pages::kPresetFloorhug) idx = 10;
#ifdef TM_MODULE_EXTRA
        return idx >= 0 ? extraString(kExtraStrHudHints, static_cast<u8>(idx)) : NULL;
#else
        return idx >= 0 ? hudNthStr(kHints, idx) : NULL;
#endif
    }

    void drawShortcutHint(const char* text, u16 framesLeft, bool wide)
    {
        if (text == NULL || text[0] == '\0' || framesLeft == 0)
        {
            return;
        }
        float alpha = 0.88f;
        if (framesLeft > kShortcutHintFrames - 6)
        {
            float t = i2f(kShortcutHintFrames - framesLeft + 1) / 6.0f;
            alpha *= ui::style::easeOutCubic(t);
        }
        else if (framesLeft < 24)
        {
            float u = i2f(framesLeft) / 24.0f;
            alpha *= u * u;
        }
        if (alpha <= 0.01f)
        {
            return;
        }
        drawFitCapCenter(320.0f, 78.0f, text, 0xDCE6F0FFu, 8.5f, 420.0f * ui::layout::xsOf(wide), alpha,
                         kCapShadowSnap);
    }

    gfCameraManager* beginWorld3dPass()
    {
        gfCameraManager* camMgr = gfCameraManager::getManager();
        if (!game::isRam(camMgr))
        {
            return NULL;
        }
        camMgr->m_cameras[0].setGX();
        gfx::forgetState();
        gfx::prepare();
        return camMgr;
    }

    void endWorld3dPass(gfCameraManager* camMgr, bool resetCamGx)
    {
        gfx::restoreGxDefaults();
        if (resetCamGx && game::isRam(camMgr))
        {
            camMgr->m_cameras[0].setGX();
        }
        gfx::forgetState();
    }

    void emitQuad3d(float x0, float x1, float yTop, float yBot, gfx::Rgba topCol, gfx::Rgba botCol)
    {
        gfx::vertex(x0, yTop, topCol);
        gfx::vertex(x1, yTop, topCol);
        gfx::vertex(x1, yBot, botCol);
        gfx::vertex(x0, yBot, botCol);
    }

    void emitLine3d(float x0, float y0, float x1, float y1, gfx::Rgba col)
    {
        gfx::vertex(x0, y0, col);
        gfx::vertex(x1, y1, col);
    }

    void emitLineRect3d(float x0, float y0, float x1, float y1, gfx::Rgba col, u8 lineWidth)
    {
        gfx::lineBegin(GX_LINESTRIP, 5, lineWidth);
        gfx::vertex(x0, y0, col);
        gfx::vertex(x1, y0, col);
        gfx::vertex(x1, y1, col);
        gfx::vertex(x0, y1, col);
        gfx::vertex(x0, y0, col);
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif
}
}
