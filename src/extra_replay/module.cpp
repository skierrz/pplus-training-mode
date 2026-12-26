#include "extra_replay/module.h"

#include <types.h>

#include "extra/brep_player.h"
#include "extra/extra_replay_bridge.h"
#include "extra/replay_hud.h"
#include "extra/replay_menu.h"
#include "main/game/replay_takeover.h"
#include "main/module.h"
#include "main/services.h"
#include "shared/game/scene.h"
#include "shared/log.h"
#include "shared/replay_bridge.h"
#include "shared/version.h"

// Replay-only packed module (kind "RPLY", ID 21585): co-located after `extra`
// in PokemonResource (or AssistFigureResource when Poke Balls are on and Assist
// Trophies are off) strictly during sqReplay and external offline replay
// sessions, linked against `match` and `extra`, and unloaded first (LIFO:
// extra_replay -> extra -> match) before scMelee::exit.
namespace tm {
namespace extra_replay {
    using namespace extra;

    static void onRenderPre(const game::MatchState& match)
    {
        (void)match;
        brepPlayerRestorePads();
    }

    static bool wantsRender2d(const game::MatchState& match)
    {
        return replayHudWantsDraw(match);
    }

    static void onRender2d(const game::MatchState& match)
    {
        replayHudDraw(match);
    }

    static void onFrame()
    {
        game::replayOnFrame();
    }

    static bool isActive()
    {
        return game::replayActive();
    }

    static bool isModalOpen()
    {
        return game::replayModalOpen();
    }

    static u32 onBackendOp(u32 op, u32 arg, const void* ptr)
    {
        if (op == 6u)
        {
            game::replayAttach(arg != 0u);
        }
        else if (op == 7u)
        {
            game::replayDetach();
        }
        else if (op == 8u)
        {
            return game::replaySession() ? 1u : 0u;
        }
        else if (op == 9u)
        {
            return game::replayActive() ? 1u : 0u;
        }
        else if (op == 10u)
        {
            return game::replayIsLabCpu(static_cast<int>(arg)) ? 1u : 0u;
        }
        else if (op == 11u)
        {
            return game::replayModalOpen() ? 1u : 0u;
        }
        else if (op == 12u)
        {
            game::replayOnFighterInput(static_cast<const iface::FighterInput*>(ptr));
        }
        else if (op == 23u)
        {
            int p = game::replayPrimaryPlayer();
            return (p >= 0 && p < 4) ? static_cast<u32>(p + 1) : 0u;
        }
        else if (op == 24u)
        {
            return game::replayWatchPaused() ? 1u : 0u;
        }
        else if (op == 25u)
        {
            u8 pageId = static_cast<u8>(arg & 0xFFu);
            u32 cap = arg >> 8;
            return replayMenuSubmenuSummary(pageId, static_cast<char*>(const_cast<void*>(ptr)), cap) ? 1u : 0u;
        }
        else if (op == 27u)
        {
            game::replayApplyTakeoverControlsLive();
        }
        return 0u;
    }

    static const ExtraReplayBridge kBridge = {
        kExtraReplayBridgeMagic,
        kExtraReplayBridgeVersion,
        static_cast<u16>(sizeof(ExtraReplayBridge)),
        onRenderPre,
        wantsRender2d,
        onRender2d,
        onFrame,
        isActive,
        isModalOpen,
        onBackendOp,
        game::replayStepPads
    };

    static void detach();

    static bool attach(iface::Interface* iface)
    {
        if (iface->version != iface::kVersion || main::kModule.magic != iface::kModuleMagic
            || game::trainingGameMode())
        {
            return false;
        }
        u8* settingsBlock = main::services().settings();
        if (replay::bridgeSdBrepArmed(settingsBlock) && !brepPlayerAttach(settingsBlock))
        {
            return false;
        }
        replayMenuAttach();
        game::replayAttach(true);
        if (!registerExtraReplay(&kBridge))
        {
            detach();
            return false;
        }
        TM_LOG("extra_replay: attached v%s\n", main::kModule.buildVersion);
        return true;
    }

    static void detach()
    {
        registerExtraReplay(NULL);
        game::replayDetach();
        replayMenuDetach();
        brepPlayerDetach(main::services().settings());
        TM_LOG("extra_replay: detaching\n");
    }

    const iface::ModuleInfo kModule = {
        iface::kModuleMagic,
        iface::kVersion,
        iface::kKindExtraReplay,
        TM_VERSION,
        attach,
        detach
    };
}
}
