// Host unit tests for Offline 4-Player Co-Op Stage 1 backend readiness:
//  1. 4P simultaneous, projectile/item, shield-proximity, Ice Climbers partner,
//     and 1v1 parity hit attribution (src/main/game/tracker_attribution.h)
//  2. 2v2 comboDisplay[attacker] non-clobber on grazing a second opponent
//     (compiled src/main/game/techniques.cpp)
//  3. 4P-aware CPU opponent targeting (src/main/cpu/brain.h selectOpponentX)
//  4. Info Display Wii port 4..7, remapped GCC port, CPU port==-1 suppression,
//     and 2v2 simultaneous-grab nearest-victim clatter (compiled info_display.cpp)
//  5. Sparse-port findFighterByPlayer & playerPort resolution
#define TM_CPU_BRAIN_PURE_ONLY
#include <gf/gf_pad_system.h>
#include <so/controller/so_controller_module_impl.h>
#include <string.h>

#include "host/canvas.h"
#include "host/fakes.h"
#include "host/mem.h"
#include "host/test.h"
#include "main/cpu/brain.h"
#include "main/game/body.h"
#include "main/game/fighters.h"
#include "main/game/pad_inmatch.h"
#include "main/game/status_ids.h"
#include "main/game/techniques.h"
#include "main/game/tracker.h"
#include "main/game/tracker_attribution.h"
#include "main/settings.h"
#include "main/ui/info_display.h"

namespace {
    static tm::game::Body s_c4Body;
    static tm::game::SdiSample s_c4Sdi;
    static float s_c4Damage[4];
    static void* s_c4NetBuf = NULL;

    static void* c4_allocNetworkZero(u32 bytes)
    {
        s_c4NetBuf = host::mem::alloc(bytes, 16);
        if (s_c4NetBuf != NULL)
        {
            memset(s_c4NetBuf, 0, bytes);
        }
        return s_c4NetBuf;
    }

    static void c4_freeNetworkSlot(void** slot)
    {
        if (slot != NULL)
        {
            *slot = NULL;
        }
        s_c4NetBuf = NULL;
    }

    static bool c4_readBody(Fighter*, tm::game::Body& out)
    {
        out = s_c4Body;
        return true;
    }

    static bool c4_readSdiSample(Fighter*, tm::game::SdiSample& out)
    {
        out = s_c4Sdi;
        return s_c4Sdi.valid != 0;
    }

    static int c4_instanceInt(const soModuleEnumeration*, u32)
    {
        return 0;
    }

    static float c4_damage(const tm::game::FighterRef& ref)
    {
        return (ref.playerNo >= 0 && ref.playerNo < 4) ? s_c4Damage[ref.playerNo] : 0.0f;
    }

    static int c4_listFighters(tm::game::FighterRef* out, int max)
    {
        int n = 0;
        for (int i = 0; i < tm::game::kMaxTracked && n < max; i++)
        {
            const tm::game::Tracked* t = tm::game::tracked(i);
            if (t != NULL)
            {
                memset(&out[n], 0, sizeof(out[n]));
                out[n].entryId = t->entryId;
                out[n].playerNo = t->playerNo;
                out[n].fighter = t->fighter;
                n++;
            }
        }
        return n;
    }
}

#define listFighters c4_listFighters
#define readBody c4_readBody
#define readSdiSample c4_readSdiSample
#define instanceInt c4_instanceInt
#define damage c4_damage
#define allocNetworkZero c4_allocNetworkZero
#define freeNetworkSlot c4_freeNetworkSlot
#define techniquesAttach c4_techniquesAttach
#define techniquesDetach c4_techniquesDetach
#define techniquesReset c4_techniquesReset
#define techniquesFrame c4_techniquesFrame
#define emitTechnique c4_emitTechnique
#define setMissedLCancel c4_setMissedLCancel
#define techniqueState c4_techniqueState
#define comboDisplayCount c4_comboDisplayCount
#define resetComboDisplay c4_resetComboDisplay
#include "main/game/techniques.cpp"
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
#undef listFighters

using namespace tm;

static void makeCand(game::AttrCandidate& c, int entryId, u32 taskId, bool partner, bool atk, float x, float y)
{
    c.used = true;
    c.partner = partner;
    c.attackActive = atk;
    c.hasPos = true;
    c.entryId = entryId;
    c.taskId = taskId;
    c.x = x;
    c.y = y;
}

TEST(coop_4p_backend, tracker_4p_simultaneous_projectile_shield_and_partner_attribution)
{
    game::AttrCandidate slots[5];
    memset(slots, 0, sizeof(slots));
    // 0: P1 (Popo), 1: P1 partner (Nana), 2: P2, 3: P3, 4: P4
    makeCand(slots[0], 10, 0x100u, false, true, -40.0f, 0.0f);
    makeCand(slots[1], 10, 0x101u, true, false, -36.0f, 0.0f);
    makeCand(slots[2], 20, 0x200u, false, true, +50.0f, 0.0f);
    makeCand(slots[3], 30, 0x300u, false, false, -35.0f, 0.0f);
    makeCand(slots[4], 40, 0x400u, false, false, +55.0f, 0.0f);

    // Simultaneous 2v2 melee hits: P1 hits P3, P2 hits P4 on same frame via directTaskId.
    game::AttrDamageHint h3;
    game::attrHintClear(h3);
    h3.valid = true;
    h3.directTaskId = 0x100;
    u8 how = 0;
    CHECK_EQ(0, game::resolveHitAttacker(slots, 5, 3, false, h3, how));
    CHECK_EQ(static_cast<u8>(game::kByInflict), how);

    game::AttrDamageHint h4;
    game::attrHintClear(h4);
    h4.valid = true;
    h4.directTaskId = 0x200;
    CHECK_EQ(2, game::resolveHitAttacker(slots, 5, 4, false, h4, how));
    CHECK_EQ(static_cast<u8>(game::kByInflict), how);

    // 4P projectile hit: P3 laser hits P1 (attackActive == false for all; indirectEntryId == 30).
    slots[0].attackActive = false;
    slots[2].attackActive = false;
    game::AttrDamageHint hProj;
    game::attrHintClear(hProj);
    hProj.valid = true;
    hProj.indirectEntryId = 30;
    CHECK_EQ(3, game::resolveHitAttacker(slots, 5, 0, false, hProj, how));
    CHECK_EQ(static_cast<u8>(game::kByDamageInfo), how);

    // 4P shield hit with 2 active attackers: proximity picks nearer attacker (P1 for P3, P2 for P4).
    slots[0].attackActive = true;
    slots[2].attackActive = true;
    game::AttrDamageHint hNone;
    game::attrHintClear(hNone);
    CHECK_EQ(0, game::resolveHitAttacker(slots, 5, 3, true, hNone, how));
    CHECK_EQ(static_cast<u8>(game::kByInflict), how);
    CHECK_EQ(2, game::resolveHitAttacker(slots, 5, 4, true, hNone, how));
    CHECK_EQ(static_cast<u8>(game::kByInflict), how);

    // Ice Climbers partner direct hit: Nana (taskId 0x101) hits P3 -> attributes to slot 1 (Nana).
    game::AttrDamageHint hNana;
    game::attrHintClear(hNana);
    hNana.valid = true;
    hNana.directTaskId = 0x101;
    slots[1].attackActive = true;
    CHECK_EQ(1, game::resolveHitAttacker(slots, 5, 3, false, hNana, how));
    CHECK_EQ(static_cast<u8>(game::kByInflict), how);

    // 1v1 parity: 2 fighters, projectile with no damage hint -> kByElimination.
    game::AttrCandidate two[2];
    memset(two, 0, sizeof(two));
    makeCand(two[0], 10, 0x100u, false, false, -10.0f, 0.0f);
    makeCand(two[1], 20, 0x200u, false, false, +10.0f, 0.0f);
    CHECK_EQ(1, game::resolveHitAttacker(two, 2, 0, false, hNone, how));
    CHECK_EQ(static_cast<u8>(game::kByElimination), how);
}

TEST(coop_4p_backend, techniques_2v2_combo_display_does_not_clobber_active_streak)
{
    memset(&s_c4Body, 0, sizeof(s_c4Body));
    memset(&s_c4Sdi, 0, sizeof(s_c4Sdi));
    memset(s_c4Damage, 0, sizeof(s_c4Damage));
    host::fakes::FakeFighter& p1 = host::fakes::addFighter();
    host::fakes::FakeFighter& p3 = host::fakes::addFighter();
    host::fakes::FakeFighter& p4 = host::fakes::addFighter();
    p1.tracked->playerNo = 0;
    p1.tracked->entryId = 10;
    p3.tracked->playerNo = 2;
    p3.tracked->entryId = 30;
    p3.isCpu = true;
    p4.tracked->playerNo = 3;
    p4.tracked->entryId = 40;
    p4.isCpu = true;

    tm::game::c4_techniquesAttach();
    s32 frame = 100;
    // Build a 3-hit true combo from P1 (slot 0) on P3 (slot 1).
    for (int hit = 1; hit <= 3; hit++)
    {
        frame += 5;
        host::fakes::setTrackerFrame(frame);
        p1.tracked->cur.frame = frame;
        p1.tracked->cur.status = 0x24 + hit;
        p1.tracked->statusStart = frame;
        p3.tracked->cur.frame = frame;
        p3.tracked->cur.status = 0x44;
        p3.tracked->cur.hitstun = 25;
        p3.tracked->cur.hitReceived = 1;
        p3.tracked->cur.hits = 1;
        p3.tracked->lastReceived.other = 0;
        p3.tracked->lastReceived.frame = frame;
        p3.tracked->lastReceived.how = game::kByInflict;
        s_c4Damage[2] = static_cast<float>(hit * 10);
        p4.tracked->cur.frame = frame;
        p4.tracked->cur.status = 0x00;
        p4.tracked->cur.hitstun = 0;
        p4.tracked->cur.hitReceived = 0;
        tm::game::c4_techniquesFrame();
    }
    CHECK_EQ(3, tm::game::c4_comboDisplayCount(0));

    // While P3 is STILL in hitstun, P1 grazes P4 for 1 hit: comboDisplay[0] must stay 3!
    frame += 3;
    host::fakes::setTrackerFrame(frame);
    p1.tracked->cur.frame = frame;
    p1.tracked->cur.status = 0x28;
    p1.tracked->statusStart = frame;
    p3.tracked->cur.frame = frame;
    p3.tracked->cur.hitReceived = 0;
    p3.tracked->cur.hits = 0;
    p3.tracked->cur.hitstun = 15;
    p4.tracked->cur.frame = frame;
    p4.tracked->cur.status = 0x44;
    p4.tracked->cur.hitstun = 20;
    p4.tracked->cur.hitReceived = 1;
    p4.tracked->cur.hits = 1;
    p4.tracked->lastReceived.other = 0;
    p4.tracked->lastReceived.frame = frame;
    p4.tracked->lastReceived.how = game::kByInflict;
    s_c4Damage[3] = 8.0f;
    tm::game::c4_techniquesFrame();
    CHECK_EQ(3, tm::game::c4_comboDisplayCount(0));

    // Once P3 exits hitstun (combo drops on P3), a fresh 1-hit combo on P4 resets cleanly to 1.
    frame += 20;
    host::fakes::setTrackerFrame(frame);
    p3.tracked->cur.frame = frame;
    p3.tracked->cur.status = 0x00;
    p3.tracked->cur.hitstun = 0;
    p3.tracked->cur.actionable = 1;
    p4.tracked->cur.frame = frame;
    p4.tracked->cur.status = 0x00;
    p4.tracked->cur.hitstun = 0;
    p4.tracked->cur.hitReceived = 0;
    p4.tracked->cur.actionable = 1;
    tm::game::c4_techniquesFrame();

    frame += 5;
    host::fakes::setTrackerFrame(frame);
    p1.tracked->cur.frame = frame;
    p1.tracked->cur.status = 0x29;
    p1.tracked->statusStart = frame;
    p4.tracked->cur.frame = frame;
    p4.tracked->cur.status = 0x44;
    p4.tracked->cur.hitstun = 20;
    p4.tracked->cur.hitReceived = 1;
    p4.tracked->cur.hits = 1;
    p4.tracked->lastReceived.other = 0;
    p4.tracked->lastReceived.frame = frame;
    p4.tracked->lastReceived.how = game::kByInflict;
    s_c4Damage[3] = 18.0f;
    tm::game::c4_techniquesFrame();
    CHECK_EQ(1, tm::game::c4_comboDisplayCount(0));

    tm::game::c4_techniquesDetach();
}

TEST(coop_4p_backend, cpu_opponent_target_selection_1v1_and_4p)
{
    cpu::OpponentCandidate cands[4];
    // P1 human at -60, P2 human at +20, P3 CPU (self) at +30, P4 CPU at +80.
    cands[0].entryId = 10; cands[0].playerNo = 0; cands[0].human = true;  cands[0].outOfPlay = false; cands[0].sameTeam = false; cands[0].x = -60.0f;
    cands[1].entryId = 20; cands[1].playerNo = 1; cands[1].human = true;  cands[1].outOfPlay = false; cands[1].sameTeam = false; cands[1].x = +20.0f;
    cands[2].entryId = 30; cands[2].playerNo = 2; cands[2].human = false; cands[2].outOfPlay = false; cands[2].sameTeam = false; cands[2].x = +30.0f;
    cands[3].entryId = 40; cands[3].playerNo = 3; cands[3].human = false; cands[3].outOfPlay = false; cands[3].sameTeam = false; cands[3].x = +80.0f;

    // 1v1: returns only human P1.
    CHECK_NEAR(-60.0f, cpu::selectOpponentX(cands, 2, 20, -1, 20.0f, 0.0f), 1e-4f);

    // 2v2 without recent hit: selects nearest in-play human P2 (+20).
    CHECK_NEAR(20.0f, cpu::selectOpponentX(cands, 4, 30, -1, 30.0f, 0.0f), 1e-4f);

    // Recent attacker P1 (-60) overrides distance!
    CHECK_NEAR(-60.0f, cpu::selectOpponentX(cands, 4, 30, 10, 30.0f, 0.0f), 1e-4f);

    // If P2 is KO'd, falls back to in-play human P1 (-60).
    cands[1].outOfPlay = true;
    CHECK_NEAR(-60.0f, cpu::selectOpponentX(cands, 4, 30, -1, 30.0f, 0.0f), 1e-4f);

    // If all humans are KO'd, falls back to nearest in-play fighter P4 (+80).
    cands[0].outOfPlay = true;
    CHECK_NEAR(80.0f, cpu::selectOpponentX(cands, 4, 30, -1, 30.0f, 0.0f), 1e-4f);
}

TEST(coop_4p_backend, info_display_wii_remapped_ports_cpu_suppression_and_2v2_grip)
{
    u8* block = host::fakes::block();
    main::loadSettings(block);
    host::fakes::setInfoFindFighters(true);

    host::fakes::FakeFighter& p1 = host::fakes::addFighter();
    host::fakes::FakeFighter& p2 = host::fakes::addFighter();
    host::fakes::FakeFighter& p3 = host::fakes::addFighter();
    host::fakes::FakeFighter& p4 = host::fakes::addFighter();
    p1.tracked->playerNo = 0; p1.tracked->entryId = 10; p1.isCpu = false;
    p2.tracked->playerNo = 1; p2.tracked->entryId = 20; p2.isCpu = true;
    p3.tracked->playerNo = 2; p3.tracked->entryId = 30; p3.isCpu = false;
    p4.tracked->playerNo = 3; p4.tracked->entryId = 40; p4.isCpu = true;

    // Map P1 to Wii port 5 (m_gameWiiPads[1]) and put distinct cardinal sticks on GCC 0, GCC 1, and Wii 5.
    host::fakes::setPlayerPort(0, 5);
    host::fakes::setPlayerPort(2, 1); // P3 mapped to GCC port 1 (m_gameGcnPads[1])
    memset(g_gfPadSystem, 0, sizeof(*g_gfPadSystem));
    g_gfPadSystem->m_gameGcnPads[0].m_stickX = 0;
    g_gfPadSystem->m_gameGcnPads[0].m_stickY = 100;   // (+0.0000,+1.0000)
    g_gfPadSystem->m_gameGcnPads[1].m_stickX = -100;
    g_gfPadSystem->m_gameGcnPads[1].m_stickY = 0;     // (-1.0000,+0.0000)
    g_gfPadSystem->m_gameWiiPads[1].m_stickX = 100;
    g_gfPadSystem->m_gameWiiPads[1].m_stickY = 0;     // (+1.0000,+0.0000)

    // Configure P1 Info row 0 = kInfoSystemLStick, row 1 = kInfoGripStrength;
    // Configure CPU (P2) Info row 0 = kInfoSystemLStick (must NOT leak GCC pad 1!).
    memset(main::settings().info, 0, sizeof(main::settings().info));
    main::settings().info[main::kSideHuman].rows[0] = ui::kInfoSystemLStick;
    main::settings().info[main::kSideHuman].rows[1] = ui::kInfoGripStrength;
    main::settings().info[main::kSideCpu].rows[0] = ui::kInfoSystemLStick;

    // 2v2 simultaneous grabs: P1 at x=-40 holds P3 (clatter 12.0f); P2 at x=+40 holds P4 (clatter 45.0f).
    p1.state.status = 0x35; // CatchPull
    p1.state.x = -40.0f; p1.state.y = 0.0f;
    p3.status = 0x3E; // CaptureWait
    p3.controllerModule->m_clatterTime = 12.0f;
    u8* pos3 = static_cast<u8*>(host::mem::alloc(0x20, 8));
    memset(pos3, 0, 0x20);
    *reinterpret_cast<float*>(pos3 + 0x0C) = -39.0f;
    *reinterpret_cast<float*>(pos3 + 0x10) = 0.0f;
    p3.modules->m_postureModule = reinterpret_cast<soPostureModule*>(pos3);

    p2.state.status = 0x35;
    p2.state.x = +40.0f; p2.state.y = 0.0f;
    p4.status = 0x3E;
    p4.controllerModule->m_clatterTime = 45.0f;
    u8* pos4 = static_cast<u8*>(host::mem::alloc(0x20, 8));
    memset(pos4, 0, 0x20);
    *reinterpret_cast<float*>(pos4 + 0x0C) = +41.0f;
    *reinterpret_cast<float*>(pos4 + 0x10) = 0.0f;
    p4.modules->m_postureModule = reinterpret_cast<soPostureModule*>(pos4);

    // Put P4 BEFORE P3 in tracker array? Actually swap positions so nearest is tested even when another victim is earlier!
    p4.controllerModule->m_clatterTime = 45.0f;
    p3.controllerModule->m_clatterTime = 12.0f;
    // Move P1 near P4 (+40) instead of P3 (-40) so P3 is earlier in tracker slot order while P4 is nearer!
    p1.state.x = +38.0f;

    host::canvas::clear();
    ui::infoReset();
    ui::infoStep(false);
    ui::drawInfo();

    bool sawWiiStick = false;
    bool sawNearestGrip45 = false;
    bool leakedGccStick = false;
    for (int i = 0; i < host::canvas::runs(); i++)
    {
        const char* s = host::canvas::run(i).text;
        if (strstr(s, "+1.0000,+0.0000") != NULL)
        {
            sawWiiStick = true;
        }
        if (strstr(s, "45") != NULL)
        {
            sawNearestGrip45 = true;
        }
        if (strstr(s, "-1.0000,+0.0000") != NULL || strstr(s, "+0.0000,+1.0000") != NULL)
        {
            leakedGccStick = true;
        }
    }
    CHECK(sawWiiStick);
    CHECK(sawNearestGrip45);
    CHECK(!leakedGccStick);

    // Sparse-port lookup check: findFighterByPlayer locates P3 (remapped GCC port 1).
    game::FighterRef r3;
    CHECK(game::findFighterByPlayer(2, r3));
    CHECK_EQ(2, r3.playerNo);
    CHECK_EQ(1, r3.port);
    CHECK(!game::findFighterByPlayer(9, r3));
}
