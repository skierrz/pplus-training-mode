// Snake C4 recovery, reaction/techchase core, and Break the Targets! tests.
#include "extra/challenge_reaction_techchase_core.h"
#include "extra/challenge_snake_recovery_core.h"
#include "extra/break_targets_core.h"
#include "host/fixtures.h"
#include "host/test.h"
#include "shared/drill_session.h"
#include <stddef.h>
#include <string.h>

using namespace host::fix;

// ---- test_stage4c.cpp ----
namespace s4c_unit {
using namespace tm::extra;

namespace {
    enum { kFoxFt = 0x06 };


    ChallengeFrame makeFrame(s32 f, int ft, s16 st, u32 groups = 0, s16 mk = -1)
    {
        ChallengeFrame in;
        memset(&in, 0, sizeof(in));
        in.valid = 1;
        in.frame = f;
        in.ftKind = ft;
        in.status = st;
        in.motionKind = mk;
        in.groups = groups;
        in.lr = 1.0f;
        return in;
    }

    void addEv(ChallengeFrame& in, s16 prev, s16 st, s16 mk = -1)
    {
        in.events[in.eventCount].prev = prev;
        in.events[in.eventCount].status = st;
        in.events[in.eventCount].motionKind = mk;
        in.eventCount++;
    }
}

TEST(stage4c, reaction_lab_cues_exact_median_mean_and_ring_wrap)
{
    u16 ring[kReactionRingCap];
    ReactionTechchaseState st;
    reactionTechchaseResetAll(st, ring, kReactionRingCap);

    ChallengeFrame frames[2];
    frames[0] = makeFrame(10, kFoxFt, 0x00);
    frames[0].entryId = 0;
    frames[0].actionable = 1;
    frames[1] = makeFrame(10, kFoxFt, tm::game::kStatusPassiveFb);
    frames[1].entryId = 1;
    frames[1].lr = 1.0f;
    addEv(frames[1], tm::game::kStatusDamageFall, tm::game::kStatusPassiveFb, kRtMotPassiveStandF);

    reactionTechchaseStep(st, frames, 2, 0);
    CHECK_EQ(1, st.out.rlCueActive);
    CHECK_EQ(kCueTechRollRight, st.cueKind);

    frames[0] = makeFrame(24, kFoxFt, tm::game::kStatusDash);
    frames[0].entryId = 0;
    frames[0].actionable = 1;
    addEv(frames[0], 0x00, tm::game::kStatusDash);
    frames[1] = makeFrame(24, kFoxFt, 0x00);
    frames[1].entryId = 1;

    reactionTechchaseStep(st, frames, 2, 0);
    CHECK_EQ(1, st.sampledThisFrame);
    CHECK_EQ(1u, st.out.rlCount);
    CHECK_EQ(14u, st.out.rlMinFrames);
    CHECK_EQ(14u, st.out.rlMaxFrames);
    CHECK_NEAR(14.0f, st.out.rlMeanFrames, 0.001f);
    CHECK_NEAR(14.0f, st.out.rlMedianFrames, 0.001f);
    CHECK_EQ(kCueTechRollRight, st.out.rlLastCueKind);

    // {14, 20, 12, 30} -> min=12, max=30, mean=19.0, even median=17.0.
    reactionLabPushSample(st, 20, kCueTechNeutral);
    reactionLabPushSample(st, 12, kCueLedgeOption);
    reactionLabPushSample(st, 30, kCueGetupAttack);
    CHECK_EQ(4u, st.out.rlCount);
    CHECK_EQ(4u, st.out.rlRingCount);
    CHECK_EQ(12u, st.out.rlMinFrames);
    CHECK_EQ(30u, st.out.rlMaxFrames);
    CHECK_NEAR(19.0f, st.out.rlMeanFrames, 0.001f);
    CHECK_NEAR(17.0f, st.out.rlMedianFrames, 0.001f);

    // 5th sample -> {12, 14, 16, 20, 30}: odd median = 16.0.
    reactionLabPushSample(st, 16, kCueAttackStartup);
    CHECK_EQ(5u, st.out.rlCount);
    CHECK_NEAR(16.0f, st.out.rlMedianFrames, 0.001f);

    // Ring wrap-around past 64 samples.
    for (int i = 0; i < kReactionRingCap; i++)
    {
        reactionLabPushSample(st, 15, kCueTechNeutral);
    }
    CHECK_EQ(static_cast<u32>(5 + kReactionRingCap), st.out.rlCount);
    CHECK_EQ(static_cast<u32>(kReactionRingCap), st.out.rlRingCount);
    CHECK_EQ(15u, st.out.rlMinFrames);
    CHECK_EQ(15u, st.out.rlMaxFrames);
    CHECK_NEAR(15.0f, st.out.rlMeanFrames, 0.001f);
    CHECK_NEAR(15.0f, st.out.rlMedianFrames, 0.001f);
}

TEST(stage4c, universal_techchase_escape_perfect_delayed_and_caught)
{
    u16 ring[kReactionRingCap];
    ReactionTechchaseState st;
    reactionTechchaseResetAll(st, ring, kReactionRingCap);

    ChallengeFrame f;

    // 1. Throw -> Passive_Fb -> 0f frame-perfect Spotdodge escape.
    f = makeFrame(10, kFoxFt, tm::game::kStatusCaptureThrown);
    addEv(f, tm::game::kStatusCaptureWait, tm::game::kStatusCaptureThrown);
    reactionTechchaseStep(st, &f, 1, 0);
    CHECK_EQ(kTcPhaseVulnerable, st.out.tcPhase);

    f = makeFrame(25, kFoxFt, tm::game::kStatusPassiveFb);
    reactionTechchaseStep(st, &f, 1, 0);

    f = makeFrame(30, kFoxFt, tm::game::kStatusEscape);
    f.actionable = 1;
    addEv(f, tm::game::kStatusPassiveFb, tm::game::kStatusEscape);
    reactionTechchaseStep(st, &f, 1, 0);
    CHECK_EQ(1, st.tcCompletedThisFrame);
    CHECK_EQ(1u, st.out.tcEscapes);
    CHECK_EQ(1u, st.out.tcPerfectEscapes);
    CHECK_EQ(kTcToolSpotdodge, st.out.tcLastTool);
    CHECK_EQ(0u, st.out.tcLastTightness);
    CHECK_EQ(1u, st.out.tcStreak);

    // 2. Capture_Cut -> 3f delayed Jump escape.
    f = makeFrame(50, kFoxFt, tm::game::kStatusCaptureCut);
    addEv(f, tm::game::kStatusCaptureWait, tm::game::kStatusCaptureCut);
    reactionTechchaseStep(st, &f, 1, 0);

    f = makeFrame(55, kFoxFt, 0x00);
    f.actionable = 1;
    reactionTechchaseStep(st, &f, 1, 0);
    CHECK_EQ(kTcPhaseActionableWait, st.out.tcPhase);

    f = makeFrame(58, kFoxFt, tm::game::kStatusJumpSquat);
    f.actionable = 1;
    addEv(f, 0x00, tm::game::kStatusJumpSquat);
    reactionTechchaseStep(st, &f, 1, 0);
    CHECK_EQ(2u, st.out.tcEscapes);
    CHECK_EQ(1u, st.out.tcPerfectEscapes);
    CHECK_EQ(kTcToolJump, st.out.tcLastTool);
    CHECK_EQ(3u, st.out.tcLastTightness);
    CHECK_EQ(0u, st.out.tcBestTightness);
    CHECK_EQ(2u, st.out.tcStreak);

    // 3. Knockdown -> actionable -> re-grabbed before escaping -> caughtCount++.
    f = makeFrame(70, kFoxFt, tm::game::kStatusDown);
    reactionTechchaseStep(st, &f, 1, 0);
    f = makeFrame(75, kFoxFt, 0x00);
    f.actionable = 1;
    reactionTechchaseStep(st, &f, 1, 0);
    f = makeFrame(77, kFoxFt, tm::game::kStatusCapturePulled);
    addEv(f, 0x00, tm::game::kStatusCapturePulled);
    reactionTechchaseStep(st, &f, 1, 0);
    CHECK_EQ(1u, st.out.tcCaughtCount);
    CHECK_EQ(0u, st.out.tcStreak);
    CHECK_EQ(2u, st.out.tcBestStreak);
}

TEST(stage4c, snake_infinite_recovery_c4_and_grenade_loops)
{
    StageGeometry fd = makeFdGeom();
    SnakeRecoveryState st;
    snakeRecoveryResetAll(st);

    ChallengeFrame in = makeFrame(10, kSnkFtSnake, kSnkStCypherStart);
    in.airborne = 1;
    in.cypherLockout = 1;
    in.cypherStacks = 1.0f;
    in.damage = 20.0f;
    in.x = 115.0f;
    in.y = -40.0f;
    addEv(in, 0x0E, kSnkStCypherStart);
    CHECK(!snakeRecoveryStep(st, fd, in));
    CHECK_EQ(1, st.out.offstage);
    CHECK_EQ(1u, st.out.totalCyphers);
    CHECK_EQ(1, st.out.cypherStacks);
    CHECK_EQ(1, st.out.cypherLockout);

    // Air C4 drop (0x11D) then Detonate (0x119).
    in = makeFrame(30, kSnkFtSnake, kSnkStC4AirDrop);
    in.airborne = 1;
    in.cypherLockout = 1;
    in.cypherStacks = 1.0f;
    in.damage = 20.0f;
    in.x = 120.0f;
    in.y = -25.0f;
    addEv(in, kSnkStCypherCut, kSnkStC4AirDrop);
    snakeRecoveryStep(st, fd, in);

    in = makeFrame(45, kSnkFtSnake, kSnkStC4Detonate);
    in.airborne = 1;
    in.cypherLockout = 1;
    in.cypherStacks = 1.0f;
    in.damage = 20.0f;
    in.x = 120.0f;
    in.y = -35.0f;
    addEv(in, 0x0E, kSnkStC4Detonate);
    snakeRecoveryStep(st, fd, in);

    // Frame 73: C4 self-hit (+15% dmg, clears LA-Bit[61]).
    in = makeFrame(73, kSnkFtSnake, tm::game::kStatusDamageFly);
    in.hitstun = 18;
    in.airborne = 1;
    in.cypherLockout = 0;
    in.cypherStacks = 1.0f;
    in.damage = 35.0f;
    in.x = 122.0f;
    in.y = -60.0f;
    addEv(in, kSnkStC4Detonate, tm::game::kStatusDamageFly);
    CHECK(snakeRecoveryStep(st, fd, in));
    CHECK_EQ(1u, st.out.refreshCount);
    CHECK_EQ(1u, st.out.loopChain);
    CHECK_EQ(kSnakeSelfHitC4, st.out.lastSelfHitKind);
    CHECK_NEAR(15.0f, st.out.lastSelfHitDamage, 0.01f);

    // 2nd Cypher climbs from y=-60 to y=-5 -> altitudeRecovered = 55.0, stacks = 2.
    in = makeFrame(95, kSnkFtSnake, kSnkStCypherStart);
    in.airborne = 1;
    in.cypherLockout = 1;
    in.cypherStacks = 2.0f;
    in.damage = 35.0f;
    in.x = 105.0f;
    in.y = -5.0f;
    addEv(in, 0x49, kSnkStCypherStart);
    snakeRecoveryStep(st, fd, in);
    CHECK_EQ(2u, st.out.totalCyphers);
    CHECK_EQ(2, st.out.cypherStacks);
    CHECK_NEAR(55.0f, st.out.altitudeRecovered, 0.01f);

    // Grenade pull + 12% self-hit -> 2nd loop in chain!
    in = makeFrame(110, kSnkFtSnake, tm::game::kStatusSpecialN);
    in.airborne = 1;
    in.cypherLockout = 1;
    in.cypherStacks = 2.0f;
    in.damage = 35.0f;
    in.x = 102.0f;
    in.y = -20.0f;
    addEv(in, 0x0E, tm::game::kStatusSpecialN);
    snakeRecoveryStep(st, fd, in);

    in = makeFrame(140, kSnkFtSnake, tm::game::kStatusDamageFly);
    in.hitstun = 16;
    in.airborne = 1;
    in.cypherLockout = 0;
    in.cypherStacks = 2.0f;
    in.damage = 47.0f;
    in.x = 102.0f;
    in.y = -20.0f;
    addEv(in, 0x0E, tm::game::kStatusDamageFly);
    CHECK(snakeRecoveryStep(st, fd, in));
    CHECK_EQ(2u, st.out.refreshCount);
    CHECK_EQ(2u, st.out.loopChain);
    CHECK_EQ(2u, st.out.bestLoopChain);
    CHECK_EQ(kSnakeSelfHitGrenade, st.out.lastSelfHitKind);
    CHECK_NEAR(27.0f, st.out.totalSelfDamage, 0.01f);

    // Opponent-dealt hit must NOT increment self-hit refreshCount.
    in.frame = 155;
    in.damage = 59.0f;
    in.opponentDealtHit = 1;
    CHECK(!snakeRecoveryStep(st, fd, in));
    CHECK_EQ(2u, st.out.refreshCount);

    // Grab ledge -> completes recovery chain, resets transient loopChain.
    in = makeFrame(170, kSnkFtSnake, 0x74);
    in.airborne = 1;
    in.damage = 59.0f;
    in.x = 85.0f;
    in.y = 0.0f;
    addEv(in, kSnkStCypherHang, 0x74);
    snakeRecoveryStep(st, fd, in);
    CHECK_EQ(1u, st.out.completedRecoveries);
    CHECK_EQ(0u, st.out.loopChain);
    CHECK_EQ(2u, st.out.bestLoopChain);
    CHECK_EQ(6, snkClampStacks(7.0f));
    CHECK_EQ(0, snkClampStacks(-1.0f));
}

TEST(stage4c, regressions_reaction_lab_and_techchase_accuracy)
{
    u16 ring[kReactionRingCap];
    ReactionTechchaseState st;
    reactionTechchaseResetAll(st, ring, kReactionRingCap);

    // 2a & 2b. Stale StatusEvent::motionKind = 0x29 (Damage_Fall) while live
    // ov.motionKind = 0xC0 (Passive_Stand_B), facing right with positive launch
    // vx -> must use 0xC0 (rolling LEFT) AND same-frame dash on P1 must NOT
    // push a bogus 1f sample.
    ChallengeFrame frames[2];
    frames[0] = makeFrame(10, kFoxFt, tm::game::kStatusDash);
    frames[0].entryId = 0;
    frames[0].actionable = 1;
    frames[0].triggerButtons = 1u;
    addEv(frames[0], 0x00, tm::game::kStatusDash);

    frames[1] = makeFrame(10, kFoxFt, tm::game::kStatusPassiveFb, 0, kRtMotPassiveStandB);
    frames[1].entryId = 1;
    frames[1].lr = 1.0f;
    frames[1].vx = 1.8f; // opposite roll direction
    addEv(frames[1], tm::game::kStatusDamageFall, tm::game::kStatusPassiveFb, 0x29); // stale Damage_Fall subaction

    reactionTechchaseStep(st, frames, 2, 0);
    CHECK_EQ(1, st.out.rlCueActive);
    CHECK_EQ(kCueTechRollLeft, st.cueKind);
    CHECK_EQ(0u, st.out.rlCount); // no same-frame 1f false sample

    // Real response 12 frames later produces an exact 12f sample.
    frames[0] = makeFrame(22, kFoxFt, tm::game::kStatusJumpSquat);
    frames[0].entryId = 0;
    frames[0].actionable = 1;
    addEv(frames[0], 0x00, tm::game::kStatusJumpSquat);
    frames[1] = makeFrame(22, kFoxFt, 0x00);
    frames[1].entryId = 1;
    reactionTechchaseStep(st, frames, 2, 0);
    CHECK_EQ(1u, st.out.rlCount);
    CHECK_EQ(12u, st.out.rlLastFrames);
    CHECK_EQ(kCueTechRollLeft, st.out.rlLastCueKind);

    // 3. Techchase: Damage_Fall actionable -> lands into Passive_Fb (no hit/grab)
    // must return to kTcPhaseVulnerable WITHOUT incrementing tcCaughtCount or
    // resetting tcStreak; subsequent escape after tech increments streak.
    st.out.tcStreak = 2;
    st.out.tcBestStreak = 2;
    frames[0] = makeFrame(50, kFoxFt, tm::game::kStatusDamageFall);
    frames[0].entryId = 0;
    frames[0].hitstun = 4;
    addEv(frames[0], 0x45, tm::game::kStatusDamageFall);
    frames[1] = makeFrame(50, kFoxFt, 0x00);
    frames[1].entryId = 1;
    reactionTechchaseStep(st, frames, 2, 0);
    CHECK_EQ(kTcPhaseVulnerable, st.out.tcPhase);

    // Hitstun ends in Damage_Fall -> actionable wait.
    frames[0] = makeFrame(54, kFoxFt, tm::game::kStatusDamageFall);
    frames[0].entryId = 0;
    frames[0].hitstun = 0;
    frames[0].actionable = 1;
    frames[1].frame = 54;
    reactionTechchaseStep(st, frames, 2, 0);
    CHECK_EQ(kTcPhaseActionableWait, st.out.tcPhase);

    // Defender lands and tech-rolls (0x61) without being hit/grabbed -> NOT caught!
    frames[0] = makeFrame(56, kFoxFt, tm::game::kStatusPassiveFb);
    frames[0].entryId = 0;
    frames[0].hitstun = 0;
    frames[0].actionable = 0;
    addEv(frames[0], tm::game::kStatusDamageFall, tm::game::kStatusPassiveFb);
    frames[1].frame = 56;
    reactionTechchaseStep(st, frames, 2, 0);
    CHECK_EQ(kTcPhaseVulnerable, st.out.tcPhase);
    CHECK_EQ(0u, st.out.tcCaughtCount);
    CHECK_EQ(2u, st.out.tcStreak);

    // Tech roll ends -> frame-0 spotdodge escape -> streak bumps to 3!
    frames[0] = makeFrame(70, kFoxFt, tm::game::kStatusEscape);
    frames[0].entryId = 0;
    frames[0].actionable = 1;
    addEv(frames[0], tm::game::kStatusPassiveFb, tm::game::kStatusEscape);
    frames[1].frame = 70;
    reactionTechchaseStep(st, frames, 2, 0);
    CHECK_EQ(1u, st.out.tcEscapes);
    CHECK_EQ(3u, st.out.tcStreak);
    CHECK_EQ(0u, st.out.tcCaughtCount);

    // True re-grab (0x3D) during ActionableWait DOES count as caught and breaks streak.
    frames[0] = makeFrame(90, kFoxFt, tm::game::kStatusPassive);
    frames[0].entryId = 0;
    addEv(frames[0], tm::game::kStatusDamageFall, tm::game::kStatusPassive);
    frames[1].frame = 90;
    reactionTechchaseStep(st, frames, 2, 0);
    frames[0] = makeFrame(100, kFoxFt, 0x00);
    frames[0].entryId = 0;
    frames[0].actionable = 1;
    frames[1].frame = 100;
    reactionTechchaseStep(st, frames, 2, 0);
    CHECK_EQ(kTcPhaseActionableWait, st.out.tcPhase);
    frames[0] = makeFrame(102, kFoxFt, tm::game::kStatusCapturePulled);
    frames[0].entryId = 0;
    addEv(frames[0], 0x00, tm::game::kStatusCapturePulled);
    frames[1].frame = 102;
    reactionTechchaseStep(st, frames, 2, 0);
    CHECK_EQ(1u, st.out.tcCaughtCount);
    CHECK_EQ(0u, st.out.tcStreak);
    CHECK_EQ(kTcPhaseVulnerable, st.out.tcPhase);
}

TEST(stage4c, regressions_snake_recovery_armor_and_laser)
{
    StageGeometry fd = makeFdGeom();

    // 5. Snake Infinite Recovery: non-flinching Fox laser (+3%) and heavy-armor
    // absorbed hit (+8%) with cypherLockout == 1 must NOT count as refresh!
    SnakeRecoveryState snk;
    snakeRecoveryResetAll(snk);
    {
        ChallengeFrame in = makeFrame(10, kSnkFtSnake, kSnkStCypherHang);
        in.airborne = 1;
        in.cypherLockout = 1;
        in.cypherStacks = 1.0f;
        in.damage = 20.0f;
        in.x = 110.0f;
        in.y = -20.0f;
        addEv(in, kSnkStCypherStart, kSnkStCypherHang);
        snakeRecoveryStep(snk, fd, in);

        // Fox laser (non-flinching, kByElimination -> opponentDealtHit = 0, hitstun = 0).
        in = makeFrame(18, kSnkFtSnake, kSnkStCypherHang);
        in.airborne = 1;
        in.cypherLockout = 1;
        in.cypherStacks = 1.0f;
        in.damage = 23.0f;
        in.x = 110.0f;
        in.y = -15.0f;
        CHECK(!snakeRecoveryStep(snk, fd, in));
        CHECK_EQ(0u, snk.out.refreshCount);

        // <10% hit absorbed by Cypher Hang heavy armor (still locked, no hitstun).
        in = makeFrame(24, kSnkFtSnake, kSnkStCypherHang);
        in.airborne = 1;
        in.cypherLockout = 1;
        in.cypherStacks = 1.0f;
        in.damage = 31.0f;
        in.x = 110.0f;
        in.y = -10.0f;
        CHECK(!snakeRecoveryStep(snk, fd, in));
        CHECK_EQ(0u, snk.out.refreshCount);

        // Real C4 self-hit (+15%, Damage_Fly + hitstun > 0, LA-Bit[61] cleared) -> counts!
        in = makeFrame(35, kSnkFtSnake, tm::game::kStatusDamageFly);
        in.airborne = 1;
        in.hitstun = 18;
        in.cypherLockout = 0;
        in.cypherStacks = 1.0f;
        in.damage = 46.0f;
        in.x = 112.0f;
        in.y = -25.0f;
        addEv(in, kSnkStC4Detonate, tm::game::kStatusDamageFly);
        CHECK(snakeRecoveryStep(snk, fd, in));
        CHECK_EQ(1u, snk.out.refreshCount);
        CHECK_EQ(kSnakeSelfHitC4, snk.out.lastSelfHitKind);
    }
}
} // namespace s4c_unit

// ---- test_combo_break_rush.cpp ----
namespace cbr_unit {
namespace {

}

TEST(combo_break_rush, spawns_inside_fd_and_bf_stage_airspace)
{
    using namespace tm::extra;
    StageGeometry fd = makeFdGeom();
    StageGeometry bf = makeBfGeom();

    ComboBreakState st;
    rushInit(st, kRushTimed30, 0u, 0x12345678u);
    CHECK_EQ(static_cast<int>(kRushTimed30), static_cast<int>(st.mode));
    CHECK_EQ(static_cast<int>(kRushTimed30Frames), static_cast<int>(st.timerFrames));
    CHECK_EQ(1, static_cast<int>(st.multiplier));

    for (int i = 0; i < kRushActiveSlots; i++)
    {
        CHECK(rushSpawnOne(st, i, fd, 0.0f, 0.0f));
        const RushTarget& t = st.targets[i];
        CHECK_EQ(1, static_cast<int>(t.active));
        CHECK(t.x >= fd.floor.leftX + 9.0f && t.x <= fd.floor.rightX - 9.0f);
        CHECK(t.y >= fd.floor.centerY + 7.0f && t.y <= fd.floor.centerY + 60.0f);
        CHECK(t.radius >= 3.5f && t.radius <= 5.5f);
    }
    CHECK_EQ(static_cast<int>(kRushActiveSlots), static_cast<int>(rushCountLive(st)));

    // Battlefield spawns include both side-platform and top-platform (y=54.4) arcs.
    rushInit(st, kRushFree, 0u, 0x87654321u);
    int sawPlatformArc = 0;
    int sawTopPlatformArc = 0;
    float bfMaxY = rushSpawnMaxY(bf);
    CHECK_NEAR(54.4f + 14.5f, bfMaxY, 0.01f);
    CHECK_NEAR(46.0f, rushSpawnMaxY(fd), 0.01f);
    for (int trial = 0; trial < 48; trial++)
    {
        int slot = trial % kRushActiveSlots;
        CHECK(rushSpawnOne(st, slot, bf, -20.0f, 0.0f));
        const RushTarget& t = st.targets[slot];
        CHECK(t.x >= bf.floor.leftX && t.x <= bf.floor.rightX);
        CHECK(t.y >= bf.floor.centerY + 11.9f && t.y <= bfMaxY + 0.1f);
        if (t.y > 32.0f)
        {
            sawPlatformArc++;
        }
        if (t.y >= 54.4f + 7.4f && t.y <= 54.4f + 14.6f && t.x >= -18.8f && t.x <= 18.8f)
        {
            sawTopPlatformArc++;
        }
    }
    CHECK(sawPlatformArc > 0);
    CHECK(sawTopPlatformArc > 0);

    // Legal tri-plat top heights (Dream Land 51.4, Yoshi's 42.0, FoD 42.75) are eligible,
    // while unreachable sky ledges (y=95) and sunken under-stage ledges (y=-15) are excluded.
    StageGeometry tri = makeFdGeom();
    tri.platforms[0].leftX = -20.0f; tri.platforms[0].rightX = 20.0f; tri.platforms[0].y = 51.4f; tri.platforms[0].valid = true;
    tri.platforms[1].leftX = -20.0f; tri.platforms[1].rightX = 20.0f; tri.platforms[1].y = 42.0f; tri.platforms[1].valid = true;
    tri.platforms[2].leftX = -20.0f; tri.platforms[2].rightX = 20.0f; tri.platforms[2].y = 42.75f; tri.platforms[2].valid = true;
    tri.platforms[3].leftX = -20.0f; tri.platforms[3].rightX = 20.0f; tri.platforms[3].y = 95.0f; tri.platforms[3].valid = true;
    tri.platformCount = 4;
    float limY = rushSpawnPlatLimitY(tri);
    CHECK(rushPlatformEligible(tri, tri.platforms[0], limY));
    CHECK(rushPlatformEligible(tri, tri.platforms[1], limY));
    CHECK(rushPlatformEligible(tri, tri.platforms[2], limY));
    CHECK(!rushPlatformEligible(tri, tri.platforms[3], limY));
    StagePlatform sunken;
    sunken.leftX = -20.0f; sunken.rightX = 20.0f; sunken.y = -15.0f; sunken.valid = true;
    CHECK(!rushPlatformEligible(tri, sunken, limY));
    CHECK_NEAR(51.4f + 14.5f, rushSpawnMaxY(tri), 0.01f);
}

TEST(combo_break_rush, hitbox_capsule_intersection_detects_direct_and_swept_hits)
{
    using namespace tm::extra;
    RushTarget t;
    memset(&t, 0, sizeof(t));
    t.x = 20.0f;
    t.y = 14.0f;
    t.radius = 4.8f;
    t.active = 1;

    // Direct overlap.
    float p1[3] = {22.0f, 15.0f, 0.0f};
    float p2[3] = {22.0f, 15.0f, 0.0f};
    CHECK(rushHitboxHitsTarget(p1, p2, 3.5f, t));

    // Swept capsule segment crossing through target even though endpoints are outside.
    float s1[3] = {10.0f, 14.0f, 0.0f};
    float s2[3] = {30.0f, 14.0f, 0.0f};
    CHECK(rushHitboxHitsTarget(s1, s2, 2.0f, t));

    // Clear miss.
    float m1[3] = {-10.0f, 14.0f, 0.0f};
    float m2[3] = {-4.0f, 14.0f, 0.0f};
    CHECK(!rushHitboxHitsTarget(m1, m2, 3.0f, t));

    // Inactive / breaking target never re-triggers.
    t.active = 2;
    CHECK(!rushHitboxHitsTarget(p1, p2, 6.0f, t));
}

TEST(combo_break_rush, combo_multiplier_chain_timer_and_modes)
{
    using namespace tm::extra;
    StageGeometry fd = makeFdGeom();
    ComboBreakState st;
    rushInit(st, kRushTimed30, 500u, 0xCAFEBABEu);
    CHECK_EQ(500u, st.bestScore);

    // Every spawned target uses the uniform 4.8u bullseye size (no random gold bonus RNG).
    for (int i = 0; i < 60; i++)
    {
        CHECK(rushSpawnOne(st, 0, fd, 0.0f, 0.0f));
        CHECK_NEAR(4.8f, st.targets[0].radius, 1e-4f);
        CHECK(st.targets[0].tier <= 1u);
    }

    // 10 consecutive breaks inside chain window climb multiplier x1 -> x8 and stay capped at x8.
    for (int i = 0; i < 10; i++)
    {
        st.targets[0].active = 1;
        st.targets[0].tier = 0; // 100 base pts
        rushBreakTarget(st, 0);
        int expectedMult = (i + 1) < kRushMaxMult ? (i + 1) : kRushMaxMult;
        CHECK_EQ(expectedMult, static_cast<int>(st.multiplier));
        CHECK_EQ(static_cast<int>(kRushChainMaxFrames), static_cast<int>(st.chainFrames));
    }
    // Score = 100*(1+2+3+4+5+6+7+8+8+8) = 5200.
    CHECK_EQ(5200u, st.score);
    CHECK_EQ(5200u, st.bestScore);
    CHECK_EQ(10, static_cast<int>(st.breaks));
    CHECK_EQ(10, static_cast<int>(st.streak));

    // Stepping past chain decay window resets multiplier to x1 and streak to 0.
    for (int f = 0; f < kRushChainMaxFrames; f++)
    {
        rushStepFrame(st, fd, 0.0f, 0.0f);
    }
    CHECK_EQ(0, static_cast<int>(st.chainFrames));
    CHECK_EQ(1, static_cast<int>(st.multiplier));
    CHECK_EQ(0, static_cast<int>(st.streak));
    CHECK_EQ(10, static_cast<int>(st.bestStreak));

    // Timed 30s finishes cleanly at 0 frames left.
    st.timerFrames = 2;
    rushStepFrame(st, fd, 0.0f, 0.0f);
    CHECK_EQ(0, static_cast<int>(st.finished));
    rushStepFrame(st, fd, 0.0f, 0.0f);
    CHECK_EQ(1, static_cast<int>(st.finished));
    CHECK_EQ(3, static_cast<int>(st.hitEvent));

    // Free Practice never times out and best-slot matches kDrillBreakTargets (17).
    CHECK_EQ(static_cast<int>(tm::drills::kDrillBreakTargets), static_cast<int>(kRushBestSlot));
    CHECK(kRushBestSlot < tm::drills::kBestSlots);
    CHECK_EQ(static_cast<int>(kRushTimed30), static_cast<int>(rushNextMode(kRushFree)));
    CHECK_EQ(static_cast<int>(kRushTimed60), static_cast<int>(rushNextMode(kRushTimed30)));
    CHECK_EQ(static_cast<int>(kRushFree), static_cast<int>(rushNextMode(kRushTimed60)));
    rushInit(st, kRushFree, st.bestScore, 0x11112222u);
    CHECK_EQ(0, static_cast<int>(st.timerFrames));
    for (int f = 0; f < 300; f++)
    {
        rushStepFrame(st, fd, 0.0f, 0.0f);
    }
    CHECK_EQ(0, static_cast<int>(st.finished));
    CHECK_EQ(static_cast<int>(kRushActiveSlots), static_cast<int>(rushCountLive(st)));
}

TEST(combo_break_rush, moving_platform_clamp_and_same_frame_milestone_sfx)
{
    using namespace tm::extra;
    StageGeometry sv = makeFdGeom();
    sv.floor.leftX = -70.0f;
    sv.floor.rightX = 70.0f;
    // Moving platform drifted off the right edge of safe floor bounds (pr < pl).
    sv.platforms[0].leftX = 85.0f;
    sv.platforms[0].rightX = 115.0f;
    sv.platforms[0].y = 22.0f;
    sv.platforms[0].valid = true;
    sv.platformCount = 1;

    ComboBreakState st;
    rushInit(st, kRushFree, 0u, 0x55AA1234u);
    for (int i = 0; i < 20; i++)
    {
        CHECK(rushSpawnOne(st, i % kRushActiveSlots, sv, 0.0f, 0.0f));
        const RushTarget& t = st.targets[i % kRushActiveSlots];
        CHECK(t.x >= sv.floor.leftX + 10.0f - 0.01f && t.x <= sv.floor.rightX - 10.0f + 0.01f);
    }

    // Breaking a x4 milestone target and a x5 normal target on the same frame keeps milestone chime (2).
    st.multiplier = 3;
    st.chainFrames = 100;
    st.hitEvent = 0;
    st.targets[0].active = 1;
    st.targets[1].active = 1;
    rushBreakTarget(st, 0); // x4 -> hitEvent = 2
    CHECK_EQ(4, static_cast<int>(st.multiplier));
    CHECK_EQ(2, static_cast<int>(st.hitEvent));
    rushBreakTarget(st, 1); // x5 -> normal break (1) must not downgrade milestone chime (2)
    CHECK_EQ(5, static_cast<int>(st.multiplier));
    CHECK_EQ(2, static_cast<int>(st.hitEvent));
    // Infinite / Free Practice must never overwrite Timed PB (Game Speed & FA are unlocked here).
    CHECK_EQ(0u, st.bestScore);

    // Native target camera goal averages the 2 live targets (and returns false when none are live).
    float gx = 0.0f, gy = 0.0f;
    CHECK(!rushCameraGoal(st, gx, gy));
    st.targets[0].active = 1;
    st.targets[0].x = -20.0f;
    st.targets[0].y = 14.0f;
    st.targets[1].active = 1;
    st.targets[1].x = 40.0f;
    st.targets[1].y = 30.0f;
    CHECK(rushCameraGoal(st, gx, gy));
    CHECK(fabsf(gx - 10.0f) < 0.01f && fabsf(gy - 22.0f) < 0.01f);
}

TEST(combo_break_rush, break_the_targets_arc_header_and_streaming_lz77_cmpr_tex0)
{
    using namespace tm::extra;

    // 1. Outer ARC Entry 1 parser validates header and locates stream offset 0xA0.
    u8 arcHdr[256];
    memset(arcHdr, 0, sizeof(arcHdr));
    arcHdr[0] = 'A';
    arcHdr[1] = 'R';
    arcHdr[2] = 'C';
    arcHdr[3] = 0;
    arcHdr[7] = 3;      // 3 entries
    arcHdr[0x47] = 24;  // entry 0 size = 24 -> padded 32 -> entry 1 header at 0x80, stream at 0xA0
    arcHdr[0x85] = 0x01;
    arcHdr[0x86] = 0x00; // entry 1 compSize = 0x010000
    u32 streamOff = 0u, compSize = 0u;
    CHECK(rushParseOuterArcEntry1(arcHdr, sizeof(arcHdr), streamOff, compSize));
    CHECK_EQ(0xA0u, streamOff);
    CHECK_EQ(0x10000u, compSize);

    // Rejects corrupt magic / single-entry ARC / u32 wrap size0 headers.
    arcHdr[0] = 'X';
    CHECK(!rushParseOuterArcEntry1(arcHdr, sizeof(arcHdr), streamOff, compSize));
    arcHdr[0] = 'A';
    arcHdr[7] = 1;
    CHECK(!rushParseOuterArcEntry1(arcHdr, sizeof(arcHdr), streamOff, compSize));
    arcHdr[7] = 3;
    const u32 wrapSizes[3] = {0xFFFFFFE0u, 0xFFFFFFA0u, 0xFFFFFFC0u};
    for (int wi = 0; wi < 3; wi++)
    {
        u32 ws = wrapSizes[wi];
        arcHdr[0x44] = static_cast<u8>((ws >> 24) & 0xFFu);
        arcHdr[0x45] = static_cast<u8>((ws >> 16) & 0xFFu);
        arcHdr[0x46] = static_cast<u8>((ws >> 8) & 0xFFu);
        arcHdr[0x47] = static_cast<u8>(ws & 0xFFu);
        CHECK(!rushParseOuterArcEntry1(arcHdr, sizeof(arcHdr), streamOff, compSize));
    }

    // 2. Streaming LZ77 + TEX0 extractor skips a decoy TEX0 (wrong format) and
    //    extracts the 128x128 GX_TF_CMPR mip 1 (8,192 B) from a mipped 256x256
    //    CMPR TEX0 across chunk boundaries and LZ77 back-references!
    static u8 rawStream[48000];
    memset(rawStream, 0x33, sizeof(rawStream));
    // Decoy TEX0 at offset 32 with fmt = 4 (RGB565) - must be skipped.
    rawStream[32] = 'T'; rawStream[33] = 'E'; rawStream[34] = 'X'; rawStream[35] = '0';
    rawStream[32 + 35] = 4;
    // Valid mipped 256x256 CMPR TEX0 at offset 256 (ofsData = 64, blkSz = 0xAA40 = 43584).
    u32 tOff = 256u;
    memset(rawStream + tOff, 0, 64u);
    rawStream[tOff + 0] = 'T'; rawStream[tOff + 1] = 'E'; rawStream[tOff + 2] = 'X'; rawStream[tOff + 3] = '0';
    rawStream[tOff + 6] = 0xAA; rawStream[tOff + 7] = 0x40;   // blkSz = 43584
    rawStream[tOff + 19] = 64;                                 // ofsData = 64
    rawStream[tOff + 28] = 1; rawStream[tOff + 29] = 0;        // width = 256
    rawStream[tOff + 30] = 1; rawStream[tOff + 31] = 0;        // height = 256
    rawStream[tOff + 35] = kRushTexFmtCmpr;                    // fmt = 14 (GX_TF_CMPR)
    // Pattern for mip 0 (skipped) and mip 1 (8,192 B) exercising LZ77 back-ref.
    u32 mip1Off = tOff + 64u + kRushTexMip0Bytes;
    memset(rawStream + tOff + 64u, 0x55, kRushTexMip0Bytes);
    for (u32 i = 0; i < kRushTexMip1Bytes; i++)
    {
        rawStream[mip1Off + i] = static_cast<u8>((i < 128u) ? (i ^ 0x5Au) : ((i & 7u) + 0xA0u));
    }

    // Encode rawStream[0..mip1Off+8192) as valid Wii LZ77 (0x10).
    static u8 lzBuf[56000];
    u32 totalRaw = mip1Off + kRushTexMip1Bytes;
    lzBuf[0] = 0x10;
    lzBuf[1] = static_cast<u8>(totalRaw & 0xFFu);
    lzBuf[2] = static_cast<u8>((totalRaw >> 8) & 0xFFu);
    lzBuf[3] = static_cast<u8>((totalRaw >> 16) & 0xFFu);
    u32 lp = 4u;
    u32 rp = 0u;
    while (rp < totalRaw)
    {
        u32 flagPos = lp++;
        u8 flags = 0u;
        for (int bit = 0; bit < 8 && rp < totalRaw; bit++)
        {
            if (((rp >= tOff + 64u + 16u && rp + 18u <= mip1Off)
                 || (rp >= mip1Off + 136u && rp + 18u <= totalRaw)))
            {
                flags |= static_cast<u8>(0x80u >> bit);
                u32 count = 18u;
                u32 disp = 8u;
                lzBuf[lp++] = static_cast<u8>(((count - 3u) << 4) | ((disp - 1u) >> 8));
                lzBuf[lp++] = static_cast<u8>((disp - 1u) & 0xFFu);
                rp += count;
            }
            else
            {
                lzBuf[lp++] = rawStream[rp++];
            }
        }
        lzBuf[flagPos] = flags;
    }

    static u8 ring[kRushLzRingSize];
    static u8 outTex[kRushTexMip1Bytes];
    memset(outTex, 0, sizeof(outTex));
    RushTexStream ts;
    rushTexStreamInit(ts, ring, outTex);
    // Feed in odd 73-byte chunks to stress split 2-byte LZ77 tokens across calls.
    for (u32 off = 0u; off < lp && !ts.done; off += 73u)
    {
        u32 n = (lp - off) < 73u ? (lp - off) : 73u;
        rushTexStreamFeed(ts, lzBuf + off, n);
    }
    CHECK_EQ(1, static_cast<int>(ts.done));
    CHECK_EQ(0, static_cast<int>(ts.failed));
    CHECK_EQ(static_cast<u32>(kRushTexMip1Bytes), ts.texCopied);
    CHECK(memcmp(outTex, rawStream + mip1Off, kRushTexMip1Bytes) == 0);

    // Non-LZ77 stream fails cleanly.
    u8 badLz[8] = {0x11, 0x00, 0x80, 0x00, 0, 0, 0, 0};
    rushTexStreamInit(ts, ring, outTex);
    rushTexStreamFeed(ts, badLz, sizeof(badLz));
    CHECK_EQ(1, static_cast<int>(ts.failed));
    CHECK_EQ(0, static_cast<int>(ts.done));
}

TEST(combo_break_rush, default_mode_knockback_filter_2d_plane_and_live_pb_honesty)
{
    using namespace tm::extra;
    // Default mode is Timed 60s; 60s and 30s map to distinct per-char PB slots.
    CHECK_EQ(static_cast<int>(kRushTimed60), static_cast<int>(kRushDefaultMode));
    CHECK_EQ(static_cast<int>(tm::drills::kBestSlotBreakTargets), rushBestSlotForMode(kRushTimed60));
    CHECK_EQ(static_cast<int>(tm::drills::kBestSlotBreakTargets30), rushBestSlotForMode(kRushTimed30));
    CHECK_EQ(-1, rushBestSlotForMode(kRushFree));
    CHECK_EQ(-1, rushBestSlotForMode(kRushOff));

    // Lossless /100 packing handles scores far above u16 (65,535) up to 6,553,500.
    CHECK_EQ(0u, static_cast<u32>(tm::drills::packBreakTargetsBest(0u)));
    CHECK_EQ(252u, static_cast<u32>(tm::drills::packBreakTargetsBest(25200u)));
    CHECK_EQ(25200u, tm::drills::unpackBestDisplayValue(kRushBestSlot, 252u));
    CHECK_EQ(1284u, static_cast<u32>(tm::drills::packBreakTargetsBest(128400u)));
    CHECK_EQ(128400u, tm::drills::unpackBestDisplayValue(kRushBestSlot30, 1284u));
    CHECK_EQ(65535u, static_cast<u32>(tm::drills::packBreakTargetsBest(9999900u)));
    CHECK_EQ(6553500u, tm::drills::unpackBestDisplayValue(kRushBestSlot, 65535u));
    // Non-BTT slots unpack 1:1.
    CHECK_EQ(42u, tm::drills::unpackBestDisplayValue(tm::drills::kDrillLedgedash, 42u));

    // Knockback filter accepts Lucas PK Freeze, Falco laser, Snake grenade, Fox shine;
    // rejects 0-KB flinchless Fox laser, Attribute_Flinchless, windboxes, and catch boxes.
    CHECK(rushAttackPartHasKnockback(12, 80, 0, 60, 0x04u, 0u));       // Lucas PK Freeze (Ice)
    CHECK(rushAttackPartHasKnockback(3, 0, 20, 0, 0x00u, 0u));         // Falco laser (FKB)
    CHECK(rushAttackPartHasKnockback(5, 0, 0, 80, 0x03u, 0u));         // Fox Shine (BKB)
    CHECK(!rushAttackPartHasKnockback(3, 0, 0, 0, 0x00u, 0u));         // Fox laser (0 KB)
    CHECK(!rushAttackPartHasKnockback(3, 50, 0, 30, 0x18u, 0u));       // Attribute_Flinchless
    CHECK(!rushAttackPartHasKnockback(3, 50, 0, 30, 0x00u, 0x20u));    // m_noTransaction
    CHECK(!rushAttackPartHasKnockback(0, 80, 0, 60, 0x00u, 0u));       // 0-damage windbox
    CHECK(!rushAttackPartHasKnockback(10, 80, 0, 60, 0x00u, 0x200u));  // m_isCatch

    // Pure 2D XY collision ignores Z-axis offset completely.
    RushTarget tgt;
    memset(&tgt, 0, sizeof(tgt));
    tgt.x = 20.0f;
    tgt.y = 15.0f;
    tgt.radius = 4.8f;
    tgt.active = 1;
    const float p1[3] = {22.0f, 16.0f, 35.0f};
    const float p2[3] = {18.0f, 14.0f, -25.0f};
    CHECK(rushHitboxHitsTarget(p1, p2, 3.0f, tgt));

    // Timed 60s updates bestScore & newBest LIVE as soon as score surpasses prior PB.
    ComboBreakState st;
    rushInit(st, kRushTimed60, 200u, 0x12345678u);
    CHECK_EQ(200u, st.bestScore);
    CHECK_EQ(200u, st.startBestScore);
    CHECK_EQ(0u, static_cast<u32>(st.newBest));
    st.targets[0] = tgt;
    rushBreakTarget(st, 0); // +100 -> 100 <= 200
    CHECK_EQ(100u, st.score);
    CHECK_EQ(200u, st.bestScore);
    CHECK_EQ(0u, static_cast<u32>(st.newBest));
    st.targets[0] = tgt;
    rushBreakTarget(st, 0); // +200 -> 300 > 200 => live PB update!
    CHECK_EQ(300u, st.score);
    CHECK_EQ(300u, st.bestScore);
    CHECK_EQ(1u, static_cast<u32>(st.newBest));

    // Infinite (kRushFree) never displays or updates a frozen Timed PB.
    rushInit(st, kRushFree, 9900u, 0x12345678u);
    CHECK_EQ(0u, st.bestScore);
    st.targets[0] = tgt;
    rushBreakTarget(st, 0);
    CHECK_EQ(100u, st.score);
    CHECK_EQ(0u, st.bestScore);
    CHECK_EQ(0u, static_cast<u32>(st.newBest));
}
} // namespace cbr_unit
