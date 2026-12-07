#pragma once

#include <types.h>

#include "main/game/fighters.h"
#include "shared/pplus_addrs.h"

class StageObject;
struct soModuleEnumeration;

// Shared P+ 3.2.1 soCollision / kBubble inspection and bubble-rendering helpers
// used by hitbox_colors, grab_visualizer, and hitbox_heatmap inside the extra module.
namespace tm {
namespace extra {
    enum {
        kCollAttackRenderDebug = addrs::pplus::kAttackRenderDebug,  // soCollisionAttackModuleImpl::renderDebug
        kCollAttackSlotRenderDebug = 0x120,
        kCollAttackParts = 0x30,
        kCollAttackCollision = 0x68,
        kCollAttackFlags = 0x9C,
        kCollAttackAsleep = 0x40000000,
        kCollCatchRenderDebug = addrs::rel::kCollCatchRenderDebug,   // soCollisionCatchModuleImpl::renderDebug
        kCollCatchSlotRenderDebug = 0x48,
        kCollCatchParts = 0x2C,
        kCollCatchCollision = 0xC0,
        kCollSearchRenderDebug = addrs::rel::kCollSearchRenderDebug, // soCollisionSearchModuleImpl::renderDebug
        kCollSearchSlotRenderDebug = 0x50,
        kCollSearchParts = 0x2C,
        kCollSearchCollision = 0xB8,
        kCollSearchInterval = 0xFC,           // soCollisionSearchModuleImpl::m_checkInterval
        kCollSearchCounter = 0x100,           // soCollisionSearchModuleImpl::m_checkCounter
        kCollPartActive = 2,
        kCollShapeRadius = 0x0C,
        kCollShapeActive = 0x24,
        kCollShapeVtable = 0x30,
        kCollShapeBefore = 0x34,
        kCollCapsuleMatrix = 0x40,
        kCollCapsuleScale = 0x70,
        kCollCapsuleVtable = addrs::rel::kClCapsuleVtable,      // clCapsule
        kCollMaxParts = 32
    };

    enum CollModKind {
        kCollModAttack = 0,
        kCollModCatch = 1,
        kCollModSearch = 2
    };

    struct CollPartCursor {
        const void* parts;
        const void* calls;
        const void* coll;
        int groups;
        int limit;
        int nextId;
    };

    inline float collFloatAt(const void* base, u32 offset)
    {
        return *reinterpret_cast<const float*>(reinterpret_cast<u32>(base) + offset);
    }

    // Verifies P+ 3.2.1 resident soCollision::getShape (0x80740A3C) and
    // kBubble trampoline (0x80541FA0 + gate 0x805483FF == 1) signatures.
    bool collShapeSupported();
    bool collBubbleSupported();

    int collArraySize(const void* arr, const void* calls);
    const void* collArrayAt(const void* arr, const void* calls, int idx);

    // Validates a collision module's vtable/active gate (Attack, Catch, or Search)
    // and opens its parts/group arrays into `cur`.
    bool collOpenModule(const void* mod, int kind, CollPartCursor& cur, bool checkGate = true);

    // Advances `cur` to the next active part (wordAt(part, 0) == kCollPartActive).
    const void* collNextActivePart(CollPartCursor& cur, int& outId);

    const void* collShapeOf(const void* coll, int gCount, int id, u32 group);
    bool collShapeIsCapsule(const void* shape);
    u32 collMeleeDelta();

    void collIdentityMatrix34(float m[3][4]);

    void collDrawBubble(double radius, const float scaleMtx[3][4], const float pos1[3],
                        const float pos2[3], u32 c1, u32 c2, const float viewMtx[3][4]);

    // Validates an active soCollision shape and emits it through kBubble.
    bool collEmitShapeBubble(const void* shape, u32 c1, u32 c2, const float viewMtx[3][4],
                             bool& drewBubble);

    struct CollFighterSlot {
        bool present;
        bool wanted;
        u32 mainTaskId;
        u32 partnerTaskId;
        float originX;
        float originY;
    };

    void collFillFighterSlot(CollFighterSlot& dst, const game::FighterRef& ref, bool wanted);

    // Verifies a non-fighter gfTask is a StageObject of `expectedKind`
    // (StageObject_Weapon or StageObject_Item) before reading its module array.
    const soModuleEnumeration* collVerifiedTaskModules(const void* task, int expectedKind, bool requireWork,
                                                       StageObject*& outObj);

    int collOwnerSlotByTaskId(const CollFighterSlot* slots, int count, int taskId);

    typedef void (*CollTaskVisitor)(const soModuleEnumeration* m, int ownerSlot, void* user);

    // Walks `g_taskScheduler` for `category`, validates each task as `expectedKind`,
    // resolves its owning fighter slot, and invokes `visitor`.
    void collWalkCategoryTasks(int category, int expectedKind, bool requireWork, bool fallbackIndirectOwner,
                               const CollFighterSlot* slots, int slotCount, CollTaskVisitor visitor, void* user);
}
}
