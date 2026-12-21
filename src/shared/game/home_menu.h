#pragma once

#include <types.h>

#ifdef __MWERKS__
#include "shared/pplus_addrs.h"
#include "shared/game/mem.h"
#endif

// Guarded Brawl gfHomeMenu preload ban and idle eviction helpers.
// Prevents /system/homebutton/home_eng.pac (~1,090 KiB in Heaps::Network) from
// starving replay allocations when pausing/exiting Training/VS before a replay.
namespace tm {
namespace game {
    inline void banHomeMenu(bool ban)
    {
#ifdef __MWERKS__
        typedef int (*SetBanFn)(void*, u32, u32);
        void* menu = *reinterpret_cast<void* const*>(addrs::dol::kHomeMenuPtr);
        if (isRam(menu))
        {
            // Bit 6 is unused across main.dol/sora_scene/sora_melee and cleared on detach.
            reinterpret_cast<SetBanFn>(addrs::dol::kHomeMenuSetBan)(menu, ban ? 1u : 0u, 6u);
        }
#else
        (void)ban;
#endif
    }

    // Evicts an idle preloaded home_eng.pac only when loadState == 2 (fully
    // loaded) and HOME Menu is closed (+0xB4 == 0, (+0xB1 & 0x10) == 0,
    // +0x9C == 0), avoiding open-menu UAF and RSBE01's cancel quirk at 0x80037C3C.
    inline void evictIdleHomeMenu()
    {
#ifdef __MWERKS__
        void* hm = *reinterpret_cast<void* const*>(addrs::dol::kHomeMenuPtr);
        if (isRam(hm))
        {
            const u8* hb = reinterpret_cast<const u8*>(hm);
            u32 wB0 = *reinterpret_cast<const u32*>(hb + 0xB0u);
            u32 wB4 = *reinterpret_cast<const u32*>(hb + 0xB4u);
            u32 w9C = *reinterpret_cast<const u32*>(hb + 0x9Cu);
            if ((wB0 >> 28) == 2u && wB4 == 0u && (hb[0xB1u] & 0x10u) == 0u && w9C == 0u)
            {
                typedef bool (*UnloadFn)(void*);
                reinterpret_cast<UnloadFn>(addrs::dol::kHomeMenuUnload)(hm);
            }
        }
#endif
    }
}
}
