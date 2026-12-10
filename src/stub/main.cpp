// The plugin's setup, run once from _prolog: installs the render, pad,
// fighter input, set guard, boot target and scene hooks, then reads the
// appended modules (only if the scene hooks are in place).
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <OS/OSCache.h>
#include <OS/OSError.h>
#include <sy_core.h>

#include "shared/game/heap.h"
#include "shared/game/mem.h"
#include "shared/log.h"
#include "shared/pplus_addrs.h"
#include "shared/replay_bridge.h"
#include "shared/version.h"
#include "stub/boot_target.h"
#include "stub/dispatch.h"
#include "stub/input_hook.h"
#include "stub/load_policy.h"
#include "stub/loader.h"
#include "stub/pad_hooks.h"
#include "stub/plugin.h"
#include "stub/render_hook.h"
#include "stub/scene_hooks.h"
#include "stub/set_guard.h"

namespace tm {
namespace stub {
    // Compile-time POD mirror of Syringe::PluginMeta so the stub avoids
    // Syringe::Version(const char*) static constructors and sscanf() at boot.
    struct PluginMetaPod {
        char NAME[20];
        char AUTHOR[20];
        int vMajor, vMinor, vRev;
        int syMajor, syMinor, syRev;
        void (*PLUGIN_MAIN)(CoreApi* api);
    };
    TM_STATIC_ASSERT(sizeof(PluginMetaPod) == sizeof(Syringe::PluginMeta), tm_plugin_meta_pod_size);
    TM_STATIC_ASSERT(offsetof(PluginMetaPod, vMajor) == offsetof(Syringe::PluginMeta, VERSION), tm_plugin_meta_ver_off);
    TM_STATIC_ASSERT(offsetof(PluginMetaPod, syMajor) == offsetof(Syringe::PluginMeta, SY_VERSION),
                     tm_plugin_meta_sy_off);
    TM_STATIC_ASSERT(offsetof(PluginMetaPod, PLUGIN_MAIN) == offsetof(Syringe::PluginMeta, PLUGIN_MAIN),
                     tm_plugin_meta_main_off);

    static const PluginMetaPod kMetaPod = {
        TM_PLUGIN_NAME,
        TM_PLUGIN_AUTHOR,
        TM_VERSION_MAJOR, TM_VERSION_MINOR, TM_VERSION_PATCH,
        0, 6, 0, // SYRINGE_VERSION "0.6.0"
        NULL     // PLUGIN_MAIN: unused; _prolog does the plugin's setup
    };

#if defined(__MWERKS__) && (!defined(TM_TEST_TELEMETRY) || (TM_TEST_TELEMETRY != 0))
    void logf(const char* fmt, ...)
    {
        char buf[192];
        va_list args;
        va_start(args, fmt);
        int n = vsnprintf(buf, sizeof(buf), fmt, args);
        va_end(args);
        buf[sizeof(buf) - 1] = '\0';
        if (n < 0 || static_cast<u32>(n) >= sizeof(buf))
        {
            buf[sizeof(buf) - 2] = '\n';
        }
        OSReport("[" TM_PLUGIN_NAME "] %s", buf);
    }
#endif

    const Syringe::PluginMeta* init(CoreApi* api)
    {
        game::initMem2End();
        const Syringe::PluginMeta* meta = reinterpret_cast<const Syringe::PluginMeta*>(&kMetaPod);
        replay::BootToken* bootTok = reinterpret_cast<replay::BootToken*>(addrs::os::kExternalReplayBootToken);
        DCFlushRange(bootTok, sizeof(*bootTok));
        bool extPlaybackBoot = replay::bridgeBootTokenValid(bootTok);
        if (policy::isNetplay() && !extPlaybackBoot)
        {
            TM_LOG("v" TM_VERSION " netplay detected; plugin disabled\n");
            return meta;
        }
        // Persistent settings block is fresh zeroed .bss at _prolog.
        replay::ExternalReplayBridge* ext = replay::bridgeIn(dispatch::settings());
        ext->magic = replay::kBridgeMagic;
        ext->version = static_cast<u16>(replay::kBridgeVersion);
        ext->size = static_cast<u16>(replay::kBridgeSize);
        DCFlushRange(ext, sizeof(*ext));
        u32 bridgeAddr = reinterpret_cast<u32>(ext);
        if (extPlaybackBoot)
        {
            bootTok->bridgePtr = bridgeAddr;
            DCFlushRange(bootTok, sizeof(*bootTok));
        }
        TM_LOG("v" TM_VERSION " loaded%s (TMRB %08x)\n", extPlaybackBoot ? " [ext-playback]" : "", bridgeAddr);
        // Exit hook goes in first (index 0) so a loaded module can never outlive
        // its heap; sequence change (index 1) is optional.
        static const struct {
            const hook::Site* site;
            void (*entry)();
        } kDolHooks[7] = {
            {&kExitSite, sceneExitEntry},
            {&kSeqChangeSite, seqChangeEntry},
            {&kStartSite, sceneStartEntry},
            {&kRenderSite, renderEntry},
            {&kPadsSystemSite, padsSystemEntry},
            {&kPadsGameSite, padsGameEntry},
            {&kPadsFighterSite, padsFighterEntry}
        };
        bool hooksOk = true;
        for (u32 i = 0; i < 7u; i++)
        {
            if (!hook::installInline(*kDolHooks[i].site, kDolHooks[i].entry) && i != 1u)
            {
                hooksOk = false;
                if (i < 4u)
                {
                    break;
                }
            }
        }
        if (hooksOk)
        {
            static const hook::ModuleHookDesc kModHooks[4] = {
                {&kInputSite, inputEntry},
                {&kCursorSite, cursorEntry},
                {&kSetGuardSite, drillGuardEntry},
                {&kBootTargetSite, bootTargetEntry},
            };
            hook::subscribeModuleHooks(api, kModHooks, extPlaybackBoot ? 2u : 4u);
            loader::init();
        }
        else
        {
            TM_LOG("modules: scene hooks missing\n");
        }
        return meta;
    }
}
}
