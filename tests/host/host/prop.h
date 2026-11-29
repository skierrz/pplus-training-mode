#pragma once

#include <limits.h>
#include <math.h>
#include <string.h>
#include <types.h>

#include "host/test.h"

// Lightweight deterministic C++03 property-testing PRNG and edge-value helpers
// for randomized and exhaustive host invariant suites.
namespace host {
namespace prop {
    struct Rng {
        u32 state;

        explicit Rng(u32 seed) : state(seed != 0u ? seed : 0x9E3779B9u)
        {
        }

        u32 next()
        {
            u32 x = state;
            x ^= x << 13;
            x ^= x >> 17;
            x ^= x << 5;
            state = x;
            return x;
        }

        u32 u32Range(u32 lo, u32 hi)
        {
            if (hi <= lo)
            {
                return lo;
            }
            u32 span = hi - lo + 1u;
            if (span == 0u)
            {
                return next();
            }
            return lo + (next() % span);
        }

        int intRange(int lo, int hi)
        {
            if (hi <= lo)
            {
                return lo;
            }
            u32 span = static_cast<u32>(hi - lo) + 1u;
            return lo + static_cast<int>(next() % span);
        }

        bool coin(u32 pctTrue = 50u)
        {
            return (next() % 100u) < pctTrue;
        }

        float float01()
        {
            return static_cast<float>(next() & 0x00FFFFFFu) / 16777216.0f;
        }

        float floatRange(float lo, float hi)
        {
            return lo + (hi - lo) * float01();
        }

        void fillBytes(void* dst, u32 n)
        {
            u8* p = static_cast<u8*>(dst);
            for (u32 i = 0; i < n; i++)
            {
                p[i] = static_cast<u8>(next() & 0xFFu);
            }
        }

        // Edge-biased 32-bit sequence number covering wraparound around UINT32_MAX.
        u32 edgeSequence()
        {
            static const u32 kEdges[] = {
                1u, 2u, 3u, 10u, 0x7FFFFFFEu, 0x7FFFFFFFu, 0x80000000u,
                0xFFFFFFFDu, 0xFFFFFFFEu, 0xFFFFFFFFu
            };
            if (coin(40u))
            {
                return kEdges[next() % (sizeof(kEdges) / sizeof(kEdges[0]))];
            }
            u32 v = next();
            return v == 0u ? 1u : v;
        }
    };

    inline bool isFiniteFloat(float v)
    {
        u32 bits = 0u;
        memcpy(&bits, &v, sizeof(bits));
        return ((bits >> 23) & 0xFFu) != 0xFFu;
    }

    inline float makeNaN()
    {
        u32 bits = 0x7FC00000u;
        float f = 0.0f;
        memcpy(&f, &bits, sizeof(f));
        return f;
    }

    inline float makeInf(bool neg)
    {
        u32 bits = neg ? 0xFF800000u : 0x7F800000u;
        float f = 0.0f;
        memcpy(&f, &bits, sizeof(f));
        return f;
    }
}
}
