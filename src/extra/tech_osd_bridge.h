#pragma once

#include <string.h>
#include <types.h>

#include "extra/drill_dacus_core.h"
#include "extra/drill_lcancel_core.h"
#include "extra/drill_ledge_core.h"
#include "extra/drill_powershield_core.h"
#include "extra/drill_wavedash_core.h"
#include "main/game/techniques.h"

// Pure host-testable OSD bridge helpers converting the five unified drill
// cores' per-frame outputs into game::Technique / game::Ledgedash records.
// Shared identically between extra runtime engines and PC host unit tests.
namespace tm {
namespace extra {
    enum {
        kOsdWavedashAirMax = 10,
        kOsdLCancelEarlyCap = 23, // 7 + 23 = 30f pre-landing window cap (kLCancelShown)
        kOsdCliffwaitShown = 24,
        kOsdDacusFailedMax = 11   // non-hitlag frames 4..14 -> +1..+11f late
    };

    inline game::Technique makeTech(u8 kind, s8 player, s8 tracked, u8 flag, s16 frame, s16 a, s16 b, float angle)
    {
        game::Technique m;
        m.kind = kind;
        m.player = player;
        m.tracked = tracked;
        m.flag = flag;
        m.frame = frame;
        m.a = a;
        m.b = b;
        m.angle = angle;
        return m;
    }

    // 1. Wavedash: fires on the Escape_Air -> Landing_Fall_Special landing frame.
    inline bool wdCoreToOsd(const WdLandEvent& land, s8 player, s8 tracked, game::Technique& out)
    {
        if (!land.landed || !land.fromJumpSquat)
        {
            return false;
        }
        if (land.jumpsquatToDodge < 1 || land.jumpsquatToDodge > kOsdWavedashAirMax)
        {
            return false;
        }
        if (land.deltaY >= kWdPlatformDeltaY || land.stickYAtDodge > 0.0f)
        {
            return false;
        }
        out = makeTech(game::kTechWavedash, player, tracked, land.shortHop, land.jumpsquatToDodge,
                       land.jumpHoldFrames, 0, land.angleDeg);
        return true;
    }

    // 2. L-Cancel: fires strictly on new Attack_Air -> Landing_Attack_Air landings
    // (never on post-landing late-miss upgrades or autocancels). Updates
    // savestate-resettable OSD hit/landing counters and returns missedOverlayOut.
    inline bool lcCoreToOsd(const LcResult& r, bool isNewLanding, s8 player, s8 tracked,
                            s16& osdHits, s16& osdLandings, bool& missedOverlayOut, game::Technique& out)
    {
        if (!isNewLanding || r.outcome == kLcOutcomeNone || r.outcome == kLcAutoCanceled)
        {
            return false;
        }
        bool manualHit = (r.outcome == kLcSuccessManual);
        bool autoHit = (r.outcome == kLcSuccessAuto);
        u8 flag = manualHit ? static_cast<u8>(game::kLCancelHit)
                            : (autoHit ? static_cast<u8>(game::kLCancelAuto)
                                       : static_cast<u8>(game::kLCancelMissed));
        osdLandings++;
        if (manualHit)
        {
            osdHits++;
        }
        missedOverlayOut = (!manualHit && !autoHit);

        s16 frame = game::kNoValue;
        if (manualHit)
        {
            frame = r.pressFrame < 1 ? static_cast<s16>(1) : r.pressFrame;
        }
        else if (r.outcome == kLcMissEarly && r.earlyFrames >= 1 && r.earlyFrames <= kOsdLCancelEarlyCap)
        {
            frame = static_cast<s16>(kLcCoreWindowFrames + r.earlyFrames);
        }
        out = makeTech(game::kTechLCancel, player, tracked, flag, frame, osdHits, osdLandings, 0.0f);
        return true;
    }

    // 3a. Ledgedash mid-sequence Cliff_Wait OSDs (grab limit warning & ledge hang).
    inline bool ledgeCliffwaitToOsd(const LedgeFrameEvents& ev, s8 player, s8 tracked, game::Technique& out)
    {
        if (ev.grabLimitHit)
        {
            out = makeTech(game::kTechCliffwait, player, tracked, 0, game::kNoValue, 0, ev.grabCount, 0.0f);
            return true;
        }
        if (ev.leftLedge && ev.leaveWaitFrame <= kOsdCliffwaitShown)
        {
            s16 earliest = ev.leftOption ? static_cast<s16>(kLedgeCoreEarliestOption)
                                         : static_cast<s16>(kLedgeCoreEarliestDrop);
            u8 flag = (ev.leaveWaitFrame <= earliest) ? 1 : 0;
            out = makeTech(game::kTechCliffwait, player, tracked, flag, ev.leaveWaitFrame, earliest, ev.grabCount, 0.0f);
            return true;
        }
        return false;
    }

    // 3b. Ledgedash completion: populates game::Ledgedash and kTechGalint ONLY
    // on airborne outcomes (not OtherGetup / Sd / Interrupted).
    inline bool ledgeCoreToOsd(const LedgeResult& r, const LedgeFrameEvents& ev, s8 player, s8 tracked,
                               game::Ledgedash& ledgeOut, game::Technique& out)
    {
        if (!ev.finalizedAirborne)
        {
            return false;
        }
        memset(&ledgeOut, 0, sizeof(ledgeOut));
        ledgeOut.done = r.doneFrame;
        ledgeOut.player = player;
        u8 count = r.cellCount <= game::kLedgeCells ? r.cellCount : static_cast<u8>(game::kLedgeCells);
        ledgeOut.count = count;
        if (count > 0)
        {
            memcpy(ledgeOut.cells, r.cells, count);
        }
        ledgeOut.galint = r.galint;
        ledgeOut.ledgeFrames = r.cliffWaitFrames;
        ledgeOut.noXlu = r.noXlu;
        ledgeOut.hasAngle = r.usedAirdodge;
        ledgeOut.grabCount = r.grabCount;
        ledgeOut.angle = r.airdodgeAngle;

        out = makeTech(game::kTechGalint, player, tracked, r.noXlu, r.galint, r.cliffWaitFrames, r.grabCount,
                       r.airdodgeAngle);
        return true;
    }

    // 4. Powershield: emits ONLY for physical PS, reflect PS, buffered miss, and
    // early miss (never for kPsMissLate).
    inline bool psCoreToOsd(const PsResult& r, bool recordedThisFrame, s8 player, s8 tracked, game::Technique& out)
    {
        if (!recordedThisFrame)
        {
            return false;
        }
        if (r.outcome == kPsPhysical || r.outcome == kPsReflect)
        {
            out = makeTech(game::kTechPowershield, player, tracked, game::kPowershieldDone, r.windowFrame, 0, 0, 0.0f);
            return true;
        }
        if (r.outcome == kPsMissBuffered)
        {
            out = makeTech(game::kTechPowershield, player, tracked, game::kPowershieldBuffered, r.windowFrame, 0, 0,
                           0.0f);
            return true;
        }
        if (r.outcome == kPsMissEarly)
        {
            s16 early = r.offsetFrames < 0 ? static_cast<s16>(-r.offsetFrames) : r.offsetFrames;
            out = makeTech(game::kTechPowershield, player, tracked, game::kPowershieldEarly, early, 0, 0, 0.0f);
            return true;
        }
        return false;
    }

    // 5. DACUS: emits kTechBoostGrab for success, Gatling success, and late
    // misses capped to 1..11f late. Never emits for Jump-Cancel Up-Smash.
    inline bool dacusCoreToOsd(const DacusResult& r, bool completedThisFrame, s8 player, s8 tracked,
                               game::Technique& out)
    {
        if (!completedThisFrame)
        {
            return false;
        }
        if (r.outcome == kDacusSuccess)
        {
            out = makeTech(game::kTechBoostGrab, player, tracked, game::kDacusSuccess, r.rawDashFrame, 0, 0, 0.0f);
            return true;
        }
        if (r.outcome == kDacusSuccessGatling)
        {
            out = makeTech(game::kTechBoostGrab, player, tracked, game::kDacusGatling, r.rawDashFrame, 0, 0, 0.0f);
            return true;
        }
        if (r.outcome == kDacusMissLate && r.lateByFrames >= 1 && r.lateByFrames <= kOsdDacusFailedMax)
        {
            out = makeTech(game::kTechBoostGrab, player, tracked, game::kDacusFailed, r.lateByFrames, 0, 0, 0.0f);
            return true;
        }
        return false;
    }
}
}
