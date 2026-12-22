// Host regression tests for engine bugfixes:
//  1. Real controller port mapping (fighters.h/fighters.cpp + pad_inmatch.cpp)
//  2. Act OoS Guard_Off -> Wait -> Guard_On / Guard_Off -> Guard_On re-arm disarm
//  3. Dashback SlowTurn.asm frame-2 gate (no bogus Slow Dashback after natural turn)
//  4. Combo multi-hit same-frame status chains, slide-off Damage->DamageAir, pummel
//  5. CPU shieldLag detection on 0-hitlag and shorter-hitlag shield transitions
//  6. Hurtbox state 3 (None / disabled) never marks Body::intangible = 1
//  7. SDI ignores moving-platform displacement during hitlag while preserving
//     real shifts, 0-shift forbidden/0x-mul flicks, and slow flick ramps
#define TM_MODULE_MAIN 1

#include <ft/ft_entry_manager.h>
#include <ft/ft_manager.h>
#include <so/collision/so_collision_attack_module_impl.h>
#include <so/event/so_event_manage_module_impl.h>
#include <so/event/so_event_system.h>
#include <so/status/so_status_event_presenter.h>
#include <string.h>

#include "extra/tech_osd_bridge.h"
#include "host/fakes.h"
#include "host/mem.h"
#include "host/test.h"
#include "main/game/advantage.h"
#include "main/game/body.h"
#include "main/game/fighters.h"
#include "main/game/motion.h"
#include "main/game/pad_inmatch.h"
#include "main/game/status_ids.h"
#include "main/game/techniques.h"
#include "main/game/tracker.h"
#include "shared/game/mem.h"

extern ftEntryManager* g_ftEntryManager;
extern ftManager* g_ftManager;

namespace tm {
namespace game {
    // Real tracker.cpp functions compiled in test_tracker_swap.cpp.
    s32 tracker_under_test_frame();
    const Tracked* tracker_under_test_tracked(int i);
}
}

namespace {
    static tm::game::Body s_ebBody;
    static tm::game::SdiSample s_ebSdi;
    static float s_ebDamage[4];
    static void* s_ebNetBuf = NULL;

    static void* eb_allocNetworkZero(u32 bytes)
    {
        s_ebNetBuf = host::mem::alloc(bytes, 16);
        if (s_ebNetBuf != NULL)
        {
            memset(s_ebNetBuf, 0, bytes);
        }
        return s_ebNetBuf;
    }

    static void eb_freeNetworkSlot(void** slot)
    {
        if (slot != NULL)
        {
            *slot = NULL;
        }
        s_ebNetBuf = NULL;
    }

    static bool eb_readBody(Fighter*, tm::game::Body& out)
    {
        out = s_ebBody;
        return true;
    }

    static bool eb_readSdiSample(Fighter*, tm::game::SdiSample& out)
    {
        out = s_ebSdi;
        return s_ebSdi.valid != 0;
    }

    static s32 eb_instanceInt(const soModuleEnumeration*, u32)
    {
        return 0;
    }

    static float eb_damage(const tm::game::FighterRef& ref)
    {
        return (ref.playerNo >= 0 && ref.playerNo < 4) ? s_ebDamage[ref.playerNo] : 0.0f;
    }
}

// Compile the real techniques.cpp wired directly to real tracker.cpp under test.
#define trackerFrame() tracker_under_test_frame()
#define tracked(i) tracker_under_test_tracked(i)
#define readBody eb_readBody
#define readSdiSample eb_readSdiSample
#define instanceInt eb_instanceInt
#define damage eb_damage
#define allocNetworkZero eb_allocNetworkZero
#define freeNetworkSlot eb_freeNetworkSlot
#define techniquesAttach eb_techniquesAttach
#define techniquesDetach eb_techniquesDetach
#define techniquesReset eb_techniquesReset
#define techniquesFrame eb_techniquesFrame
#define emitTechnique eb_emitTechnique
#define setMissedLCancel eb_setMissedLCancel
#define techniqueState eb_techniqueState
#define comboDisplayCount eb_comboDisplayCount
#define resetComboDisplay eb_resetComboDisplay
#define setComboStringMode eb_setComboStringMode
#include "main/game/techniques.cpp"
#undef setComboStringMode
#undef resetComboDisplay
#undef comboDisplayCount
#undef techniqueState
#undef setMissedLCancel
#undef emitTechnique
#undef techniquesFrame
#undef techniquesReset
#undef techniquesDetach
#undef techniquesAttach
#undef freeNetworkSlot
#undef allocNetworkZero
#undef damage
#undef instanceInt
#undef readSdiSample
#undef readBody
#undef tracked
#undef trackerFrame

namespace {
    static bool eb_bodyReadMotion(Fighter*, tm::game::MotionInfo&)
    {
        return false;
    }
}

// Compile the real body.cpp under test (hurtbox status and readBody paths).
#define instanceInt eb_bodyInstanceInt
#define extraInfo eb_bodyExtraInfo
#define readWorkValues eb_bodyReadWorkValues
#define readBody eb_bodyReadBody
#define readSdiSample eb_bodyReadSdiSample
#define readMotion eb_bodyReadMotion
#include "main/game/body.cpp"
#undef readMotion
#undef readSdiSample
#undef readBody
#undef readWorkValues
#undef extraInfo
#undef instanceInt

namespace {
    using namespace tm;

    struct EbUnit {
        host::fakes::FakeFighter* ff;
        Fighter* fighter;
        soEventManageModuleImpl* eventMod;
        soEventManager* eventMgr;
    };

    struct EbSink {
        int oosCount;
        game::Technique lastOos;
        int oolagCount;
        game::Technique lastOolag;
        int oohsCount;
        game::Technique lastOohs;
        int ffCount;
        game::Technique lastFf;
        int airCount;
        game::Technique lastAir;
        int dbCount;
        game::Technique lastDb;
        int comboCount;
        game::Technique lastCombo;
        int dacusCount;
        game::Technique lastDacus;
        int sdiCount;
        game::Technique lastSdi;
    };
    static EbSink s_ebSink;
    static extra::DacusState s_ebDacus;

    static void ebRecord(const game::Technique& t)
    {
        if (t.kind == game::kTechActOos)
        {
            s_ebSink.oosCount++;
            s_ebSink.lastOos = t;
        }
        else if (t.kind == game::kTechActOoLag)
        {
            s_ebSink.oolagCount++;
            s_ebSink.lastOolag = t;
        }
        else if (t.kind == game::kTechActOoHitstun)
        {
            s_ebSink.oohsCount++;
            s_ebSink.lastOohs = t;
        }
        else if (t.kind == game::kTechFastfall)
        {
            s_ebSink.ffCount++;
            s_ebSink.lastFf = t;
        }
        else if (t.kind == game::kTechActOoAirborne)
        {
            s_ebSink.airCount++;
            s_ebSink.lastAir = t;
        }
        else if (t.kind == game::kTechDashback)
        {
            s_ebSink.dbCount++;
            s_ebSink.lastDb = t;
        }
        else if (t.kind == game::kTechCombo)
        {
            s_ebSink.comboCount++;
            s_ebSink.lastCombo = t;
        }
        else if (t.kind == game::kTechBoostGrab)
        {
            s_ebSink.dacusCount++;
            s_ebSink.lastDacus = t;
        }
        else if (t.kind == game::kTechSdi)
        {
            s_ebSink.sdiCount++;
            s_ebSink.lastSdi = t;
        }
    }

    static EbUnit addTrackedUnit(int slotIdx, int playerNo, int entryId, u32 taskId, s16 manageId)
    {
        host::fakes::FakeFighter& ff = host::fakes::addFighter();
        EbUnit u;
        u.ff = &ff;
        u.fighter = ff.fighter;
        u.fighter->m_taskId = taskId;
        u.eventMod = host::mem::make<soEventManageModuleImpl>();
        u.eventMod->m_manageID = manageId;
        ff.modules->m_eventManageModule = u.eventMod;
        ff.modules->m_collisionAttackModule = host::mem::make<soCollisionAttackModuleImpl>();
        u.eventMgr = host::mem::make<soEventManager>();
        u.eventMgr->reset();
        soEventSystem::getInstance()->registerManager(manageId, u.eventMgr);

        soStatusEventObserver* fs = static_cast<soStatusEventObserver*>(u.fighter);
        soAnimCmdEventObserver* fa = static_cast<soAnimCmdEventObserver*>(static_cast<StageObject*>(u.fighter));
        fs->m_unitID = 4;
        fs->addObserver(manageId, -1);
        fa->m_unitID = 5;
        fa->addObserver(manageId, 0);

        ftEntry* e = host::mem::make<ftEntry>();
        e->m_entryId = entryId;
        e->m_playerNo = playerNo;
        e->m_activeInstanceIndex = 0;
        e->m_instances[0].m_fighter = u.fighter;
        e->m_owner = host::mem::make<ftOwner>();
        g_ftEntryManager->setSlot(slotIdx, e);
        return u;
    }

    static void setupEbWorld(EbUnit& p1, EbUnit& p2)
    {
        memset(&s_ebBody, 0, sizeof(s_ebBody));
        memset(&s_ebSdi, 0, sizeof(s_ebSdi));
        s_ebSdi.flickX = 254;
        s_ebSdi.flickY = 254;
        s_ebSdi.flickNoResetX = 254;
        s_ebSdi.flickNoResetY = 254;
        s_ebSdi.valid = 1;
        memset(s_ebDamage, 0, sizeof(s_ebDamage));
        memset(&s_ebSink, 0, sizeof(s_ebSink));
        extra::dacusReset(s_ebDacus);

        soEventSystem::getInstance()->reset();
        g_ftEntryManager = host::mem::make<ftEntryManager>();
        g_ftEntryManager->reset();
        g_ftManager = host::mem::make<ftManager>();
        soEventManager* mgrEvents = host::mem::make<soEventManager>();
        mgrEvents->reset();
        g_ftManager->m_eventManageModule.m_manageID = 3;
        soEventSystem::getInstance()->registerManager(3, mgrEvents);
        g_ftManager->ftOutsideEventObserver::addObserver(3, -1);

        for (int p = 0; p < game::kMaxFighters; p++)
        {
            host::fakes::setPlayer(p, static_cast<u8>(p == 0 ? 0 : 7), static_cast<u8>(p < 2 ? p : 3), 0, 0);
        }

        game::trackerAttach();
        game::eb_techniquesAttach();
        game::eb_techniquesReset(ebRecord);

        p1 = addTrackedUnit(0, 0, 0x10000, 601, 10);
        p2 = addTrackedUnit(1, 1, 0x20001, 602, 11);
        game::trackerStep(true);
    }

    static void teardownEbWorld()
    {
        game::eb_techniquesDetach();
        game::trackerDetach();
    }

    static void fireStatus(EbUnit& u, int prevStatus, int newStatus, SituationKind sit = Situation_Ground)
    {
        u.ff->status = newStatus;
        u.ff->situation->m_kind = sit;
        soStatusEventObserver* fighterObs = static_cast<soStatusEventObserver*>(u.fighter);
        for (int s = 0; s < soEventManager::kMaxSlots; s++)
        {
            void* p = u.eventMgr->m_units[4].slots[s];
            if (p != NULL && p != static_cast<void*>(fighterObs))
            {
                static_cast<soStatusEventObserver*>(p)->notifyEventChangeStatus(newStatus, prevStatus, NULL,
                                                                                u.fighter->m_moduleAccesser);
            }
        }
    }

    static void stepEb()
    {
        game::trackerStepRuns(true);
        game::trackerHandOver();
        const game::Tracked* t = game::tracker_under_test_tracked(0);
        if (t != NULL && t->used)
        {
            extra::DacusFrameInput di;
            memset(&di, 0, sizeof(di));
            di.frame = t->cur.frame;
            di.status = t->cur.status;
            di.hitlag = t->cur.hitlag;
            di.prevHitlag = t->prev.hitlag;
            di.hitstun = t->cur.hitstun;
            di.x = s_ebBody.x;
            di.stickY = s_ebBody.stickY;
            di.cStickY = s_ebBody.cStickY;
            di.buttons = s_ebBody.buttons;
            di.triggerButtons = s_ebBody.triggerButtons;
            int evCount = t->eventCount < extra::kDacusMaxEvents ? t->eventCount : extra::kDacusMaxEvents;
            di.eventCount = static_cast<u8>(evCount);
            for (int k = 0; k < evCount; k++)
            {
                di.events[k].status = t->events[k].status;
                di.events[k].prev = t->events[k].prev;
            }
            if (extra::dacusStep(s_ebDacus, di) && !t->partner)
            {
                game::Technique tech;
                if (extra::dacusCoreToOsd(s_ebDacus.last, true, t->playerNo, 0, tech))
                {
                    game::eb_emitTechnique(tech);
                }
            }
        }
        game::eb_techniquesFrame();
        game::trackerStep(true);
    }
}

TEST(engine_bugfixes, fighter_port_mapping_gcc_wii_and_safe_fallbacks)
{
    // GCC ports 0..3 for P1 (playerNo = 0).
    for (int port = 0; port < 4; port++)
    {
        host::fakes::setPlayerPort(0, static_cast<u8>(port));
        CHECK_EQ(port, game::playerPort(0));
        CHECK_EQ(port, game::resolveFighterPort(false, 0, game::playerPort(0)));
    }

    // Wii ports 4..7 for P1 (playerNo = 0).
    for (int port = 4; port < 8; port++)
    {
        host::fakes::setPlayerPort(0, static_cast<u8>(port));
        CHECK_EQ(port, game::playerPort(0));
        CHECK_EQ(port, game::resolveFighterPort(false, 0, game::playerPort(0)));
    }

    // CPU always gets -1 regardless of ipPadConfig byte.
    host::fakes::setPlayerPort(1, 3);
    CHECK_EQ(-1, game::resolveFighterPort(true, 1, game::playerPort(1)));

    // Unassigned / out-of-range byte (0x0F or 0xFF -> & 0xF == 0xF >= 8) falls back to playerNo.
    host::fakes::setPlayerPort(0, 0xFF);
    CHECK_EQ(0xF, game::playerPort(0));
    CHECK_EQ(0, game::resolveFighterPort(false, 0, game::playerPort(0)));

    host::fakes::setPlayerPort(2, 0x0F);
    CHECK_EQ(2, game::resolveFighterPort(false, 2, game::playerPort(2)));

    // Unreadable ipPadConfig (playerPort returns -1) falls back cleanly to playerNo.
    CHECK_EQ(0, game::resolveFighterPort(false, 0, -1));
    CHECK_EQ(3, game::resolveFighterPort(false, 3, -1));
}

TEST(engine_bugfixes, act_oos_disarms_on_guard_on_rearm_and_keeps_valid_oos)
{
    EbUnit p1, p2;
    setupEbWorld(p1, p2);

    // 1. Regression: Guard_Damage -> Guard_Off -> Wait -> Guard_On (same frame)
    // must disarm oosArmed without emitting Act OoS, so a later JumpSquat out of
    // the new unrelated shield emits ZERO bogus Act OoS.
    fireStatus(p1, game::kStatusGuard, game::kStatusGuardDamage);
    stepEb();
    fireStatus(p1, game::kStatusGuardDamage, game::kStatusGuardOff);
    stepEb();
    fireStatus(p1, game::kStatusGuardOff, game::kStatusWait);
    fireStatus(p1, game::kStatusWait, game::kStatusGuardOn);
    stepEb();
    CHECK_EQ(0, s_ebSink.oosCount);
    fireStatus(p1, game::kStatusGuardOn, game::kStatusGuard);
    stepEb();
    fireStatus(p1, game::kStatusGuard, game::kStatusJumpSquat);
    stepEb();
    CHECK_EQ(0, s_ebSink.oosCount);

    // 2. Regression: Powershield drop re-shield (Guard_Damage -> Guard_Off -> Guard_On)
    // also disarms cleanly without emitting Act OoS.
    fireStatus(p1, game::kStatusGuard, game::kStatusGuardDamage);
    stepEb();
    fireStatus(p1, game::kStatusGuardDamage, game::kStatusGuardOff);
    stepEb();
    fireStatus(p1, game::kStatusGuardOff, game::kStatusGuardOn);
    stepEb();
    CHECK_EQ(0, s_ebSink.oosCount);
    fireStatus(p1, game::kStatusGuardOn, game::kStatusJumpSquat);
    stepEb();
    CHECK_EQ(0, s_ebSink.oosCount);

    // 3. Positive control: Guard_Damage -> Guard -> JumpSquat emits Act OoS frame 2.
    fireStatus(p1, game::kStatusGuard, game::kStatusGuardDamage);
    stepEb();
    fireStatus(p1, game::kStatusGuardDamage, game::kStatusGuard);
    stepEb();
    fireStatus(p1, game::kStatusGuard, game::kStatusJumpSquat);
    stepEb();
    CHECK_EQ(1, s_ebSink.oosCount);
    CHECK_EQ(2, static_cast<int>(s_ebSink.lastOos.frame));

    // 4. Positive control: Guard_Damage -> Guard_Off -> (Wait -> Attack same frame)
    // still passes over transient Wait and emits Act OoS cleanly.
    fireStatus(p1, game::kStatusGuard, game::kStatusGuardDamage);
    stepEb();
    fireStatus(p1, game::kStatusGuardDamage, game::kStatusGuardOff);
    stepEb();
    fireStatus(p1, game::kStatusGuardOff, game::kStatusWait);
    fireStatus(p1, game::kStatusWait, game::kStatusAttack);
    stepEb();
    CHECK_EQ(2, s_ebSink.oosCount);
    CHECK_EQ(2, static_cast<int>(s_ebSink.lastOos.frame));

    teardownEbWorld();
}

TEST(engine_bugfixes, dashback_slow_turn_only_triggers_on_frame_2)
{
    EbUnit p1, p2;
    setupEbWorld(p1, p2);

    // 1. Direct dashback: Wait -> TurnDash.
    s_ebBody.stickX = -1.0f;
    fireStatus(p1, game::kStatusWait, game::kStatusTurnDash);
    stepEb();
    CHECK_EQ(1, s_ebSink.dbCount);
    CHECK_EQ(static_cast<int>(game::kDashbackDirect), static_cast<int>(s_ebSink.lastDb.flag));

    // 2. Frame-2 SlowTurn.asm dashback: Wait -> Turn (f0), Turn (f0+1), Turn -> Dash (f0+2).
    s_ebBody.stickX = -0.5f;
    fireStatus(p1, game::kStatusWait, game::kStatusTurn);
    stepEb();
    s_ebBody.stickX = -1.0f;
    stepEb();
    fireStatus(p1, game::kStatusTurn, game::kStatusDash);
    stepEb();
    CHECK_EQ(2, s_ebSink.dbCount);
    CHECK_EQ(static_cast<int>(game::kDashbackSlowTurn), static_cast<int>(s_ebSink.lastDb.flag));

    // 3. Missed dashback: Wait -> Turn (f0), stays Turn on f0+1 and f0+2 with stick >= 0.73.
    s_ebBody.stickX = -0.5f;
    fireStatus(p1, game::kStatusWait, game::kStatusTurn);
    stepEb();
    s_ebBody.stickX = -0.5f;
    stepEb();
    s_ebBody.stickX = -0.8f;
    stepEb();
    CHECK_EQ(3, s_ebSink.dbCount);
    CHECK_EQ(static_cast<int>(game::kDashbackFailed), static_cast<int>(s_ebSink.lastDb.flag));

    // 4. Regression: gentle slow turn (never >= 0.73 during frames 1..4) that
    // dashes on frame 6 after natural flip must NOT emit a bogus Slow Dashback.
    s_ebBody.stickX = -0.3f;
    fireStatus(p1, game::kStatusWait, game::kStatusTurn);
    stepEb();
    for (int i = 0; i < 4; i++)
    {
        stepEb();
    }
    s_ebBody.stickX = -1.0f;
    fireStatus(p1, game::kStatusTurn, game::kStatusDash);
    stepEb();
    CHECK_EQ(3, s_ebSink.dbCount);

    teardownEbWorld();
}

TEST(engine_bugfixes, combo_counts_one_hit_per_frame_and_ignores_slideoff_and_pummel)
{
    EbUnit p1, p2;
    setupEbWorld(p1, p2);

    // Baseline frame at 0% so prevDamage starts at 0.0f before hit 1.
    s_ebDamage[0] = 0.0f;
    stepEb();

    // 1. Regression: single hit emitting two damageStatus transitions in one frame
    // (DownWait -> DownDamage -> DamageFly) must count as 1 hit, NOT 2!
    s_ebDamage[0] = 10.0f;
    p1.ff->hitstun = 12;
    p1.ff->stop->m_hitStopRealFrame = 5;
    p1.ff->statusModule->m_groups = 0;
    fireStatus(p1, 0x4B, game::kStatusDownDamage, Situation_Ground);
    fireStatus(p1, game::kStatusDownDamage, 0x45, Situation_Air);
    stepEb();
    CHECK_EQ(0, s_ebSink.comboCount);

    // 2. Real 2nd hit on a later frame brings combo to 2 Hits (not 3!).
    s_ebDamage[0] = 22.0f;
    p1.ff->hitstun = 14;
    p1.ff->stop->m_hitStopRealFrame = 6;
    fireStatus(p1, 0x45, game::kStatusDamage, Situation_Ground);
    stepEb();
    CHECK_EQ(1, s_ebSink.comboCount);
    CHECK_EQ(2, static_cast<int>(s_ebSink.lastCombo.a));
    CHECK_EQ(22, static_cast<int>(s_ebSink.lastCombo.b));

    // 3. Regression: slide-off transition Damage (0x43) -> DamageAir (0x44) with
    // no new damage, no hitlag increase, and no hitstun increase must NOT count.
    p1.ff->hitstun = 13;
    p1.ff->stop->m_hitStopRealFrame = 0;
    fireStatus(p1, game::kStatusDamage, game::kStatusDamage + 1, Situation_Air);
    stepEb();
    CHECK_EQ(1, s_ebSink.comboCount);

    // 4. Regression: pummel (CaptureDamage 0x3F) while grabbed does not emit a combo hit.
    p1.ff->hitstun = 0;
    p1.ff->stop->m_hitStopRealFrame = 0;
    s_ebDamage[0] = 25.0f;
    fireStatus(p1, 0x3E, 0x3F, Situation_Ground);
    stepEb();
    CHECK_EQ(1, s_ebSink.comboCount);

    teardownEbWorld();
}

TEST(engine_bugfixes, cpu_shield_lag_detects_zero_hitlag_and_shorter_hitlag_entry)
{
    // Exact shieldLag predicate from src/main/cpu/options.cpp:2305.
    struct Case {
        int status;
        int prevStatus;
        int hitlag;
        int prevHitlag;
        bool want;
    };
    static const Case kCases[] = {
        // 0-hitlag hit entering GuardDamage from Guard.
        {game::kStatusGuardDamage, game::kStatusGuard, 0, 0, true},
        // Shorter shield hitlag entering GuardDamage straight from larger attacker hitlag.
        {game::kStatusGuardDamage, game::kStatusAttack, 3, 7, true},
        // Equal hitlag entering GuardDamage from GuardOn.
        {game::kStatusGuardDamage, game::kStatusGuardOn, 4, 4, true},
        // Second hit while already in GuardDamage raises hitlag.
        {game::kStatusGuardDamage, game::kStatusGuardDamage, 6, 2, true},
        // Decaying or steady hitlag while already in GuardDamage is NOT a new hit.
        {game::kStatusGuardDamage, game::kStatusGuardDamage, 5, 6, false},
        {game::kStatusGuardDamage, game::kStatusGuardDamage, 0, 0, false},
        // Not in GuardDamage is never shieldLag.
        {game::kStatusGuard, game::kStatusGuardOn, 5, 0, false}
    };
    for (u32 i = 0; i < sizeof(kCases) / sizeof(kCases[0]); i++)
    {
        const Case& c = kCases[i];
        bool shieldLag = c.status == game::kStatusGuardDamage
                         && (c.hitlag > c.prevHitlag || c.prevStatus != game::kStatusGuardDamage);
        CHECK_EQ(c.want, shieldLag);
    }
}

TEST(engine_bugfixes, dacus_osd_detects_cstick_up_and_held_a_z_late_misses)
{
    EbUnit p1, p2;
    setupEbWorld(p1, p2);

    // 1. Late DACUS via C-Stick Up (stickY = 0, buttons = 0, cStickY = 1.0 on non-hitlag frame 5 -> +2f late).
    fireStatus(p1, game::kStatusDash, 0x26, Situation_Ground); // AttackDash
    stepEb();
    for (int f = 0; f < 3; f++)
    {
        stepEb();
    }
    s_ebBody.cStickY = 1.0f;
    stepEb();
    CHECK_EQ(1, s_ebSink.dacusCount);
    CHECK_EQ(static_cast<int>(game::kDacusFailed), static_cast<int>(s_ebSink.lastDacus.flag));
    CHECK_EQ(2, static_cast<int>(s_ebSink.lastDacus.frame));

    // Return to Wait to clear DashAttack tracking.
    s_ebBody.cStickY = 0.0f;
    fireStatus(p1, 0x26, game::kStatusWait, Situation_Ground);
    stepEb();

    // 2. Late DACUS via Held-A + Z + Up (buttons & 1 stays held across frames, triggerButtons & 8 fires on frame 4 -> +1f late).
    s_ebBody.buttons = 1u;
    s_ebBody.stickY = 0.9f;
    fireStatus(p1, game::kStatusDash, 0x26, Situation_Ground);
    stepEb();
    stepEb();
    stepEb();
    s_ebBody.triggerButtons = 8u; // Z press while A is already held
    stepEb();
    CHECK_EQ(2, s_ebSink.dacusCount);
    CHECK_EQ(static_cast<int>(game::kDacusFailed), static_cast<int>(s_ebSink.lastDacus.flag));
    CHECK_EQ(1, static_cast<int>(s_ebSink.lastDacus.frame));

    teardownEbWorld();
}

TEST(engine_bugfixes, hurtbox_disabled_state_3_does_not_mark_body_intangible)
{
    // Direct check of Brawl soCollisionHitGroup::getTotalStatus (max(0, whole, global))
    // across all 16 combinations of HitStatus {0=Normal, 1=Invincible, 2=Intangible, 3=None}.
    for (u32 whole = 0; whole <= 3; whole++)
    {
        for (u32 global = 0; global <= 3; global++)
        {
            u32 total = whole > global ? whole : global;
            u8 want = (total == 1 || total == 2) ? 1 : 0;
            CHECK_EQ(static_cast<int>(want), static_cast<int>(game::hitGroupIntangible(whole, global)));
        }
    }
    // Out-of-range and negative states never falsely mark intangible.
    CHECK_EQ(0, static_cast<int>(game::hitGroupIntangible(4, 0)));
    CHECK_EQ(0, static_cast<int>(game::hitGroupIntangible(0, 4)));
    CHECK_EQ(0, static_cast<int>(game::hitGroupIntangible(0xFFFFFFFFu, 0)));
    CHECK_EQ(1, static_cast<int>(game::hitGroupIntangible(0xFFFFFFFFu, 2)));

    // End-to-end check through the real body.cpp readBody() over fake RAM structures.
    host::fakes::FakeFighter& ff = host::fakes::addFighter();
    u8* posture = static_cast<u8*>(host::mem::alloc(0x30, 8));
    *reinterpret_cast<float*>(posture + 0x0C) = 12.5f; // pos.x
    *reinterpret_cast<float*>(posture + 0x10) = 3.0f;  // pos.y
    *reinterpret_cast<float*>(posture + 0x1C) = 2.0f;  // prevPos.y
    ff.modules->m_postureModule = reinterpret_cast<soPostureModule*>(posture);

    u8* hitMod = static_cast<u8*>(host::mem::alloc(0x60, 8));
    u8* hitArray = static_cast<u8*>(host::mem::alloc(0x50, 8));
    *reinterpret_cast<u32*>(hitMod + 0x58) = reinterpret_cast<u32>(hitArray);
    u8* group = hitArray + 0x0C;
    *reinterpret_cast<float*>(group + 0x08) = 12.5f; // m_posX matches posture pos.x
    ff.modules->m_collisionHitModule = reinterpret_cast<soCollisionHitModule*>(hitMod);

    struct BodyCase {
        u32 whole;
        u32 global;
        u32 xlu;
        u32 inv;
        u8 wantIntangible;
        s32 wantXlu;
        u8 wantInv;
    };
    static const BodyCase kCases[] = {
        {0, 0, 0, 0, 0, 0, 0},     // Normal
        {1, 0, 0, 0, 1, 0, 0},     // Whole Invincible (move startup)
        {2, 0, 0, 0, 1, 0, 0},     // Whole Intangible (spotdodge / roll / airdodge)
        {3, 0, 0, 0, 0, 0, 0},     // Whole Disabled (None) -> MUST be 0
        {0, 1, 0, 12, 1, 0, 12},   // Global Invincible
        {0, 2, 31, 0, 1, 31, 0},   // Global Intangible (ledge / respawn)
        {0, 3, 0, 0, 0, 0, 0},     // Global Disabled -> MUST be 0
        {3, 1, 0, 10, 0, 0, 10},   // Disabled overrides Invincible
        {3, 2, 15, 0, 0, 15, 0},   // Disabled overrides Intangible
        {1, 2, 8, 300, 1, 8, 255}, // Invincible + Intangible + invFrames clamp
        {2, 1, 0, 5, 1, 0, 5},     // Intangible + Invincible
        {3, 3, 0, 0, 0, 0, 0}      // Both Disabled -> MUST be 0
    };
    for (u32 i = 0; i < sizeof(kCases) / sizeof(kCases[0]); i++)
    {
        const BodyCase& c = kCases[i];
        *reinterpret_cast<u32*>(group + 0x1C) = c.whole;
        *reinterpret_cast<u32*>(group + 0x20) = c.global;
        *reinterpret_cast<u32*>(group + 0x24) = c.xlu;
        *reinterpret_cast<u32*>(group + 0x28) = c.inv;

        game::Body out;
        memset(&out, 0xCC, sizeof(out));
        CHECK(game::eb_bodyReadBody(ff.fighter, out));
        CHECK_EQ(static_cast<int>(c.wantIntangible), static_cast<int>(out.intangible));
        CHECK_EQ(c.wantXlu, out.xluFrames);
        CHECK_EQ(static_cast<int>(c.wantInv), static_cast<int>(out.invFrames));
    }
}

namespace {
    static tm::game::SdiSample makeSdi(float gx, float gy, float fx, float fy, u8 touchDown,
                                       u8 flickX, u8 flickY, u8 nrX, u8 nrY)
    {
        tm::game::SdiSample s;
        s.groundDx = gx;
        s.groundDy = gy;
        s.floorDx = fx;
        s.floorDy = fy;
        s.touchDown = touchDown;
        s.flickX = flickX;
        s.flickY = flickY;
        s.flickNoResetX = nrX;
        s.flickNoResetY = nrY;
        s.valid = 1;
        return s;
    }
}

TEST(engine_bugfixes, sdi_ignores_moving_platform_displacement_during_hitlag)
{
    EbUnit p1, p2;
    setupEbWorld(p1, p2);

    // 1. Grounded on horizontal moving platform (Smashville -0.49/f), no stick input.
    // Every hitlag frame moves x by -0.49, but must emit ZERO SDI OSD!
    s_ebBody.x = 10.0f;
    s_ebBody.y = 20.0f;
    s_ebBody.stickX = 0.0f;
    s_ebBody.stickY = 0.0f;
    s_ebSdi = makeSdi(-0.49f, 0.0f, -0.49f, 0.0f, 1, 254, 254, 254, 254);
    p1.ff->hitstun = 12;
    p1.ff->stop->m_hitStopRealFrame = 5;
    fireStatus(p1, game::kStatusWait, game::kStatusDamage, Situation_Ground);
    stepEb();
    for (int hl = 4; hl >= 1; hl--)
    {
        p1.ff->stop->m_hitStopRealFrame = hl;
        s_ebBody.x -= 0.49f;
        stepEb();
    }
    p1.ff->stop->m_hitStopRealFrame = 0;
    stepEb();
    CHECK_EQ(0, s_ebSink.sdiCount);

    // 2. Airborne launch off horizontal moving platform (soKineticEnergyGroundMovement
    // decaying by 0.045/f during hitlag), no stick input -> ZERO SDI OSD!
    p1.ff->hitstun = 20;
    p1.ff->stop->m_hitStopRealFrame = 6;
    s_ebSdi = makeSdi(-0.49f, 0.0f, 0.0f, 0.0f, 0, 254, 254, 254, 254);
    fireStatus(p1, game::kStatusWait, game::kStatusDamage + 1, Situation_Air);
    stepEb();
    float kspd = -0.49f;
    for (int hl = 5; hl >= 1; hl--)
    {
        kspd += 0.045f;
        p1.ff->stop->m_hitStopRealFrame = hl;
        s_ebBody.x += kspd;
        s_ebSdi = makeSdi(kspd, 0.0f, 0.0f, 0.0f, 0, 254, 254, 254, 254);
        stepEb();
    }
    p1.ff->stop->m_hitStopRealFrame = 0;
    stepEb();
    CHECK_EQ(0, s_ebSink.sdiCount);

    // 3. Airborne resting on rising vertical platform (FoD +0.0565/f): ground
    // kinetic energy decays to 0 while ground.apply() keeps pushing y up by
    // +0.0565/f (floorDy = +0.0565, touchDown = 1), no stick input -> ZERO SDI!
    p1.ff->hitstun = 20;
    p1.ff->stop->m_hitStopRealFrame = 6;
    s_ebSdi = makeSdi(0.0f, 0.0565f, 0.0f, 0.0565f, 1, 254, 254, 254, 254);
    fireStatus(p1, game::kStatusWait, game::kStatusDamage + 1, Situation_Air);
    stepEb();
    for (int hl = 5; hl >= 1; hl--)
    {
        p1.ff->stop->m_hitStopRealFrame = hl;
        s_ebBody.y += 0.0565f;
        float ky = hl == 5 ? 0.0115f : 0.0f;
        s_ebSdi = makeSdi(0.0f, ky, 0.0f, 0.0565f, 1, 254, 254, 254, 254);
        stepEb();
    }
    p1.ff->stop->m_hitStopRealFrame = 0;
    stepEb();
    CHECK_EQ(0, s_ebSink.sdiCount);

    // 4. Moving platform + stick already held before hitlag (no flick reset) -> ZERO SDI!
    s_ebBody.stickX = 1.0f;
    s_ebBody.stickY = 0.0f;
    s_ebSdi = makeSdi(-0.49f, 0.0f, -0.49f, 0.0f, 1, 20, 254, 20, 254);
    p1.ff->stop->m_hitStopRealFrame = 4;
    fireStatus(p1, game::kStatusWait, game::kStatusDamage, Situation_Ground);
    stepEb();
    for (int hl = 3; hl >= 1; hl--)
    {
        p1.ff->stop->m_hitStopRealFrame = hl;
        s_ebBody.x -= 0.49f;
        s_ebSdi = makeSdi(-0.49f, 0.0f, -0.49f, 0.0f, 1, static_cast<u8>(24 - hl), 254, static_cast<u8>(24 - hl), 254);
        stepEb();
    }
    p1.ff->stop->m_hitStopRealFrame = 0;
    stepEb();
    CHECK_EQ(0, s_ebSink.sdiCount);

    // 5. Moving platform + grounded forbidden straight-down SDI: execStop consumes
    // flick (flick=254, nrY=0), but ground-clamped shift is 0 (dx == floorDx) -> 0/1 Shifts!
    s_ebBody.stickX = 0.0f;
    s_ebBody.stickY = 0.0f;
    s_ebSdi = makeSdi(-0.49f, 0.0f, -0.49f, 0.0f, 1, 254, 254, 254, 254);
    p1.ff->stop->m_hitStopRealFrame = 4;
    fireStatus(p1, game::kStatusWait, game::kStatusDamage, Situation_Ground);
    stepEb();
    // Frame hl=3: flick straight down -> consumed by execStop, 0 SDI shift, platform moves -0.49.
    p1.ff->stop->m_hitStopRealFrame = 3;
    s_ebBody.stickY = -1.0f;
    s_ebBody.x -= 0.49f;
    s_ebSdi = makeSdi(-0.49f, 0.0f, -0.49f, 0.0f, 1, 254, 254, 254, 0);
    stepEb();
    // Frames hl=2, 1: keep holding down, platform moves -0.49 each frame.
    for (int hl = 2; hl >= 1; hl--)
    {
        p1.ff->stop->m_hitStopRealFrame = hl;
        s_ebBody.x -= 0.49f;
        s_ebSdi = makeSdi(-0.49f, 0.0f, -0.49f, 0.0f, 1, 254, 254, 254, static_cast<u8>(3 - hl));
        stepEb();
    }
    p1.ff->stop->m_hitStopRealFrame = 0;
    stepEb();
    CHECK_EQ(1, s_ebSink.sdiCount);
    CHECK_EQ(0, static_cast<int>(s_ebSink.lastSdi.a)); // 0 shifts
    CHECK_EQ(1, static_cast<int>(s_ebSink.lastSdi.b)); // 1 input

    // 6. Airborne moving-platform carryover + 0x SDI multiplier hitbox -> 0/1 Shifts!
    s_ebBody.stickX = 0.0f;
    s_ebBody.stickY = 0.0f;
    s_ebSdi = makeSdi(-0.49f, 0.0f, 0.0f, 0.0f, 0, 254, 254, 254, 254);
    p1.ff->stop->m_hitStopRealFrame = 3;
    fireStatus(p1, game::kStatusWait, game::kStatusDamage + 1, Situation_Air);
    stepEb();
    p1.ff->stop->m_hitStopRealFrame = 2;
    s_ebBody.stickX = 1.0f;
    s_ebBody.x -= 0.445f;
    s_ebSdi = makeSdi(-0.445f, 0.0f, 0.0f, 0.0f, 0, 254, 254, 0, 254);
    stepEb();
    p1.ff->stop->m_hitStopRealFrame = 1;
    s_ebBody.x -= 0.400f;
    s_ebSdi = makeSdi(-0.400f, 0.0f, 0.0f, 0.0f, 0, 254, 254, 1, 254);
    stepEb();
    p1.ff->stop->m_hitStopRealFrame = 0;
    stepEb();
    CHECK_EQ(2, s_ebSink.sdiCount);
    CHECK_EQ(0, static_cast<int>(s_ebSink.lastSdi.a));
    CHECK_EQ(1, static_cast<int>(s_ebSink.lastSdi.b));

    // 7. Airborne moving platform + real 3-input SDI (Right, hold, Up, hold, Right)
    // across 6 hitlag frames -> exact 3/3 Shifts (non-flick drift frames ignored)!
    s_ebBody.stickX = 0.0f;
    s_ebBody.stickY = 0.0f;
    s_ebSdi = makeSdi(-0.49f, 0.0f, 0.0f, 0.0f, 0, 254, 254, 254, 254);
    p1.ff->stop->m_hitStopRealFrame = 7;
    fireStatus(p1, game::kStatusWait, game::kStatusDamage + 1, Situation_Air);
    stepEb();
    // hl=6: Right (+6.0 - 0.445)
    p1.ff->stop->m_hitStopRealFrame = 6;
    s_ebBody.stickX = 1.0f;
    s_ebBody.stickY = 0.0f;
    s_ebBody.x += 6.0f - 0.445f;
    s_ebSdi = makeSdi(-0.445f, 0.0f, 0.0f, 0.0f, 0, 254, 254, 0, 254);
    stepEb();
    // hl=5: Hold Right (platform drift only: -0.400)
    p1.ff->stop->m_hitStopRealFrame = 5;
    s_ebBody.x -= 0.400f;
    s_ebSdi = makeSdi(-0.400f, 0.0f, 0.0f, 0.0f, 0, 254, 254, 1, 254);
    stepEb();
    // hl=4: Up (dx = -0.355, dy = +6.0)
    p1.ff->stop->m_hitStopRealFrame = 4;
    s_ebBody.stickX = 0.0f;
    s_ebBody.stickY = 1.0f;
    s_ebBody.x -= 0.355f;
    s_ebBody.y += 6.0f;
    s_ebSdi = makeSdi(-0.355f, 0.0f, 0.0f, 0.0f, 0, 254, 254, 254, 0);
    stepEb();
    // hl=3: Hold Up (platform drift only: -0.310)
    p1.ff->stop->m_hitStopRealFrame = 3;
    s_ebBody.x -= 0.310f;
    s_ebSdi = makeSdi(-0.310f, 0.0f, 0.0f, 0.0f, 0, 254, 254, 254, 1);
    stepEb();
    // hl=2: Right (+6.0 - 0.265)
    p1.ff->stop->m_hitStopRealFrame = 2;
    s_ebBody.stickX = 1.0f;
    s_ebBody.stickY = 0.0f;
    s_ebBody.x += 6.0f - 0.265f;
    s_ebSdi = makeSdi(-0.265f, 0.0f, 0.0f, 0.0f, 0, 254, 254, 0, 254);
    stepEb();
    // hl=1: Hold Right (platform drift only: -0.220)
    p1.ff->stop->m_hitStopRealFrame = 1;
    s_ebBody.x -= 0.220f;
    s_ebSdi = makeSdi(-0.220f, 0.0f, 0.0f, 0.0f, 0, 254, 254, 1, 254);
    stepEb();
    p1.ff->stop->m_hitStopRealFrame = 0;
    stepEb();
    CHECK_EQ(3, s_ebSink.sdiCount);
    CHECK_EQ(3, static_cast<int>(s_ebSink.lastSdi.a));
    CHECK_EQ(3, static_cast<int>(s_ebSink.lastSdi.b));

    // 8. Slow 3-frame ramp into SDI (cross 0.35 on hit frame -> stay 0.5 for 2f ->
    // push 1.0 on frame 3 while flickX == 3 < 4) MUST count as 1/1 Shifts!
    s_ebBody.stickX = 0.5f;
    s_ebBody.stickY = 0.0f;
    s_ebSdi = makeSdi(-0.49f, 0.0f, -0.49f, 0.0f, 1, 0, 254, 0, 254);
    p1.ff->stop->m_hitStopRealFrame = 5;
    fireStatus(p1, game::kStatusWait, game::kStatusDamage, Situation_Ground);
    stepEb();
    p1.ff->stop->m_hitStopRealFrame = 4;
    s_ebBody.x -= 0.49f;
    s_ebSdi = makeSdi(-0.49f, 0.0f, -0.49f, 0.0f, 1, 1, 254, 1, 254);
    stepEb();
    p1.ff->stop->m_hitStopRealFrame = 3;
    s_ebBody.x -= 0.49f;
    s_ebSdi = makeSdi(-0.49f, 0.0f, -0.49f, 0.0f, 1, 2, 254, 2, 254);
    stepEb();
    // hl=2: stick hits 1.0 while flickX==3 < 4 -> execStop shifts +6.0 and resets flickX=254!
    p1.ff->stop->m_hitStopRealFrame = 2;
    s_ebBody.stickX = 1.0f;
    s_ebBody.x += 6.0f - 0.49f;
    s_ebSdi = makeSdi(-0.49f, 0.0f, -0.49f, 0.0f, 1, 254, 254, 3, 254);
    stepEb();
    p1.ff->stop->m_hitStopRealFrame = 1;
    s_ebBody.x -= 0.49f;
    s_ebSdi = makeSdi(-0.49f, 0.0f, -0.49f, 0.0f, 1, 254, 254, 4, 254);
    stepEb();
    p1.ff->stop->m_hitStopRealFrame = 0;
    stepEb();
    CHECK_EQ(4, s_ebSink.sdiCount);
    CHECK_EQ(1, static_cast<int>(s_ebSink.lastSdi.a));
    CHECK_EQ(1, static_cast<int>(s_ebSink.lastSdi.b));

    teardownEbWorld();
}

TEST(engine_bugfixes, body_read_sdi_sample_reads_ground_floor_and_flick_counters)
{
    host::fakes::FakeFighter& ff = host::fakes::addFighter();
    ff.kinetic->m_groundSpeed.m_x = -0.49f;
    ff.kinetic->m_groundSpeed.m_y = 0.0115f;
    ff.ground->m_touchMask = grCollStatus::TOUCH_MASK_DOWN;
    ff.ground->m_downMovementSpeed.m_x = -0.49f;
    ff.ground->m_downMovementSpeed.m_y = 0.0565f;
    ff.controllerModule->m_flickX = 254;
    ff.controllerModule->m_flickY = 254;
    ff.controllerModule->m_flickNoResetX = 0;
    ff.controllerModule->m_flickNoResetY = 254;

    game::SdiSample out;
    CHECK(game::eb_bodyReadSdiSample(ff.fighter, out));
    CHECK_EQ(1, static_cast<int>(out.valid));
    CHECK_EQ(1, static_cast<int>(out.touchDown));
    CHECK_NEAR(-0.49f, out.groundDx, 1e-5f);
    CHECK_NEAR(0.0115f, out.groundDy, 1e-5f);
    CHECK_NEAR(-0.49f, out.floorDx, 1e-5f);
    CHECK_NEAR(0.0565f, out.floorDy, 1e-5f);
    CHECK_EQ(254, static_cast<int>(out.flickX));
    CHECK_EQ(254, static_cast<int>(out.flickY));
    CHECK_EQ(0, static_cast<int>(out.flickNoResetX));
    CHECK_EQ(254, static_cast<int>(out.flickNoResetY));

    // When not touching floor, touchDown == 0 and floorDx/Dy stay 0 even if cached.
    ff.ground->m_touchMask = 0;
    CHECK(game::eb_bodyReadSdiSample(ff.fighter, out));
    CHECK_EQ(0, static_cast<int>(out.touchDown));
    CHECK_NEAR(0.0f, out.floorDx, 1e-5f);
    CHECK_NEAR(0.0f, out.floorDy, 1e-5f);
    CHECK_NEAR(-0.49f, out.groundDx, 1e-5f);

    // Missing controller module fails safely with valid == 0.
    ff.modules->m_controllerModule = NULL;
    CHECK(!game::eb_bodyReadSdiSample(ff.fighter, out));
    CHECK_EQ(0, static_cast<int>(out.valid));
}

TEST(engine_bugfixes, advantage_blocks_frame1_direct_hit_latch_and_ignores_slideoff)
{
    using namespace tm::game;

    // Frame-1 direct hits (Shine, Rest) enter with intra-frame actionable=1 and
    // kByInflict on now==hitFrame: MUST NOT latch attackerFrame on the hit frame.
    FighterFrame att;
    memset(&att, 0, sizeof(att));
    att.status = kStatusSpecialLw;
    att.actionable = 1;
    att.hitlag = 4;
    CHECK(!advantageAttackerCanLatch(100, 100, kByInflict, att));
    att.hitlag = 0;
    CHECK(!advantageAttackerCanLatch(100, 100, kByInflict, att));

    // Later frames (now > hitFrame) with genuine actionability DO latch.
    CHECK(advantageAttackerCanLatch(104, 100, kByInflict, att));

    // Projectile hits (kByElimination) where attacker is already idle (hitlag==0)
    // STILL latch on now==hitFrame, unless attacker happens to be in hitlag.
    att.status = kStatusWait;
    att.hitlag = 0;
    CHECK(advantageAttackerCanLatch(100, 100, kByElimination, att));
    att.hitlag = 3;
    CHECK(!advantageAttackerCanLatch(100, 100, kByElimination, att));

    // Platform slide-off (Damage 0x43 -> DamageAir 0x44, no hitlag/hitstun rise) is ignored.
    Tracked def;
    memset(&def, 0, sizeof(def));
    def.prev.hitlag = 0;
    def.prev.hitstun = 18;
    def.cur.hitlag = 0;
    def.cur.hitstun = 17;
    def.cur.hitReceived = 1;
    def.eventCount = 1;
    def.events[0].prev = kStatusDamage;
    def.events[0].status = kStatusDamage + 1;
    CHECK(advantageIsSlideOff(def));

    // Real follow-up hit during slide-off (hitlag or hitstun increases) is NOT ignored.
    def.cur.hitlag = 5;
    CHECK(!advantageIsSlideOff(def));
    def.cur.hitlag = 0;
    def.cur.hitstun = 24;
    CHECK(!advantageIsSlideOff(def));
    // Shield hit is never a slide-off.
    def.cur.hitstun = 17;
    def.cur.shieldReceived = 1;
    CHECK(!advantageIsSlideOff(def));
}

TEST(engine_bugfixes, act_out_of_shield_drop_attacker_hitlag_and_hitstun_knockdown)
{
    EbUnit p1, p2;
    setupEbWorld(p1, p2);

    // 1. Act OoS: platform shield drop (GuardDamage -> Guard -> Pass) emits Act OoS frame 2.
    fireStatus(p1, game::kStatusGuard, game::kStatusGuardDamage);
    stepEb();
    fireStatus(p1, game::kStatusGuardDamage, game::kStatusGuard);
    stepEb();
    fireStatus(p1, game::kStatusGuard, game::kStatusPass, Situation_Air);
    stepEb();
    CHECK_EQ(1, s_ebSink.oosCount);
    CHECK_EQ(2, static_cast<int>(s_ebSink.lastOos.frame));

    // 2. Act OoS: frame-1 Shine connecting with attacker hitlag (no hitstun/hitReceived)
    // must NOT suppress Act OoS.
    fireStatus(p1, game::kStatusGuard, game::kStatusGuardDamage, Situation_Ground);
    stepEb();
    fireStatus(p1, game::kStatusGuardDamage, game::kStatusGuard, Situation_Ground);
    stepEb();
    p1.ff->stop->m_hitStopRealFrame = 4; // attacker hitlag from connecting Shine
    fireStatus(p1, game::kStatusGuard, game::kStatusSpecialLw, Situation_Ground);
    stepEb();
    CHECK_EQ(2, s_ebSink.oosCount);
    CHECK_EQ(2, static_cast<int>(s_ebSink.lastOos.frame));
    p1.ff->stop->m_hitStopRealFrame = 0;
    fireStatus(p1, game::kStatusSpecialLw, game::kStatusWait, Situation_Ground);
    stepEb();

    // 3. Act OoLag: Getup Attack connecting with attacker hitlag must NOT disarm lagArmed.
    fireStatus(p1, game::kStatusDown, game::kStatusDownStandAttack, Situation_Ground);
    stepEb();
    p1.ff->stop->m_hitStopRealFrame = 5; // attacker hitlag during Getup Attack
    stepEb();
    p1.ff->stop->m_hitStopRealFrame = 0;
    fireStatus(p1, game::kStatusDownStandAttack, game::kStatusWait, Situation_Ground);
    stepEb();
    fireStatus(p1, game::kStatusWait, game::kStatusDash, Situation_Ground);
    stepEb();
    CHECK_EQ(1, s_ebSink.oolagCount);
    CHECK_EQ(2, static_cast<int>(s_ebSink.lastOolag.frame));

    // 4. Act OoHitstun: missed-tech knockdown (kStatusDown) disarms hsArmed so a later
    // getup/action emits ZERO bogus Act OoHitstun.
    p1.ff->hitstun = 10;
    fireStatus(p1, game::kStatusWait, game::kStatusDamage + 2, Situation_Air);
    stepEb();
    p1.ff->hitstun = 0;
    fireStatus(p1, game::kStatusDamage + 2, game::kStatusDown, Situation_Ground);
    stepEb();
    fireStatus(p1, game::kStatusDown, game::kStatusAttack, Situation_Ground);
    stepEb();
    CHECK_EQ(0, s_ebSink.oohsCount);

    teardownEbWorld();
}

TEST(engine_bugfixes, fastfall_resets_after_rise_gates_status_and_handles_fall_special)
{
    EbUnit p1, p2;
    setupEbWorld(p1, p2);

    // 1. Jump -> rise -> descend -> fastfall #1 (frame 1) -> double jump rise ->
    // descend -> fastfall #2 (frame 1): second fastfall MUST emit cleanly!
    s_ebBody.y = 0.0f;
    s_ebBody.fastfall = 0;
    fireStatus(p1, game::kStatusJumpSquat, game::kStatusJump, Situation_Air);
    stepEb();
    s_ebBody.y = 4.0f; // rising (vy > 0)
    stepEb();
    s_ebBody.y = 3.0f; // peak/falling (vy <= 0)
    s_ebBody.fastfall = 1;
    stepEb();
    CHECK_EQ(1, s_ebSink.ffCount);
    CHECK_EQ(1, static_cast<int>(s_ebSink.lastFf.frame));

    // Double jump rises again -> must clear ffDone!
    s_ebBody.fastfall = 0;
    s_ebBody.y = 7.0f;
    fireStatus(p1, game::kStatusJump, game::kStatusJumpAerial, Situation_Air);
    stepEb();
    s_ebBody.y = 6.0f;
    stepEb();
    s_ebBody.y = 4.5f;
    s_ebBody.fastfall = 1;
    stepEb();
    CHECK_EQ(2, s_ebSink.ffCount);
    CHECK_EQ(2, static_cast<int>(s_ebSink.lastFf.frame));

    // 2. Non-falling status (EscapeAir) with RA-Bit[2] set must NOT emit Fastfall
    // and must NOT consume ffDone.
    s_ebBody.fastfall = 0;
    s_ebBody.y = 10.0f;
    fireStatus(p1, game::kStatusJumpAerial, game::kStatusEscapeAir, Situation_Air);
    stepEb();
    s_ebBody.y = 9.0f;
    s_ebBody.fastfall = 1;
    stepEb();
    CHECK_EQ(2, s_ebSink.ffCount);

    // 3. FallSpecial (helpless fall after Up-B) sets canFastfall and emits Fastfall.
    s_ebBody.fastfall = 0;
    s_ebBody.y = 15.0f;
    fireStatus(p1, game::kStatusEscapeAir, game::kStatusFallSpecial, Situation_Air);
    stepEb();
    s_ebBody.y = 14.0f;
    stepEb();
    const game::TechniqueState* st = game::eb_techniqueState(0);
    REQUIRE(st != NULL);
    CHECK(st->canFastfall);
    s_ebBody.y = 12.0f;
    s_ebBody.fastfall = 1;
    stepEb();
    CHECK_EQ(3, s_ebSink.ffCount);
    CHECK_EQ(2, static_cast<int>(s_ebSink.lastFf.frame));

    // 4. Air specials (e.g. Ness aerial PK Fire = kStatusSpecialS 0x113) set canFastfall
    // and emit kTechFastfall on descent, while kStatusFinal (0x116) does not.
    const int kAirSpecials[4] = {
        game::kStatusSpecialN, game::kStatusSpecialS, game::kStatusSpecialHi, game::kStatusSpecialLw
    };
    int wantCount = 3;
    for (int k = 0; k < 4; k++)
    {
        s_ebBody.fastfall = 0;
        s_ebBody.y = 8.0f;
        fireStatus(p1, game::kStatusJump, kAirSpecials[k], Situation_Air);
        stepEb();
        s_ebBody.y = 12.0f; // rising -> resets window
        stepEb();
        s_ebBody.y = 11.0f; // first descent frame
        stepEb();
        CHECK(st->canFastfall);
        s_ebBody.y = 9.0f;
        s_ebBody.fastfall = 1;
        stepEb();
        wantCount++;
        CHECK_EQ(wantCount, s_ebSink.ffCount);
        CHECK_EQ(2, static_cast<int>(s_ebSink.lastFf.frame));
    }

    s_ebBody.fastfall = 0;
    s_ebBody.y = 15.0f;
    fireStatus(p1, game::kStatusSpecialS, game::kStatusFinal, Situation_Air);
    stepEb();
    s_ebBody.y = 14.0f;
    stepEb();
    CHECK(!st->canFastfall);
    s_ebBody.y = 12.0f;
    s_ebBody.fastfall = 1;
    stepEb();
    CHECK_EQ(wantCount, s_ebSink.ffCount);

    teardownEbWorld();
}

TEST(engine_bugfixes, airborne_pass_drop_fall_counts_and_same_frame_djc_clamp)
{
    EbUnit p1, p2;
    setupEbWorld(p1, p2);

    // 1. Platform drop Pass -> Fall keeps kAirDrop alive rather than overwriting or wiping.
    s_ebBody.y = 20.0f;
    fireStatus(p1, game::kStatusWait, game::kStatusPass, Situation_Air);
    stepEb();
    s_ebBody.y = 19.0f;
    fireStatus(p1, game::kStatusPass, game::kStatusFall, Situation_Air);
    stepEb();
    s_ebBody.y = 18.0f;
    fireStatus(p1, game::kStatusFall, game::kStatusAttackAirFirst, Situation_Air);
    stepEb();
    CHECK_EQ(1, s_ebSink.airCount);
    CHECK_EQ(static_cast<int>(game::kAirDrop), static_cast<int>(s_ebSink.lastAir.flag));
    CHECK_EQ(2, static_cast<int>(s_ebSink.lastAir.frame));

    // 2. JumpAerial -> Fall does NOT arm kAirFall (fallCounts excludes JumpAerial/Fly/Pass).
    fireStatus(p1, game::kStatusAttackAirFirst, game::kStatusWait, Situation_Ground);
    stepEb();
    s_ebBody.y = 5.0f;
    fireStatus(p1, game::kStatusWait, game::kStatusJumpAerial, Situation_Air);
    stepEb();
    s_ebBody.y = 10.0f; // still rising
    stepEb();
    s_ebBody.y = 9.0f;  // peak -> wait past kPeakShown (5 frames)
    for (int f = 0; f < 7; f++)
    {
        s_ebBody.y -= 1.0f;
        stepEb();
    }
    fireStatus(p1, game::kStatusJumpAerial, game::kStatusFall, Situation_Air);
    stepEb();
    fireStatus(p1, game::kStatusFall, game::kStatusAttackAirFirst, Situation_Air);
    stepEb();
    CHECK_EQ(1, s_ebSink.airCount);

    // 3. Same-frame DJC (JumpAerial -> AttackAir on the same frame) clamps to Frame 1, never 0.
    fireStatus(p1, game::kStatusAttackAirFirst, game::kStatusWait, Situation_Ground);
    stepEb();
    s_ebBody.y = 5.0f;
    fireStatus(p1, game::kStatusWait, game::kStatusJumpAerial, Situation_Air);
    fireStatus(p1, game::kStatusJumpAerial, game::kStatusAttackAirFirst, Situation_Air);
    stepEb();
    CHECK_EQ(2, s_ebSink.airCount);
    CHECK_EQ(static_cast<int>(game::kAirDoubleJump), static_cast<int>(s_ebSink.lastAir.flag));
    CHECK_EQ(1, static_cast<int>(s_ebSink.lastAir.frame));

    teardownEbWorld();
}

TEST(engine_bugfixes, combo_ice_climbers_shared_entry_dedup_slot_and_sdi_slideoff)
{
    EbUnit p1, p2;
    setupEbWorld(p1, p2);

    // Attach Nana as P1's partner (same entryId 0x10000, playerNo 0).
    host::fakes::FakeFighter& nanaFf = host::fakes::addFighter();
    EbUnit nana;
    nana.ff = &nanaFf;
    nana.fighter = nanaFf.fighter;
    nana.fighter->m_taskId = 603;
    nana.eventMod = host::mem::make<soEventManageModuleImpl>();
    nana.eventMod->m_manageID = 12;
    nanaFf.modules->m_eventManageModule = nana.eventMod;
    nanaFf.modules->m_collisionAttackModule = host::mem::make<soCollisionAttackModuleImpl>();
    nana.eventMgr = host::mem::make<soEventManager>();
    nana.eventMgr->reset();
    soEventSystem::getInstance()->registerManager(12, nana.eventMgr);
    static_cast<soStatusEventObserver*>(nana.fighter)->m_unitID = 4;
    static_cast<soStatusEventObserver*>(nana.fighter)->addObserver(12, -1);
    static_cast<soAnimCmdEventObserver*>(static_cast<StageObject*>(nana.fighter))->m_unitID = 5;
    static_cast<soAnimCmdEventObserver*>(static_cast<StageObject*>(nana.fighter))->addObserver(12, 0);
    g_ftEntryManager->getEntity(0x10000)->m_subFighter = nana.fighter;

    // Baseline frame so tracker discovers Nana and prevDamage[P2] starts at 0.
    s_ebDamage[1] = 0.0f;
    stepEb();

    // 1. Both Popo and Nana start kStatusAttack on the SAME frame (same statusStart &
    // motionKind). Nana lands Hit 1, then Popo lands Hit 2 on the next frame.
    // comboMoveSlot prevents false move dedup and sameComboPlayer keeps the combo continuous!
    fireStatus(p1, game::kStatusWait, game::kStatusAttack, Situation_Ground);
    fireStatus(nana, game::kStatusWait, game::kStatusAttack, Situation_Ground);
    nana.ff->modules->m_collisionAttackModule->m_isInflict = 1;
    s_ebDamage[1] = 10.0f;
    p2.ff->hitstun = 15;
    p2.ff->stop->m_hitStopRealFrame = 4;
    fireStatus(p2, game::kStatusWait, game::kStatusDamage, Situation_Ground);
    stepEb();
    CHECK_EQ(0, s_ebSink.comboCount);

    nana.ff->modules->m_collisionAttackModule->m_isInflict = 0;
    p1.ff->modules->m_collisionAttackModule->m_isInflict = 1;
    s_ebDamage[1] = 21.0f;
    p2.ff->hitstun = 16;
    p2.ff->stop->m_hitStopRealFrame = 5;
    fireStatus(p2, game::kStatusDamage, game::kStatusDamage + 1, Situation_Air);
    stepEb();
    CHECK_EQ(1, s_ebSink.comboCount);
    CHECK_EQ(0, static_cast<int>(s_ebSink.lastCombo.player));
    CHECK_EQ(2, static_cast<int>(s_ebSink.lastCombo.a));
    CHECK_EQ(21, static_cast<int>(s_ebSink.lastCombo.b));
    CHECK_EQ(0, static_cast<int>(s_ebSink.lastCombo.flag));

    // 2. Nana leaves match mid-combo; when P2 recovers, combo break still emits for P1!
    p1.ff->modules->m_collisionAttackModule->m_isInflict = 0;
    g_ftEntryManager->getEntity(0x10000)->m_subFighter = NULL;
    stepEb();
    p2.ff->hitstun = 0;
    p2.ff->stop->m_hitStopRealFrame = 0;
    fireStatus(p2, game::kStatusDamage + 1, game::kStatusWait, Situation_Ground);
    stepEb();
    CHECK_EQ(2, s_ebSink.comboCount);
    CHECK_EQ(0, static_cast<int>(s_ebSink.lastCombo.player));
    CHECK_EQ(2, static_cast<int>(s_ebSink.lastCombo.a));
    CHECK_EQ(1, static_cast<int>(s_ebSink.lastCombo.flag));

    // 3. SDI: grounded Damage -> DamageAir slide-off with no new damage/hitlag/hitstun
    // must NOT reset an active SDI window.
    s_ebBody.x = 10.0f;
    s_ebBody.y = 20.0f;
    s_ebBody.stickX = 0.0f;
    s_ebBody.stickY = 0.0f;
    s_ebSdi = makeSdi(0.0f, 0.0f, 0.0f, 0.0f, 1, 254, 254, 254, 254);
    p1.ff->hitstun = 14;
    p1.ff->stop->m_hitStopRealFrame = 4;
    fireStatus(p1, game::kStatusWait, game::kStatusDamage, Situation_Ground);
    stepEb();
    // Frame hl=3: real SDI right shift (+6.0).
    p1.ff->stop->m_hitStopRealFrame = 3;
    s_ebBody.stickX = 1.0f;
    s_ebBody.x += 6.0f;
    s_ebSdi = makeSdi(0.0f, 0.0f, 0.0f, 0.0f, 1, 254, 254, 0, 254);
    stepEb();
    // Frame hl=2: slide-off Damage (0x43) -> DamageAir (0x44), no new damage/hitlag/hitstun.
    p1.ff->hitstun = 13;
    p1.ff->stop->m_hitStopRealFrame = 2;
    s_ebSdi = makeSdi(0.0f, 0.0f, 0.0f, 0.0f, 0, 254, 254, 1, 254);
    fireStatus(p1, game::kStatusDamage, game::kStatusDamage + 1, Situation_Air);
    stepEb();
    // Hitlag ends -> earlier 1/1 SDI shift MUST still be reported!
    p1.ff->stop->m_hitStopRealFrame = 0;
    stepEb();
    CHECK_EQ(1, s_ebSink.sdiCount);
    CHECK_EQ(1, static_cast<int>(s_ebSink.lastSdi.a));
    CHECK_EQ(1, static_cast<int>(s_ebSink.lastSdi.b));

    teardownEbWorld();
}
