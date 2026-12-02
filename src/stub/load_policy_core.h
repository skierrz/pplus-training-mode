#pragma once

#include <types.h>

#include "shared/block_layout.h"

// Pure module-load policy logic for scMelee (host-testable without Brawl or
// Syriinge headers). Places `extra` in Heaps::PokemonResource (MEM2, 1,024 KiB)
// for Training (restoring AssistFigureResource for Assist Trophies), opted-in
// local offline Versus when Poke Balls are off (falling back to
// AssistFigureResource when Poke Balls are on and Assist Trophies are off, or
// match only when both are on), and opted-in offline sqReplay (where
// PokemonResource keeps ~614 KiB free for preloaded Pokemon alongside extra),
// while hard-blocking Netplay and non-sqVsMelee modes.
namespace tm {
namespace policy {
    enum {
        kMeleeGameMode = 0x0,
        kSpecialMeleeGameMode = 0x1,
        kTrainingGameMode = 0xD
    };

    struct ReplayGateInput {
        bool sceneIsMelee;
        bool isSqReplay;
        int gameMode;
        bool isNetplayGct;
        bool isNetplayVsync;
        bool replayOptInEnabled;
    };

    struct SceneGateInput {
        bool sceneIsMelee;
        bool trainingMode;
        bool isSqVsMelee;
        int gameMode;
        bool isNetplayGct;
        bool isNetplayVsync;
        bool isReplayFlag;
        bool optInEnabled;
        bool assistTrophiesEnabled;
        bool pokeBallsEnabled;
        u32 activePlayers;
    };

    enum MatchPlan {
        kPlanNone = 0,          // load no modules
        kPlanMatchOnly = 1,     // load match in OverlayMenu (leave fighter/item heaps untouched)
        kPlanMatchAndExtra = 2  // load match in OverlayMenu + extra in selected MEM2 heap
    };

    enum ExtraHeapChoice {
        kExtraHeapNone = 0,
        kExtraHeapAssist = 1,   // Heaps::AssistFigureResource (MEM2, 410 KiB)
        kExtraHeapPokemon = 2   // Heaps::PokemonResource (MEM2, 1,024 KiB)
    };

    // True when the stub's resident settings block holds an initialized
    // Settings struct with general.offlineVersus enabled.
    static inline bool offlineVersusOptIn(const u8* b)
    {
        return b != NULL && *reinterpret_cast<const u32*>(b + block::kSettings) == block::kSettingsMagic
               && b[block::kOfflineVersusOffset] != 0;
    }

    // True when the stub's resident settings block holds an initialized
    // Settings struct with controls.replayTakeover enabled.
    static inline bool replayTakeoverOptIn(const u8* b)
    {
        return b != NULL && *reinterpret_cast<const u32*>(b + block::kSettings) == block::kSettingsMagic
               && b[block::kReplayTakeoverOffset] != 0;
    }

    // Pure sqReplay -> scMelee load decision. Loads match in OverlayMenu and
    // extra in PokemonResource (1,024 KiB MEM2, leaving ~614 KiB for Brawl's
    // preloaded Pokemon while keeping AssistFigureResource and FighterTechqniq
    // untouched) for opted-in offline VS / Special VS replays.
    static inline MatchPlan decideReplayLoad(const ReplayGateInput& in)
    {
        if (!in.sceneIsMelee || !in.isSqReplay || !in.replayOptInEnabled || in.isNetplayGct || in.isNetplayVsync)
        {
            return kPlanNone;
        }
        if (in.gameMode != kMeleeGameMode && in.gameMode != kSpecialMeleeGameMode)
        {
            return kPlanNone;
        }
        return kPlanMatchAndExtra;
    }

    static inline ExtraHeapChoice decideReplayExtraHeap(const ReplayGateInput& in)
    {
        return decideReplayLoad(in) == kPlanMatchAndExtra ? kExtraHeapPokemon : kExtraHeapNone;
    }

    // Pure scMelee extra-heap selection.
    static inline ExtraHeapChoice decideExtraHeap(const SceneGateInput& in)
    {
        if (!in.sceneIsMelee || in.isNetplayGct || in.isNetplayVsync || in.isReplayFlag)
        {
            return kExtraHeapNone;
        }
        if (in.trainingMode)
        {
            return kExtraHeapPokemon;
        }
        if (!in.optInEnabled || !in.isSqVsMelee || in.gameMode != kMeleeGameMode)
        {
            return kExtraHeapNone;
        }
        if (!in.pokeBallsEnabled)
        {
            return kExtraHeapPokemon;
        }
        return in.assistTrophiesEnabled ? kExtraHeapNone : kExtraHeapAssist;
    }

    // Pure scMelee load decision.
    static inline MatchPlan decideMeleeLoad(const SceneGateInput& in)
    {
        if (!in.sceneIsMelee || in.isNetplayGct || in.isNetplayVsync || in.isReplayFlag)
        {
            return kPlanNone;
        }
        if (in.trainingMode)
        {
            return kPlanMatchAndExtra;
        }
        if (!in.optInEnabled || !in.isSqVsMelee || in.gameMode != kMeleeGameMode)
        {
            return kPlanNone;
        }
        return decideExtraHeap(in) != kExtraHeapNone ? kPlanMatchAndExtra : kPlanMatchOnly;
    }
}
}
