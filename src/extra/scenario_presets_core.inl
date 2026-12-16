#include "extra/scenario_presets_core.h"
#include "extra/scenario_presets_core_internal.h"

#include <cstdio>
#include <string.h>

#include "extra/net_alloc.h"
#include "extra/pplus_recovery_core.h"
#ifdef TM_MODULE_EXTRA
#include "extra/menu_descriptions.h"
#endif
#include "main/cpu/fighter_input.h"
#include "shared/game/status_ids.h"
#include "shared/game/stick.h"
#include "shared/math_util.h"

namespace tm {
namespace extra {
    using namespace scenario_detail;
    namespace scenario_detail {
#pragma dont_inline on
        void clearEventTelemetry(ScenarioState& st)
        {
            const char* start = reinterpret_cast<const char*>(&st.sdiDispHitCount);
            const char* end = reinterpret_cast<const char*>(&st.havePrev);
            memset(&st.sdiDispHitCount, 0, static_cast<size_t>(end - start));
        }

        void clearCycleTrackers(ScenarioState& st)
        {
            const char* start = reinterpret_cast<const char*>(&st.havePrev);
            const char* end = reinterpret_cast<const char*>(&st + 1);
            memset(&st.havePrev, 0, static_cast<size_t>(end - start));
        }
#pragma dont_inline reset
    }

    namespace {
#pragma dont_inline on
        void transferSnapshot(ScenarioState& st, main::Settings& s, bool toSettings)
        {
            if (toSettings)
            {
                u8 savedTechOsd = s.cpu.options.techTrackerOsd;
                u8 savedMeterNums = s.comboTrainer.meterNumbers;
                memcpy(&s.cpu.options, &st.snapshotCpu, sizeof(s.cpu.options));
                memcpy(&s.comboTrainer, &st.snapshotCombo, sizeof(s.comboTrainer));
                s.cpu.options.techTrackerOsd = savedTechOsd;
                s.comboTrainer.meterNumbers = savedMeterNums;
                s.general.playerPercent = st.snapshotPlayerPercent;
                s.general.lockPlayerPercent = st.snapshotLockPlayerPercent;
                s.general.playerInfiniteShields = st.snapshotPlayerInfShields;
                s.cpu.percent = st.snapshotCpuPercent;
                s.cpu.lockPercent = st.snapshotLockCpuPercent;
                s.general.comboCounter = st.snapshotComboCounter;
                s.general.moveStaling = st.snapshotMoveStaling;
                s.general.diDisplay = st.snapshotDiDisplay;
                memcpy(&s.techInvis, &st.snapshotTechInvis, sizeof(s.techInvis));
            }
            else
            {
                memcpy(&st.snapshotCpu, &s.cpu.options, sizeof(s.cpu.options));
                memcpy(&st.snapshotCombo, &s.comboTrainer, sizeof(s.comboTrainer));
                st.snapshotPlayerPercent = s.general.playerPercent;
                st.snapshotLockPlayerPercent = s.general.lockPlayerPercent;
                st.snapshotPlayerInfShields = s.general.playerInfiniteShields;
                st.snapshotCpuPercent = s.cpu.percent;
                st.snapshotLockCpuPercent = s.cpu.lockPercent;
                st.snapshotComboCounter = s.general.comboCounter;
                st.snapshotMoveStaling = s.general.moveStaling;
                st.snapshotDiDisplay = s.general.diDisplay;
                memcpy(&st.snapshotTechInvis, &s.techInvis, sizeof(s.techInvis));
            }
        }

        void copySnapshotTo(const ScenarioState& st, main::Settings& s)
        {
            transferSnapshot(const_cast<ScenarioState&>(st), s, true);
        }

        void raiseMinPct(u16& pct, u8& lock, u16 minV, u16 targetV)
        {
            if (pct < minV)
            {
                pct = targetV;
                lock = 1;
            }
        }

        void applyPresetOverrides(const ScenarioConfig& cfg, main::Settings& s, int liveCpuFtKind = -1,
                                  bool skipSdiPct = false)
        {
            if (cfg.preset == kScenarioOff || cfg.preset >= kScenarioCount)
            {
                return;
            }
            const ScenarioSpec& spec = kScenarioSpecs[cfg.preset];
            const u8 fl = spec.flags;
            cpu::CpuOptions& cpuOpts = s.cpu.options;
            main::ComboTrainerSettings& comboCfg = s.comboTrainer;
            comboCfg.enabled = 0;
            comboCfg.recoveryTrainer = 0;
            cpuOpts.control = cpu::kControlLab;
            cpuOpts.behavior = cpu::kBehaviorStand;
            if ((fl & kScenarioFlagClearCounters) != 0u)
            {
                cpuOpts.counterGround = 0;
                cpuOpts.counterAir = 0;
                cpuOpts.counterShield = 0;
            }
            if ((fl & kScenarioFlagRecoveryAi) != 0u)
            {
                cpuOpts.recovery = cpu::kRecoveryPPlusAi;
            }
            if ((fl & kScenarioFlagTdiNone) != 0u)
            {
                cpuOpts.tdi = cpu::kTdiNone;
            }
            if ((fl & kScenarioFlagPlayerInfShld) != 0u)
            {
                s.general.playerInfiniteShields = cpu::kShieldsOn;
            }
            if (spec.minPctSide == kMinPctHmn)
            {
                raiseMinPct(s.general.playerPercent, s.general.lockPlayerPercent, spec.minPct, spec.targetPct);
            }
            else if (spec.minPctSide == kMinPctCpu
                     && !(cfg.preset == kScenarioEdgeguard && cfg.edgeguardRole == kEgRoleDefense))
            {
                raiseMinPct(s.cpu.percent, s.cpu.lockPercent, spec.minPct, spec.targetPct);
            }
            switch (cfg.preset)
            {
            case kScenarioComboLab:
                comboCfg.enabled = 1;
                comboCfg.fixPosition = cfg.autoReset != 0 ? 1 : 0;
                comboCfg.recoveryTrainer = 0;
                comboCfg.resetTarget = main::kComboResetBoth;
                comboCfg.resetDelay = main::kComboDelay30;
                comboCfg.postHitstunEscape = main::kComboEscapeDodge;
                comboCfg.randomizePosition = 0;
                comboCfg.randOnGround = 0;
                comboCfg.randomizeDamage = 0;
                comboCfg.fixedDamageMode = main::kComboDmgCpu;
                comboCfg.fixedDamage = 0;
                comboCfg.comboTimerAdjustment = 0;
                comboCfg.recoveryMixup = main::kRecMixupMixed;
                if (comboCfg.enabledMeters == 0)
                {
                    comboCfg.enabledMeters = main::kMeterHitstun | main::kMeterDi;
                }
                if (s.general.comboCounter == main::kComboCounterOff)
                {
                    s.general.comboCounter = main::kComboCounterTrue;
                }
                cpuOpts.tdi = cpu::kTdiRandom;
                cpuOpts.tech = cpu::kTechRandom;
                cpuOpts.counterGround = 0;
                cpuOpts.counterAir = 0;
                cpuOpts.counterShield = 0;
                break;

            case kScenarioTechchase:
            {
                if (cfg.techchaseRole == kTcRoleDefense)
                {
                    cpuOpts.counterGround = 0;
                    cpuOpts.counterAir = 0;
                    cpuOpts.counterShield = 0;
                    s.techInvis.mode = 0;
                    break;
                }
                cpuOpts.tech = cpu::kTechRandom;
                cpuOpts.getup = cpu::kGetupRandom;
                int tSum = 0, gSum = 0;
                for (int wi = 0; wi < 4; wi++)
                {
                    tSum += cpuOpts.techChance[wi];
                    gSum += cpuOpts.getupChance[wi];
                }
                if (tSum != 100)
                {
                    for (int wi = 0; wi < 4; wi++) cpuOpts.techChance[wi] = 25;
                }
                if (gSum != 100)
                {
                    for (int wi = 0; wi < 4; wi++) cpuOpts.getupChance[wi] = 25;
                }
                cpuOpts.tdi = resolveTechTdi(cfg.techTdi);
                cpuOpts.techSound = cfg.techSound != 0 ? 1 : 0;
                cpuOpts.counterGround = resolveTechEscapeCounter(cfg.techEscape);
                s.techInvis.mode = cfg.techInvisMode;
                s.techInvis.delay = cfg.techInvisDelay;
                s.techInvis.preTechDrift = cfg.techPreDrift;
                break;
            }

            case kScenarioEdgeguard:
                if (cfg.edgeguardRole == kEgRoleDefense)
                {
                    comboCfg.enabled = 0;
                    comboCfg.recoveryTrainer = 0;
                    comboCfg.fixPosition = 0;
                    raiseMinPct(s.general.playerPercent, s.general.lockPlayerPercent, kEdgeguardMinCpuPercent,
                                kEdgeguardTargetCpuPercent);
                    s.general.lockPlayerPercent = 0;
                }
                else
                {
                    comboCfg.enabled = cfg.autoReset != 0 ? 1 : 0;
                    comboCfg.recoveryTrainer = cfg.autoReset != 0 ? 1 : 0;
                    comboCfg.fixPosition = 0;
                    comboCfg.recoveryMixup = cfg.edgeguardMixup;
                    s.cpu.lockPercent = 0;
                    cpuOpts.tdi = cpu::kTdiSurvival;
                }
                break;

            case kScenarioShieldPressure:
                if (cfg.shieldRole == kShieldRoleDefense)
                {
                    cpuOpts.counterGround = 0;
                    cpuOpts.counterAir = 0;
                    cpuOpts.counterShield = 0;
                    cpuOpts.autoLCancel = 1;
                    s.general.playerInfiniteShields = cpu::kShieldsOn;
                }
                else
                {
                    cpuOpts.behavior = cpu::kBehaviorShield;
                    cpuOpts.infiniteShields = cpu::kShieldsOn;
                    cpuOpts.shieldHealth = cpu::kShieldFull;
                    cpuOpts.shieldTiming = cpu::kShieldTimingFullMove;
                    cpuOpts.autoLCancel = 1;
                    cpuOpts.counterShield = resolveOosCounterShield(cfg.oosAction);
                    cpuOpts.counterGround = kCounterGroundJab;
                    cpuOpts.counterAir = kCounterAirJumpNeutral;
                }
                break;

            case kScenarioShieldDrop:
                if (cfg.shieldDropAttack != kSdAtkOff
                    && !(cfg.shieldDropAttack == kSdAtkCustomMix && (cfg.shieldDropMixMask & kSdMixAllMask) == 0u))
                {
                    cpuOpts.autoLCancel = 1;
                    cpuOpts.infiniteShields = cpu::kShieldsOn;
                    cpuOpts.shieldHealth = cpu::kShieldFull;
                }
                break;

            case kScenarioSlideOff:
                cpuOpts.autoLCancel = 1;
                cpuOpts.infiniteShields = cpu::kShieldsOn;
                cpuOpts.shieldHealth = cpu::kShieldFull;
                if (cfg.slideOffPreset < kSlidePresetCustom)
                {
                    static const u8 kSlidePcts[3] = {95, 90, 75}; // Marth, Roy, Fox
                    s.general.playerPercent = kSlidePcts[cfg.slideOffPreset];
                    s.general.lockPlayerPercent = 1;
                }
                break;

            case kScenarioLedgetech:
                cpuOpts.tech = cpu::kTechNone;
                s.general.moveStaling = 0;
                if (ledgetechIsOffstageDair(cfg.ledgetechAttack))
                {
                    u16 pct = cfg.leniency == 2 ? 90u : (cfg.leniency == 0 ? 60u : 75u);
                    s.general.playerPercent = pct;
                    s.general.lockPlayerPercent = 1;
                }
                break;

            case kScenarioMultiHitSdi:
            {
                s.general.moveStaling = 0;
                s.general.lockPlayerPercent = 0;
                cpuOpts.autoLCancel = 1;
                if (!skipSdiPct)
                {
                    int fk = liveCpuFtKind;
                    if (fk < 0 && cfg.sdiMatchupPreset < kSdiMatchupPresetCount)
                    {
                        const SdiMatchupPresetDesc* pd = sdiMatchupPresetAt(cfg.sdiMatchupPreset);
                        if (pd != NULL) fk = static_cast<int>(pd->ftKind);
                    }
                    if (fk >= 0)
                    {
                        u8 rt = sdiResolveRoutine(fk, cfg.sdiRoutine);
                        // Tuned P1 starting percents per curated routine (Forgiving / Normal / Strict).
                        static const u8 kRtPcts[10][3] = {
                            {55, 45, 35},  // Fox U-Throw -> U-Air
                            {35, 35, 35},  // Fox Drill -> Shine
                            {65, 75, 85},  // Lucas Offense Up U-Smash (fallback if survival solver absent)
                            {55, 65, 75},  // Lucas D-Air -> U-Smash
                            {80, 90, 100}, // Squirtle U-Smash (fallback if survival solver absent)
                            {75, 85, 95},  // Sonic U-Smash
                            {30, 40, 50},  // Peach D-Smash
                            {35, 45, 55},  // Pikachu F-Air
                            {40, 50, 60},  // Meta Knight Mach Tornado
                            {25, 35, 45}   // Ness PK Fire
                        };
                        if (rt >= kSdiRtFoxUthrow && rt <= kSdiRtNessPkFire)
                        {
                            u8 len = cfg.leniency < 3 ? cfg.leniency : 1u;
                            s.general.playerPercent = kRtPcts[rt - kSdiRtFoxUthrow][len];
                        }
                    }
                }
                break;
            }

            case kScenarioGrabDefense:
                cpuOpts.grabEscape = cfg.grabAction == kGrabActStand ? cpu::kMashHigh : cpu::kMashNone;
                if (cfg.grabAction >= kGrabActRandThrow && cfg.grabAction <= kGrabActDThrow)
                {
                    s.general.diDisplay = 1;
                }
                if (cfg.grabAction != kGrabActStand && cfg.grabPctMode >= kGrabPctLow20
                    && cfg.grabPctMode < kGrabPctCount)
                {
                    static const u8 kGrabTierPcts[3] = {20, 65, 110};
                    s.general.playerPercent = kGrabTierPcts[cfg.grabPctMode - 1u];
                    s.general.lockPlayerPercent = 1;
                }
                break;

            case kScenarioCrouchCancel:
            {
                static const u8 kCcPcts[4] = {0, 15, 30, 50};
                if (cfg.ccPreset != kCcSitCutoffRead && cfg.ccPercent < kCcPctCurrent)
                {
                    s.general.playerPercent = kCcPcts[cfg.ccPercent];
                }
                s.general.lockPlayerPercent = 0;
                cpuOpts.autoLCancel = 1;
                break;
            }

            default:
                break;
            }
        }
#pragma dont_inline reset


        bool bytesDiffer(const void* a, const void* b, u32 n)
        {
            const u8* pa = static_cast<const u8*>(a);
            const u8* pb = static_cast<const u8*>(b);
            for (u32 i = 0; i < n; i++)
            {
                if (pa[i] != pb[i])
                {
                    return true;
                }
            }
            return false;
        }
    }

    const ScenarioSpec kScenarioSpecs[kScenarioCount] = {
        // flags, graceFrames, minPctSide, minPct, targetPct, floorSpan4, floorRatio20
        {0u, 0u, kMinPctNone, 0u, 0u, 0u, 0u}, // Off
        {kScenarioFlagRecoveryAi, 0u, kMinPctNone, 0u, 0u, 48u, 6u}, // ComboLab (12.0u, 0.30*halfW)
        {kScenarioFlagTopBand | kScenarioFlagStatPlate | kScenarioFlagDangerResetAny | kScenarioFlagClearCounters,
         kTechGraceFrames, kMinPctNone, 0u, 0u, 0u, 0u}, // Techchase
        {kScenarioFlagStatPlate | kScenarioFlagPassFailStreak | kScenarioFlagRecoveryAi | kScenarioFlagClearCounters,
         0u, kMinPctCpu, kEdgeguardMinCpuPercent, kEdgeguardTargetCpuPercent, 0u, 0u}, // Edgeguard
        {kScenarioFlagStatPlate | kScenarioFlagDangerResetAny,
         kShieldGraceFrames, kMinPctNone, 0u, 0u, 0u, 0u}, // ShieldPressure
        {kScenarioFlagStatPlate | kScenarioFlagPassFailStreak | kScenarioFlagDangerResetAny | kScenarioFlagTdiNone
             | kScenarioFlagPlayerInfShld,
         kShieldDropGraceFrames, kMinPctNone, 0u, 0u, 40u, 6u}, // ShieldDrop (fallback 10.0u, 0.30*halfW)
        {kScenarioFlagStatPlate | kScenarioFlagPassFailStreak | kScenarioFlagDangerResetAny
             | kScenarioFlagClearCounters | kScenarioFlagRecoveryAi,
         kLedgetechGraceFrames, kMinPctHmn, kLedgetechMinPercent, kLedgetechTargetPercent, 0u, 0u}, // Ledgetech
        {kScenarioFlagStatPlate | kScenarioFlagPassFailStreak | kScenarioFlagDangerResetAny
             | kScenarioFlagClearCounters | kScenarioFlagTdiNone,
         kSlideOffGraceFrames, kMinPctHmn, kSlideOffMinPercent, kSlideOffTargetPercent, 0u, 0u}, // SlideOff
        {kScenarioFlagStatPlate | kScenarioFlagPassFailStreak | kScenarioFlagDangerResetAny
             | kScenarioFlagClearCounters,
         kGrabGraceFrames, kMinPctNone, 0u, 0u, 11u, 4u}, // GrabEscape (2.75u half -> 5.5u total)
        {kScenarioFlagStatPlate | kScenarioFlagPassFailStreak | kScenarioFlagDangerResetAny
             | kScenarioFlagClearCounters | kScenarioFlagRecoveryAi | kScenarioFlagTdiNone,
         kSdiEscapeGraceFrames, kMinPctNone, 0u, 0u, 0u, 0u}, // MultiHitSdi
        {kScenarioFlagStatPlate | kScenarioFlagPassFailStreak | kScenarioFlagDangerResetAny
             | kScenarioFlagClearCounters,
         22u, kMinPctNone, 0u, 0u, 20u, 5u} // Floorhug / CC / ASDI-Down (10u spacing)
    };

    u8 resolveOosCounterShield(u8 oosAction)
    {
        static const u8 kMap[kOosCount] = {
            kCounterShieldGrab,         kCounterShieldUpB,          kCounterShieldUSmash,
            kCounterShieldDownB,        kCounterShieldSpotdodge,    kCounterShieldRollAway,
            kCounterShieldShNair,       kCounterShieldShBair,       kCounterShieldWavedashAway,
            kCounterShieldRandom,       kCounterShieldCustomPool
        };
        return oosAction < kOosCount ? kMap[oosAction] : static_cast<u8>(kCounterShieldGrab);
    }

    u8 resolveShieldDropRepAttack(u8 attackMode, u8 mixMask, u32& rng)
    {
        switch (attackMode)
        {
        case kSdAtkFullHopUair: return kSdResBelowUair;
        case kSdAtkShfflAerial: return kSdResBelowShffl;
        case kSdAtkUpTilt:      return kSdResBelowUtilt;
        case kSdAtkUpSmash:     return kSdResBelowUsmash;
        case kSdAtkOnPlat:
            return (geomNextRng(rng) & 1u) != 0u ? static_cast<u8>(kSdResOnPlatFtilt)
                                                 : static_cast<u8>(kSdResOnPlatDair);
        case kSdAtkRandom:
            return static_cast<u8>(geomNextRng(rng) % kSdResMoveCount);
        case kSdAtkCustomMix:
        {
            u8 m = static_cast<u8>(mixMask & kSdMixAllMask);
            if (m == 0u)
            {
                return kSdResOff;
            }
            u8 picks[kSdResMoveCount];
            int cnt = 0;
            for (int i = 0; i < kSdResMoveCount; i++)
            {
                if ((m & (1u << i)) != 0u)
                {
                    picks[cnt++] = static_cast<u8>(i);
                }
            }
            return picks[geomNextRng(rng) % static_cast<u32>(cnt)];
        }
        default:
            return kSdResOff;
        }
    }

    u8 resolveTechEscapeCounter(u8 techEscape)
    {
        static const u8 kMap[kTechEscCount] = {
            0, kCounterGroundSpotdodge, kCounterGroundJab, kCounterGroundShortHop,
            kCounterGroundShield, kCounterGroundRollRandom, 0
        };
        return techEscape < kTechEscCount ? kMap[techEscape] : 0;
    }

    u8 resolveTechTdi(u8 techTdi)
    {
        static const u8 kMap[kTechTdiCount] = {
            cpu::kTdiRandom, cpu::kTdiNone, cpu::kTdiOutwards, cpu::kTdiInwards, cpu::kTdiSurvival
        };
        return techTdi < kTechTdiCount ? kMap[techTdi] : static_cast<u8>(cpu::kTdiRandom);
    }

    static const char* nulIdxStr(const char* p, int idx);

    const char* scenarioShortFighterName(int ftKind)
    {
        // Indexed directly by P+ 3.2.1b ftKind (0x00..0x31), <= 8 chars so "<Fighter> <Move>"
        // fits Panel B at 16:9, 4:3, and 480i CRT with zero clipping.
        static const char kShortNames[] =
            "Mario\0DK\0Link\0Samus\0Yoshi\0Kirby\0Fox\0Pika\0"
            "Luigi\0Falcon\0Ness\0Bowser\0Peach\0Zelda\0Sheik\0ICs\0"
            "ICs\0Marth\0G&W\0Falco\0Ganon\0Wario\0MK\0Pit\0"
            "ZSS\0Olimar\0Lucas\0Diddy\0CPU\0Zard\0Squirtle\0Ivysaur\0"
            "Dedede\0Lucario\0Ike\0R.O.B.\0CPU\0Puff\0Mewtwo\0Roy\0"
            "CPU\0T.Link\0CPU\0CPU\0Wolf\0Knuckles\0Snake\0Sonic\0"
            "Giga B.\0Wario-M";
        if (ftKind < 0 || ftKind > 0x31)
        {
            return "CPU";
        }
        return nulIdxStr(kShortNames, ftKind);
    }

    float ledgetechCpuInwardOffset(u8 atk)
    {
        // Default medium-reach inward offsets (x0.1u): F-Smash, D-Smash, D-Tilt, F-Tilt, Offstage D-Air, Ledge B-Air.
        static const u8 kOffsets10[6] = {55, 45, 40, 50, 60, 50};
        return i2fScale(atk < 6 ? kOffsets10[atk] : 55, 0.1f);
    }

    float ledgetechInitialInwardOffset(int cpuFtKind, u8 atk)
    {
        if (atk == kLtAtkOffDair) return 6.0f;
        if (atk == kLtAtkLedgeBair) return 5.0f;
        // Classify by P+ 3.2.1b horizontal ledge-hanging reach for Rep 1 before live capsule calibration takes over.
        // 0 = Compact, 1 = Medium, 2 = Long/Disjoint.
        static const u8 kReachClass[0x32] = {
            1, 2, 2, 1, 1, 0, 1, 0, // 0x00..0x07 Mario, DK, Link, Samus, Yoshi, Kirby, Fox, Pikachu
            1, 1, 0, 2, 1, 1, 1, 0, // 0x08..0x0F Luigi, Falcon, Ness, Bowser, Peach, Zelda, Sheik, Popo
            0, 2, 0, 1, 2, 0, 0, 1, // 0x10..0x17 Nana, Marth, G&W, Falco, Ganon, Wario, MK, Pit
            2, 0, 0, 1, 1, 2, 0, 2, // 0x18..0x1F ZSS, Olimar, Lucas, Diddy, -, Zard, Squirtle, Ivysaur
            2, 1, 2, 1, 1, 0, 2, 2, // 0x20..0x27 Dedede, Lucario, Ike, ROB, -, Puff, Mewtwo, Roy
            1, 1, 1, 1, 1, 1, 2, 1, // 0x28..0x2F -, T.Link, -, -, Wolf, Knuckles, Snake, Sonic
            2, 0                    // 0x30..0x31 Giga Bowser, Wario-Man
        };
        u8 rc = (cpuFtKind >= 0 && cpuFtKind < 0x32) ? kReachClass[cpuFtKind] : 1u;
        static const u8 kTable10[3][4] = {
            {40, 35, 32, 38}, // Compact: F-Sm, D-Sm, D-Tilt, F-Tilt
            {55, 45, 40, 50}, // Medium
            {75, 50, 45, 60}  // Long/Disjoint (Marth/Roy/Ike/Dedede/Ivysaur/Bowser/DK/ZSS)
        };
        return i2fScale(atk < 4 ? kTable10[rc][atk] : 50, 0.1f);
    }

#pragma dont_inline on
    u8 ledgetechPresetAttack(u8 mode, u8, u8 customAtk)
    {
        if (mode == kLtModeOffstageSpike)
        {
            return kLtAtkOffDair;
        }
        return customAtk < kLtAtkRandom ? customAtk : static_cast<u8>(kLtAtkFsmash);
    }

    float ledgetechEffectiveInwardOffset(u8 mode, u8, u8 customAtk)
    {
        if (mode == kLtModeOffstageSpike || ledgetechIsOffstageDair(customAtk))
        {
            return 6.0f;
        }
        u8 atk = customAtk < kLtAtkRandom ? customAtk : static_cast<u8>(kLtAtkFsmash);
        return ledgetechCpuInwardOffset(atk);
    }

    float ledgetechEffectiveInwardOffset(const ScenarioConfig& cfg)
    {
        return ledgetechEffectiveInwardOffset(ledgetechIsOffstageDair(cfg.ledgetechAttack) ? kLtModeOffstageSpike
                                                                                          : kLtModeBelowLedge,
                                             0u, cfg.ledgetechAttack);
    }

    bool ledgetechCapsuleOverlapsPocket(float xMin, float xMax, float yMin, float yMax, float ledgeX, float ledgeY,
                                        float outward)
    {
        float outLo = outward > 0.0f ? (xMin - ledgeX) : (ledgeX - xMax);
        float outHi = outward > 0.0f ? (xMax - ledgeX) : (ledgeX - xMin);
        bool yOk = (yMax >= ledgeY - 14.0f && yMin <= ledgeY + 16.0f);
        bool xOk = (outHi >= 1.5f && outLo <= 7.5f);
        return xOk && yOk;
    }

    float ledgetechComputeCalibratedInset(float relXMin, float relXMax, float maxInset)
    {
        // Target outer reach over ledge.x + outward * [2..6u] wall-tech pocket
        // while keeping CPU safely onstage (>= 1.8u inward).
        float desired = relXMax - 5.5f;
        if (relXMin - desired > 2.5f)
        {
            desired = relXMin - 2.5f;
        }
        return clampf(desired, 1.8f, maxInset);
    }

    u8 ledgetechMoveStartup(u8 mode, u8, u8 customAtk)
    {
        if (mode == kLtModeOffstageSpike || ledgetechIsOffstageDair(customAtk))
        {
            return 10u;
        }
        static const u8 kSt[6] = {10, 7, 7, 8, 10, 12};
        return customAtk < 6 ? kSt[customAtk] : 10u;
    }

    u8 scenarioCanonicalCpuGmKind(const ScenarioConfig& cfg)
    {
        if (cfg.preset == kScenarioMultiHitSdi)
        {
            const SdiMatchupPresetDesc* pd = sdiMatchupPresetAt(cfg.sdiMatchupPreset);
            return pd != NULL ? pd->gmKind : 0xFFu;
        }
        if (cfg.preset == kScenarioSlideOff)
        {
            static const u8 kSlideGm[kSlidePresetCount] = {0x13, 0x32, 0x07, 0xFF};
            return cfg.slideOffPreset < kSlidePresetCount ? kSlideGm[cfg.slideOffPreset] : 0xFFu;
        }
        return 0xFFu;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static const char* nulIdxStr(const char* p, int idx)
    {
        while (idx > 0)
        {
            while (*p++ != '\0') {}
            idx--;
        }
        return p;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    const char* scenarioCanonicalCpuName(u8 gmKind)
    {
        static const u8 kGms[10] = {0x07, 0x1B, 0x20, 0x2B, 0x13, 0x32, 0x15, 0x01, 0x16, 0x0F};
        static const char kNames[] = "Fox\0Lucas\0Squirtle\0Sonic\0Marth\0Roy\0Falco\0DK\0Ganon\0Sheik";
        for (int i = 0; i < 10; i++)
        {
            if (kGms[i] == gmKind) return nulIdxStr(kNames, i);
        }
        return NULL;
    }

    const char* scenarioRepeatTipText(u8 failReason)
    {
#ifndef TM_MODULE_EXTRA
        static const char kTips[] =
            "Wiggle stick during hitlag - holding is only ASDI\0"
            "Roll stick along the gate for 2+ SDI inputs\0"
            "SDI away during hitlag to escape follow-up\0"
            "Avoid mashing L/R - 41f tech lockout\0"
            "Wait for hitlag before pressing L/R\0"
            "Press L/R during hitlag before wall bounce\0"
            "SDI inward toward the wall during hitlag\0"
            "Tech timed right - SDI in to reach the wall\0"
            "Press L/R in hitlag and hold toward wall\0"
            "Tech roll stops at lip - hold Away+Down without L/R\0"
            "Roll stick along rim to notch - avoid hard down\0"
            "Buffer OoS on last frame of shieldstun before flash\0"
            "Hold perpendicular to the throw launch vector";
        return (failReason >= 1u && failReason <= 13u) ? nulIdxStr(kTips, static_cast<int>(failReason) - 1) : NULL;
#else
        return (failReason >= 1u && failReason <= 13u)
                   ? extraString(kExtraStrScenTips, static_cast<u8>(failReason - 1u))
                   : NULL;
#endif
    }

    u8 gradeGrabThrowDi(float kbVx, float kbVy, float stickX, float stickY, float hmnX, float cpuX,
                        float stageCenterX, float hmnPct, u8 goal)
    {
        if (!math::isFinitef(kbVx) || !math::isFinitef(kbVy) || !math::isFinitef(stickX) || !math::isFinitef(stickY))
        {
            return kGrabDiNone;
        }
        float len = scenarioSdiDist(kbVx, kbVy);
        if (len < 0.05f) return kGrabDiNone;
        float ux = kbVx / len;
        float uy = kbVy / len;
        // Pure vertical throws on Auto or Survival: either full horizontal L/R gives maximum 18-deg trajectory shift.
        if ((goal == kGrabDiAuto || goal == kGrabDiSurvival) && math::absf(uy) > 0.85f)
        {
            float ax = math::absf(stickX);
            if (ax >= 0.70f) return kGrabDiGood;
            return ax >= 0.30f ? static_cast<u8>(kGrabDiWeak) : static_cast<u8>(kGrabDiBad);
        }
        u8 effGoal = goal;
        if (effGoal == kGrabDiAuto)
        {
            effGoal = (hmnPct >= 80.0f) ? static_cast<u8>(kGrabDiSurvival) : static_cast<u8>(kGrabDiAway);
        }
        float wantTurn = 1.0f;
        if (effGoal == kGrabDiSurvival)
        {
            float towardCenter = hmnX >= stageCenterX ? -1.0f : 1.0f;
            float sPos = (-uy) * towardCenter + ux;
            float sNeg = (uy) * towardCenter - ux;
            wantTurn = sPos >= sNeg ? 1.0f : -1.0f;
        }
        else
        {
            // Derive away/in direction from horizontal launch velocity when non-vertical so
            // back-throws (launching past the thrower) grade DI Away vs DI In accurately.
            float towardSrc = math::absf(ux) > 0.25f ? (ux >= 0.0f ? -1.0f : 1.0f) : (cpuX >= hmnX ? 1.0f : -1.0f);
            float awaySign = (uy >= 0.0f ? -1.0f : 1.0f) * towardSrc;
            wantTurn = (effGoal == kGrabDiIn) ? awaySign : -awaySign;
        }
        float cross = ux * stickY - uy * stickX;
        float score = cross * wantTurn;
        if (score >= 0.65f) return kGrabDiGood;
        if (score >= 0.25f) return kGrabDiWeak;
        return kGrabDiBad;
    }
#pragma dont_inline reset

    u8 stepTechPosition(u8 currentPos, int platformCount, int delta)
    {
        int maxPos = platformCount > kTechPosMax ? kTechPosMax : (platformCount > 0 ? platformCount : 0);
        if (currentPos >= kTechPosCustom)
        {
            return delta < 0 ? static_cast<u8>(maxPos) : 0u;
        }
        int total = maxPos + 1;
        int cur = currentPos <= maxPos ? static_cast<int>(currentPos) : 0;
        int next = (cur + delta) % total;
        if (next < 0)
        {
            next += total;
        }
        return static_cast<u8>(next);
    }

    bool snapTechCustomAnchor(const StageGeometry& geom, float rawX, float rawY, float& outX, float& outY)
    {
        if (!geom.floor.valid || !math::isFinitef(rawX) || !math::isFinitef(rawY))
        {
            return false;
        }
        float bestL = geom.floor.leftX;
        float bestR = geom.floor.rightX;
        float bestY = geom.floor.centerY;
        int nPlats = geom.platformCount < kMaxStagePlatforms ? geom.platformCount : static_cast<int>(kMaxStagePlatforms);
        for (int i = 0; i < nPlats; i++)
        {
            const StagePlatform& p = geom.platforms[i];
            if (!p.valid || p.rightX <= p.leftX)
            {
                continue;
            }
            if (rawX >= p.leftX - 3.0f && rawX <= p.rightX + 3.0f && rawY >= p.y - 4.0f && rawY <= p.y + 36.0f
                && p.y > bestY)
            {
                bestL = p.leftX;
                bestR = p.rightX;
                bestY = p.y;
            }
        }
        float pad = 3.0f;
        float x = (bestR - bestL > 2.0f * pad) ? clampf(rawX, bestL + pad, bestR - pad) : (0.5f * (bestL + bestR));
        float y = bestY;
        if (geom.blast.valid)
        {
            float loX = geom.blast.left + 8.0f;
            float hiX = geom.blast.right - 8.0f;
            if (loX <= hiX) x = clampf(x, loX, hiX);
            float loY = geom.blast.bottom + 10.0f;
            float hiY = geom.blast.top - 24.0f;
            if (loY <= hiY) y = clampf(y, loY, hiY);
        }
        outX = x;
        outY = y;
        return true;
    }

    bool captureEdgeguardCustomHmnSpot(const StageGeometry& geom, u8 resolvedSide, float rawX, float rawY, float rawLr,
                                       EdgeguardCustomHmnSpot& out)
    {
        if (!geom.hasLedges || !geom.floor.valid)
        {
            return false;
        }
        float sx = 0.0f, sy = 0.0f;
        if (!snapTechCustomAnchor(geom, rawX, rawY, sx, sy))
        {
            return false;
        }
        bool leftSide = (resolvedSide == kScenarioSideLeft);
        const LedgeInfo& ledge = leftSide ? geom.leftLedge : geom.rightLedge;
        float outward = leftSide ? -1.0f : 1.0f;
        out.relInward = (ledge.x - sx) * outward;
        out.relY = sy - ledge.y;
        out.relFacing = (rawLr * outward >= 0.0f) ? 1.0f : -1.0f;
        out.valid = true;
        return true;
    }

    void clampEdgeguardHmnVarianceX(const StageGeometry& geom, float hx, float hy, float dxOn,
                                    float& outX, float& outY)
    {
        if (!geom.floor.valid)
        {
            outX = hx;
            outY = hy;
            return;
        }
        if (hy <= geom.floor.centerY + 2.0f)
        {
            float lo = geom.floor.leftX + 6.0f;
            float hi = geom.floor.rightX - 6.0f;
            outX = lo <= hi ? clampf(hx + dxOn, lo, hi) : (0.5f * (geom.floor.leftX + geom.floor.rightX));
            outY = hy;
            return;
        }
        // Keep a platform-anchored custom spot on its supporting platform even
        // when high Random Spacing pushes hx + dxOn past the platform lip.
        int nPlats = geom.platformCount < kMaxStagePlatforms ? geom.platformCount : static_cast<int>(kMaxStagePlatforms);
        const StagePlatform* support = NULL;
        float bestDist = 1e9f;
        for (int i = 0; i < nPlats; i++)
        {
            const StagePlatform& p = geom.platforms[i];
            if (!p.valid || p.rightX <= p.leftX)
            {
                continue;
            }
            if (hx >= p.leftX - 3.0f && hx <= p.rightX + 3.0f && hy >= p.y - 4.0f && hy <= p.y + 4.0f)
            {
                float d = math::absf(hy - p.y);
                if (d < bestDist)
                {
                    bestDist = d;
                    support = &p;
                }
            }
        }
        if (support != NULL)
        {
            const float pad = 3.0f;
            float x = (support->rightX - support->leftX > 2.0f * pad)
                          ? clampf(hx + dxOn, support->leftX + pad, support->rightX - pad)
                          : (0.5f * (support->leftX + support->rightX));
            if (geom.blast.valid)
            {
                float loX = geom.blast.left + 8.0f;
                float hiX = geom.blast.right - 8.0f;
                if (loX <= hiX) x = clampf(x, loX, hiX);
            }
            outX = x;
            outY = support->y;
            return;
        }
        float sx = hx, sy = hy;
        if (snapTechCustomAnchor(geom, hx + dxOn, hy, sx, sy))
        {
            outX = sx;
            outY = sy;
            return;
        }
        outX = hx;
        outY = hy;
    }

    void resolveEdgeguardHmnSpawn(const StageGeometry& geom, u8 resolvedSide, u8 variance,
                                  const EdgeguardCustomHmnSpot* custom, u32& rng, float& outX, float& outY,
                                  float& outLr)
    {
        bool leftSide = (resolvedSide == kScenarioSideLeft);
        const LedgeInfo& ledge = leftSide ? geom.leftLedge : geom.rightLedge;
        float outward = leftSide ? -1.0f : 1.0f;
        float halfW = geom.floor.valid ? (geom.floor.rightX - geom.floor.leftX) * 0.5f : 60.0f;
        float hx = ledge.x - outward * minf(14.0f, halfW * 0.40f);
        float hy = ledge.y;
        float hlr = outward;
        if (custom != NULL && custom->valid && geom.floor.valid)
        {
            float rawHx = ledge.x - outward * custom->relInward;
            float rawHy = ledge.y + custom->relY;
            float sx = hx, sy = hy;
            if (snapTechCustomAnchor(geom, rawHx, rawHy, sx, sy))
            {
                hx = sx;
                hy = sy;
            }
            hlr = custom->relFacing * outward;
        }
        if (variance != kScenarioVarOff && geom.floor.valid)
        {
            float sc = variance == kScenarioVarLow ? 1.0f : (variance == kScenarioVarMed ? 2.0f : 3.0f);
            float dxOn = (geomRand01(rng) * 2.0f - 1.0f) * (2.0f * sc);
            clampEdgeguardHmnVarianceX(geom, hx, hy, dxOn, hx, hy);
        }
        outX = hx;
        outY = hy;
        outLr = hlr;
    }

    void computeEdgeguardLaunch(u8 strengthMode, const LedgeInfo& ledge, float outward, u32& rng,
                                EdgeguardLaunchParams& out)
    {
        struct EggLaunchRow {
            u8 minSpd20, maxSpd20, minAng, maxAng, hitstun, hitlag;
            s8 lipOff, relY;
        };
        static const EggLaunchRow kRows[3] = {
            {53, 61, 26, 36, 24, 6, -4, 4},  // Weak (2.65..3.05)
            {67, 77, 22, 34, 34, 8, -2, 6},  // Normal (3.35..3.85)
            {83, 94, 18, 30, 44, 10, 2, 8}   // Strong (4.15..4.70)
        };
        u8 mode = strengthMode >= kEgStrRandom ? static_cast<u8>(geomNextRng(rng) % 3u) : strengthMode;
        const EggLaunchRow& r = kRows[mode];
        float speed = i2fScale(r.minSpd20, 0.05f) + geomRand01(rng) * i2fScale(r.maxSpd20 - r.minSpd20, 0.05f);
        float angleDeg = i2f(r.minAng) + geomRand01(rng) * i2f(r.maxAng - r.minAng);
        // Compact polynomial sin/cos on [18..36 deg] (zero libm dependency).
        float rad = angleDeg * 0.01745329f;
        float r2 = rad * rad;
        float sinA = rad * (1.0f - r2 * (0.1666667f - r2 * 0.0083333f));
        float cosA = 1.0f - r2 * (0.5f - r2 * 0.0416667f);
        out.startX = ledge.x + outward * i2f(r.lipOff);
        out.startY = ledge.y + i2f(r.relY);
        out.kbX = outward * speed * cosA;
        out.kbY = speed * sinA;
        out.speed = speed;
        out.angleDeg = angleDeg;
        out.hitstun = r.hitstun;
        out.hitlag = r.hitlag;
    }

    void applyEdgeguardLaunchVariance(u8 variance, float outward, u32& rng, EdgeguardLaunchParams& lp)
    {
        if (variance == kScenarioVarOff)
        {
            return;
        }
        float sc = variance == kScenarioVarLow ? 1.0f : (variance == kScenarioVarMed ? 2.0f : 3.0f);
        float dx = (geomRand01(rng) * 2.0f - 1.0f) * (2.5f * sc);
        float dy = (geomRand01(rng) * 2.0f - 1.0f) * (2.5f * sc);
        float dAng = (geomRand01(rng) * 2.0f - 1.0f) * (3.0f * sc);
        lp.startX += outward * dx;
        lp.startY += dy;
        float ang = clampf(lp.angleDeg + dAng, 12.0f, 44.0f);
        float rad = ang * 0.01745329f;
        float r2 = rad * rad;
        float sinA = rad * (1.0f - r2 * (0.1666667f - r2 * 0.0083333f));
        float cosA = 1.0f - r2 * (0.5f - r2 * 0.0416667f);
        lp.angleDeg = ang;
        lp.kbX = outward * lp.speed * cosA;
        lp.kbY = lp.speed * sinA;
    }

    void clampEdgeguardLaunchToBlast(const StageGeometry& geom, float outward, EdgeguardLaunchParams& lp)
    {
        if (!geom.blast.valid)
        {
            return;
        }
        const float margin = 28.0f;
        float minX = geom.blast.left + margin;
        float maxX = geom.blast.right - margin;
        if (minX <= maxX)
        {
            float roomOut = outward > 0.0f ? (maxX - lp.startX) : (lp.startX - minX);
            if (roomOut < 65.0f)
            {
                float loX = minX;
                float hiX = maxX;
                if (geom.floor.valid && geom.floor.leftX + 10.0f <= geom.floor.rightX - 10.0f)
                {
                    loX = maxf(loX, geom.floor.leftX + 10.0f);
                    hiX = minf(hiX, geom.floor.rightX - 10.0f);
                }
                if (loX > hiX)
                {
                    loX = minX;
                    hiX = maxX;
                }
                float pullX = outward > 0.0f ? (maxX - 40.0f) : (minX + 40.0f);
                lp.startX = clampf(pullX, loX, hiX);
                float roomAfter = outward > 0.0f ? (maxX - lp.startX) : (lp.startX - minX);
                float scale = clampf(roomAfter / 96.0f, 0.0f, 1.0f);
                lp.kbX *= scale;
                lp.speed = maxf(0.8f, lp.speed * maxf(scale, 0.45f));
            }
        }
        float minY = geom.blast.bottom + 36.0f;
        float maxY = geom.blast.top - 28.0f;
        if (minY <= maxY)
        {
            lp.startY = clampf(lp.startY, minY, maxY);
        }
    }

    void clampEdgeguardLaunchToRecovery(int ftKind, const LedgeInfo& ledge, float outward, EdgeguardLaunchParams& lp)
    {
        if (ftKind < 0)
        {
            return;
        }
        const FighterRecoverySpec& spec = recoverySpec(ftKind);
        float upX = i2f(spec.upBX);
        float sideX = i2f(spec.sideBX);
        float bestSpecialX = upX;
        if (ftKind == 0x11 || ftKind == 0x27)
        {
            bestSpecialX = upX + 28.0f;
        }
        else if (spec.family == kFamSpacie || spec.sideBY <= 4)
        {
            bestSpecialX = maxf(upX, sideX * 0.72f);
        }
        else
        {
            bestSpecialX = maxf(upX, sideX);
        }
        float bonus = (spec.family == kFamMultiJump || (spec.flags & kRfFloat) != 0) ? 45.0f : 22.0f;
        float maxReach = clampf(bestSpecialX + bonus, 68.0f, 135.0f);

        // Brawl/P+ knockback decays by 0.051 u/f each frame of hitstun.
        float absKbX = math::absf(lp.kbX);
        int h = lp.hitstun > 0 ? lp.hitstun : 1;
        int decaySteps = absKbX > 0.051f ? f2i(absKbX / 0.051f) : 0;
        int n = decaySteps < h ? decaySteps : h;
        float flightDx = i2f(n) * absKbX - 0.051f * i2f(n * (n - 1)) * 0.5f;
        float startOut = (lp.startX - ledge.x) * outward;
        float endOut = startOut + flightDx;
        if (endOut <= maxReach || flightDx <= 1.0f)
        {
            return;
        }
        float availDx = maxf(24.0f, maxReach - startOut);
        float ratio = clampf(availDx / flightDx, 0.30f, 1.0f);
        float scale = clampf(game::stickRoot(ratio), 0.58f, 1.0f);
        lp.kbX *= scale;
        lp.kbY *= scale;
        lp.speed *= scale;
        int scaledStun = f2i(i2f(lp.hitstun) * scale + 0.5f);
        lp.hitstun = scaledStun < 18 ? 18 : scaledStun;
    }

    // Complete P+ 3.2.1 per-fighter multi-hit SDI table verified directly from
    // P+ 3.2.1 fighter Fit*.pac subactionMain scripts.
    u8 bestMultiHitMoveForFighter(int ftKind)
    {
        static const u8 kBest[0x32] = {
            kMultiHitDownAir,  // 0x00 Mario
            kMultiHitUpB,      // 0x01 DK
            kMultiHitFair,     // 0x02 Link (2-hit Fair; grounded UpB is 1-hit)
            kMultiHitFair,     // 0x03 Samus (4-wave Fair; UpB loops have 0f hitlag)
            kMultiHitDownAir,  // 0x04 Yoshi
            kMultiHitDownAir,  // 0x05 Kirby
            kMultiHitDownAir,  // 0x06 Fox
            kMultiHitFair,     // 0x07 Pikachu
            kMultiHitDownB,    // 0x08 Luigi
            kMultiHitRapidJab, // 0x09 Falcon
            kMultiHitFair,     // 0x0A Ness
            kMultiHitDownAir,  // 0x0B Bowser
            kMultiHitDownAir,  // 0x0C Peach
            kMultiHitNair,     // 0x0D Zelda
            kMultiHitRapidJab, // 0x0E Sheik
            kMultiHitSideB,    // 0x0F Popo
            kMultiHitSideB,    // 0x10 Nana
            kMultiHitNair,     // 0x11 Marth
            kMultiHitRapidJab, // 0x12 G&W
            kMultiHitFair,     // 0x13 Falco
            kMultiHitNair,     // 0x14 Ganondorf
            kMultiHitUpB,      // 0x15 Wario
            kMultiHitSideB,    // 0x16 Meta Knight
            kMultiHitNair,     // 0x17 Pit
            kMultiHitSideB,    // 0x18 ZSS (Plasma Whip; rising Fair whiffs short grounded cast)
            kMultiHitNair,     // 0x19 Olimar
            kMultiHitNair,     // 0x1A Lucas
            kMultiHitRapidJab, // 0x1B Diddy
            kMultiHitDownAir,  // 0x1C PokeTrainer (unused)
            kMultiHitUpB,      // 0x1D Charizard (Fly; SideB has 1f hitlag)
            kMultiHitDownAir,  // 0x1E Squirtle
            kMultiHitNair,     // 0x1F Ivysaur
            kMultiHitDownAir,  // 0x20 Dedede
            kMultiHitDownAir,  // 0x21 Lucario
            kMultiHitUpB,      // 0x22 Ike
            kMultiHitUpAir,    // 0x23 R.O.B.
            kMultiHitDownAir,  // 0x24 PraMai (unused)
            kMultiHitDownAir,  // 0x25 Jigglypuff
            kMultiHitNair,     // 0x26 Mewtwo
            kMultiHitUpB,      // 0x27 Roy
            kMultiHitDownAir,  // 0x28 DrMario (unused)
            kMultiHitNair,     // 0x29 Toon Link (2-wave Nair; UpB has 1f hitlag)
            kMultiHitDownAir,  // 0x2A ToonZelda (unused)
            kMultiHitDownAir,  // 0x2B ToonSheik (unused)
            kMultiHitNair,     // 0x2C Wolf
            kMultiHitRapidJab, // 0x2D Knuckles
            kMultiHitDownAir,  // 0x2E Snake
            kMultiHitUpAir,    // 0x2F Sonic
            kMultiHitDownAir,  // 0x30 Giga Bowser
            kMultiHitNair      // 0x31 Wario-Man
        };
        if (ftKind >= 0 && ftKind < static_cast<int>(sizeof(kBest)))
        {
            return kBest[ftKind];
        }
        return kMultiHitDownAir;
    }

    u8 resolveMultiHitMove(u8 multiHitMove, int cpuFtKind)
    {
        if (multiHitMove == kMultiHitAuto || multiHitMove >= kMultiHitMoveCount)
        {
            return bestMultiHitMoveForFighter(cpuFtKind);
        }
        return multiHitMove;
    }

    static u8 multiHitMoveToRoutineId(u8 mhMove)
    {
        if (mhMove >= kMultiHitNair && mhMove <= kMultiHitDownB)
        {
            return static_cast<u8>(kSdiRtNair + (mhMove - kMultiHitNair));
        }
        return kSdiRtDair;
    }

    int sdiRoutinesForFighter(int cpuFtKind, u8* outIds, int maxOut)
    {
        if (outIds == NULL || maxOut <= 0)
        {
            return 0;
        }
        static const u8 kSpec[8][4] = {
            {0x06, kSdiRtFoxUthrow,    kSdiRtFoxDrillShine, kSdiRtDair},     // Fox
            {0x1A, kSdiRtLucasUsmash,  kSdiRtLucasDairUsm,  kSdiRtNair},     // Lucas
            {0x1E, kSdiRtSquirtleUsm,  kSdiRtDair,          0u},             // Squirtle
            {0x2F, kSdiRtSonicUsm,     kSdiRtUair,          kSdiRtNair},     // Sonic
            {0x0C, kSdiRtPeachDsmash,  kSdiRtDair,          0u},             // Peach
            {0x07, kSdiRtPikaFair,     kSdiRtDair,          kSdiRtNair},     // Pikachu
            {0x16, kSdiRtMkTornado,    kSdiRtSideB,         kSdiRtRapidJab}, // Meta Knight
            {0x0A, kSdiRtNessPkFire,   kSdiRtFair,          0u}              // Ness
        };
        int n = 0;
        for (int i = 0; i < 8; i++)
        {
            if (static_cast<int>(kSpec[i][0]) == cpuFtKind)
            {
                for (int j = 1; j < 4 && n < maxOut; j++)
                {
                    if (kSpec[i][j] != 0u) outIds[n++] = kSpec[i][j];
                }
                return n;
            }
        }
        // All other playable fighters: verified best multi-hit move from P+ 3.2.1b PACs + clean fallbacks.
        u8 best = multiHitMoveToRoutineId(bestMultiHitMoveForFighter(cpuFtKind));
        outIds[n++] = best;
        static const u8 kFallbacks[2] = {kSdiRtDair, kSdiRtNair};
        for (int i = 0; i < 2 && n < maxOut; i++)
        {
            if (kFallbacks[i] != best) outIds[n++] = kFallbacks[i];
        }
        return n;
    }

    u8 sdiResolveRoutine(int cpuFtKind, u8 routineSlot)
    {
        u8 ids[kSdiMaxFighterRoutines];
        int cnt = sdiRoutinesForFighter(cpuFtKind, ids, kSdiMaxFighterRoutines);
        if (cnt <= 0)
        {
            return kSdiRtDair;
        }
        return ids[routineSlot < static_cast<u8>(cnt) ? routineSlot : 0u];
    }

    const char* sdiRoutineLabel(u8 routineId)
    {
        static const char kRoutineLabels[] =
            "U-Throw -> U-Air\0"
            "Drill -> Shine\0"
            "Offense Up U-Sm\0"
            "D-Air -> U-Smash\0"
            "U-Smash\0"
            "U-Smash\0"
            "D-Smash\0"
            "F-Air\0"
            "Mach Tornado\0"
            "PK Fire\0"
            "N-Air\0"
            "F-Air\0"
            "U-Air\0"
            "D-Air\0"
            "Rapid Jab\0"
            "Up-B\0"
            "Side-B\0"
            "Down-B";
        u8 idx = (routineId >= kSdiRtFoxUthrow && routineId < kSdiRtCount)
                     ? static_cast<u8>(routineId - kSdiRtFoxUthrow)
                     : static_cast<u8>(kSdiRtDair - kSdiRtFoxUthrow);
        return nulIdxStr(kRoutineLabels, static_cast<int>(idx));
    }

    const SdiMatchupPresetDesc* sdiMatchupPresetAt(u8 idx)
    {
        static const SdiMatchupPresetDesc kPresets[kSdiMatchupPresetCount] = {
            {0x07, 0x06, 0, kSdiRtFoxUthrow,     "Fox U-Throw -> U-Air", "Fox U-Throw"},
            {0x07, 0x06, 1, kSdiRtFoxDrillShine, "Fox Drill -> Shine",   "Fox Drill"},
            {0x1B, 0x1A, 0, kSdiRtLucasUsmash,   "Lucas U-Smash",        "Lucas U-Sm"},
            {0x1B, 0x1A, 1, kSdiRtLucasDairUsm,  "Lucas D-Air -> U-Sm",  "Lucas D-Air"},
            {0x20, 0x1E, 0, kSdiRtSquirtleUsm,   "Squirtle U-Smash",     "Squirtle"},
            {0x2B, 0x2F, 0, kSdiRtSonicUsm,      "Sonic U-Smash",        "Sonic U-Sm"},
            {0x0D, 0x0C, 0, kSdiRtPeachDsmash,   "Peach D-Smash",        "Peach D-Sm"},
            {0x08, 0x07, 0, kSdiRtPikaFair,      "Pikachu F-Air",        "Pika F-Air"},
            {0x18, 0x16, 0, kSdiRtMkTornado,     "Mach Tornado",         "Mach Tornado"},
            {0x0B, 0x0A, 0, kSdiRtNessPkFire,    "Ness PK Fire",         "Ness PK Fire"}
        };
        return idx < kSdiMatchupPresetCount ? &kPresets[idx] : NULL;
    }

    u8 sdiMatchupPresetForFighterRoutine(int cpuFtKind, u8 routineSlot)
    {
        for (u8 i = 0u; i < kSdiMatchupPresetCount; i++)
        {
            const SdiMatchupPresetDesc* d = sdiMatchupPresetAt(i);
            if (d != NULL && static_cast<int>(d->ftKind) == cpuFtKind && d->routineSlot == routineSlot)
            {
                return i;
            }
        }
        return 0xFFu;
    }

    TM_STATIC_ASSERT(sizeof(ScenarioConfig) == 60, tm_scenario_cfg_size);

    void sanitizeScenarioConfigInto(const ScenarioConfig& raw, ScenarioConfig& c)
    {
        static const u8 kLim[36] = {
            kScenarioCount, kScenarioSideCount, kScenarioSideCount, kMultiHitMoveCount, kOosCount,
            kLtSpawnCount, kLtDjCount, kLtAtkCount, kSdPlatCount, kSdSpaceCount,
            kSdFaceCount, kGrabActCount, kGrabPctCount, kTechSetupCount, kTechPosCount,
            kTechEscCount, main::kTechInvisCount, 16, 2, main::kPreTechDriftCount,
            kTechTdiCount, 2, kEgSetupCount, kEgStrCount, kEgDistCount,
            kEgDjCount, main::kRecMixupCount, kLtStartCount, kLtTimeCount, kShieldRoleCount,
            kShieldDefCount, kSdAtkCount, kSlideAtkCount, kSlideStartCount, kEgResetCount,
            kScenarioVarCount
        };
        const u8* src = reinterpret_cast<const u8*>(&raw);
        u8* dst = reinterpret_cast<u8*>(&c);
        for (int i = 0; i < 36; i++)
        {
            dst[i] = src[i] < kLim[i] ? src[i] : 0;
        }
        c.autoReset = raw.autoReset != 0 ? 1 : 0;
        c.techSound = raw.techSound != 0 ? 1 : 0;
        c.techShowReaction = raw.techShowReaction != 0 ? 1 : 0;
        c.techInvisDelay = raw.techInvisDelay <= 15 ? raw.techInvisDelay : 15;
        if (raw.edgeguardStrength >= kEgStrCount)
        {
            c.edgeguardStrength = kEgStrNormal;
        }
        c.spacingOffset = raw.spacingOffset < -8 ? -8 : (raw.spacingOffset > 12 ? 12 : raw.spacingOffset);
        c.leniency = raw.leniency < 3 ? raw.leniency : 1u;
        c.sdiPreset = raw.sdiPreset < kSdiPresetCount ? raw.sdiPreset : 0u;
        c.sdiLucasSetup = raw.sdiLucasSetup < kSdiLucasSetupCount ? raw.sdiLucasSetup : 0u;
        c.ledgetechMode = raw.ledgetechMode < kLtModeCount ? raw.ledgetechMode : 0u;
        u8 ltLim = c.ledgetechMode == kLtModeOffstageSpike ? static_cast<u8>(kLtSpikeCount)
                                                           : static_cast<u8>(kLtBelowCount);
        c.ledgetechPreset = raw.ledgetechPreset < ltLim ? raw.ledgetechPreset : 0u;
        c.slideOffPreset = raw.slideOffPreset < kSlidePresetCount ? raw.slideOffPreset : 0u;
        c.ccPreset = raw.ccPreset < kCcPresetCount ? raw.ccPreset : 0u;
        c.ccMove = raw.ccMove < kCcMoveCount ? raw.ccMove : 0u;
        c.ccPercent = raw.ccPercent < kCcPctCount ? raw.ccPercent : 1u;
        c.grabDiGoal = raw.grabDiGoal < kGrabDiGoalCount ? raw.grabDiGoal : 0u;
        c.grabMixup = raw.grabMixup < kGrabMixCount ? raw.grabMixup : 0u;
        c.randomPercent = raw.randomPercent < kScenarioVarCount ? raw.randomPercent : 0u;
        c.shieldDefRandomDelay = raw.shieldDefRandomDelay != 0 ? 1u : 0u;
        c.edgeguardRole = raw.edgeguardRole < kEgRoleCount ? raw.edgeguardRole : 0u;
        c.edgeguardCpuGuard = raw.edgeguardCpuGuard < kEgCpuGuardCount ? raw.edgeguardCpuGuard : 0u;
        c.techchaseRole = raw.techchaseRole < kTcRoleCount ? raw.techchaseRole : 0u;
        c.tcdChaserStyle = raw.tcdChaserStyle < 4u ? raw.tcdChaserStyle : 0u;
        c.tcdReactionDelay = raw.tcdReactionDelay < 14u
                                 ? 14u
                                 : (raw.tcdReactionDelay > 22u ? 22u : raw.tcdReactionDelay);
        c.ccRandomDelay = raw.ccRandomDelay != 0 ? 1u : 0u;
        c.shieldDropMixMask = static_cast<u8>(raw.shieldDropMixMask & kSdMixAllMask);
        c.sdiRoutine = raw.sdiRoutine;
        c.sdiMatchupPreset = raw.sdiMatchupPreset;
        c.slideTimingCue = raw.slideTimingCue != 0 ? 1u : 0u;
    }

    u8 resolveScenarioSide(u8 sideMode, u8& altToggle, u32& rng)
    {
        if (sideMode == kScenarioSideAlternate)
        {
            u8 s = static_cast<u8>(altToggle & 1u);
            altToggle = static_cast<u8>(s ^ 1u);
            return s;
        }
        if (sideMode == kScenarioSideRandom)
        {
            return static_cast<u8>(geomNextRng(rng) & 1u);
        }
        return sideMode == kScenarioSideLeft ? static_cast<u8>(kScenarioSideLeft)
                                             : static_cast<u8>(kScenarioSideRight);
    }

    float applyScenarioPercentVariance(u8 varianceMode, float basePct, u32& rng)
    {
        static const u8 kPctSpread[kScenarioVarCount] = {0u, 6u, 14u, 25u};
        if (varianceMode == kScenarioVarOff || varianceMode >= kScenarioVarCount)
        {
            return basePct;
        }
        int spread = static_cast<int>(kPctSpread[varianceMode]);
        int delta = static_cast<int>(geomNextRng(rng) % static_cast<u32>(spread * 2 + 1)) - spread;
        return clampf(basePct + i2f(delta), 0.0f, 999.0f);
    }

    bool scenarioVarianceTargetsCpu(u8 preset, u8 shieldRole, u8 grabAction, u8 edgeguardRole)
    {
        return preset == kScenarioComboLab || preset == kScenarioTechchase
               || (preset == kScenarioEdgeguard && edgeguardRole == kEgRoleOffense)
               || (preset == kScenarioShieldPressure && shieldRole == kShieldRoleOffense)
               || (preset == kScenarioGrabDefense && grabAction == kGrabActStand);
    }

    void scenarioStateInit(ScenarioState& st)
    {
        memset(&st, 0, sizeof(st));
        st.lastCfg.autoReset = 1;
        st.lastCfg.leniency = 1;
        st.rng = 0x51A7C0DEu;
        st.lastCorrectWritten[0] = 0xFF;
        st.lastCorrectWritten[1] = 0xFF;
        st.techReactionFrames = -1;
        st.liveCpuFtKind = -1;
    }

    void scenarioTransientReset(ScenarioState& st)
    {
        clearCycleTrackers(st);
    }

    void scenarioCpuStateReset(ScenarioCpuState& st)
    {
        memset(&st, 0, sizeof(st));
    }

    void reapplyActiveScenarioOverrides(const ScenarioState& st, const ScenarioConfig& rawCfg, main::Settings& s)
    {
        if (st.activePreset == kScenarioOff || st.activePreset == kScenarioComboLab)
        {
            return;
        }
        ScenarioConfig cfg;
        sanitizeScenarioConfigInto(rawCfg, cfg);
        cfg.preset = st.activePreset;
        applyPresetOverrides(cfg, s, st.liveCpuFtKind, st.sdiUserPctOverride);
    }

    bool applyScenarioConfig(ScenarioState& st, const ScenarioConfig& rawCfg, main::Settings& s)
    {
        ScenarioConfig cfg;
        sanitizeScenarioConfigInto(rawCfg, cfg);
        ScenarioConfig prev;
        memcpy(&prev, &st.lastCfg, sizeof(prev));
        memcpy(&st.lastCfg, &cfg, sizeof(cfg));

        if (cfg.preset == st.activePreset)
        {
            if (cfg.preset == kScenarioMultiHitSdi && s.general.playerPercent != st.sdiLastAutoPct)
            {
                st.sdiUserPctOverride = true;
            }
            TM_STATIC_ASSERT(static_cast<int>(kTechBestSlot) == static_cast<int>(drills::kBestSlotTechchase), tm_scen_tech_best_slot_match);
            TM_STATIC_ASSERT(offsetof(ScenarioConfig, techEscape) == 15
                                 && offsetof(ScenarioConfig, techShowReaction) == 21
                                 && offsetof(ScenarioConfig, edgeguardMixup) == 26
                                 && offsetof(ScenarioConfig, edgeguardReset) == 34
                                 && offsetof(ScenarioConfig, variance) == 35
                                 && offsetof(ScenarioConfig, spacingOffset) == 36,
                             tm_scen_nonlayout_field_offsets);
            bool extChanged = bytesDiffer(&prev.leniency, &cfg.leniency,
                                          offsetof(ScenarioConfig, slideTimingCue) - offsetof(ScenarioConfig, leniency));
            bool cueOnlyChanged = !extChanged && !bytesDiffer(&prev, &cfg, 36)
                                  && prev.slideTimingCue != cfg.slideTimingCue;
            if (cfg.preset == kScenarioOff || (!bytesDiffer(&prev, &cfg, 36) && !extChanged && !cueOnlyChanged))
            {
                return false;
            }
            if (cueOnlyChanged)
            {
                return false;
            }
            bool techOptsChanged = bytesDiffer(&prev.techEscape, &cfg.techEscape, 6);
            // Non-layout fields: preset(0), autoReset(1), techEscape..techShowReaction(15..21),
            // edgeguardMixup(26), edgeguardReset(34). variance(35) is a layout field.
            const u8* pb = reinterpret_cast<const u8*>(&prev);
            const u8* cb = reinterpret_cast<const u8*>(&cfg);
            static const u32 kNonLayoutBits = (1u << 0) | (1u << 1) | (0x7Fu << 15) | (1u << 26);
            bool layoutChanged = extChanged;
            for (int i = 2; !layoutChanged && i < 36; i++)
            {
                bool isLayout = i < 32 ? (((kNonLayoutBits >> i) & 1u) == 0) : (i != 34);
                if (isLayout && pb[i] != cb[i]) { layoutChanged = true; break; }
            }
            bool edgeMixupChanged = cfg.edgeguardMixup != prev.edgeguardMixup;
            bool edgeAutoChanged = cfg.autoReset != prev.autoReset;
            if (cfg.preset == kScenarioComboLab)
            {
                // Preserve user-tuned Combo Lab trainer/CPU settings across Random % or Auto-Reset toggles.
                if (edgeAutoChanged)
                {
                    s.comboTrainer.fixPosition = cfg.autoReset != 0 ? 1 : 0;
                }
            }
            bool roleOrPresetModeChanged =
                (cfg.preset == kScenarioShieldPressure && cfg.shieldRole != prev.shieldRole)
                || (cfg.preset == kScenarioEdgeguard && cfg.edgeguardRole != prev.edgeguardRole)
                || (cfg.preset == kScenarioTechchase && cfg.techchaseRole != prev.techchaseRole)
                || (cfg.preset == kScenarioLedgetech
                    && (ledgetechIsOffstageDair(cfg.ledgetechAttack) != ledgetechIsOffstageDair(prev.ledgetechAttack)))
                || (cfg.preset == kScenarioMultiHitSdi
                    && (cfg.sdiRoutine != prev.sdiRoutine || cfg.sdiMatchupPreset != prev.sdiMatchupPreset))
                || (cfg.preset == kScenarioSlideOff && cfg.slideOffPreset != prev.slideOffPreset)
                || (cfg.preset == kScenarioCrouchCancel && (cfg.ccPreset != prev.ccPreset || cfg.ccPercent != prev.ccPercent))
                || (cfg.preset == kScenarioGrabDefense && (cfg.grabAction != prev.grabAction || cfg.grabPctMode != prev.grabPctMode));
            bool needReapply =
                roleOrPresetModeChanged
                || (cfg.preset == kScenarioShieldPressure && cfg.oosAction != prev.oosAction)
                || (cfg.preset == kScenarioTechchase && techOptsChanged)
                || (cfg.preset == kScenarioLedgetech && cfg.leniency != prev.leniency)
                || (cfg.preset == kScenarioMultiHitSdi && cfg.leniency != prev.leniency)
                || (cfg.preset == kScenarioShieldDrop
                    && (cfg.shieldDropAttack != prev.shieldDropAttack
                        || cfg.shieldDropMixMask != prev.shieldDropMixMask))
                || (cfg.preset == kScenarioEdgeguard && (edgeMixupChanged || edgeAutoChanged));
            if (needReapply)
            {
                if (cfg.preset == kScenarioMultiHitSdi && roleOrPresetModeChanged)
                {
                    st.sdiUserPctOverride = false;
                    st.sdiSurvValid = 0u;
                }
                // Restore snapshot only on major role/preset transitions so toggling Random %,
                // Auto-Reset, or sub-knobs never wipes user-edited percents, Ledge Option, or Mixup Weights.
                if (roleOrPresetModeChanged && st.snapshotActive) copySnapshotTo(st, s);
                applyPresetOverrides(cfg, s, st.liveCpuFtKind, st.sdiUserPctOverride);
                if (cfg.preset == kScenarioMultiHitSdi && !st.sdiUserPctOverride)
                {
                    st.sdiLastAutoPct = s.general.playerPercent;
                }
            }
            if (extChanged || (cfg.preset == kScenarioShieldPressure && cfg.shieldRole != prev.shieldRole)
                || (cfg.preset == kScenarioGrabDefense && cfg.grabAction != prev.grabAction))
            {
                clearEventTelemetry(st);
                st.lastFailReason = kFailNone;
                st.consecutiveSameFail = 0;
                st.activeTipReason = kFailNone;
                st.tipTimer = 0;
                st.scenarioStreak = 0;
                st.scenarioRepArmed = false;
                st.scenarioRepCleared = false;
                st.techStreak = 0;
                st.grabEscapeFrames = 0;
                st.shieldHitCount = 0;
            }
            if (layoutChanged) st.pendingReset = true;
            return layoutChanged || techOptsChanged || edgeMixupChanged || edgeAutoChanged;
        }

        if (cfg.preset == kScenarioOff)
        {
            restoreScenarioSnapshot(st, s);
            st.activePreset = kScenarioOff;
            st.pendingReset = false;
            st.hasPlatform = false;
            clearCycleTrackers(st);
            return true;
        }

        // Snapshot pre-preset settings ONLY on Off -> Preset transition.
        if (!st.snapshotActive)
        {
            transferSnapshot(st, s, false);
            st.snapshotActive = true;
        }
        else
        {
            copySnapshotTo(st, s);
        }

        st.sdiUserPctOverride = false;
        st.sdiSurvValid = 0u;
        applyPresetOverrides(cfg, s, st.liveCpuFtKind, false);
        st.sdiLastAutoPct = s.general.playerPercent;
        st.activePreset = cfg.preset;
        st.altSideToggle = 0u;
        st.pendingReset = true;
        clearEventTelemetry(st);
        st.grabEscapeFrames = 0;
        st.shieldHitCount = 0;
        st.techResult = kTechResNone;
        st.techDeltaFrames = 0;
        st.techReactionFrames = -1;
        st.techStreak = 0;
        st.lastFailReason = kFailNone;
        st.consecutiveSameFail = 0;
        st.activeTipReason = kFailNone;
        st.tipTimer = 0;
        st.sdiNoContest = false;
        clearCycleTrackers(st);
        return true;
    }

    void restoreScenarioSnapshot(ScenarioState& st, main::Settings& s)
    {
        if (st.snapshotActive)
        {
            copySnapshotTo(st, s);
            st.snapshotActive = false;
        }
    }

    void discardScenarioSnapshot(ScenarioState& st)
    {
        st.snapshotActive = false;
        st.activePreset = kScenarioOff;
        st.pendingReset = false;
        st.hasPlatform = false;
        clearCycleTrackers(st);
    }

    void projectScenarioSavedView(const ScenarioState& st, main::Settings& s)
    {
        if (st.snapshotActive)
        {
            copySnapshotTo(st, s);
        }
    }

    void requestScenarioManualReset(ScenarioState& st)
    {
        if (st.activePreset != kScenarioOff)
        {
            st.pendingReset = true;
            clearEventTelemetry(st);
            clearCycleTrackers(st);
        }
    }


#pragma dont_inline on
#ifndef TM_MODULE_EXTRA
    static const char kPlateStr[] =
        // 0..22: labels
        "Cleared\0Mode\0Side\0OoS\0CPU\0Role\0Hits\0Exit\0Method\0Plat\0Result\0Punish\0Edge\0"
        "Timing\0Spike\0Attack\0Throw DI\0Goal\0Breakout\0Speed\0SDI\0Saved\0Streak\0"
        // 23..48: common values
        "Ready\0--\0Launch\0Left\0Right\0Random\0Punished\0Blocked\0Offense\0Punish Closed\0"
        "Unscored\0Missed\0Dropped\0No Plat\0Slide-Off\0No Tech\0Wall Bounce\0Ground Tech\0"
        "Missed Wall\0Wall Tech\0D-Air\0Stand\0Hold\0" "1 Hit\0Retry\0No Press\0"
        // 49..69: snprintf formats
        "%u / %u\0%s / %s\0%uf Late\0%u\0Drop f%u\0Plat %u\0%uf Shield\0%du  P%u\0"
        "Frame %u/20\0%u / %uf\0%uf Out\0%u%%\0%uf Held\0%u Hits\0Hit 1: %u/%u\0"
        "0/%u\0-%df Hitstun\0%u (Best %u)\0%u/20 No Wall\0Lockout: %u\0%uf Early\0"
        "f1 Perfect\0+%uf Late\0"
        // 72..77: shield defense attacks
        "SHFFL Nair\0SHFFL Dair\0SHFFL Bair\0Dash Attack\0Getup Attack\0Random\0"
        // 78..83: shield drop fail labels
        "Spot Dodge\0Roll\0Jump\0Shield Off\0Grab\0Slid Off\0"
        // 84..86: shield drop method labels
        "Base\0Axe / UCF\0Shai\0"
        // 87..90: slide-off outcome labels
        "Slid Off\0Tech Roll\0Launched\0Stuck\0"
        // 91..98: ledgetech attack short tokens (91..97 match LedgetechAttack 0..6)
        "F-Sm\0D-Sm\0D-Tilt\0F-Tilt\0D-Air\0B-Air\0Rand\0Random\0"
        // 99..105: reserved (legacy hardcoded Ledgetech character presets retired)
        "\0\0\0\0\0\0\0"
        // 106..108: ledgetech pass labels
        "Wall Tech\0Walljump Tech\0Ceiling Tech\0"
        // 109..112: grab DI goals
        "Auto\0Survival\0Away\0In\0"
        // 113..115: grab DI grades
        "Good DI\0Weak DI\0Bad DI\0"
        // 116..122: SDI outcome labels
        "Escaped\0Survived\0Hit 2\0Hit Shine\0KO\0No SDI\0CPU Whiffed\0"
        // 123..128: Floorhug / CC labels
        "Floorhug\0Floorhug\0Crouch Cancel\0ASDI-Down\0Too High %\0No Down\0"
        // 129..144: Shield Pressure Offense & Defense FSM labels / formats
        "Gap\0Adv\0String\0Hold Shield\0Hit\0Stuffed!\0Shield Break\0Cross-up\0"
        "Safe\0Escaped\0Disengaged\0Pressure\0Punished (f%u)\0%uf\0+%df\0%df\0"
        // 145..149: Ledgetech Pass D labels / formats
        "Drop Bair\0Ledge Bair\0No Contest\0f%u/20  SDI %u\0Lockout: %uf\0"
        // 150..158: Edgeguard Offense & Defense Panel B labels
        "Edgeguard!\0Recovered\0Ledge Grabbed\0KO'd\0Mix\0Hold Ledge\0Smash Ledge\0Offstage Air\0Stage Ctrl\0"
        // 159..168: Crouch Cancel overhaul Panel B labels / formats
        "Punished!\0CC Only\0Grabbed\0Good Read!\0True CC\0Ground Tech\0Over %u%%\0Under %u%%\0Cutoff\0ASDI Tech\0"
        // 169..180: Self-teaching Slide-Off Panel B outcomes, savings, & coaching cues + SDI Low SDI
        "Slid Off!\0Tech Rolled\0No ASDI-Down\0Stopped Short\0Punish +%uf\0Saved %uf Lag\0Tip\0Hold C-Down\0No L/R\0DI Out\0"
        "Low SDI\0%u/%u (Need %u)";
#endif

    static const char* plateStr(int idx)
    {
#ifdef TM_MODULE_EXTRA
        return extraString(kExtraStrScenPlate, static_cast<u8>(idx));
#else
        return nulIdxStr(kPlateStr, idx);
#endif
    }

    static void setRowS(ScenarioHudRow& row, u8 lblIdx, const char* val, u32 col)
    {
        row.label = plateStr(lblIdx);
        snprintf(row.value, sizeof(row.value), "%s", val);
        row.valueColor = col;
    }

    static void setRowI(ScenarioHudRow& row, u8 lblIdx, u8 valIdx, u32 col)
    {
        setRowS(row, lblIdx, plateStr(valIdx), col);
    }

    static void fmtRow1(ScenarioHudRow& row, u8 lblIdx, u8 fmtIdx, u32 col, unsigned a)
    {
        row.label = plateStr(lblIdx);
        snprintf(row.value, sizeof(row.value), plateStr(fmtIdx), a);
        row.valueColor = col;
    }

    static void fmtRow2(ScenarioHudRow& row, u8 lblIdx, u8 fmtIdx, u32 col, unsigned a, unsigned b)
    {
        row.label = plateStr(lblIdx);
        snprintf(row.value, sizeof(row.value), plateStr(fmtIdx), a, b);
        row.valueColor = col;
    }

    static void formatStreakRow(const ScenarioState& st, ScenarioHudRow& row)
    {
        u32 col = st.scenarioStreak > 0u ? kScenarioPlateGold : kScenarioPlateMuted;
        if (st.scenarioBest > 0u) fmtRow2(row, 22, 66, col, st.scenarioStreak, st.scenarioBest);
        else fmtRow1(row, 22, 52, col, st.scenarioStreak);
    }

    static void formatLtFailTiming(const ScenarioState& st, ScenarioHudRow& row, bool noWallCase)
    {
        if (noWallCase && !st.ltTouchedWall && st.ltFrameInWin > 0u) fmtRow1(row, 13, 67, kScenarioPlateAmber, st.ltFrameInWin);
        else if (st.ltLockoutLeft > 0u) fmtRow1(row, 13, 149, kScenarioPlateAmber, st.ltLockoutLeft);
        else if (st.ltDeltaFrames < -static_cast<s16>(kTechWindowFrames)) fmtRow1(row, 13, 69, kScenarioPlateAmber, static_cast<unsigned>(-st.ltDeltaFrames - kTechWindowFrames));
        else if (st.ltDeltaFrames > 0) fmtRow1(row, 13, 51, kScenarioPlateAmber, static_cast<unsigned>(st.ltDeltaFrames));
        else setRowI(row, 13, 48, kScenarioPlateAmber);
    }

    static unsigned sdiDistTenths(const ScenarioState& st)
    {
        float dist = scenarioSdiDist(st.sdiDispX, st.sdiDispY);
        float clamped = math::clampf(dist, 0.0f, 99.9f);
        return static_cast<unsigned>(math::clampFloatToS32(clamped * 10.0f + 0.5f, 0, 999));
    }
#pragma dont_inline reset

    bool formatScenarioStatPlate(const ScenarioState& st, const ScenarioConfig& rawCfg, ScenarioHudPlate& out)
    {
        memset(&out, 0, sizeof(out));
        u8 p = st.activePreset;
        if (p < kScenarioEdgeguard || p >= kScenarioCount)
        {
            return false;
        }
        ScenarioConfig cfg;
        sanitizeScenarioConfigInto(rawCfg, cfg);
        out.count = 3;

        fmtRow2(out.rows[2], 0, 49, st.completionCount > 0u ? kScenarioPlateGreen : kScenarioPlateWhite,
                st.completionCount, st.resetCount);

        if (p == kScenarioEdgeguard)
        {
            formatStreakRow(st, out.rows[2]);
            if (cfg.edgeguardRole == kEgRoleDefense)
            {
                if (st.egLastOutcome == kEgOutRecovered) setRowI(out.rows[0], 10, 151, kScenarioPlateGreen);
                else if (st.egLastOutcome == kEgOutLedge) setRowI(out.rows[0], 10, 152, kScenarioPlateGreen);
                else if (st.egLastOutcome == kEgOutKoFail) setRowI(out.rows[0], 10, 153, kScenarioPlateRed);
                else setRowI(out.rows[0], 10, 23, kScenarioPlateMuted);
                u8 g = st.egLastCpuGuard != 0u ? st.egLastCpuGuard
                                               : (st.egResolvedCpuGuard != 0u ? st.egResolvedCpuGuard : cfg.edgeguardCpuGuard);
                setRowI(out.rows[1], 4, static_cast<u8>(154u + (g < kEgCpuGuardCount ? g : 0u)), kScenarioPlateWhite);
            }
            else
            {
                if (st.egLastOutcome == kEgOutKoClear) setRowI(out.rows[0], 10, 150, kScenarioPlateGreen);
                else if (st.egLastOutcome == kEgOutRecovered) setRowI(out.rows[0], 10, 151, kScenarioPlateRed);
                else if (st.egLastOutcome == kEgOutLedge) setRowI(out.rows[0], 10, 152, kScenarioPlateAmber);
                else setRowI(out.rows[0], 10, 23, kScenarioPlateMuted);
                fmtRow2(out.rows[1], 0, 49, st.completionCount > 0u ? kScenarioPlateGreen : kScenarioPlateWhite,
                        st.completionCount, st.resetCount);
            }
        }
        else if (p == kScenarioShieldPressure)
        {
            if (cfg.shieldRole == kShieldRoleDefense)
            {
                if (st.oosLastResult == kOosOutPunished)
                {
                    fmtRow1(out.rows[0], 10, 141, kScenarioPlateGreen, st.oosActFrame > 0u ? st.oosActFrame : 1u);
                }
                else if (st.oosLastResult == kOosOutLate)
                {
                    fmtRow1(out.rows[0], 10, 71, kScenarioPlateRed, st.oosLateFrames > 0u ? st.oosLateFrames : 1u);
                }
                else if (st.oosLastResult == kOosOutHit)
                {
                    setRowI(out.rows[0], 10, 133, kScenarioPlateRed);
                }
                else if (st.oosLastResult == kOosOutBlocked)
                {
                    setRowI(out.rows[0], 10, 30, kScenarioPlateGold);
                }
                else
                {
                    setRowI(out.rows[0], 10, 132, kScenarioPlateMuted);
                }
                u8 atk = (cfg.shieldDefAttack == kShieldDefRandom && st.resetCount > 0u) ? st.resolvedShieldDefAtk
                                                                                         : cfg.shieldDefAttack;
                setRowI(out.rows[1], 4, static_cast<u8>(72u + (atk < kShieldDefCount ? atk : 0u)), kScenarioPlateWhite);
                formatStreakRow(st, out.rows[2]);
            }
            else
            {
                // Offense Panel B: Result | Gap/Adv | String (Best) - frozen across warps until next shield hit!
                bool livePress = st.spOffPhase == kSpOffPressure;
                u8 res = st.spOffResult;
                if (livePress)
                {
                    setRowI(out.rows[0], 10, 140, kScenarioPlateGold);
                }
                else if (res == kSpOffOutStuffed)
                {
                    setRowI(out.rows[0], 10, 134, kScenarioPlateGreen);
                }
                else if (res == kSpOffOutShieldBreak)
                {
                    setRowI(out.rows[0], 10, 135, kScenarioPlateGold);
                }
                else if (res == kSpOffOutPunished)
                {
                    setRowI(out.rows[0], 10, 29, kScenarioPlateRed);
                }
                else if (res == kSpOffOutCrossUp)
                {
                    setRowI(out.rows[0], 10, 136, kScenarioPlateGreen);
                }
                else if (res == kSpOffOutSafe)
                {
                    setRowI(out.rows[0], 10, 137, kScenarioPlateGreen);
                }
                else if (res == kSpOffOutEscaped)
                {
                    setRowI(out.rows[0], 10, 138, kScenarioPlateAmber);
                }
                else if (res == kSpOffOutDisengaged)
                {
                    setRowI(out.rows[0], 10, 139, kScenarioPlateMuted);
                }
                else
                {
                    setRowI(out.rows[0], 10, 23, kScenarioPlateMuted);
                }

                // Row 1: Gap or Adv (on Cross-up / Safe show honest Adv if available so player sees frame data!).
                bool hasGap = livePress ? st.spOffHasGap : st.spOffDispHasGap;
                u8 gapVal = livePress ? st.spOffCpuGapFrames : st.spOffDispGap;
                if (livePress && st.spOffHasGap && st.spOffInStun) gapVal = st.spOffLastGap;
                bool hasAdv = livePress ? st.spOffHasAdv : st.spOffDispHasAdv;
                s16 advVal = livePress ? st.spOffLastAdv : st.spOffDispAdv;
                bool preferAdv = !livePress && (res == kSpOffOutCrossUp || res == kSpOffOutSafe) && hasAdv;
                if (hasGap && !preferAdv)
                {
                    u32 gCol = gapVal == 0u ? kScenarioPlateGreen
                                            : (gapVal <= 3u ? kScenarioPlateGold : kScenarioPlateRed);
                    fmtRow1(out.rows[1], 129, 142, gCol, gapVal);
                }
                else if (hasAdv)
                {
                    u32 aCol = advVal >= 0 ? kScenarioPlateGreen
                                           : (advVal >= -2 ? kScenarioPlateGold : kScenarioPlateRed);
                    out.rows[1].label = plateStr(130);
                    snprintf(out.rows[1].value, sizeof(out.rows[1].value),
                             plateStr(advVal > 0 ? 143 : 144), static_cast<int>(advVal));
                    out.rows[1].valueColor = aCol;
                }
                else
                {
                    setRowI(out.rows[1], 130, 24, kScenarioPlateMuted);
                }

                // Row 2: String (Best) - never zeroed on Punished/fail!
                u16 curStr = livePress ? st.spOffStringHits : st.spOffDispString;
                u16 bestStr = st.spOffBestString > curStr ? st.spOffBestString : curStr;
                u32 sCol = curStr > 0u ? kScenarioPlateWhite : kScenarioPlateMuted;
                if (bestStr > 0u) fmtRow2(out.rows[2], 131, 66, sCol, curStr, bestStr);
                else fmtRow1(out.rows[2], 131, 52, sCol, curStr);
            }
        }
        else if (p == kScenarioShieldDrop)
        {
            formatStreakRow(st, out.rows[2]);
            if (st.sdExitKind == kSdExitPass)
            {
                fmtRow1(out.rows[0], 7, 53, kScenarioPlateGreen, st.sdDropFrames > 0u ? st.sdDropFrames : 1u);
                setRowI(out.rows[1], 8, static_cast<u8>(84u + (st.sdMethod < 3u ? st.sdMethod : 0u)), kScenarioPlateWhite);
            }
            else if (st.sdExitKind == kSdExitLate)
            {
                fmtRow1(out.rows[0], 7, 51, kScenarioPlateRed, st.sdLateFrames > 0u ? st.sdLateFrames : 1u);
                setRowI(out.rows[1], 8, 32, kScenarioPlateAmber);
            }
            else if (st.sdExitKind >= kSdExitSpotDodge && st.sdExitKind <= kSdExitSlidOff)
            {
                bool slid = st.sdExitKind == kSdExitSlidOff;
                u32 col = slid ? kScenarioPlateMuted : kScenarioPlateRed;
                setRowI(out.rows[0], 7, static_cast<u8>(78u + (st.sdExitKind - kSdExitSpotDodge)), col);
                setRowI(out.rows[1], 8, slid ? 33 : 34, col);
            }
            else
            {
                setRowI(out.rows[0], 7, st.sawShieldDrop ? 35 : 23,
                        st.sawShieldDrop ? kScenarioPlateGreen : kScenarioPlateMuted);
                if (st.hasPlatform) fmtRow1(out.rows[1], 9, 54, kScenarioPlateWhite, st.resolvedPlatformSlot + 1u);
                else setRowI(out.rows[1], 9, 36, kScenarioPlateAmber);
            }
        }
        else if (p == kScenarioSlideOff)
        {
            formatStreakRow(st, out.rows[2]);
            if (st.slideOutcome == kSlideOutPunished)
            {
                setRowI(out.rows[0], 10, 159, kScenarioPlateGreen);
            }
            else if (st.slideOutcome >= kSlideOutPass && st.slideOutcome <= kSlideOutStuck)
            {
                setRowI(out.rows[0], 10, static_cast<u8>(169u + (st.slideOutcome - kSlideOutPass)),
                        st.slideOutcome == kSlideOutPass ? kScenarioPlateGreen : kScenarioPlateRed);
            }
            else
            {
                setRowI(out.rows[0], 10, st.sawSlideOff ? 169 : 23,
                        st.sawSlideOff ? kScenarioPlateGreen : kScenarioPlateMuted);
            }

            if (st.slideOutcome == kSlideOutPunished)
            {
                fmtRow1(out.rows[1], 11, 173, kScenarioPlateGreen,
                        st.slidePunishElapsed > 0u ? st.slidePunishElapsed : 1u);
            }
            else if (st.slideOutcome == kSlideOutPass)
            {
                if (st.slideEvalOutcome == 1u)
                {
                    setRowI(out.rows[1], 13, 70, kScenarioPlateGreen);
                }
                else if (st.slideEvalOutcome == 2u)
                {
                    u32 tCol = st.slideEvalWasted <= 3u ? kScenarioPlateGold : kScenarioPlateRed;
                    fmtRow1(out.rows[1], 13, 71, tCol, st.slideEvalWasted > 0u ? st.slideEvalWasted : 1u);
                }
                else if (st.slideSavedLag > 0u)
                {
                    fmtRow1(out.rows[1], 21, 174, kScenarioPlateGreen, st.slideSavedLag);
                }
                else if (st.slidePunishFrames > 0u)
                {
                    fmtRow1(out.rows[1], 11, 55, kScenarioPlateGold, st.slidePunishFrames);
                }
                else
                {
                    setRowI(out.rows[1], 13, 24, kScenarioPlateMuted);
                }
            }
            else if (st.slideOutcome == kSlideOutLaunched)
            {
                setRowI(out.rows[1], 175, 176, kScenarioPlateAmber);
            }
            else if (st.slideOutcome == kSlideOutTechRoll)
            {
                setRowI(out.rows[1], 175, 177, kScenarioPlateAmber);
            }
            else if (st.slideOutcome == kSlideOutStuck)
            {
                setRowI(out.rows[1], 175, 178, kScenarioPlateAmber);
            }
            else if (st.hasPlatform)
            {
                int ed = math::clampFloatToS32(st.slideEdgeDist + 0.5f, 0, 999);
                fmtRow2(out.rows[1], 12, 56, kScenarioPlateWhite, static_cast<unsigned>(ed < 1 ? 9 : ed),
                        st.resolvedPlatformSlot + 1u);
            }
            else
            {
                setRowI(out.rows[1], 12, 36, kScenarioPlateAmber);
            }
        }
        else if (p == kScenarioLedgetech)
        {
            formatStreakRow(st, out.rows[2]);

            if (st.ltOutcome >= kLtOutWallTech && st.ltOutcome <= kLtOutCeilTech)
            {
                setRowI(out.rows[0], 10, static_cast<u8>(106u + (st.ltOutcome - kLtOutWallTech)), kScenarioPlateGreen);
                unsigned fw = st.ltFrameInWin > 0u ? st.ltFrameInWin : 1u;
                if (st.ltDispSdiCount > 0u) fmtRow2(out.rows[1], 13, 148, kScenarioPlateWhite, fw, st.ltDispSdiCount);
                else fmtRow1(out.rows[1], 13, 57, kScenarioPlateWhite, fw);
            }
            else if (st.ltOutcome == kLtOutWallBounce || st.ltOutcome == kLtOutNoTech)
            {
                bool isNoTech = st.ltOutcome == kLtOutNoTech;
                setRowI(out.rows[0], 10, isNoTech ? 38 : 39, kScenarioPlateRed);
                formatLtFailTiming(st, out.rows[1], isNoTech);
            }
            else if (st.ltOutcome == kLtOutGroundTech)
            {
                setRowI(out.rows[0], 10, 40, kScenarioPlateAmber);
                setRowI(out.rows[1], 13, 41, kScenarioPlateAmber);
            }
            else
            {
                u8 resIdx = st.ltPhase == kLtNoContest ? 147u : (st.sawWallTech ? 42u : 23u);
                u32 resCol = (st.ltPhase != kLtNoContest && st.sawWallTech) ? kScenarioPlateGreen : kScenarioPlateMuted;
                setRowI(out.rows[0], 10, resIdx, resCol);
                u8 atk = (cfg.ledgetechAttack == kLtAtkRandom && st.resetCount > 0u) ? st.resolvedLedgetechAttack
                                                                                     : cfg.ledgetechAttack;
                u8 tokIdx = atk < kLtAtkCount ? static_cast<u8>(91u + atk) : 97u;
                out.rows[1].label = plateStr(ledgetechIsOffstageDair(atk) ? 14 : 15);
                snprintf(out.rows[1].value, sizeof(out.rows[1].value), "%s %s",
                         scenarioShortFighterName(st.liveCpuFtKind), plateStr(tokIdx));
                out.rows[1].valueColor = kScenarioPlateWhite;
            }
        }
        else if (p == kScenarioGrabDefense)
        {
            formatStreakRow(st, out.rows[2]);
            if (cfg.grabAction >= kGrabActRandThrow && cfg.grabAction <= kGrabActDThrow
                && (!st.sawGrabEscape || st.grabDiGrade != kGrabDiNone))
            {
                if (st.grabDiGrade >= kGrabDiGood && st.grabDiGrade <= kGrabDiBad)
                {
                    u32 col = st.grabDiGrade == kGrabDiGood
                                  ? kScenarioPlateGreen
                                  : (st.grabDiGrade == kGrabDiWeak ? kScenarioPlateAmber : kScenarioPlateRed);
                    setRowI(out.rows[0], 16, static_cast<u8>(113u + (st.grabDiGrade - 1u)), col);
                }
                else setRowI(out.rows[0], 16, 23, kScenarioPlateMuted);
                setRowI(out.rows[1], 17, static_cast<u8>(109u + (cfg.grabDiGoal < 4u ? cfg.grabDiGoal : 0u)),
                        kScenarioPlateWhite);
            }
            else if (st.gdPhase == kGdHeld && st.grabEscapeFrames > 0u)
            {
                fmtRow1(out.rows[0], 18, 61, kScenarioPlateGold, st.grabEscapeFrames);
                setRowI(out.rows[1], 19, 24, kScenarioPlateMuted);
            }
            else if (st.sawGrabEscape)
            {
                if (st.grabOptFrames > 0u) fmtRow2(out.rows[0], 18, 58, kScenarioPlateGreen, st.grabEscapeFrames, st.grabOptFrames);
                else fmtRow1(out.rows[0], 18, 59, kScenarioPlateGreen, st.grabEscapeFrames);
                fmtRow1(out.rows[1], 19, 60, st.grabSpeedPct >= 80u ? kScenarioPlateGreen : kScenarioPlateWhite,
                        st.grabSpeedPct > 0u ? st.grabSpeedPct : 100u);
            }
            else
            {
                setRowI(out.rows[0], 18, 23, kScenarioPlateMuted);
                setRowI(out.rows[1], 19, cfg.grabAction == kGrabActStand ? 44 : 45, kScenarioPlateWhite);
            }
        }
        else if (p == kScenarioMultiHitSdi)
        {
            formatStreakRow(st, out.rows[2]);
            u8 outCode = st.sdiDispOutcome;
            if (outCode == kSdiOutNone && st.sdiDispEscaped) outCode = kSdiOutEscaped;
            if (outCode >= kSdiOutEscaped && outCode <= kSdiOutWhiffed)
            {
                u32 col = outCode <= kSdiOutSurvived
                              ? kScenarioPlateGreen
                              : (outCode == kSdiOutWhiffed ? kScenarioPlateMuted : kScenarioPlateRed);
                setRowI(out.rows[0], 10, static_cast<u8>(116u + (outCode - 1u)), col);
            }
            else if (outCode == kSdiOutLowSdi)
            {
                setRowI(out.rows[0], 10, 179, kScenarioPlateRed);
            }
            else
            {
                setRowI(out.rows[0], 10, 23, kScenarioPlateMuted);
            }

            if (outCode == kSdiOutWhiffed)
            {
                setRowI(out.rows[1], 20, 24, kScenarioPlateMuted);
            }
            else if (outCode == kSdiOutHit2 && st.sdiDispHitRecCount > 0u)
            {
                fmtRow2(out.rows[1], 20, 63, kScenarioPlateAmber,
                        st.sdiDispHits[0].inputs, st.sdiDispHits[0].possible);
            }
            else if (outCode == kSdiOutLowSdi)
            {
                out.rows[1].label = plateStr(20);
                snprintf(out.rows[1].value, sizeof(out.rows[1].value), plateStr(180),
                         static_cast<unsigned>(st.sdiDispTotalInputs),
                         static_cast<unsigned>(st.sdiDispTotalPossible),
                         static_cast<unsigned>(st.sdiDispMinInputs > 0u ? st.sdiDispMinInputs : 2u));
                out.rows[1].valueColor = kScenarioPlateAmber;
            }
            else if (outCode == kSdiOutNoSdi || (outCode == kSdiOutKo && st.sdiDispTotalInputs == 0u))
            {
                fmtRow1(out.rows[1], 20, 64, kScenarioPlateAmber, st.sdiDispTotalPossible);
            }
            else if (st.sdiDispTotalPossible > 0u)
            {
                unsigned t10 = sdiDistTenths(st);
                out.rows[1].label = plateStr(20);
                snprintf(out.rows[1].value, sizeof(out.rows[1].value), "%u/%u  %u.%uu",
                         static_cast<unsigned>(st.sdiDispTotalInputs),
                         static_cast<unsigned>(st.sdiDispTotalPossible),
                         t10 / 10u, t10 % 10u);
                out.rows[1].valueColor = st.sdiDispTotalInputs > 0u ? kScenarioPlateWhite : kScenarioPlateMuted;
            }
            else if (st.sdiDispHitCount > 0u || st.sdiDispHitlagFrames > 0u)
            {
                unsigned t10 = sdiDistTenths(st);
                out.rows[1].label = plateStr(20);
                snprintf(out.rows[1].value, sizeof(out.rows[1].value), "%u.%uu", t10 / 10u, t10 % 10u);
                out.rows[1].valueColor = t10 >= 5u ? kScenarioPlateWhite : kScenarioPlateMuted;
            }
            else
            {
                setRowI(out.rows[1], 20, 24, kScenarioPlateMuted);
            }
        }
        else if (p == kScenarioCrouchCancel)
        {
            formatStreakRow(st, out.rows[2]);
            if (st.ccOutcome == kCcOutPunished) setRowI(out.rows[0], 10, 159, kScenarioPlateGreen);
            else if (st.ccOutcome == kCcOutGoodRead) setRowI(out.rows[0], 10, 162, kScenarioPlateGreen);
            else if (st.ccOutcome == kCcOutAsdiTech) setRowI(out.rows[0], 10, 164, kScenarioPlateGreen);
            else if (st.ccOutcome == kCcOutCcOnly || st.ccOutcome == kCcOutCc || st.ccOutcome == kCcOutAsdiDown)
            {
                setRowI(out.rows[0], 10, 160, kScenarioPlateAmber);
            }
            else if (st.ccOutcome == kCcOutLate)
            {
                fmtRow1(out.rows[0], 10, 51, kScenarioPlateRed, st.ccLateFrames > 0u ? st.ccLateFrames : 1u);
            }
            else if (st.ccOutcome == kCcOutGrabbed) setRowI(out.rows[0], 10, 161, kScenarioPlateRed);
            else if (st.ccOutcome == kCcOutTooHigh) setRowI(out.rows[0], 10, 127, kScenarioPlateRed);
            else if (st.ccOutcome == kCcOutNoDown) setRowI(out.rows[0], 10, 34, kScenarioPlateRed);
            else setRowI(out.rows[0], 10, 23, kScenarioPlateMuted);

            if (cfg.ccPreset == kCcSitCutoffRead && st.ccCutoffValid != 0u)
            {
                fmtRow1(out.rows[1], 167, st.ccCutoffAbove != 0u ? 165 : 166,
                        st.ccCutoffAbove != 0u ? kScenarioPlateAmber : kScenarioPlateWhite,
                        static_cast<unsigned>(st.ccCutoffPct));
            }
            else if (st.ccMethod == kCcMethodTrueCc)
            {
                setRowI(out.rows[1], 8, 163, kScenarioPlateWhite);
            }
            else if (st.ccMethod == kCcMethodAsdiDown)
            {
                setRowI(out.rows[1], 8, 126, kScenarioPlateWhite);
            }
            else if (st.ccMethod == kCcMethodAsdiTech)
            {
                setRowI(out.rows[1], 8, 168, kScenarioPlateWhite);
            }
            else
            {
                setRowI(out.rows[1], 8, 24, kScenarioPlateMuted);
            }
        }
        else
        {
            out.count = 0;
            return false;
        }
        return true;
    }
}
}
