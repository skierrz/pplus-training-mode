#include "extra/tms_streamer.h"

#ifdef __MWERKS__
#include <OS/OSCache.h>
#include <revolution/FA.h>
#endif
#include <string.h>

#include "extra/net_alloc.h"
#include "main/savestate/savestate.h"
#include "main/storage/file_io.h"
#include "shared/log.h"
#include "shared/version.h"

namespace tm {
namespace extra {
    using namespace savestate;

#ifdef __MWERKS__
    // Transient 32-byte DMA-aligned header + 4 KiB I/O bounce buffers and the
    // async mkdir Job live in Heaps::Network (0 B permanent extra .bss, 0 B
    // stack, guaranteed 32-byte SDIO alignment, and zero UAF if extra.rel
    // unloads while a slow/corrupt SD mkdir is still pending on Brawl's file
    // thread).
    enum { kTmsBounceBytes = 4096u };
    TM_STATIC_ASSERT((kTmsHeaderBytes & 31u) == 0u, tm_tms_header_dma_aligned);
    static storage::Job* s_tmsMkJob = NULL;
#endif

    void tmsStreamerDetach()
    {
#ifdef __MWERKS__
        if (s_tmsMkJob != NULL)
        {
            int st = 0;
            int r = s_tmsMkJob->busy() ? s_tmsMkJob->wait(1000, st) : storage::kOk;
            if (r != storage::kBusy)
            {
                freeNetPtr(s_tmsMkJob);
            }
            else
            {
                // Never free memory Brawl's async file thread may still touch.
                s_tmsMkJob = NULL;
            }
        }
#endif
    }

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
        if (savestate::loadingFiles() || storage::writable() != storage::kOk)
        {
            return kTmsErrIoOpen;
        }
        // Ensure /Project+/tm/ exists on fresh SD cards; abort cleanly if an
        // async folder request times out so we never race Brawl's file thread.
        if (s_tmsMkJob == NULL)
        {
            s_tmsMkJob = static_cast<storage::Job*>(allocNetTransientZero(sizeof(storage::Job)));
        }
        if (s_tmsMkJob != NULL)
        {
            if (s_tmsMkJob->busy())
            {
                int st = 0;
                if (s_tmsMkJob->wait(1000, st) == storage::kBusy)
                {
                    return kTmsErrIoOpen;
                }
            }
            if (s_tmsMkJob->makeFolder())
            {
                int mkStatus = 0;
                if (s_tmsMkJob->wait(1000, mkStatus) == storage::kBusy)
                {
                    return kTmsErrIoOpen;
                }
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
        while (tmsStreamNextStep(crcPlan, spans, spanCount, kTmsBounceBytes, ptr, bytes))
        {
            tmsStreamCommitStep(crcPlan, ptr, bytes);
        }
        hdr.payloadCrc = tmsStreamFinishCrc(crcPlan);

        u8* ioBuf = static_cast<u8*>(allocNetTransientZero(kTmsHeaderBytes + kTmsBounceBytes));
        if (ioBuf == NULL)
        {
            return kTmsErrIoOpen;
        }
        u8* rawHdr = ioBuf;
        u8* bounce = ioBuf + kTmsHeaderBytes;
        if (!tmsPackHeader(hdr, rawHdr))
        {
            freeNetPtr(ioBuf);
            return kTmsErrInvalidArg;
        }
        DCFlushRange(rawHdr, kTmsHeaderBytes);

        FAHandle* fh = FAFopen(path, "wb");
        if (fh == NULL)
        {
            freeNetPtr(ioBuf);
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
        while (res == kTmsOk && tmsStreamNextStep(writePlan, spans, spanCount, kTmsBounceBytes, ptr, bytes))
        {
            memcpy(bounce, ptr, bytes);
            DCFlushRange(bounce, (bytes + 31u) & ~31u);
            if (FAFwrite(bounce, 1, bytes, fh) != static_cast<int>(bytes))
            {
                res = kTmsErrIoWrite;
                break;
            }
            tmsStreamCommitStep(writePlan, ptr, bytes);
        }
        FAFclose(fh);
        freeNetPtr(ioBuf);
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
        if (savestate::loadingFiles() || !storage::cardInserted())
        {
            return kTmsErrIoOpen;
        }
        char path[storage::kPathMax];
        if (!storage::makePath(path, fileName, false))
        {
            return kTmsErrBadFileName;
        }
        u8* rawHdr = static_cast<u8*>(allocNetTransientZero(kTmsHeaderBytes));
        if (rawHdr == NULL)
        {
            return kTmsErrIoOpen;
        }
        FAHandle* fh = FAFopen(path, "rb");
        if (fh == NULL)
        {
            freeNetPtr(rawHdr);
            return kTmsErrIoOpen;
        }
        // Flush+invalidate before SDIO DMA read (no dirty lines during DMA),
        // then dcbf after read to invalidate any speculatively fetched clean lines.
        DCFlushRange(rawHdr, kTmsHeaderBytes);
        int got = FAFread(rawHdr, 1, kTmsHeaderBytes, fh);
        DCFlushRange(rawHdr, kTmsHeaderBytes);
        FAFclose(fh);
        TmsResult res = (got != static_cast<int>(kTmsHeaderBytes))
                            ? kTmsErrIoRead
                            : tmsUnpackAndValidateHeader(rawHdr, kTmsHeaderBytes, outHdr);
        freeNetPtr(rawHdr);
        return res;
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
        if (savestate::loadingFiles() || !storage::cardInserted())
        {
            return kTmsErrIoOpen;
        }
        char path[storage::kPathMax];
        if (!storage::makePath(path, fileName, false))
        {
            return kTmsErrBadFileName;
        }
        u8* ioBuf = static_cast<u8*>(allocNetTransientZero(kTmsHeaderBytes + kTmsBounceBytes));
        if (ioBuf == NULL)
        {
            return kTmsErrIoOpen;
        }
        u8* rawHdr = ioBuf;
        u8* bounce = ioBuf + kTmsHeaderBytes;
        FAHandle* fh = FAFopen(path, "rb");
        if (fh == NULL)
        {
            freeNetPtr(ioBuf);
            return kTmsErrIoOpen;
        }
        DCFlushRange(rawHdr, kTmsHeaderBytes);
        int got = FAFread(rawHdr, 1, kTmsHeaderBytes, fh);
        DCFlushRange(rawHdr, kTmsHeaderBytes);
        if (got != static_cast<int>(kTmsHeaderBytes))
        {
            FAFclose(fh);
            freeNetPtr(ioBuf);
            return kTmsErrIoRead;
        }
        TmsResult res = tmsUnpackAndValidateHeader(rawHdr, kTmsHeaderBytes, outHdr);
        if (res == kTmsOk)
        {
            res = tmsCheckCompatibility(outHdr, compat);
        }
        if (res == kTmsOk)
        {
            // Refuse unreadable or truncated files before clobbering destination RAM.
            int onCard = storage::fileSize(fileName);
            if (onCard < 0 || static_cast<u32>(onCard) < kTmsHeaderBytes + outHdr.storedBytes)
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
        while (res == kTmsOk && tmsStreamNextStep(readPlan, dstSpans, spanCount, kTmsBounceBytes, ptr, bytes))
        {
            u32 dmaLen = (bytes + 31u) & ~31u;
            DCFlushRange(bounce, dmaLen);
            if (FAFread(bounce, 1, bytes, fh) != static_cast<int>(bytes))
            {
                res = kTmsErrIoRead;
                break;
            }
            DCFlushRange(bounce, dmaLen);
            memcpy(ptr, bounce, bytes);
            tmsStreamCommitStep(readPlan, ptr, bytes);
        }
        FAFclose(fh);
        freeNetPtr(ioBuf);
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
