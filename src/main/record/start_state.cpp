#include "main/record/start_state.h"

#include <ft/fighter.h>
#include <so/controller/so_controller_module_impl.h>
#include <so/effect/so_effect_module_impl.h>
#include <so/ground/so_ground_module_impl.h>
#include <so/ground/so_ground_shape_impl.h>
#include <so/kinetic/so_kinetic_module_impl.h>
#include <so/posture/so_posture_module_impl.h>
#include <so/situation/so_situation_module_impl.h>
#include <so/so_module_accesser.h>
#include <so/status/so_status_module_impl.h>
#include <so/stop/so_stop_module_impl.h>
#include <so/work/so_work_manage_module_impl.h>
#include <string.h>

#include "main/cpu/view.h"
#include "main/extra.h"
#include "main/game/body.h"
#include "main/game/fighters.h"
#include "main/game/olimar_warp.h"
#include "main/game/status_ids.h"
#include "main/lab.h"
#include "shared/game/mem.h"
#include "shared/log.h"

// Game calls (RSBE01 rev 2 symbols and lib/BrawlHeaders declarations; their
// effect is checked by scripts/record_tests.py on every run):
//  - Fighter::warp(Vec3f*, float lr, u32) (sora_melee .text+0x13C860):
//    puts the fighter at a position, facing lr.
//  - soStatusModule::changeStatus (header virtual) to Wait (0).
//  - soGroundModule::attachGround(0) and setStGroundForce(0) (header
//    virtuals): the fighter is attached to the ground line under it and
//    counts as standing there.
//  - soKineticModule::clearSpeedAll, soStopModule::cancelHitStop (header
//    virtuals; the stop module's getters are already used by cpu/view.cpp).
//  - The last hit's launch: the kinetic module's damage energy
//    (cpu::clearKnockback).
//  - Hitstun: instance work int 0x38 (see game/fighters.cpp), set to 0.
//  - Damage: ftOwner::setDamage as Training's own option (game::setDamage).
//  - Shield health: instance work float 3 (cpu::setShieldHealth).
//  - Position +0xC and facing +0x40 of the posture module (cpu/view.cpp).
namespace tm {
namespace record {
    enum {
        kPosturePos = 0xC,
        kPostureLr = 0x40,
        kWorkInstance = 0x20,
        kGeneralWorkInts = 0xC,
        kGeneralWorkIntCount = 0x10,
        kHitstunInt = 0x38
    };

    static float floatAt(const void* base, u32 offset)
    {
        return *reinterpret_cast<const float*>(reinterpret_cast<u32>(base) + offset);
    }

    static void setWorkInt(void* workModule, u32 index, s32 value)
    {
        void* work = reinterpret_cast<void*>(game::wordAt(workModule, kWorkInstance));
        if (!game::isRam(work))
        {
            return;
        }
        s32* ints = reinterpret_cast<s32*>(game::wordAt(work, kGeneralWorkInts));
        if (game::isRam(ints) && index < game::wordAt(work, kGeneralWorkIntCount))
        {
            ints[index] = value;
        }
    }

    TM_STATIC_ASSERT(kLiteCorrectGroundCliffStop == soGroundShapeImpl::Correct_Ground_Cliff_Stop,
                     tm_lite_correct_ground_matches_brawl);
    TM_STATIC_ASSERT(kLiteCorrectAir == soGroundShapeImpl::Correct_Air,
                     tm_lite_correct_air_matches_brawl);

    struct Saved {
        int entryId;
        float x, y, z;
        float lr;
        float damage;
        float shield;
        s8 player;
        s8 jumpsUsed;
        bool haveShield;
        bool air;
    };

    static u8 s_humanMaskOverride = 0u;

    static bool canPlace(Fighter* f)
    {
        const soModuleEnumeration* m = game::fighterModules(f);
        if (m == NULL || !game::isRam(m->m_postureModule) || !game::isRam(m->m_statusModule)
            || !game::isRam(m->m_kineticModule) || !game::isRam(m->m_stopModule) || !game::isRam(m->m_workManageModule)
            || !game::isRam(m->m_groundModule))
        {
            return false;
        }
        int curStatus = m->m_statusModule->getStatusKind();
        return curStatus != game::kStatusDead && curStatus != game::kStatusStandby;
    }

    static bool capture(int player, Saved& out)
    {
        game::FighterRef ref;
        if (!game::findFighterByPlayer(player, ref))
        {
            return false;
        }
        const soModuleEnumeration* m = game::fighterModules(ref.fighter);
        if (m == NULL || !game::isRam(m->m_postureModule))
        {
            return false;
        }
        if (game::isRam(m->m_statusModule))
        {
            int curStatus = m->m_statusModule->getStatusKind();
            if (curStatus == game::kStatusDead || curStatus == game::kStatusStandby)
            {
                return false;
            }
        }
        out.player = static_cast<s8>(player);
        out.entryId = ref.entryId;
        out.x = floatAt(m->m_postureModule, kPosturePos);
        out.y = floatAt(m->m_postureModule, kPosturePos + 4);
        out.z = floatAt(m->m_postureModule, kPosturePos + 8);
        out.lr = floatAt(m->m_postureModule, kPostureLr) < 0.0f ? -1.0f : 1.0f;
        out.damage = game::damage(ref);
        out.shield = 0.0f;
        out.haveShield = cpu::shieldHealth(ref.fighter, out.shield);
        out.air = game::isRam(m->m_situationModule) && m->m_situationModule->getKind() == Situation_Air;
        out.jumpsUsed = static_cast<s8>(game::instanceInt(m, 1));
        return true;
    }

    // Warp, update facing, conditionally attach ground, force status/correct,
    // restore jump/air transition groups, clear velocity/knockback/controller,
    // and restore shield health.
    static bool place(Fighter* f, int ftKind, const Saved& s, bool mirror, bool isCpu)
    {
        if (!canPlace(f))
        {
            return false;
        }
        soModuleEnumeration* m = const_cast<soModuleEnumeration*>(game::fighterModules(f));
        int curStatus = m->m_statusModule->getStatusKind();
        if (curStatus == game::kStatusRebirth && game::isRam(m->m_effectModule))
        {
            enum { kRaRebirthEffect = 0x20000003 };
            int handle = m->m_workManageModule->getInt(kRaRebirthEffect);
            if (handle != 0)
            {
                m->m_effectModule->kill(handle, true, true);
                m->m_workManageModule->setInt(0, kRaRebirthEffect);
            }
        }
        Vec3f pos(mirror ? -s.x : s.x, s.y, s.z);
        float lr = mirror ? -s.lr : s.lr;
        if (m->m_stopModule->getHitStopRealFrame() > 0)
        {
            m->m_stopModule->cancelHitStop();
        }
        setWorkInt(m->m_workManageModule, kHitstunInt, 0);
        f->warp(&pos, lr, 0);
        m->m_postureModule->updateRotYLr();
        bool attachOk = false;
        if (!s.air)
        {
            m->m_groundModule->setCorrect(soGroundShapeImpl::Correct_Ground_Cliff_Stop, 0);
            attachOk = m->m_groundModule->attachGround(0);
            if (attachOk)
            {
                m->m_groundModule->setStGroundForce(0);
            }
        }
        int targetStatus = game::kStatusWait;
        u32 targetCorrect = kLiteCorrectGroundCliffStop;
        s32 targetJumps = 0;
        resolveLiteRestore(s.air, attachOk, s.jumpsUsed, targetStatus, targetCorrect, targetJumps);
        m->m_statusModule->changeStatusForce(targetStatus, f->m_moduleAccesser);
        m->m_groundModule->setCorrect(static_cast<soGroundShapeImpl::CorrectKind>(targetCorrect), 0);
        setWorkInt(m->m_workManageModule, 1, targetJumps);
        if (targetStatus == game::kStatusFall)
        {
            m->m_statusModule->enableTransitionTermAll(game::kGroupAirSpecial);
            m->m_statusModule->enableTransitionTermAll(game::kGroupAirEscape);
        }
        m->m_kineticModule->clearSpeedAll();
        cpu::clearKnockback(f);
        if (game::isRam(m->m_controllerModule))
        {
            // Never call resetButton/resetMainStick/resetSubStick on a human
            // fighter: zeroing held state in soControllerModule synthesizes
            // fake rising button edges (e.g. held L/R shield -> airdodge) and
            // fake stick flicks on frame 1 (sora_melee.rel 0x80764BA4..4F98).
            if (isCpu)
            {
                m->m_controllerModule->resetButton();
                m->m_controllerModule->resetMainStick();
                m->m_controllerModule->resetSubStick();
            }
            m->m_controllerModule->resetTrigger();
            m->m_controllerModule->resetFlickX();
            m->m_controllerModule->resetFlickY();
        }
        if (s.haveShield)
        {
            cpu::setShieldHealth(f, s.shield);
        }
        if (ftKind == game::kOlimarFtKind)
        {
            main::extraWarpOlimarPikmin(f, targetStatus == game::kStatusFall ? game::kOlimarFlagAirborne : 0u);
        }
        return true;
    }

    static bool restoreOne(const game::FighterRef& ref, const Saved& s, bool mirror, const int* extra, int sideIdx)
    {
        bool isCpu = (s_humanMaskOverride != 0u)
                         ? ((ref.playerNo < 0 || ref.playerNo >= 4)
                            || (s_humanMaskOverride & (1u << ref.playerNo)) == 0u)
                         : ref.cpu;
        if (!place(ref.fighter, game::fighterKind(ref.entryId, false), s, mirror, isCpu))
        {
            return false;
        }
        if (ref.partner != NULL)
        {
            place(ref.partner, game::fighterKind(ref.entryId, true), s, mirror, true);
        }
        if (!isCpu && s_humanMaskOverride == 0u)
        {
            lab::latchResetActionGuard(ref.port);
        }
        if (extra != NULL)
        {
            float dmg = s.damage + static_cast<float>(extra[sideIdx]);
            game::setDamage(ref, dmg > 999.0f ? 999.0f : dmg);
        }
        return true;
    }

    class LiteStartState : public StartState {
    public:
        Saved side[2];
        Saved extraSide[2];
        u8 extraCount;
        bool have;

        virtual const char* name() const
        {
            return "lite";
        }

        virtual bool save(const Players& who, const char*& why)
        {
            Saved hmn, cpu;
            if (!capture(who.hmn, hmn) || !capture(who.cpu, cpu))
            {
                why = "both fighters must be in the match";
                return false;
            }
            memcpy(&side[0], &hmn, sizeof(Saved));
            memcpy(&side[1], &cpu, sizeof(Saved));
            extraCount = 0;
            game::FighterRef refs[game::kMaxFighters];
            int n = game::listFighters(refs, game::kMaxFighters);
            for (int i = 0; i < n && extraCount < 2; i++)
            {
                int p = refs[i].playerNo;
                if (p != who.hmn && p != who.cpu && capture(p, extraSide[extraCount]))
                {
                    extraCount++;
                }
            }
            have = true;
            return true;
        }

        virtual bool restore(bool mirror, const int* extra, const char*& why)
        {
            if (!have)
            {
                why = "no positions saved";
                return false;
            }
            game::FighterRef refs[2];
            for (int i = 0; i < 2; i++)
            {
                if (!game::findFighterByPlayer(side[i].player, refs[i]) || refs[i].entryId != side[i].entryId)
                {
                    why = "a saved fighter left the match";
                    return false;
                }
                if (!canPlace(refs[i].fighter))
                {
                    why = "a fighter is not readable";
                    return false;
                }
            }
            for (int i = 0; i < 2; i++)
            {
                if (!restoreOne(refs[i], side[i], mirror, extra, i))
                {
                    why = "a fighter is not readable";
                    return false;
                }
            }
            for (int i = 0; i < extraCount; i++)
            {
                game::FighterRef er;
                const Saved& es = extraSide[i];
                if (game::findFighterByPlayer(es.player, er) && er.entryId == es.entryId)
                {
                    restoreOne(er, es, mirror, extra, er.cpu ? 1 : 0);
                }
            }
            return true;
        }

        virtual void clear()
        {
            extraCount = 0;
            have = false;
        }

        virtual bool saved() const
        {
            return have;
        }

        virtual Players players() const
        {
            Players p;
            p.hmn = have ? side[0].player : -1;
            p.cpu = have ? side[1].player : -1;
            return p;
        }
    };

    static LiteStartState s_lite;

    StartState& liteStartState()
    {
        return s_lite;
    }

#ifdef __MWERKS__
#pragma force_active on
#endif
    void liteSetHumanMaskOverride(u8 humanMask)
    {
        s_humanMaskOverride = humanMask;
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif

#ifdef __MWERKS__
#pragma force_active on
#endif
    bool liteGet(LitePlacement out[2], Players& who)
    {
        if (!s_lite.have)
        {
            return false;
        }
        for (int i = 0; i < 2; i++)
        {
            const Saved& s = s_lite.side[i];
            out[i].x = s.x;
            out[i].y = s.y;
            out[i].z = s.z;
            out[i].lr = s.lr;
            out[i].damage = s.damage;
            out[i].shield = s.shield;
            out[i].haveShield = s.haveShield;
            out[i].air = s.air;
            out[i].jumpsUsed = s.jumpsUsed;
        }
        who = s_lite.players();
        return true;
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif

    bool liteSet(const Players& who, const LitePlacement in[2], const char*& why)
    {
        int players[2] = {who.hmn, who.cpu};
        Saved next[2];
        for (int i = 0; i < 2; i++)
        {
            game::FighterRef ref;
            if (!game::findFighterByPlayer(players[i], ref))
            {
                why = "both fighters must be in the match";
                return false;
            }
            next[i].player = static_cast<s8>(players[i]);
            next[i].entryId = ref.entryId;
            next[i].x = in[i].x;
            next[i].y = in[i].y;
            next[i].z = in[i].z;
            next[i].lr = in[i].lr < 0.0f ? -1.0f : 1.0f;
            next[i].damage = in[i].damage;
            next[i].shield = in[i].shield;
            next[i].haveShield = in[i].haveShield;
            next[i].air = in[i].air;
            s8 j = in[i].jumpsUsed;
            next[i].jumpsUsed = j < 0 ? 0 : (j > 15 ? 15 : j);
        }
        memcpy(s_lite.side, next, sizeof(s_lite.side));
        s_lite.extraCount = 0;
        s_lite.have = true;
        return true;
    }
}
}
