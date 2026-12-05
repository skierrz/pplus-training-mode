#pragma once

#include <stddef.h>
#include <types.h>

#include "main/settings.h"
#include "main/ui/menu.h"
#include "main/ui/pages/pages.h"
#include "main/ui/style.h"

namespace tm {
namespace ui {
namespace menu_detail {
    enum SoloChoiceKind {
        kSoloNone = 0,
        kSoloWho,
        kSoloModels,
        kSoloP1Target
    };

    // Budgeted 24-byte lab menu motion state (<= 28 B): 8f open, 4f non-blocking
    // exit, chase60 gold bar glide & list scroll, 7f enter / 5f exit lateral slide + fade, 4f L/R nudge.
    struct MenuAnim {
        float barY;
        float scrollY;
        u8 openTick;
        u8 closeTick;
        u8 nudgeTick;
        s8 nudgeDir;
        u8 slideTick;
        u8 slideMax;
        s8 slideDir;
        u8 lastPage;
        u8 lastDepth;
        u8 lastRail;
        u8 valid;
        u8 hasScroll;
    };

    struct RailUtilSlot {
        const char* name;
        const char* label;
        void (*onSelect)();
        u8 descRow;
        bool isCredits;
        bool isExit;
    };

    enum { kMaxRailUtils = 6 };

    struct MenuCoreState {
        union {
            u32 align;
            u8 bytes[kScratchBytes];
        } scratchBuf;
        MenuAnim anim;
        const MenuScope* scope;
        int activeRow;
        u8 pageId;
        bool rail;
        bool allowShowInactive;
    };

    extern MenuCoreState g_menuCore;

    static inline bool soloValueOn(SoloChoiceKind kind, int v)
    {
        return kind == kSoloP1Target ? (v == 1) : ((v & 1) != 0);
    }

    static inline bool allowShowInactive(const MenuDef& def, int pageId)
    {
        return g_showInactiveRows && (def.categoryCount == 0 || pageId == pages::P_STAGE_CAST);
    }

    static inline const Page& pageAt(const MenuDef& def, int id)
    {
        return *def.pages[id];
    }

    static inline bool isTabsStyle(const MenuDef& def)
    {
        return def.categoryCount > 0 && main::settings().controls.menuStyle == main::kMenuStyleTabs;
    }

    static inline bool isRailStyle(const MenuDef& def)
    {
        return def.categoryCount > 0 && main::settings().controls.menuStyle != main::kMenuStyleTabs;
    }

    static inline int visibleRowLimit(const MenuDef& def, const MenuState& state)
    {
        return (isTabsStyle(def) && state.depth > 0) ? style::kLabSubVisibleRows : style::kLabVisibleRows;
    }

    static inline bool isDamageOption(int pageId, const Option& o)
    {
        return o.kind == kKindInt && (o.flags & kFlagScratch) == 0
               && ((pageId == pages::P_GENERAL && o.offset == offsetof(main::Settings, general.playerPercent))
                   || (pageId == pages::P_CPU && o.offset == offsetof(main::Settings, cpu.percent)));
    }

    SoloChoiceKind soloChoiceKind(const MenuDef& def, const Option& o);
    int clampTo(const Option& o, int v);
    const char* choiceLabel(const Option& o, int idx);
    bool hidden(const Option& o);
    bool selectable(const Option& o);
    bool active(const Option& o);
    int nearestSelectable(const Page& p, int from);
    void fixScroll(const Page& p, u8 cur, u8& scroll, int visRows);
    bool scopedOsdMode(u8& activeDrill, u8& activeScenario);
    bool isOsdToggleOption(const MenuDef& def, const Option& o, int& bit);
    bool isOsdPresetOption(const MenuDef& def, const Option& o);
    const char* osdScopeSubtitle(const MenuDef& def, u8 pageId);
    bool optionCanReset(const MenuDef& def, const Option& o);
    int collectRailUtils(const MenuDef& def, RailUtilSlot* out);
    bool resettableOption(const Option& o);
    bool optionHighlighted(const MenuDef& def, int pageId, const Option& o);
    bool pageHasResettableOptions(const MenuDef& def, int pageId);
    bool pageHasOverride(const MenuDef& def, int pageId);
    bool unavailableLabel(const char* s);
}
}
}
