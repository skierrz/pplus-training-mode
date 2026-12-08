#include "main/savestate/snapshot.h"

#include <OS/OSCache.h>
#include <OS/OSInterrupt.h>
#include <OS/OSLink.h>
#include <OS/OSTime.h>
#include <ft/ft_manager.h>
#include <gf/gf_heap_manager.h>
#include <gf/gf_memory_pool.h>
#include <gf/gf_pad_system.h>
#include <gm/gm_global.h>
#include <it/it_manager.h>
#include <sr/sr_common.h>
#include <types.h>

#include "shared/game/code_probe.h"
#include "shared/game/heap.h"
#include "shared/game/mem.h"
#include "shared/pplus_addrs.h"
#include "main/savestate/rle_codec.h"
#include "main/savestate/snd_reconcile.h"
#include "main/savestate/trace.h"
#include "shared/log.h"
#include "shared/perf.h"

extern "C" void* memcpy(void* dst, const void* src, unsigned long n);
extern "C" void* memset(void* dst, int c, unsigned long n);
extern "C" void GXDrawDone();
extern "C" void GXInvalidateVtxCache();
extern "C" void GXInvalidateTexAll();

// The region set, what a Training match's state is made of in memory, is
#include "main/savestate/snapshot_internal.h"

namespace tm {
namespace savestate {
    using namespace snap_detail;
    static OSModuleInfo* const* const kModuleHead = reinterpret_cast<OSModuleInfo* const*>(addrs::os::kModuleHead);
    static s32 (*const kOSDisableScheduler)() = reinterpret_cast<s32 (*)()>(addrs::os::kOSDisableScheduler);
    static s32 (*const kOSEnableScheduler)() = reinterpret_cast<s32 (*)()>(addrs::os::kOSEnableScheduler);

    // ---- the copy ------------------------------------------------------------

    // Waits for the GPU to finish what it may still read; sleeps on the
    // draw-done interrupt. The game's frame-buffer copy (fn_80023AE4) also
    // passes 0x80023D90 to GXSetDrawDoneCallback (0x80023BA8) when its
    // object's +0x74 flag is set; the callback variable (r13 -0x3B5C) read
    // 0 (measured; point in the frame not recorded).
    void snap_detail::waitGpuIdle()
    {
        GXDrawDone();
    }

    // After a stall of ours, count one pad sample so the loop runs no
    // catch-up steps (measured, setup not recorded: K traced frames for K
    // frames, every cycle). The main loop clamps +0x30 to 1-3 and passes it
    // to consumeFrameCounter (0x800172AC-0x800172D8).
    void forgetStall()
    {
        gfPadSystem* system = g_gfPadSystem;
        if (game::isRam(system))
        {
            BOOL level = OSDisableInterrupts();
            *reinterpret_cast<u32*>(reinterpret_cast<u32>(system) + kPadPendingSamples) = 1;
            OSRestoreInterrupts(level);
        }
    }

    static u32 checksumDataBaseline()
    {
        u32 h = 0;
        for (u32 i = 0; i < s_dataBaseCount; i++)
        {
            const DataSlice& sl = s_net->dataBase[i];
            h = ((h << 1) | (h >> 31)) + sl.modId;
            h = ((h << 1) | (h >> 31)) + sl.addr;
            h = ((h << 1) | (h >> 31)) + sl.len;
            h = hashPayload(h, sl.len, reinterpret_cast<const u32*>(s_chunks[0].addr + sl.bufOff));
        }
        return h;
    }

    static bool anyValidSlot()
    {
        for (u32 k = 0; k < kSlotCount; k++)
        {
            if (s_net->slot[k].valid)
            {
                return true;
            }
        }
        return false;
    }

    static u32 totalBankCapacity()
    {
        u32 total = 0;
        for (u32 i = 0; i < s_chunkCount; i++)
        {
            total += s_chunks[i].len;
        }
        return total;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    void snap_detail::ensureDataBaseline(bool legacy)
    {
        if (legacy || s_dataBaseCount != 0 || s_baseEndPos != 0 || s_chunkCount == 0 || anyValidSlot())
        {
            return;
        }
        if (totalBankCapacity() < kMinDataBaseBankBytes)
        {
            return;
        }
        u32 maxCap = kMaxDataBaseBytes;
        u32 halfChunk0 = s_chunks[0].len >> 1;
        if (maxCap > halfChunk0)
        {
            maxCap = halfChunk0;
        }
        Writer bw = {NULL, 0, 0, 0, 0, 0, 0, false, false, false, false, false, 0, 0, 0, 0, 0, 0, true, 0, 0, 0};
        kOSDisableScheduler();
        bw.irqLevel = OSDisableInterrupts();
#ifdef TM_PERF
        bw.irqStart = OSGetTick();
#endif
        u32 pos = 0;
        u32 sliceCount = 0;
        OSModuleInfo* m = *kModuleHead;
        for (u32 count = 0; game::isRam(m) && count < 64 && sliceCount < kMaxDataSlices; count++)
        {
            u32 secCount = 0u;
            const OSSectionInfo* secs = foreignModuleSections(m, secCount);
            if (secs != NULL)
            {
                if (5u < secCount)
                {
                    u32 off = secs[5].offset;
                    u32 sz = secs[5].size;
                    if ((off & OS_SECTIONINFO_EXEC) == 0 && sz >= kMinDataBaseSliceBytes && ((off | sz) & 3u) == 0u
                        && game::isRamSpan(off, sz) && !overlapsExcluded(off, off + sz))
                    {
                        u32 padded = (sz + 7u) & ~7u;
                        if (padded <= maxCap - pos)
                        {
                            u8* dst = reinterpret_cast<u8*>(s_chunks[0].addr + pos);
                            copyYielded(bw, dst, reinterpret_cast<const void*>(off), sz);
                            if (padded > sz)
                            {
                                for (u32 z = sz; z < padded; z++)
                                {
                                    dst[z] = 0;
                                }
                            }
                            DataSlice& sl = s_net->dataBase[sliceCount++];
                            sl.modId = m->id;
                            sl.addr = off;
                            sl.len = sz;
                            sl.bufOff = pos;
                            sl.checksum = hashPayload(0, sz, reinterpret_cast<const u32*>(dst));
                            pos += padded;
                        }
                    }
                }
            }
            m = m->link.next;
        }
        OSRestoreInterrupts(bw.irqLevel);
        kOSEnableScheduler();
        s_dataBaseCount = sliceCount;
        s_baseEndPos = pos;
        s_dataBaseChecksum = checksumDataBaseline();
        if (sliceCount > 0)
        {
            TM_LOG("savestate: .data baseline %u slices, %u B in chunk 0\n", sliceCount, pos);
        }
    }

    // False if any record header, compressed token stream, or .data baseline is
    // malformed or overwritten: zero bytes of live RAM are touched on failure.
    bool snap_detail::checkSlot(const Slot& slot, u32& sum)
    {
        u32 h = 0;
        for (u32 c = 0; c < s_chunkCount; c++)
        {
            u32 pos = slot.lo[c];
            while (pos + kRecordHeader <= slot.hi[c])
            {
                const RecordHeader* head = reinterpret_cast<const RecordHeader*>(s_chunks[c].addr + pos);
                u32 rawLen = head->rawLen;
                u32 storedLen = head->storedLen;
                u32 flags = head->flags;
                if (rawLen == 0u || storedLen == 0u || storedLen > slot.hi[c] - pos - kRecordHeader
                    || !game::isRamSpan(head->addr, rawLen))
                {
                    return false;
                }
                if ((flags & 0xFFFF0000u) != kRecFlagsMagic)
                {
                    return false;
                }
                u32 mode = flags & kRecModeMask;
                const u32* payload = reinterpret_cast<const u32*>(s_chunks[c].addr + pos + kRecordHeader);
                if (mode == kEncRaw)
                {
                    if (storedLen != rawLen)
                    {
                        return false;
                    }
                }
                else if (mode == kEncWordRle || mode == kEncDataDiffRle)
                {
                    if (((head->addr | rawLen | storedLen) & 3u) != 0u)
                    {
                        return false;
                    }
                    if (!validateWordRle(payload, storedLen >> 2, rawLen >> 2))
                    {
                        return false;
                    }
                    if (mode == kEncDataDiffRle)
                    {
                        u32 baseIdx = (flags & kRecBaseMask) >> kRecBaseShift;
                        if (!slot.usesDataBase || slot.baseGen != s_dataBaseGen || baseIdx >= s_dataBaseCount)
                        {
                            return false;
                        }
                        const DataSlice& sl = s_net->dataBase[baseIdx];
                        if (head->addr < sl.addr || rawLen > sl.len || (head->addr - sl.addr) > (sl.len - rawLen))
                        {
                            return false;
                        }
                    }
                }
                else
                {
                    return false;
                }
                h = hashRecord(h, *head, payload);
                pos += kRecordHeader + ((storedLen + 7u) & ~7u);
            }
            if (pos != slot.hi[c])
            {
                return false;
            }
        }
        if (slot.usesDataBase)
        {
            if (slot.baseGen != s_dataBaseGen || checksumDataBaseline() != s_dataBaseChecksum)
            {
                return false;
            }
        }
        sum = h;
        return true;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

#ifdef TM_PERF
    // The whole-slot pass the check replaced, kept for the calibration.
    u32 snap_detail::checksumSlot(const Slot& slot)
    {
        u32 h = 0;
        for (u32 c = 0; c < s_chunkCount; c++)
        {
            const u32* p = reinterpret_cast<const u32*>(s_chunks[c].addr + slot.lo[c]);
            const u32* e = reinterpret_cast<const u32*>(s_chunks[c].addr + slot.hi[c]);
            for (; p < e; p++)
            {
                h = ((h << 1) | (h >> 31)) + *p;
            }
        }
        return h;
    }
#endif

    // Evaluates one of the 6 zero-conflict MEM2 heaps:
    //   0    mandatory primary (Fighter4Resource, 5.325 MiB; free in 2P & 3P)
    //   1    opportunistic secondary (Fighter3Resource, 5.325 MiB; free in 2P)
    //   2..3 opportunistic Tier-1 (ItemExtraResource, StockResource 0x3D)
    //   4..5 opportunistic Tier-2 (Fighter4Resource2, Fighter3Resource2, +1.14 MiB)
    // PokemonResource (0x26) holds extra, and FighterTechqniq (0x1F) stays
    // dedicated to Final Smashes / lazy Recording.
    static bool candidateHeapSpec(u32 idx, u8& heapId, bool& exclusive, u8& exclSlot, u32& outSize)
    {
        struct Spec {
            u8 heapId;
            u8 exclusive;
            u32 minLargest;
            u32 reserve;
            u32 minOut;
        };
        static const Spec kSpecs[6] = {
            {static_cast<u8>(Heaps::Fighter4Resource),  1, 0x100000u, 0x40u,         0x100000u},
            {static_cast<u8>(Heaps::Fighter3Resource),  1, 0x100000u, 0x40u,         0x100000u},
            {static_cast<u8>(Heaps::ItemExtraResource), 1, 0x20000u,  0x40u,         0x10000u},
            {static_cast<u8>(kHeapStockResource),       0, kStockReserve + 0x8000u, kStockReserve, 0x8000u},
            {static_cast<u8>(Heaps::Fighter4Resource2), 1, 0x40000u,  0x40u,         0x40000u},
            {static_cast<u8>(Heaps::Fighter3Resource2), 1, 0x40000u,  0x40u,         0x40000u}
        };
        exclSlot = kNoExclSlot;
        outSize = 0;
        if (idx >= 6u)
        {
            return false;
        }
        const Spec& sp = kSpecs[idx];
        heapId = sp.heapId;
        exclusive = sp.exclusive != 0;
        if (sp.heapId == Heaps::Fighter3Resource || sp.heapId == Heaps::Fighter3Resource2)
        {
            u32 entries = game::isRam(g_ftManager) ? g_ftManager->getEntryCount() : 0u;
            if (entries > 2u)
            {
                return false;
            }
        }
        if (!exclusive)
        {
            if (game::code_probe::resolve50ccStockHandle() == 0u || poolOf(heapId) == 0
                || !game::isRam(g_HeapInfos[heapId].m_name)
                || fnv1aStr(g_HeapInfos[heapId].m_name) != kStockResourceHash)
            {
                return false;
            }
        }
        game::HeapUsage u;
        if (!game::heapUsage(heapId, u) || (exclusive && u.allocated != 0) || u.largest < sp.minLargest)
        {
            return false;
        }
        outSize = (u.largest - sp.reserve) & ~0x1Fu;
        return outSize >= sp.minOut;
    }

    bool snap_detail::hasChunkHeap(u8 heapId)
    {
        for (u32 i = 0; i < s_chunkCount; i++)
        {
            if (s_chunks[i].heapId == heapId)
            {
                return true;
            }
        }
        return false;
    }

    u32 probeEligibleBankBytes()
    {
        if (s_chunkCount != 0)
        {
            return totalBankCapacity();
        }
        u32 total = 0;
        for (u32 i = 0; i < 6; i++)
        {
            u8 hid = 0;
            bool excl = false;
            u8 eslot = kNoExclSlot;
            u32 sz = 0;
            if (candidateHeapSpec(i, hid, excl, eslot, sz))
            {
                total += sz;
            }
            else if (i == 0)
            {
                return 0;
            }
        }
        return total;
    }

    u32 bankCapacityBytes()
    {
        return totalBankCapacity();
    }

    u32 dataBaselineBytes()
    {
        return s_baseEndPos;
    }

    u32 maxObservedSlotBytes()
    {
        return s_maxObservedSlotBytes;
    }

    static bool harvestOptionalRange(u32 startIdx, u32 endIdx)
    {
        bool added = false;
        for (u32 i = startIdx; i < endIdx && s_chunkCount < kMaxChunks; i++)
        {
            u8 hid = 0;
            bool excl = false;
            u8 eslot = kNoExclSlot;
            u32 sz = 0;
            if (!candidateHeapSpec(i, hid, excl, eslot, sz) || hasChunkHeap(hid))
            {
                continue;
            }
            void* p = gfHeapManager::alloc(static_cast<Heaps::HeapType>(hid), sz);
            if (!game::isRam(p) || !game::isRam(reinterpret_cast<u8*>(p) + sz - 1))
            {
                if (p != NULL)
                {
                    gfHeapManager::free(p);
                }
                continue;
            }
            Chunk& c = s_chunks[s_chunkCount++];
            c.addr = reinterpret_cast<u32>(p);
            c.len = sz;
            c.heapId = hid;
            c.exclusiveHeap = excl;
            c.exclSlot = eslot;
            if (eslot < kMaxOwnExclusions)
            {
                setOwnExclusionAt(eslot, c.addr, c.len);
            }
            added = true;
        }
        if (added)
        {
            u32 cap = totalBankCapacity();
            for (u32 k = 0; k < kSlotCount; k++)
            {
                s_net->info[k].capacity = cap;
            }
        }
        return added;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    bool snap_detail::takeBuffers()
    {
        if (s_chunkCount != 0)
        {
            return s_net != NULL;
        }
        // Mandatory primary chunk: Fighter4Resource (free in both 2P and 3P).
        u8 primId = 0;
        u32 primSz = 0;
        bool excl = false;
        u8 eslot = kNoExclSlot;
        if (!candidateHeapSpec(0, primId, excl, eslot, primSz))
        {
            return false;
        }
        if (!ensureNet())
        {
            return false;
        }
        void* p = gfHeapManager::alloc(static_cast<Heaps::HeapType>(primId), primSz);
        if (!game::isRam(p) || !game::isRam(reinterpret_cast<u8*>(p) + primSz - 1))
        {
            if (p != NULL)
            {
                gfHeapManager::free(p);
            }
            release();
            return false;
        }
        Chunk& c = s_chunks[s_chunkCount++];
        c.addr = reinterpret_cast<u32>(p);
        c.len = primSz;
        c.heapId = primId;
        c.exclusiveHeap = true;
        c.exclSlot = kNoExclSlot;

        // Opportunistic secondary + Tier-1 + Tier-2 spare heaps:
        //   1: Fighter3Resource (5.325 MiB, free in 2P)
        //   2: ItemExtraResource (205 KiB)
        //   3: StockResource (0x3D free tail)
        //   4: Fighter4Resource2 (583.5 KiB, free in 2P & 3P)
        //   5: Fighter3Resource2 (583.5 KiB, free in 2P)
        harvestOptionalRange(1, 6);
        u32 cap = totalBankCapacity();
        for (u32 k = 0; k < kSlotCount; k++)
        {
            s_net->info[k].capacity = cap;
        }
        u32 c1Addr = s_chunkCount > 1 ? s_chunks[1].addr : 0u;
        u32 c1Len = s_chunkCount > 1 ? s_chunks[1].len : 0u;
        TM_LOG("savestate: slot buffers %08x+%x, %08x+%x (%u chunks, %u B total)\n", s_chunks[0].addr, s_chunks[0].len,
               c1Addr, c1Len, s_chunkCount, cap);
        return true;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // Where a slot begins and ends, in chunk order (chunk, offset).
    bool snap_detail::firstOf(const Slot& slot, u32& chunk, u32& pos)
    {
        for (u32 c = 0; c < s_chunkCount; c++)
        {
            if (slot.hi[c] > slot.lo[c])
            {
                chunk = c;
                pos = slot.lo[c];
                return true;
            }
        }
        return false;
    }

    static bool lastOf(const Slot& slot, u32& chunk, u32& pos)
    {
        for (u32 c = s_chunkCount; c-- > 0;)
        {
            if (slot.hi[c] > slot.lo[c])
            {
                chunk = c;
                pos = slot.hi[c];
                return true;
            }
        }
        return false;
    }

    static u32 lin(u32 chunk, u32 pos)
    {
        return (chunk << 28) + pos;
    }

    // Writes the region set into `slot` from (chunk, pos), never reaching
    // (limitChunk, limitPos), while computing layout, archives, and checksum.
    bool snap_detail::write(Slot& slot, u32 chunk, u32 pos, u32 limitChunk, u32 limitPos, bool legacy, Writer& w,
                      bool& walked, u32* layout, u32* archives)
    {
        for (u32 c = 0; c < kMaxChunks; c++)
        {
            slot.lo[c] = 0;
            slot.hi[c] = 0;
        }
        slot.lo[chunk] = pos;
        slot.tailChunk = kMaxChunks;
        slot.tailPos = 0;
        slot.usesDataBase = false;
        slot.baseGen = s_dataBaseGen;
        Writer fresh = {&slot, limitChunk, limitPos, chunk, pos, 0, 0, false, false, false, legacy, false, 0, 0, 0, 0,
                        0, 0, !legacy, 0, 0, 0};
        w = fresh;
        kOSDisableScheduler();
        w.irqLevel = OSDisableInterrupts();
#ifdef TM_PERF
        w.irqStart = OSGetTick();
#endif
        captureSoundState(slot);
        walked = walkAll(w, layout, archives);
        if (w.chunk < kMaxChunks)
        {
            slot.hi[w.chunk] = w.pos;
        }
        slot.usesDataBase = w.usesDataBase;
#ifdef TM_PERF
        u32 tailDelta = OSGetTick() - w.irqStart;
        if (tailDelta > w.maxIrqOffTicks)
        {
            w.maxIrqOffTicks = tailDelta;
        }
#endif
        OSRestoreInterrupts(w.irqLevel);
        kOSEnableScheduler();
        return walked && !w.overflow;
    }

    void invalidate(int which)
    {
        if (s_net != NULL && which >= 0 && which < kSlotCount)
        {
            s_net->slot[which].valid = false;
            s_net->info[which].valid = false;
        }
    }

    bool droppedOther()
    {
        return s_droppedMask != 0u;
    }

    u8 droppedQuickMask()
    {
        return s_droppedMask;
    }

#ifdef __MWERKS__
#pragma force_active on
#endif
    void setOwnExclusionAt(u32 index, u32 addr, u32 len)
    {
        if (index < kMaxOwnExclusions)
        {
            s_own[index].addr = addr;
            s_own[index].len = len;
        }
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif

    void setOwnExclusion(u32 addr, u32 len)
    {
        setOwnExclusionAt(0, addr, len);
    }

    struct SlotSpan {
        u32 sc;
        u32 sp;
        u32 ec;
        u32 ep;
        u32 bytes;
    };

    static u32 spanBytes(u32 sc, u32 sp, u32 lc, u32 lp)
    {
        if (lin(sc, sp) >= lin(lc, lp))
        {
            return 0u;
        }
        if (sc == lc)
        {
            return lp - sp;
        }
        u32 total = s_chunks[sc].len - sp;
        for (u32 c = sc + 1; c < lc; c++)
        {
            total += s_chunks[c].len;
        }
        return total + lp;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    // Slides all valid slots in ascending chunk order down to (0, s_baseEndPos),
    // preserving record boundaries, tailChunk/tailPos, and checksums verbatim.
    static bool compactSlots(u32& outChunk, u32& outPos)
    {
        u32 order[kSlotCount];
        u32 orderLin[kSlotCount];
        u32 count = 0;
        for (u32 k = 0; k < kSlotCount; k++)
        {
            u32 fc = 0, fp = 0;
            if (s_net->slot[k].valid && firstOf(s_net->slot[k], fc, fp))
            {
                u32 fl = lin(fc, fp);
                u32 pos = count++;
                while (pos > 0 && orderLin[pos - 1] > fl)
                {
                    order[pos] = order[pos - 1];
                    orderLin[pos] = orderLin[pos - 1];
                    pos--;
                }
                order[pos] = k;
                orderLin[pos] = fl;
            }
        }
        // Pass 0 dry-runs every surviving slot's records and destination bounds
        // before pass 1 moves any bytes so a corrupt record cannot leave the
        // bank half-compacted.
        u32 dstC = 0;
        u32 dstPos = s_baseEndPos;
        for (int pass = 0; pass < 2; pass++)
        {
            bool apply = (pass != 0);
            dstC = 0;
            dstPos = s_baseEndPos;
            for (u32 idx = 0; idx < count; idx++)
            {
                Slot& slot = s_net->slot[order[idx]];
                u32 newLo[kMaxChunks];
                u32 newHi[kMaxChunks];
                if (apply)
                {
                    memset(newLo, 0, sizeof(newLo));
                    memset(newHi, 0, sizeof(newHi));
                }
                u32 newTailChunk = kMaxChunks;
                u32 newTailPos = 0;
                bool started = false;
                for (u32 srcC = 0; srcC < s_chunkCount; srcC++)
                {
                    u32 srcPos = slot.lo[srcC];
                    while (srcPos + kRecordHeader <= slot.hi[srcC])
                    {
                        const RecordHeader* head = reinterpret_cast<const RecordHeader*>(s_chunks[srcC].addr + srcPos);
                        u32 avail = slot.hi[srcC] - srcPos - kRecordHeader;
                        u32 aligned = (head->storedLen + 7u) & ~7u;
                        if (head->storedLen > avail || aligned > avail)
                        {
                            return false;
                        }
                        u32 recTotal = kRecordHeader + aligned;
                        while (dstC < s_chunkCount && recTotal > s_chunks[dstC].len - dstPos)
                        {
                            dstC++;
                            dstPos = 0;
                        }
                        if (dstC >= s_chunkCount)
                        {
                            return false;
                        }
                        if (apply)
                        {
                            if (!started || newHi[dstC] == 0)
                            {
                                newLo[dstC] = dstPos;
                                started = true;
                            }
                            if (newTailChunk == kMaxChunks
                                && (srcC > slot.tailChunk || (srcC == slot.tailChunk && srcPos >= slot.tailPos)))
                            {
                                newTailChunk = dstC;
                                newTailPos = dstPos;
                            }
                            if (dstC != srcC || dstPos != srcPos)
                            {
                                u32* d = reinterpret_cast<u32*>(s_chunks[dstC].addr + dstPos);
                                const u32* s = reinterpret_cast<const u32*>(s_chunks[srcC].addr + srcPos);
                                u32 words = recTotal >> 2;
                                for (u32 wi = 0; wi < words; wi++)
                                {
                                    d[wi] = s[wi];
                                }
                            }
                        }
                        dstPos += recTotal;
                        if (apply)
                        {
                            newHi[dstC] = dstPos;
                        }
                        srcPos += recTotal;
                    }
                }
                if (apply)
                {
                    for (u32 c = 0; c < kMaxChunks; c++)
                    {
                        slot.lo[c] = newLo[c];
                        slot.hi[c] = newHi[c];
                    }
                    slot.tailChunk = newTailChunk;
                    slot.tailPos = newTailPos;
                }
            }
        }
        if (dstC < s_chunkCount && dstPos + kMinRoom > s_chunks[dstC].len && dstC + 1 < s_chunkCount)
        {
            dstC++;
            dstPos = 0;
        }
        outChunk = dstC < s_chunkCount ? dstC : (s_chunkCount - 1);
        outPos = dstC < s_chunkCount ? dstPos : s_chunks[s_chunkCount - 1].len;
        return true;
    }

    bool snap_detail::placeAndWrite(int which, bool legacy, bool allowEvict, Writer& w, bool& walked, u32* layout,
                              u32* archives)
    {
        Slot& slot = s_net->slot[which];
        u32 endChunk = s_chunkCount - 1;
        u32 endPos = s_chunks[endChunk].len;

        // Collect all other valid slot intervals sorted by start linear offset.
        SlotSpan used[kSlotCount];
        u32 usedCount = 0;
        for (u32 k = 0; k < kSlotCount; k++)
        {
            if (static_cast<int>(k) == which || !s_net->slot[k].valid)
            {
                continue;
            }
            u32 fc = 0, fp = 0, lc = 0, lp = 0;
            if (!firstOf(s_net->slot[k], fc, fp) || !lastOf(s_net->slot[k], lc, lp))
            {
                continue;
            }
            u32 fl = lin(fc, fp);
            u32 ins = usedCount++;
            while (ins > 0 && lin(used[ins - 1].sc, used[ins - 1].sp) > fl)
            {
                used[ins] = used[ins - 1];
                ins--;
            }
            used[ins].sc = fc;
            used[ins].sp = fp;
            used[ins].ec = lc;
            used[ins].ep = lp;
            used[ins].bytes = spanBytes(fc, fp, lc, lp);
        }

        // Enumerate free gaps in [(0, s_baseEndPos), (endChunk, endPos)) and
        // sort descending by capacity so we probe the largest gap first.
        SlotSpan gaps[kSlotCount + 1];
        u32 gapCount = 0;
        u32 totalFree = 0;
        u32 curC = 0;
        u32 curP = s_baseEndPos;
        for (u32 i = 0; i <= usedCount; i++)
        {
            u32 limC = i < usedCount ? used[i].sc : endChunk;
            u32 limP = i < usedCount ? used[i].sp : endPos;
            u32 gb = spanBytes(curC, curP, limC, limP);
            if (gb >= kMinRoom)
            {
                totalFree += gb;
                u32 ins = gapCount++;
                while (ins > 0 && gaps[ins - 1].bytes < gb)
                {
                    gaps[ins] = gaps[ins - 1];
                    ins--;
                }
                gaps[ins].sc = curC;
                gaps[ins].sp = curP;
                gaps[ins].ec = limC;
                gaps[ins].ep = limP;
                gaps[ins].bytes = gb;
            }
            if (i < usedCount)
            {
                curC = used[i].ec;
                curP = used[i].ep;
            }
        }

        bool ok = false;
        for (u32 g = 0; g < gapCount && !ok && walked; g++)
        {
            ok = write(slot, gaps[g].sc, gaps[g].sp, gaps[g].ec, gaps[g].ep, legacy, w, walked,
                       legacy ? NULL : layout, legacy ? NULL : archives);
        }
        if (!ok && walked && usedCount > 0 && totalFree >= kMinCompactThreshold)
        {
            u32 tc = 0, tp = 0;
            if (compactSlots(tc, tp) && spanBytes(tc, tp, endChunk, endPos) >= kMinRoom)
            {
                ok = write(slot, tc, tp, endChunk, endPos, legacy, w, walked, legacy ? NULL : layout,
                           legacy ? NULL : archives);
            }
        }
        if (!ok && walked && which == kSlotRecording && allowEvict)
        {
            // Evict quick slots one by one (oldest non-0 slot first, slot 0 last)
            // until the recording's start state fits cleanly.
            while (!ok && walked)
            {
                int victim = -1;
                for (int s = 1; s < kMaxQuickSlots; s++)
                {
                    if (s_net->slot[s].valid && (victim < 0 || s_net->info[s].loopPass < s_net->info[victim].loopPass))
                    {
                        victim = s;
                    }
                }
                if (victim < 0 && s_net->slot[kSlotQuick].valid)
                {
                    victim = kSlotQuick;
                }
                if (victim < 0)
                {
                    break;
                }
                invalidate(victim);
                s_droppedMask |= static_cast<u8>(1u << victim);
                u32 tc = 0, tp = s_baseEndPos;
                if (anyValidSlot() && !compactSlots(tc, tp))
                {
                    // Compaction failed (corrupt slot metadata): clear all
                    // remaining slots so write() never overwrites live slots.
                    for (int s = 0; s < kSlotCount; s++)
                    {
                        if (s != which && s_net->slot[s].valid)
                        {
                            invalidate(s);
                            if (s < kMaxQuickSlots)
                            {
                                s_droppedMask |= static_cast<u8>(1u << s);
                            }
                        }
                    }
                    tc = 0;
                    tp = s_baseEndPos;
                }
                ok = write(slot, tc, tp, endChunk, endPos, legacy, w, walked, legacy ? NULL : layout,
                           legacy ? NULL : archives);
            }
        }
        return ok;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
}
}
