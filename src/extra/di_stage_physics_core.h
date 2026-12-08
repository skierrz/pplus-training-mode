#pragma once

#include <string.h>
#include <types.h>

#include "extra/stage_options_logic.h"
#include "shared/math_util.h"

// Compact pure C++03 stage-aware DI trajectory physics core (zero Brawl/GX
// headers, zero allocations, zero libm dependencies).
// Covers three verified Project+ 3.2.1b trajectory upgrades for di_display.cpp:
//   1. Dream Land Whispy wind integration (STDT[20] + st_dreamland64_ht.rel)
//   2. Moving-platform swept landing intersection (Smashville & FoD)
//   3. Slope & corner multi-bounce reflection (capped at 4 bounces by default)
namespace tm {
namespace extra {
    enum { kDiExtDefaultMaxBounces = 4, kDiExtHardMaxBounces = 8 };
    enum DiMovingPlatMode { kDiPlatStatic = 0, kDiPlatLinear = 1, kDiPlatOscillate = 2 };

    static const float kDiStagePi = 3.14159265f;
    static const float kDiStageTwoPi = 6.28318530f;
    static const float kDiStageDecay = 0.051f;
    static const float kDiStageReflectSpeed = 1.0f;
    static const float kDiStageReflectRestitution = 0.8f;
    static const float kDiStageSkinEps = 0.01f;
    static const float kDiStagePlatEps = 0.05f;
    static const float kDiStagePlatEdgeEps = 0.02f;

    // Whispy wind unit direction components for 10 deg (+X) / 170 deg (-X)
    // (st_dreamland64_ht.rel sec[4] +0x70/+0x74, STDT[20] +0x38 force = 0.07).
    static const float kDiWhispyCos10 = 0.98480775f;
    static const float kDiWhispySin10 = 0.17364818f;
    static const float kDiWhispyDefaultDecay = 0.05f;

    // ---- Portable C++03 math helpers (reusing shared/math_util.h) ----------

    inline float diStageSanitize(float v, float fallback = 0.0f) { return math::isFinitef(v) ? v : fallback; }

    inline float diStageSqrt(float v)
    {
        if (!(v > 0.0f) || !math::isFinitef(v)) return 0.0f;
        float x = v, scale = 1.0f;
        int guard = 0;
        while (x > 4.0f && guard < 64) { x *= 0.25f; scale *= 2.0f; guard++; }
        while (x < 0.25f && guard < 128) { x *= 4.0f; scale *= 0.5f; guard++; }
        float g = 0.5f * (x + 1.0f);
        for (int i = 0; i < 5; i++) g = 0.5f * (g + x / g);
        return g * scale;
    }

    inline float diStageNormalize2(float& x, float& y)
    {
        if (!math::isFinitef(x) || !math::isFinitef(y)) { x = 0.0f; y = 0.0f; return 0.0f; }
        float len = diStageSqrt(x * x + y * y);
        if (len <= 1.0e-6f) { x = 0.0f; y = 0.0f; return 0.0f; }
        float inv = 1.0f / len;
        x *= inv;
        y *= inv;
        return len;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    inline void diStageSinCos(float rad, float& outSin, float& outCos)
    {
        if (!math::isFinitef(rad) || rad > 1.0e6f || rad < -1.0e6f) { outSin = 0.0f; outCos = 1.0f; return; }
        float turns = rad * (1.0f / kDiStageTwoPi);
        float u = turns - static_cast<float>(static_cast<s32>(turns));
        if (u < 0.0f) u += 1.0f;
        if (u >= 1.0f) u -= 1.0f;

        float theta = (u <= 0.25f) ? (u * kDiStageTwoPi)
                                   : ((u <= 0.75f) ? ((0.5f - u) * kDiStageTwoPi) : ((u - 1.0f) * kDiStageTwoPi));
        float cosSign = (u > 0.25f && u <= 0.75f) ? -1.0f : 1.0f;
        float x2 = theta * theta;
        outSin = theta * (1.0f - x2 * (1.0f / 6.0f)
                                     * (1.0f - x2 * (1.0f / 20.0f)
                                                   * (1.0f - x2 * (1.0f / 42.0f) * (1.0f - x2 * (1.0f / 72.0f)))));
        outCos = cosSign * (1.0f - x2 * 0.5f
                                       * (1.0f - x2 * (1.0f / 12.0f)
                                                     * (1.0f - x2 * (1.0f / 30.0f) * (1.0f - x2 * (1.0f / 56.0f)))));
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // ---- 1. Dream Land Whispy Wind Integration -----------------------------

    struct DiWhispyWind {
        u8 state;        // Live grDxGreensWhispy state (+0x15C)
        bool hazardOff;  // True when Dream Land Hazards OFF (STDT[21], 0 wind)
        bool useBounds;  // Enforce STDT[20] [0, +-76] x [-10, 40] box
        u8 pad;
        float originX, originY;
        float maxSpeedX; // Cap on |wx| (default kWhispyWindMaxSpeed = 1.8)
        float decay;     // Per-frame decay outside active wind (default 0.05)
    };

    inline void initDiWhispyWind(DiWhispyWind& w, u8 state = kWhispyStateWait0, bool hazardOff = false)
    {
        w.state = state;
        w.hazardOff = hazardOff;
        w.useBounds = true;
        w.pad = 0;
        w.originX = 0.0f;
        w.originY = 0.0f;
        w.maxSpeedX = kWhispyWindMaxSpeed;
        w.decay = kDiWhispyDefaultDecay;
    }

    // Pure P+ 3.2.1b Whispy wind acceleration per flight frame from live state.
    // Returns false and (0, 0) when idle, in prep/end/shake, or Hazards OFF.
    inline bool diWhispyWindAccel(u8 whispyState, bool hazardOff, float& outAx, float& outAy)
    {
        if (!hazardOff && (whispyState == kWhispyStateBlowRight || whispyState == kWhispyStateBlowLeft))
        {
            float sgn = (whispyState == kWhispyStateBlowRight) ? 1.0f : -1.0f;
            outAx = sgn * kWhispyWindForce * kDiWhispyCos10;
            outAy = kWhispyWindForce * kDiWhispySin10;
            return true;
        }
        outAx = 0.0f;
        outAy = 0.0f;
        return false;
    }

    inline float diWhispyWindAccelX(u8 whispyState, bool hazardOff)
    {
        float ax = 0.0f, ay = 0.0f;
        diWhispyWindAccel(whispyState, hazardOff, ax, ay);
        return ax;
    }

    inline bool diWhispyInBounds(const DiWhispyWind& w, float x, float y)
    {
        if (!math::isFinitef(x) || !math::isFinitef(y)) return false;
        if (!w.useBounds) return true;
        float ox = diStageSanitize(w.originX), oy = diStageSanitize(w.originY);
        if (y < oy + kWhispyWindMinY || y > oy + kWhispyWindMaxY) return false;
        if (w.state == kWhispyStateBlowRight) return x >= ox && x <= ox + kWhispyWindSpanX;
        if (w.state == kWhispyStateBlowLeft) return x >= ox - kWhispyWindSpanX && x <= ox;
        return false;
    }

    // Advances accumulated horizontal wind velocity wx for one flight frame.
    inline bool diStepWhispyWindX(const DiWhispyWind& w, float x, float y, float& wx)
    {
        wx = diStageSanitize(wx);
        if (w.hazardOff) { wx = 0.0f; return false; }
        float ax = diWhispyWindAccelX(w.state, false);
        if (ax != 0.0f && diWhispyInBounds(w, x, y))
        {
            wx += ax;
            float cap = diStageSanitize(w.maxSpeedX);
            if (cap > 0.0f) wx = math::clampf(wx, -cap, cap);
            return true;
        }
        float dec = math::maxf(0.0f, diStageSanitize(w.decay, kDiWhispyDefaultDecay));
        if (wx != 0.0f && dec > 0.0f) wx = wx > dec ? (wx - dec) : (wx < -dec ? (wx + dec) : 0.0f);
        return false;
    }

    // ---- 2. Moving Platform Swept Landing (Smashville & FoD) ---------------

    struct DiMovingPlat {
        u8 mode;            // DiMovingPlatMode
        bool passThrough, active, useTarget, disableBelowY;
        u8 pad[3];
        float centerX, centerY, halfWidth;
        float velX, velY;
        float ampX, ampY, periodFrames, phaseFrames;
        float targetX, targetY, minActiveY;
    };

    struct DiPlatPose { float x0, x1, y, vx, vy; bool active; u8 pad[3]; };
    struct DiPlatHit { float u, exactTime, x, y, leftX, rightX, platVx, platVy; };

    inline void initDiMovingPlat(DiMovingPlat& p)
    {
        memset(&p, 0, sizeof(p));
        p.mode = kDiPlatStatic;
        p.passThrough = true;
    }

    // Smashville platform (STGSMASHVILLE_00_MORNING.pac 1200f cycle, COLL width 42.19u).
    inline DiMovingPlat makeSmashvillePlat(bool hazardOff, float phaseFrames, bool frozen = false)
    {
        DiMovingPlat p;
        initDiMovingPlat(p);
        p.mode = frozen ? static_cast<u8>(kDiPlatStatic) : static_cast<u8>(kDiPlatOscillate);
        p.active = true;
        p.centerX = hazardOff ? 0.0f : 1.585f;
        p.centerY = 28.86f;
        p.halfWidth = 21.1f;
        p.ampX = hazardOff ? 68.0f : 104.15f;
        p.periodFrames = 1200.0f;
        p.phaseFrames = phaseFrames;
        if (frozen)
        {
            float sn = 0.0f, cs = 1.0f;
            diStageSinCos(kDiStageTwoPi * (phaseFrames / 1200.0f), sn, cs);
            p.centerX += p.ampX * cs;
            p.ampX = 0.0f;
        }
        return p;
    }

    // Fountain of Dreams side platform (STGFOUNTAINOFDREAMS.pac COLL [-19, +19]).
    inline DiMovingPlat makeFodPlat(bool rightSide, float startY, float targetY, float speedPerFrame)
    {
        DiMovingPlat p;
        initDiMovingPlat(p);
        float spd = math::absf(diStageSanitize(speedPerFrame));
        p.mode = (spd > 0.0f && startY != targetY) ? static_cast<u8>(kDiPlatLinear) : static_cast<u8>(kDiPlatStatic);
        p.active = true;
        p.useTarget = true;
        p.disableBelowY = true;
        p.minActiveY = 0.0f;
        p.centerX = rightSide ? 36.5f : -36.5f;
        p.centerY = diStageSanitize(startY);
        p.halfWidth = 19.0f;
        p.velY = (targetY > startY) ? spd : ((targetY < startY) ? -spd : 0.0f);
        p.targetX = p.centerX;
        p.targetY = diStageSanitize(targetY);
        return p;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    inline bool evalMovingPlat(const DiMovingPlat& p, float t, DiPlatPose& out)
    {
        memset(&out, 0, sizeof(out));
        if (!p.active || !math::isFinitef(t) || !(p.halfWidth > 1.0e-4f)
            || !math::isFinitef(p.centerX) || !math::isFinitef(p.centerY))
        {
            return false;
        }
        float cx = p.centerX, cy = p.centerY, vx = 0.0f, vy = 0.0f;
        if (p.mode == kDiPlatLinear)
        {
            vx = diStageSanitize(p.velX);
            vy = diStageSanitize(p.velY);
            cx += vx * t;
            cy += vy * t;
            if (p.useTarget)
            {
                if ((vx > 0.0f && cx >= p.targetX) || (vx < 0.0f && cx <= p.targetX)) { cx = p.targetX; vx = 0.0f; }
                if ((vy > 0.0f && cy >= p.targetY) || (vy < 0.0f && cy <= p.targetY)) { cy = p.targetY; vy = 0.0f; }
            }
        }
        else if (p.mode == kDiPlatOscillate && p.periodFrames > 1.0e-4f)
        {
            float ax = diStageSanitize(p.ampX), ay = diStageSanitize(p.ampY);
            if (ax != 0.0f || ay != 0.0f)
            {
                float w = kDiStageTwoPi / p.periodFrames;
                float sn = 0.0f, cs = 1.0f;
                diStageSinCos(w * (t + diStageSanitize(p.phaseFrames)), sn, cs);
                cx += ax * cs; cy += ay * cs;
                vx = -ax * w * sn; vy = -ay * w * sn;
            }
        }
        if (p.disableBelowY && cy < p.minActiveY) return false;
        out.x0 = cx - p.halfWidth; out.x1 = cx + p.halfWidth;
        out.y = cy; out.vx = vx; out.vy = vy; out.active = true;
        return true;
    }

    // Swept top-surface landing intersection over [tStart, tEnd].
    // Reduces cleanly to static landing when platform velocity is 0.
    inline bool intersectSweptMovingPlat(const DiMovingPlat& p, float tStart, float tEnd, float fx0, float fy0,
                                         float fx1, float fy1, DiPlatHit& outHit)
    {
        if (!math::isFinitef(tStart) || !math::isFinitef(tEnd) || !math::isFinitef(fx0) || !math::isFinitef(fy0)
            || !math::isFinitef(fx1) || !math::isFinitef(fy1))
        {
            return false;
        }
        float fdy = fy1 - fy0;
        if (p.passThrough && fdy > 1.0e-5f) return false;

        DiPlatPose s0, s1;
        bool a0 = evalMovingPlat(p, tStart, s0), a1 = evalMovingPlat(p, tEnd, s1);
        if (!a0 && !a1) return false;
        if (!a0) s0 = s1;
        else if (!a1) s1 = s0;

        float h0 = fy0 - s0.y, h1 = fy1 - s1.y, dh = h1 - h0;
        if (h0 < -kDiStagePlatEps || h1 > kDiStagePlatEps || dh >= -1.0e-6f) return false;

        float u = math::clampf(h0 / (-dh), 0.0f, 1.0f);
        float dt = tEnd - tStart;
        DiPlatPose sU;
        for (int iter = 0; iter < 2; iter++)
        {
            if (!evalMovingPlat(p, tStart + u * dt, sU)) return false;
            float err = (fy0 + u * fdy) - sU.y;
            if (math::absf(err) <= 1.0e-5f) break;
            u = math::clampf(u + err / (-dh), 0.0f, 1.0f);
        }
        float tHit = tStart + u * dt;
        if (!evalMovingPlat(p, tHit, sU) || !sU.active) return false;

        float fxHit = fx0 + u * (fx1 - fx0);
        if (fxHit < sU.x0 - kDiStagePlatEdgeEps || fxHit > sU.x1 + kDiStagePlatEdgeEps) return false;

        outHit.u = u; outHit.exactTime = tHit;
        outHit.x = fxHit; outHit.y = sU.y;
        outHit.leftX = sU.x0; outHit.rightX = sU.x1;
        outHit.platVx = sU.vx; outHit.platVy = sU.vy;
        return true;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // ---- 3. Slope & Corner Multi-Bounce Reflection -------------------------

    struct DiBounceStep { float vx, vy, nx, ny; bool bounced, hitCorner; u8 pad[2]; };
    struct DiBounceChain { int count, maxBounces; bool capped; u8 pad[3]; };

    inline void initDiBounceChain(DiBounceChain& c, int maxBounces = kDiExtDefaultMaxBounces)
    {
        c.count = 0;
        c.maxBounces = math::clampi(maxBounces, 0, static_cast<int>(kDiExtHardMaxBounces));
        c.capped = false;
        c.pad[0] = c.pad[1] = c.pad[2] = 0;
    }

    // 2D normal bounce reflection (NaN / zero-normal safe).
    inline bool diReflectVelocity(float vx, float vy, float nx, float ny, float restitution, float tangentialMul,
                                  float& outVx, float& outVy)
    {
        if (!math::isFinitef(vx) || !math::isFinitef(vy) || diStageNormalize2(nx, ny) <= 1.0e-6f)
        {
            outVx = 0.0f; outVy = 0.0f; return false;
        }
        float dot = vx * nx + vy * ny;
        if (dot >= 0.0f) { outVx = vx; outVy = vy; return false; }
        float e = math::clampf(diStageSanitize(restitution, kDiStageReflectRestitution), 0.0f, 1.0f);
        float tm = math::clampf(diStageSanitize(tangentialMul, 1.0f), 0.0f, 1.0f);
        if (tm >= 0.9999f)
        {
            float sc = 1.0f + e;
            outVx = vx - sc * dot * nx;
            outVy = vy - sc * dot * ny;
        }
        else
        {
            float vnx = dot * nx, vny = dot * ny;
            outVx = (vx - vnx) * tm - e * vnx;
            outVy = (vy - vny) * tm - e * vny;
        }
        return true;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    // Resolves concave/convex corners formed by stRayCheck surface normals nA & nB.
    // Zeroes velocity cleanly on anti-parallel pinches (no NaN, no infinite loop).
    inline bool diResolveCornerBounce(float vx, float vy, float nAx, float nAy, float nBx, float nBy,
                                      float restitution, float tangentialMul, float& outVx, float& outVy,
                                      float& outNx, float& outNy)
    {
        if (!math::isFinitef(vx) || !math::isFinitef(vy)
            || diStageNormalize2(nAx, nAy) <= 1.0e-6f || diStageNormalize2(nBx, nBy) <= 1.0e-6f)
        {
            return false;
        }
        float nDot = nAx * nBx + nAy * nBy;
        if (nDot > 0.995f) return false;

        float rx = 0.0f, ry = 0.0f;
        diReflectVelocity(vx, vy, nAx, nAy, restitution, tangentialMul, rx, ry);
        float dotB = rx * nBx + ry * nBy;
        float inDotA = vx * nAx + vy * nAy, inDotB = vx * nBx + vy * nBy;

        if (dotB < -1.0e-4f)
        {
            float bx = nAx + nBx, by = nAy + nBy;
            if (diStageNormalize2(bx, by) < 0.05f)
            {
                outVx = 0.0f; outVy = 0.0f; outNx = nAx; outNy = nAy; return true;
            }
            diReflectVelocity(vx, vy, bx, by, restitution, tangentialMul, rx, ry);
            if (rx * nAx + ry * nAy < 0.0f || rx * nBx + ry * nBy < 0.0f)
            {
                float proj = math::maxf(0.0f, rx * bx + ry * by);
                rx = proj * bx; ry = proj * by;
            }
            outVx = rx; outVy = ry; outNx = bx; outNy = by;
            return true;
        }
        if (inDotA < -1.0e-4f && inDotB < -1.0e-4f && nDot > -0.95f)
        {
            float bx = nAx + nBx, by = nAy + nBy;
            if (diStageNormalize2(bx, by) >= 0.05f)
            {
                diReflectVelocity(vx, vy, bx, by, restitution, tangentialMul, rx, ry);
                outVx = rx; outVy = ry; outNx = bx; outNy = by; return true;
            }
        }
        return false;
    }

    // Applies one multi-bounce reflection step against an stRayCheck normal
    // (with optional neighbor corner normal), strictly enforcing chain.maxBounces.
    inline bool diStepMultiBounce(DiBounceChain& chain, float& vx, float& vy, float& g, float nx, float ny,
                                  bool hasCorner, float nbNx, float nbNy, float restitution, float tangentialMul,
                                  float reflectSpeed, DiBounceStep& outStep)
    {
        memset(&outStep, 0, sizeof(outStep));
        int cap = math::clampi(chain.maxBounces, 0, static_cast<int>(kDiExtHardMaxBounces));
        if (chain.count >= cap) { chain.capped = true; return false; }
        if (!math::isFinitef(vx) || !math::isFinitef(vy) || !math::isFinitef(g)
            || diStageNormalize2(nx, ny) <= 1.0e-6f)
        {
            return false;
        }
        float effVy = vy + g;
        float impact = -(vx * nx + effVy * ny);
        if (!(impact > math::maxf(0.0f, diStageSanitize(reflectSpeed, kDiStageReflectSpeed)))) return false;

        float rVx = 0.0f, rVy = 0.0f, rNx = nx, rNy = ny;
        bool corner = hasCorner && diResolveCornerBounce(vx, effVy, nx, ny, nbNx, nbNy, restitution, tangentialMul,
                                                         rVx, rVy, rNx, rNy);
        if (!corner && !diReflectVelocity(vx, effVy, nx, ny, restitution, tangentialMul, rVx, rVy)) return false;

        vx = diStageSanitize(rVx);
        vy = diStageSanitize(rVy);
        g = 0.0f; // Brawl DamageFlyReflect resets gravity speed on bounce.
        chain.count++;
        if (chain.count >= cap) chain.capped = true;
        outStep.vx = vx; outStep.vy = vy; outStep.nx = rNx; outStep.ny = rNy;
        outStep.bounced = true; outStep.hitCorner = corner;
        return true;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
}
}
