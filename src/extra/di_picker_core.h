#pragma once

#include <types.h>

#include "main/game/match.h"
#include "main/settings.h"
#include "shared/game/status_ids.h"
#include "shared/game/stick.h"
#include "shared/math_util.h"

// Pure DI guide vector solvers, quantization helpers, and physics-window
// guide lifetime logic. Header-only and free of double-quoted string literals
// so both di_display.cpp and PC host tests share the exact same math.
namespace tm {
namespace extra {
    struct DiVectorResult {
        float dx;
        float dy;
        bool overridden;
    };

    inline float diPickerSqrt(float v)
    {
        return game::stickRoot(v);
    }

    inline void diClampRadius(float& x, float& y, float radius)
    {
        game::clampVec2(x, y, radius);
    }

    inline void diNormalizeUnit(float& x, float& y)
    {
        game::clampVec2(x, y, 1.0f);
    }

    // Max Survival DI: exact perpendicular turning the launch upward and inward.
#ifdef __MWERKS__
#pragma dont_inline on
#endif
    inline DiVectorResult resolveSurvivalDi(float kx, float ky, float posX, float stageCenterX, float facing)
    {
        static const float kDiag = 0.70710678f;
        float nx = 0.0f;
        float ny = 0.0f;
        float len = game::unitVec2(kx, ky, nx, ny);
        if (len == 0.0f)
        {
            kx = 0.0f;
            ky = 0.0f;
        }
        float away = (kx > 0.01f) ? 1.0f : (kx < -0.01f) ? -1.0f
                   : (math::isFinitef(posX) && math::isFinitef(stageCenterX) && posX != stageCenterX)
                         ? (posX > stageCenterX ? 1.0f : -1.0f)
                         : (facing < 0.0f ? -1.0f : 1.0f);
        DiVectorResult r = {0.0f, 0.0f, true};
        if (len >= 0.0f && len < 0.0001f)
        {
            r.dx = -away * kDiag;
            r.dy = kDiag;
        }
        else if (kx > 0.001f)
        {
            r.dx = -ny;
            r.dy = nx;
        }
        else if (kx < -0.001f)
        {
            r.dx = ny;
            r.dy = -nx;
        }
        else
        {
            r.dx = -away;
            r.dy = 0.0f;
        }
        return r;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // Max Combo DI: exact opposite perpendicular to Survival DI (turns launch
    // downward and outward).
    inline DiVectorResult resolveMaxComboDi(float kx, float ky, float posX, float stageCenterX, float facing)
    {
        DiVectorResult surv = resolveSurvivalDi(kx, ky, posX, stageCenterX, facing);
        DiVectorResult r;
        r.dx = -surv.dx;
        r.dy = -surv.dy;
        r.overridden = true;
        return r;
    }

    // Opt-in DI guide bit queries (DiGuideMode: Off / Survival / Surv+Combo / All+NoDI).
    inline bool diGuideWantsSurvival(u8 guideMode)
    {
        return guideMode >= main::kDiGuideSurvival && guideMode < main::kDiGuideModeCount;
    }

    inline bool diGuideWantsCombo(u8 guideMode)
    {
        return guideMode >= main::kDiGuideSurvivalCombo && guideMode < main::kDiGuideModeCount;
    }

    inline bool diGuideWantsNoDi(u8 guideMode)
    {
        return guideMode >= main::kDiGuideAll && guideMode < main::kDiGuideModeCount;
    }

    enum {
        kDiGuideFadeFrames = 6,
        kDiGuideQuantScale = 32 // 1/32 world unit (~0.031) precision in [-1023, +1023]
    };

    inline s16 diQuantizeCoord(float v)
    {
        if (!(v == v))
        {
            return 0;
        }
        float s = v * static_cast<float>(kDiGuideQuantScale);
        return static_cast<s16>(math::clampFloatToS32(s >= 0.0f ? (s + 0.5f) : (s - 0.5f), -32760, 32760));
    }

    inline float diDequantizeCoord(s16 q)
    {
        return static_cast<float>(q) * (1.0f / static_cast<float>(kDiGuideQuantScale));
    }

    // True when cached post-hitlag DI guides must immediately enter quick-fade:
    // hitstun ended (drift/action), stage landing after aerial launch, ledge grab,
    // down/tech state, or a new hit replacing hitstun.
    inline bool diGuideShouldTerminate(int hitstun, int lastHitstun, bool grounded, bool launchedGrounded, int status)
    {
        if (hitstun <= 0) return true;
        if (lastHitstun > 0 && hitstun > lastHitstun) return true;
        if (grounded && !launchedGrounded) return true;
        // Cliff_Catch_Move (0x73), Cliff_Catch (0x74), Cliff_Wait (0x75), Cliff_Attack (0x76)
        if (status >= game::kStatusCliffCatchMove && status <= game::kStatusCliffAttack) return true;
        // Down / DownStand (0x4A..0x53) and Passive tech states (0x60..0x64)
        if ((status >= game::kStatusDown && status <= game::kStatusDownStandAttack)
            || (status >= game::kStatusPassive && status <= game::kStatusPassiveCeil))
        {
            return true;
        }
        return false;
    }

    // Smooth opacity multiplier for cached guides: gently tapers 1.0 -> 0.50 while
    // locked in hitstun (preserving 480i CRT readability), then quick-fades over
    // kDiGuideFadeFrames when terminated.
    inline float diGuideAlphaScale(int hitstun, int initialHitstun, bool active, u8 fadeTicks)
    {
        if (active)
        {
            if (initialHitstun <= 0) return 1.0f;
            float frac = static_cast<float>(hitstun) / static_cast<float>(initialHitstun);
            if (frac < 0.0f) frac = 0.0f;
            if (frac > 1.0f) frac = 1.0f;
            return 0.50f + 0.50f * frac;
        }
        if (fadeTicks > 0u)
        {
            float frac = static_cast<float>(fadeTicks) / static_cast<float>(kDiGuideFadeFrames);
            if (frac > 1.0f) frac = 1.0f;
            return 0.50f * frac;
        }
        return 0.0f;
    }

    // 2D unit-circle DI Compass entrypoints (kept for module linkage).
    void diCompassDraw(const game::MatchState& match, bool menuOpen);
    bool diCompassVisible(const game::MatchState& match, bool menuOpen);
}
}
