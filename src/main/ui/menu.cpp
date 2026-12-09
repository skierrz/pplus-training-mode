#include "main/ui/menu_internal.h"

#include <stddef.h>
#include <cstdio>
#include <string.h>
#include <gf/gf_pad_status.h>

#include "main/cpu/actions.h"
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
    using namespace menu_detail;

    namespace menu_detail {
        MenuCoreState g_menuCore;
    }
    bool g_menuQuiet = false;
    bool g_showInactiveRows = false;

#pragma force_active on
    void setMenuScope(const MenuScope* scope)
    {
        g_menuCore.scope = scope;
    }

    const MenuScope* menuScope()
    {
        return g_menuCore.scope;
    }
#pragma force_active reset



    static bool isLabMenu(const MenuDef& def);

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    bool menu_detail::allowShowInactive(const MenuDef& def, int pageId)
    {
        return g_showInactiveRows && (def.categoryCount == 0 || pageId == pages::P_STAGE_CAST);
    }

    bool menu_detail::isTabsStyle(const MenuDef& def)
    {
        return def.categoryCount > 0 && main::settings().controls.menuStyle == main::kMenuStyleTabs;
    }

    bool menu_detail::isRailStyle(const MenuDef& def)
    {
        return def.categoryCount > 0 && main::settings().controls.menuStyle != main::kMenuStyleTabs;
    }

    int menu_detail::visibleRowLimit(const MenuDef& def, const MenuState& state)
    {
        return (isTabsStyle(def) && state.depth > 0) ? style::kLabSubVisibleRows : style::kLabVisibleRows;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    SoloChoiceKind menu_detail::soloChoiceKind(const MenuDef& def, const Option& o)
    {
        if (g_menuCore.scope == NULL || !g_menuCore.scope->soloP1Values || !isLabMenu(def) || o.kind != kKindChoice
            || (o.flags & kFlagScratch) != 0)
        {
            return kSoloNone;
        }
        u16 off = o.offset;
        if (off == static_cast<u16>(offsetof(main::Settings, display.inputViewer))
            || off == static_cast<u16>(offsetof(main::Settings, display.hitboxes))
            || off == static_cast<u16>(offsetof(main::Settings, display.heatmap))
            || off == static_cast<u16>(offsetof(main::Settings, display.grabVisualizer))
            || off == static_cast<u16>(offsetof(main::Settings, stageOptions.ledgeGrabBox)))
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

    void auditionAudioCue(int soundId)
    {
        auditionAudioCueStyled(soundId, 1.0f, 0);
    }

    void auditionAudioCueStyled(int soundId, float vol, int autoStopFrames)
    {
        g_menuCore.audioAuditioned = true;
        if (!g_menuQuiet)
        {
            TM_LOG("ui: sound %d (handle %d)\n", soundId,
                   game::playSoundStyled(soundId, game::kDryMenuSounds != 0, vol, 1.0f, autoStopFrames));
        }
    }

    // Only the extra module calls it: kept from the linker's stripping.
#pragma force_active on
    u8* menuScratch()
    {
        return g_menuCore.scratchBuf.bytes;
    }
#pragma force_active reset

    static u8* valueAt(const MenuDef& def, const Option& o)
    {
        return ((o.flags & kFlagScratch) ? g_menuCore.scratchBuf.bytes : def.values()) + o.offset;
    }

    int activeRow()
    {
        return g_menuCore.activeRow;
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

#ifdef __MWERKS__
#pragma dont_inline on
#endif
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
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    bool hasValue(const Option& o)
    {
        return static_cast<u32>(o.kind - kKindChoice) <= (kKindToggle - kKindChoice);
    }

    static bool stored(const Option& o)
    {
        return hasValue(o) && !(o.flags & kFlagUnavailable);
    }

    int menu_detail::clampTo(const Option& o, int v)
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
    }

    static bool hiddenByScope(int pageId, const Option& o)
    {
        if (g_menuCore.scope == NULL)
        {
            return false;
        }
        if (o.kind == kKindMenu && o.max >= 0 && o.max < 64)
        {
            u32 pg = static_cast<u32>(o.max);
            u32 mask = pg < 32u ? g_menuCore.scope->hiddenPagesLo : g_menuCore.scope->hiddenPagesHi;
            if ((mask & (1u << (pg & 31u))) != 0u)
            {
                return true;
            }
        }
        if (o.kind == kKindFunc && o.onChange != NULL)
        {
            if (g_menuCore.scope->hideBrawlTraining && o.onChange == lab::openTrainingMenu)
            {
                return true;
            }
            if (g_menuCore.scope->hideCredits && o.onChange == lab::openCreditsModal)
            {
                return true;
            }
            if (g_menuCore.scope->hideResetSettings && o.onChange == lab::resetAllPressed)
            {
                return true;
            }
        }
        return g_menuCore.scope->hideOption != NULL && g_menuCore.scope->hideOption(static_cast<u8>(pageId), o);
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
                if (respectScope && g_menuCore.scope != NULL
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
    const char* menu_detail::choiceLabel(const Option& o, int idx)
    {
        if (o.data == NULL)
        {
            return "";
        }
#ifdef __MWERKS__
        if (o.min != 0)
        {
            if (!pages::pageStringsReady())
            {
                return "";
            }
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
#ifdef __MWERKS__
#pragma dont_inline on
#endif
    bool menu_detail::hidden(const Option& o)
    {
        if ((o.flags & kFlagHidden) && o.name == NULL)
        {
            return true;
        }
        if (g_menuCore.rail && (o.flags & kFlagTabsOnly) != 0)
        {
            return true;
        }
        if (hiddenByScope(g_menuCore.pageId, o))
        {
            return true;
        }
        if (g_menuCore.pageId == pages::P_COUNTER_POOL && (o.flags & kFlagBit) != 0)
        {
            u16 base = static_cast<u16>(offsetof(main::Settings, cpuTables.poolBits));
            if (o.offset >= base && o.offset < base + 24)
            {
                int rel = static_cast<int>(o.offset - base);
                int cat = rel >> 3;
                int byteIdx = rel & 7;
                int bitIdx = 0;
                for (u8 m = static_cast<u8>(o.min); m > 1; m >>= 1)
                {
                    bitIdx++;
                }
                const cpu::Action* a = cpu::action(cat, (byteIdx << 3) + bitIdx);
                if (a != NULL && a->playSlot >= 1 && a->playSlot <= 12)
                {
                    u8 curByte = main::settings().cpuTables.poolBits[cat][byteIdx];
                    if (!record::slotHasInputs(main::kSideCpu, a->playSlot - 1) && (curByte & o.min) == 0)
                    {
                        return true;
                    }
                }
            }
        }
        return !g_menuCore.allowShowInactive && (o.flags & kFlagHideWhenDisabled) != 0 && o.enabled != NULL && !o.enabled();
    }

    bool menu_detail::selectable(const Option& o)
    {
        if (hidden(o))
        {
            return false;
        }
        bool disabled = o.enabled != NULL && !o.enabled();
        if (disabled && !(g_menuCore.allowShowInactive && (o.flags & kFlagHideWhenDisabled) != 0))
        {
            return false;
        }
        return !(kSkipUnavailableRows && (o.flags & kFlagUnavailable));
    }

    // Its value can change / A does something.
    bool menu_detail::active(const Option& o)
    {
        return selectable(o) && (o.enabled == NULL || o.enabled()) && !(o.flags & kFlagUnavailable);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

#ifdef __MWERKS__
#pragma dont_inline on
#endif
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

    int menu_detail::nearestSelectable(const Page& p, int from)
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
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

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



#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void enterPage(MenuState& state, const MenuDef& def, int id, bool keepCursor = false)
    {
        if (id == pages::P_OLIMAR)
        {
            pages::olimarSyncFromSettings();
        }
        else if (id == pages::P_SLOT_CHANCES)
        {
            pages::syncSlotChancesSide();
        }
        g_menuCore.rail = isRailStyle(def);
        g_menuCore.pageId = static_cast<u8>(id);
        g_menuCore.allowShowInactive = allowShowInactive(def, id);
        const Page& p = pageAt(def, id);
        if (keepCursor)
        {
            if (p.count > 0 && (state.cursor[id] >= p.count || !selectable(p.options[state.cursor[id]])))
            {
                state.cursor[id] = static_cast<u8>(nearestSelectable(p, state.cursor[id]));
            }
        }
        else
        {
            int first = nextRow(p, -1, 1);
            state.cursor[id] = static_cast<u8>(first < 0 ? 0 : first);
            state.scroll[id] = 0;
        }
        fixScroll(p, state.cursor[id], state.scroll[id], visibleRowLimit(def, state));
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif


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
        g_menuCore.anim.slideTick = frames;
        g_menuCore.anim.slideMax = frames;
        g_menuCore.anim.slideDir = dir;
    }

    void menuAnim(bool open)
    {
        g_menuCore.anim.openTick = open ? 8 : 0;
        g_menuCore.anim.closeTick = open ? 0 : 4;
        if (open)
        {
            clearRailWrapDetent();
            g_menuCore.anim.slideTick = 0;
            g_menuCore.anim.slideMax = 0;
            g_menuCore.anim.slideDir = 0;
            g_menuCore.anim.nudgeTick = 0;
            g_menuCore.anim.valid = 0;
            g_menuCore.anim.hasScroll = 0;
        }
    }

    void menuReset(const MenuDef& def, MenuState& state)
    {
        memset(&g_menuCore.anim, 0, sizeof(g_menuCore.anim));
        clearRailWrapDetent();
        memset(&state, 0, sizeof(state));
        pages::clearResetDataConfirm();
        g_showInactiveRows = false;
        state.openStart = true;
        // Sidebar mode lands active Solo-Gold focus consistently on the Left Rail
        // (category 0, depth 0) so Start -> Up -> A reaches Return to Mode Select
        // deterministically; Top Tabs and plain menus focus the options pane.
        state.railFocus = isRailStyle(def);
        state.committedCategory = 0;
        state.stack[0] = def.categoryCount > 0 ? def.categoryPages[0] : 0;
        enterPage(state, def, state.stack[0]);
    }

    // Keep the highlighted row at least kScrollMargin visible rows inside the
    // visible window, clamped at the top and bottom of the visible list.
#ifdef __MWERKS__
#pragma dont_inline on
#endif
    void menu_detail::fixScroll(const Page& p, u8 cur, u8& scroll, int visRows)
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
        bool sameCommitted = (cat == state.committedCategory);
        if (!keepRailFocus)
        {
            if (!sameCommitted)
            {
                if (state.committedCategory < def.categoryCount)
                {
                    u8 prevRoot = def.categoryPages[state.committedCategory];
                    state.cursor[prevRoot] = 0;
                    state.scroll[prevRoot] = 0;
                }
                for (int d = 0; d <= state.depth; d++)
                {
                    u8 left = state.stack[d];
                    state.cursor[left] = 0;
                    state.scroll[left] = 0;
                }
            }
            state.committedCategory = cat;
        }
        state.category = cat;
        state.depth = 0;
        u8 pageId = def.categoryPages[cat];
        state.stack[0] = pageId;
        state.railCursor = cat;
        state.railFocus = keepRailFocus;
        state.resetConfirmPage = 0;
        enterPage(state, def, pageId, sameCommitted);
    }

    void menuEnsurePaneFocus(const MenuDef& def, MenuState& state)
    {
        if (isRailStyle(def))
        {
            if (def.categoryCount > 0)
            {
                u8 cat = state.committedCategory < def.categoryCount ? state.committedCategory : 0;
                bool validParked = (state.railCursor == cat && state.category == cat && state.depth < kMaxDepth
                                    && state.stack[0] == def.categoryPages[cat]
                                    && state.stack[state.depth] < def.pageCount);
                if (!validParked)
                {
                    switchCategory(def, state, cat, true);
                    return;
                }
                // Keep parked category/submenu/row intact while landing active
                // Solo-Gold focus cleanly on the Left Rail.
                state.railFocus = true;
                state.railCursor = cat;
                state.category = cat;
                state.resetConfirmPage = 0;
                enterPage(state, def, state.stack[state.depth], true);
                return;
            }
            state.railFocus = false;
            state.depth = 0;
            state.stack[0] = 0;
            enterPage(state, def, 0, true);
            return;
        }
        state.railFocus = false;
        if (def.categoryCount > 0)
        {
            u8 cat = state.committedCategory < def.categoryCount ? state.committedCategory : 0;
            if (state.category != cat || state.depth >= kMaxDepth || state.stack[0] != def.categoryPages[cat]
                || state.stack[state.depth] >= def.pageCount)
            {
                switchCategory(def, state, cat, false);
                return;
            }
            state.railCursor = cat;
        }
        else if (state.depth >= kMaxDepth || state.stack[state.depth] >= def.pageCount)
        {
            state.depth = 0;
            state.stack[0] = 0;
        }
        enterPage(state, def, state.stack[state.depth], true);
    }
    static void syncCurrentScroll(const MenuDef& def, MenuState& state)
    {
        u8 shown = state.stack[state.depth];
        g_menuCore.rail = isRailStyle(def);
        g_menuCore.pageId = shown;
        g_menuCore.allowShowInactive = allowShowInactive(def, shown);
        if (!g_menuCore.rail)
        {
            state.railFocus = false;
        }
        fixScroll(pageAt(def, shown), state.cursor[shown], state.scroll[shown], visibleRowLimit(def, state));
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static bool isLabMenu(const MenuDef& def)
    {
#ifdef __MWERKS__
        (void)def;
        return true;
#else
        return def.values != NULL && def.values() == reinterpret_cast<u8*>(&main::settings());
#endif
    }

    bool menu_detail::scopedOsdMode(u8& activeDrill, u8& activeScenario)
    {
        if (g_menuCore.scope != NULL && g_menuCore.scope->directGlobalOsds)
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

    bool menu_detail::isOsdToggleOption(const MenuDef& def, const Option& o, int& bit)
    {
        if (!isLabMenu(def) || o.kind != kKindToggle || (o.flags & kFlagScratch) != 0)
        {
            bit = -1;
            return false;
        }
        bit = osdBitForOffset(o.offset);
        return bit >= 0;
    }

    bool menu_detail::isOsdPresetOption(const MenuDef& def, const Option& o)
    {
        return isLabMenu(def) && o.kind == kKindChoice && (o.flags & kFlagScratch) == 0
               && o.offset == static_cast<u16>(offsetof(main::Settings, osd.preset));
    }

#pragma force_active on
    const char* menu_detail::osdScopeSubtitle(const MenuDef& def, u8 pageId)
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
#pragma force_active reset

    bool menu_detail::optionCanReset(const MenuDef& def, const Option& o)
    {
        if (!stored(o))
        {
            return false;
        }
        if ((o.flags & kFlagScratch) != 0)
        {
            bool resettableScratch = o.offset == kDiDisplayScratchOffset
                                     || o.offset == kShieldSizeScratchOffset
                                     || o.offset == kCtrlByScratchOffset
                                     || o.offset == kRecAfterPlayScratchOffset;
            return resettableScratch && optionValue(def, o) != clampTo(o, o.def);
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


    int menu_detail::collectRailUtils(const MenuDef& def, RailUtilSlot* out)
    {
        const bool labDef = isLabMenu(def);
        const bool hideTrain = labDef && g_menuCore.scope != NULL && g_menuCore.scope->hideBrawlTraining;
        const bool hideReset = labDef && g_menuCore.scope != NULL && g_menuCore.scope->hideResetSettings;
        const bool showCredits = labDef && (g_menuCore.scope == NULL || !g_menuCore.scope->hideCredits)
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

    bool menu_detail::resettableOption(const Option& o)
    {
        if (!stored(o) || !active(o))
        {
            return false;
        }
        if ((o.flags & kFlagScratch) != 0)
        {
            if (o.offset == kDiDisplayScratchOffset || o.offset == kShieldSizeScratchOffset
                || o.offset == kCtrlByScratchOffset || o.offset == kRecAfterPlayScratchOffset)
            {
                return true;
            }
            // Curated mode pages (pageId >= P_COUNT) allow Y: Reset Page on their
            // scratch controls (Mode, Camera, Scenario Presets, etc.).
            return g_menuCore.pageId >= pages::P_COUNT;
        }
        return true;
    }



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
        bool savedRail = g_menuCore.rail;
        bool savedAllow = g_menuCore.allowShowInactive;
        u8 savedPageId = g_menuCore.pageId;
        g_menuCore.rail = isRailStyle(def);
        g_menuCore.pageId = static_cast<u8>(pageId);
        g_menuCore.allowShowInactive = allowShowInactive(def, pageId);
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
        g_menuCore.rail = savedRail;
        g_menuCore.allowShowInactive = savedAllow;
        g_menuCore.pageId = savedPageId;
        return found;
    }

    bool menu_detail::pageHasResettableOptions(const MenuDef& def, int pageId)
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
                g_menuCore.activeRow = row;
                o.onChange();
            }
            return true;
        }
        if ((o.flags & kFlagScratch) != 0)
        {
            int defVal = clampTo(o, o.def);
            if (optionValue(def, o) == defVal)
            {
                return false;
            }
            setOptionValue(def, o, defVal);
            if (o.onChange != NULL)
            {
                g_menuCore.activeRow = row;
                o.onChange();
            }
            return true;
        }
        bool ok = isLabMenu(def) ? main::resetSettingsOption(pageId, row) : defaultOption(def, o);
        if (ok && o.onChange != NULL)
        {
            g_menuCore.activeRow = row;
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
                    // Reset only global OSD popup prefs on P_OSD_MENU; never wipe Home Lab's 22 OSDs
                    // or Overlays & Bars visual tools (Input Timing Bar / Movement FX).
                    main::OsdSettings& osd = main::settings().osd;
                    osd.position = 1; // osd::kPositionSides
                    osd.maxMessages = 3;
                    osd.suggestedOsds = 1;
                    main::settings().osdPresets.flags = 0;
                }
                lab::osdSettingsChanged();
                return game::kSoundConfirm;
            }
            // Direct-global curated OSD page (e.g. Break the Targets!): reset ONLY
            // visible/allowed OSDs on this page; never wipe hidden opponent/Lab OSDs.
            if ((targetPg == pages::P_OSD_INDIVIDUAL || targetPg == pages::P_OSD_MENU)
                && g_menuCore.scope != NULL && g_menuCore.scope->allowedOsdMask != 0u)
            {
                main::resetSettingsPage(targetPg);
                lab::osdSettingsChanged();
                return game::kSoundConfirm;
            }
            if (!main::resetSettingsPage(targetPg))
            {
                return -1;
            }
            // On curated composed pages (pageId >= P_COUNT), also reset visible
            // scratch controls to their declared defaults and invoke their callbacks.
            if (targetPg >= pages::P_COUNT && static_cast<u32>(targetPg) < def.pageCount)
            {
                const Page& p = *def.pages[targetPg];
                for (int i = 0; i < p.count; i++)
                {
                    const Option& o = p.options[i];
                    if ((o.flags & kFlagScratch) == 0 || !stored(o))
                    {
                        continue;
                    }
                    if (hiddenByScope(targetPg, o)
                        || ((o.flags & kFlagHideWhenDisabled) != 0 && o.enabled != NULL && !o.enabled()))
                    {
                        continue;
                    }
                    int defVal = clampTo(o, o.def);
                    if (optionValue(def, o) != defVal)
                    {
                        setOptionValue(def, o, defVal);
                        if (o.onChange != NULL)
                        {
                            g_menuCore.activeRow = i;
                            o.onChange();
                        }
                    }
                }
            }
            struct ResetMap {
                u8 page;
                u8 act;
            };
            static const ResetMap kMap[14] = {
                {pages::P_GENERAL, 1}, {pages::P_CONTROLS, 2}, {pages::P_CPU, 3},
                {pages::P_CPU_COUNTERS, 4}, {pages::P_ADVANCED_COUNTER, 5},
                {pages::P_OSD_MENU, 6}, {pages::P_OSD_INDIVIDUAL, 6},
                {pages::P_STAGE_CAST, 7}, {pages::P_OLIMAR, 8},
                {pages::P_RECORDING, 9}, {pages::P_SLOTS, 10},
                {pages::P_SLOT_CHANCES, 11},
                {pages::P_DISPLAY, 13}, {pages::P_DEBUG, 13}
            };
            u8 act = 0;
            for (int k = 0; k < 14; k++)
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
                main::settings().cpu.options.shieldHealth = cpu::kShieldFull;
                main::settings().cpu.options.controlledBy = 0;
                main::settings().cpu.options.clatterEscape = cpu::kMashNone;
                g_menuCore.scratchBuf.bytes[kShieldSizeScratchOffset] = 0;
                g_menuCore.scratchBuf.bytes[kCtrlByScratchOffset] = 0;
                lab::applyPercent(main::kSideCpu);
                cpu::controlledByChanged();
                main::settings().cpuTables.customDiX = 100;
                main::settings().cpuTables.customDiY = 0;
            }
            else if (act == 4 || act == 5)
            {
                if (act == 4)
                {
                    main::settings().cpu.options.multiReversal = 0;
                    main::settings().cpu.options.adaptiveMode = cpu::kAdaptiveOff;
                    g_menuCore.scratchBuf.bytes[kCounterModeScratchOffset] = 0xFFu;
                }
                cpu::advancedHitsDefaults(main::settings().cpuTables);
                cpu::advancedHitChanged();
            }
            if (act == 6)
            {
                if (g_menuCore.scope == NULL || g_menuCore.scope->allowedOsdMask == 0u)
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
                if (act == 9)
                {
                    main::settings().recording.loop = 0;
                    main::settings().recording.autoRestore = 0;
                    g_menuCore.scratchBuf.bytes[kRecAfterPlayScratchOffset] = 0;
                }
                if (record::positionsSaved() && act == 9)
                {
                    record::hmnModeChanged();
                    record::cpuModeChanged();
                    record::mirroredChanged();
                }
                record::clearDeleteConfirm();
            }
            else if (act == 11)
            {
                record::chanceChanged(main::settings().recording.manageSide, -1);
            }
            else if (act == 13)
            {
                if (targetPg == pages::P_DISPLAY)
                {
                    main::settings().general.diDisplay = 0;
                    main::settings().display.diVectorMode = 0;
                    g_menuCore.scratchBuf.bytes[kDiDisplayScratchOffset] = 0;
                }
            }
            if (g_menuCore.scope != NULL && g_menuCore.scope->onPageReset != NULL)
            {
                g_menuCore.scope->onPageReset(targetPg);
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
                    g_menuCore.activeRow = i;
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



#pragma dont_inline on
    // Shared active-override / training-aid highlight predicate across Toggle,
    // Choice, and Int: vanilla-P+ ON/default options stay neutral at vanilla and
    // highlight on deviation; active training aids/overrides highlight whenever
    // enabled (!= Off / != None), even when active by default.
    bool menu_detail::optionHighlighted(const MenuDef& def, int pageId, const Option& o)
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
        if ((pageId == pages::P_OSD_INDIVIDUAL || pageId == pages::P_COUNTER_POOL)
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

#pragma force_active on
    bool menu_detail::pageHasOverride(const MenuDef& def, int pageId)
    {
        return scanPage(def, pageId, true, 0);
    }
#pragma force_active reset
#pragma dont_inline reset

    bool menu_detail::unavailableLabel(const char* s)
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

    static int counterWheelList(const MenuDef& def, const Option& o)
    {
        if (!isLabMenu(def) || o.kind != kKindChoice || (o.flags & kFlagScratch) != 0)
        {
            return -1;
        }
        u16 off = o.offset;
        if (off == static_cast<u16>(offsetof(main::Settings, cpu.options.counterGround))
            || off == static_cast<u16>(offsetof(main::Settings, cpu.options.advGround)))
        {
            return cpu::kListGround;
        }
        if (off == static_cast<u16>(offsetof(main::Settings, cpu.options.counterAir))
            || off == static_cast<u16>(offsetof(main::Settings, cpu.options.advAir)))
        {
            return cpu::kListAir;
        }
        if (off == static_cast<u16>(offsetof(main::Settings, cpu.options.counterShield))
            || off == static_cast<u16>(offsetof(main::Settings, cpu.options.advShield)))
        {
            return cpu::kListShield;
        }
        return -1;
    }

    static bool choiceSkipped(const MenuDef& def, const Option& o, int idx)
    {
        if (isOsdPresetOption(def, o) && idx == main::kOsdPresetCustom)
        {
            return true;
        }
        const char* lbl = choiceLabel(o, idx);
        if (lbl == NULL || unavailableLabel(lbl))
        {
            return true;
        }
        int list = counterWheelList(def, o);
        if (list < 0)
        {
            return false;
        }
        int kind = cpu::actionKind(list, idx);
        if (kind == cpu::kActionPlaySlot)
        {
            const cpu::Action* a = cpu::action(list, idx);
            return a != NULL && a->playSlot >= 1 && a->playSlot <= 12
                   && !record::slotHasInputs(main::kSideCpu, a->playSlot - 1);
        }
        if (kind == cpu::kActionPlayRandomSlot)
        {
            for (int sl = 0; sl < 12; sl++)
            {
                if (record::slotHasInputs(main::kSideCpu, sl))
                {
                    return false;
                }
            }
            return true;
        }
        return false;
    }

#ifdef __MWERKS__
#pragma force_active on
#endif
    void menu_detail::optionAtEdges(const MenuDef& def, const Option& o, bool& atMin, bool& atMax)
    {
        atMin = false;
        atMax = false;
        int bit = -1;
        if (isOsdToggleOption(def, o, bit))
        {
            u8 dr = 0, sc = 0;
            scopedOsdMode(dr, sc);
            bool curOn = osdDisplayState(main::settings(), dr, sc, bit) != kOsdDispOff;
            atMin = !curOn;
            atMax = curOn;
            return;
        }
        if (isOsdPresetOption(def, o))
        {
            u8 dr = 0, sc = 0;
            int v = scopedOsdMode(dr, sc)
                        ? static_cast<int>(matchOsdPresetForMask(effectiveOsdMask(main::settings(), dr, sc),
                                                                 main::settings().osdPresets))
                        : optionValue(def, o);
            atMin = v <= main::kOsdPresetOff;
            atMax = v >= main::kOsdPresetDefense;
            return;
        }
        SoloChoiceKind sk = soloChoiceKind(def, o);
        if (sk != kSoloNone)
        {
            bool curOn = soloValueOn(sk, optionValue(def, o));
            atMin = !curOn;
            atMax = curOn;
            return;
        }
        int v = optionValue(def, o);
        if (o.kind == kKindToggle)
        {
            atMin = (v == 0);
            atMax = (v != 0);
            return;
        }
        if (o.kind == kKindInt)
        {
            int loVal = (o.flags & kFlagSigned) ? static_cast<s8>(o.min) : o.min;
            atMin = (v <= loVal);
            atMax = (v >= o.max);
            return;
        }
        if (o.kind == kKindChoice)
        {
            bool foundL = false;
            for (int c = v - 1; c >= 0; c--)
            {
                if (!choiceSkipped(def, o, c))
                {
                    foundL = true;
                    break;
                }
            }
            bool foundR = false;
            for (int c = v + 1; c <= o.max; c++)
            {
                if (!choiceSkipped(def, o, c))
                {
                    foundR = true;
                    break;
                }
            }
            atMin = !foundL;
            atMax = !foundR;
        }
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif

    // True if the value changed. When `wrap` is true (A button), toggles/cycles
    // with wrap-around; when `wrap` is false (Left/Right), moves strictly
    // directionally with no wrap so hitting either end triggers Crisp Wall-Tap.
    static bool change(const MenuDef& def, const Option& o, int delta, bool wrap = false)
    {
        if (delta == 0)
        {
            return false;
        }
        int bit = -1;
        if (isOsdToggleOption(def, o, bit))
        {
            u8 dr = 0, sc = 0;
            scopedOsdMode(dr, sc);
            bool curOn = osdDisplayState(main::settings(), dr, sc, bit) != kOsdDispOff;
            if (!wrap && ((delta < 0 && !curOn) || (delta > 0 && curOn)))
            {
                return false;
            }
            toggleOsdBit(main::settings(), dr, sc, bit);
            return true;
        }
        u8 dr = 0, sc = 0;
        if (isOsdPresetOption(def, o) && scopedOsdMode(dr, sc))
        {
            main::Settings& s = main::settings();
            int v = static_cast<int>(matchOsdPresetForMask(effectiveOsdMask(s, dr, sc), s.osdPresets));
            int next = v;
            if (wrap)
            {
                int count = o.max + 1;
                next = (v + 1) % count;
                if (next == main::kOsdPresetCustom)
                {
                    next = main::kOsdPresetOff;
                }
            }
            else if (delta < 0)
            {
                if (v <= main::kOsdPresetOff)
                {
                    return false;
                }
                next = (v == main::kOsdPresetCustom) ? static_cast<int>(main::kOsdPresetDefense) : (v - 1);
            }
            else
            {
                if (v >= main::kOsdPresetDefense)
                {
                    return false;
                }
                next = v + 1;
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
            int v = optionValue(def, o);
            bool curOn = soloValueOn(sk, v);
            if (!wrap && ((delta < 0 && !curOn) || (delta > 0 && curOn)))
            {
                return false;
            }
            int next = (sk == kSoloP1Target) ? (curOn ? 0 : 1) : (v ^ 1);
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
        int next = o.kind == kKindToggle ? (wrap ? (!v ? 1 : 0) : (delta > 0 ? 1 : 0)) : clampTo(o, baseV + delta);
        if (o.kind == kKindChoice)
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
                        if (!choiceSkipped(def, o, cand))
                        {
                            next = cand;
                            break;
                        }
                    }
                }
            }
            else
            {
                // Step over unavailable choices and empty recording slots on counter wheels.
                int step = delta > 0 ? 1 : -1;
                while (next != v && choiceSkipped(def, o, next))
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
        g_menuCore.rail = isRailStyle(def);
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
            g_menuCore.anim.valid = 0;
            g_menuCore.anim.hasScroll = 0;
            menuSound(game::kSoundMove);
            return true;
        }

        // Left Sidebar navigation (A/B only; wrap-around with 24f post-wrap hold-repeat detent).
        if (g_menuCore.rail && state.railFocus)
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
                        g_menuCore.anim.valid = 0;
                    }
                    sound = game::kSoundMove;
                    if (state.railCursor < def.categoryCount)
                    {
                        switchCategory(def, state, state.railCursor, true);
                        g_menuCore.anim.hasScroll = 0;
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
                    g_menuCore.anim.valid = 0;
                    if (state.railCursor < def.categoryCount)
                    {
                        bool resumeParked = (state.railCursor == state.category
                                             && state.railCursor == state.committedCategory
                                             && state.depth > 0 && state.depth < kMaxDepth
                                             && state.stack[0] == def.categoryPages[state.railCursor]
                                             && state.stack[state.depth] < def.pageCount);
                        if (resumeParked)
                        {
                            state.railFocus = false;
                            enterPage(state, def, state.stack[state.depth], true);
                        }
                        else
                        {
                            switchCategory(def, state, state.railCursor, false);
                        }
                        g_menuCore.anim.hasScroll = 0;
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
            if (in.b)
            {
                clearRailWrapDetent();
                u8 commitCat = state.committedCategory < def.categoryCount ? state.committedCategory : 0;
                if (def.categoryCount > 0 && state.railCursor != commitCat)
                {
                    switchCategory(def, state, commitCat, true);
                    g_menuCore.anim.valid = 0;
                    g_menuCore.anim.hasScroll = 0;
                    menuSound(game::kSoundMove);
                    return true;
                }
                if (sound >= 0)
                {
                    menuSound(sound);
                }
                menuEnsurePaneFocus(def, state);
                return false;
            }
            if (sound >= 0)
            {
                menuSound(sound);
            }
            syncCurrentScroll(def, state);
            return true;
        }
        clearRailWrapDetent();

        if (!g_menuCore.rail)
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
        g_menuCore.pageId = pageId;
        g_menuCore.allowShowInactive = allowShowInactive(def, pageId);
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
            bool pageWallHit = false;
            s8 pageWallDir = 0;
            if (in.pageStep != 0 && !in.up && !in.down)
            {
                int dir = in.pageStep > 0 ? 1 : -1;
                int pos = cur;
                int moved = 0;
                for (int s = 0; s < 5; s++)
                {
                    int cand = pos + dir;
                    while (cand >= 0 && cand < p.count && !selectable(p.options[cand]))
                    {
                        cand += dir;
                    }
                    if (cand < 0 || cand >= p.count)
                    {
                        break;
                    }
                    pos = cand;
                    moved++;
                }
                if (moved > 0)
                {
                    cur = static_cast<u8>(pos);
                }
                else
                {
                    pageWallHit = true;
                    pageWallDir = static_cast<s8>(dir);
                }
            }
            const Option& o = p.options[cur];
            bool on = active(o);
            int delta = in.right - in.left;
            int stepDelta = delta;
            if (delta != 0 && on && o.kind == kKindInt && in.fastStep && (o.max - o.min) >= 30)
            {
                int curV = optionValue(def, o);
                int mod = ((curV % 10) + 10) % 10;
                stepDelta = delta > 0 ? (10 - mod) : -(mod == 0 ? 10 : mod);
            }
            if (delta != 0 && on && hasValue(o))
            {
                g_menuCore.activeRow = cur;
            }
            g_menuCore.audioAuditioned = false;
            bool valChanged = delta != 0 && on && hasValue(o) && change(def, o, stepDelta);
            if (cur != from || valChanged)
            {
                if (valChanged)
                {
                    g_menuCore.anim.nudgeTick = 4;
                    g_menuCore.anim.nudgeDir = delta > 0 ? 1 : -1;
                    g_menuCore.anim.wallTapTick = 0;
                    g_menuCore.anim.wallFlashTick = 0;
                    g_menuCore.anim.valid = 0;
                }
                if (!(valChanged && cur == from && g_menuCore.audioAuditioned))
                {
                    sound = game::kSoundMove;
                }
            }
            else if (pageWallHit || (delta != 0 && on && hasValue(o)))
            {
                g_menuCore.anim.wallTapTick = 5;
                g_menuCore.anim.wallDir = pageWallHit ? pageWallDir : (delta > 0 ? 1 : -1);
                g_menuCore.anim.wallFlashTick = 7;
                if (!g_menuQuiet)
                {
                    TM_LOG("ui: walltap (handle %d)\n", game::playMenuWallTap());
                }
            }
            if (in.a && !on)
            {
                sound = game::kSoundError;
            }
            else if (in.a)
            {
                g_menuCore.anim.valid = 0;
                if (o.kind == kKindMenu && state.depth + 1 < kMaxDepth && o.max >= 0 && o.max < def.pageCount)
                {
                    state.depth++;
                    state.stack[state.depth] = static_cast<u8>(o.max);
                    enterPage(state, def, o.max);
                    startPaneSlide(7, 1);
                    g_menuCore.anim.hasScroll = 0;
                    sound = game::kSoundConfirm;
                }
                else if (o.kind == kKindFunc && o.onChange != NULL)
                {
                    g_menuCore.activeRow = cur;
                    o.onChange();
                    sound = game::kSoundConfirm;
                }
                else if (o.kind == kKindToggle || o.kind == kKindChoice)
                {
                    g_menuCore.activeRow = cur;
                    g_menuCore.audioAuditioned = false;
                    if (change(def, o, 1, true) && !g_menuCore.audioAuditioned)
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
                        g_menuCore.anim.valid = 0;
                        sound = game::kSoundConfirm;
                    }
                }
                else if (in.resetPage)
                {
                    sound = stepPageReset(def, state, pageId, false);
                }
            }
            g_menuCore.rail = isRailStyle(def);
            g_menuCore.pageId = pageId;
            g_menuCore.allowShowInactive = allowShowInactive(def, pageId);
            if (!g_menuCore.rail)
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
                g_menuCore.anim.valid = 0;
                g_menuCore.anim.hasScroll = 0;
                enterPage(state, def, state.stack[state.depth], true);
                sound = game::kSoundMove;
            }
            else if (g_menuCore.rail)
            {
                state.committedCategory = state.category;
                state.railFocus = true;
                state.railCursor = state.category;
                g_menuCore.anim.valid = 0;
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
        syncCurrentScroll(def, state);
        return true;
    }

#ifndef __MWERKS__
    bool menuJump(const MenuDef& def, MenuState& state, const u8* path, int count)
    {
        MenuState next = state;
        g_menuCore.rail = isRailStyle(def);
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
            next.committedCategory = cat;
            next.railCursor = cat;
            next.stack[0] = def.categoryPages[cat];
            enterPage(next, def, next.stack[0]);
        }
        else
        {
            next.category = 0;
            next.committedCategory = 0;
            next.railCursor = 0;
            next.stack[0] = 0;
        }
        for (int k = start; k < count; k++)
        {
            u8 from = next.stack[next.depth];
            g_menuCore.pageId = from;
            g_menuCore.allowShowInactive = allowShowInactive(def, from);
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

}
}
