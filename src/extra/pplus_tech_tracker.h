#pragma once

#include "extra/pplus_tech_tracker_core.h"
#include "shared/telemetry.h"

// Live runtime adapter in the extra module for the 44-fighter P+ signature
// tech tracker and its "TMTT" RAM telemetry block + optional OSD callouts.
namespace tm {
namespace extra {
    void techTrackerAttach();
    void techTrackerDetach();
    void techTrackerReset();
    void techTrackerFrame();
    // Character-specific tech label for the live P1 fighter (NULL if universal-only).
    const char* techTrackerHumanFighterLabel();
#if TM_TEST_TELEMETRY
    const TechTrackerBlock* techTrackerBlock();
#endif
}
}
