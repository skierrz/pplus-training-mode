// Compressed lab menu page strings are generated into
// build/gen/page_strings_data.inc by scripts/gen_page_strings.py.
#include "main/ui/pages/page_strings.h"

#ifdef __MWERKS__
#include "extra/lz77_ascii.h"
#include "shared/game/heap.h"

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
        s_pageStrBuf = static_cast<char*>(game::allocStockOrNetworkZero(kPageStringsRawBytes));
        if (s_pageStrBuf == NULL)
        {
            return;
        }
        if (!extra::decompressHuffLzss(kPageStringsComp, s_pageStrBuf, kPageStringsRawBytes))
        {
            pageStringsDetach();
        }
    }

    void pageStringsDetach()
    {
        game::freeNetworkSlot(reinterpret_cast<void**>(&s_pageStrBuf));
    }

    bool pageStringsReady()
    {
        return s_pageStrBuf != NULL;
    }

    const char* pageStr(u16 offset)
    {
        static const char kEmpty[1] = {0};
        return s_pageStrBuf != NULL ? (s_pageStrBuf + offset) : kEmpty;
    }
}
}
}
#endif
