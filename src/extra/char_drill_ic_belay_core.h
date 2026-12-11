#pragma once

#include <cstdio>
#include <string.h>
#include <types.h>

#include "extra/char_drill_common_core.h"

// Pure C++03 core engine for Ice Climbers' Split-Nana Belay Recovery drill
// (Engine E1).
// Verified Project+ 3.2.1b FitPopo.pac & ft_iceclimber.rel (sec[1]+0x14080,
// FitPopo.pac @0x34644) facts:
//  - ftKind = 0x0F (Popo) & 0x10 (Nana).
//  - Belay Up-B 0x114 (CHR0 = 17f):
//      Frame 4 checks canBelay(nana) && 2D Euclidean dist(popo, nana) < 70.0u
//      (getParamFloat(4027, 0) = 70.0f, NOT 36.0f).
//      When linked at f4: sets RA-Bit[16] (0x22000010, NOT LA-Bit[113] ground
//      sync proximity) and transitions Nana to 0x11A.
//      Frame 17 branches to:
//        0x119 (Partnered) / 0x11C / 0x11F (Popo Pulled) vs 0x118 (Solo Fail).
//      Nana cliff-pull: Nana enters 0x11E -> pulls Popo via 0x11F.
namespace tm {
namespace extra {
    enum IcBelayConst {
        kBelayFtPopo = kCdFtPopo,                 // 0x0F
        kBelayFtNana = kCdFtNana,                 // 0x10

        kBelayStStart = game::kStatusSpecialHi,   // 0x114 (CHR0 = 17f)
        kBelayStSoloFail = 0x118,                 // Solo Belay fail branch
        kBelayStPartnered = 0x119,                // Partnered Belay launch
        kBelayStNanaLink = 0x11A,                 // Nana partner Belay link
        kBelayStPartnerRise = 0x11C,              // Partnered Belay secondary phase
        kBelayStNanaCliffPull = 0x11E,            // Nana cliff-pull
        kBelayStPopoPulled = 0x11F,               // Popo pulled by Nana

        kBelayVarLinkBit = 0x22000010,            // RA-Bit[16] set at f4 when dist < 70.0u

        kBelayLinkCheckFrame = 4,
        kBelayBranchFrame = 17,
        kBelayRadiusU = 70                        // getParamFloat(4027, 0) = 70.0f
    };

    enum IcBelaySplitMode {
        kBelaySplitNear = 0,   // ~45u (inside 70u link radius)
        kBelaySplitEdge = 1,   // ~65u (just inside 70u link boundary)
        kBelaySplitFar = 2,    // ~85u (outside 70u: must drift inside before f4!)
        kBelaySplitRandom = 3,
        kBelaySplitCount = 4
    };

    enum IcBelayOutcome {
        kBelayOutNone = 0,
        kBelayOutCliffPull = 1,       // Nana cliff-pull (0x11E -> 0x11F) + recovered (PASS)
        kBelayOutPartnered = 2,       // Partnered Belay (0x119/0x11C/0x11F) + recovered (PASS)
        kBelayOutSoloFailRecover = 3, // Hit 0x118 Solo Fail but still recovered (PASS)
        kBelayOutPlainRecover = 4,    // Recovered without Belay (PASS)
        kBelayOutSoloFailSd = 5,      // Missed <70u Belay link -> 0x118 Solo Fail -> SD (FAIL)
        kBelayOutNanaLost = 6,        // Nana KO'd / missing before link (FAIL + repair)
        kBelayOutSd = 7               // Popo KO / SD (FAIL)
    };

    struct IcBelayConfig {
        u8 splitMode;  // IcBelaySplitMode
        u8 doubleJump; // CharDrillDjChoice
        u8 side;       // CharDrillSideChoice
        u8 autoReset;  // 0 = Manual, 1 = Auto
    };

    struct IcBelayInput {
        s32 frame;
        int ftKind;
        s16 popoStatus;
        s16 nanaStatus;
        s16 popoHitstun;
        s16 nanaHitstun;
        u8 popoAirborne;
        u8 popoOutOfPlay;
        u8 nanaOutOfPlay;
        u8 hasPartner;
        u8 raBit16;     // live Popo RA-Bit[16] (0x22000010) Belay link bit
        u8 manualReset;
        u8 popoEventCount;
        u8 nanaEventCount;
        u8 partnerMissingForever; // 1 on Hold-L Sopo (no Nana instance exists)
        u8 padIn[3];
        float popoX;
        float popoY;
        float nanaX;
        float nanaY;
        CharDrillStatusEvent popoEvents[kCharMaxEvents];
        CharDrillStatusEvent nanaEvents[kCharMaxEvents];
    };

    struct IcBelayAction {
        u8 requestWarp;
        u8 requestNanaRepair;
        u8 spendDoubleJump;
        u8 sfxCue; // CharDrillSfxCue
        u32 requestSuppressMask;
        float popoWarpX;
        float popoWarpY;
        float popoWarpLr;
        float nanaWarpX;
        float nanaWarpY;
        float nanaWarpLr;
    };

    struct IcBelayState {
        u8 phase;             // CharDrillRepPhase
        u8 phaseTimer;
        u8 activeSide;
        u8 resolvedSplit;     // 0=Near, 1=Edge, 2=Far
        u8 sawOffstage;
        u8 inBelayStart;
        u8 sawUpBStart;
        u8 belayStartFrames;  // 1-indexed frames in 0x114
        u8 latchedLinkDist;
        u8 sawRaBit16;
        u8 sawNanaLink;       // Nana entered 0x11A
        u8 sawPartnered;      // Popo entered 0x119 / 0x11C / 0x11F
        u8 sawCliffPull;      // Nana 0x11E -> Popo 0x11F
        u8 sawSoloFail;       // Popo entered 0x118
        u8 lastOutcome;       // IcBelayOutcome
        u8 nanaWaitFrames;    // setup frames spent waiting for Nana KO -> Standby revival
        u16 streak;
        u16 bestStreak;
        u32 attempts;
        u32 hits;
        u32 totalPartnered;
        u32 totalSoloFails;
        u32 nanaRepairs;
        float initialSplitDist;
        float distAtLinkCheck;
        u32 rng;
        CharDrillPanelB panelB;
    };

    static inline bool icBelayIsEligibleFt(int ftKind)
    {
        return ftKind == kBelayFtPopo || ftKind == kBelayFtNana;
    }

    static inline float icBelayDist2D(float px, float py, float nx, float ny)
    {
        const float dx = charDrillSanitize(px, 0.0f) - charDrillSanitize(nx, 0.0f);
        const float dy = charDrillSanitize(py, 0.0f) - charDrillSanitize(ny, 0.0f);
        return charDrillSqrtf(dx * dx + dy * dy);
    }

    // Verified P+ 3.2.1b Belay link threshold: strictly < 70.0u (getParamFloat(4027, 0)).
    static inline bool icBelayInLinkRange(float dist2D)
    {
        return math::isFinitef(dist2D) && dist2D >= 0.0f && dist2D < static_cast<float>(kBelayRadiusU);
    }

    static inline bool icBelayIsPartneredStatus(s16 status)
    {
        return status == kBelayStPartnered
               || status == kBelayStPartnerRise
               || status == kBelayStPopoPulled;
    }

    static inline void icBelayDefaults(IcBelayConfig& cfg)
    {
        cfg.splitMode = kBelaySplitEdge;
        cfg.doubleJump = kCharDjNo;
        cfg.side = kCharSideRandom;
        cfg.autoReset = 1u;
    }

    static inline void icBelaySanitize(const IcBelayConfig& raw, IcBelayConfig& out)
    {
        out.splitMode = raw.splitMode < kBelaySplitCount
                            ? raw.splitMode
                            : static_cast<u8>(kBelaySplitEdge);
        out.doubleJump = raw.doubleJump < kCharDjCount ? raw.doubleJump : static_cast<u8>(kCharDjNo);
        out.side = raw.side < kCharSideCount ? raw.side : static_cast<u8>(kCharSideRandom);
        out.autoReset = raw.autoReset != 0u ? 1u : 0u;
    }

    static inline void icBelayReset(IcBelayState& st, u32 seed = 0x42454C41u)
    {
        memset(&st, 0, sizeof(st));
        st.phase = kRepIdle;
        st.rng = seed != 0u ? seed : 0x42454C41u;
    }

    static inline void icBelayFormatPanelB(IcBelayState& st)
    {
        char val0[kCharPanelValueBuf];
        char val1[kCharPanelValueBuf];
        char val2[kCharPanelValueBuf];
        u8 g0 = kCharGradeNeutral;
        u8 g1 = kCharGradeNeutral;
        u8 g2 = st.streak > 0u ? static_cast<u8>(kCharGradeEmerald) : static_cast<u8>(kCharGradeNeutral);

        switch (st.lastOutcome)
        {
        case kBelayOutCliffPull:
            snprintf(val0, sizeof(val0), "Cliff Pull!");
            g0 = kCharGradeEmerald;
            break;
        case kBelayOutPartnered:
            snprintf(val0, sizeof(val0), "Partnered!");
            g0 = kCharGradeEmerald;
            break;
        case kBelayOutSoloFailRecover:
            snprintf(val0, sizeof(val0), "Solo Saved");
            g0 = kCharGradeGold;
            break;
        case kBelayOutPlainRecover:
            snprintf(val0, sizeof(val0), "Recovered");
            g0 = kCharGradeGold;
            break;
        case kBelayOutSoloFailSd:
            snprintf(val0, sizeof(val0), "Solo Fail!");
            g0 = kCharGradeRed;
            break;
        case kBelayOutNanaLost:
            snprintf(val0, sizeof(val0), "Nana Lost");
            g0 = kCharGradeRed;
            break;
        case kBelayOutSd:
            snprintf(val0, sizeof(val0), "SD");
            g0 = kCharGradeRed;
            break;
        default:
            snprintf(val0, sizeof(val0), "Ready");
            break;
        }

        if (st.lastOutcome == kBelayOutNanaLost)
        {
            snprintf(val1, sizeof(val1), "--");
            g1 = kCharGradeNeutral;
        }
        else if (st.sawUpBStart != 0u)
        {
            const float d = charDrillSanitize(st.distAtLinkCheck, st.initialSplitDist);
            const int di = math::clampFloatToS32(d + 0.5f, 0, 999);
            const bool inRange = icBelayInLinkRange(d);
            snprintf(val1, sizeof(val1), "%du (%s)", di, inRange ? "In" : "Far");
            g1 = (inRange && st.sawSoloFail == 0u) ? static_cast<u8>(kCharGradeEmerald)
                                                   : static_cast<u8>(kCharGradeRed);
        }
        else
        {
            snprintf(val1, sizeof(val1), "--");
            g1 = kCharGradeNeutral;
        }

        val0[sizeof(val0) - 1] = '\0';
        val1[sizeof(val1) - 1] = '\0';
        charDrillFormatStreak(st.streak, st.bestStreak, val2, static_cast<int>(sizeof(val2)));

        charDrillPanelSetRow(st.panelB, 0, "Belay", val0, g0);
        charDrillPanelSetRow(st.panelB, 1, "Link", val1, g1);
        charDrillPanelSetRow(st.panelB, 2, "Streak", val2, g2);
        charDrillPanelCommit(st.panelB);
    }

    static inline void icBelayPrepareSetup(IcBelayState& st, const IcBelayConfig& cfg,
                                           const StageGeometry& geom, bool repairNana,
                                           IcBelayAction& act)
    {
        CharDrillStageBounds b;
        charDrillStageBounds(geom, b);

        st.activeSide = charDrillResolveSide(cfg.side, st.rng);
        st.resolvedSplit = (cfg.splitMode == kBelaySplitRandom)
                               ? static_cast<u8>(charDrillRandU32(st.rng, 3u))
                               : cfg.splitMode;
        st.sawOffstage = 0u;
        st.inBelayStart = 0u;
        st.sawUpBStart = 0u;
        st.belayStartFrames = 0u;
        st.latchedLinkDist = 0u;
        st.sawRaBit16 = 0u;
        st.sawNanaLink = 0u;
        st.sawPartnered = 0u;
        st.sawCliffPull = 0u;
        st.sawSoloFail = 0u;
        st.nanaWaitFrames = 0u;
        st.distAtLinkCheck = 0.0f;

        const bool rightSide = (st.activeSide == kCharSideRight);
        const float outward = rightSide ? 1.0f : -1.0f;
        const float ledgeX = rightSide ? b.rightX : b.leftX;
        const float ledgeY = rightSide ? b.rightY : b.leftY;
        const float padX = 22.0f;
        const float padB = 26.0f;
        const float padT = 28.0f;

        // Place Nana safely onstage near the ledge; Popo offstage at configured 2D split distance.
        float targetSplit = 65.0f;
        float nanaInset = 6.0f;
        if (st.resolvedSplit == kBelaySplitNear)
        {
            targetSplit = charDrillRandRange(st.rng, 42.0f, 48.0f);
            nanaInset = 6.0f;
        }
        else if (st.resolvedSplit == kBelaySplitEdge)
        {
            targetSplit = charDrillRandRange(st.rng, 62.0f, 67.5f);
            nanaInset = 6.0f;
        }
        else
        {
            targetSplit = charDrillRandRange(st.rng, 82.0f, 88.0f);
            nanaInset = 14.0f;
        }

        const float floorLo = b.leftX + 6.0f;
        const float floorHi = b.rightX - 6.0f;
        const float nanaX = math::clampf(ledgeX - outward * nanaInset, floorLo, floorHi);
        const float nanaY = b.floorY;

        // 3-4-5 diagonal offstage placement (dx = 0.8 * split, dy = -0.6 * split).
        float popoX = math::clampf(nanaX + outward * (targetSplit * 0.8f), b.blastL + padX, b.blastR - padX);
        float popoY = math::clampf(nanaY - (targetSplit * 0.6f), b.blastB + padB, b.blastT - padT);
        // Ensure Popo spawns strictly offstage outside the ledge lip.
        if (rightSide && popoX < ledgeX + 16.0f)
        {
            popoX = math::clampf(ledgeX + 16.0f, b.blastL + padX, b.blastR - padX);
        }
        else if (!rightSide && popoX > ledgeX - 16.0f)
        {
            popoX = math::clampf(ledgeX - 16.0f, b.blastL + padX, b.blastR - padX);
        }

        st.initialSplitDist = icBelayDist2D(popoX, popoY, nanaX, nanaY);

        act.requestWarp = 1u;
        act.requestNanaRepair = repairNana ? 1u : 0u;
        act.spendDoubleJump = charDrillResolveDj(cfg.doubleJump, st.rng) ? 0u : 1u;
        act.popoWarpX = popoX;
        act.popoWarpY = popoY;
        act.popoWarpLr = -outward; // face toward stage & Nana
        act.nanaWarpX = nanaX;
        act.nanaWarpY = nanaY;
        act.nanaWarpLr = outward;  // face toward Popo
        act.requestSuppressMask = kCdBtnAllAction;

        st.phase = kRepSetup;
        st.phaseTimer = static_cast<u8>(kCharSetupSettleFrames);
    }

    static inline void icBelayCommitOutcome(IcBelayState& st, u8 outcome, bool repairNana,
                                            IcBelayAction& act)
    {
        const bool pass = (outcome == kBelayOutCliffPull
                           || outcome == kBelayOutPartnered
                           || outcome == kBelayOutSoloFailRecover
                           || outcome == kBelayOutPlainRecover);
        st.lastOutcome = outcome;
        st.attempts++;
        if (outcome == kBelayOutCliffPull || outcome == kBelayOutPartnered)
        {
            st.totalPartnered++;
        }
        if (outcome == kBelayOutSoloFailSd)
        {
            st.totalSoloFails++;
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
        if (repairNana)
        {
            act.requestNanaRepair = 1u;
            st.nanaRepairs++;
        }
        icBelayFormatPanelB(st);
        st.phase = kRepResult;
        st.phaseTimer = static_cast<u8>(kCharResultBeatFrames);
    }

    // Steps one live gameplay frame of Ice Climbers' Split-Nana Belay Recovery FSM.
    static inline bool icBelayStep(IcBelayState& st, const IcBelayConfig& rawCfg,
                                   const StageGeometry& geom, const IcBelayInput& in,
                                   IcBelayAction& act)
    {
        memset(&act, 0, sizeof(act));
        IcBelayConfig cfg;
        icBelaySanitize(rawCfg, cfg);

        charDrillPanelTick(st.panelB);

        if (!icBelayIsEligibleFt(in.ftKind))
        {
            return false;
        }

        // Hold-L Sopo (no Nana instance): stay calm with neutral status instead of looping fail warps.
        if (in.partnerMissingForever != 0u)
        {
            st.phase = kRepIdle;
            char streakVal[kCharPanelValueBuf];
            charDrillFormatStreak(st.streak, st.bestStreak, streakVal, static_cast<int>(sizeof(streakVal)));
            charDrillPanelSetRow(st.panelB, 0, "Belay", "Need Nana", kCharGradeGold);
            charDrillPanelSetRow(st.panelB, 1, "Link", "--", kCharGradeNeutral);
            charDrillPanelSetRow(st.panelB, 2, "Streak", streakVal, kCharGradeNeutral);
            charDrillPanelCommit(st.panelB);
            return false;
        }

        const bool nanaMissing = (in.hasPartner == 0u)
                                 || charDrillIsDeadOrOut(in.nanaStatus, in.nanaOutOfPlay);

        if (in.manualReset != 0u)
        {
            icBelayPrepareSetup(st, cfg, geom, nanaMissing, act);
            return false;
        }

        if (st.phase == kRepIdle)
        {
            icBelayPrepareSetup(st, cfg, geom, nanaMissing, act);
            return false;
        }

        if (st.phase == kRepSetup)
        {
            act.requestSuppressMask = kCdBtnAllAction;
            if (nanaMissing)
            {
                act.requestNanaRepair = 1u;
                // Wait for Brawl's Nana KO -> Standby cleanup before entering kRepActive.
                if (st.nanaWaitFrames < 90u)
                {
                    st.nanaWaitFrames++;
                    return false;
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
                    st.inBelayStart = 0u;
                    st.sawUpBStart = 0u;
                    st.belayStartFrames = 0u;
                    st.latchedLinkDist = 0u;
                    st.sawRaBit16 = 0u;
                    st.sawNanaLink = 0u;
                    st.sawPartnered = 0u;
                    st.sawCliffPull = 0u;
                    st.sawSoloFail = 0u;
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
                icBelayPrepareSetup(st, cfg, geom, nanaMissing, act);
            }
            return false;
        }

        // kRepActive
        const bool popoDied = charDrillIsDeadOrOut(in.popoStatus, in.popoOutOfPlay)
                              || charDrillHasEvent(in.popoEvents, in.popoEventCount, game::kStatusDead);
        if (popoDied)
        {
            const u8 out = (st.sawSoloFail != 0u)
                               ? static_cast<u8>(kBelayOutSoloFailSd)
                               : static_cast<u8>(kBelayOutSd);
            icBelayCommitOutcome(st, out, nanaMissing, act);
            return true;
        }

        if (nanaMissing && st.sawPartnered == 0u)
        {
            icBelayCommitOutcome(st, kBelayOutNanaLost, true, act);
            return true;
        }

        const float liveDist = icBelayDist2D(in.popoX, in.popoY, in.nanaX, in.nanaY);
        const bool grabbed = charDrillIsLedgeStatus(in.popoStatus)
                             || charDrillHasEvent(in.popoEvents, in.popoEventCount, game::kStatusCliffCatchMove)
                             || charDrillHasEvent(in.popoEvents, in.popoEventCount, game::kStatusCliffCatch)
                             || charDrillHasEvent(in.popoEvents, in.popoEventCount, game::kStatusCliffWait);

        if (in.popoAirborne != 0u && !grabbed && !charDrillIsOnStageSafe(geom, in.popoX, in.popoY, 0u))
        {
            st.sawOffstage = 1u;
        }

        const bool inStart = (in.popoStatus == kBelayStStart)
                             || charDrillHasEvent(in.popoEvents, in.popoEventCount, kBelayStStart);
        const bool inSoloFail = (in.popoStatus == kBelayStSoloFail)
                                || charDrillHasEvent(in.popoEvents, in.popoEventCount, kBelayStSoloFail);
        const bool inPartnered = icBelayIsPartneredStatus(in.popoStatus)
                                 || charDrillHasEvent(in.popoEvents, in.popoEventCount, kBelayStPartnered)
                                 || charDrillHasEvent(in.popoEvents, in.popoEventCount, kBelayStPartnerRise)
                                 || charDrillHasEvent(in.popoEvents, in.popoEventCount, kBelayStPopoPulled);
        const bool nanaLinked = (in.nanaStatus == kBelayStNanaLink)
                                || charDrillHasEvent(in.nanaEvents, in.nanaEventCount, kBelayStNanaLink);
        const bool nanaCliffPull = (in.nanaStatus == kBelayStNanaCliffPull)
                                   || (in.popoStatus == kBelayStPopoPulled)
                                   || charDrillHasEvent(in.nanaEvents, in.nanaEventCount, kBelayStNanaCliffPull)
                                   || charDrillHasEvent(in.popoEvents, in.popoEventCount, kBelayStPopoPulled);

        if (inStart)
        {
            if (st.inBelayStart == 0u)
            {
                st.inBelayStart = 1u;
                st.sawUpBStart = 1u;
                st.belayStartFrames = 1u;
            }
            else if (st.belayStartFrames < 255u)
            {
                st.belayStartFrames++;
            }

            if (in.raBit16 != 0u)
            {
                st.sawRaBit16 = 1u;
            }

            // Frame 4 Belay link radius check (< 70.0u -> RA-Bit[16] + Nana 0x11A).
            if (st.latchedLinkDist == 0u
                && (st.belayStartFrames >= kBelayLinkCheckFrame || in.raBit16 != 0u || nanaLinked))
            {
                st.latchedLinkDist = 1u;
                st.distAtLinkCheck = liveDist;
            }
        }
        else
        {
            st.inBelayStart = 0u;
        }

        if (nanaLinked)
        {
            st.sawNanaLink = 1u;
        }
        if (nanaCliffPull)
        {
            st.sawCliffPull = 1u;
            st.sawPartnered = 1u;
            if (st.latchedLinkDist == 0u)
            {
                st.latchedLinkDist = 1u;
                st.distAtLinkCheck = liveDist;
            }
        }
        if (inPartnered)
        {
            st.sawPartnered = 1u;
            if (st.latchedLinkDist == 0u)
            {
                st.latchedLinkDist = 1u;
                st.distAtLinkCheck = liveDist;
            }
        }
        if (inSoloFail)
        {
            st.sawSoloFail = 1u;
            if (st.latchedLinkDist == 0u)
            {
                st.latchedLinkDist = 1u;
                st.distAtLinkCheck = liveDist;
            }
        }

        const bool landedSafe = (st.sawOffstage != 0u)
                                && charDrillIsOnStageSafe(geom, in.popoX, in.popoY, in.popoAirborne)
                                && in.popoHitstun <= 0 && !charDrillIsDamageStatus(in.popoStatus);
        if (grabbed || landedSafe)
        {
            u8 outcome = kBelayOutPlainRecover;
            if (st.sawCliffPull != 0u)
            {
                outcome = kBelayOutCliffPull;
            }
            else if (st.sawPartnered != 0u)
            {
                outcome = kBelayOutPartnered;
            }
            else if (st.sawSoloFail != 0u)
            {
                outcome = kBelayOutSoloFailRecover;
            }
            icBelayCommitOutcome(st, outcome, false, act);
            return true;
        }

        return false;
    }
}
}
