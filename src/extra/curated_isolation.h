#pragma once

#include <types.h>

#include "extra/curated_isolation_core.h"

namespace tm {
namespace main {
    struct Settings;
}
namespace extra {
    // Lifecycle hooks owned by extra::module attach/detach.
    void curatedIsolationAttach();
    void curatedIsolationDetach();

    // Runtime bridge for curated modes (pass-through / 0 B Network RAM until a
    // mode explicitly enters isolation).
    bool curatedIsolationEnterRuntime(u32 allowFlags);
    void curatedIsolationUpdateAllowRuntime(u32 allowFlags);
    void curatedIsolationExitRuntime();
    void curatedIsolationDiscardRuntime();
    bool curatedIsolationIsActive();

    // Hooked into ExtraHooks::scenarioSavedView so SD saves project back to
    // Home Lab's snapshot + Tier-1 Global Personal Prefs while isolated.
    void curatedIsolationSavedView(main::Settings& out);
}
}
