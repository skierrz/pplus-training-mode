#pragma once

#include <stddef.h>
#include <types.h>

#include "main/cpu/actions.h"
#include "main/cpu/cpu_settings.h"
#include "main/cpu/fighter_input.h"
#include "main/game/status_ids.h"

// Pure host-testable CPU Auto L-Cancel eligibility and SHFFL / FFL timing
// script builder.
//
// P+ 3.2.1 L-Cancel rules (Source/Project+/L-Cancel.asm:39-196):
//  - In AttackAir (0x33), a fresh Guard press (bit 0x8 in held & pressed) sets
//    LA-Basic[90] (0x1000005A) to 7 (or 8 during hitstop in execStop).
//  - execStatus decrements LA-Basic[90] each non-hitlag frame (it goes <= 0
//    when expired or never pressed).
//  - On landing into LandingAttackAir (0x18), LA-Basic[90] > 0 halves landing
//    lag and triggers the white flash for all characters including tethers.
//  - Guard (0x8) must never fire during IASA (or the frame IASA opens) or
//    outside AttackAir so the CPU never airdodges (EscapeAir 0x21) or Zairs
//    (AttackAirCatch 0x7F).
namespace tm {
namespace cpu {
    enum {
        // Guard injected up to 5 frames before predicted landing (2f margin inside
        // P+'s 7-frame LA-Basic[90] window).
        kAutoLCancelLead = 5,
        // Interrupt groups that would let a Guard press trigger EscapeAir or Zair.
        kAutoLCancelUnsafeGroups = (1u << game::kGroupAirEscape) | (1u << game::kGroupAirLasso)
                                   | (1u << game::kGroupAirAttack),
        // Maximum Step entries emitted by buildShfflScript() including TM_END.
        kMaxShfflSteps = 20,
        // Number of alternating down/neutral fastfall flick pairs.
        kShfflFlickPairs = 5,
        // Aerial / fastfall frame delays per timing preset.
        kShfflEarlyAerialDelay = 2,
        kShfflEarlyFfDelay = 1,
        kShfflNormalAerialDelay = 4,
        kShfflNormalFfDelay = 2,
        // Post-apex delay for Late FFL when starting in tumble (cannot fastfall
        // in tumble before the aerial leaves Damage_Fall).
        kShfflLateTumbleDelay = 4
    };

    const float kAutoLCancelNearHeight = 4.0f;

    struct AutoLCancelInput {
        bool enabled;
        int status;
        bool air;
        bool canActNow;
        int actInFrames;       // -1 unknown, 0 actionable now, 1 opens this coming frame
        int hitlag;
        int lCancelTimer;      // LA-Basic[90] (0x1000005A): > 0 means active window
        bool prevGuardHeld;    // (lastButtons & kGuard) != 0
        bool attackPressed;    // (out.buttons & kAttack) != 0
        float vy;
        int framesToLand;      // 0..kAutoLCancelLead from real ground rays only (no fallback groundY), else -1
        bool hasGround;
        float heightAboveGround;
    };

    // Resolves effective vertical speed for airborne landing prediction when
    // pos.y - prevPos.y (`vVy`) collapses to 0 during hitlag or on the first
    // frame out of hitlag. Prefers live kinetic gravity speed and cached
    // pre-hitlag fall velocity so Auto L-Cancel never misses after shield/hit
    // hitlag or frame-1 fastfalls.
    inline float effectiveAutoLCancelVy(float vVy, float airVy, bool hasGravity, float gravSpeedY, int hitlag,
                                        int prevHitlag)
    {
        if (hitlag > 0 || prevHitlag > 0)
        {
            float best = hasGravity ? gravSpeedY : vVy;
            if (airVy < 0.0f && (best >= 0.0f || airVy < best))
            {
                best = airVy;
            }
            return best;
        }
        if (hasGravity && gravSpeedY < vVy)
        {
            return gravSpeedY;
        }
        return vVy;
    }

    inline bool shouldAutoLCancel(const AutoLCancelInput& in)
    {
        if (!in.enabled || in.status != game::kStatusAttackAirFirst || !in.air)
        {
            return false;
        }
        if (in.canActNow || in.actInFrames == 0 || in.actInFrames == 1)
        {
            return false;
        }
        if (in.hitlag > 1 || in.lCancelTimer > 0 || in.prevGuardHeld || in.attackPressed)
        {
            return false;
        }
        if (in.framesToLand >= 0 && in.framesToLand <= kAutoLCancelLead)
        {
            return true;
        }
        return (in.vy <= 0.0f || in.hitlag == 1) && in.hasGround && in.heightAboveGround >= -1.0f
               && in.heightAboveGround <= kAutoLCancelNearHeight;
    }

    // Resolves kShfflRandom (4) to 0..3 via `roll`; invalid values fall back to
    // kShfflFramePerfect (0).
    inline u8 resolveShfflTiming(u8 setting, u32 roll)
    {
        if (setting == kShfflRandom)
        {
            return static_cast<u8>(roll % 4u);
        }
        return setting < kShfflRandom ? setting : static_cast<u8>(kShfflFramePerfect);
    }

    inline Step makeStep(u16 buttons, s8 x, s8 y, u8 ref, u8 frames, u8 until)
    {
        Step s = {buttons, x, y, ref, frames, until, 0};
        return s;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    inline void pushShfflStep(Step* out, int& n, int limit, u16 buttons, s8 x, s8 y, u8 ref, u8 frames, u8 until)
    {
        if (n < limit)
        {
            Step& s = out[n++];
            s.buttons = buttons;
            s.x = x;
            s.y = y;
            s.ref = ref;
            s.frames = frames;
            s.until = until;
            s.reserved = 0;
        }
    }

    inline void pushShfflWait(Step* out, int& n, int limit, u8 frames, u8 until)
    {
        pushShfflStep(out, n, limit, 0, 0, 0, kRefAbs, frames, until);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // Populates `out[0..n-1]` (terminated with a 0-frame sentinel) for a SHFFL
    // (`shortHop == true`) or FFL (`shortHop == false`) aerial under
    // `timingSetting`. Returns the number of steps written including the
    // terminator (0 if `out == NULL` or `cap < 2`).
    static inline int buildShfflScript(Step* out, int cap, const Step& aerial, bool shortHop, u8 timingSetting,
                                       u32 roll, u8* resolvedTimingOut = NULL)
    {
        u8 timing = resolveShfflTiming(timingSetting, roll);
        if (resolvedTimingOut != NULL)
        {
            *resolvedTimingOut = timing;
        }
        if (out == NULL || cap < 2)
        {
            return 0;
        }
        int n = 0;
        const int limit = cap - 1;
        const u8 fallWait = shortHop ? 60 : 240;

        if (shortHop)
        {
            pushShfflStep(out, n, limit, button::kJump, 0, 0, kRefAbs, 1, kUntilNone);
            pushShfflWait(out, n, limit, 30, kUntilTakeoff);
        }

        if (timing == kShfflLate)
        {
            if (shortHop)
            {
                // Leave Jump_Squat cleanly on the takeoff frame before checking kUntilFalling.
                pushShfflWait(out, n, limit, 1, kUntilNone);
            }
            pushShfflWait(out, n, limit, fallWait, kUntilFalling);
            if (!shortHop)
            {
                // Post-apex delay for Late FFL so the aerial lands later than Frame-Perfect/Normal.
                pushShfflWait(out, n, limit, kShfflLateTumbleDelay, kUntilNone);
            }
            // Late shield-pressure aerial at apex, followed immediately by fastfall.
            pushShfflStep(out, n, limit, aerial.buttons, aerial.x, aerial.y, aerial.ref, 1, kUntilNone);
        }
        else
        {
            static const u8 kAerialDelay[3] = {0, kShfflEarlyAerialDelay, kShfflNormalAerialDelay};
            static const u8 kFfDelay[3] = {0, kShfflEarlyFfDelay, kShfflNormalFfDelay};
            u8 aerialDelay = timing < 3 ? kAerialDelay[timing] : 0;
            u8 ffDelay = timing < 3 ? kFfDelay[timing] : 0;
            if (aerialDelay > 0)
            {
                pushShfflWait(out, n, limit, aerialDelay, kUntilNone);
            }
            pushShfflStep(out, n, limit, aerial.buttons, aerial.x, aerial.y, aerial.ref, 1, kUntilNone);
            pushShfflWait(out, n, limit, fallWait, kUntilFalling);
            if (ffDelay > 0)
            {
                pushShfflWait(out, n, limit, ffDelay, kUntilNone);
            }
        }

        for (int i = 0; i < kShfflFlickPairs && n + 1 < limit; i++)
        {
            pushShfflStep(out, n, limit, 0, 0, -100, kRefAbs, 1, kUntilFastfall);
            pushShfflWait(out, n, limit, 1, kUntilFastfall);
        }

        pushShfflWait(out, n, cap, 0, kUntilNone);
        return n;
    }
}
}
