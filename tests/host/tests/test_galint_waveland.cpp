// Regression tests for same-frame horizontal waveland GALINT calculation across
// tracker.cpp, techniques.cpp, and drill_ledge_core.h.
//
// Reproduces the 0-air-frame horizontal waveland bug where entering EscapeAir
// (0x21) and LandingFallSpecial (0x19) on the same frame keeps FighterFrame::
// actionable == 1 (the fighter acted in the air that frame), while grounded
// ledgedash completion in techniques.cpp and drill_ledge_core.h must wait out
// the newly entered landing lag instead of firing GALINT 10 frames early.
#define TM_MODULE_MAIN 1

#include <ft/ft_entry_manager.h>
#include <ft/ft_manager.h>
#include <gm/gm_global.h>
#include <so/collision/so_collision_attack_module_impl.h>
#include <so/event/so_event_manage_module_impl.h>
#include <so/event/so_event_system.h>
#include <so/status/so_status_event_presenter.h>
#include <string.h>

#include "extra/drill_ledge_core.h"
#include "extra/tech_osd_bridge.h"
#include "host/fakes.h"
#include "host/mem.h"
#include "host/test.h"
#include "main/game/body.h"
#include "main/game/fighters.h"
#include "main/game/status_ids.h"
#include "main/game/techniques.h"
#include "main/game/tracker.h"

extern ftEntryManager* g_ftEntryManager;
extern ftManager* g_ftManager;

namespace tm {
namespace game {
    // Real tracker.cpp functions compiled in test_tracker_swap.cpp.
    s32 tracker_under_test_frame();
    const Tracked* tracker_under_test_tracked(int i);
    extern s32 g_testWorkLCancel;

    bool outOfPlay(int status, bool platform)
    {
        return status == kStatusDead || status == kStatusStandby || (platform && status == kStatusRebirth);
    }
}
}

namespace {
    static tm::game::Body s_testBody;
    static tm::game::Body s_testP2Body;
    static Fighter* s_testP2Fighter = NULL;
    static float s_testDamage[4];
    static s32 s_testLedgeGrabs = 1;
    static void* s_testNetBuf = NULL;

    static void* galint_allocNetworkZero(u32 bytes)
    {
        s_testNetBuf = host::mem::alloc(bytes, 16);
        if (s_testNetBuf != NULL)
        {
            memset(s_testNetBuf, 0, bytes);
        }
        return s_testNetBuf;
    }

    static void galint_freeNetworkSlot(void** slot)
    {
        if (slot != NULL)
        {
            *slot = NULL;
        }
        s_testNetBuf = NULL;
    }

    static bool galint_readBody(Fighter* f, tm::game::Body& out)
    {
        out = (f != NULL && f == s_testP2Fighter) ? s_testP2Body : s_testBody;
        return true;
    }

    static bool galint_readSdiSample(Fighter*, tm::game::SdiSample& out)
    {
        memset(&out, 0, sizeof(out));
        out.flickX = 254;
        out.flickY = 254;
        out.flickNoResetX = 254;
        out.flickNoResetY = 254;
        return false;
    }

    static float galint_damage(const tm::game::FighterRef& ref)
    {
        return (ref.playerNo >= 0 && ref.playerNo < 4) ? s_testDamage[ref.playerNo] : 0.0f;
    }

    static s32 galint_instanceInt(const soModuleEnumeration*, u32 index)
    {
        return index == 79u ? s_testLedgeGrabs : 0;
    }
}

// Compile the real techniques.cpp wired directly to the real tracker.cpp under
// test (tracker_under_test_*), with distinct exported names so it does not
// clash with test_wii_lab.cpp's lightweight stubs.
#define trackerFrame() tracker_under_test_frame()
#define tracked(i) tracker_under_test_tracked(i)
#define readBody galint_readBody
#define readSdiSample galint_readSdiSample
#define instanceInt galint_instanceInt
#define damage galint_damage
#define allocNetworkZero galint_allocNetworkZero
#define freeNetworkSlot galint_freeNetworkSlot
#define techniquesAttach galint_techniquesAttach
#define techniquesDetach galint_techniquesDetach
#define techniquesReset galint_techniquesReset
#define techniquesFrame galint_techniquesFrame
#define emitTechnique galint_emitTechnique
#define setMissedLCancel galint_setMissedLCancel
#define techniqueState galint_techniqueState
#define comboDisplayCount galint_comboDisplayCount
#define resetComboDisplay galint_resetComboDisplay
#define setComboStringMode galint_setComboStringMode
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
    using namespace tm;

    struct TestUnit {
        host::fakes::FakeFighter* ff;
        Fighter* fighter;
        soEventManageModuleImpl* eventMod;
        soEventManager* eventMgr;
        s16 manageId;
    };

    static soEventManager* s_ftMgrEvents = NULL;

    struct SinkLog {
        int galintCount;
        game::Technique lastGalint;
        int wavedashCount;
        game::Technique lastWavedash;
        int lCancelCount;
        game::Technique lastLCancel;
        int comboCount;
        game::Technique lastCombo;
    };
    static SinkLog s_sinkLog;
    static extra::WdCoreState s_testWd;
    static extra::LcCoreState s_testLc;
    static extra::LedgeCoreState s_testLedge;
    static s16 s_testOsdLcHits = 0;
    static s16 s_testOsdLcLandings = 0;
    static bool s_testOsdLcMissed = false;
    static game::Ledgedash s_testLastLedgedash;

    static const game::Ledgedash& galint_lastLedgedash()
    {
        return s_testLastLedgedash;
    }

    static void recordTechnique(const game::Technique& t)
    {
        if (t.kind == game::kTechGalint)
        {
            s_sinkLog.galintCount++;
            s_sinkLog.lastGalint = t;
        }
        else if (t.kind == game::kTechWavedash)
        {
            s_sinkLog.wavedashCount++;
            s_sinkLog.lastWavedash = t;
        }
        else if (t.kind == game::kTechLCancel)
        {
            s_sinkLog.lCancelCount++;
            s_sinkLog.lastLCancel = t;
        }
        else if (t.kind == game::kTechCombo)
        {
            s_sinkLog.comboCount++;
            s_sinkLog.lastCombo = t;
        }
    }

    static TestUnit setupWorld()
    {
        memset(&s_testBody, 0, sizeof(s_testBody));
        memset(&s_testP2Body, 0, sizeof(s_testP2Body));
        s_testP2Fighter = NULL;
        memset(s_testDamage, 0, sizeof(s_testDamage));
        s_testLedgeGrabs = 1;
        memset(&s_sinkLog, 0, sizeof(s_sinkLog));
        extra::wdCoreResetAll(s_testWd);
        extra::lcCoreResetAll(s_testLc);
        extra::ledgeCoreResetAll(s_testLedge);
        s_testOsdLcHits = 0;
        s_testOsdLcLandings = 0;
        s_testOsdLcMissed = false;
        memset(&s_testLastLedgedash, 0, sizeof(s_testLastLedgedash));
        s_testLastLedgedash.done = game::kNoFrame;

        soEventSystem::getInstance()->reset();
        g_ftEntryManager = host::mem::make<ftEntryManager>();
        g_ftEntryManager->reset();
        g_ftManager = host::mem::make<ftManager>();
        s_ftMgrEvents = host::mem::make<soEventManager>();
        s_ftMgrEvents->reset();
        g_ftManager->m_eventManageModule.m_manageID = 3;
        soEventSystem::getInstance()->registerManager(3, s_ftMgrEvents);
        g_ftManager->ftOutsideEventObserver::addObserver(3, -1);

        for (int p = 0; p < game::kMaxFighters; p++)
        {
            host::fakes::setPlayer(p, static_cast<u8>(p == 0 ? 0 : 7), static_cast<u8>(p < 2 ? p : 3), 0, 0);
        }

        game::trackerAttach();
        game::galint_techniquesAttach();
        game::galint_techniquesReset(recordTechnique);

        host::fakes::FakeFighter& ff = host::fakes::addFighter();
        TestUnit u;
        u.ff = &ff;
        u.fighter = ff.fighter;
        u.fighter->m_taskId = 501;
        u.eventMod = host::mem::make<soEventManageModuleImpl>();
        u.eventMod->m_manageID = 10;
        ff.modules->m_eventManageModule = u.eventMod;
        ff.modules->m_collisionAttackModule = host::mem::make<soCollisionAttackModuleImpl>();
        u.eventMgr = host::mem::make<soEventManager>();
        u.eventMgr->reset();
        u.manageId = 10;
        soEventSystem::getInstance()->registerManager(10, u.eventMgr);

        soStatusEventObserver* fs = static_cast<soStatusEventObserver*>(u.fighter);
        soAnimCmdEventObserver* fa = static_cast<soAnimCmdEventObserver*>(static_cast<StageObject*>(u.fighter));
        fs->m_unitID = 4;
        fs->addObserver(10, -1);
        fa->m_unitID = 5;
        fa->addObserver(10, 0);

        ftEntry* e = host::mem::make<ftEntry>();
        e->m_entryId = 0x10000;
        e->m_playerNo = 0;
        e->m_activeInstanceIndex = 0;
        e->m_instances[0].m_fighter = u.fighter;
        e->m_owner = host::mem::make<ftOwner>();
        g_ftEntryManager->setSlot(0, e);

        // Register observers on P1.
        game::trackerStep(true);
        return u;
    }

    static void teardownWorld()
    {
        game::g_testWorkLCancel = 0;
        if (g_GameGlobal != NULL && g_GameGlobal->m_modeMelee != NULL)
        {
            g_GameGlobal->m_modeMelee->raw[0xE5] = 0;
        }
        game::galint_techniquesDetach();
        game::trackerDetach();
    }

    static void fireStatusChange(TestUnit& u, int prevStatus, int newStatus, SituationKind sit)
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

    // Mirrors src/extra/drill_core_engines.cpp so the unified extra engines
    // consume the exact Tracked frame that tracker.cpp produced and feed the
    // OSD bridge + missed L-cancel overlay flag into main's techniques sink.
    static bool feedLedgeCore(extra::LedgeCoreState& st, const game::Tracked* t, const game::Body& body,
                              u8 ledgeGrabs, extra::LedgeFrameEvents* evOut = NULL)
    {
        extra::LedgeFrameInput li;
        memset(&li, 0, sizeof(li));
        li.frame = t->cur.frame;
        li.status = t->cur.status;
        li.prevStatus = t->prev.status;
        li.motionKind = static_cast<s16>(body.motionKind);
        li.hitstun = t->cur.hitstun;
        li.xluFrames = body.xluFrames;
        li.ledgeGrabCount = ledgeGrabs;
        li.airborne = t->cur.airborne;
        li.actionable = t->cur.actionable;
        li.stickX = body.stickX;
        li.stickY = body.stickY;
        int evCount = t->eventCount < extra::kLedgeCoreMaxEvents ? t->eventCount : extra::kLedgeCoreMaxEvents;
        li.eventCount = static_cast<u8>(evCount);
        for (int k = 0; k < evCount; k++)
        {
            li.events[k].status = t->events[k].status;
            li.events[k].prev = t->events[k].prev;
            li.events[k].motionKind = t->events[k].motionKind;
            li.events[k].airborne = t->events[k].airborne;
        }
        return extra::ledgeCoreStep(st, li, evOut);
    }

    static void feedUnifiedCoreOsds(const game::Tracked* t, extra::LedgeCoreState* ledgeSt, bool* ledgeDone)
    {
        if (t == NULL || !t->used)
        {
            return;
        }
        int evCount = t->eventCount < game::kMaxEvents ? static_cast<int>(t->eventCount) : game::kMaxEvents;

        // 1. Ledgedash core + OSD bridge
        extra::LedgeCoreState& lSt = ledgeSt != NULL ? *ledgeSt : s_testLedge;
        extra::LedgeFrameEvents lEv;
        bool done = feedLedgeCore(lSt, t, s_testBody, static_cast<u8>(s_testLedgeGrabs), &lEv);
        if (ledgeDone != NULL)
        {
            *ledgeDone = done;
        }
        if (!t->partner)
        {
            game::Technique tech;
            if (extra::ledgeCliffwaitToOsd(lEv, t->playerNo, 0, tech))
            {
                game::galint_emitTechnique(tech);
            }
            game::Ledgedash le;
            if (extra::ledgeCoreToOsd(lSt.last, lEv, t->playerNo, 0, le, tech))
            {
                if (!t->cpu)
                {
                    s_testLastLedgedash = le;
                }
                game::galint_emitTechnique(tech);
            }
        }

        // 2. Wavedash core + landing-frame OSD bridge
        extra::WdFrameInput wi;
        memset(&wi, 0, sizeof(wi));
        wi.frame = t->cur.frame;
        wi.status = t->cur.status;
        wi.prevStatus = t->prev.status;
        wi.hitstun = t->cur.hitstun;
        wi.airborne = t->cur.airborne;
        wi.actionable = t->cur.actionable;
        wi.buttons = s_testBody.buttons;
        wi.x = s_testBody.x;
        wi.y = s_testBody.y;
        wi.stickX = s_testBody.stickX;
        wi.stickY = s_testBody.stickY;
        wi.eventCount = static_cast<u8>(evCount < extra::kWdCoreMaxEvents ? evCount : extra::kWdCoreMaxEvents);
        for (int k = 0; k < wi.eventCount; k++)
        {
            wi.events[k].status = t->events[k].status;
            wi.events[k].prev = t->events[k].prev;
            wi.events[k].flags = t->events[k].flags;
            wi.events[k].airborne = t->events[k].airborne;
        }
        extra::WdLandEvent wdLand;
        extra::wdCoreStep(s_testWd, wi, &wdLand);
        if (!t->partner)
        {
            game::Technique tech;
            if (extra::wdCoreToOsd(wdLand, t->playerNo, 0, tech))
            {
                game::galint_emitTechnique(tech);
            }
        }

        // 3. L-Cancel core + OSD bridge + overlay coupling
        bool autoLc = (g_GameGlobal != NULL && g_GameGlobal->m_modeMelee != NULL
                       && (g_GameGlobal->m_modeMelee->raw[0xE5] & 0x01u) != 0u);
        extra::LcFrameInput ci;
        memset(&ci, 0, sizeof(ci));
        ci.frame = t->cur.frame;
        ci.status = t->cur.status;
        ci.prevStatus = t->prev.status;
        ci.motionKind = static_cast<s16>(s_testBody.motionKind);
        ci.hitlag = t->cur.hitlag;
        ci.lCancelCounter = s_testBody.lCancel;
        ci.autoLCancelActive = autoLc ? 1 : 0;
        ci.eventCount = static_cast<u8>(evCount < extra::kLcCoreMaxEvents ? evCount : extra::kLcCoreMaxEvents);
        for (int k = 0; k < ci.eventCount; k++)
        {
            ci.events[k].status = t->events[k].status;
            ci.events[k].prev = t->events[k].prev;
            ci.events[k].motionKind = t->events[k].motionKind;
            ci.events[k].lCancel = t->events[k].lCancel;
        }
        bool isNewLanding = false;
        extra::lcCoreStep(s_testLc, ci, &isNewLanding);
        if (!t->partner)
        {
            game::Technique tech;
            bool missedNow = false;
            if (extra::lcCoreToOsd(s_testLc.last, isNewLanding, t->playerNo, 0,
                                   s_testOsdLcHits, s_testOsdLcLandings, missedNow, tech))
            {
                s_testOsdLcMissed = missedNow;
                game::galint_emitTechnique(tech);
            }
            if (t->cur.status != game::kStatusLandingAttackAir)
            {
                s_testOsdLcMissed = false;
            }
            game::galint_setMissedLCancel(0, s_testOsdLcMissed);
        }
    }

    static const game::Tracked* finishAndStep(extra::LedgeCoreState* ledgeSt, bool* ledgeDone = NULL)
    {
        game::trackerStepRuns(true);
        game::trackerHandOver();
        const game::Tracked* t = game::tracker_under_test_tracked(0);
        // Mirror Wii lab.cpp::onTrackerFrame order: extraFrameData() runs BEFORE techniquesFrame().
        feedUnifiedCoreOsds(t, ledgeSt, ledgeDone);
        game::galint_techniquesFrame();
        // Advance tracker frame counter as the next step's pad hook does.
        game::trackerStep(true);
        return t;
    }

    static TestUnit addSecondUnit()
    {
        host::fakes::FakeFighter& ff2 = host::fakes::addFighter();
        TestUnit u;
        u.ff = &ff2;
        u.fighter = ff2.fighter;
        u.fighter->m_taskId = 502;
        u.eventMod = host::mem::make<soEventManageModuleImpl>();
        u.eventMod->m_manageID = 11;
        ff2.modules->m_eventManageModule = u.eventMod;
        ff2.modules->m_collisionAttackModule = host::mem::make<soCollisionAttackModuleImpl>();
        u.eventMgr = host::mem::make<soEventManager>();
        u.eventMgr->reset();
        u.manageId = 11;
        soEventSystem::getInstance()->registerManager(11, u.eventMgr);

        soStatusEventObserver* fs2 = static_cast<soStatusEventObserver*>(u.fighter);
        soAnimCmdEventObserver* fa2 = static_cast<soAnimCmdEventObserver*>(static_cast<StageObject*>(u.fighter));
        fs2->m_unitID = 4;
        fs2->addObserver(11, -1);
        fa2->m_unitID = 5;
        fa2->addObserver(11, 0);

        ftEntry* e2 = host::mem::make<ftEntry>();
        e2->m_entryId = 0x20001;
        e2->m_playerNo = 1;
        e2->m_activeInstanceIndex = 0;
        e2->m_instances[0].m_fighter = u.fighter;
        e2->m_owner = host::mem::make<ftOwner>();
        g_ftEntryManager->setSlot(1, e2);

        s_testP2Fighter = u.fighter;
        game::trackerStep(true);
        return u;
    }
}

TEST(galint_waveland, horizontal_frame1_waveland_waits_10f_landing_lag_for_galint)
{
    TestUnit u = setupWorld();
    extra::LedgeCoreState ledgeSt;
    extra::ledgeCoreResetAll(ledgeSt);

    // Grab ledge (Cliff_Catch 0x74), then hang 4 frames in Cliff_Wait (0x75)
    // with xlu = 31, 30, 29, 28 (mirrors Bowser/Sonic report).
    s_testBody.xluFrames = 0;
    fireStatusChange(u, game::kStatusFall, 0x74, Situation_Cliff);
    finishAndStep(&ledgeSt);

    for (int f = 0; f < 4; f++)
    {
        s_testBody.xluFrames = 31 - f;
        if (f == 0)
        {
            fireStatusChange(u, 0x74, 0x75, Situation_Cliff);
        }
        finishAndStep(&ledgeSt);
    }

    // Ledge drop -> Fall (0x0E), xlu = 27.
    s_testBody.xluFrames = 27;
    fireStatusChange(u, 0x75, game::kStatusFall, Situation_Air);
    const game::Tracked* t = finishAndStep(&ledgeSt);
    CHECK_EQ(1, static_cast<int>(t->cur.airborne));

    // Double jump -> Jump_Aerial (0x0C), xlu = 26.
    s_testBody.xluFrames = 26;
    fireStatusChange(u, game::kStatusFall, game::kStatusJumpAerial, Situation_Air);
    t = finishAndStep(&ledgeSt);
    CHECK_EQ(1, static_cast<int>(t->cur.airborne));

    // Frame-1 horizontal waveland: Jump_Aerial (0x0C) -> Escape_Air (0x21) ->
    // Landing_Fall_Special (0x19) all in the same game frame, xlu = 25.
    s_testBody.xluFrames = 25;
    s_testBody.stickX = 1.0f;
    s_testBody.stickY = 0.0f;
    u.ff->statusModule->m_groups = 0;
    fireStatusChange(u, game::kStatusJumpAerial, game::kStatusEscapeAir, Situation_Air);
    fireStatusChange(u, game::kStatusEscapeAir, game::kStatusLandingFallSpecial, Situation_Ground);
    bool drillDone = false;
    t = finishAndStep(&ledgeSt, &drillDone);

    // Frame 1 keeps tracker.cpp's actionable == 1 contract (fighter acted into
    // EscapeAir during this frame), while techniques.cpp and drill_ledge_core.h
    // MUST block premature GALINT on newly entered landing lag!
    CHECK_EQ(0, static_cast<int>(t->cur.airborne));
    CHECK_EQ(static_cast<int>(game::kStatusLandingFallSpecial), static_cast<int>(t->cur.status));
    CHECK_EQ(1, static_cast<int>(t->cur.actionable));
    CHECK_EQ(0, s_sinkLog.galintCount);
    CHECK(!drillDone);

    // Remaining 9 frames of 10-frame Landing_Fall_Special lag (xlu = 24..16).
    for (int lag = 2; lag <= 10; lag++)
    {
        s_testBody.xluFrames = 26 - lag;
        drillDone = false;
        t = finishAndStep(&ledgeSt, &drillDone);
        CHECK_EQ(0, static_cast<int>(t->cur.actionable));
        CHECK_EQ(0, s_sinkLog.galintCount);
        CHECK(!drillDone);
    }

    // First grounded actionable frame after 10f lag: Landing_Fall_Special -> Wait, xlu = 15.
    s_testBody.xluFrames = 15;
    fireStatusChange(u, game::kStatusLandingFallSpecial, game::kStatusWait, Situation_Ground);
    drillDone = false;
    t = finishAndStep(&ledgeSt, &drillDone);

    CHECK_EQ(1, static_cast<int>(t->cur.actionable));
    CHECK_EQ(1, s_sinkLog.galintCount);
    CHECK_EQ(15, static_cast<int>(s_sinkLog.lastGalint.frame));
    CHECK_EQ(4, static_cast<int>(s_sinkLog.lastGalint.a));

    // Lab Ledgedash HUD cells: 4 ledge + 1 fall + 1 jump + 1 airdodge + 9 landing = 16 cells.
    const game::Ledgedash& ld = galint_lastLedgedash();
    CHECK_EQ(15, static_cast<int>(ld.galint));
    CHECK_EQ(16, static_cast<int>(ld.count));
    CHECK_EQ(static_cast<int>(game::kCellAirdodge), static_cast<int>(ld.cells[6]));
    for (int k = 7; k < 16; k++)
    {
        CHECK_EQ(static_cast<int>(game::kCellLanding), static_cast<int>(ld.cells[k]));
    }

    // Ledgedash Drill core matches identically: GALINT +15 and all 10 lag frames recorded.
    CHECK(drillDone);
    CHECK_EQ(static_cast<int>(extra::kLedgeOutcomeLedgedash), static_cast<int>(ledgeSt.last.outcome));
    CHECK_EQ(15, static_cast<int>(ledgeSt.last.galint));
    CHECK_EQ(4, static_cast<int>(ledgeSt.last.cliffWaitFrames));
    CHECK_EQ(0, static_cast<int>(ledgeSt.last.airdodgeAirFrames));
    CHECK_EQ(10, static_cast<int>(ledgeSt.last.landingLagFrames));
    CHECK_EQ(16, static_cast<int>(ledgeSt.last.cellCount));

    teardownWorld();
}

TEST(galint_waveland, multiframe_airdodge_and_landing_interrupt_open_work)
{
    TestUnit u = setupWorld();
    extra::LedgeCoreState ledgeSt;
    extra::ledgeCoreResetAll(ledgeSt);

    // 1. Multi-frame airdodge waveland (2 airborne EscapeAir frames + 10f lag).
    fireStatusChange(u, game::kStatusFall, 0x74, Situation_Cliff);
    finishAndStep(&ledgeSt);
    s_testBody.xluFrames = 31;
    fireStatusChange(u, 0x74, 0x75, Situation_Cliff);
    finishAndStep(&ledgeSt);
    s_testBody.xluFrames = 30;
    finishAndStep(&ledgeSt);

    s_testBody.xluFrames = 29;
    fireStatusChange(u, 0x75, game::kStatusFall, Situation_Air);
    finishAndStep(&ledgeSt);

    s_testBody.xluFrames = 28;
    fireStatusChange(u, game::kStatusFall, game::kStatusJumpAerial, Situation_Air);
    finishAndStep(&ledgeSt);

    // Frame 1 of EscapeAir (airborne): airborne actionable = 1, must not finish ledgedash.
    s_testBody.xluFrames = 27;
    s_testBody.stickX = 0.8f;
    s_testBody.stickY = -0.6f;
    fireStatusChange(u, game::kStatusJumpAerial, game::kStatusEscapeAir, Situation_Air);
    bool drillDone = false;
    const game::Tracked* t = finishAndStep(&ledgeSt, &drillDone);
    CHECK_EQ(1, static_cast<int>(t->cur.airborne));
    CHECK_EQ(1, static_cast<int>(t->cur.actionable));
    CHECK_EQ(0, s_sinkLog.galintCount);
    CHECK(!drillDone);

    // Frame 2 of EscapeAir (airborne): actionable = 0.
    s_testBody.xluFrames = 26;
    t = finishAndStep(&ledgeSt, &drillDone);
    CHECK_EQ(0, static_cast<int>(t->cur.actionable));

    // Land into Landing_Fall_Special (10 frames: xlu = 25..16).
    s_testBody.xluFrames = 25;
    fireStatusChange(u, game::kStatusEscapeAir, game::kStatusLandingFallSpecial, Situation_Ground);
    t = finishAndStep(&ledgeSt, &drillDone);
    CHECK_EQ(0, static_cast<int>(t->cur.actionable));
    CHECK(!drillDone);

    for (int lag = 2; lag <= 10; lag++)
    {
        s_testBody.xluFrames = 26 - lag;
        t = finishAndStep(&ledgeSt, &drillDone);
        CHECK_EQ(0, static_cast<int>(t->cur.actionable));
        CHECK(!drillDone);
    }

    s_testBody.xluFrames = 15;
    fireStatusChange(u, game::kStatusLandingFallSpecial, game::kStatusWait, Situation_Ground);
    t = finishAndStep(&ledgeSt, &drillDone);
    CHECK_EQ(1, static_cast<int>(t->cur.actionable));
    CHECK_EQ(1, s_sinkLog.galintCount);
    CHECK_EQ(15, static_cast<int>(s_sinkLog.lastGalint.frame));
    CHECK(drillDone);
    CHECK_EQ(15, static_cast<int>(ledgeSt.last.galint));
    CHECK_EQ(2, static_cast<int>(ledgeSt.last.airdodgeAirFrames));
    CHECK_EQ(10, static_cast<int>(ledgeSt.last.landingLagFrames));

    // 2. Same-frame Fall -> Landing (0x16) with ground interrupts opening on frame 4 of 0x16.
    s_sinkLog.galintCount = 0;
    s_testBody.xluFrames = 31;
    fireStatusChange(u, game::kStatusWait, 0x75, Situation_Cliff);
    finishAndStep(&ledgeSt);
    s_testBody.xluFrames = 30;
    fireStatusChange(u, 0x75, game::kStatusJumpAerial, Situation_Air);
    finishAndStep(&ledgeSt);

    // Same-frame JumpAerial -> Fall -> Landing (0x16): tracker keeps actionable == 1
    // from Fall, while inNewLandingLag blocks early GALINT; lag frames 2..3 have actionable == 0.
    s_testBody.xluFrames = 29;
    u.ff->statusModule->m_groups = 0;
    fireStatusChange(u, game::kStatusJumpAerial, game::kStatusFall, Situation_Air);
    fireStatusChange(u, game::kStatusFall, game::kStatusLanding, Situation_Ground);
    t = finishAndStep(&ledgeSt, &drillDone);
    CHECK_EQ(1, static_cast<int>(t->cur.actionable));
    CHECK_EQ(0, s_sinkLog.galintCount);
    CHECK(!drillDone);

    for (int lag = 2; lag <= 3; lag++)
    {
        s_testBody.xluFrames = 30 - lag;
        t = finishAndStep(&ledgeSt, &drillDone);
        CHECK_EQ(0, static_cast<int>(t->cur.actionable));
        CHECK(!drillDone);
    }

    // Frame 4 of Landing (0x16): P+ opens ground action groups while still in status 0x16.
    s_testBody.xluFrames = 26;
    u.ff->statusModule->m_groups = 1u << game::kGroupGroundJump;
    t = finishAndStep(&ledgeSt, &drillDone);
    CHECK_EQ(static_cast<int>(game::kStatusLanding), static_cast<int>(t->cur.status));
    CHECK_EQ(1, static_cast<int>(t->cur.actionable));
    CHECK_EQ(1, s_sinkLog.galintCount);
    CHECK_EQ(26, static_cast<int>(s_sinkLog.lastGalint.frame));
    CHECK(drillDone);
    CHECK_EQ(26, static_cast<int>(ledgeSt.last.galint));

    teardownWorld();
}

TEST(galint_waveland, preserves_same_frame_shield_hitlag_and_grounded_wavedash_osd)
{
    TestUnit u = setupWorld();

    // 1. Regression check for tracker.cpp:740-742: fighter enters GuardOn (0x1A)
    // and is immediately hit into GuardDamage (0x1D) with hitlag on the same frame.
    // Must still report actionable = 1 so frame advantage sees the action.
    u.ff->status = game::kStatusLandingAttackAir;
    u.ff->situation->m_kind = Situation_Ground;
    u.ff->statusModule->m_groups = 0;
    finishAndStep(NULL);

    u.ff->stop->m_hitStopRealFrame = 6;
    u.ff->shieldStun = 8;
    fireStatusChange(u, game::kStatusLandingAttackAir, game::kStatusGuardOn, Situation_Ground);
    fireStatusChange(u, game::kStatusGuardOn, game::kStatusGuardDamage, Situation_Ground);
    const game::Tracked* t = finishAndStep(NULL);
    CHECK_EQ(static_cast<int>(game::kStatusGuardDamage), static_cast<int>(t->cur.status));
    CHECK_EQ(6, static_cast<int>(t->cur.hitlag));
    CHECK_EQ(1, static_cast<int>(t->cur.actionable));

    // Clear hitlag/shieldstun.
    u.ff->stop->m_hitStopRealFrame = 0;
    u.ff->shieldStun = 0;
    fireStatusChange(u, game::kStatusGuardDamage, game::kStatusWait, Situation_Ground);
    finishAndStep(NULL);

    // 2. Frame-1 grounded wavedash (JumpSquat -> Jump -> EscapeAir -> LandingFallSpecial):
    // tracker preserves actionable == 1 on frame 1 (fighter chose EscapeAir),
    // drops to 0 on lag frame 2, and kTechWavedash emits Frame 1 cleanly.
    fireStatusChange(u, game::kStatusWait, game::kStatusJumpSquat, Situation_Ground);
    finishAndStep(NULL);

    s_testBody.stickX = 0.96f;
    s_testBody.stickY = -0.28f;
    u.ff->statusModule->m_groups = 0;
    fireStatusChange(u, game::kStatusJumpSquat, game::kStatusJump, Situation_Air);
    fireStatusChange(u, game::kStatusJump, game::kStatusEscapeAir, Situation_Air);
    fireStatusChange(u, game::kStatusEscapeAir, game::kStatusLandingFallSpecial, Situation_Ground);
    t = finishAndStep(NULL);
    CHECK_EQ(static_cast<int>(game::kStatusLandingFallSpecial), static_cast<int>(t->cur.status));
    CHECK_EQ(1, static_cast<int>(t->cur.actionable));
    CHECK_EQ(1, s_sinkLog.wavedashCount);
    CHECK_EQ(1, static_cast<int>(s_sinkLog.lastWavedash.frame));

    t = finishAndStep(NULL);
    CHECK_EQ(0, static_cast<int>(t->cur.actionable));

    teardownWorld();
}

TEST(galint_waveland, damage_fly_frame1_waveland_preserves_actionable_and_breaks_combo)
{
    TestUnit p1 = setupWorld();

    // Add a second fighter (P2 attacker in slot 1) so tracker.cpp attributes hits
    // and techniques.cpp::combo() emits kTechCombo on true 2+ hit combos.
    host::fakes::FakeFighter& ff2 = host::fakes::addFighter();
    ff2.fighter->m_taskId = 502;
    soEventManageModuleImpl* evMod2 = host::mem::make<soEventManageModuleImpl>();
    evMod2->m_manageID = 11;
    ff2.modules->m_eventManageModule = evMod2;
    ff2.modules->m_collisionAttackModule = host::mem::make<soCollisionAttackModuleImpl>();
    soEventManager* evMgr2 = host::mem::make<soEventManager>();
    evMgr2->reset();
    soEventSystem::getInstance()->registerManager(11, evMgr2);
    soStatusEventObserver* fs2 = static_cast<soStatusEventObserver*>(ff2.fighter);
    soAnimCmdEventObserver* fa2 = static_cast<soAnimCmdEventObserver*>(static_cast<StageObject*>(ff2.fighter));
    fs2->m_unitID = 4;
    fs2->addObserver(11, -1);
    fa2->m_unitID = 5;
    fa2->addObserver(11, 0);
    ftEntry* e2 = host::mem::make<ftEntry>();
    e2->m_entryId = 0x20001;
    e2->m_playerNo = 1;
    e2->m_activeInstanceIndex = 0;
    e2->m_instances[0].m_fighter = ff2.fighter;
    e2->m_owner = host::mem::make<ftOwner>();
    g_ftEntryManager->setSlot(1, e2);
    game::trackerStep(true);

    // Hit 1: P2 sends P1 into DamageFly (0x45) with 2 frames of hitstun.
    p1.ff->hitstun = 2;
    p1.ff->statusModule->m_groups = 0;
    fireStatusChange(p1, game::kStatusWait, 0x45, Situation_Air);
    const game::Tracked* t = finishAndStep(NULL);
    CHECK_EQ(1, static_cast<int>(t->cur.hitReceived));
    CHECK_EQ(0, static_cast<int>(t->cur.actionable));
    CHECK_EQ(0, s_sinkLog.comboCount);

    // Frame 2 of hitstun: still unactionable.
    p1.ff->hitstun = 1;
    t = finishAndStep(NULL);
    CHECK_EQ(0, static_cast<int>(t->cur.actionable));

    // Hitstun ends (0): P1 immediately does a frame-1 waveland out of tumble:
    // DamageFly (0x45) -> EscapeAir (0x21) -> LandingFallSpecial (0x19).
    // tracker.cpp MUST report actionable == 1 so combo() marks comboBroken = true.
    p1.ff->hitstun = 0;
    p1.ff->stop->m_hitStopRealFrame = 0;
    fireStatusChange(p1, 0x45, game::kStatusEscapeAir, Situation_Air);
    fireStatusChange(p1, game::kStatusEscapeAir, game::kStatusLandingFallSpecial, Situation_Ground);
    t = finishAndStep(NULL);
    CHECK_EQ(static_cast<int>(game::kStatusLandingFallSpecial), static_cast<int>(t->cur.status));
    CHECK_EQ(0, static_cast<int>(t->cur.airborne));
    CHECK_EQ(1, static_cast<int>(t->cur.actionable));

    // P2 hits P1 again during LandingFallSpecial lag: NOT a true combo because P1
    // was actionable on the waveland frame!
    p1.ff->hitstun = 10;
    fireStatusChange(p1, game::kStatusLandingFallSpecial, game::kStatusDamage, Situation_Ground);
    t = finishAndStep(NULL);
    CHECK_EQ(1, static_cast<int>(t->cur.hitReceived));
    CHECK_EQ(0, static_cast<int>(t->cur.actionable));
    CHECK_EQ(0, s_sinkLog.comboCount);

    // Positive control: a follow-up hit while still in hitstun (actionable == 0)
    // IS a true 2-hit combo and emits kTechCombo.
    p1.ff->hitstun = 10;
    fireStatusChange(p1, game::kStatusDamage, game::kStatusDamage, Situation_Ground);
    t = finishAndStep(NULL);
    CHECK_EQ(1, static_cast<int>(t->cur.hitReceived));
    CHECK_EQ(1, s_sinkLog.comboCount);
    CHECK_EQ(2, static_cast<int>(s_sinkLog.lastCombo.a));

    teardownWorld();
}

TEST(galint_waveland, ledge_core_direct_guard_blocks_stale_actionable_on_landing_entry)
{
    extra::LedgeCoreState st;
    extra::ledgeCoreResetAll(st);

    // Drive drill_ledge_core directly with synthetic inputs where a caller passes
    // actionable = 1 on the same frame EscapeAir enters LandingFallSpecial.
    extra::LedgeFrameInput in;
    memset(&in, 0, sizeof(in));
    in.frame = 1;
    in.status = game::kStatusCliffWait;
    in.prevStatus = game::kStatusCliffCatch;
    in.xluFrames = 31;
    in.ledgeGrabCount = 1;
    in.eventCount = 1;
    in.events[0].prev = game::kStatusCliffCatch;
    in.events[0].status = game::kStatusCliffWait;
    CHECK(!extra::ledgeCoreStep(st, in));

    memset(&in, 0, sizeof(in));
    in.frame = 2;
    in.status = game::kStatusFall;
    in.prevStatus = game::kStatusCliffWait;
    in.airborne = 1;
    in.xluFrames = 30;
    in.eventCount = 1;
    in.events[0].prev = game::kStatusCliffWait;
    in.events[0].status = game::kStatusFall;
    CHECK(!extra::ledgeCoreStep(st, in));

    memset(&in, 0, sizeof(in));
    in.frame = 3;
    in.status = game::kStatusLandingFallSpecial;
    in.prevStatus = game::kStatusFall;
    in.airborne = 0;
    in.actionable = 1; // Stale airborne actionable flag!
    in.xluFrames = 29;
    in.eventCount = 2;
    in.events[0].prev = game::kStatusFall;
    in.events[0].status = game::kStatusEscapeAir;
    in.events[1].prev = game::kStatusEscapeAir;
    in.events[1].status = game::kStatusLandingFallSpecial;
    CHECK(!extra::ledgeCoreStep(st, in));
    CHECK_EQ(1, static_cast<int>(st.landingLagFrames));

    for (s32 f = 4; f <= 12; f++)
    {
        memset(&in, 0, sizeof(in));
        in.frame = f;
        in.status = game::kStatusLandingFallSpecial;
        in.prevStatus = game::kStatusLandingFallSpecial;
        in.xluFrames = 32 - f;
        CHECK(!extra::ledgeCoreStep(st, in));
    }

    memset(&in, 0, sizeof(in));
    in.frame = 13;
    in.status = 0x00;
    in.prevStatus = game::kStatusLandingFallSpecial;
    in.actionable = 1;
    in.xluFrames = 19;
    in.eventCount = 1;
    in.events[0].prev = game::kStatusLandingFallSpecial;
    in.events[0].status = 0x00;
    CHECK(extra::ledgeCoreStep(st, in));
    CHECK_EQ(19, static_cast<int>(st.last.galint));
    CHECK_EQ(10, static_cast<int>(st.last.landingLagFrames));
}

TEST(galint_waveland, auto_lcancel_rule_emits_auto_and_manual_takes_priority)
{
    TestUnit u = setupWorld();

    // Enable P+ Auto L-Cancel rule bit (g_GameGlobal->m_modeMelee + 0xE5 bit 0x01).
    g_GameGlobal->m_modeMelee->raw[0xE5] |= 0x01u;

    // 1. Aerial landing with e.lCancel == 0 under Auto L-Cancel rule:
    //    emits kLCancelAuto and still sets missedLCancel == true so players practicing
    //    with ALC on still get missed L-cancel overlay/flash feedback.
    game::g_testWorkLCancel = 0;
    s_testBody.lCancel = 0;
    fireStatusChange(u, game::kStatusFall, game::kStatusAttackAirFirst, Situation_Air);
    finishAndStep(NULL);
    fireStatusChange(u, game::kStatusAttackAirFirst, game::kStatusLandingAttackAir, Situation_Ground);
    finishAndStep(NULL);
    CHECK_EQ(1, s_sinkLog.lCancelCount);
    CHECK_EQ(static_cast<int>(game::kLCancelAuto), static_cast<int>(s_sinkLog.lastLCancel.flag));
    CHECK_EQ(0, static_cast<int>(s_sinkLog.lastLCancel.a));
    CHECK_EQ(1, static_cast<int>(s_sinkLog.lastLCancel.b));
    const game::TechniqueState* ts = game::galint_techniqueState(0);
    REQUIRE(ts != NULL);
    CHECK(ts->missedLCancel);

    // 2. Manual L-cancel hit (lCancel == 5 -> frame 8 - 5 = 3) takes priority over Auto L-Cancel rule.
    fireStatusChange(u, game::kStatusLandingAttackAir, game::kStatusAttackAirFirst, Situation_Air);
    s_testBody.lCancel = 7;
    finishAndStep(NULL);
    game::g_testWorkLCancel = 5;
    s_testBody.lCancel = 5;
    fireStatusChange(u, game::kStatusAttackAirFirst, game::kStatusLandingAttackAir, Situation_Ground);
    finishAndStep(NULL);
    CHECK_EQ(2, s_sinkLog.lCancelCount);
    CHECK_EQ(static_cast<int>(game::kLCancelHit), static_cast<int>(s_sinkLog.lastLCancel.flag));
    CHECK_EQ(3, static_cast<int>(s_sinkLog.lastLCancel.frame));
    CHECK_EQ(1, static_cast<int>(s_sinkLog.lastLCancel.a));
    CHECK_EQ(2, static_cast<int>(s_sinkLog.lastLCancel.b));
    ts = game::galint_techniqueState(0);
    REQUIRE(ts != NULL);
    CHECK(!ts->missedLCancel);

    // 3. With Auto L-Cancel rule OFF and e.lCancel == 0: reports kLCancelMissed and missedLCancel == true.
    g_GameGlobal->m_modeMelee->raw[0xE5] &= static_cast<u8>(~0x01u);
    game::g_testWorkLCancel = 0;
    s_testBody.lCancel = 0;
    fireStatusChange(u, game::kStatusLandingAttackAir, game::kStatusAttackAirFirst, Situation_Air);
    finishAndStep(NULL);
    fireStatusChange(u, game::kStatusAttackAirFirst, game::kStatusLandingAttackAir, Situation_Ground);
    finishAndStep(NULL);
    CHECK_EQ(3, s_sinkLog.lCancelCount);
    CHECK_EQ(static_cast<int>(game::kLCancelMissed), static_cast<int>(s_sinkLog.lastLCancel.flag));
    ts = game::galint_techniqueState(0);
    REQUIRE(ts != NULL);
    CHECK(ts->missedLCancel);

    teardownWorld();
}

TEST(galint_waveland, wavedash_rejects_platform_waveland_high_air_and_upward_angle)
{
    TestUnit u = setupWorld();

    // 1. Platform waveland: takeoff at y=0, land on platform at y=27.2 (|dy| >= 3.0) -> rejected.
    s_testBody.y = 0.0f;
    s_testBody.stickX = 0.9f;
    s_testBody.stickY = -0.3f;
    fireStatusChange(u, game::kStatusWait, game::kStatusJumpSquat, Situation_Ground);
    finishAndStep(NULL);
    fireStatusChange(u, game::kStatusJumpSquat, game::kStatusJump, Situation_Air);
    finishAndStep(NULL);
    finishAndStep(NULL);
    fireStatusChange(u, game::kStatusJump, game::kStatusEscapeAir, Situation_Air);
    finishAndStep(NULL);
    s_testBody.y = 27.2f;
    fireStatusChange(u, game::kStatusEscapeAir, game::kStatusLandingFallSpecial, Situation_Ground);
    finishAndStep(NULL);
    CHECK_EQ(0, s_sinkLog.wavedashCount);

    // 2. High-air airdodge (> 10 air frames before airdodge) landing at y=0 -> rejected.
    s_testBody.y = 0.0f;
    s_testBody.stickX = 0.9f;
    s_testBody.stickY = -0.4f;
    fireStatusChange(u, game::kStatusLandingFallSpecial, game::kStatusJumpSquat, Situation_Ground);
    finishAndStep(NULL);
    fireStatusChange(u, game::kStatusJumpSquat, game::kStatusJump, Situation_Air);
    finishAndStep(NULL);
    for (int f = 0; f < 11; f++)
    {
        finishAndStep(NULL);
    }
    fireStatusChange(u, game::kStatusJump, game::kStatusEscapeAir, Situation_Air);
    finishAndStep(NULL);
    fireStatusChange(u, game::kStatusEscapeAir, game::kStatusLandingFallSpecial, Situation_Ground);
    finishAndStep(NULL);
    CHECK_EQ(0, s_sinkLog.wavedashCount);

    // 3. Upward stick angle (stickY > 0.0) on frame-1 airdodge -> rejected.
    s_testBody.y = 0.0f;
    fireStatusChange(u, game::kStatusLandingFallSpecial, game::kStatusJumpSquat, Situation_Ground);
    finishAndStep(NULL);
    s_testBody.stickX = 0.8f;
    s_testBody.stickY = 0.5f;
    fireStatusChange(u, game::kStatusJumpSquat, game::kStatusJump, Situation_Air);
    fireStatusChange(u, game::kStatusJump, game::kStatusEscapeAir, Situation_Air);
    fireStatusChange(u, game::kStatusEscapeAir, game::kStatusLandingFallSpecial, Situation_Ground);
    finishAndStep(NULL);
    CHECK_EQ(0, s_sinkLog.wavedashCount);

    // 4. Positive control: grounded wavedash (|dy| < 3.0, <= 10f, stickY <= 0.0) emits cleanly.
    s_testBody.y = 0.0f;
    fireStatusChange(u, game::kStatusLandingFallSpecial, game::kStatusJumpSquat, Situation_Ground);
    finishAndStep(NULL);
    s_testBody.stickX = 0.96f;
    s_testBody.stickY = -0.28f;
    s_testBody.y = 0.5f;
    fireStatusChange(u, game::kStatusJumpSquat, game::kStatusJump, Situation_Air);
    fireStatusChange(u, game::kStatusJump, game::kStatusEscapeAir, Situation_Air);
    fireStatusChange(u, game::kStatusEscapeAir, game::kStatusLandingFallSpecial, Situation_Ground);
    finishAndStep(NULL);
    CHECK_EQ(1, s_sinkLog.wavedashCount);
    CHECK_EQ(1, static_cast<int>(s_sinkLog.lastWavedash.frame));

    teardownWorld();
}

TEST(galint_waveland, combo_continues_through_vulnerable_states_and_emits_finish_on_break)
{
    TestUnit p1 = setupWorld();
    TestUnit p2 = addSecondUnit();

    // Baseline frame at 0%.
    s_testDamage[0] = 0.0f;
    finishAndStep(NULL);

    // Hit 1: P2 sends P1 into DamageFly (0x45), 10%.
    s_testDamage[0] = 10.0f;
    p1.ff->hitstun = 10;
    p1.ff->statusModule->m_groups = 0;
    fireStatusChange(p1, game::kStatusWait, 0x45, Situation_Air);
    finishAndStep(NULL);
    CHECK_EQ(0, s_sinkLog.comboCount);
    CHECK_EQ(1, game::galint_comboDisplayCount(1));

    // Missed tech (Down 0x4A -> DownWait 0x4D), even with ground action groups
    // enabled (actionable == 1) and hitstun == 0: combo continues without breaking.
    p1.ff->hitstun = 0;
    p1.ff->statusModule->m_groups = 0;
    fireStatusChange(p1, 0x45, 0x4A, Situation_Ground);
    finishAndStep(NULL);
    p1.ff->statusModule->m_groups = 1u << game::kGroupGroundAttack;
    fireStatusChange(p1, 0x4A, 0x4D, Situation_Ground);
    const game::Tracked* t = finishAndStep(NULL);
    CHECK_EQ(1, static_cast<int>(t->cur.actionable));
    CHECK_EQ(0, s_sinkLog.comboCount);

    // Hit 2: DownDamage (0x54) -> DamageFly (0x45), 20% -> live 2-hit combo.
    s_testDamage[0] = 20.0f;
    p1.ff->hitstun = 12;
    p1.ff->statusModule->m_groups = 0;
    fireStatusChange(p1, 0x4D, game::kStatusDownDamage, Situation_Ground);
    fireStatusChange(p1, game::kStatusDownDamage, 0x45, Situation_Air);
    finishAndStep(NULL);
    CHECK_EQ(1, s_sinkLog.comboCount);
    CHECK_EQ(0, static_cast<int>(s_sinkLog.lastCombo.flag));
    CHECK_EQ(2, static_cast<int>(s_sinkLog.lastCombo.a));
    CHECK_EQ(20, static_cast<int>(s_sinkLog.lastCombo.b));
    CHECK_EQ(1, static_cast<int>(s_sinkLog.lastCombo.player));
    CHECK_EQ(2, game::galint_comboDisplayCount(1));

    // Tech roll (PassiveFb 0x61) and slow getup (DownStand 0x51) stay vulnerable.
    p1.ff->hitstun = 0;
    p1.ff->statusModule->m_groups = 1u << game::kGroupGroundAttack;
    fireStatusChange(p1, 0x45, 0x61, Situation_Ground);
    finishAndStep(NULL);
    CHECK_EQ(1, s_sinkLog.comboCount);
    fireStatusChange(p1, 0x61, 0x51, Situation_Ground);
    finishAndStep(NULL);
    CHECK_EQ(1, s_sinkLog.comboCount);

    // Grab -> pummel -> throw inside active combo: pummel adds damage without
    // incrementing hit count; throw launch increments to 3 hits with total %.
    p1.ff->statusModule->m_groups = 0;
    fireStatusChange(p1, 0x51, 0x3D, Situation_Ground); // CapturePulled
    finishAndStep(NULL);
    s_testDamage[0] = 23.0f;
    fireStatusChange(p2, game::kStatusWait, 0x3A, Situation_Ground); // Catch_Attack
    fireStatusChange(p1, 0x3D, 0x3F, Situation_Ground);              // CaptureDamage
    finishAndStep(NULL);
    CHECK_EQ(2, game::galint_comboDisplayCount(1));
    CHECK_EQ(1, s_sinkLog.comboCount);

    fireStatusChange(p2, 0x3A, game::kStatusThrow, Situation_Ground);
    fireStatusChange(p1, 0x3F, 0x42, Situation_Ground); // CaptureThrown
    finishAndStep(NULL);
    CHECK_EQ(1, s_sinkLog.comboCount);

    s_testDamage[0] = 31.0f;
    p1.ff->hitstun = 14;
    fireStatusChange(p1, 0x42, 0x45, Situation_Air); // DamageFly from throw
    finishAndStep(NULL);
    CHECK_EQ(2, s_sinkLog.comboCount);
    CHECK_EQ(0, static_cast<int>(s_sinkLog.lastCombo.flag));
    CHECK_EQ(3, static_cast<int>(s_sinkLog.lastCombo.a));
    CHECK_EQ(31, static_cast<int>(s_sinkLog.lastCombo.b));
    CHECK_EQ(3, game::galint_comboDisplayCount(1));

    // Defender escapes to Wait (actionable outside vulnerable states): emits
    // exactly one final kTechCombo with flag == 1, and holds comboDisplay at 3.
    p1.ff->hitstun = 0;
    fireStatusChange(p1, 0x45, game::kStatusWait, Situation_Ground);
    finishAndStep(NULL);
    CHECK_EQ(3, s_sinkLog.comboCount);
    CHECK_EQ(1, static_cast<int>(s_sinkLog.lastCombo.flag));
    CHECK_EQ(3, static_cast<int>(s_sinkLog.lastCombo.a));
    CHECK_EQ(31, static_cast<int>(s_sinkLog.lastCombo.b));
    CHECK_EQ(3, game::galint_comboDisplayCount(1));

    // Staying in Wait must not re-emit finished combo.
    finishAndStep(NULL);
    CHECK_EQ(3, s_sinkLog.comboCount);

    // Grab started outside an active combo captures pre-grab damage (31%) so
    // pummels + throw + follow-up damage (57% - 31% = 26%) is preserved, and
    // KO (kStatusDead) emits flag == 1 cleanly.
    fireStatusChange(p2, game::kStatusThrow, game::kStatusCatch, Situation_Ground);
    fireStatusChange(p1, game::kStatusWait, 0x3D, Situation_Ground);
    finishAndStep(NULL);
    s_testDamage[0] = 34.0f;
    fireStatusChange(p1, 0x3D, 0x3F, Situation_Ground);
    finishAndStep(NULL);
    s_testDamage[0] = 37.0f;
    fireStatusChange(p1, 0x3F, 0x3F, Situation_Ground);
    finishAndStep(NULL);
    CHECK_EQ(3, game::galint_comboDisplayCount(1)); // still holds prior 3 until throw connects

    fireStatusChange(p2, game::kStatusCatch, game::kStatusThrow, Situation_Ground);
    fireStatusChange(p1, 0x3F, 0x42, Situation_Ground);
    finishAndStep(NULL);
    s_testDamage[0] = 45.0f;
    p1.ff->hitstun = 15;
    fireStatusChange(p1, 0x42, 0x45, Situation_Air);
    finishAndStep(NULL);
    CHECK_EQ(1, game::galint_comboDisplayCount(1));
    CHECK_EQ(3, s_sinkLog.comboCount);

    s_testDamage[0] = 57.0f;
    p1.ff->hitstun = 20;
    fireStatusChange(p1, 0x45, 0x45, Situation_Air);
    finishAndStep(NULL);
    CHECK_EQ(4, s_sinkLog.comboCount);
    CHECK_EQ(0, static_cast<int>(s_sinkLog.lastCombo.flag));
    CHECK_EQ(2, static_cast<int>(s_sinkLog.lastCombo.a));
    CHECK_EQ(26, static_cast<int>(s_sinkLog.lastCombo.b));
    CHECK_EQ(2, game::galint_comboDisplayCount(1));

    // Defender dies (kStatusDead 0xBD): breaks active combo with flag == 1 and holds display.
    fireStatusChange(p1, 0x45, game::kStatusDead, Situation_Air);
    finishAndStep(NULL);
    CHECK_EQ(5, s_sinkLog.comboCount);
    CHECK_EQ(1, static_cast<int>(s_sinkLog.lastCombo.flag));
    CHECK_EQ(2, static_cast<int>(s_sinkLog.lastCombo.a));
    CHECK_EQ(26, static_cast<int>(s_sinkLog.lastCombo.b));
    CHECK_EQ(2, game::galint_comboDisplayCount(1));

    teardownWorld();
}

TEST(galint_waveland, combo_dedups_multihit_move_and_counts_distinct_motions_and_recasts)
{
    TestUnit p1 = setupWorld();
    TestUnit p2 = addSecondUnit();
    soCollisionAttackModuleImpl* p2Atk =
        static_cast<soCollisionAttackModuleImpl*>(p2.ff->modules->m_collisionAttackModule);

    s_testDamage[0] = 0.0f;
    finishAndStep(NULL);

    // Multi-hit AttackAir (same status, statusStart, motionKind = 0x45) with
    // attackActive = 1 (kByInflict): 3 hits of one aerial stay at hit count 1
    // while accumulating total damage to 12%.
    s_testP2Body.motionKind = 0x45;
    p2Atk->m_isInflict = 1;
    fireStatusChange(p2, game::kStatusJump, game::kStatusAttackAirFirst, Situation_Air);
    s_testDamage[0] = 4.0f;
    p1.ff->hitstun = 10;
    p1.ff->statusModule->m_groups = 0;
    fireStatusChange(p1, game::kStatusWait, game::kStatusDamage, Situation_Ground);
    const game::Tracked* t = finishAndStep(NULL);
    CHECK_EQ(static_cast<int>(game::kByInflict), static_cast<int>(t->lastReceived.how));
    CHECK_EQ(0, s_sinkLog.comboCount);
    CHECK_EQ(1, game::galint_comboDisplayCount(1));

    p2Atk->m_isInflict = 1;
    s_testDamage[0] = 8.0f;
    p1.ff->hitstun = 10;
    fireStatusChange(p1, game::kStatusDamage, game::kStatusDamage, Situation_Ground);
    finishAndStep(NULL);
    CHECK_EQ(0, s_sinkLog.comboCount);
    CHECK_EQ(1, game::galint_comboDisplayCount(1));

    p2Atk->m_isInflict = 1;
    s_testDamage[0] = 12.0f;
    p1.ff->hitstun = 12;
    fireStatusChange(p1, game::kStatusDamage, game::kStatusDamage, Situation_Ground);
    finishAndStep(NULL);
    CHECK_EQ(0, s_sinkLog.comboCount);
    CHECK_EQ(1, game::galint_comboDisplayCount(1));

    // Recasting a new aerial (statusStart changes) increments hit count to 2;
    // a 2nd multi-hit of that aerial stays at 2 hits while updating total damage to 25%.
    p2Atk->m_isInflict = 0;
    fireStatusChange(p2, game::kStatusAttackAirFirst, game::kStatusLanding, Situation_Ground);
    p1.ff->hitstun = 11;
    finishAndStep(NULL);

    p2Atk->m_isInflict = 1;
    s_testP2Body.motionKind = 0x45;
    fireStatusChange(p2, game::kStatusLanding, game::kStatusAttackAirFirst, Situation_Air);
    s_testDamage[0] = 18.0f;
    p1.ff->hitstun = 14;
    fireStatusChange(p1, game::kStatusDamage, game::kStatusDamage, Situation_Ground);
    finishAndStep(NULL);
    CHECK_EQ(1, s_sinkLog.comboCount);
    CHECK_EQ(0, static_cast<int>(s_sinkLog.lastCombo.flag));
    CHECK_EQ(2, static_cast<int>(s_sinkLog.lastCombo.a));
    CHECK_EQ(18, static_cast<int>(s_sinkLog.lastCombo.b));
    CHECK_EQ(2, game::galint_comboDisplayCount(1));

    p2Atk->m_isInflict = 1;
    s_testDamage[0] = 25.0f;
    p1.ff->hitstun = 14;
    fireStatusChange(p1, game::kStatusDamage, game::kStatusDamage, Situation_Ground);
    finishAndStep(NULL);
    CHECK_EQ(2, s_sinkLog.comboCount);
    CHECK_EQ(0, static_cast<int>(s_sinkLog.lastCombo.flag));
    CHECK_EQ(2, static_cast<int>(s_sinkLog.lastCombo.a));
    CHECK_EQ(25, static_cast<int>(s_sinkLog.lastCombo.b));
    CHECK_EQ(2, game::galint_comboDisplayCount(1));

    // Distinct motionKind within the same Attack status & statusStart (jab 1 -> jab 2)
    // increments hit count (also verifying two-pass fresh attacker body read from slot 1).
    p2Atk->m_isInflict = 1;
    s_testP2Body.motionKind = 0x2A;
    fireStatusChange(p2, game::kStatusAttackAirFirst, game::kStatusAttack, Situation_Ground);
    s_testDamage[0] = 28.0f;
    p1.ff->hitstun = 10;
    fireStatusChange(p1, game::kStatusDamage, game::kStatusDamage, Situation_Ground);
    finishAndStep(NULL);
    CHECK_EQ(3, s_sinkLog.comboCount);
    CHECK_EQ(3, static_cast<int>(s_sinkLog.lastCombo.a));
    CHECK_EQ(28, static_cast<int>(s_sinkLog.lastCombo.b));
    CHECK_EQ(3, game::galint_comboDisplayCount(1));

    p2Atk->m_isInflict = 1;
    s_testP2Body.motionKind = 0x2B;
    s_testDamage[0] = 32.0f;
    p1.ff->hitstun = 10;
    fireStatusChange(p1, game::kStatusDamage, game::kStatusDamage, Situation_Ground);
    finishAndStep(NULL);
    CHECK_EQ(4, s_sinkLog.comboCount);
    CHECK_EQ(4, static_cast<int>(s_sinkLog.lastCombo.a));
    CHECK_EQ(32, static_cast<int>(s_sinkLog.lastCombo.b));
    CHECK_EQ(4, game::galint_comboDisplayCount(1));

    teardownWorld();
}

TEST(galint_waveland, combo_display_count_holds_resets_on_new_combo_and_clears_on_reset)
{
    TestUnit p1 = setupWorld();
    addSecondUnit();

    CHECK_EQ(0, game::galint_comboDisplayCount(-1));
    CHECK_EQ(0, game::galint_comboDisplayCount(0));
    CHECK_EQ(0, game::galint_comboDisplayCount(1));
    CHECK_EQ(0, game::galint_comboDisplayCount(4));

    s_testDamage[0] = 0.0f;
    finishAndStep(NULL);

    // Build a 3-hit combo: display updates from hit 1 -> 2 -> 3.
    p1.ff->statusModule->m_groups = 0;
    for (int h = 1; h <= 3; h++)
    {
        s_testDamage[0] = static_cast<float>(h * 7);
        p1.ff->hitstun = 12;
        fireStatusChange(p1, h == 1 ? game::kStatusWait : game::kStatusDamage, game::kStatusDamage, Situation_Ground);
        finishAndStep(NULL);
        CHECK_EQ(h, game::galint_comboDisplayCount(1));
    }

    // Combo drops: display holds 3.
    p1.ff->hitstun = 0;
    fireStatusChange(p1, game::kStatusDamage, game::kStatusWait, Situation_Ground);
    finishAndStep(NULL);
    CHECK_EQ(3, game::galint_comboDisplayCount(1));

    // Next combo's first hit resets display to 1, then increments to 2.
    s_testDamage[0] = 30.0f;
    p1.ff->hitstun = 12;
    fireStatusChange(p1, game::kStatusWait, game::kStatusDamage, Situation_Ground);
    finishAndStep(NULL);
    CHECK_EQ(1, game::galint_comboDisplayCount(1));

    s_testDamage[0] = 38.0f;
    p1.ff->hitstun = 12;
    fireStatusChange(p1, game::kStatusDamage, game::kStatusDamage, Situation_Ground);
    finishAndStep(NULL);
    CHECK_EQ(2, game::galint_comboDisplayCount(1));

    // resetComboDisplay() zeroes held display AND breaks active combo tracking.
    game::galint_resetComboDisplay();
    CHECK_EQ(0, game::galint_comboDisplayCount(1));

    s_testDamage[0] = 45.0f;
    p1.ff->hitstun = 12;
    fireStatusChange(p1, game::kStatusDamage, game::kStatusDamage, Situation_Ground);
    finishAndStep(NULL);
    CHECK_EQ(1, game::galint_comboDisplayCount(1));

    // techniquesReset() also clears held combo display to 0.
    game::galint_techniquesReset(recordTechnique);
    CHECK_EQ(0, game::galint_comboDisplayCount(1));

    teardownWorld();
}

TEST(galint_waveland, honest_true_vs_string_45f_combo_tracking_and_cutoffs)
{
    TestUnit p1 = setupWorld();
    TestUnit p2 = addSecondUnit();

    s_testDamage[0] = 0.0f;
    finishAndStep(NULL);

    // 1. Footstool TreadFall (0x71) remains combo-vulnerable in strict True mode.
    game::galint_setComboStringMode(false);
    p1.ff->statusModule->m_groups = 0;
    s_testDamage[0] = 10.0f;
    p1.ff->hitstun = 6;
    fireStatusChange(p1, game::kStatusWait, game::kStatusDamage, Situation_Ground);
    finishAndStep(NULL);

    p1.ff->hitstun = 0;
    p1.ff->statusModule->m_groups = 1u << game::kGroupAirAttack;
    fireStatusChange(p1, game::kStatusDamage, game::kStatusTreadFall, Situation_Air);
    finishAndStep(NULL);
    CHECK_EQ(0, s_sinkLog.comboCount);

    s_testDamage[0] = 22.0f;
    p1.ff->hitstun = 10;
    p1.ff->statusModule->m_groups = 0;
    fireStatusChange(p1, game::kStatusTreadFall, game::kStatusDamageAir, Situation_Air);
    finishAndStep(NULL);
    CHECK_EQ(1, s_sinkLog.comboCount);
    CHECK_EQ(static_cast<int>(game::kComboFlagLive), static_cast<int>(s_sinkLog.lastCombo.flag));
    CHECK_EQ(2, static_cast<int>(s_sinkLog.lastCombo.a));

    // Break cleanly.
    p1.ff->hitstun = 0;
    fireStatusChange(p1, game::kStatusDamageAir, game::kStatusWait, Situation_Ground);
    finishAndStep(NULL);
    CHECK_EQ(2, s_sinkLog.comboCount);
    CHECK_EQ(static_cast<int>(game::kComboFlagEnded), static_cast<int>(s_sinkLog.lastCombo.flag));

    // 2. String (45f) mode: True hits stay unmarked; +8f gap marks kComboFlagString with frame==8!
    game::galint_setComboStringMode(true);
    s_testDamage[0] = 30.0f;
    p1.ff->hitstun = 8;
    p1.ff->statusModule->m_groups = 0;
    fireStatusChange(p1, game::kStatusWait, game::kStatusDamage, Situation_Ground);
    finishAndStep(NULL);
    CHECK_EQ(1, game::galint_comboDisplayCount(1));

    // Defender becomes actionable in Wait for 8 frames (within 45f window).
    p1.ff->hitstun = 0;
    p1.ff->statusModule->m_groups = 1u << game::kGroupGroundAttack;
    fireStatusChange(p1, game::kStatusDamage, game::kStatusWait, Situation_Ground);
    for (int f = 0; f < 8; f++)
    {
        finishAndStep(NULL);
    }
    // Hit 2 bridges the 8f gap -> emitted with kComboFlagString and frame == 8!
    s_testDamage[0] = 44.0f;
    p1.ff->hitstun = 10;
    p1.ff->statusModule->m_groups = 0;
    fireStatusChange(p1, game::kStatusWait, game::kStatusDamage, Situation_Ground);
    finishAndStep(NULL);
    CHECK_EQ(3, s_sinkLog.comboCount);
    CHECK_EQ(static_cast<int>(game::kComboFlagString), static_cast<int>(s_sinkLog.lastCombo.flag));
    CHECK_EQ(8, static_cast<int>(s_sinkLog.lastCombo.frame));
    CHECK_EQ(2, static_cast<int>(s_sinkLog.lastCombo.a));
    CHECK_EQ(22, static_cast<int>(s_sinkLog.lastCombo.b));
    CHECK_EQ(2, game::galint_comboDisplayCount(1));

    // Defender blocks a hit on shield -> cuts off string immediately!
    p1.ff->hitstun = 0;
    p1.ff->shieldStun = 6;
    p1.ff->statusModule->m_groups = 0;
    fireStatusChange(p1, game::kStatusDamage, game::kStatusGuardDamage, Situation_Ground);
    finishAndStep(NULL);
    CHECK_EQ(4, s_sinkLog.comboCount);
    CHECK_EQ(static_cast<int>(game::kComboFlagEnded | game::kComboFlagString),
             static_cast<int>(s_sinkLog.lastCombo.flag));
    CHECK_EQ(8, static_cast<int>(s_sinkLog.lastCombo.frame));

    // 3. Gap exceeding 45f breaks the string cleanly (and True 2-hit with no follow-up stays True!).
    p1.ff->shieldStun = 0;
    s_testDamage[0] = 50.0f;
    p1.ff->hitstun = 8;
    fireStatusChange(p1, game::kStatusGuardDamage, game::kStatusDamage, Situation_Ground);
    finishAndStep(NULL);
    s_testDamage[0] = 60.0f;
    p1.ff->hitstun = 8;
    fireStatusChange(p1, game::kStatusDamage, game::kStatusDamage, Situation_Ground);
    finishAndStep(NULL);
    CHECK_EQ(5, s_sinkLog.comboCount);
    CHECK_EQ(static_cast<int>(game::kComboFlagLive), static_cast<int>(s_sinkLog.lastCombo.flag));

    // 45 actionable frames: still open; 46th frame breaks as a True combo (NOT falsely String!).
    p1.ff->hitstun = 0;
    p1.ff->statusModule->m_groups = 1u << game::kGroupGroundAttack;
    fireStatusChange(p1, game::kStatusDamage, game::kStatusWait, Situation_Ground);
    for (int f = 0; f < 45; f++)
    {
        finishAndStep(NULL);
        CHECK_EQ(5, s_sinkLog.comboCount);
    }
    finishAndStep(NULL);
    CHECK_EQ(6, s_sinkLog.comboCount);
    CHECK_EQ(static_cast<int>(game::kComboFlagEnded), static_cast<int>(s_sinkLog.lastCombo.flag));
    CHECK_EQ(static_cast<int>(game::kNoValue), static_cast<int>(s_sinkLog.lastCombo.frame));

    // 4. Defender landing a counter-hit cuts off an open string immediately.
    s_testDamage[0] = 70.0f;
    p1.ff->hitstun = 6;
    p1.ff->statusModule->m_groups = 0;
    fireStatusChange(p1, game::kStatusWait, game::kStatusDamage, Situation_Ground);
    finishAndStep(NULL);
    p1.ff->hitstun = 0;
    p1.ff->statusModule->m_groups = 1u << game::kGroupGroundAttack;
    fireStatusChange(p1, game::kStatusDamage, game::kStatusWait, Situation_Ground);
    finishAndStep(NULL); // 1f gap
    s_testDamage[0] = 80.0f;
    p1.ff->hitstun = 6;
    p1.ff->statusModule->m_groups = 0;
    fireStatusChange(p1, game::kStatusWait, game::kStatusDamage, Situation_Ground);
    finishAndStep(NULL); // live 2-hit String (+1f)
    CHECK_EQ(7, s_sinkLog.comboCount);
    CHECK_EQ(static_cast<int>(game::kComboFlagString), static_cast<int>(s_sinkLog.lastCombo.flag));
    // P1 escapes and hits P2!
    p1.ff->hitstun = 0;
    p2.ff->hitstun = 10;
    fireStatusChange(p1, game::kStatusDamage, game::kStatusAttack, Situation_Ground);
    fireStatusChange(p2, game::kStatusWait, game::kStatusDamage, Situation_Ground);
    finishAndStep(NULL);
    CHECK_EQ(8, s_sinkLog.comboCount);
    CHECK_EQ(static_cast<int>(game::kComboFlagEnded | game::kComboFlagString),
             static_cast<int>(s_sinkLog.lastCombo.flag));

    game::galint_setComboStringMode(false);
    teardownWorld();
}

TEST(galint_waveland, no_xlu_6th_grab_clears_stale_last_intangible_and_blocks_s16_wrap)
{
    TestUnit u = setupWorld();
    extra::LedgeCoreState ledgeSt;
    extra::ledgeCoreResetAll(ledgeSt);

    // Earlier frame had XLU (e.g., grab #1 or respawn), recording lastIntangible at an early frame.
    s_testBody.xluFrames = 20;
    u.ff->status = game::kStatusWait;
    u.ff->situation->m_kind = Situation_Ground;
    u.ff->statusModule->m_groups = 1u << 2;
    finishAndStep(&ledgeSt);

    // Advance past 32,768 frames (~9.1 min) with no XLU so -(f - staleLastIntangible) would wrap s16 positive!
    s_testBody.xluFrames = 0;
    for (int f = 0; f < 33000; f++)
    {
        game::trackerStepRuns(true);
        game::trackerHandOver();
        game::trackerStep(true);
    }

    // 6th ledge grab (grab limit exceeded): CliffCatch -> CliffWait -> drop -> jump -> airdodge -> land -> actionable.
    s_testLedgeGrabs = 6;
    u.ff->statusModule->m_groups = 0;
    fireStatusChange(u, game::kStatusFall, game::kStatusCliffCatch, Situation_Cliff);
    finishAndStep(&ledgeSt);
    fireStatusChange(u, game::kStatusCliffCatch, game::kStatusCliffWait, Situation_Cliff);
    finishAndStep(&ledgeSt);
    fireStatusChange(u, game::kStatusCliffWait, game::kStatusFall, Situation_Air);
    finishAndStep(&ledgeSt);
    fireStatusChange(u, game::kStatusFall, game::kStatusJumpAerial, Situation_Air);
    finishAndStep(&ledgeSt);
    fireStatusChange(u, game::kStatusJumpAerial, game::kStatusEscapeAir, Situation_Air);
    finishAndStep(&ledgeSt);
    fireStatusChange(u, game::kStatusEscapeAir, game::kStatusLandingFallSpecial, Situation_Ground);
    finishAndStep(&ledgeSt);

    bool ledgeDone = false;
    u.ff->statusModule->m_groups = 1u << 2;
    fireStatusChange(u, game::kStatusLandingFallSpecial, game::kStatusWait, Situation_Ground);
    finishAndStep(&ledgeSt, &ledgeDone);

    CHECK_EQ(1, s_sinkLog.galintCount);
    CHECK(ledgeDone);
    const game::Ledgedash& ld = galint_lastLedgedash();
    CHECK_EQ(1, static_cast<int>(ld.noXlu));
    CHECK_EQ(0, static_cast<int>(ld.galint));
    CHECK_EQ(0, s_sinkLog.lastGalint.frame);
    CHECK_EQ(1, static_cast<int>(ledgeSt.last.noXlu));
    CHECK_EQ(0, static_cast<int>(ledgeSt.last.galint));

    // Also test a long-delayed vulnerable landing after a valid grab #1 (hangXlu == 1) with > 32,768 frames elapsed
    // never wraps s16 positive (clamped negative in [-9999, 9999]).
    s_sinkLog.galintCount = 0;
    s_testLedgeGrabs = 1;
    s_testBody.xluFrames = 10;
    u.ff->statusModule->m_groups = 0;
    fireStatusChange(u, game::kStatusFall, game::kStatusCliffCatch, Situation_Cliff);
    finishAndStep(&ledgeSt);
    fireStatusChange(u, game::kStatusCliffCatch, game::kStatusCliffWait, Situation_Cliff);
    finishAndStep(&ledgeSt);
    // Hang on ledge for 33,000 frames after XLU ends (e.g., edge-case long hang) then ledgedash.
    s_testBody.xluFrames = 0;
    for (int f = 0; f < 33000; f++)
    {
        game::trackerStepRuns(true);
        game::trackerHandOver();
        game::trackerStep(true);
    }
    fireStatusChange(u, game::kStatusCliffWait, game::kStatusFall, Situation_Air);
    finishAndStep(&ledgeSt);
    fireStatusChange(u, game::kStatusFall, game::kStatusEscapeAir, Situation_Air);
    finishAndStep(&ledgeSt);
    fireStatusChange(u, game::kStatusEscapeAir, game::kStatusLandingFallSpecial, Situation_Ground);
    finishAndStep(&ledgeSt);
    ledgeDone = false;
    u.ff->statusModule->m_groups = 1u << 2;
    fireStatusChange(u, game::kStatusLandingFallSpecial, game::kStatusWait, Situation_Ground);
    finishAndStep(&ledgeSt, &ledgeDone);

    CHECK_EQ(1, s_sinkLog.galintCount);
    CHECK(ledgeDone);
    const game::Ledgedash& ld2 = galint_lastLedgedash();
    CHECK_EQ(0, static_cast<int>(ld2.noXlu));
    CHECK(ld2.galint < 0);
    CHECK_EQ(-9999, static_cast<int>(ld2.galint));
    CHECK(ledgeSt.last.galint < 0);
    CHECK_EQ(-9999, static_cast<int>(ledgeSt.last.galint));

    teardownWorld();
}

TEST(galint_waveland, tech_osd_bridge_all_five_detectors_invariants)
{
    game::Technique tech;

    // 1. Wavedash bridge: landing frame emits, upward stick / >10f / platform |dy|>=3 rejected.
    {
        extra::WdLandEvent ev;
        memset(&ev, 0, sizeof(ev));
        ev.landed = 1;
        ev.fromJumpSquat = 1;
        ev.shortHop = 1;
        ev.jumpsquatToDodge = 1;
        ev.jumpHoldFrames = 2;
        ev.deltaY = 0.5f;
        ev.stickYAtDodge = -0.28f;
        ev.angleDeg = 16.3f;
        CHECK(extra::wdCoreToOsd(ev, 0, 0, tech));
        CHECK_EQ(static_cast<int>(game::kTechWavedash), static_cast<int>(tech.kind));
        CHECK_EQ(1, static_cast<int>(tech.frame));
        CHECK_EQ(1, static_cast<int>(tech.flag));
        CHECK_EQ(2, static_cast<int>(tech.a));

        ev.stickYAtDodge = 0.1f;
        CHECK(!extra::wdCoreToOsd(ev, 0, 0, tech));
        ev.stickYAtDodge = -0.28f;
        ev.jumpsquatToDodge = 11;
        CHECK(!extra::wdCoreToOsd(ev, 0, 0, tech));
        ev.jumpsquatToDodge = 10;
        ev.deltaY = 3.0f;
        CHECK(!extra::wdCoreToOsd(ev, 0, 0, tech));
    }

    // 2. L-Cancel bridge: early cap at 23 (frame 30/7), very early >23 -> Missed,
    //    landing-frame late -> Missed, post-landing late upgrade (isNewLanding=false) -> no re-emit.
    {
        s16 hits = 0, landings = 0;
        bool missedOverlay = false;
        extra::LcResult r;
        memset(&r, 0, sizeof(r));

        // Early at cap boundary: earlyFrames = 23 -> frame 30/7.
        r.outcome = extra::kLcMissEarly;
        r.earlyFrames = 23;
        CHECK(extra::lcCoreToOsd(r, true, 1, 1, hits, landings, missedOverlay, tech));
        CHECK_EQ(30, static_cast<int>(tech.frame));
        CHECK_EQ(static_cast<int>(game::kLCancelMissed), static_cast<int>(tech.flag));
        CHECK(missedOverlay);
        CHECK_EQ(0, static_cast<int>(hits));
        CHECK_EQ(1, static_cast<int>(landings));

        // Very early past cap: earlyFrames = 24 -> kNoValue ("Missed").
        r.earlyFrames = 24;
        CHECK(extra::lcCoreToOsd(r, true, 1, 1, hits, landings, missedOverlay, tech));
        CHECK_EQ(static_cast<int>(game::kNoValue), static_cast<int>(tech.frame));
        CHECK(missedOverlay);
        CHECK_EQ(2, static_cast<int>(landings));

        // Landing-frame late press -> Missed.
        r.outcome = extra::kLcMissLate;
        r.lateFrames = 1;
        CHECK(extra::lcCoreToOsd(r, true, 1, 1, hits, landings, missedOverlay, tech));
        CHECK_EQ(static_cast<int>(game::kNoValue), static_cast<int>(tech.frame));
        CHECK(missedOverlay);
        CHECK_EQ(3, static_cast<int>(landings));

        // Post-landing late upgrade (isNewLanding=false) -> MUST NOT re-emit or bump landings!
        CHECK(!extra::lcCoreToOsd(r, false, 1, 1, hits, landings, missedOverlay, tech));
        CHECK_EQ(3, static_cast<int>(landings));

        // Autocancel -> MUST NOT emit.
        r.outcome = extra::kLcAutoCanceled;
        CHECK(!extra::lcCoreToOsd(r, true, 1, 1, hits, landings, missedOverlay, tech));
        CHECK_EQ(3, static_cast<int>(landings));
    }

    // 3. Ledgedash bridge: grab limit warning, CliffWait <= 24 vs > 24, airborne-only GALINT.
    {
        extra::LedgeFrameEvents ev;
        memset(&ev, 0, sizeof(ev));
        ev.grabLimitHit = 1;
        ev.grabCount = 6;
        CHECK(extra::ledgeCliffwaitToOsd(ev, 0, 0, tech));
        CHECK_EQ(static_cast<int>(game::kTechCliffwait), static_cast<int>(tech.kind));
        CHECK_EQ(static_cast<int>(game::kNoValue), static_cast<int>(tech.frame));
        CHECK_EQ(6, static_cast<int>(tech.b));

        memset(&ev, 0, sizeof(ev));
        ev.leftLedge = 1;
        ev.leftOption = 0;
        ev.leaveWaitFrame = 3;
        ev.grabCount = 2;
        CHECK(extra::ledgeCliffwaitToOsd(ev, 0, 0, tech));
        CHECK_EQ(3, static_cast<int>(tech.frame));
        CHECK_EQ(1, static_cast<int>(tech.flag));

        ev.leaveWaitFrame = 25;
        CHECK(!extra::ledgeCliffwaitToOsd(ev, 0, 0, tech));

        extra::LedgeResult lr;
        memset(&lr, 0, sizeof(lr));
        lr.outcome = extra::kLedgeOutcomeOtherGetup;
        ev.finalizedAirborne = 0;
        game::Ledgedash ld;
        CHECK(!extra::ledgeCoreToOsd(lr, ev, 0, 0, ld, tech));
    }

    // 4. Powershield bridge: physical, reflect, buffered, early emitted; kPsMissLate suppressed.
    {
        extra::PsResult pr;
        memset(&pr, 0, sizeof(pr));
        pr.outcome = extra::kPsPhysical;
        pr.windowFrame = 2;
        CHECK(extra::psCoreToOsd(pr, true, 1, 1, tech));
        CHECK_EQ(static_cast<int>(game::kPowershieldDone), static_cast<int>(tech.flag));
        CHECK_EQ(2, static_cast<int>(tech.frame));

        pr.outcome = extra::kPsReflect;
        pr.windowFrame = 1;
        CHECK(extra::psCoreToOsd(pr, true, 1, 1, tech));
        CHECK_EQ(static_cast<int>(game::kPowershieldDone), static_cast<int>(tech.flag));
        CHECK_EQ(1, static_cast<int>(tech.frame));

        pr.outcome = extra::kPsMissBuffered;
        pr.windowFrame = 2;
        CHECK(extra::psCoreToOsd(pr, true, 1, 1, tech));
        CHECK_EQ(static_cast<int>(game::kPowershieldBuffered), static_cast<int>(tech.flag));
        CHECK_EQ(2, static_cast<int>(tech.frame));

        pr.outcome = extra::kPsMissEarly;
        pr.offsetFrames = -5;
        CHECK(extra::psCoreToOsd(pr, true, 1, 1, tech));
        CHECK_EQ(static_cast<int>(game::kPowershieldEarly), static_cast<int>(tech.flag));
        CHECK_EQ(5, static_cast<int>(tech.frame));

        pr.outcome = extra::kPsMissLate;
        pr.offsetFrames = 3;
        CHECK(!extra::psCoreToOsd(pr, true, 1, 1, tech));
    }

    // 5. DACUS bridge: success, Gatling, late 1..11 emitted; late 12 and JC Up-Smash suppressed;
    //    C-stick flick trigger bit (0x100 with dir bits 6..7 == 2) triggers late miss in dacusStep.
    {
        extra::DacusResult dr;
        memset(&dr, 0, sizeof(dr));
        dr.outcome = extra::kDacusSuccess;
        dr.rawDashFrame = 2;
        CHECK(extra::dacusCoreToOsd(dr, true, 0, 0, tech));
        CHECK_EQ(static_cast<int>(game::kTechBoostGrab), static_cast<int>(tech.kind));
        CHECK_EQ(static_cast<int>(game::kDacusSuccess), static_cast<int>(tech.flag));

        dr.outcome = extra::kDacusSuccessGatling;
        dr.rawDashFrame = 6;
        CHECK(extra::dacusCoreToOsd(dr, true, 0, 0, tech));
        CHECK_EQ(static_cast<int>(game::kDacusGatling), static_cast<int>(tech.flag));

        dr.outcome = extra::kDacusMissLate;
        dr.lateByFrames = 11;
        CHECK(extra::dacusCoreToOsd(dr, true, 0, 0, tech));
        CHECK_EQ(static_cast<int>(game::kDacusFailed), static_cast<int>(tech.flag));
        CHECK_EQ(11, static_cast<int>(tech.frame));

        dr.lateByFrames = 12;
        CHECK(!extra::dacusCoreToOsd(dr, true, 0, 0, tech));

        dr.outcome = extra::kDacusMissJumpCancel;
        CHECK(!extra::dacusCoreToOsd(dr, true, 0, 0, tech));

        extra::DacusState ds;
        extra::dacusReset(ds);
        extra::DacusFrameInput di;
        memset(&di, 0, sizeof(di));
        di.frame = 1;
        di.status = game::kStatusAttackDash;
        di.eventCount = 1;
        di.events[0].prev = game::kStatusDash;
        di.events[0].status = game::kStatusAttackDash;
        CHECK(!extra::dacusStep(ds, di));
        di.eventCount = 0;
        di.frame = 2;
        CHECK(!extra::dacusStep(ds, di));
        di.frame = 3;
        CHECK(!extra::dacusStep(ds, di));
        di.frame = 4;
        di.triggerButtons = 0x100u | (2u << 6); // C-stick Up flick
        CHECK(extra::dacusStep(ds, di));
        CHECK_EQ(static_cast<int>(extra::kDacusMissLate), static_cast<int>(ds.last.outcome));
        CHECK_EQ(1, static_cast<int>(ds.last.lateByFrames));
    }
}
