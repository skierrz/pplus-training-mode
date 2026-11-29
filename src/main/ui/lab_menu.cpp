#include "main/ui/lab_menu.h"

#include "main/lab.h"
#include "main/record/record.h"
#include "main/settings.h"
#include "main/ui/pages/pages.h"

namespace tm {
namespace ui {
    using namespace pages;

    static u8* values()
    {
        return reinterpret_cast<u8*>(&main::settings());
    }

    static const u8 kCategoryPages[kCategoryCount] = {
        P_GENERAL, P_SCENARIOS, P_CPU, P_RECORDING, P_DISPLAY, P_OSD_MENU, P_STAGE_CAST
    };

    static const char* const kTabLabels[kCategoryCount] = {
        "Lab", "Scenarios", "CPU", "Recording", "Display", "OSDs", "Stage/Cast"
    };

    static const MenuAction kRailUtilities[] = {
        {"Reset Settings", lab::g_resetLabel, lab::resetAllPressed},
        {"Brawl Training", NULL, lab::openTrainingMenu},
        {"Return to CSS", NULL, lab::exitMatch}
    };

    static const MenuDef kLabMenu = {
        kPages, P_COUNT, values,
        kCategoryCount, kCategoryPages, kTabLabels,
        static_cast<u8>(sizeof(kRailUtilities) / sizeof(kRailUtilities[0])), kRailUtilities
    };

    const MenuDef& labMenu()
    {
        return kLabMenu;
    }

    void clampSettings()
    {
        clampAll(kLabMenu);
    }

    void applyMenuDefaults()
    {
        defaultAll(kLabMenu);
    }

    bool applyMenuDefaultOption(int pageId, int row)
    {
        if (static_cast<u32>(pageId) < P_COUNT)
        {
            const Page& p = *kPages[pageId];
            if (static_cast<u32>(row) < p.count)
            {
                return defaultOption(kLabMenu, p.options[row]);
            }
        }
        return false;
    }

    bool applyMenuDefaultPage(int pageId)
    {
        return defaultPage(kLabMenu, pageId);
    }

    void applyMenuDefaultRange(u16 offset, u16 size)
    {
        defaultRange(kLabMenu, offset, size);
    }
}
}
