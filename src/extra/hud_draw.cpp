#include "extra/hud_draw.h"

#include <GX/GXGeometry.h>
#include <GX/GXTypes.h>
#include <gf/gf_camera.h>
#include <ip/ip_padconfig.h>
#include <string.h>

#include "extra/di_cstick_core.h"
#include "extra/drill_hud.h"
#include "extra/drill_practice_driver.h"
#include "extra/extra2_bridge.h"
#include "extra/menu_descriptions.h"
#include "extra/net_alloc.h"
#include "extra/scenario_presets.h"
#include "main/display/display.h"
#include "main/display/input_display.h"
#include "main/game/match.h"
#include "main/game/tracker.h"
#include "main/gfx/text.h"
#include "main/settings.h"
#include "main/ui/match_hud.h"
#include "main/ui/osd.h"
#include "main/ui/state_colors.h"
#include "main/ui/style.h"
#include "shared/drill_session.h"
#include "shared/game/mem.h"
#include "shared/game/scene.h"
#include "shared/math_util.h"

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
        gfx::textShadow(x, y, text, color, 0x000000D4u, scale, scale, gfx::xScale(), 1.0f);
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

#ifdef __MWERKS__
#pragma dont_inline on
#endif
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
        gfx::textShadow(dx, dy, text, fg, sh, sx, sc, gfx::xScale(), 1.0f);
    }

    void drawShadowCapCenter(float cx, float capY, const char* text, gfx::Rgba color, float cap, float maxW)
    {
        drawFitCapCenter(cx, capY, text, color, cap, maxW, 1.0f, kCapShadow);
    }

#ifdef __MWERKS__
#pragma force_active on
#endif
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
            gfx::fillRect(x + inset, y, w - 2.0f * inset, 2.0f, fadeRgba(kSmokedDivider, alpha));
        }
    }

    void drawShadowCapCenterAlpha(float cx, float capY, const char* text, gfx::Rgba color, float cap,
                                  float maxW, float alpha)
    {
        drawFitCapCenter(cx, capY, text, color, cap, maxW, alpha, kCapShadowAlpha);
    }

    void drawOutlinedText(float x, float y, const char* text, gfx::Rgba color, float sx, float sy, float alpha)
    {
        gfx::textOutlined(x, y, text, fadeRgba(color, alpha), fadeRgba(kHudOutlineEdge, alpha), sx, sy, gfx::xScale(),
                          1.0f);
    }

    void drawOutlinedCapCenter(float cx, float capY, const char* text, gfx::Rgba color, float cap, float maxW,
                               float alpha)
    {
        drawFitCapCenter(cx, capY, text, color, cap, maxW, alpha, kCapOutlined);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    bool hudTrainingSidebarShown()
    {
        return game::trainingGameMode() && main::settings().display.hud != main::kMatchHudOff && ui::matchHudCounterShown();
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
        float maxW = bw - 2.0f * ui::style::kFibGap * xs;

        const float cellH = bh / i2f(count);
        drawSmokedPlate(b.x0, b.y0, bw, bh, fadeRgba(0x10101090u, alpha));
        for (int i = 1; i < count; i++)
        {
            float seamY = b.y0 + i2f(i) * cellH;
            drawPlateDivider(b.x0, seamY - 1.0f, bw, xs, alpha);
        }
        const float kLabelCap = 8.0f;
        const float kValueCap = 12.0f;
        const float kInnerGap = 5.5f;
        const float kBlockH = kLabelCap + kInnerGap + kValueCap;
        const u8 cbMode = ui::activeColorblindMode();
        for (int i = 0; i < count; i++)
        {
            float cellTop = b.y0 + i2f(i) * cellH;
            float blockTop = cellTop + (cellH - kBlockH) * 0.5f;
            if (rows[i].label != NULL && rows[i].label[0] != '\0')
            {
                drawShadowCapCenterAlpha(cx, blockTop, rows[i].label, kHudTextLabel, kLabelCap, maxW, alpha);
            }
            if (rows[i].value != NULL && rows[i].value[0] != '\0')
            {
                gfx::Rgba rawVc = rows[i].valueColor != 0u ? rows[i].valueColor : kHudTextValue;
                gfx::Rgba vc = ui::remapGradeColor(rawVc, cbMode);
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
#ifdef __MWERKS__
#pragma force_active reset
#endif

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

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    bool hudTopCenterBar43Active()
    {
        const main::Settings& s = main::settings();
        if (s.osd.timingBar != main::kTimingBarOff || s.general.ledgeHud != 0)
        {
            return true;
        }
        if (s.general.frameMeter != main::kFrameMeterOff)
        {
            for (int i = 0; i < game::kMaxTracked; i++)
            {
                const game::Tracked* t = game::tracked(i);
                if (t != NULL && t->used && !t->partner && t->playerNo >= 2)
                {
                    return true;
                }
            }
        }
        return false;
    }

    float hudInfoTop(float width, bool wide)
    {
        using namespace ui::layout;
        const main::Settings& s = main::settings();
        float top = infoTop(topBand(), width, wide);
        bool counter = game::trainingGameMode() && s.display.hud != main::kMatchHudOff
                       && (ui::matchHudCounterShown() || ui::matchHudComboCounterShown());
        if (counter && overlapsNativeComboCounter(kInfoLeft, kInfoLeft + width, wide) && 77.0f + kStepGap > top)
        {
            top = 77.0f + kStepGap;
        }
        if (!wide && hudTopCenterBar43Active() && top < 122.0f)
        {
            top = 122.0f;
        }
        return top;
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
        float w = infoWidth(main::kInfoMedium, wide);
        if (s.display.psaInspector != main::kPsaOff)
        {
            float psaW = kPsaWidth * xsOf(wide);
            if (psaW > w)
            {
                w = psaW;
            }
        }
        float top = hudInfoTop(w, wide);
        float bot = hr > 0 ? top + infoHeight(hr, main::kInfoMedium) : top;
        if (cr > 0)
        {
            bot = infoCpuTop(top, bot) + infoHeight(cr, main::kInfoMedium);
        }
        return bot;
    }

    float hudViewerColumnBottom(bool wide)
    {
        int vSlots = ui::layout::inputViewerSlotCount(effectiveViewerWho());
        return ui::layout::rightColumnBottom(ui::layout::topBand(), vSlots, false, false, wide, false, 0,
                                             hudTrainingSidebarShown());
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
            if (infoBot <= 0.0f)
            {
                float minY = hudInfoTop(b.x1 - b.x0, wide);
                if (minY > b.y0)
                {
                    float h = b.y1 - b.y0;
                    b.y0 = minY;
                    b.y1 = minY + h;
                }
            }
            return b;
        }
        if (kind == kHudCardAdaptive)
        {
            return adaptiveHudBox(band, vSlots, false, false, wide, 0.0f, sidebar);
        }
        return drillHudBox(wide);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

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
            if (!wide && hudTopCenterBar43Active() && sideBot < 122.0f - kStepGap)
            {
                sideBot = 122.0f - kStepGap;
            }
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
            int vSlots = inputViewerSlotCount(effectiveViewerWho());
            bool hasAdaptive = training && !cpuStandby && s.cpu.options.control == cpu::kControlLab
                               && s.cpu.options.adaptiveMode != cpu::kAdaptiveOff;
            int plateRows = 0;
            if (!vsReadOnly && training)
            {
#if defined(__MWERKS__) && defined(TM_MODULE_EXTRA) && !defined(TM_MODULE_EXTRA2)
                int activeD = extra2DrillHudActiveId();
                plateRows = activeD != 0 ? (activeD == drills::kDrillItemTraining ? 2 : 3)
                                         : extra2ScenarioPlateRows(game::matchState());
#else
                int activeD = drillHudActiveId();
                plateRows = activeD != 0 ? (activeD == drills::kDrillItemTraining ? 2 : 3)
                                         : scenarioPresetsPlateRows(game::matchState());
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
