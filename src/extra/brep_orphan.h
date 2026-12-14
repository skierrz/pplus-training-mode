#pragma once

#include <string.h>
#ifdef __MWERKS__
#include <gm/gm_global.h>
#include <memory.h>
#endif
#include <types.h>

#include "shared/game/code_menu.h"
#include "shared/game/mem.h"
#include "shared/pplus_addrs.h"
#include "shared/replay_bridge.h"

// Shared SD .brep viewer-global restore & orphan handoff cleanup so core
// `extra` can discard stale handoffs in Training/Offline VS without linking
// `brep_player.cpp` (which lives in `extra_replay`).
namespace tm {
namespace extra {
    inline void brepRestoreViewerGlobals(const replay::SdBrepHandoff* ho)
    {
#ifdef __MWERKS__
        if (ho == NULL || ho->savedValid == 0u)
        {
            return;
        }
        if (game::isRam(g_GameGlobal))
        {
            if (game::isRam(g_GameGlobal->m_selCharData))
            {
                u8* selChar = reinterpret_cast<u8*>(g_GameGlobal->m_selCharData);
                memcpy(selChar + 0xB8u, ho->savedSelChar, replay::kSdBrepSelCharBytes);
                selChar[0x33u] = ho->savedSelTeams;
            }
            if (game::isRam(g_GameGlobal->m_setRule))
            {
                u8* rule = reinterpret_cast<u8*>(g_GameGlobal->m_setRule);
                memcpy(rule, ho->savedRule, 16u);
                memcpy(rule + 0x18u, ho->savedRuleSpecial, 8u);
            }
            if (game::isRam(g_GameGlobal->m_selStageData))
            {
                reinterpret_cast<u8*>(g_GameGlobal->m_selStageData)[0x25u] = ho->savedHazardByte;
            }
            if (game::isRam(g_GameGlobal->m_record))
            {
                u8* rec = reinterpret_cast<u8*>(g_GameGlobal->m_record);
                memcpy(rec + 0x810u, ho->savedMenuRec, 16u);
                rec[0x838u] = ho->savedAspectByte;
            }
        }
        if (ho->savedAslAddr != 0u && game::isRamSpan(ho->savedAslAddr, 2u))
        {
            *reinterpret_cast<volatile u16*>(ho->savedAslAddr) = ho->savedAslButtons;
        }
        for (int i = 0; i < 4; i++)
        {
            *reinterpret_cast<volatile u32*>(addrs::pplus::kAltCostumeWords + i * 0x5Cu) = ho->savedAltCostumes[i];
        }
        typedef void* (*ScreenMgrFn)();
        typedef void (*SetAspectFn)(void*, int);
        void* sm = reinterpret_cast<ScreenMgrFn>(addrs::dol::kScreenMgrGetInstance)();
        if (game::isRam(sm))
        {
            reinterpret_cast<SetAspectFn>(addrs::dol::kScreenMgrSetAspect)(sm, ho->savedAspectWide != 0u ? 0 : 1);
        }
        if (game::codeMenuLoaded())
        {
            u32 nCm = ho->savedCodeMenuCount <= replay::kSdBrepCodeMenuMax ? ho->savedCodeMenuCount
                                                                           : replay::kSdBrepCodeMenuMax;
            for (u32 i = 0u; i < nCm; i++)
            {
                u32 addr = ho->savedCodeMenuAddr[i];
                if (addr >= addrs::pplus::kCodeMenuBase && addr < addrs::pplus::kCodeMenuBase + 0x2520u)
                {
                    *reinterpret_cast<u32*>(addr + 8u) = ho->savedCodeMenuVal[i];
                }
            }
        }
#else
        (void)ho;
#endif
    }

    inline void brepPlayerDiscardOrphan(u8* settingsBlock)
    {
#ifdef __MWERKS__
        if (!replay::bridgeSdBrepArmed(settingsBlock))
        {
            return;
        }
        const replay::ExternalReplayBridge* br = replay::bridgeIn(settingsBlock);
        replay::SdBrepHandoff* ho = br != NULL ? reinterpret_cast<replay::SdBrepHandoff*>(br->pad0) : NULL;
        replay::bridgeClearSdBrep(settingsBlock);
        if (game::isRam(ho) && ho->magic == replay::kSdBrepMagic)
        {
            brepRestoreViewerGlobals(ho);
            free(ho);
        }
#else
        (void)settingsBlock;
#endif
    }
}
}
