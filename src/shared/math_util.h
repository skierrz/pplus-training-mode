#pragma once

#include <types.h>

// Header-only C++03 pure math and big-endian byte-slice helpers shared across
// stub, main, menu, extra, and host unit tests.
namespace tm {
namespace math {
#if defined(__MWERKS__) && defined(TM_MODULE_EXTRA) && !defined(TM_EXTRA_OUTOFLINE_IMPL)
    bool isFinitef(float v);
    bool inCoordRange(float v);
    bool vec3InCoordRange(const float p[3]);
#else
#if defined(__MWERKS__) && defined(TM_EXTRA_OUTOFLINE_IMPL)
    bool isFinitef(float v)
#else
    inline bool isFinitef(float v)
#endif
    {
        return (v - v) == 0.0f;
    }

#if defined(__MWERKS__) && defined(TM_EXTRA_OUTOFLINE_IMPL)
    bool inCoordRange(float v)
#else
    inline bool inCoordRange(float v)
#endif
    {
        return v >= -1.0e6f && v <= 1.0e6f;
    }

#if defined(__MWERKS__) && defined(TM_EXTRA_OUTOFLINE_IMPL)
    bool vec3InCoordRange(const float p[3])
#else
    inline bool vec3InCoordRange(const float p[3])
#endif
    {
        return p[0] >= -1.0e6f && p[0] <= 1.0e6f
               && p[1] >= -1.0e6f && p[1] <= 1.0e6f
               && p[2] >= -1.0e6f && p[2] <= 1.0e6f;
    }
#endif

    inline float absf(float v)
    {
        return v < 0.0f ? -v : v;
    }

    inline float signf(float v)
    {
        return v < 0.0f ? -1.0f : 1.0f;
    }

    inline float minf(float a, float b)
    {
        return a < b ? a : b;
    }

    inline float maxf(float a, float b)
    {
        return a > b ? a : b;
    }

    inline float clampf(float v, float lo, float hi)
    {
        if (!(v > lo))
        {
            return lo;
        }
        return v > hi ? hi : v;
    }

#if defined(__MWERKS__) && defined(TM_MODULE_EXTRA) && !defined(TM_EXTRA_OUTOFLINE_IMPL)
    s32 clampFloatToS32(float v, s32 lo, s32 hi);
#else
#if defined(__MWERKS__) && defined(TM_EXTRA_OUTOFLINE_IMPL)
    s32 clampFloatToS32(float v, s32 lo, s32 hi)
#else
    inline s32 clampFloatToS32(float v, s32 lo, s32 hi)
#endif
    {
        if (!(v > static_cast<float>(lo)))
        {
            return lo;
        }
        if (v >= static_cast<float>(hi))
        {
            return hi;
        }
        return static_cast<s32>(v);
    }
#endif

    inline int absi(int v)
    {
        if (v < 0)
        {
            return v == (-2147483647 - 1) ? 2147483647 : -v;
        }
        return v;
    }

    inline int mini(int a, int b)
    {
        return a < b ? a : b;
    }

    inline int maxi(int a, int b)
    {
        return a > b ? a : b;
    }

    inline int clampi(int v, int lo, int hi)
    {
        return v < lo ? lo : (v > hi ? hi : v);
    }

    inline u8 clampU8(s32 v)
    {
        return v < 0 ? static_cast<u8>(0) : (v > 255 ? static_cast<u8>(255) : static_cast<u8>(v));
    }

    inline s8 clampS8(int v)
    {
        return v > 127 ? static_cast<s8>(127) : (v < -128 ? static_cast<s8>(-128) : static_cast<s8>(v));
    }

    inline u16 clampU16(s32 v, s32 lo = 0)
    {
        if (v < lo)
        {
            v = lo;
        }
        return v > 65535 ? static_cast<u16>(65535) : static_cast<u16>(v);
    }

    inline u16 be16(const u8* p)
    {
        return static_cast<u16>((static_cast<u16>(p[0]) << 8) | static_cast<u16>(p[1]));
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    inline u32 be32(const u8* p)
    {
        return (static_cast<u32>(p[0]) << 24) | (static_cast<u32>(p[1]) << 16) | (static_cast<u32>(p[2]) << 8)
               | static_cast<u32>(p[3]);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    inline s32 beS32(const u8* p)
    {
        return static_cast<s32>(be32(p));
    }

    inline void putBe16(u8* p, u16 v)
    {
        p[0] = static_cast<u8>(v >> 8);
        p[1] = static_cast<u8>(v);
    }

    inline void putBe32(u8* p, u32 v)
    {
        p[0] = static_cast<u8>(v >> 24);
        p[1] = static_cast<u8>(v >> 16);
        p[2] = static_cast<u8>(v >> 8);
        p[3] = static_cast<u8>(v);
    }
}
}
