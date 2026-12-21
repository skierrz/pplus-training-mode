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
    int replayPrimaryPlayer();
    bool replayWatchPaused();
    u8 replayViewerControllerType();
    const ReplayTakeoverCore& replayCoreState();

    // Polled from main module's pad callback in replay sessions.
    void replayStepPads(u32 phase, gfPadStatus* pads, const MatchState& match);

    // Polled from main module's fighter-input callback in replay sessions
    // (Method B2 opponent slice capture and replay-slice playback).
    void replayOnFighterInput(const iface::FighterInput* call);

    // Passive per-frame hook for auto stock/heavy-hit marker detection.
    void replayOnFrame();

    // Translate a TMRB SliceFrame (gfPadButtons bitmask + signed s8 stick) into
    // Brawl/P+ ipPadButton + clamped [-1, 1] stick axis (matching tools/tm_cli.py).
    inline u32 replayGfToIpButtons(u32 gf)
    {
        u32 out = 0u;
        if (gf & 0x0100u) out |= 0x0001u; // A -> Attack
        if (gf & 0x0200u) out |= 0x0002u; // B -> Special
        if (gf & 0x0C00u) out |= 0x0004u; // X | Y -> Jump
        if (gf & 0x0060u) out |= 0x0008u; // L | R -> Guard
        if (gf & 0x0010u) out |= 0x0009u; // Z -> Attack | Guard (Grab)
        if (gf & 0x0008u) out |= 0x0400u; // D-Up -> AppealHi
        if (gf & 0x0004u) out |= 0x1000u; // D-Down -> AppealLw
        if (gf & 0x0001u) out |= 0x2800u; // D-Left -> AppealS Left
        if (gf & 0x0002u) out |= 0x4800u; // D-Right -> AppealS Right
        return out;
    }

    inline float replayNormStick(s8 raw)
    {
        float v = static_cast<float>(raw) / 80.0f;
        if (v > 1.0f) v = 1.0f;
        if (v < -1.0f) v = -1.0f;
        return v;
    }

    // Programmatic or chord/modal-triggered transition from Watching -> Takeover.
    bool replayTriggerTakeover(int targetPlayer, int livePort, ReplayOpponentMode oppMode, const MatchState& match);

    // Exports the current takeover moment as a timestamped .tmr recording on SD.
    bool replayExportMoment();

    // Exits the current replay cleanly back to Vault -> Replays (scReplay).
    void replayExitToVault();

    // 3-Tab Replay Pause Menu action hooks (src/extra/replay_menu.cpp).
    void replayMenuSetArmedPlayer(u8 playerNo);
    void replayMenuActionTakeover(int targetPlayer, int ownerPort, const MatchState& match);
    void replayMenuActionRetry();
    void replayMenuActionReturnWatch();
    bool replayCanReturnToWatch();
    void replayApplyTakeoverControlsLive();
    void replayMenuActionBookmark();
    void replayMenuActionExport();
    void replayMenuActionVanillaPause();
    bool replayMenuSyncSettings(u8 oppMode, u8 prerollFrames, u8 tryEndMode, u8 ffMult, bool takeoverOn);
    void replayMenuSyncTeammate(u8 mateMode, u8 coopPort);
    u8 replayConnectedPortsMask();
}
}
