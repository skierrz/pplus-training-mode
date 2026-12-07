#pragma once

#include <string.h>
#include <types.h>

#include "shared/math_util.h"

// A GameCube main stick (pad units) at P+'s scale, as the fighter's stick is
// made before Brawl's dead zone: IpHuman::update -> clampStick (0x8004819C,
// read in a P+ 3.2.1 memory dump). Beyond 100 units from the centre P+ puts
// it back on that circle and cuts it to whole units ("Directional Input
// Capped at Distance of 1" [Magus], DirectionalInput.asm:1-44), then times
// 0.010325 (:46-47; Brawl's is 0.0125), each axis clamped to -1..1. Brawl's
// 0.28 dead zone (applied next) is left out so raw pre-deadzone stick values
// remain visible. P+ scales by the hardware's square-root estimate;
// this uses an exact one, so a capped stick may differ by a unit (unchecked).
// Header only: both modules and the PC tests use it.
namespace tm {
namespace game {
    const float kStickScale = 0.010325f;
    const float kStickCap = 100.0f;

    inline float stickClamp(float v)
    {
        return math::clampf(v, -1.0f, 1.0f);
    }

#if defined(__MWERKS__) && defined(TM_MODULE_EXTRA) && !defined(TM_EXTRA_OUTOFLINE_IMPL)
    float stickRoot(float v);
    float unitVec2(float x, float y, float& nx, float& ny);
    void clampVec2(float& x, float& y, float radius);
#else
#if defined(__MWERKS__) && defined(TM_EXTRA_OUTOFLINE_IMPL)
    float stickRoot(float v)
#else
    inline float stickRoot(float v)
#endif
    {
        if (!(v > 0.0f) || ((v - v) != 0.0f))
        {
            return 0.0f;
        }
        union {
            float f;
            u32 u;
        } conv;
        conv.f = v;
        conv.u = (conv.u + 0x3F800000u) >> 1;
        float r = conv.f;
        for (int i = 0; i < 4; i++)
        {
            r = 0.5f * (r + v / r);
        }
        return r;
    }

    // Overflow-safe, NaN/Inf-safe 2D unit direction + length helper.
    // Returns > 0 (finite length) when finite non-zero, -1.0f when unit vector
    // is valid but length overflows float, or 0.0f on zero/NaN/Inf input.
#if defined(__MWERKS__) && defined(TM_EXTRA_OUTOFLINE_IMPL)
    float unitVec2(float x, float y, float& nx, float& ny)
#else
    inline float unitVec2(float x, float y, float& nx, float& ny)
#endif
    {
        nx = 0.0f;
        ny = 0.0f;
        if (((x - x) != 0.0f) || ((y - y) != 0.0f))
        {
            return 0.0f;
        }
        float m = math::maxf(math::absf(x), math::absf(y));
        if (!(m > 0.0f))
        {
            return 0.0f;
        }
        float sx = x / m;
        float sy = y / m;
        float sLen = stickRoot(sx * sx + sy * sy);
        nx = sx / sLen;
        ny = sy / sLen;
        float res = m * sLen;
        return ((res - res) == 0.0f) ? res : -1.0f;
    }

#if defined(__MWERKS__) && defined(TM_EXTRA_OUTOFLINE_IMPL)
    void clampVec2(float& x, float& y, float radius)
#else
    inline void clampVec2(float& x, float& y, float radius)
#endif
    {
        float nx = 0.0f;
        float ny = 0.0f;
        float len = (radius >= 0.0f && ((radius - radius) == 0.0f)) ? unitVec2(x, y, nx, ny) : 0.0f;
        if (len == 0.0f)
        {
            x = 0.0f;
            y = 0.0f;
        }
        else if (len < 0.0f || len > radius)
        {
            x = nx * radius;
            y = ny * radius;
        }
    }
#endif

    // Overflow-safe, NaN/Inf-safe 2D Euclidean length (returns 0 on non-finite or overflow).
    inline float vec2Len(float x, float y)
    {
        float nx = 0.0f;
        float ny = 0.0f;
        float len = unitVec2(x, y, nx, ny);
        return len > 0.0f ? len : 0.0f;
    }

    inline void mainStick(s8 px, s8 py, float* x, float* y)
    {
        float fx = px;
        float fy = py;
        float d = fx * fx + fy * fy;
        if (d > kStickCap * kStickCap)
        {
            float k = kStickCap / stickRoot(d);
            fx = static_cast<float>(static_cast<int>(fx * k));
            fy = static_cast<float>(static_cast<int>(fy * k));
        }
        *x = stickClamp(fx * kStickScale);
        *y = stickClamp(fy * kStickScale);
    }

    // The C-stick at P+'s scale: its analogue C-stick variables (instance
    // work floats 34-35; x is made relative to the fighter's facing there,
    // not here) are the C-stick times 0.011775 (0x3C40EBEE), clamped
    // to -1..1, no cap or dead zone ("Analog C-Stick, L R, & Light-Shield
    // Button Stored as Variables" [Magus, DukeItOut], ButtonPresses.asm:381-
    // 424): full at about 85 units.
    const float kCStickScale = 0.011775f;

    inline void cStick(s8 px, s8 py, float* x, float* y)
    {
        *x = stickClamp(px * kCStickScale);
        *y = stickClamp(py * kCStickScale);
    }
}
}
