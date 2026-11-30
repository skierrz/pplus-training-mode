#pragma once

// Async SD-card custom theme (.ini) loader for /Project+/tm/themes/custom.ini
// (with /Project+/tm/theme.ini fallback). Lives in extra so match stays lean.
namespace tm {
namespace extra {
    void themeIniAttach();
    void themeIniStep();
    void themeIniDetach();
}
}
