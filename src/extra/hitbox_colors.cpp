#include "extra/hitbox_colors.h"

#include <GX/GXGeometry.h>
#include <GX/GXTypes.h>
#include <gf/gf_camera.h>
#include <so/posture/so_posture_module_impl.h>
#include <so/so_module_accesser.h>
#include <string.h>

#include "extra/hitbox_colors_core.h"
#include "extra/hud_draw.h"
#include "extra/net_alloc.h"
#include "extra/pplus_collision.h"
#include "main/display/display.h"
#include "main/game/fighters.h"
#include "main/game/freeze.h"
#include "main/game/replay_takeover.h"
#include "main/gfx/draw.h"
#include "main/settings.h"
#include "shared/game/mem.h"
#include "shared/log.h"
#include "shared/telemetry.h"

namespace tm {
namespace extra {
    namespace {
        enum {
#if TM_TEST_TELEMETRY
            kDebugMagic = 0x544D4843u, // "TMHC"
#endif
            kPartPower = 0x04,
            kPartVector = 0x18,
            kPartFlags38 = 0x38,
            kPartGroup = 0x88
        };

#if TM_TEST_TELEMETRY
        struct HitboxColorDebugBlock {
            u32 magic;          // 0x00 "TMHC"
            u32 shapeOk;        // 0x04
            u32 bubbleOk;       // 0x08
            u32 lastMode;       // 0x0C
            u32 lastParts;      // 0x10
            u32 lastGrabParts;  // 0x14
            u32 totalParts;     // 0x18
            u32 lastColors[8];  // 0x1C
        };

        HitboxColorDebugBlock s_debug;
#endif
        struct HitboxArrowsNet {
            HitboxArrowSpec arrows[8];
            HitboxArrowCandidate cands[16];
        };

        bool s_shapeOk = false;
        bool s_bubbleOk = false;
        bool s_deferArrows = false;
        HitboxArrowsNet* s_arrows = NULL;

        const void* nextVisibleAttackPart(CollPartCursor& cur, int& outId)
        {
            while (cur.nextId < cur.limit)
            {
                int id = cur.nextId++;
                const void* part = collArrayAt(cur.parts, cur.calls, id);
                if (game::isRam(part) && hitboxAttackPartStatusVisible(game::wordAt(part, 0)))
                {
                    outId = id;
                    return part;
                }
            }
            return NULL;
        }

        bool emitColoredShape(const void* coll, int gCount, int id, u32 group, u32 c1, const float viewMtx[3][4],
                              bool& drewBubble, const void** outShape = NULL)
        {
            const void* shape = collShapeOf(coll, gCount, id, group);
            if (outShape != NULL)
            {
                *outShape = shape;
            }
            return collEmitShapeBubble(shape, c1, hitboxShadeColor(c1), viewMtx, drewBubble);
        }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
        void drawLaunchArrows3d(const HitboxArrowSpec* arrows, int count)
        {
            if (count <= 0)
            {
                return;
            }
            gfCameraManager* camMgr = beginWorld3dPass();
            if (camMgr == NULL)
            {
                return;
            }
            const gfx::Rgba kOutline = 0x0B1018D8u;
            for (int i = 0; i < count; i++)
            {
                const HitboxArrowSpec& a = arrows[i];
                for (int pass = 0; pass < 2; pass++)
                {
                    gfx::Rgba col = pass == 0 ? kOutline : a.color;
                    if (a.kind == kHitboxArrowAutolink)
                    {
                        float h = a.markHalf;
                        gfx::lineBegin(GX_LINES, 8, pass == 0 ? 20 : 12);
                        emitLine3d(a.cx, a.cy + h, a.cx + h, a.cy, col);
                        emitLine3d(a.cx + h, a.cy, a.cx, a.cy - h, col);
                        emitLine3d(a.cx, a.cy - h, a.cx - h, a.cy, col);
                        emitLine3d(a.cx - h, a.cy, a.cx, a.cy + h, col);
                        GXEnd();
                    }
                    else
                    {
                        gfx::lineBegin(GX_LINES, 6, pass == 0 ? 22 : 12);
                        emitLine3d(a.cx, a.cy, a.tipX, a.tipY, col);
                        emitLine3d(a.tipX, a.tipY, a.b1X, a.b1Y, col);
                        emitLine3d(a.tipX, a.tipY, a.b2X, a.b2Y, col);
                        GXEnd();
                    }
                }
            }
            endWorld3dPass(camMgr, true);
        }

        void emitLaunchArrows(HitboxArrowsNet* buf, int candCount, float lrSign, u8 cbMode)
        {
            int arrowCount = selectDedupedHitboxArrows(buf->cands, candCount, lrSign, buf->arrows, 8, cbMode);
            if (arrowCount > 0)
            {
                drawLaunchArrows3d(buf->arrows, arrowCount);
            }
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
    }

    void hitboxColorsAttach()
    {
        freeNetPtr(s_arrows);
        s_arrows = static_cast<HitboxArrowsNet*>(allocNetZero(sizeof(HitboxArrowsNet)));
        bool shapeOk = collShapeSupported();
        bool bubbleOk = collBubbleSupported();
        s_shapeOk = shapeOk;
        s_bubbleOk = bubbleOk;
        s_deferArrows = false;
#if TM_TEST_TELEMETRY
        memset(&s_debug, 0, sizeof(s_debug));
        s_debug.magic = kDebugMagic;
        s_debug.shapeOk = shapeOk ? 1u : 0u;
        s_debug.bubbleOk = bubbleOk ? 1u : 0u;
        TM_LOG("hitbox_colors: debug block at %08x; shape %s, bubble %s\n", &s_debug, shapeOk ? "ok" : "off",
               bubbleOk ? "ok" : "off");
#endif
    }

    void hitboxColorsDetach()
    {
        freeNetPtr(s_arrows);
        s_shapeOk = false;
        s_bubbleOk = false;
        s_deferArrows = false;
#if TM_TEST_TELEMETRY
        s_debug.lastParts = 0;
        s_debug.lastGrabParts = 0;
#endif
    }

    bool drawColoredHitboxesModules(const soModuleEnumeration* m, bool isFighter)
    {
        const main::Settings& set = main::settings();
        const main::DisplaySettings& d = set.display;
        const u8 mode = d.hitboxColorMode;
        const bool inFrameAdv =
            (game::matchState().training
             && (set.general.frameAdvance != 0u || game::heldByOthers() || game::otherStopBits() != 0u))
            || (game::replaySession() && game::replayWatchPaused());
        const bool wantBubbles = mode != main::kHitboxColorDefault && s_bubbleOk;
        const bool wantArrows = main::studyDisplayActive(set.inputViewerOpts.hitboxArrows, inFrameAdv);
        if ((!wantBubbles && !wantArrows) || !s_shapeOk)
        {
            s_deferArrows = false;
            return false;
        }
        gfCameraManager* camMgr = gfCameraManager::getManager();
        if (m == NULL || !game::isRam(m->m_collisionAttackModule) || !game::isRam(camMgr))
        {
            s_deferArrows = false;
            return false;
        }
        const void* attack = m->m_collisionAttackModule;
        const void* vt = reinterpret_cast<const void*>(game::wordAt(attack, 0));
        if (!game::isRamWord(vt, kCollAttackSlotRenderDebug)
            || game::wordAt(vt, kCollAttackSlotRenderDebug) != kCollAttackRenderDebug + collMeleeDelta())
        {
            s_deferArrows = false;
            return false;
        }
        // When colored bubbles fall back to stock attackDraw (!s_bubbleOk), defer
        // 3D launch arrows until the post-attackDraw pass so arrows draw on top.
        if (mode != main::kHitboxColorDefault && !s_bubbleOk)
        {
            if (!s_deferArrows)
            {
                s_deferArrows = true;
                return false;
            }
            s_deferArrows = false;
        }
        else
        {
            s_deferArrows = false;
        }

        float viewMtx[3][4];
        memcpy(viewMtx, &camMgr->m_cameras[0], sizeof(viewMtx));

        bool drewBubble = false;
        bool isProp = wantBubbles && !hitboxColorIsPriority(mode);
        const u8 cbMode = ui::activeColorblindMode();
        float lrSign = (game::isRam(m->m_postureModule) && m->m_postureModule->getLr() < 0.0f) ? -1.0f : 1.0f;
        int candCount = 0;
#if TM_TEST_TELEMETRY
        if (s_debug.lastMode != mode)
        {
            s_debug.lastMode = mode;
            s_debug.lastParts = 0;
            s_debug.lastGrabParts = 0;
        }
        u32 figParts = 0;
#endif

        CollPartCursor cur;
        if (collOpenModule(attack, kCollModAttack, cur, isFighter))
        {
            s32 minP = 0x7FFFFFFF;
            s32 maxP = -0x7FFFFFFF;
            int id = 0;
            if (isProp)
            {
                while (const void* part = nextVisibleAttackPart(cur, id))
                {
                    s32 pwr = static_cast<s32>(game::wordAt(part, kPartPower));
                    if (pwr < minP) minP = pwr;
                    if (pwr > maxP) maxP = pwr;
                }
                cur.nextId = 0;
            }
            while (const void* part = nextVisibleAttackPart(cur, id))
            {
                HitboxPartProps props = decodeAttackPartFlags(
                    static_cast<s32>(game::wordAt(part, kPartPower)),
                    static_cast<s32>(game::wordAt(part, kPartVector)),
                    game::wordAt(part, kPartFlags38));
                const void* shape = NULL;
                bool ok = false;
                u32 color = 0u;
                if (wantBubbles)
                {
                    color = hitboxColorForMode(mode, id, props, minP, maxP, cbMode);
                    ok = emitColoredShape(cur.coll, cur.groups, id, game::wordAt(part, kPartGroup), color, viewMtx,
                                          drewBubble, &shape);
                }
                else
                {
                    shape = collShapeOf(cur.coll, cur.groups, id, game::wordAt(part, kPartGroup));
                    if (game::isRamWord(shape, kCollShapeActive) && game::byteAt(shape, kCollShapeActive) == 1)
                    {
                        float r = collFloatAt(shape, kCollShapeRadius);
                        float sx = collFloatAt(shape, 0);
                        float sy = collFloatAt(shape, 4);
                        ok = (r > 0.0f && r < 500.0f) && math::inCoordRange(sx) && math::inCoordRange(sy);
                    }
                }
                if (ok)
                {
                    if (wantArrows && s_arrows != NULL && candCount < 16 && game::isRam(shape))
                    {
                        HitboxArrowCandidate& c = s_arrows->cands[candCount++];
                        c.id = id;
                        c.power = props.power;
                        c.rawAngle = props.angle;
                        c.cx = collFloatAt(shape, 0);
                        c.cy = collFloatAt(shape, 4);
                        c.radius = collFloatAt(shape, kCollShapeRadius);
                    }
#if TM_TEST_TELEMETRY
                    if (wantBubbles)
                    {
                        if (figParts < 8)
                        {
                            s_debug.lastColors[figParts] = color;
                        }
                        figParts++;
                        s_debug.totalParts++;
                    }
#endif
                }
            }
#if TM_TEST_TELEMETRY
            if (figParts > 0)
            {
                s_debug.lastParts = figParts;
            }
#endif
        }

        // In Property mode, draw emerald grabboxes for fighters when Grab Visualizer is Off.
        if (isFighter && isProp && d.grabVisualizer == display::kWhoNone
            && collOpenModule(m->m_collisionCatchModule, kCollModCatch, cur))
        {
            int id = 0;
            u32 grabCol = hitboxPropertyColor(kHitPropGrab, cbMode);
#if TM_TEST_TELEMETRY
            u32 figGrabParts = 0;
#endif
            while (collNextActivePart(cur, id) != NULL)
            {
                if (emitColoredShape(cur.coll, cur.groups, id, 0, grabCol, viewMtx, drewBubble))
                {
#if TM_TEST_TELEMETRY
                    figGrabParts++;
                    s_debug.totalParts++;
#endif
                }
            }
#if TM_TEST_TELEMETRY
            if (figGrabParts > 0)
            {
                s_debug.lastGrabParts = figGrabParts;
            }
#endif
        }

        // Always restore main camera GX state before returning to the fighter loop in display.cpp.
        if (drewBubble)
        {
            endWorld3dPass(camMgr, true);
        }
        if (s_arrows != NULL && candCount > 0)
        {
            emitLaunchArrows(s_arrows, candCount, lrSign, cbMode);
        }
        return wantBubbles;
    }

    bool drawColoredHitboxes(Fighter* fighter)
    {
        return drawColoredHitboxesModules(game::fighterModules(fighter), true);
    }
}
}
