#pragma once

#include <cstdio>
#include <string.h>
#include <types.h>

#include "extra/char_drill_common_core.h"

// Pure C++03 core engine for Ganondorf's Dead Man's Volley Reflect drill
// (Engine E3).
// Verified Project+ 3.2.1b FitGanon.pac & FitGanonMotion.pac facts:
//  - ftKind = 0x14 (Ganondorf, weight 109).
//  - Ground 0x112 (SpecialN) chains Frame 1 -> 0x117 (Sub 0x1CF ground / 0x1D0 air).
//  - Air 0x112 is Dead Man's Float (Sub 0x1CE, 80f CHR0, LA-Basic[98] gravity
//    ramp at 16/26/36), chaining to 0x117 on B press (0 < IC[0] < 60).
//  - Reflect Bubble (0x117): Active Frames 3..20 (18 real frames; FSM 1.7 at
//    t=17), 1.0x dmg, 1.5x speed, 50% max, frontOnly=false. Cape hitbox f13..16,
//    IASA f36, total 43f.
//  - RA-Bit[10] does NOT fire for 0x117 (Guard-only); reflection is detected
//    via live projectile team ownership flip or vx sign reversal during 0x117
//    f3..20 (plus optional m_collisionReflectorModule + 0x51 cross-check).
namespace tm {
namespace extra {
    enum GanonReflectConst {
        kGanonFtKind = kCdFtGanondorf,      // 0x14
        kGanonWeight = 109,
        kGanonStSpecialN = game::kStatusSpecialN, // 0x112 (Ground start / Air Float)
        kGanonStVolley = 0x117,                   // Dead Man's Volley cape reflect

        kGanonSubFloat = 0x1CE,
        kGanonSubVolleyGnd = 0x1CF,
        kGanonSubVolleyAir = 0x1D0,

        kGanonReflectStartF = 3,  // First active reflect bubble frame in 0x117
        kGanonReflectEndF = 20,   // Last active reflect bubble frame in 0x117
        kGanonCapeHitStartF = 13,
        kGanonCapeHitEndF = 16,
        kGanonIasaF = 36,
        kGanonTotalF = 43,
        kGanonFloatMaxF = 80,
        kGanonReflectMaxPct = 50,

        kGanonReturnWindowF = 75,
        kGanonProjTimeoutF = 96
    };

    enum GanonTimingMode {
        kGanonTimingSteady = 0,
        kGanonTimingVaried = 1,
        kGanonTimingRandom = 2,
        kGanonTimingCount = 3
    };

    enum GanonDistanceMode {
        kGanonDistClose = 0,  // ~32u
        kGanonDistMid = 1,    // ~52u
        kGanonDistFar = 2,    // ~74u
        kGanonDistRandom = 3,
        kGanonDistCount = 4
    };

    enum GanonDrillMode {
        kGanonModeAny = 0,       // Ground or Float reflect (Float earns bonus callout)
        kGanonModeFloatOnly = 1, // Requires Air 0x112 Dead Man's Float -> 0x117 reflect
        kGanonModeReturnHit = 2, // Reflect and confirm returned projectile hits CPU
        kGanonModeCount = 3
    };

    enum GanonCpuFirePhase {
        kGanonCpuWait = 0,
        kGanonCpuFire = 1,
        kGanonCpuHold = 2
    };

    enum GanonReflectOutcome {
        kGanonOutNone = 0,
        kGanonOutFloatReflect = 1, // Air 0x112 Float -> 0x117 f3..20 live reflect (PASS)
        kGanonOutReturnHit = 2,    // Reflected projectile hit CPU (PASS)
        kGanonOutReflected = 3,    // Live reflect during 0x117 f3..20 (PASS)
        kGanonOutNoFloat = 4,      // Reflected grounded in Float-Only mode (FAIL)
        kGanonOutTooEarly = 5,     // Hit after 0x117 bubble expired (> f20) (FAIL)
        kGanonOutTooLate = 6,      // Hit during 0x117 startup (f1..2) (FAIL)
        kGanonOutHit = 7,          // Hit by projectile without starting 0x117 (FAIL)
        kGanonOutMissed = 8,       // Projectile expired without reflect or hit (FAIL)
        kGanonOutKo = 9            // Ganondorf KO'd (FAIL)
    };

    struct GanonReflectConfig {
        u8 cpuTiming; // GanonTimingMode
        u8 distance;  // GanonDistanceMode
        u8 mode;      // GanonDrillMode
        u8 side;      // CharDrillSideChoice
        u8 autoReset; // 0 = Manual, 1 = Auto
        u8 pad;
    };

    struct GanonReflectInput {
        s32 frame;
        int ftKind;
        s16 hmnStatus;
        s16 hmnMotionKind;
        s16 hmnHitstun;
        s16 cpuStatus;
        s16 cpuHitstun;
        u8 hmnAirborne;
        u8 hmnOutOfPlay;
        u8 cpuOutOfPlay;
        u8 manualReset;
        u8 projActive;         // 1 if an active projectile is tracked
        u8 projOwnedByHmn;     // 1 if projectile team/owner belongs to HMN
        u8 reflectorTriggered; // optional m_collisionReflectorModule + 0x51 cross-check
        u8 hmnEventCount;
        float hmnX;
        float hmnY;
        float hmnDamage;
        float cpuX;
        float cpuY;
        float cpuDamage;
        float projX;
        float projY;
        float projVx;
        CharDrillStatusEvent hmnEvents[kCharMaxEvents];
    };

    struct GanonCpuCmd {
        u8 active;
        u8 firePhase; // GanonCpuFirePhase
        u8 delayLeft;
        u8 pad;
        u32 buttons;  // CharDrillBtnMask (kCdBtnSpecial to fire projectile)
        float stickX;
        float stickY;
    };

    struct GanonReflectAction {
        u8 requestWarp;
        u8 sfxCue; // CharDrillSfxCue
        u8 pad[2];
        u32 requestSuppressMask;
        float hmnWarpX;
        float hmnWarpY;
        float hmnWarpLr;
        float cpuWarpX;
        float cpuWarpY;
        float cpuWarpLr;
        GanonCpuCmd cpuCmd;
    };

    struct GanonReflectState {
        u8 phase;            // CharDrillRepPhase
        u8 phaseTimer;
        u8 activeSide;
        u8 cpuFirePhase;     // GanonCpuFirePhase
        u8 cpuDelayLeft;
        u8 cpuStepTimer;
        u8 cpuFired;
        u8 sawFloat;         // Air 0x112 Dead Man's Float active before 0x117
        u8 inVolley;
        u8 volleyFromFloat;
        u8 volleyFrame;      // 1-indexed frame counter in status 0x117
        u8 sawVolleyExpired; // Exited > f20 bubble shortly before hit
        u8 sawEnemyProj;
        u8 prevProjActive;
        u8 prevProjOwnedByHmn;
        u8 reflected;
        u8 hasPrevDamage;
        u8 lastReflectFrame; // 1..43
        u8 lastUsedFloat;
        u8 lastOutcome;      // GanonReflectOutcome
        u16 streak;
        u16 bestStreak;
        u32 attempts;
        u32 hits;
        u32 totalReflects;
        u32 totalFloatReflects;
        s32 cpuFireFrame;
        s32 reflectWorldFrame;
        float prevProjVx;
        float prevHmnDamage;
        float prevCpuDamage;
        u32 rng;
        CharDrillPanelB panelB;
    };

    static inline bool ganonInReflectBubbleWindow(u8 volleyFrame)
    {
        return volleyFrame >= static_cast<u8>(kGanonReflectStartF)
               && volleyFrame <= static_cast<u8>(kGanonReflectEndF);
    }

    static inline void ganonReflectDefaults(GanonReflectConfig& cfg)
    {
        cfg.cpuTiming = kGanonTimingVaried;
        cfg.distance = kGanonDistMid;
        cfg.mode = kGanonModeAny;
        cfg.side = kCharSideRandom;
        cfg.autoReset = 1u;
        cfg.pad = 0u;
    }

    static inline void ganonReflectSanitize(const GanonReflectConfig& raw, GanonReflectConfig& out)
    {
        out.cpuTiming = raw.cpuTiming < kGanonTimingCount ? raw.cpuTiming : static_cast<u8>(kGanonTimingVaried);
        out.distance = raw.distance < kGanonDistCount ? raw.distance : static_cast<u8>(kGanonDistMid);
        out.mode = raw.mode < kGanonModeCount ? raw.mode : static_cast<u8>(kGanonModeAny);
        out.side = raw.side < kCharSideCount ? raw.side : static_cast<u8>(kCharSideRandom);
        out.autoReset = raw.autoReset != 0u ? 1u : 0u;
        out.pad = 0u;
    }

    static inline void ganonReflectReset(GanonReflectState& st, u32 seed = 0x47414E34u)
    {
        memset(&st, 0, sizeof(st));
        st.phase = kRepIdle;
        st.cpuFireFrame = kCharNoFrame;
        st.reflectWorldFrame = kCharNoFrame;
        st.rng = seed != 0u ? seed : 0x47414E34u;
    }

    static inline u8 ganonRollFireDelay(u8 timingMode, u32& rng)
    {
        if (timingMode == kGanonTimingSteady) return 12u;
        if (timingMode == kGanonTimingVaried) return static_cast<u8>(6u + charDrillRandU32(rng, 25u)); // 6..30f
        return static_cast<u8>(4u + charDrillRandU32(rng, 45u));                                       // 4..48f
    }

    static inline float ganonRollGap(u8 distMode, u32& rng)
    {
        const u8 d = (distMode == kGanonDistRandom) ? static_cast<u8>(charDrillRandU32(rng, 3u)) : distMode;
        if (d == kGanonDistClose) return 32.0f;
        if (d == kGanonDistFar) return 74.0f;
        return 52.0f;
    }

    static inline void ganonReflectFormatPanelB(GanonReflectState& st)
    {
        char val0[kCharPanelValueBuf];
        char val1[kCharPanelValueBuf];
        char val2[kCharPanelValueBuf];
        u8 g0 = kCharGradeNeutral;
        u8 g1 = kCharGradeNeutral;
        u8 g2 = st.streak > 0u ? static_cast<u8>(kCharGradeEmerald) : static_cast<u8>(kCharGradeNeutral);

        switch (st.lastOutcome)
        {
        case kGanonOutFloatReflect:
            snprintf(val0, sizeof(val0), "Air Reflect");
            g0 = kCharGradeEmerald;
            break;
        case kGanonOutReturnHit:
            snprintf(val0, sizeof(val0), "Return Hit!");
            g0 = kCharGradeEmerald;
            break;
        case kGanonOutReflected:
            snprintf(val0, sizeof(val0), "Reflected!");
            g0 = kCharGradeEmerald;
            break;
        case kGanonOutNoFloat:
            snprintf(val0, sizeof(val0), "Need Float");
            g0 = kCharGradeGold;
            break;
        case kGanonOutTooEarly:
            snprintf(val0, sizeof(val0), "Too Early");
            g0 = kCharGradeRed;
            break;
        case kGanonOutTooLate:
            snprintf(val0, sizeof(val0), "Too Late");
            g0 = kCharGradeRed;
            break;
        case kGanonOutHit:
            snprintf(val0, sizeof(val0), "Hit");
            g0 = kCharGradeRed;
            break;
        case kGanonOutMissed:
            snprintf(val0, sizeof(val0), "Missed");
            g0 = kCharGradeGold;
            break;
        case kGanonOutKo:
            snprintf(val0, sizeof(val0), "KO");
            g0 = kCharGradeRed;
            break;
        default:
            snprintf(val0, sizeof(val0), "Ready");
            break;
        }

        if (st.lastOutcome == kGanonOutFloatReflect
            || st.lastOutcome == kGanonOutReturnHit
            || st.lastOutcome == kGanonOutReflected
            || st.lastOutcome == kGanonOutNoFloat)
        {
            const int rf = math::clampi(static_cast<int>(st.lastReflectFrame), kGanonReflectStartF, kGanonReflectEndF);
            snprintf(val1, sizeof(val1), "f%d (3-20)", rf);
            g1 = (rf <= 16 && st.lastOutcome != kGanonOutNoFloat)
                     ? static_cast<u8>(kCharGradeEmerald)
                     : static_cast<u8>(kCharGradeGold);
        }
        else if (st.lastOutcome == kGanonOutTooEarly)
        {
            snprintf(val1, sizeof(val1), "Past f20");
            g1 = kCharGradeRed;
        }
        else if (st.lastOutcome == kGanonOutTooLate)
        {
            const int rf = math::clampi(static_cast<int>(st.lastReflectFrame), 1, 2);
            snprintf(val1, sizeof(val1), "f%d (3-20)", rf);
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

        charDrillPanelSetRow(st.panelB, 0, "Volley", val0, g0);
        charDrillPanelSetRow(st.panelB, 1, "Timing", val1, g1);
        charDrillPanelSetRow(st.panelB, 2, "Streak", val2, g2);
        charDrillPanelCommit(st.panelB);
    }

    static inline void ganonPrepareSetup(GanonReflectState& st, const GanonReflectConfig& cfg,
                                         const StageGeometry& geom, GanonReflectAction& act)
    {
        CharDrillStageBounds b;
        charDrillStageBounds(geom, b);

        st.activeSide = charDrillResolveSide(cfg.side, st.rng);
        st.cpuFirePhase = kGanonCpuWait;
        st.cpuDelayLeft = ganonRollFireDelay(cfg.cpuTiming, st.rng);
        st.cpuStepTimer = 0u;
        st.cpuFired = 0u;
        st.sawFloat = 0u;
        st.inVolley = 0u;
        st.volleyFromFloat = 0u;
        st.volleyFrame = 0u;
        st.sawVolleyExpired = 0u;
        st.sawEnemyProj = 0u;
        st.prevProjActive = 0u;
        st.prevProjOwnedByHmn = 0u;
        st.prevProjVx = 0.0f;
        st.reflected = 0u;
        st.hasPrevDamage = 0u;
        st.cpuFireFrame = kCharNoFrame;
        st.reflectWorldFrame = kCharNoFrame;

        const float midX = 0.5f * (b.leftX + b.rightX);
        const float maxSpan = math::maxf((b.rightX - b.leftX) - 24.0f, 24.0f);
        const float gap = math::minf(ganonRollGap(cfg.distance, st.rng), maxSpan);
        const float dir = (st.activeSide == kCharSideRight) ? 1.0f : -1.0f; // CPU on `dir` side of Ganon

        act.hmnWarpX = math::clampf(midX - dir * (gap * 0.5f), b.leftX + 12.0f, b.rightX - 12.0f);
        act.cpuWarpX = math::clampf(midX + dir * (gap * 0.5f), b.leftX + 12.0f, b.rightX - 12.0f);
        act.hmnWarpY = b.floorY;
        act.cpuWarpY = b.floorY;
        act.hmnWarpLr = dir;
        act.cpuWarpLr = -dir;
        act.requestWarp = 1u;
        act.requestSuppressMask = kCdBtnAllAction;

        st.phase = kRepSetup;
        st.phaseTimer = static_cast<u8>(kCharSetupSettleFrames);
    }

    static inline void ganonStepCpuScript(GanonReflectState& st, const GanonReflectInput& in, GanonCpuCmd& cmd)
    {
        memset(&cmd, 0, sizeof(cmd));
        cmd.active = 1u;
        cmd.firePhase = st.cpuFirePhase;
        cmd.delayLeft = st.cpuDelayLeft;

        if (st.reflected != 0u)
        {
            st.cpuFirePhase = kGanonCpuHold;
            cmd.firePhase = st.cpuFirePhase;
            return;
        }

        if (st.cpuFirePhase == kGanonCpuWait)
        {
            if (st.cpuDelayLeft > 0u)
            {
                st.cpuDelayLeft--;
                cmd.delayLeft = st.cpuDelayLeft;
                return;
            }
            st.cpuFirePhase = kGanonCpuFire;
            st.cpuStepTimer = 0u;
        }

        if (st.cpuFirePhase == kGanonCpuFire)
        {
            cmd.buttons = kCdBtnSpecial; // Neutral-B projectile facing Ganondorf
            if (st.cpuFired == 0u)
            {
                st.cpuFired = 1u;
                st.cpuFireFrame = in.frame;
            }
            st.cpuStepTimer++;
            if (st.cpuStepTimer >= 4u)
            {
                st.cpuFirePhase = kGanonCpuHold;
                st.cpuStepTimer = 0u;
            }
            cmd.firePhase = st.cpuFirePhase;
            return;
        }

        cmd.firePhase = kGanonCpuHold;
    }

    static inline void ganonCommitOutcome(GanonReflectState& st, u8 outcome, u8 reflectFrame,
                                          u8 usedFloat, GanonReflectAction& act)
    {
        const bool pass = (outcome == kGanonOutFloatReflect
                           || outcome == kGanonOutReturnHit
                           || outcome == kGanonOutReflected);
        st.lastOutcome = outcome;
        st.lastReflectFrame = reflectFrame;
        st.lastUsedFloat = usedFloat;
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
        ganonReflectFormatPanelB(st);
        st.phase = kRepResult;
        st.phaseTimer = static_cast<u8>(kCharResultBeatFrames);
    }

    // Steps one live gameplay frame of Ganondorf's Dead Man's Volley Reflect FSM.
    // Returns true on the exact frame a rep outcome commits.
    static inline bool ganonReflectStep(GanonReflectState& st, const GanonReflectConfig& rawCfg,
                                        const StageGeometry& geom, const GanonReflectInput& in,
                                        GanonReflectAction& act)
    {
        memset(&act, 0, sizeof(act));
        GanonReflectConfig cfg;
        ganonReflectSanitize(rawCfg, cfg);

        charDrillPanelTick(st.panelB);

        if (in.ftKind != kGanonFtKind)
        {
            return false;
        }

        if (in.manualReset != 0u)
        {
            ganonPrepareSetup(st, cfg, geom, act);
            return false;
        }

        if (st.phase == kRepIdle)
        {
            ganonPrepareSetup(st, cfg, geom, act);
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
                st.prevHmnDamage = charDrillSanitize(in.hmnDamage, 0.0f);
                st.prevCpuDamage = charDrillSanitize(in.cpuDamage, 0.0f);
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
                    st.cpuFirePhase = kGanonCpuWait;
                    st.cpuDelayLeft = ganonRollFireDelay(cfg.cpuTiming, st.rng);
                    st.cpuStepTimer = 0u;
                    st.cpuFired = 0u;
                    st.reflected = 0u;
                    st.sawEnemyProj = 0u;
                    st.prevProjActive = 0u;
                    st.prevProjOwnedByHmn = 0u;
                    st.prevProjVx = 0.0f;
                    st.sawFloat = 0u;
                    st.inVolley = 0u;
                    st.volleyFromFloat = 0u;
                    st.volleyFrame = 0u;
                    st.sawVolleyExpired = 0u;
                    st.cpuFireFrame = kCharNoFrame;
                    st.reflectWorldFrame = kCharNoFrame;
                    st.prevHmnDamage = charDrillSanitize(in.hmnDamage, st.prevHmnDamage);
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
                ganonPrepareSetup(st, cfg, geom, act);
            }
            return false;
        }

        // kRepActive
        if (charDrillIsDeadOrOut(in.hmnStatus, in.hmnOutOfPlay))
        {
            ganonCommitOutcome(st, kGanonOutKo, 0u, 0u, act);
            return true;
        }
        if (st.reflected == 0u && charDrillIsDeadOrOut(in.cpuStatus, in.cpuOutOfPlay))
        {
            if (cfg.autoReset != 0u)
            {
                st.phase = kRepReset;
                st.phaseTimer = static_cast<u8>(kCharResetBeatFrames);
            }
            else
            {
                st.cpuFirePhase = kGanonCpuWait;
                st.cpuFired = 0u;
                st.cpuStepTimer = 0u;
                st.cpuDelayLeft = 18u;
            }
            return false;
        }

        ganonStepCpuScript(st, in, act.cpuCmd);

        const float curHmnDmg = charDrillSanitize(in.hmnDamage, st.prevHmnDamage);
        const float curCpuDmg = charDrillSanitize(in.cpuDamage, st.prevCpuDamage);
        const float hmnDmgDelta = st.hasPrevDamage != 0u ? (curHmnDmg - st.prevHmnDamage) : 0.0f;
        const float cpuDmgDelta = st.hasPrevDamage != 0u ? (curCpuDmg - st.prevCpuDamage) : 0.0f;
        const float curProjVx = charDrillSanitize(in.projVx, 0.0f);

        // Track Dead Man's Float (air 0x112 / sub 0x1CE) feeding into 0x117.
        const bool inFloatNow = (in.hmnStatus == kGanonStSpecialN
                                 && (in.hmnAirborne != 0u || in.hmnMotionKind == kGanonSubFloat));
        const bool evVolley = charDrillHasEvent(in.hmnEvents, in.hmnEventCount, kGanonStVolley);
        const bool inVolleyNow = (in.hmnStatus == kGanonStVolley) || evVolley;

        if (inFloatNow)
        {
            st.sawFloat = 1u;
        }
        else if (!inVolleyNow && in.hmnStatus != kGanonStSpecialN)
        {
            st.sawFloat = 0u;
        }

        const bool wasInVolley = (st.inVolley != 0u);
        if (inVolleyNow)
        {
            if (st.inVolley == 0u)
            {
                st.inVolley = 1u;
                st.volleyFrame = 1u;
                st.volleyFromFloat = (st.sawFloat != 0u || in.hmnMotionKind == kGanonSubVolleyAir) ? 1u : 0u;
                st.sawVolleyExpired = 0u;
            }
            else if (st.volleyFrame < 255u)
            {
                st.volleyFrame++;
            }
            if (st.volleyFrame > kGanonReflectEndF)
            {
                st.sawVolleyExpired = 1u;
            }
        }
        else
        {
            if (st.inVolley != 0u && st.volleyFrame >= kGanonReflectEndF)
            {
                st.sawVolleyExpired = 1u;
            }
            st.inVolley = 0u;
        }

        // Live projectile reflection signals (NEVER uses RA-Bit[10]).
        const bool projTeamChanged = (in.projActive != 0u && st.sawEnemyProj != 0u
                                      && st.prevProjOwnedByHmn == 0u && in.projOwnedByHmn != 0u);
        const bool projVxFlipped = (in.projActive != 0u && st.prevProjActive != 0u && st.sawEnemyProj != 0u
                                    && math::absf(st.prevProjVx) > 0.05f && math::absf(curProjVx) > 0.05f
                                    && ((st.prevProjVx > 0.0f && curProjVx < 0.0f)
                                        || (st.prevProjVx < 0.0f && curProjVx > 0.0f)));
        if (in.projActive != 0u && in.projOwnedByHmn == 0u)
        {
            st.sawEnemyProj = 1u;
        }

        st.prevHmnDamage = curHmnDmg;
        st.prevCpuDamage = curCpuDmg;
        st.hasPrevDamage = 1u;
        st.prevProjActive = in.projActive;
        st.prevProjOwnedByHmn = in.projOwnedByHmn;
        st.prevProjVx = curProjVx;

        // 1. Pre-reflect evaluation: require live reflect signal strictly during 0x117 f3..20.
        if (st.reflected == 0u)
        {
            const bool bubbleOpen = (st.inVolley != 0u) && ganonInReflectBubbleWindow(st.volleyFrame);
            const bool liveReflect = projTeamChanged || projVxFlipped || (in.reflectorTriggered != 0u);

            if (bubbleOpen && liveReflect)
            {
                st.reflected = 1u;
                st.reflectWorldFrame = in.frame;
                st.lastReflectFrame = st.volleyFrame;
                st.lastUsedFloat = st.volleyFromFloat;
                st.totalReflects++;
                if (st.volleyFromFloat != 0u)
                {
                    st.totalFloatReflects++;
                }

                if (cfg.mode == kGanonModeFloatOnly && st.volleyFromFloat == 0u)
                {
                    ganonCommitOutcome(st, kGanonOutNoFloat, st.volleyFrame, 0u, act);
                    return true;
                }
                if (cfg.mode != kGanonModeReturnHit)
                {
                    const u8 out = (st.volleyFromFloat != 0u)
                                       ? static_cast<u8>(kGanonOutFloatReflect)
                                       : static_cast<u8>(kGanonOutReflected);
                    ganonCommitOutcome(st, out, st.volleyFrame, st.volleyFromFloat, act);
                    return true;
                }
                return false;
            }

            // Ganondorf hit by projectile -> classify startup (too late) vs expired (>f20, too early) vs no cape.
            if (in.hmnHitstun > 0 || (charDrillIsDamageStatus(in.hmnStatus) && hmnDmgDelta > 0.0f))
            {
                if ((st.inVolley != 0u || wasInVolley)
                    && st.volleyFrame > 0u && st.volleyFrame < kGanonReflectStartF)
                {
                    ganonCommitOutcome(st, kGanonOutTooLate, st.volleyFrame, 0u, act);
                }
                else if (st.sawVolleyExpired != 0u
                         || ((st.inVolley != 0u || wasInVolley) && st.volleyFrame > kGanonReflectEndF))
                {
                    ganonCommitOutcome(st, kGanonOutTooEarly, st.volleyFrame, 0u, act);
                }
                else
                {
                    ganonCommitOutcome(st, kGanonOutHit, 0u, 0u, act);
                }
                return true;
            }

            // Projectile disappeared without hitting or reflecting.
            const bool projGone = (st.sawEnemyProj != 0u && in.projActive == 0u);
            const bool timedOut = (st.cpuFired != 0u && st.cpuFireFrame != kCharNoFrame
                                   && (in.frame - st.cpuFireFrame) > kGanonProjTimeoutF);
            if (projGone || timedOut)
            {
                ganonCommitOutcome(st, kGanonOutMissed, 0u, 0u, act);
                return true;
            }
        }
        else
        {
            // 2. Post-reflect return-hit tracking (kGanonModeReturnHit).
            const bool cpuHit = (in.cpuHitstun > 0) || (cpuDmgDelta > 0.0f)
                                || charDrillIsDamageStatus(in.cpuStatus)
                                || charDrillIsDeadOrOut(in.cpuStatus, in.cpuOutOfPlay);
            if (cpuHit)
            {
                ganonCommitOutcome(st, kGanonOutReturnHit, st.lastReflectFrame, st.lastUsedFloat, act);
                return true;
            }
            if (st.reflectWorldFrame != kCharNoFrame
                && (in.frame - st.reflectWorldFrame) > kGanonReturnWindowF)
            {
                const u8 out = (st.lastUsedFloat != 0u)
                                   ? static_cast<u8>(kGanonOutFloatReflect)
                                   : static_cast<u8>(kGanonOutReflected);
                ganonCommitOutcome(st, out, st.lastReflectFrame, st.lastUsedFloat, act);
                return true;
            }
        }

        return false;
    }
}
}
