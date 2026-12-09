#pragma once

#include <OS/OSCache.h>
#include <types.h>

// Helpers for reading and patching PowerPC instruction words.
namespace tm {
namespace ppc {
    // I-form branch: opcode 18, 24-bit signed word offset, AA (bit 1), LK (bit 0).
    inline bool isBranch(u32 word) { return (word & 0xFC000003) == 0x48000000; }
    inline bool isBranchLink(u32 word) { return (word & 0xFC000003) == 0x48000001; }

    // Destination of a relative `b`/`bl` stored at `at`.
    inline u32 branchTarget(u32 at, u32 word)
    {
        s32 offset = static_cast<s32>(word & 0x03FFFFFC);
        if (offset & 0x02000000)
        {
            offset -= 0x04000000;
        }
        return at + offset;
    }

    // True if a relative I-form `b`/`bl` at `from` can reach `to` (+-32 MiB, word-aligned).
    inline bool canBranch(u32 from, u32 to)
    {
        s32 delta = static_cast<s32>(to - from);
        return (delta & 3) == 0 && delta >= -0x02000000 && delta < 0x02000000;
    }

    // Encodes a relative I-form `b` (link=false) or `bl` (link=true) from `from` to `to`.
    inline u32 makeBranch(u32 from, u32 to, bool link)
    {
        return (link ? 0x48000001u : 0x48000000u) | ((to - from) & 0x03FFFFFCu);
    }

    // Makes patched code visible to instruction fetch.
#if defined(__MWERKS__) && defined(TM_MODULE_STUB)
    void flushCode(void* at, u32 bytes);
#else
    inline void flushCode(void* at, u32 bytes)
    {
        DCFlushRange(at, bytes);
        ICInvalidateRange(at, bytes);
    }
#endif
}
}
