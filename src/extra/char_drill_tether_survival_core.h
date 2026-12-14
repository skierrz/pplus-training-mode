#pragma once

#include <cstdio>
#include <string.h>
#include <types.h>

#include "extra/char_drill_common_core.h"

// Pure C++03 core engine for Zero Suit Samus & Ivysaur's Tether & Ledge-Hog
// Survival drill (Engine E1).
// Verified Project+ 3.2.1b FitSZerosuit.pac, FitPokeFushigisou.pac,
// Ledge.asm:443, and Tethers.asm:49-118 facts:
//  - ftKind = 0x18 (ZSS) & 0x1F (Ivysaur).
//  - Tether statuses: 0x7F..0x82 (AirLasso..Rewind), 0x83 (AirLassoFailure);
//    starters ZSS 0x113 (Side-B) / 0x114 (Up-B) / Zair, Ivysaur 0x114 (Up-B).
//  - Shared tether counter: LA-Basic[62] (0x1000003E, Int_Air_Lasso_Count).
//  - Ledge-Hog Pop: reeling into an occupied ledge writes LA-Float[7] = -3.0f,
//    forces 0x7A (Cliff_Jump2, Sub 0xE0), sets LA-Float[0] = 30.0f (30f heavy
//    landing lag in 0x19 LandingFallSpecial), and restores jumps from LA-Basic[80].
//  - Verified ledge-grab boxes (relative to fighter facing):
//      ZSS Side-B / Zair: X[0..57],   Y[-10..38]
//      ZSS Up-B:          X[-15..37], Y[10..67]
//      Ivysaur Up-B:      X[-10..50], Y[-15..50]
namespace tm {
namespace extra {
    enum TetherSurvivalConst {
        kTetherFtZss = kCdFtZss,
        kTetherFtIvysaur = kCdFtIvysaur,

        kTetherStLasso = game::kStatusAirLasso,           // 0x7F
        kTetherStReach = game::kStatusAirLassoReach,      // 0x80
        kTetherStHang = game::kStatusAirLassoHang,        // 0x81
        kTetherStRewind = game::kStatusAirLassoRewind,    // 0x82
        kTetherStFailure = game::kStatusAirLassoFailure,  // 0x83
        kTetherStHogPop = game::kStatusCliffJump2,        // 0x7A
        kTetherStHeavyLand = game::kStatusLandingFallSpecial, // 0x19
        kTetherStSpecialS = game::kStatusSpecialS,        // 0x113 (ZSS Side-B)
        kTetherStSpecialHi = game::kStatusSpecialHi,      // 0x114 (ZSS / Ivy Up-B)
        kTetherSubHogPop = 0xE0,

        kTetherVarCount = 0x1000003E,       // LA-Basic[62]
        kTetherVarJumpRestore = 0x10000050, // LA-Basic[80]
        kTetherVarLandLag = 0x11000000,     // LA-Float[0] (30.0f after hog pop)
        kTetherVarHogFlag = 0x11000007,     // LA-Float[7] (-3.0f on occupied ledge reel)

        kTetherHeavyLandLagF = 30,
        kTetherMaxAirCount = 3
    };

    enum TetherMoveKind {
        kTetherMoveSideOrZair = 0,
        kTetherMoveUpB = 1
    };

    enum TetherHogMode {
        kTetherHogAlways = 0, // CPU holds ledge -> forces 0x7A hog-pop survival
        kTetherHogMix = 1,    // 50/50 hold ledge vs yield roll
        kTetherHogOff = 2,    // Solo spacing / tether reach practice
        kTetherHogCount = 3
    };

    enum TetherDepthMode {
        kTetherDepthMid = 0,
        kTetherDepthLow = 1,
        kTetherDepthRandom = 2,
        kTetherDepthCount = 3
    };

    enum TetherCpuHoldPhase {
        kTetherCpuIdle = 0,
        kTetherCpuHoldLedge = 1,
        kTetherCpuYieldRoll = 2,
        kTetherCpuDone = 3
    };

    enum TetherSurvivalOutcome {
        kTetherOutNone = 0,
        kTetherOutHogSurvived = 1,    // Tethered hogged ledge -> 0x7A pop -> safe recovery (PASS)
        kTetherOutLedgeSweetspot = 2, // Clean tether -> grabbed open ledge (PASS)
        kTetherOutStageRecover = 3,   // Recovered onstage without hog pop or tether snap (PASS)
        kTetherOutTetherFail = 4,     // Hit 0x83 AirLassoFailure and died (FAIL)
        kTetherOutSd = 5              // Blast-zone KO / SD (FAIL)
    };

    struct TetherSurvivalConfig {
        u8 hogMode;    // TetherHogMode
        u8 depth;      // TetherDepthMode
        u8 doubleJump; // CharDrillDjChoice
        u8 side;       // CharDrillSideChoice
        u8 autoReset;  // 0 = Manual, 1 = Auto
        u8 pad;
    };

    struct TetherSurvivalInput {
        s32 frame;
        int ftKind;
        s16 hmnStatus;
        s16 hmnMotionKind;
        s16 hmnHitstun;
        s16 cpuStatus;
        u8 hmnAirborne;
        u8 hmnOutOfPlay;
        u8 cpuOutOfPlay;
        u8 manualReset;
        s32 laBasic62; // live LA-Basic[62] air lasso count
        float laFloat0; // live LA-Float[0] heavy landing lag (30.0f on hog pop)
        float laFloat7; // live LA-Float[7] (-3.0f on occupied ledge reel)
        float hmnX;
        float hmnY;
        float cpuX;
        float cpuY;
        u8 hmnEventCount;
        u8 pad[3];
        CharDrillStatusEvent hmnEvents[kCharMaxEvents];
    };

    struct TetherCpuCmd {
        u8 active;
        u8 hoggingLedge; // 1 = CPU holds ledge this rep, 0 = yields / off
        u8 yieldTriggered;
        u8 holdPhase;    // TetherCpuHoldPhase
        u32 buttons;     // CharDrillBtnMask (kCdBtnGuard on yield roll)
        float stickX;
        float stickY;
    };

    struct TetherSurvivalAction {
        u8 requestWarp;
        u8 spendDoubleJump;
        u8 cpuWarpToLedge; // 1 = warp CPU onto target ledge to hog/mix
        u8 resetTetherVar; // 1 = zero LA-Basic[62] on setup
        u8 sfxCue;         // CharDrillSfxCue
        u8 pad[3];
        u32 requestSuppressMask;
        float hmnWarpX;
        float hmnWarpY;
        float hmnWarpLr;
        float cpuWarpX;
        float cpuWarpY;
        float cpuWarpLr;
        TetherCpuCmd cpuCmd;
    };

    struct TetherSurvivalState {
        u8 phase;            // CharDrillRepPhase
        u8 phaseTimer;
        u8 activeSide;
        u8 repHogActive;     // 1 = CPU holds ledge this rep, 0 = yields / solo
        u8 cpuHoldPhase;     // TetherCpuHoldPhase
        u8 cpuStepTimer;
        u8 sawOffstage;
        u8 sawTetherAttach;  // 0x80..0x82
        u8 sawTetherFail;    // 0x83
        u8 sawHogPop;        // 0x7A (Cliff_Jump2 / Sub 0xE0) after tether
        u8 sawHeavyLand;     // 0x19 after hog pop
        u8 sawCpuOnLedge;    // 1 once CPU actually grabbed cliff in this rep
        u8 cpuSnapWatchdog;  // frames until retry warpCpuToLedge if CPU missed grab
        u8 cpuSnapRetries;   // retry counter (capped at 3)
        u8 peakTetherCount;  // max LA-Basic[62] observed
        u8 lastLagFrames;    // latched LA-Float[0] (30f on hog pop)
        u8 lastOutcome;      // TetherSurvivalOutcome
        u16 streak;
        u16 bestStreak;
        u32 attempts;
        u32 hits;
        u32 totalHogSurvivals;
        u32 totalTetherFails;
        u32 rng;
        CharDrillPanelB panelB;
    };

    static inline bool tetherIsEligibleFt(int ftKind)
    {
        return ftKind == kTetherFtZss || ftKind == kTetherFtIvysaur;
    }

    static inline bool tetherIsActiveLassoStatus(s16 status)
    {
        return status >= kTetherStLasso && status <= kTetherStRewind;
    }

    // Verified P+ 3.2.1b tether ledge-grab box check relative to fighter facing.
    static inline bool tetherInLedgeBox(int ftKind, u8 moveKind, float fx, float fy, float lr,
                                        float ledgeX, float ledgeY)
    {
        const float sx = charDrillSanitize(fx, 0.0f);
        const float sy = charDrillSanitize(fy, 0.0f);
        const float lx = charDrillSanitize(ledgeX, 0.0f);
        const float ly = charDrillSanitize(ledgeY, 0.0f);
        const float dir = lr < 0.0f ? -1.0f : 1.0f;
        const float relX = (lx - sx) * dir;
        const float relY = ly - sy;

        if (ftKind == kTetherFtIvysaur)
        {
            return relX >= -10.0f && relX <= 50.0f && relY >= -15.0f && relY <= 50.0f;
        }
        if (ftKind == kTetherFtZss)
        {
            if (moveKind == kTetherMoveUpB)
            {
                return relX >= -15.0f && relX <= 37.0f && relY >= 10.0f && relY <= 67.0f;
            }
            return relX >= 0.0f && relX <= 57.0f && relY >= -10.0f && relY <= 38.0f;
        }
        return false;
    }

    static inline void tetherSurvivalDefaults(TetherSurvivalConfig& cfg)
    {
        cfg.hogMode = kTetherHogMix;
        cfg.depth = kTetherDepthMid;
        cfg.doubleJump = kCharDjNo;
        cfg.side = kCharSideRandom;
        cfg.autoReset = 1u;
        cfg.pad = 0u;
    }

    static inline void tetherSurvivalSanitize(const TetherSurvivalConfig& raw, TetherSurvivalConfig& out)
    {
        out.hogMode = raw.hogMode < kTetherHogCount ? raw.hogMode : static_cast<u8>(kTetherHogMix);
        out.depth = raw.depth < kTetherDepthCount ? raw.depth : static_cast<u8>(kTetherDepthMid);
        out.doubleJump = raw.doubleJump < kCharDjCount ? raw.doubleJump : static_cast<u8>(kCharDjNo);
        out.side = raw.side < kCharSideCount ? raw.side : static_cast<u8>(kCharSideRandom);
        out.autoReset = raw.autoReset != 0u ? 1u : 0u;
        out.pad = 0u;
    }

    static inline void tetherSurvivalReset(TetherSurvivalState& st, u32 seed = 0x54455448u)
    {
        memset(&st, 0, sizeof(st));
        st.phase = kRepIdle;
        st.rng = seed != 0u ? seed : 0x54455448u;
    }

    static inline void tetherSurvivalFormatPanelB(TetherSurvivalState& st)
    {
        char val0[kCharPanelValueBuf];
        char val1[kCharPanelValueBuf];
        char val2[kCharPanelValueBuf];
        u8 g0 = kCharGradeNeutral;
        u8 g1 = kCharGradeNeutral;
        u8 g2 = st.streak > 0u ? static_cast<u8>(kCharGradeEmerald) : static_cast<u8>(kCharGradeNeutral);

        switch (st.lastOutcome)
        {
        case kTetherOutHogSurvived:
            snprintf(val0, sizeof(val0), "Pop Saved");
            g0 = kCharGradeEmerald;
            break;
        case kTetherOutLedgeSweetspot:
            snprintf(val0, sizeof(val0), "Sweetspot!");
            g0 = kCharGradeEmerald;
            break;
        case kTetherOutStageRecover:
            snprintf(val0, sizeof(val0), "Recovered");
            g0 = kCharGradeGold;
            break;
        case kTetherOutTetherFail:
            snprintf(val0, sizeof(val0), "Tether Fail");
            g0 = kCharGradeRed;
            break;
        case kTetherOutSd:
            snprintf(val0, sizeof(val0), "SD");
            g0 = kCharGradeRed;
            break;
        default:
            snprintf(val0, sizeof(val0), "Ready");
            break;
        }

        if (st.sawHogPop != 0u)
        {
            const unsigned lag = st.lastLagFrames > 0u
                                     ? static_cast<unsigned>(st.lastLagFrames > 99u ? 99u : st.lastLagFrames)
                                     : static_cast<unsigned>(kTetherHeavyLandLagF);
            snprintf(val1, sizeof(val1), "Pop (%uf)", lag);
            g1 = (st.lastOutcome == kTetherOutHogSurvived) ? static_cast<u8>(kCharGradeEmerald)
                                                           : static_cast<u8>(kCharGradeRed);
        }
        else if (st.sawTetherFail != 0u)
        {
            snprintf(val1, sizeof(val1), "Too Far");
            g1 = kCharGradeRed;
        }
        else if (st.sawTetherAttach != 0u)
        {
            const unsigned cnt = st.peakTetherCount > 0u
                                     ? static_cast<unsigned>(st.peakTetherCount > 9u ? 9u : st.peakTetherCount)
                                     : 1u;
            snprintf(val1, sizeof(val1), "Tether #%u", cnt);
            g1 = kCharGradeEmerald;
        }
        else
        {
            snprintf(val1, sizeof(val1), "No Tether");
            g1 = kCharGradeNeutral;
        }

        val0[sizeof(val0) - 1] = '\0';
        val1[sizeof(val1) - 1] = '\0';
        charDrillFormatStreak(st.streak, st.bestStreak, val2, static_cast<int>(sizeof(val2)));

        charDrillPanelSetRow(st.panelB, 0, "Tether", val0, g0);
        charDrillPanelSetRow(st.panelB, 1, "Ledge", val1, g1);
        charDrillPanelSetRow(st.panelB, 2, "Streak", val2, g2);
        charDrillPanelCommit(st.panelB);
    }

    static inline void tetherPrepareSetup(TetherSurvivalState& st, const TetherSurvivalConfig& cfg,
                                          const StageGeometry& geom, int ftKind, TetherSurvivalAction& act)
    {
        CharDrillStageBounds b;
        charDrillStageBounds(geom, b);

        st.activeSide = charDrillResolveSide(cfg.side, st.rng);
        const u8 resolvedDepth = (cfg.depth == kTetherDepthRandom)
                                     ? static_cast<u8>(charDrillRandU32(st.rng, 2u))
                                     : cfg.depth;
        if (cfg.hogMode == kTetherHogAlways)
        {
            st.repHogActive = 1u;
        }
        else if (cfg.hogMode == kTetherHogMix)
        {
            st.repHogActive = static_cast<u8>(charDrillNextRng(st.rng) & 1u);
        }
        else
        {
            st.repHogActive = 0u;
        }

        st.cpuHoldPhase = (cfg.hogMode == kTetherHogOff)
                              ? static_cast<u8>(kTetherCpuIdle)
                              : static_cast<u8>(kTetherCpuHoldLedge);
        st.cpuStepTimer = 0u;
        st.sawOffstage = 0u;
        st.sawTetherAttach = 0u;
        st.sawTetherFail = 0u;
        st.sawHogPop = 0u;
        st.sawHeavyLand = 0u;
        st.sawCpuOnLedge = 0u;
        st.cpuSnapWatchdog = (cfg.hogMode != kTetherHogOff) ? 6u : 0u;
        st.cpuSnapRetries = 0u;
        st.peakTetherCount = 0u;
        st.lastLagFrames = 0u;

        const bool rightSide = (st.activeSide == kCharSideRight);
        const float ledgeX = rightSide ? b.rightX : b.leftX;
        const float ledgeY = rightSide ? b.rightY : b.leftY;
        const float outward = rightSide ? 1.0f : -1.0f;
        const float padX = 22.0f;
        const float padB = 26.0f;
        const float padT = 28.0f;

        // Place within verified tether reach (ZSS X<=57/Y<=67; Ivysaur X<=50/Y<=50).
        const float maxReachX = (ftKind == kTetherFtIvysaur) ? 44.0f : 48.0f;
        const float avail = rightSide ? (b.blastR - ledgeX - padX) : (ledgeX - b.blastL - padX);
        const float hiD = math::minf(maxReachX, math::maxf(avail, 18.0f));
        const float loD = math::minf(resolvedDepth == kTetherDepthLow ? 22.0f : 28.0f, hiD * 0.72f);

        const float yLoOff = (resolvedDepth == kTetherDepthLow)
                                 ? (ftKind == kTetherFtIvysaur ? -42.0f : -54.0f)
                                 : -28.0f;
        const float yHiOff = (resolvedDepth == kTetherDepthLow) ? -26.0f : -8.0f;
        float loY = math::maxf(b.blastB + padB, ledgeY + yLoOff);
        float hiY = math::minf(b.blastT - padT, ledgeY + yHiOff);
        if (hiY <= loY)
        {
            loY = b.blastB + padB;
            hiY = math::maxf(loY + 4.0f, ledgeY - 6.0f);
        }

        act.requestWarp = 1u;
        act.spendDoubleJump = charDrillResolveDj(cfg.doubleJump, st.rng) ? 0u : 1u;
        act.resetTetherVar = 1u;
        act.hmnWarpX = math::clampf(ledgeX + outward * charDrillRandRange(st.rng, loD, hiD),
                                    b.blastL + padX, b.blastR - padX);
        act.hmnWarpY = math::clampf(charDrillRandRange(st.rng, loY, hiY), b.blastB + padB, b.blastT - padT);
        act.hmnWarpLr = -outward; // face toward ledge

        if (cfg.hogMode != kTetherHogOff)
        {
            act.cpuWarpToLedge = 1u;
            act.cpuWarpX = ledgeX;
            act.cpuWarpY = ledgeY;
            act.cpuWarpLr = -outward;
        }
        else
        {
            act.cpuWarpToLedge = 0u;
            act.cpuWarpX = 0.5f * (b.leftX + b.rightX);
            act.cpuWarpY = b.floorY;
            act.cpuWarpLr = outward;
        }
        act.requestSuppressMask = kCdBtnAllAction;

        st.phase = kRepSetup;
        st.phaseTimer = static_cast<u8>(kCharSetupSettleFrames);
    }

    static inline void tetherStepCpuScript(TetherSurvivalState& st, const TetherSurvivalConfig& cfg,
                                           const TetherSurvivalInput& in, bool hmnStartedTether,
                                           TetherCpuCmd& cmd)
    {
        memset(&cmd, 0, sizeof(cmd));
        if (cfg.hogMode == kTetherHogOff)
        {
            cmd.active = 0u;
            cmd.hoggingLedge = 0u;
            cmd.holdPhase = kTetherCpuIdle;
            return;
        }

        cmd.active = 1u;
        cmd.hoggingLedge = st.repHogActive;

        if (st.repHogActive != 0u)
        {
            // Hold ledge calmly so the player experiences the P+ 3.2.1b 0x7A ledge-hog pop.
            st.cpuHoldPhase = kTetherCpuHoldLedge;
            cmd.holdPhase = st.cpuHoldPhase;
            return;
        }

        // Mix-yield rep: wait until CPU is actionable on CliffWait (0x75) before rolling off
        // so early tethers during 7f CliffCatch (0x73/0x74) never waste the Guard press.
        const bool cpuOnLedge = charDrillIsLedgeStatus(in.cpuStatus);
        const bool cpuCliffWait = (in.cpuStatus == game::kStatusCliffWait);
        if (cpuOnLedge)
        {
            st.sawCpuOnLedge = 1u;
            st.cpuSnapWatchdog = 0u;
        }
        if (st.cpuHoldPhase == kTetherCpuHoldLedge)
        {
            if (cpuCliffWait && hmnStartedTether)
            {
                st.cpuHoldPhase = kTetherCpuYieldRoll;
                st.cpuStepTimer = 0u;
            }
            else if (st.sawCpuOnLedge != 0u && !cpuOnLedge)
            {
                st.cpuHoldPhase = kTetherCpuDone;
            }
        }
        if (st.cpuHoldPhase == kTetherCpuYieldRoll)
        {
            cmd.yieldTriggered = 1u;
            if (!cpuOnLedge || st.cpuStepTimer >= 24u)
            {
                st.cpuHoldPhase = kTetherCpuDone;
            }
            else
            {
                if (cpuCliffWait && ((st.cpuStepTimer & 1u) == 0u || st.cpuStepTimer < 4u))
                {
                    cmd.buttons = kCdBtnGuard; // ledge roll onto stage, vacating cliff
                }
                st.cpuStepTimer++;
            }
        }
        cmd.holdPhase = st.cpuHoldPhase;
    }

    static inline void tetherCommitOutcome(TetherSurvivalState& st, u8 outcome, TetherSurvivalAction& act)
    {
        const bool pass = (outcome == kTetherOutHogSurvived
                           || outcome == kTetherOutLedgeSweetspot
                           || outcome == kTetherOutStageRecover);
        st.lastOutcome = outcome;
        st.attempts++;
        if (outcome == kTetherOutHogSurvived)
        {
            st.totalHogSurvivals++;
        }
        if (outcome == kTetherOutTetherFail)
        {
            st.totalTetherFails++;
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
        tetherSurvivalFormatPanelB(st);
        st.phase = kRepResult;
        st.phaseTimer = static_cast<u8>(kCharResultBeatFrames);
    }

    // Steps one live gameplay frame of the ZSS & Ivysaur Tether & Ledge-Hog Survival FSM.
    // Returns true on the exact frame a rep outcome commits.
    static inline bool tetherSurvivalStep(TetherSurvivalState& st, const TetherSurvivalConfig& rawCfg,
                                          const StageGeometry& geom, const TetherSurvivalInput& in,
                                          TetherSurvivalAction& act)
    {
        memset(&act, 0, sizeof(act));
        TetherSurvivalConfig cfg;
        tetherSurvivalSanitize(rawCfg, cfg);

        charDrillPanelTick(st.panelB);

        if (!tetherIsEligibleFt(in.ftKind))
        {
            return false;
        }

        if (in.manualReset != 0u)
        {
            tetherPrepareSetup(st, cfg, geom, in.ftKind, act);
            return false;
        }

        if (st.phase == kRepIdle)
        {
            tetherPrepareSetup(st, cfg, geom, in.ftKind, act);
            return false;
        }

        if (st.phase == kRepSetup)
        {
            act.requestSuppressMask = kCdBtnAllAction;
            if (cfg.hogMode != kTetherHogOff)
            {
                if (charDrillIsLedgeStatus(in.cpuStatus))
                {
                    st.sawCpuOnLedge = 1u;
                    st.cpuSnapWatchdog = 0u;
                }
                else if (st.cpuSnapWatchdog > 0u)
                {
                    st.cpuSnapWatchdog--;
                }
            }
            if (st.phaseTimer > 0u)
            {
                st.phaseTimer--;
            }
            if (st.phaseTimer == 0u)
            {
                st.phase = kRepActive;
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
                    st.sawTetherAttach = 0u;
                    st.sawTetherFail = 0u;
                    st.sawHogPop = 0u;
                    st.sawHeavyLand = 0u;
                    st.peakTetherCount = 0u;
                    st.lastLagFrames = 0u;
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
                tetherPrepareSetup(st, cfg, geom, in.ftKind, act);
            }
            return false;
        }

        // kRepActive
        const bool died = charDrillIsDeadOrOut(in.hmnStatus, in.hmnOutOfPlay)
                          || charDrillHasEvent(in.hmnEvents, in.hmnEventCount, game::kStatusDead);
        if (died)
        {
            const u8 out = (st.sawTetherFail != 0u)
                               ? static_cast<u8>(kTetherOutTetherFail)
                               : static_cast<u8>(kTetherOutSd);
            tetherCommitOutcome(st, out, act);
            return true;
        }
        if (cfg.hogMode != kTetherHogOff && charDrillIsDeadOrOut(in.cpuStatus, in.cpuOutOfPlay))
        {
            if (cfg.autoReset != 0u)
            {
                st.phase = kRepReset;
                st.phaseTimer = static_cast<u8>(kCharResetBeatFrames);
            }
            else
            {
                st.sawCpuOnLedge = 0u;
                st.cpuHoldPhase = kTetherCpuHoldLedge;
                st.cpuStepTimer = 0u;
                st.cpuSnapWatchdog = 0u;
            }
            return false;
        }

        const bool grabbed = charDrillIsLedgeStatus(in.hmnStatus)
                             || charDrillHasEvent(in.hmnEvents, in.hmnEventCount, game::kStatusCliffCatchMove)
                             || charDrillHasEvent(in.hmnEvents, in.hmnEventCount, game::kStatusCliffCatch)
                             || charDrillHasEvent(in.hmnEvents, in.hmnEventCount, game::kStatusCliffWait);

        if (in.hmnAirborne != 0u && !grabbed && !charDrillIsOnStageSafe(geom, in.hmnX, in.hmnY, 0u))
        {
            st.sawOffstage = 1u;
        }

        const bool inTetherAttach = (in.hmnStatus >= kTetherStReach && in.hmnStatus <= kTetherStRewind)
                                    || charDrillHasEvent(in.hmnEvents, in.hmnEventCount, kTetherStReach)
                                    || charDrillHasEvent(in.hmnEvents, in.hmnEventCount, kTetherStHang)
                                    || charDrillHasEvent(in.hmnEvents, in.hmnEventCount, kTetherStRewind);
        const bool inTetherStart = tetherIsActiveLassoStatus(in.hmnStatus)
                                   || in.hmnStatus == kTetherStSpecialHi
                                   || (in.ftKind == kTetherFtZss && in.hmnStatus == kTetherStSpecialS)
                                   || charDrillHasEvent(in.hmnEvents, in.hmnEventCount, kTetherStLasso);
        const bool inTetherFail = (in.hmnStatus == kTetherStFailure)
                                  || charDrillHasEvent(in.hmnEvents, in.hmnEventCount, kTetherStFailure);
        const bool inHogPop = (in.hmnStatus == kTetherStHogPop)
                              || (!tetherIsActiveLassoStatus(in.hmnStatus)
                                  && in.hmnStatus != game::kStatusCliffCatchMove
                                  && in.hmnStatus != game::kStatusCliffCatch
                                  && in.hmnStatus != game::kStatusCliffWait
                                  && in.hmnMotionKind == kTetherSubHogPop)
                              || charDrillHasEvent(in.hmnEvents, in.hmnEventCount, kTetherStHogPop);
        const bool inHeavyLand = (in.hmnStatus == kTetherStHeavyLand)
                                 || charDrillHasEvent(in.hmnEvents, in.hmnEventCount, kTetherStHeavyLand);

        tetherStepCpuScript(st, cfg, in, inTetherStart || inTetherAttach, act.cpuCmd);
        if (cfg.hogMode != kTetherHogOff && st.sawCpuOnLedge == 0u && st.cpuHoldPhase == kTetherCpuHoldLedge)
        {
            if (charDrillIsLedgeStatus(in.cpuStatus))
            {
                st.sawCpuOnLedge = 1u;
                st.cpuSnapWatchdog = 0u;
            }
            else if (st.cpuSnapRetries < 3u && in.cpuStatus != 0xBD && in.cpuStatus != 0x10B)
            {
                if (st.cpuSnapWatchdog > 0u)
                {
                    st.cpuSnapWatchdog--;
                }
                if (st.cpuSnapWatchdog == 0u)
                {
                    st.cpuSnapRetries++;
                    st.cpuSnapWatchdog = 8u;
                    act.cpuWarpToLedge = 1u;
                }
            }
        }

        if (in.laBasic62 > 0)
        {
            const u8 c = math::clampU8(in.laBasic62);
            if (c > st.peakTetherCount)
            {
                st.peakTetherCount = c;
            }
        }
        if (inTetherAttach)
        {
            st.sawTetherAttach = 1u;
            if (st.peakTetherCount == 0u)
            {
                st.peakTetherCount = 1u;
            }
        }
        if (inTetherFail)
        {
            st.sawTetherFail = 1u;
        }

        // Verified P+ 3.2.1b ledge-hog pop detection: 0x7A (Cliff_Jump2) with LA-Float[7] == -3.0f / LA-Float[0] == 30.0f.
        const float lagF = charDrillSanitize(in.laFloat0, 0.0f);
        const float hogF = charDrillSanitize(in.laFloat7, 0.0f);
        if (inHogPop && (st.sawTetherAttach != 0u || hogF <= -2.5f || lagF >= 29.5f))
        {
            st.sawHogPop = 1u;
            st.lastLagFrames = static_cast<u8>(
                math::clampFloatToS32(lagF >= 1.0f ? (lagF + 0.5f) : static_cast<float>(kTetherHeavyLandLagF),
                                      1, 99));
        }
        if (st.sawHogPop != 0u && inHeavyLand)
        {
            st.sawHeavyLand = 1u;
        }

        // Resolve recovery success on ledge grab or safe onstage landing.
        const bool landedSafe = (st.sawOffstage != 0u)
                                && charDrillIsOnStageSafe(geom, in.hmnX, in.hmnY, in.hmnAirborne)
                                && in.hmnHitstun <= 0 && !charDrillIsDamageStatus(in.hmnStatus);
        if (grabbed || landedSafe)
        {
            u8 outcome = kTetherOutStageRecover;
            if (st.sawHogPop != 0u)
            {
                outcome = kTetherOutHogSurvived;
            }
            else if (grabbed && st.sawTetherAttach != 0u)
            {
                outcome = kTetherOutLedgeSweetspot;
            }
            tetherCommitOutcome(st, outcome, act);
            return true;
        }

        return false;
    }
}
}
