#include "menu/bests_file.h"

#include <string.h>

#include "main/storage/file_io.h"
#include "main/storage/format.h"
#include "shared/game/heap.h"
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
        u16 lastMode; // 0 = unset; bit 15 = valid, bits 8..11 = page, bits 0..7 = row (formerly reserved)
    };

    enum {
        kMagic = 0x544D4246, // "TMBF"
        kFormat = 2,
        kRevision = 3, // rev 3: BTT slots (17, 25) stored in units of 100 (up to 6,553,500)
        kHeadV1Bytes = sizeof(FileHeader) + sizeof(HeadV1),
        kHeadV2Bytes = sizeof(FileHeader) + sizeof(HeadV2),
        kV2PayloadBytes = drills::kBestSlots * sizeof(u16) + drills::kPerCharBestPayloadBytes,
        kV2FileBytes = kHeadV2Bytes + kV2PayloadBytes,
        // Room for format v2 (3688 B) plus future slot/fighter growth.
        kCap = 4096
    };

    TM_STATIC_ASSERT(sizeof(HeadV1) == 4, tm_bests_head_v1_size);
    TM_STATIC_ASSERT(sizeof(HeadV2) == 8, tm_bests_head_v2_size);
    TM_STATIC_ASSERT(kV2FileBytes <= kCap, tm_bests_v2_fits_cap);

    static storage::DualSlotFile s_driver;
    static bool s_pendingResetClear = false;
    static bool s_again = false;
    static Session* s_session = NULL;
    static u32 s_pendingSum = 0;
    static u32 s_pendingPerCharSum = 0;
    static u16 s_pendingLastMode = 0;

    static u16 migrateLegacyBttBest(u16 raw)
    {
        if (raw == 0u)
        {
            return 0u;
        }
        u32 scaled = (static_cast<u32>(raw) + 50u) / 100u;
        return static_cast<u16>(scaled == 0u ? 1u : scaled);
    }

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
        // Allocate once in boot-lifetime Heaps::Network (32-byte aligned, zeroed);
        // persists across CSS <-> Match <-> CSS via s.perCharPtr and is never freed
        // on menu unload. Skip on RAM-EX / Project REX builds where Heaps::Network
        // is destroyed so an unfreed block never lands in sequence-scoped FighterTechqniq.
        game::HeapUsage net;
        if (!game::heapUsage(Heaps::Network, net))
        {
            return NULL;
        }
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

    static bool validateBests(const u8* buf, u32 size, u16 fmt)
    {
        if (fmt == 1u)
        {
            if (size < kHeadV1Bytes)
            {
                return false;
            }
            const HeadV1* head = reinterpret_cast<const HeadV1*>(buf + sizeof(FileHeader));
            u32 maxSlots = (size - kHeadV1Bytes) / sizeof(u16);
            return static_cast<u32>(head->slotCount) <= maxSlots;
        }
        if (size < kHeadV2Bytes)
        {
            return false;
        }
        const HeadV2* head = reinterpret_cast<const HeadV2*>(buf + sizeof(FileHeader));
        u32 sc = head->slotCount;
        u32 fc = head->fighterCount;
        u32 maxEntries = (size - kHeadV2Bytes) / sizeof(u16);
        return sc <= kCap / 2 && fc <= kCap / 2 && sc + sc * fc <= maxEntries;
    }

    static const storage::DualSlotSpec kSpec = {
        {"bests-a.bin", "bests-b.bin"},
        kMagic,
        1,
        kFormat,
        kHeadV1Bytes,
        kCap,
        validateBests
    };

    void load(Session& s)
    {
        s_session = &s;
        s_again = false;
        s_driver.resetOnAttach();
        PerCharBests* t = ensureTable(s);
        storage::DualSlotLoad res;
        s_driver.load(kSpec, res);
        u8* newestBuf = res.buf;
        TM_LOG("bests: files: a %s (%u), b %s (%u)\n", storage::resultText(res.results[0]), res.seqs[0],
               storage::resultText(res.results[1]), res.seqs[1]);
        s.cardSlot = res.nextSlot;
        s.cardSequence = res.sequence;
        s.cardNewer = res.newer ? 1 : 0;

        // What the card holds, as the session lays it out ("changed" compares it).
        u16 card[drills::kBestSlots];
        memset(card, 0, sizeof(card));
        u32 cardPerCharSum = drills::perCharChecksum(NULL);
        u16 cardLastMode = 0u;
        bool legacyBttUnits = false;

        if (res.best >= 0 && res.results[res.best] == storage::kOk && newestBuf != NULL)
        {
            if (res.format == 1u)
            {
                const HeadV1* head = reinterpret_cast<const HeadV1*>(newestBuf + sizeof(FileHeader));
                const u16* best = reinterpret_cast<const u16*>(newestBuf + kHeadV1Bytes);
                u32 n = head->slotCount < drills::kBestSlots ? head->slotCount : drills::kBestSlots;
                memcpy(card, best, n * sizeof(u16));
                legacyBttUnits = (head->revision < 3u);
            }
            else
            {
                const HeadV2* head = reinterpret_cast<const HeadV2*>(newestBuf + sizeof(FileHeader));
                u32 fileSlots = head->slotCount;
                u32 fileFighters = head->fighterCount;
                cardLastMode = head->lastMode;
                legacyBttUnits = (head->revision < 3u);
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
                        u16 mv = (legacyBttUnits && sl == static_cast<u32>(drills::kBestSlotBreakTargets))
                                     ? migrateLegacyBttBest(v)
                                     : v;
                        if (t != NULL && sl > 0u)
                        {
                            t->val[sl][f] = drills::betterBest(static_cast<int>(sl), t->val[sl][f], mv);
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
        s.cardLastMode = cardLastMode;
        s.lastMode = cardLastMode;
        u8 savedPage = 0u, savedRow = 0u;
        if (drills::unpackLastMode(cardLastMode, savedPage, savedRow))
        {
            s.page = savedPage;
            s.row = savedRow;
        }
        if (legacyBttUnits)
        {
            card[drills::kBestSlotBreakTargets] = migrateLegacyBttBest(card[drills::kBestSlotBreakTargets]);
        }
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
        if (res.best >= 0 && res.results[res.best] == storage::kOk)
        {
            TM_LOG("bests: loaded from %s (save %u): %d drills with a best\n", kSpec.names[res.best],
                   res.seqs[res.best], kept);
        }
    }
#pragma dont_inline reset

    static void finished()
    {
        if (s_driver.result() == storage::kOk && s_session != NULL)
        {
            s_session->cardSlot = s_driver.slot();
            s_session->cardSequence = s_driver.sequence();
            s_session->cardSum = s_pendingSum;
            s_session->perCharCardSum = s_pendingPerCharSum;
            s_session->cardLastMode = s_pendingLastMode;
            if (s_pendingResetClear)
            {
                s_session->resetBestsPending = 0u;
                s_session->perCharLoadIncomplete = 0u;
            }
            TM_LOG("bests: saved to %s (save %u, %u bytes)\n", kSpec.names[s_driver.slot()], s_driver.sequence(),
                   s_driver.size());
        }
        else
        {
            TM_LOG("bests: save to %s failed: status %d\n", kSpec.names[s_driver.slot()], s_driver.status());
        }
        s_pendingResetClear = false;
    }

    static bool saveImpl(Session& s)
    {
        s_session = &s;
        PerCharBests* t = ensureTable(s);
        u32 sum = sumOf(s.best);
        u32 pcSum = drills::perCharChecksum(t);
        bool dirty = (sum != s.cardSum) || (pcSum != s.perCharCardSum) || (s.lastMode != s.cardLastMode)
                     || (s.resetBestsPending != 0u);
        if (!dirty)
        {
            return false;
        }
        if (s_driver.busy())
        {
            s_again = true;
            return true;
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
        u8* writeBuf = storage::allocWriteBuffer(kCap);
        if (writeBuf == NULL)
        {
            TM_LOG("bests: not saved: %s\n", storage::resultText(storage::kNoMemory));
            return false;
        }
        FileHeader* h = reinterpret_cast<FileHeader*>(writeBuf);
        HeadV2* head = reinterpret_cast<HeadV2*>(writeBuf + sizeof(FileHeader));
        u32 size = kV2FileBytes;
        head->slotCount = drills::kBestSlots;
        head->revision = kRevision;
        head->fighterCount = drills::kPerCharBestFighters;
        head->lastMode = s.lastMode;
        memcpy(writeBuf + kHeadV2Bytes, s.best, sizeof(s.best));
        u8* pcDst = writeBuf + kHeadV2Bytes + sizeof(s.best);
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
        h->checksum = storage::checksum(writeBuf + storage::kChecksumFrom, size - storage::kChecksumFrom);
        u8 slot = static_cast<u8>(s.cardSlot ^ 1);
        s_pendingSum = sum;
        s_pendingPerCharSum = pcSum;
        s_pendingLastMode = s.lastMode;
        s_pendingResetClear = (s.resetBestsPending != 0u);
        if (!s_driver.beginWrite(kSpec.names[slot], slot, h->sequence, writeBuf, size, true))
        {
            TM_LOG("bests: save to %s failed: status %d\n", kSpec.names[slot], 0);
            s_pendingResetClear = false;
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
        int ev = s_driver.poll();
        if (ev == storage::DualSlotFile::kPollWriteDone)
        {
            finished();
        }
        if (ev != storage::DualSlotFile::kPollNone && s_again && s_session != NULL)
        {
            s_again = false;
            saveImpl(*s_session);
        }
    }

    void detach()
    {
        if (!s_driver.active())
        {
            s_driver.poll();
        }
        bool flushedAgain = false;
        while (s_driver.active() || (!flushedAgain && s_again && s_session != NULL))
        {
            if (!s_driver.active())
            {
                flushedAgain = true;
                s_again = false;
                if (s_driver.stale() || !saveImpl(*s_session) || !s_driver.active())
                {
                    break;
                }
            }
            if (s_driver.finish())
            {
                finished();
            }
        }
        s_again = false;
        s_session = NULL;
    }
}
}
}
