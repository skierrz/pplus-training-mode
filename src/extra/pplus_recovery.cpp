#include "extra/pplus_recovery.h"

#include <gf/gf_task.h>
#include <gf/gf_task_scheduler.h>
#include <so/so_module_accesser.h>
#include <so/so_value_accesser.h>
#include <so/work/so_work_manage_module_impl.h>
#include <wn/weapon.h>

#include "extra/net_alloc.h"
#include "extra/pplus_collision.h"
#include "extra/pplus_recovery_core.h"
#include "extra/stage_geom.h"
#include "main/cpu/driver.h"
#include "main/game/body.h"
#include "main/game/fighters.h"
#include "main/game/motion.h"
#include "main/settings.h"
#include "shared/game/frame.h"
#include "shared/game/mem.h"
#include "shared/pplus_addrs.h"
#include "shared/log.h"

namespace tm {
namespace extra {
    enum {
        kWorkInstance = 0x20,
        kWorkInts = 0x0C,
        kWorkIntCount = 0x10,
        kWorkFloats = 0x14,
        kWorkFloatCount = 0x18,
        kWorkFlags = 0x1C,
        kWorkFlagCount = 0x20,
        kAccesserOffset = 0x60,
        kPosturePos = 0x0C,
        kPosturePrevPos = 0x18,
        kJumpCountBasic = 0x10000001,
        kJumpCountMaxParam = 23003,
        kCategoryLists = 0x58, // gfTaskScheduler category list heads (cpu/view.cpp:668)
        kTaskNext = 0x10,
        kTaskFlags = 0x2C,
        kTaskAlive = 0x40000000,
        kStageObjVptr = 0x3C,
        kSlotProcessAnim = 0x10,
        kStageObjProcessAnim = addrs::rel::kStageObjectProcessAnim,
        kMaxWeaponWalk = 96,
        kCliffFirst = 0x73,
        kCliffLast = 0x7B
    };

    static RecoveryState* s_states = NULL;
    static u32 s_rng = 0xA341316Cu;

#pragma dont_inline on
    static const void* laArray(const soModuleEnumeration* m, u32 countOff, u32 ptrOff, u32 idx)
    {
        if (m == NULL || !game::isRam(m->m_workManageModule))
        {
            return NULL;
        }
        const void* w = reinterpret_cast<const void*>(game::wordAt(m->m_workManageModule, kWorkInstance));
        if (!game::isRam(w) || idx >= game::wordAt(w, countOff))
        {
            return NULL;
        }
        const void* arr = reinterpret_cast<const void*>(game::wordAt(w, ptrOff));
        return game::isRam(arr) ? arr : NULL;
    }
#pragma dont_inline reset

    static int remainingJumps(Fighter* f, const soModuleEnumeration* m)
    {
        if (m == NULL || !game::isRam(m->m_workManageModule))
        {
            return 0;
        }
        soModuleAccesser* accesser =
            *reinterpret_cast<soModuleAccesser**>(reinterpret_cast<u32>(f) + kAccesserOffset);
        if (!game::isRam(accesser))
        {
            return 0;
        }
        int used = m->m_workManageModule->getInt(kJumpCountBasic);
        int maxJ = extraConstInt(accesser, kJumpCountMaxParam);
        int rem = maxJ - used;
        return rem > 0 ? rem : 0;
    }

    static bool isLedgeOccupiedByOther(int selfEntryId, float ledgeX, float ledgeY)
    {
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        for (int i = 0; i < n; i++)
        {
            if (refs[i].entryId == selfEntryId)
            {
                continue;
            }
            for (int body = 0; body < 2; body++)
            {
                game::FighterRef cur = refs[i];
                if (body == 1)
                {
                    if (refs[i].partner == NULL || refs[i].partner == refs[i].fighter)
                    {
                        break;
                    }
                    cur.fighter = refs[i].partner;
                    cur.partner = NULL;
                }
                game::FighterState st;
                if (!game::readState(cur, st))
                {
                    continue;
                }
                if (st.status >= kCliffFirst && st.status <= kCliffLast)
                {
                    float dx = st.x - ledgeX;
                    float dy = st.y - ledgeY;
                    if (dx * dx + dy * dy < 400.0f)
                    {
                        return true;
                    }
                }
            }
        }
        return false;
    }

    // Walks g_taskScheduler's gfTask::Category_Weapon list to locate an active
    // PK Thunder weapon founded by `founderTaskId` (Ness / Lucas recovery).
    static bool findPkThunderWeapon(int founderTaskId, float& outX, float& outY, float& outVx, float& outVy)
    {
        const void* sched = g_taskScheduler;
        if (!game::isRam(sched) || founderTaskId < 0)
        {
            return false;
        }
        const void* heads = reinterpret_cast<const void*>(reinterpret_cast<u32>(sched) + kCategoryLists);
        void* task = reinterpret_cast<void*>(game::wordAt(heads, gfTask::Category_Weapon * 4));
        for (int i = 0; i < kMaxWeaponWalk && game::isRamWord(task, kAccesserOffset); i++)
        {
            void* next = reinterpret_cast<void*>(game::wordAt(task, kTaskNext));
            if ((game::wordAt(task, kTaskFlags) & kTaskAlive) != 0)
            {
                const void* vt = reinterpret_cast<const void*>(game::wordAt(task, kStageObjVptr));
                if (game::isRamWord(vt, kSlotProcessAnim)
                    && game::wordAt(vt, kSlotProcessAnim) == kStageObjProcessAnim + collMeleeDelta())
                {
                    StageObject* obj = reinterpret_cast<StageObject*>(task);
                    if (obj->soGetKind() == StageObject_Weapon)
                    {
                        Weapon* wn = reinterpret_cast<Weapon*>(task);
                        // Filter specifically for PK Thunder (art_ness_uspecial = 2, art_lucas_uspecial = 2).
                        if (wn->getFounderTaskId() == founderTaskId && wn->getArticleId() == 2)
                        {
                            const soModuleAccesser* acc =
                                reinterpret_cast<const soModuleAccesser*>(game::wordAt(task, kAccesserOffset));
                            const u32 kAccLastWord = static_cast<u32>(sizeof(*acc) - 4);
                            const u32 kEnumLastWord = static_cast<u32>(sizeof(*acc->m_enumerationStart) - 4);
                            if (game::isRamWord(acc, kAccLastWord)
                                && game::isRamWord(acc->m_enumerationStart, kEnumLastWord)
                                && game::isRamWord(acc->m_enumerationStart->m_postureModule, kPosturePrevPos + 4))
                            {
                                const void* posture = acc->m_enumerationStart->m_postureModule;
                                outX = floatAt(posture, kPosturePos);
                                outY = floatAt(posture, kPosturePos + 4);
                                outVx = outX - floatAt(posture, kPosturePrevPos);
                                outVy = outY - floatAt(posture, kPosturePrevPos + 4);
                                return true;
                            }
                        }
                    }
                }
            }
            task = next;
        }
        return false;
    }

    enum { kMaxRecoveryStates = cpu::kMaxSlots * 2 };

    void pplusRecoveryAttach()
    {
        freeNetPtr(s_states);
        s_states = allocNetArray<RecoveryState>(kMaxRecoveryStates);
        if (s_states != NULL)
        {
            for (int i = 0; i < kMaxRecoveryStates; i++)
            {
                recoveryStateReset(s_states[i]);
            }
        }
        s_rng = game::frameCounter() | 1u;
    }

    void pplusRecoveryDetach()
    {
        freeNetPtr(s_states);
    }

    void pplusRecoveryReset(int playerNo)
    {
        if (s_states == NULL)
        {
            return;
        }
        if (playerNo < 0)
        {
            for (int i = 0; i < kMaxRecoveryStates; i++)
            {
                recoveryStateReset(s_states[i]);
            }
            return;
        }
        if (playerNo < cpu::kMaxSlots)
        {
            recoveryStateReset(s_states[playerNo * 2]);
            recoveryStateReset(s_states[playerNo * 2 + 1]);
        }
    }

    bool pplusRecoveryStep(const cpu::Owner& who, const cpu::View& v, Fighter* f, cpu::Frame& out, u32 lastButtons)
    {
        if (s_states == NULL || who.playerNo < 0 || who.playerNo >= cpu::kMaxSlots || f == NULL)
        {
            return false;
        }
        const soModuleEnumeration* m = game::fighterModules(f);
        if (m == NULL)
        {
            return false;
        }

        StageGeometry geom;
        if (!queryStageGeometry(geom) || !geom.hasLedges)
        {
            return false;
        }
        LedgeInfo ledge;
        if (!nearestLedge(geom, v.x, v.y, ledge))
        {
            return false;
        }

        int ftKind = game::fighterKind(who.entryId, who.sub);
        const FighterRecoverySpec& spec = recoverySpec(ftKind);

        RecoveryInput in;
        memset(&in, 0, sizeof(in));
        in.ftKind = ftKind;
        in.status = v.status;
        in.subaction = -1;
        in.animFrame = v.motionFrame;
        game::MotionInfo mi;
        if (game::readMotion(f, mi))
        {
            in.subaction = mi.kind;
            in.animFrame = static_cast<float>(mi.frame);
        }
        in.x = v.x;
        in.y = v.y;
        in.vx = v.vx;
        in.vy = v.vy;
        in.lr = v.lr;
        in.ledgeX = ledge.x;
        in.ledgeY = ledge.y;
        in.ledgeDir = ledge.dir;
        in.stageLeftX = geom.floor.leftX;
        in.stageRightX = geom.floor.rightX;
        in.stageY = geom.floor.centerY;
        in.blastBottom = geom.blast.bottom;
        in.air = v.air;
        in.canAct = cpu::canAct(v);
        in.numJumps = remainingJumps(f, m);
        in.jumpsLeft = in.numJumps > 0;
        in.ledgeOccupied = isLedgeOccupiedByOther(who.entryId, ledge.x, ledge.y);
        in.ceilingAbove = rayCheckCeiling(v.x, v.y + 6.0f, 150.0f);

        float towardDir = ledge.x >= v.x ? 1.0f : -1.0f;
        in.wallDist = 100.0f;
        in.wallAhead = rayCheckWall(v.x, v.y + 6.0f, towardDir, 45.0f, &in.wallDist);

        float floorY = 0.0f;
        in.floorBelow = rayCheckGround(v.x, v.y + 4.0f, 400.0f, floorY, true);
        in.yDistFloor = in.floorBelow ? (v.y - floorY) : -1.0f;
        if (!v.air && isOnStageSurface(geom, v.x, v.y, false, 2.5f))
        {
            in.floorBelow = true;
            if (in.yDistFloor < 0.0f) in.yDistFloor = 0.0f;
        }
        if ((spec.flags & kRfSideBShorten) != 0 && v.status == 0x113)
        {
            float aheadY = 0.0f;
            float probeDist = (ftKind == 0x06) ? 40.0f : 36.0f;
            in.floorAhead = rayCheckGround(v.x + towardDir * probeDist, v.y + 5.0f, 400.0f, aheadY, true);
        }

        // Fighter-specific LA resource reads (bounds-checked).
        if (spec.laResourceIdx != 0)
        {
            if (ftKind == 0x21) // Lucario: Aura float 0x1B, DownB bit 0x42
            {
                const float* lf = reinterpret_cast<const float*>(laArray(m, kWorkFloatCount, kWorkFloats, spec.laResourceIdx));
                if (lf != NULL) in.laFloat = lf[spec.laResourceIdx];
                const u32* lb = reinterpret_cast<const u32*>(laArray(m, kWorkFlagCount, kWorkFlags, 0x42u >> 5));
                in.laFlag = lb != NULL && ((lb[0x42u >> 5] >> (0x42u & 31u)) & 1u) != 0;
            }
            else if (ftKind == 0x22 || ftKind == 0x15 || ftKind == 0x31 || ftKind == 0x14 || ftKind == 0x2D)
            {
                const s32* li = reinterpret_cast<const s32*>(laArray(m, kWorkIntCount, kWorkInts, spec.laResourceIdx));
                if (li != NULL) in.laInt = li[spec.laResourceIdx];
            }
            else
            {
                u32 wi = static_cast<u32>(spec.laResourceIdx) >> 5;
                const u32* lb = reinterpret_cast<const u32*>(laArray(m, kWorkFlagCount, kWorkFlags, wi));
                in.laFlag = lb != NULL && ((lb[wi] >> (spec.laResourceIdx & 31u)) & 1u) != 0;
                if (ftKind == 0x00) // Mario: also read Cape stall LA-Bit 0x3D into laInt
                {
                    const u32* cb = reinterpret_cast<const u32*>(laArray(m, kWorkFlagCount, kWorkFlags, 0x3Du >> 5));
                    in.laInt = (cb != NULL && ((cb[0x3Du >> 5] >> (0x3Du & 31u)) & 1u) != 0) ? 1 : 0;
                }
            }
        }

        // PK Thunder weapon search for Ness (0x0A) and Lucas (0x1A).
        if ((spec.flags & kRfPkThunder) != 0 && v.status >= 0x114 && v.status <= 0x11D)
        {
            int founderTaskId = reinterpret_cast<const gfTask*>(f)->getTaskId();
            in.hasPkt = findPkThunderWeapon(founderTaskId, in.pktX, in.pktY, in.pktVx, in.pktVy);
        }
        in.lastButtons = lastButtons;
        in.recoveryMixup = main::settings().comboTrainer.recoveryMixup;

        s_rng ^= game::frameCounter() * 0x9E3779B9u;
        RecoveryOutput recOut;
        int stateIdx = who.playerNo * 2 + (who.sub ? 1 : 0);
        stepRecovery(in, s_states[stateIdx], s_rng, recOut);
        if (!recOut.active)
        {
            return false;
        }
        out.buttons = recOut.buttons;
        out.x = recOut.stickX;
        out.y = recOut.stickY;
        return true;
    }
}
}
