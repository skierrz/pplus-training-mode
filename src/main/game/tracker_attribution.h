#pragma once

#include <types.h>

#include "main/game/tracker.h"

// Pure C++03 4-fighter hit attribution logic (zero Brawl/Wii headers).
// Resolves direct melee hits, simultaneous 2v2/FFA hits, Ice Climbers partner
// hits, and 3P/4P projectile/item hits via Brawl's soDamageModule attacker info
// + proximity-weighted attackActive tie-breaking + 1v1 elimination fallback.
namespace tm {
namespace game {
    struct AttrCandidate {
        bool used;
        bool partner;
        bool attackActive;
        bool hasPos;
        int entryId;
        u32 taskId;
        float x;
        float y;
    };

    struct AttrDamageHint {
        bool valid;
        int directTaskId;    // -1 if unavailable
        int indirectTaskId;  // -1 if unavailable
        int indirectEntryId; // -1 if unavailable
    };

    inline void attrHintClear(AttrDamageHint& h)
    {
        h.valid = false;
        h.directTaskId = -1;
        h.indirectTaskId = -1;
        h.indirectEntryId = -1;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static inline int resolveByDamageHint(const AttrCandidate* slots, int count, int defIdx,
                                          const AttrCandidate& def, const AttrDamageHint& hint, u8& outHow)
    {
        if (!hint.valid)
        {
            return -1;
        }
        if (hint.directTaskId >= 0)
        {
            u32 tid = static_cast<u32>(hint.directTaskId);
            for (int a = 0; a < count; a++)
            {
                const AttrCandidate& at = slots[a];
                if (a == defIdx || !at.used || at.entryId == def.entryId)
                {
                    continue;
                }
                if (at.taskId == tid)
                {
                    outHow = static_cast<u8>(at.attackActive ? kByInflict : kByDamageInfo);
                    return a;
                }
            }
        }
        if (hint.indirectTaskId >= 0)
        {
            u32 tid = static_cast<u32>(hint.indirectTaskId);
            for (int a = 0; a < count; a++)
            {
                const AttrCandidate& at = slots[a];
                if (a == defIdx || !at.used || at.entryId == def.entryId)
                {
                    continue;
                }
                if (at.taskId == tid)
                {
                    outHow = static_cast<u8>(kByDamageInfo);
                    return a;
                }
            }
        }
        if (hint.indirectEntryId >= 0)
        {
            for (int a = 0; a < count; a++)
            {
                const AttrCandidate& at = slots[a];
                if (a == defIdx || !at.used || at.partner || at.entryId == def.entryId)
                {
                    continue;
                }
                if (at.entryId == hint.indirectEntryId)
                {
                    outHow = static_cast<u8>(kByDamageInfo);
                    return a;
                }
            }
        }
        return -1;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static inline int resolveHitAttacker(const AttrCandidate* slots, int count, int defIdx, bool shieldHit,
                                         const AttrDamageHint& hint, u8& outHow)
    {
        outHow = static_cast<u8>(kByNobody);
        if (slots == NULL || defIdx < 0 || defIdx >= count || !slots[defIdx].used)
        {
            return -1;
        }
        const AttrCandidate& def = slots[defIdx];

        // 1. Direct & indirect damage-module attribution (non-shield hits).
        if (!shieldHit)
        {
            int byHint = resolveByDamageHint(slots, count, defIdx, def, hint, outHow);
            if (byHint >= 0)
            {
                return byHint;
            }
        }

        // 2. Direct / shield attackActive match with nearest-distance tie-break.
        int bestAtk = -1;
        float bestDist2 = 0.0f;
        bool bestHasDist = false;
        int others = 0;
        int lastOther = -1;
        for (int a = 0; a < count; a++)
        {
            const AttrCandidate& at = slots[a];
            if (a == defIdx || !at.used || at.entryId == def.entryId)
            {
                continue;
            }
            if (!at.partner)
            {
                others++;
                lastOther = a;
            }
            if (!at.attackActive)
            {
                continue;
            }
            if (bestAtk < 0)
            {
                bestAtk = a;
                if (def.hasPos && at.hasPos)
                {
                    float dx = at.x - def.x;
                    float dy = at.y - def.y;
                    bestDist2 = dx * dx + dy * dy;
                    bestHasDist = true;
                }
            }
            else if (def.hasPos && at.hasPos)
            {
                float dx = at.x - def.x;
                float dy = at.y - def.y;
                float d2 = dx * dx + dy * dy;
                if (!bestHasDist || d2 < bestDist2)
                {
                    bestAtk = a;
                    bestDist2 = d2;
                    bestHasDist = true;
                }
            }
        }
        if (bestAtk >= 0)
        {
            outHow = static_cast<u8>(kByInflict);
            return bestAtk;
        }

        // 2.5. Projectile-on-shield attribution in 3P/4P when no melee attacker is active.
        if (shieldHit)
        {
            int byHint = resolveByDamageHint(slots, count, defIdx, def, hint, outHow);
            if (byHint >= 0)
            {
                return byHint;
            }
        }

        // 3. 1v1 projectile/item elimination fallback (exact 2-fighter parity).
        if (others == 1)
        {
            outHow = static_cast<u8>(kByElimination);
            return lastOther;
        }
        return -1;
    }
}
}
