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
        static u32 s_stageSite = 0u;
        static u32 s_stageOrig = 0u;
        static u32 s_stageData[5];
        static u32 s_stageTramp[17];

        static u32 s_updSite = 0u;
        static u32 s_updOrig = 0u;
        static void (*s_beforeUpdateGameFn)() = NULL;
        static u32 s_updTramp[11];

        static u32 s_afterSite = 0u;
        static u32 s_afterOrig = 0u;
        static void (*s_afterUpdateGameFn)() = NULL;
        static u32 s_afterTramp[9];

        static u32 s_lowSite = 0u;
        static u32 s_lowOrig = 0u;
        static void (*s_afterUpdateLowFn)() = NULL;
        static u32 s_lowTramp[9];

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
    }

    extern "C" void tmBrepInvokeBeforeUpdateGame()
    {
        void (*fn)() = s_beforeUpdateGameFn;
        if (fn != NULL)
        {
            fn();
        }
    }

    extern "C" void tmBrepInvokeAfterUpdateGame()
    {
        void (*fn)() = s_afterUpdateGameFn;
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
        void (*fn)() = s_afterUpdateLowFn;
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
    bool brepInstallStageCreateHook(u32 siteAddr, const u32 seeds[3])
    {
        brepRemoveStageCreateHook();
        if (seeds == NULL || siteAddr == 0u || (siteAddr & 3u) != 0u)
        {
            return false;
        }
#ifdef __MWERKS__
        if (!isRamSpan(siteAddr, 4u))
        {
            return false;
        }
        u32 orig = *reinterpret_cast<const u32*>(siteAddr);
        if (isPpcBranch(orig))
        {
            return false;
        }
        u32 trampAddr = reinterpret_cast<u32>(s_stageTramp);
        u32 bToTramp = 0u;
        u32 bBack = 0u;
        if (!encodeBranch(siteAddr, trampAddr, false, bToTramp)
            || !encodeBranch(trampAddr + 16u * 4u, siteAddr + 4u, false, bBack))
        {
            return false;
        }
        s_stageData[0] = 1u;
        s_stageData[1] = seeds[0];
        s_stageData[2] = seeds[1];
        s_stageData[3] = seeds[2];
        s_stageData[4] = 0u;

        u32 d = reinterpret_cast<u32>(s_stageData);
        u32 hi = (d >> 16) & 0xFFFFu;
        u32 lo = d & 0xFFFFu;
        const u32 kSeedBase = addrs::dol::kRngSeed & 0xFFFF0000u;
        s_stageTramp[0] = 0x3D600000u | hi; // lis r11, hi
        s_stageTramp[1] = 0x616B0000u | lo; // ori r11, r11, lo
        s_stageTramp[2] = ppcLwz(12u, 11u, 0);
        s_stageTramp[3] = 0x2C0C0000u; // cmpwi r12, 0
        s_stageTramp[4] = 0x4182002Cu; // beq +0x2C -> index 15 (orig)
        s_stageTramp[5] = 0x3D400000u | ((kSeedBase >> 16) & 0xFFFFu); // lis r10, kSeedBase@h
        s_stageTramp[6] = ppcLwz(12u, 11u, 4);
        s_stageTramp[7] = ppcStw(12u, 10u, static_cast<s32>(addrs::dol::kRngSeed - kSeedBase));
        s_stageTramp[8] = ppcLwz(12u, 11u, 8);
        s_stageTramp[9] = ppcStw(12u, 10u, static_cast<s32>(addrs::dol::kRngOtherSeed - kSeedBase));
        s_stageTramp[10] = ppcLwz(12u, 11u, 12);
        s_stageTramp[11] = ppcStw(12u, 10u, static_cast<s32>(addrs::dol::kLibcRandSeed - kSeedBase));
        s_stageTramp[12] = ppcLwz(12u, 11u, 16);
        s_stageTramp[13] = 0x398C0001u; // addi r12, r12, 1
        s_stageTramp[14] = ppcStw(12u, 11u, 16);
        s_stageTramp[15] = orig;
        s_stageTramp[16] = bBack;
        flushCodeRange(s_stageTramp, sizeof(s_stageTramp));
        s_stageSite = siteAddr;
        s_stageOrig = orig;
        writeSiteWord(siteAddr, bToTramp);
        return true;
#else
        (void)isPpcBranch;
        (void)encodeBranch;
        (void)writeSiteWord;
        return false;
#endif
    }

    void brepRemoveStageCreateHook()
    {
        s_stageData[0] = 0u;
        if (s_stageSite != 0u)
        {
            writeSiteWord(s_stageSite, s_stageOrig);
            s_stageSite = 0u;
            s_stageOrig = 0u;
        }
    }

    u32 brepStageCreateHits()
    {
        return s_stageData[4];
    }

    bool brepInstallUpdateGameHook(void (*beforeFn)(), void (*afterFn)(), void (*afterLowFn)())
    {
        brepRemoveUpdateGameHook();
        if (beforeFn == NULL)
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
        u32 trampAddr = reinterpret_cast<u32>(s_updTramp);
        u32 helperAddr = reinterpret_cast<u32>(&tmBrepInvokeBeforeUpdateGame);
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
            u32 afterTrampAddr = reinterpret_cast<u32>(s_afterTramp);
            u32 afterHelperAddr = reinterpret_cast<u32>(&tmBrepInvokeAfterUpdateGame);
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
            u32 lowTrampAddr = reinterpret_cast<u32>(s_lowTramp);
            u32 lowHelperAddr = reinterpret_cast<u32>(&tmBrepInvokeAfterUpdateLow);
            if (isPpcBranch(lowOrig) || !encodeBranch(lowSite, lowTrampAddr, false, bToLow)
                || !encodeBranch(lowTrampAddr + 3u * 4u, lowHelperAddr, true, blLow)
                || !encodeBranch(lowTrampAddr + 8u * 4u, lowSite + 4u, false, bLowBack))
            {
                return false;
            }
        }
        // Install post-ipSwitch pad-restore hook at 0x8004AB30 so Magus's P+ input
        // lag fix (HOOK @ 0x8002AD8C, which reads 0x805BAD00 directly inside
        // ipSwitch::update's 4-port getPad loop) still sees the injected .brep pads,
        // then releases IRQs (~15 us IRQ-off window).
        if (afterFn != NULL)
        {
            s_afterTramp[0] = 0x9421FFF0u; // stwu r1, -0x10(r1)
            s_afterTramp[1] = 0x7C0802A6u; // mflr r0
            s_afterTramp[2] = ppcStw(0u, 1u, 0x0C);
            s_afterTramp[3] = blAfter;
            s_afterTramp[4] = ppcLwz(0u, 1u, 0x0C);
            s_afterTramp[5] = 0x7C0803A6u; // mtlr r0
            s_afterTramp[6] = 0x38210010u; // addi r1, r1, 0x10
            s_afterTramp[7] = afterOrig;
            s_afterTramp[8] = bAfterBack;
            s_afterUpdateGameFn = afterFn;
            flushCodeRange(s_afterTramp, sizeof(s_afterTramp));
            s_afterSite = afterSite;
            s_afterOrig = afterOrig;
            writeSiteWord(afterSite, bToAfter);
        }
        // Install pad-thread post-updateLow hook at 0x8002BA84 (immediately after
        // gfPadSystem::updateLow and P+'s post-poll code) so async SI/BT polls
        // never clobber injected 0x805BAD00 pads before ButtonPresses.asm:308 reads
        // analog L/R and C-Stick during fighter updates.
        if (afterLowFn != NULL)
        {
            s_lowTramp[0] = 0x9421FFF0u; // stwu r1, -0x10(r1)
            s_lowTramp[1] = 0x7C0802A6u; // mflr r0
            s_lowTramp[2] = ppcStw(0u, 1u, 0x0C);
            s_lowTramp[3] = blLow;
            s_lowTramp[4] = ppcLwz(0u, 1u, 0x0C);
            s_lowTramp[5] = 0x7C0803A6u; // mtlr r0
            s_lowTramp[6] = 0x38210010u; // addi r1, r1, 0x10
            s_lowTramp[7] = lowOrig;
            s_lowTramp[8] = bLowBack;
            s_afterUpdateLowFn = afterLowFn;
            flushCodeRange(s_lowTramp, sizeof(s_lowTramp));
            s_lowSite = lowSite;
            s_lowOrig = lowOrig;
            writeSiteWord(lowSite, bToLow);
        }
        s_updTramp[0] = 0x9421FFE8u; // stwu r1, -0x18(r1)
        s_updTramp[1] = 0x7C0802A6u; // mflr r0
        s_updTramp[2] = ppcStw(0u, 1u, 0x10);
        s_updTramp[3] = ppcStw(3u, 1u, 0x0C);
        s_updTramp[4] = blHelper;
        s_updTramp[5] = ppcLwz(3u, 1u, 0x0C);
        s_updTramp[6] = ppcLwz(0u, 1u, 0x10);
        s_updTramp[7] = 0x7C0803A6u; // mtlr r0
        s_updTramp[8] = 0x38210018u; // addi r1, r1, 0x18
        s_updTramp[9] = orig;
        s_updTramp[10] = bBack;
        s_beforeUpdateGameFn = beforeFn;
        flushCodeRange(s_updTramp, sizeof(s_updTramp));
        s_updSite = siteAddr;
        s_updOrig = orig;
        writeSiteWord(siteAddr, bToTramp);
        return true;
#else
        s_beforeUpdateGameFn = beforeFn;
        s_afterUpdateGameFn = afterFn;
        s_afterUpdateLowFn = afterLowFn;
        return false;
#endif
    }

    void brepRemoveUpdateGameHook()
    {
        s_beforeUpdateGameFn = NULL;
        if (s_updSite != 0u)
        {
            writeSiteWord(s_updSite, s_updOrig);
            s_updSite = 0u;
            s_updOrig = 0u;
        }
        s_afterUpdateGameFn = NULL;
        if (s_afterSite != 0u)
        {
            writeSiteWord(s_afterSite, s_afterOrig);
            s_afterSite = 0u;
            s_afterOrig = 0u;
        }
#ifdef __MWERKS__
        int irq = OSDisableInterrupts();
#endif
        s_afterUpdateLowFn = NULL;
        if (s_lowSite != 0u)
        {
            writeSiteWord(s_lowSite, s_lowOrig);
            s_lowSite = 0u;
            s_lowOrig = 0u;
        }
#ifdef __MWERKS__
        OSRestoreInterrupts(irq);
#endif
    }

    void brepRemoveAllHooks()
    {
        brepRemoveUpdateGameHook();
        brepRemoveStageCreateHook();
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif
}
}
