#pragma once

#include <types.h>

#include "main/cpu/cpu_settings.h"
#include "main/cpu/fighter_input.h"
#include "shared/game/status_ids.h"

// Pure host-testable clatter / mash-rate engine for Project+ 3.2.1 non-grab
// clatter states (Bury, Ice, FuraFura / Shield Break, and Sleep / DamageSong).
// Clatter reduction is driven by soControllerModuleImpl::updateClatter
// (sora_melee .text:0x00058488; stick clatter threshold param 3204 at 0x8076568C).
namespace tm {
namespace cpu {
    enum {
        kClatterChanceMedium = 40,
        kClatterChanceHigh = 65
    };

    enum ClatterKind {
        kClatterNone = 0,
        kClatterBury,
        kClatterIce,
        kClatterFuraFura,
        kClatterSleep
    };

    // Classifies active non-grab clatter statuses where mashing accelerates
    // escape. Exit animations (Bury_Jump 0xC9, Ice_Jump 0xCB, FuraFura_End
    // 0x5B, Damage_Song_End 0x5E) return kClatterNone so mashing stops cleanly
    // the exact frame escape succeeds.
    inline int clatterKind(int status)
    {
        if (status == game::kStatusBury || status == game::kStatusBuryWait)
        {
            return kClatterBury;
        }
        if (status == game::kStatusIce)
        {
            return kClatterIce;
        }
        if (status == game::kStatusFuraFuraStand || status == game::kStatusFuraFura)
        {
            return kClatterFuraFura;
        }
        if (status == game::kStatusDamageSongStart || status == game::kStatusDamageSong)
        {
            return kClatterSleep;
        }
        return kClatterNone;
    }

    inline bool isClatterStatus(int status)
    {
        return clatterKind(status) != kClatterNone;
    }

    inline bool isClatterExitStatus(int status)
    {
        return status == game::kStatusBuryJump || status == game::kStatusIceJump
               || status == game::kStatusFuraFuraEnd || status == game::kStatusDamageSongEnd;
    }

    // Per-frame mash probability (percent, 0..100) matching GrabEscape tiers.
    inline int clatterMashChance(int mode, int customMediumChance = 0)
    {
        if (mode == kMashPerfect)
        {
            return 100;
        }
        if (mode == kMashHigh)
        {
            return kClatterChanceHigh;
        }
        if (mode == kMashMedium)
        {
            return customMediumChance > 0 ? customMediumChance : static_cast<int>(kClatterChanceMedium);
        }
        return 0;
    }

    // Generates one frame of alternating button (A/B) + horizontal stick
    // (+/-1.0) clatter mash input when in an active clatter state. Returns
    // true if mash inputs were emitted on this frame.
    inline bool stepClatterMash(int mode, int status, int hitlag, u32 lastButtons, int rngRoll100, bool& mashFlip,
                                u32& outButtons, float& outX, float& outY, int customMediumChance = 0)
    {
        outButtons = 0;
        outX = 0.0f;
        outY = 0.0f;

        if (!isClatterStatus(status))
        {
            return false;
        }
        int chance = clatterMashChance(mode, customMediumChance);
        if (chance <= 0 || hitlag > 0 || rngRoll100 >= chance)
        {
            return false;
        }

        mashFlip = !mashFlip;
        u32 button = mashFlip ? button::kAttack : button::kSpecial;
        if ((lastButtons & button) != 0u)
        {
            button = (button == button::kAttack) ? button::kSpecial : button::kAttack;
        }
        outButtons = button;
        outX = mashFlip ? 1.0f : -1.0f;
        outY = 0.0f;
        return true;
    }
}
}
