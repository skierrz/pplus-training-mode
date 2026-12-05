#include "shared/game/build_profile.h"

#include <string.h>

#include "shared/game/code_probe.h"
#include "shared/log.h"
#include "shared/pplus_addrs.h"

namespace tm {
namespace game {
namespace build_profile {
#if !defined(__MWERKS__) || !defined(TM_MODULE_STUB)
    static BuildProfile s_current;

    static u8 classifyKind(u32 caps)
    {
        if ((caps & kCapSavestateCore) == kCapSavestateCore)
        {
            const u32 kStd = kCapSavestateCore | kCapCodeMenu | kCapDebugDraw;
            return ((caps & kStd) == kStd) ? static_cast<u8>(kBuildPPlus3x) : static_cast<u8>(kBuildPPlusCustom);
        }
        return ((caps & (kCapFpcRsbe | kCapDebugDraw | kCapAltCostumes)) != 0u) ? static_cast<u8>(kBuildPM)
                                                                                : static_cast<u8>(kBuildBrawl);
    }

    void probe(BuildProfile& out)
    {
        memset(&out, 0, sizeof(out));
        out.probed = 1u;
        out.soraSceneText = code_probe::moduleTextBase(addrs::rel::kModSoraScene, addrs::rel::kSoraSceneText);
        out.soraMenuSelCharText =
            code_probe::moduleTextBase(addrs::rel::kModSoraMenuSelChar, addrs::rel::kSoraMenuSelCharText);
        out.soraMeleeText = code_probe::moduleTextBase(addrs::rel::kModSoraMelee, addrs::rel::kSoraMeleeText);

        u32 meleeDelta = out.soraMeleeText - addrs::rel::kSoraMeleeText;
        u32 caps = 0u;

        if (code_probe::readWord(addrs::pplus::kEcbPatch1) == 0x480000ECu
            && code_probe::readWord(addrs::pplus::kEcbPatch2) == 0x38A00000u)
        {
            caps |= kCapEcbPatch;
        }
#if !defined(__MWERKS__) || defined(TM_MODULE_MAIN) || defined(TM_MODULE_EXTRA)
        if (code_probe::hasCodeMenu())
        {
            caps |= kCapCodeMenu;
        }
        if (code_probe::hasFpcRsbe())
        {
            caps |= kCapFpcRsbe;
        }
        out.laRegionAddr = code_probe::resolveLaRegion();
        if (out.laRegionAddr != 0u)
        {
            caps |= kCapAis;
        }
        out.trissAddr = code_probe::resolveTrissCodeWord();
        if (out.trissAddr != 0u)
        {
            caps |= kCapTriss;
        }
        out.holdStartAddr = code_probe::resolveHoldStartScratch();
        if (out.holdStartAddr != 0u)
        {
            caps |= kCapHoldStart;
        }
        out.stock50ccAddr = code_probe::resolve50ccStockHandle();
        if (out.stock50ccAddr != 0u)
        {
            caps |= kCap50cc;
        }
        out.matchedAltStageAddr = code_probe::resolveMatchedAltStage();
        if (out.matchedAltStageAddr != 0u)
        {
            caps |= kCapStageFiles;
        }
        static const u32 kAttackHead[4] = {0x9421FFB0u, 0x7C0802A6u, 0x90010054u, 0x93E1004Cu};
        if (code_probe::matchC2(addrs::pplus::kAttackRenderDebug + meleeDelta, kAttackHead, 4u)
            && code_probe::followC2(addrs::pplus::kHitRenderDebug + meleeDelta) != 0u
            && code_probe::followC2(addrs::pplus::kShieldColorHook + meleeDelta) != 0u)
        {
            caps |= kCapDebugDraw;
        }
        static const u32 kAltMarker[4] = {0x4800001Cu, 0x416C7452u, 0x00416C74u, 0x5A000000u};
        if (code_probe::matchWords(addrs::pplus::kFighterCostumeLoader + meleeDelta, kAltMarker, 4u))
        {
            caps |= kCapAltCostumes;
        }
#endif
#if !defined(__MWERKS__) || defined(TM_MODULE_MENU)
        out.aslButtonsAddr = code_probe::resolveAslButtons();
        if (out.aslButtonsAddr != 0u)
        {
            caps |= kCapAsl;
        }
        out.musicSelectAddr = code_probe::resolveMusicSelectStep();
        if (out.musicSelectAddr != 0u)
        {
            caps |= kCapMusicSelect;
        }
#else
        // In EXTRA_SRCS on Wii, probe the C2 hook sites directly via exported
        // followC2/matchC2 so logged BuildCaps match host tests (0 B main/stub).
        u32 sceneDelta = out.soraSceneText - addrs::rel::kSoraSceneText;
        if (code_probe::followC2(addrs::pplus::kAslHelperHook) != 0u)
        {
            caps |= kCapAsl;
        }
        if (code_probe::followC2(addrs::pplus::kMusicSelectHook + sceneDelta) != 0u)
        {
            caps |= kCapMusicSelect;
        }
#endif
        static const u32 kMultiGctBody[4] = {0x9421FF10u, 0x90610008u, 0x9081000Cu, 0x90A10010u};
        if (code_probe::matchC2(addrs::pplus::kMultiGctHook, kMultiGctBody, 4u))
        {
            caps |= kCapMultiGct;
        }
        out.caps = caps;
        out.kind = classifyKind(caps);
    }

    const BuildProfile& refreshCurrent()
    {
        probe(s_current);
        return s_current;
    }

    const BuildProfile& current()
    {
        if (s_current.probed == 0u)
        {
            probe(s_current);
        }
        return s_current;
    }

    bool hasCap(u32 requiredCaps)
    {
        return (current().caps & requiredCaps) == requiredCaps;
    }

    const char* buildKindName(u8 kind)
    {
        static const char* const kNames[5] = {"Unknown", "P+3.x", "P+Custom", "PM", "Brawl"};
        return kind < 5u ? kNames[kind] : kNames[0];
    }

    void logSummary(const BuildProfile& p)
    {
        TM_LOG("build: %s caps=%08x scene=%08x melee=%08x\n", buildKindName(p.kind), p.caps, p.soraSceneText,
               p.soraMeleeText);
    }
#endif
}
}
}
