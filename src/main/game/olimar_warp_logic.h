#pragma once

#include <types.h>

#include "shared/game/status_ids.h"
#include "shared/pplus_addrs.h"

// Pure Olimar Pikmin warp math, status filtering, and layout constants
// (no Brawl headers; unit-tested directly on host).
// Verified against Project+ 3.2.1b ft_pikmin.rel and FitPikmin.pac.
namespace tm {
namespace game {
    enum OlimarWarpConstants {
        kOlimarFtKind = 0x19,          // Fighter_Pikmin (ftClassInfoImpl<25, ftPikmin>)
        kOlimarMaxPikmin = 6,          // soInstancePoolInfo<wnPikminPikmin, 6>
        kOlimarPikminArticleId = 0,
        kOlimarMgrOffset = 0x1FD08,    // ftPikmin embedded PikminManager
        kOlimarMgrFromGlowOffset = 0x1CF4,
        kOlimarList1Offset = 0x80,     // active-move / held Pikmin list
        kOlimarList2Offset = 0x100,    // detached / thrown / clinging list
        kOlimarHistoryOffset = 0x184,  // ftPikmin + 0x1FE8C position history ring
        kOlimarHistoryMaxEntries = 128,
        kOlimarHistoryEntryBytes = 16,
        kOlimarLinkModelSlot = 3,      // wnPikminPikmin model-constraint link (Olimar by default, opponent while clinging)
        kOlimarArrayListVptr = addrs::rel::kOliArrayListVptr
    };

    // wnPikminPikmin status IDs (52 statuses 0..51 in FitPikmin.pac Article 0).
    enum OlimarPikminStatus {
        kPikminStatusWait = 0,
        kPikminStatusTurn = 1,
        kPikminStatusWalk = 2,
        kPikminStatusSpNTakenOutStart = 3,
        kPikminStatusSpNTakenOut = 4,
        kPikminStatusSpNLanding = 5,
        kPikminStatusGroundFollow = 6,
        kPikminStatusWalkSlow = 7,
        kPikminStatusAirFollow = 8,
        kPikminStatusLanding = 9,
        kPikminStatusFall = 10,
        kPikminStatusJumpStart = 11,
        kPikminStatusJump = 12,
        kPikminStatusJumpAir = 13,
        kPikminStatusSpSThrownStart = 20,
        kPikminStatusSpSThrown = 21,
        kPikminStatusSpSLanding = 22,
        kPikminStatusSpSCling = 23,
        kPikminStatusSpSRemoved = 24,
        kPikminStatusSpLwRespond = 25,
        kPikminStatusSpLwComp = 26,
        kPikminStatusDeath = 30,
        kPikminStatusPreDeath = 31,
        kPikminStatusWaterWait = 42,
        kPikminStatusWaterNotDrown = 43,
        kPikminStatusDrownDeath = 44,
        kPikminStatusWaterFollow = 45,
        kPikminStatusSpHiComp = 46,
        kPikminStatusSpHiConnect = 47,
        kPikminStatusSpHiExhaust = 48,
        kPikminStatusHidden = 51,
        kPikminStatusCount = 52
    };

    // wnPikminPikmin LA work variable IDs (ft_pikmin.rel:0x17a70, 0x18000..0x1810c, 0x25d24).
    enum OlimarPikminWorkVar {
        kPikminLaBasicOwnerTaskId = 0x10000000,
        kPikminLaFloatTargetX = 0x11000004,
        kPikminLaFloatTargetY = 0x11000005,
        kPikminLaFloatOwnerLr = 0x11000006,
        kPikminLaFloatTargetLr = 0x11000007,
        kPikminLaBasicOwnerAct = 0x1000000F,
        kPikminLaBasicTargetAct = 0x10000010,
        kPikminLaBasicOwnerAir = 0x10000011,
        kPikminLaBitStraggler = 0x12000003,
        kPikminLaBitHiddenBlock = 0x12000004
    };

    enum OlimarWarpMode {
        // Full rep / scenario / drill / Place CPU / recording start-state warp:
        // recalls all active non-dying Pikmin (Lists 0, 1, and 2) cleanly back
        // into Olimar's lineup.
        kOlimarWarpReset = 0,
        // Per-frame Move CPU drag: follows Olimar with squad/idle/landed Pikmin
        // without interrupting active attack/throw/cling states.
        kOlimarWarpMoveDrag = 1
    };

    // Compact bitmask passed across extra/extra2 boundaries to warpOlimarPikminOp.
    enum OlimarWarpFlag {
        kOlimarFlagAirborne = 1u,
        kOlimarFlagMoveDrag = 4u,
        kOlimarFlagStandby = 8u
    };

    // True for wnPikminPikmin death / despawn statuses (FitPikmin.pac Art 0
    // + ft_pikmin.rel:0x181d0..0x181f8, 0x18c08..0x18c30, 0x1b264..0x1b288).
    inline bool olimarPikminIsDying(int status)
    {
        return status == kPikminStatusDeath || status == kPikminStatusPreDeath
               || status == kPikminStatusDrownDeath;
    }

    // Legacy Brawl Pikmin Chain tether statuses (unused in P+ 3.2.1b).
    inline bool olimarPikminIsLegacyTether(int status)
    {
        return status >= kPikminStatusSpHiComp && status <= kPikminStatusSpHiExhaust;
    }

    // True when a Pikmin in `status` is in a passive squad/following/idle/hidden
    // state safe to move during per-frame Move CPU dragging.
    inline bool olimarPikminIsSquadPassive(int status)
    {
        if (status == kPikminStatusWait || status == kPikminStatusTurn || status == kPikminStatusWalk)
        {
            return true;
        }
        if (status >= kPikminStatusSpNLanding && status <= kPikminStatusJumpAir)
        {
            return true;
        }
        if (status == kPikminStatusSpSLanding || status == kPikminStatusSpLwRespond
            || status == kPikminStatusSpLwComp)
        {
            return true;
        }
        if (status == kPikminStatusWaterWait || status == kPikminStatusWaterNotDrown
            || status == kPikminStatusWaterFollow || status == kPikminStatusHidden)
        {
            return true;
        }
        return false;
    }

    // Filters which wnPikminPikmin statuses should warp with Olimar.
    // Never warps invalid, dying (30/31/44), or legacy tether (46..48) Pikmin.
    inline bool olimarPikminCanWarp(int status, OlimarWarpMode mode)
    {
        if (status < 0 || status >= kPikminStatusCount)
        {
            return false;
        }
        if (olimarPikminIsDying(status) || olimarPikminIsLegacyTether(status))
        {
            return false;
        }
        if (mode == kOlimarWarpMoveDrag)
        {
            return olimarPikminIsSquadPassive(status);
        }
        return true;
    }

    // Normalizes facing to +1.0f or -1.0f using fallbackLr when requested lr == 0.
    inline float olimarNormalizeFacing(float lr, float fallbackLr)
    {
        float raw = (lr != 0.0f) ? lr : fallbackLr;
        return raw < 0.0f ? -1.0f : 1.0f;
    }

    // Owner action category code written to ftPikmin + 0x1FE8C entry+0x0C
    // bits 31..27 and LA-Basic[15..16] (ft_pikmin.rel:0x100f0 -> 0 Wait, 4 Air).
    inline s32 olimarHistoryOwnerAct(bool airborne)
    {
        return airborne ? 4 : 0;
    }

    inline u32 olimarHistoryPackedFlags(bool airborne)
    {
        return static_cast<u32>(olimarHistoryOwnerAct(airborne)) << 27;
    }

    // Desired Pikmin target status matching ft_pikmin.rel:0x0b91c:
    //  - grounded and attached -> Wait (0)
    //  - airborne warp         -> AirFollow (8)
    //  - grounded attach miss  -> Fall (10)
    inline int olimarWarpTargetStatus(bool airborne, bool attachedGround)
    {
        if (!airborne && attachedGround)
        {
            return kPikminStatusWait;
        }
        return airborne ? kPikminStatusAirFollow : kPikminStatusFall;
    }

    // Grounded lineup horizontal offset behind Olimar for squad index 0..5.
    // Airborne warps group tightly at Olimar's verified-safe (x, y) so offstage
    // warps near stage walls or blastzones never clip into geometry.
    inline float olimarSlotBackOffset(int slotIdx, bool airborne)
    {
        if (airborne || slotIdx < 0)
        {
            return 0.0f;
        }
        int clamped = slotIdx >= kOlimarMaxPikmin ? (kOlimarMaxPikmin - 1) : slotIdx;
        return 4.0f + 3.5f * static_cast<float>(clamped);
    }

    inline float olimarDesiredSlotX(float olimarX, float lr, int slotIdx, bool airborne)
    {
        float dir = lr < 0.0f ? -1.0f : 1.0f;
        return olimarX - dir * olimarSlotBackOffset(slotIdx, airborne);
    }

    // Clamps a grounded Pikmin candidate behind Olimar against an optional wall
    // hit along -lr and validates the probed floor height against Olimar's Y.
    // Falls back to (lastSafeX, lastSafeY) when overhanging a ledge or wall so
    // Pikmin never spawn offstage or inside walls.
    inline void olimarResolveGroundSlot(float olimarX, float olimarY, float lr, float desiredBackDist,
                                        bool wallHit, float wallHitDist, bool groundHit, float groundY,
                                        float lastSafeX, float lastSafeY, float& outX, float& outY)
    {
        const float dir = lr < 0.0f ? -1.0f : 1.0f;
        float dist = desiredBackDist;
        if (wallHit)
        {
            float maxDist = wallHitDist - 2.0f;
            if (maxDist <= 0.0f)
            {
                outX = lastSafeX;
                outY = lastSafeY;
                return;
            }
            if (dist > maxDist)
            {
                dist = maxDist;
            }
        }
        if (groundHit)
        {
            float dy = groundY - olimarY;
            if (dy >= -8.0f && dy <= 8.0f)
            {
                outX = olimarX - dir * dist;
                outY = groundY;
                return;
            }
        }
        outX = lastSafeX;
        outY = lastSafeY;
    }

    // Detect cliff-hang / ledge-catch statuses where Olimar sits offstage on
    // the cliff edge facing inward along `lr` (Cliff_Catch_Move..Cliff_Wait).
    inline bool olimarIsLedgeStatus(int status)
    {
        return status == kStatusCliffCatchMove || status == kStatusCliffCatch
               || status == kStatusCliffWait;
    }

    // Determines whether warpOlimarPikminOp should probe inward along facing
    // for a solid stage lip rather than dropping Pikmin airborne offstage.
    inline bool olimarShouldProbeLedgeLip(int olimarStatus, bool airborne, bool hasDirectGround)
    {
        if (olimarIsLedgeStatus(olimarStatus))
        {
            return true;
        }
        if (!airborne || olimarStatus == kStatusRebirth)
        {
            return false;
        }
        return !hasDirectGround;
    }

    enum {
        kOlimarLedgeProbeCount = 4
    };

    struct OlimarLedgeAnchor {
        bool grounded;  // true -> stage lip found; place Pikmin grounded in Wait
        float anchorX;  // stage-lip anchor X (used for follow history + slot origin)
        float anchorY;  // stage-lip anchor Y
        float lineupLr; // facing passed to olimarResolveGroundSlot (-dir steps inward)
    };

    inline float olimarLedgeProbeDist(int idx)
    {
        int clamped = idx < 0 ? 0 : (idx >= kOlimarLedgeProbeCount ? (kOlimarLedgeProbeCount - 1) : idx);
        return 6.0f * static_cast<float>(clamped + 1);
    }

    inline bool olimarLedgeHitInRange(float olimarY, float hitY)
    {
        float dy = hitY - olimarY;
        return dy >= -24.0f && dy <= 28.0f;
    }

    inline bool olimarLedgeStepSmooth(float y0, float y1)
    {
        float dy = y1 - y0;
        return dy >= -8.0f && dy <= 8.0f;
    }

    // Selects a safe grounded stage-lip anchor from solid inward rayCheckGround
    // probes at `olimarX + dir * olimarLedgeProbeDist(i)`. When a solid floor
    // hit sits within ledge height range [-24u, +28u] of olimarY, prefers one
    // extra step inward if floor continues smoothly so history and slot 0 sit
    // safely inside the stage lip with `lineupLr = -dir` stepping further inward.
    inline OlimarLedgeAnchor olimarSelectLedgeAnchor(float olimarX, float olimarY, float lr,
                                                     bool wantProbe, const bool* hits,
                                                     const float* hitYs, int count)
    {
        OlimarLedgeAnchor out;
        const float dir = lr < 0.0f ? -1.0f : 1.0f;
        out.grounded = false;
        out.anchorX = olimarX;
        out.anchorY = olimarY;
        out.lineupLr = dir;
        if (!wantProbe || hits == NULL || hitYs == NULL || count <= 0)
        {
            return out;
        }
        int n = count > kOlimarLedgeProbeCount ? kOlimarLedgeProbeCount : count;
        for (int i = 0; i < n; i++)
        {
            if (!hits[i])
            {
                continue;
            }
            if (olimarLedgeHitInRange(olimarY, hitYs[i]))
            {
                int pick = i;
                if (i + 1 < n && hits[i + 1] && olimarLedgeStepSmooth(hitYs[i], hitYs[i + 1]))
                {
                    pick = i + 1;
                }
                out.grounded = true;
                out.anchorX = olimarX + dir * olimarLedgeProbeDist(pick);
                out.anchorY = hitYs[pick];
                out.lineupLr = -dir;
                return out;
            }
        }
        return out;
    }

    // Detects unexpected ground-attach snap displacement away from target.
    inline bool olimarAttachSnappedFar(float actualX, float actualY, float wantX, float wantY)
    {
        float dx = actualX - wantX;
        float dy = actualY - wantY;
        return dx < -8.0f || dx > 8.0f || dy < -16.0f || dy > 16.0f;
    }

    // Appends a non-null unique pointer into dst[0..count) up to maxCount.
    inline bool olimarAppendUniquePtr(void* ptr, void** dst, u8* srcLists, u8 listId, int& count, int maxCount)
    {
        if (ptr == NULL || count >= maxCount)
        {
            return false;
        }
        for (int i = 0; i < count; i++)
        {
            if (dst[i] == ptr)
            {
                return false;
            }
        }
        dst[count] = ptr;
        if (srcLists != NULL)
        {
            srcLists[count] = listId;
        }
        count++;
        return true;
    }
}
}
