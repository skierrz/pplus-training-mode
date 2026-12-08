#pragma once

#include <types.h>

class CoreApi;

namespace tm {
namespace hook {
    // A place in game code we patch, with the instruction words found there on
    // RSBE01 rev 2 + Project+ 3.2.1 (read from memory in the emulator).
    // expected[0] is the word at `address`, the rest follow it.
    struct Site {
        const char* name;
        u32 address;
        const u32* expected;
        u32 count;
    };

    // True if every expected word is in place; logs the first mismatch.
    bool matches(const Site& site);

    // Installs an inline hook using the stub's own fixed MEM1 trampoline pool:
    // `entry` runs, then the game continues after the site. Reuses the same
    // slot when a module reloads (zero Syringe heap leak), and forward-chains
    // behind another plugin's recognised Syriinge inline stub if one already
    // occupies `site.address`. Returns true if installed.
    bool installInline(CoreApi* api, const Site& site, void (*entry)());

    // True while the site still reaches our trampoline (directly or chained).
    bool stillInstalled(const Site& site);

#ifndef __MWERKS__
    // Resets the host test trampoline slot table between unit tests.
    void resetPool();
#endif
}
}
