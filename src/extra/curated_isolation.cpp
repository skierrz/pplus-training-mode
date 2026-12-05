#include "extra/curated_isolation.h"

#include "extra/net_alloc.h"
#include "main/settings.h"
#include "shared/log.h"

namespace tm {
namespace extra {
    static CuratedIsolationState* s_iso = NULL;
#ifndef __MWERKS__
    static CuratedIsolationState s_isoStatic;
#endif

    static CuratedIsolationState* allocIsoState()
    {
        if (s_iso != NULL)
        {
            return s_iso;
        }
#ifdef __MWERKS__
        s_iso = allocNetArray<CuratedIsolationState>(1u);
        if (s_iso == NULL)
        {
            TM_LOG("extra: curated isolation alloc failed (%u B in Network)\n",
                   static_cast<unsigned>(sizeof(CuratedIsolationState)));
        }
#else
        curatedIsolationReset(s_isoStatic);
        s_iso = &s_isoStatic;
#endif
        return s_iso;
    }

    static void freeIsoState()
    {
#ifdef __MWERKS__
        freeNetPtr(s_iso);
#else
        if (s_iso != NULL)
        {
            curatedIsolationReset(*s_iso);
            s_iso = NULL;
        }
#endif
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
