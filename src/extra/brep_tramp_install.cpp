#include "main/game/brep_tramp.h"

#ifdef __MWERKS__
#include <OS/OSCache.h>
#include <OS/OSInterrupt.h>
#endif

#include "shared/game/mem.h"
#include "shared/pplus_addrs.h"

namespace tm {
namespace game {
    namespace {
        static inline u32 ppcLwz(u32 rd, u32 ra, s32 disp)
        {
            return (32u << 26) | (rd << 21) | (ra << 16) | (static_cast<u32>(disp) & 0xFFFFu);
        }

        static inline u32 ppcStw(u32 rs, u32 ra, s32 disp)
        {
            return (36u << 26) | (rs << 21) | (ra << 16) | (static_cast<u32>(disp) & 0xFFFFu);
        }

        static bool isPpcBranch(u32 insn)
        {
            return (insn >> 26) == 18u;
        }

        static bool encodeBranch(u32 from, u32 to, bool link, u32& outInsn)
        {
            s32 delta = static_cast<s32>(to - from);
            if (delta < -0x02000000 || delta >= 0x02000000 || (delta & 3) != 0)
            {
                return false;
            }
            outInsn = 0x48000000u | (static_cast<u32>(delta) & 0x03FFFFFCu) | (link ? 1u : 0u);
            return true;
        }

        static void flushCodeRange(void* addr, u32 bytes)
        {
#ifdef __MWERKS__
            DCFlushRange(addr, bytes);
            ICInvalidateRange(addr, bytes);
#else
            (void)addr;
            (void)bytes;
#endif
        }

        static void writeSiteWord(u32 addr, u32 insn)
        {
#ifdef __MWERKS__
            int irq = OSDisableInterrupts();
            u32* p = reinterpret_cast<u32*>(addr);
            *p = insn;
            flushCodeRange(p, 4u);
            OSRestoreInterrupts(irq);
#else
            (void)addr;
            (void)insn;
#endif
        }

        static void restoreSlot(BrepHookSlot& slot)
        {
            if (slot.site != 0u)
            {
                writeSiteWord(slot.site, slot.orig);
                slot.site = 0u;
                slot.orig = 0u;
            }
        }
    }

    bool brepInstallStageCreateHook(u32 siteAddr, const u32 seeds[3])
    {
        brepRemoveStageCreateHook();
        if (seeds == NULL || siteAddr == 0u || (siteAddr & 3u) != 0u)
        {
            return false;
        }
        BrepMem1Block* b = brepMem1Block();
#ifdef __MWERKS__
        if (b == NULL || !isRamSpan(siteAddr, 4u))
        {
            return false;
        }
        u32 orig = *reinterpret_cast<const u32*>(siteAddr);
        if (isPpcBranch(orig))
        {
            return false;
        }
        u32 trampAddr = reinterpret_cast<u32>(b->stageTramp);
        u32 bToTramp = 0u;
        u32 bBack = 0u;
        if (!encodeBranch(siteAddr, trampAddr, false, bToTramp)
            || !encodeBranch(trampAddr + 16u * 4u, siteAddr + 4u, false, bBack))
        {
            return false;
        }
        b->stageData[0] = 1u;
        b->stageData[1] = seeds[0];
        b->stageData[2] = seeds[1];
        b->stageData[3] = seeds[2];
        b->stageData[4] = 0u;

        u32 d = reinterpret_cast<u32>(b->stageData);
        u32 hi = (d >> 16) & 0xFFFFu;
        u32 lo = d & 0xFFFFu;
        const u32 kSeedBase = addrs::dol::kRngSeed & 0xFFFF0000u;
        b->stageTramp[0] = 0x3D600000u | hi; // lis r11, hi
        b->stageTramp[1] = 0x616B0000u | lo; // ori r11, r11, lo
        b->stageTramp[2] = ppcLwz(12u, 11u, 0);
        b->stageTramp[3] = 0x2C0C0000u; // cmpwi r12, 0
        b->stageTramp[4] = 0x4182002Cu; // beq +0x2C -> index 15 (orig)
        b->stageTramp[5] = 0x3D400000u | ((kSeedBase >> 16) & 0xFFFFu); // lis r10, kSeedBase@h
        b->stageTramp[6] = ppcLwz(12u, 11u, 4);
        b->stageTramp[7] = ppcStw(12u, 10u, static_cast<s32>(addrs::dol::kRngSeed - kSeedBase));
        b->stageTramp[8] = ppcLwz(12u, 11u, 8);
        b->stageTramp[9] = ppcStw(12u, 10u, static_cast<s32>(addrs::dol::kRngOtherSeed - kSeedBase));
        b->stageTramp[10] = ppcLwz(12u, 11u, 12);
        b->stageTramp[11] = ppcStw(12u, 10u, static_cast<s32>(addrs::dol::kLibcRandSeed - kSeedBase));
        b->stageTramp[12] = ppcLwz(12u, 11u, 16);
        b->stageTramp[13] = 0x398C0001u; // addi r12, r12, 1
        b->stageTramp[14] = ppcStw(12u, 11u, 16);
        b->stageTramp[15] = orig;
        b->stageTramp[16] = bBack;
        flushCodeRange(b->stageTramp, sizeof(b->stageTramp));
        b->slots[kBrepSlotStage].site = siteAddr;
        b->slots[kBrepSlotStage].orig = orig;
        writeSiteWord(siteAddr, bToTramp);
        return true;
#else
        (void)b;
        (void)isPpcBranch;
        (void)encodeBranch;
        (void)writeSiteWord;
        return false;
#endif
    }

    void brepRemoveStageCreateHook()
    {
        BrepMem1Block* b = brepMem1Block();
        if (b == NULL)
        {
            return;
        }
        b->stageData[0] = 0u;
        restoreSlot(b->slots[kBrepSlotStage]);
    }

    u32 brepStageCreateHits()
    {
        BrepMem1Block* b = brepMem1Block();
        return b != NULL ? b->stageData[4] : 0u;
    }

    bool brepInstallUpdateGameHook(void (*beforeFn)(), void (*afterFn)(), void (*afterLowFn)())
    {
        brepRemoveUpdateGameHook();
        if (beforeFn == NULL)
        {
            return false;
        }
        BrepMem1Block* b = brepMem1Block();
        if (b == NULL)
        {
            return false;
        }
#ifdef __MWERKS__
        u32 siteAddr = addrs::dol::kPadUpdateGameEntry;
        u32 orig = *reinterpret_cast<const u32*>(siteAddr);
        if (isPpcBranch(orig))
        {
            return false;
        }
        u32 trampAddr = reinterpret_cast<u32>(b->updTramp);
        u32 helperAddr = reinterpret_cast<u32>(b->invokeBefore);
        u32 bToTramp = 0u;
        u32 blHelper = 0u;
        u32 bBack = 0u;
        if (!encodeBranch(siteAddr, trampAddr, false, bToTramp)
            || !encodeBranch(trampAddr + 4u * 4u, helperAddr, true, blHelper)
            || !encodeBranch(trampAddr + 10u * 4u, siteAddr + 4u, false, bBack))
        {
            return false;
        }
        // Validate optional post-ipSwitch (0x8004AB30) and post-updateLow (0x8002BA84)
        // sites before patching any DOL instruction so failure leaves zero partial hooks.
        u32 afterSite = 0u, afterOrig = 0u, bToAfter = 0u, blAfter = 0u, bAfterBack = 0u;
        if (afterFn != NULL)
        {
            afterSite = addrs::dol::kIpSwitchAfterPads;
            afterOrig = *reinterpret_cast<const u32*>(afterSite);
            u32 afterTrampAddr = reinterpret_cast<u32>(b->afterTramp);
            u32 afterHelperAddr = reinterpret_cast<u32>(b->invokeAfter);
            if (isPpcBranch(afterOrig) || !encodeBranch(afterSite, afterTrampAddr, false, bToAfter)
                || !encodeBranch(afterTrampAddr + 3u * 4u, afterHelperAddr, true, blAfter)
                || !encodeBranch(afterTrampAddr + 8u * 4u, afterSite + 4u, false, bAfterBack))
            {
                return false;
            }
        }
        u32 lowSite = 0u, lowOrig = 0u, bToLow = 0u, blLow = 0u, bLowBack = 0u;
        if (afterLowFn != NULL)
        {
            lowSite = addrs::dol::kPadUpdateLowEndSite;
            lowOrig = *reinterpret_cast<const u32*>(lowSite);
            u32 lowTrampAddr = reinterpret_cast<u32>(b->lowTramp);
            u32 lowHelperAddr = reinterpret_cast<u32>(b->invokeAfterLow);
            if (isPpcBranch(lowOrig) || !encodeBranch(lowSite, lowTrampAddr, false, bToLow)
                || !encodeBranch(lowTrampAddr + 3u * 4u, lowHelperAddr, true, blLow)
                || !encodeBranch(lowTrampAddr + 8u * 4u, lowSite + 4u, false, bLowBack))
            {
                return false;
            }
        }
        if (afterFn != NULL)
        {
            b->afterTramp[0] = 0x9421FFF0u; // stwu r1, -0x10(r1)
            b->afterTramp[1] = 0x7C0802A6u; // mflr r0
            b->afterTramp[2] = ppcStw(0u, 1u, 0x0C);
            b->afterTramp[3] = blAfter;
            b->afterTramp[4] = ppcLwz(0u, 1u, 0x0C);
            b->afterTramp[5] = 0x7C0803A6u; // mtlr r0
            b->afterTramp[6] = 0x38210010u; // addi r1, r1, 0x10
            b->afterTramp[7] = afterOrig;
            b->afterTramp[8] = bAfterBack;
            b->afterUpdateGameFn = afterFn;
            flushCodeRange(b->afterTramp, sizeof(b->afterTramp));
            b->slots[kBrepSlotAfter].site = afterSite;
            b->slots[kBrepSlotAfter].orig = afterOrig;
            writeSiteWord(afterSite, bToAfter);
        }
        if (afterLowFn != NULL)
        {
            b->lowTramp[0] = 0x9421FFF0u; // stwu r1, -0x10(r1)
            b->lowTramp[1] = 0x7C0802A6u; // mflr r0
            b->lowTramp[2] = ppcStw(0u, 1u, 0x0C);
            b->lowTramp[3] = blLow;
            b->lowTramp[4] = ppcLwz(0u, 1u, 0x0C);
            b->lowTramp[5] = 0x7C0803A6u; // mtlr r0
            b->lowTramp[6] = 0x38210010u; // addi r1, r1, 0x10
            b->lowTramp[7] = lowOrig;
            b->lowTramp[8] = bLowBack;
            b->afterUpdateLowFn = afterLowFn;
            flushCodeRange(b->lowTramp, sizeof(b->lowTramp));
            b->slots[kBrepSlotLow].site = lowSite;
            b->slots[kBrepSlotLow].orig = lowOrig;
            writeSiteWord(lowSite, bToLow);
        }
        b->updTramp[0] = 0x9421FFE8u; // stwu r1, -0x18(r1)
        b->updTramp[1] = 0x7C0802A6u; // mflr r0
        b->updTramp[2] = ppcStw(0u, 1u, 0x10);
        b->updTramp[3] = ppcStw(3u, 1u, 0x0C);
        b->updTramp[4] = blHelper;
        b->updTramp[5] = ppcLwz(3u, 1u, 0x0C);
        b->updTramp[6] = ppcLwz(0u, 1u, 0x10);
        b->updTramp[7] = 0x7C0803A6u; // mtlr r0
        b->updTramp[8] = 0x38210018u; // addi r1, r1, 0x18
        b->updTramp[9] = orig;
        b->updTramp[10] = bBack;
        b->beforeUpdateGameFn = beforeFn;
        flushCodeRange(b->updTramp, sizeof(b->updTramp));
        b->slots[kBrepSlotUpd].site = siteAddr;
        b->slots[kBrepSlotUpd].orig = orig;
        writeSiteWord(siteAddr, bToTramp);
        return true;
#else
        b->beforeUpdateGameFn = beforeFn;
        b->afterUpdateGameFn = afterFn;
        b->afterUpdateLowFn = afterLowFn;
        return false;
#endif
    }

    void brepRemoveUpdateGameHook()
    {
        BrepMem1Block* b = brepMem1Block();
        if (b == NULL)
        {
            return;
        }
        b->beforeUpdateGameFn = NULL;
        restoreSlot(b->slots[kBrepSlotUpd]);
        b->afterUpdateGameFn = NULL;
        restoreSlot(b->slots[kBrepSlotAfter]);
#ifdef __MWERKS__
        int irq = OSDisableInterrupts();
#endif
        b->afterUpdateLowFn = NULL;
        restoreSlot(b->slots[kBrepSlotLow]);
#ifdef __MWERKS__
        OSRestoreInterrupts(irq);
#endif
    }
}
}
