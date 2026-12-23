#pragma once

#include <types.h>

#include "shared/drill_session.h"

// Character-select icon filtering and locking rules for P+ skill drills.
// Characters use CSS icon ids (MuSelchkind, BrawlHeaders mu/menu.h; P+ roster
// in Source/ProjectM/CSS.ASM and CloneEngine.asm, mirrored in scripts/nav.py).
namespace tm {
namespace drills {
    enum {
        kIconMario = 0x00,
        kIconLink = 0x02,
        kIconZss = 0x04,
        kIconYoshi = 0x05,
        kIconFox = 0x07,
        kIconPikachu = 0x08,
        kIconLuigi = 0x09,
        kIconNess = 0x0B,
        kIconBowser = 0x0C,
        kIconPeach = 0x0D,
        kIconSheik = 0x0F,
        kIconIceClimbers = 0x10,
        kIconMarth = 0x11,
        kIconGnw = 0x12,
        kIconFalco = 0x13,
        kIconGanondorf = 0x14,
        kIconOlimar = 0x18,
        kIconLucas = 0x19,
        kIconLucario = 0x20,
        kIconToonLink = 0x24,
        kIconWolf = 0x25,
        kIconSnake = 0x26,
        kIconIvysaur = 0x2C,
        kIconMewtwo = 0x2E, // P+ clone slot at 0x80585DE0 (CloneEngine.asm:216)
        kIconKnuckles = 0x30,
        kIconEnd = 0xFF,    // ends a set; a set that starts with it allows anyone
        kSetSize = 24       // up to 23 icons plus kIconEnd terminator
    };

    struct SelectRule {
        u8 drill;            // DrillId
        u8 solo;             // a one-player select (the drill hides its CPU)
        u8 player[kSetSize]; // icons the player may take
        u8 cpu[kSetSize];    // icons the CPU may take (ignored when solo)
    };

    // Drill `drill`'s rule, NULL if it has none (2P, anyone on both sides).
    static inline const SelectRule* selectRuleOf(int drill)
    {
        static const SelectRule kRules[] = {
            // Strictly solo modes: 1P select, any fighter.
            {kDrillLedgedash, 1, {kIconEnd}, {kIconEnd}},
            {kDrillWavedash, 1, {kIconEnd}, {kIconEnd}},
            {kDrillLCancel, 1, {kIconEnd}, {kIconEnd}},
            {kDrillBreakTargets, 1, {kIconEnd}, {kIconEnd}},
            // Float / Hover & DJC: 1P solo CSS trimming to 6 hover/DJC fighters.
            {kDrillFloatDjc,
             1,
             {kIconPeach, kIconMewtwo, kIconGanondorf, kIconYoshi, kIconNess, kIconLucas, kIconEnd},
             {kIconEnd}},
            // Character Training: 2P CSS trimming P1 strictly to the 21 CSS icons
            // (22 fighters including Hold-L Giga Bowser on Bowser's slot) with bespoke drills.
            {kDrillCharTraining,
             0,
             {kIconMario, kIconLink, kIconZss, kIconYoshi, kIconFox, kIconPikachu, kIconLuigi,
              kIconNess, kIconBowser, kIconIceClimbers, kIconGnw, kIconFalco, kIconGanondorf,
              kIconOlimar, kIconLucas, kIconLucario, kIconToonLink, kIconWolf, kIconSnake,
              kIconIvysaur, kIconKnuckles, kIconEnd},
             {kIconEnd}}
        };
        for (u32 i = 0; i < sizeof(kRules) / sizeof(kRules[0]); i++)
        {
            if (kRules[i].drill == drill)
            {
                return &kRules[i];
            }
        }
        return NULL;
    }

    // Soft default CPU CSS icon for a pending scenario (coin pre-positioned on
    // CSS without locking either side). Returns kIconEnd when no preference.
    static inline u8 scenarioDefaultCpuIcon(u8 pendingScenario)
    {
        if (pendingScenario == 9u || pendingScenario == 10u)
        {
            return kIconFox; // kScenarioMultiHitSdi & kScenarioCrouchCancel -> Fox
        }
        if (pendingScenario == 6u || pendingScenario == 7u)
        {
            return kIconMarth; // kScenarioLedgetech & kScenarioSlideOff -> Marth
        }
        return kIconEnd;
    }

    // Soft default CPU CSS icon for a 2P skill drill (e.g., Powershield -> Falco
    // for immediate laser powershield practice without locking either side).
    static inline u8 drillDefaultCpuIcon(int drill)
    {
        return drill == kDrillPowershield ? static_cast<u8>(kIconFalco) : static_cast<u8>(kIconEnd);
    }

    static inline u8 defaultSoftCpuIcon(int drill, u8 pendingScenario)
    {
        if (drill != kDrillNone)
        {
            return drillDefaultCpuIcon(drill);
        }
        return scenarioDefaultCpuIcon(pendingScenario);
    }

    inline bool anyIcon(const u8* set)
    {
        return set[0] == kIconEnd;
    }

    inline bool setHas(const u8* set, int icon)
    {
        if (anyIcon(set))
        {
            return true;
        }
        for (int i = 0; i < kSetSize && set[i] != kIconEnd; i++)
        {
            if (set[i] == icon)
            {
                return true;
            }
        }
        return false;
    }

    // The one icon of a set that has exactly one, else kIconEnd.
    inline int onlyIcon(const u8* set)
    {
        return set[0] != kIconEnd && set[1] == kIconEnd ? set[0] : kIconEnd;
    }

    // Maps a CSS icon id to its match-setup gmCharacterKind (gm_lib.h:68-112,
    // CloneEngine.asm:216 for Mewtwo); -1 if unmapped.
    inline int kindOfIcon(int icon)
    {
        switch (icon)
        {
        case kIconMario:
            return 0;
        case kIconLink:
            return 2;
        case kIconZss:
            return 4;
        case kIconYoshi:
            return 5;
        case kIconFox:
            return 7;
        case kIconPikachu:
            return 8;
        case kIconLuigi:
            return 9;
        case kIconNess:
            return 11;
        case kIconBowser:
            return 12;
        case kIconPeach:
            return 13;
        case kIconSheik:
            return 15;
        case kIconIceClimbers:
            return 16;
        case kIconMarth:
            return 19;
        case kIconGnw:
            return 20;
        case kIconFalco:
            return 21;
        case kIconGanondorf:
            return 22;
        case kIconOlimar:
            return 26;
        case kIconLucas:
            return 27;
        case kIconLucario:
            return 36;
        case kIconToonLink:
            return 40;
        case kIconWolf:
            return 41;
        case kIconSnake:
            return 42;
        case kIconIvysaur:
            return 34;
        case kIconMewtwo:
            return 51;
        case kIconKnuckles:
            return 53;
        default:
            return -1;
        }
    }
}
}
