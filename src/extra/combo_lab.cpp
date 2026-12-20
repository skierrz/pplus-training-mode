#include "extra/combo_lab.h"
#if !defined(TM_MODULE_EXTRA2) || defined(TM_MODULE_EXTRA_LAB) || defined(TM_MODULE_EXTRA_SCEN)
#include "extra/fighter_kits.h"
#endif

#include <GX/GXTypes.h>
#include <cstdio>
#include <ft/fighter.h>
#include <gf/gf_camera.h>
#include <mt/mt_vector.h>
#include <so/collision/so_collision_attack_module_impl.h>
#include <so/damage/so_damage_module_impl.h>
#include <so/ground/so_ground_module_impl.h>
#include <so/so_module_accesser.h>
#include <string.h>

#include "extra/drill_hud.h"
#include "extra/drill_practice_driver.h"
#include "extra/frame_data.h"
#include "extra/hud_draw.h"
#include "extra/net_alloc.h"
#include "extra/pplus_recovery.h"
#include "extra/scenario_presets.h"
#include "extra/scenario_presets_core.h"
#include "extra/stage_geom.h"
#include "main/cpu/options.h"
#include "main/cpu/view.h"
#include "main/display/display.h"
#include "main/game/body.h"
#include "main/game/fighters.h"
#include "main/game/freeze.h"
#include "main/game/status_ids.h"
#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/savestate/savestate.h"
#include "main/settings.h"
#include "main/storage/notice.h"
#include "main/ui/hud_layout.h"
#include "main/ui/state_colors.h"
#include "main/ui/style.h"
#include "shared/drill_session.h"
#include "shared/game/frame.h"
#include "shared/game/mem.h"
#include "shared/log.h"
#include "shared/telemetry.h"

namespace tm {
namespace extra {
    enum {
#if TM_TEST_TELEMETRY
        kComboDebugMagic = 0x544D4354, // "TMCT"
#endif
        kCliffFirst = 0x73,
        kCliffWait = 0x75,
        kCliffLast = 0x7B
    };

#if TM_TEST_TELEMETRY
    // Per-player snapshot exposed for live RAM verification in Dolphin tests.
    struct ComboDebugSlot {
        u32 resetCount;
        u32 recoveryResets;
        u8 lastCorrectWritten;
        u8 observedCorrect;
        u8 activeMeterMask;
        u8 restorePending;
        float anchorX;
        float anchorY;
        float hitlagRatio;
        float hitstunRatio;
        float shieldStunRatio;
        float diX;
        float diY;
        float iasaRatio;
        float ledgeIntangRatio;
        float intangRatio;
        s16 hitlagFrames;
        s16 hitstunFrames;
        s16 shieldStunFrames;
        s16 iasaFrames;
        s16 ledgeIntangFrames;
        s16 intangFrames;
    };

    struct ComboDebugBlock {
        u32 magic; // kComboDebugMagic
        u32 frame;
        ComboDebugSlot slots[game::kMaxFighters];
    };
#endif

    struct HmnAnchor {
        float x;
        float y;
        float lr;
        bool valid;
        u8 pendingWarp;
    };

    struct ComboNet {
        ComboSlotState slots[game::kMaxFighters];
        ComboMeterValues meters[game::kMaxFighters];
        bool meterValid[game::kMaxFighters];
        HmnAnchor hmnAnchors[game::kMaxFighters];
        OverheadBarFadeState barFade[game::kMaxFighters];
#if TM_TEST_TELEMETRY
        ComboDebugBlock debug;
#endif
    };

    static ComboNet* s_net = NULL;
    static ComboNet s_netBuf;
    static u32 s_rng = 0x51A7F3C9u;

    static bool hasFighterActiveHitbox(const soModuleEnumeration* m)
    {
        if (m == NULL || !game::isRam(m->m_collisionAttackModule))
        {
            return false;
        }
        soCollisionAttackModule* atk = m->m_collisionAttackModule;
        u32 n = atk->getPartSize();
        if (n > 32u)
        {
            n = 32u;
        }
        for (u32 i = 0; i < n; i++)
        {
            if (atk->isAttack(i, false))
            {
                return true;
            }
        }
        return false;
    }

    static bool hasFighterSuperArmor(const soModuleEnumeration* m)
    {
        if (m == NULL || !game::isRam(m->m_damageModule) || m->m_damageModule->isNull())
        {
            return false;
        }
        soDamageModule* dm = m->m_damageModule;
        if (dm->isNoReactionModePerfect())
        {
            return true;
        }
        const soDamageModuleImpl* impl = static_cast<const soDamageModuleImpl*>(dm);
        const u8* nr = reinterpret_cast<const u8*>(&impl->m_noReactionModule);
        if (!game::isRamSpan(reinterpret_cast<u32>(nr), static_cast<u32>(sizeof(soDamageNoReactionModule))))
        {
            return false;
        }
        // Never mistake Lab's own CPU "No Knockback" mode (m_isModeAlways at +0x1C) for move super armor.
        if (nr[0x1C] != 0)
        {
            return false;
        }
        return game::wordAt(nr, 0x00) != 0u || game::wordAt(nr, 0x04) != 0u || game::wordAt(nr, 0x10) != 0u;
    }

    void comboLabSetAnchors(float hmnX, float hmnY, float hmnLr, float cpuX, float cpuY)
    {
        ComboNet* net = s_net;
        if (net == NULL)
        {
            return;
        }
        float lr = hmnLr != 0.0f ? hmnLr : 1.0f;
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        const bool cpuStandby = drillPracticeCpuInStandby();
        for (int i = 0; i < n; i++)
        {
            if (cpuStandby && refs[i].cpu)
            {
                continue;
            }
            int p = refs[i].playerNo;
            if (p < 0 || p >= game::kMaxFighters)
            {
                continue;
            }
            if (refs[i].cpu)
            {
                net->slots[p].anchorX = cpuX;
                net->slots[p].anchorY = cpuY;
                net->slots[p].anchorValid = true;
            }
            else
            {
                net->hmnAnchors[p].x = hmnX;
                net->hmnAnchors[p].y = hmnY;
                net->hmnAnchors[p].lr = lr;
                net->hmnAnchors[p].valid = true;
                net->hmnAnchors[p].pendingWarp = 0u;
            }
        }
    }

    bool placeCpuInFrontOfP1()
    {
        if (drillPracticeCpuInStandby())
        {
            return false;
        }
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        game::FighterRef hmnRef;
        game::FighterRef cpuRef;
        bool haveHmn = false;
        bool haveCpu = false;
        if (!findHmnAndCpu(refs, n, hmnRef, cpuRef, haveHmn, haveCpu))
        {
            return false;
        }
        game::FighterState hmnFs;
        game::FighterState cpuFs;
        if (!game::readState(hmnRef, hmnFs) || game::outOfPlay(hmnFs.status, true)
            || !game::readState(cpuRef, cpuFs)
            || cpuFs.status == game::kStatusDead || cpuFs.status == game::kStatusStandby)
        {
            return false;
        }
        const soModuleEnumeration* hm = game::fighterModules(hmnRef.fighter);
        if (hm == NULL)
        {
            return false;
        }
        const bool hmnAir = isFighterAir(hm);
        const float lr = fighterFacing(hm);
        StageGeometry geom;
        memset(&geom, 0, sizeof(geom));
        queryStageGeometry(geom, false, true);
        float targetX = 0.0f;
        float targetY = 0.0f;
        float cpuLr = -lr;
        float partnerX = 0.0f;
        computePlaceCpuTargets(hmnFs.x, hmnFs.y, lr, hmnAir, geom, targetX, targetY, cpuLr, partnerX);

        const int p = cpuRef.playerNo;
        ComboNet* net = s_net;
#if defined(TM_MODULE_EXTRA2) && !defined(TM_MODULE_EXTRA_DRILLS)
        const bool drillActive = false;
#else
        const bool drillActive = drillHudActiveId() != 0;
#endif
        const bool comboActive = (net != NULL && main::settings().comboTrainer.enabled != 0 && !drillActive);
        if (comboActive)
        {
            if (p >= 0 && p < game::kMaxFighters)
            {
                ComboSlotState& st = net->slots[p];
                u32 prevResets = st.resetCount;
                u32 prevRecResets = st.recoveryResets;
                comboSlotReset(st);
                st.resetCount = prevResets;
                st.recoveryResets = prevRecResets;
                st.anchorX = targetX;
                st.anchorY = targetY;
                st.anchorValid = true;
                st.lastCorrectWritten = kCorrectGroundCliffStop;
            }
            int hp = hmnRef.playerNo;
            if (!hmnAir && hp >= 0 && hp < game::kMaxFighters)
            {
                net->hmnAnchors[hp].x = hmnFs.x;
                net->hmnAnchors[hp].y = hmnFs.y;
                net->hmnAnchors[hp].lr = lr;
                net->hmnAnchors[hp].valid = true;
                net->hmnAnchors[hp].pendingWarp = 0u;
            }
        }
#if !defined(TM_MODULE_EXTRA2) || defined(TM_MODULE_EXTRA_DRILLS)
        if (p >= 0 && p < game::kMaxFighters)
        {
            drillPracticeSyncTargetAnchor(p, targetX, targetY, cpuLr);
        }
#endif
        const float cpuDmg = comboActive ? i2f(main::settings().cpu.percent) : -1.0f;
        const bool targetOnPlat = !geom.floor.valid || targetY > geom.floor.centerY + 2.0f;
        warpGroundCleanPartner(cpuRef, targetX, targetY, partnerX, cpuDmg, cpuLr, true, -1, targetOnPlat);
        if (p >= 0 && p < game::kMaxFighters)
        {
            cpu::optionsResetSlot(p);
            pplusRecoveryReset(p);
        }
        if (comboActive)
        {
            storage::notice(storage::kNoticeOk, "CPU anchor updated");
        }
        return true;
    }

    void comboLabRepositionCpu()
    {
        placeCpuInFrontOfP1();
    }

    void comboLabReset()
    {
        ComboNet* net = s_net;
        if (net == NULL)
        {
            return;
        }
        memset(net, 0, sizeof(*net));
        for (int i = 0; i < game::kMaxFighters; i++)
        {
            net->slots[i].lastCorrectWritten = 0xFF;
            net->hmnAnchors[i].lr = 1.0f;
        }
#if TM_TEST_TELEMETRY
        net->debug.magic = kComboDebugMagic;
#endif
    }

    void comboLabAttach()
    {
        memset(&s_netBuf, 0, sizeof(s_netBuf));
        s_net = &s_netBuf;
        s_rng = game::frameCounter() | 1u;
        if (s_net == NULL)
        {
            return;
        }
        comboLabReset();
#if TM_TEST_TELEMETRY
        TM_LOG("combo: debug block at %08x\n", &s_net->debug);
#endif
    }

    void comboLabDetach()
    {
        comboLabReset();
        s_net = NULL;
    }

    const ComboMeterValues* comboLabMeters(int playerNo)
    {
        if (s_net == NULL || playerNo < 0 || playerNo >= game::kMaxFighters || !s_net->meterValid[playerNo])
        {
            return NULL;
        }
        return &s_net->meters[playerNo];
    }

#if TM_TEST_TELEMETRY
    static void copyDebugSlot(int p, Fighter* f)
    {
        ComboNet* net = s_net;
        ComboDebugSlot& d = net->debug.slots[p];
        const ComboSlotState& st = net->slots[p];
        const ComboMeterValues& mv = net->meters[p];
        d.resetCount = st.resetCount;
        d.recoveryResets = st.recoveryResets;
        d.lastCorrectWritten = st.lastCorrectWritten;
        int curCorr = getFighterCorrect(f);
        d.observedCorrect = curCorr >= 0 ? static_cast<u8>(curCorr) : 0xFF;
        d.activeMeterMask = mv.activeMask;
        d.restorePending = 0;
        d.anchorX = st.anchorX;
        d.anchorY = st.anchorY;
        const size_t kMeterTailBytes =
            static_cast<size_t>(reinterpret_cast<const char*>(&mv + 1) - reinterpret_cast<const char*>(&mv.hitlagRatio));
        memcpy(&d.hitlagRatio, &mv.hitlagRatio, kMeterTailBytes);
    }
#else
    static inline void copyDebugSlot(int, Fighter*) {}
#endif

    void comboLabFrame()
    {
        ComboNet* net = s_net;
        if (net == NULL)
        {
            return;
        }
        const main::ComboTrainerSettings& cfg = main::settings().comboTrainer;
#if TM_TEST_TELEMETRY
        net->debug.frame = game::frameCounter();
#endif
        memset(net->meterValid, 0, sizeof(net->meterValid));

#if defined(TM_MODULE_EXTRA2) && !defined(TM_MODULE_EXTRA_DRILLS)
        const bool trainerOn = cfg.enabled != 0;
#else
        const u8 activeDrillId = drillHudActiveId();
        const bool trainerOn = cfg.enabled != 0 && (activeDrillId == 0 || activeDrillId == drills::kDrillItemTraining);
#endif
        if (!trainerOn && cfg.enabledMeters == 0)
        {
            for (int p = 0; p < game::kMaxFighters; p++)
            {
                net->hmnAnchors[p].valid = false;
                net->hmnAnchors[p].pendingWarp = 0u;
                comboSlotClearMeters(net->slots[p]);
                resetOverheadBarFade(net->barFade[p]);
#if TM_TEST_TELEMETRY
                ComboDebugSlot& d = net->debug.slots[p];
                d.activeMeterMask = 0;
                const size_t kMeterTailBytes = static_cast<size_t>(
                    reinterpret_cast<const char*>(&d + 1) - reinterpret_cast<const char*>(&d.hitlagRatio));
                memset(&d.hitlagRatio, 0, kMeterTailBytes);
#endif
            }
            return;
        }

        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        const bool cpuStandby = drillPracticeCpuInStandby();
        for (int i = 0; i < n; i++)
        {
            if (cpuStandby && refs[i].cpu)
            {
                continue;
            }
            int p = refs[i].playerNo;
            if (p < 0 || p >= game::kMaxFighters)
            {
                continue;
            }
            if (!trainerOn)
            {
                net->hmnAnchors[p].valid = false;
                net->hmnAnchors[p].pendingWarp = 0u;
            }
            else if (!refs[i].cpu && !net->hmnAnchors[p].valid)
            {
                game::FighterState hfs;
                const soModuleEnumeration* hm = game::fighterModules(refs[i].fighter);
                if (hm != NULL && !isFighterAir(hm) && game::readState(refs[i], hfs)
                    && !game::outOfPlay(hfs.status, true))
                {
                    net->hmnAnchors[p].x = hfs.x;
                    net->hmnAnchors[p].y = hfs.y;
                    net->hmnAnchors[p].lr = fighterFacing(hm);
                    net->hmnAnchors[p].valid = true;
                    net->hmnAnchors[p].pendingWarp = 0u;
                }
            }
        }
        StageGeometry geom;
        bool haveGeom = trainerOn ? queryStageGeometry(geom, false, true) : false;

        for (int i = 0; i < n; i++)
        {
            const game::FighterRef& ref = refs[i];
            if (cpuStandby && ref.cpu)
            {
                continue;
            }
            int p = ref.playerNo;
            if (p < 0 || p >= game::kMaxFighters)
            {
                continue;
            }
            const soModuleEnumeration* m = game::fighterModules(ref.fighter);
            game::FighterState fs;
            if (m == NULL || !game::readState(ref, fs))
            {
                continue;
            }
            game::Body body;
            bool haveBody = game::readBody(ref.fighter, body);

            ComboStepInput in;
            memset(&in, 0, sizeof(in));
            in.status = fs.status;
            in.hitlag = readFighterHitlag(m);
            in.hitstun = fs.hitstun;
            in.shieldStun = fs.shieldStun;
            ActIn actIn = frameDataActIn(ref.fighter);
            in.framesUntilIasa = actIn.frames > 0 ? actIn.frames : 0;
            in.xluFrames = haveBody ? body.xluFrames : 0;
            in.invFrames = haveBody ? static_cast<int>(body.invFrames) : 0;
            in.bodyIntangible = haveBody && body.intangible != 0;
            in.onLedge = fs.status >= kCliffFirst && fs.status <= kCliffLast;
#if defined(TM_MODULE_EXTRA2) && !defined(TM_MODULE_EXTRA_SCEN)
            in.ignoreLedgeReset = false;
#else
            in.ignoreLedgeReset = !scenarioPresetsEdgeguardResetOnLedge();
#endif
            in.air = isFighterAir(m);
            in.outOfPlay = game::outOfPlay(fs.status, true);
            in.hasQuickSavestate = savestate::hasQuickState();
            in.x = fs.x;
            in.y = fs.y;
            in.stickX = haveBody ? body.stickX : 0.0f;
            in.stickY = haveBody ? body.stickY : 0.0f;
            if (ref.cpu && trainerOn && cfg.fixPosition && !cfg.recoveryTrainer)
            {
                in.hasActiveHitbox = hasFighterActiveHitbox(m);
                in.hasSuperArmor = hasFighterSuperArmor(m);
            }

            if (haveGeom && geom.floor.valid)
            {
                bool onSurface = isOnStageSurface(geom, fs.x, fs.y, in.air, 2.5f);
                in.offstage = !onSurface && isOffstageGeom(geom, fs.x, fs.y, 2.5f);
                float lowY = maxf(geom.blast.bottom + 24.0f, stageLowestFloorY(geom) - 95.0f);
                bool below = fs.y < lowY || (cfg.recoveryTrainer && in.outOfPlay);
                if (!below && geom.blast.valid && cfg.recoveryTrainer && net->slots[p].recoveryAirFrames >= 2)
                {
                    if (fs.x < geom.blast.left + 20.0f || fs.x > geom.blast.right - 20.0f
                        || fs.y > geom.blast.top - 20.0f)
                    {
                        below = true;
                    }
                }
                in.belowRecoveryReset = below;
                bool actionable = false;
                if (ref.cpu && (cfg.recoveryTrainer || cfg.fixPosition) && !in.air && in.hitstun == 0 && in.hitlag == 0)
                {
                    cpu::View cv;
                    actionable = cpu::readView(ref.fighter, cv) && cpu::canAct(cv);
                }
                in.landedSafeOnStage = isLandedSafeOnStage(fs.status, in.air, actionable, in.hitstun, in.hitlag, fs.x,
                                                           geom.floor.leftX, geom.floor.rightX, onSurface);
            }

            // Compute all floating meters for every fighter (human and CPU).
            ComboSlotState& st = net->slots[p];
            computeComboMeters(cfg.enabledMeters, in, st, net->meters[p]);
            net->meterValid[p] = true;
            const ComboMeterValues& mvCur = net->meters[p];
            const float curIntangRatio = (mvCur.activeMask & main::kMeterLedgeIntang) != 0u
                                             ? mvCur.ledgeIntangRatio
                                             : mvCur.intangRatio;
            stepOverheadBarFade(net->barFade[p], mvCur.activeMask, curIntangRatio, in.outOfPlay);

            if (!ref.cpu && trainerOn && net->hmnAnchors[p].valid && net->hmnAnchors[p].pendingWarp != 0u)
            {
                if (fs.status != game::kStatusDead && fs.status != game::kStatusStandby)
                {
                    HmnAnchor& anc = net->hmnAnchors[p];
                    anc.pendingWarp = 0u;
                    float hmnDmg = i2f(main::settings().general.playerPercent);
                    bool ancOnPlat = !haveGeom || !geom.floor.valid || anc.y > geom.floor.centerY + 2.0f;
                    warpGroundClean(ref, anc.x, anc.y, hmnDmg, anc.lr, true, -1, ancOnPlat);
                }
            }
            // Reset / noclip / recovery-trainer actions apply only to CPU fighters.
            if (ref.cpu && trainerOn)
            {
                ComboStepAction act;
                stepComboTrainer(cfg, in, st, act);
                if (act.requestSavestateLoad)
                {
                    savestate::requestLoad();
                }
                else if (act.doWarp)
                {
                    if (fs.status == game::kStatusDead || fs.status == game::kStatusStandby)
                    {
                        copyDebugSlot(p, ref.fighter);
                        continue;
                    }
                    s_rng ^= game::frameCounter() * 0x9E3779B9u;
                    float wx = st.anchorX;
                    float wy = st.anchorY;
                    if (act.pickOffstagePos && haveGeom)
                    {
#if defined(TM_MODULE_EXTRA2) && !defined(TM_MODULE_EXTRA_SCEN)
                        sampleRecoveryCandidate(geom, s_rng, wx, wy, kScenarioSideRandom);
#else
                        sampleRecoveryCandidate(geom, s_rng, wx, wy, scenarioPresetsEdgeguardSide());
#endif
                    }
                    else if (act.pickRandomPos && haveGeom)
                    {
                        findSafeRandomPoint(geom, s_rng, cfg.randOnGround != 0, wx, wy);
                    }
                    float dmg = -1.0f;
                    if (act.pickRandomDamage)
                    {
                        dmg = i2f(static_cast<int>(geomNextRng(s_rng) % 100u));
                    }
                    else if (act.applyFixedDamage)
                    {
                        dmg = i2f(cfg.fixedDamageMode != main::kComboDmgCpu ? cfg.fixedDamage
                                                                            : main::settings().cpu.percent);
                    }
                    bool haveFaceX = false;
                    float faceHmnX = 0.0f;
#if defined(TM_MODULE_EXTRA2) && !defined(TM_MODULE_EXTRA_SCEN)
                    bool customEdgeguard = false;
#else
                    bool customEdgeguard = act.pickOffstagePos && haveGeom
                                           && scenarioPresetsEdgeguardRespawn(ref, geom, s_rng, dmg);
                    if (!customEdgeguard && !act.pickOffstagePos && !act.pickRandomPos && haveGeom)
                    {
                        for (int h = 0; h < n; h++)
                        {
                            int hp = refs[h].playerNo;
                            if (!refs[h].cpu && hp >= 0 && hp < game::kMaxFighters && net->hmnAnchors[hp].valid)
                            {
                                float nextHx = net->hmnAnchors[hp].x;
                                float nextHy = net->hmnAnchors[hp].y;
                                if (scenarioPresetsComboLabNextAnchors(geom, s_rng, nextHx, nextHy, wx, wy, dmg))
                                {
                                    if (act.resetP1)
                                    {
                                        net->hmnAnchors[hp].x = nextHx;
                                        net->hmnAnchors[hp].y = nextHy;
                                        net->hmnAnchors[hp].valid = true;
                                    }
                                    faceHmnX = act.resetP1 ? nextHx : net->hmnAnchors[hp].x;
                                    haveFaceX = true;
                                }
                                break;
                            }
                        }
                    }
#endif
                    if (!haveFaceX)
                    {
                        for (int h = 0; h < n; h++)
                        {
                            int hp = refs[h].playerNo;
                            if (!refs[h].cpu && hp >= 0 && hp < game::kMaxFighters && net->hmnAnchors[hp].valid)
                            {
                                faceHmnX = net->hmnAnchors[hp].x;
                                haveFaceX = true;
                                break;
                            }
                        }
                    }
                    float cpuLr = haveFaceX ? (faceHmnX >= wx ? 1.0f : -1.0f) : 0.0f;
                    if (!customEdgeguard)
                    {
                        if (act.warpFalling)
                        {
                            warpAirClean(ref, wx, wy, dmg, cpuLr, true, false);
                        }
                        else
                        {
                            bool cpuOnPlat = !haveGeom || !geom.floor.valid || wy > geom.floor.centerY + 2.0f;
                            warpGroundClean(ref, wx, wy, dmg, cpuLr, true, -1, cpuOnPlat);
                        }
                        cpu::optionsResetSlot(p);
                    }
                    pplusRecoveryReset(p);

                    // Reset active human position(s) + damage back to starting anchors unless Reset Target is CPU Only.
                    if (act.resetP1)
                    {
                        float hmnDmg = i2f(main::settings().general.playerPercent);
                        for (int h = 0; h < n; h++)
                        {
                            int hp = refs[h].playerNo;
                            if (refs[h].cpu || hp < 0 || hp >= game::kMaxFighters || !net->hmnAnchors[hp].valid)
                            {
                                continue;
                            }
                            game::FighterState hfs;
                            if (!game::readState(refs[h], hfs))
                            {
                                continue;
                            }
                            HmnAnchor& anc = net->hmnAnchors[hp];
                            float hlr = wx >= anc.x ? 1.0f : -1.0f;
                            if (hfs.status == game::kStatusDead || hfs.status == game::kStatusStandby)
                            {
                                anc.lr = hlr;
                                anc.pendingWarp = 1u;
                                continue;
                            }
                            anc.pendingWarp = 0u;
                            bool hmnOnPlat = !haveGeom || !geom.floor.valid || anc.y > geom.floor.centerY + 2.0f;
                            warpGroundClean(refs[h], anc.x, anc.y, hmnDmg, hlr, true, -1, hmnOnPlat);
                        }
                    }
                    // A new combo starts with fresh moves: the last one's hits
                    // would otherwise stay in the attacker's stale-move queue.
                    display::resetStaling();
#if !defined(TM_MODULE_EXTRA2) || defined(TM_MODULE_EXTRA_LAB)
                    fighterKitsNotifyAllReset();
#endif
                    if (main::settings().fighterKits.olimarShuffleOnReset == 0u)
                    {
                        main::extraOlimarAction(main::kOlimarApplyStartLineup, 0u, 0u);
                    }
                }
            }

            copyDebugSlot(p, ref.fighter);
        }
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    // Unified peripheral state indicator:
    //  - Pure monochrome structural chrome (black rim, neutral charcoal empty track)
    //    so 100% of hue is reserved for live signal.
    //  - ONE invariant direction: ALWAYS drains right -> left (100% -> 0% = free/release).
    //  - Hitlag freezes full at 100% in crisp bright ice-white ("DI / SDI now!"), then
    //    snaps into unified P+TMM stateColor() drain the moment freeze breaks.
    //  - Completion runs a 3f emerald flash -> 5f unified alpha fade-out scaling rim,
    //    trough, fill, and optional frame readout monotonically to 0 together.
    static void drawPeripheralBar2d(float x0, float y0, float w, float h, float xs, float ratio, gfx::Rgba fillCol,
                                    float alpha, bool showNums, const char* numTag)
    {
        if (alpha <= 0.01f) return;
        const gfx::Rgba rimCol = ui::style::scaleAlpha(0x080808D8u, alpha);
        const gfx::Rgba troughCol = ui::style::scaleAlpha(0x242424B4u, alpha);
        const gfx::Rgba barCol = ui::style::scaleAlpha(fillCol, alpha);
        gfx::fillRect(x0 - 1.0f, y0 - 1.0f, w + 2.0f, h + 2.0f, rimCol);
        gfx::fillRect(x0, y0, w, h, troughCol);

        if (ratio > 0.0f)
        {
            float fw = i2f(f2i(w * clampf(ratio, 0.0f, 1.0f) + 0.5f));
            if (fw < 2.0f) fw = 2.0f;
            if (fw > w) fw = w;
            gfx::fillRect(x0, y0, fw, h, barCol);
        }

        if (showNums && numTag != NULL && numTag[0] != '\0')
        {
            const float sc = ui::style::scaleForCap(8.0f);
            float tx = i2f(f2i(x0 + w + 4.0f * xs + 0.5f));
            float ty = i2f(f2i(ui::style::textYForCap(y0 + (h - 8.0f) * 0.5f, sc) + 0.5f));
            gfx::text(tx + 1.0f, ty + 1.0f, numTag, ui::style::scaleAlpha(0x080808E8u, alpha), sc);
            gfx::text(tx, ty, numTag, ui::style::scaleAlpha(0xF4F4F4FFu, alpha), sc);
        }
    }

    // Compact dark translucent DI stick circle (#0A0A0AB0) with crisp white vector and CVD-safe tip.
    static void drawInlineDiCircle2d(float cx, float cy, float r, float xs, float dx, float dy, u8 cbMode)
    {
        gfx::fillEllipse(cx, cy, (r + 1.0f) * xs, r + 1.0f, 0x080808E8u);
        gfx::fillEllipse(cx, cy, r * xs, r, 0x0A0A0AB0u);
        float tx = cx + dx * r * 0.84f * xs;
        float ty = cy - dy * r * 0.84f;
        gfx::lineBegin(GX_LINES, 2, 10);
        gfx::vertex(cx, cy, 0xF4F4F4E8u);
        gfx::vertex(tx, ty, 0xF4F4F4E8u);
        gfx::fillEllipse(cx, cy, 1.4f * xs, 1.4f, 0xCCCCCCFFu);
        gfx::fillEllipse(tx, ty, 2.5f * xs, 2.5f, 0x080808FFu);
        gfx::Rgba tipCol = cbMode == main::kColorblindOff ? 0xF59824FFu : ui::gradeColor(ui::kGradeOkay, cbMode);
        gfx::fillEllipse(tx, ty, 1.6f * xs, 1.6f, tipCol);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    void comboLabDraw(const game::MatchState& match)
    {
        (void)match;
    }

    void comboLabDraw2d(const game::MatchState& match)
    {
        ComboNet* net = s_net;
        const main::ComboTrainerSettings& cfg = main::settings().comboTrainer;
        gfCameraManager* camMgr = gfCameraManager::getManager();
        if (net == NULL || !match.running || match.paused || cfg.enabledMeters == 0
            || gfx::lineHeight(0.5f) <= 0.0f || !game::isRam(camMgr))
        {
            return;
        }
        const float xs = ui::layout::xsOf(gfx::widescreen());
        const u8 cbMode = ui::activeColorblindMode();
        const bool inFrameAdv =
            match.training && (main::settings().general.frameAdvance != 0u || game::heldByOthers() || game::otherStopBits() != 0u);
        const bool showNums = main::studyDisplayActive(cfg.meterNumbers, inFrameAdv);

        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        const bool cpuStandby = drillPracticeCpuInStandby();
        float usedX[game::kMaxFighters];
        float usedY[game::kMaxFighters];
        int usedCount = 0;

        for (int i = 0; i < n; i++)
        {
            if (cpuStandby && refs[i].cpu) continue;
            int p = refs[i].playerNo;
            if (p < 0 || p >= game::kMaxFighters || !net->meterValid[p]) continue;
            const ComboMeterValues& mv = net->meters[p];
            const OverheadBarFadeState& fs = net->barFade[p];
            const bool isFrozen = game::frozen();
            const float mainFadeA = overheadMainFadeAlpha(fs.mainFadeRem, isFrozen);
            const float intangFadeA = overheadIntangFadeAlpha(fs.intangFadeRem, isFrozen);
            const bool hasMainFade = (mainFadeA > 0.01f);
            const bool hasIntangFade = (intangFadeA > 0.01f);
            if (mv.activeMask == 0 && !hasMainFade && !hasIntangFade) continue;
            const soModuleEnumeration* m = game::fighterModules(refs[i].fighter);
            if (m == NULL || !game::isRam(m->m_groundModule)) continue;

            // Stabilized world-space crown height: suppress subtle 1-2px ECB breathing jitter
            // while tracking real jumps/launches immediately.
            static float s_stableTopY[game::kMaxFighters] = {0.0f, 0.0f, 0.0f, 0.0f};
            static u8 s_stableValid[game::kMaxFighters] = {0u, 0u, 0u, 0u};
            Vec2f top = m->m_groundModule->getUpPos(0);
            float drawTopY = top.m_y;
            if (s_stableValid[p] != 0u)
            {
                float dy = top.m_y - s_stableTopY[p];
                if (dy > -1.6f && dy < 1.6f) drawTopY = s_stableTopY[p];
                else s_stableTopY[p] = top.m_y;
            }
            else
            {
                s_stableTopY[p] = top.m_y;
                s_stableValid[p] = 1u;
            }
            Vec3f wp0(top.m_x, drawTopY + 7.5f, 0.0f);
            Vec3f wp1(top.m_x + 19.5f, drawTopY + 7.5f, 0.0f);
            Vec2f sp0(0.0f, 0.0f);
            Vec2f sp1(0.0f, 0.0f);
            camMgr->m_cameras[0].calcProjection3Dto2D(&wp0, &sp0);
            camMgr->m_cameras[0].calcProjection3Dto2D(&wp1, &sp1);
            float rawW = sp1.m_x - sp0.m_x;
            if (rawW < 0.0f) rawW = -rawW;
            OverheadBarGeom g;
            computeOverheadBarGeom(rawW, xs, g);
            const float barW = g.barW;
            const float barH = g.barH;

            float cx = i2f(f2i(clampf(sp0.m_x, 48.0f, 592.0f) + 0.5f));
            float cy = i2f(f2i(clampf(sp0.m_y, 40.0f, 408.0f) + 0.5f));
            for (int u = 0; u < usedCount; u++)
            {
                float dxu = cx - usedX[u];
                if (dxu > -(barW + 22.0f * xs) && dxu < (barW + 22.0f * xs) && cy > usedY[u] - 22.0f
                    && cy < usedY[u] + 22.0f)
                {
                    cy = usedY[u] - 22.0f;
                    if (cy < 40.0f) cy = 40.0f;
                }
            }

            float x0 = i2f(f2i(cx - barW * 0.5f + 0.5f));
            float y0 = i2f(f2i(cy - barH * 0.5f + 0.5f));

            // Unified P+TMM color grammar (zero hue overload):
            //  - Hitlag: frozen 100% crisp ice-white ("DI / SDI now!")
            //  - Hitstun / Shieldstun: unified kStateColorStun (Amber-Orange) draining 100% -> 0%
            //  - Endlag / Pre-IASA: quiet neutral silver draining 100% -> 0%
            //  - Completion: 3f emerald flash -> 5f unified alpha fade-out (rim + trough + fill)
            float ratio = -1.0f;
            float mainAlpha = 1.0f;
            int frms = 0;
            bool isCompleteFade = false;
            gfx::Rgba fillCol = 0u;
            if ((mv.activeMask & main::kMeterHitlag) != 0u)
            {
                ratio = 1.0f;
                frms = mv.hitlagFrames;
                fillCol = 0xF4FAFFFFu;
            }
            else if ((mv.activeMask & main::kMeterShieldstun) != 0u)
            {
                ratio = mv.shieldStunRatio;
                frms = mv.shieldStunFrames;
                fillCol = ui::stateColor(ui::kStateColorStun, cbMode);
            }
            else if ((mv.activeMask & main::kMeterHitstun) != 0u)
            {
                ratio = mv.hitstunRatio;
                frms = mv.hitstunFrames;
                fillCol = ui::stateColor(ui::kStateColorStun, cbMode);
            }
            else if ((mv.activeMask & main::kMeterIasa) != 0u && mv.iasaFrames > 0)
            {
                ratio = mv.iasaRatio;
                frms = mv.iasaFrames;
                fillCol = 0xBCBCBCE8u;
            }
            else if (hasMainFade)
            {
                ratio = 1.0f;
                mainAlpha = mainFadeA;
                isCompleteFade = true;
                fillCol = ui::stateColor(ui::kStateColorActionable, cbMode);
            }

            const bool drawMain = (ratio >= 0.0f);
            if (drawMain)
            {
                char tag[10];
                tag[0] = '\0';
                if (showNums)
                {
                    if (isCompleteFade)
                    {
                        strcpy(tag, "ACT");
                    }
                    else if (frms > 1)
                    {
                        snprintf(tag, sizeof(tag), "%df", frms);
                    }
                }
                drawPeripheralBar2d(x0, y0, barW, barH, xs, ratio, fillCol, mainAlpha, showNums, tag);
            }

            // Secondary Intangibility / Ledge Invincibility:
            //  - 5..6 px tall stacked cleanly with 2 px gap above main bar rim
            //  - 8..9 px tall when shown solo, centered on cy
            //  - 5f unified alpha fade-out on completion (zero lingering dark box)
            const bool intangLive = (mv.activeMask & (main::kMeterLedgeIntang | main::kMeterIntang)) != 0u;
            if (intangLive || hasIntangFade)
            {
                float ir = intangLive ? ((mv.activeMask & main::kMeterLedgeIntang) != 0u
                                             ? mv.ledgeIntangRatio
                                             : mv.intangRatio)
                                      : fs.lastIntangRatio;
                float iAlpha = intangLive ? 1.0f : intangFadeA;
                float ih = drawMain ? g.intangStackedH : g.intangSoloH;
                float iy = drawMain ? (y0 - ih - g.intangGap - 2.0f) : i2f(f2i(cy - ih * 0.5f + 0.5f));
                const gfx::Rgba iRim = ui::style::scaleAlpha(0x080808D8u, iAlpha);
                const gfx::Rgba iTrough = ui::style::scaleAlpha(0x282828B4u, iAlpha);
                const gfx::Rgba iFill = ui::style::scaleAlpha(ui::stateColor(ui::kStateColorGalint, cbMode), iAlpha);
                gfx::fillRect(x0 - 1.0f, iy - 1.0f, barW + 2.0f, ih + 2.0f, iRim);
                gfx::fillRect(x0, iy, barW, ih, iTrough);
                if (ir > 0.0f)
                {
                    float iw = i2f(f2i(clampf(ir, 0.0f, 1.0f) * barW + 0.5f));
                    if (iw < 2.0f) iw = 2.0f;
                    if (iw > barW) iw = barW;
                    gfx::fillRect(x0, iy, iw, ih, iFill);
                }
            }

            // Inline DI circle anchored to the left of the centered bar (bar stays centered).
            if ((mv.activeMask & main::kMeterDi) != 0u)
            {
                float r = clampf(barH * 0.72f, 7.0f, 8.5f);
                float diX = drawMain ? (x0 - r * xs - 4.5f * xs) : cx;
                drawInlineDiCircle2d(diX, cy, r, xs, mv.diX, mv.diY, cbMode);
            }

            if (usedCount < game::kMaxFighters)
            {
                usedX[usedCount] = cx;
                usedY[usedCount] = cy;
                usedCount++;
            }
        }
    }
}
}
