#pragma once

#include <string.h>
#include <types.h>

// Shared pure host-testable drill counter and streak accumulator helpers.
// Zero Brawl headers so all logic compiles identically on PowerPC (MWCC 4.2)
// and PC host tests (32-bit MSVC).
namespace tm {
namespace extra {
    struct DrillStats {
        u32 attempts;
        u32 hits;
        u32 misses;
        u32 streak;
        u32 bestStreak;
    };

    inline void drillStatsReset(DrillStats& s)
    {
        memset(&s, 0, sizeof(s));
    }

    template <typename T>
    inline void drillBumpStreak(T& streak, T& bestStreak)
    {
        if (++streak > bestStreak)
        {
            bestStreak = streak;
        }
    }

    template <typename T>
    inline void drillRecordStreak(T& streak, T& bestStreak, bool hit)
    {
        if (hit)
        {
            drillBumpStreak(streak, bestStreak);
        }
        else
        {
            streak = 0;
        }
    }

    template <typename T>
    inline void drillRecordAttempt(T& attempts, T& hits, T& streak, T& bestStreak, bool hit)
    {
        attempts++;
        if (hit)
        {
            hits++;
            drillBumpStreak(streak, bestStreak);
        }
        else
        {
            streak = 0;
        }
    }

    inline void drillStatsRecord(DrillStats& s, bool hit)
    {
        s.attempts++;
        if (hit)
        {
            s.hits++;
            drillBumpStreak(s.streak, s.bestStreak);
        }
        else
        {
            s.misses++;
            s.streak = 0;
        }
    }
}
}
