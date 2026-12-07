#include "main/record/record.h"

#include <OS/OSInterrupt.h>
#include <OS/OSTime.h>
#include <gf/gf_application.h>
#include <gf/gf_pad_status.h>
#include <gf/gf_pad_system.h>
#include <gm/gm_global.h>
#include <so/so_module_accesser.h>
#include <string.h>

#include "main/cpu/driver.h"
#include "main/cpu/fighter_input.h"
#include "main/cpu/options.h"
#include "main/cpu/view.h"
#include "main/extra.h"
#include "main/game/fighters.h"
#include "main/game/freeze.h"
#include "main/game/match.h"
#include "main/game/pad_inmatch.h"
#include "main/game/training_controller.h"
#include "main/lab.h"
#include "main/record/hud.h"
#include "main/record/slots.h"
#include "main/record/start_input.h"
#include "main/record/start_state.h"
#include "main/savestate/savestate.h"
#include "main/savestate/snapshot.h"
#include "main/settings.h"
#include "shared/game/frame.h"
#include "shared/game/mem.h"
#include "shared/pplus_addrs.h"
#include "shared/game/pad_bits.h"
#include "shared/game/scene.h"
#include "shared/log.h"
#include "shared/perf.h"
#include "shared/telemetry.h"

#include "main/record/record_internal.h"

namespace tm {
namespace record {
    using main::settings;
    using namespace rec_detail;
    static const volatile u32* const kGameFrame = reinterpret_cast<const volatile u32*>(addrs::dol::kGameFrameCounter);

    enum { kStepBudget = 0xFC, kBurstSteps = 60, kPadFrames = 0x30 };

    void rec_detail::forgetFrames()
    {
        gfPadSystem* pads = g_gfPadSystem;
        if (game::isRam(pads))
        {
            BOOL irq = OSDisableInterrupts();
            *reinterpret_cast<s32*>(reinterpret_cast<u32>(pads) + kPadFrames) = 0;
            OSRestoreInterrupts(irq);
        }
    }

    void rec_detail::burst()
    {
        if (s_t >= s_rewindTarget)
        {
            return;
        }
        u32 left = s_rewindTarget - s_t;
        gfApplication* app = g_gfApplication;
#if TM_TEST_TELEMETRY
        s_test.rewindPasses++;
#endif
        if (left < 2 || !game::isRam(app))
        {
            return;
        }
        s32 k = static_cast<s32>(left < kBurstSteps ? left : kBurstSteps);
        *reinterpret_cast<s32*>(reinterpret_cast<u32>(app) + kStepBudget) = 1 - 60 * (k - 1);
    }


    // ---- Frame Decrement ----

    bool rewindRequest(bool press)
    {
        if (s_rewind != kRewindNone || s_restorePending || s_savePending != kSaveNone || s_import.pending)
        {
            return false; // the last one is still running: a held button tries again
        }
        // Freeplay FA-anchor rewind: when no Recording positions are saved, rewind
        // back through stepped frames to the silent anchor captured on FA entry.
        if (!positionsSaved() && s_faAnchor)
        {
            int whyFa = 0;
            if (!savestate::recordingStateValid())
            {
                whyFa = 1;
            }
            else if (s_t == 0 || s_logged[kHmn] + 1 < s_t || s_logged[kCpu] + 1 < s_t)
            {
                whyFa = 3;
            }
            if (whyFa != 0)
            {
                if (press)
                {
#if TM_TEST_TELEMETRY
                    s_test.refused++;
#endif
                    TM_LOG("record: freeplay frame decrement refused (%d)\n", whyFa);
                }
                return false;
            }
            s_rewind = kRewindLoad;
            s_rewindTarget = s_t - 1;
            s_restorePending = true;
#if TM_TEST_TELEMETRY
            s_rewindStart = OSGetTick();
            s_test.rewinds++;
            s_test.rewindTarget = s_rewindTarget;
            s_test.rewindPasses = 0;
#endif
            return true;
        }
        // Why it cannot: 1 no savestate start, 2 no playback, 3 nothing to
        // go back to in this run (its first frame, a loop, a gap in the log).
        int why = 0;
        if (!s_exact || !positionsSaved() || !savestate::recordingStateValid())
        {
            why = 1;
        }
        else if ((!playingMode(sideMode(kHmn)) && !playingMode(sideMode(kCpu))) || s_detached)
        {
            why = 2;
        }
        else if (s_t == 0 || s_looped || s_logged[kHmn] + 1 < s_t || s_logged[kCpu] + 1 < s_t)
        {
            why = 3;
        }
        if (why != 0)
        {
            if (press)
            {
#if TM_TEST_TELEMETRY
                s_test.refused++;
#endif
                TM_LOG("record: frame decrement refused (%d)\n", why);
            }
            return false;
        }
        s_rewind = kRewindLoad;
        s_rewindTarget = s_t - 1;
#if TM_TEST_TELEMETRY
        s_rewindStart = OSGetTick();
        s_test.rewinds++;
        s_test.rewindTarget = s_rewindTarget;
        s_test.rewindPasses = 0;
#endif
        requestRestore("frame decrement");
        return true;
    }

    void onFrameAdvanceChange(bool on)
    {
        if (!on)
        {
            bool hadFa = s_faAnchor || s_faAnchorPending;
            clearFaAnchor(true);
            if (hadFa && !positionsSaved())
            {
                s_rewind = kRewindNone;
                s_restorePending = false;
                savestate::dropRecordingState();
                if (!s_import.pending)
                {
                    s_storageWanted = false;
                    s_storageTries = 0;
                    storageFree();
                }
            }
            return;
        }
        if (!positionsSaved() && settings().controls.decrementButton != main::kDecrementNone
            && !s_faAnchor && !s_faAnchorPending && !s_faAnchorFailed)
        {
            s_storageWanted = true;
            if (storageReady() || storageAllocate())
            {
                s_faAnchorPending = true;
            }
        }
    }

    // The start state is back: the replay starts from the run's first frame,
    // with what the run started with (slots, mirroring, damage).
    void rec_detail::rewound()
    {
        if (s_faAnchor && !positionsSaved())
        {
            startDamages(true);
            s_t = 0;
            s_stepRan = false;
            s_sidesRan = 0;
            s_holding = false;
            s_recArmed = false;
#if TM_TEST_TELEMETRY
            s_test.startFrame = *kGameFrame;
#endif
            s_rewind = kRewindReplay;
            return;
        }
        const char* why = NULL;
        if (s_mirrored)
        {
            s_start->restore(true, NULL, why);
        }
        startDamages(true);
        restartSides();
        s_holding = false;
        s_recArmed = false;
#if TM_TEST_TELEMETRY
        s_test.startFrame = *kGameFrame;
#endif
        s_rewind = kRewindReplay;
    }

    int rewindStep()
    {
        if (s_rewind == kRewindLoad)
        {
            return kRewindHold;
        }
        if (s_rewind != kRewindReplay)
        {
            return kRewindIdle;
        }
        if (nextFrame() < s_rewindTarget)
        {
            return kRewindRun;
        }
        s_rewind = kRewindNone;
#if TM_TEST_TELEMETRY
        s_test.rewound++;
        s_test.rewindTicks = OSGetTick() - s_rewindStart;
#endif
        TM_LOG("record: rewound to frame %u\n", s_rewindTarget);
        return kRewindHold;
    }

}
}
