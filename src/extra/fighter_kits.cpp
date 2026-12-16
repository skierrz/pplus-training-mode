#include "extra/fighter_kits.h"

#include <string.h>

#include <so/so_module_accesser.h>
#include <so/work/so_work_manage_module_impl.h>
#ifdef __MWERKS__
#include <ft/fighter.h>
#include <ft/ft_entry.h>
#include <ft/ft_manager.h>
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
#include "extra/fighter_swap.h"
#include "extra/item_spawn.h"
#include "extra/net_alloc.h"
#include "extra/olimar_lab.h"
#include "extra/olimar_pikmin_logic.h"
#include "extra/stage_geom.h"
#include "extra/start_item_core.h"
#include "main/cpu/view.h"
#include "main/extra.h"
#include "main/game/fighters.h"
#include "main/game/match.h"
#include "main/game/tracker.h"
#include "main/lab.h"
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
            KirbyCopyState kirby;
        };

        struct FighterKitsNet {
            SlotKitRuntime slots[game::kMaxFighters];
            u8 lastLuigiMisfire;
            u8 lastGnwHammer;
            u8 lastIcNanaOffset;
            u8 lastOlimarShuffle;
            u8 lastStartItem;
            u8 lastTurnipChoice;
            u8 lastLabItemChoice;
            u8 cfgPrimed;
            u8 kirbyProbeWarned;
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
            kirbyCopyStateReset(s.kirby);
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
            const u8 li = s.stageOptions.labItemChoice;
            if (net.cfgPrimed != 0)
            {
                const bool trigLuigi = (lm != net.lastLuigiMisfire && lm == main::kMisfireRandom4To7);
                const bool trigGnw = (gh != net.lastGnwHammer && gh >= main::kHammerRandomOdd);
                const bool trigIc = (no != net.lastIcNanaOffset && no != main::kIcOffsetDefault);
                const bool trigOli = (os != net.lastOlimarShuffle && os != 0u);
                const bool trigItem = (si != net.lastStartItem && si != 0u) || (li != net.lastLabItemChoice && si != 0u);
                const bool trigTurnip = (tc != net.lastTurnipChoice && si != 0u);
                if (trigLuigi || trigGnw || trigIc || trigOli || trigItem || trigTurnip)
                {
                    for (int i = 0; i < game::kMaxFighters; i++)
                    {
                        const int fk = static_cast<int>(net.slots[i].ftKind);
                        if ((trigLuigi && fk == kKitFtLuigi) || (trigGnw && fk == kKitFtGameWatch)
                            || (trigIc && fk == kKitFtPopo) || (trigOli && fk == kKitFtOlimar)
                            || trigItem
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
            net.lastLabItemChoice = li;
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
            u32 dummyMarked = 0u;
            s16 tmpKind = slot.item.trackedTempKind;
            u8 tmpValid = slot.item.trackedTempValid;
            ItemSpawnResult res;
            bool ok = spawnItemForFighter(ref.fighter, ref.entryId, act.spawnKind, x, y, lr,
                                          false, 0.0f, 0.0f, true, false, cfg.peachTurnipChoice,
                                          tmpKind, tmpValid, dummyMarked, res);
            bool usedTemp = (tmpValid != 0u && tmpKind == act.spawnKind);
            if (!ok)
            {
                startItemCoreNotifySpawnFailed(slot.item, cfg, act.spawnKind, usedTemp);
                return;
            }
            startItemCoreNotifySpawnOk(slot.item, act.spawnKind, usedTemp);
        }

        struct KirbyCopyFns {
            u32 setupAddr;
            u32 cancelAddr;
            u32 isReadyAddr;
        };

        bool resolveKirbyCopyFns(KirbyCopyFns& out)
        {
            out.setupAddr = 0u;
            out.cancelAddr = 0u;
            out.isReadyAddr = 0u;
            u32 base = game::code_probe::moduleTextBase(addrs::rel::kModFtKirby, 0u);
            if (base == 0u)
            {
                return false;
            }
            u32 setup = base + addrs::rel::kFtKirbySetupCopyOff;
            u32 cancel = base + addrs::rel::kFtKirbyCancelCopyOff;
            if ((setup & 3u) != 0u || (cancel & 3u) != 0u
                || !game::isRamSpan(setup, 0x30u) || !game::isRamSpan(cancel, 0x30u))
            {
                return false;
            }
            // Verify P+ 3.2.1b FT_KIRBY.REL prologues before invoking:
            //   setupCopy:  stwu r1,-0x30(r1); mflr r0; ... cmpwi r6, 5 (+0x28)
            //   cancelCopy: stwu r1,-0x30(r1); mflr r0; ... addi r4, r27, 0x48 (+0x2C)
            if (game::code_probe::readWord(setup) != 0x9421FFD0u
                || game::code_probe::readWord(setup + 0x04u) != 0x7C0802A6u
                || game::code_probe::readWord(setup + 0x28u) != 0x2C060005u)
            {
                return false;
            }
            if (game::code_probe::readWord(cancel) != 0x9421FFD0u
                || game::code_probe::readWord(cancel + 0x04u) != 0x7C0802A6u
                || game::code_probe::readWord(cancel + 0x2Cu) != 0x389B0048u)
            {
                return false;
            }
            u32 isReady = game::code_probe::relSectionAddr(addrs::rel::kModSoraMelee, 1u,
                                                           addrs::rel::kSoraMeleeText,
                                                           addrs::rel::kFtManagerIsReadyKirbyCopyResource);
            if (!game::code_probe::inMem1Code(isReady, 0x10u))
            {
                return false;
            }
            out.setupAddr = setup;
            out.cancelAddr = cancel;
            out.isReadyAddr = isReady;
            return true;
        }

        void applyKirbyCopyHat(FighterKitsNet& net, SlotKitRuntime& slot, const game::FighterRef& ref,
                               const soModuleEnumeration* m, int status, bool outOfPlay, bool hurtOrGrabbed)
        {
            const game::MatchState ms = game::matchState();
            if (!ms.running || !ms.training || ms.paused || lab::menuOpen() || fighterSwapBusy())
            {
                return;
            }
            const u8 mode = main::settings().stageOptions.kirbyCopyHat;
            if (mode == main::kKirbyCopyDefault && slot.kirby.pendingCancel == 0
                && (slot.kirby.primed == 0 || slot.kirby.lastMode == main::kKirbyCopyDefault))
            {
                slot.kirby.primed = 1;
                slot.kirby.lastMode = main::kKirbyCopyDefault;
                return;
            }
            soWorkManageModule* work = m->m_workManageModule;
            if (!game::isRam(work) || !game::isRam(ref.fighter))
            {
                return;
            }
            soModuleAccesser* ma = ref.fighter->m_moduleAccesser;
            if (!game::isRam(ma))
            {
                return;
            }

            game::FighterRef refs[game::kMaxFighters];
            int n = game::listFighters(refs, game::kMaxFighters);
            const bool cpuStandby = main::extraCpuInStandby();
            KirbyCopyCandidate cands[game::kMaxFighters];
            int candCount = 0;
            for (int i = 0; i < n; i++)
            {
                if (cpuStandby && refs[i].cpu)
                {
                    continue;
                }
                ftEntry* ent = extraEntry(refs[i].entryId);
                if (!game::isRam(ent) || ent->m_entryId != refs[i].entryId)
                {
                    continue;
                }
                int active = ent->m_activeInstanceIndex;
                if (active < 0 || active >= 4)
                {
                    continue;
                }
                const soModuleEnumeration* om = game::fighterModules(refs[i].fighter);
                int ost = om != NULL ? game::fighterStatus(om) : -1;
                KirbyCopyCandidate& c = cands[candCount++];
                c.playerNo = static_cast<s16>(refs[i].playerNo);
                c.ftKind = static_cast<s16>(ent->m_instances[active].m_kind);
                c.slotNo = static_cast<s16>(ent->m_slotIndex);
                c.cpu = refs[i].cpu ? 1 : 0;
                c.outOfPlay = (ost < 0 || game::outOfPlay(ost, true)) ? 1 : 0;
            }

            s16 wantKind = -1;
            s16 wantSlot = -1;
            kirbyCopyPickOpponent(ref.playerNo, ref.cpu ? 1 : 0, cands, candCount, wantKind, wantSlot);

            KirbyCopyFns fns;
            if (!resolveKirbyCopyFns(fns))
            {
                if (mode != main::kKirbyCopyDefault && net.kirbyProbeWarned == 0)
                {
                    net.kirbyProbeWarned = 1;
                    TM_LOG("fighter kits: FT_KIRBY.REL copy probe failed (disabled)\n");
                }
                return;
            }

            KirbyCopyFrameIn kin;
            memset(&kin, 0, sizeof(kin));
            kin.status = static_cast<s16>(status);
            kin.wantCopyKind = wantKind;
            kin.wantOppSlotNo = wantSlot;
            kin.liveCopyKind = static_cast<s16>(work->getInt(kKirbyVarCopyKind));
            kin.liveOppSlotNo = static_cast<s16>(work->getInt(kKirbyVarCopyOppSlot));
            const u8* fBytes = reinterpret_cast<const u8*>(ref.fighter);
            const s32* abPtr = reinterpret_cast<const s32*>(fBytes + kKirbyAbilityKindOff);
            kin.liveAbilityKind = game::isRam(abPtr) ? static_cast<s16>(*abPtr) : static_cast<s16>(-1);
            kin.mode = mode;
            kin.liveHasCopy = work->isFlag(kKirbyVarHasCopy) ? 1 : 0;
            kin.outOfPlay = outOfPlay ? 1 : 0;
            kin.hurtOrGrabbed = hurtOrGrabbed ? 1 : 0;
            if (mode == main::kKirbyCopyOpponent && kirbyCopyKindAllowed(wantKind) && game::isRam(g_ftManager))
            {
                typedef u8 (*IsReadyFn)(ftManager*, int, int);
                IsReadyFn isReadyFn = reinterpret_cast<IsReadyFn>(fns.isReadyAddr);
                kin.resourceReady = isReadyFn(g_ftManager, ref.entryId, static_cast<int>(wantKind)) != 0u ? 1 : 0;
            }

            KirbyCopyAction act;
            kirbyCopyPlanStep(kin, slot.kirby, act);
            if (act.kind == kKirbyActNone)
            {
                return;
            }

            typedef void (*CancelCopyFn)(Fighter*, soModuleAccesser*, bool);
            typedef void (*SetupCopyFn)(Fighter*, soModuleAccesser*, int, int, bool);
            CancelCopyFn cancelFn = reinterpret_cast<CancelCopyFn>(fns.cancelAddr);
            SetupCopyFn setupFn = reinterpret_cast<SetupCopyFn>(fns.setupAddr);

            // For the 6 full-body swap fighters, FT_KIRBY.REL swaps soMotionModule's
            // AnimObjCacheModule to NullCache during setupCopy and back on cancelCopy.
            // Detach the active motion while its owning cache is still bound so cached
            // animations like Wait1 are relinquished instead of destroyed.
            soMotionModule* mot = m->m_motionModule;
            const bool detachMotion = game::isRam(mot)
                && (kirbyCopyUsesFullBodySwap(kin.liveAbilityKind) || kirbyCopyUsesFullBodySwap(act.copyKind));
            soMotionChangeParam restoreParam;
            restoreParam.m_kind = -1;
            if (detachMotion)
            {
                restoreParam.m_kind = mot->getKind();
                restoreParam.m_frame = mot->getFrame();
                restoreParam.m_rate = mot->getRate();
                restoreParam._12 = 0u;
                restoreParam._13 = mot->isLoopFlag() ? 1u : 0u;
                restoreParam._14 = 1u;
                restoreParam._15 = 0u;
                soMotionChangeParam clearParam;
                clearParam.m_kind = -1;
                clearParam.m_frame = 0.0f;
                clearParam.m_rate = 1.0f;
                clearParam._12 = 0u;
                clearParam._13 = 0u;
                clearParam._14 = 1u;
                clearParam._15 = 0u;
                mot->changeMotionRequest(&clearParam);
            }

            if (act.kind == kKirbyActCancel || act.kind == kKirbyActCancelAndSetup)
            {
                cancelFn(ref.fighter, ma, false);
            }
            if (act.kind == kKirbyActSetup || act.kind == kKirbyActCancelAndSetup)
            {
                setupFn(ref.fighter, ma, static_cast<int>(act.oppSlotNo), static_cast<int>(act.copyKind), false);
            }
            if (detachMotion && restoreParam.m_kind >= 0)
            {
                mot->changeMotionRequest(&restoreParam);
            }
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
            kirbyCopyStateReset(s_net->slots[i].kirby);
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
            kirbyCopyStateReset(slot.kirby);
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
        const bool wantItem = (!ref.cpu && settings.fighterKits.startHoldingItem != 0u)
                              || startItemFighterSupported(ftKind) || slot.item.trackedTempValid != 0;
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
            if (ftKind == kKitFtKirby)
            {
#ifdef __MWERKS__
                applyKirbyCopyHat(*net, slot, ref, m, status, outOfPlay, (haveFs && fs.hitstun > 0));
#endif
            }
            else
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
            s16 ovKind = !ref.cpu ? resolveUniversalItemKind(settings.stageOptions.labItemChoice, ftKind, false)
                                  : static_cast<s16>(kStartItemKindNone);
            startItemCoreStep(slot.item, icfg, iin, iact, ovKind);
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
