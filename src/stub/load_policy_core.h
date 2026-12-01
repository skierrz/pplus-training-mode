#pragma once

#include <types.h>

#include "shared/block_layout.h"

// Pure module-load policy logic for scMelee (host-testable without Brawl or
// Syriinge headers). Decides whether Training or opted-in local offline Versus
// loads match (+ extra in AssistFigureResource when Assist Trophies are off, or
// match only when Assist Trophies are on so Brawl keeps AssistFigureResource
// free), while hard-blocking Netplay, Replays, and non-sqVsMelee modes.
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
        u32 activePlayers;
    };

    enum MatchPlan {
        kPlanNone = 0,          // load no modules
        kPlanMatchOnly = 1,     // load match in OverlayMenu (leave fighter/assist heaps untouched)
        kPlanMatchAndExtra = 2  // load match in OverlayMenu + extra in AssistFigureResource
    };

    enum ExtraHeapChoice {
        kExtraHeapNone = 0,
        kExtraHeapAssist = 1    // Heaps::AssistFigureResource (MEM2, 410 KiB)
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

    // Pure sqReplay -> scMelee load decision. Loads match only into OverlayMenu
    // (leaving AssistFigureResource, PokemonResource, and FighterTechqniq untouched
    // during playback) for opted-in offline VS / Special VS replays.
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
        return kPlanMatchOnly;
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
            return kExtraHeapAssist;
        }
        if (!in.optInEnabled || !in.isSqVsMelee || in.gameMode != kMeleeGameMode)
        {
            return kExtraHeapNone;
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
