#pragma once

#include <stddef.h>
#include <types.h>

#include "main/settings.h"
#include "main/ui/pages/scenarios.h"
#include "shared/drill_session.h"

// Non-destructive Suggested OSDs and per-drill/per-scenario OSD delta masks.
// When `settings().osd.suggestedOsds` is enabled and a dedicated drill or
// scenario is active, suggested bits combine with the player's Home Lab OSDs
// and per-mode `addedMask` / `mutedMask` deltas (`settings().drillOsds`):
//   effective = ((home | suggested | added) & ~muted) & kOsdMaskAll
// Editing OSDs inside a drill/scenario updates only that mode's delta without
// overwriting Home Lab OSDs. Implementations live in `suggested_osds.cpp` so
// `main` and `extra` share one compact copy instead of inlining 20-bit loops.
namespace tm {
namespace ui {
    enum {
        kOsdToggleCount = 22,
        kOsdMaskAll = 0x3FFFFFu
    };

    enum OsdDisplayState {
        kOsdDispOff = 0,
        kOsdDispOn = 1,
        kOsdDispAuto = 2
    };

    // Bit positions match `osd_menu.cpp::kToggleOffsets[22]`.
    enum SuggestedOsdBit {
        kSugWavedash          = 1u << 0,
        kSugLCancel           = 1u << 1,
        kSugLedgedashInfo     = 1u << 2,
        kSugActOos            = 1u << 3,
        kSugFrameAdvantage    = 1u << 4,
        kSugFrameAdvantageHit = 1u << 5,
        kSugDashback          = 1u << 6,
        kSugPowershield       = 1u << 7,
        kSugActOoLag          = 1u << 8,
        kSugActOoAirborne     = 1u << 9,
        kSugActOoHitstun      = 1u << 10,
        kSugJumpCancel        = 1u << 11,
        kSugFastfall          = 1u << 12,
        kSugBoostGrab         = 1u << 13,
        kSugSdi               = 1u << 14,
        kSugLockoutTimers     = 1u << 15,
        kSugComboCounter      = 1u << 16,
        kSugGrabBreakout      = 1u << 17,
        kSugItemThrow         = 1u << 18,
        kSugTechTracker       = 1u << 19,
        kSugRar               = 1u << 20,
        kSugBReverse          = 1u << 21
    };

    TM_STATIC_ASSERT(kOsdMaskAll == ((1u << kOsdToggleCount) - 1u), tm_osd_mask_all_exact);
    TM_STATIC_ASSERT(kSugBReverse == (1u << (kOsdToggleCount - 1)), tm_sug_tech_bit_exact);
    TM_STATIC_ASSERT(main::kDrillOsdDrillCount + main::kDrillOsdScenarioCount + 1 <= main::kDrillOsdSlotCount,
                     tm_drill_osd_slots_fit);
    TM_STATIC_ASSERT(drills::kDrillIdCount - 4 == main::kDrillOsdDrillCount, tm_drill_osd_drill_count_matches);
    TM_STATIC_ASSERT(static_cast<int>(pages::kPresetCrouchCancel) == static_cast<int>(main::kDrillOsdScenarioCount), tm_drill_osd_scenario_count_matches);

    u32 suggestedOsdMaskForDrill(u8 activeDrill);
    u32 suggestedOsdMaskForScenario(u8 activeScenario);
    u32 suggestedOsdMask(u8 activeDrill, u8 activeScenario);
    int drillOsdSlot(u8 activeDrill, u8 activeScenario);
    const u16* osdToggleOffsets();
    int osdBitForOffset(u16 offset);
    u32 homeLabOsdMask(const main::Settings& s);
    void writeHomeLabOsdMask(main::Settings& s, u32 mask);
    u32 osdPresetMask(u8 preset, const main::OsdPresetsSettings& presets, bool* validCustom = NULL);
    u8 matchOsdPresetForMask(u32 mask, const main::OsdPresetsSettings& presets);
    u32 effectiveOsdMask(const main::Settings& s, u8 activeDrill, u8 activeScenario);
    OsdDisplayState osdDisplayState(const main::Settings& s, u8 activeDrill, u8 activeScenario, int bit);
    void clearMutedBitAcrossDrills(main::Settings& s, u32 bits);
    void toggleOsdBit(main::Settings& s, u8 activeDrill, u8 activeScenario, int bit);
    void applyOsdMaskToScope(main::Settings& s, u8 activeDrill, u8 activeScenario, u32 targetMask);
    void resetDrillOsdSlot(main::Settings& s, u8 activeDrill, u8 activeScenario);
    void resetAllDrillOsds(main::Settings& s);
    u32 activeEffectiveOsdMask(const main::Settings& s, bool extraReady = true);
}
}
