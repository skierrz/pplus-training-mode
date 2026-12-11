#pragma once

#include <cstdio>
#include <string.h>
#include <types.h>

#include "extra/char_drill_common_core.h"

// Pure C++03 core engine for Fox & Falco's Illusion & Phantasm Shorten drill
// (Engine E2).
// Verified Project+ 3.2.1b FitFox.pac, FitFalco.pac, FitFoxMotionEtc.pac, and
// FitFalcoMotionEtc.pac facts:
//  - ftKind = 0x06 (Fox) & 0x13 (Falco).
//  - Both ground and air Side-B execute inside status 0x113 (SpecialS):
//      RA-Basic[0] (0x20000000): 0 = Start, 1 = Dash, 2 = End.
//      RA-Bit[17]  (0x22000011): shorten triggered flag.
//      Subactions: 0x1D4..0x1D6 (ground), 0x1D7..0x1D9 (air).
//  - Earliest 0-step shorten B check: Async Timer 19 (Fox) / 15 (Falco).
//  - Travel distances (units):
//      Fox   Ground: 19.62 (Short) / 39.25 (Mid) / 58.87 (Full)
//      Fox   Air:    28.80 (Short) / 48.43 (Mid) / 68.05 (Long) / 87.67 (Full)
//      Falco Ground: 17.57 (Short) / 35.14 (Mid) / 52.71 (Full)
//      Falco Air:    28.80 (Short) / 46.37 (Mid) / 63.94 (Long) / 81.51 (Full)
namespace tm {
namespace extra {
    enum SpacieShortenConst {
        kSpacieFtFox = kCdFtFox,
        kSpacieFtFalco = kCdFtFalco,

        kSpacieStSpecialS = game::kStatusSpecialS, // 0x113
        kSpacieVarPhase = 0x20000000,              // RA-Basic[0]: 0=Start, 1=Dash, 2=End
        kSpacieVarShortenBit = 0x22000011,         // RA-Bit[17]: shorten active flag

        kSpacieSubGndStart = 0x1D4,
        kSpacieSubGndDash = 0x1D5,
        kSpacieSubGndEnd = 0x1D6,
        kSpacieSubAirStart = 0x1D7,
        kSpacieSubAirDash = 0x1D8,
        kSpacieSubAirEnd = 0x1D9,

        kSpacieEarlyCheckFox = 19,
        kSpacieEarlyCheckFalco = 15,

        kSpaciePhaseStart = 0,
        kSpaciePhaseDash = 1,
        kSpaciePhaseEnd = 2
    };

    enum SpacieShortenTier {
        kSpacieTierNone = 0,
        kSpacieTierShort = 1,
        kSpacieTierMid = 2,
        kSpacieTierLong = 3,
        kSpacieTierFull = 4
    };

    enum SpacieTargetMode {
        kSpacieTargetShort = 0,
        kSpacieTargetMid = 1,
        kSpacieTargetLong = 2,
        kSpacieTargetRandom = 3,
        kSpacieTargetLedgeSweetspot = 4,
        kSpacieTargetCount = 5
    };

    enum SpaciePositionMode {
        kSpaciePosOffstage = 0,
        kSpaciePosStage = 1,
        kSpaciePosAirStage = 2,
        kSpaciePosCount = 3
    };

    enum SpacieShortenOutcome {
        kSpacieOutNone = 0,
        kSpacieOutExactLedge = 1,    // Requested shorten tier + ledge sweetspot (PASS)
        kSpacieOutExactTier = 2,     // Requested shorten tier completed cleanly (PASS)
        kSpacieOutLedgeSafe = 3,     // Valid shorten grabbed ledge safely (PASS)
        kSpacieOutWrongTier = 4,     // Shortened, but landed on wrong length tier (FAIL)
        kSpacieOutFullOvershoot = 5, // Full unshortened Side-B when shorten requested (FAIL)
        kSpacieOutSd = 6             // Blast-zone KO / SD (FAIL)
    };

    struct SpacieShortenConfig {
        u8 targetMode; // SpacieTargetMode
        u8 position;   // SpaciePositionMode
        u8 side;       // CharDrillSideChoice
        u8 doubleJump; // CharDrillDjChoice (offstage only)
        u8 autoReset;  // 0 = Manual, 1 = Auto
        u8 pad;
    };

    struct SpacieShortenInput {
        s32 frame;
        int ftKind;
        s16 status;
        s16 motionKind;
        s16 hitstun;
        u8 airborne;
        u8 outOfPlay;
        u8 raBit17; // live RA-Bit[17] shorten flag
        u8 manualReset;
        s32 raBasic0; // live RA-Basic[0]: 0=Start, 1=Dash, 2=End
        u8 eventCount;
        u8 pad[3];
        float x;
        float y;
        float vx;
        float vy;
        CharDrillStatusEvent events[kCharMaxEvents];
    };

    struct SpacieShortenAction {
        u8 requestWarp;
        u8 warpAirborne;
        u8 spendDoubleJump;
        u8 activeTargetTier; // SpacieShortenTier (Short..Long)
        u8 sfxCue;           // CharDrillSfxCue
        u8 pad[3];
        u32 requestSuppressMask;
        float warpX;
        float warpY;
        float warpLr;
        float targetX;
        float targetY;
    };

    struct SpacieShortenState {
        u8 phase;             // CharDrillRepPhase
        u8 phaseTimer;
        u8 activeSide;
        u8 activeTargetTier;  // SpacieShortenTier (Short..Long)
        u8 sawSideB;
        u8 inSideB;
        u8 sideBAirborne;
        u8 sawShortenBit;
        u8 dashFrames;
        u8 finishedSideB;
        u8 lastTier;          // SpacieShortenTier
        u8 lastOutcome;       // SpacieShortenOutcome
        u16 streak;
        u16 bestStreak;
        u32 attempts;
        u32 hits;
        u32 totalShortens;
        float dashStartX;
        float lastDispX;
        float targetX;
        float targetY;
        u32 rng;
        CharDrillPanelB panelB;
    };

    static inline bool spacieIsEligibleFt(int ftKind)
    {
        return ftKind == kSpacieFtFox || ftKind == kSpacieFtFalco;
    }

    static inline int spacieEarliestCheckFrame(int ftKind)
    {
        return ftKind == kSpacieFtFalco ? kSpacieEarlyCheckFalco : kSpacieEarlyCheckFox;
    }

    static inline const char* spacieTierName(u8 tier)
    {
        switch (tier)
        {
        case kSpacieTierShort: return "Short";
        case kSpacieTierMid:   return "Mid";
        case kSpacieTierLong:  return "Long";
        case kSpacieTierFull:  return "Full";
        default:               return "None";
        }
    }

    // Verified P+ 3.2.1b Fox & Falco Side-B travel distances (in world units).
    static inline float spacieExpectedDistance(int ftKind, bool airborne, u8 tier)
    {
        static const float kFoxGnd[4] = {19.62f, 39.25f, 39.25f, 58.87f};
        static const float kFoxAir[4] = {28.80f, 48.43f, 68.05f, 87.67f};
        static const float kFalcoGnd[4] = {17.57f, 35.14f, 35.14f, 52.71f};
        static const float kFalcoAir[4] = {28.80f, 46.37f, 63.94f, 81.51f};

        int idx = 3;
        if (tier == kSpacieTierShort) idx = 0;
        else if (tier == kSpacieTierMid) idx = 1;
        else if (tier == kSpacieTierLong) idx = 2;

        if (ftKind == kSpacieFtFalco)
        {
            return airborne ? kFalcoAir[idx] : kFalcoGnd[idx];
        }
        return airborne ? kFoxAir[idx] : kFoxGnd[idx];
    }

    // Classifies Fox/Falco Side-B shorten length tier from |x - dashStartX|
    // and frames spent in RA-Basic[0] == 1 (Dash).
    static inline u8 spacieClassifyTier(int ftKind, bool airborne, float dispX,
                                        u8 dashFrames, bool sawShortenBit)
    {
        const float d = math::clampf(charDrillSanitize(dispX, 0.0f), 0.0f, 200.0f);
        const float dShort = spacieExpectedDistance(ftKind, airborne, kSpacieTierShort);
        const float dMid = spacieExpectedDistance(ftKind, airborne, kSpacieTierMid);
        const float dLong = spacieExpectedDistance(ftKind, airborne, kSpacieTierLong);
        const float dFull = spacieExpectedDistance(ftKind, airborne, kSpacieTierFull);

        // If displacement was blocked (e.g. wall stop or 0-step ground shorten), fall back to dashFrames.
        if (d <= 1.0f)
        {
            if (!sawShortenBit && dashFrames >= 3u)
            {
                return kSpacieTierFull;
            }
            if (airborne)
            {
                if (dashFrames == 0u) return kSpacieTierShort;
                if (dashFrames == 1u) return kSpacieTierMid;
                if (dashFrames == 2u) return kSpacieTierLong;
                return kSpacieTierFull;
            }
            if (dashFrames <= 1u) return kSpacieTierShort;
            if (dashFrames == 2u) return kSpacieTierMid;
            return kSpacieTierFull;
        }

        if (!sawShortenBit && d >= dFull - 6.0f)
        {
            return kSpacieTierFull;
        }

        if (airborne)
        {
            if (d < 0.5f * (dShort + dMid)) return kSpacieTierShort;
            if (d < 0.5f * (dMid + dLong)) return kSpacieTierMid;
            if (d < 0.5f * (dLong + dFull)) return kSpacieTierLong;
            return kSpacieTierFull;
        }

        // Ground Side-B has 3 tiers: Short / Mid / Full.
        if (d < 0.5f * (dShort + dMid)) return kSpacieTierShort;
        if (d < 0.5f * (dMid + dFull)) return kSpacieTierMid;
        return kSpacieTierFull;
    }

    static inline void spacieShortenDefaults(SpacieShortenConfig& cfg)
    {
        cfg.targetMode = kSpacieTargetRandom;
        cfg.position = kSpaciePosOffstage;
        cfg.side = kCharSideRandom;
        cfg.doubleJump = kCharDjNo;
        cfg.autoReset = 1u;
        cfg.pad = 0u;
    }

    static inline void spacieShortenSanitize(const SpacieShortenConfig& raw, SpacieShortenConfig& out)
    {
        out.targetMode = raw.targetMode < kSpacieTargetCount
                             ? raw.targetMode
                             : static_cast<u8>(kSpacieTargetRandom);
        out.position = raw.position < kSpaciePosCount
                           ? raw.position
                           : static_cast<u8>(kSpaciePosOffstage);
        out.side = raw.side < kCharSideCount ? raw.side : static_cast<u8>(kCharSideRandom);
        out.doubleJump = raw.doubleJump < kCharDjCount ? raw.doubleJump : static_cast<u8>(kCharDjNo);
        out.autoReset = raw.autoReset != 0u ? 1u : 0u;
        out.pad = 0u;
    }

    static inline void spacieShortenReset(SpacieShortenState& st, u32 seed = 0x53504332u)
    {
        memset(&st, 0, sizeof(st));
        st.phase = kRepIdle;
        st.rng = seed != 0u ? seed : 0x53504332u;
    }

    static inline u8 spacieResolveTargetTier(u8 targetMode, bool airborne, u32& rng)
    {
        if (targetMode == kSpacieTargetShort) return kSpacieTierShort;
        if (targetMode == kSpacieTargetMid) return kSpacieTierMid;
        if (targetMode == kSpacieTargetLong)
        {
            return airborne ? static_cast<u8>(kSpacieTierLong) : static_cast<u8>(kSpacieTierMid);
        }
        // Random or Ledge Sweetspot: pick uniformly over valid shorten tiers.
        if (airborne)
        {
            const u32 r = charDrillRandU32(rng, 3u);
            return static_cast<u8>(kSpacieTierShort + r); // Short, Mid, or Long
        }
        return static_cast<u8>(kSpacieTierShort + charDrillRandU32(rng, 2u)); // Short or Mid
    }

    static inline void spacieShortenFormatPanelB(SpacieShortenState& st)
    {
        char val0[kCharPanelValueBuf];
        char val1[kCharPanelValueBuf];
        char val2[kCharPanelValueBuf];
        u8 g0 = kCharGradeNeutral;
        u8 g1 = kCharGradeNeutral;
        u8 g2 = st.streak > 0u ? static_cast<u8>(kCharGradeEmerald) : static_cast<u8>(kCharGradeNeutral);

        switch (st.lastOutcome)
        {
        case kSpacieOutExactLedge:
            snprintf(val0, sizeof(val0), "Sweetspot!");
            g0 = kCharGradeEmerald;
            break;
        case kSpacieOutExactTier:
            snprintf(val0, sizeof(val0), "%s Hit!", spacieTierName(st.lastTier));
            g0 = kCharGradeEmerald;
            break;
        case kSpacieOutLedgeSafe:
            snprintf(val0, sizeof(val0), "Ledge Safe");
            g0 = kCharGradeGold;
            break;
        case kSpacieOutWrongTier:
            snprintf(val0, sizeof(val0), "Wrong Tier");
            g0 = kCharGradeRed;
            break;
        case kSpacieOutFullOvershoot:
            snprintf(val0, sizeof(val0), "Full (No B)");
            g0 = kCharGradeRed;
            break;
        case kSpacieOutSd:
            snprintf(val0, sizeof(val0), "SD");
            g0 = kCharGradeRed;
            break;
        default:
            snprintf(val0, sizeof(val0), "Ready");
            break;
        }

        if (st.lastTier != kSpacieTierNone)
        {
            const float d = math::clampf(charDrillSanitize(st.lastDispX, 0.0f), 0.0f, 999.0f);
            if (d >= 100.0f)
            {
                const int di = math::clampFloatToS32(d + 0.5f, 100, 999);
                snprintf(val1, sizeof(val1), "%s %du", spacieTierName(st.lastTier), di);
            }
            else
            {
                const int tenths = math::clampFloatToS32(d * 10.0f + 0.5f, 0, 999);
                snprintf(val1, sizeof(val1), "%s %d.%du",
                         spacieTierName(st.lastTier), tenths / 10, tenths % 10);
            }
            if (st.lastOutcome == kSpacieOutExactLedge || st.lastOutcome == kSpacieOutExactTier)
            {
                g1 = kCharGradeEmerald;
            }
            else if (st.lastOutcome == kSpacieOutLedgeSafe)
            {
                g1 = kCharGradeGold;
            }
            else
            {
                g1 = kCharGradeRed;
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

        charDrillPanelSetRow(st.panelB, 0, "Target", val0, g0);
        charDrillPanelSetRow(st.panelB, 1, "Length", val1, g1);
        charDrillPanelSetRow(st.panelB, 2, "Streak", val2, g2);
        charDrillPanelCommit(st.panelB);
    }

    static inline void spaciePrepareSetup(SpacieShortenState& st, const SpacieShortenConfig& cfg,
                                          const StageGeometry& geom, int ftKind, SpacieShortenAction& act)
    {
        CharDrillStageBounds b;
        charDrillStageBounds(geom, b);

        st.activeSide = charDrillResolveSide(cfg.side, st.rng);
        const bool airborne = (cfg.position != kSpaciePosStage);
        st.activeTargetTier = spacieResolveTargetTier(cfg.targetMode, airborne, st.rng);
        st.sawSideB = 0u;
        st.inSideB = 0u;
        st.sideBAirborne = airborne ? 1u : 0u;
        st.sawShortenBit = 0u;
        st.dashFrames = 0u;
        st.finishedSideB = 0u;
        st.dashStartX = 0.0f;
        st.lastDispX = 0.0f;

        const float wantDist = spacieExpectedDistance(ftKind, airborne, st.activeTargetTier);
        const bool rightSide = (st.activeSide == kCharSideRight);
        const float outward = rightSide ? 1.0f : -1.0f;

        if (cfg.position == kSpaciePosOffstage)
        {
            const float ledgeX = rightSide ? b.rightX : b.leftX;
            const float ledgeY = rightSide ? b.rightY : b.leftY;
            const float padX = 22.0f;
            const float avail = rightSide ? (b.blastR - ledgeX - padX) : (ledgeX - b.blastL - padX);
            const float dist = math::minf(math::maxf(wantDist - 2.0f, 20.0f), math::maxf(avail, 20.0f));
            act.warpX = math::clampf(ledgeX + outward * dist, b.blastL + padX, b.blastR - padX);
            act.warpY = math::clampf(ledgeY + charDrillRandRange(st.rng, -6.0f, 6.0f),
                                     b.blastB + 28.0f, b.blastT - 28.0f);
            act.warpLr = -outward; // face toward ledge
            act.warpAirborne = 1u;
            act.spendDoubleJump = charDrillResolveDj(cfg.doubleJump, st.rng) ? 0u : 1u;
            act.targetX = ledgeX;
            act.targetY = ledgeY;
        }
        else
        {
            const float dir = rightSide ? 1.0f : -1.0f; // dash toward rightSide (+1) or left (-1)
            const float margin = 10.0f;
            const float floorLo = b.leftX + margin;
            const float floorHi = b.rightX - margin;
            const float startX = rightSide
                                     ? math::clampf(b.leftX + 18.0f, floorLo, floorHi)
                                     : math::clampf(b.rightX - 18.0f, floorLo, floorHi);
            act.warpX = startX;
            act.warpY = (cfg.position == kSpaciePosAirStage) ? (b.floorY + 22.0f) : b.floorY;
            act.warpLr = dir;
            act.warpAirborne = (cfg.position == kSpaciePosAirStage) ? 1u : 0u;
            act.spendDoubleJump = 0u;
            act.targetX = math::clampf(startX + dir * wantDist, b.blastL + 16.0f, b.blastR - 16.0f);
            act.targetY = act.warpY;
        }

        st.targetX = act.targetX;
        st.targetY = act.targetY;
        act.requestWarp = 1u;
        act.activeTargetTier = st.activeTargetTier;
        act.requestSuppressMask = kCdBtnAllAction;

        // Surface the active randomized target cue on Panel B immediately when a rep starts.
        char cueVal[kCharPanelValueBuf];
        char lastVal[kCharPanelValueBuf];
        char streakVal[kCharPanelValueBuf];
        if (cfg.targetMode == kSpacieTargetLedgeSweetspot)
        {
            snprintf(cueVal, sizeof(cueVal), "Ledge Snap");
        }
        else
        {
            snprintf(cueVal, sizeof(cueVal), "%s", spacieTierName(st.activeTargetTier));
        }
        if (st.panelB.valid != 0u && st.lastTier != kSpacieTierNone)
        {
            charDrillCopyStr(lastVal, static_cast<int>(sizeof(lastVal)), st.panelB.value[1]);
        }
        else
        {
            snprintf(lastVal, sizeof(lastVal), "Ready");
        }
        charDrillFormatStreak(st.streak, st.bestStreak, streakVal, static_cast<int>(sizeof(streakVal)));
        charDrillPanelSetRow(st.panelB, 0, "Target", cueVal, kCharGradeGold);
        charDrillPanelSetRow(st.panelB, 1, (st.lastTier != kSpacieTierNone) ? "Last" : "Status",
                             lastVal, kCharGradeNeutral);
        charDrillPanelSetRow(st.panelB, 2, "Streak", streakVal,
                             st.streak > 0u ? static_cast<u8>(kCharGradeEmerald)
                                            : static_cast<u8>(kCharGradeNeutral));
        charDrillPanelCommit(st.panelB);

        st.phase = kRepSetup;
        st.phaseTimer = static_cast<u8>(kCharSetupSettleFrames);
    }

    static inline void spacieCommitOutcome(SpacieShortenState& st, u8 outcome, u8 tier, float dispX,
                                           SpacieShortenAction& act)
    {
        const bool pass = (outcome == kSpacieOutExactLedge
                           || outcome == kSpacieOutExactTier
                           || outcome == kSpacieOutLedgeSafe);
        st.lastOutcome = outcome;
        st.lastTier = tier;
        st.lastDispX = dispX;
        st.attempts++;
        if (tier >= kSpacieTierShort && tier <= kSpacieTierLong)
        {
            st.totalShortens++;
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
        spacieShortenFormatPanelB(st);
        st.phase = kRepResult;
        st.phaseTimer = static_cast<u8>(kCharResultBeatFrames);
    }

    // Steps one live gameplay frame of the Fox & Falco Illusion/Phantasm Shorten FSM.
    // Returns true on the exact frame a rep outcome commits.
    static inline bool spacieShortenStep(SpacieShortenState& st, const SpacieShortenConfig& rawCfg,
                                         const StageGeometry& geom, const SpacieShortenInput& in,
                                         SpacieShortenAction& act)
    {
        memset(&act, 0, sizeof(act));
        SpacieShortenConfig cfg;
        spacieShortenSanitize(rawCfg, cfg);
        act.activeTargetTier = st.activeTargetTier;
        act.targetX = st.targetX;
        act.targetY = st.targetY;

        charDrillPanelTick(st.panelB);

        if (!spacieIsEligibleFt(in.ftKind))
        {
            return false;
        }

        if (in.manualReset != 0u)
        {
            spaciePrepareSetup(st, cfg, geom, in.ftKind, act);
            return false;
        }

        if (st.phase == kRepIdle)
        {
            spaciePrepareSetup(st, cfg, geom, in.ftKind, act);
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
                    st.sawSideB = 0u;
                    st.inSideB = 0u;
                    st.sawShortenBit = 0u;
                    st.dashFrames = 0u;
                    st.finishedSideB = 0u;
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
                spaciePrepareSetup(st, cfg, geom, in.ftKind, act);
            }
            return false;
        }

        // kRepActive
        const float curX = charDrillSanitize(in.x, st.dashStartX);
        const bool died = charDrillIsDeadOrOut(in.status, in.outOfPlay)
                          || charDrillHasEvent(in.events, in.eventCount, game::kStatusDead);
        if (died)
        {
            u8 tier = kSpacieTierNone;
            float disp = 0.0f;
            if (st.sawSideB != 0u)
            {
                disp = st.lastDispX > 0.0f ? st.lastDispX : math::absf(curX - st.dashStartX);
                tier = spacieClassifyTier(in.ftKind, st.sideBAirborne != 0u, disp,
                                          st.dashFrames, st.sawShortenBit != 0u);
            }
            spacieCommitOutcome(st, kSpacieOutSd, tier, disp, act);
            return true;
        }

        const bool evSideB = charDrillHasEvent(in.events, in.eventCount, kSpacieStSpecialS);
        const bool inSideBNow = (in.status == kSpacieStSpecialS);
        const bool grabbed = charDrillIsLedgeStatus(in.status)
                             || charDrillHasEvent(in.events, in.eventCount, game::kStatusCliffCatchMove)
                             || charDrillHasEvent(in.events, in.eventCount, game::kStatusCliffCatch)
                             || charDrillHasEvent(in.events, in.eventCount, game::kStatusCliffWait);

        if (inSideBNow || evSideB)
        {
            if (st.inSideB == 0u)
            {
                st.inSideB = 1u;
                st.sawSideB = 1u;
                st.dashStartX = curX;
                st.dashFrames = 0u;
                st.sawShortenBit = 0u;
                const bool airSub = (in.motionKind >= kSpacieSubAirStart && in.motionKind <= kSpacieSubAirEnd);
                const bool gndSub = (in.motionKind >= kSpacieSubGndStart && in.motionKind <= kSpacieSubGndEnd);
                if (airSub) st.sideBAirborne = 1u;
                else if (gndSub) st.sideBAirborne = 0u;
                else st.sideBAirborne = in.airborne != 0u ? 1u : 0u;
            }
            if (in.raBit17 != 0u)
            {
                st.sawShortenBit = 1u;
            }
            if (in.raBasic0 == kSpaciePhaseStart)
            {
                // Anchor dashStartX on the last Start frame so 0-step shorten displacement is exact.
                st.dashStartX = curX;
            }
            else if (in.raBasic0 == kSpaciePhaseDash)
            {
                if (st.dashFrames < 255u)
                {
                    st.dashFrames++;
                }
            }
            st.lastDispX = math::absf(curX - st.dashStartX);
        }

        // Ledge grab ends an offstage shorten rep immediately.
        if (grabbed && st.sawSideB != 0u)
        {
            const float disp = math::absf(curX - st.dashStartX);
            const u8 tier = spacieClassifyTier(in.ftKind, st.sideBAirborne != 0u, disp,
                                               st.dashFrames, st.sawShortenBit != 0u);
            u8 outcome = kSpacieOutWrongTier;
            if (tier == st.activeTargetTier)
            {
                outcome = kSpacieOutExactLedge;
            }
            else if (tier == kSpacieTierFull)
            {
                outcome = kSpacieOutFullOvershoot;
            }
            else if (cfg.targetMode == kSpacieTargetLedgeSweetspot)
            {
                outcome = kSpacieOutLedgeSafe;
            }
            else
            {
                outcome = kSpacieOutWrongTier;
            }
            spacieCommitOutcome(st, outcome, tier, disp, act);
            return true;
        }

        // Detect Side-B completion (exited status 0x113).
        if (st.inSideB != 0u && !inSideBNow)
        {
            st.inSideB = 0u;
            st.finishedSideB = 1u;
            const float disp = math::absf(curX - st.dashStartX);
            st.lastDispX = disp;

            // Onstage drills grade immediately upon exiting 0x113.
            if (cfg.position != kSpaciePosOffstage)
            {
                const u8 tier = spacieClassifyTier(in.ftKind, st.sideBAirborne != 0u, disp,
                                                   st.dashFrames, st.sawShortenBit != 0u);
                u8 outcome = kSpacieOutWrongTier;
                if (tier == st.activeTargetTier)
                {
                    outcome = kSpacieOutExactTier;
                }
                else if (tier == kSpacieTierFull)
                {
                    outcome = kSpacieOutFullOvershoot;
                }
                spacieCommitOutcome(st, outcome, tier, disp, act);
                return true;
            }
        }

        // Offstage drill: safe onstage landing after completing Side-B commits result.
        if (cfg.position == kSpaciePosOffstage && st.finishedSideB != 0u)
        {
            const bool landedSafe = charDrillIsOnStageSafe(geom, curX, in.y, in.airborne)
                                    && in.hitstun <= 0 && !charDrillIsDamageStatus(in.status);
            if (landedSafe)
            {
                const float disp = st.lastDispX;
                const u8 tier = spacieClassifyTier(in.ftKind, st.sideBAirborne != 0u, disp,
                                                   st.dashFrames, st.sawShortenBit != 0u);
                u8 outcome = kSpacieOutWrongTier;
                if (tier == kSpacieTierFull)
                {
                    outcome = kSpacieOutFullOvershoot;
                }
                else if (cfg.targetMode == kSpacieTargetLedgeSweetspot)
                {
                    outcome = kSpacieOutWrongTier; // overshot ledge onto stage
                }
                else if (tier == st.activeTargetTier)
                {
                    outcome = kSpacieOutExactTier;
                }
                spacieCommitOutcome(st, outcome, tier, disp, act);
                return true;
            }
        }

        return false;
    }
}
}
