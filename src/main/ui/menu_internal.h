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

    // Budgeted 28-byte lab menu motion state (<= 28 B): 8f open, 4f non-blocking
    // exit, chase60 gold bar glide & list scroll, 7f enter / 5f exit lateral slide + fade,
    // 4f L/R nudge, plus P+TMM Crisp Wall-Tap (5f +2px->0px dead-stop + 7f amber arrow flash).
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
        u8 wallTapTick;
        s8 wallDir;
        u8 wallFlashTick;
        u8 animPad;
    };
    TM_STATIC_ASSERT(sizeof(MenuAnim) <= 28, tm_menu_anim_within_28b);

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
        bool audioAuditioned;
    };

    extern MenuCoreState g_menuCore;

    static inline bool soloValueOn(SoloChoiceKind kind, int v)
    {
        return kind == kSoloP1Target ? (v == 1) : ((v & 1) != 0);
    }

    bool allowShowInactive(const MenuDef& def, int pageId);

    static inline const Page& pageAt(const MenuDef& def, int id)
    {
        int safeId = (id >= 0 && id < static_cast<int>(def.pageCount) && def.pages[id] != NULL) ? id : 0;
        return *def.pages[safeId];
    }

    bool isTabsStyle(const MenuDef& def);
    bool isRailStyle(const MenuDef& def);
    int visibleRowLimit(const MenuDef& def, const MenuState& state);

    static inline bool isDamageOption(int pageId, const Option& o)
    {
        return o.kind == kKindInt && (o.flags & kFlagScratch) == 0
               && (((pageId == pages::P_GENERAL || pageId >= pages::P_COUNT)
                    && o.offset == offsetof(main::Settings, general.playerPercent))
                   || ((pageId == pages::P_CPU || pageId >= pages::P_COUNT)
                       && o.offset == offsetof(main::Settings, cpu.percent)));
    }

    static inline int intOptionMin(const Option& o)
    {
        return (o.flags & kFlagSigned) ? static_cast<int>(static_cast<s8>(o.min)) : static_cast<int>(o.min);
    }

    static inline bool isWideIntOption(const Option& o)
    {
        return o.kind == kKindInt && (static_cast<int>(o.max) - intOptionMin(o)) >= 30;
    }

    SoloChoiceKind soloChoiceKind(const MenuDef& def, const Option& o);
    int scopedChoiceValue(const MenuDef& def, const Option& o, int rawV);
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
    int collectRailUtils(const MenuDef& def, RailUtilSlot* out);
    bool optionHighlighted(const MenuDef& def, int pageId, const Option& o);
    void optionAtEdges(const MenuDef& def, const Option& o, bool& atMin, bool& atMax);
    bool pageHasOverride(const MenuDef& def, int pageId);
    bool unavailableLabel(const char* s);
}
}
}
