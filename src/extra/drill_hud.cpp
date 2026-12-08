#include "extra/drill_hud.h"

#include <GX/GXGeometry.h>
#include <GX/GXTypes.h>
#include <cstdio>
#include <gf/gf_camera.h>
#include <gf/gf_pad_status.h>
#include <string.h>

#include "extra/btt_menu.h"
#include "extra/combo_break_rush.h"
#include "extra/combo_break_rush_core.h"
#include "extra/curated_isolation.h"
#include "extra/curated_isolation_core.h"
#include "extra/drill_core_engines.h"
#include "extra/drill_float_djc_core.h"
#include "extra/drill_frame_snapshot.h"
#include "extra/drill_hover_ps_engines.h"
#include "extra/drill_hud_core.h"
#include "extra/drill_pplus_tech_engines.h"
#include "extra/drill_practice_driver.h"
#include "extra/fighter_swap.h"
#include "extra/hud_draw.h"
#include "extra/menu_descriptions.h"
#include "extra/net_alloc.h"
#include "extra/scenario_presets.h"
#include "extra/stage_geom.h"
#include "extra/ui_assets.h"
#include "main/extra.h"
#include "main/game/fighters.h"
#include "main/game/freeze.h"
#include "main/game/pad_inmatch.h"
#include "main/game/tracker.h"
#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/lab.h"
#include "main/savestate/savestate.h"
#include "main/services.h"
#include "main/settings.h"
#include "main/storage/notice.h"
#include "main/ui/hud_layout.h"
#include "main/ui/menu.h"
#include "main/ui/osd.h"
#include "main/ui/suggested_osds.h"
#include "main/ui/pages/scenarios.h"
#include "main/ui/state_colors.h"
#include "main/ui/style.h"
#include "shared/game/mem.h"
#include "shared/drill_session.h"
#include "shared/game/menu_sound.h"
#include "shared/game/pad_bits.h"
#include "shared/interface.h"
#include "shared/log.h"
#include "shared/per_char_bests.h"
#include "shared/telemetry.h"
#include "shared/ui_icons.h"

namespace tm {
namespace extra {
    namespace {
        enum {
            kPorts = iface::kPadCount,
            // label() flags: bits 0..1 align (0 left, 1 right, 2 center),
            // bits 2..4 size/font preset (0=8pt, 1=10pt, 2=disp 8.5pt, 3=disp 13pt, 4=disp 20pt),
            // bit 5 = gold display bottom, bit 6 = red display bottom, bit 7 = clamp to 168*xs.
            kAlignRight = 1,
            kAlignCenter = 2,
            kSz10 = 1 << 2,
            kSzDisp85 = 2 << 2,
            kSzDisp13 = 3 << 2,
            kSzDisp20 = 4 << 2,
            kDispGold = 1 << 5,
            kDispRed = 1 << 6,
            kClamp168 = 1 << 7
        };

        const u32 kGradeCols[5] = {0xA0BCC4FFu, kHudGold, kHudGreen, kHudRed, kHudWarn};
        const u32 kPipCols[5] = {0x20343EFFu, kHudGold, kHudGreen, kHudRed, kHudWarn};
        const float kScales[5] = {
            ui::style::kTypeMicro / ui::style::kCapHeight,
            ui::style::kTypeBody / ui::style::kCapHeight,
            ui::style::kTypeMeta / ui::style::kDisplayCapHeight,
            ui::style::kTypeHeading / ui::style::kDisplayCapHeight,
            ui::style::kTypeHero / ui::style::kDisplayCapHeight
        };
        const char kPromptLabels[] = "Retry\0Mode Select";

        // Single consolidated runtime block avoids per-static PowerPC -sdata 0 address loads.
        // Motion state (ptrVisual, hitFlashTimer, modalAnim, modalNewBestPop, prevMotionDrill)
        // is strictly 8 bytes total with zero heap allocations and zero idle pulsing.
        struct Runtime {
#if TM_TEST_TELEMETRY
            DrillHudDebugBlock debug;
#endif
            DrillHudState st;
            DrillHudState modalSnap; // Last completed summary kept for 4f Retry fade-out after st resets.
            drills::Session* sess;
            u32 prevHeld[kPorts];
            u32 releaseMask[kPorts];
            float xs;
            float ptrVisual;    // 4 B: smoothed timing-bar pointer cell (< 0 = hidden/unset)
            u8 hitFlashTimer;   // 1 B: 5..0f landed-cell brightness/gold flash on hit
            u8 modalAnim;       // 1 B: 0..8f modal reveal (steps -2/f on exit -> 4f exit)
            u8 modalNewBestPop; // 1 B: 5..0f focal pop strictly on New Best! badge
            u8 prevMotionDrill; // 1 B: active drill id to snap pointer on drill switch
            u8 hudFade;         // 1 B: 0..5f smooth fade-in on drill attach/start/retry
            u8 hudExitFade;     // 1 B: 9..0f smooth fade-out when exiting a live drill
            u8 waitRelease;
            u8 lastPadType;
            u8 fresh;
            u8 prevConn;
            u8 prevType[kPorts];
            u8 synced;
            u8 pausedByUs;
            u16 shortcutHintTimer;
        };

        static Runtime* s_rtPtr = NULL;

#ifdef __MWERKS__
#pragma dont_inline on
#endif
        void fillRectA(float x, float y, float w, float h, u32 col, float alpha)
        {
            gfx::fillRect(x, y, w, h, ui::style::scaleAlpha(col, alpha));
        }

        void fillGradVA(float x, float y, float w, float h, u32 top, u32 bot, float alpha)
        {
            gfx::fillGradV(x, y, w, h, ui::style::scaleAlpha(top, alpha), ui::style::scaleAlpha(bot, alpha));
        }

        const char* liveStr(int idx)
        {
#ifdef TM_MODULE_EXTRA
            return extraString(kExtraStrDrillLive, static_cast<u8>(idx));
#else
            static const char kLiveStr[] =
                "Result\0"       // 0
                "Streak\0"       // 1
                "Rate\0"         // 2
                "READY\0"        // 3
                "INTO TARGET\0"  // 4
                "ALC Rule On\0"  // 5
                "Check Cast\0"   // 6
                "Set\0"          // 7
                "Early\0"        // 8
                "Late\0"         // 9
                "Wavedash\0"     // 10
                "Timing\0"       // 11
                "Angle\0"        // 12
                "Short\0"        // 13
                "Overshoot\0"    // 14
                "Perfect f1\0"   // 15
                "No Dodge\0"     // 16
                "Late Dodge\0"   // 17
                "Airdodge\0"     // 18
                "Zair (L/R)\0"   // 19
                "Miss\0"         // 20
                "Ready\0"        // 21
                "--\0"           // 22
                "L-Cancel +HL\0" // 23
                "L-Cancel\0"     // 24
                "7f\0"           // 25
                "1f\0"           // 26
                "Hitlag\0"       // 27
                "Autocancel\0"   // 28
                "Missed\0"       // 29
                "0f\0"           // 30
                "Powershield\0"  // 31
                "Type\0"         // 32
                "PS-Drop\0"      // 33
                "Reflect\0"      // 34
                "Light->Hard\0"  // 35
                "Physical\0"     // 36
                "Buffered\0"     // 37
                "No Hard Press\0"// 38
                "Shield\0"       // 39
                "Hit\0"          // 40
                "Ledge\0"        // 41
                "Drop\0"         // 42
                "Jump\0"         // 43
                "Dodge\0"        // 44
                "Land\0"         // 45
                "GALINT\0"       // 46
                "On Ledge\0"     // 47
                "SD (FF)\0"      // 48
                "SD\0"           // 49
                "Tourney W.\0"   // 50
                "None\0"         // 51
                "Hover Ok\0"     // 52
                "Float Ok\0"     // 53
                "No L-Cancel\0"  // 54
                "Dropped\0"      // 55
                "TARGET\0"       // 56
                "HC\0"           // 57
                "FC";            // 58
            return drillNthStr(kLiveStr, idx);
#endif
        }

        const char* formatAngleDeg(char* buf, size_t sz, float deg)
        {
            if (!(deg > 0.0f) || !math::isFinitef(deg))
            {
                return liveStr(22);
            }
            float clamped = math::clampf(deg, 0.0f, 360.0f);
            float ang = static_cast<int>(clamped * 10.0f) * 0.1f;
            snprintf(buf, sz, "%.1f deg", static_cast<double>(ang));
            return buf;
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

        void resetMotionState(Runtime& s_rt, bool clearModal)
        {
            s_rt.ptrVisual = -1.0f;
            s_rt.hitFlashTimer = 0u;
            s_rt.hudFade = 0u;
            s_rt.hudExitFade = 0u;
            if (clearModal)
            {
                s_rt.modalAnim = 0u;
                s_rt.modalNewBestPop = 0u;
                s_rt.modalSnap.activeDrill = 0u;
            }
        }

        void unpauseIfNeeded(Runtime& s_rt)
        {
            if (s_rt.pausedByUs)
            {
                game::setGameplayPaused(false);
                s_rt.pausedByUs = 0;
            }
        }

#if TM_TEST_TELEMETRY
        void syncDebug()
        {
            if (s_rtPtr == NULL)
            {
                return;
            }
            Runtime& s_rt = *s_rtPtr;
            s_rt.debug.magic = kDrillHudDebugMagic;
            s_rt.debug.version = kDrillHudDebugVersion;
            memcpy(&s_rt.debug.activeDrill, &s_rt.st.activeDrill, 14);
            s_rt.debug.alcNotice = s_rt.st.alcNotice;
        }
#else
        inline void syncDebug() {}
#endif

        // Compact text renderer supporting system and Brawl Display fonts with optional fade alpha.
        void label(float x, float y, const char* s, u32 col, u8 fl, float alpha = 1.0f)
        {
            int sz = (fl >> 2) & 7;
            bool disp = sz >= 2;
            float sc = kScales[sz];
            float tw = disp ? gfx::displayTextWidth(s, sc) : gfx::textWidth(s, sc);
            float sx = sc;
            if (fl & kClamp168)
            {
                float mw = 168.0f * s_rtPtr->xs;
                if (tw > mw && tw > 0.0f)
                {
                    sx = sc * mw / tw;
                    tw = mw;
                }
            }
            u8 al = fl & 3;
            float dx = al == kAlignCenter ? (x - tw * 0.5f) : (al == kAlignRight ? (x - tw) : x);
            if (disp)
            {
                u32 bot = (fl & kDispGold) ? 0xE89B00FFu : ((fl & kDispRed) ? 0xD8483EFFu : 0xB8E0EEFFu);
                gfx::displayText(dx, ui::style::displayYForCap(y, sc), s, ui::style::scaleAlpha(col, alpha),
                                 ui::style::scaleAlpha(bot, alpha), sx, sc, 1.2f,
                                 ui::style::scaleAlpha(0x050C12FFu, alpha));
            }
            else
            {
                gfx::text(dx, ui::style::textYForCap(y, sc), s, ui::style::scaleAlpha(col, alpha), sx, sc);
            }
        }

        void drawPips(float x, float y, float totalW, float h, int count, const u8* pips, float alpha = 1.0f)
        {
            Runtime& s_rt = *s_rtPtr;
            if (count <= 0)
            {
                count = kDrillFreePips;
            }
            float step = totalW / static_cast<float>(count);
            float gap = (count > 10 ? 1.0f : 2.0f) * s_rt.xs;
            float pw = step - gap;
            if (pw < 1.0f)
            {
                pw = 1.0f;
            }
            for (int k = 0; k < count && k < kDrillMaxSetReps; k++, x += step)
            {
                u8 p = pips[k];
                fillRectA(x, y, pw, h, kPipCols[p < 5 ? p : 0], alpha);
            }
        }

        int primaryTrackedSlot()
        {
            int slot = -1;
            for (int i = 0; i < game::kMaxTracked; i++)
            {
                const game::Tracked* t = game::tracked(i);
                if (t && !t->partner && (!t->cpu || slot < 0))
                {
                    slot = i;
                    if (!t->cpu)
                    {
                        break;
                    }
                }
            }
            return slot;
        }

        void formatPanelBFeedback(const char* fb, char* out, size_t outSize)
        {
            // Packed NUL-separated (from, to) pairs terminated by an empty string.
            static const char kMap[] =
                "INSTANT DJC \0DJC \0"
                "DROPPED FLOAT\0Dropped\0"
                "FLOAT CANCEL\0Float Ok\0"
                "HOVER CANCEL\0Hover Ok\0"
                "EARLY \0Early \0"
                "LATE \0Late \0"
                "INTO TARGET\0Target\0"
                "READY\0Ready\0";
            for (const char* p = kMap; *p != '\0';)
            {
                size_t len = strlen(p);
                const char* to = p + len + 1;
                if (strncmp(fb, p, len) == 0)
                {
                    snprintf(out, outSize, "%s%s", to, fb + len);
                    return;
                }
                p = to + strlen(to) + 1;
            }
            if (strncmp(fb, "GATE ", 5) == 0)
            {
                snprintf(out, outSize, "Gate %.3s", fb + 5);
                return;
            }
            snprintf(out, outSize, "%s", fb);
        }

        void drawLiveHud(const DrillHudState& st, float alphaOverride = -1.0f)
        {
            Runtime& s_rt = *s_rtPtr;
            bool wide = gfx::widescreen();
            u8 d = st.activeDrill;
            int slot = primaryTrackedSlot();
            u8 g = st.lastGrade < 5 ? st.lastGrade : 0;
            u8 target = drillModeTargetReps(st.mode);

            // Format calm right-margin Panel B Stat Plate rows (3 rows, centered).
            char val0[28];
            char val1[24];
            char val2[24];
            const char* v0 = val0;
            const char* v1 = val1;
            const char* v2 = val2;
            u8 cbMode = ui::activeColorblindMode();
            const gfx::Rgba cbGood = ui::gradeColor(ui::kGradeGood, cbMode);
            const gfx::Rgba cbOkay = ui::gradeColor(ui::kGradeOkay, cbMode);
            const gfx::Rgba cbBad = ui::gradeColor(ui::kGradeBad, cbMode);
            const gfx::Rgba gradeLut[5] = {
                kGradeCols[0],
                cbMode == main::kColorblindOff ? kHudGold : cbGood,
                cbGood,
                cbBad,
                cbOkay
            };
            const char* lbl0 = liveStr(0);
            const char* lbl1 = liveStr(1);
            const char* lbl2 = liveStr(2);
            gfx::Rgba col0 = gradeLut[g];
            gfx::Rgba col1 = kHudTextValue;

            const char* fb = st.lastFeedback;
            bool wdTargetCue = (d == drills::kDrillWavedash && drillPracticeConfig().wdTargetZone != 0u);
            if (wdTargetCue && strcmp(fb, liveStr(3)) == 0)
            {
                fb = liveStr(4);
            }
            if (st.alcNotice)
            {
                v0 = (d == drills::kDrillLCancel) ? liveStr(5) : liveStr(6);
            }
            else
            {
                formatPanelBFeedback(fb, val0, sizeof(val0));
            }
            if (st.sessionBest)
            {
                snprintf(val1, sizeof(val1), "%u (Best %u)", static_cast<unsigned>(st.streakFull),
                         static_cast<unsigned>(st.sessionBest));
            }
            else
            {
                snprintf(val1, sizeof(val1), "%u", static_cast<unsigned>(st.streakFull));
            }
            if (target > 0)
            {
                lbl2 = liveStr(7);
                snprintf(val2, sizeof(val2), "%u/%u (%u)", static_cast<unsigned>(st.repsDone),
                         static_cast<unsigned>(target), static_cast<unsigned>(st.repsHit));
            }
            else
            {
                unsigned pct = st.totalAtt > 0u ? (static_cast<unsigned>(st.totalHit) * 100u) / st.totalAtt : 0u;
                snprintf(val2, sizeof(val2), "%u%% (%u/%u)", pct, static_cast<unsigned>(st.totalHit),
                         static_cast<unsigned>(st.totalAtt));
            }

            // Zone 1: Top-Center Timing / State Bar (symmetric Early / Title / Late) or Rep-History Strip.
            gfx::Rgba cells[64];
            int cellCount = 15;
            int ptrCell = -1;
            TimingLegendItem legend[6];
            int legendCount = 0;
            const char* leftLbl = NULL;
            const char* rightLbl = NULL;
            char caption[40];
            char repTagBuf[24];
            const char* capStr = NULL;
            TimingBarFx fx;
            memset(&fx, 0, sizeof(fx));
            fx.pointerPos = -1.0f;
            fx.flashCell = -1;
            fx.tickStartCell = -1;
            fx.tickEndCell = -1;

            if (d == drills::kDrillWavedash)
            {
                // Symmetric 15-cell Wavedash bar: 7 Early (bold crimson) | center cell 7 = Perfect f1 | 7 Late (bold emerald->gold->crimson).
                static const gfx::Rgba kWdCells[15] = {
                    0xE82C3CFFu, 0xE82C3CFFu, 0xE82C3CFFu, 0xEC3838FFu, 0xF04834FFu, 0xF45A30FFu, 0xF66E2CFFu,
                    0x24E46CFFu,
                    0x5EE854FFu, 0xA4E832FFu, 0xE8DC24FFu, 0xF7C01CFFu, 0xFA961CFFu, 0xF66428FFu, 0xE82C3CFFu
                };
                memcpy(cells, kWdCells, sizeof(kWdCells));
                cellCount = 15;
                leftLbl = liveStr(8);
                rightLbl = liveStr(9);
                capStr = liveStr(10);
                lbl0 = liveStr(11);
                lbl1 = liveStr(12);
                const WdCoreState* wd = slot >= 0 ? coreDrillWavedashState(slot) : NULL;
                if (wd != NULL && wd->seq > 0u)
                {
                    const WdResult& r = wd->last;
                    ptrCell = wdTimingBarPointerCell(r, cellCount);
                    col0 = kHudRed;
                    if (r.outcome == kWdOutcomeSuccess)
                    {
                        const WdZoneState* wz = wdTargetCue ? drillPracticeWdZone() : NULL;
                        if (wz != NULL && wz->active != 0u && wz->attempts > 0u
                            && (wz->lastOutcome == kWdZoneShort || wz->lastOutcome == kWdZoneOvershoot))
                        {
                            v0 = wz->lastOutcome == kWdZoneShort ? liveStr(13) : liveStr(14);
                            col0 = cbBad;
                        }
                        else
                        {
                            int f = (r.kind == kWdKindWaveland) ? r.airdodgeAirFrames : r.jumpsquatToDodge;
                            if (f < 1) f = 1;
                            if (f == 1)
                            {
                                v0 = liveStr(15);
                                col0 = cbGood;
                            }
                            else
                            {
                                snprintf(val0, sizeof(val0), "%df Late", f - 1);
                                v0 = val0;
                                col0 = f <= 3 ? cbOkay : kHudWarn;
                            }
                        }
                    }
                    else if (r.outcome == kWdMissNoAirdodge)
                    {
                        if (r.earlyGuardFrames > 0)
                        {
                            snprintf(val0, sizeof(val0), "Early -%df", static_cast<int>(r.earlyGuardFrames));
                            v0 = val0;
                        }
                        else
                        {
                            v0 = r.earlyGuardInSquat != 0 ? liveStr(8) : liveStr(16);
                        }
                    }
                    else if (r.outcome == kWdMissLateAirdodge)
                    {
                        v0 = liveStr(17);
                    }
                    else if (r.outcome == kWdMissUpwardAirdodge)
                    {
                        v0 = liveStr(18);
                    }
                    else if (r.outcome == kWdMissZairTether)
                    {
                        v0 = liveStr(19);
                        col0 = kHudWarn;
                    }
                    else
                    {
                        v0 = liveStr(20);
                    }
                    v1 = formatAngleDeg(val1, sizeof(val1), r.angleDeg);
                    if (r.angleDeg > 0.0f && math::isFinitef(r.angleDeg))
                    {
                        col1 = osd::wavedashAngleColor(r.angleDeg);
                    }
                }
                else
                {
                    v0 = liveStr(21);
                    v1 = liveStr(22);
                }
            }
            else if (d == drills::kDrillLCancel)
            {
                // Chronological L-Cancel bar: 4 Early (red) | cyan hitlag freeze ext | 7f P+ window (green, 7f->1f) | 4 Late (red).
                const LcCoreState* lc = slot >= 0 ? coreDrillLCancelState(slot) : NULL;
                int hitlagExt = (lc != NULL && lc->seq > 0u && lc->last.hitlagFrames > 0) ? lc->last.hitlagFrames : 0;
                if (hitlagExt > 6) hitlagExt = 6;
                cellCount = 15 + hitlagExt;
                for (int i = 0; i < cellCount; i++)
                {
                    if (i < 4) cells[i] = cbBad;
                    else if (i < 4 + hitlagExt) cells[i] = ui::stateColor(ui::kStateColorStun, cbMode);
                    else if (i < 11 + hitlagExt) cells[i] = ui::stateColor(ui::kStateColorActionable, cbMode);
                    else cells[i] = cbBad;
                }
                leftLbl = liveStr(8);
                rightLbl = liveStr(9);
                capStr = hitlagExt > 0 ? liveStr(23) : liveStr(24);
                fx.tickStartCell = 4 + hitlagExt;
                fx.tickEndCell = 10 + hitlagExt;
                fx.tickStartLabel = liveStr(25);
                fx.tickEndLabel = liveStr(26);
                lbl0 = liveStr(11);
                lbl1 = liveStr(27);
                if (lc != NULL && lc->seq > 0u)
                {
                    const LcResult& r = lc->last;
                    col0 = kHudRed;
                    if (r.outcome == kLcSuccessManual)
                    {
                        int pf = r.pressFrame < 1 ? 1 : (r.pressFrame > 7 ? 7 : r.pressFrame);
                        // pf=7 is 7f before landing (earliest valid, leftmost green);
                        // pf=1 is 1f before landing (latest valid, rightmost green next to Late +1f).
                        ptrCell = 4 + hitlagExt + (7 - pf);
                        snprintf(val0, sizeof(val0), "Frame %d/7", pf);
                        v0 = val0;
                        col0 = kHudGreen;
                    }
                    else if (r.outcome == kLcMissEarly)
                    {
                        int ef = r.earlyFrames < 1 ? 1 : r.earlyFrames;
                        ptrCell = 4 - ef;
                        if (ptrCell < 0) ptrCell = 0;
                        snprintf(val0, sizeof(val0), "Early -%df", ef);
                        v0 = val0;
                    }
                    else if (r.outcome == kLcMissLate)
                    {
                        int lf = r.lateFrames < 1 ? 1 : r.lateFrames;
                        ptrCell = 11 + hitlagExt + (lf - 1);
                        if (ptrCell >= cellCount) ptrCell = cellCount - 1;
                        snprintf(val0, sizeof(val0), "Late +%df", lf);
                        v0 = val0;
                    }
                    else if (r.outcome == kLcSuccessAuto)
                    {
                        ptrCell = 4 + hitlagExt + 3;
                        v0 = liveStr(5);
                        col0 = kHudWarn;
                    }
                    else if (r.outcome == kLcAutoCanceled)
                    {
                        v0 = liveStr(28);
                        col0 = kHudYellow;
                    }
                    else
                    {
                        ptrCell = cellCount - 1;
                        v0 = liveStr(29);
                    }
                    if (r.hitlagFrames > 0)
                    {
                        snprintf(val1, sizeof(val1), "+%df", static_cast<int>(r.hitlagFrames));
                        v1 = val1;
                    }
                    else
                    {
                        v1 = liveStr(30);
                    }
                }
                else
                {
                    v0 = liveStr(21);
                    v1 = liveStr(30);
                }
            }
            else if (d == drills::kDrillPowershield)
            {
                // Chronological 14-cell Powershield bar:
                // 6 Early Shield (amber/gold) | centered 2f P+ PS (cyan-emerald, f2/f3 left, f1 right) | 6 Late Hit (crimson).
                static const gfx::Rgba kPsCells[14] = {
                    0xD88228FFu, 0xDF8E2CFFu, 0xE59B30FFu, 0xEAA834FFu, 0xEEB436FFu, 0xF0BE38FFu,
                    0x2EE8C8FFu, 0x2EE8C8FFu,
                    0xEC624CFFu, 0xE85446FFu, 0xE24A42FFu, 0xDC4444FFu, 0xD43E44FFu, 0xC83640FFu
                };
                memcpy(cells, kPsCells, sizeof(kPsCells));
                cellCount = 14;
                leftLbl = liveStr(8);
                rightLbl = liveStr(9);
                capStr = liveStr(31);
                lbl0 = liveStr(11);
                lbl1 = liveStr(32);
                const PsSlot* ps = slot >= 0 ? hoverPsPowershieldSlot(slot) : NULL;
                if (ps != NULL && ps->stats.attempts > 0u)
                {
                    const PsResult& r = ps->last;
                    if (r.outcome == kPsPhysical || r.outcome == kPsReflect)
                    {
                        int wf = r.windowFrame < 1 ? 1 : (r.windowFrame > 3 ? 3 : r.windowFrame);
                        // wf=2/3 is earlier inside the PS window (next to Early -1f); wf=1 is latest (next to Late +1f).
                        ptrCell = (wf <= 1) ? 7 : 6;
                        snprintf(val0, sizeof(val0), "PS f%d", wf);
                        v0 = val0;
                        col0 = kHudGreen;
                        v1 = r.psDropUsed ? liveStr(33)
                                          : (r.outcome == kPsReflect ? liveStr(34)
                                                                     : (r.lightToHard ? liveStr(35) : liveStr(36)));
                    }
                    else if (r.outcome == kPsMissBuffered)
                    {
                        ptrCell = 5;
                        v0 = liveStr(37);
                        col0 = kHudWarn;
                        v1 = liveStr(38);
                    }
                    else if (r.outcome == kPsMissEarly)
                    {
                        int off = r.offsetFrames < 0 ? -r.offsetFrames : r.offsetFrames;
                        ptrCell = 6 - (off < 1 ? 1 : off);
                        if (ptrCell < 0) ptrCell = 0;
                        snprintf(val0, sizeof(val0), "Early -%df", off);
                        v0 = val0;
                        col0 = kHudWarn;
                        v1 = liveStr(39);
                    }
                    else
                    {
                        int off = r.offsetFrames < 1 ? 1 : r.offsetFrames;
                        ptrCell = 8 + (off - 1);
                        if (ptrCell >= cellCount) ptrCell = cellCount - 1;
                        snprintf(val0, sizeof(val0), "Late +%df", off);
                        v0 = val0;
                        col0 = kHudRed;
                        v1 = liveStr(40);
                    }
                }
                else
                {
                    v0 = liveStr(21);
                    v1 = liveStr(22);
                }
            }
            else if (d == drills::kDrillLedgedash)
            {
                static const u8 kLedgeStates[8] = {
                    ui::kStateColorLedge, ui::kStateColorDrop, ui::kStateColorActionable, ui::kStateColorDodge,
                    ui::kStateColorLag,   ui::kStateColorStrike, ui::kStateColorLag,     ui::kStateColorGalint
                };
                static const u8 kLegSt[6] = {
                    ui::kStateColorLedge, ui::kStateColorDrop, ui::kStateColorActionable,
                    ui::kStateColorDodge, ui::kStateColorLag,  ui::kStateColorGalint
                };
                for (int i = 0; i < 6; i++)
                {
                    legend[i].swatch = ui::stateColor(kLegSt[i], cbMode);
                    legend[i].label = liveStr(41 + i);
                }
                legendCount = (main::settings().general.ledgePanel != 0) ? 6 : 0;
                lbl0 = liveStr(46);
                lbl1 = liveStr(47);
                lbl2 = liveStr(12);
                const LedgeCoreState* lg = slot >= 0 ? coreDrillLedgeState(slot) : NULL;
                if (lg != NULL && lg->seq > 0u)
                {
                    const LedgeResult& r = lg->last;
                    const main::GeneralSettings& gen = main::settings().general;
                    if (r.cellCount > 0u)
                    {
                        int gal = (gen.ledgeGalint != 0 && !r.noXlu && r.galint > 0) ? r.galint : 0;
                        int frames = r.cellCount;
                        int maxC = gen.ledgeMaxFrames < 30 ? 30 : (gen.ledgeMaxFrames > 64 ? 64 : gen.ledgeMaxFrames);
                        int first = 0;
                        if (frames + gal > maxC)
                        {
                            int over = frames + gal - maxC;
                            first = over < frames ? over : frames;
                            frames -= first;
                            if (frames + gal > maxC) gal = maxC - frames;
                        }
                        cellCount = frames + gal;
                        if (cellCount < 1) cellCount = 1;
                        for (int i = 0; i < cellCount; i++)
                        {
                            u8 ty = i < frames ? r.cells[first + i] : static_cast<u8>(7);
                            cells[i] = ui::stateColor(kLedgeStates[ty < 8 ? ty : 6], cbMode);
                        }
                        ptrCell = frames < cellCount ? frames : (cellCount - 1);
                    }
                    else
                    {
                        cellCount = 16;
                        for (int i = 0; i < cellCount; i++) cells[i] = kHudCellEmpty;
                    }
                    bool ffDrop = (r.failFlags & kLedgeFailFastfallDrop) != 0u;
                    bool stickLock = (r.failFlags & kLedgeFailLateStickNeutral) != 0u;
                    if (r.outcome == kLedgeOutcomeSd)
                    {
                        v0 = ffDrop ? liveStr(48) : liveStr(49);
                        col0 = cbBad;
                    }
                    else if (r.outcome == kLedgeOutcomeTourneyWinner)
                    {
                        v0 = liveStr(50);
                        col0 = cbBad;
                    }
                    else if (r.outcome == kLedgeOutcomeLandedNoDodge && r.galint <= 0)
                    {
                        v0 = liveStr(16);
                        col0 = cbBad;
                    }
                    else if (r.noXlu)
                    {
                        v0 = liveStr(51);
                        col0 = cbOkay;
                    }
                    else
                    {
                        snprintf(val0, sizeof(val0), r.galint > 0 ? "+%df" : "%df", static_cast<int>(r.galint));
                        v0 = val0;
                        col0 = r.galint > 0 ? cbGood : cbBad;
                    }
                    if (stickLock)
                    {
                        snprintf(val1, sizeof(val1), "%df (Lock)", static_cast<int>(r.cliffWaitFrames));
                    }
                    else if (ffDrop && r.outcome != kLedgeOutcomeSd)
                    {
                        snprintf(val1, sizeof(val1), "%df (FF)", static_cast<int>(r.cliffWaitFrames));
                    }
                    else
                    {
                        snprintf(val1, sizeof(val1), "%df", static_cast<int>(r.cliffWaitFrames));
                    }
                    v1 = val1;
                    v2 = formatAngleDeg(val2, sizeof(val2), r.airdodgeAngle);
                }
                else
                {
                    cellCount = 16;
                    for (int i = 0; i < cellCount; i++) cells[i] = kHudCellEmpty;
                    v0 = liveStr(21);
                    v1 = liveStr(22);
                    v2 = liveStr(22);
                }
            }
            else
            {
                // Distinct discrete streak/rep pip strip (no timing pointer, no Early/Late framing).
                int pips = target > 0 ? static_cast<int>(target) : kDrillFreePips;
                if (pips > kDrillMaxSetReps) pips = kDrillMaxSetReps;
                cellCount = pips;
                for (int i = 0; i < cellCount; i++)
                {
                    u8 p = st.repPips[i];
                    cells[i] = p == 0 ? kHudCellEmpty : gradeLut[p < 5 ? p : 0];
                }
                fx.isRepStrip = true;
                if (d == drills::kDrillHoverFloat && !st.alcNotice && st.totalAtt > 0u)
                {
                    const FloatDjcSlot* fd = slot >= 0 ? hoverPsFloatDjcSlot(slot) : NULL;
                    if (fd != NULL)
                    {
                        const FloatDjcResult& fl = fd->last;
                        if (fl.djcEventFrame > fl.fcEventFrame && fl.djcFrame > 0)
                        {
                            int df = static_cast<int>(fl.djcFrame);
                            if (fl.djcLandOutcome == kDjcLandLCancelOk)
                            {
                                snprintf(val0, sizeof(val0), "DJC f%d + LC", df);
                                col0 = fl.djcGrade <= kDjcLowRising ? cbGood : cbOkay;
                            }
                            else if (fl.djcLandOutcome == kDjcLandAutocancel)
                            {
                                snprintf(val0, sizeof(val0), "DJC f%d + AC", df);
                                col0 = fl.djcGrade <= kDjcLowRising ? cbGood : cbOkay;
                            }
                            else if (fl.djcLandOutcome == kDjcLandLCancelMiss)
                            {
                                snprintf(val0, sizeof(val0), "DJC f%d Miss", df);
                                col0 = cbBad;
                            }
                            else
                            {
                                snprintf(val0, sizeof(val0), "DJC f%d", df);
                                col0 = fl.djcGrade == kDjcInstant ? cbGood
                                                                  : (fl.djcGrade == kDjcLowRising ? cbOkay : cbBad);
                            }
                            v0 = val0;
                        }
                        else if (fl.fcEventFrame > 0)
                        {
                            if (fl.fcOutcome == kFcSuccess)
                            {
                                if (fl.fcActFrame > 0)
                                {
                                    snprintf(val0, sizeof(val0), "%s Act f%d", fl.fcIsHover ? liveStr(57) : liveStr(58),
                                             static_cast<int>(fl.fcActFrame));
                                    v0 = val0;
                                }
                                else
                                {
                                    v0 = fl.fcIsHover ? liveStr(52) : liveStr(53);
                                }
                                col0 = cbGood;
                            }
                            else if (fl.fcOutcome == kFcMissLCancel)
                            {
                                v0 = liveStr(54);
                                col0 = cbBad;
                            }
                            else if (fl.fcOutcome == kFcMissFullLag)
                            {
                                v0 = liveStr(55);
                                col0 = cbBad;
                            }
                        }
                    }
                }
                if (target > 0)
                {
                    capStr = drillHudTitle(d);
                    snprintf(repTagBuf, sizeof(repTagBuf), "%u/%u Reps", static_cast<unsigned>(st.repsDone),
                             static_cast<unsigned>(target));
                    fx.repTag = repTagBuf;
                }
                else
                {
                    if (st.mode == kDrillModeFree)
                    {
                        capStr = drillHudTitle(d);
                    }
                    else
                    {
                        snprintf(caption, sizeof(caption), "%s  -  %s", drillHudTitle(d), drillModeLabel(st.mode));
                        capStr = caption;
                    }
                    if (st.streakFull > 0u)
                    {
                        snprintf(repTagBuf, sizeof(repTagBuf), "Streak %u", static_cast<unsigned>(st.streakFull));
                        fx.repTag = repTagBuf;
                    }
                    else
                    {
                        fx.repTag = liveStr(1);
                    }
                }
            }

            // 60fps timing bar pointer glide (4-5f, alpha=0.45) + 5f landed-cell hit flash.
            // Snaps instantly when game::frozen() (Frame Advance) or switching drills.
            if (s_rt.prevMotionDrill != d)
            {
                s_rt.prevMotionDrill = d;
                s_rt.ptrVisual = -1.0f;
                s_rt.hitFlashTimer = 0u;
            }
            if (!fx.isRepStrip && ptrCell >= 0)
            {
                float targetPtr = i2f(ptrCell);
                if (s_rt.ptrVisual < 0.0f || game::frozen())
                {
                    s_rt.ptrVisual = targetPtr;
                }
                else
                {
                    float dp = targetPtr - s_rt.ptrVisual;
                    if (dp > -0.04f && dp < 0.04f)
                    {
                        s_rt.ptrVisual = targetPtr;
                    }
                    else
                    {
                        s_rt.ptrVisual += dp * 0.45f;
                    }
                }
                fx.pointerPos = s_rt.ptrVisual;
                if (game::frozen())
                {
                    s_rt.hitFlashTimer = 0u;
                }
                else if (s_rt.hitFlashTimer > 0u)
                {
                    fx.flashCell = ptrCell;
                    fx.flashAlpha = i2f(s_rt.hitFlashTimer) * 0.2f;
                    s_rt.hitFlashTimer--;
                }
            }
            else
            {
                s_rt.ptrVisual = -1.0f;
                s_rt.hitFlashTimer = 0u;
            }

            float hudAlpha = 1.0f;
            if (alphaOverride >= 0.0f)
            {
                hudAlpha = alphaOverride;
            }
            else if (game::frozen())
            {
                s_rt.hudFade = 5u;
            }
            else if (s_rt.hudFade < 5u)
            {
                s_rt.hudFade++;
                hudAlpha = ui::style::easeOutCubic(i2f(s_rt.hudFade) * 0.2f);
            }

            const bool ledgeBarOff = (d == drills::kDrillLedgedash && main::settings().general.ledgeHud == 0);
            const bool ledgePlateOff = ledgeBarOff
                                       || (d == drills::kDrillLedgedash && main::settings().general.ledgePanel == 0);
            if (!ledgeBarOff)
            {
                drawTimingBar(cells, cellCount, ptrCell, legendCount > 0 ? legend : NULL, legendCount,
                              legendCount == 0 ? capStr : NULL, wide, leftLbl, rightLbl, &fx, hudAlpha);
            }

            // Zone 2: Panel B Right-Margin Quiet Translucent Stat Plate stacked cleanly under Option A GC controller.
            if (!ledgePlateOff)
            {
                StatPlateRow rows[3];
                rows[0].label = lbl0; rows[0].value = v0; rows[0].valueColor = ui::remapGradeColor(col0, cbMode);
                rows[1].label = lbl1; rows[1].value = v1; rows[1].valueColor = ui::remapGradeColor(col1, cbMode);
                rows[2].label = lbl2; rows[2].value = v2; rows[2].valueColor = kHudTextValue;
                drawStatPlate(rows, 3, hudViewerColumnBottom(wide), wide, hudAlpha);
            }

            // Floating 2D TARGET label above the Wavedash floor target zone (de-boxed outlined text).
            if (wdTargetCue)
            {
                const WdZoneState* wz = drillPracticeWdZone();
                gfCameraManager* camMgr = gfCameraManager::getManager();
                if (wz != NULL && wz->active != 0u && game::isRam(camMgr))
                {
                    Vec3f wp(0.5f * (wz->minX + wz->maxX), wz->y + 10.5f, 0.0f);
                    Vec2f sp(0.0f, 0.0f);
                    camMgr->m_cameras[0].calcProjection3Dto2D(&wp, &sp);
                    float sx = sp.m_x;
                    float sy = sp.m_y;
                    if (sx >= 48.0f && sx <= 592.0f && sy >= 74.0f && sy <= 376.0f)
                    {
                        drawOutlinedCapCenter(sx, sy - 4.0f, liveStr(56), 0xFFD300FFu, ui::style::kTypeMicro, 0.0f,
                                              hudAlpha);
                    }
                }
            }

            if (s_rt.shortcutHintTimer > 0 && alphaOverride < 0.0f)
            {
                if (st.totalAtt > 0 || st.modalOpen || lab::menuOpen())
                {
                    s_rt.shortcutHintTimer = 0;
                }
                else
                {
                    bool dpadDownIsFa = main::settings().controls.dpadDown == main::kDownFrameAdvance;
                    bool hideMoveCpu = dpadDownIsFa
                                       || ((d == drills::kDrillLCancel || d == drills::kDrillHoverFloat)
                                           && activeTargetMode(d, drillPracticeConfig()) == kTargetOff);
                    drawShortcutHint(shortcutHintLabel(d, 0, 0, hideMoveCpu), s_rt.shortcutHintTimer, wide);
                    if (!game::frozen())
                    {
                        s_rt.shortcutHintTimer--;
                    }
                }
            }
        }

        void drawSlantGoldBadge(float cx, float y, float w, float h, float xs, float alpha)
        {
            float slant = h * 0.445f * xs;
            float x0 = cx - w * 0.5f;
            float x1 = cx + w * 0.5f;
            gfx::Rgba edge = ui::style::scaleAlpha(ui::style::kLabGoldEdge, alpha);
            gfx::Rgba topC = ui::style::scaleAlpha(ui::style::kLabGoldTop, alpha);
            gfx::Rgba botC = ui::style::scaleAlpha(ui::style::kLabGoldBot, alpha);
            gfx::prepare();
            GXBegin(GX_QUADS, GX_VTXFMT1, 4);
            gfx::vertex(x0 + slant, y, edge);
            gfx::vertex(x1, y, edge);
            gfx::vertex(x1 - slant, y + h, edge);
            gfx::vertex(x0, y + h, edge);
            float bx = 2.0f * xs;
            float dyS = 2.0f * 0.445f * xs;
            GXBegin(GX_QUADS, GX_VTXFMT1, 4);
            gfx::vertex(x0 + slant - dyS + bx, y + 2.0f, topC);
            gfx::vertex(x1 - dyS - bx, y + 2.0f, topC);
            gfx::vertex(x1 - slant + dyS - bx, y + h - 2.0f, botC);
            gfx::vertex(x0 + dyS + bx, y + h - 2.0f, botC);
        }

        void drawEndModal(float animT, const DrillHudState& st, bool exiting)
        {
            using namespace ui::style;
            Runtime& s_rt = *s_rtPtr;
            float xs = s_rt.xs;
            float eased = exiting ? (1.0f - easeOutCubic(1.0f - animT)) : easeOutCubic(animT);
            float alpha = (animT >= 0.99f) ? 1.0f : (exiting ? eased : (0.15f + 0.85f * eased));
            float yOff = (animT >= 0.99f) ? 0.0f : i2f(f2i(6.0f * (1.0f - eased) + 0.5f));
            float modalW = ui::layout::kDrillModalWidth; // 377.0f (F14)
            float modalTop = ui::layout::kDrillModalTop + yOff; // 113.0f at rest
            float modalH = ui::layout::kDrillModalHeight; // 254.0f
            float ox = 320.0f - (modalW * 0.5f) * xs;
            float inTop = modalTop + kLabBorder;
            float inBot = modalTop + modalH - kLabBorder;
            u8 target = drillModeTargetReps(st.mode);
            if (target == 0)
            {
                target = kDrillSetReps10;
            }

            // Authentic Brawl modal frame with slanted cyan header ribbon + diagonal stripes
            // (matches Settings Upgrade, Quick Setup, and Recordings Browser; zero gold top bar).
            static const ModalFrame kFrame = {
                320.0f - ui::layout::kDrillModalWidth * 0.5f,
                320.0f + ui::layout::kDrillModalWidth * 0.5f,
                ui::layout::kDrillModalTop,
                ui::layout::kDrillModalTop + ui::layout::kDrillModalHeight,
                ui::layout::kDrillModalTop + kLabBorder + kFibBandH,
                0.0f,
                ui::layout::kDrillModalTop + ui::layout::kDrillModalHeight - kLabBorder - kFibBandH - kFibHair,
                422.0f,
                0x070B12B8u
            };
            char titleBuf[28];
            snprintf(titleBuf, sizeof(titleBuf), "%s Practice", drillHudTitle(st.activeDrill));
            drawModalFrame(kFrame, titleBuf, yOff, alpha);

            // Pass 1: badge/pips, stat row slabs, and footer badges before body/footer text.
            float bodyY = inTop + kFibBandH + kFibHair;
            float subY = bodyY + 6.0f;
            float scoreY = subY + 14.0f;
            float badgeY = scoreY + kTypeHero + 6.0f;
            if (st.newBest)
            {
                float pop = 0.0f;
                if (s_rt.st.modalOpen && s_rt.modalNewBestPop > 0u)
                {
                    float u = i2f(s_rt.modalNewBestPop) / 6.0f;
                    pop = 4.0f * u * (1.0f - u);
                    s_rt.modalNewBestPop--;
                }
                float pw = 114.0f * (1.0f + 0.06f * pop) * xs;
                float extraH = pop > 0.01f ? i2f(f2i(2.0f * pop + 0.5f)) : 0.0f;
                float topShift = i2f(f2i(extraH * 0.5f));
                drawSlantGoldBadge(320.0f, badgeY - topShift, pw, 20.0f + extraH, xs, alpha);
            }
            else
            {
                float pw = 220.0f * xs;
                drawPips(320.0f - pw * 0.5f, badgeY + 7.0f, pw, 6.0f, static_cast<int>(target),
                         st.repPips, alpha);
            }

            float rowPad = kFibPad + kLabBorder;
            float rowX = ox + rowPad * xs;
            float rowW = (modalW - 2.0f * rowPad) * xs;
            float lx = rowX + kFibPad * xs;
            float rx = rowX + rowW - kFibPad * xs;
            float ry0 = badgeY + 20.0f + 9.0f;
            for (int r = 0; r < 3; r++)
            {
                float ry = ry0 + i2f(r) * (24.0f + kFibTight);
                fillGradVA(rowX, ry, rowW, 24.0f, kLabRowSlateTop, kLabRowSlateBot, alpha);
                fillRectA(rowX, ry + 22.0f, rowW, kFibHair, kLabRowSlateEdge, alpha);
            }

            float footTop = inBot - kFibBandH - kFibHair;
            u8 ct = s_rt.lastPadType < 4 ? s_rt.lastPadType : 0;
            bool sideways = (ct == gfPadType::WIIMOTE);
            const char* glyphs[2] = {
                sideways ? "2" : "A",
                sideways ? "1" : "B"
            };
            static const gfx::Rgba kBadgeCols[2][3] = {
                {kLabBtnATop, kLabBtnABot, kLabActiveTabText},
                {kLabBtnBTop, kLabBtnBBot, kLabWhiteText}
            };
            float footMid = footTop + kFibHair + kFibBandH * 0.5f;
            float bh = 17.0f;
            float gScale = scaleForCap(kTypeMicro);
            float gCapY = footMid - kTypeMicro * 0.5f;
            float lScale = scaleForCap(kTypeBody);
            float lCapY = footMid - kTypeBody * 0.5f;
            float itemGap = 24.0f * xs;
            float badgeW[2];
            float itemW[2];
            float totalW = 0.0f;
            for (int p = 0; p < 2; p++)
            {
                float bw = bh * xs;
                badgeW[p] = bw;
                float lw = gfx::textWidth(drillNthStr(kPromptLabels, p), lScale);
                itemW[p] = bw + kFibTight * xs + lw;
                totalW += itemW[p];
            }
            totalW += itemGap;
            float footStartX = 320.0f - totalW * 0.5f;
            float px = footStartX;
            for (int p = 0; p < 2; p++)
            {
                drawGlossyPillBadge(px, footMid - bh * 0.5f, badgeW[p], bh, scaleAlpha(kBadgeCols[p][0], alpha),
                                    scaleAlpha(kBadgeCols[p][1], alpha));
                px += itemW[p] + itemGap;
            }

            // Pass 2: batched body & footer text.
            char buf[28];
            snprintf(buf, sizeof(buf), "%u-Rep Set Complete", static_cast<unsigned>(target));
            label(320.0f, subY, buf, kLabDescText, kAlignCenter, alpha);

            unsigned denom = static_cast<unsigned>(target);
            unsigned hits = st.totalHit < target ? static_cast<unsigned>(st.totalHit) : denom;
            unsigned pct = (hits * 100u) / denom;
            snprintf(buf, sizeof(buf), "%u / %u  (%u%%)", hits, denom, pct);
            u8 scFl = kAlignCenter | kSzDisp20 | (pct >= 80u ? kDispGold : (pct < 50u ? kDispRed : 0));
            label(320.0f, scoreY, buf, pct >= 80u ? 0xFFE866FFu : (pct >= 50u ? 0xFFFFFFFFu : 0xFF9E92FFu),
                  scFl, alpha);

            if (st.newBest)
            {
                label(320.0f, badgeY + (20.0f - kTypeMicro) * 0.5f, "New Best!", kLabGoldInk, kAlignCenter, alpha);
            }

            for (int r = 0; r < 3; r++)
            {
                float ry = ry0 + i2f(r) * (24.0f + kFibTight);
                const char* lbl = r == 0 ? "Personal Best" : (r == 1 ? "Best Streak" : drillHighlightLabel(st.activeDrill));
                const char* val = buf;
                u32 vc = 0xF0F4F8FFu;
                if (r == 0)
                {
                    if (st.sessionBest)
                    {
                        snprintf(buf, sizeof(buf), "%u", static_cast<unsigned>(st.sessionBest));
                    }
                    else
                    {
                        val = liveStr(22);
                    }
                    if (st.newBest)
                    {
                        vc = kLabFocusGold;
                    }
                }
                else if (r == 1)
                {
                    snprintf(buf, sizeof(buf), "%u", static_cast<unsigned>(st.bestStreakFull));
                }
                else
                {
                    drillHudFormatHighlight(st, buf, sizeof(buf));
                    vc = 0x6EEAE0FFu;
                }
                label(lx, ry + (24.0f - kTypeBody) * 0.5f, lbl, kGradeCols[0], kSz10, alpha);
                label(rx, ry + (24.0f - kTypeBody) * 0.5f, val, vc, kSz10 | kAlignRight, alpha);
            }

            px = footStartX;
            for (int p = 0; p < 2; p++)
            {
                float bw = badgeW[p];
                float gw = gfx::textWidth(glyphs[p], gScale);
                gfx::text(px + (bw - gw) * 0.5f, textYForCap(gCapY, gScale), glyphs[p],
                          scaleAlpha(kBadgeCols[p][2], alpha), gScale);
                gfx::text(px + bw + kFibTight * xs, textYForCap(lCapY, lScale), drillNthStr(kPromptLabels, p),
                          scaleAlpha(0xF0F4F8FFu, alpha), lScale);
                px += itemW[p] + itemGap;
            }
        }
        // Float / Hover & DJC P1 cast filter: Peach, Yoshi, Ness, Ganondorf, Lucas, Mewtwo.
        // CPU slot stays unrestricted when Target != Off.
        bool floatDjcCastFilter(int slot, u8 gmKind)
        {
            if (slot != 0)
            {
                return true;
            }
            return gmKind == 0x05u || gmKind == 0x0Bu || gmKind == 0x0Du || gmKind == 0x16u || gmKind == 0x1Bu
                   || gmKind == 0x33u;
        }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
        void warpDrillHumanClean(u8 activeDrill)
        {
            if (activeDrill == drills::kDrillLedgedash)
            {
                return;
            }
            StageGeometry geom;
            float sx = 0.0f;
            float sy = 0.0f;
            if (liveGeometry(geom, false, false) && geom.floor.valid)
            {
                sx = 0.5f * (geom.floor.leftX + geom.floor.rightX);
                sy = geom.floor.centerY;
            }
            float hitY = sy;
            if (rayCheckGround(sx, sy + 12.0f, 40.0f, hitY, false))
            {
                sy = hitY;
            }
            game::FighterRef refs[game::kMaxFighters];
            int n = game::listFighters(refs, game::kMaxFighters);
            game::FighterRef hmnRef, cpuRef;
            bool haveHmn = false, haveCpu = false;
            if (findHmnAndCpu(refs, n, hmnRef, cpuRef, haveHmn, haveCpu) && haveHmn)
            {
                warpGroundClean(hmnRef, sx, sy, false, i2f(main::settings().general.playerPercent), 1.0f, true);
            }
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

        void resetDrillRunRuntime(Runtime& s_rt, bool warpHuman)
        {
            coreDrillEnginesRepReset();
            hoverPsResetTransient();
            pplusTechReset();
            drillPracticeReset();
            if (warpHuman)
            {
                warpDrillHumanClean(s_rt.st.activeDrill);
            }
            resetMotionState(s_rt, false);
            s_rt.synced = 0;
        }

        void drillCuratedRestart()
        {
            if (s_rtPtr == NULL || !isValidSkillDrill(s_rtPtr->st.activeDrill))
            {
                return;
            }
            Runtime& s_rt = *s_rtPtr;
            drillHudRetry(s_rt.st);
            resetDrillRunRuntime(s_rt, true);
            syncDebug();
        }

        void drillCuratedResetSettings()
        {
            if (s_rtPtr == NULL || !isValidSkillDrill(s_rtPtr->st.activeDrill))
            {
                return;
            }
            u8 cur = s_rtPtr->st.activeDrill;
            main::Settings& s = main::settings();
            ui::resetDrillOsdSlot(s, cur, ui::pages::kPresetOff);
            PracticeConfig defCfg;
            practiceConfigDefaults(defCfg);
            ui::pages::PracticeMenuState* pm = ui::pages::practiceMenuState();
            pm->mode = 0u;
            memcpy(&pm->psAttackMode, &defCfg.psAttackMode, 9);
            ui::menuScratch()[ui::kPsMoveScratchOffset] = defCfg.psMovement;
            drillPracticeApplyMenu();
            curatedIsolationResetLayer2(s);
            if (cur == drills::kDrillLedgedash)
            {
                s.general.ledgeHud = 1;
                s.general.ledgeMaxFrames = 50;
                s.general.ledgeGalint = 1;
                s.general.ledgePanel = 1;
            }
            s.general.gameSpeed = 0;
            s.general.frameAdvance = 0;
            main::extraStageOptionsChanged();
            drillHudSetMode(0u);
            drillCuratedRestart();
            curatedMenuSyncDynamic();
            lab::frameAdvanceChanged();
            storage::notice(storage::kNoticeOk, "Drill settings reset (Home Lab & PBs kept)");
        }

        static const CuratedModeCallbacks kDrillCuratedCbs = {
            drillCuratedRestart,
            drillCuratedResetSettings,
            NULL
        };

        void syncDrillCuratedMenu(u8 drillId, u8 mode)
        {
            u8 cm = curatedModeForDrill(drillId);
            if (cm != kCurModeNone)
            {
                fighterSwapSetCastFilter(drillId == drills::kDrillHoverFloat ? floatDjcCastFilter : NULL);
                bool freeMode = (mode == kDrillModeFree);
                u32 allow = curatedMenuIsolationAllow(cm, freeMode);
                bool isoOk = curatedIsolationIsActive();
                if (!isoOk)
                {
                    isoOk = curatedIsolationEnterRuntime(allow);
                }
                else
                {
                    curatedIsolationUpdateAllowRuntime(allow);
                }
                // Drills with an active target/shooter CPU need Lab Brain ownership
                // while keeping all other Home Lab CPU counters/DI/reversals zeroed.
                if (isoOk
                    && (drillId == drills::kDrillLCancel || drillId == drills::kDrillHoverFloat
                        || drillId == drills::kDrillPowershield || drillId == drills::kDrillFootstoolAgt))
                {
                    main::settings().cpu.options.control = cpu::kControlLab;
                }
                savestate::setModeBlocked(true);
                bool newly = curatedMenuInstall(cm, &kDrillCuratedCbs);
                if (newly && isoOk && drillId == drills::kDrillLedgedash)
                {
                    main::settings().general.ledgeHud = 1;
                }
                if (newly && isoOk && drillId == drills::kDrillFootstoolAgt)
                {
                    main::settings().cpu.options.behavior = cpu::kBehaviorStand;
                    main::settings().cpu.options.tech = cpu::kTechNone;
                    main::settings().cpu.options.recovery = cpu::kRecoveryPPlusAi;
                }
                curatedMenuSyncDynamic();
                if (newly)
                {
                    lab::resetMenuState();
                }
                lab::frameAdvanceChanged();
            }
            else if ((curatedMenuActiveMode() >= kCurModeLedgedash && curatedMenuActiveMode() <= kCurModePowershield)
                     || curatedMenuActiveMode() == kCurModeFootstoolAgt)
            {
                fighterSwapSetCastFilter(NULL);
                bool was = curatedMenuUninstall();
                savestate::setModeBlocked(false);
                curatedIsolationExitRuntime();
                if (was)
                {
                    lab::resetMenuState();
                }
            }
        }

        void activateDrill(Runtime& s_rt, u8 id, bool fromStart)
        {
            resetMotionState(s_rt, true);
            u16 best = id ? drills::getPerCharBest(s_rt.sess, drills::drillBestSlot(id), drills::liveHumanGmKind()) : 0u;
            drillHudInit(s_rt.st, id, best);
            drillPracticeSetActiveDrill(id);
            ui::pages::PracticeMenuState* pm = ui::pages::practiceMenuState();
            pm->activeDrill = id;
            pm->mode = s_rt.st.mode < 3u ? s_rt.st.mode : 0u;
            if (id)
            {
                syncDrillCuratedMenu(id, s_rt.st.mode);
                s_rt.shortcutHintTimer = kShortcutHintFrames;
                if (s_rt.sess != NULL)
                {
                    if (fromStart)
                    {
                        s_rt.sess->drill = id;
                    }
                    s_rt.sess->drillRan = 1;
                }
                ui::menuScratch()[ui::kLedgeDismissScratchOffset]++;
            }
            if (fromStart)
            {
                s_rt.synced = 0;
            }
            syncDebug();
        }
    }

    void drillHudAttach()
    {
        freeNetPtr(s_rtPtr);
        s_rtPtr = allocNetArray<Runtime>(1);
        if (s_rtPtr == NULL)
        {
            return;
        }
        Runtime& s_rt = *s_rtPtr;
        s_rt.fresh = 1;
        s_rt.sess = drills::sessionIn(main::services().settings());

        u8 id = (s_rt.sess && isValidSkillDrill(s_rt.sess->drill)) ? s_rt.sess->drill
                                                                   : static_cast<u8>(drills::kDrillNone);
        activateDrill(s_rt, id, false);
#if TM_TEST_TELEMETRY
        TM_LOG("drillhud: debug block at %08x\n", &s_rt.debug);
#endif
    }

    void drillHudStartDrill(u8 drillId)
    {
        if (s_rtPtr == NULL || !isValidSkillDrill(drillId))
        {
            return;
        }
        Runtime& s_rt = *s_rtPtr;
        unpauseIfNeeded(s_rt);
        comboBreakRushSetActive(kRushOff);
        activateDrill(s_rt, drillId, true);
    }

    void drillHudDetach()
    {
        if (s_rtPtr == NULL)
        {
            return;
        }
        Runtime& s_rt = *s_rtPtr;
        bool wasActive = isValidSkillDrill(s_rt.st.activeDrill);
        unpauseIfNeeded(s_rt);
        s_rt.st.modalOpen = 0;
        if (wasActive && !bttMenuInstalled() && ui::pages::scenarioMenuState()->preset == ui::pages::kPresetOff)
        {
            syncDrillCuratedMenu(static_cast<u8>(drills::kDrillNone), static_cast<u8>(kDrillModeFree));
            savestate::setModeBlocked(false);
        }
        syncDebug();
        freeNetPtr(s_rtPtr);
    }

    void drillHudSavestateReset()
    {
        if (s_rtPtr != NULL)
        {
            s_rtPtr->synced = 0;
            resetMotionState(*s_rtPtr, false);
        }
    }

    void drillHudFrame()
    {
        if (s_rtPtr == NULL)
        {
            return;
        }
        Runtime& s_rt = *s_rtPtr;
        DrillHudState& st = s_rt.st;
        bool saveBest = false;
#if TM_TEST_TELEMETRY
        if (s_rt.debug.forceComplete)
        {
            s_rt.debug.forceComplete = 0;
            if (isValidSkillDrill(st.activeDrill) && !st.modalOpen)
            {
                drillHudComplete(st);
                s_rt.waitRelease = 1;
                saveBest = true;
            }
        }
#endif
        u8 d = st.activeDrill;
        if (!isValidSkillDrill(d))
        {
            syncDebug();
            return;
        }
        int gmKind = drills::liveHumanGmKind();
        if (s_rt.sess != NULL && s_rt.sess->resetBestsPending != 0u && st.sessionBest > 0u
            && drills::getPerCharBest(s_rt.sess, drills::drillBestSlot(d), gmKind) == 0u)
        {
            st.sessionBest = 0u;
            st.newBest = 0u;
        }
        int slot = primaryTrackedSlot();
        if (slot >= 0)
        {
            DrillEngineFeed feed;
            memset(&feed, 0, sizeof(feed));
            const ExtraFrameSnapshot* snap = extraFrameSnapshot();
            int ftKind = (snap != NULL && snap->slots[slot].valid) ? snap->slots[slot].ftKind : -1;
            switch (d)
            {
            case drills::kDrillLedgedash:
                feed.ledge = coreDrillLedgeState(slot);
                break;
            case drills::kDrillWavedash:
                feed.wd = coreDrillWavedashState(slot);
                if (drillPracticeConfig().wdTargetZone != 0u)
                {
                    const WdZoneState* wz = drillPracticeWdZone();
                    if (wz != NULL && wz->active != 0u)
                    {
                        feed.wdZoneActive = 1u;
                        feed.wdZoneOutcome = wz->lastOutcome;
                        feed.wdZoneAttempts = wz->attempts;
                    }
                }
                break;
            case drills::kDrillLCancel:
                feed.lc = coreDrillLCancelState(slot);
                feed.autoLCancel = coreDrillAutoLCancelActive();
                break;
            case drills::kDrillHoverFloat:
                feed.fd = hoverPsFloatDjcSlot(slot);
                if (ftKind >= 0)
                {
                    feed.ineligibleFighter = !isFloatCapable(ftKind) && !isDjcCapable(ftKind);
                }
                break;
            case drills::kDrillPowershield:
                feed.ps = hoverPsPowershieldSlot(slot);
                break;
            case drills::kDrillFootstoolAgt:
                feed.fa = pplusTechFootstoolAgt(slot);
                break;
            default:
                break;
            }
            bool sync = !s_rt.synced;
            if (sync)
            {
                s_rt.synced = 1;
            }
            bool modalTriggered = false;
            u16 prevAtt = st.totalAtt;
            if ((sync || !st.modalOpen) && drillHudPoll(st, feed, sync) && !sync)
            {
                saveBest = true;
                modalTriggered = st.modalOpen != 0;
                if (!game::frozen() && st.totalAtt != prevAtt
                    && (st.lastGrade == kDrillGradeGood || st.lastGrade == kDrillGradePerfect))
                {
                    s_rt.hitFlashTimer = 5u;
                }
            }
            if (!st.modalOpen && drillHudTickTimer(st))
            {
                saveBest = true;
                modalTriggered = true;
            }
            if (modalTriggered)
            {
                s_rt.waitRelease = 1;
                ui::menuSound(game::kSoundConfirm);
            }
        }
        if (saveBest && s_rt.sess)
        {
            u16 m = drills::recordPerCharBest(s_rt.sess, drills::drillBestSlot(d), gmKind, st.sessionBest);
            st.sessionBest = m;
        }
        syncDebug();
    }

    u32 drillHudHook(u32 phase, gfPadStatus* pads)
    {
        if (s_rtPtr == NULL)
        {
            return 0u;
        }
        Runtime& s_rt = *s_rtPtr;
        DrillHudState& st = s_rt.st;
        if (pads == NULL)
        {
            bool active = isValidSkillDrill(st.activeDrill);
            bool tc = scenarioPresetsWantsTopBand(game::matchState());
            const main::GeneralSettings& gen = main::settings().general;
            bool ledgeDrillHudOff = active && st.activeDrill == drills::kDrillLedgedash && gen.ledgeHud == 0;
            bool topHud = active || tc;
            if (phase == 2u && topHud)
            {
                if (ledgeDrillHudOff)
                {
                    ui::layout::setLabBand(ui::layout::none());
                }
                else
                {
                    bool wide = gfx::widescreen();
                    ui::layout::Box b = ui::layout::drillHudBox(wide);
                    if (active && st.activeDrill == drills::kDrillLedgedash)
                    {
                        int cells = 16;
                        int maxC = gen.ledgeMaxFrames < 30 ? 30 : (gen.ledgeMaxFrames > 64 ? 64 : gen.ledgeMaxFrames);
                        int slot = primaryTrackedSlot();
                        const LedgeCoreState* lg = slot >= 0 ? coreDrillLedgeState(slot) : NULL;
                        if (lg != NULL && lg->seq > 0u && lg->last.cellCount > 0u)
                        {
                            int gal = (gen.ledgeGalint != 0 && !lg->last.noXlu && lg->last.galint > 0)
                                          ? lg->last.galint
                                          : 0;
                            cells = static_cast<int>(lg->last.cellCount) + gal;
                            if (cells > maxC)
                            {
                                cells = maxC;
                            }
                            if (cells < 1)
                            {
                                cells = 1;
                            }
                        }
                        b = ui::layout::drillLedgedashBand(cells, wide);
                    }
                    ui::layout::setLabBand(b);
                }
            }
            const WdZoneState* wz = drillPracticeWdZone();
            bool wdZone = active && st.activeDrill == drills::kDrillWavedash && drillPracticeConfig().wdTargetZone != 0u
                          && wz != NULL && wz->active != 0u;
            bool dupSup = false;
            for (int i = 0; i < kPorts; i++)
            {
                if ((s_rt.releaseMask[i] & game::kPadDUp) != 0u)
                {
                    dupSup = true;
                    break;
                }
            }
            bool claimsDpadLR = drillPracticeClaimsDpadLR()
                                || (active && st.activeDrill >= drills::kDrillWavedash
                                    && st.activeDrill <= drills::kDrillPowershield);
            return (topHud ? 1u : 0u) | (st.modalOpen ? 2u : 0u) | (claimsDpadLR ? 4u : 0u)
                   | (wdZone ? 8u : 0u) | (drillPracticeClaimsDpadDown() ? 16u : 0u)
                   | (drillPracticeCpuInStandby() ? 32u : 0u) | (dupSup ? 64u : 0u);
        }
        if (phase == iface::kPadsSystem)
        {
            game::MatchState m = game::matchState();
            bool liveMatch = m.running && m.training && !m.paused;
            bool anyHeld = false;
            bool sawConn = false;
            int act = 0;
            for (int i = 0; i < kPorts; i++)
            {
                gfPadStatus& p = pads[i];
                bool conn = game::padConnectedInMatch(i, p);
                u8 bit = static_cast<u8>(1u << i);
                u32 ct = conn ? static_cast<u32>(p.m_controllerType) : 0u;
                bool same = !s_rt.fresh && conn && (s_rt.prevConn & bit) != 0u && ct == s_rt.prevType[i];
                u32 held = conn ? p.m_buttonsCurrentFrame.bits : 0u;
                u32 pr = same ? (held & ~s_rt.prevHeld[i]) : 0u;
                s_rt.prevHeld[i] = held;
                s_rt.prevType[i] = static_cast<u8>(ct);
                if (conn)
                {
                    s_rt.prevConn |= bit;
                }
                else
                {
                    s_rt.prevConn &= static_cast<u8>(~bit);
                }
                s_rt.releaseMask[i] = same ? (s_rt.releaseMask[i] & held) : 0u;
                if (conn && held)
                {
                    anyHeld = true;
                }
                if (conn && !sawConn)
                {
                    sawConn = true;
                    s_rt.lastPadType = static_cast<u8>(p.m_controllerType);
                }
                if (st.modalOpen && !s_rt.waitRelease && !act && pr)
                {
                    act = (pr & game::kPadA) ? 1 : (pr & game::kPadB) ? 2 : 0;
                    if (act)
                    {
                        s_rt.lastPadType = static_cast<u8>(p.m_controllerType);
                    }
                }
                else if (!st.modalOpen && liveMatch && isValidSkillDrill(st.activeDrill)
                         && (pr & game::kPadDUp) != 0 && (held & (game::kPadDDown | game::kPadR)) == 0)
                {
                    bool allowMinus = !lab::minusBoundToFrameAdvance(m);
                    u32 modBit = game::hotkeyModifierBit(ct);
                    if (game::dpadModifierReady(ct, held, allowMinus) && modBit != 0u && (held & modBit) != 0u)
                    {
                        drillHudCycleMode(st);
                        resetDrillRunRuntime(s_rt, true);
                        ui::pages::practiceMenuState()->mode = st.mode < 3u ? st.mode : 0u;
                        syncDrillCuratedMenu(st.activeDrill, st.mode);
                        s_rt.releaseMask[i] |= game::kPadDUp;
                        ui::menuSound(game::kSoundMove);
                        syncDebug();
                    }
                }
                else if (!st.modalOpen && liveMatch && isValidSkillDrill(st.activeDrill)
                         && st.activeDrill != drills::kDrillLedgedash && (pr & game::kPadDLeft) != 0)
                {
                    bool allowMinus = !lab::minusBoundToFrameAdvance(m);
                    u32 modBit = game::hotkeyModifierBit(ct);
                    bool wantReset = false;
                    if (st.activeDrill == drills::kDrillFootstoolAgt)
                    {
                        // Footstool uses bare D-Pad taunt directions in P+, so require L+D-Left here.
                        wantReset = game::dpadModifierReady(ct, held, allowMinus) && modBit != 0u
                                    && (held & modBit) != 0u;
                    }
                    else
                    {
                        wantReset = !game::bareDpadBlockedByModifier(ct, held)
                                    && game::dpadModifierReady(ct, held, allowMinus);
                    }
                    if (wantReset)
                    {
                        drillCuratedRestart();
                        s_rt.releaseMask[i] |= game::kPadDLeft;
                        ui::menuSound(game::kSoundConfirm);
                    }
                }
            }
            s_rt.fresh = 0;

            if (st.modalOpen)
            {
                if (s_rt.waitRelease && !anyHeld)
                {
                    s_rt.waitRelease = 0;
                }
                else if (act)
                {
                    memcpy(s_rt.releaseMask, s_rt.prevHeld, sizeof(s_rt.releaseMask));
                    lab::latchButtonsUntilReleased(pads);
                    unpauseIfNeeded(s_rt);
                    if (act == 1)
                    {
                        memcpy(&s_rt.modalSnap, &st, sizeof(st));
                        drillHudRetry(st);
                        resetDrillRunRuntime(s_rt, true);
                    }
                    else
                    {
                        st.modalOpen = 0;
                        resetMotionState(s_rt, true);
                        if (s_rt.sess)
                        {
                            s_rt.sess->drillRan = 1;
                        }
                        lab::exitMatch();
                    }
                    ui::menuSound(act == 2 ? game::kSoundBack : game::kSoundConfirm);
                }
                syncDebug();
            }
        }
        else if (phase == iface::kPadsGame)
        {
            bool m = st.modalOpen != 0;
            if (m != (s_rt.pausedByUs != 0))
            {
                game::setGameplayPaused(m);
                s_rt.pausedByUs = m ? 1 : 0;
            }
            if (m)
            {
                game::trackerStepRuns(false);
            }
        }

        bool modal = st.modalOpen != 0;
        if (!modal)
        {
            drillPracticeOnPad(phase, pads);
        }
        for (int i = 0; i < kPorts; i++)
        {
            u32 mask = modal ? 0xFFFFFFFFu : s_rt.releaseMask[i];
            if (mask)
            {
                gfPadStatus& p = pads[i];
                game::clearPadBits(p, mask);
                if (modal)
                {
                    p.m_lTriggerAnalog = p.m_rTriggerAnalog = 0;
                    p.m_stickX = p.m_stickY = 0;
                    p.m_subStickX = p.m_subStickY = 0;
                }
            }
        }
        return modal ? 1u : 0u;
    }

    void drillHudDraw(const game::MatchState& match)
    {
        if (s_rtPtr == NULL || !match.running || match.paused || lab::menuOpen()
            || gfx::lineHeight(0.5f) <= 0.0f)
        {
            return;
        }
        Runtime& s_rt = *s_rtPtr;
        s_rt.xs = ui::layout::xsOf(gfx::widescreen());
        if (!isValidSkillDrill(s_rt.st.activeDrill))
        {
            if (s_rt.hudExitFade > 0u && isValidSkillDrill(s_rt.modalSnap.activeDrill))
            {
                float a = ui::style::easeOutCubic(i2f(s_rt.hudExitFade) * (1.0f / 9.0f));
                drawLiveHud(s_rt.modalSnap, a);
                if (!game::frozen())
                {
                    s_rt.hudExitFade--;
                    if (s_rt.hudExitFade == 0u)
                    {
                        s_rt.modalSnap.activeDrill = 0u;
                    }
                }
            }
            return;
        }
        if (s_rt.st.modalOpen)
        {
            // 8f smooth modal reveal; trigger 5f New Best! focal pop once on open.
            if (s_rt.modalAnim == 0u && s_rt.st.newBest != 0u)
            {
                s_rt.modalNewBestPop = 5u;
            }
            if (s_rt.modalAnim < 8u)
            {
                s_rt.modalAnim++;
            }
            drawEndModal(i2f(s_rt.modalAnim) * 0.125f, s_rt.st, false);
        }
        else
        {
            drawLiveHud(s_rt.st);
            // 4f fast modal exit fade (<= 0.65 * 8f) over live gameplay without blocking inputs.
            if (s_rt.modalAnim > 0u)
            {
                s_rt.modalAnim = s_rt.modalAnim > 2u ? static_cast<u8>(s_rt.modalAnim - 2u) : 0u;
                if (s_rt.modalAnim > 0u && s_rt.modalSnap.activeDrill != 0u)
                {
                    drawEndModal(i2f(s_rt.modalAnim) * 0.125f, s_rt.modalSnap, true);
                }
                else if (s_rt.modalAnim == 0u)
                {
                    s_rt.modalSnap.activeDrill = 0u;
                }
            }
        }
#if TM_TEST_TELEMETRY
        s_rt.debug.drawCalls++;
#endif
    }

    u8 drillHudActiveId()
    {
        return s_rtPtr != NULL ? s_rtPtr->st.activeDrill : static_cast<u8>(drills::kDrillNone);
    }

    bool drillHudModalOpen()
    {
        return s_rtPtr != NULL && s_rtPtr->st.modalOpen != 0;
    }

    void drillHudSetMode(u8 mode)
    {
        if (s_rtPtr == NULL || !isValidSkillDrill(s_rtPtr->st.activeDrill))
        {
            return;
        }
        u8 clean = mode < kDrillModeCount ? mode : static_cast<u8>(kDrillModeFree);
        Runtime& s_rt = *s_rtPtr;
        if (isValidSkillDrill(s_rt.st.activeDrill))
        {
            ui::pages::practiceMenuState()->mode = clean < 3u ? clean : 0u;
        }
        if (clean != s_rt.st.mode)
        {
            drillHudInitMode(s_rt.st, s_rt.st.activeDrill, s_rt.st.sessionBest, clean);
            syncDrillCuratedMenu(s_rt.st.activeDrill, clean);
            ui::menuScratch()[ui::kLedgeDismissScratchOffset]++;
            resetDrillRunRuntime(s_rt, true);
            syncDebug();
        }
    }

    void drillHudDisable()
    {
        comboBreakRushSetActive(kRushOff);
        ui::menuScratch()[ui::kLedgeDismissScratchOffset]++;
        if (s_rtPtr == NULL)
        {
            return;
        }
        Runtime& s_rt = *s_rtPtr;
        bool wasDrillActive = isValidSkillDrill(s_rt.st.activeDrill);
        bool wasLive = wasDrillActive && s_rt.st.modalOpen == 0;
        DrillHudState prev = s_rt.st;
        unpauseIfNeeded(s_rt);
        resetMotionState(s_rt, true);
        if (wasLive && !game::frozen())
        {
            s_rt.modalSnap = prev;
            s_rt.hudExitFade = 9u;
        }
        drillHudInit(s_rt.st, static_cast<u8>(drills::kDrillNone), 0u);
        drillPracticeSetActiveDrill(kPracticeDrillNone);
        ui::pages::PracticeMenuState* pm = ui::pages::practiceMenuState();
        pm->activeDrill = static_cast<u8>(drills::kDrillNone);
        pm->mode = static_cast<u8>(kDrillModeFree);
        if (wasDrillActive)
        {
            syncDrillCuratedMenu(static_cast<u8>(drills::kDrillNone), static_cast<u8>(kDrillModeFree));
            savestate::setModeBlocked(false);
        }
        syncDebug();
    }

    void drillHudPrepareSwap()
    {
        if (s_rtPtr == NULL || !isValidSkillDrill(s_rtPtr->st.activeDrill))
        {
            return;
        }
        Runtime& s_rt = *s_rtPtr;
        if (s_rt.sess != NULL && s_rt.st.sessionBest > 0u)
        {
            drills::recordPerCharBest(s_rt.sess, drills::drillBestSlot(s_rt.st.activeDrill),
                                      drills::liveHumanGmKind(), s_rt.st.sessionBest);
        }
    }

    void drillHudOnFighterSwap()
    {
        if (s_rtPtr == NULL || !isValidSkillDrill(s_rtPtr->st.activeDrill))
        {
            return;
        }
        Runtime& s_rt = *s_rtPtr;
        u8 d = s_rt.st.activeDrill;
        u8 mode = s_rt.st.mode;
        u16 newBest = drills::getPerCharBest(s_rt.sess, drills::drillBestSlot(d), drills::liveHumanGmKind());
        drillHudInitMode(s_rt.st, d, newBest, mode);
        resetDrillRunRuntime(s_rt, false);
        syncDebug();
    }
}
}
