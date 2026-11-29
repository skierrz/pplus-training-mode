#pragma once

#include <types.h>

#include "main/game/body.h"
#include "main/game/fighters.h"
#include "main/game/tracker.h"

class soModuleEnumeration;
class soWorkManageModule;

// Shared per-frame fighter snapshot captured once at the top of extra/module.cpp
// onFrame() in Heaps::Network so all drill engines, challenge backends, and tech
// observers consume one consistent read of tracker, body, posture, FighterRef,
// and common LA work variables without redundant per-engine traversals.
namespace tm {
namespace extra {
    struct ExtraSlotSnap {
        const game::Tracked* rawTracked; // direct game::tracked(i) (may have cur.frame != frame)
        const game::Tracked* tracked;    // non-NULL only when valid == true
        const soModuleEnumeration* modules;
        soWorkManageModule* work;
        game::Body body;
        bool valid;           // rawTracked != NULL && used && cur.frame == frame && isRam(fighter)
        bool hasBody;         // game::readBody() succeeded (implies valid postureModule)
        bool identityChanged; // fighter/entryId/taskId/playerNo/partner or validity changed vs prev frame
        int ftKind;
        float damage;
        float vx;
        float lr;     // raw posture facing (1.0f if unavailable)
        float lrSign; // -1.0f if lr < 0.0f else +1.0f
        s32 laBasic55;
        s32 laBasic77;
        u8 ledgeGrabs;
        u8 outOfPlay;
        u8 hitDealt;
        s8 hitDealtTarget;
        s8 attackerSlot;
    };

    struct ExtraSlotIdentity {
        bool valid;
        bool partner;
        s8 playerNo;
        const Fighter* fighter;
        s32 entryId;
        u32 taskId;
    };

    struct ExtraFrameSnapshot {
        s32 frame;
        s32 prevFrame;
        bool rewound; // prevFrame != kNoFrame && frame <= prevFrame
        bool anyIdentityChanged;
        int refCount;
        game::FighterRef refs[game::kMaxFighters];
        ExtraSlotSnap slots[game::kMaxTracked];
        ExtraSlotIdentity prev[game::kMaxTracked];
    };

    void extraFrameSnapshotAttach();
    void extraFrameSnapshotDetach();
    void extraFrameSnapshotReset();
    void extraFrameSnapshotCapture();
    const ExtraFrameSnapshot* extraFrameSnapshot();

    // Shared compact status-event copy helpers for pure core input structs.
    // `dstPairs` receives [status, prev] s16 pairs; `dstTriples` receives
    // [status, prev, motionKind] s16 triples. Returns the copied event count.
    u8 copySimpleStatusEvents(const game::Tracked& t, s16* dstPairs, int maxEv);
    u8 copyMotionStatusEvents(const game::Tracked& t, s16* dstTriples, int maxEv);
}
}
