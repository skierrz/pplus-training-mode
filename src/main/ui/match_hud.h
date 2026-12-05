#pragma once

#include <types.h>

#include "main/game/match.h"
#include "shared/game/mem.h"
#include "shared/pplus_addrs.h"

// Native Brawl match HUD pieces: the centre HUD's match timer (top centre,
// "MM:SS ff", frames 00-59) and top-left InfKumite counter (Smash Ball + "x"
// + up to 4 digits). Active in Training matches only. A caller requests each
// piece on every render call it should show; otherwise it hides automatically.
namespace tm {
namespace ui {
    // Brawl's match timer showing `frames` (game frames, 60 a second).
    void showMatchTimer(s32 frames);
    // Brawl's native 5..4..3..2..1 center countdown (InfCountdown_TopN) for 1..300 frames left.
    void showMatchCountdown(s32 framesLeft);
    // Triggers Brawl's native 61-frame "TIME!" banner (InfTimeup_TopN, IfCenter state 4).
    bool triggerTimeUpBanner();
    // True while IfCenter is playing state 4 (InfTimeup_TopN).
    bool timeUpBannerActive();
    // Detaches any active countdown / "TIME!" models and clears IfCenter state 4.
    void clearTimeUpBanner();
    // Brawl's top-left InfKumite counter showing `count` (clamped 0..9999).
    void showComboCounter(s32 count);
    // Invalidates cached counter display state (call on savestate load).
    void matchHudResetCounterCache();
    // Per-frame non-destructive hide of one player's Brawl bottom damage/portrait
    // HUD (IfPlayer parts + ScnGroup roots via OPTID_DISABLE_GATHER). Call every
    // frame while hidden; omitting the request restores visibility on the next frame.
    void hidePlayerDamageHud(int playerNo);
    // Once per render call, after everything that asks: shows, sets or hides
    // the timer, combo counter, and per-player damage HUD visibility.
    void matchHudApply(const game::MatchState& m);

    // True while Brawl's native right-side Training Info/Combo HUD is visible:
    // IfMngr (0x805A02D0) +0x04 == 5 (Training) -> IfTraining* (+0x78) -> u8 +0x30.
    // Verified against RSBE01 rev 2 (0x800DC1EC / 0x80104F64).
    inline bool matchHudCounterShown()
    {
#ifdef __MWERKS__
        u8* manager = *reinterpret_cast<u8**>(addrs::dol::kIfMngrPtr);
        if (!game::isRam(manager) || game::wordAt(manager, 0x4) != 5u)
        {
            return false;
        }
        u8* training = reinterpret_cast<u8*>(game::wordAt(manager, 0x78));
        return game::isRam(training) && training[0x30] != 0u;
#else
        return false;
#endif
    }

    // True while our native top-left InfKumite combo counter model (centre + 0x160)
    // is currently attached to IfCenter's HUD scene group (non-zero parent at +0x4).
    inline bool matchHudComboCounterShown()
    {
#ifdef __MWERKS__
        u8* manager = *reinterpret_cast<u8**>(addrs::dol::kIfMngrPtr);
        if (!game::isRam(manager) || game::wordAt(manager, 0x4) != 5u)
        {
            return false;
        }
        u8* centre = reinterpret_cast<u8*>(game::wordAt(manager, 0x44));
        if (!game::isRam(centre))
        {
            return false;
        }
        u8* mdl = reinterpret_cast<u8*>(game::wordAt(centre, 0x160));
        return game::isRam(mdl) && game::wordAt(mdl, 0x4) != 0u;
#else
        return false;
#endif
    }
}
}
