#include "extra/drill_core_engines.h"

#include <so/so_module_accesser.h>
#include <so/work/so_work_manage_module_impl.h>
#include <stddef.h>
#include <string.h>

#include "extra/drill_frame_snapshot.h"
#include "extra/hud_draw.h"
#include "extra/lcancel_hitlag_adapter.h"
#include "extra/net_alloc.h"
#include "extra/stage_geom.h"
#include "extra/tech_osd_bridge.h"
#include "main/game/body.h"
#include "main/game/fighters.h"
#include "main/game/status_ids.h"
#include "main/game/techniques.h"
#include "main/ui/state_colors.h"
#include "shared/game/mem.h"
#include "shared/pplus_addrs.h"
#include "shared/log.h"
#include "shared/telemetry.h"

namespace tm {
namespace extra {
    namespace {
        enum {
            // Project+ 3.2.1 work-vars and addresses:
            //  - RA-Bit[19]   (0x22000013): Cliff_Wait neutral-stick latch (mem1 0x8087AA70)
            //  - 0x805A00E0 -> +0x08 -> +0xE5: ALC (bit 0x01) & 3f buffer (bit 0x02) (L-Cancel.asm:235-240, 315-319)
            kRaBitCliffNeutral = 0x22000013,
            kGameGlobalPtrAddr = addrs::dol::kGameGlobalPtr,
            kModeMeleeOffset = 0x08u,
            kRuleFlagsOffset = 0xE5u,
            kButtonAttack = 1 << 0
        };

        struct CoreDrillSlot {
            bool active;
            u32 prevButtons;
            bool hasPrevButtons;
            bool osdLcMissed;
            LedgeCoreState ledge;
            WdCoreState wd;
            LcCoreState lc;
            LcHitlagAdapterState lcHitlag;
            LcSpliceTimeline lcTimeline;
            u32 lcTimelineSeq;
        };

        struct CoreDrillNet {
            CoreDrillSlot slots[game::kMaxTracked];
#if TM_TEST_TELEMETRY
            CoreDrillDebugBlock debug;
#endif
            bool autoLCancel;
            bool inputBuffer3f;
            s16 osdLcHits[game::kMaxFighters];
            s16 osdLcLandings[game::kMaxFighters];
            game::Ledgedash ledgeHud;   // human player only (Ledgedash HUD)
            game::Ledgedash ledgeEvent; // last kTechGalint emitter (human or CPU)
            StageGeometry geom;         // kept off coreDrillEnginesFrame() stack
        };

        static CoreDrillNet* s_net = NULL;

        // Reads P+ 3.2.1 Auto L-Cancel (bit 0x01) and 3-frame input buffer
        // (bit 0x02) flags via isRam()-guarded dereference (L-Cancel.asm:235-240).
        static void readPPlusRuleFlags(bool& autoLCancel, bool& inputBuffer3f)
        {
            autoLCancel = false;
            inputBuffer3f = false;
            const void* global = reinterpret_cast<const void*>(*reinterpret_cast<const u32*>(kGameGlobalPtrAddr));
            if (!game::isRam(global))
            {
                return;
            }
            const void* modeMelee = reinterpret_cast<const void*>(game::wordAt(global, kModeMeleeOffset));
            if (!game::isRam(modeMelee))
            {
                return;
            }
            u8 flags = game::byteAt(modeMelee, kRuleFlagsOffset);
            autoLCancel = (flags & 0x01u) != 0;
            inputBuffer3f = (flags & 0x02u) != 0;
        }

        static bool isLandingOnPlatform(float x, float y, bool haveGeom, const StageGeometry& geom)
        {
            if (haveGeom)
            {
                int np = geom.platformCount < kMaxStagePlatforms ? geom.platformCount : kMaxStagePlatforms;
                for (int k = 0; k < np; k++)
                {
                    const StagePlatform& p = geom.platforms[k];
                    if (!p.valid)
                    {
                        continue;
                    }
                    float dy = y - p.y;
                    if (dy < 0.0f)
                    {
                        dy = -dy;
                    }
                    if (x >= p.leftX - 3.0f && x <= p.rightX + 3.0f && dy <= 3.5f)
                    {
                        return true;
                    }
                }
                if (geom.floor.valid)
                {
                    return y > geom.floor.centerY + 2.0f;
                }
            }
            return y > 1.0f;
        }

        static void resetSlotAll(CoreDrillSlot& slot)
        {
            slot.active = false;
            slot.prevButtons = 0;
            slot.hasPrevButtons = false;
            slot.osdLcMissed = false;
            ledgeCoreResetAll(slot.ledge);
            wdCoreResetAll(slot.wd);
            lcCoreResetAll(slot.lc);
            lcAdapterResetAll(slot.lcHitlag);
            memset(&slot.lcTimeline, 0, sizeof(slot.lcTimeline));
            slot.lcTimelineSeq = 0u;
        }

        static void resetSlotTransient(CoreDrillSlot& slot)
        {
            slot.prevButtons = 0;
            slot.hasPrevButtons = false;
            slot.osdLcMissed = false;
            ledgeCoreResetTransient(slot.ledge);
            wdCoreResetTransient(slot.wd);
            lcCoreResetTransient(slot.lc);
            lcAdapterResetActive(slot.lcHitlag);
            slot.lcHitlag.lateWatchActive = 0;
            slot.lcHitlag.hasPrevFrame = 0;
        }

        static void resetOsdState(CoreDrillNet& net)
        {
            memset(net.osdLcHits, 0, sizeof(net.osdLcHits));
            memset(net.osdLcLandings, 0, sizeof(net.osdLcLandings));
            net.ledgeHud.done = game::kNoFrame;
            net.ledgeHud.count = 0;
            net.ledgeEvent.done = game::kNoFrame;
            net.ledgeEvent.count = 0;
            for (int i = 0; i < game::kMaxTracked; i++)
            {
                net.slots[i].osdLcMissed = false;
                game::setMissedLCancel(i, false);
            }
        }

#ifndef __MWERKS__
        TM_STATIC_ASSERT(offsetof(CoreDrillDebugSlot, ledgeAirdodgeAngle) - offsetof(CoreDrillDebugSlot, ledgeGalint)
                             == offsetof(LedgeResult, airdodgeAngle) - offsetof(LedgeResult, galint),
                         tm_cd_ledge_span);
        TM_STATIC_ASSERT(offsetof(CoreDrillDebugSlot, ledgeBestGalint) - offsetof(CoreDrillDebugSlot, ledgeAttempts)
                             == offsetof(LedgeStats, bestGalint) - offsetof(LedgeStats, attempts),
                         tm_cd_ledge_stats_span);
        TM_STATIC_ASSERT(offsetof(CoreDrillDebugSlot, wdAirdodgeAirFrames) - offsetof(CoreDrillDebugSlot, wdKind)
                             == offsetof(WdResult, airdodgeAirFrames) - offsetof(WdResult, kind),
                         tm_cd_wd_span);
        TM_STATIC_ASSERT(offsetof(CoreDrillDebugSlot, wlBestStreak) - offsetof(CoreDrillDebugSlot, wdAttempts)
                             == sizeof(WdStats) - sizeof(u16),
                         tm_cd_wd_stats_span);
        TM_STATIC_ASSERT(offsetof(CoreDrillDebugSlot, lcLateFrames) - offsetof(CoreDrillDebugSlot, lcPressFrame)
                             == offsetof(LcResult, lateFrames) - offsetof(LcResult, pressFrame),
                         tm_cd_lc_span);
        TM_STATIC_ASSERT(offsetof(CoreDrillDebugSlot, lcBestStreak) - offsetof(CoreDrillDebugSlot, lcTotal)
                             == sizeof(LcStats) - sizeof(u16),
                         tm_cd_lc_stats_span);
#endif

#if TM_TEST_TELEMETRY
        static void syncDebugSlot(CoreDrillNet& net, int idx, const game::Tracked* t, const CoreDrillSlot& slot)
        {
            CoreDrillDebugSlot& d = net.debug.slots[idx];
            if (t == NULL || !slot.active)
            {
                memset(&d, 0, sizeof(d));
                d.playerNo = -1;
                return;
            }

            d.used = 1;
            d.playerNo = t->playerNo;
            d.partner = t->partner ? 1 : 0;
            d.cpu = t->cpu ? 1 : 0;
            d.frame = static_cast<u32>(t->cur.frame >= 0 ? t->cur.frame : 0);

            // Engine 1: Ledgedash
            const LedgeCoreState& l = slot.ledge;
            d.ledgeSeq = l.seq;
            d.ledgeOutcome = l.last.outcome;
            d.ledgeFailFlags = l.last.failFlags;
            d.ledgeGrabCount = l.last.grabCount;
            d.ledgeFromTether = l.last.fromTether;
            d.ledgeUsedFly = l.last.usedFly;
            d.ledgeTourneySlow = l.last.tourneyWinnerSlow;
            d.ledgeJumpXluStripped = l.last.ledgeJumpXluStripped;
            d.ledgeCellCount = l.last.cellCount;
            memcpy(&d.ledgeGalint, &l.last.galint,
                   offsetof(LedgeResult, airdodgeAngle) - offsetof(LedgeResult, galint) + sizeof(float));
            d.ledgeActivePhase = l.phase;
            d.ledgeActiveGrabs = l.grabCount;
            d.ledgeActiveNoInvuln = l.noInvulnLimit;
            d.ledgeActiveFromTether = l.fromTether;
            memcpy(&d.ledgeAttempts, &l.stats.attempts,
                   offsetof(LedgeStats, bestGalint) - offsetof(LedgeStats, attempts) + sizeof(s16));
            d.ledgeStreak = l.stats.streak;
            d.ledgeBestStreak = l.stats.bestStreak;
            d.ledgeHasBestGalint = l.stats.hasBestGalint;
            d.ledgePad[0] = d.ledgePad[1] = d.ledgePad[2] = 0;
            memcpy(d.ledgeCells, l.last.cells, kLedgeCoreMaxCells);

            // Engine 2: Wavedash & Platform Waveland
            const WdCoreState& w = slot.wd;
            d.wdSeq = w.seq;
            memcpy(&d.wdKind, &w.last.kind,
                   offsetof(WdResult, airdodgeAirFrames) - offsetof(WdResult, kind) + sizeof(s16));
            d.wdPad = 0;
            d.wdAngleDeg = w.last.angleDeg;
            d.wdSlideDistance = w.last.slideDistance;
            d.wdExpectedSpeed = w.last.expectedSpeed;
            memcpy(&d.wdAttempts, &w.stats, sizeof(w.stats));

            // Engine 3: L-Cancel
            const LcCoreState& c = slot.lc;
            d.lcSeq = c.seq;
            d.lcOutcome = c.last.outcome;
            d.lcContext = c.last.context;
            d.lcInputKind = c.last.inputKind;
            d.lcAutoLCancelActive = c.last.autoLCancelActive;
            d.lcBuffer3fActive = c.last.inputBuffer3fActive;
            d.lcPad = 0;
            memcpy(&d.lcPressFrame, &c.last.pressFrame, 3 * sizeof(s16));
            memcpy(&d.lcTotal, &c.stats, sizeof(c.stats));
        }
#else
        static inline void syncDebugSlot(CoreDrillNet&, int, const game::Tracked*, const CoreDrillSlot&) {}
#endif

        static const CoreDrillSlot* activeSlot(int tracked)
        {
            return (s_net != NULL && tracked >= 0 && tracked < game::kMaxTracked && s_net->slots[tracked].active)
                       ? &s_net->slots[tracked]
                       : NULL;
        }
    }

    void coreDrillEnginesAttach()
    {
        freeNetPtr(s_net);
        CoreDrillNet* const net = allocNetArray<CoreDrillNet>(1);
        s_net = net;
        if (net != NULL)
        {
            for (int i = 0; i < game::kMaxTracked; i++)
            {
                resetSlotAll(net->slots[i]);
            }
            resetOsdState(*net);
#if TM_TEST_TELEMETRY
            memset(&net->debug, 0, sizeof(net->debug));
            net->debug.magic = kCoreDrillDebugMagic;
            net->debug.version = kCoreDrillDebugVersion;
            net->debug.slotSize = static_cast<u32>(sizeof(CoreDrillDebugSlot));
            net->debug.maxSlots = static_cast<u8>(game::kMaxTracked);
            for (int i = 0; i < game::kMaxTracked; i++)
            {
                net->debug.slots[i].playerNo = -1;
            }
            TM_LOG("drill4c: debug block at %08x\n", &net->debug);
#endif
        }
    }

    void coreDrillEnginesDetach()
    {
        for (int i = 0; i < game::kMaxTracked; i++)
        {
            game::setMissedLCancel(i, false);
        }
        freeNetPtr(s_net);
    }

    void coreDrillEnginesRepReset()
    {
        CoreDrillNet* const net = s_net;
        if (net == NULL)
        {
            return;
        }
        for (int i = 0; i < game::kMaxTracked; i++)
        {
            resetSlotTransient(net->slots[i]);
        }
    }

    void coreDrillEnginesSavestateReset()
    {
        CoreDrillNet* const net = s_net;
        if (net == NULL)
        {
            return;
        }
        coreDrillEnginesRepReset();
        resetOsdState(*net);
#if TM_TEST_TELEMETRY
        net->debug.savestateResets++;
#endif
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
        static void stepLedgeSlot(CoreDrillNet& net, int slotIdx, const game::Tracked* t, const ExtraSlotSnap& ss,
                                  CoreDrillSlot& slot, s32 f, int evCount, bool neutralLatch)
        {
            const game::Body& body = ss.body;
            LedgeFrameInput li;
            memset(&li, 0, sizeof(li));
            li.frame = f;
            li.status = t->cur.status;
            li.prevStatus = t->prev.status;
            li.motionKind = static_cast<s16>(body.motionKind);
            li.hitstun = t->cur.hitstun;
            li.xluFrames = body.xluFrames;
            li.ledgeGrabCount = ss.ledgeGrabs;
            li.airborne = t->cur.airborne;
            li.actionable = t->cur.actionable;
            li.neutralLatch = neutralLatch ? 1 : 0;
            li.fastfall = body.fastfall;
            li.damage = ss.damage;
            li.stickX = body.stickX;
            li.stickY = body.stickY;
            li.eventCount = static_cast<u8>(evCount < kLedgeCoreMaxEvents ? evCount : kLedgeCoreMaxEvents);
            for (int k = 0; k < li.eventCount; k++)
            {
                li.events[k].status = t->events[k].status;
                li.events[k].prev = t->events[k].prev;
                li.events[k].motionKind = t->events[k].motionKind;
                li.events[k].airborne = t->events[k].airborne;
            }
            LedgeFrameEvents ledgeEv;
            ledgeCoreStep(slot.ledge, li, &ledgeEv);
            if (!t->partner)
            {
                game::Technique tech;
                if (ledgeCliffwaitToOsd(ledgeEv, t->playerNo, static_cast<s8>(slotIdx), tech))
                {
                    game::emitTechnique(tech);
                }
                game::Ledgedash le;
                if (ledgeCoreToOsd(slot.ledge.last, ledgeEv, t->playerNo, static_cast<s8>(slotIdx), le, tech))
                {
                    net.ledgeEvent = le;
                    if (!t->cpu)
                    {
                        net.ledgeHud = le;
                    }
                    char cells[game::kLedgeCells + 1];
                    int cn = le.count < game::kLedgeCells ? static_cast<int>(le.count) : static_cast<int>(game::kLedgeCells);
                    for (int k = 0; k < cn; k++)
                    {
                        cells[k] = static_cast<char>('0' + le.cells[k]);
                    }
                    cells[cn] = '\0';
                    TM_LOG("ledgedash: P%d galint %d ledge %d angle %.1f airdodge %d cells %s no intangibility %d grabs %d\n",
                           tech.player + 1, tech.frame, tech.a, tech.angle, le.hasAngle, cells, tech.flag,
                           le.grabCount);
                    game::emitTechnique(tech);
                }
            }
        }

        static void stepWavedashSlot(int slotIdx, const game::Tracked* t, const ExtraSlotSnap& ss, CoreDrillSlot& slot,
                                     s32 f, int evCount, bool onPlatform, bool digitalGuardEdge)
        {
            const game::Body& body = ss.body;
            WdFrameInput wi;
            memset(&wi, 0, sizeof(wi));
            wi.frame = f;
            wi.status = t->cur.status;
            wi.prevStatus = t->prev.status;
            wi.hitstun = t->cur.hitstun;
            wi.airborne = t->cur.airborne;
            wi.actionable = t->cur.actionable;
            wi.onPlatform = onPlatform ? 1 : 0;
            wi.guardEdge = (digitalGuardEdge || ss.laBasic77 == 1) ? 1 : 0;
            wi.buttons = body.buttons;
            wi.x = body.x;
            wi.y = body.y;
            wi.stickX = body.stickX;
            wi.stickY = body.stickY;
            wi.eventCount = static_cast<u8>(evCount < kWdCoreMaxEvents ? evCount : kWdCoreMaxEvents);
            for (int k = 0; k < wi.eventCount; k++)
            {
                wi.events[k].status = t->events[k].status;
                wi.events[k].prev = t->events[k].prev;
                wi.events[k].flags = t->events[k].flags;
                wi.events[k].airborne = t->events[k].airborne;
            }
            WdLandEvent wdLand;
            wdCoreStep(slot.wd, wi, &wdLand);
            if (!t->partner)
            {
                game::Technique tech;
                if (wdCoreToOsd(wdLand, t->playerNo, static_cast<s8>(slotIdx), tech))
                {
                    game::emitTechnique(tech);
                }
            }
        }

        static void stepLCancelSlot(CoreDrillNet& net, int slotIdx, const game::Tracked* t, const ExtraSlotSnap& ss,
                                    CoreDrillSlot& slot, s32 f, int evCount, bool digitalGuardEdge,
                                    bool digitalAttackEdge)
        {
            const game::Body& body = ss.body;
            LcFrameInput ci;
            memset(&ci, 0, sizeof(ci));
            ci.frame = f;
            ci.status = t->cur.status;
            ci.prevStatus = t->prev.status;
            ci.motionKind = static_cast<s16>(body.motionKind);
            ci.hitlag = t->cur.hitlag;
            ci.lCancelCounter = body.lCancel;
            ci.analogLRState = ss.laBasic77;
            ci.digitalGuardEdge = digitalGuardEdge ? 1 : 0;
            ci.digitalAttackEdge = digitalAttackEdge ? 1 : 0;
            ci.attackActive = t->cur.attackActive;
            ci.dealtHit = (t->lastDealt.frame == f && t->lastDealt.shield == 0) ? 1 : 0;
            ci.dealtShield = (t->lastDealt.frame == f && t->lastDealt.shield != 0) ? 1 : 0;
            ci.autoLCancelActive = net.autoLCancel ? 1 : 0;
            ci.inputBuffer3fActive = net.inputBuffer3f ? 1 : 0;
            ci.eventCount = static_cast<u8>(evCount < kLcCoreMaxEvents ? evCount : kLcCoreMaxEvents);
            for (int k = 0; k < ci.eventCount; k++)
            {
                ci.events[k].status = t->events[k].status;
                ci.events[k].prev = t->events[k].prev;
                ci.events[k].motionKind = t->events[k].motionKind;
                ci.events[k].lCancel = t->events[k].lCancel;
            }
            bool lcNewLanding = false;
            lcCoreStep(slot.lc, ci, &lcNewLanding);
            LcHitlagInput hi;
            memset(&hi, 0, sizeof(hi));
            hi.frame = ci.frame;
            hi.status = ci.status;
            hi.prevStatus = ci.prevStatus;
            hi.motionKind = ci.motionKind;
            hi.hitlag = ci.hitlag;
            hi.lCancelCounter = ci.lCancelCounter;
            hi.analogLRState = ci.analogLRState;
            hi.digitalGuardEdge = ci.digitalGuardEdge;
            hi.digitalGuardHeld = (body.buttons & game::kButtonGuard) != 0 ? 1 : 0;
            hi.digitalAttackEdge = ci.digitalAttackEdge;
            hi.hasLiveCounter = 1;
            hi.attackActive = ci.attackActive;
            hi.dealtHit = ci.dealtHit;
            hi.dealtShield = ci.dealtShield;
            hi.autoLCancelActive = ci.autoLCancelActive;
            hi.eventCount = ci.eventCount;
            for (u8 k = 0; k < ci.eventCount; k++)
            {
                hi.events[k] = ci.events[k];
            }
            lcHitlagAdapterStep(slot.lcHitlag, hi);
            if (slot.lcHitlag.seq != slot.lcTimelineSeq)
            {
                lcBuildSpliceTimeline(slot.lcHitlag.last, slot.lcTimeline);
                slot.lcTimelineSeq = slot.lcHitlag.seq;
            }
            if (!t->partner && t->playerNo >= 0 && t->playerNo < game::kMaxFighters)
            {
                game::Technique tech;
                bool missedNow = false;
                if (lcCoreToOsd(slot.lc.last, lcNewLanding, t->playerNo, static_cast<s8>(slotIdx),
                                net.osdLcHits[t->playerNo], net.osdLcLandings[t->playerNo], missedNow, tech))
                {
                    slot.osdLcMissed = missedNow;
                    game::emitTechnique(tech);
                }
                if (t->cur.status != game::kStatusLandingAttackAir)
                {
                    slot.osdLcMissed = false;
                }
                game::setMissedLCancel(slotIdx, slot.osdLcMissed);
            }
            else
            {
                slot.osdLcMissed = false;
                game::setMissedLCancel(slotIdx, false);
            }
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

        static void coreDrillEnginesFrameImpl(CoreDrillNet& net, const ExtraFrameSnapshot& snap)
        {
            const s32 f = snap.frame;
            bool geomQueried = false;
            bool haveGeom = false;

            for (int i = 0; i < game::kMaxTracked; i++)
            {
                const ExtraSlotSnap& ss = snap.slots[i];
                const game::Tracked* t = ss.rawTracked;
                CoreDrillSlot& slot = net.slots[i];

                if (t == NULL)
                {
                    if (slot.active)
                    {
                        resetSlotAll(slot);
                    }
                    game::setMissedLCancel(i, false);
                    syncDebugSlot(net, i, NULL, slot);
                    continue;
                }
                if (!ss.valid)
                {
                    if (slot.active)
                    {
                        resetSlotTransient(slot);
                    }
                    game::setMissedLCancel(i, false);
                    syncDebugSlot(net, i, t, slot);
                    continue;
                }

                // Fighter instance, entryId, or taskId changed (transform, fighter swap, etc.).
                if (!slot.active || ss.identityChanged)
                {
                    resetSlotTransient(slot);
                    slot.active = true;
                }

                if (!ss.hasBody)
                {
                    slot.osdLcMissed = false;
                    game::setMissedLCancel(i, false);
                    syncDebugSlot(net, i, t, slot);
                    continue;
                }

                const game::Body& body = ss.body;
                const bool neutralLatch = ss.work != NULL && ss.work->isFlag(kRaBitCliffNeutral);
                const u32 trigMask = body.triggerButtons;
                const bool digitalGuardEdge = ((body.buttons & game::kButtonGuard) != 0
                                               && ((slot.hasPrevButtons && (slot.prevButtons & game::kButtonGuard) == 0)
                                                   || (trigMask & game::kButtonGuard) != 0));
                const bool digitalAttackEdge = ((body.buttons & kButtonAttack) != 0
                                                && ((slot.hasPrevButtons && (slot.prevButtons & kButtonAttack) == 0)
                                                    || (trigMask & kButtonAttack) != 0));
                slot.prevButtons = body.buttons;
                slot.hasPrevButtons = true;

                // Lazy platform geometry query: only invoked on frames where a
                // fighter actually enters Landing_Fall_Special (0x19) or Landing
                // (0x16/0x17) so idle frames incur zero raycast overhead.
                bool checkPlatform = (t->cur.status == game::kStatusLandingFallSpecial);
                int evCount = t->eventCount < game::kMaxEvents ? static_cast<int>(t->eventCount) : game::kMaxEvents;
                for (int k = 0; k < evCount && !checkPlatform; k++)
                {
                    int es = t->events[k].status;
                    if (es == game::kStatusLandingFallSpecial || es == game::kStatusLanding
                        || es == game::kStatusLandingLight)
                    {
                        checkPlatform = true;
                    }
                }
                if (checkPlatform && !geomQueried)
                {
                    geomQueried = true;
                    haveGeom = queryStageGeometry(net.geom, false, true);
                }
                bool onPlatform = checkPlatform ? isLandingOnPlatform(body.x, body.y, haveGeom, net.geom) : false;

                stepLedgeSlot(net, i, t, ss, slot, f, evCount, neutralLatch);
                stepWavedashSlot(i, t, ss, slot, f, evCount, onPlatform, digitalGuardEdge);
                stepLCancelSlot(net, i, t, ss, slot, f, evCount, digitalGuardEdge, digitalAttackEdge);
                syncDebugSlot(net, i, t, slot);
            }
        }

    void coreDrillEnginesFrame()
    {
        CoreDrillNet* net = s_net;
        const ExtraFrameSnapshot* snap = extraFrameSnapshot();
        if (net == NULL || snap == NULL)
        {
            return;
        }
        const s32 f = snap->frame;
        if (snap->rewound)
        {
            coreDrillEnginesSavestateReset();
        }

        readPPlusRuleFlags(net->autoLCancel, net->inputBuffer3f);
#if TM_TEST_TELEMETRY
        net->debug.frame = static_cast<u32>(f >= 0 ? f : 0);
        net->debug.autoLCancelActive = net->autoLCancel ? 1 : 0;
        net->debug.inputBuffer3fActive = net->inputBuffer3f ? 1 : 0;
#endif
        coreDrillEnginesFrameImpl(*net, *snap);
    }

#ifdef __MWERKS__
#pragma force_active on
#endif
    const LedgeCoreState* coreDrillLedgeState(int tracked)
    {
        const CoreDrillSlot* s = activeSlot(tracked);
        return s != NULL ? &s->ledge : NULL;
    }

    const WdCoreState* coreDrillWavedashState(int tracked)
    {
        const CoreDrillSlot* s = activeSlot(tracked);
        return s != NULL ? &s->wd : NULL;
    }

    const LcCoreState* coreDrillLCancelState(int tracked)
    {
        const CoreDrillSlot* s = activeSlot(tracked);
        return s != NULL ? &s->lc : NULL;
    }

    bool coreDrillFillLcSpliceBar(int trackedOrPlayer, bool byPlayer, u8 cbMode, u32* cells,
                                  TimingBarFx& fx, LcSpliceBarInfo& out)
    {
        memset(&out, 0, sizeof(out));
        out.pressCell = -1;
        out.doneFrame = kLcCoreNoFrame;
        if (s_net == NULL || cells == NULL)
        {
            return false;
        }
        int slotIdx = -1;
        if (byPlayer)
        {
            for (int i = 0; i < game::kMaxTracked; i++)
            {
                const game::Tracked* t = game::tracked(i);
                if (t != NULL && t->used && !t->partner && t->playerNo == trackedOrPlayer)
                {
                    slotIdx = i;
                    break;
                }
            }
        }
        else
        {
            slotIdx = trackedOrPlayer;
        }
        const CoreDrillSlot* s = activeSlot(slotIdx);
        if (s == NULL || s->lcTimelineSeq == 0u || s->lcTimeline.cellCount == 0u)
        {
            return false;
        }
        const LcSpliceTimeline& tl = s->lcTimeline;
        const gfx::Rgba cRed = ui::timingTerrainColor(ui::kTimingEarlyLate, cbMode);
        const gfx::Rgba cGrn = ui::timingTerrainColor(ui::kTimingWindow, cbMode);
        u8 n = tl.cellCount <= kLcTimelineMaxCells ? tl.cellCount : static_cast<u8>(kLcTimelineMaxCells);
        fx.frostMask = 0u;
        fx.dimFrostMask = 0u;
        fx.seamCell = static_cast<int>(tl.landingSeamIndex);
        for (u8 i = 0; i < n; i++)
        {
            const u8 k = tl.cells[i];
            if (k == kLcCellWindow || k == kLcCellWindowHitlag)
            {
                cells[i] = cGrn;
                if (k == kLcCellWindowHitlag) fx.frostMask |= (1u << i);
            }
            else
            {
                cells[i] = cRed;
                if (k == kLcCellEarlyHitlag) fx.dimFrostMask |= (1u << i);
            }
        }
        out.cellCount = n;
        out.pressCell = tl.pressCellIndex;
        out.landingSeam = tl.landingSeamIndex;
        out.validWindowFrames = tl.validWindowFrames;
        out.hitlagFrames = tl.hitlagFrames;
        out.windowHitlagFrames = tl.windowHitlagFrames;
        out.grade = tl.grade;
        out.doneFrame = s->lcHitlag.last.doneFrame;
        out.seq = s->lcTimelineSeq;
        memcpy(out.token, tl.token, sizeof(out.token));
        return true;
    }

    bool coreDrillAutoLCancelActive()
    {
        return s_net != NULL && s_net->autoLCancel;
    }

    bool coreDrillInputBuffer3fActive()
    {
        return s_net != NULL && s_net->inputBuffer3f;
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif

    static const game::Ledgedash* coreDrillLastLedgedashPtr()
    {
        return s_net != NULL ? &s_net->ledgeHud : NULL;
    }
}
namespace game {
    const Ledgedash* lastLedgedash()
    {
        return extra::coreDrillLastLedgedashPtr();
    }
}
}
