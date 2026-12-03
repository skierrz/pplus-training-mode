#include "extra/drill_pplus_tech_engines.h"

#include <ft/fighter.h>
#include <so/motion/so_motion_module_impl.h>
#include <so/so_module_accesser.h>
#include <so/so_value_accesser.h>
#include <string.h>

#include "extra/drill_frame_snapshot.h"
#include "extra/net_alloc.h"
#include "extra/tech_osd_bridge.h"
#include "main/game/body.h"
#include "main/game/tracker.h"
#include "main/settings.h"
#include "main/ui/osd.h"
#include "main/ui/suggested_osds.h"
#include "shared/game/mem.h"
#include "shared/log.h"

// Live P+ 3.2.1 runtime adapter feeding all five pure detection backends from
// the shared per-frame snapshot, motion module, and LA/RA work variables.
// Strictly read-only: never mutates fighter state, work variables, or inputs.
namespace tm {
namespace extra {
    namespace {
        enum {
            kWorkInstance = 0x20,
            kWorkStatus = 0x24,
            kLaCStickRelX = 34,       // LA-Float[34] (0x88): C-Stick relative X
            kLaCStickY = 35,          // LA-Float[35] (0x8C): C-Stick Y
            kRaDacusFrame = 1,        // RA-Basic[1] (0x20000001): Attack_Dash cancel counter
            kParamLandingFrame = 3074 // IC-Basic[3074]: Customize_Param_Float_Landing_Frame
        };

        struct SlotEngine {
            bool active;
            bool partner;
            s8 playerNo;
            RarState rar;
            DacusState dacus;
            BReverseState brev;
            FloorhugState fh;
        };

        struct PPlusTechNet {
            SlotEngine engines[game::kMaxTracked];
            union {
                RarFrameInput rar;
                DacusFrameInput dacus;
                BReverseFrameInput brev;
                FloorhugFrameInput fh;
            } scratch;
#if TM_TEST_TELEMETRY
            PPlusTechDebugBlock debug;
            u32 resetCount;
#endif
        };

        PPlusTechNet* s_net = NULL;

        s32 statusInt(const soModuleEnumeration* m, u32 index)
        {
            return workInt(m, kWorkStatus, index);
        }

        float instanceFloat(const soModuleEnumeration* m, u32 index)
        {
            float v = workFloat(m, kWorkInstance, index);
            return (v >= -1.5f && v <= 1.5f) ? v : 0.0f;
        }

        float readLandingFrame(Fighter* fighter)
        {
            const float kDefaultLandingFrame = 4.0f;
            if (!game::isRam(fighter))
            {
                return kDefaultLandingFrame;
            }
            soModuleAccesser* accesser = fighter->m_moduleAccesser;
            if (!game::isRam(accesser))
            {
                return kDefaultLandingFrame;
            }
            float lf = extraConstFloat(accesser, kParamLandingFrame);
            return (lf >= 0.0f && lf <= 30.0f) ? lf : kDefaultLandingFrame;
        }

        void resetSlotEngine(SlotEngine& e)
        {
            e.active = false;
            e.partner = false;
            e.playerNo = -1;
            rarReset(e.rar);
            dacusReset(e.dacus);
            breverseReset(e.brev);
            floorhugReset(e.fh);
        }

#if TM_TEST_TELEMETRY
        void clearDebugSlot(int playerNo)
        {
            if (s_net != NULL && playerNo >= 0 && playerNo < kPPlusTechDebugSlots)
            {
                memset(&s_net->debug.slots[playerNo], 0, sizeof(s_net->debug.slots[playerNo]));
            }
        }
#else
        inline void clearDebugSlot(int) {}
#endif

        void clearAllTransient(bool countReset)
        {
            if (s_net == NULL)
            {
                return;
            }
#if TM_TEST_TELEMETRY
            if (countReset)
            {
                s_net->resetCount++;
            }
#else
            (void)countReset;
#endif
            for (int i = 0; i < game::kMaxTracked; i++)
            {
                resetSlotEngine(s_net->engines[i]);
            }
#if TM_TEST_TELEMETRY
            memset(&s_net->debug, 0, sizeof(s_net->debug));
            s_net->debug.magic = kPPlusTechDebugMagic;
            s_net->debug.version = kPPlusTechDebugVersion;
            s_net->debug.resetCount = s_net->resetCount;
#endif
        }

#if TM_TEST_TELEMETRY
        void mirrorToDebugSlot(int playerNo, const SlotEngine& e)
        {
            if (s_net == NULL || playerNo < 0 || playerNo >= kPPlusTechDebugSlots)
            {
                return;
            }
            PPlusTechDebugSlot& d = s_net->debug.slots[playerNo];

            // Engine 1: RAR
            d.rarAttempts = e.rar.attempts;
            d.rarBairCount = e.rar.successBairCount;
            memcpy(&d.rarOutcome, &e.rar.last.outcome, 12);

            // Engine 2: DACUS & Gatling
            memcpy(&d.dacusAttempts, &e.dacus.attempts, 12);
            memcpy(&d.dacusOutcome, &e.dacus.last.outcome, 4);
            memcpy(&d.dacusVxCarry, &e.dacus.last.vxCarry, 8);

            // Engine 3: B-Reverse & Wavebounce
            memcpy(&d.brevAttempts, &e.brev.attempts, 16);
            memcpy(&d.brevOutcome, &e.brev.last.outcome, 4);
            memcpy(&d.brevVxBefore, &e.brev.last.vxBefore, 12);

            // Engine 5: Floorhug / ASDI-Down & Crouch-Cancel
            memcpy(&d.fhHitCount, &e.fh.hitCount, 12);
            memcpy(&d.fhOutcome, &e.fh.last.outcome, 4);
            memcpy(&d.fhHitstunAtLanding, &e.fh.last.hitstunAtLanding, 6);
            d.fhTrueCounterPunish = e.fh.last.trueCounterPunish;
            d.fhPad = 0;
            memcpy(&d.fhEffectiveAsdiX, &e.fh.last.effectiveAsdiX, 12);
        }
#else
        inline void mirrorToDebugSlot(int, const SlotEngine&) {}
#endif

        const SlotEngine* activeEngine(int trackedSlot)
        {
            return (s_net != NULL && trackedSlot >= 0 && trackedSlot < game::kMaxTracked
                    && s_net->engines[trackedSlot].active)
                       ? &s_net->engines[trackedSlot]
                       : NULL;
        }
    }

    void pplusTechAttach()
    {
        freeNetPtr(s_net);
        s_net = allocNetArray<PPlusTechNet>(1);
        if (s_net != NULL)
        {
            clearAllTransient(false);
#if TM_TEST_TELEMETRY
            TM_LOG("pplus_tech: debug block at %08x\n", &s_net->debug);
#endif
        }
    }

    void pplusTechDetach()
    {
        clearAllTransient(false);
        freeNetPtr(s_net);
    }

    void pplusTechReset()
    {
        clearAllTransient(true);
    }

    void pplusTechFrame()
    {
        const ExtraFrameSnapshot* snap = extraFrameSnapshot();
        if (s_net == NULL || snap == NULL)
        {
            return;
        }
        const s32 f = snap->frame;
        if (snap->rewound)
        {
            clearAllTransient(true);
        }
#if TM_TEST_TELEMETRY
        s_net->debug.frame = static_cast<u32>(f >= 0 ? f : 0);
#endif

        bool slotChanged[game::kMaxTracked];
        bool anySlotChanged = false;
        for (int i = 0; i < game::kMaxTracked; i++)
        {
            slotChanged[i] = false;
            SlotEngine& e = s_net->engines[i];
            const ExtraSlotSnap& ss = snap->slots[i];
            if (!ss.valid || !ss.hasBody)
            {
                if (e.active)
                {
                    if (!e.partner)
                    {
                        clearDebugSlot(e.playerNo);
                    }
                    resetSlotEngine(e);
                    slotChanged[i] = true;
                    anySlotChanged = true;
                }
                continue;
            }

            const game::Tracked& t = *ss.tracked;
            if (!e.active || ss.identityChanged)
            {
                if (e.active && !e.partner)
                {
                    clearDebugSlot(e.playerNo);
                }
                resetSlotEngine(e);
                e.active = true;
                e.partner = t.partner;
                e.playerNo = t.playerNo;
                if (!t.partner)
                {
                    clearDebugSlot(t.playerNo);
                }
                slotChanged[i] = true;
                anySlotChanged = true;
            }
        }

        if (anySlotChanged)
        {
            for (int k = 0; k < game::kMaxTracked; k++)
            {
                SlotEngine& e = s_net->engines[k];
                if (!e.active)
                {
                    continue;
                }
                if (e.fh.attackerSlot >= 0 && e.fh.attackerSlot < game::kMaxTracked
                    && slotChanged[e.fh.attackerSlot])
                {
                    if (e.fh.phase == kFhPhasePunishWatch)
                    {
                        e.fh.phase = kFhPhaseIdle;
                    }
                    e.fh.attackerSlot = -1;
                }
            }
        }

        const u32 effOsdMask = ui::activeEffectiveOsdMask(main::settings());
        const bool postRarOsd = (effOsdMask & ui::kSugRar) != 0u;
        const bool postBRevOsd = (effOsdMask & ui::kSugBReverse) != 0u;

        for (int i = 0; i < game::kMaxTracked; i++)
        {
            const ExtraSlotSnap& ss = snap->slots[i];
            if (!ss.valid || !ss.hasBody)
            {
                continue;
            }
            SlotEngine& e = s_net->engines[i];
            const game::Tracked& t = *ss.tracked;
            const game::Body& body = ss.body;
            const soModuleEnumeration* m = ss.modules;

            float motionFrame = 0.0f;
            float motionRate = 0.0f;
            if (m != NULL && game::isRam(m->m_motionModule))
            {
                motionFrame = m->m_motionModule->getFrame();
                motionRate = m->m_motionModule->getRate();
            }
            const float cStickX = m != NULL ? instanceFloat(m, kLaCStickRelX) : 0.0f;
            const float cStickY = m != NULL ? instanceFloat(m, kLaCStickY) : 0.0f;
            const s32 raBasic1 = (m != NULL && t.cur.status == game::kStatusAttackDash) ? statusInt(m, kRaDacusFrame) : 0;
            const float landingFrame = readLandingFrame(t.fighter);

            // 1. RAR
            RarFrameInput& rarIn = s_net->scratch.rar;
            memset(&rarIn, 0, sizeof(rarIn));
            rarIn.frame = f;
            rarIn.status = t.cur.status;
            rarIn.motionKind = static_cast<s16>(body.motionKind);
            rarIn.hitstun = t.cur.hitstun;
            rarIn.airborne = t.cur.airborne;
            rarIn.outOfPlay = ss.outOfPlay;
            rarIn.lr = ss.lrSign;
            rarIn.vx = ss.vx;
            rarIn.eventCount = copySimpleStatusEvents(t, &rarIn.events[0].status, kRarMaxEvents);
            if (rarStep(e.rar, rarIn) && !t.partner && postRarOsd)
            {
                const RarResult& r = e.rar.last;
                int pct = static_cast<int>(r.momentumRetained * 100.0f + 0.5f);
                if (pct < 0) pct = 0;
                if (pct > 150) pct = 150;
                osd::Message* msg = NULL;
                if (r.outcome == kRarSuccessBair)
                {
                    if (r.bairDelay > 1u)
                    {
                        msg = osd::post(t.playerNo, osd::kIdRar, osd::kGreen, "RAR B-Air\nTurn %uf | B-Air f%u",
                                        static_cast<unsigned>(r.turnRunFrames), static_cast<unsigned>(r.bairDelay));
                    }
                    else
                    {
                        msg = osd::post(t.playerNo, osd::kIdRar, osd::kGreen, "RAR B-Air\nTurn %uf | %d%%",
                                        static_cast<unsigned>(r.turnRunFrames), pct);
                    }
                }
                else if (r.outcome == kRarSuccessJumpOnly)
                {
                    msg = osd::post(t.playerNo, osd::kIdRar, osd::kYellow, "RAR Jump\nTurn %uf | %d%%",
                                    static_cast<unsigned>(r.turnRunFrames), pct);
                }
                else if (r.outcome == kRarFailWrongAerial)
                {
                    msg = osd::post(t.playerNo, osd::kIdRar, osd::kRed, "RAR Wrong Aerial\nTurn %uf | %d%%",
                                    static_cast<unsigned>(r.turnRunFrames), pct);
                }
                else if (r.outcome == kRarFailWalkTurn)
                {
                    msg = osd::post(t.playerNo, osd::kIdRar, osd::kRed, "RAR Walk Turn\nTurned Late");
                }
                if (msg != NULL)
                {
                    osd::lineColor(msg, 1, osd::kWhite);
                }
            }

            // 2. DACUS & Gatling
            DacusFrameInput& dacusIn = s_net->scratch.dacus;
            memset(&dacusIn, 0, sizeof(dacusIn));
            dacusIn.frame = f;
            dacusIn.status = t.cur.status;
            dacusIn.hitlag = t.cur.hitlag;
            dacusIn.prevHitlag = t.prev.hitlag;
            dacusIn.hitstun = t.cur.hitstun;
            dacusIn.outOfPlay = ss.outOfPlay;
            dacusIn.hasLiveRaBasic1 = (t.cur.status == game::kStatusAttackDash) ? 1 : 0;
            dacusIn.raBasic1 = raBasic1;
            dacusIn.x = body.x;
            dacusIn.vx = ss.vx;
            dacusIn.stickY = body.stickY;
            dacusIn.cStickY = body.cStickY;
            dacusIn.buttons = body.buttons;
            dacusIn.triggerButtons = body.triggerButtons;
            dacusIn.eventCount = copySimpleStatusEvents(t, &dacusIn.events[0].status, kDacusMaxEvents);
            if (dacusStep(e.dacus, dacusIn) && !t.partner)
            {
                game::Technique dacusTech;
                if (dacusCoreToOsd(e.dacus.last, true, t.playerNo, static_cast<s8>(i), dacusTech))
                {
                    game::emitTechnique(dacusTech);
                }
            }

            // 3. B-Reverse & Wavebounce
            BReverseFrameInput& brevIn = s_net->scratch.brev;
            memset(&brevIn, 0, sizeof(brevIn));
            brevIn.frame = f;
            brevIn.status = t.cur.status;
            brevIn.hitstun = t.cur.hitstun;
            brevIn.airborne = t.cur.airborne;
            brevIn.outOfPlay = ss.outOfPlay;
            brevIn.laBasic55 = ss.laBasic55;
            brevIn.lr = ss.lrSign;
            brevIn.vx = ss.vx;
            brevIn.stickX = body.stickX;
            brevIn.eventCount = copySimpleStatusEvents(t, &brevIn.events[0].status, kBRevMaxEvents);
            bool brevDone = breverseStep(e.brev, brevIn);
            if (!t.partner && postBRevOsd)
            {
                const BReverseResult& br = e.brev.last;
                osd::Message* msg = NULL;
                if (brevDone)
                {
                    int pct = static_cast<int>(br.momentumRatio * 100.0f + 0.5f);
                    if (pct < 0) pct = 0;
                    if (pct > 150) pct = 150;
                    if (br.outcome == kBRevWavebounce)
                    {
                        msg = osd::post(t.playerNo, osd::kIdBReverse, osd::kGreen, "Wavebounce\n%d%% Speed", pct);
                    }
                    else if (br.outcome == kBRevBReverse)
                    {
                        if (pct > 0)
                        {
                            msg = osd::post(t.playerNo, osd::kIdBReverse, osd::kGreen, "B-Reverse\n%d%% Speed", pct);
                        }
                        else
                        {
                            msg = osd::post(t.playerNo, osd::kIdBReverse, osd::kGreen, "B-Reverse");
                        }
                    }
                    else if (br.outcome == kBRevTurnaroundB)
                    {
                        msg = osd::post(t.playerNo, osd::kIdBReverse, osd::kWhite, "Turnaround-B");
                    }
                    else if (br.outcome == kBRevNeutral && br.earlyFlickFrames > 0u)
                    {
                        msg = osd::post(t.playerNo, osd::kIdBReverse, osd::kRed, "B-Reverse\n%uf Early",
                                        static_cast<unsigned>(br.earlyFlickFrames));
                    }
                    else if (br.outcome == kBRevNeutral && br.lateFlickFrames > 0u)
                    {
                        msg = osd::post(t.playerNo, osd::kIdBReverse, osd::kRed, "B-Reverse\n+%uf Late",
                                        static_cast<unsigned>(br.lateFlickFrames));
                    }
                }
                else if (e.brev.lateFlickThisFrame != 0u && br.lateFlickFrames > 0u)
                {
                    msg = osd::post(t.playerNo, osd::kIdBReverse, osd::kRed, "B-Reverse\n+%uf Late",
                                    static_cast<unsigned>(br.lateFlickFrames));
                }
                if (msg != NULL)
                {
                    osd::lineColor(msg, 1, osd::kWhite);
                }
            }

            // 4. Floorhug / ASDI-Down & Crouch-Cancel
            FloorhugFrameInput& fhIn = s_net->scratch.fh;
            memset(&fhIn, 0, sizeof(fhIn));
            fhIn.frame = f;
            fhIn.status = t.cur.status;
            fhIn.hitlag = t.cur.hitlag;
            fhIn.prevHitlag = t.prev.hitlag;
            fhIn.hitstun = t.cur.hitstun;
            fhIn.prevHitstun = t.prev.hitstun;
            fhIn.airborne = t.cur.airborne;
            fhIn.actionable = t.cur.actionable;
            fhIn.hitReceived = t.cur.hitReceived;
            fhIn.shieldReceived = t.cur.shieldReceived;
            fhIn.hitDealt = ss.hitDealt;
            fhIn.hitDealtTarget = ss.hitDealtTarget;
            fhIn.attackerSlot = ss.attackerSlot;
            fhIn.outOfPlay = ss.outOfPlay;
            fhIn.lr = ss.lrSign;
            fhIn.stickX = body.stickX;
            fhIn.stickY = body.stickY;
            fhIn.cStickX = cStickX;
            fhIn.cStickY = cStickY;
            fhIn.motionFrame = motionFrame;
            fhIn.motionRate = motionRate;
            fhIn.landingFrame = landingFrame;
            fhIn.eventCount = copySimpleStatusEvents(t, &fhIn.events[0].status, kFhMaxEvents);
            for (int j = 0; j < game::kMaxTracked; j++)
            {
                const ExtraSlotSnap& os = snap->slots[j];
                if (j == i || !os.valid || !os.hasBody || os.tracked->entryId == t.entryId)
                {
                    continue;
                }
                const game::Tracked& ot = *os.tracked;
                if (fhIn.attackerCount < kFhMaxAttackers)
                {
                    FhAttackerView& av = fhIn.attackers[fhIn.attackerCount++];
                    av.slot = static_cast<s8>(j);
                    av.status = ot.cur.status;
                    av.hitlag = ot.cur.hitlag;
                    av.hitstun = ot.cur.hitstun;
                    av.actionable = ot.cur.actionable;
                    av.outOfPlay = os.outOfPlay;
                }
            }
            floorhugStep(e.fh, fhIn);

            if (!t.partner)
            {
                mirrorToDebugSlot(t.playerNo, e);
            }
        }
    }

    const RarState* pplusTechRar(int trackedSlot)
    {
        const SlotEngine* e = activeEngine(trackedSlot);
        return e != NULL ? &e->rar : NULL;
    }

    const DacusState* pplusTechDacus(int trackedSlot)
    {
        const SlotEngine* e = activeEngine(trackedSlot);
        return e != NULL ? &e->dacus : NULL;
    }

    const BReverseState* pplusTechBReverse(int trackedSlot)
    {
        const SlotEngine* e = activeEngine(trackedSlot);
        return e != NULL ? &e->brev : NULL;
    }

    const FootstoolAgtState* pplusTechFootstoolAgt(int)
    {
        return NULL;
    }

    const FloorhugState* pplusTechFloorhug(int trackedSlot)
    {
        const SlotEngine* e = activeEngine(trackedSlot);
        return e != NULL ? &e->fh : NULL;
    }

#if TM_TEST_TELEMETRY
    const PPlusTechDebugBlock* pplusTechDebugBlock()
    {
        return s_net != NULL ? &s_net->debug : NULL;
    }
#endif
}
}
