#pragma once

#include "stub/module_hook.h"

namespace tm {
namespace stub {
    extern const hook::ModuleSite kInputSite;
    extern const hook::ModuleSite kCursorSite;
    void inputEntry();
    void cursorEntry();
}
}
