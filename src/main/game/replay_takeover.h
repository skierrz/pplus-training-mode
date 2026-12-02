#pragma once

#include "main/game/match.h"
#include "main/game/replay_takeover_core.h"
#include "shared/interface.h"

struct gfPadStatus;

// Runtime Replay Takeover engine (Stage 1-3 backend; linked in extra on Wii
// via ExtraHooks::backendHook, compiled directly in PC host tests).
// Operates strictly inside sqReplay -> scMelee when opted-in via
// Settings::controls.replayTakeover. Guarantees zero-desync passive watching
// until takeover triggers, supports rolling pre-roll keyframes + 1,168 B
// replay stream cursor snapshots, Method B2 live opponent replay-slice capture
// & playback with Lab CPU handoff, Return-to-Watch / Re-Takeover, Wii/Classic
// + P3/P4 port rebinding, and OSGetTick-throttled 2x-8x visual fast-forward.
namespace tm {
namespace game {
    void replayAttach(bool inSqReplay);
    void replayDetach();

    bool replaySession();
    bool replayWatching();
    bool replayActive();
    bool replayIsLabCpu(int playerNo);
    int replayTargetPlayer();

    // Polled from main module's pad callback in sqReplay sessions.
    void replayStepPads(u32 phase, gfPadStatus* pads, const MatchState& match);

    // Polled from main module's fighter-input callback in sqReplay sessions
    // (Method B2 opponent slice capture and replay-slice playback).
    void replayOnFighterInput(const iface::FighterInput* call);

    // Programmatic or chord-triggered handover from Passive Watching -> Active Takeover.
    bool replayTriggerTakeover(int targetPlayer, int livePort, ReplayOpponentMode oppMode, const MatchState& match);
}
}
