#pragma once

#include <types.h>

#include "shared/replay_bridge.h"

// Shared SD .brep viewer-global restore & orphan handoff cleanup defined once
// in core `extra` (`src/extra/module.cpp`) and exported to `extra_replay`,
// avoiding a duplicate copy inside `extra_replay` while keeping Training/VS
// orphan cleanup independent of `brep_player.cpp`.
namespace tm {
namespace extra {
    void brepRestoreViewerGlobals(const replay::SdBrepHandoff* ho);
    void brepPlayerDiscardOrphan(u8* settingsBlock);
    bool brepBridgeOfflineArmed(const u8* settingsBlock);
    bool brepBridgeSdArmed(const u8* settingsBlock);
    void brepBridgeClearSd(u8* settingsBlock);
}
}
