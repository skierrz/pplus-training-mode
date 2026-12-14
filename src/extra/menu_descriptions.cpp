// Compressed lab menu option descriptions generated into
// build/gen/menu_descriptions_data.inc by scripts/gen_menu_descriptions.py.
#include "extra/menu_descriptions.h"

#if defined(__MWERKS__) && defined(TM_MODULE_EXTRA)
#include "extra/fighter_tech_overlay.h"
#endif
#include "extra/lz77_ascii.h"
#ifdef __MWERKS__
#include "extra/net_alloc.h"
#endif
#include "main/ui/pages/pages.h"
#include "shared/version.h"

namespace tm {
namespace extra {
    using namespace ui::pages;

    struct DescSpan {
        u16 start;
        u8 count;
    };

#include "menu_descriptions_data.inc"
#include "menu_descriptions_size.inc"

    struct MenuDescNet {
        char text[kRawBytes];
        u16 offsets[kRowCount];
    };
    TM_STATIC_ASSERT(kMenuDescBackingBytes >= sizeof(MenuDescNet), menu_desc_backing_fits);

#ifdef __MWERKS__
    static MenuDescNet* s_net = NULL;
    static bool s_netBorrowed = false;
    static bool s_attachTried = false;
#else
    static MenuDescNet s_hostNet;
    static MenuDescNet* s_net = NULL;
    static bool s_netBorrowed = false;
#endif

    static bool populate(MenuDescNet* net)
    {
        if (net == NULL)
        {
            return false;
        }
        return decompressHuffLzss(kDescComp, net->text, kRawBytes)
               && indexPackedStrings(net->text, kRawBytes, net->offsets, kRowCount);
    }

    void menuDescAttach()
    {
#ifdef __MWERKS__
        if (s_net != NULL)
        {
            return;
        }
        s_attachTried = true;
        s_net = static_cast<MenuDescNet*>(allocStockOrNetZero(sizeof(MenuDescNet)));
        s_netBorrowed = false;
        if (!populate(s_net))
        {
            menuDescDetach();
            s_attachTried = true;
        }
#else
        if (s_net == NULL && populate(&s_hostNet))
        {
            s_net = &s_hostNet;
            s_netBorrowed = false;
        }
#endif
    }

    void menuDescDetach()
    {
#ifdef __MWERKS__
        if (!s_netBorrowed)
        {
            freeNetPtr(s_net);
        }
        else
        {
            s_net = NULL;
        }
        s_netBorrowed = false;
        s_attachTried = false;
#else
        s_net = NULL;
        s_netBorrowed = false;
#endif
    }

#ifdef __MWERKS__
#pragma force_active on
#endif
    bool menuDescBindBacking(void* buf, u32 bytes)
    {
        if (buf == NULL || bytes < static_cast<u32>(sizeof(MenuDescNet)))
        {
            return false;
        }
        menuDescDetach();
        MenuDescNet* net = static_cast<MenuDescNet*>(buf);
        if (!populate(net))
        {
            return false;
        }
        s_net = net;
        s_netBorrowed = true;
#ifdef __MWERKS__
        s_attachTried = true;
#endif
        return true;
    }

    void menuDescUnbindBacking()
    {
        if (s_netBorrowed)
        {
            s_net = NULL;
            s_netBorrowed = false;
#ifdef __MWERKS__
            s_attachTried = false;
#endif
        }
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif

    const char* optionDesc(u8 pageId, u8 row)
    {
#if defined(__MWERKS__) && defined(TM_MODULE_EXTRA)
        if (pageId == P_HUD_OVERLAYS && row == kHudOverlaysFighterTechRow)
        {
            return fighterTechOverlayHumanDesc();
        }
#endif
#ifdef __MWERKS__
        if (s_net == NULL && !s_attachTried)
        {
            menuDescAttach();
        }
#else
        if (s_net == NULL)
        {
            menuDescAttach();
        }
#endif
        if (s_net == NULL || pageId > P_COUNT + 1)
        {
            return NULL;
        }
        const DescSpan& t = kTables[pageId];
        if (row >= t.count)
        {
            return NULL;
        }
        return s_net->text + s_net->offsets[t.start + row];
    }

#ifdef __MWERKS__
#pragma force_active on
#endif
    const char* extraString(u8 tableId, u8 idx)
    {
#ifdef __MWERKS__
        if (s_net == NULL && !s_attachTried)
        {
            menuDescAttach();
        }
#else
        if (s_net == NULL)
        {
            menuDescAttach();
        }
#endif
        if (tableId >= kExtraStrTableCount)
        {
            return "";
        }
        const DescSpan& t = kExtraTables[tableId];
        if (s_net == NULL || idx >= t.count)
        {
            return "";
        }
        return s_net->text + s_net->offsets[t.start + idx];
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif
}
}
