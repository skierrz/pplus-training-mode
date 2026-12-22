// Host tests for the pure Skill Drill HUD freeform state machine.
// machine (src/extra/drill_hud_core.h) and stable DrillId session layout
// (src/shared/drill_session.h).
#include <string.h>

#include "extra/reaction_techchase_core.h"
#include "extra/char_drill_snake_recovery_core.h"
#include "extra/drill_common_core.h"
#include "extra/drill_core_engines.h"
#include "extra/drill_float_ps_engines.h"
#include "extra/drill_hud.h"
#include "extra/drill_hud_core.h"
#include "extra/drill_pplus_tech_engines.h"
#include "host/test.h"
#include "main/ui/hud_layout.h"
#include "main/ui/ledgedash_hud_core.h"
#include "main/ui/state_colors.h"
#include "shared/drill_session.h"

using namespace tm;
using namespace tm::extra;

static DrillEngineFeed emptyFeed()
{
    DrillEngineFeed f;
    memset(&f, 0, sizeof(f));
    return f;
}

TEST(drill_hud, session_ids_and_layout_stable)
{
    CHECK_EQ(0, static_cast<int>(drills::kDrillNone));
    CHECK_EQ(1, static_cast<int>(drills::kDrillLedgedash));
    CHECK_EQ(2, static_cast<int>(drills::kDrillWavedash));
    CHECK_EQ(3, static_cast<int>(drills::kDrillLCancel));
    CHECK_EQ(4, static_cast<int>(drills::kDrillFloatDjc));
    CHECK_EQ(5, static_cast<int>(drills::kDrillPowershield));
    CHECK_EQ(6, static_cast<int>(drills::kDrillRar));
    CHECK_EQ(7, static_cast<int>(drills::kDrillDacus));
    CHECK_EQ(8, static_cast<int>(drills::kDrillBReverse));
    CHECK_EQ(9, static_cast<int>(drills::kDrillCancelSprint));
    CHECK_EQ(10, static_cast<int>(drills::kDrillFlowCourse));
    CHECK_EQ(11, static_cast<int>(drills::kDrillReactionLab));
    CHECK_EQ(12, static_cast<int>(drills::kDrillTechchaseEscape));
    CHECK_EQ(13, static_cast<int>(drills::kDrillRecoverySweetspot));
    CHECK_EQ(14, static_cast<int>(drills::kDrillCrouchCancel));
    CHECK_EQ(15, static_cast<int>(drills::kDrillSnakeRecovery));
    CHECK_EQ(17, static_cast<int>(drills::kDrillBreakTargets));
    CHECK_EQ(18, static_cast<int>(drills::kDrillFootstool));
    CHECK_EQ(19, static_cast<int>(drills::kDrillItemTraining));
    CHECK_EQ(20, static_cast<int>(drills::kDrillCharTraining));
    CHECK_EQ(21, static_cast<int>(drills::kDrillIdCount));
    CHECK_EQ(26, drills::drillBestSlot(drills::kDrillFootstool));
    CHECK_EQ(27, drills::drillBestSlot(drills::kDrillItemTraining));
    CHECK_EQ(29, drills::drillBestSlot(drills::kDrillCharTraining));
    CHECK(static_cast<int>(drills::kDrillIdCount) <= static_cast<int>(drills::kBestSlots));
    CHECK_EQ(104u, static_cast<unsigned>(sizeof(drills::Session)));
    CHECK_EQ(6, static_cast<int>(drills::kSessionVersion));

    CHECK_EQ(6u, static_cast<unsigned>(drills::betterBest(drills::kDrillLedgedash, 0, 6)));
    CHECK_EQ(8u, static_cast<unsigned>(drills::betterBest(drills::kDrillLedgedash, 6, 8)));
    CHECK_EQ(8u, static_cast<unsigned>(drills::betterBest(drills::kDrillLedgedash, 8, 5)));
}

TEST(drill_hud, free_practice_runs_infinite_reps_and_persists_best_streak)
{
    DrillHudState hud;
    drillHudInit(hud, drills::kDrillLedgedash, 5);

    LedgeCoreState ledge;
    ledgeCoreResetAll(ledge);
    DrillEngineFeed f = emptyFeed();
    f.ledge = &ledge;
    drillHudSyncBaselines(hud, f);

    // 25 consecutive hits run continuously with zero rep-cap modal and track
    // totalHit/totalAtt, best streak, and sessionBest past 20 reps.
    for (int i = 0; i < 25; i++)
    {
        ledge.seq++;
        ledge.last.outcome = kLedgeOutcomeLedgedash;
        ledge.last.galint = static_cast<s16>(6 + (i % 5));
        ledge.last.noXlu = 0;
        ledge.last.dropFrame = 1;
        CHECK(drillHudStep(hud, f));
        CHECK_EQ(0, static_cast<int>(hud.modalOpen));
    }
    CHECK_EQ(25u, static_cast<unsigned>(hud.totalAtt));
    CHECK_EQ(25u, static_cast<unsigned>(hud.totalHit));
    CHECK_EQ(25u, static_cast<unsigned>(hud.streakFull));
    CHECK_EQ(25u, static_cast<unsigned>(hud.bestStreakFull));
    CHECK_EQ(25u, static_cast<unsigned>(hud.sessionBest));
    CHECK_EQ(1, static_cast<int>(hud.newBest));
    CHECK_EQ(10, static_cast<int>(hud.freePipCount));

    // A miss resets streak but keeps sessionBest and never opens a modal.
    ledge.seq++;
    ledge.last.outcome = kLedgeOutcomeSd;
    CHECK(drillHudStep(hud, f));
    CHECK_EQ(0, static_cast<int>(hud.modalOpen));
    CHECK_EQ(26u, static_cast<unsigned>(hud.totalAtt));
    CHECK_EQ(25u, static_cast<unsigned>(hud.totalHit));
    CHECK_EQ(0u, static_cast<unsigned>(hud.streakFull));
    CHECK_EQ(25u, static_cast<unsigned>(hud.sessionBest));
    CHECK_EQ(static_cast<int>(kRepPipMiss), static_cast<int>(hud.repPips[kDrillFreePips - 1]));
}

TEST(drill_hud, ledgedash_outcomes_best_galint_and_retry_preserve_best)
{
    DrillHudState hud;
    drillHudInit(hud, drills::kDrillLedgedash, 5);
    LedgeCoreState ledge;
    ledgeCoreResetAll(ledge);
    DrillEngineFeed f = emptyFeed();
    f.ledge = &ledge;
    drillHudSyncBaselines(hud, f);

    CHECK_EQ(0, static_cast<int>(hud.repsDone));
    CHECK_EQ(0, static_cast<int>(hud.modalOpen));

    // Interrupted ledge event is ignored (does not consume a rep).
    ledge.seq++;
    ledge.last.outcome = kLedgeOutcomeInterrupted;
    CHECK(!drillHudStep(hud, f));
    CHECK_EQ(0, static_cast<int>(hud.repsDone));

    // 7 hits (peak GALINT +11f), 1 grab-6 no-invuln, 1 tourney winner, 1 SD = 10 reps (no modal).
    for (int i = 0; i < 7; i++)
    {
        ledge.seq++;
        ledge.last.outcome = kLedgeOutcomeLedgedash;
        ledge.last.galint = static_cast<s16>(5 + i);
        ledge.last.noXlu = 0;
        ledge.last.dropFrame = 1;
        CHECK(drillHudStep(hud, f));
    }
    CHECK_EQ(7, static_cast<int>(hud.repsDone));
    CHECK_EQ(7, static_cast<int>(hud.repsHit));
    CHECK_EQ(7, static_cast<int>(hud.bestStreak));
    CHECK_EQ(11, static_cast<int>(hud.bestMetric));
    CHECK_EQ(1, static_cast<int>(hud.newBest));
    CHECK_EQ(7, static_cast<int>(hud.sessionBest));
    CHECK(strcmp(hud.lastFeedback, "GALINT +11f INVULN") == 0);

    ledge.seq++;
    ledge.last.outcome = kLedgeOutcomeNoInvulnLimit;
    ledge.last.grabCount = 6;
    CHECK(drillHudStep(hud, f));
    CHECK_EQ(static_cast<int>(kDrillGradeWarn), static_cast<int>(hud.lastGrade));
    CHECK(strcmp(hud.lastFeedback, "GRAB 6/5 (NO INVULN)") == 0);
    CHECK_EQ(0, static_cast<int>(hud.streak));

    ledge.seq++;
    ledge.last.outcome = kLedgeOutcomeTourneyWinner;
    ledge.last.galint = 0;
    CHECK(drillHudStep(hud, f));
    CHECK(strcmp(hud.lastFeedback, "TOURNEY WINNER") == 0);
    CHECK_EQ(0, static_cast<int>(hud.modalOpen));

    ledge.seq++;
    ledge.last.outcome = kLedgeOutcomeSd;
    CHECK(drillHudStep(hud, f));
    CHECK(strcmp(hud.lastFeedback, "SD") == 0);
    CHECK_EQ(10, static_cast<int>(hud.repsDone));
    CHECK_EQ(7, static_cast<int>(hud.repsHit));
    CHECK_EQ(0, static_cast<int>(hud.modalOpen));

    char hl[kDrillHighlightBuf];
    drillHudFormatHighlight(hud, hl, sizeof(hl));
    CHECK(strcmp(hl, "+11f") == 0);

    // Retry resets reps while preserving sessionBest and incrementing retryCount.
    drillHudRetry(hud);
    CHECK_EQ(0, static_cast<int>(hud.repsDone));
    CHECK_EQ(0, static_cast<int>(hud.repsHit));
    CHECK_EQ(0, static_cast<int>(hud.modalOpen));
    CHECK_EQ(1, static_cast<int>(hud.retryCount));
    CHECK_EQ(7, static_cast<int>(hud.sessionBest));
    CHECK(strcmp(hud.lastFeedback, "READY") == 0);

    // Remaining Ledgedash miss outcomes must map to their exact coaching labels.
    drillHudSyncBaselines(hud, f);
    ledge.seq++;
    ledge.last.outcome = kLedgeOutcomeOtherGetup;
    CHECK(drillHudStep(hud, f));
    CHECK(strcmp(hud.lastFeedback, "LEDGE GETUP") == 0);

    ledge.seq++;
    ledge.last.outcome = kLedgeOutcomeLandedNoDodge;
    ledge.last.galint = 0;
    CHECK(drillHudStep(hud, f));
    CHECK(strcmp(hud.lastFeedback, "NO AIRDODGE") == 0);
}

TEST(drill_hud, wavedash_and_lcancel_grading_and_late_upgrade)
{
    // Wavedash + Waveland (including angle readout).
    DrillHudState wdHud;
    drillHudInit(wdHud, drills::kDrillWavedash, 0);
    WdCoreState wd;
    wdCoreResetAll(wd);
    DrillEngineFeed fw = emptyFeed();
    fw.wd = &wd;
    drillHudSyncBaselines(wdHud, fw);

    wd.seq++;
    wd.last.kind = kWdKindWavedash;
    wd.last.outcome = kWdOutcomeSuccess;
    wd.last.jumpsquatToDodge = 1;
    wd.last.angleDeg = 17.5f;
    CHECK(drillHudStep(wdHud, fw));
    CHECK(strcmp(wdHud.lastFeedback, "PERFECT f1 17.5") == 0);
    CHECK_EQ(1, static_cast<int>(wdHud.bestMetric));

    wd.seq++;
    wd.last.kind = kWdKindWaveland;
    wd.last.outcome = kWdOutcomeSuccess;
    wd.last.airdodgeAirFrames = 2;
    CHECK(drillHudStep(wdHud, fw));
    CHECK(strcmp(wdHud.lastFeedback, "WAVELAND f2") == 0);
    CHECK_EQ(2, static_cast<int>(wdHud.repsHit));

    wd.seq++;
    wd.last.kind = kWdKindWavedash;
    wd.last.outcome = kWdMissLateAirdodge;
    CHECK(drillHudStep(wdHud, fw));
    CHECK(strcmp(wdHud.lastFeedback, "LATE AIRDODGE") == 0);
    CHECK_EQ(3, static_cast<int>(wdHud.repsDone));
    CHECK_EQ(2, static_cast<int>(wdHud.repsHit));

    // L-Cancel: manual hit, autocancel (non-rep), miss->late upgrade (no double count), ALC warning.
    DrillHudState lcHud;
    drillHudInit(lcHud, drills::kDrillLCancel, 0);
    LcCoreState lc;
    lcCoreResetAll(lc);
    DrillEngineFeed fl = emptyFeed();
    fl.lc = &lc;
    drillHudSyncBaselines(lcHud, fl);

    lc.seq++;
    lc.stats.total++;
    lc.last.outcome = kLcSuccessManual;
    lc.last.pressFrame = 3;
    CHECK(drillHudStep(lcHud, fl));
    CHECK(strcmp(lcHud.lastFeedback, "L-CANCEL f3/7") == 0);
    CHECK_EQ(1, static_cast<int>(lcHud.repsDone));
    CHECK_EQ(1, static_cast<int>(lcHud.repsHit));
    CHECK_EQ(3, static_cast<int>(lcHud.bestMetric));

    // Autocanceled aerial updates feedback without incrementing repsDone.
    lc.seq++;
    lc.last.outcome = kLcAutoCanceled;
    CHECK(drillHudStep(lcHud, fl));
    CHECK(strcmp(lcHud.lastFeedback, "AUTOCANCELED") == 0);
    CHECK_EQ(1, static_cast<int>(lcHud.repsDone));

    // Missed L-cancel (total++), then upgraded to kLcMissLate (total unchanged -> must NOT add rep).
    lc.seq++;
    lc.stats.total++;
    lc.last.outcome = kLcMissNoPress;
    CHECK(drillHudStep(lcHud, fl));
    CHECK_EQ(2, static_cast<int>(lcHud.repsDone));
    CHECK(strcmp(lcHud.lastFeedback, "MISSED L-CANCEL") == 0);

    lc.seq++;
    lc.last.outcome = kLcMissLate;
    lc.last.lateFrames = 4;
    CHECK(drillHudStep(lcHud, fl));
    CHECK_EQ(2, static_cast<int>(lcHud.repsDone));
    CHECK(strcmp(lcHud.lastFeedback, "LATE +4f") == 0);

    // Auto L-Cancel rule active -> flagged as warning, not a manual hit.
    lc.seq++;
    lc.stats.total++;
    lc.last.outcome = kLcSuccessAuto;
    lc.last.autoLCancelActive = 1;
    fl.autoLCancel = true;
    CHECK(drillHudStep(lcHud, fl));
    CHECK_EQ(3, static_cast<int>(lcHud.repsDone));
    CHECK_EQ(1, static_cast<int>(lcHud.repsHit));
    CHECK_EQ(1, static_cast<int>(lcHud.alcNotice));
    CHECK(strcmp(lcHud.lastFeedback, "ALC RULE ON") == 0);
}

TEST(drill_hud, hover_ps_and_split_pplus_tech_drills)
{
    // Drill 4: Float / Hover & DJC ineligible fighter warning before any rep completes.
    DrillHudState fdHud;
    drillHudInit(fdHud, drills::kDrillFloatDjc, 0);
    FloatDjcSlot fd;
    floatDjcResetAll(fd);
    DrillEngineFeed ff = emptyFeed();
    ff.fd = &fd;
    drillHudSyncBaselines(fdHud, ff);

    ff.ineligibleFighter = true;
    CHECK(!drillHudStep(fdHud, ff));
    CHECK_EQ(static_cast<int>(kDrillGradeWarn), static_cast<int>(fdHud.lastGrade));
    CHECK_EQ(1, static_cast<int>(fdHud.alcNotice));
    CHECK(strcmp(fdHud.lastFeedback, "PICK FLOAT & DJC CAST") == 0);
    ff.ineligibleFighter = false;

    fd.stats.fcAttempts++;
    fd.last.fcOutcome = kFcSuccess;
    fd.last.fcIsHover = 0;
    CHECK(drillHudStep(fdHud, ff));
    CHECK(strcmp(fdHud.lastFeedback, "FLOAT CANCEL") == 0);

    fd.stats.fcAttempts++;
    fd.last.fcOutcome = kFcSuccess;
    fd.last.fcIsHover = 1;
    CHECK(drillHudStep(fdHud, ff));
    CHECK(strcmp(fdHud.lastFeedback, "HOVER CANCEL") == 0);

    fd.stats.djcAttempts++;
    fd.last.djcGrade = kDjcInstant;
    fd.last.djcLandOutcome = kDjcLandLCancelOk;
    fd.last.djcFrame = 1;
    CHECK(drillHudStep(fdHud, ff));
    CHECK(strcmp(fdHud.lastFeedback, "INSTANT DJC f1") == 0);
    CHECK_EQ(3, static_cast<int>(fdHud.repsHit));

    // Drill 5: Powershield & PS-Drop.
    DrillHudState psHud;
    drillHudInit(psHud, drills::kDrillPowershield, 0);
    PsSlot ps;
    psResetAll(ps);
    DrillEngineFeed fp = emptyFeed();
    fp.ps = &ps;
    drillHudSyncBaselines(psHud, fp);

    ps.stats.attempts++;
    ps.last.outcome = kPsPhysical;
    ps.last.windowFrame = 1;
    CHECK(drillHudStep(psHud, fp));
    CHECK(strcmp(psHud.lastFeedback, "POWERSHIELD f1") == 0);
    CHECK_EQ(1, static_cast<int>(psHud.repsDone));
    CHECK_EQ(1, static_cast<int>(psHud.repsHit));

    // PS-Drop increments highlight metric without adding an extra rep.
    ps.stats.psDropCancels++;
    ps.last.psDropActFrame = 2;
    CHECK(drillHudStep(psHud, fp));
    CHECK(strcmp(psHud.lastFeedback, "PS-DROP f2") == 0);
    CHECK_EQ(1, static_cast<int>(psHud.repsDone));
    CHECK_EQ(1, static_cast<int>(psHud.bestMetric));

    // Baseline sync after savestate reset ignores stale engine counter shifts.
    ps.stats.attempts = 0;
    drillHudSyncBaselines(psHud, fp);
    CHECK(!drillHudStep(psHud, fp));
    CHECK_EQ(1, static_cast<int>(psHud.repsDone));
}

TEST(drill_hud, geometry_within_crt_safe_area_43_and_169)
{
    for (int a = 0; a < 2; a++)
    {
        bool wide = (a == 1);
        ui::layout::Box safe = ui::layout::safeArea(wide);
        ui::layout::Box hud = ui::layout::drillHudBox(wide);

        CHECK_NEAR(316.0f * ui::layout::xsOf(wide), hud.x1 - hud.x0, 0.01f);
        CHECK(hud.x0 >= safe.x0 && hud.x1 <= safe.x1);
        CHECK(hud.y0 >= safe.y0 && hud.y1 <= safe.y1);
        CHECK(hud.y1 < 397.0f);
    }
}

TEST(drill_hud, shelved_drill_ids_rejected_cleanly)
{
    for (u8 d = drills::kDrillRar; d <= drills::kDrillSnakeRecovery; d++)
    {
        CHECK(!isValidSkillDrill(d));
        DrillHudState hud;
        drillHudInit(hud, d, 0);
        CHECK_EQ(static_cast<int>(drills::kDrillNone), static_cast<int>(hud.activeDrill));
    }
}

TEST(drill_hud, wavedash_timing_bar_pointer_mapping)
{
    WdResult r;
    memset(&r, 0, sizeof(r));

    // Success: Perfect f1 -> center cell 7; 3f (2f late) -> cell 9; clamped at 14.
    r.kind = kWdKindWavedash;
    r.outcome = kWdOutcomeSuccess;
    r.jumpsquatToDodge = 1;
    CHECK_EQ(7, wdTimingBarPointerCell(r));
    r.jumpsquatToDodge = 3;
    CHECK_EQ(9, wdTimingBarPointerCell(r));
    r.jumpsquatToDodge = 12;
    CHECK_EQ(14, wdTimingBarPointerCell(r));

    // Early guard in Jump_Squat: -1f -> 6, -3f -> 4, -9f -> clamped 0.
    memset(&r, 0, sizeof(r));
    r.kind = kWdKindWavedash;
    r.outcome = kWdMissNoAirdodge;
    r.earlyGuardInSquat = 1;
    r.earlyGuardFrames = 1;
    CHECK_EQ(6, wdTimingBarPointerCell(r));
    r.earlyGuardFrames = 3;
    CHECK_EQ(4, wdTimingBarPointerCell(r));
    r.earlyGuardFrames = 9;
    CHECK_EQ(0, wdTimingBarPointerCell(r));

    // Unknown early offset (earlyGuardInSquat = 1, earlyGuardFrames = 0) omits pointer (-1).
    r.earlyGuardFrames = 0;
    CHECK_EQ(-1, wdTimingBarPointerCell(r));

    // Plain No Dodge omits pointer (-1).
    r.earlyGuardInSquat = 0;
    CHECK_EQ(-1, wdTimingBarPointerCell(r));

    // Upward airdodge is an angle error, not frame-lateness -> omits pointer (-1).
    r.outcome = kWdMissUpwardAirdodge;
    CHECK_EQ(-1, wdTimingBarPointerCell(r));

    // Late airdodge maps to rightmost cell 14; zair/tether omits pointer (-1).
    r.outcome = kWdMissLateAirdodge;
    CHECK_EQ(14, wdTimingBarPointerCell(r));
    r.outcome = kWdMissZairTether;
    CHECK_EQ(-1, wdTimingBarPointerCell(r));
}

TEST(drill_hud, title_case_names_and_highlight_labels)
{
    CHECK(strcmp(drillHudTitle(drills::kDrillNone), "Tech & Arcade") == 0);
    CHECK(strcmp(drillHudTitle(drills::kDrillLedgedash), "Ledgedash") == 0);
    CHECK(strcmp(drillHudTitle(drills::kDrillWavedash), "Wavedash") == 0);
    CHECK(strcmp(drillHudTitle(drills::kDrillLCancel), "L-Cancel") == 0);
    CHECK(strcmp(drillHudTitle(drills::kDrillFloatDjc), "Float & DJC") == 0);
    CHECK(strcmp(drillHudTitle(drills::kDrillPowershield), "Powershield") == 0);
    CHECK(strcmp(drillHudTitle(drills::kDrillCrouchCancel), "Crouch Cancel") == 0);
    CHECK(strcmp(drillHudTitle(drills::kDrillBreakTargets), "Break the Targets!") == 0);
    CHECK(strcmp(drillHudTitle(drills::kDrillFootstool), "Footstool") == 0);
    CHECK(strcmp(drillHighlightLabel(drills::kDrillLedgedash), "Peak GALINT") == 0);
    CHECK(strcmp(drillHighlightLabel(drills::kDrillWavedash), "Frame-1 Perfect") == 0);
}

TEST(drill_hud, drill_stats_and_debug_block_layouts)
{
    DrillStats ds;
    drillStatsReset(ds);
    CHECK_EQ(0u, ds.attempts);
    CHECK_EQ(0u, ds.hits);
    CHECK_EQ(0u, ds.misses);
    CHECK_EQ(0u, ds.streak);
    CHECK_EQ(0u, ds.bestStreak);

    drillStatsRecord(ds, true);
    drillStatsRecord(ds, true);
    drillStatsRecord(ds, true);
    CHECK_EQ(3u, ds.attempts);
    CHECK_EQ(3u, ds.hits);
    CHECK_EQ(0u, ds.misses);
    CHECK_EQ(3u, ds.streak);
    CHECK_EQ(3u, ds.bestStreak);

    drillStatsRecord(ds, false);
    drillStatsRecord(ds, true);
    CHECK_EQ(5u, ds.attempts);
    CHECK_EQ(4u, ds.hits);
    CHECK_EQ(1u, ds.misses);
    CHECK_EQ(1u, ds.streak);
    CHECK_EQ(3u, ds.bestStreak);

    // Verify drillHudCommitRep directly.
    DrillHudState hud;
    drillHudInit(hud, drills::kDrillWavedash, 0);
    drillHudCommitRep(hud, 4, 1, 1);
    CHECK_EQ(1u, static_cast<unsigned>(hud.totalAtt));
    CHECK_EQ(1u, static_cast<unsigned>(hud.totalHit));
    CHECK_EQ(1, static_cast<int>(hud.bestMetric));
    CHECK_EQ(static_cast<int>(kDrillGradePerfect), static_cast<int>(hud.lastGrade));

    // Preserve Dolphin DebugBlock RAM layouts bit-for-bit.
    CHECK_EQ(28u, static_cast<unsigned>(sizeof(DrillHudDebugBlock)));
    CHECK_EQ(152u, static_cast<unsigned>(sizeof(FloatPsDebugSlot)));
    CHECK_EQ(152u, static_cast<unsigned>(sizeof(PPlusTechDebugSlot)));
    CHECK_EQ(48u, static_cast<unsigned>(sizeof(ReactionTechchaseStats)));
    CHECK_EQ(32u, static_cast<unsigned>(sizeof(SnakeRecoveryStats)));
}

TEST(drill_hud, footstool_lock_updates_best_metric_without_double_counting_rep)
{
    DrillHudState hud;
    drillHudInit(hud, drills::kDrillFootstool, 0);
    FootstoolAgtState fa;
    memset(&fa, 0, sizeof(fa));
    DrillEngineFeed feed = emptyFeed();
    feed.fa = &fa;
    drillHudSyncBaselines(hud, feed);

    // 1. Airborne footstool commits 1 rep.
    fa.footstoolCount = 1u;
    fa.lastFootstool.outcome = kFootstoolAirborne;
    CHECK(drillHudStep(hud, feed));
    CHECK_EQ(1, static_cast<int>(hud.repsDone));
    CHECK_EQ(1, static_cast<int>(hud.repsHit));
    CHECK_EQ(0, static_cast<int>(hud.bestMetric));

    // 2. Follow-up jab lock updates feedback & Best Lock Chain WITHOUT adding a 2nd rep!
    fa.lockCount = 1u;
    CHECK(drillHudStep(hud, feed));
    CHECK_EQ(1, static_cast<int>(hud.repsDone));
    CHECK_EQ(1, static_cast<int>(hud.repsHit));
    CHECK_EQ(1, static_cast<int>(hud.bestMetric));
    CHECK(strcmp(hud.lastFeedback, "FOOTSTOOL LOCK!") == 0);
}

TEST(drill_hud, float_djc_waits_for_landing_outcome_and_grades_missed_lc)
{
    DrillHudState hud;
    drillHudInit(hud, drills::kDrillFloatDjc, 0);
    FloatDjcSlot fd;
    floatDjcResetAll(fd);
    fd.lastFtKind = kDrillFtYoshi;
    DrillEngineFeed feed = emptyFeed();
    feed.fd = &fd;
    drillHudSyncBaselines(hud, feed);

    // 1. DJC starts in midair (Attack_Air): must NOT commit a rep/streak while pending.
    fd.stats.djcAttempts = 1u;
    fd.djcLandingArmed = true;
    fd.last.djcGrade = kDjcInstant;
    fd.last.djcFrame = 1;
    fd.last.djcLandOutcome = kDjcLandPending;
    fd.last.djcEventFrame = 100;
    CHECK(!drillHudStep(hud, feed));
    CHECK_EQ(0u, static_cast<unsigned>(hud.totalAtt));
    CHECK_EQ(0u, static_cast<unsigned>(hud.streakFull));

    // 2. Whiffing the L-cancel on landing must grade as a MISS (not a green streak).
    fd.djcLandingArmed = false;
    fd.last.djcLandOutcome = kDjcLandLCancelMiss;
    CHECK(drillHudStep(hud, feed));
    CHECK_EQ(1u, static_cast<unsigned>(hud.totalAtt));
    CHECK_EQ(0u, static_cast<unsigned>(hud.totalHit));
    CHECK_EQ(0u, static_cast<unsigned>(hud.streakFull));
    CHECK_EQ(static_cast<int>(kDrillGradeMiss), static_cast<int>(hud.lastGrade));
    CHECK(strcmp(hud.lastFeedback, "MISSED L-CANCEL") == 0);

    // 3. Clean Autocancel / L-Cancel Instant DJCs commit on landing and populate Instant highlight.
    fd.stats.djcAttempts = 2u;
    fd.djcLandingArmed = true;
    fd.last.djcGrade = kDjcInstant;
    fd.last.djcFrame = 2;
    fd.last.djcLandOutcome = kDjcLandPending;
    fd.last.djcEventFrame = 140;
    CHECK(!drillHudStep(hud, feed));
    fd.djcLandingArmed = false;
    fd.last.djcLandOutcome = kDjcLandAutocancel;
    CHECK(drillHudStep(hud, feed));
    CHECK_EQ(2u, static_cast<unsigned>(hud.totalAtt));
    CHECK_EQ(1u, static_cast<unsigned>(hud.totalHit));
    CHECK_EQ(1u, static_cast<unsigned>(hud.streakFull));
    CHECK_EQ(static_cast<int>(kDrillGradePerfect), static_cast<int>(hud.lastGrade));

    fd.stats.djcAttempts = 3u;
    fd.djcLandingArmed = false;
    fd.last.djcGrade = kDjcInstant;
    fd.last.djcFrame = 1;
    fd.last.djcLandOutcome = kDjcLandLCancelOk;
    fd.last.djcEventFrame = 180;
    CHECK(drillHudStep(hud, feed));
    CHECK_EQ(2u, static_cast<unsigned>(hud.streakFull));

    char hl[kDrillHighlightBuf];
    drillHudFormatHighlight(hud, hl, sizeof(hl));
    CHECK(strcmp(hl, "2 Instant") == 0);

    // 4. AirborneEnd low-rising DJC commits as Good; interrupted pending DJC is ignored cleanly.
    fd.stats.djcAttempts = 4u;
    fd.djcLandingArmed = false;
    fd.last.djcGrade = kDjcLowRising;
    fd.last.djcFrame = 4;
    fd.last.djcLandOutcome = kDjcLandAirborneEnd;
    fd.last.djcEventFrame = 220;
    CHECK(drillHudStep(hud, feed));
    CHECK_EQ(static_cast<int>(kDrillGradeGood), static_cast<int>(hud.lastGrade));
    CHECK_EQ(3u, static_cast<unsigned>(hud.streakFull));

    fd.stats.djcAttempts = 5u;
    fd.djcLandingArmed = false;
    fd.last.djcLandOutcome = kDjcLandPending;
    CHECK(!drillHudStep(hud, feed));
    CHECK_EQ(4u, static_cast<unsigned>(hud.totalAtt));
}

TEST(drill_hud, float_djc_best_act_frame_and_ganondorf_dmf_labeling)
{
    DrillHudState hud;
    drillHudInit(hud, drills::kDrillFloatDjc, 0);
    FloatDjcSlot fd;
    floatDjcResetAll(fd);
    DrillEngineFeed feed = emptyFeed();
    feed.fd = &fd;
    drillHudSyncBaselines(hud, feed);

    char hl[kDrillHighlightBuf];
    drillHudFormatHighlight(hud, hl, sizeof(hl));
    CHECK(strcmp(hl, "--") == 0);

    // Ganondorf Dead Man's Float (ftKind 0x14): distinct from Peach Float & Mewtwo Hover.
    fd.lastFtKind = kDrillFtGanondorf;
    fd.stats.fcAttempts = 1u;
    fd.last.fcOutcome = kFcSuccess;
    fd.last.fcIsHover = 0;
    fd.last.fcTechKind = kFcTechDeadMansFloat;
    fd.last.fcActFrame = 0;
    fd.last.fcEventFrame = 100;
    CHECK_EQ(static_cast<int>(kFcTechDeadMansFloat), static_cast<int>(floatTechKindFor(fd)));
    CHECK(drillHudStep(hud, feed));
    CHECK(strcmp(hud.lastFeedback, "DEAD MAN'S FLOAT") == 0);
    // Before acting out of Landing, no Act frame is faked.
    drillHudFormatHighlight(hud, hl, sizeof(hl));
    CHECK(strcmp(hl, "--") == 0);

    // Acting out of Landing on frame 3 records Act f3 in End Modal highlight.
    fd.last.fcActFrame = 3;
    fd.stats.bestActFrame = 3;
    drillHudStep(hud, feed);
    drillHudFormatHighlight(hud, hl, sizeof(hl));
    CHECK(strcmp(hl, "Act f3") == 0);

    // Faster Act f1 improves highlight to Act f1, and subsequent Instant DJC never overwrites it.
    fd.lastFtKind = kDrillFtPeach;
    fd.stats.fcAttempts = 2u;
    fd.last.fcOutcome = kFcSuccess;
    fd.last.fcTechKind = kFcTechFloat;
    fd.last.fcActFrame = 1;
    fd.last.fcEventFrame = 200;
    fd.stats.bestActFrame = 1;
    CHECK(drillHudStep(hud, feed));
    drillHudFormatHighlight(hud, hl, sizeof(hl));
    CHECK(strcmp(hl, "Act f1") == 0);

    fd.stats.djcAttempts = 1u;
    fd.last.djcGrade = kDjcInstant;
    fd.last.djcFrame = 1;
    fd.last.djcLandOutcome = kDjcLandLCancelOk;
    fd.last.djcEventFrame = 250;
    CHECK(drillHudStep(hud, feed));
    drillHudFormatHighlight(hud, hl, sizeof(hl));
    CHECK(strcmp(hl, "Act f1") == 0);

    // Retry resets highlight cleanly and ignores stale pre-retry fcEventFrame.
    drillHudRetry(hud);
    drillHudSyncBaselines(hud, feed);
    drillHudStep(hud, feed);
    drillHudFormatHighlight(hud, hl, sizeof(hl));
    CHECK(strcmp(hl, "--") == 0);

    // 10-cell timing pointer clamping (1..10 -> 0..9, 0 -> -1, 15 -> 9).
    CHECK_EQ(-1, floatDjcTimingPointerCell(0));
    CHECK_EQ(0, floatDjcTimingPointerCell(1));
    CHECK_EQ(4, floatDjcTimingPointerCell(5));
    CHECK_EQ(9, floatDjcTimingPointerCell(10));
    CHECK_EQ(9, floatDjcTimingPointerCell(15));
}

TEST(drill_hud, footstool_remaining_lockout_math_and_lock_elapsed_frames)
{
    // Remaining frames before P+'s 20f taunt lockout expires: 20 - laBasic82, clamped [1..20].
    CHECK_EQ(20, footstoolLockoutRemaining(0));
    CHECK_EQ(19, footstoolLockoutRemaining(1));
    CHECK_EQ(8, footstoolLockoutRemaining(12));
    CHECK_EQ(1, footstoolLockoutRemaining(19));
    CHECK_EQ(1, footstoolLockoutRemaining(20));

    DrillHudState hud;
    drillHudInit(hud, drills::kDrillFootstool, 0);
    FootstoolAgtState fa;
    footstoolAgtReset(fa);
    DrillEngineFeed feed = emptyFeed();
    feed.fa = &fa;
    drillHudSyncBaselines(hud, feed);

    // Taunt lockout with LA-Basic[82] = 12 (8 frames remaining) reports -8f, NOT 12f!
    fa.failLockoutCount = 1u;
    fa.lastFootstool.outcome = kFootstoolFailTauntLockout;
    fa.lastFootstool.tauntLockoutFrames = 12;
    CHECK(drillHudStep(hud, feed));
    CHECK_EQ(static_cast<int>(kDrillGradeMiss), static_cast<int>(hud.lastGrade));
    CHECK(strcmp(hud.lastFeedback, "LOCKOUT -8f") == 0);

    // End-to-end footstoolAgtStep lock hit tracks exact elapsed frames from Tread_Jump -> lock hit.
    FootstoolAgtFrameInput in;
    memset(&in, 0, sizeof(in));
    in.frame = 100;
    in.selfSlot = 0;
    in.airborne = 1;
    in.status = game::kStatusTreadJump;
    in.statusFlags0 = kFaShortHopFlagBit;
    in.laBasic82 = 25;
    in.eventCount = 1;
    in.events[0].status = game::kStatusTreadJump;
    in.events[0].prev = game::kStatusJump;
    in.opponentCount = 1;
    in.opponents[0].slot = 1;
    in.opponents[0].status = game::kStatusTreadDamageAir;
    in.opponents[0].airborne = 1;
    footstoolAgtStep(fa, in);
    CHECK_EQ(1, static_cast<int>(fa.lastFootstool.shortHop));
    CHECK_EQ(0, static_cast<int>(fa.lastFootstool.lockElapsedFrames));

    memset(&in, 0, sizeof(in));
    in.frame = 112;
    in.selfSlot = 0;
    in.opponentCount = 1;
    in.opponents[0].slot = 1;
    in.opponents[0].status = game::kStatusDown;
    footstoolAgtStep(fa, in);
    CHECK_EQ(1, static_cast<int>(fa.lastFootstool.victimMissedTech));

    memset(&in, 0, sizeof(in));
    in.frame = 118;
    in.selfSlot = 0;
    in.attackActive = 1;
    in.hitDealt = 1;
    in.hitDealtTarget = 1;
    in.opponentCount = 1;
    in.opponents[0].slot = 1;
    in.opponents[0].status = game::kStatusDownDamage;
    in.opponents[0].hitReceived = 1;
    in.opponents[0].lastReceivedOther = 0;
    footstoolAgtStep(fa, in);
    CHECK_EQ(1, static_cast<int>(fa.lastFootstool.footstoolLockHit));
    CHECK_EQ(18, static_cast<int>(fa.lastFootstool.lockElapsedFrames));
    CHECK_EQ(1u, fa.lockCount);
}

TEST(drill_hud, amber_colorblind_remap_preserves_distinct_okay_grade)
{
    CHECK_EQ(0xFA961CFFu, ui::remapGradeColor(0xFA961CFFu, main::kColorblindOff));
    for (u8 m = main::kColorblindDeuteran; m < main::kColorblindCount; m++)
    {
        gfx::Rgba remapped = ui::remapGradeColor(0xFA961CFFu, m);
        CHECK_EQ(ui::gradeColor(ui::kGradeOkay, m), remapped);
        CHECK(remapped != ui::gradeColor(ui::kGradeBad, m));
    }
}

TEST(drill_hud, dpad_diagonal_reject_blocks_rocked_down_into_left_or_right)
{
    const u32 kAll = 0x0Fu;
    const u32 kLeft = 0x01u;
    const u32 kRight = 0x02u;
    const u32 kDown = 0x04u;
    const u32 kUp = 0x08u;

    // Clean bare presses fire.
    CHECK(drillDpadCleanEdge(kLeft, kLeft, kLeft, kAll));
    CHECK(drillDpadCleanEdge(kRight, kRight, kRight, kAll));
    // Non-D-pad buttons (e.g. L modifier for Footstool / Item Training) are untouched.
    CHECK(drillDpadCleanEdge(kLeft, kLeft | 0x40u, kLeft, kAll));

    // Rocking D-Pad Down into Left/Right, or any other D-pad diagonal, is strictly rejected.
    CHECK(!drillDpadCleanEdge(kLeft, kLeft | kDown, kLeft, kAll));
    CHECK(!drillDpadCleanEdge(kLeft, kLeft | kUp, kLeft, kAll));
    CHECK(!drillDpadCleanEdge(kLeft, kLeft | kRight, kLeft, kAll));
    CHECK(!drillDpadCleanEdge(kRight, kRight | kDown, kRight, kAll));
    CHECK(!drillDpadCleanEdge(kRight, kRight | kUp, kRight, kAll));
    // No rising edge -> false.
    CHECK(!drillDpadCleanEdge(0u, kLeft, kLeft, kAll));
}

TEST(drill_hud, wavedash_short_hop_1f_grace_truthful_timing_and_separate_zone)
{
    // Settings bit default: Short-Hop 1f Grace defaults On (bit clear) and toggles cleanly.
    main::Settings s;
    memset(&s, 0, sizeof(s));
    CHECK(main::wdShortHopGraceEnabled(s));
    s.osdPresets.flags |= main::kOsdFlagWdNoShGrace;
    CHECK(!main::wdShortHopGraceEnabled(s));

    // 1. Short-hop 1f Late (jumpsquatToDodge == 2, shortHop == 1):
    //    Grace On -> Perfect grade & streak, YET honest "WAVEDASH f2" / "1f Late" text!
    WdCoreState wd;
    wdCoreResetAll(wd);
    WdFrameInput wi;
    memset(&wi, 0, sizeof(wi));
    wi.frame = 10;
    wi.status = game::kStatusJumpSquat;
    wi.eventCount = 1;
    wi.events[0].status = game::kStatusJumpSquat;
    wi.events[0].prev = game::kStatusWait;
    wdCoreStep(wd, wi);

    memset(&wi, 0, sizeof(wi));
    wi.frame = 13;
    wi.status = game::kStatusJump;
    wi.eventCount = 1;
    wi.events[0].status = game::kStatusJump;
    wi.events[0].prev = game::kStatusJumpSquat;
    wi.events[0].flags = kWdCoreShortHopFlag;
    wdCoreStep(wd, wi);

    memset(&wi, 0, sizeof(wi));
    wi.frame = 14; // jumpsquatToDodge = 14 - 13 + 1 = 2 (1f Late)
    wi.status = game::kStatusLandingFallSpecial;
    wi.stickX = 0.90f;
    wi.stickY = -0.35f;
    wi.eventCount = 2;
    wi.events[0].status = game::kStatusEscapeAir;
    wi.events[0].prev = game::kStatusJump;
    wi.events[1].status = game::kStatusLandingFallSpecial;
    wi.events[1].prev = game::kStatusEscapeAir;
    wdCoreStep(wd, wi);

    memset(&wi, 0, sizeof(wi));
    wi.frame = 24;
    wi.status = game::kStatusWait;
    wi.x = 18.0f;
    wi.eventCount = 1;
    wi.events[0].status = game::kStatusWait;
    wi.events[0].prev = game::kStatusLandingFallSpecial;
    CHECK(wdCoreStep(wd, wi));
    CHECK_EQ(1, static_cast<int>(wd.last.shortHop));
    CHECK_EQ(2, static_cast<int>(wd.last.jumpsquatToDodge));
    CHECK(wdIsPerfectTiming(wd.last, true));
    CHECK(!wdIsPerfectTiming(wd.last, false));
    CHECK_EQ(1u, static_cast<unsigned>(wd.stats.wdPerfect));

    DrillHudState hud;
    drillHudInit(hud, drills::kDrillWavedash, 0);
    DrillEngineFeed feed = emptyFeed();
    feed.wd = &wd;
    feed.wdNoShortHopGrace = 0u; // Grace On
    CHECK(drillHudStep(hud, feed));
    CHECK_EQ(static_cast<int>(kDrillGradePerfect), static_cast<int>(hud.lastGrade));
    // Honest timing readout: NEVER falsified to "PERFECT f1"!
    CHECK(strstr(hud.lastFeedback, "f2") != NULL);
    CHECK(strstr(hud.lastFeedback, "PERFECT f1") == NULL);

    WdPanelBTiming pt = classifyWdPanelBTiming(wd.last, true);
    CHECK_EQ(1, static_cast<int>(pt.kind));       // 1 = "Nf Late"
    CHECK_EQ(1, static_cast<int>(pt.lateFrames)); // "1f Late", NEVER "Perfect f1"!
    CHECK_EQ(static_cast<int>(kDrillGradePerfect), static_cast<int>(pt.grade));

    // 2. Grace Off: same short-hop f2 grades Good (not Perfect).
    drillHudInit(hud, drills::kDrillWavedash, 0);
    feed.wdNoShortHopGrace = 1u;
    CHECK(drillHudStep(hud, feed));
    CHECK_EQ(static_cast<int>(kDrillGradeGood), static_cast<int>(hud.lastGrade));
    WdPanelBTiming ptOff = classifyWdPanelBTiming(wd.last, false);
    CHECK_EQ(static_cast<int>(kDrillGradeGood), static_cast<int>(ptOff.grade));

    // 3. Full-hop f2 NEVER gets short-hop grace even when Grace is On!
    WdResult fullHop = wd.last;
    fullHop.shortHop = 0u;
    CHECK(!wdIsPerfectTiming(fullHop, true));

    // 4. Target Zone outcome NEVER overwrites Panel B truthful Timing; Zone uses plain Smash words.
    WdResult f1Res = wd.last;
    f1Res.jumpsquatToDodge = 1;
    WdPanelBTiming ptF1 = classifyWdPanelBTiming(f1Res, true);
    CHECK_EQ(0, static_cast<int>(ptF1.kind)); // 0 = Perfect f1
    CHECK_EQ(static_cast<int>(kDrillGradePerfect), static_cast<int>(ptF1.grade));

    u8 zGrade = 0u;
    CHECK_EQ(1, static_cast<int>(classifyWdZonePanelB(1u, 1u, zGrade)));
    CHECK_EQ(static_cast<int>(kDrillGradePerfect), static_cast<int>(zGrade));
    CHECK_EQ(2, static_cast<int>(classifyWdZonePanelB(2u, 1u, zGrade)));
    CHECK_EQ(static_cast<int>(kDrillGradeMiss), static_cast<int>(zGrade));
    CHECK_EQ(3, static_cast<int>(classifyWdZonePanelB(3u, 1u, zGrade)));
    CHECK_EQ(static_cast<int>(kDrillGradeMiss), static_cast<int>(zGrade));
    CHECK_EQ(0, static_cast<int>(classifyWdZonePanelB(0u, 0u, zGrade)));
    CHECK_EQ(static_cast<int>(kDrillGradeNone), static_cast<int>(zGrade));

    // Feedback text for zone misses says "TOO SHORT" / "TOO FAR" (zero "OVERSHOOT").
    drillHudInit(hud, drills::kDrillWavedash, 0);
    feed.wdNoShortHopGrace = 0u;
    feed.wdZoneActive = 1u;
    feed.wdZoneAttempts = 1u;
    feed.wdZoneOutcome = 3u;
    CHECK(drillHudStep(hud, feed));
    CHECK(strcmp(hud.lastFeedback, "TOO FAR") == 0);
    CHECK(strstr(hud.lastFeedback, "OVERSHOOT") == NULL);

    drillHudInit(hud, drills::kDrillWavedash, 0);
    feed.wdZoneAttempts = 1u;
    feed.wdZoneOutcome = 2u;
    CHECK(drillHudStep(hud, feed));
    CHECK(strcmp(hud.lastFeedback, "TOO SHORT") == 0);
}

TEST(drill_hud, ledgedash_fast_tw_and_aerial_interrupt_grading_and_bar)
{
    DrillHudState hud;
    drillHudInit(hud, drills::kDrillLedgedash, 0);
    LedgeCoreState ledge;
    ledgeCoreResetAll(ledge);
    DrillEngineFeed f = emptyFeed();
    f.ledge = &ledge;
    drillHudSyncBaselines(hud, f);

    // (a) <100% TW -> Wavedash with +10f GALINT: success, streak++, bestMetric=10, "TW +10f", no miss.
    ledge.seq++;
    memset(&ledge.last, 0, sizeof(ledge.last));
    ledge.last.outcome = kLedgeOutcomeTourneyWinner;
    ledge.last.tourneyWinnerSlow = 0;
    ledge.last.noXlu = 0;
    ledge.last.galint = 10;
    ledge.last.dropFrame = 1;
    CHECK(drillHudStep(hud, f));
    CHECK(hud.lastGrade == kDrillGradePerfect || hud.lastGrade == kDrillGradeGood);
    CHECK_EQ(1, static_cast<int>(hud.streak));
    CHECK_EQ(1, static_cast<int>(hud.repsHit));
    CHECK_EQ(10, static_cast<int>(hud.bestMetric));
    CHECK(strcmp(hud.lastFeedback, "TW +10f") == 0);

    // Fast TW bar view keeps GALINT cells visible and grades Good (no red Tourney W. override).
    u8 rawTw[14] = {
        game::kCellLedge, game::kCellJump, game::kCellJump, game::kCellAirdodge,
        game::kCellLanding, game::kCellLanding, game::kCellLanding, game::kCellLanding,
        game::kCellLanding, game::kCellLanding, game::kCellLanding, game::kCellLanding,
        game::kCellLanding, game::kCellLanding
    };
    ui::LedgeHudInput lin;
    memset(&lin, 0, sizeof(lin));
    lin.rawCells = rawTw;
    lin.rawCount = 14;
    lin.galint = 10;
    lin.ledgeFrames = 1;
    lin.specialOutcome = ui::kLedgeSpecialNone;
    ui::LedgeHudView vTwOk;
    ui::buildLedgeHudView(lin, vTwOk);
    CHECK_EQ(static_cast<int>(ui::kLedgeGradeGood), static_cast<int>(vTwOk.resultGrade));
    CHECK_EQ(14, static_cast<int>(vTwOk.runMin[3]));
    CHECK_EQ(23, static_cast<int>(vTwOk.runMax[3]));
    CHECK_EQ(static_cast<int>(ui::kLedgeTokGalint), static_cast<int>(vTwOk.cells[14]));

    // (c) Aerial Interrupt (LandedNoDodge +5f GALINT): success, streak++, no miss.
    ledge.seq++;
    memset(&ledge.last, 0, sizeof(ledge.last));
    ledge.last.outcome = kLedgeOutcomeLandedNoDodge;
    ledge.last.galint = 5;
    ledge.last.noXlu = 0;
    ledge.last.dropFrame = 1;
    CHECK(drillHudStep(hud, f));
    CHECK_EQ(static_cast<int>(kDrillGradeGood), static_cast<int>(hud.lastGrade));
    CHECK_EQ(2, static_cast<int>(hud.streak));
    CHECK_EQ(2, static_cast<int>(hud.repsHit));
    CHECK(strcmp(hud.lastFeedback, "GALINT +5f INVULN") == 0);

    // (b) Failed TW (0f GALINT) and slow (>=100%) TW -> red fail + miss event, streak resets.
    ledge.seq++;
    memset(&ledge.last, 0, sizeof(ledge.last));
    ledge.last.outcome = kLedgeOutcomeTourneyWinner;
    ledge.last.tourneyWinnerSlow = 0;
    ledge.last.galint = 0;
    CHECK(drillHudStep(hud, f));
    CHECK_EQ(static_cast<int>(kDrillGradeMiss), static_cast<int>(hud.lastGrade));
    CHECK_EQ(0, static_cast<int>(hud.streak));
    CHECK(strcmp(hud.lastFeedback, "TOURNEY WINNER") == 0);

    ledge.seq++;
    memset(&ledge.last, 0, sizeof(ledge.last));
    ledge.last.outcome = kLedgeOutcomeTourneyWinner;
    ledge.last.tourneyWinnerSlow = 1;
    ledge.last.galint = 4;
    CHECK(drillHudStep(hud, f));
    CHECK_EQ(static_cast<int>(kDrillGradeMiss), static_cast<int>(hud.lastGrade));
    CHECK_EQ(0, static_cast<int>(hud.streak));
    CHECK(strcmp(hud.lastFeedback, "TOURNEY WINNER") == 0);

    lin.specialOutcome = ui::kLedgeSpecialTourneyWinner;
    ui::LedgeHudView vTwBad;
    ui::buildLedgeHudView(lin, vTwBad);
    CHECK_EQ(static_cast<int>(ui::kLedgeGradeBad), static_cast<int>(vTwBad.resultGrade));
    CHECK_EQ(-1, static_cast<int>(vTwBad.runMin[3]));

    // (d) LandedNoDodge with 0f GALINT -> miss event.
    ledge.seq++;
    memset(&ledge.last, 0, sizeof(ledge.last));
    ledge.last.outcome = kLedgeOutcomeLandedNoDodge;
    ledge.last.galint = 0;
    CHECK(drillHudStep(hud, f));
    CHECK_EQ(static_cast<int>(kDrillGradeMiss), static_cast<int>(hud.lastGrade));
    CHECK(strcmp(hud.lastFeedback, "NO AIRDODGE") == 0);
}
