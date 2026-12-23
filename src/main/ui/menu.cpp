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
#include "shared/game/name_tags.h"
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
        return (def.categoryCount > 0 && state.depth > 0) ? style::kLabSubVisibleRows : style::kLabVisibleRows;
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
            || off == static_cast<u16>(offsetof(main::Settings, general.frameMeter)))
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



#ifdef __MWERKS__
#pragma force_active on
#endif
    int currentPage(const MenuState& state)
    {
        return state.stack[state.depth];
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif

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

    static bool isReplayControlsOption(const Option& o)
    {
        return o.kind == kKindChoice && (o.flags & kFlagScratch) != 0 && o.offset == kReplayControlsScratchOffset;
    }

    static int choiceMax(const Option& o)
    {
        return isReplayControlsOption(o) ? game::tags::count(game::tags::liveRecords()) : static_cast<int>(o.max);
    }

    int menu_detail::clampTo(const Option& o, int v)
    {
        int lo = 0;
        int hi = 1;
        if (!(o.flags & kFlagBit))
        {
            if (o.kind == kKindInt)
            {
                lo = intOptionMin(o);
            }
            if (o.kind != kKindToggle)
            {
                hi = o.kind == kKindChoice ? choiceMax(o) : static_cast<int>(o.max);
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
        if (!stored(o))
        {
            return false;
        }
        if (o.flags & kFlagScratch)
        {
            if (o.offset == kCtrlAdvScratchOffset || o.offset == kCtrlRewindScratchOffset
                || o.offset == kRecTakeoverScratchOffset || o.offset == kOsdPosScratchOffset
                || o.offset == kCpuRecoveryScratchOffset || o.offset == kCpuControlScratchOffset
                || o.offset == kCpuShieldTimingScratchOffset || o.offset == kReplayControlsScratchOffset)
            {
                setOptionValue(def, o, clampTo(o, o.def));
                if (o.onChange != NULL)
                {
                    o.onChange();
                }
                return true;
            }
            return false;
        }
        setOptionValue(def, o, clampTo(o, o.def));
        return true;
    }

    static bool s_bulkResetting = false;

    bool menuResettingDefaults()
    {
        return s_bulkResetting;
    }

    static void defaultInPages(const MenuDef& def, int pg, int endPg, u32 start, u32 end, bool respectScope)
    {
        bool prevBulk = s_bulkResetting;
        s_bulkResetting = true;
        for (; pg < endPg; pg++)
        {
            const Page& p = *def.pages[pg];
            for (int i = 0; i < p.count; i++)
            {
                const Option& o = p.options[i];
                if (!respectScope && (o.flags & kFlagScratch) != 0)
                {
                    continue;
                }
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
        s_bulkResetting = prevBulk;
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
        if (g_menuCore.pageId == pages::P_RECORDING && record::positionsSaved()
            && (o.flags & kFlagHideWhenDisabled) != 0)
        {
            // Keep post-save rows stable on P_RECORDING even when temporarily disabled
            // (e.g. Trim Recording at frame 0, Random Slot Odds / Export with 0 slots).
            if (o.onChange == record::prunePositionsPressed || o.onChange == main::extraExportRecording
                || (o.kind == kKindMenu && o.max == pages::P_SLOT_ODDS))
            {
                return false;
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
            pages::syncLabPage(0u);
        }
        else if (id == pages::P_SLOT_ODDS)
        {
            if (state.depth > 0 && state.stack[state.depth - 1] == pages::P_RECORDING)
            {
                pages::syncLabPage(1u);
            }
            else
            {
                pages::syncLabPage(2u);
            }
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

#ifdef __MWERKS__
#pragma force_active on
#endif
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
#ifdef __MWERKS__
#pragma force_active reset
#endif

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

#ifdef __MWERKS__
#pragma dont_inline on
#endif


#ifdef __MWERKS__
#pragma force_active on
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
            s.isExit = labDef && (a.onSelect == lab::exitMatch || (a.name != NULL && strncmp(a.name, "Return ", 7) == 0));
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
#ifdef __MWERKS__
#pragma force_active reset
#endif

    static int railUtilCount(const MenuDef& def)
    {
        return collectRailUtils(def, NULL);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

#pragma dont_inline on
    static bool scanPageOverrides(const MenuDef& def, int rootPageId)
    {
        if (static_cast<u32>(rootPageId) >= def.pageCount)
        {
            return false;
        }
        bool savedRail = g_menuCore.rail;
        bool savedAllow = g_menuCore.allowShowInactive;
        u8 savedPageId = g_menuCore.pageId;
        g_menuCore.rail = isRailStyle(def);

        // Iterative bounded DFS (max depth 2) avoids PPC call-stack recursion.
        enum { kMaxScanStack = 16 };
        u8 stackPg[kMaxScanStack];
        u8 stackDep[kMaxScanStack];
        int sp = 0;
        stackPg[sp] = static_cast<u8>(rootPageId);
        stackDep[sp] = 0;
        sp++;

        bool found = false;
        while (sp > 0 && !found)
        {
            sp--;
            u8 pageId = stackPg[sp];
            u8 depth = stackDep[sp];
            if (pageId >= def.pageCount || depth >= 3)
            {
                continue;
            }
            g_menuCore.pageId = pageId;
            g_menuCore.allowShowInactive = allowShowInactive(def, pageId);
            const Page& p = pageAt(def, pageId);
            for (int i = 0; i < p.count; i++)
            {
                const Option& o = p.options[i];
                if (!active(o))
                {
                    continue;
                }
                if (o.kind == kKindMenu)
                {
                    if (o.max != pageId && o.max != pages::P_FIGHTER_SWAP && o.max >= 0
                        && static_cast<u32>(o.max) < def.pageCount && depth + 1 < 3 && sp < kMaxScanStack)
                    {
                        stackPg[sp] = static_cast<u8>(o.max);
                        stackDep[sp] = static_cast<u8>(depth + 1);
                        sp++;
                    }
                }
                else if (optionHighlighted(def, pageId, o))
                {
                    found = true;
                    break;
                }
            }
        }
        g_menuCore.rail = savedRail;
        g_menuCore.allowShowInactive = savedAllow;
        g_menuCore.pageId = savedPageId;
        return found;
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
        if (pageId == pages::P_FIGHTER_SWAP || pageId == pages::P_SLOTS)
        {
            return false;
        }
        if ((o.flags & kFlagScratch) != 0)
        {
            if (o.offset == kReplayTargetScratchOffset || o.offset == kPoolCatScratchOffset
                || o.offset == kRecHmnSlotScratchOffset || o.offset == kRecCpuSlotScratchOffset
                || (pageId == pages::P_FRAME_EDITOR && o.offset == 0))
            {
                return false;
            }
            if (o.offset == kCpuControlScratchOffset)
            {
                return v == 0; // Lab (0) highlighted, Vanilla (1) neutral
            }
            if (o.offset == kCpuRecoveryScratchOffset)
            {
                return v != 1; // P+ AI (0) and Off (2) highlighted, native Game AI (1) neutral
            }
            if ((pageId == pages::P_CPU_COUNTERS && o.offset == kCounterModeScratchOffset)
                || o.offset == kRecTakeoverScratchOffset || o.offset == kReplayToggleScratchOffset)
            {
                return v != 0;
            }
            return v != o.def;
        }
        if (o.offset == static_cast<u16>(offsetof(main::Settings, cpu.options.advHit))
            || o.offset == static_cast<u16>(offsetof(main::Settings, recording.manageSide)))
        {
            return false;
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
            if (v >= main::kOsdPresetCustom1 && v <= main::kOsdPresetCustom3)
            {
                u32 raw = main::settings().osdPresets.customMask[v - main::kOsdPresetCustom1];
                return (raw & main::kOsdCustomSavedBit) != 0u;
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
            static_cast<u16>(offsetof(main::Settings, osd.movementFx)),
            static_cast<u16>(offsetof(main::Settings, osd.suggestedOsds)),
            static_cast<u16>(offsetof(main::Settings, controls.drillSuccessSound)),
            static_cast<u16>(offsetof(main::Settings, controls.drillMissSound)),
            static_cast<u16>(offsetof(main::Settings, controls.replayTakeover)),
            static_cast<u16>(offsetof(main::Settings, controls.hideShortReplays)),
            static_cast<u16>(offsetof(main::Settings, recording.startOnFirstInput)),
            static_cast<u16>(offsetof(main::Settings, recording.cpuCounter))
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
        return scanPageOverrides(def, pageId);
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

    int menu_detail::scopedChoiceValue(const MenuDef& def, const Option& o, int rawV)
    {
        if (isLabMenu(def) && g_menuCore.scope != NULL && o.kind == kKindChoice && (o.flags & kFlagScratch) == 0)
        {
            if (o.offset == static_cast<u16>(offsetof(main::Settings, controls.dpadUp))
                && (rawV == main::kUpGiveItem
                    || (g_menuCore.scope->soloP1Values && rawV == main::kUpRandomCpu)))
            {
                return main::kUpNone;
            }
            if (o.offset == static_cast<u16>(offsetof(main::Settings, controls.dpadDown))
                && (rawV == main::kDownGiveItem
                    || (g_menuCore.scope->soloP1Values
                        && (rawV == main::kDownPlaceCpu || rawV == main::kDownRandomCpu))))
            {
                return main::kDownNone;
            }
        }
        return rawV;
    }

    static bool choiceSkipped(const MenuDef& def, const Option& o, int idx)
    {
        if (isOsdPresetOption(def, o))
        {
            if (idx == main::kOsdPresetCustom)
            {
                return true;
            }
            u8 dr = 0, sc = 0;
            if (scopedOsdMode(dr, sc) && idx >= main::kOsdPresetCustom1 && idx <= main::kOsdPresetCustom3)
            {
                bool saved = false;
                (void)osdPresetMask(static_cast<u8>(idx), main::settings().osdPresets, &saved);
                return !saved;
            }
        }
        if (isReplayControlsOption(o))
        {
            return false;
        }
        const char* lbl = choiceLabel(o, idx);
        if (lbl == NULL || unavailableLabel(lbl))
        {
            return true;
        }
        if (isLabMenu(def) && o.kind == kKindChoice)
        {
            if ((o.flags & kFlagScratch) == 0)
            {
                if (((o.offset == static_cast<u16>(offsetof(main::Settings, overlay[0].preset))
                      || o.offset == static_cast<u16>(offsetof(main::Settings, overlay[1].preset)))
                     && idx == 4)
                    || ((o.offset == static_cast<u16>(offsetof(main::Settings, info[0].preset))
                         || o.offset == static_cast<u16>(offsetof(main::Settings, info[1].preset)))
                        && idx == 5))
                {
                    return true;
                }
                if (g_menuCore.scope != NULL)
                {
                    if (o.offset == static_cast<u16>(offsetof(main::Settings, controls.dpadUp))
                        && (idx == main::kUpGiveItem
                            || (g_menuCore.scope->soloP1Values && idx == main::kUpRandomCpu)))
                    {
                        return true;
                    }
                    if (o.offset == static_cast<u16>(offsetof(main::Settings, controls.dpadDown))
                        && (idx == main::kDownGiveItem
                            || (g_menuCore.scope->soloP1Values
                                && (idx == main::kDownPlaceCpu || idx == main::kDownRandomCpu))))
                    {
                        return true;
                    }
                }
                if (o.offset == static_cast<u16>(offsetof(main::Settings, recording.hmnMode)))
                {
                    if (!record::positionsSaved() && idx >= 2)
                    {
                        return true;
                    }
                }
                else if (o.offset == static_cast<u16>(offsetof(main::Settings, recording.cpuMode)))
                {
                    if (!record::positionsSaved() && idx >= 3)
                    {
                        return true;
                    }
                }
            }
            else if (o.offset == kRecHmnSlotScratchOffset || o.offset == kRecCpuSlotScratchOffset)
            {
                const int side = (o.offset == kRecHmnSlotScratchOffset) ? record::kHmn : record::kCpu;
                const main::RecordingSettings& r = main::settings().recording;
                const int m = (side == record::kHmn)
                                  ? (r.hmnMode == 0 ? static_cast<int>(record::kModeOff) : static_cast<int>(r.hmnMode) + 1)
                                  : static_cast<int>(r.cpuMode);
                return record::recSlotChoiceSkipped(m, record::occupiedSlotMask(side), idx);
            }
            else if (o.offset == kCtrlRewindScratchOffset && idx > 0)
            {
                return idx == static_cast<int>(main::advanceButtonStoredToUi(main::settings().controls.advanceButton)) + 1;
            }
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
        if (pages::isOsdSaveCustomOption(o))
        {
            pages::osdSaveCustomEdges(atMin, atMax);
            return;
        }
        if (pages::isSavestateSlotOption(o))
        {
            pages::savestateSlotEdges(atMin, atMax);
            return;
        }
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
            bool scoped = scopedOsdMode(dr, sc);
            int v = scoped
                        ? static_cast<int>(matchOsdPresetForMask(effectiveOsdMask(main::settings(), dr, sc),
                                                                 main::settings().osdPresets))
                        : optionValue(def, o);
            int maxSel = main::kOsdPresetCustom3;
            if (scoped)
            {
                maxSel = main::kOsdPresetDefense;
                for (int c = main::kOsdPresetCustom3; c >= main::kOsdPresetCustom1; c--)
                {
                    if (!choiceSkipped(def, o, c))
                    {
                        maxSel = c;
                        break;
                    }
                }
            }
            atMin = v <= main::kOsdPresetOff;
            atMax = v >= maxSel;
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
            int loVal = intOptionMin(o);
            atMin = (v <= loVal);
            atMax = (v >= o.max);
            return;
        }
        if (o.kind == kKindChoice)
        {
            int ev = scopedChoiceValue(def, o, v);
            bool foundL = false;
            for (int c = ev - 1; c >= 0; c--)
            {
                if (!choiceSkipped(def, o, c))
                {
                    foundL = true;
                    break;
                }
            }
            bool foundR = false;
            int maxC = choiceMax(o);
            for (int c = ev + 1; c <= maxC; c++)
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
            int count = o.max + 1;
            if (wrap)
            {
                for (int tries = 0; tries < count; tries++)
                {
                    next = (next + 1) % count;
                    if (!choiceSkipped(def, o, next))
                    {
                        break;
                    }
                }
            }
            else if (delta < 0)
            {
                int cand = (v == main::kOsdPresetCustom) ? static_cast<int>(main::kOsdPresetCustom3) : (v - 1);
                while (cand >= main::kOsdPresetOff && choiceSkipped(def, o, cand))
                {
                    cand--;
                }
                if (cand < main::kOsdPresetOff)
                {
                    return false;
                }
                next = cand;
            }
            else
            {
                int cand = v + 1;
                while (cand <= main::kOsdPresetCustom3 && choiceSkipped(def, o, cand))
                {
                    cand++;
                }
                if (cand > main::kOsdPresetCustom3)
                {
                    return false;
                }
                next = cand;
            }
            if (next != v && !choiceSkipped(def, o, next))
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
        int ev = (o.kind == kKindChoice) ? scopedChoiceValue(def, o, v) : v;
        int baseV = o.kind == kKindChoice ? clampTo(o, ev) : v;
        int next = o.kind == kKindToggle ? (wrap ? (!v ? 1 : 0) : (delta > 0 ? 1 : 0)) : clampTo(o, baseV + delta);
        if (o.kind == kKindChoice)
        {
            if (wrap)
            {
                int count = choiceMax(o) + 1;
                next = ev;
                if (count > 1)
                {
                    int base = (ev >= 0 && ev < count) ? ev : 0;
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
                while (next != ev && choiceSkipped(def, o, next))
                {
                    int further = clampTo(o, next + step);
                    next = further == next ? ev : further;
                }
            }
            if (next == ev)
            {
                return false;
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

#ifdef __MWERKS__
#pragma force_active on
#endif
    bool menuStep(const MenuDef& def, MenuState& state, const MenuInput& in)
    {
        int sound = -1;
        g_menuCore.rail = isRailStyle(def);
        // L / R tab switch (Top Tabs layout only; Sidebar uses rail navigation and keeps Hold R pure +/-10).
        if (isTabsStyle(def) && def.categoryCount > 1 && (in.prevCat || in.nextCat))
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
            bool railActedA = false;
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
                if (in.a)
                {
                    railActedA = true;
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
            }
            if (in.b && !railActedA)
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

        u8 pageId = state.stack[state.depth];
        bool navMove = in.up != 0 || in.down != 0 || in.left != 0 || in.right != 0 || in.pageStep != 0 || in.b;
        if (pageId != pages::P_RESET_DATA || navMove)
        {
            pages::clearResetDataConfirmOnly();
        }
        if (pageId != pages::P_COUNTER_POOL || navMove)
        {
            pages::clearCounterPoolConfirm();
        }
        g_menuCore.pageId = pageId;
        g_menuCore.allowShowInactive = allowShowInactive(def, pageId);
        const Page& p = pageAt(def, pageId);
        u8& cur = state.cursor[pageId];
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
            if (delta != 0 && on && in.fastStep && isWideIntOption(o))
            {
                int curV = optionValue(def, o);
                int mod = ((curV % 10) + 10) % 10;
                stepDelta = delta > 0 ? (10 - mod) : -(mod == 0 ? 10 : mod);
            }
            bool canStep = hasValue(o) || pages::isOsdSaveCustomOption(o) || pages::isSavestateSlotOption(o);
            if (delta != 0 && on && canStep)
            {
                g_menuCore.activeRow = cur;
            }
            g_menuCore.audioAuditioned = false;
            bool valChanged = delta != 0 && on
                              && (hasValue(o) ? change(def, o, stepDelta)
                                              : ((pages::isOsdSaveCustomOption(o) && pages::osdStepSaveCustomSlot(delta))
                                                 || (pages::isSavestateSlotOption(o) && pages::stepSavestateSlot(delta))));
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
            else if (pageWallHit || (delta != 0 && on && canStep))
            {
                g_menuCore.anim.wallTapTick = 5;
                g_menuCore.anim.wallDir = pageWallHit ? pageWallDir : (delta > 0 ? 1 : -1);
                g_menuCore.anim.wallFlashTick = 7;
                if (!g_menuQuiet)
                {
                    TM_LOG("ui: walltap (handle %d)\n", game::playMenuWallTap());
                }
            }
            bool actedA = false;
            if (in.a && !on)
            {
                sound = game::kSoundError;
                actedA = true;
            }
            else if (in.a)
            {
                actedA = true;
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
                    sound = pages::isSavestateSlotOption(o) ? game::kSoundMove : game::kSoundConfirm;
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
            g_menuCore.rail = isRailStyle(def);
            g_menuCore.pageId = pageId;
            g_menuCore.allowShowInactive = allowShowInactive(def, pageId);
            if (!g_menuCore.rail)
            {
                state.railFocus = false;
            }
            // If an onChange callback hid, disabled, or changed Menu Style, snap cleanly.
            // Re-read the page because callbacks like onStopEscapeRow() can mutate its options.
            const Page& afterPage = pageAt(def, pageId);
            if (state.stack[state.depth] == pageId && (cur >= afterPage.count || !selectable(afterPage.options[cur])))
            {
                cur = static_cast<u8>(nearestSelectable(afterPage, cur));
            }
            if (actedA)
            {
                if (sound >= 0)
                {
                    menuSound(sound);
                }
                syncCurrentScroll(def, state);
                return true;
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
#ifdef __MWERKS__
#pragma force_active reset
#endif

#ifndef __MWERKS__
    bool menuJump(const MenuDef& def, MenuState& state, const u8* path, int count)
    {
        MenuState next = state;
        g_menuCore.rail = isRailStyle(def);
        next.depth = 0;
        next.railFocus = false;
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
