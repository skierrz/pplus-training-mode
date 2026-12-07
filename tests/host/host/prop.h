#pragma once

#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <types.h>

#include "host/test.h"

// Lightweight deterministic C++03 property-testing PRNG, TM_FUZZ_ITERS /
// TM_FUZZ_SEED scaling, and adversarial IEEE-754 / integer edge generators
// shared across all host property and fuzz suites.
namespace host {
namespace prop {
    inline int envFuzzIters(int baseIters)
    {
        const char* env = getenv("TM_FUZZ_ITERS");
        if (env == NULL || *env == '\0')
        {
            return baseIters;
        }
        int parsed = atoi(env);
        return parsed > 0 ? parsed : baseIters;
    }

    inline u32 envFuzzSeed(u32 salt)
    {
        u32 base = 0x544D465Au;
        const char* env = getenv("TM_FUZZ_SEED");
        if (env != NULL && *env != '\0')
        {
            base = static_cast<u32>(strtoul(env, NULL, 0));
        }
        u32 mixed = base ^ (salt * 0x9E3779B9u + 0x85EBCA6Bu);
        return mixed != 0u ? mixed : 0x9E3779B9u;
    }

    inline float makeFloatBits(u32 bits)
    {
        float f = 0.0f;
        memcpy(&f, &bits, sizeof(f));
        return f;
    }

    inline bool isFiniteFloat(float v)
    {
        u32 bits = 0u;
        memcpy(&bits, &v, sizeof(bits));
        return ((bits >> 23) & 0xFFu) != 0xFFu;
    }

    inline float makeNaN()
    {
        return makeFloatBits(0x7FC00000u);
    }

    inline float makeNegNaN()
    {
        return makeFloatBits(0xFFC00000u);
    }

    inline float makeSNaN()
    {
        return makeFloatBits(0x7FA00000u);
    }

    inline float makeInf(bool neg)
    {
        return makeFloatBits(neg ? 0xFF800000u : 0x7F800000u);
    }

    inline float makeNegZero()
    {
        return makeFloatBits(0x80000000u);
    }

    inline float makeSubnormal(bool neg)
    {
        return makeFloatBits(neg ? 0x80000001u : 0x00000001u);
    }

    inline u32 mixSeedWithEnv(u32 salt)
    {
        const char* env = getenv("TM_FUZZ_SEED");
        if (env == NULL || *env == '\0')
        {
            return salt != 0u ? salt : 0x9E3779B9u;
        }
        return envFuzzSeed(salt);
    }

    struct Rng {
        u32 state;

        explicit Rng(u32 seed) : state(mixSeedWithEnv(seed))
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
            u32 diff = hi - lo;
            if (diff == 0xFFFFFFFFu)
            {
                return next();
            }
            return lo + (next() % (diff + 1u));
        }

        int intRange(int lo, int hi)
        {
            if (hi <= lo)
            {
                return lo;
            }
            u32 diff = static_cast<u32>(hi) - static_cast<u32>(lo);
            if (diff == 0xFFFFFFFFu)
            {
                return static_cast<int>(next());
            }
            return static_cast<int>(static_cast<u32>(lo) + (next() % (diff + 1u)));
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

        // Adversarial IEEE-754 float covering NaN, sNaN, +/-Inf, -0.0f,
        // subnormals, overflow-on-square (1e20f..FLT_MAX), and normal values.
        float hostileFloat()
        {
            static const u32 kBits[] = {
                0x00000000u, // +0.0f
                0x80000000u, // -0.0f
                0x00000001u, // +min subnormal
                0x80000001u, // -min subnormal
                0x007FFFFFu, // +max subnormal
                0x00800000u, // +FLT_MIN
                0x80800000u, // -FLT_MIN
                0x34000000u, // ~1.19e-7f
                0xB4000000u, // ~-1.19e-7f
                0x3F800000u, // +1.0f
                0xBF800000u, // -1.0f
                0x461C4000u, // 10000.0f
                0xC61C4000u, // -10000.0f
                0x501502F9u, // 1e10f
                0x60AD78ECu, // 1e20f (x*x overflows to +Inf)
                0xE0AD78ECu, // -1e20f
                0x7149F2CAu, // 1e30f
                0xF149F2CAu, // -1e30f
                0x7F7FFFFFu, // +FLT_MAX
                0xFF7FFFFFu, // -FLT_MAX
                0x7F800000u, // +Inf
                0xFF800000u, // -Inf
                0x7FC00000u, // +qNaN
                0xFFC00000u, // -qNaN
                0x7FA00000u  // +sNaN
            };
            u32 pick = next() % 32u;
            if (pick < (sizeof(kBits) / sizeof(kBits[0])))
            {
                return makeFloatBits(kBits[pick]);
            }
            if (pick < 29u)
            {
                return floatRange(-500.0f, 500.0f);
            }
            return makeFloatBits(next());
        }

        int hostileInt()
        {
            static const int kEdges[] = {
                0, 1, -1, 2, -2, 127, -128, 255, 256, 32767, -32768,
                65535, 65536, -65536, INT_MAX - 1, INT_MAX, INT_MIN + 1, INT_MIN
            };
            if (coin(65u))
            {
                return kEdges[next() % (sizeof(kEdges) / sizeof(kEdges[0]))];
            }
            return static_cast<int>(next());
        }

        u32 hostileU32()
        {
            static const u32 kEdges[] = {
                0u, 1u, 2u, 3u, 4u, 7u, 8u, 15u, 16u, 31u, 32u, 63u, 64u,
                255u, 256u, 65535u, 65536u, 0x7FFFFFFFu, 0x80000000u,
                0xFFFFFFFEu, 0xFFFFFFFFu
            };
            if (coin(65u))
            {
                return kEdges[next() % (sizeof(kEdges) / sizeof(kEdges[0]))];
            }
            return next();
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
}
}
