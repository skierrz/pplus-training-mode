#pragma once

#include <types.h>

// Reversible MEM1 inline trampolines hosted in `main` (OverlayMenu, MEM1) so
// `extra_replay` (MEM2) can hook `__ct__7stMelee` and `gfPadSystem::updateGame`
// during console-native SD `.brep` playback and restore original opcodes
// cleanly on Takeover or scene exit.
namespace tm {
namespace game {
    enum {
        kBrepSlotStage = 0,
        kBrepSlotUpd = 1,
        kBrepSlotAfter = 2,
        kBrepSlotLow = 3,
        kBrepSlotCount = 4
    };

    struct BrepHookSlot {
        u32 site;
        u32 orig;
    };

    struct BrepMem1Block {
        BrepHookSlot slots[kBrepSlotCount];
        u32 stageData[5];
        u32 stageTramp[17];
        u32 updTramp[11];
        u32 afterTramp[9];
        u32 lowTramp[9];
        void (*beforeUpdateGameFn)();
        void (*afterUpdateGameFn)();
        void (*afterUpdateLowFn)();
        void (*invokeBefore)();
        void (*invokeAfter)();
        void (*invokeAfterLow)();
    };

    BrepMem1Block* brepMem1Block();

    bool brepInstallStageCreateHook(u32 siteAddr, const u32 seeds[3]);
    void brepRemoveStageCreateHook();
    u32 brepStageCreateHits();

    bool brepInstallUpdateGameHook(void (*beforeFn)(), void (*afterFn)(), void (*afterLowFn)() = NULL);
    void brepRemoveUpdateGameHook();

    void brepRemoveAllHooks();
}
}
