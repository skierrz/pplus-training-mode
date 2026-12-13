#pragma once

#include <types.h>

#include "extra/warmup_playlist_core.h"
#include "main/ui/hud_layout.h"
#include "main/cpu/driver.h"
#include "main/cpu/view.h"
#include "main/game/match.h"

class Fighter;

// Wave B General Lab runtime (compiled strictly into extra_lab / XLAB so
// match, extra, extra_scen, extra_drills, extra_char, and extra_replay stay at
// 0 B overhead). Houses:
//   1. 2D Threat Range crisp GX bubbles (Poke / Burst / Anti-Air)
//   2. CPU Proximity & Ledge-Trap Triggers
//   3. Curated Warm-Up Playlist live runner & monochrome top progress strip
namespace tm {
namespace extra {
    enum WarmupTechEvent {
        kWarmupEvNone = 0,
        kWarmupEvWavedash = 1,
        kWarmupEvLCancel = 2,
        kWarmupEvRar = 3,
        kWarmupEvLedgedash = 4,
        kWarmupEvPowershield = 5,
        kWarmupEvShieldDrop = 6,
        kWarmupEvOosAction = 7,
        kWarmupEvCrouchCancel = 8,
        kWarmupEvLedgeSweetspot = 9,
        kWarmupEvLedgetech = 10,
        kWarmupEvEdgeguardHit = 11
    };

    void waveBLabAttach();
    void waveBLabDetach();
    void waveBLabResetTransient();
    void waveBLabFrame();

    bool waveBLabWants3dDraw();
    void waveBLabDraw3d(const game::MatchState& match);

    bool waveBLabWants2dDraw(const game::MatchState& match);
    ui::layout::Box waveBLabTopBandBox(const game::MatchState& match, bool wide);
    void waveBLabDraw2d(const game::MatchState& match);

    bool waveBLabWantsCpuPreempt();
    bool waveBLabCpuStep(const cpu::Owner& who, const cpu::View& v, Fighter* f, cpu::Frame& out, u32 lastButtons);

    // Warm-Up Playlist modal & rep-feed hooks.
    const WarmupPlaylistState& waveBLabWarmupState();
    void waveBLabWarmupStartPreset(u8 presetId);
    void waveBLabWarmupSkipStage();
    void waveBLabWarmupStop();
    void waveBLabDiscardMechIso();
    void waveBLabNotifyTechRep(u8 warmupEv, bool passed);
}
}
