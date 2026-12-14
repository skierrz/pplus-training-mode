#include "extra/fighter_tech_overlay.h"

#include <GX/GXGeometry.h>
#include <GX/GXTypes.h>
#include <ft/fighter.h>
#include <gf/gf_camera.h>
#include <gf/gf_task.h>
#include <gf/gf_task_scheduler.h>
#include <gm/gm_global.h>
#include <it/item.h>
#include <mt/mt_vector.h>
#include <so/damage/so_damage_module_impl.h>
#include <so/ground/so_ground_module_impl.h>
#include <so/posture/so_posture_module_impl.h>
#include <so/so_module_accesser.h>
#include <so/stageobject.h>
#include <so/work/so_work_manage_module_impl.h>
#include <string.h>
#include <wn/weapon.h>

#include "extra/drill_frame_snapshot.h"
#include "extra/extra2_bridge.h"
#include "extra/fighter_mechanics_logic.h"
#include "extra/fighter_tech_overlay_core.h"
#include "extra/hud_draw.h"
#include "extra/net_alloc.h"
#include "extra/olimar_pikmin_logic.h"
#include "extra/pplus_collision.h"
#include "extra/stage_geom.h"
#include "main/game/fighters.h"
#include "main/game/match.h"
#include "main/gfx/draw.h"
#include "main/lab.h"
#include "main/settings.h"
#include "main/ui/hud_layout.h"
#include "main/ui/state_colors.h"
#include "main/ui/style.h"
#include "shared/game/code_probe.h"
#include "shared/game/mem.h"
#include "shared/log.h"
#include "shared/telemetry.h"

namespace tm {
namespace extra {
    namespace {
#if TM_TEST_TELEMETRY
        enum {
            kWolfDebugMagic = 0x544D5746u, // "TMWF" (compat with fighter_mechanics_tests.py)
            kWolfDebugVersion = 1u
        };

        struct WolfFlashDebugBlock {
            u32 magic;
            u32 version;
            u32 frame;
            u8 mode;
            u8 activeWolves;
            u8 lastAngle;
            u8 lastPhase;
            u32 drawCalls;
            u32 flashesCompleted;
            u32 sweetHits;
            float lastStartX;
            float lastStartY;
            float lastEndX;
            float lastEndY;
            float lastDx;
            float lastDy;
        };
#endif

        enum {
            kCatListsOff = 0x58,
            kTaskNextOff = 0x10,
            kMaxTaskWalk = 64,
            kLinkBombItem = 0x55,
            kTLinkBombItem = 0x5B,
            kItemFuseCounterVar = 0x1000000B
        };

        struct TechOverlayNet {
            FighterTechOverlaySlot slots[game::kMaxFighters];
            FighterTechOverlayFrame frames[game::kMaxFighters];
            float prevDamage[game::kMaxTracked];
            u8 prevDamageValid[game::kMaxTracked];
            float stableTopY[game::kMaxFighters];
            u8 stableTopValid[game::kMaxFighters];
            u8 any2d;
            u8 any3d;
            u8 pad[2];
#if TM_TEST_TELEMETRY
            WolfFlashDebugBlock wolfDebug;
#endif
        };

        TechOverlayNet* s_net = NULL;
        s32 s_prevFrame = -1;

        void resetAll()
        {
            if (s_net == NULL) return;
            for (int i = 0; i < game::kMaxFighters; i++)
            {
                fighterTechOverlayResetSlot(s_net->slots[i]);
            }
            memset(&s_net->frames[0], 0, offsetof(TechOverlayNet, pad) - offsetof(TechOverlayNet, frames));
        }

        bool has3dOverlay(const FighterTechOverlayFrame& fr)
        {
            return fr.hasWolf || fr.ray.active || fr.reach.kind != kFtoReachNone || fr.reach.hasLink != 0u
                   || fr.ring.active || fr.pulse.active;
        }

        bool isOverlayEnabled()
        {
            const main::Settings& s = main::settings();
            return s.inputViewerOpts.fighterTechOverlay != 0u
                   || s.stageOptions.wolfFlashGuide != main::kWolfFlashOff;
        }

        bool cpuInStandby()
        {
#if defined(__MWERKS__) && defined(TM_MODULE_EXTRA) && !defined(TM_MODULE_EXTRA2)
            return extra2CpuInStandby();
#else
            return false;
#endif
        }

        bool isSopoPlayer(int playerNo)
        {
            if (playerNo < 0 || playerNo >= game::kMaxFighters || !game::isRam(g_GameGlobal)
                || !game::isRam(g_GameGlobal->m_modeMelee))
            {
                return false;
            }
            u8 ck = g_GameGlobal->m_modeMelee->m_playersInitData[playerNo].m_characterKind;
            return ck == 0x11 || ck == 0x12;
        }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
        bool hasFighterArmor(const soModuleEnumeration* m)
        {
            if (m == NULL || !game::isRam(m->m_damageModule) || m->m_damageModule->isNull()) return false;
            soDamageModule* dm = m->m_damageModule;
            if (dm->isNoReactionModePerfect()) return true;
            const soDamageModuleImpl* impl = static_cast<const soDamageModuleImpl*>(dm);
            const u8* nr = reinterpret_cast<const u8*>(&impl->m_noReactionModule);
            if (!game::isRamSpan(reinterpret_cast<u32>(nr), static_cast<u32>(sizeof(soDamageNoReactionModule)))
                || nr[0x1C] != 0)
            {
                return false;
            }
            // Check primary super-armor flag (+0x00) and active move-armor mode (+0x04) only;
            // +0x10 is persistent secondary channel (m_modeStatus2nd) active even while idle/hitstun.
            return game::wordAt(nr, 0x00) != 0u || game::wordAt(nr, 0x04) != 0u;
        }

        bool findClosestOpp(const ExtraFrameSnapshot& snap, int selfPlayerNo, float sx, float sy,
                            float& outX, float& outY)
        {
            bool found = false;
            float bestD2 = 1.0e12f;
            const bool standby = cpuInStandby();
            for (int i = 0; i < game::kMaxTracked; i++)
            {
                const ExtraSlotSnap& o = snap.slots[i];
                if (!o.valid || !o.hasBody || o.outOfPlay != 0 || o.tracked->partner
                    || (standby && o.tracked->cpu) || o.tracked->playerNo == selfPlayerNo)
                {
                    continue;
                }
                float dx = o.body.x - sx, dy = o.body.y - sy;
                float d2 = dx * dx + dy * dy;
                if (d2 < bestD2)
                {
                    bestD2 = d2;
                    outX = o.body.x;
                    outY = o.body.y;
                    found = true;
                }
            }
            return found;
        }

#ifdef __MWERKS__
        typedef s32 (*ListSizeFn)(const void*);
        typedef void** (*ListAtFn)(void*, s32);
        typedef int (*ArtGetIdFn)(void*);
        typedef bool (*ArtIsActiveFn)(void*);

        s32 listOpen(void* arr, ListAtFn& outAt)
        {
            if (!game::isRam(arr)) return 0;
            u32* vt = *reinterpret_cast<u32**>(arr);
            if (!game::isRamWord(vt, 0x14)) return 0;
            ListSizeFn szFn = reinterpret_cast<ListSizeFn>(vt[0x14 / 4]);
            outAt = reinterpret_cast<ListAtFn>(vt[0x0C / 4]);
            if (!game::isRam(reinterpret_cast<const void*>(szFn))
                || !game::isRam(reinterpret_cast<const void*>(outAt)))
            {
                return 0;
            }
            return szFn(arr);
        }

        u8 readOlimarLineup(Fighter* fighter, const soModuleEnumeration* m, u8 outColor[4], u8 outMat[4])
        {
            if (!game::isRam(fighter) || !game::isRam(m) || !game::isRam(m->m_glowModule)) return 0u;
            u8* mgr = reinterpret_cast<u8*>(fighter) + kOliMgrOffset;
            if (reinterpret_cast<u8*>(m->m_glowModule) + kOliMgrFromGlowOffset != mgr || !game::isRam(mgr)) return 0u;
            u32 arrVptr = game::code_probe::relSectionAddr(addrs::rel::kModSoraMelee, 5u, addrs::rel::kSoraMeleeData,
                                                           kOliArrayListVptr);
            if (*reinterpret_cast<const u32*>(mgr) != arrVptr
                || *reinterpret_cast<const u32*>(mgr + kOliMgrList1Offset) != arrVptr
                || *reinterpret_cast<const u32*>(mgr + kOliMgrList2Offset) != arrVptr)
            {
                return 0u;
            }
            ListAtFn atFn = NULL;
            s32 n = listOpen(mgr, atFn);
            if (n > 4) n = 4;
            u8 out = 0u;
            for (s32 i = 0; i < n; i++)
            {
                void** slot = atFn(mgr, i);
                if (!game::isRam(slot) || !game::isRam(*slot)) continue;
                StageObject* obj = reinterpret_cast<StageObject*>(*slot);
                if (!game::isRam(obj) || !game::isRam(obj->m_moduleAccesser)) continue;
                const soModuleEnumeration* am = obj->m_moduleAccesser->m_enumerationStart;
                if (!game::isRam(am) || !game::isRam(am->m_workManageModule)) continue;
                s32 col = am->m_workManageModule->getInt(kOliVarPikminColor);
                s32 mat = am->m_workManageModule->getInt(kVarPikminMaturity);
                if (static_cast<u32>(col) < kOliColorCount)
                {
                    outColor[out] = static_cast<u8>(col);
                    outMat[out] = (mat >= 0 && mat <= 2) ? static_cast<u8>(mat) : 0u;
                    out++;
                }
            }
            return out;
        }

        u8 readFighterArticlePositions(const soModuleEnumeration* m, int wantArtId, bool skipC4Dying,
                                       float* outX, float* outY, u8 maxOut)
        {
            if (m == NULL || !game::isRamWord(m->m_generateArticleManageModule, 0x2C))
            {
                return 0u;
            }
            void* arr = reinterpret_cast<void*>(game::wordAt(m->m_generateArticleManageModule, 0x2C));
            ListAtFn atFn = NULL;
            s32 count = listOpen(arr, atFn);
            if (count <= 0 || count > 16) return 0u;
            u8 found = 0u;
            for (s32 i = 0; i < count && found < maxOut; i++)
            {
                void** slot = atFn(arr, i);
                if (!game::isRam(slot) || !game::isRam(*slot)) continue;
                void* art = *slot;
                u32* artVt = *reinterpret_cast<u32**>(art);
                if (!game::isRamWord(artVt, 0x58)) continue;
                ArtGetIdFn idFn = reinterpret_cast<ArtGetIdFn>(artVt[0x20 / 4]);
                ArtIsActiveFn actFn = reinterpret_cast<ArtIsActiveFn>(artVt[0x58 / 4]);
                if (!game::isRam(reinterpret_cast<const void*>(idFn))
                    || !game::isRam(reinterpret_cast<const void*>(actFn))
                    || idFn(art) != wantArtId || !actFn(art))
                {
                    continue;
                }
                s32 topOff = static_cast<s32>(artVt[1]);
                if (topOff > 0 || topOff < -0x200) continue;
                StageObject* obj = reinterpret_cast<StageObject*>(reinterpret_cast<u8*>(art) + topOff);
                if (!game::isRam(obj) || !game::isRam(obj->m_moduleAccesser)) continue;
                const soModuleEnumeration* am = obj->m_moduleAccesser->m_enumerationStart;
                if (!game::isRam(am) || !game::isRam(am->m_postureModule)) continue;
                if (skipC4Dying && game::isRam(am->m_statusModule))
                {
                    int c4St = game::fighterStatus(am);
                    if (c4St == 6 || c4St == 7) continue;
                }
                Vec3f pos = am->m_postureModule->getPos();
                if (math::isFinitef(pos.m_x) && math::isFinitef(pos.m_y))
                {
                    outX[found] = pos.m_x;
                    outY[found] = pos.m_y;
                    found++;
                }
            }
            return found;
        }

        bool readOwnedBomb(int ownerTaskId, int wantItemKind, float& outX, float& outY, float& outFuse)
        {
            const void* sched = g_taskScheduler;
            if (!game::isRam(sched) || ownerTaskId < 0) return false;
            const void* task = reinterpret_cast<const void*>(
                game::wordAt(sched, kCatListsOff + 4u * static_cast<u32>(gfTask::Category_Item)));
            for (int n = 0; n < kMaxTaskWalk && game::isRamWord(task, kTaskNextOff); n++)
            {
                StageObject* obj = NULL;
                const soModuleEnumeration* m = collVerifiedTaskModules(task, StageObject_Item, true, obj);
                if (m != NULL && obj != NULL && game::isRam(m->m_postureModule))
                {
                    BaseItem* it = static_cast<BaseItem*>(obj);
                    if (static_cast<int>(it->m_kind) == wantItemKind
                        && (it->m_createOwnerTaskId == ownerTaskId || it->getTeamOwnerTaskId() == ownerTaskId))
                    {
                        int st = game::isRam(m->m_statusModule) ? game::fighterStatus(m) : -1;
                        if (st != 7)
                        {
                            Vec3f pos = m->m_postureModule->getPos();
                            s32 ctr = m->m_workManageModule->getInt(kItemFuseCounterVar);
                            if (ctr > 0 && ctr <= 360 && math::isFinitef(pos.m_x) && math::isFinitef(pos.m_y))
                            {
                                outX = pos.m_x;
                                outY = pos.m_y;
                                outFuse = static_cast<float>(ctr);
                                return true;
                            }
                        }
                    }
                }
                task = reinterpret_cast<const void*>(game::wordAt(task, kTaskNextOff));
            }
            return false;
        }
#endif

        void readFighterWorkVars(int ft, s16 st, soWorkManageModule* w, FighterTechOverlayInput& in)
        {
            if (w == NULL) return;
            if (ft == kFtEvalWolf)
            {
                if (st == kWolfFlashStatus)
                {
                    in.workInt0 = w->getInt(kWolfRaIntPhase);
                    if (in.workInt0 == 1)
                    {
                        in.workFloat0 = w->getFloat(kWolfRaFloatMulX);
                        in.workFloat1 = w->getFloat(kWolfRaFloatMulY);
                    }
                    in.workBit0 = w->isFlag(kWolfRaBitSweetHit) ? 1u : 0u;
                }
                return;
            }
            // mode: 0=LA-Int, 1=RA-Int, 2=LA-Flt, 3=LA-Bit->b0, 4=RA-Bit->b0, 5=LA-Bit->b1, 6=RA-Bit->b1
            struct WorkSpec { u8 ft, mode, idx; };
            static const WorkSpec kWork[16] = {
                {kFtEvalPeach,      1u,   2u}, {kFtEvalMewtwo,    1u,   2u},
                {kFtEvalMetaKnight, 0u,  96u}, {kFtEvalPit,       2u,  53u},
                {kFtEvalSnake,      2u,  52u}, {kFtEvalRob,       0u,  75u},
                {kFtEvalCharizard,  0u,   1u}, {kFtEvalIvysaur,   0u,  62u},
                {kFtEvalFalcon,     0u,  67u}, {kFtEvalLuigi,     3u, 113u},
                {kFtEvalLuigi,      5u,  61u}, {kFtEvalGanondorf, 0u,  98u},
                {kFtEvalLucario,    2u,  27u}, {kFtEvalMario,     3u, 117u},
                {kFtEvalPikachu,    4u,  28u}, {kFtEvalIke,       6u,  34u}
            };
            static const u32 kBase[7] = {
                0x10000000u, 0x20000000u, 0x11000000u, 0x12000000u, 0x22000000u, 0x12000000u, 0x22000000u
            };
            for (int k = 0; k < 16; k++)
            {
                if (ft != static_cast<int>(kWork[k].ft)) continue;
                u8 md = kWork[k].mode;
                u32 id = kBase[md] | static_cast<u32>(kWork[k].idx);
                if (md <= 1u) in.workInt0 = w->getInt(id);
                else if (md == 2u) in.workFloat0 = w->getFloat(id);
                else
                {
                    u8 b = w->isFlag(id) ? 1u : 0u;
                    if (md <= 4u) in.workBit0 = b;
                    else in.workBit1 = b;
                }
            }
        }

        gfx::Rgba resolveCol(u8 colKind, u8 cbMode, u8 alpha)
        {
            gfx::Rgba base = 0x38E8FFFFu;
            if (colKind == kFtoColBeam)
            {
                base = (cbMode == main::kColorblindOff) ? 0x38E8FFFFu : ui::stateColor(ui::kStateColorGalint, cbMode);
            }
            else if (colKind <= kFtoColBad)
            {
                base = ui::gradeColor(static_cast<u8>(colKind - 1u), cbMode);
            }
            else if (colKind == kFtoColGrab)
            {
                base = ui::stateColor(ui::kStateColorGrab, cbMode);
            }
            else
            {
                base = ui::stateColor(ui::kStateColorStun, cbMode);
            }
            return (base & 0xFFFFFF00u) | static_cast<u32>(alpha);
        }

        float snapF(float v)
        {
            return i2f(f2i(v + 0.5f));
        }

        void unitPoint24(int idx, float& ux, float& uy)
        {
            static const float kSin30[30] = {
                 0.0f,       0.2588190f,  0.5f,       0.7071068f,  0.8660254f,  0.9659258f,
                 1.0f,       0.9659258f,  0.8660254f,  0.7071068f,  0.5f,       0.2588190f,
                 0.0f,      -0.2588190f, -0.5f,      -0.7071068f, -0.8660254f, -0.9659258f,
                -1.0f,      -0.9659258f, -0.8660254f, -0.7071068f, -0.5f,      -0.2588190f,
                 0.0f,       0.2588190f,  0.5f,       0.7071068f,  0.8660254f,  0.9659258f
            };
            int k = idx % 24;
            if (k < 0) k += 24;
            ux = kSin30[k + 6];
            uy = kSin30[k];
        }

        void drawSeg3d(float x0, float y0, float x1, float y1, gfx::Rgba col, u8 width)
        {
            gfx::lineBegin(GX_LINES, 2, width);
            emitLine3d(x0, y0, x1, y1, col);
            GXEnd();
        }

        // Smooth 24-segment GX_TRIANGLESTRIP world-space annulus / arc ribbon (zero corner V-notches).
        void drawArcAnnulus3d(float cx, float cy, float r, float halfThick, float lrSign,
                              float startDeg, float spanDeg, gfx::Rgba col)
        {
            if (r <= 0.1f) return;
            float inR = r - halfThick;
            if (inR < 0.05f) inR = 0.05f;
            float outR = r + halfThick;
            const bool full = (spanDeg >= 359.0f);
            const int segs = full ? 24 : 12;
#ifdef __MWERKS__
            gfx::prepare();
            GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT1, static_cast<u16>((segs + 1) * 2));
            for (int i = 0; i <= segs; i++)
            {
                float ux, uy;
                if (full)
                {
                    unitPoint24(i, ux, uy);
                }
                else
                {
                    float deg = startDeg + (spanDeg * i2f(i)) * (1.0f / 12.0f);
                    while (deg < 0.0f) deg += 360.0f;
                    float fi = deg * (24.0f / 360.0f);
                    int i0 = f2i(fi);
                    float t = fi - i2f(i0);
                    float ux0, uy0, ux1, uy1;
                    unitPoint24(i0, ux0, uy0);
                    unitPoint24(i0 + 1, ux1, uy1);
                    ux = ux0 + (ux1 - ux0) * t;
                    uy = uy0 + (uy1 - uy0) * t;
                    float inv = 1.0f / wolfSqrtf(ux * ux + uy * uy);
                    ux *= inv * lrSign;
                    uy *= inv;
                }
                gfx::vertex(cx + ux * outR, cy + uy * outR, col);
                gfx::vertex(cx + ux * inR, cy + uy * inR, col);
            }
            GXEnd();
#else
            (void)cx; (void)cy; (void)inR; (void)outR; (void)lrSign; (void)startDeg; (void)col;
#endif
        }

        void drawRing3d(float cx, float cy, float r, gfx::Rgba col, float halfThick)
        {
            drawArcAnnulus3d(cx, cy, r, halfThick, 1.0f, 0.0f, 360.0f, col);
        }

        void drawCross3d(float cx, float cy, float arm, gfx::Rgba col, u8 width)
        {
            gfx::lineBegin(GX_LINES, 4, width);
            emitLine3d(cx - arm, cy, cx + arm, cy, col);
            emitLine3d(cx, cy - arm, cx, cy + arm, col);
            GXEnd();
        }

        void drawRayPrimitive3d(const TechRayGuide& ray, u8 cbMode)
        {
            gfx::Rgba col = resolveCol(ray.colKind, cbMode, 224u);
            if (ray.arcCount >= 2u)
            {
                u8 n = ray.arcCount <= 9u ? ray.arcCount : 9u;
                gfx::lineBegin(GX_LINES, static_cast<u16>((n - 1u) * 2u), 15);
                for (u8 i = 0u; i + 1u < n; i++)
                {
                    emitLine3d(ray.arcX[i], ray.arcY[i], ray.arcX[i + 1u], ray.arcY[i + 1u], col);
                }
                GXEnd();
            }
            else
            {
                float dx = ray.ex - ray.ox, dy = ray.ey - ray.oy;
                float lenSq = dx * dx + dy * dy;
                float px = 0.0f, py = 1.0f;
                if (lenSq > 0.0001f)
                {
                    float inv = 1.0f / wolfSqrtf(lenSq);
                    px = -dy * inv;
                    py = dx * inv;
                }
                u8 ticks = ray.tickCount <= 4u ? ray.tickCount : 4u;
                gfx::lineBegin(GX_LINES, static_cast<u16>(2u + ticks * 2u), 15);
                emitLine3d(ray.ox, ray.oy, ray.ex, ray.ey, col);
                for (u8 i = 0u; i < ticks; i++)
                {
                    float tx = ray.ox + dx * ray.tickFrac[i];
                    float ty = ray.oy + dy * ray.tickFrac[i];
                    emitLine3d(tx - px * 2.1f, ty - py * 2.1f, tx + px * 2.1f, ty + py * 2.1f, col);
                }
                GXEnd();
            }
            if (ray.endR > 0.5f) drawRing3d(ray.ex, ray.ey, ray.endR, col, 0.24f);
            if (ray.hasLip != 0u)
            {
                drawSeg3d(ray.lipX0, ray.lipY + 0.4f, ray.lipX1, ray.lipY + 0.4f, resolveCol(kFtoColGood, cbMode, 236u), 18);
            }
        }

        void drawWolfOverlay3d(const WolfFlashSlot& slot, const FighterTechOverlayFrame& fr,
                               float x, float y, float lrSign, float stickY, u8 cbMode)
        {
            if (slot.ghost.active)
            {
                const WolfFlashGhost& g = slot.ghost;
                float a = g.framesLeft < kWolfGhostFadeFrames
                              ? i2f(g.framesLeft) * (1.0f / static_cast<float>(kWolfGhostFadeFrames))
                              : 1.0f;
                u8 ra = static_cast<u8>(f2i(240.0f * a));
                gfx::Rgba rCol = resolveCol(g.hitConnected ? kFtoColGood : kFtoColOkay, cbMode, ra);
                drawSeg3d(g.startX, g.startY, g.sweetX, g.sweetY,
                          resolveCol(g.hitConnected ? kFtoColGood : kFtoColBeam, cbMode, static_cast<u8>(f2i(144.0f * a))), 12);
                drawRing3d(g.sweetX, g.sweetY, g.sweetR, rCol, 0.28f);
                drawCross3d(g.sweetX, g.sweetY, 1.8f, rCol, 12);
                if (!g.hitConnected && g.hasOppDelta)
                {
                    gfx::Rgba dCol = resolveCol(kFtoColBad, cbMode, ra);
                    drawSeg3d(g.sweetX, g.sweetY, g.oppX, g.oppY, dCol, 12);
                    drawCross3d(g.oppX, g.oppY, 1.5f, dCol, 10);
                }
            }
            if (!fr.wolfShowActive && !fr.wolfShowAim) return;
            float ox = (fr.wolfShowActive && slot.dashStarted) ? slot.dashStartX : x;
            float oy = (fr.wolfShowActive && slot.dashStarted) ? slot.dashStartY : y;
            u8 ang = (fr.wolfShowActive && slot.dashStarted) ? slot.angle : wolfFlashSelectAngle(stickY);
            WolfFlashRay ray;
            computeWolfFlashRay(ox, oy, lrSign, ang, ray);
            bool overlap = fr.hasOpp && wolfFlashOverlapsTarget(ray, fr.oppX, fr.oppY);
            TechRayGuide tr;
            memset(&tr, 0, sizeof(tr));
            tr.active = true;
            tr.colKind = kFtoColBeam;
            tr.ox = ray.originX;
            tr.oy = ray.originY;
            tr.ex = ray.sweetX;
            tr.ey = ray.sweetY;
            tr.tickCount = 2u;
            tr.tickFrac[0] = kWolfShortenFrac1;
            tr.tickFrac[1] = kWolfShortenFrac2;
            drawRayPrimitive3d(tr, cbMode);
            gfx::Rgba rCol = resolveCol(overlap ? kFtoColGood : kFtoColOkay, cbMode, fr.wolfShowActive ? 240u : 168u);
            drawRing3d(ray.sweetX, ray.sweetY, ray.sweetR, rCol, fr.wolfShowActive ? 0.30f : 0.22f);
            drawCross3d(ray.sweetX, ray.sweetY, 1.5f, rCol, 10);
        }

        void drawReachPrimitive3d(const TechReachGuide& r, u8 cbMode)
        {
            if (r.kind == kFtoReachArc)
            {
                drawArcAnnulus3d(r.cx, r.cy, r.r1, 0.26f, r.lrSign, r.angStartDeg, r.angSpanDeg,
                                 resolveCol(r.colKind, cbMode, 224u));
                if (r.r2 > r.r1 + 1.0f)
                {
                    drawArcAnnulus3d(r.cx, r.cy, r.r2, 0.22f, r.lrSign, r.angStartDeg, r.angSpanDeg,
                                     resolveCol(r.colKind2, cbMode, 204u));
                }
            }
            else if (r.kind == kFtoReachFloorTicks)
            {
                gfx::Rgba col = resolveCol(r.colKind, cbMode, 224u);
                gfx::Rgba railCol = resolveCol(r.colKind, cbMode, 184u);
                u16 verts = r.hasPartnerTick != 0u ? 10u : 8u;
                gfx::lineBegin(GX_LINES, verts, 14);
                emitLine3d(r.r1, r.cy, r.r1, r.cy + 4.5f, col);
                emitLine3d(r.r2, r.cy, r.r2, r.cy + 4.5f, col);
                emitLine3d(r.cx, r.cy, r.cx, r.cy + 3.0f, 0xF4F4F4E0u);
                emitLine3d(r.r1, r.cy + 0.3f, r.r2, r.cy + 0.3f, railCol);
                if (r.hasPartnerTick != 0u)
                {
                    emitLine3d(r.partnerTickX, r.cy, r.partnerTickX, r.cy + 2.5f, col);
                }
                GXEnd();
            }
            else if (r.kind == kFtoReachBox)
            {
                emitLineRect3d(r.r1, r.angStartDeg, r.r2, r.angSpanDeg, resolveCol(r.colKind, cbMode, 196u), 13);
            }
            if (r.hasLink != 0u)
            {
                gfx::Rgba lcol = resolveCol(r.linkColKind, cbMode, 224u);
                drawSeg3d(r.linkX0, r.linkY0, r.linkX1, r.linkY1, lcol, 16);
                drawCross3d(r.linkX1, r.linkY1, 2.0f, lcol, 12);
            }
        }

        void drawCrownPrimitive2d(const TechCrownBar& c, float cx, float cy, float barW, float barH, float xs,
                                  u8 cbMode)
        {
            static const gfx::Rgba kOliPal[main::kColorblindCount][5] = {
                // Red, Yellow, Blue, White, Purple (all pairs clear CIE76 Lab dE >= 20 in target vision)
                {0xFF3A44FFu, 0xFFE030FFu, 0x389BFFFFu, 0xE6ECF2FFu, 0xB85CFFFFu}, // Off
                {0xE82A74FFu, 0xFFE848FFu, 0x2090FFFFu, 0xF0F6FCFFu, 0x5A3CC8FFu}, // Deuteran
                {0xB84400FFu, 0xFFF258FFu, 0x2098FFFFu, 0xF0F6FCFFu, 0x6246D8FFu}, // Protan
                {0xE81C2CFFu, 0xFF8C3CFFu, 0x1088A4FFu, 0xF4FAFFFFu, 0x52366CFFu}  // Tritan
            };
            const float bx = snapF(xs) >= 1.0f ? snapF(xs) : 1.0f;
            if (c.kind == kFtoCrownDrain)
            {
                float x0 = snapF(cx - barW * 0.5f);
                float y0 = snapF(cy - barH * 0.5f);
                gfx::fillRect(x0 - bx, y0 - 1.0f, barW + 2.0f * bx, barH + 2.0f, 0x080808D8u);
                gfx::fillRect(x0, y0, barW, barH, 0x242424B4u);
                if (c.ratio > 0.0f)
                {
                    float fw = snapF(barW * clampf(c.ratio, 0.0f, 1.0f));
                    if (fw < 2.0f) fw = 2.0f;
                    gfx::fillRect(x0, y0, fw, barH, resolveCol(c.colKind, cbMode, 255u));
                }
                if (c.seamHi > c.seamLo)
                {
                    // Draw target seam ON TOP of drain fill so SWD f41-42 window stays visible during lead-in.
                    float sx = snapF(x0 + barW * clampf(c.seamLo, 0.0f, 1.0f));
                    float sw = snapF(barW * clampf(c.seamHi - c.seamLo, 0.0f, 1.0f));
                    if (sw < 3.0f) sw = 3.0f;
                    gfx::Rgba scol = resolveCol(c.seamColKind, cbMode, 255u);
                    gfx::fillRect(sx - 1.0f, y0 - 3.0f, sw + 2.0f, barH + 6.0f, 0x080808E8u);
                    gfx::fillRect(sx, y0, sw, barH, (scol & 0xFFFFFF00u) | 220u);
                    gfx::fillRect(sx, y0 - 2.0f, sw, 2.0f, 0xFFFFFFFFu);
                    gfx::fillRect(sx, y0 + barH, sw, 2.0f, 0xFFFFFFFFu);
                }
                return;
            }
            if (c.kind == kFtoCrownPips && c.pipTotal > 0u)
            {
                int n = c.pipTotal <= 6u ? static_cast<int>(c.pipTotal) : 6;
                float gap = snapF(2.0f * xs);
                if (gap < 2.0f) gap = 2.0f;
                float cellW = snapF((barW - gap * i2f(n - 1)) / i2f(n));
                if (cellW < 6.0f) cellW = 6.0f;
                float tw = cellW * i2f(n) + gap * i2f(n - 1);
                float x0 = snapF(cx - tw * 0.5f);
                float y0 = snapF(cy - barH * 0.5f);
                gfx::fillRect(x0 - bx, y0 - 1.0f, tw + 2.0f * bx, barH + 2.0f, 0x080808D8u);
                gfx::Rgba fill = resolveCol(c.colKind, cbMode, 255u);
                for (int i = 0; i < n; i++)
                {
                    gfx::fillRect(x0 + i2f(i) * (cellW + gap), y0, cellW, barH,
                                  (i < static_cast<int>(c.pipFilled)) ? fill : 0x242424B4u);
                }
                return;
            }
            if (c.kind == kFtoCrownOlimar && c.pipTotal > 0u)
            {
                // Fixed 4-slot lineup tray: uniform 8px solid color tiles, quiet lead caret on Slot 0,
                // and dark-outlined Bud / Flower crowns legible on 480i CRT (incl. White Pikmin).
                const int kSlots = 4;
                int active = c.pipTotal <= 4u ? static_cast<int>(c.pipTotal) : 4;
                float cw = snapF(9.0f * xs);
                if (cw < 7.0f) cw = 7.0f;
                float gap = snapF(3.0f * xs);
                if (gap < 2.0f) gap = 2.0f;
                float tw = cw * i2f(kSlots) + gap * i2f(kSlots - 1);
                float x0 = snapF(cx - tw * 0.5f);
                float yTop = snapF(cy - 4.0f);
                gfx::fillRect(x0 - 2.0f, yTop - 2.0f, tw + 4.0f, 12.0f, 0x080808C0u);
                for (int i = 0; i < kSlots; i++)
                {
                    float px = x0 + i2f(i) * (cw + gap);
                    if (i >= active)
                    {
                        gfx::fillRect(px, yTop, cw, 8.0f, 0x1C1C1C98u);
                        continue;
                    }
                    u8 ci = c.oliColor[i] < 5u ? c.oliColor[i] : 0u;
                    u8 mat = c.oliMaturity[i];
                    gfx::fillRect(px, yTop, cw, 8.0f, kOliPal[ui::clampColorblindMode(cbMode)][ci]);
                    if (mat == 1u)
                    {
                        // Bud: centered dark-ringed warm-gold pip above tile top edge.
                        float bx0 = snapF(px + (cw - 3.0f) * 0.5f);
                        gfx::fillRect(bx0 - 1.0f, yTop - 4.0f, 5.0f, 4.0f, 0x080808E8u);
                        gfx::fillRect(bx0, yTop - 3.0f, 3.0f, 3.0f, 0xFFD438FFu);
                    }
                    else if (mat >= 2u)
                    {
                        // Flower: wider dark-ringed bloom crown above tile top edge (pink core on White/Purple).
                        float fx0 = snapF(px + (cw - 5.0f) * 0.5f);
                        gfx::fillRect(fx0 - 1.0f, yTop - 6.0f, 7.0f, 6.0f, 0x080808F0u);
                        gfx::fillRect(fx0, yTop - 5.0f, 5.0f, 4.0f, 0xFFFFFFFFu);
                        gfx::Rgba core = (ci == 3u || ci == 4u) ? 0xFF3A78FFu : 0xFFD438FFu;
                        gfx::fillRect(fx0 + 1.0f, yTop - 4.0f, 3.0f, 2.0f, core);
                    }
                    if (i == 0)
                    {
                        // Understated dark-outlined inverted white lead caret centered under Slot 0.
                        float mx = px + cw * 0.5f;
                        gfx::fillTri(mx, yTop + 9.0f, mx - 4.0f, yTop + 14.0f, mx + 4.0f, yTop + 14.0f, 0x080808E0u);
                        gfx::fillTri(mx, yTop + 10.0f, mx - 3.0f, yTop + 13.0f, mx + 3.0f, yTop + 13.0f, 0xF4F4F4F4u);
                    }
                }
            }
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
    }

    void fighterTechOverlayReset()
    {
        s_prevFrame = -1;
        resetAll();
    }

    void fighterTechOverlayAttach()
    {
        freeNetPtr(s_net);
        s_net = allocNetArray<TechOverlayNet>(1);
        s_prevFrame = -1;
        if (s_net == NULL) return;
#if TM_TEST_TELEMETRY
        s_net->wolfDebug.magic = kWolfDebugMagic;
        s_net->wolfDebug.version = kWolfDebugVersion;
        s_net->wolfDebug.lastAngle = kWolfAngleNeutral;
#endif
        resetAll();
#if TM_TEST_TELEMETRY
        TM_LOG("wolf_flash: debug block at %08x\n", &s_net->wolfDebug);
#endif
    }

    void fighterTechOverlayDetach()
    {
        s_prevFrame = -1;
        freeNetPtr(s_net);
    }

    bool fighterTechOverlayWants2d()
    {
        return s_net != NULL && s_net->any2d != 0u && isOverlayEnabled();
    }

    const char* fighterTechOverlayHumanDesc()
    {
        const ExtraFrameSnapshot* snap = extraFrameSnapshot();
        if (snap != NULL)
        {
            for (int i = 0; i < game::kMaxTracked; i++)
            {
                const ExtraSlotSnap& ss = snap->slots[i];
                if (ss.valid && ss.tracked != NULL && !ss.tracked->cpu && !ss.tracked->partner)
                {
                    return fighterTechOverlayDesc(ss.ftKind, isSopoPlayer(ss.tracked->playerNo));
                }
            }
        }
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        for (int i = 0; i < n; i++)
        {
            if (!refs[i].cpu)
            {
                int fk = game::fighterKind(refs[i].entryId, false);
                return fighterTechOverlayDesc(fk, isSopoPlayer(refs[i].playerNo));
            }
        }
        return fighterTechOverlayDesc(-1, false);
    }

    void fighterTechOverlayFrame()
    {
        TechOverlayNet* const net = s_net;
        const ExtraFrameSnapshot* snap = extraFrameSnapshot();
        if (snap == NULL || net == NULL) return;
        const game::MatchState& match = game::matchState();
        const main::Settings& cfg = main::settings();
        const bool ovOn = cfg.inputViewerOpts.fighterTechOverlay != 0u;
        const u8 wolfLegacy = cfg.stageOptions.wolfFlashGuide;
        s32 f = snap->frame;
#if TM_TEST_TELEMETRY
        net->wolfDebug.frame = static_cast<u32>(f >= 0 ? f : 0);
        net->wolfDebug.mode = wolfLegacy != main::kWolfFlashOff ? wolfLegacy : (ovOn ? 1u : 0u);
#endif
        if (!match.running || (!ovOn && wolfLegacy == main::kWolfFlashOff))
        {
            s_prevFrame = -1;
            resetAll();
            return;
        }
        if (match.paused) return;
        if (s_prevFrame >= 0)
        {
            if (f < s_prevFrame) resetAll();
            else if (f == s_prevFrame) return;
        }
        s_prevFrame = f;

        StageGeometry geom;
        memset(&geom, 0, sizeof(geom));
        bool hasGeom = queryStageGeometry(geom, false, true);

        u8 wolves = 0u, any2d = 0u, any3d = 0u;
        const bool standby = cpuInStandby();

        for (int i = 0; i < game::kMaxTracked; i++)
        {
            const ExtraSlotSnap& ss = snap->slots[i];
            if (!ss.valid || ss.tracked == NULL || ss.tracked->partner || (standby && ss.tracked->cpu)) continue;
            int p = ss.tracked->playerNo;
            if (p < 0 || p >= game::kMaxFighters) continue;
            const int ft = ss.ftKind;
            if (ft == kFtEvalWolf) wolves++;

            FighterTechOverlayInput in;
            memset(&in, 0, sizeof(in));
            in.valid = ss.hasBody;
            in.outOfPlay = ss.outOfPlay != 0;
            in.airborne = ss.tracked->cur.airborne != 0;
            in.offstage = hasGeom && ss.hasBody && isOffstageGeom(geom, ss.body.x, ss.body.y, 0.0f);
            in.hasFloor = hasGeom && geom.floor.valid;
            if (in.hasFloor)
            {
                in.floorLeftX = geom.floor.leftX;
                in.floorRightX = geom.floor.rightX;
            }
            in.isSopo = (ft == kFtEvalPopo) && isSopoPlayer(p);
            in.hasArmor = hasFighterArmor(ss.modules);
            in.hitDealt = ss.hitDealt != 0;
            in.shieldHit = false;
            in.wolfAlwaysLegacy = (wolfLegacy == main::kWolfFlashAlways);
            in.overlayOn = ovOn || (ft == kFtEvalWolf && wolfLegacy != main::kWolfFlashOff);
            in.ftKind = ft;
            in.status = static_cast<s16>(ss.tracked->cur.status);
            in.prevStatus = static_cast<s16>(ss.tracked->prev.status);
            in.motionKind = ss.hasBody ? static_cast<s16>(ss.body.motionKind) : -1;
            in.animFrame = (ss.hasBody && ss.body.motionKind >= 0 && ss.body.motionFrame >= 0)
                               ? static_cast<float>(ss.body.motionFrame + 1)
                               : 0.0f;
            if (ss.hasBody)
            {
                in.x = ss.body.x;
                in.y = ss.body.y;
                in.vx = ss.vx;
                in.vy = ss.body.vy;
                in.lrSign = ss.lrSign;
                in.stickX = ss.body.stickX;
                in.stickY = ss.body.stickY;
                in.hasOpp = findClosestOpp(*snap, p, in.x, in.y, in.oppX, in.oppY);
            }
            if (ss.modules != NULL && game::isRam(ss.modules->m_groundModule) && !ss.modules->m_groundModule->isNull())
            {
                grCollStatus* cs = ss.modules->m_groundModule->getCollStatus(0);
                if (game::isRam(cs) && game::isRam(reinterpret_cast<const void*>(game::wordAt(cs, 0x60))))
                {
                    Vec2f ec = ss.modules->m_groundModule->getCenterPos(0);
                    if (math::isFinitef(ec.m_x) && math::isFinitef(ec.m_y))
                    {
                        in.hasBodyCenter = true;
                        in.bodyCx = ec.m_x;
                        in.bodyCy = ec.m_y;
                    }
                }
            }
            if (in.hitDealt)
            {
                const s8 tgt = ss.hitDealtTarget >= 0 ? ss.hitDealtTarget : ss.tracked->lastDealt.other;
                if (tgt >= 0 && tgt < game::kMaxTracked && snap->slots[tgt].valid)
                {
                    const ExtraSlotSnap& ts = snap->slots[tgt];
                    if (ts.hasBody)
                    {
                        in.hasOpp = true;
                        in.oppX = ts.body.x;
                        in.oppY = ts.body.y;
                    }
                    if (ts.tracked != NULL && ts.tracked->cur.status == game::kStatusGuardDamage)
                    {
                        in.shieldHit = true;
                    }
                    else if (net->prevDamageValid[tgt] != 0u && !ts.identityChanged)
                    {
                        float dd = ts.damage - net->prevDamage[tgt];
                        if (dd > 0.0f) in.hitDamage = dd;
                    }
                }
            }
            readFighterWorkVars(ft, in.status, ss.work, in);

            if ((ft == kFtEvalPopo || ft == kFtEvalNana) && !in.isSopo)
            {
                for (int j = 0; j < game::kMaxTracked; j++)
                {
                    const ExtraSlotSnap& ps = snap->slots[j];
                    if (ps.valid && ps.tracked != NULL && ps.tracked->playerNo == p && ps.tracked->partner
                        && ps.hasBody && ps.outOfPlay == 0)
                    {
                        in.hasPartner = true;
                        in.partnerX = ps.body.x;
                        in.partnerY = ps.body.y;
                        in.partnerAirborne = ps.tracked->cur.airborne != 0;
                        break;
                    }
                }
            }

#ifdef __MWERKS__
            if (ft == kFtEvalOlimar && ss.modules != NULL)
            {
                in.oliCount = readOlimarLineup(ss.tracked->fighter, ss.modules, in.oliColor, in.oliMaturity);
            }
            else if (ft == kFtEvalSnake && ss.modules != NULL)
            {
                in.hasArticle = readFighterArticlePositions(ss.modules, 4, true, &in.artX, &in.artY, 1u) > 0u;
            }
            else if ((ft == kFtEvalNess || ft == kFtEvalLucas) && in.status == kFteStPsiPktHold && ss.modules != NULL)
            {
                in.hasArticle = readFighterArticlePositions(ss.modules, 2, false, &in.artX, &in.artY, 1u) > 0u;
            }
            else if (ft == kFtEvalZelda && ss.modules != NULL)
            {
                float zx[3], zy[3];
                u8 zc = readFighterArticlePositions(ss.modules, 0, false, zx, zy, 3u);
                if (zc > 0u)
                {
                    in.hasArticle = true;
                    in.artX = zx[0];
                    in.artY = zy[0];
                    in.extraArtCount = static_cast<u8>(zc - 1u);
                    for (u8 k = 1u; k < zc; k++)
                    {
                        in.extraArtX[k - 1u] = zx[k];
                        in.extraArtY[k - 1u] = zy[k];
                    }
                }
            }
            else if ((ft == kFtEvalLink || ft == kFtEvalToonLink) && game::isRam(ss.tracked->fighter))
            {
                in.hasArticle = readOwnedBomb(ss.tracked->fighter->getTaskId(),
                                              ft == kFtEvalLink ? kLinkBombItem : kTLinkBombItem,
                                              in.artX, in.artY, in.artTimer);
                in.artMaxTimer = kFtoBombFuseMax;
            }
#endif
            if (hasGeom && geom.platformCount > 0
                && (ft == kFtEvalMewtwo || ft == kFtEvalZelda || ft == kFtEvalSheik || ft == kFtEvalMetaKnight))
            {
                float bestDy = 1.0e9f;
                int pc = geom.platformCount < kMaxStagePlatforms ? geom.platformCount : kMaxStagePlatforms;
                for (int k = 0; k < pc; k++)
                {
                    if (!geom.platforms[k].valid) continue;
                    float dy = geom.platforms[k].y - in.y;
                    if (dy < 0.0f) dy = -dy;
                    if (dy < bestDy)
                    {
                        bestDy = dy;
                        in.hasPlatform = true;
                        in.platX0 = geom.platforms[k].leftX;
                        in.platX1 = geom.platforms[k].rightX;
                        in.platY = geom.platforms[k].y;
                    }
                }
            }

            FighterTechOverlaySlot& slot = net->slots[p];
            FighterTechOverlayFrame& fr = net->frames[p];
            bool prevWolfGhost = slot.wolf.ghostCaptured;
            stepFighterTechOverlay(slot, in, fr);
#if TM_TEST_TELEMETRY
            if (ft == kFtEvalWolf)
            {
                if (in.status == kWolfFlashStatus)
                {
                    net->wolfDebug.lastAngle = slot.wolf.angle;
                    net->wolfDebug.lastPhase = slot.wolf.lastPhase;
                }
                if (!prevWolfGhost && slot.wolf.ghostCaptured)
                {
                    net->wolfDebug.flashesCompleted++;
                    if (slot.wolf.ghost.hitConnected) net->wolfDebug.sweetHits++;
                    net->wolfDebug.lastStartX = slot.wolf.dashStartX;
                    net->wolfDebug.lastStartY = slot.wolf.dashStartY;
                    net->wolfDebug.lastEndX = slot.wolf.lastEndX;
                    net->wolfDebug.lastEndY = slot.wolf.lastEndY;
                    net->wolfDebug.lastDx = slot.wolf.lastDx;
                    net->wolfDebug.lastDy = slot.wolf.lastDy;
                }
            }
#else
            (void)prevWolfGhost;
#endif
            if (fr.crown.kind != kFtoCrownNone) any2d = 1u;
            if (has3dOverlay(fr)) any3d = 1u;
        }

        for (int i = 0; i < game::kMaxTracked; i++)
        {
            net->prevDamage[i] = snap->slots[i].valid ? snap->slots[i].damage : 0.0f;
            net->prevDamageValid[i] = snap->slots[i].valid ? 1u : 0u;
        }
        net->any2d = any2d;
        net->any3d = any3d;
#if TM_TEST_TELEMETRY
        net->wolfDebug.activeWolves = wolves;
#endif
    }

    void fighterTechOverlayDraw3d(const game::MatchState& match)
    {
        TechOverlayNet* const net = s_net;
        if (net == NULL || net->any3d == 0u || !match.running || match.paused || lab::menuOpen()
            || !isOverlayEnabled())
        {
            return;
        }
        const ExtraFrameSnapshot* snap = extraFrameSnapshot();
        if (snap == NULL) return;
        const u8 cbMode = ui::activeColorblindMode();
        const bool standby = cpuInStandby();
        bool begun = false;

        for (int i = 0; i < game::kMaxTracked; i++)
        {
            const ExtraSlotSnap& ss = snap->slots[i];
            if (!ss.valid || !ss.hasBody || ss.outOfPlay != 0 || ss.tracked == NULL || ss.tracked->partner
                || (standby && ss.tracked->cpu))
            {
                continue;
            }
            int p = ss.tracked->playerNo;
            if (p < 0 || p >= game::kMaxFighters) continue;
            const FighterTechOverlayFrame& fr = net->frames[p];
            if (!has3dOverlay(fr)) continue;
            if (!begun)
            {
                if (beginWorld3dPass() == NULL) return;
                begun = true;
            }
            if (fr.hasWolf)
            {
                drawWolfOverlay3d(net->slots[p].wolf, fr, ss.body.x, ss.body.y, ss.lrSign, ss.body.stickY, cbMode);
            }
            if (fr.ray.active) drawRayPrimitive3d(fr.ray, cbMode);
            if (fr.reach.kind != kFtoReachNone || fr.reach.hasLink != 0u) drawReachPrimitive3d(fr.reach, cbMode);
            if (fr.ring.active)
            {
                gfx::Rgba rcol = resolveCol(fr.ring.colKind, cbMode, fr.ring.fadeAlpha255);
                float ht = clampf(fr.ring.radius * 0.028f, 0.18f, 0.34f);
                drawRing3d(fr.ring.cx, fr.ring.cy, fr.ring.radius, rcol, ht);
                if (fr.ring.selfDanger != 0u)
                {
                    drawCross3d(fr.ring.cx, fr.ring.cy, 1.8f, rcol, 12);
                }
                for (u8 k = 0u; k < fr.ring.extraCount && k < 2u; k++)
                {
                    drawRing3d(fr.ring.extraX[k], fr.ring.extraY[k], fr.ring.radius, rcol, ht);
                }
            }
            if (fr.pulse.active)
            {
                u32 tot = fr.pulse.totalFrames > 0u ? fr.pulse.totalFrames : 1u;
                float frac = i2f(fr.pulse.framesLeft) / i2f(static_cast<int>(tot));
                float r = fr.pulse.endR + (fr.pulse.startR - fr.pulse.endR) * frac;
                drawRing3d(fr.pulse.cx, fr.pulse.cy, r,
                           resolveCol(fr.pulse.colKind, cbMode, static_cast<u8>(f2i(75.0f + 175.0f * frac))), 0.28f);
            }
        }
        if (begun)
        {
            endWorld3dPass();
#if TM_TEST_TELEMETRY
            net->wolfDebug.drawCalls++;
#endif
        }
    }

    void fighterTechOverlayDraw2d(const game::MatchState& match)
    {
        TechOverlayNet* const net = s_net;
        gfCameraManager* camMgr = gfCameraManager::getManager();
        if (net == NULL || net->any2d == 0u || !match.running || match.paused || lab::menuOpen()
            || !isOverlayEnabled() || !game::isRam(camMgr))
        {
            return;
        }
        const ExtraFrameSnapshot* snap = extraFrameSnapshot();
        if (snap == NULL) return;
        const float xs = ui::layout::xsOf(gfx::widescreen());
        const u8 cbMode = ui::activeColorblindMode();
        const u8 barMask = main::settings().comboTrainer.enabledMeters;
        const bool standby = cpuInStandby();
        float usedX[game::kMaxFighters], usedY[game::kMaxFighters];
        int usedCount = 0;

        for (int i = 0; i < game::kMaxTracked; i++)
        {
            const ExtraSlotSnap& ss = snap->slots[i];
            if (!ss.valid || ss.outOfPlay != 0 || ss.tracked == NULL || ss.tracked->partner
                || (standby && ss.tracked->cpu))
            {
                continue;
            }
            int p = ss.tracked->playerNo;
            if (p < 0 || p >= game::kMaxFighters || net->frames[p].crown.kind == kFtoCrownNone
                || ss.modules == NULL || !game::isRam(ss.modules->m_groundModule)
                || ss.modules->m_groundModule->isNull())
            {
                continue;
            }
            grCollStatus* cs = ss.modules->m_groundModule->getCollStatus(0);
            if (!game::isRam(cs) || !game::isRam(reinterpret_cast<const void*>(game::wordAt(cs, 0x60))))
            {
                continue;
            }
            Vec2f top = ss.modules->m_groundModule->getUpPos(0);
            if (!math::isFinitef(top.m_x) || !math::isFinitef(top.m_y)) continue;
            float drawTopY = top.m_y;
            if (net->stableTopValid[p] != 0u)
            {
                float dy = top.m_y - net->stableTopY[p];
                if (dy > -1.6f && dy < 1.6f) drawTopY = net->stableTopY[p];
                else net->stableTopY[p] = top.m_y;
            }
            else
            {
                net->stableTopY[p] = top.m_y;
                net->stableTopValid[p] = 1u;
            }
            float liftY = (net->frames[p].crown.kind == kFtoCrownOlimar) ? 6.0f : 7.5f;
            Vec3f wp0(top.m_x, drawTopY + liftY, 0.0f);
            Vec3f wp1(top.m_x + 15.0f, drawTopY + liftY, 0.0f);
            Vec2f sp0(0.0f, 0.0f), sp1(0.0f, 0.0f);
            camMgr->m_cameras[0].calcProjection3Dto2D(&wp0, &sp0);
            camMgr->m_cameras[0].calcProjection3Dto2D(&wp1, &sp1);
            if (!math::isFinitef(sp0.m_x) || !math::isFinitef(sp0.m_y) || !math::isFinitef(sp1.m_x)) continue;
            float rawW = sp1.m_x - sp0.m_x;
            if (rawW < 0.0f) rawW = -rawW;
            float barW = snapF(clampf(rawW, 38.0f * xs, 58.0f * xs));
            float barH = (rawW >= 48.0f * xs) ? 8.0f : 6.0f;
            // Shift above Fighter Bars ONLY when a Fighter Bar is actively drawn on this fighter.
            bool fighterBarLive = false;
            if (barMask != 0u)
            {
                const game::FighterFrame& cf = ss.tracked->cur;
                if ((barMask & (main::kMeterHitstun | main::kMeterHitlag | main::kMeterShieldstun)) != 0u
                    && (cf.hitstun > 0 || cf.hitlag > 0 || cf.shieldStun > 0))
                {
                    fighterBarLive = true;
                }
                else if ((barMask & main::kMeterIasa) != 0u && cf.actionable == 0u)
                {
                    fighterBarLive = true;
                }
                else if ((barMask & (main::kMeterIntang | main::kMeterLedgeIntang)) != 0u
                         && (cf.status == game::kStatusCliffCatch || cf.status == game::kStatusCliffWait
                             || (cf.status >= game::kStatusEscape && cf.status <= game::kStatusEscapeAir)))
                {
                    fighterBarLive = true;
                }
            }
            float halfW = barW * 0.5f;
            if (net->frames[p].crown.kind == kFtoCrownPips && net->frames[p].crown.pipTotal > 4u && halfW < 25.0f)
            {
                halfW = 25.0f;
            }
            float cx = snapF(clampf(sp0.m_x, 34.0f + halfW, 606.0f - halfW));
            float cy = snapF(clampf(sp0.m_y - (fighterBarLive ? 12.0f : 0.0f), 38.0f, 408.0f));
            for (int u = 0; u < usedCount; u++)
            {
                float dxu = cx - usedX[u];
                if (dxu > -(barW + 18.0f * xs) && dxu < (barW + 18.0f * xs)
                    && cy > usedY[u] - 14.0f && cy < usedY[u] + 14.0f)
                {
                    cy = usedY[u] - 14.0f;
                    if (cy < 38.0f) cy = 38.0f;
                }
            }
            drawCrownPrimitive2d(net->frames[p].crown, cx, cy, barW, barH, xs, cbMode);
            if (usedCount < game::kMaxFighters)
            {
                usedX[usedCount] = cx;
                usedY[usedCount] = cy;
                usedCount++;
            }
        }
    }
}
}
