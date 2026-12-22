#include "main/game/olimar_warp.h"

#include <ft/fighter.h>
#include <so/ground/so_ground_module_impl.h>
#include <so/ground/so_ground_shape_impl.h>
#include <so/kinetic/so_kinetic_module_impl.h>
#include <so/link/so_link_module_impl.h>
#include <so/posture/so_posture_module_impl.h>
#include <so/situation/so_situation_module_impl.h>
#include <so/so_module_accesser.h>
#include <so/stageobject.h>
#include <so/status/so_status_module_impl.h>
#include <so/stop/so_stop_module_impl.h>
#include <so/visibility/so_visibility_module_impl.h>
#include <so/work/so_work_manage_module_impl.h>

#include "extra/stage_geom.h"
#include "main/game/fighters.h"
#include "shared/game/code_probe.h"
#include "shared/game/mem.h"
#include "shared/pplus_addrs.h"

namespace tm {
namespace game {
    namespace {
        enum { kOlimarListCap = 10 };

        typedef s32 (*ListSizeFn)(const void*);
        typedef void** (*ListAtFn)(void*, s32);
        typedef void (*ListElemFn)(void*, void* const*);
        typedef void (*ListEraseFn)(void*, s32);
        typedef void* (*HistoryAtFn)(void*, s32);
        typedef void (*JostleSetPrioFn)(void*, s32);

        const void* objVtableFn(const void* obj, u32 vtOff)
        {
            if (!isRam(obj))
            {
                return NULL;
            }
            const u32* vt = *reinterpret_cast<const u32* const*>(obj);
            if (!isRam(vt))
            {
                return NULL;
            }
            const void* fn = reinterpret_cast<const void*>(vt[vtOff / 4u]);
            return isRam(fn) ? fn : NULL;
        }

        s32 listSize(const void* list)
        {
            const void* fn = objVtableFn(list, 0x14u);
            return fn != NULL ? reinterpret_cast<ListSizeFn>(fn)(list) : -1;
        }

        void* listElemAt(void* list, s32 idx)
        {
            const void* fn = objVtableFn(list, 0x0Cu);
            if (fn == NULL)
            {
                return NULL;
            }
            void** slot = reinterpret_cast<ListAtFn>(fn)(list, idx);
            return (isRam(slot) && isRam(*slot)) ? *slot : NULL;
        }

        const soModuleEnumeration* pikminModules(StageObject* pik)
        {
            if (!isRam(pik) || !isRam(pik->m_moduleAccesser))
            {
                return NULL;
            }
            const soModuleEnumeration* am = pik->m_moduleAccesser->m_enumerationStart;
            return isRam(am) ? am : NULL;
        }

        soGroundModule* pikminGround(const soModuleEnumeration* am)
        {
            return (isRam(am->m_groundModule) && !am->m_groundModule->isNull()) ? am->m_groundModule : NULL;
        }

        // Triple-validates ftPikmin's embedded PikminManager at fighter+0x1FD08:
        //  1) m_glowModule + 0x1CF4 == mgr
        //  2) List 0/1/2 vptrs all equal relocated soArrayList<wnPikminPikmin*, 10>
        u8* resolvePikminManager(Fighter* olimar, const soModuleEnumeration* m)
        {
            if (!isRam(olimar) || m == NULL || !isRam(m->m_glowModule))
            {
                return NULL;
            }
            u8* mgr = reinterpret_cast<u8*>(olimar) + kOlimarMgrOffset;
            if (reinterpret_cast<u8*>(m->m_glowModule) + kOlimarMgrFromGlowOffset != mgr
                || !isRamSpan(reinterpret_cast<u32>(mgr), kOlimarHistoryOffset + 0x20u))
            {
                return NULL;
            }
            u32 arrVptr = code_probe::relSectionAddr(addrs::rel::kModSoraMelee, 5u,
                                                     addrs::rel::kSoraMeleeData, kOlimarArrayListVptr);
            if (*reinterpret_cast<const u32*>(mgr) != arrVptr
                || *reinterpret_cast<const u32*>(mgr + kOlimarList1Offset) != arrVptr
                || *reinterpret_cast<const u32*>(mgr + kOlimarList2Offset) != arrVptr)
            {
                return NULL;
            }
            return mgr;
        }

        // Overwrites ftPikmin's embedded position-history ring (+0x1FE8C,
        // ft_pikmin.rel:0x0bb50) so PikminManager::update never feeds old-side
        // coordinates into Pikmin LA-Float[4..5] on the frames after a warp.
        void resetPositionHistory(u8* mgr, float x, float y, float lr, bool airborne)
        {
            u8* hist = mgr + kOlimarHistoryOffset;
            const void* szFn = objVtableFn(hist, 0x14u);
            const void* atFn = objVtableFn(hist, 0x0Cu);
            if (szFn == NULL || atFn == NULL)
            {
                return;
            }
            s32 n = reinterpret_cast<ListSizeFn>(szFn)(hist);
            if (n <= 0 || n > kOlimarHistoryMaxEntries)
            {
                return;
            }
            const u32 flags = olimarHistoryPackedFlags(airborne);
            for (s32 i = 0; i < n; i++)
            {
                u8* entry = reinterpret_cast<u8*>(reinterpret_cast<HistoryAtFn>(atFn)(hist, i));
                if (isRamSpan(reinterpret_cast<u32>(entry), kOlimarHistoryEntryBytes))
                {
                    *reinterpret_cast<float*>(entry + 0x00) = x;
                    *reinterpret_cast<float*>(entry + 0x04) = y;
                    *reinterpret_cast<float*>(entry + 0x08) = lr;
                    *reinterpret_cast<u32*>(entry + 0x0C) = flags;
                }
            }
        }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
        void writePikminFollowVars(const soModuleEnumeration* am, float targetX, float targetY, float lr,
                                   bool airborne)
        {
            if (!isRam(am->m_workManageModule))
            {
                return;
            }
            static const u32 kFIds[4] = {
                kPikminLaFloatTargetX, kPikminLaFloatTargetY, kPikminLaFloatOwnerLr, kPikminLaFloatTargetLr
            };
            static const u32 kIIds[3] = {
                kPikminLaBasicOwnerAct, kPikminLaBasicTargetAct, kPikminLaBasicOwnerAir
            };
            soWorkManageModule* wm = am->m_workManageModule;
            const float fVals[4] = {targetX, targetY, lr, lr};
            const s32 act = olimarHistoryOwnerAct(airborne);
            const s32 iVals[3] = {act, act, 0};
            for (int i = 0; i < 4; i++)
            {
                wm->setFloat(fVals[i], kFIds[i]);
            }
            for (int i = 0; i < 3; i++)
            {
                wm->setInt(iVals[i], kIIds[i]);
            }
            wm->offFlag(kPikminLaBitStraggler);
            wm->offFlag(kPikminLaBitHiddenBlock);
        }

        // Removes any lingering model constraint (hand/cling/catch) and ensures
        // link slot 3 points back to Olimar (LA-Basic[0] / owner taskId),
        // matching ft_pikmin.rel:0x17a88..0x17b2c and SpecialSCling::exitStatus
        // (0x25ce0..0x25d4c). Side-B / Smash / Grab assume slot 3 == Olimar.
        void restoreOwnerLink(const soModuleEnumeration* am, s32 olimarTaskId)
        {
            if (!isRam(am->m_linkModule) || am->m_linkModule->isNull())
            {
                return;
            }
            soLinkModule* lm = am->m_linkModule;
            if (lm->isModelConstraint())
            {
                lm->removeModelConstraint(true);
            }
            s32 ownerTaskId = isRam(am->m_workManageModule)
                                  ? am->m_workManageModule->getInt(kPikminLaBasicOwnerTaskId)
                                  : -1;
            if (ownerTaskId <= 0)
            {
                ownerTaskId = olimarTaskId;
            }
            if (ownerTaskId <= 0)
            {
                return;
            }
            if (lm->isLink(kOlimarLinkModelSlot))
            {
                if (lm->getParentTaskId(kOlimarLinkModelSlot) == ownerTaskId)
                {
                    return;
                }
                lm->unlink(kOlimarLinkModelSlot);
            }
            if (!lm->isLink(kOlimarLinkModelSlot))
            {
                lm->link(kOlimarLinkModelSlot, ownerTaskId);
            }
        }

        void setPikminPostureAndGround(const soModuleEnumeration* am, float px, float py, float lr)
        {
            Vec3f pos(px, py, 0.0f);
            if (isRam(am->m_postureModule))
            {
                am->m_postureModule->initPos(&pos);
                am->m_postureModule->setLr(lr);
                am->m_postureModule->updateRotYLr();
            }
            soGroundModule* gm = pikminGround(am);
            if (gm != NULL)
            {
                Vec2f p2(px, py);
                gm->relocate(&p2, 0);
                gm->setShapeSafePos(&p2, 0);
            }
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

        bool tryAttachPikminGround(const soModuleEnumeration* am, float px, float py, float lr)
        {
            soGroundModule* gm = pikminGround(am);
            if (gm == NULL)
            {
                return false;
            }
            gm->setCorrect(soGroundShapeImpl::Correct_Ground_Cliff_Stop, 0);
            if (!gm->attachGround(0))
            {
                return false;
            }
            if (isRam(am->m_postureModule))
            {
                Vec3f cur = am->m_postureModule->getPos();
                if (olimarAttachSnappedFar(cur.m_x, cur.m_y, px, py))
                {
                    setPikminPostureAndGround(am, px, py, lr);
                    return false;
                }
            }
            gm->setStGroundForce(0);
            if (isRam(am->m_situationModule))
            {
                am->m_situationModule->setKind(Situation_Ground, false);
            }
            return true;
        }

        bool promoteToList0(u8* mgr, u8 srcList, void* target)
        {
            void* src = mgr + (srcList == 1u ? kOlimarList1Offset : kOlimarList2Offset);
            s32 sn = listSize(src);
            const void* eraseFn = objVtableFn(src, 0x38u);
            if (eraseFn != NULL && sn > 0 && sn <= kOlimarListCap)
            {
                for (s32 i = sn - 1; i >= 0; i--)
                {
                    if (listElemAt(src, i) == target)
                    {
                        reinterpret_cast<ListEraseFn>(eraseFn)(src, i);
                    }
                }
            }
            s32 n0 = listSize(mgr);
            if (n0 < 0 || n0 >= kOlimarMaxPikmin)
            {
                return false;
            }
            for (s32 i = 0; i < n0; i++)
            {
                if (listElemAt(mgr, i) == target)
                {
                    return false;
                }
            }
            const void* pushFn = objVtableFn(mgr, 0x30u);
            if (pushFn == NULL)
            {
                return false;
            }
            reinterpret_cast<ListElemFn>(pushFn)(mgr, &target);
            return true;
        }
    }

    void warpOlimarPikminOp(Fighter* olimar, u32 flags)
    {
        const soModuleEnumeration* m = fighterModules(olimar);
        u8* mgr = resolvePikminManager(olimar, m);
        if (mgr == NULL || !isRam(m->m_postureModule))
        {
            return;
        }
        const bool isStandby = (flags & kOlimarFlagStandby) != 0u;
        const bool airborne = (flags & kOlimarFlagAirborne) != 0u;
        const OlimarWarpMode mode = (flags & kOlimarFlagMoveDrag) != 0u ? kOlimarWarpMoveDrag : kOlimarWarpReset;

        Vec3f oliPos = m->m_postureModule->getPos();
        const float x = oliPos.m_x;
        const float y = oliPos.m_y;
        const float useLr = isStandby ? 1.0f : olimarNormalizeFacing(m->m_postureModule->getLr(), 1.0f);
        const int oliStatus = fighterStatus(m);

        float anchorX = x;
        float anchorY = y;
        float lineupLr = useLr;
        bool placeAirborne = airborne;
        if (!isStandby)
        {
            float directY = y;
            bool hasDirectGround = airborne && !olimarIsLedgeStatus(oliStatus)
                                   && extra::rayCheckGround(x, y + 4.0f, 28.0f, directY, false);
            if (olimarShouldProbeLedgeLip(oliStatus, airborne, hasDirectGround))
            {
                bool found = false;
                float candX = x;
                const float step = 6.0f * useLr;
                for (int p = 0; p < kOlimarLedgeProbeCount; p++)
                {
                    candX += step;
                    float hitY = y;
                    if (extra::rayCheckGround(candX, y + 28.0f, 52.0f, hitY, false)
                        && (found ? olimarLedgeStepSmooth(anchorY, hitY) : olimarLedgeHitInRange(y, hitY)))
                    {
                        anchorX = candX;
                        anchorY = hitY;
                        if (found)
                        {
                            break;
                        }
                        found = true;
                        lineupLr = -useLr;
                        placeAirborne = false;
                    }
                    else if (found)
                    {
                        break;
                    }
                }
            }
        }
        if (!isStandby || airborne)
        {
            resetPositionHistory(mgr, anchorX, anchorY, useLr, placeAirborne);
        }

        static const u32 kListOffs[3] = {0u, kOlimarList1Offset, kOlimarList2Offset};
        void* ptrs[kOlimarMaxPikmin];
        u8 srcLists[kOlimarMaxPikmin];
        int total = 0;
        for (u8 l = 0; l < 3; l++)
        {
            void* list = mgr + kListOffs[l];
            s32 n = listSize(list);
            if (n <= 0 || n > kOlimarListCap)
            {
                continue;
            }
            for (s32 i = 0; i < n && total < kOlimarMaxPikmin; i++)
            {
                olimarAppendUniquePtr(listElemAt(list, i), ptrs, srcLists, l, total, kOlimarMaxPikmin);
            }
        }
        if (total <= 0)
        {
            return;
        }

        float lastSafeX = anchorX;
        float lastSafeY = anchorY;
        int slotIdx = 0;
        bool movedToList0 = false;
        const s32 olimarTaskId = olimar->getTaskId();
        bool onPlatform = false;
        if (!isStandby && !placeAirborne)
        {
            float solidY = anchorY;
            bool solidHit = extra::rayCheckGround(anchorX, anchorY + 4.0f, 8.0f, solidY, false);
            float sdy = solidY - anchorY;
            onPlatform = !solidHit || sdy < -2.0f || sdy > 2.0f;
        }

        for (int i = 0; i < total; i++)
        {
            StageObject* pik = reinterpret_cast<StageObject*>(ptrs[i]);
            const soModuleEnumeration* am = pikminModules(pik);
            if (am == NULL || !pik->isActive())
            {
                continue;
            }
            int curStatus = fighterStatus(am);
            if (isStandby)
            {
                if (olimarPikminIsDying(curStatus) || olimarPikminIsLegacyTether(curStatus))
                {
                    continue;
                }
                if (isRam(am->m_visibilityModule))
                {
                    am->m_visibilityModule->setWhole(airborne ? 0 : 1);
                }
                if (airborne)
                {
                    restoreOwnerLink(am, olimarTaskId);
                    soGroundModule* gm = pikminGround(am);
                    if (gm != NULL)
                    {
                        gm->setCorrect(soGroundShapeImpl::Correct_None, 0);
                    }
                    if (isRam(am->m_kineticModule))
                    {
                        am->m_kineticModule->clearSpeedAll();
                    }
                    setPikminPostureAndGround(am, x, y, 1.0f);
                    writePikminFollowVars(am, x, y, 1.0f, true);
                }
                continue;
            }

            if (!olimarPikminCanWarp(curStatus, mode))
            {
                continue;
            }
            float px = anchorX;
            float py = anchorY;
            if (!placeAirborne)
            {
                float backDist = olimarSlotBackOffset(slotIdx, false);
                float wallDist = backDist;
                bool wallHit = extra::rayCheckWall(anchorX, anchorY + 4.0f, -lineupLr, backDist, &wallDist);
                float probeDist = wallHit ? (wallDist - 2.0f) : backDist;
                float candX = anchorX - lineupLr * (probeDist > 0.0f ? probeDist : 0.0f);
                float hitY = anchorY;
                bool groundHit = probeDist > 0.0f
                                 && extra::rayCheckGround(candX, anchorY + 6.0f, 14.0f, hitY, onPlatform);
                olimarResolveGroundSlot(anchorX, anchorY, lineupLr, backDist, wallHit, wallDist, groundHit, hitY,
                                        lastSafeX, lastSafeY, px, py);
                lastSafeX = px;
                lastSafeY = py;
            }
            slotIdx++;

            if (isRam(am->m_stopModule) && am->m_stopModule->getHitStopRealFrame() > 0)
            {
                am->m_stopModule->cancelHitStop();
            }
            setPikminPostureAndGround(am, px, py, useLr);

            int targetStatus = olimarWarpTargetStatus(placeAirborne, !placeAirborne);
            bool shouldForce = (mode == kOlimarWarpReset)
                               || (curStatus != targetStatus && curStatus != kPikminStatusFall);
            if (shouldForce && isRam(am->m_statusModule))
            {
                am->m_statusModule->changeStatusForce(targetStatus, pik->m_moduleAccesser);
            }

            // SpecialSCling::exitStatus (ft_pikmin.rel:0x25c04) writes the clung
            // opponent's bone position back into postureModule, so always verify
            // slot 3 points to Olimar and re-stamp posture/ground/kinetic state
            // AFTER changeStatusForce.
            restoreOwnerLink(am, olimarTaskId);
            setPikminPostureAndGround(am, px, py, useLr);

            if (targetStatus == kPikminStatusWait && !tryAttachPikminGround(am, px, py, useLr))
            {
                targetStatus = kPikminStatusFall;
                if (isRam(am->m_statusModule))
                {
                    am->m_statusModule->changeStatusForce(kPikminStatusFall, pik->m_moduleAccesser);
                }
                setPikminPostureAndGround(am, px, py, useLr);
            }
            if (targetStatus != kPikminStatusWait)
            {
                soGroundModule* gm = pikminGround(am);
                if (gm != NULL)
                {
                    gm->setCorrect(soGroundShapeImpl::Correct_Air, 0);
                }
                if (isRam(am->m_situationModule))
                {
                    am->m_situationModule->setKind(Situation_Air, false);
                }
            }
            if (isRam(am->m_kineticModule))
            {
                am->m_kineticModule->clearSpeedAll();
            }
            writePikminFollowVars(am, px, py, useLr, targetStatus != kPikminStatusWait);
            if (isRam(am->m_visibilityModule))
            {
                am->m_visibilityModule->setWhole(1);
            }

            if (mode == kOlimarWarpReset && srcLists[i] != 0u && promoteToList0(mgr, srcLists[i], ptrs[i]))
            {
                movedToList0 = true;
            }
        }

        if (movedToList0)
        {
            // Mirrors ft_pikmin.rel:0x25614 (jostle secondary base +8, vt+0x44, 6 - i).
            s32 n0 = listSize(mgr);
            if (n0 > 0 && n0 <= kOlimarMaxPikmin)
            {
                for (s32 i = 0; i < n0; i++)
                {
                    const soModuleEnumeration* am = pikminModules(reinterpret_cast<StageObject*>(listElemAt(mgr, i)));
                    if (am == NULL || !isRam(am->m_jostleModule))
                    {
                        continue;
                    }
                    u8* j2 = reinterpret_cast<u8*>(am->m_jostleModule) + 8;
                    const void* fn = objVtableFn(j2, 0x44u);
                    if (fn != NULL)
                    {
                        reinterpret_cast<JostleSetPrioFn>(fn)(j2, kOlimarMaxPikmin - i);
                    }
                }
            }
        }
    }
}
}
