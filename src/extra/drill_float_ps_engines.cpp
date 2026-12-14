#include "extra/drill_float_ps_engines.h"

#include <so/so_module_accesser.h>
#include <so/work/so_work_manage_module_impl.h>
#include <string.h>

#include "extra/drill_core_engines.h"
#include "extra/drill_frame_snapshot.h"
#include "extra/net_alloc.h"
#include "extra/tech_osd_bridge.h"
#include "main/game/body.h"
#include "main/game/tracker.h"
#include "shared/log.h"
#include "shared/telemetry.h"

namespace tm {
namespace extra {
    struct FloatPsState {
        FloatDjcSlot floatDjc[kFloatPsMaxSlots];
        PsSlot ps[kFloatPsMaxSlots];
        bool slotActive[kFloatPsMaxSlots];
#if TM_TEST_TELEMETRY
        FloatPsDebugBlock debug;
#endif
    };

    static FloatPsState* s_state = NULL;

#if TM_TEST_TELEMETRY
    static void syncDebugSlot(int i, const game::Tracked* t, int ftKind, s16 motionKind)
    {
        FloatPsState* st = s_state;
        if (st == NULL)
        {
            return;
        }
        FloatPsDebugSlot& d = st->debug.slots[i];
        const FloatDjcSlot& fd = st->floatDjc[i];
        const PsSlot& ps = st->ps[i];

        if (t != NULL && t->used)
        {
            d.used = 1;
            d.partner = t->partner ? 1 : 0;
            d.playerNo = t->playerNo;
            d.ftKind = ftKind >= 0 ? static_cast<u8>(ftKind) : 0xFF;
            d.curStatus = t->cur.status;
            d.curMotion = motionKind;
        }
        else
        {
            d.used = 0;
            d.partner = 0;
            d.playerNo = -1;
            d.ftKind = 0xFF;
            d.curStatus = -1;
            d.curMotion = -1;
        }

        memcpy(&d.fcAttempts, &fd.stats.fcAttempts, 16);
        d.lastFcOutcome = fd.last.fcOutcome;
        d.lastFcIsHover = fd.last.fcIsHover;
        d.inFloat = fd.inFloat ? 1 : 0;
        d.floatAerialActive = (fd.floatAerialActive || fd.floatAerialVia33 || fd.droppedFloatAerial) ? 1 : 0;
        memcpy(&d.lastFcDuration, &fd.last.fcDurationFrames, 6);
        d.bestActFrame = fd.stats.bestActFrame;
        d.lastFcMotion = fd.last.fcMotionKind;
        d.lastFcLandingLCancel = fd.last.fcLandingLCancelled;
        d.padFc = 0;
        memcpy(&d.lastFcFrame, &fd.last.fcEventFrame, 12);

        memcpy(&d.djcAttempts, &fd.stats.djcAttempts, 16);
        memcpy(&d.lastDjcGrade, &fd.last.djcGrade, 24);

        memcpy(&d.psAttempts, &ps.stats, sizeof(ps.stats));
        memcpy(&d.lastPsOutcome, &ps.last.outcome, 5);
        d.guardArmed = ps.guardArmed ? 1 : 0;
        memcpy(&d.lastPsWindowFrame, &ps.last.windowFrame, 6);
        d.lastPsEventFrame = ps.last.eventFrame;
    }
#else
    static inline void syncDebugSlot(int, const game::Tracked*, int, s16) {}
#endif

    void floatPsResetAll()
    {
        FloatPsState* st = s_state;
        if (st == NULL)
        {
            return;
        }
        for (int i = 0; i < kFloatPsMaxSlots; i++)
        {
            floatDjcResetAll(st->floatDjc[i]);
            psResetAll(st->ps[i]);
            st->slotActive[i] = false;
        }
#if TM_TEST_TELEMETRY
        memset(&st->debug, 0, sizeof(st->debug));
        st->debug.magic = kFloatPsDebugMagic;
        st->debug.version = kFloatPsDebugVersion;
        for (int i = 0; i < kFloatPsMaxSlots; i++)
        {
            syncDebugSlot(i, NULL, -1, -1);
        }
#endif
    }

    void floatPsResetTransient()
    {
        FloatPsState* st = s_state;
        if (st == NULL)
        {
            return;
        }
        for (int i = 0; i < kFloatPsMaxSlots; i++)
        {
            floatDjcResetTransient(st->floatDjc[i]);
            psResetTransient(st->ps[i]);
#if TM_TEST_TELEMETRY
            st->debug.slots[i].inFloat = 0;
            st->debug.slots[i].floatAerialActive = 0;
            st->debug.slots[i].guardArmed = 0;
#endif
        }
#if TM_TEST_TELEMETRY
        st->debug.resetCount++;
#endif
    }

    void floatPsAttach()
    {
        freeNetPtr(s_state);
        s_state = allocNetArray<FloatPsState>(1);
        floatPsResetAll();
#if TM_TEST_TELEMETRY
        if (s_state != NULL)
        {
            TM_LOG("hover_ps: debug block at %08x\n", &s_state->debug);
        }
#endif
    }

    void floatPsDetach()
    {
        floatPsResetAll();
        freeNetPtr(s_state);
    }

    void floatPsFrame()
    {
        FloatPsState* state = s_state;
        const ExtraFrameSnapshot* snap = extraFrameSnapshot();
        if (state == NULL || snap == NULL)
        {
            return;
        }
        const s32 frame = snap->frame;
        if (snap->rewound)
        {
            floatPsResetTransient();
        }
#if TM_TEST_TELEMETRY
        state->debug.frame = static_cast<u32>(frame >= 0 ? frame : 0);
#endif

        const int limit = game::kMaxTracked < kFloatPsMaxSlots ? game::kMaxTracked : kFloatPsMaxSlots;
        for (int i = 0; i < limit; i++)
        {
            const ExtraSlotSnap& ss = snap->slots[i];
            if (!ss.valid)
            {
#if TM_TEST_TELEMETRY
                if (state->debug.slots[i].used != 0 || state->slotActive[i])
#else
                if (state->slotActive[i])
#endif
                {
                    floatDjcResetTransient(state->floatDjc[i]);
                    psResetTransient(state->ps[i]);
                    state->slotActive[i] = false;
                    syncDebugSlot(i, NULL, -1, -1);
                }
                continue;
            }

            if (!state->slotActive[i] || ss.identityChanged)
            {
                floatDjcResetTransient(state->floatDjc[i]);
                psResetTransient(state->ps[i]);
                state->slotActive[i] = true;
            }

            const game::Tracked* t = ss.tracked;
            const int ftKind = ss.ftKind;
            const game::Body& body = ss.body;
            const bool haveBody = ss.hasBody;
            soWorkManageModule* work = ss.work;

            // --- Feed Engine 1: Float / Hover Cancel & DJC ---
            FloatDjcInput fdIn;
            memset(&fdIn, 0, sizeof(fdIn));
            fdIn.frame = frame;
            fdIn.ftKind = ftKind;
            fdIn.status = t->cur.status;
            fdIn.motionKind = haveBody ? static_cast<s16>(body.motionKind) : -1;
            fdIn.hitlag = t->cur.hitlag;
            fdIn.hitstun = t->cur.hitstun;
            fdIn.airborne = t->cur.airborne;
            fdIn.actionable = t->cur.actionable;
            fdIn.y = haveBody ? body.y : 0.0f;
            fdIn.vy = haveBody ? body.vy : 0.0f;
            fdIn.autoLCancelActive = coreDrillAutoLCancelActive() ? 1 : 0;

            if (work != NULL)
            {
                if (ftKind == kDrillFtPeach)
                {
                    fdIn.floatUsed = work->isFlag(kFdVarPeachFloatUsed) ? 1 : 0;
                    if (t->cur.status == kFdStPeachFloat)
                    {
                        fdIn.floatRem = work->getInt(kFdVarFloatFrames);
                    }
                }
                else if (ftKind == kDrillFtMewtwo)
                {
                    fdIn.hoverActive = work->isFlag(kFdVarMewtwoHoverActive) ? 1 : 0;
                    fdIn.floatUsed = work->isFlag(kFdVarMewtwoHoverUsed) ? 1 : 0;
                    if (t->cur.status == kFdStMewtwoHover)
                    {
                        fdIn.floatRem = work->getInt(kFdVarFloatFrames);
                    }
                }
                else if (ftKind == kDrillFtGanondorf)
                {
                    // LA-Basic[98] is an elapsed Dead Man's Float gravity-ramp counter
                    // (FitGanon.pac CIL 0x2b270), not remaining frames; leave floatRem 0.
                }
                if (isDjcCapable(ftKind) && (t->cur.status == game::kStatusJumpAerial || t->cur.status == game::kStatusAttackAir))
                {
                    fdIn.djcBit = work->isFlag(kFdVarDjcBit) ? 1 : 0;
                }
            }

            const u8 nEv = t->eventCount <= kFdMaxEvents ? t->eventCount : kFdMaxEvents;
            fdIn.eventCount = nEv;
            for (u8 k = 0; k < nEv; k++)
            {
                fdIn.events[k].status = t->events[k].status;
                fdIn.events[k].prev = t->events[k].prev;
                fdIn.events[k].motionKind = t->events[k].motionKind;
                fdIn.events[k].lCancel = t->events[k].lCancel;
                fdIn.events[k].airborne = t->events[k].airborne;
            }
            stepFloatDjc(fdIn, state->floatDjc[i]);

            // --- Feed Engine 2: P+ Powershield & PS-Drop ---
            PsInput psIn;
            memset(&psIn, 0, sizeof(psIn));
            psIn.frame = frame;
            psIn.status = t->cur.status;
            psIn.curHitlag = t->cur.hitlag;
            psIn.prevHitlag = t->prev.hitlag;
            psIn.laBit96 = haveBody ? body.powershield : 0;
            psIn.guardButton = (haveBody && (body.buttons & game::kButtonGuard) != 0) ? 1 : 0;
            psIn.shieldReceived = t->cur.shieldReceived;

            if (work != NULL)
            {
                const int st = t->cur.status;
                if (st == game::kStatusGuardOn || st == game::kStatusGuard || st == game::kStatusGuardOff || st == game::kStatusGuardDamage)
                {
                    psIn.raBasic1 = work->getInt(kPsVarRaActive);
                    psIn.raBasic3 = work->getInt(kPsVarRaDrop);
                    psIn.raBit10 = work->isFlag(kPsVarRaReflect) ? 1 : 0;
                }
                psIn.laBasic77 = ss.laBasic77;
            }

            psIn.eventCount = copySimpleStatusEvents(*t, &psIn.events[0].status, kPsMaxEvents);
            u32 prevPsAttempts = state->ps[i].stats.attempts;
            stepPowershield(psIn, state->ps[i]);
            if (!t->partner)
            {
                game::Technique psTech;
                if (psCoreToOsd(state->ps[i].last, state->ps[i].stats.attempts != prevPsAttempts,
                                t->playerNo, static_cast<s8>(i), psTech))
                {
                    game::emitTechnique(psTech);
                }
            }

            syncDebugSlot(i, t, ftKind, fdIn.motionKind);
        }
    }

#ifdef __MWERKS__
#pragma force_active on
#endif
    const FloatDjcSlot* floatPsFloatDjcSlot(int trackedIndex)
    {
        if (s_state == NULL || trackedIndex < 0 || trackedIndex >= kFloatPsMaxSlots)
        {
            return NULL;
        }
        return &s_state->floatDjc[trackedIndex];
    }

    const PsSlot* floatPsPowershieldSlot(int trackedIndex)
    {
        if (s_state == NULL || trackedIndex < 0 || trackedIndex >= kFloatPsMaxSlots)
        {
            return NULL;
        }
        return &s_state->ps[trackedIndex];
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif
}
}
