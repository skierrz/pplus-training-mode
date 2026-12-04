#include "main/ui/menu.h"

#include <stddef.h>
#include <cstdio>
#include <string.h>
#include <gf/gf_pad_status.h>

#include "main/cpu/lab_data.h"
#include "main/cpu/options.h"
#include "main/extra.h"
#include "main/game/code_menu.h"
#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/lab.h"
#include "main/record/record.h"
#include "main/settings.h"
#include "main/ui/menu_theme_core.h"
#include "main/ui/pages/olimar.h"
#include "main/ui/pages/pages.h"
#include "main/ui/pages/scenarios.h"
#include "main/ui/style.h"
#include "main/ui/suggested_osds.h"
#include "shared/game/menu_sound.h"
#include "shared/log.h"

namespace tm {
namespace ui {
    using namespace style;

    static int s_activeRow = 0;
    static union {
        u32 align;
        u8 bytes[kScratchBytes];
    } s_scratchBuf;
    static u8* const s_scratch = s_scratchBuf.bytes;
    static bool s_rail = false;
    static bool s_allowShowInactive = false;
    static u8 s_pageId = 0;
    static const MenuScope* s_scope = NULL;
    bool g_menuQuiet = false;
    bool g_showInactiveRows = false;

#pragma force_active on
    void setMenuScope(const MenuScope* scope)
    {
        s_scope = scope;
    }

    const MenuScope* menuScope()
    {
        return s_scope;
    }
#pragma force_active reset

    enum SoloChoiceKind {
        kSoloNone = 0,
        kSoloWho,
        kSoloModels,
        kSoloP1Target
    };

    static bool isLabMenu(const MenuDef& def);

    static SoloChoiceKind soloChoiceKind(const MenuDef& def, const Option& o)
    {
        if (s_scope == NULL || !s_scope->soloP1Values || !isLabMenu(def) || o.kind != kKindChoice
            || (o.flags & kFlagScratch) != 0)
        {
            return kSoloNone;
        }
        u16 off = o.offset;
        if (off == static_cast<u16>(offsetof(main::Settings, display.inputViewer))
            || off == static_cast<u16>(offsetof(main::Settings, display.hitboxes))
            || off == static_cast<u16>(offsetof(main::Settings, display.heatmap))
            || off == static_cast<u16>(offsetof(main::Settings, display.grabVisualizer)))
        {
            return kSoloWho;
        }
        if (off == static_cast<u16>(offsetof(main::Settings, display.models)))
        {
            return kSoloModels;
        }
        if (off == static_cast<u16>(offsetof(main::Settings, display.psaInspector))
            || off == static_cast<u16>(offsetof(main::Settings, general.actionLog)))
        {
            return kSoloP1Target;
        }
        return kSoloNone;
    }

    static bool soloValueOn(SoloChoiceKind kind, int v)
    {
        return kind == kSoloP1Target ? (v == 1) : ((v & 1) != 0);
    }

    static bool allowShowInactive(const MenuDef& def, int pageId)
    {
        return g_showInactiveRows && (def.categoryCount == 0 || pageId == pages::P_STAGE_CAST);
    }
#ifdef __MWERKS__
    u8 g_counterAvailMask = 0;
#endif

    void menuSound(int id)
    {
        if (!g_menuQuiet)
        {
            TM_LOG("ui: sound %d (handle %d)\n", id, game::playMenuSound(id));
        }
    }

    // Only the extra module calls it: kept from the linker's stripping.
#pragma force_active on
    u8* menuScratch()
    {
        return s_scratch;
    }
#pragma force_active reset

    static u8* valueAt(const MenuDef& def, const Option& o)
    {
        return ((o.flags & kFlagScratch) ? s_scratch : def.values()) + o.offset;
    }

    int activeRow()
    {
        return s_activeRow;
    }

    static const Page& pageAt(const MenuDef& def, int id)
    {
        return *def.pages[id];
    }

    static bool isTabsStyle(const MenuDef& def)
    {
        return def.categoryCount > 0 && main::settings().controls.menuStyle == main::kMenuStyleTabs;
    }

    static bool isRailStyle(const MenuDef& def)
    {
        return def.categoryCount > 0 && main::settings().controls.menuStyle != main::kMenuStyleTabs;
    }

    static int visibleRowLimit(const MenuDef& def, const MenuState& state)
    {
        return (isTabsStyle(def) && state.depth > 0) ? kLabSubVisibleRows : kLabVisibleRows;
    }

    int currentPage(const MenuState& state)
    {
        return state.stack[state.depth];
    }

    const Option* currentOption(const MenuDef& def, const MenuState& state)
    {
        int id = currentPage(state);
        const Page& p = pageAt(def, id);
        return state.cursor[id] < p.count ? &p.options[state.cursor[id]] : NULL;
    }

    int optionValue(const MenuDef& def, const Option& o)
    {
        if (o.flags & kFlagUnavailable)
        {
            return o.def;
        }
        const u8* p = valueAt(def, o);
        if (o.flags & kFlagBit)
        {
            return (*p & static_cast<u8>(o.min)) != 0 ? 1 : 0;
        }
        if (o.flags & kFlagHalf)
        {
            u16 v = *reinterpret_cast<const u16*>(p);
            return (o.flags & kFlagSigned) ? static_cast<s16>(v) : v;
        }
        return (o.flags & kFlagSigned) ? static_cast<s8>(*p) : *p;
    }

    void setOptionValue(const MenuDef& def, const Option& o, int value)
    {
        if (o.flags & kFlagUnavailable)
        {
            return;
        }
        u8* p = valueAt(def, o);
        if (o.flags & kFlagBit)
        {
            u8 mask = static_cast<u8>(o.min);
            if (value != 0)
            {
                *p |= mask;
            }
            else
            {
                *p &= static_cast<u8>(~mask);
            }
            return;
        }
        if (o.flags & kFlagHalf)
        {
            *reinterpret_cast<u16*>(p) = static_cast<u16>(value);
        }
        else
        {
            *p = static_cast<u8>(value);
        }
    }

    bool hasValue(const Option& o)
    {
        return static_cast<u32>(o.kind - kKindChoice) <= (kKindToggle - kKindChoice);
    }

    static bool stored(const Option& o)
    {
        return hasValue(o) && !(o.flags & kFlagUnavailable);
    }

    static int clampTo(const Option& o, int v)
    {
        int lo = 0;
        int hi = 1;
        if (!(o.flags & kFlagBit))
        {
            if (o.kind == kKindInt)
            {
                lo = (o.flags & kFlagSigned) ? static_cast<int>(static_cast<s8>(o.min)) : static_cast<int>(o.min);
            }
            if (o.kind != kKindToggle)
            {
                hi = o.max;
            }
        }
        return v < lo ? lo : (v > hi ? hi : v);
    }

    static void forEachStored(const MenuDef& def, bool reset)
    {
        for (int pg = 0; pg < def.pageCount; pg++)
        {
            const Page& p = *def.pages[pg];
            for (int i = 0; i < p.count; i++)
            {
                const Option& o = p.options[i];
                if (stored(o))
                {
                    int v = reset ? o.def : optionValue(def, o);
                    if (!reset && !(o.flags & kFlagScratch)
                        && o.offset == offsetof(main::Settings, stageOptions.platformMode))
                    {
                        int hi = main::kStagePlatMaxChoices - 1;
                        setOptionValue(def, o, v < 0 ? 0 : (v > hi ? hi : v));
                    }
                    else
                    {
                        setOptionValue(def, o, clampTo(o, v));
                    }
                }
            }
        }
    }

    void clampAll(const MenuDef& def)
    {
        forEachStored(def, false);
    }

    void defaultAll(const MenuDef& def)
    {
        forEachStored(def, true);
        g_showInactiveRows = false;
        s_scratch[kShowInactiveScratchOffset] = 0;
    }

    static bool hiddenByScope(int pageId, const Option& o)
    {
        if (s_scope == NULL)
        {
            return false;
        }
        if (o.kind == kKindMenu && o.max >= 0 && o.max < 64)
        {
            u32 pg = static_cast<u32>(o.max);
            u32 mask = pg < 32u ? s_scope->hiddenPagesLo : s_scope->hiddenPagesHi;
            if ((mask & (1u << (pg & 31u))) != 0u)
            {
                return true;
            }
        }
        if (o.kind == kKindFunc && o.onChange != NULL)
        {
            if (s_scope->hideBrawlTraining && o.onChange == lab::openTrainingMenu)
            {
                return true;
            }
            if (s_scope->hideCredits && o.onChange == lab::openCreditsModal)
            {
                return true;
            }
            if (s_scope->hideResetSettings && o.onChange == lab::resetAllPressed)
            {
                return true;
            }
        }
        return s_scope->hideOption != NULL && s_scope->hideOption(static_cast<u8>(pageId), o);
    }

#pragma dont_inline on
    bool defaultOption(const MenuDef& def, const Option& o)
    {
        if (!stored(o) || (o.flags & kFlagScratch))
        {
            return false;
        }
        setOptionValue(def, o, clampTo(o, o.def));
        return true;
    }

    static void defaultInPages(const MenuDef& def, int pg, int endPg, u32 start, u32 end, bool respectScope)
    {
        for (; pg < endPg; pg++)
        {
            const Page& p = *def.pages[pg];
            for (int i = 0; i < p.count; i++)
            {
                const Option& o = p.options[i];
                if (respectScope && s_scope != NULL
                    && (hiddenByScope(pg, o)
                        || ((o.flags & kFlagHideWhenDisabled) != 0 && o.enabled != NULL && !o.enabled())))
                {
                    continue;
                }
                u32 off = o.offset;
                u32 width = (o.flags & kFlagHalf) ? 2u : 1u;
                if (off >= start && off + width <= end)
                {
                    SoloChoiceKind sk = respectScope ? soloChoiceKind(def, o) : kSoloNone;
                    if (sk != kSoloNone)
                    {
                        int v = optionValue(def, o);
                        setOptionValue(def, o, (sk == kSoloModels) ? (v | 1) : (sk == kSoloWho ? (v & ~1) : 0));
                    }
                    else
                    {
                        defaultOption(def, o);
                    }
                }
            }
        }
    }
#pragma dont_inline reset

    bool defaultPage(const MenuDef& def, int pageId)
    {
        if (static_cast<u32>(pageId) >= def.pageCount)
        {
            return false;
        }
        defaultInPages(def, pageId, pageId + 1, 0, 0x20000u, true);
        return true;
    }

    void defaultRange(const MenuDef& def, u16 offset, u16 size)
    {
        defaultInPages(def, 0, def.pageCount, offset, static_cast<u32>(offset) + size, false);
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static const char* choiceLabel(const Option& o, int idx)
    {
#ifdef __MWERKS__
        if (o.min != 0)
        {
            const char* p = static_cast<const char*>(o.data);
            while (idx > 0)
            {
                while (*p++ != '\0') {}
                idx--;
            }
            return p;
        }
#endif
        return static_cast<const char* const*>(o.data)[idx];
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // Rows omitted while unused, Rail-only-duplicate utilities, dynamically
    // compacted while disabled, or filtered out by the active MenuScope.
    static bool hidden(const Option& o)
    {
        if ((o.flags & kFlagHidden) && o.name == NULL)
        {
            return true;
        }
        if (s_rail && (o.flags & kFlagTabsOnly) != 0)
        {
            return true;
        }
        if (hiddenByScope(s_pageId, o))
        {
            return true;
        }
        return !s_allowShowInactive && (o.flags & kFlagHideWhenDisabled) != 0 && o.enabled != NULL && !o.enabled();
    }

    static bool selectable(const Option& o)
    {
        if (hidden(o))
        {
            return false;
        }
        bool disabled = o.enabled != NULL && !o.enabled();
        if (disabled && !(s_allowShowInactive && (o.flags & kFlagHideWhenDisabled) != 0))
        {
            return false;
        }
        return !(kSkipUnavailableRows && (o.flags & kFlagUnavailable));
    }

    // Its value can change / A does something.
    static bool active(const Option& o)
    {
        return selectable(o) && (o.enabled == NULL || o.enabled()) && !(o.flags & kFlagUnavailable);
    }

    static int nextRow(const Page& p, int from, int dir)
    {
        for (int i = from + dir; i >= 0 && i < p.count; i += dir)
        {
            if (selectable(p.options[i]))
            {
                return i;
            }
        }
        return -1;
    }

    static int nearestSelectable(const Page& p, int from)
    {
        if (from >= 0 && from < p.count && selectable(p.options[from]))
        {
            return from;
        }
        int back = nextRow(p, from < p.count ? from : p.count, -1);
        if (back >= 0)
        {
            return back;
        }
        int fwd = nextRow(p, from >= 0 ? from : -1, 1);
        return fwd >= 0 ? fwd : (from >= 0 && from < p.count ? from : 0);
    }

    static int visibleCount(const Page& p)
    {
        int n = 0;
        for (int i = 0; i < p.count; i++)
        {
            if (!hidden(p.options[i]))
            {
                n++;
            }
        }
        return n;
    }

    static int visibleOrdinal(const Page& p, int rawIdx)
    {
        int ord = 0;
        for (int i = 0; i < rawIdx && i < p.count; i++)
        {
            if (!hidden(p.options[i]))
            {
                ord++;
            }
        }
        return ord;
    }

    static void fixScroll(const Page& p, u8 cur, u8& scroll, int visRows);

    static void enterPage(MenuState& state, const MenuDef& def, int id)
    {
        if (id == pages::P_OLIMAR)
        {
            pages::olimarSyncFromSettings();
        }
        else if (id == pages::P_OSD_MENU)
        {
            pages::osdSyncSaveLabel();
        }
        s_rail = isRailStyle(def);
        s_pageId = static_cast<u8>(id);
        s_allowShowInactive = allowShowInactive(def, id);
        const Page& p = pageAt(def, id);
        int first = nextRow(p, -1, 1);
        state.cursor[id] = static_cast<u8>(first < 0 ? 0 : first);
        state.scroll[id] = 0;
        fixScroll(p, state.cursor[id], state.scroll[id], kLabVisibleRows);
    }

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
    static MenuAnim s_anim;
    // Post-wrap Sidebar hold-repeat detent: wraps immediately on the first hit,
    // pauses ~24 frames (~0.40s) on the first wrapped item while held, and clears
    // immediately on release so discrete taps (e.g. Start -> Up -> A) have zero delay.
    enum { kRailWrapDetentFrames = 24 };
    static u8 s_railWrapDetent = 0;
    static s8 s_railWrapDir = 0;

    static inline void clearRailWrapDetent()
    {
        s_railWrapDetent = 0;
        s_railWrapDir = 0;
    }

    static inline void startPaneSlide(u8 frames, s8 dir)
    {
        s_anim.slideTick = frames;
        s_anim.slideMax = frames;
        s_anim.slideDir = dir;
    }

    void menuAnim(bool open)
    {
        s_anim.openTick = open ? 8 : 0;
        s_anim.closeTick = open ? 0 : 4;
        if (open)
        {
            clearRailWrapDetent();
            s_anim.slideTick = 0;
            s_anim.slideMax = 0;
            s_anim.slideDir = 0;
            s_anim.nudgeTick = 0;
            s_anim.valid = 0;
            s_anim.hasScroll = 0;
        }
    }

    void menuReset(const MenuDef& def, MenuState& state)
    {
        memset(&s_anim, 0, sizeof(s_anim));
        clearRailWrapDetent();
        memset(&state, 0, sizeof(state));
        pages::clearResetDataConfirm();
        g_showInactiveRows = false;
        s_scratch[kShowInactiveScratchOffset] = 0;
        state.openStart = true;
        state.railFocus = isRailStyle(def);
        state.stack[0] = def.categoryCount > 0 ? def.categoryPages[0] : 0;
        enterPage(state, def, state.stack[0]);
    }

    // Keep the highlighted row at least kScrollMargin visible rows inside the
    // visible window, clamped at the top and bottom of the visible list.
    static void fixScroll(const Page& p, u8 cur, u8& scroll, int visRows)
    {
        int total = visibleCount(p);
        int s = scroll;
        if (total <= visRows)
        {
            s = 0;
        }
        else
        {
            int ord = visibleOrdinal(p, cur);
            if (ord - s < kScrollMargin)
            {
                s = ord - kScrollMargin;
            }
            if (ord - s > visRows - 1 - kScrollMargin)
            {
                s = ord - (visRows - 1 - kScrollMargin);
            }
            int last = total - visRows;
            s = s < 0 ? 0 : (s > last ? last : s);
        }
        scroll = static_cast<u8>(s);
    }

    static void switchCategory(const MenuDef& def, MenuState& state, u8 cat, bool keepRailFocus)
    {
        for (int d = 0; d <= state.depth; d++)
        {
            u8 left = state.stack[d];
            state.cursor[left] = 0;
            state.scroll[left] = 0;
        }
        state.category = cat;
        state.depth = 0;
        u8 pageId = def.categoryPages[cat];
        state.stack[0] = pageId;
        state.railCursor = cat;
        state.railFocus = keepRailFocus;
        state.resetConfirmPage = 0;
        enterPage(state, def, pageId);
    }

    static bool isLabMenu(const MenuDef& def)
    {
#ifdef __MWERKS__
        (void)def;
        return true;
#else
        return def.values != NULL && def.values() == reinterpret_cast<u8*>(&main::settings());
#endif
    }

    static bool scopedOsdMode(u8& activeDrill, u8& activeScenario)
    {
        if (s_scope != NULL && s_scope->directGlobalOsds)
        {
            activeDrill = 0;
            activeScenario = 0;
            return false;
        }
        bool extraReady = main::extraLoaded();
        activeDrill = extraReady ? pages::practiceMenuState()->activeDrill : 0;
        activeScenario = extraReady ? pages::scenarioMenuState()->preset : 0;
        return drillOsdSlot(activeDrill, activeScenario) >= 0;
    }

    static bool isOsdToggleOption(const MenuDef& def, const Option& o, int& bit)
    {
        if (!isLabMenu(def) || o.kind != kKindToggle || (o.flags & kFlagScratch) != 0)
        {
            bit = -1;
            return false;
        }
        bit = osdBitForOffset(o.offset);
        return bit >= 0;
    }

    static bool isOsdPresetOption(const MenuDef& def, const Option& o)
    {
        return isLabMenu(def) && o.kind == kKindChoice && (o.flags & kFlagScratch) == 0
               && o.offset == static_cast<u16>(offsetof(main::Settings, osd.preset));
    }

    static const char* osdScopeSubtitle(const MenuDef& def, u8 pageId)
    {
        if (!isLabMenu(def) || (pageId != pages::P_OSD_MENU && pageId != pages::P_OSD_INDIVIDUAL))
        {
            return NULL;
        }
        u8 dr = 0, sc = 0;
        if (!scopedOsdMode(dr, sc))
        {
            return NULL;
        }
        return dr != 0 ? "Drill OSDs - Lab unchanged" : "Scenario OSDs - Lab unchanged";
    }

    static bool optionCanReset(const MenuDef& def, const Option& o)
    {
        if (!stored(o) || (o.flags & kFlagScratch) != 0)
        {
            return false;
        }
        u8 dr = 0, sc = 0;
        int bit = -1;
        if (isOsdToggleOption(def, o, bit) && scopedOsdMode(dr, sc))
        {
            int slot = drillOsdSlot(dr, sc);
            const main::DrillOsdSlot& d = main::settings().drillOsds.slots[slot];
            return ((d.addedMask | d.mutedMask) & (1u << bit)) != 0u;
        }
        if (isOsdPresetOption(def, o) && scopedOsdMode(dr, sc))
        {
            int slot = drillOsdSlot(dr, sc);
            const main::DrillOsdSlot& d = main::settings().drillOsds.slots[slot];
            return (d.addedMask | d.mutedMask) != 0u;
        }
        SoloChoiceKind sk = soloChoiceKind(def, o);
        if (sk != kSoloNone)
        {
            bool on = soloValueOn(sk, optionValue(def, o));
            return sk == kSoloModels ? !on : on;
        }
        return optionValue(def, o) != o.def;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    struct RailUtilSlot {
        const char* name;
        const char* label;
        void (*onSelect)();
        u8 descRow;
        bool isCredits;
        bool isExit;
    };

    enum { kMaxRailUtils = 6 };

    static int collectRailUtils(const MenuDef& def, RailUtilSlot* out)
    {
        const bool labDef = isLabMenu(def);
        const bool hideTrain = labDef && s_scope != NULL && s_scope->hideBrawlTraining;
        const bool hideReset = labDef && s_scope != NULL && s_scope->hideResetSettings;
        const bool showCredits = labDef && (s_scope == NULL || !s_scope->hideCredits)
                                 && main::extraCredits(main::kCreditsAvailable) != 0u;
        int n = 0;
        bool hasExit = false;
        bool sawCredits = false;
        RailUtilSlot exitSlot;
        memset(&exitSlot, 0, sizeof(exitSlot));

        for (u8 i = 0; i < def.utilityCount && n < kMaxRailUtils; i++)
        {
            const MenuAction& a = def.utilities[i];
            if (labDef && a.onSelect == lab::openTrainingMenu && hideTrain)
            {
                continue;
            }
            if (labDef && a.onSelect == lab::resetAllPressed && hideReset)
            {
                continue;
            }
            if (labDef && a.onSelect == lab::openCreditsModal)
            {
                sawCredits = true;
                if (!showCredits)
                {
                    continue;
                }
            }
            RailUtilSlot s;
            s.name = a.name;
            s.label = a.label;
            s.onSelect = a.onSelect;
            s.isCredits = labDef && a.onSelect == lab::openCreditsModal;
            s.isExit = labDef && a.onSelect == lab::exitMatch;
            if (a.onSelect == lab::resetAllPressed) s.descRow = 7u;
            else if (a.onSelect == lab::openTrainingMenu) s.descRow = 8u;
            else if (a.onSelect == lab::exitMatch) s.descRow = 9u;
            else if (a.onSelect == lab::openCreditsModal) s.descRow = 10u;
            else s.descRow = static_cast<u8>(7 + i);

            if (s.isExit && !hasExit)
            {
                exitSlot = s;
                hasExit = true;
            }
            else if (out != NULL)
            {
                out[n++] = s;
            }
            else
            {
                n++;
            }
        }
        if (showCredits && !sawCredits && n < kMaxRailUtils)
        {
            if (out != NULL)
            {
                RailUtilSlot& c = out[n];
                c.name = "Credits";
                c.label = NULL;
                c.onSelect = lab::openCreditsModal;
                c.descRow = 10u;
                c.isCredits = true;
                c.isExit = false;
            }
            n++;
        }
        if (hasExit && n < kMaxRailUtils)
        {
            if (out != NULL)
            {
                out[n] = exitSlot;
            }
            n++;
        }
        return n;
    }

    static int railUtilCount(const MenuDef& def)
    {
        return collectRailUtils(def, NULL);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static bool resettableOption(const Option& o)
    {
        return stored(o) && (o.flags & kFlagScratch) == 0 && active(o);
    }

    static bool optionHighlighted(const MenuDef& def, int pageId, const Option& o);

#pragma dont_inline on
    static bool scanPage(const MenuDef& def, int pageId, bool overrides, u8 depth)
    {
        if (static_cast<u32>(pageId) >= def.pageCount || depth >= 3)
        {
            return false;
        }
        if (!overrides && pageId == pages::P_CPU_COUNTERS && isLabMenu(def)
            && main::settings().cpu.options.control == cpu::kControlLab)
        {
            return true;
        }
        bool savedRail = s_rail;
        bool savedAllow = s_allowShowInactive;
        u8 savedPageId = s_pageId;
        s_rail = isRailStyle(def);
        s_pageId = static_cast<u8>(pageId);
        s_allowShowInactive = allowShowInactive(def, pageId);
        const Page& p = pageAt(def, pageId);
        bool found = false;
        for (int i = 0; i < p.count; i++)
        {
            const Option& o = p.options[i];
            if (overrides)
            {
                if (!active(o))
                {
                    continue;
                }
                if (o.kind == kKindMenu ? (o.max != pageId && o.max != pages::P_FIGHTER_SWAP
                                           && scanPage(def, o.max, true, static_cast<u8>(depth + 1)))
                                        : optionHighlighted(def, pageId, o))
                {
                    found = true;
                    break;
                }
            }
            else if (!hiddenByScope(pageId, o) && resettableOption(o))
            {
                found = true;
                break;
            }
        }
        s_rail = savedRail;
        s_allowShowInactive = savedAllow;
        s_pageId = savedPageId;
        return found;
    }

    static bool pageHasResettableOptions(const MenuDef& def, int pageId)
    {
        return scanPage(def, pageId, false, 0);
    }

    static bool resetMenuOption(const MenuDef& def, int pageId, int row)
    {
        const Page& p = pageAt(def, pageId);
        if (row < 0 || row >= p.count)
        {
            return false;
        }
        const Option& o = p.options[row];
        if (!resettableOption(o))
        {
            return false;
        }
        u8 dr = 0, sc = 0;
        int bit = -1;
        if (isOsdToggleOption(def, o, bit) && scopedOsdMode(dr, sc))
        {
            int slot = drillOsdSlot(dr, sc);
            u32 b = 1u << bit;
            main::DrillOsdSlot& d = main::settings().drillOsds.slots[slot];
            if (((d.addedMask | d.mutedMask) & b) == 0u)
            {
                return false;
            }
            d.addedMask &= ~b;
            d.mutedMask &= ~b;
            return true;
        }
        if (isOsdPresetOption(def, o) && scopedOsdMode(dr, sc))
        {
            int slot = drillOsdSlot(dr, sc);
            main::DrillOsdSlot& d = main::settings().drillOsds.slots[slot];
            if ((d.addedMask | d.mutedMask) == 0u)
            {
                return false;
            }
            resetDrillOsdSlot(main::settings(), dr, sc);
            return true;
        }
        SoloChoiceKind sk = soloChoiceKind(def, o);
        if (sk != kSoloNone)
        {
            int v = optionValue(def, o);
            int next = (sk == kSoloModels) ? (v | 1) : (sk == kSoloWho ? (v & ~1) : 0);
            if (next == v)
            {
                return false;
            }
            setOptionValue(def, o, next);
            if (o.onChange != NULL)
            {
                s_activeRow = row;
                o.onChange();
            }
            return true;
        }
        bool ok = isLabMenu(def) ? main::resetSettingsOption(pageId, row) : defaultOption(def, o);
        if (ok && o.onChange != NULL)
        {
            s_activeRow = row;
            o.onChange();
        }
        return ok;
    }

    static int stepPageReset(const MenuDef& def, MenuState& state, u8 targetPg, bool byOpt)
    {
        if (!pageHasResettableOptions(def, targetPg))
        {
            state.resetConfirmPage = 0;
            return -1;
        }
        if ((state.resetConfirmPage & 0x7Fu) != static_cast<u8>(targetPg + 1))
        {
            state.resetConfirmPage = static_cast<u8>((targetPg + 1) | (byOpt ? 0x80u : 0u));
            return game::kSoundMove;
        }
        state.resetConfirmPage = 0;
        if (isLabMenu(def))
        {
            u8 dr = 0, sc = 0;
            if ((targetPg == pages::P_OSD_INDIVIDUAL || targetPg == pages::P_OSD_MENU) && scopedOsdMode(dr, sc))
            {
                resetDrillOsdSlot(main::settings(), dr, sc);
                if (targetPg == pages::P_OSD_MENU)
                {
                    // Reset only global display prefs on P_OSD_MENU; never wipe Home Lab's 20 OSDs.
                    main::OsdSettings& osd = main::settings().osd;
                    osd.position = 1; // osd::kPositionSides
                    osd.maxMessages = 4;
                    osd.timingMeter = main::kTimingMeterOff;
                    osd.techSparkle = main::kTechSparkleOff;
                    osd.suggestedOsds = 1;
                    main::settings().osdPresets.techSparkleStyle = main::kSparkleStyleFlash;
                }
                lab::osdSettingsChanged();
                pages::osdSyncSaveLabel();
                return game::kSoundConfirm;
            }
            if (!main::resetSettingsPage(targetPg))
            {
                return -1;
            }
            struct ResetMap {
                u8 page;
                u8 act;
            };
            static const ResetMap kMap[16] = {
                {pages::P_GENERAL, 1}, {pages::P_CONTROLS, 2}, {pages::P_CPU, 3},
                {pages::P_CPU_DEFENSE, 3}, {pages::P_CPU_COUNTERS, 4}, {pages::P_ADVANCED_COUNTER, 5},
                {pages::P_OSD_MENU, 6}, {pages::P_OSD_INDIVIDUAL, 6},
                {pages::P_STAGE_CAST, 7}, {pages::P_OLIMAR, 8},
                {pages::P_RECORDING, 9}, {pages::P_SLOTS, 10}, {pages::P_REC_MANAGE, 10},
                {pages::P_HMN_CHANCES, 11}, {pages::P_CPU_CHANCES, 12},
                {pages::P_CPU_DI, 13}
            };
            u8 act = 0;
            for (int k = 0; k < 16; k++)
            {
                if (kMap[k].page == targetPg)
                {
                    act = kMap[k].act;
                    break;
                }
            }
            if (act == 1)
            {
                lab::frameAdvanceChanged();
                lab::applyPercent(main::kSideHuman);
            }
            else if (act == 2)
            {
                main::extraCodeMenuSync();
            }
            else if (act == 3)
            {
                lab::applyPercent(main::kSideCpu);
                cpu::controlledByChanged();
            }
            else if (act == 4 || act == 5)
            {
                if (act == 4)
                {
                    main::settings().cpu.options.multiReversal = 0;
                    s_scratch[kCounterModeScratchOffset] = 0xFFu;
                }
                cpu::advancedHitsDefaults(main::settings().cpuTables);
                cpu::advancedHitChanged();
            }
            if (act == 6)
            {
                if (s_scope == NULL || s_scope->allowedOsdMask == 0u)
                {
                    if (targetPg == pages::P_OSD_MENU)
                    {
                        pages::osdApplyPreset();
                    }
                    else
                    {
                        main::settings().osd.preset = main::kOsdPresetAllOff;
                    }
                }
                lab::osdSettingsChanged();
                pages::osdSyncSaveLabel();
            }
            else if (targetPg >= pages::P_COUNT)
            {
                lab::frameAdvanceChanged();
                main::extraStageOptionsChanged();
                main::extraCharacterRng();
            }
            else if (act == 7 || act == 8)
            {
                if (act == 8)
                {
                    main::FighterMechanicsSettings& fm = main::settings().fighterMechanics;
                    fm.olimarPikmin = 0;
                    fm.olimarMaturity = 0;
                    fm.olimarPullAndWhistle = main::kOlimarPullPoolAll;
                    fm.olimarColorMatAndMode = 0;
                    fm.olimarStartLineup = 0;
                    fm.olimarDpadPresets = 0;
                    pages::olimarSyncFromSettings();
                }
                else
                {
                    main::extraStageOptionsChanged();
                }
                main::extraCharacterRng();
            }
            else if (act == 9 || act == 10)
            {
                if (record::positionsSaved())
                {
                    if (act == 9)
                    {
                        record::hmnModeChanged();
                        record::cpuModeChanged();
                    }
                    else if (targetPg == pages::P_REC_MANAGE)
                    {
                        record::mirroredChanged();
                    }
                }
                record::clearDeleteConfirm();
            }
            else if (act == 11 || act == 12)
            {
                record::chanceChanged(act == 11 ? main::kSideHuman : main::kSideCpu, -1);
            }
            else if (act == 13)
            {
                main::settings().cpuTables.customDiX = 100;
                main::settings().cpuTables.customDiY = 0;
            }
            if (s_scope != NULL && s_scope->onPageReset != NULL)
            {
                s_scope->onPageReset(targetPg);
            }
            return game::kSoundConfirm;
        }
#ifndef __MWERKS__
        const Page& p = pageAt(def, targetPg);
        bool any = false;
        for (int i = 0; i < p.count; i++)
        {
            const Option& o = p.options[i];
            if (!stored(o) || (o.flags & kFlagScratch) != 0)
            {
                continue;
            }
            int before = optionValue(def, o);
            if (defaultOption(def, o))
            {
                any = true;
                if (o.onChange != NULL && optionValue(def, o) != before)
                {
                    s_activeRow = i;
                    o.onChange();
                }
            }
        }
        return any ? game::kSoundConfirm : -1;
#else
        return -1;
#endif
    }
#pragma dont_inline reset

    static bool isDamageOption(int pageId, const Option& o)
    {
        return o.kind == kKindInt && (o.flags & kFlagScratch) == 0
               && ((pageId == pages::P_GENERAL && o.offset == offsetof(main::Settings, general.playerPercent))
                   || (pageId == pages::P_CPU && o.offset == offsetof(main::Settings, cpu.percent)));
    }

#pragma dont_inline on
    // Shared active-override / training-aid highlight predicate across Toggle,
    // Choice, and Int: vanilla-P+ ON/default options stay neutral at vanilla and
    // highlight on deviation; active training aids/overrides highlight whenever
    // enabled (!= Off / != None), even when active by default.
    static bool optionHighlighted(const MenuDef& def, int pageId, const Option& o)
    {
        if (!hasValue(o) || (o.flags & kFlagUnavailable) != 0)
        {
            return false;
        }
        int v = optionValue(def, o);
        if (!isLabMenu(def))
        {
            return v != o.def;
        }
        SoloChoiceKind sk = soloChoiceKind(def, o);
        if (sk != kSoloNone)
        {
            bool on = soloValueOn(sk, v);
            return sk == kSoloModels ? !on : on;
        }
        if (pageId == pages::P_FIGHTER_SWAP)
        {
            return false;
        }
        if ((o.flags & kFlagScratch) != 0)
        {
            return (pageId == pages::P_CPU_COUNTERS && o.offset == kCounterModeScratchOffset) ? (v != 0) : (v != o.def);
        }
        if ((pageId == pages::P_OSD_MENU || pageId == pages::P_OSD_INDIVIDUAL || pageId == pages::P_COUNTER_POOL)
            && o.kind == kKindToggle)
        {
            u8 dr = 0, sc = 0;
            int bit = -1;
            if (isOsdToggleOption(def, o, bit) && scopedOsdMode(dr, sc))
            {
                return osdDisplayState(main::settings(), dr, sc, bit) == kOsdDispOn;
            }
            return v != 0;
        }
        if (isOsdPresetOption(def, o))
        {
            u8 dr = 0, sc = 0;
            if (scopedOsdMode(dr, sc))
            {
                u32 eff = effectiveOsdMask(main::settings(), dr, sc);
                return matchOsdPresetForMask(eff, main::settings().osdPresets) != o.def;
            }
        }
        if (o.offset == static_cast<u16>(offsetof(main::Settings, cpu.options.tdi)))
        {
            return v != cpu::kTdiNone;
        }
        if (o.offset == static_cast<u16>(offsetof(main::Settings, display.diVectorMode)))
        {
            return v != main::kDiVectorNone;
        }
        static const u16 kActiveAidOffs[] = {
            static_cast<u16>(offsetof(main::Settings, general.playerInfiniteShields)),
            static_cast<u16>(offsetof(main::Settings, general.ledgeHud)),
            static_cast<u16>(offsetof(main::Settings, general.ledgeGalint)),
            static_cast<u16>(offsetof(main::Settings, general.ledgePanel)),
            static_cast<u16>(offsetof(main::Settings, cpu.options.infiniteShields)),
            static_cast<u16>(offsetof(main::Settings, cpu.options.counterGround)),
            static_cast<u16>(offsetof(main::Settings, cpu.options.counterAir)),
            static_cast<u16>(offsetof(main::Settings, cpu.options.counterShield)),
            static_cast<u16>(offsetof(main::Settings, osd.techSparkle))
        };
        for (u32 i = 0; i < sizeof(kActiveAidOffs) / sizeof(kActiveAidOffs[0]); i++)
        {
            if (o.offset == kActiveAidOffs[i])
            {
                return v != 0;
            }
        }
        return v != o.def;
    }

    static inline bool pageHasOverride(const MenuDef& def, int pageId)
    {
        return scanPage(def, pageId, true, 0);
    }
#pragma dont_inline reset

    static bool unavailableLabel(const char* s)
    {
        if (s == NULL)
        {
            return false;
        }
#ifdef __MWERKS__
        if (s[0] == TM_DJC_LABEL[0]) return (g_counterAvailMask & 1) == 0;
        if (s[0] == TM_FLOAT_LABEL[0]) return (g_counterAvailMask & 2) == 0;
#endif
        return s[0] == TM_UNAVAILABLE_LABEL[0];
    }

    // True if the value changed. When `wrap` is true on kKindChoice, cycles
    // forward wrapping back to 0 while skipping dropped/unavailable choices.
    static bool change(const MenuDef& def, const Option& o, int delta, bool wrap = false)
    {
        int bit = -1;
        if (isOsdToggleOption(def, o, bit))
        {
            u8 dr = 0, sc = 0;
            scopedOsdMode(dr, sc);
            toggleOsdBit(main::settings(), dr, sc, bit);
            return true;
        }
        u8 dr = 0, sc = 0;
        if (isOsdPresetOption(def, o) && scopedOsdMode(dr, sc))
        {
            main::Settings& s = main::settings();
            int v = static_cast<int>(matchOsdPresetForMask(effectiveOsdMask(s, dr, sc), s.osdPresets));
            int next = v;
            if (delta != 0)
            {
                if (wrap)
                {
                    int count = o.max + 1;
                    next = (v + 1) % count;
                    if (next == main::kOsdPresetCustom)
                    {
                        next = main::kOsdPresetEssentials;
                    }
                }
                else
                {
                    next = clampTo(o, v + delta);
                    if (next == main::kOsdPresetCustom && delta < 0)
                    {
                        next = v;
                    }
                }
            }
            if (next != v && next != main::kOsdPresetCustom)
            {
                return pages::osdApplyPresetToScope(static_cast<u8>(next), dr, sc);
            }
            return false;
        }
        SoloChoiceKind sk = soloChoiceKind(def, o);
        if (sk != kSoloNone)
        {
            if (delta == 0)
            {
                return false;
            }
            int v = optionValue(def, o);
            int next = (sk == kSoloP1Target) ? (v == 1 ? 0 : 1) : (v ^ 1);
            if (next != v)
            {
                setOptionValue(def, o, next);
                if (o.onChange != NULL)
                {
                    o.onChange();
                }
            }
            return optionValue(def, o) != v;
        }
        int v = optionValue(def, o);
        int baseV = o.kind == kKindChoice ? clampTo(o, v) : v;
        int next = o.kind == kKindToggle ? !v : clampTo(o, baseV + delta);
        if (o.kind == kKindChoice && delta != 0)
        {
            if (wrap)
            {
                int count = o.max + 1;
                next = v;
                if (count > 1)
                {
                    int base = (v >= 0 && v < count) ? v : 0;
                    for (int s = 1; s < count; s++)
                    {
                        int cand = (base + s) % count;
                        const char* lbl = choiceLabel(o, cand);
                        if (!unavailableLabel(lbl))
                        {
                            next = cand;
                            break;
                        }
                    }
                }
            }
            else
            {
                // Step over unavailable choices.
                int step = delta > 0 ? 1 : -1;
                const char* lbl;
                while (next != v && (lbl = choiceLabel(o, next)) != NULL && unavailableLabel(lbl))
                {
                    int further = clampTo(o, next + step);
                    next = further == next ? v : further;
                }
            }
        }
        if (next != v)
        {
            setOptionValue(def, o, next);
            if (o.onChange != NULL)
            {
                o.onChange();
            }
        }
        return optionValue(def, o) != v;
    }

    bool menuStep(const MenuDef& def, MenuState& state, const MenuInput& in)
    {
        int sound = -1;
        s_rail = isRailStyle(def);
        // L / R category or tab switch.
        if (def.categoryCount > 1 && (in.prevCat || in.nextCat))
        {
            u8 cat = state.category;
            if (in.prevCat)
            {
                cat = static_cast<u8>((cat + def.categoryCount - 1) % def.categoryCount);
            }
            else
            {
                cat = static_cast<u8>((cat + 1) % def.categoryCount);
            }
            switchCategory(def, state, cat, false);
            startPaneSlide(6, in.prevCat ? -1 : 1);
            s_anim.valid = 0;
            s_anim.hasScroll = 0;
            menuSound(game::kSoundMove);
            return true;
        }

        // Left Sidebar navigation (A/B only; wrap-around with 24f post-wrap hold-repeat detent).
        if (s_rail && state.railFocus)
        {
            if (state.resetConfirmPage != 0 && in.b)
            {
                state.resetConfirmPage = 0;
                menuSound(game::kSoundMove);
                return true;
            }
            if ((s_railWrapDir < 0 && !in.upHeld) || (s_railWrapDir > 0 && !in.downHeld))
            {
                clearRailWrapDetent();
            }
            int stepUp = in.up;
            int stepDown = in.down;
            if (s_railWrapDetent > 0)
            {
                s_railWrapDetent--;
                if (s_railWrapDir < 0 && in.upHeld)
                {
                    stepUp = 0;
                }
                else if (s_railWrapDir > 0 && in.downHeld)
                {
                    stepDown = 0;
                }
            }
            RailUtilSlot utils[kMaxRailUtils];
            int uCount = collectRailUtils(def, utils);
            int totalRail = def.categoryCount + uCount;
            if (totalRail > 0)
            {
                if (state.railCursor >= totalRail)
                {
                    state.railCursor = 0;
                }
                u8 from = state.railCursor;
                bool wrapped = false;
                if (stepUp)
                {
                    if (state.railCursor > 0)
                    {
                        state.railCursor--;
                    }
                    else if (totalRail > 1)
                    {
                        state.railCursor = static_cast<u8>(totalRail - 1);
                        wrapped = true;
                        if (in.upHeld)
                        {
                            s_railWrapDetent = kRailWrapDetentFrames;
                            s_railWrapDir = -1;
                        }
                    }
                }
                else if (stepDown)
                {
                    if (state.railCursor + 1 < totalRail)
                    {
                        state.railCursor++;
                    }
                    else if (totalRail > 1)
                    {
                        state.railCursor = 0;
                        wrapped = true;
                        if (in.downHeld)
                        {
                            s_railWrapDetent = kRailWrapDetentFrames;
                            s_railWrapDir = 1;
                        }
                    }
                }
                if (state.railCursor != from)
                {
                    state.resetConfirmPage = 0;
                    if (wrapped)
                    {
                        s_anim.valid = 0;
                    }
                    sound = game::kSoundMove;
                    if (state.railCursor < def.categoryCount)
                    {
                        switchCategory(def, state, state.railCursor, true);
                        s_anim.hasScroll = 0;
                    }
                }
                else if (in.up || in.down)
                {
                    state.resetConfirmPage = 0;
                }
                if (in.a)
                {
                    state.resetConfirmPage = 0;
                    clearRailWrapDetent();
                    s_anim.valid = 0;
                    if (state.railCursor < def.categoryCount)
                    {
                        switchCategory(def, state, state.railCursor, false);
                        s_anim.hasScroll = 0;
                        sound = game::kSoundConfirm;
                    }
                    else
                    {
                        int u = state.railCursor - def.categoryCount;
                        if (u >= 0 && u < uCount)
                        {
                            if (utils[u].isCredits)
                            {
                                main::extraCredits(main::kCreditsOpen | (static_cast<u32>(state.controllerType) << 8));
                                sound = game::kSoundConfirm;
                            }
                            else if (utils[u].onSelect != NULL)
                            {
                                utils[u].onSelect();
                                sound = game::kSoundConfirm;
                            }
                        }
                    }
                }
                else if ((in.resetOpt || in.resetPage) && !in.up && !in.down)
                {
                    bool hasPageBtn =
                        state.controllerType == gfPadType::GCC || state.controllerType == gfPadType::WII_CLASSIC;
                    bool fireReset = hasPageBtn ? in.resetPage : (in.resetPage || in.resetOpt);
                    if (fireReset && state.railCursor < def.categoryCount)
                    {
                        sound = stepPageReset(def, state, def.categoryPages[state.railCursor], !hasPageBtn);
                    }
                    else
                    {
                        state.resetConfirmPage = 0;
                    }
                }
            }
            if (sound >= 0)
            {
                menuSound(sound);
            }
            if (in.b)
            {
                clearRailWrapDetent();
                return false;
            }
            u8 shown = state.stack[state.depth];
            s_rail = isRailStyle(def);
            s_pageId = shown;
            s_allowShowInactive = allowShowInactive(def, shown);
            if (!s_rail)
            {
                state.railFocus = false;
            }
            fixScroll(pageAt(def, shown), state.cursor[shown], state.scroll[shown], visibleRowLimit(def, state));
            return true;
        }
        clearRailWrapDetent();

        if (!s_rail)
        {
            state.railFocus = false;
        }

        if (state.resetConfirmPage != 0 && in.b)
        {
            state.resetConfirmPage = 0;
            menuSound(game::kSoundMove);
            return true;
        }

        u8 pageId = state.stack[state.depth];
        if (pageId != pages::P_RESET_DATA || in.up != 0 || in.down != 0 || in.b)
        {
            pages::clearResetDataConfirm();
        }
        s_pageId = pageId;
        s_allowShowInactive = allowShowInactive(def, pageId);
        const Page& p = pageAt(def, pageId);
        u8& cur = state.cursor[pageId];
        bool otherInput = in.up != 0 || in.down != 0 || in.left != 0 || in.right != 0 || in.a;
        if (otherInput)
        {
            state.resetConfirmPage = 0;
        }
        if (p.count > 0)
        {
            if (cur >= p.count || !selectable(p.options[cur]))
            {
                cur = static_cast<u8>(nearestSelectable(p, cur));
            }
            u8 from = cur;
            if (in.up)
            {
                int n = nextRow(p, cur, -1);
                cur = static_cast<u8>(n >= 0 ? n : cur);
            }
            if (in.down)
            {
                int n = nextRow(p, cur, 1);
                cur = static_cast<u8>(n >= 0 ? n : cur);
            }
            const Option& o = p.options[cur];
            bool on = active(o);
            int delta = in.right - in.left;
            if (delta != 0 && on && hasValue(o))
            {
                s_activeRow = cur;
            }
            bool valChanged = delta != 0 && on && hasValue(o) && change(def, o, delta);
            if (cur != from || valChanged)
            {
                if (valChanged)
                {
                    s_anim.nudgeTick = 4;
                    s_anim.nudgeDir = delta > 0 ? 1 : -1;
                    s_anim.valid = 0;
                }
                sound = game::kSoundMove;
            }
            if (in.a && !on)
            {
                sound = game::kSoundError;
            }
            else if (in.a)
            {
                s_anim.valid = 0;
                if (o.kind == kKindMenu && state.depth + 1 < kMaxDepth && o.max >= 0 && o.max < def.pageCount)
                {
                    state.depth++;
                    state.stack[state.depth] = static_cast<u8>(o.max);
                    enterPage(state, def, o.max);
                    startPaneSlide(7, 1);
                    s_anim.hasScroll = 0;
                    sound = game::kSoundConfirm;
                }
                else if (o.kind == kKindFunc && o.onChange != NULL)
                {
                    s_activeRow = cur;
                    o.onChange();
                    sound = game::kSoundConfirm;
                }
                else if (o.kind == kKindToggle || o.kind == kKindChoice)
                {
                    s_activeRow = cur;
                    if (change(def, o, 1, o.kind == kKindChoice))
                    {
                        sound = game::kSoundMove;
                    }
                }
                else if (isDamageOption(pageId, o))
                {
                    setOptionValue(def, o, 0);
                    if (o.onChange != NULL)
                    {
                        o.onChange();
                    }
                    sound = game::kSoundConfirm;
                }
            }
            else if (!otherInput && !in.b)
            {
                if (in.resetOpt)
                {
                    state.resetConfirmPage = 0;
                    if (optionCanReset(def, o) && resetMenuOption(def, pageId, cur))
                    {
                        s_anim.valid = 0;
                        sound = game::kSoundConfirm;
                    }
                }
                else if (in.resetPage)
                {
                    sound = stepPageReset(def, state, pageId, false);
                }
            }
            s_rail = isRailStyle(def);
            s_pageId = pageId;
            s_allowShowInactive = allowShowInactive(def, pageId);
            if (!s_rail)
            {
                state.railFocus = false;
            }
            // If an onChange callback hid, disabled, or changed Menu Style, snap cleanly.
            if (state.stack[state.depth] == pageId && (cur >= p.count || !selectable(p.options[cur])))
            {
                cur = static_cast<u8>(nearestSelectable(p, cur));
            }
        }
        bool top = false;
        if (in.b)
        {
            if (state.depth > 0)
            {
                u8 left = state.stack[state.depth];
                state.cursor[left] = 0;
                state.scroll[left] = 0;
                state.depth--;
                startPaneSlide(5, -1);
                s_anim.valid = 0;
                s_anim.hasScroll = 0;
                u8 parentId = state.stack[state.depth];
                s_pageId = parentId;
                s_allowShowInactive = allowShowInactive(def, parentId);
                const Page& parent = pageAt(def, parentId);
                if (parent.count > 0
                    && (state.cursor[parentId] >= parent.count || !selectable(parent.options[state.cursor[parentId]])))
                {
                    state.cursor[parentId] = static_cast<u8>(nearestSelectable(parent, state.cursor[parentId]));
                }
                sound = game::kSoundMove;
            }
            else if (s_rail)
            {
                u8 left = state.stack[0];
                s_pageId = left;
                int firstSel = nextRow(pageAt(def, left), -1, 1);
                state.cursor[left] = static_cast<u8>(firstSel < 0 ? 0 : firstSel);
                state.scroll[left] = 0;
                state.railFocus = true;
                state.railCursor = state.category;
                s_anim.valid = 0;
                sound = game::kSoundMove;
            }
            else
            {
                top = true;
            }
        }
        if (sound >= 0)
        {
            menuSound(sound);
        }
        if (top)
        {
            return false;
        }
        u8 shown = state.stack[state.depth];
        s_rail = isRailStyle(def);
        s_pageId = shown;
        s_allowShowInactive = allowShowInactive(def, shown);
        fixScroll(pageAt(def, shown), state.cursor[shown], state.scroll[shown], visibleRowLimit(def, state));
        return true;
    }

#ifndef __MWERKS__
    bool menuJump(const MenuDef& def, MenuState& state, const u8* path, int count)
    {
        MenuState next = state;
        s_rail = isRailStyle(def);
        next.depth = 0;
        next.railFocus = false;
        next.resetConfirmPage = 0;
        int start = 0;
        if (def.categoryCount > 0)
        {
            u8 cat = 0;
            if (count > 0)
            {
                for (u8 c = 0; c < def.categoryCount; c++)
                {
                    if (def.categoryPages[c] == path[0])
                    {
                        cat = c;
                        start = 1;
                        break;
                    }
                }
            }
            next.category = cat;
            next.railCursor = cat;
            next.stack[0] = def.categoryPages[cat];
            enterPage(next, def, next.stack[0]);
        }
        else
        {
            next.category = 0;
            next.railCursor = 0;
            next.stack[0] = 0;
        }
        for (int k = start; k < count; k++)
        {
            u8 from = next.stack[next.depth];
            s_pageId = from;
            s_allowShowInactive = allowShowInactive(def, from);
            const Page& p = pageAt(def, from);
            int row = -1;
            for (int i = 0; i < p.count && row < 0; i++)
            {
                const Option& o = p.options[i];
                if (o.kind == kKindMenu && o.max == path[k])
                {
                    row = i;
                }
            }
            if (row < 0 || !active(p.options[row]) || next.depth + 1 >= kMaxDepth || path[k] >= def.pageCount)
            {
                return false;
            }
            next.cursor[from] = static_cast<u8>(row);
            fixScroll(p, next.cursor[from], next.scroll[from], visibleRowLimit(def, next));
            next.depth++;
            next.stack[next.depth] = path[k];
            enterPage(next, def, path[k]);
        }
        state = next;
        return true;
    }
#endif

    // ---- drawing ----------------------------------------------------------

    static const char* labelText(const char* s)
    {
        if (s != NULL && (s[0] == TM_UNAVAILABLE_LABEL[0]
#ifdef __MWERKS__
                          || s[0] == TM_DJC_LABEL[0] || s[0] == TM_FLOAT_LABEL[0]
#endif
                          ))
        {
            return s + 1;
        }
        return s;
    }

    // The value column's text, or NULL for none (then no box either).
    static const char* valueText(const MenuDef& def, const Option& o, char* buf, u32 size, bool& greyValue)
    {
        int v = optionValue(def, o);
        greyValue = false;
        u8 dr = 0, sc = 0;
        int bit = -1;
        if (isOsdToggleOption(def, o, bit) && scopedOsdMode(dr, sc))
        {
            OsdDisplayState st = osdDisplayState(main::settings(), dr, sc, bit);
            return st == kOsdDispAuto ? "Auto" : (st == kOsdDispOn ? "On" : "Off");
        }
        if (isOsdPresetOption(def, o) && scopedOsdMode(dr, sc))
        {
            u32 eff = effectiveOsdMask(main::settings(), dr, sc);
            v = static_cast<int>(matchOsdPresetForMask(eff, main::settings().osdPresets));
        }
        SoloChoiceKind sk = soloChoiceKind(def, o);
        if (sk != kSoloNone)
        {
            return soloValueOn(sk, v) ? "On" : "Off";
        }
        switch (o.kind)
        {
        case kKindInt:
            snprintf(buf, size, o.data != NULL ? static_cast<const char*>(o.data) : "%d", v);
            return buf;
        case kKindToggle:
            return v ? "On" : "Off";
        case kKindChoice:
        {
            const char* label = choiceLabel(o, clampTo(o, v));
            greyValue = unavailableLabel(label);
            return labelText(label);
        }
        case kKindFunc:
        case kKindInfo:
            return static_cast<const char*>(o.data);
        default:
            return NULL;
        }
    }

#pragma dont_inline on
    struct BevelCols {
        gfx::Rgba top, bot, sheen, edge;
    };

    static inline const MenuPalette& activePalette()
    {
        const main::Settings& s = main::settings();
        return menuPalette(s.size ? s.osd.menuAccent : static_cast<u8>(main::kMenuAccentTeal));
    }

    static void gradBox(float x43, float y, float w43, float h, gfx::Rgba top, gfx::Rgba bot)
    {
        float ms = menuScale();
        gfx::fillGradV(320.0f + (x43 - 320.0f) * ms, y, w43 * ms, h, top, bot);
    }

    static inline void fillBox(float x43, float y, float w43, float h, gfx::Rgba color)
    {
        gradBox(x43, y, w43, h, color, color);
    }

    static void bevelBox(float x43, float y, float w43, float h, const BevelCols& c)
    {
        float ms = menuScale();
        drawBevelBar(320.0f + (x43 - 320.0f) * ms, y, w43 * ms, h, c.top, c.bot, c.sheen, c.edge);
    }

    static void drawHeaderBand(float bottomY, const MenuPalette& pal)
    {
        float innerW = kLabInnerRight - kLabInnerLeft;
        gradBox(kLabInnerLeft, kLabInnerTop, innerW, bottomY - kLabInnerTop, pal.headerTop, pal.headerBot);
        fillBox(kLabInnerLeft, bottomY, innerW, 2.0f, pal.divider);
    }

    // Squeezes long strings horizontally to fit `maxW` (in 4:3 units).
    static void fitText(float x43, float y, const char* str, gfx::Rgba color, float scale, float maxW, bool centre)
    {
        float ms = menuScale();
        drawFitText(320.0f + (x43 - 320.0f) * ms, y, str, color, scale, maxW * ms, centre);
    }

    // DisplayFont squeeze helper; when `titled` is true, renders the metallic
    // white-silver gradient + dark edge used on panel headers.
    static void fitDisplay(float x43, float capTop, const char* str, gfx::Rgba col, float cap, float maxW, u8 flags)
    {
        float ms = menuScale();
        float scale = displayScaleForCap(cap);
        float width = gfx::displayTextWidth(str, scale);
        float limit = maxW * ms;
        float sx = scale;
        if (width > limit && width > 0.0f)
        {
            sx = scale * limit / width;
            width = limit;
        }
        float x = 320.0f + (x43 - 320.0f) * ms;
        bool centre = (flags & 1) != 0;
        bool titled = (flags & 2) != 0;
        gfx::displayText(centre ? x - width * 0.5f : x, displayYForCap(capTop, scale), str,
                         titled ? kLabTitleTop : col, titled ? kLabTitleBot : col, sx, scale,
                         titled ? 1.2f : 0.0f, titled ? kLabTitleEdge : 0);
    }

    static void drawLabScrollBar(int count, float scrollF, int visible, float topY, float height,
                                 const MenuPalette& pal)
    {
        drawScrollBarFloat(kLabScrollLeft, topY, height, count, scrollF, visible, pal.divider, pal.accentTop,
                           pal.accentBot);
    }

    struct CtrlSpec {
        u8 roundBits; // bit 0:start, 1:z, 2:cat, 3:tabR, 4:zPurple, 5:resetRound
        const char* txtA;
        const char* txtB;
        const char* txtStart;
        const char* txtZ;
        const char* txtCat;
        const char* txtTabL;
        const char* txtTabR;
        const char* txtResetOpt;
        const char* txtResetPage;
    };

    static const CtrlSpec& ctrlSpec(u8 ct)
    {
        static const CtrlSpec kSpecs[4] = {
            {0x30, "A", "B", "START", "Z", "L/R", "L", "R", "X", "Y"},
            {0x0F, "2", "1", "+", "-", "A", NULL, "A", NULL, NULL},
            {0x29, "A", "B", "+", "Z", "C/2", "C", "2", "-", NULL},
            {0x21, "A", "B", "+", "ZL/ZR", "L/R", "L", "R", "X", "Y"}
        };
        if (ct == gfPadType::WIIMOTE)
        {
            return kSpecs[1];
        }
        if (ct == gfPadType::NUNCHUK)
        {
            return kSpecs[2];
        }
        if (ct == gfPadType::WII_CLASSIC)
        {
            return kSpecs[3];
        }
        return kSpecs[0];
    }

    struct FooterList {
        FooterBadgeItem it[7];
        int n;
    };

    static void pushFooter(FooterList& fl, u8 style, const char* badge, const char* label, gfx::Rgba labelCol)
    {
        FooterBadgeItem& it = fl.it[fl.n++];
        it.glyph = badge;
        it.label = label;
        it.theme = static_cast<u8>(style & 3u);
        it.flags = static_cast<u8>(kBadgeTightGap | ((style & 0x80u) ? kBadgeRound : 0));
        it.labelCol = labelCol;
    }

    static const char* pageTitle(const MenuDef& def, int id)
    {
        if (id == pages::P_SCENARIOS)
        {
            if (pages::practiceMenuState()->activeDrill != 0)
            {
                return "Drill";
            }
            if (pages::scenarioMenuState()->preset != pages::kPresetOff)
            {
                return "Scenario";
            }
        }
        return pageAt(def, id).title;
    }

    static void drawBreadcrumb(const MenuDef& def, const MenuState& state, float x43, float yCenter, float cap,
                               float maxW, const MenuPalette& pal, bool onRibbon = false)
    {
        char trail[96];
        size_t pos = 0;
        trail[0] = '\0';
        for (int d = 0; d < state.depth; d++)
        {
            const char* t = pageTitle(def, state.stack[d]);
            int wrote = snprintf(trail + pos, sizeof(trail) - pos, "%s > ", t);
            if (wrote > 0 && pos + static_cast<size_t>(wrote) < sizeof(trail))
            {
                pos += static_cast<size_t>(wrote);
            }
            else
            {
                break;
            }
        }
        const char* leaf = pageTitle(def, state.stack[state.depth]);
        float scale = displayScaleForCap(cap);
        float prefixW = trail[0] != '\0' ? gfx::displayTextWidth(trail, scale) : 0.0f;
        float leafW = gfx::displayTextWidth(leaf, scale);
        float total = prefixW + leafW;
        float limit = w(maxW);
        float sx = scale;
        if (total > limit && total > 0.0f)
        {
            sx = scale * limit / total;
            prefixW *= limit / total;
        }
        float ty = displayYForCap(yCenter - cap * 0.5f, scale);
        float x = cx(x43);
        if (onRibbon)
        {
            if (trail[0] != '\0')
            {
                gfx::displayText(x, ty, trail, pal.activeTabText, pal.activeTabText, sx, scale, 0.0f, 0);
            }
            gfx::displayText(x + prefixW, ty, leaf, pal.activeTabText, pal.activeTabText, sx, scale, 0.0f, 0);
        }
        else
        {
            if (trail[0] != '\0')
            {
                gfx::displayText(x, ty, trail, pal.mutedText, pal.mutedText, sx, scale, 0.0f, 0);
            }
            gfx::displayText(x + prefixW, ty, leaf, kLabTitleTop, kLabTitleBot, sx, scale, 1.0f, kLabTitleEdge);
        }
    }

    static inline void drawSubmenuChevron(float right43, float rowY, gfx::Rgba color)
    {
        float midY = rowY + kLabRowH * 0.5f;
        float r = cx(right43);
        gfx::fillTri(r - gw(5.0f), midY, r - gw(11.0f), midY - 4.0f, r - gw(11.0f), midY + 4.0f, color);
    }

    static bool diPickerActiveFor(u8 pageId, const MenuState& state)
    {
        return pageId == pages::P_CPU_DI && !state.railFocus && s_scratch[kDiPickActiveScratchOffset] != 0;
    }

    static void drawDescStrip(const MenuDef& def, const MenuState& state, u8 pageId, int cur, const Page& p,
                              const MenuPalette& pal, const RailUtilSlot* railUtils, int railUtilCnt)
    {
        float iw = kLabInnerRight - kLabInnerLeft;
        fillBox(kLabInnerLeft, kLabDescTop, iw, 2.0f, pal.divider);
        gradBox(kLabInnerLeft, kLabDescTop + 2.0f, iw, kLabFooterTop - (kLabDescTop + 2.0f), pal.descTop,
                pal.descBot);

        float scale = scaleForCap(kLabDescCap);
        float y = textYForCap(kLabDescTop + 2.0f + (kLabFooterTop - kLabDescTop - 2.0f - kLabDescCap) * 0.5f, scale);
        if (state.resetConfirmPage != 0)
        {
            u8 confirmPg = static_cast<u8>((state.resetConfirmPage & 0x7Fu) - 1);
            if (confirmPg < def.pageCount)
            {
                const CtrlSpec& cs = ctrlSpec(state.controllerType);
                bool byOpt = (state.resetConfirmPage & 0x80u) != 0;
                const char* btn = (byOpt || cs.txtResetPage == NULL) ? cs.txtResetOpt : cs.txtResetPage;
                if (btn == NULL)
                {
                    btn = "Y";
                }
                char confirmBuf[96];
                snprintf(confirmBuf, sizeof(confirmBuf), "Press %s again to reset %s to defaults.", btn,
                         pageTitle(def, confirmPg));
                fitText(kLabInnerLeft + kFibPad, y, confirmBuf, kLabFocusGold, scale, 536.0f, false);
                return;
            }
        }

        const char* desc = NULL;
        char diBuf[96];
        if (diPickerActiveFor(pageId, state))
        {
            const CtrlSpec& cs = ctrlSpec(state.controllerType);
            snprintf(diBuf, sizeof(diBuf), "Tilt control stick to aim DI, then press %s to lock or %s to cancel.",
                     cs.txtA, cs.txtB);
            desc = diBuf;
        }
        else if (isRailStyle(def) && state.railFocus)
        {
            if (s_scope != NULL && s_scope->optionDesc != NULL)
            {
                desc = s_scope->optionDesc(0xFFu, state.railCursor, NULL);
            }
            if (desc == NULL)
            {
                u8 descRow = state.railCursor;
                if (state.railCursor < def.categoryCount)
                {
                    descRow = def.categoryPages[state.railCursor];
                }
                else
                {
                    int u = state.railCursor - def.categoryCount;
                    if (railUtils != NULL && u >= 0 && u < railUtilCnt)
                    {
                        descRow = railUtils[u].descRow;
                    }
                }
                desc = main::extraOptionDesc(def.pageCount, descRow);
            }
        }
        else if (p.count > 0 && cur < p.count)
        {
            if (s_scope != NULL && s_scope->optionDesc != NULL)
            {
                desc = s_scope->optionDesc(pageId, static_cast<u8>(cur), &p.options[cur]);
            }
            if (desc == NULL)
            {
                desc = main::extraOptionDesc(pageId, static_cast<u8>(cur));
            }
#ifndef __MWERKS__
            if (desc == NULL)
            {
                desc = p.options[cur].desc;
            }
#endif
        }
        if (desc == NULL || desc[0] == '\0')
        {
            desc = "Use D-Pad or Stick to select and adjust lab options.";
        }
        bool warnDesc = desc[0] == 'W' && desc[1] == 'a' && desc[2] == 'r' && desc[3] == 'n'
                        && desc[4] == 'i' && desc[5] == 'n' && desc[6] == 'g' && desc[7] == ':';
        fitText(kLabInnerLeft + kFibPad, y, desc, warnDesc ? kLabFocusGold : pal.descText, scale, 536.0f, false);
    }

    static void drawFooterStrip(const MenuDef& def, const MenuState& state, u8 pageId, const Page& p, int cur,
                                const MenuPalette& pal)
    {
        float iw = kLabInnerRight - kLabInnerLeft;
        fillBox(kLabInnerLeft, kLabFooterTop, iw, 2.0f, pal.divider);
        gradBox(kLabInnerLeft, kLabFooterTop + 2.0f, iw, kLabInnerBottom - (kLabFooterTop + 2.0f), kLabFooterTopCol,
                kLabFooterBotCol);

        const CtrlSpec& cs = ctrlSpec(state.controllerType);
        bool railMode = isRailStyle(def);
        s_rail = railMode;
        s_pageId = pageId;
        s_allowShowInactive = allowShowInactive(def, pageId);
        bool diPicking = diPickerActiveFor(pageId, state);

        FooterList fl;
        fl.n = 0;
        gfx::Rgba lc = pal.mutedText;
        if (diPicking)
        {
            pushFooter(fl, 0x80u, cs.txtA, "Lock Angle", lc);
            pushFooter(fl, 0x81u, cs.txtB, "Cancel", lc);
        }
        else if (state.resetConfirmPage != 0)
        {
            bool byOpt = (state.resetConfirmPage & 0x80u) != 0;
            const char* txt = (byOpt || cs.txtResetPage == NULL) ? cs.txtResetOpt : cs.txtResetPage;
            pushFooter(fl, static_cast<u8>(2u | ((cs.roundBits & 0x20) ? 0x80u : 0u)), txt != NULL ? txt : "Y",
                       "Confirm Reset", lc);
            pushFooter(fl, 0x81u, cs.txtB, "Cancel", lc);
        }
        else
        {
            bool showA = state.railFocus || (p.count > 0 && cur < p.count && active(p.options[cur]));
            const char* aLabel = "Select";
            if (showA && !state.railFocus)
            {
                const Option& o = p.options[cur];
                if (isDamageOption(pageId, o))
                {
                    aLabel = "Reset 0%";
                }
                else if (o.kind == kKindToggle || soloChoiceKind(def, o) != kSoloNone)
                {
                    aLabel = "Toggle";
                }
                else if (o.kind == kKindChoice)
                {
                    aLabel = "Cycle";
                }
                else if (o.kind == kKindMenu)
                {
                    aLabel = "Open";
                }
                else if (o.kind == kKindInfo || o.kind == kKindInt)
                {
                    showA = false;
                }
            }
            const char* bLabel =
                state.depth > 0
                    ? "Back"
                    : (railMode ? (state.railFocus ? "Close" : "Categories")
                                : (!state.openStart ? "Close" : NULL));

            bool bIsClose = state.depth == 0 && (railMode ? state.railFocus : !state.openStart);
            if (showA)
            {
                pushFooter(fl, 0x80u, cs.txtA, aLabel, lc);
            }
            if (bLabel != NULL)
            {
                pushFooter(fl, 0x81u, cs.txtB, bLabel, lc);
            }
            if (state.openStart && !bIsClose)
            {
                pushFooter(fl, static_cast<u8>(2u | ((cs.roundBits & 1) ? 0x80u : 0u)), cs.txtStart, "Close", lc);
            }
            u8 zStyle = static_cast<u8>(((cs.roundBits & 0x10) ? 3u : 2u) | ((cs.roundBits & 2) ? 0x80u : 0u));
            if (!state.openStart)
            {
                pushFooter(fl, zStyle, cs.txtZ, "Close", lc);
            }
            else if (s_scope != NULL && s_scope->zActionLabel != NULL && s_scope->onZAction != NULL)
            {
                pushFooter(fl, zStyle, cs.txtZ, s_scope->zActionLabel, lc);
            }
            else if (s_scope == NULL || !s_scope->hideBrawlTraining)
            {
                pushFooter(fl, zStyle, cs.txtZ, "Brawl Training", lc);
            }
            if (def.categoryCount > 1 && isTabsStyle(def))
            {
                pushFooter(fl, static_cast<u8>(2u | ((cs.roundBits & 4) ? 0x80u : 0u)), cs.txtCat, "Tab", lc);
            }
            u8 resetStyle = static_cast<u8>(2u | ((cs.roundBits & 0x20) ? 0x80u : 0u));
            if (railMode && state.railFocus)
            {
                const char* railResetTxt = cs.txtResetPage != NULL ? cs.txtResetPage : cs.txtResetOpt;
                if (state.railCursor < def.categoryCount && railResetTxt != NULL
                    && pageHasResettableOptions(def, def.categoryPages[state.railCursor]))
                {
                    pushFooter(fl, resetStyle, railResetTxt, "Reset Page", lc);
                }
            }
            else
            {
                if (cs.txtResetOpt != NULL && p.count > 0 && cur < p.count && resettableOption(p.options[cur])
                    && optionCanReset(def, p.options[cur]))
                {
                    pushFooter(fl, resetStyle, cs.txtResetOpt, "Reset", lc);
                }
                if (cs.txtResetPage != NULL && pageHasResettableOptions(def, pageId))
                {
                    pushFooter(fl, resetStyle, cs.txtResetPage, "Reset Page", lc);
                }
            }
        }

        bool dense = fl.n >= 6;
        if (dense)
        {
            for (int i = 0; i < fl.n; i++)
            {
                fl.it[i].flags |= kBadgeDense;
            }
        }
        float footerMidY = kLabFooterTop + 2.0f + (kLabInnerBottom - kLabFooterTop - 4.0f) * 0.5f;
        float curX = cx(dense ? (kLabInnerLeft + kFibTight) : (kLabInnerLeft + kFibPad));
        drawFooterBadges(curX, footerMidY, dense ? 14.0f : 16.0f, fl.it, fl.n);
    }

    // Draws Sidebar category (Brawl DisplayFont) and utility labels in one pass:
    // mode 0 = settled, 1 = unfocused pass 1, 2 = focused scissor lens pass 2.
    static void drawRailLabels(const MenuDef& def, const MenuState& state, const MenuPalette& pal,
                               const RailUtilSlot* utils, int uCount, int mode, float lensTop, float lensBot)
    {
        float capOff = (kRailItemH - kRailCap) * 0.5f;
        for (u8 i = 0; i < def.categoryCount; i++)
        {
            float y = kRailItemTop + i * kRailItemPitch;
            if (mode == 2 && (y + kRailItemH <= lensTop || y >= lensBot))
            {
                continue;
            }
            bool focused = (mode == 2) || (mode == 0 && state.railFocus && state.railCursor == i);
            bool activeCat = (mode == 0) && !state.railFocus && state.category == i;
            gfx::Rgba col = focused ? kLabGoldInk : (activeCat ? pal.activeTabText : pal.tabInactiveText);
            fitDisplay(kRailTextX, y + capOff, pageTitle(def, def.categoryPages[i]), col, kRailCap,
                       kRailTextMaxW - 22.0f, 0);
        }
        float uScale = scaleForCap(kTypeMeta);
        for (int u = 0; u < uCount; u++)
        {
            float y = 276.0f + u * 20.0f;
            if (mode == 2 && (y + 18.0f <= lensTop || y >= lensBot))
            {
                continue;
            }
            bool confirming = !utils[u].isCredits && utils[u].label != NULL && utils[u].label[0] != '\0';
            bool focused = (mode == 2) || (mode == 0 && state.railFocus && state.railCursor == def.categoryCount + u);
            const char* label = confirming ? utils[u].label : utils[u].name;
            gfx::Rgba idleCol = confirming ? kLabFocusGold : (utils[u].isExit ? kRailExitText : pal.mutedText);
            gfx::Rgba col = focused ? (confirming ? kLabConfirmInkOnGold : kLabGoldInk) : idleCol;
            fitText(kRailTextX, textYForCap(y + 4.5f, uScale), label, col, uScale, kRailTextMaxW, false);
        }
    }

    static void drawRailChrome(const MenuDef& def, const MenuState& state, const MenuPalette& pal,
                               const RailUtilSlot* utils, int uCount, bool utilFoc)
    {
        float railW = kRailRight - kLabInnerLeft;
        float paneW = kLabInnerRight - kRailPaneLeft;
        drawHeaderBand(kRailHeaderBottom, pal);

        float bodyH = kLabDescTop - kRailBodyTop;
        gradBox(kLabInnerLeft, kRailBodyTop, railW, bodyH, pal.railTop, pal.railBot);
        fillBox(kRailRight, kRailBodyTop, kFibHair, bodyH, pal.divider);
        gradBox(kRailPaneLeft, kRailBodyTop, paneW, bodyH, pal.baseTop, pal.baseBot);
        fillBox(kLabInnerLeft + kFibGap, kRailUtilDivY, railW - 2.0f * kFibGap, kFibHair, pal.divider);

        for (int u = 0; u < uCount; u++)
        {
            if (utils[u].isExit && (!state.railFocus || state.railCursor != def.categoryCount + u))
            {
                fillBox(kLabInnerLeft, 276.0f + u * 20.0f + 3.0f, 3.0f, 12.0f, kRailExitPip);
            }
        }

        // Flush vertical left edge on top emerald-teal header ribbon + // stripes.
        // On subpages, widen the ribbon and draw the breadcrumb inline.
        const char* scopeTag = !utilFoc ? osdScopeSubtitle(def, state.stack[state.depth]) : NULL;
        float hdrH = kRailHeaderBottom - kLabInnerTop;
        float ribbonRight = (!utilFoc && state.depth > 0) ? (scopeTag != NULL ? 380.0f : 472.0f) : 292.0f;
        drawHeaderRibbon(kLabInnerLeft, ribbonRight, kLabInnerTop, hdrH, pal.accentTop, pal.accentBot);

        // Flush vertical left edge on active Sidebar category/utility bar (slanted right edge).
        float itemRight = kLabInnerLeft + railW - kFibTight;
        bool railGliding = false;
        float railBarY = 0.0f;
        float railBarH = kRailItemH;
        if (!state.railFocus && state.category < def.categoryCount)
        {
            drawSlantBar(kLabInnerLeft, itemRight, kRailItemTop + state.category * kRailItemPitch, kRailItemH, true,
                         pal.accentTop, pal.accentBot, 0);
        }
        if (state.railFocus)
        {
            bool onUtil = state.railCursor >= def.categoryCount;
            railBarH = onUtil ? 18.0f : kRailItemH;
            float targetY = !onUtil ? (kRailItemTop + state.railCursor * kRailItemPitch)
                                    : (276.0f + (state.railCursor - def.categoryCount) * 20.0f);
            s_anim.barY = (!s_anim.valid || s_anim.lastRail == 0) ? targetY : chase60(s_anim.barY, targetY, 0.52f);
            s_anim.valid = s_anim.lastRail = 1;
            railGliding = (s_anim.barY < targetY - 0.25f || s_anim.barY > targetY + 0.25f);
            railBarY = railGliding ? s_anim.barY : snapPx(targetY);
            if (!railGliding)
            {
                drawGoldBar(kLabInnerLeft, itemRight, railBarY, railBarH, 7.5f, true, itemRight - kFibTight);
            }
        }

        float headerMid = (kLabInnerTop + kRailHeaderBottom) * 0.5f;
        float ribbonMaxW = ribbonRight - (kLabInnerLeft + kFibPad) - 30.0f;
        if (!utilFoc && state.depth > 0)
        {
            float crumbCap = state.depth >= 2 ? 11.0f : kTypeHeading;
            drawBreadcrumb(def, state, kLabInnerLeft + kFibPad, headerMid, crumbCap, ribbonMaxW, pal, true);
        }
        else
        {
            int u = state.railCursor - def.categoryCount;
            const char* hdr = (utilFoc && u >= 0 && u < uCount) ? utils[u].name : pageTitle(def, state.stack[0]);
            fitDisplay(kLabInnerLeft + kFibPad, headerMid - kTypeHeading * 0.5f, hdr, pal.activeTabText, kTypeHeading,
                       ribbonMaxW, 0);
        }
        float verScale = scaleForCap(kTypeMicro);
        const char* rightTag = scopeTag != NULL ? scopeTag : TM_VERSION_MARK;
        gfx::Rgba rightCol = scopeTag != NULL ? pal.accentTop : pal.mutedText;
        float verW = boldWidth(rightTag, verScale);
        boldText(cx(kLabInnerRight - kFibGap) - verW, textYForCap(headerMid - kTypeMicro * 0.5f, verScale),
                 rightTag, rightCol, verScale, verScale);

        if (railGliding)
        {
            drawRailLabels(def, state, pal, utils, uCount, 1, 0.0f, 0.0f);
            drawGoldBar(kLabInnerLeft, itemRight, railBarY, railBarH, 7.5f, true, itemRight - kFibTight);
            gfx::ScissorState sc;
            if (gfx::pushScissor(0.0f, railBarY, 640.0f, railBarY + railBarH, sc))
            {
                drawRailLabels(def, state, pal, utils, uCount, 2, railBarY, railBarY + railBarH);
                gfx::popScissor(sc);
            }
        }
        else
        {
            drawRailLabels(def, state, pal, utils, uCount, 0, 0.0f, 0.0f);
        }
    }

    void computeTabWidths(const MenuDef& def, float* outWidths)
    {
        // Standard 7-tab Home Lab widths spanning x 76..564 (sum 458 + 6*5 gaps = 488).
        static const float kTabWidths[7] = {44.0f, 82.0f, 46.0f, 82.0f, 64.0f, 52.0f, 88.0f};
        u8 n = def.categoryCount > 7 ? 7 : def.categoryCount;
        if (n == 0)
        {
            return;
        }
        if (n == 7 && def.categoryPages != NULL && def.categoryPages[0] == pages::P_GENERAL
            && def.categoryPages[6] == pages::P_STAGE_CAST)
        {
            for (u8 i = 0; i < 7; i++)
            {
                outWidths[i] = kTabWidths[i];
            }
            return;
        }
        float totalWeight = 0.0f;
        float weights[7];
        for (u8 i = 0; i < n; i++)
        {
            u8 pg = def.categoryPages != NULL ? def.categoryPages[i] : i;
            weights[i] = pg < 7 ? kTabWidths[pg] : 68.0f;
            totalWeight += weights[i];
        }
        float avail = 488.0f - static_cast<float>(n - 1) * kFibTight;
        float used = 0.0f;
        for (u8 i = 0; i < n; i++)
        {
            float tw = (i + 1 == n) ? (avail - used) : (avail * weights[i] / totalWeight);
            outWidths[i] = tw;
            used += tw;
        }
    }

    static void drawTabsChrome(const MenuDef& def, const MenuState& state, const MenuPalette& pal)
    {
        float innerW = kLabInnerRight - kLabInnerLeft;
        drawHeaderBand(kTabsBarBottom, pal);

        float paneTop = kTabsBodyTop;
        if (state.depth > 0)
        {
            gradBox(kLabInnerLeft, kTabsBodyTop, innerW, kTabsCrumbBottom - kTabsBodyTop, pal.descTop,
                    pal.descBot);
            fillBox(kLabInnerLeft, kTabsCrumbBottom, innerW, kFibHair, pal.divider);
            paneTop = kLabSubBodyTop;
        }
        gradBox(kLabInnerLeft, paneTop, innerW, kLabDescTop - paneTop, pal.baseTop, pal.baseBot);

        float tabWidths[7];
        computeTabWidths(def, tabWidths);
        float tabY = 36.0f;
        float tabH = kFibRowH;
        float tabMidY = tabY + tabH * 0.5f;
        const CtrlSpec& cs = ctrlSpec(state.controllerType);
        float pillW24 = gw(24.0f);
        if (cs.txtTabL != NULL)
        {
            drawGlossyPillBadge(cx(57.5f) - pillW24 * 0.5f, tabMidY - 9.0f, pillW24, 18.0f, kLabBtnLightTop,
                                kLabBtnLightBot);
        }
        float rPillW = gw((cs.roundBits & 8) != 0 ? 18.0f : 24.0f);
        drawGlossyPillBadge(cx(582.5f) - rPillW * 0.5f, tabMidY - 9.0f, rPillW, 18.0f, kLabBtnLightTop,
                            kLabBtnLightBot);

        BevelCols accentBevel = {pal.accentTop, pal.accentBot, pal.accentSheen, pal.accentEdge};
        BevelCols tabBevel = {pal.tabTop, pal.tabBot, pal.bevelLight, pal.bevelDark};
        float tx = 76.0f;
        for (u8 i = 0; i < def.categoryCount && i < 7; i++)
        {
            float tw = tabWidths[i];
            bool activeTab = i == state.category;
            bevelBox(tx, tabY, tw, tabH, activeTab ? accentBevel : tabBevel);
            tx += tw + kFibTight;
        }

        float capScale = scaleForCap(kTypeMeta);
        float capY = textYForCap(tabMidY - kTypeMeta * 0.5f, capScale);
        if (cs.txtTabL != NULL)
        {
            fitText(57.5f, capY, cs.txtTabL, kLabBtnDarkText, capScale, 24.0f, true);
        }
        fitText(582.5f, capY, cs.txtTabR, kLabBtnDarkText, capScale, 24.0f, true);

        float labelTop = tabMidY - kTabsCap * 0.5f;
        tx = 76.0f;
        for (u8 i = 0; i < def.categoryCount && i < 7; i++)
        {
            float tw = tabWidths[i];
            int catPage = def.categoryPages[i];
            const char* label = NULL;
            if (catPage == pages::P_SCENARIOS
                && (pages::practiceMenuState()->activeDrill != 0
                    || pages::scenarioMenuState()->preset != pages::kPresetOff))
            {
                label = pageTitle(def, catPage);
            }
            else
            {
                label = (def.tabLabels != NULL && def.tabLabels[i] != NULL) ? def.tabLabels[i] : pageTitle(def, catPage);
            }
            gfx::Rgba col = i == state.category ? pal.activeTabText : pal.tabInactiveText;
            fitDisplay(tx + tw * 0.5f, labelTop, label, col, kTabsCap, tw - 6.0f, 1);
            tx += tw + kFibTight;
        }

        if (state.depth > 0)
        {
            const char* scopeTag = osdScopeSubtitle(def, state.stack[state.depth]);
            float crumbMid = (kTabsBodyTop + kTabsCrumbBottom) * 0.5f;
            drawBreadcrumb(def, state, kTabsNameX, crumbMid, kTypeMeta, scopeTag != NULL ? 330.0f : 520.0f, pal);
            if (scopeTag != NULL)
            {
                float sc = scaleForCap(kTypeMicro);
                float tw = boldWidth(scopeTag, sc);
                boldText(cx(kLabInnerRight - kFibPad) - tw, textYForCap(crumbMid - kTypeMicro * 0.5f, sc), scopeTag,
                         pal.accentTop, sc, sc);
            }
        }
    }

#ifndef __MWERKS__
    static void drawPlainChrome(const Page& p, const MenuPalette& pal)
    {
        drawHeaderBand(kRailHeaderBottom, pal);
        gradBox(kLabInnerLeft, kRailBodyTop, kLabInnerRight - kLabInnerLeft, kLabDescTop - kRailBodyTop, pal.baseTop,
                pal.baseBot);
        fitDisplay(kLabInnerLeft + kFibPad, (kLabInnerTop + kRailHeaderBottom) * 0.5f - kTypeHeading * 0.5f, p.title,
                   0, kTypeHeading, 536.0f, 2);
    }
#endif
#pragma dont_inline reset

    struct LabPaneGeom {
        float rowTop, subRowTop, scrollH, subScrollH;
        float hlLeft, hlRight, nameX, nameMaxW;
        float pillLeft, pillRight, valCenter, valMaxW;
    };

    struct LabRowsCtx {
        const MenuDef* def;
        const MenuState* state;
        const Page* p;
        const LabPaneGeom* g;
        const MenuPalette* pal;
        const int* visIdx;
        const int* visOrd;
        int visN;
        float rowTop;
        float scrollY;
        float sxOff;
        float nudgeOff;
        float scale;
        float paneAlpha;
        u8 pageId;
        bool diPicking;
    };

    // 2-pass GX batched row content drawer:
    // passMode: 0 = settled, 1 = unfocused pass 1, 2 = focused scissor-lens pass 2.
#pragma dont_inline on
    static void drawLabRowsLayer(const LabRowsCtx& c, int passMode, float lensTop, float lensBot)
    {
        const MenuDef& def = *c.def;
        const MenuState& state = *c.state;
        const Page& p = *c.p;
        const LabPaneGeom& g = *c.g;
        const MenuPalette& pal = *c.pal;
        float hlR = g.hlRight + c.sxOff;
        float pilL = g.pillLeft + c.sxOff;
        float pilR = g.pillRight + c.sxOff;
        int cur = state.cursor[c.pageId];
        float capOffset = (kLabRowH - kLabRowCap) * 0.5f;
        float sumScale = scaleForCap(kTypeMeta);
        float sumMaxW = w((hlR - 26.0f) - pilL);
        enum { kMaxVis = kLabVisibleRows + 4 };
        u8 rFlags[kMaxVis];
        const char* rVal[kMaxVis];
        char buf[32];
        int visN = c.visN > kMaxVis ? kMaxVis : c.visN;

        for (int r = 0; r < visN; r++)
        {
            float y = c.rowTop + static_cast<float>(c.visOrd[r]) * kLabRowPitch - c.scrollY;
            if (passMode == 2 && (y + kLabRowH <= lensTop || y >= lensBot))
            {
                rFlags[r] = 0x80u;
                rVal[r] = NULL;
                continue;
            }
            int i = c.visIdx[r];
            const Option& o = p.options[i];
            bool selected = passMode == 2 ? true : (passMode == 0 && !state.railFocus && i == cur);
            bool on = active(o) && (!c.diPicking || (!state.railFocus && i == cur));
            bool grey = false;
            const char* value = valueText(def, o, buf, sizeof(buf), grey);
            bool hasVal = value != NULL && value[0] != '\0';
            bool isHi = hasVal && optionHighlighted(def, c.pageId, o);
            rFlags[r] = static_cast<u8>((selected ? 1u : 0u) | (on ? 2u : 0u) | (hasVal ? 4u : 0u)
                                        | (isHi ? 8u : 0u) | (grey ? 16u : 0u));
            rVal[r] = (value == buf) ? NULL : value;

            if (hasVal)
            {
                drawValuePill(pilL, pilR, y, kLabRowH, isHi, on, selected);
                if (selected && hasValue(o) && on)
                {
                    bool nudged = (i == cur && c.nudgeOff != 0.0f);
                    gfx::Rgba arrCol = nudged ? kLabWhiteText : (isHi ? kLabFocusGold : kLabGoldInk);
                    drawValueArrows(pilL, pilR, y, kLabRowH, scaleAlpha(arrCol, c.paneAlpha));
                }
            }
            else if (o.kind == kKindMenu)
            {
                gfx::Rgba chevCol = selected ? (on ? kLabGoldInk : kLabGoldInkMuted)
                                             : (on ? pal.mutedText : kTextDisabled);
                drawSubmenuChevron(hlR - 10.0f, y, scaleAlpha(chevCol, c.paneAlpha));
            }
        }

        for (int r = 0; r < visN; r++)
        {
            u8 rf = rFlags[r];
            if ((rf & 0x80u) != 0)
            {
                continue;
            }
            float y = c.rowTop + static_cast<float>(c.visOrd[r]) * kLabRowPitch - c.scrollY;
            int i = c.visIdx[r];
            const Option& o = p.options[i];
            bool selected = (rf & 1u) != 0;
            bool on = (rf & 2u) != 0;
            bool hasVal = (rf & 4u) != 0;
            bool isHi = (rf & 8u) != 0;
            bool grey = (rf & 16u) != 0;

            float ty = textYForCap(y + capOffset, c.scale);
            gfx::Rgba nameCol = scaleAlpha(selected ? (on ? kLabGoldInk : kLabGoldInkMuted)
                                                    : (on ? kText : kTextDisabled),
                                           c.paneAlpha);
            fitText(g.nameX + c.sxOff, ty, o.name, nameCol, c.scale, g.nameMaxW, false);
            if (hasVal)
            {
                const char* value = rVal[r];
                if (value == NULL)
                {
                    bool dummyGrey = false;
                    value = valueText(def, o, buf, sizeof(buf), dummyGrey);
                }
                u8 osdDr = 0, osdSc = 0;
                int osdBit = -1;
                bool isAuto = isOsdToggleOption(def, o, osdBit) && scopedOsdMode(osdDr, osdSc)
                              && osdDisplayState(main::settings(), osdDr, osdSc, osdBit) == kOsdDispAuto;
                gfx::Rgba valCol =
                    (on && !grey)
                        ? (isAuto ? (selected ? kLabGoldInk : pal.accentTop)
                                  : ((selected && !isHi) ? kLabGoldInk : kLabWhiteText))
                        : kTextDisabled;
                float valX = g.valCenter + c.sxOff + ((selected && i == cur) ? c.nudgeOff : 0.0f);
                fitText(valX, ty, value, scaleAlpha(valCol, c.paneAlpha), c.scale, g.valMaxW - 14.0f, true);
            }
            else if (o.kind == kKindMenu)
            {
                const char* sum = main::extraSubmenuSummary(static_cast<u8>(o.max), buf, sizeof(buf));
                if (sum != NULL && sum[0] != '\0')
                {
                    bool hasOv = pageHasOverride(def, o.max);
                    float rawW = gfx::textWidth(sum, sumScale);
                    float sx = (rawW > sumMaxW && rawW > 0.0f) ? (sumScale * sumMaxW / rawW) : sumScale;
                    float textW = rawW > sumMaxW ? sumMaxW : rawW;
                    gfx::Rgba sumCol = selected ? (on ? kLabGoldInk : kLabGoldInkMuted)
                                                : (on ? (hasOv ? pal.accentTop : pal.mutedText) : kTextDisabled);
                    gfx::text(cx(hlR - 25.0f) - textW, textYForCap(y + (kLabRowH - kTypeMeta) * 0.5f, sumScale),
                              sum, scaleAlpha(sumCol, c.paneAlpha), sx, sumScale);
                }
            }
        }
    }
#pragma dont_inline reset

    void menuDraw(const MenuDef& def, MenuState& state)
    {
        float scale = scaleForCap(kLabRowCap);
        if (gfx::lineHeight(scale) <= 0.0f)
        {
            return;
        }
        u8 pageId = state.stack[state.depth];
        const Page& p = pageAt(def, pageId);
        int cur = state.cursor[pageId];
        int first = state.scroll[pageId];
        int visRows = visibleRowLimit(def, state);
        bool railMode = isRailStyle(def);
        s_rail = railMode;
        s_pageId = pageId;
        s_allowShowInactive = allowShowInactive(def, pageId);
        if (!state.railFocus && p.count > 0 && (cur >= p.count || !selectable(p.options[cur])))
        {
            cur = nearestSelectable(p, cur);
            state.cursor[pageId] = static_cast<u8>(cur);
            fixScroll(p, static_cast<u8>(cur), state.scroll[pageId], visRows);
            first = state.scroll[pageId];
        }
        bool tabsMode = isTabsStyle(def);

        static const LabPaneGeom kGeom[2] = {
            {kRailRowTop, kRailSubRowTop, kRailScrollH, kRailSubScrollH, kRailHlLeft, kRailHlRight, kRailNameX,
             kRailNameMaxW, kRailPillLeft, kRailPillRight, kRailValCenter, kRailValMaxW},
            {kTabsRowTop, kTabsSubRowTop, kTabsScrollH, kTabsSubScrollH, kTabsHlLeft, kTabsHlRight, kTabsNameX,
             kTabsNameMaxW, kTabsPillLeft, kTabsPillRight, kTabsValCenter, kTabsValMaxW}
        };
        const LabPaneGeom& g = kGeom[tabsMode ? 1 : 0];
        float openDy = 0.0f;
        if (s_anim.openTick > 0)
        {
            float ot = easeOutCubic(static_cast<float>(9 - s_anim.openTick) / 8.0f);
            openDy = snapPx((1.0f - ot) * 6.0f);
            s_anim.openTick--;
        }
        float sxOff = 0.0f;
        float paneAlpha = 1.0f;
        stepPaneSlide(s_anim.slideTick, s_anim.slideMax, s_anim.slideDir, sxOff, paneAlpha);
        float nudgeOff = 0.0f;
        if (s_anim.nudgeTick > 0)
        {
            float nt = 1.0f - easeOutQuart(static_cast<float>(5 - s_anim.nudgeTick) / 4.0f);
            nudgeOff = static_cast<float>(s_anim.nudgeDir) * nt * 3.0f;
            s_anim.nudgeTick--;
        }
        float baseRowTop = state.depth > 0 ? g.subRowTop : g.rowTop;
        float rowTop = baseRowTop + openDy;
        float scrollH = state.depth > 0 ? g.subScrollH : g.scrollH;

        // Smooth 60fps list scroll offset (snaps cleanly on page/depth/category switch).
        bool pageChanged = !s_anim.hasScroll || s_anim.lastPage != pageId || s_anim.lastDepth != state.depth;
        float targetScrollY = static_cast<float>(first) * kLabRowPitch;
        s_anim.scrollY = pageChanged ? targetScrollY : chase60(s_anim.scrollY, targetScrollY, 0.52f);
        s_anim.hasScroll = 1;
        bool scrolling = (s_anim.scrollY < targetScrollY - 0.25f || s_anim.scrollY > targetScrollY + 0.25f);
        float drawScrollY = scrolling ? s_anim.scrollY : targetScrollY;

        int drawStart = first;
        int drawMax = visRows;
        if (scrolling)
        {
            drawStart = static_cast<int>(drawScrollY / kLabRowPitch) - 1;
            if (drawStart < 0)
            {
                drawStart = 0;
            }
            drawMax = visRows + 3;
        }
        enum { kMaxDrawRows = kLabVisibleRows + 4 };
        if (drawMax > kMaxDrawRows)
        {
            drawMax = kMaxDrawRows;
        }

        // Gather visible rows intersecting the viewport (plus 1 row above/below while scrolling).
        int totalVis = 0;
        int curOrd = -1;
        int visIdx[kMaxDrawRows];
        int visOrd[kMaxDrawRows];
        int visN = 0;
        for (int i = 0; i < p.count; i++)
        {
            if (hidden(p.options[i]))
            {
                continue;
            }
            if (!state.railFocus && i == cur)
            {
                curOrd = totalVis;
            }
            if (totalVis >= drawStart && visN < drawMax)
            {
                visIdx[visN] = i;
                visOrd[visN] = totalVis;
                visN++;
            }
            totalVis++;
        }

        const MenuPalette& pal = activePalette();
        RailUtilSlot railUtils[kMaxRailUtils];
        int railUtilCnt = railMode ? collectRailUtils(def, railUtils) : 0;
        bool utilFocused = railMode && state.railFocus && state.railCursor >= def.categoryCount
                           && state.railCursor < def.categoryCount + railUtilCnt;

        // 1. Outer frame + layout chrome.
        drawFrameBorder(kLabLeft, kLabRight, kLabTop, kLabBottom, kLabBorder, kLabBorderColor);
        if (railMode)
        {
            drawRailChrome(def, state, pal, railUtils, railUtilCnt, utilFocused);
        }
        else if (tabsMode)
        {
            drawTabsChrome(def, state, pal);
        }
#ifndef __MWERKS__
        else
        {
            drawPlainChrome(p, pal);
        }
#endif

        // 2. Option rows (or clean utility action summary card when a left-rail utility is highlighted).
        bool diPicking = diPickerActiveFor(pageId, state);
        if (utilFocused)
        {
            s_anim.lastPage = pageId;
            s_anim.lastDepth = state.depth;
            // Flat right-pane action prompt (no nested bordered card, no repeated title/description).
            int u = state.railCursor - def.categoryCount;
            const RailUtilSlot& us = railUtils[u];
            bool confirming = !us.isCredits && us.label != NULL && us.label[0] != '\0';
            const CtrlSpec& cs = ctrlSpec(state.controllerType);
            float paneCenter = (kRailPaneLeft + kLabInnerRight) * 0.5f;
            float midY = (kRailBodyTop + kLabDescTop) * 0.5f;
            gfx::Rgba ruleCol = confirming ? kLabFocusGold : pal.divider;
            fillBox(paneCenter - 48.0f, midY - 26.0f, 96.0f, kFibHair, ruleCol);
            const char* prompt = confirming ? "Confirm Reset" : us.name;
            float approxW = gw(18.0f + kFibTight) + gfx::textWidth(prompt, scaleForCap(kTypeMeta));
            drawFooterBadge(cx(paneCenter) - approxW * 0.5f, midY, 18.0f, cs.txtA, prompt, kBtnA,
                            kBadgeRound | kBadgeTightGap, confirming ? kLabFocusGold : kText);
            fillBox(paneCenter - 48.0f, midY + 24.0f, 96.0f, kFibHair, ruleCol);
        }
        else
        {
            float hlL = g.hlLeft + sxOff;
            float hlR = g.hlRight + sxOff;
            float pilL = g.pillLeft + sxOff;
            bool hasBar = (!state.railFocus && curOrd >= 0 && curOrd >= first && curOrd < first + visRows);
            bool barGliding = false;
            float barDrawY = 0.0f;
            float stripeR = 0.0f;
            if (hasBar)
            {
                const Option& so = p.options[cur];
                bool selHasVal = hasValue(so)
                                 || ((so.kind == kKindFunc || so.kind == kKindInfo) && so.data != NULL
                                     && static_cast<const char*>(so.data)[0] != '\0');
                float targetY = baseRowTop + (curOrd - first) * kLabRowPitch;
                bool snap = !s_anim.valid || s_anim.lastRail != 0 || s_anim.lastPage != pageId
                            || s_anim.lastDepth != state.depth;
                s_anim.barY = snap ? targetY : chase60(s_anim.barY, targetY, 0.52f);
                s_anim.valid = 1;
                s_anim.lastRail = 0;
                s_anim.lastPage = pageId;
                s_anim.lastDepth = state.depth;
                barGliding = (s_anim.barY < targetY - 0.25f || s_anim.barY > targetY + 0.25f);
                barDrawY = (barGliding ? s_anim.barY : snapPx(targetY)) + openDy;
                stripeR = (so.kind == kKindMenu && main::extraLoaded())
                              ? 0.0f
                              : (selHasVal ? (pilL + 4.5f) : (hlR - 18.0f));
            }
            else
            {
                s_anim.lastPage = pageId;
                s_anim.lastDepth = state.depth;
            }

            bool lensActive = hasBar && (barGliding || scrolling);
            bool clipList = scrolling || sxOff != 0.0f;
            gfx::ScissorState listSc;
            bool listClipped = false;
            bool listVisible = true;
            if (clipList)
            {
                float clipL = cx(railMode ? kRailPaneLeft : kLabInnerLeft);
                float clipR = cx(kLabScrollLeft - 2.0f);
                float clipT = (tabsMode && state.depth > 0) ? kLabSubBodyTop : kLabBodyTop;
                listClipped = gfx::pushScissor(clipL, clipT, clipR, kLabDescTop, listSc);
                listVisible = listClipped;
            }

            if (listVisible)
            {
                LabRowsCtx rctx = {
                    &def, &state, &p, &g, &pal, visIdx, visOrd, visN, rowTop, drawScrollY,
                    sxOff, nudgeOff, scale, paneAlpha, pageId, diPicking
                };
                setBarAlpha(paneAlpha);
                for (int r = 0; r < visN; r++)
                {
                    float y = rowTop + static_cast<float>(visOrd[r]) * kLabRowPitch - drawScrollY;
                    drawSlantBar(hlL, hlR, y, kLabRowH, false, kLabRowSlateTop, kLabRowSlateBot, kLabRowSlateEdge);
                }
                if (lensActive)
                {
                    // Pass 1: unfocused rows, then gliding Gold Bar, then Pass 2 hardware scissor lens.
                    drawLabRowsLayer(rctx, 1, 0.0f, 0.0f);
                    drawGoldBar(hlL, hlR, barDrawY, kLabRowH, 8.5f, false, stripeR);
                    gfx::ScissorState lensSc;
                    if (gfx::pushScissor(0.0f, barDrawY, 640.0f, barDrawY + kLabRowH, lensSc))
                    {
                        drawLabRowsLayer(rctx, 2, barDrawY, barDrawY + kLabRowH);
                        gfx::popScissor(lensSc);
                    }
                }
                else
                {
                    // Settled rest parity: Gold Bar -> 2-pass batched pills/chevrons then text.
                    if (hasBar)
                    {
                        drawGoldBar(hlL, hlR, barDrawY, kLabRowH, 8.5f, false, stripeR);
                    }
                    drawLabRowsLayer(rctx, 0, 0.0f, 0.0f);
                }
                setBarAlpha(1.0f);
            }
            if (listClipped)
            {
                gfx::popScissor(listSc);
            }
            drawLabScrollBar(totalVis, drawScrollY / kLabRowPitch, visRows, rowTop, scrollH, pal);

            // 4. Optional page-specific overlay from extra (e.g. Fighter Swap stock icon).
            main::extraDrawPageOverlay(pageId, railMode);
        }

        // 5. Shared 1-line description strip, unified vector button footer, and bottom inner shadow.
        drawDescStrip(def, state, pageId, cur, p, pal, railUtils, railUtilCnt);
        drawFooterStrip(def, state, pageId, p, cur, pal);
        float iw = kLabInnerRight - kLabInnerLeft;
        fillBox(kLabInnerLeft, kLabInnerBottom - 2.0f, iw, 2.0f, pal.bevelDark);
    }

    void menuDrawClosing()
    {
        if (s_anim.closeTick == 0)
        {
            return;
        }
        float alpha = 1.0f - easeOutQuart(static_cast<float>(5 - s_anim.closeTick--) / 4.0f);
        gfx::fillRect(0.0f, 0.0f, 640.0f, 480.0f, scaleAlpha(kLabModalBackdrop, alpha * 0.6f));
    }
}
}
