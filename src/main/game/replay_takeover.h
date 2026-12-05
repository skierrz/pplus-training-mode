#pragma once

#include "main/game/match.h"
#include "main/game/replay_takeover_core.h"
#include "shared/interface.h"

struct gfPadStatus;

// Runtime unified multi-source Replay Takeover engine (linked in extra on Wii
// via ExtraHooks::backendHook, compiled directly in PC host tests).
// Supports BOTH native P+ Vault replays (sqReplay -> scMelee) AND external
// offline replay players (Brawl Online .brep Playback, Brawlback, harness)
// via the versioned ExternalReplayBridge ("TMRB") guest-RAM mailbox.
namespace tm {
namespace game {
    void replayAttach(bool inSession);
    void replayDetach();

    bool replaySession();
    bool replayWatching();
    bool replayActive();
    bool replayModalOpen();
    bool replayIsLabCpu(int playerNo);
    int replayTargetPlayer();
    const ReplayTakeoverCore& replayCoreState();

    // Polled from main module's pad callback in replay sessions.
    void replayStepPads(u32 phase, gfPadStatus* pads, const MatchState& match);

    // Polled from main module's fighter-input callback in replay sessions
    // (Method B2 opponent slice capture and replay-slice playback).
    void replayOnFighterInput(const iface::FighterInput* call);

    // Passive per-frame hook for auto stock/heavy-hit marker detection.
    void replayOnFrame();

    // Programmatic or chord/modal-triggered handover from Watching -> Takeover.
    bool replayTriggerTakeover(int targetPlayer, int livePort, ReplayOpponentMode oppMode, const MatchState& match);

    // Exports the current takeover savestate snapshot to /Project+/tm/replay_moment.tms.
    bool replayExportMoment();
}
}
