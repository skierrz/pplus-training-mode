// Which module loads in which scene, and into which heap.
#include "stub/load_policy.h"

#include <gm/gm_global.h>

#include "shared/game/code_probe.h"
#include "shared/game/mem.h"
#include "shared/pplus_addrs.h"
#include "shared/game/scene.h"
#include "shared/interface.h"
#include "stub/dispatch.h"
#include "stub/load_policy_core.h"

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

    u32 forSceneStart(const gfScene* scene, Placement out[kMaxPlacements])
    {
        const u8* block = dispatch::table().services.settings();
        bool extBridgeArmed = replay::bridgeOfflinePlaybackArmed(block);
        bool netplay = isNetplay();
        if (netplay && !extBridgeArmed)
        {
            return kPlanNone;
        }
        out[0].heap = kOverlayMenu;
        out[0].onlyIfEmpty = false;
        if (game::sceneIs(scene, "scMelee"))
        {
            out[0].kind = iface::kKindMatch;
            out[1].kind = iface::kKindExtra;
            out[1].heap = Heaps::PokemonResource;
            out[1].onlyIfEmpty = true;
            if (!game::isRam(g_GameGlobal) || !game::isRam(g_GameGlobal->m_modeMelee))
            {
                return kPlanNone;
            }
            const u8* mode = reinterpret_cast<const u8*>(g_GameGlobal->m_modeMelee);
            int gm = static_cast<int>(mode[kModeMeleeGameMode] >> 2);
            if (extBridgeArmed && game::sequenceIs("sqVsMelee"))
            {
                ExternalReplayGateInput ein;
                ein.sceneIsMelee = true;
                ein.isSqVsMelee = true;
                ein.gameMode = gm;
                ein.bridgeArmed = true;
                MatchPlan plan = decideExternalReplayLoad(ein);
                if (plan == kPlanNone)
                {
                    return kPlanNone;
                }
                out[0].onlyIfEmpty = true;
                out[1].onlyIfEmpty = false;
                return plan;
            }
            if (netplay)
            {
                return kPlanNone;
            }
            if (game::sequenceIs("sqReplay"))
            {
                ReplayGateInput rin;
                rin.sceneIsMelee = true;
                rin.isSqReplay = true;
                rin.gameMode = gm;
                rin.isNetplayGct = false;
                rin.isNetplayVsync = false;
                rin.replayOptInEnabled = replayTakeoverOptIn(block);
                MatchPlan plan = decideReplayLoad(rin);
                if (plan == kPlanNone)
                {
                    return kPlanNone;
                }
                out[0].onlyIfEmpty = true;
                out[1].onlyIfEmpty = false;
                return plan;
            }
            bool itemsOn = mode[kItemFrequencyOffset] != 0;
            SceneGateInput sin;
            sin.sceneIsMelee = true;
            sin.trainingMode = gm == kTrainingGameMode;
            sin.isSqVsMelee = game::sequenceIs("sqVsMelee");
            sin.gameMode = gm;
            sin.isNetplayGct = false;
            sin.isNetplayVsync = false;
            sin.isReplayFlag = *reinterpret_cast<const u32*>(kReplayFlagAddr) == 1u;
            sin.optInEnabled = offlineVersusOptIn(block);
            sin.assistTrophiesEnabled = itemsOn && (mode[kItemSwitchLowByte] & kAssistTrophyMask) != 0;
            sin.pokeBallsEnabled = itemsOn && (mode[kItemSwitchLowByte] & kPokeBallMask) != 0;
            sin.activePlayers = 0u;
            ExtraHeapChoice extraHeap = kExtraHeapNone;
            MatchPlan plan = decideMeleePlacement(sin, extraHeap);
            if (extraHeap == kExtraHeapAssist)
            {
                out[1].heap = Heaps::AssistFigureResource;
            }
            if (plan == kPlanMatchExtraAndExtra2)
            {
                out[2].kind = iface::kKindExtra2;
                out[2].heap = Heaps::AssistFigureResource;
                out[2].onlyIfEmpty = true;
            }
            return plan;
        }
        if (!netplay && game::sceneIs(scene, "scSelctCharacter") && game::sequenceIs("sqTraining"))
        {
            out[0].kind = iface::kKindMenu;
            return 1;
        }
        return 0;
    }
}
}
