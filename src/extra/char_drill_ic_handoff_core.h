#pragma once

#include <cstdio>
#include <string.h>
#include <types.h>

#include "extra/char_drill_common_core.h"

// Pure C++03 core engine for Ice Climbers' Handoff Zone Loop drill (Engine E4).
// Verified Project+ 3.2.1b FitPopo.pac & CustomAI.asm (ai_nana 0x6100) facts:
//  - ftKind = 0x0F (Popo) & 0x10 (Nana).
//  - ai_nana 0x6100 enforces a hard 30.0-unit ledge boundary: within < 30.0u
//    of the nearest ledge Nana deterministically throws toward the ledge
//    (F-Throw or B-Throw); at >= 30.0u center stage Nana deterministically
//    Up-Throws (Stick 0, +1; zero RNG in P+ 3.2.1b).
//  - Fighter::Status::Kind grab statuses are 0x34..0x3C (CatchPull 0x35,
//    CatchDashPull 0x37, CatchWait 0x39, CatchAttack 0x3A, Throw 0x3C) and
//    victim capture statuses are 0x3D..0x42.
namespace tm {
namespace extra {
    enum IcHandoffConst {
        kIcFtPopo = kCdFtPopo,
        kIcFtNana = kCdFtNana,
        kIcEdgeZoneBoundaryU = 30, // ai_nana 0x6100 hard 30.0u ledge boundary
        kIcDesyncRepairDistXU = 48,
        kIcDesyncRepairDistYU = 34,
        kIcMaxHandoffGap = 48,   // max frames from throw release to partner regrab
        kIcTightGapMax = 24,     // <= 24f inter-grab gap grades Emerald
        kIcDesyncTimeout = 36    // idle split frames before requesting Nana repair
    };

    enum IcStageZone {
        kIcZoneEdge = 0,        // Strictly inside < 30u deterministic edge zone
        kIcZoneBorderCross = 1, // Spawns across the 30u boundary (24..38u from ledge)
        kIcZoneRandom = 2,      // Full safe stage floor
        kIcZoneCount = 3
    };

    enum IcNanaThrowMode {
        kIcNanaNatural = 0,
        kIcNanaForward = 1,
        kIcNanaBack = 2,
        kIcNanaUp = 3,
        kIcNanaDown = 4,
        kIcNanaThrowCount = 5
    };

    enum IcCpuMashDi {
        kIcMashOff = 0,
        kIcMashLight = 1,
        kIcMashHeavy = 2,
        kIcMashCount = 3
    };

    enum IcStartPctMode {
        kIcPct0 = 0,
        kIcPct40 = 1,
        kIcPct80 = 2,
        kIcPctRandom = 3,
        kIcPctCount = 4
    };

    enum IcGrabberId {
        kIcGrabberNone = 0,
        kIcGrabberPopo = 1,
        kIcGrabberNana = 2
    };

    enum IcHandoffOutcome {
        kIcOutNone = 0,
        kIcOutChainKo = 1,     // CPU KO'd off handoff chain (PASS)
        kIcOutChainEnded = 2,  // Chain of >= 1 regrabs ended by drop/escape
        kIcOutDropped = 3,     // Initial grab dropped before any handoff (FAIL)
        kIcOutNanaLost = 4,    // Nana KO'd or desynced beyond recovery (FAIL + repair)
        kIcOutPopoKo = 5       // Popo KO'd (FAIL)
    };

    struct IcHandoffConfig {
        u8 stageZone;   // IcStageZone
        u8 nanaThrow;   // IcNanaThrowMode
        u8 cpuMashDi;   // IcCpuMashDi
        u8 startPct;    // IcStartPctMode
        u8 side;        // CharDrillSideChoice
        u8 autoReset;   // 0 = Manual, 1 = Auto
    };

    struct IcHandoffInput {
        s32 frame;
        int ftKind;
        s16 popoStatus;
        s16 nanaStatus;
        s16 cpuStatus;
        s16 popoHitstun;
        s16 nanaHitstun;
        s16 cpuHitstun;
        u8 hasPartner;
        u8 partnerMissingForever;
        u8 popoOutOfPlay;
        u8 nanaOutOfPlay;
        u8 cpuOutOfPlay;
        u8 cpuActionable;
        u8 manualReset;
        u8 popoEventCount;
        u8 nanaEventCount;
        float popoX;
        float popoY;
        float nanaX;
        float nanaY;
        float cpuX;
        float cpuY;
        CharDrillStatusEvent popoEvents[kCharMaxEvents];
        CharDrillStatusEvent nanaEvents[kCharMaxEvents];
    };

    struct IcHandoffAction {
        u8 requestWarp;
        u8 requestNanaRepair;
        u8 applyCpuPercent;
        u8 sfxCue; // CharDrillSfxCue
        u32 requestSuppressMask;
        float popoWarpX;
        float popoWarpY;
        float popoWarpLr;
        float nanaWarpX;
        float nanaWarpY;
        float nanaWarpLr;
        float cpuWarpX;
        float cpuWarpY;
        float cpuWarpLr;
        float cpuTargetPct;
    };

    struct IcHandoffState {
        u8 phase;           // CharDrillRepPhase
        u8 phaseTimer;
        u8 activeSide;
        u8 chainActive;
        u8 lastGrabber;     // IcGrabberId
        u8 activeGrabber;   // IcGrabberId
        u8 lastZoneEdge;    // 1 if < 30u edge zone, 0 if >= 30u center
        u8 crossedBorder;
        u8 lastOutcome;     // IcHandoffOutcome
        u8 desyncFrames;
        u8 nanaWaitFrames;
        u8 pad;
        u16 chainCount;
        u16 bestChain;
        u16 lastGapFrames;
        u16 streak;
        u16 bestStreak;
        u32 attempts;
        u32 totalHandoffs;
        u32 nanaRepairs;
        s32 lastReleaseFrame;
        s32 lastGrabFrame;
        float lastEdgeDist;
        u32 rng;
        CharDrillPanelB panelB;
    };

    static inline bool icIsGrabHoldStatus(s16 s)
    {
        return s == game::kStatusCatchPull || s == game::kStatusCatchDashPull
               || s == game::kStatusCatchWait || s == game::kStatusCatchAttack;
    }

    static inline bool icIsThrowStatus(s16 s)
    {
        return s == game::kStatusThrow;
    }

    static inline bool icIsCapturedStatus(s16 s)
    {
        return s >= game::kStatusCapturePulled && s <= game::kStatusCaptureThrown;
    }

    static inline float icDistToNearestLedge(const StageGeometry& geom, float x)
    {
        CharDrillStageBounds b;
        charDrillStageBounds(geom, b);
        const float sx = charDrillSanitize(x, 0.5f * (b.leftX + b.rightX));
        const float dl = math::absf(sx - b.leftX);
        const float dr = math::absf(b.rightX - sx);
        return dl <= dr ? dl : dr;
    }

    static inline bool icIsInEdgeZone(const StageGeometry& geom, float x)
    {
        return icDistToNearestLedge(geom, x) < static_cast<float>(kIcEdgeZoneBoundaryU);
    }

    static inline void icHandoffDefaults(IcHandoffConfig& cfg)
    {
        cfg.stageZone = kIcZoneEdge;
        cfg.nanaThrow = kIcNanaNatural;
        cfg.cpuMashDi = kIcMashOff;
        cfg.startPct = kIcPct0;
        cfg.side = kCharSideRandom;
        cfg.autoReset = 1u;
    }

    static inline void icHandoffSanitize(const IcHandoffConfig& raw, IcHandoffConfig& out)
    {
        out.stageZone = raw.stageZone < kIcZoneCount ? raw.stageZone : static_cast<u8>(kIcZoneEdge);
        out.nanaThrow = raw.nanaThrow < kIcNanaThrowCount ? raw.nanaThrow : static_cast<u8>(kIcNanaNatural);
        out.cpuMashDi = raw.cpuMashDi < kIcMashCount ? raw.cpuMashDi : static_cast<u8>(kIcMashOff);
        out.startPct = raw.startPct < kIcPctCount ? raw.startPct : static_cast<u8>(kIcPct0);
        out.side = raw.side < kCharSideCount ? raw.side : static_cast<u8>(kCharSideRandom);
        out.autoReset = raw.autoReset != 0u ? 1u : 0u;
    }

    static inline void icHandoffReset(IcHandoffState& st, u32 seed = 0x4943484Fu)
    {
        memset(&st, 0, sizeof(st));
        st.phase = kRepIdle;
        st.lastReleaseFrame = kCharNoFrame;
        st.lastGrabFrame = kCharNoFrame;
        st.rng = seed != 0u ? seed : 0x4943484Fu;
    }

    static inline void icHandoffFormatPanelB(IcHandoffState& st, bool commitHold)
    {
        char val0[kCharPanelValueBuf];
        char val1[kCharPanelValueBuf];
        char val2[kCharPanelValueBuf];

        const int distI = math::clampFloatToS32(st.lastEdgeDist + 0.5f, 0, 999);
        const u8 g0 = st.lastZoneEdge != 0u ? static_cast<u8>(kCharGradeEmerald) : static_cast<u8>(kCharGradeGold);
        if (st.lastZoneEdge != 0u)
        {
            snprintf(val0, sizeof(val0), "Edge (%du)", distI);
        }
        else
        {
            snprintf(val0, sizeof(val0), "Center (%du)", distI);
        }

        u8 g1 = kCharGradeNeutral;
        if (st.lastOutcome == kIcOutNanaLost)
        {
            snprintf(val1, sizeof(val1), "Nana Lost");
            g1 = kCharGradeRed;
        }
        else if (st.lastOutcome == kIcOutPopoKo)
        {
            snprintf(val1, sizeof(val1), "KO");
            g1 = kCharGradeRed;
        }
        else if (st.lastOutcome == kIcOutDropped)
        {
            snprintf(val1, sizeof(val1), "Dropped");
            g1 = kCharGradeRed;
        }
        else if (st.chainCount > 0u)
        {
            if (st.lastOutcome == kIcOutChainKo)
            {
                snprintf(val1, sizeof(val1), "%u (%uf KO!)", static_cast<unsigned>(st.chainCount),
                         static_cast<unsigned>(st.lastGapFrames));
                g1 = kCharGradeEmerald;
            }
            else
            {
                snprintf(val1, sizeof(val1), "%u (%uf Gap)", static_cast<unsigned>(st.chainCount),
                         static_cast<unsigned>(st.lastGapFrames));
                g1 = (st.lastGapFrames <= kIcTightGapMax) ? static_cast<u8>(kCharGradeEmerald)
                                                          : static_cast<u8>(kCharGradeGold);
            }
        }
        else
        {
            snprintf(val1, sizeof(val1), "Ready");
            g1 = kCharGradeNeutral;
        }

        if (st.bestChain == 1u)
        {
            snprintf(val2, sizeof(val2), "1 Regrab");
        }
        else
        {
            snprintf(val2, sizeof(val2), "%u Regrabs", static_cast<unsigned>(st.bestChain));
        }
        const u8 g2 = st.bestChain > 0u ? static_cast<u8>(kCharGradeEmerald) : static_cast<u8>(kCharGradeNeutral);

        val0[sizeof(val0) - 1] = '\0';
        val1[sizeof(val1) - 1] = '\0';
        val2[sizeof(val2) - 1] = '\0';

        charDrillPanelSetRow(st.panelB, 0, "Zone", val0, g0);
        charDrillPanelSetRow(st.panelB, 1, "Chain", val1, g1);
        charDrillPanelSetRow(st.panelB, 2, "Best Chain", val2, g2);
        if (commitHold)
        {
            charDrillPanelCommit(st.panelB);
        }
        else
        {
            st.panelB.valid = 1u;
        }
    }

    static inline float icRollStartPct(u8 pctMode, u32& rng)
    {
        if (pctMode == kIcPct40) return 40.0f;
        if (pctMode == kIcPct80) return 80.0f;
        if (pctMode == kIcPctRandom) return static_cast<float>(charDrillRandU32(rng, 19u) * 5u); // 0..90%
        return 0.0f;
    }

    static inline void icPrepareSetup(IcHandoffState& st, const IcHandoffConfig& cfg,
                                      const StageGeometry& geom, bool repairNana, IcHandoffAction& act)
    {
        CharDrillStageBounds b;
        charDrillStageBounds(geom, b);

        st.activeSide = charDrillResolveSide(cfg.side, st.rng);
        st.chainActive = 0u;
        st.lastGrabber = kIcGrabberNone;
        st.activeGrabber = kIcGrabberNone;
        st.crossedBorder = 0u;
        st.desyncFrames = 0u;
        st.chainCount = 0u;
        st.lastGapFrames = 0u;
        st.lastReleaseFrame = kCharNoFrame;
        st.lastGrabFrame = kCharNoFrame;

        const bool rightSide = (st.activeSide == kCharSideRight);
        const float edgeX = rightSide ? b.rightX : b.leftX;
        const float inward = rightSide ? -1.0f : 1.0f;
        const float floorLo = b.leftX + 10.0f;
        const float floorHi = b.rightX - 10.0f;
        const float halfWidth = 0.5f * (b.rightX - b.leftX);

        float popoX = 0.5f * (b.leftX + b.rightX);
        if (cfg.stageZone == kIcZoneEdge)
        {
            // Strictly inside P+ 3.2.1b ai_nana 0x6100 < 30.0u deterministic edge zone.
            const float loD = 14.0f;
            const float hiD = math::minf(25.0f, math::maxf(halfWidth - 4.0f, 15.0f));
            const float d = charDrillRandRange(st.rng, loD, hiD);
            popoX = math::clampf(edgeX + inward * d, floorLo, floorHi);
        }
        else if (cfg.stageZone == kIcZoneBorderCross)
        {
            // Spawns straddling the 30.0u edge-throw threshold (24..38u from ledge).
            const float loD = math::minf(24.0f, math::maxf(halfWidth - 6.0f, 14.0f));
            const float hiD = math::minf(38.0f, math::maxf(halfWidth - 2.0f, loD + 2.0f));
            const float d = charDrillRandRange(st.rng, loD, hiD);
            popoX = math::clampf(edgeX + inward * d, floorLo, floorHi);
        }
        else
        {
            popoX = charDrillRandRange(st.rng, floorLo + 2.0f, floorHi - 2.0f);
        }

        // Face toward the nearby ledge when in edge zone so throws aim naturally toward edge.
        float popoLr = rightSide ? 1.0f : -1.0f;
        float cpuX = popoX + popoLr * 11.0f;
        if (cpuX < floorLo || cpuX > floorHi)
        {
            popoLr = -popoLr;
            cpuX = math::clampf(popoX + popoLr * 11.0f, floorLo, floorHi);
        }
        const float nanaX = math::clampf(popoX - popoLr * 6.0f, floorLo, floorHi);

        st.lastEdgeDist = icDistToNearestLedge(geom, popoX);
        st.lastZoneEdge = (st.lastEdgeDist < static_cast<float>(kIcEdgeZoneBoundaryU)) ? 1u : 0u;

        act.requestWarp = 1u;
        act.requestNanaRepair = repairNana ? 1u : 0u;
        act.applyCpuPercent = 1u;
        act.cpuTargetPct = icRollStartPct(cfg.startPct, st.rng);
        act.popoWarpX = popoX;
        act.popoWarpY = b.floorY;
        act.popoWarpLr = popoLr;
        act.nanaWarpX = nanaX;
        act.nanaWarpY = b.floorY;
        act.nanaWarpLr = popoLr;
        act.cpuWarpX = cpuX;
        act.cpuWarpY = b.floorY;
        act.cpuWarpLr = -popoLr;
        act.requestSuppressMask = kCdBtnAllAction;

        st.phase = kRepSetup;
        st.phaseTimer = static_cast<u8>(kCharSetupSettleFrames);
    }

    static inline void icCommitOutcome(IcHandoffState& st, u8 outcome, bool repairNana, IcHandoffAction& act)
    {
        st.lastOutcome = outcome;
        st.attempts++;
        if (outcome == kIcOutChainKo || (outcome == kIcOutChainEnded && st.chainCount >= 1u))
        {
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
        icHandoffFormatPanelB(st, true);
        st.phase = kRepResult;
        st.phaseTimer = static_cast<u8>(kCharResultBeatFrames);
    }

    // Steps one live gameplay frame of the Ice Climbers Handoff Zone Loop FSM.
    // Returns true on the exact frame a rep outcome commits.
    static inline bool icHandoffStep(IcHandoffState& st, const IcHandoffConfig& rawCfg,
                                     const StageGeometry& geom, const IcHandoffInput& in,
                                     IcHandoffAction& act)
    {
        memset(&act, 0, sizeof(act));
        IcHandoffConfig cfg;
        icHandoffSanitize(rawCfg, cfg);

        charDrillPanelTick(st.panelB);

        if (in.ftKind != kIcFtPopo && in.ftKind != kIcFtNana)
        {
            return false;
        }

        // Hold-L Sopo (no Nana instance): stay calm with neutral status instead of looping fail warps.
        if (in.partnerMissingForever != 0u)
        {
            st.phase = kRepIdle;
            char bestVal[kCharPanelValueBuf];
            if (st.bestChain == 1u)
            {
                snprintf(bestVal, sizeof(bestVal), "1 Regrab");
            }
            else
            {
                snprintf(bestVal, sizeof(bestVal), "%u Regrabs", static_cast<unsigned>(st.bestChain));
            }
            charDrillPanelSetRow(st.panelB, 0, "Zone", "--", kCharGradeNeutral);
            charDrillPanelSetRow(st.panelB, 1, "Chain", "Need Nana", kCharGradeGold);
            charDrillPanelSetRow(st.panelB, 2, "Best Chain", bestVal, kCharGradeNeutral);
            charDrillPanelCommit(st.panelB);
            return false;
        }

        const bool nanaMissing = (in.hasPartner == 0u) || charDrillIsDeadOrOut(in.nanaStatus, in.nanaOutOfPlay);

        if (in.manualReset != 0u)
        {
            icPrepareSetup(st, cfg, geom, nanaMissing, act);
            return false;
        }

        if (st.phase == kRepIdle)
        {
            icPrepareSetup(st, cfg, geom, nanaMissing, act);
            return false;
        }

        if (st.phase == kRepSetup)
        {
            act.requestSuppressMask = kCdBtnAllAction;
            if (nanaMissing)
            {
                act.requestNanaRepair = 1u;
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
                st.nanaWaitFrames = 0u;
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
                    st.chainActive = 0u;
                    st.lastGrabber = kIcGrabberNone;
                    st.activeGrabber = kIcGrabberNone;
                    st.crossedBorder = 0u;
                    st.chainCount = 0u;
                    st.lastGapFrames = 0u;
                    st.lastReleaseFrame = kCharNoFrame;
                    st.lastGrabFrame = kCharNoFrame;
                    st.desyncFrames = 0u;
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
                icPrepareSetup(st, cfg, geom, nanaMissing, act);
            }
            return false;
        }

        // kRepActive
        if (charDrillIsDeadOrOut(in.popoStatus, in.popoOutOfPlay))
        {
            icCommitOutcome(st, kIcOutPopoKo, nanaMissing, act);
            return true;
        }

        if (nanaMissing)
        {
            icCommitOutcome(st, kIcOutNanaLost, true, act);
            return true;
        }
        if (st.chainActive == 0u && charDrillIsDeadOrOut(in.cpuStatus, in.cpuOutOfPlay))
        {
            if (cfg.autoReset != 0u)
            {
                st.phase = kRepReset;
                st.phaseTimer = static_cast<u8>(kCharResetBeatFrames);
            }
            return false;
        }

        // Update live edge-distance & zone readout from active grabber (or Popo).
        const float refX = (st.activeGrabber == kIcGrabberNana) ? in.nanaX : in.popoX;
        const float edgeDist = icDistToNearestLedge(geom, refX);
        const u8 inEdge = (edgeDist < static_cast<float>(kIcEdgeZoneBoundaryU)) ? 1u : 0u;
        if (st.chainActive != 0u && inEdge != st.lastZoneEdge)
        {
            st.crossedBorder = 1u;
        }
        st.lastEdgeDist = edgeDist;
        st.lastZoneEdge = inEdge;

        const bool popoThrow = icIsThrowStatus(in.popoStatus)
                               || charDrillHasEvent(in.popoEvents, in.popoEventCount, game::kStatusThrow);
        const bool nanaThrow = icIsThrowStatus(in.nanaStatus)
                               || charDrillHasEvent(in.nanaEvents, in.nanaEventCount, game::kStatusThrow);
        const bool popoGrab = icIsGrabHoldStatus(in.popoStatus)
                              || (!popoThrow
                                  && (charDrillHasEvent(in.popoEvents, in.popoEventCount, game::kStatusCatchPull)
                                      || charDrillHasEvent(in.popoEvents, in.popoEventCount, game::kStatusCatchDashPull)
                                      || charDrillHasEvent(in.popoEvents, in.popoEventCount, game::kStatusCatchWait)));
        const bool nanaGrab = icIsGrabHoldStatus(in.nanaStatus)
                              || (!nanaThrow
                                  && (charDrillHasEvent(in.nanaEvents, in.nanaEventCount, game::kStatusCatchPull)
                                      || charDrillHasEvent(in.nanaEvents, in.nanaEventCount, game::kStatusCatchDashPull)
                                      || charDrillHasEvent(in.nanaEvents, in.nanaEventCount, game::kStatusCatchWait)));

        // Severe idle split / desync detection when no grab chain is active.
        if (st.chainActive == 0u && !popoGrab && !nanaGrab)
        {
            const float dx = math::absf(charDrillSanitize(in.nanaX, 0.0f) - charDrillSanitize(in.popoX, 0.0f));
            const float dy = math::absf(charDrillSanitize(in.nanaY, 0.0f) - charDrillSanitize(in.popoY, 0.0f));
            if (dx > static_cast<float>(kIcDesyncRepairDistXU) || dy > static_cast<float>(kIcDesyncRepairDistYU))
            {
                if (st.desyncFrames < 255u)
                {
                    st.desyncFrames++;
                }
                if (st.desyncFrames >= kIcDesyncTimeout)
                {
                    icCommitOutcome(st, kIcOutNanaLost, true, act);
                    return true;
                }
            }
            else
            {
                st.desyncFrames = 0u;
            }
        }
        else
        {
            st.desyncFrames = 0u;
        }

        // Detect throw release frame for exact inter-grab gap measurement.
        if (st.activeGrabber == kIcGrabberPopo && (popoThrow || !popoGrab))
        {
            st.activeGrabber = kIcGrabberNone;
            st.lastReleaseFrame = in.frame;
        }
        else if (st.activeGrabber == kIcGrabberNana && (nanaThrow || !nanaGrab))
        {
            st.activeGrabber = kIcGrabberNone;
            st.lastReleaseFrame = in.frame;
        }

        // Detect alternating Popo <-> Nana grab chain entries.
        u8 newGrabber = kIcGrabberNone;
        if (popoGrab && !popoThrow && st.activeGrabber != kIcGrabberPopo)
        {
            newGrabber = kIcGrabberPopo;
        }
        else if (nanaGrab && !nanaThrow && st.activeGrabber != kIcGrabberNana)
        {
            newGrabber = kIcGrabberNana;
        }

        if (newGrabber != kIcGrabberNone)
        {
            const float gX = (newGrabber == kIcGrabberNana) ? in.nanaX : in.popoX;
            st.lastEdgeDist = icDistToNearestLedge(geom, gX);
            st.lastZoneEdge = (st.lastEdgeDist < static_cast<float>(kIcEdgeZoneBoundaryU)) ? 1u : 0u;

            if (st.chainActive != 0u && st.lastGrabber != kIcGrabberNone && st.lastGrabber != newGrabber)
            {
                const s32 refF = st.lastReleaseFrame != kCharNoFrame ? st.lastReleaseFrame : st.lastGrabFrame;
                const s32 gap = (refF != kCharNoFrame && in.frame >= refF) ? (in.frame - refF) : 1;
                if (gap <= kIcMaxHandoffGap)
                {
                    if (st.chainCount < 999u)
                    {
                        st.chainCount++;
                    }
                    if (st.chainCount > st.bestChain)
                    {
                        st.bestChain = st.chainCount;
                    }
                    st.totalHandoffs++;
                    st.lastGapFrames = static_cast<u16>(math::clampi(gap, 1, 999));
                    st.lastOutcome = kIcOutNone;
                    act.sfxCue = kCharSfxSuccess;
                    icHandoffFormatPanelB(st, false);
                }
            }
            else
            {
                st.chainActive = 1u;
                st.chainCount = 0u;
                st.lastGapFrames = 0u;
            }
            st.activeGrabber = newGrabber;
            st.lastGrabber = newGrabber;
            st.lastGrabFrame = in.frame;
            return false;
        }

        // Check CPU KO finish vs drop / escape while a handoff sequence is underway.
        if (st.chainActive != 0u)
        {
            if (charDrillIsDeadOrOut(in.cpuStatus, in.cpuOutOfPlay))
            {
                if (st.chainCount > 0u)
                {
                    icCommitOutcome(st, kIcOutChainKo, false, act);
                    return true;
                }
                icCommitOutcome(st, kIcOutDropped, false, act);
                return true;
            }

            if (st.activeGrabber == kIcGrabberNone && !popoGrab && !nanaGrab)
            {
                const bool cpuEscaped = (in.cpuActionable != 0u && in.cpuHitstun <= 0
                                         && !icIsCapturedStatus(in.cpuStatus)
                                         && !charDrillIsDamageStatus(in.cpuStatus));
                const bool timedOut = (st.lastReleaseFrame != kCharNoFrame
                                       && (in.frame - st.lastReleaseFrame) > kIcMaxHandoffGap);
                const bool climbersHit = (in.popoHitstun > 0 || in.nanaHitstun > 0);
                if (cpuEscaped || timedOut || climbersHit)
                {
                    u8 outKind = st.chainCount > 0u ? static_cast<u8>(kIcOutChainEnded)
                                                    : static_cast<u8>(kIcOutDropped);
                    icCommitOutcome(st, outKind, false, act);
                    return true;
                }
            }
        }

        return false;
    }
}
}
