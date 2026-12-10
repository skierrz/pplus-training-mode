#pragma once

#include "stub/module_hook.h"

namespace tm {
namespace stub {
    extern const hook::ModuleSite kSetGuardSite;
    void drillGuardEntry();
}
}
