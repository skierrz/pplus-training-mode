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
        const gfx::Rgba cGrn = ui::gradeColor(ui::kGradeGood, cbMode);
        const gfx::Rgba cOky = ui::gradeColor(ui::kGradeOkay, cbMode);
        const gfx::Rgba cBad = ui::gradeColor(ui::kGradeBad, cbMode);
        const gfx::Rgba cCyn = ui::stateColor(ui::kStateColorStartup, cbMode);
        static const gfx::Rgba kDimPal[4] = {0x122634E8u, 0x133022E8u, 0x2D2414E8u, 0x301418E8u};
        static const u8 kLcMap[11] = {2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 3};
        static const u8 kWdMap[10] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3};

        gfx::Rgba cells[12];
        int count = 12, ptr = -1;
        char cap[28];
        TimingBarFx fx;
        memset(&fx, 0, sizeof(fx));
        fx.pointerPos = -1.0f;
        fx.flashCell = fx.tickStartCell = fx.tickEndCell = -1;
        // Step cleanly below Brawl's native match timer when HUD is visible in General Lab.
        fx.yOffset = display::hudShown() ? 46.0f : 0.0f;

        if (v.kind == kTmKindLCancel)
        {
            count = 11;
            fx.tickStartCell = 3; fx.tickEndCell = 9; fx.tickStartLabel = "7f"; fx.tickEndLabel = "1f";
            for (int i = 0; i < 11; i++) cells[i] = kDimPal[kLcMap[i]];
            int arg = 0;
            const char* fmt = "L-CANCEL";
            if (!isHold)
            {
                if (st.lcPressed != 0 && st.lcEarlyExpired == 0)
                {
                    arg = st.lcWindowLeft < 1 ? 1 : (st.lcWindowLeft > 7 ? 7 : static_cast<int>(st.lcWindowLeft));
                    ptr = 10 - arg;
                    for (int i = 3; i <= ptr; i++) cells[i] = cGrn;
                    fmt = "L-CANCEL: %df";
                }
                else if (st.lcEarlyExpired != 0)
                {
                    cells[0] = cells[1] = cells[2] = cOky; ptr = 2; fmt = "L-CANCEL: EARLY";
                }
            }
            else if (v.outcome == kTmOutcomeHit)
            {
                arg = st.holdDelta < 1 ? 1 : (st.holdDelta > 7 ? 7 : static_cast<int>(st.holdDelta));
                ptr = 2 + arg; cells[ptr] = cGrn; fmt = "L-CANCEL: HIT %d/7f";
                if (v.holdLeft > 50u) { fx.flashCell = ptr; fx.flashAlpha = 0.8f; }
            }
            else if (v.outcome == kTmOutcomeEarly)
            {
                arg = st.holdDelta < 0 ? static_cast<int>(-st.holdDelta) : 1;
                ptr = arg >= 3 ? 0 : (3 - arg); cells[ptr] = cOky; fmt = "L-CANCEL: EARLY -%df";
            }
            else { ptr = 10; cells[10] = cBad; fmt = "L-CANCEL: MISSED"; }
            snprintf(cap, sizeof(cap), fmt, arg);
        }
        else if (v.kind == kTmKindWavedash)
        {
            count = 10;
            fx.tickStartCell = 4; fx.tickEndCell = 5; fx.tickStartLabel = "1f"; fx.tickEndLabel = "2f";
            for (int i = 0; i < 10; i++) cells[i] = kDimPal[kWdMap[i]];
            int nLit = (!isHold && st.wdPhase == 1 && st.wdSquatFrames < 4) ? static_cast<int>(st.wdSquatFrames) : 4;
            for (int i = 0; i < nLit; i++) cells[i] = cCyn;
            if (!isHold)
            {
                if (st.wdPhase != 1) cells[4] = cGrn;
                strcpy(cap, "WAVEDASH");
            }
            else
            {
                int d = st.holdDelta < 1 ? 1 : static_cast<int>(st.holdDelta);
                ptr = (3 + d) > 9 ? 9 : (3 + d);
                bool hit = v.outcome == kTmOutcomeHit;
                bool late = v.outcome == kTmOutcomeLate;
                cells[ptr] = hit ? cGrn : (late ? cOky : cBad);
                snprintf(cap, sizeof(cap), hit ? "WAVEDASH: PERFECT %df" : (late ? "WAVEDASH: LATE %df" : "WAVEDASH: MISS %df"), d);
            }
        }
        else
        {
            bool fls = isHold && v.isFlash != 0;
            int lit = fls ? 12 : f2i(v.ratio * 12.0f + 0.5f);
            if (lit < 1 && v.ratio > 0.0f) lit = 1;
            if (lit > 12) lit = 12;
            gfx::Rgba fill = fls ? cGrn : (st.actLast <= 3 ? cOky : cCyn);
            for (int i = 0; i < 12; i++) cells[i] = i < lit ? fill : kHudCellEmpty;
            snprintf(cap, sizeof(cap), fls ? "ACT-OUT: ACTIONABLE!" : "ACT-OUT: %df LAG", static_cast<int>(st.actLast));
        }

        drawTimingBar(cells, count, ptr, NULL, 0, cap, gfx::widescreen(), NULL, NULL, &fx, alpha);
#if TM_TEST_TELEMETRY
        net->debug.slots[chosenP].worldX = 320.0f;
        net->debug.slots[chosenP].worldY = ui::layout::kBarTop + fx.yOffset;
        net->debug.slots[chosenP].drawCount++;
#endif
    }
}
}
