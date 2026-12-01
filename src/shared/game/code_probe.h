#pragma once

#include <types.h>

#include "shared/game/mem.h"
#include "shared/pplus_addrs.h"

// Three-phase opcode signature prober for Project+ 3.2.1 codeset hooks.
// Follows Gecko C2 unconditional relative branches (b target) and checks the
// leading body instructions so custom or future builds fail closed instead of
// writing over live .text or corrupting relocated I/O state.
//
// Phase A (stub):  DOL + RSBE01.GCT (MultiGCT, CodeMenu, FPC/RSBE, HoldStart, 50CC)
// Phase B (menu):  BOOST.GCT + sora_scene (ASLHelper, MusicSelect)
// Phase C (main):  BOOST.GCT + sora_melee (TRISS, AIS/Memory.asm, StageFiles)
namespace tm {
namespace game {
namespace code_probe {
    static const u32 kMem1CodeStart = 0x80000000u;
    static const u32 kMem1CodeEnd = 0x81800000u;

    inline bool inMem1Code(u32 addr, u32 bytes)
    {
        return (addr & 3u) == 0u && addr >= kMem1CodeStart && bytes <= (kMem1CodeEnd - kMem1CodeStart)
               && addr <= (kMem1CodeEnd - bytes);
    }

    inline u32 readWord(u32 addr)
    {
        return wordAt(reinterpret_cast<const void*>(addr), 0);
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    // Decodes an unconditional relative PowerPC branch `b target` (opcode 18,
    // AA=0, LK=0) at `site`, returning the target address in MEM1 or 0.
    inline u32 followC2(u32 site)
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
        s32 off = static_cast<s32>(insn & 0x03FFFFFCu);
        if ((off & 0x02000000) != 0)
        {
            off |= static_cast<s32>(0xFC000000u);
        }
        u32 target = static_cast<u32>(static_cast<s32>(site) + off);
        return inMem1Code(target, 4u) ? target : 0u;
    }

    inline bool matchWords(u32 addr, const u32* expected, u32 count)
    {
        if (count == 0u || count > 16u || !inMem1Code(addr, count * 4u))
        {
            return false;
        }
        for (u32 i = 0; i < count; i++)
        {
            if (readWord(addr + i * 4u) != expected[i])
            {
                return false;
            }
        }
        return true;
    }

    inline bool matchC2(u32 site, const u32* expectedBody, u32 count)
    {
        u32 target = followC2(site);
        return target != 0u && matchWords(target, expectedBody, count);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // Phase A/C: MultiGCT (Project+/MultiGCT.asm:13 @ 0x8002D500).
    inline bool hasMultiGct()
    {
        static const u32 kBody[4] = {0x9421FF10u, 0x90610008u, 0x9081000Cu, 0x90A10010u};
        return matchC2(addrs::pplus::kMultiGctHook, kBody, 4u);
    }

    // Phase A/C: Code Menu (CodeMenu/CodeMenu.asm:31 @ 0x80017928).
    inline bool hasCodeMenu()
    {
        static const u32 kBody[4] = {0x9421FF00u, 0x9001007Cu, 0x7C0902A6u, 0x90010080u};
        return matchC2(addrs::pplus::kCodeMenuHook, kBody, 4u);
    }

    // Phase A/C: 50CC StockResource (LegacyTE/50CC.ASM:162 @ 0x800E6998; 3-word C2 body before return branch).
    inline bool has50cc()
    {
        static const u32 kBody[3] = {0x3C608054u, 0x8063EEC0u, 0x8063000Cu};
        return matchC2(addrs::pplus::kStock50ccHook, kBody, 3u);
    }

    // Phase A/C: FilePatchCode + ReplacementSoundbankEngine (guards savestate I/O exclusions).
    inline bool hasFpcRsbe()
    {
        static const u32 kFpcBody[4] = {0x2C030001u, 0x408200E8u, 0x9421FF00u, 0x7C0802A6u};
        static const u32 kRsbeBody[4] = {0x38C00200u, 0x9421FF80u, 0xBC610008u, 0x3C60805Au};
        return matchC2(addrs::pplus::kFpcHook, kFpcBody, 4u)
               && matchC2(addrs::pplus::kRsbeHook, kRsbeBody, 4u);
    }

    // Phase A/C: Hold-to-Pause scratch (RSBE01.TXT:280 @ 0x801E6D24).
    inline bool hasHoldStart()
    {
        static const u32 kBody[4] = {0x3D608058u, 0x616B4080u, 0x818B0004u, 0x2C0C0002u};
        return matchC2(addrs::pplus::kHoldStartHook, kBody, 4u);
    }

    // Phase B: ASLHelper (LegacyTE/ASLHelper.asm:42 @ 0x800B9E98; guards 0x800B9EA2 write).
    inline bool hasAslHelper()
    {
        static const u32 kBody[4] = {0x907E0008u, 0x909E0014u, 0x901E0020u, 0x3D80800Bu};
        return matchC2(addrs::pplus::kAslHelperHook, kBody, 4u);
    }

    // Phase B: MusicSelect (Community/MusicSelect.asm:968 @ 0x806F15AC).
    inline bool hasMusicSelect()
    {
        static const u32 kBody[4] = {0x3CA08000u, 0x60A52810u, 0x81450000u, 0x2C0A0005u};
        return matchC2(addrs::pplus::kMusicSelectHook, kBody, 4u);
    }

    // Phase B/C: StageFiles (Project+/StageFiles.asm:51,863 @ 0x8094A0F8 & 0x80951408).
    inline bool hasStageFiles()
    {
        static const u32 kHookBody[4] = {0x807F0040u, 0xA063001Au, 0x2C03003Du, 0x41820014u};
        static const u32 kExact[4] = {0x3D808053u, 0x618CF000u, 0xA06C0014u, 0x70630004u};
        return matchC2(addrs::pplus::kStageFilesHook, kHookBody, 4u)
               && matchWords(addrs::pplus::kStageFilesReadyGoPatch, kExact, 4u);
    }

    // Phase C: TRISS in-text data word (Project+/CustomRequirements.asm:4 @ 0x807824CC).
    inline bool hasTriss()
    {
        static const u32 kBody[4] = {0x900104F8u, 0x3F608078u, 0x909B24D4u, 0x7CBB2B78u};
        static const u32 kSkip[1] = {0x48000008u}; // b +0x8 over 0x807824D4
        return matchC2(addrs::pplus::kTrissHook, kBody, 4u)
               && matchWords(addrs::pplus::kTrissSkipBranch, kSkip, 1u);
    }

    // Phase C: AIS / Memory.asm (Project+/Memory.asm:28,94 @ 0x80585540 & 0x808152E4).
    inline bool hasAis()
    {
        static const u32 kAllocBody[4] = {0x2C1A2329u, 0x40A200A8u, 0x7D9E6378u, 0x3D80935Fu};
        static const u32 kAccBody[4] = {0x819E0060u, 0x818C0070u, 0x818C0020u, 0x818C000Cu};
        return matchC2(addrs::pplus::kAisAllocHook, kAllocBody, 4u)
               && matchC2(addrs::pplus::kAisAccessorHook, kAccBody, 4u);
    }

    struct C2Sig4 {
        u32 site;
        u32 w[4];
    };

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    inline bool matchC2List(const C2Sig4* list, u32 count)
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
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // Aggregate check required before savestate snapshot/restore touches P+ I/O
    // exclusions (0x805A7450), LA_region (0x935F0000), TRISS (0x807824D4), or
    // HoldStart scratch (0x80584080).
    inline bool hasSavestatePrereqs()
    {
        static const C2Sig4 kSigs[6] = {
            {addrs::pplus::kFpcHook,         {0x2C030001u, 0x408200E8u, 0x9421FF00u, 0x7C0802A6u}},
            {addrs::pplus::kRsbeHook,        {0x38C00200u, 0x9421FF80u, 0xBC610008u, 0x3C60805Au}},
            {addrs::pplus::kAisAllocHook,    {0x2C1A2329u, 0x40A200A8u, 0x7D9E6378u, 0x3D80935Fu}},
            {addrs::pplus::kAisAccessorHook, {0x819E0060u, 0x818C0070u, 0x818C0020u, 0x818C000Cu}},
            {addrs::pplus::kTrissHook,       {0x900104F8u, 0x3F608078u, 0x909B24D4u, 0x7CBB2B78u}},
            {addrs::pplus::kHoldStartHook,   {0x3D608058u, 0x616B4080u, 0x818B0004u, 0x2C0C0002u}}
        };
        static const u32 kSkip[1] = {0x48000008u};
        return matchC2List(kSigs, 6u) && matchWords(addrs::pplus::kTrissSkipBranch, kSkip, 1u);
    }
}
}
}
