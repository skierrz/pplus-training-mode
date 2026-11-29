#include "menu/menu_ui.h"

#include <gf/gf_pad_status.h>

#include "main/gfx/text.h"
#include "shared/game/pad_map.h"

namespace tm {
namespace menu {
    using namespace ui::style;

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    int stepRepeat(Repeat& r, bool down)
    {
        if (!down)
        {
            r.held = 0;
            return 0;
        }
        r.held++;
        if (r.held == 1)
        {
            r.next = kRepeatStart + 1;
            return 1;
        }
        if (r.held < r.next)
        {
            return 0;
        }
        r.next = r.held + kRepeatEvery;
        return 1;
    }

    const game::PadMap& menuPadMap(u32 controllerType)
    {
        return game::padMap(controllerType);
    }

    bool menuReopenPressed(const game::PadMap& map, u32 held, u32 pressed)
    {
        return game::reopenPressed(map, held, pressed);
    }

    BtnGlyphs btnGlyphs(u32 controllerType)
    {
        bool wii = controllerType == gfPadType::WIIMOTE;
        bool wiiShoulder = wii || controllerType == gfPadType::NUNCHUK;
        BtnGlyphs g;
        g.ok = wii ? "2" : "A";
        g.back = wii ? "1" : "B";
        g.alt = wii ? "A" : (controllerType == gfPadType::NUNCHUK ? "C" : "X");
        g.prev = wiiShoulder ? "-" : "L";
        g.next = wiiShoulder ? "+" : "R";
        g.pagePair = wiiShoulder ? "-/+" : "L/R";
        return g;
    }

    void drawHeaderShoulderPills(float leftX, float rightX, float midY, float pillW, float pillH, u32 controllerType)
    {
        BtnGlyphs g = btnGlyphs(controllerType);
        float pScale = scaleForCap(kTypeMeta);
        float pillY = midY - pillH * 0.5f;
        float textY = textYForCap(midY - kTypeMeta * 0.5f, pScale);
        const float xs[2] = {leftX, rightX};
        const char* gs[2] = {g.prev, g.next};
        for (int i = 0; i < 2; i++)
        {
            drawGlossyPillBadge(xs[i], pillY, pillW, pillH, kLabBtnLightTop, kLabBtnLightBot);
            gfx::text(xs[i] + (pillW - gfx::textWidth(gs[i], pScale)) * 0.5f, textY, gs[i], kLabBtnDarkText, pScale);
        }
    }

    void drawSlidingList(const SlideListGeom& g, const SlideListDyn& d, SlideRowDrawFn drawRows, void* ctx)
    {
        enum { kMaxDraw = 14 };
        float rowTop = g.rowBaseTop + d.dy;
        float hlL = g.hlLeft43 + d.sxOff;
        float hlR = g.hlRight43 + d.sxOff;
        float targetScrollY = static_cast<float>(d.scroll) * g.rowPitch;
        float scrollY = modalAnimScroll(*d.anim, targetScrollY);
        bool scrolling = (scrollY < targetScrollY - 0.25f || scrollY > targetScrollY + 0.25f);
        float drawScrollY = scrolling ? scrollY : targetScrollY;

        int drawStart = d.scroll;
        int drawEnd = d.scroll + g.visibleRows;
        if (scrolling)
        {
            drawStart = static_cast<int>(drawScrollY / g.rowPitch) - 1;
            if (drawStart < 0) drawStart = 0;
            drawEnd = drawStart + g.visibleRows + 3;
        }
        if (drawEnd > d.count) drawEnd = d.count;
        if (drawEnd - drawStart > kMaxDraw) drawEnd = drawStart + kMaxDraw;

        float rowOff43[kMaxDraw];
        float rowOffPx[kMaxDraw];
        float slidePx = d.slide43 != 0.0f ? w(d.slide43) : 0.0f;
        float selOff43 = d.slide43;
        float openElapsed = d.openTick > 0 ? static_cast<float>(9 - d.openTick) : 9.0f;
        for (int idx = drawStart; idx < drawEnd; idx++)
        {
            int local = idx - drawStart;
            if (d.openTick > 0)
            {
                float staggerT = easeOutCubic((openElapsed - static_cast<float>(local) * 0.45f) / 4.5f);
                rowOff43[local] = d.slide43 - (1.0f - staggerT) * 10.0f;
                rowOffPx[local] = w(rowOff43[local]);
            }
            else
            {
                rowOff43[local] = d.slide43;
                rowOffPx[local] = slidePx;
            }
            if (idx == d.cursor)
            {
                selOff43 = rowOff43[local];
            }
        }

        bool hasBar = (d.count > 0 && d.cursor >= d.scroll && d.cursor < d.scroll + g.visibleRows && d.cursor < d.count);
        bool barGliding = false;
        float barY = 0.0f;
        if (hasBar)
        {
            float targetY = g.rowBaseTop + static_cast<float>(d.cursor - d.scroll) * g.rowPitch;
            float animY = modalAnimCursor(*d.anim, targetY);
            barGliding = (animY < targetY - 0.25f || animY > targetY + 0.25f);
            barY = (barGliding ? animY : snapPx(targetY)) + d.dy;
        }

        gfx::ScissorState listSc;
        bool listClipped = false;
        bool listVisible = true;
        if (scrolling || d.sxOff != 0.0f || d.slide43 != 0.0f || d.openTick > 0)
        {
            listClipped = gfx::pushScissor(cx(g.clipLeft43), g.clipTopBase + d.dy, cx(g.clipRight43),
                                           g.clipBotBase + d.dy, listSc);
            listVisible = listClipped;
        }
        if (listVisible && d.count > 0)
        {
            setBarAlpha(d.paneAlpha);
            for (int idx = drawStart; idx < drawEnd; idx++)
            {
                float rx43 = rowOff43[idx - drawStart];
                float y = rowTop + static_cast<float>(idx) * g.rowPitch - drawScrollY;
                drawSlantBar(hlL + rx43, hlR + rx43, y, g.rowH, false, kLabRowSlateTop, kLabRowSlateBot,
                             kLabRowSlateEdge);
            }
            bool lensPass = hasBar && (barGliding || scrolling);
            if (lensPass)
            {
                drawRows(drawStart, drawEnd, drawScrollY, rowOffPx, 1, 0.0f, 0.0f, ctx);
            }
            if (hasBar)
            {
                float barOff43 = (barGliding || scrolling) ? d.slide43 : selOff43;
                float stripeR = d.stripeRight43 > 0.0f ? (d.stripeRight43 + barOff43) : 0.0f;
                drawGoldBar(hlL + barOff43, hlR + barOff43, barY, g.rowH, g.cursorSize, false, stripeR);
            }
            if (lensPass)
            {
                gfx::ScissorState lensSc;
                if (gfx::pushScissor(0.0f, barY, 640.0f, barY + g.rowH, lensSc))
                {
                    drawRows(drawStart, drawEnd, drawScrollY, rowOffPx, 2, barY, barY + g.rowH, ctx);
                    gfx::popScissor(lensSc);
                }
            }
            else
            {
                drawRows(drawStart, drawEnd, drawScrollY, rowOffPx, 0, 0.0f, 0.0f, ctx);
            }
            setBarAlpha(1.0f);
        }
        if (listClipped)
        {
            gfx::popScissor(listSc);
        }

        drawScrollBarFloat(g.sbX43, rowTop, static_cast<float>(g.visibleRows - 1) * g.rowPitch + g.rowH, d.count,
                           drawScrollY / g.rowPitch, g.visibleRows, kLabDivider, kLabTealTop, kLabTealBot);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
}
}
