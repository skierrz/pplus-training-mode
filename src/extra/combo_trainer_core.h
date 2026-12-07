#pragma once

#include <string.h>
#include <types.h>

#include "extra/net_alloc.h"
#include "main/settings.h"

// Pure host-testable Combo Trainer state machine and 7-meter calculation core
// adapted from fudgepop01's SuperTraining (Codes/SuperTraining/main.cpp &
// FudgeMenu.h). Zero Brawl headers so all logic compiles and runs on PC via
// `make check-host`.
namespace tm {
namespace extra {
    enum {
        kCorrectNone = 0,            // soGroundShapeImpl::Correct_None
        kCorrectGroundCliffStop = 2, // soGroundShapeImpl::Correct_Ground_Cliff_Stop
        kCorrectAir = 5,             // soGroundShapeImpl::Correct_Air
        kRecoveryGraceFrames = 28,   // grace delay after actionable onstage / ledge / KO before next rep
        kComboKoResetFrames = 15     // brief 0.25s celebratory beat after KO (0xBD Dead) before Combo Lab reset
    };

    // True only when grounded on the main stage floor AND truly actionable in a
    // neutral/defensive ground status (Wait/Walk/Dash/Run/Turn/Squat/Guard) or
    // Teeter (Ottoto 0x7C / Ottoto_Wait 0x7D). Never true during Landing
    // (0x16..0x18), LandingFallSpecial (0x19), hitstun, or hitlag.
    inline bool isLandedSafeOnStage(int status, bool air, bool actionable, int hitstun, int hitlag, float x,
                                    float floorLeftX, float floorRightX)
    {
        if (air || hitstun > 0 || hitlag > 0 || x < floorLeftX || x > floorRightX)
        {
            return false;
        }
        if (status >= 0x16 && status <= 0x19)
        {
            return false;
        }
        if (status == 0x7C || status == 0x7D)
        {
            return true;
        }
        if (!actionable)
        {
            return false;
        }
        return (status >= 0x00 && status <= 0x09) || (status >= 0x11 && status <= 0x15)
               || status == 0x1A || status == 0x1B;
    }

    struct ComboSlotState {
        float anchorX;
        float anchorY;
        bool anchorValid;
        bool wasInHitstun;
        bool postResetArmed;
        bool restoreCorrect;    // explicit 1-frame flag: restores ground/air correct on next frame
        u8 restoreCorrectKind;  // kCorrectGroundCliffStop (grounded) or kCorrectAir (airborne)
        int comboTimer;
        int postResetTimer;
        int recoveryAirFrames;
        u8 recoveryGraceFrames; // countdown before next recovery rep warps
        u8 koResetTimer;        // brief celebratory beat on KO (0xBD Dead) before Combo Lab reset
        int maxHitlag;
        int maxHitstun;
        int maxShieldStun;
        int maxIasa;
        int maxLedgeIntang;
        int maxIntang;
        float diX;
        float diY;
        u32 resetCount;
        u32 recoveryResets;
        u8 lastCorrectWritten; // kCorrectNone, kCorrectAir, or 0xFF
        bool hadLedgeIntang;
    };

    struct ComboStepInput {
        int status;
        int hitlag;
        int hitstun;
        int shieldStun;
        int framesUntilIasa; // from extra::frameDataActIn (-1 if unknown, 0 if actionable)
        int xluFrames;       // game::Body::xluFrames (ledge / respawn intangibility)
        int invFrames;       // game::Body::invFrames
        bool bodyIntangible; // game::Body::intangible (spotdodge, roll, airdodge, invincible moves)
        bool onLedge;          // CliffCatch / CliffWait / Cliff*
        bool offstage;         // outside main stage floor bounds or below floor plane
        bool hasActiveHitbox;  // defender currently has an active attack hitbox (universal escape)
        bool hasSuperArmor;    // defender has active move super armor (excluding Lab's m_isModeAlways)
        bool ignoreLedgeReset; // Edgeguard Stage Safe: let CPU hang/getup for ledge-trap continuity
        bool air;
        bool outOfPlay;
        bool belowRecoveryReset;
        bool landedSafeOnStage;
        bool hasQuickSavestate; // true when a user-saved quick savestate is valid
        float x, y;
        float stickX, stickY;
    };

    struct ComboStepAction {
        bool setCorrectNone;
        bool restoreCorrect;
        u8 restoreCorrectKind;
        bool doWarp;
        bool warpFalling;
        bool resetP1;
        bool requestSavestateLoad;
        bool pickRandomPos;
        bool pickOffstagePos;
        bool pickRandomDamage;
        bool applyFixedDamage;
    };

    inline int comboResetDelayFrames(u8 delayMode)
    {
        return delayMode < main::kComboDelayCount ? static_cast<int>(delayMode) * 15 : 30;
    }

    struct ComboMeterValues {
        u8 activeMask;         // bits from main::ComboMeterBit currently active
        float hitlagRatio;     // 0..1
        float hitstunRatio;    // 0..1
        float shieldStunRatio; // 0..1
        float diX;             // -1..1
        float diY;             // -1..1
        float iasaRatio;       // 0..1 (remaining / max)
        float ledgeIntangRatio;// 0..1
        float intangRatio;     // 0..1
        s16 hitlagFrames;
        s16 hitstunFrames;
        s16 shieldStunFrames;
        s16 iasaFrames;
        s16 ledgeIntangFrames;
        s16 intangFrames;
    };

    inline void comboSlotReset(ComboSlotState& st)
    {
        memset(&st, 0, sizeof(st));
        st.restoreCorrectKind = kCorrectAir;
        st.lastCorrectWritten = 0xFF;
    }

    inline void comboSlotClearMeters(ComboSlotState& st)
    {
        st.maxHitlag = 0;
        st.maxHitstun = 0;
        st.maxShieldStun = 0;
        st.maxIasa = 0;
        st.maxLedgeIntang = 0;
        st.maxIntang = 0;
        st.diX = 0.0f;
        st.diY = 0.0f;
        st.hadLedgeIntang = false;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    inline float ratioClamp(int cur, int peak)
    {
        if (cur <= 0 || peak <= 0)
        {
            return 0.0f;
        }
        float r = static_cast<float>(cur) / static_cast<float>(peak);
        return clampf(r, 0.0f, 1.0f);
    }

    inline void updateMeterPeak(int cur, int& peak, u8 bit, u8 enabled, u8& mask, float& ratio)
    {
        if (cur > 0)
        {
            if (cur > peak)
            {
                peak = cur;
            }
            if ((enabled & bit) != 0)
            {
                ratio = ratioClamp(cur, peak);
                mask |= bit;
            }
        }
        else
        {
            peak = 0;
        }
    }

    inline void emitComboWarp(const main::ComboTrainerSettings& cfg, ComboSlotState& st, ComboStepAction& act,
                              bool isRecovery, bool hasQuickSavestate)
    {
        st.wasInHitstun = false;
        st.postResetArmed = false;
        st.comboTimer = 0;
        st.postResetTimer = 0;
        st.koResetTimer = 0;
        if (isRecovery)
        {
            st.recoveryResets++;
            st.recoveryAirFrames = 0;
            st.recoveryGraceFrames = 0;
            act.doWarp = true;
            act.warpFalling = true;
            act.pickOffstagePos = true;
        }
        else
        {
            st.resetCount++;
            if (cfg.resetTarget == main::kComboResetSavestate && hasQuickSavestate)
            {
                act.requestSavestateLoad = true;
                return;
            }
            act.doWarp = true;
            act.resetP1 = (cfg.resetTarget != main::kComboResetCpuOnly);
            act.warpFalling = cfg.randomizePosition ? (cfg.randOnGround == 0) : false;
            act.pickRandomPos = cfg.randomizePosition != 0;
        }
        // Always perform a clean 1-frame Correct_None collision bypass on warps
        // so fighters never snag on stage geometry, restoring ground/air next frame.
        act.setCorrectNone = true;
        st.restoreCorrect = true;
        st.restoreCorrectKind = act.warpFalling ? kCorrectAir : kCorrectGroundCliffStop;
        st.lastCorrectWritten = kCorrectNone;
        if (cfg.randomizeDamage)
        {
            act.pickRandomDamage = true;
        }
        else
        {
            act.applyFixedDamage = true;
        }
    }
    inline s16 pos16(int v)
    {
        return static_cast<s16>(v > 0 ? v : 0);
    }

    inline bool tickRecoveryGrace(ComboSlotState& st, u8 init)
    {
        if (st.recoveryGraceFrames == 0) st.recoveryGraceFrames = init;
        if (st.recoveryGraceFrames > 1) { st.recoveryGraceFrames--; return false; }
        return true;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // P+ combo-extension / vulnerable states in which Combo Lab must NEVER reset:
    // Grab/Capture (0x3D..0x42), Down/Knockdown/ShieldBreak/Sleep/Bind/Tech (0x4A..0x64),
    // Wall/Ceil Bonk (0x65..0x66), Footstool (0x6E..0x71) & MissFoot (0x7E),
    // Trip/Slip (0x89..0x91), Bury/Freeze (0xC7..0xCB), Command Grabs & Special Throws
    // (0xCC..0xDB, 0xE6..0xEC, 0xEE, 0xF1), and Yoshi Capture (0x107..0x10A).
    inline bool isComboExtensionStatus(int status)
    {
        return (status >= 0x3D && status <= 0x42)
               || (status >= 0x4A && status <= 0x66)
               || (status >= 0x6E && status <= 0x71)
               || status == 0x7E
               || (status >= 0x89 && status <= 0x91)
               || (status >= 0xC7 && status <= 0xDB)
               || (status >= 0xE6 && status <= 0xEC)
               || status == 0xEE || status == 0xF1
               || (status >= 0x107 && status <= 0x10A);
    }

    inline bool isDownOrGrabStatus(int status)
    {
        return isComboExtensionStatus(status);
    }

    // Offstage / ledge / recovery-positioning states where Combo Lab pauses reset
    // so edgeguards and ledge traps play out without premature interruption:
    // Wall-Cling/Jump (0x67..0x6C), Ledge (0x73..0x7B), Tether (0x7F..0x83), Glide (0x84..0x88).
    inline bool isOffstageRecoveryStatus(int status)
    {
        return (status >= 0x67 && status <= 0x6C)
               || (status >= 0x73 && status <= 0x7B)
               || (status >= 0x7F && status <= 0x88);
    }

    // Updates peak denominators and computes all 7 floating state meters gated
    // by `enabledMeters` (main::ComboMeterBit).
    inline void computeComboMeters(u8 enabledMeters, const ComboStepInput& in, ComboSlotState& st,
                                   ComboMeterValues& out)
    {
        memset(&out, 0, sizeof(out));
        out.hitlagFrames = pos16(in.hitlag);
        out.hitstunFrames = pos16(in.hitstun);
        out.shieldStunFrames = pos16(in.shieldStun);
        out.iasaFrames = pos16(in.framesUntilIasa);

        updateMeterPeak(in.hitlag, st.maxHitlag, main::kMeterHitlag, enabledMeters, out.activeMask, out.hitlagRatio);
        updateMeterPeak(in.hitstun, st.maxHitstun, main::kMeterHitstun, enabledMeters, out.activeMask, out.hitstunRatio);
        if (in.hitstun > 0)
        {
            if (in.hitlag > 0 || (st.diX == 0.0f && st.diY == 0.0f))
            {
                st.diX = in.stickX;
                st.diY = in.stickY;
            }
            if ((enabledMeters & main::kMeterDi) != 0)
            {
                out.diX = st.diX;
                out.diY = st.diY;
                out.activeMask |= main::kMeterDi;
            }
        }
        else
        {
            st.diX = 0.0f;
            st.diY = 0.0f;
        }

        updateMeterPeak(in.shieldStun, st.maxShieldStun, main::kMeterShieldstun, enabledMeters, out.activeMask,
                        out.shieldStunRatio);
        int iasaCur = (in.hitstun == 0 && in.shieldStun == 0) ? in.framesUntilIasa : 0;
        updateMeterPeak(iasaCur, st.maxIasa, main::kMeterIasa, enabledMeters, out.activeMask, out.iasaRatio);

        // Ledge intangibility (xluFrames acquired while on ledge, continuing post-ledge)
        if (in.onLedge && in.xluFrames > 0)
        {
            st.hadLedgeIntang = true;
        }
        if (in.xluFrames <= 0)
        {
            st.hadLedgeIntang = false;
            st.maxLedgeIntang = 0;
        }
        int ledgeIntang = st.hadLedgeIntang ? in.xluFrames : 0;
        out.ledgeIntangFrames = pos16(ledgeIntang);
        if (ledgeIntang > 0)
        {
            updateMeterPeak(ledgeIntang, st.maxLedgeIntang, main::kMeterLedgeIntang, enabledMeters, out.activeMask,
                            out.ledgeIntangRatio);
        }

        // General intangibility / invincibility (invFrames, non-ledge xluFrames, or active bodyIntangible)
        int bodyIntang = in.invFrames > 0 ? in.invFrames : (!st.hadLedgeIntang ? in.xluFrames : 0);
        if (bodyIntang <= 0 && !st.hadLedgeIntang && in.bodyIntangible)
        {
            bodyIntang = 1;
        }
        out.intangFrames = pos16(bodyIntang);
        updateMeterPeak(bodyIntang, st.maxIntang, main::kMeterIntang, enabledMeters, out.activeMask, out.intangRatio);
    }

    // Steps one frame of Combo Trainer reset/noclip/recovery-trainer logic for
    // one CPU fighter.
    inline void stepComboTrainer(const main::ComboTrainerSettings& cfg, const ComboStepInput& in, ComboSlotState& st,
                                 ComboStepAction& act)
    {
        memset(&act, 0, sizeof(act));
        act.restoreCorrectKind = kCorrectAir;

        // Explicit 1-frame restoreCorrect check: restores Correct_Ground_Cliff_Stop
        // after a grounded reset or Correct_Air after an airborne reset on the
        // frame immediately following noclip.
        if (st.restoreCorrect)
        {
            act.restoreCorrect = true;
            act.restoreCorrectKind = st.restoreCorrectKind;
            st.restoreCorrect = false;
            st.lastCorrectWritten = st.restoreCorrectKind;
        }

        if (!cfg.enabled || in.outOfPlay)
        {
            if (!cfg.enabled)
            {
                st.wasInHitstun = false;
                st.postResetArmed = false;
                st.comboTimer = 0;
                st.postResetTimer = 0;
                st.recoveryAirFrames = 0;
                st.recoveryGraceFrames = 0;
                st.koResetTimer = 0;
            }
            else if (cfg.recoveryTrainer && in.status == 0xBE)
            {
                if (tickRecoveryGrace(st, 2)) emitComboWarp(cfg, st, act, true, false);
            }
            else if (cfg.fixPosition && !cfg.recoveryTrainer && (st.wasInHitstun || st.postResetArmed))
            {
                if (in.status == 0xBD)
                {
                    if (st.koResetTimer == 0) st.koResetTimer = kComboKoResetFrames;
                    if (st.koResetTimer > 1) st.koResetTimer--;
                    else emitComboWarp(cfg, st, act, false, in.hasQuickSavestate);
                }
                else if (in.status == 0xBE)
                {
                    emitComboWarp(cfg, st, act, false, in.hasQuickSavestate);
                }
            }
            return;
        }

        // Capture initial fixPosition anchor when first enabled on a safe frame.
        if (!st.anchorValid)
        {
            st.anchorX = in.x;
            st.anchorY = in.y;
            st.anchorValid = true;
        }

        // 1. Recovery Trainer loop: repeatedly places CPU offstage for edgeguard
        // practice once it falls too low, or after a clean grace window once it
        // grabs ledge or becomes truly actionable back on stage.
        if (cfg.recoveryTrainer)
        {
            if (in.air)
            {
                st.recoveryAirFrames++;
            }
            bool ledgeTriggersReset = !in.ignoreLedgeReset && in.onLedge;
            bool initialPlace = st.recoveryResets == 0 && st.recoveryAirFrames < 12
                                && (in.landedSafeOnStage || ledgeTriggersReset);
            bool graceTrigger = st.recoveryAirFrames >= 12
                                && (in.landedSafeOnStage || ledgeTriggersReset)
                                && in.hitstun == 0 && in.hitlag == 0;
            bool needRespawn = in.belowRecoveryReset || initialPlace;
            if (!needRespawn)
            {
                if (graceTrigger) needRespawn = tickRecoveryGrace(st, kRecoveryGraceFrames + 1);
                else st.recoveryGraceFrames = 0;
            }
            if (needRespawn)
            {
                emitComboWarp(cfg, st, act, true, false);
            }
            return;
        }

        // 2. Hitstun-drop auto-reset (fixPosition) with P+ first-class escape-triggered
        //    reset (pauses on Footstool/Trip/Bury/Freeze/Paralyze/Sleep/ShieldBreak/Down/
        //    Tech/Grab and offstage/Tether/Glide/Wall-Cling/Ledge; triggers on universal
        //    hitbox/XLU/super-armor/safe-stage escape) plus instant-mode support.
        if (cfg.fixPosition)
        {
            if (in.status == 0xBD && (st.wasInHitstun || st.postResetArmed))
            {
                if (st.koResetTimer == 0) st.koResetTimer = kComboKoResetFrames;
                if (st.koResetTimer > 1) st.koResetTimer--;
                else emitComboWarp(cfg, st, act, false, in.hasQuickSavestate);
                return;
            }
            if (in.status == 0xBE && (st.wasInHitstun || st.postResetArmed))
            {
                emitComboWarp(cfg, st, act, false, in.hasQuickSavestate);
                return;
            }
            st.koResetTimer = 0;
            int totalDelay = comboResetDelayFrames(cfg.resetDelay) + static_cast<int>(cfg.comboTimerAdjustment);
            if (in.hitstun > 0)
            {
                int eff = in.hitstun + totalDelay;
                if (eff > 0)
                {
                    st.wasInHitstun = true;
                    st.postResetArmed = false;
                    st.postResetTimer = 0;
                    st.comboTimer = eff;
                    return;
                }
            }
            if (st.wasInHitstun)
            {
                if (in.hitlag > 0 || isComboExtensionStatus(in.status))
                {
                    st.postResetArmed = false;
                    st.postResetTimer = 0;
                    return;
                }
                if (in.hitstun == 0 && totalDelay > 0)
                {
                    if (in.offstage || isOffstageRecoveryStatus(in.status)
                        || (in.status >= 0x16 && in.status <= 0x19) || in.status == 0x49)
                    {
                        st.postResetArmed = false;
                        st.postResetTimer = 0;
                        return;
                    }
                    if (!st.postResetArmed)
                    {
                        const bool escapedIntang = !in.onLedge
                                                   && (in.bodyIntangible || in.xluFrames > 0 || in.invFrames > 0);
                        const bool escaped = in.hasActiveHitbox || in.hasSuperArmor || escapedIntang
                                             || in.landedSafeOnStage;
                        if (!escaped)
                        {
                            return;
                        }
                        st.postResetArmed = true;
                        st.postResetTimer = totalDelay;
                    }
                    if (st.postResetTimer > 0)
                    {
                        st.postResetTimer--;
                        return;
                    }
                }
                emitComboWarp(cfg, st, act, false, in.hasQuickSavestate);
            }
        }
    }
}
}
