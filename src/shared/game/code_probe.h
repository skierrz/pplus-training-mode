#pragma once

#include <types.h>

#include "shared/game/mem.h"
#include "shared/pplus_addrs.h"

// Three-phase opcode signature prober and dynamic PPC operand resolver for
// Project+ codeset hooks. Follows Gecko C2 unconditional relative branches
// (b target), validates leading body opcodes (with optional immediate masking),
// resolves dynamic sora_scene / sora_melee REL .text bases via OSModuleInfo,
// and decodes PowerPC lis + low-16 (ori / addi / lwz / stw) address pairs so
// custom or future builds fail closed or auto-relocate cleanly.
namespace tm {
namespace game {
namespace code_probe {
    static const u32 kMem1CodeStart = 0x80000000u;
    static const u32 kMem1CodeEnd = 0x81800000u;

    struct C2Sig4 {
        u32 site;
        u32 w[4];
    };

#if defined(__MWERKS__) && defined(TM_MODULE_STUB)
    bool inMem1Code(u32 addr, u32 bytes);
#else
    inline bool inMem1Code(u32 addr, u32 bytes)
    {
        return (addr & 3u) == 0u && addr >= kMem1CodeStart && bytes <= (kMem1CodeEnd - kMem1CodeStart)
               && addr <= (kMem1CodeEnd - bytes);
    }
#endif

    inline u32 readWord(u32 addr)
    {
        return wordAt(reinterpret_cast<const void*>(addr), 0);
    }

    u32 moduleSectionBase(u32 moduleId, u32 sectionIdx, u32 fallback);
    u32 relSectionAddr(u32 moduleId, u32 sectionIdx, u32 defaultBase, u32 defaultAddr);
    u32 moduleTextBase(u32 moduleId, u32 fallback);
    u32 relAddr(u32 moduleId, u32 defaultBase, u32 defaultAddr);
    u32 followC2(u32 site);
    bool matchWords(u32 addr, const u32* expected, u32 count);
    bool matchWordsMasked(u32 addr, const u32* pattern, const u32* mask, u32 count);
    bool matchC2(u32 site, const u32* expectedBody, u32 count);
    bool matchC2List(const C2Sig4* list, u32 count);
    bool decodeLisLow16(u32 hiInsn, u32 loInsn, u32& outAddr);
    bool decodeLisHi16(u32 hiInsn, u32& outAddr);
    bool validDataRam(u32 addr, u32 bytes);

    bool hasMultiGct();
    bool hasFpcSdReadHooks();
    bool hasReplaysHook();
    bool hasCodeMenu();
    u32 resolve50ccStockHandle();
    bool has50cc();
    bool hasFpcRsbe();
    u32 resolveHoldStartScratch();
    bool hasHoldStart();
    u32 resolveAslButtons();
    bool hasAslHelper();
    u32 resolveMusicSelectStep();
    bool hasMusicSelect();
    u32 resolveMatchedAltStage();
    bool hasStageFiles();
    u32 resolveTrissCodeWord();
    bool hasTriss();
    u32 resolveLaRegion();
    bool hasAis();
    bool hasSavestateCorePrereqs();
    bool hasSavestatePrereqs();
}
}
}
