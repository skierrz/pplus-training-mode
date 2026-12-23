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
#include "extra/drill_pplus_tech_engines.h"
#include "extra/drill_practice_driver.h"
#include "extra/fighter_mechanics.h"
#include "extra/fighter_swap.h"
#include "extra/frame_data.h"
#include "extra/hud_draw.h"
#include "extra/net_alloc.h"
#include "extra/pplus_recovery.h"
#include "extra/scenario_presets_core.h"
#include "extra/stage_geom.h"
#include "main/cpu/driver.h"
#include "main/cpu/options.h"
#include "main/cpu/view.h"
#include "main/display/input_display.h"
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
#include "shared/game/menu_sound.h"
#include "shared/game/pad_bits.h"
#include "shared/log.h"
#include "shared/per_char_bests.h"
#include "shared/telemetry.h"
#include "shared/version.h"

#include "extra/scenario_presets_internal.h"

namespace tm {
namespace extra {
    using namespace scen_detail;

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


    // BrawlHeaders' soEffectModule::killKind has swapped arg order; sora_melee
    // vtable + 0x64 takes (this, u32 effectId, bool, bool).
    static void sdiEffectKillKind(soEffectModule* eff, u32 effectId, bool b1, bool b2)
    {
        if (!game::isRam(eff)) return;
        u32* vt = *reinterpret_cast<u32**>(eff);
        if (!game::isRamWord(vt, 0x64)) return;
        typedef void (*EffectKillKindFn)(soEffectModule*, u32, bool, bool);
        EffectKillKindFn fn = reinterpret_cast<EffectKillKindFn>(vt[0x64 / 4]);
        if (game::isRam(reinterpret_cast<const void*>(fn)))
        {
            fn(eff, effectId, b1, b2);
        }
    }

    // Removes all live instances of a specific fighter article (e.g. Ness PK Fire
    // articleId=1) via soGenerateArticleManageModule vtable + 0x48. Never touches
    // Olimar Pikmin or Ice Climbers Nana.
    static void removeFighterArticleAll(const soModuleEnumeration* m, s32 articleId)
    {
        if (m == NULL || !game::isRam(m->m_generateArticleManageModule)) return;
        void* genArt = m->m_generateArticleManageModule;
        u32* vt = *reinterpret_cast<u32**>(genArt);
        if (!game::isRamWord(vt, 0x48)) return;
        typedef void (*GenArtRemoveAllFn)(void*, s32, s32);
        GenArtRemoveAllFn fn = reinterpret_cast<GenArtRemoveAllFn>(vt[0x48 / 4]);
        if (game::isRam(reinterpret_cast<const void*>(fn)))
        {
            fn(genArt, articleId, 0);
        }
    }

    void scen_detail::restoreRuntimeMods(int mode)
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
            const u8 sideBit = refs[i].cpu ? 2u : 1u;
            if (!saveOnly && (net->nanaHiddenMask & sideBit) != 0u)
            {
                setPartnerStandby(refs[i], false);
            }
            if (!saveOnly && !refs[i].cpu && (net->revivalActive || unconditional))
            {
                clearRevivalFlags(refs[i].fighter, net->revivalActive);
                if (refs[i].partner != NULL)
                {
                    clearRevivalFlags(refs[i].partner, net->revivalActive);
                }
            }
            if (!refs[i].cpu && (net->hmnPreGrabLocked || unconditional) && game::isRam(m->m_controllerModule))
            {
                m->m_controllerModule->setOff(false);
            }
            if (refs[i].cpu)
            {
                if (!saveOnly && net->lucasOffenseForced && game::fighterKind(refs[i].entryId, false) == kFtLucas
                    && game::isRam(m->m_workManageModule))
                {
                    m->m_workManageModule->offFlag(kVarLucasOffenseFlag);
                    m->m_workManageModule->offFlag(kVarLucasOffenseConsume);
                    m->m_workManageModule->setFloat(0.0f, kVarLucasOffenseProg);
                    sdiEffectKillKind(m->m_effectModule, 0x1B0001u, false, true);
                }
                if (game::isRam(m->m_motionModule)
                    && (net->cpuMotionFrozen
                        || (unconditional && cpu::g_freezeCpuLabel[0] == 0 && m->m_motionModule->getRate() == 0.0f)))
                {
                    m->m_motionModule->setRate(1.0f);
                }
                if (game::isRam(m->m_kineticModule) && net->cpuKineticFrozen)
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
            net->lucasOffenseForced = false;
        }
        net->cpuMotionFrozen = false;
        net->cpuKineticFrozen = false;
        net->slidePassDisabled = false;
        net->hmnPreGrabLocked = false;
        net->techFlashFrames = 0;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    struct HitboxWorldSpan {
        bool any;
        float xMin;
        float xMax;
        float yMin;
        float yMax;
    };

    // Samples active soCollisionAttack capsules in live world coordinates.
    // When filterY is true, only capsules overlapping [bandYMin, bandYMax] are
    // accumulated into the span.
#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static bool probeActiveAttackCapsules(Fighter* f, HitboxWorldSpan& out, bool filterY = false,
                                          float bandYMin = 0.0f, float bandYMax = 0.0f)
    {
        out.any = false;
        out.xMin = 1e6f;
        out.xMax = -1e6f;
        out.yMin = 1e6f;
        out.yMax = -1e6f;
        if (!collShapeSupported())
        {
            return false;
        }
        const soModuleEnumeration* m = game::fighterModules(f);
        CollPartCursor cur;
        if (m == NULL || !collOpenModule(m->m_collisionAttackModule, kCollModAttack, cur))
        {
            return false;
        }
        int id = 0;
        while (const void* part = collNextActivePart(cur, id))
        {
            const void* shape = collShapeOf(cur.coll, cur.groups, id, game::wordAt(part, 0x88));
            if (!game::isRamWord(shape, kCollShapeBefore + 8) || game::byteAt(shape, kCollShapeActive) != 1)
            {
                continue;
            }
            float r = collFloatAt(shape, kCollShapeRadius);
            if (!(r > 0.0f && r < 500.0f))
            {
                continue;
            }
            float p1x = collFloatAt(shape, 0);
            float p1y = collFloatAt(shape, 4);
            float p2x = collFloatAt(shape, kCollShapeBefore);
            float p2y = collFloatAt(shape, kCollShapeBefore + 4);
            if (!math::isFinitef(p1x) || !math::isFinitef(p1y) || !math::isFinitef(p2x) || !math::isFinitef(p2y))
            {
                continue;
            }
            if (collShapeIsCapsule(shape) && game::isRamWord(shape, kCollCapsuleScale))
            {
                float sc = collFloatAt(shape, kCollCapsuleScale);
                if (sc > 0.0f && sc < 10.0f)
                {
                    r *= sc;
                }
            }
            float xLo = minf(p1x, p2x) - r;
            float xHi = maxf(p1x, p2x) + r;
            float yLo = minf(p1y, p2y) - r;
            float yHi = maxf(p1y, p2y) + r;
            if (filterY && (yHi < bandYMin || yLo > bandYMax))
            {
                continue;
            }
            if (!out.any)
            {
                out.any = true;
                out.xMin = xLo;
                out.xMax = xHi;
                out.yMin = yLo;
                out.yMax = yHi;
            }
            else
            {
                if (xLo < out.xMin) out.xMin = xLo;
                if (xHi > out.xMax) out.xMax = xHi;
                if (yLo < out.yMin) out.yMin = yLo;
                if (yHi > out.yMax) out.yMax = yHi;
            }
        }
        return out.any;
    }

    static int ccExpectedAttackStatus(u8 ccResAtk)
    {
        switch (ccResAtk)
        {
        case kCcResJab:   return game::kStatusAttack;
        case kCcResDTilt: return game::kStatusAttackLw3;
        case kCcResFTilt: return game::kStatusAttackS3;
        case kCcResDash:  return game::kStatusAttackDash;
        default:          return -1;
        }
    }

    static void updateCcReachCache(ScenarioNet* net, Fighter* cpuFighter, const soModuleEnumeration* cm,
                                   const game::FighterState& cpuFs, int cpuFtKind, u8 resolvedCcAtk, bool warped)
    {
        if (net == NULL)
        {
            return;
        }
        if (net->ccMeasFtKind != static_cast<s16>(cpuFtKind) || net->ccMeasAtk != resolvedCcAtk)
        {
            net->ccMeasFtKind = static_cast<s16>(cpuFtKind);
            net->ccMeasAtk = resolvedCcAtk;
            net->ccMeasValid = false;
            net->ccSwingActive = false;
            net->ccMeasXMin = 1e6f;
            net->ccMeasXMax = -1e6f;
        }
        if (warped)
        {
            net->ccSwingActive = false;
            return;
        }
        int wantStatus = ccExpectedAttackStatus(resolvedCcAtk);
        if (wantStatus < 0 || cpuFs.status != wantStatus)
        {
            net->ccSwingActive = false;
            return;
        }
        if (!net->ccSwingActive)
        {
            net->ccSwingActive = true;
            net->ccSwingStartX = cpuFs.x;
            float lr = (cm != NULL && game::isRam(cm->m_postureModule)) ? cm->m_postureModule->getLr() : 1.0f;
            net->ccSwingLr = lr != 0.0f ? lr : 1.0f;
            if (!net->ccMeasValid)
            {
                net->ccMeasXMin = 1e6f;
                net->ccMeasXMax = -1e6f;
            }
        }
        HitboxWorldSpan span;
        if (probeActiveAttackCapsules(cpuFighter, span))
        {
            float relLo = net->ccSwingLr > 0.0f ? (span.xMin - net->ccSwingStartX) : (net->ccSwingStartX - span.xMax);
            float relHi = net->ccSwingLr > 0.0f ? (span.xMax - net->ccSwingStartX) : (net->ccSwingStartX - span.xMin);
            if (relLo >= -10.0f && relHi <= 65.0f && relHi > relLo)
            {
                if (!net->ccMeasValid)
                {
                    net->ccMeasXMin = relLo;
                    net->ccMeasXMax = relHi;
                    net->ccMeasValid = true;
                }
                else
                {
                    if (relLo < net->ccMeasXMin) net->ccMeasXMin = relLo;
                    if (relHi > net->ccMeasXMax) net->ccMeasXMax = relHi;
                }
            }
        }
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static void updateLedgetechReachCache(ScenarioNet* net, Fighter* cpuFighter, const game::FighterState& cpuFs,
                                          int cpuFtKind, u8 resolvedAtk, float ledgeY, float outward,
                                          bool warped, bool& outInPocket)
    {
        outInPocket = false;
        if (net == NULL)
        {
            return;
        }
        if (net->ltMeasFtKind != static_cast<s16>(cpuFtKind) || net->ltMeasAtk != resolvedAtk)
        {
            net->ltMeasFtKind = static_cast<s16>(cpuFtKind);
            net->ltMeasAtk = resolvedAtk;
            net->ltMeasValid = false;
            net->ltSwingActive = false;
            net->ltPocketXMin = 1e6f;
            net->ltPocketXMax = -1e6f;
        }
        if (warped || outward == 0.0f)
        {
            net->ltSwingActive = false;
            return;
        }
        bool inSwing = (cpuFs.status >= game::kStatusAttack && cpuFs.status <= game::kStatusAttackAir)
                       || (cpuFs.status >= game::kStatusSpecialN && cpuFs.status <= 0x130);
        if (!inSwing)
        {
            net->ltSwingActive = false;
            return;
        }
        if (!net->ltSwingActive)
        {
            net->ltSwingActive = true;
            net->ltSwingOriginX = cpuFs.x;
            net->ltSwingOutward = outward;
            if (!net->ltMeasValid)
            {
                net->ltPocketXMin = 1e6f;
                net->ltPocketXMax = -1e6f;
            }
        }
        HitboxWorldSpan bandSpan;
        bool gotBand = probeActiveAttackCapsules(cpuFighter, bandSpan, true, ledgeY - 14.0f, ledgeY + 16.0f);
        HitboxWorldSpan span = bandSpan;
        if (!gotBand)
        {
            probeActiveAttackCapsules(cpuFighter, span, false);
        }
        if (span.any)
        {
            float relLo = net->ltSwingOutward > 0.0f ? (span.xMin - net->ltSwingOriginX)
                                                     : (net->ltSwingOriginX - span.xMax);
            float relHi = net->ltSwingOutward > 0.0f ? (span.xMax - net->ltSwingOriginX)
                                                     : (net->ltSwingOriginX - span.xMin);
            if (relLo >= -12.0f && relHi <= 65.0f && relHi > relLo)
            {
                if (!net->ltMeasValid)
                {
                    net->ltPocketXMin = relLo;
                    net->ltPocketXMax = relHi;
                    net->ltMeasValid = true;
                }
                else
                {
                    if (relLo < net->ltPocketXMin) net->ltPocketXMin = relLo;
                    if (relHi > net->ltPocketXMax) net->ltPocketXMax = relHi;
                }
                net->ltMeasInset = ledgetechComputeCalibratedInset(net->ltPocketXMin, net->ltPocketXMax);
            }
        }
        if (gotBand)
        {
            outInPocket = true; // Caller evaluates exact ledgeX overlap using bandSpan via probe below.
        }
    }

    static u8 ledgetechActiveSpanCap(Fighter* cpuFighter, int cpuFtKind, ScenarioNet* net)
    {
        game::MotionInfo mi;
        if (net != NULL && game::readMotion(cpuFighter, mi) && mi.kind >= 0
            && moveBuildProfile(cpuFighter, cpuFtKind, static_cast<u16>(mi.kind), net->ccScratchProf)
            && net->ccScratchProf.activeSpanCount > 0u)
        {
            const MoveWindow& sp = net->ccScratchProf.activeSpans[0];
            if (sp.endFrame >= sp.startFrame)
            {
                u32 len = static_cast<u32>(sp.endFrame - sp.startFrame) + 1u;
                return len < 4u ? static_cast<u8>(len) : 4u;
            }
        }
        return 4u;
    }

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

    static void placeOnRevivalPlatform(ScenarioNet* net, const game::FighterRef& ref, float x, float y, float lr,
                                       float dmg, bool spendDj)
    {
        clearRevivalFlags(ref.fighter, true);
        warpAirClean(ref, x, y, dmg, lr, true, spendDj);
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
            Vec2f p2(x, y);
            m->m_groundModule->relocate(&p2, 0);
            m->m_groundModule->setShapeSafePos(&p2, 0);
        }
        clearWarpIntang(ref);
        if (game::fighterKind(ref.entryId, false) == game::kOlimarFtKind)
        {
            game::warpOlimarPikminOp(ref.fighter, game::kOlimarFlagAirborne);
        }
        if (ref.partner != NULL && ref.partner != ref.fighter)
        {
            const soModuleEnumeration* pm = game::fighterModules(ref.partner);
            if (pm != NULL && game::isRam(pm->m_statusModule) && game::isRam(pm->m_workManageModule)
                && game::isRam(ref.partner->m_moduleAccesser))
            {
                soWorkManageModule* pwm = pm->m_workManageModule;
                pwm->offFlag(kLaBitRebirthNoInv);
                forceStatus(ref.partner, game::kStatusRebirth);
                pwm->onFlag(kRaBitRebirthDone);
                pwm->offFlag(kLaBitRebirthDesc);
                pwm->onFlag(kLaBitRebirthNoInv);
                pwm->setInt(0, kRaBasicRebirthWait);
                pwm->setFloat(x, kRaFloatRebirthX0);
                pwm->setFloat(y, kRaFloatRebirthX0 + 1);
                pwm->setFloat(x, kRaFloatRebirthX0 + 2);
                pwm->setFloat(y, kRaFloatRebirthX0 + 3);
                if (game::isRam(pm->m_postureModule))
                {
                    pm->m_postureModule->initPos(&pos);
                    pm->m_postureModule->setLr(lr);
                    pm->m_postureModule->updateRotYLr();
                }
                cpu::placeAt(ref.partner, x, y);
            }
        }
        net->revivalActive = true;
        net->revivalPlayer = static_cast<s8>(ref.playerNo);
    }

    static void applyEdgeguardLaunch(const game::FighterRef& ref, const StageGeometry& geom, u8 strengthMode,
                                     int sideChoice, u32& rng, float damage, u8 variance = kScenarioVarOff)
    {
        bool leftSide = sideChoice < 2 ? (sideChoice == kScenarioSideLeft) : ((geomNextRng(rng) & 1u) != 0);
        const LedgeInfo& ledge = leftSide ? geom.leftLedge : geom.rightLedge;
        float outward = leftSide ? -1.0f : 1.0f;
        EdgeguardLaunchParams lp;
        computeEdgeguardLaunch(strengthMode, ledge, outward, rng, lp);
        applyEdgeguardLaunchVariance(variance, outward, rng, lp);
        clampEdgeguardLaunchToRecovery(game::fighterKind(ref.entryId, false), ledge, outward, lp);
        clampEdgeguardLaunchToBlast(geom, outward, lp);

        warpAirClean(ref, lp.startX, lp.startY, damage, -outward, true, false);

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
        // while P1 follow-ups still get the selected CPU DI.
        if (ref.cpu)
        {
            cpu::optionsResetSlot(ref.playerNo);
        }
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


    static bool readCanAct(Fighter* f, int hitlag, int hitstun)
    {
        cpu::View vw;
        return cpu::readView(f, vw) ? cpu::canAct(vw) : (hitlag == 0 && hitstun == 0);
    }

#pragma dont_inline on
    static bool spawnEdgeguardCpu(const game::FighterRef& ref, const StageGeometry& geom, const ScenarioConfig& cfg,
                                  int sideChoice, u32& rng, float damage, const ScenarioSpawns* preSp, bool resetBrain)
    {
        if (cfg.edgeguardSetup == kEgSetupLaunch)
        {
            applyEdgeguardLaunch(ref, geom, cfg.edgeguardStrength, sideChoice, rng, damage, cfg.variance);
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
            bool leftSide = wx < 0.5f * (geom.floor.leftX + geom.floor.rightX);
            int wSide = leftSide ? 0 : 1;
            float outward = leftSide ? -1.0f : 1.0f;
            const LedgeInfo& ledge = leftSide ? geom.leftLedge : geom.rightLedge;
            int recKind = game::fighterKind(ref.entryId, false);
            if (geom.hasWall[wSide] && wy < geom.wallBottomY[wSide] - 12.0f)
            {
                wy = math::maxf(geom.wallBottomY[wSide] - 12.0f,
                                geom.blast.valid ? (geom.blast.bottom + 36.0f) : -50.0f);
            }
            if (recKind == 0x04 && cfg.edgeguardDj == kEgDjSpent && wy < ledge.y - 20.0f)
            {
                wy = ledge.y - 20.0f;
            }
            if (recKind == 0x0A || recKind == 0x1A)
            {
                float wallX = stageWallXAt(geom, wSide, wy);
                float outerX = (outward > 0.0f) ? math::maxf(ledge.x, wallX) : math::minf(ledge.x, wallX);
                if ((wx - outerX) * outward < 16.0f) wx = outerX + outward * 16.0f;
            }
            lr = -outward;
        }
        bool spendDj = cfg.edgeguardDj == kEgDjSpent || (cfg.edgeguardDj == kEgDjRandom && (geomNextRng(rng) & 1u) != 0);
        warpAirClean(ref, wx, wy, damage, lr, true, spendDj);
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

        if ((cfg.preset == kScenarioCrouchCancel || s_state.activePreset == kScenarioCrouchCancel) && hmnTrIdx >= 0)
        {
            if (const CrouchCancelState* fh = pplusTechCrouchCancel(hmnTrIdx))
            {
                in.ccDetHitCount = fh->hitCount;
                in.ccDetLastOutcome = fh->last.outcome;
                in.ccDetLastSaved = fh->last.hitstunSaved;
            }
            if (const game::Tracked* htr = game::tracked(hmnTrIdx))
            {
                in.hmnShieldReceived = htr->cur.shieldReceived != 0u;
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
        if (s_state.activePreset == kScenarioGrabDefense)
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
            if (s_state.gdPhase == kGdThrownEval && game::isRam(hm->m_kineticModule))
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

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void stepTechchaseDefenseLive(ScenarioNet* net, const ScenarioConfig& cfg, const ScenarioStepInput& in,
                                         const game::FighterRef& hmnRef, const game::FighterRef& cpuRef,
                                         const soModuleEnumeration* hm, const soModuleEnumeration* cm,
                                         const main::Settings& s, drills::Session* sess, int gmKind,
                                         bool manualReset)
    {
        ScenarioState& s_state = net->state;
        bool firstActivation = false;
        if (net->tcdActive == 0u)
        {
            techchaseDefReset(net->tcdState, s_state.rng ^ game::frameCounter());
            net->tcdState.bestStreak = drills::getPerCharBest(sess, drills::kBestSlotTechchaseDefense, gmKind);
            tcdFormatStreak(net->tcdState.panel.rows[2].value, sizeof(net->tcdState.panel.rows[2].value),
                            0u, net->tcdState.bestStreak);
            techchaseDefStartRep(net->tcdState);
            net->tcdActive = 1u;
            net->tcdLaunchApplied = 0u;
            firstActivation = true;
        }
        else if (net->tcdState.bestStreak > 0u
                 && drills::getPerCharBest(sess, drills::kBestSlotTechchaseDefense, gmKind) == 0u)
        {
            net->tcdState.bestStreak = 0u;
            tcdFormatStreak(net->tcdState.panel.rows[2].value, sizeof(net->tcdState.panel.rows[2].value),
                            net->tcdState.streak, 0u);
        }
        if (game::frozen())
        {
            return;
        }

        TechchaseDefConfig tcdCfg;
        techchaseDefDefaultConfig(tcdCfg);
        tcdCfg.chaserStyle = cfg.tcdChaserStyle;
        tcdCfg.reactionDelay = cfg.tcdReactionDelay;
        tcdCfg.autoReset = cfg.autoReset != 0 ? 1u : 0u;

        TechchaseDefInput& tcdIn = net->tcdScratchIn;
        memset(&tcdIn, 0, sizeof(tcdIn));
        tcdIn.frame = game::trackerFrame();
        tcdIn.hmnStatus = static_cast<s16>(in.hmnStatus);
        tcdIn.hmnPrevStatus = static_cast<s16>(s_state.prevHmnStatus);
        tcdIn.hmnMotionKind = static_cast<s16>(hm != NULL && game::isRam(hm->m_motionModule)
                                                   ? hm->m_motionModule->getKind()
                                                   : -1);
        tcdIn.hmnHitstun = game::effectiveHitstun(in.hmnStatus, in.hmnHitstun);
        tcdIn.hmnActionable = in.hmnActionable ? 1u : 0u;
        tcdIn.hmnAirborne = in.hmnAir ? 1u : 0u;
        tcdIn.hmnOutOfPlay = in.hmnOutOfPlay ? 1u : 0u;
        tcdIn.cpuCanAct = in.cpuActionable ? 1u : 0u;
        tcdIn.cpuAirborne = in.cpuAir ? 1u : 0u;
        tcdIn.cpuOutOfPlay = in.cpuOutOfPlay ? 1u : 0u;
        tcdIn.manualResetEdge = (!firstActivation && manualReset) ? 1u : 0u;
        const bool hmnDs = (in.hmnStatus == game::kStatusDead || in.hmnStatus == game::kStatusStandby);
        const bool cpuDs = (in.cpuStatus == game::kStatusDead || in.cpuStatus == game::kStatusStandby);
        const bool tcdCanWarp = !hmnDs && !cpuDs;
        const bool tcdSettled =
            tcdCanWarp && !in.hmnOutOfPlay && !in.cpuOutOfPlay && !in.hmnAir && !in.cpuAir
            && (net->tcdState.phase != kTcdStage
                || (net->tcdState.phaseTimer >= kTcdStageSettleFrames
                    && ((math::absf(in.hmnStickX) < 0.35f && math::absf(in.hmnStickY) < 0.35f
                         && in.hmnStatus == game::kStatusWait)
                        || net->tcdState.phaseTimer >= 30u)))
            && (net->tcdState.phase != kTcdReset || net->tcdState.phaseTimer >= kTcdResetPulseFrames);
        tcdIn.stageReady = (in.geom.floor.valid && tcdSettled) ? 1u : 0u;
        tcdIn.hmnX = in.hmnX;
        tcdIn.hmnY = in.hmnY;
        tcdIn.hmnVx = in.hmnVx;
        tcdIn.hmnLr = (hm != NULL && game::isRam(hm->m_postureModule))
                          ? (hm->m_postureModule->getLr() < 0.0f ? -1.0f : 1.0f)
                          : 1.0f;
        tcdIn.cpuX = in.cpuX;
        tcdIn.cpuY = in.cpuY;
        tcdIn.cpuLr = (cm != NULL && game::isRam(cm->m_postureModule))
                          ? (cm->m_postureModule->getLr() < 0.0f ? -1.0f : 1.0f)
                          : -1.0f;
        tcdIn.floorLeft = in.geom.floor.valid ? in.geom.floor.leftX : -60.0f;
        tcdIn.floorRight = in.geom.floor.valid ? in.geom.floor.rightX : 60.0f;
        const game::Tracked* ht = game::trackedEntry(hmnRef.entryId);
        if (ht != NULL)
        {
            u8 evN = ht->eventCount < kTechMaxEvents ? static_cast<u8>(ht->eventCount)
                                                          : static_cast<u8>(kTechMaxEvents);
            tcdIn.hmnEventCount = evN;
            for (u8 ei = 0u; ei < evN; ei++)
            {
                tcdIn.hmnEvents[ei].status = ht->events[ei].status;
                tcdIn.hmnEvents[ei].prev = ht->events[ei].prev;
                tcdIn.hmnEvents[ei].motionKind = -1;
            }
        }

        techchaseDefStep(net->tcdState, tcdCfg, tcdIn, net->tcdOut);

        if ((net->tcdOut.suppressMask & kTcdSuppressAllReset) != 0u)
        {
            lab::latchResetActionGuard();
        }

        float floorY = in.geom.floor.valid ? in.geom.floor.centerY : 0.0f;
        float cx = in.geom.floor.valid ? (0.5f * (in.geom.floor.leftX + in.geom.floor.rightX)) : 0.0f;
        float halfW = in.geom.floor.valid ? (0.5f * (in.geom.floor.rightX - in.geom.floor.leftX)) : 50.0f;
        float dir = s_state.resolvedSide == kScenarioSideLeft ? -1.0f : 1.0f;
        float span = math::minf(9.0f, halfW * 0.24f);
        float hmnAnchorX = cx - dir * span;
        float cpuAnchorX = cx + dir * span;
        float hmnPct = i2f(s.general.playerPercent);
        float cpuPct = i2f(s.cpu.percent);

        if (net->tcdOut.requestReset != 0u)
        {
            if (!tcdCanWarp)
            {
                // Defer warp until Brawl finishes Dead/Standby KO cleanup into Rebirth.
                net->tcdState.phase = kTcdReset;
                net->tcdState.phaseTimer = 0u;
                net->tcdLaunchApplied = 0u;
                return;
            }
            s_state.resolvedSide = resolveScenarioSide(cfg.side, s_state.altSideToggle, s_state.rng);
            dir = s_state.resolvedSide == kScenarioSideLeft ? -1.0f : 1.0f;
            hmnAnchorX = cx - dir * span;
            cpuAnchorX = cx + dir * span;
            warpGroundClean(hmnRef, hmnAnchorX, floorY, hmnPct, dir, false, -1);
            warpGroundClean(cpuRef, cpuAnchorX, floorY, cpuPct, -dir, false, -1);
            display::clearStaling();
            main::extraOlimarAction(main::kOlimarApplyStartLineup, 0u, 0u);
            s_placedPlayer[0] = static_cast<s8>(hmnRef.playerNo);
            s_placedPlayer[1] = static_cast<s8>(cpuRef.playerNo);
            net->tcdLaunchApplied = 0u;
            s_state.resetCount++;
            s_state.pendingReset = false;
        }
        if (net->tcdState.phase == kTcdStage)
        {
            net->tcdLaunchApplied = 0u;
        }
        if (net->tcdOut.requestLaunch != 0u && net->tcdLaunchApplied == 0u)
        {
            if (!tcdCanWarp)
            {
                net->tcdState.phase = kTcdReset;
                net->tcdState.phaseTimer = 0u;
                return;
            }
            // Authentic P+ knockdown launch: DamageFly with brief downward hitstun
            // so pressing L/R before floor contact buffers a real 20f P+ Tech
            // instead of accidentally airdodging out of 0-hitstun DamageFall.
            warpAirClean(hmnRef, hmnAnchorX, floorY + 10.0f, hmnPct, dir, true, false);
            const soModuleEnumeration* hm = game::fighterModules(hmnRef.fighter);
            if (hm != NULL && game::isRam(hm->m_statusModule) && game::isRam(hm->m_workManageModule)
                && game::isRam(hmnRef.fighter->m_moduleAccesser))
            {
                const int kLaunchHitstun = 20;
                const float kLaunchVy = -1.8f;
                if (game::isRam(hm->m_damageModule))
                {
                    soDamageLog* log = hm->m_damageModule->getDamageLog();
                    if (game::isRam(log))
                    {
                        memset(log, 0, sizeof(*log));
                        log->m_height = 1;
                        log->m_isDamageAir = true;
                        log->m_reaction = 80.0f;
                        log->m_level = soDamage::Level_Fly;
                        log->m_speed.m_x = 0.0f;
                        log->m_speed.m_y = kLaunchVy;
                        log->m_angle = 270.0f;
                        log->m_lr = dir;
                        log->m_frame = i2f(kLaunchHitstun);
                        log->m_hitStopFrame = 0u;
                    }
                }
                hm->m_workManageModule->setInt(kLaunchHitstun, kHitstunBasicId);
                forceStatus(hmnRef.fighter, game::kStatusDamageFly);
                if (game::isRam(hm->m_kineticModule))
                {
                    u32 list = game::wordAt(hm->m_kineticModule, kKineticListOff);
                    if (game::isRam(reinterpret_cast<void*>(list)))
                    {
                        u32 energy = game::wordAt(reinterpret_cast<void*>(list), kDamageEnergySlot);
                        if (game::isRam(reinterpret_cast<void*>(energy)))
                        {
                            float* spd = reinterpret_cast<float*>(energy + kEnergySpeedOff);
                            spd[0] = 0.0f;
                            spd[1] = kLaunchVy;
                        }
                    }
                }
                if (game::isRam(hm->m_stopModule))
                {
                    hm->m_stopModule->setHitStopFrame(0, false);
                }
            }
            warpGroundClean(cpuRef, cpuAnchorX, floorY, cpuPct, -dir, false, -1);
            s_placedPlayer[0] = static_cast<s8>(hmnRef.playerNo);
            s_placedPlayer[1] = static_cast<s8>(cpuRef.playerNo);
            net->tcdLaunchApplied = 1u;
        }
        if (net->tcdOut.completedThisFrame != 0u)
        {
            u8 g = net->tcdState.lastGrade;
            if (g == kTcdGradeEscapedClean || g == kTcdGradeEscapedTight)
            {
                s_state.completionCount++;
                autoFadeNotifyRep(true);
                if (autoFadeCurrentFlags().playCue)
                {
                    game::playDrillSuccessCue(s.controls.drillSuccessSound);
                }
                if (net->tcdState.bestStreak > 0u)
                {
                    net->tcdState.bestStreak = drills::recordPerCharBest(
                        sess, drills::kBestSlotTechchaseDefense, gmKind, net->tcdState.bestStreak);
                    tcdFormatStreak(net->tcdState.panel.rows[2].value, sizeof(net->tcdState.panel.rows[2].value),
                                    net->tcdState.streak, net->tcdState.bestStreak);
                }
            }
            else if (g == kTcdGradeReGrabbed || g == kTcdGradePunished)
            {
                autoFadeNotifyRep(false);
                if (autoFadeCurrentFlags().playCue)
                {
                    game::playDrillMissCue(s.controls.drillMissSound);
                }
            }
        }
    }

    static void solveCcCutoffCached(ScenarioNet* net, const game::FighterRef& hmnRef, const game::FighterRef& cpuRef,
                                    int hmnFtKind, int cpuFtKind, u8 atk)
    {
        if (atk > kCcResShfflFair) atk = kCcResDTilt;
        if (net->ccCacheValid != 0u && net->ccCacheHmnKind == static_cast<s16>(hmnFtKind)
            && net->ccCacheCpuKind == static_cast<s16>(cpuFtKind) && net->ccCacheAtk == atk)
        {
            return;
        }
        static const char* const kPrimarySub[6] = {
            "Attack11", "AttackLw3", "AttackS3S", "AttackDash", "AttackAirN", "AttackAirF"
        };
        static const char* const kAltSub[6] = {
            "Attack11", "AttackLw3", "AttackS3Lw", "AttackDash", "AttackAirN", "AttackAirLw"
        };
        u16 subCnt = moveSubactionCount(cpuFtKind);
        u16 foundSub = kMoveSubactionInvalid;
        for (u16 si = 0u; si < subCnt && foundSub == kMoveSubactionInvalid; si++)
        {
            const char* nm = moveSubactionName(cpuFtKind, si);
            if (nm != NULL && (strcmp(nm, kPrimarySub[atk]) == 0 || strcmp(nm, kAltSub[atk]) == 0))
            {
                foundSub = si;
            }
        }
        u8 solvedPct = 35u;
        bool solvedOk = false;
        if (foundSub != kMoveSubactionInvalid
            && moveBuildProfile(cpuRef.fighter, cpuFtKind, foundSub, net->ccScratchProf)
            && net->ccScratchProf.hitboxCount > 0u)
        {
            int bestIdx = 0;
            float bestScore = -1.0f;
            for (u8 hi2 = 0u; hi2 < net->ccScratchProf.hitboxCount; hi2++)
            {
                const MoveHitboxInfo& hb = net->ccScratchProf.hitboxes[hi2];
                if (hb.damage <= 0) continue;
                float sc = i2f(hb.damage) + i2f(hb.kbg) * 0.12f + i2f(hb.bkb) * 0.12f;
                if (sc > bestScore)
                {
                    bestScore = sc;
                    bestIdx = static_cast<int>(hi2);
                }
            }
            const MoveHitboxInfo& hb = net->ccScratchProf.hitboxes[bestIdx];
            KbHitboxParams hp = kbDefaultHitbox();
            hp.damage = i2f(hb.damage);
            hp.angleDeg = i2f(hb.angle);
            hp.kbg = i2f(hb.kbg);
            hp.bkb = i2f(hb.bkb);
            hp.wbkb = i2f(hb.wbkb);
            hp.hitlagMult = hb.hitlagMult;
            hp.sdiMult = hb.sdiMult;
            hp.staleMult = 1.0f;
            hp.shieldDmg = i2f(hb.shieldDmg);
            hp.groundedDefender = true;
            hp.crouching = false;

            KbDefenderParams def = kbDefaultDefender();
            if (game::isRam(hmnRef.fighter->m_moduleAccesser))
            {
                float wt = extraConstFloat(hmnRef.fighter->m_moduleAccesser, 3041u);
                float gr = extraConstFloat(hmnRef.fighter->m_moduleAccesser, 3023u);
                float mf = extraConstFloat(hmnRef.fighter->m_moduleAccesser, 3024u);
                float af = extraConstFloat(hmnRef.fighter->m_moduleAccesser, 3030u);
                if (wt > 10.0f && wt < 500.0f) def.weight = wt;
                if (gr > 0.005f && gr < 2.0f) def.gravity = gr;
                if (mf > 0.2f && mf < 10.0f) def.maxFallSpeed = mf;
                if (af >= 0.0f && af < 1.0f) def.airFriction = af;
            }
            KbCutoffResult cut = kbSolveCutoffPercents(hp, def, 1.0f);
            float rawP = cut.hasCcTumble ? cut.ccTumblePct
                                         : (cut.hasAsdiDownTumble ? cut.asdiDownTumblePct : -1.0f);
            if (rawP >= 0.0f)
            {
                solvedPct = static_cast<u8>(math::clampFloatToS32(rawP + 0.5f, 0, 240));
                solvedOk = true;
            }
        }
        net->ccCacheHmnKind = static_cast<s16>(hmnFtKind);
        net->ccCacheCpuKind = static_cast<s16>(cpuFtKind);
        net->ccCacheAtk = atk;
        net->ccCachePct = solvedPct;
        net->ccCacheValid = solvedOk ? 1u : 0u;
    }

    // Solves live survival-border % for single-hit vertical kill U-Smashes
    // (Lucas Offense Up U-Smash, Squirtle U-Smash) against the loaded P1 physics
    // and live stage blastzones so 0 DI KOs while Survival DI + SDI survives.
    static void solveSdiSurvivalBorderCached(ScenarioNet* net, const game::FighterRef& hmnRef, int hmnFtKind,
                                             u8 rt, u8 leniency, const StageGeometry& geom)
    {
        if (net == NULL || hmnFtKind < 0 || !geom.blast.valid
            || (rt != kSdiRtLucasUsmash && rt != kSdiRtLucasDairUsm && rt != kSdiRtSquirtleUsm))
        {
            return;
        }
        u8 l = leniency < 3u ? leniency : 1u;
        if (net->sdiSurvCacheValid != 0u && net->sdiSurvCacheHmnKind == static_cast<s16>(hmnFtKind)
            && net->sdiSurvCacheRt == rt && net->sdiSurvCacheLen == l
            && math::absf(net->sdiSurvCacheTopY - geom.blast.top) < 1.0f)
        {
            return;
        }
        KbHitboxParams hp = kbDefaultHitbox();
        if (rt == kSdiRtSquirtleUsm)
        {
            // FitPokeZenigame.pac AttackHi4 (P+ 3.2.1b)
            hp.damage = 14.0f;
            hp.angleDeg = 95.0f;
            hp.bkb = 75.0f;
            hp.kbg = 95.0f;
            hp.hitlagMult = 1.0f;
            hp.sdiMult = 1.0f;
        }
        else
        {
            // FitLucas.pac Offense Up AttackHi4 (P+ 3.2.1b)
            hp.damage = 24.0f;
            hp.angleDeg = 95.0f;
            hp.bkb = 53.0f;
            hp.kbg = 75.0f;
            hp.hitlagMult = 1.5f;
            hp.sdiMult = 1.0f;
        }
        hp.staleMult = 1.0f;
        hp.groundedDefender = true;
        hp.crouching = false;

        KbDefenderParams def = kbDefaultDefender();
        def.startX = 0.0f;
        def.startY = geom.floor.valid ? geom.floor.centerY : 0.0f;
        def.facingRight = true;
        if (game::isRam(hmnRef.fighter) && game::isRam(hmnRef.fighter->m_moduleAccesser))
        {
            float wt = extraConstFloat(hmnRef.fighter->m_moduleAccesser, 3041u);
            float gr = extraConstFloat(hmnRef.fighter->m_moduleAccesser, 3023u);
            float mf = extraConstFloat(hmnRef.fighter->m_moduleAccesser, 3024u);
            float af = extraConstFloat(hmnRef.fighter->m_moduleAccesser, 3030u);
            if (wt > 10.0f && wt < 500.0f) def.weight = wt;
            if (gr > 0.005f && gr < 2.0f) def.gravity = gr;
            if (mf > 0.2f && mf < 10.0f) def.maxFallSpeed = mf;
            if (af >= 0.0f && af < 1.0f) def.airFriction = af;
        }
        KbBlastZones bz;
        bz.left = geom.blast.left;
        bz.right = geom.blast.right;
        bz.top = geom.blast.top;
        bz.bottom = geom.blast.bottom;

        float noDiPct = -1.0f;
        float survPct = -1.0f;
        int z0 = kKbZoneNone;
        int z1 = kKbZoneNone;
        bool ok0 = kbBinarySearchKillPct(hp, def, bz, 0, 0, 1.0f, noDiPct, z0);
        bool ok1 = kbBinarySearchKillPct(hp, def, bz, 1, 1, 1.0f, survPct, z1);
        u8 solvedPct = (rt == kSdiRtSquirtleUsm) ? 90u : 75u;
        bool solvedOk = false;
        if (ok0 && ok1 && survPct >= noDiPct)
        {
            static const float kFrac[3] = {0.20f, 0.45f, 0.72f};
            float pct = noDiPct + (survPct - noDiPct) * kFrac[l];
            if (rt == kSdiRtLucasDairUsm)
            {
                pct -= 6.0f;
            }
            solvedPct = static_cast<u8>(math::clampFloatToS32(pct + 0.5f, 20, 200));
            solvedOk = true;
        }
        net->sdiSurvCacheHmnKind = static_cast<s16>(hmnFtKind);
        net->sdiSurvCacheRt = rt;
        net->sdiSurvCacheLen = l;
        net->sdiSurvCacheTopY = geom.blast.top;
        net->sdiSurvCachePct = solvedPct;
        net->sdiSurvCacheValid = solvedOk ? 1u : 0u;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static bool findScenarioFighters(game::FighterRef& hmnRef, game::FighterRef& cpuRef, bool& haveHmn, bool& haveCpu)
    {
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        return findHmnAndCpu(refs, n, hmnRef, cpuRef, haveHmn, haveCpu);
    }

    static void gatherScenarioInputs(ScenarioNet* net, const ScenarioConfig& cfg, const game::FighterRef& hmnRef,
                                     const game::FighterRef& cpuRef, const soModuleEnumeration* hm,
                                     const soModuleEnumeration* cm, const game::FighterState& hmnFs,
                                     const game::FighterState& cpuFs, int hmnFtKind, int cpuFtKind,
                                     bool hmnOnRevivalPlat, ScenarioStepInput& in)
    {
        game::Body hmnBody;
        bool haveHmnBody = game::readBody(hmnRef.fighter, hmnBody);
        cpu::View hmnView;
        bool haveHmnView = cpu::readView(hmnRef.fighter, hmnView);
        game::Body cpuBody;
        bool haveCpuBody = game::readBody(cpuRef.fighter, cpuBody);

        memset(&in, 0, sizeof(in));
        in.hmnStatus = hmnFs.status;
        in.hmnDamage = hmnFs.damage;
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
                in.sdiFlickNoResetY = smp.flickNoResetY;
                in.sdiTouchDown = smp.touchDown;
                in.sdiSampleValid = smp.valid;
            }
        }
        in.hmnFtKind = hmnFtKind;
        u8 techPrev = 0u, techCount = 0u;
        if (cpu::techTriggerState(hmnRef.fighter, techPrev, techCount))
        {
            in.hmnTechPrev = techPrev;
            in.hmnTechCount = techCount;
            in.hmnTechValid = 1u;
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
        if (net->state.activePreset == kScenarioGrabDefense && cfg.grabAction == kGrabActStand)
        {
            if (haveCpuBody)
            {
                in.hmnClatter = cpuBody.clatter;
            }
            if (game::isRam(cm->m_controllerModule))
            {
                u32 entry = game::wordAt(cm->m_controllerModule, 0x10);
                if (game::isRamSpan(entry + 0x10u, 8u))
                {
                    float pf = *reinterpret_cast<const float*>(entry + 0x10);
                    float pm = *reinterpret_cast<const float*>(entry + 0x14);
                    if (pf >= 0.1f && pf <= 20.0f) in.hmnClatterPerFrame = pf;
                    if (pm >= 0.5f && pm <= 50.0f) in.hmnClatterPerMash = pm;
                }
            }
        }

        in.cpuStatus = cpuFs.status;
        in.cpuHitlag = readFighterHitlag(cm);
        in.cpuHitstun = game::effectiveHitstun(cpuFs.status, cpuFs.hitstun);
        in.cpuShieldStun = cpuFs.shieldStun;
        in.cpuFtKind = cpuFtKind;
        in.cpuTechDist = game::techDistinguishable(in.cpuFtKind);
        in.cpuX = cpuFs.x;
        in.cpuY = cpuFs.y;
        in.cpuVy = haveCpuBody ? cpuBody.vy : 0.0f;
        in.cpuLr = fighterFacing(cm);
        in.cpuAir = isFighterAir(cm);
        in.cpuOutOfPlay = game::outOfPlay(cpuFs.status, true);
        in.cpuActionable = readCanAct(cpuRef.fighter, in.cpuHitlag, in.cpuHitstun);
        in.cpuIntangible = haveCpuBody && cpuBody.intangible != 0;
        if (const game::Advantage* adv = game::lastAdvantage())
        {
            if (adv->shield != 0u && adv->attackerPlayer == hmnRef.playerNo)
            {
                in.lastAdvValue = adv->value;
                in.lastAdvShield = 1u;
                in.lastAdvFrame = adv->hitFrame;
            }
        }
        s16 predAdv = 0;
        s32 predFrame = -1;
        if (frameDataLastShieldPrediction(hmnRef.playerNo, predAdv, predFrame)
            && (in.lastAdvShield == 0u || predFrame > in.lastAdvFrame))
        {
            in.lastAdvValue = predAdv;
            in.lastAdvShield = 1u;
            in.lastAdvFrame = predFrame;
        }
    }

    static void stepScenarioSlideOff(ScenarioNet* net, ScenarioState& s_state, const ScenarioStepInput& in,
                                     const game::FighterRef& hmnRef, u8 prevPreset, u32 prevResets, u32 prevAutoDone)
    {
        if (prevPreset != kScenarioSlideOff || s_state.resetCount != prevResets
            || s_state.autoResetRepDone != prevAutoDone)
        {
            net->slideEval.reset();
            return;
        }
        SlideOffTimingInput soi;
        memset(&soi, 0, sizeof(soi));
        soi.frame = game::trackerFrame();
        soi.status = static_cast<s16>(in.hmnStatus);
        soi.hitlag = static_cast<s16>(in.hmnHitlag);
        soi.hitstun = static_cast<s16>(in.hmnHitstun);
        soi.airborne = in.hmnAir ? 1 : 0;
        bool nearPlat = false;
        if (s_state.hasPlatform && math::absf(in.hmnY - s_state.slideTargetPlatY) <= 4.5f)
        {
            for (int pi = 0; pi < in.geom.platformCount && pi < kMaxStagePlatforms; pi++)
            {
                const StagePlatform& pl = in.geom.platforms[pi];
                if (pl.valid && math::absf(pl.y - s_state.slideTargetPlatY) <= 3.0f
                    && in.hmnX >= pl.leftX - 1.0f && in.hmnX <= pl.rightX + 1.0f)
                {
                    nearPlat = true;
                    break;
                }
            }
        }
        bool platHitSt = (in.hmnStatus == game::kStatusDamage
                          || in.hmnStatus == game::kStatusDamageFly
                          || in.hmnStatus == game::kStatusDamageFlyRoll
                          || in.hmnStatus == game::kStatusDamageFall
                          || (in.hmnStatus >= game::kStatusDown && in.hmnStatus <= game::kStatusDownWaitContinue)
                          || in.hmnStatus == game::kStatusPassive);
        soi.onPlatform = (nearPlat && (!in.hmnAir || in.hmnHitlag > 0 || platHitSt)) ? 1 : 0;
        soi.actionable = in.hmnActionable ? 1 : 0;
        soi.outOfPlay = in.hmnOutOfPlay ? 1 : 0;
        soi.vx = in.hmnVx;
        soi.vy = in.hmnVy;
        const game::Tracked* ht = game::trackedEntry(hmnRef.entryId);
        if (ht != NULL)
        {
            u8 evN = ht->eventCount < kSogMaxEvents ? static_cast<u8>(ht->eventCount)
                                                    : static_cast<u8>(kSogMaxEvents);
            soi.eventCount = evN;
            for (u8 k = 0; k < evN; k++)
            {
                soi.events[k].status = ht->events[k].status;
                soi.events[k].prev = ht->events[k].prev;
            }
        }
        if (net->slideEval.step(soi))
        {
            const SlideOffTimingResult& sr = net->slideEval.last;
            if (sr.outcome == kSoEvalPerfect || sr.outcome == kSoEvalLate)
            {
                s_state.slideEvalOutcome = sr.outcome;
                s_state.slideEvalWasted = sr.wastedFrames;
            }
        }
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static void setAirJumpStateOnly(const game::FighterRef& ref, bool spendDoubleJump, bool applyCliffLockout)
    {
        const u32 kLaBasicBase = 0x10000000u;
        const u32 kIcJumpCountMax = 23003u;
        for (int i = 0; i < 2; i++)
        {
            Fighter* f = pairFighter(ref, i);
            if (f == NULL) continue;
            const soModuleEnumeration* m = game::fighterModules(f);
            if (m == NULL || !game::isRam(m->m_workManageModule)) continue;
            soWorkManageModule* w = m->m_workManageModule;
            int maxJumps = 2;
            soModuleAccesser* acc = f->m_moduleAccesser;
            if (game::isRam(acc))
            {
                int v = extraConstInt(acc, kIcJumpCountMax);
                if (v >= 2 && v <= 10) maxJumps = v;
            }
            if (spendDoubleJump)
            {
                w->setInt(maxJumps, kLaBasicBase + 1u);
            }
            else if (w->getInt(kLaBasicBase + 1u) < 1)
            {
                w->setInt(1, kLaBasicBase + 1u);
            }
            if (applyCliffLockout)
            {
                w->setInt(6, kLaBasicBase + 4u);
            }
        }
    }

    void scenarioPresetsFrame()
    {
        ScenarioNet* net = s_net;
        if (net == NULL || net->swapSuspended)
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
        if (cfg.preset == kScenarioOff && s_state.activePreset == kScenarioOff && !net->pendingRevivalExit)
        {
#if TM_TEST_TELEMETRY
            s_debug.frame = game::frameCounter();
            s_debug.activePreset = kScenarioOff;
#endif
            s_resumeFromPause = false;
            return;
        }

        game::FighterRef hmnRef;
        game::FighterRef cpuRef;
        bool haveHmn = false;
        bool haveCpu = false;
        if (!findScenarioFighters(hmnRef, cpuRef, haveHmn, haveCpu))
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
        const int hmnFtKind = game::fighterKind(hmnRef.entryId, false);
        const int cpuFtKind = game::fighterKind(cpuRef.entryId, false);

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
                if (hmnRef.partner != NULL)
                {
                    const soModuleEnumeration* pm = game::fighterModules(hmnRef.partner);
                    if (pm != NULL && game::isRam(pm->m_workManageModule))
                    {
                        pm->m_workManageModule->setInt(0, kRaBasicRebirthWait);
                        pm->m_workManageModule->onFlag(kLaBitRebirthNoInv);
                    }
                }
            }
            else
            {
                net->revivalActive = false;
                clearRevivalFlags(hmnRef.fighter, false);
                if (hmnRef.partner != NULL)
                {
                    clearRevivalFlags(hmnRef.partner, false);
                }
                clearWarpIntang(hmnRef);
                if (cfg.preset == kScenarioLedgetech)
                {
                    setAirJumpStateOnly(hmnRef, cfg.ledgetechDj == kLtDjSpent, true);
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

        // Fox U-Throw -> U-Air: lock P1 pre-grab escape ONLY during the <=8f initial
        // grab lock-in so pre-held Throw DI cannot dash out, releasing immediately once grabbed.
        bool foxHoldingHmn = (hmnFs.status >= game::kStatusCapturePulled && hmnFs.status <= game::kStatusCaptureDamage)
                             || cpuFs.status == game::kStatusCatchPull || cpuFs.status == game::kStatusCatchDashPull
                             || cpuFs.status == game::kStatusCatchWait;
        bool wantPreGrabLock = (s_state.activePreset == kScenarioMultiHitSdi
                                && s_state.resolvedSdiRoutine == kSdiRtFoxUthrow
                                && s_state.sdiPhase == kSdiWaitHit && s_state.sinceResetFrames <= 8u
                                && !foxHoldingHmn && hmnFs.status != game::kStatusCaptureThrown
                                && hmnFs.hitstun == 0 && !game::outOfPlay(hmnFs.status, true));
        if (wantPreGrabLock && !net->hmnPreGrabLocked && game::isRam(hm->m_controllerModule))
        {
            hm->m_controllerModule->resetMainStick();
            hm->m_controllerModule->resetSubStick();
            hm->m_controllerModule->resetTrigger();
            hm->m_controllerModule->setOff(true);
            net->hmnPreGrabLocked = true;
        }
        else if (!wantPreGrabLock && net->hmnPreGrabLocked && game::isRam(hm->m_controllerModule))
        {
            hm->m_controllerModule->setOff(false);
            net->hmnPreGrabLocked = false;
        }
        // Fox U-Throw -> U-Air: lock P1 grab breakout while held so throw delay never breaks early.
        if (s_state.activePreset == kScenarioMultiHitSdi && s_state.resolvedSdiRoutine == kSdiRtFoxUthrow
            && hmnFs.status >= game::kStatusCapturePulled && hmnFs.status <= game::kStatusCaptureDamage
            && game::isRam(hm->m_controllerModule))
        {
            hm->m_controllerModule->setClatterTime(180.0f, 0);
        }

        // Keep SDI Routine & Matchup Preset menu choices synced whenever the live CPU fighter changes
        // (including initial frame when lastSyncedSdiFtKind == -1).
        if ((s_state.activePreset == kScenarioMultiHitSdi || cfg.preset == kScenarioMultiHitSdi)
            && cpuFtKind >= 0 && net->lastSyncedSdiFtKind != static_cast<s16>(cpuFtKind))
        {
            ui::pages::ScenarioAuxMenuState* aux = ui::pages::scenarioAuxMenuState();
            if (!net->sdiPresetSwapPending)
            {
                if (net->lastSyncedSdiFtKind >= 0)
                {
                    aux->sdiRoutine = 0u;
                }
                if (net->lastSyncedSdiFtKind >= 0 || aux->sdiMatchupPreset == 0xFFu)
                {
                    aux->sdiMatchupPreset = sdiMatchupPresetForFighterRoutine(cpuFtKind, aux->sdiRoutine);
                }
                readMenuConfigInto(cfg);
            }
            net->sdiPresetSwapPending = false;
            net->lastSyncedSdiFtKind = static_cast<s16>(cpuFtKind);
            curatedMenuSyncDynamic();
        }

        // Lucas Offense Up U-Smash: apply CPU-only Offense Up cleanly via P+ 3.2.1b work vars
        // (skipping mid-smash statuses 0x2A..0x32 so FitLucas.pac consumes cleanly, and killing
        // 0x1B0001 VFX on exit).
        const bool wantLucasOffense =
            (s_state.activePreset == kScenarioMultiHitSdi
             && (s_state.resolvedSdiRoutine == kSdiRtLucasUsmash || s_state.resolvedSdiRoutine == kSdiRtLucasDairUsm));
        if (wantLucasOffense && cpuFtKind == kFtLucas && game::isRam(cm->m_workManageModule))
        {
            bool inSmash = (cpuFs.status >= game::kStatusAttackS4Start && cpuFs.status <= game::kStatusAttackHi4);
            if (!inSmash)
            {
                if (cm->m_workManageModule->getInt(kVarLucasAttackSerial) == 0)
                {
                    cm->m_workManageModule->setInt(1, kVarLucasAttackSerial);
                }
                cm->m_workManageModule->onFlag(kVarLucasOffenseFlag);
                cm->m_workManageModule->setFloat(120.0f, kVarLucasOffenseProg);
            }
            net->lucasOffenseForced = true;
        }
        else if (net->lucasOffenseForced && cpuFtKind == kFtLucas && game::isRam(cm->m_workManageModule))
        {
            cm->m_workManageModule->offFlag(kVarLucasOffenseFlag);
            cm->m_workManageModule->offFlag(kVarLucasOffenseConsume);
            cm->m_workManageModule->setFloat(0.0f, kVarLucasOffenseProg);
            sdiEffectKillKind(cm->m_effectModule, 0x1B0001u, false, true);
            net->lucasOffenseForced = false;
        }
        else if (!wantLucasOffense)
        {
            net->lucasOffenseForced = false;
        }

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
        gatherScenarioInputs(net, cfg, hmnRef, cpuRef, hm, cm, hmnFs, cpuFs, hmnFtKind, cpuFtKind,
                             hmnOnRevivalPlat, in);
        // Release post-warp stick release-waits once P1 is genuinely grabbed, in
        // hitlag/hitstun, or once a Techchase tech window starts (>=2f post-warp)
        // so carried-over Throw DI / SDI / techchase inputs are never swallowed.
        if (s_state.activePreset != kScenarioOff && s_state.sinceResetFrames >= 2u)
        {
            int hs = in.hmnStatus;
            if (in.hmnHitlag > 0 || in.hmnHitstun > 0
                || (hs >= game::kStatusCapturePulled && hs <= game::kStatusCaptureThrown)
                || (hs >= game::kStatusCapturePulledYoshi && hs <= game::kStatusCaptureDamageYoshi)
                || (s_state.activePreset == kScenarioTechchase && s_state.tcPhase == kTcTechWindow))
            {
                lab::clearResetStickGuard(hmnRef.port);
            }
        }

        u32 pMask = (1u << cfg.preset) | (1u << s_state.activePreset);
        bool needFreshGeom = s_state.pendingReset || cfg.preset != s_state.activePreset
                             || cfg.side != s_state.lastCfg.side || cfg.multiHitMove != s_state.lastCfg.multiHitMove
                             || cfg.shieldDropPlat != s_state.lastCfg.shieldDropPlat
                             || cfg.shieldDropAttack != s_state.lastCfg.shieldDropAttack
                             || cfg.shieldDefAttack != s_state.lastCfg.shieldDefAttack
                             || cfg.techPosition != s_state.lastCfg.techPosition
                             || cfg.sdiRoutine != s_state.lastCfg.sdiRoutine
                             || cfg.sdiMatchupPreset != s_state.lastCfg.sdiMatchupPreset
                             || cfg.ledgetechAttack != s_state.lastCfg.ledgetechAttack
                             || cfg.slideOffPreset != s_state.lastCfg.slideOffPreset
                             || cfg.ccPreset != s_state.lastCfg.ccPreset;
        bool needPlatforms =
            (pMask & ((1u << kScenarioShieldDrop) | (1u << kScenarioSlideOff) | (1u << kScenarioTechchase)
                      | (1u << kScenarioMultiHitSdi))) != 0
            || (s_state.activePreset == kScenarioEdgeguard && s_state.egCustomHmn.valid);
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
                int slot = drills::scenarioBestSlot(s_state.activePreset, s_state.lastCfg.edgeguardRole);
                if (slot < 0 || drills::getPerCharBest(sess, slot, gmKind) == 0u)
                {
                    s_state.scenarioBest = 0u;
                }
            }
        }
        u8 prevPreset = s_state.activePreset;
        u32 prevCompletions = s_state.completionCount;
        u32 prevResets = s_state.resetCount;
        u32 prevAutoDone = s_state.autoResetRepDone;
        u16 prevTechBest = s_state.techBest;
        u16 prevScenarioBest = s_state.scenarioBest;
        u16 prevTechStreak = s_state.techStreak;
        u8 prevSpOffPhase = s_state.spOffPhase;
        u8 prevSpDefPhase = s_state.spDefPhase;
        u8 prevTcPhase = s_state.tcPhase;
        u8 prevEgDefPhase = s_state.egDefPhase;
        u8 prevSdiPhase = s_state.sdiPhase;
        u8 prevEgRole = s_state.lastCfg.edgeguardRole;
        u8 prevTcRole = s_state.lastCfg.techchaseRole;
        bool wasManualReset = s_state.pendingReset;
        if (cfg.preset != prevPreset)
        {
            scenarioFlushPerCharBests(s_state, prevPreset, sess, gmKind);
        }
        if (s_state.techCustom.valid && net->tcCustomStage != NULL && extraStage() != net->tcCustomStage)
        {
            clearTechchaseCustom(net, true);
        }
        if (s_state.egCustomHmn.valid && net->egCustomStage != NULL && extraStage() != net->egCustomStage)
        {
            clearEdgeguardCustom(net);
        }
        if (net->tcPlaceMode != 0u)
        {
            if (s_state.activePreset != kScenarioTechchase)
            {
                clearTechchaseCustom(net, false);
            }
            else
            {
                s_state.pendingReset = false;
                if (net->tcPlaceGuard > 0u)
                {
                    net->tcPlaceGuard--;
                }
                display::ViewerPad pad;
                int pPort = extraHumanPort(hmnRef);
                bool hasPad = (pPort >= 0 && display::inputViewerPad(pPort, pad) && pad.connected != 0);
                u32 curBtn = hasPad ? pad.buttons : 0u;
                u32 ctype = hasPad ? static_cast<u32>(pad.controllerType) : static_cast<u32>(game::kPadTypeGcc);
                u32 fresh = curBtn & ~net->tcPrevButtons;
                net->tcPrevButtons = curBtn;
                if (net->tcPlaceGuard == 0u)
                {
                    const game::PadMap& pm = game::padMap(ctype);
                    bool dRightOk = ((fresh & game::kPadDRight) != 0u) && game::dpadModifierReady(ctype, curBtn, true);
                    if ((fresh & pm.confirm) != 0u || dRightOk)
                    {
                        pinTechchaseSpot(net, net->tcPlaceMode);
                    }
                    else if ((fresh & pm.back) != 0u)
                    {
                        if (net->tcPlaceMode == 1u && cpu::moveCpuActive()) cpu::moveCpuToggle();
                        net->tcPlaceMode = 0u;
                        storage::notice(storage::kNoticeOk, "Techchase: Move Cancelled");
                    }
                }
                syncDebugBlock(hmnRef.fighter, cpuRef.fighter);
                return;
            }
        }
        if ((s_state.activePreset == kScenarioCrouchCancel || cfg.preset == kScenarioCrouchCancel)
            && cfg.ccPreset == kCcSitCutoffRead && game::isRam(hmnRef.fighter) && game::isRam(cpuRef.fighter))
        {
            solveCcCutoffCached(net, hmnRef, cpuRef, hmnFtKind, cpuFtKind, s_state.resolvedCcAtk);
            in.ccLiveCutoffPct = net->ccCachePct;
            in.ccLiveCutoffValid = net->ccCacheValid;
        }
        if ((s_state.activePreset == kScenarioMultiHitSdi || cfg.preset == kScenarioMultiHitSdi)
            && game::isRam(hmnRef.fighter))
        {
            u8 survRt = (cfg.multiHitMove != kMultiHitAuto && cfg.multiHitMove < kMultiHitMoveCount)
                            ? multiHitMoveToRoutineId(cfg.multiHitMove)
                            : sdiResolveRoutine(cpuFtKind, cfg.sdiRoutine);
            if (survRt == kSdiRtLucasUsmash || survRt == kSdiRtLucasDairUsm || survRt == kSdiRtSquirtleUsm)
            {
                solveSdiSurvivalBorderCached(net, hmnRef, hmnFtKind, survRt, cfg.leniency, in.geom);
                in.sdiLiveSurvPct = net->sdiSurvCachePct;
                in.sdiLiveSurvValid = net->sdiSurvCacheValid;
            }
        }
        if ((s_state.activePreset == kScenarioLedgetech || cfg.preset == kScenarioLedgetech)
            && net->ltMeasValid && net->ltMeasFtKind == static_cast<s16>(cpuFtKind))
        {
            u8 targetAtk = (cfg.ledgetechAttack < kLtAtkRandom) ? cfg.ledgetechAttack : s_state.resolvedLedgetechAttack;
            if (net->ltMeasAtk == targetAtk && !ledgetechIsOffstageDair(targetAtk))
            {
                in.ltCalibInset = net->ltMeasInset;
            }
        }
        ScenarioStepAction& act = net->scratchAct;
        main::Settings& s = main::settings();
        stepScenario(s_state, cfg, in, s, act);
        if (s_state.activePreset == kScenarioCrouchCancel && cfg.ccPreset == kCcSitCutoffRead && act.warpHmn
            && game::isRam(hmnRef.fighter) && game::isRam(cpuRef.fighter))
        {
            solveCcCutoffCached(net, hmnRef, cpuRef, hmnFtKind, cpuFtKind, s_state.resolvedCcAtk);
            if (net->ccCacheValid != 0u && (s_state.ccCutoffValid == 0u || net->ccCachePct != s_state.ccCutoffPct))
            {
                s_state.ccCutoffPct = net->ccCachePct;
                s_state.ccCutoffValid = 1u;
                int cut = static_cast<int>(net->ccCachePct);
                int delta = 6 + static_cast<int>((s_state.rng >> 8) % 13u);
                int p = s_state.ccCutoffAbove != 0u ? (cut + delta) : (cut - delta);
                if (p < 0) p = 0;
                if (p > 240) p = 240;
                act.useExplicitHmnDmg = true;
                act.hmnDmg = i2f(p);
            }
        }
        if (s_state.activePreset == kScenarioSlideOff)
        {
            stepScenarioSlideOff(net, s_state, in, hmnRef, prevPreset, prevResets, prevAutoDone);
        }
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
                warpGroundClean(hmnRef, cx, in.geom.floor.centerY, i2f(s.general.playerPercent), 1.0f);
            }
        }
        if (s_state.activePreset != prevPreset
            || (s_state.activePreset == kScenarioEdgeguard && s_state.lastCfg.edgeguardRole != prevEgRole)
            || (s_state.activePreset == kScenarioTechchase && s_state.lastCfg.techchaseRole != prevTcRole))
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
            net->tcdActive = 0u;
            net->tcdLaunchApplied = 0u;
        }
        else
        {
            if (!game::frozen() && s_state.activePreset != kScenarioOff && s_state.activePreset != kScenarioComboLab)
            {
                const main::ControlSettings& cs = s.controls;
                if (s_state.activePreset == kScenarioEdgeguard && cfg.edgeguardRole == kEgRoleDefense)
                {
                    if (prevEgDefPhase != kEgDefResolved && s_state.egDefPhase == kEgDefResolved)
                    {
                        if (s_state.egLastOutcome == kEgOutRecovered || s_state.egLastOutcome == kEgOutLedge)
                        {
                            autoFadeNotifyRep(true);
                            if (autoFadeCurrentFlags().playCue) game::playDrillSuccessCue(cs.drillSuccessSound);
                        }
                        else if (s_state.egLastOutcome == kEgOutKoFail)
                        {
                            autoFadeNotifyRep(false);
                            if (autoFadeCurrentFlags().playCue) game::playDrillMissCue(cs.drillMissSound);
                        }
                    }
                }
                else if (s_state.activePreset == kScenarioShieldPressure)
                {
                    if (cfg.shieldRole == kShieldRoleOffense
                        && prevSpOffPhase != kSpOffResolved && s_state.spOffPhase == kSpOffResolved)
                    {
                        u8 r = s_state.spOffResult;
                        if (r == kSpOffOutStuffed || r == kSpOffOutShieldBreak
                            || r == kSpOffOutCrossUp || r == kSpOffOutSafe)
                        {
                            autoFadeNotifyRep(true);
                            if (autoFadeCurrentFlags().playCue) game::playDrillSuccessCue(cs.drillSuccessSound);
                        }
                        else if (r == kSpOffOutPunished || r == kSpOffOutEscaped)
                        {
                            autoFadeNotifyRep(false);
                            if (autoFadeCurrentFlags().playCue) game::playDrillMissCue(cs.drillMissSound);
                        }
                    }
                    else if (cfg.shieldRole == kShieldRoleDefense
                             && prevSpDefPhase != kSpDefResolved && s_state.spDefPhase == kSpDefResolved)
                    {
                        u8 r = s_state.oosLastResult;
                        if (r == kOosOutPunished)
                        {
                            autoFadeNotifyRep(true);
                            if (autoFadeCurrentFlags().playCue) game::playDrillSuccessCue(cs.drillSuccessSound);
                        }
                        else if (r == kOosOutHit || r == kOosOutLate || r == kOosOutBlocked)
                        {
                            autoFadeNotifyRep(false);
                            if (autoFadeCurrentFlags().playCue) game::playDrillMissCue(cs.drillMissSound);
                        }
                    }
                }
                else if (s_state.activePreset == kScenarioTechchase && cfg.techchaseRole == kTcRoleOffense)
                {
                    if (s_state.techStreak > prevTechStreak)
                    {
                        autoFadeNotifyRep(true);
                        if (autoFadeCurrentFlags().playCue) game::playDrillSuccessCue(cs.drillSuccessSound);
                    }
                    else if ((prevTcPhase != kTcMissed && s_state.tcPhase == kTcMissed)
                             || (!wasManualReset && prevTcPhase != kTcCovered && prevTcPhase != kTcMissed
                                 && prevTcPhase != kTcWaitDrop
                                 && (s_state.resetCount > prevResets || s_state.tcPhase == kTcWaitDrop)))
                    {
                        autoFadeNotifyRep(false);
                        if (autoFadeCurrentFlags().playCue) game::playDrillMissCue(cs.drillMissSound);
                    }
                }
                else if (s_state.activePreset == kScenarioMultiHitSdi)
                {
                    bool sdiFailGraded = (prevSdiPhase != kSdiGraded && s_state.sdiPhase == kSdiGraded
                                          && s_state.sdiDispOutcome != kSdiOutWhiffed)
                                         || (!wasManualReset && prevSdiPhase == kSdiTracking
                                             && s_state.resetCount > prevResets && !s_state.sdiNoContest
                                             && s_state.sdiDispOutcome == kSdiOutKo);
                    if (s_state.completionCount > prevCompletions)
                    {
                        autoFadeNotifyRep(true);
                        if (autoFadeCurrentFlags().playCue) game::playDrillSuccessCue(cs.drillSuccessSound);
                    }
                    else if (sdiFailGraded)
                    {
                        // Fire miss cue on the exact fail grade or KO transition (never 26f late on warp,
                        // and keep CPU whiffs silent).
                        autoFadeNotifyRep(false);
                        if (autoFadeCurrentFlags().playCue) game::playDrillMissCue(cs.drillMissSound);
                    }
                }
                else if (scenarioUsesPassFailStreak(s_state.activePreset))
                {
                    bool repEnded = (s_state.resetCount > prevResets) || (s_state.autoResetRepDone > prevAutoDone);
                    if (s_state.completionCount > prevCompletions)
                    {
                        autoFadeNotifyRep(true);
                        if (autoFadeCurrentFlags().playCue) game::playDrillSuccessCue(cs.drillSuccessSound);
                    }
                    else if (!wasManualReset && repEnded && s_state.scenarioRepArmed
                             && !s_state.scenarioRepCleared && !s_state.sdiNoContest)
                    {
                        autoFadeNotifyRep(false);
                        if (autoFadeCurrentFlags().playCue) game::playDrillMissCue(cs.drillMissSound);
                    }
                }
            }
            if (scenarioSyncStreakAfterStep(s_state, prevPreset, prevCompletions, prevResets, prevTechBest,
                                            prevScenarioBest, prevAutoDone, wasManualReset))
            {
                scenarioFlushPerCharBests(s_state, s_state.activePreset, sess, gmKind);
            }
            if (s_state.activePreset == kScenarioMultiHitSdi && s_state.autoResetRepDone > prevAutoDone)
            {
                scenarioCpuStateReset(s_cpuState);
            }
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
                           && s_state.spDefFlashed
                           && (s_state.spDefPhase == kSpDefPunishWin || s_state.spDefPhase == kSpDefResolved))
                          || (s_state.activePreset == kScenarioCrouchCancel && s_state.ccPhase == kCcLateFlashed)
                          || (s_state.activePreset == kScenarioShieldDrop && s_state.sdCpuPunishPhase == kSdCpuFlashed);
        if (wantDefXlu && !in.cpuAir && in.cpuActionable && in.cpuHitstun == 0 && in.cpuHitlag == 0)
        {
            setXlu(cm, 2);
        }

        if (s_state.activePreset == kScenarioCrouchCancel)
        {
            updateCcReachCache(net, cpuRef.fighter, cm, cpuFs, cpuFtKind, s_state.resolvedCcAtk, act.warpCpu);
        }

        // Ledgetech Hold Active: freeze CPU attack on its active hitbox frame
        // (and suspend gravity when airborne or in Mode 1 Offstage Spike)
        // until P1 gets hit, grabs ledge, or resets.
        bool hmnHitOrLag = in.hmnHitstun > 0 || in.hmnHitlag > 0;
        bool hmnOnLedge = hmnFs.status >= game::kStatusCliffCatchMove && hmnFs.status <= game::kStatusCliffWait;
        bool hasActiveHb = fighterHasActiveHitbox(cpuRef.fighter);
        bool ltCapsuleInPocket = false;
        if (s_state.activePreset == kScenarioLedgetech && !ledgetechIsOffstageDair(s_state.resolvedLedgetechAttack)
            && in.geom.hasLedges)
        {
            bool leftSide = s_state.resolvedSide == kScenarioSideLeft;
            const LedgeInfo& ledge = leftSide ? in.geom.leftLedge : in.geom.rightLedge;
            float outward = leftSide ? -1.0f : 1.0f;
            bool dummyBand = false;
            updateLedgetechReachCache(net, cpuRef.fighter, cpuFs, cpuFtKind, s_state.resolvedLedgetechAttack,
                                      ledge.y, outward, act.warpCpu, dummyBand);
            if (hasActiveHb)
            {
                HitboxWorldSpan pocketSpan;
                if (probeActiveAttackCapsules(cpuRef.fighter, pocketSpan, true, ledge.y - 14.0f, ledge.y + 16.0f))
                {
                    ltCapsuleInPocket = ledgetechCapsuleOverlapsPocket(
                        pocketSpan.xMin, pocketSpan.xMax, pocketSpan.yMin, pocketSpan.yMax,
                        ledge.x, ledge.y, outward);
                }
            }
        }
        if (!hasActiveHb || act.warpCpu)
        {
            net->cpuHoldActiveFrames = 0;
        }
        else if (net->cpuHoldActiveFrames < 10)
        {
            net->cpuHoldActiveFrames++;
        }
        u8 holdMinFrames = 1u;
        if (cpuFs.status == game::kStatusAttackS4) holdMinFrames = 3u;
        else if (cpuFs.status == game::kStatusAttackLw4 || cpuFs.status == game::kStatusAttackLw3
                 || cpuFs.status == game::kStatusAttackS3 || cpuFs.status == game::kStatusAttackAir)
        {
            holdMinFrames = 2u;
        }
        if (s_state.activePreset == kScenarioLedgetech && cfg.ledgetechTiming == kLtTimeHoldActive
            && hasActiveHb && !net->cpuMotionFrozen && holdMinFrames > 1u)
        {
            u8 spanCap = ledgetechActiveSpanCap(cpuRef.fighter, cpuFtKind, net);
            if (spanCap < holdMinFrames)
            {
                holdMinFrames = spanCap;
            }
        }
        bool holdDelayReady = net->cpuMotionFrozen || ltCapsuleInPocket || (net->cpuHoldActiveFrames >= holdMinFrames);
        bool wantHold = s_state.activePreset == kScenarioLedgetech && cfg.ledgetechTiming == kLtTimeHoldActive
                        && holdDelayReady
                        && shouldHoldLedgetechActive(cfg.ledgetechTiming, hasActiveHb,
                                                     hmnHitOrLag, hmnOnLedge, in.hmnOutOfPlay);
        bool cpuHitOrLag = in.cpuHitstun > 0 || in.cpuHitlag > 0;
        u8 effLtMode = ledgetechIsOffstageDair(s_state.resolvedLedgetechAttack)
                           ? static_cast<u8>(kLtModeOffstageSpike)
                           : static_cast<u8>(kLtModeBelowLedge);
        bool wantHover = s_state.activePreset == kScenarioLedgetech
                         && ((wantHold && in.cpuAir && !cpuHitOrLag)
                             || shouldHoverLedgetechSpike(effLtMode, cfg.ledgetechTiming, in.cpuAir,
                                                          hmnHitOrLag, hmnOnLedge, in.hmnOutOfPlay, cpuHitOrLag));
        setMotionFrozen(net, cpuRef.fighter, cm, wantHold, wantHover);

        // Under-Platform Slide-Off & Shield Drop (below-platform aerials):
        // disable CPU platform pass-through landing while attacking or descending
        // above the target platform lip so CPU drops cleanly back to floor.
        float cpuDownY = game::isRam(cm->m_groundModule) ? cm->m_groundModule->getDownPos(0).m_y : cpuFs.y;
        bool wantNoPassSlide = s_state.activePreset == kScenarioSlideOff && s_state.hasPlatform
                               && s_state.resolvedSlideOffAtk != kSlideAtkOnPlatFtilt && in.cpuAir
                               && (s_state.sinceResetFrames <= 2u
                                   || ((cpuFs.status == game::kStatusAttackAir || in.cpuVy < -0.1f)
                                       && cpuDownY > s_state.slideTargetPlatY - 2.0f));
        bool wantNoPassSd = s_state.activePreset == kScenarioShieldDrop && s_state.hasPlatform
                            && !s_state.sdOnPlat && s_state.resolvedShieldDropAtk != kSdResOff && in.cpuAir
                            && (cpuFs.status == game::kStatusAttackAir || in.cpuVy < -0.1f)
                            && cpuDownY > s_state.sdPlatY - 2.0f;
        setSlideNoPass(net, cm, wantNoPassSlide || wantNoPassSd);

        const ScenarioSpawns& sp = act.spawns;
        const bool ccKeepLiveDmg =
            (s_state.activePreset == kScenarioCrouchCancel && cfg.ccPercent == kCcPctCurrent && !act.useExplicitHmnDmg);
        float hmnDmg = act.useExplicitHmnDmg ? act.hmnDmg : (ccKeepLiveDmg ? -1.0f : i2f(s.general.playerPercent));
        float cpuDmg = act.useExplicitCpuDmg ? act.cpuDmg : i2f(s.cpu.percent);
        if (act.warpHmn || act.warpCpu)
        {
            restoreRuntimeMods();
            game::advantageClearOpen();
            if (s_state.activePreset == kScenarioMultiHitSdi && cpuFtKind == 0x0A)
            {
                // Clean Ness PK Fire bolt / flame pillar (Article 1) across warps.
                removeFighterArticleAll(cm, 1);
            }
            if (s_state.activePreset == kScenarioLedgetech)
            {
                scenarioCpuStateReset(net->cpuState);
            }
        }
        const bool isTechchaseDef = (s_state.activePreset == kScenarioTechchase && cfg.techchaseRole == kTcRoleDefense);
        if (act.warpHmn && !isTechchaseDef)
        {
            if (act.edgeguardLaunchHmn && in.geom.hasLedges)
            {
                applyEdgeguardLaunch(hmnRef, in.geom, cfg.edgeguardStrength, s_state.resolvedSide, s_state.rng, hmnDmg,
                                     cfg.variance);
            }
            else if (sp.hmnRevivalPlat)
            {
                placeOnRevivalPlatform(net, hmnRef, sp.hmnX, sp.hmnY, sp.hmnLr, hmnDmg, act.hmnSpendDj);
            }
            else if (sp.hmnFalling)
            {
                warpAirClean(hmnRef, sp.hmnX, sp.hmnY, hmnDmg, sp.hmnLr, act.refreshHmnAir, act.hmnSpendDj,
                             sp.hmnTumbleDrop ? static_cast<int>(game::kStatusDamageFall) : -1);
                if (s_state.activePreset == kScenarioLedgetech)
                {
                    // Prevent frame-1 instant ledge magnet on Instant Drop spawns near the lip (Popo & Nana).
                    for (int fi = 0; fi < 2; fi++)
                    {
                        Fighter* ff = pairFighter(hmnRef, fi);
                        const soModuleEnumeration* hm = ff != NULL ? game::fighterModules(ff) : NULL;
                        if (hm != NULL && game::isRam(hm->m_workManageModule))
                        {
                            hm->m_workManageModule->setInt(6, 0x10000002); // Int_Cliff_No_Catch_Frame (ft/fighter.h)
                        }
                    }
                }
            }
            else
            {
                bool hmnOnPlat = s_state.hasPlatform && (!in.geom.floor.valid || sp.hmnY > in.geom.floor.centerY + 2.0f);
                int hmnTargetSt = sp.hmnDownWait ? static_cast<int>(game::kStatusDownWait)
                                                 : (sp.hmnSlideLag ? static_cast<int>(game::kStatusLanding) : -1);
                warpGroundClean(hmnRef, sp.hmnX, sp.hmnY, hmnDmg, sp.hmnLr, false, hmnTargetSt, hmnOnPlat);
                if (s_state.activePreset == kScenarioMultiHitSdi && cpuFtKind == 0x0A)
                {
                    // 2f grace invincibility shields against a deleting PK Fire pillar ticking on the warp frame.
                    setXlu(hm, 2);
                }
                if (s_state.activePreset == kScenarioMultiHitSdi && s_state.resolvedSdiRoutine == kSdiRtFoxUthrow
                    && game::isRam(hm->m_controllerModule))
                {
                    hm->m_controllerModule->setOff(true);
                    net->hmnPreGrabLocked = true;
                }
            }
            s_placedPlayer[0] = static_cast<s8>(hmnRef.playerNo);

            // Non-intrusive notice if current stage side lacks a vertical wall below ledge.
            if (s_state.activePreset == kScenarioLedgetech && in.geom.hasLedges)
            {
                int wSide = s_state.resolvedSide == kScenarioSideLeft ? 0 : 1;
                u8 sideBit = static_cast<u8>(1u << wSide);
                if (!in.geom.hasWall[wSide] && (net->ledgetechWallWarnMask & sideBit) == 0u)
                {
                    net->ledgetechWallWarnMask |= sideBit;
                    storage::notice(storage::kNoticeWarn, "No wall below ledge on this stage");
                }
            }
        }
        bool cpuLaunchedEdgeguard = false;
        if (act.warpCpu && !isTechchaseDef)
        {
            if (s_state.activePreset == kScenarioEdgeguard && cfg.edgeguardRole == kEgRoleOffense && in.geom.hasLedges)
            {
                spawnEdgeguardCpu(cpuRef, in.geom, cfg, s_state.resolvedSide, s_state.rng, cpuDmg, &sp, false);
                cpuLaunchedEdgeguard = act.edgeguardLaunchCpu;
            }
            else if (sp.cpuFalling)
            {
                int cpuTargetSt = sp.cpuTumbleDrop ? static_cast<int>(game::kStatusDamageFall) : -1;
                warpAirClean(cpuRef, sp.cpuX, sp.cpuY, cpuDmg, sp.cpuLr, act.refreshCpuAir, false, cpuTargetSt);
                if (sp.cpuSlideRise)
                {
                    // Apply native Jump velocity first, then re-anchor the ECB and disable
                    // pass-through platform landing after changeStatusForce so warping
                    // downward from above a platform cannot snag the platform lip.
                    forceStatus(cpuRef.fighter, game::kStatusJump);
                    if (game::isRam(cm->m_groundModule) && game::isRam(cm->m_postureModule))
                    {
                        Vec3f jp3 = cm->m_postureModule->getPos();
                        Vec2f jp2(jp3.m_x, jp3.m_y);
                        cm->m_groundModule->initRhombus(0);
                        cm->m_groundModule->relocate(&jp2, 0);
                        cm->m_groundModule->setShapeSafePos(&jp2, 0);
                    }
                    setSlideNoPass(net, cm, true);
                }
                if (sp.cpuTumbleDrop)
                {
                    setXlu(cm, 28);
                    net->dropIntangActive = true;
                }
            }
            else
            {
                bool cpuOnPlat = s_state.hasPlatform && (!in.geom.floor.valid || sp.cpuY > in.geom.floor.centerY + 2.0f);
                float spawnCpuX = sp.cpuX;
                if (s_state.activePreset == kScenarioLedgetech
                    && !ledgetechIsOffstageDair(s_state.resolvedLedgetechAttack)
                    && in.geom.hasLedges && net->ltMeasValid
                    && net->ltMeasFtKind == static_cast<s16>(cpuFtKind)
                    && net->ltMeasAtk == s_state.resolvedLedgetechAttack)
                {
                    bool leftSide = s_state.resolvedSide == kScenarioSideLeft;
                    const LedgeInfo& ledge = leftSide ? in.geom.leftLedge : in.geom.rightLedge;
                    float outward = leftSide ? -1.0f : 1.0f;
                    float halfW = in.geom.floor.valid ? (in.geom.floor.rightX - in.geom.floor.leftX) * 0.5f : 50.0f;
                    float calInset = clampf(net->ltMeasInset + i2f(net->spacingOffset), 1.8f, minf(20.0f, halfW * 0.45f));
                    spawnCpuX = ledge.x - outward * calInset;
                }
                warpGroundClean(cpuRef, spawnCpuX, sp.cpuY, cpuDmg, sp.cpuLr, false,
                                act.cpuDownWait ? static_cast<int>(game::kStatusDownWait) : -1, cpuOnPlat);
            }
            s_placedPlayer[1] = static_cast<s8>(cpuRef.playerNo);
        }
        if (act.resetComboTrainer)
        {
            display::clearStaling();
            comboLabReset();
            if (s_state.activePreset == kScenarioComboLab && act.warpHmn && act.warpCpu)
            {
                comboLabSetAnchors(sp.hmnX, sp.hmnY, sp.hmnLr, sp.cpuX, sp.cpuY);
            }
            if (act.warpHmn && curatedMenuAllowsOlimar(curatedModeForScenario(s_state.activePreset)))
            {
                main::extraOlimarAction(main::kOlimarApplyStartLineup, 0u, 0u);
            }
            coreDrillEnginesRepReset();
            floatPsResetTransient();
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

        // Techchase > Role: Defense live finite state machine & knockdown launch driver.
        if (isTechchaseDef)
        {
            stepTechchaseDefenseLive(net, cfg, in, hmnRef, cpuRef, hm, cm, s, sess, gmKind, wasManualReset);
        }
        else
        {
            net->tcdActive = 0u;
            net->tcdLaunchApplied = 0u;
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
        if (p < kScenarioShieldPressure
            && !(p == kScenarioEdgeguard && s_state.lastCfg.edgeguardRole == kEgRoleDefense)
            && !(p == kScenarioTechchase && s_state.lastCfg.techchaseRole == kTcRoleDefense))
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

        if (p == kScenarioTechchase && cfg.techchaseRole == kTcRoleDefense)
        {
            out.buttons = 0u;
            out.x = 0.0f;
            out.y = 0.0f;
            const TechchaseDefChaserCmd& ch = net->tcdOut.chaser;
            if (ch.active != 0u)
            {
                u32 btn = 0u;
                if ((ch.buttons & kTcdBtnAttack) != 0u) btn |= cpu::button::kAttack;
                if ((ch.buttons & kTcdBtnSpecial) != 0u) btn |= cpu::button::kSpecial;
                if ((ch.buttons & kTcdBtnJump) != 0u) btn |= cpu::button::kJump;
                if ((ch.buttons & kTcdBtnGuard) != 0u) btn |= cpu::button::kGuard;
                if ((ch.buttons & kTcdBtnGrab) != 0u) btn |= (cpu::button::kAttack | cpu::button::kGuard);
                out.buttons = btn;
                out.x = ch.stickX;
                out.y = ch.stickY;
            }
            return true;
        }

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
        in.shieldDefCpuCanAct = (s_state.spDefPhase == kSpDefAttack);
        in.shieldDropAttack = s_state.resolvedShieldDropAtk;
        in.slideOffAttack = s_state.resolvedSlideOffAtk;
        in.grabAction = cfg.grabAction;
        in.spacingOffset = net->spacingOffset;
        in.leniency = cfg.leniency;
        in.sdiPreset = cfg.sdiPreset;
        in.sdiLucasSetup = cfg.sdiLucasSetup;
        in.sdiRoutineId = s_state.resolvedSdiRoutine;
        in.ledgetechMode = cfg.ledgetechMode;
        in.ledgetechPreset = cfg.ledgetechPreset;
        in.slideOffPreset = cfg.slideOffPreset;
        in.ccPreset = cfg.ccPreset;
        in.ccMove = cfg.ccMove;
        in.ccResolvedAtk = s_state.resolvedCcAtk;
        in.ccRandomDelay = cfg.ccRandomDelay;
        if (p == kScenarioCrouchCancel && net->ccMeasValid
            && net->ccMeasFtKind == static_cast<s16>(game::fighterKind(who.entryId, who.sub))
            && net->ccMeasAtk == s_state.resolvedCcAtk)
        {
            if (s_state.resolvedCcAtk == kCcResDash)
            {
                float mid = net->ccMeasXMin + 0.65f * (net->ccMeasXMax - net->ccMeasXMin);
                in.ccAttackReach = clampf(mid, 9.0f, 34.0f);
                in.ccAttackMinReach = clampf(net->ccMeasXMin + 2.0f, 7.0f, 22.0f);
            }
            else if (s_state.resolvedCcAtk <= kCcResFTilt)
            {
                in.ccAttackReach = clampf(net->ccMeasXMax - 2.0f, 6.5f, 22.0f);
            }
        }
        in.grabMixup = cfg.grabMixup;
        in.edgeguardRole = cfg.edgeguardRole;
        in.edgeguardCpuGuard = s_state.egResolvedCpuGuard;
        in.targetPlatY = p == kScenarioSlideOff ? s_state.slideTargetPlatY : s_state.sdPlatY;
        in.holdShieldWin = (p == kScenarioSlideOff && s_state.slidePunishFrames > 0u)
                           || (p == kScenarioShieldDrop && s_state.sdPunishFrames > 0u);
        in.idleGateActive = s_state.idleGatePending;
        in.hasPlatform = s_state.hasPlatform;
        in.rng = geomNextRng(s_state.rng) ^ game::frameCounter();
        in.cpuFtKind = game::fighterKind(who.entryId, who.sub);
        in.hmnFtKind = game::fighterKind(refs[hi].entryId, false);
        if (p == kScenarioLedgetech && net->ltMeasValid
            && net->ltMeasFtKind == static_cast<s16>(in.cpuFtKind)
            && net->ltMeasAtk == s_state.resolvedLedgetechAttack)
        {
            in.ledgetechInset = net->ltMeasInset;
        }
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
        if (p == kScenarioMultiHitSdi)
        {
            if (game::isRam(refs[hi].fighter) && game::isRam(refs[hi].fighter->m_moduleAccesser))
            {
                float gr = extraConstFloat(refs[hi].fighter->m_moduleAccesser, 3023u);
                float mf = extraConstFloat(refs[hi].fighter->m_moduleAccesser, 3024u);
                if (gr > 0.005f && gr < 1.0f) in.hmnGrav = gr;
                if (mf > 0.2f && mf < 8.0f) in.hmnMaxFall = mf;
            }
            StageGeometry geom;
            bool needPlats = (s_state.resolvedSdiRoutine == kSdiRtFoxUthrow);
            liveGeometry(geom, false, needPlats);
            if (geom.floor.valid)
            {
                in.floorLeftX = geom.floor.leftX;
                in.floorRightX = geom.floor.rightX;
                in.floorY = geom.floor.centerY;
                in.floorValid = true;
            }
            float platFloorY = in.floorValid ? in.floorY : 0.0f;
            if (needPlats)
            {
                float hmnFutureX = in.hmnX + in.hmnVx * 6.0f;
                for (int pi = 0; pi < geom.platformCount; pi++)
                {
                    const StagePlatform& pl = geom.platforms[pi];
                    if (pl.valid && hmnFutureX >= pl.leftX - 2.0f && hmnFutureX <= pl.rightX + 2.0f
                        && pl.y <= in.hmnY + 6.5f && pl.y > platFloorY)
                    {
                        platFloorY = pl.y;
                    }
                }
            }
            in.sdiFloorY = platFloorY;
            bool sdiDone = (s_state.sdiPhase == kSdiGraded || s_state.sdiPhase == kSdiWhiffed);
            u8 rt = s_state.resolvedSdiRoutine;
            bool singleMoveRt = (rt != kSdiRtFoxUthrow && rt != kSdiRtLucasDairUsm && rt != kSdiRtFoxDrillShine);
            in.sdiHoldIdle = sdiDone || (singleMoveRt && s_state.sdiPhase == kSdiTracking && s_state.sdiCpuAttackDone);
        }
        if (p == kScenarioLedgetech || (p == kScenarioEdgeguard && cfg.edgeguardRole == kEgRoleDefense))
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
                                         float damage)
    {
        if (s_net == NULL || s_net->state.activePreset != kScenarioEdgeguard
            || s_net->state.lastCfg.edgeguardRole == kEgRoleDefense
            || s_net->state.lastCfg.autoReset == 0 || !geom.hasLedges)
        {
            return false;
        }
        ScenarioState& st = s_net->state;
        if (st.egCustomHmn.valid && s_net->egCustomStage != NULL && extraStage() != s_net->egCustomStage)
        {
            clearEdgeguardCustom(s_net);
        }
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
                bool onLedge = cpuFs.status >= game::kStatusCliffCatchMove && cpuFs.status <= game::kStatusCliffWait;
                st.egLastOutcome = koClear ? static_cast<u8>(kEgOutKoClear)
                                           : (onLedge ? static_cast<u8>(kEgOutLedge) : static_cast<u8>(kEgOutRecovered));
                if (scenarioRecordEdgeguardResult(st, koClear))
                {
                    scenarioFlushPerCharBests(st, kScenarioEdgeguard,
                                              drills::sessionIn(main::services().settings()),
                                              drills::liveHumanGmKind());
                }
                if (!game::frozen())
                {
                    if (koClear)
                    {
                        game::playDrillSuccessCue(main::settings().controls.drillSuccessSound);
                    }
                    else
                    {
                        game::playDrillMissCue(main::settings().controls.drillMissSound);
                    }
                }
            }
        }
        st.sinceResetFrames = 0;
        coreDrillEnginesRepReset();
        floatPsResetTransient();
        pplusTechReset();
        resetComboCounterHud();
        ScenarioConfig cfg;
        readMenuConfigInto(cfg);
        st.resolvedSide = resolveScenarioSide(cfg.side, st.altSideToggle, rng);
        float effDmg = damage;
        if (cfg.randomPercent != kScenarioVarOff)
        {
            float baseDmg = damage >= 0.0f ? damage : i2f(main::settings().cpu.percent);
            effDmg = applyScenarioPercentVariance(cfg.randomPercent, baseDmg, rng);
        }
        bool spawned = false;
        if (cfg.edgeguardSetup == kEgSetupSpawn && cfg.variance != kScenarioVarOff)
        {
            ScenarioConfig resolvedCfg;
            memcpy(&resolvedCfg, &cfg, sizeof(cfg));
            resolvedCfg.side = st.resolvedSide;
            ScenarioSpawns sp;
            computeScenarioSpawnsEx(resolvedCfg, game::fighterKind(ref.entryId, false), rng, geom, sp, NULL, -1,
                                    &st.egCustomHmn);
            if (sp.valid)
            {
                spawned = spawnEdgeguardCpu(ref, geom, cfg, st.resolvedSide, rng, effDmg, &sp, true);
            }
            else
            {
                spawned = spawnEdgeguardCpu(ref, geom, cfg, st.resolvedSide, rng, effDmg, NULL, true);
            }
        }
        else
        {
            spawned = spawnEdgeguardCpu(ref, geom, cfg, st.resolvedSide, rng, effDmg, NULL, true);
        }
        if (spawned)
        {
            game::FighterRef refs[game::kMaxFighters];
            int n = game::listFighters(refs, game::kMaxFighters);
            game::FighterRef hmnRef, cpuRef;
            bool haveHmn = false, haveCpu = false;
            if (findHmnAndCpu(refs, n, hmnRef, cpuRef, haveHmn, haveCpu) && haveHmn)
            {
                game::FighterState hmnFs;
                if (!game::readState(hmnRef, hmnFs)
                    || (hmnFs.status != game::kStatusDead && hmnFs.status != game::kStatusStandby))
                {
                    // Always reset HMN cleanly on BOTH KO and fail/CPU recovery so HMN is never
                    // stranded offstage, honoring saved ledge-relative spot and Random Spacing.
                    float hx = 0.0f, hy = 0.0f, hlr = 1.0f;
                    resolveEdgeguardHmnSpawn(geom, st.resolvedSide, cfg.variance, &st.egCustomHmn, rng, hx, hy, hlr);
                    float hmnDmg = i2f(main::settings().general.playerPercent);
                    bool hmnOnPlat = !geom.floor.valid || hy > geom.floor.centerY + 2.0f;
                    warpGroundClean(hmnRef, hx, hy, hmnDmg, hlr, false, -1, hmnOnPlat);
                    st.lastCorrectWritten[0] = kCorrectGroundCliffStop;
                }
            }
        }
        return spawned;
    }

    bool scenarioPresetsComboLabNextAnchors(const StageGeometry& geom, u32& rng, float& hmnX, float& hmnY,
                                            float& cpuX, float& cpuY, float& cpuDmg)
    {
        if (s_net == NULL || s_net->state.activePreset != kScenarioComboLab || !geom.floor.valid)
        {
            return false;
        }
        ScenarioConfig cfg;
        readMenuConfigInto(cfg);
        const bool moveAnchors =
            (cfg.side == kScenarioSideAlternate || cfg.side == kScenarioSideRandom || cfg.variance != kScenarioVarOff);
        if (!moveAnchors && cfg.randomPercent == kScenarioVarOff)
        {
            return false;
        }
        if (cfg.randomPercent != kScenarioVarOff)
        {
            float baseDmg = cpuDmg >= 0.0f ? cpuDmg : i2f(main::settings().cpu.percent);
            cpuDmg = applyScenarioPercentVariance(cfg.randomPercent, baseDmg, rng);
        }
        if (!moveAnchors)
        {
            // Preserve custom Place CPU anchors when only Random % is active.
            return false;
        }
        ScenarioState& st = s_net->state;
        st.resolvedSide = resolveScenarioSide(cfg.side, st.altSideToggle, rng);
        ScenarioConfig resolvedCfg;
        memcpy(&resolvedCfg, &cfg, sizeof(cfg));
        resolvedCfg.side = st.resolvedSide;
        ScenarioSpawns sp;
        computeScenarioSpawnsEx(resolvedCfg, -1, rng, geom, sp);
        if (!sp.valid)
        {
            return false;
        }
        hmnX = sp.hmnX;
        hmnY = sp.hmnY;
        cpuX = sp.cpuX;
        cpuY = sp.cpuY;
        return true;
    }
}
}
