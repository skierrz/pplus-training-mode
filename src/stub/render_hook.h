#pragma once

#include "stub/hook.h"

namespace tm {
namespace stub {
    // End-of-frame render hook: logs scene changes and runs the module render callback.
    extern const hook::Site kRenderSite;
    void renderEntry();
}
}
