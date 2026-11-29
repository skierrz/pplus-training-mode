// Compressed menu string tables are generated into
// build/gen/menu_strings_data.inc by scripts/gen_menu_strings.py.
#include "menu/menu_strings.h"

#include "extra/lz77_ascii.h"
#include "main/storage/file_io.h"

namespace tm {
namespace menu {
#include "menu_strings_data.inc"

    static u8* s_menuStrBuf = NULL;

    void menuStringsAttach()
    {
        if (s_menuStrBuf != NULL)
        {
            return;
        }
        s_menuStrBuf = storage::allocWriteBuffer(kMenuStringsRawBytes);
        if (s_menuStrBuf == NULL)
        {
            return;
        }
        if (!extra::decompressHuffLzssImpl(kMenuStringsComp, reinterpret_cast<char*>(s_menuStrBuf),
                                           kMenuStringsRawBytes))
        {
            menuStringsDetach();
        }
    }

    void menuStringsDetach()
    {
        storage::freeWriteBuffer(s_menuStrBuf, storage::kOk);
    }

    bool menuStringsReady()
    {
        return s_menuStrBuf != NULL;
    }

    const char* menuStrNth(u16 baseOff, u32 index)
    {
        static const char kEmpty[1] = {0};
        if (s_menuStrBuf == NULL || baseOff >= kMenuStringsRawBytes)
        {
            return kEmpty;
        }
        const char* p = reinterpret_cast<const char*>(s_menuStrBuf) + baseOff;
        const char* end = reinterpret_cast<const char*>(s_menuStrBuf) + kMenuStringsRawBytes;
        while (index > 0u)
        {
            while (p < end && *p != '\0')
            {
                p++;
            }
            if (p >= end)
            {
                return kEmpty;
            }
            p++;
            index--;
        }
        return p < end ? p : kEmpty;
    }
}
}
