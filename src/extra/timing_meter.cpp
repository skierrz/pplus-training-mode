#include "extra/timing_meter.h"

#include <cstdio>
#include <so/ground/so_ground_module_impl.h>
#include <so/so_module_accesser.h>
#include <string.h>

#include "extra/combo_trainer.h"
#include "extra/drill_core_engines.h"
#include "extra/drill_frame_snapshot.h"
#include "extra/drill_hud.h"
#include "extra/drill_practice_driver.h"
#include "extra/frame_data.h"
#include "extra/hud_draw.h"
#include "extra/net_alloc.h"
#include "main/display/display.h"
#include "main/game/body.h"
#include "main/game/fighters.h"
#include "main/game/motion.h"
#include "main/game/tracker.h"
#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/settings.h"
#include "main/ui/hud_layout.h"
#include "main/ui/state_colors.h"
#include "main/ui/style.h"
#include "shared/game/mem.h"
#include "shared/log.h"
#include "shared/telemetry.h"

namespace tm {
namespace extra {
#if TM_TEST_TELEMETRY
    enum {
        kTimingMeterDebugMagic = 0x544D544Du, // "TMTM"
        kTimingMeterDebugVersion = 1
    };

    struct TimingMeterDebugSlot {
        u8 active;        // TimingMeterPhase (0 hidden, 1 active, 2 hold)
        u8 kind;          // TimingMeterKind (0 None, 1 LCancel, 2 Wavedash, 3 ActOut)
        u8 outcome;       // TimingMeterOutcome (last outcome: 1 hit, 2 early, 3 late, 4 miss)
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

    struct TimingMeterDebugBlock {
        u32 magic;   // kTimingMeterDebugMagic ("TMTM")
        u32 version; // kTimingMeterDebugVersion
        u32 frame;   // tracker frame
        u8 mode;     // main::settings().osd.timingMeter
        u8 pad[3];
        TimingMeterDebugSlot slots[game::kMaxFighters];
    };
#endif

    struct TimingMeterNet {
        TimingSlotState slots[game::kMaxFighters];
        u32 prevButtons[game::kMaxFighters];
        u8 hasPrevButtons[game::kMaxFighters];
        float glidePos[game::kMaxFighters][4];
        u8 glideCount[game::kMaxFighters];
        u8 glideKind[game::kMaxFighters];
#if TM_TEST_TELEMETRY
        TimingMeterDebugBlock debug;
#endif
    };

    static TimingMeterNet* s_net = NULL;

#if TM_TEST_TELEMETRY
    static void syncDebugSlot(TimingMeterNet& net, int p, s16 actIn)
    {
        const TimingSlotState& st = net.slots[p];
        TimingMeterDebugSlot& d = net.debug.slots[p];
        d.active = st.view.phase;
        d.kind = st.view.phase != kTmPhaseHidden ? st.view.kind : st.lastKind;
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
    static inline void syncDebugSlot(TimingMeterNet&, int, s16) {}
#endif

    void timingMeterReset()
    {
        TimingMeterNet* const net = s_net;
        if (net == NULL)
        {
            return;
        }
        for (int i = 0; i < game::kMaxFighters; i++)
        {
            tmResetSlot(net->slots[i]);
            net->prevButtons[i] = 0u;
            net->hasPrevButtons[i] = 0u;
            net->glideCount[i] = 0u;
            net->glideKind[i] = 0u;
        }
#if TM_TEST_TELEMETRY
        memset(&net->debug, 0, sizeof(net->debug));
        net->debug.magic = kTimingMeterDebugMagic;
        net->debug.version = kTimingMeterDebugVersion;
#endif
    }

    void timingMeterAttach()
    {
        freeNetPtr(s_net);
        TimingMeterNet* const net = allocNetArray<TimingMeterNet>(1);
        s_net = net;
        if (net == NULL)
        {
            return;
        }
        timingMeterReset();
#if TM_TEST_TELEMETRY
        TM_LOG("timing_meter: debug block at %08x\n", &net->debug);
#endif
    }

    void timingMeterDetach()
    {
        timingMeterReset();
        freeNetPtr(s_net);
    }

    void timingMeterFrame()
    {
        TimingMeterNet* net = s_net;
        const ExtraFrameSnapshot* snap = extraFrameSnapshot();
        if (net == NULL || snap == NULL)
        {
            return;
        }
        u8 mode = main::settings().osd.timingMeter;
        s32 f = snap->frame;
#if TM_TEST_TELEMETRY
        net->debug.frame = static_cast<u32>(f >= 0 ? f : 0);
        net->debug.mode = mode;
#endif

        if (mode == main::kTimingMeterOff)
        {
            for (int i = 0; i < game::kMaxFighters; i++)
            {
                net->slots[i].view.phase = kTmPhaseHidden;
#if TM_TEST_TELEMETRY
                net->debug.slots[i].active = kTmPhaseHidden;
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
            in.mode = mode;
            int evCount = t->eventCount < kTmMaxEvents ? static_cast<int>(t->eventCount) : kTmMaxEvents;
            in.eventCount = static_cast<u8>(evCount);
            for (int k = 0; k < evCount; k++)
            {
                in.events[k].status = t->events[k].status;
                in.events[k].prev = t->events[k].prev;
                in.events[k].lCancel = t->events[k].lCancel;
            }

            tmStepSlot(net->slots[p], in);
            syncDebugSlot(*net, p, in.actIn);
        }
    }

    // Rock-steady 2D screen-space discrete frame-cell timing strip backed by
    // unified hud_draw::drawTimingBar (zero 3D ECB jitter, zero moving white needle,
    // zero missed L-Cancel empty-box bug).
    void timingMeterDraw(const game::MatchState& match)
    {
        (void)match;
    }

    void timingMeterDraw2d(const game::MatchState& match)
    {
        TimingMeterNet* net = s_net;
        u8 mode = main::settings().osd.timingMeter;
        if (net == NULL || !match.running || match.paused || mode == main::kTimingMeterOff
            || gfx::lineHeight(0.5f) <= 0.0f || (drillHudHook(0, NULL) & 1u) != 0u)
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
            if (p >= 0 && p < game::kMaxFighters && net->slots[p].view.phase != kTmPhaseHidden)
            {
                chosenP = p;
                if (!refs[i].cpu) break;
            }
        }
        if (chosenP < 0) return;

        const TimingSlotState& st = net->slots[chosenP];
        const TimingBarView& v = st.view;
        const bool isHold = (v.phase == kTmPhaseHold);
        float alpha = isHold ? (v.holdLeft >= 8u ? 1.0f : (i2f(v.holdLeft) * 0.125f)) : 1.0f;
        if (alpha <= 0.02f) return;

        const u8 cbMode = ui::activeColorblindMode();
        const bool cb = (cbMode != main::kColorblindOff);
        const gfx::Rgba cRed = cb ? ui::gradeColor(ui::kGradeBad, cbMode) : 0xF05E64FFu;
        const gfx::Rgba cGrn = cb ? ui::gradeColor(ui::kGradeGood, cbMode) : 0x8AF09AFFu;
        const gfx::Rgba cAmb = cb ? ui::gradeColor(ui::kGradeOkay, cbMode) : 0xD8BC4CFFu;

        gfx::Rgba cells[21];
        int count = 12;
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

        if (v.kind == kTmKindLCancel)
        {
            // Always-lit 21-cell L-Cancel bar (7 Early | 7 Mint-Green Window | 7 Late)
            // + crisp vertical Landing seam (cell 14) + icy-white Hitlag underline + gliding multi-press arrows.
            count = 21;
            leftLbl = "Early";
            rightLbl = "Late";
            fx.seamCell = 14;
            for (int i = 0; i < 21; i++)
            {
                cells[i] = (i >= 7 && i <= 13) ? cGrn : cRed;
            }
            if (!isHold)
            {
                if (st.lcPressed != 0 && st.lcEarlyExpired == 0)
                {
                    int w = st.lcWindowLeft < 1 ? 1 : (st.lcWindowLeft > 7 ? 7 : static_cast<int>(st.lcWindowLeft));
                    targets[targetCount++] = i2f(14 - w);
                    snprintf(cap, sizeof(cap), "L-CANCEL (%df LEFT)", w);
                }
                else if (st.lcEarlyExpired != 0)
                {
                    int ef = st.lcEarlyFrames < 1 ? 1 : (st.lcEarlyFrames > 7 ? 7 : static_cast<int>(st.lcEarlyFrames));
                    targets[targetCount++] = i2f(7 - ef);
                    strcpy(cap, "L-CANCEL: EARLY");
                }
                else
                {
                    strcpy(cap, "L-CANCEL");
                }
            }
            else
            {
                if (st.lcHoldHitlagLog != 0u)
                {
                    fx.hitlagBits = st.lcHoldHitlagLog;
                    fx.hitlagEndCell = 13u;
                    fx.hitlagCount = 14u;
                }
                for (int pi = 0; pi < static_cast<int>(st.lcHoldPressCount) && targetCount < 4; pi++)
                {
                    int rel = static_cast<int>(st.lcHoldPressFrames[pi] - st.lcLandFrame);
                    // Landing frame = 0 -> cell 13 (1f before/on land); -6 -> cell 7 (7f window start); +1 -> cell 14 (1f late).
                    int cell = 13 + rel;
                    if (cell < 0) cell = 0;
                    if (cell > 20) cell = 20;
                    targets[targetCount++] = i2f(cell);
                }
                if (v.outcome == kTmOutcomeHit)
                {
                    int pf = st.holdDelta < 1 ? 1 : (st.holdDelta > 7 ? 7 : static_cast<int>(st.holdDelta));
                    int hitCell = 14 - pf;
                    if (targetCount == 0) targets[targetCount++] = i2f(hitCell);
                    if (v.holdLeft > 50u) { fx.flashCell = hitCell; fx.flashAlpha = 0.75f; }
                    snprintf(cap, sizeof(cap), "L-CANCEL: HIT %d/7f", pf);
                }
                else if (v.outcome == kTmOutcomeEarly)
                {
                    int ef = st.holdDelta < 0 ? static_cast<int>(-st.holdDelta) : 1;
                    if (targetCount == 0)
                    {
                        int ec = ef >= 7 ? 0 : (7 - ef);
                        targets[targetCount++] = i2f(ec);
                    }
                    snprintf(cap, sizeof(cap), "L-CANCEL: %df EARLY", ef);
                }
                else if (st.lcHoldLate > 0)
                {
                    snprintf(cap, sizeof(cap), "L-CANCEL: %df LATE", static_cast<int>(st.lcHoldLate));
                }
                else
                {
                    // Truly missed with no press: keep bar clean with zero misleading arrow.
                    strcpy(cap, "L-CANCEL: MISSED (NO PRESS)");
                }
            }
        }
        else if (v.kind == kTmKindWavedash)
        {
            // Always-lit 15-cell Wavedash bar: 7 coral-red Early (jumpsquat) | 8 smooth Mint -> Yellow -> Warm-Orange Late.
            static const gfx::Rgba kWdGrad[8] = {
                0x8AF09AFFu, 0xA8EA7EFFu, 0xC8E064FFu, 0xE2D052FFu,
                0xF0BC46FFu, 0xF6A442FFu, 0xF48A48FFu, 0xF06E54FFu
            };
            count = 15;
            leftLbl = "Early";
            rightLbl = "Late";
            fx.seamCell = 7;
            for (int i = 0; i < 7; i++) cells[i] = cRed;
            for (int i = 0; i < 8; i++)
            {
                cells[7 + i] = cb ? (i == 0 ? cGrn : (i <= 2 ? cAmb : cRed)) : kWdGrad[i];
            }
            if (!isHold)
            {
                strcpy(cap, "WAVEDASH");
            }
            else
            {
                int js = st.wdSquatLen >= 2 ? static_cast<int>(st.wdSquatLen) : 4;
                for (int pi = 0; pi < static_cast<int>(st.wdHoldPressCount) && targetCount < 4; pi++)
                {
                    int rel = static_cast<int>(st.wdHoldPressFrames[pi] - st.wdSquatStartFrame);
                    int cell = 7 + (rel - js);
                    if (cell < 0) cell = 0;
                    if (cell > 14) cell = 14;
                    targets[targetCount++] = i2f(cell);
                }
                int d = st.holdDelta < 1 ? 1 : static_cast<int>(st.holdDelta);
                int hitCell = (6 + d) > 14 ? 14 : (6 + d);
                if (targetCount == 0) targets[targetCount++] = i2f(hitCell);
                if (d == 1 && v.outcome == kTmOutcomeHit)
                {
                    if (v.holdLeft > 50u) { fx.flashCell = 7; fx.flashAlpha = 0.75f; }
                    strcpy(cap, "WAVEDASH: PERFECT");
                }
                else
                {
                    snprintf(cap, sizeof(cap), "WAVEDASH: %df LATE", d - 1);
                }
            }
        }
        else
        {
            // Act-Out: clean burning-fuse drain (amber-gold shrinking -> crisp emerald ACTIONABLE! flash).
            const bool fls = isHold && v.isFlash != 0;
            const float xs = ui::layout::xsOf(gfx::widescreen());
            const float bw = 136.0f * xs;
            const float bh = 10.0f;
            const float bx = i2f(f2i(320.0f - bw * 0.5f + 0.5f));
            const float by = ui::layout::kBarTop + fx.yOffset + 2.0f;
            gfx::fillRect(bx - xs, by - 1.0f, bw + 2.0f * xs, bh + 2.0f, ui::style::scaleAlpha(0x080808D8u, alpha));
            gfx::fillRect(bx, by, bw, bh, ui::style::scaleAlpha(0x282828B4u, alpha));
            float fw = fls ? bw : (bw * clampf(v.ratio, 0.0f, 1.0f));
            if (fw > 0.0f)
            {
                gfx::fillRect(bx, by, fw, bh, ui::style::scaleAlpha(fls ? cGrn : cAmb, alpha));
            }
            snprintf(cap, sizeof(cap), fls ? "ACT-OUT: ACTIONABLE!" : "ACT-OUT: %df LAG", static_cast<int>(st.actLast));
            drawOutlinedCapCenter(320.0f, ui::layout::kKeyLabelTop + fx.yOffset, cap, kHudTextPrimary,
                                  ui::layout::kKeyCap, 0.0f, alpha);
#if TM_TEST_TELEMETRY
            net->debug.slots[chosenP].worldX = 320.0f;
            net->debug.slots[chosenP].worldY = by;
            net->debug.slots[chosenP].drawCount++;
#endif
            return;
        }

        // Smooth pointer glide (dx * 0.3f) + multi-press arrow stacking.
        if (targetCount > 0)
        {
            bool resetGlide = (net->glideKind[chosenP] != v.kind || net->glideCount[chosenP] == 0u);
            for (int ti = 0; ti < targetCount; ti++)
            {
                float tgt = targets[ti];
                float cur = (resetGlide || ti >= static_cast<int>(net->glideCount[chosenP]))
                                ? tgt
                                : net->glidePos[chosenP][ti];
                float dx = tgt - cur;
                if (dx > 0.02f || dx < -0.02f) cur += dx * 0.30f;
                else cur = tgt;
                net->glidePos[chosenP][ti] = cur;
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
}
}
