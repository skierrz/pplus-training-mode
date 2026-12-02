#include "main/cpu/cpu.h"

#include "main/cpu/driver.h"
#include "main/cpu/options.h"
#include "main/cpu/script_source.h"
#include "main/extra.h"
#include "shared/telemetry.h"

namespace tm {
namespace cpu {
    void moduleAttach(iface::Interface* iface)
    {
#if TM_TEST_TELEMETRY
#ifdef __MWERKS__
        optionsAttach();
        attach(main::extraScriptClaim, optionsClaim);
#else
        scriptAttach();
        optionsAttach();
        attach(scriptClaim, optionsClaim);
#endif
#else
        optionsAttach();
        attach(NULL, optionsClaim);
#endif
        iface->callbacks.fighterInput = onFighterInput;
    }

    void moduleDetach()
    {
        detach();
        optionsDetach();
#if TM_TEST_TELEMETRY && !defined(__MWERKS__)
        scriptDetach();
#endif
    }
}
}
