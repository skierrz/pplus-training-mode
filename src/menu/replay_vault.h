#pragma once

#include <types.h>

struct gfPadStatus;

namespace tm {
namespace menu {
namespace replayVault {
    void attach();
    void detach();
    void onRender(u32 call);
    void onPads(u32 phase, gfPadStatus* pads);
}
}
}
