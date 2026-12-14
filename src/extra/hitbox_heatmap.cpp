// Hitbox Heatmap and Live Reach Bounds for Project+ 3.2.1
// (algorithm adapted from fudgepop01's SuperTraining hitbox heatmap; see
// CREDITS.md and THIRD_PARTY_NOTICES.md).
//
// Samples active attack parts on tracker frames via stock P+ 3.2.1's resident
// soCollision::getShape (0x80740A3C) into a ring buffer allocated from
// Heaps::Network on attach/detach, and renders capsules/spheres during
// display::render3d() via stock P+ 3.2.1's resident kBubble (0x80541FA0,
// gated on 0x805483FF == 1), restoring the camera GX state afterward.
#include "extra/drill_practice_driver.h"
#include "extra/hitbox_heatmap.h"
#include "extra/hud_draw.h"
#include "extra/net_alloc.h"
#include "extra/pplus_collision.h"

#include <GX/GXTypes.h>
#include <ft/fighter.h>
#include <gf/gf_camera.h>
#include <gf/gf_task.h>
#include <so/motion/so_motion_module_impl.h>
#include <so/posture/so_posture_module_impl.h>
#include <so/so_kind.h>
#include <so/so_module_accesser.h>
#include <string.h>

#include "main/display/display.h"
#include "main/game/fighters.h"
#include "main/gfx/draw.h"
#include "main/settings.h"
#include "shared/game/mem.h"
#include "shared/log.h"
#include "shared/math_util.h"
#include "shared/telemetry.h"

namespace tm {
namespace extra {
    namespace {
        enum {
#if TM_TEST_TELEMETRY
            kDebugMagic = 0x544D484D, // "TMHM"
#endif
            kPosturePos = 0x0C,
            kPartGroup = 0x88,
            kUnownedSlot = 0xFF
        };

        const u8 kBoundsLineWidth = 18;

#if TM_TEST_TELEMETRY
        // RAM debug struct exposed for live Dolphin tests ("TMHM").
        struct HeatmapDebugBlock {
            u32 magic;        // 0x00 "TMHM"
            u32 shapeOk;      // 0x04
            u32 bubbleOk;     // 0x08
            u32 ringCount;    // 0x0C
            u32 totalSampled; // 0x10
            u32 drawCalls;    // 0x14
            u32 boundsDrawn;  // 0x18
            u32 resets;       // 0x1C
            HitboxBounds bounds[kHeatmapMaxFighters]; // 0x20
        };
#endif

        struct HeatmapNet {
            HeatmapRing ring;
#if TM_TEST_TELEMETRY
            HeatmapDebugBlock debug;
#else
            HitboxBounds bounds[kHeatmapMaxFighters];
#endif
            bool shapeOk;
            bool bubbleOk;
            u8 framesAfterActionable[kHeatmapMaxFighters];
            bool boundsOverwrite[kHeatmapMaxFighters];
            bool playerWanted[kHeatmapMaxFighters];
        };

        inline HitboxBounds* netBounds(HeatmapNet& net)
        {
#if TM_TEST_TELEMETRY
            return net.debug.bounds;
#else
            return net.bounds;
#endif
        }

        HeatmapNet* s_net = NULL;

        bool whoMatches(u8 who, bool cpu)
        {
            return (who & (cpu ? display::kWhoCpu : display::kWhoHuman)) != 0;
        }

        void sampleAttackModule(const soModuleEnumeration* m, u8 playerSlot, u8 frameOffset, bool updateBounds,
                                float originX, float originY)
        {
            CollPartCursor cur;
            if (m == NULL || !collOpenModule(m->m_collisionAttackModule, kCollModAttack, cur))
            {
                return;
            }
            int id = 0;
            while (const void* part = collNextActivePart(cur, id))
            {
                const void* shape = collShapeOf(cur.coll, cur.groups, id, game::wordAt(part, kPartGroup));
                if (!game::isRamWord(shape, kCollShapeBefore + 8) || game::byteAt(shape, kCollShapeActive) != 1)
                {
                    continue;
                }
                float r = collFloatAt(shape, kCollShapeRadius);
                if (!(r > 0.0f && r < 500.0f))
                {
                    continue;
                }

                HeatmapEntry e;
                e.pos1[0] = collFloatAt(shape, 0);
                e.pos1[1] = collFloatAt(shape, 4);
                e.pos1[2] = collFloatAt(shape, 8);
                e.pos2[0] = collFloatAt(shape, kCollShapeBefore);
                e.pos2[1] = collFloatAt(shape, kCollShapeBefore + 4);
                e.pos2[2] = collFloatAt(shape, kCollShapeBefore + 8);
                if (!math::vec3InCoordRange(e.pos1) || !math::vec3InCoordRange(e.pos2))
                {
                    continue;
                }
                e.radius = r;
                e.playerSlot = playerSlot;
                e.frameOffset = frameOffset;
                e.life = kHeatmapDefaultLife;
                e.active = 1;

                float effectiveR = r;
                if (collShapeIsCapsule(shape) && game::isRamWord(shape, kCollCapsuleScale))
                {
                    memcpy(e.scaleMatrix, reinterpret_cast<const void*>(reinterpret_cast<u32>(shape) + kCollCapsuleMatrix),
                           sizeof(e.scaleMatrix));
                    float sc = collFloatAt(shape, kCollCapsuleScale);
                    if (sc > 0.0f && sc < 10.0f)
                    {
                        effectiveR = r * sc;
                    }
                }
                else
                {
                    collIdentityMatrix34(e.scaleMatrix);
                }

                HeatmapNet* const net = s_net;
                if (net != NULL)
                {
                    net->ring.push(e);
                    if (updateBounds && playerSlot < kHeatmapMaxFighters)
                    {
                        HitboxBounds* b = netBounds(*net);
                        if (net->boundsOverwrite[playerSlot])
                        {
                            boundsReset(b[playerSlot]);
                            net->boundsOverwrite[playerSlot] = false;
                        }
                        boundsAccumulateCapsule(b[playerSlot], originX, originY, e.pos1, e.pos2,
                                                effectiveR);
                    }
                }
            }
        }

        struct CategoryWalkCtx {
            u8 heatmapWho;
            const CollFighterSlot* slots;
        };

        void visitCategoryTask(const soModuleEnumeration* m, int slot, void* user)
        {
            const CategoryWalkCtx* ctx = static_cast<const CategoryWalkCtx*>(user);
            u8 pslot = kUnownedSlot;
            u8 foff = 0;
            bool upd = false;
            float ox = 0.0f;
            float oy = 0.0f;
            if (slot >= 0)
            {
                if (!ctx->slots[slot].wanted || s_net == NULL)
                {
                    return;
                }
                pslot = static_cast<u8>(slot);
                foff = s_net->framesAfterActionable[slot];
                upd = true;
                ox = ctx->slots[slot].originX;
                oy = ctx->slots[slot].originY;
            }
            else if (ctx->heatmapWho != display::kWhoBoth)
            {
                return;
            }
            sampleAttackModule(m, pslot, foff, upd, ox, oy);
        }

        void sampleCategoryTasks(gfTask::Category category, soKind expectedKind, u8 heatmapWho,
                                 const CollFighterSlot slots[kHeatmapMaxFighters])
        {
            CategoryWalkCtx ctx = {heatmapWho, slots};
            collWalkCategoryTasks(category, expectedKind, false, true, slots, kHeatmapMaxFighters,
                                  visitCategoryTask, &ctx);
        }
    }

    void heatmapReset()
    {
        HeatmapNet* const net = s_net;
        if (net == NULL)
        {
            return;
        }
        net->ring.clear();
        HitboxBounds* b = netBounds(*net);
        for (int p = 0; p < kHeatmapMaxFighters; p++)
        {
            net->framesAfterActionable[p] = 0;
            net->boundsOverwrite[p] = true;
            net->playerWanted[p] = false;
            boundsReset(b[p]);
        }
#if TM_TEST_TELEMETRY
        net->debug.ringCount = 0;
        net->debug.drawCalls = 0;
        net->debug.boundsDrawn = 0;
        net->debug.resets++;
#endif
    }

    void heatmapAttach()
    {
        freeNetPtr(s_net);
        HeatmapNet* const net = allocNetArray<HeatmapNet>(1);
        s_net = net;
        if (net == NULL)
        {
            return;
        }
        bool shapeOk = collShapeSupported();
        bool bubbleOk = collBubbleSupported();
        net->shapeOk = shapeOk;
        net->bubbleOk = bubbleOk;
#if TM_TEST_TELEMETRY
        memset(&net->debug, 0, sizeof(net->debug));
        net->debug.magic = kDebugMagic;
        net->debug.shapeOk = shapeOk ? 1u : 0u;
        net->debug.bubbleOk = bubbleOk ? 1u : 0u;
#endif
        heatmapReset();
#if TM_TEST_TELEMETRY
        net->debug.resets = 0;
        TM_LOG("heatmap: debug block at %08x; shape %s, bubble %s\n", &net->debug, shapeOk ? "ok" : "off",
               bubbleOk ? "ok" : "off");
#endif
    }

    void heatmapDetach()
    {
        heatmapReset();
        freeNetPtr(s_net);
    }

    void heatmapTick()
    {
        HeatmapNet* const net = s_net;
        if (net == NULL)
        {
            return;
        }
        const main::DisplaySettings& d = main::settings().display;
        if (d.heatmap == display::kWhoNone)
        {
            bool anyBounds = false;
            const HitboxBounds* b = netBounds(*net);
            for (int p = 0; p < kHeatmapMaxFighters; p++)
            {
                anyBounds = anyBounds || b[p].valid != 0;
            }
            if (net->ring.count > 0 || anyBounds)
            {
                heatmapReset();
            }
            return;
        }

        if (net->ring.count > 0)
        {
            net->ring.tickAge();
        }

        CollFighterSlot slots[kHeatmapMaxFighters];
        memset(slots, 0, sizeof(slots));
        for (int p = 0; p < kHeatmapMaxFighters; p++)
        {
            net->playerWanted[p] = false;
        }

        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        bool cpuStandby = drillPracticeCpuInStandby();
        for (int i = 0; i < n; i++)
        {
            int p = refs[i].playerNo;
            if (p < 0 || p >= kHeatmapMaxFighters)
            {
                continue;
            }
            CollFighterSlot& info = slots[p];
            bool isCpu = display::cpuPlayer(refs[i]);
            bool wanted = !(cpuStandby && isCpu) && whoMatches(d.heatmap, isCpu);
            collFillFighterSlot(info, refs[i], wanted);
            net->playerWanted[p] = info.wanted;

            const soModuleEnumeration* m = game::fighterModules(refs[i].fighter);
            if (m != NULL)
            {
                int status = game::fighterStatus(m);
                float animFrame = game::isRam(m->m_motionModule) ? m->m_motionModule->getFrame() : 0.0f;
                net->framesAfterActionable[p] =
                    stepActionableGroundFrames(net->framesAfterActionable[p], status, animFrame);
                if (isHeatmapResetStatus(status, animFrame))
                {
                    net->boundsOverwrite[p] = true;
                }
                if (game::isRam(m->m_postureModule))
                {
                    info.originX = collFloatAt(m->m_postureModule, kPosturePos);
                    info.originY = collFloatAt(m->m_postureModule, kPosturePos + 4);
                }
                if (info.wanted && net->shapeOk)
                {
                    sampleAttackModule(m, static_cast<u8>(p), net->framesAfterActionable[p], true, info.originX,
                                       info.originY);
                }
            }
            if (refs[i].partner != NULL && refs[i].partner != refs[i].fighter && info.wanted && net->shapeOk)
            {
                const soModuleEnumeration* pm = game::fighterModules(refs[i].partner);
                if (pm != NULL)
                {
                    sampleAttackModule(pm, static_cast<u8>(p), net->framesAfterActionable[p], true, info.originX,
                                       info.originY);
                }
            }
        }

        if (net->shapeOk)
        {
            sampleCategoryTasks(gfTask::Category_Weapon, StageObject_Weapon, d.heatmap, slots);
            sampleCategoryTasks(gfTask::Category_Item, StageObject_Item, d.heatmap, slots);
        }

#if TM_TEST_TELEMETRY
        net->debug.ringCount = net->ring.count;
        net->debug.totalSampled = net->ring.totalPushed;
#endif
    }

    void heatmapDraw(const game::MatchState& match)
    {
        HeatmapNet* const net = s_net;
        if (net == NULL)
        {
            return;
        }
#if TM_TEST_TELEMETRY
        net->debug.drawCalls = 0;
        net->debug.boundsDrawn = 0;
#endif
        const main::DisplaySettings& d = main::settings().display;
        if (!match.running || match.paused || d.heatmap == display::kWhoNone)
        {
            return;
        }
        gfCameraManager* camMgr = gfCameraManager::getManager();
        if (!game::isRam(camMgr))
        {
            return;
        }
        float viewMtx[3][4];
        memcpy(viewMtx, &camMgr->m_cameras[0], sizeof(viewMtx));

        // Fixed calibrated opacity & color step (60% / 5f).
        u8 alpha = opacityPercentToAlpha(60);
        u8 step = clampColorFrames(5);
        const u8 cbMode = ui::activeColorblindMode();

        if (net->bubbleOk && net->ring.count > 0)
        {
            int idx = static_cast<int>(net->ring.head);
            u16 drawn = 0;
            u16 total = net->ring.count;
            int lastOffset = -1;
            u32 c1 = 0;
            u32 c2 = 0;
            for (int k = 0; k < kHeatmapRing && drawn < total; k++)
            {
                const HeatmapEntry& e = net->ring.entries[idx];
                if (++idx >= kHeatmapRing)
                {
                    idx = 0;
                }
                if (e.active == 0)
                {
                    continue;
                }
                if (static_cast<int>(e.frameOffset) != lastOffset)
                {
                    lastOffset = static_cast<int>(e.frameOffset);
                    c1 = heatmapColor(e.frameOffset, step, alpha, cbMode);
                    c2 = heatmapShadeColor(c1);
                }
                collDrawBubble(static_cast<double>(e.radius), e.scaleMatrix, e.pos1, e.pos2, c1, c2, viewMtx);
                drawn++;
#if TM_TEST_TELEMETRY
                net->debug.drawCalls++;
#endif
            }
            // kBubble alters GX TEV/blend/matrix state; restore main camera GX
            // and invalidate our 2D/line GX cache for any subsequent draws.
            endWorld3dPass(camMgr, true);
        }

        if (d.heatmapBounds != 0)
        {
            const HitboxBounds* bounds = netBounds(*net);
            const u32 boundsCol = heatmapBoundsColor(cbMode);
            for (int p = 0; p < kHeatmapMaxFighters; p++)
            {
                const HitboxBounds& b = bounds[p];
                if (!b.valid || !net->playerWanted[p])
                {
                    continue;
                }
                emitLineRect3d(b.worldXMin, b.worldYMin, b.worldXMax, b.worldYMax, boundsCol, kBoundsLineWidth);
#if TM_TEST_TELEMETRY
                net->debug.boundsDrawn++;
#endif
            }
        }
    }

    const HitboxBounds* heatmapBounds(int playerNo)
    {
        if (s_net == NULL || playerNo < 0 || playerNo >= kHeatmapMaxFighters)
        {
            return NULL;
        }
        return &netBounds(*s_net)[playerNo];
    }
}
}
