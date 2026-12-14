#pragma once

#include <cstdio>
#include <string.h>
#include <types.h>

#include "extra/char_drill_common_core.h"

// Pure C++03 core engine for Yoshi's DJ Armor Counter drill (Engine E3).
// Verified Project+ 3.2.1b FitYoshi.pac & Physics.asm facts:
//  - ftKind = 0x04 (Yoshi, weight = 108).
//  - Double Jump (Act 0x0C, JumpAerial) grants subtractive knockback armor up
//    to a 120 KB threshold (0x42F00000 in FitYoshi.pac). Attacks at or below
//    120 KB deal damage with zero hitstun and keep Yoshi in Act 0x0C.
//  - Double Jump Cancel (DJC) aerial counter transitions 0x0C -> 0x33
//    (AttackAir, motionKind 0x62..0x66: Nair / Fair / Bair / Uair / Dair).
namespace tm {
namespace extra {
    enum YoshiArmorConst {
        kYoshiFtKind = kCdFtYoshi,
        kYoshiStJumpAerial = game::kStatusJumpAerial, // 0x0C
        kYoshiStAttackAir = game::kStatusAttackAir,   // 0x33

        kYoshiMotionNair = 0x62,
        kYoshiMotionFair = 0x63,
        kYoshiMotionBair = 0x64,
        kYoshiMotionUair = 0x65,
        kYoshiMotionDair = 0x66,

        kYoshiWeight = 108,
        kYoshiArmorKbCap = 120,
        kYoshiCounterWindow = 42,
        kYoshiFastCounterMax = 10,
        kYoshiWhiffTimeout = 48,
        kYoshiApproachCap = 30
    };

    enum YoshiCpuAttack {
        kYoshiAtkJab = 0,
        kYoshiAtkTilt = 1,
        kYoshiAtkAerial = 2,
        kYoshiAtkSmash = 3,
        kYoshiAtkVaried = 4,
        kYoshiAtkCount = 5
    };

    enum YoshiAttackDelay {
        kYoshiDelayOff = 0,
        kYoshiDelayVaried = 1,
        kYoshiDelayRandom = 2,
        kYoshiDelayCount = 3
    };

    enum YoshiPctMode {
        kYoshiPct0 = 0,
        kYoshiPct40 = 1,
        kYoshiPct80 = 2,
        kYoshiPctNearBreak = 3,
        kYoshiPctCount = 4
    };

    enum YoshiPosMode {
        kYoshiPosGrounded = 0,
        kYoshiPosOffstage = 1,
        kYoshiPosCount = 2
    };

    enum YoshiAutoResetMode {
        kYoshiResetOnHit = 0,
        kYoshiResetAfterCounter = 1,
        kYoshiResetManual = 2,
        kYoshiResetCount = 3
    };

    enum YoshiCpuSwingPhase {
        kYoshiCpuWait = 0,
        kYoshiCpuApproach = 1,
        kYoshiCpuJump = 2,
        kYoshiCpuSwing = 3,
        kYoshiCpuRecover = 4
    };

    enum YoshiArmorOutcome {
        kYoshiOutNone = 0,
        kYoshiOutArmorCounter = 1, // Clean 0x0C tank + DJC aerial counter hit confirm (PASS)
        kYoshiOutArmorTank = 2,    // Clean 0x0C armor tank without follow-up hit (PASS)
        kYoshiOutArmorBroken = 3,  // Hit during 0x0C with KB > 120 -> hitstun (FAIL)
        kYoshiOutHitNoArmor = 4,   // Hit outside 0x0C without armor active (FAIL)
        kYoshiOutWhiff = 5,        // CPU swung and missed Yoshi completely (FAIL)
        kYoshiOutKo = 6            // Yoshi KO'd (FAIL)
    };

    struct YoshiArmorConfig {
        u8 cpuAttack;   // YoshiCpuAttack
        u8 attackDelay; // YoshiAttackDelay
        u8 yoshiPct;    // YoshiPctMode
        u8 position;    // YoshiPosMode
        u8 side;        // CharDrillSideChoice
        u8 autoReset;   // YoshiAutoResetMode
    };

    struct YoshiArmorInput {
        s32 frame;
        int ftKind;
        s16 hmnStatus;
        s16 hmnMotionKind;
        s16 hmnHitstun;
        s16 cpuStatus;
        s16 cpuHitstun;
        u8 hmnAirborne;
        u8 hmnOutOfPlay;
        u8 cpuAirborne;
        u8 cpuOutOfPlay;
        u8 hmnHitDealt;
        u8 manualReset;
        u8 hmnEventCount;
        u8 pad;
        float hmnX;
        float hmnY;
        float hmnDamage;
        float cpuX;
        float cpuY;
        float cpuDamage;
        CharDrillStatusEvent hmnEvents[kCharMaxEvents];
    };

    struct YoshiCpuCmd {
        u8 active;
        u8 resolvedAttack; // kYoshiAtkJab..kYoshiAtkSmash
        u8 swingPhase;     // YoshiCpuSwingPhase
        u8 delayLeft;
        u32 buttons;       // CharDrillBtnMask
        float stickX;      // [-1.0, 1.0]
        float stickY;      // [-1.0, 1.0]
    };

    struct YoshiArmorAction {
        u8 requestWarp;
        u8 hmnWarpAirborne;
        u8 applyHmnPercent;
        u8 sfxCue; // CharDrillSfxCue
        u32 requestSuppressMask;
        float hmnWarpX;
        float hmnWarpY;
        float hmnWarpLr;
        float hmnTargetPct;
        float cpuWarpX;
        float cpuWarpY;
        float cpuWarpLr;
        YoshiCpuCmd cpuCmd;
    };

    struct YoshiArmorState {
        u8 phase;             // CharDrillRepPhase
        u8 phaseTimer;
        u8 activeSide;
        u8 resolvedAttack;    // kYoshiAtkJab..kYoshiAtkSmash
        u8 cpuSwingPhase;     // YoshiCpuSwingPhase
        u8 cpuDelayLeft;
        u8 cpuStepTimer;
        u8 cpuSwung;
        u8 prevInDj;
        u8 hasPrevDamage;
        u8 armorTanked;
        u8 counterStarted;
        u8 counterHitConfirmed;
        u8 lastOutcome;       // YoshiArmorOutcome
        s16 counterFrame;     // frame delta from armor tank to DJC aerial startup
        s16 counterMotion;    // 0x62..0x66
        u16 streak;
        u16 bestStreak;
        u32 attempts;
        u32 hits;
        u32 totalArmorTanks;
        u32 totalCounters;
        u32 totalArmorBreaks;
        s32 tankFrame;
        s32 cpuSwingFrame;
        float prevHmnDamage;
        float prevCpuDamage;
        float lastTankDamage;
        u32 rng;
        CharDrillPanelB panelB;
    };

    static inline bool yoshiIsAerialMotion(s16 motion)
    {
        return motion >= kYoshiMotionNair && motion <= kYoshiMotionDair;
    }

    static inline const char* yoshiAerialLabel(s16 motion)
    {
        switch (motion)
        {
        case kYoshiMotionNair: return "Nair";
        case kYoshiMotionFair: return "Fair";
        case kYoshiMotionBair: return "Bair";
        case kYoshiMotionUair: return "Uair";
        case kYoshiMotionDair: return "Dair";
        default: return "Air";
        }
    }

    // Standard Brawl/P+ knockback formula evaluated for Yoshi (weight = 108).
    static inline float yoshiEstimateKb(float yoshiPct, float moveDmg, float bkb, float kbg)
    {
        const float p = math::clampf(charDrillSanitize(yoshiPct, 0.0f), 0.0f, 999.0f);
        const float d = math::clampf(charDrillSanitize(moveDmg, 0.0f), 0.0f, 100.0f);
        const float base = math::clampf(charDrillSanitize(bkb, 0.0f), 0.0f, 200.0f);
        const float growth = math::clampf(charDrillSanitize(kbg, 0.0f), 0.0f, 300.0f);
        const float wtFactor = 200.0f / static_cast<float>(kYoshiWeight + 100);
        const float term = ((p * 0.1f + p * d * 0.05f) * wtFactor * 1.4f) + 18.0f;
        return term * (growth * 0.01f) + base;
    }

    static inline void yoshiArmorDefaults(YoshiArmorConfig& cfg)
    {
        cfg.cpuAttack = kYoshiAtkVaried;
        cfg.attackDelay = kYoshiDelayVaried;
        cfg.yoshiPct = kYoshiPctNearBreak;
        cfg.position = kYoshiPosGrounded;
        cfg.side = kCharSideRandom;
        cfg.autoReset = kYoshiResetAfterCounter;
    }

    static inline void yoshiArmorSanitize(const YoshiArmorConfig& raw, YoshiArmorConfig& out)
    {
        out.cpuAttack = raw.cpuAttack < kYoshiAtkCount ? raw.cpuAttack : static_cast<u8>(kYoshiAtkVaried);
        out.attackDelay = raw.attackDelay < kYoshiDelayCount ? raw.attackDelay : static_cast<u8>(kYoshiDelayVaried);
        out.yoshiPct = raw.yoshiPct < kYoshiPctCount ? raw.yoshiPct : static_cast<u8>(kYoshiPctNearBreak);
        out.position = raw.position < kYoshiPosCount ? raw.position : static_cast<u8>(kYoshiPosGrounded);
        out.side = raw.side < kCharSideCount ? raw.side : static_cast<u8>(kCharSideRandom);
        out.autoReset = raw.autoReset < kYoshiResetCount ? raw.autoReset : static_cast<u8>(kYoshiResetAfterCounter);
    }

    static inline void yoshiArmorReset(YoshiArmorState& st, u32 seed = 0x594F5348u)
    {
        memset(&st, 0, sizeof(st));
        st.phase = kRepIdle;
        st.tankFrame = kCharNoFrame;
        st.cpuSwingFrame = kCharNoFrame;
        st.rng = seed != 0u ? seed : 0x594F5348u;
    }

    static inline u8 yoshiRollAttack(u8 atkMode, u32& rng)
    {
        if (atkMode < kYoshiAtkVaried)
        {
            return atkMode;
        }
        return static_cast<u8>(charDrillRandU32(rng, 4u));
    }

    static inline u8 yoshiRollDelay(u8 delayMode, u32& rng)
    {
        if (delayMode == kYoshiDelayOff)
        {
            return 0u;
        }
        if (delayMode == kYoshiDelayVaried)
        {
            return static_cast<u8>(charDrillRandU32(rng, 25u)); // 0..24f
        }
        return static_cast<u8>(charDrillRandU32(rng, 43u)); // 0..42f
    }

    // Calibrates Yoshi starting % around the P+ 3.2.1b 120 KB armor break threshold per attack tier.
    static inline float yoshiRollPercent(u8 pctMode, u8 resolvedAttack, u32& rng)
    {
        if (pctMode == kYoshiPct0) return 0.0f;
        if (pctMode == kYoshiPct40) return 40.0f;
        if (pctMode == kYoshiPct80) return 80.0f;

        // Near-break bands (lo, hi in % steps of 5) calibrated around 120 KB at Yoshi weight 108.
        static const u8 kNearBreak[4][2] = {
            {145u, 185u}, // Jab
            { 95u, 135u}, // Tilt
            { 65u, 105u}, // Aerial
            { 35u,  70u}  // Smash
        };
        const u8 idx = resolvedAttack < 4u ? resolvedAttack : 1u;
        const u32 lo = kNearBreak[idx][0];
        const u32 hi = kNearBreak[idx][1];
        const u32 steps = ((hi - lo) / 5u) + 1u;
        return static_cast<float>(lo + charDrillRandU32(rng, steps) * 5u);
    }

    static inline void yoshiArmorFormatPanelB(YoshiArmorState& st)
    {
        char val0[kCharPanelValueBuf];
        char val1[kCharPanelValueBuf];
        char val2[kCharPanelValueBuf];
        u8 g0 = kCharGradeNeutral;
        u8 g1 = kCharGradeNeutral;
        u8 g2 = st.streak > 0u ? static_cast<u8>(kCharGradeEmerald) : static_cast<u8>(kCharGradeNeutral);

        switch (st.lastOutcome)
        {
        case kYoshiOutArmorCounter:
            snprintf(val0, sizeof(val0), "DJC Counter");
            snprintf(val1, sizeof(val1), "%s F%d Hit!", yoshiAerialLabel(st.counterMotion),
                     static_cast<int>(st.counterFrame));
            g0 = kCharGradeEmerald;
            g1 = st.counterFrame <= kYoshiFastCounterMax ? static_cast<u8>(kCharGradeEmerald)
                                                         : static_cast<u8>(kCharGradeGold);
            break;
        case kYoshiOutArmorTank:
            snprintf(val0, sizeof(val0), "Tanked!");
            if (st.counterStarted != 0u)
            {
                snprintf(val1, sizeof(val1), "%s F%d Miss", yoshiAerialLabel(st.counterMotion),
                         static_cast<int>(st.counterFrame));
            }
            else
            {
                snprintf(val1, sizeof(val1), "Tank Only");
            }
            g0 = kCharGradeEmerald;
            g1 = kCharGradeGold;
            break;
        case kYoshiOutArmorBroken:
            snprintf(val0, sizeof(val0), "Broken!");
            snprintf(val1, sizeof(val1), "Hitstun");
            g0 = kCharGradeRed;
            g1 = kCharGradeRed;
            break;
        case kYoshiOutHitNoArmor:
            snprintf(val0, sizeof(val0), "No Armor");
            snprintf(val1, sizeof(val1), "Hitstun");
            g0 = kCharGradeRed;
            g1 = kCharGradeRed;
            break;
        case kYoshiOutWhiff:
            snprintf(val0, sizeof(val0), "Whiffed");
            snprintf(val1, sizeof(val1), "--");
            g0 = kCharGradeGold;
            g1 = kCharGradeNeutral;
            break;
        case kYoshiOutKo:
            snprintf(val0, sizeof(val0), "KO");
            snprintf(val1, sizeof(val1), "--");
            g0 = kCharGradeRed;
            g1 = kCharGradeNeutral;
            break;
        default:
            snprintf(val0, sizeof(val0), "Ready");
            snprintf(val1, sizeof(val1), "--");
            break;
        }

        val0[sizeof(val0) - 1] = '\0';
        val1[sizeof(val1) - 1] = '\0';
        charDrillFormatStreak(st.streak, st.bestStreak, val2, static_cast<int>(sizeof(val2)));

        charDrillPanelSetRow(st.panelB, 0, "Armor", val0, g0);
        charDrillPanelSetRow(st.panelB, 1, "Counter", val1, g1);
        charDrillPanelSetRow(st.panelB, 2, "Streak", val2, g2);
        charDrillPanelCommit(st.panelB);
    }

    static inline void yoshiPrepareSetup(YoshiArmorState& st, const YoshiArmorConfig& cfg,
                                         const StageGeometry& geom, YoshiArmorAction& act)
    {
        CharDrillStageBounds b;
        charDrillStageBounds(geom, b);

        st.activeSide = charDrillResolveSide(cfg.side, st.rng);
        st.resolvedAttack = yoshiRollAttack(cfg.cpuAttack, st.rng);
        st.cpuSwingPhase = kYoshiCpuWait;
        st.cpuDelayLeft = yoshiRollDelay(cfg.attackDelay, st.rng);
        st.cpuStepTimer = 0u;
        st.cpuSwung = 0u;
        st.prevInDj = 0u;
        st.hasPrevDamage = 0u;
        st.armorTanked = 0u;
        st.counterStarted = 0u;
        st.counterHitConfirmed = 0u;
        st.counterFrame = 0;
        st.counterMotion = 0;
        st.tankFrame = kCharNoFrame;
        st.cpuSwingFrame = kCharNoFrame;
        st.lastTankDamage = 0.0f;

        const float pct = yoshiRollPercent(cfg.yoshiPct, st.resolvedAttack, st.rng);
        st.prevHmnDamage = pct;
        st.prevCpuDamage = 0.0f;
        st.hasPrevDamage = 1u;

        const bool rightSide = (st.activeSide == kCharSideRight);
        if (cfg.position == kYoshiPosOffstage)
        {
            const float ledgeX = rightSide ? b.rightX : b.leftX;
            const float ledgeY = rightSide ? b.rightY : b.leftY;
            const float outward = rightSide ? 1.0f : -1.0f;
            act.hmnWarpX = math::clampf(ledgeX + outward * charDrillRandRange(st.rng, 10.0f, 16.0f),
                                        b.blastL + 22.0f, b.blastR - 22.0f);
            act.hmnWarpY = math::clampf(ledgeY - charDrillRandRange(st.rng, 8.0f, 20.0f),
                                        b.blastB + 28.0f, b.blastT - 28.0f);
            act.hmnWarpLr = -outward;
            act.hmnWarpAirborne = 1u;
            act.cpuWarpX = math::clampf(ledgeX - outward * 8.0f, b.leftX + 6.0f, b.rightX - 6.0f);
            act.cpuWarpY = b.floorY;
            act.cpuWarpLr = outward;
        }
        else
        {
            const float midX = 0.5f * (b.leftX + b.rightX);
            const float span = math::minf(16.0f, (b.rightX - b.leftX) * 0.22f);
            const float anchor = midX + charDrillRandRange(st.rng, -span, span);
            const float gap = (st.resolvedAttack == kYoshiAtkSmash || st.resolvedAttack == kYoshiAtkAerial)
                                  ? 18.0f
                                  : 14.0f;
            const float dir = rightSide ? 1.0f : -1.0f; // CPU sits on `dir` side of Yoshi
            act.hmnWarpX = math::clampf(anchor - dir * (gap * 0.5f), b.leftX + 12.0f, b.rightX - 12.0f);
            act.cpuWarpX = math::clampf(act.hmnWarpX + dir * gap, b.leftX + 10.0f, b.rightX - 10.0f);
            act.hmnWarpY = b.floorY;
            act.cpuWarpY = b.floorY;
            act.hmnWarpLr = dir;
            act.cpuWarpLr = -dir;
            act.hmnWarpAirborne = 0u;
        }

        act.requestWarp = 1u;
        act.applyHmnPercent = 1u;
        act.hmnTargetPct = pct;
        act.requestSuppressMask = kCdBtnAllAction;

        st.phase = kRepSetup;
        st.phaseTimer = static_cast<u8>(kCharSetupSettleFrames);
    }

    static inline void yoshiStepCpuCadence(YoshiArmorState& st, const CharDrillStageBounds& b,
                                           const YoshiArmorInput& in, YoshiCpuCmd& cmd)
    {
        memset(&cmd, 0, sizeof(cmd));
        cmd.active = 1u;
        cmd.resolvedAttack = st.resolvedAttack;
        cmd.swingPhase = st.cpuSwingPhase;
        cmd.delayLeft = st.cpuDelayLeft;

        // Hold neutral once Yoshi has already tanked armor so the counter window is clean.
        if (st.armorTanked != 0u)
        {
            st.cpuSwingPhase = kYoshiCpuRecover;
            cmd.swingPhase = st.cpuSwingPhase;
            return;
        }

        const float cpuX = charDrillSanitize(in.cpuX, 0.0f);
        const float dx = charDrillSanitize(in.hmnX, 0.0f) - cpuX;
        const float dirToYoshi = (dx >= 0.0f) ? 1.0f : -1.0f;
        const float distX = math::absf(dx);
        const float strikeRange = (st.resolvedAttack == kYoshiAtkSmash || st.resolvedAttack == kYoshiAtkAerial)
                                      ? 22.0f
                                      : 17.0f;
        const bool atStageEdge = (dirToYoshi > 0.0f && cpuX >= b.rightX - 5.0f)
                                 || (dirToYoshi < 0.0f && cpuX <= b.leftX + 5.0f);

        if (st.cpuSwingPhase == kYoshiCpuWait)
        {
            if (st.cpuDelayLeft > 0u)
            {
                st.cpuDelayLeft--;
                cmd.delayLeft = st.cpuDelayLeft;
                return;
            }
            if (distX > strikeRange && !atStageEdge)
            {
                st.cpuSwingPhase = kYoshiCpuApproach;
                st.cpuStepTimer = 0u;
            }
            else if (st.resolvedAttack == kYoshiAtkAerial)
            {
                st.cpuSwingPhase = kYoshiCpuJump;
                st.cpuStepTimer = 0u;
            }
            else
            {
                st.cpuSwingPhase = kYoshiCpuSwing;
                st.cpuStepTimer = 0u;
            }
        }

        if (st.cpuSwingPhase == kYoshiCpuApproach)
        {
            if (atStageEdge)
            {
                cmd.stickX = 0.0f;
                st.cpuSwingPhase = (st.resolvedAttack == kYoshiAtkAerial)
                                       ? static_cast<u8>(kYoshiCpuJump)
                                       : static_cast<u8>(kYoshiCpuSwing);
                st.cpuStepTimer = 0u;
                cmd.swingPhase = st.cpuSwingPhase;
                return;
            }
            cmd.stickX = dirToYoshi * 0.85f;
            st.cpuStepTimer++;
            if (distX <= strikeRange || st.cpuStepTimer >= kYoshiApproachCap)
            {
                st.cpuSwingPhase = (st.resolvedAttack == kYoshiAtkAerial)
                                       ? static_cast<u8>(kYoshiCpuJump)
                                       : static_cast<u8>(kYoshiCpuSwing);
                st.cpuStepTimer = 0u;
            }
            cmd.swingPhase = st.cpuSwingPhase;
            return;
        }

        if (st.cpuSwingPhase == kYoshiCpuJump)
        {
            if (st.cpuStepTimer == 0u)
            {
                cmd.buttons = kCdBtnJump;
            }
            cmd.stickX = atStageEdge ? 0.0f : (dirToYoshi * 0.55f);
            st.cpuStepTimer++;
            if (st.cpuStepTimer >= 5u || in.cpuAirborne != 0u)
            {
                st.cpuSwingPhase = kYoshiCpuSwing;
                st.cpuStepTimer = 0u;
            }
            cmd.swingPhase = st.cpuSwingPhase;
            return;
        }

        if (st.cpuSwingPhase == kYoshiCpuSwing)
        {
            cmd.buttons = kCdBtnAttack;
            if (st.resolvedAttack == kYoshiAtkTilt)
            {
                cmd.stickX = dirToYoshi * 0.65f;
            }
            else if (st.resolvedAttack == kYoshiAtkAerial)
            {
                cmd.stickX = dirToYoshi * 0.85f;
            }
            else if (st.resolvedAttack == kYoshiAtkSmash)
            {
                cmd.stickX = dirToYoshi * 1.0f;
            }
            if (st.cpuSwung == 0u)
            {
                st.cpuSwung = 1u;
                st.cpuSwingFrame = in.frame;
            }
            st.cpuStepTimer++;
            const u8 holdLen = (st.resolvedAttack == kYoshiAtkJab) ? 3u : 4u;
            if (st.cpuStepTimer >= holdLen)
            {
                st.cpuSwingPhase = kYoshiCpuRecover;
                st.cpuStepTimer = 0u;
            }
            cmd.swingPhase = st.cpuSwingPhase;
            return;
        }

        // kYoshiCpuRecover: neutral hold while rep resolves.
        cmd.swingPhase = kYoshiCpuRecover;
    }

    static inline void yoshiCommitOutcome(YoshiArmorState& st, u8 outcome, YoshiArmorAction& act)
    {
        const bool pass = (outcome == kYoshiOutArmorCounter || outcome == kYoshiOutArmorTank);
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
            if (outcome == kYoshiOutArmorBroken)
            {
                st.totalArmorBreaks++;
            }
            st.streak = 0u;
            act.sfxCue = kCharSfxMiss;
        }
        yoshiArmorFormatPanelB(st);
        st.phase = kRepResult;
        st.phaseTimer = static_cast<u8>(kCharResultBeatFrames);
    }

    // Steps one live gameplay frame of Yoshi's DJ Armor Counter FSM.
    // Returns true on the exact frame a rep outcome commits.
    static inline bool yoshiArmorStep(YoshiArmorState& st, const YoshiArmorConfig& rawCfg,
                                      const StageGeometry& geom, const YoshiArmorInput& in,
                                      YoshiArmorAction& act)
    {
        memset(&act, 0, sizeof(act));
        YoshiArmorConfig cfg;
        yoshiArmorSanitize(rawCfg, cfg);

        charDrillPanelTick(st.panelB);

        if (in.ftKind != kYoshiFtKind)
        {
            return false;
        }

        if (in.manualReset != 0u)
        {
            yoshiPrepareSetup(st, cfg, geom, act);
            return false;
        }

        if (st.phase == kRepIdle)
        {
            yoshiPrepareSetup(st, cfg, geom, act);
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
                st.prevHmnDamage = charDrillSanitize(in.hmnDamage, st.prevHmnDamage);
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
                if (cfg.autoReset != kYoshiResetManual)
                {
                    st.phase = kRepReset;
                    st.phaseTimer = static_cast<u8>(kCharResetBeatFrames);
                }
                else
                {
                    st.phase = kRepActive;
                    st.armorTanked = 0u;
                    st.counterStarted = 0u;
                    st.counterHitConfirmed = 0u;
                    st.cpuSwung = 0u;
                    st.cpuStepTimer = 0u;
                    st.prevInDj = 0u;
                    st.counterFrame = 0;
                    st.counterMotion = 0;
                    st.tankFrame = kCharNoFrame;
                    st.cpuSwingFrame = kCharNoFrame;
                    st.cpuSwingPhase = kYoshiCpuWait;
                    st.cpuDelayLeft = yoshiRollDelay(cfg.attackDelay, st.rng);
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
                yoshiPrepareSetup(st, cfg, geom, act);
            }
            return false;
        }

        // kRepActive
        if (charDrillIsDeadOrOut(in.hmnStatus, in.hmnOutOfPlay))
        {
            yoshiCommitOutcome(st, kYoshiOutKo, act);
            return true;
        }
        if (st.armorTanked == 0u && charDrillIsDeadOrOut(in.cpuStatus, in.cpuOutOfPlay))
        {
            if (cfg.autoReset != kYoshiResetManual)
            {
                st.phase = kRepReset;
                st.phaseTimer = static_cast<u8>(kCharResetBeatFrames);
            }
            else
            {
                st.cpuSwingPhase = kYoshiCpuWait;
                st.cpuSwung = 0u;
                st.cpuStepTimer = 0u;
                st.cpuDelayLeft = 18u;
            }
            return false;
        }

        CharDrillStageBounds b;
        charDrillStageBounds(geom, b);
        yoshiStepCpuCadence(st, b, in, act.cpuCmd);

        const float curHmnDmg = charDrillSanitize(in.hmnDamage, st.prevHmnDamage);
        const float curCpuDmg = charDrillSanitize(in.cpuDamage, st.prevCpuDamage);
        const float hmnDmgDelta = st.hasPrevDamage != 0u ? (curHmnDmg - st.prevHmnDamage) : 0.0f;
        const float cpuDmgDelta = st.hasPrevDamage != 0u ? (curCpuDmg - st.prevCpuDamage) : 0.0f;

        const bool evDj = charDrillHasEvent(in.hmnEvents, in.hmnEventCount, kYoshiStJumpAerial);
        const bool inDjNow = (in.hmnStatus == kYoshiStJumpAerial);
        const bool wasInDj = (st.prevInDj != 0u) || evDj || inDjNow;
        const bool hmnInDamage = charDrillIsDamageStatus(in.hmnStatus);

        st.prevHmnDamage = curHmnDmg;
        st.prevCpuDamage = curCpuDmg;
        st.hasPrevDamage = 1u;
        st.prevInDj = (inDjNow || evDj) ? 1u : 0u;

        // 1. Pre-tank evaluation: detect clean armor tank vs armor break vs hit without armor.
        if (st.armorTanked == 0u)
        {
            if (inDjNow && hmnDmgDelta > 0.0f && in.hmnHitstun <= 0 && !hmnInDamage)
            {
                st.armorTanked = 1u;
                st.tankFrame = in.frame;
                st.lastTankDamage = hmnDmgDelta;
                st.totalArmorTanks++;
                if (cfg.autoReset == kYoshiResetOnHit)
                {
                    yoshiCommitOutcome(st, kYoshiOutArmorTank, act);
                    return true;
                }
            }
            else if (wasInDj && (in.hmnHitstun > 0 || hmnInDamage))
            {
                yoshiCommitOutcome(st, kYoshiOutArmorBroken, act);
                return true;
            }
            else if (!wasInDj && (in.hmnHitstun > 0 || hmnInDamage) && hmnDmgDelta > 0.0f)
            {
                yoshiCommitOutcome(st, kYoshiOutHitNoArmor, act);
                return true;
            }
            else if (st.cpuSwung != 0u && st.cpuSwingFrame != kCharNoFrame
                     && (in.frame - st.cpuSwingFrame) > kYoshiWhiffTimeout)
            {
                yoshiCommitOutcome(st, kYoshiOutWhiff, act);
                return true;
            }
        }

        // 2. Post-tank counter evaluation: DJC aerial startup (0x33 / 0x62..0x66) + hit confirm.
        if (st.armorTanked != 0u)
        {
            const bool evAir = charDrillHasEvent(in.hmnEvents, in.hmnEventCount, kYoshiStAttackAir);
            const bool validMotion = (in.hmnMotionKind == 0 || yoshiIsAerialMotion(in.hmnMotionKind));
            const bool inDjcAerial = (in.hmnStatus == kYoshiStAttackAir && validMotion) || evAir;

            if (inDjcAerial && st.counterStarted == 0u)
            {
                st.counterStarted = 1u;
                const s32 baseF = st.tankFrame != kCharNoFrame ? st.tankFrame : in.frame;
                st.counterFrame = static_cast<s16>(math::clampi(in.frame - baseF, 1, 999));
                st.counterMotion = yoshiIsAerialMotion(in.hmnMotionKind) ? in.hmnMotionKind : 0;
            }
            else if (st.counterStarted != 0u && st.counterMotion == 0 && yoshiIsAerialMotion(in.hmnMotionKind))
            {
                st.counterMotion = in.hmnMotionKind;
            }

            const bool hitConfirmed = (in.hmnHitDealt != 0u) || (in.cpuHitstun > 0)
                                      || (cpuDmgDelta > 0.0f) || charDrillIsDamageStatus(in.cpuStatus)
                                      || charDrillIsDeadOrOut(in.cpuStatus, in.cpuOutOfPlay);
            if (hitConfirmed && st.counterStarted != 0u)
            {
                st.counterHitConfirmed = 1u;
                st.totalCounters++;
                yoshiCommitOutcome(st, kYoshiOutArmorCounter, act);
                return true;
            }

            if (in.hmnHitstun > 0 || hmnInDamage)
            {
                yoshiCommitOutcome(st, kYoshiOutArmorBroken, act);
                return true;
            }

            if (st.tankFrame != kCharNoFrame && (in.frame - st.tankFrame) > kYoshiCounterWindow)
            {
                yoshiCommitOutcome(st, kYoshiOutArmorTank, act);
                return true;
            }
        }

        return false;
    }
}
}
