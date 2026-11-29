#include "menu/bests_file.h"

#include <string.h>

#include "main/storage/file_io.h"
#include "main/storage/format.h"
#include "shared/log.h"
#include "shared/version.h"

namespace tm {
namespace menu {
namespace bests {
    using drills::PerCharBests;
    using drills::Session;
    using storage::FileHeader;

    // Format v1: FileHeader(32) + HeadV1(4) + u16 best[slotCount].
    // Format v2: FileHeader(32) + HeadV2(8) + u16 best[slotCount] + u16 perChar[slotCount][fighterCount].
    struct HeadV1 {
        u16 slotCount;
        u16 revision; // 0 in older files; raised when a drill's scoring rules change
    };

    struct HeadV2 {
        u16 slotCount;
        u16 revision;
        u16 fighterCount;
        u16 reserved;
    };

    enum {
        kMagic = 0x544D4246, // "TMBF"
        kFormat = 2,
        kRevision = 2,
        kHeadV1Bytes = sizeof(FileHeader) + sizeof(HeadV1),
        kHeadV2Bytes = sizeof(FileHeader) + sizeof(HeadV2),
        kV2PayloadBytes = drills::kBestSlots * sizeof(u16) + drills::kPerCharBestPayloadBytes,
        kV2FileBytes = kHeadV2Bytes + kV2PayloadBytes,
        // Room for format v2 (3688 B) plus future slot/fighter growth.
        kCap = 4096,
        kWaitMs = 3000
    };

    TM_STATIC_ASSERT(sizeof(HeadV1) == 4, tm_bests_head_v1_size);
    TM_STATIC_ASSERT(sizeof(HeadV2) == 8, tm_bests_head_v2_size);
    TM_STATIC_ASSERT(kV2FileBytes <= kCap, tm_bests_v2_fits_cap);

    static const char* const kNames[2] = {"bests-a.bin", "bests-b.bin"};
    static storage::Job s_job;
    // Write buffer heap-allocated in Heaps::Network so module unload after a
    // kBusy timeout never frees active SDIO DMA memory, and zero large static
    // arrays live in menu.rel .bss.
    static u8* s_writeBuf = NULL;

    enum Phase { kIdle, kFolder, kWrite };
    static int s_phase = kIdle;
    static bool s_jobStale = false;
    static bool s_pendingResetClear = false;
    static Session* s_session = NULL;
    static u8 s_pendingSlot = 0;
    static u32 s_pendingSequence = 0;
    static u32 s_pendingSum = 0;
    static u32 s_pendingPerCharSum = 0;
    static u32 s_pendingSize = 0;

    static u32 sumOf(const u16* best)
    {
        return storage::checksum(best, drills::kBestSlots * sizeof(u16));
    }

#pragma dont_inline on
    PerCharBests* ensureTable(Session& s)
    {
        PerCharBests* t = drills::perCharBestsOf(&s);
        if (t != NULL)
        {
            return t;
        }
#ifdef __MWERKS__
        // Allocate once in Heaps::Network (32-byte aligned, zeroed); persists
        // across CSS <-> Match <-> CSS via s.perCharPtr and is never freed on
        // menu unload.
        u8* mem = storage::allocWriteBuffer(static_cast<u32>(sizeof(PerCharBests)));
        if (mem == NULL)
        {
            return NULL;
        }
        t = reinterpret_cast<PerCharBests*>(mem);
#else
        static PerCharBests s_hostTable;
        t = &s_hostTable;
#endif
        drills::initPerCharBests(*t);
        drills::setPerCharBests(s, t);
        return t;
    }

    // Validates a v1 or v2 FileHeader, returning kOk (with outFormat = 1 or 2),
    // kNewer (format > 2), kOlder (format == 0), or kCorrupt.
    static int checkBestsHeader(const void* buf, u32 bytes, bool whole, u16& outFormat)
    {
        outFormat = 0;
        if (bytes < sizeof(FileHeader))
        {
            return storage::kCorrupt;
        }
        u16 fmt = reinterpret_cast<const FileHeader*>(buf)->format;
        u16 expect = (fmt == 1u) ? 1u : static_cast<u16>(kFormat);
        int r = storage::checkHeader(buf, bytes, kMagic, expect, whole);
        if (r == storage::kOk)
        {
            outFormat = fmt;
        }
        return r;
    }

    // Blocking read of one of the two files into a heap buffer allocated via
    // storage::allocReadBuffer(kCap). On storage::kOk, ownership of bufOut is
    // transferred to the caller (which must free it with storage::freeReadBuffer).
    static int readFile(int slot, u32& sequence, u8*& bufOut, u16& fmtOut)
    {
        int status = 0;
        sequence = 0;
        bufOut = NULL;
        fmtOut = 0;
        if (s_jobStale || s_job.busy())
        {
            return storage::kMissing;
        }
        u8* buf = storage::allocReadBuffer(kCap);
        if (buf == NULL)
        {
            return storage::kNoMemory;
        }
        if (!s_job.read(kNames[slot], buf, sizeof(FileHeader)))
        {
            storage::freeReadBuffer(buf, storage::kOk, 0);
            return storage::kMissing;
        }
        int r = s_job.wait(kWaitMs, status);
        if (r != storage::kOk)
        {
            if (r == storage::kBusy)
            {
                s_jobStale = true;
            }
            storage::freeReadBuffer(buf, r, status);
            return r == storage::kBusy ? storage::kMissing : r;
        }
        const FileHeader* h = reinterpret_cast<const FileHeader*>(buf);
        u16 fmt = 0;
        r = checkBestsHeader(buf, sizeof(FileHeader), false, fmt);
        if (r != storage::kOk && r != storage::kNewer)
        {
            storage::freeReadBuffer(buf, storage::kOk, 0);
            return r;
        }
        bool isNewer = (r == storage::kNewer);
        u32 minSize = isNewer ? static_cast<u32>(sizeof(FileHeader))
                              : (fmt == 1u ? static_cast<u32>(kHeadV1Bytes) : static_cast<u32>(kHeadV2Bytes));
        u32 size = h->size;
        if (size < minSize)
        {
            storage::freeReadBuffer(buf, storage::kOk, 0);
            return storage::kCorrupt;
        }
        if (size > kCap)
        {
            if (isNewer)
            {
                int onCard = storage::fileSize(kNames[slot]);
                if (onCard >= 0 && static_cast<u32>(onCard) >= size)
                {
                    sequence = h->sequence;
                    storage::freeReadBuffer(buf, storage::kOk, 0);
                    return storage::kNewer;
                }
                storage::freeReadBuffer(buf, storage::kOk, 0);
                return storage::kCorrupt;
            }
            storage::freeReadBuffer(buf, storage::kOk, 0);
            return storage::kTooBig;
        }
        if (!s_job.read(kNames[slot], buf, size))
        {
            storage::freeReadBuffer(buf, storage::kOk, 0);
            return storage::kCorrupt;
        }
        r = s_job.wait(kWaitMs, status);
        if (r != storage::kOk)
        {
            if (r == storage::kBusy)
            {
                s_jobStale = true;
            }
            storage::freeReadBuffer(buf, r, status);
            return (r == storage::kMissing || r == storage::kBusy) ? storage::kCorrupt : r;
        }
        r = checkBestsHeader(buf, size, true, fmt);
        if (r == storage::kNewer)
        {
            sequence = reinterpret_cast<const FileHeader*>(buf)->sequence;
            storage::freeReadBuffer(buf, storage::kOk, 0);
            return storage::kNewer;
        }
        if (r == storage::kOk)
        {
            if (fmt == 1u)
            {
                const HeadV1* head = reinterpret_cast<const HeadV1*>(buf + sizeof(FileHeader));
                u32 maxSlots = (size - kHeadV1Bytes) / sizeof(u16);
                if (static_cast<u32>(head->slotCount) > maxSlots)
                {
                    r = storage::kCorrupt;
                }
            }
            else
            {
                const HeadV2* head = reinterpret_cast<const HeadV2*>(buf + sizeof(FileHeader));
                u32 sc = head->slotCount;
                u32 fc = head->fighterCount;
                u32 maxEntries = (size - kHeadV2Bytes) / sizeof(u16);
                if (sc > kCap / 2 || fc > kCap / 2 || sc + sc * fc > maxEntries)
                {
                    r = storage::kCorrupt;
                }
            }
            if (r == storage::kOk)
            {
                sequence = reinterpret_cast<const FileHeader*>(buf)->sequence;
                bufOut = buf;
                fmtOut = fmt;
                return storage::kOk;
            }
        }
        storage::freeReadBuffer(buf, storage::kOk, 0);
        return r;
    }

    void load(Session& s)
    {
        PerCharBests* t = ensureTable(s);
        int results[2];
        u32 seqs[2];
        u8* newestBuf = NULL;
        u16 newestFmt = 0;
        int newest = -1;
        for (int slot = 0; slot < 2; slot++)
        {
            u8* curBuf = NULL;
            u16 curFmt = 0;
            results[slot] = readFile(slot, seqs[slot], curBuf, curFmt);
            bool usable = results[slot] == storage::kOk || results[slot] == storage::kNewer;
            if (usable && (newest < 0 || storage::sequenceNewer(seqs[slot], seqs[newest])))
            {
                storage::freeReadBuffer(newestBuf, storage::kOk, 0);
                newest = slot;
                if (results[slot] == storage::kOk)
                {
                    newestBuf = curBuf;
                    newestFmt = curFmt;
                    curBuf = NULL;
                }
                else
                {
                    newestFmt = 0;
                }
            }
            storage::freeReadBuffer(curBuf, storage::kOk, 0);
        }
        TM_LOG("bests: files: a %s (%u), b %s (%u)\n", storage::resultText(results[0]), seqs[0],
               storage::resultText(results[1]), seqs[1]);
        // As the settings: the next write goes to the other file than the
        // newest usable one; without one, a damaged a.bin is replaced first.
        bool onlyBDamaged = results[1] == storage::kCorrupt && results[0] != storage::kCorrupt;
        s.cardSlot = static_cast<u8>(newest >= 0 ? newest : (onlyBDamaged ? 0 : 1));
        s.cardSequence = newest >= 0 ? seqs[newest] : 0;
        s.cardNewer = newest >= 0 && results[newest] == storage::kNewer ? 1 : 0;

        // What the card holds, as the session lays it out ("changed" compares it).
        u16 card[drills::kBestSlots];
        memset(card, 0, sizeof(card));
        u32 cardPerCharSum = drills::perCharChecksum(NULL);

        if (newest >= 0 && results[newest] == storage::kOk && newestBuf != NULL)
        {
            if (newestFmt == 1u)
            {
                const HeadV1* head = reinterpret_cast<const HeadV1*>(newestBuf + sizeof(FileHeader));
                const u16* best = reinterpret_cast<const u16*>(newestBuf + kHeadV1Bytes);
                u32 n = head->slotCount < drills::kBestSlots ? head->slotCount : drills::kBestSlots;
                memcpy(card, best, n * sizeof(u16));
            }
            else
            {
                const HeadV2* head = reinterpret_cast<const HeadV2*>(newestBuf + sizeof(FileHeader));
                u32 fileSlots = head->slotCount;
                u32 fileFighters = head->fighterCount;
                const u16* best = reinterpret_cast<const u16*>(newestBuf + kHeadV2Bytes);
                const u16* perChar = best + fileSlots;
                u32 n = fileSlots < drills::kBestSlots ? fileSlots : drills::kBestSlots;
                memcpy(card, best, n * sizeof(u16));

                // Stream per-character matrix directly into PerCharBests while
                // computing the exact FNV-1a checksum of what the card holds.
                u32 hash = 0x811C9DC5u;
                for (u32 sl = 0; sl < drills::kBestSlots; sl++)
                {
                    for (u32 f = 0; f < drills::kPerCharBestFighters; f++)
                    {
                        u16 v = (sl < fileSlots && f < fileFighters) ? perChar[sl * fileFighters + f] : 0u;
                        hash = storage::checksum(&v, sizeof(u16), hash);
                        if (t != NULL && sl > 0u)
                        {
                            t->val[sl][f] = drills::betterBest(static_cast<int>(sl), t->val[sl][f], v);
                        }
                    }
                }
                cardPerCharSum = hash;
                s.perCharLoadIncomplete = (t == NULL) ? 1u : 0u;
            }
        }
        storage::freeReadBuffer(newestBuf, storage::kOk, 0);

        s.cardSum = sumOf(card);
        s.perCharCardSum = cardPerCharSum;
        int kept = 0;
        for (int id = 1; id < drills::kBestSlots; id++)
        {
            s.best[id] = drills::betterBest(id, s.best[id], card[id]);
            if (t != NULL)
            {
                for (int f = 0; f < drills::kPerCharBestFighters; f++)
                {
                    s.best[id] = drills::betterBest(id, s.best[id], t->val[id][f]);
                }
            }
            kept += card[id] != 0 ? 1 : 0;
        }
        if (newest >= 0 && results[newest] == storage::kOk)
        {
            TM_LOG("bests: loaded from %s (save %u): %d drills with a best\n", kNames[newest], seqs[newest], kept);
        }
    }
#pragma dont_inline reset

    static void finished(bool ok, int status, int result)
    {
        if (ok && s_session != NULL)
        {
            s_session->cardSlot = s_pendingSlot;
            s_session->cardSequence = s_pendingSequence;
            s_session->cardSum = s_pendingSum;
            s_session->perCharCardSum = s_pendingPerCharSum;
            if (s_pendingResetClear)
            {
                s_session->resetBestsPending = 0u;
                s_session->perCharLoadIncomplete = 0u;
            }
            TM_LOG("bests: saved to %s (save %u, %u bytes)\n", kNames[s_pendingSlot], s_pendingSequence,
                   s_pendingSize);
        }
        else
        {
            TM_LOG("bests: save to %s failed: status %d\n", kNames[s_pendingSlot], status);
        }
        s_pendingResetClear = false;
        storage::freeWriteBuffer(s_writeBuf, result);
        s_phase = kIdle;
    }

    static bool saveImpl(Session& s)
    {
        s_session = &s;
        PerCharBests* t = ensureTable(s);
        u32 sum = sumOf(s.best);
        u32 pcSum = drills::perCharChecksum(t);
        bool dirty = (sum != s.cardSum) || (pcSum != s.perCharCardSum) || (s.resetBestsPending != 0u);
        if (s_phase != kIdle || s_jobStale || s_job.busy() || !dirty)
        {
            return false;
        }
        if (s.cardNewer != 0)
        {
            TM_LOG("bests: not saved: newer format on the card\n");
            return false;
        }
        // Never overwrite a v2 card with an all-zero per-char matrix after an
        // allocation failure (unless the user explicitly requested a full reset).
        if (s.resetBestsPending == 0u && (t == NULL || s.perCharLoadIncomplete != 0u))
        {
            TM_LOG("bests: not saved: per-character table incomplete\n");
            return false;
        }
        // A locked card keeps the bests for the session; nothing to tell
        // the player on the character select.
        int w = storage::writable();
        if (w != storage::kOk)
        {
            TM_LOG("bests: not saved: %s\n", storage::resultText(w));
            return false;
        }
        storage::freeWriteBuffer(s_writeBuf, storage::kOk);
        s_writeBuf = storage::allocWriteBuffer(kCap);
        if (s_writeBuf == NULL)
        {
            TM_LOG("bests: not saved: %s\n", storage::resultText(storage::kNoMemory));
            return false;
        }
        FileHeader* h = reinterpret_cast<FileHeader*>(s_writeBuf);
        HeadV2* head = reinterpret_cast<HeadV2*>(s_writeBuf + sizeof(FileHeader));
        u32 size = kV2FileBytes;
        head->slotCount = drills::kBestSlots;
        head->revision = kRevision;
        head->fighterCount = drills::kPerCharBestFighters;
        head->reserved = 0;
        memcpy(s_writeBuf + kHeadV2Bytes, s.best, sizeof(s.best));
        u8* pcDst = s_writeBuf + kHeadV2Bytes + sizeof(s.best);
        if (t != NULL)
        {
            memcpy(pcDst, t->val, drills::kPerCharBestPayloadBytes);
        }
        else
        {
            memset(pcDst, 0, drills::kPerCharBestPayloadBytes);
        }
        h->magic = kMagic;
        h->format = kFormat;
        h->headerSize = sizeof(FileHeader);
        h->size = size;
        h->sequence = storage::nextSequence(s.cardSequence);
        h->checksum = storage::checksum(s_writeBuf + storage::kChecksumFrom, size - storage::kChecksumFrom);
        s_pendingSlot = static_cast<u8>(s.cardSlot ^ 1);
        s_pendingSequence = h->sequence;
        s_pendingSum = sum;
        s_pendingPerCharSum = pcSum;
        s_pendingSize = size;
        s_pendingResetClear = (s.resetBestsPending != 0u);
        // The folder first (it exists after the first save; creating it again is harmless).
        s_phase = kFolder;
        if (!s_job.makeFolder())
        {
            finished(false, 0, storage::kWriteFailed);
            return false;
        }
        return true;
    }

    void save(Session& s)
    {
        saveImpl(s);
    }

    bool resetAndSave(Session& s)
    {
        ensureTable(s);
        drills::resetAllBests(&s);
        return saveImpl(s);
    }

    void update()
    {
        int result = storage::kOk;
        int status = 0;
        if (s_jobStale)
        {
            if (s_job.poll(result, status))
            {
                s_jobStale = false;
            }
            return;
        }
        if (s_phase == kIdle || !s_job.poll(result, status))
        {
            return;
        }
        if (s_phase == kFolder)
        {
            s_phase = kWrite;
            if (s_writeBuf == NULL || !s_job.write(kNames[s_pendingSlot], s_writeBuf, s_pendingSize))
            {
                finished(false, 0, storage::kWriteFailed);
            }
            return;
        }
        finished(result == storage::kOk, status, result);
    }

    void detach()
    {
        if (s_phase == kIdle)
        {
            storage::freeWriteBuffer(s_writeBuf, storage::kOk);
            s_session = NULL;
            return;
        }
        int status = 0;
        int r = s_job.wait(kWaitMs, status);
        if (s_phase == kFolder && r != storage::kBusy && s_writeBuf != NULL)
        {
            s_phase = kWrite;
            r = s_job.write(kNames[s_pendingSlot], s_writeBuf, s_pendingSize) ? s_job.wait(kWaitMs, status)
                                                                              : storage::kBusy;
        }
        if (r == storage::kBusy)
        {
            s_jobStale = true;
        }
        finished(r == storage::kOk, status, r);
        s_session = NULL;
    }
}
}
}
