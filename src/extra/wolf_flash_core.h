#pragma once

#include <types.h>

#include "shared/math_util.h"

// Pure host-testable Project+ 3.2.1 Wolf Flash (SpecialS, status 0x113)
// trajectory, discrete 3-angle Stick-Y selection, shorten checkpoints,
// sweetspot overlap, and post-flash result ghost core. Zero Brawl headers.
//
// Verified against P+ 3.2.1 FitWolf.pac, FitWolfMotionEtc.pac, FT_WOLF.REL,
// and Source/Injects/Fighter/Constants.asm:
//   - Wolf ftKind = 0x2C (44); Side-B status = 0x113 (ground & air)
//   - RA-Int[0] (0x20000000): 0 = Start (18f), 1 = Dash (5f), 2 = End (44f)
//   - Angle chosen on Dash f0 (FitWolf.pac sub_0xee80) via Stick Y vs +/-0.73:
//       UP      (stickY >= +0.73): mulX = 0.7195, mulY = 1.2849 (39.42 deg)
//       NEUTRAL (|stickY| < 0.73): mulX = 1.0000, mulY = 1.0000 (24.71 deg)
//       DOWN    (stickY <= -0.73): mulX = 1.5180, mulY = 0.6956 (11.91 deg)
//   - Base TransN full displacement (CHR0 SpecialS/SpecialAirS f0..f4):
//       (38.9907, 17.9456); shorten fractions f1=0.3252, f2=0.6496, f3=0.9744.
//   - Sweetspot (ConcLoop_0x29fc8, SpecialAirSEnd f0..f1):
//       15%, 361 deg, BKB 35, KBG 102, Bone 11 (HipN) local (0, 2, 0),
//       unscaled air-End world offset (+1.904*lr, +4.723), radius 6.25.
namespace tm {
namespace extra {
    enum WolfFlashAngle {
        kWolfAngleUp = 0,
        kWolfAngleNeutral = 1,
        kWolfAngleDown = 2,
        kWolfAngleCount = 3
    };

    enum {
        kWolfFtKind = 0x2C,
        kWolfFlashStatus = 0x113,
        kWolfRaIntPhase = 0x20000000,
        kWolfRaFloatMulX = 0x210003D5, // RA-Flt[981] -> ftKineticEnergyMotion +0x38
        kWolfRaFloatMulY = 0x210003D7, // RA-Flt[983] -> ftKineticEnergyMotion +0x40
        kWolfRaBitSweetHit = 0x2200001C, // RA-Bit[28] -> set on sweetspot hit (SpecialAirSHit 0x051)
        kWolfGhostFrames = 45,
        kWolfGhostFadeFrames = 18
    };

    // Named physics constants so live Dolphin calibration adjustments stay 1-line.
    static const float kWolfStickYThresh = 0.73f;
    static const float kWolfModelScale = 1.225f;
    static const float kWolfBaseTransDx = 38.9907f;
    static const float kWolfBaseTransDy = 17.9456f;
    static const float kWolfShortenFrac1 = 0.3252f;
    static const float kWolfShortenFrac2 = 0.6496f;
    static const float kWolfSweetFwdOff = 1.904f;
    static const float kWolfSweetUpOff = 4.723f;
    static const float kWolfSweetRadius = 6.25f;
    static const float kWolfBeamOriginY = 5.5f;
    static const float kWolfOppBodyHalfH = 7.0f;
    static const float kWolfOppHurtMargin = 4.0f;
    static const float kWolfMissDeltaMaxDist = 48.0f;

    struct WolfFlashRay {
        float originX, originY; // visual beam start (Wolf chest)
        float endX, endY;       // predicted Wolf TopN dash endpoint
        float tick1X, tick1Y;   // ~33% shorten checkpoint along beam
        float tick2X, tick2Y;   // ~65% shorten checkpoint along beam
        float perpX, perpY;     // unit perpendicular for shorten tick marks
        float sweetX, sweetY;   // sweetspot center at dash endpoint
        float sweetR;           // sweetspot radius in world units
    };

    struct WolfFlashGhost {
        bool active;
        bool hitConnected;
        bool hasOppDelta;
        u8 angle;
        u8 framesLeft;
        float startX, startY;
        float sweetX, sweetY, sweetR;
        float oppX, oppY;
    };

    struct WolfFlashFrameInput {
        bool valid;
        bool outOfPlay;
        s16 status;
        s32 phase;      // RA-Int[0] (0 Start, 1 Dash, 2 End)
        float x, y;     // Wolf TopN world position
        float lrSign;   // +1 or -1
        float stickY;   // [-1, +1]
        float mulX;     // RA-Flt[981] during Dash (0 if unavailable)
        float mulY;     // RA-Flt[983] during Dash
        bool sweetHit;  // RA-Bit[28] sweetspot hit-cancel flag
        bool hasOpp;
        float oppX, oppY; // closest opponent TopN world pos
    };

    struct WolfFlashSlot {
        bool inFlash;
        bool dashStarted;
        bool ghostCaptured;
        bool hitDuringFlash;
        u8 angle;
        u8 lastPhase;
        float dashStartX, dashStartY;
        float lastEndX, lastEndY;
        float lastDx, lastDy;
        WolfFlashGhost ghost;
    };

    inline void wolfFlashResetSlot(WolfFlashSlot& s)
    {
        s.inFlash = false;
        s.dashStarted = false;
        s.ghostCaptured = false;
        s.hitDuringFlash = false;
        s.angle = kWolfAngleNeutral;
        s.lastPhase = 0;
        s.dashStartX = 0.0f;
        s.dashStartY = 0.0f;
        s.lastEndX = 0.0f;
        s.lastEndY = 0.0f;
        s.lastDx = 0.0f;
        s.lastDy = 0.0f;
        s.ghost.active = false;
        s.ghost.hitConnected = false;
        s.ghost.hasOppDelta = false;
        s.ghost.angle = kWolfAngleNeutral;
        s.ghost.framesLeft = 0;
    }

    inline u8 wolfFlashSelectAngle(float stickY)
    {
        if (stickY >= kWolfStickYThresh)
        {
            return kWolfAngleUp;
        }
        if (stickY <= -kWolfStickYThresh)
        {
            return kWolfAngleDown;
        }
        return kWolfAngleNeutral;
    }

    inline u8 wolfFlashAngleFromMul(float mulX, float mulY, u8 fallback)
    {
        if (mulX > 0.5f && mulY > 0.5f)
        {
            if (mulY > 1.15f && mulX < 0.85f)
            {
                return kWolfAngleUp;
            }
            if (mulX > 1.25f && mulY < 0.85f)
            {
                return kWolfAngleDown;
            }
            if (mulX > 0.85f && mulX < 1.15f && mulY > 0.85f && mulY < 1.15f)
            {
                return kWolfAngleNeutral;
            }
        }
        return fallback;
    }

    // Exact live P+ 3.2.1 Dolphin-verified full-length dash displacements
    // (dx * lr, dy) across the 3 discrete Stick-Y angles (all ~52.58 u length):
    //   UP      (stickY >= +0.73): (+44.16, +28.25) -> 32.61 deg
    //   NEUTRAL (|stickY| < 0.73): (+47.76, +21.98) -> 24.71 deg
    //   DOWN    (stickY <= -0.73): (+50.44, +15.29) -> 16.86 deg
    inline void wolfFlashFullDelta(u8 angle, float& outDx, float& outDy)
    {
        if (angle == kWolfAngleUp)
        {
            outDx = 44.16f;
            outDy = 28.25f;
        }
        else if (angle == kWolfAngleDown)
        {
            outDx = 50.44f;
            outDy = 15.29f;
        }
        else
        {
            outDx = 47.76f;
            outDy = 21.98f;
        }
    }

    inline void wolfFlashSweetspotAt(float topX, float topY, float lrSign, float& outX, float& outY, float& outR)
    {
        outX = topX + lrSign * (kWolfSweetFwdOff * kWolfModelScale);
        outY = topY + (kWolfSweetUpOff * kWolfModelScale);
        outR = kWolfSweetRadius * kWolfModelScale;
    }

    inline float wolfSqrtf(float x)
    {
        if (!(x > 0.0f) || !math::isFinitef(x))
        {
            return 0.0f;
        }
        u32 bits = 0u;
        memcpy(&bits, &x, sizeof(bits));
        bits = (bits + 0x3F800000u) >> 1;
        float g = 0.0f;
        memcpy(&g, &bits, sizeof(g));
        for (int i = 0; i < 6; i++)
        {
            g = 0.5f * (g + x / g);
        }
        return g;
    }

    inline void computeWolfFlashRay(float startX, float startY, float lrSign, u8 angle, WolfFlashRay& out)
    {
        float rawDx = 47.76f, rawDy = 21.98f;
        wolfFlashFullDelta(angle, rawDx, rawDy);
        float dx = lrSign * rawDx;
        float dy = rawDy;

        out.originX = startX;
        out.originY = startY + kWolfBeamOriginY;
        out.endX = startX + dx;
        out.endY = startY + dy;
        wolfFlashSweetspotAt(out.endX, out.endY, lrSign, out.sweetX, out.sweetY, out.sweetR);

        float bdx = out.sweetX - out.originX;
        float bdy = out.sweetY - out.originY;
        out.tick1X = out.originX + bdx * kWolfShortenFrac1;
        out.tick1Y = out.originY + bdy * kWolfShortenFrac1;
        out.tick2X = out.originX + bdx * kWolfShortenFrac2;
        out.tick2Y = out.originY + bdy * kWolfShortenFrac2;

        float lenSq = bdx * bdx + bdy * bdy;
        if (lenSq > 0.0001f)
        {
            float inv = 1.0f / wolfSqrtf(lenSq);
            out.perpX = -bdy * inv;
            out.perpY = bdx * inv;
        }
        else
        {
            out.perpX = 0.0f;
            out.perpY = 1.0f;
        }
    }

    inline bool wolfFlashOverlapsTarget(const WolfFlashRay& ray, float oppX, float oppY)
    {
        float ox = oppX;
        float oy = oppY + kWolfOppBodyHalfH;
        float dx = ox - ray.sweetX;
        float dy = oy - ray.sweetY;
        float r = ray.sweetR + kWolfOppHurtMargin;
        return dx * dx + dy * dy <= r * r;
    }

    // Steps one Wolf slot per finished game frame. Returns true on the exact
    // frame a Wolf Flash finishes its dash / enters End (ghost captured).
    inline bool stepWolfFlashSlot(WolfFlashSlot& s, const WolfFlashFrameInput& in)
    {
        if (s.ghost.active)
        {
            if (s.ghost.framesLeft > 1)
            {
                s.ghost.framesLeft--;
            }
            else
            {
                s.ghost.active = false;
                s.ghost.framesLeft = 0;
            }
        }
        if (!in.valid || in.outOfPlay)
        {
            s.inFlash = false;
            s.dashStarted = false;
            s.ghostCaptured = false;
            s.hitDuringFlash = false;
            return false;
        }
        if (in.status != kWolfFlashStatus)
        {
            // Keep updating hitConnected for 2 frames if SpecialAirSHit / sweetHit fires on exit.
            if (s.ghost.active && s.ghost.framesLeft >= kWolfGhostFrames - 3 && in.sweetHit)
            {
                s.ghost.hitConnected = true;
                s.ghost.hasOppDelta = false;
            }
            s.inFlash = false;
            s.dashStarted = false;
            s.ghostCaptured = false;
            s.hitDuringFlash = false;
            return false;
        }

        if (!s.inFlash)
        {
            s.inFlash = true;
            s.dashStarted = false;
            s.ghostCaptured = false;
            s.hitDuringFlash = false;
            s.dashStartX = in.x;
            s.dashStartY = in.y;
            s.angle = wolfFlashSelectAngle(in.stickY);
        }
        if (in.sweetHit)
        {
            s.hitDuringFlash = true;
        }

        u8 phase = in.phase >= 0 && in.phase <= 2 ? static_cast<u8>(in.phase) : 0u;
        s.lastPhase = phase;
        if (phase == 0)
        {
            s.dashStartX = in.x;
            s.dashStartY = in.y;
            s.angle = wolfFlashSelectAngle(in.stickY);
        }
        else if (phase == 1)
        {
            if (!s.dashStarted)
            {
                s.dashStarted = true;
                s.angle = wolfFlashAngleFromMul(in.mulX, in.mulY, wolfFlashSelectAngle(in.stickY));
            }
        }
        else if (phase == 2 && !s.ghostCaptured)
        {
            s.ghostCaptured = true;
            s.lastEndX = in.x;
            s.lastEndY = in.y;
            s.lastDx = in.x - s.dashStartX;
            s.lastDy = in.y - s.dashStartY;

            WolfFlashGhost& g = s.ghost;
            g.active = true;
            g.hitConnected = s.hitDuringFlash || in.sweetHit;
            g.angle = s.angle;
            g.framesLeft = kWolfGhostFrames;
            g.startX = s.dashStartX;
            g.startY = s.dashStartY + kWolfBeamOriginY;
            wolfFlashSweetspotAt(in.x, in.y, in.lrSign, g.sweetX, g.sweetY, g.sweetR);
            g.hasOppDelta = false;
            if (!g.hitConnected && in.hasOpp)
            {
                float ox = in.oppX;
                float oy = in.oppY + kWolfOppBodyHalfH;
                float ddx = ox - g.sweetX;
                float ddy = oy - g.sweetY;
                if (ddx * ddx + ddy * ddy <= kWolfMissDeltaMaxDist * kWolfMissDeltaMaxDist)
                {
                    g.hasOppDelta = true;
                    g.oppX = ox;
                    g.oppY = oy;
                }
            }
            return true;
        }
        else if (phase == 2 && s.ghost.active && in.sweetHit)
        {
            s.ghost.hitConnected = true;
            s.ghost.hasOppDelta = false;
        }
        return false;
    }
}
}
