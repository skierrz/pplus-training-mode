#pragma once

#include <types.h>

#include "main/game/status_ids.h"
#include "main/game/tracker.h"

// Frame advantage of an attack that connected, on hit or on shield: the
// frame the defender could act minus the frame the attacker could act, both
// as the trackers saw them. Positive means the attacker acts first.
namespace tm {
namespace game {
    struct Advantage {
        s8 attacker;        // tracker index
        s8 defender;        // tracker index
        s8 attackerPlayer;  // HUD slot 0-3
        s8 defenderPlayer;
        u8 shield;          // 1: on shield, 0: on hit
        u8 hits;            // hits in the exchange (multi-hit moves)
        u8 how;             // HitAttribution of the last hit
        u8 hidden;          // 1: past the display limit (logged, not shown)
        s16 value;
        s32 hitFrame;       // tracker frame of the last hit
        s32 attackerFrame;  // first frame the attacker could act
        s32 defenderFrame;  // first frame the defender could act
        s16 attackerStatus; // statuses at those frames, and the ones before
        s16 attackerPrev;
        s16 defenderStatus;
        s16 defenderPrev;
    };

    typedef void (*AdvantageSink)(const Advantage& result);

    void advantageAttach();
    void advantageDetach();
    // Clears every open exchange; `sink` receives each result, those past
    // the display limit too (`hidden`).
    void advantageReset(AdvantageSink sink);
    // Clears in-flight open exchanges (e.g. on a scenario warp) without
    // changing the registered sink or wiping the last settled result.
    void advantageClearOpen();
    // The result is final once the defender has stayed actionable for more
    // than this many frames (ProjectPunch's shield pressure gap tolerance):
    // a new hit within it continues the same pressure.
    void advantageSetTolerance(int frames);
    // Once per finished tracker frame (the tracker's frame listener).
    void advantageFrame();
    // The last result, or NULL before the first.
    const Advantage* lastAdvantage();

    // Whether the attacker may latch `attackerFrame = now` on `now == hitFrame`.
    // Frame-1 direct hits (e.g. Shine, Rest) carry intra-frame `actionable = 1`
    // from `entersActionable` even while locked in startup/hitlag; only non-direct
    // (projectile) hits with zero attacker hitlag can legitimately leave the
    // attacker idle on `hitFrame`.
    inline bool advantageAttackerCanLatch(s32 now, s32 hitFrame, u8 how, const FighterFrame& att)
    {
        if (!att.actionable)
        {
            return false;
        }
        return now > hitFrame || (how != kByInflict && att.hitlag == 0);
    }

    // Platform slide-off in grounded hitstun emits Damage (0x43) -> DamageAir
    // (0x44) with no new hitlag/hitstun; ignore so an open exchange is not reset.
    inline bool advantageIsSlideOff(const Tracked& def)
    {
        if (def.cur.shieldReceived || def.eventCount <= 0 || def.cur.hitlag > def.prev.hitlag
            || def.cur.hitstun > def.prev.hitstun)
        {
            return false;
        }
        for (int k = 0; k < def.eventCount; k++)
        {
            if (def.events[k].status != kStatusDamage + 1 || def.events[k].prev != kStatusDamage)
            {
                return false;
            }
        }
        return true;
    }
}
}
