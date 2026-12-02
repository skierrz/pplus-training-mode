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
        {"Credits", NULL, lab::openCreditsModal},
        {"Return to Mode Select", NULL, lab::exitMatch}
    };

    static MenuDef s_labMenu = {
        kPages, P_COUNT, values,
        kCategoryCount, kCategoryPages, kTabLabels,
        static_cast<u8>(sizeof(kRailUtilities) / sizeof(kRailUtilities[0])), kRailUtilities
    };

    const MenuDef& labMenu()
    {
        return s_labMenu;
    }

    void setLabMenuLayout(u8 categoryCount, const u8* categoryPages, const char* const* tabLabels, u8 utilityCount,
                          const MenuAction* utilities)
    {
        s_labMenu.categoryCount = categoryCount;
        s_labMenu.categoryPages = categoryPages;
        s_labMenu.tabLabels = tabLabels;
        s_labMenu.utilityCount = utilityCount;
        s_labMenu.utilities = utilities;
    }

    void resetLabMenuLayout()
    {
        s_labMenu.categoryCount = kCategoryCount;
        s_labMenu.categoryPages = kCategoryPages;
        s_labMenu.tabLabels = kTabLabels;
        s_labMenu.utilityCount = static_cast<u8>(sizeof(kRailUtilities) / sizeof(kRailUtilities[0]));
        s_labMenu.utilities = kRailUtilities;
    }

    void clampSettings()
    {
        clampAll(s_labMenu);
    }

    void applyMenuDefaults()
    {
        defaultAll(s_labMenu);
    }

    bool applyMenuDefaultOption(int pageId, int row)
    {
        if (static_cast<u32>(pageId) < P_COUNT)
        {
            const Page& p = *kPages[pageId];
            if (static_cast<u32>(row) < p.count)
            {
                return defaultOption(s_labMenu, p.options[row]);
            }
        }
        return false;
    }

    bool applyMenuDefaultPage(int pageId)
    {
        return defaultPage(s_labMenu, pageId);
    }

    void applyMenuDefaultRange(u16 offset, u16 size)
    {
        defaultRange(s_labMenu, offset, size);
    }
}
}
