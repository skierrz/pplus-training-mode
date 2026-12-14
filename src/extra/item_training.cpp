#include "extra/item_training.h"

#include <ft/fighter.h>
#include <it/it_archive.h>
#include <it/it_create.h>
#include <it/it_manager.h>
#include <it/item.h>
#include <mt/mt_vector.h>
#include <so/item/so_item_manage_module_impl.h>
#include <so/posture/so_posture_module_impl.h>
#include <so/so_module_accesser.h>
#include <so/status/so_status_module_impl.h>
#include <string.h>

#include "extra/drill_frame_snapshot.h"
#include "extra/item_spawn.h"
#include "extra/net_alloc.h"
#include "extra/stage_geom.h"
#include "main/game/fighters.h"
#include "main/game/tracker.h"
#include "main/settings.h"
#include "main/storage/notice.h"
#include "shared/game/mem.h"
#include "shared/log.h"

namespace tm {
namespace extra {
    namespace {
        enum {
            kWorkInstance = 0x20,
            kLaAgtChainCount = 81 // LA-Basic[81]: P+ 3.2.1 consecutive mid-air AGT count
        };

        struct ItemTrainingNet {
            ItemTrainingConfig cfg;
            ItemTrainingCoreState core;
            ItemTrainingFrameInput scratchIn;
            StageGeometry geom;
            u8 geomValid;
            u8 refillRequested;
            u8 spawnedThisFrame;
            u8 trackedTempValid;
            s16 trackedTempKind;
            s16 lastPreloadKind;
            u8 lastPreloadReady;
            u8 lastHaveOk;
            s8 lastItemStatus;
            u32 spawnCount;
            u32 spawnFailures;
            u32 removeCount;
            u32 tempMarkedCount;
#if TM_TEST_TELEMETRY
            u8 probeHold;
            ItemTrainingDebugBlock debug;
#endif
        };

        static ItemTrainingNet* s_net = NULL;
        static ItemTrainingNet s_netBuf;
        static ItemTrainingConfig s_fallbackCfg = { 0, kItemFocusFreeLab, kItemAuto, kRefillOnEmpty, kItemFuseNormal };

#ifdef __MWERKS__
#pragma dont_inline on
#endif
        static bool inRam(const void* p)
        {
            return game::isRam(p);
        }

        static soItemManageModule* fighterItemModule(Fighter* fighter)
        {
            const soModuleEnumeration* m = game::fighterModules(fighter);
            return (m != NULL && inRam(m->m_itemManageModule)) ? m->m_itemManageModule : NULL;
        }

        // Access through soArrayFixed<T> base so MWCC does not instantiate
        // soArrayList<itArchive*, 128>::at() template code.
        static soArrayFixed<itArchive*>& archiveList(itManager* mgr)
        {
            return mgr->m_itArchiveArrayList;
        }

        static soArrayFixed<BaseItem*>& itemList(itManager* mgr)
        {
            return mgr->m_itemArrayList;
        }

        // Marks ONLY our explicitly preloaded itArchive::Temp entry for safe GC
        // by itManager::processBegin once isRemovable() holds. Never touches
        // Common (m_type == 2) or ItemEx (m_type == 17 / >= 18) archives.
        static u32 markTrackedTempArchive(ItemTrainingNet& net, s16 keepKind)
        {
            itManager* mgr = itManager::getInstance();
            if (!net.trackedTempValid || (keepKind != kItemKindNone && net.trackedTempKind == keepKind)
                || !inRam(mgr))
            {
                return 0u;
            }
            u32 marked = 0u;
            soArrayFixed<itArchive*>& list = archiveList(mgr);
            for (s32 i = 0, n = list.size(); i < n; i++)
            {
                itArchive* arc = list.at(i);
                if (inRam(arc) && arc->m_type == itArchive::Temp
                    && static_cast<s16>(arc->m_itKind) == net.trackedTempKind && arc->m_itVariation == 0u)
                {
                    arc->m_4 = 1;
                    marked++;
                    net.tempMarkedCount++;
                }
            }
            net.trackedTempValid = 0;
            return marked;
        }

        static bool ejectIfHeldBy(Fighter* f, BaseItem* item)
        {
            soItemManageModule* im = fighterItemModule(f);
            u32 slot0 = 0u;
            if (im == NULL || !im->isHaveItem(slot0))
            {
                return false;
            }
            soItemInfo info;
            im->getHaveItemInfo(&info, slot0);
            if (info.m_item != item)
            {
                return false;
            }
            im->removeItem(slot0);
            return true;
        }

        static bool removeItemInstanceClean(ItemTrainingNet& net, s32 instanceId)
        {
            itManager* mgr = itManager::getInstance();
            if (instanceId == kItemNoInstanceId || !inRam(mgr))
            {
                return false;
            }
            BaseItem* item = mgr->getItemFromInstanceId(instanceId);
            if (!inRam(item))
            {
                return false;
            }
            game::FighterRef refs[game::kMaxFighters];
            const int n = game::listFighters(refs, game::kMaxFighters);
            for (int i = 0; i < n; i++)
            {
                if (ejectIfHeldBy(refs[i].fighter, item) || ejectIfHeldBy(refs[i].partner, item))
                {
                    net.removeCount++;
                    return true;
                }
            }
            mgr->removeItem(item);
            net.removeCount++;
            return true;
        }

        static BaseItem* spawnAndGiveToFighter(ItemTrainingNet& net, Fighter* fighter, int entryId, s16 kind,
                                               float x, float y, float lr, bool rawProbe = false,
                                               u8* outFailKind = NULL)
        {
            if (outFailKind != NULL)
            {
                *outFailKind = 0u;
            }
            if (rawProbe)
            {
                itManager* mgr = itManager::getInstance();
                soItemManageModule* im = fighterItemModule(fighter);
                if (!inRam(mgr) || im == NULL || kind < 0 || im->isHaveItem(0u))
                {
                    return NULL;
                }
                if (net.lastPreloadKind != kind)
                {
                    markTrackedTempArchive(net, kind);
                    net.lastPreloadKind = kind;
                }
                const itKind itK = static_cast<itKind>(kind);
                if (!mgr->isCompItemKindArchive(itK, 0u, false))
                {
                    itArchive* arc = mgr->preloadItemKindArchive(itK, 0u, itArchive::Temp, false);
                    if (inRam(arc) && arc->m_type == itArchive::Temp)
                    {
                        net.trackedTempValid = 1;
                        net.trackedTempKind = static_cast<s16>(arc->m_itKind);
                    }
                    if (!mgr->isCompItemKindArchive(itK, 0u, false))
                    {
                        net.lastPreloadReady = 0;
                        return NULL;
                    }
                }
                net.lastPreloadReady = 1;
                Vec3f pos(x, y, 0.0f);
                BaseItem* item = mgr->createItem(&pos, lr, itK, 0u, fighter->m_taskId);
                if (!inRam(item))
                {
                    net.spawnFailures++;
                    return NULL;
                }
                item->setTeamOwnerTaskId(fighter->m_taskId);
                const bool ok = im->haveItem(item, 0u, false, false);
                net.lastHaveOk = ok ? 1 : 0;
                if (!ok)
                {
                    mgr->removeItem(item);
                    net.spawnFailures++;
                    return NULL;
                }
                net.spawnCount++;
                return item;
            }
            if (net.lastPreloadKind != kind)
            {
                markTrackedTempArchive(net, kind);
                net.lastPreloadKind = kind;
            }
            bool hasFloor = net.geomValid != 0u && net.geom.floor.valid;
            ItemSpawnResult res;
            bool ok = spawnItemForFighter(fighter, entryId, kind, x, y, lr,
                                          hasFloor, net.geom.floor.leftX, net.geom.floor.rightX,
                                          true, false, main::settings().characterRng.peachTurnip,
                                          net.trackedTempKind, net.trackedTempValid, net.tempMarkedCount, res);
            net.lastPreloadReady = (ok || res.pendingPreload == 0u) ? 1u : 0u;
            net.lastHaveOk = res.usedHand;
            if (!ok)
            {
                if (res.pendingPreload == 0u)
                {
                    net.spawnFailures++;
                    if (outFailKind != NULL)
                    {
                        *outFailKind = (res.failNotice != NULL) ? 2u : 1u;
                    }
                    if (res.failNotice != NULL)
                    {
                        storage::notice(storage::kNoticeError, "%s", res.failNotice);
                    }
                }
                return NULL;
            }
            net.spawnCount++;
            return res.item;
        }

#if TM_TEST_TELEMETRY
        static bool processProbeCommand(ItemTrainingNet& net, Fighter* p1, float x, float y, float lr)
        {
            ItemTrainingDebugBlock& d = net.debug;
            if (d.cmdSeq == d.cmdDoneSeq)
            {
                return false;
            }
            itManager* mgr = itManager::getInstance();
            d.cmdResult = 0;
            const u32 op = d.cmdOp;
            if ((op == kItemProbePreload || op == kItemProbeCheckReady) && inRam(mgr))
            {
                const itKind k = static_cast<itKind>(d.cmdArg0);
                if (op == kItemProbePreload)
                {
                    itArchive* arc = mgr->preloadItemKindArchive(k, 0u, itArchive::Temp, false);
                    const bool okArc = inRam(arc);
                    d.probeArcPtr = okArc ? reinterpret_cast<u32>(arc) : 0u;
                    d.probeArcType = okArc ? static_cast<s32>(arc->m_type) : -1;
                    d.probeArcKind = okArc ? static_cast<s32>(arc->m_itKind) : -1;
                    if (okArc && arc->m_type == itArchive::Temp)
                    {
                        net.trackedTempValid = 1;
                        net.trackedTempKind = static_cast<s16>(arc->m_itKind);
                    }
                }
                d.cmdResult = mgr->isCompItemKindArchive(k, 0u, false) ? 1 : 0;
                net.lastPreloadReady = static_cast<u8>(d.cmdResult);
            }
            else if (op == kItemProbeSpawnGive && inRam(p1))
            {
                removeItemInstanceClean(net, net.core.trackedInstanceId);
                itemTrainingCoreNotifyRemoved(net.core);
                BaseItem* item = spawnAndGiveToFighter(net, p1, -1, static_cast<s16>(d.cmdArg0), x, y, lr, true);
                d.probeItemPtr = inRam(item) ? reinterpret_cast<u32>(item) : 0u;
                if (inRam(item))
                {
                    itemTrainingCoreNotifySpawned(net.core, item->m_instanceId, static_cast<s16>(d.cmdArg0));
                    net.spawnedThisFrame = 1;
                    net.probeHold = 1;
                    d.cmdResult = 1;
                }
            }
            else if (op == kItemProbeRemove || op == kItemProbeDetachCleanup)
            {
                net.probeHold = 0;
                if (op == kItemProbeDetachCleanup)
                {
                    net.cfg.enabled = 0;
                }
                d.cmdResult = removeItemInstanceClean(net, net.core.trackedInstanceId) ? 1 : 0;
                itemTrainingCoreNotifyRemoved(net.core);
                if (op == kItemProbeDetachCleanup)
                {
                    markTrackedTempArchive(net, kItemKindNone);
                    d.cmdResult = 1;
                }
            }
            else if (op == kItemProbeCleanupTemp)
            {
                d.cmdResult = static_cast<s32>(markTrackedTempArchive(net, kItemKindNone));
            }
            else if (op == kItemProbeSetMode)
            {
                net.probeHold = 0;
                ItemTrainingConfig c;
                c.enabled = d.cmdArg0 != 0 ? 1 : 0;
                c.focus = static_cast<u8>(d.cmdArg1 & 0xFF);
                c.itemChoice = static_cast<u8>((d.cmdArg1 >> 8) & 0xFF);
                c.refillMode = static_cast<u8>((d.cmdArg1 >> 16) & 0xFF);
                c.itemFuse = static_cast<u8>((d.cmdArg1 >> 24) & 0xFF);
                itemTrainingSetConfig(c);
                d.cmdResult = 1;
            }
            else if (op == kItemProbeRequestRefill)
            {
                itemTrainingRequestRefill();
                d.cmdResult = 1;
            }
            d.cmdDoneSeq = d.cmdSeq;
            return true;
        }

        static void syncDebugBlock(ItemTrainingNet& net, s32 frame, u8 p1Holding, s16 p1HeldKind)
        {
            ItemTrainingDebugBlock& d = net.debug;
            d.frame = static_cast<u32>(frame >= 0 ? frame : 0);
            d.trackedInstanceId = net.core.trackedInstanceId;
            itManager* mgr = itManager::getInstance();
            d.archiveListSize = inRam(mgr) ? archiveList(mgr).size() : -1;
            d.itemListSize = inRam(mgr) ? itemList(mgr).size() : -1;
            d.spawnCount = net.spawnCount;
            d.spawnFailures = net.spawnFailures;
            d.removeCount = net.removeCount;
            d.tempMarkedCount = net.tempMarkedCount;
            d.p1HeldKind = p1HeldKind;
            d.lastPreloadReady = net.lastPreloadReady;
            d.lastHaveOk = net.lastHaveOk;
            d.lastItemStatus = net.lastItemStatus;
            memcpy(&d.hud, &net.core.hud, sizeof(ItemHudView));
            d.hud.p1HoldingItem = p1Holding;
        }
#endif
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
    } // namespace

    void itemTrainingAttach()
    {
        memset(&s_netBuf, 0, sizeof(s_netBuf));
        s_net = &s_netBuf;
        if (s_net == NULL)
        {
            return;
        }
        memcpy(&s_net->cfg, &s_fallbackCfg, sizeof(ItemTrainingConfig));
        s_net->lastPreloadKind = kItemKindNone;
        s_net->lastItemStatus = -1;
        itemTrainingCoreReset(s_net->core);
#if TM_TEST_TELEMETRY
        s_net->debug.magic = kItemTrainingDebugMagic;
        s_net->debug.version = kItemTrainingDebugVersion;
        s_net->debug.trackedInstanceId = kItemNoInstanceId;
        s_net->debug.probeArcType = -1;
        s_net->debug.probeArcKind = -1;
        TM_LOG("item_training: debug block at %08x\n", reinterpret_cast<u32>(&s_net->debug));
#endif
    }

    void itemTrainingDetach()
    {
        if (s_net != NULL)
        {
            removeItemInstanceClean(*s_net, s_net->core.trackedInstanceId);
            itemTrainingCoreNotifyRemoved(s_net->core);
            markTrackedTempArchive(*s_net, kItemKindNone);
        }
        s_net = NULL;
    }

    void itemTrainingReset()
    {
        if (s_net == NULL)
        {
            return;
        }
        removeItemInstanceClean(*s_net, s_net->core.trackedInstanceId);
        itemTrainingCoreReset(s_net->core);
        s_net->refillRequested = 0;
        s_net->spawnedThisFrame = 0;
        s_net->geomValid = 0;
    }

    void itemTrainingPrepareSwap()
    {
        if (s_net == NULL)
        {
            return;
        }
        removeItemInstanceClean(*s_net, s_net->core.trackedInstanceId);
        itemTrainingCoreNotifyRemoved(s_net->core);
        markTrackedTempArchive(*s_net, kItemKindNone);
        s_net->lastPreloadKind = kItemKindNone;
        s_net->lastItemStatus = -1;
        itemTrainingReset();
    }

    void itemTrainingOnSavestateLoad()
    {
        if (s_net == NULL)
        {
            return;
        }
        // Restored snapshot owns live Brawl items; clear our cached tracking state
        // without mutating restored itManager archives.
        s_net->lastItemStatus = -1;
        itemTrainingReset();
    }

    void itemTrainingRequestRefill()
    {
        if (s_net != NULL)
        {
            s_net->refillRequested = 1;
        }
    }

    void itemTrainingSetConfig(const ItemTrainingConfig& cfg)
    {
        s_fallbackCfg.enabled = cfg.enabled ? 1 : 0;
        s_fallbackCfg.focus = cfg.focus < kItemFocusCount ? cfg.focus : static_cast<u8>(kItemFocusFreeLab);
        s_fallbackCfg.itemChoice = cfg.itemChoice < kItemChoiceCount ? cfg.itemChoice : static_cast<u8>(kItemAuto);
        s_fallbackCfg.refillMode = cfg.refillMode < kRefillModeCount ? cfg.refillMode : static_cast<u8>(kRefillOnEmpty);
        s_fallbackCfg.itemFuse = cfg.itemFuse < kItemFuseModeCount ? cfg.itemFuse : static_cast<u8>(kItemFuseNormal);
        if (s_net != NULL)
        {
            memcpy(&s_net->cfg, &s_fallbackCfg, sizeof(ItemTrainingConfig));
        }
    }

    const ItemTrainingConfig& itemTrainingConfig()
    {
        return s_net != NULL ? s_net->cfg : s_fallbackCfg;
    }

    const ItemTrainingCoreState* itemTrainingState()
    {
        return s_net != NULL ? &s_net->core : NULL;
    }

    const ItemHudView* itemTrainingHudView()
    {
        return s_net != NULL ? &s_net->core.hud : NULL;
    }

#if TM_TEST_TELEMETRY
    const ItemTrainingDebugBlock* itemTrainingDebugBlock()
    {
        return s_net != NULL ? &s_net->debug : NULL;
    }
#endif

    void itemTrainingStep()
    {
        ItemTrainingNet* net = s_net;
        const ExtraFrameSnapshot* snap = extraFrameSnapshot();
        if (net == NULL || snap == NULL)
        {
            return;
        }
        if (!net->geomValid)
        {
            net->geomValid = queryStageGeometry(net->geom, false, true) ? 1 : 0;
        }

        stepInfiniteItemFuses(net->cfg.enabled != 0u && net->cfg.itemFuse == kItemFuseInfinite);

        int p1Idx = -1;
        int p1EntryId = -1;
        Fighter* p1Fighter = NULL;
        float p1X = 0.0f;
        float p1Y = 10.0f;
        float p1Lr = 1.0f;
        for (int i = 0; i < game::kMaxTracked; i++)
        {
            const ExtraSlotSnap& ss = snap->slots[i];
            if (ss.valid && ss.tracked != NULL && !ss.tracked->partner && !ss.tracked->cpu
                && inRam(ss.tracked->fighter))
            {
                p1Idx = i;
                p1EntryId = ss.tracked->entryId;
                p1Fighter = ss.tracked->fighter;
                if (ss.hasBody)
                {
                    p1X = ss.body.x;
                    p1Y = ss.body.y;
                }
                p1Lr = ss.lrSign;
                break;
            }
        }

#if TM_TEST_TELEMETRY
        const bool probeBypass = processProbeCommand(*net, p1Fighter, p1X, p1Y, p1Lr) || (net->probeHold != 0);
#else
        const bool probeBypass = false;
#endif

        u8 p1Holding = 0;
        s16 p1HeldKind = kItemKindNone;
        soItemManageModule* p1Im = fighterItemModule(p1Fighter);
        if (p1Im != NULL && p1Im->isHaveItem(0u))
        {
            p1Holding = 1;
            p1HeldKind = static_cast<s16>(p1Im->getHaveItemKind(0u));
        }

        if (!net->cfg.enabled && (probeBypass || net->core.trackedInstanceId == kItemNoInstanceId))
        {
            net->refillRequested = 0;
            net->spawnedThisFrame = 0;
#if TM_TEST_TELEMETRY
            syncDebugBlock(*net, snap->frame, p1Holding, p1HeldKind);
#endif
            return;
        }

        ItemTrainingFrameInput& in = net->scratchIn;
        memset(&in, 0, sizeof(in));
        in.frame = snap->frame;
        in.active = net->cfg.enabled;
        in.focus = net->cfg.focus;
        in.itemChoice = net->cfg.itemChoice;
        in.refillMode = net->cfg.refillMode;
        in.p1Slot = static_cast<s8>(p1Idx);
        in.p1FtKind = -1;
        in.p1Status = -1;
        in.p1HoldingItem = p1Holding;
        in.p1HeldKind = p1HeldKind;
        in.itemStatus = -1;
        in.manualRefillRequested = net->refillRequested;
        in.spawnedThisFrame = net->spawnedThisFrame;
        net->refillRequested = 0;
        net->spawnedThisFrame = 0;

        if (p1Idx >= 0)
        {
            const ExtraSlotSnap& p1s = snap->slots[p1Idx];
            in.p1FtKind = static_cast<s16>(p1s.ftKind);
            in.p1Status = p1s.tracked->cur.status;
            in.p1Hitstun = p1s.tracked->cur.hitstun;
            in.p1Airborne = p1s.tracked->cur.airborne;
            in.p1OutOfPlay = p1s.outOfPlay;
            if (p1s.modules != NULL)
            {
                in.p1LaBasic81 = workInt(p1s.modules, kWorkInstance, kLaAgtChainCount);
            }
            const u8 evN = p1s.tracked->eventCount < kFaMaxEvents ? p1s.tracked->eventCount
                                                                  : static_cast<u8>(kFaMaxEvents);
            in.p1EventCount = evN;
            for (int k = 0; k < evN; k++)
            {
                in.p1Events[k].status = p1s.tracked->events[k].status;
                in.p1Events[k].prev = p1s.tracked->events[k].prev;
            }
        }

        itManager* mgr = itManager::getInstance();
        int itemHitTaskId = -1;
        if (inRam(mgr) && net->core.trackedInstanceId != kItemNoInstanceId)
        {
            BaseItem* item = mgr->getItemFromInstanceId(net->core.trackedInstanceId);
            if (inRam(item))
            {
                in.trackedItemAlive = 1;
                itemHitTaskId = item->m_attackHitTaskId;
                soModuleAccesser* acc = item->m_moduleAccesser;
                if (inRam(acc) && inRam(acc->m_enumerationStart))
                {
                    const soModuleEnumeration* m = acc->m_enumerationStart;
                    if (inRam(m->m_statusModule))
                    {
                        int sk = m->m_statusModule->getStatusKind();
                        if (sk >= 0 && sk <= 127)
                        {
                            in.itemStatus = static_cast<s8>(sk);
                        }
                    }
                    if (net->geomValid && inRam(m->m_postureModule))
                    {
                        Vec3f p = m->m_postureModule->getPos();
                        const int pn = net->geom.platformCount < kMaxStagePlatforms ? net->geom.platformCount
                                                                                    : kMaxStagePlatforms;
                        for (int pi = 0; pi < pn; pi++)
                        {
                            const StagePlatform& sp = net->geom.platforms[pi];
                            float dy = p.m_y - sp.y;
                            if (sp.valid && p.m_x >= sp.leftX - 4.0f && p.m_x <= sp.rightX + 4.0f
                                && dy >= -12.0f && dy <= 12.0f)
                            {
                                in.itemOnPlatform = 1;
                                break;
                            }
                        }
                    }
                }
            }
        }
        net->lastItemStatus = in.itemStatus;

        u8 oppCount = 0;
        for (int i = 0; i < game::kMaxTracked && oppCount < kItemMaxOpponents; i++)
        {
            const ExtraSlotSnap& os = snap->slots[i];
            if (i == p1Idx || !os.valid || os.tracked == NULL)
            {
                continue;
            }
            ItemOpponentInput& dst = in.opponents[oppCount++];
            dst.slot = static_cast<s8>(i);
            dst.status = os.tracked->cur.status;
            dst.hitstun = os.tracked->cur.hitstun;
            dst.airborne = os.tracked->cur.airborne;
            dst.actionable = os.tracked->cur.actionable;
            dst.outOfPlay = os.outOfPlay;
            dst.hitReceived = os.tracked->cur.hitReceived;
            dst.shieldReceived = os.tracked->cur.shieldReceived;
            dst.hitByItem = (itemHitTaskId >= 0 && static_cast<u32>(itemHitTaskId) == os.tracked->taskId) ? 1 : 0;
        }
        in.opponentCount = oppCount;

        ItemSpawnAction action;
        itemTrainingCoreStep(net->core, in, action);

        if (action.removeTrackedItem)
        {
            removeItemInstanceClean(*net, action.removeInstanceId);
            itemTrainingCoreNotifyRemoved(net->core);
        }
        if (action.requestSpawn && action.spawnKind >= 0 && inRam(p1Fighter))
        {
            u8 failKind = 0u;
            BaseItem* created = spawnAndGiveToFighter(*net, p1Fighter, p1EntryId, action.spawnKind, p1X, p1Y, p1Lr,
                                                      false, &failKind);
            if (inRam(created))
            {
                itemTrainingCoreNotifySpawned(net->core, created->m_instanceId, action.spawnKind);
                net->spawnedThisFrame = 1;
                p1Holding = 1;
                p1HeldKind = action.spawnKind;
            }
            else if (failKind != 0u)
            {
                itemTrainingCoreNotifySpawnFailed(net->core, failKind == 2u);
            }
        }

#if TM_TEST_TELEMETRY
        syncDebugBlock(*net, snap->frame, p1Holding, p1HeldKind);
#endif
    }

} // namespace extra
} // namespace tm
