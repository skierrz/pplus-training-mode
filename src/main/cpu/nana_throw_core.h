#pragma once

#include <types.h>

#include "main/cpu/fighter_input.h"
#include "main/settings.h"
#include "shared/game/status_ids.h"
#include "shared/math_util.h"

// Pure override helper for P+ 3.2.1 Nana AutoThrow (ai_nana 0x6100,
// CustomAI.asm:8-55). When Nana is in Catch_Wait (0x39) and ai_nana 0x6100
// outputs a throw or attack input, substitutes the chosen throw direction
// using Nana's live facing without mutating FitPopoMotionEtc.pac.
namespace tm {
namespace cpu {
    inline bool applyNanaThrowOverride(u8 mode, int status, float lr, const Frame& produced, Frame& out)
    {
        if (mode == main::kNanaThrowDefault || mode >= main::kNanaThrowCount || status != game::kStatusCatchWait)
        {
            return false;
        }
        float ax = math::absf(produced.x);
        float ay = math::absf(produced.y);
        bool trigger = ax > 0.25f || ay > 0.25f || (produced.buttons & button::kAttack) != 0;
        if (!trigger)
        {
            return false;
        }
        float facing = math::signf(lr);
        out.buttons = 0;
        switch (mode)
        {
        case main::kNanaThrowForward:
            out.x = facing;
            out.y = 0.0f;
            return true;
        case main::kNanaThrowBack:
            out.x = -facing;
            out.y = 0.0f;
            return true;
        case main::kNanaThrowUp:
            out.x = 0.0f;
            out.y = 1.0f;
            return true;
        case main::kNanaThrowDown:
            out.x = 0.0f;
            out.y = -1.0f;
            return true;
        default:
            return false;
        }
    }

    // Resolves Nana's final sub-fighter frame when either mirroring Popo's
    // driven frame (kWithNana under CPU Lab / Recording) or letting Nana's own
    // AI run. Returns true if the caller must write `out` back to `input`.
    inline bool resolveNanaSubFrame(bool liveTrain, u8 mode, bool mirrorNana, const Frame& mirrored,
                                    bool mirroredStill, int nanaStatus, float nanaLr, const Frame& aiProduced,
                                    Frame& out, bool& outStill)
    {
        out = mirrorNana ? mirrored : aiProduced;
        outStill = mirrorNana && mirroredStill;
        if (!liveTrain || mode == main::kNanaThrowDefault || nanaStatus != game::kStatusCatchWait)
        {
            return mirrorNana;
        }
        Frame overridden = out;
        if ((mirrorNana && applyNanaThrowOverride(mode, nanaStatus, nanaLr, mirrored, overridden))
            || applyNanaThrowOverride(mode, nanaStatus, nanaLr, aiProduced, overridden))
        {
            out = overridden;
            outStill = false;
            return true;
        }
        return mirrorNana;
    }
}
}
