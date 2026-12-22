#pragma once

#include <types.h>

#include "extra/net_alloc.h"

// Pure host-testable stage geometry structures and sampling helpers (zero
// Brawl headers).
namespace tm {
namespace extra {
    struct BlastZones {
        float left;
        float right;
        float top;
        float bottom;
        bool valid;
    };

    struct StageFloor {
        float leftX;
        float rightX;
        float leftY;
        float rightY;
        float centerY;
        bool valid;
    };

    struct LedgeInfo {
        float x;
        float y;
        float dir; // +1 for left ledge (faces right into stage), -1 for right ledge
    };

    enum { kMaxStagePlatforms = 4 };

    struct StagePlatform {
        float leftX;
        float rightX;
        float y;
        bool valid;
    };

    struct StageGeometry {
        BlastZones blast;
        StageFloor floor;
        LedgeInfo leftLedge;
        LedgeInfo rightLedge;
        bool hasLedges;
        bool hasLedge[2];     // 0 = left ledge valid, 1 = right ledge valid
        bool hasWall[2];      // 0 = left ledge wall, 1 = right ledge wall
        float wallBottomY[2]; // lowest sampled wall Y below ledge (valid when hasWall[s])
        float wallXAtMid[2];  // sampled wall X near ledge.y - 16 (fallback ledge.x)
        StagePlatform platforms[kMaxStagePlatforms];
        int platformCount;
    };

    struct StageCliffCandidate {
        float x;
        float y;
        u8 side; // 0 = left ledge (hangL, dir +1), 1 = right ledge (hangR, dir -1)
    };

    // Per-side ledge validity helper. Treats legacy zero-initialized hasLedge[0..1]
    // with hasLedges == true as both sides valid.
    inline bool stageHasLedgeSide(const StageGeometry& g, int side)
    {
        int s = (side == 0) ? 0 : 1;
        return g.hasLedges && (g.hasLedge[s] || (!g.hasLedge[0] && !g.hasLedge[1]));
    }

    // Interpolated stage wall X at vertical height y below ledge (side: 0 = left, 1 = right).
    inline float stageWallXAt(const StageGeometry& g, int side, float y)
    {
        int s = (side == 0) ? 0 : 1;
        const LedgeInfo& ledge = (s == 0) ? g.leftLedge : g.rightLedge;
        if (!g.hasWall[s])
        {
            return ledge.x;
        }
        float dy = ledge.y - y;
        if (dy <= 0.0f)
        {
            return ledge.x;
        }
        float t = dy * (1.0f / 16.0f);
        if (t > 1.75f)
        {
            t = 1.75f;
        }
        return ledge.x + (g.wallXAtMid[s] - ledge.x) * t;
    }

    enum {
        kPlatSlotLeft = 0,
        kPlatSlotRight = 1,
        kPlatSlotTop = 2,
        kPlatSlotRandom = 3
    };

    inline bool isOffstageGeom(const StageGeometry& g, float x, float y, float margin = 0.0f)
    {
        if (!g.floor.valid)
        {
            return false;
        }
        return x < g.floor.leftX - margin || x > g.floor.rightX + margin || y < g.floor.centerY - 2.0f;
    }

    // Unified stage surface predicate shared by P+ Recovery and Combo/Edgeguard resets:
    // true when (x, y) is supported on the main floor (with +/- lipMargin tolerance for
    // cliff-lip landings) OR on any live stage platform (including overhanging platforms).
    inline bool isOnStageSurface(const StageGeometry& g, float x, float y, bool air, float lipMargin = 2.5f)
    {
        if (air || !g.floor.valid)
        {
            return false;
        }
        if (x >= g.floor.leftX - lipMargin && x <= g.floor.rightX + lipMargin && y >= g.floor.centerY - 12.0f)
        {
            return true;
        }
        int pc = g.platformCount < kMaxStagePlatforms ? g.platformCount : kMaxStagePlatforms;
        for (int i = 0; i < pc; i++)
        {
            const StagePlatform& pl = g.platforms[i];
            if (pl.valid && x >= pl.leftX - 1.5f && x <= pl.rightX + 1.5f
                && y >= pl.y - 3.0f && y <= pl.y + 6.0f)
            {
                return true;
            }
        }
        return false;
    }

#if defined(__MWERKS__) && !defined(TM_STAGE_GEOM_IMPL)
    float stageLowestFloorY(const StageGeometry& g);
    u32 geomNextRng(u32& state);
    float geomRand01(u32& state);
    void resolveStageLedgesFromCliffs(const StageCliffCandidate* cands, int count, bool collScanOk,
                                      const BlastZones& blast, const StageFloor& floor,
                                      bool rayLeftValid, bool rayRightValid, StageGeometry& g);
    bool nearestLedge(const StageGeometry& g, float x, float y, LedgeInfo& out);
    bool sampleSafeCandidate(const StageGeometry& g, u32& rng, bool onGround, float& outX, float& outY);
    bool sampleOffstageMode(const StageGeometry& g, int sideChoice, u8 mode, u32& rng, float& outX, float& outY);
    bool sampleRecoveryCandidate(const StageGeometry& g, u32& rng, float& outX, float& outY, int sideChoice = 2);
    void computePlaceCpuTargets(float hmnX, float hmnY, float hmnLr, bool hmnAir, const StageGeometry& g,
                                float& outX, float& outY, float& outCpuLr, float& outPartnerX);
#else
#ifdef __MWERKS__
#define TM_GEOM_FN
#pragma force_active on
#else
#define TM_GEOM_FN inline
#endif
    TM_GEOM_FN float stageLowestFloorY(const StageGeometry& g)
    {
        float refY = g.floor.centerY;
        if (stageHasLedgeSide(g, 0))
        {
            refY = minf(refY, g.leftLedge.y);
        }
        if (stageHasLedgeSide(g, 1))
        {
            refY = minf(refY, g.rightLedge.y);
        }
        return refY;
    }

    // Resolves per-side stage ledges from live grCollisionLine cliff candidates,
    // rejecting wall-top caps outside the playable blast zones and picking the
    // cliff nearest each main floor edge when multiple islands exist. Falls back
    // to ray-probe edges ONLY when collScanOk is false and the edge was not
    // blocked by a wall or blast-zone clamp.
    TM_GEOM_FN void resolveStageLedgesFromCliffs(const StageCliffCandidate* cands, int count, bool collScanOk,
                                                 const BlastZones& blast, const StageFloor& floor,
                                                 bool rayLeftValid, bool rayRightValid, StageGeometry& g)
    {
        g.hasLedge[0] = false;
        g.hasLedge[1] = false;
        g.hasLedges = false;
        g.leftLedge.x = floor.leftX;
        g.leftLedge.y = floor.leftY;
        g.leftLedge.dir = 1.0f;
        g.rightLedge.x = floor.rightX;
        g.rightLedge.y = floor.rightY;
        g.rightLedge.dir = -1.0f;

        if (collScanOk)
        {
            float bestScore[2] = {1e30f, 1e30f};
            for (int i = 0; i < count; i++)
            {
                const StageCliffCandidate& c = cands[i];
                if (c.side > 1u || !math::inCoordRange(c.x) || !math::inCoordRange(c.y))
                {
                    continue;
                }
                if (blast.valid
                    && (c.x <= blast.left + 8.0f || c.x >= blast.right - 8.0f
                        || c.y <= blast.bottom + 8.0f || c.y >= blast.top - 8.0f))
                {
                    continue;
                }
                int s = static_cast<int>(c.side);
                float score = 0.0f;
                if (floor.valid)
                {
                    float rx = (s == 0) ? floor.leftX : floor.rightX;
                    float ry = (s == 0) ? floor.leftY : floor.rightY;
                    float dx = c.x - rx;
                    float dy = c.y - ry;
                    score = dx * dx + dy * dy;
                }
                else
                {
                    score = (s == 0) ? c.x : -c.x;
                }
                if (!g.hasLedge[s] || score < bestScore[s])
                {
                    bestScore[s] = score;
                    g.hasLedge[s] = true;
                    LedgeInfo& dst = (s == 0) ? g.leftLedge : g.rightLedge;
                    dst.x = c.x;
                    dst.y = c.y;
                    dst.dir = (s == 0) ? 1.0f : -1.0f;
                }
            }
        }
        else if (floor.valid)
        {
            g.hasLedge[0] = rayLeftValid;
            g.hasLedge[1] = rayRightValid;
        }
        g.hasLedges = g.hasLedge[0] || g.hasLedge[1];
    }

    TM_GEOM_FN u32 geomNextRng(u32& state)
    {
        u32 x = state != 0 ? state : 0x6D2B79F5u;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        state = x;
        return x;
    }

    TM_GEOM_FN float geomRand01(u32& state)
    {
        return static_cast<float>(geomNextRng(state) & 0x00FFFFFFu) / 16777216.0f;
    }

#ifdef __MWERKS__
#pragma force_active reset
#endif
    static inline float geomRandRange(u32& state, float lo, float hi)
    {
        return lo + geomRand01(state) * (hi - lo);
    }
#ifdef __MWERKS__
#pragma force_active on
#endif

    TM_GEOM_FN bool nearestLedge(const StageGeometry& g, float x, float y, LedgeInfo& out)
    {
        bool hasL = stageHasLedgeSide(g, 0);
        bool hasR = stageHasLedgeSide(g, 1);
        if (!hasL && !hasR)
        {
            return false;
        }
        if (hasL && !hasR)
        {
            out = g.leftLedge;
            return true;
        }
        if (hasR && !hasL)
        {
            out = g.rightLedge;
            return true;
        }
        float dlx = g.leftLedge.x - x;
        float dly = g.leftLedge.y - y;
        float drx = g.rightLedge.x - x;
        float dry = g.rightLedge.y - y;
        float dl2 = dlx * dlx + dly * dly;
        float dr2 = drx * drx + dry * dry;
        out = dl2 <= dr2 ? g.leftLedge : g.rightLedge;
        return true;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static bool geomStageOk(const StageGeometry& g, bool needLedges)
    {
        if (!g.floor.valid || !g.blast.valid
            || !math::inCoordRange(g.blast.left) || !math::inCoordRange(g.blast.right) || !(g.blast.right > g.blast.left)
            || !math::inCoordRange(g.blast.bottom) || !math::inCoordRange(g.blast.top) || !(g.blast.top > g.blast.bottom))
        {
            return false;
        }
        if (!needLedges)
        {
            return math::inCoordRange(g.floor.leftX) && math::inCoordRange(g.floor.rightX)
                   && g.floor.rightX > g.floor.leftX && math::inCoordRange(g.floor.centerY);
        }
        bool hasL = stageHasLedgeSide(g, 0);
        bool hasR = stageHasLedgeSide(g, 1);
        if (!hasL && !hasR)
        {
            return false;
        }
        if (hasL && (!math::inCoordRange(g.leftLedge.x) || !math::inCoordRange(g.leftLedge.y)))
        {
            return false;
        }
        if (hasR && (!math::inCoordRange(g.rightLedge.x) || !math::inCoordRange(g.rightLedge.y)))
        {
            return false;
        }
        return true;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // Generates one candidate point inside the live stage's floor and blast
    // zones (never hardcoded to any single stage). Callers on the console
    // verify the point with downward and upward stRayCheck calls.
    TM_GEOM_FN bool sampleSafeCandidate(const StageGeometry& g, u32& rng, bool onGround, float& outX, float& outY)
    {
        if (!geomStageOk(g, false))
        {
            return false;
        }
        float loX = onGround ? (g.floor.leftX + 10.0f) : maxf(g.blast.left + 25.0f, g.floor.leftX - 30.0f);
        float hiX = onGround ? (g.floor.rightX - 10.0f) : minf(g.blast.right - 25.0f, g.floor.rightX + 30.0f);
        if (hiX <= loX)
        {
            loX = g.floor.leftX;
            hiX = g.floor.rightX;
        }
        outX = geomRandRange(rng, loX, hiX);
        if (onGround)
        {
            outY = minf(g.floor.centerY + 45.0f, g.blast.top - 4.0f);
            return true;
        }
        float loY = maxf(g.blast.bottom + 35.0f, g.floor.centerY + 8.0f);
        float hiY = minf(g.blast.top - 30.0f, g.floor.centerY + 75.0f);
        if (hiY <= loY)
        {
            loY = g.blast.bottom + (g.blast.top - g.blast.bottom) * 0.25f;
            hiY = g.blast.bottom + (g.blast.top - g.blast.bottom) * 0.75f;
        }
        outY = clampf(geomRandRange(rng, loY, hiY), g.blast.bottom, g.blast.top);
        return true;
    }

    // Shared offstage box sampler relative to the live stage's ledges & blast zones.
    // mode: 0 = Recovery, 1 = Edgeguard Mid, 2 = Edgeguard Deep, 3 = Edgeguard High.
    TM_GEOM_FN bool sampleOffstageMode(const StageGeometry& g, int sideChoice, u8 mode, u32& rng, float& outX,
                                       float& outY)
    {
        if (!geomStageOk(g, true))
        {
            return false;
        }
        static const float kBoxes[4][4] = {
            {25.0f, 80.0f, -42.0f, 30.0f},
            {32.0f, 50.0f, -18.0f, 6.0f},
            {48.0f, 74.0f, -44.0f, -16.0f},
            {28.0f, 52.0f, 18.0f, 44.0f}
        };
        const float* b = kBoxes[mode < 4 ? mode : 0];
        float pad = mode == 0 ? 28.0f : 26.0f;
        float loFrac = mode == 0 ? 0.50f : 0.75f;
        bool hasL = stageHasLedgeSide(g, 0);
        bool hasR = stageHasLedgeSide(g, 1);
        bool rightSide = (hasL && hasR) ? (sideChoice < 2 ? (sideChoice == 0) : ((geomNextRng(rng) & 1u) != 0))
                                        : hasR;
        const LedgeInfo& ledge = rightSide ? g.rightLedge : g.leftLedge;
        float outward = rightSide ? 1.0f : -1.0f;
        float availOut = rightSide ? (g.blast.right - ledge.x - pad) : (ledge.x - g.blast.left - pad);
        if (availOut >= 4.0f)
        {
            float hiD = minf(b[1], availOut);
            float loD = minf(b[0], hiD * loFrac);
            outX = ledge.x + outward * geomRandRange(rng, loD, hiD);
        }
        else
        {
            float minX = g.blast.left + pad;
            float maxX = g.blast.right - pad;
            outX = minX <= maxX ? clampf(ledge.x + outward * availOut, minX, maxX) : ledge.x;
        }

        float loY = maxf(g.blast.bottom + 38.0f, ledge.y + b[2]);
        float hiY = minf(g.blast.top - 32.0f, ledge.y + b[3]);
        if (hiY <= loY)
        {
            loY = g.blast.bottom + (g.blast.top - g.blast.bottom) * 0.25f;
            hiY = g.blast.bottom + (g.blast.top - g.blast.bottom) * 0.75f;
        }
        outY = clampf(geomRandRange(rng, loY, hiY), g.blast.bottom, g.blast.top);
        return true;
    }

    // Generates an offstage recovery-practice spawn point relative to the live
    // stage's ledges and blast zones. sideChoice: 0 = Right, 1 = Left, 2 = Random.
    TM_GEOM_FN bool sampleRecoveryCandidate(const StageGeometry& g, u32& rng, float& outX, float& outY,
                                            int sideChoice = 2)
    {
        return sampleOffstageMode(g, sideChoice, 0, rng, outX, outY);
    }

    // Computes grounded Place CPU coordinates ~13 units in front of P1 (on P1's
    // current platform if grounded there, otherwise on the main stage floor),
    // flipping inward near ledges so CPU never stacks on top of P1, facing P1,
    // and placing an Ice Climbers partner ~6 units behind Popo on the same surface.
    TM_GEOM_FN void computePlaceCpuTargets(float hmnX, float hmnY, float hmnLr, bool hmnAir, const StageGeometry& g,
                                           float& outX, float& outY, float& outCpuLr, float& outPartnerX)
    {
        float lr = hmnLr < 0.0f ? -1.0f : 1.0f;
        float lo = -62.0f;
        float hi = 62.0f;
        float targetY = hmnY;
        if (g.floor.valid)
        {
            bool onPlat = false;
            if (!hmnAir && hmnY > g.floor.centerY + 2.0f)
            {
                int pn = g.platformCount > kMaxStagePlatforms ? kMaxStagePlatforms : g.platformCount;
                for (int pi = 0; pi < pn; pi++)
                {
                    const StagePlatform& plat = g.platforms[pi];
                    if (!plat.valid)
                    {
                        continue;
                    }
                    float dy = hmnY - plat.y;
                    if (dy < 0.0f) dy = -dy;
                    if (dy <= 4.0f && hmnX >= plat.leftX - 2.0f && hmnX <= plat.rightX + 2.0f)
                    {
                        lo = plat.leftX + 2.0f;
                        hi = plat.rightX - 2.0f;
                        targetY = plat.y;
                        onPlat = true;
                        break;
                    }
                }
            }
            if (!onPlat)
            {
                lo = g.floor.leftX + 6.0f;
                hi = g.floor.rightX - 6.0f;
                targetY = g.floor.centerY;
            }
        }
        float desiredX = hmnX + lr * 13.0f;
        float targetX = lo <= hi ? clampf(desiredX, lo, hi) : (0.5f * (lo + hi));
        if (lo <= hi && (hi - lo) >= 12.0f)
        {
            float sep = targetX - hmnX;
            if (sep < 0.0f) sep = -sep;
            if (sep < 5.0f)
            {
                targetX = clampf(hmnX - lr * 13.0f, lo, hi);
            }
        }
        float cpuLr = (targetX > hmnX + 0.01f) ? -1.0f : ((targetX < hmnX - 0.01f) ? 1.0f : -lr);
        float partnerX = lo <= hi ? clampf(targetX - cpuLr * 6.0f, lo, hi) : targetX;
        outX = targetX;
        outY = targetY;
        outCpuLr = cpuLr;
        outPartnerX = partnerX;
    }
#undef TM_GEOM_FN
#ifdef __MWERKS__
#pragma force_active reset
#endif
#endif

    // Scenario-only platform & edgeguard helpers (instantiated only in extra_scen
    // and host tests, keeping core extra RAM headroom free).
    inline void classifyPlatforms(const StageGeometry& g, int slotIdx[3])
    {
        slotIdx[0] = slotIdx[1] = slotIdx[2] = -1;
        int n = g.platformCount;
        if (n <= 0)
        {
            return;
        }
        if (n > kMaxStagePlatforms)
        {
            n = kMaxStagePlatforms;
        }
        float floorMid = g.floor.valid ? 0.5f * (g.floor.leftX + g.floor.rightX) : 0.0f;
        for (int i = 0; i < n; i++)
        {
            const StagePlatform& p = g.platforms[i];
            if (!p.valid || p.rightX <= p.leftX + 4.0f)
            {
                continue;
            }
            float mid = 0.5f * (p.leftX + p.rightX);
            if (mid < floorMid - 4.0f)
            {
                if (slotIdx[kPlatSlotLeft] < 0 || p.y < g.platforms[slotIdx[kPlatSlotLeft]].y)
                {
                    slotIdx[kPlatSlotLeft] = i;
                }
            }
            else if (mid > floorMid + 4.0f)
            {
                if (slotIdx[kPlatSlotRight] < 0 || p.y < g.platforms[slotIdx[kPlatSlotRight]].y)
                {
                    slotIdx[kPlatSlotRight] = i;
                }
            }
        }
        for (int i = 0; i < n; i++)
        {
            const StagePlatform& p = g.platforms[i];
            if (!p.valid || p.rightX <= p.leftX + 4.0f || i == slotIdx[kPlatSlotLeft] || i == slotIdx[kPlatSlotRight])
            {
                continue;
            }
            if (slotIdx[kPlatSlotTop] < 0 || p.y > g.platforms[slotIdx[kPlatSlotTop]].y)
            {
                slotIdx[kPlatSlotTop] = i;
            }
        }
    }

    inline bool selectPlatformBySlot(const StageGeometry& g, u8 slot, u32& rng, StagePlatform& out,
                                     u8* outActualSlot = NULL)
    {
        int idx[3];
        classifyPlatforms(g, idx);
        u8 availSlots[3];
        int availCount = 0;
        for (int s = 0; s < 3; s++)
        {
            if (idx[s] >= 0)
            {
                availSlots[availCount++] = static_cast<u8>(s);
            }
        }
        if (availCount == 0)
        {
            return false;
        }
        u8 chosenSlot = availSlots[0];
        if (slot == kPlatSlotRandom)
        {
            chosenSlot = availSlots[geomNextRng(rng) % static_cast<u32>(availCount)];
        }
        else if (slot < 3 && idx[slot] >= 0)
        {
            chosenSlot = slot;
        }
        out = g.platforms[idx[chosenSlot]];
        if (outActualSlot != NULL)
        {
            *outActualSlot = chosenSlot;
        }
        return true;
    }

    inline int sortPlatformsLowestLeftToRight(const StageGeometry& g, StagePlatform out[kMaxStagePlatforms])
    {
        int n = g.platformCount;
        if (n > kMaxStagePlatforms) n = kMaxStagePlatforms;
        int count = 0;
        for (int i = 0; i < n; i++)
        {
            const StagePlatform& p = g.platforms[i];
            if (p.valid && p.rightX > p.leftX + 4.0f) out[count++] = p;
        }
        for (int i = 0; i < count; i++)
        {
            for (int j = i + 1; j < count; j++)
            {
                float dy = out[i].y - out[j].y;
                if (dy > 2.0f || (dy >= -2.0f && (out[i].leftX + out[i].rightX) > (out[j].leftX + out[j].rightX)))
                {
                    StagePlatform tmp = out[i];
                    out[i] = out[j];
                    out[j] = tmp;
                }
            }
        }
        return count;
    }

    inline bool selectPlatform(const StageGeometry& g, bool preferLeft, StagePlatform& out)
    {
        StagePlatform sorted[kMaxStagePlatforms];
        int count = sortPlatformsLowestLeftToRight(g, sorted);
        if (count <= 0)
        {
            return false;
        }
        float floorMid = g.floor.valid ? 0.5f * (g.floor.leftX + g.floor.rightX) : 0.0f;
        for (int i = 0; i < count; i++)
        {
            float mid = 0.5f * (sorted[i].leftX + sorted[i].rightX);
            if (preferLeft ? (mid <= floorMid + 2.0f) : (mid >= floorMid - 2.0f))
            {
                out = sorted[i];
                return true;
            }
        }
        out = sorted[0];
        return true;
    }

    inline bool sampleEdgeguardSpawn(const StageGeometry& g, u8 distMode, int sideChoice, u32& rng, float& outX,
                                     float& outY)
    {
        u8 mode = distMode >= 3 ? static_cast<u8>(geomNextRng(rng) % 3u) : distMode;
        return sampleOffstageMode(g, sideChoice, static_cast<u8>(mode + 1), rng, outX, outY);
    }
}
}
