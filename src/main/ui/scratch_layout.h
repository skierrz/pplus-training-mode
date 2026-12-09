#pragma once

#include <types.h>

#include "shared/version.h"

// Single source of truth for every byte offset inside ui::menuScratch().
// All regions are strictly ordered and pairwise disjoint; each page header
// validates its own struct size against the next offset via TM_STATIC_ASSERT.
namespace tm {
namespace ui {
    enum {
        kAlterCopyScratchOffset = 0,          // [0..23]   AlterCopy (24 B)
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
        kSlotChanceScratchOffset = 90,        // [90]      Unified Random Slot Odds scratch base (unused; direct mirror)
        kPsMoveScratchOffset = 91,            // [91]      Powershield CPU Movement
        kScenarioExtScratchOffsetBase = 92,   // [92..107] ScenarioExtMenuState (15 B, 1 B spare)
        kSlotChancesScratchBase = 107,        // [107]     Reserved
        kOlimarScratchOffset = 108,           // [108..123] OlimarMenuState (16 B)
        kItemScratchOffset = 124,             // [124..127] ItemMenuState (4 B)
        kRecHmnSlotScratchOffset = 128,       // [128]     Recording P1 Slot UI index (0..11=Slot 1..12, 12=Random Mix)
        kRecCpuSlotScratchOffset = 129,       // [129]     Recording CPU Slot UI index (0..11=Slot 1..12, 12=Random Mix)
        kScratchBytes = 144
    };

    TM_STATIC_ASSERT(kFighterSwapScratchOffsetBase >= kAlterCopyScratchOffset + 24,
                     tm_scratch_swap_after_alter);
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
    TM_STATIC_ASSERT(kOlimarScratchOffset >= kScenarioExtScratchOffsetBase + 15,
                     tm_scratch_olimar_after_scen_ext);
    TM_STATIC_ASSERT(kOlimarScratchOffset + 16 <= kItemScratchOffset,
                     tm_scratch_item_after_olimar);
    TM_STATIC_ASSERT(kItemScratchOffset + 4 <= kScratchBytes,
                     tm_scratch_item_fits);
    TM_STATIC_ASSERT(kRecCpuSlotScratchOffset + 1 <= kScratchBytes,
                     tm_scratch_rec_slots_fit);
}
}
