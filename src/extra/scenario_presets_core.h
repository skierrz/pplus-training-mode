#pragma once

#include <cstdio>
#include <string.h>
#include <types.h>

#include "extra/combo_lab_core.h"
#include "extra/stage_geom_math.h"
#include "main/cpu/actions.h"
#include "main/cpu/cpu_settings.h"
#include "main/settings.h"
#include "shared/game/stick.h"
#include "shared/per_char_bests.h"

// Pure host-testable Unified P+ Lab Scenario Preset engine (zero Brawl
// headers). Supports Off + 10 curated scenarios with settings snapshot/restore,
// dynamic stage-geometry placement, 1-frame noclip restore, per-preset
// completion/auto-reset state machines, multi-hit SDI telemetry, 44-fighter
// P+ 3.2.1 auto multi-hit move selection, and CPU pressure input scripting.
namespace tm {
namespace extra {
    enum ScenarioId {
        kScenarioOff = 0,
        kScenarioComboLab = 1,
        kScenarioTechchase = 2,
        kScenarioEdgeguard = 3,
        kScenarioShieldPressure = 4, // Unified "Shield Pressure / OoS"
        kScenarioShieldDrop = 5,
        kScenarioLedgetech = 6,
        kScenarioSlideOff = 7,
        kScenarioGrabDefense = 8,
        kScenarioMultiHitSdi = 9,
        kScenarioCrouchCancel = 10,
        kScenarioCount = 11
    };

    enum ScenarioFlag {
        kScenarioFlagTopBand = 1u << 0,        // Zone 1 top-center timing band
        kScenarioFlagStatPlate = 1u << 1,      // Zone 2 Panel B stat plate
        kScenarioFlagPassFailStreak = 1u << 2, // Tracks scenarioStreak / scenarioBest
        kScenarioFlagDangerResetAny = 1u << 3, // Auto-reset on hmnDanger || cpuDanger
        kScenarioFlagClearCounters = 1u << 4,  // Zero CPU ground/air/shield counters
        kScenarioFlagRecoveryAi = 1u << 5,     // Force P+ recovery AI
        kScenarioFlagTdiNone = 1u << 6,        // Force TDI None
        kScenarioFlagPlayerInfShld = 1u << 7   // Force player infinite shields
    };

    enum ScenarioMinPctSide {
        kMinPctNone = 0,
        kMinPctHmn = 1,
        kMinPctCpu = 2
    };

    struct ScenarioSpec {
        u8 flags;        // bitmask of ScenarioFlag
        u8 graceFrames;  // auto-reset grace window (0 = custom / none)
        u8 minPctSide;   // ScenarioMinPctSide
        u8 minPct;       // floor threshold when minPctSide != kMinPctNone
        u8 targetPct;    // target percent applied when below minPct
        u8 floorSpan4;   // symmetric floor half-span * 4 (0 = custom spawn logic)
        u8 floorRatio20; // symmetric floor halfW ratio * 20
    };

    extern const ScenarioSpec kScenarioSpecs[kScenarioCount];

    inline u8 scenarioPresetFlags(u8 preset)
    {
        return preset < kScenarioCount ? kScenarioSpecs[preset].flags : 0u;
    }

    enum ScenarioSide {
        kScenarioSideRight = 0,
        kScenarioSideLeft = 1,
        kScenarioSideRandom = 2,
        kScenarioSideAlternate = 3,
        kScenarioSideCount = 4
    };

    enum ScenarioVariance {
        kScenarioVarOff = 0,
        kScenarioVarLow = 1,
        kScenarioVarMed = 2,
        kScenarioVarHigh = 3,
        kScenarioVarCount = 4
    };

    enum ScenarioOosAction {
        kOosGrab = 0,
        kOosUpB = 1,
        kOosUpSmash = 2,
        kOosDownB = 3,
        kOosSpotdodge = 4,
        kOosRollAway = 5,
        kOosShNair = 6,
        kOosShBair = 7,
        kOosWavedash = 8,
        kOosRandom = 9,
        kOosCustomPool = 10,
        kOosCount = 11
    };

    enum TechchaseRole {
        kTcRoleOffense = 0,
        kTcRoleDefense = 1,
        kTcRoleCount = 2
    };

    enum TechchaseSetup {
        kTechSetupTumbleDrop = 0,
        kTechSetupFreeHit = 1,
        kTechSetupCount = 2
    };

    enum TechchaseEscape {
        kTechEscIntangFlash = 0,
        kTechEscSpotdodge = 1,
        kTechEscJab = 2,
        kTechEscJump = 3,
        kTechEscShield = 4,
        kTechEscRoll = 5,
        kTechEscNone = 6,
        kTechEscCount = 7
    };

    enum TechchaseTdi {
        kTechTdiRandom = 0,
        kTechTdiNone = 1,
        kTechTdiAway = 2,
        kTechTdiToward = 3,
        kTechTdiSurvival = 4,
        kTechTdiCount = 5
    };

    enum TechchaseResult {
        kTechResNone = 0,
        kTechResCover = 1,
        kTechResEarly = 2,
        kTechResLate = 3
    };

    enum EdgeguardSetup {
        kEgSetupLaunch = 0,
        kEgSetupSpawn = 1,
        kEgSetupCount = 2
    };

    enum EdgeguardStrength {
        kEgStrWeak = 0,
        kEgStrNormal = 1,
        kEgStrStrong = 2,
        kEgStrRandom = 3,
        kEgStrCount = 4
    };

    enum EdgeguardDist {
        kEgDistMid = 0,
        kEgDistDeep = 1,
        kEgDistHigh = 2,
        kEgDistRandom = 3,
        kEgDistCount = 4
    };

    enum EdgeguardDj {
        kEgDjAvail = 0,
        kEgDjSpent = 1,
        kEgDjRandom = 2,
        kEgDjCount = 3
    };

    enum EdgeguardReset {
        kEgResetStageSafe = 0,
        kEgResetLedgeGrab = 1,
        kEgResetCount = 2
    };

    enum EdgeguardRole {
        kEgRoleOffense = 0,
        kEgRoleDefense = 1,
        kEgRoleCount = 2
    };

    enum EdgeguardCpuGuard {
        kEgCpuMix = 0,
        kEgCpuHoldLedge = 1,
        kEgCpuSmashLedge = 2,
        kEgCpuAerial = 3,
        kEgCpuStageControl = 4,
        kEgCpuGuardCount = 5
    };

    enum EdgeguardDefPhase {
        kEgDefIdle = 0,
        kEgDefLaunch = 1,
        kEgDefRecovering = 2,
        kEgDefResolved = 3
    };

    enum EdgeguardOutcome {
        kEgOutNone = 0,
        kEgOutKoClear = 1,
        kEgOutRecovered = 2,
        kEgOutLedge = 3,
        kEgOutKoFail = 4
    };

    enum LedgetechStart {
        kLtStartRevival = 0,
        kLtStartInstant = 1,
        kLtStartCount = 2
    };

    enum LedgetechTiming {
        kLtTimeHoldActive = 0,
        kLtTimeTimed = 1,
        kLtTimeCount = 2
    };

    enum ShieldRole {
        kShieldRoleOffense = 0,
        kShieldRoleDefense = 1,
        kShieldRoleCount = 2
    };

    enum ShieldDefAttack {
        kShieldDefShfflNair = 0,
        kShieldDefAerial = 0, // legacy alias
        kShieldDefShfflDair = 1,
        kShieldDefTilt = 1,   // legacy alias
        kShieldDefShfflBair = 2,
        kShieldDefSmash = 2,  // legacy alias
        kShieldDefDash = 3,
        kShieldDefGetup = 4,
        kShieldDefRandom = 5,
        kShieldDefCount = 6
    };

    enum ShieldDropAttack {
        kSdAtkFullHopUair = 0,
        kSdAtkShAerial = 0,   // legacy alias
        kSdAtkShfflAerial = 1,
        kSdAtkTilt = 1,       // legacy alias
        kSdAtkUpTilt = 2,
        kSdAtkUpSmash = 3,
        kSdAtkOnPlat = 4,
        kSdAtkRandom = 5,
        kSdAtkCustomMix = 6,
        kSdAtkOff = 7,
        kSdAtkCount = 8
    };

    enum ShieldDropResolvedAtk {
        kSdResBelowUair = 0,
        kSdResBelowShffl = 1,
        kSdResBelowUtilt = 2,
        kSdResBelowUsmash = 3,
        kSdResOnPlatDair = 4,
        kSdResOnPlatFtilt = 5,
        kSdResOff = 6,
        kSdResMoveCount = 6
    };

    enum ShieldDropMixBit {
        kSdMixBelowUair   = 1u << 0,
        kSdMixBelowShffl  = 1u << 1,
        kSdMixBelowUtilt  = 1u << 2,
        kSdMixBelowUsmash = 1u << 3,
        kSdMixOnPlatDair  = 1u << 4,
        kSdMixOnPlatFtilt = 1u << 5,
        kSdMixAllMask     = 0x3Fu
    };

    enum SlideOffPreset {
        kSlidePresetMarth = 0,
        kSlidePresetRoy = 1,
        kSlidePresetFox = 2,
        kSlidePresetCustom = 3,
        kSlidePresetCount = 4
    };

    enum SlideOffOutcome {
        kSlideOutNone = 0,
        kSlideOutPass = 1,
        kSlideOutTechRoll = 2,
        kSlideOutLaunched = 3,
        kSlideOutStuck = 4,
        kSlideOutPunished = 5
    };

    enum SlideCuePhase {
        kSlideCueHidden = 0,
        kSlideCueReady = 1,
        kSlideCueNow = 2
    };

    enum CcSituation {
        kCcSitStanding = 0,
        kCcSitRunUp = 1,
        kCcSitVsGrab = 2,
        kCcSitCutoffRead = 3,
        kCcSitCount = 4
    };

    // Legacy aliases preserved for internal callers & tests.
    enum CcPreset {
        kCcPresetFox = kCcSitStanding,
        kCcPresetMarth = kCcSitRunUp,
        kCcPresetSheik = kCcSitVsGrab,
        kCcPresetCustom = kCcSitCutoffRead,
        kCcPresetCount = kCcSitCount
    };

    enum CcMove {
        kCcAtkPokes = 0,
        kCcAtkDashAir = 1,
        kCcAtkFullMix = 2,
        kCcAtkJab = 3,
        kCcAtkDTilt = 4,
        kCcAtkFTilt = 5,
        kCcAtkDash = 6,
        kCcAtkShfflAir = 7,
        kCcAtkCount = 8,
        kCcMovePrimary = kCcAtkPokes,
        kCcMoveSecondary = kCcAtkDashAir,
        kCcMoveMix = kCcAtkFullMix,
        kCcMoveCount = kCcAtkCount
    };

    enum CcResolvedAtk {
        kCcResJab = 0,
        kCcResDTilt = 1,
        kCcResFTilt = 2,
        kCcResDash = 3,
        kCcResShfflNair = 4,
        kCcResShfflFair = 5,
        kCcResGrab = 6
    };

    enum CcMethod {
        kCcMethodNone = 0,
        kCcMethodTrueCc = 1,
        kCcMethodAsdiDown = 2,
        kCcMethodAsdiTech = 3
    };

    enum CcPercent {
        kCcPct0 = 0,
        kCcPct15 = 1,
        kCcPct30 = 2,
        kCcPct50 = 3,
        kCcPctCurrent = 4,
        kCcPctCount = 5
    };

    enum CcOutcome {
        kCcOutNone = 0,
        kCcOutCc = 1,
        kCcOutAsdiDown = 2,
        kCcOutAsdiTech = 3,
        kCcOutPunished = 4,
        kCcOutLate = 5,
        kCcOutNoDown = 6,
        kCcOutTooHigh = 7,
        kCcOutGrabbed = 8,
        kCcOutGoodRead = 9,
        kCcOutCcOnly = 10
    };

    enum SdExitKind {
        kSdExitNone = 0,
        kSdExitPass = 1,
        kSdExitSpotDodge = 2,
        kSdExitRoll = 3,
        kSdExitJump = 4,
        kSdExitGuardOff = 5,
        kSdExitGrab = 6,
        kSdExitSlidOff = 7,
        kSdExitLate = 8
    };

    enum SdMethodKind {
        kSdMethodBase = 0,
        kSdMethodAxe = 1,
        kSdMethodShai = 2
    };

    enum OosDefOutcome {
        kOosOutNone = 0,
        kOosOutBlocked = 1,
        kOosOutPunished = 2,
        kOosOutLate = 3,
        kOosOutHit = 4
    };

    enum ShieldOffOutcome {
        kSpOffOutNone = 0,
        kSpOffOutStuffed = 1,
        kSpOffOutShieldBreak = 2,
        kSpOffOutPunished = 3,
        kSpOffOutCrossUp = 4,
        kSpOffOutSafe = 5,
        kSpOffOutEscaped = 6,
        kSpOffOutDisengaged = 7
    };

    // Explicit finite state machine phase enums for every scenario preset.
    enum ShieldOffPhase {
        kSpOffReady = 0,
        kSpOffPressure = 1,
        kSpOffResolved = 2
    };

    enum ShieldDefPhase {
        kSpDefWaitShield = 0,
        kSpDefWindup = 1,
        kSpDefAttack = 2,
        kSpDefPunishWin = 3,
        kSpDefResolved = 4
    };

    enum CcPhase {
        kCcWaitHit = 0,
        kCcAbsorbedHit = 1,
        kCcPunished = 2,
        kCcLateFlashed = 3,
        kCcMissed = 4
    };

    enum SdPhase {
        kSdWaitShield = 0,
        kSdResolved = 1
    };

    enum SdCpuPunishPhase {
        kSdCpuIdle = 0,
        kSdCpuSwung = 1,
        kSdCpuWindow = 2,
        kSdCpuFlashed = 3,
        kSdCpuPunished = 4
    };

    enum SlidePhase {
        kSlideWaitHit = 0,
        kSlideHitstun = 1,
        kSlidePunishWin = 2,
        kSlideResolved = 3
    };

    enum GrabDefPhase {
        kGdWaitGrab = 0,
        kGdHeld = 1,
        kGdThrownEval = 2,
        kGdResolved = 3
    };

    enum LtPhase {
        kLtApproach = 0,
        kLtHitTaken = 1,
        kLtGradedPass = 2,
        kLtGradedFail = 3,
        kLtNoContest = 4
    };

    enum SdiPhase {
        kSdiWaitHit = 0,
        kSdiTracking = 1,
        kSdiGraded = 2,
        kSdiWhiffed = 3
    };

    enum TcPhase {
        kTcWaitDrop = 0,
        kTcAirborne = 1,
        kTcTechWindow = 2,
        kTcCovered = 3,
        kTcMissed = 4
    };

    enum GrabDiGoal {
        kGrabDiAuto = 0,
        kGrabDiSurvival = 1,
        kGrabDiAway = 2,
        kGrabDiIn = 3,
        kGrabDiGoalCount = 4
    };

    enum GrabMixupMode {
        kGrabMixInstant = 0,
        kGrabMixPummel = 1,
        kGrabMixHold = 2,
        kGrabMixRandom = 3,
        kGrabMixCount = 4
    };

    enum GrabDiGrade {
        kGrabDiNone = 0,
        kGrabDiGood = 1,
        kGrabDiWeak = 2,
        kGrabDiBad = 3
    };

    enum SlideOffAttack {
        kSlideAtkUnderUair = 0,
        kSlideAtkUnderFair = 1,
        kSlideAtkUnderNair = 2,
        kSlideAtkOnPlatFtilt = 3,
        kSlideAtkRandom = 4,
        kSlideAtkCount = 5
    };

    enum SlideOffStart {
        kSlideStartStanding = 0,
        kSlideStartKnockdown = 1,
        kSlideStartTumble = 2,
        kSlideStartCount = 3
    };

    enum {
        kTechPosMax = 4,
        kTechPosCustom = 5,
        kTechPosCount = 6,
        kTechBestSlot = 16 // unused slot in drills::Session::best[32]
    };

    struct TechCustomSpot {
        bool valid;
        u8 pad[3];
        float hmnX;
        float hmnY;
        float hmnLr;
        float cpuX;
        float cpuY;
    };

    enum LedgetechSpawn {
        kLtSpawnCloseLow = 0,
        kLtSpawnDeepLow = 1,
        kLtSpawnFarOut = 2,
        kLtSpawnHigh = 3,
        kLtSpawnRandom = 4,
        kLtSpawnCount = 5
    };

    enum LedgetechDj {
        kLtDjAvailable = 0,
        kLtDjSpent = 1,
        kLtDjCount = 2
    };

    enum LedgetechAttack {
        kLtAtkFsmash = 0,
        kLtAtkDsmash = 1,
        kLtAtkDtilt = 2,
        kLtAtkFtilt = 3,
        kLtAtkOffDair = 4,   // Offstage D-Air (hover in Always Active, run-off in Timed)
        kLtAtkDair = 4,      // alias
        kLtAtkLedgeBair = 5, // Ledge-Drop B-Air
        kLtAtkRandom = 6,
        kLtAtkCount = 7
    };

    enum ShieldDropPlat {
        kSdPlatLeft = 0,
        kSdPlatRight = 1,
        kSdPlatTop = 2,
        kSdPlatRandom = 3,
        kSdPlatCount = 4
    };

    enum ShieldDropSpacing {
        kSdSpaceClose = 0,
        kSdSpaceUnder = 1,
        kSdSpaceFar = 2,
        kSdSpaceRandom = 3,
        kSdSpaceCount = 4
    };

    enum ShieldDropFacing {
        kSdFaceToward = 0,
        kSdFaceAway = 1,
        kSdFaceRandom = 2,
        kSdFaceCount = 3
    };

    enum GrabAction {
        kGrabActHold = 0,
        kGrabActRandThrow = 1,
        kGrabActFThrow = 2,
        kGrabActBThrow = 3,
        kGrabActUThrow = 4,
        kGrabActDThrow = 5,
        kGrabActStand = 6,
        kGrabActCount = 7
    };

    enum GrabPctMode {
        kGrabPctRandom = 0,
        kGrabPctLow20 = 1,
        kGrabPctMid65 = 2,
        kGrabPctKill110 = 3,
        kGrabPctCount = 4
    };

    enum MultiHitMove {
        kMultiHitAuto = 0,
        kMultiHitNair = 1,
        kMultiHitFair = 2,
        kMultiHitUpAir = 3,
        kMultiHitDownAir = 4,
        kMultiHitRapidJab = 5,
        kMultiHitUpB = 6,
        kMultiHitSideB = 7,
        kMultiHitDownB = 8,
        kMultiHitMoveCount = 9
    };

    enum SdiRoutineId {
        kSdiRtAuto = 0,          // Unspecified (resolve from multiHitMove or live cpuFtKind)
        kSdiRtFoxUthrow = 1,     // Fox U-Throw -> U-Air
        kSdiRtFoxDrillShine = 2, // Fox SHFFL Drill -> Shine
        kSdiRtLucasUsmash = 3,   // Lucas Offense Up U-Smash
        kSdiRtLucasDairUsm = 4,  // Lucas D-Air -> Offense Up U-Smash
        kSdiRtSquirtleUsm = 5,   // Squirtle U-Smash
        kSdiRtSonicUsm = 6,      // Sonic U-Smash
        kSdiRtPeachDsmash = 7,   // Peach Multi-Hit D-Smash (AttackLw4 0x60)
        kSdiRtPikaFair = 8,      // Pikachu F-Air (AttackAirF, 5-hit)
        kSdiRtMkTornado = 9,     // Meta Knight Mach Tornado (SpecialNSpin 0x1D0)
        kSdiRtNessPkFire = 10,   // Ness PK Fire (SpecialS 0x1D6)
        kSdiRtNair = 11,         // Universal N-Air
        kSdiRtFair = 12,         // Universal F-Air
        kSdiRtUair = 13,         // Universal U-Air
        kSdiRtDair = 14,         // Universal D-Air
        kSdiRtRapidJab = 15,     // Universal Rapid Jab
        kSdiRtUpB = 16,          // Universal Up-B
        kSdiRtSideB = 17,        // Universal Side-B
        kSdiRtDownB = 18,        // Universal Down-B
        kSdiRtCount = 19
    };

    enum {
        kSdiMatchupPresetCount = 10,
        kSdiMaxFighterRoutines = 6
    };

    struct SdiMatchupPresetDesc {
        u8 gmKind;
        u8 ftKind;
        u8 routineSlot;
        u8 routineId;
        const char* label;
        const char* shortLabel;
    };

    enum SdiPreset {
        kSdiPresetFoxUthrow = 0,     // Fox U-Throw -> U-Air
        kSdiPresetLucasUsmash = 1,   // Lucas Offense Up U-Smash
        kSdiPresetSquirtleUsmash = 2,// Squirtle U-Smash
        kSdiPresetSonicUsmash = 3,   // Sonic U-Smash
        kSdiPresetFoxDrillShine = 4, // Fox SHFFL Drill -> Shine
        kSdiPresetCustom = 5,        // Custom (current CPU)
        kSdiPresetCount = 6
    };

    enum SdiLucasSetup {
        kSdiLucasDirect = 0,      // Direct / Techchase U-Smash
        kSdiLucasDairConfirm = 1, // D-Air -> U-Smash Confirm
        kSdiLucasSetupCount = 2
    };

    enum LedgetechMode {
        kLtModeBelowLedge = 0,    // Below-Ledge Edgeguard
        kLtModeOffstageSpike = 1, // Offstage Spike -> SDI-In Walltech
        kLtModeCount = 2
    };

    enum LedgetechBelowPreset {
        kLtBelowMarthFsmash = 0,
        kLtBelowMarthDtilt = 1,
        kLtBelowRoyFsmash = 2,
        kLtBelowFalcoDsmash = 3,
        kLtBelowCustom = 4,
        kLtBelowCount = 5
    };

    enum LedgetechSpikePreset {
        kLtSpikeFalcoDair = 0,
        kLtSpikeDkDair = 1,
        kLtSpikeGanonDair = 2,
        kLtSpikeCustom = 3,
        kLtSpikeCount = 4
    };

    enum LedgetechOutcome {
        kLtOutNone = 0,
        kLtOutWallTech = 1,
        kLtOutWallJumpTech = 2,
        kLtOutCeilTech = 3,
        kLtOutWallBounce = 4,
        kLtOutGroundTech = 5,
        kLtOutNoTech = 6
    };

    enum SdiOutcome {
        kSdiOutNone = 0,
        kSdiOutEscaped = 1,
        kSdiOutSurvived = 2,
        kSdiOutHit2 = 3,
        kSdiOutHitShine = 4,
        kSdiOutKo = 5,
        kSdiOutNoSdi = 6,
        kSdiOutWhiffed = 7,
        kSdiOutLowSdi = 8
    };

    enum ScenarioFailReason {
        kFailNone = 0,
        kFailSdiNoSdi = 1,
        kFailSdiWeak = 2,
        kFailSdiDir = 3,
        kFailLtLockout = 4,
        kFailLtEarly = 5,
        kFailLtLate = 6,
        kFailLtMissedWall = 7,
        kFailLtNoWall = 8,
        kFailLtNoPress = 9,
        kFailSlideTechRoll = 10,
        kFailSdSpotDodge = 11,
        kFailOosLate = 12,
        kFailGrabBadDi = 13
    };

    struct SdiHitRecord {
        u8 inputs;
        u8 possible;
    };

    // Counter action indices from src/main/cpu/actions.h.
    enum {
        kCounterGroundSpotdodge = cpu::kGroundSpotdodge,
        kCounterGroundShield = cpu::kGroundShield,
        kCounterGroundJab = cpu::kGroundJab,
        kCounterGroundShortHop = cpu::kGroundShortHop,
        kCounterGroundRollRandom = cpu::kGroundRollRandom,
        kCounterAirJumpNeutral = cpu::kAirJumpNeutral,
        kCounterShieldGrab = cpu::kShieldGrab,
        kCounterShieldSpotdodge = cpu::kShieldSpotdodge,
        kCounterShieldRollAway = cpu::kShieldRollAway,
        kCounterShieldUpB = cpu::kShieldUpB,
        kCounterShieldDownB = cpu::kShieldDownB,
        kCounterShieldUSmash = cpu::kShieldUSmash,
        kCounterShieldShNair = cpu::kShieldShNair,
        kCounterShieldShBair = cpu::kShieldShBair,
        kCounterShieldWavedashAway = cpu::kShieldWavedashAway,
        kCounterShieldRandom = cpu::kShieldRandom,
        kCounterShieldCustomPool = cpu::kShieldCustomPool
    };

    struct ScenarioConfig {
        u8 preset;            // ScenarioId
        u8 autoReset;         // 0/1
        u8 side;              // ScenarioSide
        u8 multiHitMove;      // MultiHitMove
        u8 oosAction;         // ScenarioOosAction
        u8 ledgetechSpawn;    // LedgetechSpawn
        u8 ledgetechDj;       // LedgetechDj
        u8 ledgetechAttack;   // LedgetechAttack
        u8 shieldDropPlat;    // ShieldDropPlat
        u8 shieldDropSpacing; // ShieldDropSpacing
        u8 shieldDropFacing;  // ShieldDropFacing
        u8 grabAction;        // GrabAction
        u8 grabPctMode;       // GrabPctMode
        u8 techSetup;         // TechchaseSetup
        u8 techPosition;      // 0 = Ground, 1..4 = Platform 1..4
        u8 techEscape;        // TechchaseEscape
        u8 techInvisMode;     // main::TechInvisibility
        u8 techInvisDelay;    // 0..15f
        u8 techSound;         // 0/1
        u8 techPreDrift;      // main::PreTechDrift
        u8 techTdi;           // TechchaseTdi
        u8 techShowReaction;  // 0/1
        u8 edgeguardSetup;    // EdgeguardSetup
        u8 edgeguardStrength; // EdgeguardStrength
        u8 edgeguardDist;     // EdgeguardDist
        u8 edgeguardDj;       // EdgeguardDj
        u8 edgeguardMixup;    // main::RecoveryMixup
        u8 ledgetechStart;    // LedgetechStart
        u8 ledgetechTiming;   // LedgetechTiming
        u8 shieldRole;        // ShieldRole
        u8 shieldDefAttack;   // ShieldDefAttack
        u8 shieldDropAttack;  // ShieldDropAttack
        u8 slideOffAttack;    // SlideOffAttack
        u8 slideOffStart;     // SlideOffStart
        u8 edgeguardReset;    // EdgeguardReset
        u8 variance;          // ScenarioVariance (Off / Low / Med / High)
        s8 spacingOffset;     // live D-Pad Left/Right spacing nudge (-8..+12)
        // Extended session-only Scenario options (mirrors ScenarioExtMenuState).
        u8 leniency;          // 0 = Forgiving, 1 = Normal, 2 = Strict
        u8 sdiPreset;         // SdiPreset
        u8 sdiLucasSetup;     // SdiLucasSetup
        u8 ledgetechMode;     // LedgetechMode
        u8 ledgetechPreset;   // LedgetechBelowPreset / LedgetechSpikePreset
        u8 slideOffPreset;    // 0 = Marth, 1 = Roy, 2 = Fox, 3 = Custom
        u8 ccPreset;             // CcSituation (Standing CC / Run-Up CC / CC vs Grab / Cutoff Read)
        u8 ccMove;               // CcMove (Pokes / Dash & Aerials / Full Mix / Jab..SHFFL Aerial)
        u8 ccPercent;            // CcPercent (0% / 15% / 30% / 50% / Current %)
        u8 grabDiGoal;           // 0 = Auto, 1 = Survival, 2 = Away, 3 = In
        u8 grabMixup;            // 0 = Instant, 1 = Pummel, 2 = Hold
        u8 randomPercent;        // ScenarioVariance (Off / +-6% / +-14% / +-25%)
        u8 shieldDefRandomDelay; // 0 = Off (fixed 10f), 1 = On (8..36f random)
        u8 edgeguardRole;        // EdgeguardRole (0 = Offense, 1 = Defense)
        u8 edgeguardCpuGuard;    // EdgeguardCpuGuard (0 = Mix, 1..4)
        u8 ccRandomDelay;        // 0 = Off (steady beat), 1 = Varied (10..38f random)
        u8 techchaseRole;        // TechchaseRole (0 = Offense, 1 = Defense)
        u8 tcdChaserStyle;       // TechchaseChaserStyle (0..3)
        u8 tcdReactionDelay;     // 14..22 frames (default 16)
        // Extended session-only Scenario options (mirrors ScenarioAuxMenuState).
        u8 shieldDropMixMask;    // 6-bit ShieldDropMixBit mask (default kSdMixAllMask)
        u8 sdiRoutine;           // dynamic index into current CPU's P+ 3.2.1b SDI routines
        u8 sdiMatchupPreset;     // curated SDI matchup preset (0..9, 0xFF = custom / current CPU)
        u8 slideTimingCue;       // 0 = Off, 1 = On (default 1)
    };

    struct ScenarioSpawns {
        float hmnX;
        float hmnY;
        float hmnLr;
        bool hmnFalling;
        bool hmnRevivalPlat;
        bool hmnDownWait;
        bool hmnTumbleDrop;
        bool hmnSlideLag;
        float cpuX;
        float cpuY;
        float cpuLr;
        bool cpuFalling;
        bool cpuTumbleDrop;
        bool cpuDownWait;
        bool cpuSlideRise;
        bool hasPlatform;
        u8 resolvedPlatformSlot;
        u8 resolvedTechPos;
        bool valid;
    };

    struct EdgeguardLaunchParams {
        float startX;
        float startY;
        float kbX;
        float kbY;
        float speed;
        float angleDeg;
        int hitstun;
        int hitlag;
    };

    // Ledge-relative custom HMN spot for Edgeguard Offense (D-Pad Right: Save Spot).
    // Stored relative to the active ledge so Left/Right/Random/Alternate sides mirror cleanly.
    struct EdgeguardCustomHmnSpot {
        bool valid;
        float relInward; // (ledge.x - hmnX) * outward (positive = inward from ledge)
        float relY;      // hmnY - ledge.y
        float relFacing; // +1.0f = facing outward toward offstage, -1.0f = facing inward
    };

    struct ScenarioStepInput {
        // Human fighter live state
        int hmnStatus;
        int hmnHitlag;
        int hmnHitstun;
        int hmnShieldStun;
        float hmnX;
        float hmnY;
        float hmnVx;
        float hmnVy;
        float hmnStickX;
        float hmnStickY;
        u32 hmnButtons;
        u32 hmnTriggerButtons;
        float sdiGroundDx;
        float sdiGroundDy;
        float sdiFloorDx;
        float sdiFloorDy;
        u8 sdiFlickX;
        u8 sdiFlickY;
        u8 sdiFlickNoResetX;
        u8 sdiFlickNoResetY;
        u8 sdiTouchDown;
        u8 sdiSampleValid;
        u8 sdiLiveSurvPct;   // live survival-border % solved for Lucas/Squirtle U-Smash
        u8 sdiLiveSurvValid; // 1 when sdiLiveSurvPct was solved for active matchup + blastzone
        int hmnFtKind;   // P+ ftKind for fighter-aware Ledgetech spawn clearance (-1 if unknown)
        u8 hmnTechPrev;  // soControllerImpl::m_triggerData[4] prev (+96); <40 = true engine lockout
        u8 hmnTechCount; // soControllerImpl::m_triggerData[4] count (+97); <20 = tech window open
        u8 hmnTechValid; // 1 when hmnTechPrev/hmnTechCount came from live soControllerImpl
        bool hmnAir;
        bool hmnTouchWall;
        bool hmnOutOfPlay;
        bool hmnActionable;
        bool hmnEnteredPass; // true if status == 0x72 (Pass) or tracker saw 0x72 intra-frame
        bool hmnDamageHitlag;
        bool hmnAttackActive; // true while human has an active attack hitbox (or catch frame)
        bool hmnHitThisFrame;
        bool hmnEnteredFall;
        bool hmnEnteredTechRoll;
        bool hmnEnteredMissFoot;
        bool sdDroppedNow;
        u8 sdMethod;
        float hmnClatter;
        float hmnClatterPerFrame;
        float hmnClatterPerMash;
        float hmnDamage;
        float hmnKbVx;
        float hmnKbVy;
        u32 ccDetHitCount;
        u8 ccDetLastOutcome;
        s16 ccDetLastSaved;
        u8 ccLiveCutoffPct;   // live kbSolveCutoffPercents CC tumble % (0..255)
        u8 ccLiveCutoffValid; // 1 when live cutoff solved for active matchup + move
        bool hmnShieldReceived;

        // CPU fighter live state
        int cpuStatus;
        int cpuHitlag;
        int cpuHitstun;
        int cpuShieldStun;
        int cpuFtKind;   // P+ ftKind for Multi-Hit SDI Auto resolution (-1 if unknown)
        int cpuTechDist; // fighter's P+ distinguishable tech frame (-1 if unknown)
        float cpuX;
        float cpuY;
        float cpuVy;
        float cpuLr;
        bool cpuAir;
        bool cpuOutOfPlay;
        bool cpuActionable;
        bool cpuIntangible;

        // Settled frame advantage feed for Shield Pressure Offense (advantage.cpp)
        s16 lastAdvValue;
        u8 lastAdvShield;
        s32 lastAdvFrame;
        // Live-calibrated Ledgetech inward offset from CPU's active attack capsules (>0 overrides initial guess).
        float ltCalibInset;

        // Stage geometry for current frame
        StageGeometry geom;
    };

    struct ScenarioStepAction {
        bool warpHmn;
        bool warpCpu;
        ScenarioSpawns spawns;
        bool resetComboTrainer;
        bool applyHmnPercent;
        bool applyCpuPercent;
        bool useExplicitHmnDmg;
        float hmnDmg;
        bool useExplicitCpuDmg;
        float cpuDmg;
        bool refreshHmnAir;
        bool hmnSpendDj;
        bool refreshCpuAir;
        bool techFlashCpu;       // trigger Intangible Flash cue on Techchase escape frame
        bool edgeguardLaunchCpu; // apply DamageFly Knockback Launch on Edgeguard Offense warp
        bool edgeguardLaunchHmn; // apply DamageFly Knockback Launch on Edgeguard Defense warp
        bool cpuDownWait;        // place CPU in DownWait for Getup Attack OoS Defense
    };

    struct ScenarioState {
        u8 activePreset;
        ScenarioConfig lastCfg;

        bool snapshotActive;
        cpu::CpuOptions snapshotCpu;
        main::ComboTrainerSettings snapshotCombo;
        u16 snapshotPlayerPercent;
        u8 snapshotLockPlayerPercent;
        u8 snapshotPlayerInfShields;
        u16 snapshotCpuPercent;
        u8 snapshotLockCpuPercent;
        u8 snapshotComboCounter;
        u8 snapshotMoveStaling;
        u8 snapshotDiDisplay;
        main::TechInvisSettings snapshotTechInvis;

        bool pendingReset;
        bool hasPlatform;
        u8 lastCorrectWritten[2];

        u32 rng;
        u8 resolvedSide;
        u8 altSideToggle;
        u8 resolvedMultiHit;
        u8 resolvedSdiRoutine; // SdiRoutineId (0..17) for active SDI rep
        u8 resolvedLedgetechAttack;
        u8 resolvedPlatformSlot;
        u8 resolvedTechPos;
        u8 resolvedShieldDefAtk;
        u8 resolvedShieldDropAtk;
        u8 resolvedSlideOffAtk;
        u8 resolvedCcAtk; // CcResolvedAtk (0..6) for active Crouch Cancel rep
        u8 ccCutoffPct;   // live CC cutoff % (0..255) for Cutoff Read
        u8 ccCutoffValid; // 1 if ccCutoffPct is live-solved
        u8 ccCutoffAbove; // 1 if current Cutoff Read rep rolled ABOVE cutoff %
        float slideTargetEdgeX;
        float slideTargetPlatY;
        float slideOutDir;
        float slideEdgeDist;
        float sdPlatY;
        bool sdOnPlat;

        float hmnSpawnX;
        float hmnSpawnY;
        float cpuSpawnX;
        float cpuSpawnY;

        u32 resetCount;
        u32 autoResetRepDone;
        u32 completionCount;
        u32 shieldHitCount;
        u32 oosPunishCount;
        u32 grabEscapeFrames;

        // Techchase timing, reaction, and streak telemetry.
        u8 techResult;          // TechchaseResult
        u8 techDeltaFrames;     // frames Early or Late
        s16 techReactionFrames; // frames past fighter's kDistinguishable (-1 if n/a)
        u16 techStreak;
        u16 techBest;

        // Pass/fail streak telemetry for Edgeguard and the 5 scored scenarios
        // (Shield Drop, Ledgetech, Slide-Off, Grab Defense, Multi-Hit SDI).
        u16 scenarioStreak;
        u16 scenarioBest;
        bool scenarioRepArmed;
        bool scenarioRepCleared;
        // Contextual repeat-mistake coaching tip tracker (persists across reps).
        u8 lastFailReason;
        u8 consecutiveSameFail;
        u8 activeTipReason;
        u16 tipTimer;
        // Session-only Techchase custom pin anchor (persists across reps; never saved to SD).
        TechCustomSpot techCustom;
        // Session-only Edgeguard Offense custom HMN spot (mirrored relative to active ledge).
        EdgeguardCustomHmnSpot egCustomHmn;

        // Previous-frame snapshots (preserved across cycle reset until havePrev is set).
        int prevHmnStatus;
        int prevHmnHitlag;
        bool prevHmnAir;
        float prevHmnX;
        float prevHmnY;
        int prevCpuStatus;
        s16 liveCpuFtKind; // live CPU ftKind (-1 if unknown), persists across rep warps
        bool sdiNoContest; // mirrored from repNoContest for streak preservation across warp
        u16 sdiLastAutoPct;     // last auto-applied P1 % (detects user P1 Damage override)
        bool sdiUserPctOverride; // true if user manually edited P1 Damage on Tab 0
        u8 sdiSurvPct;          // cached live survival-border %
        u8 sdiSurvValid;        // 1 when sdiSurvPct is valid

        // Contiguous event telemetry / frozen Panel B display block
        // (cleared together by clearEventTelemetry on preset/role switch; persists across rep warps).
        u32 sdiDispHitCount;
        u32 sdiDispHitlagFrames;
        float sdiDispX;
        float sdiDispY;
        SdiHitRecord sdiDispHits[4];
        u8 sdiDispHitRecCount;
        u16 sdiDispTotalInputs;
        u16 sdiDispTotalPossible;
        u8 sdiDispOutcome;
        u8 sdiDispMinInputs;
        bool sdiDispEscaped;
        bool sawShieldDrop;
        bool sawWallTech;
        u8 ltOutcome;
        u8 ltFrameInWin;
        u8 ltLockoutLeft;
        u8 ltDispSdiCount;
        s16 ltDeltaFrames;
        bool ltTouchedWall;
        bool sawSlideOff;
        u8 slideOutcome;
        u8 slideEvalOutcome; // 0=none, 1=f1 Perfect, 2=+Kf Late
        u8 slideEvalWasted;  // wasted frames (>0 when slideEvalOutcome == 2)
        u8 slideSavedLag;    // hitstun frames saved on platform slide-off
        u8 slidePunishElapsed; // frames from slide-off to hitting/grabbing CPU
        bool sawGrabEscape;
        u16 grabOptFrames;
        u8 grabSpeedPct;
        u8 grabDiGrade;
        u8 sdExitKind;
        u8 sdDropFrames;
        u8 sdMethod;
        u8 sdLateFrames;
        u8 oosLastResult;
        u8 oosLateFrames;
        u8 oosActFrame;      // human Act OoS frame (f1, f2...) on Defense Punished
        u8 spOffResult;      // ShieldOffOutcome frozen snapshot
        u8 spOffDispGap;     // frozen Gap (frames)
        bool spOffDispHasGap;
        s16 spOffDispAdv;    // frozen Hit-1 Adv (frames)
        bool spOffDispHasAdv;
        u16 spOffDispString; // frozen String count (never zeroed on fail)
        u16 spOffBestString; // best String count across reps in session
        s32 spOffSeenAdvFrame;
        u8 ccOutcome;
        u8 ccLateFrames;
        u8 ccMethod;       // CcMethod (True CC / ASDI-Down / ASDI Tech)
        u8 ccDetLastOutcome;
        s16 ccDetLastSaved;
        u8 egLastOutcome;      // EdgeguardOutcome frozen snapshot (Offense & Defense Panel B)
        u8 egLastCpuGuard;     // frozen EdgeguardCpuGuard (1..4) for Defense Panel B Row 1
        u8 egResolvedCpuGuard; // active rep EdgeguardCpuGuard (1..4)

        // Contiguous per-cycle tracker & explicit FSM state block
        // (cleared together by clearCycleTrackers on every warp).
        bool havePrev;
        bool idleGatePending;
        u8 idleGateFrames;
        bool prevCpuGuardDamage;
        bool repNoContest;
        float sdiPrevX;
        float sdiPrevY;
        bool prevInDamageHitlag;
        u8 sdiPhase;       // SdiPhase
        u8 sdiWhiffFrames;
        u32 sdiHitCount;
        u32 sdiHitlagFrames;
        float sdiLiveDispX;
        float sdiLiveDispY;
        SdiHitRecord sdiHits[4];
        u8 sdiHitRecCount;
        u8 sdiHitIdx;
        u16 sdiTotalInputs;
        u16 sdiTotalPossible;
        u8 sdiOutcome;
        u8 sdiUairHits;
        bool sdiHitByShine;
        bool sdiSawLaunchHit;
        u8 sdiLaunchFrames;
        bool sdiEscaped;
        float sdiPrevDamage;
        u8 sdiPrevFlickX;
        u8 sdiPrevFlickY;
        u8 sdiPrevSampleValid;
        bool sdiCpuSawAttack;
        bool sdiCpuAttackDone;
        u32 ltTick;
        u32 ltLastGuardTick;
        u32 ltPrevGuardTick;
        u32 ltHitStartTick;
        u32 ltWallContactTick;
        u32 ltLaunchTick;
        u8 ltPhase;        // LtPhase
        u8 ltJumpWatch;
        u8 ltRecoveryHold;
        u8 ltSdiCount;
        u8 ltPrevTechCount;
        bool ltPrevGuardHeld;
        u8 slidePhase;     // SlidePhase
        bool slideSawSlideState;
        u8 slideFailTimer;
        u8 slidePunishFrames;
        u8 slideCuePhase;  // SlideCuePhase (Hidden / Ready / NOW!)
        u8 slideCueTimer;  // elapsed in Ready, or countdown 18..0 in NOW!
        u8 slidePrevHitstun; // last non-zero hitstun observed prior to slide-off
        u8 slidePunishTick;  // frames elapsed during kSlidePunishWin
        u8 ccPhase;        // CcPhase
        u8 ccCpuActFrames;
        u8 ccSawCpuGrab;   // 1 if CPU entered Catch/CatchDash during current CC vs Grab rep
        u8 sdPhase;        // SdPhase
        u8 sdCpuPunishPhase; // SdCpuPunishPhase
        bool sdBlockedHit;
        u8 sdSinceStunFrames;
        u8 sdPunishFrames;
        u8 sdCpuActFrames;
        // Shield Pressure Offense & Defense explicit FSM cycle state
        u8 spOffPhase;        // ShieldOffPhase
        u8 spOffResolveTimer;
        u8 spOffCpuGapFrames;
        u8 spOffLastGap;
        bool spOffHasGap;
        s16 spOffLastAdv;
        bool spOffHasAdv;
        u16 spOffStringHits;
        bool spOffInStun;
        bool spOffCpuActedOos;
        bool spOffCpuDefOos;
        u8 spOffIdleFrames;
        u8 spDefPhase;        // ShieldDefPhase
        u8 spDefTimer;
        u8 spDefActOosFrames;
        u8 spDefActedFrame;
        bool spDefStunEnded;
        bool spDefFlashed;
        u8 spDefCpuActFrames;
        // Grab Defense explicit FSM cycle state
        u8 gdPhase;           // GrabDefPhase
        float grabStartClatter;
        float grabSavedStickX;
        float grabSavedStickY;
        u32 activeGrabFrames;
        // Floorhug sync
        u32 ccDetSeenHitCount;
        bool ccDetSyncReady;
        // Techchase explicit FSM cycle state
        u8 tcPhase;           // TcPhase
        u16 techFrames;
        u16 techActFrames;
        u8 techEarlyFrames;
        bool techEarlyCounting;
        bool techWasPassive;
        bool prevHmnAttackActive;
        u8 hmnGuardWindow;
        u8 sdResolveTimer;
        u8 spOffPressureTimer;
        u8 gdResolveTimer;
        u8 ccPhaseTimer;
        u8 slidePhaseTimer;
        u8 egDefPhase;      // EdgeguardDefPhase
        u8 egDefTimer;      // launch settle / resolved hold beat timer
        u8 egDefSafeFrames; // consecutive safe onstage or ledge frames
        u16 graceFrames;
        u16 sinceResetFrames;
    };

    // Pure-logic CPU pressure scripting for scenarios that need active attacks
    // (P+ Multi-Hit SDI, Ledgetech, Slide-Off, Shield Drop, Shield Pressure Defense, Grab).
    struct ScenarioCpuInput {
        u8 preset;
        u8 multiHitMove;     // MultiHitMove (Auto resolved via cpuFtKind)
        u8 ledgetechAttack;  // Resolved LedgetechAttack (0..6)
        u8 ledgetechTiming;  // LedgetechTiming (Hold Active / Timed Swing)
        u8 shieldRole;          // ShieldRole (Offense / Defense)
        u8 shieldDefAttack;     // Resolved ShieldDefAttack (0..4)
        bool shieldDefCpuCanAct; // true ONLY in Defense FSM kSpDefAttack phase
        u8 shieldDropAttack; // ShieldDropAttack (0..3)
        u8 slideOffAttack;   // SlideOffAttack (0..3)
        u8 grabAction;       // GrabAction
        s8 spacingOffset;    // Live D-Pad Left/Right spacing offset (-8..+12)
        u8 leniency;         // 0 = Forgiving, 1 = Normal, 2 = Strict
        u8 sdiPreset;        // SdiPreset
        u8 sdiLucasSetup;    // SdiLucasSetup
        u8 sdiRoutineId;     // SdiRoutineId (0..17) resolved for live CPU
        u8 ledgetechMode;    // LedgetechMode
        u8 ledgetechPreset;  // LedgetechBelowPreset / LedgetechSpikePreset
        u8 slideOffPreset;   // SlideOffPreset
        u8 ccPreset;         // CcSituation
        u8 ccMove;           // CcMove
        u8 ccResolvedAtk;    // CcResolvedAtk (0..6)
        u8 ccRandomDelay;    // 0 = Off, 1 = Varied
        float ccAttackReach;    // Live-measured attack reach (>0 overrides fallback)
        float ccAttackMinReach; // Live-measured dash min spacing (>0 overrides fallback)
        u8 grabMixup;        // GrabMixupMode
        u8 edgeguardRole;    // EdgeguardRole
        u8 edgeguardCpuGuard;// resolved EdgeguardCpuGuard (1..4)
        float targetPlatY;   // Shield Drop / Slide-Off target platform Y
        bool holdShieldWin;  // Slide-Off 45f / Shield Drop post-landing punish shield hold
        bool idleGateActive; // true while rep reset waits for P1 neutral input
        bool hasPlatform;    // true if active scenario spawned on a platform
        u32 rng;             // Per-frame stirred RNG for delays & random picks
        int cpuFtKind;
        int hmnFtKind;
        float ledgetechInset; // Live-calibrated Ledgetech custom inset (>0 overrides default)
        int cpuStatus;
        int hmnStatus;
        bool cpuAir;
        bool cpuCanAct;
        bool cpuTakeoffNext;
        float cpuX;
        float cpuY;
        float cpuVx;
        float cpuVy;
        float cpuLr;
        float hmnX;
        float hmnY;
        float hmnVx;
        float hmnVy;
        float hmnGrav;       // Live HMN gravity magnitude (>0; 0 falls back to 0.11f)
        float hmnMaxFall;    // Live HMN max fall speed magnitude (>0; 0 falls back to 2.0f)
        float floorLeftX;    // Live stage floor left X (when floorValid)
        float floorRightX;   // Live stage floor right X (when floorValid)
        float floorY;        // Live stage floor Y (when floorValid)
        float sdiFloorY;     // Highest platform/floor surface directly beneath P1
        bool floorValid;     // true when floorLeftX/floorRightX/floorY came from live geom
        bool sdiHoldIdle;    // true once SDI rep graded/whiffed or single-attack finished
        float ledgeX;
        float ledgeY;
        float outward;
        bool hmnAir;
        int hmnHitstun;
        bool hmnOutOfPlay;
        bool cpuOutOfPlay;
        u32 lastButtons;
    };

    struct ScenarioCpuState {
        u8 phase;
        u8 timer;
        u8 cooldown;
        u8 lastMove;
        u8 delay;
        u8 resolvedThrow;
        u8 flags; // bit 0: usedDj, bit 1: fastfell, bit 2: done
        u8 pummelLeft;
        u8 holdDelay;
    };

    struct ScenarioCpuOutput {
        bool active;
        u32 buttons;
        float stickX;
        float stickY;
    };

    void sanitizeScenarioConfigInto(const ScenarioConfig& raw, ScenarioConfig& out);
    inline ScenarioConfig sanitizeScenarioConfig(const ScenarioConfig& raw)
    {
        ScenarioConfig c;
        sanitizeScenarioConfigInto(raw, c);
        return c;
    }
    u8 resolveOosCounterShield(u8 oosAction);
    u8 resolveShieldDropRepAttack(u8 attackMode, u8 mixMask, u32& rng);
    inline bool shieldDropResolvedIsOnPlat(u8 resAtk)
    {
        return resAtk == kSdResOnPlatDair || resAtk == kSdResOnPlatFtilt;
    }
    u8 resolveTechEscapeCounter(u8 techEscape);
    u8 resolveTechTdi(u8 techTdi);
    inline bool ledgetechIsOffstageDair(u8 atk)
    {
        return atk == kLtAtkOffDair;
    }
    const char* scenarioShortFighterName(int ftKind);
    float ledgetechCpuInwardOffset(u8 atk);
    float ledgetechInitialInwardOffset(int cpuFtKind, u8 atk);
    float ledgetechEffectiveInwardOffset(u8 mode, u8 preset, u8 customAtk);
    float ledgetechEffectiveInwardOffset(const ScenarioConfig& cfg);
    bool ledgetechCapsuleOverlapsPocket(float xMin, float xMax, float yMin, float yMax, float ledgeX, float ledgeY,
                                        float outward);
    float ledgetechComputeCalibratedInset(float relXMin, float relXMax, float maxInset = 18.0f);
    u8 ledgetechPresetAttack(u8 mode, u8 preset, u8 customAtk);
    u8 ledgetechMoveStartup(u8 mode, u8 preset, u8 customAtk);
    u8 scenarioCanonicalCpuGmKind(const ScenarioConfig& cfg);
    const char* scenarioCanonicalCpuName(u8 gmKind);
    const char* scenarioRepeatTipText(u8 failReason);
    u8 gradeGrabThrowDi(float kbVx, float kbVy, float stickX, float stickY, float hmnX, float cpuX,
                        float stageCenterX, float hmnPct, u8 goal);
    u8 stepTechPosition(u8 currentPos, int platformCount, int delta);
    // Snaps a live (rawX, rawY) Techchase anchor onto the nearest supporting
    // ground or platform surface strictly inside stage bounds & blastzones.
    bool snapTechCustomAnchor(const StageGeometry& geom, float rawX, float rawY, float& outX, float& outY);
    bool captureEdgeguardCustomHmnSpot(const StageGeometry& geom, u8 resolvedSide, float rawX, float rawY, float rawLr,
                                       EdgeguardCustomHmnSpot& out);
    void clampEdgeguardHmnVarianceX(const StageGeometry& geom, float hx, float hy, float dxOn,
                                    float& outX, float& outY);
    void resolveEdgeguardHmnSpawn(const StageGeometry& geom, u8 resolvedSide, u8 variance,
                                  const EdgeguardCustomHmnSpot* custom, u32& rng, float& outX, float& outY,
                                  float& outLr);
    void computeEdgeguardLaunch(u8 strengthMode, const LedgeInfo& ledge, float outward, u32& rng,
                                EdgeguardLaunchParams& out);
    void applyEdgeguardLaunchVariance(u8 variance, float outward, u32& rng, EdgeguardLaunchParams& lp);
    void clampEdgeguardLaunchToBlast(const StageGeometry& geom, float outward, EdgeguardLaunchParams& lp);
    void clampEdgeguardLaunchToRecovery(int ftKind, const LedgeInfo& ledge, float outward, EdgeguardLaunchParams& lp);

    // True when Ledgetech Hold Active should freeze the CPU's attack animation
    // on its active hitbox frame (motionRate = 0).
    inline bool shouldHoldLedgetechActive(u8 timingMode, bool cpuHasActiveHitbox, bool hmnHitOrGrabbed,
                                          bool hmnOnLedge, bool hmnOutOfPlay)
    {
        return timingMode == kLtTimeHoldActive && cpuHasActiveHitbox && !hmnHitOrGrabbed && !hmnOnLedge
               && !hmnOutOfPlay;
    }

    // True when Mode 1 Offstage Spike Hold Active should suspend CPU gravity
    // while starting up or holding D-Air offstage (never when CPU itself is in hitstun/hitlag).
    inline bool shouldHoverLedgetechSpike(u8 mode, u8 timingMode, bool cpuAir, bool hmnHitOrGrabbed,
                                          bool hmnOnLedge, bool hmnOutOfPlay, bool cpuHitOrLag = false)
    {
        return mode == kLtModeOffstageSpike && timingMode == kLtTimeHoldActive && cpuAir && !hmnHitOrGrabbed
               && !hmnOnLedge && !hmnOutOfPlay && !cpuHitOrLag;
    }

    // P+ 3.2.1 verified 45-fighter table mapping ftKind -> best multihit move.
    u8 bestMultiHitMoveForFighter(int ftKind);
    u8 resolveMultiHitMove(u8 multiHitMove, int cpuFtKind);

    // Loaded-CPU filtered SDI routines (all 45 fighters) and curated Matchup Presets.
    int sdiRoutinesForFighter(int cpuFtKind, u8* outIds, int maxOut);
    u8 sdiResolveRoutine(int cpuFtKind, u8 routineSlot);
    const char* sdiRoutineLabel(u8 routineId);
    const SdiMatchupPresetDesc* sdiMatchupPresetAt(u8 idx);
    u8 sdiMatchupPresetForFighterRoutine(int cpuFtKind, u8 routineSlot);

    u8 resolveScenarioSide(u8 sideMode, u8& altToggle, u32& rng);
    float applyScenarioPercentVariance(u8 varianceMode, float basePct, u32& rng);
    bool scenarioVarianceTargetsCpu(u8 preset, u8 shieldRole, u8 grabAction, u8 edgeguardRole = 0u);

    void scenarioStateInit(ScenarioState& st);
    void scenarioTransientReset(ScenarioState& st);
    void scenarioCpuStateReset(ScenarioCpuState& st);

    // Transitions settings for `rawCfg` (snapshots on Off -> Preset, restores
    // from snapshot on Preset A -> Preset B or Preset -> Off).
    bool applyScenarioConfig(ScenarioState& st, const ScenarioConfig& rawCfg, main::Settings& s);

    // Re-applies active preset overrides cleanly (e.g. after returning from
    // Brawl Training pause) without losing the original pre-preset snapshot.
    void reapplyActiveScenarioOverrides(const ScenarioState& st, const ScenarioConfig& rawCfg, main::Settings& s);

    // Restores pre-preset snapshot on detach (no-op if snapshotActive is false).
    void restoreScenarioSnapshot(ScenarioState& st, main::Settings& s);

    // Clears snapshot and active preset after a full Lab "Reset Settings" so
    // the freshly defaulted settings are never overwritten with stale snapshots.
    void discardScenarioSnapshot(ScenarioState& st);

    // Projects the saved-settings view so temporary preset overrides never leak
    // to the SD card while a preset is active.
    void projectScenarioSavedView(const ScenarioState& st, main::Settings& s);

    // Requests an immediate manual reset on the next live frame (no-op if Off).
    void requestScenarioManualReset(ScenarioState& st);

    // Computes live stage-geometry spawns for any preset with full option support.
    void computeScenarioSpawnsEx(const ScenarioConfig& rawCfg, int cpuFtKind, u32& rng, const StageGeometry& geom,
                                 ScenarioSpawns& out, const TechCustomSpot* customSpot = NULL, int hmnFtKind = -1,
                                 const EdgeguardCustomHmnSpot* egCustom = NULL, float ltCalibInset = 0.0f);

    // Convenience overload preserving simple 5-arg call sites.
    inline void computeScenarioSpawns(u8 preset, u8 side, u8 multiHitMove, const StageGeometry& geom,
                                      ScenarioSpawns& out) {
        ScenarioConfig cfg;
        memset(&cfg, 0, sizeof(cfg));
        cfg.preset = preset;
        cfg.autoReset = 1;
        cfg.side = side;
        cfg.multiHitMove = multiHitMove;
        cfg.leniency = 1;
        if (preset == kScenarioMultiHitSdi)
        {
            cfg.sdiPreset = kSdiPresetCustom;
        }
        else if (preset == kScenarioLedgetech)
        {
            cfg.ledgetechMode = kLtModeBelowLedge;
            cfg.ledgetechPreset = kLtBelowCustom;
        }
        cfg.shieldDropPlat = side == kScenarioSideLeft ? kSdPlatLeft : kSdPlatRight;
        cfg.shieldDropSpacing = kSdSpaceClose;
        cfg.shieldDropFacing = kSdFaceToward;
        u32 rng = 0x51A7C0DEu;
        computeScenarioSpawnsEx(cfg, -1, rng, geom, out);
    }

    // Steps one live frame of the active scenario state machine.
    void stepScenario(ScenarioState& st, const ScenarioConfig& rawCfg, const ScenarioStepInput& in, main::Settings& s,
                      ScenarioStepAction& act);

    // Steps optional CPU pressure input scripting for active scenarios.
    void stepScenarioCpu(const ScenarioCpuInput& in, ScenarioCpuState& st, ScenarioCpuOutput& out);

    // True for Edgeguard and the 5 pass/fail scenarios that track scenarioStreak / scenarioBest.
    // (Techchase tracks techStreak / techBest in kBestSlotTechchase.)
    inline bool scenarioUsesPassFailStreak(u8 preset)
    {
        return (scenarioPresetFlags(preset) & kScenarioFlagPassFailStreak) != 0u;
    }

    // Resets live streaks and loads per-character PBs for Techchase and `preset`.
    inline void scenarioLoadPerCharBests(ScenarioState& st, u8 preset, const drills::Session* sess, int gmKind)
    {
        st.techStreak = 0;
        st.scenarioStreak = 0;
        st.scenarioRepArmed = false;
        st.scenarioRepCleared = false;
        st.techBest = drills::getPerCharBest(sess, drills::kBestSlotTechchase, gmKind);
        int slot = scenarioUsesPassFailStreak(preset)
                       ? drills::scenarioBestSlot(preset, st.lastCfg.edgeguardRole)
                       : -1;
        st.scenarioBest = slot >= 0 ? drills::getPerCharBest(sess, slot, gmKind) : 0u;
    }

    // Flushes Techchase and/or the active pass/fail scenario PB into Session + PerCharBests.
    inline void scenarioFlushPerCharBests(ScenarioState& st, u8 preset, drills::Session* sess, int gmKind)
    {
        if (sess == NULL)
        {
            return;
        }
        if (st.techBest > 0u)
        {
            st.techBest = drills::recordPerCharBest(sess, drills::kBestSlotTechchase, gmKind, st.techBest);
        }
        if (scenarioUsesPassFailStreak(preset) && st.scenarioBest > 0u)
        {
            int slot = drills::scenarioBestSlot(preset, st.lastCfg.edgeguardRole);
            if (slot >= 0)
            {
                st.scenarioBest = drills::recordPerCharBest(sess, slot, gmKind, st.scenarioBest);
            }
        }
    }

    // Records an Edgeguard KO clear (koClear == true) or safe landing / fail (koClear == false).
    // Returns true if scenarioBest improved.
    inline bool scenarioRecordEdgeguardResult(ScenarioState& st, bool koClear)
    {
        if (st.activePreset != kScenarioEdgeguard)
        {
            return false;
        }
        st.resetCount++;
        st.scenarioRepArmed = true;
        st.scenarioRepCleared = false;
        if (koClear)
        {
            st.completionCount++;
            if (st.scenarioStreak < 65535u)
            {
                st.scenarioStreak++;
            }
            if (st.scenarioStreak > st.scenarioBest)
            {
                st.scenarioBest = st.scenarioStreak;
                return true;
            }
            return false;
        }
        st.scenarioStreak = 0;
        return false;
    }

    // Updates scenarioStreak / scenarioBest after one stepScenario() call by observing
    // completionCount / resetCount deltas for Edgeguard and the 5 pass/fail scenarios.
    // Returns true if techBest or scenarioBest improved.
    inline bool scenarioSyncStreakAfterStep(ScenarioState& st, u8 prevPreset, u32 prevCompletions, u32 prevResets,
                                            u16 prevTechBest, u16 prevScenarioBest, u32 prevAutoDone = 0xFFFFFFFFu,
                                            bool wasManualReset = false)
    {
        if (st.activePreset != prevPreset)
        {
            st.scenarioStreak = 0;
            st.scenarioRepArmed = (st.resetCount > prevResets);
            st.scenarioRepCleared = false;
            return st.techBest > prevTechBest;
        }
        if (scenarioUsesPassFailStreak(st.activePreset))
        {
            if (st.completionCount > prevCompletions)
            {
                if (st.scenarioStreak < 65535u)
                {
                    st.scenarioStreak++;
                }
                if (st.scenarioStreak > st.scenarioBest)
                {
                    st.scenarioBest = st.scenarioStreak;
                }
                st.scenarioRepArmed = true;
                st.scenarioRepCleared = true;
            }
            bool repEnded = (st.resetCount > prevResets)
                            || (prevAutoDone != 0xFFFFFFFFu && st.autoResetRepDone > prevAutoDone);
            if (repEnded)
            {
                if (!wasManualReset && st.scenarioRepArmed && !st.scenarioRepCleared && !st.sdiNoContest)
                {
                    st.scenarioStreak = 0;
                }
                st.sdiNoContest = false;
                if (st.activePreset == kScenarioLedgetech)
                {
                    // Ledgetech gates completionCount on !sawWallTech; clear it on
                    // each new rep warp so consecutive wall techs build a streak.
                    st.sawWallTech = false;
                }
                st.scenarioRepArmed = true;
                st.scenarioRepCleared = false;
            }
        }
        return (st.techBest > prevTechBest) || (st.scenarioBest > prevScenarioBest);
    }

    // Pure host-testable Panel B right-margin stat plate formatter for the 7
    // non-Techchase active Lab Scenarios (Edgeguard through Multi-Hit SDI).
    enum {
        kScenarioPlateValBuf = 24
    };

    static const u32 kScenarioPlateWhite = 0xF4F8FCFFu;
    static const u32 kScenarioPlateMuted = 0xC6D4E0FFu;
    static const u32 kScenarioPlateGreen = 0x4CE688FFu;
    static const u32 kScenarioPlateAmber = 0xFFB848FFu;
    static const u32 kScenarioPlateRed = 0xFF6658FFu;
    static const u32 kScenarioPlateGold = 0xFFD300FFu;

    struct ScenarioHudRow {
        const char* label;
        char value[kScenarioPlateValBuf];
        u32 valueColor;
    };

    struct ScenarioHudPlate {
        ScenarioHudRow rows[3];
        int count;
    };

    inline bool scenarioHasTopBand(u8 preset)
    {
        return (scenarioPresetFlags(preset) & kScenarioFlagTopBand) != 0u;
    }

    inline bool scenarioHasStatPlate(u8 preset)
    {
        return (scenarioPresetFlags(preset) & kScenarioFlagStatPlate) != 0u;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    inline float scenarioSdiDist(float dx, float dy)
    {
        float res = game::vec2Len(dx, dy);
        return res > 0.01f ? res : 0.0f;
    }

    bool formatScenarioStatPlate(const ScenarioState& st, const ScenarioConfig& rawCfg, ScenarioHudPlate& out);
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
}
}
