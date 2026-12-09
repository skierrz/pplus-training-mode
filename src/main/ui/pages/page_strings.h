// Row counts and Wii page string offsets are generated into
// build/gen/page_strings_offs.h by scripts/gen_page_strings.py.
#pragma once

#include <types.h>

namespace tm {
namespace ui {
namespace pages {
#include "page_strings_offs.h"

#ifdef __MWERKS__
    void pageStringsAttach();
    void pageStringsDetach();
    void pagesBindStrings(const char* buf, u32 rawLen);
    bool pageStringsReady();
    const char* pageStr(u16 offset);
#endif
}
}
}
