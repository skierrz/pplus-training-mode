#define TM_STAGE_GEOM_IMPL 1
#include "extra/stage_geom.h"

#include <ft/fighter.h>
#include <ft/ft_entry.h>
#include <gr/collision/gr_collision.h>
#include <gr/collision/gr_collision_joint.h>
#include <gr/collision/gr_collision_line.h>
#include <so/camera/so_camera_module_impl.h>
#include <so/collision/so_collision_hit_module_impl.h>
#include <so/controller/so_controller_module_impl.h>
#include <so/damage/so_damage_module_impl.h>
#include <so/effect/so_effect_module_impl.h>
#include <so/ground/so_ground_module_impl.h>
#include <so/ground/so_ground_shape_impl.h>
#include <so/kinetic/so_kinetic_module_impl.h>
#include <so/posture/so_posture_module_impl.h>
#include <so/situation/so_situation_module_impl.h>
#include <so/so_module_accesser.h>
#include <so/so_value_accesser.h>
#include <so/status/so_status_module_impl.h>
#include <so/stop/so_stop_module_impl.h>
#include <so/visibility/so_visibility_module_impl.h>
#include <so/work/so_work_manage_module_impl.h>
#include <st/st_utility.h>
#include <st/stage.h>
#include <string.h>

#include "extra/extra2_bridge.h"
#include "extra/net_alloc.h"
#include "main/cpu/options.h"
#include "main/cpu/view.h"
#include "main/display/display.h"
#include "main/game/olimar_warp.h"
#include "main/game/status_ids.h"
#include "main/game/tracker.h"
#include "main/lab.h"
#include "main/settings.h"
#include "main/ui/match_hud.h"
#include "shared/game/code_probe.h"
#include "shared/game/mem.h"
#include "shared/pplus_addrs.h"

namespace tm {
namespace extra {
#ifdef __MWERKS__
#pragma force_active on
#endif
    enum {
        kRayFighterMask = 1,
        kCacheFrames = 15,
        kHitstunLaBasic = 0x10000038 // LA-Basic[0x38] (fighters.cpp)
    };

    static StageGeometry* s_cache = NULL;
    static s32 s_cacheFrame = -1000;
    static bool s_cacheValid = false;
    static bool s_cacheHasPlatforms = false;

    void stageGeomAttach()
    {
        freeNetPtr(s_cache);
        s_cache = allocNetArray<StageGeometry>(1);
        stageGeomReset();
    }

    void stageGeomDetach()
    {
        stageGeomReset();
        freeNetPtr(s_cache);
    }

    void stageGeomReset()
    {
        s_cacheValid = false;
        s_cacheHasPlatforms = false;
        s_cacheFrame = -1000;
    }

    bool readBlastZones(BlastZones& out)
    {
        static const BlastZones kDef = {-220.0f, 220.0f, 180.0f, -140.0f, false};
        memcpy(&out, &kDef, sizeof(out));

        // Primary: CameraController + 0x158 (verified in cpu/options.cpp:790
        // and extra/di_display.cpp:730).
        void* camera = display::cameraController();
        u32 camAddr = reinterpret_cast<u32>(camera);
        if ((camAddr & 3u) == 0u && game::isRamSpan(camAddr, 0x168u))
        {
            const float* z = reinterpret_cast<const float*>(camAddr + 0x158u);
            if (z[0] < z[1] && z[3] < z[2] && z[0] > -2000.0f && z[1] < 2000.0f && z[3] > -2000.0f && z[2] < 2000.0f)
            {
                out.left = z[0];
                out.right = z[1];
                out.top = z[2];
                out.bottom = z[3];
                out.valid = true;
                return true;
            }
        }
        // Fallback: Stage::m_deadRange (BrawlHeaders st/stage.h:123).
        Stage* stage = extraStage();
        if (game::isRam(stage))
        {
            const Rect2D& r = stage->m_deadRange;
            if (r.m_left < r.m_right && r.m_down < r.m_up)
            {
                out.left = r.m_left;
                out.right = r.m_right;
                out.top = r.m_up;
                out.bottom = r.m_down;
                out.valid = true;
                return true;
            }
        }
        return false;
    }

#pragma dont_inline on
    static bool rayCast(float x, float y, float dx, float dy, bool passThrough, Vec3f& hit, Vec3f& normal)
    {
        Vec3f start(x, y, 0.0f);
        Vec3f dir(dx, dy, 0.0f);
        hit.m_x = hit.m_y = hit.m_z = 0.0f;
        normal.m_x = normal.m_y = normal.m_z = 0.0f;
        return extraRayCheck(&start, &dir, &hit, &normal, passThrough, NULL, false, kRayFighterMask);
    }
#pragma dont_inline reset

    bool rayCheckGround(float x, float y, float maxDist, float& hitY, bool passThrough)
    {
        Vec3f hit, normal;
        if (maxDist <= 0.0f || !rayCast(x, y, 0.0f, -maxDist, passThrough, hit, normal) || normal.m_y < 0.5f)
        {
            return false;
        }
        hitY = hit.m_y;
        return true;
    }

    bool rayCheckCeiling(float x, float y, float dist)
    {
        Vec3f hit, normal;
        return dist > 0.0f && rayCast(x, y, 0.0f, dist, false, hit, normal) && normal.m_y < 0.5f;
    }

    bool rayCheckWall(float x, float y, float dirX, float dist, float* hitDist)
    {
        Vec3f hit, normal;
        if (dist <= 0.0f || dirX == 0.0f
            || !rayCast(x, y, (dirX > 0.0f ? dist : -dist), 0.0f, false, hit, normal))
        {
            return false;
        }
        float absNx = normal.m_x < 0.0f ? -normal.m_x : normal.m_x;
        if (absNx < 0.5f)
        {
            return false;
        }
        if (hitDist != NULL)
        {
            float d = hit.m_x - x;
            *hitDist = d < 0.0f ? -d : d;
        }
        return true;
    }

    static bool rayCheckPassThroughOnly(float x, float y, float maxDist, float& hitY)
    {
        float py = 0.0f;
        if (!rayCheckGround(x, y, maxDist, py, true))
        {
            return false;
        }
        float sy = 0.0f;
        if (rayCheckGround(x, py + 1.5f, 3.0f, sy, false) && (sy - py) > -2.5f && (sy - py) < 2.5f)
        {
            return false;
        }
        hitY = py;
        return true;
    }

#pragma dont_inline on
    static bool probeEdge(bool isPlat, float x, float refY, float& outY)
    {
        float hy = 0.0f;
        if (isPlat)
        {
            return rayCheckPassThroughOnly(x, refY + 3.0f, 6.0f, hy) && (hy - refY) > -2.0f && (hy - refY) < 2.0f;
        }
        if (!rayCheckGround(x, refY + 20.0f, 60.0f, hy, false))
        {
            return false;
        }
        outY = hy;
        return true;
    }

    static void findEdge(bool isPlat, float inX, float inY, float stepSign, float limitX, float& edgeX, float& edgeY,
                         bool* outBlocked = NULL)
    {
        float coarse = isPlat ? 4.0f : 8.0f;
        int maxSteps = isPlat ? 32 : 40;
        int refineIters = isPlat ? 5 : 6;
        float lastX = inX;
        float lastY = inY;
        float curX = inX + stepSign * coarse;
        bool left = false;
        bool blocked = false;
        for (int i = 0; i < maxSteps; i++)
        {
            if ((stepSign < 0.0f && curX < limitX) || (stepSign > 0.0f && curX > limitX))
            {
                blocked = true;
                break;
            }
            if (!isPlat && rayCheckWall(lastX, lastY + 12.0f, stepSign, coarse))
            {
                left = true;
                blocked = true;
                break;
            }
            if (probeEdge(isPlat, curX, lastY, lastY))
            {
                lastX = curX;
                curX += stepSign * coarse;
            }
            else
            {
                left = true;
                break;
            }
        }
        if (left)
        {
            float lo = lastX;
            float hi = curX;
            for (int iter = 0; iter < refineIters; iter++)
            {
                float mid = 0.5f * (lo + hi);
                float span = (mid - lo) * stepSign;
                bool hitWall = !isPlat && span > 0.25f && rayCheckWall(lo, lastY + 12.0f, stepSign, span);
                if (hitWall || !probeEdge(isPlat, mid, lastY, lastY))
                {
                    if (hitWall)
                    {
                        blocked = true;
                    }
                    hi = mid;
                }
                else
                {
                    lo = mid;
                }
            }
            lastX = lo;
        }
        if (!left)
        {
            blocked = true;
        }
        if (outBlocked != NULL)
        {
            *outBlocked = blocked;
        }
        edgeX = lastX;
        edgeY = lastY;
    }

    // Walks Brawl's live g_grCollisionList (0x8049E57C) to collect active
    // grabbable cliff vertices (Stage Collisions.asm:205-445): active
    // grCollision (+0x2C & 0x80) -> active grCollisionJoint (+0x54 & 0x40) ->
    // floor + fighter-collidable grCollisionLine (+0x0F) with hangL (+0x10 &
    // 0x20, !leftLedgeDisabled) or hangR (+0x10 & 0x40, !rightLedgeDisabled).
    // m_vtxPositions holds 16 bytes a vertex, this frame's position and then the
    // last frame's (grCollision::getSegment, 0x801119BC: index << 4), although
    // BrawlHeaders types it as a plain Vec2f array.
    struct CollVertex
    {
        Vec2f pos;
        Vec2f prevPos;
    };
    TM_STATIC_ASSERT(sizeof(CollVertex) == 16, tm_geom_coll_vertex_size);

    static bool scanCollisionCliffs(StageCliffCandidate* out, int maxOut, int& outCount)
    {
        enum {
            kGrCollisionListAddr = addrs::dol::kGrCollisionList,
            kGrCollisionNodeOffset = 0x30,
            kMaxCollWalk = 128,
            kMaxJoints = 128,
            kMaxLinesPerJoint = 512,
            kMaxVerts = 2048
        };
        outCount = 0;
        u32 sentinel = kGrCollisionListAddr + 4u;
        if (!game::isRamWord(reinterpret_cast<const void*>(sentinel), 0u))
        {
            return false;
        }
        u32 node = game::wordAt(reinterpret_cast<const void*>(sentinel), 0u);
        bool visitedAny = false;
        for (int step = 0; step < kMaxCollWalk && node != sentinel && game::isRam(reinterpret_cast<const void*>(node));
             step++)
        {
            const grCollision* coll = reinterpret_cast<const grCollision*>(node - kGrCollisionNodeOffset);
            if (game::isRamWord(coll, kGrCollisionNodeOffset)
                && (game::byteAt(coll, 0x2Cu) & 0x80u) != 0u
                && coll->m_vtxLen > 0 && coll->m_vtxLen <= kMaxVerts
                && coll->m_jointLen > 0 && coll->m_jointLen <= kMaxJoints
                && game::isRam(coll->m_vtxPositions) && game::isRam(coll->m_joints))
            {
                visitedAny = true;
                const int vtxLen = static_cast<int>(coll->m_vtxLen);
                const CollVertex* verts = reinterpret_cast<const CollVertex*>(coll->m_vtxPositions);
                for (int j = 0; j < coll->m_jointLen; j++)
                {
                    grCollisionJoint* joint = &coll->m_joints[j];
                    if ((game::byteAt(joint, 0x54u) & 0x40u) == 0u)
                    {
                        continue;
                    }
                    int lineCount = static_cast<int>(reinterpret_cast<const u16*>(joint)[1]);
                    if (lineCount <= 0)
                    {
                        continue;
                    }
                    if (lineCount > kMaxLinesPerJoint)
                    {
                        lineCount = kMaxLinesPerJoint;
                    }
                    const bool leftEnabled = (joint->m_0x52 & 0x2000u) == 0u;
                    const bool rightEnabled = (joint->m_0x52 & 0x4000u) == 0u;
                    for (int li = 0; li < lineCount; li++)
                    {
                        const grCollisionLine* line = joint->getLine(static_cast<u16>(li));
                        // Lines are 18 bytes apart (getLine, 0x80112EA0), so every other
                        // one is not word aligned: isRamWord() would drop half the ledges.
                        if (!game::isRamSpan(reinterpret_cast<u32>(line), 0x12u))
                        {
                            continue;
                        }
                        u8 type = game::byteAt(line, 0x0Fu);
                        if ((type & 0x01u) == 0u || ((type & 0x70u) != 0u && (type & 0x10u) == 0u))
                        {
                            continue;
                        }
                        u8 flags = game::byteAt(line, 0x10u);
                        if (leftEnabled && (flags & 0x20u) != 0u)
                        {
                            int p0 = static_cast<int>(line->m_point0Index);
                            if (p0 >= 0 && p0 < vtxLen && outCount < maxOut)
                            {
                                out[outCount].x = verts[p0].pos.m_x;
                                out[outCount].y = verts[p0].pos.m_y;
                                out[outCount].side = 0u;
                                outCount++;
                            }
                        }
                        if (rightEnabled && (flags & 0x40u) != 0u)
                        {
                            int p1 = static_cast<int>(line->m_point1Index);
                            if (p1 >= 0 && p1 < vtxLen && outCount < maxOut)
                            {
                                out[outCount].x = verts[p1].pos.m_x;
                                out[outCount].y = verts[p1].pos.m_y;
                                out[outCount].side = 1u;
                                outCount++;
                            }
                        }
                    }
                }
            }
            node = game::wordAt(reinterpret_cast<const void*>(node), 0u);
        }
        return visitedAny;
    }
#pragma dont_inline reset

#ifdef __MWERKS__
#pragma force_active reset
#endif
    static inline float findPlatformEdge(float startX, float platY, float stepSign, float limitX)
    {
        float ex = startX, ey = platY;
        findEdge(true, startX, platY, stepSign, limitX, ex, ey);
        return ex;
    }
#ifdef __MWERKS__
#pragma force_active on
#endif

#pragma dont_inline on
    static bool platformOverlaps(const StageGeometry& g, float y, float xLo, float xHi, float pad)
    {
        for (int k = 0; k < g.platformCount; k++)
        {
            const StagePlatform& e = g.platforms[k];
            float dy = e.y - y;
            if (dy > -3.0f && dy < 3.0f && xLo <= e.rightX + pad && xHi >= e.leftX - pad)
            {
                return true;
            }
        }
        return false;
    }
#pragma dont_inline reset

    static void probePassThroughPlatforms(StageGeometry& g)
    {
        g.platformCount = 0;
        if (!g.floor.valid)
        {
            return;
        }
        float centerX = 0.5f * (g.floor.leftX + g.floor.rightX);
        float halfW = 0.5f * (g.floor.rightX - g.floor.leftX);
        static const float kFracs[] = {-0.55f, 0.55f, -0.35f, 0.35f, 0.0f, -0.75f, 0.75f, -0.95f, 0.95f};
        float limitL = g.blast.valid ? maxf(g.blast.left + 12.0f, g.floor.leftX - 30.0f) : (g.floor.leftX - 30.0f);
        float limitR = g.blast.valid ? minf(g.blast.right - 12.0f, g.floor.rightX + 30.0f) : (g.floor.rightX + 30.0f);

        for (int i = 0; i < 9 && g.platformCount < kMaxStagePlatforms; i++)
        {
            float sx = centerX + kFracs[i] * halfW;
            float solidY = g.floor.centerY;
            rayCheckGround(sx, g.floor.centerY + 25.0f, 55.0f, solidY, false);
            float probeTop = g.blast.valid ? minf(g.blast.top - 15.0f, solidY + 85.0f) : (solidY + 85.0f);
            float minY = solidY + 5.0f;
            float curTop = probeTop;
            for (int layer = 0; layer < 3 && curTop > minY + 1.0f && g.platformCount < kMaxStagePlatforms; layer++)
            {
                float hitY = 0.0f;
                if (!rayCheckPassThroughOnly(sx, curTop, curTop - minY, hitY) || hitY <= minY)
                {
                    break;
                }
                if (!platformOverlaps(g, hitY, sx, sx, 2.0f))
                {
                    float plx = findPlatformEdge(sx, hitY, -1.0f, limitL);
                    float prx = findPlatformEdge(sx, hitY, 1.0f, limitR);
                    if (prx > plx + 6.0f && !platformOverlaps(g, hitY, plx, prx, 4.0f))
                    {
                        StagePlatform& p = g.platforms[g.platformCount++];
                        p.leftX = plx;
                        p.rightX = prx;
                        p.y = hitY;
                        p.valid = true;
                    }
                }
                curTop = hitY - 2.0f;
            }
        }
    }

    bool queryStageGeometry(StageGeometry& out, bool forceRefresh, bool includePlatforms)
    {
        StageGeometry* cache = s_cache;
        s32 now = game::trackerFrame();
        if (cache != NULL && !forceRefresh && s_cacheValid && now >= s_cacheFrame && now - s_cacheFrame < kCacheFrames)
        {
            if (includePlatforms && !s_cacheHasPlatforms)
            {
                probePassThroughPlatforms(*cache);
                s_cacheHasPlatforms = true;
            }
            memcpy(&out, cache, sizeof(out));
            return true;
        }

        StageGeometry g;
        memset(&g, 0, sizeof(g));
        g.floor.leftX = -68.0f;
        g.floor.rightX = 68.0f;

        readBlastZones(g.blast);

        // Probe downward through stacked solid layers near center X and select
        // the widest solid stage floor so overhead solid roofs/touring platforms
        // (e.g. Delfino Plaza) never hijack the main stage floor.
        static const float kProbes[] = {0.0f, -20.0f, 20.0f, -40.0f, 40.0f};
        float bestLx = 0.0f, bestLy = 0.0f, bestRx = 0.0f, bestRy = 0.0f, bestCy = 0.0f;
        float bestWidth = -1.0f;
        bool bestLBlocked = false;
        bool bestRBlocked = false;
        float probeTop = g.blast.valid ? minf(g.blast.top - 10.0f, 120.0f) : 120.0f;
        float probeBottom = g.blast.valid ? g.blast.bottom : -140.0f;
        for (int i = 0; i < 5; i++)
        {
            float curTop = probeTop;
            bool foundAnyAtX = false;
            for (int layer = 0; layer < 4 && curTop > probeBottom + 4.0f; layer++)
            {
                float hy = 0.0f;
                if (!rayCheckGround(kProbes[i], curTop, curTop - probeBottom, hy, false))
                {
                    break;
                }
                foundAnyAtX = true;
                float lx = kProbes[i], ly = hy;
                float rx = kProbes[i], ry = hy;
                bool lBlocked = false;
                bool rBlocked = false;
                findEdge(false, kProbes[i], hy, -1.0f, g.blast.left + 5.0f, lx, ly, &lBlocked);
                findEdge(false, kProbes[i], hy, 1.0f, g.blast.right - 5.0f, rx, ry, &rBlocked);
                float width = rx - lx;
                if (width > 4.0f
                    && (bestWidth < 0.0f || width > bestWidth + 8.0f
                        || (width >= bestWidth - 8.0f && hy < bestCy - 4.0f)))
                {
                    bestWidth = width;
                    bestLx = lx;
                    bestLy = ly;
                    bestRx = rx;
                    bestRy = ry;
                    bestCy = hy;
                    bestLBlocked = lBlocked;
                    bestRBlocked = rBlocked;
                }
                curTop = hy - 4.0f;
            }
            if (foundAnyAtX && bestWidth >= 50.0f)
            {
                break;
            }
        }
        if (bestWidth > 4.0f)
        {
            g.floor.leftX = bestLx;
            g.floor.rightX = bestRx;
            g.floor.leftY = bestLy;
            g.floor.rightY = bestRy;
            g.floor.centerY = bestCy;
            g.floor.valid = true;
            StageCliffCandidate cliffs[32];
            int cliffCount = 0;
            bool collOk = scanCollisionCliffs(cliffs, 32, cliffCount);
            resolveStageLedgesFromCliffs(cliffs, cliffCount, collOk, g.blast, g.floor, !bestLBlocked, !bestRBlocked, g);
            if (g.floor.valid)
            {
                for (int s = 0; s < 2; s++)
                {
                    const LedgeInfo& l = (s == 0) ? g.leftLedge : g.rightLedge;
                    g.hasWall[s] = false;
                    g.wallBottomY[s] = l.y;
                    g.wallXAtMid[s] = l.x;
                    if (!g.hasLedge[s])
                    {
                        continue;
                    }
                    float outward = (s == 0) ? -1.0f : 1.0f;
                    float startX = l.x + outward * 4.0f;
                    bool gotMid = false;
                    static const float kWallDepths[4] = {8.0f, 16.0f, 24.0f, 36.0f};
                    for (int di = 0; di < 4; di++)
                    {
                        float py = l.y - kWallDepths[di];
                        float hitDist = 0.0f;
                        if (rayCheckWall(startX, py, -outward, 28.0f, &hitDist))
                        {
                            float wx = startX - outward * hitDist;
                            if (!g.hasWall[s])
                            {
                                g.hasWall[s] = true;
                                g.wallXAtMid[s] = wx;
                            }
                            if (di == 1)
                            {
                                g.wallXAtMid[s] = wx;
                                gotMid = true;
                            }
                            else if (!gotMid && di == 2)
                            {
                                g.wallXAtMid[s] = wx;
                            }
                            g.wallBottomY[s] = py;
                        }
                    }
                }
                if (includePlatforms)
                {
                    probePassThroughPlatforms(g);
                }
            }
        }

        if (cache != NULL)
        {
            memcpy(cache, &g, sizeof(g));
            s_cacheFrame = now;
            s_cacheValid = g.floor.valid;
            s_cacheHasPlatforms = g.floor.valid && includePlatforms;
        }
        memcpy(&out, &g, sizeof(out));
        return g.floor.valid;
    }

    bool findSafeRandomPoint(const StageGeometry& g, u32& rng, bool onGround, float& outX, float& outY)
    {
        for (int attempt = 0; attempt < 16; attempt++)
        {
            float cx = 0.0f, cy = 0.0f, hitY = 0.0f;
            if (!sampleSafeCandidate(g, rng, onGround, cx, cy))
            {
                break;
            }
            bool hasGround = rayCheckGround(cx, cy, 80.0f, hitY, true);
            if (onGround)
            {
                if (!hasGround) continue;
                cy = hitY;
            }
            else if (hasGround && cy < hitY + 4.0f)
            {
                cy = hitY + 8.0f;
            }
            if (!rayCheckCeiling(cx, cy + 4.0f, 150.0f))
            {
                outX = cx;
                outY = cy;
                return true;
            }
        }
        if (g.floor.valid)
        {
            outX = 0.5f * (g.floor.leftX + g.floor.rightX);
            outY = g.floor.centerY + (onGround ? 0.0f : 15.0f);
            return true;
        }
        return false;
    }

    static Fighter* pairFighter(const game::FighterRef& ref, int idx)
    {
        return idx == 0 ? ref.fighter : ((ref.partner != NULL && ref.partner != ref.fighter) ? ref.partner : NULL);
    }

    static bool restoreIfSnapped(Fighter* f, const soModuleEnumeration* m, float wantX, float wantY)
    {
        if (!game::isRam(m->m_postureModule))
        {
            return false;
        }
        u32 pmAddr = reinterpret_cast<u32>(m->m_postureModule);
        float dx = *reinterpret_cast<const float*>(pmAddr + 0xC) - wantX;
        float dy = *reinterpret_cast<const float*>(pmAddr + 0x10) - wantY;
        if (dx < -8.0f || dx > 8.0f || dy < -24.0f || dy > 24.0f)
        {
            Vec3f pos(wantX, wantY, 0.0f);
            m->m_postureModule->initPos(&pos);
            cpu::placeAt(f, wantX, wantY);
            return true;
        }
        return false;
    }

    int getFighterCorrect(Fighter* f)
    {
        const soModuleEnumeration* m = game::fighterModules(f);
        if (m == NULL || !game::isRam(m->m_groundModule))
        {
            return -1;
        }
        return static_cast<int>(m->m_groundModule->getCorrect(0));
    }

    static void setFacingSingle(Fighter* f, float lr)
    {
        const soModuleEnumeration* m = game::fighterModules(f);
        if (m == NULL || !game::isRam(m->m_postureModule))
        {
            return;
        }
        m->m_postureModule->setLr(lr >= 0.0f ? 1.0f : -1.0f);
        m->m_postureModule->updateRotYLr();
    }

    float fighterFacing(const soModuleEnumeration* m)
    {
        return (m != NULL && game::isRam(m->m_postureModule) && m->m_postureModule->getLr() < 0.0f) ? -1.0f : 1.0f;
    }

    static void clearWarpIntangSingle(Fighter* f)
    {
        const soModuleEnumeration* m = f != NULL ? game::fighterModules(f) : NULL;
        if (m != NULL && game::isRam(m->m_collisionHitModule))
        {
            m->m_collisionHitModule->setXluFrameGlobal(0, 0);
            m->m_collisionHitModule->setInvincibleFrameGlobal(0, true, 0);
            m->m_collisionHitModule->resetStatusGlobal(0);
        }
    }

    namespace {
        void refreshAirSingle(Fighter* f, int ftKind, bool grounded, bool spendDoubleJump);
    }

    // Unified Brawl-native Fighter::warp() reset primitive:
    //  1) Pre-warp clean: cancelHitStop, LA-Basic[0x38]=0, clearWarpIntang.
    //  2) Atomic relocate: Fighter::warp(&pos, lr, 0) + immediate updateRotYLr.
    //  3) Grounded attach (ONCE): attachGround(0) + snap guard -> setStGroundForce(0)
    //     (falling back to Fall if embedded/floating when fallIfNoGround is set).
    //  4) Single changeStatusForce(effectiveStatus) (sets Correct_Ground_Cliff_Stop / Correct_Air).
    //  5) Velocity/knockback/shield + CPU-only full controller reset (Human gets ONLY
    //     resetTrigger + resetFlickX/Y so held L/R shield never synthesizes airdodge!).
    //  6) Single-pass refreshAirSingle (no double refresh).
    static void warpSingle(Fighter* f, int ftKind, float x, float y, bool falling, bool fallIfNoGround,
                           int targetStatus, float lr, bool isCpu, bool doRefreshAir, bool spendDj)
    {
        const soModuleEnumeration* m = game::fighterModules(f);
        if (m == NULL)
        {
            return;
        }
        if (game::isRam(m->m_stopModule) && m->m_stopModule->getHitStopRealFrame() > 0)
        {
            m->m_stopModule->cancelHitStop();
        }
        soWorkManageModule* wm = game::isRam(m->m_workManageModule) ? m->m_workManageModule : NULL;
        if (wm != NULL)
        {
            wm->setInt(0, kHitstunLaBasic);
            if (game::fighterStatus(m) == game::kStatusRebirth)
            {
                enum { kLaBitRebirthNoInv = 0x12000023, kRaBasicRebirthEf = 0x20000003 };
                int handle = wm->getInt(kRaBasicRebirthEf);
                if (handle != 0 && game::isRam(m->m_effectModule))
                {
                    m->m_effectModule->kill(handle, true, true);
                    wm->setInt(0, kRaBasicRebirthEf);
                }
                wm->onFlag(kLaBitRebirthNoInv);
            }
        }

        float useLr = lr != 0.0f ? lr : fighterFacing(m);
        soGroundModule* gm = game::isRam(m->m_groundModule) ? m->m_groundModule : NULL;
        Vec3f pos(x, y, 0.0f);
        f->warp(&pos, useLr, 0);
        if (game::isRam(m->m_postureModule))
        {
            m->m_postureModule->updateRotYLr();
        }
        bool warpSnapped = restoreIfSnapped(f, m, x, y);

        bool effFalling = falling;
        if (!falling)
        {
            bool attached = false;
            if (!warpSnapped && gm != NULL)
            {
                gm->setCorrect(soGroundShapeImpl::Correct_Ground_Cliff_Stop, 0);
                attached = gm->attachGround(0);
                if (attached && restoreIfSnapped(f, m, x, y))
                {
                    attached = false;
                }
                if (attached)
                {
                    gm->setStGroundForce(0);
                }
            }
            if (!attached && fallIfNoGround)
            {
                effFalling = true;
            }
        }

        int effStatus = effFalling ? ((targetStatus >= 0 && falling) ? targetStatus : static_cast<int>(game::kStatusFall))
                                   : (targetStatus >= 0 ? targetStatus : static_cast<int>(game::kStatusWait));
        if (game::isRam(m->m_statusModule) && game::isRam(f->m_moduleAccesser))
        {
            m->m_statusModule->changeStatusForce(effStatus, f->m_moduleAccesser);
        }
        // Clear global XLU/invincibility AFTER changeStatusForce so leaving
        // Rebirth/Entry cannot leak respawn invulnerability frames.
        clearWarpIntangSingle(f);
        if (wm != NULL)
        {
            enum { kLaBitRebirthNoInv = 0x12000023 };
            wm->offFlag(kLaBitRebirthNoInv);
        }
        if (game::isRam(m->m_cameraModule))
        {
            m->m_cameraModule->setWhole(true);
        }
        if (gm != NULL)
        {
            gm->setCorrect(effFalling ? soGroundShapeImpl::Correct_Air : soGroundShapeImpl::Correct_Ground_Cliff_Stop, 0);
        }
        if (game::isRam(m->m_kineticModule))
        {
            m->m_kineticModule->clearSpeedAll();
        }
        cpu::clearKnockback(f);
        cpu::setShieldHealth(f, static_cast<float>(cpu::kShieldFull));
        if (game::isRam(m->m_controllerModule))
        {
            // Never call resetButton/resetMainStick/resetSubStick on a human
            // fighter: zeroing held state in soControllerModule synthesizes
            // fake rising button edges and fake stick flicks on frame 1
            // (matches start_state.cpp and sora_melee.rel 0x80764BA4..4F98).
            if (isCpu)
            {
                m->m_controllerModule->resetButton();
                m->m_controllerModule->resetMainStick();
                m->m_controllerModule->resetSubStick();
            }
            m->m_controllerModule->resetTrigger();
            m->m_controllerModule->resetFlickX();
            m->m_controllerModule->resetFlickY();
        }
        if (effFalling)
        {
            if (game::isRam(m->m_postureModule))
            {
                m->m_postureModule->initPos(&pos);
            }
            cpu::placeAt(f, x, y);
            setFacingSingle(f, useLr);
            if (gm != NULL)
            {
                Vec2f p2(x, y);
                gm->relocate(&p2, 0);
                gm->setShapeSafePos(&p2, 0);
            }
        }
        if (gm != NULL && !gm->isNull())
        {
            gm->selectCliffHangData(0, 0);
        }
        if (!effFalling || doRefreshAir)
        {
            refreshAirSingle(f, ftKind, !effFalling, effFalling && spendDj);
        }
        if (ftKind == game::kOlimarFtKind)
        {
            extra2OlimarWarp(f, effFalling ? game::kOlimarFlagAirborne : 0u);
        }
    }

    namespace {
        enum {
            kLaBasicBase = 0x10000000,
            kLaFloatBase = 0x11000000,
            kLaBitBase = 0x12000000,
            kIcJumpCountMax = 23003,
            kAirRuleBit = 0,
            kAirRuleInt = 1,
            kAirRuleFloatZero = 2
        };

        // Packed 16-bit once-per-airtime reset entry:
        // bits 15..10: ftKind (0x3F = common), bits 9..8: type, bit 7: val (0/1), bits 6..0: idx.
#define AR(ft, ty, ix, v) static_cast<u16>((((ft) & 0x3F) << 10) | (((ty) & 3) << 8) | (((v) & 1) << 7) | ((ix) & 0x7F))
        static const u16 kAirRules[] = {
            // Common airborne resets (all fighters)
            AR(0x3F, kAirRuleInt, 2, 0), AR(0x3F, kAirRuleInt, 3, 0), AR(0x3F, kAirRuleInt, 4, 0),
            AR(0x3F, kAirRuleInt, 11, 0), AR(0x3F, kAirRuleInt, 12, 0), AR(0x3F, kAirRuleInt, 62, 0),
            AR(0x3F, kAirRuleInt, 79, 0), AR(0x3F, kAirRuleInt, 80, 0), AR(0x3F, kAirRuleInt, 81, 0),
            AR(0x3F, kAirRuleBit, 22, 0), AR(0x3F, kAirRuleBit, 57, 0),
            AR(0x3F, kAirRuleFloatZero, 0, 0), AR(0x3F, kAirRuleFloatZero, 7, 0),
            // Per-fighter once-per-airtime resets
            AR(0x00, kAirRuleBit, 62, 0), AR(0x00, kAirRuleBit, 113, 0), AR(0x00, kAirRuleBit, 116, 0), AR(0x00, kAirRuleBit, 118, 0),
            AR(0x01, kAirRuleBit, 70, 0),
            AR(0x03, kAirRuleInt, 67, 0), AR(0x03, kAirRuleBit, 120, 0),
            AR(0x04, kAirRuleBit, 112, 0), AR(0x04, kAirRuleBit, 113, 0),
            AR(0x05, kAirRuleBit, 112, 0), AR(0x05, kAirRuleBit, 114, 0), AR(0x05, kAirRuleBit, 119, 0),
            AR(0x08, kAirRuleBit, 61, 0), AR(0x08, kAirRuleBit, 115, 0), AR(0x08, kAirRuleBit, 116, 0),
            AR(0x0A, kAirRuleBit, 66, 0), AR(0x0A, kAirRuleBit, 112, 1),
            AR(0x0B, kAirRuleBit, 119, 0),
            AR(0x0C, kAirRuleBit, 62, 0),
            AR(0x0D, kAirRuleBit, 126, 0), AR(0x0D, kAirRuleBit, 127, 0),
            AR(0x0E, kAirRuleBit, 114, 1),
            AR(0x11, kAirRuleBit, 115, 1),
            AR(0x12, kAirRuleBit, 114, 0),
            AR(0x14, kAirRuleBit, 115, 0), AR(0x14, kAirRuleBit, 120, 1), AR(0x14, kAirRuleInt, 98, 0),
            AR(0x15, kAirRuleBit, 118, 0), AR(0x15, kAirRuleBit, 122, 0),
            AR(0x16, kAirRuleBit, 61, 0), AR(0x16, kAirRuleBit, 115, 0), AR(0x16, kAirRuleBit, 116, 0),
            AR(0x17, kAirRuleBit, 113, 0), AR(0x17, kAirRuleBit, 114, 1), AR(0x17, kAirRuleBit, 125, 0),
            AR(0x18, kAirRuleBit, 113, 0),
            AR(0x19, kAirRuleBit, 122, 1),
            AR(0x1A, kAirRuleBit, 122, 1),
            AR(0x1D, kAirRuleBit, 113, 0), AR(0x1D, kAirRuleInt, 92, 0),
            AR(0x1E, kAirRuleBit, 115, 0),
            AR(0x1F, kAirRuleInt, 75, 0),
            AR(0x21, kAirRuleBit, 66, 0), AR(0x21, kAirRuleBit, 69, 0),
            AR(0x22, kAirRuleInt, 91, 1),
            AR(0x23, kAirRuleBit, 111, 0), AR(0x23, kAirRuleBit, 114, 0),
            AR(0x26, kAirRuleBit, 97, 0), AR(0x26, kAirRuleBit, 114, 0), AR(0x26, kAirRuleBit, 115, 0),
            AR(0x26, kAirRuleBit, 117, 0), AR(0x26, kAirRuleBit, 118, 0),
            AR(0x26, kAirRuleInt, 98, 0),
            AR(0x27, kAirRuleBit, 115, 1),
            AR(0x2D, kAirRuleBit, 61, 0), AR(0x2D, kAirRuleBit, 70, 0), AR(0x2D, kAirRuleBit, 113, 0), AR(0x2D, kAirRuleBit, 122, 0),
            AR(0x2D, kAirRuleInt, 89, 0), AR(0x2D, kAirRuleInt, 91, 0), AR(0x2D, kAirRuleInt, 92, 0), AR(0x2D, kAirRuleInt, 93, 0),
            AR(0x2E, kAirRuleBit, 61, 0), AR(0x2E, kAirRuleBit, 113, 0), AR(0x2E, kAirRuleFloatZero, 52, 0),
            AR(0x2F, kAirRuleBit, 61, 0), AR(0x2F, kAirRuleBit, 112, 0), AR(0x2F, kAirRuleBit, 113, 0),
            AR(0x2F, kAirRuleBit, 114, 0), AR(0x2F, kAirRuleInt, 91, 0)
        };
#undef AR

        void refreshAirSingle(Fighter* f, int ftKind, bool grounded, bool spendDoubleJump)
        {
            const soModuleEnumeration* m = game::fighterModules(f);
            if (m == NULL || !game::isRam(m->m_workManageModule))
            {
                return;
            }
            soWorkManageModule* w = m->m_workManageModule;
            soModuleAccesser* acc = f->m_moduleAccesser;
            bool accOk = game::isRam(acc);
            int maxJumps = 2;
            if (accOk)
            {
                int v = extraConstInt(acc, kIcJumpCountMax);
                if (v >= 2 && v <= 10) maxJumps = v;
            }
            w->setInt(grounded ? 0 : (spendDoubleJump ? maxJumps : 1), kLaBasicBase + 1);
            if (game::isRam(m->m_animCmdModule) && !m->m_animCmdModule->isNull() && accOk)
            {
                const u32* vt = *reinterpret_cast<const u32* const*>(m->m_animCmdModule);
                if (game::isRam(vt))
                {
                    typedef void (*ResetInterpFn)(void*, int, const void*, soModuleAccesser*);
                    ResetInterpFn fn = reinterpret_cast<ResetInterpFn>(vt[0x24 / 4]);
                    if (game::isRam(reinterpret_cast<const void*>(fn)))
                    {
                        fn(m->m_animCmdModule, soAnimCmdControlUnitKind::InfiniteLoop, NULL, acc);
                    }
                }
            }
            if (!grounded && game::isRam(m->m_statusModule))
            {
                m->m_statusModule->enableTransitionTermAll(game::kGroupAirSpecial);
                m->m_statusModule->enableTransitionTermAll(game::kGroupAirEscape);
            }
            if (ftKind == 0x23) w->setInt(3, kLaBasicBase + 75); // R.O.B. 3 boosters
            const u32 count = static_cast<u32>(sizeof(kAirRules) / sizeof(kAirRules[0]));
            for (u32 i = 0; i < count; i++)
            {
                u16 e = kAirRules[i];
                u32 rf = (e >> 10) & 0x3Fu;
                if (rf != 0x3Fu && static_cast<int>(rf) != ftKind) continue;
                u32 ty = (e >> 8) & 3u;
                u32 val = (e >> 7) & 1u;
                u32 idx = e & 0x7Fu;
                if (ty == kAirRuleBit) { if (val != 0) w->onFlag(kLaBitBase + idx); else w->offFlag(kLaBitBase + idx); }
                else if (ty == kAirRuleInt) w->setInt(static_cast<int>(val), kLaBasicBase + idx);
                else w->setFloat(0.0f, kLaFloatBase + idx);
            }
        }
    }

    void refreshAirResources(const game::FighterRef& ref, bool spendDoubleJump)
    {
        for (int i = 0; i < 2; i++)
        {
            Fighter* f = pairFighter(ref, i);
            if (f != NULL)
            {
                refreshAirSingle(f, game::fighterKind(ref.entryId, i != 0), false, spendDoubleJump);
            }
        }
    }

    static void resetWarpAiInputs(const game::FighterRef& ref);

    static void placePairAt(const game::FighterRef& ref, float x, float y, float partnerX, float partnerY,
                            bool falling, bool fallIfNoGround, int targetStatus, float damage, float lr,
                            bool refreshAir, bool spendDj)
    {
        for (int i = 0; i < 2; i++)
        {
            Fighter* f = pairFighter(ref, i);
            if (f == NULL)
            {
                continue;
            }
            if (i == 1)
            {
                const soModuleEnumeration* pm = game::fighterModules(f);
                if (pm != NULL)
                {
                    int pst = game::fighterStatus(pm);
                    if (pst == game::kStatusStandby || pst == game::kStatusDead)
                    {
                        continue;
                    }
                }
            }
            float fx = (i == 0) ? x : partnerX;
            float fy = (i == 0) ? y : partnerY;
            bool isCpu = ref.cpu || (i != 0);
            int st = (i == 0) ? targetStatus : -1;
            warpSingle(f, game::fighterKind(ref.entryId, i != 0), fx, fy, falling, fallIfNoGround, st, lr, isCpu,
                       refreshAir, spendDj);
        }
        if (damage >= 0.0f)
        {
            game::setDamage(ref, damage);
            if (ref.partner != NULL && ref.partner != ref.fighter)
            {
                const soModuleEnumeration* pm = game::fighterModules(ref.partner);
                if (pm != NULL && game::isRam(pm->m_damageModule))
                {
                    pm->m_damageModule->initDamage(damage);
                }
            }
        }
        resetWarpAiInputs(ref);
        if (!ref.cpu)
        {
            lab::latchResetActionGuard(ref.port, !falling);
        }
    }

    static void resetWarpAiInputs(const game::FighterRef& ref)
    {
        ftEntry* entry = extraEntry(ref.entryId);
        if (!game::isRam(entry) || !game::isRam(entry->m_input))
        {
            return;
        }
        const int count = (ref.partner != NULL && ref.partner != ref.fighter) ? 2 : 1;
        for (int k = 0; k < count; k++)
        {
            if (k == 0 && !ref.cpu)
            {
                continue;
            }
            u32 inOff = (k == 0) ? 0x0Cu : 0x10u;
            if (!game::isRamWord(entry->m_input, inOff))
            {
                continue;
            }
            u8* aiIn = reinterpret_cast<u8*>(game::wordAt(entry->m_input, inOff));
            if (!game::isRamSpan(reinterpret_cast<u32>(aiIn), 0x94u))
            {
                continue;
            }
            if (k == 1 && game::wordAt(aiIn, 0x90u) != 0u)
            {
                u32 resetAddr = game::code_probe::relAddr(addrs::rel::kModSoraMelee, addrs::rel::kSoraMeleeText,
                                                          addrs::rel::kAiInputReset);
                static const u32 kPrologue[2] = {0x9421FFE0u, 0x7C0802A6u};
                if (game::code_probe::matchWords(resetAddr, kPrologue, 2u))
                {
                    typedef void (*AiInputResetFn)(void*);
                    reinterpret_cast<AiInputResetFn>(resetAddr)(aiIn);
                }
            }
            *reinterpret_cast<u32*>(aiIn + 0x0Cu) = 0u;
            *reinterpret_cast<float*>(aiIn + 0x10u) = 0.0f;
            *reinterpret_cast<float*>(aiIn + 0x14u) = 0.0f;
            *reinterpret_cast<float*>(aiIn + 0x20u) = 0.0f;
            *reinterpret_cast<float*>(aiIn + 0x24u) = 0.0f;
        }
    }

    void warpPartnerStanding(const game::FighterRef& ref, float x, float y, float lr)
    {
        Fighter* nana = pairFighter(ref, 1);
        if (nana == NULL)
        {
            return;
        }
        warpSingle(nana, game::fighterKind(ref.entryId, true), x, y, false, true, -1, lr, true, false, false);
        resetWarpAiInputs(ref);
    }

    void placeFalling(const game::FighterRef& ref, float x, float y, float damage, float lr, bool refreshAir,
                      bool spendDj, int targetStatus)
    {
        placePairAt(ref, x, y, x, y, true, false, targetStatus, damage, lr, refreshAir, spendDj);
    }

    void clearWarpIntang(const game::FighterRef& ref)
    {
        for (int i = 0; i < 2; i++)
        {
            clearWarpIntangSingle(pairFighter(ref, i));
        }
    }

    void warpAirClean(const game::FighterRef& ref, float x, float y, float dmg, float lr, bool refreshAir,
                      bool spendDj, int targetStatus)
    {
        placeFalling(ref, x, y, dmg, lr, refreshAir, spendDj, targetStatus);
    }

    void warpGroundCleanPartner(const game::FighterRef& ref, float x, float y, float partnerX, float dmg, float lr,
                                bool fallIfNoGround, int targetStatus, bool allowPassThrough)
    {
        // Tight surface probe (y + 4.0f down 10.0f): solid-only by default so
        // ascending pass-through platforms (e.g. Delfino's Secret PlatformCenter)
        // never snatch solid main-floor warps; platform warps opt in explicitly.
        float gy = y;
        if (rayCheckGround(x, y + 4.0f, 10.0f, gy, allowPassThrough))
        {
            y = gy;
        }
        float py = y;
        if (ref.partner != NULL && ref.partner != ref.fighter && partnerX != x)
        {
            float pgy = y;
            if (rayCheckGround(partnerX, y + 4.0f, 10.0f, pgy, allowPassThrough))
            {
                py = pgy;
            }
        }
        placePairAt(ref, x, y, partnerX, py, false, fallIfNoGround, targetStatus, dmg, lr, false, false);
    }

    void warpGroundClean(const game::FighterRef& ref, float x, float y, float dmg, float lr, bool fallIfNoGround,
                         int targetStatus, bool allowPassThrough)
    {
        warpGroundCleanPartner(ref, x, y, x, dmg, lr, fallIfNoGround, targetStatus, allowPassThrough);
    }

    bool findHmnAndCpu(const game::FighterRef* refs, int n, game::FighterRef& hmnRef, game::FighterRef& cpuRef,
                       bool& haveHmn, bool& haveCpu)
    {
        haveHmn = false;
        haveCpu = false;
        for (int i = 0; i < n; i++)
        {
            if (!refs[i].cpu && !haveHmn)
            {
                hmnRef = refs[i];
                haveHmn = true;
            }
            else if (refs[i].cpu && !haveCpu)
            {
                cpuRef = refs[i];
                haveCpu = true;
            }
        }
        return haveHmn && haveCpu;
    }

    int readFighterHitlag(const soModuleEnumeration* m)
    {
        int hl = game::isRam(m->m_stopModule) ? m->m_stopModule->getHitStopRealFrame() : 0;
        return hl > 0 ? hl : 0;
    }

    bool isFighterAir(const soModuleEnumeration* m)
    {
        return game::isRam(m->m_situationModule) && m->m_situationModule->getKind() == Situation_Air;
    }

    void setNoReactPair(const game::FighterRef& ref, bool on)
    {
        for (int k = 0; k < 2; k++)
        {
            Fighter* f = pairFighter(ref, k);
            if (game::isRam(f))
            {
                cpu::setNoReaction(f, on);
            }
        }
    }

    void placeCpuStanding(const game::FighterRef& ref, float x, float y, float lr, bool resetSlot)
    {
        warpGroundClean(ref, x, y, i2f(main::settings().cpu.percent), lr, false, -1, false);
        if (resetSlot && ref.playerNo >= 0 && ref.playerNo < game::kMaxFighters)
        {
            cpu::optionsResetSlot(ref.playerNo);
        }
    }

    void putCpuStandby(const game::FighterRef* refs, int n, bool want, const StageGeometry& geom,
                       bool keepPrimaryCam, bool placeOnStage)
    {
        float cx = geom.floor.valid ? 0.5f * (geom.floor.leftX + geom.floor.rightX) : 0.0f;
        float fy = geom.floor.valid ? geom.floor.centerY : 0.0f;
        // Park strictly above camera frustum (below top blastzone) so
        // Fighter::processFixCamera never re-enables cursors; setWhole(0)
        // suppresses the off-screen magnifying loupe at 0x8083AA88.
        float py = geom.blast.valid ? (geom.blast.top - 12.0f) : (fy + 140.0f);

        for (int i = 0; i < n; i++)
        {
            if (!refs[i].cpu)
            {
                continue;
            }
            for (int k = 0; k < 2; k++)
            {
                Fighter* f = pairFighter(refs[i], k);
                const soModuleEnumeration* m = f != NULL ? game::fighterModules(f) : NULL;
                if (m == NULL)
                {
                    continue;
                }
                if (game::isRam(m->m_cameraModule))
                {
                    // When a spatial-target drill drives the primary CPU's native
                    // cmSubject smoothly, leave k == 0 camera enabled (partner k == 1
                    // always stays disabled).
                    if (!want || !keepPrimaryCam || k != 0)
                    {
                        m->m_cameraModule->setEnableCamera(!want, -1);
                    }
                }
                if (game::isRam(m->m_visibilityModule))
                {
                    m->m_visibilityModule->setWhole(want ? 0 : 1);
                }
                // Never turn cursors on for Nana partner (k == 1 on restore).
                if (want || k == 0)
                {
                    f->setCursor(!want);
                    f->setNameCursor(!want);
                }
                if (game::isRam(m->m_collisionHitModule))
                {
                    if (want)
                    {
                        m->m_collisionHitModule->setXluGlobal(0);
                    }
                    else
                    {
                        m->m_collisionHitModule->cancelXluGlobal(0);
                        m->m_collisionHitModule->resetStatusGlobal(0);
                    }
                    m->m_collisionHitModule->setCheckCatch(!want, 0);
                }
                if (want)
                {
                    if (game::isRam(m->m_groundModule))
                    {
                        m->m_groundModule->setCorrect(soGroundShapeImpl::Correct_None, 0);
                    }
                    cpu::clearKnockback(f);
                    cpu::placeAt(f, cx, py);
                }
                if (k == 0)
                {
                    extra2OlimarWarp(f, game::kOlimarFlagStandby | (want ? game::kOlimarFlagAirborne : 0u));
                }
            }
            if (want)
            {
                ui::hidePlayerDamageHud(refs[i].playerNo);
            }
            else if (placeOnStage)
            {
                game::FighterState cpuFs;
                if (!game::readState(refs[i], cpuFs)
                    || (cpuFs.status != game::kStatusDead && cpuFs.status != game::kStatusStandby))
                {
                    placeCpuStanding(refs[i], cx + 16.0f, fy, -1.0f, true);
                }
            }
        }
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif
}
}
