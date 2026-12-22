#pragma once

#include <string.h>
#include <types.h>

#include "extra/stage_geom_math.h"

// Pure host-testable Project+ 3.2.1 Tech Practice driver core. Zero Brawl
// headers so all state machines, projectile timing tables, cliff-hang box
// snap math, wavedash target zone math, target patrol logic, and solo CPU
// standby transitions compile identically on PC (`make check-host`) and
// PowerPC (MWCC 4.2).
//
// Verified Project+ 3.2.1 ground truth:
//  - Neutral B projectile startup & short-hop physics: Fit*.pac attributes
//    (+0x0C Ground_Brake, +0x30 Jump_Squat, +0x44 Mini_Jump_Speed_Y,
//    +0x64 Air_Accel_Y) and SpecialN / SpecialAirN PSA scripts.
//  - Cliff-hang box geometry: Ledge.asm:16-52 (HOOK @ 0x8013598C -> 0x8056F608)
//    cancels negative offsetX (-4.0f * scale) on the front reach so the P+ grab
//    box spans [posX + lr*offsetX, posX + lr*(width + ecbHalfFront)] x
//    [posY + offsetY, posY + offsetY + height] (grCollStatus +0x3C..+0x48).
//  - Cliff_Wait auto-fall timer: RA-Basic[0] (0x20000000) -> RA-Bit[18] (0x8087ABC4).
//  - 5-ledge-grab invuln counter: LA-Basic[79] (0x1000004F, Ledge.asm:495-513).
//  - Wavedash initial speed & decay: v0 = 3.1 * cos(16.26 deg) * 0.9 = 2.6784,
//    10f Landing_Fall_Special (AirDodge.asm:77-302).
namespace tm {
namespace extra {
    enum PracticeDrillId {
        kPracticeDrillNone = 0,
        kPracticeDrillLedgedash = 1,
        kPracticeDrillWavedash = 2,
        kPracticeDrillLCancel = 3,
        kPracticeDrillFloatDjc = 4,
        kPracticeDrillPowershield = 5,
        kPracticeDrillRar = 6,
        kPracticeDrillDacus = 7,
        kPracticeDrillBReverse = 8,
        kPracticeDrillCancelSprint = 9,
        kPracticeDrillFlowCourse = 10,
        kPracticeDrillReactionLab = 11,
        kPracticeDrillTechchaseEscape = 12,
        kPracticeDrillRecoverySweetspot = 13,
        kPracticeDrillCrouchCancel = 14,
        kPracticeDrillSnakeRecovery = 15,
        kPracticeDrillCount = 16
    };

    inline u8 clampPracticeDrillId(u8 drillId)
    {
        return drillId < kPracticeDrillCount ? drillId : static_cast<u8>(kPracticeDrillNone);
    }

    enum PsAttackMode {
        kPsAtkProjectile = 0,
        kPsAtkPhysical = 1,
        kPsAtkModeCount = 2
    };

    enum PsHeight {
        kPsHeightLow = 0,
        kPsHeightMid = 1,
        kPsHeightHigh = 2,
        kPsHeightGround = 3,
        kPsHeightRandom = 4,
        kPsHeightCount = 5
    };

    enum PsCadence {
        kPsCadenceSlow = 0,
        kPsCadenceMedium = 1,
        kPsCadenceFast = 2,
        kPsCadenceRandom = 3,
        kPsCadenceCount = 4
    };

    enum LedgeResetSide {
        kLedgeSideSame = 0,
        kLedgeSideOpposite = 1,
        kLedgeSideRandom = 2,
        kLedgeSideCount = 3
    };

    enum LedgeInvulnLimit {
        kLedgeInvulnPPlus5 = 0,
        kLedgeInvulnUnlimited = 1,
        kLedgeInvulnCount = 2
    };

    enum LedgeStartMode {
        kLedgeStartDrop = 0,
        kLedgeStartOnLedge = 1,
        kLedgeStartCount = 2
    };

    enum PracticeTargetMode {
        kTargetOff = 0,
        kTargetStationary = 1,
        kTargetShielding = 2,
        kTargetMoving = 3,
        kTargetModeCount = 4
    };

    enum WdZoneOutcome {
        kWdZoneNone = 0,
        kWdZoneHit = 1,
        kWdZoneShort = 2,
        kWdZoneOvershoot = 3
    };

    enum StandbyTransition {
        kStandbyNoop = 0,
        kStandbyEnter = 1,
        kStandbyHold = 2,
        kStandbyExit = 3
    };

    enum PracticeBtnMask {
        kPrBtnAttack = 0x1,
        kPrBtnSpecial = 0x2,
        kPrBtnJump = 0x4,
        kPrBtnGuard = 0x8
    };

    enum ProjectileFlags {
        kProjFlagNone = 0,
        kProjFlagHoldRelease = 1 << 0,
        kProjFlagChargeTap = 1 << 1,
        kProjFlagGroundOnly = 1 << 2,
        kProjDirNeutral = 0 << 3,
        kProjDirSide = 1 << 3,
        kProjDirUp = 2 << 3,
        kProjDirDown = 3 << 3,
        kProjFlagDirMask = 3 << 3,
        kProjFlagFullHop = 1 << 5,
        kProjFlagDoubleTap = 1 << 6,
        kProjFlagPullToss = 1 << 7
    };

    enum PsMovement {
        kPsMoveStill = 0,
        kPsMovePace = 1,
        kPsMoveCount = 2
    };

    struct PracticeConfig {
        u8 psAttackMode;
        u8 psHeight;
        u8 psCadence;
        u8 ledgeResetSide;
        u8 ledgeAutoReset;
        u8 ledgeInvulnLimit;
        u8 lcancelTarget;
        u8 floatDjcTarget;
        u8 wdTargetZone;
        u8 psMovement;
        u8 ledgeStartMode;
        u8 reserved;
    };

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static inline void practiceConfigDefaults(PracticeConfig& cfg)
    {
        static const u8 kDefs[11] = {
            kPsAtkProjectile, kPsHeightLow, kPsCadenceMedium,
            kLedgeSideSame, 1, kLedgeInvulnPPlus5,
            kTargetOff, kTargetOff, 0, kPsMoveStill, kLedgeStartDrop
        };
        memset(&cfg, 0, sizeof(cfg));
        memcpy(&cfg.psAttackMode, kDefs, 11);
    }

    static inline void sanitizePracticeConfig(PracticeConfig& cfg)
    {
        static const u8 kMax[11] = {
            kPsAtkModeCount, kPsHeightCount, kPsCadenceCount,
            kLedgeSideCount, 2, kLedgeInvulnCount,
            kTargetModeCount, kTargetModeCount, 2, kPsMoveCount, kLedgeStartCount
        };
        static const u8 kDef[11] = {
            kPsAtkProjectile, kPsHeightLow, kPsCadenceMedium,
            kLedgeSideSame, 1, kLedgeInvulnPPlus5,
            kTargetOff, kTargetOff, 0, kPsMoveStill, kLedgeStartDrop
        };
        u8* f = &cfg.psAttackMode;
        for (int i = 0; i < 11; i++)
        {
            if (i == 4 || i == 8 || i == 9)
            {
                f[i] = f[i] != 0 ? 1 : 0;
            }
            else if (f[i] >= kMax[i])
            {
                f[i] = kDef[i];
            }
        }
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // -------------------------------------------------------------------------
    // 1. Powershield Projectile Table & CPU Driver (verified P+ 3.2.1 Fit*.pac)
    // -------------------------------------------------------------------------
    struct ProjectileProfile {
        u8 ftKind;
        u8 shStartup;
        u8 shAirFrames;
        u8 holdBFrames;
        u8 flags;
        u8 spacing;
        u8 auxParam; // ChargeTap: wait frames; DoubleTap: 2nd-tap gap; FullHop: FH air frames
    };

#if defined(__MWERKS__) && !defined(TM_MODULE_EXTRA_DRILLS)
    static inline const ProjectileProfile* findProjectileProfile(int) { return NULL; }
#else
#ifdef __MWERKS__
#pragma dont_inline on
#endif
    // Verified P+ 3.2.1b cast projectile profiles (29 fighters).
    // Squirtle Water Gun (FitPokeZenigame.pac) is a 0-dmg unshieldable windbox
    // stream and is omitted so Squirtle cleanly falls back to Physical (Jab).
    static inline const ProjectileProfile* findProjectileProfile(int ftKind)
    {
        static const ProjectileProfile kTable[] = {
            {0x06,  8, 20,  1, kProjFlagDoubleTap,                                     36,  8}, // Fox (SHDL)
            {0x13, 12, 24,  1, kProjFlagNone,                                          36,  0}, // Falco
            {0x2C, 14, 25,  1, kProjFlagNone,                                          36,  0}, // Wolf
            {0x00, 13, 31,  1, kProjFlagFullHop,                                       32, 51}, // Mario (FH Fireball)
            {0x08, 16, 42,  1, kProjFlagNone,                                          34,  0}, // Luigi
            {0x03, 21, 54,  1, kProjDirSide,                                           38,  0}, // Samus (Side-B Missile)
            {0x02, 22, 29,  1, kProjDirSide,                                           38,  0}, // Link (Side-B Boomerang)
            {0x29, 20, 29,  1, kProjDirSide,                                           38,  0}, // Toon Link (Side-B Boomerang)
            {0x17, 12, 29,  6, kProjFlagHoldRelease,                                   38,  0}, // Pit
            {0x07, 18, 33,  1, kProjFlagNone,                                          32,  0}, // Pikachu
            {0x21, 14, 31,  1, kProjFlagChargeTap | kProjFlagGroundOnly,               36, 28}, // Lucario (Aura Sphere)
            {0x26, 15, 36,  1, kProjFlagChargeTap | kProjFlagGroundOnly,               36, 24}, // Mewtwo (Shadow Ball)
            {0x23, 24, 39,  1, kProjFlagNone,                                          38,  0}, // R.O.B. (Robo Beam)
            {0x0E, 11, 38,  1, kProjFlagChargeTap | kProjFlagGroundOnly,               34, 14}, // Sheik (Needles)
            {0x18, 15, 30,  2, kProjFlagHoldRelease,                                   36,  0}, // ZSS
            {0x1B, 12, 34,  6, kProjFlagHoldRelease,                                   34,  0}, // Diddy (Peanut Popgun)
            {0x0F, 16, 30,  1, kProjFlagGroundOnly,                                    30,  0}, // Popo (Ice Shot)
            {0x12, 17, 31,  1, kProjFlagNone,                                          30,  0}, // G&W (Chef)
            {0x04, 18, 40,  8, kProjDirUp | kProjFlagHoldRelease,                      34,  0}, // Yoshi (Up-B Egg Throw)
            {0x05, 22, 39,  1, kProjDirUp | kProjFlagGroundOnly,                       36,  0}, // Kirby (Up-B Final Cutter)
            {0x0A, 15, 35,  1, kProjDirSide,                                           32,  0}, // Ness (Side-B PK Fire)
            {0x0B, 16, 26, 14, kProjFlagHoldRelease | kProjFlagGroundOnly,             30,  0}, // Bowser (Fire Breath)
            {0x0C, 12, 42,  1, kProjDirDown | kProjFlagPullToss | kProjFlagGroundOnly, 34,  0}, // Peach (Down-B Turnip -> Toss)
            {0x0D, 16, 43, 20, kProjDirSide | kProjFlagHoldRelease | kProjFlagGroundOnly, 36, 0}, // Zelda (Side-B Din's Fire)
            {0x19,  8, 28,  1, kProjDirSide,                                           34,  0}, // Olimar (Side-B Pikmin; B pluck if 0)
            {0x1A, 15, 27,  1, kProjDirSide,                                           36,  0}, // Lucas (Side-B PK Fire)
            {0x1F, 21, 40,  1, kProjDirSide,                                           36,  0}, // Ivysaur (Side-B Razor Leaf)
            {0x20, 17, 33,  1, kProjDirSide,                                           36,  0}, // Dedede (Side-B Waddle Dee)
            {0x2E, 19, 32, 22, kProjFlagHoldRelease | kProjFlagGroundOnly,             36,  0}  // Snake (Neutral-B Grenade)
        };
        for (u32 i = 0; i < sizeof(kTable) / sizeof(kTable[0]); i++)
        {
            if (static_cast<int>(kTable[i].ftKind) == ftKind)
            {
                return &kTable[i];
            }
        }
        return NULL;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
#endif

    inline bool hasNeutralBProjectile(int ftKind) { return findProjectileProfile(ftKind) != NULL; }

    inline u8 resolvePsAttackMode(u8 requestedMode, int cpuFtKind)
    {
        return (requestedMode == kPsAtkProjectile && findProjectileProfile(cpuFtKind) != NULL)
                   ? static_cast<u8>(kPsAtkProjectile)
                   : static_cast<u8>(kPsAtkPhysical);
    }

    inline int psEffectiveAirFrames(const ProjectileProfile& prof)
    {
        return ((prof.flags & kProjFlagFullHop) != 0u && prof.auxParam > prof.shAirFrames)
                   ? static_cast<int>(prof.auxParam)
                   : static_cast<int>(prof.shAirFrames);
    }

    inline bool psMustGroundFire(const ProjectileProfile& prof)
    {
        return ((prof.flags & (kProjFlagGroundOnly | kProjFlagChargeTap | kProjFlagPullToss)) != 0u)
               || (psEffectiveAirFrames(prof) - static_cast<int>(prof.shStartup)
                   - static_cast<int>(prof.holdBFrames) - 2 < 2);
    }

    static inline u16 psCadenceDelay(u8 cadence, u32& rng)
    {
        static const u8 kFixed[3] = {65, 38, 16};
        return cadence < 3u ? static_cast<u16>(kFixed[cadence]) : static_cast<u16>(18u + (geomNextRng(rng) % 51u));
    }

    inline u8 psResolveHeight(u8 heightMode, bool groundOnly, u32& rng)
    {
        if (groundOnly)
        {
            return kPsHeightGround;
        }
        return heightMode == kPsHeightRandom ? static_cast<u8>(geomNextRng(rng) % 4u)
                                             : (heightMode < kPsHeightRandom ? heightMode : static_cast<u8>(kPsHeightLow));
    }

    inline u8 psShortHopPressDelay(const ProjectileProfile& prof, u8 resolvedHeight)
    {
        if (resolvedHeight == kPsHeightGround || psMustGroundFire(prof))
        {
            return 0u;
        }
        if (resolvedHeight == kPsHeightHigh)
        {
            return 1u;
        }
        int avail = psEffectiveAirFrames(prof) - static_cast<int>(prof.shStartup)
                    - static_cast<int>(prof.holdBFrames) - 2;
        if (avail < 2)
        {
            avail = 2;
        }
        return static_cast<u8>(resolvedHeight == kPsHeightMid ? (avail / 2 < 2 ? 2 : avail / 2) : avail);
    }

    enum PsCpuPhase {
        kPsCpuIdle = 0,
        kPsCpuJumpSquat = 1,
        kPsCpuAirDelay = 2,
        kPsCpuFireHold = 3,
        kPsCpuChargeWait = 4,
        kPsCpuDoubleWait = 5
    };

    struct PsCpuState {
        u8 phase;
        u8 resolvedHeight;
        u8 airWaitTarget;
        u8 holdRemaining;
        u8 placed;
        s8 paceDir; // -1 / 0 / +1 between projectile shots when psMovement == kPsMovePace
        u16 timer;
        u16 cooldown;
        u32 rng;
    };

    struct PsCpuInput {
        int cpuFtKind;
        int cpuStatus;
        bool cpuAir;
        bool cpuCanAct;
        bool cpuOutOfPlay;
        bool hmnOutOfPlay;
        float cpuX;
        float cpuLr;
        float hmnX;
        float floorLeft;
        float floorRight;
        bool cpuHoldingItem; // Peach Turnip / Snake held item ready to throw
        bool cpuNeedPrep;    // Olimar has 0 Pikmin and needs Neutral-B pluck first
    };

    struct PsCpuOutput {
        bool active;
        bool wantIntangible;
        u32 buttons;
        float stickX;
        float stickY;
    };

    static inline float psPhysicalJabRange(int ftKind)
    {
        // Wide/heavy pushbox fighters (DK, Bowser, Ganondorf, Charizard, Dedede,
        // Ike, ROB, Giga Bowser) have pushbox contact around 10..13u and long jabs.
        static const u8 kHeavy[8] = {0x01, 0x0B, 0x14, 0x1D, 0x20, 0x22, 0x23, 0x30};
        for (int i = 0; i < 8; i++)
        {
            if (ftKind == kHeavy[i])
            {
                return 13.0f;
            }
        }
        return 8.0f;
    }

    inline void psCpuStateReset(PsCpuState& st)
    {
        u32 seed = st.rng != 0 ? st.rng : 0x6A09E667u;
        memset(&st, 0, sizeof(st));
        st.rng = seed;
        st.cooldown = 20u;
    }

    static inline void stepPsPracticeCpu(const PsCpuInput& in, const PracticeConfig& cfg, PsCpuState& st, PsCpuOutput& out)
    {
        out.active = false;
        out.wantIntangible = false;
        out.buttons = 0u;
        out.stickX = 0.0f;
        out.stickY = 0.0f;
        if (in.hmnOutOfPlay || in.cpuOutOfPlay)
        {
            st.phase = kPsCpuIdle;
            return;
        }

        const ProjectileProfile* prof = (cfg.psAttackMode == kPsAtkProjectile)
                                            ? findProjectileProfile(in.cpuFtKind)
                                            : NULL;
        out.active = true;
        out.wantIntangible = (prof != NULL);
        if (prof == NULL)
        {
            if (st.phase != kPsCpuIdle)
            {
                st.phase = kPsCpuIdle;
                st.timer = 0u;
            }
        }
        else if (st.phase == kPsCpuJumpSquat)
        {
            if (in.cpuAir)
            {
                st.phase = kPsCpuAirDelay;
                st.timer = 0u;
            }
            else
            {
                if (++st.timer >= 10u)
                {
                    st.phase = kPsCpuIdle;
                    st.cooldown = 12u;
                }
                else if ((prof->flags & kProjFlagFullHop) != 0u)
                {
                    out.buttons = kPrBtnJump;
                }
                return;
            }
        }

        u32 btn = 0u;
        float sx = 0.0f;
        float sy = 0.0f;
        float toward = (in.hmnX >= in.cpuX) ? 1.0f : -1.0f;
        bool setCd = false;
        bool fire = false;

        if (st.phase == kPsCpuAirDelay)
        {
            if (!in.cpuAir)
            {
                st.phase = kPsCpuIdle;
                setCd = true;
            }
            else if (++st.timer >= st.airWaitTarget)
            {
                fire = true;
            }
        }
        else if (st.phase == kPsCpuDoubleWait)
        {
            if (!in.cpuAir)
            {
                st.phase = kPsCpuIdle;
                setCd = true;
            }
            else if (--st.timer == 0u)
            {
                btn = kPrBtnSpecial;
                st.phase = kPsCpuIdle;
                setCd = true;
            }
        }
        else if (st.phase == kPsCpuFireHold || st.phase == kPsCpuChargeWait)
        {
            bool done = (--st.timer == 0u);
            if (st.phase == kPsCpuFireHold)
            {
                btn = kPrBtnSpecial;
                u8 dir = static_cast<u8>(prof->flags & kProjFlagDirMask);
                if (dir == kProjDirSide || dir == kProjDirUp || prof->ftKind == 0x2Eu)
                {
                    sx = toward * 0.85f;
                }
            }
            else if (done)
            {
                btn = kPrBtnSpecial;
            }
            if (done)
            {
                st.phase = kPsCpuIdle;
                setCd = true;
            }
        }
        else if (prof != NULL && (prof->flags & kProjFlagChargeTap) != 0u && !in.cpuCanAct && in.cpuStatus == 0x117)
        {
            // Safety release if a charge-tap fighter is ever left in SpecialNHold.
            if (++st.timer >= 12u)
            {
                btn = kPrBtnSpecial;
                st.timer = 0u;
                setCd = true;
            }
        }
        else if (st.cooldown > 0u)
        {
            st.cooldown--;
            if (cfg.psMovement == kPsMovePace && prof != NULL && !in.cpuAir && in.cpuCanAct)
            {
                float dx = in.hmnX - in.cpuX;
                float absDx = dx < 0.0f ? -dx : dx;
                if (st.cooldown > 4u)
                {
                    if (st.paceDir == 0)
                    {
                        st.paceDir = (geomNextRng(st.rng) & 1u) ? 1 : -1;
                    }
                    float loX = in.floorLeft + 12.0f;
                    float hiX = in.floorRight - 12.0f;
                    float sp = static_cast<float>(prof->spacing);
                    if (in.cpuX <= loX && st.paceDir < 0)
                    {
                        st.paceDir = 1;
                    }
                    else if (in.cpuX >= hiX && st.paceDir > 0)
                    {
                        st.paceDir = -1;
                    }
                    else if (absDx > sp + 14.0f)
                    {
                        st.paceDir = toward > 0.0f ? 1 : -1;
                    }
                    else if (absDx < sp - 10.0f)
                    {
                        st.paceDir = toward > 0.0f ? -1 : 1;
                    }
                    sx = static_cast<float>(st.paceDir) * 0.50f;
                }
                else if (in.cpuLr * toward < 0.0f)
                {
                    sx = toward * 0.35f;
                }
            }
        }
        else if (!in.cpuAir && in.cpuCanAct)
        {
            float dx = in.hmnX - in.cpuX;
            float absDx = dx < 0.0f ? -dx : dx;
            float physRange = psPhysicalJabRange(in.cpuFtKind);
            float stallRange = physRange + 7.0f;
            float d = absDx - (prof != NULL ? static_cast<float>(prof->spacing) : (physRange - 16.0f));
            float move = 0.0f;
            bool stallJab = (prof == NULL && absDx <= stallRange && st.timer >= 14u);
            if (!stallJab && d > 26.0f)
            {
                move = 1.0f;
            }
            else if (!stallJab && d > 16.0f)
            {
                move = 0.65f;
            }
            else if (prof != NULL && d < -12.0f
                     && ((toward > 0.0f) ? (in.cpuX > in.floorLeft + 10.0f) : (in.cpuX < in.floorRight - 10.0f)))
            {
                move = -0.55f;
            }
            else if (in.cpuLr * toward < 0.0f)
            {
                move = 0.35f;
            }
            if (move != 0.0f)
            {
                sx = toward * move;
                if (prof == NULL && absDx <= stallRange && st.timer < 30u)
                {
                    st.timer++;
                }
            }
            else if (prof == NULL)
            {
                st.timer = 0u;
                btn = kPrBtnAttack;
                setCd = true;
            }
            else
            {
                bool mustGround = psMustGroundFire(*prof) || in.cpuNeedPrep;
                u8 h = mustGround
                           ? static_cast<u8>(kPsHeightGround)
                           : (cfg.psHeight == kPsHeightRandom ? static_cast<u8>(geomNextRng(st.rng) & 3u) : cfg.psHeight);
                st.resolvedHeight = h;
                if (h == kPsHeightGround)
                {
                    fire = true;
                }
                else
                {
                    btn = kPrBtnJump;
                    st.airWaitTarget = psShortHopPressDelay(*prof, h);
                    st.phase = kPsCpuJumpSquat;
                    st.timer = 0u;
                }
            }
        }

        if (fire)
        {
            if (in.cpuHoldingItem && ((prof->flags & kProjFlagPullToss) != 0u || prof->ftKind == 0x2Eu))
            {
                btn = kPrBtnAttack;
                sx = toward;
                st.phase = kPsCpuIdle;
                setCd = true;
            }
            else if ((prof->flags & kProjFlagPullToss) != 0u)
            {
                btn = kPrBtnSpecial;
                u8 dir = static_cast<u8>(prof->flags & kProjFlagDirMask);
                if (dir == kProjDirDown) sy = -0.95f;
                else if (dir == kProjDirSide) sx = toward * 0.95f;
                st.phase = kPsCpuIdle;
                st.cooldown = 12u;
            }
            else if (in.cpuNeedPrep)
            {
                btn = kPrBtnSpecial;
                st.phase = kPsCpuIdle;
                st.cooldown = 12u;
            }
            else
            {
                btn = kPrBtnSpecial;
                u8 dir = static_cast<u8>(prof->flags & kProjFlagDirMask);
                if (dir == kProjDirSide) sx = toward * 0.95f;
                else if (dir == kProjDirUp) sy = 0.95f;
                else if (dir == kProjDirDown) sy = -0.95f;

                if ((prof->flags & kProjFlagChargeTap) != 0u)
                {
                    st.phase = kPsCpuChargeWait;
                    st.timer = prof->auxParam > 0u ? static_cast<u16>(prof->auxParam) : 16u;
                }
                else if ((prof->flags & kProjFlagDoubleTap) != 0u && in.cpuAir && prof->auxParam > 0u
                         && static_cast<int>(st.airWaitTarget) + static_cast<int>(prof->auxParam)
                                + static_cast<int>(prof->shStartup) <= static_cast<int>(prof->shAirFrames))
                {
                    st.phase = kPsCpuDoubleWait;
                    st.timer = static_cast<u16>(prof->auxParam);
                }
                else if (prof->holdBFrames > 1u)
                {
                    st.phase = kPsCpuFireHold;
                    st.timer = static_cast<u16>(prof->holdBFrames - 1u);
                }
                else
                {
                    st.phase = kPsCpuIdle;
                    setCd = true;
                }
            }
        }
        if (setCd)
        {
            static const u8 kCad[3] = {65, 38, 16};
            st.cooldown = cfg.psCadence < 3u ? static_cast<u16>(kCad[cfg.psCadence])
                                             : static_cast<u16>(18u + (geomNextRng(st.rng) % 51u));
            if (cfg.psMovement == kPsMovePace && prof != NULL)
            {
                st.paceDir = (geomNextRng(st.rng) & 1u) ? 1 : -1;
            }
        }
        out.buttons = btn;
        out.stickX = sx;
        out.stickY = sy;
    }

    // -------------------------------------------------------------------------
    // 2. Ledgedash Active Ledge-Snap, Cliff-Hang Box Math & Auto-Reset
    // -------------------------------------------------------------------------
    struct CliffHangBox {
        float offsetX;
        float offsetY;
        float width;
        float height;
    };

    inline void computeCliffSnapSpawn(float ledgeX, float ledgeY, float ledgeDir, const CliffHangBox& b,
                                      float& outX, float& outY)
    {
        bool ok = b.width > 1.0f && b.width < 40.0f && b.height > 1.0f && b.height < 40.0f
                  && b.offsetX >= -20.0f && b.offsetX <= 25.0f && b.offsetY >= -15.0f && b.offsetY <= 30.0f;
        float dx = 0.5f * (ok ? b.width : 10.0f);
        dx = dx < 4.5f ? 4.5f : (dx > 12.0f ? 12.0f : dx);
        float dy = (ok ? b.offsetY : 9.0f) + 0.45f * (ok ? b.height : 10.0f);
        dy = dy < 2.0f ? 2.0f : (dy > 24.0f ? 24.0f : dy);
        outX = ledgeX - (ledgeDir >= 0.0f ? dx : -dx);
        outY = ledgeY - dy;
    }

    // Natural above-ledge drop spawn for Ledgedash Trainer: places the fighter
    // outside the stage floor lip (clearing front ECB half-width by >= 1.5u
    // while staying inside P+ 3.2.1b's Ledge.asm cliff-hang reach) and calibrated
    // by gravity/max-fall for ~14-21f of visible descent onto the ledge.
    inline void computeCliffDropSpawn(float ledgeX, float ledgeY, float ledgeDir, const CliffHangBox& b,
                                      float gravity, float maxFall, float ecbHalf,
                                      float& outX, float& outY)
    {
        bool ok = b.width > 1.0f && b.width < 40.0f && b.height > 1.0f && b.height < 40.0f
                  && b.offsetX >= -20.0f && b.offsetX <= 25.0f && b.offsetY >= -15.0f && b.offsetY <= 30.0f;
        float bw = ok ? b.width : 10.0f;
        float offY = ok ? b.offsetY : 9.0f;
        float g = (gravity >= 0.03f && gravity <= 0.40f) ? gravity : 0.10f;
        float mf = (maxFall >= 0.60f && maxFall <= 5.0f) ? maxFall : 2.0f;
        float eh = (ecbHalf >= 1.5f && ecbHalf <= 8.5f) ? ecbHalf : 3.5f;

        float minDx = eh + 1.5f;
        if (minDx < 5.0f) minDx = 5.0f;
        float maxDx = bw + eh * 0.5f - 1.5f;
        if (maxDx < minDx) maxDx = minDx;
        float dx = 0.55f * bw;
        if (dx < minDx) dx = minDx;
        if (dx > maxDx) dx = maxDx;

        float vy = 0.0f;
        float dropDist = 0.0f;
        for (int f = 0; f < 15; f++)
        {
            vy += g;
            if (vy > mf) vy = mf;
            dropDist += vy;
        }
        float aboveLedge = dropDist - offY;
        if (aboveLedge < 5.0f) aboveLedge = 5.0f;
        if (aboveLedge > 18.0f) aboveLedge = 18.0f;

        outX = ledgeX - (ledgeDir >= 0.0f ? dx : -dx);
        outY = ledgeY + aboveLedge;
    }

    enum {
        kLedgeGraceLedgedash = 60,
        kLedgeGraceGroundedMiss = 45,
        kLedgeGraceSd = 16,
        kLedgeWatchdogDrop = 40,
        kLedgeWatchdogSnap = 8
    };

    inline u8 pickNextLedgeSide(u8 currentSide, u8 resetSideMode, u32& rng)
    {
        u8 cur = currentSide & 1u;
        return resetSideMode == kLedgeSideOpposite ? static_cast<u8>(1u - cur)
                                                   : (resetSideMode == kLedgeSideRandom
                                                          ? static_cast<u8>(geomNextRng(rng) & 1u)
                                                          : cur);
    }

    struct LedgeDriverState {
        u8 activeSide;
        u8 snapPending;
        u8 snapWatchdog;
        u8 snapRetries;
        u8 waitGrace;
        u8 syncedSeq;
        u8 prevAutoReset; // 0 = unset, 1 = off, 2 = on
        u32 lastSeenLedgeSeq;
        u32 snapCount;
        u32 rng;
    };

    struct LedgeDriverInput {
        int hmnStatus;
        bool hmnOutOfPlay;
        float hmnY;
        float ledgeY;
        u32 ledgeSeq;
        u8 lastLedgeOutcome;
        bool dpadLeftEdge;
        bool dpadRightEdge;
        u8 missingLedgeMask; // bit 0: left missing, bit 1: right missing (0 = both present)
    };

    struct LedgeDriverAction {
        bool doSnap;
        u8 snapSide;
        bool holdCliffTimer;
        bool clearGrabCounter;
        bool stageLacksLedges;
    };

    inline void ledgeDriverReset(LedgeDriverState& st)
    {
        u32 seed = st.rng != 0 ? st.rng : 0xBB67AE85u;
        memset(&st, 0, sizeof(st));
        st.rng = seed;
        st.snapPending = 1u;
    }

    inline void stepLedgeDriver(const LedgeDriverInput& in, const PracticeConfig& cfg, LedgeDriverState& st,
                                LedgeDriverAction& act)
    {
        const bool hasLeft = (in.missingLedgeMask & 1u) == 0u;
        const bool hasRight = (in.missingLedgeMask & 2u) == 0u;
        const bool unlim = (cfg.ledgeInvulnLimit == kLedgeInvulnUnlimited);
        const bool onLedge = (in.hmnStatus >= 0x73 && in.hmnStatus <= 0x75);
        const bool onTether = (in.hmnStatus >= 0x7F && in.hmnStatus <= 0x82);
        const bool onLedgeOrTether = onLedge || onTether;
        const bool dropEntry = (cfg.ledgeStartMode != kLedgeStartOnLedge);
        const u8 curAuto = cfg.ledgeAutoReset != 0 ? 2u : 1u;
        const bool reEnabledAuto = (st.prevAutoReset == 1u && curAuto == 2u);
        st.prevAutoReset = curAuto;
        act.doSnap = false;
        act.holdCliffTimer = false;
        act.clearGrabCounter = false;
        act.stageLacksLedges = (!hasLeft && !hasRight);
        if (act.stageLacksLedges)
        {
            st.snapPending = 0u;
            st.snapWatchdog = 0u;
            st.snapRetries = 0u;
            st.waitGrace = 0u;
            act.snapSide = st.activeSide;
            return;
        }
        act.holdCliffTimer = (in.hmnStatus == 0x75);
        act.clearGrabCounter = unlim && !act.holdCliffTimer;

        if (!hasLeft && st.activeSide == 0u)
        {
            st.activeSide = 1u;
        }
        else if (!hasRight && st.activeSide != 0u)
        {
            st.activeSide = 0u;
        }

        if (!st.syncedSeq)
        {
            st.lastSeenLedgeSeq = in.ledgeSeq;
            st.syncedSeq = 1u;
        }
        if ((in.dpadLeftEdge && hasLeft) || (in.dpadRightEdge && hasRight))
        {
            st.activeSide = (in.dpadLeftEdge && hasLeft) ? 0u : 1u;
            st.snapPending = 1u;
            st.waitGrace = st.snapWatchdog = st.snapRetries = 0u;
            st.lastSeenLedgeSeq = in.ledgeSeq;
        }
        if (onLedgeOrTether)
        {
            st.snapWatchdog = st.snapRetries = 0u;
            st.waitGrace = 0u;
        }

        if (cfg.ledgeAutoReset == 0)
        {
            // Cancel any pending auto-reset countdown immediately when turned Off,
            // and avoid consuming ledgeSeq while Auto-Reset is disabled.
            st.waitGrace = 0u;
        }
        else
        {
            if (reEnabledAuto)
            {
                st.lastSeenLedgeSeq = in.ledgeSeq;
                if (!onLedgeOrTether && !st.snapPending && st.waitGrace == 0u)
                {
                    st.snapPending = 1u;
                    st.snapRetries = 0u;
                }
            }
            if (in.ledgeSeq != st.lastSeenLedgeSeq)
            {
                st.lastSeenLedgeSeq = in.ledgeSeq;
                st.snapWatchdog = 0u;
                if (!st.snapPending && !onLedgeOrTether)
                {
                    if (in.lastLedgeOutcome == 5u)
                    {
                        st.waitGrace = kLedgeGraceSd;
                    }
                    else if (in.lastLedgeOutcome == 1u || in.lastLedgeOutcome == 2u)
                    {
                        st.waitGrace = kLedgeGraceLedgedash;
                    }
                    else
                    {
                        st.waitGrace = kLedgeGraceGroundedMiss;
                    }
                }
            }
            else if (!st.snapPending && st.waitGrace == 0u && !onLedgeOrTether && in.hmnOutOfPlay)
            {
                st.waitGrace = kLedgeGraceSd;
            }
        }

        if (st.waitGrace > 0u && --st.waitGrace == 0u)
        {
            if (hasLeft && hasRight)
            {
                u8 cur = st.activeSide & 1u;
                st.activeSide = cfg.ledgeResetSide == kLedgeSideOpposite
                                    ? static_cast<u8>(1u - cur)
                                    : (cfg.ledgeResetSide == kLedgeSideRandom ? static_cast<u8>(geomNextRng(st.rng) & 1u)
                                                                              : cur);
            }
            else
            {
                st.activeSide = hasLeft ? 0u : 1u;
            }
            st.snapPending = 1u;
            st.snapRetries = 0u;
        }
        if (st.snapWatchdog > 0u && --st.snapWatchdog == 0u && !onLedgeOrTether && !in.hmnOutOfPlay
            && st.snapRetries < 4u)
        {
            st.snapRetries++;
            st.snapPending = 1u;
        }
        if (st.snapPending && in.hmnStatus != 0xBD && in.hmnStatus != 0x10B)
        {
            u8 wd;
            if (dropEntry)
            {
                wd = st.snapRetries == 0u ? static_cast<u8>(kLedgeWatchdogDrop)
                     : (st.snapRetries == 1u ? 48u
                        : (st.snapRetries == 2u ? 56u
                           : (st.snapRetries == 3u ? 64u : 72u)));
            }
            else
            {
                wd = st.snapRetries == 0u ? static_cast<u8>(kLedgeWatchdogSnap)
                     : (st.snapRetries == 1u ? 14u
                        : (st.snapRetries == 2u ? 22u
                           : (st.snapRetries == 3u ? 32u : 45u)));
            }
            st.snapPending = 0u;
            st.snapWatchdog = wd;
            st.snapCount++;
            act.doSnap = true;
            act.clearGrabCounter |= unlim;
        }
        act.snapSide = st.activeSide;
    }

    // -------------------------------------------------------------------------
    // 3. L-Cancel & Float/Hover/DJC Target Driver
    // -------------------------------------------------------------------------
    inline u8 activeTargetMode(u8 activeDrill, const PracticeConfig& cfg)
    {
        if (activeDrill == kPracticeDrillLCancel)
        {
            return cfg.lcancelTarget < kTargetModeCount ? cfg.lcancelTarget : static_cast<u8>(kTargetOff);
        }
        if (activeDrill == kPracticeDrillFloatDjc)
        {
            return cfg.floatDjcTarget < kTargetModeCount ? cfg.floatDjcTarget : static_cast<u8>(kTargetOff);
        }
        return kTargetOff;
    }

    inline bool targetWantsNoReaction(u8 targetMode) { return targetMode == kTargetStationary; }

    inline void computeTargetAnchor(float hmnX, float hmnLr, float dist, const StageGeometry& geom, float& outX,
                                    float& outY, float& outLr)
    {
        float minX = geom.floor.valid ? (geom.floor.leftX + 10.0f) : -55.0f;
        float maxX = geom.floor.valid ? (geom.floor.rightX - 10.0f) : 55.0f;
        float d = hmnLr >= 0.0f ? dist : -dist;
        float x = hmnX + d;
        if (x < minX || x > maxX)
        {
            x = hmnX - d;
            if (x < minX) x = minX;
            if (x > maxX) x = maxX;
        }
        outX = x;
        outY = geom.floor.valid ? geom.floor.centerY : 0.0f;
        outLr = (hmnX >= x) ? 1.0f : -1.0f;
    }

    struct TargetCpuState {
        float anchorX;
        float anchorY;
        float anchorLr;
        bool anchorValid;
        float patrolDir;
    };

    struct TargetCpuInput {
        u8 targetMode;
        bool cpuAir;
        bool cpuCanAct;
        bool cpuOutOfPlay;
        float cpuX;
        float cpuLr;
        float hmnX;
        float floorLeft;
        float floorRight;
    };

    struct TargetCpuOutput {
        bool active;
        u32 buttons;
        float stickX;
        float stickY;
    };

    inline void targetCpuReset(TargetCpuState& st)
    {
        memset(&st, 0, sizeof(st));
        st.patrolDir = 1.0f;
    }

    inline void stepTargetCpu(const TargetCpuInput& in, TargetCpuState& st, TargetCpuOutput& out)
    {
        out.active = false;
        out.buttons = 0u;
        out.stickX = 0.0f;
        out.stickY = 0.0f;
        if (in.targetMode == kTargetOff || in.cpuOutOfPlay)
        {
            return;
        }
        out.active = true;
        if (in.cpuAir)
        {
            return;
        }
        if (in.targetMode == kTargetShielding)
        {
            out.buttons = kPrBtnGuard;
            return;
        }
        if (!in.cpuCanAct)
        {
            return;
        }
        if (in.targetMode == kTargetStationary)
        {
            float toward = (in.hmnX >= in.cpuX) ? 1.0f : -1.0f;
            if (in.cpuLr * toward < 0.0f)
            {
                out.stickX = toward * 0.30f;
            }
            return;
        }
        float lo = in.floorLeft + 16.0f;
        float hi = in.floorRight - 16.0f;
        if (hi <= lo + 4.0f)
        {
            lo = 0.5f * (in.floorLeft + in.floorRight) - 6.0f;
            hi = lo + 12.0f;
        }
        if (st.patrolDir == 0.0f || in.cpuX <= lo)
        {
            st.patrolDir = 1.0f;
        }
        else if (in.cpuX >= hi)
        {
            st.patrolDir = -1.0f;
        }
        out.stickX = st.patrolDir * 0.55f;
    }

    // -------------------------------------------------------------------------
    // 4. Wavedash / Waveland GX Target Zone (55% - 80% of P+ Wavedash Distance)
    // -------------------------------------------------------------------------
    inline float computeWavedashMaxDist(float groundBrake, float walkSpeedMax = 1.5f)
    {
        float brake = (groundBrake >= 0.015f && groundBrake <= 0.20f) ? groundBrake : 0.08f;
        float walkMax = (walkSpeedMax >= 0.5f && walkSpeedMax <= 3.0f) ? walkSpeedMax : 1.5f;
        float v = 2.976f * 0.9f;
        float dist = 0.0f;
        for (int f = 0; f < 10; f++)
        {
            dist += v;
            v -= (v > walkMax) ? (brake * 2.0f) : brake;
            if (v < 0.0f) v = 0.0f;
        }
        return dist;
    }

    enum {
        kWdZoneFlashFrames = 18,
        kWdHitRingFrames = 12,
        kWdMissHoldFrames = 20,
        kWdMissFadeFrames = 8,
        kWdMissTotalFrames = kWdMissHoldFrames + kWdMissFadeFrames
    };

    struct WdZoneState {
        u8 active;
        u8 lastOutcome;
        u8 flashFrames;
        u8 respawnPending;
        u8 syncedSeq;
        u8 fxKind;
        u8 fxFrames;
        u8 fxMaxFrames;
        float originX;
        float minX;
        float maxX;
        float y;
        float dir;
        float maxWdDist;
        float fxFootX;
        float fxPadMinX;
        float fxPadMaxX;
        float fxPadY;
        float fxMissDir;
        u32 lastSeenWdSeq;
        u32 attempts;
        u32 hits;
        u32 streak;
        u32 bestStreak;
    };

    inline void wdZoneReset(WdZoneState& z)
    {
        memset(&z, 0, sizeof(z));
        z.dir = 1.0f;
    }

    inline bool spawnWavedashZone(WdZoneState& z, float p1X, float p1Y, float p1Lr, float groundBrake,
                                  const StageGeometry& geom, float walkSpeedMax = 1.5f)
    {
        (void)p1Y;
        const float minF = geom.floor.leftX + 4.0f;
        const float maxF = geom.floor.rightX - 4.0f;
        if (!geom.floor.valid || maxF - minF < 8.0f)
        {
            z.active = 0u;
            return false;
        }
        float maxDist = computeWavedashMaxDist(groundBrake, walkSpeedMax);

        float dir = p1Lr >= 0.0f ? 1.0f : -1.0f;
        float farOff = maxDist * 0.80f;
        float farX = p1X + dir * farOff;
        if (farX < minF || farX > maxF)
        {
            dir = -dir;
            farX = p1X + dir * farOff;
        }
        float nearX = p1X + dir * (maxDist * 0.55f);
        float lo = nearX < farX ? nearX : farX;
        float hi = nearX < farX ? farX : nearX;
        if (lo < minF) lo = minF;
        if (lo > maxF - 2.5f) lo = maxF - 2.5f;
        if (hi < lo + 2.5f) hi = lo + 2.5f;
        if (hi > maxF) hi = maxF;

        z.active = 1u;
        z.respawnPending = 0u;
        z.originX = p1X;
        z.minX = lo;
        z.maxX = hi;
        z.y = geom.floor.centerY;
        z.dir = dir;
        z.maxWdDist = maxDist;
        return true;
    }

    inline u8 scoreWavedashZone(WdZoneState& z, float endX, bool wdSuccess)
    {
        if (!z.active)
        {
            return kWdZoneNone;
        }
        z.attempts++;
        u8 out = kWdZoneShort;
        if (wdSuccess && endX >= z.minX && endX <= z.maxX)
        {
            out = kWdZoneHit;
            z.hits++;
            if (++z.streak > z.bestStreak)
            {
                z.bestStreak = z.streak;
            }
        }
        else
        {
            if (wdSuccess && ((z.dir > 0.0f) ? (endX > z.maxX) : (endX < z.minX)))
            {
                out = kWdZoneOvershoot;
            }
            z.streak = 0u;
        }
        z.lastOutcome = out;
        z.flashFrames = static_cast<u8>(kWdZoneFlashFrames);
        z.respawnPending = 1u;
        z.fxFootX = endX;
        z.fxPadMinX = z.minX;
        z.fxPadMaxX = z.maxX;
        z.fxPadY = z.y;
        z.fxKind = out;
        z.fxMaxFrames = (out == kWdZoneHit) ? static_cast<u8>(kWdHitRingFrames)
                                            : static_cast<u8>(kWdMissTotalFrames);
        z.fxFrames = z.fxMaxFrames;
        if (out == kWdZoneHit)
        {
            z.fxMissDir = 0.0f;
        }
        else if (endX < z.minX)
        {
            z.fxMissDir = 1.0f;
        }
        else if (endX > z.maxX)
        {
            z.fxMissDir = -1.0f;
        }
        else
        {
            z.fxMissDir = 0.0f;
        }
        return out;
    }

    inline bool wdZoneTickFlash(WdZoneState& z)
    {
        if (z.flashFrames > 0u)
        {
            z.flashFrames--;
            return false;
        }
        if (z.respawnPending != 0u)
        {
            z.respawnPending = 0u;
            return true;
        }
        return false;
    }

    inline void wdZoneTickFx(WdZoneState& z)
    {
        if (z.fxFrames > 0u)
        {
            z.fxFrames--;
            if (z.fxFrames == 0u)
            {
                z.fxKind = kWdZoneNone;
            }
        }
    }

    inline float wdZoneFxAlpha(u8 fxKind, u8 fxFrames, u8 fxMaxFrames)
    {
        if (fxKind == kWdZoneNone || fxFrames == 0u || fxMaxFrames == 0u)
        {
            return 0.0f;
        }
        if (fxKind == kWdZoneHit)
        {
            float u = static_cast<float>(fxFrames) / static_cast<float>(fxMaxFrames);
            if (u > 1.0f) u = 1.0f;
            return u * u;
        }
        if (fxFrames > kWdMissFadeFrames)
        {
            return 1.0f;
        }
        return static_cast<float>(fxFrames) / static_cast<float>(kWdMissFadeFrames + 1);
    }

    inline void wdZoneHitRingRadii(u8 fxFrames, u8 fxMaxFrames, float& rIn, float& rOut)
    {
        if (fxFrames == 0u || fxMaxFrames == 0u)
        {
            rIn = 0.0f;
            rOut = 0.0f;
            return;
        }
        float t = static_cast<float>(fxMaxFrames - fxFrames) / static_cast<float>(fxMaxFrames);
        if (t < 0.0f) t = 0.0f;
        if (t > 1.0f) t = 1.0f;
        float inv = 1.0f - t;
        float e = 1.0f - inv * inv;
        rOut = 2.2f + e * 6.8f;
        float thick = 1.25f - 0.55f * e;
        rIn = rOut - thick;
        if (rIn < 0.4f) rIn = 0.4f;
    }

    // Exponentially damped, velocity-clamped anchor filter for native spatial-target
    // camera subjects (Break the Targets!, Wavedash Target Zone). Never teleports on
    // target break/respawn so Brawl's native cmAIController frames P1 + target like a
    // relaxed 1v1 without Din's Fire camera whip.
    static inline void stepSmoothCameraAnchor(float goalX, float goalY, bool& valid, float& curX, float& curY)
    {
        if (!math::isFinitef(goalX) || !math::isFinitef(goalY))
        {
            return;
        }
        if (!valid || !math::isFinitef(curX) || !math::isFinitef(curY))
        {
            curX = goalX;
            curY = goalY;
            valid = true;
            return;
        }
        const float kRate = 0.08f;
        const float kMaxStepX = 1.8f;
        const float kMaxStepY = 1.4f;
        float sx = (goalX - curX) * kRate;
        float sy = (goalY - curY) * kRate;
        if (sx > kMaxStepX) sx = kMaxStepX;
        else if (sx < -kMaxStepX) sx = -kMaxStepX;
        if (sy > kMaxStepY) sy = kMaxStepY;
        else if (sy < -kMaxStepY) sy = -kMaxStepY;
        curX += sx;
        curY += sy;
    }

    // -------------------------------------------------------------------------
    // 5. Solo Tech Practice CPU Standby State Machine
    // -------------------------------------------------------------------------
    inline bool shouldCpuStandby(u8 activeDrill, const PracticeConfig& cfg)
    {
        if (activeDrill == kPracticeDrillLCancel)
        {
            return cfg.lcancelTarget == kTargetOff;
        }
        if (activeDrill == kPracticeDrillFloatDjc)
        {
            return cfg.floatDjcTarget == kTargetOff;
        }
        return activeDrill == kPracticeDrillLedgedash || activeDrill == kPracticeDrillWavedash
               || activeDrill == kPracticeDrillRar || activeDrill == kPracticeDrillDacus
               || activeDrill == kPracticeDrillBReverse || activeDrill == kPracticeDrillCancelSprint
               || activeDrill == kPracticeDrillFlowCourse || activeDrill == kPracticeDrillRecoverySweetspot
               || activeDrill == kPracticeDrillSnakeRecovery;
    }

    inline u8 stepStandbyState(bool wantStandby, bool& isStandby)
    {
        if (wantStandby)
        {
            u8 tr = isStandby ? static_cast<u8>(kStandbyHold) : static_cast<u8>(kStandbyEnter);
            isStandby = true;
            return tr;
        }
        if (isStandby)
        {
            isStandby = false;
            return kStandbyExit;
        }
        return kStandbyNoop;
    }
}
}
