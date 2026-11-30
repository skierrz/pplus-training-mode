#pragma once

#include <types.h>

#include "main/game/status_ids.h"
#include "main/settings.h"

namespace tm {
namespace extra {
    enum {
        kTsNoFrame = -1,
        kTsMaxEvents = 8,
        kTsWavedashMaxAir = 30,
        kTsShorthopDeferFrames = 3,
        kTsShortHopFlag = 1 << 6
    };

    enum TechSparkleCue {
        kSparkleNone = 0,
        kSparklePerfectWavedash = 1,
        kSparkleShorthop = 2
    };

    // Verified strictly self-terminating (emitLife != 0xFFFF) ef_common IDs
    // from P+ 3.2.1 COMMON3.PAC BREFF v7:
    //   0x10 ef_ptc_common_smash_flash      (emitLife=1, ptclLife=5)
    //   0x5A ef_ptc_common_rip_stick        (Lip's Stick petals/stars: max 12+15f / 8+30f)
    //   0x5C ef_ptc_common_star_rod_shot    (Star Rod burst: max 12+15f / 1+30f)
    //   0x5D ef_ptc_common_star_rod_shibuki (Star Rod shimmer: 16+20f)
    //   0x7D ef_ptc_common_spflash          (emitLife=1, ptclLife=12)
    //   0x7E ef_ptc_common_warp_star_break  (Warp Star burst w/o infinite loop: max 15+25f)
    enum {
        kTsEfSmashFlash = 0x10u,
        kTsEfRipStick = 0x5Au,
        kTsEfStarRodShot = 0x5Cu,
        kTsEfStarRodShibuki = 0x5Du,
        kTsEfSpFlash = 0x7Du,
        kTsEfWarpStarBreak = 0x7Eu
    };

    struct TechSparkleEffectSpec {
        u32 effectId;
        float yOff;
        float scale;
    };

    inline TechSparkleEffectSpec resolveTechSparkleEffect(u8 cue, u8 style)
    {
        TechSparkleEffectSpec sp;
        bool isWd = cue == kSparklePerfectWavedash;
        switch (style)
        {
        case main::kSparkleStyleStarlight:
            sp.effectId = isWd ? kTsEfStarRodShot : kTsEfStarRodShibuki;
            sp.yOff = isWd ? 6.0f : 5.5f;
            sp.scale = isWd ? 0.48f : 0.44f;
            break;
        case main::kSparkleStyleBlossomSmall:
            sp.effectId = kTsEfRipStick;
            sp.yOff = isWd ? 6.0f : 5.5f;
            sp.scale = isWd ? 0.42f : 0.30f;
            break;
        case main::kSparkleStyleBlossom:
            sp.effectId = kTsEfRipStick;
            sp.yOff = isWd ? 6.5f : 6.0f;
            sp.scale = isWd ? 0.78f : 0.52f;
            break;
        case main::kSparkleStyleWarpStar:
            sp.effectId = isWd ? kTsEfWarpStarBreak : kTsEfStarRodShot;
            sp.yOff = isWd ? 6.5f : 6.0f;
            sp.scale = isWd ? 0.68f : 0.58f;
            break;
        default:
            sp.effectId = isWd ? kTsEfSpFlash : kTsEfSmashFlash;
            sp.yOff = isWd ? 6.0f : 5.0f;
            sp.scale = 0.85f;
            break;
        }
        return sp;
    }

    struct TechSparkleEvent {
        s16 status;
        s16 prev;
        u32 flags;
    };

    struct TechSparkleInput {
        s32 frame;
        u8 mode; // main::TechSparkleMode
        u8 eventCount;
        TechSparkleEvent events[kTsMaxEvents];
    };

    struct TechSparkleSlot {
        s32 jumpSquat;
        s32 air;
        s32 airdodge;
        s32 pendingShorthop;
    };

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    inline void techSparkleResetSlot(TechSparkleSlot& slot)
    {
        slot.jumpSquat = kTsNoFrame;
        slot.air = kTsNoFrame;
        slot.airdodge = kTsNoFrame;
        slot.pendingShorthop = kTsNoFrame;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    inline bool techSparkleIsImmediateShAction(int s)
    {
        return s == game::kStatusAttackAirFirst || s == game::kStatusJumpAerial || s == game::kStatusAirLasso
               || (s >= game::kStatusSpecialN && s < game::kStatusFinal);
    }

    // Steps one tracked human fighter for the finished frame and returns which
    // native ef_common cue (if any) should fire on this frame.
    //  - Perfect Wavedash: Frame-1 wavedash landing (JumpSquat -> Jump ->
    //    EscapeAir on same frame -> LandingFallSpecial). Never emits Shorthop.
    //  - Shorthop: JumpSquat -> Jump with kShortHopFlag set when no EscapeAir
    //    occurs on the takeoff frame.
    //  - Both: defers the Shorthop cue across kTsShorthopDeferFrames (3f) unless
    //    an aerial/special starts immediately, so 1f/2f/3f shorthop-button
    //    wavedashes never double-fire or falsely trigger the Shorthop sparkle.
    inline u8 stepTechSparkle(TechSparkleSlot& slot, const TechSparkleInput& in)
    {
        if (in.mode == main::kTechSparkleOff)
        {
            techSparkleResetSlot(slot);
            return kSparkleNone;
        }
        if ((slot.jumpSquat != kTsNoFrame && in.frame < slot.jumpSquat)
            || (slot.air != kTsNoFrame && in.frame < slot.air)
            || (slot.pendingShorthop != kTsNoFrame && in.frame < slot.pendingShorthop))
        {
            techSparkleResetSlot(slot);
        }

        bool wantWd = in.mode == main::kTechSparkleWavedash || in.mode == main::kTechSparkleBoth;
        bool wantSh = in.mode == main::kTechSparkleShorthop || in.mode == main::kTechSparkleBoth;
        bool deferSh = wantWd && wantSh;
        if (!wantSh)
        {
            slot.pendingShorthop = kTsNoFrame;
        }

        bool sawEscapeAirThisFrame = false;
        int n = in.eventCount < kTsMaxEvents ? static_cast<int>(in.eventCount) : kTsMaxEvents;
        for (int k = 0; k < n; k++)
        {
            if (in.events[k].status == game::kStatusEscapeAir)
            {
                sawEscapeAirThisFrame = true;
                break;
            }
        }

        u8 cue = kSparkleNone;
        for (int k = 0; k < n; k++)
        {
            const TechSparkleEvent& e = in.events[k];
            int s = e.status;
            if (s == game::kStatusJumpSquat)
            {
                slot.jumpSquat = in.frame;
                slot.air = kTsNoFrame;
                slot.airdodge = kTsNoFrame;
                slot.pendingShorthop = kTsNoFrame;
            }
            else if (s == game::kStatusJump && e.prev == game::kStatusJumpSquat && slot.jumpSquat != kTsNoFrame)
            {
                slot.air = in.frame;
                slot.pendingShorthop = kTsNoFrame;
                if (wantSh && (e.flags & kTsShortHopFlag) != 0 && !sawEscapeAirThisFrame)
                {
                    if (deferSh)
                    {
                        slot.pendingShorthop = in.frame;
                    }
                    else
                    {
                        cue = kSparkleShorthop;
                    }
                }
            }
            else if (s == game::kStatusEscapeAir)
            {
                slot.pendingShorthop = kTsNoFrame;
                if (slot.air != kTsNoFrame && in.frame - slot.air < kTsWavedashMaxAir)
                {
                    slot.airdodge = in.frame;
                }
                else
                {
                    slot.airdodge = kTsNoFrame;
                }
            }
            else if (s == game::kStatusLandingFallSpecial && e.prev == game::kStatusEscapeAir
                     && slot.airdodge != kTsNoFrame && slot.air != kTsNoFrame)
            {
                int wdFrame = slot.airdodge - slot.air + 1;
                if (wantWd && wdFrame == 1)
                {
                    cue = kSparklePerfectWavedash;
                }
                techSparkleResetSlot(slot);
            }
            else if (s != game::kStatusJump && s != game::kStatusEscapeAir)
            {
                if (deferSh && slot.pendingShorthop != kTsNoFrame && techSparkleIsImmediateShAction(s)
                    && cue == kSparkleNone)
                {
                    cue = kSparkleShorthop;
                }
                techSparkleResetSlot(slot);
            }
        }

        if (deferSh && slot.pendingShorthop != kTsNoFrame && !sawEscapeAirThisFrame)
        {
            if (in.frame - slot.pendingShorthop >= kTsShorthopDeferFrames)
            {
                if (cue == kSparkleNone)
                {
                    cue = kSparkleShorthop;
                }
                slot.pendingShorthop = kTsNoFrame;
            }
        }
        return cue;
    }
}
}
