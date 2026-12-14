#include "stub/module_hook.h"

#include <gf/gf_module.h>
#include <sy_core.h>

#include "shared/game/code_probe.h"
#include "shared/game/mem.h"
#include "shared/log.h"

namespace tm {
namespace hook {
    // sy_core's own *Rel hooks patch blindly when the module loads; doing it
    // from a load callback instead lets us check the words first. sy_core's
    // callback (which applies other plugins' *Rel hooks) is subscribed before
    // any plugin's, so ours sees the module as it is after those patches.
    static const ModuleHookDesc* s_hooks = NULL;
    static u32 s_hookCount = 0;

    static void onModuleLoad(gfModuleInfo* info)
    {
        if (!game::isRam(info) || !game::isRam(info->m_module) || !game::isRam(info->m_module->m_header))
        {
            return;
        }
        gfModuleHeader* header = info->m_module->m_header;
        for (u32 i = 0; i < s_hookCount; i++)
        {
            const ModuleSite* ms = s_hooks[i].site;
            if (ms->moduleId != header->info.id)
            {
                continue;
            }
            u32 text = header->getTextSectionAddr();
            if (ms->count == 0u || ms->count > 0x1000u || ms->offset > 0x01800000u - ms->count * 4u
                || !game::code_probe::inMem1Code(text, ms->offset + ms->count * 4u))
            {
                continue;
            }
            const Site site = {ms->name, text + ms->offset, ms->expected, ms->count};
            installInline(site, s_hooks[i].entry);
        }
    }

    void subscribeModuleHooks(CoreApi* api, const ModuleHookDesc* list, u32 count)
    {
        s_hooks = list;
        s_hookCount = count;
        api->moduleLoadEventSubscribe(onModuleLoad);
    }
}
}
