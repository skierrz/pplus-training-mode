#pragma once

#include <sr/sr_common.h>
#include <types.h>

class gfScene;

namespace tm {
namespace policy {
    enum { kMaxPlacements = 3 };

    // Which module kind to load, and into which heap.
    struct Placement {
        u32 kind; // iface::kKind*
        Heaps::HeapType heap;
        // Load only if the heap holds no block (the game's own use of it
        // would collide with ours).
        bool onlyIfEmpty;
        // Optional fallback heap tried if `heap` is occupied or too small
        // (e.g., extra falling back from PokemonResource to AssistFigureResource).
        bool hasFallback;
        Heaps::HeapType fallbackHeap;
        bool fallbackOnlyIfEmpty;
    };

    // True when P+ Netplay GCT/vsync markers are active (0x80550000 "NET*"
    // or 0x80023B88 == nop). Used to keep Netplay at zero patched instructions.
    bool isNetplay();

    // Asked just before `scene` starts. Fills `out` with the modules to load
    // for it, in load order, and returns how many. A module after the first
    // may be linked against the ones before it, so the loader stops at the
    // first that does not load, and unloads them in reverse order when the
    // scene exits.
    u32 forSceneStart(const gfScene* scene, Placement out[kMaxPlacements]);
}
}
