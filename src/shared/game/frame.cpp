#include "shared/game/frame.h"

#include <gf/gf_application.h>

#include "shared/game/mem.h"
#include "shared/pplus_addrs.h"

namespace tm {
namespace game {
    u32 frameCounter()
    {
        if (g_gfApplication == NULL)
        {
            return 0;
        }
        return *reinterpret_cast<const u32*>(reinterpret_cast<const u8*>(g_gfApplication) + 0x100);
    }

    bool systemOverlayActive()
    {
        if (isRam(g_gfApplication))
        {
            const u8 flags = reinterpret_cast<const u8*>(g_gfApplication)[0xED];
            if ((flags & 0x30u) != 0u)
            {
                return true;
            }
        }
        const u8* sm = reinterpret_cast<const u8*>(addrs::dol::kShutdownMgr);
        return sm[0x0Du] != 1u && sm[0x0Cu] == 0u && (sm[0x00u] & 0x70u) != 0u;
    }
}
}
