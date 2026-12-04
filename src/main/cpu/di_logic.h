#pragma once

#include <types.h>

#include "main/cpu/cpu_settings.h"
#include "main/game/status_ids.h"
#include "shared/game/stick.h"

// Pure host-testable CPU Trajectory DI calculation for all 10 Tdi modes and
// hitstun-end edge detection. Keeps existing 0..4 indices (Random, In, Out,
// Survival, None) bit-for-bit stable while adding Combo, Slight Random,
// Slight Away, Down & Away, and Custom 2D stick vectors.
namespace tm {
namespace cpu {
    // True on the exact first frame hitstun hits 0 after hitstun >= 1 (including
    // crouch-cancel / weak-hit skips from >1 straight to 0), EXCEPT while locked
    // in Landing / LandingLight lag (where canAct() uses Landing_Frame instead)
    // or in a tech / wall-ceil bonk animation (Passive..StopCeil, 0x60..0x66).
    inline bool cpuJustOut(bool havePrev, int prevHitstun, int hitstun, int hitlag, bool air, int status)
    {
        const bool landing = !air && (status == game::kStatusLanding || status == game::kStatusLandingLight);
        const bool lockedTechOrBonk = status >= game::kStatusPassive && status <= game::kStatusStopCeil;
        return havePrev && prevHitstun >= 1 && hitstun == 0 && hitlag == 0 && !landing && !lockedTechOrBonk;
    }

    static inline int resolveRandomTdi(u32 roll)
    {
        static const u8 kPick[7] = {
            kTdiInwards, kTdiOutwards, kTdiSurvival, kTdiCombo, kTdiSlightAway, kTdiDownAway, kTdiNone
        };
        return kPick[roll % 7u];
    }

    // Normalizes launch vector (kx, ky) safely against zero, subnormal, NaN,
    // and Inf components; falls back to (fallbackX, fallbackY) when degenerate.
    static inline void safeNormalizeKb(float kx, float ky, float fallbackX, float fallbackY, float& ux, float& uy,
                                       float& outLen)
    {
        float sq = kx * kx + ky * ky;
        // Negated range checks catch NaN, Inf, subnormals (sq <= 1e-12f), and
        // magnitudes past game::stickRoot's 24-iteration convergence domain (1e12f).
        if (!(sq > 1e-12f && sq < 1e12f))
        {
            kx = fallbackX;
            ky = fallbackY;
            sq = kx * kx + ky * ky;
            if (!(sq > 1e-12f && sq < 1e12f))
            {
                ux = 0.0f;
                uy = 1.0f;
                outLen = 1.0f;
                return;
            }
        }
        float len = game::stickRoot(sq);
        if (!(len > 1e-6f))
        {
            ux = 0.0f;
            uy = 1.0f;
            outLen = 1.0f;
            return;
        }
        ux = kx / len;
        uy = ky / len;
        outLen = len;
    }

    // Computes stick (outX, outY) for resolved `diKind` given normalized launch
    // unit vector (ux, uy), `toward` (+1 opponent right, -1 left), precomputed
    // `survivalTurn` (+1 CCW / -1 CW), per-hit `roll` (for Slight Random), and
    // user-pinned custom vector (customX, customY) in [-1, 1].
    static inline void computeTdiStick(int diKind, float ux, float uy, float toward, float survivalTurn, u32 roll,
                                float customX, float customY, float& outX, float& outY)
    {
        // Inwards: clockwise for an upward launch with opponent on the right,
        // counter-clockwise for a downward one.
        const float inTurn = (uy >= 0.0f ? -1.0f : 1.0f) * toward;
        float turn = 0.0f;
        float scale = 1.0f;
        switch (diKind)
        {
        case kTdiInwards:
            turn = inTurn;
            break;
        case kTdiOutwards:
            turn = -inTurn;
            break;
        case kTdiSurvival:
            turn = survivalTurn;
            break;
        case kTdiCombo:
        {
            // Pull back toward the attacker / down into combo follow-up range.
            float absUy = uy < 0.0f ? -uy : uy;
            float absUx = ux < 0.0f ? -ux : ux;
            if (absUy >= absUx * 0.25f)
            {
                turn = inTurn;
                break;
            }
            outX = toward;
            outY = -0.35f;
            return;
        }
        case kTdiSlightRandom:
        {
            // Subtle partial-magnitude DI (~0.42) across 8 cardinal/diagonal angles.
            static const float kMag = 0.42f;
            static const float kDiag = 0.297f;
            static const float kAngles[8][2] = {
                {kMag, 0.0f}, {-kMag, 0.0f}, {0.0f, kMag}, {0.0f, -kMag},
                {kDiag, kDiag}, {-kDiag, kDiag}, {kDiag, -kDiag}, {-kDiag, -kDiag}
            };
            u32 idx = roll & 7u;
            outX = kAngles[idx][0];
            outY = kAngles[idx][1];
            return;
        }
        case kTdiSlightAway:
            turn = -inTurn;
            scale = 0.42f;
            break;
        case kTdiDownAway:
            outX = -toward * 0.7071f;
            outY = -0.7071f;
            return;
        case kTdiCustom:
        {
            float x = customX;
            float y = customY;
            float sq = x * x + y * y;
            if (sq > 1.0f)
            {
                float r = sq;
                for (int i = 0; i < 5; i++)
                {
                    r = 0.5f * (r + sq / r);
                }
                x /= r;
                y /= r;
            }
            outX = x;
            outY = y;
            return;
        }
        case kTdiNone:
        default:
            outX = 0.0f;
            outY = 0.0f;
            return;
        }
        outX = (-uy * turn) * scale;
        outY = (ux * turn) * scale;
    }
}
}
