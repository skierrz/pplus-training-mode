#pragma once

#include <types.h>

#include "main/savestate/tms_format.h"

// Zero-Network-heap streaming SD reader/writer for persistent .tms savestate
// files (compiled in extra so main stays lean). Streams 64 KiB steps directly
// between savestate chunk RAM and /Project+/tm/<name>.tms via Revolution OS FA.
namespace tm {
namespace extra {
    struct TmsStreamRequest {
        const char* fileName;
        savestate::TmsHeader* hdr;
        const savestate::TmsCompatContext* compat;
        const savestate::TmsSpan* spans;
        u32 spanCount;
    };

    savestate::TmsResult tmsSaveSpansToSd(const char* fileName, savestate::TmsHeader& hdr,
                                          const savestate::TmsSpan* spans, u32 spanCount);

    savestate::TmsResult tmsInspectFileOnSd(const char* fileName, savestate::TmsHeader& outHdr);

    savestate::TmsResult tmsLoadSpansFromSd(const char* fileName, const savestate::TmsCompatContext& compat,
                                            const savestate::TmsSpan* dstSpans, u32 spanCount,
                                            savestate::TmsHeader& outHdr);

    void tmsStreamerDetach();
}
}
