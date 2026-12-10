#pragma once

#include <types.h>

#include "main/game/match.h"

struct gfPadStatus;

// Clean ABI-checked bridge between core `extra` ("XTRA") and the replay-only
// `extra_replay` ("RPLY", ID 21585) module co-located in PokemonResource (or
// AssistFigureResource when Poke Balls are on and Assist Trophies are off)
// strictly during sqReplay and external offline replay sessions.
namespace tm {
namespace extra {
    enum {
        kExtraReplayBridgeMagic = 0x544D5250u, // "TMRP"
        kExtraReplayBridgeVersion = 1u
    };

    struct ExtraReplayBridge {
        u32 abiMagic;
        u16 abiVersion;
        u16 abiSize;
        void (*onRenderPre)(const game::MatchState& match);
        bool (*wantsRender2d)(const game::MatchState& match);
        void (*onRender2d)(const game::MatchState& match);
        void (*onFrame)();
        bool (*isActive)();
        bool (*isModalOpen)();
        u32 (*backendOp)(u32 op, u32 arg, const void* ptr);
        void (*stepPads)(u32 phase, gfPadStatus* pads, const game::MatchState& match);
    };

    // Exported from `extra` (called by extra_replay::attach / extra_replay::detach).
    bool registerExtraReplay(const ExtraReplayBridge* bridge);
}
}
