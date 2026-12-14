#pragma once

#include <cstdio>
#include <string.h>
#include <types.h>

#include "extra/char_drill_common_core.h"

// Pure C++03 core engine for Luigi's Misfire Store Reaction drill (Engine E4).
// Verified Project+ 3.2.1b FitLuigi.pac mechanics:
//  - ftKind = 0x08 (Luigi).
//  - Green Missile: 0x113 Start -> 0x117 Charge Hold (green prime flash when
//    LA-Basic[91] >= 7 && LA-Bit[113] == 0) -> 0x118 Launch (subaction 0x1D2
//    normal / stored vs 0x1D3 misfire fired).
//  - Work vars: LA-Basic[91] (0x1000005B) deterministic misfire counter (0..7),
//    LA-Basic[92] (0x1000005C) misfire damage (27 / 24 / 21 / 18 / 15%, drops
//    by 3 on each Shield store down to 15), LA-Bit[113] (0x12000071) stored bit.
namespace tm {
namespace extra {
    enum LuigiMisfireConst {
        kLuigiFtKind = kCdFtLuigi,
        kLuigiStStart = 0x113,       // SpecialSStart / SpecialAirSStart
        kLuigiStHold = 0x117,        // SpecialSHold / SpecialAirSHold
        kLuigiStLaunch = 0x118,      // SpecialS launch (0x1D2 normal vs 0x1D3 misfire)
        kLuigiStEnd = 0x119,         // SpecialSEnd / SpecialAirSEnd
        kLuigiStWallEnd = 0x11A,     // SpecialSWallEnd
        kLuigiSubNormal = 0x1D2,
        kLuigiSubMisfire = 0x1D3,

        kLuigiVarCount = 0x1000005B, // LA-Basic[91]
        kLuigiVarPower = 0x1000005C, // LA-Basic[92]
        kLuigiVarStored = 0x12000071,// LA-Bit[113]

        kLuigiCounterMin = 4,
        kLuigiCounterPrimed = 7,
        kLuigiPowerTierCount = 5,
        kLuigiFastReactMax = 16      // <= 16f reaction grades Emerald, > 16f Gold
    };

    enum LuigiPrimeRate {
        kLuigiPrimeRealistic = 0, // 1 in 4 (uniform 4..7)
        kLuigiPrimeHalf = 1,      // 1 in 2 (50% 7, 50% 4..6)
        kLuigiPrimeAlways = 2,    // Always 7
        kLuigiPrimeRateCount = 3
    };

    enum LuigiDrillMode {
        kLuigiModeStoreOnFlash = 0,
        kLuigiModeStoreAndRelease = 1,
        kLuigiModeRecoveryStore = 2,
        kLuigiModeCount = 3
    };

    enum LuigiPositionMode {
        kLuigiPosCenter = 0,
        kLuigiPosOffstage = 1,
        kLuigiPosCount = 2
    };

    enum LuigiMisfireOutcome {
        kLuigiOutNone = 0,
        kLuigiOutStored = 1,       // Primed + Shield Store (LA-Bit[113] == 1)
        kLuigiOutDecoyClean = 2,   // Decoy (< 7) launched cleanly without false shield
        kLuigiOutMisfireFired = 3, // Primed + misfire fired (0x1D3 or counter>=7 & !bit113)
        kLuigiOutFalseShield = 4,  // Pressed Shield during charge when counter < 7
        kLuigiOutKo = 5            // Out of play / KO during active rep
    };

    struct LuigiMisfireConfig {
        u8 primeRate;   // LuigiPrimeRate
        u8 mode;        // LuigiDrillMode
        u8 storePower;  // 0..4 -> 27 / 24 / 21 / 18 / 15%
        u8 position;    // LuigiPositionMode
        u8 side;        // CharDrillSideChoice
        u8 autoReset;   // 0 = Manual, 1 = Auto
    };

    struct LuigiMisfireInput {
        s32 frame;
        int ftKind;
        s16 status;
        s16 motionKind;
        u8 airborne;
        u8 outOfPlay;
        u8 manualReset;
        u8 pad0;
        s32 laBasic91; // live LA-Basic[91] misfire counter
        s32 laBasic92; // live LA-Basic[92] misfire damage (27..15)
        u8 laBit113;   // live LA-Bit[113] misfire stored flag
        u8 eventCount;
        u8 pad1[2];
        u32 buttons;
        u32 triggerButtons;
        float x;
        float y;
        CharDrillStatusEvent events[kCharMaxEvents];
    };

    struct LuigiMisfireAction {
        u8 requestWarp;
        u8 warpAirborne;
        u8 writeWorkVars;
        u8 sfxCue; // CharDrillSfxCue
        u32 requestSuppressMask;
        float warpX;
        float warpY;
        float warpLr;
        s32 setLaBasic91;
        s32 setLaBasic92;
        u8 setLaBit113;
        u8 pad[3];
    };

    struct LuigiMisfireState {
        u8 phase;            // CharDrillRepPhase
        u8 phaseTimer;
        u8 activeSide;
        u8 primedAtSetup;
        u8 sawCharge;
        u8 sawPrimeFlash;
        u8 sawStoreInCharge;
        u8 sawStoreLaunch;
        u8 prevLaBit113;
        u8 lastOutcome;      // LuigiMisfireOutcome
        u8 lastPowerPct;     // 27 / 24 / 21 / 18 / 15
        u8 lastCounter;      // 4..7
        u8 pad0;
        s16 lastReactFrames; // reaction frames from prime flash to store/launch
        u16 streak;
        u16 bestStreak;
        u32 attempts;
        u32 hits;
        u32 stores;
        u32 misfiresFired;
        u32 falseShields;
        s32 primeFrame;
        s32 chargeStartFrame;
        s32 storeFrame;
        u32 prevButtons;
        u32 rng;
        s32 setupCounter;
        s32 setupPower;
        CharDrillPanelB panelB;
    };

    static inline s32 luigiPowerForTier(u8 tier)
    {
        static const s8 kPower[kLuigiPowerTierCount] = {27, 24, 21, 18, 15};
        return tier < kLuigiPowerTierCount ? static_cast<s32>(kPower[tier]) : 27;
    }

    static inline u8 luigiClampPowerPct(s32 raw, u8 fallbackTier)
    {
        if (raw <= 0)
        {
            return static_cast<u8>(luigiPowerForTier(fallbackTier));
        }
        if (raw >= 26) return 27u;
        if (raw >= 23) return 24u;
        if (raw >= 20) return 21u;
        if (raw >= 17) return 18u;
        return 15u;
    }

    static inline void luigiMisfireDefaults(LuigiMisfireConfig& cfg)
    {
        cfg.primeRate = kLuigiPrimeRealistic;
        cfg.mode = kLuigiModeStoreOnFlash;
        cfg.storePower = 0u; // 27%
        cfg.position = kLuigiPosCenter;
        cfg.side = kCharSideRight;
        cfg.autoReset = 1u;
    }

    static inline void luigiMisfireSanitize(const LuigiMisfireConfig& raw, LuigiMisfireConfig& out)
    {
        out.primeRate = raw.primeRate < kLuigiPrimeRateCount ? raw.primeRate : static_cast<u8>(kLuigiPrimeRealistic);
        out.mode = raw.mode < kLuigiModeCount ? raw.mode : static_cast<u8>(kLuigiModeStoreOnFlash);
        out.storePower = raw.storePower < kLuigiPowerTierCount ? raw.storePower : 0u;
        out.position = raw.position < kLuigiPosCount ? raw.position : static_cast<u8>(kLuigiPosCenter);
        out.side = raw.side < kCharSideCount ? raw.side : static_cast<u8>(kCharSideRight);
        out.autoReset = raw.autoReset != 0u ? 1u : 0u;
    }

    static inline s32 luigiRollCounter(u8 primeRate, u32& rng)
    {
        if (primeRate == kLuigiPrimeAlways)
        {
            return kLuigiCounterPrimed;
        }
        if (primeRate == kLuigiPrimeHalf)
        {
            if ((charDrillNextRng(rng) & 1u) != 0u)
            {
                return kLuigiCounterPrimed;
            }
            return kLuigiCounterMin + static_cast<s32>(charDrillRandU32(rng, 3u)); // 4, 5, or 6
        }
        // Realistic 1 in 4 across 4..7.
        return kLuigiCounterMin + static_cast<s32>(charDrillRandU32(rng, 4u));
    }

    static inline void luigiMisfireReset(LuigiMisfireState& st, u32 seed = 0x4C554947u)
    {
        memset(&st, 0, sizeof(st));
        st.phase = kRepIdle;
        st.primeFrame = kCharNoFrame;
        st.chargeStartFrame = kCharNoFrame;
        st.storeFrame = kCharNoFrame;
        st.rng = seed != 0u ? seed : 0x4C554947u;
        st.lastPowerPct = 27u;
    }

    static inline void luigiMisfireFormatPanelB(LuigiMisfireState& st)
    {
        char val0[kCharPanelValueBuf];
        char val1[kCharPanelValueBuf];
        char val2[kCharPanelValueBuf];
        u8 g0 = kCharGradeNeutral;
        u8 g1 = kCharGradeNeutral;
        u8 g2 = st.streak > 0u ? static_cast<u8>(kCharGradeEmerald) : static_cast<u8>(kCharGradeNeutral);

        switch (st.lastOutcome)
        {
        case kLuigiOutStored:
            snprintf(val0, sizeof(val0), "Stored!");
            snprintf(val1, sizeof(val1), "%df (%u%%)", static_cast<int>(st.lastReactFrames),
                     static_cast<unsigned>(st.lastPowerPct));
            g0 = kCharGradeEmerald;
            g1 = st.lastReactFrames <= kLuigiFastReactMax ? static_cast<u8>(kCharGradeEmerald)
                                                          : static_cast<u8>(kCharGradeGold);
            break;
        case kLuigiOutDecoyClean:
            snprintf(val0, sizeof(val0), "Normal Missile");
            snprintf(val1, sizeof(val1), "Decoy (%u/7)", static_cast<unsigned>(st.lastCounter));
            g0 = kCharGradeGold;
            g1 = kCharGradeNeutral;
            break;
        case kLuigiOutMisfireFired:
            snprintf(val0, sizeof(val0), "Misfire Fired");
            snprintf(val1, sizeof(val1), "Missed (%u%%)", static_cast<unsigned>(st.lastPowerPct));
            g0 = kCharGradeRed;
            g1 = kCharGradeRed;
            break;
        case kLuigiOutFalseShield:
            snprintf(val0, sizeof(val0), "False Shield");
            snprintf(val1, sizeof(val1), "Decoy (%u/7)", static_cast<unsigned>(st.lastCounter));
            g0 = kCharGradeRed;
            g1 = kCharGradeRed;
            break;
        case kLuigiOutKo:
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

        charDrillPanelSetRow(st.panelB, 0, "Result", val0, g0);
        charDrillPanelSetRow(st.panelB, 1, "React", val1, g1);
        charDrillPanelSetRow(st.panelB, 2, "Streak", val2, g2);
        charDrillPanelCommit(st.panelB);
    }

    static inline void luigiPrepareSetup(LuigiMisfireState& st, const LuigiMisfireConfig& cfg,
                                         const StageGeometry& geom, LuigiMisfireAction& act)
    {
        CharDrillStageBounds b;
        charDrillStageBounds(geom, b);

        st.activeSide = charDrillResolveSide(cfg.side, st.rng);
        st.setupCounter = luigiRollCounter(cfg.primeRate, st.rng);
        st.setupPower = luigiPowerForTier(cfg.storePower);
        st.primedAtSetup = st.setupCounter >= kLuigiCounterPrimed ? 1u : 0u;
        st.sawCharge = 0u;
        st.sawPrimeFlash = 0u;
        st.sawStoreInCharge = 0u;
        st.sawStoreLaunch = 0u;
        st.primeFrame = kCharNoFrame;
        st.chargeStartFrame = kCharNoFrame;
        st.storeFrame = kCharNoFrame;

        const bool offstage = (cfg.position == kLuigiPosOffstage || cfg.mode == kLuigiModeRecoveryStore);
        const float midX = 0.5f * (b.leftX + b.rightX);
        if (offstage)
        {
            const bool rightSide = (st.activeSide == kCharSideRight);
            const float ledgeX = rightSide ? b.rightX : b.leftX;
            const float ledgeY = rightSide ? b.rightY : b.leftY;
            const float outDir = rightSide ? 1.0f : -1.0f;
            const float avail = rightSide ? (b.blastR - ledgeX - 24.0f) : (ledgeX - b.blastL - 24.0f);
            const float hiD = math::minf(68.0f, math::maxf(avail, 16.0f));
            const float loD = math::minf(40.0f, hiD * 0.65f);
            act.warpX = math::clampf(ledgeX + outDir * charDrillRandRange(st.rng, loD, hiD),
                                     b.blastL + 20.0f, b.blastR - 20.0f);
            const float loY = math::maxf(b.blastB + 30.0f, ledgeY - 22.0f);
            const float hiY = math::minf(b.blastT - 30.0f, ledgeY + 12.0f);
            act.warpY = math::clampf(charDrillRandRange(st.rng, loY, hiY), b.blastB + 24.0f, b.blastT - 24.0f);
            act.warpLr = -outDir; // face toward stage
            act.warpAirborne = 1u;
        }
        else
        {
            const float halfSpan = math::minf(18.0f, (b.rightX - b.leftX) * 0.25f);
            act.warpX = math::clampf(midX + charDrillRandRange(st.rng, -halfSpan, halfSpan),
                                     b.leftX + 12.0f, b.rightX - 12.0f);
            act.warpY = b.floorY;
            act.warpLr = (st.activeSide == kCharSideLeft) ? -1.0f : 1.0f;
            act.warpAirborne = 0u;
        }

        act.requestWarp = 1u;
        act.writeWorkVars = 1u;
        act.setLaBasic91 = st.setupCounter;
        act.setLaBasic92 = st.setupPower;
        act.setLaBit113 = 0u;
        act.requestSuppressMask = kCdBtnAllAction;

        st.phase = kRepSetup;
        st.phaseTimer = static_cast<u8>(kCharSetupSettleFrames);
    }

    static inline void luigiCommitOutcome(LuigiMisfireState& st, u8 outcome, s16 reactFrames,
                                          u8 powerPct, u8 counterVal, LuigiMisfireAction& act)
    {
        const bool pass = (outcome == kLuigiOutStored || outcome == kLuigiOutDecoyClean);
        st.lastOutcome = outcome;
        st.lastReactFrames = reactFrames;
        st.lastPowerPct = powerPct;
        st.lastCounter = counterVal;
        st.attempts++;
        if (pass)
        {
            st.hits++;
            if (outcome == kLuigiOutStored)
            {
                st.stores++;
            }
            drillBumpStreak(st.streak, st.bestStreak);
            act.sfxCue = kCharSfxSuccess;
        }
        else
        {
            if (outcome == kLuigiOutMisfireFired)
            {
                st.misfiresFired++;
            }
            else if (outcome == kLuigiOutFalseShield)
            {
                st.falseShields++;
            }
            st.streak = 0u;
            act.sfxCue = kCharSfxMiss;
        }
        luigiMisfireFormatPanelB(st);
        st.phase = kRepResult;
        st.phaseTimer = static_cast<u8>(kCharResultBeatFrames);
    }

    // Steps one live gameplay frame of Luigi's Misfire Store Reaction FSM.
    // Returns true on the exact frame a rep outcome commits.
    static inline bool luigiMisfireStep(LuigiMisfireState& st, const LuigiMisfireConfig& rawCfg,
                                        const StageGeometry& geom, const LuigiMisfireInput& in,
                                        LuigiMisfireAction& act)
    {
        memset(&act, 0, sizeof(act));
        LuigiMisfireConfig cfg;
        luigiMisfireSanitize(rawCfg, cfg);

        charDrillPanelTick(st.panelB);

        if (in.ftKind != kLuigiFtKind)
        {
            st.prevButtons = in.buttons;
            st.prevLaBit113 = in.laBit113;
            return false;
        }

        const u32 rising = in.triggerButtons != 0u ? in.triggerButtons : (in.buttons & ~st.prevButtons);

        if (in.manualReset != 0u)
        {
            luigiPrepareSetup(st, cfg, geom, act);
            st.prevButtons = in.buttons;
            st.prevLaBit113 = in.laBit113;
            return false;
        }

        if (st.phase == kRepIdle)
        {
            luigiPrepareSetup(st, cfg, geom, act);
            st.prevButtons = in.buttons;
            st.prevLaBit113 = in.laBit113;
            return false;
        }

        if (st.phase == kRepSetup)
        {
            act.requestSuppressMask = kCdBtnGuard | kCdBtnSpecial;
            if (st.phaseTimer > 0u)
            {
                st.phaseTimer--;
            }
            if (st.phaseTimer == 0u)
            {
                st.phase = kRepActive;
            }
            st.prevButtons = in.buttons;
            st.prevLaBit113 = in.laBit113;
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
                    st.sawCharge = 0u;
                    st.sawPrimeFlash = 0u;
                    st.sawStoreInCharge = 0u;
                    st.sawStoreLaunch = 0u;
                    st.primeFrame = kCharNoFrame;
                    st.chargeStartFrame = kCharNoFrame;
                    st.storeFrame = kCharNoFrame;
                }
            }
            st.prevButtons = in.buttons;
            st.prevLaBit113 = in.laBit113;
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
                luigiPrepareSetup(st, cfg, geom, act);
            }
            st.prevButtons = in.buttons;
            st.prevLaBit113 = in.laBit113;
            return false;
        }

        // kRepActive
        if (charDrillIsDeadOrOut(in.status, in.outOfPlay))
        {
            luigiCommitOutcome(st, kLuigiOutKo, 0, luigiClampPowerPct(in.laBasic92, cfg.storePower),
                               static_cast<u8>(math::clampi(in.laBasic91, 0, 7)), act);
            st.prevButtons = in.buttons;
            st.prevLaBit113 = in.laBit113;
            return true;
        }

        const bool evStart = charDrillHasEvent(in.events, in.eventCount, kLuigiStStart);
        const bool evHold = charDrillHasEvent(in.events, in.eventCount, kLuigiStHold);
        const bool evLaunch = charDrillHasEvent(in.events, in.eventCount, kLuigiStLaunch);
        const bool inStart = (in.status == kLuigiStStart) || evStart;
        const bool inHold = (in.status == kLuigiStHold) || evHold;
        const bool inCharge = inStart || inHold;
        const bool inLaunch = (in.status == kLuigiStLaunch) || evLaunch;

        const s32 effCounter = in.laBasic91 >= 0 ? in.laBasic91 : st.setupCounter;
        const u8 counterU8 = static_cast<u8>(math::clampi(effCounter, 0, 7));
        const bool isPrimedNow = (effCounter >= kLuigiCounterPrimed);
        const u8 powerPct = luigiClampPowerPct(in.laBasic92, cfg.storePower);

        if (inCharge)
        {
            if (st.sawCharge == 0u)
            {
                st.sawCharge = 1u;
                st.chargeStartFrame = in.frame;
            }
            // Track exact green-prime cue frame (0x117 SpecialSHold when LA-Basic[91] >= 7 && LA-Bit[113] == 0).
            if (inHold && st.sawPrimeFlash == 0u && isPrimedNow && in.laBit113 == 0u)
            {
                st.sawPrimeFlash = 1u;
                st.primeFrame = in.frame;
            }

            // False Shield: pressing Guard while charging a non-primed decoy (counter < 7).
            if (!isPrimedNow && st.sawPrimeFlash == 0u && (rising & kCdBtnGuard) != 0u)
            {
                luigiCommitOutcome(st, kLuigiOutFalseShield, 0, powerPct, counterU8, act);
                st.prevButtons = in.buttons;
                st.prevLaBit113 = in.laBit113;
                return true;
            }

            // Shield Store detected mid-charge via LA-Bit[113] rising 0 -> 1.
            if (in.laBit113 != 0u && st.prevLaBit113 == 0u && st.sawStoreInCharge == 0u)
            {
                st.sawStoreInCharge = 1u;
                st.storeFrame = in.frame;
                if (cfg.mode == kLuigiModeStoreOnFlash && !inLaunch)
                {
                    s32 baseF = st.primeFrame != kCharNoFrame ? st.primeFrame : st.chargeStartFrame;
                    s16 rf = static_cast<s16>(math::clampi(in.frame - baseF, 1, 999));
                    luigiCommitOutcome(st, kLuigiOutStored, rf, powerPct, counterU8, act);
                    st.prevButtons = in.buttons;
                    st.prevLaBit113 = in.laBit113;
                    return true;
                }
            }
        }

        // Recovery Store mode: after storing mid-air, wait for safe ledge grab or stage landing.
        if (cfg.mode == kLuigiModeRecoveryStore && st.sawStoreInCharge != 0u)
        {
            const bool grabbed = charDrillIsLedgeStatus(in.status)
                                 || charDrillHasEvent(in.events, in.eventCount, game::kStatusCliffCatchMove)
                                 || charDrillHasEvent(in.events, in.eventCount, game::kStatusCliffCatch)
                                 || charDrillHasEvent(in.events, in.eventCount, game::kStatusCliffWait);
            const bool landedSafe = charDrillIsOnStageSafe(geom, in.x, in.y, in.airborne)
                                    && !charDrillIsDamageStatus(in.status);
            if (grabbed || landedSafe)
            {
                s32 baseF = st.primeFrame != kCharNoFrame ? st.primeFrame
                            : (st.chargeStartFrame != kCharNoFrame ? st.chargeStartFrame : in.frame);
                s32 endF = st.storeFrame != kCharNoFrame ? st.storeFrame : in.frame;
                s16 rf = static_cast<s16>(math::clampi(endF - baseF, 1, 999));
                luigiCommitOutcome(st, kLuigiOutStored, rf, powerPct, counterU8, act);
                st.prevButtons = in.buttons;
                st.prevLaBit113 = in.laBit113;
                return true;
            }
        }

        if (!inLaunch && st.sawStoreLaunch == 1u)
        {
            st.sawStoreLaunch = 2u;
        }

        if (inLaunch)
        {
            // Store & Release mode: let the entire initial normal store-launch finish
            // (sawStoreLaunch 1 -> 2 after exiting 0x118), then pass on the stored misfire release.
            if (cfg.mode == kLuigiModeStoreAndRelease)
            {
                if (st.sawStoreInCharge != 0u && st.sawStoreLaunch < 2u && in.motionKind != kLuigiSubMisfire)
                {
                    st.sawStoreLaunch = 1u;
                    st.prevButtons = in.buttons;
                    st.prevLaBit113 = in.laBit113;
                    return false;
                }
                if (st.sawStoreInCharge != 0u && in.motionKind == kLuigiSubMisfire)
                {
                    s32 baseF = st.primeFrame != kCharNoFrame ? st.primeFrame
                                : (st.chargeStartFrame != kCharNoFrame ? st.chargeStartFrame : in.frame);
                    s32 endF = st.storeFrame != kCharNoFrame ? st.storeFrame : in.frame;
                    s16 rf = static_cast<s16>(math::clampi(endF - baseF, 1, 999));
                    luigiCommitOutcome(st, kLuigiOutStored, rf, powerPct, counterU8, act);
                    st.prevButtons = in.buttons;
                    st.prevLaBit113 = in.laBit113;
                    return true;
                }
                if (st.sawStoreInCharge != 0u && st.sawStoreLaunch == 2u)
                {
                    // Second launch was a normal missile instead of the stored misfire -> wait for misfire or reset.
                    st.prevButtons = in.buttons;
                    st.prevLaBit113 = in.laBit113;
                    return false;
                }
            }
            // Recovery Store mode: normal launch after storing keeps playing until recovery.
            if (cfg.mode == kLuigiModeRecoveryStore && (in.laBit113 != 0u || st.sawStoreInCharge != 0u))
            {
                st.sawStoreInCharge = 1u;
                if (st.storeFrame == kCharNoFrame)
                {
                    st.storeFrame = in.frame;
                }
                st.prevButtons = in.buttons;
                st.prevLaBit113 = in.laBit113;
                return false;
            }
            // Store on Flash mode: Shield Store confirmed on launch (LA-Bit[113] == 1).
            if (in.laBit113 != 0u || st.sawStoreInCharge != 0u)
            {
                s32 baseF = st.primeFrame != kCharNoFrame ? st.primeFrame
                            : (st.chargeStartFrame != kCharNoFrame ? st.chargeStartFrame : in.frame);
                s32 endF = st.storeFrame != kCharNoFrame ? st.storeFrame : in.frame;
                s16 rf = static_cast<s16>(math::clampi(endF - baseF, 1, 999));
                luigiCommitOutcome(st, kLuigiOutStored, rf, powerPct, counterU8, act);
                st.prevButtons = in.buttons;
                st.prevLaBit113 = in.laBit113;
                return true;
            }
            // Misfire Fired: subaction 0x1D3 OR LA-Basic[91] >= 7 with LA-Bit[113] == 0.
            // FitLuigi.pac SubMain 0x1D3 immediately resets LA-Basic[92] = 27 on frame 0
            // of 0x118, so report the pre-launch st.setupPower tier instead of post-reset 27%.
            if (in.motionKind == kLuigiSubMisfire || isPrimedNow || st.sawPrimeFlash != 0u)
            {
                s32 baseF = st.primeFrame != kCharNoFrame ? st.primeFrame : in.frame;
                s16 rf = static_cast<s16>(math::clampi(in.frame - baseF, 0, 999));
                const u8 firedPower = st.setupPower > 0 ? static_cast<u8>(st.setupPower) : powerPct;
                luigiCommitOutcome(st, kLuigiOutMisfireFired, rf, firedPower, counterU8, act);
                st.prevButtons = in.buttons;
                st.prevLaBit113 = in.laBit113;
                return true;
            }
            // Normal decoy launch without false shield.
            luigiCommitOutcome(st, kLuigiOutDecoyClean, 0, powerPct, counterU8, act);
            st.prevButtons = in.buttons;
            st.prevLaBit113 = in.laBit113;
            return true;
        }

        st.prevButtons = in.buttons;
        st.prevLaBit113 = in.laBit113;
        return false;
    }
}
}
