#pragma once

#include <types.h>

#include "main/ui/pages/scenarios.h"
#include "shared/drill_session.h"

// Non-destructive Suggested OSDs for dedicated skill drills and scenarios.
// When `settings().osd.suggestedOsds` is enabled and a dedicated drill or
// scenario is active, these bits are OR'd with the player's personal Lab OSDs
// at runtime without modifying or overwriting saved settings. Returning to
// Training Lab immediately restores the player's own Lab OSD layout.
namespace tm {
namespace ui {
    // Bit positions match `osd_menu.cpp::kToggleOffsets[20]`.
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
        kSugTechTracker       = 1u << 19
    };

    inline u32 suggestedOsdMaskForDrill(u8 activeDrill)
    {
        switch (activeDrill)
        {
        case drills::kDrillLedgedash:
            return kSugLedgedashInfo;
        case drills::kDrillWavedash:
            return kSugWavedash;
        case drills::kDrillLCancel:
            return kSugLCancel;
        case drills::kDrillHoverFloat:
            return kSugActOoLag | kSugActOoAirborne;
        case drills::kDrillPowershield:
            return kSugPowershield;
        case drills::kDrillRar:
            return kSugActOoAirborne;
        case drills::kDrillDacus:
            return kSugBoostGrab;
        case drills::kDrillBReverse:
            return kSugActOoAirborne;
        case drills::kDrillCancelSprint:
        case drills::kDrillFlowCourse:
            return kSugWavedash | kSugLCancel;
        case drills::kDrillTechchaseEscape:
            return kSugLockoutTimers | kSugActOoHitstun;
        case drills::kDrillRecoverySweetspot:
            return kSugLedgedashInfo;
        case drills::kDrillFloorhug:
            return kSugSdi | kSugActOoHitstun;
        case drills::kDrillReactionLab:
        case drills::kDrillSnakeRecovery:
        case drills::kDrillComboBreakRush:
        default:
            return 0u;
        }
    }

    inline u32 suggestedOsdMaskForScenario(u8 activeScenario)
    {
        switch (activeScenario)
        {
        case pages::kPresetComboLab:
            return kSugComboCounter;
        case pages::kPresetTechchase:
            return kSugLockoutTimers;
        case pages::kPresetShieldPressure:
            return kSugFrameAdvantage | kSugActOos;
        case pages::kPresetShieldDrop:
            return kSugActOos;
        case pages::kPresetLedgetech:
            return kSugSdi | kSugLockoutTimers;
        case pages::kPresetSlideOff:
            return kSugSdi | kSugActOoHitstun;
        case pages::kPresetGrabEscape:
            return kSugGrabBreakout;
        case pages::kPresetMultiHitSdi:
            return kSugSdi | kSugActOoHitstun;
        case pages::kPresetEdgeguard:
        case pages::kPresetOff:
        default:
            return 0u;
        }
    }

    inline u32 suggestedOsdMask(u8 activeDrill, u8 activeScenario)
    {
        if (activeDrill != drills::kDrillNone)
        {
            return suggestedOsdMaskForDrill(activeDrill);
        }
        return suggestedOsdMaskForScenario(activeScenario);
    }
}
}
