#pragma once

#include <types.h>

// Opt-in 62-frame "READY... GO!" match-start lockout skip for Training Mode
// (freeform Training Lab / Tech Practice / Scenarios only; leaves countdown
// intact for Break the Targets! and timed Challenges, and strictly disabled
// outside Training Mode). Patches 3 verified branch sites in
// stOperatorReadyGo::processBegin while preserving stOperatorBgm::startPlay()
// and Stage::setVision(7), and restores unconditionally on detach().
namespace tm {
namespace game {
    // Pure policy helper: true iff Training mode is active, setting is on,
    // and the armed drill is freeform (not a timed Challenge or Break the Targets!).
    bool readyGoSkipAllowed(bool trainingMode, u8 settingSkipReadyGo, u8 activeDrillId);

    // Applies (when enable == true) or restores the 3-word branch patch in
    // stOperatorReadyGo::processBegin after verifying every site holds its
    // expected RSBE01/P+ 3.2.1 instruction. Fails closed on unknown code.
    void readyGoSkipApply(bool enable);

    // Unconditionally restores any patched sites and clears refusal state
    // (called on module detach).
    void readyGoSkipRestore();

    // True when all 3 patch sites currently hold the skip branches.
    bool readyGoSkipPatched();
}
}
