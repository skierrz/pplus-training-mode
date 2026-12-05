#include "extra/timing_meter.h"

#include <so/ground/so_ground_module_impl.h>
#include <so/so_module_accesser.h>
#include <string.h>

#include "extra/combo_trainer.h"
#include "extra/drill_core_engines.h"
#include "extra/drill_frame_snapshot.h"
#include "extra/drill_practice_driver.h"
#include "extra/frame_data.h"
#include "extra/net_alloc.h"
#include "main/game/body.h"
#include "main/game/fighters.h"
#include "main/game/motion.h"
#include "main/game/tracker.h"
#include "main/gfx/draw.h"
#include "main/settings.h"
#include "main/ui/state_colors.h"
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

    // Extra vertical clearance above active floating meters.
    static float comboMeterClearance(int p)
    {
        const main::ComboTrainerSettings& cfg = main::settings().comboTrainer;
        if (cfg.enabledMeters == 0)
        {
            return 0.0f;
        }
        const ComboMeterValues* cm = comboTrainerMeters(p);
        if (cm == NULL || cm->activeMask == 0)
        {
            return 0.0f;
        }
        float extra = 0.0f;
        if ((cm->activeMask & (main::kMeterShieldstun | main::kMeterHitlag | main::kMeterHitstun | main::kMeterIasa))
            != 0)
        {
            extra += 4.2f;
        }
        if ((cm->activeMask & (main::kMeterLedgeIntang | main::kMeterIntang)) != 0)
        {
            extra += 3.4f;
        }
        if ((cm->activeMask & main::kMeterDi) != 0)
        {
            extra += 6.2f;
        }
        return extra > 0.0f ? (extra + 2.4f) : 0.0f;
    }

    static void drawOverheadBar(float cx, float cy, const TimingBarView& v)
    {
        const float kBarW = 16.0f;
        const float kBarH = 2.6f;
        const float x0 = cx - kBarW * 0.5f;
        const float y0 = cy - kBarH * 0.5f;
        const u8 cbMode = ui::activeColorblindMode();

        // Crisp dark outer border + inner matte dark slate backing (480i-safe thickness).
        u32 frameCol = v.isFlash ? 0xBBF7D0F0u : 0x060C12E8u;
        gfx::fillRect(x0 - 0.65f, y0 - 0.65f, kBarW + 1.30f, kBarH + 1.30f, frameCol);
        gfx::fillRect(x0, y0, kBarW, kBarH, 0x121C26DCu);

        // Optional actionable target timing zone inside the active track.
        if (v.hasZone != 0 && v.zoneEnd > v.zoneStart)
        {
            float zx = x0 + v.zoneStart * kBarW;
            float zw = (v.zoneEnd - v.zoneStart) * kBarW;
            u32 actCol = ui::stateColor(ui::kStateColorActionable, cbMode);
            gfx::fillRect(zx, y0, zw, kBarH, (actCol & 0xFFFFFF00u) | 0x58u);
            gfx::fillRect(zx, y0 + kBarH - 0.85f, zw, 0.85f, (actCol & 0xFFFFFF00u) | 0xD0u);
        }

        // Fill bar + subtle top sheen.
        if (v.ratio > 0.0f)
        {
            float fw = kBarW * (v.ratio > 1.0f ? 1.0f : v.ratio);
            u32 fill = v.isFlash ? ui::stateColor(ui::kStateColorActionable, cbMode)
                                 : ui::remapGradeColor(v.fillColor, cbMode);
            gfx::fillRect(x0, y0, fw, kBarH, fill);
            gfx::fillRect(x0, y0 + kBarH - 0.85f, fw, 0.85f, 0xFFFFFF40u);
        }

        // Active moving cursor tick for immediate frame readability.
        if (v.phase == kTmPhaseActive)
        {
            float tx = x0 + v.ratio * kBarW;
            gfx::fillRect(tx - 0.40f, y0 - 0.65f, 0.80f, kBarH + 1.30f, 0xFFFFFFFFu);
        }
    }

    void timingMeterDraw(const game::MatchState& match)
    {
        TimingMeterNet* net = s_net;
        u8 mode = main::settings().osd.timingMeter;
        if (net == NULL || !match.running || match.paused || mode == main::kTimingMeterOff)
        {
            return;
        }
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        const bool cpuStandby = drillPracticeCpuInStandby();
        for (int i = 0; i < n; i++)
        {
            if (cpuStandby && refs[i].cpu)
            {
                continue;
            }
            int p = refs[i].playerNo;
            if (p < 0 || p >= game::kMaxFighters)
            {
                continue;
            }
            const TimingBarView& v = net->slots[p].view;
            if (v.phase == kTmPhaseHidden)
            {
                continue;
            }
            const soModuleEnumeration* m = game::fighterModules(refs[i].fighter);
            if (m == NULL || !game::isRam(m->m_groundModule))
            {
                continue;
            }
            Vec2f top = m->m_groundModule->getUpPos(0);
            float cx = top.m_x;
            float cy = top.m_y + 10.5f + comboMeterClearance(p);
            drawOverheadBar(cx, cy, v);
#if TM_TEST_TELEMETRY
            net->debug.slots[p].worldX = cx;
            net->debug.slots[p].worldY = cy;
            net->debug.slots[p].drawCount++;
#endif
        }
    }
}
}
