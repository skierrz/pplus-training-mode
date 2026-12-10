#pragma once

#include <types.h>

#include "shared/game/code_probe.h"
#include "shared/game/mem.h"
#include "shared/pplus_addrs.h"

// Project+'s Code Menu state (Source/CodeMenu/CodeMenu.asm, data.cmnu loaded
// at 0x804E0000).
namespace tm {
namespace game {
    enum {
        kCodeMenuBase = addrs::pplus::kCodeMenuBase,
        kCodeMenuRootOffset = 0x4,
        kCodeMenuRootAddr = addrs::pplus::kCodeMenuRootDefault,
        kCodeMenuStateOffset = 0x34,
        kCodeMenuStateOpen = 4
    };

    // True once P+'s Code Menu data block (data.cmnu / dnet.cmnu) is loaded at
    // 0x804E0000. Accepts any 4-byte-aligned root pointer inside the Code Menu
    // block [0x804E0040, 0x804E1000) so custom builds with shifted headers still work.
    inline bool codeMenuLoaded()
    {
        if (!code_probe::hasCodeMenu())
        {
            return false;
        }
        u32 root = wordAt(reinterpret_cast<const void*>(kCodeMenuBase), kCodeMenuRootOffset);
        return (root & 3u) == 0u
               && (root - addrs::pplus::kCodeMenuRootMin) < (addrs::pplus::kCodeMenuRootMax - addrs::pplus::kCodeMenuRootMin);
    }

    // True while P+'s Code Menu is open (state 4 at 0x804E0034: game paused
    // via gfTaskScheduler+0xB, pads masked, Print Code Menu owns the frame).
    inline bool codeMenuOpen()
    {
        return codeMenuLoaded()
               && wordAt(reinterpret_cast<const void*>(kCodeMenuBase), kCodeMenuStateOffset) == kCodeMenuStateOpen;
    }
}
}
