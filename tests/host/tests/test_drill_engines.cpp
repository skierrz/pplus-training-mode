// Drill engine core tests (ledge, wavedash, L-cancel, float/DJC, powershield, RAR, DACUS, B-reverse, floorhug, footstool/AGT).
#include "extra/drill_core_engines.h"
#include "extra/drill_float_djc_core.h"
#include "extra/drill_float_ps_engines.h"
#include "extra/drill_powershield_core.h"
#include "extra/drill_pplus_tech_engines.h"
#include "host/test.h"
#include <math.h>
#include <stddef.h>
#include <string.h>

// ---- test_stage4a_core.cpp ----
namespace s4a_core_unit {
using namespace tm;
using namespace tm::extra;

namespace {
    LedgeFrameInput makeLedgeIn(s32 frame, s16 status, s16 prev)
    {
        LedgeFrameInput in;
        memset(&in, 0, sizeof(in));
        in.frame = frame;
        in.status = status;
        in.prevStatus = prev;
        in.motionKind = -1;
        return in;
    }

    void addLedgeEv(LedgeFrameInput& in, s16 prev, s16 status, s16 mot = -1, u8 air = 0)
    {
        LedgeStatusEv& e = in.events[in.eventCount++];
        e.prev = prev;
        e.status = status;
        e.motionKind = mot;
        e.airborne = air;
    }

    WdFrameInput makeWdIn(s32 frame, s16 status, s16 prev, float x, float y)
    {
        WdFrameInput in;
        memset(&in, 0, sizeof(in));
        in.frame = frame;
        in.status = status;
        in.prevStatus = prev;
        in.x = x;
        in.y = y;
        return in;
    }

    void addWdEv(WdFrameInput& in, s16 prev, s16 status, u32 flags = 0, u8 air = 0)
    {
        WdStatusEv& e = in.events[in.eventCount++];
        e.prev = prev;
        e.status = status;
        e.flags = flags;
        e.airborne = air;
    }

    LcFrameInput makeLcIn(s32 frame, s16 status, s16 prev)
    {
        LcFrameInput in;
        memset(&in, 0, sizeof(in));
        in.frame = frame;
        in.status = status;
        in.prevStatus = prev;
        in.motionKind = -1;
        return in;
    }

    void addLcEv(LcFrameInput& in, s16 prev, s16 status, s16 lc, s16 mot = 0x62)
    {
        LcStatusEv& e = in.events[in.eventCount++];
        e.prev = prev;
        e.status = status;
        e.lCancel = lc;
        e.motionKind = mot;
    }
}

// ---- Debug block layout sanity ---------------------------------------------

TEST(stage4a_core, debug_block_layout_and_alignment)
{
    CHECK_EQ(284u, static_cast<unsigned>(sizeof(CoreDrillDebugSlot)));
    CHECK_EQ(24u + 8u * 284u, static_cast<unsigned>(sizeof(CoreDrillDebugBlock)));
    CHECK_EQ(0x544D3443u, static_cast<unsigned>(kCoreDrillDebugMagic));
}

// ---- Engine 1: Ledgedash ---------------------------------------------------

TEST(stage4a_core, ledge_optimal_ledgedash_galint_breakdown_and_cells)
{
    LedgeCoreState st;
    ledgeCoreResetAll(st);

    // 6 frames of Cliff_Catch (0x74, xlu = 0) do not count as Cliff_Wait cells.
    for (s32 f = 1; f <= 6; f++)
    {
        LedgeFrameInput in = makeLedgeIn(f, game::kStatusCliffCatch, f == 1 ? game::kStatusFall : game::kStatusCliffCatch);
        if (f == 1)
        {
            addLedgeEv(in, game::kStatusFall, game::kStatusCliffCatch);
        }
        CHECK(!ledgeCoreStep(st, in));
    }
    CHECK_EQ(static_cast<int>(kLedgePhaseOnLedge), static_cast<int>(st.phase));
    CHECK_EQ(0, static_cast<int>(st.waitFrames));

    // Cliff_Wait Frame 1 (f=7): xlu = 31, RA-Bit[19] = 0, grab #1.
    {
        LedgeFrameInput in = makeLedgeIn(7, game::kStatusCliffWait, game::kStatusCliffCatch);
        in.xluFrames = 31;
        in.ledgeGrabCount = 1;
        in.neutralLatch = 0;
        addLedgeEv(in, game::kStatusCliffCatch, game::kStatusCliffWait);
        CHECK(!ledgeCoreStep(st, in));
    }
    // Cliff_Wait Frame 2 (f=8): xlu = 30, RA-Bit[19] latches 1 on neutral stick.
    {
        LedgeFrameInput in = makeLedgeIn(8, game::kStatusCliffWait, game::kStatusCliffWait);
        in.xluFrames = 30;
        in.ledgeGrabCount = 1;
        in.neutralLatch = 1;
        CHECK(!ledgeCoreStep(st, in));
    }
    // Cliff_Wait Frame 3 (f=9): optimal drop -> Fall (0x0E), xlu = 29.
    {
        LedgeFrameInput in = makeLedgeIn(9, game::kStatusFall, game::kStatusCliffWait);
        in.xluFrames = 29;
        in.airborne = 1;
        addLedgeEv(in, game::kStatusCliffWait, game::kStatusFall, -1, 1);
        CHECK(!ledgeCoreStep(st, in));
    }
    // Double jump (f=10): Jump_Aerial (0x0C), xlu = 28.
    {
        LedgeFrameInput in = makeLedgeIn(10, game::kStatusJumpAerial, game::kStatusFall);
        in.xluFrames = 28;
        in.airborne = 1;
        addLedgeEv(in, game::kStatusFall, game::kStatusJumpAerial, -1, 1);
        CHECK(!ledgeCoreStep(st, in));
    }
    // Frame-perfect airdodge -> immediate land into 0x19 (f=11), xlu = 27.
    {
        LedgeFrameInput in = makeLedgeIn(11, game::kStatusLandingFallSpecial, game::kStatusJumpAerial);
        in.xluFrames = 27;
        in.airborne = 0;
        in.stickX = 0.96f;
        in.stickY = -0.28f;
        addLedgeEv(in, game::kStatusJumpAerial, game::kStatusEscapeAir, -1, 1);
        addLedgeEv(in, game::kStatusEscapeAir, game::kStatusLandingFallSpecial, -1, 0);
        CHECK(!ledgeCoreStep(st, in));
    }
    // Remaining 9 frames of 10f landing lag (f=12..20), xlu = 26..18.
    for (s32 f = 12; f <= 20; f++)
    {
        LedgeFrameInput in = makeLedgeIn(f, game::kStatusLandingFallSpecial, game::kStatusLandingFallSpecial);
        in.xluFrames = 38 - f;
        in.airborne = 0;
        CHECK(!ledgeCoreStep(st, in));
    }
    // First grounded actionable frame (f=21): xlu = 17!
    {
        LedgeFrameInput in = makeLedgeIn(21, 0x00, game::kStatusLandingFallSpecial);
        in.xluFrames = 17;
        in.airborne = 0;
        in.actionable = 1;
        addLedgeEv(in, game::kStatusLandingFallSpecial, 0x00, -1, 0);
        CHECK(ledgeCoreStep(st, in));
    }

    CHECK_EQ(1u, st.seq);
    CHECK_EQ(static_cast<int>(kLedgeOutcomeLedgedash), static_cast<int>(st.last.outcome));
    CHECK_EQ(static_cast<int>(kLedgeFailNone), static_cast<int>(st.last.failFlags));
    CHECK_EQ(17, static_cast<int>(st.last.galint));
    CHECK_EQ(1, static_cast<int>(st.last.dropFrame));
    CHECK_EQ(2, static_cast<int>(st.last.cliffWaitFrames));
    CHECK_EQ(2, static_cast<int>(st.last.neutralLatchFrames));
    CHECK_EQ(1, static_cast<int>(st.last.fallFrames));
    CHECK_EQ(1, static_cast<int>(st.last.jumpFrames));
    CHECK_EQ(0, static_cast<int>(st.last.airdodgeAirFrames));
    CHECK_EQ(10, static_cast<int>(st.last.landingLagFrames));
    CHECK_EQ(14, static_cast<int>(st.last.cellCount));
    CHECK_EQ(static_cast<int>(kLedgeCellLedge), static_cast<int>(st.last.cells[0]));
    CHECK_EQ(static_cast<int>(kLedgeCellLedge), static_cast<int>(st.last.cells[1]));
    CHECK_EQ(static_cast<int>(kLedgeCellFall), static_cast<int>(st.last.cells[2]));
    CHECK_EQ(static_cast<int>(kLedgeCellJump), static_cast<int>(st.last.cells[3]));
    CHECK_EQ(static_cast<int>(kLedgeCellAirdodge), static_cast<int>(st.last.cells[4]));
    CHECK_EQ(static_cast<int>(kLedgeCellLanding), static_cast<int>(st.last.cells[5]));
    CHECK_NEAR(16.2602f, st.last.airdodgeAngle, 0.05f);
    CHECK_EQ(1, static_cast<int>(st.last.grabCount));
    CHECK_EQ(0, static_cast<int>(st.last.fromTether));
    CHECK_EQ(0, static_cast<int>(st.last.usedFly));
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.attempts));
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.successes));
    CHECK_EQ(17, static_cast<int>(st.stats.bestGalint));
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.streak));
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.bestStreak));
}

TEST(stage4a_core, ledge_negative_galint_late_drop_and_late_neutral_latch)
{
    LedgeCoreState st;
    ledgeCoreResetAll(st);

    // Hang for 20 frames in Cliff_Wait (xlu = 31..12); RA-Bit[19] doesn't latch until frame 4.
    for (s32 f = 1; f <= 20; f++)
    {
        LedgeFrameInput in = makeLedgeIn(f, game::kStatusCliffWait, f == 1 ? game::kStatusCliffCatch : game::kStatusCliffWait);
        in.xluFrames = 32 - f;
        in.ledgeGrabCount = 2;
        in.neutralLatch = f >= 4 ? 1 : 0;
        if (f == 1)
        {
            addLedgeEv(in, game::kStatusCliffCatch, game::kStatusCliffWait);
        }
        ledgeCoreStep(st, in);
    }
    // Drop on frame 21 (dropFrame = 21 - 3 + 1 = 19), jump f=22, airdodge f=23 (1f air), land f=24..33, act f=34.
    // Last intangible frame is f=31 (xlu=1); f=32..34 have xlu=0 -> galint = -(34 - 31) = -3.
    {
        LedgeFrameInput in = makeLedgeIn(21, game::kStatusFall, game::kStatusCliffWait);
        in.xluFrames = 11;
        in.airborne = 1;
        addLedgeEv(in, game::kStatusCliffWait, game::kStatusFall, -1, 1);
        ledgeCoreStep(st, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(22, game::kStatusJumpAerial, game::kStatusFall);
        in.xluFrames = 10;
        in.airborne = 1;
        addLedgeEv(in, game::kStatusFall, game::kStatusJumpAerial, -1, 1);
        ledgeCoreStep(st, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(23, game::kStatusEscapeAir, game::kStatusJumpAerial);
        in.xluFrames = 9;
        in.airborne = 1;
        in.stickX = 0.8f;
        in.stickY = -0.6f;
        addLedgeEv(in, game::kStatusJumpAerial, game::kStatusEscapeAir, -1, 1);
        ledgeCoreStep(st, in);
    }
    for (s32 f = 24; f <= 33; f++)
    {
        LedgeFrameInput in = makeLedgeIn(f, game::kStatusLandingFallSpecial,
                                         f == 24 ? game::kStatusEscapeAir : game::kStatusLandingFallSpecial);
        in.xluFrames = f <= 31 ? (32 - f) : 0;
        if (f == 24)
        {
            addLedgeEv(in, game::kStatusEscapeAir, game::kStatusLandingFallSpecial, -1, 0);
        }
        ledgeCoreStep(st, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(34, 0x00, game::kStatusLandingFallSpecial);
        in.xluFrames = 0;
        in.actionable = 1;
        addLedgeEv(in, game::kStatusLandingFallSpecial, 0x00, -1, 0);
        CHECK(ledgeCoreStep(st, in));
    }

    CHECK_EQ(static_cast<int>(kLedgeOutcomeLedgedash), static_cast<int>(st.last.outcome));
    CHECK_EQ(-3, static_cast<int>(st.last.galint));
    CHECK_EQ(19, static_cast<int>(st.last.dropFrame));
    CHECK_EQ(4, static_cast<int>(st.last.neutralLatchFrames));
    CHECK_EQ(1, static_cast<int>(st.last.airdodgeAirFrames));
    CHECK((st.last.failFlags & kLedgeFailLateDrop) != 0);
    CHECK((st.last.failFlags & kLedgeFailLateStickNeutral) != 0);
    CHECK((st.last.failFlags & kLedgeFailNoGalint) != 0);
    CHECK_EQ(0u, static_cast<unsigned>(st.stats.successes));
    CHECK_EQ(0u, static_cast<unsigned>(st.stats.streak));
}

TEST(stage4a_core, ledge_five_grab_limit_and_damage_fly_non_reset)
{
    LedgeCoreState st;
    ledgeCoreResetAll(st);

    // Grab #5 still grants xlu (no limit hit), then gets hit into Damage_Fly (0x45)
    // which does NOT reset LA-Basic[79] in P+ 3.2.1 (RSBE01.TXT:1052).
    {
        LedgeFrameInput in = makeLedgeIn(10, game::kStatusCliffWait, game::kStatusCliffCatch);
        in.xluFrames = 31;
        in.ledgeGrabCount = 5;
        addLedgeEv(in, game::kStatusCliffCatch, game::kStatusCliffWait);
        ledgeCoreStep(st, in);
        CHECK_EQ(0, static_cast<int>(st.noInvulnLimit));
        CHECK_EQ(0u, static_cast<unsigned>(st.stats.noInvulnGrabs));
    }
    {
        // Knocked into Damage_Fly (0x45) while on ledge -> aborts hang cleanly.
        LedgeFrameInput in = makeLedgeIn(11, 0x45, game::kStatusCliffWait);
        in.hitstun = 25;
        in.airborne = 1;
        in.ledgeGrabCount = 5;
        addLedgeEv(in, game::kStatusCliffWait, 0x45, -1, 1);
        ledgeCoreStep(st, in);
        CHECK_EQ(static_cast<int>(kLedgePhaseOff), static_cast<int>(st.phase));
    }
    // Next grab is #6 (LA-Basic[79] == 6, xlu == 0) -> immediate kLedgeFailNoInvulnLimit.
    {
        LedgeFrameInput in = makeLedgeIn(50, game::kStatusCliffWait, game::kStatusCliffCatch);
        in.xluFrames = 0;
        in.ledgeGrabCount = 6;
        addLedgeEv(in, game::kStatusCliffCatch, game::kStatusCliffWait);
        ledgeCoreStep(st, in);
        CHECK_EQ(1, static_cast<int>(st.noInvulnLimit));
        CHECK_EQ(1u, static_cast<unsigned>(st.stats.noInvulnGrabs));
        CHECK_EQ(6, static_cast<int>(st.grabCount));
    }
    // Complete ledgedash from grab #6 -> outcome = kLedgeOutcomeNoInvulnLimit, galint = 0.
    {
        LedgeFrameInput in = makeLedgeIn(51, game::kStatusCliffWait, game::kStatusCliffWait);
        in.xluFrames = 0;
        in.ledgeGrabCount = 6;
        in.neutralLatch = 1;
        ledgeCoreStep(st, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(52, game::kStatusFall, game::kStatusCliffWait);
        in.airborne = 1;
        addLedgeEv(in, game::kStatusCliffWait, game::kStatusFall, -1, 1);
        ledgeCoreStep(st, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(53, game::kStatusJumpAerial, game::kStatusFall);
        in.airborne = 1;
        addLedgeEv(in, game::kStatusFall, game::kStatusJumpAerial, -1, 1);
        ledgeCoreStep(st, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(54, game::kStatusLandingFallSpecial, game::kStatusJumpAerial);
        addLedgeEv(in, game::kStatusJumpAerial, game::kStatusEscapeAir, -1, 1);
        addLedgeEv(in, game::kStatusEscapeAir, game::kStatusLandingFallSpecial, -1, 0);
        ledgeCoreStep(st, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(64, 0x00, game::kStatusLandingFallSpecial);
        in.actionable = 1;
        addLedgeEv(in, game::kStatusLandingFallSpecial, 0x00, -1, 0);
        CHECK(ledgeCoreStep(st, in));
    }

    CHECK_EQ(static_cast<int>(kLedgeOutcomeNoInvulnLimit), static_cast<int>(st.last.outcome));
    CHECK((st.last.failFlags & kLedgeFailNoInvulnLimit) != 0);
    CHECK_EQ(1, static_cast<int>(st.last.noXlu));
    CHECK_EQ(0, static_cast<int>(st.last.galint));
    CHECK_EQ(6, static_cast<int>(st.last.grabCount));
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.noInvulnGrabs));
    CHECK_EQ(0u, static_cast<unsigned>(st.stats.successes));
}

TEST(stage4a_core, ledge_mid_rep_regrab_continues_cleanly_without_abort)
{
    LedgeCoreState st;
    ledgeCoreResetAll(st);

    // Grab #1 -> Cliff_Wait -> drop off ledge (Airborne) -> regrab directly into Cliff_Wait
    // (even without an intermediate CliffCatch event) -> complete ledgedash on grab #2.
    {
        LedgeFrameInput in = makeLedgeIn(10, game::kStatusCliffWait, game::kStatusCliffCatch);
        in.xluFrames = 31;
        in.ledgeGrabCount = 1;
        addLedgeEv(in, game::kStatusCliffCatch, game::kStatusCliffWait);
        CHECK(!ledgeCoreStep(st, in));
    }
    {
        LedgeFrameInput in = makeLedgeIn(11, game::kStatusCliffWait, game::kStatusCliffWait);
        in.xluFrames = 30;
        in.ledgeGrabCount = 1;
        in.neutralLatch = 1;
        CHECK(!ledgeCoreStep(st, in));
    }
    {
        LedgeFrameInput in = makeLedgeIn(12, game::kStatusFall, game::kStatusCliffWait);
        in.airborne = 1;
        in.xluFrames = 29;
        addLedgeEv(in, game::kStatusCliffWait, game::kStatusFall, -1, 1);
        CHECK(!ledgeCoreStep(st, in));
        CHECK_EQ(static_cast<int>(kLedgePhaseAirborne), static_cast<int>(st.phase));
    }
    // Regrab directly into Cliff_Wait on frame 45 (grab #2, fresh 31f XLU, no intermediate event).
    {
        LedgeFrameInput in = makeLedgeIn(45, game::kStatusCliffWait, game::kStatusJumpAerial);
        in.xluFrames = 31;
        in.ledgeGrabCount = 2;
        CHECK(!ledgeCoreStep(st, in));
        CHECK_EQ(0u, st.seq);
        CHECK_EQ(static_cast<int>(kLedgePhaseOnLedge), static_cast<int>(st.phase));
        CHECK_EQ(2, static_cast<int>(st.grabCount));
        CHECK_EQ(1, static_cast<int>(st.waitFrames));
    }
    {
        LedgeFrameInput in = makeLedgeIn(46, game::kStatusCliffWait, game::kStatusCliffWait);
        in.xluFrames = 30;
        in.ledgeGrabCount = 2;
        in.neutralLatch = 1;
        CHECK(!ledgeCoreStep(st, in));
    }
    {
        LedgeFrameInput in = makeLedgeIn(47, game::kStatusFall, game::kStatusCliffWait);
        in.airborne = 1;
        in.xluFrames = 29;
        addLedgeEv(in, game::kStatusCliffWait, game::kStatusFall, -1, 1);
        CHECK(!ledgeCoreStep(st, in));
    }
    {
        LedgeFrameInput in = makeLedgeIn(48, game::kStatusJumpAerial, game::kStatusFall);
        in.airborne = 1;
        in.xluFrames = 28;
        addLedgeEv(in, game::kStatusFall, game::kStatusJumpAerial, -1, 1);
        CHECK(!ledgeCoreStep(st, in));
    }
    {
        LedgeFrameInput in = makeLedgeIn(49, game::kStatusLandingFallSpecial, game::kStatusJumpAerial);
        in.xluFrames = 27;
        addLedgeEv(in, game::kStatusJumpAerial, game::kStatusEscapeAir, -1, 1);
        addLedgeEv(in, game::kStatusEscapeAir, game::kStatusLandingFallSpecial, -1, 0);
        CHECK(!ledgeCoreStep(st, in));
    }
    {
        LedgeFrameInput in = makeLedgeIn(59, 0x00, game::kStatusLandingFallSpecial);
        in.xluFrames = 17;
        in.actionable = 1;
        addLedgeEv(in, game::kStatusLandingFallSpecial, 0x00, -1, 0);
        CHECK(ledgeCoreStep(st, in));
    }
    CHECK_EQ(1u, st.seq);
    CHECK_EQ(static_cast<int>(kLedgeOutcomeLedgedash), static_cast<int>(st.last.outcome));
    CHECK_EQ(17, static_cast<int>(st.last.galint));
    CHECK_EQ(2, static_cast<int>(st.last.grabCount));
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.attempts));
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.successes));
}

TEST(stage4a_core, ledge_tourney_winner_quick_slow_and_xlu_strip)
{
    LedgeCoreState st;
    ledgeCoreResetAll(st);

    // Quick Tourney Winner (< 100%) with 0x7A -> Attack_Air (0x33) xlu strip.
    {
        LedgeFrameInput in = makeLedgeIn(1, game::kStatusCliffWait, game::kStatusCliffCatch);
        in.xluFrames = 31;
        in.ledgeGrabCount = 1;
        in.damage = 45.0f;
        addLedgeEv(in, game::kStatusCliffCatch, game::kStatusCliffWait);
        ledgeCoreStep(st, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(2, game::kStatusCliffJump1, game::kStatusCliffWait);
        in.xluFrames = 30;
        in.damage = 45.0f;
        addLedgeEv(in, game::kStatusCliffWait, game::kStatusCliffJump1, 0xDA, 0);
        ledgeCoreStep(st, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(12, game::kStatusCliffJump2, game::kStatusCliffJump1);
        in.xluFrames = 20;
        in.airborne = 1;
        in.damage = 45.0f;
        addLedgeEv(in, game::kStatusCliffJump1, game::kStatusCliffJump2, 0xDB, 1);
        ledgeCoreStep(st, in);
    }
    {
        // Aerial out of Cliff_Jump2 strips m_xluFrameGlobal to 0 (Ledge.asm:516-530).
        LedgeFrameInput in = makeLedgeIn(15, game::kStatusAttackAir, game::kStatusCliffJump2);
        in.xluFrames = 0;
        in.airborne = 1;
        addLedgeEv(in, game::kStatusCliffJump2, game::kStatusAttackAir, 0x62, 1);
        ledgeCoreStep(st, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(30, 0x00, game::kStatusLanding);
        in.xluFrames = 0;
        in.actionable = 1;
        addLedgeEv(in, game::kStatusLanding, 0x00, 0, 0);
        CHECK(ledgeCoreStep(st, in));
    }
    CHECK_EQ(static_cast<int>(kLedgeOutcomeTourneyWinner), static_cast<int>(st.last.outcome));
    CHECK_EQ(0, static_cast<int>(st.last.tourneyWinnerSlow));
    CHECK_EQ(1, static_cast<int>(st.last.ledgeJumpXluStripped));
    CHECK((st.last.failFlags & kLedgeFailLedgeJumpXluStrip) != 0);
    CHECK((st.last.failFlags & kLedgeFailTourneyWinnerSlow) == 0);
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.tourneyWinners));

    // Slow Tourney Winner (>= 100%).
    {
        LedgeFrameInput in = makeLedgeIn(40, game::kStatusCliffWait, game::kStatusCliffCatch);
        in.xluFrames = 31;
        in.ledgeGrabCount = 1;
        in.damage = 112.0f;
        addLedgeEv(in, game::kStatusCliffCatch, game::kStatusCliffWait);
        ledgeCoreStep(st, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(41, game::kStatusCliffJump1, game::kStatusCliffWait);
        in.xluFrames = 30;
        in.damage = 112.0f;
        addLedgeEv(in, game::kStatusCliffWait, game::kStatusCliffJump1, kLedgeMotCliffJumpSlow1, 0);
        ledgeCoreStep(st, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(60, game::kStatusCliffJump2, game::kStatusCliffJump1);
        in.airborne = 1;
        in.damage = 112.0f;
        addLedgeEv(in, game::kStatusCliffJump1, game::kStatusCliffJump2, kLedgeMotCliffJumpSlow2, 1);
        ledgeCoreStep(st, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(80, 0x00, game::kStatusLanding);
        in.actionable = 1;
        addLedgeEv(in, game::kStatusLanding, 0x00, 0, 0);
        CHECK(ledgeCoreStep(st, in));
    }
    CHECK_EQ(static_cast<int>(kLedgeOutcomeTourneyWinner), static_cast<int>(st.last.outcome));
    CHECK_EQ(1, static_cast<int>(st.last.tourneyWinnerSlow));
    CHECK((st.last.failFlags & kLedgeFailTourneyWinnerSlow) != 0);
    CHECK_EQ(2u, static_cast<unsigned>(st.stats.tourneyWinners));
}

TEST(stage4a_core, ledge_fast_tw_wavedash_and_aerial_interrupt_galint)
{
    LedgeCoreState st;
    ledgeCoreResetAll(st);

    // 1. Fast (<100%) Tourney Winner -> Wavedash landing with +10f GALINT counts as success.
    {
        LedgeFrameInput in = makeLedgeIn(1, game::kStatusCliffWait, game::kStatusCliffCatch);
        in.xluFrames = 31;
        in.ledgeGrabCount = 1;
        in.damage = 35.0f;
        addLedgeEv(in, game::kStatusCliffCatch, game::kStatusCliffWait);
        ledgeCoreStep(st, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(2, game::kStatusCliffJump1, game::kStatusCliffWait);
        in.xluFrames = 30;
        in.damage = 35.0f;
        addLedgeEv(in, game::kStatusCliffWait, game::kStatusCliffJump1, 0xDA, 0);
        ledgeCoreStep(st, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(8, game::kStatusCliffJump2, game::kStatusCliffJump1);
        in.xluFrames = 24;
        in.airborne = 1;
        in.damage = 35.0f;
        addLedgeEv(in, game::kStatusCliffJump1, game::kStatusCliffJump2, 0xDB, 1);
        ledgeCoreStep(st, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(10, game::kStatusEscapeAir, game::kStatusCliffJump2);
        in.xluFrames = 22;
        in.airborne = 1;
        in.stickX = 0.8f;
        in.stickY = -0.4f;
        addLedgeEv(in, game::kStatusCliffJump2, game::kStatusEscapeAir, -1, 1);
        ledgeCoreStep(st, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(11, game::kStatusLandingFallSpecial, game::kStatusEscapeAir);
        in.xluFrames = 21;
        addLedgeEv(in, game::kStatusEscapeAir, game::kStatusLandingFallSpecial, -1, 0);
        ledgeCoreStep(st, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(21, 0x00, game::kStatusLandingFallSpecial);
        in.xluFrames = 10;
        in.actionable = 1;
        addLedgeEv(in, game::kStatusLandingFallSpecial, 0x00, -1, 0);
        CHECK(ledgeCoreStep(st, in));
    }
    CHECK_EQ(static_cast<int>(kLedgeOutcomeTourneyWinner), static_cast<int>(st.last.outcome));
    CHECK_EQ(0, static_cast<int>(st.last.tourneyWinnerSlow));
    CHECK_EQ(10, static_cast<int>(st.last.galint));
    CHECK(ledgeResultIsSuccess(st.last));
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.successes));
    CHECK_EQ(0u, static_cast<unsigned>(st.stats.tourneyWinners));
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.streak));
    CHECK_EQ(1, static_cast<int>(st.stats.hasBestGalint));
    CHECK_EQ(10, static_cast<int>(st.stats.bestGalint));

    // 2. Aerial Interrupt / NIL (LandedNoDodge with +5f GALINT) also counts as success and continues streak.
    {
        LedgeFrameInput in = makeLedgeIn(40, game::kStatusCliffWait, game::kStatusCliffCatch);
        in.xluFrames = 31;
        in.ledgeGrabCount = 1;
        addLedgeEv(in, game::kStatusCliffCatch, game::kStatusCliffWait);
        ledgeCoreStep(st, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(43, game::kStatusFall, game::kStatusCliffWait);
        in.xluFrames = 28;
        in.airborne = 1;
        addLedgeEv(in, game::kStatusCliffWait, game::kStatusFall, -1, 1);
        ledgeCoreStep(st, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(44, game::kStatusJumpAerial, game::kStatusFall);
        in.xluFrames = 27;
        in.airborne = 1;
        addLedgeEv(in, game::kStatusFall, game::kStatusJumpAerial, -1, 1);
        ledgeCoreStep(st, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(45, game::kStatusAttackAir, game::kStatusJumpAerial);
        in.xluFrames = 26;
        in.airborne = 1;
        addLedgeEv(in, game::kStatusJumpAerial, game::kStatusAttackAir, -1, 1);
        ledgeCoreStep(st, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(50, game::kStatusLanding, game::kStatusAttackAir);
        in.xluFrames = 21;
        addLedgeEv(in, game::kStatusAttackAir, game::kStatusLanding, -1, 0);
        ledgeCoreStep(st, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(54, 0x00, game::kStatusLanding);
        in.xluFrames = 5;
        in.actionable = 1;
        addLedgeEv(in, game::kStatusLanding, 0x00, -1, 0);
        CHECK(ledgeCoreStep(st, in));
    }
    CHECK_EQ(static_cast<int>(kLedgeOutcomeLandedNoDodge), static_cast<int>(st.last.outcome));
    CHECK_EQ(5, static_cast<int>(st.last.galint));
    CHECK(ledgeResultIsSuccess(st.last));
    CHECK_EQ(2u, static_cast<unsigned>(st.stats.successes));
    CHECK_EQ(2u, static_cast<unsigned>(st.stats.streak));
    CHECK_EQ(2u, static_cast<unsigned>(st.stats.bestStreak));
    CHECK_EQ(10, static_cast<int>(st.stats.bestGalint));

    // 3. LandedNoDodge with 0f GALINT fails and breaks streak.
    {
        LedgeFrameInput in = makeLedgeIn(70, game::kStatusCliffWait, game::kStatusCliffCatch);
        in.xluFrames = 31;
        in.ledgeGrabCount = 1;
        addLedgeEv(in, game::kStatusCliffCatch, game::kStatusCliffWait);
        ledgeCoreStep(st, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(73, game::kStatusFall, game::kStatusCliffWait);
        in.xluFrames = 28;
        in.airborne = 1;
        addLedgeEv(in, game::kStatusCliffWait, game::kStatusFall, -1, 1);
        ledgeCoreStep(st, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(104, 0x00, game::kStatusLanding);
        in.xluFrames = 0;
        in.actionable = 1;
        addLedgeEv(in, game::kStatusLanding, 0x00, -1, 0);
        CHECK(ledgeCoreStep(st, in));
    }
    CHECK_EQ(static_cast<int>(kLedgeOutcomeLandedNoDodge), static_cast<int>(st.last.outcome));
    CHECK(st.last.galint <= 0);
    CHECK(!ledgeResultIsSuccess(st.last));
    CHECK_EQ(2u, static_cast<unsigned>(st.stats.successes));
    CHECK_EQ(0u, static_cast<unsigned>(st.stats.streak));

    // 4. Slow (>=100%) Tourney Winner fails even if xluFrames > 0 were ever present.
    LedgeResult slowTw;
    memset(&slowTw, 0, sizeof(slowTw));
    slowTw.outcome = kLedgeOutcomeTourneyWinner;
    slowTw.tourneyWinnerSlow = 1;
    slowTw.galint = 4;
    CHECK(!ledgeResultIsSuccess(slowTw));
}

TEST(stage4a_core, ledge_tether_entry_multijumper_fly_and_sd)
{
    LedgeCoreState st;
    ledgeCoreResetAll(st);

    // 1. Tether reel-in: Air_Lasso_Rewind (0x82) -> Cliff_Wait (0x75), then
    //    multi-jumper Fly (0x0D) ledgedash.
    {
        LedgeFrameInput in = makeLedgeIn(1, game::kStatusAirLassoRewind, 0x81);
        in.airborne = 1;
        ledgeCoreStep(st, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(2, game::kStatusCliffWait, game::kStatusAirLassoRewind);
        in.xluFrames = 31;
        in.ledgeGrabCount = 1;
        addLedgeEv(in, game::kStatusAirLassoRewind, game::kStatusCliffWait);
        ledgeCoreStep(st, in);
        CHECK_EQ(1, static_cast<int>(st.fromTether));
    }
    {
        LedgeFrameInput in = makeLedgeIn(3, game::kStatusCliffWait, game::kStatusCliffWait);
        in.xluFrames = 30;
        in.neutralLatch = 1;
        ledgeCoreStep(st, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(4, game::kStatusFall, game::kStatusCliffWait);
        in.xluFrames = 29;
        in.airborne = 1;
        addLedgeEv(in, game::kStatusCliffWait, game::kStatusFall, -1, 1);
        ledgeCoreStep(st, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(5, game::kStatusFly, game::kStatusFall);
        in.xluFrames = 28;
        in.airborne = 1;
        addLedgeEv(in, game::kStatusFall, game::kStatusFly, -1, 1);
        ledgeCoreStep(st, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(6, game::kStatusLandingFallSpecial, game::kStatusFly);
        in.xluFrames = 27;
        in.stickX = 0.9f;
        in.stickY = -0.35f;
        addLedgeEv(in, game::kStatusFly, game::kStatusEscapeAir, -1, 1);
        addLedgeEv(in, game::kStatusEscapeAir, game::kStatusLandingFallSpecial, -1, 0);
        ledgeCoreStep(st, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(16, 0x00, game::kStatusLandingFallSpecial);
        in.xluFrames = 17;
        in.actionable = 1;
        addLedgeEv(in, game::kStatusLandingFallSpecial, 0x00, -1, 0);
        CHECK(ledgeCoreStep(st, in));
    }
    CHECK_EQ(static_cast<int>(kLedgeOutcomeLedgedash), static_cast<int>(st.last.outcome));
    CHECK_EQ(1, static_cast<int>(st.last.fromTether));
    CHECK_EQ(1, static_cast<int>(st.last.usedFly));
    CHECK_EQ(1, static_cast<int>(st.last.jumpFrames));
    CHECK_EQ(static_cast<int>(kLedgeCellJump), static_cast<int>(st.last.cells[3]));
    CHECK_EQ(17, static_cast<int>(st.last.galint));

    // Verify 0x7E (Miss_Foot) is NOT treated as Air_Lasso!
    CHECK(!isLedgeTetherStatus(0x7E));
    CHECK(isLedgeTetherStatus(0x7F));
    CHECK(isLedgeTetherStatus(0x82));
    CHECK(isLedgeTetherStatus(0x83));

    // 2. SD detection: drop off ledge and enter Dead (0xBD).
    {
        LedgeFrameInput in = makeLedgeIn(30, game::kStatusCliffWait, game::kStatusCliffCatch);
        in.xluFrames = 31;
        in.ledgeGrabCount = 1;
        addLedgeEv(in, game::kStatusCliffCatch, game::kStatusCliffWait);
        ledgeCoreStep(st, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(33, game::kStatusFall, game::kStatusCliffWait);
        in.airborne = 1;
        addLedgeEv(in, game::kStatusCliffWait, game::kStatusFall, -1, 1);
        ledgeCoreStep(st, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(60, game::kStatusDead, game::kStatusFall);
        in.airborne = 1;
        addLedgeEv(in, game::kStatusFall, game::kStatusDead, -1, 1);
        CHECK(ledgeCoreStep(st, in));
    }
    CHECK_EQ(static_cast<int>(kLedgeOutcomeSd), static_cast<int>(st.last.outcome));
    CHECK((st.last.failFlags & kLedgeFailSd) != 0);
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.sds));
    CHECK_EQ(0u, static_cast<unsigned>(st.stats.streak));
}

// ---- Engine 2: Wavedash & Platform Waveland --------------------------------

TEST(stage4a_core, wavedash_pplus_stick_math_and_speed)
{
    // Shallowest downward stick outside 0.28 deadzone within radius 100: (96, -28).
    float sx = 0.0f, sy = 0.0f;
    wdNormalizeRawStick(96, -28, sx, sy);
    CHECK_NEAR(96.0f * 0.010325f, sx, 0.001f);
    CHECK_NEAR(-28.0f * 0.010325f, sy, 0.001f);
    CHECK_NEAR(16.2602f, wdStickAngleDeg(sx, sy), 0.05f);
    CHECK_NEAR(-16.2602f, wdSignedAngleDeg(sx, sy), 0.05f);
    // hypot(sx, sy) * 1.28 > 1.0 -> clamped to 1.0 * 3.1 = 3.1.
    CHECK_NEAR(3.1f, wdAirdodgeSpeed(sx, sy), 0.001f);

    // Deadzone: (96, -27) -> -27 * 0.010325 = -0.278775 < 0.28 -> Y snaps to 0!
    wdNormalizeRawStick(96, -27, sx, sy);
    CHECK_NEAR(0.0f, sy, 0.0001f);
    CHECK_NEAR(0.0f, wdStickAngleDeg(sx, sy), 0.001f);

    // Partial magnitude inside 1/1.28 radius: (0.5, 0.0) -> 0.5 * 1.28 * 3.1 = 1.984.
    CHECK_NEAR(0.5f * 1.28f * 3.1f, wdAirdodgeSpeed(0.5f, 0.0f), 0.001f);
    CHECK_NEAR(0.0f, wdAirdodgeSpeed(0.0f, 0.0f), 0.0001f);
}

TEST(stage4a_core, wavedash_frame1_grounded_and_platform_waveland_distinct)
{
    WdCoreState st;
    wdCoreResetAll(st);

    // 1. Frame-1 grounded wavedash on FD (0x0A -> 0x0B -> 0x21 -> 0x19) with slide distance.
    for (s32 f = 1; f <= 3; f++)
    {
        WdFrameInput in = makeWdIn(f, game::kStatusJumpSquat, f == 1 ? 0x00 : game::kStatusJumpSquat, 0.0f, 0.0f);
        in.buttons = (f <= 2) ? kWdCoreButtonJump : 0;
        if (f == 1)
        {
            addWdEv(in, 0x00, game::kStatusJumpSquat);
        }
        CHECK(!wdCoreStep(st, in));
    }
    // Frame 4: Jump -> Escape_Air -> Landing_Fall_Special all on frame 4!
    {
        WdFrameInput in = makeWdIn(4, game::kStatusLandingFallSpecial, game::kStatusJumpSquat, 2.5f, 0.0f);
        in.stickX = 0.96f;
        in.stickY = -0.28f;
        addWdEv(in, game::kStatusJumpSquat, game::kStatusJump, kWdCoreShortHopFlag, 1);
        addWdEv(in, game::kStatusJump, game::kStatusEscapeAir, 0, 1);
        addWdEv(in, game::kStatusEscapeAir, game::kStatusLandingFallSpecial, 0, 0);
        CHECK(!wdCoreStep(st, in));
    }
    // Slide across 10 frames of 0x19 from x=2.5 to x=18.5, actionable on frame 14.
    for (s32 f = 5; f <= 13; f++)
    {
        WdFrameInput in = makeWdIn(f, game::kStatusLandingFallSpecial, game::kStatusLandingFallSpecial, 2.5f + (f - 4) * 1.6f, 0.0f);
        CHECK(!wdCoreStep(st, in));
    }
    {
        WdFrameInput in = makeWdIn(14, 0x00, game::kStatusLandingFallSpecial, 18.5f, 0.0f);
        in.actionable = 1;
        addWdEv(in, game::kStatusLandingFallSpecial, 0x00);
        CHECK(wdCoreStep(st, in));
    }

    CHECK_EQ(static_cast<int>(kWdKindWavedash), static_cast<int>(st.last.kind));
    CHECK_EQ(static_cast<int>(kWdOutcomeSuccess), static_cast<int>(st.last.outcome));
    CHECK_EQ(1, static_cast<int>(st.last.jumpsquatToDodge));
    CHECK_EQ(2, static_cast<int>(st.last.jumpHoldFrames));
    CHECK_EQ(1, static_cast<int>(st.last.shortHop));
    CHECK_EQ(0, static_cast<int>(st.last.onPlatform));
    CHECK_NEAR(16.2602f, st.last.angleDeg, 0.05f);
    CHECK_NEAR(16.0f, st.last.slideDistance, 0.01f);
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.wdAttempts));
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.wdSuccesses));
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.wdPerfect));
    CHECK_EQ(0u, static_cast<unsigned>(st.stats.wlAttempts));

    // 2. Platform waveland on Battlefield: jump from y=0.0 up onto platform at y=27.2!
    {
        WdFrameInput in = makeWdIn(20, game::kStatusJumpSquat, 0x00, 10.0f, 0.0f);
        addWdEv(in, 0x00, game::kStatusJumpSquat);
        wdCoreStep(st, in);
    }
    {
        WdFrameInput in = makeWdIn(23, game::kStatusJump, game::kStatusJumpSquat, 10.0f, 1.0f);
        in.airborne = 1;
        addWdEv(in, game::kStatusJumpSquat, game::kStatusJump, 0, 1);
        wdCoreStep(st, in);
    }
    // 14 frames later (f=37), fighter reaches platform height and airdodges onto it (frame-1 waveland).
    {
        WdFrameInput in = makeWdIn(37, game::kStatusLandingFallSpecial, game::kStatusJump, -22.0f, 27.2f);
        in.onPlatform = 1;
        in.stickX = -0.92f;
        in.stickY = -0.35f;
        addWdEv(in, game::kStatusJump, game::kStatusEscapeAir, 0, 1);
        addWdEv(in, game::kStatusEscapeAir, game::kStatusLandingFallSpecial, 0, 0);
        CHECK(!wdCoreStep(st, in));
    }
    {
        WdFrameInput in = makeWdIn(47, 0x00, game::kStatusLandingFallSpecial, -35.0f, 27.2f);
        in.actionable = 1;
        addWdEv(in, game::kStatusLandingFallSpecial, 0x00);
        CHECK(wdCoreStep(st, in));
    }

    CHECK_EQ(static_cast<int>(kWdKindWaveland), static_cast<int>(st.last.kind));
    CHECK_EQ(static_cast<int>(kWdOutcomeSuccess), static_cast<int>(st.last.outcome));
    CHECK_EQ(1, static_cast<int>(st.last.airdodgeAirFrames));
    CHECK_EQ(1, static_cast<int>(st.last.onPlatform));
    CHECK_NEAR(13.0f, st.last.slideDistance, 0.01f);
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.wdAttempts)); // unchanged!
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.wlAttempts));
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.wlSuccesses));
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.wlPerfect));

    // 3. Fall-based waveland with 2f airborne airdodge (non-perfect).
    {
        WdFrameInput in = makeWdIn(60, game::kStatusEscapeAir, game::kStatusFall, 0.0f, 30.0f);
        in.airborne = 1;
        in.stickX = 0.85f;
        in.stickY = -0.50f;
        addWdEv(in, game::kStatusFall, game::kStatusEscapeAir, 0, 1);
        wdCoreStep(st, in);
    }
    {
        WdFrameInput in = makeWdIn(61, game::kStatusLandingFallSpecial, game::kStatusEscapeAir, 2.0f, 27.2f);
        in.onPlatform = 1;
        addWdEv(in, game::kStatusEscapeAir, game::kStatusLandingFallSpecial, 0, 0);
        wdCoreStep(st, in);
    }
    {
        WdFrameInput in = makeWdIn(71, 0x00, game::kStatusLandingFallSpecial, 10.0f, 27.2f);
        in.actionable = 1;
        addWdEv(in, game::kStatusLandingFallSpecial, 0x00);
        CHECK(wdCoreStep(st, in));
    }
    CHECK_EQ(static_cast<int>(kWdKindWaveland), static_cast<int>(st.last.kind));
    CHECK_EQ(2, static_cast<int>(st.last.airdodgeAirFrames));
    CHECK_EQ(2u, static_cast<unsigned>(st.stats.wlSuccesses));
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.wlPerfect));
}

TEST(stage4a_core, wavedash_all_four_miss_classifications)
{
    WdCoreState st;
    wdCoreResetAll(st);

    // 1. kWdMissUpwardAirdodge: 0x0A -> 0x0B -> 0x21 -> 0x10 (Fall_Special without 0x19).
    {
        WdFrameInput in = makeWdIn(1, game::kStatusJumpSquat, 0x00, 0.0f, 0.0f);
        addWdEv(in, 0x00, game::kStatusJumpSquat);
        wdCoreStep(st, in);
    }
    {
        WdFrameInput in = makeWdIn(4, game::kStatusEscapeAir, game::kStatusJumpSquat, 0.0f, 2.0f);
        in.airborne = 1;
        in.stickX = 0.7f;
        in.stickY = 0.7f;
        addWdEv(in, game::kStatusJumpSquat, game::kStatusJump, 0, 1);
        addWdEv(in, game::kStatusJump, game::kStatusEscapeAir, 0, 1);
        wdCoreStep(st, in);
    }
    {
        WdFrameInput in = makeWdIn(32, game::kStatusFallSpecial, game::kStatusEscapeAir, 10.0f, 15.0f);
        in.airborne = 1;
        addWdEv(in, game::kStatusEscapeAir, game::kStatusFallSpecial, 0, 1);
        CHECK(wdCoreStep(st, in));
    }
    CHECK_EQ(static_cast<int>(kWdMissUpwardAirdodge), static_cast<int>(st.last.outcome));
    CHECK_EQ(static_cast<int>(kWdKindWavedash), static_cast<int>(st.last.kind));

    // 2. Zair / Air_Lasso (0x7F): valid movement weave, must NOT fail or break streak.
    {
        WdFrameInput in = makeWdIn(40, game::kStatusJumpSquat, 0x00, 0.0f, 0.0f);
        addWdEv(in, 0x00, game::kStatusJumpSquat);
        wdCoreStep(st, in);
    }
    {
        u16 attemptsBefore = st.stats.wdAttempts;
        WdFrameInput in = makeWdIn(43, game::kStatusAirLasso, game::kStatusJumpSquat, 0.0f, 2.0f);
        in.airborne = 1;
        addWdEv(in, game::kStatusJumpSquat, game::kStatusJump, 0, 1);
        addWdEv(in, game::kStatusJump, game::kStatusAirLasso, 0, 1);
        CHECK(!wdCoreStep(st, in));
        CHECK_EQ(attemptsBefore, st.stats.wdAttempts);
        CHECK_EQ(static_cast<int>(kWdPhaseIdle), static_cast<int>(st.phase));
    }

    // 3. kWdMissLateAirdodge: landed in Landing (0x16) and pressed guard 2f later.
    {
        WdFrameInput in = makeWdIn(60, game::kStatusJumpSquat, 0x00, 0.0f, 0.0f);
        addWdEv(in, 0x00, game::kStatusJumpSquat);
        wdCoreStep(st, in);
    }
    {
        WdFrameInput in = makeWdIn(63, game::kStatusJump, game::kStatusJumpSquat, 0.0f, 2.0f);
        in.airborne = 1;
        addWdEv(in, game::kStatusJumpSquat, game::kStatusJump, kWdCoreShortHopFlag, 1);
        wdCoreStep(st, in);
    }
    {
        WdFrameInput in = makeWdIn(75, game::kStatusLanding, game::kStatusJump, 0.0f, 0.0f);
        addWdEv(in, game::kStatusJump, game::kStatusLanding, 0, 0);
        CHECK(!wdCoreStep(st, in));
    }
    {
        WdFrameInput in = makeWdIn(77, game::kStatusGuardOn, game::kStatusLanding, 0.0f, 0.0f);
        in.guardEdge = 1;
        addWdEv(in, game::kStatusLanding, game::kStatusGuardOn, 0, 0);
        CHECK(wdCoreStep(st, in));
    }
    CHECK_EQ(static_cast<int>(kWdMissLateAirdodge), static_cast<int>(st.last.outcome));

    // 4. Empty repositioning jump (no guard pressed in JumpSquat or on landing)
    // aborts quietly without incrementing attempts or breaking streaks.
    {
        WdFrameInput in = makeWdIn(90, game::kStatusJumpSquat, 0x00, 0.0f, 0.0f);
        addWdEv(in, 0x00, game::kStatusJumpSquat);
        wdCoreStep(st, in);
    }
    {
        WdFrameInput in = makeWdIn(93, game::kStatusJump, game::kStatusJumpSquat, 0.0f, 2.0f);
        in.airborne = 1;
        addWdEv(in, game::kStatusJumpSquat, game::kStatusJump, kWdCoreShortHopFlag, 1);
        wdCoreStep(st, in);
    }
    {
        WdFrameInput in = makeWdIn(105, game::kStatusLanding, game::kStatusJump, 0.0f, 0.0f);
        addWdEv(in, game::kStatusJump, game::kStatusLanding, 0, 0);
        CHECK(!wdCoreStep(st, in));
    }
    for (s32 f = 106; f <= 111; f++)
    {
        WdFrameInput in = makeWdIn(f, 0x00, f == 106 ? game::kStatusLanding : 0x00, 0.0f, 0.0f);
        CHECK(!wdCoreStep(st, in));
    }
    CHECK_EQ(static_cast<int>(kWdPhaseIdle), static_cast<int>(st.phase));
    CHECK_EQ(2u, static_cast<unsigned>(st.stats.wdAttempts));
    CHECK_EQ(0u, static_cast<unsigned>(st.stats.wdSuccesses));
}

TEST(stage4a_core, wavedash_early_guard_in_squat_measures_exact_frames_before_takeoff)
{
    WdCoreState st;
    wdCoreResetAll(st);

    // 1. Guard pressed 1f before takeoff (frame 3 of 3f Jump_Squat, takeoff on frame 4).
    for (s32 f = 1; f <= 3; f++)
    {
        WdFrameInput in = makeWdIn(f, game::kStatusJumpSquat, f == 1 ? 0x00 : game::kStatusJumpSquat, 0.0f, 0.0f);
        if (f == 1)
        {
            addWdEv(in, 0x00, game::kStatusJumpSquat);
        }
        if (f == 3)
        {
            in.guardEdge = 1;
        }
        CHECK(!wdCoreStep(st, in));
    }
    {
        WdFrameInput in = makeWdIn(4, game::kStatusJump, game::kStatusJumpSquat, 0.0f, 2.0f);
        in.airborne = 1;
        addWdEv(in, game::kStatusJumpSquat, game::kStatusJump, kWdCoreShortHopFlag, 1);
        CHECK(!wdCoreStep(st, in));
    }
    {
        WdFrameInput in = makeWdIn(16, game::kStatusLanding, game::kStatusJump, 0.0f, 0.0f);
        addWdEv(in, game::kStatusJump, game::kStatusLanding, 0, 0);
        CHECK(!wdCoreStep(st, in));
    }
    for (s32 f = 17; f <= 21; f++)
    {
        WdFrameInput in = makeWdIn(f, 0x00, game::kStatusLanding, 0.0f, 0.0f);
        CHECK(!wdCoreStep(st, in));
    }
    {
        WdFrameInput in = makeWdIn(22, 0x00, 0x00, 0.0f, 0.0f);
        CHECK(wdCoreStep(st, in));
    }
    CHECK_EQ(static_cast<int>(kWdMissNoAirdodge), static_cast<int>(st.last.outcome));
    CHECK_EQ(1, static_cast<int>(st.last.earlyGuardInSquat));
    CHECK_EQ(1, static_cast<int>(st.last.earlyGuardFrames));

    // 2. Guard pressed 3f before takeoff (frame 30 of 3f Jump_Squat, takeoff on frame 33).
    for (s32 f = 30; f <= 32; f++)
    {
        WdFrameInput in = makeWdIn(f, game::kStatusJumpSquat, f == 30 ? 0x00 : game::kStatusJumpSquat, 0.0f, 0.0f);
        if (f == 30)
        {
            addWdEv(in, 0x00, game::kStatusJumpSquat);
            in.guardEdge = 1;
        }
        CHECK(!wdCoreStep(st, in));
    }
    {
        WdFrameInput in = makeWdIn(33, game::kStatusJump, game::kStatusJumpSquat, 0.0f, 2.0f);
        in.airborne = 1;
        addWdEv(in, game::kStatusJumpSquat, game::kStatusJump, kWdCoreShortHopFlag, 1);
        CHECK(!wdCoreStep(st, in));
    }
    {
        WdFrameInput in = makeWdIn(45, game::kStatusLanding, game::kStatusJump, 0.0f, 0.0f);
        addWdEv(in, game::kStatusJump, game::kStatusLanding, 0, 0);
        CHECK(!wdCoreStep(st, in));
    }
    for (s32 f = 46; f <= 50; f++)
    {
        WdFrameInput in = makeWdIn(f, 0x00, game::kStatusLanding, 0.0f, 0.0f);
        CHECK(!wdCoreStep(st, in));
    }
    {
        WdFrameInput in = makeWdIn(51, 0x00, 0x00, 0.0f, 0.0f);
        CHECK(wdCoreStep(st, in));
    }
    CHECK_EQ(static_cast<int>(kWdMissNoAirdodge), static_cast<int>(st.last.outcome));
    CHECK_EQ(1, static_cast<int>(st.last.earlyGuardInSquat));
    CHECK_EQ(3, static_cast<int>(st.last.earlyGuardFrames));
}

// ---- Engine 3: L-Cancel ----------------------------------------------------

TEST(stage4a_core, lcancel_whiff_hit_shield_digital_light_and_zpress)
{
    LcCoreState st;
    lcCoreResetAll(st);

    // 1. Whiff manual digital L-cancel (frame 3/7 -> LA-Basic[90] = 5 on landing).
    {
        LcFrameInput in = makeLcIn(1, game::kStatusAttackAir, 0x0B);
        addLcEv(in, 0x0B, game::kStatusAttackAir, 0);
        lcCoreStep(st, in);
    }
    {
        LcFrameInput in = makeLcIn(5, game::kStatusAttackAir, game::kStatusAttackAir);
        in.digitalGuardEdge = 1;
        in.lCancelCounter = 7;
        lcCoreStep(st, in);
    }
    {
        LcFrameInput in = makeLcIn(7, game::kStatusLandingAttackAir, game::kStatusAttackAir);
        addLcEv(in, game::kStatusAttackAir, game::kStatusLandingAttackAir, 5, 0x62);
        CHECK(lcCoreStep(st, in));
    }
    CHECK_EQ(static_cast<int>(kLcSuccessManual), static_cast<int>(st.last.outcome));
    CHECK_EQ(static_cast<int>(kLcContextWhiff), static_cast<int>(st.last.context));
    CHECK_EQ(static_cast<int>(kLcInputDigital), static_cast<int>(st.last.inputKind));
    CHECK_EQ(3, static_cast<int>(st.last.pressFrame));
    CHECK_EQ(0, static_cast<int>(st.last.lightPress));
    CHECK_EQ(0, static_cast<int>(st.last.zPress));

    // 2. Hit context with hitlag + analog light-press (LA-Basic[77] == 1, counter = 8 in hitlag).
    {
        LcFrameInput in = makeLcIn(20, game::kStatusAttackAir, 0x0B);
        addLcEv(in, 0x0B, game::kStatusAttackAir, 0);
        lcCoreStep(st, in);
    }
    {
        LcFrameInput in = makeLcIn(24, game::kStatusAttackAir, game::kStatusAttackAir);
        in.dealtHit = 1;
        in.attackActive = 1;
        in.hitlag = 6;
        in.analogLRState = 1;
        in.lCancelCounter = 8;
        lcCoreStep(st, in);
    }
    {
        LcFrameInput in = makeLcIn(30, game::kStatusLandingAttackAir, game::kStatusAttackAir);
        addLcEv(in, game::kStatusAttackAir, game::kStatusLandingAttackAir, 7, 0x63);
        CHECK(lcCoreStep(st, in));
    }
    CHECK_EQ(static_cast<int>(kLcSuccessManual), static_cast<int>(st.last.outcome));
    CHECK_EQ(static_cast<int>(kLcContextHit), static_cast<int>(st.last.context));
    CHECK_EQ(static_cast<int>(kLcInputLightPress), static_cast<int>(st.last.inputKind));
    CHECK_EQ(1, static_cast<int>(st.last.lightPress));
    CHECK_EQ(1, static_cast<int>(st.last.pressFrame));
    CHECK_EQ(1, static_cast<int>(st.last.hitlagFrames));

    // 3. Shield context with Z-press (MASK_GUARD + MASK_ATTACK rising edge together).
    {
        LcFrameInput in = makeLcIn(50, game::kStatusAttackAir, 0x0B);
        addLcEv(in, 0x0B, game::kStatusAttackAir, 0);
        lcCoreStep(st, in);
    }
    {
        LcFrameInput in = makeLcIn(54, game::kStatusAttackAir, game::kStatusAttackAir);
        in.dealtShield = 1;
        in.hitlag = 5;
        in.digitalGuardEdge = 1;
        in.digitalAttackEdge = 1;
        in.lCancelCounter = 8;
        lcCoreStep(st, in);
    }
    {
        LcFrameInput in = makeLcIn(61, game::kStatusLandingAttackAir, game::kStatusAttackAir);
        addLcEv(in, game::kStatusAttackAir, game::kStatusLandingAttackAir, 2, 0x64);
        CHECK(lcCoreStep(st, in));
    }
    CHECK_EQ(static_cast<int>(kLcSuccessManual), static_cast<int>(st.last.outcome));
    CHECK_EQ(static_cast<int>(kLcContextShield), static_cast<int>(st.last.context));
    CHECK_EQ(static_cast<int>(kLcInputZPress), static_cast<int>(st.last.inputKind));
    CHECK_EQ(1, static_cast<int>(st.last.zPress));
    CHECK_EQ(6, static_cast<int>(st.last.pressFrame));

    CHECK_EQ(3u, static_cast<unsigned>(st.stats.total));
    CHECK_EQ(3u, static_cast<unsigned>(st.stats.successes));
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.whiffHits));
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.whiffTotal));
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.hitHits));
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.hitTotal));
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.shieldHits));
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.shieldTotal));
    CHECK_EQ(3u, static_cast<unsigned>(st.stats.streak));
    CHECK_EQ(3u, static_cast<unsigned>(st.stats.bestStreak));
}

TEST(stage4a_core, lcancel_early_late_nopress_alc_and_autocancel)
{
    LcCoreState st;
    lcCoreResetAll(st);

    // 1. Early miss: pressed 3 non-hitlag frames too early (LA-Basic[90] == -2 at landing).
    {
        LcFrameInput in = makeLcIn(1, game::kStatusAttackAir, 0x0B);
        addLcEv(in, 0x0B, game::kStatusAttackAir, 0);
        lcCoreStep(st, in);
    }
    {
        LcFrameInput in = makeLcIn(2, game::kStatusAttackAir, game::kStatusAttackAir);
        in.digitalGuardEdge = 1;
        in.lCancelCounter = 7;
        lcCoreStep(st, in);
    }
    {
        LcFrameInput in = makeLcIn(11, game::kStatusLandingAttackAir, game::kStatusAttackAir);
        addLcEv(in, game::kStatusAttackAir, game::kStatusLandingAttackAir, -2);
        CHECK(lcCoreStep(st, in));
    }
    CHECK_EQ(static_cast<int>(kLcMissEarly), static_cast<int>(st.last.outcome));
    CHECK_EQ(3, static_cast<int>(st.last.earlyFrames));
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.earlyMisses));
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.total));

    // 2. Late miss: missed on landing (f=25), then fresh shield press at f=28 (+3f late).
    {
        LcFrameInput in = makeLcIn(20, game::kStatusAttackAir, 0x0B);
        addLcEv(in, 0x0B, game::kStatusAttackAir, 0);
        lcCoreStep(st, in);
    }
    {
        // Note: LA-Basic[90] decrements negative even with no press!
        LcFrameInput in = makeLcIn(25, game::kStatusLandingAttackAir, game::kStatusAttackAir);
        addLcEv(in, game::kStatusAttackAir, game::kStatusLandingAttackAir, -5);
        CHECK(lcCoreStep(st, in));
        CHECK_EQ(static_cast<int>(kLcMissNoPress), static_cast<int>(st.last.outcome));
        CHECK_EQ(2u, static_cast<unsigned>(st.stats.total));
    }
    {
        LcFrameInput in = makeLcIn(28, game::kStatusLandingAttackAir, game::kStatusLandingAttackAir);
        in.digitalGuardEdge = 1;
        CHECK(lcCoreStep(st, in));
    }
    CHECK_EQ(static_cast<int>(kLcMissLate), static_cast<int>(st.last.outcome));
    CHECK_EQ(3, static_cast<int>(st.last.lateFrames));
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.lateMisses));
    CHECK_EQ(2u, static_cast<unsigned>(st.stats.total)); // NOT double-counted!

    // 3. Pure No-Press miss: no press for > 10f in 0x18.
    {
        LcFrameInput in = makeLcIn(40, game::kStatusAttackAir, 0x0B);
        addLcEv(in, 0x0B, game::kStatusAttackAir, 0);
        lcCoreStep(st, in);
    }
    {
        LcFrameInput in = makeLcIn(45, game::kStatusLandingAttackAir, game::kStatusAttackAir);
        addLcEv(in, game::kStatusAttackAir, game::kStatusLandingAttackAir, -5);
        CHECK(lcCoreStep(st, in));
    }
    {
        // Press at +11f is outside 1..10f late window.
        LcFrameInput in = makeLcIn(56, game::kStatusLandingAttackAir, game::kStatusLandingAttackAir);
        in.digitalGuardEdge = 1;
        CHECK(!lcCoreStep(st, in));
    }
    CHECK_EQ(static_cast<int>(kLcMissNoPress), static_cast<int>(st.last.outcome));
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.lateMisses));

    // 4. Auto L-Cancel (ALC = 1, 3f Buffer = 1) with no manual press -> kLcSuccessAuto.
    {
        LcFrameInput in = makeLcIn(70, game::kStatusAttackAir, 0x0B);
        in.autoLCancelActive = 1;
        in.inputBuffer3fActive = 1;
        addLcEv(in, 0x0B, game::kStatusAttackAir, 0);
        lcCoreStep(st, in);
    }
    {
        LcFrameInput in = makeLcIn(75, game::kStatusLandingAttackAir, game::kStatusAttackAir);
        in.autoLCancelActive = 1;
        in.inputBuffer3fActive = 1;
        addLcEv(in, game::kStatusAttackAir, game::kStatusLandingAttackAir, -5);
        CHECK(lcCoreStep(st, in));
    }
    CHECK_EQ(static_cast<int>(kLcSuccessAuto), static_cast<int>(st.last.outcome));
    CHECK_EQ(1, static_cast<int>(st.last.autoLCancelActive));
    CHECK_EQ(1, static_cast<int>(st.last.inputBuffer3fActive));
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.autoSuccesses));
    CHECK_EQ(0u, static_cast<unsigned>(st.stats.successes));

    // 5. Autocanceled aerial (0x33 -> 0x16 Landing): does NOT increment stats.total.
    u16 totalBefore = st.stats.total;
    {
        LcFrameInput in = makeLcIn(90, game::kStatusAttackAir, 0x0B);
        addLcEv(in, 0x0B, game::kStatusAttackAir, 0);
        lcCoreStep(st, in);
    }
    {
        LcFrameInput in = makeLcIn(96, game::kStatusLanding, game::kStatusAttackAir);
        addLcEv(in, game::kStatusAttackAir, game::kStatusLanding, 0);
        CHECK(lcCoreStep(st, in));
    }
    CHECK_EQ(static_cast<int>(kLcAutoCanceled), static_cast<int>(st.last.outcome));
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.autoCanceled));
    CHECK_EQ(totalBefore, st.stats.total);
}

// ---- Multi-fighter isolation & savestate transient reset -------------------

TEST(stage4a_core, multi_fighter_four_slots_and_savestate_transient_reset)
{
    LedgeCoreState ledge[4];
    WdCoreState wd[4];
    LcCoreState lc[4];
    for (int p = 0; p < 4; p++)
    {
        ledgeCoreResetAll(ledge[p]);
        wdCoreResetAll(wd[p]);
        lcCoreResetAll(lc[p]);
    }

    // Slot 2 (P3) completes a valid L-cancel while Slot 0 (P1) is mid-aerial and
    // Slot 3 (P4) is mid-ledge-hang.
    {
        LcFrameInput in0 = makeLcIn(10, game::kStatusAttackAir, 0x0B);
        addLcEv(in0, 0x0B, game::kStatusAttackAir, 0);
        lcCoreStep(lc[0], in0);

        LcFrameInput in2 = makeLcIn(10, game::kStatusAttackAir, 0x0B);
        addLcEv(in2, 0x0B, game::kStatusAttackAir, 0);
        lcCoreStep(lc[2], in2);
        LcFrameInput in2b = makeLcIn(12, game::kStatusLandingAttackAir, game::kStatusAttackAir);
        in2b.digitalGuardEdge = 1;
        addLcEv(in2b, game::kStatusAttackAir, game::kStatusLandingAttackAir, 7);
        CHECK(lcCoreStep(lc[2], in2b));

        LedgeFrameInput in3 = makeLedgeIn(10, game::kStatusCliffWait, game::kStatusCliffCatch);
        in3.xluFrames = 31;
        in3.ledgeGrabCount = 1;
        addLedgeEv(in3, game::kStatusCliffCatch, game::kStatusCliffWait);
        ledgeCoreStep(ledge[3], in3);

        WdFrameInput in1 = makeWdIn(10, game::kStatusJumpSquat, 0x00, 0.0f, 0.0f);
        addWdEv(in1, 0x00, game::kStatusJumpSquat);
        wdCoreStep(wd[1], in1);
    }

    CHECK_EQ(1u, static_cast<unsigned>(lc[2].stats.successes));
    CHECK_EQ(0u, static_cast<unsigned>(lc[0].stats.successes));
    CHECK_EQ(1, static_cast<int>(lc[0].inAerial));
    CHECK_EQ(static_cast<int>(kLedgePhaseOnLedge), static_cast<int>(ledge[3].phase));
    CHECK_EQ(static_cast<int>(kWdPhaseSquat), static_cast<int>(wd[1].phase));

    // Savestate load transient reset clears in-progress watches across all slots
    // while keeping completed stats intact.
    for (int p = 0; p < 4; p++)
    {
        ledgeCoreResetTransient(ledge[p]);
        wdCoreResetTransient(wd[p]);
        lcCoreResetTransient(lc[p]);
    }
    CHECK_EQ(0, static_cast<int>(lc[0].inAerial));
    CHECK_EQ(static_cast<int>(kLedgePhaseOff), static_cast<int>(ledge[3].phase));
    CHECK_EQ(static_cast<int>(kWdPhaseIdle), static_cast<int>(wd[1].phase));
    CHECK_EQ(1u, static_cast<unsigned>(lc[2].stats.successes));
}

TEST(stage4a_core, edge_cases_special_xlu_strip_alc_manual_priority_and_platform_wavedash)
{
    // 1. Tourney Winner 0x7A -> SpecialN (0x112) strips xlu, plus Cliff_Climb (0x77) OtherGetup.
    LedgeCoreState ls;
    ledgeCoreResetAll(ls);
    {
        LedgeFrameInput in = makeLedgeIn(1, game::kStatusCliffWait, game::kStatusCliffCatch);
        in.xluFrames = 31;
        in.ledgeGrabCount = 1;
        addLedgeEv(in, game::kStatusCliffCatch, game::kStatusCliffWait);
        ledgeCoreStep(ls, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(2, game::kStatusCliffJump1, game::kStatusCliffWait);
        in.xluFrames = 30;
        addLedgeEv(in, game::kStatusCliffWait, game::kStatusCliffJump1, 0xDA, 0);
        ledgeCoreStep(ls, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(12, game::kStatusCliffJump2, game::kStatusCliffJump1);
        in.xluFrames = 20;
        in.airborne = 1;
        addLedgeEv(in, game::kStatusCliffJump1, game::kStatusCliffJump2, 0xDB, 1);
        ledgeCoreStep(ls, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(14, game::kStatusSpecialN, game::kStatusCliffJump2);
        in.xluFrames = 0;
        in.airborne = 1;
        addLedgeEv(in, game::kStatusCliffJump2, game::kStatusSpecialN, -1, 1);
        ledgeCoreStep(ls, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(30, 0x00, game::kStatusLanding);
        in.actionable = 1;
        addLedgeEv(in, game::kStatusLanding, 0x00, 0, 0);
        CHECK(ledgeCoreStep(ls, in));
    }
    CHECK_EQ(static_cast<int>(kLedgeOutcomeTourneyWinner), static_cast<int>(ls.last.outcome));
    CHECK_EQ(1, static_cast<int>(ls.last.ledgeJumpXluStripped));
    CHECK((ls.last.failFlags & kLedgeFailLedgeJumpXluStrip) != 0);

    // Cliff_Climb (0x77) -> kLedgeOutcomeOtherGetup (never airborne).
    {
        LedgeFrameInput in = makeLedgeIn(40, game::kStatusCliffWait, game::kStatusCliffCatch);
        in.xluFrames = 31;
        in.ledgeGrabCount = 1;
        addLedgeEv(in, game::kStatusCliffCatch, game::kStatusCliffWait);
        ledgeCoreStep(ls, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(41, game::kStatusCliffClimb, game::kStatusCliffWait);
        addLedgeEv(in, game::kStatusCliffWait, game::kStatusCliffClimb, -1, 0);
        ledgeCoreStep(ls, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(60, 0x00, game::kStatusCliffClimb);
        in.actionable = 1;
        addLedgeEv(in, game::kStatusCliffClimb, 0x00, -1, 0);
        CHECK(ledgeCoreStep(ls, in));
    }
    CHECK_EQ(static_cast<int>(kLedgeOutcomeOtherGetup), static_cast<int>(ls.last.outcome));

    // 2. ALC ON + valid manual press: manual press wins (L-Cancel.asm:194-232) and tags autoLCancelActive = 1.
    LcCoreState cs;
    lcCoreResetAll(cs);
    {
        LcFrameInput in = makeLcIn(1, game::kStatusAttackAir, 0x0B);
        in.autoLCancelActive = 1;
        addLcEv(in, 0x0B, game::kStatusAttackAir, 0);
        lcCoreStep(cs, in);
    }
    {
        LcFrameInput in = makeLcIn(5, game::kStatusLandingAttackAir, game::kStatusAttackAir);
        in.autoLCancelActive = 1;
        in.digitalGuardEdge = 1;
        addLcEv(in, game::kStatusAttackAir, game::kStatusLandingAttackAir, 6);
        CHECK(lcCoreStep(cs, in));
    }
    CHECK_EQ(static_cast<int>(kLcSuccessManual), static_cast<int>(cs.last.outcome));
    CHECK_EQ(1, static_cast<int>(cs.last.autoLCancelActive));
    CHECK_EQ(2, static_cast<int>(cs.last.pressFrame));
    CHECK_EQ(1u, static_cast<unsigned>(cs.stats.successes));
    CHECK_EQ(0u, static_cast<unsigned>(cs.stats.autoSuccesses));

    // 3. Wavedash starting and ending ON a platform (same elevation y=27.2) stays kWdKindWavedash with onPlatform=1,
    //    and a Fall -> Air_Lasso zair is classified as kWdKindWaveland + kWdMissZairTether.
    WdCoreState ws;
    wdCoreResetAll(ws);
    {
        WdFrameInput in = makeWdIn(1, game::kStatusJumpSquat, 0x00, -35.0f, 27.2f);
        addWdEv(in, 0x00, game::kStatusJumpSquat);
        wdCoreStep(ws, in);
    }
    {
        WdFrameInput in = makeWdIn(4, game::kStatusLandingFallSpecial, game::kStatusJumpSquat, -33.0f, 27.2f);
        in.onPlatform = 1;
        in.stickX = 0.96f;
        in.stickY = -0.28f;
        addWdEv(in, game::kStatusJumpSquat, game::kStatusJump, 0, 1);
        addWdEv(in, game::kStatusJump, game::kStatusEscapeAir, 0, 1);
        addWdEv(in, game::kStatusEscapeAir, game::kStatusLandingFallSpecial, 0, 0);
        wdCoreStep(ws, in);
    }
    {
        // Back-to-back Jump_Squat on frame 14 finalizes previous slide AND starts next wavedash.
        WdFrameInput in = makeWdIn(14, game::kStatusJumpSquat, game::kStatusLandingFallSpecial, -22.0f, 27.2f);
        in.actionable = 1;
        addWdEv(in, game::kStatusLandingFallSpecial, game::kStatusJumpSquat);
        CHECK(wdCoreStep(ws, in));
    }
    CHECK_EQ(static_cast<int>(kWdKindWavedash), static_cast<int>(ws.last.kind));
    CHECK_EQ(1, static_cast<int>(ws.last.onPlatform));
    CHECK_NEAR(11.0f, ws.last.slideDistance, 0.01f);
    CHECK_EQ(static_cast<int>(kWdPhaseSquat), static_cast<int>(ws.phase));

    // Airborne Fall -> Air_Lasso (0x7F) resets silently without failing or breaking streak.
    wdCoreResetTransient(ws);
    {
        u16 streakBefore = ws.stats.wdStreak;
        u16 attemptsBefore = ws.stats.wlAttempts;
        WdFrameInput in = makeWdIn(30, game::kStatusAirLasso, game::kStatusFall, 0.0f, 30.0f);
        in.airborne = 1;
        addWdEv(in, game::kStatusFall, game::kStatusAirLasso, 0, 1);
        CHECK(!wdCoreStep(ws, in));
        CHECK_EQ(streakBefore, ws.stats.wdStreak);
        CHECK_EQ(attemptsBefore, ws.stats.wlAttempts);
    }

    // 4. Ledgedash grab #1 with xluFrames == 0 (!hangXlu, grabCount <= 5) must NOT
    //    misclassify as kLedgeOutcomeNoInvulnLimit (no fabricated "GRAB 6/5").
    ledgeCoreResetAll(ls);
    {
        LedgeFrameInput in = makeLedgeIn(1, game::kStatusCliffWait, game::kStatusCliffCatch);
        in.xluFrames = 0;
        in.ledgeGrabCount = 1;
        addLedgeEv(in, game::kStatusCliffCatch, game::kStatusCliffWait);
        ledgeCoreStep(ls, in);
        CHECK_EQ(0, static_cast<int>(ls.noInvulnLimit));
    }
    {
        LedgeFrameInput in = makeLedgeIn(3, game::kStatusFall, game::kStatusCliffWait);
        in.airborne = 1;
        addLedgeEv(in, game::kStatusCliffWait, game::kStatusFall, -1, 1);
        ledgeCoreStep(ls, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(4, game::kStatusJumpAerial, game::kStatusFall);
        in.airborne = 1;
        addLedgeEv(in, game::kStatusFall, game::kStatusJumpAerial, -1, 1);
        ledgeCoreStep(ls, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(5, game::kStatusLandingFallSpecial, game::kStatusJumpAerial);
        addLedgeEv(in, game::kStatusJumpAerial, game::kStatusEscapeAir, -1, 1);
        addLedgeEv(in, game::kStatusEscapeAir, game::kStatusLandingFallSpecial, -1, 0);
        ledgeCoreStep(ls, in);
    }
    {
        LedgeFrameInput in = makeLedgeIn(15, 0x00, game::kStatusLandingFallSpecial);
        in.actionable = 1;
        addLedgeEv(in, game::kStatusLandingFallSpecial, 0x00, -1, 0);
        CHECK(ledgeCoreStep(ls, in));
    }
    CHECK_EQ(static_cast<int>(kLedgeOutcomeLedgedash), static_cast<int>(ls.last.outcome));
    CHECK_EQ(1, static_cast<int>(ls.last.noXlu));
    CHECK_EQ(0, static_cast<int>(ls.last.galint));
    CHECK_EQ(0u, static_cast<unsigned>(ls.stats.noInvulnGrabs));

    // 5. Wavedash: empty hop from main floor (y=0) up onto a platform (y=27.2) without
    //    pressing L/R must abort quietly instead of recording kWdMissNoAirdodge;
    //    premature guard press during JumpSquat on same floor sets earlyGuardInSquat=1.
    wdCoreResetAll(ws);
    {
        WdFrameInput in = makeWdIn(1, game::kStatusJumpSquat, 0x00, -38.0f, 0.0f);
        addWdEv(in, 0x00, game::kStatusJumpSquat);
        wdCoreStep(ws, in);
    }
    {
        WdFrameInput in = makeWdIn(4, game::kStatusJump, game::kStatusJumpSquat, -38.0f, 2.0f);
        in.airborne = 1;
        addWdEv(in, game::kStatusJumpSquat, game::kStatusJump, 0, 1);
        wdCoreStep(ws, in);
    }
    {
        WdFrameInput in = makeWdIn(18, game::kStatusLanding, game::kStatusJump, -38.0f, 27.2f);
        in.onPlatform = 1;
        addWdEv(in, game::kStatusJump, game::kStatusLanding, 0, 0);
        CHECK(!wdCoreStep(ws, in));
    }
    for (s32 f = 19; f <= 26; f++)
    {
        WdFrameInput in = makeWdIn(f, 0x00, 0x00, -38.0f, 27.2f);
        CHECK(!wdCoreStep(ws, in));
    }
    CHECK_EQ(0u, ws.seq);
    CHECK_EQ(0u, static_cast<unsigned>(ws.stats.wdAttempts));

    // Premature guard edge during JumpSquat on same floor -> earlyGuardInSquat == 1.
    {
        WdFrameInput in = makeWdIn(40, game::kStatusJumpSquat, 0x00, 0.0f, 0.0f);
        addWdEv(in, 0x00, game::kStatusJumpSquat);
        wdCoreStep(ws, in);
    }
    {
        WdFrameInput in = makeWdIn(41, game::kStatusJumpSquat, game::kStatusJumpSquat, 0.0f, 0.0f);
        in.guardEdge = 1;
        wdCoreStep(ws, in);
    }
    {
        WdFrameInput in = makeWdIn(43, game::kStatusJump, game::kStatusJumpSquat, 0.0f, 2.0f);
        in.airborne = 1;
        addWdEv(in, game::kStatusJumpSquat, game::kStatusJump, kWdCoreShortHopFlag, 1);
        wdCoreStep(ws, in);
    }
    {
        WdFrameInput in = makeWdIn(55, game::kStatusLanding, game::kStatusJump, 0.0f, 0.0f);
        addWdEv(in, game::kStatusJump, game::kStatusLanding, 0, 0);
        wdCoreStep(ws, in);
    }
    for (s32 f = 56; f <= 60; f++)
    {
        WdFrameInput in = makeWdIn(f, 0x00, game::kStatusLanding, 0.0f, 0.0f);
        CHECK(!wdCoreStep(ws, in));
    }
    {
        WdFrameInput in = makeWdIn(61, 0x00, 0x00, 0.0f, 0.0f);
        CHECK(wdCoreStep(ws, in));
    }
    CHECK_EQ(static_cast<int>(kWdMissNoAirdodge), static_cast<int>(ws.last.outcome));
    CHECK_EQ(1, static_cast<int>(ws.last.earlyGuardInSquat));
}

TEST(stage4a_core, lcancel_landing_frame_late_press_with_alc_off_and_on)
{
    LcCoreState st;
    lcCoreResetAll(st);

    // 1. ALC OFF: player never pressed in air (LA-Basic[90] decremented to -12),
    //    then pressed Z late on the landing frame itself (0x33 -> 0x18 with e.lCancel <= 0).
    //    Must classify as kLcMissLate (lateFrames = 1, zPress = 1), NOT kLcMissEarly!
    {
        LcFrameInput in = makeLcIn(1, game::kStatusAttackAir, 0x0B);
        addLcEv(in, 0x0B, game::kStatusAttackAir, 0);
        lcCoreStep(st, in);
    }
    {
        LcFrameInput in = makeLcIn(13, game::kStatusLandingAttackAir, game::kStatusAttackAir);
        in.digitalGuardEdge = 1;
        in.digitalAttackEdge = 1;
        addLcEv(in, game::kStatusAttackAir, game::kStatusLandingAttackAir, -12, 0x62);
        CHECK(lcCoreStep(st, in));
    }
    CHECK_EQ(static_cast<int>(kLcMissLate), static_cast<int>(st.last.outcome));
    CHECK_EQ(1, static_cast<int>(st.last.lateFrames));
    CHECK_EQ(0, static_cast<int>(st.last.earlyFrames));
    CHECK_EQ(static_cast<int>(kLcInputZPress), static_cast<int>(st.last.inputKind));
    CHECK_EQ(1, static_cast<int>(st.last.zPress));
    CHECK_EQ(0, static_cast<int>(st.last.lightPress));
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.lateMisses));
    CHECK_EQ(0u, static_cast<unsigned>(st.stats.earlyMisses));
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.total));

    // Subsequent guard press in 0x18 must NOT re-emit or double-count lateMisses.
    {
        LcFrameInput in = makeLcIn(15, game::kStatusLandingAttackAir, game::kStatusLandingAttackAir);
        in.digitalGuardEdge = 1;
        CHECK(!lcCoreStep(st, in));
    }
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.lateMisses));

    // 2. ALC OFF: landing-frame analog light-press (LA-Basic[77] == 1) with e.lCancel == 0.
    {
        LcFrameInput in = makeLcIn(30, game::kStatusAttackAir, 0x0B);
        addLcEv(in, 0x0B, game::kStatusAttackAir, 0);
        lcCoreStep(st, in);
    }
    {
        LcFrameInput in = makeLcIn(38, game::kStatusLandingAttackAir, game::kStatusAttackAir);
        in.analogLRState = 1;
        addLcEv(in, game::kStatusAttackAir, game::kStatusLandingAttackAir, 0, 0x62);
        CHECK(lcCoreStep(st, in));
    }
    CHECK_EQ(static_cast<int>(kLcMissLate), static_cast<int>(st.last.outcome));
    CHECK_EQ(1, static_cast<int>(st.last.lateFrames));
    CHECK_EQ(0, static_cast<int>(st.last.earlyFrames));
    CHECK_EQ(static_cast<int>(kLcInputLightPress), static_cast<int>(st.last.inputKind));
    CHECK_EQ(1, static_cast<int>(st.last.lightPress));
    CHECK_EQ(2u, static_cast<unsigned>(st.stats.lateMisses));
    CHECK_EQ(0u, static_cast<unsigned>(st.stats.earlyMisses));

    // 3. ALC ON: never pressed in air, landing-frame digital press with e.lCancel <= 0
    //    must emit kLcSuccessAuto with earlyFrames == 0 (no fabricated early count).
    {
        LcFrameInput in = makeLcIn(50, game::kStatusAttackAir, 0x0B);
        in.autoLCancelActive = 1;
        addLcEv(in, 0x0B, game::kStatusAttackAir, 0);
        lcCoreStep(st, in);
    }
    {
        LcFrameInput in = makeLcIn(62, game::kStatusLandingAttackAir, game::kStatusAttackAir);
        in.autoLCancelActive = 1;
        in.digitalGuardEdge = 1;
        addLcEv(in, game::kStatusAttackAir, game::kStatusLandingAttackAir, -12, 0x62);
        CHECK(lcCoreStep(st, in));
    }
    CHECK_EQ(static_cast<int>(kLcSuccessAuto), static_cast<int>(st.last.outcome));
    CHECK_EQ(0, static_cast<int>(st.last.earlyFrames));
    CHECK_EQ(0, static_cast<int>(st.last.lateFrames));
    CHECK_EQ(1u, static_cast<unsigned>(st.stats.autoSuccesses));
    CHECK_EQ(0u, static_cast<unsigned>(st.stats.earlyMisses));
    CHECK_EQ(2u, static_cast<unsigned>(st.stats.lateMisses));

    // 4. Same-frame valid press (e.lCancel == 7 with light-press) still tags kLcSuccessManual!
    {
        LcFrameInput in = makeLcIn(80, game::kStatusAttackAir, 0x0B);
        addLcEv(in, 0x0B, game::kStatusAttackAir, 0);
        lcCoreStep(st, in);
    }
    {
        LcFrameInput in = makeLcIn(85, game::kStatusLandingAttackAir, game::kStatusAttackAir);
        in.analogLRState = 1;
        addLcEv(in, game::kStatusAttackAir, game::kStatusLandingAttackAir, 7, 0x62);
        CHECK(lcCoreStep(st, in));
    }
    CHECK_EQ(static_cast<int>(kLcSuccessManual), static_cast<int>(st.last.outcome));
    CHECK_EQ(1, static_cast<int>(st.last.pressFrame));
    CHECK_EQ(static_cast<int>(kLcInputLightPress), static_cast<int>(st.last.inputKind));
    CHECK_EQ(1, static_cast<int>(st.last.lightPress));
}
} // namespace s4a_core_unit

// ---- test_stage4a_hover_ps.cpp ----
namespace s4a_hover_unit {
using namespace tm;
using namespace tm::extra;

namespace {
    FloatDjcInput makeFd(s32 frame, int ftKind, s16 status, s16 motion, u8 air, float y, float vy)
    {
        FloatDjcInput in;
        memset(&in, 0, sizeof(in));
        in.frame = frame;
        in.ftKind = ftKind;
        in.status = status;
        in.motionKind = motion;
        in.airborne = air;
        in.y = y;
        in.vy = vy;
        return in;
    }

    void addFdEv(FloatDjcInput& in, s16 prev, s16 status, s16 motion = -1, s16 lCancel = 0, u8 air = 0)
    {
        FloatDjcStatusEvent& e = in.events[in.eventCount++];
        e.prev = prev;
        e.status = status;
        e.motionKind = motion;
        e.lCancel = lCancel;
        e.airborne = air;
    }

    PsInput makePs(s32 frame, s16 status, s32 ra1 = 0, s32 ra3 = 0, u8 la96 = 0, u8 ra10 = 0, u8 guardBtn = 0)
    {
        PsInput in;
        memset(&in, 0, sizeof(in));
        in.frame = frame;
        in.status = status;
        in.raBasic1 = ra1;
        in.raBasic3 = ra3;
        in.laBit96 = la96;
        in.raBit10 = ra10;
        in.guardButton = guardBtn;
        return in;
    }

    void addPsEv(PsInput& in, s16 prev, s16 status)
    {
        PsStatusEvent& e = in.events[in.eventCount++];
        e.prev = prev;
        e.status = status;
    }
}

TEST(stage4a_hover_ps, verified_fighter_kind_ids_and_debug_block_layout)
{
    // Verified directly against lib/BrawlHeaders/Brawl/Include/ft/ft_entry.h
    // and P+ 3.2.1 CloneEngine.asm: Yoshi is 0x04 (Kirby is 0x05).
    CHECK_EQ(0x04, static_cast<int>(kDrillFtYoshi));
    CHECK_EQ(0x0A, static_cast<int>(kDrillFtNess));
    CHECK_EQ(0x0C, static_cast<int>(kDrillFtPeach));
    CHECK_EQ(0x14, static_cast<int>(kDrillFtGanondorf));
    CHECK_EQ(0x1A, static_cast<int>(kDrillFtLucas));
    CHECK_EQ(0x26, static_cast<int>(kDrillFtMewtwo));

    CHECK(isFloatCapable(kDrillFtPeach));
    CHECK(isFloatCapable(kDrillFtMewtwo));
    CHECK(isFloatCapable(kDrillFtGanondorf));
    CHECK(!isFloatCapable(kDrillFtLucas));
    CHECK(!isFloatCapable(0x00));

    CHECK(isDjcCapable(kDrillFtYoshi));
    CHECK(isDjcCapable(kDrillFtNess));
    CHECK(isDjcCapable(kDrillFtPeach));
    CHECK(isDjcCapable(kDrillFtLucas));
    CHECK(isDjcCapable(kDrillFtMewtwo));
    CHECK(!isDjcCapable(kDrillFtGanondorf));
    CHECK(!isDjcCapable(0x05)); // Kirby is not a DJC character
    CHECK(!isDjcCapable(0x00)); // Mario

    // Exact big-endian Python struct layout check for TM4P debug block.
    CHECK_EQ(0x544D3450u, static_cast<unsigned>(kFloatPsDebugMagic));
    CHECK_EQ(152u, static_cast<unsigned>(sizeof(FloatPsDebugSlot)));
    CHECK_EQ(16u, static_cast<unsigned>(offsetof(FloatPsDebugBlock, slots)));
    CHECK_EQ(16u + 8u * 152u, static_cast<unsigned>(sizeof(FloatPsDebugBlock)));
}

TEST(stage4a_hover_ps, peach_float_cancel_success_and_act_oo_fc)
{
    FloatDjcSlot st;
    floatDjcResetAll(st);

    // Frame 10: Peach enters Float (0x11E) near ground at y = 2.5.
    FloatDjcInput in = makeFd(10, kDrillFtPeach, kFdStPeachFloat, 0x1DE, 1, 2.5f, 0.0f);
    in.floatRem = 150;
    in.floatUsed = 1;
    addFdEv(in, game::kStatusJump, kFdStPeachFloat, 0x10, 0, 1);
    stepFloatDjc(in, st);
    CHECK(st.inFloat);
    CHECK(!st.floatAerialActive);
    CHECK(fabsf(st.floatEntryY - 2.5f) < 0.001f);

    // Frame 12: Starts Float Fair (subaction 0x63 inside status 0x11E) at y = 2.0.
    in = makeFd(12, kDrillFtPeach, kFdStPeachFloat, 0x63, 1, 2.0f, 0.0f);
    in.floatRem = 148;
    stepFloatDjc(in, st);
    CHECK(st.inFloat);
    CHECK(st.floatAerialActive);
    CHECK_EQ(0x63, static_cast<int>(st.floatAerialMotion));

    // Frame 15: Releases jump and drops slightly to y = 0.8 while still in 0x11E + Fair.
    in = makeFd(15, kDrillFtPeach, kFdStPeachFloat, 0x63, 1, 0.8f, -0.9f);
    in.floatRem = 0;
    stepFloatDjc(in, st);
    CHECK(fabsf(st.minFloatY - 0.8f) < 0.001f);

    // Frame 16: Lands into Landing (0x16) -> Float Cancel Success!
    in = makeFd(16, kDrillFtPeach, game::kStatusLanding, 0x30, 0, 0.0f, -0.8f);
    addFdEv(in, kFdStPeachFloat, game::kStatusLanding, 0x63, 0, 0);
    stepFloatDjc(in, st);
    CHECK_EQ(static_cast<int>(kFcSuccess), static_cast<int>(st.last.fcOutcome));
    CHECK_EQ(0, static_cast<int>(st.last.fcIsHover));
    CHECK_EQ(1u, st.stats.fcAttempts);
    CHECK_EQ(1u, st.stats.fcSuccesses);
    CHECK_EQ(1u, st.stats.fcStreak);
    CHECK_EQ(3, static_cast<int>(st.last.fcAerialFrame));
    CHECK_EQ(0x63, static_cast<int>(st.last.fcMotionKind));
    CHECK(fabsf(st.last.fcEntryY - 2.5f) < 0.001f);
    CHECK(fabsf(st.last.fcMinY - 0.8f) < 0.001f);
    CHECK(st.fcActArmed);

    // Frames 17-19: 4-frame Landing lag (frames 1..3 busy, frame 4 actionable on frame 20).
    for (s32 fr = 17; fr <= 19; fr++)
    {
        in = makeFd(fr, kDrillFtPeach, game::kStatusLanding, 0x30, 0, 0.0f, 0.0f);
        stepFloatDjc(in, st);
        CHECK(st.fcActArmed);
    }

    // Frame 20: First actionable frame -> enters Wait.
    in = makeFd(20, kDrillFtPeach, game::kStatusWait, 0x00, 0, 0.0f, 0.0f);
    in.actionable = 1;
    addFdEv(in, game::kStatusLanding, game::kStatusWait);
    stepFloatDjc(in, st);
    CHECK(st.fcActArmed);
    CHECK_EQ(20, st.fcActFirstFrame);

    // Frame 21: Dashes on actionable frame 2 -> actOoFcFrame = 2!
    in = makeFd(21, kDrillFtPeach, game::kStatusDash, 0x05, 0, 0.0f, 0.0f);
    in.actionable = 1;
    addFdEv(in, game::kStatusWait, game::kStatusDash);
    stepFloatDjc(in, st);
    CHECK(!st.fcActArmed);
    CHECK_EQ(2, static_cast<int>(st.last.fcActFrame));
    CHECK_EQ(2, static_cast<int>(st.stats.bestActFrame));

    // Second FC: frame-perfect Dash directly out of Landing -> bestActFrame improves to 1!
    in = makeFd(30, kDrillFtPeach, kFdStPeachFloat, 0x62, 1, 1.5f, 0.0f);
    addFdEv(in, game::kStatusJump, kFdStPeachFloat);
    stepFloatDjc(in, st);
    in = makeFd(32, kDrillFtPeach, game::kStatusLandingLight, 0x31, 0, 0.0f, -0.5f);
    addFdEv(in, kFdStPeachFloat, game::kStatusLandingLight, 0x62);
    stepFloatDjc(in, st);
    CHECK_EQ(2u, st.stats.fcSuccesses);
    CHECK_EQ(2u, st.stats.fcStreak);
    in = makeFd(36, kDrillFtPeach, game::kStatusDash, 0x05, 0, 0.0f, 0.0f);
    in.actionable = 1;
    addFdEv(in, game::kStatusLandingLight, game::kStatusDash);
    stepFloatDjc(in, st);
    CHECK_EQ(1, static_cast<int>(st.last.fcActFrame));
    CHECK_EQ(1, static_cast<int>(st.stats.bestActFrame));
}

TEST(stage4a_hover_ps, peach_dropped_float_early_miss_full_lag)
{
    FloatDjcSlot st;
    floatDjcResetAll(st);

    // Enters float, then drops float into Fall (0x0E) before starting aerial (0x33),
    // and lands in Landing_Attack_Air (0x18) -> kFcMissFullLag!
    FloatDjcInput in = makeFd(10, kDrillFtPeach, kFdStPeachFloat, 0x1DE, 1, 8.0f, 0.0f);
    addFdEv(in, game::kStatusJump, kFdStPeachFloat);
    stepFloatDjc(in, st);

    in = makeFd(14, kDrillFtPeach, game::kStatusFall, 0x19, 1, 7.5f, -0.5f);
    addFdEv(in, kFdStPeachFloat, game::kStatusFall);
    stepFloatDjc(in, st);
    CHECK(!st.inFloat);
    CHECK_EQ(14, st.droppedFloatFrame);

    in = makeFd(16, kDrillFtPeach, game::kStatusAttackAir, 0x63, 1, 5.0f, -1.2f);
    addFdEv(in, game::kStatusFall, game::kStatusAttackAir, 0x19);
    stepFloatDjc(in, st);
    CHECK(st.droppedFloatAerial);

    in = makeFd(20, kDrillFtPeach, game::kStatusLandingAttackAir, 0x68, 0, 0.0f, -1.8f);
    addFdEv(in, game::kStatusAttackAir, game::kStatusLandingAttackAir, 0x63, 0); // missed L-cancel too
    stepFloatDjc(in, st);
    CHECK_EQ(static_cast<int>(kFcMissFullLag), static_cast<int>(st.last.fcOutcome));
    CHECK_EQ(0, static_cast<int>(st.last.fcLandingLCancelled));
    CHECK_EQ(1u, st.stats.fcAttempts);
    CHECK_EQ(0u, st.stats.fcSuccesses);
    CHECK_EQ(0u, st.stats.fcStreak);
}

TEST(stage4a_hover_ps, mewtwo_hover_cancel_and_miss)
{
    FloatDjcSlot st;
    floatDjcResetAll(st);

    // Mewtwo enters Hover (0x120) with LA-Bit[97] = 1, starts Hover Bair (0x64),
    // lands in Landing (0x16) -> kFcSuccess with fcIsHover = 1!
    FloatDjcInput in = makeFd(10, kDrillFtMewtwo, kFdStMewtwoHover, 0x1E4, 1, 3.0f, 0.0f);
    in.hoverActive = 1;
    in.floatUsed = 1;
    in.floatRem = 60;
    addFdEv(in, game::kStatusJump, kFdStMewtwoHover);
    stepFloatDjc(in, st);
    CHECK(st.inFloat);
    CHECK(st.isHover);

    in = makeFd(13, kDrillFtMewtwo, kFdStMewtwoHover, 0x64, 1, 2.2f, -0.3f);
    in.hoverActive = 1;
    in.floatRem = 57;
    stepFloatDjc(in, st);
    CHECK(st.floatAerialActive);

    in = makeFd(17, kDrillFtMewtwo, game::kStatusLanding, 0x30, 0, 0.0f, -0.8f);
    addFdEv(in, kFdStMewtwoHover, game::kStatusLanding, 0x64);
    stepFloatDjc(in, st);
    CHECK_EQ(static_cast<int>(kFcSuccess), static_cast<int>(st.last.fcOutcome));
    CHECK_EQ(1, static_cast<int>(st.last.fcIsHover));
    CHECK_EQ(1u, st.stats.fcSuccesses);
    CHECK_EQ(4, static_cast<int>(st.last.fcAerialFrame));
    CHECK_EQ(0x64, static_cast<int>(st.last.fcMotionKind));

    // Mewtwo drops hover into 0x11E (HoverExit) -> 0x0E (Fall) -> 0x33 -> 0x18 (missed HC).
    in = makeFd(40, kDrillFtMewtwo, kFdStMewtwoHover, 0x1E4, 1, 10.0f, 0.0f);
    in.hoverActive = 1;
    in.floatRem = 60;
    addFdEv(in, game::kStatusJump, kFdStMewtwoHover);
    stepFloatDjc(in, st);

    in = makeFd(43, kDrillFtMewtwo, kFdStMewtwoHoverExit, 0x1C, 1, 9.5f, -0.5f);
    addFdEv(in, kFdStMewtwoHover, kFdStMewtwoHoverExit);
    stepFloatDjc(in, st);
    CHECK(!st.inFloat);
    CHECK_EQ(43, st.droppedFloatFrame);

    in = makeFd(45, kDrillFtMewtwo, game::kStatusFall, 0x19, 1, 8.0f, -1.0f);
    addFdEv(in, kFdStMewtwoHoverExit, game::kStatusFall);
    stepFloatDjc(in, st);
    CHECK_EQ(43, st.droppedFloatFrame);

    in = makeFd(47, kDrillFtMewtwo, game::kStatusAttackAir, 0x62, 1, 5.0f, -1.5f);
    addFdEv(in, game::kStatusFall, game::kStatusAttackAir);
    stepFloatDjc(in, st);

    in = makeFd(51, kDrillFtMewtwo, game::kStatusLandingAttackAir, 0x67, 0, 0.0f, -2.0f);
    addFdEv(in, game::kStatusAttackAir, game::kStatusLandingAttackAir, 0x62, 5); // L-cancelled miss
    stepFloatDjc(in, st);
    CHECK_EQ(static_cast<int>(kFcMissFullLag), static_cast<int>(st.last.fcOutcome));
    CHECK_EQ(1, static_cast<int>(st.last.fcLandingLCancelled));
    CHECK_EQ(2u, st.stats.fcAttempts);
    CHECK_EQ(1u, st.stats.fcSuccesses);
    CHECK_EQ(0u, st.stats.fcStreak);
}

TEST(stage4a_hover_ps, djc_instant_low_rising_late_and_landing_cleanliness)
{
    FloatDjcSlot st;
    floatDjcResetAll(st);

    // 1. Lucas Instant DJC (Frame 2: Jump_Aerial on f=10 -> Attack_Air on f=11) + L-cancel ok.
    FloatDjcInput in = makeFd(10, kDrillFtLucas, game::kStatusJumpAerial, 0x13, 1, 4.0f, 1.8f);
    in.djcBit = 1;
    addFdEv(in, game::kStatusJump, game::kStatusJumpAerial);
    stepFloatDjc(in, st);
    CHECK(st.inJumpAerial);

    in = makeFd(11, kDrillFtLucas, game::kStatusAttackAir, 0x63, 1, 4.2f, 0.2f);
    in.djcBit = 1;
    addFdEv(in, game::kStatusJumpAerial, game::kStatusAttackAir, 0x13);
    stepFloatDjc(in, st);
    CHECK_EQ(static_cast<int>(kDjcInstant), static_cast<int>(st.last.djcGrade));
    CHECK_EQ(2, static_cast<int>(st.last.djcFrame));
    CHECK_EQ(1, static_cast<int>(st.last.djcHadBit33));
    CHECK(fabsf(st.last.djcVyBefore - 1.8f) < 0.001f);
    CHECK(fabsf(st.last.djcHeight - 4.2f) < 0.001f);

    // Frame 12: post-DJC gravity drops vy to -0.6 while still airborne in Attack_Air.
    in = makeFd(12, kDrillFtLucas, game::kStatusAttackAir, 0x63, 1, 3.6f, -0.6f);
    stepFloatDjc(in, st);
    CHECK(fabsf(st.last.djcVyAfter + 0.6f) < 0.001f);

    // Frame 16: Lands in Landing_Attack_Air with L-cancel counter > 0 -> clean!
    in = makeFd(16, kDrillFtLucas, game::kStatusLandingAttackAir, 0x68, 0, 0.0f, -1.5f);
    addFdEv(in, game::kStatusAttackAir, game::kStatusLandingAttackAir, 0x63, 6);
    stepFloatDjc(in, st);
    CHECK_EQ(static_cast<int>(kDjcLandLCancelOk), static_cast<int>(st.last.djcLandOutcome));
    CHECK_EQ(1, static_cast<int>(st.last.djcLandedClean));
    CHECK_EQ(1u, st.stats.djcAttempts);
    CHECK_EQ(1u, st.stats.djcInstant);
    CHECK_EQ(1u, st.stats.djcStreak);

    // 2. Ness same-frame Instant DJC (Frame 1) + autocancel landing (0x16).
    FloatDjcSlot stNess;
    floatDjcResetAll(stNess);
    in = makeFd(20, kDrillFtNess, game::kStatusAttackAir, 0x62, 1, 3.0f, -0.2f);
    in.djcBit = 1;
    addFdEv(in, game::kStatusJump, game::kStatusJumpAerial);
    addFdEv(in, game::kStatusJumpAerial, game::kStatusAttackAir, 0x13);
    stepFloatDjc(in, stNess);
    CHECK_EQ(static_cast<int>(kDjcInstant), static_cast<int>(stNess.last.djcGrade));
    CHECK_EQ(1, static_cast<int>(stNess.last.djcFrame));
    in = makeFd(28, kDrillFtNess, game::kStatusLanding, 0x30, 0, 0.0f, -1.0f);
    addFdEv(in, game::kStatusAttackAir, game::kStatusLanding, 0x62, 0);
    stepFloatDjc(in, stNess);
    CHECK_EQ(static_cast<int>(kDjcLandAutocancel), static_cast<int>(stNess.last.djcLandOutcome));
    CHECK_EQ(1, static_cast<int>(stNess.last.djcLandedClean));

    // 3. Yoshi (0x04!) Low-Rising DJC (Frame 5) + missed L-cancel, then Late DJC (Frame 9).
    FloatDjcSlot stYoshi;
    floatDjcResetAll(stYoshi);
    in = makeFd(30, kDrillFtYoshi, game::kStatusJumpAerial, 0x13, 1, 5.0f, 1.2f);
    in.djcBit = 1;
    addFdEv(in, game::kStatusJump, game::kStatusJumpAerial);
    stepFloatDjc(in, stYoshi);
    in = makeFd(34, kDrillFtYoshi, game::kStatusAttackAir, 0x65, 1, 10.0f, -0.3f);
    addFdEv(in, game::kStatusJumpAerial, game::kStatusAttackAir, 0x13);
    stepFloatDjc(in, stYoshi);
    CHECK_EQ(static_cast<int>(kDjcLowRising), static_cast<int>(stYoshi.last.djcGrade));
    CHECK_EQ(5, static_cast<int>(stYoshi.last.djcFrame));
    in = makeFd(42, kDrillFtYoshi, game::kStatusLandingAttackAir, 0x6A, 0, 0.0f, -1.8f);
    addFdEv(in, game::kStatusAttackAir, game::kStatusLandingAttackAir, 0x65, 0);
    stepFloatDjc(in, stYoshi);
    CHECK_EQ(static_cast<int>(kDjcLandLCancelMiss), static_cast<int>(stYoshi.last.djcLandOutcome));
    CHECK_EQ(0, static_cast<int>(stYoshi.last.djcLandedClean));

    in = makeFd(60, kDrillFtYoshi, game::kStatusJumpAerial, 0x13, 1, 5.0f, 1.5f);
    addFdEv(in, game::kStatusJump, game::kStatusJumpAerial);
    stepFloatDjc(in, stYoshi);
    in = makeFd(68, kDrillFtYoshi, game::kStatusAttackAir, 0x62, 1, 18.0f, 0.4f);
    addFdEv(in, game::kStatusJumpAerial, game::kStatusAttackAir, 0x13);
    stepFloatDjc(in, stYoshi);
    CHECK_EQ(static_cast<int>(kDjcLate), static_cast<int>(stYoshi.last.djcGrade));
    CHECK_EQ(9, static_cast<int>(stYoshi.last.djcFrame));
    CHECK_EQ(2u, stYoshi.stats.djcAttempts);
    CHECK_EQ(0u, stYoshi.stats.djcInstant);
}

TEST(stage4a_hover_ps, powershield_physical_frame1_frame2_and_5f_ps_drop_punish)
{
    PsSlot st;
    psResetAll(st);

    // Frame 10: Fresh Guard_On Frame 1 (RA-Basic[1] = 2), hit physically on Frame 2!
    PsInput in = makePs(10, game::kStatusGuardOn, 2, 0, 0, 0, 1);
    addPsEv(in, game::kStatusWait, game::kStatusGuardOn);
    stepPowershield(in, st);
    CHECK(st.guardArmed);
    CHECK_EQ(1u, static_cast<unsigned>(st.guardFrames));

    // Frame 11: Guard_On -> Guard_Damage with LA-Bit[96] == 1 and RA-Basic[3] == 5!
    in = makePs(11, game::kStatusGuardDamage, 1, 5, 1, 0, 1);
    in.shieldReceived = 1;
    addPsEv(in, game::kStatusGuardOn, game::kStatusGuardDamage);
    stepPowershield(in, st);
    CHECK_EQ(static_cast<int>(kPsPhysical), static_cast<int>(st.last.outcome));
    CHECK_EQ(2, static_cast<int>(st.last.windowFrame));
    CHECK_EQ(0, static_cast<int>(st.last.offsetFrames));
    CHECK_EQ(0, static_cast<int>(st.last.rePs));
    CHECK_EQ(0, static_cast<int>(st.last.lightToHard));
    CHECK_EQ(1u, st.stats.physicalHits);
    CHECK_EQ(1u, st.stats.streak);

    // Frames 12-14: Shieldstun in Guard_Damage (RA-Basic[3] = 5).
    for (s32 fr = 12; fr <= 14; fr++)
    {
        in = makePs(fr, game::kStatusGuardDamage, 0, 5, 1, 0, 1);
        stepPowershield(in, st);
    }

    // Frame 15: Guard_Damage ends into Guard_Off AND cancels same-frame into Forward Tilt (0x27)!
    in = makePs(15, 0x27, 0, 0, 0, 0, 0);
    addPsEv(in, game::kStatusGuardDamage, game::kStatusGuardOff);
    addPsEv(in, game::kStatusGuardOff, 0x27);
    stepPowershield(in, st);
    CHECK_EQ(1, static_cast<int>(st.last.psDropUsed));
    CHECK_EQ(1, static_cast<int>(st.last.psDropActFrame)); // frame-perfect 1f!
    CHECK_EQ(1u, st.stats.psDropCancels);

    // Same-frame Frame-1 Physical PS (Wait -> Guard_On -> Guard_Damage in 1 frame),
    // followed by 2f Guard hold (RA-Basic[3]: 5->4->3) -> Guard_Off -> Attack on frame 4!
    in = makePs(30, game::kStatusGuardDamage, 2, 5, 1, 0, 1);
    in.shieldReceived = 1;
    addPsEv(in, game::kStatusWait, game::kStatusGuardOn);
    addPsEv(in, game::kStatusGuardOn, game::kStatusGuardDamage);
    stepPowershield(in, st);
    CHECK_EQ(static_cast<int>(kPsPhysical), static_cast<int>(st.last.outcome));
    CHECK_EQ(1, static_cast<int>(st.last.windowFrame));
    CHECK_EQ(2u, st.stats.physicalHits);
    CHECK_EQ(2u, st.stats.streak);

    in = makePs(31, game::kStatusGuard, 0, 4, 1, 0, 1);
    addPsEv(in, game::kStatusGuardDamage, game::kStatusGuard);
    stepPowershield(in, st);
    in = makePs(32, game::kStatusGuard, 0, 3, 1, 0, 1);
    stepPowershield(in, st);
    in = makePs(33, game::kStatusGuardOff, 0, 3, 1, 0, 0);
    addPsEv(in, game::kStatusGuard, game::kStatusGuardOff);
    stepPowershield(in, st);
    in = makePs(34, 0x24, 0, 0, 0, 0, 0);
    addPsEv(in, game::kStatusGuardOff, 0x24);
    stepPowershield(in, st);
    CHECK_EQ(1, static_cast<int>(st.last.psDropUsed));
    CHECK_EQ(4, static_cast<int>(st.last.psDropActFrame));
    CHECK_EQ(2u, st.stats.psDropCancels);
}

TEST(stage4a_hover_ps, powershield_reflect_and_frame2_light_to_hard_frame3)
{
    PsSlot st;
    psResetAll(st);

    // 1. Fresh Frame-1 Reflect PS (RA-Bit[10] == 1 in Guard_On, no Guard_Damage).
    PsInput in = makePs(10, game::kStatusGuardOn, 2, 0, 0, 1, 1);
    addPsEv(in, game::kStatusWait, game::kStatusGuardOn);
    stepPowershield(in, st);
    CHECK_EQ(static_cast<int>(kPsReflect), static_cast<int>(st.last.outcome));
    CHECK_EQ(1, static_cast<int>(st.last.windowFrame));
    CHECK_EQ(0, static_cast<int>(st.last.lightToHard));
    CHECK_EQ(1u, st.stats.reflectHits);
    CHECK(!st.guardArmed);

    // 2. Frame-2 Light-to-Hard press reflecting a laser on Frame 3!
    // Matches P+ 3.2.1 PowerShield.asm: RA-Basic[1] = [0, 2, 1, 0].
    in = makePs(20, game::kStatusGuardOn, 0, 0, 0, 0, 0); // Frame 1: light shield only
    addPsEv(in, game::kStatusWait, game::kStatusGuardOn);
    stepPowershield(in, st);
    CHECK(st.guardArmed);
    CHECK(!st.lightToHard);

    in = makePs(21, game::kStatusGuardOn, 2, 0, 0, 0, 1); // Frame 2: fresh hard digital L press!
    stepPowershield(in, st);
    CHECK(st.guardArmed);
    CHECK(st.lightToHard);
    CHECK_EQ(3u, static_cast<unsigned>(st.windowEnd));

    in = makePs(22, game::kStatusGuardOn, 1, 0, 0, 1, 1); // Frame 3: RA-Bit[10] == 1 reflect!
    stepPowershield(in, st);
    CHECK_EQ(static_cast<int>(kPsReflect), static_cast<int>(st.last.outcome));
    CHECK_EQ(3, static_cast<int>(st.last.windowFrame));
    CHECK_EQ(1, static_cast<int>(st.last.lightToHard));
    CHECK_EQ(2u, st.stats.reflectHits);
    CHECK_EQ(1u, st.stats.lightToHardHits);
    CHECK_EQ(2u, st.stats.streak);

    // 3. Frame-2 Light-to-Hard press with hit on Frame 4 -> Early Miss -1f (NOT -2f!).
    in = makePs(40, game::kStatusGuardOn, 0, 0, 0, 0, 0);
    addPsEv(in, game::kStatusWait, game::kStatusGuardOn);
    stepPowershield(in, st);
    in = makePs(41, game::kStatusGuardOn, 2, 0, 0, 0, 1);
    stepPowershield(in, st);
    in = makePs(42, game::kStatusGuardOn, 1, 0, 0, 0, 1);
    stepPowershield(in, st);
    in = makePs(43, game::kStatusGuardDamage, 0, 0, 0, 0, 1);
    addPsEv(in, game::kStatusGuardOn, game::kStatusGuardDamage);
    stepPowershield(in, st);
    CHECK_EQ(static_cast<int>(kPsMissEarly), static_cast<int>(st.last.outcome));
    CHECK_EQ(-1, static_cast<int>(st.last.offsetFrames));
    CHECK_EQ(1, static_cast<int>(st.last.lightToHard));
    CHECK_EQ(1u, st.stats.earlyMisses);
    CHECK_EQ(0u, st.stats.streak);
}

TEST(stage4a_hover_ps, powershield_chained_re_ps_and_all_miss_categories)
{
    PsSlot st;
    psResetAll(st);

    // Physical PS -> PS-Drop into Guard_On (0x1C -> 0x1A) -> Chained Re-PS!
    PsInput in = makePs(10, game::kStatusGuardDamage, 2, 5, 1, 0, 1);
    addPsEv(in, game::kStatusWait, game::kStatusGuardOn);
    addPsEv(in, game::kStatusGuardOn, game::kStatusGuardDamage);
    stepPowershield(in, st);
    CHECK_EQ(1u, st.stats.physicalHits);

    in = makePs(14, game::kStatusGuardOn, 2, 0, 0, 0, 1);
    addPsEv(in, game::kStatusGuardDamage, game::kStatusGuardOff);
    addPsEv(in, game::kStatusGuardOff, game::kStatusGuardOn);
    stepPowershield(in, st);
    CHECK_EQ(1, static_cast<int>(st.last.psDropUsed));
    CHECK(st.psDropPendingRePs);
    CHECK(st.guardRePs);

    in = makePs(15, game::kStatusGuardDamage, 1, 5, 1, 0, 1);
    addPsEv(in, game::kStatusGuardOn, game::kStatusGuardDamage);
    stepPowershield(in, st);
    CHECK_EQ(static_cast<int>(kPsPhysical), static_cast<int>(st.last.outcome));
    CHECK_EQ(1, static_cast<int>(st.last.rePs));
    CHECK_EQ(1, static_cast<int>(st.last.psDropChainedRePs));
    CHECK_EQ(1u, st.stats.rePsHits);
    CHECK_EQ(2u, st.stats.streak);

    // Buffered shield miss: Guard_On Frame 1 hit with LA-Bit[96] == 0.
    in = makePs(30, game::kStatusGuardDamage, 0, 0, 0, 0, 1);
    addPsEv(in, game::kStatusWait, game::kStatusGuardOn);
    addPsEv(in, game::kStatusGuardOn, game::kStatusGuardDamage);
    stepPowershield(in, st);
    CHECK_EQ(static_cast<int>(kPsMissBuffered), static_cast<int>(st.last.outcome));
    CHECK_EQ(1u, st.stats.bufferedMisses);
    CHECK_EQ(0u, st.stats.streak);

    // Early miss: normal Guard_On held 5 frames (Frame 5 -> -3f early).
    in = makePs(40, game::kStatusGuardOn, 2, 0, 0, 0, 1);
    addPsEv(in, game::kStatusWait, game::kStatusGuardOn);
    stepPowershield(in, st);
    for (s32 fr = 41; fr <= 43; fr++)
    {
        in = makePs(fr, game::kStatusGuardOn, fr == 41 ? 1 : 0, 0, 0, 0, 1);
        stepPowershield(in, st);
    }
    in = makePs(44, game::kStatusGuardDamage, 0, 0, 0, 0, 1);
    addPsEv(in, game::kStatusGuardOn, game::kStatusGuardDamage);
    stepPowershield(in, st);
    CHECK_EQ(static_cast<int>(kPsMissEarly), static_cast<int>(st.last.outcome));
    CHECK_EQ(-3, static_cast<int>(st.last.offsetFrames));
    CHECK_EQ(1u, st.stats.earlyMisses);

    // Late miss during hitlag (digital rising edge 2f after hit).
    in = makePs(60, game::kStatusDamage, 0, 0, 0, 0, 0);
    in.curHitlag = 5;
    addPsEv(in, game::kStatusWait, game::kStatusDamage);
    stepPowershield(in, st);
    CHECK(st.lateMissArmed);

    in = makePs(61, game::kStatusDamage, 0, 0, 0, 0, 0);
    in.curHitlag = 4;
    in.prevHitlag = 5;
    stepPowershield(in, st);

    in = makePs(62, game::kStatusDamage, 0, 0, 0, 0, 1); // fresh digital guard press during hitlag!
    in.curHitlag = 3;
    in.prevHitlag = 4;
    stepPowershield(in, st);
    CHECK_EQ(static_cast<int>(kPsMissLate), static_cast<int>(st.last.outcome));
    CHECK_EQ(2, static_cast<int>(st.last.offsetFrames));
    CHECK_EQ(1u, st.stats.lateMisses);

    // Late miss via fresh analog L/R press (LA-Basic[77] == 1) 1f after hit.
    in = makePs(80, 0x45, 0, 0, 0, 0, 0);
    addPsEv(in, game::kStatusWait, 0x45);
    stepPowershield(in, st);
    in = makePs(81, 0x45, 0, 0, 0, 0, 0);
    in.laBasic77 = 1;
    stepPowershield(in, st);
    CHECK_EQ(static_cast<int>(kPsMissLate), static_cast<int>(st.last.outcome));
    CHECK_EQ(1, static_cast<int>(st.last.offsetFrames));
    CHECK_EQ(2u, st.stats.lateMisses);
}

TEST(stage4a_hover_ps, multi_fighter_independence_and_savestate_transient_reset)
{
    FloatDjcSlot fd[4];
    PsSlot ps[4];
    for (int i = 0; i < 4; i++)
    {
        floatDjcResetAll(fd[i]);
        psResetAll(ps[i]);
    }

    // Slot 0 (Peach) floats & starts aerial; Slot 2 (Lucas) enters Jump_Aerial;
    // Slot 3 (Mario) arms Guard_On. Verify complete independence across all 4 slots.
    FloatDjcInput in0 = makeFd(10, kDrillFtPeach, kFdStPeachFloat, 0x62, 1, 2.0f, 0.0f);
    addFdEv(in0, game::kStatusJump, kFdStPeachFloat);
    stepFloatDjc(in0, fd[0]);

    FloatDjcInput in2 = makeFd(10, kDrillFtLucas, game::kStatusJumpAerial, 0x13, 1, 3.0f, 1.0f);
    addFdEv(in2, game::kStatusJump, game::kStatusJumpAerial);
    stepFloatDjc(in2, fd[2]);

    PsInput p3 = makePs(10, game::kStatusGuardOn, 2, 0, 0, 0, 1);
    addPsEv(p3, game::kStatusWait, game::kStatusGuardOn);
    stepPowershield(p3, ps[3]);

    CHECK(fd[0].inFloat && fd[0].floatAerialActive);
    CHECK(!fd[1].inFloat && !fd[2].inFloat && !fd[3].inFloat);
    CHECK(fd[2].inJumpAerial && !fd[0].inJumpAerial);
    CHECK(ps[3].guardArmed && !ps[0].guardArmed);

    // Record 1 success on Slot 0 and Slot 3 before savestate reset.
    in0 = makeFd(12, kDrillFtPeach, game::kStatusLanding, 0x30, 0, 0.0f, -0.5f);
    addFdEv(in0, kFdStPeachFloat, game::kStatusLanding, 0x62);
    stepFloatDjc(in0, fd[0]);
    CHECK_EQ(1u, fd[0].stats.fcSuccesses);

    p3 = makePs(11, game::kStatusGuardOn, 1, 0, 0, 1, 1);
    stepPowershield(p3, ps[3]);
    CHECK_EQ(1u, ps[3].stats.reflectHits);

    // Re-arm transient state on Slot 0, Slot 2, Slot 3, then fire savestate reset!
    in0 = makeFd(20, kDrillFtPeach, kFdStPeachFloat, 0x63, 1, 2.0f, 0.0f);
    addFdEv(in0, game::kStatusJump, kFdStPeachFloat);
    stepFloatDjc(in0, fd[0]);
    p3 = makePs(20, game::kStatusGuardOn, 2, 0, 0, 0, 1);
    addPsEv(p3, game::kStatusWait, game::kStatusGuardOn);
    stepPowershield(p3, ps[3]);
    CHECK(fd[0].inFloat && fd[2].inJumpAerial && ps[3].guardArmed);

    for (int i = 0; i < 4; i++)
    {
        floatDjcResetTransient(fd[i]);
        psResetTransient(ps[i]);
    }
    // Transient armed flags cleared; session stats preserved!
    CHECK(!fd[0].inFloat && !fd[0].floatAerialActive && !fd[2].inJumpAerial && !ps[3].guardArmed);
    CHECK_EQ(1u, fd[0].stats.fcSuccesses);
    CHECK_EQ(1u, ps[3].stats.reflectHits);

    // A landing right after savestate load must NOT spuriously trigger kFcSuccess!
    in0 = makeFd(1, kDrillFtPeach, game::kStatusLanding, 0x30, 0, 0.0f, 0.0f);
    addFdEv(in0, kFdStPeachFloat, game::kStatusLanding, 0x63);
    stepFloatDjc(in0, fd[0]);
    CHECK_EQ(1u, fd[0].stats.fcSuccesses);
}

TEST(stage4a_hover_ps, float_aerial_midair_completion_clears_and_second_aerial_records_fresh)
{
    // 1. Peach: float aerial finishes in midair back to float idle (0x1DE), then
    // lands in idle float -> must NOT credit kFcSuccess!
    FloatDjcSlot peach;
    floatDjcResetAll(peach);

    FloatDjcInput in = makeFd(10, kDrillFtPeach, kFdStPeachFloat, 0x1DE, 1, 6.0f, 0.0f);
    addFdEv(in, game::kStatusJump, kFdStPeachFloat);
    stepFloatDjc(in, peach);

    in = makeFd(12, kDrillFtPeach, kFdStPeachFloat, 0x62, 1, 6.0f, 0.0f); // Nair starts on float frame 3
    stepFloatDjc(in, peach);
    CHECK(peach.floatAerialActive);
    CHECK_EQ(0x62, static_cast<int>(peach.floatAerialMotion));

    in = makeFd(30, kDrillFtPeach, kFdStPeachFloat, 0x1DE, 1, 5.0f, 0.0f); // Nair finished -> idle float
    stepFloatDjc(in, peach);
    CHECK(!peach.floatAerialActive);
    CHECK_EQ(-1, static_cast<int>(peach.floatAerialMotion));
    CHECK_EQ(kFdNoFrame, peach.floatAerialStartFrame);

    in = makeFd(34, kDrillFtPeach, game::kStatusLanding, 0x30, 0, 0.0f, -0.5f); // Idle float landing
    addFdEv(in, kFdStPeachFloat, game::kStatusLanding, 0x1DE);
    stepFloatDjc(in, peach);
    CHECK_EQ(0u, peach.stats.fcAttempts);
    CHECK_EQ(0u, peach.stats.fcSuccesses);

    // 2. Peach: first float aerial completes in midair -> idle -> second float aerial (Fair 0x63)
    // lands -> must record the SECOND aerial's motion (0x63) and aerial frame (65 - 50 + 1 = 16)!
    in = makeFd(50, kDrillFtPeach, kFdStPeachFloat, 0x1DE, 1, 5.0f, 0.0f);
    addFdEv(in, game::kStatusJump, kFdStPeachFloat);
    stepFloatDjc(in, peach);

    in = makeFd(52, kDrillFtPeach, kFdStPeachFloat, 0x62, 1, 5.0f, 0.0f); // 1st aerial: Nair (float frame 3)
    stepFloatDjc(in, peach);
    in = makeFd(60, kDrillFtPeach, kFdStPeachFloat, 0x1DE, 1, 3.0f, 0.0f); // back to idle float
    stepFloatDjc(in, peach);
    CHECK(!peach.floatAerialActive);

    in = makeFd(65, kDrillFtPeach, kFdStPeachFloat, 0x63, 1, 2.0f, 0.0f); // 2nd aerial: Fair (float frame 16)
    stepFloatDjc(in, peach);
    CHECK(peach.floatAerialActive);
    CHECK_EQ(0x63, static_cast<int>(peach.floatAerialMotion));

    in = makeFd(68, kDrillFtPeach, game::kStatusLanding, 0x30, 0, 0.0f, -0.6f);
    addFdEv(in, kFdStPeachFloat, game::kStatusLanding, 0x63);
    stepFloatDjc(in, peach);
    CHECK_EQ(1u, peach.stats.fcAttempts);
    CHECK_EQ(1u, peach.stats.fcSuccesses);
    CHECK_EQ(static_cast<int>(kFcSuccess), static_cast<int>(peach.last.fcOutcome));
    CHECK_EQ(0x63, static_cast<int>(peach.last.fcMotionKind));
    CHECK_EQ(16, static_cast<int>(peach.last.fcAerialFrame));

    // 3. Mewtwo: hover aerial completes in midair back to hover idle (0x1E4) -> idle landing gives
    // 0 attempts, and second hover aerial (Bair 0x64) records second aerial's motion & frame!
    FloatDjcSlot m2;
    floatDjcResetAll(m2);

    in = makeFd(10, kDrillFtMewtwo, kFdStMewtwoHover, 0x1E4, 1, 6.0f, 0.0f);
    in.hoverActive = 1;
    addFdEv(in, game::kStatusJump, kFdStMewtwoHover);
    stepFloatDjc(in, m2);

    in = makeFd(12, kDrillFtMewtwo, kFdStMewtwoHover, 0x66, 1, 6.0f, 0.0f); // Dair
    in.hoverActive = 1;
    stepFloatDjc(in, m2);
    in = makeFd(28, kDrillFtMewtwo, kFdStMewtwoHover, 0x1E4, 1, 3.0f, 0.0f); // Idle hover
    in.hoverActive = 1;
    stepFloatDjc(in, m2);
    CHECK(!m2.floatAerialActive);

    in = makeFd(31, kDrillFtMewtwo, game::kStatusLanding, 0x30, 0, 0.0f, -0.5f); // Idle hover landing
    addFdEv(in, kFdStMewtwoHover, game::kStatusLanding, 0x1E4);
    stepFloatDjc(in, m2);
    CHECK_EQ(0u, m2.stats.fcAttempts);
    CHECK_EQ(0u, m2.stats.fcSuccesses);

    in = makeFd(40, kDrillFtMewtwo, kFdStMewtwoHover, 0x1E4, 1, 5.0f, 0.0f);
    in.hoverActive = 1;
    addFdEv(in, game::kStatusJump, kFdStMewtwoHover);
    stepFloatDjc(in, m2);
    in = makeFd(42, kDrillFtMewtwo, kFdStMewtwoHover, 0x62, 1, 4.0f, 0.0f); // 1st aerial: Nair
    in.hoverActive = 1;
    stepFloatDjc(in, m2);
    in = makeFd(50, kDrillFtMewtwo, kFdStMewtwoHover, 0x1E4, 1, 2.5f, 0.0f); // back to idle hover
    in.hoverActive = 1;
    stepFloatDjc(in, m2);
    in = makeFd(54, kDrillFtMewtwo, kFdStMewtwoHover, 0x64, 1, 1.5f, 0.0f); // 2nd aerial: Bair (hover frame 15)
    in.hoverActive = 1;
    stepFloatDjc(in, m2);
    in = makeFd(57, kDrillFtMewtwo, game::kStatusLanding, 0x30, 0, 0.0f, -0.5f);
    addFdEv(in, kFdStMewtwoHover, game::kStatusLanding, 0x64);
    stepFloatDjc(in, m2);
    CHECK_EQ(1u, m2.stats.fcAttempts);
    CHECK_EQ(1u, m2.stats.fcSuccesses);
    CHECK_EQ(1, static_cast<int>(m2.last.fcIsHover));
    CHECK_EQ(0x64, static_cast<int>(m2.last.fcMotionKind));
    CHECK_EQ(15, static_cast<int>(m2.last.fcAerialFrame));
}

TEST(stage4a_hover_ps, powershield_frame3_light_to_hard_non_ps_hit_is_buffered_not_zero_early)
{
    PsSlot st;
    psResetAll(st);

    // Frame 1: light shield (RA-Basic[1] = 0).
    PsInput in = makePs(10, game::kStatusGuardOn, 0, 0, 0, 0, 0);
    addPsEv(in, game::kStatusWait, game::kStatusGuardOn);
    stepPowershield(in, st);
    CHECK(st.guardArmed);

    // Frame 2: fresh digital hard press -> lightToHard = true, windowEnd = 3.
    in = makePs(11, game::kStatusGuardOn, 2, 0, 0, 0, 1);
    stepPowershield(in, st);
    CHECK(st.lightToHard);
    CHECK_EQ(3u, static_cast<unsigned>(st.windowEnd));

    // Frame 3: Guard_Damage with LA-Bit[96] == 0 -> must classify as kPsMissBuffered
    // (NOT kPsMissEarly with offsetFrames == 0)!
    in = makePs(12, game::kStatusGuardDamage, 0, 0, 0, 0, 1);
    addPsEv(in, game::kStatusGuardOn, game::kStatusGuardDamage);
    stepPowershield(in, st);
    CHECK_EQ(static_cast<int>(kPsMissBuffered), static_cast<int>(st.last.outcome));
    CHECK_EQ(0, static_cast<int>(st.last.offsetFrames));
    CHECK_EQ(3, static_cast<int>(st.last.windowFrame));
    CHECK_EQ(1u, st.stats.bufferedMisses);
    CHECK_EQ(0u, st.stats.earlyMisses);

    // Contrast: Frame 4 non-PS hit under light-to-hard IS kPsMissEarly with offsetFrames == -1.
    in = makePs(30, game::kStatusGuardOn, 0, 0, 0, 0, 0);
    addPsEv(in, game::kStatusWait, game::kStatusGuardOn);
    stepPowershield(in, st);
    in = makePs(31, game::kStatusGuardOn, 2, 0, 0, 0, 1);
    stepPowershield(in, st);
    in = makePs(32, game::kStatusGuardOn, 1, 0, 0, 0, 1);
    stepPowershield(in, st);
    in = makePs(33, game::kStatusGuardDamage, 0, 0, 0, 0, 1);
    addPsEv(in, game::kStatusGuardOn, game::kStatusGuardDamage);
    stepPowershield(in, st);
    CHECK_EQ(static_cast<int>(kPsMissEarly), static_cast<int>(st.last.outcome));
    CHECK_EQ(-1, static_cast<int>(st.last.offsetFrames));
    CHECK_EQ(1u, st.stats.earlyMisses);
}

TEST(stage4a_hover_ps, ganondorf_dead_mans_float_cancel_and_grounded_warlock_punch_ignored)
{
    FloatDjcSlot st;
    floatDjcResetAll(st);

    // 1. Grounded Warlock Punch (status 0x112 with airborne == 0) even if drifting
    // off a platform later must NOT be graded as Dead Man's Float.
    FloatDjcInput in = makeFd(10, kDrillFtGanondorf, game::kStatusSpecialN, 0x1BE, 0, 0.0f, 0.0f);
    addFdEv(in, game::kStatusWait, game::kStatusSpecialN, 0x00, 0, 0);
    stepFloatDjc(in, st);
    CHECK(!st.inFloat);
    CHECK(st.groundedFloatStatus);

    in = makeFd(15, kDrillFtGanondorf, game::kStatusSpecialN, 0x1BE, 1, 2.0f, -0.5f);
    stepFloatDjc(in, st);
    CHECK(!st.inFloat);

    in = makeFd(20, kDrillFtGanondorf, game::kStatusLanding, 0x30, 0, 0.0f, -1.0f);
    addFdEv(in, game::kStatusSpecialN, game::kStatusLanding, 0x1BE, 0, 0);
    stepFloatDjc(in, st);
    CHECK_EQ(0u, st.stats.fcAttempts);
    CHECK_EQ(0u, st.stats.fcSuccesses);

    // 2. Airborne Dead Man's Float (0x112, airborne == 1) -> AttackAir (0x33) -> Landing (0x16) = Float Cancel Success!
    in = makeFd(30, kDrillFtGanondorf, game::kStatusSpecialN, 0x1BF, 1, 3.0f, 0.0f);
    addFdEv(in, game::kStatusJump, game::kStatusSpecialN, 0x10, 0, 1);
    stepFloatDjc(in, st);
    CHECK(st.inFloat);
    CHECK(!st.groundedFloatStatus);
    CHECK(!st.isHover);

    in = makeFd(35, kDrillFtGanondorf, game::kStatusAttackAir, 0x62, 1, 1.8f, -0.4f);
    addFdEv(in, game::kStatusSpecialN, game::kStatusAttackAir, 0x1BF, 0, 1);
    stepFloatDjc(in, st);
    CHECK(!st.inFloat);
    CHECK(st.floatAerialVia33);
    CHECK_EQ(0x62, static_cast<int>(st.floatAerialMotion));

    in = makeFd(38, kDrillFtGanondorf, game::kStatusLanding, 0x30, 0, 0.0f, -1.0f);
    addFdEv(in, game::kStatusAttackAir, game::kStatusLanding, 0x62, 0, 0);
    stepFloatDjc(in, st);
    CHECK_EQ(static_cast<int>(kFcSuccess), static_cast<int>(st.last.fcOutcome));
    CHECK_EQ(0, static_cast<int>(st.last.fcIsHover));
    CHECK_EQ(1u, st.stats.fcAttempts);
    CHECK_EQ(1u, st.stats.fcSuccesses);
    CHECK_EQ(1u, st.stats.fcStreak);

    // 3. Dropped Dead Man's Float -> Fall (0x0E) -> AttackAir (0x33) -> Landing_Attack_Air (0x18) = Full Lag Miss.
    in = makeFd(50, kDrillFtGanondorf, game::kStatusSpecialN, 0x1BF, 1, 8.0f, 0.0f);
    addFdEv(in, game::kStatusJump, game::kStatusSpecialN, 0x10, 0, 1);
    stepFloatDjc(in, st);
    CHECK(st.inFloat);

    in = makeFd(54, kDrillFtGanondorf, game::kStatusFall, 0x19, 1, 7.2f, -0.6f);
    addFdEv(in, game::kStatusSpecialN, game::kStatusFall, 0x1BF, 0, 1);
    stepFloatDjc(in, st);
    CHECK(!st.inFloat);
    CHECK_EQ(54, st.droppedFloatFrame);

    in = makeFd(56, kDrillFtGanondorf, game::kStatusAttackAir, 0x63, 1, 4.5f, -1.2f);
    addFdEv(in, game::kStatusFall, game::kStatusAttackAir, 0x19, 0, 1);
    stepFloatDjc(in, st);
    CHECK(st.droppedFloatAerial);

    in = makeFd(60, kDrillFtGanondorf, game::kStatusLandingAttackAir, 0x68, 0, 0.0f, -1.8f);
    addFdEv(in, game::kStatusAttackAir, game::kStatusLandingAttackAir, 0x63, 0, 0);
    stepFloatDjc(in, st);
    CHECK_EQ(static_cast<int>(kFcMissFullLag), static_cast<int>(st.last.fcOutcome));
    CHECK_EQ(2u, st.stats.fcAttempts);
    CHECK_EQ(1u, st.stats.fcSuccesses);
    CHECK_EQ(0u, st.stats.fcStreak);

    // 4. Dead Man's Float (0x112 -> 0x33) landing in Landing_Attack_Air (0x18) WITH L-Cancel = Success!
    in = makeFd(70, kDrillFtGanondorf, game::kStatusSpecialN, 0x1CE, 1, 3.5f, 0.0f);
    addFdEv(in, game::kStatusJump, game::kStatusSpecialN, 0x10, 0, 1);
    stepFloatDjc(in, st);
    in = makeFd(75, kDrillFtGanondorf, game::kStatusAttackAir, 0x62, 1, 2.0f, -0.4f);
    addFdEv(in, game::kStatusSpecialN, game::kStatusAttackAir, 0x1CE, 0, 1);
    stepFloatDjc(in, st);
    in = makeFd(79, kDrillFtGanondorf, game::kStatusLandingAttackAir, 0x67, 0, 0.0f, -1.2f);
    addFdEv(in, game::kStatusAttackAir, game::kStatusLandingAttackAir, 0x62, 1, 0);
    stepFloatDjc(in, st);
    CHECK_EQ(static_cast<int>(kFcSuccess), static_cast<int>(st.last.fcOutcome));
    CHECK_EQ(1, static_cast<int>(st.last.fcLandingLCancelled));
    CHECK_EQ(3u, st.stats.fcAttempts);
    CHECK_EQ(2u, st.stats.fcSuccesses);
    CHECK_EQ(1u, st.stats.fcStreak);

    // 5. Dead Man's Float (0x112 -> 0x33) landing in 0x18 WITHOUT L-Cancel = kFcMissLCancel (not Dropped Float).
    in = makeFd(90, kDrillFtGanondorf, game::kStatusSpecialN, 0x1CE, 1, 3.5f, 0.0f);
    addFdEv(in, game::kStatusJump, game::kStatusSpecialN, 0x10, 0, 1);
    stepFloatDjc(in, st);
    in = makeFd(95, kDrillFtGanondorf, game::kStatusAttackAir, 0x63, 1, 2.0f, -0.4f);
    addFdEv(in, game::kStatusSpecialN, game::kStatusAttackAir, 0x1CE, 0, 1);
    stepFloatDjc(in, st);
    in = makeFd(99, kDrillFtGanondorf, game::kStatusLandingAttackAir, 0x68, 0, 0.0f, -1.2f);
    addFdEv(in, game::kStatusAttackAir, game::kStatusLandingAttackAir, 0x63, 0, 0);
    stepFloatDjc(in, st);
    CHECK_EQ(static_cast<int>(kFcMissLCancel), static_cast<int>(st.last.fcOutcome));
    CHECK_EQ(0, static_cast<int>(st.last.fcLandingLCancelled));
    CHECK_EQ(4u, st.stats.fcAttempts);
    CHECK_EQ(2u, st.stats.fcSuccesses);
    CHECK_EQ(0u, st.stats.fcStreak);
}
} // namespace s4a_hover_unit

// ---- test_stage4a_pplus_tech.cpp ----
namespace s4a_pplus_unit {
using namespace tm::extra;

namespace {
    RarFrameInput makeRarFrame(s32 f, s16 st, float lr, float vx, u8 air = 0, s16 mot = -1)
    {
        RarFrameInput in;
        memset(&in, 0, sizeof(in));
        in.frame = f;
        in.status = st;
        in.motionKind = mot;
        in.airborne = air;
        in.lr = lr;
        in.vx = vx;
        return in;
    }

    void addRarEv(RarFrameInput& in, s16 prev, s16 st)
    {
        in.events[in.eventCount].prev = prev;
        in.events[in.eventCount].status = st;
        in.eventCount++;
    }

    DacusFrameInput makeDacusFrame(s32 f, s16 st, float x, float vx, s16 hl = 0, s16 prevHl = 0)
    {
        DacusFrameInput in;
        memset(&in, 0, sizeof(in));
        in.frame = f;
        in.status = st;
        in.x = x;
        in.vx = vx;
        in.hitlag = hl;
        in.prevHitlag = prevHl;
        return in;
    }

    void addDacusEv(DacusFrameInput& in, s16 prev, s16 st)
    {
        in.events[in.eventCount].prev = prev;
        in.events[in.eventCount].status = st;
        in.eventCount++;
    }

    BReverseFrameInput makeBRevFrame(s32 f, s16 st, s32 la55, float lr, float vx, float stickX = 0.0f, u8 air = 1)
    {
        BReverseFrameInput in;
        memset(&in, 0, sizeof(in));
        in.frame = f;
        in.status = st;
        in.laBasic55 = la55;
        in.lr = lr;
        in.vx = vx;
        in.stickX = stickX;
        in.airborne = air;
        return in;
    }

    void addBRevEv(BReverseFrameInput& in, s16 prev, s16 st)
    {
        in.events[in.eventCount].prev = prev;
        in.events[in.eventCount].status = st;
        in.eventCount++;
    }

    FootstoolAgtFrameInput makeFaFrame(s32 f, s8 selfSlot, s16 st, u8 air = 1)
    {
        FootstoolAgtFrameInput in;
        memset(&in, 0, sizeof(in));
        in.frame = f;
        in.selfSlot = selfSlot;
        in.status = st;
        in.airborne = air;
        in.hitDealtTarget = -1;
        return in;
    }

    void addFaEv(FootstoolAgtFrameInput& in, s16 prev, s16 st, u32 flags = 0)
    {
        in.events[in.eventCount].prev = prev;
        in.events[in.eventCount].status = st;
        in.events[in.eventCount].flags = flags;
        in.eventCount++;
    }

    CrouchCancelFrameInput makeFhFrame(s32 f, s16 st, s16 hl = 0, s16 prevHl = 0, s16 hs = 0, s16 prevHs = 0)
    {
        CrouchCancelFrameInput in;
        memset(&in, 0, sizeof(in));
        in.frame = f;
        in.status = st;
        in.hitlag = hl;
        in.prevHitlag = prevHl;
        in.hitstun = hs;
        in.prevHitstun = prevHs;
        in.hitDealtTarget = -1;
        in.attackerSlot = -1;
        in.lr = 1.0f;
        in.landingFrame = 3.0f; // Fox / Mario IC-Basic[3074] = 3.0 -> 4f landing lag
        return in;
    }

    void addFhEv(CrouchCancelFrameInput& in, s16 prev, s16 st)
    {
        in.events[in.eventCount].prev = prev;
        in.events[in.eventCount].status = st;
        in.eventCount++;
    }
}

// ============================================================================
// Engine 1: RAR (Reverse Aerial Rush)
// ============================================================================

TEST(stage4a_pplus_tech, rar_frame_perfect_bair_and_momentum_retention)
{
    RarState st;
    rarReset(st);

    // Frame 10: Run right at vx = +2.0, lr = +1.
    CHECK(!rarStep(st, makeRarFrame(10, tm::game::kStatusRun, 1.0f, 2.0f)));

    // Frame 11: Run (0x04) -> Turn_Run (0x08).
    RarFrameInput f11 = makeRarFrame(11, tm::game::kStatusTurnRun, -1.0f, 1.8f);
    addRarEv(f11, tm::game::kStatusRun, tm::game::kStatusTurnRun);
    CHECK(!rarStep(st, f11));

    // Frame 12: Turn_Run (0x08) -> Jump_Squat (0x0A) after 1 frame (frame-perfect).
    RarFrameInput f12 = makeRarFrame(12, tm::game::kStatusJumpSquat, -1.0f, 1.6f);
    addRarEv(f12, tm::game::kStatusTurnRun, tm::game::kStatusJumpSquat);
    CHECK(!rarStep(st, f12));

    // Frames 13-14: remaining Jump_Squat frames.
    CHECK(!rarStep(st, makeRarFrame(13, tm::game::kStatusJumpSquat, -1.0f, 1.5f)));
    CHECK(!rarStep(st, makeRarFrame(14, tm::game::kStatusJumpSquat, -1.0f, 1.5f)));

    // Frame 15: Jump_Squat (0x0A) -> Jump (0x0B) facing left (-1) with vx = +1.6 (backward!).
    RarFrameInput f15 = makeRarFrame(15, tm::game::kStatusJump, -1.0f, 1.6f, 1);
    addRarEv(f15, tm::game::kStatusJumpSquat, tm::game::kStatusJump);
    CHECK(!rarStep(st, f15));

    // Frame 16: Jump (0x0B) -> Attack_Air (0x33) with motionKind == Attack_Air_B (0x64).
    RarFrameInput f16 = makeRarFrame(16, tm::game::kStatusAttackAir, -1.0f, 1.55f, 1, kRarMotionAttackAirB);
    addRarEv(f16, tm::game::kStatusJump, tm::game::kStatusAttackAir);
    CHECK(rarStep(st, f16));

    CHECK_EQ(static_cast<int>(kRarSuccessBair), static_cast<int>(st.last.outcome));
    CHECK_EQ(1, static_cast<int>(st.last.turnRunFrames));
    CHECK_EQ(2, static_cast<int>(st.last.bairDelay));
    CHECK_EQ(1, static_cast<int>(st.last.backwardMomentum));
    CHECK_NEAR(0.80f, st.last.momentumRetained, 0.001);
    CHECK_EQ(1u, st.attempts);
    CHECK_EQ(1u, st.successBairCount);
}

TEST(stage4a_pplus_tech, rar_jump_only_wrong_aerial_no_flip_and_walk_turn)
{
    RarState st;
    rarReset(st);

    // 1. kRarSuccessJumpOnly: 3 frames in Turn_Run, reversed jump, lands without aerial.
    rarStep(st, makeRarFrame(1, tm::game::kStatusRun, 1.0f, 2.0f));
    RarFrameInput tr = makeRarFrame(2, tm::game::kStatusTurnRun, -1.0f, 1.7f);
    addRarEv(tr, tm::game::kStatusRun, tm::game::kStatusTurnRun);
    rarStep(st, tr);
    rarStep(st, makeRarFrame(3, tm::game::kStatusTurnRun, -1.0f, 1.5f));
    rarStep(st, makeRarFrame(4, tm::game::kStatusTurnRun, -1.0f, 1.3f));
    RarFrameInput js = makeRarFrame(5, tm::game::kStatusJumpSquat, -1.0f, 1.2f);
    addRarEv(js, tm::game::kStatusTurnRun, tm::game::kStatusJumpSquat);
    rarStep(st, js);
    RarFrameInput jp = makeRarFrame(8, tm::game::kStatusJump, -1.0f, 1.2f, 1);
    addRarEv(jp, tm::game::kStatusJumpSquat, tm::game::kStatusJump);
    rarStep(st, jp);
    RarFrameInput land = makeRarFrame(20, 0x16, -1.0f, 0.0f, 0);
    addRarEv(land, tm::game::kStatusFall, 0x16);
    CHECK(rarStep(st, land));
    CHECK_EQ(static_cast<int>(kRarSuccessJumpOnly), static_cast<int>(st.last.outcome));
    CHECK_EQ(3, static_cast<int>(st.last.turnRunFrames));
    CHECK_NEAR(0.60f, st.last.momentumRetained, 0.001);
    CHECK_EQ(1u, st.successJumpOnlyCount);

    // 2. kRarFailWrongAerial: reversed jump followed by Fair (motionKind 0x63 != 0x64).
    rarStep(st, makeRarFrame(30, tm::game::kStatusRun, -1.0f, -2.0f));
    RarFrameInput tr2 = makeRarFrame(31, tm::game::kStatusTurnRun, 1.0f, -1.8f);
    addRarEv(tr2, tm::game::kStatusRun, tm::game::kStatusTurnRun);
    rarStep(st, tr2);
    RarFrameInput js2 = makeRarFrame(32, tm::game::kStatusJumpSquat, 1.0f, -1.7f);
    addRarEv(js2, tm::game::kStatusTurnRun, tm::game::kStatusJumpSquat);
    rarStep(st, js2);
    RarFrameInput jp2 = makeRarFrame(35, tm::game::kStatusJump, 1.0f, -1.5f, 1);
    addRarEv(jp2, tm::game::kStatusJumpSquat, tm::game::kStatusJump);
    rarStep(st, jp2);
    RarFrameInput fair = makeRarFrame(35, tm::game::kStatusAttackAir, 1.0f, -1.5f, 1, 0x63);
    addRarEv(fair, tm::game::kStatusJump, tm::game::kStatusAttackAir);
    // Test frame-1 aerial on frame 36 (delay 2) vs same-frame.
    fair.frame = 36;
    CHECK(rarStep(st, fair));
    CHECK_EQ(static_cast<int>(kRarFailWrongAerial), static_cast<int>(st.last.outcome));
    CHECK_EQ(1, static_cast<int>(st.last.backwardMomentum));
    CHECK_NEAR(0.75f, st.last.momentumRetained, 0.001);

    // 3. kRarFailNoFlip: jumped straight from Run still facing run direction.
    rarStep(st, makeRarFrame(50, tm::game::kStatusRun, 1.0f, 2.0f));
    RarFrameInput js3 = makeRarFrame(51, tm::game::kStatusJumpSquat, 1.0f, 1.9f);
    addRarEv(js3, tm::game::kStatusRun, tm::game::kStatusJumpSquat);
    rarStep(st, js3);
    RarFrameInput jp3 = makeRarFrame(54, tm::game::kStatusJump, 1.0f, 1.8f, 1);
    addRarEv(jp3, tm::game::kStatusJumpSquat, tm::game::kStatusJump);
    CHECK(rarStep(st, jp3));
    CHECK_EQ(static_cast<int>(kRarFailNoFlip), static_cast<int>(st.last.outcome));

    // 4. kRarFailWalkTurn: entered standing Turn (0x06) instead of Turn_Run (0x08).
    rarStep(st, makeRarFrame(60, tm::game::kStatusRun, 1.0f, 2.0f));
    RarFrameInput wt = makeRarFrame(61, tm::game::kStatusTurn, -1.0f, 0.2f);
    addRarEv(wt, tm::game::kStatusRunBrake, tm::game::kStatusTurn);
    rarStep(st, wt);
    RarFrameInput js4 = makeRarFrame(62, tm::game::kStatusJumpSquat, -1.0f, 0.1f);
    addRarEv(js4, tm::game::kStatusTurn, tm::game::kStatusJumpSquat);
    rarStep(st, js4);
    RarFrameInput jp4 = makeRarFrame(65, tm::game::kStatusJump, -1.0f, 0.1f, 1);
    addRarEv(jp4, tm::game::kStatusJumpSquat, tm::game::kStatusJump);
    CHECK(rarStep(st, jp4));
    CHECK_EQ(static_cast<int>(kRarFailWalkTurn), static_cast<int>(st.last.outcome));
}

// ============================================================================
// Engine 2: DACUS & Gatling DACUS (MoveDef/Misc.asm:565-572)
// ============================================================================

TEST(stage4a_pplus_tech, dacus_whiff_frame2_frame3_and_slide_distance)
{
    DacusState st;
    dacusReset(st);

    // Whiff Frame 2 DACUS: da on frame 10, 0x26 -> 0x30 on frame 11.
    DacusFrameInput f10 = makeDacusFrame(10, tm::game::kStatusAttackDash, 0.0f, 1.5f);
    f10.hasLiveRaBasic1 = 1;
    f10.raBasic1 = 1;
    addDacusEv(f10, 0x03, tm::game::kStatusAttackDash);
    CHECK(!dacusStep(st, f10));

    DacusFrameInput f11 = makeDacusFrame(11, tm::game::kStatusAttackHi4Start, 2.5f, 2.5f);
    addDacusEv(f11, tm::game::kStatusAttackDash, tm::game::kStatusAttackHi4Start);
    CHECK(dacusStep(st, f11));
    CHECK_EQ(static_cast<int>(kDacusSuccess), static_cast<int>(st.last.outcome));
    CHECK_EQ(2, static_cast<int>(st.last.rawDashFrame));
    CHECK_EQ(2, static_cast<int>(st.last.nonHitlagDashFrame));
    CHECK_EQ(0, static_cast<int>(st.last.gatling));
    CHECK_NEAR(2.5f, st.last.vxCarry, 0.001);

    // Slide continues through 0x30 / 0x31 / 0x32 (x goes 2.5 -> 5.0 -> 8.2 -> 10.5).
    dacusStep(st, makeDacusFrame(12, tm::game::kStatusAttackHi4Start, 5.0f, 2.5f));
    dacusStep(st, makeDacusFrame(13, tm::game::kStatusAttackHi4Hold, 8.2f, 3.2f));
    dacusStep(st, makeDacusFrame(14, tm::game::kStatusAttackHi4, 10.5f, 2.3f));
    CHECK_NEAR(10.5f, st.last.slideDistance, 0.01);

    // Whiff Frame 3 DACUS: da on frame 30, stays in 0x26 frame 31, cancels on frame 32.
    DacusFrameInput f30 = makeDacusFrame(30, tm::game::kStatusAttackDash, 0.0f, 1.4f);
    f30.hasLiveRaBasic1 = 1;
    f30.raBasic1 = 1;
    addDacusEv(f30, 0x03, tm::game::kStatusAttackDash);
    dacusStep(st, f30);

    DacusFrameInput f31 = makeDacusFrame(31, tm::game::kStatusAttackDash, 1.5f, 1.5f);
    f31.hasLiveRaBasic1 = 1;
    f31.raBasic1 = 2;
    dacusStep(st, f31);

    DacusFrameInput f32 = makeDacusFrame(32, tm::game::kStatusAttackHi4Start, 3.8f, 2.3f);
    addDacusEv(f32, tm::game::kStatusAttackDash, tm::game::kStatusAttackHi4Start);
    CHECK(dacusStep(st, f32));
    CHECK_EQ(static_cast<int>(kDacusSuccess), static_cast<int>(st.last.outcome));
    CHECK_EQ(3, static_cast<int>(st.last.rawDashFrame));
    CHECK_EQ(3, static_cast<int>(st.last.nonHitlagDashFrame));
    CHECK_EQ(0, static_cast<int>(st.last.gatling));
}

TEST(stage4a_pplus_tech, dacus_sonic_gatling_hitlag_freeze_up_to_raw_frame_7)
{
    DacusState st;
    dacusReset(st);

    // Sonic Frame-2 dash attack hits target; RA-Basic[1] freezes during hitlag:
    //   f10 (da, f1): hitlag=0, RA-Basic[1]=1
    //   f11 (f2, hits!): hitlag=5, RA-Basic[1]=2
    //   f12..f15 (f3..f6): hitlag=4,3,2,1, RA-Basic[1] frozen at 2
    //   f16 (f7, post_hitlag_f1): cancels 0x26 -> 0x30! rawDashFrame=7, nonHitlagDashFrame=3, gatling=1.
    DacusFrameInput f10 = makeDacusFrame(10, tm::game::kStatusAttackDash, 0.0f, 1.6f, 0, 0);
    f10.hasLiveRaBasic1 = 1;
    f10.raBasic1 = 1;
    addDacusEv(f10, 0x03, tm::game::kStatusAttackDash);
    dacusStep(st, f10);

    DacusFrameInput f11 = makeDacusFrame(11, tm::game::kStatusAttackDash, 1.6f, 1.6f, 5, 0);
    f11.hasLiveRaBasic1 = 1;
    f11.raBasic1 = 2;
    dacusStep(st, f11);

    for (int k = 0; k < 4; k++)
    {
        DacusFrameInput fh = makeDacusFrame(12 + k, tm::game::kStatusAttackDash, 1.6f, 0.0f, 4 - k, 5 - k);
        fh.hasLiveRaBasic1 = 1;
        fh.raBasic1 = 2;
        dacusStep(st, fh);
    }

    DacusFrameInput f16 = makeDacusFrame(16, tm::game::kStatusAttackHi4Start, 3.2f, 1.6f, 0, 1);
    addDacusEv(f16, tm::game::kStatusAttackDash, tm::game::kStatusAttackHi4Start);
    CHECK(dacusStep(st, f16));
    CHECK_EQ(static_cast<int>(kDacusSuccessGatling), static_cast<int>(st.last.outcome));
    CHECK_EQ(1, static_cast<int>(st.last.gatling));
    CHECK_EQ(7, static_cast<int>(st.last.rawDashFrame));
    CHECK_EQ(3, static_cast<int>(st.last.nonHitlagDashFrame));
    CHECK_EQ(1u, st.gatlingCount);

    // Also verify mid-hitlag cancel on f15 (last_hitlag, prevHitlag=2) yields raw=6, nonHitlag=2, gatling=1.
    dacusReset(st);
    dacusStep(st, f10);
    dacusStep(st, f11);
    for (int k = 0; k < 3; k++)
    {
        DacusFrameInput fh = makeDacusFrame(12 + k, tm::game::kStatusAttackDash, 1.6f, 0.0f, 4 - k, 5 - k);
        fh.hasLiveRaBasic1 = 1;
        fh.raBasic1 = 2;
        dacusStep(st, fh);
    }
    DacusFrameInput f15Cancel = makeDacusFrame(15, tm::game::kStatusAttackHi4Start, 3.0f, 1.4f, 0, 2);
    addDacusEv(f15Cancel, tm::game::kStatusAttackDash, tm::game::kStatusAttackHi4Start);
    CHECK(dacusStep(st, f15Cancel));
    CHECK_EQ(static_cast<int>(kDacusSuccessGatling), static_cast<int>(st.last.outcome));
    CHECK_EQ(6, static_cast<int>(st.last.rawDashFrame));
    CHECK_EQ(2, static_cast<int>(st.last.nonHitlagDashFrame));
    CHECK_EQ(1, static_cast<int>(st.last.gatling));
}

TEST(stage4a_pplus_tech, dacus_miss_late_and_jump_cancel)
{
    DacusState st;
    dacusReset(st);

    // Late miss: Up + Attack pressed on RA-Basic[1] == 4 (1f late).
    DacusFrameInput f1 = makeDacusFrame(1, tm::game::kStatusAttackDash, 0.0f, 1.2f);
    f1.hasLiveRaBasic1 = 1;
    f1.raBasic1 = 1;
    addDacusEv(f1, 0x03, tm::game::kStatusAttackDash);
    dacusStep(st, f1);

    DacusFrameInput f2 = makeDacusFrame(2, tm::game::kStatusAttackDash, 1.2f, 1.2f);
    f2.hasLiveRaBasic1 = 1;
    f2.raBasic1 = 2;
    dacusStep(st, f2);

    DacusFrameInput f3 = makeDacusFrame(3, tm::game::kStatusAttackDash, 2.4f, 1.2f);
    f3.hasLiveRaBasic1 = 1;
    f3.raBasic1 = 3;
    dacusStep(st, f3);

    DacusFrameInput f4 = makeDacusFrame(4, tm::game::kStatusAttackDash, 3.6f, 1.2f);
    f4.hasLiveRaBasic1 = 1;
    f4.raBasic1 = 4;
    f4.stickY = 0.90f;
    f4.buttons = kDacusBtnAttack;
    CHECK(dacusStep(st, f4));
    CHECK_EQ(static_cast<int>(kDacusMissLate), static_cast<int>(st.last.outcome));
    CHECK_EQ(1, static_cast<int>(st.last.lateByFrames));
    CHECK_EQ(4, static_cast<int>(st.last.nonHitlagDashFrame));

    // Jump-Cancel Up-Smash miss: Jump_Squat (0x0A) -> Attack_Hi4_Start (0x30).
    DacusFrameInput jc = makeDacusFrame(20, tm::game::kStatusAttackHi4Start, 5.0f, 1.1f);
    addDacusEv(jc, tm::game::kStatusJumpSquat, tm::game::kStatusAttackHi4Start);
    CHECK(dacusStep(st, jc));
    CHECK_EQ(static_cast<int>(kDacusMissJumpCancel), static_cast<int>(st.last.outcome));
}

// ============================================================================
// Engine 3: B-Reverse, Wavebounce, Turnaround-B (Constants.asm:105-106)
// ============================================================================

TEST(stage4a_pplus_tech, breverse_frame5_flip_and_frame6_exact_neg1x_all_variants)
{
    BReverseState st;

    // 1. B-Reverse (lr0=+1, lr1=+1, lr5=-1, vx5=+1.30, vx6=-1.28 -> ratio ~0.985, NO 0.8x decay).
    breverseReset(st);
    breverseStep(st, makeBRevFrame(1, 0x0B, 0, 1.0f, 1.32f, 0.0f));
    BReverseFrameInput sp1 = makeBRevFrame(2, 0x112, 4, 1.0f, 1.30f, 0.0f);
    addBRevEv(sp1, 0x0B, 0x112);
    CHECK(!breverseStep(st, sp1));
    CHECK(!breverseStep(st, makeBRevFrame(3, 0x112, 3, 1.0f, 1.30f, 0.0f)));
    CHECK(!breverseStep(st, makeBRevFrame(4, 0x112, 2, 1.0f, 1.30f, 0.0f)));
    CHECK(!breverseStep(st, makeBRevFrame(5, 0x112, 1, 1.0f, 1.30f, 0.0f)));
    // Frame 5 (step 6): LA-Basic[55] 1 -> 0, lr flips to -1.0, vx5 still +1.30.
    CHECK(!breverseStep(st, makeBRevFrame(6, 0x112, 0, -1.0f, 1.30f, -1.0f)));
    // Frame 6 (step 7): reversed vx6 = -1.28 appears here!
    CHECK(breverseStep(st, makeBRevFrame(7, 0x112, 0, -1.0f, -1.28f, 0.0f)));
    CHECK_EQ(static_cast<int>(kBRevBReverse), static_cast<int>(st.last.outcome));
    CHECK_NEAR(1.30f, st.last.vxBefore, 0.001);
    CHECK_NEAR(-1.28f, st.last.vxAfter, 0.001);
    CHECK_NEAR(1.28f / 1.30f, st.last.momentumRatio, 0.001);
    CHECK_EQ(1u, st.bReverseCount);

    // 2. Wavebounce (Lucas 0x115 -> 0x11F sub-status: lr0=+1, lr1=-1, lr5=+1, vx6 reversed!).
    breverseReset(st);
    breverseStep(st, makeBRevFrame(1, 0x0B, 0, 1.0f, 1.21f, 0.0f));
    BReverseFrameInput wb1 = makeBRevFrame(2, 0x115, 4, -1.0f, 1.21f, -0.38f);
    addBRevEv(wb1, 0x0B, 0x115);
    breverseStep(st, wb1);
    breverseStep(st, makeBRevFrame(3, 0x11F, 3, -1.0f, 1.21f, 0.0f));
    breverseStep(st, makeBRevFrame(4, 0x11F, 2, -1.0f, 1.21f, 0.0f));
    breverseStep(st, makeBRevFrame(5, 0x11F, 1, -1.0f, 1.21f, 0.0f));
    breverseStep(st, makeBRevFrame(6, 0x11F, 0, 1.0f, 1.21f, 1.0f));
    CHECK(breverseStep(st, makeBRevFrame(7, 0x11F, 0, 1.0f, -1.18f, 0.0f)));
    CHECK_EQ(static_cast<int>(kBRevWavebounce), static_cast<int>(st.last.outcome));
    CHECK_NEAR(-1.18f, st.last.vxAfter, 0.001);
    CHECK_EQ(1u, st.wavebounceCount);

    // 3. Turnaround-B (lr0=+1, lr1=-1, lr5=-1, vx preserved forward!).
    breverseReset(st);
    breverseStep(st, makeBRevFrame(1, 0x0B, 0, 1.0f, 1.25f, 0.0f));
    BReverseFrameInput tb1 = makeBRevFrame(2, 0x112, 4, -1.0f, 1.25f, -0.38f);
    addBRevEv(tb1, 0x0B, 0x112);
    breverseStep(st, tb1);
    breverseStep(st, makeBRevFrame(3, 0x112, 3, -1.0f, 1.23f, 0.0f));
    breverseStep(st, makeBRevFrame(4, 0x112, 2, -1.0f, 1.21f, 0.0f));
    breverseStep(st, makeBRevFrame(5, 0x112, 1, -1.0f, 1.19f, 0.0f));
    breverseStep(st, makeBRevFrame(6, 0x112, 0, -1.0f, 1.17f, 0.0f));
    CHECK(breverseStep(st, makeBRevFrame(7, 0x112, 0, -1.0f, 1.15f, 0.0f)));
    CHECK_EQ(static_cast<int>(kBRevTurnaroundB), static_cast<int>(st.last.outcome));
    CHECK(st.last.vxAfter > 0.0f);
    CHECK_EQ(1u, st.turnaroundCount);
}

TEST(stage4a_pplus_tech, breverse_neutral_early_and_late_flick_hints)
{
    BReverseState st;

    // Early flick: opposite stick pulsed on Frame 3 (LA-Basic[55]==2) and released before Frame 5 -> 2f early.
    breverseReset(st);
    breverseStep(st, makeBRevFrame(1, 0x0B, 0, 1.0f, 1.20f, 0.0f));
    BReverseFrameInput e1 = makeBRevFrame(2, 0x112, 4, 1.0f, 1.20f, 0.0f);
    addBRevEv(e1, 0x0B, 0x112);
    breverseStep(st, e1);
    breverseStep(st, makeBRevFrame(3, 0x112, 3, 1.0f, 1.20f, 0.0f));  // SpF 2
    breverseStep(st, makeBRevFrame(4, 0x112, 2, 1.0f, 1.20f, -1.0f)); // SpF 3 opposite pulse
    breverseStep(st, makeBRevFrame(5, 0x112, 1, 1.0f, 1.20f, 0.0f));  // SpF 4 released
    breverseStep(st, makeBRevFrame(6, 0x112, 0, 1.0f, 1.20f, 0.0f));  // SpF 5 neutral -> no flip
    CHECK(breverseStep(st, makeBRevFrame(7, 0x112, 0, 1.0f, 1.18f, 0.0f)));
    CHECK_EQ(static_cast<int>(kBRevNeutral), static_cast<int>(st.last.outcome));
    CHECK_EQ(2, static_cast<int>(st.last.earlyFlickFrames));
    CHECK_EQ(0, static_cast<int>(st.last.lateFlickFrames));

    // Late flick: neutral through Frame 5, then opposite stick arrives 3 frames after Frame 5 (step 9).
    breverseReset(st);
    breverseStep(st, makeBRevFrame(1, 0x0B, 0, 1.0f, 1.20f, 0.0f));
    BReverseFrameInput l1 = makeBRevFrame(2, 0x112, 4, 1.0f, 1.20f, 0.0f);
    addBRevEv(l1, 0x0B, 0x112);
    breverseStep(st, l1);
    breverseStep(st, makeBRevFrame(3, 0x112, 3, 1.0f, 1.20f, 0.0f));
    breverseStep(st, makeBRevFrame(4, 0x112, 2, 1.0f, 1.20f, 0.0f));
    breverseStep(st, makeBRevFrame(5, 0x112, 1, 1.0f, 1.20f, 0.0f));
    breverseStep(st, makeBRevFrame(6, 0x112, 0, 1.0f, 1.20f, 0.0f)); // Frame 5 (reversalFrame = 6)
    CHECK(breverseStep(st, makeBRevFrame(7, 0x112, 0, 1.0f, 1.18f, 0.0f))); // Frame 6 (+1)
    CHECK_EQ(static_cast<int>(kBRevNeutral), static_cast<int>(st.last.outcome));
    CHECK_EQ(0, static_cast<int>(st.last.lateFlickFrames));
    breverseStep(st, makeBRevFrame(8, 0x112, 0, 1.0f, 1.16f, 0.0f));        // +2
    breverseStep(st, makeBRevFrame(9, 0x112, 0, 1.0f, 1.14f, -1.0f));       // +3 late flick!
    CHECK_EQ(3, static_cast<int>(st.last.lateFlickFrames));
    CHECK_EQ(1, static_cast<int>(st.lateFlickThisFrame));

    // Stationary/snapback Turn-B (vx == 0, no momentum reversal) must NEVER classify as Wavebounce!
    breverseReset(st);
    BReverseFrameInput g0 = makeBRevFrame(1, 0x00, 0, 1.0f, 0.0f, 0.0f);
    g0.airborne = 0;
    breverseStep(st, g0);
    BReverseFrameInput g1 = makeBRevFrame(2, 0x112, 4, -1.0f, 0.0f, -0.5f);
    g1.airborne = 0;
    addBRevEv(g1, 0x00, 0x112);
    breverseStep(st, g1);
    for (int f = 3; f <= 5; f++)
    {
        BReverseFrameInput gf = makeBRevFrame(f, 0x112, 6 - f, -1.0f, 0.0f, 0.0f);
        gf.airborne = 0;
        breverseStep(st, gf);
    }
    BReverseFrameInput g5 = makeBRevFrame(6, 0x112, 0, 1.0f, 0.0f, 0.5f);
    g5.airborne = 0;
    breverseStep(st, g5);
    BReverseFrameInput g6 = makeBRevFrame(7, 0x112, 0, 1.0f, 0.0f, 0.0f);
    g6.airborne = 0;
    CHECK(breverseStep(st, g6));
    CHECK(st.last.outcome != kBRevWavebounce);
}

// ============================================================================
// Engine 4: Footstool & Lock + AGT (MoveDef/Misc.asm, Tethers.asm)
// ============================================================================

TEST(stage4a_pplus_tech, footstool_grounded_airborne_tech_lock_and_taunt_lockout)
{
    FootstoolAgtState st;
    footstoolAgtReset(st);

    // 1. Taunt-spam lockout failure: airborne near opponent in slot 2 (multi-fighter!) with LA-Basic[82] == 12 < 20.
    FootstoolAgtFrameInput failIn = makeFaFrame(10, 0, 0x0E, 1);
    failIn.x = 10.0f;
    failIn.y = 14.0f;
    failIn.buttons = 1u << 10; // Appeal_Hi
    failIn.laBasic82 = 12;
    failIn.opponentCount = 2;
    failIn.opponents[0].slot = 1;
    failIn.opponents[0].x = -60.0f; // far away
    failIn.opponents[1].slot = 2;
    failIn.opponents[1].x = 12.0f;  // nearby opponent in 3-player match!
    failIn.opponents[1].y = 4.0f;
    footstoolAgtStep(st, failIn);
    CHECK_EQ(static_cast<int>(kFootstoolFailTauntLockout), static_cast<int>(st.lastFootstool.outcome));
    CHECK_EQ(12, static_cast<int>(st.lastFootstool.tauntLockoutFrames));
    CHECK_EQ(1u, st.failLockoutCount);

    // 2. Grounded shorthop footstool (Tread_Jump 0x6D + RA-Bit[6], victim Tread_Damage 0x6E).
    FootstoolAgtFrameInput gnd = makeFaFrame(35, 0, tm::game::kStatusTreadJump, 1);
    gnd.x = 12.0f;
    gnd.y = 14.0f;
    gnd.laBasic82 = 25;
    gnd.statusFlags0 = kFaShortHopFlagBit;
    addFaEv(gnd, 0x0E, tm::game::kStatusTreadJump, kFaShortHopFlagBit);
    gnd.opponentCount = 1;
    gnd.opponents[0].slot = 2;
    gnd.opponents[0].status = tm::game::kStatusTreadDamage;
    gnd.opponents[0].x = 12.0f;
    gnd.opponents[0].y = 0.0f;
    footstoolAgtStep(st, gnd);
    CHECK_EQ(static_cast<int>(kFootstoolGrounded), static_cast<int>(st.lastFootstool.outcome));
    CHECK_EQ(1, static_cast<int>(st.lastFootstool.shortHop));
    CHECK_EQ(2, static_cast<int>(st.lastFootstool.victimSlot));
    CHECK_EQ(1u, st.footstoolCount);

    // 3. Airborne footstool -> victim misses tech (Tread_Fall 0x71 -> Down 0x4A) -> attacker hits = Footstool Lock!
    FootstoolAgtFrameInput airFs = makeFaFrame(60, 0, tm::game::kStatusTreadJump, 1);
    airFs.x = 20.0f;
    airFs.y = 22.0f;
    airFs.laBasic82 = 25;
    addFaEv(airFs, 0x0E, tm::game::kStatusTreadJump);
    airFs.opponentCount = 1;
    airFs.opponents[0].slot = 3;
    airFs.opponents[0].status = tm::game::kStatusTreadDamageAir;
    airFs.opponents[0].airborne = 1;
    airFs.opponents[0].x = 20.0f;
    airFs.opponents[0].y = 14.0f;
    footstoolAgtStep(st, airFs);
    CHECK_EQ(static_cast<int>(kFootstoolAirborne), static_cast<int>(st.lastFootstool.outcome));
    CHECK_EQ(3, static_cast<int>(st.lastFootstool.victimSlot));

    // Victim falls into Down (missed tech).
    FootstoolAgtFrameInput missTech = makeFaFrame(75, 0, 0x0E, 1);
    missTech.opponentCount = 1;
    missTech.opponents[0].slot = 3;
    missTech.opponents[0].status = tm::game::kStatusDown;
    missTech.opponents[0].eventCount = 1;
    missTech.opponents[0].events[0].prev = tm::game::kStatusTreadFall;
    missTech.opponents[0].events[0].status = tm::game::kStatusDown;
    footstoolAgtStep(st, missTech);
    CHECK_EQ(1, static_cast<int>(st.lastFootstool.victimMissedTech));
    CHECK_EQ(0, static_cast<int>(st.lastFootstool.victimTeched));

    // Attacker hits victim during Down (0x4A..0x4E) -> Footstool Lock!
    FootstoolAgtFrameInput lockHit = makeFaFrame(80, 0, 0x33, 1);
    lockHit.hitDealt = 1;
    lockHit.hitDealtTarget = 3;
    lockHit.opponentCount = 1;
    lockHit.opponents[0].slot = 3;
    lockHit.opponents[0].status = tm::game::kStatusDownDamage;
    lockHit.opponents[0].hitReceived = 1;
    lockHit.opponents[0].lastReceivedOther = 0;
    footstoolAgtStep(st, lockHit);
    CHECK_EQ(1, static_cast<int>(st.lastFootstool.footstoolLockHit));
    CHECK_EQ(1u, st.lockCount);

    // 4. Airborne footstool where victim techs ground impact (0x71 -> Passive 0x60).
    FootstoolAgtFrameInput airFs2 = makeFaFrame(120, 0, tm::game::kStatusTreadJump, 1);
    airFs2.laBasic82 = 30;
    addFaEv(airFs2, 0x0E, tm::game::kStatusTreadJump);
    airFs2.opponentCount = 1;
    airFs2.opponents[0].slot = 1;
    airFs2.opponents[0].status = tm::game::kStatusTreadDamageAir;
    footstoolAgtStep(st, airFs2);
    FootstoolAgtFrameInput teched = makeFaFrame(135, 0, 0x0E, 1);
    teched.opponentCount = 1;
    teched.opponents[0].slot = 1;
    teched.opponents[0].status = tm::game::kStatusPassive;
    teched.opponents[0].eventCount = 1;
    teched.opponents[0].events[0].prev = tm::game::kStatusTreadFall;
    teched.opponents[0].events[0].status = tm::game::kStatusPassive;
    footstoolAgtStep(st, teched);
    CHECK_EQ(1, static_cast<int>(st.lastFootstool.victimTeched));
    CHECK_EQ(0, static_cast<int>(st.lastFootstool.footstoolLockHit));
}

TEST(stage4a_pplus_tech, agt_chain_la81_landing_reset_and_grounded_glide_toss)
{
    FootstoolAgtState st;
    footstoolAgtReset(st);

    // 1. Frame-1 AGT: Escape_Air (0x21) -> Item_Throw (0x9B) on same frame or next frame, LA-Basic[81] = 1.
    FootstoolAgtFrameInput f1 = makeFaFrame(10, 0, tm::game::kStatusEscapeAir, 1);
    f1.laBasic81 = 0;
    addFaEv(f1, 0x0B, tm::game::kStatusEscapeAir);
    footstoolAgtStep(st, f1);

    FootstoolAgtFrameInput f2 = makeFaFrame(11, 0, tm::game::kStatusItemThrow, 1);
    f2.laBasic81 = 1;
    f2.vx = 1.775f;
    f2.vy = 1.775f;
    addFaEv(f2, tm::game::kStatusEscapeAir, tm::game::kStatusItemThrow);
    footstoolAgtStep(st, f2);
    CHECK_EQ(1, static_cast<int>(st.agtCompletedThisFrame));
    CHECK_EQ(1, static_cast<int>(st.lastAgt.isAerial));
    CHECK_EQ(2, static_cast<int>(st.lastAgt.throwFrame));
    CHECK_EQ(1, static_cast<int>(st.lastAgt.agtChainCount));
    CHECK_EQ(1, static_cast<int>(st.currentAgtChain));
    CHECK_NEAR(1.775f, st.lastAgt.vxCarry, 0.001);
    CHECK_NEAR(1.775f, st.lastAgt.vyCarry, 0.001);

    // 2. Second consecutive mid-air AGT (frame-1 optimal same-frame cancel): LA-Basic[81] = 2!
    FootstoolAgtFrameInput f3 = makeFaFrame(25, 0, tm::game::kStatusItemThrow, 1);
    f3.laBasic81 = 2;
    f3.vx = 1.598f;
    f3.vy = 1.598f;
    addFaEv(f3, 0x0E, tm::game::kStatusEscapeAir);
    addFaEv(f3, tm::game::kStatusEscapeAir, tm::game::kStatusItemThrow);
    footstoolAgtStep(st, f3);
    CHECK_EQ(1, static_cast<int>(st.lastAgt.throwFrame));
    CHECK_EQ(2, static_cast<int>(st.lastAgt.agtChainCount));
    CHECK_EQ(2u, st.agtCount);

    // 3. Landing auto-resets LA-Basic[81] 2 -> 0 (VariableSet.asm:140).
    FootstoolAgtFrameInput fLand = makeFaFrame(40, 0, tm::game::kStatusLanding, 0);
    fLand.laBasic81 = 0;
    addFaEv(fLand, 0x0E, tm::game::kStatusLanding);
    footstoolAgtStep(st, fLand);
    CHECK_EQ(0, static_cast<int>(st.currentAgtChain));
    CHECK_EQ(1u, st.agtChainResetCount);
    CHECK_EQ(40, st.lastAgtResetFrame);

    // 4. Grounded Glide Toss: Escape_F (0x1F) -> Item_Throw (0x9B).
    FootstoolAgtFrameInput roll = makeFaFrame(60, 0, tm::game::kStatusEscapeF, 0);
    addFaEv(roll, 0x1B, tm::game::kStatusEscapeF);
    footstoolAgtStep(st, roll);
    FootstoolAgtFrameInput gThrow = makeFaFrame(61, 0, tm::game::kStatusItemThrow, 0);
    gThrow.vx = 2.1f;
    gThrow.vy = 0.0f;
    addFaEv(gThrow, tm::game::kStatusEscapeF, tm::game::kStatusItemThrow);
    footstoolAgtStep(st, gThrow);
    CHECK_EQ(0, static_cast<int>(st.lastAgt.isAerial));
    CHECK_EQ(2, static_cast<int>(st.lastAgt.throwFrame));
    CHECK_EQ(1u, st.groundedGlideTossCount);
}

// ============================================================================
// Engine 5: Floorhug / ASDI-Down & Crouch-Cancel (Hitstun.asm, Knockback.asm)
// ============================================================================

TEST(stage4a_pplus_tech, floorhug_cstick_priority_and_hitstun_saved)
{
    // C-Stick >= 0.7 overrides Control Stick (even if Control Stick points up!).
    AsdiEval e1 = ccDetEvalAsdi(0.0f, -0.85f, 0.0f, 1.0f, 1.0f);
    CHECK_EQ(1, static_cast<int>(e1.hasAsdi));
    CHECK_EQ(1, static_cast<int>(e1.fromCStick));
    CHECK_EQ(1, static_cast<int>(e1.asdiDown));
    CHECK_NEAR(-0.85f, e1.effY, 0.001);

    // Relative C-Stick X scales by lr (-1.0 flips X sign).
    AsdiEval e2 = ccDetEvalAsdi(0.8f, -0.2f, 0.0f, 0.0f, -1.0f);
    CHECK_EQ(1, static_cast<int>(e2.fromCStick));
    CHECK_NEAR(-0.8f, e2.effX, 0.001);
    CHECK_EQ(1, static_cast<int>(e2.asdiDown));

    // C-Stick below 0.7 radius (0.5^2 + 0.4^2 = 0.41 < 0.49) falls back to Control Stick.
    AsdiEval e3 = ccDetEvalAsdi(0.5f, -0.4f, 0.0f, -0.9f, 1.0f);
    CHECK_EQ(1, static_cast<int>(e3.hasAsdi));
    CHECK_EQ(0, static_cast<int>(e3.fromCStick));
    CHECK_EQ(1, static_cast<int>(e3.asdiDown));

    // Neither stick >= 0.7 -> no ASDI.
    AsdiEval e4 = ccDetEvalAsdi(0.3f, -0.3f, 0.4f, -0.4f, 1.0f);
    CHECK_EQ(0, static_cast<int>(e4.hasAsdi));
    CHECK_EQ(0, static_cast<int>(e4.asdiDown));

    // Hitstun Saved = max(0, hitstunAtLanding - (floor(landingFrame) + 1)).
    // Fox/Mario landingFrame = 3.0 -> lag = 4f. 18 - 4 = 14 saved.
    CHECK_EQ(14, static_cast<int>(ccDetComputeHitstunSaved(18, 3.0f)));
    // Bowser landingFrame = 4.0 -> lag = 5f. 18 - 5 = 13 saved.
    CHECK_EQ(13, static_cast<int>(ccDetComputeHitstunSaved(18, 4.0f)));
    // Clamped >= 0.
    CHECK_EQ(0, static_cast<int>(ccDetComputeHitstunSaved(3, 4.0f)));
}

TEST(stage4a_pplus_tech, floorhug_all_six_outcomes_and_true_counter_punish)
{
    CrouchCancelState st;

    // 1. kCcDetCrouchCancel + frame-1 punish + True Counter-Punish!
    crouchCancelReset(st);
    crouchCancelStep(st, makeFhFrame(1, tm::game::kStatusSquatWait));

    // Frame 2: hit received while crouching (0x12 -> 0x44), hitlag = 2, hitstun = 16, attacker = slot 1.
    CrouchCancelFrameInput h2 = makeFhFrame(2, tm::game::kStatusDamageAir, 2, 0, 16, 0);
    h2.hitReceived = 1;
    h2.attackerSlot = 1;
    h2.attackerCount = 1;
    h2.attackers[0].slot = 1;
    h2.attackers[0].actionable = 0;
    addFhEv(h2, tm::game::kStatusSquatWait, tm::game::kStatusDamageAir);
    crouchCancelStep(st, h2);

    // Frame 3: last hitlag frame (cur.hitlag == 1), C-Stick Down held!
    CrouchCancelFrameInput h3 = makeFhFrame(3, tm::game::kStatusDamageAir, 1, 2, 16, 16);
    h3.cStickY = -1.0f;
    h3.attackerCount = 1;
    h3.attackers[0].slot = 1;
    h3.attackers[0].actionable = 0;
    crouchCancelStep(st, h3);

    // Frame 4: hitlag ends (prevHitlag == 1 -> hitlag == 0), 0x44 -> 0x16 Landing with hitstun = 15!
    CrouchCancelFrameInput h4 = makeFhFrame(4, tm::game::kStatusLanding, 0, 1, 15, 16);
    h4.cStickY = -1.0f;
    h4.motionFrame = 0.0f;
    h4.motionRate = 1.0f;
    h4.attackerCount = 1;
    h4.attackers[0].slot = 1;
    h4.attackers[0].actionable = 0;
    addFhEv(h4, tm::game::kStatusDamageAir, tm::game::kStatusLanding);
    CHECK(crouchCancelStep(st, h4));
    CHECK_EQ(static_cast<int>(kCcDetCrouchCancel), static_cast<int>(st.last.outcome));
    CHECK_EQ(1, static_cast<int>(st.last.wasCrouching));
    CHECK_EQ(1, static_cast<int>(st.last.asdiDown));
    CHECK_EQ(1, static_cast<int>(st.last.asdiFromCStick));
    CHECK_EQ(15, static_cast<int>(st.last.hitstunAtLanding));
    CHECK_EQ(11, static_cast<int>(st.last.hitstunSaved)); // 15 - (floor(3.0) + 1) = 11

    // Frames 5, 6, 7: Landing animation frames 1.0, 2.0, 3.0 (at 3.0, 3+1 > 3.01 -> Frame 8 is first actionable!).
    for (int k = 1; k <= 3; k++)
    {
        CrouchCancelFrameInput lf = makeFhFrame(4 + k, tm::game::kStatusLanding, 0, 0, 15 - k, 16 - k);
        lf.motionFrame = static_cast<float>(k);
        lf.motionRate = 1.0f;
        lf.attackerCount = 1;
        lf.attackers[0].slot = 1;
        lf.attackers[0].actionable = 0;
        crouchCancelStep(st, lf);
    }

    // Frame 8: Frame-perfect counter-grab (0x16 -> 0x34 Catch) while attacker still in endlag!
    CrouchCancelFrameInput act8 = makeFhFrame(8, tm::game::kStatusCatch, 0, 0, 11, 12);
    act8.attackerCount = 1;
    act8.attackers[0].slot = 1;
    act8.attackers[0].actionable = 0;
    addFhEv(act8, tm::game::kStatusLanding, tm::game::kStatusCatch);
    crouchCancelStep(st, act8);
    CHECK_EQ(1, static_cast<int>(st.last.punishActFrame));

    // Frame 11: Catch_Pull (0x35) connects BEFORE attacker becomes actionable -> True Counter-Punish!
    CrouchCancelFrameInput pull11 = makeFhFrame(11, tm::game::kStatusCatchPull, 0, 0, 0, 0);
    pull11.attackerCount = 1;
    pull11.attackers[0].slot = 1;
    pull11.attackers[0].actionable = 0;
    addFhEv(pull11, tm::game::kStatusCatch, tm::game::kStatusCatchPull);
    crouchCancelStep(st, pull11);
    CHECK_EQ(1, static_cast<int>(st.last.trueCounterPunish));
    CHECK_EQ(1u, st.truePunishCount);

    // 2. kCcDetStandingAsdiDown (Wait 0x00 before hit, Control Stick Down).
    crouchCancelReset(st);
    crouchCancelStep(st, makeFhFrame(1, tm::game::kStatusWait));
    CrouchCancelFrameInput s2 = makeFhFrame(2, tm::game::kStatusDamageAir, 1, 0, 14, 0);
    s2.hitReceived = 1;
    s2.stickY = -1.0f;
    addFhEv(s2, tm::game::kStatusWait, tm::game::kStatusDamageAir);
    crouchCancelStep(st, s2);
    CrouchCancelFrameInput s3 = makeFhFrame(3, tm::game::kStatusLanding, 0, 1, 13, 14);
    s3.stickY = -1.0f;
    addFhEv(s3, tm::game::kStatusDamageAir, tm::game::kStatusLanding);
    CHECK(crouchCancelStep(st, s3));
    CHECK_EQ(static_cast<int>(kCcDetStandingAsdiDown), static_cast<int>(st.last.outcome));
    CHECK_EQ(0, static_cast<int>(st.last.wasCrouching));
    CHECK_EQ(1, static_cast<int>(st.last.asdiDown));
    CHECK_EQ(0, static_cast<int>(st.last.asdiFromCStick));
    CHECK_EQ(9, static_cast<int>(st.last.hitstunSaved)); // 13 - 4 = 9

    // 3. kCcDetGroundedCc (Squat 0x11 -> Damage 0x43, no 0x44).
    crouchCancelReset(st);
    crouchCancelStep(st, makeFhFrame(1, tm::game::kStatusSquat));
    CrouchCancelFrameInput g2 = makeFhFrame(2, tm::game::kStatusDamage, 1, 0, 6, 0);
    g2.hitReceived = 1;
    g2.stickY = -1.0f;
    addFhEv(g2, tm::game::kStatusSquat, tm::game::kStatusDamage);
    crouchCancelStep(st, g2);
    CrouchCancelFrameInput g3 = makeFhFrame(3, tm::game::kStatusDamage, 0, 1, 5, 6);
    g3.stickY = -1.0f;
    CHECK(crouchCancelStep(st, g3));
    CHECK_EQ(static_cast<int>(kCcDetGroundedCc), static_cast<int>(st.last.outcome));
    CHECK_EQ(1, static_cast<int>(st.last.wasCrouching));

    // 4. kCcDetAsdiDownGroundTech (0x45 Damage_Fly + ASDI-Down + Passive 0x60).
    crouchCancelReset(st);
    crouchCancelStep(st, makeFhFrame(1, tm::game::kStatusWait));
    CrouchCancelFrameInput t2 = makeFhFrame(2, tm::game::kStatusDamageFly, 1, 0, 30, 0);
    t2.hitReceived = 1;
    t2.cStickY = -1.0f;
    addFhEv(t2, tm::game::kStatusWait, tm::game::kStatusDamageFly);
    crouchCancelStep(st, t2);
    CrouchCancelFrameInput t3 = makeFhFrame(3, tm::game::kStatusPassive, 0, 1, 0, 30);
    t3.cStickY = -1.0f;
    addFhEv(t3, tm::game::kStatusDamageFly, tm::game::kStatusPassive);
    CHECK(crouchCancelStep(st, t3));
    CHECK_EQ(static_cast<int>(kCcDetAsdiDownGroundTech), static_cast<int>(st.last.outcome));
    CHECK_EQ(1, static_cast<int>(st.last.asdiDown));

    // 5. kCcDetBrokenTumble (0x45 Damage_Fly without ground tech).
    crouchCancelReset(st);
    crouchCancelStep(st, makeFhFrame(1, tm::game::kStatusSquatWait));
    CrouchCancelFrameInput b2 = makeFhFrame(2, tm::game::kStatusDamageFly, 1, 0, 35, 0);
    b2.hitReceived = 1;
    b2.stickY = -1.0f;
    addFhEv(b2, tm::game::kStatusSquatWait, tm::game::kStatusDamageFly);
    crouchCancelStep(st, b2);
    bool emittedTumble = false;
    for (int f = 3; f <= 10; f++)
    {
        CrouchCancelFrameInput bf = makeFhFrame(f, tm::game::kStatusDamageFly, 0, (f == 3 ? 1 : 0), 35 - (f - 2), 35);
        bf.airborne = 1;
        if (crouchCancelStep(st, bf))
        {
            emittedTumble = true;
            break;
        }
    }
    CHECK(emittedTumble);
    CHECK_EQ(static_cast<int>(kCcDetBrokenTumble), static_cast<int>(st.last.outcome));

    // 6. kCcDetMissedAsdiDown (0x44 without cancelling into 0x16).
    crouchCancelReset(st);
    crouchCancelStep(st, makeFhFrame(1, tm::game::kStatusWait));
    CrouchCancelFrameInput m2 = makeFhFrame(2, tm::game::kStatusDamageAir, 1, 0, 14, 0);
    m2.hitReceived = 1;
    addFhEv(m2, tm::game::kStatusWait, tm::game::kStatusDamageAir);
    crouchCancelStep(st, m2);
    crouchCancelStep(st, makeFhFrame(3, tm::game::kStatusDamageAir, 0, 1, 13, 14));
    CHECK(crouchCancelStep(st, makeFhFrame(4, tm::game::kStatusDamageAir, 0, 0, 12, 13)));
    CHECK_EQ(static_cast<int>(kCcDetMissedAsdiDown), static_cast<int>(st.last.outcome));
    CHECK_EQ(0, static_cast<int>(st.last.asdiDown));

    // 7. Standing grounded Damage (0x43) without crouch/ASDI-down also emits kCcDetMissedAsdiDown!
    crouchCancelReset(st);
    crouchCancelStep(st, makeFhFrame(1, tm::game::kStatusWait));
    CrouchCancelFrameInput ghit = makeFhFrame(2, tm::game::kStatusDamage, 1, 0, 10, 0);
    ghit.hitReceived = 1;
    addFhEv(ghit, tm::game::kStatusWait, tm::game::kStatusDamage);
    crouchCancelStep(st, ghit);
    CHECK(crouchCancelStep(st, makeFhFrame(3, tm::game::kStatusDamage, 0, 0, 9, 10)));
    CHECK_EQ(static_cast<int>(kCcDetMissedAsdiDown), static_cast<int>(st.last.outcome));
    CHECK_EQ(1u, st.hitCount);
    CHECK_EQ(0u, st.cancelCount);
}

TEST(stage4a_pplus_tech, debug_block_layout_multi_slot_and_savestate_reset)
{
    // Verify exact 4-byte aligned binary layout expected by scripts/stage4a_pplus_tech_tests.py.
    CHECK_EQ(152u, static_cast<unsigned>(sizeof(PPlusTechDebugSlot)));
    CHECK_EQ(16u + 4u * 152u, static_cast<unsigned>(sizeof(PPlusTechDebugBlock)));

    // Verify independent multi-fighter slots (slots 0..3) and clean reset on savestate load.
    RarState rars[4];
    DacusState dacuses[4];
    BReverseState brevs[4];
    FootstoolAgtState fas[4];
    CrouchCancelState fhs[4];
    for (int i = 0; i < 4; i++)
    {
        rarReset(rars[i]);
        dacusReset(dacuses[i]);
        breverseReset(brevs[i]);
        footstoolAgtReset(fas[i]);
        crouchCancelReset(fhs[i]);
    }

    // Mutate slot 2 only; slots 0, 1, 3 must remain completely untouched.
    rarStep(rars[2], makeRarFrame(1, tm::game::kStatusRun, 1.0f, 2.0f));
    RarFrameInput tr = makeRarFrame(2, tm::game::kStatusTurnRun, -1.0f, 1.8f);
    addRarEv(tr, tm::game::kStatusRun, tm::game::kStatusTurnRun);
    rarStep(rars[2], tr);
    RarFrameInput js = makeRarFrame(3, tm::game::kStatusJumpSquat, -1.0f, 1.7f);
    addRarEv(js, tm::game::kStatusTurnRun, tm::game::kStatusJumpSquat);
    rarStep(rars[2], js);
    RarFrameInput jp = makeRarFrame(6, tm::game::kStatusJump, -1.0f, 1.6f, 1);
    addRarEv(jp, tm::game::kStatusJumpSquat, tm::game::kStatusJump);
    rarStep(rars[2], jp);
    RarFrameInput ba = makeRarFrame(7, tm::game::kStatusAttackAir, -1.0f, 1.5f, 1, kRarMotionAttackAirB);
    addRarEv(ba, tm::game::kStatusJump, tm::game::kStatusAttackAir);
    rarStep(rars[2], ba);
    CHECK_EQ(1u, rars[2].successBairCount);
    CHECK_EQ(0u, rars[0].attempts);
    CHECK_EQ(0u, rars[1].attempts);
    CHECK_EQ(0u, rars[3].attempts);

    // Savestate reset clears all transient and cumulative fields cleanly.
    rarReset(rars[2]);
    CHECK_EQ(0u, rars[2].attempts);
    CHECK_EQ(0u, rars[2].successBairCount);
    CHECK_EQ(static_cast<int>(kRarNone), static_cast<int>(rars[2].last.outcome));
}

TEST(stage4a_pplus_tech, breverse_early_landing_aborts_frame5_and_frame6)
{
    BReverseState st;

    // 1. Short-hop special lands on Special Frame 5 (Landing 0x16 as LA-Basic[55] drops 1 -> 0).
    breverseReset(st);
    breverseStep(st, makeBRevFrame(1, 0x0B, 0, 1.0f, 1.25f, 0.0f));
    BReverseFrameInput sp1 = makeBRevFrame(2, 0x112, 4, 1.0f, 1.25f, 0.0f);
    addBRevEv(sp1, 0x0B, 0x112);
    CHECK(!breverseStep(st, sp1));
    CHECK(!breverseStep(st, makeBRevFrame(3, 0x112, 3, 1.0f, 1.24f, 0.0f)));
    CHECK(!breverseStep(st, makeBRevFrame(4, 0x112, 2, 1.0f, 1.23f, 0.0f)));
    CHECK(!breverseStep(st, makeBRevFrame(5, 0x112, 1, 1.0f, 1.22f, 0.0f)));
    BReverseFrameInput land5 = makeBRevFrame(6, 0x16, 0, 1.0f, 0.30f, -1.0f, 0);
    addBRevEv(land5, 0x112, 0x16);
    CHECK(!breverseStep(st, land5));
    CHECK_EQ(static_cast<int>(kBRevPhaseIdle), static_cast<int>(st.phase));
    CHECK_EQ(0u, st.attempts);
    CHECK_EQ(0, static_cast<int>(st.completedThisFrame));
    CHECK(!breverseStep(st, makeBRevFrame(7, 0x16, 0, 1.0f, 0.10f, 0.0f, 0)));
    CHECK_EQ(0u, st.attempts);

    // 2. Special completes Frame 5 airborne, then lands on Special Frame 6 (Landing 0x16).
    breverseReset(st);
    breverseStep(st, makeBRevFrame(10, 0x0B, 0, 1.0f, 1.30f, 0.0f));
    BReverseFrameInput sp2 = makeBRevFrame(11, 0x112, 4, 1.0f, 1.30f, 0.0f);
    addBRevEv(sp2, 0x0B, 0x112);
    CHECK(!breverseStep(st, sp2));
    CHECK(!breverseStep(st, makeBRevFrame(12, 0x112, 3, 1.0f, 1.30f, 0.0f)));
    CHECK(!breverseStep(st, makeBRevFrame(13, 0x112, 2, 1.0f, 1.30f, 0.0f)));
    CHECK(!breverseStep(st, makeBRevFrame(14, 0x112, 1, 1.0f, 1.30f, 0.0f)));
    CHECK(!breverseStep(st, makeBRevFrame(15, 0x112, 0, -1.0f, 1.30f, -1.0f)));
    CHECK_EQ(static_cast<int>(kBRevPhaseWaitFrame6), static_cast<int>(st.phase));
    BReverseFrameInput land6 = makeBRevFrame(16, 0x16, 0, -1.0f, 0.25f, 0.0f, 0);
    addBRevEv(land6, 0x112, 0x16);
    CHECK(!breverseStep(st, land6));
    CHECK_EQ(static_cast<int>(kBRevPhaseIdle), static_cast<int>(st.phase));
    CHECK_EQ(0u, st.attempts);
    CHECK_EQ(0, static_cast<int>(st.completedThisFrame));
}

TEST(stage4a_pplus_tech, footstool_airborne_victim_interrupted_midair_clears_watch)
{
    FootstoolAgtState st;
    footstoolAgtReset(st);

    // Airborne footstool pairs victim in slot 1 (Tread_Damage_Air 0x70).
    FootstoolAgtFrameInput airFs = makeFaFrame(20, 0, tm::game::kStatusTreadJump, 1);
    airFs.x = 15.0f;
    airFs.y = 22.0f;
    airFs.laBasic82 = 30;
    addFaEv(airFs, 0x0E, tm::game::kStatusTreadJump);
    airFs.opponentCount = 1;
    airFs.opponents[0].slot = 1;
    airFs.opponents[0].status = tm::game::kStatusTreadDamageAir;
    airFs.opponents[0].airborne = 1;
    airFs.opponents[0].x = 15.0f;
    airFs.opponents[0].y = 14.0f;
    footstoolAgtStep(st, airFs);
    CHECK_EQ(static_cast<int>(kFootstoolAirborne), static_cast<int>(st.lastFootstool.outcome));
    CHECK_EQ(1, static_cast<int>(st.watchingVictim));

    // Victim transitions into Tread_Fall (0x71) while still airborne.
    FootstoolAgtFrameInput fall = makeFaFrame(25, 0, 0x0E, 1);
    fall.opponentCount = 1;
    fall.opponents[0].slot = 1;
    fall.opponents[0].status = tm::game::kStatusTreadFall;
    fall.opponents[0].airborne = 1;
    footstoolAgtStep(st, fall);
    CHECK_EQ(1, static_cast<int>(st.watchingVictim));

    // Victim is interrupted mid-air into Damage_Fly (0x45) while airborne = 1 -> watch clears immediately.
    FootstoolAgtFrameInput hitMidAir = makeFaFrame(28, 0, 0x33, 1);
    hitMidAir.opponentCount = 1;
    hitMidAir.opponents[0].slot = 1;
    hitMidAir.opponents[0].status = 0x45;
    hitMidAir.opponents[0].airborne = 1;
    hitMidAir.opponents[0].hitReceived = 1;
    footstoolAgtStep(st, hitMidAir);
    CHECK_EQ(0, static_cast<int>(st.watchingVictim));

    // Victim later lands in Down (0x4A) and gets hit into Down_Damage (0x54): must NOT credit a footstool lock.
    FootstoolAgtFrameInput laterDown = makeFaFrame(45, 0, 0x00, 0);
    laterDown.opponentCount = 1;
    laterDown.opponents[0].slot = 1;
    laterDown.opponents[0].status = tm::game::kStatusDown;
    laterDown.opponents[0].airborne = 0;
    footstoolAgtStep(st, laterDown);

    FootstoolAgtFrameInput laterHit = makeFaFrame(50, 0, 0x24, 0);
    laterHit.hitDealt = 1;
    laterHit.hitDealtTarget = 1;
    laterHit.opponentCount = 1;
    laterHit.opponents[0].slot = 1;
    laterHit.opponents[0].status = tm::game::kStatusDownDamage;
    laterHit.opponents[0].hitReceived = 1;
    laterHit.opponents[0].lastReceivedOther = 0;
    footstoolAgtStep(st, laterHit);

    CHECK_EQ(0, static_cast<int>(st.lastFootstool.victimMissedTech));
    CHECK_EQ(0, static_cast<int>(st.lastFootstool.footstoolLockHit));
    CHECK_EQ(0u, st.lockCount);
}

TEST(stage4a_pplus_tech, rar_brief_run_brake_gap_allowed_and_stale_rejected)
{
    RarState st;
    rarReset(st);

    // 1. 1-frame neutral gap: Run (f10) -> Run_Brake (f11) -> Turn_Run (f12) -> Jump_Squat (f13) -> Jump (f16) -> Bair (f17).
    CHECK(!rarStep(st, makeRarFrame(10, tm::game::kStatusRun, 1.0f, 2.0f)));
    RarFrameInput rb1 = makeRarFrame(11, tm::game::kStatusRunBrake, 1.0f, 1.85f);
    addRarEv(rb1, tm::game::kStatusRun, tm::game::kStatusRunBrake);
    CHECK(!rarStep(st, rb1));
    RarFrameInput tr1 = makeRarFrame(12, tm::game::kStatusTurnRun, -1.0f, 1.70f);
    addRarEv(tr1, tm::game::kStatusRunBrake, tm::game::kStatusTurnRun);
    CHECK(!rarStep(st, tr1));
    RarFrameInput js1 = makeRarFrame(13, tm::game::kStatusJumpSquat, -1.0f, 1.60f);
    addRarEv(js1, tm::game::kStatusTurnRun, tm::game::kStatusJumpSquat);
    CHECK(!rarStep(st, js1));
    RarFrameInput jp1 = makeRarFrame(16, tm::game::kStatusJump, -1.0f, 1.50f, 1);
    addRarEv(jp1, tm::game::kStatusJumpSquat, tm::game::kStatusJump);
    CHECK(!rarStep(st, jp1));
    RarFrameInput ba1 = makeRarFrame(17, tm::game::kStatusAttackAir, -1.0f, 1.48f, 1, kRarMotionAttackAirB);
    addRarEv(ba1, tm::game::kStatusJump, tm::game::kStatusAttackAir);
    CHECK(rarStep(st, ba1));
    CHECK_EQ(static_cast<int>(kRarSuccessBair), static_cast<int>(st.last.outcome));
    CHECK_EQ(1, static_cast<int>(st.last.turnRunFrames));
    CHECK_EQ(1, static_cast<int>(st.last.backwardMomentum));
    CHECK_NEAR(0.75f, st.last.momentumRetained, 0.001);
    CHECK_EQ(1u, st.attempts);
    CHECK_EQ(1u, st.successBairCount);

    // 2. Stale Run_Brake past kRarRunBrakeGap (4 frames): Run (f30) -> Run_Brake (f31..f34) -> Turn_Run (f35).
    CHECK(!rarStep(st, makeRarFrame(30, tm::game::kStatusRun, 1.0f, 2.0f)));
    RarFrameInput rb2 = makeRarFrame(31, tm::game::kStatusRunBrake, 1.0f, 1.5f);
    addRarEv(rb2, tm::game::kStatusRun, tm::game::kStatusRunBrake);
    rarStep(st, rb2);
    rarStep(st, makeRarFrame(32, tm::game::kStatusRunBrake, 1.0f, 1.1f));
    rarStep(st, makeRarFrame(33, tm::game::kStatusRunBrake, 1.0f, 0.8f));
    rarStep(st, makeRarFrame(34, tm::game::kStatusRunBrake, 1.0f, 0.5f));
    RarFrameInput tr2 = makeRarFrame(35, tm::game::kStatusTurnRun, -1.0f, 0.3f);
    addRarEv(tr2, tm::game::kStatusRunBrake, tm::game::kStatusTurnRun);
    rarStep(st, tr2);
    RarFrameInput js2 = makeRarFrame(36, tm::game::kStatusJumpSquat, -1.0f, 0.2f);
    addRarEv(js2, tm::game::kStatusTurnRun, tm::game::kStatusJumpSquat);
    rarStep(st, js2);
    RarFrameInput jp2 = makeRarFrame(39, tm::game::kStatusJump, -1.0f, 0.2f, 1);
    addRarEv(jp2, tm::game::kStatusJumpSquat, tm::game::kStatusJump);
    rarStep(st, jp2);
    RarFrameInput ba2 = makeRarFrame(40, tm::game::kStatusAttackAir, -1.0f, 0.2f, 1, kRarMotionAttackAirB);
    addRarEv(ba2, tm::game::kStatusJump, tm::game::kStatusAttackAir);
    CHECK(!rarStep(st, ba2));
    CHECK_EQ(1u, st.attempts);
    CHECK_EQ(1u, st.successBairCount);
}

TEST(stage4a_pplus_tech, footstool_f1_deferred_pairing_and_lcancel_edgecancel_jump_aerial)
{
    // 1. Airborne Footstool where attacker enters Tread_Jump on frame 10 and victim updates
    //    to Tread_Damage_Air on frame 11: footstool completion must wait for pairing and grade Airborne!
    FootstoolAgtState fa;
    footstoolAgtReset(fa);
    FootstoolAgtFrameInput f10 = makeFaFrame(10, 0, tm::game::kStatusTreadJump, 1);
    addFaEv(f10, 0x0E, tm::game::kStatusTreadJump);
    f10.opponentCount = 1;
    f10.opponents[0].slot = 1;
    f10.opponents[0].status = 0x0E; // not yet Tread_Damage_Air on F+0
    f10.opponents[0].airborne = 1;
    f10.opponents[0].x = 12.0f;
    f10.opponents[0].y = 14.0f;
    footstoolAgtStep(fa, f10);
    CHECK_EQ(0u, fa.footstoolCount);

    FootstoolAgtFrameInput f11 = makeFaFrame(11, 0, tm::game::kStatusTreadJump, 1);
    f11.opponentCount = 1;
    f11.opponents[0].slot = 1;
    f11.opponents[0].status = tm::game::kStatusTreadDamageAir;
    f11.opponents[0].airborne = 1;
    f11.opponents[0].x = 12.0f;
    f11.opponents[0].y = 14.0f;
    footstoolAgtStep(fa, f11);
    CHECK_EQ(1u, fa.footstoolCount);
    CHECK_EQ(static_cast<int>(kFootstoolAirborne), static_cast<int>(fa.lastFootstool.outcome));

    // 2. L-Cancel edge-cancel into JumpAerial (0x0C) on same frame as LandingAttackAir
    //    must silently ignore the landing without grading a miss.
    LcCoreState lc;
    lcCoreResetAll(lc);
    {
        LcFrameInput in;
        memset(&in, 0, sizeof(in));
        in.frame = 1;
        in.status = tm::game::kStatusAttackAir;
        in.prevStatus = 0x0B;
        in.eventCount = 1;
        in.events[0].prev = 0x0B;
        in.events[0].status = tm::game::kStatusAttackAir;
        lcCoreStep(lc, in);
    }
    {
        LcFrameInput in;
        memset(&in, 0, sizeof(in));
        in.frame = 8;
        in.status = tm::game::kStatusJumpAerial;
        in.prevStatus = tm::game::kStatusAttackAir;
        in.eventCount = 2;
        in.events[0].prev = tm::game::kStatusAttackAir;
        in.events[0].status = tm::game::kStatusLandingAttackAir;
        in.events[0].motionKind = 0x62;
        in.events[1].prev = tm::game::kStatusLandingAttackAir;
        in.events[1].status = tm::game::kStatusJumpAerial;
        in.events[1].motionKind = 0x0C;
        CHECK(!lcCoreStep(lc, in));
    }
    CHECK_EQ(0u, static_cast<unsigned>(lc.stats.total));
}
} // namespace s4a_pplus_unit
