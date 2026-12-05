#pragma once

#include <gf/gf_file_io_handle.h>
#include <types.h>

#include "main/storage/format.h"
#include "shared/version.h"

// Files in one folder of ours on the SD card: <MOD_PATCH_DIR>tm/ (on
// Project+ "/Project+/tm/"), the folder the build loads its own files from,
// as the stub finds its plugin file.
//
// Reads, writes, deletes and the folder's creation are the game's own
// asynchronous requests (gfFileIOHandle, served by its file thread), one at
// a time per Job, polled once a frame; nothing waits for them except at a
// module's detach. Listing is the FA library's synchronous
// FAFsfirst/FAFsnext, as Syriinge lists plugins. No rename was found:
// gfFileIO has none (gf_file_io.h), nor do the FA library's named functions
// in the RSBE01 rev 2 symbol map, though many are unnamed (docs/files.md
// says what is done instead).
namespace tm {
namespace storage {
    enum Result {
        kOk = 0,
        kBusy,        // another request of this job is in flight
        kNoCard,
        kLocked,      // the card's write-protect switch
        kFull,        // a short write
        kWriteFailed, // the file could not be created
        kMissing,     // no such file (or unreadable)
        kNewer,       // made by a newer version
        kOlder,       // made by an older version that cannot be read
        kCorrupt,     // wrong size or checksum
        kNoMemory,
        kTooBig,
        kResultCount
    };

    // Short text for messages ("the SD card is locked").
    const char* resultText(int result);

    // Recording files accept format v1 and v2 (rejecting < 1 as older and > 2 as newer).
    inline int checkRecordingHeader(const void* file, u32 bytes, bool whole)
    {
        int r = checkHeader(file, bytes, kRecordingMagic, kRecordingFormatMax, whole);
        if (r == kOlder)
        {
            const FileHeader* h = static_cast<const FileHeader*>(file);
            if (h->format >= kRecordingFormat)
            {
                return kOk;
            }
        }
        return r;
    }

    enum {
        kNameMax = 40, // file names, NUL included
        kPathMax = 96
    };

    // "sd:<MOD_PATCH_DIR>tm/<name>" (withDevice) or "<MOD_PATCH_DIR>tm/<name>"
    // (the FA library's form). False if it does not fit or the root is unreadable.
    bool makePath(char* out, const char* name, bool withDevice);

    // The card as the game's FA library sees it (gfFileIO::checkSDInserted
    // and checkSDWriteProtected, checked against their code first).
    bool cardInserted();
    bool cardLocked();
    // kOk, kNoCard or kLocked.
    int writable();

    // FNV-1a (32-bit), the checksum of every file.
    u32 checksum(const void* data, u32 size, u32 seed = 0x811C9DC5u);

    // Bytes the game writes for `size` (its SD write, fn_8001D740, rounds the
    // length up to 32 at 0x8001D7FC before FAFwrite).
    inline u32 padded(u32 size)
    {
        return (size + 31) & ~31u;
    }

    // A 32-byte aligned buffer from a game heap (Network, else MenuInstance)
    // for Job::read(): Brawl's gfFileIO::readSDFile can free its destination
    // via gfHeapManager::free on short/failed reads (0x8001CD50-0x8001CDD8),
    // so every read destination must be a heap block and freeReadBuffer()
    // verifies pool liveness before freeing on any error result.
    u8* allocReadBuffer(u32 bytes);
    inline bool readFreedBuffer(int result, int status)
    {
        return result != kOk && status == 2;
    }
    void freeReadBuffer(u8*& buf, int result, int status);

    // A 32-byte aligned write buffer in Heaps::Network so async SDIO writes
    // never reference a module's static .bss across module unload. On kBusy,
    // freeWriteBuffer() drops the pointer without freeing so DMA stays safe.
    u8* allocWriteBuffer(u32 bytes);
    void freeWriteBuffer(u8*& buf, int result);

    // One asynchronous request at a time. Stores gfFileIOHandle in raw
    // pointer-aligned storage so Job is trivially destructible and module
    // unload (_epilog / __destroy_global_chain) never calls ~gfFileIOHandle()
    // on an in-flight SDIO request after a kBusy timeout.
    class Job {
    public:
        Job() : m_kind(kIdle), m_preset(kOk), m_readDest(NULL), m_readBytes(0)
        {
            m_handle.align = NULL;
        }
        bool busy() const
        {
            return m_kind != kIdle;
        }
        // Each returns false (and starts nothing) if a request is in flight.
        // A write sends padded(bytes) bytes from `data`; a read wants exactly
        // `bytes` bytes (the file may be longer; a shorter or missing one is
        // refused before anything is sent: kCorrupt, kMissing).
        bool makeFolder();
        bool write(const char* name, const void* data, u32 bytes);
        bool read(const char* name, void* dest, u32 bytes);
        bool remove(const char* name);
        // True once the request has finished; `result` is then a Result and
        // `status` the game's own return status.
        bool poll(int& result, int& status);
        // Waits for the request (at most `ms` milliseconds, sleeping 1 ms at
        // a time). Returns its Result; kBusy if it is still running.
        int wait(u32 ms, int& status);

    private:
        enum Kind { kIdle, kFolder, kWrite, kRead, kDelete };
        bool start(int kind, const char* name, char* pathOut);
        gfFileIOHandle& handle()
        {
            return *reinterpret_cast<gfFileIOHandle*>(m_handle.raw);
        }
        const gfFileIOHandle& handle() const
        {
            return *reinterpret_cast<const gfFileIOHandle*>(m_handle.raw);
        }
        union {
            void* align;
            u8 raw[sizeof(gfFileIOHandle)];
        } m_handle;
        int m_kind;
        int m_preset; // a read refused before it was sent: its Result
        void* m_readDest;
        u32 m_readBytes;
    };
    TM_STATIC_ASSERT(sizeof(gfFileIOHandle) == sizeof(void*), tm_file_io_handle_size);

    // The folder's files matching "*<suffix>", by the FA library
    // (synchronous). Calls each(name, size, ctx) per file; returns the count,
    // -1 if the folder cannot be read.
    typedef void (*ListFn)(const char* name, u32 size, void* ctx);
    int listFiles(const char* suffix, ListFn each, void* ctx);
    // The size of `name` in the folder, -1 if it is not there (FAFstat,
    // synchronous); exists() is fileSize() >= 0.
    int fileSize(const char* name);
    bool exists(const char* name);

    // Parameters for an A/B dual-slot versioned SD file pair (settings, bests,
    // Quick Setup). `validate` checks the format-specific body after header and
    // FNV-1a checksum verification.
    struct DualSlotSpec {
        const char* names[2];
        u32 magic;
        u16 minFormat;
        u16 maxFormat;
        u32 minSize;
        u32 cap;
        bool (*validate)(const u8* buf, u32 size, u16 format);
    };

    struct DualSlotLoad {
        int results[2];
        u32 seqs[2];
        u8* buf;      // winning kOk heap read buffer (caller frees via freeReadBuffer), or NULL
        int best;     // 0 or 1, or -1 if neither slot is usable
        u8 nextSlot;  // newest usable slot (or fallback so nextSlot ^ 1 is written next)
        u32 sequence; // seqs[best] when best >= 0, else 0
        u16 format;   // format of best slot when results[best] == kOk, else 0
        u32 size;     // file size of best slot when results[best] == kOk, else 0
        bool newer;   // best >= 0 && results[best] == kNewer
        bool damaged; // either slot returned kCorrupt or kOlder
    };

    // Trivially-destructible A/B dual-slot async SD file driver (safe as a
    // static global across module unload after kBusy DMA timeouts).
    class DualSlotFile {
    public:
        enum PollEvent { kPollNone = 0, kPollStaleDrained = 1, kPollWriteDone = 2 };

        void resetOnAttach()
        {
            m_phase = kIdle;
            m_stale = m_job.busy();
#if !defined(TM_MODULE_MAIN) || !defined(__MWERKS__)
            if (m_ownsBuf)
            {
                freeWriteBuffer(m_buf, m_stale ? kBusy : kOk);
                m_ownsBuf = false;
            }
#endif
            m_buf = NULL;
        }
        bool active() const
        {
            return m_phase != kIdle;
        }
        bool stale() const
        {
            return m_stale;
        }
        bool busy() const
        {
            return m_phase != kIdle || m_stale || m_job.busy();
        }
        int result() const
        {
            return m_result;
        }
        int status() const
        {
            return m_status;
        }
        u8 slot() const
        {
            return m_slot;
        }
        u32 sequence() const
        {
            return m_sequence;
        }
        u32 size() const
        {
            return m_size;
        }

        // Blocking A/B load of both slots. Transfers ownership of the winning
        // kOk heap read buffer to `out.buf` (caller frees with freeReadBuffer).
        void load(const DualSlotSpec& spec, DualSlotLoad& out);

        // Starts an async makeFolder + write sequence to `name`. When `ownsBuf`
        // is true, DualSlotFile releases `buf` via freeWriteBuffer() when done
        // or on start failure (leaving it intact on kBusy DMA timeout).
        bool beginWrite(const char* name, u8 slot, u32 sequence, u8* buf, u32 size, bool ownsBuf);

        // Advances an in-flight write or drains a timed-out stale job. On
        // kPollWriteDone with result() == kOk, copies size() bytes into
        // `copyOnOk` (if non-NULL) before releasing `m_buf`.
        int poll(u8* copyOnOk = NULL);

        // Synchronously waits for an active write to complete (up to 3000 ms
        // per phase). Returns false if no write was active.
        bool finish(u8* copyOnOk = NULL);

    private:
        enum Phase { kIdle = 0, kFolder = 1, kWrite = 2 };
        int readSync(const char* name, u8*& buf, u32 bytes);
        void complete(int result, int status, u8* copyOnOk);

        Job m_job;
        const char* m_name;
        u8* m_buf;
        int m_phase;
        int m_result;
        int m_status;
        u32 m_sequence;
        u32 m_size;
        u8 m_slot;
        bool m_stale;
        bool m_ownsBuf;
    };
}
}
