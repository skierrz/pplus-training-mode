#pragma once

#include <types.h>

#include "shared/block_layout.h"
#include "shared/replay_bridge.h"

// Pure module-load policy logic for scMelee (host-testable without Brawl or
// Syriinge headers). Places `extra` in Heaps::PokemonResource (MEM2, 1,024 KiB)
// and `extra2` (Training-only curated modes) in Heaps::AssistFigureResource
// (MEM2, 409.6 KiB) for Training; for opted-in local offline Versus loads only
// `match` + `extra` into PokemonResource when Poke Balls are off (falling back
// to AssistFigureResource when Poke Balls are on and Assist Trophies are off,
// or match only when both are on); and for opted-in offline sqReplay loads
// `match` + `extra` into PokemonResource (leaving >= 676 KiB free for preloaded
// Pokemon alongside extra), while hard-blocking Netplay and non-sqVsMelee modes.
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

    struct ExternalReplayGateInput {
        bool sceneIsMelee;
        bool isSqVsMelee;
        int gameMode;
        bool bridgeArmed;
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
        kPlanNone = 0,               // load no modules
        kPlanMatchOnly = 1,          // load match in OverlayMenu (leave fighter/item heaps untouched)
        kPlanMatchAndExtra = 2,      // load match in OverlayMenu + extra in selected MEM2 heap
        kPlanMatchExtraAndExtra2 = 3 // Training: match + extra (PokemonResource) + extra2 (AssistFigureResource)
    };

    enum ExtraHeapChoice {
        kExtraHeapNone = 0,
        kExtraHeapAssist = 1,   // Heaps::AssistFigureResource (MEM2, 410 KiB)
        kExtraHeapPokemon = 2   // Heaps::PokemonResource (MEM2, 1,024 KiB)
    };

    // True when the stub's resident settings block holds a valid, version- and
    // size-matched main::Settings header.
    static inline bool settingsHeaderValid(const u8* b)
    {
        return b != NULL && *reinterpret_cast<const u32*>(b + block::kSettings) == block::kSettingsMagic
               && *reinterpret_cast<const u16*>(b + block::kSettings + 4) == block::kSettingsVersion
               && *reinterpret_cast<const u16*>(b + block::kSettings + 6) == block::kSettingsSize;
    }

    // True when the stub's resident settings block holds an initialized
    // Settings struct with general.offlineVersus enabled.
    static inline bool offlineVersusOptIn(const u8* b)
    {
        return settingsHeaderValid(b) && b[block::kOfflineVersusOffset] != 0;
    }

    // True when the stub's resident settings block holds an initialized
    // Settings struct with controls.replayTakeover enabled.
    static inline bool replayTakeoverOptIn(const u8* b)
    {
        return settingsHeaderValid(b) && b[block::kReplayTakeoverOffset] != 0;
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

    // Pure external offline replay (Brawl Online .brep Playback / Brawlback)
    // load decision: requires an explicitly armed, CRC-verified TMRB mailbox
    // confirming offline Playback mode with live netplay inactive.
    static inline MatchPlan decideExternalReplayLoad(const ExternalReplayGateInput& in)
    {
        if (!in.sceneIsMelee || !in.isSqVsMelee || !in.bridgeArmed)
        {
            return kPlanNone;
        }
        if (in.gameMode != kMeleeGameMode && in.gameMode != kSpecialMeleeGameMode)
        {
            return kPlanNone;
        }
        return kPlanMatchAndExtra;
    }

    // Pure scMelee load + extra-heap decision (single source of truth).
    static inline MatchPlan decideMeleePlacement(const SceneGateInput& in, ExtraHeapChoice& outExtraHeap)
    {
        outExtraHeap = kExtraHeapNone;
        if (!in.sceneIsMelee || in.isNetplayGct || in.isNetplayVsync || in.isReplayFlag)
        {
            return kPlanNone;
        }
        if (in.trainingMode)
        {
            outExtraHeap = kExtraHeapPokemon;
            return kPlanMatchExtraAndExtra2;
        }
        if (!in.optInEnabled || !in.isSqVsMelee || in.gameMode != kMeleeGameMode)
        {
            return kPlanNone;
        }
        if (!in.pokeBallsEnabled)
        {
            outExtraHeap = kExtraHeapPokemon;
            return kPlanMatchAndExtra;
        }
        if (!in.assistTrophiesEnabled)
        {
            outExtraHeap = kExtraHeapAssist;
            return kPlanMatchAndExtra;
        }
        return kPlanMatchOnly;
    }

    // Pure scMelee extra-heap selection.
    static inline ExtraHeapChoice decideExtraHeap(const SceneGateInput& in)
    {
        ExtraHeapChoice extraHeap = kExtraHeapNone;
        decideMeleePlacement(in, extraHeap);
        return extraHeap;
    }

    // Pure scMelee load decision.
    static inline MatchPlan decideMeleeLoad(const SceneGateInput& in)
    {
        ExtraHeapChoice extraHeap = kExtraHeapNone;
        return decideMeleePlacement(in, extraHeap);
    }
}
}
