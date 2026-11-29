// Common status names generated into build/gen/status_names_data.inc by
// scripts/gen_status_names.py.
#include "main/game/status_names.h"

#include <cstdio>

#include "extra/lz77_ascii.h"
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
    static const char* const kSpecialNames[] = {"SpecialN", "SpecialS", "SpecialHi", "SpecialLw", "Final"};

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

#ifdef __MWERKS__
#pragma force_active on
#endif
    void statusNamesAttach()
    {
#ifdef __MWERKS__
        statusNamesDetach();
        s_net = static_cast<StatusNamesNet*>(allocNetworkZero(static_cast<u32>(sizeof(StatusNamesNet))));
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
        freeNetworkSlot(reinterpret_cast<void**>(&s_net));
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
            return kSpecialNames[status - kStatusSpecialN];
        }
        return NULL;
    }

    void statusText(int status, char* buf, u32 size)
    {
        const char* name = statusName(status);
        if (name != NULL)
        {
            snprintf(buf, size, "%s", name);
        }
        else
        {
            snprintf(buf, size, "0x%X", status);
        }
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif
}
}
