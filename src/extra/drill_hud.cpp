#include "extra/drill_hud.h"

#include <GX/GXGeometry.h>
#include <GX/GXTypes.h>
#include <cstdio>
#include <gf/gf_camera.h>
#include <gf/gf_pad_status.h>
#include <string.h>

#include "extra/curated_menu.h"
#include "extra/auto_fade.h"
#include "extra/break_targets.h"
#include "extra/break_targets_core.h"
#include "extra/curated_isolation.h"
#include "extra/curated_isolation_core.h"
#include "extra/drill_core_engines.h"
#include "extra/drill_float_djc_core.h"
#include "extra/drill_frame_snapshot.h"
#include "extra/drill_float_ps_engines.h"
#include "extra/drill_hud_core.h"
#include "extra/drill_pplus_tech_engines.h"
#include "extra/drill_practice_driver.h"
#include "extra/fighter_swap.h"
#include "extra/hud_draw.h"
#include "extra/item_training.h"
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
#include "main/ui/ledgedash_hud.h"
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
#include "shared/game/pad_map.h"
#include "shared/interface.h"
#include "shared/log.h"
#include "shared/per_char_bests.h"
#include "shared/telemetry.h"
#include "shared/ui_icons.h"

namespace tm {
namespace extra {
    namespace {
        enum {
            kPorts = iface::kPadCount
        };

        const u32 kGradeCols[5] = {0xCCCCCCFFu, kHudGold, kHudGreen, kHudRed, kHudWarn};

        // Single consolidated runtime block avoids per-static PowerPC -sdata 0 address loads.
        struct Runtime {
#if TM_TEST_TELEMETRY
            DrillHudDebugBlock debug;
#endif
            DrillHudState st;
            DrillHudState exitSnap; // Snapshot kept for 9f smooth HUD fade-out on exit.
            drills::Session* sess;
            u32 prevHeld[kPorts];
            u32 releaseMask[kPorts];
            float xs;
            float ptrVisual;    // 4 B: smoothed timing-bar pointer cell (< 0 = hidden/unset)
            u8 hitFlashTimer;   // 1 B: 5..0f landed-cell brightness/gold flash on hit
            u8 prevMotionDrill; // 1 B: active drill id to snap pointer on drill switch
            u8 hudFade;         // 1 B: 0..5f smooth fade-in on drill attach/start/retry
            u8 hudExitFade;     // 1 B: 9..0f smooth fade-out when exiting a live drill
            u8 fresh;
            u8 prevConn;
            u8 prevType[kPorts];
            u8 synced;
            u16 shortcutHintTimer;
            FloatDjcResult latchedFd;
            u8 latchedFdKind;     // 0=none, 1=FC/HC/DMF, 2=DJC (calmly held across mid-air DJC)
            u8 latchedFdTechKind; // FcTechKind for latched FC/HC/DMF
            u8 pendingRestartWarp;
            int latchedFdFtKind;  // active fighter kind for Fighter Swap clearing
        };

        static Runtime* s_rtPtr = NULL;
        static Runtime s_rtBuf;

#ifdef __MWERKS__
#pragma dont_inline on
#endif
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
                "Too Short\0"    // 13
                "Too Far\0"      // 14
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
                "Window\0"       // 27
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
                "FC\0"           // 58
                "AGT Frame\0"    // 59
                "Chain\0"        // 60
                "Glide\0"        // 61
                "Streak\0"       // 62
                "Last Tech\0"    // 63
                "Recatch\0"      // 64
                "Juggle\0"       // 65
                "Best\0"         // 66
                "AGT\0"          // 67
                "Glide Toss\0"   // 68
                "Drop OK\0"      // 69
                "Landing\0"      // 70
                "Missed LC\0"    // 71
                "Clean FC\0"     // 72
                "Clean Hover\0"  // 73
                "Clean DMF\0"    // 74
                "Float Cancel\0" // 75
                "Hover Cancel\0" // 76
                "Dead Man's Float\0" // 77
                "Dropped Float\0"// 78
                "Missed L-Cancel\0" // 79
                "DJC\0"          // 80
                "f1\0"           // 81
                "f10\0"          // 82
                "Footstool\0"    // 83
                "Follow-Up\0"    // 84
                "Locks\0"        // 85
                "Short-Hop\0"    // 86
                "Full-Hop\0"     // 87
                "Air Short-Hop\0"// 88
                "Air Full-Hop\0" // 89
                "Locked!\0"      // 90
                "Missed Tech\0"  // 91
                "Teched\0"       // 92
                "Clean\0"        // 93
                "Airborne\0"     // 94
                "Zone\0"         // 95
                "Hit!";          // 96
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

        void resetMotionState(Runtime& s_rt, bool clearSnap)
        {
            s_rt.ptrVisual = -1.0f;
            s_rt.hitFlashTimer = 0u;
            s_rt.hudFade = 0u;
            s_rt.hudExitFade = 0u;
            s_rt.latchedFdKind = 0u;
            s_rt.latchedFdTechKind = 0u;
            s_rt.latchedFdFtKind = -1;
            memset(&s_rt.latchedFd, 0, sizeof(s_rt.latchedFd));
            if (clearSnap)
            {
                s_rt.exitSnap.activeDrill = 0u;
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

#ifdef __MWERKS__
#pragma dont_inline on
#endif
        bool stageHasAnyLedge()
        {
            StageGeometry g;
            return liveGeometry(g, false, false) && g.hasLedges;
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

        void drawLiveHud(const DrillHudState& st, float alphaOverride = -1.0f)
        {
            Runtime& s_rt = *s_rtPtr;
            bool wide = gfx::widescreen();
            u8 d = st.activeDrill;
            int slot = primaryTrackedSlot();
            u8 g = st.lastGrade < 5 ? st.lastGrade : 0;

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
            const char* lbl0 = liveStr(0);
            const char* lbl1 = liveStr(1);
            const char* lbl2 = liveStr(2);
            gfx::Rgba col0 = ui::remapGradeColor(kGradeCols[g], cbMode);
            gfx::Rgba col1 = kHudTextValue;
            gfx::Rgba col2 = kHudTextValue;

            bool wdTargetCue = (d == drills::kDrillWavedash && drillPracticeConfig().wdTargetZone != 0u);
            v0 = liveStr(21);
            if (st.alcNotice)
            {
                v0 = (d == drills::kDrillLCancel) ? liveStr(5) : liveStr(6);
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
            {
                unsigned pct = st.totalAtt > 0u ? (static_cast<unsigned>(st.totalHit) * 100u) / st.totalAtt : 0u;
                snprintf(val2, sizeof(val2), "%u%% (%u/%u)", pct, static_cast<unsigned>(st.totalHit),
                         static_cast<unsigned>(st.totalAtt));
            }

            // Zone 1: Top-Center Timing / State Bar (symmetric Early / Title / Late or adaptive f1..f10).
            gfx::Rgba cells[64];
            int cellCount = 15;
            int ptrCell = -1;
            const char* leftLbl = NULL;
            const char* rightLbl = NULL;
            char caption[40];
            const char* capStr = NULL;
            TimingBarFx fx;
            memset(&fx, 0, sizeof(fx));
            fx.pointerPos = -1.0f;
            fx.flashCell = -1;
            fx.tickStartCell = -1;
            fx.tickEndCell = -1;
            ui::LedgeHudView ledgeView;
            memset(&ledgeView, 0, sizeof(ledgeView));

            if (d == drills::kDrillWavedash)
            {
                // Unified 15-cell Wavedash bar routed through state_colors.h (matches Lab Input Timing Bar).
                gfx::Rgba cEarly = ui::timingTerrainColor(ui::kTimingEarlyLate, cbMode);
                for (int i = 0; i < 7; i++) cells[i] = cEarly;
                for (int i = 0; i < 8; i++) cells[7 + i] = ui::timingWavedashColor(i, cbMode);
                cellCount = 15;
                leftLbl = liveStr(8);
                rightLbl = liveStr(9);
                capStr = liveStr(10);
                lbl0 = liveStr(11);
                lbl1 = liveStr(12);
                const bool wdGrace = main::wdShortHopGraceEnabled(main::settings());
                const WdCoreState* wd = slot >= 0 ? coreDrillWavedashState(slot) : NULL;
                if (st.totalAtt > 0u && wd != NULL && wd->seq > 0u)
                {
                    const WdResult& r = wd->last;
                    ptrCell = wdTimingBarPointerCell(r, cellCount);
                    const WdPanelBTiming pt = classifyWdPanelBTiming(r, wdGrace);
                    col0 = pt.grade == kDrillGradePerfect
                               ? cbGood
                               : (pt.grade == kDrillGradeGood
                                      ? cbOkay
                                      : (pt.grade == kDrillGradeWarn ? ui::remapGradeColor(kHudWarn, cbMode) : cbBad));
                    if (pt.kind == 0u)
                    {
                        snprintf(caption, sizeof(caption), "Wavedash  f1");
                        capStr = caption;
                        v0 = liveStr(15);
                    }
                    else if (pt.kind == 1u)
                    {
                        snprintf(caption, sizeof(caption), "Wavedash  +%df", static_cast<int>(pt.lateFrames));
                        capStr = caption;
                        snprintf(val0, sizeof(val0), "%df Late", static_cast<int>(pt.lateFrames));
                        v0 = val0;
                    }
                    else if (pt.kind == 2u)
                    {
                        int ef = static_cast<int>(-pt.lateFrames);
                        snprintf(caption, sizeof(caption), "Wavedash  -%df", ef);
                        capStr = caption;
                        snprintf(val0, sizeof(val0), "Early -%df", ef);
                        v0 = val0;
                    }
                    else
                    {
                        snprintf(caption, sizeof(caption), "Wavedash  MISS");
                        capStr = caption;
                        static const u8 kMissStr[6] = {8, 16, 17, 18, 19, 20};
                        int mi = static_cast<int>(pt.kind) - 3;
                        v0 = liveStr(kMissStr[mi >= 0 && mi < 6 ? mi : 5]);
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
                if (wdTargetCue)
                {
                    lbl2 = liveStr(95);
                    const WdZoneState* wz = drillPracticeWdZone();
                    if (wz != NULL && wz->attempts > 0u && wz->lastOutcome != kWdZoneNone)
                    {
                        if (wz->lastOutcome == kWdZoneHit)
                        {
                            v2 = liveStr(96);
                            col2 = cbGood;
                        }
                        else if (wz->lastOutcome == kWdZoneShort)
                        {
                            v2 = liveStr(13);
                            col2 = cbBad;
                        }
                        else
                        {
                            v2 = liveStr(14);
                            col2 = cbBad;
                        }
                    }
                    else
                    {
                        v2 = liveStr(22);
                        col2 = kHudTextValue;
                    }
                }
            }
            else if (d == drills::kDrillLCancel)
            {
                // Fixed 21-cell L-Cancel bar (identical visual grammar to Lab Input Timing Bar:
                // ALWAYS 7 Early Red | 7 Green Window | seam 14 | 7 Late Red; P+ hitlag forgiveness
                // remains truthfully active via LA-Basic[90]).
                leftLbl = liveStr(8);
                rightLbl = liveStr(9);
                lbl0 = liveStr(11);
                lbl1 = liveStr(27);
                LcSpliceBarInfo lcInfo;
                const LcCoreState* lcState = slot >= 0 ? coreDrillLCancelState(slot) : NULL;
                if (st.alcNotice != 0u)
                {
                    gfx::Rgba cWin = ui::timingTerrainColor(ui::kTimingWindow, cbMode);
                    cellCount = 21;
                    for (int i = 0; i < 21; i++)
                    {
                        cells[i] = (i >= 7 && i <= 13) ? cWin : cbBad;
                    }
                    capStr = liveStr(5);
                    v0 = liveStr(5);
                    col0 = cbOkay;
                    lbl1 = NULL;
                    v1 = NULL;
                }
                else if (st.totalAtt > 0u && slot >= 0 && coreDrillFillLcSpliceBar(slot, false, cbMode, cells, fx, lcInfo))
                {
                    cellCount = 21;
                    ptrCell = static_cast<int>(lcInfo.pressCell);
                    snprintf(caption, sizeof(caption), "L-Cancel  %s", lcInfo.token);
                    capStr = caption;
                    snprintf(val0, sizeof(val0), "%s", lcInfo.token);
                    v0 = val0;
                    col0 = lcInfo.grade == 2u ? cbGood : (lcInfo.grade == 1u ? cbOkay : (lcInfo.grade == 3u ? 0xF4F4F4FFu : cbBad));
                    if (lcInfo.windowHitlagFrames > 0u)
                    {
                        snprintf(val1, sizeof(val1), "%uf (+%u HL)", static_cast<unsigned>(lcInfo.validWindowFrames),
                                 static_cast<unsigned>(lcInfo.windowHitlagFrames));
                        v1 = val1;
                        col1 = cbGood;
                    }
                    else if (lcInfo.hitlagFrames > 0u)
                    {
                        snprintf(val1, sizeof(val1), "7f (+%u Early)", static_cast<unsigned>(lcInfo.hitlagFrames));
                        v1 = val1;
                        col1 = cbOkay;
                    }
                    else
                    {
                        lbl1 = NULL;
                        v1 = NULL;
                    }
                }
                else
                {
                    // Clean 21-cell whiff bar before first aerial landing.
                    gfx::Rgba cWin = ui::timingTerrainColor(ui::kTimingWindow, cbMode);
                    cellCount = 21;
                    for (int i = 0; i < 21; i++)
                    {
                        cells[i] = (i >= 7 && i <= 13) ? cWin : cbBad;
                    }
                    bool sawAc = (lcState != NULL && lcState->stats.autoCanceled > 0u
                                  && lcState->last.outcome == kLcAutoCanceled);
                    capStr = sawAc ? liveStr(28) : liveStr(24);
                    v0 = sawAc ? liveStr(28) : liveStr(21);
                    if (sawAc)
                    {
                        col0 = cbOkay;
                    }
                    lbl1 = NULL;
                    v1 = NULL;
                }
            }
            else if (d == drills::kDrillPowershield)
            {
                // Unified 14-cell Powershield bar routed through state_colors.h (CVD-safe).
                gfx::Rgba cPsEarly = ui::gradeColor(ui::kGradeOkay, cbMode);
                gfx::Rgba cPsWin = ui::stateColor(ui::kStateColorGalint, cbMode);
                gfx::Rgba cPsLate = ui::timingTerrainColor(ui::kTimingEarlyLate, cbMode);
                for (int i = 0; i < 6; i++) cells[i] = cPsEarly;
                cells[6] = cPsWin;
                cells[7] = cPsWin;
                for (int i = 8; i < 14; i++) cells[i] = cPsLate;
                cellCount = 14;
                leftLbl = liveStr(8);
                rightLbl = liveStr(9);
                capStr = liveStr(31);
                lbl0 = liveStr(11);
                lbl1 = liveStr(32);
                const PsSlot* ps = slot >= 0 ? floatPsPowershieldSlot(slot) : NULL;
                if (st.totalAtt > 0u && ps != NULL && ps->stats.attempts > 0u)
                {
                    const PsResult& r = ps->last;
                    if (r.outcome == kPsPhysical || r.outcome == kPsReflect)
                    {
                        int wf = r.windowFrame < 1 ? 1 : (r.windowFrame > 3 ? 3 : r.windowFrame);
                        // wf=2/3 is earlier inside the PS window (next to Early -1f); wf=1 is latest (next to Late +1f).
                        ptrCell = (wf <= 1) ? 7 : 6;
                        snprintf(val0, sizeof(val0), "PS f%d", wf);
                        v0 = val0;
                        col0 = cbGood;
                        v1 = r.psDropUsed ? liveStr(33)
                                          : (r.outcome == kPsReflect ? liveStr(34)
                                                                     : (r.lightToHard ? liveStr(35) : liveStr(36)));
                    }
                    else if (r.outcome == kPsMissBuffered)
                    {
                        ptrCell = 5;
                        v0 = liveStr(37);
                        col0 = cbOkay;
                        v1 = liveStr(38);
                    }
                    else if (r.outcome == kPsMissEarly)
                    {
                        int off = r.offsetFrames < 0 ? -r.offsetFrames : r.offsetFrames;
                        ptrCell = 6 - (off < 1 ? 1 : off);
                        if (ptrCell < 0) ptrCell = 0;
                        snprintf(val0, sizeof(val0), "Early -%df", off);
                        v0 = val0;
                        col0 = cbOkay;
                        v1 = liveStr(39);
                    }
                    else
                    {
                        int off = r.offsetFrames < 1 ? 1 : r.offsetFrames;
                        ptrCell = 8 + (off - 1);
                        if (ptrCell >= cellCount) ptrCell = cellCount - 1;
                        snprintf(val0, sizeof(val0), "Late +%df", off);
                        v0 = val0;
                        col0 = cbBad;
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
                lbl0 = liveStr(46);
                lbl1 = liveStr(47);
                lbl2 = liveStr(12);
                const LedgeCoreState* lg = slot >= 0 ? coreDrillLedgeState(slot) : NULL;
                ui::LedgeHudInput lin;
                memset(&lin, 0, sizeof(lin));
                if (game::frozen() && lg != NULL && lg->phase != kLedgePhaseOff && lg->cellCount > 0u)
                {
                    lin.rawCells = lg->cells;
                    lin.rawCount = static_cast<int>(lg->cellCount);
                    lin.ledgeFrames = lg->waitFrames;
                    lin.noXlu = lg->hangXlu == 0 ? 1 : 0;
                    lin.grabCount = lg->grabCount;
                    lin.hasFastfall = (lg->failFlags & kLedgeFailFastfallDrop) != 0u ? 1 : 0;
                    lin.liveStep = lg->cellCount > ui::kLedgeHudCells ? static_cast<u8>(ui::kLedgeHudCells)
                                                                      : static_cast<u8>(lg->cellCount);
                    v0 = liveStr(22);
                    col0 = kHudTextValue;
                    snprintf(val1, sizeof(val1), "%df", static_cast<int>(lg->waitFrames));
                    v1 = val1;
                    v2 = liveStr(22);
                }
                else if (st.totalAtt > 0u && lg != NULL && lg->seq > 0u)
                {
                    const LedgeResult& r = lg->last;
                    bool ffDrop = (r.failFlags & kLedgeFailFastfallDrop) != 0u;
                    bool stickLock = (r.failFlags & kLedgeFailLateStickNeutral) != 0u;
                    bool twSuccess = (r.outcome == kLedgeOutcomeTourneyWinner && ledgeResultIsSuccess(r));
                    if (r.cellCount > 0u)
                    {
                        lin.rawCells = r.cells;
                        lin.rawCount = static_cast<int>(r.cellCount);
                        lin.galint = r.galint;
                        lin.ledgeFrames = r.cliffWaitFrames;
                        lin.noXlu = r.noXlu;
                        lin.grabCount = r.grabCount;
                        lin.hasFastfall = ffDrop ? 1 : 0;
                        if (r.outcome == kLedgeOutcomeSd)
                        {
                            lin.specialOutcome = ffDrop ? ui::kLedgeSpecialSdFastfall : ui::kLedgeSpecialSd;
                        }
                        else if (r.outcome == kLedgeOutcomeTourneyWinner && !twSuccess)
                        {
                            lin.specialOutcome = ui::kLedgeSpecialTourneyWinner;
                        }
                        else if (r.outcome == kLedgeOutcomeLandedNoDodge && r.galint <= 0)
                        {
                            lin.specialOutcome = ui::kLedgeSpecialLandedNoDodge;
                        }
                    }
                    if (r.outcome == kLedgeOutcomeSd)
                    {
                        v0 = ffDrop ? liveStr(48) : liveStr(49);
                        col0 = cbBad;
                    }
                    else if (r.outcome == kLedgeOutcomeTourneyWinner)
                    {
                        if (twSuccess)
                        {
                            snprintf(val0, sizeof(val0), "TW +%df", static_cast<int>(r.galint));
                            v0 = val0;
                            col0 = ui::ledgedashCellColor(ui::kLedgeTokGalint, cbMode);
                        }
                        else
                        {
                            v0 = liveStr(50);
                            col0 = cbBad;
                        }
                    }
                    else if (r.outcome == kLedgeOutcomeLandedNoDodge && r.galint <= 0)
                    {
                        v0 = liveStr(16);
                        col0 = cbBad;
                    }
                    else if (r.noXlu)
                    {
                        if (r.grabCount > 5)
                        {
                            snprintf(val0, sizeof(val0), "None (%u/5)", static_cast<unsigned>(r.grabCount));
                            v0 = val0;
                        }
                        else
                        {
                            v0 = liveStr(51);
                        }
                        col0 = cbBad;
                    }
                    else
                    {
                        snprintf(val0, sizeof(val0), r.galint > 0 ? "+%df" : "%df", static_cast<int>(r.galint));
                        v0 = val0;
                        col0 = r.galint > 0 ? ui::ledgedashCellColor(ui::kLedgeTokGalint, cbMode) : cbBad;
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
                    v0 = liveStr(21);
                    col0 = kHudTextValue;
                    v1 = liveStr(22);
                    v2 = liveStr(22);
                }
                ui::buildLedgeHudView(lin, ledgeView);
            }
            else if (d == drills::kDrillItemTraining)
            {
                lbl2 = NULL;
                v2 = NULL;
                const ItemHudView* iv = itemTrainingHudView();
                u8 focus = iv != NULL ? iv->focus : ui::pages::itemMenuState()->focus;
                if (focus == kItemFocusAgt || focus == kItemFocusGlideToss)
                {
                    // Unified monochrome-trough 4-cell Timing Strip (f1 Emerald, f2 Gold, f3 Amber, Miss Crimson).
                    cells[0] = cbGood;
                    cells[1] = cbOkay;
                    cells[2] = ui::remapGradeColor(0xFA961CFFu, cbMode);
                    cells[3] = cbBad;
                    cellCount = 4;
                    leftLbl = liveStr(8);
                    rightLbl = liveStr(9);
                    capStr = focus == kItemFocusAgt ? liveStr(67) : liveStr(68);
                    lbl0 = focus == kItemFocusAgt ? liveStr(59) : liveStr(61);
                    lbl1 = focus == kItemFocusAgt ? liveStr(60) : liveStr(62);
                    if (iv != NULL && iv->stats.lastGrade != kItemGradeNone)
                    {
                        if (iv->stats.lastGrade == kItemGradeMiss)
                        {
                            ptrCell = 3;
                            v0 = liveStr(29);
                            col0 = cbBad;
                        }
                        else
                        {
                            int tf = iv->stats.lastTiming < 1 ? 1 : (iv->stats.lastTiming > 3 ? 3 : static_cast<int>(iv->stats.lastTiming));
                            ptrCell = tf - 1;
                            snprintf(val0, sizeof(val0), "f%d", tf);
                            v0 = val0;
                            col0 = tf == 1 ? cbGood : (tf == 2 ? cbOkay : ui::remapGradeColor(0xFA961CFFu, cbMode));
                        }
                    }
                    else
                    {
                        v0 = liveStr(21);
                    }
                    u16 cur = iv != NULL ? (focus == kItemFocusAgt ? iv->stats.chain : iv->stats.streak) : 0u;
                    u16 best = iv != NULL ? (focus == kItemFocusAgt ? iv->stats.bestChain : iv->stats.bestStreak) : 0u;
                    snprintf(val1, sizeof(val1), "%u (Best %u)", static_cast<unsigned>(cur), static_cast<unsigned>(best));
                    v1 = val1;
                }
                else if (focus == kItemFocusPlatZDrop)
                {
                    lbl0 = liveStr(64);
                    lbl1 = liveStr(62);
                    if (iv != NULL && iv->stats.lastGrade != kItemGradeNone)
                    {
                        if (iv->stats.lastGrade == kItemGradeMiss)
                        {
                            v0 = liveStr(29);
                            col0 = cbBad;
                        }
                        else if (iv->stats.lastTiming > 0u)
                        {
                            snprintf(val0, sizeof(val0), "%uf", static_cast<unsigned>(iv->stats.lastTiming));
                            v0 = val0;
                            col0 = iv->stats.lastGrade == kItemGradeEmerald
                                       ? cbGood
                                       : (iv->stats.lastGrade == kItemGradeGold ? cbOkay : ui::remapGradeColor(0xFA961CFFu, cbMode));
                        }
                        else
                        {
                            v0 = liveStr(69);
                            col0 = cbGood;
                        }
                    }
                    else
                    {
                        v0 = liveStr(21);
                    }
                    u16 cur = iv != NULL ? iv->stats.streak : 0u;
                    u16 best = iv != NULL ? iv->stats.bestStreak : 0u;
                    snprintf(val1, sizeof(val1), "%u (Best %u)", static_cast<unsigned>(cur), static_cast<unsigned>(best));
                    v1 = val1;
                }
                else if (focus == kItemFocusZJuggle)
                {
                    lbl0 = liveStr(65);
                    lbl1 = liveStr(66);
                    u16 hits = iv != NULL ? iv->stats.chain : 0u;
                    u16 best = iv != NULL ? iv->stats.bestChain : 0u;
                    snprintf(val0, sizeof(val0), "%u Hits", static_cast<unsigned>(hits));
                    v0 = val0;
                    col0 = hits >= 2u ? cbGood : (hits == 1u ? cbOkay : kHudTextValue);
                    snprintf(val1, sizeof(val1), "%u Hits", static_cast<unsigned>(best));
                    v1 = val1;
                }
                else
                {
                    // Free Item Lab: open sky + quiet 2-row Panel B (Last Tech + Streak).
                    lbl0 = liveStr(63);
                    lbl1 = liveStr(62);
                    if (iv != NULL && iv->stats.lastGrade != kItemGradeNone)
                    {
                        u8 lt = iv->stats.lastTech;
                        u8 tm = iv->stats.lastTiming;
                        if (lt == kItemTechAgt)
                        {
                            snprintf(val0, sizeof(val0), "AGT f%u", static_cast<unsigned>(tm));
                        }
                        else if (lt == kItemTechGlideToss)
                        {
                            snprintf(val0, sizeof(val0), "Glide f%u", static_cast<unsigned>(tm));
                        }
                        else if (lt == kItemTechPlatZDrop)
                        {
                            snprintf(val0, sizeof(val0), "Z-Drop %uf", static_cast<unsigned>(tm));
                        }
                        else if (lt == kItemTechZJuggle)
                        {
                            snprintf(val0, sizeof(val0), "Juggle x%u", static_cast<unsigned>(tm));
                        }
                        else
                        {
                            snprintf(val0, sizeof(val0), "%s", liveStr(21));
                        }
                        v0 = val0;
                        col0 = iv->stats.lastGrade == kItemGradeEmerald
                                   ? cbGood
                                   : (iv->stats.lastGrade == kItemGradeGold
                                          ? cbOkay
                                          : (iv->stats.lastGrade == kItemGradeMiss ? cbBad : ui::remapGradeColor(0xFA961CFFu, cbMode)));
                    }
                    else
                    {
                        v0 = liveStr(21);
                    }
                    u16 cur = iv != NULL ? iv->stats.streak : 0u;
                    u16 best = iv != NULL ? iv->stats.bestStreak : 0u;
                    snprintf(val1, sizeof(val1), "%u (Best %u)", static_cast<unsigned>(cur), static_cast<unsigned>(best));
                    v1 = val1;
                }
            }
            else if (d == drills::kDrillFloatDjc)
            {
                const FloatDjcSlot* fd = slot >= 0 ? floatPsFloatDjcSlot(slot) : NULL;
                const ExtraFrameSnapshot* snap = extraFrameSnapshot();
                int curFt = (snap != NULL && slot >= 0 && snap->slots[slot].valid)
                                ? snap->slots[slot].ftKind
                                : (fd != NULL ? fd->lastFtKind : -1);
                const gfx::Rgba cbAmber = ui::remapGradeColor(0xFA961CFFu, cbMode);
                const gfx::Rgba cbLime = ui::timingWavedashColor(1, cbMode);
                cellCount = 10;
                lbl0 = liveStr(11); // "Timing"
                lbl1 = liveStr(70); // "Landing"
                lbl2 = liveStr(1);  // "Streak"
                {
                    u16 best = st.bestStreakFull > st.sessionBest ? st.bestStreakFull : st.sessionBest;
                    snprintf(val2, sizeof(val2), "%u (Best %u)", static_cast<unsigned>(st.streakFull),
                             static_cast<unsigned>(best));
                }
                v2 = val2;

                if (st.alcNotice)
                {
                    for (int i = 0; i < 10; i++) cells[i] = kHudCellEmpty;
                    capStr = drillMsgStr(31);
                    v0 = liveStr(6); // "Check Cast"
                    col0 = cbOkay;
                    v1 = liveStr(22); // "--"
                    col1 = kHudTextValue;
                }
                else
                {
                    const FloatDjcResult* fl = s_rt.latchedFdKind != 0u ? &s_rt.latchedFd : NULL;
                    bool showDjc = (s_rt.latchedFdKind == 2u);
                    bool showFc = (s_rt.latchedFdKind == 1u);

                    leftLbl = liveStr(81);  // "f1"
                    rightLbl = liveStr(82); // "f10"
                    fx.flankLabels = 1u;

                    if (showDjc)
                    {
                        // DJC 10-cell terrain: f1-f2 Emerald Instant | f3-f6 Gold/Amber Low Rising | f7-f10 Red Late.
                        for (int i = 0; i < 10; i++)
                        {
                            cells[i] = i <= 1 ? cbGood : (i <= 3 ? cbOkay : (i <= 5 ? cbAmber : cbBad));
                        }
                        int df = static_cast<int>(fl->djcFrame);
                        ptrCell = floatDjcTimingPointerCell(fl->djcFrame, cellCount);
                        snprintf(caption, sizeof(caption), "DJC  f%d", df);
                        capStr = caption;
                        snprintf(val0, sizeof(val0), "DJC f%d", df);
                        v0 = val0;
                        bool missLc = (fl->djcLandOutcome == kDjcLandLCancelMiss);
                        col0 = (missLc || df >= 7) ? cbBad : (df <= 2 ? cbGood : (df <= 4 ? cbOkay : cbAmber));
                        if (fl->djcLandOutcome == kDjcLandLCancelOk)
                        {
                            v1 = liveStr(24); // "L-Cancel"
                            col1 = cbGood;
                        }
                        else if (fl->djcLandOutcome == kDjcLandAutocancel)
                        {
                            v1 = liveStr(28); // "Autocancel"
                            col1 = cbGood;
                        }
                        else if (missLc)
                        {
                            v1 = liveStr(71); // "Missed LC"
                            col1 = cbBad;
                        }
                        else if (fl->djcLandOutcome == kDjcLandAirborneEnd)
                        {
                            v1 = liveStr(94); // "Airborne"
                            col1 = kHudTextValue;
                        }
                        else
                        {
                            v1 = liveStr(22); // "--"
                            col1 = kHudTextValue;
                        }
                    }
                    else if (showFc)
                    {
                        u8 fKind = s_rt.latchedFdTechKind;
                        const char* fcName = liveStr(fKind == kFcTechHover ? 76
                                                                           : (fKind == kFcTechDeadMansFloat ? 77 : 75));
                        if (fl->fcOutcome == kFcSuccess)
                        {
                            // Float/Hover/DMF 10-cell terrain: f1 Emerald | f2-f3 Lime/Gold | f4-f6 Amber | f7-f10 Red.
                            cells[0] = cbGood;
                            cells[1] = cbLime;
                            cells[2] = cbOkay;
                            for (int i = 3; i <= 5; i++) cells[i] = cbAmber;
                            for (int i = 6; i < 10; i++) cells[i] = cbBad;
                            if (fl->fcActFrame > 0)
                            {
                                int af = static_cast<int>(fl->fcActFrame);
                                ptrCell = floatDjcTimingPointerCell(fl->fcActFrame, cellCount);
                                snprintf(caption, sizeof(caption), "%s  Act f%d", fcName, af);
                                capStr = caption;
                                snprintf(val0, sizeof(val0), "Act f%d", af);
                                v0 = val0;
                                col0 = af == 1 ? cbGood
                                               : (af == 2 ? cbLime : (af == 3 ? cbOkay : (af <= 6 ? cbAmber : cbBad)));
                            }
                            else
                            {
                                capStr = fcName;
                                v0 = liveStr(93); // "Clean"
                                col0 = cbGood;
                            }
                            v1 = liveStr(fKind == kFcTechHover ? 73 : (fKind == kFcTechDeadMansFloat ? 74 : 72));
                            col1 = cbGood;
                        }
                        else
                        {
                            leftLbl = NULL;
                            rightLbl = NULL;
                            fx.flankLabels = 0u;
                            for (int i = 0; i < 10; i++) cells[i] = cbBad;
                            if (fl->fcOutcome == kFcMissLCancel)
                            {
                                capStr = liveStr(79); // "Missed L-Cancel"
                                v0 = liveStr(22);     // "--"
                                col0 = kHudTextValue;
                                v1 = liveStr(71);     // "Missed LC"
                                col1 = cbBad;
                            }
                            else
                            {
                                capStr = liveStr(78); // "Dropped Float"
                                v0 = liveStr(55);     // "Dropped"
                                col0 = cbBad;
                                if (fl->fcLandingLCancelled)
                                {
                                    v1 = liveStr(24); // "L-Cancel"
                                    col1 = cbOkay;
                                }
                                else
                                {
                                    v1 = liveStr(71); // "Missed LC"
                                    col1 = cbBad;
                                }
                            }
                        }
                    }
                    else
                    {
                        if (isFloatCapable(curFt))
                        {
                            cells[0] = cbGood;
                            cells[1] = cbLime;
                            cells[2] = cbOkay;
                            for (int i = 3; i <= 5; i++) cells[i] = cbAmber;
                            for (int i = 6; i < 10; i++) cells[i] = cbBad;
                            capStr = liveStr(curFt == kDrillFtMewtwo ? 76
                                                                     : (curFt == kDrillFtGanondorf ? 77 : 75));
                        }
                        else
                        {
                            for (int i = 0; i < 10; i++)
                            {
                                cells[i] = i <= 1 ? cbGood : (i <= 3 ? cbOkay : (i <= 5 ? cbAmber : cbBad));
                            }
                            capStr = liveStr(80); // "DJC"
                        }
                        v0 = liveStr(21); // "Ready"
                        col0 = kHudTextValue;
                        v1 = liveStr(22); // "--"
                        col1 = kHudTextValue;
                    }
                }
            }
            else if (d == drills::kDrillFootstool)
            {
                // Clean Open Sky (no top bar) + 3-row Panel B (Footstool / Follow-Up / Locks).
                const FootstoolAgtState* fa = slot >= 0 ? pplusTechFootstoolAgt(slot) : NULL;
                lbl0 = liveStr(83); // "Footstool"
                lbl1 = liveStr(84); // "Follow-Up"
                u32 locks = fa != NULL ? fa->lockCount : 0u;
                lbl2 = liveStr(85); // "Locks"
                snprintf(val2, sizeof(val2), "%u (Streak %u)", static_cast<unsigned>(locks),
                         static_cast<unsigned>(st.streakFull));
                v2 = val2;
                if (st.totalAtt > 0u && fa != NULL && fa->lastFootstool.outcome != kFootstoolNone)
                {
                    const FootstoolResult& r = fa->lastFootstool;
                    if (r.outcome == kFootstoolFailTauntLockout)
                    {
                        snprintf(val0, sizeof(val0), "Lockout (-%df)",
                                 footstoolLockoutRemaining(r.tauntLockoutFrames));
                        v0 = val0;
                        col0 = cbBad;
                        v1 = liveStr(22); // "--"
                        col1 = kHudTextValue;
                    }
                    else
                    {
                        bool air = (r.outcome == kFootstoolAirborne);
                        bool sh = (r.shortHop != 0);
                        v0 = liveStr(air ? (sh ? 88 : 89) : (sh ? 86 : 87));
                        col0 = sh ? cbGood : cbOkay;
                        if (r.footstoolLockHit != 0)
                        {
                            if (r.lockElapsedFrames > 0)
                            {
                                snprintf(val1, sizeof(val1), "Locked! (%df)", static_cast<int>(r.lockElapsedFrames));
                                v1 = val1;
                            }
                            else
                            {
                                v1 = liveStr(90); // "Locked!"
                            }
                            col1 = cbMode == main::kColorblindOff ? kHudGold : cbGood;
                        }
                        else if (r.victimMissedTech != 0)
                        {
                            v1 = liveStr(91); // "Missed Tech"
                            col1 = cbOkay;
                        }
                        else if (r.victimTeched != 0)
                        {
                            v1 = liveStr(92); // "Teched"
                            col1 = cbBad;
                        }
                        else
                        {
                            v1 = liveStr(22); // "--"
                            col1 = kHudTextValue;
                        }
                    }
                }
                else
                {
                    v0 = liveStr(21); // "Ready"
                    col0 = kHudTextValue;
                    v1 = liveStr(22); // "--"
                    col1 = kHudTextValue;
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
            if (ptrCell >= 0)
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

            const bool ledgeNoLedges = (d == drills::kDrillLedgedash) && !stageHasAnyLedge();
            const bool ledgeBarOff = (d == drills::kDrillLedgedash
                                      && (main::settings().general.ledgeHud == 0 || ledgeNoLedges));
            const bool itemBarOff = (d == drills::kDrillItemTraining
                                     && ui::pages::itemMenuState()->focus != kItemFocusAgt
                                     && ui::pages::itemMenuState()->focus != kItemFocusGlideToss);
            const bool footstoolBarOff = (d == drills::kDrillFootstool);
            const bool ledgePlateOff = ledgeBarOff
                                       || (d == drills::kDrillLedgedash && main::settings().general.ledgePanel == 0);
            if (ledgeNoLedges)
            {
                drawOutlinedCapCenter(320.0f, 36.0f, "No ledges on this stage", ui::gradeColor(ui::kGradeOkay, cbMode),
                                      ui::style::kTypeBody, ui::style::w(440.0f), hudAlpha);
            }
            if (!ledgeBarOff && !itemBarOff && !footstoolBarOff)
            {
                if (d == drills::kDrillLedgedash)
                {
                    ui::drawLedgedashBar31(ledgeView, wide, hudAlpha, cbMode);
                }
                else
                {
                    drawTimingBar(cells, cellCount, ptrCell, NULL, 0, capStr, wide, leftLbl, rightLbl, &fx, hudAlpha);
                }
            }

            // Zone 2: Panel B Right-Margin Quiet Translucent Stat Plate (shrink cleanly to active rows).
            if (!ledgePlateOff)
            {
                StatPlateRow rows[3];
                int rc = 0;
                if (lbl0 != NULL && v0 != NULL)
                {
                    rows[rc].label = lbl0; rows[rc].value = v0; rows[rc].valueColor = ui::remapGradeColor(col0, cbMode);
                    rc++;
                }
                if (lbl1 != NULL && v1 != NULL)
                {
                    rows[rc].label = lbl1; rows[rc].value = v1; rows[rc].valueColor = ui::remapGradeColor(col1, cbMode);
                    rc++;
                }
                if (lbl2 != NULL && v2 != NULL)
                {
                    rows[rc].label = lbl2; rows[rc].value = v2; rows[rc].valueColor = ui::remapGradeColor(col2, cbMode);
                    rc++;
                }
                if (rc > 0)
                {
                    drawStatPlate(rows, rc, hudViewerColumnBottom(wide), wide, hudAlpha);
                }
            }

            if (s_rt.shortcutHintTimer > 0 && alphaOverride < 0.0f)
            {
                if (st.totalAtt > 0 || lab::menuOpen())
                {
                    s_rt.shortcutHintTimer = 0;
                }
                else
                {
                    bool hidePlaceCpu = main::settings().controls.dpadDown != main::kDownPlaceCpu
                                        || ((d == drills::kDrillLCancel || d == drills::kDrillFloatDjc)
                                            && activeTargetMode(d, drillPracticeConfig()) == kTargetOff);
                    drawShortcutHint(shortcutHintLabel(d, 0, 0, hidePlaceCpu), s_rt.shortcutHintTimer, wide);
                    if (!game::frozen())
                    {
                        s_rt.shortcutHintTimer--;
                    }
                }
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
                if (s_rtPtr != NULL) s_rtPtr->pendingRestartWarp = 0u;
                return;
            }
            game::FighterRef refs[game::kMaxFighters];
            int n = game::listFighters(refs, game::kMaxFighters);
            game::FighterRef hmnRef, cpuRef;
            bool haveHmn = false, haveCpu = false;
            findHmnAndCpu(refs, n, hmnRef, cpuRef, haveHmn, haveCpu);
            if (!haveHmn)
            {
                return;
            }
            const bool resetCpu =
                haveCpu
                && (activeDrill == drills::kDrillFootstool
                    || (activeDrill == drills::kDrillItemTraining && ui::pages::itemMenuState()->dummyMode != 0u));
            game::FighterState hfs, cfs;
            if (!game::readState(hmnRef, hfs) || hfs.status == game::kStatusDead || hfs.status == game::kStatusStandby
                || (resetCpu && (!game::readState(cpuRef, cfs) || cfs.status == game::kStatusDead
                                 || cfs.status == game::kStatusStandby)))
            {
                if (s_rtPtr != NULL) s_rtPtr->pendingRestartWarp = 1u;
                return;
            }
            if (s_rtPtr != NULL) s_rtPtr->pendingRestartWarp = 0u;

            StageGeometry geom;
            float sx = 0.0f;
            float sy = 0.0f;
            if (liveGeometry(geom, true, false) && geom.floor.valid)
            {
                sx = 0.5f * (geom.floor.leftX + geom.floor.rightX);
                sy = geom.floor.centerY;
            }
            float hitY = sy;
            if (rayCheckGround(sx, sy + 12.0f, 40.0f, hitY, false))
            {
                sy = hitY;
            }
            float hmnX = resetCpu ? (sx - 10.0f) : sx;
            if (geom.floor.valid)
            {
                hmnX = math::clampf(hmnX, geom.floor.leftX + 10.0f, geom.floor.rightX - 10.0f);
            }
            warpGroundClean(hmnRef, hmnX, sy, i2f(main::settings().general.playerPercent), 1.0f, true);
            if (resetCpu)
            {
                float cpuX = sx + 10.0f;
                if (geom.floor.valid)
                {
                    cpuX = math::clampf(cpuX, geom.floor.leftX + 10.0f, geom.floor.rightX - 10.0f);
                }
                float cpuY = sy;
                if (rayCheckGround(cpuX, sy + 12.0f, 40.0f, hitY, false))
                {
                    cpuY = hitY;
                }
                placeCpuStanding(cpuRef, cpuX, cpuY, -1.0f, true);
            }
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

        void syncItemTrainingRuntime(bool active)
        {
            if (!active)
            {
                ItemTrainingConfig off;
                memset(&off, 0, sizeof(off));
                itemTrainingSetConfig(off);
                drillPracticeSetExternalStandby(false);
                return;
            }
            ui::pages::ItemMenuState* im = ui::pages::itemMenuState();
            if (im->focus >= kItemFocusCount) im->focus = 0u;
            if (im->itemChoice >= kItemChoiceCount) im->itemChoice = 0u;
            if (im->refillMode >= kRefillModeCount) im->refillMode = 0u;
            if (im->dummyMode >= 4u) im->dummyMode = 0u;

            ItemTrainingConfig cfg;
            cfg.enabled = 1u;
            cfg.focus = im->focus;
            cfg.itemChoice = im->itemChoice;
            cfg.refillMode = im->refillMode;
            u8& fuse = ui::menuScratch()[ui::kItemFuseScratchOffset];
            if (fuse >= kItemFuseModeCount) fuse = 0u;
            cfg.itemFuse = fuse;
            itemTrainingSetConfig(cfg);

            main::Settings& s = main::settings();
            if (im->dummyMode == 0u)
            {
                drillPracticeSetExternalStandby(true);
                s.comboTrainer.enabled = 0u;
                s.comboTrainer.fixPosition = 0u;
            }
            else
            {
                drillPracticeSetExternalStandby(false);
                s.cpu.options.control = cpu::kControlLab;
                if (im->dummyMode == 2u)
                {
                    s.cpu.options.behavior = cpu::kBehaviorShield;
                    s.cpu.options.tdi = cpu::kTdiNone;
                    s.cpu.options.tech = cpu::kTechNone;
                    s.comboTrainer.enabled = 0u;
                    s.comboTrainer.fixPosition = 0u;
                }
                else if (im->dummyMode == 3u)
                {
                    s.cpu.options.behavior = cpu::kBehaviorStand;
                    s.cpu.options.tdi = cpu::kTdiNone;
                    s.cpu.options.tech = cpu::kTechNone;
                    s.cpu.options.recovery = cpu::kRecoveryPPlusAi;
                    s.comboTrainer.enabled = 1u;
                    s.comboTrainer.fixPosition = 1u;
                    s.comboTrainer.postHitstunEscape = main::kComboEscapeDodge;
                    s.comboTrainer.resetDelay = main::kComboDelay30;
                    s.comboTrainer.resetTarget = main::kComboResetBoth;
                }
                else
                {
                    s.cpu.options.behavior = cpu::kBehaviorStand;
                    s.cpu.options.tdi = cpu::kTdiNone;
                    s.cpu.options.tech = cpu::kTechNone;
                    s.cpu.options.recovery = cpu::kRecoveryPPlusAi;
                    s.comboTrainer.enabled = 0u;
                    s.comboTrainer.fixPosition = 0u;
                }
            }
            curatedMenuSyncDynamic();
        }

        void resetDrillRunRuntime(Runtime& s_rt, bool warpHuman)
        {
            coreDrillEnginesRepReset();
            floatPsResetTransient();
            pplusTechReset();
            drillPracticeReset();
            if (s_rt.st.activeDrill == drills::kDrillItemTraining)
            {
                itemTrainingReset();
                itemTrainingRequestRefill();
            }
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
            if (s_rt.st.activeDrill == drills::kDrillFootstool)
            {
                main::extraOlimarAction(main::kOlimarApplyStartLineup, 0u, 0u);
            }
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
            ui::menuScratch()[ui::kLedgeStartScratchOffset] = defCfg.ledgeStartMode;
            drillPracticeApplyMenu();
            curatedIsolationResetLayer2(s);
            if (cur == drills::kDrillLedgedash)
            {
                s.general.ledgeHud = 1;
                s.general.ledgeMaxFrames = 50;
                s.general.ledgeGalint = 1;
                s.general.ledgePanel = 1;
            }
            if (cur == drills::kDrillWavedash)
            {
                s.osdPresets.flags &= static_cast<u8>(~main::kOsdFlagWdNoShGrace);
            }
            if (cur == drills::kDrillFootstool)
            {
                s.cpu.options.control = cpu::kControlLab;
                s.cpu.options.behavior = cpu::kBehaviorStand;
                s.cpu.options.tech = cpu::kTechNone;
                s.cpu.options.recovery = cpu::kRecoveryPPlusAi;
                curatedClearFighterMechOverrides(s);
            }
            if (cur == drills::kDrillItemTraining)
            {
                memset(ui::pages::itemMenuState(), 0, sizeof(ui::pages::ItemMenuState));
                ui::menuScratch()[ui::kItemFuseScratchOffset] = 0u;
                syncItemTrainingRuntime(true);
            }
            s.general.gameSpeed = 0;
            s.general.frameAdvance = 0;
            main::extraStageOptionsChanged();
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

        void syncDrillCuratedMenu(u8 drillId)
        {
            u8 cm = curatedModeForDrill(drillId);
            if (cm != kCurModeNone)
            {
                fighterSwapSetCastFilter(drillId == drills::kDrillFloatDjc ? floatDjcCastFilter : NULL);
                u32 allow = curatedMenuIsolationAllow(cm, true);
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
                    && (drillId == drills::kDrillLCancel || drillId == drills::kDrillFloatDjc
                        || drillId == drills::kDrillPowershield || drillId == drills::kDrillFootstool
                        || drillId == drills::kDrillItemTraining))
                {
                    main::settings().cpu.options.control = cpu::kControlLab;
                }
                savestate::setModeBlocked(true);
                bool newly = curatedMenuInstall(cm, &kDrillCuratedCbs);
                if (newly && isoOk && drillId == drills::kDrillLedgedash)
                {
                    main::settings().general.ledgeHud = 1;
                }
                if (newly && isoOk && drillId == drills::kDrillFootstool)
                {
                    main::settings().cpu.options.behavior = cpu::kBehaviorStand;
                    main::settings().cpu.options.tech = cpu::kTechNone;
                    main::settings().cpu.options.recovery = cpu::kRecoveryPPlusAi;
                }
                if (drillId == drills::kDrillItemTraining)
                {
                    if (newly)
                    {
                        memset(ui::pages::itemMenuState(), 0, sizeof(ui::pages::ItemMenuState));
                ui::menuScratch()[ui::kItemFuseScratchOffset] = 0u;
                    }
                    syncItemTrainingRuntime(true);
                }
                else
                {
                    syncItemTrainingRuntime(false);
                }
                curatedMenuSyncDynamic();
                if (newly)
                {
                    lab::resetMenuState();
                }
                lab::frameAdvanceChanged();
            }
            else if ((curatedMenuActiveMode() >= kCurModeLedgedash && curatedMenuActiveMode() <= kCurModePowershield)
                     || curatedMenuActiveMode() == kCurModeFootstool
                     || curatedMenuActiveMode() == kCurModeItemTraining)
            {
                syncItemTrainingRuntime(false);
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
            pm->mode = 0u;
            if (id)
            {
                syncDrillCuratedMenu(id);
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
        memset(&s_rtBuf, 0, sizeof(s_rtBuf));
        s_rtPtr = &s_rtBuf;
        if (s_rtPtr == NULL)
        {
            return;
        }
        Runtime& s_rt = *s_rtPtr;
        s_rt.fresh = 1;
        s_rt.sess = drills::sessionIn(main::services().settings());
        if (s_rt.sess != NULL && s_rt.sess->drill == 0xFFu)
        {
            s_rt.sess->drill = drills::kDrillNone;
        }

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
        breakTargetsSetActive(kBttOff);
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
        if (wasActive && !bttMenuInstalled() && ui::pages::scenarioMenuState()->preset == ui::pages::kPresetOff)
        {
            syncDrillCuratedMenu(static_cast<u8>(drills::kDrillNone));
            savestate::setModeBlocked(false);
        }
        syncDebug();
        s_rtPtr = NULL;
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
        u8 d = st.activeDrill;
        if (!isValidSkillDrill(d))
        {
            s_rt.pendingRestartWarp = 0u;
            syncDebug();
            return;
        }
        if (s_rt.pendingRestartWarp != 0u)
        {
            warpDrillHumanClean(d);
        }
        int gmKind = drills::liveHumanGmKind();
        if (s_rt.sess != NULL && s_rt.sess->resetBestsPending != 0u && st.sessionBest > 0u
            && drills::getPerCharBest(s_rt.sess, drills::drillBestSlot(d), gmKind) == 0u)
        {
            st.sessionBest = 0u;
            st.newBest = 0u;
        }
        if (d == drills::kDrillItemTraining)
        {
            const ItemHudView* iv = itemTrainingHudView();
            if (iv != NULL)
            {
                u8 seq = iv->lastEventSeq;
                if (s_rt.synced && seq != static_cast<u8>(st.prev[0]))
                {
                    st.totalAtt = iv->attempts;
                    if (!game::frozen())
                    {
                        const main::ControlSettings& cs = main::settings().controls;
                        if (iv->stats.lastGrade == kItemGradeEmerald || iv->stats.lastGrade == kItemGradeGold)
                        {
                            s_rt.hitFlashTimer = 5u;
                            game::playDrillSuccessCue(cs.drillSuccessSound);
                        }
                        else if (iv->stats.lastGrade == kItemGradeMiss)
                        {
                            game::playDrillMissCue(cs.drillMissSound);
                        }
                    }
                    u16 cand = iv->stats.bestChain > iv->stats.bestStreak ? iv->stats.bestChain : iv->stats.bestStreak;
                    if (cand > st.sessionBest)
                    {
                        st.sessionBest = cand;
                        st.newBest = 1u;
                        saveBest = true;
                    }
                }
                st.prev[0] = seq;
                s_rt.synced = 1;
            }
            if (saveBest && s_rt.sess)
            {
                drills::recordPerCharBest(s_rt.sess, drills::drillBestSlot(d), gmKind, st.sessionBest);
            }
            syncDebug();
            return;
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
                feed.wdNoShortHopGrace = main::wdShortHopGraceEnabled(main::settings()) ? 0u : 1u;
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
            case drills::kDrillFloatDjc:
                feed.fd = floatPsFloatDjcSlot(slot);
                if (ftKind >= 0)
                {
                    feed.ineligibleFighter = !isFloatCapable(ftKind) && !isDjcCapable(ftKind);
                }
                break;
            case drills::kDrillPowershield:
                feed.ps = floatPsPowershieldSlot(slot);
                break;
            case drills::kDrillFootstool:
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
            u16 prevAtt = st.totalAtt;
            if (drillHudPoll(st, feed, sync) && !sync)
            {
                saveBest = true;
                if (!game::frozen() && st.totalAtt != prevAtt)
                {
                    if (st.lastGrade == kDrillGradeGood || st.lastGrade == kDrillGradePerfect)
                    {
                        s_rt.hitFlashTimer = 5u;
                    }
                    const main::ControlSettings& cs = main::settings().controls;
                    bool isMiss = (st.lastGrade == kDrillGradeMiss
                                   || (st.lastGrade == kDrillGradeWarn && st.alcNotice == 0));
                    bool repPass = (st.lastGrade == kDrillGradePerfect || st.lastGrade == kDrillGradeGood);
                    if (d == drills::kDrillWavedash)
                    {
                        if (feed.wdZoneActive != 0u)
                        {
                            if (feed.wdZoneOutcome == kWdZoneHit)
                            {
                                autoFadeNotifyRep(true);
                                if (autoFadeCurrentFlags().playCue) game::playWavedashZoneHitCue();
                            }
                            else if (feed.wdZoneOutcome == kWdZoneShort || feed.wdZoneOutcome == kWdZoneOvershoot
                                     || isMiss)
                            {
                                autoFadeNotifyRep(false);
                                if (autoFadeCurrentFlags().playCue) game::playDrillMissCue(cs.drillMissSound);
                            }
                        }
                        else if (st.lastGrade == kDrillGradePerfect)
                        {
                            autoFadeNotifyRep(true);
                            if (autoFadeCurrentFlags().playCue) game::playDrillSuccessCue(cs.drillSuccessSound);
                        }
                        else if (isMiss)
                        {
                            autoFadeNotifyRep(false);
                            if (autoFadeCurrentFlags().playCue) game::playDrillMissCue(cs.drillMissSound);
                        }
                        else if (repPass)
                        {
                            autoFadeNotifyRep(true);
                        }
                    }
                    else if (repPass)
                    {
                        autoFadeNotifyRep(true);
                        if (autoFadeCurrentFlags().playCue) game::playDrillSuccessCue(cs.drillSuccessSound);
                    }
                    else if (isMiss)
                    {
                        autoFadeNotifyRep(false);
                        if (autoFadeCurrentFlags().playCue) game::playDrillMissCue(cs.drillMissSound);
                    }
                }
            }
            if (d == drills::kDrillFloatDjc)
            {
                if (s_rt.latchedFdFtKind < 0 && ftKind >= 0)
                {
                    s_rt.latchedFdFtKind = ftKind;
                }
                if (st.totalAtt == 0u || (ftKind >= 0 && ftKind != s_rt.latchedFdFtKind))
                {
                    s_rt.latchedFdKind = 0u;
                    s_rt.latchedFdTechKind = 0u;
                    s_rt.latchedFdFtKind = ftKind;
                    memset(&s_rt.latchedFd, 0, sizeof(s_rt.latchedFd));
                }
                if (feed.fd != NULL && st.totalAtt > 0u)
                {
                    const FloatDjcResult& fl = feed.fd->last;
                    if (st.totalAtt != prevAtt)
                    {
                        bool djcReady = (fl.djcEventFrame > 0 && fl.djcFrame > 0
                                         && fl.djcLandOutcome != kDjcLandPending);
                        bool fcReady = (fl.fcEventFrame > 0 && fl.fcOutcome != kFcNone);
                        if (djcReady && (!fcReady || fl.djcEventFrame > fl.fcEventFrame))
                        {
                            s_rt.latchedFd = fl;
                            s_rt.latchedFdKind = 2u;
                        }
                        else if (fcReady)
                        {
                            s_rt.latchedFd = fl;
                            s_rt.latchedFdKind = 1u;
                            s_rt.latchedFdTechKind = floatTechKindFor(*feed.fd);
                        }
                    }
                    else if (s_rt.latchedFdKind == 1u && fl.fcOutcome == kFcSuccess
                             && fl.fcEventFrame == s_rt.latchedFd.fcEventFrame
                             && fl.fcActFrame != s_rt.latchedFd.fcActFrame)
                    {
                        s_rt.latchedFd.fcActFrame = fl.fcActFrame;
                    }
                }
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
#if defined(TM_MODULE_EXTRA_DRILLS)
            bool tc = false;
#else
            bool tc = scenarioPresetsWantsTopBand(game::matchState());
#endif
            const main::GeneralSettings& gen = main::settings().general;
            bool ledgeDrillHudOff = active && st.activeDrill == drills::kDrillLedgedash && gen.ledgeHud == 0;
            bool footstoolOpenSky = active && st.activeDrill == drills::kDrillFootstool;
            bool itemOpenSky = active && st.activeDrill == drills::kDrillItemTraining
                               && ui::pages::itemMenuState()->focus != kItemFocusAgt
                               && ui::pages::itemMenuState()->focus != kItemFocusGlideToss;
            bool topHud = active || tc;
            if (phase == 2u && topHud)
            {
                if (ledgeDrillHudOff || footstoolOpenSky || itemOpenSky)
                {
                    ui::layout::setLabBand(ui::layout::none());
                }
                else
                {
                    bool wide = gfx::widescreen();
                    ui::layout::Box b = ui::layout::drillHudBox(wide);
                    if (active && st.activeDrill == drills::kDrillLedgedash)
                    {
                        b = ui::layout::drillLedgedashBand(ui::kLedgeHudCells, wide, hudTrainingSidebarShown());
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
                                    && st.activeDrill <= drills::kDrillPowershield)
                                || (active && st.activeDrill == drills::kDrillItemTraining);
            return (topHud ? 1u : 0u) | (claimsDpadLR ? 4u : 0u)
                   | (wdZone ? 8u : 0u) | (drillPracticeClaimsDpadDown() ? 16u : 0u)
                   | (drillPracticeCpuInStandby() ? 32u : 0u) | (dupSup ? 64u : 0u);
        }
        if (phase == iface::kPadsSystem)
        {
            game::MatchState m = game::matchState();
            bool liveMatch = m.running && m.training && !m.paused && !lab::menuOpen();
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
                if (liveMatch && st.activeDrill == drills::kDrillItemTraining
                    && (pr & game::kPadDUp) != 0 && (held & (game::kPadDDown | game::kPadR)) == 0)
                {
                    bool allowMinus = !lab::minusBoundToFrameAdvance(m);
                    u32 modBit = game::hotkeyModifierBit(ct);
                    if (game::dpadModifierReady(ct, held, allowMinus) && modBit != 0u && (held & modBit) != 0u)
                    {
                        ui::pages::ItemMenuState* im = ui::pages::itemMenuState();
                        im->focus = static_cast<u8>((im->focus + 1u) % kItemFocusCount);
                        if (im->focus == kItemFocusZJuggle)
                        {
                            im->dummyMode = 3u;
                        }
                        syncItemTrainingRuntime(true);
                        s_rt.releaseMask[i] |= game::kPadDUp;
                        ui::menuSound(game::kSoundMove);
                        syncDebug();
                    }
                }
                else if (liveMatch && st.activeDrill == drills::kDrillItemTraining
                         && drillDpadCleanEdge(pr, held, game::kPadDRight, game::kPadDpadAll))
                {
                    bool allowMinus = !lab::minusBoundToFrameAdvance(m);
                    if (!game::bareDpadBlockedByModifier(ct, held) && game::dpadModifierReady(ct, held, allowMinus))
                    {
                        itemTrainingRequestRefill();
                        s_rt.releaseMask[i] |= game::kPadDRight;
                        ui::menuSound(game::kSoundMove);
                    }
                }
                else if (liveMatch && isValidSkillDrill(st.activeDrill)
                         && st.activeDrill != drills::kDrillLedgedash
                         && drillDpadCleanEdge(pr, held, game::kPadDLeft, game::kPadDpadAll))
                {
                    bool allowMinus = !lab::minusBoundToFrameAdvance(m);
                    u32 modBit = game::hotkeyModifierBit(ct);
                    bool wantReset = false;
                    if (st.activeDrill == drills::kDrillFootstool || st.activeDrill == drills::kDrillItemTraining)
                    {
                        // Footstool & Item Training require L+D-Left for full reset.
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
        }

        drillPracticeOnPad(phase, pads);
        for (int i = 0; i < kPorts; i++)
        {
            u32 mask = s_rt.releaseMask[i];
            if (mask)
            {
                game::clearPadBits(pads[i], mask);
            }
        }
        return 0u;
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
            if (s_rt.hudExitFade > 0u && isValidSkillDrill(s_rt.exitSnap.activeDrill))
            {
                float a = ui::style::easeOutCubic(i2f(s_rt.hudExitFade) * (1.0f / 9.0f));
                drawLiveHud(s_rt.exitSnap, a);
                if (!game::frozen())
                {
                    s_rt.hudExitFade--;
                    if (s_rt.hudExitFade == 0u)
                    {
                        s_rt.exitSnap.activeDrill = 0u;
                    }
                }
            }
            return;
        }
        drawLiveHud(s_rt.st);
#if TM_TEST_TELEMETRY
        s_rt.debug.drawCalls++;
#endif
    }

    u8 drillHudActiveId()
    {
        return s_rtPtr != NULL ? s_rtPtr->st.activeDrill : static_cast<u8>(drills::kDrillNone);
    }

    void drillHudDisable()
    {
        breakTargetsSetActive(kBttOff);
        ui::menuScratch()[ui::kLedgeDismissScratchOffset]++;
        if (s_rtPtr == NULL)
        {
            return;
        }
        Runtime& s_rt = *s_rtPtr;
        bool wasDrillActive = isValidSkillDrill(s_rt.st.activeDrill);
        DrillHudState prev = s_rt.st;
        resetMotionState(s_rt, true);
        if (wasDrillActive && !game::frozen())
        {
            s_rt.exitSnap = prev;
            s_rt.hudExitFade = 9u;
        }
        drillHudInit(s_rt.st, static_cast<u8>(drills::kDrillNone), 0u);
        drillPracticeSetActiveDrill(kPracticeDrillNone);
        ui::pages::PracticeMenuState* pm = ui::pages::practiceMenuState();
        pm->activeDrill = static_cast<u8>(drills::kDrillNone);
        pm->mode = 0u;
        if (wasDrillActive)
        {
            syncDrillCuratedMenu(static_cast<u8>(drills::kDrillNone));
            savestate::setModeBlocked(false);
        }
        syncDebug();
    }

    void drillHudSyncItemConfig()
    {
        if (s_rtPtr != NULL && s_rtPtr->st.activeDrill == drills::kDrillItemTraining)
        {
            syncItemTrainingRuntime(true);
        }
    }

    void drillHudPrepareSwap()
    {
        if (s_rtPtr == NULL || !isValidSkillDrill(s_rtPtr->st.activeDrill))
        {
            return;
        }
        Runtime& s_rt = *s_rtPtr;
        if (s_rt.st.activeDrill == drills::kDrillItemTraining)
        {
            itemTrainingReset();
        }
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
        u16 newBest = drills::getPerCharBest(s_rt.sess, drills::drillBestSlot(d), drills::liveHumanGmKind());
        drillHudInit(s_rt.st, d, newBest);
        resetDrillRunRuntime(s_rt, false);
        syncDebug();
    }
}
}
