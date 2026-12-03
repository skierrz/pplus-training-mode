// Common status names generated into build/gen/status_names_data.inc by
// scripts/gen_status_names.py.
#include "main/game/status_names.h"

#include <cstdio>

#include "extra/lz77_ascii.h"
#ifdef TM_MODULE_EXTRA
#include "extra/net_alloc.h"
#endif
#ifdef __MWERKS__
#include <gf/gf_heap_manager.h>
#include <gf/gf_memory_pool.h>
#include <memory.h>
#include "shared/game/heap.h"
#include "shared/game/mem.h"
#endif
#include "main/game/status_ids.h"

// Names of the common status kinds 0x00-0x111, in the order of
// Fighter::Status::Kind (lib/BrawlHeaders ft/fighter.h) with underscores
// dropped. Stored as Canonical Huffman + LZSS and decompressed once into Heaps::Network.
namespace tm {
namespace game {
#include "status_names_data.inc"

    struct StatusNamesNet {
        char text[kRawBytes];
        u16 offsets[kCommonStatusCount];
    };

    // Statuses from 0x112 are each fighter's own; the first five are shared
    // by every fighter (ProjectPunch's actions.h, MIT; see
    // THIRD_PARTY_NOTICES.md).
    static const char kSpecialNames[] = "SpecialN\0SpecialS\0SpecialHi\0SpecialLw\0Final";

#ifdef __MWERKS__
    static StatusNamesNet* s_net = NULL;
#else
    static StatusNamesNet s_hostNet;
    static StatusNamesNet* s_net = NULL;
#endif

    static bool populate(StatusNamesNet* net)
    {
        if (net == NULL)
        {
            return false;
        }
        return extra::decompressHuffLzss(kNamesComp, net->text, kRawBytes)
               && extra::indexPackedStrings(net->text, kRawBytes, net->offsets, kCommonStatusCount);
    }

    void statusNamesAttach()
    {
#ifdef __MWERKS__
        statusNamesDetach();
#ifdef TM_MODULE_EXTRA
        s_net = extra::allocNetArray<StatusNamesNet>(1);
#else
        s_net = static_cast<StatusNamesNet*>(allocNetworkZero(static_cast<u32>(sizeof(StatusNamesNet))));
#endif
        if (!populate(s_net))
        {
            statusNamesDetach();
        }
#else
        if (s_net == NULL && populate(&s_hostNet))
        {
            s_net = &s_hostNet;
        }
#endif
    }

    void statusNamesDetach()
    {
#ifdef __MWERKS__
#ifdef TM_MODULE_EXTRA
        extra::freeNetPtr(s_net);
#else
        freeNetworkSlot(reinterpret_cast<void**>(&s_net));
#endif
#else
        s_net = NULL;
#endif
    }

    const char* statusName(int status)
    {
        if (status >= 0 && status < kCommonStatusCount)
        {
#ifndef __MWERKS__
            if (s_net == NULL)
            {
                statusNamesAttach();
            }
#endif
            return s_net != NULL ? (s_net->text + s_net->offsets[status]) : NULL;
        }
        if (status >= kStatusSpecialN && status <= kStatusFinal)
        {
            const char* p = kSpecialNames;
            for (int idx = status - kStatusSpecialN; idx > 0; idx--)
            {
                while (*p++ != '\0') {}
            }
            return p;
        }
        return NULL;
    }
}
}
