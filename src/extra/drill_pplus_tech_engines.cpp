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
            kLaAgtChainCount = 81,    // LA-Basic[81]: P+ AGT chain counter
            kLaTauntLockout = 82,     // LA-Basic[82]: P+ footstool taunt lockout timer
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
            FootstoolAgtState fa;
            FloorhugState fh;
        };

        struct PPlusTechNet {
            SlotEngine engines[game::kMaxTracked];
            union {
                RarFrameInput rar;
                DacusFrameInput dacus;
                BReverseFrameInput brev;
                FootstoolAgtFrameInput fa;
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
            footstoolAgtReset(e.fa);
            floorhugReset(e.fh);
        }

        u32 statusFlagWord(const soModuleEnumeration* m, u32 wordIdx)
        {
            if (m == NULL || !game::isRam(m->m_workManageModule))
            {
                return 0u;
            }
            const void* sw = reinterpret_cast<const void*>(game::wordAt(m->m_workManageModule, kWorkStatus));
            if (!game::isRam(sw))
            {
                return 0u;
            }
            const u32* flags = reinterpret_cast<const u32*>(game::wordAt(sw, 0x1Cu));
            u32 count = game::wordAt(sw, 0x20u);
            return (game::isRam(flags) && wordIdx < count) ? flags[wordIdx] : 0u;
        }

        void copyFaEvents(const game::Tracked& t, FaEvent* dst, u8 evN)
        {
            for (int k = 0; k < evN; k++)
            {
                dst[k].status = t.events[k].status;
                dst[k].prev = t.events[k].prev;
                dst[k].flags = t.events[k].flags;
            }
        }

#if TM_TEST_TELEMETRY
        void clearDebugSlot(PPlusTechNet& net, int playerNo)
        {
            if (playerNo >= 0 && playerNo < kPPlusTechDebugSlots)
            {
                memset(&net.debug.slots[playerNo], 0, sizeof(net.debug.slots[playerNo]));
            }
        }
#else
        inline void clearDebugSlot(PPlusTechNet&, int) {}
#endif

        void clearAllTransient(PPlusTechNet* const net, bool countReset)
        {
            if (net == NULL)
            {
                return;
            }
#if TM_TEST_TELEMETRY
            if (countReset)
            {
                net->resetCount++;
            }
#else
            (void)countReset;
#endif
            for (int i = 0; i < game::kMaxTracked; i++)
            {
                resetSlotEngine(net->engines[i]);
            }
#if TM_TEST_TELEMETRY
            memset(&net->debug, 0, sizeof(net->debug));
            net->debug.magic = kPPlusTechDebugMagic;
            net->debug.version = kPPlusTechDebugVersion;
            net->debug.resetCount = net->resetCount;
#endif
        }

#if TM_TEST_TELEMETRY
        void mirrorToDebugSlot(PPlusTechNet& net, int playerNo, const SlotEngine& e)
        {
            if (playerNo < 0 || playerNo >= kPPlusTechDebugSlots)
            {
                return;
            }
            PPlusTechDebugSlot& d = net.debug.slots[playerNo];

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

            // Engine 4: Footstool & Lock + AGT
            d.footstoolCount = e.fa.footstoolCount;
            d.footstoolLockCount = e.fa.lockCount;
            d.agtCount = e.fa.agtCount;
            d.agtGroundedCount = e.fa.groundedGlideTossCount;
            d.footstoolOutcome = e.fa.lastFootstool.outcome;
            d.footstoolShortHop = e.fa.lastFootstool.shortHop;
            d.footstoolVictimTeched = e.fa.lastFootstool.victimTeched;
            d.footstoolLockHit = e.fa.lastFootstool.footstoolLockHit;
            d.footstoolTauntLockout = e.fa.lastFootstool.tauntLockoutFrames;
            d.agtCurrentChain = static_cast<s16>(e.fa.currentAgtChain);
            d.agtIsAerial = e.fa.lastAgt.isAerial;
            d.agtThrowFrame = e.fa.lastAgt.throwFrame;
            d.agtLastChainCount = static_cast<u8>(e.fa.lastAgt.agtChainCount);
            d.agtChainResetCount = static_cast<u8>(e.fa.agtChainResetCount);
            d.agtVxCarry = e.fa.lastAgt.vxCarry;
            d.agtVyCarry = e.fa.lastAgt.vyCarry;
            d.footstoolFailLockoutCount = e.fa.failLockoutCount;

            // Engine 5: Floorhug / ASDI-Down & Crouch-Cancel
            memcpy(&d.fhHitCount, &e.fh.hitCount, 12);
            memcpy(&d.fhOutcome, &e.fh.last.outcome, 4);
            memcpy(&d.fhHitstunAtLanding, &e.fh.last.hitstunAtLanding, 6);
            d.fhTrueCounterPunish = e.fh.last.trueCounterPunish;
            d.fhPad = 0;
            memcpy(&d.fhEffectiveAsdiX, &e.fh.last.effectiveAsdiX, 12);
        }
#else
        inline void mirrorToDebugSlot(PPlusTechNet&, int, const SlotEngine&) {}
#endif

        const SlotEngine* activeEngine(int trackedSlot)
        {
            PPlusTechNet* const net = s_net;
            return (net != NULL && trackedSlot >= 0 && trackedSlot < game::kMaxTracked
                    && net->engines[trackedSlot].active)
                       ? &net->engines[trackedSlot]
                       : NULL;
        }
    }

    void pplusTechAttach()
    {
        freeNetPtr(s_net);
        PPlusTechNet* const net = allocNetArray<PPlusTechNet>(1);
        s_net = net;
        if (net != NULL)
        {
            clearAllTransient(net, false);
#if TM_TEST_TELEMETRY
            TM_LOG("pplus_tech: debug block at %08x\n", &net->debug);
#endif
        }
    }

    void pplusTechDetach()
    {
        clearAllTransient(s_net, false);
        freeNetPtr(s_net);
    }

    void pplusTechReset()
    {
        clearAllTransient(s_net, true);
    }

    void pplusTechFrame()
    {
        PPlusTechNet* const net = s_net;
        const ExtraFrameSnapshot* snap = extraFrameSnapshot();
        if (net == NULL || snap == NULL)
        {
            return;
        }
        const s32 f = snap->frame;
        if (snap->rewound)
        {
            clearAllTransient(net, true);
        }
#if TM_TEST_TELEMETRY
        net->debug.frame = static_cast<u32>(f >= 0 ? f : 0);
#endif

        bool slotChanged[game::kMaxTracked];
        bool anySlotChanged = false;
        for (int i = 0; i < game::kMaxTracked; i++)
        {
            slotChanged[i] = false;
            SlotEngine& e = net->engines[i];
            const ExtraSlotSnap& ss = snap->slots[i];
            if (!ss.valid || !ss.hasBody)
            {
                if (e.active)
                {
                    if (!e.partner)
                    {
                        clearDebugSlot(*net, e.playerNo);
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
                    clearDebugSlot(*net, e.playerNo);
                }
                resetSlotEngine(e);
                e.active = true;
                e.partner = t.partner;
                e.playerNo = t.playerNo;
                if (!t.partner)
                {
                    clearDebugSlot(*net, t.playerNo);
                }
                slotChanged[i] = true;
                anySlotChanged = true;
            }
        }

        if (anySlotChanged)
        {
            for (int k = 0; k < game::kMaxTracked; k++)
            {
                SlotEngine& e = net->engines[k];
                if (!e.active)
                {
                    continue;
                }
                if (e.fa.watchingVictim && e.fa.watchVictimSlot >= 0
                    && e.fa.watchVictimSlot < game::kMaxTracked && slotChanged[e.fa.watchVictimSlot])
                {
                    e.fa.watchingVictim = 0;
                    e.fa.watchVictimSlot = -1;
                    e.fa.victimWasDown = 0;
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
            SlotEngine& e = net->engines[i];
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
            const s32 laBasic81 = m != NULL ? workInt(m, kWorkInstance, kLaAgtChainCount) : 0;
            const s32 laBasic82 = m != NULL ? workInt(m, kWorkInstance, kLaTauntLockout) : 0;
            const s32 raBasic1 = (m != NULL && t.cur.status == game::kStatusAttackDash) ? statusInt(m, kRaDacusFrame) : 0;
            const u32 raFlag0 = m != NULL ? statusFlagWord(m, 0) : 0u;
            const float landingFrame = readLandingFrame(t.fighter);
            const u8 evN = t.eventCount < game::kMaxEvents ? t.eventCount : static_cast<u8>(game::kMaxEvents);

            // 1. RAR
            RarFrameInput& rarIn = net->scratch.rar;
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
                float rawPct = r.momentumRetained * 100.0f + 0.5f;
                int pct = (rawPct > 0.0f) ? (rawPct >= 150.0f ? 150 : static_cast<int>(rawPct)) : 0;
                osd::Message* msg = NULL;
                const bool missesOnly = (main::settings().osdPresets.flags & main::kOsdFlagMissesOnly) != 0;
                if (r.outcome == kRarSuccessBair && !missesOnly)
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
            DacusFrameInput& dacusIn = net->scratch.dacus;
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
            BReverseFrameInput& brevIn = net->scratch.brev;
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
                    float rawPct = br.momentumRatio * 100.0f + 0.5f;
                    int pct = (rawPct > 0.0f) ? (rawPct >= 150.0f ? 150 : static_cast<int>(rawPct)) : 0;
                    const bool missesOnly = (main::settings().osdPresets.flags & main::kOsdFlagMissesOnly) != 0;
                    if (br.outcome == kBRevWavebounce && !missesOnly)
                    {
                        msg = osd::post(t.playerNo, osd::kIdBReverse, osd::kGreen, "Wavebounce\n%d%% Speed", pct);
                    }
                    else if (br.outcome == kBRevBReverse && !missesOnly)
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

            // 4. Footstool & Lock + AGT
            FootstoolAgtFrameInput& faIn = net->scratch.fa;
            memset(&faIn, 0, sizeof(faIn));
            faIn.frame = f;
            faIn.selfSlot = static_cast<s8>(i);
            faIn.status = t.cur.status;
            faIn.hitstun = t.cur.hitstun;
            faIn.airborne = t.cur.airborne;
            faIn.outOfPlay = ss.outOfPlay;
            faIn.attackActive = t.cur.attackActive;
            faIn.hitDealt = ss.hitDealt;
            faIn.hitDealtTarget = ss.hitDealtTarget;
            faIn.x = body.x;
            faIn.y = body.y;
            faIn.vx = ss.vx;
            faIn.vy = body.vy;
            faIn.buttons = body.buttons;
            faIn.triggerButtons = body.triggerButtons;
            faIn.statusFlags0 = raFlag0;
            faIn.laBasic81 = laBasic81;
            faIn.laBasic82 = laBasic82;
            faIn.eventCount = evN < kFaMaxEvents ? evN : static_cast<u8>(kFaMaxEvents);
            copyFaEvents(t, faIn.events, faIn.eventCount);
            for (int j = 0; j < game::kMaxTracked; j++)
            {
                const ExtraSlotSnap& os = snap->slots[j];
                if (j == i || !os.valid || !os.hasBody || os.tracked->entryId == t.entryId)
                {
                    continue;
                }
                const game::Tracked& ot = *os.tracked;
                if (faIn.opponentCount < kFaMaxOpponents)
                {
                    FaOpponentView& ov = faIn.opponents[faIn.opponentCount++];
                    ov.slot = static_cast<s8>(j);
                    ov.status = ot.cur.status;
                    ov.prevStatus = ot.prev.status;
                    ov.airborne = ot.cur.airborne;
                    ov.outOfPlay = os.outOfPlay;
                    ov.hitReceived = ot.cur.hitReceived;
                    ov.shieldReceived = ot.cur.shieldReceived;
                    ov.lastReceivedOther = (ot.lastReceived.frame == f) ? ot.lastReceived.other : -1;
                    ov.x = os.body.x;
                    ov.y = os.body.y;
                    u8 oevN = ot.eventCount < kFaMaxEvents ? ot.eventCount : static_cast<u8>(kFaMaxEvents);
                    ov.eventCount = oevN;
                    copyFaEvents(ot, ov.events, oevN);
                }
            }
            footstoolAgtStep(e.fa, faIn);

            // 5. Floorhug / ASDI-Down & Crouch-Cancel
            FloorhugFrameInput& fhIn = net->scratch.fh;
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
                mirrorToDebugSlot(*net, t.playerNo, e);
            }
        }
    }

    const FootstoolAgtState* pplusTechFootstoolAgt(int trackedSlot)
    {
        const SlotEngine* e = activeEngine(trackedSlot);
        return e != NULL ? &e->fa : NULL;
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
