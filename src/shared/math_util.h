#pragma once

#include <types.h>

// Header-only C++03 pure math and big-endian byte-slice helpers shared across
// stub, main, menu, extra, and host unit tests.
namespace tm {
namespace math {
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
        return v < lo ? lo : (v > hi ? hi : v);
    }

    inline int absi(int v)
    {
        return v < 0 ? -v : v;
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
