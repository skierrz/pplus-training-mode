#include "stub/module_hook.h"

#include <gf/gf_module.h>
#include <sy_core.h>

#include "shared/game/mem.h"
#include "shared/log.h"

namespace tm {
namespace hook {
    // sy_core's own *Rel hooks patch blindly when the module loads; doing it
    // from a load callback instead lets us check the words first. sy_core's
    // callback (which applies other plugins' *Rel hooks) is subscribed before
    // any plugin's, so ours sees the module as it is after those patches.
    struct PendingModuleHook {
        const ModuleSite* site;
        void (*entry)();
#ifndef __MWERKS__
        u32 address; // where it was installed on the last load, or 0
#endif
    };
    enum { kMaxModuleHooks = 4 };
    static PendingModuleHook s_moduleHooks[kMaxModuleHooks];
    static u32 s_moduleHookCount = 0;
    static CoreApi* s_api = NULL;

    static void onModuleLoad(gfModuleInfo* info)
    {
        if (!game::isRam(info) || !game::isRam(info->m_module) || !game::isRam(info->m_module->m_header))
        {
            return;
        }
        gfModuleHeader* header = info->m_module->m_header;
        for (u32 i = 0; i < s_moduleHookCount; i++)
        {
            PendingModuleHook& pending = s_moduleHooks[i];
            if (pending.site->moduleId != header->info.id)
            {
                continue;
            }
            u32 text = header->getTextSectionAddr();
            if (text < 0x80000000u || text >= 0x81800000u || pending.site->offset >= 0x81800000u - text)
            {
#ifndef __MWERKS__
                pending.address = 0;
#endif
                continue;
            }
            const Site site = {pending.site->name, text + pending.site->offset, pending.site->expected,
                               pending.site->count};
            bool ok = installInline(s_api, site, pending.entry);
#ifndef __MWERKS__
            pending.address = ok ? site.address : 0;
#else
            (void)ok;
#endif
        }
    }

    bool installInlineOnModuleLoad(CoreApi* api, const ModuleSite& site, void (*entry)())
    {
        if (s_moduleHookCount == kMaxModuleHooks)
        {
            return false;
        }
        if (s_api == NULL)
        {
            s_api = api;
            api->moduleLoadEventSubscribe(onModuleLoad);
        }
        PendingModuleHook& pending = s_moduleHooks[s_moduleHookCount++];
        pending.site = &site;
        pending.entry = entry;
#ifndef __MWERKS__
        pending.address = 0;
#endif
        return true;
    }

#ifndef __MWERKS__
    u32 moduleSiteAddress(const ModuleSite& site)
    {
        for (u32 i = 0; i < s_moduleHookCount; i++)
        {
            if (s_moduleHooks[i].site == &site)
            {
                return s_moduleHooks[i].address;
            }
        }
        return 0;
    }

    bool moduleSiteInstalled(const ModuleSite& site)
    {
        u32 address = moduleSiteAddress(site);
        if (address == 0)
        {
            return false;
        }
        const Site live = {site.name, address, site.expected, site.count};
        return stillInstalled(live);
    }
#endif
}
}
