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
        kShowInactiveScratchOffset = 32,      // [32]      Stage & Cast "Show Inactive"
        kRevTriggerScratchOffset = 33,        // [33]      CPU Reversal Trigger
        kPoolCatScratchOffset = 34,           // [34]      CPU Random Pool Category
        kDiDisplayScratchOffset = 35,         // [35]      Display unified DI Display selector
        kScenarioScratchOffsetBase = 36,      // [36..71]  ScenarioMenuState (36 B)
        kPracticeScratchOffsetBase = 72,      // [72..82]  PracticeMenuState (11 B)
        kOsdSaveSlotScratchOffset = 83,       // [83]      OSD Save Target slot
        kLedgeDismissScratchOffset = 84,      // [84]      Ledge/Practice prompt dismiss gen
        kDiPickActiveScratchOffset = 85,      // [85]      DI Vector Picker active flag
        kCounterModeScratchOffset = 86,       // [86]      CPU Counter Mode selector
        kComboResetScratchOffset = 87,        // [87]      Combo Trainer reset gen
        kBttModeScratchOffset = 88,           // [88]      BTT Mode (Timed 30s / 60s / Infinite)
        kBttCameraScratchOffset = 89,         // [89]      BTT Camera Mode
        kBttDispPresetScratchOffset = 90,     // [90]      Curated Display Preset
        kPsMoveScratchOffset = 91,            // [91]      Powershield CPU Movement
        kScenarioExtScratchOffsetBase = 92,   // [92..102] ScenarioExtMenuState (11 B)
        kBttTimeUpActionScratchOffset = 103,  // [103]     BTT On Time Up (0=Results & Retry, 1=Mode Select)
        kOlimarScratchOffset = 104,           // [104..119] OlimarMenuState (16 B)
        kScratchBytes = 128
    };

    TM_STATIC_ASSERT(kFighterSwapScratchOffsetBase >= kAlterCopyScratchOffset + 24,
                     tm_scratch_swap_after_alter);
    TM_STATIC_ASSERT(kShowInactiveScratchOffset >= kFighterSwapScratchOffsetBase + 8,
                     tm_scratch_inactive_after_swap);
    TM_STATIC_ASSERT(kScenarioScratchOffsetBase > kPoolCatScratchOffset,
                     tm_scratch_scenario_after_pool);
    TM_STATIC_ASSERT(kPracticeScratchOffsetBase >= kScenarioScratchOffsetBase + 36,
                     tm_scratch_practice_after_scenario);
    TM_STATIC_ASSERT(kOsdSaveSlotScratchOffset >= kPracticeScratchOffsetBase + 11,
                     tm_scratch_osd_after_practice);
    TM_STATIC_ASSERT(kScenarioExtScratchOffsetBase > kPsMoveScratchOffset,
                     tm_scratch_scen_ext_after_ps_move);
    TM_STATIC_ASSERT(kOlimarScratchOffset >= kScenarioExtScratchOffsetBase + 11,
                     tm_scratch_olimar_after_scen_ext);
    TM_STATIC_ASSERT(kOlimarScratchOffset + 16 <= kScratchBytes,
                     tm_scratch_olimar_fits);
}
}
