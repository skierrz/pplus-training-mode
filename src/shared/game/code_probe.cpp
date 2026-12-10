#include "shared/game/code_probe.h"
#include "shared/game/mem.h"

namespace tm {
namespace game {
namespace code_probe {
#if defined(__MWERKS__) && defined(TM_MODULE_STUB)
    bool inMem1Code(u32 addr, u32 bytes)
    {
        u32 off = addr - kMem1CodeStart;
        return (addr & 3u) == 0u && bytes <= (kMem1CodeEnd - kMem1CodeStart)
               && off <= (kMem1CodeEnd - kMem1CodeStart) - bytes;
    }
#endif

#if !defined(__MWERKS__) || !defined(TM_MODULE_STUB)
    static bool inAnyCode(u32 addr, u32 bytes)
    {
        return (addr & 3u) == 0u && validDataRam(addr, bytes);
    }

#if defined(TM_MODULE_MAIN) && defined(__MWERKS__)
#pragma force_active on
#endif
    u32 moduleSectionBase(u32 moduleId, u32 sectionIdx, u32 fallback)
    {
        u32 cur = readWord(addrs::os::kModuleHead);
        for (u32 steps = 0u; steps < 64u && inAnyCode(cur, 0x20u); steps++)
        {
            if (readWord(cur) == moduleId)
            {
                u32 numSec = readWord(cur + 0xCu);
                u32 secOff = readWord(cur + 0x10u);
                if (sectionIdx < numSec && inAnyCode(secOff, (sectionIdx + 1u) * 8u))
                {
                    u32 secAddr = readWord(secOff + sectionIdx * 8u) & ~1u;
                    if (inAnyCode(secAddr, 4u))
                    {
                        return secAddr;
                    }
                }
                break;
            }
            u32 next = readWord(cur + 0x4u);
            if (next == 0u || next == cur)
            {
                break;
            }
            cur = next;
        }
        return fallback;
    }

    u32 relSectionAddr(u32 moduleId, u32 sectionIdx, u32 defaultBase, u32 defaultAddr)
    {
        if (defaultAddr < defaultBase)
        {
            return 0u;
        }
        u32 delta = defaultAddr - defaultBase;
        u32 base = moduleSectionBase(moduleId, sectionIdx, defaultBase);
        return base <= 0xFFFFFFFFu - delta ? base + delta : 0u;
    }

    u32 moduleTextBase(u32 moduleId, u32 fallback)
    {
        return moduleSectionBase(moduleId, 1u, fallback);
    }

    u32 relAddr(u32 moduleId, u32 defaultBase, u32 defaultAddr)
    {
        return relSectionAddr(moduleId, 1u, defaultBase, defaultAddr);
    }
#if defined(TM_MODULE_MAIN) && defined(__MWERKS__)
#pragma force_active reset
#endif
#endif

#if defined(TM_MODULE_MAIN) && defined(__MWERKS__)
#pragma force_active on
#endif
    u32 followC2(u32 site)
    {
        if (!inMem1Code(site, 4u))
        {
            return 0u;
        }
        u32 insn = readWord(site);
        if ((insn & 0xFC000003u) != 0x48000000u)
        {
            return 0u;
        }
        u32 off = insn & 0x03FFFFFCu;
        if ((off & 0x02000000u) != 0u)
        {
            off |= 0xFC000000u;
        }
        u32 target = site + off;
        return inMem1Code(target, 4u) ? target : 0u;
    }
#if defined(TM_MODULE_MAIN) && defined(__MWERKS__)
#pragma force_active reset
#endif

#if !defined(__MWERKS__) || !defined(TM_MODULE_STUB)
    static bool matchWordsHi16Mask(u32 addr, const u32* pattern, u32 hi16Bits, u32 count)
    {
        if (count == 0u || count > 16u || !inMem1Code(addr, count * 4u))
        {
            return false;
        }
        for (u32 i = 0u; i < count; i++)
        {
            u32 mask = ((hi16Bits >> i) & 1u) != 0u ? 0xFFFF0000u : 0xFFFFFFFFu;
            if ((readWord(addr + i * 4u) & mask) != (pattern[i] & mask))
            {
                return false;
            }
        }
        return true;
    }

#if defined(TM_MODULE_MAIN) && defined(__MWERKS__)
#pragma force_active on
#endif
    bool matchWords(u32 addr, const u32* expected, u32 count)
    {
        return matchWordsHi16Mask(addr, expected, 0u, count);
    }
#if defined(TM_MODULE_MAIN) && defined(__MWERKS__)
#pragma force_active reset
#endif
#endif

#if !defined(__MWERKS__)
    bool matchWordsMasked(u32 addr, const u32* pattern, const u32* mask, u32 count)
    {
        if (count == 0u || count > 16u || !inMem1Code(addr, count * 4u))
        {
            return false;
        }
        for (u32 i = 0u; i < count; i++)
        {
            if ((readWord(addr + i * 4u) & mask[i]) != (pattern[i] & mask[i]))
            {
                return false;
            }
        }
        return true;
    }

    bool matchC2List(const C2Sig4* list, u32 count)
    {
        for (u32 i = 0u; i < count; i++)
        {
            if (!matchC2(list[i].site, list[i].w, 4u))
            {
                return false;
            }
        }
        return true;
    }
#endif

#if !defined(__MWERKS__) || !defined(TM_MODULE_STUB)
#if defined(__MWERKS__)
#pragma dont_inline on
#if defined(TM_MODULE_MAIN)
#pragma force_active on
#endif
#endif
    bool matchC2(u32 site, const u32* expectedBody, u32 count)
    {
        u32 target = followC2(site);
        return target != 0u && matchWordsHi16Mask(target, expectedBody, 0u, count);
    }
#if defined(__MWERKS__)
#if defined(TM_MODULE_MAIN)
#pragma force_active reset
#endif
#pragma dont_inline reset
#endif
#endif

#if !defined(__MWERKS__) || !defined(TM_MODULE_STUB)
    bool decodeLisLow16(u32 hiInsn, u32 loInsn, u32& outAddr)
    {
        if ((hiInsn & 0xFC1F0000u) != 0x3C000000u)
        {
            return false;
        }
        u32 reg = (hiInsn >> 21) & 31u;
        u32 hi = (hiInsn & 0xFFFFu) << 16;
        u32 op = loInsn >> 26;
        u32 loImm = loInsn & 0xFFFFu;
        if (op == 24u)
        {
            if (((loInsn >> 21) & 31u) != reg)
            {
                return false;
            }
            outAddr = hi | loImm;
            return true;
        }
        if (op == 14u || op == 32u || op == 34u || op == 36u || op == 38u || op == 40u || op == 44u)
        {
            if (((loInsn >> 16) & 31u) != reg)
            {
                return false;
            }
            u32 loExt = (loImm & 0x8000u) != 0u ? (loImm | 0xFFFF0000u) : loImm;
            outAddr = hi + loExt;
            return true;
        }
        return false;
    }

    bool decodeLisHi16(u32 hiInsn, u32& outAddr)
    {
        if ((hiInsn & 0xFC1F0000u) != 0x3C000000u)
        {
            return false;
        }
        outAddr = (hiInsn & 0xFFFFu) << 16;
        return true;
    }

    bool validDataRam(u32 addr, u32 bytes)
    {
        return game::isRamSpan(addr, bytes);
    }

    // Shared C2-hook + masked-pattern + lis/lo16 operand extractor.
    static u32 resolveC2Lis(u32 site, const u32* pat, u32 hi16Bits, u32 count, u32 lisByteOff, bool allowHiOnly)
    {
        u32 target = followC2(site);
        if (target == 0u || !matchWordsHi16Mask(target, pat, hi16Bits, count))
        {
            return 0u;
        }
        u32 addr = 0u;
        if (decodeLisLow16(readWord(target + lisByteOff), readWord(target + lisByteOff + 4u), addr))
        {
            return addr;
        }
        if (allowHiOnly && decodeLisHi16(readWord(target + lisByteOff), addr))
        {
            return addr;
        }
        return 0u;
    }
#endif

#if defined(__MWERKS__) && defined(TM_MODULE_STUB)
    struct StubC2Sig {
        u32 site;
        u32 w[4];
    };
    static const StubC2Sig kStubC2[5] = {
        {addrs::pplus::kMultiGctHook, {0x9421FF10u, 0x90610008u, 0x9081000Cu, 0x90A10010u}},
        {addrs::pplus::kCodeMenuHook, {0x9421FF00u, 0x9001007Cu, 0x7C0902A6u, 0x90010080u}},
        {addrs::pplus::kFpcSdReadLenHook, {0x80180008u, 0x2C000000u, 0x41820008u, 0x7C1E0378u}},
        {addrs::pplus::kFpcSdReadDstHook, {0x2C030000u, 0x4082000Cu, 0x8078000Cu, 0x48000014u}},
        {addrs::pplus::kReplaysHook, {0x38600000u, 0x3D80805Cu, 0x906C8A08u, 0x7C030378u}},
    };
#pragma dont_inline on
    static bool matchStubC2(int idx)
    {
        const StubC2Sig& sig = kStubC2[idx];
        u32 target = followC2(sig.site);
        if (!inMem1Code(target, 16u))
        {
            return false;
        }
        const u32* words = reinterpret_cast<const u32*>(target);
        for (u32 i = 0u; i < 4u; i++)
        {
            if (words[i] != sig.w[i])
            {
                return false;
            }
        }
        return true;
    }
#pragma dont_inline reset
    bool hasMultiGct() { return matchStubC2(0); }
    bool hasCodeMenu() { return matchStubC2(1); }
    bool hasFpcSdReadHooks() { return matchStubC2(2) && matchStubC2(3); }
    bool hasReplaysHook() { return matchStubC2(4); }
#else
#if !defined(__MWERKS__) || defined(TM_MODULE_STUB)
    bool hasMultiGct()
    {
        static const u32 kBody[4] = {0x9421FF10u, 0x90610008u, 0x9081000Cu, 0x90A10010u};
        return matchC2(addrs::pplus::kMultiGctHook, kBody, 4u);
    }
#endif

#if !defined(__MWERKS__) || !defined(TM_MODULE_MENU)
#if defined(TM_MODULE_MAIN) && defined(__MWERKS__)
#pragma force_active on
#endif
    bool hasCodeMenu()
    {
        static const u32 kBody[4] = {0x9421FF00u, 0x9001007Cu, 0x7C0902A6u, 0x90010080u};
        return matchC2(addrs::pplus::kCodeMenuHook, kBody, 4u);
    }
#if defined(TM_MODULE_MAIN) && defined(__MWERKS__)
#pragma force_active reset
#endif
#endif

#if defined(TM_MODULE_MAIN) && defined(__MWERKS__)
#pragma force_active on
#endif
    bool hasFpcSdReadHooks()
    {
        static const u32 kLenBody[4] = {0x80180008u, 0x2C000000u, 0x41820008u, 0x7C1E0378u};
        static const u32 kDstBody[4] = {0x2C030000u, 0x4082000Cu, 0x8078000Cu, 0x48000014u};
        return matchC2(addrs::pplus::kFpcSdReadLenHook, kLenBody, 4u)
               && matchC2(addrs::pplus::kFpcSdReadDstHook, kDstBody, 4u);
    }

    bool hasReplaysHook()
    {
        static const u32 kRepBody[4] = {0x38600000u, 0x3D80805Cu, 0x906C8A08u, 0x7C030378u};
        return matchC2(addrs::pplus::kReplaysHook, kRepBody, 4u);
    }
#if defined(TM_MODULE_MAIN) && defined(__MWERKS__)
#pragma force_active reset
#endif
#endif

#if !defined(__MWERKS__) || defined(TM_MODULE_MAIN)
#if defined(TM_MODULE_MAIN) && defined(__MWERKS__)
#pragma force_active on
#endif
    u32 resolve50ccStockHandle()
    {
        static const u32 kPat[3] = {0x3C600000u, 0x80630000u, 0x8063000Cu};
        u32 addr = resolveC2Lis(addrs::pplus::kStock50ccHook, kPat, 0x3u, 3u, 0u, false);
        return ((addr & 3u) == 0u && validDataRam(addr, 4u)) ? addr : 0u;
    }

    u32 resolveMatchedAltStage()
    {
        static const u32 kHookBody[4] = {0x807F0040u, 0xA063001Au, 0x2C03003Du, 0x41820014u};
        static const u32 kRgPat[4] = {0x3D800000u, 0x618C0000u, 0xA06C0014u, 0x70630004u};
        u32 hookSite = relAddr(27u, addrs::rel::kSoraMeleeText, addrs::pplus::kStageFilesHook);
        u32 rgSite = relAddr(27u, addrs::rel::kSoraMeleeText, addrs::pplus::kStageFilesReadyGoPatch);
        if (!matchC2(hookSite, kHookBody, 4u) || !matchWordsHi16Mask(rgSite, kRgPat, 0x3u, 4u))
        {
            return 0u;
        }
        u32 blockBase = 0u;
        if (!decodeLisLow16(readWord(rgSite), readWord(rgSite + 4u), blockBase) || blockBase < 0x80000046u)
        {
            return 0u;
        }
        u32 matchedAddr = blockBase - 0x46u;
        return ((matchedAddr & 1u) == 0u && validDataRam(matchedAddr, 2u)) ? matchedAddr : 0u;
    }
#if defined(TM_MODULE_MAIN) && defined(__MWERKS__)
#pragma force_active reset
#endif

#if defined(TM_MODULE_MAIN) && defined(__MWERKS__)
#pragma force_active on
#endif
    bool hasFpcRsbe()
    {
        static const u32 kFpcBody[4] = {0x2C030001u, 0x408200E8u, 0x9421FF00u, 0x7C0802A6u};
        static const u32 kRsbeBody[4] = {0x38C00200u, 0x9421FF80u, 0xBC610008u, 0x3C60805Au};
        return matchC2(addrs::pplus::kFpcHook, kFpcBody, 4u)
               && matchC2(addrs::pplus::kRsbeHook, kRsbeBody, 4u);
    }

    u32 resolveHoldStartScratch()
    {
        static const u32 kPat[4] = {0x3D600000u, 0x616B0000u, 0x818B0004u, 0x2C0C0002u};
        u32 addr = resolveC2Lis(addrs::pplus::kHoldStartHook, kPat, 0x3u, 4u, 0u, false);
        return ((addr & 3u) == 0u && validDataRam(addr, 0x20u)) ? addr : 0u;
    }

    u32 resolveTrissCodeWord()
    {
        static const u32 kPat[4] = {0x900104F8u, 0x3F600000u, 0x909B0000u, 0x7CBB2B78u};
        static const u32 kSkip[1] = {0x48000008u};
        u32 hookSite = relAddr(27u, addrs::rel::kSoraMeleeText, addrs::pplus::kTrissHook);
        u32 skipSite = relAddr(27u, addrs::rel::kSoraMeleeText, addrs::pplus::kTrissSkipBranch);
        if (!matchWordsHi16Mask(skipSite, kSkip, 0u, 1u))
        {
            return 0u;
        }
        u32 addr = resolveC2Lis(hookSite, kPat, 0x6u, 4u, 4u, false);
        return ((addr & 3u) == 0u && inMem1Code(addr, 4u)) ? addr : 0u;
    }

    u32 resolveLaRegion()
    {
        static const u32 kAllocPat[5] = {0x2C1A2329u, 0x40A200A8u, 0x7D9E6378u, 0x3D800000u, 0x618C0000u};
        static const u32 kAccBody[4] = {0x819E0060u, 0x818C0070u, 0x818C0020u, 0x818C000Cu};
        u32 accSite = relAddr(27u, addrs::rel::kSoraMeleeText, addrs::pplus::kAisAccessorHook);
        if (!matchC2(accSite, kAccBody, 4u))
        {
            return 0u;
        }
        u32 addr = resolveC2Lis(addrs::pplus::kAisAllocHook, kAllocPat, 0x18u, 5u, 12u, true);
        return ((addr & 0x1Fu) == 0u && validDataRam(addr, 0x2200u)) ? addr : 0u;
    }
#if defined(TM_MODULE_MAIN) && defined(__MWERKS__)
#pragma force_active reset
#endif

    bool hasAis()
    {
        return resolveLaRegion() != 0u;
    }

    bool hasSavestateCorePrereqs()
    {
        return hasFpcRsbe() && hasAis();
    }
#endif

#if !defined(__MWERKS__) || defined(TM_MODULE_MENU)
    u32 resolveAslButtons()
    {
        static const u32 kPat[5] = {0x907E0008u, 0x909E0014u, 0x901E0020u, 0x3D800000u, 0x618C0000u};
        u32 resumeAddr = resolveC2Lis(addrs::pplus::kAslHelperHook, kPat, 0x18u, 5u, 12u, false);
        if (resumeAddr < 0x80000002u || (resumeAddr & 1u) != 0u)
        {
            return 0u;
        }
        u32 aslAddr = resumeAddr - 2u;
        return validDataRam(aslAddr, 2u) ? aslAddr : 0u;
    }

    u32 resolveMusicSelectStep()
    {
        static const u32 kPat[4] = {0x3CA00000u, 0x60A50000u, 0x81450000u, 0x2C0A0005u};
        u32 site = relAddr(1u, addrs::rel::kSoraSceneText, addrs::pplus::kMusicSelectHook);
        u32 addr = resolveC2Lis(site, kPat, 0x3u, 4u, 0u, false);
        return ((addr & 3u) == 0u && validDataRam(addr, 4u)) ? addr : 0u;
    }
#endif

#if !defined(__MWERKS__)
    bool has50cc()
    {
        return resolve50ccStockHandle() != 0u;
    }

    bool hasHoldStart()
    {
        return resolveHoldStartScratch() != 0u;
    }

    bool hasAslHelper()
    {
        return resolveAslButtons() != 0u;
    }

    bool hasMusicSelect()
    {
        return resolveMusicSelectStep() != 0u;
    }

    bool hasStageFiles()
    {
        return resolveMatchedAltStage() != 0u;
    }

    bool hasTriss()
    {
        return resolveTrissCodeWord() != 0u;
    }

    bool hasSavestatePrereqs()
    {
        return hasSavestateCorePrereqs() && hasTriss() && hasHoldStart();
    }
#endif
}
}
}
