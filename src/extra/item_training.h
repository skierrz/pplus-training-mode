#pragma once

#include <types.h>

#include "extra/item_training_core.h"
#include "shared/telemetry.h"

// Real-Wii safe Brawl itManager / soItemManageModule runtime driver for
// Item Training (non-GX / non-UI backend).
namespace tm {
namespace extra {

    enum {
        kItemTrainingDebugMagic = 0x544D4954u, // "TMIT"
        kItemTrainingDebugVersion = 1u
    };

    enum ItemProbeOp {
        kItemProbeNone = 0,
        kItemProbePreload = 1,
        kItemProbeCheckReady = 2,
        kItemProbeSpawnGive = 3,
        kItemProbeRemove = 4,
        kItemProbeCleanupTemp = 5,
        kItemProbeSetMode = 6,
        kItemProbeRequestRefill = 7,
        kItemProbeDetachCleanup = 8
    };

    struct ItemTrainingConfig {
        u8 enabled;
        u8 focus;      // ItemTrainingFocus (0..4)
        u8 itemChoice; // ItemChoice
        u8 refillMode; // ItemRefillMode (0=OnEmpty, 1=Manual)
        u8 itemFuse;   // ItemFuseMode (0=Normal, 1=Infinite)
    };

#if TM_TEST_TELEMETRY
    // RAM telemetry & Stage-0 strict-Wii probe mailbox ("TMIT", 4-byte aligned).
    struct ItemTrainingDebugBlock {
        u32 magic;             // 0x00: "TMIT"
        u32 version;           // 0x04: 1
        u32 frame;             // 0x08
        u32 cmdSeq;            // 0x0C
        u32 cmdDoneSeq;        // 0x10
        u32 cmdOp;             // 0x14
        s32 cmdArg0;           // 0x18
        s32 cmdArg1;           // 0x1C
        s32 cmdResult;         // 0x20
        u32 probeArcPtr;       // 0x24
        s32 probeArcType;      // 0x28
        s32 probeArcKind;      // 0x2C
        u32 probeItemPtr;      // 0x30
        s32 trackedInstanceId; // 0x34
        s32 archiveListSize;   // 0x38
        s32 itemListSize;      // 0x3C
        u32 spawnCount;        // 0x40
        u32 spawnFailures;     // 0x44
        u32 removeCount;       // 0x48
        u32 tempMarkedCount;   // 0x4C
        s16 p1HeldKind;        // 0x50
        u8 lastPreloadReady;   // 0x52
        u8 lastHaveOk;         // 0x53
        s8 lastItemStatus;     // 0x54
        u8 pad[3];             // 0x55
        ItemHudView hud;       // 0x58 (44 bytes -> total 0x84)
    };
#endif

    void itemTrainingAttach();
    void itemTrainingDetach();
    void itemTrainingReset();
    void itemTrainingPrepareSwap();
    void itemTrainingOnSavestateLoad();
    void itemTrainingStep();
    void itemTrainingRequestRefill();
    void itemTrainingSetConfig(const ItemTrainingConfig& cfg);
    const ItemTrainingConfig& itemTrainingConfig();
    const ItemTrainingCoreState* itemTrainingState();
    const ItemHudView* itemTrainingHudView();

#if TM_TEST_TELEMETRY
    const ItemTrainingDebugBlock* itemTrainingDebugBlock();
#endif

} // namespace extra
} // namespace tm
