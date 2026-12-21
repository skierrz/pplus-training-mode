#pragma once

#include <types.h>

#include "shared/version.h"

// Single source of truth for every byte offset inside ui::menuScratch().
// All regions are strictly ordered and pairwise disjoint; each page header
// validates its own struct size against the next offset via TM_STATIC_ASSERT.
namespace tm {
namespace ui {
    enum {
        kFrameEditCopyScratchOffset = 0,          // [0..23]   FrameEditCopy (24 B)
        kFighterSwapScratchOffsetBase = 24,   // [24..31]  FighterSwapMenuState (8 B)
        kShieldSizeScratchOffset = 32,        // [32]      CPU Shield Size (Full / 75% / 50% / 25%)
        kCtrlByScratchOffset = 33,            // [33]      CPU Human Controls CPU (Port 2 first)
        kPoolCatScratchOffset = 34,           // [34]      CPU Random Pool Category
        kDiDisplayScratchOffset = 35,         // [35]      Display unified DI Display selector
        kScenarioScratchOffsetBase = 36,      // [36..71]  ScenarioMenuState (36 B)
        kPracticeScratchOffsetBase = 72,      // [72..82]  PracticeMenuState (11 B)
        kRecAfterPlayScratchOffset = 83,      // [83]      Recording unified After Playback mode
        kLedgeDismissScratchOffset = 84,      // [84]      Ledge/Practice prompt dismiss gen
        kDiPickActiveScratchOffset = 85,      // [85]      DI Vector Picker active flag
        kCounterModeScratchOffset = 86,       // [86]      CPU Counter Mode selector
        kComboResetScratchOffset = 87,        // [87]      Combo Trainer reset gen
        kBttModeScratchOffset = 88,           // [88]      BTT Mode (Timed 30s / 60s / Infinite)
        kBttCameraScratchOffset = 89,         // [89]      BTT Camera Mode
        kItemFuseScratchOffset = 90,          // [90]      Item Training Item Fuse (0=Normal, 1=Infinite)
        kPsMoveScratchOffset = 91,            // [91]      Powershield CPU Movement
        kScenarioExtScratchOffsetBase = 92,   // [92..107] ScenarioExtMenuState (16 B)
        kOlimarScratchOffset = 108,           // [108..123] OlimarMenuState (16 B)
        kItemScratchOffset = 124,             // [124..127] ItemMenuState (4 B)
        kRecHmnSlotScratchOffset = 128,       // [128]     Recording P1 Slot UI index (0..11=Slot 1..12, 12=Random Mix)
        kRecCpuSlotScratchOffset = 129,       // [129]     Recording CPU Slot UI index (0..11=Slot 1..12, 12=Random Mix)
        kReplayTargetScratchOffset = 130,     // [130]     Replay Pause Menu: selected occupied port index (0..3)
        kReplayOppScratchOffset = 131,        // [131]     Replay Pause Menu: Opponent (0=Orig, 1=Train CPU, 2=Match AI, 3=Stand)
        kReplayLeadInScratchOffset = 132,     // [132]     Replay Pause Menu: Lead-In (0=Off, 1=15f, 2=30f, 3=60f)
        kReplayAutoRetryScratchOffset = 133,  // [133]     Replay Pause Menu: Auto-Retry (0=Manual, 1=Combo Ends, 2=10s, 3=20s)
        kReplaySpeedScratchOffset = 134,      // [134]     Replay Pause Menu: Playback Speed (0=1x, 1=2x, 2=4x, 3=8x)
        kReplayToggleScratchOffset = 135,     // [135]     Replay Pause Menu: Replay Takeover (0=Off, 1=On)
        kCtrlAdvScratchOffset = 136,          // [136]     Controls: Frame Advance Button UI order (L/R/Z/X/Y)
        kCtrlRewindScratchOffset = 137,          // [137]     Controls: Frame Rewind Button UI order (Off/L/R/Z/X/Y)
        kRecTakeoverScratchOffset = 138,      // [138]     Recording: Cancel on Input UI order (Off/Player/CPU)
        kCharTrainScratchOffset = 139,        // [139..146] Character Training active drill knobs (8 B)
        kLedgeStartScratchOffset = 147,       // [147]     Ledgedash Start (0=Drop to Ledge, 1=On Ledge)
        kTechchaseDefScratchOffset = 148,     // [148..151] Techchase Defense Role / Chaser knobs (4 B)
        kOsdPosScratchOffset = 152,           // [152]     OSDs: OSD Position UI order (Sides/HUD/Top Left/Top Right)
        kCpuRecoveryScratchOffset = 153,      // [153]     CPU: Recovery UI order (P+ AI/Game AI/Off)
        kCpuControlScratchOffset = 154,       // [154]     CPU: CPU AI UI order (Lab/Vanilla)
        kCpuShieldTimingScratchOffset = 155,  // [155]     CPU Counters: OoS Counter Timing UI order (Full Move/First Gap)
        kScenarioAuxScratchOffset = 156,      // [156..163] Scenario mix/routine/cue session knobs (8 B)
        kReplayControlsScratchOffset = 164,   // [164]     Takeover Controls Brawl tag ordinal (0=From Replay, 1..N=Tag)
        kReplayMateScratchOffset = 165,       // [165]     Replay Pause Menu: 2v2 Teammate role / Co-Op port
        kScratchBytes = 166
    };

    TM_STATIC_ASSERT(kFighterSwapScratchOffsetBase >= kFrameEditCopyScratchOffset + 24,
                     tm_scratch_swap_after_frame_edit);
    TM_STATIC_ASSERT(kShieldSizeScratchOffset >= kFighterSwapScratchOffsetBase + 8,
                     tm_scratch_shield_after_swap);
    TM_STATIC_ASSERT(kScenarioScratchOffsetBase > kPoolCatScratchOffset,
                     tm_scratch_scenario_after_pool);
    TM_STATIC_ASSERT(kPracticeScratchOffsetBase >= kScenarioScratchOffsetBase + 36,
                     tm_scratch_practice_after_scenario);
    TM_STATIC_ASSERT(kRecAfterPlayScratchOffset >= kPracticeScratchOffsetBase + 11,
                     tm_scratch_rec_after_practice);
    TM_STATIC_ASSERT(kScenarioExtScratchOffsetBase > kPsMoveScratchOffset,
                     tm_scratch_scen_ext_after_ps_move);
    TM_STATIC_ASSERT(kOlimarScratchOffset >= kScenarioExtScratchOffsetBase + 16,
                     tm_scratch_olimar_after_scen_ext);
    TM_STATIC_ASSERT(kOlimarScratchOffset + 16 <= kItemScratchOffset,
                     tm_scratch_item_after_olimar);
    TM_STATIC_ASSERT(kItemScratchOffset + 4 <= kScratchBytes,
                     tm_scratch_item_fits);
    TM_STATIC_ASSERT(kRecCpuSlotScratchOffset + 1 <= kScratchBytes,
                     tm_scratch_rec_slots_fit);
    TM_STATIC_ASSERT(kRecTakeoverScratchOffset + 1 <= kScratchBytes,
                     tm_scratch_replay_slots_fit);
    TM_STATIC_ASSERT(kCharTrainScratchOffset + 8 <= kScratchBytes,
                     tm_scratch_char_train_slots_fit);
    TM_STATIC_ASSERT(kLedgeStartScratchOffset >= kCharTrainScratchOffset + 8,
                     tm_scratch_ledge_start_after_char_train);
    TM_STATIC_ASSERT(kTechchaseDefScratchOffset >= kLedgeStartScratchOffset + 1,
                     tm_scratch_tcd_after_ledge_start);
    TM_STATIC_ASSERT(kTechchaseDefScratchOffset + 4 <= kScratchBytes,
                     tm_scratch_tcd_slots_fit);
    TM_STATIC_ASSERT(kOsdPosScratchOffset >= kTechchaseDefScratchOffset + 4,
                     tm_scratch_osd_pos_after_tcd);
    TM_STATIC_ASSERT(kCpuShieldTimingScratchOffset + 1 <= kScratchBytes,
                     tm_scratch_leftmost_slots_fit);
    TM_STATIC_ASSERT(kScenarioAuxScratchOffset >= kCpuShieldTimingScratchOffset + 1,
                     tm_scratch_scen_aux_after_leftmost);
    TM_STATIC_ASSERT(kScenarioAuxScratchOffset + 8 <= kScratchBytes,
                     tm_scratch_scen_aux_slots_fit);
    TM_STATIC_ASSERT(kReplayControlsScratchOffset >= kScenarioAuxScratchOffset + 8
                         && kReplayMateScratchOffset == kReplayControlsScratchOffset + 1
                         && kReplayMateScratchOffset + 1 <= kScratchBytes,
                     tm_scratch_replay_controls_fits);
}
}
