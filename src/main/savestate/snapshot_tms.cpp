#include "main/savestate/snapshot.h"

#include <gf/gf_memory_pool.h>
#include <cstdio>
#include <string.h>

#include "extra/tms_streamer.h"
#include "main/savestate/bank_plan_core.h"
#include "main/savestate/snapshot_internal.h"
#include "main/savestate/tms_format.h"
#include "main/storage/notice.h"

namespace tm {
namespace savestate {
    using namespace snap_detail;

    static u32 mixTms(u32 h, u32 v)
    {
        return (h ^ v) * 16777619u;
    }

    static u32 hashSlotSoundArcs(const Slot& slot)
    {
        u32 h = 2166136261u;
        h = mixTms(h, slot.dynSndGroupCount);
        h = mixTms(h, slot.sndArcCount);
        for (u8 k = 0; k < slot.sndArcCount; k++)
        {
            h = mixTms(mixTms(mixTms(h, slot.sndArcs[k].arcAddr), slot.sndArcs[k].sndGroup),
                       static_cast<u32>(slot.sndArcs[k].handle));
        }
        return h;
    }

    static void fillTmsCompat(const TmsBankView& bv, TmsCompatContext& ctx, u32 layout, u32 archives,
                              const u8 setup[kTmsSetupWords], const Slot& sndSlot)
    {
        memset(&ctx, 0, sizeof(ctx));
        ctx.codesetSig = tmsCodesetSig();
        ctx.layoutHash = mixTms(mixTms(layout, bv.dataBaseCount), bv.dataBaseChecksum);
        ctx.archivesHash = archives;
        ctx.sndArcsHash = hashSlotSoundArcs(sndSlot);
        for (u32 i = 0u; i < kTmsSetupWords; i++)
        {
            ctx.setup[i] = setup[i];
        }
        ctx.maxBankBytes = bv.bankCapacity;
    }

    static bool findSingleChunkGap(const TmsBankView& bv, int which, u32 needBytes, u32& outChunk, u32& outPos)
    {
        u32 chunkLens[kMaxChunks];
        for (u32 c = 0; c < bv.chunkCount; c++)
        {
            chunkLens[c] = bv.chunks[c].len;
        }
        BankSlotSpan used[kSlotCount];
        u32 usedCount = 0;
        for (u32 k = 0; k < kSlotCount; k++)
        {
            if (static_cast<int>(k) == which || !bv.net->slot[k].valid)
            {
                continue;
            }
            u32 fc = 0, fp = 0, lc = 0, lp = 0;
            if (!firstOf(bv.net->slot[k], fc, fp) || !lastOf(bv.net->slot[k], lc, lp))
            {
                continue;
            }
            BankSlotSpan sp;
            sp.sc = fc;
            sp.sp = fp;
            sp.ec = lc;
            sp.ep = lp;
            sp.bytes = bankSpanBytes(chunkLens, bv.chunkCount, fc, fp, lc, lp);
            bankInsertUsedSpan(used, usedCount, sp);
        }
        BankSlotSpan gaps[kSlotCount + 1];
        u32 gapCount = 0;
        bankEnumerateGaps(chunkLens, bv.chunkCount, bv.baseEndPos, used, usedCount, kMinRoom, gaps, gapCount);
        for (u32 g = 0; g < gapCount; g++)
        {
            for (u32 c = gaps[g].sc; c <= gaps[g].ec && c < bv.chunkCount; c++)
            {
                u32 lo = (c == gaps[g].sc) ? gaps[g].sp : 0u;
                u32 hi = (c == gaps[g].ec) ? gaps[g].ep : bv.chunks[c].len;
                lo = (lo + 7u) & ~7u;
                if (hi > lo && (hi - lo) >= needBytes)
                {
                    outChunk = c;
                    outPos = lo;
                    return true;
                }
            }
        }
        return false;
    }

    TmsResult exportSlotToSd(int which, const char* fileName)
    {
        TmsBankView bv;
        tmsBankView(bv);
        if (bv.net == NULL || which < 0 || which >= kSlotCount || !bv.net->slot[which].valid)
        {
            return kTmsErrInvalidArg;
        }
        const Slot& slot = bv.net->slot[which];
        const SlotInfo& info = bv.net->info[which];
        TmsSpan spans[kMaxChunks];
        u32 spanCount = 0u;
        u32 totalStored = 0u;
        u32 maxSpan = 0u;
        for (u32 c = 0; c < bv.chunkCount; c++)
        {
            if (slot.hi[c] > slot.lo[c])
            {
                u32 len = slot.hi[c] - slot.lo[c];
                spans[spanCount].ptr = reinterpret_cast<u8*>(bv.chunks[c].addr + slot.lo[c]);
                spans[spanCount].bytes = len;
                spanCount++;
                totalStored += len;
                if (len > maxSpan)
                {
                    maxSpan = len;
                }
            }
        }
        if (spanCount == 0u || totalStored == 0u)
        {
            return kTmsErrInvalidArg;
        }
        TmsCompatContext compat;
        fillTmsCompat(bv, compat, slot.layout, slot.archives, slot.setup, slot);
        TmsHeader hdr;
        memset(&hdr, 0, sizeof(hdr));
        hdr.flags = kTmsFlagRle | (slot.usesDataBase ? kTmsFlagDataDiff : 0u);
        hdr.layoutHash = compat.layoutHash;
        hdr.archivesHash = compat.archivesHash;
        hdr.sndArcsHash = compat.sndArcsHash;
        hdr.codesetSig = compat.codesetSig;
        for (u32 i = 0u; i < kTmsSetupWords; i++)
        {
            hdr.setup[i] = compat.setup[i];
        }
        hdr.stageId = static_cast<u16>((static_cast<u16>(slot.setup[0]) << 8) | slot.setup[1]);
        u8 fCount = 0u;
        for (int i = 0; i < 4; i++)
        {
            hdr.fighterKinds[i] = slot.setup[2 + 3 * i];
            hdr.costumes[i] = slot.setup[4 + 3 * i];
            if (slot.setup[3 + 3 * i] != 3u)
            {
                fCount++;
            }
        }
        hdr.fighterCount = fCount < 2u ? 2u : (fCount > 4u ? 4u : fCount);
        hdr.slotEncoding = slot.usesDataBase ? 2u : 1u;
        hdr.segmentCount = info.segments > 0u ? info.segments : 1u;
        hdr.rawBytes = info.bytes > 0u ? info.bytes : totalStored;
        hdr.storedBytes = totalStored;
        hdr.chunkCount = spanCount;
        hdr.maxChunkBytes = maxSpan;
        hdr.frameNumber = info.frame;
        return extra::tmsSaveSpansToSd(fileName, hdr, spans, spanCount);
    }

    TmsResult importSlotFromSd(int which, const char* fileName, u32 loopPass)
    {
        if (which < 0 || which >= kSlotCount)
        {
            return kTmsErrInvalidArg;
        }
        if (!takeBuffers())
        {
            return kTmsErrTooBig;
        }
        ensureDataBaseline(false);
        TmsBankView bv;
        tmsBankView(bv);
        if (bv.net == NULL)
        {
            return kTmsErrTooBig;
        }
        u8 setup[kTmsSetupWords];
        u32 layout = 0u, archives = 0u;
        if (!readSetup(setup) || !fingerprint(layout, archives))
        {
            return kTmsErrMismatchLayout;
        }
        Slot sndProbe;
        memset(&sndProbe, 0, sizeof(sndProbe));
        captureSoundState(sndProbe);
        TmsCompatContext compat;
        fillTmsCompat(bv, compat, layout, archives, setup, sndProbe);

        // Inspect header and verify full match compatibility BEFORE touching RAM slots.
        TmsHeader hdr;
        memset(&hdr, 0, sizeof(hdr));
        TmsResult ir = extra::tmsInspectFileOnSd(fileName, hdr);
        if (ir != kTmsOk)
        {
            return ir;
        }
        TmsResult cr = tmsCheckCompatibility(hdr, compat);
        if (cr != kTmsOk)
        {
            return cr;
        }

        // Reserve one contiguous single-chunk span so no record splits across chunks.
        u32 dstC = 0u, dstPos = 0u;
        bool placed = findSingleChunkGap(bv, which, hdr.storedBytes, dstC, dstPos);
        if (!placed)
        {
            invalidate(which);
            u32 tc = 0u, tp = bv.baseEndPos;
            if (compactSlots(tc, tp))
            {
                placed = findSingleChunkGap(bv, which, hdr.storedBytes, dstC, dstPos);
            }
        }
        if (!placed && which != kSlotRecording)
        {
            while (!placed)
            {
                bool qValid[kMaxQuickSlots];
                u32 qPass[kMaxQuickSlots];
                for (int s = 0; s < kMaxQuickSlots; s++)
                {
                    qValid[s] = (s != which) && bv.net->slot[s].valid;
                    qPass[s] = bv.net->info[s].loopPass;
                }
                int victim = bankPickEvictVictim(qValid, qPass, kMaxQuickSlots, which);
                if (victim < 0)
                {
                    break;
                }
                invalidate(victim);
                u32 tc = 0u, tp = bv.baseEndPos;
                if (!compactSlots(tc, tp))
                {
                    break;
                }
                placed = findSingleChunkGap(bv, which, hdr.storedBytes, dstC, dstPos);
            }
        }
        if (!placed)
        {
            return kTmsErrTooBig;
        }

        invalidate(which);
        TmsSpan dstSpan = {reinterpret_cast<u8*>(bv.chunks[dstC].addr + dstPos), hdr.storedBytes};
        TmsResult lr = extra::tmsLoadSpansFromSd(fileName, compat, &dstSpan, 1u, hdr);
        if (lr != kTmsOk)
        {
            return lr;
        }

        Slot& slot = bv.net->slot[which];
        memset(&slot, 0, sizeof(slot));
        slot.lo[dstC] = dstPos;
        slot.hi[dstC] = dstPos + hdr.storedBytes;
        slot.usesDataBase = (hdr.flags & kTmsFlagDataDiff) != 0u;
        slot.baseGen = bv.dataBaseGen;
        slot.layout = layout;
        slot.archives = archives;
        for (u32 i = 0u; i < kTmsSetupWords; i++)
        {
            slot.setup[i] = setup[i];
        }
        for (u8 k = 0; k < sndProbe.sndArcCount; k++)
        {
            slot.sndArcs[k] = sndProbe.sndArcs[k];
        }
        slot.sndArcCount = sndProbe.sndArcCount;
        slot.dynSndGroupCount = sndProbe.dynSndGroupCount;
        slot.sndArcOverflow = sndProbe.sndArcOverflow;
        slot.hasSndSnapshot = sndProbe.hasSndSnapshot;

        u32 sum = 0u;
        if (!checkSlot(slot, sum))
        {
            invalidate(which);
            return kTmsErrBadPayloadCrc;
        }
        slot.tailChunk = dstC;
        slot.tailPos = slot.hi[dstC];
        u32 pos = dstPos;
        while (pos + kRecordHeader <= slot.hi[dstC])
        {
            const RecordHeader* head = reinterpret_cast<const RecordHeader*>(bv.chunks[dstC].addr + pos);
            if (head->addr == bv.fixed0)
            {
                slot.tailPos = pos;
                break;
            }
            pos += kRecordHeader + ((head->storedLen + 7u) & ~7u);
        }
        slot.checksum = sum;
        slot.valid = true;

        SlotInfo& info = bv.net->info[which];
        info.valid = true;
        info.frame = hdr.frameNumber;
        info.loopPass = loopPass;
        info.bytes = hdr.rawBytes;
        info.storedBytes = hdr.storedBytes;
        info.segments = hdr.segmentCount;
        info.capacity = bv.bankCapacity;
        if (bv.maxObservedSlotBytes != NULL && hdr.storedBytes > *bv.maxObservedSlotBytes)
        {
            *bv.maxObservedSlotBytes = hdr.storedBytes;
        }
        return kTmsOk;
    }

    const char* tmsResultMessageText(TmsResult r)
    {
        if (r == kTmsOk) return "OK";
        if (r == kTmsErrIoOpen) return "File not found or SD unavailable";
        if (r == kTmsErrIoWrite) return "SD write failed";
        if (r == kTmsErrIoRead) return "SD read failed";
        if (r == kTmsErrMismatchSetup) return "Different stage, fighters, or costumes";
        if (r == kTmsErrMismatchLayout || r == kTmsErrMismatchCodeset) return "Memory layout or build changed";
        if (r == kTmsErrMismatchArchives || r == kTmsErrMismatchSndArcs) return "Loaded match files changed";
        if (r == kTmsErrTooBig) return "Not enough savestate memory";
        if (r == kTmsErrBadMagic || r == kTmsErrBadVersion || r == kTmsErrBadHeaderSize
            || r == kTmsErrBadHeaderCrc || r == kTmsErrBadPayloadCrc)
        {
            return "Corrupt or incompatible .tms file";
        }
        return "Savestate SD error";
    }

    u32 tmsSlotOp(u32 op, int arg, u32 loopPass, const char** outMsg, bool notify)
    {
        if (op == 15u)
        {
            if (outMsg != NULL)
            {
                *outMsg = tmsResultMessageText(static_cast<TmsResult>(arg));
            }
            return static_cast<u32>(kTmsOk);
        }
        if (arg < 0 || arg >= kMaxQuickSlots)
        {
            return static_cast<u32>(kTmsErrInvalidArg);
        }
        char name[16];
        snprintf(name, sizeof(name), "slot%d.tms", arg + 1);
        TmsResult r = (op == 13u) ? exportSlotToSd(arg, name)
                                  : (op == 14u ? importSlotFromSd(arg, name, loopPass) : kTmsErrInvalidArg);
        if (notify)
        {
            if (r == kTmsOk)
            {
                storage::notice(storage::kNoticeOk,
                                op == 13u ? "Saved slot%d.tms to SD" : "Loaded slot%d.tms (loads on resume)",
                                arg + 1);
            }
            else if (op == 13u && r == kTmsErrIoOpen)
            {
                storage::notice(storage::kNoticeError, "SD card locked or unavailable");
            }
            else
            {
                storage::notice(storage::kNoticeError, "%s", tmsResultMessageText(r));
            }
        }
        return static_cast<u32>(r);
    }
}
}
