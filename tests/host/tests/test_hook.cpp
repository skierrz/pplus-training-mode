// Self-owned MEM1 trampoline pool, cache maintenance, reload slot reuse, and
// upstream Syriinge inline-stub forward-chaining (src/stub/hook.cpp and
// src/stub/inline_stub.cpp).
#include <OS/OSCache.h>
#include <sy_core.h>

#include "host/fakes.h"
#include "host/mem.h"
#include "host/test.h"
#include "stub/hook.h"
#include "stub/ppc.h"

using namespace tm;

namespace {
    const u32 kSiteAddr = 0x8002A274u;
    const u32 kReloadSiteAddr = 0x80764E9Cu;
    const u32 kReloadSiteAddr2 = 0x8076529Cu;
    const u32 kUpstreamAddr = 0x81060F4Cu; // +0x0C mod 32, matching live sy_core allocations
    const u32 kEntryAddr = 0x817C0100u;
    const u32 kSiteWords[3] = {0x3B9F0644u, 0x3BBF0244u, 0x3B600000u};
    const u32 kStubBytes = 13u * sizeof(u32);

    u32 encodeBranch(u32 from, u32 to, bool link)
    {
        return (link ? 0x48000001u : 0x48000000u) | ((to - from) & 0x03FFFFFCu);
    }

    enum StubKind { kSwapped321, kCorrectOrder, kUnknownLayout };

    struct UnusedApi : CoreApi {
        int calls;
        UnusedApi() : calls(0) {}
        void syInlineHook(u32, const void*) { calls++; }
    };

    void seedSite(u32 addr = kSiteAddr)
    {
        hook::resetPool();
        for (u32 i = 0; i < 3; i++)
        {
            host::mem::setWord(addr + i * 4, kSiteWords[i]);
        }
    }

    // Mimics an upstream plugin that already installed a Syriinge 0.6.0 inline
    // hook at `address` before our plugin loaded.
    void installUpstreamSyCoreHook(u32 address, u32 stubAddr, StubKind kind)
    {
        u32* stub = reinterpret_cast<u32*>(stubAddr);
        stub[0] = host::mem::word(address);
        stub[1] = 0x9421FF70u; // stwu r1,-0x90(r1)
        stub[2] = 0x90010008u; // stw r0,0x8(r1)
        stub[3] = 0xBC61000Cu; // stmw r3,0xC(r1)
        stub[4] = 0x7C0802A6u; // mflr r0
        stub[5] = 0x90010094u; // stw r0,0x94(r1)
        stub[6] = encodeBranch(stubAddr + 6 * 4, 0x817C0040u, true);
        if (kind == kSwapped321)
        {
            stub[7] = 0x80010008u; // lwz r0,0x8(r1)  (swapped)
            stub[8] = 0x7C0803A6u; // mtlr r0
            stub[9] = 0x80010094u; // lwz r0,0x94(r1) (swapped)
        }
        else if (kind == kCorrectOrder)
        {
            stub[7] = 0x80010094u; // lwz r0,0x94(r1)
            stub[8] = 0x7C0803A6u; // mtlr r0
            stub[9] = 0x80010008u; // lwz r0,0x8(r1)
        }
        else
        {
            stub[7] = 0x60000000u; // nop (unrecognised)
            stub[8] = 0x7C0803A6u;
            stub[9] = 0x60000000u;
        }
        stub[10] = 0xB861000Cu; // lmw r3,0xC(r1)
        stub[11] = 0x38210090u; // addi r1,r1,0x90
        stub[12] = encodeBranch(stubAddr + 12 * 4, address + 4, false);
        host::mem::setWord(address, encodeBranch(address, stubAddr, false));
    }

    int findFlush(bool icache, u32 addr, u32 bytes, int afterIndex = -1)
    {
        const host::fakes::CacheOp* ops = host::fakes::cacheOps();
        int n = host::fakes::cacheOpCount();
        for (int i = afterIndex + 1; i < n; i++)
        {
            if (ops[i].icache == icache && ops[i].addr <= addr && ops[i].addr + ops[i].bytes >= addr + bytes)
            {
                return i;
            }
        }
        return -1;
    }

    bool flushedCode(u32 addr, u32 bytes)
    {
        int dc = findFlush(false, addr, bytes);
        return dc >= 0 && findFlush(true, addr, bytes, dc) > dc;
    }
}

TEST(hook, direct_install_writes_clean_trampoline_flushes_and_reuses_slot_on_reload)
{
    seedSite(kReloadSiteAddr);
    UnusedApi api;
    const hook::Site site1 = {"reload site", kReloadSiteAddr, kSiteWords, 3};

    CHECK(hook::installInline(site1, reinterpret_cast<void (*)()>(kEntryAddr)));
    CHECK_EQ(0, api.calls);
    CHECK(hook::stillInstalled(site1));

    u32 branchWord = host::mem::word(kReloadSiteAddr);
    REQUIRE(ppc::isBranch(branchWord));
    u32 trampAddr = ppc::branchTarget(kReloadSiteAddr, branchWord);
    // Clean self-owned trampoline: original word, stmw r3,0xC(r1), LR saved in our
    // own frame (0x84) and restored strictly before r0 (0x8), tail b site+4.
    CHECK_EQ(kSiteWords[0], host::mem::word(trampAddr + 0 * 4));
    CHECK_EQ(0xBC61000Cu, host::mem::word(trampAddr + 3 * 4));
    CHECK_EQ(0x90010084u, host::mem::word(trampAddr + 5 * 4));
    CHECK_EQ(0x80010084u, host::mem::word(trampAddr + 7 * 4));
    CHECK_EQ(0x7C0803A6u, host::mem::word(trampAddr + 8 * 4));
    CHECK_EQ(0x80010008u, host::mem::word(trampAddr + 9 * 4));
    CHECK_EQ(kReloadSiteAddr + 4u, ppc::branchTarget(trampAddr + 12 * 4, host::mem::word(trampAddr + 12 * 4)));
    CHECK(flushedCode(trampAddr, kStubBytes));
    CHECK(flushedCode(kReloadSiteAddr, sizeof(u32)));

    // Simulate sora_melee unloading and reloading at a different .text address:
    // the same entry reuses the exact same trampoline slot with zero pool growth.
    for (u32 i = 0; i < 3; i++)
    {
        host::mem::setWord(kReloadSiteAddr2 + i * 4, kSiteWords[i]);
    }
    const hook::Site site2 = {"reload site", kReloadSiteAddr2, kSiteWords, 3};
    CHECK(hook::installInline(site2, reinterpret_cast<void (*)()>(kEntryAddr)));
    CHECK(hook::stillInstalled(site2));
    u32 trampAddr2 = ppc::branchTarget(kReloadSiteAddr2, host::mem::word(kReloadSiteAddr2));
    CHECK_EQ(trampAddr, trampAddr2);
    CHECK_EQ(kReloadSiteAddr2 + 4u, ppc::branchTarget(trampAddr2 + 12 * 4, host::mem::word(trampAddr2 + 12 * 4)));
}

TEST(hook, forward_chains_behind_upstream_sycore_321_stub_and_repairs_lr_order)
{
    seedSite();
    installUpstreamSyCoreHook(kSiteAddr, kUpstreamAddr, kSwapped321);
    host::fakes::clearCacheOps();

    UnusedApi api;
    const hook::Site site = {"chained site", kSiteAddr, kSiteWords, 3};
    CHECK(hook::installInline(site, reinterpret_cast<void (*)()>(kEntryAddr)));
    CHECK_EQ(0, api.calls);
    CHECK(hook::stillInstalled(site));

    // Upstream 3.2.1 stub was repaired in place (LR before r0) and its tail now
    // jumps into our trampoline (whose word 0 is nop so origInsn runs once).
    CHECK_EQ(0x80010094u, host::mem::word(kUpstreamAddr + 7 * 4));
    CHECK_EQ(0x80010008u, host::mem::word(kUpstreamAddr + 9 * 4));
    u32 tailWord = host::mem::word(kUpstreamAddr + 12 * 4);
    REQUIRE(ppc::isBranch(tailWord));
    u32 ourTramp = ppc::branchTarget(kUpstreamAddr + 12 * 4, tailWord);
    CHECK_EQ(0x60000000u, host::mem::word(ourTramp));
    CHECK_EQ(kSiteAddr + 4u, ppc::branchTarget(ourTramp + 12 * 4, host::mem::word(ourTramp + 12 * 4)));
    CHECK(flushedCode(ourTramp, kStubBytes));
    CHECK(flushedCode(kUpstreamAddr, kStubBytes));
}

TEST(hook, refuses_unknown_upstream_stub_without_modifying_site_or_upstream)
{
    seedSite();
    installUpstreamSyCoreHook(kSiteAddr, kUpstreamAddr, kUnknownLayout);
    u32 savedSite = host::mem::word(kSiteAddr);
    u32 savedTail = host::mem::word(kUpstreamAddr + 12 * 4);
    host::fakes::clearCacheOps();

    UnusedApi api;
    const hook::Site site = {"unknown upstream", kSiteAddr, kSiteWords, 3};
    CHECK(!hook::installInline(site, reinterpret_cast<void (*)()>(kEntryAddr)));
    CHECK_EQ(0, api.calls);
    CHECK_EQ(savedSite, host::mem::word(kSiteAddr));
    CHECK_EQ(savedTail, host::mem::word(kUpstreamAddr + 12 * 4));
    CHECK(!hook::stillInstalled(site));
    CHECK_EQ(0, host::fakes::cacheOpCount());
}

TEST(hook, mismatched_site_does_not_patch_or_flush)
{
    seedSite();
    host::mem::setWord(kSiteAddr + 4, 0x60000000u);
    UnusedApi api;
    const hook::Site site = {"test site", kSiteAddr, kSiteWords, 3};

    CHECK(!hook::installInline(site, reinterpret_cast<void (*)()>(kEntryAddr)));
    CHECK_EQ(0, api.calls);
    CHECK_EQ(0, host::fakes::cacheOpCount());
    CHECK_EQ(kSiteWords[0], host::mem::word(kSiteAddr));
}

TEST(hook, pool_holds_all_11_stub_hooks_and_rejects_12th)
{
    hook::resetPool();
    UnusedApi api;
    // Stub installs 7 DOL hooks + 4 module hooks = 11 distinct trampoline slots.
    for (u32 i = 0; i < 11u; i++)
    {
        u32 addr = kSiteAddr + i * 0x20u;
        for (u32 w = 0; w < 3u; w++)
        {
            host::mem::setWord(addr + w * 4u, kSiteWords[w]);
        }
        const hook::Site site = {"slot test", addr, kSiteWords, 3};
        CHECK(hook::installInline(site, reinterpret_cast<void (*)()>(kEntryAddr + i * 0x10u)));
    }
    u32 extraAddr = kSiteAddr + 11u * 0x20u;
    for (u32 w = 0; w < 3u; w++)
    {
        host::mem::setWord(extraAddr + w * 4u, kSiteWords[w]);
    }
    const hook::Site overflowSite = {"overflow site", extraAddr, kSiteWords, 3};
    CHECK(!hook::installInline(overflowSite, reinterpret_cast<void (*)()>(kEntryAddr + 11u * 0x10u)));
}

TEST(hook, rejects_zero_or_oversized_site_word_count)
{
    seedSite();
    const hook::Site zeroSite = {"zero count", kSiteAddr, kSiteWords, 0};
    const hook::Site hugeSite = {"huge count", kSiteAddr, kSiteWords, 0x1001u};
    CHECK(!hook::installInline(zeroSite, reinterpret_cast<void (*)()>(kEntryAddr)));
    CHECK(!hook::installInline(hugeSite, reinterpret_cast<void (*)()>(kEntryAddr)));
    CHECK_EQ(0, host::fakes::cacheOpCount());
    CHECK_EQ(kSiteWords[0], host::mem::word(kSiteAddr));
}
