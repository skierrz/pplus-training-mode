#include "extra/anti_crutch.h"

#include <string.h>

#include "main/game/fighters.h"
#include "main/game/match.h"
#include "main/settings.h"
#include "main/ui/osd.h"
#include "shared/game/frame.h"
#include "shared/telemetry.h"

namespace tm {
namespace extra {
    namespace {
        AntiCrutchState s_acState;
        u8 s_acEnabledPrev = 0u;
        bool s_acAttached = false;
        u32 s_acLastNotifyFrame = 0xFFFFFFFFu;

#if TM_TEST_TELEMETRY
        enum { kAcDebugMagic = 0x544D4146u }; // "TMAF"
        struct AntiCrutchDebugBlock {
            u32 magic;       // +0x00 "TMAF"
            u8 enabled;      // +0x04
            u8 tier;         // +0x05 AntiCrutchTier
            u8 rollingPct;   // +0x06
            u8 lastTrans;    // +0x07 AntiCrutchTransition
            u32 totalReps;   // +0x08
            u32 tierChanges; // +0x0C
        };
        TM_STATIC_ASSERT(sizeof(AntiCrutchDebugBlock) == 0x10, tm_ac_debug_block_size);
        AntiCrutchDebugBlock s_acDebug;

        void syncAcDebug(u8 enabled)
        {
            s_acDebug.magic = kAcDebugMagic;
            s_acDebug.enabled = enabled;
            s_acDebug.tier = s_acState.tier;
            s_acDebug.rollingPct = antiCrutchRollingPct(s_acState);
            s_acDebug.lastTrans = s_acState.lastTransition;
            s_acDebug.totalReps = s_acState.totalReps;
            s_acDebug.tierChanges = s_acState.tierChanges;
        }
#endif

        AntiCrutchConfig currentAcConfig()
        {
            AntiCrutchConfig cfg;
            antiCrutchDefaultConfig(cfg);
            cfg.enabled = (game::matchState().training
                           && main::settings().inputViewerOpts.antiCrutch != main::kAntiCrutchOff)
                              ? 1u
                              : 0u;
            return cfg;
        }

        void syncOsdSuppress()
        {
            if (!s_acAttached || !game::matchState().training)
            {
                osd::setAutoFadeSuppress(false);
                return;
            }
            AntiCrutchConfig cfg = currentAcConfig();
            AntiCrutchFlags fl = antiCrutchFlags(s_acState, cfg);
            osd::setAutoFadeSuppress(!fl.showOsd);
        }

        int resolveHumanHudSlot()
        {
            game::FighterRef refs[game::kMaxFighters];
            int n = game::listFighters(refs, game::kMaxFighters);
            for (int i = 0; i < n; i++)
            {
                if (!refs[i].cpu && refs[i].playerNo >= 0 && refs[i].playerNo < game::kMaxFighters)
                {
                    return refs[i].playerNo;
                }
            }
            return 0;
        }
    }

    void antiCrutchAttach()
    {
        antiCrutchReset(s_acState);
        s_acEnabledPrev = 0u;
        s_acAttached = true;
        s_acLastNotifyFrame = 0xFFFFFFFFu;
        osd::setAutoFadeSuppress(false);
#if TM_TEST_TELEMETRY
        memset(&s_acDebug, 0, sizeof(s_acDebug));
        syncAcDebug(0u);
#endif
    }

    void antiCrutchDetach()
    {
        antiCrutchReset(s_acState);
        s_acEnabledPrev = 0u;
        s_acAttached = false;
        s_acLastNotifyFrame = 0xFFFFFFFFu;
        osd::setAutoFadeSuppress(false);
#if TM_TEST_TELEMETRY
        s_acDebug.magic = 0u;
#endif
    }

    void antiCrutchResetRuntime()
    {
        antiCrutchReset(s_acState);
        s_acLastNotifyFrame = 0xFFFFFFFFu;
        syncOsdSuppress();
#if TM_TEST_TELEMETRY
        if (s_acAttached)
        {
            syncAcDebug(currentAcConfig().enabled);
        }
#endif
    }

    void antiCrutchFrame()
    {
        if (!s_acAttached)
        {
            return;
        }
        if (!game::matchState().training)
        {
            osd::setAutoFadeSuppress(false);
            return;
        }
        u8 en = main::settings().inputViewerOpts.antiCrutch != main::kAntiCrutchOff ? 1u : 0u;
        if (en != s_acEnabledPrev)
        {
            s_acEnabledPrev = en;
            antiCrutchReset(s_acState);
            s_acLastNotifyFrame = 0xFFFFFFFFu;
        }
        syncOsdSuppress();
#if TM_TEST_TELEMETRY
        syncAcDebug(en);
#endif
    }

    void antiCrutchNotifyRep(bool passed)
    {
        if (!s_acAttached || !game::matchState().training)
        {
            return;
        }
        AntiCrutchConfig cfg = currentAcConfig();
        if (cfg.enabled == 0u)
        {
            return;
        }
        u32 nowFrame = game::frameCounter();
        if (nowFrame == s_acLastNotifyFrame)
        {
            return;
        }
        s_acLastNotifyFrame = nowFrame;
        bool changed = antiCrutchRecordRep(s_acState, cfg, passed);
        syncOsdSuppress();
        if (changed)
        {
            const char* tierLbl = antiCrutchTierName(s_acState.tier);
            gfx::Rgba col = (s_acState.lastTransition == kCrutchTransSteppedDown) ? osd::kGreen : osd::kYellow;
            osd::post(resolveHumanHudSlot(), osd::kIdAutoFade, col, "Fade Aids\n%s", tierLbl);
        }
#if TM_TEST_TELEMETRY
        syncAcDebug(cfg.enabled);
#endif
    }

    AntiCrutchFlags antiCrutchCurrentFlags()
    {
        if (!s_acAttached || !game::matchState().training)
        {
            return antiCrutchFlagsForTier(kCrutchFullAids);
        }
        AntiCrutchConfig cfg = currentAcConfig();
        return antiCrutchFlags(s_acState, cfg);
    }

    u8 antiCrutchCurrentTier()
    {
        if (!s_acAttached || !game::matchState().training
            || main::settings().inputViewerOpts.antiCrutch == main::kAntiCrutchOff)
        {
            return kCrutchFullAids;
        }
        return s_acState.tier;
    }

    u8 antiCrutchCurrentPct()
    {
        return (s_acAttached && game::matchState().training) ? antiCrutchRollingPct(s_acState) : 0u;
    }
}
}
