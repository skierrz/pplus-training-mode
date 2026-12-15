#include "extra/input_timing_bar.h"

#include <cstdio>
#include <so/ground/so_ground_module_impl.h>
#include <so/so_module_accesser.h>
#include <string.h>

#include "extra/auto_fade.h"
#ifdef TM_MODULE_EXTRA_CHAR
#include "extra/char_training.h"
#endif
#include "extra/combo_lab.h"
#include "extra/drill_core_engines.h"
#include "extra/drill_frame_snapshot.h"
#include "extra/drill_hud.h"
#include "extra/drill_practice_driver.h"
#include "extra/frame_data.h"
#include "extra/hud_draw.h"
#include "extra/net_alloc.h"
#include "extra/scenario_presets.h"
#include "main/display/display.h"
#include "main/game/body.h"
#include "main/game/fighters.h"
#include "main/game/freeze.h"
#include "main/game/motion.h"
#include "main/game/tracker.h"
#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/settings.h"
#include "main/ui/hud_layout.h"
#include "main/ui/osd.h"
#include "main/ui/state_colors.h"
#include "main/ui/style.h"
#include "shared/game/mem.h"
#include "shared/math_util.h"
#include "shared/log.h"
#include "shared/telemetry.h"

namespace tm {
namespace extra {
#if TM_TEST_TELEMETRY
    enum {
        kTimingBarDebugMagic = 0x544D544Du, // "TMTM"
        kTimingBarDebugVersion = 1
    };

    struct TimingBarDebugSlot {
        u8 active;        // TimingBarPhase (0 hidden, 1 active, 2 hold)
        u8 kind;          // TimingBarKind (0 None, 1 LCancel, 2 Wavedash, 3 ActOut)
        u8 outcome;       // TimingBarOutcome (last outcome: 1 hit, 2 early, 3 late, 4 miss)
        u8 holdFrames;    // remaining hold frames
        s16 lastDelta;    // last outcome delta frames
        s16 actInFrames;  // latest framesUntilActionable reading
        float ratio;      // current bar fill ratio [0..1]
        float worldX;     // last rendered world X
        float worldY;     // last rendered world Y
        u32 eventCount;   // cumulative outcomes recorded
        u32 lCancelHits;
        u32 wavedashHits;
        u32 actOutFlashes;
        u32 drawCount;    // total frames rendered for this slot
    };

    struct TimingBarDebugBlock {
        u32 magic;   // kTimingBarDebugMagic ("TMTM")
        u32 version; // kTimingBarDebugVersion
        u32 frame;   // tracker frame
        u8 mode;     // main::settings().osd.timingBar
        u8 pad[3];
        TimingBarDebugSlot slots[game::kMaxFighters];
    };
#endif

    struct TimingBarNet {
        TimingSlotState slots[game::kMaxFighters];
        u32 prevButtons[game::kMaxFighters];
        u8 hasPrevButtons[game::kMaxFighters];
        float glidePos[game::kMaxFighters][4];
        u8 glideCount[game::kMaxFighters];
        u8 glideKind[game::kMaxFighters];
        u8 lastMode;
#if TM_TEST_TELEMETRY
        TimingBarDebugBlock debug;
#endif
    };

    static TimingBarNet* s_net = NULL;
    static TimingBarNet s_netBuf;

#if TM_TEST_TELEMETRY
    static void syncDebugSlot(TimingBarNet& net, int p, s16 actIn)
    {
        const TimingSlotState& st = net.slots[p];
        TimingBarDebugSlot& d = net.debug.slots[p];
        d.active = st.view.phase;
        d.kind = st.view.phase != kTbPhaseHidden ? st.view.kind : st.lastKind;
        d.outcome = st.lastOutcome;
        d.holdFrames = st.holdFrames;
        d.lastDelta = st.lastDelta;
        d.actInFrames = actIn;
        d.ratio = st.view.ratio;
        d.eventCount = st.eventCount;
        d.lCancelHits = st.lCancelHits;
        d.wavedashHits = st.wavedashHits;
        d.actOutFlashes = st.actOutFlashes;
    }
#else
    static inline void syncDebugSlot(TimingBarNet&, int, s16) {}
#endif

    void inputTimingBarReset()
    {
        TimingBarNet* const net = s_net;
        if (net == NULL)
        {
            return;
        }
        for (int i = 0; i < game::kMaxFighters; i++)
        {
            tbResetSlot(net->slots[i]);
            net->prevButtons[i] = 0u;
            net->hasPrevButtons[i] = 0u;
            net->glideCount[i] = 0u;
            net->glideKind[i] = 0u;
        }
#if TM_TEST_TELEMETRY
        memset(&net->debug, 0, sizeof(net->debug));
        net->debug.magic = kTimingBarDebugMagic;
        net->debug.version = kTimingBarDebugVersion;
#endif
    }

    void inputTimingBarAttach()
    {
        memset(&s_netBuf, 0, sizeof(s_netBuf));
        TimingBarNet* const net = &s_netBuf;
        s_net = net;
        if (net == NULL)
        {
            return;
        }
        inputTimingBarReset();
#if TM_TEST_TELEMETRY
        TM_LOG("timing_meter: debug block at %08x\n", &net->debug);
#endif
    }

    void inputTimingBarDetach()
    {
        inputTimingBarReset();
        s_net = NULL;
    }

    void inputTimingBarFrame()
    {
        TimingBarNet* net = s_net;
        const ExtraFrameSnapshot* snap = extraFrameSnapshot();
        if (net == NULL || snap == NULL)
        {
            return;
        }
        u8 mode = main::settings().osd.timingBar;
        s32 f = snap->frame;
#if TM_TEST_TELEMETRY
        net->debug.frame = static_cast<u32>(f >= 0 ? f : 0);
        net->debug.mode = mode;
#endif

        if (mode != net->lastMode)
        {
            inputTimingBarReset();
            net->lastMode = mode;
        }
        if (mode == main::kTimingBarOff)
        {
            for (int i = 0; i < game::kMaxFighters; i++)
            {
                net->slots[i].view.phase = kTbPhaseHidden;
#if TM_TEST_TELEMETRY
                net->debug.slots[i].active = kTbPhaseHidden;
#endif
            }
            return;
        }

        const bool cpuStandby = drillPracticeCpuInStandby();
        for (int i = 0; i < game::kMaxTracked; i++)
        {
            const ExtraSlotSnap& ss = snap->slots[i];
            if (!ss.valid || !ss.hasBody || ss.tracked->partner || (cpuStandby && ss.tracked->cpu))
            {
                continue;
            }
            const game::Tracked* t = ss.tracked;
            int p = t->playerNo;
            if (p < 0 || p >= game::kMaxFighters)
            {
                continue;
            }
            if (ss.identityChanged)
            {
                tbResetSlot(net->slots[p]);
                net->hasPrevButtons[p] = 0u;
                net->glideCount[p] = 0u;
            }

            TimingStepInput in;
            memset(&in, 0, sizeof(in));
            in.frame = f;
            in.status = t->cur.status;
            in.prevStatus = t->prev.status;
            in.hitlag = t->cur.hitlag;
            in.hitstun = t->cur.hitstun;
            in.posY = ss.body.y;
            int how = main::kActNone;
            in.actIn = static_cast<s16>(framesUntilActionable(t->fighter, &how));
            if (in.status == game::kStatusJumpSquat)
            {
                game::MotionInfo mi;
                if (game::readMotion(t->fighter, mi))
                {
                    int jsLen = game::motionFrameCount(mi);
                    if (jsLen >= 2 && jsLen <= 12)
                    {
                        in.jumpSquatLen = static_cast<s16>(jsLen);
                    }
                }
            }
            in.lCancelCounter = ss.body.lCancel;
            in.autoLCancel = coreDrillAutoLCancelActive() ? 1u : 0u;
            const u32 btns = ss.body.buttons;
            const u32 trig = ss.body.triggerButtons;
            const bool guardEdge = ((btns & game::kButtonGuard) != 0u
                                    && ((net->hasPrevButtons[p] != 0u
                                         && (net->prevButtons[p] & game::kButtonGuard) == 0u)
                                        || (trig & game::kButtonGuard) != 0u));
            net->prevButtons[p] = btns;
            net->hasPrevButtons[p] = 1u;
            in.guardEdge = guardEdge ? 1u : 0u;
            in.wdNoShortHopGrace = main::wdShortHopGraceEnabled(main::settings()) ? 0u : 1u;
            in.mode = mode;
            int evCount = t->eventCount < kTbMaxEvents ? static_cast<int>(t->eventCount) : kTbMaxEvents;
            in.eventCount = static_cast<u8>(evCount);
            for (int k = 0; k < evCount; k++)
            {
                in.events[k].status = t->events[k].status;
                in.events[k].prev = t->events[k].prev;
                in.events[k].lCancel = t->events[k].lCancel;
                in.events[k].flags = t->events[k].flags;
            }

            u32 prevEvCnt = net->slots[p].eventCount;
            tbStepSlot(net->slots[p], in);
            if (!t->cpu && net->slots[p].eventCount != prevEvCnt)
            {
                autoFadeNotifyRep(net->slots[p].lastOutcome == kTbOutcomeHit);
            }
            syncDebugSlot(*net, p, in.actIn);
        }
    }

    // Rock-steady 2D screen-space discrete frame-cell timing strip backed by
    // unified hud_draw::drawTimingBar (zero 3D ECB jitter, zero moving white needle,
    // zero missed L-Cancel empty-box bug).
    void inputTimingBarDraw(const game::MatchState& match)
    {
        (void)match;
    }

    void inputTimingBarDraw2d(const game::MatchState& match)
    {
        TimingBarNet* net = s_net;
        u8 mode = main::settings().osd.timingBar;
#if defined(TM_MODULE_EXTRA_DRILLS) || !defined(TM_MODULE_EXTRA2)
        const bool topHudActive = (drillHudHook(0, NULL) & 1u) != 0u;
#elif defined(TM_MODULE_EXTRA_SCEN)
        const bool topHudActive = scenarioPresetsWantsTopBand(match);
#elif defined(TM_MODULE_EXTRA_CHAR)
        const bool topHudActive = (charTrainingHook(0, NULL) & 1u) != 0u;
#elif defined(TM_MODULE_EXTRA_LAB)
        const bool topHudActive = false; // Warm-Up Playlist banner steps below Input Timing Bar (lab_aids.cpp)
#else
        const bool topHudActive = false;
#endif
        if (net == NULL || !match.running || match.paused || mode == main::kTimingBarOff
            || gfx::lineHeight(0.5f) <= 0.0f || topHudActive || !autoFadeCurrentFlags().showTimingBar)
        {
            return;
        }

        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        const bool cpuStandby = drillPracticeCpuInStandby();
        int chosenP = -1;
        for (int i = 0; i < n; i++)
        {
            if (cpuStandby && refs[i].cpu) continue;
            int p = refs[i].playerNo;
            if (p >= 0 && p < game::kMaxFighters && net->slots[p].view.phase != kTbPhaseHidden)
            {
                chosenP = p;
                if (!refs[i].cpu) break;
            }
        }
        if (chosenP < 0) return;

        const TimingSlotState& st = net->slots[chosenP];
        const TimingBarView& v = st.view;
        const bool isHold = (v.phase == kTbPhaseHold);
        const bool hitFlashOn = (v.holdLeft > (st.holdMax > kTbHitFlashFrames ? st.holdMax - kTbHitFlashFrames : 0u));
        float alpha = isHold ? tbHoldAlpha(v.holdLeft, st.holdMax, game::frozen()) : 1.0f;
        if (alpha <= 0.02f) return;

        const u8 cbMode = ui::activeColorblindMode();
        const gfx::Rgba cRed = ui::timingTerrainColor(ui::kTimingEarlyLate, cbMode);
        const gfx::Rgba cGrn = ui::timingTerrainColor(ui::kTimingWindow, cbMode);

        gfx::Rgba cells[21];
        int count = 21;
        int ptr = -1;
        char cap[36];
        const char* leftLbl = NULL;
        const char* rightLbl = NULL;
        TimingBarFx fx;
        memset(&fx, 0, sizeof(fx));
        fx.pointerPos = -1.0f;
        fx.flashCell = fx.tickStartCell = fx.tickEndCell = -1;
        // Step cleanly below Brawl's native match timer when HUD is visible in General Lab.
        fx.yOffset = display::hudShown() ? 46.0f : 0.0f;

        float targets[4];
        int targetCount = 0;

        if (v.kind == kTbKindLCancel)
        {
            // Fixed 21-cell L-Cancel bar (7 Early Red | 7 Green Window | 7 Late Red).
            leftLbl = "Early";
            rightLbl = "Late";
            if (!isHold)
            {
                return;
            }
            LcSpliceBarInfo lcInfo;
            if (coreDrillFillLcSpliceBar(chosenP, true, cbMode, cells, fx, lcInfo)
                && lcInfo.doneFrame >= st.lcLandFrame - 12 && lcInfo.doneFrame <= st.lcLandFrame + 12)
            {
                count = 21;
                if (lcInfo.pressCell >= 0)
                {
                    targets[targetCount++] = i2f(lcInfo.pressCell);
                    if (lcInfo.grade == 2u && hitFlashOn)
                    {
                        fx.flashCell = static_cast<int>(lcInfo.pressCell);
                        fx.flashAlpha = 0.35f;
                    }
                }
                snprintf(cap, sizeof(cap), "L-Cancel  %s", lcInfo.token);
            }
            else
            {
                // Fallback strictly uses non-hitlag LA-Basic[90] math (never wall-clock press-land delta).
                count = 21;
                for (int i = 0; i < 21; i++)
                {
                    cells[i] = (i >= 7 && i <= 13) ? cGrn : cRed;
                }
                if (v.outcome == kTbOutcomeHit)
                {
                    int pf = st.holdDelta < 1 ? 1 : (st.holdDelta > 7 ? 7 : static_cast<int>(st.holdDelta));
                    int hitCell = 14 - pf;
                    targets[targetCount++] = i2f(hitCell);
                    if (hitFlashOn) { fx.flashCell = hitCell; fx.flashAlpha = 0.35f; }
                    snprintf(cap, sizeof(cap), "L-Cancel  f%d/7", pf);
                }
                else if (v.outcome == kTbOutcomeEarly)
                {
                    int ef = st.holdDelta < 0 ? static_cast<int>(-st.holdDelta) : 1;
                    int ec = ef >= 7 ? 0 : (7 - ef);
                    targets[targetCount++] = i2f(ec);
                    snprintf(cap, sizeof(cap), "L-Cancel  -%df", ef);
                }
                else if (st.lcHoldLate > 0)
                {
                    int lf = static_cast<int>(st.lcHoldLate);
                    int lc = lf >= 7 ? 20 : (14 + lf - 1);
                    targets[targetCount++] = i2f(lc);
                    snprintf(cap, sizeof(cap), "L-Cancel  +%df", lf);
                }
                else
                {
                    strcpy(cap, "L-Cancel  MISS");
                }
            }
        }
        else if (v.kind == kTbKindWavedash)
        {
            // Fixed 15-cell Wavedash bar: 7 Early Red | 8 Mint -> Gold -> Crimson Late.
            count = 15;
            leftLbl = "Early";
            rightLbl = "Late";
            for (int i = 0; i < 7; i++) cells[i] = cRed;
            for (int i = 0; i < 8; i++)
            {
                cells[7 + i] = ui::timingWavedashColor(i, cbMode);
            }
            if (!isHold)
            {
                return;
            }
            for (int pi = 0; pi < static_cast<int>(st.wdHoldPressCount) && targetCount < 4; pi++)
            {
                targets[targetCount++] = i2f(tbWavedashPointerCell(st, pi));
            }
            int d = st.holdDelta < 1 ? 1 : static_cast<int>(st.holdDelta);
            int hitCell = (6 + d) > 14 ? 14 : (6 + d);
            if (targetCount == 0) targets[targetCount++] = i2f(hitCell);
            if (v.outcome == kTbOutcomeHit && hitFlashOn)
            {
                fx.flashCell = hitCell;
                fx.flashAlpha = 0.35f;
            }
            if (d == 1 && v.outcome == kTbOutcomeHit)
            {
                strcpy(cap, "Wavedash  f1");
            }
            else
            {
                snprintf(cap, sizeof(cap), "Wavedash  +%df", d - 1);
            }
        }
        else
        {
            return;
        }

        // Smooth pointer glide (alpha 0.30, 0.02-cell snap via shared chase60) + multi-press arrow stacking.
        if (targetCount > 0)
        {
            bool resetGlide = (net->glideKind[chosenP] != v.kind || net->glideCount[chosenP] == 0u);
            for (int ti = 0; ti < targetCount; ti++)
            {
                float tgt = targets[ti];
                float cur = (resetGlide || ti >= static_cast<int>(net->glideCount[chosenP]))
                                ? tgt
                                : net->glidePos[chosenP][ti];
                net->glidePos[chosenP][ti] = ui::style::chase60(cur * 12.5f, tgt * 12.5f, 0.30f) * 0.08f;
            }
            net->glideCount[chosenP] = static_cast<u8>(targetCount);
            net->glideKind[chosenP] = v.kind;
            fx.pointerPos = net->glidePos[chosenP][0];
            for (int ti = 1; ti < targetCount && fx.extraPtrCount < 3u; ti++)
            {
                u8 stack = (targets[ti] == targets[ti - 1]) ? 1u : 0u;
                fx.extraPtrPos[fx.extraPtrCount] = net->glidePos[chosenP][ti];
                fx.extraPtrStack[fx.extraPtrCount] = stack;
                fx.extraPtrCount++;
            }
        }

        drawTimingBar(cells, count, ptr, NULL, 0, cap, gfx::widescreen(), leftLbl, rightLbl, &fx, alpha);
#if TM_TEST_TELEMETRY
        net->debug.slots[chosenP].worldX = 320.0f;
        net->debug.slots[chosenP].worldY = ui::layout::kBarTop + fx.yOffset;
        net->debug.slots[chosenP].drawCount++;
#endif
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static gfx::Rgba fadeTimingRgba(gfx::Rgba c, float a)
    {
        return ui::style::scaleAlpha(c, a);
    }

    static void drawTimingPtrTri(float px, float tipY, float baseY, float halfBase, float outPad, float alpha)
    {
        gfx::fillTri(px, tipY - 0.5f, px - halfBase - outPad, baseY + 1.0f, px + halfBase + outPad,
                     baseY + 1.0f, fadeTimingRgba(ui::style::kHudOutlineHeavy, alpha));
        gfx::fillTri(px, tipY, px - halfBase, baseY, px + halfBase, baseY, fadeTimingRgba(0xFFFFFFFFu, alpha));
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    ui::layout::Box drawTimingBar(const gfx::Rgba* cells, int count, int pointerCell, const TimingLegendItem* legend,
                                  int legendCount, const char* caption, bool wide, const char* leftLabel,
                                  const char* rightLabel, const TimingBarFx* fx, float alpha)
    {
        using namespace ui::layout;
        float xs = xsOf(wide);
        int n = count > 0 ? count : 1;
        bool sidebar = hudTrainingSidebarShown();
        Box bar = frameBarBox(n, wide, sidebar);
        bool flank = (fx != NULL && fx->flankLabels != 0u);
        bool hasFlank = flank
                        && ((leftLabel != NULL && leftLabel[0] != '\0')
                            || (rightLabel != NULL && rightLabel[0] != '\0'));
        float flankSc = ui::style::scaleForCap(ui::style::kTypeMicro);
        float flw = (hasFlank && leftLabel != NULL && leftLabel[0] != '\0') ? gfx::textWidth(leftLabel, flankSc) : 0.0f;
        float frw = (hasFlank && rightLabel != NULL && rightLabel[0] != '\0') ? gfx::textWidth(rightLabel, flankSc) : 0.0f;
        float flGap = 5.0f * xs;
        float outX0 = flw > 0.0f ? (bar.x0 - flGap - flw) : bar.x0;
        float outX1 = frw > 0.0f ? (bar.x1 + flGap + frw) : bar.x1;
        float yOff = fx != NULL ? fx->yOffset : 0.0f;
        bar.y0 += yOff;
        bar.y1 += yOff;
        alpha *= osd::fighterOcclusionAlpha(outX0, kKeyY + yOff, outX1, bar.y1 + 11.0f);
        float bw = bar.x1 - bar.x0;
        float bh = bar.y1 - bar.y0;
        float barCx = (bar.x0 + bar.x1) * 0.5f;
        float maxRight = sidebar ? (trainingSidebarRoom(wide).x0 - kStepGap)
                                 : (kViewerRight - kViewerWidth * xs - kStepGap);

        float capSize = kKeyCap;
        float sc = ui::style::scaleForCap(capSize);
        float ty = ui::style::textYForCap(kKeyLabelTop + yOff, sc);
        bool has3Zone = !flank
                        && ((leftLabel != NULL && leftLabel[0] != '\0')
                            || (rightLabel != NULL && rightLabel[0] != '\0'));
        (void)legend;
        (void)legendCount;

        float hdrSx = sc;
        float hdrRatio = 1.0f;
        float lw = 0.0f, cw = 0.0f, rw = 0.0f;
        float drawTotalW = bw;
        float pillX0 = bar.x0;
        float pillX1 = bar.x1;
        bool hasHeader = false;

        if (has3Zone)
        {
            hasHeader = true;
            lw = (leftLabel != NULL && leftLabel[0] != '\0') ? gfx::textWidth(leftLabel, sc) : 0.0f;
            cw = (caption != NULL && caption[0] != '\0') ? gfx::textWidth(caption, sc) : 0.0f;
            rw = (rightLabel != NULL && rightLabel[0] != '\0') ? gfx::textWidth(rightLabel, sc) : 0.0f;
            float padX = 6.0f * xs;
            float minGap = 14.0f * xs;
            float sideMax = lw > rw ? lw : rw;
            float need = cw + (lw > 0.0f ? (sideMax + minGap) : 0.0f) + (rw > 0.0f ? (sideMax + minGap) : 0.0f);
            float hdrSpan = bw;
            if (need + 2.0f * padX > hdrSpan)
            {
                hdrSpan = need + 2.0f * padX;
            }
            float avail = maxRight - kSafeMarginX;
            if (hdrSpan > avail)
            {
                hdrSpan = avail;
            }
            pillX0 = barCx - hdrSpan * 0.5f;
            pillX1 = barCx + hdrSpan * 0.5f;
            if (pillX1 > maxRight)
            {
                pillX0 -= (pillX1 - maxRight);
                pillX1 = maxRight;
            }
            if (pillX0 < kSafeMarginX)
            {
                pillX0 = kSafeMarginX;
            }
            float innerW = (pillX1 - pillX0) - 2.0f * padX;
            hdrSx = (need > innerW && need > 0.0f) ? (sc * innerW / need) : sc;
            hdrRatio = sc > 0.0f ? (hdrSx / sc) : 1.0f;
        }
        else if (caption != NULL && caption[0] != '\0')
        {
            hasHeader = true;
            cw = gfx::textWidth(caption, sc);
            float padX = 8.0f * xs;
            float maxCapW = bw + 80.0f * xs;
            if (maxCapW > maxRight - kSafeMarginX - 2.0f * padX)
            {
                maxCapW = maxRight - kSafeMarginX - 2.0f * padX;
            }
            hdrSx = (cw > maxCapW && cw > 0.0f) ? (sc * maxCapW / cw) : sc;
            drawTotalW = cw > maxCapW ? maxCapW : cw;
        }

        float innerPadX = 2.0f * xs;
        float gap = kCellGap * xs;
        float cellW = (bw - 2.0f * innerPadX - i2f(n - 1) * gap) / i2f(n);
        if (cellW < 3.0f * xs)
        {
            gap = 1.0f * xs;
            cellW = (bw - 2.0f * innerPadX - i2f(n - 1) * gap) / i2f(n);
            if (cellW < 1.2f)
            {
                cellW = 1.2f;
            }
        }
        float cellTop = bar.y0 + 2.0f;
        float cellH = bh - 4.0f;

        bool drawPtr = false;
        float ptrIdx = -1.0f;
        if (fx != NULL && fx->pointerPos >= 0.0f)
        {
            ptrIdx = fx->pointerPos;
            if (ptrIdx > i2f(n - 1)) ptrIdx = i2f(n - 1);
            drawPtr = true;
        }
        else if (pointerCell >= 0 && pointerCell < n)
        {
            ptrIdx = i2f(pointerCell);
            drawPtr = true;
        }
        float ptrPx = 0.0f;
        if (drawPtr)
        {
            float halfBase = 4.4f * xs;
            float outPad = 1.4f * xs;
            ptrPx = bar.x0 + innerPadX + ptrIdx * (cellW + gap) + cellW * 0.5f;
            if (ptrPx - halfBase - outPad < bar.x0)
            {
                ptrPx = bar.x0 + halfBase + outPad;
            }
            if (ptrPx + halfBase + outPad > bar.x1)
            {
                ptrPx = bar.x1 - halfBase - outPad;
            }
            ptrPx = i2f(f2i(ptrPx + 0.5f));
        }

        bool hasTicks = fx != NULL && fx->tickStartLabel != NULL && fx->tickEndLabel != NULL
                        && fx->tickStartCell >= 0 && fx->tickEndCell >= fx->tickStartCell && fx->tickEndCell < n;
        float tickSc = ui::style::scaleForCap(ui::style::kTypeMicro);
        float tick0X = 0.0f, tick1X = 0.0f, tick0W = 0.0f, tick1W = 0.0f;
        float tickEdge0 = 0.0f, tickEdge1 = 0.0f;
        if (hasTicks)
        {
            tick0W = gfx::textWidth(fx->tickStartLabel, tickSc);
            tick1W = gfx::textWidth(fx->tickEndLabel, tickSc);
            tickEdge0 = bar.x0 + innerPadX + i2f(fx->tickStartCell) * (cellW + gap);
            tickEdge1 = bar.x0 + innerPadX + i2f(fx->tickEndCell) * (cellW + gap) + cellW;
            tick0X = tickEdge0;
            tick1X = tickEdge1 - tick1W;
            if (drawPtr && ptrPx >= tick0X - 5.0f * xs && ptrPx <= tick0X + tick0W + 5.0f * xs)
            {
                tick0X = tickEdge0 - tick0W - 3.0f * xs;
            }
            if (drawPtr && ptrPx >= tick1X - 5.0f * xs && ptrPx <= tick1X + tick1W + 5.0f * xs)
            {
                tick1X = tickEdge1 + 3.0f * xs;
            }
            float minTickX = bar.x0 + 3.0f * xs;
            float maxTickX = bar.x1 - 3.0f * xs;
            if (tick0X < minTickX) tick0X = minTickX;
            if (tick0X + tick0W > maxTickX) tick0X = maxTickX - tick0W;
            if (tick1X < minTickX) tick1X = minTickX;
            if (tick1X + tick1W > maxTickX) tick1X = maxTickX - tick1W;
            tick0X = i2f(f2i(tick0X + 0.5f));
            tick1X = i2f(f2i(tick1X + 0.5f));
        }

        // Pure borderless smoked 0x080808A8u trough (matching Ledgedash HUD).
        gfx::fillRect(bar.x0, bar.y0, bw, bh, fadeTimingRgba(kHudTroughBg, alpha));
        for (int k = 0; k < n; k++)
        {
            gfx::Rgba rawCol = (cells != NULL && k < count) ? cells[k] : kHudCellEmpty;
            bool isEmpty = (cells == NULL || k >= count
                            || (rawCol & 0xFFFFFF00u) == (kHudCellEmpty & 0xFFFFFF00u));
            gfx::Rgba col = fadeTimingRgba(isEmpty ? rawCol : (rawCol | 0xFFu), alpha);
            float cx = bar.x0 + innerPadX + i2f(k) * (cellW + gap);
            gfx::fillRect(cx, cellTop, cellW, cellH, col);
            if (fx != NULL && fx->flashCell == k && fx->flashAlpha > 0.01f)
            {
                u32 fa = static_cast<u32>(math::clampFloatToS32(fx->flashAlpha * 185.0f * alpha, 0, 220));
                gfx::fillRect(cx, cellTop, cellW, cellH, 0xFFF29A00u | fa);
            }
        }

        const float subBarBot = bar.y1;

        if (hasTicks)
        {
            gfx::Rgba tickCol = fadeTimingRgba(ui::timingTerrainColor(ui::kTimingWindow, ui::activeColorblindMode()), alpha);
            gfx::fillRect(tickEdge0, bar.y1 - 2.0f, 2.0f * xs, 3.0f, tickCol);
            gfx::fillRect(tickEdge1 - 2.0f * xs, bar.y1 - 2.0f, 2.0f * xs, 3.0f, tickCol);
        }

        if (drawPtr)
        {
            float halfBase = 4.2f * xs;
            float outPad = 1.4f * xs;
            float tipY = subBarBot + 1.5f;
            float baseY = subBarBot + 7.2f;
            drawTimingPtrTri(ptrPx, tipY, baseY, halfBase, outPad, alpha);
            if (fx != NULL && fx->extraPtrCount > 0u)
            {
                int ec = fx->extraPtrCount > 3u ? 3 : static_cast<int>(fx->extraPtrCount);
                for (int e = 0; e < ec; e++)
                {
                    float eIdx = math::clampf(fx->extraPtrPos[e], 0.0f, i2f(n - 1));
                    float ex = bar.x0 + innerPadX + eIdx * (cellW + gap) + cellW * 0.5f;
                    if (ex - halfBase - outPad < bar.x0) ex = bar.x0 + halfBase + outPad;
                    if (ex + halfBase + outPad > bar.x1) ex = bar.x1 - halfBase - outPad;
                    ex = i2f(f2i(ex + 0.5f));
                    float stOff = i2f(fx->extraPtrStack[e]) * 6.5f;
                    drawTimingPtrTri(ex, tipY + stOff, baseY + stOff, halfBase, outPad, alpha);
                }
            }
        }

        if (has3Zone)
        {
            float padX = 6.0f * xs;
            if (lw > 0.0f)
            {
                drawOutlinedText(pillX0 + padX, ty, leftLabel, kHudTextPrimary, hdrSx, sc, alpha);
            }
            if (cw > 0.0f)
            {
                drawOutlinedText(barCx - cw * hdrRatio * 0.5f, ty, caption, kHudTextPrimary, hdrSx, sc, alpha);
            }
            if (rw > 0.0f)
            {
                drawOutlinedText(pillX1 - padX - rw * hdrRatio, ty, rightLabel, kHudTextPrimary, hdrSx, sc, alpha);
            }
        }
        else if (hasHeader)
        {
            drawOutlinedText(barCx - drawTotalW * 0.5f, ty, caption, kHudTextPrimary, hdrSx, sc, alpha);
        }

        if (hasFlank)
        {
            float flTy = ui::style::textYForCap(bar.y0 + (bh - ui::style::kTypeMicro) * 0.5f, flankSc);
            if (flw > 0.0f)
            {
                drawOutlinedText(ui::style::snapPx(bar.x0 - flGap - flw), flTy, leftLabel, kHudTextLabel, flankSc,
                                 flankSc, alpha);
            }
            if (frw > 0.0f)
            {
                drawOutlinedText(ui::style::snapPx(bar.x1 + flGap), flTy, rightLabel, kHudTextLabel, flankSc, flankSc,
                                 alpha);
            }
        }

        if (hasTicks)
        {
            float tickCapY = bar.y1 + 2.0f;
            float tickTy = ui::style::textYForCap(tickCapY, tickSc);
            drawOutlinedText(tick0X, tickTy, fx->tickStartLabel, kHudTextPrimary, tickSc, tickSc, alpha);
            drawOutlinedText(tick1X, tickTy, fx->tickEndLabel, kHudTextPrimary, tickSc, tickSc, alpha);
        }

        Box out = {outX0, kKeyY + yOff, outX1, hasTicks ? (bar.y1 + 11.0f) : (bar.y1 + 9.0f)};
        return out;
    }
}
}
