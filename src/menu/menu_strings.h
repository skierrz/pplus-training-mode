// Menu string offsets are generated into build/gen/menu_strings_offs.h by
// scripts/gen_menu_strings.py.
#pragma once

#include <types.h>

namespace tm {
namespace menu {
#include "menu_strings_offs.h"

    extern const u8 kMenuStageKinds[kMenuStageCount];

    void menuStringsAttach();
    void menuStringsDetach();
    bool menuStringsReady();
    const char* menuStrNth(u16 baseOff, u32 index);
    inline const char* menuStr(u16 offset)
    {
        return menuStrNth(offset, 0u);
    }
}
}
