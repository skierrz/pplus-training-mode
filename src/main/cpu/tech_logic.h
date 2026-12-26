#pragma once

#include "main/cpu/cpu_settings.h"
#include "shared/game/status_ids.h"

// Pure tech and slip timing decisions shared by options.cpp and host tests.
namespace tm {
namespace cpu {
    enum {
        // Hold tech-roll stick only on the landing frame and 1 frame prior
        // (for ECB/slope prediction margin), avoiding pre-tech air drift.
        // P+ Fighter.pac Term_Passive_Fb (0x80FAB024) and Passive_Fb entry
        // (0x80FB563C) sample stickX on the landing frame itself.
        kTechRollLead = 1,
        // Frames before a landing in which a tech press still counts
        // (docs/internals.md, "CPU tech timing": the 20-frame tech window).
        kTechPressWindow = 20
    };

    // P+ Naner Tripping is now Techable v4 (Source/Injects/MoveDef/Items.asm:10-39):
    // Slip (0x89) and Slip_Down (0x8A) enable Passive / Passive_Fb once
    // IC_Basic[0] (Var_Float_Motion_Frame) >= 20.0.
    static const float kSlipTechFrame = 20.0f;

    inline bool isSlipTechStatus(int s)
    {
        return s == game::kStatusSlip || s == game::kStatusSlipDown;
    }

    // Footstool victim statuses: grounded (0x6E..0x6F) and airborne (0x70..0x71).
    // Tread_Jump (0x6D) is the attacker, not the victim.
    inline bool isFootstoolVictimStatus(int s)
    {
        return s >= game::kStatusTreadDamage && s <= game::kStatusTreadFall;
    }

    // Airborne tumble statuses that can ground-tech on landing, including
    // footstool's Tread_Fall (0x71).
    inline bool isTumbleOrFootstoolFall(int s)
    {
        return (s >= game::kStatusDamageFly && s <= game::kStatusDamageFall) || s == game::kStatusTreadFall;
    }

    // Normalized share percentage (0..100, rounded) for independent 4-way mixup
    // weights; all-zero falls back to uniform 25% each.
    inline int cpuWeightPercent(const u8 w[4], int idx)
    {
        if (idx < 0 || idx >= 4)
        {
            return 0;
        }
        int sum = static_cast<int>(w[0]) + w[1] + w[2] + w[3];
        return sum > 0 ? (static_cast<int>(w[idx]) * 100 + sum / 2) / sum : 25;
    }

    // Index 0..3 picked proportionally to arbitrary non-negative weights
    // (all-zero falls back to uniform).
    inline int cpuWeightedPick(const u8 w[4], u32 roll)
    {
        int total = static_cast<int>(w[0]) + w[1] + w[2] + w[3];
        if (total <= 0)
        {
            return static_cast<int>(roll % 4u);
        }
        int r = static_cast<int>(roll % static_cast<u32>(total));
        for (int i = 0; i < 4; i++)
        {
            if (r < w[i])
            {
                return i;
            }
            r -= w[i];
        }
        return 3;
    }

    inline bool isDownStatus(int s)
    {
        return (s >= game::kStatusDown && s <= game::kStatusDownStandAttack)
               || (s >= game::kStatusSlipTurn && s <= game::kStatusSlipStandB);
    }

    inline bool isGetupWaitStatus(int s)
    {
        return s == game::kStatusDownWait || s == game::kStatusDownWaitContinue
               || s == game::kStatusLayDown || s == game::kStatusSlipWait;
    }

    // Ground tech (0x60..0x61), air wall/ceiling tech (0x62..0x64), and union.
    inline bool isGroundTechStatus(int s)
    {
        return s == game::kStatusPassive || s == game::kStatusPassiveFb;
    }

    inline bool isAirTechStatus(int s)
    {
        return s == game::kStatusPassiveWall || s == game::kStatusPassiveWallJump || s == game::kStatusPassiveCeil;
    }

    inline bool isPassiveTechStatus(int s)
    {
        return s >= game::kStatusPassive && s <= game::kStatusPassiveCeil;
    }

    // Non-knockback wall/ceiling bonks (Stop_Wall 0x65 from Run, Stop_Ceil 0x66
    // from airborne jump): distinct from missed wall/ceiling techs.
    inline bool isWallOrCeilBonkStatus(int s)
    {
        return s == game::kStatusStopWall || s == game::kStatusStopCeil;
    }

    // Missed tech impact statuses in P+ Fighter.pac: Down (0x4A) on floor,
    // Damage_Fly_Reflect_Lr (0x47) on wall, Damage_Fly_Reflect_U (0x48) on ceiling.
    inline bool isMissedTechImpactStatus(int s)
    {
        return s == game::kStatusDown || s == game::kStatusDamageFlyReflectLr || s == game::kStatusDamageFlyReflectU;
    }

    // Tech prediction lead matching CpuOptions::techLockout (Earliest vs standard).
    inline int techLeadForLockout(int techLockout, int standardLead, int earliestLead)
    {
        return techLockout == kLockoutEarliest ? earliestLead : standardLead;
    }

    // Hitstun that ends in air tumble this close to the landing leaves the
    // landing to the Tech and Get Up options: a tech press still counts, so
    // the air counter (Jump Neutral by default) must not take the tech away,
    // and a ground counter's guard press on the last air frame would restart
    // the tech lockout. framesToLand: frames until the predicted landing, or
    // -1 when none is predicted within the window.
    inline bool tumbleLandingKeepsTech(bool airTumble, bool comboTrainer, int framesToLand)
    {
        return airTumble && !comboTrainer && framesToLand >= 0 && framesToLand < kTechPressWindow;
    }

    // Upward ECB top margin when raycasting toward a ceiling during Damage_Fly.
    inline float wallCeilRayPadY(float vy)
    {
        return vy > 0.0f ? 6.0f : 0.0f;
    }

    // Frames until Slip / Slip_Down reaches kSlipTechFrame (20.0), where 0
    // means the coming frame reaches or exceeds 20.0; -1 if motion is stopped.
    inline int framesToSlipTech(float motionFrame, float motionRate)
    {
        if (motionRate <= 0.0f)
        {
            return -1;
        }
        float nextFrame = motionFrame + motionRate;
        if (nextFrame >= kSlipTechFrame - 0.01f)
        {
            return 0;
        }
        float rem = (kSlipTechFrame - nextFrame) / motionRate;
        int n = static_cast<int>(rem);
        if (static_cast<float>(n) < rem - 0.01f)
        {
            n++;
        }
        return n;
    }

    // Direction vector for a straight-down ground ray of length `depth`
    // (soGroundModuleImpl::rayCheck / stRayCheck take (start, dir), not end).
    inline void groundRayDir(float depth, float& dx, float& dy)
    {
        dx = 0.0f;
        dy = -depth;
    }

    // True when `s` is a jump status (ground jump, midair jump, or multi-jumper
    // Fly 0x0D from Fighter::Status::Kind).
    inline bool isJumpStatus(int s)
    {
        return s == game::kStatusJump || s == game::kStatusJumpAerial || s == game::kStatusFly;
    }

    // True when a counter action has visibly started (left waiting, landing,
    // guard, or hit statuses). Multi-jumper Fly (0x0D) counts alongside Jump
    // and JumpAerial; LandingFallSpecial counts (only airdodge or special lands
    // in it).
    inline bool counterActionStarted(int s, bool shieldKind)
    {
        bool waiting = (s >= game::kStatusWait && s <= game::kStatusFallAerial && s != game::kStatusJumpSquat
                        && !isJumpStatus(s) && s != game::kStatusDash)
                       || (s >= game::kStatusSquat && s < game::kStatusLandingFallSpecial)
                       || s == game::kStatusGuardOff || (s >= game::kStatusDamage && s <= 0x49)
                       || isPassiveTechStatus(s)
                       || (shieldKind && (s == game::kStatusGuardOn || s == game::kStatusGuard));
        return !waiting;
    }

    // Resolves a stage-relative horizontal direction (+1 right, -1 left) from
    // fighter X and stage center X. At exact center (|dx| <= 0.01f), falls back
    // to fallbackDir.
    inline float stageRelativeDir(float x, float stageCenterX, bool toCenter, float fallbackDir)
    {
        float dx = stageCenterX - x;
        float dir = dx > 0.01f ? 1.0f : (dx < -0.01f ? -1.0f : (fallbackDir < 0.0f ? -1.0f : 1.0f));
        return toCenter ? dir : -dir;
    }

    // Roll stick X to apply for a ground or slip tech, or 0 if stick should
    // stay untouched. Applied only once a tech guard window is open, outside
    // hitlag, within kTechRollLead frames of the tech frame, and either when
    // allowStick is true or on the tech frame itself (nLand == 0).
    // Magnitude stays midway between roll (3198, 0.2) and wiggle (3299, 0.75).
    inline float techRollStickX(int tech, float toward, int nLand, bool techPressed, int hitlag, bool allowStick,
                                float rollParam, float wiggleParam)
    {
        if (!techPressed || hitlag > 0 || (tech != kTechAway && tech != kTechTowards))
        {
            return 0.0f;
        }
        if (nLand < 0 || nLand > kTechRollLead || (!allowStick && nLand > 0))
        {
            return 0.0f;
        }
        float side = tech == kTechAway ? -toward : toward;
        return side * 0.5f * (rollParam + wiggleParam);
    }

    // Stage-aware wrapper handling kTechToCenter and kTechToLedge alongside
    // opponent-relative kTechAway / kTechTowards.
    inline float techRollStickXStage(int tech, float toward, float x, float stageCenterX, int nLand, bool techPressed,
                                     int hitlag, bool allowStick, float rollParam, float wiggleParam)
    {
        if (tech == kTechToCenter || tech == kTechToLedge)
        {
            float dir = stageRelativeDir(x, stageCenterX, tech == kTechToCenter, toward);
            return techRollStickX(kTechTowards, dir, nLand, techPressed, hitlag, allowStick, rollParam, wiggleParam);
        }
        return techRollStickX(tech, toward, nLand, techPressed, hitlag, allowStick, rollParam, wiggleParam);
    }

    // Matches main::PreTechDrift in main/settings.h.
    enum PreTechDriftMode {
        kDriftOff = 0,
        kDriftRandom = 1,
        kDriftIn = 2,
        kDriftOut = 3,
        kDriftTowardTech = 4,
        kDriftAwayTech = 5
    };

    // Pre-tech tumble aerial drift stick X, or 0 if stick stays neutral.
    // Defers to techRollStickX during the final landing window (0..kTechRollLead)
    // and keeps magnitude strictly below wiggleParam so tumble is never broken.
    inline float preTechDriftStickX(int driftMode, int tech, float toward, u32 roll, int nLand, int hitlag,
                                    bool allowStick, float wiggleParam)
    {
        if (driftMode == kDriftOff || hitlag > 0 || !allowStick)
        {
            return 0.0f;
        }
        if (nLand >= 0 && nLand <= kTechRollLead)
        {
            return 0.0f;
        }
        float side = 0.0f;
        if (driftMode == kDriftIn)
        {
            side = toward;
        }
        else if (driftMode == kDriftOut)
        {
            side = -toward;
        }
        else if (driftMode == kDriftRandom)
        {
            u32 pick = roll % 3u;
            side = pick == 0u ? -toward : (pick == 2u ? toward : 0.0f);
        }
        else if ((driftMode == kDriftTowardTech || driftMode == kDriftAwayTech)
                 && (tech == kTechTowards || tech == kTechAway))
        {
            float tSide = tech == kTechTowards ? toward : -toward;
            side = driftMode == kDriftTowardTech ? tSide : -tSide;
        }
        if (side == 0.0f)
        {
            return 0.0f;
        }
        float mag = wiggleParam > 0.15f ? wiggleParam - 0.15f : 0.0f;
        if (mag > 0.60f)
        {
            mag = 0.60f;
        }
        return side * mag;
    }
}
}
