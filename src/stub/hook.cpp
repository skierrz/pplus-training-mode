// Inline hooks at fixed game addresses, backed by the stub's own fixed MEM1
// trampoline pool (zero Heaps::Syringe heap allocations and zero leak across
// sora_melee reloads), with forward-chaining behind an upstream Syriinge
// plugin hook when another plugin already hooked the site.
#include "stub/hook.h"

#ifdef __MWERKS__
#include <OS/OSInterrupt.h>
#endif
#include <string.h>
#include <sy_core.h>

#include "shared/game/code_probe.h"
#include "shared/log.h"
#include "stub/inline_stub.h"
#include "stub/ppc.h"

namespace tm {
#if defined(__MWERKS__) && defined(TM_MODULE_STUB)
namespace ppc {
#pragma dont_inline on
    void flushCode(void* at, u32 bytes)
    {
        DCFlushRange(at, bytes);
        ICInvalidateRange(at, bytes);
    }
#pragma dont_inline reset
}
#endif
namespace hook {
    enum {
        kMaxHooks = 11,     // 7 DOL hooks + 4 module hooks (reused across reloads)
        kTrampWords = 13,   // 52 bytes per trampoline
        kNop = 0x60000000u
    };

    // Words 1..11 of our 13-word inline trampoline: preserves r1+0x0C stmw
    // r3..r31 layout for all hook entries while saving LR inside our own
    // 0x90-byte frame (0x84(r1)) and restoring LR strictly before r0.
    static const u32 kTrampMid[11] = {
        0x9421FF70, // 1:  stwu r1, -0x90(r1)
        0x90010008, // 2:  stw  r0, 0x8(r1)
        0xBC61000C, // 3:  stmw r3, 0xC(r1)
        0x7C0802A6, // 4:  mflr r0
        0x90010084, // 5:  stw  r0, 0x84(r1)
        0,          // 6:  bl <entry> (patched per hook)
        0x80010084, // 7:  lwz  r0, 0x84(r1)  (restore LR first)
        0x7C0803A6, // 8:  mtlr r0
        0x80010008, // 9:  lwz  r0, 0x8(r1)   (restore r0 second)
        0xB861000C, // 10: lmw  r3, 0xC(r1)
        0x38210090  // 11: addi r1, r1, 0x90
    };

    struct SlotEntry {
        u32 site;      // hooked instruction address (0 if unused)
        u32 entry;     // hook entry function address (reused on module reload)
#ifndef __MWERKS__
        u32 chainedAt; // 0 for direct hook, or upstream tail-branch address
#endif
    };

    static SlotEntry s_slots[kMaxHooks];
    static u32 s_slotCount = 0;

#ifdef __MWERKS__
    // Resident in stub .bss inside MEM1 (Heaps::Syringe), always within
    // +-24 MiB of every DOL and module instruction address.
    static u32 s_pool[kMaxHooks][kTrampWords];
    static u32* slotWords(u32 idx) { return s_pool[idx]; }
#else
    // On host tests, place trampolines inside the mapped MEM1 test image so
    // +-32 MiB PPC branch offsets and [0x80000000, 0x81800000) checks agree
    // with the console.
    static const u32 kHostPoolBase = 0x81800000u - 0x38000u;
    static u32* slotWords(u32 idx)
    {
        return reinterpret_cast<u32*>(kHostPoolBase + idx * kTrampWords * sizeof(u32));
    }

    void resetPool()
    {
        s_slotCount = 0;
        memset(s_slots, 0, sizeof(s_slots));
    }
#endif

    static u32* words(u32 address) { return reinterpret_cast<u32*>(address); }

    // The stub the site branches to, or NULL if the site holds no `b` into MEM1.
    static u32* stubOf(const Site& site)
    {
        u32 target = game::code_probe::followC2(site.address);
        return game::code_probe::inMem1Code(target, 20u * 4u) ? words(target) : NULL;
    }

    static bool matchesFrom(const Site& site, u32 start)
    {
        for (u32 i = start; i < site.count; i++)
        {
            u32 found = words(site.address)[i];
            if (found != site.expected[i])
            {
                TM_STUB_LOG("hook %s: %08x=%08x != %08x\n", site.name, site.address + i * 4, found, site.expected[i]);
                return false;
            }
        }
        return true;
    }

#ifndef __MWERKS__
    bool matches(const Site& site)
    {
        return matchesFrom(site, 0u);
    }
#endif

    static int findSlot(u32 siteAddr, u32 entryAddr)
    {
        for (u32 i = 0; i < s_slotCount; i++)
        {
            if (s_slots[i].entry == entryAddr || s_slots[i].site == siteAddr)
            {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

#ifndef __MWERKS__
    static bool canReach(u32 from, u32 to)
    {
        return ppc::canBranch(from, to);
    }
#endif

    bool installInline(const Site& site, void (*entry)())
    {
        if (site.count == 0u || site.count > 0x1000u || entry == NULL
#ifdef __MWERKS__
            || !game::code_probe::inMem1Code(site.address, site.count * 4u)
#else
            || (site.address & 3u) != 0u
#endif
            || !matchesFrom(site, 1u))
        {
            return false;
        }
        u32 entryAddr = reinterpret_cast<u32>(entry);
        u32 word0 = *words(site.address);
        bool direct = (word0 == site.expected[0]);
        u32* upstream = NULL;
#ifndef __MWERKS__
        int upstreamTail = -1;
#endif

        if (!direct)
        {
            upstream = stubOf(site);
            if (upstream == NULL || upstream[0] != site.expected[0])
            {
                TM_STUB_LOG("hook %s: %08x=%08x != %08x\n", site.name, site.address, word0, site.expected[0]);
                return false;
            }
            inline_stub::Result r = inline_stub::checkAndFix(upstream, site.address);
            TM_STUB_LOG("hook %s: stub check: %s\n", site.name, inline_stub::describe(r));
#ifdef __MWERKS__
            if (r == inline_stub::kUnknown)
            {
                return false;
            }
#else
            upstreamTail = (r != inline_stub::kUnknown) ? inline_stub::tailBranchIndex(upstream, site.address) : -1;
            if (upstreamTail < 1)
            {
                return false;
            }
#endif
        }

        int existing = findSlot(site.address, entryAddr);
        int idx = existing >= 0 ? existing : (s_slotCount < kMaxHooks ? static_cast<int>(s_slotCount) : -1);
        if (idx < 0)
        {
            TM_STUB_LOG("hook %s: pool full (%u/%u)\n", site.name, s_slotCount, static_cast<u32>(kMaxHooks));
            return false;
        }
        u32* slot = slotWords(static_cast<u32>(idx));
        if (!direct && upstream == slot)
        {
            // Already installed directly at this site via this slot; do not self-chain.
            return true;
        }
        u32 slotAddr = reinterpret_cast<u32>(slot);
#ifdef __MWERKS__
        u32* patchPtr = direct ? words(site.address) : &upstream[12];
#else
        u32* patchPtr = direct ? words(site.address) : &upstream[upstreamTail];
#endif
        u32 patchAddr = reinterpret_cast<u32>(patchPtr);
#ifndef __MWERKS__
        if (!canReach(patchAddr, slotAddr)
            || !canReach(slotAddr + 24u, entryAddr)
            || !canReach(slotAddr + 48u, site.address + 4u))
        {
            return false;
        }
#endif
        if (existing < 0)
        {
            s_slotCount++;
        }

        // Write and flush our trampoline BEFORE patching the jump into it.
#ifdef __MWERKS__
        BOOL irq = OSDisableInterrupts();
#endif
        slot[0] = direct ? site.expected[0] : kNop;
        memcpy(&slot[1], kTrampMid, sizeof(kTrampMid));
        slot[6] = ppc::makeBranch(slotAddr + 24u, entryAddr, true);
        slot[12] = ppc::makeBranch(slotAddr + 48u, site.address + 4u, false);
        ppc::flushCode(slot, kTrampWords * sizeof(u32));

        s_slots[idx].site = site.address;
        s_slots[idx].entry = entryAddr;
#ifndef __MWERKS__
        s_slots[idx].chainedAt = direct ? 0u : patchAddr;
#endif

        *patchPtr = ppc::makeBranch(patchAddr, slotAddr, false);
#ifdef __MWERKS__
        ppc::flushCode(patchPtr, sizeof(u32));
#else
        ppc::flushCode(direct ? patchPtr : upstream,
                       direct ? sizeof(u32) : static_cast<u32>(upstreamTail + 1) * sizeof(u32));
#endif
#ifdef __MWERKS__
        OSRestoreInterrupts(irq);
#endif
        TM_STUB_LOG("hook %s: installed at %08x%s\n", site.name, site.address, direct ? "" : " (chained)");
        return true;
    }

#ifndef __MWERKS__
    bool stillInstalled(const Site& site)
    {
        const u32* target = stubOf(site);
        if (target == NULL)
        {
            return false;
        }
        u32 targetAddr = reinterpret_cast<u32>(target);
        for (u32 i = 0; i < s_slotCount; i++)
        {
            const SlotEntry& e = s_slots[i];
            if (e.site != site.address)
            {
                continue;
            }
            const u32* slot = slotWords(i);
            u32 slotAddr = reinterpret_cast<u32>(slot);
            if (slot[kTrampWords - 1] != ppc::makeBranch(slotAddr + 48u, site.address + 4u, false))
            {
                continue;
            }
            if (e.chainedAt == 0u)
            {
                return targetAddr == slotAddr && slot[0] == site.expected[0];
            }
            return e.chainedAt >= targetAddr && e.chainedAt < targetAddr + 0x40u
                   && *words(e.chainedAt) == ppc::makeBranch(e.chainedAt, slotAddr, false) && slot[0] == kNop;
        }
        return false;
    }
#endif
}
}
