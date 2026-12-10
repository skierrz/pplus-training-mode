// The menu module, loaded for Training's character select: runs the drill
// list from the stub's render and pads callbacks.
#include "menu/module.h"

#include <types.h>

#include "menu/bests_file.h"
#include "menu/mode_select.h"
#include "menu/menu_strings.h"
#include "menu/replay_vault.h"
#include "menu/services.h"
#include "menu/session.h"
#include "menu/sound.h"
#include "shared/game/heap.h"
#include "shared/game/mem.h"
#include "shared/game/scene.h"
#include "shared/log.h"
#include "shared/version.h"

namespace tm {
namespace menu {
    static void ignoreLog(const char*, ...)
    {
    }

    static u8* noSettings()
    {
        return NULL;
    }

    static const iface::Services kNoServices = {ignoreLog, noSettings};
    static iface::Interface* s_iface = NULL;
    static bool s_isReplayVault = false;

    const iface::Services& services()
    {
        return s_iface != NULL ? s_iface->services : kNoServices;
    }

    void sound(int id)
    {
        TM_LOG("menu: sound %d (handle %d)\n", id, game::playMenuSound(id));
    }

    static void onRender(u32 call)
    {
        bests::update();
        modeSelect::onRender(call);
    }

    static bool attach(iface::Interface* iface)
    {
        game::initMem2End();
        if (iface->version != iface::kVersion || iface->size != sizeof(iface::Interface))
        {
            return false;
        }
        // Before the session: its bests file logs through the services.
        s_iface = iface;
        s_isReplayVault = game::sceneIs(game::currentScene(), "scReplay");
        if (!s_isReplayVault && attachSession(iface->services.settings()) == NULL)
        {
            s_iface = NULL;
            return false;
        }
        // The character select's own allocations go to MenuInstance; this
        // module sits in OverlayMenu (see the stub's load policy).
        game::HeapUsage menuHeap;
        game::HeapUsage overlay;
        bool m = game::heapUsage(Heaps::MenuInstance, menuHeap);
        bool o = game::heapUsage(Heaps::OverlayMenu, overlay);
        TM_LOG("menu: attached in %s / %s; MenuInstance free %x largest %x, OverlayMenu free %x largest %x\n",
               game::sceneName(), game::sequenceName(), m ? menuHeap.freeBytes : 0, m ? menuHeap.largest : 0,
               o ? overlay.freeBytes : 0, o ? overlay.largest : 0);
        menuStringsAttach();
        if (s_isReplayVault)
        {
            replayVault::attach();
            iface->callbacks.render = replayVault::onRender;
            iface->callbacks.pads = replayVault::onPads;
        }
        else
        {
            modeSelect::attach();
            iface->callbacks.render = onRender;
            iface->callbacks.pads = modeSelect::onPads;
        }
        return true;
    }

    static void detach()
    {
        if (s_isReplayVault)
        {
            replayVault::detach();
            s_isReplayVault = false;
        }
        else
        {
            modeSelect::detach();
            // A bests write in flight uses this module's memory: wait it out.
            bests::detach();
        }
        menuStringsDetach();
        TM_LOG("menu: detaching\n");
        s_iface = NULL;
    }

    const iface::ModuleInfo kModule = {
        iface::kModuleMagic,
        iface::kVersion,
        iface::kKindMenu,
        TM_VERSION,
        attach,
        detach
    };
}
}
