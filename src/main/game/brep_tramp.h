#pragma once

#include <types.h>

// Reversible MEM1 inline trampolines hosted in `main` (OverlayMenu, MEM1) so
// `extra` (MEM2) can hook `__ct__7stMelee` and `gfPadSystem::updateGame` during
// console-native SD `.brep` playback and restore original opcodes cleanly on
// Takeover or scene exit.
namespace tm {
namespace game {
    bool brepInstallStageCreateHook(u32 siteAddr, const u32 seeds[3]);
    void brepRemoveStageCreateHook();
    u32 brepStageCreateHits();

    bool brepInstallUpdateGameHook(void (*beforeFn)(), void (*afterFn)(), void (*afterLowFn)() = NULL);
    void brepRemoveUpdateGameHook();

    void brepRemoveAllHooks();
}
}
