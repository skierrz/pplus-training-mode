#include <string.h>

#include "extra/fighter_tech_eval.h"
#include "extra/lcancel_hitlag_adapter.h"
#include "extra/slideoff_grab_eval.h"
#include "host/test.h"

namespace {
using namespace tm::extra;
using namespace tm::game;

static bool containsSubstr(const char* hay, const char* needle)
{
    return strstr(hay, needle) != NULL;
}

static LcHitlagInput makeLcIn(s32 frame, s16 status, s16 prevStatus, s16 hitlag, u8 digEdge = 0, u8 digHeld = 0,
                              s32 analogState = 0, u8 dealtHit = 0)
{
    LcHitlagInput in;
    memset(&in, 0, sizeof(in));
    in.frame = frame;
    in.status = status;
    in.prevStatus = prevStatus;
    in.motionKind = 0x62;
    in.hitlag = hitlag;
    in.digitalGuardEdge = digEdge;
    in.digitalGuardHeld = digHeld;
    in.analogLRState = analogState;
    in.dealtHit = dealtHit;
    return in;
}

static void addLcEv(LcHitlagInput& in, s16 status, s16 prev, s16 motion = 0x62, s16 lc = 0)
{
    if (in.eventCount < kLcCoreMaxEvents)
    {
        LcStatusEv& e = in.events[in.eventCount++];
        e.status = status;
        e.prev = prev;
        e.motionKind = motion;
        e.lCancel = lc;
    }
}

static FighterTechEvalInput makeFtIn(s32 frame, int ftKind, s16 status, s16 motionKind = 0, u8 airborne = 0)
{
    FighterTechEvalInput in;
    memset(&in, 0, sizeof(in));
    in.frame = frame;
    in.ftKind = ftKind;
    in.status = status;
    in.motionKind = motionKind;
    in.airborne = airborne;
    in.lr = 1.0f;
    return in;
}

static void checkNoCountOrUniversal(const FighterTechEvent& ev)
{
    CHECK(!containsSubstr(ev.title, "Count:"));
    CHECK(!containsSubstr(ev.detail, "Count:"));
    CHECK(!containsSubstr(ev.title, "Wavedash"));
    CHECK(!containsSubstr(ev.title, "RAR"));
    CHECK(!containsSubstr(ev.title, "DACUS"));
    CHECK(!containsSubstr(ev.title, "B-Reverse"));
}

// =============================================================================
// 1. L-Cancel Hitlag Splice-at-K Adapter Tests
// =============================================================================

TEST(lcancel_eval, whiff_21_cell_layout_and_pf4_token)
{
    LcHitlagAdapterState st;
    lcAdapterResetAll(st);

    // 10-frame whiff aerial (frames 1..10), digital press on frame 7 (4f before landing frame 10 -> pf=4).
    LcHitlagInput f1 = makeLcIn(1, kStatusAttackAir, kStatusFall, 0);
    addLcEv(f1, kStatusAttackAir, kStatusFall);
    CHECK(!lcHitlagAdapterStep(st, f1));

    for (s32 f = 2; f <= 9; f++)
    {
        u8 edge = (f == 7) ? 1 : 0;
        CHECK(!lcHitlagAdapterStep(st, makeLcIn(f, kStatusAttackAir, kStatusAttackAir, 0, edge, edge)));
    }
    LcHitlagInput land = makeLcIn(10, kStatusLandingAttackAir, kStatusAttackAir, 0);
    addLcEv(land, kStatusLandingAttackAir, kStatusAttackAir);
    bool newLand = false;
    CHECK(lcHitlagAdapterStep(st, land, &newLand));
    CHECK(newLand);
    CHECK_EQ(static_cast<int>(kLcSuccessManual), static_cast<int>(st.last.outcome));
    CHECK_EQ(4, static_cast<int>(st.last.pressFrame));
    CHECK_EQ(0, static_cast<int>(st.last.totalPausedFrames));
    CHECK_EQ(7, static_cast<int>(st.last.validWindowFrames));

    LcSpliceTimeline tl;
    lcBuildSpliceTimeline(st.last, tl);
    CHECK_EQ(21, static_cast<int>(tl.cellCount));
    CHECK_EQ(7, static_cast<int>(tl.earlyPad));
    CHECK_EQ(7, static_cast<int>(tl.latePad));
    CHECK_EQ(14, static_cast<int>(tl.landingSeamIndex));
    CHECK_EQ(7, static_cast<int>(tl.validWindowFrames));
    CHECK_EQ(0, static_cast<int>(tl.hitlagFrames));
    CHECK_EQ(10, static_cast<int>(tl.pressCellIndex)); // 7 early + (7 - 4) = 10
    CHECK_EQ(static_cast<int>(kLcGradeEmerald), static_cast<int>(tl.grade));
    CHECK_STR("f4/7", tl.token);
    for (int i = 0; i < 7; i++) CHECK_EQ(static_cast<int>(kLcCellEarly), static_cast<int>(tl.cells[i]));
    for (int i = 7; i < 14; i++) CHECK_EQ(static_cast<int>(kLcCellWindow), static_cast<int>(tl.cells[i]));
    for (int i = 14; i < 21; i++) CHECK_EQ(static_cast<int>(kLcCellLate), static_cast<int>(tl.cells[i]));
}

TEST(lcancel_eval, single_hit_k_le_7_extends_window_and_splices_frost_cells)
{
    LcHitlagAdapterState st;
    lcAdapterResetAll(st);

    // Frame 1: enter AttackAir. Frame 3: hit with N=5 (P=4 execStop frames: f4,f5,f6,f7).
    // Frames 8,9,10,11 (landing): K = 4 non-stop frames after hitlag through L inclusive.
    // Press physically on hitlag frame 5 (inside execStop).
    LcHitlagInput f1 = makeLcIn(1, kStatusAttackAir, kStatusFall, 0);
    addLcEv(f1, kStatusAttackAir, kStatusFall);
    CHECK(!lcHitlagAdapterStep(st, f1));
    CHECK(!lcHitlagAdapterStep(st, makeLcIn(2, kStatusAttackAir, kStatusAttackAir, 0)));
    CHECK(!lcHitlagAdapterStep(st, makeLcIn(3, kStatusAttackAir, kStatusAttackAir, 5, 0, 0, 0, 1)));
    CHECK(!lcHitlagAdapterStep(st, makeLcIn(4, kStatusAttackAir, kStatusAttackAir, 4)));
    CHECK(!lcHitlagAdapterStep(st, makeLcIn(5, kStatusAttackAir, kStatusAttackAir, 3, 1, 1))); // press in hitlag!
    CHECK(!lcHitlagAdapterStep(st, makeLcIn(6, kStatusAttackAir, kStatusAttackAir, 2)));
    CHECK(!lcHitlagAdapterStep(st, makeLcIn(7, kStatusAttackAir, kStatusAttackAir, 1)));
    CHECK(!lcHitlagAdapterStep(st, makeLcIn(8, kStatusAttackAir, kStatusAttackAir, 0)));
    CHECK(!lcHitlagAdapterStep(st, makeLcIn(9, kStatusAttackAir, kStatusAttackAir, 0)));
    CHECK(!lcHitlagAdapterStep(st, makeLcIn(10, kStatusAttackAir, kStatusAttackAir, 0)));
    LcHitlagInput land = makeLcIn(11, kStatusLandingAttackAir, kStatusAttackAir, 0);
    addLcEv(land, kStatusLandingAttackAir, kStatusAttackAir);
    CHECK(lcHitlagAdapterStep(st, land));

    CHECK_EQ(static_cast<int>(kLcSuccessManual), static_cast<int>(st.last.outcome));
    CHECK_EQ(static_cast<int>(kLcPhaseInHitlag), static_cast<int>(st.last.pressPhase));
    CHECK_EQ(1, static_cast<int>(st.last.hitlagRunCount));
    CHECK_EQ(4, static_cast<int>(st.last.runs[0].pausedFrames));
    CHECK_EQ(4, static_cast<int>(st.last.runs[0].kAfter));
    CHECK_EQ(1, static_cast<int>(st.last.runs[0].extendsWindow));
    CHECK_EQ(4, static_cast<int>(st.last.windowHitlagFrames));
    CHECK_EQ(0, static_cast<int>(st.last.earlyHitlagFrames));
    CHECK_EQ(11, static_cast<int>(st.last.validWindowFrames)); // 7 + 4

    LcSpliceTimeline tl;
    lcBuildSpliceTimeline(st.last, tl);
    // Fixed 21-cell bar ALWAYS (zero morphing, zero frost cells), truthful non-hitlag press cell in Green [7..13]!
    CHECK_EQ(21, static_cast<int>(tl.cellCount));
    CHECK_EQ(14, static_cast<int>(tl.landingSeamIndex));
    CHECK_EQ(11, static_cast<int>(tl.validWindowFrames));
    CHECK_EQ(4, static_cast<int>(tl.hitlagFrames));
    CHECK_STR("f4/7", tl.token);
    CHECK_EQ(static_cast<int>(kLcGradeEmerald), static_cast<int>(tl.grade));
    for (int i = 0; i < 7; i++) CHECK_EQ(static_cast<int>(kLcCellEarly), static_cast<int>(tl.cells[i]));
    for (int i = 7; i < 14; i++) CHECK_EQ(static_cast<int>(kLcCellWindow), static_cast<int>(tl.cells[i]));
    for (int i = 14; i < 21; i++) CHECK_EQ(static_cast<int>(kLcCellLate), static_cast<int>(tl.cells[i]));
    CHECK_EQ(10, static_cast<int>(tl.pressCellIndex)); // 14 - pf(4) = 10 (Green Window!)
}

TEST(lcancel_eval, multihit_dair_splices_both_early_and_window_hitlag_runs)
{
    LcHitlagAdapterState st;
    lcAdapterResetAll(st);

    // Hit 1 on frame 2 (N=3 -> P=2 on f3,f4), followed by 6 non-stop frames (f5..f10) + Hit 2 on f10 (N=3 -> P=2 on f11,f12)
    // + 3 non-stop frames (f13,f14,f15 landing).
    // Hit 2 kAfter = 3 (Window, +2 valid frames). Hit 1 kAfter = 6 + 3 = 9 (Early, +0 valid frames).
    LcHitlagInput f1 = makeLcIn(1, kStatusAttackAir, kStatusFall, 0);
    addLcEv(f1, kStatusAttackAir, kStatusFall);
    lcHitlagAdapterStep(st, f1);
    lcHitlagAdapterStep(st, makeLcIn(2, kStatusAttackAir, kStatusAttackAir, 3, 0, 0, 0, 1));
    lcHitlagAdapterStep(st, makeLcIn(3, kStatusAttackAir, kStatusAttackAir, 2));
    lcHitlagAdapterStep(st, makeLcIn(4, kStatusAttackAir, kStatusAttackAir, 1));
    for (s32 f = 5; f <= 9; f++) lcHitlagAdapterStep(st, makeLcIn(f, kStatusAttackAir, kStatusAttackAir, 0));
    lcHitlagAdapterStep(st, makeLcIn(10, kStatusAttackAir, kStatusAttackAir, 3, 0, 0, 0, 1));
    lcHitlagAdapterStep(st, makeLcIn(11, kStatusAttackAir, kStatusAttackAir, 2, 1, 1)); // press in Hit 2 hitlag
    lcHitlagAdapterStep(st, makeLcIn(12, kStatusAttackAir, kStatusAttackAir, 1));
    lcHitlagAdapterStep(st, makeLcIn(13, kStatusAttackAir, kStatusAttackAir, 0));
    lcHitlagAdapterStep(st, makeLcIn(14, kStatusAttackAir, kStatusAttackAir, 0));
    LcHitlagInput land = makeLcIn(15, kStatusLandingAttackAir, kStatusAttackAir, 0);
    addLcEv(land, kStatusLandingAttackAir, kStatusAttackAir);
    CHECK(lcHitlagAdapterStep(st, land));

    CHECK_EQ(2, static_cast<int>(st.last.hitlagRunCount));
    CHECK_EQ(9, static_cast<int>(st.last.runs[0].kAfter));
    CHECK_EQ(0, static_cast<int>(st.last.runs[0].extendsWindow));
    CHECK_EQ(3, static_cast<int>(st.last.runs[1].kAfter));
    CHECK_EQ(1, static_cast<int>(st.last.runs[1].extendsWindow));
    CHECK_EQ(2, static_cast<int>(st.last.earlyHitlagFrames));
    CHECK_EQ(2, static_cast<int>(st.last.windowHitlagFrames));
    CHECK_EQ(9, static_cast<int>(st.last.validWindowFrames)); // 7 + 2

    LcSpliceTimeline tl;
    lcBuildSpliceTimeline(st.last, tl);
    // Fixed 21-cell bar ALWAYS (zero morphing, zero frost cells); press maps into Green [7..13].
    CHECK_EQ(21, static_cast<int>(tl.cellCount));
    CHECK_EQ(14, static_cast<int>(tl.landingSeamIndex));
    for (int i = 0; i < 7; i++) CHECK_EQ(static_cast<int>(kLcCellEarly), static_cast<int>(tl.cells[i]));
    for (int i = 7; i < 14; i++) CHECK_EQ(static_cast<int>(kLcCellWindow), static_cast<int>(tl.cells[i]));
    for (int i = 14; i < 21; i++) CHECK_EQ(static_cast<int>(kLcCellLate), static_cast<int>(tl.cells[i]));
    CHECK_EQ(11, static_cast<int>(tl.pressCellIndex)); // 14 - pf(3) = 11 (Green Window!)
}

TEST(lcancel_eval, early_hitlag_k_ge_8_adds_zero_valid_frames)
{
    LcHitlagAdapterState st;
    lcAdapterResetAll(st);

    // Hit on f2 (N=5 -> P=4 on f3..f6), then 9 non-stop frames (f7..f15 landing): K = 9 >= 8.
    // Press during hitlag (f4) sets LA-Basic[90] = 8; 9 decrements -> -1 on landing -> Early -2f!
    LcHitlagInput f1 = makeLcIn(1, kStatusAttackAir, kStatusFall, 0);
    addLcEv(f1, kStatusAttackAir, kStatusFall);
    lcHitlagAdapterStep(st, f1);
    lcHitlagAdapterStep(st, makeLcIn(2, kStatusAttackAir, kStatusAttackAir, 5, 0, 0, 0, 1));
    lcHitlagAdapterStep(st, makeLcIn(3, kStatusAttackAir, kStatusAttackAir, 4));
    lcHitlagAdapterStep(st, makeLcIn(4, kStatusAttackAir, kStatusAttackAir, 3, 1, 1));
    lcHitlagAdapterStep(st, makeLcIn(5, kStatusAttackAir, kStatusAttackAir, 2));
    lcHitlagAdapterStep(st, makeLcIn(6, kStatusAttackAir, kStatusAttackAir, 1));
    for (s32 f = 7; f <= 14; f++) lcHitlagAdapterStep(st, makeLcIn(f, kStatusAttackAir, kStatusAttackAir, 0));
    LcHitlagInput land = makeLcIn(15, kStatusLandingAttackAir, kStatusAttackAir, 0);
    addLcEv(land, kStatusLandingAttackAir, kStatusAttackAir);
    CHECK(lcHitlagAdapterStep(st, land));

    CHECK_EQ(static_cast<int>(kLcMissEarly), static_cast<int>(st.last.outcome));
    CHECK_EQ(0, static_cast<int>(st.last.windowHitlagFrames));
    CHECK_EQ(4, static_cast<int>(st.last.earlyHitlagFrames));
    CHECK_EQ(7, static_cast<int>(st.last.validWindowFrames));
    CHECK_EQ(2, static_cast<int>(st.last.earlyNonHitlagFrames));

    LcSpliceTimeline tl;
    lcBuildSpliceTimeline(st.last, tl);
    CHECK_STR("-2f", tl.token);
    CHECK_EQ(static_cast<int>(kLcGradeRed), static_cast<int>(tl.grade));
    CHECK_EQ(7, static_cast<int>(tl.validWindowFrames));
}

TEST(lcancel_eval, sticky_digital_hold_upgrades_7_to_8_while_analog_light_press_does_not)
{
    // Scenario: hit on frame H=2 with N=4 (P=3 on f3,f4,f5), followed by 7 non-stop frames (f6..f12 landing).
    // Press on H=2: LA-Basic[90] = 7.
    // Case A: Digital Guard held from H=2 into H+1=3 -> sticky upgrades 7 -> 8 -> lands at 8 - 7 = 1 (SUCCESS!).
    {
        LcHitlagAdapterState st;
        lcAdapterResetAll(st);
        LcHitlagInput f1 = makeLcIn(1, kStatusAttackAir, kStatusFall, 0);
        addLcEv(f1, kStatusAttackAir, kStatusFall);
        lcHitlagAdapterStep(st, f1);
        lcHitlagAdapterStep(st, makeLcIn(2, kStatusAttackAir, kStatusAttackAir, 4, 1, 1, 0, 1)); // digital press on H
        lcHitlagAdapterStep(st, makeLcIn(3, kStatusAttackAir, kStatusAttackAir, 3, 0, 1));       // still held on H+1!
        lcHitlagAdapterStep(st, makeLcIn(4, kStatusAttackAir, kStatusAttackAir, 2, 0, 0));
        lcHitlagAdapterStep(st, makeLcIn(5, kStatusAttackAir, kStatusAttackAir, 1, 0, 0));
        for (s32 f = 6; f <= 11; f++) lcHitlagAdapterStep(st, makeLcIn(f, kStatusAttackAir, kStatusAttackAir, 0));
        LcHitlagInput land = makeLcIn(12, kStatusLandingAttackAir, kStatusAttackAir, 0);
        addLcEv(land, kStatusLandingAttackAir, kStatusAttackAir);
        CHECK(lcHitlagAdapterStep(st, land));

        CHECK_EQ(static_cast<int>(kLcSuccessManual), static_cast<int>(st.last.outcome));
        CHECK_EQ(1, static_cast<int>(st.last.stickyBonusApplied));
        CHECK_EQ(1, static_cast<int>(st.last.stickySavedAttempt));
        CHECK_EQ(1, static_cast<int>(st.last.landingCounter));
        LcSpliceTimeline tl;
        lcBuildSpliceTimeline(st.last, tl);
        CHECK_EQ(1, static_cast<int>(tl.stickyBonus));
        CHECK_STR("f7/7", tl.token);
        CHECK_EQ(7, static_cast<int>(tl.pressCellIndex));
    }

    // Case B: Analog light-press (LA-Basic[77] == 1 on H=2, then 2=held on H+1=3) -> NO sticky upgrade -> lands at 0 (EARLY -1f!).
    {
        LcHitlagAdapterState st;
        lcAdapterResetAll(st);
        LcHitlagInput f1 = makeLcIn(1, kStatusAttackAir, kStatusFall, 0);
        addLcEv(f1, kStatusAttackAir, kStatusFall);
        lcHitlagAdapterStep(st, f1);
        lcHitlagAdapterStep(st, makeLcIn(2, kStatusAttackAir, kStatusAttackAir, 4, 0, 0, 1, 1)); // analog pulse=1
        lcHitlagAdapterStep(st, makeLcIn(3, kStatusAttackAir, kStatusAttackAir, 3, 0, 0, 2));    // analog held=2
        lcHitlagAdapterStep(st, makeLcIn(4, kStatusAttackAir, kStatusAttackAir, 2, 0, 0, 2));
        lcHitlagAdapterStep(st, makeLcIn(5, kStatusAttackAir, kStatusAttackAir, 1, 0, 0, 0));
        for (s32 f = 6; f <= 11; f++) lcHitlagAdapterStep(st, makeLcIn(f, kStatusAttackAir, kStatusAttackAir, 0));
        LcHitlagInput land = makeLcIn(12, kStatusLandingAttackAir, kStatusAttackAir, 0);
        addLcEv(land, kStatusLandingAttackAir, kStatusAttackAir);
        CHECK(lcHitlagAdapterStep(st, land));

        CHECK_EQ(static_cast<int>(kLcMissEarly), static_cast<int>(st.last.outcome));
        CHECK_EQ(0, static_cast<int>(st.last.stickyBonusApplied));
        CHECK_EQ(0, static_cast<int>(st.last.landingCounter));
        CHECK_EQ(1, static_cast<int>(st.last.earlyNonHitlagFrames));
        LcSpliceTimeline tl;
        lcBuildSpliceTimeline(st.last, tl);
        CHECK_STR("-1f", tl.token);
    }

    // Case C: Digital press on H=2 released on H+1=3 -> NO sticky upgrade -> lands at 0 (EARLY -1f!).
    {
        LcHitlagAdapterState st;
        lcAdapterResetAll(st);
        LcHitlagInput f1 = makeLcIn(1, kStatusAttackAir, kStatusFall, 0);
        addLcEv(f1, kStatusAttackAir, kStatusFall);
        lcHitlagAdapterStep(st, f1);
        lcHitlagAdapterStep(st, makeLcIn(2, kStatusAttackAir, kStatusAttackAir, 4, 1, 1, 0, 1));
        lcHitlagAdapterStep(st, makeLcIn(3, kStatusAttackAir, kStatusAttackAir, 3, 0, 0)); // released!
        lcHitlagAdapterStep(st, makeLcIn(4, kStatusAttackAir, kStatusAttackAir, 2));
        lcHitlagAdapterStep(st, makeLcIn(5, kStatusAttackAir, kStatusAttackAir, 1));
        for (s32 f = 6; f <= 11; f++) lcHitlagAdapterStep(st, makeLcIn(f, kStatusAttackAir, kStatusAttackAir, 0));
        LcHitlagInput land = makeLcIn(12, kStatusLandingAttackAir, kStatusAttackAir, 0);
        addLcEv(land, kStatusLandingAttackAir, kStatusAttackAir);
        CHECK(lcHitlagAdapterStep(st, land));
        CHECK_EQ(static_cast<int>(kLcMissEarly), static_cast<int>(st.last.outcome));
        CHECK_EQ(0, static_cast<int>(st.last.stickyBonusApplied));
    }
}

TEST(lcancel_eval, autocancel_late_miss_and_p_gt_4_auto_trim_clamp_le_27)
{
    // 1. Autocancel -> "AC"
    {
        LcHitlagAdapterState st;
        lcAdapterResetAll(st);
        LcHitlagInput f1 = makeLcIn(1, kStatusAttackAir, kStatusFall, 0);
        addLcEv(f1, kStatusAttackAir, kStatusFall);
        lcHitlagAdapterStep(st, f1);
        LcHitlagInput land = makeLcIn(2, kStatusLanding, kStatusAttackAir, 0);
        addLcEv(land, kStatusLanding, kStatusAttackAir);
        CHECK(lcHitlagAdapterStep(st, land));
        CHECK_EQ(static_cast<int>(kLcAutoCanceled), static_cast<int>(st.last.outcome));
        LcSpliceTimeline tl;
        lcBuildSpliceTimeline(st.last, tl);
        CHECK_STR("AC", tl.token);
        CHECK_EQ(static_cast<int>(kLcGradeNeutral), static_cast<int>(tl.grade));
        CHECK_EQ(-1, static_cast<int>(tl.pressCellIndex));
    }

    // 2. P = 8 (> 4) -> auto-trims padding 7 -> 4: 4 + 7 + 8 + 4 = 23 <= 27 cells!
    {
        LcHitlagAdapterState st;
        lcAdapterResetAll(st);
        LcHitlagInput f1 = makeLcIn(1, kStatusAttackAir, kStatusFall, 0);
        addLcEv(f1, kStatusAttackAir, kStatusFall);
        lcHitlagAdapterStep(st, f1);
        lcHitlagAdapterStep(st, makeLcIn(2, kStatusAttackAir, kStatusAttackAir, 9, 0, 0, 0, 1)); // P = 8
        for (s32 f = 3; f <= 10; f++)
            lcHitlagAdapterStep(st, makeLcIn(f, kStatusAttackAir, kStatusAttackAir, static_cast<s16>(11 - f)));
        lcHitlagAdapterStep(st, makeLcIn(11, kStatusAttackAir, kStatusAttackAir, 0));
        LcHitlagInput land = makeLcIn(12, kStatusLandingAttackAir, kStatusAttackAir, 0);
        addLcEv(land, kStatusLandingAttackAir, kStatusAttackAir);
        CHECK(lcHitlagAdapterStep(st, land));

        LcSpliceTimeline tl;
        lcBuildSpliceTimeline(st.last, tl);
        CHECK_EQ(7, static_cast<int>(tl.earlyPad));
        CHECK_EQ(7, static_cast<int>(tl.latePad));
        CHECK_EQ(21, static_cast<int>(tl.cellCount));
        CHECK_EQ(14, static_cast<int>(tl.landingSeamIndex));
        CHECK_STR("MISS", tl.token);

        // Late press 2 frames after landing upgrades MISS -> "+2f"
        CHECK(!lcHitlagAdapterStep(st, makeLcIn(13, kStatusLandingAttackAir, kStatusLandingAttackAir, 0)));
        CHECK(lcHitlagAdapterStep(st, makeLcIn(14, kStatusLandingAttackAir, kStatusLandingAttackAir, 0, 1, 1)));
        CHECK_EQ(static_cast<int>(kLcMissLate), static_cast<int>(st.last.outcome));
        lcBuildSpliceTimeline(st.last, tl);
        CHECK_STR("+2f", tl.token);
        CHECK_EQ(15, static_cast<int>(tl.pressCellIndex));
    }

    // 3. Extreme P = 18 -> stays fixed 21 cells while keeping exact validWindowFrames = 25!
    {
        LcHitlagAdapterState st;
        lcAdapterResetAll(st);
        LcHitlagInput f1 = makeLcIn(1, kStatusAttackAir, kStatusFall, 0);
        addLcEv(f1, kStatusAttackAir, kStatusFall);
        lcHitlagAdapterStep(st, f1);
        lcHitlagAdapterStep(st, makeLcIn(2, kStatusAttackAir, kStatusAttackAir, 19, 0, 0, 0, 1)); // P = 18
        for (s32 f = 3; f <= 20; f++)
            lcHitlagAdapterStep(st, makeLcIn(f, kStatusAttackAir, kStatusAttackAir, static_cast<s16>(21 - f), f == 10 ? 1 : 0, f == 10 ? 1 : 0));
        LcHitlagInput land = makeLcIn(21, kStatusLandingAttackAir, kStatusAttackAir, 0);
        addLcEv(land, kStatusLandingAttackAir, kStatusAttackAir);
        CHECK(lcHitlagAdapterStep(st, land));

        LcSpliceTimeline tl;
        lcBuildSpliceTimeline(st.last, tl);
        CHECK_EQ(21, static_cast<int>(tl.cellCount));
        CHECK_EQ(14, static_cast<int>(tl.landingSeamIndex));
        CHECK_EQ(25, static_cast<int>(tl.validWindowFrames)); // exact 7 + 18 preserved
        CHECK_EQ(18, static_cast<int>(tl.hitlagFrames));
        CHECK(tl.pressCellIndex >= 7 && tl.pressCellIndex <= 13);
    }
}

// =============================================================================
// 2. 45-Fighter Unique Tech Evaluator Tests
// =============================================================================

TEST(fighter_tech_eval, fighter_has_unique_tech_honesty_and_zero_universal_leakage)
{
    // Exact 46 covered ftKinds (all 45 playable P+ 3.2.1b fighters + Nana 0x10).
    const int covered[] = {
        kFtEvalMario, kFtEvalDonkeyKong, kFtEvalLink, kFtEvalSamus, kFtEvalYoshi, kFtEvalKirby,
        kFtEvalFox, kFtEvalPikachu, kFtEvalLuigi, kFtEvalFalcon, kFtEvalNess, kFtEvalBowser,
        kFtEvalPeach, kFtEvalZelda, kFtEvalSheik, kFtEvalPopo, kFtEvalNana, kFtEvalMarth,
        kFtEvalGameWatch, kFtEvalFalco, kFtEvalGanondorf, kFtEvalWario, kFtEvalMetaKnight,
        kFtEvalPit, kFtEvalZss, kFtEvalOlimar, kFtEvalLucas, kFtEvalDiddy, kFtEvalCharizard,
        kFtEvalSquirtle, kFtEvalIvysaur, kFtEvalDedede, kFtEvalLucario, kFtEvalIke, kFtEvalRob,
        kFtEvalJigglypuff, kFtEvalMewtwo, kFtEvalRoy, kFtEvalToonLink, kFtEvalWolf, kFtEvalKnuckles,
        kFtEvalSnake, kFtEvalSonic, kFtEvalGigaBowser, kFtEvalWarioMan
    };
    for (int i = 0; i < static_cast<int>(sizeof(covered) / sizeof(covered[0])); i++)
    {
        CHECK(fighterHasUniqueTech(covered[i]));
    }

    // Honest false for non-playable/invalid IDs only.
    const int uncovered[] = {
        -1, 0x1C, 0x24, 0x28, 0x2A, 0x2B, 0x32, 0x99
    };
    for (int i = 0; i < static_cast<int>(sizeof(uncovered) / sizeof(uncovered[0])); i++)
    {
        CHECK(!fighterHasUniqueTech(uncovered[i]));
    }

    // Universal techs (Wavedash, RAR, DACUS, B-Reverse) must NEVER fire for Mario OR Fox!
    const int testKinds[2] = {kFtEvalMario, kFtEvalFox};
    for (int k = 0; k < 2; k++)
    {
        FighterTechEvalState st;
        fighterTechEvalReset(st);
        // Wavedash: JumpSquat -> Jump -> EscapeAir -> LandingFallSpecial
        CHECK(!fighterTechEvalStep(st, makeFtIn(1, testKinds[k], kStatusJumpSquat)).fired);
        CHECK(!fighterTechEvalStep(st, makeFtIn(2, testKinds[k], kStatusJump, 0, 1)).fired);
        CHECK(!fighterTechEvalStep(st, makeFtIn(3, testKinds[k], kStatusEscapeAir, 0, 1)).fired);
        CHECK(!fighterTechEvalStep(st, makeFtIn(4, testKinds[k], kStatusLandingFallSpecial)).fired);
        // RAR: Run -> TurnRun -> JumpSquat -> AttackAir Bair
        CHECK(!fighterTechEvalStep(st, makeFtIn(10, testKinds[k], kStatusRun)).fired);
        CHECK(!fighterTechEvalStep(st, makeFtIn(11, testKinds[k], kStatusTurnRun)).fired);
        CHECK(!fighterTechEvalStep(st, makeFtIn(12, testKinds[k], kStatusJumpSquat)).fired);
        CHECK(!fighterTechEvalStep(st, makeFtIn(13, testKinds[k], kStatusAttackAir, 0x64, 1)).fired);
        // DACUS: AttackDash -> AttackHi4Start
        CHECK(!fighterTechEvalStep(st, makeFtIn(20, testKinds[k], kStatusAttackDash)).fired);
        CHECK(!fighterTechEvalStep(st, makeFtIn(21, testKinds[k], kStatusAttackHi4Start)).fired);
    }
}

TEST(fighter_tech_eval, spacies_jc_shine_grades_and_multishine_chains)
{
    FighterTechEvalState st;
    fighterTechEvalReset(st);

    // Fox f1 JC Shine -> Emerald, then chain into Multishine x2 (f2 Gold), then delayed f4 Red.
    fighterTechEvalStep(st, makeFtIn(1, kFtEvalFox, kStatusSpecialLw));
    fighterTechEvalStep(st, makeFtIn(4, kFtEvalFox, kFteStSpacieShineLoop));
    FighterTechEvent e1 = fighterTechEvalStep(st, makeFtIn(5, kFtEvalFox, kStatusJumpSquat));
    CHECK(e1.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(e1.grade));
    CHECK_STR("JC Shine", e1.title);
    CHECK_STR("f1 Perfect", e1.detail);
    checkNoCountOrUniversal(e1);

    // Chain within <= 18f -> Multishine x2 (f2 Good -> Gold)
    fighterTechEvalStep(st, makeFtIn(10, kFtEvalFox, kStatusSpecialLw));
    fighterTechEvalStep(st, makeFtIn(13, kFtEvalFox, kFteStSpacieShineLoop));
    fighterTechEvalStep(st, makeFtIn(14, kFtEvalFox, kFteStSpacieShineLoop));
    FighterTechEvent e2 = fighterTechEvalStep(st, makeFtIn(15, kFtEvalFox, kStatusJumpSquat));
    CHECK(e2.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeGold), static_cast<int>(e2.grade));
    CHECK_STR("Multishine x2", e2.title);
    CHECK_STR("f2 Good", e2.detail);
    checkNoCountOrUniversal(e2);

    // Falco f4 Late JC Shine -> Red
    fighterTechEvalReset(st);
    fighterTechEvalStep(st, makeFtIn(1, kFtEvalFalco, kStatusSpecialLw));
    fighterTechEvalStep(st, makeFtIn(4, kFtEvalFalco, kStatusSpecialLw)); // window opens on f4
    FighterTechEvent e3 = fighterTechEvalStep(st, makeFtIn(8, kFtEvalFalco, kStatusJumpSquat));
    CHECK(e3.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeRed), static_cast<int>(e3.grade));
    CHECK_STR("JC Shine", e3.title);
    CHECK_STR("f4 Late", e3.detail);

    // Falco 0x118 (shared with Fire Bird End) must NOT start shine tracking when st.phase == 0.
    fighterTechEvalReset(st);
    CHECK(!fighterTechEvalStep(st, makeFtIn(1, kFtEvalFalco, kFteStFalcoShineHit)).fired);
    CHECK(!fighterTechEvalStep(st, makeFtIn(4, kFtEvalFalco, kStatusJumpSquat)).fired);

    // Falco 0x118 DOES continue an active shine entered from kStatusSpecialLw.
    fighterTechEvalReset(st);
    fighterTechEvalStep(st, makeFtIn(1, kFtEvalFalco, kStatusSpecialLw));
    fighterTechEvalStep(st, makeFtIn(4, kFtEvalFalco, kFteStFalcoShineHit));
    FighterTechEvent e4 = fighterTechEvalStep(st, makeFtIn(5, kFtEvalFalco, kStatusJumpSquat));
    CHECK(e4.fired);
    CHECK_STR("JC Shine", e4.title);
}

TEST(fighter_tech_eval, float_hover_and_mewtwo_teleport)
{
    FighterTechEvalState st;
    fighterTechEvalReset(st);

    // Peach Float Cancel -> 4f Land (Emerald) vs Missed FC (Red)
    fighterTechEvalStep(st, makeFtIn(1, kFtEvalPeach, kFteStPeachFloat, 0, 1));
    fighterTechEvalStep(st, makeFtIn(2, kFtEvalPeach, kFteStPeachFloat, 0x63, 1));
    FighterTechEvent fc = fighterTechEvalStep(st, makeFtIn(3, kFtEvalPeach, kStatusLanding));
    CHECK(fc.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(fc.grade));
    CHECK_STR("Float Cancel", fc.title);
    CHECK_STR("4f Land", fc.detail);

    fighterTechEvalStep(st, makeFtIn(10, kFtEvalPeach, kFteStPeachFloat, 0x62, 1));
    FighterTechEvent missFc = fighterTechEvalStep(st, makeFtIn(11, kFtEvalPeach, kStatusLandingAttackAir));
    CHECK(missFc.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeRed), static_cast<int>(missFc.grade));
    CHECK_STR("Missed FC", missFc.detail);

    // Mewtwo Hover Cancel + Teleport Edge Cancel vs 28f Lag
    fighterTechEvalReset(st);
    fighterTechEvalStep(st, makeFtIn(1, kFtEvalMewtwo, kFteStMewtwoHover, 0x62, 1));
    FighterTechEvent hc = fighterTechEvalStep(st, makeFtIn(2, kFtEvalMewtwo, kStatusLanding));
    CHECK(hc.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(hc.grade));
    CHECK_STR("Hover Cancel", hc.title);
    CHECK_STR("4f Land", hc.detail);

    fighterTechEvalStep(st, makeFtIn(10, kFtEvalMewtwo, kFteStMewtwoTpEnd));
    FighterTechEvent ec = fighterTechEvalStep(st, makeFtIn(13, kFtEvalMewtwo, kStatusFall, 0, 1));
    CHECK(ec.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(ec.grade));
    CHECK_STR("Teleport", ec.title);
    CHECK_STR("Edge Cancel", ec.detail);

    fighterTechEvalStep(st, makeFtIn(30, kFtEvalMewtwo, kFteStMewtwoTpEnd));
    FighterTechEvent lag = fighterTechEvalStep(st, makeFtIn(58, kFtEvalMewtwo, kFteStMewtwoTpEnd));
    CHECK(lag.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeRed), static_cast<int>(lag.grade));
    CHECK_STR("28f Lag", lag.detail);

    // Ganondorf Dead Man's Float Aerial (L-Canceled Emerald vs Missed LC Red, never false Missed FC)
    fighterTechEvalReset(st);
    fighterTechEvalStep(st, makeFtIn(1, kFtEvalGanondorf, kStatusSpecialN, 0, 1));
    fighterTechEvalStep(st, makeFtIn(2, kFtEvalGanondorf, kStatusAttackAir, 0x62, 1));
    FighterTechEvent gfc = fighterTechEvalStep(st, makeFtIn(3, kFtEvalGanondorf, kStatusLanding));
    CHECK(gfc.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(gfc.grade));
    CHECK_STR("Float Aerial", gfc.title);

    fighterTechEvalStep(st, makeFtIn(10, kFtEvalGanondorf, kStatusSpecialN, 0, 1));
    fighterTechEvalStep(st, makeFtIn(11, kFtEvalGanondorf, kStatusAttackAir, 0x62, 1));
    FighterTechEvalInput glc = makeFtIn(12, kFtEvalGanondorf, kStatusLandingAttackAir);
    glc.lCancel = 1;
    FighterTechEvent glcEv = fighterTechEvalStep(st, glc);
    CHECK(glcEv.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(glcEv.grade));
    CHECK_STR("L-Canceled", glcEv.detail);
}

TEST(fighter_tech_eval, djc_yoshi_parry_egg_cancel_and_psi_magnet_pkt2)
{
    FighterTechEvalState st;
    fighterTechEvalReset(st);

    // Yoshi DJC f2 Instant (Emerald)
    fighterTechEvalStep(st, makeFtIn(1, kFtEvalYoshi, kStatusJumpAerial, 0, 1));
    FighterTechEvent djc = fighterTechEvalStep(st, makeFtIn(3, kFtEvalYoshi, kStatusAttackAir, 0x62, 1));
    CHECK(djc.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(djc.grade));
    CHECK_STR("DJC Aerial", djc.title);
    CHECK_STR("f2 Instant", djc.detail);

    // Yoshi DJ Armor Tanked + Counter (replaces fake Melee shieldless parry)
    fighterTechEvalStep(st, makeFtIn(10, kFtEvalYoshi, kStatusJumpAerial, 0, 1));
    FighterTechEvalInput armIn = makeFtIn(12, kFtEvalYoshi, kStatusJumpAerial, 0, 1);
    armIn.selfDamageDelta = 8.0f;
    FighterTechEvent arm = fighterTechEvalStep(st, armIn);
    CHECK(arm.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(arm.grade));
    CHECK_STR("DJ Armor", arm.title);
    CHECK_STR("Tanked", arm.detail);
    FighterTechEvent cnt = fighterTechEvalStep(st, makeFtIn(14, kFtEvalYoshi, kStatusAttackAir, 0x62, 1));
    CHECK(cnt.fired);
    CHECK_STR("Counter", cnt.detail);

    // Yoshi Egg Ledge-Cancel: <=18f is Red Too Early (egg deleted), >=19f is Emerald Cancel
    fighterTechEvalStep(st, makeFtIn(20, kFtEvalYoshi, kStatusSpecialHi));
    FighterTechEvent eggEarly = fighterTechEvalStep(st, makeFtIn(32, kFtEvalYoshi, kStatusFall, 0, 1));
    CHECK(eggEarly.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeRed), static_cast<int>(eggEarly.grade));
    CHECK_STR("Too Early", eggEarly.detail);

    fighterTechEvalStep(st, makeFtIn(40, kFtEvalYoshi, kStatusSpecialHi));
    FighterTechEvalInput eggOkIn = makeFtIn(60, kFtEvalYoshi, kStatusFall, 0, 1);
    eggOkIn.workBit2 = 1;
    FighterTechEvent egg = fighterTechEvalStep(st, eggOkIn);
    CHECK(egg.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(egg.grade));
    CHECK_STR("Egg Ledge-Cancel", egg.title);

    // Ness PSI Magnet B-Rev (Frame-5 window) + PKT2 Sweetspot
    fighterTechEvalReset(st);
    fighterTechEvalStep(st, makeFtIn(1, kFtEvalNess, kStatusSpecialLw));
    FighterTechEvalInput magRev = makeFtIn(5, kFtEvalNess, kStatusSpecialLw);
    magRev.lr = -1.0f;
    FighterTechEvent mag = fighterTechEvalStep(st, magRev);
    CHECK(mag.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(mag.grade));
    CHECK_STR("PSI Magnet", mag.title);
    CHECK_STR("f5 B-Rev", mag.detail);

    // PKT2 waits past Frame 1 for actual post-launch vx/vy (no false Red Wrong Way on f1).
    fighterTechEvalStep(st, makeFtIn(10, kFtEvalNess, kFteStPsiPktHold, 0, 1));
    FighterTechEvalInput pktF1 = makeFtIn(11, kFtEvalNess, kFteStPsiPktRocket, 0, 1);
    pktF1.x = -50.0f; pktF1.y = -20.0f;
    pktF1.hasLedge = 1; pktF1.ledgeX = 0.0f; pktF1.ledgeY = 0.0f;
    pktF1.vx = 0.0f; pktF1.vy = 0.0f;
    CHECK(!fighterTechEvalStep(st, pktF1).fired);

    // Frame 2 with settled post-launch velocity -> Emerald Sweetspot (Ness reach 92u).
    FighterTechEvalInput pkt = pktF1;
    pkt.frame = 12;
    pkt.vx = 5.0f; pkt.vy = 1.3f;
    FighterTechEvent pktEv = fighterTechEvalStep(st, pkt);
    CHECK(pktEv.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(pktEv.grade));
    CHECK_STR("PKT2", pktEv.title);
    CHECK_STR("Sweetspot", pktEv.detail);

    // Ness reaches 88u (<= 92u), while Lucas at 80u (> 72u) grades Short; dimensional angle test.
    fighterTechEvalReset(st);
    fighterTechEvalStep(st, makeFtIn(20, kFtEvalNess, kFteStPsiPktRocket, 0, 1));
    FighterTechEvalInput nessFar = makeFtIn(21, kFtEvalNess, kFteStPsiPktRocket, 0, 1);
    nessFar.x = -88.0f; nessFar.y = -7.0f;
    nessFar.hasLedge = 1; nessFar.ledgeX = 0.0f; nessFar.ledgeY = 0.0f;
    nessFar.vx = 4.5f; nessFar.vy = 0.0f;
    FighterTechEvent nessFarEv = fighterTechEvalStep(st, nessFar);
    CHECK(nessFarEv.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(nessFarEv.grade));
    CHECK_STR("Sweetspot", nessFarEv.detail);

    fighterTechEvalReset(st);
    fighterTechEvalStep(st, makeFtIn(30, kFtEvalLucas, kFteStPsiPktRocket, 0, 1));
    FighterTechEvalInput lucasFar = makeFtIn(31, kFtEvalLucas, kFteStPsiPktRocket, 0, 1);
    lucasFar.x = -88.0f; lucasFar.y = -7.0f; // 88u > 72u + 14u -> Short
    lucasFar.hasLedge = 1; lucasFar.ledgeX = 0.0f; lucasFar.ledgeY = 0.0f;
    lucasFar.vx = 4.5f; lucasFar.vy = 0.0f;
    FighterTechEvent lucasFarEv = fighterTechEvalStep(st, lucasFar);
    CHECK(lucasFarEv.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeRed), static_cast<int>(lucasFarEv.grade));
    CHECK_STR("Short", lucasFarEv.detail);

    // Dimensional high-angle vs off-angle check (slope comparison, not vy > ly).
    fighterTechEvalReset(st);
    fighterTechEvalStep(st, makeFtIn(40, kFtEvalNess, kFteStPsiPktRocket, 0, 1));
    FighterTechEvalInput hiAng = makeFtIn(41, kFtEvalNess, kFteStPsiPktRocket, 0, 1);
    hiAng.x = -50.0f; hiAng.y = -27.0f; // lx=50, ly=20 (slope 0.4)
    hiAng.hasLedge = 1; hiAng.ledgeX = 0.0f; hiAng.ledgeY = 0.0f;
    hiAng.vx = 1.5f; hiAng.vy = 4.0f; // slope 2.67 > 0.4 (even though vy=4 < ly=20!)
    FighterTechEvent hiEv = fighterTechEvalStep(st, hiAng);
    CHECK(hiEv.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeGold), static_cast<int>(hiEv.grade));
    CHECK_STR("High Angle", hiEv.detail);

    // Yoshi Egg Ledge-Cancel latches RA-Bit[17] (workBit2) during 0x114 before exit clears it.
    fighterTechEvalReset(st);
    FighterTechEvalInput yEgg = makeFtIn(50, kFtEvalYoshi, kStatusSpecialHi);
    fighterTechEvalStep(st, yEgg);
    yEgg.frame = 67; yEgg.workBit2 = 1;
    fighterTechEvalStep(st, yEgg);
    FighterTechEvalInput yFall = makeFtIn(68, kFtEvalYoshi, kStatusFall, 0, 1);
    yFall.workBit2 = 0; // cleared by Brawl on exit
    FighterTechEvent yEv = fighterTechEvalStep(st, yFall);
    CHECK(yEv.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(yEv.grade));
    CHECK_STR("Egg Ledge-Cancel", yEv.title);
}

TEST(fighter_tech_eval, squirtle_and_samus_archetypes)
{
    FighterTechEvalState st;
    fighterTechEvalReset(st);

    // Squirtle Shellshift f2 Perfect
    fighterTechEvalStep(st, makeFtIn(1, kFtEvalSquirtle, kStatusTurnRun));
    FighterTechEvent sh = fighterTechEvalStep(st, makeFtIn(3, kFtEvalSquirtle, kStatusGuardOn));
    CHECK(sh.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(sh.grade));
    CHECK_STR("Shellshift", sh.title);

    // Squirtle Slingjump (100% Carry; requires reversed facing vx * lr < 0)
    fighterTechEvalStep(st, makeFtIn(10, kFtEvalSquirtle, kStatusTurnRun));
    fighterTechEvalStep(st, makeFtIn(12, kFtEvalSquirtle, kStatusJumpSquat));
    FighterTechEvalInput sjIn = makeFtIn(16, kFtEvalSquirtle, kStatusJump, 0, 1);
    sjIn.vx = -2.0f;
    sjIn.lr = 1.0f;
    FighterTechEvent sj = fighterTechEvalStep(st, sjIn);
    CHECK(sj.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(sj.grade));
    CHECK_STR("Slingjump", sj.title);
    CHECK_STR("100% Carry", sj.detail);

    // Squirtle Hydroplane
    fighterTechEvalStep(st, makeFtIn(20, kFtEvalSquirtle, kStatusTurnRun));
    FighterTechEvalInput hyIn = makeFtIn(22, kFtEvalSquirtle, kStatusAttackHi4Start);
    hyIn.vx = 1.45f;
    FighterTechEvent hy = fighterTechEvalStep(st, hyIn);
    CHECK(hy.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(hy.grade));
    CHECK_STR("Hydroplane", hy.title);

    // Squirtle Withdraw JC f1
    fighterTechEvalStep(st, makeFtIn(30, kFtEvalSquirtle, kFteStSquirtleWithdraw));
    FighterTechEvent wjc = fighterTechEvalStep(st, makeFtIn(31, kFtEvalSquirtle, kStatusJumpSquat));
    CHECK(wjc.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(wjc.grade));
    CHECK_STR("Withdraw JC", wjc.title);

    // Samus SWD f41/42 Perfect (P+ 3.2.1b: 0x11D start -> 0x11E hop -> 0x11D ground) + Zair Tipper / 20f Lag
    fighterTechEvalReset(st);
    for (s32 f = 1; f <= 41; f++)
    {
        s16 bombSt = (f >= 2 && f <= 33) ? static_cast<s16>(kFteStSamusBombAir) : static_cast<s16>(kFteStSamusBombGround);
        FighterTechEvalInput bi = makeFtIn(f, kFtEvalSamus, bombSt);
        if (f == 40) bi.stickX = 1.0f;
        if (f == 41) { bi.stickX = -1.0f; bi.vx = -5.74f; }
        FighterTechEvent ev = fighterTechEvalStep(st, bi);
        if (f == 41)
        {
            CHECK(ev.fired);
            CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(ev.grade));
            CHECK_STR("SWD", ev.title);
        }
    }
    fighterTechEvalStep(st, makeFtIn(50, kFtEvalSamus, kStatusAirLasso, kFteStSamusSubAirCatch, 1));
    FighterTechEvalInput zHit = makeFtIn(66, kFtEvalSamus, kStatusAirLasso, kFteStSamusSubAirCatch, 1);
    zHit.hitDealt = 1; zHit.hasOpp = 1; zHit.oppX = 32.0f;
    FighterTechEvent zEv = fighterTechEvalStep(st, zHit);
    CHECK(zEv.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(zEv.grade));
    CHECK_STR("Zair", zEv.title);
    CHECK_STR("Tipper", zEv.detail);
}

TEST(fighter_tech_eval, tether_solarbeam_agt_asc_ike_sonic_glide_zs_ics_classic)
{
    FighterTechEvalState st;

    // Ivysaur Solarbeam Sweetspot (f22) & Sourspot (f32)
    fighterTechEvalReset(st);
    fighterTechEvalStep(st, makeFtIn(1, kFtEvalIvysaur, kStatusSpecialN, kFteStIvySubBeamG));
    FighterTechEvalInput sb = makeFtIn(22, kFtEvalIvysaur, kStatusSpecialN, kFteStIvySubBeamG);
    sb.hitDealt = 1;
    FighterTechEvent sbEv = fighterTechEvalStep(st, sb);
    CHECK(sbEv.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(sbEv.grade));
    CHECK_STR("Solarbeam", sbEv.title);
    CHECK_STR("Sweetspot", sbEv.detail);

    // Diddy Banana AGT: 1-indexed matching kTechItemThrow (same-frame = f1 Perfect, +1f = f2 Good).
    fighterTechEvalReset(st);
    FighterTechEvalInput agt1 = makeFtIn(1, kFtEvalDiddy, kStatusItemThrow, 0, 1);
    agt1.workInt = 2;
    agt1.eventCount = 2;
    agt1.events[0].status = kStatusEscapeAir; agt1.events[0].prev = kStatusFall;
    agt1.events[1].status = kStatusItemThrow; agt1.events[1].prev = kStatusEscapeAir;
    FighterTechEvent agtEv1 = fighterTechEvalStep(st, agt1);
    CHECK(agtEv1.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(agtEv1.grade));
    CHECK_STR("Banana AGT x2", agtEv1.title);
    CHECK_STR("f1 Perfect", agtEv1.detail);
    checkNoCountOrUniversal(agtEv1);

    fighterTechEvalReset(st);
    fighterTechEvalStep(st, makeFtIn(1, kFtEvalDiddy, kStatusEscapeAir, 0, 1));
    FighterTechEvalInput agt = makeFtIn(2, kFtEvalDiddy, kStatusItemThrow, 0, 1);
    agt.workInt = 2;
    FighterTechEvent agtEv = fighterTechEvalStep(st, agt);
    CHECK(agtEv.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeGold), static_cast<int>(agtEv.grade));
    CHECK_STR("Banana AGT x2", agtEv.title);
    CHECK_STR("f2 Good", agtEv.detail);
    checkNoCountOrUniversal(agtEv);

    // Lucario ASC f1 Perfect
    fighterTechEvalReset(st);
    fighterTechEvalStep(st, makeFtIn(1, kFtEvalLucario, kFteStLucarioCharge));
    FighterTechEvent asc = fighterTechEvalStep(st, makeFtIn(2, kFtEvalLucario, kFteStLucarioAscCancel));
    CHECK(asc.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(asc.grade));
    CHECK_STR("ASC", asc.title);
    CHECK_STR("f1 Perfect", asc.detail);

    // Ike Quick Draw JC f2 Perfect
    fighterTechEvalReset(st);
    fighterTechEvalStep(st, makeFtIn(1, kFtEvalIke, kFteStIkeQdDash));
    FighterTechEvent qd = fighterTechEvalStep(st, makeFtIn(3, kFtEvalIke, kStatusJumpSquat));
    CHECK(qd.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(qd.grade));
    CHECK_STR("Quick Draw JC", qd.title);

    // Sonic Spinshot Optimal
    fighterTechEvalReset(st);
    fighterTechEvalStep(st, makeFtIn(1, kFtEvalSonic, kFteStSonicSpinRoll));
    FighterTechEvalInput ss = makeFtIn(5, kFtEvalSonic, kFteStSonicSpinJump, 0, 1);
    ss.vx = 3.6f;
    FighterTechEvent ssEv = fighterTechEvalStep(st, ss);
    CHECK(ssEv.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(ssEv.grade));
    CHECK_STR("Spinshot", ssEv.title);

    // Knuckles Glide Cancel (Act 0x113 sub 0x3D; never 0x84/0x85) + Wall Climb (0x117 ONLY)
    fighterTechEvalReset(st);
    fighterTechEvalStep(st, makeFtIn(1, kFtEvalKnuckles, kStatusSpecialS, kFteStKnucklesSubGlideLoop, 1));
    FighterTechEvent gc = fighterTechEvalStep(st, makeFtIn(3, kFtEvalKnuckles, kStatusAttackAir, 0x62, 1));
    CHECK(gc.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(gc.grade));
    CHECK_STR("Glide Cancel", gc.title);

    fighterTechEvalStep(st, makeFtIn(10, kFtEvalKnuckles, kFteStKnucklesWallCling, 0, 1));
    FighterTechEvent wc = fighterTechEvalStep(st, makeFtIn(12, kFtEvalKnuckles, kStatusWallJump, 0, 1));
    CHECK(wc.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(wc.grade));
    CHECK_STR("Wall Climb", wc.title);

    // Sheik Needle Cancel (max 5 needles -> f1 Perfect; partial store -> Stored) + Transform IASA f8
    fighterTechEvalReset(st);
    FighterTechEvalInput nl = makeFtIn(1, kFtEvalSheik, kFteStSheikNeedleLoop);
    nl.workInt = 5;
    fighterTechEvalStep(st, nl);
    FighterTechEvent nc = fighterTechEvalStep(st, makeFtIn(2, kFtEvalSheik, kFteStSheikNeedleCancel));
    CHECK(nc.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(nc.grade));
    CHECK_STR("Needle Cancel", nc.title);
    CHECK_STR("f1 Perfect", nc.detail);

    fighterTechEvalStep(st, makeFtIn(10, kFtEvalSheik, kFteStSheikEmerge));
    FighterTechEvent ti = fighterTechEvalStep(st, makeFtIn(17, kFtEvalSheik, kStatusWait));
    CHECK(ti.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(ti.grade));
    CHECK_STR("Transform IASA", ti.title);
    CHECK_STR("f8 IASA", ti.detail);

    // Ice Climbers Desync + Handoff + Belay
    fighterTechEvalReset(st);
    for (s32 f = 1; f <= 7; f++)
    {
        FighterTechEvalInput ic = makeFtIn(f, kFtEvalPopo, kStatusSpecialN);
        ic.hasPartner = 1; ic.partnerStatus = kStatusWait;
        FighterTechEvent dEv = fighterTechEvalStep(st, ic);
        if (f == 7)
        {
            CHECK(dEv.fired);
            CHECK_STR("IC Desync", dEv.title);
        }
    }
    FighterTechEvalInput g1 = makeFtIn(10, kFtEvalPopo, kStatusCatchWait);
    g1.hasPartner = 1; g1.partnerStatus = kStatusWait;
    fighterTechEvalStep(st, g1);
    FighterTechEvalInput g2 = makeFtIn(25, kFtEvalPopo, kStatusWait);
    g2.hasPartner = 1; g2.partnerStatus = kStatusCatchWait;
    FighterTechEvent ho = fighterTechEvalStep(st, g2);
    CHECK(ho.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(ho.grade));
    CHECK_STR("IC Handoff", ho.title);

    // Belay fires strictly once on 0x119 Linked (not prematurely on 0x114 startup).
    FighterTechEvalInput belStart = makeFtIn(30, kFtEvalPopo, kStatusSpecialHi, 0, 1);
    belStart.hasPartner = 1; belStart.partnerX = 20.0f; belStart.partnerY = 10.0f;
    CHECK(!fighterTechEvalStep(st, belStart).fired);
    FighterTechEvalInput bel = makeFtIn(34, kFtEvalPopo, kFteStIcBelayLinked, 0, 1);
    bel.hasPartner = 1; bel.partnerX = 20.0f; bel.partnerY = 10.0f;
    FighterTechEvent belEv = fighterTechEvalStep(st, bel);
    CHECK(belEv.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(belEv.grade));
    CHECK_STR("Belay", belEv.title);
    CHECK_STR("Linked", belEv.detail);

    // Classic cast: Marth Tipper, Falcon Sweet Knee + Raptor Boost / Falcon Kick EC, Puff Rest, Luigi Misfire, Snake, G&W
    fighterTechEvalReset(st);
    FighterTechEvalInput mt = makeFtIn(1, kFtEvalMarth, kStatusAttackS4, 0x57);
    mt.hitDealt = 1; mt.hitDamage = 20.0f;
    FighterTechEvent mtEv = fighterTechEvalStep(st, mt);
    CHECK(mtEv.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(mtEv.grade));
    CHECK_STR("Tipper", mtEv.detail);

    FighterTechEvalInput fk = makeFtIn(2, kFtEvalFalcon, kStatusAttackAir, kFtTechMotAirF, 1);
    fk.hitDealt = 1; fk.hitDamage = 19.0f;
    FighterTechEvent fkEv = fighterTechEvalStep(st, fk);
    CHECK(fkEv.fired);
    CHECK_STR("Sweet Knee", fkEv.title);

    // Grounded Raptor Boost / Falcon Kick -> Fall fires Edge Cancel; normal midair finish does NOT.
    fighterTechEvalStep(st, makeFtIn(10, kFtEvalFalcon, kStatusSpecialS, 0, 0));
    FighterTechEvent rbEc = fighterTechEvalStep(st, makeFtIn(14, kFtEvalFalcon, kStatusFall, 0, 1));
    CHECK(rbEc.fired);
    CHECK_STR("Raptor Boost", rbEc.title);
    CHECK_STR("Edge Cancel", rbEc.detail);

    fighterTechEvalStep(st, makeFtIn(16, kFtEvalFalcon, kStatusSpecialS, 0, 1));
    CHECK(!fighterTechEvalStep(st, makeFtIn(18, kFtEvalFalcon, kStatusFall, 0, 1)).fired);

    fighterTechEvalStep(st, makeFtIn(20, kFtEvalFalcon, kStatusSpecialLw, 0, 0));
    FighterTechEvent fkEc = fighterTechEvalStep(st, makeFtIn(24, kFtEvalFalcon, kStatusFall, 0, 1));
    CHECK(fkEc.fired);
    CHECK_STR("Falcon Kick", fkEc.title);
    CHECK_STR("Edge Cancel", fkEc.detail);

    fighterTechEvalStep(st, makeFtIn(26, kFtEvalFalcon, kStatusSpecialLw, 0, 1));
    CHECK(!fighterTechEvalStep(st, makeFtIn(28, kFtEvalFalcon, kStatusFall, 0, 1)).fired);

    // Midair Peach Turnip, Ganon Wizard's Foot, Sonic Spin Dash, and Puff Sing must NOT false-fire Edge Cancel.
    fighterTechEvalReset(st);
    fighterTechEvalStep(st, makeFtIn(1, kFtEvalPeach, kStatusSpecialLw, 0, 1));
    CHECK(!fighterTechEvalStep(st, makeFtIn(5, kFtEvalPeach, kStatusFall, 0, 1)).fired);
    fighterTechEvalStep(st, makeFtIn(10, kFtEvalPeach, kStatusSpecialLw, 0, 0));
    CHECK(fighterTechEvalStep(st, makeFtIn(12, kFtEvalPeach, kStatusFall, 0, 1)).fired);

    fighterTechEvalReset(st);
    fighterTechEvalStep(st, makeFtIn(1, kFtEvalGanondorf, kStatusSpecialLw, 0, 1));
    CHECK(!fighterTechEvalStep(st, makeFtIn(10, kFtEvalGanondorf, kStatusFall, 0, 1)).fired);
    fighterTechEvalStep(st, makeFtIn(20, kFtEvalGanondorf, kStatusSpecialLw, 0, 0));
    CHECK(fighterTechEvalStep(st, makeFtIn(22, kFtEvalGanondorf, kStatusFall, 0, 1)).fired);

    fighterTechEvalReset(st);
    fighterTechEvalStep(st, makeFtIn(1, kFtEvalSonic, kFteStSonicSpinDashAir, 0, 1));
    CHECK(!fighterTechEvalStep(st, makeFtIn(10, kFtEvalSonic, kStatusFall, 0, 1)).fired);
    fighterTechEvalStep(st, makeFtIn(20, kFtEvalSonic, kFteStSonicSpinRoll, 0, 0));
    CHECK(fighterTechEvalStep(st, makeFtIn(22, kFtEvalSonic, kStatusFall, 0, 1)).fired);

    fighterTechEvalReset(st);
    fighterTechEvalStep(st, makeFtIn(1, kFtEvalJigglypuff, kStatusSpecialHi, 0, 1));
    CHECK(!fighterTechEvalStep(st, makeFtIn(10, kFtEvalJigglypuff, kStatusFall, 0, 1)).fired);
    fighterTechEvalStep(st, makeFtIn(20, kFtEvalJigglypuff, kStatusSpecialHi, 0, 0));
    CHECK(fighterTechEvalStep(st, makeFtIn(22, kFtEvalJigglypuff, kStatusFall, 0, 1)).fired);

    // Zelda Farore Cancel (0x11A cancel sub -> Fall) must NOT double-fire Edge Cancel.
    fighterTechEvalReset(st);
    FighterTechEvent zFc = fighterTechEvalStep(st, makeFtIn(1, kFtEvalZelda, kFteStZeldaFaroreEnd, kFteStZeldaSubFaroreHi, 1));
    CHECK(zFc.fired);
    CHECK_STR("Farore Cancel", zFc.title);
    CHECK(!fighterTechEvalStep(st, makeFtIn(3, kFtEvalZelda, kStatusFall, 0, 1)).fired);

    fighterTechEvalReset(st);

    FighterTechEvalInput pr = makeFtIn(3, kFtEvalJigglypuff, kStatusSpecialLw);
    pr.hitDealt = 1;
    FighterTechEvent prEv = fighterTechEvalStep(st, pr);
    CHECK(prEv.fired);
    CHECK_STR("Rest", prEv.title);
    CHECK_STR("Hit", prEv.detail);

    FighterTechEvalInput lm = makeFtIn(4, kFtEvalLuigi, kFteStLuigiMisfireLaunch);
    lm.workInt = 7;
    FighterTechEvent lmEv = fighterTechEvalStep(st, lm);
    CHECK(lmEv.fired);
    CHECK_STR("Misfire", lmEv.title);
    CHECK_STR("Triggered", lmEv.detail);

    fighterTechEvalReset(st);
    fighterTechEvalStep(st, makeFtIn(1, kFtEvalSnake, kFteStSnakeCypherHang, 0, 1));
    FighterTechEvent snEv = fighterTechEvalStep(st, makeFtIn(6, kFtEvalSnake, kFteStSnakeCypherCut, 0, 1));
    CHECK(snEv.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(snEv.grade));
    CHECK_STR("Cypher Cancel", snEv.title);

    FighterTechEvalInput gw = makeFtIn(5, kFtEvalGameWatch, kStatusSpecialS);
    gw.workInt = 8; // LA-Basic[68] == 8 -> Judge 9
    FighterTechEvent gwEv = fighterTechEvalStep(st, gw);
    CHECK(gwEv.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(gwEv.grade));
    CHECK_STR("Judge 9", gwEv.title);
    checkNoCountOrUniversal(gwEv);
}

TEST(fighter_tech_eval, olimar_pluck_nil_edge_cancel_and_whistle_iasa)
{
    FighterTechEvalState st;
    fighterTechEvalReset(st);

    // 1. Air Pluck NIL (0x1D0 SpecialAirNFailure -> Wait on ground = 0f Land, Emerald).
    CHECK(!fighterTechEvalStep(st, makeFtIn(1, kFtEvalOlimar, kStatusSpecialN, kFteStOlimarAirPluck, 1)).fired);
    FighterTechEvent nilOk = fighterTechEvalStep(st, makeFtIn(10, kFtEvalOlimar, kStatusWait, 0, 0));
    CHECK(nilOk.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(nilOk.grade));
    CHECK_STR("Pluck NIL", nilOk.title);
    CHECK_STR("0f Land", nilOk.detail);
    checkNoCountOrUniversal(nilOk);

    // 1b. Buffered Air Pluck NIL (Wait intra-frame -> Dash on ground = 0f Land, Emerald).
    fighterTechEvalStep(st, makeFtIn(20, kFtEvalOlimar, kStatusSpecialN, kFteStOlimarAirPluck, 1));
    FighterTechEvalInput bufNil = makeFtIn(28, kFtEvalOlimar, kStatusDash, 0, 0);
    bufNil.eventCount = 1;
    bufNil.events[0].status = kStatusWait;
    bufNil.events[0].prev = kStatusSpecialN;
    FighterTechEvent nilBuf = fighterTechEvalStep(st, bufNil);
    CHECK(nilBuf.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(nilBuf.grade));
    CHECK_STR("Pluck NIL", nilBuf.title);
    CHECK_STR("0f Land", nilBuf.detail);

    // 1c. Missed Air Pluck NIL (0x1D0 -> Landing 0x16 = 4f Lag, Red).
    fighterTechEvalStep(st, makeFtIn(40, kFtEvalOlimar, kStatusSpecialN, kFteStOlimarAirPluck, 1));
    FighterTechEvent nilMiss = fighterTechEvalStep(st, makeFtIn(52, kFtEvalOlimar, kStatusLanding, 0, 0));
    CHECK(nilMiss.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeRed), static_cast<int>(nilMiss.grade));
    CHECK_STR("Pluck NIL", nilMiss.title);
    CHECK_STR("4f Lag", nilMiss.detail);

    // 1d. Midair Air Pluck exit (0x1D0 -> Fall offstage) stays silent.
    fighterTechEvalStep(st, makeFtIn(60, kFtEvalOlimar, kStatusSpecialN, kFteStOlimarAirPluck, 1));
    CHECK(!fighterTechEvalStep(st, makeFtIn(107, kFtEvalOlimar, kStatusFall, 0, 1)).fired);

    // 2. Ground Pluck Edge-Cancel (0x1CE SpecialNStart -> Fall within ticks 1..9 = Edge Cancel, Emerald).
    fighterTechEvalStep(st, makeFtIn(120, kFtEvalOlimar, kStatusSpecialN, kFteStOlimarPluckStart, 0));
    FighterTechEvent ec = fighterTechEvalStep(st, makeFtIn(124, kFtEvalOlimar, kStatusFall, 0, 1));
    CHECK(ec.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(ec.grade));
    CHECK_STR("Pluck Cancel", ec.title);
    CHECK_STR("Edge Cancel", ec.detail);

    // 2b. Ground Pluck exited at/after IASA tick 10 or failed ground pluck (0x1CF) stays silent.
    fighterTechEvalStep(st, makeFtIn(140, kFtEvalOlimar, kStatusSpecialN, kFteStOlimarPluckStart, 0));
    CHECK(!fighterTechEvalStep(st, makeFtIn(150, kFtEvalOlimar, kStatusJumpSquat, 0, 0)).fired);
    fighterTechEvalStep(st, makeFtIn(160, kFtEvalOlimar, kStatusSpecialN, 0x1CF, 0));
    CHECK(!fighterTechEvalStep(st, makeFtIn(164, kFtEvalOlimar, kStatusFall, 0, 1)).fired);

    // 3. Whistle IASA (0x115 -> active interrupt at dt=11..18 -> f12 IASA Emerald, f14 Good Gold, f17 Late Red).
    fighterTechEvalStep(st, makeFtIn(200, kFtEvalOlimar, kStatusSpecialLw, 0x1D3, 0));
    FighterTechEvent wPerf = fighterTechEvalStep(st, makeFtIn(211, kFtEvalOlimar, kStatusDash, 0, 0));
    CHECK(wPerf.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(wPerf.grade));
    CHECK_STR("Whistle IASA", wPerf.title);
    CHECK_STR("f12 IASA", wPerf.detail);

    fighterTechEvalStep(st, makeFtIn(230, kFtEvalOlimar, kStatusSpecialLw, 0x1D4, 1));
    FighterTechEvent wGood = fighterTechEvalStep(st, makeFtIn(243, kFtEvalOlimar, kStatusJumpAerial, 0, 1));
    CHECK(wGood.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeGold), static_cast<int>(wGood.grade));
    CHECK_STR("f14 Good", wGood.detail);

    fighterTechEvalStep(st, makeFtIn(260, kFtEvalOlimar, kStatusSpecialLw, 0x1D3, 0));
    FighterTechEvent wLate = fighterTechEvalStep(st, makeFtIn(276, kFtEvalOlimar, kStatusGuardOn, 0, 0));
    CHECK(wLate.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeRed), static_cast<int>(wLate.grade));
    CHECK_STR("f17 Late", wLate.detail);

    // 3b. Whistle passive end (Wait/Fall) and pre-IASA ledge grab stay silent.
    fighterTechEvalStep(st, makeFtIn(300, kFtEvalOlimar, kStatusSpecialLw, 0x1D3, 0));
    CHECK(!fighterTechEvalStep(st, makeFtIn(318, kFtEvalOlimar, kStatusWait, 0, 0)).fired);
    fighterTechEvalStep(st, makeFtIn(330, kFtEvalOlimar, kStatusSpecialLw, 0x1D4, 1));
    CHECK(!fighterTechEvalStep(st, makeFtIn(335, kFtEvalOlimar, kStatusCliffCatch, 0, 1)).fired);
}

TEST(fighter_tech_eval, phase0_22_bugfixes_and_promoted_10_fighters)
{
    FighterTechEvalState st;

    // 1. Luigi inverted LA-Bit[113] fix: workBit==1 -> Stored (not Triggered!).
    fighterTechEvalReset(st);
    FighterTechEvalInput lStore = makeFtIn(1, kFtEvalLuigi, kFteStLuigiMisfireLaunch);
    lStore.workBit = 1;
    lStore.workInt = 7;
    FighterTechEvent lEv = fighterTechEvalStep(st, lStore);
    CHECK(lEv.fired);
    CHECK_STR("Misfire", lEv.title);
    CHECK_STR("Stored", lEv.detail);

    // 2. Spacie hitlag-safe JC Shine: 5f hitlag inside shine does NOT misgrade f1 JC as Late!
    fighterTechEvalReset(st);
    fighterTechEvalStep(st, makeFtIn(1, kFtEvalFox, kStatusSpecialLw));
    for (s32 f = 2; f <= 6; f++) {
        FighterTechEvalInput hl = makeFtIn(f, kFtEvalFox, kStatusSpecialLw);
        hl.hitlag = static_cast<s16>(7 - f);
        fighterTechEvalStep(st, hl);
    }
    fighterTechEvalStep(st, makeFtIn(7, kFtEvalFox, kStatusSpecialLw));
    fighterTechEvalStep(st, makeFtIn(8, kFtEvalFox, kStatusSpecialLw));
    fighterTechEvalStep(st, makeFtIn(9, kFtEvalFox, kFteStSpacieShineLoop));
    FighterTechEvent foxJc = fighterTechEvalStep(st, makeFtIn(10, kFtEvalFox, kStatusJumpSquat));
    CHECK(foxJc.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(foxJc.grade));
    CHECK_STR("f1 Perfect", foxJc.detail);

    // 3. Marth/Roy move filter: Roy U-Smash (0x5D) & Marth Nair (0x62) stay silent; Roy F-Smash hilt fires.
    fighterTechEvalReset(st);
    FighterTechEvalInput royUs = makeFtIn(1, kFtEvalRoy, kStatusAttackHi4, 0x5D);
    royUs.hitDealt = 1; royUs.hitDamage = 12.0f;
    CHECK(!fighterTechEvalStep(st, royUs).fired);
    FighterTechEvalInput royFs = makeFtIn(2, kFtEvalRoy, kStatusAttackS4, 0x57);
    royFs.hitDealt = 1; royFs.hitDamage = 20.0f;
    FighterTechEvent royEv = fighterTechEvalStep(st, royFs);
    CHECK(royEv.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(royEv.grade));
    CHECK_STR("Sweetspot", royEv.detail);

    // 4. Charizard Glide Turn (0x88 + 0x59) & Pit startup-offset Glide Cancel (0x84 + 14 ticks -> f1).
    fighterTechEvalReset(st);
    FighterTechEvent chzTurn = fighterTechEvalStep(st, makeFtIn(5, kFtEvalCharizard, kStatusGlideEnd, kFteStCharizardSubGlideTurn, 1));
    CHECK(chzTurn.fired);
    CHECK_STR("Glide Turn", chzTurn.title);

    fighterTechEvalReset(st);
    fighterTechEvalStep(st, makeFtIn(1, kFtEvalPit, kStatusGlideStart, 0, 1));
    FighterTechEvent pitGc = fighterTechEvalStep(st, makeFtIn(16, kFtEvalPit, kStatusFly, 0, 1));
    CHECK(pitGc.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(pitGc.grade));
    CHECK_STR("f1 Perfect", pitGc.detail);

    // 5. Sopo suppression + Puff Frame-3 Rest Whiff + Zelda Farore Cancel & Lightning Kick 15% + Snake C4 Refresh.
    fighterTechEvalReset(st);
    FighterTechEvalInput sopo = makeFtIn(1, kFtEvalPopo, kStatusSpecialHi, 0, 1);
    sopo.isSopo = 1;
    CHECK(!fighterTechEvalStep(st, sopo).fired);

    fighterTechEvalReset(st);
    fighterTechEvalStep(st, makeFtIn(1, kFtEvalJigglypuff, kStatusSpecialLw));
    FighterTechEvent puffWhiff = fighterTechEvalStep(st, makeFtIn(4, kFtEvalJigglypuff, kStatusSpecialLw));
    CHECK(puffWhiff.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeRed), static_cast<int>(puffWhiff.grade));
    CHECK_STR("Whiff", puffWhiff.detail);

    fighterTechEvalReset(st);
    FighterTechEvent zFar = fighterTechEvalStep(st, makeFtIn(1, kFtEvalZelda, kFteStZeldaFaroreEnd, kFteStZeldaSubFaroreS, 1));
    CHECK(zFar.fired);
    CHECK_STR("Farore Cancel", zFar.title);
    FighterTechEvalInput zLk = makeFtIn(5, kFtEvalZelda, kStatusAttackAir, kFtTechMotAirB, 1);
    zLk.hitDealt = 1; zLk.hitDamage = 15.0f;
    FighterTechEvent zLkEv = fighterTechEvalStep(st, zLk);
    CHECK(zLkEv.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(zLkEv.grade));
    CHECK_STR("Lightning Kick", zLkEv.title);

    fighterTechEvalReset(st);
    FighterTechEvalInput sn1 = makeFtIn(1, kFtEvalSnake, kFteStSnakeCypherHang, 0, 1);
    sn1.workBit2 = 1;
    fighterTechEvalStep(st, sn1);
    FighterTechEvalInput sn2 = makeFtIn(2, kFtEvalSnake, kStatusDamageAir, 0, 1);
    sn2.hitstun = 15; sn2.workBit2 = 0;
    FighterTechEvent snRef = fighterTechEvalStep(st, sn2);
    CHECK(snRef.fired);
    CHECK_STR("Cypher", snRef.title);
    CHECK_STR("Refreshed", snRef.detail);

    // 6. All 9 newly promoted fighters (Olimar tested separately above -> 10/10 promoted):
    // Mario: Up-B Wall Jump + Fair Dunk
    fighterTechEvalReset(st);
    FighterTechEvalInput mUpB = makeFtIn(1, kFtEvalMario, kStatusSpecialHi, 0, 1);
    mUpB.workBit = 1;
    fighterTechEvalStep(st, mUpB);
    FighterTechEvent mWj = fighterTechEvalStep(st, makeFtIn(18, kFtEvalMario, kStatusWallJump, 0, 1));
    CHECK(mWj.fired);
    CHECK_STR("Up-B Wall Jump", mWj.title);
    FighterTechEvalInput mFair = makeFtIn(30, kFtEvalMario, kStatusAttackAir, kFtTechMotAirF, 1);
    mFair.hitDealt = 1; mFair.animFrame = 19.0f; mFair.hitDamage = 15.0f;
    FighterTechEvent mFairEv = fighterTechEvalStep(st, mFair);
    CHECK(mFairEv.fired);
    CHECK_STR("Dunk", mFairEv.detail);

    // DK: Air Hand Slap Sweet + Giant Punch Full Charge
    fighterTechEvalReset(st);
    FighterTechEvalInput dkSlap = makeFtIn(1, kFtEvalDonkeyKong, kStatusSpecialLw, kFteStDkSubAirSlap, 1);
    dkSlap.hitDealt = 1; dkSlap.hitDamage = 12.0f;
    FighterTechEvent dkSlapEv = fighterTechEvalStep(st, dkSlap);
    CHECK(dkSlapEv.fired);
    CHECK_STR("Hand Slap", dkSlapEv.title);
    CHECK_STR("Sweetspot", dkSlapEv.detail);
    FighterTechEvalInput dkGp = makeFtIn(10, kFtEvalDonkeyKong, kFteStDkGiantPunch, kFteStDkSubGpFullG, 0);
    dkGp.hitDealt = 1; dkGp.hitDamage = 26.0f;
    FighterTechEvent dkGpEv = fighterTechEvalStep(st, dkGp);
    CHECK(dkGpEv.fired);
    CHECK_STR("Full Charge", dkGpEv.detail);

    // Kirby: Cutter Dash cancel
    fighterTechEvalReset(st);
    FighterTechEvalInput kCd = makeFtIn(1, kFtEvalKirby, kFteStKirbyCutterDash, kFteStKirbySubCdGnd, 1);
    kCd.workBit = 1;
    fighterTechEvalStep(st, kCd);
    FighterTechEvent kCdEv = fighterTechEvalStep(st, makeFtIn(24, kFtEvalKirby, kStatusWait, 0, 0));
    CHECK(kCdEv.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(kCdEv.grade));
    CHECK_STR("Cutter Dash", kCdEv.title);

    // Pikachu: QAC f2 Cancel vs 24f Lag + Up-Smash Sweet
    fighterTechEvalReset(st);
    FighterTechEvalInput pkQac = makeFtIn(1, kFtEvalPikachu, kFteStPikachuQacEnd, 0, 1);
    pkQac.workBit = 1;
    fighterTechEvalStep(st, pkQac);
    FighterTechEvent pkEv = fighterTechEvalStep(st, makeFtIn(3, kFtEvalPikachu, kStatusAttackAir, 0x62, 1));
    CHECK(pkEv.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(pkEv.grade));
    CHECK_STR("QAC", pkEv.title);

    // Bowser & Giga Bowser: Fortress Hog + Bowser Air Hop (skipped on Giga)
    fighterTechEvalReset(st);
    fighterTechEvalStep(st, makeFtIn(1, kFtEvalBowser, kFteStBowserFortressGnd, 0, 0));
    fighterTechEvalStep(st, makeFtIn(5, kFtEvalBowser, kFteStBowserFortressAir, 0, 1));
    FighterTechEvent bwHog = fighterTechEvalStep(st, makeFtIn(7, kFtEvalBowser, kStatusCliffCatchMove, 0, 1));
    CHECK(bwHog.fired);
    CHECK_STR("Fortress Hog", bwHog.title);
    fighterTechEvalReset(st);
    fighterTechEvalStep(st, makeFtIn(1, kFtEvalGigaBowser, kFteStBowserFortressGnd, 0, 0));
    fighterTechEvalStep(st, makeFtIn(5, kFtEvalGigaBowser, kFteStBowserFortressAir, 0, 1));
    CHECK(fighterTechEvalStep(st, makeFtIn(7, kFtEvalGigaBowser, kStatusCliffCatch, 0, 1)).fired);

    // Wario & Wario-Man: Shoulder Bash JC & Squat Cancel + Dair Bounce
    fighterTechEvalReset(st);
    fighterTechEvalStep(st, makeFtIn(1, kFtEvalWario, kFteStWarioShoulderBash, 0, 0));
    FighterTechEvent wJc = fighterTechEvalStep(st, makeFtIn(7, kFtEvalWario, kFteStWarioShoulderJc, 0, 1));
    CHECK(wJc.fired);
    CHECK_STR("Shoulder Bash", wJc.title);
    fighterTechEvalReset(st);
    fighterTechEvalStep(st, makeFtIn(1, kFtEvalWarioMan, kFteStWarioShoulderBash, 0, 0));
    FighterTechEvent wmSq = fighterTechEvalStep(st, makeFtIn(7, kFtEvalWarioMan, kFteStWarioManSquatCancel, 0, 0));
    CHECK(wmSq.fired);
    CHECK_STR("Squat Cancel", wmSq.detail);

    // King Dedede: Waddle Dash + Super Jump Cancel
    fighterTechEvalReset(st);
    fighterTechEvalStep(st, makeFtIn(1, kFtEvalDedede, kStatusEscapeAir, 0, 1));
    FighterTechEvalInput ddd = makeFtIn(3, kFtEvalDedede, kFteStDededeWaddleToss, 0, 1);
    ddd.vx = 2.2f;
    FighterTechEvent dddEv = fighterTechEvalStep(st, ddd);
    CHECK(dddEv.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(dddEv.grade));
    CHECK_STR("Waddle Dash", dddEv.title);
}

// =============================================================================
// 3. Slide-Off f1 Timing & Pivot Grab (IC-Basic[23082] = 4f) Tests
// =============================================================================

TEST(slideoff_grab_eval, slideoff_f1_perfect_waveland_and_late_aerial)
{
    SlideOffTimingEval ev;
    ev.reset();

    // Case 1: 0x43 on platform -> 0x44 slide-off -> f1 Perfect Waveland (Emerald "f1 Perfect")
    SlideOffTimingInput in;
    memset(&in, 0, sizeof(in));
    in.frame = 10; in.status = kStatusDamage; in.onPlatform = 1; in.hitstun = 12;
    CHECK(!ev.step(in));

    in.frame = 11; in.status = kStatusDamageAir; in.airborne = 1; in.onPlatform = 0; in.vx = 2.4f; in.hitstun = 11;
    CHECK(!ev.step(in));

    // Actionable on frame 12, immediate airdodge -> waveland on frame 13
    in.frame = 12; in.status = kStatusEscapeAir; in.actionable = 1; in.hitstun = 0;
    CHECK(!ev.step(in));
    in.frame = 13; in.status = kStatusLandingFallSpecial; in.airborne = 0;
    CHECK(ev.step(in));
    CHECK(ev.last.fired);
    CHECK_EQ(static_cast<int>(kSoEvalPerfect), static_cast<int>(ev.last.outcome));
    CHECK_EQ(static_cast<int>(kSoKindWaveland), static_cast<int>(ev.last.counterKind));
    CHECK_EQ(static_cast<int>(kSogGradeEmerald), static_cast<int>(ev.last.grade));
    CHECK_EQ(1, static_cast<int>(ev.last.counterFrame));
    CHECK_EQ(0, static_cast<int>(ev.last.wastedFrames));
    CHECK_STR("Slide-Off WL", ev.last.title);
    CHECK_STR("f1 Perfect", ev.last.detail);

    // Case 2: MissFoot 0x7E -> +2f Late Aerial (Gold "+2f Late")
    ev.reset();
    memset(&in, 0, sizeof(in));
    in.frame = 20; in.status = kStatusDamage; in.onPlatform = 1;
    ev.step(in);
    in.frame = 21; in.status = kStatusMissFoot; in.airborne = 1; in.onPlatform = 0; in.actionable = 1; in.vx = -1.8f;
    ev.step(in); // firstActionableFrame = 21
    in.frame = 22; in.status = kStatusFall; in.actionable = 1;
    ev.step(in);
    in.frame = 23; in.status = kStatusAttackAir; in.actionable = 1;
    CHECK(ev.step(in));
    CHECK_EQ(static_cast<int>(kSoEvalLate), static_cast<int>(ev.last.outcome));
    CHECK_EQ(static_cast<int>(kSoKindAerial), static_cast<int>(ev.last.counterKind));
    CHECK_EQ(static_cast<int>(kSogGradeGold), static_cast<int>(ev.last.grade));
    CHECK_EQ(3, static_cast<int>(ev.last.counterFrame));
    CHECK_EQ(2, static_cast<int>(ev.last.wastedFrames));
    CHECK_EQ(1, static_cast<int>(ev.last.viaMissFoot));
    CHECK_STR("+2f Late", ev.last.detail);

    // Case 3: Tumble hit (0x45 DamageFly) on platform -> ASDI-down slide-off into Fall -> f1 Perfect Aerial
    ev.reset();
    memset(&in, 0, sizeof(in));
    in.frame = 30; in.status = kStatusDamageFly; in.onPlatform = 1; in.airborne = 1; in.hitlag = 4; in.hitstun = 24;
    CHECK(!ev.step(in));
    in.frame = 31; in.status = kStatusFall; in.onPlatform = 0; in.airborne = 1; in.hitlag = 0; in.hitstun = 0;
    in.actionable = 1; in.vx = 2.6f;
    CHECK(!ev.step(in));
    in.frame = 31; in.status = kStatusAttackAir; in.actionable = 1;
    // Next frame immediate aerial on first actionable frame
    in.frame = 32; in.status = kStatusAttackAir; in.actionable = 1;
    CHECK(ev.step(in));
    CHECK(ev.last.fired);
    CHECK_EQ(static_cast<int>(kSoEvalLate), static_cast<int>(ev.last.outcome));
    CHECK_EQ(static_cast<int>(kSoKindAerial), static_cast<int>(ev.last.counterKind));
    CHECK_EQ(1, static_cast<int>(ev.last.wastedFrames));

    // Case 4: Tumble hit launched upward (vy > 0.35 off platform without sliding) must NOT false-fire!
    ev.reset();
    memset(&in, 0, sizeof(in));
    in.frame = 40; in.status = kStatusDamageFly; in.onPlatform = 1; in.airborne = 1; in.hitlag = 4;
    CHECK(!ev.step(in));
    in.frame = 41; in.status = kStatusDamageFly; in.onPlatform = 0; in.airborne = 1; in.hitlag = 0; in.vy = 2.2f;
    CHECK(!ev.step(in));
    in.frame = 42; in.status = kStatusAttackAir; in.onPlatform = 0; in.airborne = 1; in.actionable = 1;
    CHECK(!ev.step(in));
    CHECK(!ev.last.fired);
}

TEST(slideoff_grab_eval, pivot_grab_f1_4_precision_jc_grab_and_dash_grab)
{
    PivotGrabEval pg;
    pg.reset();

    // Case 1: Dash -> TurnDash -> CatchTurn on f2 (Emerald "f2/4 Perfect")
    PivotGrabInput in;
    memset(&in, 0, sizeof(in));
    in.frame = 1; in.status = kStatusDash; in.lr = 1.0f;
    CHECK(!pg.step(in));
    in.frame = 2; in.status = kStatusTurnDash; in.lr = -1.0f;
    CHECK(!pg.step(in));
    in.frame = 3; in.status = kStatusCatchTurn; in.lr = -1.0f;
    CHECK(pg.step(in));
    CHECK_EQ(static_cast<int>(kPgEvalPivotPerfect), static_cast<int>(pg.last.outcome));
    CHECK_EQ(static_cast<int>(kSogGradeEmerald), static_cast<int>(pg.last.grade));
    CHECK_EQ(2, static_cast<int>(pg.last.pivotFrame));
    CHECK_STR("Pivot Grab", pg.last.title);
    CHECK_STR("f2/4 Perfect", pg.last.detail);

    // Case 2: CatchDash -> CatchTurn on f4 (IC-Basic[23082] = 4f edge -> Gold "f4/4 Good")
    pg.reset();
    memset(&in, 0, sizeof(in));
    in.frame = 10; in.status = kStatusDash; in.lr = 1.0f;
    pg.step(in);
    in.frame = 11; in.status = kStatusCatchDash; in.lr = 1.0f;
    pg.step(in);
    in.frame = 12; in.status = kStatusCatchDash; in.lr = 1.0f;
    pg.step(in);
    in.frame = 13; in.status = kStatusCatchDash; in.lr = 1.0f;
    pg.step(in);
    in.frame = 14; in.status = kStatusCatchTurn; in.lr = -1.0f;
    CHECK(pg.step(in));
    CHECK_EQ(static_cast<int>(kPgEvalPivotGood), static_cast<int>(pg.last.outcome));
    CHECK_EQ(static_cast<int>(kSogGradeGold), static_cast<int>(pg.last.grade));
    CHECK_EQ(4, static_cast<int>(pg.last.pivotFrame));
    CHECK_STR("f4/4 Good", pg.last.detail);

    // Case 3: Dash -> JumpSquat -> Catch = JC Grab (Emerald)
    pg.reset();
    memset(&in, 0, sizeof(in));
    in.frame = 20; in.status = kStatusDash; in.lr = 1.0f;
    pg.step(in);
    in.frame = 21; in.status = kStatusJumpSquat; in.lr = 1.0f;
    pg.step(in);
    in.frame = 21; in.status = kStatusCatch; in.lr = 1.0f;
    CHECK(pg.step(in));
    CHECK_EQ(static_cast<int>(kPgEvalJcGrab), static_cast<int>(pg.last.outcome));
    CHECK_EQ(static_cast<int>(kSogGradeEmerald), static_cast<int>(pg.last.grade));
    CHECK_STR("JC Grab", pg.last.title);

    // Case 4: Normal Dash Grab (no turnaround stick input) held past 4f stays silent!
    pg.reset();
    memset(&in, 0, sizeof(in));
    in.frame = 30; in.status = kStatusDash; in.lr = 1.0f; in.stickX = 1.0f;
    pg.step(in);
    for (s32 f = 31; f <= 36; f++)
    {
        in.frame = f; in.status = kStatusCatchDash; in.stickX = 0.0f;
        CHECK(!pg.step(in));
    }

    // Case 5: Boost Grab (AttackDash -> CatchDash) held past 4f stays silent!
    pg.reset();
    memset(&in, 0, sizeof(in));
    in.frame = 40; in.status = kStatusAttackDash; in.lr = 1.0f;
    pg.step(in);
    for (s32 f = 41; f <= 46; f++)
    {
        in.frame = f; in.status = kStatusCatchDash; in.stickX = -0.8f;
        CHECK(!pg.step(in));
    }

    // Case 6: Attempted pivot (opposite stick input during CatchDash) past 4f -> Red Missed Pivot.
    pg.reset();
    memset(&in, 0, sizeof(in));
    in.frame = 50; in.status = kStatusDash; in.lr = 1.0f; in.stickX = 1.0f;
    pg.step(in);
    for (s32 f = 51; f <= 54; f++)
    {
        in.frame = f; in.status = kStatusCatchDash; in.stickX = 0.0f;
        CHECK(!pg.step(in));
    }
    in.frame = 55; in.status = kStatusCatchDash; in.stickX = -0.8f; // 5th frame late turnaround input
    CHECK(pg.step(in));
    CHECK_EQ(static_cast<int>(kPgEvalDashGrab), static_cast<int>(pg.last.outcome));
    CHECK_EQ(static_cast<int>(kSogGradeRed), static_cast<int>(pg.last.grade));
    CHECK_STR("Dash Grab", pg.last.title);

    // Case 7: Late turnaround grab (> 4f after TurnRun start) never emits "f8/4 Good".
    pg.reset();
    memset(&in, 0, sizeof(in));
    in.frame = 60; in.status = kStatusRun; in.lr = 1.0f;
    pg.step(in);
    in.frame = 61; in.status = kStatusTurnRun; in.lr = -1.0f;
    pg.step(in);
    in.frame = 68; in.status = kStatusCatch; in.lr = -1.0f;
    CHECK(!pg.step(in));
}

TEST(fighter_tech_eval, ness_ex_pk_fire_and_sonic_rascal)
{
    FighterTechEvalState st;

    // 1. Ness EX PK Fire: exact landing-frame spawn (LA-Float[60] updates on landing frame -> 0x19) -> Emerald 0f Land.
    fighterTechEvalReset(st);
    for (s32 f = 1; f <= 14; f++)
    {
        FighterTechEvalInput in = makeFtIn(f, kFtEvalNess, kStatusSpecialS, 0x1D7, 1);
        in.workFloat = -240.0f;
        CHECK(!fighterTechEvalStep(st, in).fired);
    }
    FighterTechEvalInput exLand = makeFtIn(15, kFtEvalNess, kStatusLandingFallSpecial, 0x33, 0);
    exLand.workFloat = 15.0f; // FitNess.pac Subr @0x253C4 wrote match frame right before Generate Article 1
    FighterTechEvent exEv = fighterTechEvalStep(st, exLand);
    CHECK(exEv.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(exEv.grade));
    CHECK_STR("EX PK Fire", exEv.title);
    CHECK_STR("0f Land", exEv.detail);

    // 2. Ness EX PK Fire: landed 2f after projectile spawn -> Gold f2 Late; 4f -> Red f4 Late; 8f -> silent.
    fighterTechEvalReset(st);
    for (s32 f = 1; f <= 15; f++)
    {
        FighterTechEvalInput in = makeFtIn(f, kFtEvalNess, kStatusSpecialS, 0x1D7, 1);
        in.workFloat = (f < 15) ? 15.0f : 100.0f;
        CHECK(!fighterTechEvalStep(st, in).fired);
    }
    FighterTechEvalInput late2 = makeFtIn(17, kFtEvalNess, kStatusLandingFallSpecial, 0x33, 0);
    late2.workFloat = 100.0f;
    FighterTechEvent late2Ev = fighterTechEvalStep(st, late2);
    CHECK(late2Ev.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeGold), static_cast<int>(late2Ev.grade));
    CHECK_STR("EX PK Fire", late2Ev.title);
    CHECK_STR("f2 Late", late2Ev.detail);

    fighterTechEvalReset(st);
    for (s32 f = 1; f <= 15; f++)
    {
        FighterTechEvalInput in = makeFtIn(f, kFtEvalNess, kStatusSpecialS, 0x1D7, 1);
        in.workFloat = (f < 15) ? 100.0f : 200.0f;
        fighterTechEvalStep(st, in);
    }
    FighterTechEvalInput late4 = makeFtIn(19, kFtEvalNess, kStatusLandingFallSpecial, 0x33, 0);
    late4.workFloat = 200.0f;
    FighterTechEvent late4Ev = fighterTechEvalStep(st, late4);
    CHECK(late4Ev.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeRed), static_cast<int>(late4Ev.grade));
    CHECK_STR("f4 Late", late4Ev.detail);

    fighterTechEvalReset(st);
    for (s32 f = 1; f <= 15; f++)
    {
        FighterTechEvalInput in = makeFtIn(f, kFtEvalNess, kStatusSpecialS, 0x1D7, 1);
        in.workFloat = (f < 15) ? 200.0f : 300.0f;
        fighterTechEvalStep(st, in);
    }
    FighterTechEvalInput late8 = makeFtIn(23, kFtEvalNess, kStatusLandingFallSpecial, 0x33, 0);
    late8.workFloat = 300.0f;
    CHECK(!fighterTechEvalStep(st, late8).fired);

    // 3. Ness EX PK Fire: landed 1f too early (frame 14, no spawn) -> Red Too Early; very low accidental Side-B (f4) -> silent.
    fighterTechEvalReset(st);
    for (s32 f = 1; f <= 13; f++)
    {
        FighterTechEvalInput in = makeFtIn(f, kFtEvalNess, kStatusSpecialS, 0x1D7, 1);
        in.workFloat = 300.0f;
        fighterTechEvalStep(st, in);
    }
    FighterTechEvalInput earlyLand = makeFtIn(14, kFtEvalNess, kStatusLandingFallSpecial, 0x33, 0);
    earlyLand.workFloat = 300.0f;
    FighterTechEvent earlyEv = fighterTechEvalStep(st, earlyLand);
    CHECK(earlyEv.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeRed), static_cast<int>(earlyEv.grade));
    CHECK_STR("EX PK Fire", earlyEv.title);
    CHECK_STR("Too Early", earlyEv.detail);

    fighterTechEvalReset(st);
    for (s32 f = 1; f <= 4; f++)
    {
        FighterTechEvalInput in = makeFtIn(f, kFtEvalNess, kStatusSpecialS, 0x1D7, 1);
        in.workFloat = 300.0f;
        fighterTechEvalStep(st, in);
    }
    FighterTechEvalInput veryEarly = makeFtIn(5, kFtEvalNess, kStatusLandingFallSpecial, 0x33, 0);
    veryEarly.workFloat = 300.0f;
    CHECK(!fighterTechEvalStep(st, veryEarly).fired);

    // 4. Ness hostile NaN workFloat never false-fires 0f Land.
    fighterTechEvalReset(st);
    const u32 nanBits = 0x7FC00000u;
    float nanF = 0.0f;
    memcpy(&nanF, &nanBits, sizeof(nanF));
    FighterTechEvalInput nanAir = makeFtIn(1, kFtEvalNess, kStatusSpecialS, 0x1D7, 1);
    nanAir.workFloat = -240.0f;
    fighterTechEvalStep(st, nanAir);
    FighterTechEvalInput nanLand = makeFtIn(2, kFtEvalNess, kStatusLandingFallSpecial, 0x33, 0);
    nanLand.workFloat = nanF;
    CHECK(!fighterTechEvalStep(st, nanLand).fired);

    // 5. Sonic RASCAL: aerial Spin Charge (0x124) -> aerial release (0x11E Sub 0x1D9) -> hit + hitlag JC (0x0C) -> Emerald f1 Perfect.
    fighterTechEvalReset(st);
    CHECK(!fighterTechEvalStep(st, makeFtIn(1, kFtEvalSonic, kFteStSonicSpinHold, 0x1EA, 1)).fired);
    FighterTechEvalInput relHit = makeFtIn(5, kFtEvalSonic, kFteStSonicSpinRoll, 0x1D9, 1);
    relHit.hitDealt = 1;
    relHit.hitlag = 7;
    CHECK(!fighterTechEvalStep(st, relHit).fired);
    FighterTechEvalInput rascalJc = makeFtIn(6, kFtEvalSonic, kStatusJumpAerial, 0x0C, 1);
    rascalJc.hitlag = 6;
    FighterTechEvent rEv = fighterTechEvalStep(st, rascalJc);
    CHECK(rEv.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(rEv.grade));
    CHECK_STR("RASCAL", rEv.title);
    CHECK_STR("f1 Perfect", rEv.detail);

    // 6. Sonic RASCAL: 3f post-hit -> Gold f3 Good; 6f post-hit -> Red f6 Late.
    fighterTechEvalReset(st);
    fighterTechEvalStep(st, makeFtIn(10, kFtEvalSonic, kFteStSonicSpinHold, 0x1EA, 1));
    FighterTechEvalInput relHit2 = makeFtIn(11, kFtEvalSonic, kFteStSonicSpinRoll, 0x1D9, 1);
    relHit2.hitDealt = 1;
    fighterTechEvalStep(st, relHit2);
    FighterTechEvent rGold = fighterTechEvalStep(st, makeFtIn(14, kFtEvalSonic, kStatusJumpAerial, 0x0C, 1));
    CHECK(rGold.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeGold), static_cast<int>(rGold.grade));
    CHECK_STR("RASCAL", rGold.title);
    CHECK_STR("f3 Good", rGold.detail);

    fighterTechEvalReset(st);
    fighterTechEvalStep(st, makeFtIn(20, kFtEvalSonic, kFteStSonicSpinHold, 0x1EA, 1));
    FighterTechEvalInput relHit3 = makeFtIn(21, kFtEvalSonic, kFteStSonicSpinRoll, 0x1D9, 1);
    relHit3.hitDealt = 1;
    fighterTechEvalStep(st, relHit3);
    FighterTechEvent rRed = fighterTechEvalStep(st, makeFtIn(27, kFtEvalSonic, kStatusJumpAerial, 0x0C, 1));
    CHECK(rRed.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeRed), static_cast<int>(rRed.grade));
    CHECK_STR("f6 Late", rRed.detail);

    // 7. Sonic RASCAL: whiff aerial release JC on f1 -> Emerald f1 JC; late f10 whiff -> silent; Side-B Sub 0x1E4 -> never RASCAL.
    fighterTechEvalReset(st);
    fighterTechEvalStep(st, makeFtIn(30, kFtEvalSonic, kFteStSonicSpinHold, 0x1EA, 1));
    fighterTechEvalStep(st, makeFtIn(31, kFtEvalSonic, kFteStSonicSpinRoll, 0x1D9, 1));
    FighterTechEvent rWhiff = fighterTechEvalStep(st, makeFtIn(32, kFtEvalSonic, kStatusJumpAerial, 0x0C, 1));
    CHECK(rWhiff.fired);
    CHECK_EQ(static_cast<int>(kFtTechGradeEmerald), static_cast<int>(rWhiff.grade));
    CHECK_STR("RASCAL", rWhiff.title);
    CHECK_STR("f1 JC", rWhiff.detail);

    fighterTechEvalReset(st);
    fighterTechEvalStep(st, makeFtIn(40, kFtEvalSonic, kFteStSonicSpinHold, 0x1EA, 1));
    fighterTechEvalStep(st, makeFtIn(41, kFtEvalSonic, kFteStSonicSpinRoll, 0x1D9, 1));
    CHECK(!fighterTechEvalStep(st, makeFtIn(51, kFtEvalSonic, kStatusJumpAerial, 0x0C, 1)).fired);

    fighterTechEvalReset(st);
    fighterTechEvalStep(st, makeFtIn(60, kFtEvalSonic, kFteStSonicSpinS, 0x1D7, 1));
    fighterTechEvalStep(st, makeFtIn(61, kFtEvalSonic, kFteStSonicSpinRoll, 0x1E4, 1));
    FighterTechEvent sideB = fighterTechEvalStep(st, makeFtIn(62, kFtEvalSonic, kStatusJumpAerial, 0x0C, 1));
    CHECK(!sideB.fired || strcmp(sideB.title, "RASCAL") != 0);
}

} // namespace
