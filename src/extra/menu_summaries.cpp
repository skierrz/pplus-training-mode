#include "extra/menu_summaries.h"

#include <cstdio>

#ifndef TM_MODULE_EXTRA_LAB
#include "extra/curated_menu.h"
#endif
#ifdef TM_MODULE_EXTRA
#include "extra/menu_descriptions.h"
#endif
#include "extra/olimar_pikmin_logic.h"
#if !defined(TM_MODULE_EXTRA2) || defined(TM_MODULE_EXTRA_SCEN)
#include "extra/scenario_presets_core.h"
#endif
#include "main/cpu/actions.h"
#include "main/cpu/view.h"
#include "main/display/display.h"
#include "main/game/fighters.h"
#include "main/game/overlays.h"
#include "main/record/record.h"
#include "main/savestate/savestate.h"
#include "main/settings.h"
#include "main/ui/lab_menu.h"
#include "main/ui/pages/cpu_rows.h"
#include "main/ui/pages/pages.h"
#include "main/ui/pages/scenarios.h"
#include "main/ui/suggested_osds.h"

// Live right-aligned value summaries for Lab Menu submenu rows (extra module ->
// ExtraHooks::submenuSummary), keeping every string <= 15 chars so Rail & Tabs
// never squeeze below kMinSqueeze on 4:3 or 16:9.
namespace tm {
namespace extra {
    namespace {
#ifdef __MWERKS__
#pragma dont_inline on
#endif
        const char* copyStr(char* buf, u32 cap, const char* s)
        {
            snprintf(buf, cap, "%s", s);
            return buf;
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

        const char* activeOrOff(char* buf, u32 cap, int count, const char* zero = "All Off")
        {
            if (count <= 0)
            {
                return copyStr(buf, cap, zero);
            }
            snprintf(buf, cap, "%d Active", count);
            return buf;
        }

        int countBits32(u32 v)
        {
            int n = 0;
            while (v != 0u)
            {
                n += static_cast<int>(v & 1u);
                v >>= 1;
            }
            return n;
        }

        int countOsdToggles(const main::Settings& s)
        {
            return countBits32(ui::activeEffectiveOsdMask(s));
        }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
        u32 pageVisibleMask(u8 pageId)
        {
            const ui::MenuScope* sc = ui::menuScope();
            if (sc == NULL)
            {
                return 0xFFFFFFFFu;
            }
            const ui::MenuDef& def = ui::labMenu();
            if (pageId >= def.pageCount || def.pages[pageId] == NULL)
            {
                return 0u;
            }
            const ui::Page& p = *def.pages[pageId];
            u32 vis = 0u;
            for (int r = 0; r < p.count; r++)
            {
                const ui::Option& o = p.options[r];
                if ((o.kind == ui::kKindMenu && (sc->hiddenPagesLo & (1u << o.max)) != 0u)
                    || (sc->hideOption != NULL && sc->hideOption(pageId, o)))
                {
                    continue;
                }
                vis |= (1u << r);
            }
            return vis;
        }

        int countVisibleFighterBars(const main::Settings& s)
        {
            u8 m = s.comboTrainer.enabledMeters;
            u32 active = ((m & (main::kMeterHitstun | main::kMeterHitlag | main::kMeterShieldstun)) ? 1u : 0u)
                         | ((m & main::kMeterIasa) ? 2u : 0u)
                         | ((m & (main::kMeterIntang | main::kMeterLedgeIntang)) ? 4u : 0u)
                         | ((m & main::kMeterDi) ? 8u : 0u);
            return countBits32(active & pageVisibleMask(ui::pages::P_COMBO_METERS));
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

        int countOverlayActive(const main::OverlaySettings& ov, bool solo)
        {
            int n = 0;
            for (int g = 0; g < main::kOverlayGroups; g++)
            {
                if (solo && (g == game::kGroupHitstun || g == game::kGroupShieldStun || g == game::kGroupJumps))
                {
                    continue;
                }
                if (ov.groups[g] != 0) n++;
            }
            return n;
        }

        int countInfoRows(const main::InfoSettings& info)
        {
            int n = 0;
            for (int r = 0; r < main::kInfoRows; r++)
            {
                if (info.rows[r] != 0) n++;
            }
            return n;
        }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
        const char* nthStr(const char* p, int idx)
        {
            while (idx-- > 0)
            {
                while (*p++ != '\0') {}
            }
            return p;
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

#ifndef TM_MODULE_EXTRA
        static const char kSumStr[] =
            "Off\0Custom\0On\0Default\0Actionable\0All Off\0Per-Hit\0Active\0Adaptive\0" // 0..8
            "Top Tabs\0Sidebar\0Heatmap\0Grab Boxes\0Ledge Box\0Stage Coll\0"         // 9..14
            "PSA: P1\0PSA: CPU\0Info HUD\0Debug HUD\0"                                // 15..18
            "Invis\0Empty\0D-Pad Pluck\0Presets\0"                                   // 19..22
            "Infinite Fuse\0Start Hold\0"                                            // 23..24
            "Banana Peel\0Peach Turnip\0Link Bomb\0Snake Grenade\0"                  // 25..28
            "Bob-omb\0Mr. Saturn\0Capsule\0Home-Run Bat\0"                          // 29..32
            "Audio Cues\0Movement\0Basic\0Ledge\0Combat\0Frame Data\0None";         // 33..39
#endif

#ifdef __MWERKS__
#pragma dont_inline on
#endif
        const char* sumStr(int idx)
        {
#ifdef TM_MODULE_EXTRA
            return extraString(kExtraStrSummaries, static_cast<u8>(idx));
#else
            return nthStr(kSumStr, idx);
#endif
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

        const char* summarizeOverlays(const main::OverlaySettings& ov, bool solo, char* buf, u32 cap)
        {
            int active = countOverlayActive(ov, solo);
            if (active <= 0)
            {
                return copyStr(buf, cap, sumStr(0));
            }
            if (ov.preset >= 1 && ov.preset <= 3)
            {
                return copyStr(buf, cap, sumStr(ov.preset == 1 ? 4 : (31 + ov.preset)));
            }
            return activeOrOff(buf, cap, active, sumStr(0));
        }

        const char* summarizeInfo(const main::InfoSettings& info, char* buf, u32 cap)
        {
            int rows = countInfoRows(info);
            if (rows <= 0)
            {
                return copyStr(buf, cap, sumStr(0));
            }
            if (info.preset > 0 && info.preset < 5)
            {
                return copyStr(buf, cap, sumStr(34 + info.preset));
            }
            snprintf(buf, cap, "%d Rows", rows);
            return buf;
        }

        const char* summarizeHudOverlays(const main::Settings& s, char* buf, u32 cap)
        {
            const ui::MenuScope* sc = ui::menuScope();
            bool solo = sc != NULL && sc->soloP1Values;
            u32 vis = pageVisibleMask(ui::pages::P_HUD_OVERLAYS);
            int n = 0;
            if ((vis & (1u << 0)) != 0u && countOverlayActive(s.overlay[0], solo) > 0) n++;
            if ((vis & (1u << 1)) != 0u && countOverlayActive(s.overlay[1], false) > 0) n++;
            if ((vis & (1u << 2)) != 0u && s.osd.timingBar != main::kTimingBarOff) n++;
            if ((vis & (1u << 3)) != 0u && s.osd.movementFx != main::kMovementFxOff) n++;
            if ((vis & (1u << 5)) != 0u && countVisibleFighterBars(s) > 0) n++;
            if ((vis & (1u << 6)) != 0u && s.general.ledgeHud != 0) n++;
            if ((vis & (1u << 8)) != 0u && s.inputViewerOpts.fighterTechOverlay != 0) n++;
            if ((vis & (1u << 9)) != 0u && s.inputViewerOpts.threatRange != 0) n++;
            return activeOrOff(buf, cap, n, sumStr(5));
        }

        bool techWeightsCustom(const cpu::CpuOptions& c)
        {
            if (c.missTechWait != 0) return true;
            for (int i = 0; i < 4; i++)
            {
                if (c.techChance[i] != 25 || c.getupChance[i] != 25) return true;
            }
            return false;
        }

        const char* summarizeCounters(const main::Settings& s, char* buf, u32 cap)
        {
            const cpu::CpuOptions& c = s.cpu.options;
            const cpu::CpuTables& t = s.cpuTables;
            int idx = -1;
            if (c.adaptiveMode != cpu::kAdaptiveOff) idx = 8;
            else
            {
                if (c.multiReversal == 0)
                {
                    for (int h = 0; h < cpu::kAdvancedHits; h++)
                    {
                        if (t.hits[h].logic != cpu::kLogicDefault)
                        {
                            idx = 6;
                            break;
                        }
                    }
                }
                if (idx < 0)
                {
                    idx = (c.counterGround == 0 && c.counterAir == 0 && c.counterShield == 0) ? 0 : 7;
                }
            }
            return copyStr(buf, cap, sumStr(idx));
        }

        int activeCpuFtKind()
        {
            game::FighterRef ref;
            if (game::findFighter(true, ref))
            {
                int k = cpu::fighterKind(ref.entryId);
                if (k >= 0) return k;
            }
            return cpu::kKindAny;
        }

        const char* summarizePool(const main::Settings& s, char* buf, u32 cap)
        {
            int checkKind = activeCpuFtKind();
            int counts[3] = {0, 0, 0};
            for (int c = 0; c < 3; c++)
            {
                const u8* bits = s.cpuTables.poolBits[c];
                int total = (bits[0] & 1u) != 0 ? 1 : 0;
                int limit = cpu::actionCount(c);
                if (limit > 64) limit = 64;
                for (int idx = 1; idx < limit; idx++)
                {
                    if ((bits[idx >> 3] & (1u << (idx & 7))) != 0 && cpu::actionFor(c, idx, checkKind) != NULL)
                    {
                        total++;
                    }
                }
                counts[c] = total;
            }
            u8 singleCat = ui::pages::primedPoolCategory();
#ifndef TM_MODULE_EXTRA_LAB
            if (singleCat >= cpu::kListCount && curatedMenuActiveMode() == kCurModeShieldPressure)
            {
                singleCat = cpu::kListShield;
            }
#endif
            if (singleCat < cpu::kListCount)
            {
                int n = counts[singleCat];
                if (n <= 0)
                {
                    return copyStr(buf, cap, sumStr(39));
                }
                snprintf(buf, cap, "%d %s", n, n == 1 ? "Move" : "Moves");
                return buf;
            }
            int total = counts[0] + counts[1] + counts[2];
            if (total <= 0)
            {
                return copyStr(buf, cap, sumStr(39));
            }
            snprintf(buf, cap, "%d Active", total);
            return buf;
        }
#ifdef __MWERKS__
#pragma dont_inline on
#endif
        const char* summarizeEarlyPage(u8 targetPageId, const main::Settings& s, char* buf, u32 cap)
        {
            const cpu::CpuOptions& c = s.cpu.options;
            const char* lit = NULL;
            int litIdx = -1;
            if (targetPageId == ui::pages::P_CONTROLS)
            {
                litIdx = s.controls.menuStyle == main::kMenuStyleTabs ? 9 : 10;
            }
            else if (targetPageId == ui::pages::P_DEBUG)
            {
                const ui::MenuScope* sc = ui::menuScope();
                bool solo = sc != NULL && sc->soloP1Values;
                u8 whoMask = solo ? 1u : 3u;
                u32 vis = pageVisibleMask(ui::pages::P_DEBUG);
                const bool conds[9] = {
                    (vis & (1u << 0)) != 0u && s.inputViewerOpts.hitboxArrows != main::kStudyOff,
                    ((vis & (1u << 6)) != 0u && (s.display.models & whoMask) != whoMask)
                        || ((vis & (1u << 7)) != 0u && s.display.stageModel == 0)
                        || ((vis & (1u << 8)) != 0u && s.display.effects == 0),
                    (vis & (1u << 5)) != 0u && s.display.envCollision != 0,
                    (vis & (1u << 4)) != 0u && (s.stageOptions.ledgeGrabBox & whoMask) != 0,
                    (vis & (1u << 3)) != 0u && (s.display.grabVisualizer & whoMask) != 0,
                    (vis & (1u << 1)) != 0u && (s.display.heatmap & whoMask) != 0,
                    (vis & (1u << 14)) != 0u && s.display.debugOverlay != 0,
                    ((vis & (1u << 10)) != 0u && countInfoRows(s.info[0]) > 0)
                        || ((vis & (1u << 11)) != 0u && countInfoRows(s.info[1]) > 0),
                    (vis & (1u << 9)) != 0u
                        && (solo ? (s.display.psaInspector == main::kPsaP1) : (s.display.psaInspector != 0))
                };
                static const u8 kDbgIdx[9] = {7, 7, 14, 13, 12, 11, 18, 17, 15};
                int n = 0;
                int hit = 0;
                for (int i = 0; i < 9; i++)
                {
                    if (conds[i])
                    {
                        n++;
                        hit = kDbgIdx[i];
                    }
                }
                if (n > 1) return activeOrOff(buf, cap, n, sumStr(0));
                litIdx = (hit == 15 && s.display.psaInspector != main::kPsaP1) ? 16 : hit;
            }
            else if (targetPageId == ui::pages::P_TECH)
            {
                static const char kTech[] = "Random\0In Place\0Away\0Toward\0Miss\0To Center\0To Ledge";
                u8 t = c.tech < cpu::kTechCount ? c.tech : 0;
                bool other = c.getup != cpu::kGetupRandom || c.techSound != 0
                             || c.techTrap != cpu::kTrapOff || s.techInvis.preTechDrift != 0 || techWeightsCustom(c);
                if (t == cpu::kTechRandom && (other || s.techInvis.mode != 0))
                {
                    litIdx = other ? 1 : 19;
                }
                else
                {
                    lit = nthStr(kTech, t);
                }
            }
            else if (targetPageId == ui::pages::P_ADVANCED_COUNTER)
            {
                int n = 0;
                for (int i = 0; i < cpu::kAdvancedHits; i++)
                {
                    if (s.cpuTables.hits[i].logic != cpu::kLogicDefault) n++;
                }
                return activeOrOff(buf, cap, n, sumStr(0));
            }
            else if (targetPageId == ui::pages::P_SLOTS || targetPageId == ui::pages::P_SLOT_ODDS)
            {
                int used = 0;
                for (int side = 0; side < 2; side++)
                {
                    for (int sl = 0; sl < 12; sl++)
                    {
                        if (record::slotHasInputs(side, sl)) used++;
                    }
                }
                if (used <= 0)
                {
                    litIdx = 20;
                }
                else
                {
                    snprintf(buf, cap, "%d Saved", used);
                    return buf;
                }
            }
            if (litIdx >= 0) lit = sumStr(litIdx);
            return lit != NULL ? copyStr(buf, cap, lit) : NULL;
        }

        const char* summarizeLatePageB(u8 targetPageId, const main::Settings& s, char* buf, u32 cap)
        {
            const cpu::CpuOptions& c = s.cpu.options;
            int litIdx = -1;
            if (targetPageId == ui::pages::P_OLIMAR)
            {
                const main::FighterMechanicsSettings& fm = s.fighterMechanics;
                u8 mode = olimarDpadMode(fm);
                if (mode == main::kOlimarDpadPluck) litIdx = 21;
                else if (mode == main::kOlimarDpadPresets) litIdx = 22;
                else if (olimarEffectivePullMask(fm) != main::kOlimarPullPoolAll || olimarWhistleColor(fm) != 0u
                         || fm.olimarMaturity != 0 || (fm.olimarColorMatAndMode & 0x03FFu) != 0u
                         || (fm.olimarStartLineup & 0x0FFFu) != 0u || s.fighterKits.olimarShuffleOnReset != 0)
                {
                    litIdx = 1;
                }
                else
                {
                    litIdx = 3;
                }
            }
            else if (targetPageId == ui::pages::P_OSD_INDIVIDUAL)
            {
                return activeOrOff(buf, cap, countOsdToggles(s));
            }
            else if (targetPageId == ui::pages::P_TECH_WEIGHTS)
            {
                litIdx = techWeightsCustom(c) ? 1 : 3;
            }
            else if (targetPageId == ui::pages::P_COMBO_METERS)
            {
                return activeOrOff(buf, cap, countVisibleFighterBars(s), sumStr(5));
            }
            else if (targetPageId == ui::pages::P_HUD_OVERLAYS)
            {
                return summarizeHudOverlays(s, buf, cap);
            }
            else if (targetPageId == ui::pages::P_SAVESTATES)
            {
                int count = savestate::slotCount();
                if (count <= 0)
                {
                    return copyStr(buf, cap, sumStr(0));
                }
                int sel = savestate::selectedSlot();
                if (sel < 0 || sel >= count)
                {
                    sel = 0;
                }
                const char* st = savestate::slotHasState(sel) ? "Saved" : (savestate::slotReady(sel) ? "Auto" : "Empty");
                snprintf(buf, cap, "Slot %d (%s)", sel + 1, st);
                return buf;
            }
            else if (targetPageId == ui::pages::P_LAB_ITEMS)
            {
                if (s.stageOptions.labItemChoice > main::kLabItemAuto
                    && s.stageOptions.labItemChoice < main::kLabItemChoiceCount)
                {
                    litIdx = 24 + static_cast<int>(s.stageOptions.labItemChoice);
                }
                else if (s.stageOptions.labItemFuse != main::kLabItemFuseNormal)
                {
                    litIdx = 23;
                }
                else if (s.fighterKits.startHoldingItem != 0)
                {
                    litIdx = 24;
                }
                else
                {
                    litIdx = 3;
                }
            }
            return litIdx >= 0 ? copyStr(buf, cap, sumStr(litIdx)) : NULL;
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
    }

    const char* menuSubmenuSummary(u8 targetPageId, char* buf, u32 cap)
    {
        if (buf == NULL || cap == 0u)
        {
            return NULL;
        }
        buf[0] = '\0';
        if (targetPageId == kCurPageAux)
        {
            if (curatedMenuActiveMode() == kCurModeShieldDrop)
            {
                int n = countBits32(ui::pages::scenarioAuxMenuState()->shieldDropMixMask & 0x3Fu);
                if (n <= 0)
                {
                    return copyStr(buf, cap, "None");
                }
                snprintf(buf, cap, n == 1 ? "1 Move" : "%d Moves", n);
                return buf;
            }
#if !defined(TM_MODULE_EXTRA2) || defined(TM_MODULE_EXTRA_SCEN)
            if (curatedMenuActiveMode() == kCurModeSdi)
            {
                u8 pIdx = ui::pages::scenarioAuxMenuState()->sdiMatchupPreset;
                const SdiMatchupPresetDesc* pd = sdiMatchupPresetAt(pIdx);
                return copyStr(buf, cap, pd != NULL ? pd->shortLabel : "10 Drills");
            }
#endif
            return NULL;
        }
        const main::Settings& s = main::settings();

        if (targetPageId >= ui::pages::P_CONTROLS && targetPageId <= ui::pages::P_SLOTS)
        {
            return summarizeEarlyPage(targetPageId, s, buf, cap);
        }
        if (targetPageId == ui::pages::P_P1_OVERLAYS || targetPageId == ui::pages::P_CPU_OVERLAYS)
        {
            const ui::MenuScope* sc = ui::menuScope();
            bool solo = targetPageId == ui::pages::P_P1_OVERLAYS && sc != NULL && sc->soloP1Values;
            return summarizeOverlays(s.overlay[targetPageId - ui::pages::P_P1_OVERLAYS], solo, buf, cap);
        }
        if (targetPageId == ui::pages::P_P1_INFO || targetPageId == ui::pages::P_CPU_INFO)
        {
            return summarizeInfo(s.info[targetPageId - ui::pages::P_P1_INFO], buf, cap);
        }
        if (targetPageId == ui::pages::P_CPU_COUNTERS)
        {
            return summarizeCounters(s, buf, cap);
        }
        if (targetPageId == ui::pages::P_COUNTER_POOL)
        {
            return summarizePool(s, buf, cap);
        }
        if ((targetPageId >= ui::pages::P_OLIMAR && targetPageId <= ui::pages::P_HUD_OVERLAYS)
            || targetPageId == ui::pages::P_SAVESTATES || targetPageId == ui::pages::P_LAB_ITEMS)
        {
            return summarizeLatePageB(targetPageId, s, buf, cap);
        }
        return NULL;
    }
}
}
