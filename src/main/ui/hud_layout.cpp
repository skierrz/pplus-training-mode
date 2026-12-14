#include "main/ui/hud_layout.h"

namespace tm {
namespace ui {
namespace layout {
    static Box s_labBand = {0.0f, 0.0f, 0.0f, 0.0f};

#ifdef TM_MODULE_MAIN
#pragma force_active on
#endif
    void setLabBand(const Box& band)
    {
        s_labBand = band;
    }
#ifdef TM_MODULE_MAIN
#pragma force_active reset
#endif

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static Box centeredLedgeBox(float half, float y0, float y1, bool wide, bool trainingSidebar = false)
    {
        float xs = xsOf(wide);
        float x0 = 320.0f - half;
        float x1 = 320.0f + half;
        float maxRight = trainingSidebar ? (trainingSidebarRoom(wide).x0 - kStepGap)
                                         : (kViewerRight - kViewerWidth * xs - kStepGap);
        if (x1 > maxRight)
        {
            float shift = x1 - maxRight;
            x0 -= shift;
            x1 -= shift;
        }
        if (x0 < kSafeMarginX)
        {
            x0 = kSafeMarginX;
        }
        Box b = {x0, y0, x1, y1};
        return b;
    }
    static Box ledgeBandBox(float y0, float y1, bool wide, bool trainingSidebar = false)
    {
        return centeredLedgeBox(wide ? 163.5f : 172.0f, y0, y1, wide, trainingSidebar);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

#ifdef TM_MODULE_MAIN
#pragma force_active on
#endif
    Box frameBarBox(int cells, bool wide, bool trainingSidebar)
    {
        float xs = xsOf(wide);
        float barScale = wide ? 0.90f : 1.0f;
        int n = cells > 0 ? cells : 1;
        float total = 4.0f * xs + n * (kCellW * barScale) + (n - 1) * (kCellGap * xs);
        float maxW = kBarMaxW * barScale;
        if (total > maxW)
        {
            total = maxW;
        }
        return centeredLedgeBox(total * 0.5f, kBarTop, kBarBottom, wide, trainingSidebar);
    }

    Box ledgedashBarBox(bool wide, bool trainingSidebar)
    {
        // Exact EVEN borderless trough widths (2px*xs / 2px pad + 31 cells):
        //  - 16:9 (xs=0.75): 31*9.0 + 30*1.5 + 2*1.5 = 327.0 Wii px (= 436 screen px EVEN)
        //  - 4:3  (xs=1.00): 31*10.0 + 30*1.0 + 2*2.0 = 344.0 px EVEN
        return ledgeBandBox(kLedgeBarTop, kLedgeBarBottom, wide, trainingSidebar);
    }

    Box ledgeLegendBox(bool wide, bool trainingSidebar)
    {
        return ledgeBandBox(kLedgeBarBottom + 1.0f, kLedgeBarBottom + 17.0f, wide, trainingSidebar);
    }

    Box timerRoom(bool wide)
    {
        static const Box k16 = {275.0f, 40.0f, 367.0f, 65.0f};
        static const Box k43 = {258.0f, 40.0f, 380.0f, 65.0f};
        return wide ? k16 : k43;
    }
#ifdef TM_MODULE_MAIN
#pragma force_active reset
#endif

#ifndef __MWERKS__
    Box ledgeHeaderBox(bool wide)
    {
        return centeredLedgeBox(206.0f * (wide ? 0.90f : 1.0f), kKeyY, kBarTop - 2.0f, wide);
    }
#endif

    Box counterRoom(bool wide)
    {
        static const Box k16 = {106.0f, 47.0f, 183.0f, 77.0f};
        static const Box k43 = {31.0f, 47.0f, 130.0f, 77.0f};
        return wide ? k16 : k43;
    }

    Box unite(const Box& a, const Box& b)
    {
        if (empty(a))
        {
            return b;
        }
        if (empty(b))
        {
            return a;
        }
        Box u = {a.x0 < b.x0 ? a.x0 : b.x0, a.y0 < b.y0 ? a.y0 : b.y0, a.x1 > b.x1 ? a.x1 : b.x1,
                 a.y1 > b.y1 ? a.y1 : b.y1};
        return u;
    }

#ifdef TM_MODULE_MAIN
#pragma force_active on
#endif
    float infoTop(const Box& band, float width, bool wide)
    {
        float x0 = infoLeft(wide);
        return !empty(band) && width > 0.0f && x0 < band.x1 && band.x0 < x0 + width && band.y1 > kInfoTop
                   ? band.y1 + kStepGap
                   : kInfoTop;
    }
#ifdef TM_MODULE_MAIN
#pragma force_active reset
#endif

    Box labBand(bool timer, int ledgeCells, bool wide, bool trainingSidebar)
    {
        Box band = timer ? timerRoom(wide) : none();
        if (ledgeCells > 0)
        {
            band = unite(band, ledgeBandBox(kLedgeBarTop, kLedgeBarBottom + 17.0f, wide, trainingSidebar));
        }
        return band;
    }

#ifdef TM_MODULE_MAIN
#pragma force_active on
#endif
    Box topBand()
    {
        return s_labBand;
    }
#ifdef TM_MODULE_MAIN
#pragma force_active reset
#endif
}
}
}
