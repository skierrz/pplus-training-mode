#pragma once

#include <cstdio>
#include <string.h>
#include <types.h>

#include "extra/char_drill_common_core.h"

// Pure C++03 core engine for Pikachu's Quick Attack Cancel & 2-Zip drill
// (Engine E2).
// Verified Project+ 3.2.1b FitPikachu.pac / ft_pikachu.rel (mod 98) facts:
//  - ftKind = 0x07 (Pikachu).
//  - Status chain:
//      0x114 (SpecialHi): 13f startup (Sub 0x1D9 / 0x1DB).
//      0x117 (QuickAttackWarp): 5f warp (IC-Basic[24003] = 5):
//        Zip 1 (RA-Basic[0] == 0): 7.9..9.9 u/f -> 39.5u..49.5u over 5f.
//        Zip 2 (RA-Basic[0] >= 1): 7.11..8.91 u/f -> 35.55u..44.55u over 5f
//        (requires >38 deg turn check against first zip vector).
//      0x118 (QuickAttackEnd):
//        QAC window (grounded & RA-Basic[0] == 1): sets RA-Bit[28] (0x2200001C) = 1
//        and vy = +0.44; grants Allow Interrupt across f1..f7 while airborne
//        (Async Timer 7 clears RA-Bit[28]). Missed airborne QAC falls at Async
//        Timer 14 into 0x10 Fall_Special / 0x19 (24f landing lag).
//        2-Zip edge-cancel (grounded & RA-Basic[0] == 2): arms Edge Slide = 1
//        and transitions to actionable 0x0E Fall on sliding off a lip.
namespace tm {
namespace extra {
    enum PikaQacConst {
        kPikaFtKind = kCdFtPikachu,                 // 0x07
        kPikaStSpecialHi = game::kStatusSpecialHi,  // 0x114
        kPikaStWarp = 0x117,                        // QuickAttackWarp
        kPikaStEnd = 0x118,                         // QuickAttackEnd
        kPikaVarZipCount = 0x20000000,              // RA-Basic[0]: completed zips (0/1/2)
        kPikaVarQacBit = 0x2200001C,                // RA-Bit[28]: 7f QAC interrupt window

        kPikaQacWindowFrames = 7,
        kPikaFastCancelMax = 2,
        kPikaJumpGraceFrames = 8,
        kPikaHelplessFailFrames = 16
    };

    enum PikaQacSetupMode {
        kPikaSetupPlatform = 0,
        kPikaSetupCrossUp = 1,
        kPikaSetupTwoZipLedge = 2,
        kPikaSetupRandom = 3,
        kPikaSetupCount = 4
    };

    enum PikaQacGoal {
        kPikaGoalAny = 0,
        kPikaGoalAerial = 1,
        kPikaGoalWavedash = 2,
        kPikaGoalCount = 3
    };

    enum PikaQacOutcome {
        kPikaOutNone = 0,
        kPikaOutQacAerial = 1,    // QAC -> Aerial within f1..f7 (PASS)
        kPikaOutQacWavedash = 2,  // QAC -> Wavedash/Airdodge within f1..f7 (PASS)
        kPikaOutQacJump = 3,      // QAC -> Double Jump within f1..f7 (PASS in Any)
        kPikaOutQacSpecial = 4,   // QAC -> Special within f1..f7 (PASS in Any)
        kPikaOutTwoZipLedge = 5,  // 2-Zip ledge sweetspot grab (PASS)
        kPikaOutTwoZipEdge = 6,   // 2-Zip grounded edge-cancel into Fall (PASS)
        kPikaOutOneZipLedge = 7,  // Safe 1-zip ledge grab in 2-Zip Ledge (PASS, Gold)
        kPikaOutWrongCancel = 8,  // Clean QAC, but did not match chosen Goal (FAIL)
        kPikaOutMissedQac = 9,    // Entered QAC window then fell into 24f lag (FAIL)
        kPikaOutNoQac = 10,       // Ended Quick Attack grounded without QAC/edge-cancel (FAIL)
        kPikaOutHelpless = 11,    // Went helpless offstage/airborne without grabbing ledge (FAIL)
        kPikaOutSd = 12           // Blast-zone KO / SD (FAIL)
    };

    struct PikaQacConfig {
        u8 setup;      // PikaQacSetupMode
        u8 goal;       // PikaQacGoal
        u8 side;       // CharDrillSideChoice
        u8 doubleJump; // CharDrillDjChoice (offstage 2-Zip Ledge)
        u8 autoReset;  // 0 = Manual, 1 = Auto
        u8 pad;
    };

    struct PikaQacInput {
        s32 frame;
        int ftKind;
        s16 status;
        s16 motionKind;
        s16 hitstun;
        u8 airborne;
        u8 outOfPlay;
        u8 raBit28; // live RA-Bit[28] 7f QAC interrupt flag
        u8 manualReset;
        s32 raBasic0; // live RA-Basic[0] completed zip count
        u8 eventCount;
        u8 pad[3];
        float x;
        float y;
        float vx;
        float vy;
        CharDrillStatusEvent events[kCharMaxEvents];
    };

    struct PikaQacAction {
        u8 requestWarp;
        u8 warpAirborne;
        u8 spendDoubleJump;
        u8 activeSetup; // resolved PikaQacSetupMode (0..2)
        u8 sfxCue;      // CharDrillSfxCue
        u8 pad[3];
        u32 requestSuppressMask;
        float warpX;
        float warpY;
        float warpLr;
        float targetX;
        float targetY;
    };

    struct PikaQacState {
        u8 phase;           // CharDrillRepPhase
        u8 phaseTimer;
        u8 activeSide;
        u8 activeSetup;     // resolved setup (Platform / CrossUp / TwoZipLedge)
        u8 sawUpB;
        u8 inQacEnd;
        u8 sawQacBit;
        u8 maxZips;         // 0, 1, or 2 zips observed in current Up-B
        u8 qacEndFrames;    // frames spent in 0x118 from entry (1-based)
        u8 lastCancelFrame; // 1..7 on clean QAC cancel, else 0
        u8 pendingJump;     // 1 while awaiting Aerial/Wavedash follow-up after QAC->Jump
        u8 pendingJumpTimer;
        u8 helplessFrames;
        u8 lastOutcome;     // PikaQacOutcome
        u16 streak;
        u16 bestStreak;
        u32 attempts;
        u32 hits;
        float targetX;
        float targetY;
        u32 rng;
        CharDrillPanelB panelB;
    };

    static inline bool pikaQacIsEligibleFt(int ftKind)
    {
        return ftKind == kPikaFtKind;
    }

    static inline void pikaQacDefaults(PikaQacConfig& cfg)
    {
        cfg.setup = kPikaSetupPlatform;
        cfg.goal = kPikaGoalAny;
        cfg.side = kCharSideRandom;
        cfg.doubleJump = kCharDjYes;
        cfg.autoReset = 1u;
        cfg.pad = 0u;
    }

    static inline void pikaQacSanitize(const PikaQacConfig& raw, PikaQacConfig& out)
    {
        out.setup = raw.setup < kPikaSetupCount ? raw.setup : static_cast<u8>(kPikaSetupPlatform);
        out.goal = raw.goal < kPikaGoalCount ? raw.goal : static_cast<u8>(kPikaGoalAny);
        out.side = raw.side < kCharSideCount ? raw.side : static_cast<u8>(kCharSideRandom);
        out.doubleJump = raw.doubleJump < kCharDjCount ? raw.doubleJump : static_cast<u8>(kCharDjYes);
        out.autoReset = raw.autoReset != 0u ? 1u : 0u;
        out.pad = 0u;
    }

    static inline void pikaQacReset(PikaQacState& st, u32 seed = 0x50494B41u)
    {
        memset(&st, 0, sizeof(st));
        st.phase = kRepIdle;
        st.rng = seed != 0u ? seed : 0x50494B41u;
    }

    static inline u8 pikaQacResolveSetup(u8 setupMode, u32& rng)
    {
        if (setupMode < kPikaSetupRandom)
        {
            return setupMode;
        }
        return static_cast<u8>(charDrillRandU32(rng, 3u));
    }

    static inline const char* pikaQacSetupName(u8 setup)
    {
        switch (setup)
        {
        case kPikaSetupPlatform:    return "Platform QAC";
        case kPikaSetupCrossUp:     return "Stage Cross-Up";
        case kPikaSetupTwoZipLedge: return "2-Zip Ledge";
        default:                    return "Quick Attack";
        }
    }

    static inline bool pikaQacOutcomeIsPass(u8 outcome)
    {
        return outcome >= kPikaOutQacAerial && outcome <= kPikaOutOneZipLedge;
    }

    static inline bool pikaQacHasSpecialCancel(s16 status, const CharDrillStatusEvent* evs, u8 evCount)
    {
        if (status == game::kStatusSpecialN || status == game::kStatusSpecialS
            || status == game::kStatusSpecialLw)
        {
            return true;
        }
        return charDrillHasEvent(evs, evCount, game::kStatusSpecialN)
               || charDrillHasEvent(evs, evCount, game::kStatusSpecialS)
               || charDrillHasEvent(evs, evCount, game::kStatusSpecialLw);
    }

    static inline bool pikaQacHasJumpCancel(s16 status, const CharDrillStatusEvent* evs, u8 evCount)
    {
        if (status == game::kStatusJumpAerial || status == game::kStatusJump
            || status == game::kStatusJumpSquat)
        {
            return true;
        }
        return charDrillHasEvent(evs, evCount, game::kStatusJumpAerial)
               || charDrillHasEvent(evs, evCount, game::kStatusJump);
    }

    static inline bool pikaQacHasAerialCancel(s16 status, const CharDrillStatusEvent* evs, u8 evCount)
    {
        return status == game::kStatusAttackAir
               || charDrillHasEvent(evs, evCount, game::kStatusAttackAir);
    }

    static inline bool pikaQacHasWavedashCancel(s16 status, const CharDrillStatusEvent* evs, u8 evCount)
    {
        return status == game::kStatusEscapeAir
               || charDrillHasEvent(evs, evCount, game::kStatusEscapeAir);
    }

    static inline bool pikaQacHasLedgeGrab(s16 status, const CharDrillStatusEvent* evs, u8 evCount)
    {
        if (charDrillIsLedgeStatus(status))
        {
            return true;
        }
        const u8 n = evCount > kCharMaxEvents ? static_cast<u8>(kCharMaxEvents) : evCount;
        for (u8 i = 0; i < n; i++)
        {
            if (charDrillIsLedgeStatus(evs[i].status))
            {
                return true;
            }
        }
        return false;
    }

    static inline void pikaQacFormatPanelB(PikaQacState& st, const PikaQacConfig& cfg)
    {
        char val0[kCharPanelValueBuf];
        char val1[kCharPanelValueBuf];
        char val2[kCharPanelValueBuf];
        u8 g0 = kCharGradeNeutral;
        u8 g1 = kCharGradeNeutral;
        u8 g2 = st.streak > 0u ? static_cast<u8>(kCharGradeEmerald) : static_cast<u8>(kCharGradeNeutral);

        switch (st.lastOutcome)
        {
        case kPikaOutQacAerial:
            snprintf(val0, sizeof(val0), "QAC Aerial!");
            g0 = kCharGradeEmerald;
            break;
        case kPikaOutQacWavedash:
            snprintf(val0, sizeof(val0), "QAC Wavedash");
            g0 = kCharGradeEmerald;
            break;
        case kPikaOutQacJump:
            snprintf(val0, sizeof(val0), "QAC Jump!");
            g0 = kCharGradeEmerald;
            break;
        case kPikaOutQacSpecial:
            snprintf(val0, sizeof(val0), "QAC Special!");
            g0 = kCharGradeEmerald;
            break;
        case kPikaOutTwoZipLedge:
            snprintf(val0, sizeof(val0), "2-Zip Ledge!");
            g0 = kCharGradeEmerald;
            break;
        case kPikaOutTwoZipEdge:
            snprintf(val0, sizeof(val0), "2-Zip Edge!");
            g0 = kCharGradeEmerald;
            break;
        case kPikaOutOneZipLedge:
            snprintf(val0, sizeof(val0), "1-Zip Ledge");
            g0 = kCharGradeGold;
            break;
        case kPikaOutWrongCancel:
            snprintf(val0, sizeof(val0), "Wrong Cancel");
            g0 = kCharGradeRed;
            break;
        case kPikaOutMissedQac:
            snprintf(val0, sizeof(val0), "Missed QAC");
            g0 = kCharGradeRed;
            break;
        case kPikaOutNoQac:
            snprintf(val0, sizeof(val0), "No QAC");
            g0 = kCharGradeRed;
            break;
        case kPikaOutHelpless:
            snprintf(val0, sizeof(val0), "Helpless");
            g0 = kCharGradeRed;
            break;
        case kPikaOutSd:
            snprintf(val0, sizeof(val0), "SD");
            g0 = kCharGradeRed;
            break;
        default:
            snprintf(val0, sizeof(val0), "Ready");
            break;
        }

        if (st.lastOutcome >= kPikaOutQacAerial && st.lastOutcome <= kPikaOutQacSpecial)
        {
            const unsigned cf = st.lastCancelFrame > 0u ? static_cast<unsigned>(st.lastCancelFrame) : 1u;
            snprintf(val1, sizeof(val1), "Cancel f%u / 7", cf);
            g1 = cf <= kPikaFastCancelMax ? static_cast<u8>(kCharGradeEmerald)
                                          : static_cast<u8>(kCharGradeGold);
        }
        else if (st.lastOutcome == kPikaOutTwoZipLedge)
        {
            snprintf(val1, sizeof(val1), "Sweetspot Snap");
            g1 = kCharGradeEmerald;
        }
        else if (st.lastOutcome == kPikaOutTwoZipEdge)
        {
            snprintf(val1, sizeof(val1), "Actionable Fall");
            g1 = kCharGradeEmerald;
        }
        else if (st.lastOutcome == kPikaOutOneZipLedge)
        {
            snprintf(val1, sizeof(val1), "Safe (1 Zip)");
            g1 = kCharGradeGold;
        }
        else if (st.lastOutcome == kPikaOutWrongCancel)
        {
            snprintf(val1, sizeof(val1), cfg.goal == kPikaGoalAerial ? "Goal: Aerial" : "Goal: Wavedash");
            g1 = kCharGradeGold;
        }
        else if (st.lastOutcome == kPikaOutMissedQac)
        {
            snprintf(val1, sizeof(val1), "24f Lag");
            g1 = kCharGradeRed;
        }
        else if (st.lastOutcome == kPikaOutNoQac)
        {
            snprintf(val1, sizeof(val1), "Grounded End");
            g1 = kCharGradeRed;
        }
        else if (st.lastOutcome == kPikaOutHelpless || st.lastOutcome == kPikaOutSd)
        {
            snprintf(val1, sizeof(val1), "Fell Short");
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

        charDrillPanelSetRow(st.panelB, 0, "Result", val0, g0);
        charDrillPanelSetRow(st.panelB, 1, "Timing", val1, g1);
        charDrillPanelSetRow(st.panelB, 2, "Streak", val2, g2);
        charDrillPanelCommit(st.panelB);
    }

    static inline void pikaQacPrepareSetup(PikaQacState& st, const PikaQacConfig& cfg,
                                           const StageGeometry& geom, PikaQacAction& act)
    {
        CharDrillStageBounds b;
        charDrillStageBounds(geom, b);

        st.activeSide = charDrillResolveSide(cfg.side, st.rng);
        st.activeSetup = pikaQacResolveSetup(cfg.setup, st.rng);
        st.sawUpB = 0u;
        st.inQacEnd = 0u;
        st.sawQacBit = 0u;
        st.maxZips = 0u;
        st.qacEndFrames = 0u;
        st.lastCancelFrame = 0u;
        st.pendingJump = 0u;
        st.pendingJumpTimer = 0u;
        st.helplessFrames = 0u;

        const bool rightSide = (st.activeSide == kCharSideRight);
        const float outward = rightSide ? 1.0f : -1.0f;
        const float stageLo = b.leftX + 10.0f;
        const float stageHi = b.rightX - 10.0f;

        if (st.activeSetup == kPikaSetupTwoZipLedge)
        {
            // Offstage randomized 2D depth/angle encouraging >38 deg 2-zip ledge or edge-cancel.
            const float ledgeX = rightSide ? b.rightX : b.leftX;
            const float ledgeY = rightSide ? b.rightY : b.leftY;
            const float padX = 24.0f;
            const float availX = rightSide ? (b.blastR - ledgeX - padX) : (ledgeX - b.blastL - padX);
            const float maxDx = math::clampf(availX, 34.0f, 70.0f);
            const float minDx = math::minf(46.0f, maxDx);
            const float dx = charDrillRandRange(st.rng, minDx, maxDx);
            const float dy = charDrillRandRange(st.rng, -34.0f, -10.0f);

            act.warpX = math::clampf(ledgeX + outward * dx, b.blastL + padX, b.blastR - padX);
            act.warpY = math::clampf(ledgeY + dy, b.blastB + 26.0f, b.blastT - 28.0f);
            act.warpLr = -outward;
            act.warpAirborne = 1u;
            act.spendDoubleJump = charDrillResolveDj(cfg.doubleJump, st.rng) ? 0u : 1u;
            act.targetX = ledgeX;
            act.targetY = ledgeY;
        }
        else if (st.activeSetup == kPikaSetupPlatform && geom.platformCount > 0)
        {
            // Pick a live platform on the chosen side (or closest valid platform) and place
            // Pikachu 30..44u away on the main floor so a 1-zip surface-kiss triggers QAC cleanly.
            int validIdx[kMaxStagePlatforms];
            int validCount = 0;
            for (int i = 0; i < geom.platformCount && i < kMaxStagePlatforms; i++)
            {
                const StagePlatform& p = geom.platforms[i];
                if (p.valid && math::inCoordRange(p.leftX) && math::inCoordRange(p.rightX)
                    && math::inCoordRange(p.y) && p.rightX > p.leftX + 4.0f)
                {
                    validIdx[validCount++] = i;
                }
            }
            if (validCount > 0)
            {
                int pick = validIdx[0];
                float bestScore = -1.0e9f;
                for (int i = 0; i < validCount; i++)
                {
                    const StagePlatform& p = geom.platforms[validIdx[i]];
                    const float cx = 0.5f * (p.leftX + p.rightX);
                    const float score = (rightSide ? cx : -cx) + charDrillRandRange(st.rng, -8.0f, 8.0f);
                    if (score > bestScore)
                    {
                        bestScore = score;
                        pick = validIdx[i];
                    }
                }
                const StagePlatform& plat = geom.platforms[pick];
                const float platCx = 0.5f * (plat.leftX + plat.rightX);
                const float targetX = math::clampf(platCx + charDrillRandRange(st.rng, -6.0f, 6.0f),
                                                   plat.leftX + 3.0f, plat.rightX - 3.0f);
                const float targetY = plat.y;
                const float horizSpan = charDrillRandRange(st.rng, 24.0f, 36.0f);
                // Approach from the opposite side of the chosen platform (clamped onto stage floor).
                float startX = targetX - outward * horizSpan;
                if (startX < stageLo || startX > stageHi)
                {
                    startX = math::clampf(targetX + outward * horizSpan, stageLo, stageHi);
                }
                act.warpX = math::clampf(startX, stageLo, stageHi);
                act.warpY = b.floorY;
                act.warpLr = (targetX >= act.warpX) ? 1.0f : -1.0f;
                act.warpAirborne = 0u;
                act.spendDoubleJump = 0u;
                act.targetX = targetX;
                act.targetY = targetY;
            }
            else
            {
                // Degenerate platform list fallback -> Stage Cross-Up geometry.
                const float startX = rightSide
                                         ? math::clampf(b.leftX + charDrillRandRange(st.rng, 14.0f, 26.0f), stageLo, stageHi)
                                         : math::clampf(b.rightX - charDrillRandRange(st.rng, 14.0f, 26.0f), stageLo, stageHi);
                const float dir = rightSide ? 1.0f : -1.0f;
                const float span = charDrillRandRange(st.rng, 34.0f, 46.0f);
                act.warpX = startX;
                act.warpY = b.floorY + charDrillRandRange(st.rng, 14.0f, 24.0f);
                act.warpLr = dir;
                act.warpAirborne = 1u;
                act.spendDoubleJump = 0u;
                act.targetX = math::clampf(startX + dir * span, stageLo, stageHi);
                act.targetY = b.floorY;
            }
        }
        else
        {
            // Stage Cross-Up (also Platform QAC fallback on flat stages like FD):
            // Spawn in low air angled toward a randomized stage-floor target 34..46u away.
            const float dir = rightSide ? 1.0f : -1.0f;
            const float startX = rightSide
                                     ? math::clampf(b.leftX + charDrillRandRange(st.rng, 14.0f, 28.0f), stageLo, stageHi)
                                     : math::clampf(b.rightX - charDrillRandRange(st.rng, 14.0f, 28.0f), stageLo, stageHi);
            const float span = charDrillRandRange(st.rng, 34.0f, 46.0f);
            act.warpX = startX;
            act.warpY = b.floorY + charDrillRandRange(st.rng, 14.0f, 24.0f);
            act.warpLr = dir;
            act.warpAirborne = 1u;
            act.spendDoubleJump = 0u;
            act.targetX = math::clampf(startX + dir * span, stageLo, stageHi);
            act.targetY = b.floorY;
        }

        st.targetX = act.targetX;
        st.targetY = act.targetY;
        act.activeSetup = st.activeSetup;
        act.requestWarp = 1u;
        act.requestSuppressMask = kCdBtnAllAction;

        // Show active setup cue on Panel B immediately when a rep starts while preserving last timing.
        char cueVal[kCharPanelValueBuf];
        char lastVal[kCharPanelValueBuf];
        char streakVal[kCharPanelValueBuf];
        snprintf(cueVal, sizeof(cueVal), "%s", pikaQacSetupName(st.activeSetup));
        if (st.panelB.valid != 0u && st.lastOutcome != kPikaOutNone)
        {
            charDrillCopyStr(lastVal, static_cast<int>(sizeof(lastVal)), st.panelB.value[1]);
        }
        else
        {
            snprintf(lastVal, sizeof(lastVal), "7f QAC Window");
        }
        charDrillFormatStreak(st.streak, st.bestStreak, streakVal, static_cast<int>(sizeof(streakVal)));
        charDrillPanelSetRow(st.panelB, 0, "Setup", cueVal, kCharGradeGold);
        charDrillPanelSetRow(st.panelB, 1, (st.lastOutcome != kPikaOutNone) ? "Last" : "Window",
                             lastVal, kCharGradeNeutral);
        charDrillPanelSetRow(st.panelB, 2, "Streak", streakVal,
                             st.streak > 0u ? static_cast<u8>(kCharGradeEmerald)
                                            : static_cast<u8>(kCharGradeNeutral));
        charDrillPanelCommit(st.panelB);

        st.phase = kRepSetup;
        st.phaseTimer = static_cast<u8>(kCharSetupSettleFrames);
    }

    static inline void pikaQacCommit(PikaQacState& st, const PikaQacConfig& cfg, u8 outcome,
                                     u8 cancelFrame, PikaQacAction& act)
    {
        const bool pass = pikaQacOutcomeIsPass(outcome);
        st.lastOutcome = outcome;
        st.lastCancelFrame = cancelFrame;
        st.pendingJump = 0u;
        st.pendingJumpTimer = 0u;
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
        pikaQacFormatPanelB(st, cfg);
        st.phase = kRepResult;
        st.phaseTimer = static_cast<u8>(kCharResultBeatFrames);
    }

    // Steps one live gameplay frame of Pikachu's Quick Attack Cancel & 2-Zip FSM.
    // Returns true on the exact frame a rep outcome commits.
    static inline bool pikaQacStep(PikaQacState& st, const PikaQacConfig& rawCfg,
                                   const StageGeometry& geom, const PikaQacInput& in,
                                   PikaQacAction& act)
    {
        memset(&act, 0, sizeof(act));
        PikaQacConfig cfg;
        pikaQacSanitize(rawCfg, cfg);
        act.activeSetup = st.activeSetup;
        act.targetX = st.targetX;
        act.targetY = st.targetY;

        charDrillPanelTick(st.panelB);

        if (!pikaQacIsEligibleFt(in.ftKind))
        {
            return false;
        }

        if (in.manualReset != 0u)
        {
            pikaQacPrepareSetup(st, cfg, geom, act);
            return false;
        }

        if (st.phase == kRepIdle)
        {
            pikaQacPrepareSetup(st, cfg, geom, act);
            return false;
        }

        if (st.phase == kRepSetup)
        {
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
                    st.sawUpB = 0u;
                    st.inQacEnd = 0u;
                    st.sawQacBit = 0u;
                    st.maxZips = 0u;
                    st.qacEndFrames = 0u;
                    st.pendingJump = 0u;
                    st.pendingJumpTimer = 0u;
                    st.helplessFrames = 0u;
                }
            }
            return false;
        }

        if (st.phase == kRepReset)
        {
            if (st.phaseTimer > 0u)
            {
                st.phaseTimer--;
            }
            if (st.phaseTimer == 0u)
            {
                pikaQacPrepareSetup(st, cfg, geom, act);
            }
            return false;
        }

        // kRepActive
        if (charDrillIsDeadOrOut(in.status, in.outOfPlay))
        {
            pikaQacCommit(st, cfg, kPikaOutSd, 0u, act);
            return true;
        }

        // Handle post-QAC jump grace (allows QAC -> Jump -> Aerial / Wavedash within 8f).
        if (st.pendingJump != 0u)
        {
            if (cfg.goal == kPikaGoalAerial && pikaQacHasAerialCancel(in.status, in.events, in.eventCount))
            {
                pikaQacCommit(st, cfg, kPikaOutQacAerial, st.lastCancelFrame, act);
                return true;
            }
            if (cfg.goal == kPikaGoalWavedash && pikaQacHasWavedashCancel(in.status, in.events, in.eventCount))
            {
                pikaQacCommit(st, cfg, kPikaOutQacWavedash, st.lastCancelFrame, act);
                return true;
            }
            if (st.pendingJumpTimer > 0u)
            {
                st.pendingJumpTimer--;
            }
            if (st.pendingJumpTimer == 0u)
            {
                pikaQacCommit(st, cfg, kPikaOutWrongCancel, st.lastCancelFrame, act);
                return true;
            }
            return false;
        }

        const bool inStart = (in.status == kPikaStSpecialHi)
                             || charDrillHasEvent(in.events, in.eventCount, kPikaStSpecialHi);
        const bool inWarp = (in.status == kPikaStWarp)
                            || charDrillHasEvent(in.events, in.eventCount, kPikaStWarp);
        const bool inEnd = (in.status == kPikaStEnd);
        const bool sawEndEv = charDrillHasEvent(in.events, in.eventCount, kPikaStEnd);

        if (inStart || inWarp || inEnd || sawEndEv)
        {
            st.sawUpB = 1u;
            st.helplessFrames = 0u;
        }

        if (inWarp)
        {
            // During 0x117, RA-Basic[0] == 0 for Zip 1, >= 1 for Zip 2.
            u8 z = (in.raBasic0 >= 1) ? 2u : 1u;
            if (z > st.maxZips)
            {
                st.maxZips = z;
            }
        }
        if (inEnd || sawEndEv)
        {
            if (in.raBasic0 >= 2 && st.maxZips < 2u)
            {
                st.maxZips = 2u;
            }
            else if (in.raBasic0 >= 1 && st.maxZips < 1u)
            {
                st.maxZips = 1u;
            }
        }

        // Ledge grab during or right after Quick Attack (2-Zip Ledge or recovery).
        if (st.sawUpB != 0u && pikaQacHasLedgeGrab(in.status, in.events, in.eventCount))
        {
            const u8 out = (st.maxZips >= 2u) ? static_cast<u8>(kPikaOutTwoZipLedge)
                                              : static_cast<u8>(kPikaOutOneZipLedge);
            pikaQacCommit(st, cfg, out, 0u, act);
            return true;
        }

        // Track frames inside 0x118 QuickAttackEnd and live RA-Bit[28] QAC flag.
        if (inEnd)
        {
            if (st.inQacEnd == 0u)
            {
                st.inQacEnd = 1u;
                st.qacEndFrames = 1u;
                st.sawQacBit = (in.raBit28 != 0u) ? 1u : 0u;
            }
            else
            {
                if (st.qacEndFrames < 250u)
                {
                    st.qacEndFrames++;
                }
                if (in.raBit28 != 0u)
                {
                    st.sawQacBit = 1u;
                }
            }
            return false;
        }

        // Same-frame pass-through of 0x118 -> cancel (1-frame QAC input on entry!).
        if (st.inQacEnd == 0u && sawEndEv)
        {
            st.inQacEnd = 1u;
            st.qacEndFrames = 1u;
            if (in.raBit28 != 0u || st.maxZips <= 1u)
            {
                st.sawQacBit = 1u;
            }
        }

        // Exited 0x118 QuickAttackEnd: classify QAC cancel vs 2-zip edge-cancel vs miss.
        if (st.inQacEnd != 0u)
        {
            const u8 cf = (st.qacEndFrames > 0u && st.qacEndFrames <= kPikaQacWindowFrames)
                              ? st.qacEndFrames
                              : (st.qacEndFrames == 0u ? 1u : st.qacEndFrames);
            const bool isQac = (st.sawQacBit != 0u);
            const bool isFallSpecial = (in.status == game::kStatusFallSpecial
                                        || in.status == game::kStatusLandingFallSpecial
                                        || charDrillHasEvent(in.events, in.eventCount, game::kStatusFallSpecial)
                                        || charDrillHasEvent(in.events, in.eventCount, game::kStatusLandingFallSpecial));
            st.inQacEnd = 0u;

            if (isQac)
            {
                if (isFallSpecial)
                {
                    pikaQacCommit(st, cfg, kPikaOutMissedQac, 0u, act);
                    return true;
                }
                if (cf <= kPikaQacWindowFrames + 1u)
                {
                    const u8 clampedCf = cf <= kPikaQacWindowFrames
                                             ? cf
                                             : static_cast<u8>(kPikaQacWindowFrames);
                    const bool isAerial = pikaQacHasAerialCancel(in.status, in.events, in.eventCount);
                    const bool isWavedash = pikaQacHasWavedashCancel(in.status, in.events, in.eventCount);
                    const bool isJump = pikaQacHasJumpCancel(in.status, in.events, in.eventCount);
                    const bool isSpecial = pikaQacHasSpecialCancel(in.status, in.events, in.eventCount);

                    if (isAerial)
                    {
                        const u8 out = (cfg.goal == kPikaGoalWavedash)
                                           ? static_cast<u8>(kPikaOutWrongCancel)
                                           : static_cast<u8>(kPikaOutQacAerial);
                        pikaQacCommit(st, cfg, out, clampedCf, act);
                        return true;
                    }
                    if (isWavedash)
                    {
                        const u8 out = (cfg.goal == kPikaGoalAerial)
                                           ? static_cast<u8>(kPikaOutWrongCancel)
                                           : static_cast<u8>(kPikaOutQacWavedash);
                        pikaQacCommit(st, cfg, out, clampedCf, act);
                        return true;
                    }
                    if (isJump)
                    {
                        if (cfg.goal == kPikaGoalAny)
                        {
                            pikaQacCommit(st, cfg, kPikaOutQacJump, clampedCf, act);
                            return true;
                        }
                        // Allow brief grace for QAC -> Jump -> Aerial/Wavedash.
                        st.pendingJump = 1u;
                        st.pendingJumpTimer = static_cast<u8>(kPikaJumpGraceFrames);
                        st.lastCancelFrame = clampedCf;
                        return false;
                    }
                    if (isSpecial)
                    {
                        const u8 out = (cfg.goal == kPikaGoalAny)
                                           ? static_cast<u8>(kPikaOutQacSpecial)
                                           : static_cast<u8>(kPikaOutWrongCancel);
                        pikaQacCommit(st, cfg, out, clampedCf, act);
                        return true;
                    }
                }
                // Exited 0x118 grounded or after window without a real cancel.
                pikaQacCommit(st, cfg, kPikaOutMissedQac, 0u, act);
                return true;
            }

            // Non-QAC exit from 0x118 (e.g. 2-Zip grounded edge-cancel into actionable 0x0E Fall).
            if (in.status == game::kStatusFall && in.airborne != 0u)
            {
                pikaQacCommit(st, cfg, kPikaOutTwoZipEdge, 0u, act);
                return true;
            }
            if (isFallSpecial)
            {
                // Give a short grace window in case Pikachu grabs ledge right after 0x118 -> 0x10.
                st.helplessFrames = 1u;
                return false;
            }
            pikaQacCommit(st, cfg, kPikaOutNoQac, 0u, act);
            return true;
        }

        // Helpless freefall (0x10) or special landing lag (0x19) after Quick Attack.
        if (st.sawUpB != 0u)
        {
            if (in.status == game::kStatusLandingFallSpecial)
            {
                pikaQacCommit(st, cfg, st.sawQacBit != 0u ? static_cast<u8>(kPikaOutMissedQac)
                                                          : static_cast<u8>(kPikaOutHelpless),
                              0u, act);
                return true;
            }
            if (in.status == game::kStatusFallSpecial)
            {
                st.helplessFrames++;
                if (st.helplessFrames >= kPikaHelplessFailFrames)
                {
                    pikaQacCommit(st, cfg, kPikaOutHelpless, 0u, act);
                    return true;
                }
            }
            else if (st.helplessFrames > 0u)
            {
                st.helplessFrames = 0u;
            }
        }

        return false;
    }
}
}
