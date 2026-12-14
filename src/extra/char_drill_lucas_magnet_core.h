#pragma once

#include <cstdio>
#include <string.h>
#include <types.h>

#include "extra/char_drill_common_core.h"

// Pure C++03 core engine for Lucas's PSI Magnet Juggling drill (Engine E4).
// Verified Project+ 3.2.1b FitLucas.pac & ft_lucas.rel facts:
//  - ftKind = 0x1A (Lucas).
//  - PSI Magnet statuses:
//      0x115 (SpecialLw): Start (4f)
//      0x11F: Hold (IC-Basic[24006] = 9 min hold; JC opens Hold+1f / Release f2)
//      0x120: Absorb Hit
//      0x121: Release (f1 hitbox dmg=4, angle=127, kbg=80, bkb=77, hl=4f ->
//             37..55f pop-up hitstun; f2 Jump-Cancel into 0x0A/0x0B/0x0C ->
//             RA-Bit[33] 0x22000021 DJC into Aerial 0x33: Nair/Dair f4,
//             Fair/Uair f5, Bair f12).
namespace tm {
namespace extra {
    enum LucasMagnetConst {
        kLucasFtKind = kCdFtLucas,                   // 0x1A
        kLucasStMagStart = game::kStatusSpecialLw,   // 0x115
        kLucasStMagHold = 0x11F,
        kLucasStMagAbsorb = 0x120,
        kLucasStMagRelease = 0x121,
        kLucasVarDjcBit = 0x22000021,                // RA-Bit[33]: DJC active flag

        kLucasJcFastMax = 2,                         // f1..f2 JC grades Emerald
        kLucasJcOkayMax = 5,                         // f3..f5 JC grades Gold
        kLucasIdleEndFrames = 26,                    // CPU free frames before rep closes
        kLucasJcTimeoutFrames = 18                   // frames after Magnet hit to JC
    };

    enum LucasMagnetGoal {
        kLucasGoalJcCancel = 0,     // Hit Magnet + clean Jump-Cancel
        kLucasGoalMagAerial = 1,    // Magnet -> JC -> Aerial / DJC confirm
        kLucasGoalMagChain = 2,     // Chain >= 2 Magnet hits or juggle KO
        kLucasGoalCount = 3
    };

    enum LucasMagnetPctMode {
        kLucasPct0 = 0,
        kLucasPct30 = 1,
        kLucasPct60 = 2,
        kLucasPctRandom = 3,
        kLucasPctCount = 4
    };

    enum LucasMagnetDiMode {
        kLucasDiNone = 0,
        kLucasDiSurvival = 1,
        kLucasDiRandom = 2,
        kLucasDiCount = 3
    };

    enum LucasMagnetOutcome {
        kLucasOutNone = 0,
        kLucasOutChainPass = 1,     // Chain >= 2 Magnets or KO (PASS)
        kLucasOutDjcAerial = 2,     // Magnet -> JC -> DJC Aerial hit (PASS)
        kLucasOutAerialConfirm = 3, // Magnet -> JC -> Aerial hit (PASS)
        kLucasOutCleanJc = 4,       // Clean JC out of Magnet (PASS in JC Cancel)
        kLucasOutLateJc = 5,        // Slow JC or missed aerial follow-up (FAIL / Gold)
        kLucasOutDropped = 6,       // Dropped combo / no JC after Magnet (FAIL)
        kLucasOutKo = 7             // Lucas SD / KO (FAIL)
    };

    struct LucasMagnetConfig {
        u8 goal;      // LucasMagnetGoal
        u8 cpuPct;    // LucasMagnetPctMode
        u8 cpuDi;     // LucasMagnetDiMode
        u8 side;      // CharDrillSideChoice
        u8 autoReset; // 0 = Manual, 1 = Auto
        u8 pad;
    };

    struct LucasMagnetInput {
        s32 frame;
        int ftKind;
        s16 hmnStatus;
        s16 hmnMotionKind;
        s16 hmnHitlag;
        s16 cpuStatus;
        s16 cpuHitstun;
        u8 hmnAirborne;
        u8 hmnOutOfPlay;
        u8 cpuOutOfPlay;
        u8 hmnHitDealt;
        u8 raBit33;       // live RA-Bit[33] DJC flag
        u8 manualReset;
        u8 hmnEventCount;
        float hmnX;
        float hmnY;
        float cpuX;
        float cpuY;
        float cpuDamage;
        CharDrillStatusEvent hmnEvents[kCharMaxEvents];
    };

    struct LucasMagnetAction {
        u8 requestWarp;
        u8 applyCpuPercent;
        u8 sfxCue; // CharDrillSfxCue
        u8 pad;
        u32 requestSuppressMask;
        float hmnWarpX;
        float hmnWarpY;
        float hmnWarpLr;
        float cpuWarpX;
        float cpuWarpY;
        float cpuWarpLr;
        float cpuTargetPct;
    };

    struct LucasMagnetState {
        u8 phase;            // CharDrillRepPhase
        u8 phaseTimer;
        u8 activeSide;
        u8 inMagnet;
        u8 countedReleaseThisCast;
        u8 postMagNonLagFrames;
        u8 sawMagHit;
        u8 sawJc;
        u8 sawDjc;
        u8 sawAerialHit;
        u8 hasPrevDamage;
        u8 cpuFreeFrames;
        u8 magnetHits;
        u8 totalComboHits;
        u8 lastJcFrames;
        u8 lastOutcome;      // LucasMagnetOutcome
        u16 streak;
        u16 bestStreak;
        u16 bestChain;
        u32 attempts;
        u32 hits;
        u32 totalMagnets;
        s32 magHitFrame;
        s32 magOpenFrame;
        s32 jcFrame;
        float prevCpuDamage;
        u32 rng;
        CharDrillPanelB panelB;
    };

    static inline bool lucasIsMagnetStatus(s16 status)
    {
        return status == kLucasStMagStart
               || status == kLucasStMagHold
               || status == kLucasStMagAbsorb
               || status == kLucasStMagRelease;
    }

    static inline bool lucasIsJumpStatus(s16 status)
    {
        return status == game::kStatusJumpSquat
               || status == game::kStatusJump
               || status == game::kStatusJumpAerial;
    }

    static inline void lucasMagnetDefaults(LucasMagnetConfig& cfg)
    {
        cfg.goal = kLucasGoalMagAerial;
        cfg.cpuPct = kLucasPct30;
        cfg.cpuDi = kLucasDiRandom;
        cfg.side = kCharSideRandom;
        cfg.autoReset = 1u;
        cfg.pad = 0u;
    }

    static inline void lucasMagnetSanitize(const LucasMagnetConfig& raw, LucasMagnetConfig& out)
    {
        out.goal = raw.goal < kLucasGoalCount ? raw.goal : static_cast<u8>(kLucasGoalMagAerial);
        out.cpuPct = raw.cpuPct < kLucasPctCount ? raw.cpuPct : static_cast<u8>(kLucasPct30);
        out.cpuDi = raw.cpuDi < kLucasDiCount ? raw.cpuDi : static_cast<u8>(kLucasDiRandom);
        out.side = raw.side < kCharSideCount ? raw.side : static_cast<u8>(kCharSideRandom);
        out.autoReset = raw.autoReset != 0u ? 1u : 0u;
        out.pad = 0u;
    }

    static inline void lucasMagnetReset(LucasMagnetState& st, u32 seed = 0x4C55434Du)
    {
        memset(&st, 0, sizeof(st));
        st.phase = kRepIdle;
        st.magHitFrame = kCharNoFrame;
        st.magOpenFrame = kCharNoFrame;
        st.jcFrame = kCharNoFrame;
        st.rng = seed != 0u ? seed : 0x4C55434Du;
    }

    static inline float lucasRollStartPct(u8 pctMode, u32& rng)
    {
        if (pctMode == kLucasPct0) return 0.0f;
        if (pctMode == kLucasPct30) return 30.0f;
        if (pctMode == kLucasPct60) return 60.0f;
        return static_cast<float>(charDrillRandU32(rng, 15u) * 5u); // 0..70%
    }

    static inline void lucasMagnetClearRepTransient(LucasMagnetState& st)
    {
        st.inMagnet = 0u;
        st.countedReleaseThisCast = 0u;
        st.postMagNonLagFrames = 0u;
        st.sawMagHit = 0u;
        st.sawJc = 0u;
        st.sawDjc = 0u;
        st.sawAerialHit = 0u;
        st.cpuFreeFrames = 0u;
        st.magnetHits = 0u;
        st.totalComboHits = 0u;
        st.lastJcFrames = 0u;
        st.magHitFrame = kCharNoFrame;
        st.magOpenFrame = kCharNoFrame;
        st.jcFrame = kCharNoFrame;
    }

    static inline void lucasMagnetFormatPanelB(LucasMagnetState& st)
    {
        char val0[kCharPanelValueBuf];
        char val1[kCharPanelValueBuf];
        char val2[kCharPanelValueBuf];
        u8 g0 = kCharGradeNeutral;
        u8 g1 = kCharGradeNeutral;
        u8 g2 = st.streak > 0u ? static_cast<u8>(kCharGradeEmerald) : static_cast<u8>(kCharGradeNeutral);

        switch (st.lastOutcome)
        {
        case kLucasOutChainPass:
            snprintf(val0, sizeof(val0), "Chain x%u!",
                     static_cast<unsigned>(st.magnetHits > 99u ? 99u : st.magnetHits));
            g0 = kCharGradeEmerald;
            break;
        case kLucasOutDjcAerial:
            snprintf(val0, sizeof(val0), "JC -> DJC!");
            g0 = kCharGradeEmerald;
            break;
        case kLucasOutAerialConfirm:
            snprintf(val0, sizeof(val0), "JC -> Air!");
            g0 = kCharGradeEmerald;
            break;
        case kLucasOutCleanJc:
            snprintf(val0, sizeof(val0), "Clean JC!");
            g0 = kCharGradeEmerald;
            break;
        case kLucasOutLateJc:
            snprintf(val0, sizeof(val0), "Late JC");
            g0 = kCharGradeGold;
            break;
        case kLucasOutDropped:
            snprintf(val0, sizeof(val0), "Dropped");
            g0 = kCharGradeRed;
            break;
        case kLucasOutKo:
            snprintf(val0, sizeof(val0), "SD");
            g0 = kCharGradeRed;
            break;
        default:
            snprintf(val0, sizeof(val0), "Ready");
            break;
        }

        if (st.lastOutcome == kLucasOutChainPass && st.totalComboHits > 0u)
        {
            const unsigned hits = st.totalComboHits > 99u ? 99u : static_cast<unsigned>(st.totalComboHits);
            snprintf(val1, sizeof(val1), "%u Hits", hits);
            g1 = kCharGradeEmerald;
        }
        else if (st.sawJc != 0u && st.lastJcFrames > 0u)
        {
            const unsigned jf = st.lastJcFrames > 99u ? 99u : static_cast<unsigned>(st.lastJcFrames);
            if (st.sawDjc != 0u)
            {
                snprintf(val1, sizeof(val1), "f%u (DJC)", jf);
            }
            else
            {
                snprintf(val1, sizeof(val1), "JC f%u", jf);
            }
            g1 = (jf <= static_cast<unsigned>(kLucasJcFastMax))
                     ? static_cast<u8>(kCharGradeEmerald)
                     : ((jf <= static_cast<unsigned>(kLucasJcOkayMax))
                            ? static_cast<u8>(kCharGradeGold)
                            : static_cast<u8>(kCharGradeRed));
        }
        else if (st.sawMagHit != 0u)
        {
            snprintf(val1, sizeof(val1), "No JC");
            g1 = kCharGradeRed;
        }
        else
        {
            snprintf(val1, sizeof(val1), "--");
            g1 = kCharGradeNeutral;
        }

        val0[sizeof(val0) - 1] = '\0';
        val1[sizeof(val1) - 1] = '\0';
        charDrillFormatStreak(st.streak, st.bestStreak, val2, static_cast<int>(sizeof(val2)));

        charDrillPanelSetRow(st.panelB, 0, "Magnet", val0, g0);
        charDrillPanelSetRow(st.panelB, 1, "Timing", val1, g1);
        charDrillPanelSetRow(st.panelB, 2, "Streak", val2, g2);
        charDrillPanelCommit(st.panelB);
    }

    static inline void lucasMagnetPrepareSetup(LucasMagnetState& st, const LucasMagnetConfig& cfg,
                                               const StageGeometry& geom, LucasMagnetAction& act)
    {
        CharDrillStageBounds b;
        charDrillStageBounds(geom, b);

        st.activeSide = charDrillResolveSide(cfg.side, st.rng);
        lucasMagnetClearRepTransient(st);
        const float pct = lucasRollStartPct(cfg.cpuPct, st.rng);
        st.prevCpuDamage = pct;
        st.hasPrevDamage = 1u;

        const float midX = 0.5f * (b.leftX + b.rightX);
        const float dir = (st.activeSide == kCharSideRight) ? 1.0f : -1.0f;
        const float halfSpan = math::minf(14.0f, (b.rightX - b.leftX) * 0.18f);
        const float anchor = midX + charDrillRandRange(st.rng, -halfSpan, halfSpan);

        act.hmnWarpX = math::clampf(anchor - dir * 7.5f, b.leftX + 14.0f, b.rightX - 14.0f);
        act.cpuWarpX = math::clampf(act.hmnWarpX + dir * 15.0f, b.leftX + 12.0f, b.rightX - 12.0f);
        act.hmnWarpY = b.floorY;
        act.cpuWarpY = b.floorY;
        act.hmnWarpLr = dir;
        act.cpuWarpLr = -dir;
        act.requestWarp = 1u;
        act.applyCpuPercent = 1u;
        act.cpuTargetPct = pct;
        act.requestSuppressMask = kCdBtnAllAction;

        st.phase = kRepSetup;
        st.phaseTimer = static_cast<u8>(kCharSetupSettleFrames);
    }

    static inline void lucasMagnetCommitOutcome(LucasMagnetState& st, u8 outcome, LucasMagnetAction& act)
    {
        const bool pass = (outcome == kLucasOutChainPass
                           || outcome == kLucasOutDjcAerial
                           || outcome == kLucasOutAerialConfirm
                           || outcome == kLucasOutCleanJc);
        st.lastOutcome = outcome;
        st.attempts++;
        if (st.magnetHits > st.bestChain)
        {
            st.bestChain = st.magnetHits;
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
        lucasMagnetFormatPanelB(st);
        st.phase = kRepResult;
        st.phaseTimer = static_cast<u8>(kCharResultBeatFrames);
    }

    // Steps one live gameplay frame of Lucas's PSI Magnet Juggling FSM.
    // Returns true on the exact frame a rep outcome commits.
    static inline bool lucasMagnetStep(LucasMagnetState& st, const LucasMagnetConfig& rawCfg,
                                       const StageGeometry& geom, const LucasMagnetInput& in,
                                       LucasMagnetAction& act)
    {
        memset(&act, 0, sizeof(act));
        LucasMagnetConfig cfg;
        lucasMagnetSanitize(rawCfg, cfg);

        charDrillPanelTick(st.panelB);

        if (in.ftKind != kLucasFtKind)
        {
            return false;
        }

        if (in.manualReset != 0u)
        {
            lucasMagnetPrepareSetup(st, cfg, geom, act);
            return false;
        }

        if (st.phase == kRepIdle)
        {
            lucasMagnetPrepareSetup(st, cfg, geom, act);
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
                st.prevCpuDamage = charDrillSanitize(in.cpuDamage, st.prevCpuDamage);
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
                    lucasMagnetClearRepTransient(st);
                    st.prevCpuDamage = charDrillSanitize(in.cpuDamage, st.prevCpuDamage);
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
                lucasMagnetPrepareSetup(st, cfg, geom, act);
            }
            return false;
        }

        // kRepActive
        if (charDrillIsDeadOrOut(in.hmnStatus, in.hmnOutOfPlay))
        {
            lucasMagnetCommitOutcome(st, kLucasOutKo, act);
            return true;
        }
        if (st.sawMagHit == 0u && charDrillIsDeadOrOut(in.cpuStatus, in.cpuOutOfPlay))
        {
            if (cfg.autoReset != 0u)
            {
                st.phase = kRepReset;
                st.phaseTimer = static_cast<u8>(kCharResetBeatFrames);
            }
            return false;
        }

        const float curCpuDmg = charDrillSanitize(in.cpuDamage, st.prevCpuDamage);
        const bool cpuDmgHit = (st.hasPrevDamage != 0u && curCpuDmg > st.prevCpuDamage + 0.1f);
        const bool hitNow = (in.hmnHitDealt != 0u) || cpuDmgHit;
        st.prevCpuDamage = curCpuDmg;
        st.hasPrevDamage = 1u;

        const bool inMagNow = lucasIsMagnetStatus(in.hmnStatus)
                              || charDrillHasEvent(in.hmnEvents, in.hmnEventCount, kLucasStMagHold)
                              || charDrillHasEvent(in.hmnEvents, in.hmnEventCount, kLucasStMagRelease);
        const bool inMagRelease = (in.hmnStatus == kLucasStMagRelease)
                                  || charDrillHasEvent(in.hmnEvents, in.hmnEventCount, kLucasStMagRelease);
        const bool inMagHold = (in.hmnStatus == kLucasStMagHold)
                               || charDrillHasEvent(in.hmnEvents, in.hmnEventCount, kLucasStMagHold);
        const bool inJumpNow = lucasIsJumpStatus(in.hmnStatus)
                               || charDrillHasEvent(in.hmnEvents, in.hmnEventCount, game::kStatusJumpSquat)
                               || charDrillHasEvent(in.hmnEvents, in.hmnEventCount, game::kStatusJump)
                               || charDrillHasEvent(in.hmnEvents, in.hmnEventCount, game::kStatusJumpAerial);
        const bool inAerialNow = (in.hmnStatus == game::kStatusAttackAir)
                                 || charDrillHasEvent(in.hmnEvents, in.hmnEventCount, game::kStatusAttackAir);

        if (inMagNow)
        {
            if (st.inMagnet == 0u)
            {
                st.inMagnet = 1u;
                st.countedReleaseThisCast = 0u;
                st.postMagNonLagFrames = 0u;
                st.magOpenFrame = kCharNoFrame;
            }
            // P+ 3.2.1b FitLucas.pac: AllowSpecificInterrupt(Jump/AirJump) ONLY opens in 0x121 Release f2.
            if (inMagRelease && st.magOpenFrame == kCharNoFrame)
            {
                st.magOpenFrame = in.frame;
            }
            if (st.countedReleaseThisCast != 0u && in.hmnHitlag <= 0 && st.postMagNonLagFrames < 99u)
            {
                st.postMagNonLagFrames++;
            }
        }
        else
        {
            st.countedReleaseThisCast = 0u;
        }

        if (hitNow)
        {
            st.cpuFreeFrames = 0u;
            if (st.totalComboHits < 99u)
            {
                st.totalComboHits++;
            }
            // Count ONLY 0x121 Release hits (once per cast) so 0x11F pull + 0x121 release
            // from one Magnet never double-counts as Chain x2!.
            if (inMagRelease)
            {
                st.sawMagHit = 1u;
                if (st.countedReleaseThisCast == 0u)
                {
                    st.countedReleaseThisCast = 1u;
                    st.postMagNonLagFrames = 0u;
                    st.magHitFrame = in.frame;
                    if (st.magOpenFrame == kCharNoFrame)
                    {
                        st.magOpenFrame = in.frame;
                    }
                    if (st.magnetHits < 99u)
                    {
                        st.magnetHits++;
                    }
                    st.totalMagnets++;
                }
            }
            else if (st.sawMagHit != 0u && st.sawJc != 0u && inAerialNow)
            {
                st.sawAerialHit = 1u;
                if (in.raBit33 != 0u)
                {
                    st.sawDjc = 1u;
                }
            }
        }

        // Jump-Cancel out of PSI Magnet (0x121 Release -> Jump).
        if (st.inMagnet != 0u && !lucasIsMagnetStatus(in.hmnStatus))
        {
            st.inMagnet = 0u;
            if (inJumpNow && st.sawMagHit != 0u)
            {
                st.sawJc = 1u;
                st.jcFrame = in.frame;
                if (st.postMagNonLagFrames > 0u)
                {
                    st.lastJcFrames = st.postMagNonLagFrames;
                }
                else
                {
                    const s32 refF = st.magHitFrame != kCharNoFrame ? st.magHitFrame : st.magOpenFrame;
                    const s32 rawDelta = (refF != kCharNoFrame && in.frame >= refF) ? (in.frame - refF) : 1;
                    const s32 eff = rawDelta > 4 ? (rawDelta - 4) : rawDelta;
                    st.lastJcFrames = static_cast<u8>(math::clampi(eff, 1, 99));
                }
                if (in.raBit33 != 0u)
                {
                    st.sawDjc = 1u;
                }
                if (cfg.goal == kLucasGoalJcCancel)
                {
                    const u8 out = (st.lastJcFrames <= kLucasJcOkayMax)
                                       ? static_cast<u8>(kLucasOutCleanJc)
                                       : static_cast<u8>(kLucasOutLateJc);
                    lucasMagnetCommitOutcome(st, out, act);
                    return true;
                }
            }
        }

        if (in.raBit33 != 0u && (inJumpNow || inAerialNow) && st.sawJc != 0u)
        {
            st.sawDjc = 1u;
        }

        // Immediate pass on Magnet -> Aerial goal when aerial follow-up lands.
        if (cfg.goal == kLucasGoalMagAerial && st.sawAerialHit != 0u)
        {
            const u8 out = (st.sawDjc != 0u)
                               ? static_cast<u8>(kLucasOutDjcAerial)
                               : static_cast<u8>(kLucasOutAerialConfirm);
            lucasMagnetCommitOutcome(st, out, act);
            return true;
        }

        // CPU KO during an active Magnet sequence: grade honestly against the active goal.
        if (st.sawMagHit != 0u && charDrillIsDeadOrOut(in.cpuStatus, in.cpuOutOfPlay))
        {
            u8 out = kLucasOutDropped;
            if (cfg.goal == kLucasGoalMagChain)
            {
                if (st.magnetHits >= 2u) out = kLucasOutChainPass;
                else if (st.sawJc != 0u || st.sawAerialHit != 0u) out = kLucasOutLateJc;
            }
            else if (cfg.goal == kLucasGoalMagAerial)
            {
                if (st.sawJc != 0u && st.sawAerialHit != 0u)
                {
                    out = (st.sawDjc != 0u) ? static_cast<u8>(kLucasOutDjcAerial)
                                            : static_cast<u8>(kLucasOutAerialConfirm);
                }
                else if (st.sawJc != 0u)
                {
                    out = kLucasOutLateJc;
                }
            }
            else if (st.sawJc != 0u)
            {
                out = (st.lastJcFrames <= kLucasJcOkayMax) ? static_cast<u8>(kLucasOutCleanJc)
                                                           : static_cast<u8>(kLucasOutLateJc);
            }
            lucasMagnetCommitOutcome(st, out, act);
            return true;
        }

        // Resolve rep once CPU exits hitstun and remains free for kLucasIdleEndFrames,
        // or if JC Cancel goal timed out without Jump-Cancelling.
        if (st.sawMagHit != 0u)
        {
            if (cfg.goal == kLucasGoalJcCancel && st.sawJc == 0u && !inMagNow
                && st.magHitFrame != kCharNoFrame && (in.frame - st.magHitFrame) >= kLucasJcTimeoutFrames)
            {
                lucasMagnetCommitOutcome(st, kLucasOutDropped, act);
                return true;
            }
            const bool cpuFree = (in.cpuHitstun <= 0 && !charDrillIsDamageStatus(in.cpuStatus));
            if (cpuFree)
            {
                if (st.cpuFreeFrames < 255u)
                {
                    st.cpuFreeFrames++;
                }
                if (st.cpuFreeFrames >= kLucasIdleEndFrames)
                {
                    u8 out = kLucasOutDropped;
                    if (cfg.goal == kLucasGoalMagChain)
                    {
                        if (st.magnetHits >= 2u)
                        {
                            out = kLucasOutChainPass;
                        }
                        else if (st.sawAerialHit != 0u || st.sawJc != 0u)
                        {
                            out = kLucasOutLateJc;
                        }
                    }
                    else if (st.sawAerialHit != 0u)
                    {
                        out = st.sawDjc != 0u ? static_cast<u8>(kLucasOutDjcAerial)
                                              : static_cast<u8>(kLucasOutAerialConfirm);
                    }
                    else if (st.sawJc != 0u)
                    {
                        out = kLucasOutLateJc;
                    }
                    lucasMagnetCommitOutcome(st, out, act);
                    return true;
                }
            }
            else
            {
                st.cpuFreeFrames = 0u;
            }
        }

        return false;
    }
}
}
