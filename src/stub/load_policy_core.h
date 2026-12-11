#pragma once

#include <string.h>
#include <types.h>

#include "shared/block_layout.h"
#include "shared/drill_session.h"
#include "shared/interface.h"
#include "shared/replay_bridge.h"

// Pure module-load policy logic for scMelee (host-testable without Brawl or
// Syriinge headers). In Training Mode, co-locates `extra` and `extra2` inside
// Heaps::PokemonResource (MEM2, 1,024 KiB, leaving ~300 KiB free) with an
// AssistFigureResource fallback for custom modpacks, leaving AssistFigureResource
// (410 KiB) 100% free for native Brawl/P+ Assist Trophies across 1P-4P.
// For opted-in local offline Versus loads only `match` + `extra` into
// PokemonResource when Poke Balls are off (falling back to AssistFigureResource
// when Poke Balls are on and Assist Trophies are off, or match only when both
// are on); and for opted-in offline sqReplay loads `match` + `extra` into
// PokemonResource (leaving >= 640 KiB free for preloaded Pokemon alongside extra).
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
        bool assistTrophiesEnabled;
        bool pokeBallsEnabled;
        bool sdBrepArmed;
        ReplayGateInput()
            : sceneIsMelee(false),
              isSqReplay(false),
              gameMode(0),
              isNetplayGct(false),
              isNetplayVsync(false),
              replayOptInEnabled(false),
              assistTrophiesEnabled(false),
              pokeBallsEnabled(false),
              sdBrepArmed(false)
        {
        }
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
        kPlanNone = 0,                // load no modules
        kPlanMatchOnly = 1,           // load match in OverlayMenu (leave fighter/item heaps untouched)
        kPlanMatchAndExtra = 2,       // load match in OverlayMenu + extra in selected MEM2 heap
        kPlanMatchExtraAndExtra2 = 3, // Training: match + extra + mode-family slot-2 ({XLAB,XSCN,XDRL})
        kPlanMatchExtraAndReplay = 3  // Replay: match + extra + RPLY co-located in selected MEM2 heap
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
#ifdef __MWERKS__
        return b != NULL && *reinterpret_cast<const u32*>(b + block::kSettings) == block::kSettingsMagic
               && *reinterpret_cast<const u32*>(b + block::kSettings + 4)
                      == ((static_cast<u32>(block::kSettingsVersion) << 16) | static_cast<u32>(block::kSettingsSize));
#else
        return b != NULL && *reinterpret_cast<const u32*>(b + block::kSettings) == block::kSettingsMagic
               && *reinterpret_cast<const u16*>(b + block::kSettings + 4) == block::kSettingsVersion
               && *reinterpret_cast<const u16*>(b + block::kSettings + 6) == block::kSettingsSize;
#endif
    }

    // True when the stub's resident settings block holds an initialized
    // Settings struct with general.offlineVersus enabled.
    static inline bool offlineVersusOptIn(const u8* b)
    {
        return settingsHeaderValid(b) && b[block::kOfflineVersusOffset] != 0;
    }

    // True when Replay Takeover is enabled for sqReplay: defaults ON before
    // Settings are initialized (first-boot Vault -> Replays) and honors
    // controls.replayTakeover once the Settings block is valid.
    static inline bool replayTakeoverOptIn(const u8* b)
    {
        if (b == NULL)
        {
            return false;
        }
        if (!settingsHeaderValid(b))
        {
            return true;
        }
        return b[block::kReplayTakeoverOffset] != 0;
    }

    // Selects the Training mode-family Slot-2 module kind from drills::Session
    // armed on the Boot Mode Select screen before scMelee starts.
    static inline u32 trainingSlot2Kind(const u8* b)
    {
        const drills::Session* s = drills::sessionIn(const_cast<u8*>(b));
        if (s != NULL)
        {
            if (s->drill == drills::kDrillCharTraining)
            {
                return iface::kKindExtraChar;
            }
            if (s->drill != drills::kDrillNone)
            {
                return iface::kKindExtraDrills;
            }
            if (s->pendingScenario != 0u)
            {
                return iface::kKindExtraScen;
            }
        }
        return iface::kKindExtraLab;
    }

    // Pure sqReplay -> scMelee load + extra-heap decision. Prefers
    // AssistFigureResource (leaving all 1,024 KiB of PokemonResource untouched)
    // when Poke Balls are on and Assist Trophies are off, and otherwise loads
    // extra + extra_replay into PokemonResource (leaving >= 639 KiB free).
    // An armed SD .brep handoff always loads match + extra + extra_replay so
    // playback runs even when Replay Takeover chrome is toggled Off.
    static inline MatchPlan decideReplayPlacement(const ReplayGateInput& in, ExtraHeapChoice& outExtraHeap)
    {
        outExtraHeap = kExtraHeapNone;
        if (!in.sceneIsMelee || !in.isSqReplay || (!in.replayOptInEnabled && !in.sdBrepArmed) || in.isNetplayGct
            || in.isNetplayVsync)
        {
            return kPlanNone;
        }
        if (in.gameMode != kMeleeGameMode && in.gameMode != kSpecialMeleeGameMode)
        {
            return kPlanNone;
        }
        outExtraHeap = (in.pokeBallsEnabled && !in.assistTrophiesEnabled) ? kExtraHeapAssist : kExtraHeapPokemon;
        return kPlanMatchExtraAndReplay;
    }

    static inline MatchPlan decideReplayLoad(const ReplayGateInput& in)
    {
        ExtraHeapChoice extraHeap = kExtraHeapNone;
        return decideReplayPlacement(in, extraHeap);
    }

    static inline ExtraHeapChoice decideReplayExtraHeap(const ReplayGateInput& in)
    {
        ExtraHeapChoice extraHeap = kExtraHeapNone;
        decideReplayPlacement(in, extraHeap);
        return extraHeap;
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
        return kPlanMatchExtraAndReplay;
    }

    // True for offline multiplayer Versus sequences sharing scMelee Preset 0:
    // Standard VS (sqVsMelee), Special VS / All-Star VS (sqSpMelee),
    // Rotation (sqQuMelee), and Tourney (sqToMelee).
    static inline bool isOfflineVsSequence(const char* seq, const char* suffix = "Melee")
    {
        if (seq == NULL || seq[0] != 's' || seq[1] != 'q' || seq[2] == '\0')
        {
            return false;
        }
        u16 tag = static_cast<u16>((static_cast<u16>(static_cast<u8>(seq[2])) << 8)
                                   | static_cast<u16>(static_cast<u8>(seq[3])));
        return (tag == 0x5673u || tag == 0x5370u || tag == 0x5175u || tag == 0x546Fu) && strcmp(seq + 4, suffix) == 0;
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
        bool vsMode = (in.gameMode == kMeleeGameMode || in.gameMode == kSpecialMeleeGameMode);
        if (!in.optInEnabled || !in.isSqVsMelee || !vsMode)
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
