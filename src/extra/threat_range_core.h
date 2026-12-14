#pragma once

#include <string.h>
#include <types.h>

#include "shared/game/status_ids.h"
#include "shared/math_util.h"

// Pure host-testable Project+ 3.2.1b 2D Threat Range geometry evaluator and
// CPU Proximity & Ledge-Trap trigger controller. Zero Brawl headers, zero GX
// rendering, zero libm, zero heap allocation; compiles identically on MWCC 4.2
// PowerPC C++03 and 32-bit PC host tests.
namespace tm {
namespace extra {
    enum ThreatZoneKind {
        kThreatNone = 0,
        kThreatPoke = 1,
        kThreatBurst = 2,
        kThreatAntiAir = 3
    };

    enum ThreatShapeKind {
        kThreatShapeBox = 0,
        kThreatShapeCircle = 1,
        kThreatShapeCapsule = 2
    };

    enum ThreatZoneMaskBit {
        kThreatMaskPoke = 1u << kThreatPoke,
        kThreatMaskBurst = 1u << kThreatBurst,
        kThreatMaskAntiAir = 1u << kThreatAntiAir
    };

    struct ThreatBox {
        float minX;
        float minY;
        float maxX;
        float maxY;
    };

    struct ThreatCircle {
        float cx;
        float cy;
        float radius;
    };

    struct ThreatCapsule {
        float ax;
        float ay;
        float bx;
        float by;
        float radius;
    };

    struct ThreatZoneDesc {
        u8 kind;  // ThreatZoneKind
        u8 shape; // ThreatShapeKind
        u8 valid;
        u8 pad;
        ThreatBox box;         // world-space AABB for quick culling or box draw
        ThreatCircle circle;   // populated when shape == kThreatShapeCircle
        ThreatCapsule capsule; // populated when shape == kThreatShapeCapsule
    };

    struct ThreatAttackerPhysics {
        float x;
        float y;
        float dashSpeed;
        float runSpeed;
        float airSpeed;
        float jumpHeight;
        float groundReach;
        float aerialReach;
        float facing;     // >= 0.0f faces right (+1), < 0.0f faces left (-1)
        float bodyHeight; // <= 0.0f defaults to 14.0u
    };

    struct ThreatBubbleSet {
        ThreatZoneDesc poke;
        ThreatZoneDesc burst;
        ThreatZoneDesc antiAir;
        u8 valid;
        u8 pad[3];
    };

    static inline float threatPointSegDistSq(float px, float py, float ax, float ay, float bx, float by)
    {
        float abx = bx - ax;
        float aby = by - ay;
        float apx = px - ax;
        float apy = py - ay;
        float abLenSq = abx * abx + aby * aby;
        if (abLenSq <= 1.0e-6f)
        {
            return apx * apx + apy * apy;
        }
        float t = (apx * abx + apy * aby) / abLenSq;
        t = math::clampf(t, 0.0f, 1.0f);
        float cx = ax + abx * t;
        float cy = ay + aby * t;
        float dx = px - cx;
        float dy = py - cy;
        return dx * dx + dy * dy;
    }

    static inline bool threatPointInBox(const ThreatBox& b, float px, float py, float inflate = 0.0f)
    {
        if (!math::inCoordRange(px) || !math::inCoordRange(py))
        {
            return false;
        }
        float pad = inflate > 0.0f ? inflate : 0.0f;
        return px >= b.minX - pad && px <= b.maxX + pad && py >= b.minY - pad && py <= b.maxY + pad;
    }

    static inline bool threatPointInCircle(const ThreatCircle& c, float px, float py, float inflate = 0.0f)
    {
        if (!math::inCoordRange(px) || !math::inCoordRange(py))
        {
            return false;
        }
        float r = c.radius + (inflate > 0.0f ? inflate : 0.0f);
        if (r <= 0.0f)
        {
            return false;
        }
        float dx = px - c.cx;
        float dy = py - c.cy;
        return (dx * dx + dy * dy) <= (r * r);
    }

    static inline bool threatPointInCapsule(const ThreatCapsule& cap, float px, float py, float inflate = 0.0f)
    {
        if (!math::inCoordRange(px) || !math::inCoordRange(py))
        {
            return false;
        }
        float r = cap.radius + (inflate > 0.0f ? inflate : 0.0f);
        if (r <= 0.0f)
        {
            return false;
        }
        return threatPointSegDistSq(px, py, cap.ax, cap.ay, cap.bx, cap.by) <= (r * r);
    }

    static inline bool threatPointInZone(const ThreatZoneDesc& z, float px, float py, float inflate = 0.0f)
    {
        if (z.valid == 0u)
        {
            return false;
        }
        if (z.shape == kThreatShapeCircle)
        {
            return threatPointInCircle(z.circle, px, py, inflate);
        }
        if (z.shape == kThreatShapeCapsule)
        {
            return threatPointInCapsule(z.capsule, px, py, inflate);
        }
        return threatPointInBox(z.box, px, py, inflate);
    }

    static inline bool computeThreatBubbles(const ThreatAttackerPhysics& phys, ThreatBubbleSet& out)
    {
        memset(&out, 0, sizeof(out));
        if (!math::inCoordRange(phys.x) || !math::inCoordRange(phys.y))
        {
            return false;
        }

        const float lr = phys.facing < 0.0f ? -1.0f : 1.0f;
        const float dashSpd = math::clampf(phys.dashSpeed, 0.0f, 8.0f);
        const float runSpd = math::clampf(phys.runSpeed, 0.0f, 8.0f);
        const float airSpd = math::clampf(phys.airSpeed, 0.0f, 6.0f);
        const float jumpH = math::clampf(phys.jumpHeight > 0.0f ? phys.jumpHeight : 26.0f, 4.0f, 90.0f);
        const float gReach = math::clampf(phys.groundReach > 0.0f ? phys.groundReach : 12.0f, 2.0f, 80.0f);
        const float aReach = math::clampf(phys.aerialReach > 0.0f ? phys.aerialReach : 10.0f, 2.0f, 60.0f);
        const float bodyH = math::clampf(phys.bodyHeight > 1.0f ? phys.bodyHeight : 14.0f, 4.0f, 40.0f);

        // 1. Poke Zone: forward grounded capsule covering standing tilts/jabs/grab.
        {
            ThreatZoneDesc& z = out.poke;
            const float pokeRad = math::clampf(bodyH * 0.42f, 3.0f, 12.0f);
            const float midY = phys.y + bodyH * 0.50f;
            const float startX = phys.x + lr * 2.0f;
            const float endX = phys.x + lr * math::maxf(gReach - pokeRad * 0.35f, 3.0f);
            z.kind = kThreatPoke;
            z.shape = kThreatShapeCapsule;
            z.valid = 1u;
            z.capsule.ax = startX;
            z.capsule.ay = midY;
            z.capsule.bx = endX;
            z.capsule.by = midY;
            z.capsule.radius = pokeRad;
            z.box.minX = math::minf(startX, endX) - pokeRad;
            z.box.maxX = math::maxf(startX, endX) + pokeRad;
            z.box.minY = midY - pokeRad;
            z.box.maxY = midY + pokeRad;
        }

        // 2. Burst Zone: forward dash/run commitment capsule extending past Poke.
        {
            ThreatZoneDesc& z = out.burst;
            const float burstTravel = dashSpd * 8.0f + runSpd * 4.0f;
            const float burstDist = math::maxf(gReach + 6.0f, gReach + burstTravel);
            const float burstRad = math::clampf(bodyH * 0.52f + jumpH * 0.08f, 5.0f, 18.0f);
            const float midY = phys.y + bodyH * 0.55f;
            const float startX = phys.x + lr * math::maxf(2.0f, burstRad * 0.70f);
            const float endX = phys.x + lr * math::maxf(burstDist - burstRad * 0.25f, gReach + 2.0f);
            z.kind = kThreatBurst;
            z.shape = kThreatShapeCapsule;
            z.valid = 1u;
            z.capsule.ax = startX;
            z.capsule.ay = midY;
            z.capsule.bx = endX;
            z.capsule.by = midY;
            z.capsule.radius = burstRad;
            z.box.minX = math::minf(startX, endX) - burstRad;
            z.box.maxX = math::maxf(startX, endX) + burstRad;
            z.box.minY = midY - burstRad;
            z.box.maxY = midY + burstRad;
        }

        // 3. Anti-Air Zone: elevated circle covering rising short-hop / anti-air intercept
        // without soaring past top platforms or clipping viewport headers.
        {
            ThreatZoneDesc& z = out.antiAir;
            const float effJumpH = math::minf(jumpH, 34.0f);
            const float fwdOff = airSpd * 4.5f + aReach * 0.45f;
            const float cx = phys.x + lr * fwdOff;
            const float cy = phys.y + bodyH * 0.65f + effJumpH * 0.38f;
            const float rad = math::clampf(math::maxf(aReach * 0.90f, effJumpH * 0.36f), 6.0f, 16.0f);
            z.kind = kThreatAntiAir;
            z.shape = kThreatShapeCircle;
            z.valid = 1u;
            z.circle.cx = cx;
            z.circle.cy = cy;
            z.circle.radius = rad;
            z.box.minX = cx - rad;
            z.box.maxX = cx + rad;
            z.box.minY = cy - rad;
            z.box.maxY = cy + rad;
        }

        out.valid = 1u;
        return true;
    }

    static inline u32 threatZoneMask(const ThreatBubbleSet& set, float px, float py, float inflate = 0.0f)
    {
        if (set.valid == 0u)
        {
            return 0u;
        }
        u32 mask = 0u;
        if (threatPointInZone(set.poke, px, py, inflate))
        {
            mask |= kThreatMaskPoke;
        }
        if (threatPointInZone(set.burst, px, py, inflate))
        {
            mask |= kThreatMaskBurst;
        }
        if (threatPointInZone(set.antiAir, px, py, inflate))
        {
            mask |= kThreatMaskAntiAir;
        }
        return mask;
    }

    static inline u8 inThreatZone(const ThreatBubbleSet& set, float px, float py)
    {
        if (set.valid == 0u)
        {
            return kThreatNone;
        }
        if (threatPointInZone(set.poke, px, py))
        {
            return kThreatPoke;
        }
        if (threatPointInZone(set.antiAir, px, py))
        {
            return kThreatAntiAir;
        }
        if (threatPointInZone(set.burst, px, py))
        {
            return kThreatBurst;
        }
        return kThreatNone;
    }

    static inline u8 inThreatZone(const ThreatAttackerPhysics& phys, float px, float py)
    {
        ThreatBubbleSet set;
        if (!computeThreatBubbles(phys, set))
        {
            return kThreatNone;
        }
        return inThreatZone(set, px, py);
    }

    // -------------------------------------------------------------------------
    // CPU Proximity & Ledge-Trap Trigger Evaluator
    // -------------------------------------------------------------------------

    enum ThreatTriggerPreset {
        kTrigOff = 0,
        kTrigApproachPoke = 1,
        kTrigBurstDash = 2,
        kTrigAntiAirJump = 3,
        kTrigLedgeTrap = 4,
        kTrigPresetCount = 5
    };

    enum ThreatTriggerAction {
        kTrigActNone = 0,
        kTrigActPoke = 1,
        kTrigActBurstApproach = 2,
        kTrigActAntiAir = 3,
        kTrigActCoverLedgeNormal = 4,
        kTrigActCoverLedgeRoll = 5,
        kTrigActCoverLedgeJump = 6
    };

    enum LedgeGetupCue {
        kLedgeCueNone = 0,
        kLedgeCueHanging = 1,
        kLedgeCueNormal = 2,
        kLedgeCueRoll = 3,
        kLedgeCueJump = 4,
        kLedgeCueAttack = 5
    };

    enum ThreatTriggerBtnMask {
        kTrigBtnAttack = 0x01u,
        kTrigBtnSpecial = 0x02u,
        kTrigBtnJump = 0x04u,
        kTrigBtnGuard = 0x08u,
        kTrigBtnGrab = 0x10u
    };

    enum ThreatTriggerConst {
        kTrigReactionMax = 20,
        kTrigDefaultReaction = 6,
        kTrigDefaultCooldown = 30,
        kTrigMaxCooldown = 180,
        kThreatJumpFollowMaxFrames = 12
    };

    struct ThreatTriggerConfig {
        u8 preset;         // ThreatTriggerPreset
        u8 reactionDelay;  // 0..20 frames
        u8 cooldownFrames; // anti-spam cooldown (1..180 frames)
        u8 pad;
        float hysteresisMargin; // world units outside zone required to re-arm
    };

    struct ThreatTriggerInput {
        ThreatAttackerPhysics cpuPhys;
        float playerX;
        float playerY;
        float playerVy;
        u8 playerAirborne;
        u8 playerOnLedge;
        u8 playerLedgeCue; // LedgeGetupCue
        u8 playerOutOfPlay;
        u8 cpuCanAct;
        u8 cpuOutOfPlay;
        u8 hasLedge;
        u8 pad;
        float ledgeX;
        float ledgeY;
        float ledgeDir; // +1 left ledge facing into stage, -1 right ledge facing into stage
    };

    struct ThreatTriggerState {
        u8 zoneEntered;
        u8 pendingAction;
        u8 delayLeft;
        u8 cooldownLeft;
        u8 lastFiredAction;
        u8 ledgeTrapArmed;
        u8 pad[2];
        float pendingAimX;
        float pendingAimY;
        u32 fireCount;
    };

    struct ThreatTriggerOutput {
        u8 fired;      // 1 on exact frame trigger fires
        u8 action;     // ThreatTriggerAction
        u8 activeZone; // ThreatZoneKind
        u8 pending;    // 1 while counting down reaction delay
        float aimX;
        float aimY;
        float stickX;
        float stickY;
        u32 buttons;
    };

    static inline const char* threatTriggerPresetName(u8 preset)
    {
        static const char* const kNames[kTrigPresetCount] = {
            "Off",
            "Approach Poke",
            "Burst Dash",
            "Anti-Air Jump",
            "Ledge Trap"
        };
        return preset < kTrigPresetCount ? kNames[preset] : kNames[0];
    }

    static inline void threatTriggerDefaultConfig(ThreatTriggerConfig& cfg)
    {
        cfg.preset = kTrigOff;
        cfg.reactionDelay = kTrigDefaultReaction;
        cfg.cooldownFrames = kTrigDefaultCooldown;
        cfg.pad = 0u;
        cfg.hysteresisMargin = 4.0f;
    }

    static inline void threatTriggerSanitizeConfig(ThreatTriggerConfig& cfg)
    {
        if (cfg.preset >= kTrigPresetCount)
        {
            cfg.preset = kTrigOff;
        }
        if (cfg.reactionDelay > kTrigReactionMax)
        {
            cfg.reactionDelay = kTrigReactionMax;
        }
        if (cfg.cooldownFrames < 1u)
        {
            cfg.cooldownFrames = 1u;
        }
        else if (cfg.cooldownFrames > kTrigMaxCooldown)
        {
            cfg.cooldownFrames = kTrigMaxCooldown;
        }
        cfg.hysteresisMargin = math::clampf(cfg.hysteresisMargin, 0.0f, 20.0f);
        cfg.pad = 0u;
    }

    static inline void threatTriggerReset(ThreatTriggerState& st)
    {
        memset(&st, 0, sizeof(st));
    }

    static inline void threatTriggerFillCommand(u8 action, float cpuX, float aimX, float aimY,
                                                ThreatTriggerOutput& out)
    {
        float dx = aimX - cpuX;
        float toward = dx >= 0.0f ? 1.0f : -1.0f;
        out.fired = 1u;
        out.action = action;
        out.aimX = aimX;
        out.aimY = aimY;
        out.stickX = 0.0f;
        out.stickY = 0.0f;
        out.buttons = 0u;

        switch (action)
        {
        case kTrigActPoke:
            out.stickX = toward * 0.65f;
            out.buttons = kTrigBtnAttack;
            break;
        case kTrigActBurstApproach:
            out.stickX = toward;
            out.buttons = kTrigBtnAttack;
            break;
        case kTrigActAntiAir:
            out.stickX = toward * 0.55f;
            out.stickY = 0.85f;
            out.buttons = kTrigBtnJump | kTrigBtnAttack;
            break;
        case kTrigActCoverLedgeNormal:
            out.stickX = toward * 0.45f;
            out.buttons = kTrigBtnGrab;
            break;
        case kTrigActCoverLedgeRoll:
            out.stickX = toward;
            out.buttons = kTrigBtnAttack;
            break;
        case kTrigActCoverLedgeJump:
            out.stickX = toward * 0.40f;
            out.stickY = 0.85f;
            out.buttons = kTrigBtnJump | kTrigBtnAttack;
            break;
        default:
            out.fired = 0u;
            break;
        }
    }

    static inline void threatTriggerStep(ThreatTriggerState& st, const ThreatTriggerConfig& rawCfg,
                                         const ThreatTriggerInput& in, ThreatTriggerOutput& out)
    {
        memset(&out, 0, sizeof(out));
        ThreatTriggerConfig cfg = rawCfg;
        threatTriggerSanitizeConfig(cfg);

        if (cfg.preset == kTrigOff || in.playerOutOfPlay != 0u || in.cpuOutOfPlay != 0u)
        {
            st.pendingAction = kTrigActNone;
            st.delayLeft = 0u;
            st.zoneEntered = 0u;
            st.ledgeTrapArmed = 0u;
            return;
        }

        if (st.cooldownLeft > 0u)
        {
            st.cooldownLeft--;
        }

        ThreatBubbleSet bubbles;
        if (!computeThreatBubbles(in.cpuPhys, bubbles))
        {
            return;
        }
        out.activeZone = inThreatZone(bubbles, in.playerX, in.playerY);

        const u32 enterMask = threatZoneMask(bubbles, in.playerX, in.playerY, 0.0f);
        const u32 exitMask = threatZoneMask(bubbles, in.playerX, in.playerY, cfg.hysteresisMargin);

        if (cfg.preset == kTrigLedgeTrap)
        {
            if (in.hasLedge != 0u && math::inCoordRange(in.ledgeX) && math::inCoordRange(in.ledgeY)
                && math::inCoordRange(in.playerX) && math::inCoordRange(in.playerY)
                && math::absf(in.cpuPhys.x - in.ledgeX) <= 55.0f
                && math::absf(in.cpuPhys.y - in.ledgeY) <= 24.0f)
            {
                const float lDir = in.ledgeDir < 0.0f ? -1.0f : 1.0f;
                const float inward = (in.playerX - in.ledgeX) * lDir;
                const float dy = in.playerY - in.ledgeY;

                if (in.playerOnLedge != 0u || in.playerLedgeCue == kLedgeCueHanging)
                {
                    st.ledgeTrapArmed = 1u;
                }

                if (st.ledgeTrapArmed != 0u && st.cooldownLeft == 0u && st.pendingAction == kTrigActNone)
                {
                    u8 act = kTrigActNone;
                    float ax = in.playerX;
                    float ay = in.playerY;

                    if (in.playerLedgeCue == kLedgeCueRoll)
                    {
                        act = kTrigActCoverLedgeRoll;
                        ax = in.ledgeX + lDir * 24.0f;
                        ay = in.ledgeY;
                    }
                    else if (in.playerLedgeCue == kLedgeCueJump)
                    {
                        act = kTrigActCoverLedgeJump;
                        ax = in.ledgeX + lDir * 10.0f;
                        ay = in.ledgeY + 24.0f;
                    }
                    else if (in.playerLedgeCue == kLedgeCueNormal || in.playerLedgeCue == kLedgeCueAttack)
                    {
                        act = kTrigActCoverLedgeNormal;
                        ax = in.ledgeX + lDir * 8.0f;
                        ay = in.ledgeY;
                    }
                    else if (in.playerOnLedge == 0u && in.playerLedgeCue == kLedgeCueNone)
                    {
                        if (in.playerAirborne != 0u && dy >= 8.0f && inward >= -4.0f && inward <= 36.0f)
                        {
                            act = kTrigActCoverLedgeJump;
                            ax = in.ledgeX + lDir * 10.0f;
                            ay = in.ledgeY + 24.0f;
                        }
                        else if (in.playerAirborne == 0u && inward >= 16.0f && inward <= 42.0f)
                        {
                            act = kTrigActCoverLedgeRoll;
                            ax = in.ledgeX + lDir * 24.0f;
                            ay = in.ledgeY;
                        }
                        else if (in.playerAirborne == 0u && inward >= -2.0f && inward < 16.0f)
                        {
                            act = kTrigActCoverLedgeNormal;
                            ax = in.ledgeX + lDir * 8.0f;
                            ay = in.ledgeY;
                        }
                        else if (inward < -(12.0f + cfg.hysteresisMargin) || dy < -(24.0f + cfg.hysteresisMargin))
                        {
                            st.ledgeTrapArmed = 0u;
                        }
                    }

                    if (act != kTrigActNone)
                    {
                        st.pendingAction = act;
                        st.delayLeft = cfg.reactionDelay;
                        st.pendingAimX = ax;
                        st.pendingAimY = ay;
                    }
                }
            }
        }
        else
        {
            bool insideEnter = false;
            bool insideExit = false;
            u8 presetAct = kTrigActNone;

            if (cfg.preset == kTrigApproachPoke)
            {
                insideEnter = (enterMask & kThreatMaskPoke) != 0u;
                insideExit = (exitMask & kThreatMaskPoke) != 0u;
                presetAct = kTrigActPoke;
            }
            else if (cfg.preset == kTrigBurstDash)
            {
                insideEnter = (enterMask & kThreatMaskBurst) != 0u;
                insideExit = (exitMask & kThreatMaskBurst) != 0u;
                presetAct = kTrigActBurstApproach;
            }
            else if (cfg.preset == kTrigAntiAirJump)
            {
                const bool highEnough = (in.playerAirborne != 0u) || (in.playerY > in.cpuPhys.y + 8.0f);
                insideEnter = ((enterMask & kThreatMaskAntiAir) != 0u) && highEnough;
                insideExit = ((exitMask & kThreatMaskAntiAir) != 0u)
                             && (highEnough || in.playerY > in.cpuPhys.y + 8.0f - cfg.hysteresisMargin);
                presetAct = kTrigActAntiAir;
            }

            if (st.zoneEntered == 0u)
            {
                if (insideEnter && st.cooldownLeft == 0u && st.pendingAction == kTrigActNone)
                {
                    st.zoneEntered = 1u;
                    st.pendingAction = presetAct;
                    st.delayLeft = cfg.reactionDelay;
                    st.pendingAimX = in.playerX;
                    st.pendingAimY = in.playerY;
                }
            }
            else if (!insideExit)
            {
                // Hysteresis release: only re-arm once player exits beyond margin.
                st.zoneEntered = 0u;
            }
        }

        // Countdown reaction delay (0..20f) and fire cleanly when ready.
        if (st.pendingAction != kTrigActNone)
        {
            if (st.delayLeft > 0u)
            {
                st.delayLeft--;
                out.pending = 1u;
                out.action = st.pendingAction;
                return;
            }
            if (in.cpuCanAct != 0u)
            {
                u8 act = st.pendingAction;
                threatTriggerFillCommand(act, in.cpuPhys.x, st.pendingAimX, st.pendingAimY, out);
                st.lastFiredAction = act;
                st.fireCount++;
                st.cooldownLeft = cfg.cooldownFrames;
                st.pendingAction = kTrigActNone;
                if (cfg.preset == kTrigLedgeTrap)
                {
                    st.ledgeTrapArmed = 0u;
                }
            }
            else
            {
                out.pending = 1u;
                out.action = st.pendingAction;
            }
        }
    }

    // True when `otherIdx` is a valid opponent of `selfIdx` for Threat Range
    // hot-rim highlighting (works in Human vs CPU, Human vs Human, FFA, and
    // Team Battle without filtering out same-control-type opponents).
    static inline bool threatIsOpponent(int selfIdx, int otherIdx, bool otherValid,
                                        bool isTeams, s8 selfTeam, s8 otherTeam)
    {
        if (otherIdx == selfIdx || !otherValid)
        {
            return false;
        }
        if (isTeams && selfTeam >= 0 && otherTeam == selfTeam)
        {
            return false;
        }
        return true;
    }

    // True when Proximity Trigger must yield to Brawl/Brain instead of
    // hijacking hitstun, hitlag, guard/shieldstun, grab, clatter, tumble,
    // knockdown/tech, or ledge states. Yielding on Guard/GuardOn/GuardOff
    // avoids dropping CPU Behavior: Shield into 15f Guard_Off lag.
    static inline bool threatCpuShouldYield(int status, bool air, bool damageHitlag, int hitstun, int shieldStun)
    {
        bool outOfPlay = (status == game::kStatusDead || status == game::kStatusRebirth
                          || status == game::kStatusStandby || status == game::kStatusEntry);
        bool guarding = (status == game::kStatusGuardOn || status == game::kStatusGuard
                         || status == game::kStatusGuardDamage || status == game::kStatusGuardOff);
        bool clatter = (status >= game::kStatusFuraFuraStand && status <= game::kStatusBind)
                       || (status >= game::kStatusBury && status <= game::kStatusIceJump);
        bool grabbed = (status >= game::kStatusCapturePulled && status <= game::kStatusCaptureThrown)
                       || (status >= game::kStatusCapturePulledYoshi
                           && status <= game::kStatusCaptureDamageYoshi);
        bool airTumble = air && (status >= game::kStatusDamageFly && status <= game::kStatusDamageFall);
        bool downTechLedge = (status >= game::kStatusDown && status <= game::kStatusDownStandAttack)
                             || (status >= game::kStatusPassive && status <= game::kStatusPassiveFb)
                             || (status >= game::kStatusCliffCatchMove && status <= game::kStatusCliffJump2);
        return outOfPlay || damageHitlag || hitstun > 0 || shieldStun > 0 || guarding || grabbed || clatter
               || airTumble || downTechLedge;
    }

    // Steps a Jump -> Up-Air follow-up burst (Anti-Air Jump / Ledge Trap Jump).
    // Waits for actual `air == true` before pressing Up + Attack so fighters
    // with >= 5f jumpsquat never cancel jumpsquat into a grounded Up-Smash.
    static inline void threatStepJumpFollowUp(u8& followFrames, u8& followAction, float toward, bool air, int status,
                                              float& outX, float& outY, u32& outButtons, u32 attackBtn)
    {
        outX = toward * 0.45f;
        outY = 0.0f;
        outButtons = 0u;
        if (air)
        {
            outY = 0.85f;
            outButtons = attackBtn;
            followFrames = 0u;
            followAction = kTrigActNone;
        }
        else if (status != game::kStatusJumpSquat && followFrames <= (kThreatJumpFollowMaxFrames - 4u))
        {
            // Jump was blocked or never took off: abort cleanly without a grounded attack.
            followFrames = 0u;
            followAction = kTrigActNone;
        }
    }
}
}
