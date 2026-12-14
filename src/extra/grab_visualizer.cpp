// Grab, Search / Tether, and Item-Pickup Visualizer for Project+ 3.2.1.
//
// Reads active collision shapes directly from P+ 3.2.1 fighter/weapon modules:
//   - Grab boxes: soCollisionCatchModuleImpl (+0x2C parts, +0xC0 soCollision, group 0)
//   - Search / Tether boxes: soCollisionSearchModuleImpl (+0x2C parts, +0xB8 soCollision,
//     part+0x58 group, +0xFC/+0x100 check interval)
//   - Item-pickup boxes: soAreaModuleImpl (+0x30 area instances, soAreaData+1 == 4
//     Fighter_Group_Item_Pickup, gfArea+0x1C bit 0x80 enabled)
//
// Renders capsules/spheres via stock P+ 3.2.1's kBubble (0x80541FA0, gated on
// 0x805483FF == 1) and rectangular item-pickup areas via GX_LINESTRIP, restoring
// camera GX state afterward. Zero heap allocation; zero work when disabled.
#include "extra/drill_practice_driver.h"
#include "extra/grab_visualizer.h"
#include "extra/hud_draw.h"
#include "extra/net_alloc.h"
#include "extra/pplus_collision.h"

#include <GX/GXTypes.h>
#include <ft/fighter.h>
#include <gf/gf_camera.h>
#include <gf/gf_task.h>
#include <so/so_kind.h>
#include <so/so_module_accesser.h>
#include <string.h>

#include "main/display/display.h"
#include "main/game/fighters.h"
#include "main/game/tracker.h"
#include "main/gfx/draw.h"
#include "main/settings.h"
#include "shared/game/mem.h"
#include "shared/log.h"
#include "shared/pplus_addrs.h"
#include "shared/telemetry.h"

namespace tm {
namespace extra {
    namespace {
        enum {
#if TM_TEST_TELEMETRY
            kDebugMagic = 0x544D4756,            // "TMGV"
#endif
            kAreaSetup = addrs::rel::kSoAreaSetup, // soAreaModuleImpl::setup (shared by ftAreaModuleImpl)
            kAreaSlotSetup = 0x28,
            kSearchPartGroup = 0x58,             // soCollisionSearchPart::m_groupIndex (88)
            kAreaInstances = 0x30,               // soAreaModuleImpl::m_areaInstanceArray
            kAreaInstData = 0x00,                // soAreaInstance::m_areaData
            kAreaInstGf = 0x04,                  // soAreaInstance::m_gfArea
            kAreaInstFlags = 0x1D,               // soAreaInstance flags byte (0x807AE7CC)
            kAreaInstInitBit = 0x40,             // initialized bit (soAreaModuleImpl::update / setWhole)
            kAreaDataGroup = 0x01,               // soAreaData::m_group
            kAreaGroupItemPickup = 0x04,         // gfArea::Fighter_Group_Item_Pickup
            kGfAreaShapeType = 0x18,             // gfArea::m_shapeType (0 Rect, 1 Circle)
            kGfAreaFlags = 0x1C,                 // gfArea flags byte (bit 0x80 = enabled)
            kGfAreaEnabledBit = 0x80,
            kGfAreaPos = 0x20,                   // gfArea::m_pos (Vec2f)
            kGfAreaShapeData = 0x48,             // Rect: 4x Vec2f local corners; Circle: Vec2f offset + float r
            kGfAreaCircleRadius = 0x50,
            kMaxAreas = 32,
            kMaxItemRects = 24
        };

        const u8 kItemLineWidth = 18;

#if TM_TEST_TELEMETRY
        // RAM telemetry block exposed for live Dolphin tests ("TMGV").
        struct GrabVizDebugBlock {
            u32 magic;            // 0x00 "TMGV"
            u32 shapeOk;          // 0x04
            u32 bubbleOk;         // 0x08
            u32 frame;            // 0x0C
            u32 grabShapes;       // 0x10 (current frame)
            u32 searchShapes;     // 0x14 (current frame)
            u32 itemShapes;       // 0x18 (current frame)
            u32 totalGrabDrawn;   // 0x1C
            u32 totalSearchDrawn; // 0x20
            u32 totalItemDrawn;   // 0x24
            u32 drawCalls;        // 0x28
        };
#endif

        struct ItemRect {
            float xs[4];
            float ys[4];
        };

        bool s_shapeOk = false;
        bool s_bubbleOk = false;
        u8 s_cbMode = 0;
#if TM_TEST_TELEMETRY
        GrabVizDebugBlock* s_debug = NULL;
#endif

        bool drawCollisionShape(const void* shape, u8 kind, const float viewMtx[3][4], bool& drewBubble)
        {
            if (!s_bubbleOk)
            {
                return false;
            }
            u32 c1 = grabVizColor(kind, s_cbMode);
            if (!collEmitShapeBubble(shape, c1, grabVizShadeColor(c1), viewMtx, drewBubble))
            {
                return false;
            }
#if TM_TEST_TELEMETRY
            s_debug->drawCalls++;
#endif
            return true;
        }

        void drawCollModule(const void* mod, bool isSearch, const float viewMtx[3][4], bool& drewBubble)
        {
            CollPartCursor cur;
            if (!s_shapeOk || !collOpenModule(mod, isSearch ? kCollModSearch : kCollModCatch, cur))
            {
                return;
            }
#if TM_TEST_TELEMETRY
            GrabVizDebugBlock* const dbg = s_debug;
#endif
            int id = 0;
            while (const void* part = collNextActivePart(cur, id))
            {
                u32 group = isSearch ? game::wordAt(part, kSearchPartGroup) : 0u;
                const void* shape = collShapeOf(cur.coll, cur.groups, id, group);
                if (drawCollisionShape(shape, isSearch ? kGrabVizSearch : kGrabVizGrab, viewMtx, drewBubble))
                {
#if TM_TEST_TELEMETRY
                    if (isSearch)
                    {
                        dbg->searchShapes++;
                        dbg->totalSearchDrawn++;
                    }
                    else
                    {
                        dbg->grabShapes++;
                        dbg->totalGrabDrawn++;
                    }
#endif
                }
            }
        }

        void drawCatchAndSearch(const soModuleEnumeration* m, const float viewMtx[3][4], bool& drewBubble)
        {
            drawCollModule(m->m_collisionCatchModule, false, viewMtx, drewBubble);
            drawCollModule(m->m_collisionSearchModule, true, viewMtx, drewBubble);
        }

        void drawItemAreas(const soModuleEnumeration* m, const float viewMtx[3][4], bool& drewBubble,
                           bool drawRectLines, int& rectCount)
        {
            if (m == NULL || !game::isRamWord(m->m_areaModule, kAreaInstances))
            {
                return;
            }
            const void* areaMod = m->m_areaModule;
            const void* vt = reinterpret_cast<const void*>(game::wordAt(areaMod, 0));
            if (!game::isRamWord(vt, kAreaSlotSetup)
                || game::wordAt(vt, kAreaSlotSetup) != kAreaSetup + collMeleeDelta())
            {
                return;
            }
            const void* instArr = reinterpret_cast<const void*>(game::wordAt(areaMod, kAreaInstances));
            const void* calls =
                game::isRamWord(instArr) ? reinterpret_cast<const void*>(game::wordAt(instArr, 0)) : NULL;
            if (!game::isRamWord(calls))
            {
                return;
            }
            int count = collArraySize(instArr, calls);
            if (count <= 0)
            {
                return;
            }
#if TM_TEST_TELEMETRY
            GrabVizDebugBlock* const dbg = s_debug;
#endif
            for (int i = 0; i < count && i < kMaxAreas; i++)
            {
                const void* inst = collArrayAt(instArr, calls, i);
                if (!game::isRamWord(inst, kAreaInstFlags & ~3u)
                    || (game::byteAt(inst, kAreaInstFlags) & kAreaInstInitBit) == 0)
                {
                    continue;
                }
                const void* data = reinterpret_cast<const void*>(game::wordAt(inst, kAreaInstData));
                const void* gf = reinterpret_cast<const void*>(game::wordAt(inst, kAreaInstGf));
                if (!game::isRamWord(data) || !game::isRamWord(gf, kGfAreaShapeData + 28u))
                {
                    continue;
                }
                if (game::byteAt(data, kAreaDataGroup) != kAreaGroupItemPickup)
                {
                    continue;
                }
                if ((game::byteAt(gf, kGfAreaFlags) & kGfAreaEnabledBit) == 0)
                {
                    continue;
                }
                u32 shapeType = game::wordAt(gf, kGfAreaShapeType);
                float px = collFloatAt(gf, kGfAreaPos);
                float py = collFloatAt(gf, kGfAreaPos + 4);
                if (drawRectLines)
                {
                    if (shapeType != 0 || rectCount >= kMaxItemRects)
                    {
                        continue;
                    }
                    ItemRect r;
                    for (int k = 0; k < 4; k++)
                    {
                        r.xs[k] = px + collFloatAt(gf, kGfAreaShapeData + 8u * static_cast<u32>(k));
                        r.ys[k] = py + collFloatAt(gf, kGfAreaShapeData + 8u * static_cast<u32>(k) + 4u);
                    }
                    if (grabVizValidRect(r.xs, r.ys))
                    {
                        rectCount++;
                        u32 lineCol = grabVizItemLineColor(s_cbMode);
                        gfx::lineBegin(GX_LINESTRIP, 5, kItemLineWidth);
                        for (int k = 0; k < 5; k++)
                        {
                            gfx::vertex(r.xs[k & 3], r.ys[k & 3], lineCol);
                        }
#if TM_TEST_TELEMETRY
                        dbg->itemShapes++;
                        dbg->totalItemDrawn++;
                        dbg->drawCalls++;
#endif
                    }
                }
                else if (shapeType == 1 && s_bubbleOk)
                {
                    float cx = px + collFloatAt(gf, kGfAreaShapeData);
                    float cy = py + collFloatAt(gf, kGfAreaShapeData + 4);
                    float radius = collFloatAt(gf, kGfAreaCircleRadius);
                    if (grabVizValidCoord(cx) && grabVizValidCoord(cy) && grabVizValidRadius(radius))
                    {
                        float pos[3] = {cx, cy, 0.0f};
                        float scaleMtx[3][4];
                        collIdentityMatrix34(scaleMtx);
                        u32 c1 = grabVizColor(kGrabVizItem, s_cbMode);
                        collDrawBubble(static_cast<double>(radius), scaleMtx, pos, pos, c1, grabVizShadeColor(c1),
                                       viewMtx);
                        drewBubble = true;
#if TM_TEST_TELEMETRY
                        dbg->itemShapes++;
                        dbg->totalItemDrawn++;
                        dbg->drawCalls++;
#endif
                    }
                }
            }
        }

        struct WeaponWalkCtx {
            u8 who;
            const CollFighterSlot* slots;
            const float (*viewMtx)[4];
            bool* drewBubble;
        };

        void visitWeaponModule(const soModuleEnumeration* m, int slot, void* user)
        {
            WeaponWalkCtx* ctx = static_cast<WeaponWalkCtx*>(user);
            bool drawIt = slot >= 0 ? ctx->slots[slot].wanted : (ctx->who == display::kWhoBoth);
            if (drawIt)
            {
                drawCatchAndSearch(m, ctx->viewMtx, *ctx->drewBubble);
            }
        }

        void drawWeaponModules(u8 who, const CollFighterSlot slots[game::kMaxFighters], const float viewMtx[3][4],
                               bool& drewBubble)
        {
            WeaponWalkCtx ctx = {who, slots, viewMtx, &drewBubble};
            collWalkCategoryTasks(gfTask::Category_Weapon, StageObject_Weapon, true, false, slots,
                                  game::kMaxFighters, visitWeaponModule, &ctx);
        }
    }

    void grabVizAttach()
    {
        bool shapeOk = collShapeSupported();
        bool bubbleOk = collBubbleSupported();
        s_shapeOk = shapeOk;
        s_bubbleOk = bubbleOk;
#if TM_TEST_TELEMETRY
        freeNetPtr(s_debug);
        GrabVizDebugBlock* const dbg = allocNetArray<GrabVizDebugBlock>(1);
        s_debug = dbg;
        if (dbg == NULL)
        {
            return;
        }
        dbg->magic = kDebugMagic;
        dbg->shapeOk = shapeOk ? 1u : 0u;
        dbg->bubbleOk = bubbleOk ? 1u : 0u;
        TM_LOG("grabviz: debug block at %08x; shape %s, bubble %s\n", dbg, shapeOk ? "ok" : "off",
               bubbleOk ? "ok" : "off");
#endif
    }

    void grabVizDetach()
    {
        s_shapeOk = false;
        s_bubbleOk = false;
#if TM_TEST_TELEMETRY
        freeNetPtr(s_debug);
#endif
    }

    void grabVizDraw(const game::MatchState& match)
    {
#if TM_TEST_TELEMETRY
        if (s_debug == NULL)
        {
            return;
        }
        GrabVizDebugBlock& dbg = *s_debug;
        dbg.grabShapes = 0;
        dbg.searchShapes = 0;
        dbg.itemShapes = 0;
#endif
        const main::DisplaySettings& d = main::settings().display;
        if (!match.running || match.paused || d.grabVisualizer == display::kWhoNone)
        {
            return;
        }
        gfCameraManager* camMgr = gfCameraManager::getManager();
        if (!game::isRam(camMgr))
        {
            return;
        }
#if TM_TEST_TELEMETRY
        dbg.frame = static_cast<u32>(game::trackerFrame());
#endif

        s_cbMode = ui::activeColorblindMode();
        float viewMtx[3][4];
        memcpy(viewMtx, &camMgr->m_cameras[0], sizeof(viewMtx));

        CollFighterSlot slots[game::kMaxFighters];
        memset(slots, 0, sizeof(slots));
        int itemRectCount = 0;
        bool drewBubble = false;

        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        bool cpuStandby = drillPracticeCpuInStandby();
        for (int i = 0; i < n; i++)
        {
            int p = refs[i].playerNo;
            if (p < 0 || p >= game::kMaxFighters)
            {
                continue;
            }
            bool isCpu = display::cpuPlayer(refs[i]);
            bool wanted = !(cpuStandby && isCpu) && grabVizWhoMatches(d.grabVisualizer, isCpu);
            collFillFighterSlot(slots[p], refs[i], wanted);
            if (!wanted)
            {
                continue;
            }
            Fighter* pair[2] = {refs[i].fighter, (refs[i].partner != refs[i].fighter) ? refs[i].partner : NULL};
            for (int k = 0; k < 2; k++)
            {
                const soModuleEnumeration* m = pair[k] != NULL ? game::fighterModules(pair[k]) : NULL;
                if (m != NULL)
                {
                    drawCatchAndSearch(m, viewMtx, drewBubble);
                    drawItemAreas(m, viewMtx, drewBubble, false, itemRectCount);
                }
            }
        }

        drawWeaponModules(d.grabVisualizer, slots, viewMtx, drewBubble);

        // kBubble alters GX TEV/blend/matrix state; restore camera GX state
        // before drawing item-pickup line outlines or any subsequent pass.
        if (drewBubble)
        {
            endWorld3dPass(camMgr, true);
        }

        for (int i = 0; i < n; i++)
        {
            int p = refs[i].playerNo;
            if (p < 0 || p >= game::kMaxFighters || !slots[p].wanted)
            {
                continue;
            }
            Fighter* pair[2] = {refs[i].fighter, (refs[i].partner != refs[i].fighter) ? refs[i].partner : NULL};
            for (int k = 0; k < 2; k++)
            {
                const soModuleEnumeration* m = pair[k] != NULL ? game::fighterModules(pair[k]) : NULL;
                if (m != NULL)
                {
                    drawItemAreas(m, viewMtx, drewBubble, true, itemRectCount);
                }
            }
        }
    }
}
}
