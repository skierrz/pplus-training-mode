#include "extra/auto_fade.h"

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
        AutoFadeState s_afState;
        u8 s_afEnabledPrev = 0u;
        bool s_afAttached = false;
        u32 s_afLastNotifyFrame = 0xFFFFFFFFu;

#if TM_TEST_TELEMETRY
        enum { kAfDebugMagic = 0x544D4146u }; // "TMAF"
        struct AutoFadeDebugBlock {
            u32 magic;       // +0x00 "TMAF"
            u8 enabled;      // +0x04
            u8 tier;         // +0x05 AutoFadeTier
            u8 rollingPct;   // +0x06
            u8 lastTrans;    // +0x07 AutoFadeTransition
            u32 totalReps;   // +0x08
            u32 tierChanges; // +0x0C
        };
        TM_STATIC_ASSERT(sizeof(AutoFadeDebugBlock) == 0x10, tm_af_debug_block_size);
        AutoFadeDebugBlock s_afDebug;

        void syncAfDebug(u8 enabled)
        {
            s_afDebug.magic = kAfDebugMagic;
            s_afDebug.enabled = enabled;
            s_afDebug.tier = s_afState.tier;
            s_afDebug.rollingPct = autoFadeRollingPct(s_afState);
            s_afDebug.lastTrans = s_afState.lastTransition;
            s_afDebug.totalReps = s_afState.totalReps;
            s_afDebug.tierChanges = s_afState.tierChanges;
        }
#endif

        AutoFadeConfig currentAfConfig()
        {
            AutoFadeConfig cfg;
            autoFadeDefaultConfig(cfg);
            cfg.enabled = (game::matchState().training
                           && main::settings().inputViewerOpts.autoFade != main::kAutoFadeOff)
                              ? 1u
                              : 0u;
            return cfg;
        }

        void syncOsdSuppress()
        {
            if (!s_afAttached || !game::matchState().training)
            {
                osd::setAutoFadeSuppress(false);
                return;
            }
            AutoFadeConfig cfg = currentAfConfig();
            AutoFadeFlags fl = autoFadeFlags(s_afState, cfg);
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

    void autoFadeAttach()
    {
        autoFadeReset(s_afState);
        s_afEnabledPrev = 0u;
        s_afAttached = true;
        s_afLastNotifyFrame = 0xFFFFFFFFu;
        osd::setAutoFadeSuppress(false);
#if TM_TEST_TELEMETRY
        memset(&s_afDebug, 0, sizeof(s_afDebug));
        syncAfDebug(0u);
#endif
    }

    void autoFadeDetach()
    {
        autoFadeReset(s_afState);
        s_afEnabledPrev = 0u;
        s_afAttached = false;
        s_afLastNotifyFrame = 0xFFFFFFFFu;
        osd::setAutoFadeSuppress(false);
#if TM_TEST_TELEMETRY
        s_afDebug.magic = 0u;
#endif
    }

    void autoFadeResetRuntime()
    {
        autoFadeReset(s_afState);
        s_afLastNotifyFrame = 0xFFFFFFFFu;
        syncOsdSuppress();
#if TM_TEST_TELEMETRY
        if (s_afAttached)
        {
            syncAfDebug(currentAfConfig().enabled);
        }
#endif
    }

    void autoFadeFrame()
    {
        if (!s_afAttached)
        {
            return;
        }
        if (!game::matchState().training)
        {
            osd::setAutoFadeSuppress(false);
            return;
        }
        u8 en = main::settings().inputViewerOpts.autoFade != main::kAutoFadeOff ? 1u : 0u;
        if (en != s_afEnabledPrev)
        {
            s_afEnabledPrev = en;
            autoFadeReset(s_afState);
            s_afLastNotifyFrame = 0xFFFFFFFFu;
        }
        syncOsdSuppress();
#if TM_TEST_TELEMETRY
        syncAfDebug(en);
#endif
    }

    void autoFadeNotifyRep(bool passed)
    {
        if (!s_afAttached || !game::matchState().training)
        {
            return;
        }
        AutoFadeConfig cfg = currentAfConfig();
        if (cfg.enabled == 0u)
        {
            return;
        }
        u32 nowFrame = game::frameCounter();
        if (nowFrame == s_afLastNotifyFrame)
        {
            return;
        }
        s_afLastNotifyFrame = nowFrame;
        bool changed = autoFadeRecordRep(s_afState, cfg, passed);
        syncOsdSuppress();
        if (changed)
        {
            const char* tierLbl = autoFadeTierName(s_afState.tier);
            gfx::Rgba col = (s_afState.lastTransition == kAutoFadeTransSteppedDown) ? osd::kGreen : osd::kYellow;
            osd::post(resolveHumanHudSlot(), osd::kIdAutoFade, col, "Fade Aids\n%s", tierLbl);
        }
#if TM_TEST_TELEMETRY
        syncAfDebug(cfg.enabled);
#endif
    }

    AutoFadeFlags autoFadeCurrentFlags()
    {
        if (!s_afAttached || !game::matchState().training)
        {
            return autoFadeFlagsForTier(kAutoFadeFullAids);
        }
        AutoFadeConfig cfg = currentAfConfig();
        return autoFadeFlags(s_afState, cfg);
    }

    u8 autoFadeCurrentTier()
    {
        if (!s_afAttached || !game::matchState().training
            || main::settings().inputViewerOpts.autoFade == main::kAutoFadeOff)
        {
            return kAutoFadeFullAids;
        }
        return s_afState.tier;
    }

    u8 autoFadeCurrentPct()
    {
        return (s_afAttached && game::matchState().training) ? autoFadeRollingPct(s_afState) : 0u;
    }
}
}
