#pragma once

#include <cstdio>
#include <string.h>
#include <types.h>

#include "extra/char_drill_common_core.h"

// Pure C++03 core engines for BOTH wall-recovery drills (Engine E1):
//  (a) Mario    (0x00) - Up-B Wall Jump Recovery
//  (b) Knuckles (0x2D) - Wall Climb Recovery
//
// Verified Project+ 3.2.1b FitMario.pac, FitKnuckles.pac & ft_knuckles.rel facts:
//  - Mario (0x00):
//      Up-B 0x114 (Sub 0x1D2/0x1D3, 38f) allows 0x67 (kStatusWallJump, NOT 0x4E)
//      strictly during Frames 16..20 (animFrame 16..19) when LA-Bit[117]
//      (0x12000075) was set on 0x114 f0 (wall contact && !LA-Bit[113]).
//      Once-per-airtime latch: LA-Bit[113] (0x12000071), set on 0x67 after
//      0x114 and cleared ONLY on grounded Wait1 / CapturePulledHi (NOT ledge).
//  - Knuckles (0x2D):
//      Glide = 0x113 (RA-Basic[2] phase 0..4, RA-Basic[3] = 50f fuel,
//      LA-Basic[89] = once-per-airtime glide latch).
//      Wall Cling & Climb = ALL inside 0x117 (RA-Basic[2] sub-state 7=Wait,
//      0/1=Up, 4/5=Down; RA-Basic[5] = stamina counter forcing 0x0E Fall at
//      >= 180f [3.0s]; LA-Bit[70] (0x12000046) = once-per-airtime cling latch).
//      Exits from 0x117: 0x67 Wall Jump, 0x6A Detach, 0x73 Cliff Catch Move,
//      or 0x33 Aerials.
namespace tm {
namespace extra {
    // =========================================================================
    // (a) Mario (0x00) - Up-B Wall Jump Recovery (Engine E1)
    // =========================================================================

    enum MarioWallJumpConst {
        kMarioFtKind = kCdFtMario,                // 0x00
        kMarioStSpecialHi = game::kStatusSpecialHi, // 0x114
        kMarioStWallJump = game::kStatusWallJump, // 0x67 (NOT 0x4E)

        kMarioSubUpBGnd = 0x1D2,
        kMarioSubUpBAir = 0x1D3,

        kMarioVarAirSpentBit = 0x12000071,        // LA-Bit[113]: once-per-airtime latch
        kMarioVarWallArmBit = 0x12000075,         // LA-Bit[117]: set on 0x114 f0 wall contact

        kMarioWjWinStartF = 16,                   // Frames 16..20 (animFrame 16..19)
        kMarioWjWinEndF = 20,
        kMarioUpBTotalF = 38
    };

    enum MarioDepthMode {
        kMarioDepthMid = 0,
        kMarioDepthDeep = 1,
        kMarioDepthRandom = 2,
        kMarioDepthCount = 3
    };

    enum MarioWallJumpOutcome {
        kMarioOutNone = 0,
        kMarioOutUpbWjRecover = 1,   // Up-B 0x114 -> f16..20 0x67 Wall Jump + recovered (PASS)
        kMarioOutNormalRecover = 2,  // Recovered without Up-B Wall Jump (PASS)
        kMarioOutBit113Locked = 3,   // LA-Bit[113] already spent -> SD (FAIL)
        kMarioOutNoWallContact = 4,  // LA-Bit[117] never armed on 0x114 f0 -> SD (FAIL)
        kMarioOutMissedWindow = 5,   // Armed 0x114 but missed f16..20 0x67 window -> SD (FAIL)
        kMarioOutSd = 6              // Blast-zone KO / SD (FAIL)
    };

    struct MarioWallJumpConfig {
        u8 depth;      // MarioDepthMode
        u8 doubleJump; // CharDrillDjChoice
        u8 side;       // CharDrillSideChoice
        u8 autoReset;  // 0 = Manual, 1 = Auto
    };

    struct MarioWallJumpInput {
        s32 frame;
        int ftKind;
        s16 status;
        s16 motionKind;
        s16 hitstun;
        u8 airborne;
        u8 outOfPlay;
        u8 manualReset;
        u8 laBit113;   // live LA-Bit[113] once-per-airtime spent flag
        u8 laBit117;   // live LA-Bit[117] wall-contact window armed flag
        u8 eventCount;
        u8 pad[2];
        float x;
        float y;
        float animFrame; // optional live animation frame (0 if unavailable)
        CharDrillStatusEvent events[kCharMaxEvents];
    };

    struct MarioWallJumpAction {
        u8 requestWarp;
        u8 spendDoubleJump;
        u8 clearLaBit113; // clear once-per-airtime flag on fresh rep setup
        u8 stageLacksWall;
        u8 sfxCue;        // CharDrillSfxCue
        u8 pad[3];
        u32 requestSuppressMask;
        float warpX;
        float warpY;
        float warpLr;
    };

    struct MarioWallJumpState {
        u8 phase;           // CharDrillRepPhase
        u8 phaseTimer;
        u8 activeSide;
        u8 sawOffstage;
        u8 inUpB;
        u8 sawUpB;
        u8 upBFrame;        // 1-indexed frame counter inside 0x114
        u8 sawWindowArmed;  // LA-Bit[117] == 1 during 0x114
        u8 sawSpentLockout; // LA-Bit[113] == 1 upon entering 0x114
        u8 sawUpbWallJump;  // 0x114 -> 0x67 inside f16..20 window
        u8 lastWjFrame;     // frame inside 0x114 when 0x67 triggered
        u8 lastOutcome;     // MarioWallJumpOutcome
        u16 streak;
        u16 bestStreak;
        u32 attempts;
        u32 hits;
        u32 totalUpbWallJumps;
        u32 rng;
        CharDrillPanelB panelB;
    };

    static inline bool marioInWallJumpWindow(u8 upBFrame)
    {
        return upBFrame >= static_cast<u8>(kMarioWjWinStartF)
               && upBFrame <= static_cast<u8>(kMarioWjWinEndF);
    }

    static inline void marioWallJumpDefaults(MarioWallJumpConfig& cfg)
    {
        cfg.depth = kMarioDepthMid;
        cfg.doubleJump = kCharDjNo;
        cfg.side = kCharSideRandom;
        cfg.autoReset = 1u;
    }

    static inline void marioWallJumpSanitize(const MarioWallJumpConfig& raw, MarioWallJumpConfig& out)
    {
        out.depth = raw.depth < kMarioDepthCount ? raw.depth : static_cast<u8>(kMarioDepthMid);
        out.doubleJump = raw.doubleJump < kCharDjCount ? raw.doubleJump : static_cast<u8>(kCharDjNo);
        out.side = raw.side < kCharSideCount ? raw.side : static_cast<u8>(kCharSideRandom);
        out.autoReset = raw.autoReset != 0u ? 1u : 0u;
    }

    static inline void marioWallJumpReset(MarioWallJumpState& st, u32 seed = 0x4D415257u)
    {
        memset(&st, 0, sizeof(st));
        st.phase = kRepIdle;
        st.rng = seed != 0u ? seed : 0x4D415257u;
    }

    static inline void marioWallJumpFormatPanelB(MarioWallJumpState& st)
    {
        char val0[kCharPanelValueBuf];
        char val1[kCharPanelValueBuf];
        char val2[kCharPanelValueBuf];
        u8 g0 = kCharGradeNeutral;
        u8 g1 = kCharGradeNeutral;
        u8 g2 = st.streak > 0u ? static_cast<u8>(kCharGradeEmerald) : static_cast<u8>(kCharGradeNeutral);

        switch (st.lastOutcome)
        {
        case kMarioOutUpbWjRecover:
            snprintf(val0, sizeof(val0), "Wall Jump!");
            g0 = kCharGradeEmerald;
            break;
        case kMarioOutNormalRecover:
            snprintf(val0, sizeof(val0), "Recovered");
            g0 = kCharGradeGold;
            break;
        case kMarioOutBit113Locked:
            snprintf(val0, sizeof(val0), "Air Locked");
            g0 = kCharGradeRed;
            break;
        case kMarioOutNoWallContact:
            snprintf(val0, sizeof(val0), "No Wall");
            g0 = kCharGradeRed;
            break;
        case kMarioOutMissedWindow:
            snprintf(val0, sizeof(val0), "Missed");
            g0 = kCharGradeRed;
            break;
        case kMarioOutSd:
            snprintf(val0, sizeof(val0), "SD");
            g0 = kCharGradeRed;
            break;
        default:
            snprintf(val0, sizeof(val0), "Ready");
            break;
        }

        if (st.sawUpbWallJump != 0u)
        {
            const int wf = math::clampi(static_cast<int>(st.lastWjFrame), kMarioWjWinStartF, kMarioWjWinEndF);
            snprintf(val1, sizeof(val1), "f%d (16-20)", wf);
            g1 = kCharGradeEmerald;
        }
        else if (st.sawSpentLockout != 0u)
        {
            snprintf(val1, sizeof(val1), "Used Once");
            g1 = kCharGradeRed;
        }
        else if (st.sawUpB != 0u && st.sawWindowArmed == 0u)
        {
            snprintf(val1, sizeof(val1), "Need Wall");
            g1 = kCharGradeRed;
        }
        else if (st.sawUpB != 0u)
        {
            snprintf(val1, sizeof(val1), "Need f16-20");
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

        charDrillPanelSetRow(st.panelB, 0, "Wall Jump", val0, g0);
        charDrillPanelSetRow(st.panelB, 1, "Window", val1, g1);
        charDrillPanelSetRow(st.panelB, 2, "Streak", val2, g2);
        charDrillPanelCommit(st.panelB);
    }

    static inline void marioPrepareSetup(MarioWallJumpState& st, const MarioWallJumpConfig& cfg,
                                         const StageGeometry& geom, MarioWallJumpAction& act)
    {
        CharDrillStageBounds b;
        charDrillStageBounds(geom, b);

        st.activeSide = charDrillResolveSide(cfg.side, st.rng);
        // Prefer a walled side if only one side has a wall and Random was selected.
        if (cfg.side == kCharSideRandom && b.hasWall[0] != b.hasWall[1])
        {
            st.activeSide = b.hasWall[1] != 0u ? static_cast<u8>(kCharSideRight) : static_cast<u8>(kCharSideLeft);
        }
        const u8 depth = (cfg.depth == kMarioDepthRandom)
                             ? static_cast<u8>(charDrillRandU32(st.rng, 2u))
                             : cfg.depth;

        st.sawOffstage = 0u;
        st.inUpB = 0u;
        st.sawUpB = 0u;
        st.upBFrame = 0u;
        st.sawWindowArmed = 0u;
        st.sawSpentLockout = 0u;
        st.sawUpbWallJump = 0u;
        st.lastWjFrame = 0u;

        const bool rightSide = (st.activeSide == kCharSideRight);
        const int ws = rightSide ? 1 : 0;
        const float outward = rightSide ? 1.0f : -1.0f;
        const float ledgeX = rightSide ? b.rightX : b.leftX;
        const float ledgeY = rightSide ? b.rightY : b.leftY;
        const float wallX = b.hasWall[ws] != 0u ? b.wallXAtMid[ws] : ledgeX;

        const float padX = 20.0f;
        const float padB = 26.0f;
        const float padT = 28.0f;

        const float wallBot = b.hasWall[ws] != 0u ? b.wallBottomY[ws] : (ledgeY - 46.0f);
        float loY = math::maxf(b.blastB + padB,
                               depth == kMarioDepthDeep ? math::maxf(wallBot + 4.0f, ledgeY - 52.0f)
                                                        : math::maxf(wallBot + 8.0f, ledgeY - 38.0f));
        float hiY = math::minf(b.blastT - padT, depth == kMarioDepthDeep ? (ledgeY - 32.0f) : (ledgeY - 18.0f));
        if (hiY <= loY)
        {
            loY = b.blastB + padB;
            hiY = math::maxf(loY + 4.0f, ledgeY - 10.0f);
        }

        const float spawnY = math::clampf(charDrillRandRange(st.rng, loY, hiY), b.blastB + padB, b.blastT - padT);
        float wallXAtY = wallX;
        if (b.hasWall[ws] != 0u)
        {
            float dy = ledgeY - spawnY;
            if (dy > 0.0f)
            {
                float t = dy * (1.0f / 16.0f);
                if (t > 1.75f) t = 1.75f;
                wallXAtY = ledgeX + (b.wallXAtMid[ws] - ledgeX) * t;
            }
        }
        const float spawnX = math::clampf(wallXAtY + outward * charDrillRandRange(st.rng, 8.0f, 16.0f),
                                          b.blastL + padX, b.blastR - padX);

        act.requestWarp = 1u;
        act.spendDoubleJump = charDrillResolveDj(cfg.doubleJump, st.rng) ? 0u : 1u;
        act.clearLaBit113 = 1u;
        act.stageLacksWall = b.hasWall[ws] == 0u ? 1u : 0u;
        act.warpX = spawnX;
        act.warpY = spawnY;
        act.warpLr = -outward; // face wall
        act.requestSuppressMask = kCdBtnAllAction;

        st.phase = kRepSetup;
        st.phaseTimer = static_cast<u8>(kCharSetupSettleFrames);
    }

    static inline void marioCommitOutcome(MarioWallJumpState& st, u8 outcome, MarioWallJumpAction& act)
    {
        const bool pass = (outcome == kMarioOutUpbWjRecover || outcome == kMarioOutNormalRecover);
        st.lastOutcome = outcome;
        st.attempts++;
        if (outcome == kMarioOutUpbWjRecover)
        {
            st.totalUpbWallJumps++;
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
        marioWallJumpFormatPanelB(st);
        st.phase = kRepResult;
        st.phaseTimer = static_cast<u8>(kCharResultBeatFrames);
    }

    // Steps one live gameplay frame of Mario's Up-B Wall Jump Recovery FSM.
    static inline bool marioWallJumpStep(MarioWallJumpState& st, const MarioWallJumpConfig& rawCfg,
                                         const StageGeometry& geom, const MarioWallJumpInput& in,
                                         MarioWallJumpAction& act)
    {
        memset(&act, 0, sizeof(act));
        MarioWallJumpConfig cfg;
        marioWallJumpSanitize(rawCfg, cfg);

        charDrillPanelTick(st.panelB);

        if (in.ftKind != kMarioFtKind)
        {
            return false;
        }

        if (in.manualReset != 0u)
        {
            marioPrepareSetup(st, cfg, geom, act);
            return false;
        }

        if (st.phase == kRepIdle)
        {
            marioPrepareSetup(st, cfg, geom, act);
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
                    st.inUpB = 0u;
                    st.sawUpB = 0u;
                    st.upBFrame = 0u;
                    st.sawWindowArmed = 0u;
                    st.sawSpentLockout = 0u;
                    st.sawUpbWallJump = 0u;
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
                marioPrepareSetup(st, cfg, geom, act);
            }
            return false;
        }

        // kRepActive
        const bool died = charDrillIsDeadOrOut(in.status, in.outOfPlay)
                          || charDrillHasEvent(in.events, in.eventCount, game::kStatusDead);
        if (died)
        {
            u8 outcome = kMarioOutSd;
            if (st.sawSpentLockout != 0u)
            {
                outcome = kMarioOutBit113Locked;
            }
            else if (st.sawUpB != 0u && st.sawWindowArmed == 0u)
            {
                outcome = kMarioOutNoWallContact;
            }
            else if (st.sawUpB != 0u && st.sawUpbWallJump == 0u)
            {
                outcome = kMarioOutMissedWindow;
            }
            marioCommitOutcome(st, outcome, act);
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

        const bool evUpB = charDrillHasEvent(in.events, in.eventCount, kMarioStSpecialHi);
        const bool inUpBNow = (in.status == kMarioStSpecialHi);
        const bool inWjNow = (in.status == kMarioStWallJump)
                             || charDrillHasEvent(in.events, in.eventCount, kMarioStWallJump);

        if (inUpBNow || evUpB)
        {
            if (st.inUpB == 0u)
            {
                st.inUpB = 1u;
                st.sawUpB = 1u;
                st.upBFrame = 1u;
                if (in.laBit113 != 0u)
                {
                    st.sawSpentLockout = 1u;
                }
            }
            else if (inUpBNow && st.upBFrame < 255u)
            {
                st.upBFrame++;
            }
            if (in.laBit117 != 0u)
            {
                st.sawWindowArmed = 1u;
            }
            if (in.animFrame >= 1.0f && math::isFinitef(in.animFrame))
            {
                // Floor (never +0.5f round-up) so post-step animFrame 19.x stays 19 before next-frame +1u.
                const u8 af = static_cast<u8>(math::clampFloatToS32(in.animFrame, 1, 60));
                if (af > st.upBFrame)
                {
                    st.upBFrame = af;
                }
            }
        }

        // Verified P+ 3.2.1b Up-B Wall Jump: 0x114 -> 0x67 strictly during f16..20 when LA-Bit[117] armed.
        if (inWjNow && st.inUpB != 0u && st.sawUpbWallJump == 0u)
        {
            u8 wjF = (!inUpBNow && !evUpB && st.upBFrame < 255u)
                         ? static_cast<u8>(st.upBFrame + 1u)
                         : st.upBFrame;
            // Brawl animFrame hits 20.0 on the final f20 check before transitioning to 0x67 on the next tick.
            if (wjF == static_cast<u8>(kMarioWjWinEndF + 1u) && st.upBFrame == kMarioWjWinEndF
                && st.sawWindowArmed != 0u)
            {
                wjF = static_cast<u8>(kMarioWjWinEndF);
            }
            if (st.sawWindowArmed != 0u && marioInWallJumpWindow(wjF))
            {
                st.sawUpbWallJump = 1u;
                st.lastWjFrame = wjF;
            }
            st.inUpB = 0u;
        }
        else if (!inUpBNow)
        {
            st.inUpB = 0u;
        }

        const bool landedSafe = (st.sawOffstage != 0u)
                                && charDrillIsOnStageSafe(geom, in.x, in.y, in.airborne)
                                && in.hitstun <= 0 && !charDrillIsDamageStatus(in.status);
        if (grabbed || landedSafe)
        {
            const u8 out = (st.sawUpbWallJump != 0u)
                               ? static_cast<u8>(kMarioOutUpbWjRecover)
                               : static_cast<u8>(kMarioOutNormalRecover);
            marioCommitOutcome(st, out, act);
            return true;
        }

        return false;
    }

    // =========================================================================
    // (b) Knuckles (0x2D) - Wall Climb Recovery (Engine E1)
    // =========================================================================

    enum KnucklesClimbConst {
        kKnuxFtKind = kCdFtKnuckles,              // 0x2D
        kKnuxStGlide = game::kStatusSpecialS,     // 0x113 (RA-Basic[2] 0..4, RA-Basic[3] 50f)
        kKnuxStWallClimb = 0x117,                 // Cling & Climb (RA-Basic[2], RA-Basic[5] 180f)
        kKnuxStWallJump = game::kStatusWallJump,  // 0x67
        kKnuxStDetach = 0x6A,
        kKnuxStFall = game::kStatusFall,          // 0x0E (forced at stamina >= 180f)

        kKnuxVarSubState = 0x20000002,            // RA-Basic[2]: glide 0..4 / climb 7=Wait, 0/1=Up, 4/5=Down
        kKnuxVarGlideFuel = 0x20000003,           // RA-Basic[3]: 50f fuel
        kKnuxVarStamina = 0x20000005,             // RA-Basic[5]: 180f ceiling -> 0x0E Fall
        kKnuxVarGlideLatch = 0x10000059,          // LA-Basic[89]: once-per-airtime glide latch
        kKnuxVarClingLatch = 0x12000046,          // LA-Bit[70]: once-per-airtime cling latch

        kKnuxGlideFuelMaxF = 50,
        kKnuxStaminaMaxF = 180,                   // 3.0s at 60 fps
        kKnuxStaminaWarnF = 140
    };

    enum KnucklesSpawnMode {
        kKnuxSpawnGlideWall = 0, // Far offstage -> Glide 0x113 -> Wall Cling 0x117
        kKnuxSpawnDeepWall = 1,  // Deep beside wall -> Cling/Climb stamina management
        kKnuxSpawnRandom = 2,
        kKnuxSpawnCount = 3
    };

    enum KnucklesExitKind {
        kKnuxExitNone = 0,
        kKnuxExitWallJump = 1,    // 0x67
        kKnuxExitLedge = 2,       // 0x73..0x75
        kKnuxExitDetach = 3,      // 0x6A
        kKnuxExitAerial = 4,      // 0x33
        kKnuxExitStaminaFall = 5  // 0x0E at >= 180f
    };

    enum KnucklesClimbOutcome {
        kKnuxOutNone = 0,
        kKnuxOutGlideClimbRecover = 1, // Glide 0x113 -> Wall Climb 0x117 -> clean recovery (PASS)
        kKnuxOutClimbRecover = 2,      // Wall Climb 0x117 -> clean recovery (PASS)
        kKnuxOutPlainRecover = 3,      // Recovered without wall climb (or after stamina drop) (PASS)
        kKnuxOutStaminaDrop = 4,       // Exceeded 180f climb stamina -> forced 0x0E Fall -> SD (FAIL)
        kKnuxOutSd = 5                 // Blast-zone KO / SD (FAIL)
    };

    struct KnucklesClimbConfig {
        u8 spawnMode;  // KnucklesSpawnMode
        u8 doubleJump; // CharDrillDjChoice
        u8 side;       // CharDrillSideChoice
        u8 autoReset;  // 0 = Manual, 1 = Auto
    };

    struct KnucklesClimbInput {
        s32 frame;
        int ftKind;
        s16 status;
        s16 hitstun;
        u8 airborne;
        u8 outOfPlay;
        u8 manualReset;
        u8 laBit70;   // live LA-Bit[70] once-per-airtime cling latch
        s32 laBasic89; // live LA-Basic[89] once-per-airtime glide latch
        s32 raBasic2;  // glide phase 0..4 or climb sub-state (7=Wait, 0/1=Up, 4/5=Down)
        s32 raBasic3;  // glide fuel (50f)
        s32 raBasic5;  // climb stamina counter (0..180f)
        u8 eventCount;
        u8 pad[3];
        float x;
        float y;
        CharDrillStatusEvent events[kCharMaxEvents];
    };

    struct KnucklesClimbAction {
        u8 requestWarp;
        u8 spendDoubleJump;
        u8 clearLatches;   // clear LA-Basic[89] & LA-Bit[70] on fresh rep setup
        u8 stageLacksWall;
        u8 staminaWarn;    // 1 when in 0x117 and stamina >= 140f
        u8 sfxCue;         // CharDrillSfxCue
        u8 pad[2];
        u32 requestSuppressMask;
        float warpX;
        float warpY;
        float warpLr;
    };

    struct KnucklesClimbState {
        u8 phase;          // CharDrillRepPhase
        u8 phaseTimer;
        u8 activeSide;
        u8 sawOffstage;
        u8 sawGlide;
        u8 inClimb;
        u8 sawCling;
        u8 sawClimbUp;
        u8 sawClimbDown;
        u8 sawStaminaDrop;
        u8 exitKind;       // KnucklesExitKind
        u8 lastOutcome;    // KnucklesClimbOutcome
        u16 glideFrames;
        u16 climbFrames;
        u16 peakStamina;
        u16 streak;
        u16 bestStreak;
        u32 attempts;
        u32 hits;
        u32 totalClimbs;
        u32 totalStaminaDrops;
        u32 rng;
        CharDrillPanelB panelB;
    };

    static inline bool knucklesIsClimbUpState(s32 raBasic2)
    {
        return raBasic2 == 0 || raBasic2 == 1;
    }

    static inline bool knucklesIsClimbDownState(s32 raBasic2)
    {
        return raBasic2 == 4 || raBasic2 == 5;
    }

    static inline void knucklesClimbDefaults(KnucklesClimbConfig& cfg)
    {
        cfg.spawnMode = kKnuxSpawnGlideWall;
        cfg.doubleJump = kCharDjNo;
        cfg.side = kCharSideRandom;
        cfg.autoReset = 1u;
    }

    static inline void knucklesClimbSanitize(const KnucklesClimbConfig& raw, KnucklesClimbConfig& out)
    {
        out.spawnMode = raw.spawnMode < kKnuxSpawnCount
                            ? raw.spawnMode
                            : static_cast<u8>(kKnuxSpawnGlideWall);
        out.doubleJump = raw.doubleJump < kCharDjCount ? raw.doubleJump : static_cast<u8>(kCharDjNo);
        out.side = raw.side < kCharSideCount ? raw.side : static_cast<u8>(kCharSideRandom);
        out.autoReset = raw.autoReset != 0u ? 1u : 0u;
    }

    static inline void knucklesClimbReset(KnucklesClimbState& st, u32 seed = 0x4B4E5558u)
    {
        memset(&st, 0, sizeof(st));
        st.phase = kRepIdle;
        st.rng = seed != 0u ? seed : 0x4B4E5558u;
    }

    static inline void knucklesClimbFormatPanelB(KnucklesClimbState& st)
    {
        char val0[kCharPanelValueBuf];
        char val1[kCharPanelValueBuf];
        char val2[kCharPanelValueBuf];
        u8 g0 = kCharGradeNeutral;
        u8 g1 = kCharGradeNeutral;
        u8 g2 = st.streak > 0u ? static_cast<u8>(kCharGradeEmerald) : static_cast<u8>(kCharGradeNeutral);

        switch (st.lastOutcome)
        {
        case kKnuxOutGlideClimbRecover:
            snprintf(val0, sizeof(val0), "Glide Climb");
            g0 = kCharGradeEmerald;
            break;
        case kKnuxOutClimbRecover:
            snprintf(val0, sizeof(val0), "Wall Climb!");
            g0 = kCharGradeEmerald;
            break;
        case kKnuxOutPlainRecover:
            snprintf(val0, sizeof(val0), "Recovered");
            g0 = kCharGradeGold;
            break;
        case kKnuxOutStaminaDrop:
            snprintf(val0, sizeof(val0), "Ran Out!");
            g0 = kCharGradeRed;
            break;
        case kKnuxOutSd:
            snprintf(val0, sizeof(val0), "SD");
            g0 = kCharGradeRed;
            break;
        default:
            snprintf(val0, sizeof(val0), "Ready");
            break;
        }

        if (st.sawCling != 0u)
        {
            const unsigned stam = st.peakStamina > 999u ? 999u : static_cast<unsigned>(st.peakStamina);
            snprintf(val1, sizeof(val1), "%u/180f", stam);
            if (st.peakStamina >= kKnuxStaminaMaxF)
            {
                g1 = kCharGradeRed;
            }
            else if (st.peakStamina >= kKnuxStaminaWarnF)
            {
                g1 = kCharGradeGold;
            }
            else
            {
                g1 = kCharGradeEmerald;
            }
        }
        else if (st.sawGlide != 0u)
        {
            const unsigned gf = st.glideFrames > 99u ? 99u : static_cast<unsigned>(st.glideFrames);
            snprintf(val1, sizeof(val1), "Glide %uf", gf);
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

        charDrillPanelSetRow(st.panelB, 0, "Climb", val0, g0);
        charDrillPanelSetRow(st.panelB, 1, "Stamina", val1, g1);
        charDrillPanelSetRow(st.panelB, 2, "Streak", val2, g2);
        charDrillPanelCommit(st.panelB);
    }

    static inline void knucklesPrepareSetup(KnucklesClimbState& st, const KnucklesClimbConfig& cfg,
                                            const StageGeometry& geom, KnucklesClimbAction& act)
    {
        CharDrillStageBounds b;
        charDrillStageBounds(geom, b);

        st.activeSide = charDrillResolveSide(cfg.side, st.rng);
        if (cfg.side == kCharSideRandom && b.hasWall[0] != b.hasWall[1])
        {
            st.activeSide = b.hasWall[1] != 0u ? static_cast<u8>(kCharSideRight) : static_cast<u8>(kCharSideLeft);
        }
        const u8 mode = (cfg.spawnMode == kKnuxSpawnRandom)
                            ? static_cast<u8>(charDrillRandU32(st.rng, 2u))
                            : cfg.spawnMode;

        st.sawOffstage = 0u;
        st.sawGlide = 0u;
        st.inClimb = 0u;
        st.sawCling = 0u;
        st.sawClimbUp = 0u;
        st.sawClimbDown = 0u;
        st.sawStaminaDrop = 0u;
        st.exitKind = kKnuxExitNone;
        st.glideFrames = 0u;
        st.climbFrames = 0u;
        st.peakStamina = 0u;

        const bool rightSide = (st.activeSide == kCharSideRight);
        const int ws = rightSide ? 1 : 0;
        const float outward = rightSide ? 1.0f : -1.0f;
        const float ledgeX = rightSide ? b.rightX : b.leftX;
        const float ledgeY = rightSide ? b.rightY : b.leftY;
        const float wallX = b.hasWall[ws] != 0u ? b.wallXAtMid[ws] : ledgeX;

        const float padX = 22.0f;
        const float padB = 26.0f;
        const float padT = 28.0f;

        float spawnX = wallX + outward * 36.0f;
        float spawnY = ledgeY - 20.0f;
        if (mode == kKnuxSpawnGlideWall)
        {
            const float avail = rightSide ? (b.blastR - wallX - padX) : (wallX - b.blastL - padX);
            const float hiD = math::minf(68.0f, math::maxf(avail, 22.0f));
            const float loD = math::minf(42.0f, hiD * 0.72f);
            spawnX = math::clampf(wallX + outward * charDrillRandRange(st.rng, loD, hiD),
                                  b.blastL + padX, b.blastR - padX);
            const float loY = math::maxf(b.blastB + padB, ledgeY - 22.0f);
            const float hiY = math::minf(b.blastT - padT, ledgeY + 10.0f);
            spawnY = math::clampf(charDrillRandRange(st.rng, loY, hiY), b.blastB + padB, b.blastT - padT);
        }
        else
        {
            const float wallBot = b.hasWall[ws] != 0u ? b.wallBottomY[ws] : (ledgeY - 48.0f);
            float loY = math::maxf(b.blastB + padB, math::maxf(wallBot + 4.0f, ledgeY - 48.0f));
            float hiY = math::minf(b.blastT - padT, ledgeY - 24.0f);
            if (hiY <= loY)
            {
                loY = b.blastB + padB;
                hiY = math::maxf(loY + 4.0f, ledgeY - 12.0f);
            }
            spawnX = math::clampf(wallX + outward * charDrillRandRange(st.rng, 10.0f, 18.0f),
                                  b.blastL + padX, b.blastR - padX);
            spawnY = math::clampf(charDrillRandRange(st.rng, loY, hiY), b.blastB + padB, b.blastT - padT);
        }

        act.requestWarp = 1u;
        act.spendDoubleJump = charDrillResolveDj(cfg.doubleJump, st.rng) ? 0u : 1u;
        act.clearLatches = 1u;
        act.stageLacksWall = b.hasWall[ws] == 0u ? 1u : 0u;
        act.warpX = spawnX;
        act.warpY = spawnY;
        act.warpLr = -outward; // face wall
        act.requestSuppressMask = kCdBtnAllAction;

        st.phase = kRepSetup;
        st.phaseTimer = static_cast<u8>(kCharSetupSettleFrames);
    }

    static inline void knucklesCommitOutcome(KnucklesClimbState& st, u8 outcome, KnucklesClimbAction& act)
    {
        const bool pass = (outcome == kKnuxOutGlideClimbRecover
                           || outcome == kKnuxOutClimbRecover
                           || outcome == kKnuxOutPlainRecover);
        st.lastOutcome = outcome;
        st.attempts++;
        if (outcome == kKnuxOutGlideClimbRecover || outcome == kKnuxOutClimbRecover)
        {
            st.totalClimbs++;
        }
        if (outcome == kKnuxOutStaminaDrop)
        {
            st.totalStaminaDrops++;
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
        knucklesClimbFormatPanelB(st);
        st.phase = kRepResult;
        st.phaseTimer = static_cast<u8>(kCharResultBeatFrames);
    }

    // Steps one live gameplay frame of Knuckles' Wall Climb Recovery FSM.
    static inline bool knucklesClimbStep(KnucklesClimbState& st, const KnucklesClimbConfig& rawCfg,
                                         const StageGeometry& geom, const KnucklesClimbInput& in,
                                         KnucklesClimbAction& act)
    {
        memset(&act, 0, sizeof(act));
        KnucklesClimbConfig cfg;
        knucklesClimbSanitize(rawCfg, cfg);

        charDrillPanelTick(st.panelB);

        if (in.ftKind != kKnuxFtKind)
        {
            return false;
        }

        if (in.manualReset != 0u)
        {
            knucklesPrepareSetup(st, cfg, geom, act);
            return false;
        }

        if (st.phase == kRepIdle)
        {
            knucklesPrepareSetup(st, cfg, geom, act);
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
                    st.sawGlide = 0u;
                    st.inClimb = 0u;
                    st.sawCling = 0u;
                    st.sawStaminaDrop = 0u;
                    st.sawClimbUp = 0u;
                    st.sawClimbDown = 0u;
                    st.exitKind = kKnuxExitNone;
                    st.glideFrames = 0u;
                    st.climbFrames = 0u;
                    st.peakStamina = 0u;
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
                knucklesPrepareSetup(st, cfg, geom, act);
            }
            return false;
        }

        // kRepActive
        const bool died = charDrillIsDeadOrOut(in.status, in.outOfPlay)
                          || charDrillHasEvent(in.events, in.eventCount, game::kStatusDead);
        if (died)
        {
            const u8 out = (st.sawStaminaDrop != 0u)
                               ? static_cast<u8>(kKnuxOutStaminaDrop)
                               : static_cast<u8>(kKnuxOutSd);
            knucklesCommitOutcome(st, out, act);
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

        const bool inGlide = (in.status == kKnuxStGlide)
                             || charDrillHasEvent(in.events, in.eventCount, kKnuxStGlide);
        const bool inClimbNow = (in.status == kKnuxStWallClimb);
        const bool evClimb = charDrillHasEvent(in.events, in.eventCount, kKnuxStWallClimb);

        if (inGlide)
        {
            st.sawGlide = 1u;
            if (st.glideFrames < kKnuxGlideFuelMaxF)
            {
                st.glideFrames++;
            }
        }

        if (inClimbNow || evClimb)
        {
            st.sawCling = 1u;
            st.inClimb = inClimbNow ? 1u : 0u;
            if (st.climbFrames < 999u)
            {
                st.climbFrames++;
            }
            if (knucklesIsClimbUpState(in.raBasic2))
            {
                st.sawClimbUp = 1u;
            }
            else if (knucklesIsClimbDownState(in.raBasic2))
            {
                st.sawClimbDown = 1u;
            }
            const u16 liveStam = in.raBasic5 > 0
                                     ? static_cast<u16>(math::clampi(in.raBasic5, 0, 999))
                                     : st.climbFrames;
            if (liveStam > st.peakStamina)
            {
                st.peakStamina = liveStam;
            }
            if (liveStam >= kKnuxStaminaWarnF)
            {
                act.staminaWarn = 1u;
            }
            if (liveStam >= kKnuxStaminaMaxF)
            {
                st.sawStaminaDrop = 1u;
            }
        }
        else if (st.inClimb != 0u)
        {
            // Classify exit out of 0x117 Wall Cling/Climb.
            if (in.status == kKnuxStFall
                && (st.peakStamina + 1u >= kKnuxStaminaMaxF || in.raBasic5 >= kKnuxStaminaMaxF))
            {
                if (st.peakStamina < kKnuxStaminaMaxF)
                {
                    st.peakStamina = kKnuxStaminaMaxF;
                }
                st.sawStaminaDrop = 1u;
                st.exitKind = kKnuxExitStaminaFall;
            }
            else if (in.status == kKnuxStWallJump)
            {
                st.exitKind = kKnuxExitWallJump;
            }
            else if (grabbed)
            {
                st.exitKind = kKnuxExitLedge;
            }
            else if (in.status == kKnuxStDetach)
            {
                st.exitKind = kKnuxExitDetach;
            }
            else if (in.status == game::kStatusAttackAir)
            {
                st.exitKind = kKnuxExitAerial;
            }
            st.inClimb = 0u;
        }

        const bool landedSafe = (st.sawOffstage != 0u)
                                && charDrillIsOnStageSafe(geom, in.x, in.y, in.airborne)
                                && in.hitstun <= 0 && !charDrillIsDamageStatus(in.status);
        if (grabbed || landedSafe)
        {
            u8 outcome = kKnuxOutPlainRecover;
            if (st.sawCling != 0u && st.sawStaminaDrop == 0u)
            {
                outcome = (st.sawGlide != 0u)
                              ? static_cast<u8>(kKnuxOutGlideClimbRecover)
                              : static_cast<u8>(kKnuxOutClimbRecover);
            }
            knucklesCommitOutcome(st, outcome, act);
            return true;
        }

        return false;
    }
}
}
