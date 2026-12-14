#pragma once

#include <cstdio>
#include <string.h>
#include <types.h>

#include "extra/drill_common_core.h"
#include "main/game/status_ids.h"
#include "shared/math_util.h"

// Pure C++03 core engine for Lucario's Aura Sphere Cancel (ASC) drill.
// All statuses, work variables, and 20 eligible subactions verified against
// Project+ 3.2.1 FitLucario.pac. Zero Brawl headers, zero heap allocations.
namespace tm {
namespace extra {
    enum AscConst {
        kAscFtLucario = 0x21,

        // Verified P+ 3.2.1 Lucario action (status) IDs (FitLucario.pac):
        kAscStSpecialNStart = 0x112,  // SpecialNStart / SpecialAirNStart
        kAscStSpecialNHold = 0x117,   // SpecialNHold (cancel opens Frame 1)
        kAscStSpecialNMax = 0x118,    // SpecialNMax (full/super hold; cancel also open)
        kAscStSpecialNShoot = 0x119,  // SpecialNShoot (double-B or full sphere shoot)
        kAscStSpecialNCancel = 0x11E, // SpecialNCancel / SpecialAirNCancel (IASA f7, act f8)

        // Verified work variable IDs:
        kAscVarRaCancelOpen = 0x22000021,   // RA-Bit[33]: 20f MS_HitLoop cancel gate
        kAscVarRaHeldBTrap = 0x22000023,    // RA-Bit[35]: blocks RA-Bit[33] if B held on hit
        kAscVarLaSphereFrames = 0x10000040, // LA-Basic[64]: 0..16
        kAscVarLaSphereLevel = 0x10000041,  // LA-Basic[65]: -1..4 (4 = full sphere)
        kAscVarLaSphereStored = 0x10000042, // LA-Basic[66]: -1..4 (4 = full sphere stored)
        kAscVarLaSphereFull = 0x1200003E,   // LA-Bit[62]: full sphere flag
        kAscVarLaAuraMeter = 0x1100001B,    // LA-Float[27]: 0..120 (ASC costs 0)

        // ipPadButton masks:
        kAscBtnSpecial = 1 << 1, // MASK_SPECIAL (B)
        kAscBtnGuard = 1 << 3,   // MASK_GUARD (L/R)

        kAscMaxEvents = 8,
        kAscMaxDefenders = 4,
        kAscNoFrame = -1,
        kAscHitWindowFrames = 20,  // MS_HitLoop 20-frame non-hitlag cancel gate
        kAscOverchargeFrames = 15, // >= 15f in 0x117/0x118 without cancelling -> Dropped/Early
        kAscIasaWatchTimeout = 45, // max frames to resolve IASA act delay & defender FA
        kAscSubMin = 0x048,
        kAscSubMax = 0x066,
        // Bitmask over [0x048..0x066] (31 bits, exact popcount == 20):
        //   0x048..0x04B (Attack11/12/13/Squat), 0x04E (AttackDash),
        //   0x04F/0x050/0x053 (AttackS3Hi/S/Lw), 0x054 (AttackHi3), 0x055 (AttackLw3),
        //   0x057/0x058/0x05A (AttackS4Hi/S/Lw), 0x05D (AttackHi4), 0x060 (AttackLw4),
        //   0x062..0x066 (AttackAirN/F/B/Hi/Lw).
        kAscEligibleSubMask = 0x7D25B9CFu
    };

    enum AscPhase {
        kAscIdle = 0,
        kAscHitWindow = 1,
        kAscSpecialNStart = 2,
        kAscChargeWindow = 3,
        kAscCancelAnim = 4
    };

    enum AscGrade {
        kAscGradeNone = 0,
        kAscGradePerfect = 1,
        kAscGradeLate = 2,
        kAscGradeEarly = 3,
        kAscGradeDropped = 4
    };

    enum AscFlags {
        kAscFlagNone = 0,
        kAscFlagOnShield = 1 << 0,
        kAscFlagAirborne = 1 << 1,
        kAscFlagRollCancel = 1 << 2,
        kAscFlagHeldBTrap = 1 << 3,
        kAscFlagEarlyShield = 1 << 4,
        kAscFlagDoubleBShoot = 1 << 5,
        kAscFlagFullSphere = 1 << 6,
        kAscFlagOvercharged = 1 << 7,
        kAscFlagInterrupted = 1 << 8,
        kAscFlagHasAdvantage = 1 << 9,
        kAscFlagHasSaved = 1 << 10
    };

    struct AscEvent {
        s16 status;
        s16 prev;
        s16 motionKind;
        u8 airborne;
        u8 pad;
    };

    struct AscDefenderView {
        s8 slot;
        u8 actionable;
        u8 outOfPlay;
        u8 pad;
        s16 status;
        s16 hitlag;
        s16 hitstun;
        s16 shieldStun;
    };

    struct AscFrameInput {
        s32 frame;
        int ftKind;
        s16 status;
        s16 motionKind;
        s16 hitlag;
        s16 prevHitlag;
        s16 hitstun;
        u8 airborne;
        u8 actionable;
        u8 outOfPlay;
        u8 hitDealt;
        u8 shieldDealt;
        s8 targetSlot;
        u8 raBit33;
        u8 raBit35;
        s32 laSphereLevel;
        s32 laSphereStored;
        u8 laSphereFull;
        u8 pad0[3];
        u32 buttons;
        u32 triggerButtons;
        s32 uncancelledActFrame;
        u8 eventCount;
        u8 defenderCount;
        u8 pad1[2];
        AscEvent events[kAscMaxEvents];
        AscDefenderView defenders[kAscMaxDefenders];
    };

    struct AscResult {
        u8 grade;
        u8 pad0;
        u16 flags;
        s16 timingDelta;
        s16 holdFrames;
        s16 startFrames;
        s16 bCancelDelay;
        s16 iasaActDelay;
        s16 totalAscFrames;
        s16 frameAdvantage;
        s16 framesSaved;
        s16 sourceMotionKind;
        s32 eventFrame;
    };

    struct AscState {
        u8 phase;
        u8 onShield;
        u8 entryAirborne;
        u8 sawHeldBTrap;
        u8 fullSphereAtEntry;
        u8 sawFreshBInStart;
        u8 isRollCancel;
        u8 completedThisFrame;
        u8 advantageResolvedThisFrame;
        s8 defenderSlot;
        s16 sourceMotionKind;
        s32 hitFrame;
        s32 hitlagFrames;
        s32 postHitlagWindowFrames;
        s32 specialNStartFrame;
        s32 earlyShieldFrame;
        s32 chargeStartFrame;
        s32 cancelStartFrame;
        s32 attackerActFrame;
        s32 defenderActFrame;
        s32 uncancelledActFrame;
        u32 prevButtons;
        DrillStats stats;
        u32 lateCount;
        u32 earlyCount;
        u32 droppedCount;
        AscResult last;
    };

    inline bool ascIsEligibleSubaction(s32 motionKind)
    {
        if (motionKind < kAscSubMin || motionKind > kAscSubMax)
        {
            return false;
        }
        return ((kAscEligibleSubMask >> static_cast<u32>(motionKind - kAscSubMin)) & 1u) != 0u;
    }

    inline bool ascIsFullSphere(s32 laBasic65, s32 laBasic66, u8 laBit62)
    {
        // Verified P+ 3.2.1b FitLucario.pac: LA-Basic[65] >= 4 is the authoritative
        // full-sphere check (LA-Bit[62] is ground/air Pass-Frame; LA-Basic[66] has 0 refs).
        (void)laBasic66;
        (void)laBit62;
        return laBasic65 >= 4;
    }

    inline bool ascIsDamageStatus(s16 st)
    {
        return st >= game::kStatusDamage && st <= game::kStatusDamageFlyRoll;
    }

    inline bool ascIsFollowupActStatus(s16 st)
    {
        if (st == game::kStatusWalk || st == game::kStatusDash || st == game::kStatusRun
            || st == game::kStatusJumpSquat || st == game::kStatusJump || st == game::kStatusJumpAerial
            || st == game::kStatusGuardOn || st == game::kStatusEscape || st == game::kStatusEscapeF
            || st == game::kStatusEscapeB || st == game::kStatusEscapeAir)
        {
            return true;
        }
        if ((st >= game::kStatusAttack && st <= game::kStatusAttackAir)
            || (st >= game::kStatusCatch && st <= game::kStatusCatchTurn)
            || (st >= game::kStatusSpecialN && st <= game::kStatusSpecialLw))
        {
            return true;
        }
        return false;
    }

    inline void ascResetTransient(AscState& st)
    {
        st.phase = kAscIdle;
        st.onShield = 0u;
        st.entryAirborne = 0u;
        st.sawHeldBTrap = 0u;
        st.fullSphereAtEntry = 0u;
        st.sawFreshBInStart = 0u;
        st.isRollCancel = 0u;
        st.completedThisFrame = 0u;
        st.advantageResolvedThisFrame = 0u;
        st.defenderSlot = -1;
        st.sourceMotionKind = -1;
        st.hitFrame = kAscNoFrame;
        st.hitlagFrames = 0;
        st.postHitlagWindowFrames = 0;
        st.specialNStartFrame = kAscNoFrame;
        st.earlyShieldFrame = kAscNoFrame;
        st.chargeStartFrame = kAscNoFrame;
        st.cancelStartFrame = kAscNoFrame;
        st.attackerActFrame = kAscNoFrame;
        st.defenderActFrame = kAscNoFrame;
        st.uncancelledActFrame = 0;
    }

    inline void ascReset(AscState& st)
    {
        memset(&st, 0, sizeof(st));
        ascResetTransient(st);
    }

    inline void ascTrackDefender(AscState& st, const AscFrameInput& in)
    {
        if (st.defenderSlot < 0 || st.defenderActFrame != kAscNoFrame || in.frame <= st.hitFrame)
        {
            return;
        }
        int cnt = in.defenderCount > kAscMaxDefenders ? static_cast<int>(kAscMaxDefenders) : static_cast<int>(in.defenderCount);
        for (int i = 0; i < cnt; i++)
        {
            const AscDefenderView& d = in.defenders[i];
            if (d.slot == st.defenderSlot && d.outOfPlay == 0u && d.actionable != 0u
                && d.hitlag == 0 && d.hitstun == 0 && d.shieldStun == 0)
            {
                st.defenderActFrame = in.frame;
                return;
            }
        }
    }

    inline void ascEmitGrade(AscState& st, u8 grade, s16 timingDelta, s16 holdFrames, u16 extraFlags, s32 frame)
    {
        u16 flags = extraFlags;
        if (st.onShield != 0u)
        {
            flags |= kAscFlagOnShield;
        }
        if (st.entryAirborne != 0u)
        {
            flags |= kAscFlagAirborne;
        }
        if (st.isRollCancel != 0u)
        {
            flags |= kAscFlagRollCancel;
        }
        memset(&st.last, 0, sizeof(st.last));
        st.last.grade = grade;
        st.last.flags = flags;
        st.last.timingDelta = timingDelta;
        st.last.holdFrames = holdFrames;
        st.last.startFrames = (st.chargeStartFrame != kAscNoFrame && st.specialNStartFrame != kAscNoFrame)
                                  ? static_cast<s16>(st.chargeStartFrame - st.specialNStartFrame)
                                  : 0;
        st.last.bCancelDelay = static_cast<s16>(st.postHitlagWindowFrames);
        st.last.sourceMotionKind = st.sourceMotionKind;
        st.last.eventFrame = frame;

        drillStatsRecord(st.stats, grade == kAscGradePerfect);
        if (grade == kAscGradeLate)
        {
            st.lateCount++;
        }
        else if (grade == kAscGradeEarly)
        {
            st.earlyCount++;
        }
        else if (grade == kAscGradeDropped)
        {
            st.droppedCount++;
        }
        st.completedThisFrame = 1u;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    inline bool ascStep(AscState& st, const AscFrameInput& in)
    {
        st.completedThisFrame = 0u;
        st.advantageResolvedThisFrame = 0u;

        u32 rising = in.triggerButtons != 0u ? in.triggerButtons : (in.buttons & ~st.prevButtons);
        bool guardEdge = (rising & kAscBtnGuard) != 0u;
        bool specialEdge = (rising & kAscBtnSpecial) != 0u;

        if (in.ftKind != kAscFtLucario || in.outOfPlay != 0u)
        {
            ascResetTransient(st);
            st.prevButtons = in.buttons;
            return false;
        }

        if ((in.hitstun > 0 || ascIsDamageStatus(in.status))
            && (st.phase == kAscSpecialNStart || st.phase == kAscChargeWindow))
        {
            ascEmitGrade(st, kAscGradeDropped, 0, 0, kAscFlagInterrupted, in.frame);
            ascResetTransient(st);
            st.completedThisFrame = 1u;
            st.prevButtons = in.buttons;
            return true;
        }

        int evCount = in.eventCount > kAscMaxEvents ? static_cast<int>(kAscMaxEvents) : static_cast<int>(in.eventCount);

        // Determine effective initiating subaction across in.motionKind and events[].
        s16 effMotion = in.motionKind;
        if (!ascIsEligibleSubaction(effMotion))
        {
            for (int i = 0; i < evCount; i++)
            {
                if (ascIsEligibleSubaction(in.events[i].motionKind))
                {
                    effMotion = in.events[i].motionKind;
                    break;
                }
            }
        }

        // Phase 0 -> 1: arm on eligible attack hit/shield/RA-Bit[33]/RA-Bit[35].
        // Also allow chaining directly out of kAscCancelAnim once a new eligible hit lands
        // after cancelStartFrame so rapid back-to-back ASCs are never swallowed.
        const bool canChainFromCancel =
            (st.phase == kAscCancelAnim && in.frame > st.cancelStartFrame
             && (st.attackerActFrame != kAscNoFrame || in.actionable != 0u || ascIsFollowupActStatus(in.status)));
        if (st.phase == kAscIdle || canChainFromCancel)
        {
            if (ascIsEligibleSubaction(effMotion)
                && (in.hitDealt != 0u || in.shieldDealt != 0u || in.raBit33 != 0u || in.raBit35 != 0u))
            {
                ascResetTransient(st);
                st.phase = kAscHitWindow;
                st.sourceMotionKind = effMotion;
                st.onShield = in.shieldDealt != 0u ? 1u : 0u;
                st.hitFrame = in.frame;
                st.defenderSlot = in.targetSlot;
                st.fullSphereAtEntry = ascIsFullSphere(in.laSphereLevel, in.laSphereStored, in.laSphereFull) ? 1u : 0u;
                st.uncancelledActFrame = in.uncancelledActFrame;
                if (in.raBit35 != 0u)
                {
                    st.sawHeldBTrap = 1u;
                }
            }
        }

        // Refresh defender actionable tracking on every active frame.
        if (st.phase != kAscIdle)
        {
            ascTrackDefender(st, in);
        }

        // Phase 1: advance hitlag-excluded 20f cancel window & watch for 0x112 entry.
        if (st.phase == kAscHitWindow)
        {
            if (in.raBit35 != 0u)
            {
                st.sawHeldBTrap = 1u;
            }
            if (in.frame > st.hitFrame)
            {
                if (in.hitlag > 0)
                {
                    st.hitlagFrames++;
                }
                else
                {
                    st.postHitlagWindowFrames++;
                }
            }
        }

        // Process ordered status events (handles same-frame 0x112 -> 0x117 -> 0x11E cleanly!).
        bool transitionedThisFrame = false;
        for (int i = 0; i < evCount; i++)
        {
            s16 evSt = in.events[i].status;
            if (st.phase == kAscHitWindow && evSt == kAscStSpecialNStart)
            {
                st.phase = kAscSpecialNStart;
                st.specialNStartFrame = in.frame;
                st.entryAirborne = (in.events[i].airborne != 0u || in.airborne != 0u) ? 1u : 0u;
                st.earlyShieldFrame = kAscNoFrame;
                st.sawFreshBInStart = 0u;
                transitionedThisFrame = true;
                continue;
            }
            if (st.phase == kAscSpecialNStart)
            {
                if (evSt == kAscStSpecialNHold || evSt == kAscStSpecialNMax)
                {
                    st.phase = kAscChargeWindow;
                    st.chargeStartFrame = in.frame;
                    transitionedThisFrame = true;
                    continue;
                }
                if (evSt == kAscStSpecialNShoot)
                {
                    u16 f = (st.fullSphereAtEntry != 0u && st.sawFreshBInStart == 0u)
                                ? static_cast<u16>(kAscFlagFullSphere)
                                : static_cast<u16>(kAscFlagDoubleBShoot);
                    ascEmitGrade(st, kAscGradeDropped, 0, 0, f, in.frame);
                    ascResetTransient(st);
                    st.completedThisFrame = 1u;
                    transitionedThisFrame = true;
                    break;
                }
                if (evSt != kAscStSpecialNStart)
                {
                    ascEmitGrade(st, kAscGradeDropped, 0, 0, 0u, in.frame);
                    ascResetTransient(st);
                    st.completedThisFrame = 1u;
                    transitionedThisFrame = true;
                    break;
                }
            }
            if (st.phase == kAscChargeWindow)
            {
                bool isCancel = (evSt == kAscStSpecialNCancel);
                bool isRoll = (evSt == game::kStatusEscapeF || evSt == game::kStatusEscapeB);
                if (isCancel || isRoll)
                {
                    s16 holdF = static_cast<s16>((in.frame - st.chargeStartFrame) + 1);
                    if (holdF < 1)
                    {
                        holdF = 1;
                    }
                    st.isRollCancel = isRoll ? 1u : 0u;
                    bool freshGuardOnCharge = guardEdge && (in.frame >= st.chargeStartFrame);
                    if (st.earlyShieldFrame != kAscNoFrame && !freshGuardOnCharge)
                    {
                        s16 earlyDelta = static_cast<s16>(-(st.chargeStartFrame - st.earlyShieldFrame));
                        ascEmitGrade(st, kAscGradeEarly, earlyDelta, holdF, kAscFlagEarlyShield, in.frame);
                    }
                    else if (holdF == 1)
                    {
                        ascEmitGrade(st, kAscGradePerfect, 0, 1, 0u, in.frame);
                    }
                    else if (holdF < kAscOverchargeFrames)
                    {
                        ascEmitGrade(st, kAscGradeLate, static_cast<s16>(holdF - 1), holdF, 0u, in.frame);
                    }
                    else
                    {
                        ascEmitGrade(st, kAscGradeDropped, static_cast<s16>(holdF - 1), holdF, kAscFlagOvercharged,
                                     in.frame);
                    }
                    st.phase = kAscCancelAnim;
                    st.cancelStartFrame = in.frame;
                    transitionedThisFrame = true;
                    break;
                }
                if (evSt == kAscStSpecialNShoot)
                {
                    u16 f = st.fullSphereAtEntry != 0u ? static_cast<u16>(kAscFlagFullSphere)
                                                       : static_cast<u16>(kAscFlagDoubleBShoot);
                    ascEmitGrade(st, kAscGradeDropped, 0, static_cast<s16>((in.frame - st.chargeStartFrame) + 1), f,
                                 in.frame);
                    ascResetTransient(st);
                    st.completedThisFrame = 1u;
                    transitionedThisFrame = true;
                    break;
                }
            }
        }

        // Fallback end-of-frame status checks when caller supplies status without events[].
        if (!transitionedThisFrame)
        {
            if (st.phase == kAscHitWindow && in.status == kAscStSpecialNStart)
            {
                st.phase = kAscSpecialNStart;
                st.specialNStartFrame = in.frame;
                st.entryAirborne = in.airborne != 0u ? 1u : 0u;
                st.earlyShieldFrame = kAscNoFrame;
                st.sawFreshBInStart = 0u;
            }
            else if (st.phase == kAscSpecialNStart)
            {
                if (in.status == kAscStSpecialNHold || in.status == kAscStSpecialNMax)
                {
                    st.phase = kAscChargeWindow;
                    st.chargeStartFrame = in.frame;
                }
                else if (in.status == kAscStSpecialNShoot)
                {
                    u16 f = (st.fullSphereAtEntry != 0u && st.sawFreshBInStart == 0u)
                                ? static_cast<u16>(kAscFlagFullSphere)
                                : static_cast<u16>(kAscFlagDoubleBShoot);
                    ascEmitGrade(st, kAscGradeDropped, 0, 0, f, in.frame);
                    ascResetTransient(st);
                    st.completedThisFrame = 1u;
                }
                else if (in.status != kAscStSpecialNStart)
                {
                    ascEmitGrade(st, kAscGradeDropped, 0, 0, 0u, in.frame);
                    ascResetTransient(st);
                    st.completedThisFrame = 1u;
                }
            }
            else if (st.phase == kAscChargeWindow)
            {
                bool isCancel = (in.status == kAscStSpecialNCancel);
                bool isRoll = (in.status == game::kStatusEscapeF || in.status == game::kStatusEscapeB);
                if (isCancel || isRoll)
                {
                    s16 holdF = static_cast<s16>((in.frame - st.chargeStartFrame) + 1);
                    if (holdF < 1)
                    {
                        holdF = 1;
                    }
                    st.isRollCancel = isRoll ? 1u : 0u;
                    bool freshGuardOnCharge = guardEdge && (in.frame >= st.chargeStartFrame);
                    if (st.earlyShieldFrame != kAscNoFrame && !freshGuardOnCharge)
                    {
                        s16 earlyDelta = static_cast<s16>(-(st.chargeStartFrame - st.earlyShieldFrame));
                        ascEmitGrade(st, kAscGradeEarly, earlyDelta, holdF, kAscFlagEarlyShield, in.frame);
                    }
                    else if (holdF == 1)
                    {
                        ascEmitGrade(st, kAscGradePerfect, 0, 1, 0u, in.frame);
                    }
                    else if (holdF < kAscOverchargeFrames)
                    {
                        ascEmitGrade(st, kAscGradeLate, static_cast<s16>(holdF - 1), holdF, 0u, in.frame);
                    }
                    else
                    {
                        ascEmitGrade(st, kAscGradeDropped, static_cast<s16>(holdF - 1), holdF, kAscFlagOvercharged,
                                     in.frame);
                    }
                    st.phase = kAscCancelAnim;
                    st.cancelStartFrame = in.frame;
                }
                else if (in.status == kAscStSpecialNShoot)
                {
                    u16 f = st.fullSphereAtEntry != 0u ? static_cast<u16>(kAscFlagFullSphere)
                                                       : static_cast<u16>(kAscFlagDoubleBShoot);
                    ascEmitGrade(st, kAscGradeDropped, 0, static_cast<s16>((in.frame - st.chargeStartFrame) + 1), f,
                                 in.frame);
                    ascResetTransient(st);
                    st.completedThisFrame = 1u;
                }
            }
        }

        // Per-phase steady-state checks.
        if (st.phase == kAscHitWindow)
        {
            if (in.hitstun > 0 || ascIsDamageStatus(in.status))
            {
                if (st.sawHeldBTrap != 0u)
                {
                    ascEmitGrade(st, kAscGradeDropped, 0, 0, kAscFlagInterrupted, in.frame);
                    ascResetTransient(st);
                    st.completedThisFrame = 1u;
                }
                else
                {
                    ascResetTransient(st);
                }
            }
            else
            {
                bool leftAttack = !ascIsEligibleSubaction(in.motionKind) && in.hitlag == 0 && in.frame > st.hitFrame;
                if (leftAttack || st.postHitlagWindowFrames > kAscHitWindowFrames)
                {
                    if (st.sawHeldBTrap != 0u)
                    {
                        ascEmitGrade(st, kAscGradeEarly, -1, 0, kAscFlagHeldBTrap, in.frame);
                        ascResetTransient(st);
                        st.completedThisFrame = 1u;
                    }
                    else
                    {
                        ascResetTransient(st);
                    }
                }
            }
        }
        else if (st.phase == kAscSpecialNStart)
        {
            if (guardEdge)
            {
                st.earlyShieldFrame = in.frame;
            }
            if (specialEdge && in.frame > st.specialNStartFrame)
            {
                st.sawFreshBInStart = 1u;
            }
        }
        else if (st.phase == kAscChargeWindow)
        {
            s16 holdF = static_cast<s16>((in.frame - st.chargeStartFrame) + 1);
            if (holdF >= kAscOverchargeFrames)
            {
                if (st.earlyShieldFrame != kAscNoFrame)
                {
                    s16 earlyDelta = static_cast<s16>(-(st.chargeStartFrame - st.earlyShieldFrame));
                    ascEmitGrade(st, kAscGradeEarly, earlyDelta, holdF,
                                 static_cast<u16>(kAscFlagEarlyShield | kAscFlagOvercharged), in.frame);
                }
                else
                {
                    ascEmitGrade(st, kAscGradeDropped, static_cast<s16>(holdF - 1), holdF, kAscFlagOvercharged,
                                 in.frame);
                }
                ascResetTransient(st);
                st.completedThisFrame = 1u;
            }
        }
        else if (st.phase == kAscCancelAnim)
        {
            if (in.frame > st.cancelStartFrame)
            {
                if (st.attackerActFrame == kAscNoFrame
                    && (in.actionable != 0u || ascIsFollowupActStatus(in.status)))
                {
                    st.attackerActFrame = in.frame;
                    if (st.specialNStartFrame != kAscNoFrame)
                    {
                        st.last.totalAscFrames = static_cast<s16>(st.attackerActFrame - st.specialNStartFrame);
                    }
                    if (st.uncancelledActFrame > 0)
                    {
                        st.last.framesSaved = static_cast<s16>(st.uncancelledActFrame - st.attackerActFrame);
                        st.last.flags |= kAscFlagHasSaved;
                    }
                }
                if (st.attackerActFrame != kAscNoFrame && st.last.iasaActDelay == 0 && ascIsFollowupActStatus(in.status))
                {
                    st.last.iasaActDelay = static_cast<s16>((in.frame - st.attackerActFrame) + 1);
                }
                if (st.attackerActFrame != kAscNoFrame && st.defenderActFrame != kAscNoFrame
                    && (st.last.flags & kAscFlagHasAdvantage) == 0u)
                {
                    st.last.frameAdvantage = static_cast<s16>(st.defenderActFrame - st.attackerActFrame);
                    st.last.flags |= kAscFlagHasAdvantage;
                    st.advantageResolvedThisFrame = 1u;
                }
                bool done = (st.attackerActFrame != kAscNoFrame && st.last.iasaActDelay > 0
                             && (st.defenderSlot < 0 || (st.last.flags & kAscFlagHasAdvantage) != 0u));
                if (done || (in.frame - st.cancelStartFrame) >= kAscIasaWatchTimeout)
                {
                    u8 comp = st.completedThisFrame;
                    u8 adv = st.advantageResolvedThisFrame;
                    ascResetTransient(st);
                    st.completedThisFrame = comp;
                    st.advantageResolvedThisFrame = adv;
                }
            }
        }

        st.prevButtons = in.buttons;
        return st.completedThisFrame != 0u || st.advantageResolvedThisFrame != 0u;
    }

    inline void ascFormatGrade(const AscResult& r, char* out, int outSize)
    {
        if (out == NULL || outSize <= 0)
        {
            return;
        }
        switch (r.grade)
        {
        case kAscGradePerfect:
            snprintf(out, static_cast<size_t>(outSize), "Perfect 1f");
            break;
        case kAscGradeLate:
            snprintf(out, static_cast<size_t>(outSize), "Late (+%df)", static_cast<int>(r.timingDelta));
            break;
        case kAscGradeEarly:
            if ((r.flags & kAscFlagHeldBTrap) != 0u)
            {
                snprintf(out, static_cast<size_t>(outSize), "Held B");
            }
            else
            {
                int neg = r.timingDelta < 0 ? static_cast<int>(-r.timingDelta) : 1;
                snprintf(out, static_cast<size_t>(outSize), "Early (-%df)", neg);
            }
            break;
        case kAscGradeDropped:
            if ((r.flags & kAscFlagFullSphere) != 0u)
            {
                snprintf(out, static_cast<size_t>(outSize), "Full Sphere");
            }
            else if ((r.flags & kAscFlagDoubleBShoot) != 0u)
            {
                snprintf(out, static_cast<size_t>(outSize), "Shot Sphere");
            }
            else
            {
                snprintf(out, static_cast<size_t>(outSize), "Dropped");
            }
            break;
        default:
            out[0] = '\0';
            break;
        }
        out[outSize - 1] = '\0';
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
}
}
