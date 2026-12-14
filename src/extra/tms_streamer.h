#pragma once

#include <types.h>

#include "main/savestate/tms_format.h"

namespace tm {
namespace savestate {
    struct DataSlice;
}
namespace extra {
    struct TmsChunkDst {
        u32 chunkIdx;
        u32 addr;
        u32 lo;
        u32 hi;
    };

    // Exports a savestate slot's packed record stream to /Project+/tm/<name>.tms,
    // expanding any kEncDataDiffRle records against `dataBase` into self-contained
    // kEncWordRle/kEncRaw records so cross-match imports never depend on mutable
    // runtime .data baselines.
    savestate::TmsResult tmsSaveSlotRecordsToSd(const char* fileName, savestate::TmsHeader& hdr,
                                                const savestate::TmsSpan* spans, u32 spanCount,
                                                const savestate::DataSlice* dataBase, u32 dataBaseCount,
                                                u32 chunk0Addr);

    // Pre-validates header, compatibility, file size, record framing, and full
    // streaming payload CRC-32 BEFORE any RAM savestate slots are compacted or evicted.
    savestate::TmsResult tmsVerifyRecordsOnSd(const char* fileName, const savestate::TmsCompatContext& compat,
                                              savestate::TmsHeader& outHdr, u32& outMaxRecBytes);

    // Streams validated records from SD across one or more destination chunk
    // ranges without ever splitting a single record across a chunk boundary.
    savestate::TmsResult tmsLoadRecordsFromSd(const char* fileName, const savestate::TmsCompatContext& compat,
                                              const TmsChunkDst* dsts, u32 dstCount, savestate::TmsHeader& outHdr,
                                              u32* outLo, u32* outHi, u32 maxChunks);

    void tmsStreamerDetach();
}
}
