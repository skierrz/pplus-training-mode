#pragma once

#include <string.h>
#include <types.h>

#include "extra/drill_lcancel_core.h"
#include "shared/game/status_ids.h"
#include "shared/math_util.h"

// Lean C++03 Project+ 3.2.1b hitlag L-Cancel evaluator and unified Splice-at-K
// timeline adapter (zero UI/GX, zero heap, zero libm, <= 27 display cells).
//
// Verified P+ 3.2.1b ground-truth rules (Source/Project+/L-Cancel.asm):
//  - Counter LA-Basic[90] (0x1000005A):
//      * initStatus ($80874314): sets 0, then 7 on physical trigger.
//      * execStatus ($80874318, prevHitlag <= 1): sets 7 on trigger, else -1.
//      * execStop ($8087431C, prevHitlag > 1, P = N - 1 frames): sets 8 on
//        trigger or sticky hold; never decrements.
//      * Landing ($8087459C, 0x33 -> 0x18): manual hit iff LA-Basic[90] > 0;
//        else falls back to ALC rule bit 0x01.
//  - Sticky digital hold: holding digital L/R/Z across hit frame H -> H+1
//    (N >= 2) keeps (getButton & getTrigger) & 0x8 true in execStop, upgrading
//    LA-Basic[90] 7 -> 8 (+1 frame). Analog light-press (LA-Basic[77] == 1) is
//    a 1-frame pulse and does NOT receive the 7 -> 8 bonus.
//  - Splice-at-K: hitlag run i with K_i non-stop frames remaining through L:
//      * K_i <= 7 splices inside the 7f green window (+P_i valid frames).
//      * K_i >= 8 splices inside the Early zone (0 extra valid frames).
namespace tm {
namespace extra {
    enum {
        kLcHitlagMaxRuns = 6,
        kLcTimelineMaxCells = 27,
        kLcTimelineDefaultPad = 7,
        kLcTimelineTrimPad = 4,
        kLcTimelineTrimTrigger = 4,
        kLcTokenMaxLen = 12
    };

    enum LcHitlagPressPhase {
        kLcPhaseNone = 0,
        kLcPhaseNoHitlag = 1,
        kLcPhaseBeforeHitlag = 2,
        kLcPhaseHitFrameHeld = 3,
        kLcPhaseInHitlag = 4,
        kLcPhaseAfterHitlag = 5
    };

    enum LcSpliceCellKind {
        kLcCellEarly = 0,        // Crimson
        kLcCellEarlyHitlag = 1,  // Crimson + dim Ice-White frost
        kLcCellWindow = 2,       // Emerald
        kLcCellWindowHitlag = 3, // Emerald + crisp Ice-White frost
        kLcCellLate = 4          // Crimson
    };

    enum LcHitlagGrade {
        kLcGradeRed = 0,
        kLcGradeGold = 1,
        kLcGradeEmerald = 2,
        kLcGradeNeutral = 3
    };

    struct LcHitlagRun {
        s32 startWallFrame;
        u16 nonStopBefore;
        u16 kAfter;
        u8 pausedFrames;
        u8 extendsWindow;
        u8 context;
        u8 _pad;
    };

    struct LcHitlagInput {
        s32 frame;
        s16 status;
        s16 prevStatus;
        s16 motionKind;
        s16 hitlag;
        s16 prevHitlagOverride;
        s32 lCancelCounter;        // live LA-Basic[90] when hasLiveCounter != 0
        s32 analogLRState;         // LA-Basic[77] (1 = fresh analog press >= 0.3f)
        u8 digitalGuardEdge;       // fresh digital Guard/Z rising edge
        u8 digitalGuardHeld;       // digital Guard/Z currently held
        u8 digitalAttackEdge;      // fresh digital Attack rising edge (Z detection)
        u8 controllerTriggerGuard; // optional live (getButton & getTrigger) & 0x8 != 0
        u8 hasControllerTrigger;
        u8 hasLiveCounter;
        u8 hasPrevHitlagOverride;
        u8 attackActive;
        u8 dealtHit;
        u8 dealtShield;
        u8 autoLCancelActive;
        u8 eventCount;
        LcStatusEv events[kLcCoreMaxEvents];
    };

    struct LcHitlagEvalResult {
        s32 doneFrame;
        s32 pressWallFrame;
        s32 landingCounter;
        s32 simulatedCounter;
        u8 outcome;            // LcOutcome
        u8 pressPhase;         // LcHitlagPressPhase
        u8 context;            // LcContext
        u8 inputKind;          // LcInputKind
        u8 lightPress;
        u8 zPress;
        u8 autoLCancelActive;
        u8 stickyBonusApplied;
        u8 stickySavedAttempt;
        u8 hitlagRunCount;
        s16 motionKind;
        s16 pressFrame;
        s16 earlyNonHitlagFrames;
        s16 lateFrames;
        s16 totalPausedFrames;
        s16 windowHitlagFrames;
        s16 earlyHitlagFrames;
        s16 validWindowFrames; // 7 + windowHitlagFrames
        LcHitlagRun runs[kLcHitlagMaxRuns];
    };

    // Compact unified Splice-at-K bar layout consumed by both timing_meter.cpp
    // and drill_hud.cpp. Strictly capped at <= 27 cells for 4:3 / 480i CRT clarity.
    struct LcSpliceTimeline {
        u8 cells[kLcTimelineMaxCells]; // LcSpliceCellKind
        u8 cellCount;
        u8 earlyPad;
        u8 latePad;
        s8 pressCellIndex;      // -1 when no press or autocancel
        u8 landingSeamIndex;    // 14 on whiff (7 Early | 7 Window | [Seam] | 7 Late)
        u8 validWindowFrames;   // 7 + windowHitlagFrames
        u8 hitlagFrames;        // total paused execStop frames P
        u8 windowHitlagFrames;  // paused frames spliced inside K <= 7
        u8 earlyHitlagFrames;   // paused frames spliced in K >= 8
        u8 stickyBonus;         // 1 if 7 -> 8 digital hold bonus applied
        u8 pressClamped;        // 1 if press marker clamped to bar edge
        u8 displayCompressed;   // 1 if extreme P > 12 hitlag display was compressed
        u8 grade;               // LcHitlagGrade
        char token[kLcTokenMaxLen];
    };

    struct LcHitlagAdapterState {
        u8 inAerial;
        u8 pressedInAerial;
        u8 pressInputKind;
        u8 pressWasExecStop;
        u8 stickyBonusApplied;
        u8 pressedOnHitFrame;
        u8 aerialContext;
        u8 inHitlagRun;
        s8 activeRunIdx;
        u8 hitlagRunCount;
        u8 simStickyGuard;
        u8 prevWasExecStop;
        u8 lastHitContext;
        u8 lateWatchActive;
        u8 hasPrevFrame;
        u8 _pad;
        s16 aerialMotionKind;
        s16 prevHitlag;
        u16 totalNonStop;
        u16 pressNonStopIdx;
        s32 pressWallFrame;
        s32 lateWatchStart;
        s32 simCounter;
        s32 prevLiveCounter;
        LcHitlagRun runs[kLcHitlagMaxRuns];
        u32 seq;
        LcHitlagEvalResult last;
        LcStats stats;
    };

#ifdef __MWERKS__
#define TM_LCA_FN static
#pragma dont_inline on
#else
#define TM_LCA_FN inline
#endif
    TM_LCA_FN bool lcAdapterIsExecStop(s16 prevHitlag)
    {
        return prevHitlag > 1;
    }

    TM_LCA_FN u8 lcAdapterDetectTrigger(const LcHitlagInput& in)
    {
        if (in.digitalGuardEdge != 0 && in.digitalAttackEdge != 0)
        {
            return kLcInputZPress;
        }
        if (in.digitalGuardEdge != 0)
        {
            return kLcInputDigital;
        }
        if (in.analogLRState == 1)
        {
            return kLcInputLightPress;
        }
        return kLcInputNone;
    }

    TM_LCA_FN void lcAdapterResetActive(LcHitlagAdapterState& st)
    {
        st.inAerial = 0;
        st.pressedInAerial = 0;
        st.pressInputKind = kLcInputNone;
        st.pressWasExecStop = 0;
        st.stickyBonusApplied = 0;
        st.pressedOnHitFrame = 0;
        st.aerialContext = kLcContextWhiff;
        st.inHitlagRun = 0;
        st.activeRunIdx = -1;
        st.hitlagRunCount = 0;
        st.simStickyGuard = 0;
        st.prevWasExecStop = 0;
        st.lastHitContext = kLcContextWhiff;
        st.aerialMotionKind = -1;
        st.totalNonStop = 0;
        st.pressNonStopIdx = 0;
        st.pressWallFrame = kLcCoreNoFrame;
        st.simCounter = 0;
        st.prevLiveCounter = 0;
        memset(st.runs, 0, sizeof(st.runs));
    }

    TM_LCA_FN void lcAdapterResetAll(LcHitlagAdapterState& st)
    {
        memset(&st, 0, sizeof(st));
        lcAdapterResetActive(st);
        st.lateWatchStart = kLcCoreNoFrame;
        st.last.doneFrame = kLcCoreNoFrame;
        st.last.pressWallFrame = kLcCoreNoFrame;
        st.last.motionKind = -1;
    }

    TM_LCA_FN void lcAdapterSetInput(LcHitlagEvalResult& r, u8 kind)
    {
        r.inputKind = kind;
        r.lightPress = static_cast<u8>(kind == kLcInputLightPress ? 1 : 0);
        r.zPress = static_cast<u8>(kind == kLcInputZPress ? 1 : 0);
    }

    TM_LCA_FN u8 lcAdapterOrDigital(u8 kind)
    {
        return kind != kLcInputNone ? kind : static_cast<u8>(kLcInputDigital);
    }

    TM_LCA_FN void lcAdapterWriteToken(char* dst, int cap, const char* s)
    {
        int i = 0;
        while (s[i] != '\0' && i < cap - 1)
        {
            dst[i] = s[i];
            i++;
        }
        dst[i] = '\0';
    }

    TM_LCA_FN int lcAdapterAppendUint(char* dst, int pos, int cap, int val)
    {
        char tmp[12];
        int n = 0;
        if (val < 0)
        {
            val = 0;
        }
        do
        {
            tmp[n++] = static_cast<char>('0' + (val % 10));
            val /= 10;
        } while (val > 0 && n < 10);
        while (n > 0 && pos < cap - 1)
        {
            dst[pos++] = tmp[--n];
        }
        dst[pos] = '\0';
        return pos;
    }

    TM_LCA_FN void lcAdapterAdvanceAerial(LcHitlagAdapterState& st,
                                       const LcHitlagInput& in,
                                       s16 prevHitlag,
                                       bool isInitFrame,
                                       bool isLandingFrame,
                                       s32 landingEvCounter,
                                       u8 physTrig)
    {
        const bool wasExecStop = (!isInitFrame) && lcAdapterIsExecStop(prevHitlag);
        const bool digitalHeld = (in.digitalGuardHeld != 0) || (in.digitalGuardEdge != 0);

        if (in.dealtHit != 0)
        {
            st.aerialContext = kLcContextHit;
            st.lastHitContext = kLcContextHit;
        }
        else if (in.dealtShield != 0)
        {
            if (st.aerialContext != kLcContextHit)
            {
                st.aerialContext = kLcContextShield;
            }
            st.lastHitContext = kLcContextShield;
        }
        else if ((in.attackActive != 0 || in.hitlag > 0) && st.aerialContext == kLcContextWhiff)
        {
            st.aerialContext = kLcContextHit;
            st.lastHitContext = kLcContextHit;
        }

        if (isInitFrame)
        {
            st.totalNonStop = 1;
            st.simCounter = 0;
            st.simStickyGuard = static_cast<u8>((in.digitalGuardEdge != 0 && digitalHeld) ? 1 : 0);
            const bool liveTrig = (in.hasLiveCounter != 0 && in.lCancelCounter >= kLcCoreWindowFrames);
            if (physTrig != kLcInputNone || liveTrig)
            {
                st.simCounter = kLcCoreWindowFrames;
                st.pressedInAerial = 1;
                st.pressInputKind = lcAdapterOrDigital(physTrig);
                st.pressWallFrame = in.frame;
                st.pressNonStopIdx = 0;
                st.pressWasExecStop = 0;
                st.stickyBonusApplied = 0;
                st.pressedOnHitFrame = static_cast<u8>(in.hitlag > 0 ? 1 : 0);
            }
        }
        else if (wasExecStop)
        {
            if (st.inHitlagRun == 0)
            {
                if (st.hitlagRunCount < kLcHitlagMaxRuns)
                {
                    const s8 idx = static_cast<s8>(st.hitlagRunCount++);
                    LcHitlagRun& run = st.runs[idx];
                    memset(&run, 0, sizeof(run));
                    run.startWallFrame = in.frame;
                    run.nonStopBefore = st.totalNonStop;
                    run.pausedFrames = 1;
                    run.context = (st.lastHitContext != kLcContextWhiff) ? st.lastHitContext : st.aerialContext;
                    st.activeRunIdx = idx;
                }
                else
                {
                    st.activeRunIdx = -1;
                }
                st.inHitlagRun = 1;
            }
            else if (st.activeRunIdx >= 0 && st.activeRunIdx < kLcHitlagMaxRuns
                     && st.runs[st.activeRunIdx].pausedFrames < 255)
            {
                st.runs[st.activeRunIdx].pausedFrames++;
            }

            if (in.digitalGuardEdge != 0)
            {
                st.simStickyGuard = 1;
            }

            const s32 obsCounter = isLandingFrame ? landingEvCounter : in.lCancelCounter;
            const bool allowTrig = (!isLandingFrame) || (in.hasLiveCounter == 0) || (landingEvCounter > 0);
            const bool stickyCond = (physTrig == kLcInputNone) && digitalHeld
                                    && (st.simStickyGuard != 0
                                        || (in.hasControllerTrigger != 0 && in.controllerTriggerGuard != 0));
            const bool liveJump8 = (in.hasLiveCounter != 0 && obsCounter == 8 && st.prevLiveCounter < 8);

            if (physTrig != kLcInputNone && allowTrig)
            {
                st.simCounter = 8;
                st.pressedInAerial = 1;
                st.pressInputKind = physTrig;
                st.pressWallFrame = in.frame;
                st.pressNonStopIdx = st.totalNonStop;
                st.pressWasExecStop = 1;
                st.stickyBonusApplied = 0;
                st.pressedOnHitFrame = 0;
            }
            else if (stickyCond && allowTrig)
            {
                if (st.simCounter < 8)
                {
                    st.simCounter = 8;
                    if (st.pressedInAerial != 0 && st.pressInputKind != kLcInputLightPress)
                    {
                        st.stickyBonusApplied = 1;
                        st.pressedOnHitFrame = 1;
                    }
                    else if (st.pressedInAerial == 0)
                    {
                        st.pressedInAerial = 1;
                        st.pressInputKind = kLcInputDigital;
                        st.pressWallFrame = in.frame;
                        st.pressNonStopIdx = st.totalNonStop;
                        st.pressWasExecStop = 1;
                    }
                }
            }
            else if (liveJump8 && allowTrig)
            {
                st.simCounter = 8;
                if (st.prevLiveCounter == kLcCoreWindowFrames && st.pressedInAerial != 0 && st.pressedOnHitFrame != 0
                    && digitalHeld && st.pressInputKind != kLcInputLightPress)
                {
                    st.stickyBonusApplied = 1;
                }
                else
                {
                    st.pressedInAerial = 1;
                    st.pressInputKind = kLcInputDigital;
                    st.pressWallFrame = in.frame;
                    st.pressNonStopIdx = st.totalNonStop;
                    st.pressWasExecStop = 1;
                    st.stickyBonusApplied = 0;
                }
            }
        }
        else
        {
            st.inHitlagRun = 0;
            st.activeRunIdx = -1;
            st.lastHitContext = kLcContextWhiff;
            st.totalNonStop++;
            st.simStickyGuard = static_cast<u8>((in.digitalGuardEdge != 0 && digitalHeld) ? 1 : 0);

            const s32 obsCounter = isLandingFrame ? landingEvCounter : in.lCancelCounter;
            const bool allowTrig = (!isLandingFrame) || (in.hasLiveCounter == 0) || (landingEvCounter > 0);
            const bool liveFresh7 = (in.hasLiveCounter != 0 && obsCounter == kLcCoreWindowFrames
                                     && !(st.prevWasExecStop != 0 && st.prevLiveCounter == 8));

            if ((physTrig != kLcInputNone || liveFresh7) && allowTrig)
            {
                st.simCounter = kLcCoreWindowFrames;
                st.pressedInAerial = 1;
                st.pressInputKind = lcAdapterOrDigital(physTrig);
                st.pressWallFrame = in.frame;
                st.pressNonStopIdx = static_cast<u16>(st.totalNonStop > 0 ? (st.totalNonStop - 1) : 0);
                st.pressWasExecStop = 0;
                st.stickyBonusApplied = 0;
                st.pressedOnHitFrame = static_cast<u8>((!isLandingFrame && in.hitlag > 0) ? 1 : 0);
            }
            else
            {
                st.simCounter--;
            }
        }

        st.prevLiveCounter = (in.hasLiveCounter != 0) ? (isLandingFrame ? landingEvCounter : in.lCancelCounter)
                                                      : st.simCounter;
        st.prevWasExecStop = static_cast<u8>(wasExecStop ? 1 : 0);
    }

    TM_LCA_FN void lcAdapterFinalizeRuns(const LcHitlagAdapterState& st, LcHitlagEvalResult& r)
    {
        r.hitlagRunCount = st.hitlagRunCount;
        s16 totalP = 0;
        s16 winP = 0;
        s16 earlyP = 0;
        for (u8 i = 0; i < st.hitlagRunCount && i < kLcHitlagMaxRuns; i++)
        {
            LcHitlagRun run = st.runs[i];
            run.kAfter = static_cast<u16>(st.totalNonStop >= run.nonStopBefore ? (st.totalNonStop - run.nonStopBefore) : 0);
            run.extendsWindow = static_cast<u8>(run.kAfter <= kLcCoreWindowFrames ? 1 : 0);
            r.runs[i] = run;
            totalP = static_cast<s16>(totalP + run.pausedFrames);
            if (run.extendsWindow != 0)
            {
                winP = static_cast<s16>(winP + run.pausedFrames);
            }
            else
            {
                earlyP = static_cast<s16>(earlyP + run.pausedFrames);
            }
        }
        r.totalPausedFrames = totalP;
        r.windowHitlagFrames = winP;
        r.earlyHitlagFrames = earlyP;
        r.validWindowFrames = static_cast<s16>(kLcCoreWindowFrames + winP);
    }

    // Steps one finished game frame. Returns true when an L-cancel result is
    // emitted or upgraded (kLcMissNoPress -> kLcMissLate).
    TM_LCA_FN bool lcHitlagAdapterStep(LcHitlagAdapterState& st, const LcHitlagInput& in, bool* isNewLandingOut = NULL)
    {
        if (isNewLandingOut != NULL)
        {
            *isNewLandingOut = false;
        }
        const int n = in.eventCount < kLcCoreMaxEvents ? static_cast<int>(in.eventCount) : kLcCoreMaxEvents;
        const u8 physTrig = lcAdapterDetectTrigger(in);
        const s16 prevHitlag = (in.hasPrevHitlagOverride != 0)
                                   ? in.prevHitlagOverride
                                   : static_cast<s16>(st.hasPrevFrame != 0 ? st.prevHitlag : 0);
        bool emitted = false;

        if (st.lateWatchActive != 0)
        {
            const s32 dt = in.frame - st.lateWatchStart;
            if (in.status != game::kStatusLandingAttackAir || dt > kLcCoreLateMaxFrames)
            {
                st.lateWatchActive = 0;
            }
            else if (dt >= 1 && physTrig != kLcInputNone)
            {
                st.last.outcome = kLcMissLate;
                st.last.lateFrames = static_cast<s16>(dt);
                lcAdapterSetInput(st.last, physTrig);
                st.stats.lateMisses++;
                st.lateWatchActive = 0;
                st.seq++;
                emitted = true;
            }
        }

        bool aerial = (st.inAerial != 0) || (in.prevStatus == game::kStatusAttackAir);
        bool startedThisFrame = false;
        bool advancedThisFrame = false;

        if (aerial && st.inAerial == 0)
        {
            lcAdapterResetActive(st);
            st.inAerial = 1;
            st.aerialMotionKind = in.motionKind;
            st.simCounter = (in.hasLiveCounter != 0) ? in.lCancelCounter : 0;
            st.prevLiveCounter = st.simCounter;
        }

        for (int k = 0; k < n; k++)
        {
            const LcStatusEv& e = in.events[k];
            if (e.status == game::kStatusAttackAir)
            {
                lcAdapterResetActive(st);
                st.lateWatchActive = 0;
                aerial = true;
                startedThisFrame = true;
                st.inAerial = 1;
                st.aerialMotionKind = in.motionKind;
                lcAdapterAdvanceAerial(st, in, 0, true, false, 0, physTrig);
                advancedThisFrame = true;
            }
            else if (e.status == game::kStatusLandingAttackAir && e.prev == game::kStatusAttackAir && aerial)
            {
                if (!startedThisFrame && !advancedThisFrame)
                {
                    lcAdapterAdvanceAerial(st, in, prevHitlag, false, true, e.lCancel, physTrig);
                    advancedThisFrame = true;
                }

                LcHitlagEvalResult& r = st.last;
                memset(&r, 0, sizeof(r));
                r.doneFrame = in.frame;
                r.pressWallFrame = st.pressedInAerial != 0 ? st.pressWallFrame : kLcCoreNoFrame;
                r.context = st.aerialContext;
                r.autoLCancelActive = in.autoLCancelActive;
                r.motionKind = (e.motionKind >= 0) ? e.motionKind : st.aerialMotionKind;
                r.simulatedCounter = st.simCounter;
                r.landingCounter = (in.hasLiveCounter != 0) ? static_cast<s32>(e.lCancel) : st.simCounter;
                r.stickyBonusApplied = st.stickyBonusApplied;
                lcAdapterFinalizeRuns(st, r);

                if (st.pressedInAerial == 0 && r.landingCounter > 0)
                {
                    st.pressedInAerial = 1;
                    st.pressInputKind = lcAdapterOrDigital(physTrig);
                }

                if (st.pressedInAerial == 0)
                {
                    r.pressPhase = kLcPhaseNone;
                }
                else if (r.totalPausedFrames == 0 || r.hitlagRunCount == 0)
                {
                    r.pressPhase = kLcPhaseNoHitlag;
                }
                else if (st.stickyBonusApplied != 0)
                {
                    r.pressPhase = kLcPhaseHitFrameHeld;
                }
                else if (st.pressWasExecStop != 0)
                {
                    r.pressPhase = kLcPhaseInHitlag;
                }
                else if (st.pressNonStopIdx < r.runs[r.hitlagRunCount - 1].nonStopBefore)
                {
                    r.pressPhase = kLcPhaseBeforeHitlag;
                }
                else
                {
                    r.pressPhase = kLcPhaseAfterHitlag;
                }

                if (r.landingCounter > 0)
                {
                    const int pf = math::clampi(8 - static_cast<int>(r.landingCounter), 1, kLcCoreWindowFrames);
                    r.outcome = kLcSuccessManual;
                    r.pressFrame = static_cast<s16>(pf);
                    r.stickySavedAttempt = static_cast<u8>((r.stickyBonusApplied != 0 && r.landingCounter == 1) ? 1 : 0);
                    lcAdapterSetInput(r, lcAdapterOrDigital(st.pressInputKind));
                    st.stats.total++;
                    st.stats.successes++;
                    lcRecordContextTotals(st.stats, r.context, true);
                    drillBumpStreak(st.stats.streak, st.stats.bestStreak);
                }
                else if (in.autoLCancelActive != 0)
                {
                    r.outcome = kLcSuccessAuto;
                    if (st.pressedInAerial != 0)
                    {
                        const int early = 1 - static_cast<int>(r.landingCounter);
                        if (early >= 1 && early <= kLcCoreEarlyMaxFrames)
                        {
                            r.earlyNonHitlagFrames = static_cast<s16>(early);
                        }
                        lcAdapterSetInput(r, st.pressInputKind);
                    }
                    st.stats.total++;
                    st.stats.autoSuccesses++;
                    lcRecordContextTotals(st.stats, r.context, false);
                    st.stats.streak = 0;
                }
                else
                {
                    const int early = (st.pressedInAerial != 0) ? (1 - static_cast<int>(r.landingCounter)) : 0;
                    if (st.pressedInAerial != 0 && early >= 1 && early <= kLcCoreEarlyMaxFrames)
                    {
                        r.outcome = kLcMissEarly;
                        r.earlyNonHitlagFrames = static_cast<s16>(early);
                        lcAdapterSetInput(r, st.pressInputKind);
                        st.stats.earlyMisses++;
                    }
                    else if (physTrig != kLcInputNone)
                    {
                        r.outcome = kLcMissLate;
                        r.lateFrames = 1;
                        lcAdapterSetInput(r, physTrig);
                        st.stats.lateMisses++;
                    }
                    else
                    {
                        r.outcome = kLcMissNoPress;
                        st.lateWatchActive = 1;
                        st.lateWatchStart = in.frame;
                    }
                    st.stats.total++;
                    lcRecordContextTotals(st.stats, r.context, false);
                    st.stats.streak = 0;
                }

                lcAdapterResetActive(st);
                aerial = false;
                st.seq++;
                emitted = true;
                if (isNewLandingOut != NULL)
                {
                    *isNewLandingOut = true;
                }
            }
            else if ((e.status == game::kStatusLanding || e.status == game::kStatusLandingLight)
                     && e.prev == game::kStatusAttackAir && aerial)
            {
                if (!startedThisFrame && !advancedThisFrame)
                {
                    lcAdapterAdvanceAerial(st, in, prevHitlag, false, true, e.lCancel, physTrig);
                    advancedThisFrame = true;
                }
                LcHitlagEvalResult& r = st.last;
                memset(&r, 0, sizeof(r));
                r.doneFrame = in.frame;
                r.pressWallFrame = kLcCoreNoFrame;
                r.outcome = kLcAutoCanceled;
                r.pressPhase = kLcPhaseNone;
                r.context = st.aerialContext;
                r.autoLCancelActive = in.autoLCancelActive;
                r.motionKind = (e.motionKind >= 0) ? e.motionKind : st.aerialMotionKind;
                r.simulatedCounter = st.simCounter;
                r.landingCounter = (in.hasLiveCounter != 0) ? static_cast<s32>(e.lCancel) : st.simCounter;
                lcAdapterFinalizeRuns(st, r);

                st.stats.autoCanceled++;
                lcAdapterResetActive(st);
                aerial = false;
                st.seq++;
                emitted = true;
            }
            else
            {
                lcAdapterResetActive(st);
                aerial = false;
            }
        }

        if (aerial && in.status == game::kStatusAttackAir && !advancedThisFrame)
        {
            st.inAerial = 1;
            if (in.motionKind >= 0 && st.aerialMotionKind < 0)
            {
                st.aerialMotionKind = in.motionKind;
            }
            lcAdapterAdvanceAerial(st, in, prevHitlag, false, false, 0, physTrig);
        }
        else if (in.status != game::kStatusAttackAir)
        {
            st.inAerial = 0;
        }

        st.prevHitlag = static_cast<s16>(in.hitlag > 0 ? in.hitlag : 0);
        st.hasPrevFrame = 1;
        return emitted;
    }

    // Builds the <= 27-cell Splice-at-K bar layout and compact result token.
    // Whiff (P == 0): 21 cells (7 Early | 7 Window | [Seam=14] | 7 Late).
    // Hit (P > 0): auto-trims padding 7 -> 4 when P > 4 and clamps extreme P
    // proportionally so cellCount never exceeds kLcTimelineMaxCells (27).
    TM_LCA_FN void lcBuildSpliceTimeline(const LcHitlagEvalResult& res, LcSpliceTimeline& tl)
    {
        memset(&tl, 0, sizeof(tl));
        tl.pressCellIndex = -1;
        tl.validWindowFrames = static_cast<u8>(math::clampi(res.validWindowFrames > 0 ? res.validWindowFrames : 7, 7, 255));
        tl.hitlagFrames = static_cast<u8>(math::clampi(res.totalPausedFrames, 0, 255));
        tl.windowHitlagFrames = static_cast<u8>(math::clampi(res.windowHitlagFrames, 0, 255));
        tl.earlyHitlagFrames = static_cast<u8>(math::clampi(res.earlyHitlagFrames, 0, 255));
        tl.stickyBonus = res.stickyBonusApplied;

        const u8 runCount = static_cast<u8>(res.hitlagRunCount < kLcHitlagMaxRuns ? res.hitlagRunCount : kLcHitlagMaxRuns);
        u8 pad = (res.totalPausedFrames > kLcTimelineTrimTrigger)
                     ? static_cast<u8>(kLcTimelineTrimPad)
                     : static_cast<u8>(kLcTimelineDefaultPad);
        u8 earlyPad = pad;
        u8 latePad = pad;

        u8 dispPaused[kLcHitlagMaxRuns];
        memset(dispPaused, 0, sizeof(dispPaused));

        int visHitlag = 0;
        for (int pass = 0; pass < 4; pass++)
        {
            const u16 maxK = static_cast<u16>(kLcCoreWindowFrames + earlyPad);
            visHitlag = 0;
            for (u8 r = 0; r < runCount; r++)
            {
                if (res.runs[r].pausedFrames > 0 && res.runs[r].kAfter <= maxK)
                {
                    dispPaused[r] = res.runs[r].pausedFrames;
                    visHitlag += res.runs[r].pausedFrames;
                }
                else
                {
                    dispPaused[r] = 0;
                }
            }
            if (static_cast<int>(earlyPad) + kLcCoreWindowFrames + visHitlag + static_cast<int>(latePad)
                <= kLcTimelineMaxCells)
            {
                break;
            }
            if (earlyPad > 2 || latePad > 2)
            {
                if (earlyPad > 2) earlyPad--;
                if (latePad > 2) latePad--;
            }
            else
            {
                break;
            }
        }

        const int hitlagBudget = kLcTimelineMaxCells - kLcCoreWindowFrames - static_cast<int>(earlyPad)
                                 - static_cast<int>(latePad);
        if (visHitlag > hitlagBudget && hitlagBudget > 0)
        {
            tl.displayCompressed = 1;
            int assigned = 0;
            for (u8 r = 0; r < runCount; r++)
            {
                if (dispPaused[r] == 0)
                {
                    continue;
                }
                int scaled = (static_cast<int>(dispPaused[r]) * hitlagBudget) / visHitlag;
                if (scaled < 1)
                {
                    scaled = 1;
                }
                dispPaused[r] = static_cast<u8>(scaled);
                assigned += scaled;
            }
            while (assigned > hitlagBudget)
            {
                u8 best = 0xFF;
                for (u8 r = 0; r < runCount; r++)
                {
                    if (dispPaused[r] > 1 && (best == 0xFF || dispPaused[r] > dispPaused[best]))
                    {
                        best = r;
                    }
                }
                if (best == 0xFF)
                {
                    for (u8 r = 0; r < runCount; r++)
                    {
                        if (dispPaused[r] > 0)
                        {
                            best = r;
                            break;
                        }
                    }
                }
                if (best == 0xFF)
                {
                    break;
                }
                dispPaused[best]--;
                assigned--;
            }
        }

        tl.earlyPad = earlyPad;
        tl.latePad = latePad;

        const u16 maxK = static_cast<u16>(kLcCoreWindowFrames + earlyPad);
        s32 firstWallFrame = 0;
        bool haveFirstWall = false;
        const bool matchAirPress = (res.pressWallFrame != kLcCoreNoFrame)
                                   && (res.outcome == kLcSuccessManual || res.outcome == kLcMissEarly
                                       || (res.outcome == kLcSuccessAuto && res.earlyNonHitlagFrames >= 1));

        for (u16 k = maxK; k >= 1; k--)
        {
            for (u8 r = 0; r < runCount; r++)
            {
                if (dispPaused[r] == 0 || res.runs[r].kAfter != k)
                {
                    continue;
                }
                const LcHitlagRun& run = res.runs[r];
                const u8 kind = (k <= kLcCoreWindowFrames) ? static_cast<u8>(kLcCellWindowHitlag)
                                                           : static_cast<u8>(kLcCellEarlyHitlag);
                const u8 firstIdx = tl.cellCount;
                for (u8 sf = 0; sf < dispPaused[r] && tl.cellCount < kLcTimelineMaxCells; sf++)
                {
                    tl.cells[tl.cellCount++] = kind;
                }
                if (!haveFirstWall)
                {
                    firstWallFrame = run.startWallFrame;
                    haveFirstWall = true;
                }
                if (matchAirPress && res.pressWallFrame >= run.startWallFrame
                    && res.pressWallFrame < run.startWallFrame + static_cast<s32>(run.pausedFrames))
                {
                    const int rel = static_cast<int>(res.pressWallFrame - run.startWallFrame);
                    const int off = (dispPaused[r] == run.pausedFrames)
                                        ? rel
                                        : ((rel * static_cast<int>(dispPaused[r])) / static_cast<int>(run.pausedFrames));
                    tl.pressCellIndex = static_cast<s8>(math::clampi(static_cast<int>(firstIdx) + off, 0,
                                                                     static_cast<int>(tl.cellCount) - 1));
                }
            }

            if (tl.cellCount < kLcTimelineMaxCells)
            {
                s32 pausedAfter = 0;
                for (u8 r = 0; r < runCount; r++)
                {
                    if (res.runs[r].kAfter < k)
                    {
                        pausedAfter += static_cast<s32>(res.runs[r].pausedFrames);
                    }
                }
                const s32 wf = res.doneFrame - static_cast<s32>(k - 1) - pausedAfter;
                if (!haveFirstWall)
                {
                    firstWallFrame = wf;
                    haveFirstWall = true;
                }
                const u8 idx = tl.cellCount++;
                tl.cells[idx] = (k <= kLcCoreWindowFrames) ? static_cast<u8>(kLcCellWindow)
                                                           : static_cast<u8>(kLcCellEarly);
                if (matchAirPress && res.pressWallFrame == wf)
                {
                    tl.pressCellIndex = static_cast<s8>(idx);
                }
            }
        }

        // Edge case: rising platform caused landing during hitlag (kAfter == 0).
        for (u8 r = 0; r < runCount; r++)
        {
            if (dispPaused[r] == 0 || res.runs[r].kAfter != 0)
            {
                continue;
            }
            const LcHitlagRun& run = res.runs[r];
            const u8 firstIdx = tl.cellCount;
            for (u8 sf = 0; sf < dispPaused[r] && tl.cellCount < kLcTimelineMaxCells; sf++)
            {
                tl.cells[tl.cellCount++] = kLcCellWindowHitlag;
            }
            if (matchAirPress && res.pressWallFrame >= run.startWallFrame
                && res.pressWallFrame < run.startWallFrame + static_cast<s32>(run.pausedFrames))
            {
                const int rel = static_cast<int>(res.pressWallFrame - run.startWallFrame);
                const int off = (dispPaused[r] == run.pausedFrames)
                                    ? rel
                                    : ((rel * static_cast<int>(dispPaused[r])) / static_cast<int>(run.pausedFrames));
                tl.pressCellIndex = static_cast<s8>(math::clampi(static_cast<int>(firstIdx) + off, 0,
                                                                 static_cast<int>(tl.cellCount) - 1));
            }
        }

        tl.landingSeamIndex = tl.cellCount;

        for (u8 i = 0; i < latePad && tl.cellCount < kLcTimelineMaxCells; i++)
        {
            tl.cells[tl.cellCount++] = kLcCellLate;
        }

        if (res.outcome == kLcMissLate && res.lateFrames >= 1 && latePad > 0)
        {
            const int off = math::mini(static_cast<int>(res.lateFrames) - 1, static_cast<int>(latePad) - 1);
            tl.pressClamped = static_cast<u8>(res.lateFrames > static_cast<s16>(latePad) ? 1 : 0);
            tl.pressCellIndex = static_cast<s8>(math::clampi(static_cast<int>(tl.landingSeamIndex) + off, 0,
                                                             static_cast<int>(tl.cellCount) - 1));
        }
        else if (matchAirPress && tl.pressCellIndex < 0 && tl.landingSeamIndex > 0)
        {
            if (haveFirstWall && res.pressWallFrame < firstWallFrame)
            {
                tl.pressCellIndex = 0;
                tl.pressClamped = 1;
            }
            else
            {
                tl.pressCellIndex = static_cast<s8>(tl.landingSeamIndex - 1);
            }
        }

        // Format compact result token and grade.
        switch (res.outcome)
        {
            case kLcSuccessManual:
                tl.grade = kLcGradeEmerald;
                if (res.pressPhase == kLcPhaseInHitlag || res.pressPhase == kLcPhaseHitFrameHeld)
                {
                    lcAdapterWriteToken(tl.token, kLcTokenMaxLen, "HITLAG OK");
                }
                else
                {
                    int p = 0;
                    tl.token[p++] = 'f';
                    p = lcAdapterAppendUint(tl.token, p, kLcTokenMaxLen, res.pressFrame);
                    if (p < kLcTokenMaxLen - 2)
                    {
                        tl.token[p++] = '/';
                        tl.token[p++] = '7';
                        tl.token[p] = '\0';
                    }
                }
                break;
            case kLcMissEarly:
                tl.grade = kLcGradeRed;
                {
                    int p = 0;
                    tl.token[p++] = '-';
                    p = lcAdapterAppendUint(tl.token, p, kLcTokenMaxLen, res.earlyNonHitlagFrames);
                    if (p < kLcTokenMaxLen - 1)
                    {
                        tl.token[p++] = 'f';
                        tl.token[p] = '\0';
                    }
                }
                break;
            case kLcMissLate:
                tl.grade = kLcGradeRed;
                {
                    int p = 0;
                    tl.token[p++] = '+';
                    p = lcAdapterAppendUint(tl.token, p, kLcTokenMaxLen, res.lateFrames);
                    if (p < kLcTokenMaxLen - 1)
                    {
                        tl.token[p++] = 'f';
                        tl.token[p] = '\0';
                    }
                }
                break;
            case kLcAutoCanceled:
                tl.grade = kLcGradeNeutral;
                lcAdapterWriteToken(tl.token, kLcTokenMaxLen, "AC");
                break;
            case kLcSuccessAuto:
                tl.grade = kLcGradeGold;
                lcAdapterWriteToken(tl.token, kLcTokenMaxLen, "ALC");
                break;
            case kLcMissNoPress:
            default:
                tl.grade = kLcGradeRed;
                lcAdapterWriteToken(tl.token, kLcTokenMaxLen, "MISS");
                break;
        }
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
#undef TM_LCA_FN
}
}
