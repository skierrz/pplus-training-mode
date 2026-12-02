#pragma once

#include <string.h>
#include <types.h>

#include "shared/game/status_ids.h"
#include "shared/math_util.h"

// Pure C++03 host-testable Project+ 3.2.1 flagship technique state machines:
//   1. Moonwalk, Sticky Walk, and Charlie Walk
//   2. UCF 2.1 Axe-Method Shield Drop and Shai Drop
//   3. Edge Cancel, Teeter Cancel, Taunt Cancel, and No-Impact Land (NIL)
//   4. Meteor Cancel (16f delay, 40f early lockout, below-tumble, wall bounce)
//
// All status IDs, thresholds, and work variable indices are verified against
// Project+ 3.2.1 Source/ and live MEM1. Zero Brawl headers, zero libm, zero
// heap allocations, zero string literals.
namespace tm {
namespace extra {
    enum {
        kTechCoreMaxEvents = 8
    };

    struct TechCoreEvent {
        s16 status;
        s16 prev;
    };

    inline bool techCoreEventMatches(
        const TechCoreEvent* events,
        u8 count,
        s16 expectedPrev,
        s16 expectedStatus)
    {
        if (events == NULL)
        {
            return false;
        }
        const u8 n = count > kTechCoreMaxEvents ? static_cast<u8>(kTechCoreMaxEvents) : count;
        for (u8 i = 0; i < n; i++)
        {
            if ((expectedPrev < 0 || events[i].prev == expectedPrev) && events[i].status == expectedStatus)
            {
                return true;
            }
        }
        return false;
    }

    // -------------------------------------------------------------------------
    // Core 1: Moonwalk, Sticky Walk, and Charlie Walk
    //   - Source/Injects/MoveDef/Moonwalk.asm (stickY <= -0.375f suppresses TurnDash;
    //     TurnDash -> Dash sets RA-Basic[8] (0x20000008) = 5 for Sticky Walk).
    //   - Source/Project+/Constants.asm (pivot stick threshold 0.475f).
    // -------------------------------------------------------------------------
    static const float kMwStickYSuppress = -0.375f;
    static const float kMwPivotStick = 0.475f;
    static const float kMwMinBackVx = 0.15f;

    enum MoonwalkConst {
        kMwStickyLockFrames = 5,
        kMwRaBasic8 = 0x20000008,
        kMwChainGapFrames = 8
    };

    enum MoonwalkOutcome {
        kMwNone = 0,
        kMwMoonwalk = 1,
        kMwStickyWalk = 2,
        kMwCharlieWalk = 3,
        kMwFailTurnDash = 4,
        kMwFailNoBackwardVx = 5
    };

    struct MoonwalkFrameInput {
        s32 frame;
        s16 status;
        s16 hitstun;
        u8 airborne;
        u8 outOfPlay;
        s32 raBasic8;
        float lr;
        float x;
        float vx;
        float stickX;
        float stickY;
        u8 eventCount;
        TechCoreEvent events[kTechCoreMaxEvents];
    };

    struct MoonwalkResult {
        u8 outcome;
        u8 chainCount;
        u8 backFrames;
        u8 enteredFromTurnDash;
        float peakBackVx;
        float backDistance;
        float minStickY;
        s32 frame;
    };

    struct MoonwalkState {
        u8 inDash;
        u8 enteredFromTurnDash;
        u8 sawBackwardStick;
        u8 sawLowerSemi;
        u8 backFrames;
        u8 chainCount;
        u8 hasPrevX;
        s16 prevStatus;
        s32 dashStartFrame;
        s32 lastSuccessFrame;
        float dashLr;
        float prevX;
        float peakBackVx;
        float backDistance;
        float minStickY;
        MoonwalkResult lastResult;
        u32 attempts;
        u32 successes;
    };

    inline void moonwalkReset(MoonwalkState& st)
    {
        memset(&st, 0, sizeof(st));
        st.prevStatus = -1;
        st.dashStartFrame = -10000;
        st.lastSuccessFrame = -10000;
        st.minStickY = 1.0f;
    }

    inline void moonwalkClearActive(MoonwalkState& st)
    {
        st.inDash = 0;
        st.enteredFromTurnDash = 0;
        st.sawBackwardStick = 0;
        st.sawLowerSemi = 0;
        st.backFrames = 0;
        st.peakBackVx = 0.0f;
        st.backDistance = 0.0f;
        st.minStickY = 1.0f;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    inline bool moonwalkStep(MoonwalkState& st, const MoonwalkFrameInput& in)
    {
        if (in.outOfPlay != 0 || in.hitstun > 0)
        {
            moonwalkClearActive(st);
            st.chainCount = 0;
            st.lastSuccessFrame = -10000;
            st.prevStatus = in.status;
            st.prevX = in.x;
            st.hasPrevX = 1;
            return false;
        }

        bool emitted = false;
        const bool evDashToTurnDash =
            techCoreEventMatches(in.events, in.eventCount, game::kStatusDash, game::kStatusTurnDash);
        const bool evTurnDashToDash =
            techCoreEventMatches(in.events, in.eventCount, game::kStatusTurnDash, game::kStatusDash);
        const bool evEnteredDash = techCoreEventMatches(in.events, in.eventCount, -1, game::kStatusDash);
        const bool exitedDash =
            st.inDash != 0 && (in.status != game::kStatusDash || evDashToTurnDash || evTurnDashToDash);

        if (exitedDash)
        {
            const bool toTurnDash = (in.status == game::kStatusTurnDash) || evDashToTurnDash;
            if (st.backFrames > 0)
            {
                if (st.lastSuccessFrame >= 0 && st.dashStartFrame >= st.lastSuccessFrame
                    && (st.dashStartFrame - st.lastSuccessFrame) <= kMwChainGapFrames)
                {
                    if (st.chainCount < 255)
                    {
                        st.chainCount++;
                    }
                }
                else
                {
                    st.chainCount = 1;
                }

                u8 outKind = kMwMoonwalk;
                if (st.chainCount >= 2)
                {
                    outKind = kMwCharlieWalk;
                }
                else if (st.enteredFromTurnDash != 0)
                {
                    outKind = kMwStickyWalk;
                }

                st.lastResult.outcome = outKind;
                st.lastResult.chainCount = st.chainCount;
                st.lastResult.backFrames = st.backFrames;
                st.lastResult.enteredFromTurnDash = st.enteredFromTurnDash;
                st.lastResult.peakBackVx = st.peakBackVx;
                st.lastResult.backDistance = st.backDistance;
                st.lastResult.minStickY = st.minStickY;
                st.lastResult.frame = in.frame;
                st.lastSuccessFrame = in.frame;
                st.attempts++;
                st.successes++;
                emitted = true;
            }
            else if (
                toTurnDash
                && (st.sawBackwardStick != 0 || (in.stickX * st.dashLr <= -kMwPivotStick))
                && (in.stickY > kMwStickYSuppress || st.sawLowerSemi == 0))
            {
                st.lastResult.outcome = kMwFailTurnDash;
                st.lastResult.chainCount = 0;
                st.lastResult.backFrames = 0;
                st.lastResult.enteredFromTurnDash = st.enteredFromTurnDash;
                st.lastResult.peakBackVx = 0.0f;
                st.lastResult.backDistance = 0.0f;
                st.lastResult.minStickY = math::minf(st.minStickY, in.stickY);
                st.lastResult.frame = in.frame;
                st.chainCount = 0;
                st.attempts++;
                emitted = true;
            }
            else if (st.sawBackwardStick != 0 && st.sawLowerSemi != 0)
            {
                st.lastResult.outcome = kMwFailNoBackwardVx;
                st.lastResult.chainCount = 0;
                st.lastResult.backFrames = 0;
                st.lastResult.enteredFromTurnDash = st.enteredFromTurnDash;
                st.lastResult.peakBackVx = 0.0f;
                st.lastResult.backDistance = 0.0f;
                st.lastResult.minStickY = st.minStickY;
                st.lastResult.frame = in.frame;
                st.chainCount = 0;
                st.attempts++;
                emitted = true;
            }
            moonwalkClearActive(st);
        }

        if (in.status == game::kStatusDash && (st.inDash == 0 || evEnteredDash))
        {
            if (st.inDash == 0)
            {
                const bool fromTd =
                    (st.prevStatus == game::kStatusTurnDash) || evTurnDashToDash || (in.raBasic8 > 0);
                st.inDash = 1;
                st.enteredFromTurnDash = fromTd ? 1 : 0;
                st.dashLr = (in.lr < 0.0f) ? -1.0f : 1.0f;
                st.dashStartFrame = in.frame;
                st.sawBackwardStick = 0;
                st.sawLowerSemi = 0;
                st.backFrames = 0;
                st.peakBackVx = 0.0f;
                st.backDistance = 0.0f;
                st.minStickY = in.stickY;
            }
        }

        if (st.inDash != 0 && in.status == game::kStatusDash)
        {
            st.minStickY = math::minf(st.minStickY, in.stickY);
            if (in.stickX * st.dashLr <= -kMwPivotStick)
            {
                st.sawBackwardStick = 1;
            }
            if (in.stickY <= kMwStickYSuppress)
            {
                st.sawLowerSemi = 1;
            }
            if (in.raBasic8 > 0)
            {
                st.enteredFromTurnDash = 1;
            }

            const float backVx = -(in.vx * st.dashLr);
            if (backVx > kMwMinBackVx)
            {
                if (st.backFrames < 255)
                {
                    st.backFrames++;
                }
                if (backVx > st.peakBackVx)
                {
                    st.peakBackVx = backVx;
                }
                if (st.hasPrevX != 0)
                {
                    const float dxBack = -((in.x - st.prevX) * st.dashLr);
                    if (dxBack > 0.0f)
                    {
                        st.backDistance += dxBack;
                    }
                }
            }
        }

        st.prevStatus = in.status;
        st.prevX = in.x;
        st.hasPrevX = 1;
        return emitted;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // -------------------------------------------------------------------------
    // Core 2: UCF 2.1 Axe-Method Shield Drop and Shai Drop
    //   - Source/Project+/UCF.ASM (4+ same-side X frames + rim bias 0.125f widens
    //     drop threshold from -0.71f to -0.675f and spotdodge from -0.75f to -0.80f).
    //   - Source/Injects/MoveDef/Misc.asm (Shai Drop: Dash/Run -> GuardOn <=4f -> Pass).
    // -------------------------------------------------------------------------
    static const float kSdBaseDropY = -0.71f;
    static const float kSdBaseSpotdodgeY = -0.75f;
    static const float kSdUcfDropY = -0.675f;
    static const float kSdUcfSpotdodgeY = -0.80f;
    static const float kSdUcfRimBias = 0.125f;
    static const float kSdFailMinDownY = -0.50f;

    enum ShieldDropConst {
        kSdUcfMinXFrames = 4,
        kSdShaiMaxGuardFrames = 4,
        kSdAerialWatchMax = 20
    };

    enum ShieldDropOutcome {
        kSdNone = 0,
        kSdSuccessBase = 1,
        kSdSuccessAxeUcf = 2,
        kSdSuccessShai = 3,
        kSdFailSpotdodge = 4,
        kSdFailRoll = 5,
        kSdFailGuardOff = 6
    };

    struct ShieldDropFrameInput {
        s32 frame;
        s16 status;
        s16 hitstun;
        u8 airborne;
        u8 onPlatform;
        u8 outOfPlay;
        float stickX;
        float stickY;
        u8 eventCount;
        TechCoreEvent events[kTechCoreMaxEvents];
    };

    struct ShieldDropResult {
        u8 outcome;
        u8 ucfActive;
        u8 fromShieldStun;
        u8 dropDelayFrames;
        u8 aerialDelayFrames;
        float stickXAtDrop;
        float stickYAtDrop;
        s32 frame;
    };

    struct ShieldDropState {
        u8 sameSideXFrames;
        s8 lastStickXSign;
        u8 inGuardOnPlatform;
        u8 fromDashRun;
        u8 fromShieldStun;
        u8 guardFrames;
        u8 watchingAerial;
        s16 prevStatus;
        s32 passFrame;
        ShieldDropResult lastResult;
        u32 attempts;
        u32 successes;
    };

    inline void shieldDropReset(ShieldDropState& st)
    {
        memset(&st, 0, sizeof(st));
        st.prevStatus = -1;
        st.passFrame = -10000;
    }

    inline bool sdUcfWindowActive(u8 sameSideXFrames, float stickX, float stickY)
    {
        if (sameSideXFrames < kSdUcfMinXFrames)
        {
            return false;
        }
        const float ax = math::absf(stickX) + kSdUcfRimBias;
        const float ay = math::absf(stickY) + kSdUcfRimBias;
        return (ax * ax + ay * ay) >= 1.0f;
    }

    inline bool sdIsGuardStatus(s16 status)
    {
        return status == game::kStatusGuardOn || status == game::kStatusGuard
               || status == game::kStatusGuardDamage;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    inline bool shieldDropStep(ShieldDropState& st, const ShieldDropFrameInput& in)
    {
        if (in.outOfPlay != 0 || in.hitstun > 0)
        {
            st.sameSideXFrames = 0;
            st.lastStickXSign = 0;
            st.inGuardOnPlatform = 0;
            st.fromDashRun = 0;
            st.fromShieldStun = 0;
            st.guardFrames = 0;
            st.watchingAerial = 0;
            st.prevStatus = in.status;
            return false;
        }

        // Track consecutive frames with stickX on the same non-zero side (UCF.ASM:63-81).
        const s8 xSign = (in.stickX > 0.0f) ? 1 : ((in.stickX < 0.0f) ? -1 : 0);
        if (xSign == 0)
        {
            st.sameSideXFrames = 0;
            st.lastStickXSign = 0;
        }
        else if (xSign == st.lastStickXSign)
        {
            if (st.sameSideXFrames < 255)
            {
                st.sameSideXFrames++;
            }
        }
        else
        {
            st.sameSideXFrames = 1;
            st.lastStickXSign = xSign;
        }

        // Update post-Pass aerial timing watch if active.
        if (st.watchingAerial != 0)
        {
            const s32 dt = in.frame - st.passFrame;
            if (in.status == game::kStatusAttackAir
                || techCoreEventMatches(in.events, in.eventCount, -1, game::kStatusAttackAir))
            {
                st.lastResult.aerialDelayFrames = (dt <= 0) ? 1 : math::clampU8(dt);
                st.watchingAerial = 0;
            }
            else if (dt >= kSdAerialWatchMax || (in.airborne == 0 && in.status != game::kStatusPass))
            {
                st.watchingAerial = 0;
            }
        }

        bool emitted = false;
        const bool evToPass = techCoreEventMatches(in.events, in.eventCount, -1, game::kStatusPass);
        const bool evFromDashToGuard =
            techCoreEventMatches(in.events, in.eventCount, game::kStatusDash, game::kStatusGuardOn)
            || techCoreEventMatches(in.events, in.eventCount, game::kStatusRun, game::kStatusGuardOn);

        // Handle same-frame Dash/Run -> GuardOn -> Pass Shai Drop.
        if (st.inGuardOnPlatform == 0 && in.onPlatform != 0 && evFromDashToGuard
            && (in.status == game::kStatusPass || evToPass))
        {
            st.inGuardOnPlatform = 1;
            st.fromDashRun = 1;
            st.fromShieldStun = 0;
            st.guardFrames = 0;
        }

        if (st.inGuardOnPlatform != 0 && !sdIsGuardStatus(in.status))
        {
            const bool enteredPass = (in.status == game::kStatusPass) || evToPass;
            if (enteredPass)
            {
                const bool ucf = sdUcfWindowActive(st.sameSideXFrames, in.stickX, in.stickY);
                u8 outKind = kSdSuccessBase;
                if (st.fromDashRun != 0 && st.guardFrames <= kSdShaiMaxGuardFrames)
                {
                    outKind = kSdSuccessShai;
                }
                else if (ucf)
                {
                    outKind = kSdSuccessAxeUcf;
                }

                st.lastResult.outcome = outKind;
                st.lastResult.ucfActive = ucf ? 1 : 0;
                st.lastResult.fromShieldStun = st.fromShieldStun;
                st.lastResult.dropDelayFrames = st.guardFrames;
                st.lastResult.aerialDelayFrames = 0;
                st.lastResult.stickXAtDrop = in.stickX;
                st.lastResult.stickYAtDrop = in.stickY;
                st.lastResult.frame = in.frame;

                if (in.status == game::kStatusAttackAir
                    || techCoreEventMatches(
                        in.events, in.eventCount, game::kStatusPass, game::kStatusAttackAir))
                {
                    st.lastResult.aerialDelayFrames = 1;
                    st.watchingAerial = 0;
                }
                else
                {
                    st.watchingAerial = 1;
                    st.passFrame = in.frame;
                }

                st.attempts++;
                st.successes++;
                emitted = true;
            }
            else if (in.onPlatform != 0 && in.stickY <= kSdFailMinDownY)
            {
                u8 failKind = kSdNone;
                if (in.status == game::kStatusEscape
                    || techCoreEventMatches(in.events, in.eventCount, -1, game::kStatusEscape))
                {
                    failKind = kSdFailSpotdodge;
                }
                else if (
                    in.status == game::kStatusEscapeF || in.status == game::kStatusEscapeB
                    || techCoreEventMatches(in.events, in.eventCount, -1, game::kStatusEscapeF)
                    || techCoreEventMatches(in.events, in.eventCount, -1, game::kStatusEscapeB))
                {
                    failKind = kSdFailRoll;
                }
                else if (
                    in.status == game::kStatusGuardOff
                    || techCoreEventMatches(in.events, in.eventCount, -1, game::kStatusGuardOff))
                {
                    failKind = kSdFailGuardOff;
                }

                if (failKind != kSdNone)
                {
                    st.lastResult.outcome = failKind;
                    st.lastResult.ucfActive =
                        sdUcfWindowActive(st.sameSideXFrames, in.stickX, in.stickY) ? 1 : 0;
                    st.lastResult.fromShieldStun = st.fromShieldStun;
                    st.lastResult.dropDelayFrames = st.guardFrames;
                    st.lastResult.aerialDelayFrames = 0;
                    st.lastResult.stickXAtDrop = in.stickX;
                    st.lastResult.stickYAtDrop = in.stickY;
                    st.lastResult.frame = in.frame;
                    st.attempts++;
                    emitted = true;
                }
            }

            st.inGuardOnPlatform = 0;
            st.fromDashRun = 0;
            st.fromShieldStun = 0;
            st.guardFrames = 0;
        }

        if (sdIsGuardStatus(in.status) && in.onPlatform != 0)
        {
            if (st.inGuardOnPlatform == 0)
            {
                st.inGuardOnPlatform = 1;
                st.guardFrames = 0;
                st.fromDashRun =
                    (st.prevStatus == game::kStatusDash || st.prevStatus == game::kStatusRun
                     || evFromDashToGuard)
                        ? 1
                        : 0;
                st.fromShieldStun = (in.status == game::kStatusGuardDamage) ? 1 : 0;
            }
            if (st.guardFrames < 255)
            {
                st.guardFrames++;
            }
            if (in.status == game::kStatusGuardDamage)
            {
                st.fromShieldStun = 1;
            }
        }
        else if (in.onPlatform == 0)
        {
            st.inGuardOnPlatform = 0;
            st.fromDashRun = 0;
            st.fromShieldStun = 0;
            st.guardFrames = 0;
        }

        st.prevStatus = in.status;
        return emitted;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // -------------------------------------------------------------------------
    // Core 3: Edge Cancel, Teeter Cancel, Taunt Cancel, and No-Impact Land (NIL)
    //   - Source/Injects/MoveDef/Edge.asm (Landing 0x16..0x19 -> Fall 0x0E / Ottoto 0x7C).
    //   - Source/Injects/MoveDef/TauntCancel.asm (Dash/Run -> Appeal 0x10C -> Ottoto/Fall).
    //   - Source/Injects/MoveDef/Misc.asm (non-AttackAir vy > -1.0f -> Wait 0x00).
    // -------------------------------------------------------------------------
    static const float kNilVyThreshold = -1.0f;
    static const float kNilNearMissMargin = -1.45f;

    enum EdgeNilConst {
        kEdgeWavelandLag = 10,
        kEdgeDefaultLandingLag = 4
    };

    enum EdgeNilOutcome {
        kEnNone = 0,
        kEnEdgeCancelAerial = 1,
        kEnEdgeCancelWaveland = 2,
        kEnEdgeCancelLanding = 3,
        kEnTeeterCancel = 4,
        kEnTauntCancel = 5,
        kEnNoImpactLand = 6,
        kEnMissNilNear = 7
    };

    struct EdgeNilFrameInput {
        s32 frame;
        s16 status;
        s16 hitstun;
        u8 airborne;
        u8 actionable;
        u8 outOfPlay;
        u8 expectedLandingLag;
        float vy;
        u8 eventCount;
        TechCoreEvent events[kTechCoreMaxEvents];
    };

    struct EdgeNilResult {
        u8 outcome;
        s16 sourceStatus;
        u8 lagFramesSpent;
        u8 lagFramesSaved;
        float vyAtLand;
        float nilMargin;
        s32 frame;
    };

    struct EdgeNilState {
        u8 inLanding;
        s16 landingStatus;
        u8 landingFrames;
        u8 expectedLag;
        u8 inDashTaunt;
        u8 prevAirborne;
        s16 prevStatus;
        float prevVy;
        EdgeNilResult lastResult;
        u32 edgeCancels;
        u32 teeterCancels;
        u32 tauntCancels;
        u32 nils;
    };

    inline void edgeNilReset(EdgeNilState& st)
    {
        memset(&st, 0, sizeof(st));
        st.prevStatus = -1;
        st.landingStatus = -1;
    }

    inline bool enIsLandingStatus(s16 status)
    {
        return status == game::kStatusLanding || status == game::kStatusLandingLight
               || status == game::kStatusLandingAttackAir
               || status == game::kStatusLandingFallSpecial;
    }

    inline bool enIsNilEligibleAirStatus(s16 status)
    {
        // Misc.asm:628-630 explicitly excludes AttackAir (0x33).
        return status == game::kStatusJump || status == game::kStatusJumpAerial
               || status == game::kStatusFly || status == game::kStatusFall
               || status == game::kStatusFallAerial;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    inline bool edgeNilStep(EdgeNilState& st, const EdgeNilFrameInput& in)
    {
        if (in.outOfPlay != 0 || in.hitstun > 0)
        {
            st.inLanding = 0;
            st.landingStatus = -1;
            st.landingFrames = 0;
            st.expectedLag = 0;
            st.inDashTaunt = 0;
            st.prevAirborne = 0;
            st.prevStatus = in.status;
            st.prevVy = in.vy;
            return false;
        }

        bool emitted = false;

        // 0. Check 0-frame same-frame Edge Cancel / Teeter Cancel via events[] (e.g. Landing* -> Fall/Ottoto).
        if (st.inLanding == 0 && in.eventCount > 0)
        {
            const u8 evN = in.eventCount > kTechCoreMaxEvents ? static_cast<u8>(kTechCoreMaxEvents) : in.eventCount;
            for (u8 i = 0; i < evN; i++)
            {
                const s16 evPrev = in.events[i].prev;
                const s16 evSt = in.events[i].status;
                if (!enIsLandingStatus(evPrev))
                {
                    continue;
                }
                const bool evFall = (evSt == game::kStatusFall);
                const bool evTeeter = (evSt == game::kStatusOttoto || evSt == game::kStatusOttotoWait);
                if (!evFall && !evTeeter)
                {
                    continue;
                }
                const u8 expLag = (in.expectedLandingLag > 0)
                                      ? in.expectedLandingLag
                                      : static_cast<u8>((evPrev == game::kStatusLandingFallSpecial)
                                                            ? kEdgeWavelandLag
                                                            : kEdgeDefaultLandingLag);
                u8 outKind = kEnTeeterCancel;
                if (evFall)
                {
                    if (evPrev == game::kStatusLandingAttackAir)
                    {
                        outKind = kEnEdgeCancelAerial;
                    }
                    else if (evPrev == game::kStatusLandingFallSpecial)
                    {
                        outKind = kEnEdgeCancelWaveland;
                    }
                    else
                    {
                        outKind = kEnEdgeCancelLanding;
                    }
                    st.edgeCancels++;
                }
                else
                {
                    st.teeterCancels++;
                }
                st.lastResult.outcome = outKind;
                st.lastResult.sourceStatus = evPrev;
                st.lastResult.lagFramesSpent = 0;
                st.lastResult.lagFramesSaved = expLag;
                st.lastResult.vyAtLand = 0.0f;
                st.lastResult.nilMargin = 0.0f;
                st.lastResult.frame = in.frame;
                emitted = true;
                break;
            }
        }

        // 1. Check Edge Cancel / Teeter Cancel out of active landing lag.
        if (st.inLanding != 0 && !enIsLandingStatus(in.status))
        {
            const bool toFall = (in.status == game::kStatusFall)
                                || techCoreEventMatches(in.events, in.eventCount, -1, game::kStatusFall);
            const bool toTeeter =
                (in.status == game::kStatusOttoto || in.status == game::kStatusOttotoWait
                 || techCoreEventMatches(in.events, in.eventCount, -1, game::kStatusOttoto));

            if ((toFall || toTeeter) && st.landingFrames < st.expectedLag)
            {
                u8 outKind = kEnTeeterCancel;
                if (toFall)
                {
                    if (st.landingStatus == game::kStatusLandingAttackAir)
                    {
                        outKind = kEnEdgeCancelAerial;
                    }
                    else if (st.landingStatus == game::kStatusLandingFallSpecial)
                    {
                        outKind = kEnEdgeCancelWaveland;
                    }
                    else
                    {
                        outKind = kEnEdgeCancelLanding;
                    }
                    st.edgeCancels++;
                }
                else
                {
                    st.teeterCancels++;
                }

                st.lastResult.outcome = outKind;
                st.lastResult.sourceStatus = st.landingStatus;
                st.lastResult.lagFramesSpent = st.landingFrames;
                st.lastResult.lagFramesSaved = static_cast<u8>(st.expectedLag - st.landingFrames);
                st.lastResult.vyAtLand = 0.0f;
                st.lastResult.nilMargin = 0.0f;
                st.lastResult.frame = in.frame;
                emitted = true;
            }
            st.inLanding = 0;
            st.landingStatus = -1;
            st.landingFrames = 0;
            st.expectedLag = 0;
        }

        // 2. Check Taunt Cancel (Dash/Run -> Appeal -> Ottoto/Fall).
        if (st.inDashTaunt != 0 && in.status != game::kStatusAppeal
            && in.status != game::kStatusSmashAppeal)
        {
            const bool toTeeterOrFall =
                in.status == game::kStatusOttoto || in.status == game::kStatusOttotoWait
                || in.status == game::kStatusFall
                || techCoreEventMatches(in.events, in.eventCount, game::kStatusAppeal, game::kStatusOttoto)
                || techCoreEventMatches(in.events, in.eventCount, game::kStatusAppeal, game::kStatusFall);
            if (toTeeterOrFall)
            {
                st.lastResult.outcome = kEnTauntCancel;
                st.lastResult.sourceStatus = game::kStatusAppeal;
                st.lastResult.lagFramesSpent = 0;
                st.lastResult.lagFramesSaved = 0;
                st.lastResult.vyAtLand = 0.0f;
                st.lastResult.nilMargin = 0.0f;
                st.lastResult.frame = in.frame;
                st.tauntCancels++;
                emitted = true;
            }
            st.inDashTaunt = 0;
        }

        // 3. Check No-Impact Land (NIL) and near-miss NIL on non-AttackAir touchdown.
        if (!emitted && st.prevAirborne != 0 && in.airborne == 0 && enIsNilEligibleAirStatus(st.prevStatus)
            && !techCoreEventMatches(in.events, in.eventCount, game::kStatusAttackAir, in.status))
        {
            const bool enteredWait =
                (in.status == game::kStatusWait)
                || techCoreEventMatches(in.events, in.eventCount, -1, game::kStatusWait);
            if (enteredWait && st.prevVy > kNilVyThreshold)
            {
                st.lastResult.outcome = kEnNoImpactLand;
                st.lastResult.sourceStatus = st.prevStatus;
                st.lastResult.lagFramesSpent = 0;
                st.lastResult.lagFramesSaved = kEdgeDefaultLandingLag;
                st.lastResult.vyAtLand = st.prevVy;
                st.lastResult.nilMargin = st.prevVy - kNilVyThreshold;
                st.lastResult.frame = in.frame;
                st.nils++;
                emitted = true;
            }
            else if (
                (in.status == game::kStatusLanding || in.status == game::kStatusLandingLight)
                && st.prevVy <= kNilVyThreshold && st.prevVy >= kNilNearMissMargin)
            {
                st.lastResult.outcome = kEnMissNilNear;
                st.lastResult.sourceStatus = st.prevStatus;
                st.lastResult.lagFramesSpent = kEdgeDefaultLandingLag;
                st.lastResult.lagFramesSaved = 0;
                st.lastResult.vyAtLand = st.prevVy;
                st.lastResult.nilMargin = st.prevVy - kNilVyThreshold;
                st.lastResult.frame = in.frame;
                emitted = true;
            }
        }

        // 4. Arm / advance landing or dash-taunt state.
        if (enIsLandingStatus(in.status))
        {
            if (st.inLanding == 0 || st.landingStatus != in.status)
            {
                st.inLanding = 1;
                st.landingStatus = in.status;
                st.landingFrames = 1;
                if (in.expectedLandingLag > 0)
                {
                    st.expectedLag = in.expectedLandingLag;
                }
                else if (in.status == game::kStatusLandingFallSpecial)
                {
                    st.expectedLag = kEdgeWavelandLag;
                }
                else
                {
                    st.expectedLag = kEdgeDefaultLandingLag;
                }
            }
            else if (st.landingFrames < 255)
            {
                st.landingFrames++;
            }
        }

        if (in.status == game::kStatusAppeal && st.inDashTaunt == 0)
        {
            if (st.prevStatus == game::kStatusDash || st.prevStatus == game::kStatusRun
                || techCoreEventMatches(in.events, in.eventCount, game::kStatusDash, game::kStatusAppeal)
                || techCoreEventMatches(in.events, in.eventCount, game::kStatusRun, game::kStatusAppeal))
            {
                st.inDashTaunt = 1;
            }
        }

        st.prevAirborne = in.airborne;
        st.prevStatus = in.status;
        st.prevVy = in.vy;
        return emitted;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // -------------------------------------------------------------------------
    // Core 4: Meteor Cancel
    //   - Source/Injects/MoveDef/MeteorCancel.asm, Misc.asm, Constants.asm,
    //     Knockback.asm, RSBE01.TXT: 16f non-hitlag delay (LA-Basic[57]),
    //     40f early-press lockout (LA-Basic[83]), RA-Bit[18] meteor flag,
    //     below-tumble DamageAir (0x44), and wall bounce (0x47) preservation.
    // -------------------------------------------------------------------------
    static const float kMcUpBStickY = 0.55f;
    static const float kMcTapJumpStickY = 0.70f;

    enum MeteorCancelConst {
        kMcVarDelay = 0x10000039,
        kMcVarUpBLockout = 0x10000053,
        kMcVarMeteorBit = 0x22000012,
        kMcStatusWallBounce = 0x47,
        kMcDelayFrames = 16,
        kMcLockoutFrames = 40,
        kMcBtnJump = 1u << 2,
        kMcBtnSpecial = 1u << 1
    };

    enum MeteorCancelOutcome {
        kMcNone = 0,
        kMcSuccessJump = 1,
        kMcSuccessUpB = 2,
        kMcFailEarlyLockout = 3,
        kMcFailExpired = 4
    };

    struct MeteorCancelFrameInput {
        s32 frame;
        s16 status;
        s16 hitlag;
        s16 hitstun;
        u8 airborne;
        u8 outOfPlay;
        u8 meteorFlag;
        u8 hasLiveDelay;
        s32 laBasic57;
        float vy;
        float stickY;
        u32 buttons;
        u32 triggerButtons;
        u8 eventCount;
        TechCoreEvent events[kTechCoreMaxEvents];
    };

    struct MeteorCancelResult {
        u8 outcome;
        u8 belowTumble;
        u8 hitWallBounce;
        u8 cancelFrame;
        u8 earlyByFrames;
        s16 hitstunSaved;
        s32 frame;
    };

    struct MeteorCancelState {
        u8 active;
        u8 belowTumble;
        u8 hitWallBounce;
        u8 lockedOut;
        u8 attemptCounted;
        u8 delayRemaining;
        u8 openFrames;
        u8 lockoutRemaining;
        s16 prevHitstun;
        s16 prevStatus;
        float prevStickY;
        MeteorCancelResult lastResult;
        u32 attempts;
        u32 successes;
    };

    inline void meteorCancelReset(MeteorCancelState& st)
    {
        memset(&st, 0, sizeof(st));
        st.prevStatus = -1;
    }

    inline bool mcIsArmableDamageStatus(s16 status)
    {
        return status == game::kStatusDamageAir || status == game::kStatusDamageFly
               || status == game::kStatusDamageFlyRoll;
    }

    inline bool mcIsMeteorDamageStatus(s16 status)
    {
        return mcIsArmableDamageStatus(status) || status == kMcStatusWallBounce;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    inline bool meteorCancelStep(MeteorCancelState& st, const MeteorCancelFrameInput& in)
    {
        bool emitted = false;

        // 1. Arm on meteor-flagged DamageAir / DamageFly / DamageFlyRoll with hitstun.
        if (st.active == 0)
        {
            if (in.outOfPlay == 0 && in.meteorFlag != 0 && in.hitstun > 0
                && mcIsArmableDamageStatus(in.status))
            {
                st.active = 1;
                st.belowTumble = (in.status == game::kStatusDamageAir) ? 1 : 0;
                st.hitWallBounce = 0;
                st.lockedOut = 0;
                st.attemptCounted = 0;
                st.lockoutRemaining = 0;
                st.openFrames = 0;
                st.delayRemaining = (in.hasLiveDelay != 0) ? math::clampU8(in.laBasic57)
                                                           : static_cast<u8>(kMcDelayFrames);
            }
            else
            {
                st.prevHitstun = in.hitstun;
                st.prevStatus = in.status;
                st.prevStickY = in.stickY;
                return false;
            }
        }

        // 2. Check KO / out-of-play expiration.
        if (in.status == game::kStatusDead || in.outOfPlay != 0
            || techCoreEventMatches(in.events, in.eventCount, -1, game::kStatusDead))
        {
            st.lastResult.outcome = kMcFailExpired;
            st.lastResult.belowTumble = st.belowTumble;
            st.lastResult.hitWallBounce = st.hitWallBounce;
            st.lastResult.cancelFrame = 0;
            st.lastResult.earlyByFrames = 0;
            st.lastResult.hitstunSaved = 0;
            st.lastResult.frame = in.frame;
            if (st.attemptCounted == 0)
            {
                st.attempts++;
                st.attemptCounted = 1;
            }
            st.active = 0;
            st.prevHitstun = in.hitstun;
            st.prevStatus = in.status;
            st.prevStickY = in.stickY;
            return true;
        }

        // 3. Check successful Jump or Up-B Meteor Cancel.
        const bool enteredJump =
            in.status == game::kStatusJumpAerial || in.status == game::kStatusFly
            || techCoreEventMatches(in.events, in.eventCount, -1, game::kStatusJumpAerial)
            || techCoreEventMatches(in.events, in.eventCount, -1, game::kStatusFly);
        const bool enteredUpB =
            in.status == game::kStatusSpecialHi
            || techCoreEventMatches(in.events, in.eventCount, -1, game::kStatusSpecialHi);

        if (enteredJump || enteredUpB)
        {
            const s16 saved = (in.hitstun > 0) ? in.hitstun : st.prevHitstun;
            if (st.lockedOut == 0 && st.delayRemaining == 0 && saved > 0)
            {
                st.lastResult.outcome = enteredUpB ? kMcSuccessUpB : kMcSuccessJump;
                st.lastResult.belowTumble = st.belowTumble;
                st.lastResult.hitWallBounce = st.hitWallBounce;
                st.lastResult.cancelFrame =
                    (st.openFrames < 255) ? static_cast<u8>(st.openFrames + 1) : 255;
                st.lastResult.earlyByFrames = 0;
                st.lastResult.hitstunSaved = saved;
                st.lastResult.frame = in.frame;
                if (st.attemptCounted == 0)
                {
                    st.attempts++;
                    st.attemptCounted = 1;
                }
                st.successes++;
                emitted = true;
            }
            st.active = 0;
            st.prevHitstun = in.hitstun;
            st.prevStatus = in.status;
            st.prevStickY = in.stickY;
            return emitted;
        }

        // 4. Non-damage exit (landed or hitstun wore off into tumble/fall).
        if (!mcIsMeteorDamageStatus(in.status))
        {
            st.active = 0;
            st.prevHitstun = in.hitstun;
            st.prevStatus = in.status;
            st.prevStickY = in.stickY;
            return false;
        }

        // 5. Wall bounce preserves the 16f countdown (Knockback.asm:268-281).
        if (in.status == kMcStatusWallBounce)
        {
            st.hitWallBounce = 1;
        }

        // 6. Advance timers only on non-hitlag frames.
        if (in.hitlag <= 0)
        {
            if (st.lockedOut != 0 && st.lockoutRemaining > 0)
            {
                st.lockoutRemaining--;
                if (st.lockoutRemaining == 0)
                {
                    st.lockedOut = 0;
                }
            }

            if (in.hasLiveDelay != 0)
            {
                const u8 prevDelay = st.delayRemaining;
                st.delayRemaining = math::clampU8(in.laBasic57);
                if (prevDelay == 0 && st.delayRemaining == 0 && st.openFrames < 255)
                {
                    st.openFrames++;
                }
            }
            else if (st.delayRemaining > 0)
            {
                st.delayRemaining--;
            }
            else if (st.openFrames < 255)
            {
                st.openFrames++;
            }

            // Detect early Jump or Up+B trigger while delay > 0 -> 40f lockout.
            if (st.delayRemaining > 0)
            {
                const bool jumpTrig =
                    ((in.triggerButtons & kMcBtnJump) != 0)
                    || (in.stickY >= kMcTapJumpStickY && st.prevStickY < kMcTapJumpStickY);
                const bool upBTrig =
                    ((in.triggerButtons & kMcBtnSpecial) != 0) && (in.stickY >= kMcUpBStickY);
                if (jumpTrig || upBTrig)
                {
                    if (st.lockedOut == 0)
                    {
                        st.lockedOut = 1;
                        st.lockoutRemaining = kMcLockoutFrames;
                        st.lastResult.outcome = kMcFailEarlyLockout;
                        st.lastResult.belowTumble = st.belowTumble;
                        st.lastResult.hitWallBounce = st.hitWallBounce;
                        st.lastResult.cancelFrame = 0;
                        st.lastResult.earlyByFrames = st.delayRemaining;
                        st.lastResult.hitstunSaved = 0;
                        st.lastResult.frame = in.frame;
                        if (st.attemptCounted == 0)
                        {
                            st.attempts++;
                            st.attemptCounted = 1;
                        }
                        emitted = true;
                    }
                    else
                    {
                        st.lockoutRemaining = kMcLockoutFrames;
                    }
                }
            }
        }

        st.prevHitstun = in.hitstun;
        st.prevStatus = in.status;
        st.prevStickY = in.stickY;
        return emitted;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
}
}
