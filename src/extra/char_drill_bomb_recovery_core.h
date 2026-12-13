#pragma once

#include <cstdio>
#include <string.h>
#include <types.h>

#include "extra/char_drill_common_core.h"

// Pure C++03 core engine for Link & Toon Link's Bomb Self-Hit Recovery drill
// (Engine E1).
// Verified Project+ 3.2.1b FitLink.pac, FitToonLink.pac, Tethers.asm, and
// VariableSet.asm facts:
//  - ftKind = 0x02 (Link) & 0x29 (Toon Link).
//  - Spin Attack (Up-B): 0x114 SpecialHiStart/Air -> 0x118 SpecialHi/AirHi;
//    refreshed by airborne bomb self-hit (hitstun > 0 && selfDamageDelta > 0).
//  - Aerial Glide Toss (AGT): Escape_Air (0x21) -> Item_Throw (0x9B);
//    LA-Basic[81] (0x10000051) tracks consecutive mid-air AGT count (0.9^N decay).
//  - Tether: Air_Lasso (0x7F) .. Air_Lasso_Rewind (0x82), Failure (0x83).
//  - Bomb item IDs: Link 0x55 (verified leak-free), Toon Link 0x5B.
namespace tm {
namespace extra {
    enum BombRecoveryConst {
        kBombFtLink = kCdFtLink,
        kBombFtToonLink = kCdFtToonLink,
        kBombStSpecialHi = 0x114,
        kBombStSpecialHiSpin = 0x118,
        kBombStSpecialLw = 0x115,
        kBombStTetherStart = game::kStatusAirLasso,
        kBombStTetherEnd = game::kStatusAirLassoRewind,
        kBombStTetherFail = game::kStatusAirLassoFailure,

        kBombVarAgtCount = 0x10000051, // LA-Basic[81]
        kBombItemLink = 0x55,
        kBombItemToonLink = 0x5B,
        kBombMaxAgtTrack = 16
    };

    enum BombDepthMode {
        kBombDepthMid = 0,
        kBombDepthDeep = 1,
        kBombDepthCorner = 2,
        kBombDepthRandom = 3,
        kBombDepthCount = 4
    };

    enum BombStartPctMode {
        kBombPct0 = 0,
        kBombPct35 = 1,
        kBombPct70 = 2,
        kBombPct105 = 3,
        kBombPctRandom = 4,
        kBombPctCount = 5
    };

    enum BombStartItemMode {
        kBombStartPulled = 0, // Spawn holding bomb for Link (0x55); empty-hand pull for Toon Link
        kBombStartEmpty = 1,
        kBombStartItemCount = 2
    };

    enum BombRecoveryOutcome {
        kBombOutNone = 0,
        kBombOutSelfHitRefresh = 1, // Bomb self-hit refreshed Up-B (0x114/0x118) + recovered (PASS)
        kBombOutSelfHitRecover = 2, // Bomb self-hit + recovered to ledge/stage (PASS)
        kBombOutTetherRecover = 3,  // Recovered via tether 0x7F..0x82 (PASS)
        kBombOutStageRecover = 4,   // Recovered cleanly without bomb/tether (PASS)
        kBombOutKo = 5              // Died in blast zone (FAIL)
    };

    struct BombRecoveryConfig {
        u8 depth;         // BombDepthMode
        u8 side;          // CharDrillSideChoice
        u8 startPct;      // BombStartPctMode
        u8 doubleJump;    // CharDrillDjChoice
        u8 startWithBomb; // BombStartItemMode
        u8 autoReset;     // 0 = Manual, 1 = Auto
    };

    struct BombRecoveryInput {
        s32 frame;
        int ftKind;
        s16 status;
        s16 hitstun;
        u8 airborne;
        u8 outOfPlay;
        u8 opponentDealtHit;
        u8 manualReset;
        s32 laBasic81; // live LA-Basic[81] consecutive AGT count
        float x;
        float y;
        float damage;
        u8 eventCount;
        u8 pad[3];
        CharDrillStatusEvent events[kCharMaxEvents];
    };

    struct BombRecoveryAction {
        u8 requestWarp;
        u8 spendDoubleJump;
        u8 applyPercent;
        u8 requestBombSpawn; // 1 = spawn Link bomb (0x55) in hand on warp
        u8 bombItemKind;     // kBombItemLink (0x55) when requestBombSpawn != 0
        u8 sfxCue;           // CharDrillSfxCue
        u8 pad[2];
        u32 requestSuppressMask;
        float warpX;
        float warpY;
        float warpLr;
        float targetPct;
    };

    struct BombRecoveryState {
        u8 phase;             // CharDrillRepPhase
        u8 phaseTimer;
        u8 activeSide;
        u8 resolvedDepth;
        u8 sawOffstage;
        u8 usedUpB;
        u8 upBRefreshReady;
        u8 usedRefreshedUpB;
        u8 usedTether;
        u8 tetherFailed;
        u8 hasPrevDamage;
        u8 inEscapeAir;
        u8 lastOutcome;       // BombRecoveryOutcome
        u8 peakAgtChain;      // peak LA-Basic[81] (or fallback AGT count) during rep
        u8 selfHitCount;
        u8 upBCount;
        u16 streak;
        u16 bestStreak;
        u32 attempts;
        u32 hits;
        u32 totalSelfHits;
        u32 totalRefreshes;
        float prevDamage;
        u32 rng;
        CharDrillPanelB panelB;
    };

    static inline bool bombIsEligibleFt(int ftKind)
    {
        return ftKind == kBombFtLink || ftKind == kBombFtToonLink;
    }

    static inline bool bombIsSpinStatus(s16 s)
    {
        return s == kBombStSpecialHi || s == kBombStSpecialHiSpin;
    }

    static inline bool bombIsTetherStatus(s16 s)
    {
        return s >= kBombStTetherStart && s <= kBombStTetherEnd;
    }

    // Exact P+ 3.2.1b AGT speed decay multiplier 0.9^N (zero <cmath>).
    static inline float bombAgtDecayMult(int n)
    {
        int c = math::clampi(n, 0, kBombMaxAgtTrack);
        float mult = 1.0f;
        for (int i = 0; i < c; i++)
        {
            mult *= 0.9f;
        }
        return mult;
    }

    static inline int bombAgtDecayPct(int n)
    {
        float m = bombAgtDecayMult(n) * 100.0f;
        return math::clampFloatToS32(m + 0.5f, 0, 100);
    }

    static inline void bombRecoveryDefaults(BombRecoveryConfig& cfg)
    {
        cfg.depth = kBombDepthDeep;
        cfg.side = kCharSideRandom;
        cfg.startPct = kBombPct35;
        cfg.doubleJump = kCharDjNo;
        cfg.startWithBomb = kBombStartPulled;
        cfg.autoReset = 1u;
    }

    static inline void bombRecoverySanitize(const BombRecoveryConfig& raw, BombRecoveryConfig& out)
    {
        out.depth = raw.depth < kBombDepthCount ? raw.depth : static_cast<u8>(kBombDepthDeep);
        out.side = raw.side < kCharSideCount ? raw.side : static_cast<u8>(kCharSideRandom);
        out.startPct = raw.startPct < kBombPctCount ? raw.startPct : static_cast<u8>(kBombPct35);
        out.doubleJump = raw.doubleJump < kCharDjCount ? raw.doubleJump : static_cast<u8>(kCharDjNo);
        out.startWithBomb = raw.startWithBomb < kBombStartItemCount ? raw.startWithBomb : static_cast<u8>(kBombStartPulled);
        out.autoReset = raw.autoReset != 0u ? 1u : 0u;
    }

    static inline void bombRecoveryReset(BombRecoveryState& st, u32 seed = 0x424F4D42u)
    {
        memset(&st, 0, sizeof(st));
        st.phase = kRepIdle;
        st.rng = seed != 0u ? seed : 0x424F4D42u;
    }

    static inline void bombRecoveryFormatPanelB(BombRecoveryState& st)
    {
        char val0[kCharPanelValueBuf];
        char val1[kCharPanelValueBuf];
        char val2[kCharPanelValueBuf];
        u8 g0 = kCharGradeNeutral;
        u8 g1 = kCharGradeNeutral;
        u8 g2 = st.streak > 0u ? static_cast<u8>(kCharGradeEmerald) : static_cast<u8>(kCharGradeNeutral);

        switch (st.lastOutcome)
        {
        case kBombOutSelfHitRefresh:
            snprintf(val0, sizeof(val0), "Refreshed!");
            g0 = kCharGradeEmerald;
            break;
        case kBombOutSelfHitRecover:
            snprintf(val0, sizeof(val0), "Self-Hit!");
            g0 = kCharGradeEmerald;
            break;
        case kBombOutTetherRecover:
            snprintf(val0, sizeof(val0), "Tether Snap");
            g0 = kCharGradeGold;
            break;
        case kBombOutStageRecover:
            snprintf(val0, sizeof(val0), "Recovered");
            g0 = kCharGradeGold;
            break;
        case kBombOutKo:
            snprintf(val0, sizeof(val0), "Missed (KO)");
            g0 = kCharGradeRed;
            break;
        default:
            snprintf(val0, sizeof(val0), "Ready");
            break;
        }

        if (st.peakAgtChain > 0u)
        {
            const int pct = bombAgtDecayPct(static_cast<int>(st.peakAgtChain));
            snprintf(val1, sizeof(val1), "%d%% (x%u)", pct, static_cast<unsigned>(st.peakAgtChain));
            g1 = st.peakAgtChain <= 2u ? static_cast<u8>(kCharGradeEmerald) : static_cast<u8>(kCharGradeGold);
        }
        else
        {
            snprintf(val1, sizeof(val1), "None");
            g1 = kCharGradeNeutral;
        }

        val0[sizeof(val0) - 1] = '\0';
        val1[sizeof(val1) - 1] = '\0';
        charDrillFormatStreak(st.streak, st.bestStreak, val2, static_cast<int>(sizeof(val2)));

        charDrillPanelSetRow(st.panelB, 0, "Refresh", val0, g0);
        charDrillPanelSetRow(st.panelB, 1, "AGT Decay", val1, g1);
        charDrillPanelSetRow(st.panelB, 2, "Streak", val2, g2);
        charDrillPanelCommit(st.panelB);
    }

    static inline float bombRollStartPct(u8 pctMode, u32& rng)
    {
        if (pctMode == kBombPct35) return 35.0f;
        if (pctMode == kBombPct70) return 70.0f;
        if (pctMode == kBombPct105) return 105.0f;
        if (pctMode == kBombPctRandom) return static_cast<float>(charDrillRandU32(rng, 23u) * 5u); // 0..110%
        return 0.0f;
    }

    static inline void bombPrepareSetup(BombRecoveryState& st, const BombRecoveryConfig& cfg,
                                        const StageGeometry& geom, int ftKind, BombRecoveryAction& act)
    {
        CharDrillStageBounds b;
        charDrillStageBounds(geom, b);

        st.activeSide = charDrillResolveSide(cfg.side, st.rng);
        st.resolvedDepth = (cfg.depth == kBombDepthRandom)
                               ? static_cast<u8>(charDrillRandU32(st.rng, 3u))
                               : cfg.depth;
        st.sawOffstage = 0u;
        st.usedUpB = 0u;
        st.upBRefreshReady = 0u;
        st.usedRefreshedUpB = 0u;
        st.usedTether = 0u;
        st.tetherFailed = 0u;
        st.hasPrevDamage = 0u;
        st.inEscapeAir = 0u;
        st.peakAgtChain = 0u;
        st.selfHitCount = 0u;
        st.upBCount = 0u;

        // Offstage spawn boxes relative to chosen ledge lip (dxMin, dxMax, dyMin, dyMax).
        static const float kBoxes[3][4] = {
            {38.0f,  60.0f, -26.0f,   8.0f}, // Mid
            {56.0f,  84.0f, -52.0f, -22.0f}, // Deep
            {72.0f, 104.0f, -68.0f, -36.0f}  // Corner
        };
        const u8 dIdx = st.resolvedDepth < 3u ? st.resolvedDepth : 1u;
        const bool rightSide = (st.activeSide == kCharSideRight);
        const float ledgeX = rightSide ? b.rightX : b.leftX;
        const float ledgeY = rightSide ? b.rightY : b.leftY;
        const float outward = rightSide ? 1.0f : -1.0f;
        const float padX = 22.0f;
        const float padB = 26.0f;
        const float padT = 28.0f;

        const float availOut = rightSide ? (b.blastR - ledgeX - padX) : (ledgeX - b.blastL - padX);
        float spawnX = ledgeX + outward * 36.0f;
        if (availOut >= 12.0f)
        {
            const float hiD = math::minf(kBoxes[dIdx][1], availOut);
            const float loD = math::minf(kBoxes[dIdx][0], hiD * 0.72f);
            spawnX = ledgeX + outward * charDrillRandRange(st.rng, loD, hiD);
        }
        spawnX = math::clampf(spawnX, b.blastL + padX, b.blastR - padX);

        float loY = math::maxf(b.blastB + padB, ledgeY + kBoxes[dIdx][2]);
        float hiY = math::minf(b.blastT - padT, ledgeY + kBoxes[dIdx][3]);
        if (hiY <= loY)
        {
            loY = b.blastB + padB;
            hiY = math::maxf(loY + 4.0f, ledgeY);
        }
        const float spawnY = math::clampf(charDrillRandRange(st.rng, loY, hiY), b.blastB + padB, b.blastT - padT);

        const float pct = bombRollStartPct(cfg.startPct, st.rng);
        st.prevDamage = pct;
        st.hasPrevDamage = 1u;

        act.requestWarp = 1u;
        act.spendDoubleJump = charDrillResolveDj(cfg.doubleJump, st.rng) ? 0u : 1u;
        act.applyPercent = 1u;
        act.targetPct = pct;
        act.requestBombSpawn = (cfg.startWithBomb == kBombStartPulled && bombIsEligibleFt(ftKind)) ? 1u : 0u;
        act.bombItemKind = act.requestBombSpawn != 0u
                               ? static_cast<u8>(ftKind == kBombFtToonLink ? kBombItemToonLink : kBombItemLink)
                               : 0u;
        act.warpX = spawnX;
        act.warpY = spawnY;
        act.warpLr = -outward; // face inward toward stage
        act.requestSuppressMask = kCdBtnAllAction;

        st.phase = kRepSetup;
        st.phaseTimer = static_cast<u8>(kCharSetupSettleFrames);
    }

    static inline void bombCommitOutcome(BombRecoveryState& st, u8 outcome, BombRecoveryAction& act)
    {
        const bool pass = (outcome != kBombOutKo && outcome != kBombOutNone);
        st.lastOutcome = outcome;
        st.attempts++;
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
        bombRecoveryFormatPanelB(st);
        st.phase = kRepResult;
        st.phaseTimer = static_cast<u8>(kCharResultBeatFrames);
    }

    // Steps one live gameplay frame of the Bomb Self-Hit Recovery FSM.
    // Returns true on the exact frame a rep outcome commits.
    static inline bool bombRecoveryStep(BombRecoveryState& st, const BombRecoveryConfig& rawCfg,
                                        const StageGeometry& geom, const BombRecoveryInput& in,
                                        BombRecoveryAction& act)
    {
        memset(&act, 0, sizeof(act));
        BombRecoveryConfig cfg;
        bombRecoverySanitize(rawCfg, cfg);

        charDrillPanelTick(st.panelB);

        if (!bombIsEligibleFt(in.ftKind))
        {
            return false;
        }

        if (in.manualReset != 0u)
        {
            bombPrepareSetup(st, cfg, geom, in.ftKind, act);
            return false;
        }

        if (st.phase == kRepIdle)
        {
            bombPrepareSetup(st, cfg, geom, in.ftKind, act);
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
                st.prevDamage = charDrillSanitize(in.damage, st.prevDamage);
                st.hasPrevDamage = 1u;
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
                    st.usedUpB = 0u;
                    st.upBRefreshReady = 0u;
                    st.usedRefreshedUpB = 0u;
                    st.usedTether = 0u;
                    st.tetherFailed = 0u;
                    st.inEscapeAir = 0u;
                    st.peakAgtChain = 0u;
                    st.selfHitCount = 0u;
                    st.upBCount = 0u;
                    st.prevDamage = charDrillSanitize(in.damage, st.prevDamage);
                    st.hasPrevDamage = 1u;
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
                bombPrepareSetup(st, cfg, geom, in.ftKind, act);
            }
            return false;
        }

        // kRepActive
        const bool died = charDrillIsDeadOrOut(in.status, in.outOfPlay)
                          || charDrillHasEvent(in.events, in.eventCount, game::kStatusDead);
        if (died)
        {
            bombCommitOutcome(st, kBombOutKo, act);
            return true;
        }

        const float curDmg = charDrillSanitize(in.damage, st.prevDamage);
        const float dmgDelta = st.hasPrevDamage != 0u ? (curDmg - st.prevDamage) : 0.0f;

        // Track AGT chain via LA-Basic[81] (with EscapeAir -> ItemThrow fallback).
        if (in.laBasic81 > 0)
        {
            const u8 agtN = static_cast<u8>(math::clampi(in.laBasic81, 0, kBombMaxAgtTrack));
            if (agtN > st.peakAgtChain)
            {
                st.peakAgtChain = agtN;
            }
        }
        else
        {
            if (in.status == game::kStatusEscapeAir || charDrillHasEvent(in.events, in.eventCount, game::kStatusEscapeAir))
            {
                st.inEscapeAir = 1u;
            }
            else if (st.inEscapeAir != 0u
                     && (in.status == game::kStatusItemThrow || charDrillHasEvent(in.events, in.eventCount, game::kStatusItemThrow)))
            {
                if (st.peakAgtChain < kBombMaxAgtTrack)
                {
                    st.peakAgtChain++;
                }
                st.inEscapeAir = 0u;
            }
            else if (in.status != game::kStatusEscapeAir)
            {
                st.inEscapeAir = 0u;
            }
        }

        // Track offstage presence.
        const bool grabbed = charDrillIsLedgeStatus(in.status)
                             || charDrillHasEvent(in.events, in.eventCount, game::kStatusCliffCatchMove)
                             || charDrillHasEvent(in.events, in.eventCount, game::kStatusCliffCatch)
                             || charDrillHasEvent(in.events, in.eventCount, game::kStatusCliffWait);
        if (in.airborne != 0u && !grabbed && !charDrillIsOnStageSafe(geom, in.x, in.y, 0u))
        {
            st.sawOffstage = 1u;
        }

        // Track tether (0x7F..0x82) and tether failure (0x83).
        if (bombIsTetherStatus(in.status)
            || charDrillHasEvent(in.events, in.eventCount, game::kStatusAirLasso)
            || charDrillHasEvent(in.events, in.eventCount, game::kStatusAirLassoHang))
        {
            st.usedTether = 1u;
        }
        if (in.status == kBombStTetherFail || charDrillHasEvent(in.events, in.eventCount, kBombStTetherFail))
        {
            st.tetherFailed = 1u;
        }

        // Track Spin Attack Up-B (0x114 / 0x118) & post-self-hit refresh execution.
        const bool inSpin = bombIsSpinStatus(in.status)
                            || charDrillHasEvent(in.events, in.eventCount, kBombStSpecialHi)
                            || charDrillHasEvent(in.events, in.eventCount, kBombStSpecialHiSpin);
        if (inSpin && st.usedUpB == 0u)
        {
            st.usedUpB = 1u;
            if (st.upBCount < 255u)
            {
                st.upBCount++;
            }
            if (st.upBRefreshReady != 0u)
            {
                st.usedRefreshedUpB = 1u;
                st.upBRefreshReady = 0u;
                st.totalRefreshes++;
            }
        }

        // Track Bomb Self-Hit (airborne, hitstun > 0, positive self damage, not opponent hit).
        if (in.airborne != 0u && !grabbed && in.opponentDealtHit == 0u
            && in.hitstun > 0 && dmgDelta > 0.0f)
        {
            if (st.selfHitCount < 255u)
            {
                st.selfHitCount++;
            }
            st.totalSelfHits++;
            st.usedUpB = 0u;
            st.upBRefreshReady = 1u;
        }

        st.prevDamage = curDmg;
        st.hasPrevDamage = 1u;

        // Resolve recovery success on ledge grab or safe onstage landing.
        const bool landedSafe = (st.sawOffstage != 0u) && charDrillIsOnStageSafe(geom, in.x, in.y, in.airborne)
                                && in.hitstun <= 0 && !charDrillIsDamageStatus(in.status);
        if (grabbed || landedSafe)
        {
            u8 outcome = kBombOutStageRecover;
            if (st.selfHitCount > 0u && st.usedRefreshedUpB != 0u)
            {
                outcome = kBombOutSelfHitRefresh;
            }
            else if (st.selfHitCount > 0u)
            {
                outcome = kBombOutSelfHitRecover;
            }
            else if (st.usedTether != 0u)
            {
                outcome = kBombOutTetherRecover;
            }
            bombCommitOutcome(st, outcome, act);
            return true;
        }

        return false;
    }
}
}
