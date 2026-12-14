#include "extra/movement_fx.h"

#include <ec/ec_mgr.h>
#include <ef/ef_id.h>
#include <mt/mt_vector.h>
#include <string.h>

#include "extra/auto_fade.h"
#include "extra/drill_frame_snapshot.h"
#include "extra/net_alloc.h"
#include "extra/movement_fx_core.h"
#include "main/game/body.h"
#include "main/game/fighters.h"
#include "main/game/match.h"
#include "main/game/tracker.h"
#include "main/settings.h"
#include "shared/game/mem.h"
#include "shared/log.h"
#include "shared/telemetry.h"

namespace tm {
namespace extra {
    namespace {
#if TM_TEST_TELEMETRY
        enum {
            kDebugMagic = 0x544D5453u, // "TMTS"
            kDebugVersion = 1
        };

        struct MovementFxDebugBlock {
            u32 magic;          // 0x00 "TMTS"
            u32 version;        // 0x04
            u32 frame;          // 0x08
            u8 mode;            // 0x0C
            s8 lastPlayer;      // 0x0D
            u8 lastCue;         // 0x0E
            u8 pad;             // 0x0F
            u32 wavedashSparks; // 0x10
            u32 shorthopSparks; // 0x14
            u32 lastEffectId;   // 0x18
            u32 lastHandle;     // 0x1C
            s32 lastFrame;      // 0x20
        };
#endif

        struct MovementFxNet {
            MovementFxSlot slots[game::kMaxFighters];
#if TM_TEST_TELEMETRY
            MovementFxDebugBlock debug;
#endif
        };

        MovementFxNet* s_net = NULL;
        MovementFxNet s_netBuf;
        s32 s_prevFrame = kTsNoFrame;

        // Spawns a strictly non-looping (emitLife != 0xFFFF) native ef_common burst
        // in world space via g_ecMgr->setEffect (direct RSBE01.lst symbol,
        // zero vtable dispatch). Every style in resolveMovementFxEffect() uses
        // finite BREFF emitters verified in P+ 3.2.1 COMMON3.PAC that self-terminate
        // and roll back atomically with Heaps::Effect / g_ecMgr on savestate load,
        // so we intentionally never call killEffect on saved/recycled handles.
        void spawnCueEffect(MovementFxNet& net, const ExtraSlotSnap& ss, int p, u8 cue, s32 frame)
        {
            if (ss.outOfPlay != 0 || !ss.hasBody || !game::isRam(g_ecMgr))
            {
                return;
            }
            MovementFxEffectSpec sp = resolveMovementFxEffect(cue, main::settings().osdPresets.movementFxStyle);
            EfID efId = static_cast<EfID>(sp.effectId);
            Vec3f pos(ss.body.x, ss.body.y + sp.yOff, 0.0f);
            Vec3f rot(0.0f, 0.0f, 0.0f);
            Vec3f scl(sp.scale, sp.scale, sp.scale);
            u32 handle = g_ecMgr->setEffect(efId, &pos, &rot, &scl);
#if TM_TEST_TELEMETRY
            net.debug.lastPlayer = static_cast<s8>(p);
            net.debug.lastCue = cue;
            net.debug.lastEffectId = static_cast<u32>(efId);
            net.debug.lastHandle = handle;
            net.debug.lastFrame = frame;
            if (cue == kMovementFxPerfectWavedash)
            {
                net.debug.wavedashSparks++;
            }
            else if (cue == kMovementFxShorthop)
            {
                net.debug.shorthopSparks++;
            }
#else
            (void)net;
            (void)p;
            (void)frame;
            (void)handle;
#endif
        }
#pragma dont_inline on
        void resetAllSlots(MovementFxNet* const net)
        {
            if (net == NULL)
            {
                return;
            }
            for (int i = 0; i < game::kMaxFighters; i++)
            {
                movementFxResetSlot(net->slots[i]);
            }
        }
#pragma dont_inline reset
    }

    void movementFxReset()
    {
        s_prevFrame = kTsNoFrame;
        resetAllSlots(s_net);
    }

    void movementFxAttach()
    {
        memset(&s_netBuf, 0, sizeof(s_netBuf));
        MovementFxNet* const net = &s_netBuf;
        s_net = net;
        s_prevFrame = kTsNoFrame;
        if (net == NULL)
        {
            return;
        }
#if TM_TEST_TELEMETRY
        net->debug.magic = kDebugMagic;
        net->debug.version = kDebugVersion;
        net->debug.lastPlayer = -1;
        net->debug.lastFrame = kTsNoFrame;
#endif
        resetAllSlots(net);
#if TM_TEST_TELEMETRY
        TM_LOG("tech_sparkle: debug block at %08x\n", &net->debug);
#endif
    }

    void movementFxDetach()
    {
        s_prevFrame = kTsNoFrame;
        s_net = NULL;
    }

    void movementFxFrame()
    {
        MovementFxNet* const net = s_net;
        const ExtraFrameSnapshot* snap = extraFrameSnapshot();
        if (snap == NULL || net == NULL)
        {
            return;
        }
        const game::MatchState& match = game::matchState();
        u8 mode = main::settings().osd.movementFx;
        s32 f = snap->frame;
#if TM_TEST_TELEMETRY
        net->debug.frame = static_cast<u32>(f >= 0 ? f : 0);
        net->debug.mode = mode;
#endif

        if (!match.running || mode == main::kMovementFxOff)
        {
            s_prevFrame = kTsNoFrame;
            resetAllSlots(net);
            return;
        }
        if (match.paused)
        {
            return;
        }
        if (s_prevFrame != kTsNoFrame)
        {
            if (f < s_prevFrame)
            {
                resetAllSlots(net);
            }
            else if (f == s_prevFrame)
            {
                return;
            }
        }
        s_prevFrame = f;

        for (int i = 0; i < game::kMaxTracked; i++)
        {
            const ExtraSlotSnap& ss = snap->slots[i];
            if (!ss.valid || ss.tracked->partner)
            {
                continue;
            }
            const game::Tracked* t = ss.tracked;
            int p = t->playerNo;
            if (p < 0 || p >= game::kMaxFighters || t->cpu)
            {
                continue;
            }
            if (ss.identityChanged)
            {
                movementFxResetSlot(net->slots[p]);
            }
            MovementFxInput in;
            memset(&in, 0, sizeof(in));
            in.frame = f;
            in.mode = mode;
            int evCount = t->eventCount < kTsMaxEvents ? static_cast<int>(t->eventCount) : kTsMaxEvents;
            in.eventCount = static_cast<u8>(evCount);
            for (int k = 0; k < evCount; k++)
            {
                in.events[k].status = t->events[k].status;
                in.events[k].prev = t->events[k].prev;
                in.events[k].flags = t->events[k].flags;
            }
            u8 cue = stepMovementFx(net->slots[p], in);
            if (cue != kMovementFxNone && autoFadeCurrentFlags().showOverlay)
            {
                spawnCueEffect(*net, ss, p, cue, f);
            }
        }
    }
}
}
