#pragma once

#include <types.h>

#include "main/game/fighters.h"

class Fighter;
class soModuleEnumeration;

// Runtime backend for Pillar 3B per-fighter sandbox kits and Start Holding Item
// (lives in EXTRA2_CHAR_LAB_SRCS: extra_lab + extra_scen only).
namespace tm {
namespace extra {
    void fighterKitsAttach();
    void fighterKitsDetach();
    void fighterKitsPrepareSwap();
    void fighterKitsOnSavestateLoad();
    void fighterKitsNotifyReset(int playerNo);
    void fighterKitsNotifyAllReset();
    void fighterKitsApplyFighter(const game::FighterRef& ref, const soModuleEnumeration* m, int ftKind, int status);
    u32 fighterKitsInputOp(u32 op, int entryId);
}
}
