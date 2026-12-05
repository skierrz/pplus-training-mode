#pragma once

#include <types.h>

#include "main/cpu/fighter_input.h"
#include "main/cpu/view.h"
#include "main/game/match.h"
#include "main/ui/pages/scenarios.h"

class Fighter;
struct soModuleEnumeration;

// Unified P+ Lab Scenario Presets runtime backend (src/extra/).
namespace tm {
namespace game {
    struct FighterRef;
}
namespace main {
    struct Settings;
}
namespace extra {
    struct StageGeometry;
    void scenarioPresetsAttach();
    void scenarioPresetsDetach();
    void scenarioPresetsPrepareSwap();
    void scenarioPresetsRestoreAfterSwap(const ui::pages::ScenarioMenuState& saved,
                                         const ui::pages::ScenarioExtMenuState& savedExt);
    void scenarioPresetsOnRender(const game::MatchState& match);
    bool scenarioPresetsWantsCpuPreempt();
    bool scenarioPresetsWants3dDraw();
    void scenarioPresetsDraw3d(const game::MatchState& match);
    // Canonical opponent info for current scenario preset (0xFF when Custom/any).
    u8 scenarioPresetsCanonicalCpuGmKind();
    const char* scenarioPresetsCanonicalCpuName();
    bool scenarioPresetsCpuMatchesCanonical();
    bool scenarioPresetsWantsTopBand(const game::MatchState& match);
    bool scenarioPresetsWantsDraw(const game::MatchState& match);
    int scenarioPresetsPlateRows(const game::MatchState& match);
    void scenarioPresetsDraw(const game::MatchState& match);
    void scenarioPresetsFrame();
    void scenarioPresetsCall(int call);
    bool scenarioPresetsCpuStep(const cpu::Owner& who, const cpu::View& v, Fighter* f, cpu::Frame& out,
                                u32 lastButtons);
    void scenarioPresetsSavedView(main::Settings& out);
    // Returns 0 (Right), 1 (Left), or 2 (Random) for Combo Trainer's
    // Recovery Trainer loop when Edgeguard scenario is active (2 otherwise).
    int scenarioPresetsEdgeguardSide();
    // Returns true when grabbing ledge should trigger Recovery Trainer reset
    // (always true outside Edgeguard scenario, or when Reset On == Ledge Grab).
    bool scenarioPresetsEdgeguardResetOnLedge();

    // Runs Edgeguard scenario's configured offstage launch/spawn when active.
    bool scenarioPresetsEdgeguardRespawn(const game::FighterRef& ref, const StageGeometry& geom, u32& rng,
                                         bool setNoclip, float damage);

    // When Combo Lab uses Alternate/Random side or Variance != Off, computes
    // fresh mirrored/varied P1 + CPU reset anchors and CPU percent.
    bool scenarioPresetsComboLabNextAnchors(const StageGeometry& geom, u32& rng, float& hmnX, float& hmnY,
                                            float& cpuX, float& cpuY, float& cpuDmg);
}
}
