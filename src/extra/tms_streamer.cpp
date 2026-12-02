#include "extra/tms_streamer.h"

#ifdef __MWERKS__
#include <revolution/FA.h>
#endif

#include "main/storage/file_io.h"
#include "shared/log.h"

namespace tm {
namespace extra {
    using namespace savestate;

#ifdef __MWERKS__
    // 32-byte DMA-aligned header scratch in extra .bss (0 B stack, 0 B Network heap).
    static u8 s_tmsHdrBuf[kTmsHeaderBytes + 31u];

    static u8* alignedHdrBuf()
    {
        u32 addr = (reinterpret_cast<u32>(s_tmsHdrBuf) + 31u) & ~31u;
        return reinterpret_cast<u8*>(addr);
    }
#endif

    TmsResult tmsSaveSpansToSd(const char* fileName, TmsHeader& hdr, const TmsSpan* spans, u32 spanCount)
    {
        if (!tmsValidFileName(fileName))
        {
            return kTmsErrBadFileName;
        }
        if (spans == NULL || spanCount == 0u || hdr.storedBytes == 0u || hdr.storedBytes > kTmsMaxPayloadBytes)
        {
            return kTmsErrInvalidArg;
        }
#ifdef __MWERKS__
        if (storage::writable() != storage::kOk)
        {
            return kTmsErrIoOpen;
        }
        // Ensure /Project+/tm/ exists on fresh SD cards before opening the file.
        {
            storage::Job mkJob;
            int mkStatus = 0;
            if (mkJob.makeFolder())
            {
                mkJob.wait(1000, mkStatus);
            }
        }
        char path[storage::kPathMax];
        if (!storage::makePath(path, fileName, false))
        {
            return kTmsErrBadFileName;
        }
        // Pass 1: compute payload CRC-32 across all chunk spans (0 B extra RAM).
        TmsStreamPlan crcPlan;
        if (!tmsStreamInit(crcPlan, spans, spanCount, hdr.storedBytes))
        {
            return kTmsErrInvalidArg;
        }
        u8* ptr = NULL;
        u32 bytes = 0u;
        while (tmsStreamNextStep(crcPlan, spans, spanCount, kTmsIoChunkBytes, ptr, bytes))
        {
            tmsStreamCommitStep(crcPlan, ptr, bytes);
        }
        hdr.payloadCrc = tmsStreamFinishCrc(crcPlan);

        u8* rawHdr = alignedHdrBuf();
        if (!tmsPackHeader(hdr, rawHdr))
        {
            return kTmsErrInvalidArg;
        }

        FAHandle* fh = FAFopen(path, "wb");
        if (fh == NULL)
        {
            return kTmsErrIoOpen;
        }
        TmsResult res = kTmsOk;
        if (FAFwrite(rawHdr, 1, kTmsHeaderBytes, fh) != static_cast<int>(kTmsHeaderBytes))
        {
            res = kTmsErrIoWrite;
        }
        TmsStreamPlan writePlan;
        if (res == kTmsOk && !tmsStreamInit(writePlan, spans, spanCount, hdr.storedBytes))
        {
            res = kTmsErrInvalidArg;
        }
        while (res == kTmsOk && tmsStreamNextStep(writePlan, spans, spanCount, kTmsIoChunkBytes, ptr, bytes))
        {
            if (FAFwrite(ptr, 1, bytes, fh) != static_cast<int>(bytes))
            {
                res = kTmsErrIoWrite;
                break;
            }
            tmsStreamCommitStep(writePlan, ptr, bytes);
        }
        FAFclose(fh);
        if (res != kTmsOk)
        {
            FARemove(path);
        }
        TM_LOG("tms: save %s -> %d (%u B, crc=%08x)\n", fileName, static_cast<int>(res), hdr.storedBytes,
               hdr.payloadCrc);
        return res;
#else
        (void)hdr;
        return kTmsErrIoOpen;
#endif
    }

    TmsResult tmsInspectFileOnSd(const char* fileName, TmsHeader& outHdr)
    {
        if (!tmsValidFileName(fileName))
        {
            return kTmsErrBadFileName;
        }
#ifdef __MWERKS__
        if (!storage::cardInserted())
        {
            return kTmsErrIoOpen;
        }
        char path[storage::kPathMax];
        if (!storage::makePath(path, fileName, false))
        {
            return kTmsErrBadFileName;
        }
        FAHandle* fh = FAFopen(path, "rb");
        if (fh == NULL)
        {
            return kTmsErrIoOpen;
        }
        u8* rawHdr = alignedHdrBuf();
        int got = FAFread(rawHdr, 1, kTmsHeaderBytes, fh);
        FAFclose(fh);
        if (got != static_cast<int>(kTmsHeaderBytes))
        {
            return kTmsErrIoRead;
        }
        return tmsUnpackAndValidateHeader(rawHdr, kTmsHeaderBytes, outHdr);
#else
        memset(&outHdr, 0, sizeof(outHdr));
        return kTmsErrIoOpen;
#endif
    }

    TmsResult tmsLoadSpansFromSd(const char* fileName, const TmsCompatContext& compat, const TmsSpan* dstSpans,
                                 u32 spanCount, TmsHeader& outHdr)
    {
        if (!tmsValidFileName(fileName))
        {
            return kTmsErrBadFileName;
        }
        if (dstSpans == NULL || spanCount == 0u)
        {
            return kTmsErrInvalidArg;
        }
#ifdef __MWERKS__
        if (!storage::cardInserted())
        {
            return kTmsErrIoOpen;
        }
        char path[storage::kPathMax];
        if (!storage::makePath(path, fileName, false))
        {
            return kTmsErrBadFileName;
        }
        FAHandle* fh = FAFopen(path, "rb");
        if (fh == NULL)
        {
            return kTmsErrIoOpen;
        }
        u8* rawHdr = alignedHdrBuf();
        int got = FAFread(rawHdr, 1, kTmsHeaderBytes, fh);
        if (got != static_cast<int>(kTmsHeaderBytes))
        {
            FAFclose(fh);
            return kTmsErrIoRead;
        }
        TmsResult res = tmsUnpackAndValidateHeader(rawHdr, kTmsHeaderBytes, outHdr);
        if (res == kTmsOk)
        {
            res = tmsCheckCompatibility(outHdr, compat);
        }
        if (res == kTmsOk)
        {
            // Refuse truncated files before clobbering destination savestate RAM.
            int onCard = storage::fileSize(fileName);
            if (onCard >= 0 && static_cast<u32>(onCard) < kTmsHeaderBytes + outHdr.storedBytes)
            {
                res = kTmsErrIoRead;
            }
        }
        TmsStreamPlan readPlan;
        if (res == kTmsOk && !tmsStreamInit(readPlan, dstSpans, spanCount, outHdr.storedBytes))
        {
            res = kTmsErrTooBig;
        }
        u8* ptr = NULL;
        u32 bytes = 0u;
        while (res == kTmsOk && tmsStreamNextStep(readPlan, dstSpans, spanCount, kTmsIoChunkBytes, ptr, bytes))
        {
            if (FAFread(ptr, 1, bytes, fh) != static_cast<int>(bytes))
            {
                res = kTmsErrIoRead;
                break;
            }
            tmsStreamCommitStep(readPlan, ptr, bytes);
        }
        FAFclose(fh);
        if (res == kTmsOk && tmsStreamFinishCrc(readPlan) != outHdr.payloadCrc)
        {
            res = kTmsErrBadPayloadCrc;
        }
        TM_LOG("tms: load %s -> %d (%u B)\n", fileName, static_cast<int>(res), outHdr.storedBytes);
        return res;
#else
        (void)compat;
        memset(&outHdr, 0, sizeof(outHdr));
        return kTmsErrIoOpen;
#endif
    }
}
}
