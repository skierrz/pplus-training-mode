#include "extra/fighter_kits.h"

#include <string.h>

#include <so/so_module_accesser.h>
#include <so/work/so_work_manage_module_impl.h>
#ifdef __MWERKS__
#include <ft/fighter.h>
#include <ft/ft_entry.h>
#include <it/it_archive.h>
#include <it/it_manager.h>
#include <it/item.h>
#include <mt/mt_vector.h>
#include <so/ground/so_ground_module_impl.h>
#include <so/item/so_item_manage_module_impl.h>
#include <so/motion/so_motion_module_impl.h>
#include <so/posture/so_posture_module_impl.h>
#include <so/stageobject.h>
#endif

#include "extra/fighter_kits_core.h"
#include "extra/net_alloc.h"
#include "extra/olimar_lab.h"
#include "extra/olimar_pikmin_logic.h"
#include "extra/stage_geom.h"
#include "extra/start_item_core.h"
#include "main/cpu/view.h"
#include "main/game/fighters.h"
#include "main/game/tracker.h"
#include "main/settings.h"
#include "shared/game/code_probe.h"
#include "shared/game/mem.h"
#include "shared/log.h"
#include "shared/pplus_addrs.h"

namespace tm {
namespace extra {
    namespace {
        enum {
            kTurnipFaceVar = 0x10000000,
            kTurnipPowerVar = 0x10000001,
            kTurnipAnimFace = 7
        };

        struct SlotKitRuntime {
            const Fighter* fighter;
            s16 ftKind;
            u8 initialized;
            u8 prevOutOfPlay;
            u8 pendingReset;
            u8 pendingSwap;
            u8 soloDespawnedByUs;
            u8 holdSpotValid;
            u8 pendingPartnerWarp;
            u8 pad[3];
            float holdSpotX;
            float holdSpotY;
            FighterKitState kit;
            StartItemState item;
        };

        struct FighterKitsNet {
            SlotKitRuntime slots[game::kMaxFighters];
            u8 lastLuigiMisfire;
            u8 lastGnwHammer;
            u8 lastIcNanaOffset;
            u8 lastOlimarShuffle;
            u8 lastStartItem;
            u8 lastTurnipChoice;
            u8 cfgPrimed;
            u8 pad;
        };

        FighterKitsNet s_netBuf;
        FighterKitsNet* s_net = NULL;

        void resetSlot(SlotKitRuntime& s)
        {
            s.fighter = NULL;
            s.ftKind = -1;
            s.initialized = 0;
            s.prevOutOfPlay = 1;
            s.pendingReset = 0;
            s.pendingSwap = 0;
            s.soloDespawnedByUs = 0;
            s.holdSpotValid = 0;
            s.pendingPartnerWarp = 0;
            s.holdSpotX = 0.0f;
            s.holdSpotY = 0.0f;
            fighterKitStateReset(s.kit);
            startItemCoreReset(s.item);
        }

        void buildKitConfig(const main::Settings& s, FighterKitsConfig& out)
        {
            const main::FighterKitsSettings& k = s.fighterKits;
            memset(&out, 0, sizeof(out));
            out.bowserFireball = k.bowserFireball;
            out.warioManWaft = k.warioManWaft;
            out.zssFlipJump = k.zssFlipJump;
            out.ikeQdCharge = k.ikeQdCharge;
            out.knucklesGlide = k.knucklesGlide;
            out.mkGlide = k.mkGlide;
            out.pitGlide = k.pitGlide;
            out.charizardGlide = k.charizardGlide;
            out.olimarRandomizeOnReset = k.olimarShuffleOnReset;
            out.olimarPullPoolMask = olimarEffectivePullMask(s.fighterMechanics);
            out.olimarGlobalMaturity = s.fighterMechanics.olimarMaturity;
            out.olimarColorMaturity = static_cast<u16>(s.fighterMechanics.olimarColorMatAndMode & 0x03FFu);
            out.icNanaState = k.icNanaState;
            out.icNanaOffset = k.icNanaOffset;
            out.icNanaAi = k.icNanaAi;
            out.luigiMisfire = s.characterRng.luigiMisfire;
            out.luigiMisfirePower = k.luigiMisfirePower;
            out.luigiCycloneCharge = k.luigiCyclone;
            out.gnwJudge = s.characterRng.gnwHammer;
            out.gnwBucketPower = k.gnwBucketPower;
            out.snakeCypher = s.fighterMechanics.snakeCypher;
        }

        void syncConfigChanges(FighterKitsNet& net, const main::Settings& s)
        {
            const u8 lm = s.characterRng.luigiMisfire;
            const u8 gh = s.characterRng.gnwHammer;
            const u8 no = s.fighterKits.icNanaOffset;
            const u8 os = s.fighterKits.olimarShuffleOnReset;
            const u8 si = s.fighterKits.startHoldingItem;
            const u8 tc = s.characterRng.peachTurnip;
            if (net.cfgPrimed != 0)
            {
                const bool trigLuigi = (lm != net.lastLuigiMisfire && lm == main::kMisfireRandom4To7);
                const bool trigGnw = (gh != net.lastGnwHammer && gh >= main::kHammerRandomOdd);
                const bool trigIc = (no != net.lastIcNanaOffset && no != main::kIcOffsetDefault);
                const bool trigOli = (os != net.lastOlimarShuffle && os != 0u);
                const bool trigItem = (si != net.lastStartItem && si != 0u);
                const bool trigTurnip = (tc != net.lastTurnipChoice && si != 0u);
                if (trigLuigi || trigGnw || trigIc || trigOli || trigItem || trigTurnip)
                {
                    for (int i = 0; i < game::kMaxFighters; i++)
                    {
                        const int fk = static_cast<int>(net.slots[i].ftKind);
                        if ((trigLuigi && fk == kKitFtLuigi) || (trigGnw && fk == kKitFtGameWatch)
                            || (trigIc && fk == kKitFtPopo) || (trigOli && fk == kKitFtOlimar)
                            || (trigItem && startItemFighterSupported(fk))
                            || (trigTurnip && fk == kStartItemFtPeach))
                        {
                            net.slots[i].pendingReset = 1;
                        }
                    }
                }
            }
            net.lastLuigiMisfire = lm;
            net.lastGnwHammer = gh;
            net.lastIcNanaOffset = no;
            net.lastOlimarShuffle = os;
            net.lastStartItem = si;
            net.lastTurnipChoice = tc;
            net.cfgPrimed = 1;
        }

#ifdef __MWERKS__
#pragma dont_inline on
        void readIcStageBounds(float& leftX, float& rightX, float& floorY)
        {
            StageGeometry geom;
            memset(&geom, 0, sizeof(geom));
            if (queryStageGeometry(geom, false, false) && geom.floor.valid)
            {
                leftX = geom.floor.leftX;
                rightX = geom.floor.rightX;
                floorY = geom.floor.centerY;
            }
        }
#pragma dont_inline reset
#endif

#ifdef __MWERKS__
#pragma dont_inline on
#endif
        void applyWorkWrite(soWorkManageModule* work, const VarWrite& w)
        {
            if (!game::isRam(work))
            {
                return;
            }
            if (w.kind == kVarLaBasic || w.kind == kVarRaBasic)
            {
                if (work->getInt(w.id) != w.intVal)
                {
                    work->setInt(w.intVal, w.id);
                }
            }
            else if (w.kind == kVarLaFloat || w.kind == kVarRaFloat)
            {
                if (work->getFloat(w.id) != w.floatVal)
                {
                    work->setFloat(w.floatVal, w.id);
                }
            }
            else if (w.kind == kVarLaBit || w.kind == kVarRaBit)
            {
                if (w.boolVal != 0)
                {
                    work->onFlag(w.id);
                }
                else
                {
                    work->offFlag(w.id);
                }
            }
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

        Fighter* resolveIcPartner(const game::FighterRef& ref)
        {
            if (ref.partner != NULL && ref.partner != ref.fighter && game::fighterModules(ref.partner) != NULL)
            {
                return ref.partner;
            }
#ifdef __MWERKS__
            ftEntry* entry = extraEntry(ref.entryId);
            if (game::isRam(entry) && entry->m_entryId == ref.entryId
                && static_cast<int>(entry->m_instances[1].m_kind) == kKitFtNana)
            {
                Fighter* sub = entry->m_instances[1].m_fighter;
                if (game::isRam(sub) && sub != ref.fighter && game::fighterModules(sub) != NULL)
                {
                    return sub;
                }
            }
#endif
            return NULL;
        }

#ifdef __MWERKS__
#pragma dont_inline on
        void callFighterStandby(Fighter* f, bool enterStandby)
        {
            if (!game::isRam(f))
            {
                return;
            }
            u32 addr = game::code_probe::relSectionAddr(addrs::rel::kModSoraMelee, 1u, addrs::rel::kSoraMeleeText,
                                                        addrs::rel::kFighterStandby);
            if (!game::isRam(reinterpret_cast<const void*>(addr)))
            {
                return;
            }
            typedef void (*StandbyFn)(Fighter*, bool);
            StandbyFn fn = reinterpret_cast<StandbyFn>(addr);
            fn(f, enterStandby);
        }

        void applyIcPartnerActions(SlotKitRuntime& slot, const game::FighterRef& ref, Fighter* nana,
                                   const FighterKitPlan& plan, u8 nanaStateCfg, s16 partnerStatus, float popoX,
                                   float popoY, float popoLr, float stageLeftX, float stageRightX)
        {
            if (!game::isRam(nana))
            {
                return;
            }
            game::FighterRef partnerRef = ref;
            partnerRef.partner = nana;
            if (plan.despawnPartner != 0)
            {
                slot.soloDespawnedByUs = 1;
                slot.holdSpotValid = 0;
                slot.pendingPartnerWarp = 0;
                callFighterStandby(nana, true);
                return;
            }
            bool wantRevive = (plan.revivePartner != 0);
            if (nanaStateCfg != main::kIcNanaSoloPopo && slot.soloDespawnedByUs != 0
                && partnerStatus == game::kStatusStandby)
            {
                wantRevive = true;
                slot.soloDespawnedByUs = 0;
            }
            else if (nanaStateCfg != main::kIcNanaSoloPopo && partnerStatus >= 0
                     && partnerStatus != game::kStatusStandby && partnerStatus != game::kStatusDead)
            {
                slot.soloDespawnedByUs = 0;
            }
            if (wantRevive)
            {
                // Wait for Brawl's onDeadEnd to transition a KO'd Nana from Dead (0xBD)
                // into Standby (0x10B) so KO cleanup finishes cleanly before reviving.
                if (partnerStatus == game::kStatusDead)
                {
                    if (plan.warpPartner != 0)
                    {
                        slot.pendingPartnerWarp = 1;
                    }
                    return;
                }
                if (!nana->isActive())
                {
                    nana->activate();
                }
                const float lo = stageLeftX + 6.0f;
                const float hi = stageRightX - 6.0f;
                const float fallbackX = (lo <= hi) ? math::clampf(popoX - popoLr * 8.0f, lo, hi)
                                                   : (0.5f * (stageLeftX + stageRightX));
                float rx = plan.warpPartner != 0 ? plan.partnerX : fallbackX;
                float ry = plan.warpPartner != 0 ? plan.partnerY : popoY;
                Vec3f pos(rx, ry, 0.0f);
                nana->start(&pos, popoLr, 0.0f, 1, false);
                warpPartnerStanding(partnerRef, rx, ry, popoLr);
                slot.holdSpotX = rx;
                slot.holdSpotY = ry;
                slot.holdSpotValid = (plan.freezePartnerAi != 0) ? 1 : 0;
                slot.pendingPartnerWarp = 0;
                return;
            }
            if (plan.warpPartner != 0)
            {
                warpPartnerStanding(partnerRef, plan.partnerX, plan.partnerY, popoLr);
                slot.holdSpotX = plan.partnerX;
                slot.holdSpotY = plan.partnerY;
                slot.holdSpotValid = (plan.freezePartnerAi != 0) ? 1 : 0;
                slot.pendingPartnerWarp = 0;
                return;
            }
            if (plan.freezePartnerAi != 0 && partnerStatus == game::kStatusWait)
            {
                const soModuleEnumeration* pm = game::fighterModules(nana);
                if (pm != NULL && game::isRam(pm->m_postureModule))
                {
                    Vec3f cur = pm->m_postureModule->getPos();
                    bool onMovingGround = false;
                    if (game::isRam(pm->m_groundModule))
                    {
                        Vec2f gspd = pm->m_groundModule->getDownMovementSpeed(0u);
                        const float ax = gspd.m_x < 0.0f ? -gspd.m_x : gspd.m_x;
                        const float ay = gspd.m_y < 0.0f ? -gspd.m_y : gspd.m_y;
                        onMovingGround = (ax > 0.001f || ay > 0.001f);
                    }
                    if (slot.holdSpotValid == 0 || onMovingGround)
                    {
                        slot.holdSpotX = cur.m_x;
                        slot.holdSpotY = cur.m_y;
                        slot.holdSpotValid = 1;
                    }
                    else
                    {
                        // Brawl's ftPopo Wait-state magnet pulls Nana horizontally toward Popo
                        // whenever |popoX - nanaX| < ~24u even with zero controller input.
                        // Cancel only that close-range Wait pull while preserving moving platforms
                        // and pushbox shoves away from Popo.
                        const float dxAnchor = cur.m_x - slot.holdSpotX;
                        const float dyAnchor = cur.m_y - slot.holdSpotY;
                        const float distPopo = popoX - slot.holdSpotX;
                        const float absDistPopo = distPopo < 0.0f ? -distPopo : distPopo;
                        const float absDx = dxAnchor < 0.0f ? -dxAnchor : dxAnchor;
                        const float absDy = dyAnchor < 0.0f ? -dyAnchor : dyAnchor;
                        if (absDistPopo < 26.0f && absDy < 0.25f && absDx > 0.01f && absDx < 2.0f
                            && (dxAnchor * distPopo) > 0.0f)
                        {
                            cur.m_x = slot.holdSpotX;
                            pm->m_postureModule->setPos(&cur);
                        }
                        else if (absDx > 0.01f || absDy >= 0.25f)
                        {
                            slot.holdSpotX = cur.m_x;
                            slot.holdSpotY = cur.m_y;
                        }
                    }
                }
            }
            else
            {
                slot.holdSpotValid = 0;
            }
        }

        soArrayFixed<itArchive*>& kitArchiveList(itManager* mgr)
        {
            return mgr->m_itArchiveArrayList;
        }

        void markTempArchiveGc(s16 kind)
        {
            itManager* mgr = itManager::getInstance();
            if (kind == kStartItemKindNone || !game::isRam(mgr))
            {
                return;
            }
            soArrayFixed<itArchive*>& list = kitArchiveList(mgr);
            for (s32 i = 0, n = list.size(); i < n; i++)
            {
                itArchive* arc = list.at(i);
                if (game::isRam(arc) && arc->m_type == itArchive::Temp
                    && static_cast<s16>(arc->m_itKind) == kind && arc->m_itVariation == 0u)
                {
                    arc->m_4 = 1;
                }
            }
        }

        void releaseAllTrackedTempArchives(FighterKitsNet& net)
        {
            for (int i = 0; i < game::kMaxFighters; i++)
            {
                StartItemState& st = net.slots[i].item;
                if (st.trackedTempValid != 0 && st.trackedTempKind != kStartItemKindNone)
                {
                    markTempArchiveGc(st.trackedTempKind);
                    startItemCoreNotifyTempReleased(st);
                }
            }
        }

        void syncTurnipFaceOnItem(BaseItem* item, s8 face, s8 power)
        {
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

        void executeStartItemAction(SlotKitRuntime& slot, const game::FighterRef& ref, const StartItemConfig& cfg,
                                    const StartItemAction& act, const soModuleEnumeration* m, float x, float y,
                                    float lr)
        {
            if (act.releaseTempArchive != 0)
            {
                markTempArchiveGc(act.releaseTempKind);
                startItemCoreNotifyTempReleased(slot.item);
            }
            if (act.requestSpawn == 0 || act.spawnKind == kStartItemKindNone)
            {
                return;
            }
            itManager* mgr = itManager::getInstance();
            soItemManageModule* im = game::isRam(m->m_itemManageModule) ? m->m_itemManageModule : NULL;
            bool usedTemp = false;
            if (!game::isRam(mgr) || im == NULL || im->isHaveItem(0u))
            {
                startItemCoreNotifySpawnFailed(slot.item, cfg, act.spawnKind, false);
                return;
            }
            // Project+ ItemEx.asm loads fighter-owned items (notably Link Bomb 0x55,
            // where 0x55 var 0 is repurposed as Double Cherry) under internal itArchive
            // kind 0x4B with variation = (ftSlotId << 20) | 0x10000 | ... | baseKind.
            itKind spawnKind = static_cast<itKind>(act.spawnKind);
            u32 spawnVar = 0u;
            bool foundFighterArc = false;
            ftEntry* entry = extraEntry(ref.entryId);
            const u32 slotId = (game::isRam(entry) && entry->m_entryId == ref.entryId && entry->m_slotIndex >= 0)
                                   ? static_cast<u32>(entry->m_slotIndex)
                                   : 0xFFFFFFFFu;
            soArrayFixed<itArchive*>& list = kitArchiveList(mgr);
            if (slotId != 0xFFFFFFFFu)
            {
                for (s32 i = 0, n = list.size(); i < n; i++)
                {
                    itArchive* arc = list.at(i);
                    if (game::isRam(arc) && static_cast<u32>(arc->m_itKind) == 0x4Bu && arc->m_itVariation > 0xFFFFu
                        && (arc->m_itVariation >> 20) == slotId
                        && (arc->m_itVariation & 0xFFu) == static_cast<u32>(act.spawnKind))
                    {
                        spawnKind = static_cast<itKind>(0x4B);
                        spawnVar = arc->m_itVariation;
                        foundFighterArc = true;
                        break;
                    }
                }
            }
            if (act.spawnKind == kStartItemKindLinkBomb && !foundFighterArc)
            {
                startItemCoreNotifySpawnFailed(slot.item, cfg, act.spawnKind, false);
                return;
            }
            if (foundFighterArc)
            {
                if (!mgr->isCompItemKindArchive(spawnKind, spawnVar, false))
                {
                    startItemCoreNotifySpawnFailed(slot.item, cfg, act.spawnKind, false);
                    return;
                }
            }
            else if (!mgr->isCompItemKindArchive(spawnKind, spawnVar, false))
            {
                itArchive* arc = mgr->preloadItemKindArchive(spawnKind, spawnVar, itArchive::Temp, false);
                if (game::isRam(arc) && arc->m_type == itArchive::Temp)
                {
                    usedTemp = true;
                }
                if (!mgr->isCompItemKindArchive(spawnKind, spawnVar, false))
                {
                    startItemCoreNotifySpawnFailed(slot.item, cfg, act.spawnKind, usedTemp);
                    return;
                }
            }
            Vec3f pos(x, y, 0.0f);
            BaseItem* item = mgr->createItem(&pos, lr, spawnKind, spawnVar);
            if (!game::isRam(item))
            {
                startItemCoreNotifySpawnFailed(slot.item, cfg, act.spawnKind, usedTemp);
                return;
            }
            if (!im->haveItem(item, 0u, false, false))
            {
                mgr->removeItem(item);
                startItemCoreNotifySpawnFailed(slot.item, cfg, act.spawnKind, usedTemp);
                return;
            }
            if (act.applyTurnipFace != 0 && act.turnipFace >= 0)
            {
                syncTurnipFaceOnItem(item, act.turnipFace, act.turnipPower);
            }
            startItemCoreNotifySpawnOk(slot.item, act.spawnKind, usedTemp);
        }
#pragma dont_inline reset
#endif
    }

    void fighterKitsAttach()
    {
        memset(&s_netBuf, 0, sizeof(s_netBuf));
        s_net = &s_netBuf;
        for (int i = 0; i < game::kMaxFighters; i++)
        {
            resetSlot(s_net->slots[i]);
        }
    }

    void fighterKitsPrepareSwap()
    {
        if (s_net == NULL)
        {
            return;
        }
#ifdef __MWERKS__
        releaseAllTrackedTempArchives(*s_net);
#endif
        for (int i = 0; i < game::kMaxFighters; i++)
        {
            s_net->slots[i].pendingSwap = 1;
            s_net->slots[i].pendingReset = 1;
        }
    }

    void fighterKitsOnSavestateLoad()
    {
        if (s_net == NULL)
        {
            return;
        }
        for (int i = 0; i < game::kMaxFighters; i++)
        {
            s_net->slots[i].pendingReset = 1;
            s_net->slots[i].holdSpotValid = 0;
            s_net->slots[i].pendingPartnerWarp = 0;
        }
    }

    void fighterKitsNotifyReset(int playerNo)
    {
        if (s_net != NULL && playerNo >= 0 && playerNo < game::kMaxFighters)
        {
            s_net->slots[playerNo].pendingReset = 1;
        }
    }

    void fighterKitsNotifyAllReset()
    {
        if (s_net == NULL)
        {
            return;
        }
        for (int i = 0; i < game::kMaxFighters; i++)
        {
            s_net->slots[i].pendingReset = 1;
            s_net->slots[i].holdSpotValid = 0;
            s_net->slots[i].pendingPartnerWarp = 0;
        }
    }

    void fighterKitsDetach()
    {
        if (s_net == NULL)
        {
            return;
        }
#ifdef __MWERKS__
        releaseAllTrackedTempArchives(*s_net);
#endif
        for (int i = 0; i < game::kMaxFighters; i++)
        {
            resetSlot(s_net->slots[i]);
        }
        s_net = NULL;
    }

    void fighterKitsApplyFighter(const game::FighterRef& ref, const soModuleEnumeration* m, int ftKind, int status)
    {
        FighterKitsNet* const net = s_net;
        if (net == NULL || m == NULL || ref.playerNo < 0 || ref.playerNo >= game::kMaxFighters)
        {
            return;
        }
        const main::Settings& settings = main::settings();
        syncConfigChanges(*net, settings);

        SlotKitRuntime& slot = net->slots[ref.playerNo];
        const bool outOfPlay = game::outOfPlay(status, true);
        bool swapEdge = slot.pendingSwap != 0;
        if (slot.initialized == 0 || slot.fighter != ref.fighter || slot.ftKind != static_cast<s16>(ftKind))
        {
            if (slot.initialized != 0)
            {
                swapEdge = true;
            }
            slot.fighter = ref.fighter;
            slot.ftKind = static_cast<s16>(ftKind);
            slot.initialized = 1;
            slot.pendingReset = 1;
        }
        const bool respawnEdge = (slot.prevOutOfPlay != 0) && !outOfPlay;
        const bool resetEdge = !outOfPlay && (slot.pendingReset != 0 || respawnEdge || swapEdge);
        if (!outOfPlay)
        {
            slot.pendingReset = 0;
            slot.pendingSwap = 0;
        }
        slot.prevOutOfPlay = outOfPlay ? 1 : 0;

        const bool wantKit = fighterHasKitSupport(ftKind);
        const bool wantItem = startItemFighterSupported(ftKind) || slot.item.trackedTempValid != 0;
        if (!wantKit && !wantItem)
        {
            return;
        }

        game::FighterState fs;
        memset(&fs, 0, sizeof(fs));
        const bool haveFs = game::readState(ref, fs);
        const float fx = haveFs ? fs.x : 0.0f;
        const float fy = haveFs ? fs.y : 0.0f;
#ifdef __MWERKS__
        const float flr = fighterFacing(m) < 0.0f ? -1.0f : 1.0f;
        const bool airborne = isFighterAir(m);
        const s16 subaction = game::isRam(m->m_motionModule)
                                  ? static_cast<s16>(m->m_motionModule->getKind())
                                  : static_cast<s16>(-1);
#else
        const float flr = 1.0f;
        const bool airborne = false;
        const s16 subaction = -1;
#endif

        if (wantKit)
        {
            FighterKitsConfig kcfg;
            buildKitConfig(settings, kcfg);
            FighterKitFrameIn in;
            memset(&in, 0, sizeof(in));
            in.ftKind = static_cast<s16>(ftKind);
            in.status = static_cast<s16>(status);
            in.subaction = subaction;
            in.airborne = airborne ? 1 : 0;
            in.outOfPlay = outOfPlay ? 1 : 0;
            in.resetEdge = resetEdge ? 1 : 0;
            in.hurtOrGrabbed = (haveFs && fs.hitstun > 0) ? 1 : 0;
            in.popoX = fx;
            in.popoY = fy;
            in.popoLr = flr;
            in.stageLeftX = -68.0f;
            in.stageRightX = 68.0f;
            in.floorY = fy;
            in.partnerStatus = -1;
            in.partnerOutOfPlay = 1;
            Fighter* icPartner = (ftKind == kKitFtPopo) ? resolveIcPartner(ref) : NULL;
            if (ftKind == kKitFtPopo)
            {
#ifdef __MWERKS__
                readIcStageBounds(in.stageLeftX, in.stageRightX, in.floorY);
#endif
                if (icPartner != NULL)
                {
                    const soModuleEnumeration* pm = game::fighterModules(icPartner);
                    if (pm != NULL)
                    {
                        int pst = game::fighterStatus(pm);
                        in.partnerStatus = static_cast<s16>(pst);
                        in.partnerOutOfPlay = game::outOfPlay(pst, true) ? 1 : 0;
                        in.partnerHurtOrGrabbed = icStatusYieldsHoldSpot(static_cast<s16>(pst)) ? 1 : 0;
                    }
                }
            }
            u32 seed = static_cast<u32>(game::trackerFrame()) * 0x9E3779B9u
                       ^ (static_cast<u32>(ref.playerNo + 1) * 0x85EBCA6Bu);
#ifdef __MWERKS__
            const u32* rngPtr = reinterpret_cast<const u32*>(addrs::dol::kRngSeed);
            if (game::isRam(rngPtr))
            {
                seed ^= *rngPtr;
            }
#endif
            in.rngSeed = seed;

            if (ftKind == kKitFtPopo && slot.pendingPartnerWarp != 0 && in.partnerStatus != game::kStatusDead)
            {
                in.resetEdge = 1;
            }
            FighterKitPlan plan;
            fighterKitPlanStep(kcfg, in, slot.kit, plan);

            const soModuleEnumeration* pm = icPartner != NULL ? game::fighterModules(icPartner) : NULL;
            for (u8 i = 0; i < plan.writeCount; i++)
            {
                const VarWrite& w = plan.writes[i];
                soWorkManageModule* targetWork =
                    (w.target == kVarTargetPartner)
                        ? (pm != NULL ? pm->m_workManageModule : NULL)
                        : m->m_workManageModule;
                applyWorkWrite(targetWork, w);
            }
#ifdef __MWERKS__
            if (ftKind == kKitFtPopo)
            {
                applyIcPartnerActions(slot, ref, icPartner, plan, settings.fighterKits.icNanaState, in.partnerStatus,
                                      fx, in.floorY, flr, in.stageLeftX, in.stageRightX);
            }
            if (plan.triggerOlimarShuffle != 0)
            {
                olimarLabRequestShuffledLineup(ref.playerNo, plan.olimarLineup, plan.olimarMaturity);
            }
#endif
        }

        if (wantItem)
        {
            StartItemConfig icfg;
            icfg.enabled = settings.fighterKits.startHoldingItem;
            icfg.peachTurnipChoice = settings.characterRng.peachTurnip;
            icfg.maxRetries = kStartItemDefaultMaxRetries;
            icfg.retryCooldownFrames = kStartItemDefaultCooldownFrames;

            StartItemFrameIn iin;
            memset(&iin, 0, sizeof(iin));
            iin.ftKind = static_cast<s16>(ftKind);
            iin.status = static_cast<s16>(status);
            iin.hitstun = haveFs ? static_cast<s16>(fs.hitstun) : 0;
            iin.outOfPlay = outOfPlay ? 1 : 0;
            iin.hurtOrGrabbed = (haveFs && fs.hitstun > 0) ? 1 : 0;
            iin.resetEdge = resetEdge ? 1 : 0;
            iin.respawnEdge = respawnEdge ? 1 : 0;
            iin.swapEdge = swapEdge ? 1 : 0;
#ifdef __MWERKS__
            if (game::isRam(m->m_itemManageModule) && m->m_itemManageModule->isHaveItem(0u))
            {
                iin.holdingItem = 1;
            }
#endif
            StartItemAction iact;
            startItemCoreStep(slot.item, icfg, iin, iact);
#ifdef __MWERKS__
            executeStartItemAction(slot, ref, icfg, iact, m, fx, fy, flr);
#else
            (void)iact;
#endif
        }
    }

    u32 fighterKitsInputOp(u32 op, int entryId)
    {
        const main::Settings& st = main::settings();
        if (op == 0u)
        {
            if (st.fighterKits.ikeQdCharge != main::kIkeQdHoldableFull
                || cpu::fighterKind(entryId) != kKitFtIke)
            {
                return 0u;
            }
            Fighter* ike = cpu::fighterOf(entryId, false);
            cpu::View iv;
            if (ike == NULL || !cpu::readView(ike, iv)
                || (iv.status != game::kStatusSpecialS && iv.status != kKitStatusIkeQdHold))
            {
                return 0u;
            }
            const soModuleEnumeration* im = game::fighterModules(ike);
            if (im != NULL && game::isRam(im->m_workManageModule))
            {
                im->m_workManageModule->setInt(150, kKitVarIkeQdCharge);
                im->m_workManageModule->setInt(40, kKitVarIkeQdStep);
                im->m_workManageModule->onFlag(kKitVarIkeQdFullFlag);
            }
            return 0u;
        }
        if (op == 1u)
        {
            if (st.fighterKits.icNanaAi != main::kIcAiHoldSpot)
            {
                return 0u;
            }
            Fighter* nana = cpu::fighterOf(entryId, true);
            cpu::View v;
            if (nana == NULL || !cpu::readView(nana, v) || v.hitstun > 0
                || icStatusYieldsHoldSpot(static_cast<s16>(v.status)))
            {
                return 0u;
            }
            Fighter* popo = cpu::fighterOf(entryId, false);
            cpu::View pv;
            if (popo != NULL && cpu::readView(popo, pv)
                && icStatusIsCoopSpecial(static_cast<s16>(pv.status)))
            {
                return 0u;
            }
            const soModuleEnumeration* nm = game::fighterModules(nana);
            if (nm != NULL && game::isRam(nm->m_workManageModule))
            {
                nm->m_workManageModule->offFlag(kKitVarIcNanaLinkBit);
            }
            return 1u;
        }
        return 0u;
    }
}
}
