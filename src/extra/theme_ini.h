#pragma once

// Async SD-card custom theme (.ini) loader for /Project+/tm/themes/custom.ini
// (with /Project+/tm/theme.ini fallback). Lives in Training-only extra2 so
// match and core extra stay lean for Offline VS and sqReplay.
namespace tm {
namespace extra {
    void themeIniAttach();
    void themeIniStep();
    void themeIniDetach();
}
}
