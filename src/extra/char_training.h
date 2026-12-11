#pragma once

#include <types.h>

#include "main/cpu/driver.h"
#include "main/cpu/view.h"
#include "main/game/match.h"

class Fighter;
class gfPadStatus;

namespace tm {
namespace main {
    struct Settings;
}
namespace extra {
    // Character Training runtime driver hosted in packed Slot-2 module
    // `extra_char` ("XCHR", ID 21589) for kDrillCharTraining (ID 20).
    // Drives all 9 Wave 1 non-savestateable character drills across 11 fighters:
    //   Snake C4 Recovery, Olimar Pikmin Adaptation Lab, Wolf Flash Target &
    //   Shorten, Lucario Aura Sphere Cancel Lab, Luigi Misfire Store Reaction,
    //   Ice Climbers Handoff Zone Loop, Link & Toon Link Bomb Self-Hit Recovery,
    //   Ness & Lucas PKT2 & Wall-Bonk Recovery, and Yoshi DJ Armor Counter.
    void charTrainingAttach();
    void charTrainingDetach();
    void charTrainingFrame();
    void charTrainingOnRender(const game::MatchState& match);
    bool charTrainingWantsDraw(const game::MatchState& match);
    int charTrainingPlateRows(const game::MatchState& match);
    void charTrainingDraw(const game::MatchState& match);
    u32 charTrainingHook(u32 phase, gfPadStatus* pads);
    bool charTrainingCpuStep(const cpu::Owner& who, const cpu::View& v, Fighter* f, cpu::Frame& out, u32 lastButtons);
    void charTrainingSavedView(main::Settings& out);
    void charTrainingReset();
    void charTrainingPrepareSwap();
    void charTrainingOnFighterSwap();
    bool charTrainingCpuInStandby();
    bool charTrainingActive();
}
}
