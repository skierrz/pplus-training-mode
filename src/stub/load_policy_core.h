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
        u8 distinctSets; // distinct fighter heap sets (1..4), 0 = unknown
        u8 activePorts;  // SD .brep active fighter ports bitmask (bit p = port p), 0 = unknown
        ReplayGateInput()
            : sceneIsMelee(false),
              isSqReplay(false),
              gameMode(0),
              isNetplayGct(false),
              isNetplayVsync(false),
              replayOptInEnabled(false),
              assistTrophiesEnabled(false),
              pokeBallsEnabled(false),
              sdBrepArmed(false),
              distinctSets(2u),
              activePorts(0u)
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
        kExtraHeapAssist = 1,       // Heaps::AssistFigureResource (MEM2, 410 KiB)
        kExtraHeapPokemon = 2,      // Heaps::PokemonResource (MEM2, 1,024 KiB)
        kExtraHeapFighter4Res2 = 3, // Heaps::Fighter4Resource2 (MEM2, 583.5 KiB; free when <= 3 distinct sets)
        kExtraHeapFighter = 4       // Heaps::Fighter<N>Resource of the lowest unused port (MEM2, 5.3 MiB)
    };

    // Lowest fighter port (0..3) unused in an SD .brep replay, so Fighter4Resource
    // stays free for savestates in 2P matches. Returns -1 when all 4 play or unknown.
    static inline int freeFighterPort(u8 activePorts)
    {
        if ((activePorts & 0x0Fu) == 0u)
        {
            return -1;
        }
        for (int p = 0; p < 4; p++)
        {
            if ((activePorts & (1u << p)) == 0u)
            {
                return p;
            }
        }
        return -1;
    }

    // Canonical fighter-set group matching Brawl's stLoaderPlayer (0x8082C3C8)
    // and fighter_swap_core.h (Samus/ZSS, Bowser/Giga, Zelda/Sheik, ICs/Sopo/Nana, Wario/Wario-Man).
    static inline u8 replaySetGroup(u8 gmKind)
    {
        if (gmKind == 0x04u) return 0x03u;
        if (gmKind == 0x0Fu) return 0x0Eu;
        if (gmKind == 0x11u || gmKind == 0x12u) return 0x10u;
        if (gmKind == 0x2Cu) return 0x0Cu;
        if (gmKind == 0x2Du) return 0x17u;
        return gmKind;
    }

    // Counts distinct fighter heap sets across gmGlobalModeMelee::m_playersInitData[0..3]
    // (at mode + 0x98, stride 0x5C, state byte +1 != 3 = active, charKind at +0).
    static inline u8 countReplayDistinctSets(const u8* mode)
    {
        if (mode == NULL)
        {
            return 0u;
        }
        u8 seen[4];
        u8 distinct = 0u;
        const u8* pl = mode + 0x98u;
        for (u32 i = 0u; i < 4u; i++, pl += 0x5Cu)
        {
            if (pl[1] == 3u)
            {
                continue;
            }
            u8 grp = replaySetGroup(pl[0]);
            u8 j = 0u;
            for (; j < distinct && seen[j] != grp; j++)
            {
            }
            if (j == distinct)
            {
                seen[distinct++] = grp;
            }
        }
        return distinct;
    }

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

    // Pure parser for a raw tm/settings-{a,b}.bin image read on cold boot
    // before `main` has initialized the resident settings block. Mirrors
    // storage::checkHeader() and storage::validAreas() without pulling storage
    // headers into the stub. Returns true for a valid settings file (with
    // outOptIn = false for newer formats or older layouts so a newer save
    // still wins dual-slot sequence selection).
    struct SettingsFileHeaderRaw {
        u32 magic;
        u16 format;
        u16 headerSize;
        u32 size;
        u32 checksum;
        u32 sequence;
        u8 reserved[12];
    };

    struct SettingsFileHeadRaw {
        u16 areaCount;
        u16 layout;
        u32 reserved;
    };

    struct SettingsAreaEntryRaw {
        u8 id;
        u8 generation;
        u16 used;
        u32 offset;
    };

    static inline u32 settingsFileFnv1a(const u8* p, u32 size)
    {
#if defined(__MWERKS__) && defined(TM_MODULE_STUB)
        return packed::checksum(p, size, 0x811C9DC5u);
#else
        u32 h = 0x811C9DC5u;
        for (u32 i = 0; i < size; i++)
        {
            h = (h ^ p[i]) * 0x01000193u;
        }
        return h;
#endif
    }

    static inline bool parseSettingsFileOfflineVs(const u8* buf, u32 readLen, u32 fileBytes, u32& outSeq,
                                                  bool& outOptIn)
    {
        enum {
            kSettingsFileMagic = 0x544D5346, // "TMSF"
            kSettingsFileFormat = 1,
            kHeaderBytes = 32,
            kHeadBytes = 8,
            kAreaEntryBytes = 8,
            kChecksumFrom = 16,
            kMaxAreas = 31,
            kAreaGeneralId = 1,
            kAreaGeneralGen = 1,
            // Settings header is 8 bytes (magic, version, size) before GeneralSettings.
            kGeneralOfflineVsIdx = block::kOfflineVersusOffset - 8
        };
        outSeq = 0u;
        outOptIn = false;
        if (buf == NULL || readLen < kHeaderBytes || fileBytes < kHeaderBytes)
        {
            return false;
        }
        const SettingsFileHeaderRaw* hdr = reinterpret_cast<const SettingsFileHeaderRaw*>(buf);
        u32 size = hdr->size;
        u32 headOff = hdr->headerSize;
        if (hdr->magic != static_cast<u32>(kSettingsFileMagic) || headOff < kHeaderBytes || (headOff & 3u) != 0u
            || size < headOff || size > fileBytes || hdr->format < kSettingsFileFormat)
        {
            return false;
        }
        if (size <= readLen && settingsFileFnv1a(buf + kChecksumFrom, size - kChecksumFrom) != hdr->checksum)
        {
            return false;
        }
        outSeq = hdr->sequence;
        if (hdr->format > kSettingsFileFormat)
        {
            return true;
        }
        u32 tableOff = headOff + kHeadBytes;
        if (size < tableOff || size > readLen)
        {
            return false;
        }
        const SettingsFileHeadRaw* head = reinterpret_cast<const SettingsFileHeadRaw*>(buf + headOff);
        u32 count = head->areaCount;
        if (count > kMaxAreas || count * kAreaEntryBytes > size - tableOff)
        {
            return false;
        }
        const SettingsAreaEntryRaw* entries = reinterpret_cast<const SettingsAreaEntryRaw*>(buf + tableOff);
        bool v2 = (head->layout == block::kSettingsVersion);
        bool optIn = false;
        for (u32 i = 0; i < count; i++)
        {
            u32 off = entries[i].offset;
            u32 used = entries[i].used;
            if (off > size || used > size - off)
            {
                return false;
            }
            if (v2 && entries[i].id == kAreaGeneralId && entries[i].generation == kAreaGeneralGen
                && used > kGeneralOfflineVsIdx)
            {
                optIn = (buf[off + kGeneralOfflineVsIdx] != 0u);
            }
        }
        outOptIn = optIn;
        return true;
    }

    static inline bool probeOfflineVsFromBuffers(const u8* bufA, u32 readA, u32 fileA, const u8* bufB, u32 readB,
                                                 u32 fileB)
    {
        u32 seqA = 0u;
        u32 seqB = 0u;
        bool optA = false;
        bool optB = false;
        bool okA = parseSettingsFileOfflineVs(bufA, readA, fileA, seqA, optA);
        bool okB = parseSettingsFileOfflineVs(bufB, readB, fileB, seqB, optB);
        if (okA && okB)
        {
            return static_cast<s32>(seqB - seqA) > 0 ? optB : optA;
        }
        return okA ? optA : (okB ? optB : false);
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

    // Pure sqReplay -> scMelee load + extra-heap decision. In standard VS with
    // <= 3 distinct fighter sets (all 1v1, all 3P, and 4P with any ditto),
    // Fighter4Resource2 (583.5 KiB) stays empty for the entire match and
    // extra_replay lives in empty ItemExtraResource (204.8 KiB) - leaving both
    // item heaps (PokemonResource, AssistFigureResource) and both savestate
    // heaps (Fighter3Resource, Fighter4Resource) 100% untouched. In 4P with 4
    // distinct sets or Special VS (All-Star swaps), extra targets empty
    // PokemonResource (1,024 KiB) when Poke Balls are off, else
    // AssistFigureResource (409.6 KiB) when Assist Trophies are off, else
    // PokemonResource.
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
        // An SD .brep with an unused port keeps both modules in that port's FighterResource:
        // Fighter4Resource2 is then left to the savestates, which need it when port 3 plays.
        if (in.sdBrepArmed && freeFighterPort(in.activePorts) >= 0)
        {
            outExtraHeap = kExtraHeapFighter;
            return kPlanMatchExtraAndReplay;
        }
        if (in.gameMode == kMeleeGameMode && in.distinctSets >= 1u && in.distinctSets <= 3u)
        {
            outExtraHeap = kExtraHeapFighter4Res2;
            return kPlanMatchExtraAndReplay;
        }
        if (!in.pokeBallsEnabled)
        {
            outExtraHeap = kExtraHeapPokemon;
            return kPlanMatchExtraAndReplay;
        }
        outExtraHeap = !in.assistTrophiesEnabled ? kExtraHeapAssist : kExtraHeapPokemon;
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
