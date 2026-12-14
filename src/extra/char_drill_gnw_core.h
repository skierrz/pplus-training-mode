#pragma once

#include <cstdio>
#include <string.h>
#include <types.h>

#include "extra/char_drill_common_core.h"

// Pure C++03 core engines for BOTH Mr. Game & Watch drills:
//  (a) Bucket Brake Survival (Engine E3)
//  (b) Judge Parity Reaction (Engine E4)
//
// Verified Project+ 3.2.1b FitGameWatch.pac & ft_gamewatch.rel facts:
//  - ftKind = 0x12 (Mr. Game & Watch, weight 75).
//  - Bucket Brake (verified in FitGameWatch.pac + live P+ 3.2.1b Dolphin RAM):
//      0x115 (SpecialLw) dispatches to 0x119 (SpecialAirLw, Sub 0x1EA) when
//      LA-Float[19] < 3.0f, or 0x11B (SpecialLwShoot, NO Bucket Brake) when
//      LA-Float[19] >= 3.0f.
//      Frame 1 of airborne 0x119 cuts Control (id2) horizontal velocity to
//      0.60x (* 1/1.6667, NO lockout; Damage id4 knockback stays intact in P+ 3.2.1b),
//      clears Gravity (id1) fall speed, and applies +0.055/f vertical lift with a
//      -1.2 fall clamp once per airtime via LA-Bit[114] (0x12000072), cleared
//      only in Wait1 / CaptureCut.
//  - Judge Parity:
//      Status 0x113 (SpecialS).
//      LA-Basic[67] (0x10000043) = NEXT Judge (0..8 for #1..#9).
//      LA-Basic[68] (0x10000044) = CURRENT Judge (0..8 for #1..#9).
//      Frame 16 (t=15): panel sign (RA-Bit[19]), parity dots (RA-Bit[33]), and
//      hitbox (f16..29; #5 f16..30; FAF f50 -> 34f window f16..50) activate.
//      Parity dots read LA-Basic[67] (NEXT):
//        {1, 3, 5, 7}    -> 2 dots (EVEN: #2, #4, #6, #8)
//        {0, 2, 4, 6, 8} -> 1 dot  (ODD:  #1, #3, #5, #7, #9)
namespace tm {
namespace extra {
    enum GnwDrillConst {
        kGnwFtKind = kCdFtGnw, // 0x12
        kGnwWeight = 75,

        // Bucket Brake constants
        kGnwStSpecialLw = game::kStatusSpecialLw, // 0x115
        kGnwStBucketAir = 0x119,                  // SpecialAirLw (Sub 0x1EA)
        kGnwStBucketShoot = 0x11B,                // SpecialLwShoot (3/3 full lockout)
        kGnwSubBucketAir = 0x1EA,
        kGnwVarBucketFill = 0x11000013,           // LA-Float[19] (0..3)
        kGnwVarVertFloatLock = 0x12000072,        // LA-Bit[114] (cleared Wait1 / CaptureCut)
        kGnwBucketFullCount = 3,

        // Judge Parity constants
        kGnwStJudge = game::kStatusSpecialS,      // 0x113
        kGnwVarJudgeNext = 0x10000043,            // LA-Basic[67] = NEXT (0..8)
        kGnwVarJudgeCur = 0x10000044,             // LA-Basic[68] = CURRENT (0..8)
        kGnwVarJudgeSignBit = 0x22000013,         // RA-Bit[19] (f16)
        kGnwVarJudgeDotsBit = 0x22000021,         // RA-Bit[33] (f16)
        kGnwJudgeCueFrame = 16,
        kGnwJudgeHitEndF = 29,
        kGnwJudgeHit5EndF = 30,
        kGnwJudgeFaf = 50,
        kGnwJudgeReactWindow = 34,                // f16..50
        kGnwJudgeTimeoutAfterCue = 56
    };

    // =========================================================================
    // (a) Mr. Game & Watch - Bucket Brake Survival (Engine E3)
    // =========================================================================

    enum GnwLaunchPower {
        kGnwLaunchMid = 0,
        kGnwLaunchHeavy = 1,
        kGnwLaunchLethal = 2,
        kGnwLaunchRandom = 3,
        kGnwLaunchCount = 4
    };

    enum GnwBucketFillMode {
        kGnwFillEmpty = 0,    // 0/3 fills
        kGnwFillTwo = 1,      // 2/3 fills (last safe brake slot)
        kGnwFillFullWarn = 2, // 3/3 full bucket -> 0x11B lockout trap
        kGnwFillRandom = 3,   // Mix of 0, 2, and 3
        kGnwFillCount = 4
    };

    enum GnwBucketOutcome {
        kGnwBucketOutNone = 0,
        kGnwBucketOutSaved = 1,           // Verified 0.60x Bucket Brake + survived/recovered (PASS)
        kGnwBucketOutBrakedSafe = 2,      // Used 0x119 Bucket Brake + recovered (PASS)
        kGnwBucketOutSurvivedNoBrake = 3, // Recovered without 0x119 (PASS)
        kGnwBucketOutFullLockout = 4,     // Hit 3/3 0x11B full-bucket lockout and died (FAIL)
        kGnwBucketOutKo = 5               // Side/bottom blast-zone KO (FAIL)
    };

    struct GnwBucketConfig {
        u8 launchPower; // GnwLaunchPower
        u8 bucketFill;  // GnwBucketFillMode
        u8 side;        // CharDrillSideChoice (blastzone side)
        u8 autoReset;   // 0 = Manual, 1 = Auto
    };

    struct GnwBucketInput {
        s32 frame;
        int ftKind;
        s16 status;
        s16 motionKind;
        s16 hitstun;
        u8 airborne;
        u8 outOfPlay;
        u8 manualReset;
        u8 laBit114;   // live LA-Bit[114] vertical float lockout
        float laFloat19; // live LA-Float[19] bucket fill (0..3)
        float x;
        float y;
        float vx;
        float vy;
        u8 eventCount;
        u8 pad[3];
        CharDrillStatusEvent events[kCharMaxEvents];
    };

    struct GnwBucketAction {
        u8 requestWarp;
        u8 warpAirborne;
        u8 applyLaunchVel;
        u8 writeWorkVars;
        u8 fullBucketWarn; // 1 whenever LA-Float[19] >= 3.0f
        u8 sfxCue;         // CharDrillSfxCue
        u8 pad[2];
        u32 requestSuppressMask;
        float warpX;
        float warpY;
        float warpLr;
        float launchVx;
        float launchVy;
        s16 launchHitstun;
        u16 pad1;
        float setLaFloat19;
        u8 setLaBit114;
        u8 pad2[3];
    };

    struct GnwBucketState {
        u8 phase;           // CharDrillRepPhase
        u8 phaseTimer;
        u8 activeSide;
        u8 sawOffstage;
        u8 inBucketAir;
        u8 sawBucketAir;
        u8 sawFullLockout;
        u8 verifiedVxCut;
        u8 usedVertFloat;
        u8 vertFloatLocked;
        u8 prevLaBit114;
        u8 brakeCount;
        u8 bucketAirFrames;
        u8 lastCutPct;      // rounded |postVx|/|preVx| * 100 (~60)
        u8 lastOutcome;     // GnwBucketOutcome
        u16 streak;
        u16 bestStreak;
        u32 attempts;
        u32 hits;
        u32 totalBrakes;
        u32 totalFullLockouts;
        float prevVx;
        float preBrakeVx;
        float peakLaunchVx;
        float minBlastMargin;
        u32 rng;
        CharDrillPanelB panelB;
    };

    static inline float gnwBucketExpectedVx(float preVx)
    {
        return charDrillSanitize(preVx, 0.0f) * 0.60f;
    }

    static inline bool gnwBucketIsFull(float laFloat19)
    {
        const float f = charDrillSanitize(laFloat19, 0.0f);
        return f >= static_cast<float>(kGnwBucketFullCount) - 0.01f;
    }

    // Verifies Frame 1 airborne 0x119 horizontal velocity 0.60x cut (1 / 1.6667).
    static inline bool gnwBucketVerifyCut(float preVx, float postVx)
    {
        const float pre = math::absf(charDrillSanitize(preVx, 0.0f));
        const float post = math::absf(charDrillSanitize(postVx, 0.0f));
        if (pre < 0.4f)
        {
            return false;
        }
        return post <= pre * 0.68f + 0.05f;
    }

    static inline void gnwBucketDefaults(GnwBucketConfig& cfg)
    {
        cfg.launchPower = kGnwLaunchHeavy;
        cfg.bucketFill = kGnwFillEmpty;
        cfg.side = kCharSideRandom;
        cfg.autoReset = 1u;
    }

    static inline void gnwBucketSanitize(const GnwBucketConfig& raw, GnwBucketConfig& out)
    {
        out.launchPower = raw.launchPower < kGnwLaunchCount
                              ? raw.launchPower
                              : static_cast<u8>(kGnwLaunchHeavy);
        out.bucketFill = raw.bucketFill < kGnwFillCount
                             ? raw.bucketFill
                             : static_cast<u8>(kGnwFillEmpty);
        out.side = raw.side < kCharSideCount ? raw.side : static_cast<u8>(kCharSideRandom);
        out.autoReset = raw.autoReset != 0u ? 1u : 0u;
    }

    static inline void gnwBucketReset(GnwBucketState& st, u32 seed = 0x474E5742u)
    {
        memset(&st, 0, sizeof(st));
        st.phase = kRepIdle;
        st.minBlastMargin = 999.0f;
        st.rng = seed != 0u ? seed : 0x474E5742u;
    }

    static inline void gnwBucketFormatPanelB(GnwBucketState& st)
    {
        char val0[kCharPanelValueBuf];
        char val1[kCharPanelValueBuf];
        char val2[kCharPanelValueBuf];
        u8 g0 = kCharGradeNeutral;
        u8 g1 = kCharGradeNeutral;
        u8 g2 = st.streak > 0u ? static_cast<u8>(kCharGradeEmerald) : static_cast<u8>(kCharGradeNeutral);

        switch (st.lastOutcome)
        {
        case kGnwBucketOutSaved:
        case kGnwBucketOutBrakedSafe:
            snprintf(val0, sizeof(val0), "Braked!");
            g0 = (st.lastOutcome == kGnwBucketOutSaved)
                     ? static_cast<u8>(kCharGradeEmerald)
                     : static_cast<u8>(kCharGradeGold);
            break;
        case kGnwBucketOutSurvivedNoBrake:
            snprintf(val0, sizeof(val0), "No Brake");
            g0 = kCharGradeGold;
            break;
        case kGnwBucketOutFullLockout:
            snprintf(val0, sizeof(val0), "Full Lock!");
            g0 = kCharGradeRed;
            break;
        case kGnwBucketOutKo:
            snprintf(val0, sizeof(val0), "KO");
            g0 = kCharGradeRed;
            break;
        default:
            snprintf(val0, sizeof(val0), "Ready");
            break;
        }

        if (st.sawFullLockout != 0u)
        {
            snprintf(val1, sizeof(val1), "3/3 Full!");
            g1 = kCharGradeRed;
        }
        else if (st.verifiedVxCut != 0u)
        {
            const unsigned pct = st.lastCutPct > 100u ? 100u : static_cast<unsigned>(st.lastCutPct);
            if (st.vertFloatLocked != 0u)
            {
                snprintf(val1, sizeof(val1), "%u%% Cut", pct);
                g1 = kCharGradeGold;
            }
            else
            {
                snprintf(val1, sizeof(val1), "%u%% Brake", pct);
                g1 = kCharGradeEmerald;
            }
        }
        else if (st.usedVertFloat != 0u && st.vertFloatLocked == 0u)
        {
            snprintf(val1, sizeof(val1), "Float OK");
            g1 = kCharGradeEmerald;
        }
        else if (st.sawBucketAir != 0u && st.vertFloatLocked != 0u)
        {
            snprintf(val1, sizeof(val1), "Float Lock");
            g1 = kCharGradeGold;
        }
        else if (st.sawBucketAir != 0u)
        {
            snprintf(val1, sizeof(val1), "Air Brake");
            g1 = kCharGradeGold;
        }
        else
        {
            snprintf(val1, sizeof(val1), "--");
            g1 = kCharGradeNeutral;
        }

        val0[sizeof(val0) - 1] = '\0';
        val1[sizeof(val1) - 1] = '\0';
        charDrillFormatStreak(st.streak, st.bestStreak, val2, static_cast<int>(sizeof(val2)));

        charDrillPanelSetRow(st.panelB, 0, "Bucket", val0, g0);
        charDrillPanelSetRow(st.panelB, 1, "Brake", val1, g1);
        charDrillPanelSetRow(st.panelB, 2, "Streak", val2, g2);
        charDrillPanelCommit(st.panelB);
    }

    static inline void gnwBucketPrepareSetup(GnwBucketState& st, const GnwBucketConfig& cfg,
                                             const StageGeometry& geom, GnwBucketAction& act)
    {
        CharDrillStageBounds b;
        charDrillStageBounds(geom, b);

        st.activeSide = charDrillResolveSide(cfg.side, st.rng);
        st.sawOffstage = 0u;
        st.inBucketAir = 0u;
        st.sawBucketAir = 0u;
        st.sawFullLockout = 0u;
        st.verifiedVxCut = 0u;
        st.usedVertFloat = 0u;
        st.vertFloatLocked = 0u;
        st.prevLaBit114 = 0u;
        st.brakeCount = 0u;
        st.bucketAirFrames = 0u;
        st.lastCutPct = 0u;
        st.prevVx = 0.0f;
        st.preBrakeVx = 0.0f;
        st.peakLaunchVx = 0.0f;
        st.minBlastMargin = 999.0f;

        const u8 pwr = (cfg.launchPower == kGnwLaunchRandom)
                           ? static_cast<u8>(charDrillRandU32(st.rng, 3u))
                           : cfg.launchPower;
        static const float kVxMag[3] = {2.4f, 3.0f, 3.6f};
        static const float kVyMag[3] = {1.3f, 1.5f, 1.7f};
        static const s16 kHitstun[3] = {16, 20, 24};
        const u8 pIdx = pwr < 3u ? pwr : 1u;

        float fill = 0.0f;
        if (cfg.bucketFill == kGnwFillTwo)
        {
            fill = 2.0f;
        }
        else if (cfg.bucketFill == kGnwFillFullWarn)
        {
            fill = 3.0f;
        }
        else if (cfg.bucketFill == kGnwFillRandom)
        {
            static const float kFills[3] = {0.0f, 2.0f, 3.0f};
            fill = kFills[charDrillRandU32(st.rng, 3u)];
        }

        const bool rightSide = (st.activeSide == kCharSideRight);
        const float outward = rightSide ? 1.0f : -1.0f;
        const float ledgeX = rightSide ? b.rightX : b.leftX;
        const float ledgeY = rightSide ? b.rightY : b.leftY;

        act.requestWarp = 1u;
        act.warpAirborne = 1u;
        act.applyLaunchVel = 1u;
        act.writeWorkVars = 1u;
        act.warpX = math::clampf(ledgeX + outward * 12.0f, b.blastL + 36.0f, b.blastR - 36.0f);
        act.warpY = math::clampf(ledgeY + 24.0f, b.blastB + 36.0f, b.blastT - 36.0f);
        act.warpLr = -outward; // face stage
        act.launchVx = outward * kVxMag[pIdx];
        act.launchVy = kVyMag[pIdx];
        act.launchHitstun = kHitstun[pIdx];
        act.setLaFloat19 = fill;
        act.setLaBit114 = 0u;
        act.fullBucketWarn = gnwBucketIsFull(fill) ? 1u : 0u;
        act.requestSuppressMask = kCdBtnAllAction;

        st.phase = kRepSetup;
        st.phaseTimer = static_cast<u8>(kCharSetupSettleFrames);
    }

    static inline void gnwBucketCommitOutcome(GnwBucketState& st, u8 outcome, GnwBucketAction& act)
    {
        const bool pass = (outcome == kGnwBucketOutSaved
                           || outcome == kGnwBucketOutBrakedSafe
                           || outcome == kGnwBucketOutSurvivedNoBrake);
        st.lastOutcome = outcome;
        st.attempts++;
        if (outcome == kGnwBucketOutFullLockout)
        {
            st.totalFullLockouts++;
        }
        if (pass)
        {
            st.hits++;
            drillBumpStreak(st.streak, st.bestStreak);
            act.sfxCue = kCharSfxSuccess;
        }
        else
        {
            st.streak = 0u;
            act.sfxCue = kCharSfxMiss;
        }
        gnwBucketFormatPanelB(st);
        st.phase = kRepResult;
        st.phaseTimer = static_cast<u8>(kCharResultBeatFrames);
    }

    // Steps one live gameplay frame of Mr. Game & Watch's Bucket Brake Survival FSM.
    static inline bool gnwBucketStep(GnwBucketState& st, const GnwBucketConfig& rawCfg,
                                     const StageGeometry& geom, const GnwBucketInput& in,
                                     GnwBucketAction& act)
    {
        memset(&act, 0, sizeof(act));
        GnwBucketConfig cfg;
        gnwBucketSanitize(rawCfg, cfg);

        charDrillPanelTick(st.panelB);

        if (in.ftKind != kGnwFtKind)
        {
            return false;
        }

        act.fullBucketWarn = gnwBucketIsFull(in.laFloat19) ? 1u : 0u;

        if (in.manualReset != 0u)
        {
            gnwBucketPrepareSetup(st, cfg, geom, act);
            return false;
        }

        if (st.phase == kRepIdle)
        {
            gnwBucketPrepareSetup(st, cfg, geom, act);
            return false;
        }

        if (st.phase == kRepSetup)
        {
            act.requestSuppressMask = kCdBtnAllAction;
            if (st.phaseTimer > 0u)
            {
                st.phaseTimer--;
            }
            if (st.phaseTimer == 0u)
            {
                st.phase = kRepActive;
                st.prevVx = charDrillSanitize(in.vx, 0.0f);
                st.prevLaBit114 = in.laBit114;
            }
            return false;
        }

        if (st.phase == kRepResult)
        {
            if (st.phaseTimer > 0u)
            {
                st.phaseTimer--;
            }
            if (st.phaseTimer == 0u)
            {
                if (cfg.autoReset != 0u)
                {
                    st.phase = kRepReset;
                    st.phaseTimer = static_cast<u8>(kCharResetBeatFrames);
                }
                else
                {
                    st.phase = kRepActive;
                    st.sawOffstage = 0u;
                    st.inBucketAir = 0u;
                    st.sawBucketAir = 0u;
                    st.sawFullLockout = 0u;
                    st.verifiedVxCut = 0u;
                    st.usedVertFloat = 0u;
                    st.vertFloatLocked = 0u;
                    st.brakeCount = 0u;
                    st.bucketAirFrames = 0u;
                    st.lastCutPct = 0u;
                    st.preBrakeVx = 0.0f;
                    st.peakLaunchVx = 0.0f;
                    st.minBlastMargin = 999.0f;
                    st.prevVx = charDrillSanitize(in.vx, 0.0f);
                    st.prevLaBit114 = in.laBit114;
                }
            }
            return false;
        }

        if (st.phase == kRepReset)
        {
            act.requestSuppressMask = kCdBtnAllAction;
            if (st.phaseTimer > 0u)
            {
                st.phaseTimer--;
            }
            if (st.phaseTimer == 0u)
            {
                gnwBucketPrepareSetup(st, cfg, geom, act);
            }
            return false;
        }

        // kRepActive
        CharDrillStageBounds b;
        charDrillStageBounds(geom, b);
        const float curX = charDrillSanitize(in.x, 0.0f);
        const float curVx = charDrillSanitize(in.vx, 0.0f);
        const float marginL = curX - b.blastL;
        const float marginR = b.blastR - curX;
        const float minMargin = marginL < marginR ? marginL : marginR;
        if (minMargin < st.minBlastMargin)
        {
            st.minBlastMargin = minMargin;
        }
        if (math::absf(curVx) > st.peakLaunchVx)
        {
            st.peakLaunchVx = math::absf(curVx);
        }

        const bool died = charDrillIsDeadOrOut(in.status, in.outOfPlay)
                          || charDrillHasEvent(in.events, in.eventCount, game::kStatusDead);
        if (died)
        {
            const u8 out = (st.sawFullLockout != 0u)
                               ? static_cast<u8>(kGnwBucketOutFullLockout)
                               : static_cast<u8>(kGnwBucketOutKo);
            gnwBucketCommitOutcome(st, out, act);
            return true;
        }

        const bool grabbed = charDrillIsLedgeStatus(in.status)
                             || charDrillHasEvent(in.events, in.eventCount, game::kStatusCliffCatchMove)
                             || charDrillHasEvent(in.events, in.eventCount, game::kStatusCliffCatch)
                             || charDrillHasEvent(in.events, in.eventCount, game::kStatusCliffWait);

        if (in.airborne != 0u && !grabbed && !charDrillIsOnStageSafe(geom, curX, in.y, 0u))
        {
            st.sawOffstage = 1u;
        }

        const bool inBucketAirNow = ((in.status == kGnwStBucketAir)
                                     || charDrillHasEvent(in.events, in.eventCount, kGnwStBucketAir))
                                    && (in.airborne != 0u || in.motionKind == kGnwSubBucketAir);
        const bool inBucketShoot = (in.status == kGnwStBucketShoot)
                                   || charDrillHasEvent(in.events, in.eventCount, kGnwStBucketShoot);

        // Entering 0x11B (SpecialLwShoot) from 0x115 occurs only when LA-Float[19] >= 3 (full bucket lockout);
        // P+ clears LA-Float[19] during the dump, so latch lockout unconditionally on 0x11B entry.
        if (inBucketShoot)
        {
            st.sawFullLockout = 1u;
        }

        if (inBucketAirNow)
        {
            if (st.inBucketAir == 0u)
            {
                st.inBucketAir = 1u;
                st.sawBucketAir = 1u;
                st.bucketAirFrames = 1u;
                if (st.brakeCount < 255u)
                {
                    st.brakeCount++;
                }
                st.totalBrakes++;

                // Frame 1 airborne 0x119: latch pre-brake vx & check LA-Bit[114] vertical float lockout.
                if (st.prevLaBit114 != 0u)
                {
                    st.vertFloatLocked = 1u;
                }
                else
                {
                    st.usedVertFloat = 1u;
                }
                st.preBrakeVx = math::absf(st.prevVx) >= 0.4f ? st.prevVx : st.peakLaunchVx;
            }
            else if (st.bucketAirFrames < 255u)
            {
                st.bucketAirFrames++;
            }

            // Sub 0x1EA applies the 0.60x Set/Add Momentum cut on frame 1 of 0x119, which
            // updates kinetic energy either same-frame or on the immediately following frame.
            if (st.verifiedVxCut == 0u && st.bucketAirFrames <= 4u
                && gnwBucketVerifyCut(st.preBrakeVx, curVx))
            {
                st.verifiedVxCut = 1u;
                const float ratio = math::absf(curVx) / math::maxf(math::absf(st.preBrakeVx), 0.01f);
                st.lastCutPct = static_cast<u8>(math::clampFloatToS32(ratio * 100.0f + 0.5f, 0, 100));
            }
        }
        else
        {
            st.inBucketAir = 0u;
            st.bucketAirFrames = 0u;
        }

        st.prevVx = curVx;
        st.prevLaBit114 = in.laBit114;

        // Recovery commit on ledge grab or safe onstage landing.
        const bool landedSafe = (st.sawOffstage != 0u)
                                && charDrillIsOnStageSafe(geom, curX, in.y, in.airborne)
                                && in.hitstun <= 0 && !charDrillIsDamageStatus(in.status);
        if (grabbed || landedSafe)
        {
            u8 outcome = kGnwBucketOutSurvivedNoBrake;
            if (st.verifiedVxCut != 0u || st.usedVertFloat != 0u)
            {
                outcome = kGnwBucketOutSaved;
            }
            else if (st.sawBucketAir != 0u)
            {
                outcome = kGnwBucketOutBrakedSafe;
            }
            gnwBucketCommitOutcome(st, outcome, act);
            return true;
        }

        return false;
    }

    // =========================================================================
    // (b) Mr. Game & Watch - Judge Parity Reaction (Engine E4)
    // =========================================================================

    enum GnwJudgeMode {
        kGnwJudgeModeAny = 0,        // React across all rolls (confirm 7-9 / space 1-6)
        kGnwJudgeModeHighRoll = 1,   // High Roll (7-9) confirm focus
        kGnwJudgeModeNineHunt = 2,   // Hunt #9 using 1-dot ODD parity & burn low rolls
        kGnwJudgeModeParityRead = 3, // Pure 1-dot ODD vs 2-dot EVEN f16 reaction test
        kGnwJudgeModeCount = 4
    };

    enum GnwJudgeBias {
        kGnwBiasRandom = 0,
        kGnwBiasHigh = 1,      // Biased toward 7-9
        kGnwBiasNine = 2,      // Primes NEXT = 8 (#9)
        kGnwBiasParityMix = 3, // 50/50 1-dot ODD vs 2-dot EVEN
        kGnwBiasCount = 4
    };

    enum GnwJudgeOutcome {
        kGnwJudgeOutNone = 0,
        kGnwJudgeOutNineHit = 1,      // Landed #9 Judge hit (PASS)
        kGnwJudgeOutHighConfirm = 2,  // High roll (7-9) hit + follow-up / KO (PASS)
        kGnwJudgeOutParityRead = 3,   // Correct reaction to f16 1-dot/2-dot parity cue (PASS)
        kGnwJudgeOutSafeReset = 4,    // Spaced/reset safely on low roll (1-6) (PASS)
        kGnwJudgeOutWrongRead = 5,    // Wrong parity reaction on f16 cue (FAIL)
        kGnwJudgeOutLate = 6,         // Missed 34f reaction window (FAIL)
        kGnwJudgeOutPunished = 7,     // Hit during Judge recovery (FAIL)
        kGnwJudgeOutKo = 8            // KO'd (FAIL)
    };

    struct GnwJudgeConfig {
        u8 mode;      // GnwJudgeMode
        u8 rollBias;  // GnwJudgeBias
        u8 side;      // CharDrillSideChoice
        u8 autoReset; // 0 = Manual, 1 = Auto
    };

    struct GnwJudgeInput {
        s32 frame;
        int ftKind;
        s16 hmnStatus;
        s16 cpuStatus;
        s16 hmnHitstun;
        s16 cpuHitstun;
        u8 hmnOutOfPlay;
        u8 cpuOutOfPlay;
        u8 hmnHitDealt;
        u8 manualReset;
        s32 laBasic67; // live LA-Basic[67] = NEXT Judge (0..8 for 1..9)
        s32 laBasic68; // live LA-Basic[68] = CURRENT Judge (0..8 for 1..9)
        u8 raBit19;    // f16 panel sign active
        u8 raBit33;    // f16 parity dots active
        u8 hmnEventCount;
        u8 pad;
        u32 buttons;
        u32 triggerButtons;
        float hmnX;
        float hmnY;
        float cpuX;
        float cpuY;
        float cpuDamage;
        CharDrillStatusEvent hmnEvents[kCharMaxEvents];
    };

    struct GnwJudgeAction {
        u8 requestWarp;
        u8 writeWorkVars;
        u8 writeNextOnly; // 1 = write LA-Basic[67] ONLY during 0x113 f1..14 after 0x11AE0 shift
        u8 sfxCue;        // CharDrillSfxCue
        u32 requestSuppressMask;
        float hmnWarpX;
        float hmnWarpY;
        float hmnWarpLr;
        float cpuWarpX;
        float cpuWarpY;
        float cpuWarpLr;
        s32 setLaBasic67; // NEXT Judge (0..8)
        s32 setLaBasic68; // CURRENT Judge (0..8)
    };

    struct GnwJudgeState {
        u8 phase;           // CharDrillRepPhase
        u8 phaseTimer;
        u8 activeSide;
        u8 inJudge;
        u8 judgeFrame;      // 1-indexed frame counter in 0x113
        u8 cueLatched;      // 1 once f16 sign/dots latched
        u8 judgeHitCpu;     // 1 if Judge hitbox connected on f16..30
        u8 hasPrevDamage;
        u8 latchedCur;      // 0..8 (CURRENT)
        u8 latchedNext;     // 0..8 (NEXT)
        u8 latchedDots;     // 1 = ODD (1/3/5/7/9), 2 = EVEN (2/4/6/8)
        u8 lastOutcome;     // GnwJudgeOutcome
        s16 lastReactFrames;
        u16 streak;
        u16 bestStreak;
        u32 attempts;
        u32 hits;
        u32 totalNines;
        u32 totalParityHits;
        s32 cueFrame;
        u32 prevButtons;
        float prevCpuDamage;
        s32 setupNext;
        s32 setupCur;
        u32 rng;
        CharDrillPanelB panelB;
    };

    // Verified P+ 3.2.1b parity dots from LA-Basic[67] (NEXT, 0..8 -> #1..#9):
    // {1, 3, 5, 7} -> 2 dots (EVEN: #2, #4, #6, #8);
    // {0, 2, 4, 6, 8} -> 1 dot (ODD: #1, #3, #5, #7, #9).
    static inline u8 gnwJudgeDotCount(s32 nextRaw)
    {
        const s32 clamped = math::clampi(nextRaw, 0, 8);
        return ((clamped & 1) != 0) ? 2u : 1u;
    }

    static inline u8 gnwJudgeDisplayNum(s32 raw)
    {
        return static_cast<u8>(math::clampi(raw, 0, 8) + 1);
    }

    static inline bool gnwJudgeIsHighRoll(s32 raw)
    {
        const s32 clamped = math::clampi(raw, 0, 8);
        return clamped >= 6; // #7 (6), #8 (7), #9 (8)
    }

    static inline void gnwJudgeDefaults(GnwJudgeConfig& cfg)
    {
        cfg.mode = kGnwJudgeModeParityRead;
        cfg.rollBias = kGnwBiasParityMix;
        cfg.side = kCharSideRight;
        cfg.autoReset = 1u;
    }

    static inline void gnwJudgeSanitize(const GnwJudgeConfig& raw, GnwJudgeConfig& out)
    {
        out.mode = raw.mode < kGnwJudgeModeCount ? raw.mode : static_cast<u8>(kGnwJudgeModeParityRead);
        out.rollBias = raw.rollBias < kGnwBiasCount ? raw.rollBias : static_cast<u8>(kGnwBiasParityMix);
        out.side = raw.side < kCharSideCount ? raw.side : static_cast<u8>(kCharSideRight);
        out.autoReset = raw.autoReset != 0u ? 1u : 0u;
    }

    static inline void gnwJudgeReset(GnwJudgeState& st, u32 seed = 0x474E574Au)
    {
        memset(&st, 0, sizeof(st));
        st.phase = kRepIdle;
        st.cueFrame = kCharNoFrame;
        st.rng = seed != 0u ? seed : 0x474E574Au;
    }

    static inline void gnwJudgeRollPair(u8 mode, u8 bias, u32& rng, s32& outCur, s32& outNext)
    {
        if (mode == kGnwJudgeModeNineHunt || bias == kGnwBiasNine)
        {
            outNext = 8; // NEXT = #9 (1-dot ODD)
            outCur = static_cast<s32>(charDrillRandU32(rng, 8u)); // 0..7 (#1..#8)
            return;
        }
        if (mode == kGnwJudgeModeHighRoll || bias == kGnwBiasHigh)
        {
            outCur = 6 + static_cast<s32>(charDrillRandU32(rng, 3u)); // #7..#9
            outNext = static_cast<s32>(charDrillRandU32(rng, 8u));
            if (outNext >= outCur) outNext++;
            return;
        }
        if (bias == kGnwBiasParityMix)
        {
            const bool wantEven = (charDrillNextRng(rng) & 1u) != 0u;
            if (wantEven)
            {
                static const s8 kEven[4] = {1, 3, 5, 7};
                outNext = kEven[charDrillRandU32(rng, 4u)];
            }
            else
            {
                static const s8 kOdd[5] = {0, 2, 4, 6, 8};
                outNext = kOdd[charDrillRandU32(rng, 5u)];
            }
            outCur = static_cast<s32>(charDrillRandU32(rng, 8u));
            if (outCur >= outNext) outCur++;
            return;
        }
        outCur = static_cast<s32>(charDrillRandU32(rng, 9u));
        outNext = static_cast<s32>(charDrillRandU32(rng, 8u));
        if (outNext >= outCur) outNext++;
    }

    static inline void gnwJudgeFormatPanelB(GnwJudgeState& st)
    {
        char val0[kCharPanelValueBuf];
        char val1[kCharPanelValueBuf];
        char val2[kCharPanelValueBuf];
        u8 g0 = kCharGradeNeutral;
        u8 g1 = kCharGradeNeutral;
        u8 g2 = st.streak > 0u ? static_cast<u8>(kCharGradeEmerald) : static_cast<u8>(kCharGradeNeutral);

        const unsigned num = static_cast<unsigned>(gnwJudgeDisplayNum(static_cast<s32>(st.latchedCur)));
        switch (st.lastOutcome)
        {
        case kGnwJudgeOutNineHit:
            snprintf(val0, sizeof(val0), "#9 Hit!");
            g0 = kCharGradeEmerald;
            break;
        case kGnwJudgeOutHighConfirm:
            snprintf(val0, sizeof(val0), "#%u Confirm", num);
            g0 = kCharGradeEmerald;
            break;
        case kGnwJudgeOutParityRead:
            snprintf(val0, sizeof(val0), "Parity Hit");
            g0 = kCharGradeEmerald;
            break;
        case kGnwJudgeOutSafeReset:
            snprintf(val0, sizeof(val0), "Safe Reset");
            g0 = kCharGradeGold;
            break;
        case kGnwJudgeOutWrongRead:
            snprintf(val0, sizeof(val0), "Wrong Read");
            g0 = kCharGradeRed;
            break;
        case kGnwJudgeOutLate:
            snprintf(val0, sizeof(val0), "Too Slow");
            g0 = kCharGradeRed;
            break;
        case kGnwJudgeOutPunished:
            snprintf(val0, sizeof(val0), "Punished");
            g0 = kCharGradeRed;
            break;
        case kGnwJudgeOutKo:
            snprintf(val0, sizeof(val0), "KO");
            g0 = kCharGradeRed;
            break;
        default:
            snprintf(val0, sizeof(val0), "Ready");
            break;
        }

        const char* row1Label = "Next";
        if (st.latchedDots == 1u || st.latchedDots == 2u)
        {
            if (st.lastReactFrames > 0)
            {
                row1Label = "React";
                const int rf = math::clampi(static_cast<int>(st.lastReactFrames), 1, 99);
                snprintf(val1, sizeof(val1), "%df (%u Dot)", rf, static_cast<unsigned>(st.latchedDots));
                g1 = (rf <= kGnwJudgeReactWindow
                      && (st.lastOutcome == kGnwJudgeOutParityRead
                          || st.lastOutcome == kGnwJudgeOutHighConfirm
                          || st.lastOutcome == kGnwJudgeOutSafeReset
                          || st.lastOutcome == kGnwJudgeOutNineHit))
                         ? static_cast<u8>(kCharGradeEmerald)
                         : static_cast<u8>(kCharGradeGold);
            }
            else
            {
                snprintf(val1, sizeof(val1), "%u Dot (%s)",
                         static_cast<unsigned>(st.latchedDots),
                         st.latchedDots == 1u ? "Odd" : "Even");
                g1 = (st.lastOutcome == kGnwJudgeOutNineHit)
                         ? static_cast<u8>(kCharGradeEmerald)
                         : static_cast<u8>(kCharGradeNeutral);
            }
        }
        else
        {
            snprintf(val1, sizeof(val1), "--");
            g1 = kCharGradeNeutral;
        }

        val0[sizeof(val0) - 1] = '\0';
        val1[sizeof(val1) - 1] = '\0';
        charDrillFormatStreak(st.streak, st.bestStreak, val2, static_cast<int>(sizeof(val2)));

        charDrillPanelSetRow(st.panelB, 0, "Judge", val0, g0);
        charDrillPanelSetRow(st.panelB, 1, row1Label, val1, g1);
        charDrillPanelSetRow(st.panelB, 2, "Streak", val2, g2);
        charDrillPanelCommit(st.panelB);
    }

    static inline void gnwJudgePrepareSetup(GnwJudgeState& st, const GnwJudgeConfig& cfg,
                                            const StageGeometry& geom, GnwJudgeAction& act)
    {
        CharDrillStageBounds b;
        charDrillStageBounds(geom, b);

        st.activeSide = charDrillResolveSide(cfg.side, st.rng);
        st.inJudge = 0u;
        st.judgeFrame = 0u;
        st.cueLatched = 0u;
        st.judgeHitCpu = 0u;
        st.hasPrevDamage = 0u;
        st.cueFrame = kCharNoFrame;
        st.lastReactFrames = 0;

        gnwJudgeRollPair(cfg.mode, cfg.rollBias, st.rng, st.setupCur, st.setupNext);
        st.latchedCur = static_cast<u8>(st.setupCur);
        st.latchedNext = static_cast<u8>(st.setupNext);
        st.latchedDots = gnwJudgeDotCount(st.setupNext);

        const float midX = 0.5f * (b.leftX + b.rightX);
        const float dir = (st.activeSide == kCharSideRight) ? 1.0f : -1.0f;
        const float gap = 14.0f;

        act.hmnWarpX = math::clampf(midX - dir * (gap * 0.5f), b.leftX + 12.0f, b.rightX - 12.0f);
        act.cpuWarpX = math::clampf(act.hmnWarpX + dir * gap, b.leftX + 10.0f, b.rightX - 10.0f);
        act.hmnWarpY = b.floorY;
        act.cpuWarpY = b.floorY;
        act.hmnWarpLr = dir;
        act.cpuWarpLr = -dir;
        act.requestWarp = 1u;
        act.writeWorkVars = 1u;
        // Verified P+ 3.2.1b ft_gamewatch.rel 0x11AE0 shift semantics:
        // On 0x113 entry, prior LA-Basic[67] becomes the active swing (copied to [68]),
        // and a fresh NEXT is written to [67]. Write setupCur into [67] and a distinct
        // value into [68] so swing #1 plays setupCur cleanly; setupNext is then written
        // to [67] ONLY during 0x113 frames 1..14 so frame-16 parity dots match bias.
        act.setLaBasic67 = st.setupCur;
        act.setLaBasic68 = (st.setupCur + 1) % 9;
        act.requestSuppressMask = kCdBtnAllAction;

        st.phase = kRepSetup;
        st.phaseTimer = static_cast<u8>(kCharSetupSettleFrames);
    }

    static inline void gnwJudgeCommitOutcome(GnwJudgeState& st, u8 outcome, s16 reactFrames,
                                             GnwJudgeAction& act)
    {
        const bool pass = (outcome == kGnwJudgeOutNineHit
                           || outcome == kGnwJudgeOutHighConfirm
                           || outcome == kGnwJudgeOutParityRead
                           || outcome == kGnwJudgeOutSafeReset);
        st.lastOutcome = outcome;
        st.lastReactFrames = reactFrames;
        st.attempts++;
        if (outcome == kGnwJudgeOutNineHit)
        {
            st.totalNines++;
        }
        if (outcome == kGnwJudgeOutParityRead)
        {
            st.totalParityHits++;
        }
        if (pass)
        {
            st.hits++;
            drillBumpStreak(st.streak, st.bestStreak);
            act.sfxCue = kCharSfxSuccess;
        }
        else
        {
            st.streak = 0u;
            act.sfxCue = kCharSfxMiss;
        }
        gnwJudgeFormatPanelB(st);
        st.phase = kRepResult;
        st.phaseTimer = static_cast<u8>(kCharResultBeatFrames);
    }

    static inline bool gnwJudgeIsOffenseStatus(s16 status)
    {
        return (status >= game::kStatusAttack && status <= game::kStatusThrow)
               || status == kGnwStJudge
               || status == game::kStatusSpecialN
               || status == game::kStatusSpecialHi;
    }

    static inline bool gnwJudgeIsDefenseStatus(s16 status)
    {
        return (status >= game::kStatusGuardOn && status <= game::kStatusEscapeAir)
               || status == game::kStatusDash
               || status == game::kStatusTurnDash
               || status == game::kStatusJumpSquat
               || status == game::kStatusJump;
    }

    // Steps one live gameplay frame of Mr. Game & Watch's Judge Parity Reaction FSM.
    static inline bool gnwJudgeStep(GnwJudgeState& st, const GnwJudgeConfig& rawCfg,
                                    const StageGeometry& geom, const GnwJudgeInput& in,
                                    GnwJudgeAction& act)
    {
        memset(&act, 0, sizeof(act));
        GnwJudgeConfig cfg;
        gnwJudgeSanitize(rawCfg, cfg);

        charDrillPanelTick(st.panelB);

        if (in.ftKind != kGnwFtKind)
        {
            st.prevButtons = in.buttons;
            return false;
        }

        const u32 rising = in.triggerButtons != 0u ? in.triggerButtons : (in.buttons & ~st.prevButtons);

        if (in.manualReset != 0u)
        {
            gnwJudgePrepareSetup(st, cfg, geom, act);
            st.prevButtons = in.buttons;
            return false;
        }

        if (st.phase == kRepIdle)
        {
            gnwJudgePrepareSetup(st, cfg, geom, act);
            st.prevButtons = in.buttons;
            return false;
        }

        if (st.phase == kRepSetup)
        {
            act.requestSuppressMask = kCdBtnAllAction;
            if (st.phaseTimer > 0u)
            {
                st.phaseTimer--;
            }
            if (st.phaseTimer == 0u)
            {
                st.phase = kRepActive;
                st.prevCpuDamage = charDrillSanitize(in.cpuDamage, 0.0f);
                st.hasPrevDamage = 1u;
            }
            st.prevButtons = in.buttons;
            return false;
        }

        if (st.phase == kRepResult)
        {
            if (st.phaseTimer > 0u)
            {
                st.phaseTimer--;
            }
            if (st.phaseTimer == 0u)
            {
                if (cfg.autoReset != 0u)
                {
                    st.phase = kRepReset;
                    st.phaseTimer = static_cast<u8>(kCharResetBeatFrames);
                }
                else
                {
                    st.phase = kRepActive;
                    st.inJudge = 0u;
                    st.judgeFrame = 0u;
                    st.cueLatched = 0u;
                    st.judgeHitCpu = 0u;
                    st.cueFrame = kCharNoFrame;
                    st.prevCpuDamage = charDrillSanitize(in.cpuDamage, st.prevCpuDamage);
                    st.hasPrevDamage = 1u;
                }
            }
            st.prevButtons = in.buttons;
            return false;
        }

        if (st.phase == kRepReset)
        {
            act.requestSuppressMask = kCdBtnAllAction;
            if (st.phaseTimer > 0u)
            {
                st.phaseTimer--;
            }
            if (st.phaseTimer == 0u)
            {
                gnwJudgePrepareSetup(st, cfg, geom, act);
            }
            st.prevButtons = in.buttons;
            return false;
        }

        // kRepActive
        if (charDrillIsDeadOrOut(in.hmnStatus, in.hmnOutOfPlay))
        {
            gnwJudgeCommitOutcome(st, kGnwJudgeOutKo, 0, act);
            st.prevButtons = in.buttons;
            return true;
        }
        if (st.inJudge == 0u && st.cueLatched == 0u && charDrillIsDeadOrOut(in.cpuStatus, in.cpuOutOfPlay))
        {
            if (cfg.autoReset != 0u)
            {
                st.phase = kRepReset;
                st.phaseTimer = static_cast<u8>(kCharResetBeatFrames);
            }
            st.prevButtons = in.buttons;
            return false;
        }

        const float curCpuDmg = charDrillSanitize(in.cpuDamage, st.prevCpuDamage);
        const float cpuDmgDelta = st.hasPrevDamage != 0u ? (curCpuDmg - st.prevCpuDamage) : 0.0f;
        st.prevCpuDamage = curCpuDmg;
        st.hasPrevDamage = 1u;

        if (in.hmnHitstun > 0 || charDrillIsDamageStatus(in.hmnStatus))
        {
            gnwJudgeCommitOutcome(st, kGnwJudgeOutPunished, 0, act);
            st.prevButtons = in.buttons;
            return true;
        }

        const bool evJudge = charDrillHasEvent(in.hmnEvents, in.hmnEventCount, kGnwStJudge);
        const bool inJudgeNow = (in.hmnStatus == kGnwStJudge) || evJudge;
        const bool cpuHitNow = (in.hmnHitDealt != 0u) || (cpuDmgDelta > 0.0f)
                               || (in.cpuHitstun > 0) || charDrillIsDamageStatus(in.cpuStatus)
                               || charDrillIsDeadOrOut(in.cpuStatus, in.cpuOutOfPlay);

        bool reenteredJudge = false;
        if (inJudgeNow)
        {
            if (st.inJudge == 0u)
            {
                if (st.cueLatched != 0u)
                {
                    reenteredJudge = true;
                }
                st.inJudge = 1u;
                st.judgeFrame = 1u;
            }
            else if (st.judgeFrame < 255u)
            {
                st.judgeFrame++;
            }

            // In Nine Hunt mode, swinging a 2nd Judge after burning a low roll resets cue latch for the new swing.
            if (reenteredJudge && cfg.mode == kGnwJudgeModeNineHunt && !gnwJudgeIsHighRoll(static_cast<s32>(st.latchedCur)))
            {
                st.cueLatched = 0u;
                st.judgeHitCpu = 0u;
                st.cueFrame = kCharNoFrame;
                reenteredJudge = false;
            }

            // During 0x113 frames 1..14 (after 0x11AE0 shifts old [67] -> [68]), enforce
            // configured NEXT parity/9-hunt bias in LA-Basic[67] without touching [68].
            if (st.cueLatched == 0u && st.judgeFrame < kGnwJudgeCueFrame
                && (cfg.mode == kGnwJudgeModeNineHunt || cfg.rollBias == kGnwBiasNine
                    || cfg.rollBias == kGnwBiasParityMix))
            {
                act.writeNextOnly = 1u;
                act.setLaBasic67 = st.setupNext;
            }

            // Frame 16 (t=15): panel sign (RA-Bit[19]), parity dots (RA-Bit[33]), and hitbox activate.
            if (st.cueLatched == 0u
                && (st.judgeFrame >= kGnwJudgeCueFrame || in.raBit19 != 0u || in.raBit33 != 0u))
            {
                st.cueLatched = 1u;
                st.cueFrame = in.frame;
                st.latchedCur = static_cast<u8>(math::clampi(in.laBasic68, 0, 8));
                st.latchedNext = static_cast<u8>(math::clampi(in.laBasic67, 0, 8));
                st.latchedDots = gnwJudgeDotCount(static_cast<s32>(st.latchedNext));
            }

            if (st.cueLatched != 0u && cpuHitNow && st.judgeFrame <= kGnwJudgeHit5EndF)
            {
                st.judgeHitCpu = 1u;
                if (st.latchedCur == 8u && cfg.mode != kGnwJudgeModeParityRead)
                {
                    const s16 rf = static_cast<s16>(math::clampi(in.frame - st.cueFrame, 1, 999));
                    gnwJudgeCommitOutcome(st, kGnwJudgeOutNineHit, rf, act);
                    st.prevButtons = in.buttons;
                    return true;
                }
            }
        }
        else
        {
            st.inJudge = 0u;
        }

        if (st.cueLatched != 0u && st.cueFrame != kCharNoFrame && in.frame > st.cueFrame)
        {
            const s32 elapsed = in.frame - st.cueFrame;
            const s16 reactF = static_cast<s16>(math::clampi(elapsed, 1, 999));

            const bool grabPress = (rising & (kCdBtnAttack | kCdBtnGuard)) == (kCdBtnAttack | kCdBtnGuard);
            const bool offBtn = grabPress || ((rising & (kCdBtnAttack | kCdBtnSpecial | kCdBtnCatch)) != 0u);
            const bool defBtn = !grabPress && ((rising & (kCdBtnGuard | kCdBtnJump)) != 0u);
            const bool offAction = reenteredJudge || (!inJudgeNow && gnwJudgeIsOffenseStatus(in.hmnStatus)) || offBtn;
            const bool defAction = (!inJudgeNow && gnwJudgeIsDefenseStatus(in.hmnStatus)) || defBtn;

            if (cfg.mode == kGnwJudgeModeParityRead)
            {
                // 1-dot ODD next -> offensive follow-up; 2-dot EVEN next -> defensive spacing.
                if (st.latchedDots == 1u)
                {
                    if (offAction)
                    {
                        gnwJudgeCommitOutcome(st, kGnwJudgeOutParityRead, reactF, act);
                        st.prevButtons = in.buttons;
                        return true;
                    }
                    if (defAction)
                    {
                        gnwJudgeCommitOutcome(st, kGnwJudgeOutWrongRead, reactF, act);
                        st.prevButtons = in.buttons;
                        return true;
                    }
                }
                else
                {
                    if (defAction)
                    {
                        gnwJudgeCommitOutcome(st, kGnwJudgeOutParityRead, reactF, act);
                        st.prevButtons = in.buttons;
                        return true;
                    }
                    if (offAction)
                    {
                        gnwJudgeCommitOutcome(st, kGnwJudgeOutWrongRead, reactF, act);
                        st.prevButtons = in.buttons;
                        return true;
                    }
                }
            }
            else if (gnwJudgeIsHighRoll(static_cast<s32>(st.latchedCur)))
            {
                // High roll (#7/#8/#9): confirm a new post-Judge follow-up hit (not stale Judge hitstun) or KO.
                const bool postJudgeConfirm = !inJudgeNow
                                              && ((in.hmnHitDealt != 0u) || (cpuDmgDelta > 0.0f));
                if (postJudgeConfirm || charDrillIsDeadOrOut(in.cpuStatus, in.cpuOutOfPlay))
                {
                    gnwJudgeCommitOutcome(st, kGnwJudgeOutHighConfirm, reactF, act);
                    st.prevButtons = in.buttons;
                    return true;
                }
            }
            else
            {
                // Low roll (#1..#6): space/reset safely without getting hit.
                if (defAction)
                {
                    gnwJudgeCommitOutcome(st, kGnwJudgeOutSafeReset, reactF, act);
                    st.prevButtons = in.buttons;
                    return true;
                }
            }

            if (elapsed > kGnwJudgeTimeoutAfterCue)
            {
                gnwJudgeCommitOutcome(st, kGnwJudgeOutLate, reactF, act);
                st.prevButtons = in.buttons;
                return true;
            }
        }

        st.prevButtons = in.buttons;
        return false;
    }
}
}
