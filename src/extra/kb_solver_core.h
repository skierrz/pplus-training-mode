#pragma once

#include <types.h>

#include "shared/math_util.h"

// Pure C++03 Project+ 3.2.1 forward & inverse knockback, trajectory, kill-%,
// true optimal survival / worst combo DI, CC/floorhug/ASDI-down cutoff, and
// hitstun-end escape cone solver.
//
// Zero Brawl headers, zero <cmath>, zero heap allocation, zero mutable global
// state. Constants and discrete frame stepping match src/extra/di_display.cpp
// and Project+ 3.2.1 ground truth:
//   - Launch speed:       kb * 0.03f
//   - KB decay / frame:   0.051f (Code Menu param 3294 @ 0x80B88534)
//   - Trajectory DI:      18.0f * c * |c| deg, stick clamped to circle 1.0025f
//                         (DirectionalInfluence.asm:25-88)
//   - Hitstun:            floor(kb * 0.4f) (param @ 0x80B87AA8)
//   - Tumble threshold:   kb >= 80.0f
//   - Crouch cancel:      2/3 KB and hitlag when grounded and crouching
//   - Stale-move queue:   9-slot Melee/P+ penalties {9..1}%, no 1.05x bonus
//   - Sakurai angle 361:  airborne -> 45 deg; grounded -> 0 deg (kb <= 32.0),
//                         44 deg (kb >= 32.1), linear ramp in (32.0, 32.1)
//   - ASDI / SDI:         3.0f * sdiMult / 6.0f * sdiMult, threshold 0.7f
//                         (0x80B88350 / 0x80B88354 / 0x80B88358)
namespace tm {
namespace extra {
    static const float kKbPi = 3.14159265f;
    static const float kKbDegToRad = 0.0174532925f;
    static const float kKbRadToDeg = 57.2957795f;

    static const float kKbVelocityScale = 0.03f;
    static const float kKbDecayDefault = 0.051f;
    static const float kKbMaxDiDeg = 18.0f;
    static const float kKbMaxDiRad = 0.31415927f; // 18 degrees in radians
    static const float kKbDiStickCircle = 1.0025f;
    static const float kKbHitstunMult = 0.4f;
    static const float kKbTumbleThreshold = 80.0f;
    static const float kKbCrouchCancelMult = 0.66666667f; // 2/3
    static const float kKbAsdiDistDefault = 3.0f;
    static const float kKbSdiDistDefault = 6.0f;
    static const float kKbStickThreshold = 0.7f;
    static const float kKbMaxValue = 2500.0f;
    static const float kKbMaxPercent = 999.0f;

    static const float kKbSakuraiCode = 361.0f;
    static const float kKbSakuraiLowThresh = 32.0f;
    static const float kKbSakuraiHighThresh = 32.1f;
    static const float kKbSakuraiGroundDeg = 44.0f;
    static const float kKbSakuraiAirDeg = 45.0f;

    enum {
        kKbStaleSlots = 9,
        kKbHitlagMax = 30,
        kKbMaxSimFrames = 240,
        kKbMaxSdiPulses = 16,
        kKbEscapeConePoints9 = 9,
        kKbEscapeConePoints17 = 17
    };

    enum KbBlastZone {
        kKbZoneNone = 0,
        kKbZoneLeft = 1,
        kKbZoneRight = 2,
        kKbZoneTop = 3,
        kKbZoneBottom = 4
    };

    // Pure POD hitbox parameters.
    struct KbHitboxParams {
        float damage;          // Base unstaled damage
        float angleDeg;        // Launch angle in degrees, or 361.0f for Sakurai angle
        float kbg;             // Knockback growth (100.0f = 1.0x scaling)
        float bkb;             // Base knockback
        float wbkb;            // Weight-dependent set knockback (0.0f = normal scaling)
        float hitlagMult;      // Hitbox hitlag multiplier (1.0f normal, 1.5f electric)
        float sdiMult;         // Hitbox SDI/ASDI multiplier (1.0f normal)
        float staleMult;       // Stale-move multiplier in [0..1] (1.0f fresh)
        float shieldDmg;       // Bonus shield HP damage
        bool groundedDefender; // True if defender is grounded at impact
        bool crouching;        // True if defender is in Squat (2/3 KB & hitlag if grounded)
    };

    // Pure POD defender and environment physics parameters.
    struct KbDefenderParams {
        float weight;       // Fighter weight (e.g. Fox 75, Marth 87, Falcon 104)
        float gravity;      // Gravity magnitude (positive or negative; applied downward)
        float maxFallSpeed; // Terminal fall speed magnitude (positive)
        float airFriction;  // Horizontal air friction (reference attribute)
        float startX;       // Starting world X position at impact
        float startY;       // Starting world Y position at impact
        float startPct;     // Defender damage % before hit connects
        bool facingRight;   // True = attacker launches rightward; false = horizontal mirror
        float asdiDist;     // ASDI base distance (default 3.0f)
        float sdiDist;      // SDI base distance per pulse (default 6.0f)
        float kbDecay;      // Knockback velocity decay per frame (<= 0 falls back to 0.051f)
    };

    // Pure POD stage blastzone box.
    struct KbBlastZones {
        float left;
        float right;
        float top;
        float bottom;
    };

    // Output of forward launch calculation.
    struct KbLaunchResult {
        float kb;             // Final knockback magnitude
        float launchAngleDeg; // World-space launch angle in [0, 360) deg
        float speed;          // Initial knockback velocity magnitude (kb * 0.03f)
        float vx;             // Initial knockback X velocity
        float vy;             // Initial knockback Y velocity
        int hitstunFrames;    // floor(kb * 0.4f)
        int hitlagFrames;     // Discrete hitlag frames in [0, 30]
        int shieldstunFrames; // floor((dStale + 4.45f) / 2.235f)
        bool tumble;          // kb >= 80.0f
        bool sakuraiResolved; // True if angleDeg == 361 was dynamically resolved
    };

    // Stick inputs for trajectory simulation.
    struct KbDiInput {
        float diX;
        float diY;
        float asdiX;
        float asdiY;
        float sdiX;
        float sdiY;
        int sdiPulses;
    };

    // Output of discrete frame-stepped trajectory simulation.
    struct KbTrajectoryResult {
        bool killed;
        int killFrame;        // Crossing frame (0..framesSimulated) if killed, else -1
        int killZone;         // KbBlastZone (kKbZoneNone if survived)
        float minBlastMargin; // Signed min distance to any blastzone (< 0 iff killed)
        float endX;           // Hitstun-end X (if survived) or crossing X (if killed)
        float endY;           // Hitstun-end Y (if survived) or crossing Y (if killed)
        int framesSimulated;  // Total hitstun frames stepped
    };

    // Output of Optimal Survival DI / Worst Combo DI optimization.
    struct KbDiSolveResult {
        float stickX;
        float stickY;
        float stickAngleDeg;
        float diDeltaDeg;
        KbTrajectoryResult traj;
    };

    // Output of monotonic kill-percent binary search.
    struct KbKillPercentResult {
        float noDiPct;              // -1.0f if never kills in [0, 999]
        float optimalSurvivalDiPct; // -1.0f if never kills in [0, 999]
        float worstComboDiPct;      // -1.0f if never kills in [0, 999]
        int noDiZone;
        int optimalSurvivalZone;
        int worstComboZone;
        bool killsNoDi;
        bool killsOptimalSurvival;
        bool killsWorstCombo;
    };

    // Output of CC / Floorhug / ASDI-down break percent solver.
    struct KbCutoffResult {
        float ccTumblePct;       // Grounded Squat CC (2/3 KB) crosses 80.0 (-1 if never)
        float floorhugTumblePct; // Grounded standing KB crosses 80.0 (-1 if never)
        float asdiDownBreakPct;  // Standing frame-1 vertical launch exceeds ASDI-down sink (-1 if never)
        bool hasCcTumble;
        bool hasFloorhugTumble;
        bool hasAsdiDownBreak;
    };

    // Compact (200-byte) hitstun-end escape cone across 9 or 17 DI directions.
    // Index 0 is No-DI (0, 0); indices 1..(count-1) step uniformly around the
    // unit circle from 0 deg (Max-Right) CCW by 45 deg (count=9) or 22.5 deg (count=17).
    struct KbEscapeCone {
        int count;
        int aliveCount;
        float noDiX;
        float noDiY;
        float minX;
        float maxX;
        float minY;
        float maxY;
        float spanX;
        float spanY;
        float maxRadius;
        float endX[kKbEscapeConePoints17];
        float endY[kKbEscapeConePoints17];
        u8 killed[kKbEscapeConePoints17];
        u8 pad[3];
    };

    // -------------------------------------------------------------------------
    // Pure C++03 IEEE-754 finite/math helpers (zero <cmath>, zero UB).
    // -------------------------------------------------------------------------

    inline bool kbIsFinite(float v)
    {
        return v >= -1.0e30f && v <= 1.0e30f;
    }

    inline float kbSanitize(float v, float fallback)
    {
        return kbIsFinite(v) ? v : fallback;
    }

    inline int kbFloorInt(float v)
    {
        if (!kbIsFinite(v))
        {
            return 0;
        }
        if (v >= 2147483520.0f)
        {
            return 2147483520;
        }
        if (v <= -2147483520.0f)
        {
            return -2147483520;
        }
        int i = static_cast<int>(v);
        return (static_cast<float>(i) > v) ? (i - 1) : i;
    }

    inline float kbWrapAngleDeg(float deg)
    {
        deg = kbSanitize(deg, 0.0f);
        if (deg >= -360000.0f && deg <= 360000.0f)
        {
            int turns = static_cast<int>(deg * (1.0f / 360.0f));
            deg -= static_cast<float>(turns) * 360.0f;
        }
        else
        {
            return 0.0f;
        }
        if (deg < 0.0f)
        {
            deg += 360.0f;
        }
        if (deg >= 360.0f)
        {
            deg -= 360.0f;
        }
        return deg;
    }

    inline float kbWrapSigned180(float deg)
    {
        float w = kbWrapAngleDeg(deg);
        return w > 180.0f ? (w - 360.0f) : w;
    }

    inline bool kbBlastZonesValid(const KbBlastZones& bz)
    {
        return kbIsFinite(bz.left) && kbIsFinite(bz.right) && kbIsFinite(bz.top) && kbIsFinite(bz.bottom)
               && bz.left < bz.right && bz.bottom < bz.top;
    }

    // Stale-move queue multiplier from 9-bit queue occupancy mask.
    // Bit i (0..8) indicates move presence in slot i+1 (0 = most recent).
    static inline float kbStaleQueueMult(u16 queueMask)
    {
        static const float kPenalties[kKbStaleSlots] = {
            0.09f, 0.08f, 0.07f, 0.06f, 0.05f, 0.04f, 0.03f, 0.02f, 0.01f
        };
        float mult = 1.0f;
        for (int i = 0; i < kKbStaleSlots; i++)
        {
            if ((queueMask & static_cast<u16>(1u << i)) != 0u)
            {
                mult -= kPenalties[i];
            }
        }
        return mult < 0.0f ? 0.0f : mult;
    }

    // Stale-move multiplier for `consecutiveHits` (0..9) occupying slots 1..N.
    inline float kbStaleConsecutiveMult(int consecutiveHits)
    {
        int n = math::clampi(consecutiveHits, 0, kKbStaleSlots);
        u16 mask = static_cast<u16>((1u << n) - 1u);
        return kbStaleQueueMult(mask);
    }

    inline KbHitboxParams kbDefaultHitbox()
    {
        KbHitboxParams h;
        h.damage = 10.0f;
        h.angleDeg = 45.0f;
        h.kbg = 100.0f;
        h.bkb = 20.0f;
        h.wbkb = 0.0f;
        h.hitlagMult = 1.0f;
        h.sdiMult = 1.0f;
        h.staleMult = 1.0f;
        h.shieldDmg = 0.0f;
        h.groundedDefender = true;
        h.crouching = false;
        return h;
    }

    inline KbDefenderParams kbDefaultDefender()
    {
        KbDefenderParams d;
        d.weight = 100.0f;
        d.gravity = 0.095f;
        d.maxFallSpeed = 1.7f;
        d.airFriction = 0.016f;
        d.startX = 0.0f;
        d.startY = 0.0f;
        d.startPct = 0.0f;
        d.facingRight = true;
        d.asdiDist = kKbAsdiDistDefault;
        d.sdiDist = kKbSdiDistDefault;
        d.kbDecay = kKbDecayDefault;
        return d;
    }

    inline KbBlastZones kbMakeBlastZones(float left, float right, float top, float bottom)
    {
        KbBlastZones bz;
        bz.left = left;
        bz.right = right;
        bz.top = top;
        bz.bottom = bottom;
        return bz;
    }

    inline KbDiInput kbMakeDiInput(float diX, float diY, float asdiX = 0.0f, float asdiY = 0.0f,
                                   float sdiX = 0.0f, float sdiY = 0.0f, int sdiPulses = 0)
    {
        KbDiInput in;
        in.diX = diX;
        in.diY = diY;
        in.asdiX = asdiX;
        in.asdiY = asdiY;
        in.sdiX = sdiX;
        in.sdiY = sdiY;
        in.sdiPulses = sdiPulses;
        return in;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    // Machine-precision float sqrt without <cmath>; handles 0, negative, NaN, Inf.
    inline float kbSqrt(float v)
    {
        if (!(v > 0.0f) || !kbIsFinite(v))
        {
            return 0.0f;
        }
        float scale = 1.0f;
        float x = v;
        while (x > 16.0f)
        {
            x *= 0.0625f;
            scale *= 4.0f;
        }
        while (x < 0.0625f)
        {
            x *= 16.0f;
            scale *= 0.25f;
        }
        float r = 0.5f * (x + 1.0f);
        for (int i = 0; i < 8; i++)
        {
            r = 0.5f * (r + x / r);
        }
        return r * scale;
    }

    // Exact-cardinal, full-float-precision sin/cos from degrees without <cmath>.
    inline void kbSinCosDeg(float deg, float& outSin, float& outCos)
    {
        float w = kbWrapAngleDeg(deg);
        int q = static_cast<int>((w + 45.0f) * (1.0f / 90.0f)) & 3;
        float remDeg = w - static_cast<float>(q) * 90.0f;
        if (remDeg > 180.0f)
        {
            remDeg -= 360.0f;
        }
        float a = remDeg * kKbDegToRad;
        float a2 = a * a;
        float s = a * (1.0f - a2 * (1.0f / 6.0f - a2 * (1.0f / 120.0f - a2 * (1.0f / 5040.0f - a2 / 362880.0f))));
        float c = 1.0f - a2 * (0.5f - a2 * (1.0f / 24.0f - a2 * (1.0f / 720.0f - a2 / 40320.0f)));
        if (q == 0)
        {
            outSin = s;
            outCos = c;
        }
        else if (q == 1)
        {
            outSin = c;
            outCos = -s;
        }
        else if (q == 2)
        {
            outSin = -s;
            outCos = -c;
        }
        else
        {
            outSin = -c;
            outCos = s;
        }
    }

    // Accurate atan2 in [0, 360) degrees without <cmath>.
    inline float kbAtan2Deg360(float y, float x)
    {
        x = kbSanitize(x, 0.0f);
        y = kbSanitize(y, 0.0f);
        float ax = math::absf(x);
        float ay = math::absf(y);
        if (ax < 1.0e-7f && ay < 1.0e-7f)
        {
            return 0.0f;
        }
        bool swap = ay > ax;
        float t = swap ? (ax / ay) : (ay / ax);
        float baseDeg = 0.0f;
        if (t > 0.41421356f)
        {
            t = (t - 1.0f) / (t + 1.0f);
            baseDeg = 45.0f;
        }
        float t2 = t * t;
        float rad = t * (1.0f - t2 * (1.0f / 3.0f - t2 * (1.0f / 5.0f - t2 * (1.0f / 7.0f - t2 / 9.0f))));
        float deg = baseDeg + rad * kKbRadToDeg;
        if (swap)
        {
            deg = 90.0f - deg;
        }
        if (x < 0.0f)
        {
            deg = 180.0f - deg;
        }
        if (y < 0.0f)
        {
            deg = 360.0f - deg;
        }
        return kbWrapAngleDeg(deg);
    }

    inline void kbClampCircle(float& x, float& y, float radius)
    {
        x = kbSanitize(x, 0.0f);
        y = kbSanitize(y, 0.0f);
        if (!kbIsFinite(radius) || radius <= 0.0f)
        {
            x = 0.0f;
            y = 0.0f;
            return;
        }
        float ax = math::absf(x);
        float ay = math::absf(y);
        float m = ax > ay ? ax : ay;
        if (m > 0.0f)
        {
            float sx = x / m;
            float sy = y / m;
            float sLen = kbSqrt(sx * sx + sy * sy);
            float len = m * sLen;
            if (!kbIsFinite(len))
            {
                if (sLen > 0.0f)
                {
                    x = (sx / sLen) * radius;
                    y = (sy / sLen) * radius;
                }
            }
            else if (len > radius && len > 0.0f)
            {
                float s = radius / len;
                x *= s;
                y *= s;
            }
        }
    }

    // Exact P+ 3.2.1 trajectory DI rotation matching src/extra/di_display.cpp.
    inline void kbApplyDi(float& vx, float& vy, float sx, float sy)
    {
        vx = kbSanitize(vx, 0.0f);
        vy = kbSanitize(vy, 0.0f);
        sx = kbSanitize(sx, 0.0f);
        sy = kbSanitize(sy, 0.0f);
        float ax = math::absf(vx);
        float ay = math::absf(vy);
        float m = ax > ay ? ax : ay;
        if (m < 0.00001f)
        {
            return;
        }
        float ux = vx / m;
        float uy = vy / m;
        float uLen = kbSqrt(ux * ux + uy * uy);
        if (uLen < 0.00001f)
        {
            return;
        }
        kbClampCircle(sx, sy, kKbDiStickCircle);
        float c = (ux * sy - uy * sx) / uLen;
        c = math::clampf(c, -1.0f, 1.0f);
        float a = kKbMaxDiRad * c * (c < 0.0f ? -c : c);
        float a2 = a * a;
        float sn = a * (1.0f - a2 / 6.0f * (1.0f - a2 / 20.0f));
        float cs = 1.0f - a2 / 2.0f * (1.0f - a2 / 12.0f);
        float nx = vx * cs - vy * sn;
        vy = vx * sn + vy * cs;
        vx = nx;
    }

    // -------------------------------------------------------------------------
    // 1. Forward Knockback & Launch Velocity Model (Project+ 3.2.1).
    // -------------------------------------------------------------------------

    inline KbLaunchResult kbComputeLaunch(const KbHitboxParams& hit, const KbDefenderParams& def)
    {
        KbLaunchResult res;
        res.kb = 0.0f;
        res.launchAngleDeg = 0.0f;
        res.speed = 0.0f;
        res.vx = 0.0f;
        res.vy = 0.0f;
        res.hitstunFrames = 0;
        res.hitlagFrames = 0;
        res.shieldstunFrames = 0;
        res.tumble = false;
        res.sakuraiResolved = false;

        float rawDamage = math::maxf(kbSanitize(hit.damage, 0.0f), 0.0f);
        float staleMult = math::clampf(kbSanitize(hit.staleMult, 1.0f), 0.0f, 10.0f);
        float kbg = math::maxf(kbSanitize(hit.kbg, 0.0f), 0.0f);
        float bkb = math::maxf(kbSanitize(hit.bkb, 0.0f), 0.0f);
        float wbkb = math::maxf(kbSanitize(hit.wbkb, 0.0f), 0.0f);
        float hitlagMult = math::clampf(kbSanitize(hit.hitlagMult, 1.0f), 0.0f, 10.0f);
        float weight = math::clampf(kbSanitize(def.weight, 100.0f), 0.0f, 1000.0f);
        float startPct = math::clampf(kbSanitize(def.startPct, 0.0f), 0.0f, kKbMaxPercent);

        float dStale = rawDamage * staleMult;
        float postPct = math::minf(startPct + dStale, kKbMaxPercent);

        float dmgTerm = 0.0f;
        if (wbkb > 0.0f)
        {
            // Weight-Dependent Set Knockback: p = 10, d = wbkb -> 10/10 + 10*wbkb/20.
            dmgTerm = 1.0f + wbkb * 0.5f;
        }
        else
        {
            dmgTerm = (postPct * 0.1f) + (postPct * dStale * 0.05f);
        }

        float weightScale = 200.0f / (weight + 100.0f);
        float kb = (((dmgTerm * weightScale * 1.4f) + 18.0f) * (kbg * 0.01f)) + bkb;
        if (hit.groundedDefender && hit.crouching)
        {
            kb *= kKbCrouchCancelMult;
        }
        kb = math::clampf(kb, 0.0f, kKbMaxValue);
        res.kb = kb;

        // Resolve Sakurai angle (361) dynamically before applying attacker facing mirror.
        float rawAngle = kbSanitize(hit.angleDeg, 0.0f);
        float angle = 0.0f;
        if (math::absf(rawAngle - kKbSakuraiCode) < 0.5f)
        {
            res.sakuraiResolved = true;
            if (!hit.groundedDefender)
            {
                angle = kKbSakuraiAirDeg;
            }
            else if (kb <= kKbSakuraiLowThresh)
            {
                angle = 0.0f;
            }
            else if (kb >= kKbSakuraiHighThresh)
            {
                angle = kKbSakuraiGroundDeg;
            }
            else
            {
                float t = (kb - kKbSakuraiLowThresh) / (kKbSakuraiHighThresh - kKbSakuraiLowThresh);
                angle = t * kKbSakuraiGroundDeg;
            }
        }
        else
        {
            angle = kbWrapAngleDeg(rawAngle);
        }

        if (!def.facingRight)
        {
            angle = kbWrapAngleDeg(180.0f - angle);
        }
        res.launchAngleDeg = angle;

        res.speed = kb * kKbVelocityScale;
        float sn = 0.0f;
        float cs = 1.0f;
        kbSinCosDeg(angle, sn, cs);
        res.vx = res.speed * cs;
        res.vy = res.speed * sn;

        res.tumble = (kb >= kKbTumbleThreshold);
        res.hitstunFrames = math::maxi(kbFloorInt(kb * kKbHitstunMult), 0);

        if (hitlagMult > 0.0f && (dStale > 0.0f || kbg > 0.0f || bkb > 0.0f || wbkb > 0.0f))
        {
            float baseHl = static_cast<float>(kbFloorInt(dStale * (1.0f / 3.0f) + 3.0f));
            int hl = kbFloorInt(baseHl * hitlagMult);
            if (hit.groundedDefender && hit.crouching)
            {
                hl = kbFloorInt(static_cast<float>(hl) * kKbCrouchCancelMult);
            }
            res.hitlagFrames = math::clampi(hl, 0, kKbHitlagMax);
        }

        if (dStale > 0.0f)
        {
            res.shieldstunFrames = math::maxi(kbFloorInt((dStale + 4.45f) / 2.235f), 0);
        }

        return res;
    }

    // -------------------------------------------------------------------------
    // 2. Discrete Frame-Stepped Trajectory Simulator (matches di_display.cpp).
    // -------------------------------------------------------------------------

    inline float kbBlastMarginAndZone(float x, float y, const KbBlastZones& bz, int& outZone)
    {
        float mLeft = x - bz.left;
        float mRight = bz.right - x;
        float mTop = bz.top - y;
        float mBottom = y - bz.bottom;

        float best = mLeft;
        int zone = kKbZoneLeft;
        if (mRight < best)
        {
            best = mRight;
            zone = kKbZoneRight;
        }
        if (mTop < best)
        {
            best = mTop;
            zone = kKbZoneTop;
        }
        if (mBottom < best)
        {
            best = mBottom;
            zone = kKbZoneBottom;
        }
        outZone = zone;
        return best;
    }

    inline void kbSimulateFromLaunchOut(const KbLaunchResult& launch, const KbHitboxParams& hit,
                                        const KbDefenderParams& def, const KbBlastZones& bz,
                                        const KbDiInput& di, KbTrajectoryResult& out)
    {
        out.killed = false;
        out.killFrame = -1;
        out.killZone = kKbZoneNone;
        out.minBlastMargin = 0.0f;
        out.endX = kbSanitize(def.startX, 0.0f);
        out.endY = kbSanitize(def.startY, 0.0f);
        out.framesSimulated = 0;

        float startY = out.endY;
        float x = out.endX;
        float y = startY;
        float vx = launch.vx;
        float vy = launch.vy;
        float g = 0.0f;
        float accel = -math::absf(kbSanitize(def.gravity, 0.0f));
        float maxFall = math::absf(kbSanitize(def.maxFallSpeed, 0.0f));
        float decay = kbSanitize(def.kbDecay, kKbDecayDefault);
        if (decay <= 0.0f)
        {
            decay = kKbDecayDefault;
        }
        float sdiMul = math::maxf(kbSanitize(hit.sdiMult, 1.0f), 0.0f);

        // Optional N-pulse SDI shifts during hitlag (never pushes downward through floor).
        int pulses = math::clampi(di.sdiPulses, 0, kKbMaxSdiPulses);
        if (pulses > 0)
        {
            float sx = kbSanitize(di.sdiX, 0.0f);
            float sy = kbSanitize(di.sdiY, 0.0f);
            float am = math::maxf(math::absf(sx), math::absf(sy));
            if (am >= kKbStickThreshold || (sx * sx + sy * sy) >= kKbStickThreshold * kKbStickThreshold)
            {
                kbClampCircle(sx, sy, 1.0f);
                float dist = math::maxf(kbSanitize(def.sdiDist, kKbSdiDistDefault), 0.0f) * sdiMul;
                float stepDx = sx * dist;
                float stepDy = (hit.groundedDefender && sy < 0.0f) ? 0.0f : (sy * dist);
                x += stepDx * static_cast<float>(pulses);
                y += stepDy * static_cast<float>(pulses);
            }
        }

        // Optional ASDI shift on final hitlag frame.
        float sink = 0.0f;
        {
            float ax = kbSanitize(di.asdiX, 0.0f);
            float ay = kbSanitize(di.asdiY, 0.0f);
            float am = math::maxf(math::absf(ax), math::absf(ay));
            if (am >= kKbStickThreshold || (ax * ax + ay * ay) >= kKbStickThreshold * kKbStickThreshold)
            {
                kbClampCircle(ax, ay, 1.0f);
                float dist = math::maxf(kbSanitize(def.asdiDist, kKbAsdiDistDefault), 0.0f) * sdiMul;
                if (hit.groundedDefender && ay < 0.0f)
                {
                    sink = -ay * dist;
                }
                x += ax * dist;
                y += (hit.groundedDefender && ay < 0.0f) ? 0.0f : (ay * dist);
            }
        }

        // Trajectory DI on launch frame.
        kbApplyDi(vx, vy, di.diX, di.diY);

        // Grounded downward ASDI keeps defender on floor unless launch rises past sink
        // (matches src/extra/di_display.cpp:1075-1080).
        if (hit.groundedDefender && sink > 0.0f && (vy + accel) < sink)
        {
            vy = 0.0f;
            y = startY;
        }

        bool validBz = kbBlastZonesValid(bz);
        int simFrames = math::clampi(launch.hitstunFrames, 0, kKbMaxSimFrames);
        out.framesSimulated = simFrames;

        float minMargin = 1.0e20f;
        if (validBz)
        {
            int z0 = kKbZoneNone;
            float m0 = kbBlastMarginAndZone(x, y, bz, z0);
            minMargin = m0;
            if (m0 < 0.0f)
            {
                out.killed = true;
                out.killFrame = 0;
                out.killZone = z0;
                out.endX = x;
                out.endY = y;
            }
        }

        // Exact discrete stepper matching di_display.cpp::step().
        for (int frame = 1; frame <= simFrames; frame++)
        {
            float len = kbSqrt(vx * vx + vy * vy);
            float k = len > decay ? (len - decay) / len : 0.0f;
            vx *= k;
            vy *= k;
            g += accel;
            if (g < -maxFall)
            {
                g = -maxFall;
            }
            x += vx;
            y += vy + g;

            if (validBz)
            {
                int zf = kKbZoneNone;
                float mf = kbBlastMarginAndZone(x, y, bz, zf);
                if (mf < minMargin)
                {
                    minMargin = mf;
                }
                if (!out.killed && mf < 0.0f)
                {
                    out.killed = true;
                    out.killFrame = frame;
                    out.killZone = zf;
                    out.endX = x;
                    out.endY = y;
                }
            }
        }

        if (!out.killed)
        {
            out.endX = x;
            out.endY = y;
        }
        out.minBlastMargin = validBz ? minMargin : 0.0f;
    }

    inline KbTrajectoryResult kbSimulateFromLaunch(const KbLaunchResult& launch, const KbHitboxParams& hit,
                                                   const KbDefenderParams& def, const KbBlastZones& bz,
                                                   const KbDiInput& di)
    {
        KbTrajectoryResult out;
        kbSimulateFromLaunchOut(launch, hit, def, bz, di, out);
        return out;
    }

    inline KbTrajectoryResult kbSimulateTrajectory(const KbHitboxParams& hit, const KbDefenderParams& def,
                                                   const KbBlastZones& bz, const KbDiInput& di)
    {
        KbLaunchResult launch = kbComputeLaunch(hit, def);
        KbTrajectoryResult out;
        kbSimulateFromLaunchOut(launch, hit, def, bz, di, out);
        return out;
    }

    inline KbTrajectoryResult kbSimulateTrajectory(const KbHitboxParams& hit, const KbDefenderParams& def,
                                                   const KbBlastZones& bz, float sx, float sy)
    {
        KbDiInput di;
        di.diX = sx;
        di.diY = sy;
        di.asdiX = 0.0f;
        di.asdiY = 0.0f;
        di.sdiX = 0.0f;
        di.sdiY = 0.0f;
        di.sdiPulses = 0;
        return kbSimulateTrajectory(hit, def, bz, di);
    }

    // -------------------------------------------------------------------------
    // 3. True Optimal Survival DI & Worst Combo DI Solver
    //    (16-angle unit-circle coarse sweep + exact perp/neutral + golden-section).
    // -------------------------------------------------------------------------

    inline void kbResolveOptimalSdiDir(const KbLaunchResult& launch, bool grounded, bool survival,
                                       float& outX, float& outY)
    {
        outX = 0.0f;
        outY = 0.0f;
        if (launch.speed < 0.00001f)
        {
            return;
        }
        float sign = survival ? -1.0f : 1.0f;
        float ux = (launch.vx / launch.speed) * sign;
        float uy = (launch.vy / launch.speed) * sign;
        if (grounded && uy < 0.0f)
        {
            uy = 0.0f;
            ux = (math::absf(launch.vx) > 0.0001f) ? ((launch.vx > 0.0f ? 1.0f : -1.0f) * sign) : 0.0f;
        }
        outX = ux;
        outY = uy;
    }

    // Evaluates one candidate stick angle `phiDeg`, updating `best` in place and
    // returning the signed objective score (`+margin` for survival, `-margin` for combo).
    inline float kbEvalDiAngleSample(const KbLaunchResult& launch, const KbHitboxParams& hit,
                                     const KbDefenderParams& def, const KbBlastZones& bz,
                                     KbDiInput& di, float phiDeg, bool maximize,
                                     float& bestScore, float& bestPhi, float& bestAlign,
                                     bool& bestIsNeutral, KbDiSolveResult& best)
    {
        float sy = 0.0f;
        float sx = 1.0f;
        kbSinCosDeg(phiDeg, sy, sx);
        di.diX = sx;
        di.diY = sy;

        KbTrajectoryResult tr;
        kbSimulateFromLaunchOut(launch, hit, def, bz, di, tr);
        float sc = maximize ? tr.minBlastMargin : -tr.minBlastMargin;
        float align = sx * launch.vx + sy * launch.vy;

        bool better = false;
        if (sc > bestScore + 1.0e-5f)
        {
            better = true;
        }
        else if (sc >= bestScore - 1.0e-5f && !bestIsNeutral)
        {
            better = maximize ? (align < bestAlign - 1.0e-4f) : (align > bestAlign + 1.0e-4f);
        }
        if (better)
        {
            bestScore = sc;
            bestPhi = kbWrapAngleDeg(phiDeg);
            bestAlign = align;
            bestIsNeutral = false;
            best.stickX = sx;
            best.stickY = sy;
            best.traj = tr;
        }
        return sc;
    }

    static inline void kbSolveDiExtremeFromLaunchOut(const KbLaunchResult& launch, const KbHitboxParams& hit,
                                              const KbDefenderParams& def, const KbBlastZones& bz,
                                              bool maximize, int sdiPulses, KbDiSolveResult& res)
    {
        res.stickX = 0.0f;
        res.stickY = 0.0f;
        res.stickAngleDeg = 0.0f;
        res.diDeltaDeg = 0.0f;

        KbDiInput di;
        di.diX = 0.0f;
        di.diY = 0.0f;
        di.asdiX = 0.0f;
        di.asdiY = 0.0f;
        di.sdiX = 0.0f;
        di.sdiY = 0.0f;
        di.sdiPulses = math::clampi(sdiPulses, 0, kKbMaxSdiPulses);
        if (di.sdiPulses > 0)
        {
            kbResolveOptimalSdiDir(launch, hit.groundedDefender, maximize, di.sdiX, di.sdiY);
        }

        // Baseline: Neutral stick (0, 0).
        kbSimulateFromLaunchOut(launch, hit, def, bz, di, res.traj);
        if (!kbBlastZonesValid(bz) || launch.speed < 0.00001f)
        {
            return;
        }

        float bestScore = maximize ? res.traj.minBlastMargin : -res.traj.minBlastMargin;
        float bestPhi = kbWrapAngleDeg(launch.launchAngleDeg + (maximize ? 180.0f : 0.0f));
        float bestAlign = 0.0f;
        bool bestIsNeutral = true;

        // Coarse sweep: 16 unit-circle angles (22.5 deg step) + exact +/-90 deg
        // perpendiculars + exact inward/outward neutral (19 angles total).
        for (int i = 0; i < 19; i++)
        {
            float phi = 0.0f;
            if (i < 16)
            {
                phi = static_cast<float>(i) * 22.5f;
            }
            else if (i == 16)
            {
                phi = launch.launchAngleDeg + 90.0f;
            }
            else if (i == 17)
            {
                phi = launch.launchAngleDeg + 270.0f;
            }
            else
            {
                phi = launch.launchAngleDeg + (maximize ? 180.0f : 0.0f);
            }
            kbEvalDiAngleSample(launch, hit, def, bz, di, phi, maximize,
                                bestScore, bestPhi, bestAlign, bestIsNeutral, res);
        }

        // Local golden-section refinement on a fold-free bracket around bestPhi.
        float rel = kbWrapSigned180(bestPhi - launch.launchAngleDeg);
        float loRel = 0.0f;
        float hiRel = 0.0f;
        if (rel >= 90.0f || rel <= -90.0f)
        {
            float u = kbWrapAngleDeg(bestPhi - launch.launchAngleDeg);
            loRel = math::maxf(90.0f, u - 22.5f);
            hiRel = math::minf(270.0f, u + 22.5f);
        }
        else
        {
            loRel = math::maxf(-90.0f, rel - 22.5f);
            hiRel = math::minf(90.0f, rel + 22.5f);
        }

        static const float kInvPhi = 0.61803399f;
        float c1 = hiRel - kInvPhi * (hiRel - loRel);
        float c2 = loRel + kInvPhi * (hiRel - loRel);
        float f1 = kbEvalDiAngleSample(launch, hit, def, bz, di, launch.launchAngleDeg + c1, maximize,
                                       bestScore, bestPhi, bestAlign, bestIsNeutral, res);
        float f2 = kbEvalDiAngleSample(launch, hit, def, bz, di, launch.launchAngleDeg + c2, maximize,
                                       bestScore, bestPhi, bestAlign, bestIsNeutral, res);

        for (int iter = 0; iter < 14; iter++)
        {
            if (f1 >= f2)
            {
                hiRel = c2;
                c2 = c1;
                f2 = f1;
                c1 = hiRel - kInvPhi * (hiRel - loRel);
                f1 = kbEvalDiAngleSample(launch, hit, def, bz, di, launch.launchAngleDeg + c1, maximize,
                                         bestScore, bestPhi, bestAlign, bestIsNeutral, res);
            }
            else
            {
                loRel = c1;
                c1 = c2;
                f1 = f2;
                c2 = loRel + kInvPhi * (hiRel - loRel);
                f2 = kbEvalDiAngleSample(launch, hit, def, bz, di, launch.launchAngleDeg + c2, maximize,
                                         bestScore, bestPhi, bestAlign, bestIsNeutral, res);
            }
        }

        if (bestIsNeutral)
        {
            res.stickX = 0.0f;
            res.stickY = 0.0f;
            res.stickAngleDeg = 0.0f;
            res.diDeltaDeg = 0.0f;
            return;
        }

        res.stickAngleDeg = kbWrapAngleDeg(bestPhi);
        float sx = res.stickX;
        float sy = res.stickY;
        kbClampCircle(sx, sy, kKbDiStickCircle);
        float c = math::clampf((launch.vx * sy - launch.vy * sx) / launch.speed, -1.0f, 1.0f);
        res.diDeltaDeg = kKbMaxDiDeg * c * math::absf(c);
    }

    inline KbDiSolveResult kbSolveOptimalSurvivalDi(const KbHitboxParams& hit, const KbDefenderParams& def,
                                                    const KbBlastZones& bz, int sdiPulses = 0)
    {
        KbLaunchResult launch = kbComputeLaunch(hit, def);
        KbDiSolveResult res;
        kbSolveDiExtremeFromLaunchOut(launch, hit, def, bz, true, sdiPulses, res);
        return res;
    }

    inline KbDiSolveResult kbSolveWorstComboDi(const KbHitboxParams& hit, const KbDefenderParams& def,
                                               const KbBlastZones& bz, int sdiPulses = 0)
    {
        KbLaunchResult launch = kbComputeLaunch(hit, def);
        KbDiSolveResult res;
        kbSolveDiExtremeFromLaunchOut(launch, hit, def, bz, false, sdiPulses, res);
        return res;
    }

    // -------------------------------------------------------------------------
    // 4. Kill Percent Solver (monotonic binary search over [0, 999]%).
    // -------------------------------------------------------------------------

    // mode: 0 = No-DI, 1 = Optimal Survival DI, 2 = Worst Combo DI.
    inline bool kbEvalKillAtPct(const KbHitboxParams& hit, const KbDefenderParams& def, const KbBlastZones& bz,
                                float pct, int mode, int sdiPulses, int& outZone)
    {
        KbDefenderParams d = def;
        d.startPct = pct;
        KbLaunchResult launch = kbComputeLaunch(hit, d);
        if (mode == 0)
        {
            KbDiInput di;
            di.diX = 0.0f;
            di.diY = 0.0f;
            di.asdiX = 0.0f;
            di.asdiY = 0.0f;
            di.sdiX = 0.0f;
            di.sdiY = 0.0f;
            di.sdiPulses = 0;
            KbTrajectoryResult tr;
            kbSimulateFromLaunchOut(launch, hit, d, bz, di, tr);
            outZone = tr.killZone;
            return tr.killed;
        }
        KbDiSolveResult solved;
        kbSolveDiExtremeFromLaunchOut(launch, hit, d, bz, (mode == 1), sdiPulses, solved);
        outZone = solved.traj.killZone;
        return solved.traj.killed;
    }

    inline bool kbBinarySearchKillPct(const KbHitboxParams& hit, const KbDefenderParams& def, const KbBlastZones& bz,
                                      int mode, int sdiPulses, float precision, float& outPct, int& outZone)
    {
        outPct = -1.0f;
        outZone = kKbZoneNone;
        if (!kbBlastZonesValid(bz))
        {
            return false;
        }
        float eps = kbSanitize(precision, 0.1f);
        if (eps < 0.01f)
        {
            eps = 0.01f;
        }

        int zone0 = kKbZoneNone;
        if (kbEvalKillAtPct(hit, def, bz, 0.0f, mode, sdiPulses, zone0))
        {
            outPct = 0.0f;
            outZone = zone0;
            return true;
        }

        int zoneHi = kKbZoneNone;
        if (!kbEvalKillAtPct(hit, def, bz, kKbMaxPercent, mode, sdiPulses, zoneHi))
        {
            return false;
        }

        float lo = 0.0f;
        float hi = kKbMaxPercent;
        for (int i = 0; i < 18 && (hi - lo) > eps; i++)
        {
            float mid = 0.5f * (lo + hi);
            int zoneMid = kKbZoneNone;
            if (kbEvalKillAtPct(hit, def, bz, mid, mode, sdiPulses, zoneMid))
            {
                hi = mid;
                zoneHi = zoneMid;
            }
            else
            {
                lo = mid;
            }
        }

        // Quantize upward to the requested step so `outPct` is guaranteed lethal.
        float steps = hi / eps;
        int q = kbFloorInt(steps);
        if (static_cast<float>(q) * eps < hi - 1.0e-5f)
        {
            q++;
        }
        float snapped = static_cast<float>(q) * eps;
        if (snapped > kKbMaxPercent)
        {
            snapped = kKbMaxPercent;
        }
        int zSnap = kKbZoneNone;
        if (kbEvalKillAtPct(hit, def, bz, snapped, mode, sdiPulses, zSnap))
        {
            outPct = snapped;
            outZone = zSnap;
            return true;
        }
        outPct = hi;
        outZone = zoneHi;
        return true;
    }

    inline KbKillPercentResult kbSolveKillPercent(const KbHitboxParams& hit, const KbDefenderParams& def,
                                                  const KbBlastZones& bz, int sdiPulses = 0, float precision = 0.1f)
    {
        KbKillPercentResult res;
        res.noDiPct = -1.0f;
        res.optimalSurvivalDiPct = -1.0f;
        res.worstComboDiPct = -1.0f;
        res.noDiZone = kKbZoneNone;
        res.optimalSurvivalZone = kKbZoneNone;
        res.worstComboZone = kKbZoneNone;

        res.killsNoDi = kbBinarySearchKillPct(hit, def, bz, 0, 0, precision, res.noDiPct, res.noDiZone);
        res.killsOptimalSurvival = kbBinarySearchKillPct(hit, def, bz, 1, sdiPulses, precision,
                                                         res.optimalSurvivalDiPct, res.optimalSurvivalZone);
        res.killsWorstCombo = kbBinarySearchKillPct(hit, def, bz, 2, sdiPulses, precision,
                                                    res.worstComboDiPct, res.worstComboZone);
        return res;
    }

    // -------------------------------------------------------------------------
    // 5. CC / Floorhug / ASDI-Down Break Percent Solver.
    // -------------------------------------------------------------------------

    // kind: 0 = Squat CC tumble (2/3 KB >= 80), 1 = Standing floorhug tumble (KB >= 80),
    //       2 = Standing ASDI-down vertical break (vy + accel > asdiDist * sdiMult).
    inline bool kbEvalCutoffAtPct(const KbHitboxParams& hit, const KbDefenderParams& def, float pct, int kind)
    {
        KbHitboxParams h = hit;
        h.groundedDefender = true;
        h.crouching = (kind == 0);
        KbDefenderParams d = def;
        d.startPct = pct;
        KbLaunchResult r = kbComputeLaunch(h, d);
        if (kind == 0 || kind == 1)
        {
            return r.kb >= kKbTumbleThreshold;
        }
        float sink = math::maxf(kbSanitize(def.asdiDist, kKbAsdiDistDefault), 0.0f)
                     * math::maxf(kbSanitize(hit.sdiMult, 1.0f), 0.0f);
        float accel = -math::absf(kbSanitize(def.gravity, 0.0f));
        return r.vy > 0.0f && (r.vy + accel) > sink;
    }

    inline bool kbSearchCutoff(const KbHitboxParams& hit, const KbDefenderParams& def, int kind,
                               float precision, float& outPct)
    {
        outPct = -1.0f;
        float eps = kbSanitize(precision, 0.1f);
        if (eps < 0.01f)
        {
            eps = 0.01f;
        }
        if (kbEvalCutoffAtPct(hit, def, 0.0f, kind))
        {
            outPct = 0.0f;
            return true;
        }
        if (!kbEvalCutoffAtPct(hit, def, kKbMaxPercent, kind))
        {
            return false;
        }
        float lo = 0.0f;
        float hi = kKbMaxPercent;
        for (int i = 0; i < 18 && (hi - lo) > eps; i++)
        {
            float mid = 0.5f * (lo + hi);
            if (kbEvalCutoffAtPct(hit, def, mid, kind))
            {
                hi = mid;
            }
            else
            {
                lo = mid;
            }
        }
        outPct = hi;
        return true;
    }

    inline KbCutoffResult kbSolveCutoffPercents(const KbHitboxParams& hit, const KbDefenderParams& def,
                                                float precision = 0.1f)
    {
        KbCutoffResult res;
        res.hasCcTumble = kbSearchCutoff(hit, def, 0, precision, res.ccTumblePct);
        res.hasFloorhugTumble = kbSearchCutoff(hit, def, 1, precision, res.floorhugTumblePct);
        res.hasAsdiDownBreak = kbSearchCutoff(hit, def, 2, precision, res.asdiDownBreakPct);
        return res;
    }

    // -------------------------------------------------------------------------
    // 6. Hitstun-End Escape Cone Solver (9 or 17 DI angles).
    // -------------------------------------------------------------------------

    inline void kbEscapeConeStick(int index, int pointCount, float& outSx, float& outSy)
    {
        int n = (pointCount == kKbEscapeConePoints9) ? kKbEscapeConePoints9 : kKbEscapeConePoints17;
        if (index <= 0 || index >= n)
        {
            outSx = 0.0f;
            outSy = 0.0f;
            return;
        }
        float stepDeg = (n == kKbEscapeConePoints9) ? 45.0f : 22.5f;
        float deg = static_cast<float>(index - 1) * stepDeg;
        kbSinCosDeg(deg, outSy, outSx);
    }

    inline void kbSolveEscapeCone(const KbHitboxParams& hit, const KbDefenderParams& def, const KbBlastZones& bz,
                                  int pointCount, KbEscapeCone& out)
    {
        int n = (pointCount == kKbEscapeConePoints9) ? kKbEscapeConePoints9 : kKbEscapeConePoints17;
        out.count = n;
        out.aliveCount = 0;
        out.noDiX = 0.0f;
        out.noDiY = 0.0f;
        out.minX = 0.0f;
        out.maxX = 0.0f;
        out.minY = 0.0f;
        out.maxY = 0.0f;
        out.spanX = 0.0f;
        out.spanY = 0.0f;
        out.maxRadius = 0.0f;
        out.pad[0] = 0u;
        out.pad[1] = 0u;
        out.pad[2] = 0u;

        KbLaunchResult launch = kbComputeLaunch(hit, def);
        KbDiInput di;
        di.asdiX = 0.0f;
        di.asdiY = 0.0f;
        di.sdiX = 0.0f;
        di.sdiY = 0.0f;
        di.sdiPulses = 0;
        KbTrajectoryResult tr;

        for (int i = 0; i < kKbEscapeConePoints17; i++)
        {
            if (i >= n)
            {
                out.endX[i] = 0.0f;
                out.endY[i] = 0.0f;
                out.killed[i] = static_cast<u8>(0);
                continue;
            }
            kbEscapeConeStick(i, n, di.diX, di.diY);
            kbSimulateFromLaunchOut(launch, hit, def, bz, di, tr);
            out.endX[i] = tr.endX;
            out.endY[i] = tr.endY;
            out.killed[i] = static_cast<u8>(tr.killed ? 1 : 0);
            if (!tr.killed)
            {
                out.aliveCount++;
            }
            if (i == 0)
            {
                out.noDiX = tr.endX;
                out.noDiY = tr.endY;
                out.minX = tr.endX;
                out.maxX = tr.endX;
                out.minY = tr.endY;
                out.maxY = tr.endY;
            }
            else
            {
                if (tr.endX < out.minX) out.minX = tr.endX;
                if (tr.endX > out.maxX) out.maxX = tr.endX;
                if (tr.endY < out.minY) out.minY = tr.endY;
                if (tr.endY > out.maxY) out.maxY = tr.endY;
            }
        }

        out.spanX = out.maxX - out.minX;
        out.spanY = out.maxY - out.minY;

        float maxSq = 0.0f;
        for (int i = 1; i < n; i++)
        {
            float dx = out.endX[i] - out.noDiX;
            float dy = out.endY[i] - out.noDiY;
            float sq = dx * dx + dy * dy;
            if (sq > maxSq)
            {
                maxSq = sq;
            }
        }
        out.maxRadius = kbSqrt(maxSq);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
}
}
