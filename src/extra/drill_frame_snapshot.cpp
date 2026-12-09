#include "extra/drill_frame_snapshot.h"

#include <so/so_module_accesser.h>
#include <string.h>

#include "extra/net_alloc.h"
#include "shared/game/mem.h"

namespace tm {
namespace extra {
    namespace {
        enum {
            kPosturePrevPos = 0x18,
            kPostureLr = 0x40,
            kLaStartTurnFrame = 55, // LA-Basic[55] (0x10000037): B-Reverse countdown
            kLaBasicAnalogLR = 77,  // LA-Basic[77] (0x1000004D): fresh analog L/R press >= 0.3
            kLaBasicLedgeGrabs = 79 // LA-Basic[79] (0x1000004F): consecutive ledge-grab counter
        };

        static ExtraFrameSnapshot* s_snap = NULL;
    }

    void extraFrameSnapshotAttach()
    {
        freeNetPtr(s_snap);
        s_snap = allocNetArray<ExtraFrameSnapshot>(1);
        if (s_snap != NULL)
        {
            s_snap->frame = game::kNoFrame;
            s_snap->prevFrame = game::kNoFrame;
            for (int i = 0; i < game::kMaxTracked; i++)
            {
                s_snap->prev[i].entryId = -1;
                s_snap->prev[i].playerNo = -1;
            }
        }
    }

    void extraFrameSnapshotDetach()
    {
        freeNetPtr(s_snap);
    }

    void extraFrameSnapshotReset()
    {
        if (s_snap == NULL)
        {
            return;
        }
        // Reset rewind tracking and clear live Fighter* pointers in slots/refs so
        // no dangling pointers survive fighter swaps or savestate restores, while
        // keeping prev* identity so same-fighter savestate reloads don't wipe stats.
        s_snap->prevFrame = game::kNoFrame;
        s_snap->rewound = false;
        s_snap->refCount = 0;
        memset(s_snap->refs, 0, sizeof(s_snap->refs));
        for (int i = 0; i < game::kMaxTracked; i++)
        {
            ExtraSlotSnap& ss = s_snap->slots[i];
            memset(&ss, 0, sizeof(ss));
            ss.ftKind = -1;
            ss.lr = 1.0f;
            ss.lrSign = 1.0f;
            ss.hitDealtTarget = -1;
            ss.attackerSlot = -1;
        }
    }

    void extraFrameSnapshotCapture()
    {
        ExtraFrameSnapshot* snap = s_snap;
        if (snap == NULL)
        {
            return;
        }
        const s32 f = game::trackerFrame();
        snap->rewound = (snap->prevFrame != game::kNoFrame && f <= snap->prevFrame);
        snap->frame = f;
        snap->prevFrame = f;
        snap->refCount = game::listFighters(snap->refs, game::kMaxFighters);
        snap->anyIdentityChanged = false;

        for (int i = 0; i < game::kMaxTracked; i++)
        {
            ExtraSlotSnap& ss = snap->slots[i];
            memset(&ss, 0, sizeof(ss));
            ss.ftKind = -1;
            ss.lr = 1.0f;
            ss.lrSign = 1.0f;
            ss.hitDealtTarget = -1;
            ss.attackerSlot = -1;

            const game::Tracked* t = game::tracked(i);
            ss.rawTracked = t;
            const bool valid = (t != NULL && t->used && t->cur.frame == f && game::isRam(t->fighter));
            ss.valid = valid;

            ExtraSlotIdentity& prev = snap->prev[i];
            bool changed = false;
            if (!valid)
            {
                if (prev.valid)
                {
                    changed = true;
                    memset(&prev, 0, sizeof(prev));
                    prev.entryId = -1;
                    prev.playerNo = -1;
                }
            }
            else if (!prev.valid || prev.fighter != t->fighter || prev.entryId != t->entryId
                     || prev.taskId != t->taskId || prev.playerNo != t->playerNo || prev.partner != t->partner)
            {
                changed = true;
                prev.valid = true;
                prev.partner = t->partner;
                prev.playerNo = t->playerNo;
                prev.fighter = t->fighter;
                prev.entryId = t->entryId;
                prev.taskId = t->taskId;
            }
            ss.identityChanged = changed;
            if (changed)
            {
                snap->anyIdentityChanged = true;
            }

            if (!valid)
            {
                continue;
            }

            ss.tracked = t;
            const soModuleEnumeration* m = game::fighterModules(t->fighter);
            ss.modules = m;
            ss.work = (m != NULL && game::isRam(m->m_workManageModule)) ? m->m_workManageModule : NULL;
            ss.hasBody = game::readBody(t->fighter, ss.body);
            ss.ftKind = game::fighterKind(t->entryId, t->partner);
            ss.outOfPlay = game::outOfPlay(t->cur.status, true) ? 1 : 0;

            for (int k = 0; k < snap->refCount; k++)
            {
                if (snap->refs[k].entryId == t->entryId)
                {
                    ss.damage = game::damage(snap->refs[k]);
                    break;
                }
            }

            if (ss.hasBody)
            {
                const void* posture = m->m_postureModule;
                ss.vx = ss.body.x - floatAt(posture, kPosturePrevPos);
                ss.lr = floatAt(posture, kPostureLr);
                ss.lrSign = ss.lr < 0.0f ? -1.0f : 1.0f;
            }
            if (m != NULL)
            {
                ss.laBasic55 = game::instanceInt(m, kLaStartTurnFrame);
                ss.laBasic77 = game::instanceInt(m, kLaBasicAnalogLR);
                s32 grabs = game::instanceInt(m, kLaBasicLedgeGrabs);
                ss.ledgeGrabs = static_cast<u8>(grabs > 0 ? (grabs > 255 ? 255 : grabs) : 0);
            }

            if (t->lastDealt.frame == f && !t->lastDealt.shield)
            {
                ss.hitDealt = 1;
                ss.hitDealtTarget = t->lastDealt.other;
            }
            if (t->lastReceived.frame == f && !t->lastReceived.shield)
            {
                ss.attackerSlot = t->lastReceived.other;
            }
        }
    }

    const ExtraFrameSnapshot* extraFrameSnapshot()
    {
        return s_snap;
    }

    u8 copySimpleStatusEvents(const game::Tracked& t, s16* dstPairs, int maxEv)
    {
        int n = static_cast<int>(t.eventCount);
        if (n > game::kMaxEvents)
        {
            n = game::kMaxEvents;
        }
        if (n > maxEv)
        {
            n = maxEv;
        }
        for (int k = 0; k < n; k++)
        {
            dstPairs[2 * k] = t.events[k].status;
            dstPairs[2 * k + 1] = t.events[k].prev;
        }
        return static_cast<u8>(n);
    }

    u8 copyMotionStatusEvents(const game::Tracked& t, s16* dstTriples, int maxEv)
    {
        int n = static_cast<int>(t.eventCount);
        if (n > game::kMaxEvents)
        {
            n = game::kMaxEvents;
        }
        if (n > maxEv)
        {
            n = maxEv;
        }
        for (int k = 0; k < n; k++)
        {
            dstTriples[3 * k] = t.events[k].status;
            dstTriples[3 * k + 1] = t.events[k].prev;
            dstTriples[3 * k + 2] = t.events[k].motionKind;
        }
        return static_cast<u8>(n);
    }
}
}
