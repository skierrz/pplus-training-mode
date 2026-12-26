#include "extra/scenario_presets.h"

#include <cstdio>
#include <GX/GXGeometry.h>
#include <GX/GXTypes.h>
#include <ft/fighter.h>
#include <so/camera/so_camera_module_impl.h>
#include <so/collision/so_collision_attack_module_impl.h>
#include <so/collision/so_collision_hit_module_impl.h>
#include <so/color/so_color_blend_module_impl.h>
#include <so/controller/so_controller_module_impl.h>
#include <so/damage/so_damage.h>
#include <so/damage/so_damage_module_impl.h>
#include <so/effect/so_effect_module_impl.h>
#include <so/ground/so_ground_module_impl.h>
#include <so/ground/so_ground_shape_impl.h>
#include <so/kinetic/so_kinetic_module_impl.h>
#include <so/motion/so_motion_module_impl.h>
#include <so/posture/so_posture_module_impl.h>
#include <so/situation/so_situation_module_impl.h>
#include <so/so_module_accesser.h>
#include <so/status/so_status_module_impl.h>
#include <so/stop/so_stop_module_impl.h>
#include <so/visibility/so_visibility_module_impl.h>
#include <so/work/so_work_manage_module_impl.h>
#include <string.h>

#include "extra/curated_menu.h"
#include "extra/break_targets.h"
#include "extra/combo_lab.h"
#include "extra/curated_isolation.h"
#include "extra/curated_isolation_core.h"
#include "extra/drill_core_engines.h"
#include "extra/drill_float_ps_engines.h"
#include "extra/drill_hud.h"
#include "extra/menu_descriptions.h"
#include "extra/drill_pplus_tech_engines.h"
#include "extra/drill_practice_driver.h"
#include "extra/fighter_mechanics_logic.h"
#include "extra/fighter_swap.h"
#include "extra/hud_draw.h"
#include "extra/net_alloc.h"
#include "extra/pplus_collision.h"
#include "extra/pplus_recovery.h"
#include "extra/scenario_presets_core.h"
#include "extra/stage_geom.h"
#include "main/game/advantage.h"
#include "main/cpu/driver.h"
#include "main/cpu/options.h"
#include "main/cpu/view.h"
#include "main/display/display.h"
#include "main/display/input_display.h"
#include "main/extra.h"
#include "main/game/body.h"
#include "main/game/fighters.h"
#include "main/game/freeze.h"
#include "main/game/motion.h"
#include "main/game/olimar_warp.h"
#include "main/game/pad_inmatch.h"
#include "main/game/tech_frames.h"
#include "main/game/tracker.h"
#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/lab.h"
#include "main/savestate/savestate.h"
#include "main/services.h"
#include "main/settings.h"
#include "main/storage/notice.h"
#include "main/ui/hud_layout.h"
#include "main/ui/pages/scenarios.h"
#include "main/ui/state_colors.h"
#include "main/ui/suggested_osds.h"
#include "shared/drill_session.h"
#include "shared/game/frame.h"
#include "shared/game/mem.h"
#include "shared/game/menu_sound.h"
#include "shared/game/pad_map.h"
#include "shared/log.h"
#include "shared/per_char_bests.h"
#include "shared/telemetry.h"
#include "shared/version.h"

#include "extra/scenario_presets_internal.h"

namespace tm {
namespace extra {
    using namespace scen_detail;
    TM_STATIC_ASSERT(kScenarioCount == ui::pages::kPresetCrouchCancel + 1, tm_scen_enum_matches_pages);
    TM_STATIC_ASSERT(offsetof(ScenarioConfig, spacingOffset) == sizeof(ui::pages::ScenarioMenuState),
                     tm_scen_cfg_menu_prefix_match);


    namespace scen_detail {
        ScenarioNet* s_net = NULL;
        static ScenarioNet s_netBuf;
        s8 s_placedPlayer[2] = {-1, -1};
        bool s_wasPaused = false;
        bool s_resumeFromPause = false;
    }

    TM_STATIC_ASSERT(sizeof(ui::pages::ScenarioMenuState) == 36, tm_scenario_menu_state_size);
    TM_STATIC_ASSERT(offsetof(ScenarioConfig, ccRandomDelay) - offsetof(ScenarioConfig, leniency)
                         == offsetof(ui::pages::ScenarioExtMenuState, ccRandomDelay),
                     tm_scen_cfg_ext_prefix_match);

    void scen_detail::readMenuConfigInto(ScenarioConfig& out)
    {
        const ui::pages::ScenarioMenuState* m = ui::pages::scenarioMenuState();
        const ui::pages::ScenarioExtMenuState* e = ui::pages::scenarioExtMenuState();
        const ui::pages::TechchaseDefMenuState* td = ui::pages::techchaseDefMenuState();
        const ui::pages::ScenarioAuxMenuState* aux = ui::pages::scenarioAuxMenuState();
        ScenarioConfig raw;
        memset(&raw, 0, sizeof(raw));
        memcpy(&raw, m, sizeof(*m));
        raw.spacingOffset = s_net != NULL ? s_net->spacingOffset : 0;
        memcpy(&raw.leniency, e, sizeof(*e));
        raw.techchaseRole = td->role;
        raw.tcdChaserStyle = td->chaserStyle;
        raw.tcdReactionDelay = td->reactionDelay;
        raw.shieldDropMixMask = aux->shieldDropMixMask;
        raw.sdiRoutine = aux->sdiRoutine;
        raw.sdiMatchupPreset = aux->sdiMatchupPreset;
        raw.slideTimingCue = aux->slideTimingCue;
        sanitizeScenarioConfigInto(raw, out);
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void initScratchDefaults()
    {
        static const ui::pages::ScenarioMenuState kDef = {
            kScenarioOff,        // preset
            1,                   // autoReset
            kScenarioSideRight,  // side
            kMultiHitAuto,       // multiHitMove
            kOosGrab,            // oosAction
            kLtSpawnCloseLow,    // ledgetechSpawn
            kLtDjAvailable,      // ledgetechDj
            kLtAtkFsmash,        // ledgetechAttack
            kSdPlatLeft,         // shieldDropPlat
            kSdSpaceClose,       // shieldDropSpacing
            kSdFaceToward,       // shieldDropFacing
            kGrabActHold,        // grabAction
            kGrabPctRandom,      // grabPctMode
            kTechSetupTumbleDrop,// techSetup
            0,                   // techPosition
            kTechEscIntangFlash, // techEscape
            0, 0, 0, 0, 0, 0,    // techInvisMode..techShowReaction
            kEgSetupLaunch,      // edgeguardSetup
            kEgStrNormal,        // edgeguardStrength
            kEgDistMid,          // edgeguardDist
            kEgDjAvail,          // edgeguardDj
            main::kRecMixupMixed,// edgeguardMixup
            kLtStartRevival,     // ledgetechStart
            kLtTimeHoldActive,   // ledgetechTiming
            kShieldRoleOffense,  // shieldRole
            kShieldDefShfflNair, // shieldDefAttack
            kSdAtkFullHopUair,   // shieldDropAttack
            kSlideAtkUnderUair,  // slideOffAttack
            kSlideStartStanding, // slideOffStart
            kEgResetStageSafe,   // edgeguardReset
            kScenarioVarOff      // variance
        };
        static const ui::pages::ScenarioExtMenuState kExtDef = {
            ui::pages::kLeniencyNormal, // leniency
            kSdiPresetFoxUthrow,        // sdiPreset
            kSdiLucasDirect,            // sdiLucasSetup
            kLtModeBelowLedge,          // ledgetechMode
            kLtBelowMarthFsmash,        // ledgetechPreset
            0,                          // slideOffPreset
            0,                          // ccPreset
            0,                          // ccMove
            1,                          // ccPercent (15%)
            0,                          // grabDiGoal
            0,                          // grabMixup
            kScenarioVarOff,            // randomPercent
            0,                          // shieldDefRandomDelay (Off)
            kEgRoleOffense,             // edgeguardRole (Offense)
            kEgCpuMix,                  // edgeguardCpuGuard (Mix)
            0                           // ccRandomDelay (Off)
        };
        static const ui::pages::TechchaseDefMenuState kTcdDef = {
            kTcRoleOffense,
            kTcdStyleReactionGrab,
            kTcdReactionDefault,
            0u
        };
        static const ui::pages::ScenarioAuxMenuState kAuxDef = {
            kSdMixAllMask, // shieldDropMixMask (all 6 moves)
            0u,            // sdiRoutine (first routine for loaded CPU)
            0xFFu,         // sdiMatchupPreset (current CPU / none)
            1u,            // slideTimingCue (On)
            0u,            // comboEscapeDelay (0f = Frame 1)
            0u,            // comboEscapeRandomDelay (Off)
            {0u, 0u}
        };
        memcpy(ui::pages::scenarioMenuState(), &kDef, sizeof(kDef));
        memcpy(ui::pages::scenarioExtMenuState(), &kExtDef, sizeof(kExtDef));
        memcpy(ui::pages::techchaseDefMenuState(), &kTcdDef, sizeof(kTcdDef));
        memcpy(ui::pages::scenarioAuxMenuState(), &kAuxDef, sizeof(kAuxDef));
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

#if TM_TEST_TELEMETRY
    void scen_detail::syncDebugBlock(Fighter* hmn, Fighter* cpu)
    {
        ScenarioNet* net = s_net;
        if (net == NULL)
        {
            return;
        }
        ScenarioState& s_state = net->state;
        ScenarioDebugBlock& s_debug = net->debug;
        const ui::pages::ScenarioMenuState* m = ui::pages::scenarioMenuState();
        s_debug.magic = kScenarioDebugMagic;
        s_debug.frame = game::frameCounter();
        s_debug.scratchAddr = reinterpret_cast<u32>(m);
        s_debug.resetCount = s_state.resetCount;
        s_debug.completionCount = s_state.completionCount;
        bool sdiLive = (s_state.activePreset == kScenarioMultiHitSdi && s_state.sdiPhase == kSdiTracking);
        s_debug.sdiHitCount = sdiLive ? s_state.sdiHitCount : s_state.sdiDispHitCount;
        s_debug.sdiHitlagFrames = sdiLive ? s_state.sdiHitlagFrames : s_state.sdiDispHitlagFrames;
        s_debug.grabEscapeFrames = s_state.grabEscapeFrames;
        s_debug.shieldHitCount = s_state.shieldHitCount;
        memcpy(&s_debug.hmnSpawnX, &s_state.hmnSpawnX, 4 * sizeof(float));
        s_debug.sdiDispX = sdiLive ? s_state.sdiLiveDispX : s_state.sdiDispX;
        s_debug.sdiDispY = sdiLive ? s_state.sdiLiveDispY : s_state.sdiDispY;
        s_debug.activePreset = s_state.activePreset;
        s_debug.hasPlatform = static_cast<u8>(s_state.hasPlatform);
        s_debug.snapshotActive = static_cast<u8>(s_state.snapshotActive);
        s_debug.sdiEscaped = static_cast<u8>(sdiLive ? s_state.sdiEscaped : s_state.sdiDispEscaped);
        s_debug.lastCorrectWritten[0] = s_state.lastCorrectWritten[0];
        s_debug.lastCorrectWritten[1] = s_state.lastCorrectWritten[1];
        int hObs = hmn != NULL ? getFighterCorrect(hmn) : -1;
        int cObs = cpu != NULL ? getFighterCorrect(cpu) : -1;
        s_debug.observedCorrect[0] = hObs >= 0 ? static_cast<u8>(hObs) : 0xFF;
        s_debug.observedCorrect[1] = cObs >= 0 ? static_cast<u8>(cObs) : 0xFF;
        s_debug.restorePending[0] = 0;
        s_debug.restorePending[1] = 0;
        s_debug.sawShieldDrop = static_cast<u8>(s_state.sawShieldDrop);
        s_debug.sawWallTech = static_cast<u8>(s_state.sawWallTech);
        s_debug.sawSlideOff = static_cast<u8>(s_state.sawSlideOff);
        s_debug.sawGrabEscape = static_cast<u8>(s_state.sawGrabEscape);
        s_debug.autoReset = static_cast<u8>(m->autoReset != 0);
        s_debug.side = m->side < kScenarioSideCount ? m->side : 0;
        s_debug.multiHitMove = m->multiHitMove < kMultiHitMoveCount ? m->multiHitMove : 0;
        s_debug.resolvedMultiHit = s_state.resolvedMultiHit;
        s_debug.resolvedPlatformSlot = s_state.resolvedPlatformSlot;
        s_debug.resolvedLedgetechAtk = s_state.resolvedLedgetechAttack;
    }
#else
    void scen_detail::syncDebugBlock(Fighter*, Fighter*) {}
#endif

    bool scen_detail::findPlayerRef(const game::FighterRef* refs, int n, int playerNo, game::FighterRef& out)
    {
        for (int i = 0; i < n; i++)
        {
            if (refs[i].playerNo == playerNo)
            {
                out = refs[i];
                return true;
            }
        }
        return false;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    void scen_detail::applyBothPercents(bool hmn, bool cpu)
    {
        if (hmn)
        {
            lab::applyPercent(main::kSideHuman);
        }
        if (cpu)
        {
            lab::applyPercent(main::kSideCpu);
        }
    }
    static void dismissLedgedashHud()
    {
        ui::menuScratch()[ui::kLedgeDismissScratchOffset]++;
    }

    void scen_detail::resetComboCounterHud()
    {
        ui::menuScratch()[ui::kComboResetScratchOffset]++;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    void scen_detail::resetSdTrack(ScenarioNet* net)
    {
        net->sdSameXFrames = 0;
        net->sdLastXSign = 0;
        net->sdInGuard = 0;
        net->sdFromDash = 0;
        net->sdGuardFrames = 0;
        net->sdPrevStatus = -1;
    }

    void scen_detail::resetScenarioAndCpu(ScenarioNet* net)
    {
        dismissLedgedashHud();
        resetComboCounterHud();
        requestScenarioManualReset(net->state);
        scenarioCpuStateReset(net->cpuState);
        resetSdTrack(net);
    }

    static void resetPlacedGlobals()
    {
        s_placedPlayer[0] = -1;
        s_placedPlayer[1] = -1;
        s_wasPaused = false;
        s_resumeFromPause = false;
    }

    static void scenarioCuratedRestart()
    {
        scenarioPresetsCall(main::kScenarioResetNow);
    }

    static void scenarioCuratedResetSettings()
    {
        u8 cur = ui::pages::scenarioMenuState()->preset;
        main::Settings& s = main::settings();
        curatedIsolationResetLayer2(s);
        curatedClearFighterMechOverrides(s);
        main::extraOlimarAction(main::kOlimarApplyStartLineup, 0u, 0u);
        scenarioPresetsCall(main::kScenarioResetScenarioSettings);
        if (cur == kScenarioComboLab)
        {
            // Keep comboTrainer.enabled = 1 (Advanced Reset Options stays live) and preserve
            // Layer-1 Global Pref comboTrainer.meterNumbers (Fighter Bars > Frame Numbers).
            s.general.comboCounter = 1;
            s.comboTrainer.enabled = 1;
            s.comboTrainer.fixPosition = 1;
            s.comboTrainer.postHitstunEscape = main::kComboEscapeDodge;
            s.comboTrainer.resetDelay = main::kComboDelay30;
            s.comboTrainer.resetTarget = main::kComboResetBoth;
            s.comboTrainer.enabledMeters = main::kMeterHitstun | main::kMeterDi;
            s.general.cameraMode = 0;
            s.general.moveStaling = 1;
        }
        s.general.gameSpeed = 0;
        s.general.frameAdvance = 0;
        main::extraStageOptionsChanged();
        curatedMenuSyncDynamic();
        lab::frameAdvanceChanged();
        storage::notice(storage::kNoticeOk, "Scenario settings reset (Home Lab & PBs kept)");
    }

    static const CuratedModeCallbacks kScenarioCuratedCbs = {
        scenarioCuratedRestart,
        scenarioCuratedResetSettings,
        NULL,
        scenarioPresetsCpuMatchesCanonical
    };

    void scen_detail::syncScenarioGuards(const ScenarioNet* net, u8 preset)
    {
#if defined(TM_MODULE_EXTRA_SCEN)
        if (bttMenuInstalled())
#else
        if (bttMenuInstalled() || drillHudActiveId() != 0)
#endif
        {
            return;
        }
        if (preset == kScenarioOff)
        {
            if (curatedMenuActiveMode() >= kCurModeComboLab && curatedMenuActiveMode() < kCurModeFootstool)
            {
                bool was = curatedMenuUninstall();
                curatedIsolationExitRuntime();
                if (was)
                {
                    lab::resetMenuState();
                }
            }
            savestate::setModeBlocked(false);
            return;
        }
        savestate::setModeBlocked(preset != kScenarioComboLab);
        if (net != NULL && net->fromBootMenu)
        {
            u8 cm = curatedModeForScenario(preset);
            if (cm != kCurModeNone)
            {
                // Trap 5: Enter curated isolation (and sanitize stale Lab CPU options)
                // BEFORE applyScenarioConfig() captures its snapshot & applies overrides.
                if (!curatedIsolationIsActive())
                {
                    u32 allow = curatedMenuIsolationAllow(cm, true);
                    if (curatedIsolationEnterRuntime(allow) && curatedMenuSanitizesCpuOnInit(cm))
                    {
                        curatedResetCpuOptions(main::settings());
                    }
                }
                savestate::setModeBlocked(curatedMenuBlocksSavestates(cm));
                bool newly = curatedMenuInstall(cm, &kScenarioCuratedCbs);
                curatedMenuSyncDynamic();
                if (newly)
                {
                    lab::resetMenuState();
                }
            }
        }
    }

    void scenarioPresetsAttach()
    {
        memset(&s_netBuf, 0, sizeof(s_netBuf));
        ScenarioNet* net = &s_netBuf;
        s_net = net;
        resetPlacedGlobals();
        initScratchDefaults();
        if (net == NULL)
        {
            return;
        }
        scenarioStateInit(net->state);
        resetSdTrack(net);
        net->revivalPlayer = -1;
        net->lastSyncedSdiFtKind = -1;
        drills::Session* sess = drills::sessionIn(main::services().settings());
        u8 armedPreset = kScenarioOff;
        if (sess != NULL)
        {
            u8 rawPending = sess->pendingScenario;
            u8 p = static_cast<u8>(rawPending & 0x7Fu);
            bool altRole = (rawPending & 0x80u) != 0u;
            if (p >= kScenarioComboLab && p < kScenarioCount)
            {
                armedPreset = p;
                net->fromBootMenu = true;
                ui::pages::ScenarioMenuState* sm = ui::pages::scenarioMenuState();
                sm->preset = p;
                if (p == kScenarioShieldPressure)
                {
                    sm->shieldRole = altRole ? 1u : 0u;
                }
                dismissLedgedashHud();
                TM_LOG("scenarios: armed preset %u from menu session\n", p);
            }
            else if (rawPending != 0u)
            {
                sess->pendingScenario = 0;
            }
        }
        syncScenarioGuards(net, armedPreset);
        scenarioLoadPerCharBests(net->state, armedPreset, sess, drills::liveHumanGmKind());
        syncDebugBlock(NULL, NULL);
#if TM_TEST_TELEMETRY
        TM_LOG("scenarios: debug block %08x\n", &net->debug);
#endif
    }


    void scenarioPresetsDetach()
    {
        ScenarioNet* const net = s_net;
        if (net != NULL)
        {
            scenarioFlushPerCharBests(net->state, net->state.activePreset,
                                      drills::sessionIn(main::services().settings()), drills::liveHumanGmKind());
            restoreRuntimeMods(kRestoreUnconditional);
            main::Settings& s = main::settings();
            bool wasActive = net->state.activePreset != kScenarioOff;
            u16 prevHmn = s.general.playerPercent;
            u16 prevCpu = s.cpu.percent;
            restoreScenarioSnapshot(net->state, s);
            applyBothPercents(wasActive || s.general.playerPercent != prevHmn,
                              wasActive || s.cpu.percent != prevCpu);
            net->state.activePreset = kScenarioOff;
            net->fromBootMenu = false;
            syncScenarioGuards(net, kScenarioOff);
            s_net = NULL;
        }
        resetPlacedGlobals();
    }

    void scen_detail::applyConfigAndPercents(ScenarioState& st, const ScenarioConfig* optCfg)
    {
        ScenarioConfig localCfg;
        const ScenarioConfig* cfg = optCfg;
        if (cfg == NULL)
        {
            readMenuConfigInto(localCfg);
            cfg = &localCfg;
        }
        main::Settings& s = main::settings();
        u8 prevPreset = st.activePreset;
        u16 prevHmn = s.general.playerPercent;
        u16 prevCpu = s.cpu.percent;
        drills::Session* sess = drills::sessionIn(main::services().settings());
        int gmKind = drills::liveHumanGmKind();
        if (cfg->preset != prevPreset)
        {
            scenarioFlushPerCharBests(st, prevPreset, sess, gmKind);
        }
        applyScenarioConfig(st, *cfg, s);
        if (st.activePreset != prevPreset)
        {
            scenarioLoadPerCharBests(st, st.activePreset, sess, gmKind);
            dismissLedgedashHud();
        }
        bool leftToOff = prevPreset != kScenarioOff && st.activePreset == kScenarioOff;
        applyBothPercents(s.general.playerPercent != prevHmn || leftToOff
                              || (prevPreset == kScenarioGrabDefense && st.activePreset != kScenarioGrabDefense),
                          s.cpu.percent != prevCpu || leftToOff);
    }

    void scenarioPresetsPrepareSwap()
    {
        ScenarioNet* net = s_net;
        if (net == NULL)
        {
            return;
        }
        restoreRuntimeMods();
        ScenarioState& s_state = net->state;
        ScenarioCpuState& s_cpuState = net->cpuState;
        scenarioFlushPerCharBests(s_state, s_state.activePreset,
                                  drills::sessionIn(main::services().settings()), drills::liveHumanGmKind());
        ui::pages::ScenarioMenuState* m = ui::pages::scenarioMenuState();
        bool wasActive = s_state.activePreset != kScenarioOff || m->preset != kScenarioOff || s_state.snapshotActive;
        // Suspend rep stepping only when a scenario is actually active (matching
        // fighter_swap.cpp's hadActiveScenario so Lab swaps never wedge swapSuspended).
        net->swapSuspended = (m->preset != kScenarioOff);
        if (net->swapSuspended)
        {
            net->savedAux = *ui::pages::scenarioAuxMenuState();
            net->hasSavedAux = true;
            if (m->preset == kScenarioEdgeguard
                && ui::pages::scenarioExtMenuState()->edgeguardRole == kEgRoleOffense)
            {
                net->savedEdgeguardTdi = main::settings().cpu.options.tdi;
                net->hasSavedEdgeguardTdi = true;
            }
            else
            {
                net->hasSavedEdgeguardTdi = false;
            }
        }
        ScenarioConfig offCfg;
        memset(&offCfg, 0, sizeof(offCfg));
        offCfg.preset = kScenarioOff;
        applyConfigAndPercents(s_state, &offCfg);
        scenarioTransientReset(s_state);
        scenarioCpuStateReset(s_cpuState);
        net->cpuHoldActiveFrames = 0u;
        net->ledgetechWallWarnMask = 0u;
        net->tcdActive = 0u;
        net->tcdLaunchApplied = 0u;
        memset(&net->tcdOut, 0, sizeof(net->tcdOut));
        clearTechchaseCustom(net, true);
        resetPlacedGlobals();
        syncDebugBlock(NULL, NULL);
        if (wasActive)
        {
            TM_LOG("scenarios: deactivated for fighter swap\n");
        }
    }

    void scenarioPresetsRestoreAfterSwap(const ui::pages::ScenarioMenuState& saved,
                                         const ui::pages::ScenarioExtMenuState& savedExt)
    {
        ScenarioNet* const net = s_net;
        if (net == NULL)
        {
            return;
        }
        net->swapSuspended = false;
        if (saved.preset == kScenarioOff || saved.preset >= kScenarioCount)
        {
            return;
        }
        memcpy(ui::pages::scenarioMenuState(), &saved, sizeof(saved));
        memcpy(ui::pages::scenarioExtMenuState(), &savedExt, sizeof(savedExt));
        if (net->hasSavedAux)
        {
            *ui::pages::scenarioAuxMenuState() = net->savedAux;
            net->hasSavedAux = false;
        }
        {
            game::FighterRef cpuRef;
            if (game::findFighter(true, cpuRef))
            {
                int fk = game::fighterKind(cpuRef.entryId, false);
                net->state.liveCpuFtKind = static_cast<s16>(fk);
                if (saved.preset == kScenarioMultiHitSdi)
                {
                    if (!net->sdiPresetSwapPending && net->lastSyncedSdiFtKind >= 0
                        && net->lastSyncedSdiFtKind != static_cast<s16>(fk))
                    {
                        ui::pages::ScenarioAuxMenuState* aux = ui::pages::scenarioAuxMenuState();
                        aux->sdiRoutine = 0u;
                        aux->sdiMatchupPreset = sdiMatchupPresetForFighterRoutine(fk, 0u);
                    }
                    net->sdiPresetSwapPending = false;
                    net->lastSyncedSdiFtKind = static_cast<s16>(fk);
                }
            }
        }
        applyConfigAndPercents(net->state, NULL);
        if (net->hasSavedEdgeguardTdi)
        {
            if (saved.preset == kScenarioEdgeguard && savedExt.edgeguardRole == kEgRoleOffense
                && net->savedEdgeguardTdi < cpu::kTdiCount)
            {
                main::settings().cpu.options.tdi = net->savedEdgeguardTdi;
            }
            net->hasSavedEdgeguardTdi = false;
        }
        syncScenarioGuards(net, net->state.activePreset);
        net->tcdActive = 0u;
        net->tcdLaunchApplied = 0u;
        memset(&net->tcdOut, 0, sizeof(net->tcdOut));
        scenarioLoadPerCharBests(net->state, net->state.activePreset,
                                 drills::sessionIn(main::services().settings()), drills::liveHumanGmKind());
        resetScenarioAndCpu(net);
        syncDebugBlock(NULL, NULL);
        TM_LOG("scenarios: restored preset %u after fighter swap\n", saved.preset);
    }

    bool scenarioPresetsWantsCpuPreempt()
    {
        if (s_net == NULL || s_net->swapSuspended) return false;
        u8 p = s_net->state.activePreset;
        return p >= kScenarioShieldPressure
               || (p == kScenarioEdgeguard && s_net->state.lastCfg.edgeguardRole == kEgRoleDefense)
               || (p == kScenarioTechchase && s_net->state.lastCfg.techchaseRole == kTcRoleDefense);
    }

    u8 scenarioPresetsCanonicalCpuGmKind()
    {
        if (s_net == NULL || s_net->state.activePreset == kScenarioOff)
        {
            return 0xFFu;
        }
        ScenarioConfig cfg;
        readMenuConfigInto(cfg);
        return scenarioCanonicalCpuGmKind(cfg);
    }

    const char* scenarioPresetsCanonicalCpuName()
    {
        return scenarioCanonicalCpuName(scenarioPresetsCanonicalCpuGmKind());
    }

    static int canonicalGmToFtKind(u8 gmKind)
    {
        static const u8 kMap[10][2] = {
            {0x07, 0x06}, {0x1B, 0x1A}, {0x20, 0x1E}, {0x2B, 0x2F}, {0x13, 0x11},
            {0x32, 0x27}, {0x15, 0x13}, {0x01, 0x01}, {0x16, 0x14}, {0x0F, 0x0E}
        };
        for (int i = 0; i < 10; i++)
        {
            if (kMap[i][0] == gmKind) return kMap[i][1];
        }
        return -1;
    }

    bool scenarioPresetsCpuMatchesCanonical()
    {
        u8 gmKind = scenarioPresetsCanonicalCpuGmKind();
        if (gmKind == 0xFFu)
        {
            return true;
        }
        int wantFt = canonicalGmToFtKind(gmKind);
        if (wantFt < 0)
        {
            return true;
        }
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        for (int i = 0; i < n; i++)
        {
            if (refs[i].cpu)
            {
                return game::fighterKind(refs[i].entryId, false) == wantFt;
            }
        }
        return false;
    }


#ifdef __MWERKS__
#pragma dont_inline on
#endif
    void scen_detail::clearTechchaseCustom(ScenarioNet* net, bool resetPosToGround)
    {
        if (net == NULL)
        {
            return;
        }
        if (net->tcPlaceMode == 1u && cpu::moveCpuActive())
        {
            cpu::moveCpuToggle();
        }
        net->tcPlaceMode = 0u;
        net->tcPlaceGuard = 0u;
        net->tcPrevButtons = 0u;
        net->state.techCustom.valid = false;
        net->tcCustomStage = NULL;
        if (resetPosToGround)
        {
            ui::pages::ScenarioMenuState* m = ui::pages::scenarioMenuState();
            if (m != NULL && m->techPosition == kTechPosCustom)
            {
                m->techPosition = 0u;
                net->state.lastCfg.techPosition = 0u;
            }
        }
    }

    bool scen_detail::pinTechchaseSpot(ScenarioNet* net, u8 whichSide)
    {
        if (net == NULL)
        {
            return false;
        }
        ui::pages::ScenarioMenuState* m = ui::pages::scenarioMenuState();
        if (m == NULL || (net->state.activePreset != kScenarioTechchase && m->preset != kScenarioTechchase)
            || ui::pages::techchaseDefMenuState()->role != kTcRoleOffense)
        {
            return false;
        }
        game::FighterRef hmnRef, cpuRef;
        if (!game::findFighter(false, hmnRef) || !game::findFighter(true, cpuRef))
        {
            return false;
        }
        game::FighterState hmnFs, cpuFs;
        if (!game::readState(hmnRef, hmnFs) || !game::readState(cpuRef, cpuFs))
        {
            return false;
        }
        StageGeometry geom;
        liveGeometry(geom, true, true);
        float hx = 0.0f, hy = 0.0f, cx = 0.0f, cy = 0.0f;
        if (!snapTechCustomAnchor(geom, hmnFs.x, hmnFs.y, hx, hy)
            || !snapTechCustomAnchor(geom, cpuFs.x, cpuFs.y, cx, cy))
        {
            return false;
        }
        const soModuleEnumeration* hm = game::fighterModules(hmnRef.fighter);
        float hlr = (hm != NULL && game::isRam(hm->m_postureModule)) ? hm->m_postureModule->getLr()
                                                                     : (cx >= hx ? 1.0f : -1.0f);
        TechCustomSpot& tc = net->state.techCustom;
        if (whichSide != 1u || !tc.valid)
        {
            tc.hmnX = hx;
            tc.hmnY = hy;
            tc.hmnLr = hlr < 0.0f ? -1.0f : 1.0f;
        }
        if (whichSide != 2u || !tc.valid)
        {
            tc.cpuX = cx;
            tc.cpuY = cy;
        }
        tc.valid = true;
        net->tcCustomStage = extraStage();
        if (net->tcPlaceMode == 1u && cpu::moveCpuActive())
        {
            cpu::moveCpuToggle();
        }
        net->tcPlaceMode = 0u;
        net->tcPlaceGuard = 0u;
        m->techPosition = kTechPosCustom;
        net->state.lastCfg.techPosition = kTechPosCustom;
        resetScenarioAndCpu(net);
        storage::notice(storage::kNoticeOk, "Techchase: Spot Pinned");
        return true;
    }

    void scen_detail::clearEdgeguardCustom(ScenarioNet* net)
    {
        if (net == NULL)
        {
            return;
        }
        net->state.egCustomHmn.valid = false;
        net->egCustomStage = NULL;
    }

    bool scen_detail::saveEdgeguardHmnSpot(ScenarioNet* net)
    {
        if (net == NULL)
        {
            return false;
        }
        ui::pages::ScenarioMenuState* m = ui::pages::scenarioMenuState();
        if (m == NULL || (net->state.activePreset != kScenarioEdgeguard && m->preset != kScenarioEdgeguard)
            || ui::pages::scenarioExtMenuState()->edgeguardRole != kEgRoleOffense)
        {
            return false;
        }
        game::FighterRef hmnRef;
        if (!game::findFighter(false, hmnRef))
        {
            return false;
        }
        game::FighterState hmnFs;
        if (!game::readState(hmnRef, hmnFs))
        {
            return false;
        }
        StageGeometry geom;
        liveGeometry(geom, true, true);
        const soModuleEnumeration* hm = game::fighterModules(hmnRef.fighter);
        float hlr = (hm != NULL && game::isRam(hm->m_postureModule)) ? hm->m_postureModule->getLr() : 1.0f;
        if (!captureEdgeguardCustomHmnSpot(geom, net->state.resolvedSide, hmnFs.x, hmnFs.y, hlr,
                                           net->state.egCustomHmn))
        {
            return false;
        }
        net->egCustomStage = extraStage();
        game::playMenuSound(game::kSoundConfirm);
        storage::notice(storage::kNoticeOk, "Edgeguard: Spot Saved");
        return true;
    }

    static void stepTechchasePosition(ScenarioNet* net, int delta)
    {
        ui::pages::ScenarioMenuState* m = ui::pages::scenarioMenuState();
        if ((net->state.activePreset != kScenarioTechchase && m->preset != kScenarioTechchase)
            || ui::pages::techchaseDefMenuState()->role != kTcRoleOffense)
        {
            return;
        }
        StageGeometry geom;
        liveGeometry(geom, true, true);
        StagePlatform sortedPlats[kMaxStagePlatforms];
        int nPlats = sortPlatformsLowestLeftToRight(geom, sortedPlats);
        u8 nextPos = stepTechPosition(m->techPosition, nPlats, delta);
        clearTechchaseCustom(net, false);
        m->techPosition = nextPos;
        net->state.lastCfg.techPosition = nextPos;
        resetScenarioAndCpu(net);
        if (nextPos == 0)
        {
            storage::notice(storage::kNoticeOk, "Techchase: Ground");
        }
        else
        {
            storage::notice(storage::kNoticeOk, "Techchase: Platform %u", static_cast<unsigned>(nextPos));
        }
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static void adjustScenarioSpacing(ScenarioNet* net, int delta)
    {
        if (net->state.activePreset == kScenarioSlideOff)
        {
            int step = delta > 0 ? 1 : -1;
            int next = static_cast<int>(net->spacingOffset) + step;
            if (next < -4) next = -4;
            else if (next > 5) next = 5;
            net->spacingOffset = static_cast<s8>(next);
            resetScenarioAndCpu(net);
            storage::notice(storage::kNoticeOk, "Edge Distance: %d", 9 + next);
            return;
        }
        int next = static_cast<int>(net->spacingOffset) + delta;
        if (next < -8) next = -8;
        else if (next > 12) next = 12;
        net->spacingOffset = static_cast<s8>(next);
        resetScenarioAndCpu(net);
        storage::notice(storage::kNoticeOk, "Spacing: %+d", next);
    }

    static void cycleShieldDropPlatform(ScenarioNet* net)
    {
        ScenarioState& s_state = net->state;
        ui::pages::ScenarioMenuState* m = ui::pages::scenarioMenuState();
        if (s_state.activePreset != kScenarioShieldDrop && m->preset != kScenarioShieldDrop)
        {
            return;
        }
        StageGeometry geom;
        liveGeometry(geom, true, true);
        int slotIdx[3];
        classifyPlatforms(geom, slotIdx);
        u8 cur = m->shieldDropPlat < 3 ? m->shieldDropPlat : s_state.resolvedPlatformSlot;
        int nextSlot = -1;
        for (int i = 1; i <= 3; i++)
        {
            int cand = (static_cast<int>(cur) + i) % 3;
            if (slotIdx[cand] >= 0)
            {
                nextSlot = cand;
                break;
            }
        }
        if (nextSlot < 0)
        {
            storage::notice(storage::kNoticeWarn, "No platforms on this stage");
            return;
        }
        m->shieldDropPlat = static_cast<u8>(nextSlot);
        s_state.lastCfg.shieldDropPlat = static_cast<u8>(nextSlot);
        resetScenarioAndCpu(net);
        storage::notice(storage::kNoticeOk, "Platform: %s", spStr(9 + nextSlot));
    }

    void scenarioPresetsCall(int call)
    {
        ScenarioNet* net = s_net;
        if (net == NULL)
        {
            return;
        }
        ScenarioState& s_state = net->state;
        bool wasRevival = net->revivalActive;
        if (call == main::kScenarioChanged || call == main::kScenarioResetNow || call == main::kScenarioSavestateSaving
            || call == main::kScenarioSavestateLoaded || call == main::kScenarioSettingsReset
            || call == main::kScenarioResetScenarioSettings)
        {
            int rmode = call == main::kScenarioSavestateSaving
                            ? kRestoreSaveOnly
                            : (call == main::kScenarioSavestateLoaded ? kRestoreUnconditional : kRestoreNormal);
            restoreRuntimeMods(rmode);
            if (call != main::kScenarioSavestateSaving) scenarioCpuStateReset(net->cpuState);
            if (call == main::kScenarioChanged || call == main::kScenarioSettingsReset
                || call == main::kScenarioResetScenarioSettings)
            {
                net->spacingOffset = 0;
                net->ledgetechWallWarnMask = 0u;
            }
        }
        if (call == main::kScenarioChanged)
        {
            if (net->swapSuspended)
            {
                return;
            }
#if !defined(TM_MODULE_EXTRA_SCEN)
            if (ui::pages::scenarioMenuState()->preset != kScenarioOff
                && (drillHudActiveId() != 0 || breakTargetsActive()))
            {
                drillHudDisable();
                if (drills::Session* sess = drills::sessionIn(main::services().settings()))
                {
                    sess->drill = drills::kDrillNone;
                    sess->drillRan = 0;
                }
            }
#endif
            applyConfigAndPercents(s_state, NULL);
            if (s_state.activePreset != kScenarioTechchase)
            {
                clearTechchaseCustom(net, false);
            }
            else if (ui::pages::scenarioMenuState()->techPosition == kTechPosCustom && !s_state.techCustom.valid)
            {
                pinTechchaseSpot(net, 0u);
            }
            if (s_state.activePreset != kScenarioEdgeguard)
            {
                clearEdgeguardCustom(net);
            }
            if (s_state.activePreset == kScenarioOff)
            {
                net->fromBootMenu = false;
            }
            syncScenarioGuards(net, s_state.activePreset);
            net->pendingRevivalExit = (s_state.activePreset == kScenarioOff && wasRevival);
        }
        else if (call == main::kScenarioResetNow)
        {
            if (net->swapSuspended)
            {
                return;
            }
            dismissLedgedashHud();
            resetComboCounterHud();
            requestScenarioManualReset(s_state);
        }
        else if (call == main::kScenarioSavestateLoaded)
        {
            scenarioTransientReset(s_state);
            s_state.techStreak = 0;
            s_state.scenarioStreak = 0;
            s_state.scenarioRepArmed = false;
            s_state.scenarioRepCleared = false;
            net->tcdActive = 0u;
            net->tcdLaunchApplied = 0u;
            memset(&net->tcdOut, 0, sizeof(net->tcdOut));
            stageGeomReset();
        }
        else if (call == main::kScenarioSettingsReset)
        {
            dismissLedgedashHud();
            resetComboCounterHud();
            clearTechchaseCustom(net, false);
            clearEdgeguardCustom(net);
            discardScenarioSnapshot(s_state);
            initScratchDefaults();
            net->fromBootMenu = false;
            // Discard Home Lab isolation snapshot BEFORE uninstalling curated guards
            // so resetLabSettings()'s freshly restored defaults are never overwritten.
            curatedIsolationDiscardRuntime();
            syncScenarioGuards(net, kScenarioOff);
        }
        else if (call == main::kScenarioCyclePlatform) cycleShieldDropPlatform(net);
        else if (call == main::kScenarioComboReposition) comboLabRepositionCpu();
        else if (call == main::kScenarioStepPosUp) stepTechchasePosition(net, 1);
        else if (call == main::kScenarioStepPosDown) stepTechchasePosition(net, -1);
        else if (call == main::kScenarioTechchasePinSpot)
        {
            pinTechchaseSpot(net, net->tcPlaceMode);
        }
        else if (call == main::kScenarioEdgeguardSaveSpot)
        {
            saveEdgeguardHmnSpot(net);
        }
        else if (call == main::kScenarioTechchaseMoveCpu)
        {
            if (s_state.activePreset == kScenarioTechchase
                && ui::pages::techchaseDefMenuState()->role == kTcRoleOffense)
            {
                if (!cpu::moveCpuActive()) cpu::moveCpuToggle();
                net->tcPlaceMode = 1u;
                net->tcPlaceGuard = 12u;
                net->tcPrevButtons = 0xFFFFFFFFu;
                game::FighterRef hmnRef;
                display::ViewerPad pad;
                int pPort = game::findFighter(false, hmnRef) ? extraHumanPort(hmnRef) : -1;
                bool isWii = (pPort >= 0 && display::inputViewerPad(pPort, pad) && pad.connected != 0
                              && pad.controllerType == game::kPadTypeWiimote);
                storage::notice(storage::kNoticeOk,
                                isWii ? "Move CPU - 2: Place  1: Cancel" : "Move CPU - A: Place  B: Cancel");
            }
        }
        else if (call == main::kScenarioTechchaseMoveHmn)
        {
            if (s_state.activePreset == kScenarioTechchase
                && ui::pages::techchaseDefMenuState()->role == kTcRoleOffense)
            {
                if (cpu::moveCpuActive()) cpu::moveCpuToggle();
                net->tcPlaceMode = 2u;
                net->tcPlaceGuard = 12u;
                net->tcPrevButtons = 0xFFFFFFFFu;
                game::FighterRef hmnRef;
                display::ViewerPad pad;
                int pPort = game::findFighter(false, hmnRef) ? extraHumanPort(hmnRef) : -1;
                bool isWii = (pPort >= 0 && display::inputViewerPad(pPort, pad) && pad.connected != 0
                              && pad.controllerType == game::kPadTypeWiimote);
                storage::notice(storage::kNoticeOk,
                                isWii ? "Move Player - 2: Place  1: Cancel" : "Move Player - A: Place  B: Cancel");
            }
        }
        else if (call == main::kScenarioSpacingCloser) adjustScenarioSpacing(net, -2);
        else if (call == main::kScenarioSpacingFarther) adjustScenarioSpacing(net, 2);
#if !defined(TM_MODULE_EXTRA_SCEN)
        else if (call == main::kScenarioPracticeChanged)
        {
            drillPracticeApplyMenu();
            if (ui::pages::practiceMenuState()->activeDrill == drills::kDrillItemTraining)
            {
                drillHudSyncItemConfig();
            }
            curatedMenuSyncDynamic();
        }
        else if (call == main::kScenarioStartFloatDjcDrill)
        {
            if (ui::pages::scenarioMenuState()->preset != ui::pages::kPresetOff
                || s_state.activePreset != kScenarioOff)
            {
                ui::pages::scenarioMenuState()->preset = ui::pages::kPresetOff;
                scenarioPresetsCall(main::kScenarioChanged);
            }
            drillHudStartDrill(static_cast<u8>(drills::kDrillFloatDjc));
        }
        else if (call == main::kScenarioStopDrill)
        {
            drillHudDisable();
            if (drills::Session* sess = drills::sessionIn(main::services().settings()))
            {
                sess->drill = drills::kDrillNone;
                sess->drillRan = 0;
            }
        }
#endif
        else if (call == main::kScenarioResetScenarioSettings)
        {
            clearTechchaseCustom(net, false);
            clearEdgeguardCustom(net);
            u8 cur = ui::pages::scenarioMenuState()->preset;
            if (cur != kScenarioOff && cur < kScenarioCount)
            {
                ui::resetDrillOsdSlot(main::settings(), drills::kDrillNone, cur);
                initScratchDefaults();
                ui::pages::scenarioMenuState()->preset = cur;
                s_state.sdiUserPctOverride = false;
                if (cur == kScenarioMultiHitSdi)
                {
                    game::FighterRef cpuRef;
                    int liveFt = game::findFighter(true, cpuRef) ? game::fighterKind(cpuRef.entryId, false) : -1;
                    if (liveFt >= 0)
                    {
                        ui::pages::ScenarioAuxMenuState* aux = ui::pages::scenarioAuxMenuState();
                        aux->sdiRoutine = 0u;
                        aux->sdiMatchupPreset = sdiMatchupPresetForFighterRoutine(liveFt, 0u);
                        net->lastSyncedSdiFtKind = static_cast<s16>(liveFt);
                    }
                    curatedMenuSyncDynamic();
                }
                resetComboCounterHud();
                ScenarioConfig cfg;
                readMenuConfigInto(cfg);
                reapplyActiveScenarioOverrides(s_state, cfg, main::settings());
                if (cur == kScenarioComboLab)
                {
                    main::Settings& s = main::settings();
                    s.comboTrainer.postHitstunEscape = main::kComboEscapeDodge;
                    s.comboTrainer.resetDelay = main::kComboDelay30;
                    s.comboTrainer.resetTarget = main::kComboResetBoth;
                }
                else if (cur == kScenarioEdgeguard)
                {
                    main::settings().cpu.options.tdi = cpu::kTdiSurvival;
                }
                applyConfigAndPercents(s_state, &cfg);
                applyBothPercents(true, true);
                resetScenarioAndCpu(net);
                storage::notice(storage::kNoticeOk, "Scenario settings reset");
            }
        }
#if !defined(TM_MODULE_EXTRA_SCEN)
        else if (call == main::kScenarioResetDrillSettings)
        {
            ui::pages::PracticeMenuState* pm = ui::pages::practiceMenuState();
            u8 cur = pm->activeDrill;
            if (cur != drills::kDrillNone)
            {
                ui::resetDrillOsdSlot(main::settings(), cur, ui::pages::kPresetOff);
                PracticeConfig defCfg;
                practiceConfigDefaults(defCfg);
                pm->mode = 0u;
                memcpy(&pm->psAttackMode, &defCfg.psAttackMode, 9);
                ui::menuScratch()[ui::kPsMoveScratchOffset] = defCfg.psMovement;
                ui::menuScratch()[ui::kLedgeStartScratchOffset] = defCfg.ledgeStartMode;
                drillPracticeApplyMenu();
                coreDrillEnginesRepReset();
                floatPsResetTransient();
                drillPracticeReset();
                if (cur == drills::kDrillItemTraining)
                {
                    memset(ui::pages::itemMenuState(), 0, sizeof(ui::pages::ItemMenuState));
                    ui::menuScratch()[ui::kItemFuseScratchOffset] = 0u;
                    drillHudSyncItemConfig();
                }
                storage::notice(storage::kNoticeOk, "Drill settings reset");
            }
        }
#endif
        else if (call == main::kScenarioSwapCanonicalCpu)
        {
            if (s_state.activePreset == kScenarioMultiHitSdi
                || ui::pages::scenarioMenuState()->preset == kScenarioMultiHitSdi)
            {
                u8 pIdx = ui::pages::scenarioAuxMenuState()->sdiMatchupPreset;
                const SdiMatchupPresetDesc* pd = sdiMatchupPresetAt(pIdx);
                if (pd != NULL)
                {
                    game::FighterRef cpuRef;
                    int liveFt = game::findFighter(true, cpuRef) ? game::fighterKind(cpuRef.entryId, false) : -1;
                    if (liveFt == static_cast<int>(pd->ftKind))
                    {
                        s_state.liveCpuFtKind = static_cast<s16>(liveFt);
                        net->lastSyncedSdiFtKind = static_cast<s16>(liveFt);
                        net->sdiPresetSwapPending = false;
                        lab::resetMenuState();
                        lab::closeMenu();
                        applyConfigAndPercents(s_state, NULL);
                        curatedMenuSyncDynamic();
                        resetScenarioAndCpu(net);
                        storage::notice(storage::kNoticeOk, "SDI: %s", pd->label);
                    }
                    else
                    {
                        net->sdiPresetSwapPending = true;
                        if (fighterSwapRequestCpu(pd->gmKind, true))
                        {
                            lab::resetMenuState();
                        }
                        else
                        {
                            net->sdiPresetSwapPending = false;
                            if (liveFt >= 0)
                            {
                                ui::pages::ScenarioAuxMenuState* aux = ui::pages::scenarioAuxMenuState();
                                aux->sdiRoutine = 0u;
                                aux->sdiMatchupPreset = sdiMatchupPresetForFighterRoutine(liveFt, 0u);
                                curatedMenuSyncSdiForFighter(liveFt);
                            }
                        }
                    }
                }
            }
            else
            {
                u8 target = scenarioPresetsCanonicalCpuGmKind();
                if (target != 0xFFu)
                {
                    fighterSwapRequestCpu(target, true);
                }
            }
        }
        syncDebugBlock(NULL, NULL);
    }

    int scenarioPresetsEdgeguardSide()
    {
        if (s_net == NULL || s_net->state.activePreset != kScenarioEdgeguard)
        {
            return kScenarioSideRandom;
        }
        ScenarioConfig cfg;
        readMenuConfigInto(cfg);
        if (cfg.side == kScenarioSideAlternate)
        {
            return static_cast<int>(s_net->state.resolvedSide);
        }
        return cfg.side < kScenarioSideCount ? static_cast<int>(cfg.side) : static_cast<int>(kScenarioSideRandom);
    }

    bool scenarioPresetsEdgeguardResetOnLedge()
    {
        if (s_net == NULL || s_net->state.activePreset != kScenarioEdgeguard)
        {
            return true;
        }
        return ui::pages::scenarioMenuState()->edgeguardReset == kEgResetLedgeGrab;
    }

}
}

#include "extra/scenario_presets_core.inl"
#include "extra/scenario_presets_step.inl"
#include "extra/scenario_presets_cpu.inl"
#include "extra/scenario_presets_frame.inl"
#include "extra/scenario_presets_draw.inl"
