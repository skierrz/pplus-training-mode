#include "main/ui/lab_menu.h"

#include <string.h>

#include "main/cpu/options.h"
#include "main/lab.h"
#include "main/record/record.h"
#include "main/settings.h"
#include "main/ui/pages/page_strings.h"
#include "main/ui/pages/pages.h"
#ifdef __MWERKS__
#include "shared/game/heap.h"
#endif

namespace tm {
namespace ui {
    using namespace pages;

    static u8* values()
    {
        return reinterpret_cast<u8*>(&main::settings());
    }

    static const u8 kCategoryPages[kCategoryCount] = {
        P_GENERAL, P_CPU, P_RECORDING, P_DISPLAY, P_OSD_MENU, P_STAGE_CAST, P_CONTROLS
    };

    static const char* const kTabLabels[kCategoryCount] = {
        "Lab", "CPU", "Recording", "Display", "OSDs", "Stage & Cast", "Controls"
    };

    static const MenuAction kRailUtilities[] = {
        {"Brawl Training", NULL, lab::openTrainingMenu},
        {"Credits", NULL, lab::openCreditsModal},
        {"Return to Mode Select", NULL, lab::exitMatch}
    };

    static MenuDef s_labMenu = {
        kPages, P_COUNT, values,
        kCategoryCount, kCategoryPages, kTabLabels,
        static_cast<u8>(sizeof(kRailUtilities) / sizeof(kRailUtilities[0])), kRailUtilities
    };

    struct StopEscapeBuf {
        Option rows[kGeneralRowCount + 1];
        Page page;
        const Page* pages[P_COUNT];
    };
#ifdef __MWERKS__
    static StopEscapeBuf* s_stopBuf = NULL;
#else
    static StopEscapeBuf s_stopBufStatic;
    static StopEscapeBuf* s_stopBuf = &s_stopBufStatic;
#endif

    static void onStopEscapeRow()
    {
        if (cpu::moveCpuActive())
        {
            cpu::moveCpuToggle();
        }
        else if (cpu::freezeCpuActive())
        {
            cpu::freezeCpuToggle();
        }
        else if (record::stopEscapeKind() != record::kStopNone)
        {
            record::stopPlayback();
        }
        syncStopEscapeRow();
    }

    const MenuDef& labMenu()
    {
        return s_labMenu;
    }

#pragma force_active on
    bool hasStopEscapeRow()
    {
        return s_stopBuf != NULL && s_labMenu.pages == s_stopBuf->pages;
    }

    bool syncStopEscapeRow()
    {
        if (s_labMenu.pages != kPages && !hasStopEscapeRow())
        {
            return false;
        }
        const char* stopLabel = NULL;
        if (cpu::moveCpuActive())
        {
            stopLabel = "Stop Move CPU";
        }
        else if (cpu::freezeCpuActive())
        {
            stopLabel = "Stop Freeze CPU";
        }
        else
        {
            int recStop = record::stopEscapeKind();
            if (recStop == record::kStopRecording)
            {
                stopLabel = "Stop Recording";
            }
            else if (recStop == record::kStopCpuControl)
            {
                stopLabel = "Stop CPU Control";
            }
            else if (recStop == record::kStopPlayback)
            {
                stopLabel = "Stop Playback";
            }
        }
        if (stopLabel == NULL || kGeneral.options == NULL || kGeneral.count == 0
            || kGeneral.count > kGeneralRowCount)
        {
            if (hasStopEscapeRow())
            {
                s_labMenu.pages = kPages;
            }
            return false;
        }
#ifdef __MWERKS__
        if (s_stopBuf == NULL)
        {
            s_stopBuf = static_cast<StopEscapeBuf*>(game::allocNetworkZero(static_cast<u32>(sizeof(StopEscapeBuf))));
            if (s_stopBuf == NULL)
            {
                return false;
            }
        }
#endif
        memset(&s_stopBuf->rows[0], 0, sizeof(Option));
        s_stopBuf->rows[0].kind = kKindFunc;
        s_stopBuf->rows[0].name = stopLabel;
        s_stopBuf->rows[0].onChange = onStopEscapeRow;
        memcpy(&s_stopBuf->rows[1], kGeneral.options, static_cast<size_t>(kGeneral.count) * sizeof(Option));
        s_stopBuf->page.title = kGeneral.title;
        s_stopBuf->page.options = s_stopBuf->rows;
        s_stopBuf->page.count = static_cast<u8>(kGeneral.count + 1);
        memcpy(s_stopBuf->pages, kPages, sizeof(s_stopBuf->pages));
        s_stopBuf->pages[P_GENERAL] = &s_stopBuf->page;
        s_labMenu.pages = s_stopBuf->pages;
        return true;
    }

    void setLabMenuPages(const Page* const* pages, u8 pageCount)
    {
        if (pages != NULL && pageCount > 0 && pageCount <= kMaxPages)
        {
            s_labMenu.pages = pages;
            s_labMenu.pageCount = pageCount;
        }
        else
        {
            s_labMenu.pages = kPages;
            s_labMenu.pageCount = P_COUNT;
        }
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
        s_labMenu.pages = kPages;
        s_labMenu.pageCount = P_COUNT;
        s_labMenu.categoryCount = kCategoryCount;
        s_labMenu.categoryPages = kCategoryPages;
        s_labMenu.tabLabels = kTabLabels;
        s_labMenu.utilityCount = static_cast<u8>(sizeof(kRailUtilities) / sizeof(kRailUtilities[0]));
        s_labMenu.utilities = kRailUtilities;
    }

    void labMenuDetach()
    {
        resetLabMenuLayout();
#ifdef __MWERKS__
        game::freeNetworkSlot(reinterpret_cast<void**>(&s_stopBuf));
#endif
    }
#pragma force_active reset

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
        if (static_cast<u32>(pageId) < s_labMenu.pageCount)
        {
            const Page& p = *s_labMenu.pages[pageId];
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
