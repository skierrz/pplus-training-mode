#pragma once

#include "main/game/match.h"
#include "main/game/replay_takeover_core.h"

struct gfPadStatus;

// Runtime Replay Takeover engine (Stage 1 backend).
// Operates strictly inside sqReplay -> scMelee when opted-in via
// Settings::controls.replayTakeover. Guarantees zero-desync passive watching
// until takeover triggers, then executes the verified ipSwitch::stopPlay +
// ipPadConfig + 32-bit aiInput rebind + rule-end suppression handover.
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

    // Programmatic or chord-triggered handover from Passive Watching -> Active Takeover.
    bool replayTriggerTakeover(int targetPlayer, int livePort, ReplayOpponentMode oppMode, const MatchState& match);
}
}
