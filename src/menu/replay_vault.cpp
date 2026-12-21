#include "menu/replay_vault.h"

#include <cstdio>
#include <gf/gf_heap_manager.h>
#include <gf/gf_memory_pool.h>
#include <gf/gf_pad_status.h>
#include <gf/gf_scene.h>
#include <gf/gf_task_scheduler.h>
#include <gm/gm_global.h>
#include <memory.h>
#include <revolution/FA.h>
#include <string.h>
#include <sy_core.h>

#include "main/game/replay_takeover_core.h"
#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/settings.h"
#include "main/storage/areas.h"
#include "main/storage/block.h"
#include "main/storage/file_io.h"
#include "main/storage/format.h"
#include "main/ui/style.h"
#include "menu/autoplay.h"
#include "menu/game/training.h"
#include "menu/menu_ui.h"
#include "menu/names.h"
#include "menu/services.h"
#include "menu/sound.h"
#include "shared/block_layout.h"
#include "shared/brep_core.h"
#include "shared/brep_inflate.h"
#include "shared/brep_stock_index.h"
#include "shared/drill_session.h"
#include "shared/game/code_menu.h"
#include "shared/game/code_probe.h"
#include "shared/game/heap.h"
#include "shared/game/mem.h"
#include "shared/game/menu_sound.h"
#include "shared/game/name_tags.h"
#include "shared/game/pad_bits.h"
#include "shared/game/pad_map.h"
#include "shared/game/scene.h"
#include "shared/log.h"
#include "shared/pplus_addrs.h"
#include "shared/replay_bin_core.h"
#include "shared/replay_bridge.h"
#include "stub/load_policy_core.h"

namespace tm {
namespace menu {
namespace replayVault {
    using namespace ui::style;

    enum EntryKind {
        kEntryBin = 0,
        kEntryBrep = 1
    };

    enum EntrySource {
        kSrcSd = 0,
        kSrcBrawlback = 1,
        kSrcBrawlOnline = 2,
        kSrcWiiSd = 3
    };

    enum EntryState {
        kStateUnread = 0,
        kStateReady = 1,
        kStateWiiEncrypted = 2,
        kStateInvalid = 3,
        kStateBadVersion = 4
    };

    enum {
        kMaxEntries = 64,
        kMaxSubdirs = 16,
        kPageRows = kVisibleRows,
        kPathCap = 224,
        kSubdirCap = 36,
        kStickDeadZone = 40,
        kWorkPtrOff = 0x1ACu,
        kWorkIsExitingOff = 0x1BF4u,
        kWorkSubStateOff = 0x1BFCu,
        kWorkMaxItemsOff = 0x1CF8u,
        kWorkSceneOff = 0x1D0Cu,
        kWorkExitCodeOff = 0x1D10u,
        kWorkExitDelayOff = 0x1D14u,
        kWorkPreloadOff = 0x1D18u,
        kCodeMenuRegionSize = 0x2520u,
        kControlsTakeoverField = offsetof(main::ControlSettings, replayTakeover),
        kControlsHideShortField = offsetof(main::ControlSettings, hideShortReplays),
        kVaultExitBack = 1,
        kInfoMaxStored = 4096u,
        kInfoMaxRaw = 8192u,
        kSetpMaxStored = 16384u,
        kSetpMaxRaw = 32768u
    };

    struct ReplayEntry {
        char path[kPathCap];
        char folder[kSubdirCap];
        u32 fileSize;
        u32 frameCount;
        u16 stageKind;
        u8 kind;       // EntryKind
        u8 source;     // EntrySource
        u8 state;      // EntryState
        u8 playerCount;
        u8 activeMask;
        u8 isTeams;
        u8 charKind[4];
        char tag[4][brep::kTagMax];
        u32 localMin; // .brep INFO local recording timestamp (minutes since 2000), 0 = unknown
    };

    struct ListBuf {
        FAEntryInfo e;
        u8 spare[256];
        char pat[kPathCap];
        char full[kPathCap];
        char subdirs[kMaxSubdirs][kSubdirCap];
        ReplayEntry swapTmp;
    };

    struct VaultState {
        ReplayEntry entries[kMaxEntries];
        brep::InflateWork inflateWork;
        brep::SetpData setpWork;
        brep::CodeMenuLine cmLines[brep::kMaxCodeMenuLines];
        storage::DualSlotFile settingsDriver;
        u8 cardBuf[storage::kSettingsFileCap];
        u32 cardSize;
        u32 cardSeq;
        u8 cardSlot;
        bool hasCard;
        bool cardReadOnly;
        bool takeoverOn;
        bool hideShortOn;
        bool drawerOpen;
        bool scanned;
        bool launching;
        bool waitRelease;
        int count;
        int visCount;
        int hiddenShortCount;
        u8 visible[kMaxEntries];
        int row;
        int hydrateIdx;
        u32 controllerType;
        Repeat repeat[2];
        ModalAnim anim;
        u8 slideTick;
        u32 prevHeld[8];
        char notice[72];
        bool noticeError;
        u16 noticeTimer;
        char autoplay[autoplay::kAutoplayPathCap]; // launcher-requested .brep path, or empty
        u16 autoplayWait;
        u16 autoplaySettled;
        bool listMode;                             // launcher replay-list mode (brawlonline.txt)
        bool leaving;
        u16 leaveWait;
        u16 ctrlTag[game::tags::kNameChars];       // saved takeover controls tag (empty = Replay's)
        bool picking;
        int pickRow;
        int pickCount;
        u8 pickSlots[game::tags::kSlots];
    };

    static VaultState* s_v = NULL;

    static bool validateSettingsCard(const u8* buf, u32 size, u16)
    {
        if (size < sizeof(storage::FileHeader) + sizeof(storage::SettingsHead))
        {
            return false;
        }
        const storage::SettingsHead* head =
            reinterpret_cast<const storage::SettingsHead*>(buf + sizeof(storage::FileHeader));
        u32 tableOff = sizeof(storage::FileHeader) + sizeof(storage::SettingsHead);
        u32 tableBytes = static_cast<u32>(head->areaCount) * static_cast<u32>(sizeof(storage::AreaEntry));
        return head->areaCount <= 32u && tableOff <= size && tableBytes <= size - tableOff;
    }

    static const storage::DualSlotSpec kSettingsSpec = {
        {"settings-a.bin", "settings-b.bin"},
        storage::kSettingsMagic,
        storage::kSettingsFormat,
        storage::kSettingsFormat,
        sizeof(storage::FileHeader) + sizeof(storage::SettingsHead),
        storage::kSettingsFileCap,
        validateSettingsCard
    };

    // Locates stock muReplayTask::Work ("Replay") via g_taskScheduler category lists.
    static u8* findReplayWork()
    {
        gfTaskScheduler* sched = g_taskScheduler;
        gfScene* curScene = game::currentScene();
        if (!game::isRam(sched) || !game::isRam(curScene))
        {
            return NULL;
        }
        const u8* sb = reinterpret_cast<const u8*>(sched);
        for (u32 grp = 0u; grp < 40u; grp++)
        {
            const u8* t = *reinterpret_cast<const u8* const*>(sb + 0x58u + grp * 4u);
            u32 guard = 0u;
            while (game::isRam(t) && guard++ < 128u)
            {
                const char* nm = *reinterpret_cast<const char* const*>(t);
                if (game::isRam(nm) && strcmp(nm, "Replay") == 0)
                {
                    u8* work = *reinterpret_cast<u8* const*>(t + kWorkPtrOff);
                    if (game::isRam(work)
                        && *reinterpret_cast<void* const*>(work + kWorkSceneOff) == static_cast<void*>(curScene)
                        && *reinterpret_cast<const u32*>(work + kWorkMaxItemsOff) == 50u)
                    {
                        return work;
                    }
                }
                t = *reinterpret_cast<const u8* const*>(t + 0x10u);
            }
        }
        return NULL;
    }

    static bool stockUiBusy(const u8* work)
    {
        if (work == NULL)
        {
            return true;
        }
        s32 exiting = *reinterpret_cast<const s32*>(work + kWorkIsExitingOff);
        s32 subState = *reinterpret_cast<const s32*>(work + kWorkSubStateOff);
        return exiting != 0 || subState != 0;
    }

    static void setNotice(const char* msg, bool err)
    {
        if (s_v == NULL)
        {
            return;
        }
        if (msg == NULL)
        {
            s_v->notice[0] = '\0';
            s_v->noticeError = false;
            s_v->noticeTimer = 0u;
            return;
        }
        strncpy(s_v->notice, msg, sizeof(s_v->notice) - 1u);
        s_v->notice[sizeof(s_v->notice) - 1u] = '\0';
        s_v->noticeError = err;
        s_v->noticeTimer = 240u;
    }

    static void copyShortStr(char* dst, u32 cap, const char* src)
    {
        if (cap == 0u) return;
        u32 i = 0u;
        while (i + 1u < cap && src[i] != '\0')
        {
            dst[i] = src[i];
            i++;
        }
        dst[i] = '\0';
    }

    static const char* baseNameOf(const char* path)
    {
        const char* last = path;
        for (const char* p = path; *p != '\0'; p++)
        {
            if (*p == '/' || *p == '\\')
            {
                last = p + 1;
            }
        }
        return last;
    }

    static bool terminatedWithin(const char* s, u32 cap)
    {
        for (u32 i = 0u; i < cap; i++)
        {
            if (s[i] == '\0')
            {
                return true;
            }
        }
        return false;
    }

    static bool pathExistsInList(const char* path)
    {
        for (int i = 0; i < s_v->count; i++)
        {
            const char* a = s_v->entries[i].path;
            const char* b = path;
            bool same = true;
            for (;;)
            {
                char ca = replay::binAsciiLower(*a++);
                char cb = replay::binAsciiLower(*b++);
                if (ca != cb)
                {
                    same = false;
                    break;
                }
                if (ca == '\0')
                {
                    break;
                }
            }
            if (same)
            {
                return true;
            }
        }
        return false;
    }

    static int compareEntryOrder(const char* folderA, const char* pathA, const char* folderB, const char* pathB)
    {
        int cmp = strcmp(folderA, folderB);
        if (cmp != 0)
        {
            return cmp;
        }
        return strcmp(baseNameOf(pathA), baseNameOf(pathB));
    }

    static void addScannedFile(const char* fullPath, const char* folder, u32 size, u8 kind, u8 src)
    {
        if (s_v == NULL || pathExistsInList(fullPath))
        {
            return;
        }
        int dstIdx = -1;
        if (s_v->count < kMaxEntries)
        {
            dstIdx = s_v->count++;
        }
        else
        {
            // Keep the newest kMaxEntries across all scanned directories regardless of raw FAT order.
            int oldestIdx = 0;
            for (int i = 1; i < kMaxEntries; i++)
            {
                if (compareEntryOrder(s_v->entries[i].folder, s_v->entries[i].path,
                                      s_v->entries[oldestIdx].folder, s_v->entries[oldestIdx].path)
                    < 0)
                {
                    oldestIdx = i;
                }
            }
            if (compareEntryOrder(folder, fullPath, s_v->entries[oldestIdx].folder, s_v->entries[oldestIdx].path) > 0)
            {
                dstIdx = oldestIdx;
            }
            else
            {
                return;
            }
        }
        ReplayEntry& e = s_v->entries[dstIdx];
        memset(&e, 0, sizeof(e));
        copyShortStr(e.path, sizeof(e.path), fullPath);
        copyShortStr(e.folder, sizeof(e.folder), folder);
        e.fileSize = size;
        e.kind = kind;
        e.source = src;
        e.state = kStateUnread;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void scanDirFiles(const char* dir, const char* folderLabel, u8 defaultBinSrc, ListBuf* lb)
    {
        int n = snprintf(lb->pat, sizeof(lb->pat), "%s/*", dir);
        if (n <= 0 || static_cast<u32>(n) >= sizeof(lb->pat))
        {
            return;
        }
        if (FAFsfirst(lb->pat, 0x20, &lb->e) != 0)
        {
            return;
        }
        do
        {
            if ((static_cast<u8>(lb->e._flag) & 0x10u) != 0u || lb->e.size <= 0)
            {
                continue;
            }
            bool hasLfn = lb->e.name[0] != '\0';
            const char* name = hasLfn ? lb->e.name : lb->e.shortname;
            u32 cap = hasLfn ? 255u : static_cast<u32>(sizeof(lb->e.shortname));
            if (name[0] != '.' && terminatedWithin(name, cap))
            {
                bool isBrep = replay::binHasSuffixCi(name, ".brep");
                bool isBin = !isBrep && replay::binHasSuffixCi(name, ".bin");
                if (isBrep || isBin)
                {
                    int fn = snprintf(lb->full, sizeof(lb->full), "%s/%s", dir, name);
                    if (fn > 0 && static_cast<u32>(fn) < sizeof(lb->full))
                    {
                        u8 kind = isBrep ? static_cast<u8>(kEntryBrep) : static_cast<u8>(kEntryBin);
                        u8 src = isBrep ? static_cast<u8>(kSrcBrawlOnline) : defaultBinSrc;
                        addScannedFile(lb->full, folderLabel, static_cast<u32>(lb->e.size), kind, src);
                    }
                }
            }
        } while (FAFsnext(&lb->e) == 0);
    }

    static void scanRoot(const char* root, u8 defaultBinSrc, ListBuf* lb)
    {
        scanDirFiles(root, "", defaultBinSrc, lb);
        // Collect the newest kMaxSubdirs 1-level subfolders (e.g. YYYY-MM) regardless of raw FAT order.
        int n = snprintf(lb->pat, sizeof(lb->pat), "%s/*", root);
        if (n <= 0 || static_cast<u32>(n) >= sizeof(lb->pat))
        {
            return;
        }
        int subCount = 0;
        if (FAFsfirst(lb->pat, 0x10, &lb->e) == 0)
        {
            do
            {
                if ((static_cast<u8>(lb->e._flag) & 0x10u) == 0u)
                {
                    continue;
                }
                bool hasLfn = lb->e.name[0] != '\0';
                const char* name = hasLfn ? lb->e.name : lb->e.shortname;
                u32 cap = hasLfn ? 255u : static_cast<u32>(sizeof(lb->e.shortname));
                if (terminatedWithin(name, cap) && replay::binIsScannableSubdir(name))
                {
                    if (subCount < kMaxSubdirs)
                    {
                        copyShortStr(lb->subdirs[subCount++], kSubdirCap, name);
                    }
                    else
                    {
                        int minIdx = 0;
                        for (int k = 1; k < kMaxSubdirs; k++)
                        {
                            if (strcmp(lb->subdirs[k], lb->subdirs[minIdx]) < 0)
                            {
                                minIdx = k;
                            }
                        }
                        if (strcmp(name, lb->subdirs[minIdx]) > 0)
                        {
                            copyShortStr(lb->subdirs[minIdx], kSubdirCap, name);
                        }
                    }
                }
            } while (FAFsnext(&lb->e) == 0);
        }
        // Sort subfolders descending so newest YYYY-MM appears first.
        for (int i = 0; i < subCount; i++)
        {
            for (int j = i + 1; j < subCount; j++)
            {
                if (strcmp(lb->subdirs[j], lb->subdirs[i]) > 0)
                {
                    char tmp[kSubdirCap];
                    memcpy(tmp, lb->subdirs[i], kSubdirCap);
                    memcpy(lb->subdirs[i], lb->subdirs[j], kSubdirCap);
                    memcpy(lb->subdirs[j], tmp, kSubdirCap);
                }
            }
        }
        for (int i = 0; i < subCount; i++)
        {
            char subPath[160];
            int sn = snprintf(subPath, sizeof(subPath), "%s/%s", root, lb->subdirs[i]);
            if (sn > 0 && static_cast<u32>(sn) < sizeof(subPath))
            {
                u8 binSrc = defaultBinSrc == kSrcSd ? static_cast<u8>(kSrcBrawlback) : defaultBinSrc;
                scanDirFiles(subPath, lb->subdirs[i], binSrc, lb);
            }
        }
    }

    static void rebuildVisibleList(int keepEntryIdx);

    static void scanSdReplays()
    {
        if (s_v == NULL)
        {
            return;
        }
        s_v->count = 0;
        s_v->row = 0;
        s_v->hydrateIdx = 0;
        s_v->scanned = true;
        ListBuf* lb = static_cast<ListBuf*>(game::allocCssNetwork(static_cast<u32>(sizeof(ListBuf)), true));
        if (lb == NULL)
        {
            return;
        }
        if (s_v->listMode)
        {
            scanRoot("/Project+/replays", kSrcBrawlOnline, lb);
        }
        // Scan build-specific folder first (handles stock /Project+/ and custom modpacks).
        else if (game::isRam(MOD_PATCH_DIR) && MOD_PATCH_DIR[0] == '/' && terminatedWithin(MOD_PATCH_DIR, 0x18u))
        {
            char base[40];
            copyShortStr(base, sizeof(base), MOD_PATCH_DIR);
            u32 bl = static_cast<u32>(strlen(base));
            while (bl > 1u && (base[bl - 1u] == '/' || base[bl - 1u] == '.'))
            {
                base[--bl] = '\0';
            }
            char modPath[64];
            if (snprintf(modPath, sizeof(modPath), "%s/replays", base) > 0)
            {
                scanRoot(modPath, kSrcBrawlback, lb);
            }
            if (snprintf(modPath, sizeof(modPath), "%s/rp", base) > 0)
            {
                scanRoot(modPath, kSrcSd, lb);
            }
        }
        if (!s_v->listMode)
        {
            scanRoot("/Project+/replays", kSrcBrawlback, lb);
            scanRoot("/replays", kSrcBrawlback, lb);
            scanRoot("/Project+/rp", kSrcSd, lb);
            scanRoot("/private/wii/app/RSBE/rp", kSrcWiiSd, lb);
        }

        // Sort entries newest-first by folder (descending), then filename (descending),
        // reusing heap ListBuf::swapTmp to keep scanSdReplays's PPC stack frame shallow.
        for (int i = 0; i < s_v->count; i++)
        {
            for (int j = i + 1; j < s_v->count; j++)
            {
                const ReplayEntry& a = s_v->entries[i];
                const ReplayEntry& b = s_v->entries[j];
                int cmp = strcmp(b.folder, a.folder);
                if (cmp == 0)
                {
                    cmp = strcmp(baseNameOf(b.path), baseNameOf(a.path));
                }
                if (cmp > 0)
                {
                    lb->swapTmp = s_v->entries[i];
                    s_v->entries[i] = s_v->entries[j];
                    s_v->entries[j] = lb->swapTmp;
                }
            }
        }
        free(lb);
        rebuildVisibleList(-1);
        TM_LOG("vault: scanned %d SD replay(s)\n", s_v->count);
    }

    static void* allocMenuResource(u32 bytes)
    {
        u32 need = (bytes + 31u) & ~31u;
        if (need == 0u)
        {
            return NULL;
        }
        static const u32 kMenuReserve = 128u * 1024u;
        game::HeapUsage u;
        u.largest = 0u;
        if (!game::heapUsage(Heaps::MenuResource, u)
            || u.largest < kMenuReserve + game::kPoolBlockHeader
            || u.largest - kMenuReserve - game::kPoolBlockHeader < need)
        {
            return NULL;
        }
        void* p = gfMemoryPool::alloc(gfHeapManager::getHeap(Heaps::MenuResource), need, 32);
        return game::isRam(p) ? p : NULL;
    }

    // Only scan the selected recording, never every entry in the Vault.
    // One decompressed FTRM and one bounded input buffer are live at a time.
    enum { kStockCompressedBytes = 65536u };

    static bool scanBrepStocks(FAHandle* fh, replay::SdBrepHandoff& ho, u8* raw, u32 capacity, u8* comp)
    {
        brep::StockScan scan = {};
        u32 off = ho.firstFrmsFileOff;
        while (off <= ho.fileSize && brep::kChunkHdrSize <= ho.fileSize - off)
        {
            u8 header[brep::kChunkHdrSize];
            brep::ChunkHeader ch;
            if (FAFseek(fh, static_cast<s32>(off), 0) != 0
                || FAFread(header, 1, sizeof(header), fh) != static_cast<int>(sizeof(header))
                || !brep::parseChunkHeader(header, sizeof(header), ch))
            {
                return false;
            }
            off += sizeof(header);
            if (ch.storedLen > ho.fileSize - off)
            {
                return false;
            }
            off += ch.storedLen;
            if (!brep::tagEquals(ch.tag, "FTRM"))
            {
                continue;
            }
            bool compressed = (ch.flags & brep::kChunkFlagDeflate) != 0u;
            u8* stored = compressed ? comp : raw;
            if ((ch.flags & ~brep::kChunkFlagDeflate) != 0u || ch.rawLen > capacity || ch.storedLen == 0u
                || ch.storedLen > (compressed ? static_cast<u32>(kStockCompressedBytes) : capacity)
                || FAFread(stored, 1, static_cast<int>(ch.storedLen), fh) != static_cast<int>(ch.storedLen)
                || replay::crc32Compute(stored, ch.storedLen) != ch.crc32)
            {
                return false;
            }
            u32 len = ch.storedLen;
            if (compressed && !brep::zlibInflate(comp, ch.storedLen, raw, capacity, &s_v->inflateWork, len))
            {
                return false;
            }
            if (len != ch.rawLen || !brep::appendStockChunk(scan, ho.stocks, ho.ports, ho.lastFrame, raw, len))
            {
                return false;
            }
            if (scan.nextFrame == ho.lastFrame + 1u)
            {
                return true;
            }
        }
        return false;
    }

    static void indexBrepStocks(replay::SdBrepHandoff& ho)
    {
        ho.stocks.count = 0;
        u32 capacity = brep::stockBufferSize(ho.ports);
        if (ho.takeoverAtLaunch == 0u || capacity == 0u || ho.lastFrame == 0u)
        {
            return;
        }
        FAHandle* fh = FAFopen(ho.path, "rb");
        if (fh == NULL)
        {
            return;
        }
        u8* raw = static_cast<u8*>(allocMenuResource(capacity));
        u8* comp = static_cast<u8*>(allocMenuResource(kStockCompressedBytes));
        if (raw == NULL || comp == NULL || !scanBrepStocks(fh, ho, raw, capacity, comp))
        {
            ho.stocks.count = 0;
            TM_LOG("vault: stock index unavailable, using live detection\n");
        }
        else
        {
            TM_LOG("vault: indexed %u KOs, %u frames\n", ho.stocks.count, ho.lastFrame + 1u);
        }
        if (comp != NULL) free(comp);
        if (raw != NULL) free(raw);
        FAFclose(fh);
    }

    static bool hydrateBrep(ReplayEntry& e)
    {
        FAHandle* fh = FAFopen(e.path, "rb");
        if (fh == NULL)
        {
            e.state = kStateInvalid;
            return false;
        }
        u8 hdrBuf[brep::kFileHdrSize + brep::kChunkHdrSize];
        int got = FAFread(hdrBuf, 1, static_cast<int>(sizeof(hdrBuf)), fh);
        brep::FileHeader fhdr;
        if (got < static_cast<int>(sizeof(hdrBuf))
            || !brep::parseFileHeader(hdrBuf, brep::kFileHdrSize, fhdr))
        {
            FAFclose(fh);
            e.state = kStateInvalid;
            return false;
        }
        // Read EOF trailer for match duration (lastFrame).
        if (e.fileSize >= brep::kFileHdrSize + brep::kTrailerSize)
        {
            u8 trBuf[brep::kTrailerSize];
            if (FAFseek(fh, static_cast<s32>(e.fileSize - brep::kTrailerSize), 0) == 0
                && FAFread(trBuf, 1, brep::kTrailerSize, fh) == static_cast<int>(brep::kTrailerSize))
            {
                brep::Trailer tr;
                if (brep::parseTrailer(trBuf, sizeof(trBuf), tr))
                {
                    e.frameCount = tr.lastFrame;
                }
            }
        }
        // Walk first few chunks to find INFO (usually right at hdrSize).
        u32 off = fhdr.hdrSize;
        bool ok = false;
        for (int tries = 0; tries < 4 && off <= e.fileSize && brep::kChunkHdrSize <= e.fileSize - off; tries++)
        {
            u8 chBuf[brep::kChunkHdrSize];
            if (FAFseek(fh, static_cast<s32>(off), 0) != 0
                || FAFread(chBuf, 1, brep::kChunkHdrSize, fh) != static_cast<int>(brep::kChunkHdrSize))
            {
                break;
            }
            brep::ChunkHeader ch;
            brep::parseChunkHeader(chBuf, sizeof(chBuf), ch);
            u32 payOff = off + brep::kChunkHdrSize;
            if (ch.storedLen > e.fileSize - payOff)
            {
                break;
            }
            if (brep::tagEquals(ch.tag, "INFO") && ch.storedLen > 0u && ch.storedLen <= kInfoMaxStored
                && ch.rawLen > 0u && ch.rawLen <= kInfoMaxRaw)
            {
                u8* comp = static_cast<u8*>(allocMenuResource(ch.storedLen));
                u8* raw = static_cast<u8*>(allocMenuResource(ch.rawLen));
                if (comp != NULL && raw != NULL
                    && FAFread(comp, 1, static_cast<int>(ch.storedLen), fh) == static_cast<int>(ch.storedLen)
                    && replay::crc32Compute(comp, ch.storedLen) == ch.crc32)
                {
                    u32 outLen = 0u;
                    bool infOk = false;
                    if ((ch.flags & brep::kChunkFlagDeflate) != 0u)
                    {
                        infOk = brep::zlibInflate(comp, ch.storedLen, raw, ch.rawLen, &s_v->inflateWork, outLen);
                    }
                    else if (ch.storedLen == ch.rawLen)
                    {
                        memcpy(raw, comp, ch.storedLen);
                        outLen = ch.storedLen;
                        infOk = true;
                    }
                    if (infOk)
                    {
                        brep::InfoMeta meta;
                        if (brep::parseInfoJson(reinterpret_cast<const char*>(raw), outLen, meta))
                        {
                            e.stageKind = meta.stageId;
                            e.isTeams = meta.isTeams;
                            e.localMin = 0u;
                            if (meta.hasStart != 0u)
                            {
                                s32 local = static_cast<s32>(meta.startUtcMin) + meta.utcOffsetMin;
                                e.localMin = local > 0 ? static_cast<u32>(local) : 0u;
                            }
                            e.playerCount = meta.playerCount;
                            e.activeMask = meta.activeMask;
                            for (int p = 0; p < 4; p++)
                            {
                                e.charKind[p] = meta.charKind[p];
                                copyShortStr(e.tag[p], sizeof(e.tag[p]), meta.tag[p]);
                            }
                            ok = true;
                        }
                    }
                }
                if (raw != NULL) free(raw);
                if (comp != NULL) free(comp);
                break;
            }
            off = payOff + ch.storedLen;
        }
        FAFclose(fh);
        e.state = ok ? kStateReady : kStateInvalid;
        return ok;
    }

    static bool hydrateBin(ReplayEntry& e)
    {
        FAHandle* fh = FAFopen(e.path, "rb");
        if (fh == NULL)
        {
            e.state = kStateInvalid;
            return false;
        }
        u8 hdrBuf[0x28];
        int got = FAFread(hdrBuf, 1, static_cast<int>(sizeof(hdrBuf)), fh);
        if (got < static_cast<int>(replay::kBinOuterHdrSize) + 4)
        {
            FAFclose(fh);
            e.state = kStateInvalid;
            return false;
        }
        if (replay::binIsNprMagic(hdrBuf, static_cast<u32>(got)))
        {
            FAFclose(fh);
            e.state = kStateInvalid;
            return false;
        }
        replay::BinHeaderInfo hdr;
        if (!replay::binParseOuterHeader(hdrBuf, e.fileSize, hdr))
        {
            FAFclose(fh);
            // Stock Wii Vault exports in /private/wii/app/RSBE/rp/ are Blowfish-encrypted.
            e.state = (e.source == kSrcWiiSd) ? kStateWiiEncrypted : kStateInvalid;
            return false;
        }
        u32 readLen = replay::kBinOuterHdrSize + hdr.compLen;
        u8* fileBuf = static_cast<u8*>(allocMenuResource(readLen));
        u8* decBuf = hdr.isLz11 != 0u
                         ? static_cast<u8*>(allocMenuResource(hdr.decompLen))
                         : NULL;
        bool ok = false;
        if (fileBuf != NULL && (hdr.isLz11 == 0u || decBuf != NULL)
            && FAFseek(fh, 0, 0) == 0
            && FAFread(fileBuf, 1, static_cast<int>(readLen), fh) == static_cast<int>(readLen)
            && replay::binVerifyOuterCrc(fileBuf, readLen, hdr))
        {
            const u8* dec = fileBuf + replay::kBinOuterHdrSize;
            u32 decLen = hdr.decompLen;
            bool decOk = true;
            if (hdr.isLz11 != 0u)
            {
                decOk = replay::binLz11Decompress(fileBuf + replay::kBinOuterHdrSize, hdr.compLen, decBuf,
                                                  hdr.decompLen, decLen)
                        && decLen == hdr.decompLen;
                dec = decBuf;
            }
            replay::BinMeta meta;
            if (decOk && replay::binParseDecompressedMeta(dec, decLen, meta))
            {
                e.stageKind = meta.stageKind;
                e.frameCount = meta.frameCount;
                e.playerCount = meta.playerCount;
                e.activeMask = meta.activeMask;
                for (int p = 0; p < 4; p++)
                {
                    e.charKind[p] = meta.charKind[p];
                    copyShortStr(e.tag[p], sizeof(e.tag[p]), meta.tag[p]);
                }
                ok = true;
            }
        }
        if (decBuf != NULL) free(decBuf);
        if (fileBuf != NULL) free(fileBuf);
        FAFclose(fh);
        e.state = ok ? kStateReady : kStateInvalid;
        return ok;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void rebuildVisibleList(int keepEntryIdx)
    {
        if (s_v == NULL)
        {
            return;
        }
        u8 ready[kMaxEntries];
        u32 frames[kMaxEntries];
        int n = s_v->count < kMaxEntries ? s_v->count : static_cast<int>(kMaxEntries);
        for (int i = 0; i < n; i++)
        {
            ready[i] = (s_v->entries[i].state == kStateReady) ? 1u : 0u;
            frames[i] = s_v->entries[i].frameCount;
        }
        s_v->row = game::replayFilterBrowserEntries(ready, frames, n, s_v->hideShortOn, keepEntryIdx, s_v->row,
                                                    s_v->visible, s_v->visCount, s_v->hiddenShortCount);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static void hydrateStep()
    {
        if (s_v == NULL || !s_v->drawerOpen || !s_v->scanned)
        {
            return;
        }
        bool updated = false;
        int curEntry = (s_v->visCount > 0 && s_v->row >= 0 && s_v->row < s_v->visCount)
                           ? static_cast<int>(s_v->visible[s_v->row])
                           : -1;
        for (int step = 0; step < 2 && s_v->hydrateIdx < s_v->count; step++)
        {
            ReplayEntry& e = s_v->entries[s_v->hydrateIdx++];
            if (e.state != kStateUnread)
            {
                continue;
            }
            if (e.kind == kEntryBrep)
            {
                hydrateBrep(e);
            }
            else
            {
                hydrateBin(e);
            }
            updated = true;
        }
        if (updated)
        {
            rebuildVisibleList(curEntry);
        }
    }

    // ---- Takeover setting load & SD persistence ----

    static void loadTakeoverSetting()
    {
        if (s_v == NULL) return;
        s_v->takeoverOn = true; // default On
        s_v->hideShortOn = true; // default On (<30s hidden)
        u8* block = services().settings();
        if (policy::settingsHeaderValid(block))
        {
            s_v->takeoverOn = (block[block::kReplayTakeoverOffset] != 0);
            s_v->hideShortOn = (block[block::kHideShortReplaysOffset] != 0);
        }
        else if (replay::bridgeVaultTakeoverPref(block) != 0u)
        {
            s_v->takeoverOn = (replay::bridgeVaultTakeoverPref(block) == 2u);
        }
        storage::DualSlotLoad res;
        s_v->settingsDriver.load(kSettingsSpec, res);
        s_v->cardSlot = (res.best >= 0) ? static_cast<u8>(res.best) : 1u;
        s_v->cardSeq = res.sequence;
        s_v->hasCard = false;
        s_v->cardReadOnly = res.newer;
        if (res.buf != NULL && res.best >= 0 && res.results[res.best] == storage::kOk && !res.newer
            && res.size <= storage::kSettingsFileCap)
        {
            const storage::SettingsHead* head =
                reinterpret_cast<const storage::SettingsHead*>(res.buf + sizeof(storage::FileHeader));
            if (head->layout != main::kSettingsVersion)
            {
                s_v->cardReadOnly = true;
            }
            else
            {
                memcpy(s_v->cardBuf, res.buf, res.size);
                s_v->cardSize = res.size;
                s_v->hasCard = true;
                if (!policy::settingsHeaderValid(block))
                {
                    u32 tableOff = sizeof(storage::FileHeader) + sizeof(storage::SettingsHead);
                    const storage::AreaEntry* areas =
                        reinterpret_cast<const storage::AreaEntry*>(s_v->cardBuf + tableOff);
                    u32 maxAreas = (s_v->cardSize > tableOff)
                                       ? (s_v->cardSize - tableOff) / static_cast<u32>(sizeof(storage::AreaEntry))
                                       : 0u;
                    u32 areaCnt = static_cast<u32>(head->areaCount) < maxAreas ? static_cast<u32>(head->areaCount)
                                                                               : maxAreas;
                    for (u32 i = 0u; i < areaCnt; i++)
                    {
                        if (areas[i].id == storage::kAreaControls && areas[i].offset < s_v->cardSize)
                        {
                            if (replay::bridgeVaultTakeoverPref(block) == 0u
                                && areas[i].used > kControlsTakeoverField
                                && kControlsTakeoverField < s_v->cardSize - areas[i].offset)
                            {
                                s_v->takeoverOn = (s_v->cardBuf[areas[i].offset + kControlsTakeoverField] != 0u);
                            }
                            if (areas[i].used > kControlsHideShortField
                                && kControlsHideShortField < s_v->cardSize - areas[i].offset)
                            {
                                s_v->hideShortOn = (s_v->cardBuf[areas[i].offset + kControlsHideShortField] != 0u);
                            }
                            break;
                        }
                    }
                }
            }
        }
        storage::freeReadBuffer(res.buf, storage::kOk, 0);
        replay::bridgeSetVaultTakeoverPref(block, s_v->takeoverOn);
    }

    static void completeSettingsWrite()
    {
        if (s_v == NULL || s_v->settingsDriver.result() != storage::kOk)
        {
            return;
        }
        s_v->cardSlot = s_v->settingsDriver.slot();
        s_v->cardSeq = s_v->settingsDriver.sequence();
        s_v->cardSize = s_v->settingsDriver.size();
        s_v->hasCard = true;
        storage::State* st = storage::blockState(services().settings());
        if (st != NULL && st->magic == storage::kStateMagic)
        {
            st->slot = s_v->cardSlot;
            st->sequence = s_v->cardSeq;
            st->force = 1;
        }
    }

    static bool buildFreshControlsCard(u8* block, u8 takeoverVal)
    {
        const u32 hdrBytes = static_cast<u32>(sizeof(storage::FileHeader))
                             + static_cast<u32>(sizeof(storage::SettingsHead))
                             + static_cast<u32>(sizeof(storage::AreaEntry));
        const u32 bodyBytes = (static_cast<u32>(sizeof(main::ControlSettings)) + 3u) & ~3u;
        const u32 totalBytes = hdrBytes + bodyBytes;
        if (totalBytes > storage::kSettingsFileCap)
        {
            return false;
        }
        memset(s_v->cardBuf, 0, totalBytes);
        storage::FileHeader* fh = reinterpret_cast<storage::FileHeader*>(s_v->cardBuf);
        fh->magic = storage::kSettingsMagic;
        fh->format = storage::kSettingsFormat;
        fh->headerSize = static_cast<u16>(sizeof(storage::FileHeader));
        fh->size = totalBytes;
        storage::SettingsHead* sh =
            reinterpret_cast<storage::SettingsHead*>(s_v->cardBuf + sizeof(storage::FileHeader));
        sh->layout = main::kSettingsVersion;
        sh->areaCount = 1u;
        storage::AreaEntry* ae = reinterpret_cast<storage::AreaEntry*>(s_v->cardBuf + sizeof(storage::FileHeader)
                                                                       + sizeof(storage::SettingsHead));
        ae->id = storage::kAreaControls;
        ae->generation = 1u;
        ae->used = static_cast<u16>(sizeof(main::ControlSettings));
        ae->offset = hdrBytes;
        main::ControlSettings ctrl;
        if (policy::settingsHeaderValid(block))
        {
            memcpy(&ctrl, block + offsetof(main::Settings, controls), sizeof(ctrl));
        }
        else
        {
            memset(&ctrl, 0, sizeof(ctrl));
            ctrl.drillSuccessSound = game::kDrillSfxSuccessConfirm;
            ctrl.drillMissSound = game::kDrillSfxMissBeep;
            ctrl.hideShortReplays = s_v->hideShortOn ? 1u : 0u;
        }
        ctrl.replayTakeover = takeoverVal;
        memcpy(s_v->cardBuf + hdrBytes, &ctrl, sizeof(ctrl));
        s_v->cardSize = totalBytes;
        return true;
    }

    static void toggleTakeover()
    {
        if (s_v == NULL) return;
        s_v->takeoverOn = !s_v->takeoverOn;
        sound(game::kSoundConfirm);
        u8 val = s_v->takeoverOn ? 1u : 0u;
        u8* block = services().settings();
        replay::bridgeSetVaultTakeoverPref(block, s_v->takeoverOn);
        if (policy::settingsHeaderValid(block))
        {
            block[block::kReplayTakeoverOffset] = val;
        }
        if (s_v->settingsDriver.finish(s_v->cardBuf))
        {
            completeSettingsWrite();
        }
        if (!s_v->cardReadOnly && storage::writable() == storage::kOk)
        {
            bool readyToWrite = false;
            if (!s_v->hasCard)
            {
                readyToWrite = buildFreshControlsCard(block, val);
            }
            else
            {
                const storage::SettingsHead* head =
                    reinterpret_cast<const storage::SettingsHead*>(s_v->cardBuf + sizeof(storage::FileHeader));
                u32 tableOff = sizeof(storage::FileHeader) + sizeof(storage::SettingsHead);
                const storage::AreaEntry* areas =
                    reinterpret_cast<const storage::AreaEntry*>(s_v->cardBuf + tableOff);
                u32 maxAreas = (s_v->cardSize > tableOff)
                                   ? (s_v->cardSize - tableOff) / static_cast<u32>(sizeof(storage::AreaEntry))
                                   : 0u;
                u32 areaCnt =
                    static_cast<u32>(head->areaCount) < maxAreas ? static_cast<u32>(head->areaCount) : maxAreas;
                for (u32 i = 0u; i < areaCnt; i++)
                {
                    if (areas[i].id == storage::kAreaControls && areas[i].used > kControlsTakeoverField
                        && areas[i].offset < s_v->cardSize
                        && kControlsTakeoverField < s_v->cardSize - areas[i].offset)
                    {
                        s_v->cardBuf[areas[i].offset + kControlsTakeoverField] = val;
                        readyToWrite = true;
                        break;
                    }
                }
            }
            if (readyToWrite)
            {
                u32 nextSeq = storage::nextSequence(s_v->cardSeq);
                storage::FileHeader* fh = reinterpret_cast<storage::FileHeader*>(s_v->cardBuf);
                fh->sequence = nextSeq;
                fh->checksum = storage::checksum(s_v->cardBuf + storage::kChecksumFrom,
                                                 s_v->cardSize - storage::kChecksumFrom);
                u8 nextSlot = static_cast<u8>(s_v->cardSlot ^ 1u);
                u8* wbuf = storage::allocWriteBuffer(s_v->cardSize);
                if (wbuf != NULL)
                {
                    memcpy(wbuf, s_v->cardBuf, s_v->cardSize);
                    s_v->settingsDriver.beginWrite(kSettingsSpec.names[nextSlot], nextSlot, nextSeq, wbuf,
                                                   s_v->cardSize, true);
                }
            }
        }
        TM_LOG("vault: Replay Takeover -> %s\n", s_v->takeoverOn ? "ON" : "OFF");
    }

    // ---- Takeover controls (save-file name tag picker) ----

    static const char kCtrlTagFile[] = "takeover-controls.bin";

    static const u8* saveTags()
    {
        u32 gg = *reinterpret_cast<const u32*>(addrs::dol::kGameGlobalPtr);
        if (!game::isRam(reinterpret_cast<const void*>(gg)))
        {
            return NULL;
        }
        u32 data = *reinterpret_cast<const u32*>(gg + 0x28u);
        if (!game::isRam(reinterpret_cast<const void*>(data)))
        {
            return NULL;
        }
        return reinterpret_cast<const u8*>(data + game::tags::kRecordsOff);
    }

    static void loadCtrlTag()
    {
        memset(s_v->ctrlTag, 0, sizeof(s_v->ctrlTag));
        char path[storage::kPathMax];
        if (!storage::makePath(path, kCtrlTagFile, false))
        {
            return;
        }
        FAHandle* fh = FAFopen(path, "rb");
        if (fh == NULL)
        {
            return;
        }
        u8 b[game::tags::kTagFileBytes];
        int got = FAFread(b, 1, sizeof(b), fh);
        FAFclose(fh);
        if (!game::tags::decodeTagFile(b, got, s_v->ctrlTag))
        {
            memset(s_v->ctrlTag, 0, sizeof(s_v->ctrlTag));
        }
    }

    static void saveCtrlTag()
    {
        char path[storage::kPathMax];
        if (!storage::makePath(path, kCtrlTagFile, false) || storage::writable() != storage::kOk)
        {
            TM_LOG("vault: Controls not saved (no card or locked)\n");
            return;
        }
        u8 b[game::tags::kTagFileBytes];
        game::tags::encodeTagFile(s_v->ctrlTag, b);
        FAHandle* fh = FAFopen(path, "wb");
        if (fh == NULL)
        {
            TM_LOG("vault: Controls not saved (%s)\n", path);
            return;
        }
        FAFwrite(b, 1, sizeof(b), fh);
        FAFclose(fh);
    }

    static void tagText(const u16* name, char* out)
    {
        int k = 0;
        for (; k < game::tags::kNameChars && name[k] != 0u; k++)
        {
            u16 c = name[k];
            if (c >= 0xFF01u && c <= 0xFF5Eu)
            {
                c = static_cast<u16>(c - 0xFEE0u);
            }
            out[k] = (c >= 0x20u && c < 0x7Fu && c != '%') ? static_cast<char>(c) : '?';
        }
        out[k] = '\0';
    }

    static int ctrlRow()
    {
        int slot = game::tags::find(saveTags(), s_v->ctrlTag);
        for (int i = 2; i < s_v->pickCount; i++)
        {
            if (s_v->pickSlots[i - 2] == slot)
            {
                return i;
            }
        }
        return 1;
    }

    static const char* ctrlLabel(char* buf)
    {
        if (game::tags::find(saveTags(), s_v->ctrlTag) < 0)
        {
            return "Replay's";
        }
        tagText(s_v->ctrlTag, buf);
        return buf;
    }

    static void resetListAnim()
    {
        s_v->anim.hasCursor = 0;
        s_v->anim.hasScroll = 0;
        s_v->slideTick = 0u;
    }

    static void openPicker()
    {
        s_v->pickCount = 2 + game::tags::list(saveTags(), s_v->pickSlots, game::tags::kSlots);
        s_v->pickRow = ctrlRow();
        s_v->picking = true;
        resetListAnim();
        setNotice(NULL, false);
        sound(game::kSoundOpen);
    }

    static void leaveVault(u8* work);

    static void pickControls(u8* work)
    {
        if (s_v->pickRow == 0)
        {
            TM_LOG("vault: Controls: Edit Name Tags -> Training CSS\n");
            s_v->picking = false;
            s_v->drawerOpen = false;
            sound(game::kSoundConfirm);
            if (work != NULL)
            {
                leaveVault(work);
            }
            return;
        }
        if (s_v->pickRow == 1)
        {
            memset(s_v->ctrlTag, 0, sizeof(s_v->ctrlTag));
        }
        else
        {
            game::tags::nameOf(game::tags::record(saveTags(), s_v->pickSlots[s_v->pickRow - 2]), s_v->ctrlTag);
        }
        char name[game::tags::kNameChars + 1];
        TM_LOG("vault: Controls -> %s\n", ctrlLabel(name));
        saveCtrlTag();
        s_v->picking = false;
        resetListAnim();
        sound(game::kSoundConfirm);
    }

    // ---- Zero-patch launch into muReplayTask's native fn_0C38 preload/exit ----

    static void triggerNativeReplayLaunch(u8* work)
    {
        void* snd = *reinterpret_cast<void* const*>(addrs::dol::kSndSystemPtr);
        if (game::isRam(snd))
        {
            typedef void (*FadeFn)(void*, int);
            typedef void (*StopFn)(void*);
            reinterpret_cast<FadeFn>(addrs::dol::kSndFadeOutBgm)(snd, 30);
            reinterpret_cast<StopFn>(addrs::dol::kSndStopAll)(snd);
        }
        *reinterpret_cast<s32*>(work + kWorkIsExitingOff) = 1;
        *reinterpret_cast<s32*>(work + kWorkExitCodeOff) = 0;
        *reinterpret_cast<s32*>(work + kWorkExitDelayOff) = 32;
        *(work + kWorkPreloadOff) = 0u;
        s_v->drawerOpen = false;
        s_v->launching = true;
    }

    static bool launchBinReplay(const ReplayEntry& e, u8* work)
    {
        if (!game::isRam(g_GameGlobal) || !game::isRam(g_GameGlobal->m_modeMelee))
        {
            return false;
        }
        FAHandle* fh = FAFopen(e.path, "rb");
        if (fh == NULL)
        {
            setNotice("Could not open replay file.", true);
            return false;
        }
        u8 hdrBuf[0x28];
        replay::BinHeaderInfo hdr;
        if (FAFread(hdrBuf, 1, static_cast<int>(sizeof(hdrBuf)), fh) < static_cast<int>(replay::kBinOuterHdrSize) + 4
            || !replay::binParseOuterHeader(hdrBuf, e.fileSize, hdr))
        {
            FAFclose(fh);
            setNotice(e.source == kSrcWiiSd ? "Play stock Wii SD files on the native SD tab."
                                            : "Invalid or unsupported .bin replay.",
                      true);
            return false;
        }
        u32 readLen = replay::kBinOuterHdrSize + hdr.compLen;
        u8* fileBuf = static_cast<u8*>(allocMenuResource(readLen));
        u8* decBuf = hdr.isLz11 != 0u
                         ? static_cast<u8*>(allocMenuResource(hdr.decompLen))
                         : NULL;
        bool ok = false;
        if (fileBuf != NULL && (hdr.isLz11 == 0u || decBuf != NULL)
            && FAFseek(fh, 0, 0) == 0
            && FAFread(fileBuf, 1, static_cast<int>(readLen), fh) == static_cast<int>(readLen)
            && replay::binVerifyOuterCrc(fileBuf, readLen, hdr))
        {
            const u8* dec = fileBuf + replay::kBinOuterHdrSize;
            u32 decLen = hdr.decompLen;
            bool decOk = true;
            if (hdr.isLz11 != 0u)
            {
                decOk = replay::binLz11Decompress(fileBuf + replay::kBinOuterHdrSize, hdr.compLen, decBuf,
                                                  hdr.decompLen, decLen)
                        && decLen == hdr.decompLen;
                dec = decBuf;
            }
            if (decOk && decLen > replay::kBinWrapperLen + 4u
                && dec[replay::kBinWrapperLen + 0u] == 'P' && dec[replay::kBinWrapperLen + 1u] == 'R'
                && dec[replay::kBinWrapperLen + 2u] == '0' && dec[replay::kBinWrapperLen + 3u] == '5')
            {
                typedef void* (*GetSwitchFn)();
                typedef void (*LoadBufFn)(void*, const void*, u32);
                typedef const void* (*GetPtrFn)(void*);
                void* sw = reinterpret_cast<GetSwitchFn>(addrs::dol::kIpSwitchGetInstance)();
                if (game::isRam(sw))
                {
                    void* keyRec = *reinterpret_cast<void* const*>(reinterpret_cast<const u8*>(sw) + 0x18u);
                    if (game::isRam(keyRec))
                    {
                        reinterpret_cast<LoadBufFn>(addrs::dol::kKeyRecLoadBuffer)(
                            keyRec, dec + replay::kBinWrapperLen, decLen - replay::kBinWrapperLen);
                        const void* mmSrc = reinterpret_cast<GetPtrFn>(addrs::dol::kKeyRecGetModeMelee)(keyRec);
                        if (game::isRam(mmSrc))
                        {
                            memcpy(g_GameGlobal->m_modeMelee, mmSrc, 0x320u);
                            // Also runs Replays.asm hook at 0x8004B1D4 (writes 'R' to 0x8053F003).
                            const void* stgSrc =
                                reinterpret_cast<GetPtrFn>(addrs::dol::kKeyRecGetStageEdit)(keyRec);
                            if (game::isRam(stgSrc) && game::isRam(g_GameGlobal->m_stageEditData))
                            {
                                memcpy(g_GameGlobal->m_stageEditData, stgSrc, 0x470u);
                            }
                            *(reinterpret_cast<u8*>(sw) + 0x24u) |= 0x80u;
                            ok = true;
                        }
                    }
                }
            }
        }
        if (decBuf != NULL) free(decBuf);
        if (fileBuf != NULL) free(fileBuf);
        FAFclose(fh);
        if (!ok)
        {
            setNotice("Could not load .bin replay.", true);
            return false;
        }
        // Run P+ StageFiles ASL lookup (mirrors sora_menu_replay sec[7]).
        if (game::code_probe::readWord(addrs::pplus::kStageFilesFn) != 0u)
        {
            u16 stgKind = *reinterpret_cast<const u16*>(reinterpret_cast<const u8*>(g_GameGlobal->m_modeMelee) + 0x1Au);
            *reinterpret_cast<s16*>(addrs::pplus::kStageFilesAltReset) = -1;
            typedef void (*StageFilesFn)(u32);
            reinterpret_cast<StageFilesFn>(addrs::pplus::kStageFilesFn)(stgKind);
        }
        replay::bridgeClearSdBrep(services().settings());
        triggerNativeReplayLaunch(work);
        TM_LOG("vault: launched SD .bin %s\n", baseNameOf(e.path));
        return true;
    }

    static bool launchBrepReplay(ReplayEntry& e, u8* work)
    {
        if (!game::isRam(g_GameGlobal) || !game::isRam(g_GameGlobal->m_modeMelee)
            || !game::isRam(g_GameGlobal->m_selCharData) || !game::isRam(g_GameGlobal->m_setRule)
            || !game::isRam(g_GameGlobal->m_selStageData) || !game::isRam(g_GameGlobal->m_record))
        {
            return false;
        }
        FAHandle* fh = FAFopen(e.path, "rb");
        if (fh == NULL)
        {
            setNotice("Could not open .brep file.", true);
            return false;
        }
        u8 fhdrBuf[brep::kFileHdrSize];
        brep::FileHeader fhdr;
        if (FAFread(fhdrBuf, 1, sizeof(fhdrBuf), fh) != static_cast<int>(sizeof(fhdrBuf))
            || !brep::parseFileHeader(fhdrBuf, sizeof(fhdrBuf), fhdr))
        {
            FAFclose(fh);
            setNotice("Invalid .brep header.", true);
            return false;
        }
        u32 lastFrame = e.frameCount;
        if (e.fileSize >= brep::kFileHdrSize + brep::kTrailerSize)
        {
            u8 trBuf[brep::kTrailerSize];
            if (FAFseek(fh, static_cast<s32>(e.fileSize - brep::kTrailerSize), 0) == 0
                && FAFread(trBuf, 1, brep::kTrailerSize, fh) == static_cast<int>(brep::kTrailerSize))
            {
                brep::Trailer tr;
                if (brep::parseTrailer(trBuf, sizeof(trBuf), tr))
                {
                    lastFrame = tr.lastFrame;
                }
            }
        }
        // Locate SETP and first FRMS chunks.
        u32 off = fhdr.hdrSize;
        u32 setpOff = 0u, setpStored = 0u, setpRaw = 0u, setpFlags = 0u, setpCrc = 0u;
        u32 firstFrmsOff = 0u;
        while (off <= e.fileSize && brep::kChunkHdrSize <= e.fileSize - off)
        {
            u8 chBuf[brep::kChunkHdrSize];
            if (FAFseek(fh, static_cast<s32>(off), 0) != 0
                || FAFread(chBuf, 1, brep::kChunkHdrSize, fh) != static_cast<int>(brep::kChunkHdrSize))
            {
                break;
            }
            if (chBuf[0] == 'B' && chBuf[1] == 'R' && chBuf[2] == 'P' && chBuf[3] == 'T')
            {
                break;
            }
            brep::ChunkHeader ch;
            brep::parseChunkHeader(chBuf, sizeof(chBuf), ch);
            u32 payOff = off + brep::kChunkHdrSize;
            if (ch.storedLen > e.fileSize - payOff)
            {
                break;
            }
            if (setpOff == 0u && brep::tagEquals(ch.tag, "SETP"))
            {
                setpOff = payOff;
                setpStored = ch.storedLen;
                setpRaw = ch.rawLen;
                setpFlags = ch.flags;
                setpCrc = ch.crc32;
            }
            else if (firstFrmsOff == 0u && brep::tagEquals(ch.tag, "FRMS"))
            {
                firstFrmsOff = off;
                break;
            }
            off = payOff + ch.storedLen;
        }
        if (setpOff == 0u || firstFrmsOff == 0u || setpStored == 0u || setpStored > kSetpMaxStored
            || setpRaw == 0u || setpRaw > kSetpMaxRaw)
        {
            FAFclose(fh);
            setNotice("Incomplete .brep replay.", true);
            return false;
        }
        u8* comp = static_cast<u8*>(allocMenuResource(setpStored));
        u8* raw = static_cast<u8*>(allocMenuResource(setpRaw));
        bool setpOk = false;
        if (comp != NULL && raw != NULL
            && FAFseek(fh, static_cast<s32>(setpOff), 0) == 0
            && FAFread(comp, 1, static_cast<int>(setpStored), fh) == static_cast<int>(setpStored)
            && replay::crc32Compute(comp, setpStored) == setpCrc)
        {
            u32 outLen = 0u;
            bool infOk = (setpFlags & brep::kChunkFlagDeflate) != 0u
                             ? brep::zlibInflate(comp, setpStored, raw, setpRaw, &s_v->inflateWork, outLen)
                             : (setpStored == setpRaw ? (memcpy(raw, comp, setpStored), outLen = setpStored, true)
                                                      : false);
            if (infOk)
            {
                setpOk = brep::parseSetpJson(reinterpret_cast<const char*>(raw), outLen, s_v->setpWork);
            }
        }
        if (raw != NULL) free(raw);
        if (comp != NULL) free(comp);
        FAFclose(fh);
        if (!setpOk)
        {
            setNotice("Could not parse .brep setup.", true);
            return false;
        }

        // Up-front same-build check against live Code Menu (81 lines in P+ 3.2.1).
        brep::SetpData& setp = s_v->setpWork;
        u32 liveCmCount = 0u;
        if (game::codeMenuLoaded())
        {
            const u32* slotColorPtrs = reinterpret_cast<const u32*>(addrs::pplus::kCodeMenuSlotColourLines);
            liveCmCount = brep::scanCodeMenuLines(
                reinterpret_cast<const u8*>(addrs::pplus::kCodeMenuBase), addrs::pplus::kCodeMenuBase,
                kCodeMenuRegionSize, slotColorPtrs, s_v->cmLines, brep::kMaxCodeMenuLines);
        }
        brep::SetupKeyInfo skInfo;
        if (!brep::simVersionSupported(setp.sim)
            || !brep::parseSetupKey(setp.setupKey, setp.setupKeyLen, liveCmCount, skInfo))
        {
            e.state = kStateBadVersion;
            setNotice("Different P+ version.", true);
            return false;
        }
        brep::fillMissingSetupFromKey(skInfo, setp);
        if (setp.stageKind == 0u || setp.stageKind >= 0x80u)
        {
            setNotice("Unsupported .brep stage.", true);
            return false;
        }
        const bool isSpecial = (skInfo.extraTailBytes >= 84u);
        u32 sceneBase = game::code_probe::moduleTextBase(addrs::rel::kModSoraScene, 0u);
        u32 setupOff = (isSpecial ? addrs::rel::kSqSpMeleeSetup : addrs::rel::kSqVsMeleeSetup)
                       - addrs::rel::kSoraSceneText;
        u32 setupAddr = (sceneBase != 0u && sceneBase <= 0xFFFFFFFFu - setupOff) ? (sceneBase + setupOff) : 0u;
        if (!game::code_probe::inMem1Code(setupAddr, 4u))
        {
            setNotice("Different P+ version.", true);
            return false;
        }

        // Ensure the resident bridge is available before allocating handoff or mutating globals.
        replay::ExternalReplayBridge* br = replay::bridgeIn(services().settings());
        if (br == NULL)
        {
            setNotice("Replay bridge unavailable.", true);
            return false;
        }
        // Allocate persistent handoff in Heaps::Network enforcing 0x110000 costume reserve.
        replay::SdBrepHandoff* ho = static_cast<replay::SdBrepHandoff*>(
            game::allocNetworkReserve(static_cast<u32>(sizeof(replay::SdBrepHandoff)), game::kCostumeReserve, true));
        if (ho == NULL)
        {
            game::logHeap(Heaps::Network);
            setNotice("Not enough memory for replay.", true);
            return false;
        }
        ho->magic = replay::kSdBrepMagic;
        copyShortStr(ho->path, sizeof(ho->path), e.path);
        ho->seed = setp.seed;
        ho->matchIndex = setp.matchIndex;
        brep::matchSeeds(setp.seed, setp.matchIndex, ho->matchSeeds);
        ho->startFrame = setp.startFrame;
        ho->lastFrame = lastFrame;
        ho->setpFileOff = setpOff;
        ho->setpStoredLen = setpStored;
        ho->setpRawLen = setpRaw;
        ho->setpFlags = setpFlags;
        ho->firstFrmsFileOff = firstFrmsOff;
        ho->fileSize = e.fileSize;
        ho->aslButtons = setp.aslButtons;
        ho->stageKind = setp.stageKind;
        for (int i = 0; i < 4; i++) ho->holds[i] = setp.holds[i];
        ho->setupKeyLen = setp.setupKeyLen;
        ho->cmOff = skInfo.cmOff;
        ho->simVersion = static_cast<u8>(setp.sim);
        ho->ports = setp.ports;
        ho->isTeams = skInfo.isTeams;
        ho->isSpecial = (skInfo.extraTailBytes >= 84u) ? 1u : 0u;
        ho->hazardsOff = skInfo.hazardsOff;
        ho->restoreActive = skInfo.hasRestoreTail;
        ho->hasSync = setp.hasSync;
        ho->hasStartPos = setp.hasStartPos;
        ho->syncTaskOrder = setp.syncTaskOrder;
        ho->takeoverAtLaunch = s_v->takeoverOn ? 1u : 0u;
        indexBrepStocks(*ho);
        {
            const u8* rec = game::tags::record(saveTags(), game::tags::find(saveTags(), s_v->ctrlTag));
            if (rec != NULL)
            {
                u8 pv[brep::kPortValuesBytes];
                memset(pv, 0, sizeof(pv));
                pv[0] = 1u;
                memcpy(pv + 0x0Cu, rec + game::tags::kLayoutOff, game::tags::kLayoutBytes);
                brep::sanitizePortLayout(pv, reinterpret_cast<const u8*>(addrs::dol::kDefaultPadLayout),
                                         ho->takeoverLayout);
                ho->hasTakeoverLayout = 1u;
            }
        }
        memcpy(ho->init, setp.init, 32u);
        memcpy(ho->syncGameFrame, setp.syncGameFrame, 24u);
        ho->syncApp = setp.syncApp;
        for (int i = 0; i < 3; i++) ho->syncRng[i] = setp.syncRng[i];
        ho->syncSerial = setp.syncSerial;
        for (int i = 0; i < 4; i++) ho->syncStartPos[i] = setp.syncStartPos[i];
        memcpy(ho->setupKey, setp.setupKey, setp.setupKeyLen);
        ho->cdFrom = setp.cdFrom;
        ho->cdCount = setp.cdCount;
        if (setp.cdCount > 0u)
        {
            TM_STATIC_ASSERT(brep::kMaxCdFrames == replay::kSdBrepMaxCdFrames, tm_brep_cd_frames_match);
            memcpy(ho->cdButtons, setp.cdButtons, static_cast<u32>(setp.cdCount) * 4u * sizeof(u16));
        }

        // Save viewer's pre-launch Brawl globals for clean restore on scMelee exit.
        u8* selChar = reinterpret_cast<u8*>(g_GameGlobal->m_selCharData);
        u8* rule = reinterpret_cast<u8*>(g_GameGlobal->m_setRule);
        u8* selStage = reinterpret_cast<u8*>(g_GameGlobal->m_selStageData);
        u8* globRec = reinterpret_cast<u8*>(g_GameGlobal->m_record);
        memcpy(ho->savedSelChar, selChar + 0xB8u, replay::kSdBrepSelCharBytes);
        ho->savedSelTeams = selChar[0x33u];
        memcpy(ho->savedRule, rule, 16u);
        memcpy(ho->savedRuleSpecial, rule + 0x18u, 8u);
        memcpy(ho->savedMenuRec, globRec + 0x810u, 16u);
        ho->savedHazardByte = selStage[0x25u];
        ho->savedAspectByte = globRec[0x838u];
        ho->savedAspectWide = (ho->savedAspectByte & 0xC0u) != 0u ? 1u : 0u;
        u32 aslAddr = game::code_probe::resolveAslButtons();
        ho->savedAslAddr = aslAddr;
        ho->savedAslButtons = aslAddr != 0u ? *reinterpret_cast<const volatile u16*>(aslAddr) : 0u;
        for (int i = 0; i < 4; i++)
        {
            ho->savedAltCostumes[i] = *reinterpret_cast<const volatile u32*>(addrs::pplus::kAltCostumeWords + i * 0x5Cu);
        }
        ho->savedCodeMenuCount = liveCmCount <= replay::kSdBrepCodeMenuMax ? liveCmCount : replay::kSdBrepCodeMenuMax;
        for (u32 i = 0u; i < ho->savedCodeMenuCount; i++)
        {
            ho->savedCodeMenuAddr[i] = s_v->cmLines[i].addr;
            ho->savedCodeMenuVal[i] = s_v->cmLines[i].value;
        }
        ho->savedValid = 1u;

        // Populate gmSelCharData, alt costumes, pad layouts, ASL, rules, hazards, 16:9, Code Menu.
        const u8* defLayout = reinterpret_cast<const u8*>(addrs::dol::kDefaultPadLayout);
        for (int i = 0; i < 4; i++)
        {
            u8* p = selChar + 0xB8u + static_cast<u32>(i) * 0x5Cu;
            memset(p, 0, 0x5Cu);
            p[0x00] = 0x3Eu;
            p[0x01] = 0x03u;
            p[0x18] = 0x78u;
            p[0x1F] = 0x08u;
            p[0x25] = 0x96u;
            u32 altWord = 0u;
            const brep::SetpPlayer& sp = setp.players[i];
            if (sp.present != 0u)
            {
                bool isWii = (sp.hasPortValues != 0u && (sp.portValues[0x3Bu] & 1u) != 0u);
                u8 padIdx = static_cast<u8>(isWii ? (i + 4) : i);
                ho->portPad[i] = padIdx;
                if (sp.hasPortValues == 1u)
                {
                    brep::sanitizePortLayout(sp.portValues, defLayout, ho->padLayouts[i]);
                }
                else if (sp.hasPortValues == 2u)
                {
                    brep::sanitizeGcLayoutOnly(sp.portValues + 0x0Cu, defLayout, ho->padLayouts[i]);
                }
                else
                {
                    memcpy(ho->padLayouts[i], defLayout, replay::kSdBrepLayoutSize);
                }
                p[0x00] = sp.charKind;
                p[0x01] = 0x00u;
                p[0x05] = sp.costume;
                p[0x07] = padIdx;
                p[0x0B] = (skInfo.isTeams != 0u && sp.team < 4u) ? sp.team : 0u;
                if (sp.altFlags == 0x40u) altWord = 1u;
                else if (sp.altFlags == 0x80u) altWord = 2u;
            }
            else
            {
                ho->portPad[i] = 0xFFu;
                memcpy(ho->padLayouts[i], defLayout, replay::kSdBrepLayoutSize);
                p[0x00] = 0x28u;
                p[0x01] = 0x03u;
            }
            *reinterpret_cast<volatile u32*>(addrs::pplus::kAltCostumeWords + i * 0x5Cu) = altWord;
        }
        selChar[0x33u] = skInfo.isTeams != 0u ? 1u : 0u;
        if (aslAddr != 0u)
        {
            *reinterpret_cast<volatile u16*>(aslAddr) = setp.aslButtons;
        }
        memcpy(rule, setp.setupKey + skInfo.ruleOff, 16u);
        memset(rule + 0x18u, 0, 8u);
        // Match Brawl Online's gmMenuRecord item settings so sqVsMeleeSetup and
        // itManager do not preload Pokemon/Assist Trophies during items-off matches.
        static const u8 kPplusItemSwitch[8] = {0x00u, 0x06u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u};
        bool anyItemBits = false;
        for (u32 b = 0u; b < 8u; b++)
        {
            if (setp.setupKey[skInfo.itemOff + b] != 0u)
            {
                anyItemBits = true;
                break;
            }
        }
        globRec[0x810u] = anyItemBits ? 2u : 0u;
        memcpy(globRec + 0x818u, kPplusItemSwitch, sizeof(kPplusItemSwitch));
        selStage[0x25u] = skInfo.hazardsOff != 0u ? 1u : 0u;

        // Apply 16:9 screen aspect matching Brawl Online playback.
        globRec[0x838u] = static_cast<u8>((globRec[0x838u] & ~0xC0u) | 0xC0u);
        typedef void* (*ScreenMgrFn)();
        typedef void (*SetAspectFn)(void*, int);
        void* sm = reinterpret_cast<ScreenMgrFn>(addrs::dol::kScreenMgrGetInstance)();
        if (game::isRam(sm))
        {
            reinterpret_cast<SetAspectFn>(addrs::dol::kScreenMgrSetAspect)(sm, 0);
        }

        // Apply recorded & compared Code Menu values; force Autosave Replays = 0.
        for (u32 i = 0u; i < ho->savedCodeMenuCount; i++)
        {
            u32 recVal = brep::readBe32(setp.setupKey + skInfo.cmOff + i * 4u);
            u32* dstVal = reinterpret_cast<u32*>(s_v->cmLines[i].addr + 8u);
            if (s_v->cmLines[i].isAutosave != 0u)
            {
                *dstVal = 0u;
            }
            else if (s_v->cmLines[i].cls == brep::kCodeMenuClassCompared)
            {
                *dstVal = recVal;
            }
            else if (s_v->cmLines[i].cls == brep::kCodeMenuClassRecorded && recVal <= 12u)
            {
                *dstVal = recVal;
            }
        }

        // Invoke Brawl's sqVsMelee / sqSpMelee setup helper via relocated sora_scene.rel base,
        // then patch exact SETP.init & setup_key fields.
        typedef void (*VsSetupFn)(void*, int);
        VsSetupFn setupFn = reinterpret_cast<VsSetupFn>(setupAddr);
        setupFn(NULL, static_cast<int>(setp.stageKind));

        u8* mm = reinterpret_cast<u8*>(g_GameGlobal->m_modeMelee);
        mm[0x00u] = 0xFFu;
        memcpy(mm + 0x08u, setp.init, 32u);
        mm[0x29u] = static_cast<u8>((mm[0x29u] & ~0x20u) | (setp.setupKey[skInfo.hazOff] & 0x20u));
        memcpy(mm + 0x30u, setp.setupKey + skInfo.itemOff, 16u);

        u32 pStride = skInfo.isTeams != 0u ? 5u : 4u;
        for (int i = 0; i < 4; i++)
        {
            u8* pl = mm + 0x98u + static_cast<u32>(i) * 0x5Cu;
            const u8* kp = setp.setupKey + 0x20u + static_cast<u32>(i) * pStride;
            pl[0x00] = kp[0];
            pl[0x01] = kp[1];
            pl[0x02] = static_cast<u8>(i);
            pl[0x03] = static_cast<u8>(i);
            pl[0x04] = kp[2];
            pl[0x05] = kp[3];
            pl[0x06] = 0u;
            pl[0x0A] = 0u;
            if (skInfo.isTeams != 0u)
            {
                pl[0x0B] = kp[4];
            }
            pl[0x07] = (ho->portPad[i] != 0xFFu) ? static_cast<u8>(ho->portPad[i] + 1u) : 0u;
            pl[0x18] = 0x78u;
            pl[0x1C] &= ~0x20u;
            // Overhead 5-char UTF-16BE tag: played tag when present, else INFO name, with font_hira gap swaps.
            const brep::SetpPlayer& tagPlayer = setp.players[i];
            brep::writeNameTag(pl + 0x0Cu, tagPlayer.portValues, tagPlayer.hasPortValues, e.tag[i]);
        }

        // Seed RNGs & object serial counter for match load.
        *reinterpret_cast<u32*>(addrs::dol::kRngSeed) = ho->matchSeeds[0];
        *reinterpret_cast<u32*>(addrs::dol::kRngOtherSeed) = ho->matchSeeds[1];
        *reinterpret_cast<u32*>(addrs::dol::kLibcRandSeed) = ho->matchSeeds[2];
        *reinterpret_cast<u32*>(addrs::dol::kObjSerialCounter) = 0x10000u;

        // Ensure ipKeyRecorder is disarmed so stock .bin replay engine stays inert.
        typedef void* (*GetSwitchFn)();
        void* sw = reinterpret_cast<GetSwitchFn>(addrs::dol::kIpSwitchGetInstance)();
        if (game::isRam(sw))
        {
            *(reinterpret_cast<u8*>(sw) + 0x24u) &= ~0x80u;
        }
        *reinterpret_cast<u8*>(addrs::pplus::kStexMagicAddr + 3u) = 0u;

        if (game::code_probe::readWord(addrs::pplus::kStageFilesFn) != 0u)
        {
            *reinterpret_cast<s16*>(addrs::pplus::kStageFilesAltReset) = -1;
            typedef void (*StageFilesFn)(u32);
            reinterpret_cast<StageFilesFn>(addrs::pplus::kStageFilesFn)(setp.stageKind);
        }

        replay::bridgeArmSdBrep(*br, reinterpret_cast<u32>(ho), ho->lastFrame, ho->ports);
        triggerNativeReplayLaunch(work);
        TM_LOG("vault: launched SD .brep %s (frames=%u, ports=0x%x)\n", baseNameOf(e.path), ho->lastFrame, ho->ports);
        return true;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // ---- Drawing ----

    static bool isDefaultPortTag(const char* tag, int portIdx)
    {
        return tag[0] == 'P' && tag[1] == static_cast<char>('1' + portIdx) && tag[2] == '\0';
    }

    static void formatMatchup(const ReplayEntry& e, char* out, u32 cap, bool allowTags = true)
    {
        if (e.state != kStateReady || e.playerCount == 0u)
        {
            copyShortStr(out, cap, baseNameOf(e.path));
            return;
        }
        if (e.playerCount == 2u)
        {
            int pA = -1, pB = -1;
            for (int p = 0; p < 4; p++)
            {
                if ((e.activeMask & (1u << p)) != 0u)
                {
                    if (pA < 0) pA = p;
                    else pB = p;
                }
            }
            if (pA >= 0 && pB >= 0)
            {
                // Launcher list mode shows real player names in the row and characters in the detail line.
                if (allowTags && s_v->listMode && e.tag[pA][0] != '\0' && e.tag[pB][0] != '\0'
                    && !isDefaultPortTag(e.tag[pA], pA) && !isDefaultPortTag(e.tag[pB], pB))
                {
                    snprintf(out, cap, "%s vs %s", e.tag[pA], e.tag[pB]);
                    return;
                }
                snprintf(out, cap, "%s vs %s", characterName(e.charKind[pA]), characterName(e.charKind[pB]));
                return;
            }
        }
        snprintf(out, cap, "%uP %s  -  %s", static_cast<unsigned>(e.playerCount),
                 e.isTeams != 0u ? "Teams" : "Match", stageName(e.stageKind));
    }

    static void formatRecorded(u32 localMin, char* out, u32 cap)
    {
        out[0] = '\0';
        if (localMin == 0u)
        {
            return;
        }
        s32 y = 0;
        u32 m = 0u, d = 0u;
        brep::civilFromDays(static_cast<s32>(localMin / 1440u) + brep::kDays1970To2000, y, m, d);
        u32 mins = localMin % 1440u;
        snprintf(out, cap, "%u/%u/%d %u:%02u", static_cast<unsigned>(m), static_cast<unsigned>(d), static_cast<int>(y),
                 static_cast<unsigned>(mins / 60u), static_cast<unsigned>(mins % 60u));
    }

    static const char* sourceLabel(const ReplayEntry& e)
    {
        if (e.state == kStateWiiEncrypted) return "Stock Wii SD";
        if (e.state == kStateBadVersion) return "Wrong P+";
        if (e.state == kStateInvalid) return "Unsupported";
        if (e.source == kSrcBrawlOnline) return "Brawl Online";
        if (e.source == kSrcBrawlback) return "Brawlback";
        return "SD";
    }

    struct RowsCtx {
        float dy;
        float hlLeft43;
        float sxOff;
        float scale;
        float paneAlpha;
    };

    static void drawPickRows(int drawStart, int drawEnd, float drawScrollY, const float*, int passMode,
                             float lensTop, float lensBot, void* rawCtx)
    {
        const RowsCtx& c = *static_cast<const RowsCtx*>(rawCtx);
        const float capOffset = (kRowBoxH - kRowCap) * 0.5f;
        const float boxRight = cx(kRowBoxRight + c.sxOff) - gw(4.0f);
        const float nameX = cx(c.hlLeft43 + 26.0f);
        const u8* recs = saveTags();
        const int inUse = ctrlRow();
        char name[game::tags::kNameChars + 1];
        for (int idx = drawStart; idx < drawEnd; idx++)
        {
            float rowY = kRowTop + static_cast<float>(idx) * kRowPitch - drawScrollY + c.dy;
            if (passMode == 2 && (rowY + kRowBoxH <= lensTop || rowY >= lensBot))
            {
                continue;
            }
            bool selected = passMode == 2 ? true : (passMode == 0 && idx == s_v->pickRow);
            const char* label = name;
            if (idx == 0)
            {
                label = "Edit Name Tags";
            }
            else if (idx == 1)
            {
                label = "Replay's";
            }
            else
            {
                u16 tag[game::tags::kNameChars];
                game::tags::nameOf(game::tags::record(recs, s_v->pickSlots[idx - 2]), tag);
                tagText(tag, name);
            }
            float y = textYForCap(rowY + capOffset, c.scale);
            gfx::Rgba col = scaleAlpha(selected ? kLabGoldInk : (idx == inUse ? kLabFocusGold : kText), c.paneAlpha);
            gfx::text(nameX, y, label, col, c.scale);
            if (idx == inUse)
            {
                gfx::Rgba actCol = scaleAlpha(selected ? kLabGoldInkMuted : kLabFocusGold, c.paneAlpha);
                float actW = gfx::textWidth("Active", c.scale);
                gfx::text(boxRight - actW, y, "Active", actCol, c.scale);
            }
        }
    }

    static void drawVaultRows(int drawStart, int drawEnd, float drawScrollY, const float*, int passMode,
                              float lensTop, float lensBot, void* rawCtx)
    {
        const RowsCtx& c = *static_cast<const RowsCtx*>(rawCtx);
        const float rowTop = kRowTop;
        const float capOffset = (kRowBoxH - kRowCap) * 0.5f;
        const float boxRight = cx(kRowBoxRight + c.sxOff) - gw(4.0f);
        const float nameX = cx(c.hlLeft43 + 26.0f);
        const float srcColW = gfx::textWidth(s_v->listMode ? "12/30/2026 12:59" : "Stock Wii SD", c.scale)
                              + 12.0f * gfx::xScale();
        char titleBuf[56];
        char durBuf[16];
        for (int idx = drawStart; idx < drawEnd; idx++)
        {
            float rowY = rowTop + static_cast<float>(idx) * kRowPitch - drawScrollY + c.dy;
            if (passMode == 2 && (rowY + kRowBoxH <= lensTop || rowY >= lensBot))
            {
                continue;
            }
            bool selected = passMode == 2 ? true : (passMode == 0 && idx == s_v->row);
            const ReplayEntry& e = s_v->entries[s_v->visible[idx]];
            bool playable = (e.state == kStateReady || e.state == kStateUnread);
            float y = textYForCap(rowY + capOffset, c.scale);
            formatMatchup(e, titleBuf, sizeof(titleBuf));
            const char* srcLbl = e.state == kStateUnread ? "Reading..." : sourceLabel(e);
            char dateBuf[24];
            if (s_v->listMode && e.state == kStateReady)
            {
                formatRecorded(e.localMin, dateBuf, sizeof(dateBuf));
                srcLbl = dateBuf;
            }
            durBuf[0] = '\0';
            if (e.state == kStateReady && e.frameCount > 0u)
            {
                u32 secs = e.frameCount / 60u;
                snprintf(durBuf, sizeof(durBuf), "%u:%02u", static_cast<unsigned>(secs / 60u),
                         static_cast<unsigned>(secs % 60u));
            }
            gfx::Rgba nameCol = scaleAlpha(
                selected ? (playable ? kLabGoldInk : kLabGoldInkMuted) : (playable ? kText : kTextDisabled),
                c.paneAlpha);
            gfx::Rgba rightCol = scaleAlpha(selected ? kLabGoldInkMuted : kLabMutedText, c.paneAlpha);
            float srcW = gfx::textWidth(srcLbl, c.scale);
            float rightEdge = boxRight - srcW;
            gfx::text(rightEdge, y, srcLbl, rightCol, c.scale);
            if (durBuf[0] != '\0')
            {
                float durW = gfx::textWidth(durBuf, c.scale);
                float durX = boxRight - srcColW - durW;
                gfx::text(durX, y, durBuf, rightCol, c.scale);
                rightEdge = durX;
            }
            float room = rightEdge - gw(10.0f) - nameX;
            if (room > 0.0f)
            {
                drawFitText(nameX, y, titleBuf, nameCol, c.scale, room);
            }
            else
            {
                gfx::text(nameX, y, titleBuf, nameCol, c.scale);
            }
        }
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static float measureFooterBadgesW(float badgeH, const FooterBadgeItem* items, int count)
    {
        float xs = gfx::xScale();
        float total = 0.0f;
        for (int i = 0; i < count; i++)
        {
            const FooterBadgeItem& it = items[i];
            bool dense = (it.flags & kBadgeDense) != 0;
            bool micro = (it.flags & kBadgeMicro) != 0;
            float cap = (dense || micro) ? kTypeMicro : kTypeMeta;
            float sc = scaleForCap(cap);
            float gwPx = gfx::textWidth(it.glyph, sc);
            float lwPx = gfx::textWidth(it.label, sc);
            bool round = (it.flags & kBadgeRound) != 0;
            float bw = round ? (badgeH * xs) : (gwPx + (dense ? 12.0f : 18.0f) * xs);
            float minW = (round ? badgeH : (badgeH + (micro ? 4.0f : 3.0f))) * xs;
            if (bw < minW) bw = minW;
            float gap = (dense ? 3.5f : ((it.flags & kBadgeTightGap) ? kFibTight : kFibGap)) * xs;
            total += bw + gap + lwPx;
            if (i + 1 < count)
            {
                float pad = (dense ? 5.5f
                             : (micro ? 10.0f
                                : ((it.flags & kBadgeWidePad) ? (kFibPad + kFibGap) : kFibPad)))
                            * xs;
                total += pad;
            }
        }
        return total;
    }

    static void drawStockStrip()
    {
        // Compact native-blending bottom-right control strip tucked cleanly in the
        // dark bottom band below Brawl's ERASE / SD CARD / SEND icons (inside 5% CRT
        // safe area 432..456 and <= 606 in both 16:9 and 4:3).
        const float stripTop = 432.0f;
        const float stripH = 24.0f;
        const float right43 = 606.0f;
        const char* tkLabel = s_v->takeoverOn ? "Takeover: On" : "Takeover: Off";
        gfx::Rgba tkCol = s_v->takeoverOn ? kLabFocusGold : kLabMutedText;
        bool isWiiBasic = (s_v->controllerType == gfPadType::WIIMOTE || s_v->controllerType == gfPadType::NUNCHUK);
        bool isClassic = (s_v->controllerType == gfPadType::WII_CLASSIC);
        const char* zGlyph = isWiiBasic ? "-" : (isClassic ? "ZL/ZR" : "Z");
        u8 zTheme = (isWiiBasic || isClassic) ? kBtnLight : kBtnZ;
        const FooterBadgeItem items[2] = {
            {zGlyph, tkLabel, zTheme, static_cast<u8>((isWiiBasic ? kBadgeRound : 0u) | kBadgeTightGap), tkCol},
            {isWiiBasic ? "+" : "Y", "SD Replays", kBtnLight, kBadgeRound | kBadgeTightGap, kText}
        };
        const float ms = menuScale();
        const float slant = stripH * 0.445f; // matches drawSlantBar kStyleSlantTan
        const float contentW = measureFooterBadgesW(15.0f, items, 2);
        const float sidePadPx = gw(10.0f);
        const float barW43 = (contentW + 2.0f * sidePadPx) / ms + 2.0f * (slant + 2.0f);
        float left43 = right43 - barW43;
        if (left43 < 34.0f)
        {
            left43 = 34.0f;
        }
        drawSlantBar(left43, right43, stripTop, stripH, false, 0x121822E4u, 0x0B0F16ECu, kLabBorderColor);
        const float midX = (cx(left43) + cx(right43)) * 0.5f;
        drawFooterBadges(midX - contentW * 0.5f, stripTop + stripH * 0.5f, 15.0f, items, 2);
    }

    static void drawDrawerDetail(float descX, float dY0, float dY1, float dYMid, float descMaxW, float pScale)
    {
        char line1[96];
        line1[0] = '\0';
        if (s_v->visCount > 0 && !s_v->listMode)
        {
            const ReplayEntry& e = s_v->entries[s_v->visible[s_v->row]];
            if (e.folder[0] != '\0')
            {
                snprintf(line1, sizeof(line1), "%s - %s", e.folder, baseNameOf(e.path));
            }
            else
            {
                copyShortStr(line1, sizeof(line1), baseNameOf(e.path));
            }
        }
        bool singleLine = (line1[0] == '\0');
        if (s_v->notice[0] != '\0')
        {
            drawFitText(descX, singleLine ? dYMid : dY0, s_v->notice, s_v->noticeError ? kHudRed : kLabFocusGold,
                        pScale, descMaxW);
            if (!singleLine)
            {
                drawFitText(descX, dY1, line1, kLabMutedText, pScale, descMaxW);
            }
            return;
        }
        if (s_v->visCount <= 0)
        {
            return;
        }
        const ReplayEntry& e = s_v->entries[s_v->visible[s_v->row]];
        char line0[96];
        gfx::Rgba line0Col = kText;
        if (e.state == kStateReady)
        {
            char tags[56];
            tags[0] = '\0';
            u32 pos = 0u;
            for (int p = 0; p < 4; p++)
            {
                if ((e.activeMask & (1u << p)) != 0u && e.tag[p][0] != '\0' && !isDefaultPortTag(e.tag[p], p))
                {
                    int wn = snprintf(tags + pos, sizeof(tags) - pos, "%sP%d: %s", pos > 0u ? "  " : "", p + 1,
                                      e.tag[p]);
                    if (wn > 0 && pos + static_cast<u32>(wn) < sizeof(tags))
                    {
                        pos += static_cast<u32>(wn);
                    }
                }
            }
            if (s_v->listMode)
            {
                char chars[64];
                if (e.playerCount == 2u)
                {
                    formatMatchup(e, chars, sizeof(chars), false);
                }
                else
                {
                    chars[0] = '\0';
                    u32 cp = 0u;
                    for (int p = 0; p < 4; p++)
                    {
                        if ((e.activeMask & (1u << p)) != 0u)
                        {
                            int wn = snprintf(chars + cp, sizeof(chars) - cp, "%s%s", cp > 0u ? ", " : "",
                                              characterName(e.charKind[p]));
                            if (wn > 0 && cp + static_cast<u32>(wn) < sizeof(chars))
                            {
                                cp += static_cast<u32>(wn);
                            }
                        }
                    }
                }
                snprintf(line0, sizeof(line0), "%s - %s", chars, stageName(e.stageKind));
            }
            else if (tags[0] != '\0')
            {
                snprintf(line0, sizeof(line0), "%s - %s", stageName(e.stageKind), tags);
            }
            else
            {
                snprintf(line0, sizeof(line0), "%s", stageName(e.stageKind));
            }
        }
        else if (e.state == kStateBadVersion)
        {
            copyShortStr(line0, sizeof(line0), "Different P+ version.");
            line0Col = kHudRed;
        }
        else if (e.state == kStateWiiEncrypted)
        {
            copyShortStr(line0, sizeof(line0), "Encrypted Wii Vault export - open on the native SD tab.");
        }
        else
        {
            copyShortStr(line0, sizeof(line0), baseNameOf(e.path));
        }
        drawFitText(descX, singleLine ? dYMid : dY0, line0, line0Col, pScale, descMaxW);
        if (!singleLine)
        {
            drawFitText(descX, dY1, line1, kLabMutedText, pScale, descMaxW);
        }
    }

    static void drawDrawer()
    {
        float scale = scaleForCap(kRowCap);
        if (gfx::lineHeight(scale) <= 0.0f)
        {
            return;
        }
        float alpha = 1.0f;
        float dy = modalAnimStep(s_v->anim, alpha);
        float sxOff = 0.0f;
        float paneAlpha = 1.0f;
        stepPaneSlide(s_v->slideTick, 7, 1, sxOff, paneAlpha);

        static const float kBot = 434.0f;
        static const float kFootTop = 395.0f;
        static const ModalFrame kFrame = {
            kPanelLeft, kPanelRight, kPanelTop, kBot, kTitleBandBottom - kFibHair, kRowsBandBottom - kFibHair,
            kFootTop, 260.0f, 0x06080DC8u
        };
        drawModalFrame(kFrame, s_v->picking ? "Controls" : (s_v->listMode ? "Replays" : "SD Replays"), dy, alpha);
        const char* oneWord = s_v->listMode ? "replay" : "file";
        const char* manyWord = s_v->listMode ? "replays" : "files";

        const float b = kLabBorder;
        const float inL43 = kPanelLeft + b;
        const float inR43 = kPanelRight - b;
        const float inTop = kPanelTop + dy + b;
        const float inBot = kBot + dy - b;
        const float hdrBot = kTitleBandBottom + dy - kFibHair;
        const float hdrMid = (inTop + hdrBot) * 0.5f;
        float pScale = scaleForCap(kTypeMeta);
        float pTextY = textYForCap(hdrMid - kTypeMeta * 0.5f, pScale);

        const int listCount = s_v->picking ? s_v->pickCount : s_v->visCount;
        const int listRow = s_v->picking ? s_v->pickRow : s_v->row;
        if (listCount > 0)
        {
            int pages = (listCount + kPageRows - 1) / kPageRows;
            if (pages > 1)
            {
                float pillW = gw(22.0f);
                float lPillX = cx(412.0f);
                float rPillX = cx(inR43 - kFibPad) - pillW;
                drawHeaderShoulderPills(lPillX, rPillX, hdrMid, pillW, 18.0f, s_v->controllerType);
                char page[32];
                if (!s_v->picking && s_v->hiddenShortCount > 0)
                {
                    snprintf(page, sizeof(page), "Page %d/%d (%d short)", listRow / kPageRows + 1, pages,
                             s_v->hiddenShortCount);
                }
                else
                {
                    snprintf(page, sizeof(page), "Page %d of %d", listRow / kPageRows + 1, pages);
                }
                float gapLeft = lPillX + pillW + gw(4.0f);
                float gapW = rPillX - gw(4.0f) - gapLeft;
                drawFitText(gapLeft + gapW * 0.5f, pTextY, page, kLabDescText, pScale, gapW, true);
            }
            else if (!s_v->picking)
            {
                char cntTag[32];
                if (s_v->hiddenShortCount > 0)
                {
                    snprintf(cntTag, sizeof(cntTag), "%d %s (%d short)", s_v->visCount,
                             s_v->visCount == 1 ? oneWord : manyWord, s_v->hiddenShortCount);
                }
                else
                {
                    snprintf(cntTag, sizeof(cntTag), "%d %s", s_v->visCount, s_v->visCount == 1 ? oneWord : manyWord);
                }
                float cw = gfx::textWidth(cntTag, pScale);
                gfx::text(cx(inR43 - kFibPad) - cw, pTextY, cntTag, kLabDescText, pScale);
            }
        }
        else if (!s_v->picking)
        {
            char emptyTag[32];
            if (s_v->hiddenShortCount > 0)
            {
                snprintf(emptyTag, sizeof(emptyTag), "0 %s (%d short)", manyWord, s_v->hiddenShortCount);
            }
            else
            {
                snprintf(emptyTag, sizeof(emptyTag), "0 %s", manyWord);
            }
            float ew = gfx::textWidth(emptyTag, pScale);
            gfx::text(cx(inR43 - kFibPad) - ew, pTextY, emptyTag, kLabMutedText, pScale);
        }

        int first = (listRow / kPageRows) * kPageRows;
        static const SlideListGeom kListGeom = {
            kPageRows, kPanelLeft + kLabBorder + kFibGap, kScrollLeft - kFibTight, kRowTop, kRowBoxH, kRowPitch, 8.0f,
            kPanelLeft + kLabBorder, kTitleBandBottom, kScrollLeft - 2.0f, kRowsBandBottom - kFibHair, kScrollLeft
        };
        RowsCtx rowsCtx = {dy, inL43 + kFibGap + sxOff, sxOff, scale, paneAlpha};
        SlideListDyn listDyn = {listCount, listRow, first, dy, sxOff, 0.0f, paneAlpha, 0.0f, 0, &s_v->anim};
        drawSlidingList(kListGeom, listDyn, s_v->picking ? drawPickRows : drawVaultRows, &rowsCtx);

        if (s_v->visCount == 0 && !s_v->picking)
        {
            float listMidY = (kRowTop + kRowsBandBottom) * 0.5f + dy;
            float midX = cx((inL43 + inR43) * 0.5f);
            float maxW = w(inR43 - inL43 - 2.0f * kFibPad);
            float headScale = scaleForCap(kTypeBody);
            if (s_v->hiddenShortCount > 0)
            {
                drawFitText(midX, textYForCap(listMidY - 16.0f, headScale), "All SD replays are under 30s.", kText,
                            headScale, maxW, true);
                drawFitText(midX, textYForCap(listMidY + 8.0f, pScale),
                            "Turn off Hide Short Replays in Lab Menu > Controls to show them.", kLabDescText, pScale,
                            maxW, true);
            }
            else if (s_v->listMode)
            {
                drawFitText(midX, textYForCap(listMidY - 16.0f, headScale), "No replays found.", kText, headScale,
                            maxW, true);
            }
            else
            {
                drawFitText(midX, textYForCap(listMidY - 16.0f, headScale), "No SD replays found.", kText, headScale,
                            maxW, true);
                drawFitText(midX, textYForCap(listMidY + 8.0f, pScale),
                            "Place .bin or .brep replays in /Project+/replays/ or /replays/.", kLabDescText, pScale,
                            maxW, true);
            }
        }

        // Detail / notice band.
        float descX = cx(inL43 + kFibPad);
        float descMaxW = w(inR43 - inL43 - 2.0f * kFibPad);
        float dY0 = textYForCap(kRowsBandBottom + dy + 8.0f, pScale);
        float dY1 = textYForCap(kRowsBandBottom + dy + 23.0f, pScale);
        float dYMid = textYForCap((kRowsBandBottom + kFootTop - kTypeMeta) * 0.5f + dy, pScale);
        if (!s_v->picking)
        {
            drawDrawerDetail(descX, dY0, dY1, dYMid, descMaxW, pScale);
        }
        else
        {
            const char* pickDesc = (s_v->pickRow == 0)
                                       ? "Leaves Replays for Character Select to create or edit a name tag."
                                       : (s_v->pickRow == 1
                                              ? "Uses the taken-over player's controls from the replay."
                                              : "Uses this name tag's controls during Replay Takeover.");
            drawFitText(descX, dYMid, pickDesc, kLabDescText, pScale, descMaxW);
        }

        // Minimal cohesive footer.
        float fy = kFootTop + dy + kFibHair + (inBot - (kFootTop + dy + kFibHair)) * 0.5f;
        float fx = cx(inL43 + kFibPad);
        BtnGlyphs g = btnGlyphs(s_v->controllerType);
        bool isWiimote = (s_v->controllerType == gfPadType::WIIMOTE);
        bool isClassic = (s_v->controllerType == gfPadType::WII_CLASSIC);
        const char* zGlyph = isWiimote ? "A" : (isClassic ? "ZL/ZR" : "Z");
        u8 zTheme = (s_v->controllerType == gfPadType::GCC) ? kBtnZ : kBtnLight;
        u32 zFlags = isWiimote ? kBadgeRound : 0u;
        const char* tkText = s_v->takeoverOn ? "Takeover: On" : "Takeover: Off";
        gfx::Rgba tkCol = s_v->takeoverOn ? kLabFocusGold : kLabMutedText;
        FooterBadgeItem foot[5];
        int footN = 0;
        if (s_v->picking)
        {
            FooterBadgeItem selItem = {g.ok, "Select", kBtnA, kBadgeRound | kBadgeTightGap, kLabMutedText};
            FooterBadgeItem pickBack = {g.back, "Back", kBtnB, kBadgeRound | kBadgeTightGap, kLabMutedText};
            foot[footN++] = selItem;
            foot[footN++] = pickBack;
            if (s_v->pickCount > kPageRows)
            {
                FooterBadgeItem pageItem = {g.pagePair, "Page", kBtnLight, kBadgeTightGap, kLabMutedText};
                foot[footN++] = pageItem;
            }
            drawFooterBadges(fx, fy, 16.0f, foot, footN);
            return;
        }
        bool rowPlayable = s_v->visCount > 0
                           && (s_v->entries[s_v->visible[s_v->row]].state == kStateReady
                               || s_v->entries[s_v->visible[s_v->row]].state == kStateUnread);
        if (rowPlayable)
        {
            FooterBadgeItem playItem = {g.ok, "Play", kBtnA, kBadgeRound | kBadgeTightGap, kLabMutedText};
            foot[footN++] = playItem;
        }
        FooterBadgeItem tkItem = {zGlyph, tkText, zTheme, static_cast<u8>(zFlags | kBadgeTightGap), tkCol};
        foot[footN++] = tkItem;
        char ctrlName[game::tags::kNameChars + 1];
        char ctrlText[24];
        snprintf(ctrlText, sizeof(ctrlText), "Controls: %s", ctrlLabel(ctrlName));
        FooterBadgeItem ctrlItem = {isWiimote ? "B" : (s_v->controllerType == gfPadType::NUNCHUK ? "C" : "Y"), ctrlText,
                                    kBtnLight, kBadgeRound | kBadgeTightGap, kLabMutedText};
        foot[footN++] = ctrlItem;
        FooterBadgeItem backItem = {g.back, "Back", kBtnB, kBadgeRound | kBadgeTightGap, kLabMutedText};
        foot[footN++] = backItem;
        if (s_v->visCount > kPageRows)
        {
            FooterBadgeItem pageItem = {g.pagePair, "Page", kBtnLight, kBadgeTightGap, kLabMutedText};
            foot[footN++] = pageItem;
        }
        bool denseFoot = (measureFooterBadgesW(16.0f, foot, footN) > descMaxW);
        if (denseFoot)
        {
            for (int fi = 0; fi < footN; fi++)
            {
                foot[fi].flags = static_cast<u8>(foot[fi].flags | kBadgeDense);
            }
        }
        drawFooterBadges(fx, fy, denseFoot ? 14.0f : 16.0f, foot, footN);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // ---- Lifecycle & Callbacks ----

    static void restoreOrphanViewerGlobals(const replay::SdBrepHandoff* ho)
    {
        if (ho == NULL || ho->savedValid == 0u)
        {
            return;
        }
        if (game::isRam(g_GameGlobal))
        {
            if (game::isRam(g_GameGlobal->m_selCharData))
            {
                u8* selChar = reinterpret_cast<u8*>(g_GameGlobal->m_selCharData);
                memcpy(selChar + 0xB8u, ho->savedSelChar, replay::kSdBrepSelCharBytes);
                selChar[0x33u] = ho->savedSelTeams;
            }
            if (game::isRam(g_GameGlobal->m_setRule))
            {
                u8* rule = reinterpret_cast<u8*>(g_GameGlobal->m_setRule);
                memcpy(rule, ho->savedRule, 16u);
                memcpy(rule + 0x18u, ho->savedRuleSpecial, 8u);
            }
            if (game::isRam(g_GameGlobal->m_selStageData))
            {
                reinterpret_cast<u8*>(g_GameGlobal->m_selStageData)[0x25u] = ho->savedHazardByte;
            }
            if (game::isRam(g_GameGlobal->m_record))
            {
                u8* rec = reinterpret_cast<u8*>(g_GameGlobal->m_record);
                memcpy(rec + 0x810u, ho->savedMenuRec, 16u);
                rec[0x838u] = ho->savedAspectByte;
            }
        }
        if (ho->savedAslAddr != 0u && game::isRamSpan(ho->savedAslAddr, 2u))
        {
            *reinterpret_cast<volatile u16*>(ho->savedAslAddr) = ho->savedAslButtons;
        }
        for (int i = 0; i < 4; i++)
        {
            *reinterpret_cast<volatile u32*>(addrs::pplus::kAltCostumeWords + i * 0x5Cu) = ho->savedAltCostumes[i];
        }
        typedef void* (*ScreenMgrFn)();
        typedef void (*SetAspectFn)(void*, int);
        void* sm = reinterpret_cast<ScreenMgrFn>(addrs::dol::kScreenMgrGetInstance)();
        if (game::isRam(sm))
        {
            reinterpret_cast<SetAspectFn>(addrs::dol::kScreenMgrSetAspect)(sm, ho->savedAspectWide != 0u ? 0 : 1);
        }
        if (game::codeMenuLoaded())
        {
            u32 nCm = ho->savedCodeMenuCount <= replay::kSdBrepCodeMenuMax ? ho->savedCodeMenuCount
                                                                           : replay::kSdBrepCodeMenuMax;
            for (u32 i = 0u; i < nCm; i++)
            {
                u32 addr = ho->savedCodeMenuAddr[i];
                if (addr >= addrs::pplus::kCodeMenuBase && addr < addrs::pplus::kCodeMenuBase + kCodeMenuRegionSize)
                {
                    *reinterpret_cast<u32*>(addr + 8u) = ho->savedCodeMenuVal[i];
                }
            }
        }
    }

    void attach()
    {
        gfx::setWidescreen(training::widescreen());
        // Restore and free any orphaned SdBrepHandoff if a prior launch aborted before scMelee.
        u8* block = services().settings();
        if (replay::bridgeSdBrepArmed(block))
        {
            replay::ExternalReplayBridge* br = replay::bridgeIn(block);
            replay::SdBrepHandoff* orphan =
                br != NULL ? reinterpret_cast<replay::SdBrepHandoff*>(br->pad0) : NULL;
            replay::bridgeClearSdBrep(block);
            if (game::isRam(orphan) && orphan->magic == replay::kSdBrepMagic)
            {
                restoreOrphanViewerGlobals(orphan);
                free(orphan);
            }
        }
        s_v = static_cast<VaultState*>(game::allocCssNetwork(static_cast<u32>(sizeof(VaultState)), true));
        if (s_v == NULL)
        {
            TM_LOG("vault: state alloc failed\n");
            return;
        }
        s_v->controllerType = gfPadType::GCC;
        loadTakeoverSetting();
        loadCtrlTag();
        s_v->autoplay[0] = '\0';
        s_v->autoplayWait = 0u;
        s_v->autoplaySettled = 0u;
        s_v->listMode = autoplay::listMode();
        s_v->leaving = false;
        s_v->leaveWait = 0u;
        if (autoplay::read(s_v->autoplay))
        {
            autoplay::clear();
            TM_LOG("vault: auto-play %s\n", s_v->autoplay);
        }
        TM_LOG("vault: attached in scReplay (Takeover=%s%s)\n", s_v->takeoverOn ? "ON" : "OFF",
               s_v->listMode ? ", launcher list" : "");
    }

    void detach()
    {
        if (s_v != NULL)
        {
            if (s_v->settingsDriver.finish(s_v->cardBuf))
            {
                completeSettingsWrite();
            }
            free(s_v);
            s_v = NULL;
        }
    }

    void onRender(u32)
    {
        if (s_v == NULL)
        {
            return;
        }
        if (s_v->settingsDriver.poll(s_v->cardBuf))
        {
            completeSettingsWrite();
        }
        if (s_v->noticeTimer > 0u)
        {
            s_v->noticeTimer--;
            if (s_v->noticeTimer == 0u)
            {
                s_v->notice[0] = '\0';
            }
        }
        u8* work = findReplayWork();
        if (s_v->launching)
        {
            return;
        }
        if (s_v->drawerOpen)
        {
            gfx::setWidescreen(training::widescreen());
            hydrateStep();
            gfx::begin();
            drawDrawer();
            gfx::end();
        }
        else if (!s_v->listMode && !stockUiBusy(work))
        {
            gfx::setWidescreen(training::widescreen());
            gfx::begin();
            drawStockStrip();
            gfx::end();
        }
    }

    static void swallowPad(gfPadStatus* pad)
    {
        pad->m_buttonsCurrentFrame.bits = 0u;
        pad->m_buttonsCurrentFrame2.bits = 0u;
        pad->m_buttonsPressedThisFrame.bits = 0u;
        pad->m_buttonsPressedThisFrame2.bits = 0u;
        pad->m_buttonsHeld.bits = 0u;
        pad->m_stickX = 0;
        pad->m_stickY = 0;
    }

    static bool stepAutoplay(u8* work, gfPadStatus* pads)
    {
        static const u16 kAutoplaySettle = 45u;
        if (stockUiBusy(work))
        {
            s_v->autoplaySettled = 0u;
            if (++s_v->autoplayWait > 600u)
            {
                TM_LOG("vault: auto-play gave up (Vault never settled)\n");
                s_v->autoplay[0] = '\0';
            }
            return false;
        }
        if (++s_v->autoplaySettled < kAutoplaySettle)
        {
            return false;
        }
        char path[autoplay::kAutoplayPathCap];
        memcpy(path, s_v->autoplay, sizeof(path));
        s_v->autoplay[0] = '\0';
        s_v->drawerOpen = true;
        s_v->waitRelease = true;
        s_v->slideTick = 0u;
        setNotice(NULL, false);
        modalAnimOpen(s_v->anim);
        scanSdReplays();
        for (int k = 0; k < 8; k++)
        {
            swallowPad(&pads[k]);
        }
        int entryIdx = -1;
        for (int i = 0; i < s_v->count; i++)
        {
            if (autoplay::samePathCi(s_v->entries[i].path, path))
            {
                entryIdx = i;
                break;
            }
        }
        if (entryIdx < 0)
        {
            TM_LOG("vault: auto-play replay not in SD list: %s\n", path);
            setNotice("The replay to practice was not found.", true);
            sound(game::kSoundError);
            return true;
        }
        for (int v = 0; v < s_v->visCount; v++)
        {
            if (static_cast<int>(s_v->visible[v]) == entryIdx)
            {
                s_v->row = v;
                break;
            }
        }
        ReplayEntry& e = s_v->entries[entryIdx];
        if (e.state == kStateUnread)
        {
            if (e.kind == kEntryBrep) hydrateBrep(e);
            else hydrateBin(e);
        }
        bool ok = e.state == kStateReady && (e.kind == kEntryBrep ? launchBrepReplay(e, work) : launchBinReplay(e, work));
        TM_LOG("vault: auto-play %s %s\n", path, ok ? "launched" : "refused");
        if (!ok)
        {
            rebuildVisibleList(entryIdx);
        }
        sound(ok ? game::kSoundConfirm : game::kSoundError);
        return true;
    }

    static void leaveVault(u8* work)
    {
        drills::Session* sess = drills::sessionIn(services().settings());
        if (sess != NULL)
        {
            sess->pendingSequence = drills::kPendingSeqTraining;
        }
        TM_LOG("vault: Back leaves for Training%s\n", sess != NULL ? "" : " (no session)");
        *reinterpret_cast<s32*>(work + kWorkIsExitingOff) = 1;
        *reinterpret_cast<s32*>(work + kWorkExitCodeOff) = kVaultExitBack;
        *reinterpret_cast<s32*>(work + kWorkExitDelayOff) = 10;
        s_v->leaving = true;
        s_v->leaveWait = 0u;
    }

    static void stepListMode(u8* work, gfPadStatus* pads)
    {
        for (int k = 0; k < 8; k++)
        {
            swallowPad(&pads[k]);
        }
        if (s_v->leaving)
        {
            if (!stockUiBusy(work) && ++s_v->leaveWait > 90u)
            {
                TM_LOG("vault: Vault did not leave; reopening list\n");
                s_v->leaving = false;
                s_v->autoplaySettled = 0u;
            }
            return;
        }
        if (stockUiBusy(work))
        {
            s_v->autoplaySettled = 0u;
            return;
        }
        if (++s_v->autoplaySettled < 45u)
        {
            return;
        }
        s_v->drawerOpen = true;
        s_v->waitRelease = true;
        s_v->slideTick = 0u;
        setNotice(NULL, false);
        modalAnimOpen(s_v->anim);
        scanSdReplays();
    }

    void onPads(u32 phase, gfPadStatus* pads)
    {
        if (s_v == NULL || phase != iface::kPadsSystem || pads == NULL || s_v->launching)
        {
            return;
        }
        u8* work = findReplayWork();
        if (s_v->autoplay[0] != '\0' && !s_v->drawerOpen && stepAutoplay(work, pads))
        {
            return;
        }
        if (s_v->listMode && !s_v->drawerOpen && s_v->autoplay[0] == '\0')
        {
            stepListMode(work, pads);
            return;
        }

        if (!s_v->drawerOpen)
        {
            if (stockUiBusy(work))
            {
                for (int p = 0; p < 8; p++)
                {
                    s_v->prevHeld[p] = game::padConnected(p, pads[p]) ? pads[p].m_buttonsCurrentFrame.bits : 0u;
                }
                return;
            }
            for (int p = 0; p < 8; p++)
            {
                if (!game::padConnected(p, pads[p]))
                {
                    s_v->prevHeld[p] = 0u;
                    continue;
                }
                gfPadStatus& pad = pads[p];
                u32 held = pad.m_buttonsCurrentFrame.bits;
                u32 edge = held & ~s_v->prevHeld[p];
                s_v->prevHeld[p] = held;
                bool isWiiBasic =
                    (pad.m_controllerType == gfPadType::WIIMOTE || pad.m_controllerType == gfPadType::NUNCHUK);
                u32 zMask = isWiiBasic ? game::kPadWiiMinus : game::kPadZ;
                u32 yMask = isWiiBasic ? game::kPadStart : game::kPadY;
                if ((edge & zMask) != 0u)
                {
                    s_v->controllerType = pad.m_controllerType;
                    toggleTakeover();
                    pad.m_buttonsCurrentFrame.bits &= ~zMask;
                    pad.m_buttonsPressedThisFrame.bits &= ~zMask;
                }
                else if ((edge & yMask) != 0u)
                {
                    s_v->controllerType = pad.m_controllerType;
                    s_v->drawerOpen = true;
                    s_v->waitRelease = true;
                    s_v->slideTick = 0u;
                    setNotice(NULL, false);
                    modalAnimOpen(s_v->anim);
                    sound(game::kSoundOpen);
                    scanSdReplays();
                    for (int k = 0; k < 8; k++)
                    {
                        swallowPad(&pads[k]);
                    }
                    return;
                }
            }
            return;
        }

        // Drawer is open: aggregate connected ports and swallow all pads so stock Vault stays frozen.
        bool anyHeld = false;
        bool upHeld = false;
        bool dnHeld = false;
        u32 backEdge = 0u, okEdge = 0u, zEdge = 0u, prevEdge = 0u, nextEdge = 0u, ctrlEdge = 0u;
        for (int p = 0; p < 8; p++)
        {
            if (!game::padConnected(p, pads[p]))
            {
                s_v->prevHeld[p] = 0u;
                continue;
            }
            gfPadStatus& pad = pads[p];
            u32 held = pad.m_buttonsCurrentFrame.bits;
            u32 edge = held & ~s_v->prevHeld[p];
            s_v->prevHeld[p] = held;
            if (held != 0u)
            {
                anyHeld = true;
                s_v->controllerType = pad.m_controllerType;
            }
            const game::PadMap& map = menuPadMap(pad.m_controllerType);
            // Sideways Wiimote uses `-` for Page Prev (`map.pagePrev`), so bind
            // Takeover toggle to the free Wii `A` button; Nunchuk uses native `Z`.
            u32 zMask = (pad.m_controllerType == gfPadType::WIIMOTE) ? game::kPadWiiA : game::kPadZ;
            if ((held & map.up) != 0u || pad.m_stickY > kStickDeadZone) upHeld = true;
            if ((held & map.down) != 0u || pad.m_stickY < -kStickDeadZone) dnHeld = true;
            if ((edge & map.back) != 0u) backEdge = 1u;
            if ((edge & map.confirm) != 0u) okEdge = 1u;
            if ((edge & zMask) != 0u) zEdge = 1u;
            // Controls picker: X or Y (C on Nunchuk; B trigger on sideways Wiimote).
            u32 ctrlMask = (pad.m_controllerType == gfPadType::WIIMOTE) ? game::kPadWiiB : (map.alt | game::kPadY);
            if ((edge & ctrlMask) != 0u) ctrlEdge = 1u;
            if ((edge & map.pagePrev) != 0u) prevEdge = 1u;
            if ((edge & map.pageNext) != 0u) nextEdge = 1u;
            swallowPad(&pad);
        }

        if (s_v->waitRelease)
        {
            if (!anyHeld)
            {
                s_v->waitRelease = false;
            }
            return;
        }
        if (s_v->picking)
        {
            if (backEdge != 0u)
            {
                s_v->picking = false;
                resetListAnim();
                sound(game::kSoundBack);
                return;
            }
            if (okEdge != 0u)
            {
                pickControls(work);
                return;
            }
            int pickMove = stepRepeat(s_v->repeat[1], dnHeld) - stepRepeat(s_v->repeat[0], upHeld);
            if (pickMove != 0 && s_v->pickCount > 0)
            {
                s_v->pickRow = (s_v->pickRow + pickMove + s_v->pickCount) % s_v->pickCount;
                sound(game::kSoundMove);
            }
            else if ((prevEdge != 0u || nextEdge != 0u) && s_v->pickCount > kPageRows)
            {
                int pages = (s_v->pickCount + kPageRows - 1) / kPageRows;
                int curPage = s_v->pickRow / kPageRows;
                int nextPage = (curPage + (nextEdge != 0u ? 1 : pages - 1)) % pages;
                s_v->pickRow = nextPage * kPageRows;
                if (s_v->pickRow >= s_v->pickCount) s_v->pickRow = s_v->pickCount - 1;
                sound(game::kSoundMove);
            }
            return;
        }
        if (ctrlEdge != 0u)
        {
            openPicker();
            return;
        }
        if (backEdge != 0u)
        {
            s_v->drawerOpen = false;
            sound(game::kSoundBack);
            if (s_v->listMode && work != NULL)
            {
                leaveVault(work);
            }
            return;
        }
        if (zEdge != 0u)
        {
            toggleTakeover();
            return;
        }
        if (s_v->visCount <= 0)
        {
            return;
        }
        int move = stepRepeat(s_v->repeat[1], dnHeld) - stepRepeat(s_v->repeat[0], upHeld);
        if (move != 0)
        {
            s_v->row = (s_v->row + move + s_v->visCount) % s_v->visCount;
            setNotice(NULL, false);
            sound(game::kSoundMove);
            return;
        }
        if (prevEdge != 0u && s_v->visCount > kPageRows)
        {
            int curPage = s_v->row / kPageRows;
            int pages = (s_v->visCount + kPageRows - 1) / kPageRows;
            curPage = (curPage + pages - 1) % pages;
            s_v->row = curPage * kPageRows;
            setNotice(NULL, false);
            sound(game::kSoundMove);
            return;
        }
        if (nextEdge != 0u && s_v->visCount > kPageRows)
        {
            int curPage = s_v->row / kPageRows;
            int pages = (s_v->visCount + kPageRows - 1) / kPageRows;
            curPage = (curPage + 1) % pages;
            s_v->row = curPage * kPageRows;
            setNotice(NULL, false);
            sound(game::kSoundMove);
            return;
        }
        if (okEdge != 0u && work != NULL)
        {
            int entryIdx = static_cast<int>(s_v->visible[s_v->row]);
            ReplayEntry& e = s_v->entries[entryIdx];
            if (e.state == kStateUnread)
            {
                if (e.kind == kEntryBrep) hydrateBrep(e);
                else hydrateBin(e);
            }
            if (e.state != kStateReady)
            {
                rebuildVisibleList(entryIdx);
                sound(game::kSoundError);
                return;
            }
            bool ok = (e.kind == kEntryBrep) ? launchBrepReplay(e, work) : launchBinReplay(e, work);
            if (!ok)
            {
                rebuildVisibleList(entryIdx);
            }
            sound(ok ? game::kSoundConfirm : game::kSoundError);
        }
    }
}
}
}
