#pragma once

#include <cstdio>
#include <string.h>
#include <types.h>

#include "extra/char_drill_common_core.h"

// Pure C++03 core engine for Ness & Lucas PKT2 Recovery drill (Engine E1).
// Verified Project+ 3.2.1b FitNess.pac, FitLucas.pac, ft_ness.rel & ft_lucas.rel facts:
//  - ftKind = 0x0A (Ness: v0=4.10, decel=0.072, 42f, grav=0.090 from f7, maxFall=1.83)
//  - ftKind = 0x1A (Lucas: v0=3.70, decel=0.080, 39f, grav=0.125 from f12, maxFall=2.30)
//    (Lucas PKT2 is shorter than Ness PKT2 in P+ 3.2.1b.)
//  - PK Thunder action progression:
//      0x114 SpecialHiStart / SpecialAirHiStart (PKT1 startup; Ness 20f, Lucas 10f)
//      0x11A SpecialHiHold  / SpecialAirHiHold  (PKT1 steering loop)
//      0x11B SpecialHiEnd   / SpecialAirHiEnd   (subaction 0x1DA/0x1DD end/fizzle)
//      0x11C SpecialAirHi   (subaction 0x1DE: actual PKT2 rocket launch)
//      0x11E SpecialAirHiBlend (Lucas ONLY; 0x11E is Ness PSI Magnet Hold!)
//  - Both ft_ness.rel (sec1+0x12628) and ft_lucas.rel (sec1+0x11B54) bypass 0x11D wall-bonk.
namespace tm {
namespace extra {
    enum Pkt2Const {
        kPktFtNess = kCdFtNess,
        kPktFtLucas = kCdFtLucas,

        kPktStStart = 0x114,
        kPktStHold = 0x11A,
        kPktStEnd = 0x11B,
        kPktStRocket = 0x11C,
        kPktStLucasBlend = 0x11E,

        kPktSubRocket = 0x1DE,

        kPktReachNessU = 92,
        kPktReachLucasU = 72,
        kPktCleanAimDeg = 14
    };

    enum Pkt2SpawnZone {
        kPktZoneHigh = 0,
        kPktZoneMid = 1,
        kPktZoneLowCorner = 2,
        kPktZoneDeepLow = 3,
        kPktZoneRandom = 4,
        kPktZoneCount = 5
    };

    enum Pkt2StartPctMode {
        kPktPct0 = 0,
        kPktPct60 = 1,
        kPktPct100 = 2,
        kPktPctCount = 3
    };

    enum Pkt2Outcome {
        kPktOutNone = 0,
        kPktOutLedgeSweetspot = 2,// PKT2 direct ledge grab (PASS)
        kPktOutStageRecover = 3,  // Recovered onto stage surface or non-PKT2 ledge (PASS)
        kPktOutSd = 4             // Blast-zone KO / SD (FAIL)
    };

    struct Pkt2Config {
        u8 spawnZone;  // Pkt2SpawnZone
        u8 doubleJump; // CharDrillDjChoice
        u8 side;       // CharDrillSideChoice
        u8 startPct;   // Pkt2StartPctMode
        u8 autoReset;  // 0 = Manual, 1 = Auto
        u8 pad;
    };

    struct Pkt2Input {
        s32 frame;
        int ftKind;
        s16 status;
        s16 motionKind;
        s16 hitstun;
        u8 airborne;
        u8 outOfPlay;
        u8 hasPkt;
        u8 manualReset;
        u8 eventCount;
        u8 pad;
        float x;
        float y;
        float vx;
        float vy;
        float pktX;
        float pktY;
        CharDrillStatusEvent events[kCharMaxEvents];
    };

    struct Pkt2Action {
        u8 requestWarp;
        u8 spendDoubleJump;
        u8 applyPercent;
        u8 sfxCue; // CharDrillSfxCue
        u32 requestSuppressMask;
        float warpX;
        float warpY;
        float warpLr;
        float targetPct;
    };

    struct Pkt2State {
        u8 phase;                // CharDrillRepPhase
        u8 phaseTimer;
        u8 activeSide;
        u8 resolvedZone;
        u8 sawOffstage;
        u8 sawPkt1;
        u8 inRocket;
        u8 launchVecCaptured;
        u8 pkt1Fizzled;
        u8 launchCount;
        u8 lastInReach;
        u8 lastAligned;
        u8 lastOutcome;          // Pkt2Outcome
        u16 streak;
        u16 bestStreak;
        u32 attempts;
        u32 hits;
        u32 totalLaunches;
        float lastAimDeltaDeg;
        float lastLaunchDist;
        u32 rng;
        CharDrillPanelB panelB;
    };

    static inline bool pkt2IsEligibleFt(int ftKind)
    {
        return ftKind == kPktFtNess || ftKind == kPktFtLucas;
    }

    static inline float pkt2ReachForFighter(int ftKind)
    {
        return ftKind == kPktFtLucas ? static_cast<float>(kPktReachLucasU)
                                     : static_cast<float>(kPktReachNessU);
    }

    static inline bool pkt2HasMotionEvent(const CharDrillStatusEvent* evs, u8 count, s16 targetMotion)
    {
        if (evs == NULL)
        {
            return false;
        }
        const u8 n = count > kCharMaxEvents ? static_cast<u8>(kCharMaxEvents) : count;
        for (u8 i = 0; i < n; i++)
        {
            if (evs[i].motionKind == targetMotion)
            {
                return true;
            }
        }
        return false;
    }

    static inline void pkt2Defaults(Pkt2Config& cfg)
    {
        cfg.spawnZone = kPktZoneMid;
        cfg.doubleJump = kCharDjNo;
        cfg.side = kCharSideRandom;
        cfg.startPct = kPktPct0;
        cfg.autoReset = 1u;
        cfg.pad = 0u;
    }

    static inline void pkt2Sanitize(const Pkt2Config& raw, Pkt2Config& out)
    {
        out.spawnZone = raw.spawnZone < kPktZoneCount ? raw.spawnZone : static_cast<u8>(kPktZoneMid);
        out.doubleJump = raw.doubleJump < kCharDjCount ? raw.doubleJump : static_cast<u8>(kCharDjNo);
        out.side = raw.side < kCharSideCount ? raw.side : static_cast<u8>(kCharSideRandom);
        out.startPct = raw.startPct < kPktPctCount ? raw.startPct : static_cast<u8>(kPktPct0);
        out.autoReset = raw.autoReset != 0u ? 1u : 0u;
        out.pad = 0u;
    }

    static inline void pkt2Reset(Pkt2State& st, u32 seed = 0x504B5432u)
    {
        memset(&st, 0, sizeof(st));
        st.phase = kRepIdle;
        st.rng = seed != 0u ? seed : 0x504B5432u;
    }

    // Solves the exact gravity-compensated PKT2 launch angle (in the stage-inward
    // frame: +X toward ledge, +Y upward) and true reachability from real P+ 3.2.1b
    // FitNess.pac / FitLucas.pac 0x11C thrust, decel, and gravity parameters.
    static inline void pkt2SolveGravityAim(int ftKind, float toInwardX, float toY,
                                           float& outTargetDeg, u8& outInReach)
    {
        const bool isLucas = (ftKind == kPktFtLucas);
        const float v0 = isLucas ? 3.70f : 4.10f;
        const float decel = isLucas ? 0.080f : 0.072f;
        const float grav = isLucas ? 0.125f : 0.090f;
        const float maxFall = isLucas ? 2.30f : 1.83f;
        const int gravStartF = isLucas ? 12 : 7;
        const int maxF = isLucas ? 39 : 42;

        float thrustS = 0.0f;
        float gVy = 0.0f;
        float gDrop = 0.0f;
        float bestShortfall = 1e9f;
        float bestDeg = charDrillAtan2Deg(toY, toInwardX);
        u8 reachable = 0u;

        for (int f = 0; f < maxF; f++)
        {
            float spd = v0 - decel * static_cast<float>(f);
            if (spd > 0.0f)
            {
                thrustS += spd;
            }
            if (f >= gravStartF)
            {
                gVy += grav;
                if (gVy > maxFall) gVy = maxFall;
                gDrop += gVy;
            }
            const float reqY = toY + gDrop;
            const float reqDist = charDrillSqrtf(toInwardX * toInwardX + reqY * reqY);
            if (thrustS >= reqDist)
            {
                outTargetDeg = charDrillAtan2Deg(reqY, toInwardX);
                outInReach = 1u;
                return;
            }
            const float sf = reqDist - thrustS;
            if (sf < bestShortfall)
            {
                bestShortfall = sf;
                bestDeg = charDrillAtan2Deg(reqY, toInwardX);
            }
        }
        outTargetDeg = bestDeg;
        outInReach = reachable;
    }

    // Computes signed gravity-compensated aim delta (degrees) and ledge distance
    // for a PKT2 launch. Positive aimDeltaDeg = aimed higher than the true
    // gravity-compensated ledge sweetspot arc on both left and right sides.
    static inline bool pkt2EvalLaunchVector(const StageGeometry& geom, int ftKind,
                                            float fx, float fy, float vx, float vy,
                                            u8 hasPkt, float pktX, float pktY,
                                            float& outAimDeltaDeg, float& outDist,
                                            u8& outInReach, u8& outAligned)
    {
        CharDrillStageBounds b;
        charDrillStageBounds(geom, b);

        const float sx = charDrillSanitize(fx, 0.0f);
        const float sy = charDrillSanitize(fy, 0.0f);

        // Pick nearest ledge pocket.
        const float dlx = b.leftX - sx;
        const float dly = b.leftY - sy;
        const float drx = b.rightX - sx;
        const float dry = b.rightY - sy;
        const bool useLeft = (dlx * dlx + dly * dly) <= (drx * drx + dry * dry);
        const float toX = useLeft ? dlx : drx;
        const float toY = useLeft ? dly : dry;
        const float dist = charDrillSqrtf(toX * toX + toY * toY);

        outDist = dist;

        // Solve exact gravity-compensated sweetspot angle and true reachability.
        const float inwardX = (toX >= 0.0f) ? 1.0f : -1.0f;
        float tgtDeg = 0.0f;
        pkt2SolveGravityAim(ftKind, toX * inwardX, toY, tgtDeg, outInReach);

        // Determine launch velocity vector (prefer live energy[3]/sum velocity;
        // fallback to verified pos.y + 5.0f minus PKT1 position).
        float lvx = charDrillSanitize(vx, 0.0f);
        float lvy = charDrillSanitize(vy, 0.0f);
        if ((lvx * lvx + lvy * lvy) <= 0.04f)
        {
            if (hasPkt != 0u)
            {
                const float px = charDrillSanitize(pktX, sx);
                const float py = charDrillSanitize(pktY, sy);
                lvx = sx - px;
                lvy = (sy + 5.0f) - py;
            }
            if ((lvx * lvx + lvy * lvy) <= 0.04f)
            {
                outAimDeltaDeg = 0.0f;
                outAligned = 0u;
                return false;
            }
        }

        const float lchDeg = charDrillAtan2Deg(lvy, lvx * inwardX);
        const float delta = charDrillWrapSigned180(lchDeg - tgtDeg);

        outAimDeltaDeg = delta;
        outAligned = (math::absf(delta) <= static_cast<float>(kPktCleanAimDeg)) ? 1u : 0u;
        return true;
    }

    static inline void pkt2FormatPanelB(Pkt2State& st)
    {
        char val0[kCharPanelValueBuf];
        char val1[kCharPanelValueBuf];
        char val2[kCharPanelValueBuf];
        u8 g0 = kCharGradeNeutral;
        u8 g1 = kCharGradeNeutral;
        u8 g2 = st.streak > 0u ? static_cast<u8>(kCharGradeEmerald) : static_cast<u8>(kCharGradeNeutral);

        switch (st.lastOutcome)
        {
        case kPktOutLedgeSweetspot:
            snprintf(val0, sizeof(val0), "Sweetspot!");
            g0 = kCharGradeEmerald;
            break;
        case kPktOutStageRecover:
            snprintf(val0, sizeof(val0), st.launchCount > 0u ? "High Stage" : "Recovered");
            g0 = kCharGradeGold;
            break;
        case kPktOutSd:
            snprintf(val0, sizeof(val0), "SD");
            g0 = kCharGradeRed;
            break;
        default:
            snprintf(val0, sizeof(val0), "Ready");
            break;
        }

        if (st.launchCount > 0u && st.launchVecCaptured != 0u)
        {
            const float rounded = st.lastAimDeltaDeg >= 0.0f ? (st.lastAimDeltaDeg + 0.5f)
                                                             : (st.lastAimDeltaDeg - 0.5f);
            const int degI = math::clampFloatToS32(rounded, -180, 180);
            if (st.lastInReach == 0u)
            {
                snprintf(val1, sizeof(val1), "%+d Short", degI);
                g1 = (st.lastOutcome == kPktOutSd) ? static_cast<u8>(kCharGradeRed)
                                                   : static_cast<u8>(kCharGradeGold);
            }
            else if (st.lastAligned != 0u)
            {
                snprintf(val1, sizeof(val1), "%+d Clean", degI);
                g1 = kCharGradeEmerald;
            }
            else if (degI > 0)
            {
                snprintf(val1, sizeof(val1), "%+d High", degI);
                g1 = kCharGradeGold;
            }
            else
            {
                snprintf(val1, sizeof(val1), "%+d Low", degI);
                g1 = kCharGradeGold;
            }
        }
        else if (st.pkt1Fizzled != 0u)
        {
            snprintf(val1, sizeof(val1), "PKT1 Whiff");
            g1 = kCharGradeRed;
        }
        else
        {
            snprintf(val1, sizeof(val1), "No Launch");
            g1 = kCharGradeNeutral;
        }

        val0[sizeof(val0) - 1] = '\0';
        val1[sizeof(val1) - 1] = '\0';
        charDrillFormatStreak(st.streak, st.bestStreak, val2, static_cast<int>(sizeof(val2)));

        charDrillPanelSetRow(st.panelB, 0, "PKT2", val0, g0);
        charDrillPanelSetRow(st.panelB, 1, "Aim", val1, g1);
        charDrillPanelSetRow(st.panelB, 2, "Streak", val2, g2);
        charDrillPanelCommit(st.panelB);
    }

    static inline float pkt2RollStartPct(u8 pctMode)
    {
        if (pctMode == kPktPct60) return 60.0f;
        if (pctMode == kPktPct100) return 100.0f;
        return 0.0f;
    }

    static inline float pkt2InterpWallX(const CharDrillStageBounds& b, int side, float y)
    {
        const int s = (side == 0) ? 0 : 1;
        const float lx = (s == 0) ? b.leftX : b.rightX;
        const float ly = (s == 0) ? b.leftY : b.rightY;
        if (b.hasWall[s] == 0u)
        {
            return lx;
        }
        const float dy = ly - y;
        if (dy <= 0.0f)
        {
            return lx;
        }
        float t = dy * (1.0f / 16.0f);
        if (t > 1.75f)
        {
            t = 1.75f;
        }
        return lx + (b.wallXAtMid[s] - lx) * t;
    }

    static inline void pkt2PrepareSetup(Pkt2State& st, const Pkt2Config& cfg,
                                        const StageGeometry& geom, int ftKind, Pkt2Action& act)
    {
        CharDrillStageBounds b;
        charDrillStageBounds(geom, b);

        st.activeSide = charDrillResolveSide(cfg.side, st.rng);
        st.resolvedZone = (cfg.spawnZone == kPktZoneRandom)
                              ? static_cast<u8>(charDrillRandU32(st.rng, 4u))
                              : cfg.spawnZone;
        st.sawOffstage = 0u;
        st.sawPkt1 = 0u;
        st.inRocket = 0u;
        st.launchVecCaptured = 0u;
        st.pkt1Fizzled = 0u;
        st.launchCount = 0u;
        st.lastInReach = 0u;
        st.lastAligned = 0u;
        st.lastAimDeltaDeg = 0.0f;
        st.lastLaunchDist = 0.0f;

        const bool rightSide = (st.activeSide == kCharSideRight);
        const bool isLucas = (ftKind == kPktFtLucas);
        const bool spendDj = !charDrillResolveDj(cfg.doubleJump, st.rng);
        const float ledgeX = rightSide ? b.rightX : b.leftX;
        const float ledgeY = rightSide ? b.rightY : b.leftY;
        const float outward = rightSide ? 1.0f : -1.0f;
        // Lucas PKT2 is shorter than Ness (v0 3.70 vs 4.10, decel 0.080 vs 0.072);
        // Ness falls further during PKT1 (RA-Basic[2] = 30f -> 20f startup + 10f grav-off).
        const float reachScale = isLucas ? 0.78f : 1.0f;
        const float padX = 22.0f;
        const float padB = (!isLucas && spendDj) ? 62.0f : (spendDj ? 44.0f : 34.0f);
        const float padT = 28.0f;

        // Offstage boxes relative to ledge (dxMin, dxMax, dyMin, dyMax):
        // High, Mid, Low Corner, Steep Low (below-ledge steep upward recovery).
        static const float kBoxes[4][4] = {
            {34.0f, 52.0f,  -4.0f,  18.0f}, // High
            {40.0f, 60.0f, -22.0f,  -4.0f}, // Mid
            {42.0f, 60.0f, -34.0f, -16.0f}, // Low Corner
            {18.0f, 36.0f, -38.0f, -20.0f}  // Steep Low
        };
        const u8 zIdx = st.resolvedZone < 4u ? st.resolvedZone : 1u;
        float spawnX = ledgeX + outward * (44.0f * reachScale);
        const float avail = rightSide ? (b.blastR - ledgeX - padX) : (ledgeX - b.blastL - padX);
        if (avail >= 12.0f)
        {
            const float hiD = math::minf(kBoxes[zIdx][1] * reachScale, avail);
            const float loD = math::minf(kBoxes[zIdx][0] * reachScale, hiD * 0.74f);
            spawnX = ledgeX + outward * charDrillRandRange(st.rng, loD, hiD);
        }
        spawnX = math::clampf(spawnX, b.blastL + padX, b.blastR - padX);

        float dyLo = kBoxes[zIdx][2];
        float dyHi = kBoxes[zIdx][3];
        if (isLucas && zIdx == kPktZoneLowCorner)
        {
            dyLo -= 6.0f;
            dyHi -= 4.0f;
        }
        float minY = math::minf(b.blastT - padT - 4.0f, b.blastB + padB);
        float loY = math::maxf(minY, ledgeY + dyLo);
        float hiY = math::minf(b.blastT - padT, ledgeY + dyHi);
        if (hiY <= loY)
        {
            loY = minY;
            hiY = math::maxf(loY + 4.0f, ledgeY);
        }
        float spawnY = math::clampf(charDrillRandRange(st.rng, loY, hiY), minY, b.blastT - padT);

        act.requestWarp = 1u;
        act.spendDoubleJump = spendDj ? 1u : 0u;
        act.applyPercent = 1u;
        act.targetPct = pkt2RollStartPct(cfg.startPct);
        act.warpX = spawnX;
        act.warpY = spawnY;
        act.warpLr = -outward; // face toward stage
        act.requestSuppressMask = kCdBtnAllAction;

        st.phase = kRepSetup;
        st.phaseTimer = static_cast<u8>(kCharSetupSettleFrames);
    }

    static inline void pkt2CommitOutcome(Pkt2State& st, u8 outcome, Pkt2Action& act)
    {
        const bool pass = (outcome != kPktOutSd && outcome != kPktOutNone);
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
        pkt2FormatPanelB(st);
        st.phase = kRepResult;
        st.phaseTimer = static_cast<u8>(kCharResultBeatFrames);
    }

    // Steps one live gameplay frame of the PKT2 & Wall-Bonk Recovery FSM.
    // Returns true on the exact frame a rep outcome commits.
    static inline bool pkt2Step(Pkt2State& st, const Pkt2Config& rawCfg,
                                const StageGeometry& geom, const Pkt2Input& in,
                                Pkt2Action& act)
    {
        memset(&act, 0, sizeof(act));
        Pkt2Config cfg;
        pkt2Sanitize(rawCfg, cfg);

        charDrillPanelTick(st.panelB);

        if (!pkt2IsEligibleFt(in.ftKind))
        {
            return false;
        }

        if (in.manualReset != 0u)
        {
            pkt2PrepareSetup(st, cfg, geom, in.ftKind, act);
            return false;
        }

        if (st.phase == kRepIdle)
        {
            pkt2PrepareSetup(st, cfg, geom, in.ftKind, act);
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
                    st.sawPkt1 = 0u;
                    st.inRocket = 0u;
                    st.launchVecCaptured = 0u;
                    st.pkt1Fizzled = 0u;
                    st.launchCount = 0u;
                    st.lastInReach = 0u;
                    st.lastAligned = 0u;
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
                pkt2PrepareSetup(st, cfg, geom, in.ftKind, act);
            }
            return false;
        }

        // kRepActive
        const bool died = charDrillIsDeadOrOut(in.status, in.outOfPlay)
                          || charDrillHasEvent(in.events, in.eventCount, game::kStatusDead);
        if (died)
        {
            pkt2CommitOutcome(st, kPktOutSd, act);
            return true;
        }

        const bool grabbed = charDrillIsLedgeStatus(in.status)
                             || charDrillHasEvent(in.events, in.eventCount, game::kStatusCliffCatchMove)
                             || charDrillHasEvent(in.events, in.eventCount, game::kStatusCliffCatch)
                             || charDrillHasEvent(in.events, in.eventCount, game::kStatusCliffWait);
        if (in.airborne != 0u && !grabbed && !charDrillIsOnStageSafe(geom, in.x, in.y, 0u))
        {
            st.sawOffstage = 1u;
        }

        const bool inStart = (in.status == kPktStStart)
                             || charDrillHasEvent(in.events, in.eventCount, kPktStStart);
        const bool inHold = (in.status == kPktStHold)
                            || charDrillHasEvent(in.events, in.eventCount, kPktStHold);
        const bool inEnd = (in.status == kPktStEnd)
                           || charDrillHasEvent(in.events, in.eventCount, kPktStEnd);
        const bool inRocket = (in.status == kPktStRocket)
                              || (in.motionKind == kPktSubRocket)
                              || charDrillHasEvent(in.events, in.eventCount, kPktStRocket)
                              || pkt2HasMotionEvent(in.events, in.eventCount, kPktSubRocket);

        // 1. Track PKT1 startup / steering.
        if (inStart || inHold)
        {
            st.sawPkt1 = 1u;
        }

        // 2. Track real PKT2 rocket launch (0x11C / subaction 0x1DE).
        // Re-sample velocity until energy[3] / live speed settles so frame-1 0-speed
        // never latches a bogus +0 reading.
        if (inRocket)
        {
            if (st.inRocket == 0u)
            {
                st.inRocket = 1u;
                st.launchVecCaptured = 0u;
                if (st.launchCount < 255u)
                {
                    st.launchCount++;
                }
                st.totalLaunches++;
                st.pkt1Fizzled = 0u;
            }
            if (st.launchVecCaptured == 0u)
            {
                if (pkt2EvalLaunchVector(geom, in.ftKind, in.x, in.y, in.vx, in.vy,
                                         in.hasPkt, in.pktX, in.pktY,
                                         st.lastAimDeltaDeg, st.lastLaunchDist,
                                         st.lastInReach, st.lastAligned))
                {
                    st.launchVecCaptured = 1u;
                }
            }
        }
        else
        {
            st.inRocket = 0u;
            if (inEnd && st.sawPkt1 != 0u && st.launchCount == 0u)
            {
                st.pkt1Fizzled = 1u;
            }
        }

        // 3. Resolve recovery success on ledge grab or safe onstage landing.
        const bool landedSafe = (st.sawOffstage != 0u) && charDrillIsOnStageSafe(geom, in.x, in.y, in.airborne)
                                && in.hitstun <= 0 && !charDrillIsDamageStatus(in.status);
        if (grabbed || landedSafe)
        {
            u8 outcome = (grabbed && st.launchCount > 0u) ? static_cast<u8>(kPktOutLedgeSweetspot)
                                                          : static_cast<u8>(kPktOutStageRecover);
            pkt2CommitOutcome(st, outcome, act);
            return true;
        }

        return false;
    }
}
}
