#pragma once

#include "stub/hook.h"

namespace tm {
namespace stub {
    // gfPadSystem updateSystem/updateGame and ipSwitch::update pad hooks.
    extern const hook::Site kPadsSystemSite;
    extern const hook::Site kPadsGameSite;
    extern const hook::Site kPadsFighterSite;
    void padsSystemEntry();
    void padsGameEntry();
    void padsFighterEntry();
}
}
