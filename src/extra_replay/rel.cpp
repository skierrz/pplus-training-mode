// Entry points of the replay-only extra_replay module, matching
// src/extra/rel.cpp (adapted from SyriingePluginTemplate, see THIRD_PARTY_NOTICES.md).

#include "extra_replay/module.h"

namespace tm {
namespace extra_replay {
    extern "C" {
    typedef void (*PFN_voidfunc)();
    __attribute__((section(".ctors"))) extern PFN_voidfunc _ctors[];
    __attribute__((section(".dtors"))) extern PFN_voidfunc _dtors[];

    const iface::ModuleInfo* _prolog();
    void _epilog();
    void _unresolved();
    }

    const iface::ModuleInfo* _prolog()
    {
        for (PFN_voidfunc* ctor = _ctors; *ctor; ctor++)
        {
            (*ctor)();
        }
        return &kModule;
    }

    void _epilog()
    {
        for (PFN_voidfunc* dtor = _dtors; *dtor; dtor++)
        {
            (*dtor)();
        }
    }

    void _unresolved()
    {
    }
}
}
