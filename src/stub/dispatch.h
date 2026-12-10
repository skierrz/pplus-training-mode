#pragma once

#include "shared/interface.h"

// The one stub<->main interface instance. The stub's hooks read its callback
// slots; a loaded main module fills them.
extern "C" tm::iface::Interface g_tmDispatchTable;

namespace tm {
namespace drills {
    struct Session;
}
namespace dispatch {
    iface::Interface& table();

    // The 32-byte aligned persistent settings block and its drill session header.
    u8* settings();
    drills::Session* session();

    // Nulls every callback slot (before the main module is detached, or when
    // it must no longer be called).
    void clearCallbacks();
}
}
