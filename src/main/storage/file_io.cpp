#include "main/storage/file_io.h"

#ifdef __MWERKS__
#include <OS/OSCache.h>
#endif
#include <gf/gf_file_io.h>
#include <gf/gf_heap_manager.h>
#include <gf/gf_memory_pool.h>
#include <memory.h>
#include <revolution/FA.h>
#include <sy_core.h>

#include "main/storage/format.h"
#include "shared/game/code_probe.h"
#include "shared/game/heap.h"
#include "shared/game/mem.h"
#include "shared/pplus_addrs.h"

// OSSleepTicks: RSBE01 rev 2 symbol 0x801E1A80 (link/EXTRA.lst); its
// declaration in OSThread.h takes the 64-bit tick count.
extern "C" void OSSleepTicks(s64 ticks);

namespace tm {
namespace storage {
    // Our folder under the build's own folder, and the device prefix the
    // game's file requests take for the SD card ("sd:/Project+/..."; the
    // FA library itself takes the path without it).
    static const char kFolder[] = "tm/";
    static const char kDevice[] = "sd:";

    // The bus clock in the OS globals (0x800000F8, OSHardware.h); the timer
    // runs at a quarter of it (OS_TIME_SPEED, OSTime.h).
    static const volatile u32* const kBusClock = reinterpret_cast<const volatile u32*>(addrs::os::kBusClock);

    static s64 ticksPerMs()
    {
        u32 bus = *kBusClock;
        if (bus < 100000000u || bus > 500000000u)
        {
            bus = 243000000u;
        }
        return static_cast<s64>(bus / 4 / 1000);
    }

    const char* resultText(int result)
    {
        static const char* const kTexts[kResultCount] = {
            "done",
            "busy",
            "no SD card",
            "the SD card is locked",
            "the SD card is full",
            "the file could not be written",
            "file not found",
            "made by a newer version",
            "made by an older version",
            "the file is damaged",
            "not enough memory",
            "too big"
        };
        return result >= 0 && result < kResultCount ? kTexts[result] : "?";
    }

    static u32 length(const char* s)
    {
        u32 n = 0;
        while (s[n] != '\0')
        {
            n++;
        }
        return n;
    }

    static bool terminated(const char* s, u32 max)
    {
        for (u32 i = 0; i < max; i++)
        {
            if (s[i] == '\0')
            {
                return true;
            }
        }
        return false;
    }

    static bool append(char* out, u32& at, const char* s)
    {
        while (*s != '\0')
        {
            if (at + 1 >= kPathMax)
            {
                return false;
            }
            out[at++] = *s++;
        }
        out[at] = '\0';
        return true;
    }

    bool makePath(char* out, const char* name, bool withDevice)
    {
        u32 at = 0;
        out[0] = '\0';
        // MOD_PATCH_DIR is the build's folder ("/Project+/", or custom "/REX_/").
        // Normalize a missing trailing '/' so custom builds work cleanly.
        if (!game::isRam(MOD_PATCH_DIR) || MOD_PATCH_DIR[0] != '/' || !terminated(MOD_PATCH_DIR, 0x18))
        {
            return false;
        }
        u32 rootStart = at;
        if ((withDevice && !append(out, at, kDevice)) || !append(out, at, MOD_PATCH_DIR))
        {
            return false;
        }
        if (withDevice)
        {
            rootStart += 3;
        }
        // Strip trailing '/' and "/." padding (e.g. FPC REDUX "/rex_/././" -> "/rex_/").
        while (at > rootStart + 1)
        {
            if (out[at - 1] == '/')
            {
                at--;
            }
            else if (out[at - 1] == '.' && out[at - 2] == '/')
            {
                at--;
            }
            else
            {
                break;
            }
        }
        out[at] = '\0';
        if (at > rootStart && out[at - 1] != '/' && !append(out, at, "/"))
        {
            return false;
        }
        return append(out, at, kFolder) && append(out, at, name);
    }

    // gfFileIO::checkSDInserted and ::checkSDWriteProtected are not named in
    // the decompilation. They were found from the SD insert and eject
    // callbacks that set and clear the byte the first returns (fn_8001BB1C,
    // fn_8001BB8C, registered as a pair at 0x8001BBE0; stores at 0x8001BB3C,
    // 0x8001BBA0); the second asks the FA library about drive 'A'
    // (fn_803EC094; that it answers the write-protect bit was inferred, not
    // traced). Called only while their code is as read on RSBE01 rev 2 with
    // P+ 3.2.1.
    static const u32 kInsertedCode[] = {0x886DBBBC, 0x4E800020};
    static const u32 kLockedCode[] = {0x9421FFF0, 0x7C0802A6, 0x38600041, 0x90010014, 0x93E1000C,
                                      0x3BE00000, 0x483D03C1, 0x2C030001};

    static bool codeIs(const void* fn, const u32* words, u32 count)
    {
        const u32* code = reinterpret_cast<const u32*>(fn);
        if (!game::isRam(code))
        {
            return false;
        }
        for (u32 i = 0; i < count; i++)
        {
            if (code[i] != words[i])
            {
                return false;
            }
        }
        return true;
    }

    bool cardInserted()
    {
#ifdef __MWERKS__
        bool (*fn)() = &gfFileIO::checkSDInserted;
        if (!codeIs(reinterpret_cast<const void*>(fn), kInsertedCode, 2))
        {
            return true; // unknown code: let the request itself fail
        }
        return fn();
#else
        return gfFileIO::checkSDInserted();
#endif
    }

    bool cardLocked()
    {
#ifdef __MWERKS__
        bool (*fn)() = &gfFileIO::checkSDWriteProtected;
        if (!codeIs(reinterpret_cast<const void*>(fn), kLockedCode, sizeof(kLockedCode) / sizeof(kLockedCode[0])))
        {
            return false;
        }
        return fn();
#else
        return gfFileIO::checkSDWriteProtected();
#endif
    }

    int writable()
    {
        if (!cardInserted())
        {
            return kNoCard;
        }
        return cardLocked() ? kLocked : kOk;
    }

    u32 checksum(const void* data, u32 size, u32 seed)
    {
        const u8* p = static_cast<const u8*>(data);
        u32 h = seed;
        for (u32 i = 0; i < size; i++)
        {
            h = (h ^ p[i]) * 0x01000193u;
        }
        return h;
    }

    int checkHeader(const void* file, u32 bytes, u32 magic, u16 format, bool whole)
    {
        const FileHeader* h = static_cast<const FileHeader*>(file);
        if (bytes < sizeof(FileHeader) || h->magic != magic || h->headerSize < sizeof(FileHeader)
            || h->size < h->headerSize)
        {
            return kCorrupt;
        }
        if (whole && (bytes < h->size || checksum(static_cast<const u8*>(file) + kChecksumFrom,
                                                  h->size - kChecksumFrom) != h->checksum))
        {
            return kCorrupt;
        }
        if (h->format > format)
        {
            return kNewer;
        }
        if (h->format < format)
        {
            return kOlder;
        }
        return kOk;
    }

    int fileSize(const char* name)
    {
        char path[kPathMax];
        // Room past the declared record in case the library writes more
        // (not checked against FAFstat's code; Project+'s own call, the
        // getFileSize patch in FilePatchCode.asm, gives it only 0x10 bytes).
        struct {
            FAStat st;
            u8 spare[32];
        } s;
        if (!makePath(path, name, false) || FAFstat(path, &s.st) != 0)
        {
            return -1;
        }
        return s.st.filesize;
    }

    u8* allocReadBuffer(u32 bytes)
    {
        u32 need = padded(bytes);
        if (need == 0)
        {
            return NULL;
        }
#ifdef TM_MODULE_MENU
        // Training CSS: P+ may retain a 971 KiB scVsResult buffer in Network
        // after an Offline VS match, and no fighter costumes decompress on CSS.
        if (void* p = game::allocCssNetwork(need, false))
        {
            return static_cast<u8*>(p);
        }
        game::HeapUsage u;
        u.largest = 0;
        if (game::heapUsage(Heaps::MenuInstance, u) && u.largest >= need)
        {
            void* p = gfMemoryPool::alloc(gfHeapManager::getHeap(Heaps::MenuInstance), need, 32);
            if (game::isRam(p))
            {
                return static_cast<u8*>(p);
            }
        }
        return NULL;
#else
        // scMelee (TM_MODULE_MAIN): allocate exclusively from boot-lifetime
        // Heaps::Network so a kBusy SD timeout dropping the buffer pointer can
        // never leave a leaked block in Heaps::MenuInstance (which Brawl
        // destroys with PPCHalt at scMelee::exit).
        return static_cast<u8*>(game::allocNetworkReserve(need, game::kCostumeReserve, false));
#endif
    }

    static bool poolBlockLive(const void* buf)
    {
#ifdef __MWERKS__
        // gfMemoryPool::alloc (0x80025D40) writes 0xCCCCCCCC at (buf - 4),
        // the block header at (buf - 12), and clears bit 0 of block+0x13;
        // gfMemoryPool::free (0x8002600C) writes 0xDDDDDDDD at (buf - 4) and
        // sets bit 0 of block+0x13. Checking these before freeing on any
        // non-kOk read error prevents double-free even if readSDFile frees
        // `buf` and returns status == 1.
        if (!game::isRam(buf))
        {
            return false;
        }
        u32 addr = reinterpret_cast<u32>(buf);
        if ((addr & 3u) != 0u || *reinterpret_cast<const u32*>(addr - 4) != 0xCCCCCCCCu)
        {
            return false;
        }
        u32 block = *reinterpret_cast<const u32*>(addr - 12);
        if (!game::isRam(reinterpret_cast<const void*>(block)))
        {
            return false;
        }
        if ((*reinterpret_cast<const u8*>(block + 19) & 1u) != 0u)
        {
            return false;
        }
        u32 pool = *reinterpret_cast<const u32*>(block);
        if (!game::isRam(reinterpret_cast<const void*>(pool)))
        {
            return false;
        }
        return pool == reinterpret_cast<u32>(gfHeapManager::getHeap(Heaps::Network))
               || pool == reinterpret_cast<u32>(gfHeapManager::getHeap(Heaps::FighterTechqniq))
               || pool == reinterpret_cast<u32>(gfHeapManager::getHeap(Heaps::MenuInstance));
#else
        return host_game_block_live(buf);
#endif
    }

    void freeReadBuffer(u8*& buf, int result, int status)
    {
        if (buf == NULL)
        {
            return;
        }
        if (result == kBusy || readFreedBuffer(result, status) || (result != kOk && !poolBlockLive(buf)))
        {
            buf = NULL;
            return;
        }
        free(buf);
        buf = NULL;
    }

#ifdef __MWERKS__
#pragma force_active on
#endif
    u8* allocWriteBuffer(u32 bytes)
    {
        u32 need = padded(bytes);
        if (need == 0)
        {
            return NULL;
        }
#ifdef TM_MODULE_MENU
        return static_cast<u8*>(game::allocCssNetwork(need, true));
#else
        return static_cast<u8*>(game::allocNetworkReserve(need, game::kCostumeReserve, true));
#endif
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif

    void freeWriteBuffer(u8*& buf, int result)
    {
        if (buf == NULL)
        {
            return;
        }
        if (result != kBusy)
        {
            free(buf);
        }
        buf = NULL;
    }

    bool Job::start(int kind, const char* name, char* pathOut)
    {
        if (busy())
        {
            return false;
        }
        if (!makePath(pathOut, name, true))
        {
            return false;
        }
        if (kind == kFolder)
        {
            // gfFACreateDir creates every missing folder of the path (when
            // the whole path fails it creates each '/' prefix in turn,
            // 0x8001BE78-0x8001BEEC).
            u32 n = length(pathOut);
            if (n > 0 && pathOut[n - 1] == '/')
            {
                pathOut[n - 1] = '\0';
            }
        }
        m_kind = kind;
        return true;
    }

    bool Job::makeFolder()
    {
        char path[kPathMax];
        if (!start(kFolder, "", path))
        {
            return false;
        }
        handle().createDirRequest(path);
        return true;
    }

    bool Job::write(const char* name, const void* data, u32 bytes)
    {
        char path[kPathMax];
        if (!start(kWrite, name, path))
        {
            return false;
        }
#ifdef __MWERKS__
        DCFlushRange(const_cast<void*>(data), padded(bytes));
#endif
        handle().writeRequest(path, const_cast<void*>(data), static_cast<int>(bytes), 0);
        return true;
    }

    bool Job::read(const char* name, void* dest, u32 bytes)
    {
        char path[kPathMax];
        if (bytes == 0 || !start(kRead, name, path))
        {
            return false;
        }
#ifdef __MWERKS__
        if (!game::code_probe::hasFpcSdReadHooks())
        {
            m_preset = kMissing;
            return true;
        }
#endif
        // Never more than the file holds: on a short FAFread the game's
        // readSDFile frees the buffer with gfHeapManager::free (0x8001CD5C,
        // 0x8001CDD4), and ours is from no heap (in Dolphin, reads and writes
        // at 0x3-0x24, measured, setup not recorded; on the console an
        // exception, not checked).
        int size = fileSize(name);
        if (size < 0 || static_cast<u32>(size) < bytes)
        {
            m_preset = size < 0 ? kMissing : kCorrupt;
            return true;
        }
        m_readDest = dest;
        m_readBytes = bytes;
#ifdef __MWERKS__
        DCFlushRange(dest, padded(bytes));
#endif
        // Into `dest` (Project+'s SD read patches use the request's address
        // when no heap is given, and its length when it is not 0:
        // FilePatchCode.asm, hooks at 0x8001CD0C and 0x8001CCB8).
        handle().readRequestNoSync(path, dest, static_cast<int>(bytes), 0);
        return true;
    }

    bool Job::remove(const char* name)
    {
        char path[kPathMax];
        if (!start(kDelete, name, path))
        {
            return false;
        }
        handle().del(path);
        return true;
    }

    bool Job::poll(int& result, int& status)
    {
        if (!busy())
        {
            result = kOk;
            status = 0;
            return true;
        }
        if (m_preset != kOk)
        {
            result = m_preset;
            status = -1;
            m_preset = kOk;
            m_kind = kIdle;
            return true;
        }
        if (!handle().isReady())
        {
            return false;
        }
        status = handle().getReturnStatus();
        int kind = m_kind;
        void* readDest = m_readDest;
        u32 readBytes = m_readBytes;
        handle().release();
        m_kind = kIdle;
        m_readDest = NULL;
        m_readBytes = 0;
        if (status == 0)
        {
#ifdef __MWERKS__
            if (kind == kRead && readDest != NULL && readBytes != 0u)
            {
                DCFlushRange(readDest, padded(readBytes));
            }
#else
            (void)readDest;
            (void)readBytes;
#endif
            result = kOk;
        }
        else if (!cardInserted())
        {
            result = kNoCard;
        }
        else if (kind == kWrite)
        {
            // writeSDFile (fn_8001D740): 1 when FAFopen fails, 3 on a short
            // FAFwrite (0x8001D794, 0x8001D884; returned at 0x8001D8D0).
            result = cardLocked() ? kLocked : (status == 3 ? kFull : kWriteFailed);
        }
        else if (kind == kFolder)
        {
            result = cardLocked() ? kLocked : kWriteFailed;
        }
        else if (kind == kDelete && cardLocked())
        {
            result = kLocked;
        }
        else
        {
            result = kMissing;
        }
        return true;
    }

    int Job::wait(u32 ms, int& status)
    {
        int result = kOk;
        status = 0;
        s64 tick = ticksPerMs();
        for (u32 i = 0; !poll(result, status); i++)
        {
            if (i >= ms)
            {
                return kBusy;
            }
            OSSleepTicks(tick);
        }
        return result;
    }

#ifdef __MWERKS__
#pragma force_active on
#endif
    bool exists(const char* name)
    {
        return fileSize(name) >= 0;
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif

    enum { kDualSlotWaitMs = 3000 };

    static inline int checkSlotHeader(const DualSlotSpec& spec, const void* buf, u32 bytes, bool whole)
    {
#if defined(TM_MODULE_MAIN) && defined(__MWERKS__)
        return checkHeader(buf, bytes, spec.magic, spec.maxFormat, whole);
#else
        if (bytes < sizeof(FileHeader))
        {
            return kCorrupt;
        }
        u16 fmt = reinterpret_cast<const FileHeader*>(buf)->format;
        u16 expect = (fmt >= spec.minFormat && fmt <= spec.maxFormat) ? fmt : spec.maxFormat;
        return checkHeader(buf, bytes, spec.magic, expect, whole);
#endif
    }

    int DualSlotFile::readSync(const char* name, u8*& buf, u32 bytes)
    {
        int status = 0;
        if (!m_job.read(name, buf, bytes))
        {
            freeReadBuffer(buf, kOk, 0);
            return kMissing;
        }
        int r = m_job.wait(kDualSlotWaitMs, status);
        if (r != kOk)
        {
            if (r == kBusy)
            {
                m_stale = true;
            }
            freeReadBuffer(buf, r, status);
        }
        return r;
    }

    void DualSlotFile::load(const DualSlotSpec& spec, DualSlotLoad& out)
    {
        memset(&out, 0, sizeof(out));
        out.best = -1;

        for (int slot = 0; slot < 2; slot++)
        {
            int r = kMissing;
            u32 seq = 0;
            u8* buf = NULL;
            if (!m_stale && !m_job.busy())
            {
                const char* name = spec.names[slot];
                buf = allocReadBuffer(spec.cap);
                r = (buf == NULL) ? kNoMemory : readSync(name, buf, sizeof(FileHeader));
                if (r == kBusy)
                {
                    r = kMissing;
                }
                else if (r == kOk)
                {
                    const FileHeader* h = reinterpret_cast<const FileHeader*>(buf);
                    r = checkSlotHeader(spec, buf, sizeof(FileHeader), false);
                    if (r == kOk || r == kNewer)
                    {
                        u32 minSize = (r == kNewer) ? static_cast<u32>(sizeof(FileHeader)) : spec.minSize;
                        u32 size = h->size;
                        if (size < minSize)
                        {
                            r = kCorrupt;
                        }
                        else if (size > spec.cap)
                        {
                            int onCard = (r == kNewer) ? fileSize(name) : -1;
                            if (onCard >= 0 && static_cast<u32>(onCard) >= size)
                            {
                                seq = h->sequence;
                            }
                            else
                            {
                                r = kCorrupt;
                            }
                        }
                        else
                        {
                            r = readSync(name, buf, size);
                            if (r == kMissing || r == kBusy)
                            {
                                r = kCorrupt;
                            }
                            else if (r == kOk)
                            {
                                r = checkSlotHeader(spec, buf, size, true);
                                if (r == kOk && spec.validate != NULL && !spec.validate(buf, size, h->format))
                                {
                                    r = kCorrupt;
                                }
                                if (r == kOk || r == kNewer)
                                {
                                    seq = h->sequence;
                                }
                            }
                        }
                    }
                }
            }
            out.results[slot] = r;
            out.seqs[slot] = seq;
            if (r == kCorrupt || r == kOlder)
            {
                out.damaged = true;
            }
            else if ((r == kOk || r == kNewer) && (out.best < 0 || sequenceNewer(seq, out.seqs[out.best])))
            {
                freeReadBuffer(out.buf, kOk, 0);
                out.best = slot;
                if (r == kOk)
                {
                    out.buf = buf;
                    buf = NULL;
                }
            }
            freeReadBuffer(buf, kOk, 0);
        }
        if (out.buf != NULL)
        {
            const FileHeader* h = reinterpret_cast<const FileHeader*>(out.buf);
            out.format = h->format;
            out.size = h->size;
        }
        bool preferWriteB = false;
        if (out.best < 0)
        {
            bool exists[2];
            for (int i = 0; i < 2; i++)
            {
                exists[i] = out.results[i] == kCorrupt || fileSize(spec.names[i]) >= 0;
            }
            // Write B when B is the only file on card, or when A is corrupt while
            // B still exists unread (so a higher-sequence B cannot shadow seq 1).
            preferWriteB = exists[1] && (!exists[0] || (out.results[0] == kCorrupt && out.results[1] != kCorrupt));
        }
        out.nextSlot = static_cast<u8>(out.best >= 0 ? out.best : (preferWriteB ? 0 : 1));
        out.sequence = out.best >= 0 ? out.seqs[out.best] : 0;
        out.newer = out.best >= 0 && out.results[out.best] == kNewer;
    }

    void DualSlotFile::complete(int result, int status, u8* copyOnOk)
    {
        m_result = result;
        m_status = status;
#if !defined(TM_MODULE_MAIN) || !defined(__MWERKS__)
        if (result == kOk && copyOnOk != NULL && m_buf != NULL)
        {
            memcpy(copyOnOk, m_buf, m_size);
        }
        if (m_ownsBuf)
        {
            freeWriteBuffer(m_buf, result);
            m_ownsBuf = false;
        }
#else
        (void)copyOnOk;
#endif
        m_buf = NULL;
        m_phase = kIdle;
    }

    bool DualSlotFile::beginWrite(const char* name, u8 slot, u32 sequence, u8* buf, u32 size, bool ownsBuf)
    {
        if (m_phase != kIdle || m_stale || buf == NULL || size == 0 || !m_job.makeFolder())
        {
#if !defined(TM_MODULE_MAIN) || !defined(__MWERKS__)
            if (ownsBuf)
            {
                freeWriteBuffer(buf, kWriteFailed);
            }
#endif
            return false;
        }
        m_name = name;
        m_buf = buf;
        m_ownsBuf = ownsBuf;
        m_slot = slot;
        m_sequence = sequence;
        m_size = size;
        m_phase = kFolder;
        return true;
    }

    int DualSlotFile::poll(u8* copyOnOk)
    {
        if (!m_stale && m_phase == kIdle)
        {
            return kPollNone;
        }
        int result = kOk;
        int status = 0;
        if (!m_job.poll(result, status))
        {
            return kPollNone;
        }
        if (m_stale)
        {
            m_stale = false;
            return kPollStaleDrained;
        }
        if (m_phase == kFolder)
        {
            m_phase = kWrite;
            if (m_buf == NULL || !m_job.write(m_name, m_buf, m_size))
            {
                complete(kWriteFailed, 0, NULL);
                return kPollWriteDone;
            }
            return kPollNone;
        }
        complete(result, status, copyOnOk);
        return kPollWriteDone;
    }

    bool DualSlotFile::finish(u8* copyOnOk)
    {
        if (m_phase == kIdle)
        {
            return false;
        }
        int status = 0;
        int r = m_job.wait(kDualSlotWaitMs, status);
        if (m_phase == kFolder && r != kBusy && m_buf != NULL)
        {
            m_phase = kWrite;
            r = m_job.write(m_name, m_buf, m_size) ? m_job.wait(kDualSlotWaitMs, status) : kWriteFailed;
        }
        if (r == kBusy)
        {
            m_stale = true;
        }
        complete(r, status, copyOnOk);
        return true;
    }

#if !defined(TM_MODULE_MAIN) || !defined(__MWERKS__)
    // FAEntryInfo is large (~1.1 KiB); allocate transiently in Heaps::Network
    // during synchronous directory listing to keep menu.rel .bss lean. Spare
    // room after it guards against longer library records.
    struct ListBuf {
        FAEntryInfo e;
        u8 spare[256];
    };

    int listFiles(const char* suffix, ListFn each, void* ctx)
    {
        char pattern[kPathMax];
        if (!makePath(pattern, "*", false))
        {
            return -1;
        }
        u32 at = length(pattern);
        if (!append(pattern, at, suffix))
        {
            return -1;
        }
        u8* raw = allocReadBuffer(static_cast<u32>(sizeof(ListBuf)));
        if (raw == NULL)
        {
            return -1;
        }
        ListBuf* list = reinterpret_cast<ListBuf*>(raw);
        int count = 0;
        // 0x20: files (the archive attribute), as Syriinge lists plugins
        // (sy_core.cpp, FAFsfirst(tmp, 0x20, &info)).
        if (FAFsfirst(pattern, 0x20, &list->e) != 0)
        {
            freeReadBuffer(raw, kOk, 0);
            return cardInserted() ? 0 : -1;
        }
        do
        {
            bool longName = list->e.name[0] != '\0';
            const char* name = longName ? list->e.name : list->e.shortname;
            u32 nameCap = longName ? sizeof(list->e.name) : sizeof(list->e.shortname);
            if (name[0] != '.' && terminated(name, nameCap))
            {
                each(name, static_cast<u32>(list->e.size), ctx);
                count++;
            }
        } while (FAFsnext(&list->e) == 0);
        freeReadBuffer(raw, kOk, 0);
        return count;
    }
#endif
}
}
