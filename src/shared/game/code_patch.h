#pragma once

#include <OS/OSCache.h>
#include <types.h>

// Shared single-word PowerPC runtime instruction patch helper.
namespace tm {
namespace game {
    static inline void writeCode(u32 at, u32 word)
    {
        *reinterpret_cast<u32*>(at) = word;
        DCFlushRange(reinterpret_cast<void*>(at), 4);
        ICInvalidateRange(reinterpret_cast<void*>(at), 4);
    }
}
}
