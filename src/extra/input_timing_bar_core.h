#pragma once

#include <string.h>
#include <types.h>

#include "extra/net_alloc.h"
#include "shared/game/status_ids.h"

// Pure host-testable Input Timing Bar core (L-Cancel and Wavedash). Zero Brawl headers so logic compiles identically on PC (`make
// check-host`) and PowerPC (MWCC 4.2).
//
// P+ 3.2.1 ground-truth mechanics:
//  - L-Cancel counter: LA-Basic[90] = 7 on press in Attack_Air (0x33),
//    decrements each non-hitlag frame; > 0 on Landing_Attack_Air (0x18) = hit
//    (Source/Project+/L-Cancel.asm:38-154).
//  - Wavedash 1-frame earlier physics (Source/Project+/Physics.asm:413-597):
//    frame-1 wavedash traverses Jump_Squat (0x0A) -> Jump (0x0B) ->
//    Escape_Air (0x21) -> Landing_Fall_Special (0x19) on a single game frame.
//  - Act-Out: driven by extra::framesUntilActionable() (extra/frame_data.h).
namespace tm {
namespace extra {
    enum TimingBarKind {
        kTbKindNone = 0,
        kTbKindLCancel = 1,
        kTbKindWavedash = 2,
        kTbKindActOut = 3
    };

    enum TimingBarOutcome {
        kTbOutcomeNone = 0,
        kTbOutcomeHit = 1,   // clean L-Cancel / f1 (or 1f late short-hop with grace) Wavedash / Act-Out flash
        kTbOutcomeEarly = 2, // early L-Cancel press expired before landing
        kTbOutcomeLate = 3,  // non-grace 1f-3f late Wavedash (acceptable, cyan/gold)
        kTbOutcomeMiss = 4   // missed L-Cancel / >= 4f late or whiffed Wavedash
    };

    enum TimingBarPhase {
        kTbPhaseHidden = 0,
        kTbPhaseActive = 1,
        kTbPhaseHold = 2
    };

    enum {
        kTbHoldFrames = 240,
        kTbFullBrightFrames = 150,
        kTbSettleFrames = 15,
        kTbFadeOutFrames = 20,
        kTbHitFlashFrames = 4,
        kTbActFlashFrames = 20,
        kTbLcWindowFrames = 7,
        kTbMaxEvents = 8,
        kTbModeOff = 0,
        kTbModeLCancel = 1,
        kTbModeWavedash = 2
    };

    // High-contrast RGBA palette for the Input Timing Bar.
    static const u32 kTbColGreen = 0x22C55EFFu;
    static const u32 kTbColFlashGreen = 0x4ADE80FFu;
    static const u32 kTbColAmber = 0xF59E0BFFu;
    static const u32 kTbColGold = 0xFACC15FFu;
    static const u32 kTbColCyan = 0x38BDF8FFu;
    static const u32 kTbColRed = 0xEF4444FFu;
    static const u32 kTbColNeutral = 0x64748BFFu;

    // Matches kWdPlatformDeltaY in drill_wavedash_core.h: elevation change
    // distinguishing a jump-to-platform waveland from a flat-ground wavedash.
    static const float kTbPlatformDeltaY = 3.0f;

    struct TimingStatusEv {
        s16 status;
        s16 prev;
        s16 lCancel; // LA-Basic[90] sampled at status transition
        u32 flags;   // RA-Bit flags (bit 6 = short-hop flag on Jump transition)
    };

    struct TimingStepInput {
        s32 frame;
        s16 status;
        s16 prevStatus;
        s16 hitlag;
        s16 hitstun;
        float posY;        // fighter world Y position (for platform-waveland Y-delta)
        s16 actIn;         // extra::framesUntilActionable() (-1 if unknown, 0 actionable, >0 lag)
        s16 jumpSquatLen;  // fighter jumpsquat animation length (0 if unknown -> defaults to 4)
        s32 lCancelCounter; // LA-Basic[90] at frame end
        u8 autoLCancel;     // 1 when P+ Auto L-Cancel rule is enabled
        u8 guardEdge;       // 1 on digital L/R/Z press edge this frame
        u8 wdNoShortHopGrace; // 0 = count 1f late short-hop wavedashes as hit (default), 1 = strict f1
        u8 mode;            // main::TimingBarMode
        u8 eventCount;
        TimingStatusEv events[kTbMaxEvents];
    };

    // Visual render state for one fighter on the current frame.
    struct TimingBarView {
        u8 phase;        // TimingBarPhase
        u8 kind;         // TimingBarKind
        u8 outcome;      // TimingBarOutcome
        u8 holdLeft;     // remaining hold frames (when phase == kTbPhaseHold)
        u8 hasZone;      // 1 to draw green target zone band
        u8 isFlash;      // 1 for full-bar Act-Out actionable flash
        float ratio;     // primary fill/cursor ratio in [0, 1]
        float zoneStart; // target zone start in [0, 1]
        float zoneEnd;   // target zone end in [0, 1]
        u32 fillColor;   // RGBA fill color
    };

    struct TimingSlotState {
        // L-Cancel transient & elevated timeline state.
        u8 lcInAerial;
        u8 lcPressed;
        u8 lcEarlyExpired;
        u8 lcPressCount;
        u8 lcHoldPressCount;
        u8 lcLandingListen;
        s16 lcWindowLeft;
        s16 lcEarlyFrames;
        s16 lcHoldLate;
        s32 lcLandFrame;
        s32 lcPressFrames[4];
        s32 lcHoldPressFrames[4];

        // Wavedash transient state (0 idle, 1 squat, 2 jumpAir, 3 escapeAir).
        u8 wdPhase;
        u8 wdShortHop;
        u8 wdPressCount;
        u8 wdHoldPressCount;
        s16 wdSquatFrames;
        s16 wdSquatLen;
        s16 wdHoldSquatLen;
        s32 wdSquatStartFrame;
        s32 wdHoldSquatStartFrame;
        s32 wdAirStartFrame;
        s32 wdHoldAirStartFrame;
        s32 wdPressFrames[4];
        s32 wdHoldPressFrames[4];
        s16 wdDelay;
        float wdStartY;

        // Act-Out transient state.
        u8 actTracking;
        s16 actStatus;
        s16 actPeak;
        s16 actLast;

        // Active hold feedback banner.
        u8 holdKind;
        u8 holdOutcome;
        u8 holdFrames;
        u8 holdMax;
        u8 holdFlash;
        s16 holdDelta;
        float holdRatio;
        u32 holdColor;

        // Sticky last-outcome telemetry for RAM debug block ("TMTM").
        u8 lastKind;
        u8 lastOutcome;
        s16 lastDelta;
        u32 eventCount;
        u32 lCancelHits;
        u32 wavedashHits;
        u32 actOutFlashes;

        // Current frame's resolved render view.
        TimingBarView view;
    };

    inline bool tbOutOfPlay(int s)
    {
        return s == game::kStatusDead || s == game::kStatusRebirth || s == game::kStatusStandby;
    }

    inline int tbWavedashPointerCell(const TimingSlotState& st, int pressIdx)
    {
        if (pressIdx < 0 || pressIdx >= static_cast<int>(st.wdHoldPressCount))
        {
            return 7;
        }
        int js = st.wdHoldSquatLen >= 2 ? static_cast<int>(st.wdHoldSquatLen) : 4;
        s32 airStart = st.wdHoldAirStartFrame > 0 ? st.wdHoldAirStartFrame : (st.wdHoldSquatStartFrame + js);
        int cell = 7 + static_cast<int>(st.wdHoldPressFrames[pressIdx] - airStart);
        if (cell < 0) cell = 0;
        if (cell > 14) cell = 14;
        return cell;
    }

    inline void tbResetSlot(TimingSlotState& st)
    {
        memset(&st, 0, sizeof(st));
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    inline void tbStartHold(TimingSlotState& st, u8 kind, u8 outcome, s16 delta, float ratio, u32 color, u8 frames,
                            u8 flash)
    {
        st.holdKind = kind;
        st.holdOutcome = outcome;
        st.holdDelta = delta;
        st.holdRatio = clampf(ratio, 0.0f, 1.0f);
        st.holdColor = color;
        st.holdFrames = frames;
        st.holdMax = frames;
        st.holdFlash = flash;
        st.lastKind = kind;
        st.lastOutcome = outcome;
        st.lastDelta = delta;
        st.eventCount++;
        if (outcome == kTbOutcomeHit)
        {
            if (kind == kTbKindLCancel) st.lCancelHits++;
            else if (kind == kTbKindWavedash) st.wavedashHits++;
            else if (kind == kTbKindActOut) st.actOutFlashes++;
        }
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    inline float tbHoldAlpha(u8 holdLeft, u8 holdMax, bool frozen)
    {
        if (holdLeft == 0u)
        {
            return 0.0f;
        }
        if (frozen || holdMax == 0u)
        {
            return 1.0f;
        }
        // Short flashes (e.g. ActOut 14-20f): instant 1.0 snap, smooth fade over final 40%.
        if (holdMax <= kTbFullBrightFrames)
        {
            u8 fade = static_cast<u8>((holdMax * 2u) / 5u);
            if (fade < 4u)
            {
                fade = 4u;
            }
            return holdLeft >= fade ? 1.0f : (static_cast<float>(holdLeft) / static_cast<float>(fade));
        }
        // Calm persistence: instant 1f snap at 1.0 for 150f, settle smoothly
        // over 15f to 60% rest, then dissolve monotonically over the final 20f.
        if (holdLeft <= kTbFadeOutFrames)
        {
            return 0.60f * (static_cast<float>(holdLeft) / static_cast<float>(kTbFadeOutFrames));
        }
        u32 elapsed = holdLeft < holdMax ? static_cast<u32>(holdMax - holdLeft) : 0u;
        if (elapsed < kTbFullBrightFrames)
        {
            return 1.0f;
        }
        u32 settle = elapsed - kTbFullBrightFrames;
        if (settle < kTbSettleFrames)
        {
            return 1.0f - 0.40f * (static_cast<float>(settle) / static_cast<float>(kTbSettleFrames));
        }
        return 0.60f;
    }

    inline u32 tbFadeAlpha(u32 rgba, u8 holdLeft, u8 holdMax)
    {
        float scale = tbHoldAlpha(holdLeft, holdMax, false);
        if (scale >= 0.999f)
        {
            return rgba;
        }
        u32 baseA = rgba & 0xFFu;
        u32 a = static_cast<u32>(static_cast<float>(baseA) * scale + 0.5f);
        if (a > baseA)
        {
            a = baseA;
        }
        return (rgba & 0xFFFFFF00u) | (a & 0xFFu);
    }

    inline void tbStepSlot(TimingSlotState& st, const TimingStepInput& in)
    {
        memset(&st.view, 0, sizeof(st.view));
        if (in.mode != kTbModeLCancel && in.mode != kTbModeWavedash)
        {
            st.lcInAerial = 0;
            st.lcLandingListen = 0;
            st.wdPhase = 0;
            st.actTracking = 0;
            st.holdFrames = 0;
            return;
        }

        const bool wantLc = (in.mode == kTbModeLCancel);
        const bool wantWd = (in.mode == kTbModeWavedash);

        if (st.holdFrames > 0)
        {
            st.holdFrames--;
        }

        const bool abortState = (in.hitstun > 0 || tbOutOfPlay(in.status));
        if (abortState)
        {
            st.lcInAerial = 0;
            st.lcPressed = 0;
            st.lcEarlyExpired = 0;
            st.lcLandingListen = 0;
            st.wdPhase = 0;
            st.actTracking = 0;
        }

        const int n = in.eventCount < kTbMaxEvents ? static_cast<int>(in.eventCount) : kTbMaxEvents;

        // ---- 1. L-Cancel tracking (AttackAir 0x33 -> LandingAttackAir 0x18) ----
        bool lcJustTriggered = false;
        if (wantLc && !abortState)
        {
            bool aerial = (st.lcInAerial != 0) || (in.prevStatus == game::kStatusAttackAir);
            for (int k = 0; k < n; k++)
            {
                const TimingStatusEv& e = in.events[k];
                if (e.status == game::kStatusAttackAir)
                {
                    aerial = true;
                    st.lcInAerial = 1;
                    st.lcPressed = 0;
                    st.lcEarlyExpired = 0;
                    st.lcWindowLeft = 0;
                    st.lcEarlyFrames = 0;
                    st.lcPressCount = 0;
                    st.lcLandingListen = 0u;
                }
                else if (e.status == game::kStatusLandingAttackAir && e.prev == game::kStatusAttackAir && aerial)
                {
                    // Same-frame aerial edge-cancel (0x33 -> 0x18 -> 0x0E Fall): never flash a missed/early L-cancel.
                    if (e.lCancel <= 0 && in.status == game::kStatusFall)
                    {
                        st.lcInAerial = 0;
                        st.lcPressed = 0;
                        st.lcEarlyExpired = 0;
                        aerial = false;
                        continue;
                    }
                    st.lcLandFrame = in.frame;
                    st.lcHoldLate = 0;
                    if (in.guardEdge != 0u && st.lcPressCount < 4u)
                    {
                        st.lcPressFrames[st.lcPressCount++] = in.frame;
                    }
                    st.lcHoldPressCount = st.lcPressCount;
                    for (int pi = 0; pi < static_cast<int>(st.lcPressCount); pi++)
                    {
                        st.lcHoldPressFrames[pi] = st.lcPressFrames[pi];
                    }
                    st.lcLandingListen = 1u;
                    if (e.lCancel > 0)
                    {
                        int pf = 8 - e.lCancel;
                        if (pf < 1)
                        {
                            pf = 1;
                        }
                        else if (pf > kTbLcWindowFrames)
                        {
                            pf = kTbLcWindowFrames;
                        }
                        tbStartHold(st, kTbKindLCancel, kTbOutcomeHit, static_cast<s16>(pf),
                                    i2f(pf) / static_cast<float>(kTbLcWindowFrames), kTbColGreen,
                                    kTbHoldFrames, 0);
                    }
                    else if (st.lcPressed != 0)
                    {
                        int early = e.lCancel < 0 ? (1 - e.lCancel) : st.lcEarlyFrames;
                        if (early < 1)
                        {
                            early = 1;
                        }
                        tbStartHold(st, kTbKindLCancel, kTbOutcomeEarly, static_cast<s16>(-early), 1.0f, kTbColAmber,
                                    kTbHoldFrames, 0);
                    }
                    else
                    {
                        tbStartHold(st, kTbKindLCancel, kTbOutcomeMiss, 0, 1.0f, kTbColRed, kTbHoldFrames, 0);
                    }
                    st.lcInAerial = 0;
                    st.lcPressed = 0;
                    st.lcEarlyExpired = 0;
                    aerial = false;
                    lcJustTriggered = true;
                }
                else
                {
                    st.lcInAerial = 0;
                    st.lcPressed = 0;
                    st.lcEarlyExpired = 0;
                    aerial = false;
                }
            }

            if (aerial && in.status == game::kStatusAttackAir)
            {
                st.lcInAerial = 1;
                if (in.guardEdge != 0u && st.lcPressCount < 4u)
                {
                    st.lcPressFrames[st.lcPressCount++] = in.frame;
                }
                if (in.lCancelCounter > 0)
                {
                    int left = in.lCancelCounter > kTbLcWindowFrames ? kTbLcWindowFrames : static_cast<int>(in.lCancelCounter);
                    st.lcPressed = 1;
                    st.lcEarlyExpired = 0;
                    st.lcWindowLeft = static_cast<s16>(left);
                    st.lcEarlyFrames = 0;
                }
                else if (st.lcPressed != 0)
                {
                    st.lcEarlyExpired = 1;
                    st.lcWindowLeft = 0;
                    if (in.hitlag <= 0 && st.lcEarlyFrames < 60)
                    {
                        st.lcEarlyFrames++;
                    }
                }
            }
            else if (in.status != game::kStatusAttackAir)
            {
                st.lcInAerial = 0;
                // Record late L/R/Z presses during Landing_Attack_Air (1..7f after landing)
                // so the player immediately sees "2f Late" instead of generic "Missed".
                if (st.lcLandingListen != 0u && !lcJustTriggered)
                {
                    s32 lateF = in.frame - st.lcLandFrame;
                    if (in.status == game::kStatusLandingAttackAir && lateF >= 1 && lateF <= 7)
                    {
                        if (in.guardEdge != 0u)
                        {
                            if (st.lcHoldPressCount < 4u)
                            {
                                st.lcHoldPressFrames[st.lcHoldPressCount++] = in.frame;
                            }
                            if (st.holdKind == kTbKindLCancel && st.holdOutcome == kTbOutcomeMiss
                                && st.lcHoldLate == 0)
                            {
                                st.lcHoldLate = static_cast<s16>(lateF);
                            }
                        }
                    }
                    else if (lateF > 7 || in.status != game::kStatusLandingAttackAir)
                    {
                        st.lcLandingListen = 0u;
                    }
                }
            }
        }
        else if (!wantLc)
        {
            st.lcInAerial = 0;
            st.lcLandingListen = 0;
        }

        // ---- 2. Wavedash tracking (JumpSquat 0x0A -> Jump 0x0B -> EscapeAir 0x21 -> 0x19) ----
        bool wdEnteredSquat = false;
        if (wantWd && !abortState)
        {
            if (st.wdPhase >= 2 && in.frame < st.wdAirStartFrame)
            {
                st.wdPhase = 0;
            }
            for (int k = 0; k < n; k++)
            {
                const TimingStatusEv& e = in.events[k];
                if (e.status == game::kStatusJumpSquat)
                {
                    st.wdPhase = 1;
                    st.wdShortHop = 0;
                    st.wdStartY = in.posY;
                    st.wdSquatFrames = 1;
                    st.wdSquatLen = (in.jumpSquatLen >= 2 && in.jumpSquatLen <= 12) ? in.jumpSquatLen : 4;
                    st.wdSquatStartFrame = in.frame;
                    st.wdPressCount = 0;
                    st.wdDelay = 0;
                    wdEnteredSquat = true;
                }
                else if (e.status == game::kStatusJump && e.prev == game::kStatusJumpSquat && st.wdPhase == 1)
                {
                    st.wdPhase = 2;
                    st.wdShortHop = (e.flags & (1u << 6)) != 0u ? 1u : 0u;
                    st.wdAirStartFrame = in.frame;
                }
                else if (e.status == game::kStatusEscapeAir && st.wdPhase == 2)
                {
                    if (in.frame < st.wdAirStartFrame)
                    {
                        st.wdPhase = 0;
                    }
                    else
                    {
                        u32 airDelta = static_cast<u32>(in.frame) - static_cast<u32>(st.wdAirStartFrame);
                        if (airDelta <= 12u)
                        {
                            st.wdPhase = 3;
                            st.wdDelay = static_cast<s16>(airDelta + 1u);
                        }
                        else
                        {
                            st.wdPhase = 0;
                        }
                    }
                }
                else if (e.status == game::kStatusLandingFallSpecial && e.prev == game::kStatusEscapeAir && st.wdPhase == 3)
                {
                    float dy = in.posY - st.wdStartY;
                    if (dy < 0.0f)
                    {
                        dy = -dy;
                    }
                    if (dy < kTbPlatformDeltaY)
                    {
                        st.wdHoldSquatStartFrame = st.wdSquatStartFrame;
                        st.wdHoldSquatLen = st.wdSquatLen;
                        st.wdHoldAirStartFrame = st.wdAirStartFrame;
                        st.wdHoldPressCount = st.wdPressCount;
                        for (int pi = 0; pi < static_cast<int>(st.wdPressCount); pi++)
                        {
                            st.wdHoldPressFrames[pi] = st.wdPressFrames[pi];
                        }
                        const bool shGrace = (in.wdNoShortHopGrace == 0u) && (st.wdShortHop != 0u);
                        if (st.wdDelay == 1 || (st.wdDelay == 2 && shGrace))
                        {
                            tbStartHold(st, kTbKindWavedash, kTbOutcomeHit, st.wdDelay, 0.72f, kTbColGreen,
                                        kTbHoldFrames, 0);
                        }
                        else if (st.wdDelay <= 4)
                        {
                            u32 col = st.wdDelay <= 3 ? kTbColCyan : kTbColGold;
                            tbStartHold(st, kTbKindWavedash, kTbOutcomeLate, st.wdDelay, 0.88f, col, kTbHoldFrames, 0);
                        }
                        else
                        {
                            tbStartHold(st, kTbKindWavedash, kTbOutcomeMiss, st.wdDelay, 1.0f, kTbColRed,
                                        kTbHoldFrames, 0);
                        }
                    }
                    st.wdPhase = 0;
                }
                else if (e.prev == game::kStatusEscapeAir && st.wdPhase == 3 && e.status != game::kStatusLandingFallSpecial)
                {
                    if (e.status != game::kStatusItemThrow)
                    {
                        st.wdHoldSquatStartFrame = st.wdSquatStartFrame;
                        st.wdHoldSquatLen = st.wdSquatLen;
                        st.wdHoldAirStartFrame = st.wdAirStartFrame;
                        st.wdHoldPressCount = st.wdPressCount;
                        for (int pi = 0; pi < static_cast<int>(st.wdPressCount); pi++)
                        {
                            st.wdHoldPressFrames[pi] = st.wdPressFrames[pi];
                        }
                        tbStartHold(st, kTbKindWavedash, kTbOutcomeMiss, st.wdDelay, 1.0f, kTbColRed, kTbHoldFrames, 0);
                    }
                    st.wdPhase = 0;
                }
                else if (st.wdPhase == 2 && e.status != game::kStatusJump && e.status != game::kStatusFall)
                {
                    // Normal aerial, special, double jump, or landing without airdodge.
                    st.wdPhase = 0;
                }
                else if (st.wdPhase == 1 && e.status != game::kStatusJumpSquat)
                {
                    st.wdPhase = 0;
                }
            }

            if (st.wdPhase >= 1 && st.wdPhase <= 3 && in.guardEdge != 0u && st.wdPressCount < 4u)
            {
                st.wdPressFrames[st.wdPressCount++] = in.frame;
            }
            if (st.wdPhase == 1)
            {
                if (in.status == game::kStatusJumpSquat)
                {
                    if (!wdEnteredSquat && st.wdSquatFrames < st.wdSquatLen)
                    {
                        st.wdSquatFrames++;
                    }
                }
                else
                {
                    st.wdPhase = 0;
                }
            }
            else if (st.wdPhase == 2)
            {
                if ((in.status != game::kStatusJump && in.status != game::kStatusFall)
                    || in.frame < st.wdAirStartFrame
                    || (static_cast<u32>(in.frame) - static_cast<u32>(st.wdAirStartFrame)) > 10u)
                {
                    st.wdPhase = 0;
                }
            }
            else if (st.wdPhase == 3)
            {
                if (in.status != game::kStatusEscapeAir || in.frame < st.wdAirStartFrame
                    || (static_cast<u32>(in.frame) - static_cast<u32>(st.wdAirStartFrame)) > 60u)
                {
                    st.wdPhase = 0;
                }
            }
        }
        else if (!wantWd)
        {
            st.wdPhase = 0;
        }

        st.actTracking = 0;

        // ---- 3. Resolve render view: keep kTbPhaseHold rock-steady across jumps/aerials ----
        // Never preempt a held result with an unrendered kTbPhaseActive state; only
        // replace the displayed bar when the next completed L-Cancel/Wavedash lands.
        TimingBarView& v = st.view;
        const bool holdMatchesMode =
            (wantLc && st.holdKind == kTbKindLCancel) || (wantWd && st.holdKind == kTbKindWavedash);
        if (st.holdFrames > 0 && holdMatchesMode)
        {
            v.phase = kTbPhaseHold;
            v.kind = st.holdKind;
            v.outcome = st.holdOutcome;
            v.holdLeft = st.holdFrames;
            v.isFlash = st.holdFlash;
            v.ratio = st.holdRatio;
            v.fillColor = tbFadeAlpha(st.holdColor, st.holdFrames, st.holdMax);
        }
    }
}
}
