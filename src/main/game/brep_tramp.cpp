#include "main/game/brep_tramp.h"

#ifdef __MWERKS__
#include <OS/OSCache.h>
#include <OS/OSInterrupt.h>
#endif

namespace tm {
namespace game {
    namespace {
        static BrepMem1Block s_mem1;
    }

    extern "C" void tmBrepInvokeBeforeUpdateGame()
    {
        void (*fn)() = s_mem1.beforeUpdateGameFn;
        if (fn != NULL)
        {
            fn();
        }
    }

    extern "C" void tmBrepInvokeAfterUpdateGame()
    {
        void (*fn)() = s_mem1.afterUpdateGameFn;
        if (fn != NULL)
        {
            fn();
        }
    }

    extern "C" void tmBrepInvokeAfterUpdateLow()
    {
#ifdef __MWERKS__
        // Run load + callback atomically with IRQs disabled on single-core Broadway so
        // the PAD OSThread cannot be preempted inside TrainingModeExtraReplay.rel.
        int irq = OSDisableInterrupts();
#endif
        void (*fn)() = s_mem1.afterUpdateLowFn;
        if (fn != NULL)
        {
            fn();
        }
#ifdef __MWERKS__
        OSRestoreInterrupts(irq);
#endif
    }

#ifdef __MWERKS__
#pragma force_active on
#endif
    BrepMem1Block* brepMem1Block()
    {
        s_mem1.invokeBefore = &tmBrepInvokeBeforeUpdateGame;
        s_mem1.invokeAfter = &tmBrepInvokeAfterUpdateGame;
        s_mem1.invokeAfterLow = &tmBrepInvokeAfterUpdateLow;
        return &s_mem1;
    }

    void brepRemoveAllHooks()
    {
#ifdef __MWERKS__
        int irq = OSDisableInterrupts();
#endif
        s_mem1.stageData[0] = 0u;
        s_mem1.beforeUpdateGameFn = NULL;
        s_mem1.afterUpdateGameFn = NULL;
        s_mem1.afterUpdateLowFn = NULL;
        for (int i = 0; i < kBrepSlotCount; i++)
        {
            u32 site = s_mem1.slots[i].site;
            if (site != 0u)
            {
#ifdef __MWERKS__
                u32* p = reinterpret_cast<u32*>(site);
                *p = s_mem1.slots[i].orig;
                DCFlushRange(p, 4u);
                ICInvalidateRange(p, 4u);
#endif
                s_mem1.slots[i].site = 0u;
                s_mem1.slots[i].orig = 0u;
            }
        }
#ifdef __MWERKS__
        OSRestoreInterrupts(irq);
#endif
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif
}
}
