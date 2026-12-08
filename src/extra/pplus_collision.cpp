#include "extra/pplus_collision.h"

#include <ft/fighter.h>
#include <gf/gf_task.h>
#include <gf/gf_task_scheduler.h>
#include <it/item.h>
#include <so/collision/so_collision_attack_module_impl.h>
#include <so/so_kind.h>
#include <so/so_module_accesser.h>
#include <so/stageobject.h>
#include <string.h>
#include <wn/weapon.h>

#include "shared/game/code_probe.h"
#include "shared/game/mem.h"
#include "shared/math_util.h"
#include "shared/pplus_addrs.h"

namespace tm {
namespace extra {
    namespace {
        enum {
            kCodeStart = 0x80000000,
            kCodeEnd = 0x81000000,
            kShapeOfAddr = addrs::rel::kSoCollisionGetShape,    // soCollision::getShape(coll, id, group)
            kBubbleAddr = addrs::pplus::kDrawBubbleTrampoline,     // P+ 3.2.1 hitbox bubble drawer trampoline
            kBubbleGateAddr = addrs::pplus::kDebugDataReady, // P+ 3.2.1 debug color/bubble init gate (== 1)
            kCollGroups = 0x08,
            kArrayAt = 0x0C,
            kArraySize = 0x14
        };

        // Verified in P+ 3.2.1 RSBE01 rev 2 RAM dump:
        // soCollision::getShape (0x80740A3C): stwu r1,-16(r1); mflr r0; lwz r3,8(r3); ...
        const u32 kGetShapeWords[] = {
            0x9421FFF0, 0x7C0802A6, 0x80630008, 0x90010014,
            0x93E1000C, 0x7C9F2378, 0x7CA42B78, 0x81830000
        };

        // Target of branch at 0x80541FA0 (0x80576E18 in P+ 3.2.1):
        // stwu r1,-336(r1); mflr r0; stw r0,340(r1); stmw r22,272(r1); ...
        const u32 kBubbleBodyWords[] = {
            0x9421FEB0, 0x7C0802A6, 0x90010154, 0xBEC10110,
            0xDBE10138, 0xDBC10140, 0xFFE00890, 0x7C7C1B78
        };

        typedef const void* (*ShapeOfFn)(const void* collision, int id, u32 group);
        typedef int (*ArraySizeFn)(const void* array);
        typedef const void* (*ArrayAtFn)(const void* array, int index);
        typedef void (*BubbleFn)(double radius, const float scaleMatrix[3][4], const float pos1[3],
                                 const float pos2[3], const u32* color1, const u32* color2,
                                 const float viewMatrix[3][4]);
    }

    u32 collMeleeDelta()
    {
        return game::code_probe::moduleTextBase(addrs::rel::kModSoraMelee, addrs::rel::kSoraMeleeText)
               - addrs::rel::kSoraMeleeText;
    }

    static u32 collMeleeDataDelta()
    {
        return game::code_probe::moduleSectionBase(addrs::rel::kModSoraMelee, 5u, addrs::rel::kSoraMeleeData)
               - addrs::rel::kSoraMeleeData;
    }

    bool collShapeSupported()
    {
        return game::code_probe::matchWords(kShapeOfAddr + collMeleeDelta(), kGetShapeWords,
                                            static_cast<u32>(sizeof(kGetShapeWords) / 4u));
    }

    bool collBubbleSupported()
    {
        u32 body = game::code_probe::followC2(kBubbleAddr);
        return body != 0u && *reinterpret_cast<const u8*>(kBubbleGateAddr) == 1
               && game::code_probe::matchWords(body, kBubbleBodyWords,
                                               static_cast<u32>(sizeof(kBubbleBodyWords) / 4u));
    }

    int collArraySize(const void* arr, const void* calls)
    {
        const void* fn = reinterpret_cast<const void*>(game::wordAt(calls, kArraySize));
        return game::isRam(fn) ? reinterpret_cast<ArraySizeFn>(fn)(arr) : 0;
    }

    const void* collArrayAt(const void* arr, const void* calls, int idx)
    {
        const void* fn = reinterpret_cast<const void*>(game::wordAt(calls, kArrayAt));
        return game::isRam(fn) ? reinterpret_cast<ArrayAtFn>(fn)(arr, idx) : NULL;
    }

    static int collOpenParts(const void* mod, u32 partsOff, u32 collOff, const void*& outParts,
                             const void*& outCalls, const void*& outColl, int& outGroups)
    {
        outParts = reinterpret_cast<const void*>(game::wordAt(mod, partsOff));
        outCalls = game::isRam(outParts) ? reinterpret_cast<const void*>(game::wordAt(outParts, 0)) : NULL;
        if (!game::isRam(outCalls))
        {
            return 0;
        }
        int count = collArraySize(outParts, outCalls);
        if (count <= 0)
        {
            return 0;
        }
        outColl = reinterpret_cast<const void*>(reinterpret_cast<u32>(mod) + collOff);
        const void* groups = reinterpret_cast<const void*>(game::wordAt(outColl, kCollGroups));
        const void* gVt = game::isRam(groups) ? reinterpret_cast<const void*>(game::wordAt(groups, 0)) : NULL;
        if (!game::isRam(gVt) || !game::isRam(reinterpret_cast<const void*>(game::wordAt(gVt, kArrayAt))))
        {
            return 0;
        }
        outGroups = collArraySize(groups, gVt);
        if (outGroups <= 0)
        {
            return 0;
        }
        return count < kCollMaxParts ? count : kCollMaxParts;
    }

    bool collOpenModule(const void* mod, int kind, CollPartCursor& cur, bool checkGate)
    {
        struct ModSpec {
            u32 slotOff;
            u32 renderFn;
            u32 partsOff;
            u32 collOff;
        };
        static const ModSpec kSpecs[3] = {
            {kCollAttackSlotRenderDebug, kCollAttackRenderDebug, kCollAttackParts, kCollAttackCollision},
            {kCollCatchSlotRenderDebug, kCollCatchRenderDebug, kCollCatchParts, kCollCatchCollision},
            {kCollSearchSlotRenderDebug, kCollSearchRenderDebug, kCollSearchParts, kCollSearchCollision}
        };
        cur.parts = NULL;
        cur.calls = NULL;
        cur.coll = NULL;
        cur.groups = 0;
        cur.limit = 0;
        cur.nextId = 0;
        if (kind < 0 || kind >= 3 || !game::isRam(mod))
        {
            return false;
        }
        const ModSpec& sp = kSpecs[kind];
        const void* vt = reinterpret_cast<const void*>(game::wordAt(mod, 0));
        if (!game::isRam(vt) || game::wordAt(vt, sp.slotOff) != sp.renderFn + collMeleeDelta())
        {
            return false;
        }
        if (checkGate && kind == kCollModAttack && (game::wordAt(mod, kCollAttackFlags) & kCollAttackAsleep) != 0)
        {
            return false;
        }
        if (checkGate && kind == kCollModSearch)
        {
            u32 interval = game::wordAt(mod, kCollSearchInterval);
            if (interval != 0 && game::wordAt(mod, kCollSearchCounter) != interval)
            {
                return false;
            }
        }
        cur.limit = collOpenParts(mod, sp.partsOff, sp.collOff, cur.parts, cur.calls, cur.coll, cur.groups);
        return cur.limit > 0;
    }

    const void* collNextActivePart(CollPartCursor& cur, int& outId)
    {
        while (cur.nextId < cur.limit)
        {
            int id = cur.nextId++;
            const void* part = collArrayAt(cur.parts, cur.calls, id);
            if (game::isRam(part) && game::wordAt(part, 0) == kCollPartActive)
            {
                outId = id;
                return part;
            }
        }
        return NULL;
    }

    const void* collShapeOf(const void* coll, int gCount, int id, u32 group)
    {
        if (gCount <= 0 || group >= static_cast<u32>(gCount))
        {
            return NULL;
        }
        return reinterpret_cast<ShapeOfFn>(kShapeOfAddr + collMeleeDelta())(coll, id, group);
    }

    bool collShapeIsCapsule(const void* shape)
    {
        return game::isRam(shape)
               && game::wordAt(shape, kCollShapeVtable) == kCollCapsuleVtable + collMeleeDataDelta();
    }

    void collIdentityMatrix34(float m[3][4])
    {
        memset(m, 0, sizeof(float) * 12);
        m[0][0] = 1.0f;
        m[1][1] = 1.0f;
        m[2][2] = 1.0f;
    }

    void collDrawBubble(double radius, const float scaleMtx[3][4], const float pos1[3],
                        const float pos2[3], u32 c1, u32 c2, const float viewMtx[3][4])
    {
        reinterpret_cast<BubbleFn>(kBubbleAddr)(radius, scaleMtx, pos1, pos2, &c1, &c2, viewMtx);
    }

    bool collEmitShapeBubble(const void* shape, u32 c1, u32 c2, const float viewMtx[3][4],
                             bool& drewBubble)
    {
        if (!game::isRamWord(shape, kCollShapeBefore + 8) || game::byteAt(shape, kCollShapeActive) != 1)
        {
            return false;
        }
        float r = collFloatAt(shape, kCollShapeRadius);
        if (!(r > 0.0f && r < 500.0f))
        {
            return false;
        }
        float pos1[3] = {collFloatAt(shape, 0), collFloatAt(shape, 4), collFloatAt(shape, 8)};
        float pos2[3] = {collFloatAt(shape, kCollShapeBefore), collFloatAt(shape, kCollShapeBefore + 4),
                         collFloatAt(shape, kCollShapeBefore + 8)};
        if (!math::vec3InCoordRange(pos1) || !math::vec3InCoordRange(pos2))
        {
            return false;
        }
        float scaleMtx[3][4];
        if (collShapeIsCapsule(shape) && game::isRamWord(shape, kCollCapsuleMatrix + sizeof(scaleMtx) - 4))
        {
            memcpy(scaleMtx, reinterpret_cast<const void*>(reinterpret_cast<u32>(shape) + kCollCapsuleMatrix),
                   sizeof(scaleMtx));
        }
        else
        {
            collIdentityMatrix34(scaleMtx);
        }
        collDrawBubble(static_cast<double>(r), scaleMtx, pos1, pos2, c1, c2, viewMtx);
        drewBubble = true;
        return true;
    }

    const soModuleEnumeration* collVerifiedTaskModules(const void* task, int expectedKind, bool requireWork,
                                                       StageObject*& outObj)
    {
        enum {
            kTaskFlags = 0x2C,
            kTaskAlive = 0x40000000,
            kStageObjVptr = 0x3C,
            kSlotProcessAnim = 0x10,
            kStageObjProcessAnim = addrs::rel::kStageObjectProcessAnim,
            kAccesserOffset = 0x60
        };
        outObj = NULL;
        if (!game::isRamWord(task, kAccesserOffset) || (game::wordAt(task, kTaskFlags) & kTaskAlive) == 0)
        {
            return NULL;
        }
        const void* vt = reinterpret_cast<const void*>(game::wordAt(task, kStageObjVptr));
        if (!game::isRamWord(vt, kSlotProcessAnim)
            || game::wordAt(vt, kSlotProcessAnim) != kStageObjProcessAnim + collMeleeDelta())
        {
            return NULL;
        }
        StageObject* obj = const_cast<StageObject*>(reinterpret_cast<const StageObject*>(task));
        if (static_cast<int>(obj->soGetKind()) != expectedKind)
        {
            return NULL;
        }
        const soModuleAccesser* accesser =
            reinterpret_cast<const soModuleAccesser*>(game::wordAt(task, kAccesserOffset));
        const u32 kAccLastWord = static_cast<u32>(sizeof(*accesser) - 4);
        const u32 kEnumLastWord = static_cast<u32>(sizeof(*accesser->m_enumerationStart) - 4);
        if (!game::isRamWord(accesser, kAccLastWord)
            || !game::isRamWord(accesser->m_enumerationStart, kEnumLastWord)
            || (requireWork && !game::isRamWord(accesser->m_enumerationStart->m_workManageModule)))
        {
            return NULL;
        }
        outObj = obj;
        return accesser->m_enumerationStart;
    }

    void collFillFighterSlot(CollFighterSlot& dst, const game::FighterRef& ref, bool wanted)
    {
        dst.present = true;
        dst.wanted = wanted;
        dst.mainTaskId = game::isRam(ref.fighter) ? ref.fighter->m_taskId : 0u;
        dst.partnerTaskId = (ref.partner != NULL && game::isRam(ref.partner)) ? ref.partner->m_taskId : 0u;
    }

    int collOwnerSlotByTaskId(const CollFighterSlot* slots, int count, int taskId)
    {
        if (taskId <= 0)
        {
            return -1;
        }
        u32 tid = static_cast<u32>(taskId);
        for (int p = 0; p < count; p++)
        {
            if (slots[p].present && (slots[p].mainTaskId == tid || (slots[p].partnerTaskId != 0 && slots[p].partnerTaskId == tid)))
            {
                return p;
            }
        }
        return -1;
    }

    void collWalkCategoryTasks(int category, int expectedKind, bool requireWork, bool fallbackIndirectOwner,
                               const CollFighterSlot* slots, int slotCount, CollTaskVisitor visitor, void* user)
    {
        enum {
            kCategoryLists = 0x58, // gfTaskScheduler category list heads (0x8002EFE8)
            kTaskNext = 0x10,
            kMaxCategoryTasks = 96
        };
        const void* scheduler = g_taskScheduler;
        if (!game::isRam(scheduler) || visitor == NULL)
        {
            return;
        }
        const void* task = reinterpret_cast<const void*>(
            game::wordAt(scheduler, kCategoryLists + 4u * static_cast<u32>(category)));
        for (int n = 0; n < kMaxCategoryTasks && game::isRamWord(task, kTaskNext); n++)
        {
            StageObject* obj = NULL;
            const soModuleEnumeration* m = collVerifiedTaskModules(task, expectedKind, requireWork, obj);
            if (m != NULL && obj != NULL)
            {
                int ownerTaskId = -1;
                if (expectedKind == StageObject_Weapon)
                {
                    ownerTaskId = static_cast<Weapon*>(obj)->getFounderTaskId();
                }
                else if (expectedKind == StageObject_Item)
                {
                    ownerTaskId = static_cast<BaseItem*>(obj)->m_createOwnerTaskId;
                }
                int slot = collOwnerSlotByTaskId(slots, slotCount, ownerTaskId);
                if (slot < 0 && expectedKind == StageObject_Item)
                {
                    slot = collOwnerSlotByTaskId(slots, slotCount, static_cast<BaseItem*>(obj)->getTeamOwnerTaskId());
                }
                if (slot < 0 && game::isRam(m->m_teamModule))
                {
                    slot = collOwnerSlotByTaskId(slots, slotCount, m->m_teamModule->getTeamOwnerId());
                }
                if (slot < 0 && fallbackIndirectOwner && game::isRam(m->m_collisionAttackModule))
                {
                    slot = collOwnerSlotByTaskId(slots, slotCount, m->m_collisionAttackModule->getIndirectTaskId());
                }
                visitor(m, slot, user);
            }
            task = reinterpret_cast<const void*>(game::wordAt(task, kTaskNext));
        }
    }
}
}
