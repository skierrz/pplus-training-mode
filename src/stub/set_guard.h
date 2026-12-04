#pragma once

class CoreApi;

namespace tm {
namespace stub {
    // Refuses mid-match Code Menu character swaps while a Skill Drill is active
    // (see set_guard.cpp). Call from _prolog.
    bool installSetGuard(CoreApi* api);
}
}
