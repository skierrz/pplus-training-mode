#pragma once

#include <cstdio>
#include <string.h>
#include <types.h>

#include "extra/char_drill_common_core.h"

// Pure C++03 core engine for Ness & Lucas PKT2 & Wall-Bonk Recovery drill
// (Engine E1).
// Verified Project+ 3.2.1b FitNess.pac & FitLucas.pac facts:
//  - ftKind = 0x0A (Ness, ~78u PKT2 launch reach) & 0x1A (Lucas, ~82u reach).
//  - PK Thunder action progression:
//      0x114 SpecialHiStart / SpecialAirHiStart (PKT1 startup)
//      0x11A SpecialHiHold  / SpecialAirHiHold  (PKT1 steering loop)
//      0x11B SpecialHiEnd   / SpecialAirHiEnd   (subaction 0x1DA/0x1DD end/fizzle)
//      0x11C SpecialAirHi   (subaction 0x1DE: actual PKT2 rocket launch)
//      0x11D DamageFall     (subaction 0x1DF: wall-bonk recoil -> 0x0E Fall refresh)
namespace tm {
namespace extra {
    enum Pkt2Const {
        kPktFtNess = kCdFtNess,
        kPktFtLucas = kCdFtLucas,

        kPktStStart = 0x114,
        kPktStHold = 0x11A,
        kPktStEnd = 0x11B,
        kPktStRocket = 0x11C,
        kPktStWallBonk = 0x11D,
        kPktStLucasBlend = 0x11E,

        kPktSubRocket = 0x1DE,
        kPktSubWallBonk = 0x1DF,

        kPktReachNessU = 78,
        kPktReachLucasU = 82,
        kPktCleanAimDeg = 14
    };

    enum Pkt2SpawnZone {
        kPktZoneHigh = 0,
        kPktZoneMid = 1,
        kPktZoneLowCorner = 2,
        kPktZoneWallBonk = 3,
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
        kPktOutWallBonk2nd = 1,   // Wall bonk -> 0x0E -> 2nd PKT2 recovery (PASS)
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
        u8 pkt1Fizzled;
        u8 sawWallBonk;
        u8 wallBonkFallReady;
        u8 wallBonkRetried;
        u8 wallBonkSecondLaunch;
        u8 launchCount;
        u8 lastInReach;
        u8 lastAligned;
        u8 lastOutcome;          // Pkt2Outcome
        u16 streak;
        u16 bestStreak;
        u32 attempts;
        u32 hits;
        u32 totalLaunches;
        u32 totalWallBonkRefreshes;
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

    // Computes signed aim delta (degrees) and ledge distance for a PKT2 launch.
    // Positive aimDeltaDeg = aimed higher than ledge pocket on both left and right sides.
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
        const float reach = pkt2ReachForFighter(ftKind);

        outDist = dist;
        outInReach = (dist <= reach) ? 1u : 0u;

        // Determine launch velocity vector (prefer live velocity; fallback to fighter-minus-PKT vector).
        float lvx = charDrillSanitize(vx, 0.0f);
        float lvy = charDrillSanitize(vy, 0.0f);
        if ((lvx * lvx + lvy * lvy) <= 0.04f)
        {
            if (hasPkt != 0u)
            {
                const float px = charDrillSanitize(pktX, sx);
                const float py = charDrillSanitize(pktY, sy);
                lvx = sx - px;
                lvy = (sy + 7.0f) - py;
            }
            if ((lvx * lvx + lvy * lvy) <= 0.04f)
            {
                outAimDeltaDeg = 0.0f;
                outAligned = 0u;
                return false;
            }
        }

        // Project into stage-inward frame (+X toward ledge, +Y upward) so +deg is always "higher".
        const float inwardX = (toX >= 0.0f) ? 1.0f : -1.0f;
        const float tgtDeg = charDrillAtan2Deg(toY, toX * inwardX);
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
        case kPktOutWallBonk2nd:
            snprintf(val0, sizeof(val0), "Wall Bonk!");
            g0 = kCharGradeEmerald;
            break;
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

        if (st.launchCount > 0u)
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
        st.pkt1Fizzled = 0u;
        st.sawWallBonk = 0u;
        st.wallBonkFallReady = 0u;
        st.wallBonkRetried = 0u;
        st.wallBonkSecondLaunch = 0u;
        st.launchCount = 0u;
        st.lastInReach = 0u;
        st.lastAligned = 0u;
        st.lastAimDeltaDeg = 0.0f;
        st.lastLaunchDist = 0.0f;

        const bool rightSide = (st.activeSide == kCharSideRight);
        const int wallSide = rightSide ? 1 : 0;
        const float ledgeX = rightSide ? b.rightX : b.leftX;
        const float ledgeY = rightSide ? b.rightY : b.leftY;
        const float outward = rightSide ? 1.0f : -1.0f;
        const float reachScale = pkt2ReachForFighter(ftKind) * (1.0f / 78.0f);
        const float padX = 22.0f;
        const float padB = 26.0f;
        const float padT = 28.0f;

        float spawnX = ledgeX + outward * 48.0f;
        float spawnY = ledgeY - 24.0f;

        if (st.resolvedZone == kPktZoneWallBonk)
        {
            // Under-stage wall-bonk pocket: hug wall when present, else tight under-lip pocket.
            float wallLoY = b.hasWall[wallSide] != 0u
                                ? math::maxf(b.wallBottomY[wallSide] + 4.0f, ledgeY - 46.0f)
                                : (ledgeY - 44.0f);
            float loY = math::maxf(b.blastB + padB, wallLoY);
            float hiY = math::minf(b.blastT - padT, ledgeY - 22.0f);
            if (hiY <= loY)
            {
                loY = b.blastB + padB;
                hiY = math::maxf(loY + 4.0f, ledgeY - 12.0f);
            }
            spawnY = math::clampf(charDrillRandRange(st.rng, loY, hiY), b.blastB + padB, b.blastT - padT);

            const float baseX = b.hasWall[wallSide] != 0u ? pkt2InterpWallX(b, wallSide, spawnY) : ledgeX;
            const float avail = rightSide ? (b.blastR - baseX - padX) : (baseX - b.blastL - padX);
            const float hiD = math::minf(b.hasWall[wallSide] != 0u ? 26.0f : 34.0f, math::maxf(avail, 12.0f));
            const float loD = math::minf(b.hasWall[wallSide] != 0u ? 14.0f : 18.0f, hiD * 0.72f);
            spawnX = math::clampf(baseX + outward * charDrillRandRange(st.rng, loD, hiD),
                                  b.blastL + padX, b.blastR - padX);
        }
        else
        {
            // Offstage boxes relative to ledge (dxMin, dxMax, dyMin, dyMax).
            static const float kBoxes[3][4] = {
                {42.0f, 62.0f,  -8.0f,  20.0f}, // High
                {46.0f, 68.0f, -34.0f, -10.0f}, // Mid
                {50.0f, 70.0f, -54.0f, -30.0f}  // Low Corner
            };
            const u8 zIdx = st.resolvedZone < 3u ? st.resolvedZone : 1u;
            const float avail = rightSide ? (b.blastR - ledgeX - padX) : (ledgeX - b.blastL - padX);
            if (avail >= 12.0f)
            {
                const float hiD = math::minf(kBoxes[zIdx][1] * reachScale, avail);
                const float loD = math::minf(kBoxes[zIdx][0] * reachScale, hiD * 0.74f);
                spawnX = ledgeX + outward * charDrillRandRange(st.rng, loD, hiD);
            }
            spawnX = math::clampf(spawnX, b.blastL + padX, b.blastR - padX);

            float loY = math::maxf(b.blastB + padB, ledgeY + kBoxes[zIdx][2]);
            float hiY = math::minf(b.blastT - padT, ledgeY + kBoxes[zIdx][3]);
            if (hiY <= loY)
            {
                loY = b.blastB + padB;
                hiY = math::maxf(loY + 4.0f, ledgeY);
            }
            spawnY = math::clampf(charDrillRandRange(st.rng, loY, hiY), b.blastB + padB, b.blastT - padT);
        }

        act.requestWarp = 1u;
        act.spendDoubleJump = charDrillResolveDj(cfg.doubleJump, st.rng) ? 0u : 1u;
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
                    st.pkt1Fizzled = 0u;
                    st.sawWallBonk = 0u;
                    st.wallBonkFallReady = 0u;
                    st.wallBonkRetried = 0u;
                    st.wallBonkSecondLaunch = 0u;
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
        const bool inWallBonk = (in.status == kPktStWallBonk)
                                || (in.motionKind == kPktSubWallBonk)
                                || charDrillHasEvent(in.events, in.eventCount, kPktStWallBonk)
                                || pkt2HasMotionEvent(in.events, in.eventCount, kPktSubWallBonk);
        const bool inFallRefresh = (in.status == game::kStatusFall)
                                   || charDrillHasEvent(in.events, in.eventCount, game::kStatusFall);

        // 1. Track PKT1 startup / steering (and 2nd attempt after wall bonk -> 0x0E).
        if (inStart || inHold)
        {
            st.sawPkt1 = 1u;
            if (st.wallBonkFallReady != 0u)
            {
                st.wallBonkRetried = 1u;
            }
        }

        // 2. Track real PKT2 rocket launch (0x11C / subaction 0x1DE).
        if (inRocket)
        {
            if (st.inRocket == 0u)
            {
                st.inRocket = 1u;
                if (st.launchCount < 255u)
                {
                    st.launchCount++;
                }
                st.totalLaunches++;
                st.pkt1Fizzled = 0u;
                pkt2EvalLaunchVector(geom, in.ftKind, in.x, in.y, in.vx, in.vy,
                                     in.hasPkt, in.pktX, in.pktY,
                                     st.lastAimDeltaDeg, st.lastLaunchDist,
                                     st.lastInReach, st.lastAligned);
                if (st.wallBonkFallReady != 0u || st.wallBonkRetried != 0u)
                {
                    st.wallBonkSecondLaunch = 1u;
                    st.totalWallBonkRefreshes++;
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

        // 3. Track under-stage wall bonk (0x11D / 0x1DF) -> 0x0E Fall refresh.
        if (inWallBonk)
        {
            st.sawWallBonk = 1u;
            st.inRocket = 0u;
        }
        if (st.sawWallBonk != 0u && inFallRefresh)
        {
            st.wallBonkFallReady = 1u;
        }

        // 4. Resolve recovery success on ledge grab or safe onstage landing.
        const bool landedSafe = (st.sawOffstage != 0u) && charDrillIsOnStageSafe(geom, in.x, in.y, in.airborne)
                                && in.hitstun <= 0 && !charDrillIsDamageStatus(in.status);
        if (grabbed || landedSafe)
        {
            u8 outcome = kPktOutStageRecover;
            if (st.wallBonkSecondLaunch != 0u)
            {
                outcome = kPktOutWallBonk2nd;
            }
            else if (grabbed && st.launchCount > 0u)
            {
                outcome = kPktOutLedgeSweetspot;
            }
            pkt2CommitOutcome(st, outcome, act);
            return true;
        }

        return false;
    }
}
}
