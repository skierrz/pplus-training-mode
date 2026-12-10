#include "main/ui/style.h"

#ifdef __MWERKS__
#include <GX/GXGeometry.h>
#include <GX/GXHardware.h>
#endif

namespace tm {
namespace ui {
namespace style {
#if !defined(TM_MODULE_MAIN) || !defined(__MWERKS__)
    const gfx::Rgba kBtnTheme[6][3] = {
        {kLabBtnATop, kLabBtnABot, kLabBtnDarkText},
        {kLabBtnBTop, kLabBtnBBot, kLabWhiteText},
        {kLabBtnLightTop, kLabBtnLightBot, kLabBtnDarkText},
        {kLabBtnZTop, kLabBtnZBot, kLabWhiteText},
        {kLabBadgeImportTop, kLabBadgeImportBot, kLabBtnDarkText},
        {kLabBadgeOsdTop, kLabBadgeOsdBot, kLabBtnDarkText}
    };
#endif

    static inline float mapX(float x43, float ms)
    {
        return 320.0f + (x43 - 320.0f) * ms;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
#if !defined(TM_MODULE_EXTRA) || !defined(__MWERKS__)
#ifdef TM_MODULE_MAIN
#pragma force_active on
#endif
    float menuScale()
    {
        return gfx::widescreen() ? 0.90f : 1.0f;
    }

    float w(float width)
    {
        return width * menuScale();
    }

    float i2f(s32 v)
    {
        return static_cast<float>(v);
    }

    float easeOutCubic(float t)
    {
        float u = t <= 0.0f ? 1.0f : (t >= 1.0f ? 0.0f : 1.0f - t);
        return 1.0f - u * u * u;
    }

    float snapPx(float v)
    {
        return i2f(static_cast<int>(v + 1024.5f) - 1024);
    }

    gfx::Rgba scaleAlpha(gfx::Rgba c, float a)
    {
        int m = static_cast<int>(a * 256.0f + 0.5f);
        if (m >= 256)
        {
            return c;
        }
        return (c & 0xFFFFFF00u) | (m <= 0 ? 0u : (((c & 0xFFu) * static_cast<u32>(m)) >> 8));
    }
#ifdef TM_MODULE_MAIN
#pragma force_active reset
#endif
#endif

#if !defined(TM_MODULE_MAIN) || !defined(__MWERKS__)
#if defined(TM_MODULE_EXTRA) && defined(__MWERKS__)
#pragma force_active on
#endif
#if !defined(TM_MODULE_EXTRA) || !defined(__MWERKS__)
    float cx(float x)
    {
        return mapX(x, menuScale());
    }

    float gw(float width)
    {
        return width * gfx::xScale();
    }
#endif
#ifndef TM_MODULE_MENU
    void drawBevelBar(float x, float y, float width, float height, gfx::Rgba topCol, gfx::Rgba botCol,
                      gfx::Rgba sheenCol, gfx::Rgba edgeCol)
    {
        gfx::fillGradV(x, y, width, height, topCol, botCol);
        gfx::fillRect(x, y, width, 2.0f, sheenCol);
        gfx::fillRect(x, y + height - 2.0f, width, 2.0f, edgeCol);
    }
#endif

    void drawSlantGradV(float x0Top, float x0Bot, float x1Top, float x1Bot, float y0, float y1, gfx::Rgba topCol,
                        gfx::Rgba botCol)
    {
#ifdef __MWERKS__
        gfx::prepare();
        GXBegin(GX_QUADS, GX_VTXFMT1, 4);
        gfx::vertex(x0Top, y0, topCol);
        gfx::vertex(x1Top, y0, topCol);
        gfx::vertex(x1Bot, y1, botCol);
        gfx::vertex(x0Bot, y1, botCol);
#else
        float minX = x0Top < x0Bot ? x0Top : x0Bot;
        float maxX = x1Top > x1Bot ? x1Top : x1Bot;
        gfx::fillGradV(minX, y0, maxX - minX, y1 - y0, topCol, botCol);
#endif
    }

    static const float kStyleSlantTan = 0.445f; // ~24 deg stock P+ slant
    static float s_barAlpha = 1.0f;

    void setBarAlpha(float alpha)
    {
        s_barAlpha = alpha;
    }

    void drawSlantBar(float x043, float x143, float y, float height, bool flushLeft, gfx::Rgba topCol,
                      gfx::Rgba botCol, gfx::Rgba edgeCol)
    {
        topCol = scaleAlpha(topCol, s_barAlpha);
        botCol = scaleAlpha(botCol, s_barAlpha);
        float ms = menuScale();
        float slant = height * kStyleSlantTan;
        float x0Top = mapX(flushLeft ? x043 : (x043 + slant), ms);
        float x0Bot = mapX(x043, ms);
        float x1Top = mapX(x143, ms);
        float x1Bot = mapX(x143 - slant, ms);
        float y0 = y;
        float y1 = y + height;
        if (edgeCol != 0)
        {
            edgeCol = scaleAlpha(edgeCol, s_barAlpha);
            drawSlantGradV(x0Top, x0Bot, x1Top, x1Bot, y0, y1, edgeCol, edgeCol);
            float padX = 2.0f * ms;
            float dySlant = (2.0f * kStyleSlantTan) * ms;
            if (!flushLeft)
            {
                x0Top = x0Top - dySlant + padX;
                x0Bot = x0Bot + dySlant + padX;
            }
            x1Top = x1Top - dySlant - padX;
            x1Bot = x1Bot + dySlant - padX;
            y0 += 2.0f;
            y1 -= 2.0f;
        }
        drawSlantGradV(x0Top, x0Bot, x1Top, x1Bot, y0, y1, topCol, botCol);
    }

    void drawValuePill(float left43, float right43, float y, float rowH, bool isOn, bool on, bool selected)
    {
        gfx::Rgba topCol, botCol;
        if (isOn)
        {
            topCol = on ? kLabPillOnTop : kLabPillOnMutedTop;
            botCol = on ? kLabPillOnBot : kLabPillOnMutedBot;
        }
        else if (selected && on)
        {
            topCol = kLabPillFocusTop;
            botCol = kLabPillFocusBot;
        }
        else
        {
            topCol = on ? kLabPillOffTop : kLabPillOffMutedTop;
            botCol = on ? kLabPillOffBot : kLabPillOffMutedBot;
        }
        // Seamless flush-height compartment sharing the exact 2 px dark border
        // and slant of drawSlantBar (zero yellow overhang, zero vertical spill).
        drawSlantBar(left43, right43, y, rowH, false, topCol, botCol, kLabPillBorder);
    }

    void drawDiagStripes(float rightTopX, float y0, float y1, float slantPx, float stripeW, float gap,
                         gfx::Rgba color)
    {
        if (s_barAlpha < 0.999f)
        {
            color = scaleAlpha(color, s_barAlpha);
        }
        float x1 = rightTopX;
        float x0 = x1 - stripeW;
        drawSlantGradV(x0, x0 - slantPx, x1, x1 - slantPx, y0, y1, color, color);
        x1 = x0 - gap;
        x0 = x1 - stripeW;
        drawSlantGradV(x0, x0 - slantPx, x1, x1 - slantPx, y0, y1, color, color);
    }

    void drawCursorTri(float x, float cy, float size)
    {
        float xs = gfx::xScale();
        float half = size * 0.58f;
        float sw = size * xs;
        float pad = 1.2f * xs;
        gfx::fillTri(x - pad, cy - half - 1.5f, x - pad, cy + half + 1.5f, x + sw + 1.8f * xs, cy,
                     scaleAlpha(0x000000FFu, s_barAlpha));
        gfx::fillTri(x, cy - half, x, cy + half, x + sw, cy, scaleAlpha(0xEE2218FFu, s_barAlpha));
        gfx::fillTri(x + 0.8f * xs, cy - half * 0.72f, x + 0.8f * xs, cy - 0.5f, x + sw * 0.68f, cy - 0.8f,
                     scaleAlpha(0xFF7A66FFu, s_barAlpha));
    }

    void fillStadium(float x, float y, float width, float height, gfx::Rgba color)
    {
        float ry = height * 0.5f;
        float rx = ry * gfx::xScale();
        float cy = y + ry;
        if (width <= 2.0f * rx + 0.5f)
        {
            gfx::fillEllipse(x + width * 0.5f, cy, width * 0.5f, ry, color);
            return;
        }
#ifdef __MWERKS__
        // Single-pass convex fan (28 vertices, 0 interior overdraw) so translucent
        // glossy specular highlights never double-blend at semicircle/rect seams.
        static const float kCos7[7] = {1.00000f, 0.96593f, 0.86603f, 0.70711f, 0.50000f, 0.25882f, 0.00000f};
        float xL = x + rx;
        float xR = x + width - rx;
        float midX = x + width * 0.5f;
        gfx::prepare();
        GXBegin(GX_TRIANGLEFAN, GX_VTXFMT1, 28);
        gfx::vertex(midX, cy, color);
        for (int k = 0; k <= 6; k++)
        {
            gfx::vertex(xR + kCos7[6 - k] * rx, cy - kCos7[k] * ry, color);
        }
        for (int k = 1; k <= 6; k++)
        {
            gfx::vertex(xR + kCos7[k] * rx, cy + kCos7[6 - k] * ry, color);
        }
        for (int k = 0; k <= 6; k++)
        {
            gfx::vertex(xL - kCos7[6 - k] * rx, cy + kCos7[k] * ry, color);
        }
        for (int k = 1; k <= 6; k++)
        {
            gfx::vertex(xL - kCos7[k] * rx, cy - kCos7[6 - k] * ry, color);
        }
        gfx::vertex(xR, cy - ry, color);
#else
        gfx::fillRect(x, y, width, height, color);
#endif
    }

    void drawGlossyPillBadge(float x, float y, float width, float height, gfx::Rgba topCol, gfx::Rgba botCol)
    {
        float xs = gfx::xScale();
        float bx = 1.2f * xs;
        float a = i2f(static_cast<s32>(botCol & 0xFFu)) * (1.0f / 255.0f);
        fillStadium(x - bx, y - 1.0f, width + 2.0f * bx, height + 2.0f, scaleAlpha(0x05080CFFu, a));
        fillStadium(x, y, width, height, botCol);
        fillStadium(x + 0.8f * xs, y + 0.5f, width - 1.6f * xs, height * 0.72f, topCol);
        fillStadium(x + width * 0.22f, y + height * 0.14f, width * 0.56f, height * 0.22f, scaleAlpha(0xFFFFFF70u, a));
    }

    void drawFrameBorder(float left43, float right43, float topY, float botY, float border, gfx::Rgba color)
    {
        float ms = menuScale();
        float bx = border * gfx::xScale();
        float inLeft = mapX(left43 + border, ms);
        float inRight = mapX(right43 - border, ms);
        float left = inLeft - bx;
        float panelW = (inRight - inLeft) + 2.0f * bx;
        float inTop = topY + border;
        float inH = botY - topY - 2.0f * border;
        gfx::fillRect(left, topY, panelW, border, color);
        gfx::fillRect(left, botY - border, panelW, border, color);
        gfx::fillRect(left, inTop, bx, inH, color);
        gfx::fillRect(left + panelW - bx, inTop, bx, inH, color);
    }

    void drawGoldBar(float x043, float x143, float y, float h, float cursorSize, bool flushLeft, float stripeRight43)
    {
        float ms = menuScale();
        float slant = h * kStyleSlantTan;
        drawSlantBar(x043, x143, y, h, flushLeft, kLabGoldTop, kLabGoldBot, kLabGoldEdge);
        if (stripeRight43 > 0.0f)
        {
            float inH = h - 4.0f;
            drawDiagStripes(mapX(stripeRight43, ms), y + 2.0f, y + h - 2.0f, (inH * kStyleSlantTan) * ms, 4.0f * ms,
                            3.0f * ms, kLabStripeCol);
        }
        float triX43 = flushLeft ? (x043 + 4.0f) : (x043 + slant * 0.55f + 2.5f);
        drawCursorTri(mapX(triX43 + 1.0f, ms), y + h * 0.5f, cursorSize);
    }

    void drawHeaderRibbon(float inL43, float right43, float topY, float height, gfx::Rgba topCol, gfx::Rgba botCol)
    {
        float ms = menuScale();
        drawSlantBar(inL43, right43, topY, height, true, topCol, botCol, 0);
        drawDiagStripes(mapX(right43 - 6.0f, ms), topY, topY + height, (height * kStyleSlantTan) * ms, 4.5f * ms,
                        3.5f * ms, kLabStripeCol);
    }

    void drawModalFrame(const ModalFrame& f, const char* title, float dy, float alpha)
    {
        if (f.backdrop != 0)
        {
            gfx::fillRect(0.0f, 0.0f, 640.0f, 480.0f, scaleAlpha(f.backdrop, alpha));
        }
        float pa = alpha >= 0.99f ? 1.0f : (0.25f + 0.75f * alpha);
        float topY = f.topY + dy;
        float botY = f.botY + dy;
        float hdrBot = f.hdrBot + dy;
        float descTop = f.descTop > 0.0f ? (f.descTop + dy) : 0.0f;
        float footTop = f.footTop + dy;
        drawFrameBorder(f.left43, f.right43, topY, botY, kLabBorder, scaleAlpha(kLabBorderColor, pa));
        float ms = menuScale();
        float inL43 = f.left43 + kLabBorder;
        float inTop = topY + kLabBorder;
        float inBot = botY - kLabBorder;
        float bodyX = mapX(inL43, ms);
        float bodyW = (f.right43 - f.left43 - 2.0f * kLabBorder) * ms;
        float bodyEnd = descTop > 0.0f ? descTop : footTop;
        gfx::Rgba divCol = scaleAlpha(kLabDivider, pa);

        static const gfx::Rgba kBandCols[4][2] = {
            {kLabHeaderTop, kLabHeaderBot},
            {kLabBaseTop, kLabBaseBot},
            {kLabDescTopCol, kLabDescBotCol},
            {kLabFooterTopCol, kLabFooterBotCol}
        };
        const float ys[4][2] = {
            {inTop, hdrBot},
            {hdrBot + kFibHair, bodyEnd},
            {descTop + kFibHair, footTop},
            {footTop + kFibHair, inBot}
        };
        for (int i = 0; i < 4; i++)
        {
            if (i == 2 && descTop <= 0.0f) continue;
            if (i > 0)
            {
                gfx::fillRect(bodyX, ys[i][0] - kFibHair, bodyW, kFibHair, divCol);
            }
            gfx::fillGradV(bodyX, ys[i][0], bodyW, ys[i][1] - ys[i][0],
                           scaleAlpha(kBandCols[i][0], pa), scaleAlpha(kBandCols[i][1], pa));
        }
        if (f.ribbonRight43 > 0.0f)
        {
            drawHeaderRibbon(inL43, f.ribbonRight43, inTop, hdrBot - inTop, scaleAlpha(kLabTealTop, pa),
                             scaleAlpha(kLabTealBot, pa));
        }
        if (title != NULL)
        {
            float titleScale = displayScaleForCap(kTypeHeading);
            float hdrMid = (inTop + hdrBot) * 0.5f;
            gfx::Rgba tc = scaleAlpha(kLabActiveTabText, pa);
            gfx::displayText(mapX(inL43 + kFibPad, ms), displayYForCap(hdrMid - kTypeHeading * 0.5f, titleScale),
                             title, tc, tc, titleScale, titleScale, 0.0f, 0);
        }
        gfx::fillRect(bodyX, inBot - kFibHair, bodyW, kFibHair, scaleAlpha(kLabBevelDark, pa));
    }

    void drawValueArrowsEx(float pillLeft43, float pillRight43, float rowY, float rowH, gfx::Rgba leftCol,
                           gfx::Rgba rightCol, float leftShiftPx, float rightShiftPx)
    {
        float ms = menuScale();
        float xs = gfx::xScale();
        float midY = rowY + rowH * 0.5f;
        float midSlant = rowH * kStyleSlantTan * 0.5f;
        float l = mapX(pillLeft43 + midSlant + 4.0f, ms) + leftShiftPx * xs;
        float r = mapX(pillRight43 - midSlant - 4.0f, ms) + rightShiftPx * xs;
        float dx2 = 2.0f * xs;
        float dx8 = 8.0f * xs;
        gfx::fillTri(l + dx2, midY, l + dx8, midY - 4.0f, l + dx8, midY + 4.0f, leftCol);
        gfx::fillTri(r - dx2, midY, r - dx8, midY - 4.0f, r - dx8, midY + 4.0f, rightCol);
    }

    void drawValueArrows(float pillLeft43, float pillRight43, float rowY, float rowH, gfx::Rgba col)
    {
        drawValueArrowsEx(pillLeft43, pillRight43, rowY, rowH, col, col, 0.0f, 0.0f);
    }

    float drawFooterBadge(float x, float cy, float badgeH, const char* glyph, const char* label, u8 theme, u8 flags,
                          gfx::Rgba labelCol)
    {
        FooterBadgeItem it = {glyph, label, theme, flags, labelCol};
        return drawFooterBadges(x, cy, badgeH, &it, 1);
    }

    float drawFooterBadges(float x, float cy, float badgeH, const FooterBadgeItem* items, int count)
    {
        if (count <= 0)
        {
            return x;
        }
        if (count > 8)
        {
            count = 8;
        }
        float xs = gfx::xScale();
        struct BadgeSlot {
            float x, pillW, glyphW, gap, scale, textY;
            const gfx::Rgba* tc;
        };
        BadgeSlot sl[8];
        float curX = x;
        for (int i = 0; i < count; i++)
        {
            const FooterBadgeItem& it = items[i];
            bool dense = (it.flags & kBadgeDense) != 0;
            bool micro = (it.flags & kBadgeMicro) != 0;
            float cap = (dense || micro) ? kTypeMicro : kTypeMeta;
            float scale = scaleForCap(cap);
            float gwPx = gfx::textWidth(it.glyph, scale);
            float lwPx = gfx::textWidth(it.label, scale);
            bool round = (it.flags & kBadgeRound) != 0;
            float bw = round ? (badgeH * xs) : (gwPx + (dense ? 12.0f : 18.0f) * xs);
            float minW = (round ? badgeH : (badgeH + (micro ? 4.0f : 3.0f))) * xs;
            if (bw < minW) bw = minW;
            float gap = (dense ? 3.5f : ((it.flags & kBadgeTightGap) ? kFibTight : kFibGap)) * xs;
            float pad = (dense ? 5.5f : (micro ? 10.0f : ((it.flags & kBadgeWidePad) ? (kFibPad + kFibGap) : kFibPad)))
                        * xs;
            sl[i].x = curX;
            sl[i].pillW = bw;
            sl[i].glyphW = gwPx;
            sl[i].gap = gap;
            sl[i].scale = scale;
            sl[i].textY = textYForCap(cy - cap * 0.5f, scale);
            sl[i].tc = kBtnTheme[it.theme < 6 ? it.theme : 0];
            curX += bw + gap + lwPx + pad;
        }
        for (int i = 0; i < count; i++)
        {
            drawGlossyPillBadge(sl[i].x, cy - badgeH * 0.5f, sl[i].pillW, badgeH, sl[i].tc[0], sl[i].tc[1]);
        }
        for (int i = 0; i < count; i++)
        {
            const FooterBadgeItem& it = items[i];
            const BadgeSlot& s = sl[i];
            gfx::text(s.x + (s.pillW - s.glyphW) * 0.5f, s.textY, it.glyph, s.tc[2], s.scale);
            gfx::text(s.x + s.pillW + s.gap, s.textY, it.label, it.labelCol, s.scale);
        }
        return curX;
    }

    void drawFitText(float x, float y, const char* str, gfx::Rgba color, float scale, float maxW, bool centre)
    {
        float width = gfx::textWidth(str, scale);
        float sx = scale;
        if (width > maxW && width > 0.0f)
        {
            sx = scale * maxW / width;
            width = maxW;
        }
        gfx::text(centre ? x - width * 0.5f : x, y, str, color, sx, scale);
    }

    void drawScrollBarFloat(float left43, float topY, float height, int count, float scrollF, int visible,
                            gfx::Rgba trackCol, gfx::Rgba thumbTop, gfx::Rgba thumbBot)
    {
        if (count <= visible)
        {
            return;
        }
        float ms = menuScale();
        float left = mapX(left43, ms);
        float width = kScrollW * ms;
        gfx::fillRect(left, topY, width, height, trackCol);
        float inner = height - 4.0f;
        float length = inner * i2f(visible) / i2f(count);
        if (length < kFibRowH)
        {
            length = kFibRowH;
        }
        float maxScroll = i2f(count - visible);
        if (scrollF < 0.0f)
        {
            scrollF = 0.0f;
        }
        if (scrollF > maxScroll)
        {
            scrollF = maxScroll;
        }
        float thumbY = topY + 2.0f + (inner - length) * scrollF / maxScroll;
        gfx::fillGradV(left + ms, thumbY, width - 2.0f * ms, length, thumbTop, thumbBot);
    }

    float easeOutQuart(float t)
    {
        float u = t <= 0.0f ? 1.0f : (t >= 1.0f ? 0.0f : 1.0f - t);
        float u2 = u * u;
        return 1.0f - u2 * u2;
    }

    float chase60(float cur, float target, float alpha)
    {
        float d = target - cur;
        return (d > -0.25f && d < 0.25f) ? target : (cur + d * alpha);
    }

    float modalAnimStep(ModalAnim& a, float& alphaOut)
    {
        if (a.enter > 0)
        {
            float t = easeOutCubic(i2f(9 - a.enter--) / 8.0f);
            alphaOut = 0.25f + 0.75f * t;
            return i2f(-static_cast<int>((1.0f - t) * 6.0f + 0.5f));
        }
        if (a.exit > 0)
        {
            float t = easeOutQuart(i2f(5 - a.exit--) / 4.0f);
            alphaOut = 1.0f - t;
            return i2f(static_cast<int>(t * 4.0f + 0.5f));
        }
        alphaOut = 1.0f;
        return 0.0f;
    }

    float modalAnimCursor(ModalAnim& a, float targetY)
    {
        a.cursorY = a.hasCursor ? chase60(a.cursorY, targetY, 0.52f) : targetY;
        a.hasCursor = 1;
        return a.cursorY;
    }

    float modalAnimScroll(ModalAnim& a, float targetY)
    {
        if (!a.hasScroll)
        {
            a.scrollY = targetY;
            a.hasScroll = 1;
            return a.scrollY;
        }
        float d = targetY - a.scrollY;
        // Cap large page-flip jumps (e.g. L/R in Saved Lab Setups) to ~3 rows of travel so scroll settles cleanly.
        if (d > 78.0f)
        {
            a.scrollY = targetY - 78.0f;
        }
        else if (d < -78.0f)
        {
            a.scrollY = targetY + 78.0f;
        }
        a.scrollY = chase60(a.scrollY, targetY, 0.52f);
        return a.scrollY;
    }

    void stepPaneSlide(u8& tick, u8 maxTicks, s8 dir, float& sxOff, float& paneAlpha)
    {
        sxOff = 0.0f;
        paneAlpha = 1.0f;
        if (tick == 0 || maxTicks == 0)
        {
            return;
        }
        float frac = i2f(maxTicks + 1 - tick) / i2f(maxTicks);
        bool exitSlide = dir < 0;
        float ease = exitSlide ? easeOutQuart(frac) : easeOutCubic(frac);
        sxOff = snapPx(i2f(dir) * (1.0f - ease) * (exitSlide ? 10.0f : 14.0f));
        float minA = exitSlide ? 0.55f : 0.45f;
        paneAlpha = minA + (1.0f - minA) * ease;
        tick--;
        if (tick == 0)
        {
            sxOff = 0.0f;
            paneAlpha = 1.0f;
        }
    }
#if defined(TM_MODULE_EXTRA) && defined(__MWERKS__)
#pragma force_active reset
#endif
#endif
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
}
}
}
