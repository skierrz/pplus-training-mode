// Host unit tests for Offline 4-Player Co-Op backend readiness (Stage 1 + Stage 2):
//  1. 4P simultaneous, projectile/item, shield-proximity, Ice Climbers partner,
//     and 1v1 parity hit attribution (src/main/game/tracker_attribution.h)
//  2. 2v2 comboDisplay[attacker] non-clobber on grazing a second opponent
//     (compiled src/main/game/techniques.cpp)
//  3. 4P-aware CPU opponent targeting (src/main/cpu/brain.h selectOpponentX)
//  4. Info Display Wii port 4..7, remapped GCC port, CPU port==-1 suppression,
//     and 2v2 simultaneous-grab nearest-victim clatter (compiled info_display.cpp)
//  5. Sparse-port findFighterByPlayer & playerPort resolution
//  6. Co-Op port ownership, authority policies, host disconnect failover,
//     menu-owner transfer, and per-port taunt-strip isolation (coop_policy_core.h)
//  7. Dynamic 2/3/4-side FighterTechqniq recording slot partition & bounds safety
//  8. 1P..4P Training / Co-Op / Offline VS match eligibility & 2v2 team roster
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
#include "main/game/coop_policy_core.h"
#include "main/game/fighters.h"
#include "main/game/pad_inmatch.h"
#include "main/game/status_ids.h"
#include "main/game/techniques.h"
#include "main/game/tracker.h"
#include "main/game/tracker_attribution.h"
#include "main/record/slots.h"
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
#define setComboStringMode c4_setComboStringMode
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

    // 4P projectile-on-shield hit: no active melee attackers, valid indirectEntryId == 30 -> slot 3.
    slots[0].attackActive = false;
    slots[2].attackActive = false;
    CHECK_EQ(3, game::resolveHitAttacker(slots, 5, 0, true, hProj, how));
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
    g_gfPadSystem->m_gameWiiPads[1].m_controllerType = gfPadType::WII_CLASSIC;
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

// ---- Stage 2 Pure Backend Cores (coop_policy_core.h) -----------------------

static game::CoopPlayerSlotInput makeCoopSlot(bool active, bool cpu, s8 mappedPort, u8 teamId)
{
    game::CoopPlayerSlotInput s;
    s.active = active;
    s.cpu = cpu;
    s.mappedPort = mappedPort;
    s.teamId = teamId;
    return s;
}

TEST(coop_4p_backend, policy_host_resolution_and_disconnect_failover)
{
    // P1 on Wii port 5 (preferred host), P2 on GCC port 1, P3 on GCC port 2,
    // plus an unconnected spectator controller on GCC port 0.
    u8 humanMask = static_cast<u8>((1u << 5) | (1u << 1) | (1u << 2));
    u8 allConnected = static_cast<u8>((1u << 0) | (1u << 1) | (1u << 2) | (1u << 5));

    // Preferred host connected -> returns preferred port (5), ignoring spectator port 0.
    CHECK_EQ(5u, game::coopResolveHostPort(humanMask, allConnected, 5u));

    // Preferred host disconnects -> deterministic failover to lowest connected human port (1).
    u8 p1Disconnected = static_cast<u8>(allConnected & ~(1u << 5));
    CHECK_EQ(1u, game::coopResolveHostPort(humanMask, p1Disconnected, 5u));

    // P2 also disconnects -> fails over to P3 (port 2).
    u8 p1p2Disconnected = static_cast<u8>(p1Disconnected & ~(1u << 1));
    CHECK_EQ(2u, game::coopResolveHostPort(humanMask, p1p2Disconnected, 5u));

    // All human ports disconnect (spectator port 0 still plugged in) -> kCoopNoPort (0xFF).
    u8 onlySpectator = static_cast<u8>(1u << 0);
    CHECK_EQ(static_cast<u8>(game::kCoopNoPort), game::coopResolveHostPort(humanMask, onlySpectator, 5u));
    CHECK_EQ(static_cast<u8>(game::kCoopNoPort), game::coopResolveHostPort(humanMask, 0u, 5u));
    CHECK_EQ(static_cast<u8>(game::kCoopNoPort), game::coopResolveHostPort(0u, 0xFFu, 0u));

    // P1 reconnects -> designated host port (5) restored cleanly.
    u8 p1Reconnected = static_cast<u8>((1u << 0) | (1u << 2) | (1u << 5));
    CHECK_EQ(5u, game::coopResolveHostPort(humanMask, p1Reconnected, 5u));

    // Out-of-range preferredHostPort (0xFF or 8) deterministically picks lowest active human.
    CHECK_EQ(1u, game::coopResolveHostPort(humanMask, allConnected, static_cast<u8>(game::kCoopNoPort)));
    CHECK_EQ(1u, game::coopResolveHostPort(humanMask, allConnected, 8u));
}

TEST(coop_4p_backend, policy_three_authorities_and_per_port_taunt_strip_isolation)
{
    // 3 humans on ports 0 (P1 host), 1 (P2), 5 (P3 Wii); spectator connected on port 3; port 2 unplugged.
    u8 humanMask = static_cast<u8>((1u << 0) | (1u << 1) | (1u << 5));
    u8 connectedMask = static_cast<u8>((1u << 0) | (1u << 1) | (1u << 3) | (1u << 5));
    const u32 kBoundLR = 0x00000003u; // D-Left | D-Right

    // 1. kCoopHostP1Only: only host port 0 may open menu, fire shortcuts, or lose taunts.
    game::CoopPortMask st;
    game::coopPortMaskInit(st, humanMask, connectedMask, 0u, game::kCoopHostP1Only);

    game::CoopPadDecision d0 = game::coopEvaluatePort(st, 0, true, false, false);
    CHECK(d0.canOpenMenu);
    CHECK(!d0.canNavigateMenu);
    CHECK(d0.canToggleFrameAdvance);
    CHECK(d0.canUseSavestateShortcut);
    CHECK(d0.canUseRecordShortcut);
    CHECK(d0.stripAppealTaunt);
    CHECK_EQ(kBoundLR, game::coopStripTauntMask(st, 0, kBoundLR));

    // P2 (port 1) and P3 (port 5) keep bare D-pad taunts unmasked and cannot trigger shortcuts or menu.
    const int nonHostPorts[4] = {1, 5, 3, 2};
    for (int i = 0; i < 4; i++)
    {
        int p = nonHostPorts[i];
        game::CoopPadDecision dp = game::coopEvaluatePort(st, p, true, false, false);
        CHECK(!dp.canOpenMenu);
        CHECK(!dp.canNavigateMenu);
        CHECK(!dp.canToggleFrameAdvance);
        CHECK(!dp.canUseSavestateShortcut);
        CHECK(!dp.canUseRecordShortcut);
        CHECK(!dp.stripAppealTaunt);
        CHECK_EQ(0u, game::coopStripTauntMask(st, p, kBoundLR));
    }

    // Host P1 disconnects -> failover host P2 (port 1) inherits shortcuts & taunt stripping; P3 stays unmasked.
    st.connectedMask = static_cast<u8>(connectedMask & ~(1u << 0));
    game::CoopPadDecision d1Failover = game::coopEvaluatePort(st, 1, true, false, false);
    CHECK(d1Failover.canOpenMenu);
    CHECK(d1Failover.canToggleFrameAdvance);
    CHECK(d1Failover.canUseSavestateShortcut);
    CHECK(d1Failover.canUseRecordShortcut);
    CHECK(d1Failover.stripAppealTaunt);
    CHECK_EQ(kBoundLR, game::coopStripTauntMask(st, 1, kBoundLR));
    CHECK_EQ(0u, game::coopStripTauntMask(st, 5, kBoundLR));
    CHECK_EQ(0u, game::coopStripTauntMask(st, 0, kBoundLR));

    // Restore P1 connection for remaining authority checks.
    st.connectedMask = connectedMask;

    // 2. kCoopAnyHumanPort: every connected human port gets full menu + shortcuts + taunt strip;
    //    spectator (port 3) and unplugged (port 2) remain ignored.
    st.authority = static_cast<u8>(game::kCoopAnyHumanPort);
    const int activeHumans[3] = {0, 1, 5};
    for (int i = 0; i < 3; i++)
    {
        int p = activeHumans[i];
        game::CoopPadDecision dp = game::coopEvaluatePort(st, p, true, false, false);
        CHECK(dp.canOpenMenu);
        CHECK(!dp.canNavigateMenu);
        CHECK(dp.canToggleFrameAdvance);
        CHECK(dp.canUseSavestateShortcut);
        CHECK(dp.canUseRecordShortcut);
        CHECK(dp.stripAppealTaunt);
        CHECK_EQ(kBoundLR, game::coopStripTauntMask(st, p, kBoundLR));
    }
    CHECK(!game::coopEvaluatePort(st, 3, true, false, false).canOpenMenu);
    CHECK_EQ(0u, game::coopStripTauntMask(st, 3, kBoundLR));
    CHECK(!game::coopEvaluatePort(st, 2, true, false, false).canOpenMenu);
    CHECK_EQ(0u, game::coopStripTauntMask(st, 2, kBoundLR));

    // 3. kCoopShortcutsHostOnly: all connected humans may open Lab Menu,
    //    while shortcuts and taunt-stripping remain host-only (port 0).
    st.authority = static_cast<u8>(game::kCoopShortcutsHostOnly);
    game::CoopPadDecision shHost = game::coopEvaluatePort(st, 0, true, false, false);
    CHECK(shHost.canOpenMenu);
    CHECK(shHost.canToggleFrameAdvance);
    CHECK(shHost.canUseSavestateShortcut);
    CHECK(shHost.canUseRecordShortcut);
    CHECK(shHost.stripAppealTaunt);
    CHECK_EQ(kBoundLR, game::coopStripTauntMask(st, 0, kBoundLR));

    const int otherHumans[2] = {1, 5};
    for (int i = 0; i < 2; i++)
    {
        int p = otherHumans[i];
        game::CoopPadDecision shOther = game::coopEvaluatePort(st, p, true, false, false);
        CHECK(shOther.canOpenMenu);
        CHECK(!shOther.canNavigateMenu);
        CHECK(!shOther.canToggleFrameAdvance);
        CHECK(!shOther.canUseSavestateShortcut);
        CHECK(!shOther.canUseRecordShortcut);
        CHECK(!shOther.stripAppealTaunt);
        CHECK_EQ(0u, game::coopStripTauntMask(st, p, kBoundLR));
    }

    // Corrupt/OOB authority sanitizes conservatively to kCoopHostP1Only.
    st.authority = 99u;
    CHECK(game::coopEvaluatePort(st, 0, true, false, false).canOpenMenu);
    CHECK(!game::coopEvaluatePort(st, 1, true, false, false).canOpenMenu);

    // Sideways Wiimote `-` vs Frame Advance conflict + dpadBound=false + non-D-pad mask clamping.
    st.authority = static_cast<u8>(game::kCoopAnyHumanPort);
    CHECK(!game::coopEvaluatePort(st, 0, false, false, false).stripAppealTaunt);
    CHECK(!game::coopEvaluatePort(st, 5, false, false, false).stripAppealTaunt);
    // Active FA with minus bound suppresses Wii port appeal-strip (5), while GCC port (0) keeps stripping.
    CHECK(game::coopEvaluatePort(st, 0, true, true, true).stripAppealTaunt);
    CHECK(!game::coopEvaluatePort(st, 5, true, true, true).stripAppealTaunt);
    // When FA is inactive or minus is not bound to FA, Wii port strips appeal normally.
    CHECK(game::coopEvaluatePort(st, 5, true, false, true).stripAppealTaunt);
    CHECK(game::coopEvaluatePort(st, 5, true, true, false).stripAppealTaunt);

    // coopStripTauntMask clamps strictly to kCoopDpadMask (0xF) and ignores OOB ports.
    CHECK_EQ(static_cast<u32>(game::kCoopDpadMask), game::coopStripTauntMask(st, 0, 0xFFFFFFFFu));
    CHECK_EQ(0u, game::coopStripTauntMask(st, 0, 0u));
    CHECK_EQ(0u, game::coopStripTauntMask(st, -1, 0xFu));
    CHECK_EQ(0u, game::coopStripTauntMask(st, 8, 0xFu));
    CHECK(!game::coopEvaluatePort(st, -1, true, false, false).canOpenMenu);
    CHECK(!game::coopEvaluatePort(st, 8, true, false, false).canOpenMenu);
}

TEST(coop_4p_backend, policy_menu_owner_acquire_release_and_disconnect_transfer)
{
    // P1 host on Wii port 5, P2 on GCC port 1, P3 on GCC port 2.
    u8 humanMask = static_cast<u8>((1u << 5) | (1u << 1) | (1u << 2));
    u8 connectedMask = humanMask;

    // 1. HostP1Only: non-host cannot acquire; host acquires; disconnect transfers to lowest connected human (port 1).
    game::CoopPortMask st;
    game::coopPortMaskInit(st, humanMask, connectedMask, 5u, game::kCoopHostP1Only);
    CHECK(!game::coopAcquireMenuOwner(st, 1));
    CHECK(!st.menuOpen);
    CHECK(game::coopAcquireMenuOwner(st, 5));
    CHECK(st.menuOpen);
    CHECK_EQ(5u, st.activeMenuOwnerPort);

    // While open: owner navigates, shortcuts & taunt-strip pause, non-owners cannot navigate or hijack.
    game::CoopPadDecision ownerDec = game::coopEvaluatePort(st, 5, true, false, false);
    CHECK(!ownerDec.canOpenMenu);
    CHECK(ownerDec.canNavigateMenu);
    CHECK(!ownerDec.canToggleFrameAdvance);
    CHECK(!ownerDec.canUseSavestateShortcut);
    CHECK(!ownerDec.canUseRecordShortcut);
    CHECK(!ownerDec.stripAppealTaunt);
    CHECK_EQ(0u, game::coopStripTauntMask(st, 5, 0xFu));
    CHECK(!game::coopEvaluatePort(st, 1, true, false, false).canNavigateMenu);
    CHECK(!game::coopAcquireMenuOwner(st, 1));

    // Host (port 5) disconnects while menu is open:
    // Even before reconcile, coopEvaluatePort reflects failover owner (port 1).
    st.connectedMask = static_cast<u8>((1u << 1) | (1u << 2));
    CHECK(!game::coopEvaluatePort(st, 5, true, false, false).canNavigateMenu);
    CHECK(game::coopEvaluatePort(st, 1, true, false, false).canNavigateMenu);
    CHECK(game::coopReconcileMenuOwner(st));
    CHECK(st.menuOpen);
    CHECK_EQ(1u, st.activeMenuOwnerPort);

    // Host (port 5) reconnects under HostP1Only -> reconcile returns ownership to designated host (5).
    st.connectedMask = connectedMask;
    CHECK(game::coopReconcileMenuOwner(st));
    CHECK_EQ(5u, st.activeMenuOwnerPort);

    // Release closes cleanly.
    game::coopReleaseMenuOwner(st);
    CHECK(!st.menuOpen);
    CHECK_EQ(static_cast<u8>(game::kCoopNoPort), st.activeMenuOwnerPort);
    CHECK(!game::coopReconcileMenuOwner(st));

    // 2. ShortcutsHostOnly: P2 (port 1) opens menu; P1 (host port 5) cannot hijack;
    //    if P2 disconnects, ownership transfers seamlessly to designated host (port 5).
    st.authority = static_cast<u8>(game::kCoopShortcutsHostOnly);
    CHECK(game::coopAcquireMenuOwner(st, 1));
    CHECK(st.menuOpen);
    CHECK_EQ(1u, st.activeMenuOwnerPort);
    CHECK(game::coopAcquireMenuOwner(st, 1)); // idempotent re-acquire by current owner
    CHECK(!game::coopAcquireMenuOwner(st, 5)); // host cannot hijack P2's open menu
    CHECK(game::coopEvaluatePort(st, 1, true, false, false).canNavigateMenu);
    CHECK(!game::coopEvaluatePort(st, 5, true, false, false).canNavigateMenu);

    st.connectedMask = static_cast<u8>((1u << 5) | (1u << 2)); // P2 (port 1) unplugs
    CHECK(game::coopReconcileMenuOwner(st));
    CHECK(st.menuOpen);
    CHECK_EQ(5u, st.activeMenuOwnerPort);

    // 3. AnyHumanPort: cascade until zero connected humans -> closes cleanly (no soft-lock).
    st.authority = static_cast<u8>(game::kCoopAnyHumanPort);
    st.connectedMask = static_cast<u8>(1u << 2); // port 5 also unplugs; only port 2 left
    CHECK(game::coopReconcileMenuOwner(st));
    CHECK(st.menuOpen);
    CHECK_EQ(2u, st.activeMenuOwnerPort);

    st.connectedMask = 0u; // last human unplugs
    CHECK(!game::coopReconcileMenuOwner(st));
    CHECK(!st.menuOpen);
    CHECK_EQ(static_cast<u8>(game::kCoopNoPort), st.activeMenuOwnerPort);
}

TEST(coop_4p_backend, record_partition_2_3_4_sides_bytes_and_linear_index_bounds)
{
    // Compile-time / runtime ABI parity with real tm::record::Slot size (34,964 B).
    CHECK_EQ(static_cast<u32>(sizeof(record::Slot)), static_cast<u32>(game::kRecSlotBytes));
    CHECK_EQ(34964u, static_cast<u32>(game::kRecSlotBytes));
    CHECK_EQ(1153632u, static_cast<u32>(game::kFtqUsableBytes));

    game::RecordPartitionPlan plan;

    // 1-fighter and 2-fighter -> 2 sides x 12 user slots + 2 run-logs = 26 slots = 909,064 B.
    CHECK(game::coopComputeRecordPartition(1u, game::kFtqUsableBytes, plan));
    CHECK_EQ(2u, plan.sides);
    CHECK_EQ(12u, plan.userSlotsPerSide);
    CHECK_EQ(2u, plan.runLogSlots);
    CHECK_EQ(26u, plan.totalSlots);
    CHECK_EQ(909064u, plan.totalBytes);
    CHECK_EQ(244568u, plan.spareBytes);

    CHECK(game::coopComputeRecordPartition(2u, game::kFtqUsableBytes, plan));
    CHECK_EQ(2u, plan.sides);
    CHECK_EQ(12u, plan.userSlotsPerSide);
    CHECK_EQ(2u, plan.runLogSlots);
    CHECK_EQ(26u, plan.totalSlots);
    CHECK_EQ(909064u, plan.totalBytes);
    CHECK_EQ(244568u, plan.spareBytes);

    // 3-fighter -> 3 sides x 8 user slots + 3 run-logs = 27 slots = 944,028 B.
    CHECK(game::coopComputeRecordPartition(3u, game::kFtqUsableBytes, plan));
    CHECK_EQ(3u, plan.sides);
    CHECK_EQ(8u, plan.userSlotsPerSide);
    CHECK_EQ(3u, plan.runLogSlots);
    CHECK_EQ(27u, plan.totalSlots);
    CHECK_EQ(944028u, plan.totalBytes);
    CHECK_EQ(209604u, plan.spareBytes);

    // 4-fighter -> 4 sides x 6 user slots + 4 run-logs = 28 slots = 978,992 B.
    CHECK(game::coopComputeRecordPartition(4u, game::kFtqUsableBytes, plan));
    CHECK_EQ(4u, plan.sides);
    CHECK_EQ(6u, plan.userSlotsPerSide);
    CHECK_EQ(4u, plan.runLogSlots);
    CHECK_EQ(28u, plan.totalSlots);
    CHECK_EQ(978992u, plan.totalBytes);
    CHECK_EQ(174640u, plan.spareBytes);

    // Exact ceiling checks: exact fit succeeds with 0 spare; 1 byte short fails cleanly.
    CHECK(game::coopComputeRecordPartition(4u, 978992u, plan));
    CHECK_EQ(0u, plan.spareBytes);
    CHECK(!game::coopComputeRecordPartition(4u, 978991u, plan));
    CHECK_EQ(978992u, plan.totalBytes);
    CHECK_EQ(0u, plan.spareBytes);
    CHECK(!game::coopComputeRecordPartition(2u, 0u, plan));

    // Invalid fighter counts (0 or >4) fail and zero out the plan.
    CHECK(!game::coopComputeRecordPartition(0u, game::kFtqUsableBytes, plan));
    CHECK_EQ(0u, plan.totalSlots);
    CHECK_EQ(0u, plan.totalBytes);
    CHECK(!game::coopComputeRecordPartition(5u, game::kFtqUsableBytes, plan));
    CHECK_EQ(0u, plan.totalSlots);

    // Exhaustive linear index bijectivity and bounds safety across 2, 3, and 4 sides.
    const u32 fighterCounts[3] = {2u, 3u, 4u};
    for (int c = 0; c < 3; c++)
    {
        REQUIRE(game::coopComputeRecordPartition(fighterCounts[c], game::kFtqUsableBytes, plan));
        bool seen[32];
        memset(seen, 0, sizeof(seen));
        int count = 0;
        for (int s = 0; s < static_cast<int>(plan.sides); s++)
        {
            for (int k = 0; k < static_cast<int>(plan.userSlotsPerSide); k++)
            {
                int idx = game::coopSlotLinearIndex(plan, s, k);
                REQUIRE(idx >= 0 && idx < static_cast<int>(plan.totalSlots));
                CHECK(!seen[idx]);
                seen[idx] = true;
                count++;
            }
            int rl = game::coopRunLogLinearIndex(plan, s);
            REQUIRE(rl >= 0 && rl < static_cast<int>(plan.totalSlots));
            CHECK(!seen[rl]);
            seen[rl] = true;
            count++;
        }
        CHECK_EQ(static_cast<int>(plan.totalSlots), count);
        for (int i = 0; i < static_cast<int>(plan.totalSlots); i++)
        {
            CHECK(seen[i]);
        }

        // OOB side and slot indices must always return -1.
        CHECK_EQ(-1, game::coopSlotLinearIndex(plan, -1, 0));
        CHECK_EQ(-1, game::coopSlotLinearIndex(plan, static_cast<int>(plan.sides), 0));
        CHECK_EQ(-1, game::coopSlotLinearIndex(plan, 0, -1));
        CHECK_EQ(-1, game::coopSlotLinearIndex(plan, 0, static_cast<int>(plan.userSlotsPerSide)));
        CHECK_EQ(-1, game::coopRunLogLinearIndex(plan, -1));
        CHECK_EQ(-1, game::coopRunLogLinearIndex(plan, static_cast<int>(plan.sides)));
    }

    // Zeroed and corrupted plans safely return -1.
    game::coopClearRecordPartition(plan);
    CHECK_EQ(-1, game::coopSlotLinearIndex(plan, 0, 0));
    CHECK_EQ(-1, game::coopRunLogLinearIndex(plan, 0));
    plan.sides = 4u;
    plan.userSlotsPerSide = 6u;
    plan.runLogSlots = 4u;
    plan.totalSlots = 10u; // corrupted smaller than required
    CHECK_EQ(-1, game::coopSlotLinearIndex(plan, 3, 5));
    CHECK_EQ(-1, game::coopRunLogLinearIndex(plan, 0));
}

TEST(coop_4p_backend, roster_classification_and_match_eligibility_1p_to_4p_and_2v2)
{
    // 1. 2v2 Doubles Practice (2H+2C): P1 Wii port 5 (Red=0), P2 GCC port 1 (Blue=1),
    //    P3 CPU (Red=0), P4 CPU (Blue=1). Verifies exact teamId[4] preservation!
    game::CoopPlayerSlotInput slots[game::kCoopMaxPlayers];
    slots[0] = makeCoopSlot(true, false, 5, 0u);
    slots[1] = makeCoopSlot(true, false, 1, 1u);
    slots[2] = makeCoopSlot(true, true, -1, 0u);
    slots[3] = makeCoopSlot(true, true, -1, 1u);

    game::CoopRoster roster;
    game::coopClassifyPlayers(slots, true, roster);
    CHECK_EQ(4u, roster.activeCount);
    CHECK_EQ(2u, roster.humanCount);
    CHECK_EQ(2u, roster.cpuCount);
    CHECK(roster.teamsEnabled);
    CHECK(roster.validDoubles2v2);
    CHECK_EQ(static_cast<u8>((1u << 5) | (1u << 1)), roster.humanPortMask);
    CHECK_EQ(5u, roster.defaultHostPort);
    CHECK_EQ(static_cast<u8>(game::kCoopRoleHuman), roster.role[0]);
    CHECK_EQ(static_cast<u8>(game::kCoopRoleHuman), roster.role[1]);
    CHECK_EQ(static_cast<u8>(game::kCoopRoleCpu), roster.role[2]);
    CHECK_EQ(static_cast<u8>(game::kCoopRoleCpu), roster.role[3]);
    CHECK_EQ(5, static_cast<int>(roster.portOfPlayer[0]));
    CHECK_EQ(1, static_cast<int>(roster.portOfPlayer[1]));
    CHECK_EQ(-1, static_cast<int>(roster.portOfPlayer[2]));
    CHECK_EQ(-1, static_cast<int>(roster.portOfPlayer[3]));
    CHECK_EQ(0, static_cast<int>(roster.playerOfPort[5]));
    CHECK_EQ(1, static_cast<int>(roster.playerOfPort[1]));
    CHECK_EQ(-1, static_cast<int>(roster.playerOfPort[0]));
    CHECK_EQ(0u, roster.teamId[0]);
    CHECK_EQ(1u, roster.teamId[1]);
    CHECK_EQ(0u, roster.teamId[2]);
    CHECK_EQ(1u, roster.teamId[3]);

    CHECK(game::coopSameTeam(roster, 0, 2));
    CHECK(game::coopSameTeam(roster, 1, 3));
    CHECK(!game::coopSameTeam(roster, 0, 1));
    CHECK(game::coopAreOpponents(roster, 0, 1));
    CHECK(game::coopAreOpponents(roster, 2, 3));
    CHECK(!game::coopAreOpponents(roster, 0, 2));
    CHECK(!game::coopAreOpponents(roster, 0, 0));

    // Port mask initialization directly from classified roster.
    game::CoopPortMask pm;
    game::coopInitPortMaskFromRoster(pm, roster, roster.humanPortMask, game::kCoopShortcutsHostOnly);
    CHECK_EQ(roster.humanPortMask, pm.humanPortMask);
    CHECK_EQ(5u, pm.hostPort);
    CHECK(game::coopEvaluatePort(pm, 5, true, false, false).canUseSavestateShortcut);
    CHECK(!game::coopEvaluatePort(pm, 1, true, false, false).canUseSavestateShortcut);
    CHECK(game::coopEvaluatePort(pm, 1, true, false, false).canOpenMenu);

    // Non-2v2 team distributions (3v1 and FFA) must set validDoubles2v2 = false.
    slots[1].teamId = 0u; // 3 Red vs 1 Blue
    game::coopClassifyPlayers(slots, true, roster);
    CHECK(!roster.validDoubles2v2);
    CHECK(game::coopSameTeam(roster, 0, 1));

    game::coopClassifyPlayers(slots, false, roster); // FFA
    CHECK(!roster.teamsEnabled);
    CHECK(!roster.validDoubles2v2);
    CHECK_EQ(static_cast<u8>(game::kCoopNoTeam), roster.teamId[0]);
    CHECK(game::coopAreOpponents(roster, 0, 1));
    CHECK(game::coopAreOpponents(roster, 0, 2));

    // Sparse 3-fighter setup (P1 fallback port -1 -> 0, P2 absent, P3 Wii port 6, P4 CPU).
    slots[0] = makeCoopSlot(true, false, -1, 0u);
    slots[1] = makeCoopSlot(false, false, -1, 0u);
    slots[2] = makeCoopSlot(true, false, 6, 1u);
    slots[3] = makeCoopSlot(true, true, -1, 1u);
    game::CoopRoster sparse3;
    game::coopClassifyPlayers(slots, true, sparse3);
    CHECK_EQ(3u, sparse3.activeCount);
    CHECK_EQ(2u, sparse3.humanCount);
    CHECK_EQ(1u, sparse3.cpuCount);
    CHECK_EQ(0, static_cast<int>(sparse3.portOfPlayer[0]));
    CHECK_EQ(6, static_cast<int>(sparse3.portOfPlayer[2]));
    CHECK_EQ(0u, sparse3.recordSideOfPlayer[0]);
    CHECK_EQ(static_cast<u8>(game::kCoopNoSide), sparse3.recordSideOfPlayer[1]);
    CHECK_EQ(1u, sparse3.recordSideOfPlayer[2]);
    CHECK_EQ(2u, sparse3.recordSideOfPlayer[3]);
    CHECK_EQ(0u, sparse3.playerOfRecordSide[0]);
    CHECK_EQ(2u, sparse3.playerOfRecordSide[1]);
    CHECK_EQ(3u, sparse3.playerOfRecordSide[2]);
    CHECK_EQ(static_cast<u8>(game::kCoopNoSide), sparse3.playerOfRecordSide[3]);

    // 2. Match Eligibility across 1P..4P Training, Co-Op Training, and Opted-in Offline VS.
    game::CoopMatchInput mi;
    memset(&mi, 0, sizeof(mi));
    mi.extraLoaded = true;
    mi.fighter4ResourceFree = true;
    mi.fighterTechqniqFreeBytes = game::kFtqUsableBytes;
    game::CoopMatchEligibility el;

    // 1P solo Training: interactive + Lite Position Restore + 2-side recording; exactSavestates off.
    slots[0] = makeCoopSlot(true, false, 0, game::kCoopNoTeam);
    slots[1] = makeCoopSlot(false, false, -1, game::kCoopNoTeam);
    slots[2] = makeCoopSlot(false, false, -1, game::kCoopNoTeam);
    slots[3] = makeCoopSlot(false, false, -1, game::kCoopNoTeam);
    game::coopClassifyPlayers(slots, false, mi.roster);
    mi.trainingMode = true;
    game::coopEvaluateMatchEligibility(mi, el);
    CHECK(el.eligible);
    CHECK_EQ(static_cast<u8>(game::kCoopMatchTraining), el.mode);
    CHECK(el.interactiveLab);
    CHECK(!el.exactSavestates);
    CHECK(el.litePositionRestore);
    CHECK(el.recordingAllowed);
    CHECK_EQ(2u, el.recordPlan.sides);
    CHECK(!el.cpuDriverAllowed);

    // 2P Training (1H + 1C): Exact Savestates ON when Fighter4Resource is free, OFF when occupied.
    slots[1] = makeCoopSlot(true, true, -1, game::kCoopNoTeam);
    game::coopClassifyPlayers(slots, false, mi.roster);
    game::coopEvaluateMatchEligibility(mi, el);
    CHECK(el.eligible);
    CHECK_EQ(static_cast<u8>(game::kCoopMatchTraining), el.mode);
    CHECK(el.exactSavestates);
    CHECK(el.litePositionRestore);
    CHECK(el.recordingAllowed);
    CHECK_EQ(26u, el.recordPlan.totalSlots);
    CHECK(el.cpuDriverAllowed);
    mi.fighter4ResourceFree = false;
    game::coopEvaluateMatchEligibility(mi, el);
    CHECK(!el.exactSavestates);
    CHECK(el.litePositionRestore);
    mi.fighter4ResourceFree = true;

    // 3P Co-Op (2H + 1C): Exact Savestates ON (Fighter4Resource free) + 3-side recording (27 slots).
    mi.roster = sparse3;
    game::coopEvaluateMatchEligibility(mi, el);
    CHECK(el.eligible);
    CHECK_EQ(static_cast<u8>(game::kCoopMatchCoopTraining), el.mode);
    CHECK(el.exactSavestates);
    CHECK(el.litePositionRestore);
    CHECK(el.recordingAllowed);
    CHECK_EQ(3u, el.recordPlan.sides);
    CHECK_EQ(27u, el.recordPlan.totalSlots);
    CHECK(el.cpuDriverAllowed);
    CHECK(el.doublesTeamsActive);

    // 4P Co-Op in Opted-in Local VS (2H+2C, 3H+1C, 4H):
    // Exact Savestates ALWAYS OFF for 4 fighters; Lite Position Restore + 4-side Recording (28 slots) ON!
    mi.trainingMode = false;
    mi.isSqVsMelee = true;
    mi.offlineVsOptIn = true;
    mi.coopPracticeOptIn = true;
    // 2H + 2C Doubles 2v2
    slots[0] = makeCoopSlot(true, false, 0, 0u);
    slots[1] = makeCoopSlot(true, false, 1, 0u);
    slots[2] = makeCoopSlot(true, true, -1, 1u);
    slots[3] = makeCoopSlot(true, true, -1, 1u);
    game::coopClassifyPlayers(slots, true, mi.roster);
    CHECK(mi.roster.validDoubles2v2);
    game::coopEvaluateMatchEligibility(mi, el);
    CHECK(el.eligible);
    CHECK_EQ(static_cast<u8>(game::kCoopMatchCoopTraining), el.mode);
    CHECK(el.interactiveLab);
    CHECK(!el.readOnlyHud);
    CHECK(!el.exactSavestates);
    CHECK(el.litePositionRestore);
    CHECK(el.recordingAllowed);
    CHECK_EQ(4u, el.recordPlan.sides);
    CHECK_EQ(28u, el.recordPlan.totalSlots);
    CHECK_EQ(978992u, el.recordPlan.totalBytes);
    CHECK(el.cpuDriverAllowed);
    CHECK(el.doublesTeamsActive);

    // 3H + 1C
    slots[2] = makeCoopSlot(true, false, 2, 1u);
    game::coopClassifyPlayers(slots, true, mi.roster);
    game::coopEvaluateMatchEligibility(mi, el);
    CHECK_EQ(static_cast<u8>(game::kCoopMatchCoopTraining), el.mode);
    CHECK(!el.exactSavestates);
    CHECK(el.litePositionRestore);
    CHECK(el.recordingAllowed);
    CHECK(el.cpuDriverAllowed);

    // 4H (all human): cpuDriverAllowed must be false.
    slots[3] = makeCoopSlot(true, false, 3, 1u);
    game::coopClassifyPlayers(slots, true, mi.roster);
    game::coopEvaluateMatchEligibility(mi, el);
    CHECK_EQ(static_cast<u8>(game::kCoopMatchCoopTraining), el.mode);
    CHECK(!el.exactSavestates);
    CHECK(el.litePositionRestore);
    CHECK(el.recordingAllowed);
    CHECK(!el.cpuDriverAllowed);

    // Insufficient FighterTechqniq headroom degrades recording cleanly while preserving Lite Position Restore.
    mi.fighterTechqniqFreeBytes = 900000u;
    game::coopEvaluateMatchEligibility(mi, el);
    CHECK(el.interactiveLab);
    CHECK(!el.recordingAllowed);
    CHECK(el.litePositionRestore);
    mi.fighterTechqniqFreeBytes = game::kFtqUsableBytes;

    // Opted-in Offline VS without Co-Op opt-in -> read-only telemetry HUD only.
    mi.coopPracticeOptIn = false;
    mi.extraLoaded = true;
    game::coopEvaluateMatchEligibility(mi, el);
    CHECK(el.eligible);
    CHECK_EQ(static_cast<u8>(game::kCoopMatchOfflineVsHud), el.mode);
    CHECK(el.readOnlyHud);
    CHECK(!el.interactiveLab);
    CHECK(!el.exactSavestates);
    CHECK(!el.litePositionRestore);
    CHECK(!el.recordingAllowed);
    CHECK(!el.cpuDriverAllowed);
    CHECK(el.extraHudAllowed);

    mi.extraLoaded = false;
    game::coopEvaluateMatchEligibility(mi, el);
    CHECK(el.eligible);
    CHECK(!el.extraHudAllowed);
    mi.extraLoaded = true;

    // Opted-in VS Co-Op with 0 humans (4C CPU spectate) degrades safely to read-only HUD.
    mi.coopPracticeOptIn = true;
    for (int p = 0; p < 4; p++)
    {
        slots[p] = makeCoopSlot(true, true, -1, static_cast<u8>(p & 1));
    }
    game::coopClassifyPlayers(slots, true, mi.roster);
    game::coopEvaluateMatchEligibility(mi, el);
    CHECK_EQ(static_cast<u8>(game::kCoopMatchOfflineVsHud), el.mode);
    CHECK(el.readOnlyHud);
    CHECK(!el.interactiveLab);

    // Hard-blocks: offlineVsOptIn=false, non-sqVsMelee, Netplay, Replay, 0 fighters.
    slots[0] = makeCoopSlot(true, false, 0, 0u);
    game::coopClassifyPlayers(slots, true, mi.roster);

    mi.offlineVsOptIn = false;
    game::coopEvaluateMatchEligibility(mi, el);
    CHECK(!el.eligible);
    CHECK_EQ(static_cast<u8>(game::kCoopMatchBlocked), el.mode);
    mi.offlineVsOptIn = true;

    mi.isSqVsMelee = false;
    game::coopEvaluateMatchEligibility(mi, el);
    CHECK(!el.eligible);
    mi.isSqVsMelee = true;

    mi.isNetplay = true;
    game::coopEvaluateMatchEligibility(mi, el);
    CHECK(!el.eligible);
    mi.trainingMode = true;
    game::coopEvaluateMatchEligibility(mi, el);
    CHECK(!el.eligible);
    mi.isNetplay = false;

    mi.isReplay = true;
    game::coopEvaluateMatchEligibility(mi, el);
    CHECK(!el.eligible);
    mi.isReplay = false;

    mi.roster.activeCount = 0u;
    mi.roster.humanCount = 0u;
    mi.roster.cpuCount = 0u;
    game::coopEvaluateMatchEligibility(mi, el);
    CHECK(!el.eligible);
}
