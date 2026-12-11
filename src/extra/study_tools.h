#pragma once

#include <types.h>

#include "main/extra.h"

// Milestone 3 Study Tools UI & runtime controller (compiled strictly into
// extra_lab / XLAB so extra, extra_scen, extra_drills, and extra_replay stay
// at 0 B overhead). Houses:
//   1. Move & Kill-% Lab (Static AnimCmd MoveProfile + live Kill-% & CC Cutoff)
//   2. Ripple's In-Game Attack Stat Editor (MEM2 PSA patching + live Kill-%)
//   3. Lab Share Code (Crockford Base32 generate, SD export/import, Wii keypad)
namespace tm {
namespace extra {
    void studyToolsAttach();
    void studyToolsDetach();
    void studyToolsPrepareSwap();
    void studyToolsFrame();

    bool studyToolsVisible();
    void studyToolsDraw();

    // Dispatches modalKind 1..5 routed from extra2/module.cpp creditsHook.
    u32 studyToolsModalHook(u32 cmd, u8 modalKind, u8 ctrlType, const main::MenuPad* pad);
}
}
