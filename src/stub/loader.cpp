// The module loader: the plugin carries larger modules appended to its own
// file, reads that file again and links the modules each scene's policy
// names (load_policy.cpp) into their heaps, unloading them at scene exit.
// They are linked as the game links its own modules (gfModule::create).
// The method is that of Brawl Online's PPOnline loader
// (game-code/PPOnlineLoader in its repository); the file format, the checks
// and the per-scene loading are the mod's own.
#include "stub/loader.h"

#include <OS/OSCache.h>
#include <OS/OSLink.h>
#include <OS/OSTime.h>
#include <revolution/FA.h>
#include <gf/gf_file_io_handle.h>
#include <gf/gf_heap_manager.h>
#include <gf/gf_memory_pool.h>
#include <gf/gf_scene.h>
#include <memory.h>
#include <string.h>
#include <sy_core.h>

#include "shared/drill_session.h"
#include "shared/game/code_probe.h"
#include "shared/game/heap.h"
#include "shared/game/mem.h"
#include "shared/game/scene.h"
#include "shared/interface.h"
#include "shared/log.h"
#include "stub/dispatch.h"
#include "stub/load_policy.h"
#include "stub/load_policy_core.h"
#include "stub/packed_file.h"
#include "stub/ppc.h"

// OSSleepTicks: RSBE01 rev 2 symbol 0x801E1A80 (link/EXTRA.lst), declared
// as the storage code does.
extern "C" void OSSleepTicks(s64 ticks);

namespace tm {
namespace loader {
    // Temporary buffer heap: at boot for the whole plugin file (MenuInstance
    // has about 5 MB then, 0x4EB900), and at scene start for one module's REL
    // image at a time while linking (3.58 MB free on character select, 0x79A60
    // = 498 KB free at match start, empty in both; freed before the module
    // runs). The game checks MenuInstance for leftover blocks at scene end.
    static const Heaps::HeapType kTempHeap = Heaps::MenuInstance;

    // The same relative form Syriinge reads plugins with ("plugins/<file>"),
    // which P+'s file patch resolves under MOD_PATCH_DIR "pf/". Syriinge
    // does not tell a plugin its file name, so the name is fixed.
    static const char kPfPath[] = "pf/plugins/" TM_PLUGIN_NAME ".rel";
    static const char* const kPath = kPfPath + 3;
    static const char kSettingsRel[] = "tm/settings-a.bin";
    TM_STATIC_ASSERT(sizeof(kSettingsRel) <= sizeof(kPfPath), tm_settings_rel_fits_sd_path);

    // Block and .bss both start 32-byte aligned (the header check limits a
    // module's own alignment to 32).
    static u32 align32(u32 n)
    {
        return (n + 31) & ~31u;
    }

    typedef const iface::ModuleInfo* (*ModuleProlog)();
    typedef void (*ModuleEpilog)();

    struct HeapSnap {
        u32 freeBytes;
        u32 largest;
        u16 freeBlocks;
        u16 allocated;
    };

    struct Loaded {
        const packed::Image* image;
        Heaps::HeapType heap;
        u8* block;
        const iface::ModuleInfo* info;
        HeapSnap before;
    };

    static packed::Image s_images[packed::kMaxModules];
    static u32 s_imageCount = 0;
    // The modules loaded for the current scene, in load order. A later one
    // may be linked against an earlier one, so they are unloaded last first.
    static Loaded s_mods[policy::kMaxPlacements];
    static u32 s_loadedCount = 0;
    static const gfScene* s_loadedScene = NULL;
    static s8 s_coldOfflineVs = -1;
#if !defined(TM_TEST_TELEMETRY) || (TM_TEST_TELEMETRY != 0)
    static bool s_otherAllocationLogged = false;
    static u8 s_sharedMask = 0u;
#endif

    // Module kinds are four-letter tags ("MTCH"); logs print them as text.
#define TM_KIND "%.4s"
#define TM_KIND_ARG(kind) reinterpret_cast<const char*>(&(kind))

    void init()
    {
#ifdef __MWERKS__
        if (!game::code_probe::hasFpcSdReadHooks())
        {
            TM_LOG("modules: no FPC SD hooks\n");
            return;
        }
#endif
        gfFileIOHandle handle;
        bool read = handle.read(kPath, kTempHeap, 0);
        u8* buffer = static_cast<u8*>(handle.getBuffer());
        u32 size = static_cast<u32>(handle.getSize());
        const char* why = "read failed";
        bool okBuf = game::isRam(buffer);
        if (read && okBuf)
        {
            why = packed::inspect(buffer, size, s_images, s_imageCount);
        }
        // As Syriinge does: the buffer is ours to free, then the request.
        if (okBuf)
        {
            free(buffer);
        }
        handle.release();

#if !defined(TM_TEST_TELEMETRY) || (TM_TEST_TELEMETRY != 0)
        const char* root = game::isRam(MOD_PATCH_DIR) ? MOD_PATCH_DIR : "?";
        TM_STUB_LOG("modules: %s%s: %s; %u-byte file, %u module(s)\n", root, kPfPath, why != NULL ? why : "ok", size,
                    s_imageCount);
#else
        (void)why;
#endif
        for (u32 i = 0; i < s_imageCount; i++)
        {
            const packed::Image& m = s_images[i];
            TM_LOG("module " TM_KIND ": id %u, %x+%x bss %x crc %08x: %s\n", TM_KIND_ARG(m.kind), m.id,
                   m.offset, m.size, m.bssSize, m.checksum, m.rejected != NULL ? m.rejected : "ok");
        }
    }

    // "sd:" + MOD_PATCH_DIR ("/Project+/" or custom "/REX_/") + rel:
    // returns the offset where `rel` was written, or 0 if MOD_PATCH_DIR does
    // not start with '/' or is not null-terminated.
    static const u32 kSdPathMax = 3 + sizeof(MOD_PATCH_DIR) + 1 + sizeof(kPfPath);
    static u32 sdPathFor(char* out, const char* rel, u32 relSize)
    {
        if (MOD_PATCH_DIR[0] != '/')
        {
            return 0u;
        }
        out[0] = 's';
        out[1] = 'd';
        out[2] = ':';
        u32 at = 3;
        for (u32 i = 0; i < sizeof(MOD_PATCH_DIR) && MOD_PATCH_DIR[i] != '\0'; i++)
        {
            out[at++] = MOD_PATCH_DIR[i];
        }
        if (at == 3 || at == 3 + sizeof(MOD_PATCH_DIR))
        {
            return 0u;
        }
        // Strip trailing '/' and "/." padding (e.g. FPC REDUX "/rex_/././" -> "/rex_/").
        while (at > 3 && (out[at - 1] == '/' || (out[at - 1] == '.' && out[at - 2] == '/')))
        {
            at--;
        }
        out[at++] = '/';
        memcpy(out + at, rel, relSize);
        return at;
    }

    static bool sdPath(char* out)
    {
        return sdPathFor(out, kPfPath, sizeof(kPfPath)) != 0u;
    }

    // The plugin file's size on the SD card right now, as FAFstat gives it
    // (the FA library takes the path without "sd:"); 0 if it is not there.
#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static u32 fileSizeNow(const char* path)
    {
        // Spare room past the declared record, as the storage code leaves.
        struct {
            FAStat st;
            u8 spare[32];
        } s;
        if (FAFstat(path + 3, &s.st) != 0 || s.st.filesize <= 0)
        {
            return 0;
        }
        return static_cast<u32>(s.st.filesize);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // Undoes a link: runs the module's destructors, takes it off the OS
    // module list and frees its memory.
#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void unlinkAndFree(const OSModuleHeader* header, u8* block)
    {
        reinterpret_cast<ModuleEpilog>(header->epilog)();
        OSUnlink(const_cast<OSModuleInfo*>(&header->info));
        free(block);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static const char* checkInfo(const iface::ModuleInfo* info, u32 kind)
    {
        if (!game::isRam(info) || info->magic != iface::kModuleMagic || info->kind != kind
            || !game::isRam(reinterpret_cast<const void*>(info->attach))
            || !game::isRam(reinterpret_cast<const void*>(info->detach)))
        {
            return "bad info";
        }
        if (info->version != iface::kVersion)
        {
            return "version mismatch";
        }
        return NULL;
    }

#if defined(TM_MODULE_STUB) && defined(TM_TEST_TELEMETRY) && (TM_TEST_TELEMETRY == 0)
#define TM_NOT_LOADED(kind, why) (false)
#else
#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static bool notLoaded(u32 kind, const char* why)
    {
        TM_STUB_LOG("module " TM_KIND ": not loaded: %s\n", TM_KIND_ARG(kind), why);
        return false;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
#define TM_NOT_LOADED(kind, why) notLoaded((kind), (why))
#endif

    static const packed::Image* findImage(u32 kind)
    {
        for (u32 i = 0; i < s_imageCount; i++)
        {
            if (s_images[i].kind == kind)
            {
                return &s_images[i];
            }
        }
        return NULL;
    }

    // Split-stream linking matching gfModule::create (0x800264D8): [0..fixSize)
    // is already resident in `block` (permanent heap), and only the relocation
    // tail [tailStart..size) sits in `temp` (MenuInstance). Kept external
    // imports (< fixSize) stay untouched in `block`; dropped imports (>= fixSize)
    // are shifted into `temp` so OSLinkFixed reads their relocation lists there,
    // truncates header->impSize in place, zeroes .bss, and frees `temp`.
    static bool linkSplit(u8* block, u8* temp, u32 tailStart, const packed::Image& image)
    {
        OSModuleHeader* header = reinterpret_cast<OSModuleHeader*>(block);
        OSImportInfo* imps = reinterpret_cast<OSImportInfo*>(block + header->impOffset);
        u32 impCount = header->impSize / sizeof(OSImportInfo);
        u32 tailDelta = temp != NULL ? (reinterpret_cast<u32>(temp) - tailStart - reinterpret_cast<u32>(block)) : 0u;
        for (u32 i = 0; i < impCount; i++)
        {
            if (imps[i].offset >= image.fixSize)
            {
                imps[i].offset += tailDelta;
            }
        }

        // fixSize from the boot check: linking turns the header's into an address.
        bool linked = OSLinkFixed(&header->info, block + align32(image.fixSize)) != 0;
        if (temp != NULL)
        {
            free(temp);
        }
        if (!linked)
        {
            return false;
        }
        // OSLinkFixed only flushes exec sections touched by R_DOLPHIN_SECTION;
        // flush the whole loaded prefix so all code is visible on hardware.
        ppc::flushCode(block, image.fixSize);
        return true;
    }

    static bool poolBlockLive(const void* buf, Heaps::HeapType heap)
    {
#ifdef __MWERKS__
        // Caller already verified isRam(buf) and 32-byte pool alignment.
        u32 addr = reinterpret_cast<u32>(buf);
        if (*reinterpret_cast<const u32*>(addr - 4) != 0xCCCCCCCCu)
        {
            return false;
        }
        u32 block = *reinterpret_cast<const u32*>(addr - 12);
        return game::isRam(reinterpret_cast<const void*>(block))
               && (*reinterpret_cast<const u8*>(block + 19) & 1u) == 0u
               && *reinterpret_cast<const u32*>(block) == reinterpret_cast<u32>(gfHeapManager::getHeap(heap));
#else
        (void)heap;
        return host_game_block_live(buf);
#endif
    }

    // Allocates `allocBytes` from `heap` and reads `readLen` bytes from `path`
    // at `off` into it using readRequestNoSync ("sd:" path required so P+'s
    // ReadSD Length Fix 0x8001CCB8 honors `readLen`). Handles Brawl's short-read
    // auto-free (0x8001CDD4) via poolBlockLive() without double-freeing `dest`
    // and enforces a 3000 ms timeout so a wedged SD card never hangs the scene.
#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static u8* allocAndRead(const char* path, u32 off, u32 readLen, Heaps::HeapType heap, u32 allocBytes, u32 kind)
    {
        u8* dest = static_cast<u8*>(gfMemoryPool::alloc(gfHeapManager::getHeap(heap), allocBytes, 32));
        if (!game::isRam(dest))
        {
            TM_NOT_LOADED(kind, "allocation failed");
            return NULL;
        }
        // Flush dirty cache lines from prior heap owners before SDIO DMA reads
        // into `dest`, and flush/invalidate again once DMA completes so no
        // speculatively prefetched stale lines survive before checksum/linking.
        DCFlushRange(dest, allocBytes);
        enum { kReadTimeoutMs = 3000 };
        bool timedOut = false;
        int status = -1;
        gfFileIOHandle handle;
        if (handle.readRequestNoSync(path, dest, static_cast<int>(readLen), static_cast<int>(off)))
        {
            u32 waited = 0;
            while (!handle.isReady() && waited < kReadTimeoutMs)
            {
                OSSleepTicks(OS_MSEC_TO_TICKS(1));
                waited++;
            }
            if (handle.isReady())
            {
                status = handle.getReturnStatus();
                handle.release();
            }
            else
            {
                // Still in flight on the I/O thread: cancel best-effort,
                // detach handle so ~gfFileIOHandle does not release an active
                // request, and leave `dest` allocated to avoid DMA UAF.
                handle.cancelRequest();
                handle.m_request = NULL;
                timedOut = true;
            }
        }
        else
        {
            handle.release();
        }
        if (status == 0)
        {
            DCFlushRange(dest, allocBytes);
            return dest;
        }
        if (timedOut)
        {
            TM_NOT_LOADED(kind, "read timed out");
            return NULL;
        }
        bool live = poolBlockLive(dest, heap);
        if (live)
        {
            free(dest);
        }
        TM_STUB_LOG("module " TM_KIND ": read err %d, block %s\n", TM_KIND_ARG(kind), status,
                    live ? "kept" : "freed by the game");
        TM_NOT_LOADED(kind, "read failed");
        return NULL;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static u32 ownBlocksInHeap(Heaps::HeapType h)
    {
        u32 n = 0;
        for (u32 i = 0; i < s_loadedCount; i++)
        {
            if (s_mods[i].heap == h)
            {
                n++;
            }
        }
        return n;
    }

    static bool heapFits(Heaps::HeapType h, bool onlyEmpty, u32 need, game::HeapUsage& out)
    {
        return game::heapUsage(h, out) && (!onlyEmpty || out.allocated == ownBlocksInHeap(h)) && out.largest >= need;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // Streams [0..align32(fixSize)) directly into `place.heap` (or its optional
    // fallback heap) and only the dropped relocation tail into `kTempHeap`,
    // verifies header + split FNV-1a, links with OSLinkFixed, frees the small
    // tail buffer and attaches it.
    static bool loadOne(const policy::Placement& place, const char* path, u32 fileSize, const gfScene* scene,
                        u32 startTick)
    {
        (void)startTick;
        u32 kind = place.kind;
        Heaps::HeapType heap = place.heap;
        const packed::Image* image = findImage(kind);
        if (image == NULL || image->rejected != NULL)
        {
            return TM_NOT_LOADED(kind, image == NULL ? "none in file" : "rejected at boot");
        }
        u32 fixAligned = align32(image->fixSize);
        u32 bytes = fixAligned + align32(image->bssSize);
        game::HeapUsage before;
        bool onlyIfEmpty = place.onlyIfEmpty;
        bool heapOk = heapFits(heap, onlyIfEmpty, bytes, before);
        if (!heapOk && place.hasFallback && place.fallbackHeap != heap
            && heapFits(place.fallbackHeap, place.fallbackOnlyIfEmpty, bytes, before))
        {
            heap = place.fallbackHeap;
            onlyIfEmpty = place.fallbackOnlyIfEmpty;
            heapOk = true;
            TM_STUB_LOG("module " TM_KIND ": heap fallback %s\n", TM_KIND_ARG(kind), game::heapName(heap));
        }
        if (!heapOk)
        {
#if !defined(TM_TEST_TELEMETRY) || (TM_TEST_TELEMETRY != 0)
            if (!game::heapUsage(place.heap, before))
            {
                return TM_NOT_LOADED(kind, "no heap");
            }
            if (place.onlyIfEmpty && before.allocated != ownBlocksInHeap(place.heap))
            {
                TM_STUB_LOG("module " TM_KIND ": %s has %u\n", TM_KIND_ARG(kind), game::heapName(place.heap),
                            before.allocated);
                return false;
            }
            TM_STUB_LOG("module " TM_KIND ": needs %x/%x\n", TM_KIND_ARG(kind), bytes, before.largest);
#endif
            return false;
        }
        if (path == NULL || fileSize < image->offset || fileSize - image->offset < image->size)
        {
            return TM_NOT_LOADED(kind, "read failed");
        }

        u32 tailStart = image->fixSize & ~31u;
        u32 tailSize = image->fixSize < image->size ? (image->size - tailStart) : 0u;
        u32 tailAlloc = align32(tailSize);
        Heaps::HeapType tempHeap = kTempHeap;
        if (tailSize != 0u)
        {
            game::HeapUsage tempUsage;
            bool haveTemp = game::heapUsage(tempHeap, tempUsage);
            if (!haveTemp || tempUsage.largest < tailAlloc)
            {
                static const Heaps::HeapType kFallbackHeaps[2] = {
                    Heaps::PokemonResource,
                    Heaps::AssistFigureResource
                };
                game::HeapUsage fb;
                bool picked = false;
                for (int fi = 0; fi < 2; fi++)
                {
                    Heaps::HeapType cand = kFallbackHeaps[fi];
                    u32 need = tailAlloc + (heap == cand ? bytes + 0x1000u : 0u);
                    if (heapFits(cand, false, need, fb))
                    {
                        tempHeap = cand;
                        if (fi == 0)
                        {
                            TM_STUB_LOG("module " TM_KIND ": temp fallback PokemonResource (%x/%x)\n", TM_KIND_ARG(kind),
                                        need, fb.largest);
                        }
                        picked = true;
                        break;
                    }
                }
                if (!picked)
                {
                    if (!haveTemp)
                    {
                        return TM_NOT_LOADED(kind, "no temp heap");
                    }
                    TM_STUB_LOG("module " TM_KIND ": temp needs %x/%x\n", TM_KIND_ARG(kind), tailAlloc,
                                tempUsage.largest);
                    return false;
                }
            }
        }

        u8* block = allocAndRead(path, image->offset, fixAligned, heap, bytes, kind);
        if (block == NULL)
        {
            return false;
        }

        // The file may have changed since boot; verify header, fixed bounds and
        // import offsets before allocating the tail buffer or linking.
        const OSModuleHeader* src = reinterpret_cast<const OSModuleHeader*>(block);
        const char* why = (src->fixSize != image->fixSize || src->bssSize != image->bssSize)
                              ? "header changed"
                              : packed::checkHeader(src, image->size, image->id);
        u8* temp = NULL;
        if (why == NULL && tailSize != 0u)
        {
            temp = allocAndRead(path, image->offset + tailStart, tailSize, tempHeap, tailAlloc, kind);
            if (temp == NULL)
            {
                free(block);
                return false;
            }
        }
        if (why == NULL)
        {
            u32 sum = packed::checksum(block, image->fixSize);
            if (temp != NULL)
            {
                u32 lead = image->fixSize - tailStart;
                sum = packed::checksum(temp + lead, image->size - image->fixSize, sum);
            }
            if (sum != image->checksum)
            {
                why = "checksum mismatch";
            }
        }
        if (why == NULL && !linkSplit(block, temp, tailStart, *image))
        {
            temp = NULL;
            why = "OSLinkFixed failed";
        }
        if (why != NULL)
        {
            if (temp != NULL)
            {
                free(temp);
            }
            free(block);
            return TM_NOT_LOADED(kind, why);
        }

        const OSModuleHeader* header = reinterpret_cast<const OSModuleHeader*>(block);
        // A later module only registers with the ones before it; if it is
        // refused, the callbacks they filled are put back as they were.
        iface::Callbacks kept;
        memcpy(&kept, &dispatch::table().callbacks, sizeof(kept));
        const iface::ModuleInfo* info = reinterpret_cast<ModuleProlog>(header->prolog)();
        why = checkInfo(info, kind);
        if (why == NULL && !info->attach(&dispatch::table()))
        {
            why = "attach refused";
        }
        if (why != NULL)
        {
            memcpy(&dispatch::table().callbacks, &kept, sizeof(kept));
            unlinkAndFree(header, block);
            TM_STUB_LOG("module " TM_KIND ": refused (%s; v%u)\n", TM_KIND_ARG(kind), why, iface::kVersion);
            return false;
        }

        Loaded& mod = s_mods[s_loadedCount++];
        if (s_loadedCount == 1u)
        {
            s_loadedScene = scene;
        }
        mod.image = image;
        mod.heap = heap;
        mod.block = block;
        mod.info = info;
        mod.before.freeBytes = before.freeBytes;
        mod.before.freeBlocks = static_cast<u16>(before.freeBlocks);
        mod.before.largest = before.largest;
        mod.before.allocated = static_cast<u16>(before.allocated);
#if !defined(TM_TEST_TELEMETRY) || (TM_TEST_TELEMETRY != 0)
        u8 bit = static_cast<u8>(1u << (s_loadedCount - 1u));
        s_sharedMask = onlyIfEmpty ? static_cast<u8>(s_sharedMask & ~bit) : static_cast<u8>(s_sharedMask | bit);
        s_otherAllocationLogged = false;
        u32 micros = OS_TICKS_TO_USEC(OSGetTick() - startTick);
        game::HeapUsage after;
        game::heapUsage(heap, after);
        TM_STUB_LOG("module " TM_KIND ": loaded v%s at %08x in %s; free %x largest %x blocks %u -> free %x largest %x"
                    "; %u us\n",
                    TM_KIND_ARG(kind), game::isRam(info->buildVersion) ? info->buildVersion : "?", block,
                    game::heapName(heap), before.freeBytes, before.largest, before.allocated, after.freeBytes,
                    after.largest, micros);
#endif
        return true;
    }

    void unload(const char* when)
    {
        if (s_loadedCount == 0)
        {
            return;
        }
        dispatch::clearCallbacks();
        while (s_loadedCount > 0)
        {
            const Loaded& mod = s_mods[--s_loadedCount];
            mod.info->detach();
            unlinkAndFree(reinterpret_cast<const OSModuleHeader*>(mod.block), mod.block);
            game::HeapUsage after;
            bool exists = game::heapUsage(mod.heap, after);
            const HeapSnap& b = mod.before;
            bool baseline = exists && after.freeBytes == b.freeBytes && after.largest == b.largest
                            && after.freeBlocks == b.freeBlocks && after.allocated == b.allocated;
            TM_LOG("module " TM_KIND ": unloaded %s; free %x largest %x blocks %u, back to baseline: %s\n",
                   TM_KIND_ARG(mod.image->kind), when, after.freeBytes, after.largest, after.allocated,
                   baseline ? "yes" : "NO");
        }
    }

    void onSceneStart()
    {
        gfScene* scene = game::currentScene();
        policy::Placement placements[policy::kMaxPlacements];
        u32 count = policy::forSceneStart(scene, placements);
        if (count == 0 || s_loadedCount != 0)
        {
            return;
        }
#if !defined(TM_TEST_TELEMETRY) || (TM_TEST_TELEMETRY != 0)
        u32 startTick = OSGetTick();
#else
        u32 startTick = 0u;
#endif
        char path[kSdPathMax];
        const char* sd = s_imageCount != 0 && sdPathFor(path, kPfPath, sizeof(kPfPath)) != 0u ? path : NULL;
        u32 fileSize = sd != NULL ? fileSizeNow(sd) : 0;
        // Each module may depend on the ones before it, so everything stops
        // at the first one that cannot be loaded.
        for (u32 i = 0; i < count && loadOne(placements[i], sd, fileSize, scene, startTick); i++)
        {
        }
    }

    void onSceneExit()
    {
        if (s_loadedCount != 0 && game::currentScene() == s_loadedScene)
        {
            unload("at scene exit");
        }
    }

    void onSequenceChange()
    {
        drills::Session* sess = dispatch::session();
        if (sess == NULL || (sess->pendingSequence != drills::kPendingSeqReplay
                             && sess->pendingSequence != drills::kPendingSeqTraining))
        {
            return;
        }
        const char* want = sess->pendingSequence == drills::kPendingSeqReplay ? "sqReplay" : "sqTraining";
        sess->pendingSequence = drills::kPendingSeqNone;
        gfSceneManager* m = game::sceneMgr();
        if (m == NULL)
        {
            return;
        }
        for (int i = 0; i < m->m_sequenceCount && i < 50; i++)
        {
            gfSequence* seq = m->m_sequences[i];
            if (game::isRam(seq) && game::isRam(seq->m_sequenceName)
                && strcmp(seq->m_sequenceName, want) == 0)
            {
                m->m_nextSequence = seq;
                *reinterpret_cast<s32*>(reinterpret_cast<u8*>(m) + 0x31C) = 0;
                return;
            }
        }
    }

    bool hasExtra()
    {
        return s_loadedCount >= 2u;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    bool probeColdOfflineVs()
    {
        if (s_coldOfflineVs >= 0)
        {
            return s_coldOfflineVs != 0;
        }
        if (s_imageCount == 0u)
        {
            return false;
        }
        char path[kSdPathMax];
        u32 relAt = sdPathFor(path, kSettingsRel, sizeof(kSettingsRel));
        if (relAt == 0u)
        {
            return false;
        }
        bool hasBest = false;
        bool ioErr = false;
        u32 bestSeq = 0u;
        bool bestOptIn = false;
        enum { kSettingsCap = 1024, kSlotCharOffset = 12 };
        for (int slot = 0; slot < 2; slot++)
        {
            path[relAt + kSlotCharOffset] = static_cast<char>('a' + slot);
            u32 fileBytes = fileSizeNow(path);
            if (fileBytes < 32u)
            {
                continue;
            }
            u32 readLen = fileBytes <= kSettingsCap ? fileBytes : static_cast<u32>(kSettingsCap);
            u8* buf = allocAndRead(path, 0u, readLen, kTempHeap, align32(readLen), iface::kKindMatch);
            if (buf == NULL)
            {
                ioErr = true;
                continue;
            }
            u32 seq = 0u;
            bool optIn = false;
            bool ok = policy::parseSettingsFileOfflineVs(buf, readLen, fileBytes, seq, optIn);
            free(buf);
            if (ok && (!hasBest || static_cast<s32>(seq - bestSeq) > 0))
            {
                hasBest = true;
                bestSeq = seq;
                bestOptIn = optIn;
            }
        }
        if (!ioErr)
        {
            s_coldOfflineVs = bestOptIn ? 1 : 0;
        }
        return bestOptIn;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    void checkScene()
    {
        if (s_loadedCount == 0)
        {
            return;
        }
        if (game::currentScene() != s_loadedScene)
        {
            // The heaps may already be gone, so nothing in them is touched.
            dispatch::clearCallbacks();
            s_loadedCount = 0;
            TM_STUB_LOG("modules: still loaded in %s; off\n", game::sceneName());
            return;
        }
#if !defined(TM_TEST_TELEMETRY) || (TM_TEST_TELEMETRY != 0)
        for (u32 i = 0; i < s_loadedCount && !s_otherAllocationLogged; i++)
        {
            if ((s_sharedMask & (1u << i)) != 0u)
            {
                continue;
            }
            const Loaded& mod = s_mods[i];
            game::HeapUsage now;
            u32 expected = ownBlocksInHeap(mod.heap);
            if (game::heapUsage(mod.heap, now) && now.allocated != expected)
            {
                s_otherAllocationLogged = true;
                TM_STUB_LOG("module " TM_KIND ": heap has %u blocks, expected %u\n", TM_KIND_ARG(mod.image->kind),
                            now.allocated, expected);
            }
        }
#endif
    }
}
}
