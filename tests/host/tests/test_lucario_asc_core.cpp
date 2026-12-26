// Host unit tests for Lucario's Aura Sphere Cancel (ASC) pure core engine
// (src/extra/char_drill_lucario_asc_core.h).
#include <string.h>

#include "extra/char_drill_lucario_asc_core.h"
#include "host/test.h"

using namespace tm;
using namespace tm::extra;

namespace {
    static AscFrameInput makeAscIn(s32 frame, s16 status, s16 motion)
    {
        AscFrameInput in;
        memset(&in, 0, sizeof(in));
        in.frame = frame;
        in.ftKind = kAscFtLucario;
        in.status = status;
        in.motionKind = motion;
        in.targetSlot = -1;
        return in;
    }

    static void addAscEv(AscFrameInput& in, s16 status, s16 prev, s16 motion, u8 air = 0)
    {
        if (in.eventCount < kAscMaxEvents)
        {
            AscEvent& e = in.events[in.eventCount++];
            e.status = status;
            e.prev = prev;
            e.motionKind = motion;
            e.airborne = air;
        }
    }

    static void addDef(AscFrameInput& in, s8 slot, u8 act, s16 hitlag, s16 hitstun, s16 shStun)
    {
        if (in.defenderCount < kAscMaxDefenders)
        {
            AscDefenderView& d = in.defenders[in.defenderCount++];
            d.slot = slot;
            d.actionable = act;
            d.outOfPlay = 0u;
            d.status = act ? game::kStatusWait : game::kStatusGuardDamage;
            d.hitlag = hitlag;
            d.hitstun = hitstun;
            d.shieldStun = shStun;
        }
    }
}

TEST(lucario_asc, all_20_eligible_subactions_and_non_eligible_rejections)
{
    static const s32 kEligible[20] = {
        0x048, 0x049, 0x04A, 0x04B, 0x04E, 0x04F, 0x050, 0x053, 0x054, 0x055,
        0x057, 0x058, 0x05A, 0x05D, 0x060, 0x062, 0x063, 0x064, 0x065, 0x066
    };
    static const s32 kExcluded[] = {
        0x000, 0x047, 0x04C, 0x04D, 0x051, 0x052, 0x056, 0x059, 0x05B, 0x05C,
        0x05E, 0x05F, 0x061, 0x067, 0x1CE
    };
    for (int i = 0; i < 20; i++)
    {
        CHECK(ascIsEligibleSubaction(kEligible[i]));
    }
    for (unsigned i = 0; i < sizeof(kExcluded) / sizeof(kExcluded[0]); i++)
    {
        CHECK(!ascIsEligibleSubaction(kExcluded[i]));
    }
    int pop = 0;
    for (s32 m = 0; m < 0x200; m++)
    {
        if (ascIsEligibleSubaction(m))
        {
            pop++;
        }
    }
    CHECK_EQ(20, pop);
}

TEST(lucario_asc, perfect_1f_same_frame_0x117_to_0x11e_and_live_frame_advantage)
{
    AscState st;
    ascReset(st);
    s32 f = 100;

    // Frame 100: Dair (0x066) hits shield on slot 1; uncancelled actionable would be frame 141.
    AscFrameInput in = makeAscIn(f, game::kStatusAttackAir, 0x066);
    in.shieldDealt = 1u;
    in.targetSlot = 1;
    in.raBit33 = 1u;
    in.hitlag = 6;
    in.uncancelledActFrame = 141;
    addDef(in, 1, 0u, 6, 0, 24);
    CHECK(!ascStep(st, in));
    CHECK_EQ(kAscHitWindow, st.phase);

    // 6 frames of hitlag (101..106).
    for (int k = 0; k < 6; k++)
    {
        f++;
        in = makeAscIn(f, game::kStatusAttackAir, 0x066);
        in.hitlag = static_cast<s16>(6 - k);
        in.raBit33 = 1u;
        addDef(in, 1, 0u, static_cast<s16>(6 - k), 0, 24);
        CHECK(!ascStep(st, in));
    }
    // Frame 107: B-cancel into 0x112 on first post-hitlag frame (bCancelDelay == 1).
    f++;
    in = makeAscIn(f, kAscStSpecialNStart, 0x1CE);
    in.buttons = kAscBtnSpecial;
    addAscEv(in, kAscStSpecialNStart, game::kStatusAttackAir, 0x1CE, 1u);
    addDef(in, 1, 0u, 0, 0, 23);
    CHECK(!ascStep(st, in));
    CHECK_EQ(kAscSpecialNStart, st.phase);

    // 13 frames in 0x112 (108..120), total 14f startup when 0x117 opens on frame 121.
    for (int k = 0; k < 13; k++)
    {
        f++;
        in = makeAscIn(f, kAscStSpecialNStart, 0x1CE);
        addDef(in, 1, 0u, 0, 0, static_cast<s16>(22 - k));
        CHECK(!ascStep(st, in));
    }

    // Frame 121: SAME-FRAME 0x112 -> 0x117 -> 0x11E (status is already 0x11E at frame end!).
    f++;
    in = makeAscIn(f, kAscStSpecialNCancel, 0x1D4);
    in.buttons = kAscBtnGuard;
    addAscEv(in, kAscStSpecialNHold, kAscStSpecialNStart, 0x1D0, 1u);
    addAscEv(in, kAscStSpecialNCancel, kAscStSpecialNHold, 0x1D4, 1u);
    addDef(in, 1, 0u, 0, 0, 9);
    CHECK(ascStep(st, in));
    CHECK_EQ(1u, st.completedThisFrame);
    CHECK_EQ(kAscGradePerfect, st.last.grade);
    CHECK_EQ(1, st.last.holdFrames);
    CHECK_EQ(0, st.last.timingDelta);
    CHECK_EQ(14, st.last.startFrames);
    CHECK_EQ(1, st.stats.streak);

    char gbuf[32];
    ascFormatGrade(st.last, gbuf, sizeof(gbuf));
    CHECK_STR("Perfect 1f", gbuf);

    // 6 frames of 0x11E (122..127), then actionable + Dash on frame 128 (totalAscFrames == 21).
    for (int k = 0; k < 6; k++)
    {
        f++;
        in = makeAscIn(f, kAscStSpecialNCancel, 0x1D4);
        addDef(in, 1, 0u, 0, 0, static_cast<s16>(8 - k));
        CHECK(!ascStep(st, in));
    }
    f++; // frame 128: Lucario acts frame-perfect on IASA frame 8!
    in = makeAscIn(f, game::kStatusDash, 0x004);
    in.actionable = 1u;
    addDef(in, 1, 0u, 0, 0, 2);
    CHECK(!ascStep(st, in));
    CHECK_EQ(21, st.last.totalAscFrames);
    CHECK_EQ(1, st.last.iasaActDelay);
    CHECK_EQ(13, st.last.framesSaved); // 141 - 128 == 13
    CHECK((st.last.flags & kAscFlagHasSaved) != 0u);

    // Frames 129, 130: defender still in shieldstun; frame 131: defender actionable (+3 FA!).
    for (int k = 0; k < 2; k++)
    {
        f++;
        in = makeAscIn(f, game::kStatusDash, 0x004);
        in.actionable = 1u;
        addDef(in, 1, 0u, 0, 0, static_cast<s16>(1 - k));
        CHECK(!ascStep(st, in));
    }
    f++; // frame 131
    in = makeAscIn(f, game::kStatusDash, 0x004);
    in.actionable = 1u;
    addDef(in, 1, 1u, 0, 0, 0);
    CHECK(ascStep(st, in));
    CHECK_EQ(1u, st.advantageResolvedThisFrame);
    CHECK_EQ(3, st.last.frameAdvantage);
    CHECK((st.last.flags & (kAscFlagOnShield | kAscFlagAirborne | kAscFlagHasAdvantage | kAscFlagHasSaved))
          == (kAscFlagOnShield | kAscFlagAirborne | kAscFlagHasAdvantage | kAscFlagHasSaved));
}

TEST(lucario_asc, late_cancel_and_grounded_roll_cancel)
{
    AscState st;
    ascReset(st);
    s32 f = 10;

    // Late (+3f): 4 frames in 0x117 before 0x11E.
    AscFrameInput in = makeAscIn(f++, game::kStatusAttack, 0x048);
    in.hitDealt = 1u;
    ascStep(st, in);
    in = makeAscIn(f++, kAscStSpecialNStart, 0x1CE);
    ascStep(st, in);
    in = makeAscIn(f++, kAscStSpecialNHold, 0x1D0); // hold frame 1
    ascStep(st, in);
    in = makeAscIn(f++, kAscStSpecialNHold, 0x1D0); // hold frame 2
    ascStep(st, in);
    in = makeAscIn(f++, kAscStSpecialNHold, 0x1D0); // hold frame 3
    ascStep(st, in);
    in = makeAscIn(f++, kAscStSpecialNCancel, 0x1D4); // hold frame 4 -> Late (+3f)
    in.buttons = kAscBtnGuard;
    CHECK(ascStep(st, in));
    CHECK_EQ(kAscGradeLate, st.last.grade);
    CHECK_EQ(4, st.last.holdFrames);
    CHECK_EQ(3, st.last.timingDelta);
    char gbuf[32];
    ascFormatGrade(st.last, gbuf, sizeof(gbuf));
    CHECK_STR("Late (+3f)", gbuf);

    // Grounded Roll Cancel (0x117 -> EscapeF on frame 1 -> Perfect 1f + kAscFlagRollCancel).
    ascResetTransient(st);
    in = makeAscIn(f++, game::kStatusAttackS3, 0x050);
    in.hitDealt = 1u;
    ascStep(st, in);
    in = makeAscIn(f++, kAscStSpecialNStart, 0x1CE);
    ascStep(st, in);
    in = makeAscIn(f++, game::kStatusEscapeF, 0x01F);
    in.buttons = kAscBtnGuard;
    addAscEv(in, kAscStSpecialNHold, kAscStSpecialNStart, 0x1D0, 0u);
    addAscEv(in, game::kStatusEscapeF, kAscStSpecialNHold, 0x01F, 0u);
    CHECK(ascStep(st, in));
    CHECK_EQ(kAscGradePerfect, st.last.grade);
    CHECK((st.last.flags & kAscFlagRollCancel) != 0u);
}

TEST(lucario_asc, buffered_shield_during_0x112_grades_perfect_and_early_release_overcharge_grades_early)
{
    AscState st;
    ascReset(st);
    s32 f = 50;
    char gbuf[32];

    // 1. Optimal P+ 3.2.1b execution: press and hold L/R during 0x112 so 0x117 cancels on Frame 1.
    AscFrameInput in = makeAscIn(f++, game::kStatusAttackLw3, 0x055);
    in.hitDealt = 1u;
    ascStep(st, in);
    in = makeAscIn(f++, kAscStSpecialNStart, 0x1CE);
    ascStep(st, in);
    for (int k = 0; k < 3; k++)
    {
        in = makeAscIn(f++, kAscStSpecialNStart, 0x1CE);
        in.buttons = kAscBtnGuard;
        ascStep(st, in);
    }
    in = makeAscIn(f++, kAscStSpecialNCancel, 0x1D4);
    in.buttons = kAscBtnGuard;
    addAscEv(in, kAscStSpecialNHold, kAscStSpecialNStart, 0x1D0, 0u);
    addAscEv(in, kAscStSpecialNCancel, kAscStSpecialNHold, 0x1D4, 0u);
    CHECK(ascStep(st, in));
    CHECK_EQ(kAscGradePerfect, st.last.grade);
    CHECK_EQ(1, st.last.holdFrames);
    CHECK_EQ(0, st.last.timingDelta);
    CHECK((st.last.flags & kAscFlagEarlyShield) == 0u);
    CHECK_EQ(1, st.stats.streak);
    ascFormatGrade(st.last, gbuf, sizeof(gbuf));
    CHECK_STR("Perfect 1f", gbuf);

    // 2. Buffered shield during 0x112 into grounded Roll Cancel (0x117 -> EscapeF f1) -> Perfect 1f + Roll.
    ascResetTransient(st);
    in = makeAscIn(f++, game::kStatusAttackS3, 0x050);
    in.hitDealt = 1u;
    ascStep(st, in);
    in = makeAscIn(f++, kAscStSpecialNStart, 0x1CE);
    in.buttons = kAscBtnGuard;
    ascStep(st, in);
    in = makeAscIn(f++, game::kStatusEscapeF, 0x01F);
    in.buttons = kAscBtnGuard;
    addAscEv(in, kAscStSpecialNHold, kAscStSpecialNStart, 0x1D0, 0u);
    addAscEv(in, game::kStatusEscapeF, kAscStSpecialNHold, 0x01F, 0u);
    CHECK(ascStep(st, in));
    CHECK_EQ(kAscGradePerfect, st.last.grade);
    CHECK((st.last.flags & kAscFlagRollCancel) != 0u);
    CHECK((st.last.flags & kAscFlagEarlyShield) == 0u);

    // 3. Pressing and releasing shield too early during 0x112 (so 0x117 overcharges >= 15f) -> Early (-3f).
    ascResetTransient(st);
    in = makeAscIn(f++, game::kStatusAttackLw3, 0x055);
    in.hitDealt = 1u;
    ascStep(st, in);
    in = makeAscIn(f++, kAscStSpecialNStart, 0x1CE);
    ascStep(st, in);
    in = makeAscIn(f++, kAscStSpecialNStart, 0x1CE); // shield pressed 3f before 0x117 opens
    in.buttons = kAscBtnGuard;
    ascStep(st, in);
    in = makeAscIn(f++, kAscStSpecialNStart, 0x1CE); // released before 0x117
    ascStep(st, in);
    in = makeAscIn(f++, kAscStSpecialNStart, 0x1CE);
    ascStep(st, in);
    bool emitted = false;
    for (int k = 0; k < 15; k++)
    {
        in = makeAscIn(f++, kAscStSpecialNHold, 0x1D0);
        if (ascStep(st, in))
        {
            emitted = true;
            break;
        }
    }
    CHECK(emitted);
    CHECK_EQ(kAscGradeEarly, st.last.grade);
    CHECK_EQ(-3, st.last.timingDelta);
    CHECK((st.last.flags & (kAscFlagEarlyShield | kAscFlagOvercharged))
          == (kAscFlagEarlyShield | kAscFlagOvercharged));
    ascFormatGrade(st.last, gbuf, sizeof(gbuf));
    CHECK_STR("Early (-3f)", gbuf);
}

TEST(lucario_asc, ra_bit_35_held_b_trap_blocks_cancel_and_recovers)
{
    AscState st;
    ascReset(st);
    s32 f = 200;

    // Attack hits with RA-Bit[35] held-B trap active, then ends without entering 0x112.
    AscFrameInput in = makeAscIn(f++, game::kStatusAttack, 0x048);
    in.hitDealt = 1u;
    in.raBit35 = 1u;
    in.buttons = kAscBtnSpecial;
    CHECK(!ascStep(st, in));
    in = makeAscIn(f++, game::kStatusWait, 0x000);
    CHECK(ascStep(st, in));
    CHECK_EQ(kAscGradeEarly, st.last.grade);
    CHECK((st.last.flags & kAscFlagHeldBTrap) != 0u);
    char gbuf[32];
    ascFormatGrade(st.last, gbuf, sizeof(gbuf));
    CHECK_STR("Held B", gbuf);

    // Recovery: releasing and re-pressing B before window expires still grades Perfect 1f!
    in = makeAscIn(f++, game::kStatusAttack, 0x048);
    in.hitDealt = 1u;
    in.raBit35 = 1u;
    ascStep(st, in);
    in = makeAscIn(f++, kAscStSpecialNStart, 0x1CE);
    in.buttons = kAscBtnSpecial;
    ascStep(st, in);
    in = makeAscIn(f++, kAscStSpecialNCancel, 0x1D4);
    in.buttons = kAscBtnGuard;
    addAscEv(in, kAscStSpecialNHold, kAscStSpecialNStart, 0x1D0, 0u);
    addAscEv(in, kAscStSpecialNCancel, kAscStSpecialNHold, 0x1D4, 0u);
    CHECK(ascStep(st, in));
    CHECK_EQ(kAscGradePerfect, st.last.grade);
}

TEST(lucario_asc, full_sphere_double_b_shoot_and_overcharge_dropped)
{
    AscState st;
    ascReset(st);
    s32 f = 10;
    char gbuf[32];

    // 1. Full sphere (LA-Basic[65] == 4) enters 0x112 -> 0x119 -> Dropped (Full).
    AscFrameInput in = makeAscIn(f++, game::kStatusAttackS4, 0x058);
    in.hitDealt = 1u;
    in.laSphereLevel = 4;
    ascStep(st, in);
    in = makeAscIn(f++, kAscStSpecialNStart, 0x1CE);
    in.buttons = kAscBtnSpecial;
    ascStep(st, in);
    in = makeAscIn(f++, kAscStSpecialNShoot, 0x1D3);
    CHECK(ascStep(st, in));
    CHECK_EQ(kAscGradeDropped, st.last.grade);
    CHECK((st.last.flags & kAscFlagFullSphere) != 0u);
    ascFormatGrade(st.last, gbuf, sizeof(gbuf));
    CHECK_STR("Full Sphere", gbuf);

    // 2. Non-full sphere with fresh B press during 0x112 -> 0x119 -> Dropped (Shoot).
    in = makeAscIn(f++, game::kStatusAttackS4, 0x058);
    in.hitDealt = 1u;
    ascStep(st, in);
    in = makeAscIn(f++, kAscStSpecialNStart, 0x1CE);
    in.buttons = kAscBtnSpecial;
    ascStep(st, in);
    in = makeAscIn(f++, kAscStSpecialNStart, 0x1CE); // release B
    ascStep(st, in);
    in = makeAscIn(f++, kAscStSpecialNStart, 0x1CE); // fresh B press
    in.buttons = kAscBtnSpecial;
    ascStep(st, in);
    in = makeAscIn(f++, kAscStSpecialNShoot, 0x1D3);
    CHECK(ascStep(st, in));
    CHECK_EQ(kAscGradeDropped, st.last.grade);
    CHECK((st.last.flags & kAscFlagDoubleBShoot) != 0u);
    ascFormatGrade(st.last, gbuf, sizeof(gbuf));
    CHECK_STR("Shot Sphere", gbuf);

    // 3. Overcharge >= 15f in 0x117 -> Dropped + kAscFlagOvercharged.
    in = makeAscIn(f++, game::kStatusAttackAir, 0x062);
    in.hitDealt = 1u;
    ascStep(st, in);
    in = makeAscIn(f++, kAscStSpecialNStart, 0x1CE);
    ascStep(st, in);
    bool emitted = false;
    for (int k = 0; k < 15; k++)
    {
        in = makeAscIn(f++, kAscStSpecialNHold, 0x1D0);
        if (ascStep(st, in))
        {
            emitted = true;
            break;
        }
    }
    CHECK(emitted);
    CHECK_EQ(kAscGradeDropped, st.last.grade);
    CHECK((st.last.flags & kAscFlagOvercharged) != 0u);
}

TEST(lucario_asc, hitlag_exclusion_preserves_20f_window_and_b_cancel_delay)
{
    AscState st;
    ascReset(st);
    s32 f = 300;

    AscFrameInput in = makeAscIn(f++, game::kStatusAttackS4, 0x058);
    in.hitDealt = 1u;
    in.hitlag = 12;
    ascStep(st, in);

    // 12 frames of hitlag: postHitlagWindowFrames MUST stay 0.
    for (int k = 0; k < 12; k++)
    {
        in = makeAscIn(f++, game::kStatusAttackS4, 0x058);
        in.hitlag = static_cast<s16>(12 - k);
        CHECK(!ascStep(st, in));
    }
    CHECK_EQ(12, st.hitlagFrames);
    CHECK_EQ(0, st.postHitlagWindowFrames);

    // 17 post-hitlag frames still in attack, then B-cancel on post-hitlag frame 18 (raw frame 30 > 20!).
    for (int k = 0; k < 17; k++)
    {
        in = makeAscIn(f++, game::kStatusAttackS4, 0x058);
        CHECK(!ascStep(st, in));
    }
    in = makeAscIn(f++, kAscStSpecialNStart, 0x1CE);
    in.buttons = kAscBtnSpecial;
    CHECK(!ascStep(st, in));
    CHECK_EQ(kAscSpecialNStart, st.phase);

    in = makeAscIn(f++, kAscStSpecialNCancel, 0x1D4);
    in.buttons = kAscBtnGuard;
    addAscEv(in, kAscStSpecialNHold, kAscStSpecialNStart, 0x1D0, 0u);
    addAscEv(in, kAscStSpecialNCancel, kAscStSpecialNHold, 0x1D4, 0u);
    CHECK(ascStep(st, in));
    CHECK_EQ(kAscGradePerfect, st.last.grade);
    CHECK_EQ(18, st.last.bCancelDelay);
}

TEST(lucario_asc, normal_play_silence_non_lucario_and_savestate_reset)
{
    AscState st;
    ascReset(st);
    s32 f = 1;

    // Non-Lucario fighter is completely ignored.
    AscFrameInput in = makeAscIn(f++, game::kStatusAttack, 0x048);
    in.ftKind = 0x06; // Fox
    in.hitDealt = 1u;
    CHECK(!ascStep(st, in));
    CHECK_EQ(kAscIdle, st.phase);
    CHECK_EQ(0u, st.stats.attempts);

    // Standalone neutral-B (no eligible attack hit) stays silent.
    in = makeAscIn(f++, kAscStSpecialNStart, 0x1CE);
    CHECK(!ascStep(st, in));
    in = makeAscIn(f++, kAscStSpecialNHold, 0x1D0);
    CHECK(!ascStep(st, in));
    in = makeAscIn(f++, kAscStSpecialNCancel, 0x1D4);
    CHECK(!ascStep(st, in));
    CHECK_EQ(0u, st.stats.attempts);

    // Complete 1 perfect ASC, then start a second in-flight attempt and call ascResetTransient().
    in = makeAscIn(f++, game::kStatusAttack, 0x048);
    in.hitDealt = 1u;
    ascStep(st, in);
    in = makeAscIn(f++, kAscStSpecialNStart, 0x1CE);
    ascStep(st, in);
    in = makeAscIn(f++, kAscStSpecialNCancel, 0x1D4);
    in.buttons = kAscBtnGuard;
    addAscEv(in, kAscStSpecialNHold, kAscStSpecialNStart, 0x1D0, 0u);
    addAscEv(in, kAscStSpecialNCancel, kAscStSpecialNHold, 0x1D4, 0u);
    CHECK(ascStep(st, in));
    CHECK_EQ(1u, st.stats.hits);
    CHECK_EQ(1u, st.stats.streak);

    ascResetTransient(st);
    CHECK_EQ(kAscIdle, st.phase);
    CHECK_EQ(1u, st.stats.hits);
    CHECK_EQ(1u, st.stats.streak);
}

TEST(lucario_asc, chained_asc_within_45f_and_hit_interrupt_after_held_b_trap)
{
    AscState st;
    ascReset(st);
    s32 f = 100;

    // Complete ASC #1 (stays in kAscCancelAnim watching IASA/defender).
    AscFrameInput in = makeAscIn(f++, game::kStatusAttackAir, 0x062);
    in.hitDealt = 1u;
    ascStep(st, in);
    in = makeAscIn(f++, kAscStSpecialNStart, 0x1CE);
    ascStep(st, in);
    in = makeAscIn(f++, kAscStSpecialNCancel, 0x1D4);
    in.buttons = kAscBtnGuard;
    addAscEv(in, kAscStSpecialNHold, kAscStSpecialNStart, 0x1D0, 0u);
    addAscEv(in, kAscStSpecialNCancel, kAscStSpecialNHold, 0x1D4, 0u);
    CHECK(ascStep(st, in));
    CHECK_EQ(kAscCancelAnim, st.phase);
    CHECK_EQ(1u, st.stats.hits);

    // 10 frames later (well under 45f timeout), Lucario acts with Dash Attack and chains ASC #2!
    f += 9;
    in = makeAscIn(f++, game::kStatusAttackDash, 0x04E);
    in.actionable = 1u;
    in.hitDealt = 1u;
    ascStep(st, in);
    CHECK_EQ(kAscHitWindow, st.phase);
    in = makeAscIn(f++, kAscStSpecialNStart, 0x1CE);
    ascStep(st, in);
    in = makeAscIn(f++, kAscStSpecialNCancel, 0x1D4);
    in.buttons = kAscBtnGuard;
    addAscEv(in, kAscStSpecialNHold, kAscStSpecialNStart, 0x1D0, 0u);
    addAscEv(in, kAscStSpecialNCancel, kAscStSpecialNHold, 0x1D4, 0u);
    CHECK(ascStep(st, in));
    CHECK_EQ(2u, st.stats.hits);
    CHECK_EQ(2u, st.stats.streak);

    // Getting hit during kAscHitWindow after sawHeldBTrap grades as Interrupted, not Early (Held B).
    ascReset(st);
    f = 200;
    in = makeAscIn(f++, game::kStatusAttack, 0x048);
    in.hitDealt = 1u;
    in.raBit35 = 1u;
    ascStep(st, in);
    in = makeAscIn(f++, game::kStatusDamage, 0x06A);
    in.hitstun = 12;
    CHECK(ascStep(st, in));
    CHECK_EQ(kAscGradeDropped, st.last.grade);
    CHECK((st.last.flags & kAscFlagInterrupted) != 0u);
    CHECK((st.last.flags & kAscFlagHeldBTrap) == 0u);
}
