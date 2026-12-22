#pragma once

#include <types.h>

#include "main/settings.h"
#include "main/ui/state_colors.h"
#include "shared/math_util.h"

// Pure P+ 3.2.1 Hitbox Property and Priority Color classifier.
// Verified against P+ 3.2.1 soCollisionAttackPart (0x90 B) and Constants.asm:
//  - +0x00 m_status (2 = Active)
//  - +0x04 m_power (s32 damage)
//  - +0x18 m_vector (s32 angle; P+ 3.2.1 Meteor = inclusive 260..280)
//  - +0x38 flags: m_setOffKind = (w >> 23) & 3 (0 = Transcendent),
//                 m_isShieldable = (w >> 21) & 1 (0 = Unblockable)
//  - +0x88 m_groupIndex
namespace tm {
namespace extra {
    enum HitboxProperty {
        kHitPropNormal = 0,
        kHitPropSweetspot,
        kHitPropSourspot,
        kHitPropMeteor,
        kHitPropTranscendent,
        kHitPropUnblockable,
        kHitPropGrab,
        kHitPropCount
    };

    enum {
        kPPlusMeteorMin = 260,
        kPPlusMeteorMax = 280,
        kHitboxColorNormal = 0xEF4444B8u,
        kHitboxColorSweetspot = 0xF59E0BB8u,
        kHitboxColorSourspot = 0x60A5FAB8u,
        kHitboxColorMeteor = 0xA855F7B8u,
        kHitboxColorTranscendent = 0x22D3EEB8u,
        kHitboxColorUnblockable = 0xFF1E64B8u,
        kHitboxColorGrab = 0x22C55EB8u
    };

    struct HitboxPartProps {
        s32 power;
        s32 angle;
        u8 setOffKind; // (flags >> 23) & 3; 0 = Transcendent (SetOff_Off)
        u8 shieldable; // (flags >> 21) & 1; 0 = Unblockable
    };

    inline HitboxPartProps decodeAttackPartFlags(s32 power, s32 angle, u32 flags38)
    {
        HitboxPartProps p;
        p.power = power;
        p.angle = angle;
        p.setOffKind = static_cast<u8>((flags38 >> 23) & 3u);
        p.shieldable = static_cast<u8>((flags38 >> 21) & 1u);
        return p;
    }

    inline bool isPPlusMeteorAngle(s32 angle)
    {
        return angle >= kPPlusMeteorMin && angle <= kPPlusMeteorMax;
    }

    // Classifies one active attack hitbox part into its highest-signal P+ property.
    inline HitboxProperty classifyHitboxProperty(const HitboxPartProps& p, s32 minPower, s32 maxPower)
    {
        if (p.shieldable == 0)
        {
            return kHitPropUnblockable;
        }
        if (isPPlusMeteorAngle(p.angle))
        {
            return kHitPropMeteor;
        }
        if (p.setOffKind == 0)
        {
            return kHitPropTranscendent;
        }
        if (maxPower > minPower)
        {
            return (p.power >= maxPower) ? kHitPropSweetspot : kHitPropSourspot;
        }
        return kHitPropNormal;
    }

    static const u32 kHitPropOffColors[kHitPropCount] = {
        static_cast<u32>(kHitboxColorNormal), static_cast<u32>(kHitboxColorSweetspot),
        static_cast<u32>(kHitboxColorSourspot), static_cast<u32>(kHitboxColorMeteor),
        static_cast<u32>(kHitboxColorTranscendent), static_cast<u32>(kHitboxColorUnblockable),
        static_cast<u32>(kHitboxColorGrab)
    };
    // High bit 0x10 selects ui::gradeColor(low nibble); otherwise ui::stateColor(low nibble).
    static const u8 kHitPropCbMap[kHitPropCount] = {
        ui::kStateColorStrike,          // kHitPropNormal
        0x10u | ui::kGradeOkay,         // kHitPropSweetspot
        ui::kStateColorStartup,         // kHitPropSourspot
        ui::kStateColorGrab,            // kHitPropMeteor
        ui::kStateColorGalint,          // kHitPropTranscendent
        0x10u | ui::kGradeBad,          // kHitPropUnblockable
        0x10u | ui::kGradeGood          // kHitPropGrab
    };
    // Interleave warm and cool CVD-safe stops so adjacent hitbox IDs stay distinct.
    static const u8 kHitPrioCbOrder[8] = {4, 7, 0, 2, 5, 1, 6, 3};
    static const u32 kHitPrioOffColors[8] = {
        0xF59E0BB8u, // id 0: gold
        0xEF4444B8u, // id 1: red
        0x22D3EEB8u, // id 2: cyan
        0x84CC16B8u, // id 3: lime
        0xA855F7B8u, // id 4: violet
        0xFB923CB8u, // id 5: orange
        0xEC4899B8u, // id 6: pink
        0x38BDF8B8u  // id 7: sky
    };

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static inline u32 hitboxPropertyColor(HitboxProperty prop, u8 cbMode = main::kColorblindOff)
    {
        int idx = (prop >= 0 && prop < kHitPropCount) ? static_cast<int>(prop) : 0;
        u8 m = ui::clampColorblindMode(cbMode);
        if (m != main::kColorblindOff)
        {
            u8 tag = kHitPropCbMap[idx];
            u32 c = (tag & 0x10u) ? ui::gradeColor(static_cast<int>(tag & 0xFu), m)
                                  : ui::stateColor(static_cast<int>(tag & 0xFu), m);
            return (c & 0xFFFFFF00u) | 0xB8u;
        }
        return kHitPropOffColors[idx];
    }

    // High-contrast distinct palette by hitbox priority index (id 0 = highest).
    static inline u32 hitboxPriorityColor(int id, u8 cbMode = main::kColorblindOff)
    {
        int idx = id >= 0 ? (id & 7) : 0;
        u8 m = ui::clampColorblindMode(cbMode);
        if (m != main::kColorblindOff)
        {
            return (ui::timingWavedashColor(kHitPrioCbOrder[idx], m) & 0xFFFFFF00u) | 0xB8u;
        }
        return kHitPrioOffColors[idx];
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    inline bool hitboxColorIsPriority(u8 mode)
    {
        return mode == main::kHitboxColorPriority;
    }

    inline u32 hitboxColorForMode(u8 mode, int id, const HitboxPartProps& props, s32 minPower, s32 maxPower,
                                  u8 cbMode = main::kColorblindOff)
    {
        if (hitboxColorIsPriority(mode))
        {
            return hitboxPriorityColor(id, cbMode);
        }
        return hitboxPropertyColor(classifyHitboxProperty(props, minPower, maxPower), cbMode);
    }

    enum HitboxArrowKind {
        kHitboxArrowFixed = 0,   // Standard 0..359 degree launch angle
        kHitboxArrowSakurai = 1, // Sakurai angle (361 -> 44 deg P+ aerial launch)
        kHitboxArrowAutolink = 2 // Autolink / special angle (>= 362, e.g. 365/366/367)
    };

    struct HitboxArrowSpec {
        u8 kind;
        u32 color;
        float cx, cy;
        float tipX, tipY;
        float b1X, b1Y;
        float b2X, b2Y;
        float markHalf; // half-size for Autolink diamond
    };

    // Compact zero-libm sin/cos in degrees (bounded O(1) wrap guarding NaN/Inf).
    static inline void hitboxSinCosDeg(float deg, float& outSin, float& outCos)
    {
        if (!(deg == deg) || deg > 1e7f || deg < -1e7f)
        {
            outSin = 0.0f;
            outCos = 1.0f;
            return;
        }
        int turns = static_cast<int>(deg / 360.0f);
        deg -= static_cast<float>(turns) * 360.0f;
        if (deg < 0.0f)
        {
            deg += 360.0f;
        }
        if (deg >= 360.0f)
        {
            deg -= 360.0f;
        }
        float rad = deg * 0.0174532925f;
        // Fold to [-pi/2, +pi/2] for 5th-order Taylor polynomial accuracy.
        float signCos = 1.0f;
        const float kPi = 3.14159265f;
        const float kHalfPi = 1.57079633f;
        if (rad > kHalfPi && rad <= kPi + kHalfPi)
        {
            rad = kPi - rad;
            signCos = -1.0f;
        }
        else if (rad > kPi + kHalfPi)
        {
            rad = rad - 2.0f * kPi;
        }
        float r2 = rad * rad;
        outSin = rad * (1.0f - r2 * (0.16666667f - r2 * 0.00833333f));
        outCos = signCos * (1.0f - r2 * (0.5f - r2 * (0.04166667f - r2 * 0.00138889f)));
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    // Computes world-space 3D launch-angle arrow geometry for one active hitbox part.
    static inline HitboxArrowSpec computeHitboxLaunchArrow(s32 rawAngle, float lrSign, float cx, float cy, float radius,
                                                           u8 cbMode = main::kColorblindOff)
    {
        HitboxArrowSpec sp;
        sp.cx = math::inCoordRange(cx) ? cx : 0.0f;
        sp.cy = math::inCoordRange(cy) ? cy : 0.0f;
        float len = math::isFinitef(radius) ? math::clampf(radius * 1.45f, 3.2f, 9.0f) : 3.2f;
        sp.markHalf = len * 0.35f;
        u8 m = ui::clampColorblindMode(cbMode);

        HitboxProperty colorProp = kHitPropNormal;
        u32 offCol = 0xF8FAFCFFu;
        float deg = 0.0f;
        if (rawAngle >= 362)
        {
            sp.kind = kHitboxArrowAutolink;
            colorProp = kHitPropTranscendent;
            offCol = 0x38E8FFFFu;
        }
        else if (rawAngle == 361)
        {
            sp.kind = kHitboxArrowSakurai;
            colorProp = kHitPropSweetspot;
            offCol = 0xFACC15FFu;
            deg = 44.0f;
        }
        else
        {
            sp.kind = kHitboxArrowFixed;
            if (isPPlusMeteorAngle(rawAngle))
            {
                colorProp = kHitPropMeteor;
                offCol = 0xE879F9FFu;
            }
            deg = static_cast<float>(rawAngle >= 0 ? (rawAngle % 360) : 0);
        }
        sp.color = (m != main::kColorblindOff && colorProp != kHitPropNormal)
                       ? (hitboxPropertyColor(colorProp, m) | 0xFFu)
                       : offCol;
        if (sp.kind == kHitboxArrowAutolink)
        {
            sp.tipX = sp.b1X = sp.b2X = sp.cx;
            sp.tipY = sp.b1Y = sp.b2Y = sp.cy;
            return sp;
        }
        float worldDeg = (math::isFinitef(lrSign) && lrSign < 0.0f) ? (180.0f - deg) : deg;
        float uy = 0.0f, ux = 1.0f;
        hitboxSinCosDeg(worldDeg, uy, ux);

        sp.tipX = sp.cx + ux * len;
        sp.tipY = sp.cy + uy * len;
        float headLen = len * 0.30f;
        if (headLen < 1.1f) headLen = 1.1f;
        if (headLen > 2.2f) headLen = 2.2f;
        // Rotate unit direction by +/- 145 deg (cos = -0.819152, sin = +/- 0.573576) for crisp barb wings.
        const float kC = -0.8191520f;
        const float kS = 0.5735764f;
        sp.b1X = sp.tipX + (ux * kC - uy * kS) * headLen;
        sp.b1Y = sp.tipY + (ux * kS + uy * kC) * headLen;
        sp.b2X = sp.tipX + (ux * kC + uy * kS) * headLen;
        sp.b2Y = sp.tipY + (-ux * kS + uy * kC) * headLen;
        return sp;
    }

    struct HitboxArrowCandidate {
        int id;
        s32 power;
        s32 rawAngle;
        float cx;
        float cy;
        float radius;
    };

    inline s32 normalizeHitboxArrowAngleKey(s32 rawAngle)
    {
        if (rawAngle >= 362) return 362;
        if (rawAngle == 361) return 361;
        return rawAngle >= 0 ? (rawAngle % 360) : 0;
    }

    // Deduplicates active attack hitboxes into 1 launch arrow per distinct angle group,
    // preferring the highest-power (sweetspot) bubble in each group (tie-break: lowest id).
    static inline int selectDedupedHitboxArrows(const HitboxArrowCandidate* cands, int candCount, float lrSign,
                                                HitboxArrowSpec* outArrows, int maxOut,
                                                u8 cbMode = main::kColorblindOff)
    {
        if (cands == NULL || outArrows == NULL || candCount <= 0 || maxOut <= 0)
        {
            return 0;
        }
        int cap = maxOut > 16 ? 16 : maxOut;
        s32 keys[16];
        int bestIdx[16];
        int groupCount = 0;
        for (int i = 0; i < candCount; i++)
        {
            s32 key = normalizeHitboxArrowAngleKey(cands[i].rawAngle);
            int found = -1;
            for (int g = 0; g < groupCount; g++)
            {
                if (keys[g] == key)
                {
                    found = g;
                    break;
                }
            }
            if (found < 0)
            {
                if (groupCount < cap)
                {
                    keys[groupCount] = key;
                    bestIdx[groupCount] = i;
                    groupCount++;
                }
            }
            else
            {
                const HitboxArrowCandidate& prev = cands[bestIdx[found]];
                if (cands[i].power > prev.power || (cands[i].power == prev.power && cands[i].id < prev.id))
                {
                    bestIdx[found] = i;
                }
            }
        }
        for (int g = 0; g < groupCount; g++)
        {
            const HitboxArrowCandidate& b = cands[bestIdx[g]];
            outArrows[g] = computeHitboxLaunchArrow(b.rawAngle, lrSign, b.cx, b.cy, b.radius, cbMode);
        }
        return groupCount;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    inline u32 hitboxShadeColor(u32 rgba)
    {
        u32 r = ((rgba >> 24) & 0xFFu) * 3u / 5u;
        u32 g = ((rgba >> 16) & 0xFFu) * 3u / 5u;
        u32 b = ((rgba >> 8) & 0xFFu) * 3u / 5u;
        u32 a = rgba & 0xFFu;
        return (r << 24) | (g << 16) | (b << 8) | a;
    }

    // Stock P+ soCollisionAttackModuleImpl::renderDebug draws any non-inactive
    // attack part (Status_Set = 1 or Status_Active = 2) so 1-frame active
    // projectiles are never skipped; callers still verify shape m_isActive == 1.
    inline bool hitboxAttackPartStatusVisible(u32 status)
    {
        return status == 1u || status == 2u;
    }

    // Owner filter for Weapon/Item hitboxes: draw owned tasks iff their owning
    // fighter slot is wanted under Hitboxes (P1/CPU/Both), and draw unowned
    // spawned/dropped items whenever Hitboxes != Off.
    inline bool hitboxObjectWanted(int ownerSlot, int slotCount, const bool* slotWanted, u8 hitboxesWho)
    {
        if (hitboxesWho == 0u)
        {
            return false;
        }
        if (ownerSlot >= 0)
        {
            return ownerSlot < slotCount && slotWanted != NULL && slotWanted[ownerSlot];
        }
        return true;
    }

    inline void hitboxIdentityMatrix34(float m[3][4])
    {
        m[0][0] = 1.0f;
        m[0][1] = 0.0f;
        m[0][2] = 0.0f;
        m[0][3] = 0.0f;
        m[1][0] = 0.0f;
        m[1][1] = 1.0f;
        m[1][2] = 0.0f;
        m[1][3] = 0.0f;
        m[2][0] = 0.0f;
        m[2][1] = 0.0f;
        m[2][2] = 1.0f;
        m[2][3] = 0.0f;
    }
}
}
