#pragma once

#include <string.h>
#include <types.h>

#include "shared/game/status_ids.h"
#include "shared/math_util.h"

// Two surgical zero-row P+ 3.2.1b evaluators cherry-picked from the universal
// tech cores (zero UI/GX, zero heap, zero libm, pure MWCC C++03):
//  1. SlideOffTimingEval: exact f1 Perfect vs +Kf Late counter timing out of
//     platform Slide-Off (Damage 0x43 -> DamageAir 0x44 / MissFoot 0x7E).
//  2. PivotGrabEval: f1-2 Emerald vs f3-4 Gold Pivot Grab precision against
//     P+ 3.2.1b IC-Basic[23082] = 4f (Constants.asm:125-126), plus JC Grab
//     (Misc.asm:102-116) and Regular Dash Grab distinction.
namespace tm {
namespace extra {
    enum SlideOffGrabConst {
        kSogMaxEvents = 8,
        kSogNoFrame = -1,
        kSogTextLen = 24,
        kSoCounterWatchMax = 30,
        kSoWavelandConfirmMax = 6,
        kPgTurnGrabWindow = 4,     // IC-Basic[23082] = 4 (Constants.asm:125-126)
        kPgPivotPerfectMax = 2,    // f1-2 Emerald
        kPgJcGrabRecentDashMax = 6
    };

    enum SlideOffGrabGrade {
        kSogGradeRed = 0,
        kSogGradeGold = 1,
        kSogGradeEmerald = 2
    };

    struct SogStatusEv {
        s16 status;
        s16 prev;
    };

#ifdef __MWERKS__
#define TM_SOG_FN static
#pragma dont_inline on
#else
#define TM_SOG_FN inline
#endif
    TM_SOG_FN bool sogEventMatches(const SogStatusEv* evs, u8 count, s16 expectedPrev, s16 expectedStatus)
    {
        const u8 n = count > kSogMaxEvents ? static_cast<u8>(kSogMaxEvents) : count;
        for (u8 i = 0; i < n; i++)
        {
            if ((expectedPrev < 0 || evs[i].prev == expectedPrev) && evs[i].status == expectedStatus)
            {
                return true;
            }
        }
        return false;
    }

    TM_SOG_FN int sogCopy(char* dst, int pos, int cap, const char* src)
    {
        int i = 0;
        while (src[i] != '\0' && pos < cap - 1)
        {
            dst[pos++] = src[i++];
        }
        dst[pos] = '\0';
        return pos;
    }

    TM_SOG_FN int sogAppendUint(char* dst, int pos, int cap, int v)
    {
        if (v < 0) v = 0;
        char tmp[12];
        int n = 0;
        do
        {
            tmp[n++] = static_cast<char>('0' + (v % 10));
            v /= 10;
        } while (v > 0 && n < 10);
        while (n > 0 && pos < cap - 1)
        {
            dst[pos++] = tmp[--n];
        }
        dst[pos] = '\0';
        return pos;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // =========================================================================
    // 1. SlideOffTimingEval
    // =========================================================================

    enum SlideOffEvalOutcome {
        kSoEvalNone = 0,
        kSoEvalPerfect = 1,   // f1 Perfect counter (0 wasted frames)
        kSoEvalLate = 2,      // +Kf Late counter
        kSoEvalNoCounter = 3  // re-hit, landed, or timed out without counter
    };

    enum SlideOffCounterKind {
        kSoKindNone = 0,
        kSoKindWaveland = 1,
        kSoKindAerial = 2,
        kSoKindJump = 3,
        kSoKindSpecial = 4,
        kSoKindAirdodge = 5
    };

    struct SlideOffTimingInput {
        s32 frame;
        s16 status;
        s16 hitlag;
        s16 hitstun;
        u8 airborne;
        u8 onPlatform;
        u8 actionable;
        u8 outOfPlay;
        float vx;
        float vy;
        u8 eventCount;
        SogStatusEv events[kSogMaxEvents];
    };

    struct SlideOffTimingResult {
        bool fired;
        u8 outcome;      // SlideOffEvalOutcome
        u8 counterKind;  // SlideOffCounterKind
        u8 grade;        // SlideOffGrabGrade (0=Red, 1=Gold, 2=Emerald)
        u8 counterFrame; // 1 = f1 Perfect, 0 if no counter
        u8 wastedFrames; // 0 on f1 Perfect, counterFrame - 1 on late
        u8 viaMissFoot;
        s8 slideDir;     // +1 right edge, -1 left edge
        float exitSpeed;
        s32 slideOffFrame;
        s32 frame;
        char title[kSogTextLen];
        char detail[kSogTextLen];
    };

    TM_SOG_FN u8 soEvalClassifyCounter(s16 s)
    {
        if (s == game::kStatusAttackAir) return kSoKindAerial;
        if (s == game::kStatusJumpAerial || s == game::kStatusFly) return kSoKindJump;
        if (s >= game::kStatusSpecialN && s <= game::kStatusSpecialLw) return kSoKindSpecial;
        if (s == game::kStatusEscapeAir) return kSoKindAirdodge;
        return kSoKindNone;
    }

    TM_SOG_FN void sogEmitSlideOff(SlideOffTimingResult& last, u8 viaMf, s8 sDir, float exitSpd, s32 soFrame,
                                   u8 outcome, u8 counterKind, u8 cFrame, u8 wasted, s32 frame)
    {
        memset(&last, 0, sizeof(last));
        last.fired = true;
        last.outcome = outcome;
        last.counterKind = counterKind;
        last.counterFrame = cFrame;
        last.wastedFrames = wasted;
        last.viaMissFoot = viaMf;
        last.slideDir = sDir;
        last.exitSpeed = exitSpd;
        last.slideOffFrame = soFrame;
        last.frame = frame;

        const char* kindName = "Slide-Off";
        if (counterKind == kSoKindWaveland) kindName = "Slide-Off WL";
        else if (counterKind == kSoKindAerial) kindName = "Slide-Off Air";
        else if (counterKind == kSoKindJump) kindName = "Slide-Off Jump";
        else if (counterKind == kSoKindSpecial) kindName = "Slide-Off Spec";
        else if (counterKind == kSoKindAirdodge) kindName = "Slide-Off AD";
        sogCopy(last.title, 0, kSogTextLen, kindName);

        if (outcome == kSoEvalPerfect)
        {
            last.grade = kSogGradeEmerald;
            sogCopy(last.detail, 0, kSogTextLen, "f1 Perfect");
        }
        else if (outcome == kSoEvalLate)
        {
            last.grade = (wasted <= 3) ? static_cast<u8>(kSogGradeGold) : static_cast<u8>(kSogGradeRed);
            int p = sogCopy(last.detail, 0, kSogTextLen, "+");
            p = sogAppendUint(last.detail, p, kSogTextLen, wasted);
            sogCopy(last.detail, p, kSogTextLen, "f Late");
        }
        else
        {
            last.grade = kSogGradeRed;
            sogCopy(last.detail, 0, kSogTextLen, "No Counter");
        }
    }

    struct SlideOffTimingEval {
        u8 phase; // 0 idle, 1 platformHit, 2 airWatch, 3 wavelandConfirm
        u8 prevOnPlatform;
        u8 viaMissFoot;
        u8 pendingCounterFrame;
        u8 pendingWastedFrames;
        s8 slideDir;
        s16 prevStatus;
        s32 slideOffFrame;
        s32 firstActionableFrame;
        s32 airdodgeStartFrame;
        float exitSpeed;
        SlideOffTimingResult last;

        inline void reset()
        {
            memset(this, 0, sizeof(*this));
            prevStatus = -1;
            slideOffFrame = kSogNoFrame;
            firstActionableFrame = kSogNoFrame;
            airdodgeStartFrame = kSogNoFrame;
            last.slideOffFrame = kSogNoFrame;
            last.frame = kSogNoFrame;
        }

        inline void emit(u8 outcome, u8 counterKind, u8 cFrame, u8 wasted, s32 frame)
        {
            sogEmitSlideOff(last, viaMissFoot, slideDir, exitSpeed, slideOffFrame,
                            outcome, counterKind, cFrame, wasted, frame);
            phase = 0;
        }

#ifdef __MWERKS__
#pragma dont_inline on
#endif

        inline bool sogIsPlatHitStatus(s16 s)
        {
            return s == game::kStatusDamage
                   || s == game::kStatusDamageFly
                   || s == game::kStatusDamageFlyRoll
                   || s == game::kStatusDamageFall
                   || (s >= game::kStatusDown && s <= game::kStatusDownWaitContinue)
                   || s == game::kStatusPassive;
        }

        inline bool sogIsTumblePlatStatus(s16 s)
        {
            return s == game::kStatusDamageFly
                   || s == game::kStatusDamageFlyRoll
                   || s == game::kStatusDamageFall
                   || (s >= game::kStatusDown && s <= game::kStatusDownWaitContinue)
                   || s == game::kStatusPassive;
        }

        inline bool step(const SlideOffTimingInput& in)
        {
            last.fired = false;
            if (in.outOfPlay != 0 || in.status == game::kStatusDead)
            {
                phase = 0;
                prevOnPlatform = 0;
                prevStatus = in.status;
                return false;
            }

            const bool ev43To44 = sogEventMatches(in.events, in.eventCount, game::kStatusDamage, game::kStatusDamageAir);
            const bool ev43ToMf = sogEventMatches(in.events, in.eventCount, game::kStatusDamage, game::kStatusMissFoot);
            const bool evToFall = sogEventMatches(in.events, in.eventCount, -1, game::kStatusFall);
            const bool evToMf = sogEventMatches(in.events, in.eventCount, -1, game::kStatusMissFoot);

            if (phase == 0)
            {
                const bool onPlat = (in.onPlatform != 0) || (prevOnPlatform != 0);
                if (in.onPlatform != 0 && sogIsPlatHitStatus(in.status))
                {
                    phase = 1;
                    viaMissFoot = 0;
                    firstActionableFrame = kSogNoFrame;
                    prevOnPlatform = in.onPlatform;
                    prevStatus = in.status;
                    return false;
                }
                if (onPlat && (ev43To44 || ev43ToMf || (sogIsTumblePlatStatus(prevStatus) && (evToFall || evToMf))))
                {
                    phase = 1;
                    viaMissFoot = 0;
                    firstActionableFrame = kSogNoFrame;
                }
            }

            if (phase == 1)
            {
                const bool fromGrounded = (prevStatus == game::kStatusDamage);
                const bool fromTumble = sogIsTumblePlatStatus(prevStatus);
                const bool slid44 = ev43To44
                                    || ((fromGrounded || fromTumble) && in.status == game::kStatusDamageAir
                                        && in.airborne != 0 && in.onPlatform == 0);
                const bool slidMf = ev43ToMf
                                    || ((fromGrounded || fromTumble)
                                        && (in.status == game::kStatusMissFoot || evToMf));
                const bool slidFall = (fromGrounded || fromTumble) && in.airborne != 0 && in.onPlatform == 0
                                      && (in.status == game::kStatusFall || evToFall
                                          || soEvalClassifyCounter(in.status) != kSoKindNone);
                if (slid44 || slidMf || slidFall)
                {
                    exitSpeed = math::absf(in.vx);
                    slideDir = static_cast<s8>((in.vx < 0.0f) ? -1 : 1);
                    slideOffFrame = in.frame;
                    viaMissFoot = static_cast<u8>(slidMf ? 1 : 0);
                    firstActionableFrame = kSogNoFrame;
                    phase = 2;
                }
                else if (in.onPlatform == 0 && in.airborne != 0 && in.hitlag <= 0 && in.vy > 0.35f
                         && (in.status == game::kStatusDamageFly || in.status == game::kStatusDamageFlyRoll))
                {
                    // Launched upward off the platform in tumble (no ASDI-down slide-off).
                    phase = 0;
                }
                else if (!sogIsPlatHitStatus(in.status))
                {
                    phase = 0;
                }
            }

            if (phase == 2)
            {
                u8 ck = soEvalClassifyCounter(in.status);
                bool sameFrameWl = false;
                const u8 evN = in.eventCount > kSogMaxEvents ? static_cast<u8>(kSogMaxEvents) : in.eventCount;
                for (u8 i = 0; i < evN; i++)
                {
                    const u8 eck = soEvalClassifyCounter(in.events[i].status);
                    if (eck != kSoKindNone && ck == kSoKindNone) ck = eck;
                    if (in.events[i].status == game::kStatusLandingFallSpecial
                        && in.events[i].prev == game::kStatusEscapeAir)
                    {
                        sameFrameWl = true;
                    }
                }
                if (in.status == game::kStatusLandingFallSpecial && ck == kSoKindAirdodge)
                {
                    sameFrameWl = true;
                }

                const bool actNow = (in.actionable != 0)
                                    || (in.hitstun <= 0 && in.hitlag <= 0 && in.status != game::kStatusDamageAir)
                                    || (ck != kSoKindNone);
                if (firstActionableFrame == kSogNoFrame && actNow)
                {
                    firstActionableFrame = in.frame;
                }

                if (ck != kSoKindNone)
                {
                    const s32 base = (firstActionableFrame != kSogNoFrame) ? firstActionableFrame : in.frame;
                    const u8 cFrame = math::clampU8(math::maxi(1, static_cast<int>((in.frame - base) + 1)));
                    const u8 wasted = static_cast<u8>(cFrame - 1);
                    const u8 oc = (wasted == 0) ? static_cast<u8>(kSoEvalPerfect) : static_cast<u8>(kSoEvalLate);
                    if (ck == kSoKindAirdodge && !sameFrameWl)
                    {
                        pendingCounterFrame = cFrame;
                        pendingWastedFrames = wasted;
                        airdodgeStartFrame = in.frame;
                        phase = 3;
                        prevOnPlatform = in.onPlatform;
                        prevStatus = in.status;
                        return false;
                    }
                    emit(oc, sameFrameWl ? static_cast<u8>(kSoKindWaveland) : ck, cFrame, wasted, in.frame);
                    prevOnPlatform = in.onPlatform;
                    prevStatus = in.status;
                    return true;
                }

                const bool isDmg = (in.status >= game::kStatusDamage && in.status <= game::kStatusDamageFall);
                const bool reHit = (in.frame > slideOffFrame) && isDmg && in.status != game::kStatusDamageAir;
                const bool landed = (in.frame > slideOffFrame) && (in.airborne == 0);
                const bool timedOut = (in.frame - slideOffFrame) >= kSoCounterWatchMax;
                if (reHit || landed || timedOut)
                {
                    u8 wasted = 0;
                    if (firstActionableFrame != kSogNoFrame && in.frame >= firstActionableFrame)
                    {
                        wasted = math::clampU8(in.frame - firstActionableFrame);
                    }
                    emit(kSoEvalNoCounter, kSoKindNone, 0, wasted, in.frame);
                    prevOnPlatform = in.onPlatform;
                    prevStatus = in.status;
                    return true;
                }
            }
            else if (phase == 3)
            {
                const bool landedWl = (in.status == game::kStatusLandingFallSpecial)
                                      || sogEventMatches(in.events, in.eventCount, -1, game::kStatusLandingFallSpecial);
                const u8 oc = (pendingWastedFrames == 0) ? static_cast<u8>(kSoEvalPerfect) : static_cast<u8>(kSoEvalLate);
                if (landedWl)
                {
                    emit(oc, kSoKindWaveland, pendingCounterFrame, pendingWastedFrames, in.frame);
                    prevOnPlatform = in.onPlatform;
                    prevStatus = in.status;
                    return true;
                }
                if (in.status != game::kStatusEscapeAir || (in.frame - airdodgeStartFrame) >= kSoWavelandConfirmMax)
                {
                    emit(oc, kSoKindAirdodge, pendingCounterFrame, pendingWastedFrames, in.frame);
                    prevOnPlatform = in.onPlatform;
                    prevStatus = in.status;
                    return true;
                }
            }

            prevOnPlatform = in.onPlatform;
            prevStatus = in.status;
            return false;
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
    };

    // =========================================================================
    // 2. PivotGrabEval (IC-Basic[23082] = 4f window + JC Grab / Dash Grab)
    // =========================================================================

    enum PivotGrabOutcome {
        kPgEvalNone = 0,
        kPgEvalPivotPerfect = 1, // f1-2 Emerald
        kPgEvalPivotGood = 2,    // f3-4 Gold (within IC-Basic[23082] = 4f)
        kPgEvalJcGrab = 3,       // Jump-Cancel Grab (JumpSquat -> Catch)
        kPgEvalDashGrab = 4      // CatchDash held past 4f turn window
    };

    struct PivotGrabInput {
        s32 frame;
        s16 status;
        u8 outOfPlay;
        float lr;
        float stickX;
        u8 eventCount;
        SogStatusEv events[kSogMaxEvents];
    };

    struct PivotGrabResult {
        bool fired;
        u8 outcome;        // PivotGrabOutcome
        u8 grade;          // SlideOffGrabGrade (0=Red, 1=Gold, 2=Emerald)
        u8 pivotFrame;     // 1..4 on Pivot Grab; 1+ on JC Grab; 0 on Dash Grab
        u8 facingReversed;
        u8 usedCatchTurn;
        s32 frame;
        char title[kSogTextLen];
        char detail[kSogTextLen];
    };

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    TM_SOG_FN void sogEmitPivotGrab(PivotGrabResult& last, u8 outcome, u8 pf, bool reversed, bool usedTurn, s32 frame)
    {
        memset(&last, 0, sizeof(last));
        last.fired = true;
        last.outcome = outcome;
        last.pivotFrame = pf;
        last.facingReversed = static_cast<u8>(reversed ? 1 : 0);
        last.usedCatchTurn = static_cast<u8>(usedTurn ? 1 : 0);
        last.frame = frame;

        if (outcome == kPgEvalPivotPerfect || outcome == kPgEvalPivotGood)
        {
            last.grade = (outcome == kPgEvalPivotPerfect) ? static_cast<u8>(kSogGradeEmerald)
                                                          : static_cast<u8>(kSogGradeGold);
            sogCopy(last.title, 0, kSogTextLen, "Pivot Grab");
            int p = sogCopy(last.detail, 0, kSogTextLen, "f");
            p = sogAppendUint(last.detail, p, kSogTextLen, pf);
            sogCopy(last.detail, p, kSogTextLen,
                    outcome == kPgEvalPivotPerfect ? "/4 Perfect" : "/4 Good");
        }
        else if (outcome == kPgEvalJcGrab)
        {
            last.grade = (pf <= 1) ? static_cast<u8>(kSogGradeEmerald) : static_cast<u8>(kSogGradeGold);
            sogCopy(last.title, 0, kSogTextLen, "JC Grab");
            int p = sogCopy(last.detail, 0, kSogTextLen, "f");
            p = sogAppendUint(last.detail, p, kSogTextLen, pf);
            sogCopy(last.detail, p, kSogTextLen, " Cancel");
        }
        else
        {
            last.grade = kSogGradeRed;
            sogCopy(last.title, 0, kSogTextLen, "Dash Grab");
            sogCopy(last.detail, 0, kSogTextLen, "Missed Pivot");
        }
    }

    TM_SOG_FN u8 sogFrameDelta1(s32 now, s32 start)
    {
        return math::clampU8(math::maxi(1, static_cast<int>((now - start) + 1)));
    }

    TM_SOG_FN bool sogTryEmitPivot(PivotGrabResult& last, u8 pf, bool reversed, bool usedTurn, s32 frame)
    {
        if (pf > kPgTurnGrabWindow)
        {
            return false;
        }
        const u8 oc = (pf <= kPgPivotPerfectMax) ? static_cast<u8>(kPgEvalPivotPerfect)
                                                 : static_cast<u8>(kPgEvalPivotGood);
        sogEmitPivotGrab(last, oc, pf, reversed, usedTurn, frame);
        return true;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    struct PivotGrabEval {
        u8 dashActive;
        u8 turnActive;
        u8 inCatchDash;
        u8 catchDashReported;
        u8 pivotAttempted;
        u8 inJumpSquatFromDash;
        s16 prevStatus;
        s32 lastDashFrame;
        s32 turnStartFrame;
        s32 jumpSquatStartFrame;
        s32 catchDashStartFrame;
        float dashLr;
        float preTurnLr;
        PivotGrabResult last;

        inline void reset()
        {
            memset(this, 0, sizeof(*this));
            prevStatus = -1;
            lastDashFrame = kSogNoFrame;
            turnStartFrame = kSogNoFrame;
            jumpSquatStartFrame = kSogNoFrame;
            catchDashStartFrame = kSogNoFrame;
            dashLr = 1.0f;
            preTurnLr = 1.0f;
            last.frame = kSogNoFrame;
        }

        inline void emit(u8 outcome, u8 pf, bool reversed, bool usedTurn, s32 frame)
        {
            sogEmitPivotGrab(last, outcome, pf, reversed, usedTurn, frame);
        }

#ifdef __MWERKS__
#pragma dont_inline on
#endif

        inline bool step(const PivotGrabInput& in)
        {
            last.fired = false;
            if (in.outOfPlay != 0 || in.status == game::kStatusDead)
            {
                dashActive = 0;
                turnActive = 0;
                inCatchDash = 0;
                catchDashReported = 0;
                pivotAttempted = 0;
                inJumpSquatFromDash = 0;
                prevStatus = in.status;
                return false;
            }

            const float curLr = (in.lr < 0.0f) ? -1.0f : 1.0f;
            const bool evTurn = sogEventMatches(in.events, in.eventCount, -1, game::kStatusTurn)
                                || sogEventMatches(in.events, in.eventCount, -1, game::kStatusTurnDash)
                                || sogEventMatches(in.events, in.eventCount, -1, game::kStatusTurnRun);
            const bool evCatch = sogEventMatches(in.events, in.eventCount, -1, game::kStatusCatch);
            const bool evCatchDash = sogEventMatches(in.events, in.eventCount, -1, game::kStatusCatchDash);
            const bool evCatchTurn = sogEventMatches(in.events, in.eventCount, -1, game::kStatusCatchTurn);
            const bool evJs = sogEventMatches(in.events, in.eventCount, -1, game::kStatusJumpSquat);

            if (in.status == game::kStatusDash || in.status == game::kStatusRun)
            {
                dashActive = 1;
                dashLr = curLr;
                lastDashFrame = in.frame;
            }

            if ((in.status == game::kStatusTurnDash || in.status == game::kStatusTurnRun
                 || in.status == game::kStatusTurn || evTurn)
                && turnActive == 0)
            {
                if (dashActive != 0 || prevStatus == game::kStatusDash || prevStatus == game::kStatusRun
                    || (lastDashFrame != kSogNoFrame && (in.frame - lastDashFrame) <= 2))
                {
                    turnActive = 1;
                    turnStartFrame = in.frame;
                    preTurnLr = dashLr;
                }
            }

            if ((in.status == game::kStatusJumpSquat || evJs) && inJumpSquatFromDash == 0)
            {
                if (dashActive != 0 || prevStatus == game::kStatusDash || prevStatus == game::kStatusRun
                    || (lastDashFrame != kSogNoFrame && (in.frame - lastDashFrame) <= kPgJcGrabRecentDashMax))
                {
                    inJumpSquatFromDash = 1;
                    jumpSquatStartFrame = in.frame;
                }
            }

            bool emitted = false;
            const bool enteredTurn = (in.status == game::kStatusCatchTurn && prevStatus != game::kStatusCatchTurn)
                                     || evCatchTurn;
            if (enteredTurn)
            {
                u8 pf = 1;
                bool reversed = (curLr * preTurnLr < 0.0f) || (in.status == game::kStatusCatchTurn);
                if (inCatchDash != 0)
                {
                    pf = sogFrameDelta1(in.frame, catchDashStartFrame);
                    reversed = true;
                }
                else if (turnActive != 0)
                {
                    pf = sogFrameDelta1(in.frame, turnStartFrame);
                }
                emitted = sogTryEmitPivot(last, pf, reversed, true, in.frame);
                inCatchDash = 0;
                catchDashReported = 0;
                pivotAttempted = 0;
                turnActive = 0;
                dashActive = 0;
                inJumpSquatFromDash = 0;
            }
            else if ((in.status == game::kStatusCatch && prevStatus != game::kStatusCatch) || evCatch)
            {
                if (turnActive != 0 && (curLr * preTurnLr < 0.0f))
                {
                    emitted = sogTryEmitPivot(last, sogFrameDelta1(in.frame, turnStartFrame), true, false, in.frame);
                }
                else if (inJumpSquatFromDash != 0 || prevStatus == game::kStatusJumpSquat)
                {
                    const u8 pf = (jumpSquatStartFrame != kSogNoFrame)
                                      ? sogFrameDelta1(in.frame, jumpSquatStartFrame)
                                      : static_cast<u8>(1);
                    emit(kPgEvalJcGrab, pf, false, false, in.frame);
                    emitted = true;
                }
                turnActive = 0;
                dashActive = 0;
                inJumpSquatFromDash = 0;
            }
            else if ((in.status == game::kStatusCatchDash && prevStatus != game::kStatusCatchDash) || evCatchDash)
            {
                const bool fromBoostGrab = (prevStatus == game::kStatusAttackDash)
                                           || sogEventMatches(in.events, in.eventCount, -1, game::kStatusAttackDash);
                inCatchDash = fromBoostGrab ? 0u : 1u;
                catchDashReported = 0;
                catchDashStartFrame = in.frame;
                preTurnLr = (dashActive != 0 || turnActive != 0) ? dashLr : curLr;
                pivotAttempted = (!fromBoostGrab && (turnActive != 0 || (in.stickX * preTurnLr <= -0.5f))) ? 1u : 0u;
                turnActive = 0;
                dashActive = 0;
                inJumpSquatFromDash = 0;
            }
            else if (inCatchDash != 0)
            {
                if (in.status == game::kStatusCatchDash && (in.stickX * preTurnLr <= -0.5f))
                {
                    pivotAttempted = 1u;
                }
                const s32 cdFrames = (in.frame - catchDashStartFrame) + 1;
                if (catchDashReported == 0 && pivotAttempted != 0
                    && (in.status != game::kStatusCatchDash || cdFrames > kPgTurnGrabWindow))
                {
                    emit(kPgEvalDashGrab, 0, false, false, in.frame);
                    catchDashReported = 1;
                    emitted = true;
                }
                if (in.status != game::kStatusCatchDash)
                {
                    inCatchDash = 0;
                    catchDashReported = 0;
                    pivotAttempted = 0;
                }
            }
            else
            {
                if (in.status != game::kStatusDash && in.status != game::kStatusRun) dashActive = 0;
                if (in.status != game::kStatusTurn && in.status != game::kStatusTurnDash
                    && in.status != game::kStatusTurnRun)
                {
                    turnActive = 0;
                }
                if (in.status != game::kStatusJumpSquat) inJumpSquatFromDash = 0;
            }

            prevStatus = in.status;
            return emitted;
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
    };
#undef TM_SOG_FN
}
}
