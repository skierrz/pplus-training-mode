// Which module loads in which scene, and into which heap.
#include "stub/load_policy.h"

#include <OS/OSCache.h>
#include <gf/gf_scene.h>
#include <gm/gm_global.h>
#include <string.h>

#include "shared/game/code_probe.h"
#include "shared/game/mem.h"
#include "shared/pplus_addrs.h"
#include "shared/game/scene.h"
#include "shared/interface.h"
#include "stub/dispatch.h"
#include "stub/load_policy_core.h"
#include "stub/loader.h"

namespace tm {
namespace policy {
    // Match/menu modules: OverlayMenu (unused in Training, 2P/4P Versus, and replays).
    static const Heaps::HeapType kOverlayMenu = Heaps::OverlayMenu;

    // P+ 3.2.1 ground-truth addresses for Netplay, Replay, items, and players:
    //  - 0x80550000: MultiGCT filename pointer ("BOOST.GCT" offline in
    //    Source/Project+/MultiGCT.asm:4-9 vs "NETBOOST.GCT" in
    //    Source/Netplay/Net-MultiGCT.asm:7-12).
    //  - 0x80023B88: v-sync branch patched to nop (0x60000000) by
    //    Source/Extras/Netplay.asm:4-5.
    //  - 0x805BBFC0: 1 while viewing a replay (Source/LegacyTE/Replays.asm:360-362).
    //  - gmGlobalModeMelee (gm_global_mode_melee.h):
    //      +0x08 (>>2): m_meleeInitData.m_gameMode
    //      +0x16:       m_meleeInitData.m_itemFrequency (0 = Frequency_None)
    //      +0x37 bit 1: m_meleeInitData.m_itSwitch.m_item.m_assistTrophy (0x02)
    //      +0x37 bit 2: m_meleeInitData.m_itSwitch.m_item.m_pokeBall     (0x04)
    enum {
        kMultiGctPtr = addrs::pplus::kMultiGctFilenamePtr,
        kNetplayVsyncAddr = addrs::pplus::kNetplayVsyncAddr,
        kNetplayVsyncNop = 0x60000000,
        kReplayFlagAddr = addrs::pplus::kReplayModeAddr,
        kModeMeleeGameMode = 0x8,
        kItemFrequencyOffset = 0x16,
        kItemSwitchLowByte = 0x37,
        kAssistTrophyMask = 0x02,
        kPokeBallMask = 0x04
    };

    bool isNetplay()
    {
        if (*reinterpret_cast<const u32*>(kNetplayVsyncAddr) == kNetplayVsyncNop)
        {
            return true;
        }
        if (!game::code_probe::hasMultiGct())
        {
            return false;
        }
        const char* gct = *reinterpret_cast<const char* const*>(kMultiGctPtr);
        return game::isRam(gct) && gct[0] == 'N' && gct[1] == 'E' && gct[2] == 'T';
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void setExtraFallback(Placement& p)
    {
        p.hasFallback = true;
        p.fallbackHeap = Heaps::AssistFigureResource;
        p.fallbackOnlyIfEmpty = true;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // Matches the pure host-tested decision contract in load_policy_core.h
    // (decideExternalReplayLoad / decideReplayPlacement / decideMeleePlacement)
    // without allocating three gate-input structs on the stub's stack.
    u32 forSceneStart(const gfScene* scene, Placement out[kMaxPlacements])
    {
        u8* block = dispatch::settings();
        replay::ExternalReplayBridge* br = replay::bridgeIn(block);
        DCFlushRange(br, sizeof(*br));
        bool extBridgeArmed = replay::bridgeOfflinePlaybackArmed(block);
        bool sdBrepArmed = extBridgeArmed && br->sourceKind == replay::kSrcSdBrep;
        bool netplay = isNetplay();
        if (netplay && (!extBridgeArmed || sdBrepArmed))
        {
            return kPlanNone;
        }
        memset(out, 0, sizeof(Placement) * kMaxPlacements);
        out[0].heap = kOverlayMenu;
        const char* seq = game::sequenceName();
        const char* scName = (game::isRam(scene) && game::isRam(scene->m_sceneName)) ? scene->m_sceneName : "";
        if (strcmp(scName, "scMelee") == 0)
        {
            GameGlobal* gg = g_GameGlobal;
            const u8* mode = (game::isRam(gg) && game::isRam(gg->m_modeMelee))
                                 ? reinterpret_cast<const u8*>(gg->m_modeMelee)
                                 : NULL;
            if (mode == NULL)
            {
                return kPlanNone;
            }
            out[0].kind = iface::kKindMatch;
            out[1].kind = iface::kKindExtra;
            out[1].heap = Heaps::PokemonResource;
            out[1].onlyIfEmpty = true;
            int gm = static_cast<int>(mode[kModeMeleeGameMode] >> 2);
            bool vsMode = (gm == kMeleeGameMode || gm == kSpecialMeleeGameMode);
            if (extBridgeArmed && !sdBrepArmed && strcmp(seq, "sqVsMelee") == 0)
            {
                if (!vsMode)
                {
                    return kPlanNone;
                }
                out[0].onlyIfEmpty = true;
                out[1].onlyIfEmpty = false;
                setExtraFallback(out[1]);
                out[2] = out[1];
                out[2].kind = iface::kKindExtraReplay;
                return kPlanMatchExtraAndReplay;
            }
            if (netplay)
            {
                return kPlanNone;
            }
            u8 itemBits = mode[kItemFrequencyOffset] != 0 ? mode[kItemSwitchLowByte] : 0u;
            bool assistOn = (itemBits & kAssistTrophyMask) != 0;
            bool pokeOn = (itemBits & kPokeBallMask) != 0;
            bool setOk = settingsHeaderValid(block);
            if (strcmp(seq, "sqReplay") == 0)
            {
                bool takeoverOff = setOk ? (block[block::kReplayTakeoverOffset] == 0) : (br->vaultTakeoverPref == 1u);
                if (!vsMode || (!sdBrepArmed && takeoverOff))
                {
                    return kPlanNone;
                }
                out[0].onlyIfEmpty = true;
                // An SD .brep with a port no fighter plays: that port's FighterResource, which stays
                // empty (the item heaps are the match's own: see decideReplayPlacement). The lowest
                // such port, as freeFighterPort, so port 4's (the savestates' heap) only in 3P.
                u32 freePorts = ~static_cast<u32>(br->activePlayers) & 0x0Fu;
                if (sdBrepArmed && freePorts != 0u)
                {
                    out[1].heap = static_cast<Heaps::HeapType>(Heaps::Fighter1Resource + 31
                                                               - __cntlzw(freePorts & (0u - freePorts)));
                }
                // Assist Trophies off: AssistFigureResource, even with Poke Balls off, since a stage can
                // preload Pokemon anyway (Pokemon Stadium: PokemonResource full, the match never loads).
                else if (!assistOn)
                {
                    out[1].heap = Heaps::AssistFigureResource;
                }
                else
                {
                    out[1].onlyIfEmpty = false;
                }
                out[2] = out[1];
                out[2].kind = iface::kKindExtraReplay;
                return kPlanMatchExtraAndReplay;
            }
            if (game::code_probe::hasReplaysHook() && *reinterpret_cast<const u32*>(kReplayFlagAddr) == 1u)
            {
                return kPlanNone;
            }
            if (gm == kTrainingGameMode)
            {
                setExtraFallback(out[1]);
                out[2].kind = trainingSlot2Kind(block);
                out[2].heap = Heaps::PokemonResource;
                out[2].onlyIfEmpty = true;
                setExtraFallback(out[2]);
                return kPlanMatchExtraAndExtra2;
            }
            if (!vsMode || !isOfflineVsSequence(seq, "sqVsMelee" + 4))
            {
                return kPlanNone;
            }
            bool optIn = setOk ? (block[block::kOfflineVersusOffset] != 0) : loader::probeColdOfflineVs();
            if (!optIn)
            {
                return kPlanNone;
            }
            if (!pokeOn)
            {
                if (!assistOn)
                {
                    setExtraFallback(out[1]);
                }
                return kPlanMatchAndExtra;
            }
            if (!assistOn)
            {
                out[1].heap = Heaps::AssistFigureResource;
                return kPlanMatchAndExtra;
            }
            return kPlanMatchOnly;
        }
        if (!netplay
            && ((strcmp(scName, "scSelctCharacter") == 0 && strcmp(seq, "sqTraining") == 0)
                || strcmp(scName, "scReplay") == 0))
        {
            out[0].kind = iface::kKindMenu;
            return 1;
        }
        return 0;
    }
}
}
