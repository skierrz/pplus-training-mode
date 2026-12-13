#include "extra/item_spawn.h"

#include <string.h>

#ifdef __MWERKS__
#include <ft/fighter.h>
#include <ft/ft_entry.h>
#include <it/it_archive.h>
#include <it/it_create.h>
#include <it/it_manager.h>
#include <it/item.h>
#include <mt/mt_vector.h>
#include <so/item/so_item_manage_module_impl.h>
#include <so/motion/so_motion_module_impl.h>
#include <so/so_module_accesser.h>
#include <so/status/so_status_module_impl.h>
#include <so/work/so_work_manage_module_impl.h>
#endif

#include "extra/net_alloc.h"
#include "extra/stage_geom.h"
#include "extra/start_item_core.h"
#include "main/game/fighters.h"
#include "main/settings.h"
#include "main/storage/notice.h"
#include "shared/game/mem.h"

namespace tm {
namespace extra {
    namespace {
        enum {
            kTurnipFaceVar = 0x10000000,
            kTurnipPowerVar = 0x10000001,
            kTurnipAnimFace = 7,
            kPendingPreloadRetries = 90
        };

        struct LabItemNet {
            ItemFifoRing ring;
            StageGeometry geom;
            u8 geomValid;
            u8 pendingGive;
            u8 preloadRetries;
            u8 trackedTempValid;
            s16 trackedTempKind;
            u16 pad;
            u32 tempMarkedCount;
        };

        static LabItemNet s_labBuf;
        static LabItemNet* s_lab = NULL;

#ifdef __MWERKS__
        static inline soArrayFixed<itArchive*>& spawnArchiveList(itManager* mgr)
        {
            return mgr->m_itArchiveArrayList;
        }

        static inline soArrayFixed<BaseItem*>& spawnItemList(itManager* mgr)
        {
            return mgr->m_itemArrayList;
        }

        static soItemManageModule* fighterItemMod(Fighter* f)
        {
            const soModuleEnumeration* m = game::fighterModules(f);
            return (m != NULL && game::isRam(m->m_itemManageModule)) ? m->m_itemManageModule : NULL;
        }

        static bool ejectHeldItem(Fighter* f, BaseItem* item)
        {
            soItemManageModule* im = fighterItemMod(f);
            if (im == NULL || !im->isHaveItem(0u))
            {
                return false;
            }
            soItemInfo info;
            im->getHaveItemInfo(&info, 0u);
            if (info.m_item != item)
            {
                return false;
            }
            u32 slot0 = 0u;
            im->removeItem(slot0);
            return true;
        }

        static void applyTurnipOverrideOnItem(BaseItem* item, u8 turnipChoice)
        {
            u8 apply = 0;
            s8 face = -1;
            s8 power = 0;
            startItemResolvePeachTurnip(turnipChoice, apply, face, power);
            if (apply == 0 || face < 0)
            {
                return;
            }
            if (!game::isRam(item) || !game::isRam(item->m_moduleAccesser))
            {
                return;
            }
            const soModuleEnumeration* im = item->m_moduleAccesser->m_enumerationStart;
            if (!game::isRam(im) || !game::isRam(im->m_workManageModule))
            {
                return;
            }
            im->m_workManageModule->setInt(static_cast<int>(face), kTurnipFaceVar);
            im->m_workManageModule->setInt(static_cast<int>(power), kTurnipPowerVar);
            if (game::isRam(im->m_motionModule) && im->m_motionModule->getOtherAnimSize() >= 1
                && im->m_motionModule->getOtherAnimKind(0) == kTurnipAnimFace)
            {
                im->m_motionModule->setOtherAnimFrame(static_cast<float>(face), 0);
            }
        }

        // Scans itManager's live archive list for a fighter-owned ItemEx 0x4B archive
        // matching `targetBaseKind` (0x55 Link Bomb or 0x5B Toon Link Bomb). Prefers
        // `preferSlotId` first, then falls back to any resident fighter slot 0..3.
        static bool findResidentItemEx4B(itManager* mgr, u32 preferSlotId, s16 targetBaseKind, u32& outVar)
        {
            soArrayFixed<itArchive*>& list = spawnArchiveList(mgr);
            bool foundAny = false;
            u32 anyVar = 0u;
            for (s32 i = 0, n = list.size(); i < n; i++)
            {
                itArchive* arc = list.at(i);
                if (!game::isRam(arc)
                    || !itemArchiveMatchesItemEx(static_cast<s32>(arc->m_itKind), arc->m_itVariation, targetBaseKind))
                {
                    continue;
                }
                if (preferSlotId != 0xFFFFFFFFu && (arc->m_itVariation >> 20) == preferSlotId)
                {
                    outVar = arc->m_itVariation;
                    return true;
                }
                if (!foundAny)
                {
                    anyVar = arc->m_itVariation;
                    foundAny = true;
                }
            }
            if (foundAny)
            {
                outVar = anyVar;
                return true;
            }
            return false;
        }

        static bool isFighterKindResidentInMatch(int reqFtKind)
        {
            if (reqFtKind < 0)
            {
                return true;
            }
            game::FighterRef refs[game::kMaxFighters];
            int n = game::listFighters(refs, game::kMaxFighters);
            for (int i = 0; i < n; i++)
            {
                if (game::fighterKind(refs[i].entryId, false) == reqFtKind)
                {
                    return true;
                }
            }
            return false;
        }
#endif
    } // namespace

    u32 markTrackedTempItemArchive(s16& trackedTempKind, u8& trackedTempValid, s16 keepKind)
    {
#ifdef __MWERKS__
        itManager* mgr = itManager::getInstance();
        if (!trackedTempValid || (keepKind != kItemKindNone && trackedTempKind == keepKind) || !game::isRam(mgr))
        {
            return 0u;
        }
        u32 marked = 0u;
        soArrayFixed<itArchive*>& list = spawnArchiveList(mgr);
        for (s32 i = 0, n = list.size(); i < n; i++)
        {
            itArchive* arc = list.at(i);
            if (game::isRam(arc) && arc->m_type == itArchive::Temp
                && static_cast<s16>(arc->m_itKind) == trackedTempKind && arc->m_itVariation == 0u)
            {
                arc->m_4 = 1;
                marked++;
            }
        }
        trackedTempValid = 0u;
        trackedTempKind = kItemKindNone;
        return marked;
#else
        (void)trackedTempKind;
        (void)trackedTempValid;
        (void)keepKind;
        return 0u;
#endif
    }

    bool isItemInstanceAlive(s32 instanceId)
    {
#ifdef __MWERKS__
        itManager* mgr = itManager::getInstance();
        if (instanceId == kItemNoInstanceId || !game::isRam(mgr))
        {
            return false;
        }
        return game::isRam(mgr->getItemFromInstanceId(instanceId));
#else
        (void)instanceId;
        return false;
#endif
    }

    void removeItemInstanceSafe(s32 instanceId)
    {
#ifdef __MWERKS__
        itManager* mgr = itManager::getInstance();
        if (instanceId == kItemNoInstanceId || !game::isRam(mgr))
        {
            return;
        }
        BaseItem* item = mgr->getItemFromInstanceId(instanceId);
        if (!game::isRam(item))
        {
            return;
        }
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        for (int i = 0; i < n; i++)
        {
            if (ejectHeldItem(refs[i].fighter, item) || ejectHeldItem(refs[i].partner, item))
            {
                break;
            }
        }
        // Re-check via instanceId in case soItemManageModule::removeItem only detached the hand link.
        item = mgr->getItemFromInstanceId(instanceId);
        if (game::isRam(item))
        {
            mgr->removeItem(item);
        }
#else
        (void)instanceId;
#endif
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    bool spawnItemForFighter(Fighter* p1, int p1EntryId, s16 targetKind,
                             float p1X, float p1Y, float p1Lr,
                             bool hasGeom, float stageLeftX, float stageRightX,
                             bool preferHand, bool allowGroundFront,
                             u8 peachTurnipChoice,
                             s16& trackedTempKind, u8& trackedTempValid,
                             u32& tempMarkedCount, ItemSpawnResult& out)
    {
        memset(&out, 0, sizeof(out));
        out.instanceId = kItemNoInstanceId;
#ifdef __MWERKS__
        itManager* mgr = itManager::getInstance();
        soItemManageModule* im = fighterItemMod(p1);
        if (!game::isRam(mgr) || !game::isRam(p1) || im == NULL || targetKind < 0)
        {
            return false;
        }
        const bool p1Holding = im->isHaveItem(0u);
        const bool putInHand = preferHand && !p1Holding;
        if (!putInHand && !allowGroundFront)
        {
            return false;
        }

        // Gate fighter-packed items cleanly (never fall back to raw 0x55 var 0 Double Cherry).
        const int reqFt = itemKindRequiredResidentFighter(targetKind);
        if (reqFt >= 0 && !isFighterKindResidentInMatch(reqFt))
        {
            if (targetKind == kItemKindLinkBomb) out.failNotice = "Link must be in the match";
            else if (targetKind == kItemKindToonLinkBomb) out.failNotice = "Toon Link must be in the match";
            else out.failNotice = "R.O.B. must be in the match";
            return false;
        }

        itKind spawnKind = static_cast<itKind>(targetKind);
        u32 spawnVar = 0u;
        bool useItemEx = false;
        if (itemKindUsesItemEx4B(targetKind))
        {
            ftEntry* entry = extraEntry(p1EntryId);
            u32 prefSlot = (game::isRam(entry) && entry->m_entryId == p1EntryId && entry->m_slotIndex >= 0)
                               ? static_cast<u32>(entry->m_slotIndex)
                               : 0xFFFFFFFFu;
            if (!findResidentItemEx4B(mgr, prefSlot, targetKind, spawnVar))
            {
                out.failNotice = (targetKind == kItemKindToonLinkBomb) ? "Toon Link must be in the match"
                                                                       : "Link must be in the match";
                return false;
            }
            spawnKind = static_cast<itKind>(kItemKindItemEx);
            useItemEx = true;
        }

        if (useItemEx || reqFt >= 0)
        {
            if (!mgr->isCompItemKindArchive(spawnKind, spawnVar, false))
            {
                out.pendingPreload = 1u;
                return false;
            }
        }
        else
        {
            if (trackedTempValid && trackedTempKind != targetKind)
            {
                tempMarkedCount += markTrackedTempItemArchive(trackedTempKind, trackedTempValid, targetKind);
            }
            if (!mgr->isCompItemKindArchive(spawnKind, spawnVar, false))
            {
                itArchive* arc = mgr->preloadItemKindArchive(spawnKind, spawnVar, itArchive::Temp, false);
                if (game::isRam(arc) && arc->m_type == itArchive::Temp)
                {
                    trackedTempValid = 1u;
                    trackedTempKind = static_cast<s16>(arc->m_itKind);
                }
                if (!mgr->isCompItemKindArchive(spawnKind, spawnVar, false))
                {
                    out.pendingPreload = 1u;
                    return false;
                }
            }
        }

        float sx = p1X;
        float sy = p1Y;
        if (!putInHand)
        {
            computeLabItemGroundPos(p1X, p1Y, p1Lr, hasGeom, stageLeftX, stageRightX, sx, sy);
        }
        Vec3f pos(sx, sy, 0.0f);
        int ownerTask = p1->m_taskId;
        BaseItem* item = mgr->createItem(&pos, p1Lr, spawnKind, spawnVar, ownerTask);
        if (!game::isRam(item))
        {
            return false;
        }
        item->setTeamOwnerTaskId(ownerTask);

        if (putInHand)
        {
            if (!im->haveItem(item, 0u, false, false))
            {
                if (!allowGroundFront)
                {
                    mgr->removeItem(item);
                    return false;
                }
                out.usedHand = 0u;
            }
            else
            {
                out.usedHand = 1u;
            }
        }
        else
        {
            out.usedHand = 0u;
        }

        if (targetKind == kItemKindPeachTurnip)
        {
            applyTurnipOverrideOnItem(item, peachTurnipChoice);
        }

        out.item = item;
        out.instanceId = item->m_instanceId;
        return true;
#else
        (void)p1; (void)p1EntryId; (void)targetKind; (void)p1X; (void)p1Y; (void)p1Lr;
        (void)hasGeom; (void)stageLeftX; (void)stageRightX; (void)preferHand; (void)allowGroundFront;
        (void)peachTurnipChoice; (void)trackedTempKind; (void)trackedTempValid; (void)tempMarkedCount;
        return false;
#endif
    }

    void stepInfiniteItemFuses(bool infinite)
    {
        if (!infinite)
        {
            return;
        }
#ifdef __MWERKS__
        itManager* mgr = itManager::getInstance();
        if (!game::isRam(mgr))
        {
            return;
        }
        soArrayFixed<BaseItem*>& list = spawnItemList(mgr);
        for (s32 i = 0, n = list.size(); i < n; i++)
        {
            BaseItem* item = list.at(i);
            if (!game::isRam(item) || !game::isRam(item->m_moduleAccesser))
            {
                continue;
            }
            const soModuleEnumeration* m = item->m_moduleAccesser->m_enumerationStart;
            if (!game::isRam(m) || !game::isRam(m->m_workManageModule) || !game::isRam(m->m_statusModule))
            {
                continue;
            }
            s32 kind = static_cast<s32>(item->m_kind);
            u32 var = static_cast<u32>(item->m_variation);
            bool walkFlag = (kind == kItemKindBobOmb) && m->m_workManageModule->isFlag(kItemWorkBobOmbWalkFlag);
            s32 minF = itemFuseMinFrames(kind, var, walkFlag);
            if (minF <= 0)
            {
                continue;
            }
            s32 st = m->m_statusModule->getStatusKind();
            s32 cur = m->m_workManageModule->getInt(kItemWorkFuseCounter);
            if (itemFuseShouldClamp(cur, st, minF))
            {
                m->m_workManageModule->setInt(minF, kItemWorkFuseCounter);
            }
        }
#endif
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    void labItemAttach()
    {
        memset(&s_labBuf, 0, sizeof(s_labBuf));
        s_lab = &s_labBuf;
        itemFifoReset(s_lab->ring);
        s_lab->trackedTempKind = kItemKindNone;
    }

    void labItemDetach()
    {
        if (s_lab != NULL)
        {
            labItemClearAll();
            markTrackedTempItemArchive(s_lab->trackedTempKind, s_lab->trackedTempValid, kItemKindNone);
        }
        s_lab = NULL;
    }

    void labItemPrepareSwap()
    {
        if (s_lab == NULL)
        {
            return;
        }
        labItemClearAll();
        markTrackedTempItemArchive(s_lab->trackedTempKind, s_lab->trackedTempValid, kItemKindNone);
        s_lab->pendingGive = 0u;
        s_lab->preloadRetries = 0u;
        s_lab->geomValid = 0u;
    }

    void labItemOnSavestateLoad()
    {
        if (s_lab == NULL)
        {
            return;
        }
        // Snapshot restores its own live item world; drop stale tracking IDs without mutating restored items.
        itemFifoReset(s_lab->ring);
        s_lab->pendingGive = 0u;
        s_lab->preloadRetries = 0u;
    }

    void labItemRequestGive()
    {
        if (s_lab != NULL)
        {
            s_lab->pendingGive = 1u;
            s_lab->preloadRetries = kPendingPreloadRetries;
        }
    }

    void labItemClearAll()
    {
        if (s_lab == NULL)
        {
            return;
        }
        for (u8 i = 0u; i < s_lab->ring.count && i < kItemFifoCapacity; i++)
        {
            removeItemInstanceSafe(s_lab->ring.ids[i]);
        }
        itemFifoReset(s_lab->ring);
        s_lab->pendingGive = 0u;
        s_lab->preloadRetries = 0u;
    }

    u8 labItemActiveCount()
    {
        return s_lab != NULL ? s_lab->ring.count : 0u;
    }

    void labItemFrame()
    {
        LabItemNet* net = s_lab;
        if (net == NULL)
        {
            return;
        }
        const main::Settings& s = main::settings();
        stepInfiniteItemFuses(s.stageOptions.labItemFuse == kItemFuseInfinite);

        // Compact dead items out of the 4-slot FIFO ring.
        if (net->ring.count > 0u)
        {
            u8 aliveMask = 0u;
            for (u8 i = 0u; i < net->ring.count && i < kItemFifoCapacity; i++)
            {
                if (isItemInstanceAlive(net->ring.ids[i]))
                {
                    aliveMask |= static_cast<u8>(1u << i);
                }
            }
            itemFifoCompactAlive(net->ring, aliveMask);
        }

        if (!net->pendingGive)
        {
            return;
        }

        game::FighterRef hmn;
        game::FighterState fs;
        if (!game::findFighter(false, hmn) || !game::readState(hmn, fs) || game::outOfPlay(fs.status, true))
        {
            net->pendingGive = 0u;
            return;
        }
        if (!net->geomValid)
        {
            net->geomValid = queryStageGeometry(net->geom, false, true) ? 1u : 0u;
        }

        const int p1FtKind = game::fighterKind(hmn.entryId, false);
        const s16 targetKind = resolveUniversalItemKind(s.stageOptions.labItemChoice, p1FtKind, false);
        float p1Lr = 1.0f;
#ifdef __MWERKS__
        const soModuleEnumeration* hm = game::fighterModules(hmn.fighter);
        if (hm != NULL && game::isRam(hm->m_postureModule))
        {
            p1Lr = hm->m_postureModule->getLr();
        }
#endif

        bool hasFloor = net->geomValid != 0u && net->geom.floor.valid;
        ItemSpawnResult res;
        bool ok = spawnItemForFighter(hmn.fighter, hmn.entryId, targetKind,
                                      fs.x, fs.y, p1Lr,
                                      hasFloor, net->geom.floor.leftX, net->geom.floor.rightX,
                                      true, true, s.characterRng.peachTurnip,
                                      net->trackedTempKind, net->trackedTempValid,
                                      net->tempMarkedCount, res);
        if (ok)
        {
            s32 evict = kItemNoInstanceId;
            itemFifoPush(net->ring, res.instanceId, evict);
            if (evict != kItemNoInstanceId)
            {
                removeItemInstanceSafe(evict);
            }
            net->pendingGive = 0u;
            net->preloadRetries = 0u;
        }
        else if (res.pendingPreload != 0u && net->preloadRetries > 0u)
        {
            net->preloadRetries--;
        }
        else
        {
            net->pendingGive = 0u;
            net->preloadRetries = 0u;
            if (res.failNotice != NULL)
            {
                storage::notice(storage::kNoticeError, "%s", res.failNotice);
            }
        }
    }

} // namespace extra
} // namespace tm
