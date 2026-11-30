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

        void resetAll(bool countReset)
        {
            if (s_net == NULL)
            {
                return;
            }
            for (int i = 0; i < game::kMaxTracked; i++)
            {
                techWatchReset(s_net->watches[i]);
            }
#if TM_TEST_TELEMETRY
            if (countReset)
            {
                s_net->resetCount++;
            }
            memset(&s_net->block, 0, sizeof(s_net->block));
            s_net->block.magic = kTechTrackerMagic;
            s_net->block.version = kTechTrackerVersion;
            s_net->block.resetCount = s_net->resetCount;
#else
            (void)countReset;
            memset(s_net->slots, 0, sizeof(s_net->slots));
#endif
            TechSlotStats* slots = netSlots(*s_net);
            for (int p = 0; p < kTechTrackerMaxPlayers; p++)
            {
                techSlotStatsReset(slots[p]);
            }
        }
    }

    void techTrackerAttach()
    {
        freeNetPtr(s_net);
        s_net = allocNetArray<TechTrackerNet>(1);
        if (s_net == NULL)
        {
            return;
        }
        resetAll(false);
#if TM_TEST_TELEMETRY
        TM_LOG("tech_tracker: debug block at %08x\n", &s_net->block);
#endif
    }

    void techTrackerDetach()
    {
        resetAll(false);
        freeNetPtr(s_net);
    }

    void techTrackerReset()
    {
        resetAll(true);
    }

    void techTrackerFrame()
    {
        const ExtraFrameSnapshot* snap = extraFrameSnapshot();
        if (s_net == NULL || snap == NULL)
        {
            return;
        }
        const s32 f = snap->frame;
        if (snap->rewound)
        {
            resetAll(true);
        }
#if TM_TEST_TELEMETRY
        s_net->block.frame = static_cast<u32>(f >= 0 ? f : 0);
#endif

        const bool postOsd = (ui::activeEffectiveOsdMask(main::settings()) & ui::kSugTechTracker) != 0u;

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
            TechSlotStats& stats = netSlots(*s_net)[t->playerNo];
            if (stepFighterTechDef(in, techId, def, s_net->watches[i], stats, label) && postOsd && label != NULL)
            if (main::settings().osdPresets.missesOnly == 0)
            {
                osd::post(t->playerNo, osd::kIdPPlusTech, osd::kGreen, "%s\nCount: %u", label, stats.successes);
                stats.osdPosted++;
            }
        }
    }

#if TM_TEST_TELEMETRY
    const TechTrackerBlock* techTrackerBlock()
    {
        return s_net != NULL ? &s_net->block : NULL;
    }
#endif
}
}
