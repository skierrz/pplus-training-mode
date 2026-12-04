// Roster-wide regression tests for the PSA frame data walker (src/extra/frame_data.*),
// exercising real Project+ 3.2.1b script patterns across the full roster and
// adversarial script bounds via the public frame data API.
#include "extra/frame_data.h"

#include "host/fakes.h"
#include "host/mem.h"
#include "host/script.h"
#include "host/test.h"

#include "main/game/status_ids.h"

namespace tm {
namespace extra {
    enum {
        kRosterAllowInterrupt = 0x64,
        kRosterStatus = 0x02,
        kRosterMotion = 0x04,
        kRosterCollision = 0x06,
        kRosterUnitActionMain = 0,
        kRosterUnitSubMain = 1,
        kRosterUnitSubGfx = 2,
        kRosterUnitSubSfx = 3,
        kRosterUnitSubOther = 4,
        kRosterUnitLoop = 9
    };

    struct RosterFixture {
        host::fakes::FakeFighter* f;
        host::AnimCmd threads;
        host::Script act;
        host::Script loop;
        host::Script sub;
        host::Script gfx;
        host::Script sfx;
        host::Script other;
    };

    static void initRosterFixture(RosterFixture& x, int status, int animLength)
    {
        frameDataAttach();
        x.f = &host::fakes::addFighter();
        x.f->modules->m_animCmdModule = x.threads.module();
        x.f->status = status;
        x.f->motionLength = animLength;
        x.act.end();
        x.loop.end();
        x.threads.setThread(kRosterUnitActionMain, x.act.list(), x.act.list(), 0.0f);
        x.threads.setThread(kRosterUnitLoop, x.loop.list(), x.loop.list(), 0.0f);
    }

    static void setGroundWaitAction(RosterFixture& x)
    {
        host::Script waitAct;
        waitAct.cmd(kRosterStatus, 1).integer(game::kStatusWait).requirement(1)
            .cmd(kRosterStatus, 4).requirement(3)
            .end();
        x.threads.setThread(kRosterUnitActionMain, waitAct.list(), waitAct.list(), 0.0f);
    }

    static void setAirFallAction(RosterFixture& x)
    {
        host::Script airAct;
        airAct.cmd(kRosterStatus, 1).integer(game::kStatusFall).requirement(1).end();
        x.threads.setThread(kRosterUnitActionMain, airAct.list(), airAct.list(), 0.0f);
    }

    // ---- secondary subaction threads (gfx, sfx, other) --------------------

    // Mario Dtilt: main has Allow Interrupt at 28; gfx sets FSM 1.25 at frame 8.
    // 8 ticks to 8, then 16 ticks of 1.25 reach 28 -> actionable in 24 (not 28).
    TEST(frame_data_roster, mario_dtilt_gfx_speed_modifier_merges_with_main)
    {
        RosterFixture x;
        initRosterFixture(x, game::kStatusAttackLw3, 30);
        setGroundWaitAction(x);
        x.sub.frame(4).cmd(kRosterCollision, 0).integer(0x110002)
            .wait(4).cmd(kRosterCollision, 4)
            .frame(28).cmd(kRosterAllowInterrupt, 0).end();
        x.gfx.frame(8).cmd(kRosterMotion, 7).real(1.25f).end();
        x.threads.setThread(kRosterUnitSubMain, x.sub.list(), x.sub.list(), 0.0f);
        x.threads.setThread(kRosterUnitSubGfx, x.gfx.list(), x.gfx.list(), 0.0f);

        ActIn a = frameDataActIn(x.f->fighter);
        const FrameRecord* rec = frameRecord(x.f->fighter);
        REQUIRE(rec != NULL);
        CHECK_EQ(kFdValid, rec->flags);
        REQUIRE(rec->rateCount == 1);
        CHECK_EQ(8.0f, rec->rate[0].time);
        CHECK_EQ(1.25f, rec->rate[0].value);
        CHECK_EQ(28.0f, rec->openTime);
        CHECK_EQ(24, a.frames);
        CHECK_EQ(main::kActScript, a.how);
        CHECK_EQ(1, a.certain);
    }

    // Captain Falcon Spotdodge: main is intangible 1..21 and opens at 32;
    // gfx sets FSM 1.3333 at frame 21 and opens at 32 -> actionable in 30 (not 32).
    TEST(frame_data_roster, falcon_spotdodge_gfx_speed_modifier_merges_with_main)
    {
        RosterFixture x;
        initRosterFixture(x, game::kStatusEscape, 33);
        setGroundWaitAction(x);
        x.sub.frame(1).cmd(kRosterCollision, 5).integer(2)
            .frame(21).cmd(kRosterCollision, 5).integer(0)
            .frame(32).cmd(kRosterAllowInterrupt, 0).end();
        x.gfx.frame(21).cmd(kRosterMotion, 7).real(1.3333167f)
            .frame(32).cmd(kRosterAllowInterrupt, 0).end();
        x.threads.setThread(kRosterUnitSubMain, x.sub.list(), x.sub.list(), 0.0f);
        x.threads.setThread(kRosterUnitSubGfx, x.gfx.list(), x.gfx.list(), 0.0f);

        ActIn a = frameDataActIn(x.f->fighter);
        const FrameRecord* rec = frameRecord(x.f->fighter);
        REQUIRE(rec != NULL);
        CHECK_EQ(kFdValid, rec->flags);
        REQUIRE(rec->bodyCount == 1);
        CHECK_EQ(1.0f, rec->body[0].on);
        CHECK_EQ(21.0f, rec->body[0].off);
        CHECK_EQ(30, a.frames);
        CHECK_EQ(main::kActScript, a.how);
        CHECK_EQ(1, a.certain);
    }

    // Ganondorf RollB (gfx IASA at 30), Squirtle Jab1 (sfx IASA at 15), and
    // Squirtle Dtilt (other IASA at 23 with 4 main FSMs).
    TEST(frame_data_roster, secondary_thread_iasa_on_ganon_roll_and_squirtle_attacks)
    {
        // Ganondorf RollB: main has no Allow Interrupt, gfx opens at 30 (length 32).
        {
            RosterFixture x;
            initRosterFixture(x, game::kStatusEscapeB, 32);
            setGroundWaitAction(x);
            x.sub.frame(3).cmd(kRosterCollision, 5).integer(2)
                .frame(19).cmd(kRosterCollision, 5).integer(0).end();
            x.gfx.frame(30).cmd(kRosterAllowInterrupt, 0).end();
            x.threads.setThread(kRosterUnitSubMain, x.sub.list(), x.sub.list(), 0.0f);
            x.threads.setThread(kRosterUnitSubGfx, x.gfx.list(), x.gfx.list(), 0.0f);

            ActIn a = frameDataActIn(x.f->fighter);
            CHECK_EQ(30, a.frames);
            CHECK_EQ(main::kActScript, a.how);
            CHECK_EQ(1, a.certain);
        }

        // Squirtle Jab1: main has no Allow Interrupt, sfx opens at 15 (length 18).
        {
            RosterFixture x;
            initRosterFixture(x, game::kStatusAttack, 18);
            setGroundWaitAction(x);
            x.sub.frame(1).cmd(kRosterCollision, 0x15).integer(0)
                .frame(3).cmd(kRosterCollision, 4).end();
            x.sfx.frame(15).cmd(kRosterAllowInterrupt, 0).end();
            x.threads.setThread(kRosterUnitSubMain, x.sub.list(), x.sub.list(), 0.0f);
            x.threads.setThread(kRosterUnitSubSfx, x.sfx.list(), x.sfx.list(), 0.0f);

            ActIn a = frameDataActIn(x.f->fighter);
            CHECK_EQ(15, a.frames);
            CHECK_EQ(main::kActScript, a.how);
            CHECK_EQ(1, a.certain);
        }

        // Squirtle Dtilt: main has 4 FSMs and no Allow Interrupt; other opens at 23.
        // 0: 0.75 -> 3 in 4 ticks; 3: 1.0 -> 5 in 2 ticks; 5: 2.5 -> 10 in 2 ticks;
        // 10: 1.0 -> 23 in 13 ticks; total = 21 ticks.
        {
            RosterFixture x;
            initRosterFixture(x, game::kStatusAttackLw3, 30);
            setGroundWaitAction(x);
            x.sub.cmd(kRosterMotion, 7).real(0.75f)
                .frame(3).cmd(kRosterMotion, 7).real(1.0f)
                .cmd(kRosterCollision, 0).integer(0)
                .wait(2).cmd(kRosterCollision, 4)
                .cmd(kRosterMotion, 7).real(2.5f)
                .frame(10).cmd(kRosterMotion, 7).real(1.0f)
                .cmd(kRosterCollision, 0).integer(0)
                .wait(4).cmd(kRosterCollision, 4).end();
            x.other.frame(23).cmd(kRosterAllowInterrupt, 0).end();
            x.threads.setThread(kRosterUnitSubMain, x.sub.list(), x.sub.list(), 0.0f);
            x.threads.setThread(kRosterUnitSubOther, x.other.list(), x.other.list(), 0.0f);

            ActIn a = frameDataActIn(x.f->fighter);
            CHECK_EQ(21, a.frames);
            CHECK_EQ(main::kActScript, a.how);
            CHECK_EQ(1, a.certain);
        }
    }

    // Interleaved FSMs across main and sfx must sort chronologically:
    // ZSS Nair (main 0: 2.0, sfx 8: 1.0, IASA 37 -> 33f, not 19f) and
    // Wolf Dair (main 0: 1.25 & 18: 1.08335, sfx 15: 1.0, IASA 40 -> 36f, not 35f).
    TEST(frame_data_roster, zss_nair_and_wolf_dair_interleaved_secondary_fsm_sorting)
    {
        // ZSS Nair: 1 tick at 1.0 -> 1.0 (triggers 0.0: 2.0), then 4 ticks of 2.0 -> 9.0
        // (triggers 8.0: 1.0), then 28 ticks of 1.0 -> 37.0: 1 + 4 + 28 = 33 ticks.
        {
            RosterFixture x;
            initRosterFixture(x, game::kStatusAttackAir, 45);
            x.f->situation->m_kind = Situation_Air;
            setAirFallAction(x);
            x.sub.cmd(kRosterMotion, 7).real(2.0f)
                .frame(37).cmd(kRosterAllowInterrupt, 0).end();
            x.sfx.frame(8).cmd(kRosterMotion, 7).real(1.0f).end();
            x.threads.setThread(kRosterUnitSubMain, x.sub.list(), x.sub.list(), 0.0f);
            x.threads.setThread(kRosterUnitSubSfx, x.sfx.list(), x.sfx.list(), 0.0f);

            ActIn a = frameDataActIn(x.f->fighter);
            const FrameRecord* rec = frameRecord(x.f->fighter);
            REQUIRE(rec != NULL);
            REQUIRE(rec->rateCount == 2);
            CHECK_EQ(0.0f, rec->rate[0].time);
            CHECK_EQ(8.0f, rec->rate[1].time);
            CHECK_EQ(33, a.frames);
            CHECK_EQ(1, a.certain);
        }

        // Wolf Dair: sfx FSM at 15 sorts between main FSMs at 0 and 18.
        {
            RosterFixture x;
            initRosterFixture(x, game::kStatusAttackAir, 50);
            x.f->situation->m_kind = Situation_Air;
            setAirFallAction(x);
            x.sub.cmd(kRosterMotion, 7).real(1.25f)
                .frame(18).cmd(kRosterMotion, 7).real(1.08335f)
                .frame(40).cmd(kRosterAllowInterrupt, 0).end();
            x.sfx.frame(15).cmd(kRosterMotion, 7).real(1.0f).end();
            x.threads.setThread(kRosterUnitSubMain, x.sub.list(), x.sub.list(), 0.0f);
            x.threads.setThread(kRosterUnitSubSfx, x.sfx.list(), x.sfx.list(), 0.0f);

            ActIn a = frameDataActIn(x.f->fighter);
            const FrameRecord* rec = frameRecord(x.f->fighter);
            REQUIRE(rec != NULL);
            REQUIRE(rec->rateCount == 3);
            CHECK_EQ(0.0f, rec->rate[0].time);
            CHECK_EQ(15.0f, rec->rate[1].time);
            CHECK_EQ(18.0f, rec->rate[2].time);
            CHECK_EQ(36, a.frames);
            CHECK_EQ(1, a.certain);
        }
    }

    // Lucas Usmash puts 7 FSM changes in sfx: exceeds kFdMaxRate (4), so it must
    // flag kFdOverflow | kFdRateVar (uncertain) instead of silently predicting 94f.
    TEST(frame_data_roster, lucas_usmash_secondary_fsm_overflow_flags_uncertain)
    {
        RosterFixture x;
        initRosterFixture(x, game::kStatusAttackHi4, 95);
        setGroundWaitAction(x);
        x.sub.frame(25).cmd(kRosterCollision, 0).integer(0)
            .frame(37).cmd(kRosterCollision, 4).end();
        x.sfx.cmd(kRosterMotion, 7).real(1.19f)
            .frame(1).cmd(kRosterMotion, 7).real(1.68f)
            .frame(22).cmd(kRosterMotion, 7).real(1.19f)
            .frame(25).cmd(kRosterMotion, 7).real(1.0f)
            .frame(37).cmd(kRosterMotion, 7).real(0.993f)
            .frame(47).cmd(kRosterMotion, 7).real(1.2412f)
            .frame(66).cmd(kRosterMotion, 7).real(1.525f).end();
        x.threads.setThread(kRosterUnitSubMain, x.sub.list(), x.sub.list(), 0.0f);
        x.threads.setThread(kRosterUnitSubSfx, x.sfx.list(), x.sfx.list(), 0.0f);

        ActIn a = frameDataActIn(x.f->fighter);
        const FrameRecord* rec = frameRecord(x.f->fighter);
        REQUIRE(rec != NULL);
        CHECK((rec->flags & (kFdOverflow | kFdRateVar)) == (kFdOverflow | kFdRateVar));
        CHECK_EQ(0, a.certain);
    }

    // Cosmetic-only endless loops and conditional waits in gfx/sfx must NOT poison certainty.
    TEST(frame_data_roster, cosmetic_secondary_loops_and_branches_do_not_poison_certainty)
    {
        RosterFixture x;
        initRosterFixture(x, game::kStatusAttack, 25);
        setGroundWaitAction(x);
        x.sub.frame(4).cmd(kRosterCollision, 0).integer(0)
            .frame(7).cmd(kRosterCollision, 4)
            .frame(20).cmd(kRosterAllowInterrupt, 0).end();
        // Cosmetic gfx infinite loop (no interrupt, no FSM, no flow)
        x.gfx.loop(-1).cmd(0x11, 0x00).integer(1).wait(1).endLoop().end();
        // Cosmetic sfx conditional timer (no interrupt, no FSM, no flow)
        x.sfx.iff().wait(3).cmd(0x0A, 0x00).integer(50).endIf().end();
        x.threads.setThread(kRosterUnitSubMain, x.sub.list(), x.sub.list(), 0.0f);
        x.threads.setThread(kRosterUnitSubGfx, x.gfx.list(), x.gfx.list(), 0.0f);
        x.threads.setThread(kRosterUnitSubSfx, x.sfx.list(), x.sfx.list(), 0.0f);

        ActIn a = frameDataActIn(x.f->fighter);
        const FrameRecord* rec = frameRecord(x.f->fighter);
        REQUIRE(rec != NULL);
        CHECK_EQ(kFdValid, rec->flags);
        CHECK_EQ(20, a.frames);
        CHECK_EQ(1, a.certain);
    }

    // ---- kMaxAlts = 16 (Mewtwo 10-branch costume color If/Else If chain) ---

    TEST(frame_data_roster, mewtwo_ftilt_ten_branch_costume_if_chain_stays_certain)
    {
        RosterFixture x;
        initRosterFixture(x, game::kStatusAttackS3, 32);
        setGroundWaitAction(x);

        host::Script colorSub;
        colorSub.iff().cmd(0x11, 0x03).integer(1641);
        for (int i = 0; i < 8; i++)
        {
            colorSub.elseIf().cmd(0x11, 0x03).integer(1642 + i);
        }
        colorSub.orElse().cmd(0x11, 0x03).integer(134).endIf().ret();

        x.sub.frame(2).call(colorSub)
            .frame(5).cmd(kRosterCollision, 0).integer(0x410000)
            .frame(8).cmd(kRosterCollision, 4)
            .frame(28).cmd(kRosterAllowInterrupt, 0).end();
        x.threads.setThread(kRosterUnitSubMain, x.sub.list(), x.sub.list(), 0.0f);

        ActIn a = frameDataActIn(x.f->fighter);
        const FrameRecord* rec = frameRecord(x.f->fighter);
        REQUIRE(rec != NULL);
        CHECK_EQ(kFdValid, rec->flags);
        REQUIRE(rec->hitCount == 1);
        CHECK_EQ(5.0f, rec->hit[0].on);
        CHECK_EQ(8.0f, rec->hit[0].off);
        CHECK_EQ(28.0f, rec->openTime);
        CHECK_EQ(28, a.frames);
        CHECK_EQ(1, a.certain);
    }

    // ---- identical openTime / rate[] across If/Else branches --------------

    // R.O.B. Dair (identical FSM 1.6 on both sides) and Lucas Dsmash (identical
    // Allow Interrupt at 32 on both sides); differing sides still stay uncertain.
    TEST(frame_data_roster, identical_if_else_open_and_rate_branches_are_certain)
    {
        // R.O.B. Dair: If { FSM 1.6 } Else { FSM 1.6 } End If -> frame 18 FSM 1.0 -> frame 45 IASA.
        // 1 tick at 1.0 -> 1.0 (triggers 0: 1.6), then 11 ticks at 1.6 -> 18.6 (triggers 18: 1.0),
        // then 27 ticks at 1.0 -> 45.6: 1 + 11 + 27 = 39 ticks.
        {
            RosterFixture x;
            initRosterFixture(x, game::kStatusAttackAir, 50);
            x.f->situation->m_kind = Situation_Air;
            setAirFallAction(x);
            x.sub.iff().cmd(kRosterMotion, 7).real(1.6f)
                .orElse().cmd(kRosterMotion, 7).real(1.6f)
                .endIf()
                .frame(18).cmd(kRosterMotion, 7).real(1.0f)
                .cmd(kRosterCollision, 0).integer(0)
                .frame(24).cmd(kRosterCollision, 4)
                .frame(45).cmd(kRosterAllowInterrupt, 0).end();
            x.threads.setThread(kRosterUnitSubMain, x.sub.list(), x.sub.list(), 0.0f);

            ActIn a = frameDataActIn(x.f->fighter);
            const FrameRecord* rec = frameRecord(x.f->fighter);
            REQUIRE(rec != NULL);
            CHECK_EQ(kFdValid, rec->flags);
            REQUIRE(rec->rateCount == 2);
            CHECK_EQ(1.6f, rec->rate[0].value);
            CHECK_EQ(39, a.frames);
            CHECK_EQ(1, a.certain);
        }

        // Lucas Dsmash: both Offense Up and normal branches open Allow Interrupt at 32.
        {
            RosterFixture x;
            initRosterFixture(x, game::kStatusAttackLw4, 38);
            setGroundWaitAction(x);
            x.sub.iff()
                .frame(14).cmd(kRosterCollision, 0).integer(0)
                .wait(6).cmd(kRosterCollision, 4)
                .frame(32).cmd(kRosterAllowInterrupt, 0)
                .orElse()
                .frame(14).cmd(kRosterCollision, 0).integer(0)
                .wait(6).cmd(kRosterCollision, 4)
                .frame(32).cmd(kRosterAllowInterrupt, 0)
                .endIf().end();
            x.threads.setThread(kRosterUnitSubMain, x.sub.list(), x.sub.list(), 0.0f);

            ActIn a = frameDataActIn(x.f->fighter);
            const FrameRecord* rec = frameRecord(x.f->fighter);
            REQUIRE(rec != NULL);
            CHECK_EQ(kFdValid, rec->flags);
            REQUIRE(rec->hitCount == 1);
            CHECK_EQ(14.0f, rec->hit[0].on);
            CHECK_EQ(20.0f, rec->hit[0].off);
            CHECK_EQ(32.0f, rec->openTime);
            CHECK_EQ(32, a.frames);
            CHECK_EQ(1, a.certain);
        }

        // Differing FSM values between branches still flags kFdCond.
        {
            RosterFixture x;
            initRosterFixture(x, game::kStatusAttackAir, 50);
            x.f->situation->m_kind = Situation_Air;
            setAirFallAction(x);
            x.sub.iff().cmd(kRosterMotion, 7).real(2.0f)
                .orElse().cmd(kRosterMotion, 7).real(1.0f)
                .endIf()
                .frame(33).cmd(kRosterAllowInterrupt, 0).end();
            x.threads.setThread(kRosterUnitSubMain, x.sub.list(), x.sub.list(), 0.0f);

            ActIn a = frameDataActIn(x.f->fighter);
            const FrameRecord* rec = frameRecord(x.f->fighter);
            REQUIRE(rec != NULL);
            CHECK((rec->flags & kFdCond) != 0);
            CHECK_EQ(0, a.certain);
        }

        // Differing openTimes between branches still flags kFdCond.
        {
            RosterFixture x;
            initRosterFixture(x, game::kStatusAttackLw4, 40);
            setGroundWaitAction(x);
            x.sub.iff().frame(30).cmd(kRosterAllowInterrupt, 0)
                .orElse().frame(34).cmd(kRosterAllowInterrupt, 0)
                .endIf().end();
            x.threads.setThread(kRosterUnitSubMain, x.sub.list(), x.sub.list(), 0.0f);

            ActIn a = frameDataActIn(x.f->fighter);
            const FrameRecord* rec = frameRecord(x.f->fighter);
            REQUIRE(rec != NULL);
            CHECK((rec->flags & kFdCond) != 0);
            CHECK_EQ(0, a.certain);
        }
    }

    // ---- Common 0x26 DashAttack conditional end (Wait vs SquatWait) -------

    TEST(frame_data_roster, dash_attack_conditional_end_is_certain_when_iasa_comes_first)
    {
        RosterFixture x;
        initRosterFixture(x, game::kStatusAttackDash, 42);
        // Common 0x26 Switch: Case 1 SquatWait, Case 0 Wait, Default Wait on Animation End.
        host::Script daAct;
        daAct.cmd(0, 0x10).integer(10000).variable(0x00005A94)
            .cmd(0, 0x11).integer(1)
            .cmd(kRosterStatus, 0).integer(10033).integer(game::kStatusSquatWait).requirement(1)
            .cmd(0, 0x11).integer(0)
            .cmd(kRosterStatus, 0).integer(10000).integer(game::kStatusWait).requirement(1)
            .cmd(0, 0x12)
            .cmd(kRosterStatus, 0).integer(10000).integer(game::kStatusWait).requirement(1)
            .cmd(0, 0x13)
            .end();
        x.threads.setThread(kRosterUnitActionMain, daAct.list(), daAct.list(), 0.0f);

        // With Allow Interrupt at frame 35 (< 41 animation end): certain!
        x.sub.frame(6).cmd(kRosterCollision, 0).integer(0)
            .wait(6).cmd(kRosterCollision, 4)
            .frame(35).cmd(kRosterAllowInterrupt, 0).end();
        x.threads.setThread(kRosterUnitSubMain, x.sub.list(), x.sub.list(), 0.0f);

        ActIn a = frameDataActIn(x.f->fighter);
        const FrameRecord* rec = frameRecord(x.f->fighter);
        REQUIRE(rec != NULL);
        CHECK((rec->flags & kFdEndCondGround) != 0);
        CHECK_EQ(kFdEndFree, rec->end[0]);
        CHECK_EQ(35, a.frames);
        CHECK_EQ(main::kActScript, a.how);
        CHECK_EQ(1, a.certain);

        // Without Allow Interrupt (ends by animation end): still uncertain.
        host::Script noIasa;
        noIasa.frame(6).cmd(kRosterCollision, 0).integer(0)
            .wait(6).cmd(kRosterCollision, 4).end();
        x.threads.setThread(kRosterUnitSubMain, noIasa.list(), noIasa.list(), 0.0f);
        a = frameDataActIn(x.f->fighter);
        CHECK_EQ(41, a.frames);
        CHECK_EQ(main::kActEnd, a.how);
        CHECK_EQ(0, a.certain);

        // If animation end can lead to a non-free status (kFdEndOther -> withEnd=false),
        // even a script with Allow Interrupt remains uncertain.
        host::Script mixedAct;
        mixedAct.iff().cmd(kRosterStatus, 1).integer(game::kStatusWait).requirement(1)
            .orElse().cmd(kRosterStatus, 1).integer(game::kStatusAttack).requirement(1)
            .endIf().end();
        x.threads.setThread(kRosterUnitActionMain, mixedAct.list(), mixedAct.list(), 0.0f);
        x.threads.setThread(kRosterUnitSubMain, x.sub.list(), x.sub.list(), 0.0f);
        a = frameDataActIn(x.f->fighter);
        CHECK_EQ(0, a.certain);
    }

    // ---- 0x06/0C Delete Catch Collision bitmask tracking ------------------

    TEST(frame_data_roster, delete_catch_collision_tracks_individual_grab_ids)
    {
        RosterFixture x;
        initRosterFixture(x, game::kStatusCatch, 40);
        setGroundWaitAction(x);

        // Lucas-style tether grab: open IDs 0,1 at 10; open IDs 2,3 at 11;
        // delete IDs 0,1 at 12 (IDs 2,3 remain out); delete IDs 2,3 at 14 (closes window!).
        x.sub.frame(10).cmd(kRosterCollision, 0xA).integer(0)
            .cmd(kRosterCollision, 0xA).integer(1)
            .wait(1).cmd(kRosterCollision, 0xA).integer(2)
            .cmd(kRosterCollision, 0xA).integer(3)
            .wait(1).cmd(kRosterCollision, 0xC).integer(0)
            .cmd(kRosterCollision, 0xC).integer(1)
            .wait(2).cmd(kRosterCollision, 0xC).integer(2)
            .cmd(kRosterCollision, 0xC).integer(3)
            .frame(30).cmd(kRosterAllowInterrupt, 0).end();
        x.threads.setThread(kRosterUnitSubMain, x.sub.list(), x.sub.list(), 0.0f);

        const FrameRecord* rec = frameRecord(x.f->fighter);
        REQUIRE(rec != NULL);
        CHECK_EQ(kFdValid, rec->flags);
        REQUIRE(rec->hitCount == 1);
        CHECK_EQ(10.0f, rec->hit[0].on);
        CHECK_EQ(14.0f, rec->hit[0].off);
        CHECK_EQ(kFdCatch, rec->hit[0].kind);
    }

    // ---- adversarial PSA guards: unaligned readArg & budgeted skipTerms ---

    TEST(frame_data_roster, unaligned_arg_pointer_and_term_flood_are_safely_bounded)
    {
        // Unaligned arg pointer at 0x817FFFFA (2 bytes before end of MEM1):
        // readArg must reject cleanly via isRamWord without reading past MEM1.
        {
            RosterFixture x;
            initRosterFixture(x, game::kStatusEscapeF, 30);
            setGroundWaitAction(x);
            x.sub.cmd(0, 2).real(5.0f)
                .frame(12).cmd(kRosterAllowInterrupt, 0).end();
            // Overwrite first command's arg pointer with unaligned 0x817FFFFA.
            host::mem::setWord(x.sub.address() + 4, 0x817FFFFAu);
            x.threads.setThread(kRosterUnitSubMain, x.sub.list(), x.sub.list(), 0.0f);

            ActIn a = frameDataActIn(x.f->fighter);
            const FrameRecord* rec = frameRecord(x.f->fighter);
            REQUIRE(rec != NULL);
            CHECK_EQ(kFdValid, rec->flags);
            CHECK_EQ(12.0f, rec->openTime);
            CHECK_EQ(12, a.frames);
        }

        // An If followed by 300 And (0x000B) terms must hit the kFdMaxSubCommands
        // budget inside skipTerms and stop cleanly with kFdLoop (act+loop adds 4 cmds).
        {
            RosterFixture x;
            initRosterFixture(x, game::kStatusEscapeF, 30);
            setGroundWaitAction(x);
            x.sub.iff();
            for (int i = 0; i < 300; i++)
            {
                x.sub.cmd(0, 0xB);
            }
            x.sub.endIf().frame(10).cmd(kRosterAllowInterrupt, 0).end();
            x.threads.setThread(kRosterUnitSubMain, x.sub.list(), x.sub.list(), 0.0f);

            const FrameRecord* rec = frameRecord(x.f->fighter);
            REQUIRE(rec != NULL);
            CHECK((rec->flags & kFdLoop) != 0);
            CHECK_EQ(-1.0f, rec->openTime);
            // 3 cmds in waitAct + 1 in loop + 257 in sub = 261 (far below 305+).
            CHECK(rec->commands <= kFdMaxSubCommands + 8);
        }
    }

    TEST(frame_data_roster, secondary_thread_conditional_interrupt_propagates_uncertainty)
    {
        // Secondary thread with conditional Allow Interrupt on only one branch
        // must mark the merged record uncertain (kFdCond) rather than silently
        // reporting main-thread-only certainty.
        {
            RosterFixture x;
            initRosterFixture(x, game::kStatusAttackLw3, 30);
            setGroundWaitAction(x);
            x.sub.frame(25).cmd(kRosterAllowInterrupt, 0).end();
            x.other.iff().frame(10).cmd(kRosterAllowInterrupt, 0).endIf().end();
            x.threads.setThread(kRosterUnitSubMain, x.sub.list(), x.sub.list(), 0.0f);
            x.threads.setThread(kRosterUnitSubOther, x.other.list(), x.other.list(), 0.0f);

            ActIn a = frameDataActIn(x.f->fighter);
            const FrameRecord* rec = frameRecord(x.f->fighter);
            REQUIRE(rec != NULL);
            CHECK((rec->flags & kFdCond) != 0);
            CHECK_EQ(0, a.certain);
        }

        // Purely cosmetic conditional timing in a secondary thread (no interrupt,
        // speed, or flow commands in either branch) must remain ignored/certain.
        {
            RosterFixture x;
            initRosterFixture(x, game::kStatusAttackLw3, 30);
            setGroundWaitAction(x);
            x.sub.frame(25).cmd(kRosterAllowInterrupt, 0).end();
            x.gfx.iff().wait(2).orElse().wait(5).endIf().end();
            x.threads.setThread(kRosterUnitSubMain, x.sub.list(), x.sub.list(), 0.0f);
            x.threads.setThread(kRosterUnitSubGfx, x.gfx.list(), x.gfx.list(), 0.0f);

            ActIn a = frameDataActIn(x.f->fighter);
            const FrameRecord* rec = frameRecord(x.f->fighter);
            REQUIRE(rec != NULL);
            CHECK_EQ(kFdValid, rec->flags);
            CHECK_EQ(1, a.certain);
            CHECK_EQ(25, a.frames);
        }

        // Secondary thread Disable Interrupt (0x64/1) when main thread already
        // opened interrupts must flag kFdReclose and clear certainty.
        {
            RosterFixture x;
            initRosterFixture(x, game::kStatusAttackLw3, 30);
            setGroundWaitAction(x);
            x.sub.frame(10).cmd(kRosterAllowInterrupt, 0).end();
            x.other.frame(12).cmd(kRosterAllowInterrupt, 1).end();
            x.threads.setThread(kRosterUnitSubMain, x.sub.list(), x.sub.list(), 0.0f);
            x.threads.setThread(kRosterUnitSubOther, x.other.list(), x.other.list(), 0.0f);

            ActIn a = frameDataActIn(x.f->fighter);
            const FrameRecord* rec = frameRecord(x.f->fighter);
            REQUIRE(rec != NULL);
            CHECK((rec->flags & kFdReclose) != 0);
            CHECK_EQ(0, a.certain);
        }

        // Else-branch Disable Interrupt (0x64/1) after a prior Allow Interrupt
        // at identical clock time must set kFdCond and clear certainty.
        {
            RosterFixture x;
            initRosterFixture(x, game::kStatusAttackLw3, 30);
            setGroundWaitAction(x);
            x.sub.frame(10).cmd(kRosterAllowInterrupt, 0)
                .iff().wait(2)
                .orElse().wait(2).cmd(kRosterAllowInterrupt, 1)
                .endIf().end();
            x.threads.setThread(kRosterUnitSubMain, x.sub.list(), x.sub.list(), 0.0f);

            ActIn a = frameDataActIn(x.f->fighter);
            const FrameRecord* rec = frameRecord(x.f->fighter);
            REQUIRE(rec != NULL);
            CHECK((rec->flags & kFdCond) != 0);
            CHECK_EQ(0, a.certain);
        }
    }

    TEST(frame_data_roster, secondary_thread_flow_opcodes_distinguish_cosmetic_and_subaction_swap)
    {
        // Bowser F-Smash pattern: cosmetic SFX hit-confirm loop breaks out of
        // its own loop with 0x00/06 inside an If without touching interrupts,
        // FSMs, frame sets, or subaction swaps. Must NOT poison certainty.
        {
            RosterFixture x;
            initRosterFixture(x, game::kStatusAttackS4, 56);
            setGroundWaitAction(x);
            x.sub.frame(13).cmd(kRosterCollision, 0).integer(0)
                .frame(17).cmd(kRosterCollision, 4)
                .frame(49).cmd(kRosterAllowInterrupt, 0).end();
            x.sfx.wait(13).loop(4)
                .iff().cmd(0x0A, 0x03).integer(1452).cmd(0x0A, 0x00).integer(1445)
                .cmd(0x00, 0x06)
                .endIf()
                .wait(1).endLoop().end();
            x.threads.setThread(kRosterUnitSubMain, x.sub.list(), x.sub.list(), 0.0f);
            x.threads.setThread(kRosterUnitSubSfx, x.sfx.list(), x.sfx.list(), 0.0f);

            ActIn a = frameDataActIn(x.f->fighter);
            const FrameRecord* rec = frameRecord(x.f->fighter);
            REQUIRE(rec != NULL);
            CHECK_EQ(kFdValid, rec->flags);
            CHECK_EQ(1, a.certain);
            CHECK_EQ(49, a.frames);
        }

        // Secondary thread with conditional or unconditional Change Subaction
        // (0x04/00..03) genuinely alters fighter flow and MUST clear certainty.
        {
            RosterFixture x;
            initRosterFixture(x, game::kStatusAttackS4, 56);
            setGroundWaitAction(x);
            x.sub.frame(49).cmd(kRosterAllowInterrupt, 0).end();
            x.other.iff().wait(10).cmd(kRosterMotion, 0).integer(0x44).endIf().end();
            x.threads.setThread(kRosterUnitSubMain, x.sub.list(), x.sub.list(), 0.0f);
            x.threads.setThread(kRosterUnitSubOther, x.other.list(), x.other.list(), 0.0f);

            ActIn a = frameDataActIn(x.f->fighter);
            const FrameRecord* rec = frameRecord(x.f->fighter);
            REQUIRE(rec != NULL);
            CHECK((rec->flags & kFdCond) != 0);
            CHECK_EQ(0, a.certain);
        }
        {
            RosterFixture x;
            initRosterFixture(x, game::kStatusAttackS4, 56);
            setGroundWaitAction(x);
            x.sub.frame(49).cmd(kRosterAllowInterrupt, 0).end();
            x.other.frame(10).cmd(kRosterMotion, 0).integer(0x44).end();
            x.threads.setThread(kRosterUnitSubMain, x.sub.list(), x.sub.list(), 0.0f);
            x.threads.setThread(kRosterUnitSubOther, x.other.list(), x.other.list(), 0.0f);

            ActIn a = frameDataActIn(x.f->fighter);
            const FrameRecord* rec = frameRecord(x.f->fighter);
            REQUIRE(rec != NULL);
            CHECK((rec->flags & kFdFlow) != 0);
            CHECK_EQ(0, a.certain);
        }

        // Secondary thread with 0x00/03 (clock reset) or 0x00/06 (loop break)
        // BEFORE a real timeline effect must continue scanning so the effect
        // is discovered and uncertainty (kFdFlow / kFdCond) propagates.
        {
            RosterFixture x;
            initRosterFixture(x, game::kStatusAttackS4, 56);
            setGroundWaitAction(x);
            x.sub.frame(49).cmd(kRosterAllowInterrupt, 0).end();
            x.other.wait(4).cmd(0x00, 0x03).wait(5).cmd(kRosterAllowInterrupt, 0).end();
            x.threads.setThread(kRosterUnitSubMain, x.sub.list(), x.sub.list(), 0.0f);
            x.threads.setThread(kRosterUnitSubOther, x.other.list(), x.other.list(), 0.0f);

            ActIn a = frameDataActIn(x.f->fighter);
            const FrameRecord* rec = frameRecord(x.f->fighter);
            REQUIRE(rec != NULL);
            CHECK((rec->flags & kFdFlow) != 0);
            CHECK_EQ(0, a.certain);
        }
        {
            RosterFixture x;
            initRosterFixture(x, game::kStatusAttackS4, 56);
            setGroundWaitAction(x);
            x.sub.frame(49).cmd(kRosterAllowInterrupt, 0).end();
            x.other.iff().cmd(0x00, 0x03).wait(5).cmd(kRosterAllowInterrupt, 0).endIf().end();
            x.threads.setThread(kRosterUnitSubMain, x.sub.list(), x.sub.list(), 0.0f);
            x.threads.setThread(kRosterUnitSubOther, x.other.list(), x.other.list(), 0.0f);

            ActIn a = frameDataActIn(x.f->fighter);
            const FrameRecord* rec = frameRecord(x.f->fighter);
            REQUIRE(rec != NULL);
            CHECK((rec->flags & kFdCond) != 0);
            CHECK_EQ(0, a.certain);
        }
        {
            RosterFixture x;
            initRosterFixture(x, game::kStatusAttackS4, 56);
            setGroundWaitAction(x);
            x.sub.frame(49).cmd(kRosterAllowInterrupt, 0).end();
            x.other.iff().loop(2).cmd(0x00, 0x06).endLoop().cmd(kRosterAllowInterrupt, 0).endIf().end();
            x.threads.setThread(kRosterUnitSubMain, x.sub.list(), x.sub.list(), 0.0f);
            x.threads.setThread(kRosterUnitSubOther, x.other.list(), x.other.list(), 0.0f);

            ActIn a = frameDataActIn(x.f->fighter);
            const FrameRecord* rec = frameRecord(x.f->fighter);
            REQUIRE(rec != NULL);
            CHECK((rec->flags & kFdCond) != 0);
            CHECK_EQ(0, a.certain);
        }
    }
}
}
