#include "main/gfx/draw.h"

#include <GX/GXGeometry.h>
#include <GX/GXHardware.h>
#ifdef __MWERKS__
#include <GX/GXAttr.h>
#include <GX/GXPixel.h>
#include <GX/GXTev.h>
#include <GX/GXTypes.h>
#endif
#include <GX/GXTransform.h>
#include <gf/gf_camera.h>
#include <gf/gf_draw.h>

#include "shared/perf.h"

namespace tm {
namespace gfx {
    enum { kMainCamera = 0, k2dCamera = 4 };

    static float s_xScale = 1.0f;
    static bool s_wide = false;
    // The camera shapes and text are drawn in: the 2D one between begin()
    // and end(), else the main one (the stage's space).
    static int s_camera = kMainCamera;
    // The GX state left by our last draw in a 2D pass, where only our own
    // code draws between begin() and end(); shapes after shapes and text
    // after text don't set it again. Outside a 2D pass the game's and
    // Project+'s routines draw between ours, so it is always set.
    enum State { kStateNone, kStateShape, kStateText };
    static State s_state = kStateNone;

    bool textStateKept()
    {
        return s_state == kStateText;
    }

    void keepTextState()
    {
        s_state = s_camera == k2dCamera ? kStateText : kStateNone;
    }

    // Called by the extra module (the TDI editor's textured knob).
#ifdef TM_MODULE_MAIN
#pragma force_active on
#endif
    void forgetState()
    {
        s_state = kStateNone;
    }
#ifdef TM_MODULE_MAIN
#pragma force_active reset
#endif

    void begin()
    {
        // Applies camera 4 of gfCameraManager, the game's 2D camera.
        gfDrawSetupCoord2D();
        s_camera = k2dCamera;
        s_state = kStateNone;
    }

#ifdef TM_MODULE_MAIN
#pragma force_active on
#endif
    void restoreGxDefaults()
    {
        // Restore Brawl's __GXInitGX defaults (0x801EE028..0x801EE190) so
        // 2D/3D overlays (crisp 2-stage TEV, textured alpha-compare, Z-off,
        // alpha-update-off, wide lines, cull-none) never leak into Brawl's
        // subsequent passes (such as IfPlayer's EFB-to-I4 nametag bake).
#ifdef __MWERKS__
        GXSetColorUpdate(TRUE);
        GXSetAlphaUpdate(TRUE);
        GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
        GXSetZMode(TRUE, GX_LEQUAL, TRUE);
        GXSetZCompLoc(TRUE);
        GXSetClipMode(GX_CLIP_ENABLE);
        GXSetNumTevStages(1);
        GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
        GXSetTevOp(GX_TEVSTAGE0, GX_MODULATE);
        GXSetTevSwapMode(GX_TEVSTAGE0, GX_TEV_SWAP0, GX_TEV_SWAP0);
        GXSetNumTexGens(1);
        GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
        GXSetLineWidth(6, 0);
        GXSetCullMode(GX_CULL_BACK);
#endif
    }
#ifdef TM_MODULE_MAIN
#pragma force_active reset
#endif

    void end()
    {
        restoreGxDefaults();
        s_camera = kMainCamera;
        s_state = kStateNone;
        gfCameraManager::getManager()->m_cameras[kMainCamera].setGX();
    }

    void setXScale(float scale)
    {
        s_xScale = scale;
        s_wide = scale < 1.0f;
    }

    float xScale()
    {
        return s_xScale;
    }

    void setWidescreen(bool wide)
    {
        s_wide = wide;
        s_xScale = wide ? 0.75f : 1.0f;
    }

    bool widescreen()
    {
        return s_wide;
    }

    // Called by the extra module (DI Display): kept here even
    // where every call in this module is inlined.
#ifdef TM_MODULE_MAIN
#pragma force_active on
#endif
    void vertex(float x, float y, Rgba color)
    {
        WGPIPE.f = x;
        WGPIPE.f = y;
        WGPIPE.f = 0.0f;
        WGPIPE.ui = color;
    }
#ifdef TM_MODULE_MAIN
#pragma force_active reset
#endif

    // Everything a shape needs, set before each one: vertex format 1 = position
    // (xyz f32) + colour (rgba8), one TEV stage passing the vertex colour,
    // alpha blending, no depth or alpha test (the game's helper, which also
    // selects position matrix 0), no culling, and the camera's view matrix
    // (gfCamera's first member, as setGX() loads it) in position matrix 0: the
    // helper does not load it and P+'s capsule renderer leaves each capsule's
    // there. Projection and viewport are the camera's (begin(), end() or
    // setGX()).
    void prepare()
    {
#ifdef TM_MODULE_MAIN
        TM_PERF_COUNT(kCountRects, 1);
#endif
        if (s_state == kStateShape && !TM_PERF_LEGACY())
        {
            return;
        }
        gfDrawSetVtxPosColorPrimEnvironment();
        GXSetCullMode(GX_CULL_NONE);
        GXLoadPosMtxImm(*reinterpret_cast<const Mtx*>(&gfCameraManager::getManager()->m_cameras[s_camera]),
                        GX_PNMTX0);
        s_state = s_camera == k2dCamera ? kStateShape : kStateNone;
    }

    // Only the extra module's DI Display draws lines: kept although unused
    // here.
#ifdef TM_MODULE_MAIN
#pragma force_active on
#endif
    void lineBegin(int primitive, int count, u8 width)
    {
        prepare();
        GXSetLineWidth(width, 0);
        GXBegin(static_cast<GXPrimitive>(primitive), GX_VTXFMT1, static_cast<u16>(count));
    }
#ifdef TM_MODULE_MAIN
#pragma force_active reset
#endif

    static inline void quad(float x, float y, float w, float h, Rgba color)
    {
        vertex(x, y, color);
        vertex(x + w, y, color);
        vertex(x + w, y + h, color);
        vertex(x, y + h, color);
    }

    void fillRect(float x, float y, float width, float height, Rgba color)
    {
        fillGradV(x, y, width, height, color, color);
    }

#ifdef TM_MODULE_MAIN
#pragma force_active on
#endif
    void fillGradV(float x, float y, float width, float height, Rgba top, Rgba bot)
    {
        prepare();
        GXBegin(GX_QUADS, GX_VTXFMT1, 4);
        vertex(x, y, top);
        vertex(x + width, y, top);
        vertex(x + width, y + height, bot);
        vertex(x, y + height, bot);
    }

    void fillTri(float x0, float y0, float x1, float y1, float x2, float y2, Rgba color)
    {
        prepare();
        GXBegin(GX_TRIANGLES, GX_VTXFMT1, 3);
        vertex(x0, y0, color);
        vertex(x1, y1, color);
        vertex(x2, y2, color);
    }

    // Quarter-circle cosine table at 15-degree steps (sin(k) = kCos7[6 - k]).
    static const float kCos7[7] = {1.00000f, 0.96593f, 0.86603f, 0.70711f, 0.50000f, 0.25882f, 0.00000f};

    void fillEllipse(float x, float y, float rx, float ry, Rgba color)
    {
        prepare();
        GXBegin(GX_TRIANGLEFAN, GX_VTXFMT1, 26);
        vertex(x, y, color);
        for (int k = 0; k < 6; k++)
        {
            vertex(x + kCos7[k] * rx, y + kCos7[6 - k] * ry, color);
        }
        for (int k = 0; k < 6; k++)
        {
            vertex(x - kCos7[6 - k] * rx, y + kCos7[k] * ry, color);
        }
        for (int k = 0; k < 6; k++)
        {
            vertex(x - kCos7[k] * rx, y - kCos7[6 - k] * ry, color);
        }
        for (int k = 0; k < 6; k++)
        {
            vertex(x + kCos7[6 - k] * rx, y - kCos7[k] * ry, color);
        }
        vertex(x + rx, y, color);
    }

    static inline int roundNonNegPx(float v)
    {
        return v <= 0.0f ? 0 : static_cast<int>(v + 0.5f);
    }

    bool pushScissor(float x0, float y0, float x1, float y1, ScissorState& saved)
    {
        GXGetScissor(&saved.x, &saved.y, &saved.w, &saved.h);
        f32 vp[6];
        GXGetViewportv(vp);
        float vx = vp[2] > 0.0f ? vp[0] : 0.0f;
        float vy = vp[3] > 0.0f ? vp[1] : 0.0f;
        float vw = vp[2] > 0.0f ? vp[2] : 640.0f;
        float vh = vp[3] > 0.0f ? vp[3] : 480.0f;

        int px0 = roundNonNegPx(vx + x0 * (vw / 640.0f));
        int py0 = roundNonNegPx(vy + y0 * (vh / 480.0f));
        int px1 = roundNonNegPx(vx + x1 * (vw / 640.0f));
        int py1 = roundNonNegPx(vy + y1 * (vh / 480.0f));

        int sx0 = static_cast<int>(saved.x);
        int sy0 = static_cast<int>(saved.y);
        int sx1 = sx0 + static_cast<int>(saved.w);
        int sy1 = sy0 + static_cast<int>(saved.h);

        if (px0 < sx0) px0 = sx0;
        if (py0 < sy0) py0 = sy0;
        if (px1 > sx1) px1 = sx1;
        if (py1 > sy1) py1 = sy1;
        if (px1 <= px0 || py1 <= py0)
        {
            return false;
        }
        GXSetScissor(static_cast<u32>(px0), static_cast<u32>(py0), static_cast<u32>(px1 - px0),
                     static_cast<u32>(py1 - py0));
        return true;
    }

    void popScissor(const ScissorState& saved)
    {
        GXSetScissor(saved.x, saved.y, saved.w, saved.h);
    }
#ifdef TM_MODULE_MAIN
#pragma force_active reset
#endif
}
}
