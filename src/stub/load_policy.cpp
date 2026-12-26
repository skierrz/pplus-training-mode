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
    static void setFallback(Placement& p, Heaps::HeapType h, bool empty)
    {
        p.hasFallback = true;
        p.fallbackHeap = h;
        p.fallbackOnlyIfEmpty = empty;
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
            u8 itemBits = mode[kItemFrequencyOffset] != 0 ? mode[kItemSwitchLowByte] : 0u;
            bool assistOn = (itemBits & kAssistTrophyMask) != 0;
            bool pokeOn = (itemBits & kPokeBallMask) != 0;
            bool setOk = settingsHeaderValid(block);
            bool isExtReplay = (extBridgeArmed && !sdBrepArmed && strcmp(seq, "sqVsMelee") == 0);
            bool isSqReplay = (!isExtReplay && !netplay && strcmp(seq, "sqReplay") == 0);
            if (isExtReplay || isSqReplay)
            {
                bool takeoverOff = setOk ? (block[block::kReplayTakeoverOffset] == 0) : (br->vaultTakeoverPref == 1u);
                if (!vsMode || (isSqReplay && !sdBrepArmed && takeoverOff))
                {
                    return kPlanNone;
                }
                out[0].onlyIfEmpty = true;
                // SD .brep with an unused port: extra + extra_replay in that port's own
                // FighterResource (freeFighterPort). Fighters load by port, so with a player on
                // port 3 the savestates have only Fighter4Resource and Fighter4Resource2, and extra
                // in the latter left them 6.0 MiB: every save after the first was refused.
                u32 activePorts = static_cast<u32>(br->activePlayers) & 0x0Fu;
                if (sdBrepArmed && activePorts - 1u < 14u)
                {
                    u32 freePorts = ~activePorts & 0x0Fu;
                    out[1].heap = static_cast<Heaps::HeapType>(Heaps::Fighter1Resource + 31
                                                               - __cntlzw(freePorts & (0u - freePorts)));
                    out[2] = out[1];
                    out[2].kind = iface::kKindExtraReplay;
                    return kPlanMatchExtraAndReplay;
                }
                u8 distinct = countReplayDistinctSets(mode);
                if (gm == kMeleeGameMode && distinct >= 1u && distinct <= 3u)
                {
                    out[1].heap = Heaps::Fighter4Resource2;
                    setFallback(out[1],
                                !pokeOn ? Heaps::PokemonResource
                                        : (!assistOn ? Heaps::AssistFigureResource : Heaps::PokemonResource),
                                !pokeOn || !assistOn);
                }
                else if (!pokeOn)
                {
                    out[1].heap = Heaps::PokemonResource;
                    out[1].onlyIfEmpty = true;
                    setFallback(out[1], !assistOn ? Heaps::AssistFigureResource : Heaps::PokemonResource, !assistOn);
                }
                else if (!assistOn)
                {
                    out[1].heap = Heaps::AssistFigureResource;
                    out[1].onlyIfEmpty = true;
                    setFallback(out[1], Heaps::PokemonResource, false);
                }
                else
                {
                    out[1].onlyIfEmpty = false;
                }
                // Place extra_replay in empty ItemExtraResource (204.8 KiB) with fallback
                // to out[1].heap so item heaps and savestate banks stay untouched.
                out[2].kind = iface::kKindExtraReplay;
                out[2].heap = Heaps::ItemExtraResource;
                out[2].onlyIfEmpty = true;
                setFallback(out[2], out[1].heap, out[1].onlyIfEmpty);
                return kPlanMatchExtraAndReplay;
            }
            if (netplay)
            {
                return kPlanNone;
            }
            if (game::code_probe::hasReplaysHook() && *reinterpret_cast<const u32*>(kReplayFlagAddr) == 1u)
            {
                return kPlanNone;
            }
            if (gm == kTrainingGameMode)
            {
                setFallback(out[1], Heaps::AssistFigureResource, true);
                out[2].kind = trainingSlot2Kind(block);
                out[2].heap = Heaps::PokemonResource;
                out[2].onlyIfEmpty = true;
                setFallback(out[2], Heaps::AssistFigureResource, true);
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
                    setFallback(out[1], Heaps::AssistFigureResource, true);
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
