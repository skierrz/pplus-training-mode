#pragma once

#include <cstdio>
#include <string.h>
#include <types.h>

#include "extra/drill_common_core.h"
#include "extra/stage_geom_math.h"
#include "shared/game/status_ids.h"
#include "shared/math_util.h"

// Pure C++03 Character Training shared catalog, finite rep state machine types,
// Panel B snapshot formatting, deterministic RNG, and stage-safe math helpers.
// Zero Brawl/GX headers, zero heap allocations, zero mutable globals.
namespace tm {
namespace extra {
    // Verified Project+ 3.2.1b fighter kind IDs (ft/ft_entry.h, CloneEngine.asm).
    enum CharDrillFtKind {
        kCdFtMario = 0x00,
        kCdFtLink = 0x02,
        kCdFtYoshi = 0x04,
        kCdFtFox = 0x06,
        kCdFtPikachu = 0x07,
        kCdFtLuigi = 0x08,
        kCdFtNess = 0x0A,
        kCdFtBowser = 0x0B,
        kCdFtPopo = 0x0F,
        kCdFtNana = 0x10,
        kCdFtGnw = 0x12,
        kCdFtFalco = 0x13,
        kCdFtGanondorf = 0x14,
        kCdFtZss = 0x18,
        kCdFtOlimar = 0x19,
        kCdFtLucas = 0x1A,
        kCdFtIvysaur = 0x1F,
        kCdFtLucario = 0x21,
        kCdFtToonLink = 0x29,
        kCdFtWolf = 0x2C,
        kCdFtKnuckles = 0x2D,
        kCdFtSnake = 0x2E,
        kCdFtGigaBowser = 0x30,
        kCdFtNone = 0xFF
    };

    // Reusable Character Training engine archetypes (E1..E4).
    enum CharDrillArchetype {
        kCharArchNone = 0,
        kCharArchE1 = 1, // Dynamic Offstage Recovery & Wall-Proximity Warps
        kCharArchE2 = 2, // Randomized Spatial Trajectory & Shorten
        kCharArchE3 = 3, // Active-Attacker Armor, Reflect & Survival
        kCharArchE4 = 4  // Stateful Resource, Hidden-RNG & Companion
    };

    // All 20 Character Training drills across 22 eligible fighters.
    enum CharDrillId {
        kCharDrillNone = 0,
        kCharDrillSnakeC4 = 1,          // Snake (0x2E), E1
        kCharDrillOlimarPikmin = 2,     // Olimar (0x19), E4
        kCharDrillWolfFlash = 3,        // Wolf (0x2C), E2
        kCharDrillLucarioAsc = 4,       // Lucario (0x21), E4
        kCharDrillLuigiMisfire = 5,     // Luigi (0x08), E4
        kCharDrillIcHandoff = 6,        // Ice Climbers (0x0F / 0x10), E4
        kCharDrillBombRecovery = 7,     // Link (0x02) & Toon Link (0x29), E1
        kCharDrillPkt2Recovery = 8,     // Ness (0x0A) & Lucas (0x1A), E1
        kCharDrillYoshiArmor = 9,       // Yoshi (0x04), E3
        kCharDrillSpacieShorten = 10,   // Fox (0x06) & Falco (0x13), E2
        kCharDrillTetherSurvival = 11,  // ZSS (0x18) & Ivysaur (0x1F), E1
        kCharDrillBowserArmor = 12,     // Bowser (0x0B) & Giga Bowser (0x30), E3
        kCharDrillGanonReflect = 13,    // Ganondorf (0x14), E3
        kCharDrillGnwBucketBrake = 14,  // Mr. Game & Watch (0x12), E3
        kCharDrillGnwJudge = 15,        // Mr. Game & Watch (0x12), E4
        kCharDrillMarioWallJump = 16,   // Mario (0x00), E1
        kCharDrillKnucklesClimb = 17,   // Knuckles (0x2D), E1
        kCharDrillIcBelay = 18,         // Ice Climbers (0x0F / 0x10), E1
        kCharDrillLucasMagnet = 19,     // Lucas (0x1A), E4
        kCharDrillPikaQac = 20,         // Pikachu (0x07), E2
        kCharDrillCount = 21
    };

    // Explicit finite rep state machine shared by all Character Training cores.
    enum CharDrillRepPhase {
        kRepIdle = 0,
        kRepSetup = 1,
        kRepActive = 2,
        kRepResult = 3,
        kRepReset = 4
    };

    enum CharDrillSfxCue {
        kCharSfxNone = 0,
        kCharSfxSuccess = 1,
        kCharSfxMiss = 2
    };

    enum CharDrillGrade {
        kCharGradeNeutral = 0,
        kCharGradeEmerald = 1,
        kCharGradeGold = 2,
        kCharGradeRed = 3
    };

    // Controller action masks matching tm::cpu::button / ipPadButton bit slots.
    enum CharDrillBtnMask {
        kCdBtnAttack = 1u << 0,
        kCdBtnSpecial = 1u << 1,
        kCdBtnJump = 1u << 2,
        kCdBtnGuard = 1u << 3,
        kCdBtnCatch = 1u << 4,
        kCdBtnAllAction = kCdBtnAttack | kCdBtnSpecial | kCdBtnJump | kCdBtnGuard | kCdBtnCatch
    };

    enum CharDrillSideChoice {
        kCharSideLeft = 0,
        kCharSideRight = 1,
        kCharSideRandom = 2,
        kCharSideCount = 3
    };

    enum CharDrillDjChoice {
        kCharDjYes = 0,
        kCharDjNo = 1,
        kCharDjRandom = 2,
        kCharDjCount = 3
    };

    enum CharDrillCommonConst {
        kCharPanelRows = 3,
        kCharPanelLabelBuf = 20,
        kCharPanelValueBuf = 32,
        kCharPanelHoldFrames = 240, // 4.0s calm post-rep snapshot hold at 60 fps
        kCharSetupSettleFrames = 3,
        kCharResultBeatFrames = 36,
        kCharResetBeatFrames = 14,
        kCharMaxEvents = 8,
        kCharNoFrame = -1
    };

    struct CharDrillMeta {
        u8 id;                 // CharDrillId
        u8 archetype;          // CharDrillArchetype (E1..E4)
        u8 requiresCpu;        // 1 if drill expects an active CPU target/attacker
        u8 autoTechOverlay;    // 1 if adaptive Fighter Tech visual overlay auto-enables
        u8 primaryFtKind;
        u8 secondaryFtKind;    // kCdFtNone if single fighter
        u8 pad[2];
        const char* title;
    };

    struct CharDrillStatusEvent {
        s16 status;
        s16 prev;
        s16 motionKind;
        u8 airborne;
        u8 pad;
    };

    // Shared 3-row Panel B snapshot held calmly for 4.0s (240f) after every rep.
    struct CharDrillPanelB {
        char label[kCharPanelRows][kCharPanelLabelBuf];
        char value[kCharPanelRows][kCharPanelValueBuf];
        u8 grade[kCharPanelRows]; // 0=neutral, 1=emerald, 2=gold, 3=red
        u8 valid;
        u16 holdFrames;
    };

    static inline CharDrillId charDrillDefaultForFighter(int ftKind)
    {
        switch (ftKind)
        {
        case kCdFtMario:
            return kCharDrillMarioWallJump;
        case kCdFtSnake:
            return kCharDrillSnakeC4;
        case kCdFtOlimar:
            return kCharDrillOlimarPikmin;
        case kCdFtWolf:
            return kCharDrillWolfFlash;
        case kCdFtLucario:
            return kCharDrillLucarioAsc;
        case kCdFtLuigi:
            return kCharDrillLuigiMisfire;
        case kCdFtPopo:
        case kCdFtNana:
            return kCharDrillIcHandoff;
        case kCdFtLink:
        case kCdFtToonLink:
            return kCharDrillBombRecovery;
        case kCdFtNess:
        case kCdFtLucas:
            return kCharDrillPkt2Recovery;
        case kCdFtYoshi:
            return kCharDrillYoshiArmor;
        case kCdFtFox:
        case kCdFtFalco:
            return kCharDrillSpacieShorten;
        case kCdFtZss:
        case kCdFtIvysaur:
            return kCharDrillTetherSurvival;
        case kCdFtBowser:
        case kCdFtGigaBowser:
            return kCharDrillBowserArmor;
        case kCdFtGanondorf:
            return kCharDrillGanonReflect;
        case kCdFtGnw:
            return kCharDrillGnwBucketBrake;
        case kCdFtKnuckles:
            return kCharDrillKnucklesClimb;
        case kCdFtPikachu:
            return kCharDrillPikaQac;
        default:
            return kCharDrillNone;
        }
    }

    static inline CharDrillId charDrillForFighter(int ftKind)
    {
        return charDrillDefaultForFighter(ftKind);
    }

    static inline u8 charDrillCountForFighter(int ftKind)
    {
        if (ftKind == kCdFtGnw || ftKind == kCdFtPopo || ftKind == kCdFtNana || ftKind == kCdFtLucas)
        {
            return 2u;
        }
        return charDrillDefaultForFighter(ftKind) != kCharDrillNone ? 1u : 0u;
    }

    static inline CharDrillId charDrillForFighterVariant(int ftKind, u8 variant)
    {
        if (variant == 1u)
        {
            if (ftKind == kCdFtGnw)
            {
                return kCharDrillGnwJudge;
            }
            if (ftKind == kCdFtPopo || ftKind == kCdFtNana)
            {
                return kCharDrillIcBelay;
            }
            if (ftKind == kCdFtLucas)
            {
                return kCharDrillLucasMagnet;
            }
        }
        return charDrillDefaultForFighter(ftKind);
    }

    static inline CharDrillId charDrillAlternateForFighter(int ftKind, u8 currentDrill)
    {
        if (ftKind == kCdFtGnw)
        {
            return currentDrill == static_cast<u8>(kCharDrillGnwBucketBrake)
                       ? kCharDrillGnwJudge
                       : kCharDrillGnwBucketBrake;
        }
        if (ftKind == kCdFtPopo || ftKind == kCdFtNana)
        {
            return currentDrill == static_cast<u8>(kCharDrillIcHandoff)
                       ? kCharDrillIcBelay
                       : kCharDrillIcHandoff;
        }
        if (ftKind == kCdFtLucas)
        {
            return currentDrill == static_cast<u8>(kCharDrillPkt2Recovery)
                       ? kCharDrillLucasMagnet
                       : kCharDrillPkt2Recovery;
        }
        return charDrillDefaultForFighter(ftKind);
    }

    static inline bool charDrillEligibleFtKind(int ftKind)
    {
        return charDrillDefaultForFighter(ftKind) != kCharDrillNone;
    }

    static inline const CharDrillMeta& charDrillMeta(CharDrillId id)
    {
        static const CharDrillMeta kTable[kCharDrillCount] = {
            {kCharDrillNone,           kCharArchNone, 0u, 0u, kCdFtNone,      kCdFtNone,       {0u, 0u}, ""},
            {kCharDrillSnakeC4,        kCharArchE1,   0u, 1u, kCdFtSnake,     kCdFtNone,       {0u, 0u}, "Snake C4 Recovery"},
            {kCharDrillOlimarPikmin,   kCharArchE4,   1u, 1u, kCdFtOlimar,    kCdFtNone,       {0u, 0u}, "Pikmin Lab"},
            {kCharDrillWolfFlash,      kCharArchE2,   1u, 1u, kCdFtWolf,      kCdFtNone,       {0u, 0u}, "Wolf Flash"},
            {kCharDrillLucarioAsc,     kCharArchE4,   1u, 1u, kCdFtLucario,   kCdFtNone,       {0u, 0u}, "Aura Sphere Lab"},
            {kCharDrillLuigiMisfire,   kCharArchE4,   0u, 1u, kCdFtLuigi,     kCdFtNone,       {0u, 0u}, "Misfire Store"},
            {kCharDrillIcHandoff,      kCharArchE4,   1u, 1u, kCdFtPopo,      kCdFtNana,       {0u, 0u}, "Handoff Loop"},
            {kCharDrillBombRecovery,   kCharArchE1,   0u, 1u, kCdFtLink,      kCdFtToonLink,   {0u, 0u}, "Bomb Recovery"},
            {kCharDrillPkt2Recovery,   kCharArchE1,   0u, 1u, kCdFtNess,      kCdFtLucas,      {0u, 0u}, "PKT2 Recovery"},
            {kCharDrillYoshiArmor,     kCharArchE3,   1u, 1u, kCdFtYoshi,     kCdFtNone,       {0u, 0u}, "DJ Armor Counter"},
            {kCharDrillSpacieShorten,  kCharArchE2,   0u, 1u, kCdFtFox,       kCdFtFalco,      {0u, 0u}, "Side-B Shorten"},
            {kCharDrillTetherSurvival, kCharArchE1,   1u, 1u, kCdFtZss,       kCdFtIvysaur,    {0u, 0u}, "Tether Survival"},
            {kCharDrillBowserArmor,    kCharArchE3,   1u, 1u, kCdFtBowser,    kCdFtGigaBowser, {0u, 0u}, "Heavy Armor"},
            {kCharDrillGanonReflect,   kCharArchE3,   1u, 1u, kCdFtGanondorf, kCdFtNone,       {0u, 0u}, "Volley Reflect"},
            {kCharDrillGnwBucketBrake, kCharArchE3,   0u, 1u, kCdFtGnw,       kCdFtNone,       {0u, 0u}, "Bucket Brake"},
            {kCharDrillGnwJudge,       kCharArchE4,   1u, 1u, kCdFtGnw,       kCdFtNone,       {0u, 0u}, "Judge Parity"},
            {kCharDrillMarioWallJump,  kCharArchE1,   0u, 1u, kCdFtMario,     kCdFtNone,       {0u, 0u}, "Up-B Wall Jump"},
            {kCharDrillKnucklesClimb,  kCharArchE1,   0u, 1u, kCdFtKnuckles,  kCdFtNone,       {0u, 0u}, "Wall Climb"},
            {kCharDrillIcBelay,        kCharArchE1,   0u, 1u, kCdFtPopo,      kCdFtNana,       {0u, 0u}, "Belay Recovery"},
            {kCharDrillLucasMagnet,    kCharArchE4,   1u, 1u, kCdFtLucas,     kCdFtNone,       {0u, 0u}, "Magnet Juggling"},
            {kCharDrillPikaQac,        kCharArchE2,   0u, 1u, kCdFtPikachu,   kCdFtNone,       {0u, 0u}, "Quick Attack Target"}
        };
        int idx = static_cast<int>(id);
        if (idx < 0 || idx >= kCharDrillCount)
        {
            idx = 0;
        }
        return kTable[idx];
    }

    static inline bool charDrillMatchesFighter(CharDrillId id, int ftKind)
    {
        if (id <= kCharDrillNone || id >= kCharDrillCount || ftKind < 0 || ftKind >= kCdFtNone)
        {
            return false;
        }
        const CharDrillMeta& m = charDrillMeta(id);
        return ftKind == static_cast<int>(m.primaryFtKind)
               || (m.secondaryFtKind != kCdFtNone && ftKind == static_cast<int>(m.secondaryFtKind));
    }

    static inline void charDrillCopyStr(char* dst, int cap, const char* src)
    {
        if (dst == NULL || cap <= 0)
        {
            return;
        }
        if (src == NULL)
        {
            dst[0] = '\0';
            return;
        }
        int i = 0;
        while (i < cap - 1 && src[i] != '\0')
        {
            dst[i] = src[i];
            i++;
        }
        dst[i] = '\0';
    }

    static inline void charDrillPanelClear(CharDrillPanelB& p)
    {
        memset(&p, 0, sizeof(p));
    }

    static inline void charDrillPanelSetRow(CharDrillPanelB& p, int row, const char* lbl, const char* val, u8 grade)
    {
        if (row < 0 || row >= kCharPanelRows)
        {
            return;
        }
        charDrillCopyStr(p.label[row], kCharPanelLabelBuf, lbl);
        charDrillCopyStr(p.value[row], kCharPanelValueBuf, val);
        p.grade[row] = grade <= kCharGradeRed ? grade : static_cast<u8>(kCharGradeNeutral);
    }

    static inline void charDrillFormatStreak(u16 streak, u16 bestStreak, char* out, int cap)
    {
        if (out == NULL || cap <= 0)
        {
            return;
        }
        snprintf(out, static_cast<size_t>(cap), "%u (Best %u)",
                 static_cast<unsigned>(streak), static_cast<unsigned>(bestStreak));
        out[cap - 1] = '\0';
    }

    static inline void charDrillPanelCommit(CharDrillPanelB& p)
    {
        p.valid = 1u;
        p.holdFrames = static_cast<u16>(kCharPanelHoldFrames);
    }

    static inline void charDrillPanelTick(CharDrillPanelB& p)
    {
        if (p.holdFrames > 0u)
        {
            p.holdFrames--;
        }
    }

    static inline u32 charDrillNextRng(u32& state)
    {
        u32 x = state != 0u ? state : 0x6D2B79F5u;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        state = x;
        return x;
    }

    static inline u32 charDrillRandU32(u32& state, u32 bound)
    {
        if (bound <= 1u)
        {
            return 0u;
        }
        return charDrillNextRng(state) % bound;
    }

    static inline float charDrillRand01(u32& state)
    {
        return static_cast<float>(charDrillNextRng(state) & 0x00FFFFFFu) * (1.0f / 16777216.0f);
    }

    static inline float charDrillRandRange(u32& state, float lo, float hi)
    {
        if (!math::isFinitef(lo) || !math::isFinitef(hi))
        {
            return 0.0f;
        }
        if (hi <= lo)
        {
            return lo;
        }
        return lo + charDrillRand01(state) * (hi - lo);
    }

    static inline u8 charDrillResolveSide(u8 sideChoice, u32& rng)
    {
        if (sideChoice == kCharSideLeft)
        {
            return kCharSideLeft;
        }
        if (sideChoice == kCharSideRight)
        {
            return kCharSideRight;
        }
        return static_cast<u8>(charDrillNextRng(rng) & 1u);
    }

    static inline bool charDrillResolveDj(u8 djChoice, u32& rng)
    {
        if (djChoice == kCharDjYes)
        {
            return true;
        }
        if (djChoice == kCharDjNo)
        {
            return false;
        }
        return (charDrillNextRng(rng) & 1u) != 0u;
    }

    static inline float charDrillSanitize(float v, float fallback)
    {
        return (math::isFinitef(v) && math::inCoordRange(v)) ? v : fallback;
    }

    static inline float charDrillSqrtf(float v)
    {
        if (!(v > 0.0f) || !math::isFinitef(v))
        {
            return 0.0f;
        }
        float x = v;
        float scale = 1.0f;
        int guard = 0;
        while (x > 16.0f && guard < 64)
        {
            x *= 0.0625f;
            scale *= 4.0f;
            guard++;
        }
        while (x < 0.0625f && guard < 128)
        {
            x *= 16.0f;
            scale *= 0.25f;
            guard++;
        }
        float r = 0.5f * (x + 1.0f);
        for (int i = 0; i < 8; i++)
        {
            r = 0.5f * (r + x / r);
        }
        return r * scale;
    }

    // Pure C++03 atan2 in degrees (-180, 180], zero <cmath>.
    static inline float charDrillAtan2Deg(float y, float x)
    {
        if (!math::isFinitef(x) || !math::isFinitef(y))
        {
            return 0.0f;
        }
        const float ax = math::absf(x);
        const float ay = math::absf(y);
        if (ax < 1.0e-7f && ay < 1.0e-7f)
        {
            return 0.0f;
        }
        const bool swap = ay > ax;
        float t = swap ? (ax / ay) : (ay / ax);
        float baseDeg = 0.0f;
        if (t > 0.41421356f)
        {
            t = (t - 1.0f) / (t + 1.0f);
            baseDeg = 45.0f;
        }
        const float t2 = t * t;
        const float rad = t * (1.0f - t2 * (1.0f / 3.0f - t2 * (1.0f / 5.0f - t2 * (1.0f / 7.0f - t2 / 9.0f))));
        float deg = baseDeg + rad * 57.2957795f;
        if (swap)
        {
            deg = 90.0f - deg;
        }
        if (x < 0.0f)
        {
            deg = 180.0f - deg;
        }
        if (y < 0.0f)
        {
            deg = -deg;
        }
        return deg;
    }

    static inline float charDrillWrapSigned180(float deg)
    {
        if (!math::isFinitef(deg))
        {
            return 0.0f;
        }
        if (deg > 360000.0f || deg < -360000.0f)
        {
            return 0.0f;
        }
        while (deg > 180.0f)
        {
            deg -= 360.0f;
        }
        while (deg <= -180.0f)
        {
            deg += 360.0f;
        }
        return deg;
    }

    struct CharDrillStageBounds {
        float leftX;
        float rightX;
        float leftY;
        float rightY;
        float floorY;
        float blastL;
        float blastR;
        float blastT;
        float blastB;
        u8 hasWall[2];
        float wallXAtMid[2];
        float wallBottomY[2];
    };

    // Extracts finite, ordered stage bounds with safe fallback when geometry is invalid.
    static inline void charDrillStageBounds(const StageGeometry& g, CharDrillStageBounds& out)
    {
        out.leftX = -68.0f;
        out.rightX = 68.0f;
        out.leftY = 0.0f;
        out.rightY = 0.0f;
        out.floorY = 0.0f;
        out.blastL = -224.0f;
        out.blastR = 224.0f;
        out.blastT = 200.0f;
        out.blastB = -108.0f;
        out.hasWall[0] = 0u;
        out.hasWall[1] = 0u;
        out.wallXAtMid[0] = -68.0f;
        out.wallXAtMid[1] = 68.0f;
        out.wallBottomY[0] = -36.0f;
        out.wallBottomY[1] = -36.0f;

        if (g.floor.valid && math::inCoordRange(g.floor.leftX) && math::inCoordRange(g.floor.rightX)
            && g.floor.rightX > g.floor.leftX + 12.0f && math::inCoordRange(g.floor.centerY))
        {
            out.leftX = g.floor.leftX;
            out.rightX = g.floor.rightX;
            out.floorY = g.floor.centerY;
            out.leftY = math::inCoordRange(g.floor.leftY) ? g.floor.leftY : g.floor.centerY;
            out.rightY = math::inCoordRange(g.floor.rightY) ? g.floor.rightY : g.floor.centerY;
        }
        if (g.hasLedges && math::inCoordRange(g.leftLedge.x) && math::inCoordRange(g.rightLedge.x)
            && g.rightLedge.x > g.leftLedge.x + 12.0f && math::inCoordRange(g.leftLedge.y)
            && math::inCoordRange(g.rightLedge.y))
        {
            out.leftX = g.leftLedge.x;
            out.rightX = g.rightLedge.x;
            out.leftY = g.leftLedge.y;
            out.rightY = g.rightLedge.y;
        }
        if (g.blast.valid && math::inCoordRange(g.blast.left) && math::inCoordRange(g.blast.right)
            && g.blast.right > g.blast.left + 40.0f && math::inCoordRange(g.blast.bottom)
            && math::inCoordRange(g.blast.top) && g.blast.top > g.blast.bottom + 40.0f)
        {
            out.blastL = g.blast.left;
            out.blastR = g.blast.right;
            out.blastB = g.blast.bottom;
            out.blastT = g.blast.top;
        }
        if (out.blastL > out.leftX - 24.0f)
        {
            out.blastL = out.leftX - 120.0f;
        }
        if (out.blastR < out.rightX + 24.0f)
        {
            out.blastR = out.rightX + 120.0f;
        }
        if (out.blastB > out.floorY - 30.0f)
        {
            out.blastB = out.floorY - 108.0f;
        }
        if (out.blastT < out.floorY + 60.0f)
        {
            out.blastT = out.floorY + 180.0f;
        }
        for (int s = 0; s < 2; s++)
        {
            const float lx = (s == 0) ? out.leftX : out.rightX;
            const float ly = (s == 0) ? out.leftY : out.rightY;
            out.hasWall[s] = g.hasWall[s] ? 1u : 0u;
            out.wallXAtMid[s] = (g.hasWall[s] && math::inCoordRange(g.wallXAtMid[s])) ? g.wallXAtMid[s] : lx;
            out.wallBottomY[s] = (g.hasWall[s] && math::inCoordRange(g.wallBottomY[s]))
                                     ? g.wallBottomY[s]
                                     : (ly - 36.0f);
        }
    }

    static inline bool charDrillHasEvent(const CharDrillStatusEvent* evs, u8 count, s16 target)
    {
        if (evs == NULL)
        {
            return false;
        }
        const u8 n = count > kCharMaxEvents ? static_cast<u8>(kCharMaxEvents) : count;
        for (u8 i = 0; i < n; i++)
        {
            if (evs[i].status == target)
            {
                return true;
            }
        }
        return false;
    }

    static inline bool charDrillIsOnStageSafe(const StageGeometry& g, float x, float y, u8 airborne)
    {
        if (airborne != 0u || !math::inCoordRange(x) || !math::inCoordRange(y))
        {
            return false;
        }
        if (g.floor.valid)
        {
            return isOnStageSurface(g, x, y, false);
        }
        return x >= -70.5f && x <= 70.5f && y >= -12.0f;
    }

    static inline bool charDrillIsLedgeStatus(s16 status)
    {
        return status >= game::kStatusCliffCatchMove && status <= game::kStatusCliffWait;
    }

    static inline bool charDrillIsDamageStatus(s16 status)
    {
        return status >= game::kStatusDamage && status <= game::kStatusDamageFlyRoll;
    }

    static inline bool charDrillIsDeadOrOut(s16 status, u8 outOfPlay)
    {
        return outOfPlay != 0u || status == game::kStatusDead || status == game::kStatusStandby;
    }
}
}
