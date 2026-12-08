#include "extra/curated_isolation.h"

#include "extra/net_alloc.h"
#include "main/settings.h"
#include "shared/log.h"

namespace tm {
namespace extra {
    static CuratedIsolationState* s_iso = NULL;
    static CuratedIsolationState s_isoBuf;

    static CuratedIsolationState* allocIsoState()
    {
        if (s_iso != NULL)
        {
            return s_iso;
        }
        curatedIsolationReset(s_isoBuf);
        s_iso = &s_isoBuf;
        return s_iso;
    }

    static void freeIsoState()
    {
        if (s_iso != NULL)
        {
            curatedIsolationReset(*s_iso);
            s_iso = NULL;
        }
    }

    void curatedIsolationAttach()
    {
        freeIsoState();
    }

    void curatedIsolationDetach()
    {
        if (s_iso != NULL)
        {
            curatedIsolationExit(*s_iso, main::settings());
            freeIsoState();
        }
    }

    bool curatedIsolationEnterRuntime(u32 allowFlags)
    {
        CuratedIsolationState* iso = allocIsoState();
        if (iso == NULL)
        {
            return false;
        }
        curatedIsolationEnter(*iso, main::settings(), allowFlags);
        return true;
    }

    void curatedIsolationUpdateAllowRuntime(u32 allowFlags)
    {
        if (s_iso != NULL)
        {
            curatedIsolationUpdateAllow(*s_iso, main::settings(), allowFlags);
        }
    }

    void curatedIsolationExitRuntime()
    {
        if (s_iso != NULL)
        {
            curatedIsolationExit(*s_iso, main::settings());
            freeIsoState();
        }
    }

    void curatedIsolationDiscardRuntime()
    {
        freeIsoState();
    }

    bool curatedIsolationIsActive()
    {
        return s_iso != NULL && s_iso->active != 0u;
    }

    void curatedIsolationSavedView(main::Settings& out)
    {
        if (s_iso != NULL)
        {
            curatedIsolationProjectSavedView(*s_iso, out);
        }
    }
}
}
