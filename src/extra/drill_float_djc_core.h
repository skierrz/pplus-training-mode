#pragma once

#include <string.h>
#include <types.h>

#include "extra/drill_common_core.h"
#include "shared/game/status_ids.h"

// Pure P+ 3.2.1 Hover / Float-Cancel and Double-Jump Cancel (DJC) detection,
// grading, and telemetry core (no Brawl headers; host-testable on PC).
//
// Ground-truth P+ 3.2.1 references:
// - Fighter kinds: lib/BrawlHeaders/Brawl/Include/ft/ft_entry.h and
//   Source/ProjectM/CloneEngine.asm:50-55 (Yoshi=0x04, Ness=0x0A, Peach=0x0C,
//   Lucas=0x1A, Mewtwo=0x26).
// - Peach float (0x11E): FitPeach.pac entry 0x11E @ 0x23504, CIL @ 0x11398
//   (LA-Bit[62]=0x1200003E, RA-Basic[2]=0x20000002 up to 150f). Float aerials
//   change subaction to Attack_Air_N..Lw (0x62..0x66) inside status 0x11E and
//   land into Landing (0x16) on ground contact (float cancel).
// - Mewtwo hover (0x120): FitMewtwo.pac entry 0x120 @ 0x10C60, CIL @ 0x284A4
//   (LA-Bit[97]=0x12000061, LA-Bit[115]=0x12000073, RA-Basic[2]=0x20000002 up
//   to 60f; hover exit transitions to 0x11E then Fall 0x0E). Hover aerials
//   change subaction to 0x62..0x66 inside 0x120 and land into Landing (0x16).
// - DJC: Source/Project+/Physics.asm:134-264 (RA-Bit[33]=0x22000021 on
//   Jump_Aerial 0x0C -> Attack_Air 0x33).
namespace tm {
namespace extra {
    enum FloatDjcConst {
        kDrillFtYoshi = 0x04,
        kDrillFtNess = 0x0A,
        kDrillFtPeach = 0x0C,
        kDrillFtGanondorf = 0x14,
        kDrillFtLucas = 0x1A,
        kDrillFtMewtwo = 0x26,

        kFdStPeachFloat = 0x11E,
        kFdStMewtwoHoverExit = 0x11E,
        kFdStMewtwoHover = 0x120,

        kFdMotionAttackAirN = 0x62,
        kFdMotionAttackAirLw = 0x66,

        kFdVarPeachFloatUsed = 0x1200003E,    // LA-Bit[62]
        kFdVarMewtwoHoverActive = 0x12000061, // LA-Bit[97]
        kFdVarMewtwoHoverUsed = 0x12000073,   // LA-Bit[115]
        kFdVarGanonFloatCount = 0x10000062,  // LA-Basic[98] (Dead Man's Float frames)
        kFdVarFloatFrames = 0x20000002,       // RA-Basic[2]
        kFdVarDjcBit = 0x22000021,            // RA-Bit[33]

        kFdMaxEvents = 8,
        kFdNoFrame = -1,
        kFdDroppedFloatWindow = 24,
        kFdActGiveUp = 30,
        kFdDjcInstantMax = 2,
        kFdDjcLowRisingMax = 6
    };

    enum FcOutcome {
        kFcNone = 0,
        kFcSuccess = 1,
        kFcMissFullLag = 2,
        kFcMissLCancel = 3
    };

    enum FcTechKind {
        kFcTechFloat = 0,
        kFcTechHover = 1,
        kFcTechDeadMansFloat = 2
    };

    enum DjcGrade {
        kDjcNone = 0,
        kDjcInstant = 1,
        kDjcLowRising = 2,
        kDjcLate = 3
    };

    enum DjcLandOutcome {
        kDjcLandPending = 0,
        kDjcLandAutocancel = 1,
        kDjcLandLCancelOk = 2,
        kDjcLandLCancelMiss = 3,
        kDjcLandAirborneEnd = 4
    };

    struct FloatDjcStatusEvent {
        s16 status;
        s16 prev;
        s16 motionKind;
        s16 lCancel;
        u8 airborne;
    };

    struct FloatDjcInput {
        s32 frame;
        int ftKind;
        s16 status;
        s16 motionKind;
        s16 hitlag;
        s16 hitstun;
        u8 airborne;
        u8 actionable;
        u8 hoverActive;   // Mewtwo LA-Bit[97] (or 0 for others)
        u8 floatUsed;     // Peach LA-Bit[62] / Mewtwo LA-Bit[115]
        u8 djcBit;        // P+ RA-Bit[33]
        u8 autoLCancelActive; // P+ Auto L-Cancel rule active
        s32 floatRem;     // RA-Basic[2] frames remaining
        float y;
        float vy;
        u8 eventCount;
        FloatDjcStatusEvent events[kFdMaxEvents];
    };

    struct FloatDjcStats {
        u32 fcAttempts;
        u32 fcSuccesses;
        u32 fcStreak;
        u32 fcBestStreak;
        u32 djcAttempts;
        u32 djcInstant;
        u32 djcStreak;
        u32 djcBestStreak;
        s16 bestActFrame; // lowest nonzero actOoFcFrame / actOoHcFrame, 0 if none
    };

    struct FloatDjcResult {
        // Latest Float / Hover Cancel landing result.
        u8 fcOutcome;           // FcOutcome
        u8 fcIsHover;           // 0 = Peach Float / Ganon DMF, 1 = Mewtwo Hover
        u8 fcTechKind;          // FcTechKind (0 = Float, 1 = Hover, 2 = Dead Man's Float)
        u8 fcLandingLCancelled; // for kFcMissFullLag: 1 if L-cancelled
        s16 fcDurationFrames;
        s16 fcAerialFrame;      // 1-based float/hover frame when aerial began
        s16 fcActFrame;         // 1-based first actionable frame out of 0x16/0x17
        s16 fcMotionKind;       // 0x62..0x66
        s32 fcEventFrame;       // tracker frame of landing
        float fcEntryY;
        float fcMinY;

        // Latest DJC result.
        u8 djcGrade;            // DjcGrade
        u8 djcLandOutcome;      // DjcLandOutcome
        u8 djcLandedClean;      // 1 if autocancelled or L-cancelled
        u8 djcHadBit33;         // 1 if RA-Bit[33] was set
        s16 djcFrame;           // f_aerial - f_jumpAerial + 1 (1 = instant)
        s16 djcMotionKind;      // aerial motionKind
        s32 djcEventFrame;      // tracker frame of DJC start
        float djcVyBefore;
        float djcVyAfter;
        float djcHeight;
    };

    struct FloatDjcSlot {
        int lastFtKind;

        // Float / Hover transient tracking.
        bool inFloat;
        bool isHover;
        bool groundedFloatStatus;
        bool floatAerialActive;
        bool floatAerialVia33;
        bool droppedFloatAerial;
        s32 floatStartFrame;
        s32 floatAerialStartFrame;
        s32 droppedFloatFrame;
        s16 floatAerialMotion;
        s16 floatDuration;
        float floatEntryY;
        float minFloatY;

        // Act-out-of-FC/HC transient tracking (after 0x16/0x17 landing).
        bool fcActArmed;
        s32 fcActLandFrame;
        s32 fcActFirstFrame;

        // DJC transient tracking.
        bool inJumpAerial;
        bool djcLandingArmed;
        bool djcVySamplePending;
        bool jumpAerialSawBit33;
        s32 jumpAerialStartFrame;
        s32 djcStartFrame;
        float prevVy;
        bool havePrevVy;

        FloatDjcStats stats;
        FloatDjcResult last;
    };

    inline bool isFloatCapable(int ftKind)
    {
        return ftKind == kDrillFtPeach || ftKind == kDrillFtMewtwo || ftKind == kDrillFtGanondorf;
    }

    inline u8 floatTechKindFor(const FloatDjcSlot& st)
    {
        if (st.last.fcTechKind == kFcTechHover || st.last.fcIsHover != 0)
        {
            return kFcTechHover;
        }
        if (st.last.fcTechKind == kFcTechDeadMansFloat || st.lastFtKind == kDrillFtGanondorf)
        {
            return kFcTechDeadMansFloat;
        }
        return kFcTechFloat;
    }

    inline int floatDjcTimingPointerCell(s16 frameNum, int cellCount = 10)
    {
        if (frameNum < 1)
        {
            return -1;
        }
        int c = static_cast<int>(frameNum) - 1;
        return c >= cellCount ? (cellCount - 1) : c;
    }

    inline bool isDjcCapable(int ftKind)
    {
        return ftKind == kDrillFtYoshi || ftKind == kDrillFtNess || ftKind == kDrillFtPeach
               || ftKind == kDrillFtLucas || ftKind == kDrillFtMewtwo;
    }

    inline int floatStatusFor(int ftKind)
    {
        if (ftKind == kDrillFtPeach)
        {
            return kFdStPeachFloat;
        }
        if (ftKind == kDrillFtMewtwo)
        {
            return kFdStMewtwoHover;
        }
        if (ftKind == kDrillFtGanondorf)
        {
            return game::kStatusSpecialN;
        }
        return -1;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    inline bool isAttackAirMotion(s32 mk)
    {
        return mk >= kFdMotionAttackAirN && mk <= kFdMotionAttackAirLw;
    }

    inline bool isFcLandingStatus(int s)
    {
        return s == game::kStatusLanding || s == game::kStatusLandingLight;
    }

    inline bool isFcActLookThrough(int s)
    {
        return s == game::kStatusWait || s == game::kStatusWalkBrake || s == game::kStatusTurn || s == game::kStatusSquat
               || s == game::kStatusSquatWait || s == game::kStatusSquatRv;
    }

    inline bool isFcActStatus(int s)
    {
        return s == game::kStatusWalk || s == game::kStatusDash || s == game::kStatusTurnDash || s == game::kStatusJumpSquat
               || s == game::kStatusGuardOn || (s >= game::kStatusEscape && s <= game::kStatusEscapeAir)
               || (s >= game::kStatusAttack && s <= game::kStatusCatchDash) || s == game::kStatusPass
               || (s >= game::kStatusSpecialN && s < game::kStatusFinal);
    }

    inline bool isFloatDropAirStatus(int ftKind, int s)
    {
        if (s == game::kStatusFall || s == game::kStatusFallAerial || s == game::kStatusFallSpecial)
        {
            return true;
        }
        return ftKind == kDrillFtMewtwo && s == kFdStMewtwoHoverExit;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    inline bool isHitOrDeadStatus(int s)
    {
        return (s >= game::kStatusDamage && s <= game::kStatusDamageFlyRoll) || s == game::kStatusDead;
    }

    inline u8 classifyDjc(s16 djcFrame)
    {
        if (djcFrame <= kFdDjcInstantMax)
        {
            return kDjcInstant;
        }
        if (djcFrame <= kFdDjcLowRisingMax)
        {
            return kDjcLowRising;
        }
        return kDjcLate;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    // Clears in-flight tracking without erasing cumulative session stats
    // (called on savestate load or fighter change).
    inline void floatDjcResetTransient(FloatDjcSlot& st)
    {
        memset(&st.inFloat, 0, reinterpret_cast<char*>(&st.stats) - reinterpret_cast<char*>(&st.inFloat));
        st.floatStartFrame = kFdNoFrame;
        st.floatAerialStartFrame = kFdNoFrame;
        st.droppedFloatFrame = kFdNoFrame;
        st.floatAerialMotion = -1;
        st.fcActLandFrame = kFdNoFrame;
        st.fcActFirstFrame = kFdNoFrame;
        st.jumpAerialStartFrame = kFdNoFrame;
        st.djcStartFrame = kFdNoFrame;
    }

    inline void floatDjcResetAll(FloatDjcSlot& st)
    {
        memset(&st, 0, sizeof(st));
        st.lastFtKind = -1;
        st.last.fcMotionKind = -1;
        st.last.fcEventFrame = kFdNoFrame;
        st.last.djcMotionKind = -1;
        st.last.djcEventFrame = kFdNoFrame;
        floatDjcResetTransient(st);
    }

    inline void recordFcOutcome(FloatDjcSlot& st, u8 outcome, s32 frame, bool lCancelled)
    {
        drillRecordAttempt(st.stats.fcAttempts, st.stats.fcSuccesses, st.stats.fcStreak, st.stats.fcBestStreak,
                           outcome == kFcSuccess);

        st.last.fcOutcome = outcome;
        st.last.fcIsHover = st.isHover ? 1 : 0;
        st.last.fcTechKind = st.isHover
                                 ? static_cast<u8>(kFcTechHover)
                                 : (st.lastFtKind == kDrillFtGanondorf ? static_cast<u8>(kFcTechDeadMansFloat)
                                                                       : static_cast<u8>(kFcTechFloat));
        st.last.fcLandingLCancelled = lCancelled ? 1 : 0;
        st.last.fcDurationFrames = st.floatDuration > 0 ? st.floatDuration : 1;
        if (st.floatStartFrame != kFdNoFrame && st.floatAerialStartFrame != kFdNoFrame
            && st.floatAerialStartFrame >= st.floatStartFrame)
        {
            st.last.fcAerialFrame = static_cast<s16>(st.floatAerialStartFrame - st.floatStartFrame + 1);
        }
        else
        {
            st.last.fcAerialFrame = 0;
        }
        st.last.fcActFrame = 0;
        st.last.fcMotionKind = st.floatAerialMotion;
        st.last.fcEventFrame = frame;
        st.last.fcEntryY = st.floatEntryY;
        st.last.fcMinY = st.minFloatY;

        st.fcActArmed = (outcome == kFcSuccess);
        st.fcActLandFrame = st.fcActArmed ? frame : kFdNoFrame;
        st.fcActFirstFrame = kFdNoFrame;
    }

    inline void clearFloatFlight(FloatDjcSlot& st)
    {
        st.inFloat = false;
        st.floatAerialActive = false;
        st.floatAerialVia33 = false;
        st.droppedFloatAerial = false;
        st.droppedFloatFrame = kFdNoFrame;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    inline void stepFloatDjc(const FloatDjcInput& in, FloatDjcSlot& st)
    {
        if (st.lastFtKind != -1 && st.lastFtKind != in.ftKind)
        {
            floatDjcResetTransient(st);
        }
        st.lastFtKind = in.ftKind;

        const s32 f = in.frame;
        const bool hit = in.hitstun > 0 || in.hitlag > 0;
        const int floatSt = floatStatusFor(in.ftKind);
        const bool canFloat = floatSt >= 0;
        const bool canDjc = isDjcCapable(in.ftKind);

        // Update act-out-of-FC/HC frame tracking on status events.
        if (st.fcActArmed && hit)
        {
            st.fcActArmed = false;
        }

        // Sample post-DJC velocity one frame after Attack_Air start while still airborne.
        if (st.djcVySamplePending && f > st.djcStartFrame)
        {
            if (in.status == game::kStatusAttackAir && in.airborne != 0)
            {
                st.last.djcVyAfter = in.vy;
            }
            st.djcVySamplePending = false;
        }

        const int evCount = in.eventCount <= kFdMaxEvents ? static_cast<int>(in.eventCount) : kFdMaxEvents;
        for (int k = 0; k < evCount; k++)
        {
            const FloatDjcStatusEvent& e = in.events[k];
            const int s = e.status;
            const int prev = e.prev;

            // --- Act-out-of-FC/HC detection ---
            if (st.fcActArmed && !hit)
            {
                if (isFcActLookThrough(s))
                {
                    if (st.fcActFirstFrame == kFdNoFrame)
                    {
                        st.fcActFirstFrame = f;
                    }
                }
                else if (isFcActStatus(s))
                {
                    if (st.fcActFirstFrame == kFdNoFrame)
                    {
                        st.fcActFirstFrame = f;
                    }
                    s16 actF = static_cast<s16>(f - st.fcActFirstFrame + 1);
                    if (actF < 1)
                    {
                        actF = 1;
                    }
                    st.last.fcActFrame = actF;
                    if (st.stats.bestActFrame == 0 || actF < st.stats.bestActFrame)
                    {
                        st.stats.bestActFrame = actF;
                    }
                    st.fcActArmed = false;
                }
                else if (!isFcLandingStatus(s))
                {
                    st.fcActArmed = false;
                }
            }

            // --- Float / Hover Cancel detection (Peach 0x11E, Mewtwo 0x120, Ganondorf airborne 0x112) ---
            if (canFloat)
            {
                if (s == floatSt)
                {
                    if (in.ftKind == kDrillFtGanondorf && in.airborne == 0 && e.airborne == 0)
                    {
                        // Grounded SpecialN redirects to Dead Man's Volley (0x117); never grade as Dead Man's Float.
                        clearFloatFlight(st);
                        st.groundedFloatStatus = true;
                    }
                    else
                    {
                        st.groundedFloatStatus = false;
                        st.inFloat = true;
                        st.isHover = (in.ftKind == kDrillFtMewtwo);
                        st.floatStartFrame = f;
                        st.floatAerialStartFrame = kFdNoFrame;
                        st.droppedFloatFrame = kFdNoFrame;
                        st.floatAerialActive = false;
                        st.floatAerialVia33 = false;
                        st.droppedFloatAerial = false;
                        st.floatAerialMotion = -1;
                        st.floatDuration = 1;
                        st.floatEntryY = in.y;
                        st.minFloatY = in.y;
                    }
                }
                else if (st.inFloat && prev == floatSt)
                {
                    // Catch same-frame float-aerial -> landing where motionKind on the
                    // status-change event still holds Attack_Air_N..Lw (0x62..0x66).
                    if (!st.floatAerialActive && isAttackAirMotion(e.motionKind))
                    {
                        st.floatAerialActive = true;
                        st.floatAerialStartFrame = f;
                        st.floatAerialMotion = e.motionKind;
                    }

                    if (isFcLandingStatus(s))
                    {
                        if (st.floatAerialActive)
                        {
                            recordFcOutcome(st, kFcSuccess, f, false);
                        }
                        clearFloatFlight(st);
                    }
                    else if (s == game::kStatusLandingAttackAir)
                    {
                        if (st.floatAerialActive)
                        {
                            recordFcOutcome(st, kFcMissFullLag, f, e.lCancel > 0);
                        }
                        clearFloatFlight(st);
                    }
                    else if (s == game::kStatusAttackAir)
                    {
                        // Direct transition 0x11E/0x120 -> 0x33.
                        st.inFloat = false;
                        st.floatAerialActive = true;
                        st.floatAerialVia33 = true;
                        st.droppedFloatAerial = false;
                        st.floatAerialStartFrame = f;
                        st.floatAerialMotion = isAttackAirMotion(in.motionKind) ? in.motionKind : e.motionKind;
                    }
                    else if (isFloatDropAirStatus(in.ftKind, s))
                    {
                        if (st.floatAerialActive)
                        {
                            // Float aerial finished in midair without landing.
                            clearFloatFlight(st);
                        }
                        else
                        {
                            // Dropped float/hover before starting an aerial.
                            st.inFloat = false;
                            st.droppedFloatFrame = f;
                        }
                    }
                    else
                    {
                        clearFloatFlight(st);
                    }
                }
                else if (st.floatAerialVia33)
                {
                    if (isFcLandingStatus(s))
                    {
                        recordFcOutcome(st, kFcSuccess, f, false);
                        clearFloatFlight(st);
                    }
                    else if (s == game::kStatusLandingAttackAir)
                    {
                        // FitGanon.pac SpecialNFuwa (0x1ce) exits 0x112 into normal Attack_Air (0x33)
                        // with no float-cancel; landing in 0x18 succeeds if L-canceled and misses otherwise.
                        if (in.ftKind == kDrillFtGanondorf)
                        {
                            bool lc = e.lCancel > 0 || in.autoLCancelActive != 0u;
                            recordFcOutcome(st, lc ? kFcSuccess : kFcMissLCancel, f, lc);
                        }
                        else
                        {
                            recordFcOutcome(st, kFcMissFullLag, f, e.lCancel > 0 || in.autoLCancelActive != 0u);
                        }
                        clearFloatFlight(st);
                    }
                    else if (s != game::kStatusAttackAir)
                    {
                        clearFloatFlight(st);
                    }
                }
                else if (st.droppedFloatAerial)
                {
                    if (s == game::kStatusLandingAttackAir)
                    {
                        recordFcOutcome(st, kFcMissFullLag, f, e.lCancel > 0);
                        clearFloatFlight(st);
                    }
                    else if (s != game::kStatusAttackAir)
                    {
                        clearFloatFlight(st);
                    }
                }
                else if (st.droppedFloatFrame != kFdNoFrame)
                {
                    if (s == game::kStatusAttackAir && (f - st.droppedFloatFrame) <= kFdDroppedFloatWindow)
                    {
                        // Started aerial after dropping float/hover early.
                        st.droppedFloatAerial = true;
                        st.floatAerialStartFrame = f;
                        st.floatAerialMotion = isAttackAirMotion(in.motionKind) ? in.motionKind : e.motionKind;
                    }
                    else if (!isFloatDropAirStatus(in.ftKind, s))
                    {
                        clearFloatFlight(st);
                    }
                }
            }

            // --- DJC detection (Yoshi, Ness, Peach, Lucas, Mewtwo) ---
            if (canDjc)
            {
                if (st.djcLandingArmed)
                {
                    if (isFcLandingStatus(s))
                    {
                        st.last.djcLandOutcome = kDjcLandAutocancel;
                        st.last.djcLandedClean = 1;
                        st.djcLandingArmed = false;
                    }
                    else if (s == game::kStatusLandingAttackAir)
                    {
                        bool ok = e.lCancel > 0 || in.autoLCancelActive != 0u;
                        st.last.djcLandOutcome = ok ? kDjcLandLCancelOk : kDjcLandLCancelMiss;
                        st.last.djcLandedClean = ok ? 1 : 0;
                        st.djcLandingArmed = false;
                    }
                    else if (s != game::kStatusAttackAir)
                    {
                        st.last.djcLandOutcome = kDjcLandAirborneEnd;
                        st.last.djcLandedClean = 0;
                        st.djcLandingArmed = false;
                    }
                }

                if (s == game::kStatusJumpAerial)
                {
                    st.inJumpAerial = true;
                    st.jumpAerialStartFrame = f;
                    st.jumpAerialSawBit33 = (in.djcBit != 0);
                }
                else if (s == game::kStatusAttackAir && (prev == game::kStatusJumpAerial || st.inJumpAerial))
                {
                    s32 startF = st.jumpAerialStartFrame != kFdNoFrame ? st.jumpAerialStartFrame : f;
                    s16 djcF = static_cast<s16>(f - startF + 1);
                    if (djcF < 1)
                    {
                        djcF = 1;
                    }
                    u8 grade = classifyDjc(djcF);
                    drillRecordAttempt(st.stats.djcAttempts, st.stats.djcInstant, st.stats.djcStreak,
                                       st.stats.djcBestStreak, grade == kDjcInstant);

                    st.last.djcGrade = grade;
                    st.last.djcLandOutcome = kDjcLandPending;
                    st.last.djcLandedClean = 0;
                    st.last.djcHadBit33 = (st.jumpAerialSawBit33 || in.djcBit != 0) ? 1 : 0;
                    st.last.djcFrame = djcF;
                    st.last.djcMotionKind = isAttackAirMotion(in.motionKind) ? in.motionKind : e.motionKind;
                    st.last.djcEventFrame = f;
                    st.last.djcVyBefore = st.havePrevVy ? st.prevVy : in.vy;
                    st.last.djcVyAfter = in.vy;
                    st.last.djcHeight = in.y;

                    st.inJumpAerial = false;
                    st.jumpAerialStartFrame = kFdNoFrame;
                    st.djcLandingArmed = true;
                    st.djcStartFrame = f;
                    st.djcVySamplePending = true;
                }
                else if (st.inJumpAerial && s != game::kStatusJumpAerial)
                {
                    st.inJumpAerial = false;
                    st.jumpAerialStartFrame = kFdNoFrame;
                    st.jumpAerialSawBit33 = false;
                }
            }

            if (isHitOrDeadStatus(s))
            {
                clearFloatFlight(st);
                st.inJumpAerial = false;
                st.djcLandingArmed = false;
                st.djcVySamplePending = false;
                st.fcActArmed = false;
            }
        }

        // Frame-end updates while floating / hovering inside 0x11E (Peach), 0x120 (Mewtwo), or airborne 0x112 (Ganon).
        if (canFloat && in.status == floatSt)
        {
            if (in.ftKind == kDrillFtGanondorf && in.airborne == 0)
            {
                if (!st.inFloat)
                {
                    st.groundedFloatStatus = true;
                }
            }
            else if (!st.inFloat && !st.groundedFloatStatus)
            {
                // Fallback if already in float status without a start event.
                st.inFloat = true;
                st.isHover = (in.ftKind == kDrillFtMewtwo);
                st.floatStartFrame = f;
                st.floatEntryY = in.y;
                st.minFloatY = in.y;
                st.floatDuration = 1;
            }
            else if (st.inFloat)
            {
                if (in.y < st.minFloatY)
                {
                    st.minFloatY = in.y;
                }
                s32 dur = f - st.floatStartFrame + 1;
                if (dur > st.floatDuration)
                {
                    st.floatDuration = static_cast<s16>(dur);
                }
            }
            if (isAttackAirMotion(in.motionKind))
            {
                if (!st.floatAerialActive || st.floatAerialMotion != in.motionKind)
                {
                    st.floatAerialActive = true;
                    st.floatAerialStartFrame = f;
                    st.floatAerialMotion = in.motionKind;
                }
            }
            else if (st.floatAerialActive && in.motionKind >= 0)
            {
                st.floatAerialActive = false;
                st.floatAerialStartFrame = kFdNoFrame;
                st.floatAerialMotion = -1;
            }
        }
        else if (canFloat && in.status != floatSt)
        {
            if (st.inFloat)
            {
                // Left float status without a tracked event (e.g. abrupt reset).
                clearFloatFlight(st);
            }
            st.groundedFloatStatus = false;
        }

        // Keep motionKind updated on float/dropped-float/DJC aerials if status event
        // reported the prior subaction on the entry frame.
        if ((st.floatAerialVia33 || st.droppedFloatAerial) && in.status == game::kStatusAttackAir
            && !isAttackAirMotion(st.floatAerialMotion) && isAttackAirMotion(in.motionKind))
        {
            st.floatAerialMotion = in.motionKind;
        }
        if (st.djcLandingArmed && in.status == game::kStatusAttackAir
            && !isAttackAirMotion(st.last.djcMotionKind) && isAttackAirMotion(in.motionKind))
        {
            st.last.djcMotionKind = in.motionKind;
        }

        // Track RA-Bit[33] while inside Jump_Aerial (0x0C).
        if (st.inJumpAerial && in.status == game::kStatusJumpAerial && in.djcBit != 0)
        {
            st.jumpAerialSawBit33 = true;
        }

        // Expire dropped-float window if grounded or timed out.
        if (st.droppedFloatFrame != kFdNoFrame && !st.droppedFloatAerial)
        {
            if (in.airborne == 0 || (f - st.droppedFloatFrame) > kFdDroppedFloatWindow)
            {
                st.droppedFloatFrame = kFdNoFrame;
            }
        }

        // Frame-end status reconciliation: prevent event-buffer overflow (>8 changes/frame)
        // from leaking stale float-aerial or DJC landing latches onto a future unrelated landing.
        if (in.airborne == 0 && in.status != game::kStatusAttackAir && !isFcLandingStatus(in.status)
            && in.status != game::kStatusLandingAttackAir)
        {
            if (st.floatAerialVia33 || st.droppedFloatAerial)
            {
                clearFloatFlight(st);
            }
            if (st.djcLandingArmed)
            {
                st.djcLandingArmed = false;
            }
        }

        // Mark first actionable frame during Landing (0x16/0x17) for actOoFcFrame.
        if (st.fcActArmed && !hit)
        {
            if (st.fcActFirstFrame == kFdNoFrame && f != st.fcActLandFrame && in.actionable != 0)
            {
                st.fcActFirstFrame = f;
            }
            if ((st.fcActFirstFrame != kFdNoFrame && (f - st.fcActFirstFrame) > kFdActGiveUp)
                || (f - st.fcActLandFrame) > kFdActGiveUp + 10)
            {
                st.fcActArmed = false;
            }
        }

        st.prevVy = in.vy;
        st.havePrevVy = true;
    }
}
}
