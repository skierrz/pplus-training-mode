#pragma once

#include <types.h>

// Character Lab dispatcher: Peach turnip/F-Smash overrides plus per-frame
// dispatch to fighter_mechanics, fighter_kits, and olimar_lab across all
// matching fighters in the match.
namespace tm {
namespace extra {
    // Forgets what the last match found (once per attach).
    void characterLabAttach();
    // main::CharacterLabCall: apply the page's settings (frame ended,
    // savestate loaded, row changed), or say whether such a fighter is in
    // the match.
    bool characterLab(int call);
    // Mid-match fighter swap: restores patched FitPeach.pac odds and Dedede
    // FitDedede.pac Waddle weights while resident and drops caches before
    // stLoaderPlayer frees the outgoing fighter's .pac files.
    void characterLabPrepareSwap();
    // Puts back what was changed in the game's data.
    void characterLabDetach();
}
}
