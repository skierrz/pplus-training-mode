#pragma once

#include <types.h>

#include "extra/drill_float_djc_core.h"
#include "extra/drill_powershield_core.h"

// Live P+ 3.2.1 runtime adapter and RAM debug block ("TM4P") for the
// Hover / Float-Cancel, DJC, and Powershield / PS-Drop pure backends:
//   - Hover / Float-Cancel & DJC (drill_float_djc_core.h)
//   - P+ Powershield & PS-Drop (drill_powershield_core.h)
// Strictly read-only observation across all tracked fighter slots (kMaxTracked).
namespace tm {
namespace extra {
    enum {
        kFloatPsDebugMagic = 0x544D3450, // "TM4P"
        kFloatPsDebugVersion = 1,
        kFloatPsMaxSlots = 8             // matches game::kMaxTracked
    };

    // Naturally aligned 152-byte (0x98) per-slot telemetry snapshot for live
    // Dolphin RAM verification.
    struct FloatPsDebugSlot {
        // Identification (8 bytes, offset 0..8)
        u8 used;
        u8 partner;
        s8 playerNo;
        u8 ftKind;
        s16 curStatus;
        s16 curMotion;

        // Float / Hover Cancel telemetry (44 bytes, offset 8..52)
        u32 fcAttempts;
        u32 fcSuccesses;
        u32 fcStreak;
        u32 fcBestStreak;
        u8 lastFcOutcome;
        u8 lastFcIsHover;
        u8 inFloat;
        u8 floatAerialActive;
        s16 lastFcDuration;
        s16 lastFcAerialFrame;
        s16 lastFcActFrame;
        s16 bestActFrame;
        s16 lastFcMotion;
        u8 lastFcLandingLCancel;
        u8 padFc;
        s32 lastFcFrame;
        float lastFcEntryY;
        float lastFcMinY;

        // DJC telemetry (40 bytes, offset 52..92)
        u32 djcAttempts;
        u32 djcInstant;
        u32 djcStreak;
        u32 djcBestStreak;
        u8 lastDjcGrade;
        u8 lastDjcLandOutcome;
        u8 lastDjcLandedClean;
        u8 lastDjcHadBit33;
        s16 lastDjcFrame;
        s16 lastDjcMotion;
        s32 lastDjcEventFrame;
        float lastDjcVyBefore;
        float lastDjcVyAfter;
        float lastDjcHeight;

        // Powershield & PS-Drop telemetry (60 bytes, offset 92..152)
        u32 psAttempts;
        u32 psPhysicalHits;
        u32 psReflectHits;
        u32 psRePsHits;
        u32 psLightToHardHits;
        u32 psEarlyMisses;
        u32 psLateMisses;
        u32 psBufferedMisses;
        u32 psDropCancels;
        u32 psStreak;
        u32 psBestStreak;
        u8 lastPsOutcome;
        u8 lastPsRePs;
        u8 lastPsLightToHard;
        u8 lastPsDropUsed;
        u8 lastPsDropChainedRePs;
        u8 guardArmed;
        s16 lastPsWindowFrame;
        s16 lastPsOffsetFrames;
        s16 lastPsDropActFrame;
        s32 lastPsEventFrame;
    };

    struct FloatPsDebugBlock {
        u32 magic;      // kFloatPsDebugMagic ("TM4P")
        u32 version;    // kFloatPsDebugVersion
        u32 frame;      // latest tracker frame
        u32 resetCount; // increments on every savestate transient reset
        FloatPsDebugSlot slots[kFloatPsMaxSlots];
    };

    void floatPsAttach();
    void floatPsDetach();
    void floatPsResetTransient();
    void floatPsResetAll();
    void floatPsFrame();

    const FloatDjcSlot* floatPsFloatDjcSlot(int trackedIndex);
    const PsSlot* floatPsPowershieldSlot(int trackedIndex);
}
}
