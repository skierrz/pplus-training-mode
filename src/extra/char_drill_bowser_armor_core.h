#pragma once

#include <cstdio>
#include <string.h>
#include <types.h>

#include "extra/char_drill_common_core.h"

// Pure C++03 core engine for Bowser & Giga Bowser's Heavy Armor Punish drill
// (Engine E3).
// Verified Project+ 3.2.1b FitKoopa.pac, FitGKoopa.pac, ft_koopa.rel, and
// Knockback.asm:18-54 facts:
//  - ftKind = 0x0B (Bowser, weight 113) & 0x30 (Giga Bowser, weight 140).
//  - Armor modes read live from soDamageModuleImpl::m_noReactionModule
//    (dm + 0x44, active when nr[0x1C] == 0):
//      mode 1 = Super Armor
//      mode 2 = Heavy Armor (tanks when KB <= noReactionTol)
//      mode 4 = Subtractive Armor
//  - Verified Bowser armored moves ONLY:
//      Crouch (0x12, Tol 33), Crawl (0x13/0x14, Tol 50),
//      Dash Attack (0x26, f1..12 Tol 80),
//      Smash Hold (0x2B/0x2E/0x31, Tol 96; LA-Basic[91] -> 80/140/200/Super),
//      Fsmash (0x2C, f8..17 Tol 140+), Usmash (0x32, f7..12 Tol 80+),
//      Dsmash (0x2F, f4..22 Tol 80+), Nair (0x33 sub 0x62, f5..8 Tol 140),
//      Up-Throw (0x3C, f20..49 Tol 80),
//      Down-B (0x115 gnd f1..5 Tol 140 & f38+ Tol 200; air f32+ Tol 200;
//              landing 0x11B f1..4 Tol 140).
//    NO armor on Bowser Tilts, Fair/Bair/Uair/Dair, Side-B, or Up-B (0x114 /
//    0x1D4 is intangibility f1..4).
//  - Giga Bowser carries Heavy (2) + Subtractive (4) across Dash/Run, Tilts,
//    Smashes, Aerials, and Specials.
namespace tm {
namespace extra {
    enum BowserArmorConst {
        kBowserFtBowser = kCdFtBowser,     // 0x0B
        kBowserFtGiga = kCdFtGigaBowser,   // 0x30
        kBowserWeight = 113,
        kBowserGigaWeight = 140,

        kBowserArmorNone = 0,
        kBowserArmorSuper = 1,
        kBowserArmorHeavy = 2,
        kBowserArmorSubtractive = 4,

        kBowserMotionNair = 0x62,
        kBowserMotionFair = 0x63,
        kBowserMotionBair = 0x64,
        kBowserMotionUair = 0x65,
        kBowserMotionDair = 0x66,

        kBowserStSpecialLwLand = 0x11B,
        kBowserVarSmashCharge = 0x1000005B, // LA-Basic[91]

        kBowserTolCrouch = 33,
        kBowserTolCrawl = 50,
        kBowserTolDash = 80,
        kBowserTolSmashHold = 96,
        kBowserTolFsmash = 140,
        kBowserTolNair = 140,
        kBowserTolDownBPeak = 200,

        kBowserCounterWindow = 48,
        kBowserFastPunishMax = 14,
        kBowserWhiffTimeout = 52,
        kBowserApproachCap = 32
    };

    enum BowserCpuAttack {
        kBowserAtkJab = 0,
        kBowserAtkTilt = 1,
        kBowserAtkAerial = 2,
        kBowserAtkSmash = 3,
        kBowserAtkVaried = 4,
        kBowserAtkCount = 5
    };

    enum BowserAttackDelay {
        kBowserDelayOff = 0,
        kBowserDelayVaried = 1,
        kBowserDelayRandom = 2,
        kBowserDelayCount = 3
    };

    enum BowserPctMode {
        kBowserPct0 = 0,
        kBowserPct50 = 1,
        kBowserPct90 = 2,
        kBowserPctNearTol = 3,
        kBowserPctCount = 4
    };

    enum BowserAutoResetMode {
        kBowserResetOnTank = 0,
        kBowserResetAfterPunish = 1,
        kBowserResetManual = 2,
        kBowserResetCount = 3
    };

    enum BowserCpuSwingPhase {
        kBowserCpuWait = 0,
        kBowserCpuApproach = 1,
        kBowserCpuJump = 2,
        kBowserCpuSwing = 3,
        kBowserCpuRecover = 4
    };

    enum BowserArmorOutcome {
        kBowserOutNone = 0,
        kBowserOutArmorPunish = 1, // Tanked via live armor + landed counter-hit (PASS)
        kBowserOutArmorTank = 2,   // Tanked via live armor without follow-up hit (PASS)
        kBowserOutArmorBroken = 3, // Hit during active armor with KB > Tol -> hitstun (FAIL)
        kBowserOutNoArmor = 4,     // Hit outside armored window / unarmored move (FAIL)
        kBowserOutWhiff = 5,       // CPU swung and missed completely (FAIL)
        kBowserOutKo = 6           // Bowser KO'd (FAIL)
    };

    struct BowserArmorConfig {
        u8 cpuAttack;   // BowserCpuAttack
        u8 attackDelay; // BowserAttackDelay
        u8 bowserPct;   // BowserPctMode
        u8 side;        // CharDrillSideChoice
        u8 autoReset;   // BowserAutoResetMode
        u8 pad;
    };

    struct BowserArmorInput {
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
        u8 noReactionActive; // 1 when nr[0x1C] == 0
        u8 noReactionMode;   // 0=None, 1=Super, 2=Heavy, 4=Subtractive
        float noReactionTol; // floatAt(nr, 0x08)
        s32 laBasic91;       // Bowser smash charge tier counter
        float hmnX;
        float hmnY;
        float hmnDamage;
        float cpuX;
        float cpuY;
        float cpuDamage;
        u8 hmnEventCount;
        u8 pad[3];
        CharDrillStatusEvent hmnEvents[kCharMaxEvents];
    };

    struct BowserCpuCmd {
        u8 active;
        u8 resolvedAttack; // kBowserAtkJab..kBowserAtkSmash
        u8 swingPhase;     // BowserCpuSwingPhase
        u8 delayLeft;
        u32 buttons;       // CharDrillBtnMask
        float stickX;
        float stickY;
    };

    struct BowserArmorAction {
        u8 requestWarp;
        u8 applyHmnPercent;
        u8 sfxCue; // CharDrillSfxCue
        u8 pad;
        u32 requestSuppressMask;
        float hmnWarpX;
        float hmnWarpY;
        float hmnWarpLr;
        float hmnTargetPct;
        float cpuWarpX;
        float cpuWarpY;
        float cpuWarpLr;
        BowserCpuCmd cpuCmd;
    };

    struct BowserArmorState {
        u8 phase;            // CharDrillRepPhase
        u8 phaseTimer;
        u8 activeSide;
        u8 resolvedAttack;
        u8 cpuSwingPhase;    // BowserCpuSwingPhase
        u8 cpuDelayLeft;
        u8 cpuStepTimer;
        u8 cpuSwung;
        u8 prevArmorActive;
        u8 prevArmorMode;
        u8 hasPrevDamage;
        u8 armorTanked;
        u8 tankArmorMode;
        u8 lastOutcome;      // BowserArmorOutcome
        s16 tankStatus;
        s16 tankMotion;
        s16 punishFrame;
        u16 streak;
        u16 bestStreak;
        u32 attempts;
        u32 hits;
        u32 totalArmorTanks;
        u32 totalPunishes;
        u32 totalArmorBreaks;
        s32 tankFrame;
        s32 cpuSwingFrame;
        float prevArmorTol;
        float tankArmorTol;
        float prevHmnDamage;
        float prevCpuDamage;
        u32 rng;
        CharDrillPanelB panelB;
    };

    static inline bool bowserIsEligibleFt(int ftKind)
    {
        return ftKind == kBowserFtBowser || ftKind == kBowserFtGiga;
    }

    static inline bool bowserIsValidArmorMode(u8 mode)
    {
        return mode == kBowserArmorSuper
               || mode == kBowserArmorHeavy
               || mode == kBowserArmorSubtractive;
    }

    // Verified P+ 3.2.1b armored move table for Bowser (0x0B) & Giga Bowser (0x30).
    // Strictly returns false for Bowser Tilts, Fair/Bair/Uair/Dair, Side-B, and Up-B.
    static inline bool bowserMoveHasVerifiedArmor(int ftKind, s16 status, s16 motionKind)
    {
        if (!bowserIsEligibleFt(ftKind))
        {
            return false;
        }
        // Shared verified armored moves for both Bowser and Giga Bowser.
        if (status == game::kStatusSquatWait
            || status == game::kStatusSquatF
            || status == game::kStatusSquatB
            || status == game::kStatusAttackDash
            || status == game::kStatusAttackS4Hold
            || status == game::kStatusAttackLw4Hold
            || status == game::kStatusAttackHi4Hold
            || status == game::kStatusAttackS4
            || status == game::kStatusAttackLw4
            || status == game::kStatusAttackHi4
            || status == game::kStatusThrow
            || status == game::kStatusSpecialLw
            || status == 0x119 // Grounded Bowser Bomb
            || status == 0x11A // Air Bowser Bomb
            || status == kBowserStSpecialLwLand)
        {
            return true;
        }
        if (status == game::kStatusAttackAir)
        {
            if (ftKind == kBowserFtGiga)
            {
                return true;
            }
            return motionKind == kBowserMotionNair;
        }
        if (ftKind == kBowserFtGiga)
        {
            return status == game::kStatusDash
                   || status == game::kStatusRun
                   || status == game::kStatusLandingAttackAir
                   || status == game::kStatusAttackS3
                   || status == game::kStatusAttackHi3
                   || status == game::kStatusAttackLw3
                   || status == game::kStatusSpecialN
                   || status == game::kStatusSpecialS
                   || status == 0x11C // Giga Side-B Catch
                   || status == game::kStatusSpecialHi
                   || status == 0x118; // Giga Air Up-B
        }
        return false;
    }

    static inline const char* bowserArmorModeLabel(u8 mode)
    {
        switch (mode)
        {
        case kBowserArmorSuper:       return "Super";
        case kBowserArmorHeavy:       return "Heavy";
        case kBowserArmorSubtractive: return "Light";
        default:                      return "None";
        }
    }

    static inline const char* bowserCpuAttackLabel(u8 atk)
    {
        switch (atk)
        {
        case kBowserAtkJab:    return "Jab";
        case kBowserAtkTilt:   return "Tilt";
        case kBowserAtkAerial: return "Aerial";
        case kBowserAtkSmash:  return "Smash";
        default:               return "Swing";
        }
    }

    static inline const char* bowserMoveShortName(s16 status, s16 motionKind)
    {
        switch (status)
        {
        case game::kStatusSquatWait:     return "Crouch";
        case game::kStatusSquatF:
        case game::kStatusSquatB:        return "Crawl";
        case game::kStatusAttackDash:    return "Dash";
        case game::kStatusAttackS4Hold:
        case game::kStatusAttackLw4Hold:
        case game::kStatusAttackHi4Hold: return "Charge";
        case game::kStatusAttackS4:      return "Fsmash";
        case game::kStatusAttackHi4:     return "Usmash";
        case game::kStatusAttackLw4:     return "Dsmash";
        case game::kStatusThrow:         return "Uthrow";
        case game::kStatusSpecialLw:
        case kBowserStSpecialLwLand:     return "Down-B";
        case game::kStatusAttackAir:
            return motionKind == kBowserMotionNair ? "Nair" : "Air";
        case game::kStatusAttackS3:
        case game::kStatusAttackHi3:
        case game::kStatusAttackLw3:     return "Tilt";
        default:                         return "Move";
        }
    }

    // Standard Brawl/P+ knockback formula evaluated at Bowser (113) or Giga Bowser (140) weight.
    static inline float bowserEstimateKb(int ftKind, float pct, float moveDmg, float bkb, float kbg)
    {
        const float p = math::clampf(charDrillSanitize(pct, 0.0f), 0.0f, 999.0f);
        const float d = math::clampf(charDrillSanitize(moveDmg, 0.0f), 0.0f, 100.0f);
        const float base = math::clampf(charDrillSanitize(bkb, 0.0f), 0.0f, 200.0f);
        const float growth = math::clampf(charDrillSanitize(kbg, 0.0f), 0.0f, 300.0f);
        const int wt = (ftKind == kBowserFtGiga) ? kBowserGigaWeight : kBowserWeight;
        const float wtFactor = 200.0f / static_cast<float>(wt + 100);
        const float term = ((p * 0.1f + p * d * 0.05f) * wtFactor * 1.4f) + 18.0f;
        return term * (growth * 0.01f) + base;
    }

    static inline void bowserArmorDefaults(BowserArmorConfig& cfg)
    {
        cfg.cpuAttack = kBowserAtkVaried;
        cfg.attackDelay = kBowserDelayVaried;
        cfg.bowserPct = kBowserPctNearTol;
        cfg.side = kCharSideRandom;
        cfg.autoReset = kBowserResetAfterPunish;
        cfg.pad = 0u;
    }

    static inline void bowserArmorSanitize(const BowserArmorConfig& raw, BowserArmorConfig& out)
    {
        out.cpuAttack = raw.cpuAttack < kBowserAtkCount ? raw.cpuAttack : static_cast<u8>(kBowserAtkVaried);
        out.attackDelay = raw.attackDelay < kBowserDelayCount ? raw.attackDelay : static_cast<u8>(kBowserDelayVaried);
        out.bowserPct = raw.bowserPct < kBowserPctCount ? raw.bowserPct : static_cast<u8>(kBowserPctNearTol);
        out.side = raw.side < kCharSideCount ? raw.side : static_cast<u8>(kCharSideRandom);
        out.autoReset = raw.autoReset < kBowserResetCount ? raw.autoReset : static_cast<u8>(kBowserResetAfterPunish);
        out.pad = 0u;
    }

    static inline void bowserArmorReset(BowserArmorState& st, u32 seed = 0x424F5753u)
    {
        memset(&st, 0, sizeof(st));
        st.phase = kRepIdle;
        st.tankFrame = kCharNoFrame;
        st.cpuSwingFrame = kCharNoFrame;
        st.rng = seed != 0u ? seed : 0x424F5753u;
    }

    static inline u8 bowserRollAttack(u8 atkMode, u32& rng)
    {
        if (atkMode < kBowserAtkVaried)
        {
            return atkMode;
        }
        return static_cast<u8>(charDrillRandU32(rng, 4u));
    }

    static inline u8 bowserRollDelay(u8 delayMode, u32& rng)
    {
        if (delayMode == kBowserDelayOff) return 0u;
        if (delayMode == kBowserDelayVaried) return static_cast<u8>(charDrillRandU32(rng, 25u)); // 0..24f
        return static_cast<u8>(charDrillRandU32(rng, 43u));                                      // 0..42f
    }

    // Calibrates Bowser starting % near Heavy Armor thresholds (Tol 80..140 at wt 113 / 140).
    static inline float bowserRollPercent(int ftKind, u8 pctMode, u8 resolvedAttack, u32& rng)
    {
        if (pctMode == kBowserPct0) return 0.0f;
        if (pctMode == kBowserPct50) return 50.0f;
        if (pctMode == kBowserPct90) return 90.0f;

        static const u8 kNearTol[4][2] = {
            {120u, 160u}, // Jab
            { 80u, 120u}, // Tilt
            { 55u,  95u}, // Aerial
            { 30u,  65u}  // Smash
        };
        const u8 idx = resolvedAttack < 4u ? resolvedAttack : 1u;
        const u32 bonus = (ftKind == kBowserFtGiga) ? 15u : 0u;
        const u32 lo = kNearTol[idx][0] + bonus;
        const u32 hi = kNearTol[idx][1] + bonus;
        const u32 steps = ((hi - lo) / 5u) + 1u;
        return static_cast<float>(lo + charDrillRandU32(rng, steps) * 5u);
    }

    static inline void bowserArmorFormatPanelB(BowserArmorState& st)
    {
        char val0[kCharPanelValueBuf];
        char val1[kCharPanelValueBuf];
        char val2[kCharPanelValueBuf];
        u8 g0 = kCharGradeNeutral;
        u8 g1 = kCharGradeNeutral;
        u8 g2 = st.streak > 0u ? static_cast<u8>(kCharGradeEmerald) : static_cast<u8>(kCharGradeNeutral);

        const char* row1Label = "Guard";
        switch (st.lastOutcome)
        {
        case kBowserOutArmorPunish:
            row1Label = "Counter";
            snprintf(val0, sizeof(val0), "Punish!");
            snprintf(val1, sizeof(val1), "%s f%d",
                     bowserMoveShortName(st.tankStatus, st.tankMotion),
                     math::clampi(static_cast<int>(st.punishFrame), 0, 99));
            g0 = kCharGradeEmerald;
            g1 = st.punishFrame <= kBowserFastPunishMax
                     ? static_cast<u8>(kCharGradeEmerald)
                     : static_cast<u8>(kCharGradeGold);
            break;
        case kBowserOutArmorTank:
            row1Label = "Guard";
            snprintf(val0, sizeof(val0), "Tanked!");
            if (st.tankArmorMode == kBowserArmorSuper)
            {
                snprintf(val1, sizeof(val1), "Super");
            }
            else
            {
                const int tolI = math::clampFloatToS32(st.tankArmorTol + 0.5f, 0, 999);
                snprintf(val1, sizeof(val1), "%s %d", bowserArmorModeLabel(st.tankArmorMode), tolI);
            }
            g0 = kCharGradeGold;
            g1 = kCharGradeEmerald;
            break;
        case kBowserOutArmorBroken:
            row1Label = "Limit";
            snprintf(val0, sizeof(val0), "Broken");
            if (st.tankArmorTol > 0.5f)
            {
                const int tolI = math::clampFloatToS32(st.tankArmorTol + 0.5f, 1, 999);
                snprintf(val1, sizeof(val1), "Over %d KB", tolI);
            }
            else
            {
                snprintf(val1, sizeof(val1), "Exceeded");
            }
            g0 = kCharGradeRed;
            g1 = kCharGradeRed;
            break;
        case kBowserOutNoArmor:
            row1Label = "Incoming";
            snprintf(val0, sizeof(val0), "No Armor");
            snprintf(val1, sizeof(val1), "vs %s", bowserCpuAttackLabel(st.resolvedAttack));
            g0 = kCharGradeRed;
            g1 = kCharGradeNeutral;
            break;
        case kBowserOutWhiff:
            snprintf(val0, sizeof(val0), "Whiffed");
            snprintf(val1, sizeof(val1), "--");
            g0 = kCharGradeGold;
            g1 = kCharGradeNeutral;
            break;
        case kBowserOutKo:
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
        charDrillPanelSetRow(st.panelB, 1, row1Label, val1, g1);
        charDrillPanelSetRow(st.panelB, 2, "Streak", val2, g2);
        charDrillPanelCommit(st.panelB);
    }

    static inline void bowserPrepareSetup(BowserArmorState& st, const BowserArmorConfig& cfg,
                                          const StageGeometry& geom, int ftKind, BowserArmorAction& act)
    {
        CharDrillStageBounds b;
        charDrillStageBounds(geom, b);

        st.activeSide = charDrillResolveSide(cfg.side, st.rng);
        st.resolvedAttack = bowserRollAttack(cfg.cpuAttack, st.rng);
        st.cpuSwingPhase = kBowserCpuWait;
        st.cpuDelayLeft = bowserRollDelay(cfg.attackDelay, st.rng);
        st.cpuStepTimer = 0u;
        st.cpuSwung = 0u;
        st.prevArmorActive = 0u;
        st.prevArmorMode = kBowserArmorNone;
        st.prevArmorTol = 0.0f;
        st.armorTanked = 0u;
        st.tankArmorMode = kBowserArmorNone;
        st.tankArmorTol = 0.0f;
        st.tankStatus = 0;
        st.tankMotion = 0;
        st.punishFrame = 0;
        st.tankFrame = kCharNoFrame;
        st.cpuSwingFrame = kCharNoFrame;

        const float pct = bowserRollPercent(ftKind, cfg.bowserPct, st.resolvedAttack, st.rng);
        st.prevHmnDamage = pct;
        st.prevCpuDamage = 0.0f;
        st.hasPrevDamage = 1u;

        const float midX = 0.5f * (b.leftX + b.rightX);
        const float span = math::minf(16.0f, (b.rightX - b.leftX) * 0.22f);
        const float anchor = midX + charDrillRandRange(st.rng, -span, span);
        const float gap = (ftKind == kBowserFtGiga) ? 24.0f : 18.0f;
        const float dir = (st.activeSide == kCharSideRight) ? 1.0f : -1.0f;

        act.hmnWarpX = math::clampf(anchor - dir * (gap * 0.5f), b.leftX + 14.0f, b.rightX - 14.0f);
        act.cpuWarpX = math::clampf(act.hmnWarpX + dir * gap, b.leftX + 12.0f, b.rightX - 12.0f);
        act.hmnWarpY = b.floorY;
        act.cpuWarpY = b.floorY;
        act.hmnWarpLr = dir;
        act.cpuWarpLr = -dir;
        act.requestWarp = 1u;
        act.applyHmnPercent = 1u;
        act.hmnTargetPct = pct;
        act.requestSuppressMask = kCdBtnAllAction;

        st.phase = kRepSetup;
        st.phaseTimer = static_cast<u8>(kCharSetupSettleFrames);
    }

    static inline void bowserStepCpuCadence(BowserArmorState& st, const CharDrillStageBounds& b,
                                            const BowserArmorInput& in, BowserCpuCmd& cmd)
    {
        memset(&cmd, 0, sizeof(cmd));
        cmd.active = 1u;
        cmd.resolvedAttack = st.resolvedAttack;
        cmd.swingPhase = st.cpuSwingPhase;
        cmd.delayLeft = st.cpuDelayLeft;

        if (st.armorTanked != 0u)
        {
            st.cpuSwingPhase = kBowserCpuRecover;
            cmd.swingPhase = st.cpuSwingPhase;
            return;
        }

        const float cpuX = charDrillSanitize(in.cpuX, 0.0f);
        const float dx = charDrillSanitize(in.hmnX, 0.0f) - cpuX;
        const float dirToBowser = (dx >= 0.0f) ? 1.0f : -1.0f;
        const float distX = math::absf(dx);
        const float strikeRange = (in.ftKind == kBowserFtGiga) ? 28.0f : 22.0f;
        const bool atStageEdge = (dirToBowser > 0.0f && cpuX >= b.rightX - 5.0f)
                                 || (dirToBowser < 0.0f && cpuX <= b.leftX + 5.0f);

        if (st.cpuSwingPhase == kBowserCpuWait)
        {
            if (st.cpuDelayLeft > 0u)
            {
                st.cpuDelayLeft--;
                cmd.delayLeft = st.cpuDelayLeft;
                return;
            }
            if (distX > strikeRange && !atStageEdge)
            {
                st.cpuSwingPhase = kBowserCpuApproach;
                st.cpuStepTimer = 0u;
            }
            else if (st.resolvedAttack == kBowserAtkAerial)
            {
                st.cpuSwingPhase = kBowserCpuJump;
                st.cpuStepTimer = 0u;
            }
            else
            {
                st.cpuSwingPhase = kBowserCpuSwing;
                st.cpuStepTimer = 0u;
            }
        }

        if (st.cpuSwingPhase == kBowserCpuApproach)
        {
            cmd.stickX = atStageEdge ? 0.0f : (dirToBowser * 0.85f);
            st.cpuStepTimer++;
            if (distX <= strikeRange || atStageEdge || st.cpuStepTimer >= kBowserApproachCap)
            {
                st.cpuSwingPhase = (st.resolvedAttack == kBowserAtkAerial)
                                       ? static_cast<u8>(kBowserCpuJump)
                                       : static_cast<u8>(kBowserCpuSwing);
                st.cpuStepTimer = 0u;
            }
            cmd.swingPhase = st.cpuSwingPhase;
            return;
        }

        if (st.cpuSwingPhase == kBowserCpuJump)
        {
            if (st.cpuStepTimer == 0u)
            {
                cmd.buttons = kCdBtnJump;
            }
            cmd.stickX = atStageEdge ? 0.0f : (dirToBowser * 0.55f);
            st.cpuStepTimer++;
            if (st.cpuStepTimer >= 5u || in.cpuAirborne != 0u)
            {
                st.cpuSwingPhase = kBowserCpuSwing;
                st.cpuStepTimer = 0u;
            }
            cmd.swingPhase = st.cpuSwingPhase;
            return;
        }

        if (st.cpuSwingPhase == kBowserCpuSwing)
        {
            cmd.buttons = kCdBtnAttack;
            if (st.resolvedAttack == kBowserAtkTilt)
            {
                cmd.stickX = dirToBowser * 0.65f;
            }
            else if (st.resolvedAttack == kBowserAtkAerial)
            {
                cmd.stickX = dirToBowser * 0.85f;
            }
            else if (st.resolvedAttack == kBowserAtkSmash)
            {
                cmd.stickX = dirToBowser * 1.0f;
            }
            if (st.cpuSwung == 0u)
            {
                st.cpuSwung = 1u;
                st.cpuSwingFrame = in.frame;
            }
            st.cpuStepTimer++;
            const u8 holdLen = (st.resolvedAttack == kBowserAtkJab) ? 3u : 4u;
            if (st.cpuStepTimer >= holdLen)
            {
                st.cpuSwingPhase = kBowserCpuRecover;
                st.cpuStepTimer = 0u;
            }
            cmd.swingPhase = st.cpuSwingPhase;
            return;
        }

        cmd.swingPhase = kBowserCpuRecover;
    }

    static inline void bowserCommitOutcome(BowserArmorState& st, u8 outcome, BowserArmorAction& act)
    {
        const bool pass = (outcome == kBowserOutArmorPunish || outcome == kBowserOutArmorTank);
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
            if (outcome == kBowserOutArmorBroken)
            {
                st.totalArmorBreaks++;
            }
            st.streak = 0u;
            act.sfxCue = kCharSfxMiss;
        }
        bowserArmorFormatPanelB(st);
        st.phase = kRepResult;
        st.phaseTimer = static_cast<u8>(kCharResultBeatFrames);
    }

    // Steps one live gameplay frame of Bowser & Giga Bowser's Heavy Armor Punish FSM.
    // Returns true on the exact frame a rep outcome commits.
    static inline bool bowserArmorStep(BowserArmorState& st, const BowserArmorConfig& rawCfg,
                                       const StageGeometry& geom, const BowserArmorInput& in,
                                       BowserArmorAction& act)
    {
        memset(&act, 0, sizeof(act));
        BowserArmorConfig cfg;
        bowserArmorSanitize(rawCfg, cfg);

        charDrillPanelTick(st.panelB);

        if (!bowserIsEligibleFt(in.ftKind))
        {
            return false;
        }

        if (in.manualReset != 0u)
        {
            bowserPrepareSetup(st, cfg, geom, in.ftKind, act);
            return false;
        }

        if (st.phase == kRepIdle)
        {
            bowserPrepareSetup(st, cfg, geom, in.ftKind, act);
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
                if (cfg.autoReset != kBowserResetManual)
                {
                    st.phase = kRepReset;
                    st.phaseTimer = static_cast<u8>(kCharResetBeatFrames);
                }
                else
                {
                    st.phase = kRepActive;
                    st.armorTanked = 0u;
                    st.cpuSwung = 0u;
                    st.cpuStepTimer = 0u;
                    st.prevArmorActive = 0u;
                    st.prevArmorMode = kBowserArmorNone;
                    st.prevArmorTol = 0.0f;
                    st.tankArmorMode = kBowserArmorNone;
                    st.tankArmorTol = 0.0f;
                    st.tankStatus = 0;
                    st.tankMotion = 0;
                    st.punishFrame = 0;
                    st.tankFrame = kCharNoFrame;
                    st.cpuSwingFrame = kCharNoFrame;
                    st.cpuSwingPhase = kBowserCpuWait;
                    st.cpuDelayLeft = bowserRollDelay(cfg.attackDelay, st.rng);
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
                bowserPrepareSetup(st, cfg, geom, in.ftKind, act);
            }
            return false;
        }

        // kRepActive
        if (charDrillIsDeadOrOut(in.hmnStatus, in.hmnOutOfPlay))
        {
            bowserCommitOutcome(st, kBowserOutKo, act);
            return true;
        }
        if (st.armorTanked == 0u && charDrillIsDeadOrOut(in.cpuStatus, in.cpuOutOfPlay))
        {
            if (cfg.autoReset != kBowserResetManual)
            {
                st.phase = kRepReset;
                st.phaseTimer = static_cast<u8>(kCharResetBeatFrames);
            }
            else
            {
                st.cpuSwingPhase = kBowserCpuWait;
                st.cpuSwung = 0u;
                st.cpuStepTimer = 0u;
                st.cpuDelayLeft = 18u;
            }
            return false;
        }

        CharDrillStageBounds b;
        charDrillStageBounds(geom, b);
        bowserStepCpuCadence(st, b, in, act.cpuCmd);

        const float curHmnDmg = charDrillSanitize(in.hmnDamage, st.prevHmnDamage);
        const float curCpuDmg = charDrillSanitize(in.cpuDamage, st.prevCpuDamage);
        const float hmnDmgDelta = st.hasPrevDamage != 0u ? (curHmnDmg - st.prevHmnDamage) : 0.0f;
        const float cpuDmgDelta = st.hasPrevDamage != 0u ? (curCpuDmg - st.prevCpuDamage) : 0.0f;

        const bool liveArmorNow = (in.noReactionActive != 0u)
                                  && bowserIsValidArmorMode(in.noReactionMode)
                                  && bowserMoveHasVerifiedArmor(in.ftKind, in.hmnStatus, in.hmnMotionKind);
        const float liveTol = charDrillSanitize(in.noReactionTol, 0.0f);
        const bool wasArmored = (st.prevArmorActive != 0u) || liveArmorNow;
        const bool hmnInDamage = charDrillIsDamageStatus(in.hmnStatus);

        const u8 effPrevMode = liveArmorNow ? in.noReactionMode : st.prevArmorMode;
        const float effPrevTol = liveArmorNow ? liveTol : st.prevArmorTol;

        st.prevHmnDamage = curHmnDmg;
        st.prevCpuDamage = curCpuDmg;
        st.hasPrevDamage = 1u;
        st.prevArmorActive = liveArmorNow ? 1u : 0u;
        st.prevArmorMode = liveArmorNow ? in.noReactionMode : static_cast<u8>(kBowserArmorNone);
        st.prevArmorTol = liveArmorNow ? liveTol : 0.0f;

        const bool hitConfirmed = (in.hmnHitDealt != 0u) || (in.cpuHitstun > 0)
                                  || (cpuDmgDelta > 0.0f) || charDrillIsDamageStatus(in.cpuStatus)
                                  || charDrillIsDeadOrOut(in.cpuStatus, in.cpuOutOfPlay);

        // 1. Pre-tank evaluation: live m_noReactionModule tank vs armor break vs unarmored hit.
        if (st.armorTanked == 0u)
        {
            if (liveArmorNow && hmnDmgDelta > 0.0f && in.hmnHitstun <= 0 && !hmnInDamage)
            {
                st.armorTanked = 1u;
                st.tankFrame = in.frame;
                st.tankArmorMode = in.noReactionMode;
                st.tankArmorTol = liveTol;
                st.tankStatus = in.hmnStatus;
                st.tankMotion = in.hmnMotionKind;
                st.totalArmorTanks++;

                if (hitConfirmed)
                {
                    st.punishFrame = 0;
                    st.totalPunishes++;
                    bowserCommitOutcome(st, kBowserOutArmorPunish, act);
                    return true;
                }
                if (cfg.autoReset == kBowserResetOnTank)
                {
                    bowserCommitOutcome(st, kBowserOutArmorTank, act);
                    return true;
                }
            }
            else if (wasArmored && (in.hmnHitstun > 0 || hmnInDamage) && hmnDmgDelta > 0.0f)
            {
                st.tankArmorMode = effPrevMode;
                st.tankArmorTol = effPrevTol;
                bowserCommitOutcome(st, kBowserOutArmorBroken, act);
                return true;
            }
            else if (!wasArmored && (in.hmnHitstun > 0 || hmnInDamage) && hmnDmgDelta > 0.0f)
            {
                bowserCommitOutcome(st, kBowserOutNoArmor, act);
                return true;
            }
            else if (st.cpuSwung != 0u && st.cpuSwingFrame != kCharNoFrame
                     && (in.frame - st.cpuSwingFrame) > kBowserWhiffTimeout)
            {
                bowserCommitOutcome(st, kBowserOutWhiff, act);
                return true;
            }
        }
        else
        {
            // 2. Post-tank counter-hit window.
            if (hitConfirmed)
            {
                const s32 baseF = st.tankFrame != kCharNoFrame ? st.tankFrame : in.frame;
                st.punishFrame = static_cast<s16>(math::clampi(in.frame - baseF, 0, 999));
                st.totalPunishes++;
                bowserCommitOutcome(st, kBowserOutArmorPunish, act);
                return true;
            }
            if (in.hmnHitstun > 0 || hmnInDamage)
            {
                bowserCommitOutcome(st, kBowserOutArmorBroken, act);
                return true;
            }
            if (st.tankFrame != kCharNoFrame && (in.frame - st.tankFrame) > kBowserCounterWindow)
            {
                bowserCommitOutcome(st, kBowserOutArmorTank, act);
                return true;
            }
        }

        return false;
    }
}
}
