#include "stub/dispatch.h"

#include <OS/OSError.h>
#include <stddef.h>

#include "shared/drill_session.h"

namespace tm {
namespace dispatch {
    // Lives as long as the stub (the whole session), so a module's settings
    // survive it being unloaded between matches. Zero at boot.
    // Reserve +32 B so settings() is guaranteed 32-byte aligned inside the
    // buffer, placing ExternalReplayBridge (+0x3C0..+0x3FF) on two exclusive
    // Broadway L1D cache lines regardless of REL bssAlign.
    static u8 s_settingsRaw[iface::kSettingsBlockSize + 32u];

    u8* settings()
    {
        size_t mis = reinterpret_cast<size_t>(s_settingsRaw) & 31u;
        return s_settingsRaw + ((32u - mis) & 31u);
    }

    drills::Session* session()
    {
        return drills::sessionIn(settings());
    }
}
}

extern "C" tm::iface::Interface g_tmDispatchTable = {
    tm::iface::kVersion,
    sizeof(tm::iface::Interface),
    {OSReport, tm::dispatch::settings},
    {NULL, NULL, NULL, NULL, NULL}
};

namespace tm {
namespace dispatch {
    iface::Interface& table()
    {
        return g_tmDispatchTable;
    }

    void clearCallbacks()
    {
        g_tmDispatchTable.callbacks.render = NULL;
        g_tmDispatchTable.callbacks.pads = NULL;
        g_tmDispatchTable.callbacks.fighterPad = NULL;
        g_tmDispatchTable.callbacks.fighterInput = NULL;
        g_tmDispatchTable.callbacks.fighterFixCamera = NULL;
    }
}
}
