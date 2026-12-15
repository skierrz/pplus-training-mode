#pragma once

#include <types.h>

#include "main/game/olimar_warp_logic.h"

class Fighter;

// Warps Olimar's active Pikmin articles cleanly alongside Olimar and keeps
// ftPikmin's embedded position-history ring (+0x1FE8C) synchronized.
namespace tm {
namespace game {
    // Dispatches Olimar Pikmin warp (default) or solo-standby hide/show
    // (when kOlimarFlagStandby is set; kOlimarFlagAirborne encodes standby on)
    // reading Olimar's freshly stamped posture (x, y, lr). Safe no-op on
    // non-Olimar fighters or 0 live Pikmin.
    void warpOlimarPikminOp(Fighter* olimar, u32 flags);
}
}
