#include "main/ui/menu_internal.h"

#include <cstdio>
#include <string.h>
#include <gf/gf_pad_status.h>

#include "main/cpu/options.h"
#include "main/extra.h"
#ifdef TM_MODULE_EXTRA
#include "extra/menu_descriptions.h"
#include "extra/menu_summaries.h"
#include "extra/ui_assets.h"
#endif
#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/lab.h"
#include "main/settings.h"
#include "main/ui/lab_menu.h"
#include "main/ui/menu_theme_core.h"
#include "main/ui/pages/fighter_swap.h"
#include "main/ui/pages/pages.h"
#include "main/ui/style.h"
#include "main/ui/suggested_osds.h"

namespace tm {
namespace ui {
    using namespace style;
    using namespace menu_detail;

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

    static MenuPalette s_customMenuPalette;
    static bool s_hasCustomMenuPalette = false;

#ifdef __MWERKS__
#pragma force_active on
#endif
    const MenuPalette* customMenuPaletteOverride()
    {
        return s_hasCustomMenuPalette ? &s_customMenuPalette : NULL;
    }

    void setCustomMenuPalette(const MenuPalette& pal)
    {
        s_customMenuPalette = pal;
        s_hasCustomMenuPalette = true;
    }

    void resetCustomMenuPalette()
    {
        s_hasCustomMenuPalette = false;
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif

    static const MenuPalette& activePalette()
    {
        const main::Settings& s = main::settings();
        return menuPalette(s.size ? s.osd.menuAccent : static_cast<u8>(main::kMenuAccentTeal));
    }

    static void gradBox(float x43, float y, float w43, float h, gfx::Rgba top, gfx::Rgba bot)
    {
        float ms = menuScale();
        gfx::fillGradV(320.0f + (x43 - 320.0f) * ms, y, w43 * ms, h, top, bot);
    }

    static void fillBox(float x43, float y, float w43, float h, gfx::Rgba color)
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
        FooterBadgeItem it[8];
        int n;
        gfx::Rgba col;
    };

    static void pushFooter(FooterList& fl, u8 style, const char* badge, const char* label)
    {
        FooterBadgeItem& it = fl.it[fl.n++];
        it.glyph = badge;
        it.label = label;
        it.theme = static_cast<u8>(style & 3u);
        it.flags = static_cast<u8>(kBadgeTightGap | ((style & 0x80u) ? kBadgeRound : 0));
        it.labelCol = fl.col;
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

    static void drawSubmenuChevron(float right43, float rowY, gfx::Rgba color)
    {
        float midY = rowY + kLabRowH * 0.5f;
        float r = cx(right43);
        gfx::fillTri(r - gw(5.0f), midY, r - gw(11.0f), midY - 4.0f, r - gw(11.0f), midY + 4.0f, color);
    }

    static bool diPickerActiveFor(u8 pageId, const MenuState& state)
    {
        return pageId == pages::P_CPU && !state.railFocus && g_menuCore.scratchBuf.bytes[kDiPickActiveScratchOffset] != 0;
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
        else if (pageId == pages::P_FIGHTER_SWAP && !state.railFocus
                 && pages::fighterSwapMenuState()->gridOpen != 0)
        {
            desc = "Move to pick fighter, L/R or X/Y for costume, A to select, B to cancel.";
        }
        else if (isRailStyle(def) && state.railFocus)
        {
            if (g_menuCore.scope != NULL && g_menuCore.scope->optionDesc != NULL)
            {
                desc = g_menuCore.scope->optionDesc(0xFFu, state.railCursor, NULL);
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
#ifdef TM_MODULE_EXTRA
                desc = extra::optionDesc(def.pageCount, descRow);
#else
                desc = main::extraOptionDesc(def.pageCount, descRow);
#endif
            }
        }
        else if (p.count > 0 && cur < p.count)
        {
            bool stopRow = (pageId == pages::P_GENERAL && ui::hasStopEscapeRow());
            if (stopRow && cur == 0)
            {
                desc = "Stops the active Move CPU, Freeze CPU, or Recording Playback loop.";
            }
            else
            {
                u8 descIdx = static_cast<u8>(stopRow ? (cur - 1) : cur);
                if (g_menuCore.scope != NULL && g_menuCore.scope->optionDesc != NULL)
                {
                    desc = g_menuCore.scope->optionDesc(pageId, descIdx, &p.options[cur]);
                }
                if (desc == NULL)
                {
#ifdef TM_MODULE_EXTRA
                    desc = extra::optionDesc(pageId, descIdx);
#else
                    desc = main::extraOptionDesc(pageId, descIdx);
#endif
                }
#ifndef __MWERKS__
                if (desc == NULL)
                {
                    desc = p.options[cur].desc;
                }
#endif
            }
        }
        if (desc == NULL || desc[0] == '\0')
        {
            desc = "Use D-Pad or Stick to select and adjust lab options.";
        }
        char dynDesc[128];
        if (!state.railFocus && p.count > 0 && cur < p.count)
        {
            const Option& oo = p.options[cur];
            if (oo.kind == kKindToggle && (oo.flags & kFlagScratch) == 0
                && oo.offset == offsetof(main::Settings, general.frameAdvance))
            {
                static const char* const kAdvBtnNames[main::kAdvanceButtonCount] = {"L", "Z", "X", "Y", "R"};
                u8 ab = main::settings().controls.advanceButton;
                const char* key = kAdvBtnNames[ab < main::kAdvanceButtonCount ? ab : 0];
                snprintf(dynDesc, sizeof(dynDesc), "Step frame-by-frame (%s to advance; rebind in Controls).", key);
                desc = dynDesc;
            }
            else if (pageId == pages::P_CPU && oo.kind == kKindFunc && oo.name != NULL
                     && strcmp(oo.name, "Move CPU") == 0
                     && main::settings().controls.dpadDown == main::kDownPlaceCpu)
            {
                desc = "Position CPU freely (or tap D-Down to Place CPU in front).";
            }
            else if ((pageId == pages::P_SLOT_CHANCES || pageId == pages::P_TECH_WEIGHTS)
                     && oo.kind == kKindInt && oo.data != NULL && strcmp(static_cast<const char*>(oo.data), "%d%%") == 0)
            {
                char oddsBuf[24];
                formatPlainOdds(optionValue(def, oo), oddsBuf, sizeof(oddsBuf));
                snprintf(dynDesc, sizeof(dynDesc), "%s (%s)", desc, oddsBuf);
                desc = dynDesc;
            }
        }
        bool warnDesc = strncmp(desc, "Warning:", 8) == 0;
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
        g_menuCore.rail = railMode;
        g_menuCore.pageId = pageId;
        g_menuCore.allowShowInactive = allowShowInactive(def, pageId);
        bool diPicking = diPickerActiveFor(pageId, state);
        bool swapGridOpen = (pageId == pages::P_FIGHTER_SWAP && !state.railFocus
                             && pages::fighterSwapMenuState()->gridOpen != 0);

        FooterList fl;
        fl.n = 0;
        fl.col = pal.mutedText;
        if (diPicking)
        {
            pushFooter(fl, 0x80u, cs.txtA, "Lock Angle");
            pushFooter(fl, 0x81u, cs.txtB, "Cancel");
        }
        else if (swapGridOpen)
        {
            pushFooter(fl, 0x80u, cs.txtA, "Select");
            pushFooter(fl, 0x81u, cs.txtB, "Cancel");
            pushFooter(fl, static_cast<u8>(2u | ((cs.roundBits & 4) ? 0x80u : 0u)), cs.txtCat, "Costume");
        }
        else if (state.resetConfirmPage != 0)
        {
            bool byOpt = (state.resetConfirmPage & 0x80u) != 0;
            const char* txt = (byOpt || cs.txtResetPage == NULL) ? cs.txtResetOpt : cs.txtResetPage;
            pushFooter(fl, static_cast<u8>(2u | ((cs.roundBits & 0x20) ? 0x80u : 0u)), txt != NULL ? txt : "Y",
                       "Confirm Reset");
            pushFooter(fl, 0x81u, cs.txtB, "Cancel");
        }
        else
        {
            bool showA = state.railFocus || (p.count > 0 && cur < p.count && active(p.options[cur]));
            const char* aLabel = "Select";
            if (showA && state.railFocus && state.railCursor < def.categoryCount)
            {
                bool parkedSub = (state.depth > 0 && state.railCursor == state.committedCategory
                                  && state.stack[0] == def.categoryPages[state.railCursor]);
                aLabel = parkedSub ? "Resume" : "Open";
            }
            else if (showA && !state.railFocus)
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
            bool railCanClose = def.categoryCount == 0
                                || state.railCursor
                                       == (state.committedCategory < def.categoryCount ? state.committedCategory : 0);
            const char* bLabel =
                state.depth > 0
                    ? "Back"
                    : (railMode ? (state.railFocus ? (railCanClose ? "Close" : "Back") : "Categories")
                                : (!state.openStart ? "Close" : NULL));

            bool bIsClose = state.depth == 0 && (railMode ? (state.railFocus && railCanClose) : !state.openStart);
            if (showA)
            {
                pushFooter(fl, 0x80u, cs.txtA, aLabel);
            }
            if (bLabel != NULL)
            {
                pushFooter(fl, 0x81u, cs.txtB, bLabel);
            }
            if (state.openStart && !bIsClose)
            {
                pushFooter(fl, static_cast<u8>(2u | ((cs.roundBits & 1) ? 0x80u : 0u)), cs.txtStart, "Close");
            }
            u8 zStyle = static_cast<u8>(((cs.roundBits & 0x10) ? 3u : 2u) | ((cs.roundBits & 2) ? 0x80u : 0u));
            if (!state.openStart)
            {
                pushFooter(fl, zStyle, cs.txtZ, "Close");
            }
            else if (g_menuCore.scope != NULL && g_menuCore.scope->zActionLabel != NULL && g_menuCore.scope->onZAction != NULL)
            {
                pushFooter(fl, zStyle, cs.txtZ, g_menuCore.scope->zActionLabel);
            }
            else if (g_menuCore.scope == NULL || !g_menuCore.scope->hideBrawlTraining)
            {
                pushFooter(fl, zStyle, cs.txtZ, "Brawl Training");
            }
            if (def.categoryCount > 1 && isTabsStyle(def))
            {
                pushFooter(fl, static_cast<u8>(2u | ((cs.roundBits & 4) ? 0x80u : 0u)), cs.txtCat, "Tab");
            }
            u8 resetStyle = static_cast<u8>(2u | ((cs.roundBits & 0x20) ? 0x80u : 0u));
            if (railMode && state.railFocus)
            {
                const char* railResetTxt = cs.txtResetPage != NULL ? cs.txtResetPage : cs.txtResetOpt;
                if (state.railCursor < def.categoryCount && railResetTxt != NULL
                    && pageHasResettableOptions(def, def.categoryPages[state.railCursor]))
                {
                    pushFooter(fl, resetStyle, railResetTxt, "Reset Page");
                }
            }
            else
            {
                if (cs.txtResetOpt != NULL && p.count > 0 && cur < p.count && resettableOption(p.options[cur])
                    && optionCanReset(def, p.options[cur]))
                {
                    pushFooter(fl, resetStyle, cs.txtResetOpt, "Reset");
                }
                if (cs.txtResetPage != NULL && pageHasResettableOptions(def, pageId))
                {
                    pushFooter(fl, resetStyle, cs.txtResetPage, "Reset Page");
                }
                if (p.count > 0 && cur < p.count && active(p.options[cur]) && p.options[cur].kind == kKindInt
                    && (p.options[cur].max - p.options[cur].min) >= 30 && fl.n < 8)
                {
                    const char* fastKey = state.controllerType == gfPadType::WIIMOTE
                                              ? "B"
                                              : (state.controllerType == gfPadType::NUNCHUK ? "1" : "R");
                    pushFooter(fl, 2u, fastKey, "+/-10");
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
            float y = kRailUtilTop + u * 19.0f;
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
                                    : (kRailUtilTop + (state.railCursor - def.categoryCount) * 19.0f);
            g_menuCore.anim.barY = (!g_menuCore.anim.valid || g_menuCore.anim.lastRail == 0) ? targetY : chase60(g_menuCore.anim.barY, targetY, 0.52f);
            g_menuCore.anim.valid = g_menuCore.anim.lastRail = 1;
            railGliding = (g_menuCore.anim.barY < targetY - 0.25f || g_menuCore.anim.barY > targetY + 0.25f);
            railBarY = railGliding ? g_menuCore.anim.barY : snapPx(targetY);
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
        static const float kTabWidths[7] = {44.0f, 44.0f, 82.0f, 66.0f, 52.0f, 96.0f, 74.0f};
        u8 n = def.categoryCount > 8 ? 8 : def.categoryCount;
        if (n == 0)
        {
            return;
        }
        if (n == 7 && def.categoryPages != NULL && def.categoryPages[0] == pages::P_GENERAL
            && def.categoryPages[6] == pages::P_CONTROLS)
        {
            for (u8 i = 0; i < 7; i++)
            {
                outWidths[i] = kTabWidths[i];
            }
            return;
        }
        float totalWeight = 0.0f;
        float weights[8];
        for (u8 i = 0; i < n; i++)
        {
            u8 pg = def.categoryPages != NULL ? def.categoryPages[i] : i;
            weights[i] = pg < 7 ? kTabWidths[pg] : 64.0f;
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

        float tabWidths[8];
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
        for (u8 i = 0; i < def.categoryCount && i < 8; i++)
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
        for (u8 i = 0; i < def.categoryCount && i < 8; i++)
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
        float wallTapOff;
        float scale;
        float paneAlpha;
        u8 pageId;
        s8 wallDir;
        bool wallFlash;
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
        bool inactivePane = isRailStyle(def) && state.railFocus;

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
            bool parked = inactivePane && (i == cur);
            float rowAlpha = c.paneAlpha * (inactivePane ? (parked ? 0.92f : 0.60f) : 1.0f);
            bool on = active(o) && (!c.diPicking || (!state.railFocus && i == cur));
            bool grey = false;
            const char* value = valueText(def, o, buf, sizeof(buf), grey);
            bool hasVal = value != NULL && value[0] != '\0';
            bool isHi = hasVal && optionHighlighted(def, c.pageId, o);
            rFlags[r] = static_cast<u8>((selected ? 1u : 0u) | (on ? 2u : 0u) | (hasVal ? 4u : 0u)
                                        | (isHi ? 8u : 0u) | (grey ? 16u : 0u) | (parked ? 32u : 0u));
            rVal[r] = (value == buf) ? NULL : value;

            if (parked)
            {
                // Subliminal parked indicator: tiny clean '>' chevron tucked to the left
                // of the parked label (zero filled box, zero tint bar, zero side strip).
                float midY = y + kLabRowH * 0.5f;
                float tipX = cx(g.nameX + c.sxOff - 8.5f);
                float baseX = cx(g.nameX + c.sxOff - 13.0f);
                gfx::fillTri(tipX, midY, baseX, midY - 3.5f, baseX, midY + 3.5f,
                             scaleAlpha(on ? kLabWhiteText : kTextDisabled, rowAlpha));
            }
            if (hasVal)
            {
                if (inactivePane)
                {
                    setBarAlpha(rowAlpha);
                }
                drawValuePill(pilL, pilR, y, kLabRowH, isHi, on, selected);
                if (selected && hasValue(o) && on)
                {
                    bool nudged = (i == cur && c.nudgeOff != 0.0f);
                    gfx::Rgba arrCol = nudged ? kLabWhiteText : (isHi ? kLabFocusGold : kLabGoldInk);
                    bool isInt = o.kind == kKindInt;
                    int curVal = isInt ? optionValue(def, o) : 0;
                    int loVal = isInt ? ((o.flags & kFlagSigned) ? static_cast<s8>(o.min) : o.min) : 0;
                    bool atMin = isInt && curVal <= loVal;
                    bool atMax = isInt && curVal >= o.max;
                    gfx::Rgba leftCol = atMin ? scaleAlpha(arrCol, 0.25f) : arrCol;
                    gfx::Rgba rightCol = atMax ? scaleAlpha(arrCol, 0.25f) : arrCol;
                    float leftShift = 0.0f;
                    float rightShift = 0.0f;
                    if (i == cur && c.wallFlash)
                    {
                        if (c.wallDir < 0 && atMin)
                        {
                            leftCol = 0xF0A830FFu;
                            leftShift = c.wallTapOff;
                        }
                        else if (c.wallDir > 0 && atMax)
                        {
                            rightCol = 0xF0A830FFu;
                            rightShift = c.wallTapOff;
                        }
                    }
                    drawValueArrowsEx(pilL, pilR, y, kLabRowH, scaleAlpha(leftCol, rowAlpha),
                                      scaleAlpha(rightCol, rowAlpha), leftShift, rightShift);
                }
            }
            else if (o.kind == kKindMenu)
            {
                gfx::Rgba chevCol = selected ? (on ? kLabGoldInk : kLabGoldInkMuted)
                                             : (parked ? (on ? kLabWhiteText : kTextDisabled)
                                                       : (on ? pal.mutedText : kTextDisabled));
                drawSubmenuChevron(hlR - 10.0f, y, scaleAlpha(chevCol, rowAlpha));
            }
        }
        if (inactivePane)
        {
            setBarAlpha(c.paneAlpha);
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
            bool parked = (rf & 32u) != 0;
            float rowAlpha = c.paneAlpha * (inactivePane ? (parked ? 0.92f : 0.60f) : 1.0f);

            float ty = textYForCap(y + capOffset, c.scale);
            gfx::Rgba baseNameCol = selected ? (on ? kLabGoldInk : kLabGoldInkMuted)
                                             : (parked ? (on ? kLabWhiteText : kTextDisabled)
                                                       : (on ? kText : kTextDisabled));
            gfx::Rgba nameCol = scaleAlpha(baseNameCol, rowAlpha);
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
                float valX = g.valCenter + c.sxOff + ((selected && i == cur) ? (c.nudgeOff + c.wallTapOff) : 0.0f);
                fitText(valX, ty, value, scaleAlpha(valCol, rowAlpha), c.scale, g.valMaxW - 14.0f, true);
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
                              sum, scaleAlpha(sumCol, rowAlpha), sx, sumScale);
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
        g_menuCore.rail = railMode;
        g_menuCore.pageId = pageId;
        g_menuCore.allowShowInactive = allowShowInactive(def, pageId);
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
        if (g_menuCore.anim.openTick > 0)
        {
            float ot = easeOutCubic(static_cast<float>(9 - g_menuCore.anim.openTick) / 8.0f);
            openDy = snapPx((1.0f - ot) * 6.0f);
            g_menuCore.anim.openTick--;
        }
        float sxOff = 0.0f;
        float paneAlpha = 1.0f;
        stepPaneSlide(g_menuCore.anim.slideTick, g_menuCore.anim.slideMax, g_menuCore.anim.slideDir, sxOff, paneAlpha);
        float nudgeOff = 0.0f;
        if (g_menuCore.anim.nudgeTick > 0)
        {
            float nt = 1.0f - easeOutQuart(static_cast<float>(5 - g_menuCore.anim.nudgeTick) / 4.0f);
            nudgeOff = static_cast<float>(g_menuCore.anim.nudgeDir) * nt * 3.0f;
            g_menuCore.anim.nudgeTick--;
        }
        float wallTapOff = 0.0f;
        s8 wallDir = g_menuCore.anim.wallDir;
        bool wallFlash = g_menuCore.anim.wallFlashTick > 0;
        if (g_menuCore.anim.wallTapTick > 0)
        {
            float wt = 1.0f - easeOutQuart(static_cast<float>(6 - g_menuCore.anim.wallTapTick) / 5.0f);
            wallTapOff = static_cast<float>(wallDir) * wt * 2.0f;
            g_menuCore.anim.wallTapTick--;
        }
        if (g_menuCore.anim.wallFlashTick > 0)
        {
            g_menuCore.anim.wallFlashTick--;
        }
        float baseRowTop = state.depth > 0 ? g.subRowTop : g.rowTop;
        float rowTop = baseRowTop + openDy;
        float scrollH = state.depth > 0 ? g.subScrollH : g.scrollH;

        // Smooth 60fps list scroll offset (snaps cleanly on page/depth/category switch).
        bool pageChanged = !g_menuCore.anim.hasScroll || g_menuCore.anim.lastPage != pageId || g_menuCore.anim.lastDepth != state.depth;
        float targetScrollY = static_cast<float>(first) * kLabRowPitch;
        g_menuCore.anim.scrollY = pageChanged ? targetScrollY : chase60(g_menuCore.anim.scrollY, targetScrollY, 0.52f);
        g_menuCore.anim.hasScroll = 1;
        bool scrolling = (g_menuCore.anim.scrollY < targetScrollY - 0.25f || g_menuCore.anim.scrollY > targetScrollY + 0.25f);
        float drawScrollY = scrolling ? g_menuCore.anim.scrollY : targetScrollY;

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
            g_menuCore.anim.lastPage = pageId;
            g_menuCore.anim.lastDepth = state.depth;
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
                bool snap = !g_menuCore.anim.valid || g_menuCore.anim.lastRail != 0 || g_menuCore.anim.lastPage != pageId
                            || g_menuCore.anim.lastDepth != state.depth;
                g_menuCore.anim.barY = snap ? targetY : chase60(g_menuCore.anim.barY, targetY, 0.52f);
                g_menuCore.anim.valid = 1;
                g_menuCore.anim.lastRail = 0;
                g_menuCore.anim.lastPage = pageId;
                g_menuCore.anim.lastDepth = state.depth;
                barGliding = (g_menuCore.anim.barY < targetY - 0.25f || g_menuCore.anim.barY > targetY + 0.25f);
                barDrawY = (barGliding ? g_menuCore.anim.barY : snapPx(targetY)) + openDy;
#ifdef TM_MODULE_EXTRA
                stripeR = (so.kind == kKindMenu)
#else
                stripeR = (so.kind == kKindMenu && main::extraLoaded())
#endif
                              ? 0.0f
                              : (selHasVal ? (pilL + 4.5f) : (hlR - 18.0f));
            }
            else
            {
                g_menuCore.anim.lastPage = pageId;
                g_menuCore.anim.lastDepth = state.depth;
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

            bool swapGridOpen = (pageId == pages::P_FIGHTER_SWAP && !state.railFocus
                                 && pages::fighterSwapMenuState()->gridOpen != 0);
            if (listVisible && !swapGridOpen)
            {
                LabRowsCtx rctx = {
                    &def, &state, &p, &g, &pal, visIdx, visOrd, visN, rowTop, drawScrollY,
                    sxOff, nudgeOff, wallTapOff, scale, paneAlpha, pageId, wallDir, wallFlash, diPicking
                };
                setBarAlpha(railMode && state.railFocus ? paneAlpha * 0.60f : paneAlpha);
                for (int r = 0; r < visN; r++)
                {
                    float y = rowTop + static_cast<float>(visOrd[r]) * kLabRowPitch - drawScrollY;
                    drawSlantBar(hlL, hlR, y, kLabRowH, false, kLabRowSlateTop, kLabRowSlateBot, kLabRowSlateEdge);
                }
                setBarAlpha(paneAlpha);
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
            if (!swapGridOpen)
            {
                drawLabScrollBar(totalVis, drawScrollY / kLabRowPitch, visRows, rowTop, scrollH, pal);
            }

            // 4. Optional page-specific overlay from extra (e.g. Fighter Swap stock icon).
#ifdef TM_MODULE_EXTRA
            extra::uiAssetsDrawPageOverlay(pageId, railMode);
#else
            main::extraDrawPageOverlay(pageId, railMode);
#endif
        }

        // 5. Shared 1-line description strip, unified vector button footer, and bottom inner shadow.
        drawDescStrip(def, state, pageId, cur, p, pal, railUtils, railUtilCnt);
        drawFooterStrip(def, state, pageId, p, cur, pal);
        float iw = kLabInnerRight - kLabInnerLeft;
        fillBox(kLabInnerLeft, kLabInnerBottom - 2.0f, iw, 2.0f, pal.bevelDark);
    }

    void menuDrawClosing()
    {
        if (g_menuCore.anim.closeTick == 0)
        {
            return;
        }
        float alpha = 1.0f - easeOutQuart(static_cast<float>(5 - g_menuCore.anim.closeTick--) / 4.0f);
        gfx::fillRect(0.0f, 0.0f, 640.0f, 480.0f, scaleAlpha(kLabModalBackdrop, alpha * 0.6f));
    }
}
}
