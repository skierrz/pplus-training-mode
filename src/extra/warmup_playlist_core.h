#pragma once

#include <string.h>
#include <types.h>

#include "shared/drill_session.h"
#include "shared/math_util.h"
#include "shared/version.h"

// Pure host-testable Project+ 3.2.1b Warm-Up Playlists and Auto-Fade Aids
// Withdrawal backend core. Zero Brawl headers, zero GX rendering, zero UI
// layout/styling, zero heap allocation; compiles cleanly on MWCC 4.2 PowerPC
// C++03 and 32-bit PC host tests.
namespace tm {
namespace extra {
    // -------------------------------------------------------------------------
    // 1. Curated Warm-Up Playlists & Smooth Stage-Advance State Machine
    // -------------------------------------------------------------------------

    enum WarmupConst {
        kWarmupMaxStages = 4,
        kWarmupPresetCount = 4,
        kWarmupFps = 60,
        kWarmupTransitionFrames = 45
    };

    enum WarmupPresetId {
        kWarmupMovementLCancel = 0,
        kWarmupDefenseOos = 1,
        kWarmupRecoveryEdgeguard = 2,
        kWarmupCustom4Stage = 3
    };

    enum WarmupTargetKind {
        kWarmupModeSkillDrill = 0,
        kWarmupModeScenario = 1
    };

    // Scenario IDs mirrored from extra/scenario_presets_core.h so this core
    // stays decoupled from full Settings headers.
    enum WarmupScenarioRef {
        kWarmupScenTechchase = 2,
        kWarmupScenEdgeguard = 3,
        kWarmupScenShieldPressure = 4,
        kWarmupScenShieldDrop = 5,
        kWarmupScenLedgetech = 6,
        kWarmupScenCrouchCancel = 10
    };

    enum WarmupPhase {
        kWarmupIdle = 0,
        kWarmupRunning = 1,
        kWarmupAdvancing = 2,
        kWarmupComplete = 3
    };

    struct WarmupStageDef {
        const char* title;
        u8 modeKind; // WarmupTargetKind
        u8 modeId;   // drills::DrillId or WarmupScenarioRef
        u16 targetReps;
        u32 targetFrames;
    };

    struct WarmupPlaylistDef {
        const char* name;
        u8 stageCount;
        u8 pad[3];
        WarmupStageDef stages[kWarmupMaxStages];
    };

    struct WarmupStageSummary {
        u16 repsCompleted;
        u16 repsPassed;
        u32 elapsedFrames;
        u8 completed;
        u8 pad[3];
    };

    struct WarmupPlaylistState {
        u8 presetId;
        u8 phase; // WarmupPhase
        u8 stageIndex;
        u8 stageCount;
        u8 transitionTimer;
        u8 stageChangedThisFrame;
        u8 playlistFinishedThisFrame;
        u8 pad;
        u32 stageElapsedFrames;
        u32 totalElapsedFrames;
        u16 stageRepsDone;
        u16 stageRepsPassed;
        u16 totalRepsDone;
        u16 totalRepsPassed;
        WarmupStageDef stages[kWarmupMaxStages];
        WarmupStageSummary history[kWarmupMaxStages];
    };

    static inline const WarmupPlaylistDef& warmupPresetDef(u8 presetId)
    {
        static const WarmupPlaylistDef kPresets[kWarmupPresetCount] = {
            {
                "Movement & L-Cancel",
                4u,
                {0u, 0u, 0u},
                {
                    {"Wavedash Flow",       kWarmupModeSkillDrill, drills::kDrillWavedash, 20u, 90u * kWarmupFps},
                    {"L-Cancel Rhythm",     kWarmupModeSkillDrill, drills::kDrillLCancel,  25u, 90u * kWarmupFps},
                    {"Reverse Aerial Rush", kWarmupModeSkillDrill, drills::kDrillRar,      15u, 75u * kWarmupFps},
                    {"Ledgedash Invuln",    kWarmupModeSkillDrill, drills::kDrillLedgedash,15u, 90u * kWarmupFps}
                }
            },
            {
                "Defense & Out of Shield",
                4u,
                {0u, 0u, 0u},
                {
                    {"Powershield Timing",    kWarmupModeSkillDrill, drills::kDrillPowershield,  15u, 90u * kWarmupFps},
                    {"Shield Drop Punish",    kWarmupModeScenario,   kWarmupScenShieldDrop,      15u, 90u * kWarmupFps},
                    {"Out of Shield Counter", kWarmupModeScenario,   kWarmupScenShieldPressure,  15u, 90u * kWarmupFps},
                    {"Crouch Cancel Counter", kWarmupModeScenario,   kWarmupScenCrouchCancel,    15u, 90u * kWarmupFps}
                }
            },
            {
                "Recovery & Edgeguard",
                4u,
                {0u, 0u, 0u},
                {
                    {"Ledge Sweetspot",    kWarmupModeSkillDrill, drills::kDrillRecoverySweetspot, 15u, 90u * kWarmupFps},
                    {"Ledgetech Survival", kWarmupModeScenario,   kWarmupScenLedgetech,            12u, 90u * kWarmupFps},
                    {"Edgeguard Finish",   kWarmupModeScenario,   kWarmupScenEdgeguard,            12u, 90u * kWarmupFps},
                    {"Ledgedash Escape",   kWarmupModeSkillDrill, drills::kDrillLedgedash,         15u, 90u * kWarmupFps}
                }
            },
            {
                "Custom 4-Stage",
                4u,
                {0u, 0u, 0u},
                {
                    {"Wavedash Flow",      kWarmupModeSkillDrill, drills::kDrillWavedash,    15u, 60u * kWarmupFps},
                    {"L-Cancel Rhythm",    kWarmupModeSkillDrill, drills::kDrillLCancel,     20u, 60u * kWarmupFps},
                    {"Powershield Timing", kWarmupModeSkillDrill, drills::kDrillPowershield, 12u, 60u * kWarmupFps},
                    {"Ledgedash Invuln",   kWarmupModeSkillDrill, drills::kDrillLedgedash,   12u, 60u * kWarmupFps}
                }
            }
        };
        return presetId < kWarmupPresetCount ? kPresets[presetId] : kPresets[0];
    }

    static inline const char* warmupPresetName(u8 presetId)
    {
        return warmupPresetDef(presetId).name;
    }

    static inline void warmupReset(WarmupPlaylistState& st)
    {
        memset(&st, 0, sizeof(st));
        st.phase = kWarmupIdle;
    }

    static inline void warmupStartPreset(WarmupPlaylistState& st, u8 presetId)
    {
        u8 clamped = presetId < kWarmupPresetCount ? presetId : static_cast<u8>(kWarmupMovementLCancel);
        const WarmupPlaylistDef& def = warmupPresetDef(clamped);
        memset(&st, 0, sizeof(st));
        st.presetId = clamped;
        st.stageCount = def.stageCount > kWarmupMaxStages ? static_cast<u8>(kWarmupMaxStages) : def.stageCount;
        if (st.stageCount == 0u)
        {
            st.stageCount = 1u;
        }
        for (u8 i = 0u; i < st.stageCount; i++)
        {
            st.stages[i] = def.stages[i];
        }
        st.phase = kWarmupRunning;
        st.stageIndex = 0u;
    }

    static inline void warmupStartCustom(WarmupPlaylistState& st, const WarmupStageDef* stages, u8 count)
    {
        if (stages == NULL || count == 0u)
        {
            warmupStartPreset(st, kWarmupCustom4Stage);
            return;
        }
        memset(&st, 0, sizeof(st));
        st.presetId = kWarmupCustom4Stage;
        st.stageCount = count > kWarmupMaxStages ? static_cast<u8>(kWarmupMaxStages) : count;
        for (u8 i = 0u; i < st.stageCount; i++)
        {
            st.stages[i] = stages[i];
            if (st.stages[i].title == NULL)
            {
                st.stages[i].title = "Custom Stage";
            }
            if (st.stages[i].targetReps == 0u && st.stages[i].targetFrames == 0u)
            {
                st.stages[i].targetReps = 10u;
            }
        }
        st.phase = kWarmupRunning;
        st.stageIndex = 0u;
    }

    static inline const WarmupStageDef* warmupCurrentStage(const WarmupPlaylistState& st)
    {
        if (st.stageCount == 0u || st.stageIndex >= st.stageCount || st.stageIndex >= kWarmupMaxStages)
        {
            return NULL;
        }
        return &st.stages[st.stageIndex];
    }

    static inline void warmupFinishCurrentStage(WarmupPlaylistState& st)
    {
        if (st.stageIndex < kWarmupMaxStages)
        {
            WarmupStageSummary& h = st.history[st.stageIndex];
            h.repsCompleted = st.stageRepsDone;
            h.repsPassed = st.stageRepsPassed;
            h.elapsedFrames = st.stageElapsedFrames;
            h.completed = 1u;
        }

        if (static_cast<u8>(st.stageIndex + 1u) < st.stageCount)
        {
            st.phase = kWarmupAdvancing;
            st.transitionTimer = kWarmupTransitionFrames;
        }
        else
        {
            st.phase = kWarmupComplete;
            st.playlistFinishedThisFrame = 1u;
        }
    }

    static inline void warmupCheckStageTarget(WarmupPlaylistState& st)
    {
        if (st.phase != kWarmupRunning)
        {
            return;
        }
        const WarmupStageDef* cur = warmupCurrentStage(st);
        if (cur == NULL)
        {
            st.phase = kWarmupComplete;
            st.playlistFinishedThisFrame = 1u;
            return;
        }
        bool hitReps = (cur->targetReps > 0u) && (st.stageRepsDone >= cur->targetReps);
        bool hitTime = (cur->targetFrames > 0u) && (st.stageElapsedFrames >= cur->targetFrames);
        if (hitReps || hitTime)
        {
            warmupFinishCurrentStage(st);
        }
    }

    static inline void warmupEnterNextStage(WarmupPlaylistState& st)
    {
        if (static_cast<u8>(st.stageIndex + 1u) < st.stageCount)
        {
            st.stageIndex++;
            st.stageElapsedFrames = 0u;
            st.stageRepsDone = 0u;
            st.stageRepsPassed = 0u;
            st.transitionTimer = 0u;
            st.phase = kWarmupRunning;
            st.stageChangedThisFrame = 1u;
        }
        else
        {
            st.phase = kWarmupComplete;
            st.playlistFinishedThisFrame = 1u;
        }
    }

    // Advances the playlist state machine by one live frame (zero nag popups).
    static inline void warmupStepFrame(WarmupPlaylistState& st, bool liveGameplayFrame = true)
    {
        st.stageChangedThisFrame = 0u;
        st.playlistFinishedThisFrame = 0u;

        if (st.phase == kWarmupRunning)
        {
            if (liveGameplayFrame)
            {
                st.stageElapsedFrames++;
                st.totalElapsedFrames++;
                warmupCheckStageTarget(st);
            }
        }
        else if (st.phase == kWarmupAdvancing)
        {
            if (st.transitionTimer > 0u)
            {
                st.transitionTimer--;
            }
            if (st.transitionTimer == 0u)
            {
                warmupEnterNextStage(st);
            }
        }
    }

    static inline void warmupRecordRep(WarmupPlaylistState& st, bool passed)
    {
        st.stageChangedThisFrame = 0u;
        st.playlistFinishedThisFrame = 0u;
        if (st.phase != kWarmupRunning)
        {
            return;
        }
        if (st.stageRepsDone < 65535u)
        {
            st.stageRepsDone++;
        }
        if (st.totalRepsDone < 65535u)
        {
            st.totalRepsDone++;
        }
        if (passed)
        {
            if (st.stageRepsPassed < 65535u)
            {
                st.stageRepsPassed++;
            }
            if (st.totalRepsPassed < 65535u)
            {
                st.totalRepsPassed++;
            }
        }
        warmupCheckStageTarget(st);
    }

    static inline void warmupSkipStage(WarmupPlaylistState& st)
    {
        st.stageChangedThisFrame = 0u;
        st.playlistFinishedThisFrame = 0u;
        if (st.phase == kWarmupRunning)
        {
            if (st.stageIndex < kWarmupMaxStages)
            {
                WarmupStageSummary& h = st.history[st.stageIndex];
                h.repsCompleted = st.stageRepsDone;
                h.repsPassed = st.stageRepsPassed;
                h.elapsedFrames = st.stageElapsedFrames;
                h.completed = 0u;
            }
            warmupEnterNextStage(st);
        }
        else if (st.phase == kWarmupAdvancing)
        {
            warmupEnterNextStage(st);
        }
    }

    static inline u8 warmupStagePassRatePct(const WarmupPlaylistState& st)
    {
        if (st.stageRepsDone == 0u)
        {
            return 0u;
        }
        return static_cast<u8>((static_cast<u32>(st.stageRepsPassed) * 100u) / static_cast<u32>(st.stageRepsDone));
    }

    static inline u8 warmupTotalPassRatePct(const WarmupPlaylistState& st)
    {
        if (st.totalRepsDone == 0u)
        {
            return 0u;
        }
        return static_cast<u8>((static_cast<u32>(st.totalRepsPassed) * 100u) / static_cast<u32>(st.totalRepsDone));
    }

    // -------------------------------------------------------------------------
    // 2. Auto-Fade Aids Controller
    //    3 tiers: Full Aids -> Reduced Aids -> Blind Flow
    //    Auto step-down at >= 85% over last 10 reps; gentle restore at < 55%
    //    with deadband + per-tier dwell + directional gating to prevent jitter.
    // -------------------------------------------------------------------------

    enum AutoFadeTier {
        kAutoFadeFullAids = 0,
        kAutoFadeReducedAids = 1,
        kAutoFadeBlindFlow = 2,
        kAutoFadeTierCount = 3
    };

    enum AutoFadeTransition {
        kAutoFadeTransNone = 0,
        kAutoFadeTransSteppedDown = 1,
        kAutoFadeTransRestored = 2
    };

    enum AutoFadeConst {
        kAutoFadeWindowSize = 10,
        kAutoFadeDefaultStepDownPct = 85,
        kAutoFadeDefaultRestorePct = 55,
        kAutoFadeDefaultHoldReps = 5,
        kAutoFadeMinDeadbandPct = 10
    };

    struct AutoFadeConfig {
        u8 enabled;        // 0 = always Full Aids, 1 = automatic withdrawal
        u8 stepDownPct;    // default 85 (clamped 60..100)
        u8 restorePct;     // default 55 (clamped 0..stepDownPct - 10)
        u8 minRepsPerTier; // default 5 (clamped 1..10)
    };

    struct AutoFadeFlags {
        bool showOverlay;
        bool showTimingBar;
        bool showOsd;
        bool playCue;
    };

    struct AutoFadeState {
        u8 tier; // AutoFadeTier
        u8 ring[kAutoFadeWindowSize];
        u8 ringHead;
        u8 ringCount;
        u8 repsInTier;
        u8 lastTransition; // AutoFadeTransition
        u8 pad[2];
        u32 totalReps;
        u32 tierChanges;
    };

    static inline const char* autoFadeTierName(u8 tier)
    {
        static const char* const kNames[kAutoFadeTierCount] = {
            "Full Aids",
            "Reduced Aids",
            "Blind Flow"
        };
        return tier < kAutoFadeTierCount ? kNames[tier] : kNames[0];
    }

    static inline void autoFadeDefaultConfig(AutoFadeConfig& cfg)
    {
        cfg.enabled = 1u;
        cfg.stepDownPct = kAutoFadeDefaultStepDownPct;
        cfg.restorePct = kAutoFadeDefaultRestorePct;
        cfg.minRepsPerTier = kAutoFadeDefaultHoldReps;
    }

    static inline void autoFadeSanitizeConfig(AutoFadeConfig& cfg)
    {
        cfg.enabled = cfg.enabled != 0u ? 1u : 0u;
        if (cfg.stepDownPct < 60u)
        {
            cfg.stepDownPct = 60u;
        }
        else if (cfg.stepDownPct > 100u)
        {
            cfg.stepDownPct = 100u;
        }
        u8 maxRestore = static_cast<u8>(cfg.stepDownPct - kAutoFadeMinDeadbandPct);
        if (cfg.restorePct > maxRestore)
        {
            cfg.restorePct = maxRestore;
        }
        if (cfg.minRepsPerTier < 1u)
        {
            cfg.minRepsPerTier = 1u;
        }
        else if (cfg.minRepsPerTier > kAutoFadeWindowSize)
        {
            cfg.minRepsPerTier = kAutoFadeWindowSize;
        }
    }

    static inline void autoFadeReset(AutoFadeState& st)
    {
        memset(&st, 0, sizeof(st));
        st.tier = kAutoFadeFullAids;
    }

    static inline u8 autoFadeRollingPct(const AutoFadeState& st)
    {
        if (st.ringCount == 0u)
        {
            return 0u;
        }
        u8 n = st.ringCount > kAutoFadeWindowSize ? static_cast<u8>(kAutoFadeWindowSize) : st.ringCount;
        u32 sum = 0u;
        for (u8 i = 0u; i < n; i++)
        {
            sum += st.ring[i] != 0u ? 1u : 0u;
        }
        return static_cast<u8>((sum * 100u) / static_cast<u32>(n));
    }

    static inline AutoFadeFlags autoFadeFlagsForTier(u8 tier)
    {
        AutoFadeFlags f;
        if (tier == kAutoFadeReducedAids)
        {
            f.showOverlay = false;
            f.showTimingBar = false;
            f.showOsd = true;
            f.playCue = true;
        }
        else if (tier == kAutoFadeBlindFlow)
        {
            f.showOverlay = false;
            f.showTimingBar = false;
            f.showOsd = false;
            f.playCue = false;
        }
        else
        {
            f.showOverlay = true;
            f.showTimingBar = true;
            f.showOsd = true;
            f.playCue = true;
        }
        return f;
    }

    static inline AutoFadeFlags autoFadeFlags(const AutoFadeState& st, const AutoFadeConfig& rawCfg)
    {
        if (rawCfg.enabled == 0u)
        {
            return autoFadeFlagsForTier(kAutoFadeFullAids);
        }
        return autoFadeFlagsForTier(st.tier);
    }

    // Records one rep outcome and updates the Auto-Fade Aids tier.
    // Returns true if the tier changed on this rep.
    static inline bool autoFadeRecordRep(AutoFadeState& st, const AutoFadeConfig& rawCfg, bool passed)
    {
        AutoFadeConfig cfg = rawCfg;
        autoFadeSanitizeConfig(cfg);

        st.lastTransition = kAutoFadeTransNone;
        if (st.ringHead >= kAutoFadeWindowSize)
        {
            st.ringHead = 0u;
        }
        st.ring[st.ringHead] = passed ? 1u : 0u;
        st.ringHead = static_cast<u8>((st.ringHead + 1u) % kAutoFadeWindowSize);
        if (st.ringCount < kAutoFadeWindowSize)
        {
            st.ringCount++;
        }
        st.totalReps++;
        if (st.repsInTier < 255u)
        {
            st.repsInTier++;
        }

        if (cfg.enabled == 0u)
        {
            st.tier = kAutoFadeFullAids;
            return false;
        }

        if (st.ringCount < kAutoFadeWindowSize || st.repsInTier < cfg.minRepsPerTier)
        {
            return false;
        }

        const u8 ratePct = autoFadeRollingPct(st);

        // Step down one tier only on a passing rep when rate >= stepDownPct.
        if (passed && ratePct >= cfg.stepDownPct && st.tier < kAutoFadeBlindFlow)
        {
            st.tier++;
            st.repsInTier = 0u;
            st.lastTransition = kAutoFadeTransSteppedDown;
            st.tierChanges++;
            return true;
        }

        // Gently restore one tier only on a missed rep when rate < restorePct.
        if (!passed && ratePct < cfg.restorePct && st.tier > kAutoFadeFullAids)
        {
            st.tier--;
            st.repsInTier = 0u;
            st.lastTransition = kAutoFadeTransRestored;
            st.tierChanges++;
            return true;
        }

        return false;
    }
}
}
