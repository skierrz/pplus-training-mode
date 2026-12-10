#pragma once

#include <types.h>

#include "stub/hook.h"

class CoreApi;

// Inline hooks in REL modules that are not loaded yet when the plugin loads
// (sora_melee is linked right after Syriinge has loaded every plugin).
namespace tm {
namespace hook {
    // `offset` is from the start of the module's .text section.
    struct ModuleSite {
        const char* name;
        u32 moduleId;
        u32 offset;
        const u32* expected;
        u32 count;
    };

    struct ModuleHookDesc {
        const ModuleSite* site;
        void (*entry)();
    };

    // Subscribes `list[0..count)` to be inline-hooked whenever their target REL
    // loads. `list` must remain alive for the lifetime of the stub.
    void subscribeModuleHooks(CoreApi* api, const ModuleHookDesc* list, u32 count);
}
}
