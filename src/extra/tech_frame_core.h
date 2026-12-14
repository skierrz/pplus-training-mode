#pragma once

#include <types.h>

#include "extra/drill_common_core.h"
#include "shared/math_util.h"

// Shared per-fighter frame snapshot and compact helpers passed into all five
// pure drill and character-training cores (zero Brawl headers; compiles on MWCC 4.2 and
// PC host).
namespace tm {
namespace extra {
    enum {
        kTechMaxEvents = 8,
        kTechNoFrame = -1
    };

    struct TechEvent {
        s16 status;
        s16 prev;
        s16 motionKind;
    };

    struct TechFrame {
        s32 frame;
        int ftKind;
        s32 entryId;
        s16 status;
        s16 motionKind;
        s16 hitstun;
        s16 xluFrames;
        u8 valid;
        u8 airborne;
        u8 actionable;
        u8 outOfPlay;
        u8 ledgeGrabs;
        u8 cypherLockout;
        u8 opponentDealtHit;
        u8 eventCount;
        u32 groups;
        u32 triggerButtons;
        float x;
        float y;
        float vx;
        float lr;
        float damage;
        float cypherStacks;
        TechEvent events[kTechMaxEvents];
    };

    inline bool techInRange(s16 v, s16 lo, s16 hi)
    {
        return static_cast<u32>(static_cast<s32>(v) - static_cast<s32>(lo))
               <= static_cast<u32>(static_cast<s32>(hi) - static_cast<s32>(lo));
    }

    inline void techBumpStreak(u16& streak, u16& best)
    {
        drillBumpStreak(streak, best);
    }
}
}
