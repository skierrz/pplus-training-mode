#pragma once

#include <string.h>
#include <types.h>

#include "shared/game/status_ids.h"

// Pure host-testable Floorhug / ASDI-Down and Crouch-Cancel detection, hitstun
// saved, and counter-punish grading core for Project+ 3.2.1. Zero Brawl headers
// so it compiles on both PowerPC (MWCC 4.2) and PC host tests.
//
// Verified P+ 3.2.1 rules:
//   - Crouch-Cancel (Knockback.asm:1-15): 2/3 KB & hitlag ONLY in Squat (0x11)
//     or Squat_Wait (0x12).
//   - ASDI C-Stick priority (DirectionalInfluence.asm:52-88, ButtonPresses.asm:216):
//     evaluated on last hitlag frame with threshold 0.7 (0.49 squared). If
//     LA-Float[34]^2 + LA-Float[35]^2 >= 0.49, C-Stick overrides Control Stick
//     (x = cX * lr, y = cY); else Control Stick if sX^2 + sY^2 >= 0.49.
//   - Floorhug cancel (MoveDef/Hitstun.asm:10-74): Damage_Air (0x44) -> Landing
//     (0x16) with hitstun > 0. Actionable once motionFrame + motionRate >
//     IC-Basic[3074] (Customize_Param_Float_Landing_Frame) + 0.01f (view.cpp:284).
//   - Hitstun Saved = max(0, hitstunAtLanding - (floor(landingFrame) + 1)).
namespace tm {
namespace extra {

    enum CrouchCancelOutcome {
        kCcDetNone = 0,
        kCcDetCrouchCancel = 1,       // wasCrouching && 0x44 -> 0x16 with hitstun > 0
        kCcDetStandingAsdiDown = 2, // !wasCrouching && 0x44 -> 0x16 with hitstun > 0
        kCcDetGroundedCc = 3,             // wasCrouching && 0x43 without 0x44
        kCcDetAsdiDownGroundTech = 4,     // (0x45 || 0x46) && asdiDown && Passive (0x60/0x61)
        kCcDetBrokenTumble = 5,           // (0x45 || 0x46) without ground tech
        kCcDetMissedAsdiDown = 6          // 0x44 without frame-1 cancel into 0x16
    };

    enum CrouchCancelDetPhase {
        kCcDetPhaseIdle = 0,
        kCcDetPhaseInHit = 1,      // waiting for hitlag end + outcome classification
        kCcDetPhasePunishWatch = 2 // watching post-Landing / post-Damage counter-action & true punish
    };

    enum {
        kCcDetMaxEvents = 8,
        kCcDetMaxAttackers = 8,
        kCcDetTumbleTechWindow = 6,
        kCcDetPunishWatchTimeout = 45
    };

    struct CcDetEvent {
        s16 status;
        s16 prev;
    };

    struct CcDetAttackerView {
        s8 slot;
        s16 status;
        s16 hitlag;
        s16 hitstun;
        u8 actionable;
        u8 outOfPlay;
    };

    struct CrouchCancelFrameInput {
        s32 frame;
        s16 status;
        s16 hitlag;
        s16 prevHitlag;
        s16 hitstun;
        s16 prevHitstun;
        u8 airborne;
        u8 actionable;
        u8 hitReceived;
        u8 shieldReceived;
        u8 hitDealt;
        s8 hitDealtTarget;
        s8 attackerSlot; // from tracker lastReceived.other on hitReceived (-1 if unknown)
        u8 outOfPlay;
        float lr;
        float stickX;
        float stickY;
        float cStickX;      // LA-Float[34] (C-Stick Relative X)
        float cStickY;      // LA-Float[35] (C-Stick Y)
        float motionFrame;  // soMotionModule::getFrame()
        float motionRate;   // soMotionModule::getRate()
        float landingFrame; // IC-Basic[3074] Customize_Param_Float_Landing_Frame
        u8 eventCount;
        CcDetEvent events[kCcDetMaxEvents];
        u8 attackerCount;
        CcDetAttackerView attackers[kCcDetMaxAttackers];
    };

    struct AsdiEval {
        u8 hasAsdi;
        u8 fromCStick;
        u8 asdiDown;
        float effX;
        float effY;
    };

    struct CrouchCancelResult {
        u8 outcome;           // CrouchCancelOutcome
        u8 wasCrouching;      // Squat (0x11) or Squat_Wait (0x12) before hit
        u8 asdiDown;          // 1 if effective ASDI Y < 0 on last hitlag frame
        u8 asdiFromCStick;    // 1 if C-Stick won priority (>= 0.7 radius)
        u8 trueCounterPunish; // 1 if counter-attack/grab connected before attacker actionable
        s16 hitstunAtLanding;
        s16 hitstunSaved;     // max(0, hitstunAtLanding - (floor(landingFrame) + 1))
        s16 punishActFrame;   // 1 = frame-perfect counter-action (0 if none yet)
        float effectiveAsdiX;
        float effectiveAsdiY;
        float landingFrame;
        s32 frame;
    };

    struct CrouchCancelState {
        u8 phase;
        s16 prevFrameStatus;
        // Per-hit transient tracking.
        s16 preHitStatus;
        u8 wasCrouching;
        u8 sawDamage43;
        u8 sawDamage44;
        u8 sawTumble;
        u8 asdiSampled;
        AsdiEval asdi;
        s8 attackerSlot;
        u8 attackerBecameActionable;
        s32 postHitlagFrames;
        // Punish watch tracking.
        u8 punishSourceLanding; // 1 = Landing (0x16), 0 = Damage (0x43)
        s32 firstActionableFrame;
        u8 counterActionStarted;
        s32 punishWatchStart;
        // Totals & last result.
        u32 hitCount;
        u32 cancelCount;
        u32 truePunishCount;
        u8 completedThisFrame;
        CrouchCancelResult last;
    };

    inline s32 ccDetFloorInt(float v)
    {
        if (!(v >= -1000000.0f && v <= 1000000.0f))
        {
            return v > 0.0f ? 1000000 : (v < 0.0f ? -1000000 : 0);
        }
        s32 i = static_cast<s32>(v);
        return (v < 0.0f && static_cast<float>(i) != v) ? (i - 1) : i;
    }

    inline bool ccDetDamageStatus(s16 s)
    {
        return s >= game::kStatusDamage && s <= game::kStatusDamageFlyRoll;
    }

    inline bool ccDetCrouchStatus(s16 s)
    {
        return s == game::kStatusSquat || s == game::kStatusSquatWait;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    inline bool ccDetCounterActionStatus(s16 s)
    {
        return s == game::kStatusDash || s == game::kStatusTurnDash || s == game::kStatusJumpSquat
               || s == game::kStatusJumpAerial || s == game::kStatusFly || s == game::kStatusGuardOn
               || (s >= game::kStatusEscape && s <= game::kStatusEscapeAir)
               || (s >= game::kStatusAttack && s <= game::kStatusCatchDash)
               || (s >= game::kStatusSpecialN && s < game::kStatusFinal);
    }

    // Exact P+ 3.2.1 ASDI stick evaluation (DirectionalInfluence.asm:52-88):
    // C-Stick takes priority over Control Stick if cX^2 + cY^2 >= 0.49 (0.7^2).
    static inline AsdiEval ccDetEvalAsdi(float cStickX, float cStickY, float stickX, float stickY, float lr)
    {
        const float kThresholdSq = 0.49f; // 0.7f * 0.7f (IC-Basic[3173])
        AsdiEval out;
        memset(&out, 0, sizeof(out));
        const float cSq = cStickX * cStickX + cStickY * cStickY;
        if (cSq >= kThresholdSq)
        {
            out.hasAsdi = 1;
            out.fromCStick = 1;
            out.effX = cStickX * (lr < 0.0f ? -1.0f : 1.0f);
            out.effY = cStickY;
            out.asdiDown = (cStickY < 0.0f) ? 1 : 0;
            return out;
        }
        const float sSq = stickX * stickX + stickY * stickY;
        if (sSq >= kThresholdSq)
        {
            out.hasAsdi = 1;
            out.fromCStick = 0;
            out.effX = stickX;
            out.effY = stickY;
            out.asdiDown = (stickY < 0.0f) ? 1 : 0;
            return out;
        }
        return out;
    }

    inline s16 ccDetComputeHitstunSaved(s16 hitstunAtLanding, float landingFrame)
    {
        if (hitstunAtLanding <= 0)
        {
            return 0;
        }
        s32 lagFrames = ccDetFloorInt(landingFrame) + 1;
        if (lagFrames < 1)
        {
            lagFrames = 1;
        }
        s32 saved = static_cast<s32>(hitstunAtLanding) - lagFrames;
        return saved > 0 ? static_cast<s16>(saved) : 0;
    }

    inline const CcDetAttackerView* ccDetFindAttacker(const CrouchCancelFrameInput& in, s8 slot)
    {
        if (slot < 0)
        {
            return NULL;
        }
        const int n = in.attackerCount < kCcDetMaxAttackers ? in.attackerCount : kCcDetMaxAttackers;
        for (int i = 0; i < n; i++)
        {
            if (in.attackers[i].slot == slot)
            {
                return &in.attackers[i];
            }
        }
        return NULL;
    }

    inline void crouchCancelReset(CrouchCancelState& st)
    {
        memset(&st, 0, sizeof(st));
        st.prevFrameStatus = -1;
        st.preHitStatus = -1;
        st.attackerSlot = -1;
        st.firstActionableFrame = -1;
        st.punishWatchStart = -1;
        st.last.frame = -1;
    }

    inline void ccDetEmitOutcome(CrouchCancelState& st, u8 outcome, s16 hitstunAtLand, float landingFrame, s32 frame,
                              bool startPunishWatch, bool sourceLanding)
    {
        st.hitCount++;
        if (outcome == kCcDetCrouchCancel || outcome == kCcDetStandingAsdiDown)
        {
            st.cancelCount++;
        }
        st.completedThisFrame = 1;
        st.last.outcome = outcome;
        st.last.wasCrouching = st.wasCrouching;
        st.last.asdiDown = st.asdi.asdiDown;
        st.last.asdiFromCStick = st.asdi.fromCStick;
        st.last.trueCounterPunish = 0;
        st.last.hitstunAtLanding = hitstunAtLand;
        st.last.hitstunSaved =
            (outcome == kCcDetCrouchCancel || outcome == kCcDetStandingAsdiDown)
                ? ccDetComputeHitstunSaved(hitstunAtLand, landingFrame)
                : 0;
        st.last.punishActFrame = 0;
        st.last.effectiveAsdiX = st.asdi.effX;
        st.last.effectiveAsdiY = st.asdi.effY;
        st.last.landingFrame = landingFrame;
        st.last.frame = frame;

        if (startPunishWatch)
        {
            st.phase = kCcDetPhasePunishWatch;
            st.punishSourceLanding = sourceLanding ? 1 : 0;
            st.firstActionableFrame = -1;
            st.counterActionStarted = 0;
            st.punishWatchStart = frame;
        }
        else
        {
            st.phase = kCcDetPhaseIdle;
        }
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    inline bool crouchCancelStep(CrouchCancelState& st, const CrouchCancelFrameInput& in)
    {
        st.completedThisFrame = 0;
        if (in.outOfPlay)
        {
            st.phase = kCcDetPhaseIdle;
            st.prevFrameStatus = in.status;
            return false;
        }

        const int evCount = in.eventCount < kCcDetMaxEvents ? in.eventCount : kCcDetMaxEvents;

        // Start a fresh hit cycle on every unshielded hit received.
        if (in.hitReceived && !in.shieldReceived)
        {
            s16 preSt = st.prevFrameStatus;
            for (int k = 0; k < evCount; k++)
            {
                if (ccDetDamageStatus(in.events[k].status))
                {
                    preSt = in.events[k].prev;
                    break;
                }
            }
            st.phase = kCcDetPhaseInHit;
            st.preHitStatus = preSt;
            st.wasCrouching = ccDetCrouchStatus(preSt) ? 1 : 0;
            st.sawDamage43 = 0;
            st.sawDamage44 = 0;
            st.sawTumble = 0;
            st.asdiSampled = 0;
            memset(&st.asdi, 0, sizeof(st.asdi));
            st.attackerSlot = in.attackerSlot;
            st.attackerBecameActionable = 0;
            st.postHitlagFrames = 0;
            st.firstActionableFrame = -1;
            st.counterActionStarted = 0;
        }

        if (st.phase == kCcDetPhaseInHit)
        {
            // Track attacker actionability across hitlag/endlag so trueCounterPunish is accurate.
            const CcDetAttackerView* atk = ccDetFindAttacker(in, st.attackerSlot);
            if (atk != NULL && atk->actionable && atk->hitlag == 0 && atk->hitstun == 0)
            {
                st.attackerBecameActionable = 1;
            }

            // Record all damage statuses and transitions seen during this hit.
            bool saw44To16 = false;
            bool sawPassive = (in.status == game::kStatusPassive || in.status == game::kStatusPassiveFb);
            if (in.status == game::kStatusDamage)
            {
                st.sawDamage43 = 1;
            }
            else if (in.status == game::kStatusDamageAir)
            {
                st.sawDamage44 = 1;
            }
            else if (in.status == game::kStatusDamageFly || in.status == game::kStatusDamageFlyRoll)
            {
                st.sawTumble = 1;
            }
            for (int k = 0; k < evCount; k++)
            {
                const s16 s = in.events[k].status;
                const s16 prev = in.events[k].prev;
                if (s == game::kStatusDamage)
                {
                    st.sawDamage43 = 1;
                }
                else if (s == game::kStatusDamageAir)
                {
                    st.sawDamage44 = 1;
                }
                else if (s == game::kStatusDamageFly || s == game::kStatusDamageFlyRoll)
                {
                    st.sawTumble = 1;
                }
                else if (s == game::kStatusLanding && prev == game::kStatusDamageAir)
                {
                    st.sawDamage44 = 1;
                    saw44To16 = true;
                }
                else if (s == game::kStatusPassive || s == game::kStatusPassiveFb)
                {
                    sawPassive = true;
                }
            }

            // Sample ASDI input on the last hitlag frame (cur.hitlag == 1 or prev.hitlag == 1).
            // On cur.hitlag == 1, capture the held stick; on prev.hitlag == 1 (the 1 -> 0 tick
            // where P+ execStop evaluates ASDI), update if an active stick is present or if not
            // yet sampled.
            if (in.hitlag == 1 || in.prevHitlag == 1)
            {
                AsdiEval ev = ccDetEvalAsdi(in.cStickX, in.cStickY, in.stickX, in.stickY, in.lr);
                if (!st.asdiSampled || ev.hasAsdi || in.hitlag == 1)
                {
                    st.asdi = ev;
                    st.asdiSampled = 1;
                }
            }
            else if (!st.asdiSampled && in.hitlag == 0)
            {
                st.asdi = ccDetEvalAsdi(in.cStickX, in.cStickY, in.stickX, in.stickY, in.lr);
                st.asdiSampled = 1;
            }

            // Classify once hitlag ends (or immediately if 0x44 -> 0x16 already fired).
            if (in.hitlag == 0 || saw44To16)
            {
                st.postHitlagFrames++;
                if (st.sawTumble)
                {
                    if (sawPassive && st.asdi.asdiDown)
                    {
                        ccDetEmitOutcome(st, kCcDetAsdiDownGroundTech, 0, in.landingFrame, in.frame, false, false);
                    }
                    else if (in.status == game::kStatusDown || in.status == game::kStatusDamageFall
                             || st.postHitlagFrames >= kCcDetTumbleTechWindow
                             || (in.hitstun == 0 && !sawPassive))
                    {
                        ccDetEmitOutcome(st, kCcDetBrokenTumble, 0, in.landingFrame, in.frame, false, false);
                    }
                }
                else if (st.sawDamage44)
                {
                    s16 hsAtLand = in.hitstun > 0 ? in.hitstun : in.prevHitstun;
                    if (saw44To16 && hsAtLand > 0)
                    {
                        u8 outcome = st.wasCrouching ? static_cast<u8>(kCcDetCrouchCancel)
                                                     : static_cast<u8>(kCcDetStandingAsdiDown);
                        ccDetEmitOutcome(st, outcome, hsAtLand, in.landingFrame, in.frame, true, true);
                    }
                    else if (st.postHitlagFrames >= 2 || (in.status != game::kStatusDamageAir && !saw44To16))
                    {
                        ccDetEmitOutcome(st, kCcDetMissedAsdiDown, 0, in.landingFrame, in.frame, false, false);
                    }
                }
                else if (st.sawDamage43)
                {
                    if (st.wasCrouching)
                    {
                        ccDetEmitOutcome(st, kCcDetGroundedCc, in.hitstun, in.landingFrame, in.frame, true, false);
                    }
                    else
                    {
                        // Standing grounded Damage (0x43) without crouch: missed CC/Floorhug.
                        ccDetEmitOutcome(st, kCcDetMissedAsdiDown, 0, in.landingFrame, in.frame, false, false);
                    }
                }
                else
                {
                    st.phase = kCcDetPhaseIdle;
                }
            }
        }

        // Punish execution grading after CC Floorhug, Standing Floorhug, or Grounded CC.
        if (st.phase == kCcDetPhasePunishWatch)
        {
            // Detect whether defender started a counter-action on this frame.
            bool startedAction = false;
            bool grabPulled = (in.status == game::kStatusCatchPull || in.status == game::kStatusCatchDashPull);
            for (int k = 0; k < evCount; k++)
            {
                const s16 s = in.events[k].status;
                if (ccDetCounterActionStatus(s))
                {
                    startedAction = true;
                }
                if (s == game::kStatusCatchPull || s == game::kStatusCatchDashPull)
                {
                    grabPulled = true;
                }
            }

            if (st.firstActionableFrame < 0)
            {
                if (st.punishSourceLanding)
                {
                    if (startedAction)
                    {
                        st.firstActionableFrame = in.frame;
                    }
                    else if (in.status == game::kStatusLanding && in.motionRate > 0.0f)
                    {
                        // view.cpp:284-288 & docs/internals.md:519-524:
                        // Landing opens interrupts on the frame where motionFrame advances
                        // past landingFrame + 0.01f.
                        if (in.motionFrame > in.landingFrame + 0.01f)
                        {
                            st.firstActionableFrame = in.frame;
                        }
                        else if (in.motionFrame + in.motionRate > in.landingFrame + 0.01f)
                        {
                            st.firstActionableFrame = in.frame + 1;
                        }
                    }
                    else if (in.status != game::kStatusLanding && in.actionable)
                    {
                        st.firstActionableFrame = in.frame;
                    }
                }
                else
                {
                    // Grounded CC in Damage (0x43): actionable when hitstun reaches 0.
                    if (startedAction || (in.hitstun == 0 && in.hitlag == 0 && in.actionable))
                    {
                        st.firstActionableFrame = in.frame;
                    }
                }
            }

            if (!st.counterActionStarted && startedAction)
            {
                s32 base = st.firstActionableFrame >= 0 ? st.firstActionableFrame : in.frame;
                s32 actFrame = in.frame - base + 1;
                if (actFrame < 1)
                {
                    actFrame = 1;
                }
                st.counterActionStarted = 1;
                st.last.punishActFrame = static_cast<s16>(actFrame);
            }

            // True Counter-Punish: defender's counter-attack/grab connects BEFORE attacker
            // becomes actionable again after the initiating attack!
            const CcDetAttackerView* atk = ccDetFindAttacker(in, st.attackerSlot);
            bool hitConnected = (in.hitDealt && (st.attackerSlot < 0 || in.hitDealtTarget == st.attackerSlot))
                                || grabPulled;
            if (hitConnected && !st.attackerBecameActionable)
            {
                st.last.trueCounterPunish = 1;
                st.truePunishCount++;
                st.phase = kCcDetPhaseIdle;
            }
            else
            {
                if (atk != NULL && atk->actionable && atk->hitlag == 0 && atk->hitstun == 0)
                {
                    st.attackerBecameActionable = 1;
                }
                if (in.frame - st.punishWatchStart >= kCcDetPunishWatchTimeout)
                {
                    st.phase = kCcDetPhaseIdle;
                }
                else if (st.attackerBecameActionable && st.counterActionStarted
                         && in.frame - st.punishWatchStart >= 15)
                {
                    st.phase = kCcDetPhaseIdle;
                }
            }
        }

        st.prevFrameStatus = in.status;
        return st.completedThisFrame != 0;
    }
}
}
