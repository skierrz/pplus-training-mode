#pragma once

#include <types.h>

#include "extra/item_spawn_core.h"

class BaseItem;
class Fighter;

// Shared Wii runtime item spawning, P1 ground ownership, ItemEx 0x4B lookup,
// explosive fuse keep-alive, and General Lab 4-item FIFO management.
// Linked into extra_lab and extra_drills only (zero overhead in extra_scen/extra_char).
namespace tm {
namespace extra {

    struct ItemSpawnResult {
        BaseItem* item;
        s32 instanceId;
        u8 usedHand;
        u8 pendingPreload;
        const char* failNotice;
    };

    // Safely resolves ItemEx 0x4B / resident-fighter archives, preloads universal
    // ItmCommon items via tracked itArchive::Temp, creates the item owned by P1,
    // and places it in P1's hand (if empty and `preferHand`) or on the ground in front
    // of P1 (`setTeamOwnerTaskId(p1->m_taskId)`). Never spawns raw 0x55 var 0 Double Cherry.
    bool spawnItemForFighter(Fighter* p1, int p1EntryId, s16 targetKind,
                             float p1X, float p1Y, float p1Lr,
                             bool hasGeom, float stageLeftX, float stageRightX,
                             bool preferHand, bool allowGroundFront,
                             u8 peachTurnipChoice,
                             s16& trackedTempKind, u8& trackedTempValid,
                             u32& tempMarkedCount, ItemSpawnResult& out);

    void removeItemInstanceSafe(s32 instanceId);
    bool isItemInstanceAlive(s32 instanceId);
    u32 markTrackedTempItemArchive(s16& trackedTempKind, u8& trackedTempValid, s16 keepKind);

    // Keeps LA-Basic[11] above fuse floor on all live Snake Grenades, Link/Toon Link Bombs,
    // and Bob-ombs (both native fighter pulls and mod-spawned items) while `infinite` is true.
    void stepInfiniteItemFuses(bool infinite);

    // General Lab (Stage & Cast > Items) lifecycle & actions.
    void labItemAttach();
    void labItemDetach();
    void labItemPrepareSwap();
    void labItemOnSavestateLoad();
    void labItemFrame();
    void labItemRequestGive();
    void labItemClearAll();
    u8 labItemActiveCount();

} // namespace extra
} // namespace tm
