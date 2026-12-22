#include "extra/drill_practice_driver.h"

#include <GX/GXGeometry.h>
#include <GX/GXHardware.h>
#include <GX/GXPixel.h>
#include <GX/GXTypes.h>
#include <ft/fighter.h>
#include <gf/gf_pad_status.h>
#include <so/camera/so_camera_module_impl.h>
#include <so/collision/so_collision_hit_module_impl.h>
#include <so/controller/so_controller_module_impl.h>
#include <so/ground/so_ground_module_impl.h>
#include <so/ground/so_ground_shape_impl.h>
#include <so/item/so_item_manage_module_impl.h>
#include <so/posture/so_posture_module_impl.h>
#include <so/so_module_accesser.h>
#include <so/so_value_accesser.h>
#include <so/work/so_work_manage_module_impl.h>
#include <stddef.h>
#include <string.h>

#include "extra/break_targets.h"
#include "extra/drill_core_engines.h"
#include "extra/hud_draw.h"
#include "extra/net_alloc.h"
#include "extra/stage_geom.h"
#include "main/cpu/fighter_input.h"
#include "main/cpu/options.h"
#include "main/cpu/view.h"
#include "main/game/fighters.h"
#include "main/game/pad_inmatch.h"
#include "main/game/status_ids.h"
#include "main/game/tracker.h"
#include "main/gfx/draw.h"
#include "main/lab.h"
#include "main/settings.h"
#include "main/ui/match_hud.h"
#include "main/ui/pages/scenarios.h"
#include "main/ui/state_colors.h"
#include "shared/game/frame.h"
#include "shared/game/mem.h"
#include "shared/game/pad_bits.h"
#include "shared/interface.h"
#include "shared/log.h"
#include "shared/telemetry.h"

namespace tm {
namespace extra {
    namespace {
        enum {
            kPorts = iface::kPadCount,
            // P+ 3.2.1 verified work variables and structure offsets:
            //  - LA-Basic[79] (0x1000004F): 5-ledge-grab invuln counter (Ledge.asm:495-513)
            //  - LA-Bit[34]   (0x12000022): Flag_Disable_Cliff_Catch (ft/fighter.h:1297)
            //  - RA-Basic[0]  (0x20000000): Cliff_Wait auto-fall timer (0x8087ABC4-AC48)
            //  - RA-Bit[18]   (0x22000012): Cliff_Wait auto-fall trigger (0x8087AC30)
            //  - Customize_Param_Float_Walk_Speed_Max = 3003, Ground_Brake = 3004
            //  - grCollStatus cliff-hang box floats at +0x3C..+0x48 (0x801357F0)
            kLaLedgeGrabs = 0x1000004F,
            kLaDisableCliffCatch = 0x12000022,
            kRaCliffFallTimer = 0x20000000,
            kRaCliffAutoFallBit = 0x22000012,
            kParamWalkSpeedMax = 3003,
            kParamGroundBrake = 3004,
            kParamGravity = 3023,
            kParamMaxFall = 3024,
            kCollCliffBoxOffset = 0x3C,
            kFlagStandby = 1 << 0,
            kFlagTargetCam = 1 << 1,
            kFlagPsIntang = 1 << 2,
            kFlagNoReact = 1 << 3,
            kFlagFrameSnap = 1 << 4
        };

        struct SubState {
            PsCpuState psCpu[game::kMaxFighters];
            LedgeDriverState ledge;
            TargetCpuState target[game::kMaxFighters];
            WdZoneState wdZone;
        };

        struct PracticeNet {
            PracticeConfig cfg;
            u8 activeDrill;
            u8 flags;
            u8 pendingDpad;
            u8 padFresh;
            u8 prevConn;
            u8 prevType[kPorts];
            u8 externalStandby;
            u8 camAnchorValid;
            u32 prevHeld[kPorts];
            u32 suppressMask[kPorts];
            Fighter* camAnchorCpu;
            float camAnchorX;
            float camAnchorY;
            float camPrevX;
            float camPrevY;
            SubState sub;
            StageGeometry cachedGeom;
            game::FighterState cachedHmn;
#if TM_TEST_TELEMETRY
            DrillPracticeDebugBlock debug;
#endif
        };

        static PracticeNet* s_net = NULL;
        static PracticeNet s_netBuf;

        static u8 getTargetMode(const PracticeNet& net)
        {
            u8 d = net.activeDrill;
            return (d == kPracticeDrillLCancel)
                       ? net.cfg.lcancelTarget
                       : (d == kPracticeDrillFloatDjc ? net.cfg.floatDjcTarget : static_cast<u8>(kTargetOff));
        }

        // Restores the hidden CPU's native soCameraModule defaults after a
        // spatial-target drill finishes driving its smoothed cmSubject.
        static void releaseTargetCameraSubject(PracticeNet& net, const game::FighterRef* refs, int n)
        {
            if ((net.flags & kFlagTargetCam) != 0u)
            {
                for (int i = 0; i < n; i++)
                {
                    if (!refs[i].cpu || !game::isRam(refs[i].fighter))
                    {
                        continue;
                    }
                    const soModuleEnumeration* m = game::fighterModules(refs[i].fighter);
                    if (m != NULL && game::isRam(m->m_cameraModule))
                    {
                        m->m_cameraModule->setEnableUpdatePos(true, 0);
                        m->m_cameraModule->setEnableInterpolatePos(false, 0);
                        m->m_cameraModule->resetCameraRange(0);
                        if ((net.flags & kFlagStandby) != 0u)
                        {
                            m->m_cameraModule->setEnableCamera(false, -1);
                        }
                    }
                }
                net.flags &= static_cast<u8>(~kFlagTargetCam);
            }
            net.camAnchorValid = 0u;
            net.camAnchorCpu = NULL;
        }

        // Drives the hidden standby CPU's existing native Brawl cmSubject smoothly
        // toward a spatial target (Break the Targets! centroid or Wavedash Target
        // Zone) while keeping the CPU fighter parked off-stage and P1's own
        // soCameraModule 100% untouched.
        static void applyTargetCameraSubject(PracticeNet& net, const game::FighterRef* refs, int n, bool hasGoal,
                                             float goalX, float goalY)
        {
            Fighter* cpuF = NULL;
            for (int i = 0; i < n; i++)
            {
                if (refs[i].cpu && game::isRam(refs[i].fighter))
                {
                    cpuF = refs[i].fighter;
                    break;
                }
            }
            if (cpuF == NULL)
            {
                return;
            }
            const soModuleEnumeration* m = game::fighterModules(cpuF);
            if (m == NULL || !game::isRam(m->m_cameraModule))
            {
                return;
            }
            if (hasGoal)
            {
                bool valid = (net.camAnchorValid != 0u);
                stepSmoothCameraAnchor(goalX, goalY, valid, net.camAnchorX, net.camAnchorY);
                if (net.camAnchorValid == 0u)
                {
                    net.camPrevX = net.camAnchorX;
                    net.camPrevY = net.camAnchorY;
                }
                net.camAnchorValid = valid ? 1u : 0u;
            }
            if (net.camAnchorValid == 0u)
            {
                return;
            }

            soCameraModule* cam = m->m_cameraModule;
            float scale = 1.0f;
            if (game::isRam(m->m_postureModule))
            {
                float s = m->m_postureModule->getScale();
                if (s > 0.25f && s < 4.0f)
                {
                    scale = s;
                }
            }
            if ((net.flags & kFlagTargetCam) == 0u || net.camAnchorCpu != cpuF)
            {
                cam->setEnableCamera(true, 0);
                cam->setEnableInterpolatePos(false, 0);
                cam->resetCameraRange(0);
                const soCameraRange* base = cam->getCameraRangeData(0);
                if (game::isRam(base))
                {
                    float inv = 1.0f / scale;
                    // Compact symmetric world-space bubble around the target anchor:
                    // [-16, +16] horizontally, [-10, +14] vertically.
                    Rect2D delta;
                    delta.m_right = 16.0f * inv - base->m_range.m_left;
                    delta.m_left = -16.0f * inv - base->m_range.m_right;
                    delta.m_up = 14.0f * inv - base->m_range.m_up;
                    delta.m_down = -10.0f * inv - base->m_range.m_down;
                    cam->addCameraRangeRect(&delta, 0);
                }
                net.camAnchorCpu = cpuF;
                net.flags |= kFlagTargetCam;
            }

            float offY = cam->getSubjectOffsetY(0) * scale;
            Vec3f pos(net.camAnchorX, net.camAnchorY - offY, 0.0f);
            Vec3f prev(net.camPrevX, net.camPrevY - offY, 0.0f);
            cam->setEnableCamera(true, 0);
            cam->setEnableUpdatePos(true, 0);
            cam->updateForce(0, &pos, &prev);
            cam->setEnableUpdatePos(false, 0);
            net.camPrevX = net.camAnchorX;
            net.camPrevY = net.camAnchorY;
        }

        // Silicon-verified P+ 3.2.1 soJostleModuleImpl ABI (0x80AF6950 / 0x80AF6948):
        //   *(j + 0x00) = soNullable vtable (+0x08 isNull()),
        //   *(j + 0x08) = soJostleModule vtable (+0x24 setFix(bool), +0x2C sleep(bool));
        //   r3 `this` is `j` (+0x00). Excludes stationary dummy from soJostleManager
        //   so aerials never shove the dummy across stage.
        static void setFighterJostleDisabled(Fighter* f, bool disable)
        {
            const soModuleEnumeration* m = game::fighterModules(f);
            if (m == NULL || !game::isRam(m->m_jostleModule))
            {
                return;
            }
            void* j = m->m_jostleModule;
            const u32* vtNull = reinterpret_cast<const u32*>(game::wordAt(j, 0x00));
            const u32* vtJostle = reinterpret_cast<const u32*>(game::wordAt(j, 0x08));
            if (!game::isRam(vtNull) || !game::isRam(vtJostle))
            {
                return;
            }
            const u32 isNullAddr = vtNull[0x08 / 4];
            if (!game::isRam(reinterpret_cast<const void*>(isNullAddr)))
            {
                return;
            }
            typedef bool (*IsNullFn)(void*);
            if (reinterpret_cast<IsNullFn>(isNullAddr)(j))
            {
                return;
            }
            typedef void (*BoolFn)(void*, bool);
            const u32 setFixAddr = vtJostle[0x24 / 4];
            const u32 sleepAddr = vtJostle[0x2C / 4];
            if (game::isRam(reinterpret_cast<const void*>(setFixAddr)))
            {
                reinterpret_cast<BoolFn>(setFixAddr)(j, disable);
            }
            if (game::isRam(reinterpret_cast<const void*>(sleepAddr)))
            {
                reinterpret_cast<BoolFn>(sleepAddr)(j, disable);
            }
        }

        // Native Brawl white intangibility flash (FitFighter.pac common effect 0):
        // pure-white 6f blink on m_colorBlend1.m_flash while keeping hurtboxes 100%
        // hittable (coexists cleanly with overlays.cpp's m_subColor).
        static void setFighterDummyFlash(Fighter* f, bool on)
        {
            const soModuleEnumeration* m = game::fighterModules(f);
            if (m == NULL)
            {
                return;
            }
            if (game::isRam(m->m_effectModule) && !m->m_effectModule->isNull())
            {
                if (on)
                {
                    if (!m->m_effectModule->isExistCommon(0))
                    {
                        m->m_effectModule->reqCommon(0.0f, 0);
                    }
                }
                else
                {
                    m->m_effectModule->removeCommon(0);
                }
            }
            if (!on && game::isRam(m->m_colorBlendModule) && !m->m_colorBlendModule->isNull())
            {
                m->m_colorBlendModule->offFlash(false);
            }
        }

        static void setStationaryDummyPair(const game::FighterRef& ref, bool on)
        {
            setNoReactPair(ref, on);
            Fighter* fs[2] = {ref.fighter, (ref.partner != ref.fighter) ? ref.partner : NULL};
            for (int k = 0; k < 2; k++)
            {
                if (game::isRam(fs[k]))
                {
                    setFighterJostleDisabled(fs[k], on);
                    setFighterDummyFlash(fs[k], on);
                }
            }
        }

        static void clearTransient(PracticeNet& net, const game::FighterRef* refs, int n, u8 mask)
        {
            u8 todo = static_cast<u8>(net.flags & mask);
            if (todo == 0u)
            {
                return;
            }
            if ((todo & kFlagTargetCam) != 0u)
            {
                releaseTargetCameraSubject(net, refs, n);
                todo &= static_cast<u8>(~kFlagTargetCam);
            }
            for (int i = 0; i < n; i++)
            {
                if (!refs[i].cpu)
                {
                    continue;
                }
                if ((todo & kFlagPsIntang) != 0u)
                {
                    clearWarpIntang(refs[i]);
                }
                if ((todo & kFlagNoReact) != 0u)
                {
                    setStationaryDummyPair(refs[i], false);
                }
            }
            net.flags &= static_cast<u8>(~todo);
        }

        static void updateStandby(PracticeNet& net, bool want, const game::FighterRef* refs, int n,
                                  const StageGeometry& geom, bool keepPrimaryCam = false, bool placeOnStage = true)
        {
            if (!want && (net.flags & kFlagStandby) == 0u)
            {
                return;
            }
            if (want)
            {
                clearTransient(net, refs, n, kFlagNoReact);
            }
            else
            {
                releaseTargetCameraSubject(net, refs, n);
            }
            net.flags = want ? static_cast<u8>(net.flags | kFlagStandby) : static_cast<u8>(net.flags & ~kFlagStandby);
            putCpuStandby(refs, n, want, geom, keepPrimaryCam, placeOnStage);
        }

        static void snapHumanToLedge(const game::FighterRef& hmn, const LedgeInfo& ledge, bool zeroGrabs, u8 startMode)
        {
            const soModuleEnumeration* ms[2] = {
                game::fighterModules(hmn.fighter),
                (hmn.partner != hmn.fighter) ? game::fighterModules(hmn.partner) : NULL
            };
            if (ms[0] == NULL)
            {
                return;
            }
            CliffHangBox box = {-4.0f, 9.0f, 10.0f, 10.0f};
            float ecbHalf = 3.5f;
            if (game::isRam(ms[0]->m_groundModule) && !ms[0]->m_groundModule->isNull())
            {
                ms[0]->m_groundModule->selectCliffHangData(0, 0);
                grCollStatus* cs = ms[0]->m_groundModule->getCollStatus(0);
                if (game::isRam(cs)
                    && game::isRamSpan(reinterpret_cast<u32>(cs) + kCollCliffBoxOffset, 16u))
                {
                    const float* f = reinterpret_cast<const float*>(reinterpret_cast<u32>(cs) + kCollCliffBoxOffset);
                    box.offsetX = f[0];
                    box.offsetY = f[1];
                    box.width = f[2];
                    box.height = f[3];
                }
                float lx = ms[0]->m_groundModule->getLeftPos(0).m_x;
                float rx = ms[0]->m_groundModule->getRightPos(0).m_x;
                float half = (rx - lx) * 0.5f;
                if (math::isFinitef(half) && half >= 1.5f && half <= 12.0f)
                {
                    ecbHalf = half;
                }
            }

            // Preserve LA-Basic[79] across refreshAirResources when P+ 5-Grab limit is active.
            int savedGrabs[2] = {0, 0};
            if (!zeroGrabs)
            {
                for (int k = 0; k < 2; k++)
                {
                    if (ms[k] != NULL && game::isRam(ms[k]->m_workManageModule))
                    {
                        savedGrabs[k] = ms[k]->m_workManageModule->getInt(kLaLedgeGrabs);
                    }
                }
            }

            float sx, sy;
            if (startMode == kLedgeStartOnLedge)
            {
                computeCliffSnapSpawn(ledge.x, ledge.y, ledge.dir, box, sx, sy);
            }
            else
            {
                float gravity = 0.10f;
                float maxFall = 2.0f;
                if (game::isRam(hmn.fighter->m_moduleAccesser))
                {
                    gravity = extraConstFloat(hmn.fighter->m_moduleAccesser, kParamGravity);
                    maxFall = extraConstFloat(hmn.fighter->m_moduleAccesser, kParamMaxFall);
                }
                computeCliffDropSpawn(ledge.x, ledge.y, ledge.dir, box, gravity, maxFall, ecbHalf, sx, sy);
            }
            placeFalling(hmn, sx, sy, i2f(main::settings().general.playerPercent), ledge.dir, true, false);

            for (int k = 0; k < 2; k++)
            {
                const soModuleEnumeration* fm = ms[k];
                if (fm == NULL)
                {
                    continue;
                }
                if (game::isRam(fm->m_controllerModule))
                {
                    fm->m_controllerModule->resetMainStick();
                    fm->m_controllerModule->resetFlickY();
                }
                if (game::isRam(fm->m_workManageModule))
                {
                    fm->m_workManageModule->offFlag(kLaDisableCliffCatch);
                    if (!zeroGrabs)
                    {
                        fm->m_workManageModule->setInt(savedGrabs[k], kLaLedgeGrabs);
                    }
                }
                if (game::isRam(fm->m_groundModule) && !fm->m_groundModule->isNull())
                {
                    fm->m_groundModule->setCorrect(soGroundShapeImpl::Correct_Air, 0);
                    fm->m_groundModule->setCliffCheck(soGroundShapeImpl::Cliff_Check_Always, 0);
                }
            }
            // Suppress carried-over held Down/stick via lab::onFighterPad until released
            // so holding Down across D-Pad Left/Right or auto-snap cannot fastfall-SD off ledge.
            lab::latchResetActionGuard(hmn.port, true);
        }

        static void resetSubsystems(bool exitStandby)
        {
            if (s_net == NULL)
            {
                return;
            }
            PracticeNet& net = *s_net;
            game::FighterRef refs[game::kMaxFighters];
            int n = game::listFighters(refs, game::kMaxFighters);
            if (exitStandby && !net.externalStandby && (net.flags & kFlagStandby) != 0u)
            {
                StageGeometry geom;
                liveGeometry(geom, false, false);
                updateStandby(net, false, refs, n, geom);
            }
            clearTransient(net, refs, n, kFlagTargetCam | kFlagPsIntang | kFlagNoReact);
            net.camAnchorValid = 0u;
            net.camAnchorCpu = NULL;
            u8 savedLedgeSide = net.sub.ledge.activeSide;
            memset(&net.sub, 0, sizeof(net.sub));
            for (int i = 0; i < game::kMaxFighters; i++)
            {
                net.sub.psCpu[i].rng = 0x6A09E667u + static_cast<u32>(i);
                net.sub.psCpu[i].cooldown = 20u;
                net.sub.target[i].patrolDir = 1.0f;
            }
            if (!exitStandby)
            {
                net.sub.ledge.activeSide = savedLedgeSide;
            }
            net.sub.ledge.rng = 0xBB67AE85u;
            net.sub.ledge.snapPending = 1u;
            net.sub.wdZone.dir = 1.0f;
            net.pendingDpad = 0u;
            net.padFresh = 1u;
            net.prevConn = 0u;
            net.flags &= static_cast<u8>(~kFlagFrameSnap);
        }
        TM_STATIC_ASSERT(sizeof(PracticeConfig) == 12, tm_practice_cfg_size);
        TM_STATIC_ASSERT(sizeof(ui::pages::PracticeMenuState) == 11, tm_practice_menu_size);
        TM_STATIC_ASSERT(offsetof(ui::pages::PracticeMenuState, wdTargetZone)
                             - offsetof(ui::pages::PracticeMenuState, psAttackMode)
                             == 8
                             && offsetof(PracticeConfig, wdTargetZone) - offsetof(PracticeConfig, psAttackMode) == 8,
                         tm_practice_menu_cfg_span);
        TM_STATIC_ASSERT(offsetof(ui::pages::PracticeMenuState, lcancelTarget)
                             - offsetof(ui::pages::PracticeMenuState, psAttackMode)
                             == offsetof(PracticeConfig, lcancelTarget) - offsetof(PracticeConfig, psAttackMode),
                         tm_practice_menu_cfg_mid);

        static void syncPracticeMenuFromCfg(const PracticeNet& net, bool syncActiveDrill)
        {
            ui::pages::PracticeMenuState* pm = ui::pages::practiceMenuState();
            if (syncActiveDrill)
            {
                pm->activeDrill = net.activeDrill;
            }
            memcpy(&pm->psAttackMode, &net.cfg.psAttackMode, 9);
            ui::menuScratch()[ui::kPsMoveScratchOffset] = net.cfg.psMovement;
            ui::menuScratch()[ui::kLedgeStartScratchOffset] = net.cfg.ledgeStartMode;
        }
    }

    void drillPracticeAttach()
    {
        memset(&s_netBuf, 0, sizeof(s_netBuf));
        PracticeNet* const net = &s_netBuf;
        s_net = net;
        if (net == NULL)
        {
            return;
        }
        memset(net, 0, sizeof(*net));
        practiceConfigDefaults(net->cfg);
#if TM_TEST_TELEMETRY
        net->debug.magic = kPracticeDebugMagic;
        net->debug.version = kPracticeDebugVersion;
#endif
        resetSubsystems(false);
        syncPracticeMenuFromCfg(*net, true);
#if TM_TEST_TELEMETRY
        TM_LOG("drill_practice: debug block at %08x\n", &net->debug);
#endif
    }

    namespace {
        static PracticeConfig s_fallbackCfg;
        static bool s_fallbackCfgInit = false;
    }

    void drillPracticeDetach()
    {
        if (s_net != NULL)
        {
            s_net->externalStandby = 0u;
        }
        resetSubsystems(true);
        s_net = NULL;
        memset(&s_fallbackCfg, 0, sizeof(s_fallbackCfg));
        s_fallbackCfgInit = false;
    }

    void drillPracticeSetExternalStandby(bool want)
    {
        if (s_net == NULL)
        {
            return;
        }
        PracticeNet& net = *s_net;
        net.externalStandby = want ? 1u : 0u;
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        StageGeometry& geom = net.cachedGeom;
        liveGeometry(geom, net.activeDrill == kPracticeDrillLedgedash, false);
        bool wantStandby = shouldSoloCpuStandby(net.activeDrill, net.cfg, net.externalStandby != 0u);
        updateStandby(net, wantStandby, refs, n, geom);
#if TM_TEST_TELEMETRY
        net.debug.cpuInStandby = (net.flags & kFlagStandby) != 0u ? 1u : 0u;
#endif
    }

    bool drillPracticeCpuInStandby()
    {
        return s_net != NULL && (s_net->flags & kFlagStandby) != 0u;
    }

    void drillPracticeReset()
    {
        ui::menuScratch()[ui::kLedgeDismissScratchOffset]++;
        resetSubsystems(false);
    }

    void drillPracticeSetActiveDrill(u8 drillId)
    {
        PracticeNet* const net = s_net;
        if (net == NULL)
        {
            return;
        }
        u8 clean = clampPracticeDrillId(drillId);
        bool wantStandby = shouldSoloCpuStandby(clean, net->cfg, net->externalStandby != 0u);
        if (clean != net->activeDrill)
        {
            net->activeDrill = clean;
#if TM_TEST_TELEMETRY
            net->debug.activeDrill = clean;
#endif
            ui::menuScratch()[ui::kLedgeDismissScratchOffset]++;
            resetSubsystems(clean == kPracticeDrillNone || !wantStandby);
        }
        else if (!wantStandby && (net->flags & kFlagStandby) != 0u)
        {
            resetSubsystems(true);
        }
        if (wantStandby)
        {
            net->flags |= kFlagStandby;
        }
        else
        {
            net->flags &= ~kFlagStandby;
        }
        syncPracticeMenuFromCfg(*net, true);
    }

    void drillPracticeApplyMenu()
    {
        PracticeNet* const net = s_net;
        if (net == NULL)
        {
            return;
        }
        PracticeConfig prev = net->cfg;
        const ui::pages::PracticeMenuState* pm = ui::pages::practiceMenuState();
        memcpy(&net->cfg.psAttackMode, &pm->psAttackMode, 9);
        net->cfg.psMovement = ui::menuScratch()[ui::kPsMoveScratchOffset];
        net->cfg.ledgeStartMode = ui::menuScratch()[ui::kLedgeStartScratchOffset];
        sanitizePracticeConfig(net->cfg);
        if (net->cfg.psAttackMode != prev.psAttackMode || net->cfg.psHeight != prev.psHeight
            || net->cfg.psMovement != prev.psMovement)
        {
            for (int i = 0; i < game::kMaxFighters; i++)
            {
                psCpuStateReset(net->sub.psCpu[i]);
            }
        }
        if (net->cfg.lcancelTarget != prev.lcancelTarget || net->cfg.floatDjcTarget != prev.floatDjcTarget)
        {
            for (int i = 0; i < game::kMaxFighters; i++)
            {
                memset(&net->sub.target[i], 0, sizeof(net->sub.target[i]));
                net->sub.target[i].patrolDir = 1.0f;
            }
        }
        if (net->cfg.ledgeResetSide != prev.ledgeResetSide || net->cfg.ledgeInvulnLimit != prev.ledgeInvulnLimit
            || net->cfg.ledgeStartMode != prev.ledgeStartMode)
        {
            net->sub.ledge.snapPending = 1u;
            net->sub.ledge.waitGrace = 0u;
            net->sub.ledge.snapRetries = 0u;
        }
        if (net->cfg.ledgeAutoReset != prev.ledgeAutoReset)
        {
            if (net->cfg.ledgeAutoReset == 0u)
            {
                net->sub.ledge.waitGrace = 0u;
                if (net->sub.ledge.snapCount > 0u)
                {
                    net->sub.ledge.snapPending = 0u;
                }
            }
            else
            {
                const int hmnSt = net->cachedHmn.status;
                const bool onLedge = (hmnSt >= 0x73 && hmnSt <= 0x75);
                if (!onLedge)
                {
                    net->sub.ledge.snapPending = 1u;
                    net->sub.ledge.waitGrace = 0u;
                    net->sub.ledge.snapRetries = 0u;
                }
            }
        }
        if (net->cfg.wdTargetZone != prev.wdTargetZone)
        {
            memset(&net->sub.wdZone, 0, sizeof(net->sub.wdZone));
            net->sub.wdZone.dir = 1.0f;
        }
        // Preserve pm->activeDrill so Reset Drill Settings during external-standby
        // modes (e.g. Break the Targets! = 17) never clobbers Exit Drill / menu tab.
        syncPracticeMenuFromCfg(*net, false);
    }

    PracticeConfig& drillPracticeConfig()
    {
        if (s_net == NULL)
        {
            if (!s_fallbackCfgInit)
            {
                practiceConfigDefaults(s_fallbackCfg);
                s_fallbackCfgInit = true;
            }
            return s_fallbackCfg;
        }
        return s_net->cfg;
    }

    bool drillPracticeClaimsDpadLR() { return s_net != NULL && s_net->activeDrill == kPracticeDrillLedgedash; }
    bool drillPracticeClaimsDpadDown() { return false; }

    void drillPracticeSyncTargetAnchor(int playerNo, float x, float y, float lr)
    {
        if (s_net == NULL || playerNo < 0 || playerNo >= game::kMaxFighters)
        {
            return;
        }
        TargetCpuState& ts = s_net->sub.target[playerNo];
        ts.anchorX = x;
        ts.anchorY = y;
        ts.anchorLr = lr != 0.0f ? lr : -1.0f;
        ts.anchorValid = true;
    }
    const WdZoneState* drillPracticeWdZone() { return s_net != NULL ? &s_net->sub.wdZone : NULL; }
#if TM_TEST_TELEMETRY
    const DrillPracticeDebugBlock* drillPracticeDebugBlock() { return s_net != NULL ? &s_net->debug : NULL; }
#endif

    bool drillPracticeOnPad(u32 phase, gfPadStatus* pads)
    {
        if (s_net == NULL || pads == NULL)
        {
            return false;
        }
        PracticeNet& net = *s_net;
        game::MatchState m = game::matchState();
        if (lab::menuOpen() || !m.running || !m.training || m.paused)
        {
            if (phase == iface::kPadsSystem)
            {
                memset(net.suppressMask, 0, sizeof(net.suppressMask));
                net.padFresh = 1u;
                net.prevConn = 0u;
            }
            return false;
        }
        u32 mask = (net.activeDrill == kPracticeDrillLedgedash) ? (game::kPadDLeft | game::kPadDRight) : 0u;
        if (mask == 0u)
        {
            return false;
        }

        bool allowMinus = !lab::minusBoundToFrameAdvance(m);
        bool consumed = false;
        for (int i = 0; i < kPorts; i++)
        {
            if (phase == iface::kPadsSystem)
            {
                bool conn = game::padConnectedInMatch(i, pads[i]);
                u8 bit = static_cast<u8>(1u << i);
                u32 ct = conn ? static_cast<u32>(pads[i].m_controllerType) : 0u;
                bool same = !net.padFresh && conn && (net.prevConn & bit) != 0u && ct == net.prevType[i];
                u32 held = conn ? pads[i].m_buttonsCurrentFrame.bits : 0u;
                u32 pressed = same ? (held & ~net.prevHeld[i]) : 0u;
                net.prevHeld[i] = held;
                net.prevType[i] = static_cast<u8>(ct);
                if (conn)
                {
                    net.prevConn |= bit;
                }
                else
                {
                    net.prevConn &= static_cast<u8>(~bit);
                }
                net.suppressMask[i] = same ? (net.suppressMask[i] & held) : 0u;
                if (conn && !game::bareDpadBlockedByModifier(ct, held)
                    && game::dpadModifierReady(ct, held, allowMinus))
                {
                    u32 hit = pressed & mask;
                    if (hit != 0u && (held & (game::kPadDDown | game::kPadDUp)) == 0u)
                    {
                        net.pendingDpad |= static_cast<u8>(hit & 7u);
                        net.suppressMask[i] |= hit;
                    }
                }
            }
            if (net.suppressMask[i] != 0u)
            {
                game::clearPadBits(pads[i], net.suppressMask[i]);
                consumed = true;
            }
        }
        if (phase == iface::kPadsSystem)
        {
            net.padFresh = 0u;
        }
        return consumed;
    }

    void drillPracticeFrame()
    {
        if (s_net == NULL)
        {
            return;
        }
        PracticeNet& net = *s_net;
#if TM_TEST_TELEMETRY
        DrillPracticeDebugBlock& dbg = net.debug;
#endif
        const u8 d = net.activeDrill;
        if (d == kPracticeDrillNone && net.externalStandby == 0u
            && (net.flags & (kFlagStandby | kFlagTargetCam | kFlagPsIntang | kFlagNoReact)) == 0u)
        {
            net.flags &= static_cast<u8>(~kFlagFrameSnap);
#if TM_TEST_TELEMETRY
            dbg.cpuInStandby = 0u;
            dbg.targetModeActive = 0u;
            dbg.psResolvedMode = static_cast<u8>(kPsAtkPhysical);
#endif
            return;
        }
        sanitizePracticeConfig(net.cfg);

        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        const u8 tMode = getTargetMode(net);
        StageGeometry& geom = net.cachedGeom;
        liveGeometry(geom, d == kPracticeDrillLedgedash, false);

        bool wantStandby = shouldSoloCpuStandby(d, net.cfg, net.externalStandby != 0u);
        bool keepTargetCam = wantStandby && ((net.flags & kFlagTargetCam) != 0u);
        bool placeOnExit = (tMode == kTargetOff && d != kPracticeDrillPowershield);
        updateStandby(net, wantStandby, refs, n, geom, keepTargetCam, placeOnExit);

        const game::FighterRef* hmn = NULL;
        bool anyProj = false;
        for (int i = 0; i < n; i++)
        {
            if (!refs[i].cpu)
            {
                if (hmn == NULL)
                {
                    hmn = &refs[i];
                }
            }
            else if (d == kPracticeDrillPowershield && net.cfg.psAttackMode == kPsAtkProjectile
                     && findProjectileProfile(game::fighterKind(refs[i].entryId, false)) != NULL)
            {
                anyProj = true;
                const soModuleEnumeration* cm = game::fighterModules(refs[i].fighter);
                if (cm != NULL && game::isRam(cm->m_collisionHitModule))
                {
                    cm->m_collisionHitModule->setXluFrameGlobal(4, 0);
                }
                if (refs[i].partner != NULL && refs[i].partner != refs[i].fighter)
                {
                    const soModuleEnumeration* pm = game::fighterModules(refs[i].partner);
                    if (pm != NULL && game::isRam(pm->m_collisionHitModule))
                    {
                        pm->m_collisionHitModule->setXluFrameGlobal(4, 0);
                    }
                }
                net.flags |= kFlagPsIntang;
            }
        }

        bool snapOk = (hmn != NULL) && game::readState(*hmn, net.cachedHmn);
        net.flags = snapOk ? static_cast<u8>(net.flags | kFlagFrameSnap) : static_cast<u8>(net.flags & ~kFlagFrameSnap);
        const soModuleEnumeration* hm = snapOk ? game::fighterModules(hmn->fighter) : NULL;
#if TM_TEST_TELEMETRY
        dbg.cpuInStandby = (net.flags & kFlagStandby) != 0u ? 1u : 0u;
        dbg.targetModeActive = tMode;
        dbg.psResolvedMode = anyProj ? static_cast<u8>(kPsAtkProjectile) : static_cast<u8>(kPsAtkPhysical);
#endif
        if (d == kPracticeDrillNone || hm == NULL)
        {
            if (d == kPracticeDrillNone)
            {
                if (net.externalStandby != 0u && wantStandby && hmn != NULL && snapOk && breakTargetsCameraEnabled())
                {
                    // Option C (Break the Targets!): leave P1's soCameraModule 100%
                    // untouched and smoothly glide the hidden CPU's native cmSubject
                    // to the live targets' centroid so Brawl's cmAIController frames
                    // P1 + targets like a relaxed 1v1 with zero wobble or whip.
                    float gx = 0.0f, gy = 0.0f;
                    bool hasGoal = breakTargetsCameraGoal(gx, gy);
                    applyTargetCameraSubject(net, refs, n, hasGoal, gx, gy);
                    clearTransient(net, refs, n, kFlagPsIntang | kFlagNoReact);
                }
                else
                {
                    clearTransient(net, refs, n, kFlagTargetCam | kFlagPsIntang | kFlagNoReact);
                }
            }
            return;
        }

        const game::FighterState& hmnFs = net.cachedHmn;
        if (shouldRefillHumanShield(d))
        {
            cpu::setShieldHealth(hmn->fighter, static_cast<float>(cpu::kShieldFull));
            if (hmn->partner != NULL && hmn->partner != hmn->fighter)
            {
                cpu::setShieldHealth(hmn->partner, static_cast<float>(cpu::kShieldFull));
            }
        }
        bool wantWdZoneCam = (wantStandby && d == kPracticeDrillWavedash && net.cfg.wdTargetZone != 0u);
        clearTransient(net, refs, n,
                       static_cast<u8>((!wantWdZoneCam ? kFlagTargetCam : 0u)
                                       | (!anyProj ? kFlagPsIntang : 0u)
                                       | (tMode != kTargetStationary ? kFlagNoReact : 0u)));

        int p1Slot = -1;
        if (d == kPracticeDrillLedgedash || d == kPracticeDrillWavedash)
        {
            for (int i = 0; i < game::kMaxTracked; i++)
            {
                const game::Tracked* t = game::tracked(i);
                if (t != NULL && t->used && !t->partner && t->entryId == hmn->entryId)
                {
                    p1Slot = i;
                    break;
                }
            }
        }

        // ---- 2. Ledgedash: Active Cliff-Hang Box Snap (Pure Native 1P Cam) --
        if (d == kPracticeDrillLedgedash)
        {
            LedgeDriverState& ldg = net.sub.ledge;
            const LedgeCoreState* ls = p1Slot >= 0 ? coreDrillLedgeState(p1Slot) : NULL;
            const LedgeInfo& curLedge = (ldg.activeSide == 0u) ? geom.leftLedge : geom.rightLedge;
            const u8 missLedgeMask = static_cast<u8>((stageHasLedgeSide(geom, 0) ? 0u : 1u)
                                                     | (stageHasLedgeSide(geom, 1) ? 0u : 2u));
            ldg.rng ^= game::frameCounter() * 0x9E3779B9u;

            LedgeDriverInput lin;
            lin.hmnStatus = hmnFs.status;
            lin.hmnOutOfPlay = game::outOfPlay(hmnFs.status, true);
            lin.hmnY = hmnFs.y;
            lin.ledgeY = geom.hasLedges ? curLedge.y : 0.0f;
            lin.ledgeSeq = ls != NULL ? ls->seq : 0u;
            lin.lastLedgeOutcome = ls != NULL ? ls->last.outcome : 0u;
            lin.dpadLeftEdge = (net.pendingDpad & 1u) != 0u;
            lin.dpadRightEdge = (net.pendingDpad & 2u) != 0u;
            lin.missingLedgeMask = missLedgeMask;
            net.pendingDpad &= static_cast<u8>(~3u);

            LedgeDriverAction lact;
            stepLedgeDriver(lin, net.cfg, ldg, lact);
#if TM_TEST_TELEMETRY
            dbg.ledgeActiveSide = ldg.activeSide;
            dbg.ledgeSnapCount = ldg.snapCount;
#endif

            if (game::isRam(hm->m_workManageModule))
            {
                if (lact.holdCliffTimer)
                {
                    if (hm->m_workManageModule->getInt(kRaCliffFallTimer) < 120)
                    {
                        hm->m_workManageModule->setInt(180, kRaCliffFallTimer);
                    }
                    hm->m_workManageModule->offFlag(kRaCliffAutoFallBit);
                }
                if (lact.clearGrabCounter)
                {
                    hm->m_workManageModule->setInt(0, kLaLedgeGrabs);
                }
            }
            if (stageHasLedgeSide(geom, ldg.activeSide) && lact.doSnap
                && hmnFs.status != game::kStatusDead && hmnFs.status != game::kStatusStandby)
            {
                const LedgeInfo& clg = (ldg.activeSide == 0u) ? geom.leftLedge : geom.rightLedge;
                // Every auto-reset or D-Pad snap begins a fresh rep with 0 ledge grabs;
                // manual in-rep regrabs still obey P+ 5-Grab Limit unless Unlimited is set.
                snapHumanToLedge(*hmn, clg, true, net.cfg.ledgeStartMode);
                coreDrillEnginesRepReset();
            }
        }
        // ---- 3. Wavedash / Waveland: GX Target Zone & Native Target Subject -
        else if (d == kPracticeDrillWavedash)
        {
            WdZoneState& z = net.sub.wdZone;
            if (net.cfg.wdTargetZone == 0u)
            {
                z.active = 0u;
                z.fxFrames = 0u;
                z.fxKind = kWdZoneNone;
            }
            else
            {
                const WdCoreState* ws = p1Slot >= 0 ? coreDrillWavedashState(p1Slot) : NULL;
                if (ws != NULL && !z.syncedSeq)
                {
                    z.lastSeenWdSeq = ws->seq;
                    z.syncedSeq = 1u;
                }
                wdZoneTickFx(z);
                bool respawn = wdZoneTickFlash(z);
                if (!z.active || respawn)
                {
                    float brake = 0.08f, walkMax = 1.5f;
                    if (game::isRam(hmn->fighter->m_moduleAccesser))
                    {
                        brake = extraConstFloat(hmn->fighter->m_moduleAccesser, kParamGroundBrake);
                        walkMax = extraConstFloat(hmn->fighter->m_moduleAccesser, kParamWalkSpeedMax);
                    }
                    spawnWavedashZone(z, hmnFs.x, hmnFs.y, fighterFacing(hm), brake, geom, walkMax);
                }
                if (ws != NULL && ws->seq != z.lastSeenWdSeq)
                {
                    z.lastSeenWdSeq = ws->seq;
                    scoreWavedashZone(z, hmnFs.x, ws->last.outcome == kWdOutcomeSuccess);
                }
                if (z.active && wantWdZoneCam)
                {
                    applyTargetCameraSubject(net, refs, n, true, 0.5f * (z.minX + z.maxX), z.y + 8.0f);
                }
                else
                {
                    releaseTargetCameraSubject(net, refs, n);
                }
            }
#if TM_TEST_TELEMETRY
            dbg.wdZoneActive = z.active;
            dbg.wdZoneLastOutcome = z.lastOutcome;
            dbg.wdZoneAttempts = z.attempts;
            dbg.wdZoneHits = z.hits;
            dbg.wdZoneStreak = z.streak;
            dbg.wdZoneBestStreak = z.bestStreak;
            dbg.wdZoneMinX = z.minX;
            dbg.wdZoneMaxX = z.maxX;
            dbg.wdZoneY = z.y;
#endif
        }
        // ---- 4. Powershield: Instant Initial & Post-KO Rep Spacing ----------
        else if (d == kPracticeDrillPowershield)
        {
            for (int i = 0; i < n; i++)
            {
                if (!refs[i].cpu || !game::isRam(refs[i].fighter))
                {
                    continue;
                }
                int p = refs[i].playerNo;
                PsCpuState& ps = net.sub.psCpu[(p >= 0 && p < game::kMaxFighters) ? p : 0];
                game::FighterState cfs;
                if (!game::readState(refs[i], cfs)
                    || cfs.status == game::kStatusDead || cfs.status == game::kStatusStandby)
                {
                    continue;
                }
                int cKind = game::fighterKind(refs[i].entryId, false);
                if (cKind == 0x23 && net.cfg.psAttackMode == kPsAtkProjectile)
                {
                    // Keep R.O.B.'s Robo Beam (LA-Float[19]) charged so Fast/Medium cadence never duds.
                    const soModuleEnumeration* cm = game::fighterModules(refs[i].fighter);
                    if (cm != NULL && game::isRam(cm->m_workManageModule)
                        && cm->m_workManageModule->getFloat(0x11000013) < 180.0f)
                    {
                        cm->m_workManageModule->setFloat(180.0f, 0x11000013);
                    }
                }
                if (!ps.placed || game::outOfPlay(cfs.status, true))
                {
                    const ProjectileProfile* prof = (net.cfg.psAttackMode == kPsAtkProjectile)
                                                        ? findProjectileProfile(cKind)
                                                        : NULL;
                    float dist = prof != NULL ? static_cast<float>(prof->spacing) : psPhysicalJabRange(cKind);
                    float ax = 0.0f, ay = 0.0f, alr = -1.0f;
                    computeTargetAnchor(hmnFs.x, fighterFacing(hm), dist, geom, ax, ay, alr);
                    placeCpuStanding(refs[i], ax, ay, alr, false);
                    ps.placed = 1u;
                }
            }
        }
        // ---- 5. L-Cancel & Float/Hover/DJC: Target Management ---------------
        else if (tMode != kTargetOff)
        {
            net.pendingDpad &= static_cast<u8>(~4u);

            for (int i = 0; i < n; i++)
            {
                if (!refs[i].cpu || !game::isRam(refs[i].fighter))
                {
                    continue;
                }
                int p = refs[i].playerNo;
                TargetCpuState& ts = net.sub.target[(p >= 0 && p < game::kMaxFighters) ? p : 0];
                if (tMode == kTargetShielding)
                {
                    cpu::setShieldHealth(refs[i].fighter, static_cast<float>(cpu::kShieldFull));
                }
                else if (tMode == kTargetStationary)
                {
                    setStationaryDummyPair(refs[i], true);
                    net.flags |= kFlagNoReact;
                }
                game::FighterState cfs;
                if (!game::readState(refs[i], cfs)
                    || cfs.status == game::kStatusDead || cfs.status == game::kStatusStandby)
                {
                    continue;
                }
                bool needPlace = !ts.anchorValid;
                bool resetSlot = needPlace;
                if (needPlace)
                {
                    computeTargetAnchor(hmnFs.x, fighterFacing(hm), 12.0f, geom, ts.anchorX, ts.anchorY, ts.anchorLr);
                    ts.anchorValid = true;
                }
                else if (tMode == kTargetStationary || tMode == kTargetShielding || tMode == kTargetMoving)
                {
                    needPlace = game::outOfPlay(cfs.status, true);
                }
                if (needPlace)
                {
                    placeCpuStanding(refs[i], ts.anchorX, ts.anchorY, ts.anchorLr, resetSlot);
                }
            }
        }
    }

    bool drillPracticeCpuStep(const cpu::Owner& who, const cpu::View& v, Fighter* f, cpu::Frame& out, u32 lastButtons)
    {
        (void)lastButtons;
        if (s_net == NULL || !who.cpu || f == NULL)
        {
            return false;
        }
        PracticeNet& net = *s_net;
        if ((net.flags & kFlagStandby) != 0u)
        {
            out.buttons = 0u;
            out.x = out.y = 0.0f;
            return true;
        }
        if (who.sub)
        {
            return false;
        }
        const u8 d = net.activeDrill;
        if (d == kPracticeDrillNone)
        {
            return false;
        }
        if ((net.flags & kFlagFrameSnap) == 0u)
        {
            return false;
        }

        const int slot = (who.playerNo >= 0 && who.playerNo < game::kMaxFighters) ? who.playerNo : 0;
        const float floorL = net.cachedGeom.floor.valid ? net.cachedGeom.floor.leftX : -68.0f;
        const float floorR = net.cachedGeom.floor.valid ? net.cachedGeom.floor.rightX : 68.0f;
        const bool canAct = cpu::canAct(v);
        const bool cpuOop = game::outOfPlay(v.status, true);
        bool act = false;
        u32 btn = 0u;
        float sx = 0.0f;
        float sy = 0.0f;

        if (d == kPracticeDrillPowershield)
        {
            PsCpuState& ps = net.sub.psCpu[slot];
            if (v.hitstun > 0 || v.hitlag > 0 || cpuOop || (ps.phase == kPsCpuIdle && v.air))
            {
                if (v.hitstun > 0 || v.hitlag > 0 || cpuOop)
                {
                    ps.phase = kPsCpuIdle;
                    ps.timer = 0u;
                }
                return false;
            }
            ps.rng ^= game::frameCounter() * 0x9E3779B9u + static_cast<u32>(slot);
            PsCpuInput in;
            memset(&in, 0, sizeof(in));
            in.cpuFtKind = game::fighterKind(who.entryId, who.sub);
            in.cpuStatus = v.status;
            in.cpuAir = v.air;
            in.cpuCanAct = canAct;
            in.cpuOutOfPlay = cpuOop;
            in.hmnOutOfPlay = game::outOfPlay(net.cachedHmn.status, true);
            in.cpuX = v.x;
            in.cpuLr = v.lr;
            in.hmnX = net.cachedHmn.x;
            in.floorLeft = floorL;
            in.floorRight = floorR;
            const soModuleEnumeration* cm = game::fighterModules(f);
            if (cm != NULL)
            {
                if (game::isRam(cm->m_itemManageModule))
                {
                    in.cpuHoldingItem = cm->m_itemManageModule->isHaveItem(0u);
                }
                if (in.cpuFtKind == 0x19 && game::isRam(cm->m_generateArticleManageModule))
                {
                    const void* arr = reinterpret_cast<const void*>(
                        game::wordAt(cm->m_generateArticleManageModule, 0x2Cu));
                    const void* vt = game::isRam(arr) ? reinterpret_cast<const void*>(game::wordAt(arr, 0u)) : NULL;
                    typedef s32 (*ListSizeFn)(const void*);
                    ListSizeFn szFn = game::isRamWord(vt, 0x14u)
                                          ? reinterpret_cast<ListSizeFn>(game::wordAt(vt, 0x14u))
                                          : NULL;
                    if (game::isRam(reinterpret_cast<const void*>(szFn)))
                    {
                        in.cpuNeedPrep = (szFn(arr) == 0);
                    }
                }
            }
            PsCpuOutput po;
            stepPsPracticeCpu(in, net.cfg, ps, po);
#if TM_TEST_TELEMETRY
            net.debug.psResolvedHeight = ps.resolvedHeight;
#endif
            act = po.active;
            btn = po.buttons;
            sx = po.stickX;
            sy = po.stickY;
        }
        else
        {
            const u8 tMode = getTargetMode(net);
            if (tMode != kTargetOff)
            {
                if ((tMode == kTargetShielding && (v.hitstun > 0 || v.air))
                    || (tMode == kTargetMoving && (v.hitstun > 0 || v.hitlag > 0 || v.air)))
                {
                    return false;
                }
                TargetCpuInput tin;
                tin.targetMode = tMode;
                tin.cpuAir = v.air;
                tin.cpuCanAct = canAct;
                tin.cpuOutOfPlay = cpuOop;
                tin.cpuX = v.x;
                tin.cpuLr = v.lr;
                tin.hmnX = net.cachedHmn.x;
                tin.floorLeft = floorL;
                tin.floorRight = floorR;
                TargetCpuOutput to;
                stepTargetCpu(tin, net.sub.target[slot], to);
                act = to.active;
                btn = to.buttons;
                sx = to.stickX;
            }
        }
        if (act)
        {
            out.buttons = btn;
            out.x = sx;
            out.y = sy;
        }
        return act;
    }

    // Called from extra::onRender on every 2D render frame (before matchHudApply)
    // so solo modes park the CPU and suppress its 0% / portrait as soon as
    // fighters spawn (even during "READY... GO!", before match.running flips),
    // keep P2's HUD hidden during Frame Advance freezes and behind the Drill
    // End-Screen Modal, and restore cleanly after solo standby ends.
    void drillPracticeApplyHudVisibility(const game::MatchState& match)
    {
        if (s_net == NULL)
        {
            return;
        }
        PracticeNet& net = *s_net;
        if (!match.running)
        {
            bool wantStandby = shouldSoloCpuStandby(net.activeDrill, net.cfg, net.externalStandby != 0u);
            if (wantStandby)
            {
                game::FighterRef refs[game::kMaxFighters];
                int n = game::listFighters(refs, game::kMaxFighters);
                if (n > 0)
                {
                    liveGeometry(net.cachedGeom, net.activeDrill == kPracticeDrillLedgedash, false);
                    updateStandby(net, true, refs, n, net.cachedGeom, false);
                }
            }
            return;
        }
        if ((net.flags & kFlagStandby) == 0u)
        {
            return;
        }
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        for (int i = 0; i < n; i++)
        {
            if (refs[i].cpu)
            {
                ui::hidePlayerDamageHud(refs[i].playerNo);
            }
        }
    }

    namespace {
        inline void wdVtx3d(float x, float y, float z, gfx::Rgba col)
        {
            WGPIPE.f = x;
            WGPIPE.f = y;
            WGPIPE.f = z;
            WGPIPE.ui = col;
        }

        inline gfx::Rgba wdWithAlpha(gfx::Rgba rgb, u8 a)
        {
            return (rgb & 0xFFFFFF00u) | static_cast<gfx::Rgba>(a);
        }

        static gfx::Rgba wdBrightenRgb(gfx::Rgba rgb)
        {
            u32 r = (rgb >> 24) & 0xFFu;
            u32 g = (rgb >> 16) & 0xFFu;
            u32 b = (rgb >> 8) & 0xFFu;
            r += ((255u - r) * 108u) >> 8;
            g += ((255u - g) * 108u) >> 8;
            b += ((255u - b) * 108u) >> 8;
            return (r << 24) | (g << 16) | (b << 8);
        }

        static void wdUnitPoint24(int idx, float& ox, float& oz)
        {
            static const float kCos24[7] = {
                1.0f, 0.9659258f, 0.8660254f, 0.7071068f, 0.5f, 0.2588190f, 0.0f
            };
            int i = idx % 24;
            if (i < 0) i += 24;
            int q = i / 6;
            int k = i % 6;
            float a = kCos24[k];
            float b = kCos24[6 - k];
            if (q == 0)
            {
                ox = a;
                oz = b;
            }
            else if (q == 1)
            {
                ox = -b;
                oz = a;
            }
            else if (q == 2)
            {
                ox = -a;
                oz = -b;
            }
            else
            {
                ox = b;
                oz = -a;
            }
        }
    }

    // Draws the Wavedash / Waveland target zone as a true 3D horizontal floor
    // pad (z = -9u..+9u at y + 0.15u) receding in Brawl's 3D camera, with crisp
    // rails, upward-fading corner light curtains, a 12f emerald floor shockwave
    // ring on hit, and a 3D foot-stop tick + directional chevron on miss.
    void drillPracticeDraw(const game::MatchState& match)
    {
        if (s_net == NULL || !match.running || match.paused || lab::menuOpen())
        {
            return;
        }
        PracticeNet& net = *s_net;
        const WdZoneState& z = net.sub.wdZone;
        if (net.activeDrill != kPracticeDrillWavedash || net.cfg.wdTargetZone == 0u || !z.active)
        {
            return;
        }
        gfCameraManager* camMgr = beginWorld3dPass();
        if (camMgr == NULL)
        {
            return;
        }
        GXSetZMode(TRUE, GX_LEQUAL, FALSE);

        const u8 cbMode = ui::activeColorblindMode();
        const int stateIdx = z.flashFrames > 0u ? (z.lastOutcome == kWdZoneHit ? 1 : 2) : 0;
        gfx::Rgba baseRgb = ui::gradeColor(ui::kGradeOkay, cbMode) & 0xFFFFFF00u;
        if (stateIdx == 1)
        {
            baseRgb = ui::gradeColor(ui::kGradeGood, cbMode) & 0xFFFFFF00u;
        }
        else if (stateIdx == 2)
        {
            baseRgb = ui::stateColor(ui::kStateColorStrike, cbMode) & 0xFFFFFF00u;
        }
        const gfx::Rgba hiRgb = wdBrightenRgb(baseRgb);
        const float pulse = z.flashFrames > 0u ? (i2f(z.flashFrames) / i2f(kWdZoneFlashFrames)) : 0.0f;

        const float x0 = z.minX;
        const float x1 = z.maxX;
        const float padW = x1 - x0;
        const float zBack = -9.0f;
        const float zFront = 9.0f;
        const float yFloor = z.y + 0.15f;
        const float yRail = yFloor + 0.03f;
        const float yLine = yFloor + 0.06f;

        // 1. Translucent horizontal stage-floor fill (~27-34% idle alpha, boosted on pulse).
        const u8 fillBackA = static_cast<u8>(0x44u + static_cast<u32>(pulse * 34.0f));
        const u8 fillFrontA = static_cast<u8>(0x56u + static_cast<u32>(pulse * 38.0f));
        const gfx::Rgba colFillBack = wdWithAlpha(baseRgb, fillBackA);
        const gfx::Rgba colFillFront = wdWithAlpha(baseRgb, fillFrontA);
        GXBegin(GX_QUADS, GX_VTXFMT1, 4);
        wdVtx3d(x0, yFloor, zBack, colFillBack);
        wdVtx3d(x1, yFloor, zBack, colFillBack);
        wdVtx3d(x1, yFloor, zFront, colFillFront);
        wdVtx3d(x0, yFloor, zFront, colFillFront);
        GXEnd();

        // 2. Crisp horizontal perimeter rails (front/back + left/right landing boundaries).
        const float railZ = 0.65f;
        float railX = 0.55f;
        if (padW > 0.0f && railX > padW * 0.25f)
        {
            railX = padW * 0.25f;
        }
        const gfx::Rgba colRailFront = wdWithAlpha(baseRgb, 0xE8u);
        const gfx::Rgba colRailBack = wdWithAlpha(baseRgb, 0xB8u);
        const gfx::Rgba colSideFront = wdWithAlpha(hiRgb, 0xF0u);
        const gfx::Rgba colSideBack = wdWithAlpha(hiRgb, 0xC4u);
        GXBegin(GX_QUADS, GX_VTXFMT1, 16);
        // Front rail
        wdVtx3d(x0, yRail, zFront - railZ, colRailFront);
        wdVtx3d(x1, yRail, zFront - railZ, colRailFront);
        wdVtx3d(x1, yRail, zFront, colRailFront);
        wdVtx3d(x0, yRail, zFront, colRailFront);
        // Back rail
        wdVtx3d(x0, yRail, zBack, colRailBack);
        wdVtx3d(x1, yRail, zBack, colRailBack);
        wdVtx3d(x1, yRail, zBack + railZ, colRailBack);
        wdVtx3d(x0, yRail, zBack + railZ, colRailBack);
        // Left boundary rail
        wdVtx3d(x0, yRail, zBack + railZ, colSideBack);
        wdVtx3d(x0 + railX, yRail, zBack + railZ, colSideBack);
        wdVtx3d(x0 + railX, yRail, zFront - railZ, colSideFront);
        wdVtx3d(x0, yRail, zFront - railZ, colSideFront);
        // Right boundary rail
        wdVtx3d(x1 - railX, yRail, zBack + railZ, colSideBack);
        wdVtx3d(x1, yRail, zBack + railZ, colSideBack);
        wdVtx3d(x1, yRail, zFront - railZ, colSideFront);
        wdVtx3d(x1 - railX, yRail, zFront - railZ, colSideFront);
        GXEnd();

        // Outer floor rim highlight stroke (2.3px at 480i CRT, zero black casing).
        const gfx::Rgba colRimFront = wdWithAlpha(hiRgb, 0xF4u);
        const gfx::Rgba colRimBack = wdWithAlpha(hiRgb, 0xC0u);
        GXSetLineWidth(14, 0);
        GXBegin(GX_LINESTRIP, GX_VTXFMT1, 5);
        wdVtx3d(x0, yLine, zFront, colRimFront);
        wdVtx3d(x1, yLine, zFront, colRimFront);
        wdVtx3d(x1, yLine, zBack, colRimBack);
        wdVtx3d(x0, yLine, zBack, colRimBack);
        wdVtx3d(x0, yLine, zFront, colRimFront);
        GXEnd();

        // 3. Thin upward-fading corner light curtains (4.6u tall, smooth fade to 0 at top).
        const float curtainH = 4.6f;
        float finX = padW * 0.24f;
        if (finX < 1.2f) finX = 1.2f;
        if (finX > 2.6f) finX = 2.6f;
        const float finZ = 2.8f;
        const float corners[4][4] = {
            {x0, zFront,  1.0f, -1.0f},
            {x1, zFront, -1.0f, -1.0f},
            {x0, zBack,   1.0f,  1.0f},
            {x1, zBack,  -1.0f,  1.0f}
        };
        const gfx::Rgba colTop = wdWithAlpha(baseRgb, 0x00u);
        GXBegin(GX_QUADS, GX_VTXFMT1, 32);
        for (int c = 0; c < 4; c++)
        {
            const bool isFront = (c < 2);
            const float cx = corners[c][0];
            const float cz = corners[c][1];
            const float sx = corners[c][2];
            const float sz = corners[c][3];
            const u8 baseA = static_cast<u8>((isFront ? 0x76u : 0x52u)
                                             + static_cast<u32>(pulse * (isFront ? 36.0f : 26.0f)));
            const u8 tipA = static_cast<u8>((static_cast<u32>(baseA) * 140u) >> 8);
            const gfx::Rgba colCorner = wdWithAlpha(baseRgb, baseA);
            const gfx::Rgba colTip = wdWithAlpha(baseRgb, tipA);
            // X-axis curtain fin
            wdVtx3d(cx, yFloor, cz, colCorner);
            wdVtx3d(cx + sx * finX, yFloor, cz, colTip);
            wdVtx3d(cx + sx * finX, yFloor + curtainH, cz, colTop);
            wdVtx3d(cx, yFloor + curtainH, cz, colTop);
            // Z-axis curtain fin
            wdVtx3d(cx, yFloor, cz, colCorner);
            wdVtx3d(cx, yFloor, cz + sz * finZ, colTip);
            wdVtx3d(cx, yFloor + curtainH, cz + sz * finZ, colTop);
            wdVtx3d(cx, yFloor + curtainH, cz, colTop);
        }
        GXEnd();

        // Slender vertical corner seam light filaments fading cleanly to 0 at top.
        const gfx::Rgba colSeamTop = wdWithAlpha(hiRgb, 0x00u);
        GXSetLineWidth(10, 0);
        GXBegin(GX_LINES, GX_VTXFMT1, 8);
        for (int c = 0; c < 4; c++)
        {
            const bool isFront = (c < 2);
            const float cx = corners[c][0];
            const float cz = corners[c][1];
            const gfx::Rgba colSeamBot = wdWithAlpha(hiRgb, isFront ? 0xCCu : 0x90u);
            wdVtx3d(cx, yFloor, cz, colSeamBot);
            wdVtx3d(cx, yFloor + curtainH, cz, colSeamTop);
        }
        GXEnd();

        // 4. Hit emerald floor shockwave ring (12f) OR Miss foot-stop tick + floor chevron.
        if (z.fxFrames > 0u && z.fxKind != kWdZoneNone)
        {
            const float fxA = wdZoneFxAlpha(z.fxKind, z.fxFrames, z.fxMaxFrames);
            if (fxA > 0.01f)
            {
                if (z.fxKind == kWdZoneHit)
                {
                    float rIn = 0.0f, rOut = 0.0f;
                    wdZoneHitRingRadii(z.fxFrames, z.fxMaxFrames, rIn, rOut);
                    const gfx::Rgba hitRgb = ui::gradeColor(ui::kGradeGood, cbMode) & 0xFFFFFF00u;
                    const gfx::Rgba hitHi = wdBrightenRgb(hitRgb);
                    const gfx::Rgba colOut = wdWithAlpha(hitRgb, static_cast<u8>(fxA * 236.0f));
                    const gfx::Rgba colIn = wdWithAlpha(hitRgb, static_cast<u8>(fxA * 28.0f));
                    const gfx::Rgba colRim = wdWithAlpha(hitHi, static_cast<u8>(fxA * 255.0f));
                    const float cx = z.fxFootX;
                    const float cy = z.fxPadY + 0.21f;

                    GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT1, 50);
                    for (int k = 0; k <= 24; k++)
                    {
                        float ux = 0.0f, uz = 0.0f;
                        wdUnitPoint24(k, ux, uz);
                        wdVtx3d(cx + ux * rOut, cy, uz * rOut, colOut);
                        wdVtx3d(cx + ux * rIn, cy, uz * rIn, colIn);
                    }
                    GXEnd();

                    GXSetLineWidth(14, 0);
                    GXBegin(GX_LINESTRIP, GX_VTXFMT1, 25);
                    for (int k = 0; k <= 24; k++)
                    {
                        float ux = 0.0f, uz = 0.0f;
                        wdUnitPoint24(k, ux, uz);
                        wdVtx3d(cx + ux * rOut, cy + 0.03f, uz * rOut, colRim);
                    }
                    GXEnd();
                }
                else
                {
                    const gfx::Rgba missRgb = ui::stateColor(ui::kStateColorStrike, cbMode) & 0xFFFFFF00u;
                    const gfx::Rgba missHi = wdBrightenRgb(missRgb);
                    const gfx::Rgba colFill = wdWithAlpha(missRgb, static_cast<u8>(fxA * 232.0f));
                    const gfx::Rgba colCore = wdWithAlpha(missHi, static_cast<u8>(fxA * 255.0f));
                    const float fx = z.fxFootX;
                    const float cy = z.fxPadY + 0.22f;
                    const float tickHalfX = 0.42f;
                    const float tickHalfZ = 4.4f;

                    // 3D foot-stop tick mark flat on the floor at the fighter's actual stop X.
                    GXBegin(GX_QUADS, GX_VTXFMT1, 4);
                    wdVtx3d(fx - tickHalfX, cy, -tickHalfZ, colFill);
                    wdVtx3d(fx + tickHalfX, cy, -tickHalfZ, colFill);
                    wdVtx3d(fx + tickHalfX, cy, tickHalfZ, colFill);
                    wdVtx3d(fx - tickHalfX, cy, tickHalfZ, colFill);
                    GXEnd();

                    GXSetLineWidth(14, 0);
                    GXBegin(GX_LINES, GX_VTXFMT1, 2);
                    wdVtx3d(fx, cy + 0.03f, -tickHalfZ, colCore);
                    wdVtx3d(fx, cy + 0.03f, tickHalfZ, colCore);
                    GXEnd();

                    // Clean directional floor chevron pointing toward the missed pad.
                    if (z.fxMissDir != 0.0f)
                    {
                        const float d = z.fxMissDir;
                        const float baseX = fx + d * 1.8f;
                        const float tipX = fx + d * 5.8f;
                        const float armW = 1.15f;
                        const float armZ = 3.6f;

                        GXBegin(GX_QUADS, GX_VTXFMT1, 8);
                        // Back arm
                        wdVtx3d(baseX, cy, -armZ, colFill);
                        wdVtx3d(baseX + d * armW, cy, -armZ, colFill);
                        wdVtx3d(tipX, cy, 0.0f, colFill);
                        wdVtx3d(tipX - d * armW, cy, 0.0f, colFill);
                        // Front arm
                        wdVtx3d(baseX + d * armW, cy, armZ, colFill);
                        wdVtx3d(baseX, cy, armZ, colFill);
                        wdVtx3d(tipX - d * armW, cy, 0.0f, colFill);
                        wdVtx3d(tipX, cy, 0.0f, colFill);
                        GXEnd();

                        GXSetLineWidth(14, 0);
                        GXBegin(GX_LINESTRIP, GX_VTXFMT1, 3);
                        wdVtx3d(baseX + d * armW, cy + 0.03f, -armZ, colCore);
                        wdVtx3d(tipX, cy + 0.03f, 0.0f, colCore);
                        wdVtx3d(baseX + d * armW, cy + 0.03f, armZ, colCore);
                        GXEnd();
                    }
                }
            }
        }

        endWorld3dPass(camMgr, true);
#if TM_TEST_TELEMETRY
        net.debug.drawCalls++;
#endif
    }
}
}
