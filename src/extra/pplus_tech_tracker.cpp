#include "extra/pplus_tech_tracker.h"

#include <so/work/so_work_manage_module_impl.h>
#include <string.h>

#include "extra/drill_frame_snapshot.h"
#include "extra/net_alloc.h"
#include "main/game/tracker.h"
#include "main/settings.h"
#include "main/ui/osd.h"
#include "main/ui/suggested_osds.h"
#include "shared/log.h"

namespace tm {
namespace extra {
    namespace {
        struct TechTrackerNet {
#if TM_TEST_TELEMETRY
            TechTrackerBlock block;
#else
            TechSlotStats slots[kTechTrackerMaxPlayers];
#endif
            TechWatch watches[game::kMaxTracked];
#if TM_TEST_TELEMETRY
            u32 resetCount;
#endif
        };

        TechTrackerNet* s_net = NULL;

        inline TechSlotStats* netSlots(TechTrackerNet& net)
        {
#if TM_TEST_TELEMETRY
            return net.block.slots;
#else
            return net.slots;
#endif
        }

        void resetAll(TechTrackerNet* const net, bool countReset)
        {
            if (net == NULL)
            {
                return;
            }
            for (int i = 0; i < game::kMaxTracked; i++)
            {
                techWatchReset(net->watches[i]);
            }
#if TM_TEST_TELEMETRY
            if (countReset)
            {
                net->resetCount++;
            }
            memset(&net->block, 0, sizeof(net->block));
            net->block.magic = kTechTrackerMagic;
            net->block.version = kTechTrackerVersion;
            net->block.resetCount = net->resetCount;
#else
            (void)countReset;
            memset(net->slots, 0, sizeof(net->slots));
#endif
            TechSlotStats* slots = netSlots(*net);
            for (int p = 0; p < kTechTrackerMaxPlayers; p++)
            {
                techSlotStatsReset(slots[p]);
            }
        }
    }

    void techTrackerAttach()
    {
        freeNetPtr(s_net);
        TechTrackerNet* const net = allocNetArray<TechTrackerNet>(1);
        s_net = net;
        if (net == NULL)
        {
            return;
        }
        resetAll(net, false);
#if TM_TEST_TELEMETRY
        TM_LOG("tech_tracker: debug block at %08x\n", &net->block);
#endif
    }

    void techTrackerDetach()
    {
        resetAll(s_net, false);
        freeNetPtr(s_net);
    }

    void techTrackerReset()
    {
        resetAll(s_net, true);
    }

    void techTrackerFrame()
    {
        TechTrackerNet* const net = s_net;
        const ExtraFrameSnapshot* snap = extraFrameSnapshot();
        if (net == NULL || snap == NULL)
        {
            return;
        }
        const s32 f = snap->frame;
        if (snap->rewound)
        {
            resetAll(net, true);
        }
#if TM_TEST_TELEMETRY
        net->block.frame = static_cast<u32>(f >= 0 ? f : 0);
#endif

        const u32 effOsdMask = ui::activeEffectiveOsdMask(main::settings());
        const bool postOsd = (effOsdMask & ui::kSugTechTracker) != 0u;

        for (int i = 0; i < game::kMaxTracked; i++)
        {
            const ExtraSlotSnap& ss = snap->slots[i];
            if (!ss.valid)
            {
                continue;
            }
            const game::Tracked* t = ss.tracked;
            if (!techTrackerEligibleSlot(t->used, t->partner, t->playerNo))
            {
                continue;
            }
            const int ftKind = ss.ftKind;
            const FighterTechDef* def = NULL;
            const u32 techId = findFighterTechDef(ftKind, def);
            if (techId == 0 || def == NULL)
            {
                continue;
            }

            TechFrameInput in;
            memset(&in, 0, sizeof(in));
            in.frame = f;
            in.ftKind = ftKind;
            in.status = t->cur.status;
            in.motionKind = ss.hasBody ? static_cast<s16>(ss.body.motionKind) : -1;
            in.hitstun = t->cur.hitstun;
            in.airborne = t->cur.airborne;
            in.outOfPlay = ss.outOfPlay;
            in.lr = ss.lrSign;
            in.laBasic55 = ss.laBasic55;
            if (def->laBit != 0 && ss.work != NULL)
            {
                in.laBitActive = ss.work->isFlag(0x12000000u | def->laBit) ? 1 : 0;
            }
            in.eventCount = copyMotionStatusEvents(*t, &in.events[0].status, kTechTrackerMaxEvents);

            const char* label = NULL;
            TechSlotStats& stats = netSlots(*net)[t->playerNo];
            if (stepFighterTechDef(in, techId, def, net->watches[i], stats, label) && postOsd && label != NULL)
            {
                // Suppress duplicate OSD posts for universal techs when their dedicated OSD is also active.
                u32 dupBit = 0u;
                if (def->techKind == kTechWaveland) dupBit = ui::kSugWavedash;
                else if (def->techKind == kTechRar) dupBit = ui::kSugRar;
                else if (def->techKind == kTechBReverse) dupBit = ui::kSugBReverse;
                else if (def->techKind == kTechDacus) dupBit = ui::kSugBoostGrab;
                if ((dupBit == 0u || (effOsdMask & dupBit) == 0u)
                    && (main::settings().osdPresets.flags & main::kOsdFlagMissesOnly) == 0u)
                {
                    osd::post(t->playerNo, osd::kIdPPlusTech, osd::kGreen, "%s\nCount: %u", label, stats.successes);
                    stats.osdPosted++;
                }
            }
        }
    }

    const char* techTrackerHumanFighterLabel()
    {
        const ExtraFrameSnapshot* snap = extraFrameSnapshot();
        if (snap == NULL)
        {
            return NULL;
        }
        for (int i = 0; i < game::kMaxTracked; i++)
        {
            const ExtraSlotSnap& ss = snap->slots[i];
            if (!ss.valid || ss.tracked == NULL || ss.tracked->cpu || ss.tracked->partner)
            {
                continue;
            }
            const FighterTechDef* def = NULL;
            if (findFighterTechDef(ss.ftKind, def) != 0u && def != NULL && isCharacterSpecificTech(def->techKind))
            {
                return def->label;
            }
            return NULL;
        }
        return NULL;
    }

#if TM_TEST_TELEMETRY
    const TechTrackerBlock* techTrackerBlock()
    {
        return s_net != NULL ? &s_net->block : NULL;
    }
#endif
}
}
