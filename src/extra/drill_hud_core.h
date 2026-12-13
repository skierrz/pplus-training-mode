#pragma once

#include <cstdio>
#include <string.h>
#include <types.h>

#include "extra/drill_float_djc_core.h"
#include "extra/drill_footstool_agt_core.h"
#include "extra/drill_lcancel_core.h"
#include "extra/drill_ledge_core.h"
#include "extra/drill_powershield_core.h"
#include "extra/drill_wavedash_core.h"
#ifdef TM_MODULE_EXTRA
#include "extra/menu_descriptions.h"
#endif
#include "shared/drill_session.h"

// Pure host-testable Tech Practice & Challenge HUD state machine.
// Defaults to infinite Free Practice (zero forced modal freeze) while exposing
// optional scored 10/20-Rep Sets and 60s Timed mode with End-Screen Summary.
// Consumes read-only counters/results from existing Stage 4A and Stage 4C
// engines with zero game-state detection duplication.
namespace tm {
namespace extra {
    enum {
        kDrillSetReps10 = 10,
        kDrillSetReps20 = 20,
        kDrillMaxSetReps = 20,
        kDrillFreePips = 10,
        kDrillTimedFrames = 3600, // 60 seconds at 60 fps
        kDrillFeedbackBuf = 28,
        kDrillHighlightBuf = 24
    };

    enum DrillPracticeMode {
        kDrillModeFree = 0,    // default: infinite continuous grinding
        kDrillModeSet10 = 1,   // optional scored 10-rep set
        kDrillModeSet20 = 2,   // optional scored 20-rep set
        kDrillModeTimed60 = 3, // optional 60-second timed sprint
        kDrillModeCount = 4
    };

    // Strict D-pad diagonal reject for bare directional shortcuts: only fires when
    // `targetBit` has a rising edge and no orthogonal/opposite D-pad direction is held.
    inline bool drillDpadCleanEdge(u32 pressed, u32 held, u32 targetBit, u32 allDpadBits)
    {
        return (pressed & targetBit) != 0u && (held & (allDpadBits & ~targetBit)) == 0u;
    }

    enum DrillGrade {
        kDrillGradeNone = 0,
        kDrillGradePerfect = 1,
        kDrillGradeGood = 2,
        kDrillGradeMiss = 3,
        kDrillGradeWarn = 4
    };

    enum DrillRepPip {
        kRepPipEmpty = 0,
        kRepPipPerfect = 1,
        kRepPipGood = 2,
        kRepPipMiss = 3,
        kRepPipWarn = 4
    };

    struct DrillEngineFeed {
        const LedgeCoreState* ledge;
        const WdCoreState* wd;
        const LcCoreState* lc;
        const FloatDjcSlot* fd;
        const PsSlot* ps;
        const FootstoolAgtState* fa;
        u8 wdZoneActive;
        u8 wdZoneOutcome; // 0=None, 1=Hit, 2=Short, 3=Overshoot
        u32 wdZoneAttempts;
        bool autoLCancel;
        bool ineligibleFighter;
    };

    // Prefix layout (activeDrill .. bestMetric, 14 bytes) mirrors
    // DrillHudDebugBlock offsets 0x08..0x15 for single-memcpy telemetry sync.
    struct DrillHudState {
        u8 activeDrill;  // 0x00: drills::DrillId (0..15)
        u8 repsDone;     // 0x01: clamped 0..255 (or 0..targetReps in Set mode)
        u8 repsHit;      // 0x02: clamped 0..255 (or 0..targetReps in Set mode)
        u8 streak;       // 0x03: current hit streak (clamped 0..255)
        u8 bestStreak;   // 0x04: best hit streak this run (clamped 0..255)
        u8 newBest;      // 0x05: 1 if sessionBest improved
        u8 modalOpen;    // 0x06: 1 while End-Screen Modal is open (Set/Timed modes)
        u8 lastGrade;    // 0x07: DrillGrade
        u16 sessionBest; // 0x08: persisted best streak / score for activeDrill
        u16 retryCount;  // 0x0A
        s16 bestMetric;  // 0x0C
        u8 mode;         // DrillPracticeMode (default kDrillModeFree)
        u8 hasBestMetric;
        u8 alcNotice;
        u8 freePipCount;
        u16 totalAtt;
        u16 totalHit;
        u16 streakFull;
        u16 bestStreakFull;
        u16 timerFrames; // remaining frames in kDrillModeTimed60 (3600..0)
        u8 repPips[kDrillMaxSetReps];
        u32 prev[3];
        char lastFeedback[kDrillFeedbackBuf];
    };

    inline bool isChallengeDrill(u8)
    {
        return false;
    }

    inline bool isValidSkillDrill(u8 drillId)
    {
        return (drillId >= drills::kDrillLedgedash && drillId <= drills::kDrillPowershield)
               || drillId == drills::kDrillFootstool || drillId == drills::kDrillItemTraining;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    inline u8 drillModeTargetReps(u8 mode)
    {
        if (mode == kDrillModeSet10)
        {
            return kDrillSetReps10;
        }
        if (mode == kDrillModeSet20)
        {
            return kDrillSetReps20;
        }
        return 0;
    }

    inline const char* drillNthStr(const char* p, int idx)
    {
        while (idx-- > 0)
        {
            while (*p++ != '\0') {}
        }
        return p;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

#ifndef TM_MODULE_EXTRA
    // Single packed NUL-separated string table (feedback + mode/title/highlight labels; scraped into kDescComp).
    static const char kMsg[] =
        "GALINT +%df INVULN\0"    // 0
        "GRAB %d/5 (NO INVULN)\0" // 1
        "GALINT %df (VULN)\0"     // 2
        "TOURNEY WINNER\0"        // 3
        "SD\0"                    // 4
        "NO AIRDODGE\0"           // 5
        "LEDGE GETUP\0"           // 6
        "PERFECT f1\0"            // 7
        "WAVEDASH f%d\0"          // 8
        "WAVELAND f%d\0"          // 9
        "LATE AIRDODGE\0"         // 10
        "UPWARD DODGE\0"          // 11
        "ZAIR / TETHER\0"         // 12
        "L-CANCEL f%d/7\0"        // 13
        "ALC RULE ON\0"           // 14
        "AUTOCANCELED\0"          // 15
        "EARLY -%df\0"            // 16
        "LATE +%df\0"             // 17
        "MISSED L-CANCEL\0"       // 18
        "FLOAT CANCEL\0"          // 19
        "HOVER CANCEL\0"          // 20
        "DROPPED FLOAT\0"         // 21
        "INSTANT DJC f%d\0"       // 22
        "LOW DJC f%d\0"           // 23
        "LATE DJC f%d\0"          // 24
        "POWERSHIELD f%d\0"       // 25
        "PS REFLECT f%d\0"        // 26
        "PS-DROP f%d\0"           // 27
        "BUFFERED PS\0"           // 28
        "EARLY PS %df\0"          // 29
        "LATE PS +%df\0"          // 30
        "PICK FLOAT & DJC CAST\0" // 31
        "ZONE SHORT\0"            // 32
        "ZONE OVERSHOOT\0"        // 33
        "FOOTSTOOL LOCK!\0"       // 34
        "AIR FOOTSTOOL\0"         // 35
        "FOOTSTOOL\0"             // 36
        "LOCKOUT -%df\0"          // 37
        "AGT f%d\0"               // 38
        "GLIDE TOSS f%d\0"        // 39
        // 40..43: mode labels
        "Free\0" "10-Rep\0" "20-Rep\0" "60s\0"
        // 44..54: drill titles
        "Tech & Arcade\0Ledgedash\0Wavedash\0L-Cancel\0Float & DJC\0"
        "Powershield\0Crouch Cancel\0Techchase\0Break the Targets!\0Footstool\0Item Training\0"
        // 55..62: highlight labels
        "Highlight\0Peak GALINT\0Frame-1 Perfect\0"
        "Fastest Window\0Best Act / Instant\0PS-Drop / Reflect\0Best Chain\0Best Lock Chain\0"
        // 63: Ganondorf Dead Man's Float feedback
        "DEAD MAN'S FLOAT";
#endif

    static inline const char* drillMsgStr(u8 idx)
    {
#ifdef TM_MODULE_EXTRA
        return extraString(kExtraStrDrillMsg, idx);
#else
        return drillNthStr(kMsg, idx);
#endif
    }

    static inline const char* drillModeLabel(u8 mode)
    {
        return drillMsgStr(static_cast<u8>(40u + (mode < kDrillModeCount ? mode : 0u)));
    }

    static inline const char* drillHudTitle(u8 drillId)
    {
        int idx = drillId <= 5u ? static_cast<int>(drillId)
                                : (drillId == 14u ? 6 : (drillId == 16u ? 7
                                    : (drillId == 17u ? 8 : (drillId == 18u ? 9
                                        : (drillId == 19u ? 10 : 0)))));
        return drillMsgStr(static_cast<u8>(44 + idx));
    }

    static inline const char* drillHighlightLabel(u8 drillId)
    {
        int idx = drillId <= 5u ? static_cast<int>(drillId)
                                : ((drillId == 17u || drillId == 19u) ? 6 : (drillId == 18u ? 7 : 0));
        return drillMsgStr(static_cast<u8>(55 + idx));
    }

    static inline void drillHudFormatHighlight(const DrillHudState& st, char* out, int outSize)
    {
        if (out == NULL || outSize <= 0)
        {
            return;
        }
        size_t sz = static_cast<size_t>(outSize);
        u8 d = st.activeDrill;
        u8 target = drillModeTargetReps(st.mode);
        if (d == drills::kDrillLCancel && st.alcNotice)
        {
            snprintf(out, sz, "ALC Rule On");
            return;
        }
        if (d == drills::kDrillWavedash && target > 0)
        {
            snprintf(out, sz, "%d / %u", static_cast<int>(st.bestMetric), static_cast<unsigned>(target));
            return;
        }
        if (d == drills::kDrillFloatDjc)
        {
            if (st.hasBestMetric == 2u && st.bestMetric > 0)
            {
                snprintf(out, sz, "Act f%d", static_cast<int>(st.bestMetric));
            }
            else if (st.hasBestMetric == 1u && st.bestMetric > 0)
            {
                snprintf(out, sz, "%d Instant", static_cast<int>(st.bestMetric));
            }
            else
            {
                snprintf(out, sz, "--");
            }
            return;
        }
        // Per-drill format index (0="--", 1="None", 2="%+df", 3="%d", 4="Frame %d/7", 5="%d clean");
        // bit 0x80 = requires hasBestMetric.
        static const char kFmt[] =
            "--\0None\0%+df\0%d\0Frame %d/7\0%d clean";
        static const u8 kRule[drills::kDrillIdCount] = {
            0, 0x82, 3, 0x84, 0x85, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 3, 0
        };
        u8 r = d < drills::kDrillIdCount ? kRule[d] : 0u;
        int fi = r & 0x7Fu;
        if ((r & 0x80u) != 0 && !st.hasBestMetric)
        {
            fi = (d == drills::kDrillLedgedash) ? 1 : 0;
        }
        snprintf(out, sz, drillNthStr(kFmt, fi), static_cast<int>(st.bestMetric));
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    inline void drillHudInitMode(DrillHudState& st, u8 drillId, u16 priorBest, u8 mode)
    {
        memset(&st, 0, sizeof(st));
        st.activeDrill = isValidSkillDrill(drillId) ? drillId : static_cast<u8>(drills::kDrillNone);
        st.sessionBest = priorBest;
        st.mode = mode < kDrillModeCount ? mode : static_cast<u8>(kDrillModeFree);
        st.timerFrames = st.mode == kDrillModeTimed60 ? static_cast<u16>(kDrillTimedFrames) : 0u;
        strcpy(st.lastFeedback, "READY");
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    inline void drillHudInit(DrillHudState& st, u8 drillId, u16 priorBest)
    {
        drillHudInitMode(st, drillId, priorBest, kDrillModeFree);
    }

    inline void drillHudSetMode(DrillHudState& st, u8 mode)
    {
        if (!isValidSkillDrill(st.activeDrill))
        {
            return;
        }
        u16 r = st.retryCount;
        u16 best = st.sessionBest;
        u8 d = st.activeDrill;
        drillHudInitMode(st, d, best, mode);
        st.retryCount = r;
    }

    inline void drillHudCycleMode(DrillHudState& st)
    {
        u8 mod = isChallengeDrill(st.activeDrill) ? static_cast<u8>(kDrillModeCount) : static_cast<u8>(kDrillModeTimed60);
        u8 next = static_cast<u8>((st.mode + 1u) % mod);
        drillHudSetMode(st, next);
    }

    inline void drillHudRetry(DrillHudState& st)
    {
        if (isValidSkillDrill(st.activeDrill))
        {
            u16 r = static_cast<u16>(st.retryCount + 1);
            u8 mode = st.mode;
            drillHudInitMode(st, st.activeDrill, st.sessionBest, mode);
            st.retryCount = r;
        }
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    inline void drillHudComplete(DrillHudState& st)
    {
        if (!isValidSkillDrill(st.activeDrill))
        {
            return;
        }
        u8 target = drillModeTargetReps(st.mode);
        u16 score = st.totalHit;
        if (st.mode == kDrillModeTimed60)
        {
            st.timerFrames = 0;
        }
        else
        {
            if (target == 0)
            {
                target = kDrillSetReps10;
            }
            st.repsDone = target;
            if (score > target)
            {
                score = target;
            }
        }
        st.modalOpen = 1;
        u16 m = drills::betterBest(st.activeDrill, st.sessionBest, score);
        if (m > st.sessionBest)
        {
            st.sessionBest = m;
            st.newBest = 1;
        }
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // Advances the 60s Timed mode countdown by one live gameplay frame.
    // Returns true on the exact frame the timer expires and opens the modal.
    inline bool drillHudTickTimer(DrillHudState& st)
    {
        if (!isValidSkillDrill(st.activeDrill) || st.mode != kDrillModeTimed60 || st.modalOpen)
        {
            return false;
        }
        if (st.timerFrames > 0u)
        {
            st.timerFrames--;
        }
        if (st.timerFrames == 0u)
        {
            drillHudComplete(st);
            return true;
        }
        return false;
    }

    // Commits a classified drill event (`ev` 1..7, metric op `mop`, `arg`) to
    // rep counters, streak, pip strip, personal best, and optional Set modal.
    static inline void drillHudCommitRep(DrillHudState& st, u8 ev, u8 mop, int arg)
    {
        if (mop == 1)
        {
            if (st.activeDrill != drills::kDrillFloatDjc || st.hasBestMetric != 2u)
            {
                st.bestMetric++;
                st.hasBestMetric = 1;
            }
        }
        else if ((mop == 2 && (!st.hasBestMetric || arg > st.bestMetric))
                 || (mop == 3 && (!st.hasBestMetric || arg < st.bestMetric)))
        {
            st.bestMetric = static_cast<s16>(arg);
            st.hasBestMetric = 1;
        }

        static const u8 kEvGrade[8] = {0, kDrillGradeMiss, kDrillGradeWarn, kDrillGradeGood,
                                       kDrillGradePerfect, kDrillGradeMiss, kDrillGradeWarn, kDrillGradePerfect};
        static const u8 kEvPip[5] = {0, kRepPipMiss, kRepPipWarn, kRepPipGood, kRepPipPerfect};
        st.lastGrade = kEvGrade[ev];
        if (ev > 4)
        {
            return;
        }
        u8 target = drillModeTargetReps(st.mode);
        if (st.totalAtt < 9999u)
        {
            st.totalAtt++;
        }
        if (target > 0)
        {
            if (st.repsDone < target && st.repsDone < kDrillMaxSetReps)
            {
                st.repPips[st.repsDone++] = kEvPip[ev];
            }
        }
        else
        {
            if (st.repsDone < 255u)
            {
                st.repsDone++;
            }
            if (st.freePipCount < kDrillFreePips)
            {
                st.repPips[st.freePipCount++] = kEvPip[ev];
            }
            else
            {
                for (int k = 0; k < kDrillFreePips - 1; k++)
                {
                    st.repPips[k] = st.repPips[k + 1];
                }
                st.repPips[kDrillFreePips - 1] = kEvPip[ev];
            }
        }
        if (ev >= 3)
        {
            if (st.totalHit < 9999u)
            {
                st.totalHit++;
            }
            if (st.repsHit < 255u)
            {
                st.repsHit++;
            }
            if (st.streakFull < 9999u)
            {
                st.streakFull++;
            }
            st.streak = static_cast<u8>(st.streakFull < 255u ? st.streakFull : 255u);
            if (st.streakFull > st.bestStreakFull)
            {
                st.bestStreakFull = st.streakFull;
                st.bestStreak = static_cast<u8>(st.bestStreakFull < 255u ? st.bestStreakFull : 255u);
            }
            u16 candidate = st.streakFull;
            u16 m = drills::betterBest(st.activeDrill, st.sessionBest, candidate);
            if (m > st.sessionBest)
            {
                st.sessionBest = m;
                st.newBest = 1;
            }
        }
        else
        {
            st.streakFull = 0;
            st.streak = 0;
        }
        if (target > 0 && st.repsDone >= target)
        {
            drillHudComplete(st);
        }
    }

    // Shared baseline sync (syncOnly = true) and live event step (syncOnly = false).
    static inline bool drillHudPoll(DrillHudState& st, const DrillEngineFeed& f, bool syncOnly)
    {
        u8 d = st.activeDrill;
        if (!isValidSkillDrill(d) || (!syncOnly && st.modalOpen))
        {
            return false;
        }

        int msg = -1;
        int arg = 0;
        bool useWdAngle = false;
        float wdAngle = 0.0f;
        bool wdPerfect = false;
        u8 ev = 0;  // 1=missRep, 2=warnRep, 3=goodRep, 4=perfRep, 5=missMsg, 6=warnMsg, 7=perfMsg
        u8 mop = 0; // 1=inc, 2=max(arg), 3=min(arg)

        switch (d)
        {
        case drills::kDrillLedgedash:
            if (f.ledge)
            {
                u32 s = f.ledge->seq;
                if (!syncOnly && s != st.prev[0])
                {
                    const LedgeResult& r = f.ledge->last;
                    if (r.outcome != kLedgeOutcomeInterrupted && r.outcome != kLedgeOutcomeNone)
                    {
                        ev = 1;
                        if (r.outcome == kLedgeOutcomeLedgedash && r.galint > 0 && !r.noXlu)
                        {
                            mop = 2;
                            msg = 0;
                            arg = r.galint;
                            ev = (r.galint >= 6 && r.dropFrame <= 1) ? 4 : 3;
                        }
                        else if (r.outcome == kLedgeOutcomeNoInvulnLimit)
                        {
                            msg = 1;
                            arg = r.grabCount > 5 ? r.grabCount : 6;
                            ev = 2;
                        }
                        else if (r.outcome == kLedgeOutcomeLedgedash)
                        {
                            msg = 2;
                            arg = r.galint;
                        }
                        else
                        {
                            static const u8 kLedgeMiss[5] = {3, 6, 4, 6, 5};
                            int idx = r.outcome - kLedgeOutcomeTourneyWinner;
                            msg = kLedgeMiss[idx >= 0 && idx < 5 ? idx : 1];
                        }
                    }
                }
                st.prev[0] = s;
            }
            break;
        case drills::kDrillWavedash:
            if (f.wd)
            {
                u32 s = f.wd->seq;
                if (!syncOnly && s != st.prev[0])
                {
                    const WdResult& r = f.wd->last;
                    if (r.outcome == kWdOutcomeSuccess)
                    {
                        if (f.wdZoneActive != 0u && f.wdZoneAttempts > 0u
                            && (f.wdZoneOutcome == 2u || f.wdZoneOutcome == 3u))
                        {
                            ev = 1;
                            mop = 0;
                            msg = f.wdZoneOutcome == 2u ? 32 : 33;
                        }
                        else
                        {
                            bool wl = (r.kind == kWdKindWaveland);
                            arg = wl ? r.airdodgeAirFrames : r.jumpsquatToDodge;
                            mop = arg == 1 ? 1 : 0;
                            msg = wl ? 9 : (arg == 1 ? 7 : 8);
                            ev = arg == 1 ? 4 : 3;
                            if (!wl && r.angleDeg > 0.0f)
                            {
                                useWdAngle = true;
                                wdAngle = r.angleDeg;
                                wdPerfect = (arg == 1);
                            }
                        }
                    }
                    else
                    {
                        static const u8 kWdIdx[4] = {5, 10, 11, 12};
                        ev = r.outcome == kWdMissZairTether ? 2 : 1;
                        int idx = r.outcome - kWdMissNoAirdodge;
                        msg = kWdIdx[idx >= 0 && idx < 4 ? idx : 0];
                    }
                }
                st.prev[0] = s;
            }
            break;
        case drills::kDrillLCancel:
            if (f.autoLCancel && !syncOnly)
            {
                st.alcNotice = 1;
            }
            if (f.lc)
            {
                u32 s = f.lc->seq;
                u32 t = f.lc->stats.total;
                if (!syncOnly && s != st.prev[0])
                {
                    const LcResult& r = f.lc->last;
                    if (r.autoLCancelActive)
                    {
                        st.alcNotice = 1;
                    }
                    if (r.outcome == kLcAutoCanceled)
                    {
                        msg = 15;
                        ev = 6;
                    }
                    else if (t == st.prev[1] && r.outcome == kLcMissLate)
                    {
                        msg = 17;
                        arg = r.lateFrames;
                        ev = 5;
                    }
                    else if (r.outcome == kLcSuccessManual)
                    {
                        mop = 3;
                        msg = 13;
                        arg = r.pressFrame;
                        ev = r.pressFrame <= 2 ? 4 : 3;
                    }
                    else if (r.outcome == kLcSuccessAuto)
                    {
                        msg = 14;
                        ev = 2;
                    }
                    else
                    {
                        ev = 1;
                        msg = r.outcome == kLcMissEarly ? 16 : (r.outcome == kLcMissLate ? 17 : 18);
                        arg = r.outcome == kLcMissEarly ? r.earlyFrames : r.lateFrames;
                    }
                }
                st.prev[0] = s;
                st.prev[1] = t;
            }
            break;
        case drills::kDrillFloatDjc:
            if (f.fd)
            {
                u32 a = f.fd->stats.fcAttempts;
                u32 b = f.fd->stats.djcAttempts;
                u32 fcEv = static_cast<u32>(f.fd->last.fcEventFrame);
                if (syncOnly)
                {
                    st.prev[0] = a;
                    st.prev[1] = b;
                    st.prev[2] = fcEv;
                }
                else
                {
                    // Capture Act-out-of-FC/HC/DMF frame once the fighter acts out of Landing (0x16/0x17).
                    if (f.fd->last.fcOutcome == kFcSuccess && f.fd->last.fcActFrame > 0
                        && (fcEv != st.prev[2] || a != st.prev[0]))
                    {
                        s16 actF = f.fd->last.fcActFrame;
                        if (st.hasBestMetric != 2u || actF < st.bestMetric)
                        {
                            st.bestMetric = actF;
                            st.hasBestMetric = 2u;
                        }
                        st.prev[2] = fcEv;
                    }
                    if (a != st.prev[0])
                    {
                        u8 out = f.fd->last.fcOutcome;
                        bool ok = (out == kFcSuccess);
                        ev = ok ? 4 : 1;
                        if (ok)
                        {
                            u8 fk = floatTechKindFor(*f.fd);
                            msg = fk == kFcTechHover ? 20 : (fk == kFcTechDeadMansFloat ? 63 : 19);
                            if (f.fd->last.fcActFrame <= 0 && f.fd->stats.bestActFrame > 0 && st.hasBestMetric != 2u
                                && f.fd->last.fcEventFrame == kFdNoFrame)
                            {
                                st.bestMetric = f.fd->stats.bestActFrame;
                                st.hasBestMetric = 2u;
                            }
                        }
                        else
                        {
                            msg = (out == kFcMissLCancel) ? 18 : 21;
                        }
                        st.prev[0] = a;
                    }
                    else if (b != st.prev[1])
                    {
                        // Wait until DJC landing resolves (Autocancel / L-Cancel / Missed LC / AirborneEnd)
                        // before committing a rep/streak so missed L-cancels grade honestly as a miss.
                        u8 lo = f.fd->last.djcLandOutcome;
                        if (lo != kDjcLandPending)
                        {
                            u8 dg = f.fd->last.djcGrade;
                            arg = f.fd->last.djcFrame;
                            if (lo == kDjcLandLCancelMiss)
                            {
                                ev = 1;
                                msg = 18;
                            }
                            else
                            {
                                mop = dg == kDjcInstant ? 1 : 0;
                                ev = dg == kDjcInstant ? 4 : (dg == kDjcLowRising ? 3 : 1);
                                msg = dg == kDjcInstant ? 22 : (dg == kDjcLowRising ? 23 : 24);
                            }
                            st.prev[1] = b;
                        }
                        else if (!f.fd->djcLandingArmed)
                        {
                            // Interrupted mid-aerial (hit / KO / reset) before landing resolved.
                            st.prev[1] = b;
                        }
                    }
                }
            }
            break;
        case drills::kDrillPowershield:
            if (f.ps)
            {
                u32 a = f.ps->stats.attempts;
                u32 b = f.ps->stats.psDropCancels;
                if (!syncOnly)
                {
                    if (a != st.prev[0])
                    {
                        const PsResult& r = f.ps->last;
                        if (r.outcome == kPsPhysical || r.outcome == kPsReflect)
                        {
                            arg = r.windowFrame;
                            bool ref = (r.outcome == kPsReflect);
                            mop = ref ? 1 : 0;
                            ev = (ref || arg == 1) ? 4 : 3;
                            msg = ref ? 26 : 25;
                        }
                        else
                        {
                            ev = 1;
                            msg = r.outcome == kPsMissBuffered ? 28 : (r.outcome == kPsMissEarly ? 29 : 30);
                            arg = r.offsetFrames;
                        }
                    }
                    else if (b != st.prev[1])
                    {
                        mop = 1;
                        ev = 7;
                        msg = 27;
                        arg = f.ps->last.psDropActFrame;
                    }
                }
                st.prev[0] = a;
                st.prev[1] = b;
            }
            break;
        case drills::kDrillFootstool:
            if (f.fa)
            {
                u32 fs = f.fa->footstoolCount;
                u32 lk = f.fa->lockCount;
                u32 fail = f.fa->failLockoutCount;
                u32 packedFsLk = (fs & 0xFFFFu) | ((lk & 0xFFFFu) << 16);
                if (!syncOnly)
                {
                    bool newFs = fs != (st.prev[0] & 0xFFFFu);
                    bool newLk = lk != (st.prev[0] >> 16);
                    if (newFs)
                    {
                        bool air = f.fa->lastFootstool.outcome == kFootstoolAirborne;
                        ev = (newLk || air) ? 4 : 3;
                        msg = newLk ? 34 : (air ? 35 : 36);
                        if (newLk)
                        {
                            mop = 1;
                        }
                    }
                    else if (newLk)
                    {
                        // Follow-up jab lock upgrades highlight & feedback without double-counting a rep.
                        mop = 1;
                        ev = 7;
                        msg = 34;
                    }
                    else if (fail != st.prev[2])
                    {
                        ev = 1;
                        msg = 37;
                        arg = footstoolLockoutRemaining(f.fa->lastFootstool.tauntLockoutFrames);
                    }
                }
                st.prev[0] = packedFsLk;
                st.prev[2] = fail;
            }
            break;
        default:
            break;
        }

        if (d == drills::kDrillFloatDjc && f.ineligibleFighter && st.totalAtt == 0 && !syncOnly)
        {
            st.alcNotice = 1;
            st.lastGrade = kDrillGradeWarn;
#ifdef TM_MODULE_EXTRA
            snprintf(st.lastFeedback, sizeof(st.lastFeedback), "%s", extraString(kExtraStrDrillMsg, 31));
#else
            snprintf(st.lastFeedback, sizeof(st.lastFeedback), "%s", drillNthStr(kMsg, 31));
#endif
            return false;
        }
        if (syncOnly || ev == 0 || msg < 0)
        {
            return false;
        }

        if (useWdAngle)
        {
            float clampedAng = math::clampf(wdAngle, 0.0f, 360.0f);
            float ang = static_cast<int>(clampedAng * 10.0f) / 10.0f;
            if (wdPerfect)
            {
                snprintf(st.lastFeedback, sizeof(st.lastFeedback), "PERFECT f1 %.1f", ang);
            }
            else
            {
                snprintf(st.lastFeedback, sizeof(st.lastFeedback), "WAVEDASH f%d %.1f", arg, ang);
            }
        }
        else
        {
#ifdef TM_MODULE_EXTRA
            snprintf(st.lastFeedback, sizeof(st.lastFeedback), extraString(kExtraStrDrillMsg, static_cast<u8>(msg)),
                     arg);
#else
            snprintf(st.lastFeedback, sizeof(st.lastFeedback), drillNthStr(kMsg, msg), arg);
#endif
        }
        drillHudCommitRep(st, ev, mop, arg);
        return true;
    }

    inline void drillHudSyncBaselines(DrillHudState& st, const DrillEngineFeed& f)
    {
        drillHudPoll(st, f, true);
    }

    inline bool drillHudStep(DrillHudState& st, const DrillEngineFeed& f)
    {
        return drillHudPoll(st, f, false);
    }

    // Maps a completed Wavedash / Waveland result onto the 15-cell timing bar
    // (0..6 = Early -7f..-1f, 7 = Perfect f1, 8..14 = 1f..7f Late; -1 = omit).
    inline int wdTimingBarPointerCell(const WdResult& r, int cellCount = 15)
    {
        int mid = cellCount / 2;
        if (r.outcome == kWdOutcomeSuccess)
        {
            int f = (r.kind == kWdKindWaveland) ? r.airdodgeAirFrames : r.jumpsquatToDodge;
            if (f < 1)
            {
                f = 1;
            }
            int c = mid + (f - 1);
            return c >= cellCount ? (cellCount - 1) : c;
        }
        if (r.outcome == kWdMissNoAirdodge)
        {
            if (r.earlyGuardFrames > 0)
            {
                int c = mid - static_cast<int>(r.earlyGuardFrames);
                return c < 0 ? 0 : c;
            }
            return -1;
        }
        if (r.outcome == kWdMissLateAirdodge)
        {
            return cellCount - 1;
        }
        return -1;
    }
}
}
