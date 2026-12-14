#include "extra/tms_streamer.h"

#ifdef __MWERKS__
#include <OS/OSCache.h>
#include <gf/gf_memory_pool.h>
#include <revolution/FA.h>
#endif
#include <string.h>

#include "extra/net_alloc.h"
#include "main/savestate/rle_codec.h"
#include "main/savestate/savestate.h"
#include "main/savestate/snapshot_internal.h"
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
    enum {
        kTmsBounceBytes = 4096u,
        kTmsTileWords = 1024u // 4 KiB tile for kEncDataDiffRle expansion
    };
    TM_STATIC_ASSERT((kTmsHeaderBytes & 31u) == 0u, tm_tms_header_dma_aligned);
    static storage::Job* s_tmsMkJob = NULL;
    static const u8 kTmsZeros[8] = {0, 0, 0, 0, 0, 0, 0, 0};

    struct RleWordCursor {
        const u32* in;
        u32 len;
        u32 pos;
        u32 op;
        u32 rem;
        u32 val;

        void init(const u32* p, u32 words)
        {
            in = p;
            len = words;
            pos = 0u;
            op = 0u;
            rem = 0u;
            val = 0u;
        }

        bool next(u32& out)
        {
            while (rem == 0u)
            {
                if (pos >= len)
                {
                    return false;
                }
                u32 tag = in[pos++];
                op = tag >> kRleOpShift;
                rem = tag & kRleCountMask;
                if (rem == 0u || op > kRleOpLiteral)
                {
                    return false;
                }
                if (op == kRleOpConst)
                {
                    if (pos >= len)
                    {
                        return false;
                    }
                    val = in[pos++];
                }
                else if (op == kRleOpLiteral)
                {
                    if (rem > len - pos)
                    {
                        return false;
                    }
                }
            }
            rem--;
            if (op == kRleOpZero)
            {
                out = 0u;
            }
            else if (op == kRleOpConst)
            {
                out = val;
            }
            else
            {
                out = in[pos++];
            }
            return true;
        }
    };

    struct WriteSink {
        FAHandle* fh;
        u8* bounce;
        u32 bouncePos;
        u32 crcState;
        u32 totalBytes;
        u32 segments;
        bool ioErr;

        bool flush()
        {
            if (ioErr || fh == NULL || bouncePos == 0u)
            {
                bouncePos = 0u;
                return !ioErr;
            }
            u32 dmaLen = (bouncePos + 31u) & ~31u;
            if (dmaLen > bouncePos && dmaLen <= kTmsBounceBytes)
            {
                memset(bounce + bouncePos, 0, dmaLen - bouncePos);
            }
            DCFlushRange(bounce, dmaLen);
            if (FAFwrite(bounce, 1, bouncePos, fh) != static_cast<int>(bouncePos))
            {
                ioErr = true;
                bouncePos = 0u;
                return false;
            }
            bouncePos = 0u;
            return true;
        }

        bool emit(const void* data, u32 bytes)
        {
            if (ioErr || bytes == 0u)
            {
                return !ioErr;
            }
            crcState = tmsCrc32Update(crcState, data, bytes);
            totalBytes += bytes;
            if (fh == NULL)
            {
                return true;
            }
            const u8* src = static_cast<const u8*>(data);
            while (bytes > 0u)
            {
                u32 room = kTmsBounceBytes - bouncePos;
                u32 take = bytes < room ? bytes : room;
                memcpy(bounce + bouncePos, src, take);
                bouncePos += take;
                src += take;
                bytes -= take;
                if (bouncePos == kTmsBounceBytes && !flush())
                {
                    return false;
                }
            }
            return true;
        }

        bool emitZeroPad(u32 padBytes)
        {
            return padBytes == 0u || emit(kTmsZeros, padBytes);
        }
    };

    static bool streamExportRecords(const TmsSpan* spans, u32 spanCount, const DataSlice* dataBase,
                                    u32 dataBaseCount, u32 chunk0Addr, u32* rawTile, u32* encTile,
                                    WriteSink& sink)
    {
        for (u32 s = 0u; s < spanCount; s++)
        {
            const u8* base = spans[s].ptr;
            u32 spanLen = spans[s].bytes;
            u32 pos = 0u;
            while (pos + kRecordHeader <= spanLen)
            {
                const RecordHeader* head = reinterpret_cast<const RecordHeader*>(base + pos);
                u32 rawLen = head->rawLen;
                u32 storedLen = head->storedLen;
                u32 flags = head->flags;
                if (rawLen == 0u || storedLen == 0u || storedLen > spanLen - pos - kRecordHeader
                    || (flags & 0xFFFF0000u) != kRecFlagsMagic)
                {
                    return false;
                }
                u32 padded = (storedLen + 7u) & ~7u;
                if (padded > spanLen - pos - kRecordHeader)
                {
                    return false;
                }
                u32 mode = flags & kRecModeMask;
                if (mode != kEncDataDiffRle)
                {
                    if (!sink.emit(base + pos, kRecordHeader + padded))
                    {
                        return false;
                    }
                    sink.segments++;
                    pos += kRecordHeader + padded;
                    continue;
                }
                if (((head->addr | rawLen | storedLen) & 3u) != 0u || dataBase == NULL)
                {
                    return false;
                }
                u32 baseIdx = (flags & kRecBaseMask) >> kRecBaseShift;
                if (baseIdx >= dataBaseCount)
                {
                    return false;
                }
                const DataSlice& sl = dataBase[baseIdx];
                if (head->addr < sl.addr || rawLen > sl.len || (head->addr - sl.addr) > (sl.len - rawLen))
                {
                    return false;
                }
                const u32* baseWords = reinterpret_cast<const u32*>(chunk0Addr + sl.bufOff + (head->addr - sl.addr));
                RleWordCursor cur;
                cur.init(reinterpret_cast<const u32*>(base + pos + kRecordHeader), storedLen >> 2);
                u32 totalWords = rawLen >> 2;
                u32 offWords = 0u;
                while (offWords < totalWords)
                {
                    u32 tileWords = totalWords - offWords;
                    if (tileWords > kTmsTileWords)
                    {
                        tileWords = kTmsTileWords;
                    }
                    for (u32 w = 0u; w < tileWords; w++)
                    {
                        u32 diff = 0u;
                        if (!cur.next(diff))
                        {
                            return false;
                        }
                        rawTile[w] = diff ^ baseWords[offWords + w];
                    }
                    RecordHeader sub;
                    sub.addr = head->addr + (offWords << 2);
                    sub.rawLen = tileWords << 2;
                    const void* subPayload = rawTile;
                    if (tileWords >= 4u)
                    {
                        RleEncodeResult er = encodeWordRleBounded(rawTile, NULL, tileWords, encTile, tileWords - 1u);
                        if (er.complete && er.outWords > 0u && er.outWords < tileWords)
                        {
                            sub.storedLen = er.outWords << 2;
                            sub.flags = kRecFlagsMagic | static_cast<u32>(kEncWordRle);
                            subPayload = encTile;
                        }
                        else
                        {
                            sub.storedLen = sub.rawLen;
                            sub.flags = kRecFlagsMagic | static_cast<u32>(kEncRaw);
                        }
                    }
                    else
                    {
                        sub.storedLen = sub.rawLen;
                        sub.flags = kRecFlagsMagic | static_cast<u32>(kEncRaw);
                    }
                    u32 subPadded = (sub.storedLen + 7u) & ~7u;
                    if (!sink.emit(&sub, kRecordHeader) || !sink.emit(subPayload, sub.storedLen)
                        || !sink.emitZeroPad(subPadded - sub.storedLen))
                    {
                        return false;
                    }
                    sink.segments++;
                    offWords += tileWords;
                }
                pos += kRecordHeader + padded;
            }
            if (pos != spanLen)
            {
                return false;
            }
        }
        return sink.flush();
    }

    static bool readDmaExact(FAHandle* fh, u8* bounce, u32 bytes, u32& crcState)
    {
        u32 dmaLen = (bytes + 31u) & ~31u;
        DCFlushRange(bounce, dmaLen);
        if (FAFread(bounce, 1, bytes, fh) != static_cast<int>(bytes))
        {
            return false;
        }
        DCFlushRange(bounce, dmaLen);
        crcState = tmsCrc32Update(crcState, bounce, bytes);
        return true;
    }

    static TmsResult openAndCheckTmsHeader(const char* fileName, const TmsCompatContext& compat, u8* rawHdr,
                                           FAHandle*& outFh, TmsHeader& outHdr)
    {
        outFh = NULL;
        if (!tmsValidFileName(fileName))
        {
            return kTmsErrBadFileName;
        }
        if (savestate::loadingFiles() || !storage::cardInserted())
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
        DCFlushRange(rawHdr, kTmsHeaderBytes);
        int got = FAFread(rawHdr, 1, kTmsHeaderBytes, fh);
        DCFlushRange(rawHdr, kTmsHeaderBytes);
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
            int onCard = storage::fileSize(fileName);
            if (onCard < 0 || static_cast<u32>(onCard) < kTmsHeaderBytes + outHdr.storedBytes)
            {
                res = kTmsErrIoRead;
            }
        }
        if (res != kTmsOk)
        {
            FAFclose(fh);
            return res;
        }
        outFh = fh;
        return kTmsOk;
    }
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

    TmsResult tmsSaveSlotRecordsToSd(const char* fileName, TmsHeader& hdr, const TmsSpan* spans, u32 spanCount,
                                     const DataSlice* dataBase, u32 dataBaseCount, u32 chunk0Addr)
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
        const u32 tileBytes = kTmsTileWords * 4u;
        u8* ioBuf = static_cast<u8*>(allocNetTransientZero(kTmsHeaderBytes + kTmsBounceBytes + 2u * tileBytes));
        if (ioBuf == NULL)
        {
            return kTmsErrIoOpen;
        }
        u8* rawHdr = ioBuf;
        u8* bounce = ioBuf + kTmsHeaderBytes;
        u32* rawTile = reinterpret_cast<u32*>(bounce + kTmsBounceBytes);
        u32* encTile = rawTile + kTmsTileWords;

        // Pass 1: measure self-contained payload size, segment count, and CRC-32.
        WriteSink dry = {NULL, NULL, 0u, tmsCrc32Init(), 0u, 0u, false};
        if (!streamExportRecords(spans, spanCount, dataBase, dataBaseCount, chunk0Addr, rawTile, encTile, dry)
            || dry.totalBytes == 0u || dry.totalBytes > kTmsMaxPayloadBytes || (dry.totalBytes & 7u) != 0u)
        {
            freeNetPtr(ioBuf);
            return kTmsErrInvalidArg;
        }
        hdr.flags &= ~static_cast<u32>(kTmsFlagDataDiff);
        hdr.flags |= static_cast<u32>(kTmsFlagRle);
        hdr.slotEncoding = 1u;
        hdr.segmentCount = dry.segments > 0u ? dry.segments : 1u;
        hdr.storedBytes = dry.totalBytes;
        hdr.chunkCount = 1u;
        hdr.maxChunkBytes = dry.totalBytes;
        hdr.payloadCrc = tmsCrc32Finish(dry.crcState);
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
        if (res == kTmsOk)
        {
            WriteSink live = {fh, bounce, 0u, tmsCrc32Init(), 0u, 0u, false};
            if (!streamExportRecords(spans, spanCount, dataBase, dataBaseCount, chunk0Addr, rawTile, encTile, live))
            {
                res = live.ioErr ? kTmsErrIoWrite : kTmsErrInvalidArg;
            }
        }
        FAFclose(fh);
        freeNetPtr(ioBuf);
        if (res != kTmsOk)
        {
            FARemove(path);
        }
        TM_LOG("tms: save %s -> %d (%u B, %u segs, crc=%08x)\n", fileName, static_cast<int>(res), hdr.storedBytes,
               hdr.segmentCount, hdr.payloadCrc);
        return res;
#else
        (void)hdr;
        (void)dataBase;
        (void)dataBaseCount;
        (void)chunk0Addr;
        return kTmsErrIoOpen;
#endif
    }

    TmsResult tmsVerifyRecordsOnSd(const char* fileName, const TmsCompatContext& compat, TmsHeader& outHdr,
                                   u32& outMaxRecBytes)
    {
        outMaxRecBytes = 0u;
#ifdef __MWERKS__
        u8* ioBuf = static_cast<u8*>(allocNetTransientZero(kTmsHeaderBytes + kTmsBounceBytes));
        if (ioBuf == NULL)
        {
            return kTmsErrIoOpen;
        }
        u8* rawHdr = ioBuf;
        u8* bounce = ioBuf + kTmsHeaderBytes;
        FAHandle* fh = NULL;
        TmsResult res = openAndCheckTmsHeader(fileName, compat, rawHdr, fh, outHdr);
        if (res != kTmsOk)
        {
            freeNetPtr(ioBuf);
            return res;
        }
        u32 rem = outHdr.storedBytes;
        u32 crc = tmsCrc32Init();
        u32 maxRec = 0u;
        while (res == kTmsOk && rem > 0u)
        {
            if (rem < kRecordHeader)
            {
                res = kTmsErrBadPayloadCrc;
                break;
            }
            if (!readDmaExact(fh, bounce, kRecordHeader, crc))
            {
                res = kTmsErrIoRead;
                break;
            }
            RecordHeader head;
            memcpy(&head, bounce, kRecordHeader);
            u32 mode = head.flags & kRecModeMask;
            if (head.rawLen == 0u || head.storedLen == 0u || head.storedLen > 0xFFFFFFF0u
                || (head.flags & 0xFFFF0000u) != kRecFlagsMagic || mode > kEncDataDiffRle)
            {
                res = kTmsErrBadPayloadCrc;
                break;
            }
            u32 aligned = (head.storedLen + 7u) & ~7u;
            if (aligned > rem - kRecordHeader)
            {
                res = kTmsErrBadPayloadCrc;
                break;
            }
            u32 recTotal = kRecordHeader + aligned;
            if (recTotal > maxRec)
            {
                maxRec = recTotal;
            }
            u32 left = aligned;
            while (left > 0u)
            {
                u32 step = left < kTmsBounceBytes ? left : static_cast<u32>(kTmsBounceBytes);
                if (!readDmaExact(fh, bounce, step, crc))
                {
                    res = kTmsErrIoRead;
                    break;
                }
                left -= step;
            }
            rem -= recTotal;
        }
        FAFclose(fh);
        freeNetPtr(ioBuf);
        if (res == kTmsOk && tmsCrc32Finish(crc) != outHdr.payloadCrc)
        {
            res = kTmsErrBadPayloadCrc;
        }
        if (res == kTmsOk)
        {
            outMaxRecBytes = maxRec;
        }
        return res;
#else
        (void)fileName;
        (void)compat;
        memset(&outHdr, 0, sizeof(outHdr));
        return kTmsErrIoOpen;
#endif
    }

    TmsResult tmsLoadRecordsFromSd(const char* fileName, const TmsCompatContext& compat, const TmsChunkDst* dsts,
                                   u32 dstCount, TmsHeader& outHdr, u32* outLo, u32* outHi, u32 maxChunks)
    {
        if (dsts == NULL || dstCount == 0u || outLo == NULL || outHi == NULL || maxChunks == 0u)
        {
            return kTmsErrInvalidArg;
        }
        memset(outLo, 0, sizeof(u32) * maxChunks);
        memset(outHi, 0, sizeof(u32) * maxChunks);
#ifdef __MWERKS__
        u8* ioBuf = static_cast<u8*>(allocNetTransientZero(kTmsHeaderBytes + kTmsBounceBytes));
        if (ioBuf == NULL)
        {
            return kTmsErrIoOpen;
        }
        u8* rawHdr = ioBuf;
        u8* bounce = ioBuf + kTmsHeaderBytes;
        FAHandle* fh = NULL;
        TmsResult res = openAndCheckTmsHeader(fileName, compat, rawHdr, fh, outHdr);
        if (res != kTmsOk)
        {
            freeNetPtr(ioBuf);
            return res;
        }
        u32 segIdx = 0u;
        u32 curPos = dsts[0].lo;
        u32 rem = outHdr.storedBytes;
        u32 crc = tmsCrc32Init();
        while (res == kTmsOk && rem > 0u)
        {
            if (rem < kRecordHeader)
            {
                res = kTmsErrBadPayloadCrc;
                break;
            }
            if (!readDmaExact(fh, bounce, kRecordHeader, crc))
            {
                res = kTmsErrIoRead;
                break;
            }
            RecordHeader head;
            memcpy(&head, bounce, kRecordHeader);
            u32 aligned = (head.storedLen + 7u) & ~7u;
            if (head.rawLen == 0u || head.storedLen == 0u || head.storedLen > 0xFFFFFFF0u
                || (head.flags & 0xFFFF0000u) != kRecFlagsMagic || aligned > rem - kRecordHeader)
            {
                res = kTmsErrBadPayloadCrc;
                break;
            }
            u32 recTotal = kRecordHeader + aligned;
            while (segIdx < dstCount && (curPos > dsts[segIdx].hi || recTotal > dsts[segIdx].hi - curPos))
            {
                segIdx++;
                if (segIdx < dstCount)
                {
                    curPos = dsts[segIdx].lo;
                }
            }
            if (segIdx >= dstCount || dsts[segIdx].chunkIdx >= maxChunks)
            {
                res = kTmsErrTooBig;
                break;
            }
            u32 c = dsts[segIdx].chunkIdx;
            if (outHi[c] == 0u)
            {
                outLo[c] = curPos;
            }
            u8* dstPtr = reinterpret_cast<u8*>(dsts[segIdx].addr + curPos);
            memcpy(dstPtr, &head, kRecordHeader);
            u32 done = 0u;
            while (done < aligned)
            {
                u32 step = aligned - done;
                if (step > kTmsBounceBytes)
                {
                    step = kTmsBounceBytes;
                }
                if (!readDmaExact(fh, bounce, step, crc))
                {
                    res = kTmsErrIoRead;
                    break;
                }
                memcpy(dstPtr + kRecordHeader + done, bounce, step);
                done += step;
            }
            if (res == kTmsOk)
            {
                curPos += recTotal;
                outHi[c] = curPos;
                rem -= recTotal;
            }
        }
        FAFclose(fh);
        freeNetPtr(ioBuf);
        if (res == kTmsOk && tmsCrc32Finish(crc) != outHdr.payloadCrc)
        {
            res = kTmsErrBadPayloadCrc;
        }
        TM_LOG("tms: load %s -> %d (%u B)\n", fileName, static_cast<int>(res), outHdr.storedBytes);
        return res;
#else
        (void)fileName;
        (void)compat;
        memset(&outHdr, 0, sizeof(outHdr));
        return kTmsErrIoOpen;
#endif
    }
}
}
