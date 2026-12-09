// Compressed lab menu page strings are generated into
// build/gen/page_strings_data.inc by scripts/gen_page_strings.py.
#include "main/ui/pages/page_strings.h"

#ifdef __MWERKS__
#include "extra/lz77_ascii.h"
#ifdef TM_MODULE_EXTRA
#include "extra/net_alloc.h"
#else
#include "shared/game/heap.h"
#endif

namespace tm {
namespace extra {
#pragma force_active on
    bool decompressHuffLzss(const u8* src, char* dst, u32 rawLen)
    {
        return decompressHuffLzssImpl(src, dst, rawLen);
    }

    bool indexPackedStrings(const char* text, u32 len, u16* offsets, u32 count)
    {
        return indexPackedStringsImpl(text, len, offsets, count);
    }
#pragma force_active reset
}
namespace ui {
namespace pages {
#include "page_strings_data.inc"

    static char* s_pageStrBuf = NULL;

    void pageStringsAttach()
    {
        if (s_pageStrBuf != NULL)
        {
            return;
        }
#ifdef TM_MODULE_EXTRA
        s_pageStrBuf = static_cast<char*>(extra::allocStockOrNetZero(kPageStringsRawBytes));
#else
        s_pageStrBuf = static_cast<char*>(game::allocStockOrNetworkZero(kPageStringsRawBytes));
#endif
        if (s_pageStrBuf == NULL)
        {
            return;
        }
        if (!extra::decompressHuffLzss(kPageStringsComp, s_pageStrBuf, kPageStringsRawBytes))
        {
            pageStringsDetach();
            return;
        }
        pagesBindStrings(s_pageStrBuf, kPageStringsRawBytes);
    }

    void pageStringsDetach()
    {
        pagesBindStrings(NULL, 0u);
#ifdef TM_MODULE_EXTRA
        extra::freeNetSlot(reinterpret_cast<void**>(&s_pageStrBuf));
#else
        game::freeNetworkSlot(reinterpret_cast<void**>(&s_pageStrBuf));
#endif
    }
}
}
}
#endif
