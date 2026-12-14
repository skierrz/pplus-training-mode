#pragma once

#include <types.h>

#include "extra/combo_lab_core.h"
#include "main/game/match.h"

// Combo Trainer backend (src/extra/) adapted from fudgepop01's
// SuperTraining onto P+ 3.2.1 APIs.
namespace tm {
namespace extra {
    void comboLabAttach();
    void comboLabDetach();
    void comboLabReset();
    void comboLabFrame();
    void comboLabDraw(const game::MatchState& match);
    void comboLabDraw2d(const game::MatchState& match);
    void comboLabSetAnchors(float hmnX, float hmnY, float hmnLr, float cpuX, float cpuY);
    bool placeCpuInFrontOfP1();
    void comboLabRepositionCpu();

    // Latest meter readings for playerNo (0..3), or NULL if invalid.
    const ComboMeterValues* comboLabMeters(int playerNo);
}
}
