// Checks the stubs sy_core writes for inline hooks, and repairs the r0/LR
// restore order of the 3.2.1 build's stubs.
#include "stub/inline_stub.h"

#ifdef __MWERKS__
#include <OS/OSInterrupt.h>
#endif

#include "shared/game/code_probe.h"
#include "shared/game/mem.h"
#include "shared/log.h"
#include "stub/ppc.h"

namespace tm {
namespace inline_stub {
    // Stub layout as observed in memory on 3.2.1 (sy_core's own hooks at
    // 0x80026DB4 and 0x800272E0 use it too). The hooked site branches to
    // word 0, which holds the instruction that was replaced:
    //   0  original instruction
    //   1  stwu r1,-0x90(r1)
    //   2  stw r0,0x8(r1)         saves r0
    //   3  stmw r3,0xC(r1)
    //   4  mflr r0
    //   5  stw r0,0x94(r1)        saves LR
    //   6  bl <hook>
    //   7  lwz r0,...  |
    //   8  mtlr r0      | restore; see below
    //   9  lwz r0,...  |
    //  10  lmw r3,0xC(r1)
    //  11  addi r1,r1,0x90
    //  12  b <site + 4>
    // Words 7 and 9 must load LR's slot (0x94) first and r0's (0x8) last;
    // the 3.2.1 build has them the other way round, so hooked code resumes
    // with r0 and LR exchanged. Swapping the two words repairs it.
    // Fault and repair are Brawl Online's finding (its PPOnline loader,
    // game-code/PPOnlineLoader/source/loader.cpp in its repository); only
    // the method is taken, the check and the fix are the mod's own.
    enum {
        kWords = 13,
        kMaxStructuralWords = 20,
        kLoadSavedR0 = 0x80010008, // lwz r0,0x8(r1)
        kLoadSavedLr = 0x80010094, // lwz r0,0x94(r1)
        kMtlrR0 = 0x7C0803A6
    };

    static const u32 kFixedWords[kWords] = {
        0,          // original instruction (per site)
        0x9421FF70, 0x90010008, 0xBC61000C, 0x7C0802A6, 0x90010094,
        0,          // bl <hook> (per hook)
        0,          // restore, checked separately
        kMtlrR0,    // mtlr r0
        0,          // restore, checked separately
        0xB861000C, 0x38210090,
        0           // b <site + 4> (per site)
    };

#ifndef __MWERKS__
    static inline bool readableStub(const u32* stub, u32 words)
    {
        (void)words;
        return stub != NULL;
    }

    // Structural recognition for future sy_core (> 0.6.0) inline stubs whose
    // stack size or save/restore layout differs from the 13-word 0.6.0 build.
    // Returns the index of the tail `b <site + 4>` instruction, or -1.
    // Compiled on host for unit/fuzz coverage; on Wii our own hooks use our
    // self-owned trampoline pool and upstream chaining only chains verified
    // sy_core 0.6.0 stubs.
    static int structuralTailIndex(const u32* stub, u32 site, u32 original)
    {
        if (!readableStub(stub, kMaxStructuralWords) || stub[0] != original)
        {
            return -1;
        }
        int frameBytes = 0;
        int blIdx = -1;
        int mtlrIdx = -1;
        int epilogueIdx = -1;
        for (int i = 1; i < kMaxStructuralWords; i++)
        {
            u32 w = stub[i];
            if (w == 0u)
            {
                return -1;
            }
            if (epilogueIdx >= 0)
            {
                return (ppc::isBranch(w) && ppc::branchTarget(reinterpret_cast<u32>(&stub[i]), w) == site + 4) ? i : -1;
            }
            if (frameBytes == 0 && (w & 0xFFFF0000u) == 0x94210000u)
            {
                s16 disp = static_cast<s16>(w & 0xFFFFu);
                if (disp <= -0x40)
                {
                    frameBytes = -static_cast<int>(disp);
                }
            }
            else if (frameBytes > 0 && blIdx < 0 && ppc::isBranchLink(w))
            {
                blIdx = i;
            }
            else if (blIdx >= 0 && mtlrIdx < 0 && w == kMtlrR0)
            {
                mtlrIdx = i;
            }
            else if (mtlrIdx >= 0 && (w & 0xFFFF0000u) == 0x38210000u)
            {
                s16 disp = static_cast<s16>(w & 0xFFFFu);
                if (static_cast<int>(disp) == frameBytes)
                {
                    epilogueIdx = i;
                }
            }
            else if (ppc::isBranch(w))
            {
                return -1;
            }
        }
        return -1;
    }
#endif

    static bool matchesExact060(const u32* stub, u32 site)
    {
#ifdef __MWERKS__
        if (!game::code_probe::inMem1Code(reinterpret_cast<u32>(stub), kWords * sizeof(u32)))
        {
            return false;
        }
        if (!ppc::isBranchLink(stub[6])
            || game::code_probe::followC2(reinterpret_cast<u32>(&stub[12])) != site + 4)
        {
            return false;
        }
#else
        if (!readableStub(stub, kWords))
        {
            return false;
        }
        if (!ppc::isBranchLink(stub[6]) || !ppc::isBranch(stub[12])
            || ppc::branchTarget(reinterpret_cast<u32>(&stub[12]), stub[12]) != site + 4)
        {
            return false;
        }
#endif
        for (int i = 1; i < kWords; i++)
        {
            if (kFixedWords[i] != 0 && stub[i] != kFixedWords[i])
            {
                return false;
            }
        }
        return true;
    }

    int tailBranchIndex(const u32* stub, u32 site)
    {
        if (matchesExact060(stub, site))
        {
            return kWords - 1;
        }
#ifndef __MWERKS__
        if (readableStub(stub, kWords))
        {
            return structuralTailIndex(stub, site, stub[0]);
        }
#endif
        return -1;
    }

    bool belongsTo(const u32* stub, u32 site, u32 original)
    {
#ifdef __MWERKS__
        return matchesExact060(stub, site) && stub[0] == original;
#else
        if (!readableStub(stub, kWords) || stub[0] != original)
        {
            return false;
        }
        return matchesExact060(stub, site) || structuralTailIndex(stub, site, original) >= 0;
#endif
    }

    Result checkAndFix(u32* stub, u32 site)
    {
        if (!matchesExact060(stub, site))
        {
#ifndef __MWERKS__
            if (!readableStub(stub, kWords))
            {
                return kUnknown;
            }
            return structuralTailIndex(stub, site, stub[0]) >= 0 ? kCorrect : kUnknown;
#else
            return kUnknown;
#endif
        }
        u32 w7 = stub[7];
        u32 w9 = stub[9];
        const u32 loadLr = kLoadSavedLr;
        const u32 loadR0 = kLoadSavedR0;
        if (w7 == loadLr && w9 == loadR0)
        {
            return kCorrect;
        }
        if (w7 != loadR0 || w9 != loadLr)
        {
            return kUnknown;
        }

        // Patch and flush atomically with IRQs disabled so runtime module-load
        // hooks match boot-time DOL installs.
#ifdef __MWERKS__
        BOOL irq = OSDisableInterrupts();
#endif
        stub[7] = loadLr;
        stub[9] = loadR0;
        ppc::flushCode(&stub[7], 3 * sizeof(u32));
#ifdef __MWERKS__
        OSRestoreInterrupts(irq);
#endif
#ifdef __MWERKS__
        return kFixed;
#else
        return (stub[7] == loadLr && stub[9] == loadR0) ? kFixed : kUnknown;
#endif
    }

    const char* describe(Result result)
    {
        switch (result)
        {
        case kCorrect:
            return "ok";
        case kFixed:
            return "fixed";
        default:
            return "unrecognised";
        }
    }
}
}
