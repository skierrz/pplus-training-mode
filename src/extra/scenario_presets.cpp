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

#include "extra/btt_menu.h"
#include "extra/combo_break_rush.h"
#include "extra/combo_trainer.h"
#include "extra/curated_isolation.h"
#include "extra/curated_isolation_core.h"
#include "extra/drill_core_engines.h"
#include "extra/drill_hover_ps_engines.h"
#include "extra/drill_hud.h"
#include "extra/drill_pplus_tech_engines.h"
#include "extra/drill_practice_driver.h"
#include "extra/fighter_mechanics.h"
#include "extra/fighter_swap.h"
#include "extra/hud_draw.h"
#include "extra/net_alloc.h"
#include "extra/pplus_recovery.h"
#include "extra/scenario_presets_core.h"
#include "extra/stage_geom.h"
#include "main/cpu/driver.h"
#include "main/cpu/options.h"
#include "main/cpu/view.h"
#include "main/extra.h"
#include "main/game/body.h"
#include "main/game/fighters.h"
#include "main/game/freeze.h"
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
#include "main/ui/suggested_osds.h"
#include "shared/drill_session.h"
#include "shared/game/frame.h"
#include "shared/game/mem.h"
#include "shared/log.h"
#include "shared/per_char_bests.h"
#include "shared/telemetry.h"
#include "shared/version.h"

namespace tm {
namespace extra {
    TM_STATIC_ASSERT(kScenarioCount == ui::pages::kPresetFloorhug + 1, tm_scen_enum_matches_pages);
    TM_STATIC_ASSERT(offsetof(ScenarioConfig, spacingOffset) == sizeof(ui::pages::ScenarioMenuState),
                     tm_scen_cfg_menu_prefix_match);

    enum {
#if TM_TEST_TELEMETRY
        kScenarioDebugMagic = 0x544D5343, // "TMSC"
#endif
        kHitstunBasicId = 0x10000038,     // LA-Basic[0x38] hitstun
        kLaBitRebirthDesc = 0x12000001,   // LA-Bit[1]: Rebirth descending
        kLaBitRebirthNoInv = 0x12000023,  // LA-Bit[35]: skip Rebirth lift & exit invuln
        kRaBasicRebirthWait = 0x20000002, // RA-Basic[2]: Rebirth wait timer
        kRaBasicRebirthEf = 0x20000003,   // RA-Basic[3]: EfID 0x62 revival platform handle
        kRaFloatRebirthX0 = 0x21000004,   // RA-Float[4..7]: Rebirth Bezier start/end coords
        kRaBitRebirthDone = 0x22000010,   // RA-Bit[16]: Rebirth descent finished
        kKineticListOff = 0x14,           // soKineticModule -> energy list (cpu/view.cpp)
        kDamageEnergySlot = 0x4C,         // damage kinetic energy slot (cpu/view.cpp)
        kEnergySpeedOff = 0x08            // Vec2f speed inside energy
    };

#if TM_TEST_TELEMETRY
    // Compact RAM-inspectable telemetry block for live Dolphin tests.
    struct ScenarioDebugBlock {
        u32 magic;                // +0x00: kScenarioDebugMagic
        u32 frame;                // +0x04
        u32 scratchAddr;          // +0x08: ScenarioMenuState in ui::menuScratch()
        u32 resetCount;           // +0x0C
        u32 completionCount;      // +0x10
        u32 sdiHitCount;          // +0x14
        u32 sdiHitlagFrames;      // +0x18
        u32 grabEscapeFrames;     // +0x1C
        u32 shieldHitCount;       // +0x20
        float hmnSpawnX;          // +0x24
        float hmnSpawnY;          // +0x28
        float cpuSpawnX;          // +0x2C
        float cpuSpawnY;          // +0x30
        float sdiDispX;           // +0x34
        float sdiDispY;           // +0x38
        u8 activePreset;          // +0x3C
        u8 hasPlatform;           // +0x3D
        u8 snapshotActive;        // +0x3E
        u8 sdiEscaped;            // +0x3F
        u8 lastCorrectWritten[2]; // +0x40..0x41 (0=HMN, 1=CPU)
        u8 observedCorrect[2];    // +0x42..0x43 (0=HMN, 1=CPU)
        u8 restorePending[2];     // +0x44..0x45
        u8 sawShieldDrop;         // +0x46
        u8 sawWallTech;           // +0x47
        u8 sawSlideOff;           // +0x48
        u8 sawGrabEscape;         // +0x49
        u8 autoReset;             // +0x4A
        u8 side;                  // +0x4B
        u8 multiHitMove;          // +0x4C
        u8 resolvedMultiHit;      // +0x4D
        u8 resolvedPlatformSlot;  // +0x4E
        u8 resolvedLedgetechAtk;  // +0x4F
    };
    TM_STATIC_ASSERT(sizeof(ScenarioDebugBlock) == 0x50, tm_scenario_debug_block_size);
#endif

    struct ScenarioNet {
        ScenarioState state;
        ScenarioCpuState cpuState;
        ScenarioStepInput scratchIn;
        ScenarioStepAction scratchAct;
#if TM_TEST_TELEMETRY
        ScenarioDebugBlock debug;
#endif
        u8 sdSameXFrames;
        s8 sdLastXSign;
        u8 sdInGuard;
        u8 sdFromDash;
        u8 sdGuardFrames;
        s16 sdPrevStatus;
        bool revivalActive;
        s8 revivalPlayer;
        bool cpuMotionFrozen;
        bool cpuKineticFrozen;
        u8 cpuHoldActiveFrames;
        u8 nanaHiddenMask;
        float cpuFreezeX;
        float cpuFreezeY;
        bool slidePassDisabled;
        bool dropIntangActive;
        bool ledgetechWallWarned;
        bool pendingRevivalExit;
        u8 pendingDownWaitMask;
        bool fromBootMenu;
        u8 techFlashFrames;
        s8 spacingOffset;
        u8 prevHintPreset;
        u8 prevHintRole;
        u16 shortcutHintTimer;
        u32 hintArmResetCount;
        u32 hintArmCompletions;
    };

    static ScenarioNet* s_net = NULL;
    static s8 s_placedPlayer[2] = {-1, -1};
    static bool s_wasPaused = false;
    static bool s_resumeFromPause = false;

    TM_STATIC_ASSERT(sizeof(ui::pages::ScenarioMenuState) == 35, tm_scenario_menu_state_size);

    static void readMenuConfigInto(ScenarioConfig& out)
    {
        const ui::pages::ScenarioMenuState* m = ui::pages::scenarioMenuState();
        const ui::pages::ScenarioExtMenuState* e = ui::pages::scenarioExtMenuState();
        ScenarioConfig raw;
        memset(&raw, 0, sizeof(raw));
        memcpy(&raw, m, sizeof(*m));
        raw.spacingOffset = s_net != NULL ? s_net->spacingOffset : 0;
        memcpy(&raw.leniency, e, sizeof(*e));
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
            kLtAtkDsmash,        // ledgetechAttack
            kSdPlatLeft,         // shieldDropPlat
            kSdSpaceRandom,      // shieldDropSpacing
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
            kEgResetStageSafe    // edgeguardReset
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
            0                           // grabMixup
        };
        memcpy(ui::pages::scenarioMenuState(), &kDef, sizeof(kDef));
        memcpy(ui::pages::scenarioExtMenuState(), &kExtDef, sizeof(kExtDef));
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

#if TM_TEST_TELEMETRY
    static void syncDebugBlock(Fighter* hmn, Fighter* cpu)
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
        s_debug.sdiHitCount = s_state.sdiHitCount;
        s_debug.sdiHitlagFrames = s_state.sdiHitlagFrames;
        s_debug.grabEscapeFrames = s_state.grabEscapeFrames;
        s_debug.shieldHitCount = s_state.shieldHitCount;
        memcpy(&s_debug.hmnSpawnX, &s_state.hmnSpawnX, 4 * sizeof(float));
        s_debug.sdiDispX = s_state.sdiDispX;
        s_debug.sdiDispY = s_state.sdiDispY;
        s_debug.activePreset = s_state.activePreset;
        s_debug.hasPlatform = static_cast<u8>(s_state.hasPlatform);
        s_debug.snapshotActive = static_cast<u8>(s_state.snapshotActive);
        s_debug.sdiEscaped = static_cast<u8>(s_state.sdiEscaped);
        s_debug.lastCorrectWritten[0] = s_state.lastCorrectWritten[0];
        s_debug.lastCorrectWritten[1] = s_state.lastCorrectWritten[1];
        int hObs = hmn != NULL ? getFighterCorrect(hmn) : -1;
        int cObs = cpu != NULL ? getFighterCorrect(cpu) : -1;
        s_debug.observedCorrect[0] = hObs >= 0 ? static_cast<u8>(hObs) : 0xFF;
        s_debug.observedCorrect[1] = cObs >= 0 ? static_cast<u8>(cObs) : 0xFF;
        s_debug.restorePending[0] = static_cast<u8>(s_state.restoreCorrect[0]);
        s_debug.restorePending[1] = static_cast<u8>(s_state.restoreCorrect[1]);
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
    static inline void syncDebugBlock(Fighter*, Fighter*) {}
#endif

    static bool findPlayerRef(const game::FighterRef* refs, int n, int playerNo, game::FighterRef& out)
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
    static void applyBothPercents(bool hmn, bool cpu)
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

    static void resetComboCounterHud()
    {
        ui::menuScratch()[ui::kComboResetScratchOffset]++;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static void resetSdTrack(ScenarioNet* net)
    {
        net->sdSameXFrames = 0;
        net->sdLastXSign = 0;
        net->sdInGuard = 0;
        net->sdFromDash = 0;
        net->sdGuardFrames = 0;
        net->sdPrevStatus = -1;
    }

    static void resetScenarioAndCpu(ScenarioNet* net)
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
        scenarioPresetsCall(main::kScenarioResetScenarioSettings);
        main::Settings& s = main::settings();
        u8 savedWolf = s.stageOptions.wolfFlashGuide;
        u8 savedLedge = s.stageOptions.ledgeGrabBox;
        memset(&s.stageOptions, 0, sizeof(s.stageOptions));
        s.stageOptions.wolfFlashGuide = savedWolf;
        s.stageOptions.ledgeGrabBox = savedLedge;
        curatedIsolationResetLayer2(s);
        if (cur == kScenarioComboLab)
        {
            s.general.comboCounter = 1;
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

    static void syncScenarioGuards(const ScenarioNet* net, u8 preset)
    {
        if (bttMenuInstalled() || drillHudActiveId() != 0)
        {
            return;
        }
        if (preset == kScenarioOff)
        {
            if (curatedMenuActiveMode() >= kCurModeComboLab)
            {
                bool was = curatedMenuUninstall();
                curatedIsolationExitRuntime();
                if (was)
                {
                    lab::resetMenuState();
                }
            }
            curatedGuardSet(false, false, false);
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
                    curatedIsolationEnterRuntime(allow);
                    if (curatedMenuSanitizesCpuOnInit(cm))
                    {
                        main::Settings& s = main::settings();
                        u8 savedTechOsd = s.cpu.options.techTrackerOsd;
                        memset(&s.cpu, 0, sizeof(s.cpu));
                        s.cpu.options.techTrackerOsd = savedTechOsd;
                        for (int i = 0; i < 4; i++)
                        {
                            s.cpu.options.techChance[i] = 25;
                            s.cpu.options.getupChance[i] = 25;
                        }
                        memset(&s.techInvis, 0, sizeof(s.techInvis));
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
            else
            {
                curatedGuardSet(true, true, false);
            }
        }
    }

    void scenarioPresetsAttach()
    {
        freeNetPtr(s_net);
        ScenarioNet* net = allocNetArray<ScenarioNet>(1);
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
        drills::Session* sess = drills::sessionIn(main::services().settings());
        u8 armedPreset = kScenarioOff;
        if (sess != NULL)
        {
            u8 rawPending = sess->pendingScenario;
            u8 p = static_cast<u8>(rawPending & 0x7Fu);
            bool altRole = (rawPending & 0x80u) != 0u;
            if (p >= kScenarioComboLab && p < kScenarioCount)
            {
                sess->pendingScenario = 0;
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
        }
        syncScenarioGuards(net, armedPreset);
        scenarioLoadPerCharBests(net->state, armedPreset, sess, drills::liveHumanGmKind());
        syncDebugBlock(NULL, NULL);
#if TM_TEST_TELEMETRY
        TM_LOG("scenarios: debug block %08x\n", &net->debug);
#endif
    }

    static Fighter* pairFighter(const game::FighterRef& ref, int idx)
    {
        return idx == 0 ? ref.fighter : ((ref.partner != NULL && ref.partner != ref.fighter) ? ref.partner : NULL);
    }

    static void clearRevivalFlags(Fighter* f, bool killEffect)
    {
        const soModuleEnumeration* m = game::fighterModules(f);
        if (m == NULL)
        {
            return;
        }
        if (game::isRam(m->m_workManageModule))
        {
            if (killEffect)
            {
                int handle = m->m_workManageModule->getInt(kRaBasicRebirthEf);
                if (handle != 0 && game::isRam(m->m_effectModule))
                {
                    m->m_effectModule->kill(handle, true, true);
                    m->m_workManageModule->setInt(0, kRaBasicRebirthEf);
                }
            }
            m->m_workManageModule->offFlag(kLaBitRebirthNoInv);
        }
        if (game::isRam(m->m_cameraModule))
        {
            m->m_cameraModule->setWhole(true);
        }
    }

    static void forceStatus(Fighter* f, int status)
    {
        const soModuleEnumeration* m = game::fighterModules(f);
        if (m != NULL && game::isRam(m->m_statusModule) && game::isRam(f->m_moduleAccesser))
        {
            m->m_statusModule->changeStatusForce(status, f->m_moduleAccesser);
        }
    }

    static void setTechFlashTint(Fighter* f, bool on)
    {
        const soModuleEnumeration* m = game::fighterModules(f);
        if (m != NULL && game::isRam(m->m_colorBlendModule))
        {
            static const GXColor kPale = {220, 238, 255, 165};
            static const GXColor kZero = {0, 0, 0, 0};
            m->m_colorBlendModule->setSubColor(on ? kPale : kZero, on ? 1 : 0);
        }
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static bool setPartnerStandby(const game::FighterRef& ref, bool hide)
    {
        Fighter* nana = pairFighter(ref, 1);
        const soModuleEnumeration* m = nana != NULL ? game::fighterModules(nana) : NULL;
        if (m == NULL)
        {
            return false;
        }
        if (hide)
        {
            forceStatus(nana, game::kStatusStandby);
            if (game::isRam(m->m_visibilityModule)) m->m_visibilityModule->setWhole(0);
            if (game::isRam(m->m_cameraModule)) m->m_cameraModule->setEnableCamera(false, -1);
            if (game::isRam(m->m_collisionHitModule))
            {
                m->m_collisionHitModule->setXluGlobal(0);
                m->m_collisionHitModule->setCheckCatch(false, 0);
            }
        }
        else
        {
            if (game::isRam(m->m_visibilityModule)) m->m_visibilityModule->setWhole(1);
            if (game::isRam(m->m_cameraModule)) m->m_cameraModule->setEnableCamera(true, -1);
            if (game::isRam(m->m_collisionHitModule))
            {
                m->m_collisionHitModule->cancelXluGlobal(0);
                m->m_collisionHitModule->resetStatusGlobal(0);
                m->m_collisionHitModule->setCheckCatch(true, 0);
            }
            if (game::fighterStatus(m) == game::kStatusStandby)
            {
                forceStatus(nana, game::kStatusWait);
            }
        }
        return true;
    }

    enum RestoreRuntimeMode {
        kRestoreSaveOnly = 0,     // strip only transient savestate hazards (preserve live revival/drop)
        kRestoreNormal = 1,       // full reset of active runtime mods
        kRestoreUnconditional = 2 // unconditional restore after savestate load / detach
    };

    static void restoreRuntimeMods(int mode = kRestoreNormal)
    {
        ScenarioNet* net = s_net;
        if (net == NULL)
        {
            return;
        }
        bool saveOnly = mode == kRestoreSaveOnly;
        bool unconditional = mode == kRestoreUnconditional;
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        for (int i = 0; i < n; i++)
        {
            const soModuleEnumeration* m = game::fighterModules(refs[i].fighter);
            if (m == NULL)
            {
                continue;
            }
            if (!saveOnly && (net->nanaHiddenMask != 0u || unconditional))
            {
                setPartnerStandby(refs[i], false);
            }
            if (!saveOnly && !refs[i].cpu && (net->revivalActive || unconditional))
            {
                clearRevivalFlags(refs[i].fighter, net->revivalActive);
            }
            if (refs[i].cpu)
            {
                if (game::isRam(m->m_motionModule)
                    && (net->cpuMotionFrozen
                        || (unconditional && cpu::g_freezeCpuLabel[0] == 0 && m->m_motionModule->getRate() == 0.0f)))
                {
                    m->m_motionModule->setRate(1.0f);
                }
                if (game::isRam(m->m_kineticModule) && (net->cpuKineticFrozen || unconditional))
                {
                    m->m_kineticModule->resumeEnergyAll();
                }
                if ((net->slidePassDisabled || unconditional) && game::isRam(m->m_groundModule))
                {
                    m->m_groundModule->setPassableCheck(true, 0);
                }
                if (net->techFlashFrames > 0)
                {
                    setTechFlashTint(refs[i].fighter, false);
                }
                if (!saveOnly && net->dropIntangActive)
                {
                    clearWarpIntang(refs[i]);
                }
            }
        }
        if (!saveOnly)
        {
            net->revivalActive = false;
            net->revivalPlayer = -1;
            net->dropIntangActive = false;
            net->nanaHiddenMask = 0u;
            fighterMechanicsForceCpuLucasOffenseUp(false);
        }
        net->cpuMotionFrozen = false;
        net->cpuKineticFrozen = false;
        net->slidePassDisabled = false;
        net->techFlashFrames = 0;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static bool fighterHasActiveHitbox(Fighter* f)
    {
        const soModuleEnumeration* m = game::fighterModules(f);
        if (m == NULL || !game::isRam(m->m_collisionAttackModule))
        {
            return false;
        }
        u32 parts = m->m_collisionAttackModule->getPartSize();
        if (parts > 16)
        {
            parts = 16;
        }
        for (u32 i = 0; i < parts; i++)
        {
            if (m->m_collisionAttackModule->isAttack(i, false))
            {
                return true;
            }
        }
        return false;
    }

    static void placeOnRevivalPlatform(ScenarioNet* net, const game::FighterRef& ref, float x, float y, bool setNoclip,
                                       float lr, float dmg, bool spendDj)
    {
        clearRevivalFlags(ref.fighter, true);
        warpAirClean(ref, x, y, true, dmg, lr, true, spendDj);
        const soModuleEnumeration* m = game::fighterModules(ref.fighter);
        if (m == NULL || !game::isRam(m->m_statusModule) || !game::isRam(m->m_workManageModule)
            || !game::isRam(ref.fighter->m_moduleAccesser))
        {
            return;
        }
        // Clear LA-Bit[35] before entering Rebirth so Brawl spawns the revival
        // platform effect (EfID 0x62), restore camera tracking (setWhole(true)),
        // cancel descent, hold wait timer, and set LA-Bit[35] to suppress exit invuln.
        soWorkManageModule* wm = m->m_workManageModule;
        wm->offFlag(kLaBitRebirthNoInv);
        forceStatus(ref.fighter, game::kStatusRebirth);
        if (game::isRam(m->m_cameraModule))
        {
            m->m_cameraModule->setWhole(true);
        }
        wm->onFlag(kRaBitRebirthDone);
        wm->offFlag(kLaBitRebirthDesc);
        wm->onFlag(kLaBitRebirthNoInv);
        wm->setInt(0, kRaBasicRebirthWait);
        wm->setFloat(x, kRaFloatRebirthX0);
        wm->setFloat(y, kRaFloatRebirthX0 + 1);
        wm->setFloat(x, kRaFloatRebirthX0 + 2);
        wm->setFloat(y, kRaFloatRebirthX0 + 3);
        Vec3f pos(x, y, 0.0f);
        if (game::isRam(m->m_postureModule))
        {
            // Rebirth::initStatus moved pos/prevPos to the stage respawn point;
            // re-initialize both pos and prevPos here so next frame has zero delta jump.
            m->m_postureModule->initPos(&pos);
            m->m_postureModule->setLr(lr);
            m->m_postureModule->updateRotYLr();
        }
        cpu::placeAt(ref.fighter, x, y);
        int efHandle = wm->getInt(kRaBasicRebirthEf);
        if (efHandle != 0 && game::isRam(m->m_effectModule))
        {
            m->m_effectModule->setPos(efHandle, &pos);
        }
        if (game::isRam(m->m_groundModule))
        {
            m->m_groundModule->setCorrect(
                setNoclip ? soGroundShapeImpl::Correct_None : soGroundShapeImpl::Correct_Air, 0);
        }
        clearWarpIntang(ref);
        net->revivalActive = true;
        net->revivalPlayer = static_cast<s8>(ref.playerNo);
    }

    static void applyEdgeguardLaunch(const game::FighterRef& ref, const StageGeometry& geom, u8 strengthMode,
                                     int sideChoice, u32& rng, bool setNoclip, float damage)
    {
        bool leftSide = sideChoice < 2 ? (sideChoice == kScenarioSideLeft) : ((geomNextRng(rng) & 1u) != 0);
        const LedgeInfo& ledge = leftSide ? geom.leftLedge : geom.rightLedge;
        float outward = leftSide ? -1.0f : 1.0f;
        EdgeguardLaunchParams lp;
        computeEdgeguardLaunch(strengthMode, ledge, outward, rng, lp);
        clampEdgeguardLaunchToBlast(geom, outward, lp);

        warpAirClean(ref, lp.startX, lp.startY, setNoclip, damage, -outward, true, false);

        const soModuleEnumeration* m = game::fighterModules(ref.fighter);
        if (m != NULL && game::isRam(m->m_statusModule) && game::isRam(m->m_workManageModule)
            && game::isRam(ref.fighter->m_moduleAccesser))
        {
            if (game::isRam(m->m_damageModule))
            {
                soDamageLog* log = m->m_damageModule->getDamageLog();
                if (game::isRam(log))
                {
                    memset(log, 0, sizeof(*log));
                    log->m_height = 1;
                    log->m_isDamageAir = true;
                    log->m_reaction = lp.speed * 30.0f;
                    log->m_level = soDamage::Level_Fly;
                    log->m_speed.m_x = lp.kbX;
                    log->m_speed.m_y = lp.kbY;
                    log->m_angle = lp.angleDeg;
                    log->m_lr = -outward;
                    log->m_frame = i2f(lp.hitstun);
                    log->m_hitStopFrame = static_cast<u32>(lp.hitlag);
                }
            }
            m->m_workManageModule->setInt(lp.hitstun, kHitstunBasicId);
            forceStatus(ref.fighter, game::kStatusDamageFly);
            // Write knockback speed directly into Brawl's damage kinetic energy.
            if (game::isRam(m->m_kineticModule))
            {
                u32 list = game::wordAt(m->m_kineticModule, kKineticListOff);
                if (game::isRam(reinterpret_cast<void*>(list)))
                {
                    u32 energy = game::wordAt(reinterpret_cast<void*>(list), kDamageEnergySlot);
                    if (game::isRam(reinterpret_cast<void*>(energy)))
                    {
                        float* spd = reinterpret_cast<float*>(energy + kEnergySpeedOff);
                        spd[0] = lp.kbX;
                        spd[1] = lp.kbY;
                    }
                }
            }
            if (game::isRam(m->m_stopModule))
            {
                m->m_stopModule->setHitStopFrame(lp.hitlag, false);
            }
        }
        // Reset CPU Brain AFTER launch so havePrev == false suppresses launch-hitlag DI,
        // while P1 follow-ups still get full Survival DI.
        cpu::optionsResetSlot(ref.playerNo);
    }

#pragma dont_inline on
    static void setXlu(const soModuleEnumeration* m, int frames)
    {
        if (game::isRam(m->m_collisionHitModule))
        {
            m->m_collisionHitModule->setXluFrameGlobal(frames, 0);
        }
    }
#pragma dont_inline reset

    static void setMotionFrozen(ScenarioNet* net, Fighter* cpuFighter, const soModuleEnumeration* cm, bool freezeMotion,
                                bool hoverAir)
    {
        if (net->cpuMotionFrozen != freezeMotion && game::isRam(cm->m_motionModule))
        {
            cm->m_motionModule->setRate(freezeMotion ? 0.0f : 1.0f);
            net->cpuMotionFrozen = freezeMotion;
        }
        if (hoverAir)
        {
            if (!net->cpuKineticFrozen && game::isRam(cm->m_kineticModule))
            {
                if (game::isRam(cm->m_postureModule))
                {
                    Vec3f p = cm->m_postureModule->getPos();
                    net->cpuFreezeX = p.m_x;
                    net->cpuFreezeY = p.m_y;
                }
                cm->m_kineticModule->clearSpeedAll();
                cm->m_kineticModule->suspendEnergyAll();
                net->cpuKineticFrozen = true;
            }
            if (net->cpuKineticFrozen && cpuFighter != NULL)
            {
                cpu::placeAt(cpuFighter, net->cpuFreezeX, net->cpuFreezeY);
            }
        }
        else if (net->cpuKineticFrozen)
        {
            if (game::isRam(cm->m_kineticModule))
            {
                cm->m_kineticModule->resumeEnergyAll();
            }
            net->cpuKineticFrozen = false;
        }
    }

    static void setSlideNoPass(ScenarioNet* net, const soModuleEnumeration* cm, bool noPass)
    {
        if (net->slidePassDisabled != noPass && game::isRam(cm->m_groundModule))
        {
            cm->m_groundModule->setPassableCheck(!noPass, 0);
            net->slidePassDisabled = noPass;
        }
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
            freeNetPtr(s_net);
        }
        resetPlacedGlobals();
    }

    static void applyConfigAndPercents(ScenarioState& st, const ScenarioConfig* optCfg)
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
                              || (prevPreset == kScenarioGrabEscape && st.activePreset != kScenarioGrabEscape),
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
        if (s_state.restoreCorrect[0] || s_state.restoreCorrect[1])
        {
            game::FighterRef refs[game::kMaxFighters];
            int n = game::listFighters(refs, game::kMaxFighters);
            for (int slot = 0; slot < 2; slot++)
            {
                if (!s_state.restoreCorrect[slot])
                {
                    continue;
                }
                game::FighterRef target;
                if (s_placedPlayer[slot] >= 0 && findPlayerRef(refs, n, s_placedPlayer[slot], target))
                {
                    setFighterCorrect(target, s_state.restoreCorrectKind[slot]);
                }
            }
        }
        m->preset = kScenarioOff;
        applyConfigAndPercents(s_state, NULL);
        scenarioTransientReset(s_state);
        scenarioCpuStateReset(s_cpuState);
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
        if (net == NULL || saved.preset == kScenarioOff || saved.preset >= kScenarioCount)
        {
            return;
        }
        memcpy(ui::pages::scenarioMenuState(), &saved, sizeof(saved));
        memcpy(ui::pages::scenarioExtMenuState(), &savedExt, sizeof(savedExt));
        applyConfigAndPercents(net->state, NULL);
        scenarioLoadPerCharBests(net->state, net->state.activePreset,
                                 drills::sessionIn(main::services().settings()), drills::liveHumanGmKind());
        resetScenarioAndCpu(net);
        syncDebugBlock(NULL, NULL);
        TM_LOG("scenarios: restored preset %u after fighter swap\n", saved.preset);
    }

    bool scenarioPresetsWantsCpuPreempt()
    {
        return s_net != NULL && s_net->state.activePreset >= kScenarioShieldPressure;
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

    void scenarioPresetsOnRender(const game::MatchState& match)
    {
        if (s_net == NULL || !match.running || game::trainingEnding())
        {
            s_wasPaused = false;
            s_resumeFromPause = false;
            return;
        }
        if (s_wasPaused && !match.paused && s_net->state.activePreset != kScenarioOff)
        {
            s_resumeFromPause = true;
        }
        s_wasPaused = match.paused;
    }

    bool scenarioPresetsWantsTopBand(const game::MatchState& match)
    {
        return s_net != NULL && match.running && !match.paused && scenarioHasTopBand(s_net->state.activePreset);
    }

    bool scenarioPresetsWantsDraw(const game::MatchState& match)
    {
        if (s_net == NULL || !match.running || match.paused)
        {
            return false;
        }
        u8 preset = s_net->state.activePreset;
        if (preset == kScenarioOff)
        {
            return false;
        }
        return scenarioHasStatPlate(preset) || s_net->shortcutHintTimer > 0 || preset != s_net->prevHintPreset;
    }

    bool scenarioPresetsWants3dDraw()
    {
        return s_net != NULL && s_net->state.activePreset == kScenarioSlideOff && s_net->state.hasPlatform;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    void scenarioPresetsDraw3d(const game::MatchState& match)
    {
        if (!match.running || !match.training || match.paused || lab::menuOpen() || !scenarioPresetsWants3dDraw())
        {
            return;
        }
        const ScenarioState& st = s_net->state;
        gfCameraManager* cam = beginWorld3dPass();
        if (cam == NULL)
        {
            return;
        }
        u32 ph = game::frameCounter() & 63u;
        u32 tri = ph < 32u ? ph : (63u - ph);
        u32 aFill = 155u + (tri * 75u) / 31u;
        u32 aLine = 215u + (tri * 40u) / 31u;
        gfx::Rgba fillCol = 0x48E8FF00u | (aFill & 0xFFu);
        gfx::Rgba outCol = 0xC4F8FF00u | (aLine & 0xFFu);

        float dir = st.slideOutDir >= 0.0f ? 1.0f : -1.0f;
        float edgeX = st.slideTargetEdgeX;
        float y = st.slideTargetPlatY + 2.6f;
        float xTail = edgeX - dir * 2.2f;
        float xNeck = edgeX + dir * 2.8f;
        float xTip = edgeX + dir * 5.8f;
        float qx0 = xTail < xNeck ? xTail : xNeck;
        float qx1 = xTail < xNeck ? xNeck : xTail;

        GXBegin(GX_QUADS, GX_VTXFMT1, 4);
        emitQuad3d(qx0, qx1, y + 0.65f, y - 0.65f, fillCol, fillCol);
        GXEnd();

        GXBegin(GX_TRIANGLES, GX_VTXFMT1, 3);
        gfx::vertex(xNeck, y + 2.0f, fillCol);
        gfx::vertex(xTip, y, fillCol);
        gfx::vertex(xNeck, y - 2.0f, fillCol);
        GXEnd();

        const float pts[8][2] = {
            {xTail, y + 0.65f}, {xNeck, y + 0.65f}, {xNeck, y + 2.0f}, {xTip, y},
            {xNeck, y - 2.0f},  {xNeck, y - 0.65f}, {xTail, y - 0.65f}, {xTail, y + 0.65f}
        };
        gfx::lineBegin(GX_LINESTRIP, 8, 14);
        for (int i = 0; i < 8; i++) gfx::vertex(pts[i][0], pts[i][1], outCol);
        GXEnd();

        gfx::lineBegin(GX_LINES, 2, 12);
        emitLine3d(edgeX, st.slideTargetPlatY - 0.4f, edgeX, st.slideTargetPlatY + 1.4f, 0xFFFFFFFFu);
        GXEnd();

        endWorld3dPass(cam, false);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    int scenarioPresetsPlateRows(const game::MatchState& match)
    {
        return (s_net != NULL && match.running && !match.paused && scenarioHasStatPlate(s_net->state.activePreset))
                   ? 3
                   : 0;
    }

    static void tickAndDrawScenarioHint(ScenarioNet* net, const ScenarioState& st, u8 shieldRole, bool wide)
    {
        if (st.activePreset != net->prevHintPreset
            || (st.activePreset == kScenarioShieldPressure && shieldRole != net->prevHintRole))
        {
            net->prevHintPreset = st.activePreset;
            net->prevHintRole = shieldRole;
            net->shortcutHintTimer = st.activePreset != kScenarioOff ? kShortcutHintFrames : 0u;
            net->hintArmResetCount = st.resetCount;
            net->hintArmCompletions = st.completionCount;
        }
        if (net->shortcutHintTimer == 0)
        {
            return;
        }
        if (st.completionCount > net->hintArmCompletions || st.resetCount > net->hintArmResetCount + 1u
            || lab::menuOpen())
        {
            net->shortcutHintTimer = 0;
            return;
        }
        bool dpadDownIsFa = main::settings().controls.dpadDown == main::kDownFrameAdvance;
        drawShortcutHint(shortcutHintLabel(0, st.activePreset, shieldRole, dpadDownIsFa), net->shortcutHintTimer, wide);
        if (!game::frozen())
        {
            net->shortcutHintTimer--;
        }
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static const char* spStr(int idx)
    {
        static const char kSpStr[] =
            "Ready\0"     // 0
            "Covered\0"   // 1
            "Techchase\0" // 2
            "Early\0"     // 3
            "Late\0"      // 4
            "Ground\0"    // 5
            "Timing\0"    // 6
            "Zone\0"      // 7
            "Streak\0"    // 8
            "Left\0"      // 9
            "Right\0"     // 10
            "Top";        // 11
        const char* p = kSpStr;
        while (idx > 0)
        {
            while (*p++ != '\0') {}
            idx--;
        }
        return p;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    void scenarioPresetsDraw(const game::MatchState& match)
    {
        if (!scenarioPresetsWantsDraw(match))
        {
            return;
        }
        ScenarioNet* const net = s_net;
        const ScenarioState& st = net->state;
        bool wide = gfx::widescreen();
        const ui::pages::ScenarioMenuState* m = ui::pages::scenarioMenuState();
        tickAndDrawScenarioHint(net, st, m->shieldRole, wide);
        if (net->shortcutHintTimer == 0 && !lab::menuOpen() && st.tipTimer > 0u && st.activeTipReason != kFailNone)
        {
            const char* tip = scenarioRepeatTipText(st.activeTipReason);
            if (tip != NULL)
            {
                drawShortcutHint(tip, st.tipTimer, wide);
            }
        }
        if (!scenarioHasStatPlate(st.activePreset))
        {
            return;
        }
        if (st.activePreset != kScenarioTechchase)
        {
            ScenarioConfig cfg;
            readMenuConfigInto(cfg);
            ScenarioHudPlate plate;
            if (!formatScenarioStatPlate(st, cfg, plate))
            {
                return;
            }
            StatPlateRow rows[3];
            for (int i = 0; i < plate.count; i++)
            {
                rows[i].label = plate.rows[i].label;
                rows[i].value = plate.rows[i].value;
                rows[i].valueColor = plate.rows[i].valueColor;
            }
            drawStatPlate(rows, plate.count, hudViewerColumnBottom(wide), wide);
            return;
        }

        // Zone 1: Calm 3-zone symmetric timing bar (Early | Techchase | Late) with ^ pointer.
        static const gfx::Rgba kTcCells[11] = {
            0xDC4444E8u, 0xDC4444E8u, 0xDC4444E8u, 0xF0B838E8u,
            0x3CE890FFu, 0x3CE890FFu, 0x3CE890FFu,
            0xF0B838E8u, 0xDC4444E8u, 0xDC4444E8u, 0xDC4444E8u
        };
        int ptrCell = -1;

        char resBuf[24];
        const char* resStr = spStr(0);
        gfx::Rgba resCol = 0xC6D4E0FFu;
        if (st.techResult == kTechResCover)
        {
            ptrCell = 5;
            resCol = 0x4CE688FFu;
            if (m->techShowReaction != 0 && st.techReactionFrames >= 0)
            {
                snprintf(resBuf, sizeof(resBuf), "%df React", static_cast<int>(st.techReactionFrames));
                resStr = resBuf;
            }
            else
            {
                resStr = spStr(1);
            }
        }
        else if (st.techResult != kTechResNone)
        {
            bool early = st.techResult == kTechResEarly;
            int d = static_cast<int>(st.techDeltaFrames);
            if (d < 1) d = 1;
            ptrCell = early ? (4 - d) : (6 + d);
            if (ptrCell < 0) ptrCell = 0;
            if (ptrCell > 10) ptrCell = 10;
            resCol = early ? 0xFFB848FFu : 0xFF6658FFu;
            snprintf(resBuf, sizeof(resBuf), early ? "%df Early" : "%df Late", d);
            resStr = resBuf;
        }
        drawTimingBar(kTcCells, 11, ptrCell, NULL, 0, spStr(2), wide, spStr(3), spStr(4));

        // Zone 2: Panel B Right-Margin Quiet Smoked Stat Plate under Option A GC controller.
        char posBuf[16];
        const char* posStr = spStr(5);
        if (st.resolvedTechPos != 0)
        {
            snprintf(posBuf, sizeof(posBuf), "Plat %u", static_cast<unsigned>(st.resolvedTechPos));
            posStr = posBuf;
        }
        char streakBuf[20];
        if (st.techBest > 0)
        {
            snprintf(streakBuf, sizeof(streakBuf), "%u (Best %u)", static_cast<unsigned>(st.techStreak),
                     static_cast<unsigned>(st.techBest));
        }
        else
        {
            snprintf(streakBuf, sizeof(streakBuf), "%u", static_cast<unsigned>(st.techStreak));
        }
        StatPlateRow rows[3];
        rows[0].label = spStr(6); rows[0].value = resStr;    rows[0].valueColor = resCol;
        rows[1].label = spStr(7); rows[1].value = posStr;    rows[1].valueColor = 0xF4F8FCFFu;
        rows[2].label = spStr(8); rows[2].value = streakBuf; rows[2].valueColor = 0xFFD300FFu;
        drawStatPlate(rows, 3, hudViewerColumnBottom(wide), wide);
    }

    static void stepTechchasePosition(ScenarioNet* net, int delta)
    {
        ui::pages::ScenarioMenuState* m = ui::pages::scenarioMenuState();
        if (net->state.activePreset != kScenarioTechchase && m->preset != kScenarioTechchase)
        {
            return;
        }
        StageGeometry geom;
        liveGeometry(geom, true, true);
        StagePlatform sortedPlats[kMaxStagePlatforms];
        int nPlats = sortPlatformsLowestLeftToRight(geom, sortedPlats);
        u8 nextPos = stepTechPosition(m->techPosition, nPlats, delta);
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
            storage::notice(storage::kNoticeOk, "Edge Dist: %du", 9 + next);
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
                net->ledgetechWallWarned = false;
            }
        }
        if (call == main::kScenarioChanged)
        {
            if (ui::pages::scenarioMenuState()->preset != kScenarioOff
                && (drillHudActiveId() != 0 || comboBreakRushActive()))
            {
                drillHudDisable();
                if (drills::Session* sess = drills::sessionIn(main::services().settings()))
                {
                    sess->drill = drills::kDrillNone;
                    sess->drillRan = 0;
                }
            }
            applyConfigAndPercents(s_state, NULL);
            if (s_state.activePreset == kScenarioOff)
            {
                net->fromBootMenu = false;
            }
            syncScenarioGuards(net, s_state.activePreset);
            net->pendingRevivalExit = (s_state.activePreset == kScenarioOff && wasRevival);
        }
        else if (call == main::kScenarioResetNow)
        {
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
            stageGeomReset();
        }
        else if (call == main::kScenarioSettingsReset)
        {
            dismissLedgedashHud();
            resetComboCounterHud();
            discardScenarioSnapshot(s_state);
            initScratchDefaults();
            net->fromBootMenu = false;
            syncScenarioGuards(net, kScenarioOff);
        }
        else if (call == main::kScenarioCyclePlatform) cycleShieldDropPlatform(net);
        else if (call == main::kScenarioComboReposition) comboTrainerRepositionCpu();
        else if (call == main::kScenarioStepPosUp) stepTechchasePosition(net, 1);
        else if (call == main::kScenarioStepPosDown) stepTechchasePosition(net, -1);
        else if (call == main::kScenarioSpacingCloser) adjustScenarioSpacing(net, -2);
        else if (call == main::kScenarioSpacingFarther) adjustScenarioSpacing(net, 2);
        else if (call == main::kScenarioPracticeChanged)
        {
            drillPracticeApplyMenu();
            if (ui::pages::practiceMenuState()->activeDrill >= 1u
                && ui::pages::practiceMenuState()->activeDrill <= 5u)
            {
                drillHudSetMode(ui::pages::practiceMenuState()->mode);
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
            drillHudStartDrill(static_cast<u8>(drills::kDrillHoverFloat));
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
        else if (call == main::kScenarioResetScenarioSettings)
        {
            u8 cur = ui::pages::scenarioMenuState()->preset;
            if (cur != kScenarioOff && cur < kScenarioCount)
            {
                ui::resetDrillOsdSlot(main::settings(), drills::kDrillNone, cur);
                initScratchDefaults();
                ui::pages::scenarioMenuState()->preset = cur;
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
                applyConfigAndPercents(s_state, &cfg);
                applyBothPercents(true, true);
                resetScenarioAndCpu(net);
                storage::notice(storage::kNoticeOk, "Scenario settings reset");
            }
        }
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
                drillPracticeApplyMenu();
                if (cur >= 1u && cur <= 8u)
                {
                    drillHudSetMode(0u);
                }
                storage::notice(storage::kNoticeOk, "Drill settings reset");
            }
        }
        else if (call == main::kScenarioSwapCanonicalCpu)
        {
            u8 target = scenarioPresetsCanonicalCpuGmKind();
            if (target != 0xFFu)
            {
                fighterSwapRequestCpu(target, true);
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

    static bool readCanAct(Fighter* f, int hitlag, int hitstun)
    {
        cpu::View vw;
        return cpu::readView(f, vw) ? cpu::canAct(vw) : (hitlag == 0 && hitstun == 0);
    }

    static void cancelLandingLag(const game::FighterRef& target)
    {
        for (int p = 0; p < 2; p++)
        {
            Fighter* f = pairFighter(target, p);
            const soModuleEnumeration* tm = f != NULL ? game::fighterModules(f) : NULL;
            int st = tm != NULL ? game::fighterStatus(tm) : -1;
            if (st >= game::kStatusLanding && st <= game::kStatusLandingFallSpecial)
            {
                forceStatus(f, game::kStatusWait);
            }
        }
    }

#pragma dont_inline on
    static bool spawnEdgeguardCpu(const game::FighterRef& ref, const StageGeometry& geom, const ScenarioConfig& cfg,
                                  int sideChoice, u32& rng, bool setNoclip, float damage, const ScenarioSpawns* preSp,
                                  bool resetBrain)
    {
        if (cfg.edgeguardSetup == kEgSetupLaunch)
        {
            applyEdgeguardLaunch(ref, geom, cfg.edgeguardStrength, sideChoice, rng, setNoclip, damage);
            return true;
        }
        float wx = 0.0f, wy = 0.0f, lr = 1.0f;
        if (preSp != NULL)
        {
            wx = preSp->cpuX;
            wy = preSp->cpuY;
            lr = preSp->cpuLr;
        }
        else
        {
            if (!sampleEdgeguardSpawn(geom, cfg.edgeguardDist, sideChoice, rng, wx, wy))
            {
                return false;
            }
            lr = wx >= 0.5f * (geom.floor.leftX + geom.floor.rightX) ? -1.0f : 1.0f;
        }
        bool spendDj = cfg.edgeguardDj == kEgDjSpent || (cfg.edgeguardDj == kEgDjRandom && (geomNextRng(rng) & 1u) != 0);
        warpAirClean(ref, wx, wy, setNoclip, damage, lr, true, spendDj);
        if (resetBrain)
        {
            cpu::optionsResetSlot(ref.playerNo);
        }
        return true;
    }
#pragma dont_inline reset

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void enrichScenarioInput(ScenarioNet* net, const ScenarioConfig& cfg, const game::FighterRef& hmnRef,
                                    const soModuleEnumeration* hm, const game::FighterState& hmnFs,
                                    const game::Body& hmnBody, bool haveHmnBody, ScenarioStepInput& in)
    {
        ScenarioState& s_state = net->state;
        const game::Tracked* hmnTr = NULL;
        int hmnTrIdx = -1;
        for (int ti = 0; ti < game::kMaxTracked; ti++)
        {
            const game::Tracked* tt = game::tracked(ti);
            if (tt != NULL && tt->used && !tt->partner && tt->entryId == hmnRef.entryId)
            {
                hmnTr = tt;
                hmnTrIdx = ti;
                break;
            }
        }
        bool evPass = hmnFs.status == game::kStatusPass;
        bool evFall = hmnFs.status == game::kStatusFall;
        bool evTechRoll = hmnFs.status == game::kStatusPassiveFb;
        bool evMissFoot = hmnFs.status == game::kStatusMissFoot;
        bool evDashGuard = false;
        if (hmnTr != NULL)
        {
            in.hmnHitThisFrame = (hmnTr->cur.hitReceived != 0u);
            for (u8 k = 0; k < hmnTr->eventCount; k++)
            {
                s16 s = hmnTr->events[k].status;
                s16 p = hmnTr->events[k].prev;
                if (s == game::kStatusPass) evPass = true;
                else if (s == game::kStatusFall) evFall = true;
                else if (s == game::kStatusPassiveFb) evTechRoll = true;
                else if (s == game::kStatusMissFoot) evMissFoot = true;
                else if (s == game::kStatusGuardOn && (p == game::kStatusDash || p == game::kStatusRun)) evDashGuard = true;
            }
        }
        in.hmnEnteredPass = evPass;
        in.hmnEnteredFall = evFall;
        in.hmnEnteredTechRoll = evTechRoll;
        in.hmnEnteredMissFoot = evMissFoot;

        if ((cfg.preset == kScenarioFloorhug || s_state.activePreset == kScenarioFloorhug) && hmnTrIdx >= 0)
        {
            if (const FloorhugState* fh = pplusTechFloorhug(hmnTrIdx))
            {
                in.fhHitCount = fh->hitCount;
                in.fhLastOutcome = fh->last.outcome;
                in.fhLastSaved = fh->last.hitstunSaved;
            }
        }
        if (s_state.activePreset == kScenarioShieldDrop)
        {
            s8 xs = in.hmnStickX > 0.0f ? 1 : (in.hmnStickX < 0.0f ? -1 : 0);
            if (xs == 0) { net->sdSameXFrames = 0; net->sdLastXSign = 0; }
            else if (xs == net->sdLastXSign) { if (net->sdSameXFrames < 255u) net->sdSameXFrames++; }
            else { net->sdSameXFrames = 1; net->sdLastXSign = xs; }

            bool onPlat = s_state.hasPlatform && in.hmnY >= s_state.sdPlatY - 3.0f;
            bool inGuard = hmnFs.status == game::kStatusGuardOn || hmnFs.status == game::kStatusGuard
                           || hmnFs.status == game::kStatusGuardDamage;
            if (!net->sdInGuard && onPlat && evDashGuard && evPass)
            {
                net->sdInGuard = 1;
                net->sdFromDash = 1;
                net->sdGuardFrames = 0;
            }
            if (net->sdInGuard && !inGuard)
            {
                if (evPass)
                {
                    in.sdDroppedNow = true;
                    float ax = math::absf(in.hmnStickX) + 0.125f;
                    float ay = math::absf(in.hmnStickY) + 0.125f;
                    bool ucf = net->sdSameXFrames >= 4u && (ax * ax + ay * ay) >= 1.0f;
                    in.sdMethod = (net->sdFromDash && net->sdGuardFrames <= 4u)
                                      ? static_cast<u8>(kSdMethodShai)
                                      : (ucf ? static_cast<u8>(kSdMethodAxe) : static_cast<u8>(kSdMethodBase));
                }
                net->sdInGuard = 0;
                net->sdFromDash = 0;
                net->sdGuardFrames = 0;
            }
            if (inGuard && onPlat)
            {
                if (!net->sdInGuard)
                {
                    net->sdInGuard = 1;
                    net->sdGuardFrames = 0;
                    net->sdFromDash = (net->sdPrevStatus == game::kStatusDash || net->sdPrevStatus == game::kStatusRun
                                       || evDashGuard) ? 1u : 0u;
                }
                if (net->sdGuardFrames < 255u) net->sdGuardFrames++;
            }
            else if (!onPlat)
            {
                net->sdInGuard = 0;
                net->sdFromDash = 0;
                net->sdGuardFrames = 0;
            }
            net->sdPrevStatus = static_cast<s16>(hmnFs.status);
        }
        if (s_state.activePreset == kScenarioGrabEscape)
        {
            in.hmnClatter = haveHmnBody ? hmnBody.clatter : 0.0f;
            if (game::isRam(hm->m_controllerModule))
            {
                u32 entry = game::wordAt(hm->m_controllerModule, 0x10);
                if (game::isRam(reinterpret_cast<const void*>(entry)))
                {
                    float pf = *reinterpret_cast<const float*>(entry + 0x10);
                    float pm = *reinterpret_cast<const float*>(entry + 0x14);
                    if (pf >= 0.1f && pf <= 20.0f) in.hmnClatterPerFrame = pf;
                    if (pm >= 0.5f && pm <= 50.0f) in.hmnClatterPerMash = pm;
                }
            }
            if (s_state.grabWasThrown && game::isRam(hm->m_kineticModule))
            {
                u32 list = game::wordAt(hm->m_kineticModule, kKineticListOff);
                if (game::isRam(reinterpret_cast<void*>(list)))
                {
                    u32 energy = game::wordAt(reinterpret_cast<void*>(list), kDamageEnergySlot);
                    if (game::isRam(reinterpret_cast<void*>(energy)))
                    {
                        const float* spd = reinterpret_cast<const float*>(energy + kEnergySpeedOff);
                        in.hmnKbVx = spd[0];
                        in.hmnKbVy = spd[1];
                    }
                }
            }
        }
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    void scenarioPresetsFrame()
    {
        ScenarioNet* net = s_net;
        if (net == NULL)
        {
            return;
        }
        ScenarioState& s_state = net->state;
        ScenarioCpuState& s_cpuState = net->cpuState;
#if TM_TEST_TELEMETRY
        ScenarioDebugBlock& s_debug = net->debug;
#endif
        ScenarioConfig cfg;
        readMenuConfigInto(cfg);
        // Fast path when Off: zero per-frame fighter reads, writes, or overrides.
        if (cfg.preset == kScenarioOff && s_state.activePreset == kScenarioOff && !s_state.restoreCorrect[0]
            && !s_state.restoreCorrect[1] && !net->pendingRevivalExit)
        {
#if TM_TEST_TELEMETRY
            s_debug.frame = game::frameCounter();
            s_debug.activePreset = kScenarioOff;
#endif
            s_resumeFromPause = false;
            return;
        }

        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        game::FighterRef hmnRef;
        game::FighterRef cpuRef;
        bool haveHmn = false;
        bool haveCpu = false;
        if (!findHmnAndCpu(refs, n, hmnRef, cpuRef, haveHmn, haveCpu))
        {
            applyConfigAndPercents(s_state, &cfg);
            syncDebugBlock(haveHmn ? hmnRef.fighter : NULL, haveCpu ? cpuRef.fighter : NULL);
            return;
        }

        // Returning from Brawl Training pause: re-apply preset overrides,
        // re-claim CPU brain, and trigger a clean scenario reset!
        if (s_resumeFromPause)
        {
            s_resumeFromPause = false;
            if (s_state.activePreset != kScenarioOff)
            {
                restoreRuntimeMods();
                reapplyActiveScenarioOverrides(s_state, cfg, main::settings());
                applyBothPercents(true, true);
                resetScenarioAndCpu(net);
            }
        }

        game::FighterState hmnFs;
        game::FighterState cpuFs;
        if (!game::readState(hmnRef, hmnFs) || !game::readState(cpuRef, cpuFs))
        {
            return;
        }

        const soModuleEnumeration* hm = game::fighterModules(hmnRef.fighter);
        const soModuleEnumeration* cm = game::fighterModules(cpuRef.fighter);
        if (hm == NULL || cm == NULL)
        {
            return;
        }

        // Maintain Ledgetech Revival Platform hold (pin wait timer & clear invuln on exit).
        bool hmnOnRevivalPlat = false;
        if (net->revivalActive)
        {
            if (hmnFs.status == game::kStatusRebirth)
            {
                hmnOnRevivalPlat = true;
                if (game::isRam(hm->m_workManageModule))
                {
                    hm->m_workManageModule->setInt(0, kRaBasicRebirthWait);
                    hm->m_workManageModule->onFlag(kLaBitRebirthNoInv);
                }
            }
            else
            {
                net->revivalActive = false;
                clearRevivalFlags(hmnRef.fighter, false);
                clearWarpIntang(hmnRef);
                if (cfg.preset == kScenarioLedgetech && cfg.ledgetechDj == kLtDjSpent)
                {
                    refreshAirResources(hmnRef, true);
                }
            }
        }

        // Clear Techchase initial Tumble Drop intangibility once CPU leaves DamageFall.
        if (net->dropIntangActive && cpuFs.status != game::kStatusDamageFall)
        {
            clearWarpIntang(cpuRef);
            net->dropIntangActive = false;
        }

        // Tick down Techchase Intangible Flash pale tint cleanly.
        if (net->techFlashFrames > 0 && --net->techFlashFrames == 0)
        {
            setTechFlashTint(cpuRef.fighter, false);
        }

        game::Body hmnBody;
        bool haveHmnBody = game::readBody(hmnRef.fighter, hmnBody);
        cpu::View hmnView;
        bool haveHmnView = cpu::readView(hmnRef.fighter, hmnView);
        game::Body cpuBody;
        bool haveCpuBody = game::readBody(cpuRef.fighter, cpuBody);

        // Fox U-Throw -> U-Air: lock P1 grab breakout while held so throw delay never breaks early.
        if (s_state.activePreset == kScenarioMultiHitSdi && cfg.sdiPreset == kSdiPresetFoxUthrow
            && hmnFs.status >= game::kStatusCapturePulled && hmnFs.status <= game::kStatusCaptureDamage
            && game::isRam(hm->m_controllerModule))
        {
            hm->m_controllerModule->setClatterTime(180.0f, 0);
        }

        // Lucas Offense Up U-Smash: force CPU-only Offense Up cleanly (never mutates Settings).
        fighterMechanicsForceCpuLucasOffenseUp(
            s_state.activePreset == kScenarioMultiHitSdi && cfg.sdiPreset == kSdiPresetLucasUsmash);

        // Slide-Off Training: force SoPo (hide Ice Climbers Nana partner cleanly).
        if (s_state.activePreset == kScenarioSlideOff)
        {
            if ((net->nanaHiddenMask & 1u) == 0u && setPartnerStandby(hmnRef, true)) net->nanaHiddenMask |= 1u;
            if ((net->nanaHiddenMask & 2u) == 0u && setPartnerStandby(cpuRef, true)) net->nanaHiddenMask |= 2u;
        }
        else if (net->nanaHiddenMask != 0u)
        {
            if ((net->nanaHiddenMask & 1u) != 0u) setPartnerStandby(hmnRef, false);
            if ((net->nanaHiddenMask & 2u) != 0u) setPartnerStandby(cpuRef, false);
            net->nanaHiddenMask = 0u;
        }

        ScenarioStepInput& in = net->scratchIn;
        memset(&in, 0, sizeof(in));
        in.hmnStatus = hmnFs.status;
        in.hmnHitlag = readFighterHitlag(hm);
        in.hmnDamageHitlag = in.hmnHitlag > 0 && game::isRam(hm->m_stopModule) && hm->m_stopModule->isDamage();
        in.hmnHitstun = hmnFs.hitstun;
        in.hmnShieldStun = hmnFs.shieldStun;
        in.hmnX = hmnFs.x;
        in.hmnY = hmnFs.y;
        in.hmnVx = haveHmnView ? hmnView.vx : 0.0f;
        in.hmnVy = haveHmnView ? hmnView.vy : (haveHmnBody ? hmnBody.vy : 0.0f);
        if (haveHmnBody)
        {
            in.hmnStickX = hmnBody.stickX;
            in.hmnStickY = hmnBody.stickY;
            in.hmnButtons = hmnBody.buttons;
            in.hmnTriggerButtons = hmnBody.triggerButtons;
        }
        if (in.hmnDamageHitlag)
        {
            game::SdiSample smp;
            if (game::readSdiSample(hmnRef.fighter, smp))
            {
                in.sdiGroundDx = smp.groundDx;
                in.sdiGroundDy = smp.groundDy;
                in.sdiFloorDx = smp.floorDx;
                in.sdiFloorDy = smp.floorDy;
                in.sdiFlickX = smp.flickX;
                in.sdiFlickY = smp.flickY;
                in.sdiFlickNoResetX = smp.flickNoResetX;
                in.sdiSampleValid = smp.valid;
            }
        }
        in.hmnAir = isFighterAir(hm);
        in.hmnTouchWall = game::isRam(hm->m_groundModule)
                          && hm->m_groundModule->isTouch(
                              static_cast<grCollStatus::TouchMask>(grCollStatus::TOUCH_MASK_LEFT
                                                                   | grCollStatus::TOUCH_MASK_RIGHT),
                              0);
        in.hmnOutOfPlay = hmnOnRevivalPlat ? false : game::outOfPlay(hmnFs.status, true);
        in.hmnActionable = haveHmnView ? cpu::canAct(hmnView) : (in.hmnHitlag == 0 && in.hmnHitstun == 0);
        in.hmnAttackActive = fighterHasActiveHitbox(hmnRef.fighter)
                             || (hmnFs.status >= game::kStatusCatch && hmnFs.status <= game::kStatusCatchTurn);
        enrichScenarioInput(net, cfg, hmnRef, hm, hmnFs, hmnBody, haveHmnBody, in);

        in.cpuStatus = cpuFs.status;
        in.cpuHitlag = readFighterHitlag(cm);
        in.cpuHitstun = cpuFs.hitstun;
        in.cpuShieldStun = cpuFs.shieldStun;
        in.cpuFtKind = game::fighterKind(cpuRef.entryId, false);
        in.cpuTechDist = game::techDistinguishable(in.cpuFtKind);
        in.cpuX = cpuFs.x;
        in.cpuY = cpuFs.y;
        in.cpuVy = haveCpuBody ? cpuBody.vy : 0.0f;
        in.cpuAir = isFighterAir(cm);
        in.cpuOutOfPlay = game::outOfPlay(cpuFs.status, true);
        in.cpuActionable = readCanAct(cpuRef.fighter, in.cpuHitlag, in.cpuHitstun);
        in.cpuIntangible = haveCpuBody && cpuBody.intangible != 0;

        u32 pMask = (1u << cfg.preset) | (1u << s_state.activePreset);
        bool needFreshGeom = s_state.pendingReset || cfg.preset != s_state.activePreset
                             || cfg.side != s_state.lastCfg.side || cfg.multiHitMove != s_state.lastCfg.multiHitMove
                             || cfg.shieldDropPlat != s_state.lastCfg.shieldDropPlat
                             || cfg.shieldDropAttack != s_state.lastCfg.shieldDropAttack
                             || cfg.shieldDefAttack != s_state.lastCfg.shieldDefAttack
                             || cfg.techPosition != s_state.lastCfg.techPosition
                             || cfg.sdiPreset != s_state.lastCfg.sdiPreset
                             || cfg.ledgetechMode != s_state.lastCfg.ledgetechMode
                             || cfg.ledgetechPreset != s_state.lastCfg.ledgetechPreset
                             || cfg.slideOffPreset != s_state.lastCfg.slideOffPreset
                             || cfg.ccPreset != s_state.lastCfg.ccPreset;
        bool needPlatforms =
            (pMask & ((1u << kScenarioShieldDrop) | (1u << kScenarioSlideOff) | (1u << kScenarioTechchase))) != 0;
        liveGeometry(in.geom, needFreshGeom, needPlatforms);

        // Stir RNG with live frame counter so random choices vary cleanly across warps.
        s_state.rng ^= game::frameCounter() * 0x9E3779B9u;
        if (s_state.rng == 0)
        {
            s_state.rng = 0x51A7C0DEu;
        }

        drills::Session* sess = drills::sessionIn(main::services().settings());
        int gmKind = drills::liveHumanGmKind();
        if (sess != NULL && sess->resetBestsPending != 0u)
        {
            if (s_state.techBest > 0u && drills::getPerCharBest(sess, drills::kBestSlotTechchase, gmKind) == 0u)
            {
                s_state.techBest = 0u;
            }
            if (scenarioUsesPassFailStreak(s_state.activePreset) && s_state.scenarioBest > 0u)
            {
                int slot = drills::scenarioBestSlot(s_state.activePreset);
                if (slot >= 0 && drills::getPerCharBest(sess, slot, gmKind) == 0u)
                {
                    s_state.scenarioBest = 0u;
                }
            }
        }
        u8 prevPreset = s_state.activePreset;
        u32 prevCompletions = s_state.completionCount;
        u32 prevResets = s_state.resetCount;
        u16 prevTechBest = s_state.techBest;
        u16 prevScenarioBest = s_state.scenarioBest;
        if (cfg.preset != prevPreset)
        {
            scenarioFlushPerCharBests(s_state, prevPreset, sess, gmKind);
        }
        ScenarioStepAction& act = net->scratchAct;
        main::Settings& s = main::settings();
        stepScenario(s_state, cfg, in, s, act);
        if ((prevPreset != kScenarioOff && s_state.activePreset == kScenarioOff)
            || (net->pendingRevivalExit && s_state.activePreset == kScenarioOff))
        {
            bool wasRevival = net->pendingRevivalExit || net->revivalActive || hmnFs.status == game::kStatusRebirth;
            net->pendingRevivalExit = false;
            restoreRuntimeMods(kRestoreNormal);
            scenarioCpuStateReset(s_cpuState);
            if (wasRevival && in.geom.floor.valid)
            {
                float cx = 0.5f * (in.geom.floor.leftX + in.geom.floor.rightX);
                warpGroundClean(hmnRef, cx, in.geom.floor.centerY, false,
                                i2f(s.general.playerPercent), 1.0f);
            }
        }
        if (s_state.activePreset != prevPreset)
        {
            bool spawned = s_state.resetCount > prevResets;
            resetComboCounterHud();
            if (s_state.activePreset == kScenarioOff)
            {
                net->fromBootMenu = false;
            }
            syncScenarioGuards(net, s_state.activePreset);
            scenarioLoadPerCharBests(s_state, s_state.activePreset, sess, gmKind);
            s_state.scenarioRepArmed = spawned;
        }
        else if (scenarioSyncStreakAfterStep(s_state, prevPreset, prevCompletions, prevResets, prevTechBest,
                                             prevScenarioBest))
        {
            scenarioFlushPerCharBests(s_state, s_state.activePreset, sess, gmKind);
        }
        applyBothPercents(act.applyHmnPercent, act.applyCpuPercent);

        // Techchase Intangible Flash cue: grant pale tint + 12f intangibility
        // on the first actionable escape frame so late covers visibly whiff.
        if (act.techFlashCpu)
        {
            setXlu(cm, 12);
            setTechFlashTint(cpuRef.fighter, true);
            net->techFlashFrames = 12;
        }

        // Physics-enforced punish windows: keep CPU intangible once grounded &
        // flashed after Shield Pressure Defense, CC / ASDI-Down, or Shield Drop
        // so late punishes visibly whiff (never activates mid-air!).
        bool wantDefXlu = (s_state.activePreset == kScenarioShieldPressure && cfg.shieldRole == kShieldRoleDefense
                           && s_state.shieldDefFlashed && !s_state.shieldDefPunished)
                          || (s_state.activePreset == kScenarioFloorhug && s_state.ccFlashed && !s_state.ccPunished)
                          || (s_state.activePreset == kScenarioShieldDrop && s_state.sdFlashed && !s_state.sdPunished);
        if (wantDefXlu && !in.cpuAir && in.cpuActionable && in.cpuHitstun == 0 && in.cpuHitlag == 0)
        {
            setXlu(cm, 2);
        }

        // Ledgetech Hold Active: freeze CPU attack on its active hitbox frame
        // (and suspend gravity when airborne or in Mode 1 Offstage Spike)
        // until P1 gets hit, grabs ledge, or resets.
        bool hmnHitOrLag = in.hmnHitstun > 0 || in.hmnHitlag > 0;
        bool hmnOnLedge = hmnFs.status >= 0x73 && hmnFs.status <= 0x7B;
        bool hasActiveHb = fighterHasActiveHitbox(cpuRef.fighter);
        if (!hasActiveHb || act.warpCpu)
        {
            net->cpuHoldActiveFrames = 0;
        }
        else if (net->cpuHoldActiveFrames < 10)
        {
            net->cpuHoldActiveFrames++;
        }
        bool holdDelayReady = (cpuFs.status != game::kStatusAttackS4) || (net->cpuHoldActiveFrames >= 3);
        bool wantHold = s_state.activePreset == kScenarioLedgetech && cfg.ledgetechTiming == kLtTimeHoldActive
                        && holdDelayReady
                        && shouldHoldLedgetechActive(cfg.ledgetechTiming, hasActiveHb,
                                                     hmnHitOrLag, hmnOnLedge, in.hmnOutOfPlay);
        bool wantHover = s_state.activePreset == kScenarioLedgetech
                         && ((wantHold && in.cpuAir)
                             || shouldHoverLedgetechSpike(cfg.ledgetechMode, cfg.ledgetechTiming, in.cpuAir,
                                                          hmnHitOrLag, hmnOnLedge, in.hmnOutOfPlay));
        setMotionFrozen(net, cpuRef.fighter, cm, wantHold, wantHover);

        // Under-Platform Slide-Off: disable CPU platform pass-through landing
        // only while attacking or descending above the target platform lip.
        float cpuDownY = game::isRam(cm->m_groundModule) ? cm->m_groundModule->getDownPos(0).m_y : cpuFs.y;
        bool wantNoPass = s_state.activePreset == kScenarioSlideOff && s_state.hasPlatform
                          && s_state.resolvedSlideOffAtk != kSlideAtkOnPlatFtilt && in.cpuAir
                          && (cpuFs.status == game::kStatusAttackAir || in.cpuVy < -0.1f)
                          && cpuDownY > s_state.slideTargetPlatY - 2.0f;
        setSlideNoPass(net, cm, wantNoPass);

        // Apply 1-frame noclip restores and frames 2..3 spurious Landing lag cancellation.
        bool wantCancelLag = !act.warpHmn && !act.warpCpu && s_state.activePreset != kScenarioOff
                             && s_state.sinceResetFrames >= 2 && s_state.sinceResetFrames <= 3;
        for (int slot = 0; slot < 2; slot++)
        {
            bool doRestore = act.restoreCorrect[slot];
            bool doCancel = wantCancelLag && s_state.restoreCorrectKind[slot] == kCorrectGroundCliffStop;
            if (!doRestore && !doCancel)
            {
                continue;
            }
            game::FighterRef target = slot == 0 ? hmnRef : cpuRef;
            if (s_placedPlayer[slot] >= 0)
            {
                findPlayerRef(refs, n, s_placedPlayer[slot], target);
            }
            if (doRestore)
            {
                setFighterCorrect(target, act.restoreCorrectKind[slot]);
                if (act.restoreCorrectKind[slot] == kCorrectAir)
                {
                    bool spendDj = slot == 0 && cfg.preset == kScenarioLedgetech && cfg.ledgetechDj == kLtDjSpent;
                    if (!(slot == 0 && net->revivalActive)
                        && !(slot == 1 && s_state.activePreset == kScenarioEdgeguard
                             && cfg.edgeguardSetup == kEgSetupSpawn && cfg.edgeguardDj != kEgDjAvail))
                    {
                        refreshAirResources(target, spendDj);
                    }
                }
            }
            if (doCancel)
            {
                cancelLandingLag(target);
            }
        }
        for (int dw = 0; dw < 2; dw++)
        {
            u8 bit = static_cast<u8>(1u << dw);
            bool warping = dw == 0 ? act.warpHmn : act.warpCpu;
            if ((net->pendingDownWaitMask & bit) == 0u || warping) continue;
            u8 wantP = dw == 0 ? static_cast<u8>(kScenarioSlideOff) : static_cast<u8>(kScenarioShieldPressure);
            const soModuleEnumeration* mm = dw == 0 ? hm : cm;
            if (s_state.activePreset != wantP || s_state.sinceResetFrames > 6)
            {
                net->pendingDownWaitMask &= static_cast<u8>(~bit);
            }
            else if (!isFighterAir(mm))
            {
                forceStatus(dw == 0 ? hmnRef.fighter : cpuRef.fighter, game::kStatusDownWait);
                net->pendingDownWaitMask &= static_cast<u8>(~bit);
            }
        }

        const ScenarioSpawns& sp = act.spawns;
        float hmnDmg = act.useExplicitHmnDmg ? act.hmnDmg : i2f(s.general.playerPercent);
        float cpuDmg = act.useExplicitCpuDmg ? act.cpuDmg : i2f(s.cpu.percent);
        if (act.warpHmn || act.warpCpu)
        {
            restoreRuntimeMods();
        }
        if (act.warpHmn)
        {
            net->pendingDownWaitMask &= static_cast<u8>(~1u);
            if (sp.hmnRevivalPlat)
            {
                placeOnRevivalPlatform(net, hmnRef, sp.hmnX, sp.hmnY, act.setNoclip[0], sp.hmnLr, hmnDmg, act.hmnSpendDj);
            }
            else if (sp.hmnFalling)
            {
                warpAirClean(hmnRef, sp.hmnX, sp.hmnY, act.setNoclip[0], hmnDmg, sp.hmnLr, act.refreshHmnAir,
                             act.hmnSpendDj);
                if (sp.hmnTumbleDrop)
                {
                    forceStatus(hmnRef.fighter, game::kStatusDamageFall);
                }
            }
            else
            {
                warpGroundClean(hmnRef, sp.hmnX, sp.hmnY, act.setNoclip[0], hmnDmg, sp.hmnLr);
                if (sp.hmnDownWait)
                {
                    forceStatus(hmnRef.fighter, game::kStatusDownWait);
                    // Re-apply after 1-frame noclip restore if platform snap briefly fell on frame 0.
                    net->pendingDownWaitMask |= 1u;
                }
            }
            s_placedPlayer[0] = static_cast<s8>(hmnRef.playerNo);

            // Non-intrusive notice if current stage lacks a vertical wall below ledge.
            if (s_state.activePreset == kScenarioLedgetech && !net->ledgetechWallWarned && in.geom.hasLedges)
            {
                bool leftSide = s_state.resolvedSide == kScenarioSideLeft;
                const LedgeInfo& ledge = leftSide ? in.geom.leftLedge : in.geom.rightLedge;
                float outward = leftSide ? -1.0f : 1.0f;
                float wx = ledge.x + outward * 14.0f;
                if (!rayCheckWall(wx, ledge.y - 12.0f, -outward, 24.0f)
                    && !rayCheckWall(wx, ledge.y - 22.0f, -outward, 24.0f))
                {
                    net->ledgetechWallWarned = true;
                    storage::notice(storage::kNoticeWarn, "No wall below ledge on this stage");
                }
            }
        }
        bool cpuLaunchedEdgeguard = false;
        if (act.warpCpu)
        {
            net->pendingDownWaitMask &= static_cast<u8>(~2u);
            if (s_state.activePreset == kScenarioEdgeguard && in.geom.hasLedges)
            {
                spawnEdgeguardCpu(cpuRef, in.geom, cfg, s_state.resolvedSide, s_state.rng, act.setNoclip[1], cpuDmg,
                                  &sp, false);
                cpuLaunchedEdgeguard = act.edgeguardLaunchCpu;
            }
            else if (sp.cpuFalling)
            {
                warpAirClean(cpuRef, sp.cpuX, sp.cpuY, act.setNoclip[1], cpuDmg, sp.cpuLr, act.refreshCpuAir, false);
                if (sp.cpuTumbleDrop)
                {
                    forceStatus(cpuRef.fighter, game::kStatusDamageFall);
                    setXlu(cm, 28);
                    net->dropIntangActive = true;
                }
            }
            else
            {
                warpGroundClean(cpuRef, sp.cpuX, sp.cpuY, act.setNoclip[1], cpuDmg, sp.cpuLr);
                if (act.cpuDownWait)
                {
                    forceStatus(cpuRef.fighter, game::kStatusDownWait);
                    net->pendingDownWaitMask |= 2u;
                }
            }
            s_placedPlayer[1] = static_cast<s8>(cpuRef.playerNo);
        }
        if (act.resetComboTrainer)
        {
            comboTrainerReset();
            if (s_state.activePreset == kScenarioComboLab && act.warpHmn && act.warpCpu)
            {
                comboTrainerSetAnchors(sp.hmnX, sp.hmnY, sp.hmnLr, sp.cpuX, sp.cpuY);
            }
            coreDrillEnginesRepReset();
            hoverPsResetTransient();
            pplusTechReset();
            if (!cpuLaunchedEdgeguard)
            {
                cpu::optionsResetAll();
            }
            for (int slot = 0; slot < cpu::kMaxSlots; slot++)
            {
                pplusRecoveryReset(slot);
            }
            scenarioCpuStateReset(s_cpuState);
            resetSdTrack(net);
        }

        syncDebugBlock(hmnRef.fighter, cpuRef.fighter);
    }

    bool scenarioPresetsCpuStep(const cpu::Owner& who, const cpu::View& v, Fighter* f, cpu::Frame& out,
                                u32 lastButtons)
    {
        ScenarioNet* net = s_net;
        if (net == NULL || !who.cpu || who.sub || f == NULL)
        {
            return false;
        }
        ScenarioState& s_state = net->state;
        u8 p = s_state.activePreset;
        if (p < kScenarioShieldPressure)
        {
            return false;
        }
        // Defensive reactive preemption guard: never hijack Lab DI/SDI/tech/escape
        // when P1 hits, grabs, tumbles, or shield-stuns the CPU.
        bool cpuClatter = (v.status >= game::kStatusFuraFuraStand && v.status <= game::kStatusBind)
                          || (v.status >= game::kStatusBury && v.status <= game::kStatusIceJump);
        bool cpuGrabbed = (v.status >= game::kStatusCapturePulled && v.status <= game::kStatusCaptureDamage)
                          || (v.status >= game::kStatusCapturePulledYoshi
                              && v.status <= game::kStatusCaptureDamageYoshi);
        bool cpuAirTumble = v.air && (v.status >= game::kStatusDamageFly && v.status <= game::kStatusDamageFall);
        if (v.damageHitlag || v.hitstun > 0 || v.shieldStun > 0 || cpuGrabbed || cpuClatter || cpuAirTumble)
        {
            return false;
        }
        ScenarioConfig cfg;
        readMenuConfigInto(cfg);

        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        int hi = -1;
        for (int i = 0; i < n; i++)
        {
            if (!refs[i].cpu) { hi = i; break; }
        }
        if (hi < 0) return false;
        game::FighterState hmnFs;
        const soModuleEnumeration* hm = game::fighterModules(refs[hi].fighter);
        if (hm == NULL || !game::readState(refs[hi], hmnFs))
        {
            return false;
        }

        cpu::View hmnView;
        bool haveHmnView = cpu::readView(refs[hi].fighter, hmnView);

        ScenarioCpuInput in;
        memset(&in, 0, sizeof(in));
        in.preset = p;
        in.multiHitMove = cfg.multiHitMove;
        in.ledgetechAttack = s_state.resolvedLedgetechAttack;
        in.ledgetechTiming = cfg.ledgetechTiming;
        in.shieldRole = cfg.shieldRole;
        in.shieldDefAttack = s_state.resolvedShieldDefAtk;
        in.shieldDropAttack = s_state.resolvedShieldDropAtk;
        in.slideOffAttack = s_state.resolvedSlideOffAtk;
        in.grabAction = cfg.grabAction;
        in.spacingOffset = net->spacingOffset;
        in.leniency = cfg.leniency;
        in.sdiPreset = cfg.sdiPreset;
        in.sdiLucasSetup = cfg.sdiLucasSetup;
        in.ledgetechMode = cfg.ledgetechMode;
        in.ledgetechPreset = cfg.ledgetechPreset;
        in.slideOffPreset = cfg.slideOffPreset;
        in.ccPreset = cfg.ccPreset;
        in.ccMove = cfg.ccMove;
        in.grabMixup = cfg.grabMixup;
        in.targetPlatY = p == kScenarioSlideOff ? s_state.slideTargetPlatY : s_state.sdPlatY;
        in.holdShieldWin = (p == kScenarioSlideOff && s_state.slidePunishFrames > 0u)
                           || (p == kScenarioShieldDrop && s_state.sdPunishFrames > 0u);
        in.idleGateActive = s_state.idleGatePending;
        in.hasPlatform = s_state.hasPlatform;
        in.rng = geomNextRng(s_state.rng) ^ game::frameCounter();
        in.cpuFtKind = game::fighterKind(who.entryId, who.sub);
        in.cpuStatus = v.status;
        in.hmnStatus = hmnFs.status;
        in.cpuAir = v.air;
        in.cpuCanAct = cpu::canAct(v);
        in.cpuTakeoffNext = cpu::takeoffNext(v);
        in.cpuX = v.x;
        in.cpuY = v.y;
        in.cpuVx = v.vx;
        in.cpuVy = v.vy;
        in.cpuLr = v.lr;
        in.hmnX = hmnFs.x;
        in.hmnY = hmnFs.y;
        in.hmnVx = haveHmnView ? hmnView.vx : 0.0f;
        in.hmnVy = haveHmnView ? hmnView.vy : 0.0f;
        if (p == kScenarioLedgetech)
        {
            StageGeometry geom;
            liveGeometry(geom, false, false);
            bool leftSide = s_state.resolvedSide == kScenarioSideLeft;
            const LedgeInfo& ledge = leftSide ? geom.leftLedge : geom.rightLedge;
            in.ledgeX = ledge.x;
            in.ledgeY = ledge.y;
            in.outward = leftSide ? -1.0f : 1.0f;
        }
        in.hmnAir = isFighterAir(hm);
        in.hmnHitstun = hmnFs.hitstun;
        in.hmnOutOfPlay = (net->revivalActive && hmnFs.status == game::kStatusRebirth)
                              ? false
                              : game::outOfPlay(hmnFs.status, true);
        in.cpuOutOfPlay = game::outOfPlay(v.status, true);
        in.lastButtons = lastButtons;

        ScenarioCpuOutput cpuOut;
        stepScenarioCpu(in, net->cpuState, cpuOut);
        if (!cpuOut.active)
        {
            return false;
        }
        out.buttons = cpuOut.buttons;
        out.x = cpuOut.stickX;
        out.y = cpuOut.stickY;
        return true;
    }

    void scenarioPresetsSavedView(main::Settings& out)
    {
        if (s_net == NULL)
        {
            return;
        }
        projectScenarioSavedView(s_net->state, out);
    }

    bool scenarioPresetsEdgeguardRespawn(const game::FighterRef& ref, const StageGeometry& geom, u32& rng,
                                         bool setNoclip, float damage)
    {
        if (s_net == NULL || s_net->state.activePreset != kScenarioEdgeguard || !geom.hasLedges)
        {
            return false;
        }
        ScenarioState& st = s_net->state;
        bool koClear = false;
        game::FighterState cpuFs;
        if (game::readState(ref, cpuFs))
        {
            float lowY = maxf(geom.blast.bottom + 24.0f, stageLowestFloorY(geom) - 95.0f);
            bool blastKo = geom.blast.valid
                           && (cpuFs.x < geom.blast.left + 20.0f || cpuFs.x > geom.blast.right - 20.0f
                               || cpuFs.y > geom.blast.top - 20.0f);
            koClear = game::outOfPlay(cpuFs.status, true) || (geom.floor.valid && cpuFs.y < lowY) || blastKo;
            if (koClear || st.sinceResetFrames >= 12u)
            {
                if (scenarioRecordEdgeguardResult(st, koClear))
                {
                    scenarioFlushPerCharBests(st, kScenarioEdgeguard,
                                              drills::sessionIn(main::services().settings()),
                                              drills::liveHumanGmKind());
                }
            }
        }
        st.sinceResetFrames = 0;
        ScenarioConfig cfg;
        readMenuConfigInto(cfg);
        u8 prevSide = st.resolvedSide;
        st.resolvedSide = (cfg.side == kScenarioSideRandom) ? static_cast<u8>(geomNextRng(rng) & 1u) : cfg.side;
        bool spawned = spawnEdgeguardCpu(ref, geom, cfg, st.resolvedSide, rng, setNoclip, damage, NULL, true);
        if (spawned)
        {
            game::FighterRef refs[game::kMaxFighters];
            int n = game::listFighters(refs, game::kMaxFighters);
            game::FighterRef hmnRef, cpuRef;
            bool haveHmn = false, haveCpu = false;
            if (findHmnAndCpu(refs, n, hmnRef, cpuRef, haveHmn, haveCpu) && haveHmn)
            {
                game::FighterState hmnFs;
                if (game::readState(hmnRef, hmnFs))
                {
                    bool hmnOffstage = !geom.floor.valid || hmnFs.x < geom.floor.leftX || hmnFs.x > geom.floor.rightX
                                       || hmnFs.y < geom.floor.centerY - 4.0f || game::outOfPlay(hmnFs.status, true);
                    if ((koClear && hmnOffstage) || st.resolvedSide != prevSide)
                    {
                        const LedgeInfo& ledge = (st.resolvedSide == kScenarioSideLeft) ? geom.leftLedge
                                                                                        : geom.rightLedge;
                        float outward = -ledge.dir;
                        float halfW = geom.floor.valid ? (geom.floor.rightX - geom.floor.leftX) * 0.5f : 60.0f;
                        float hx = ledge.x - outward * minf(14.0f, halfW * 0.40f);
                        float hy = ledge.y;
                        float hmnDmg = i2f(main::settings().general.playerPercent);
                        warpGroundClean(hmnRef, hx, hy, setNoclip, hmnDmg, outward);
                        st.restoreCorrect[0] = true;
                        st.restoreCorrectKind[0] = kCorrectGroundCliffStop;
                        st.lastCorrectWritten[0] = kCorrectNone;
                    }
                }
            }
        }
        return spawned;
    }
}
}
