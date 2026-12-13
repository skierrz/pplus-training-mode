#pragma once

#include <types.h>

#include "extra/warmup_playlist_core.h"
#include "main/ui/hud_layout.h"
#include "main/cpu/driver.h"
#include "main/cpu/view.h"
#include "main/game/match.h"

class Fighter;

// General Lab aids runtime (compiled strictly into extra_lab / XLAB so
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

    void labAidsAttach();
    void labAidsDetach();
    void labAidsResetTransient();
    void labAidsFrame();

    bool labAidsWants3dDraw();
    void labAidsDraw3d(const game::MatchState& match);

    bool labAidsWants2dDraw(const game::MatchState& match);
    ui::layout::Box labAidsTopBandBox(const game::MatchState& match, bool wide);
    void labAidsDraw2d(const game::MatchState& match);

    bool labAidsWantsCpuPreempt();
    bool labAidsCpuStep(const cpu::Owner& who, const cpu::View& v, Fighter* f, cpu::Frame& out, u32 lastButtons);

    // Warm-Up Playlist modal & rep-feed hooks.
    const WarmupPlaylistState& labAidsWarmupState();
    void labAidsWarmupStartPreset(u8 presetId);
    void labAidsWarmupSkipStage();
    void labAidsWarmupStop();
    void labAidsDiscardMechIso();
    void labAidsNotifyTechRep(u8 warmupEv, bool passed);
}
}
