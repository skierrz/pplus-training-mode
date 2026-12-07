#include "extra/menu_summaries.h"

#include <cstdio>

#include "extra/btt_menu.h"
#ifdef TM_MODULE_EXTRA
#include "extra/menu_descriptions.h"
#endif
#include "extra/olimar_pikmin_logic.h"
#include "main/cpu/actions.h"
#include "main/cpu/view.h"
#include "main/display/display.h"
#include "main/game/fighters.h"
#include "main/record/record.h"
#include "main/settings.h"
#include "main/ui/pages/pages.h"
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

        int countOverlayActive(const main::OverlaySettings& ov)
        {
            int n = 0;
            for (int g = 0; g < main::kOverlayGroups; g++)
            {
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
            "Off\0Custom\0On\0Default\0Standard\0All Off\0Per-Hit\0Active\0Adaptive\0Reversals\0" // 0..9
            "Top Tabs\0Sidebar\0Heatmap\0Grab Boxes\0Ledge Box\0Stage Coll\0"                     // 10..15
            "PSA: P1\0PSA: CPU\0Info HUD\0Debug HUD\0All On\0"                                   // 16..20
            "SDI + ASDI\0SDI\0DI + SDI\0ASDI\0Invis\0Until Hit\0Infinite\0No KB\0"               // 21..28
            "Empty\0Mirrored\0Recovery\0D-Pad Pluck\0Presets\0Fixed";                             // 29..34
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

        const char* summarizeOverlays(const main::OverlaySettings& ov, char* buf, u32 cap)
        {
            if (ov.preset == 1)
            {
                return copyStr(buf, cap, sumStr(4));
            }
            return activeOrOff(buf, cap, countOverlayActive(ov), sumStr(0));
        }

        const char* summarizeInfo(const main::InfoSettings& info, char* buf, u32 cap)
        {
            static const char kPresets[] = "Basic\0Ledge\0Combat\0Frame Data";
            int rows = countInfoRows(info);
            if (rows <= 0)
            {
                return copyStr(buf, cap, sumStr(0));
            }
            if (info.preset > 0 && info.preset < 5)
            {
                return copyStr(buf, cap, nthStr(kPresets, info.preset - 1));
            }
            snprintf(buf, cap, "%d Rows", rows);
            return buf;
        }

        const char* summarizeHudOverlays(const main::Settings& s, char* buf, u32 cap)
        {
            int n = 0;
            if (countOverlayActive(s.overlay[0]) > 0) n++;
            if (countOverlayActive(s.overlay[1]) > 0) n++;
            if (s.osd.timingMeter != main::kTimingMeterOff) n++;
            if (s.osd.techSparkle != main::kTechSparkleOff) n++;
            if ((s.comboTrainer.enabledMeters & main::kMeterAll) != 0) n++;
            if (s.general.ledgeHud != 0) n++;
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
            else if (c.multiReversal != 0) idx = 9;
            else
            {
                for (int h = 0; h < cpu::kAdvancedHits; h++)
                {
                    if (t.hits[h].logic != cpu::kLogicDefault)
                    {
                        idx = 6;
                        break;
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
            snprintf(buf, cap, "G%d A%d S%d", counts[0], counts[1], counts[2]);
            return buf;
        }
#ifdef __MWERKS__
#pragma dont_inline on
#endif
        const char* summarizeEarlyPage(u8 targetPageId, const main::Settings& s, char* buf, u32 cap)
        {
            const cpu::CpuOptions& c = s.cpu.options;
            const char* lit = NULL;
            if (targetPageId == ui::pages::P_CONTROLS)
            {
                lit = sumStr(s.controls.menuStyle == main::kMenuStyleTabs ? 10 : 11);
            }
            else if (targetPageId == ui::pages::P_DEBUG)
            {
                bool arrows = s.inputViewerOpts.hitboxArrows != main::kStudyOff;
                bool heat = s.display.heatmap != 0;
                bool grab = s.display.grabVisualizer != 0;
                bool ledge = s.stageOptions.ledgeGrabBox != 0;
                bool env = s.display.envCollision != 0;
                bool psa = s.display.psaInspector != 0;
                bool info = countInfoRows(s.info[0]) > 0 || countInfoRows(s.info[1]) > 0;
                bool dbg = s.display.debugOverlay != 0;
                int n = (arrows ? 1 : 0) + (heat ? 1 : 0) + (grab ? 1 : 0) + (ledge ? 1 : 0)
                        + (env ? 1 : 0) + (psa ? 1 : 0) + (info ? 1 : 0) + (dbg ? 1 : 0);
                if (n > 1) return activeOrOff(buf, cap, n, sumStr(0));
                if (psa) lit = sumStr(s.display.psaInspector == main::kPsaP1 ? 16 : 17);
                else if (info) lit = sumStr(18);
                else if (dbg) lit = sumStr(19);
                else if (heat) lit = sumStr(12);
                else if (grab) lit = sumStr(13);
                else if (ledge) lit = sumStr(14);
                else if (env) lit = sumStr(15);
                else if (arrows) lit = sumStr(7);
                else lit = sumStr(0);
            }
            else if (targetPageId == ui::pages::P_COMBO_TRAINER)
            {
                const main::ComboTrainerSettings& ct = s.comboTrainer;
                bool custom = ct.randomizePosition != 0 || ct.randomizeDamage != 0
                              || ct.fixedDamageMode != main::kComboDmgCpu || ct.comboTimerAdjustment != 0;
                lit = sumStr(custom ? 1 : (ct.fixPosition != 0 ? 34 : 0));
            }
            else if (targetPageId == ui::pages::P_TECH)
            {
                static const char kTech[] = "Random\0In Place\0Away\0Toward\0Miss";
                u8 t = c.tech < 5 ? c.tech : 0;
                bool extras = c.getup != cpu::kGetupRandom || s.techInvis.mode != 0 || c.techSound != 0
                              || c.techTrap != cpu::kTrapOff || c.techLockout != cpu::kLockoutEarliest
                              || s.techInvis.preTechDrift != 0 || techWeightsCustom(c);
                if (t == cpu::kTechRandom && extras)
                {
                    lit = sumStr((s.techInvis.mode != 0 && c.getup == cpu::kGetupRandom && c.techSound == 0
                                  && c.techTrap == cpu::kTrapOff && c.techLockout == cpu::kLockoutEarliest
                                  && s.techInvis.preTechDrift == 0 && !techWeightsCustom(c))
                                     ? 25
                                     : 1);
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
            else if (targetPageId == ui::pages::P_SLOTS)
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
                    lit = sumStr(29);
                }
                else
                {
                    snprintf(buf, cap, "%d Saved", used);
                    return buf;
                }
            }
            return lit != NULL ? copyStr(buf, cap, lit) : NULL;
        }

        const char* summarizeLatePageA(u8 targetPageId, const main::Settings& s, char* buf, u32 cap)
        {
            const cpu::CpuOptions& c = s.cpu.options;
            const char* lit = NULL;
            if (targetPageId == ui::pages::P_THEME)
            {
                if (s.osd.bgColor == main::kDefaultOsdBgColor && s.osd.bgAlpha == main::kDefaultOsdAlpha
                    && s.osd.menuAccent == main::kMenuAccentTeal && s.osd.infoBgColor == main::kInfoBgDefault
                    && s.osd.infoBgAlpha == main::kInfoAlphaDefault
                    && s.osd.colorblindMode == main::kColorblindOff)
                {
                    lit = sumStr(3);
                }
                else if (s.osd.menuAccent == main::kMenuAccentTeal)
                {
                    lit = sumStr(1);
                }
                else
                {
                    static const char kAccents[] = "P+ Teal\0Brawl Navy\0Violet\0Crimson";
                    u8 acc = s.osd.menuAccent < main::kMenuAccentCount ? s.osd.menuAccent : 0;
                    lit = nthStr(kAccents, acc);
                }
            }
            else if (targetPageId == ui::pages::P_REVERSALS)
            {
                lit = sumStr(c.multiReversal != 0 ? 2 : 0);
            }
            else if (targetPageId == ui::pages::P_CPU_COUNTERS)
            {
                return summarizeCounters(s, buf, cap);
            }
            else if (targetPageId == ui::pages::P_COUNTER_POOL)
            {
                return summarizePool(s, buf, cap);
            }
            return lit != NULL ? copyStr(buf, cap, lit) : NULL;
        }

        const char* summarizeLatePageB(u8 targetPageId, const main::Settings& s, char* buf, u32 cap)
        {
            const cpu::CpuOptions& c = s.cpu.options;
            const char* lit = NULL;
            if (targetPageId == ui::pages::P_OLIMAR)
            {
                const main::FighterMechanicsSettings& fm = s.fighterMechanics;
                u8 mode = olimarDpadMode(fm);
                if (mode == main::kOlimarDpadPluck) lit = sumStr(32);
                else if (mode == main::kOlimarDpadPresets) lit = sumStr(33);
                else if (olimarEffectivePullMask(fm) != main::kOlimarPullPoolAll || olimarWhistleColor(fm) != 0u
                         || fm.olimarMaturity != 0 || (fm.olimarColorMatAndMode & 0x03FFu) != 0u
                         || (fm.olimarStartLineup & 0x0FFFu) != 0u)
                {
                    lit = sumStr(1);
                }
                else
                {
                    lit = sumStr(3);
                }
            }
            else if (targetPageId == ui::pages::P_OSD_INDIVIDUAL)
            {
                return activeOrOff(buf, cap, countOsdToggles(s));
            }
            else if (targetPageId == ui::pages::P_TECH_WEIGHTS)
            {
                lit = sumStr(techWeightsCustom(c) ? 1 : 3);
            }
            else if (targetPageId == ui::pages::P_COMBO_METERS)
            {
                int n = countBits32(static_cast<u32>(s.comboTrainer.enabledMeters & main::kMeterAll));
                return activeOrOff(buf, cap, n, sumStr(5));
            }
            else if (targetPageId == ui::pages::P_HUD_OVERLAYS)
            {
                return summarizeHudOverlays(s, buf, cap);
            }
            return lit != NULL ? copyStr(buf, cap, lit) : NULL;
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
        const main::Settings& s = main::settings();

        if (targetPageId == ui::pages::P_SCENE_VIS)
        {
            const ui::MenuScope* sc = ui::menuScope();
            bool solo = (sc != NULL && sc->soloP1Values);
            int hid = 0;
            bool mdlHid = solo ? ((s.display.models & display::kWhoHuman) == 0)
                               : (s.display.models != display::kWhoBoth);
            if (mdlHid) hid++;
            if (s.display.stageModel == 0) hid++;
            if (s.display.effects == 0) hid++;
            if (s.display.hud == 0) hid++;
            if (hid <= 0)
            {
                return copyStr(buf, cap, sumStr(3));
            }
            snprintf(buf, cap, "%d Hidden", hid);
            return buf;
        }
        if (targetPageId >= ui::pages::P_CONTROLS && targetPageId <= ui::pages::P_SLOTS)
        {
            return summarizeEarlyPage(targetPageId, s, buf, cap);
        }
        if (targetPageId == ui::pages::P_HMN_OVERLAYS || targetPageId == ui::pages::P_CPU_OVERLAYS)
        {
            return summarizeOverlays(s.overlay[targetPageId - ui::pages::P_HMN_OVERLAYS], buf, cap);
        }
        if (targetPageId == ui::pages::P_HMN_INFO || targetPageId == ui::pages::P_CPU_INFO)
        {
            return summarizeInfo(s.info[targetPageId - ui::pages::P_HMN_INFO], buf, cap);
        }
        if (targetPageId >= ui::pages::P_THEME && targetPageId <= ui::pages::P_COUNTER_POOL)
        {
            return summarizeLatePageA(targetPageId, s, buf, cap);
        }
        if (targetPageId >= ui::pages::P_OLIMAR && targetPageId <= ui::pages::P_HUD_OVERLAYS)
        {
            return summarizeLatePageB(targetPageId, s, buf, cap);
        }
        return NULL;
    }
}
}
