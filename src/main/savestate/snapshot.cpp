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
// found at save time from the game's heap table and module list plus fixed
// ranges. What each class copies and why: docs/internals.md, "The
// savestate's region set".
namespace tm {
namespace savestate {
    enum {
        kHeapCount = 0x47,
        // gfMemoryPool, as shared/game/heap.cpp reads it: +0x4 start, +0x8
        // end, +0x20 -> sentinel block whose +0x8 starts the free list
        // (address order). The pool object sits at the start of its range
        // and is 0x80 bytes, its sentinel block header included; blocks
        // tile the rest: 0x20-byte header, +0x4 size including it.
        kPoolStart = 0x4,
        kPoolEnd = 0x8,
        kPoolSentinel = 0x20,
        kPoolObject = 0x80,
        kBlockSize = 0x4,
        kBlockNext = 0x8,
        kBlockHeader = 0x20,
        kArchiveMagic = 0x41524300, // "ARC\0"
        kMaxChunks = 6,
        kMaxExcluded = 8,
        kNoExclSlot = 0xFF,
        // Verified P+ 3.2.1 heap ID for "StockResource" (sr_common.h mislabels 0x3D).
        kHeapStockResource = 0x3D,
        kStockResourceHash = 0xF13B4205u,
        kStockReserve = 16384u,
        kTechqniqReserve = 0x2000u,
        kMinCompactThreshold = 1572864u, // 1.5 MiB total free before compacting
        // Shared REL .data baseline limits (in s_chunks[0] prefix when bank >= 6.5 MiB).
        kMaxDataSlices = 16,
        kMaxDataBaseBytes = 917504u,      // 896 KiB cap
        kMinDataBaseBankBytes = 6815744u, // 6.5 MiB minimum bank
        kMinDataBaseSliceBytes = 16384u,  // >= 16 KiB REL .data sections only
        // Chunked real-Wii restore/capture bounds (Broadway L1D is 32 KiB):
        // 16 KiB copy+dcbst tiles stay L1-hot; 64 KiB IRQ yields keep
        // MSR[EE]=0 spans well under the 3-5 ms AX audio DMA period.
        kRestoreTileBytes = 16384,
        kIrqYieldBytes = 65536,
        // gfPadSystem +0x30: pad-thread samples not yet consumed; the loop
        // runs that many game steps (1-3) after reading the system pads
        // (0x800172AC-0x800172CC, in fn_80016F8C).
        kPadPendingSamples = 0x30,
        // GameGlobal -> gmGlobalModeMelee: +0x1A stage kind, +0x98 four
        // 0x5C-byte player records (+0 character kind, +1 state, +5 costume
        // file); read in the emulator tests.
        kModeStage = 0x1A,
        kModePlayers = 0x98,
        kModePlayerSize = 0x5C,
        kPlayers = 4
    };

    static OSModuleInfo* const* const kModuleHead = reinterpret_cast<OSModuleInfo* const*>(addrs::os::kModuleHead);
    // The match's frame counter, +1 per simulated game step (g_GameFrame
    // +0x4, a GameGlobal heap block created at boot; the address is not a
    // symbol; both measured, setup not recorded).
    static const volatile u32* const kGameFrame = reinterpret_cast<const volatile u32*>(addrs::dol::kGameFrameCounter);

    enum HeapClass { kClassGameplay, kClassFighterInstance, kClassResource };

    struct HeapRule {
        u8 id;
        u8 cls;
    };

    static const HeapRule kRules[] = {
        {Heaps::System, kClassGameplay},
        {Heaps::Effect, kClassGameplay},
        {Heaps::FighterEffect, kClassGameplay},
        {Heaps::StageInstance, kClassGameplay},
        {Heaps::ItemInstance, kClassGameplay},
        {Heaps::Physics, kClassGameplay},
        {Heaps::InfoInstance, kClassGameplay},
        {Heaps::GameGlobal, kClassGameplay},
        {Heaps::GlobalMode, kClassGameplay},
        {Heaps::Tmp, kClassGameplay},
        {Heaps::MenuInstance, kClassGameplay},
        {Heaps::Fighter1Instance, kClassFighterInstance},
        {Heaps::Fighter2Instance, kClassFighterInstance},
        {Heaps::Fighter3Instance, kClassFighterInstance},
        {Heaps::Fighter4Instance, kClassFighterInstance},
        {Heaps::Fighter1Resource, kClassResource},
        {Heaps::Fighter2Resource, kClassResource},
        {Heaps::Fighter3Resource, kClassResource},
        {Heaps::Fighter4Resource, kClassResource},
        {Heaps::Fighter1Resource2, kClassResource},
        {Heaps::Fighter2Resource2, kClassResource},
        {Heaps::Fighter3Resource2, kClassResource},
        {Heaps::Fighter4Resource2, kClassResource},
        // FighterTechqniq is excluded: Final Smashes are refused by savestate
        // preconditions, Mr. Resetti is disabled, and lazy Recording storage
        // allocates/frees here mid-match without invalidating quick states.
        {Heaps::FighterKirbyResource1, kClassResource},
        {Heaps::FighterKirbyResource2, kClassResource},
        {Heaps::FighterKirbyResource3, kClassResource},
        {Heaps::StageResource, kClassResource},
        {Heaps::ItemResource, kClassResource},
        {Heaps::ItemExtraResource, kClassResource},
        {Heaps::PokemonResource, kClassResource},
        {Heaps::AssistFigureResource, kClassResource},
        {Heaps::CommonResource, kClassResource}
    };
    // FNV-1a hashes of the 32 expected g_HeapInfos[id].m_name strings in kRules order.
    static const u32 kRuleNameHashes[] = {
        0x8F3184BCu, 0x6EBC2674u, 0x28C7E9AFu, 0xEA78C16Au, 0x059757C1u, 0x0DC58442u,
        0x474AFED2u, 0x06A4353Cu, 0x559C8835u, 0x15A003EEu, 0x86D7C2E5u, 0x6A9FBA96u,
        0x5FD5B8CBu, 0x3D3DC1A0u, 0xB61B5FBDu, 0xDC62C487u, 0xEB9E5CA2u, 0x4798A775u,
        0x955607D0u, 0xA47BA8EFu, 0x7A4BB6B0u, 0xFC4F54C5u, 0xF86E68C6u,
        0x2FCA3F28u, 0x32CA43E1u, 0x31CA424Eu, 0x0BBB1F9Bu, 0x4480CBD5u, 0x4B436680u,
        0x034D8446u, 0x7D354562u, 0xD8A838E8u
    };
    enum { kRuleCount = sizeof(kRules) / sizeof(kRules[0]) };
    TM_STATIC_ASSERT(sizeof(kRuleNameHashes) / sizeof(kRuleNameHashes[0]) == kRuleCount, tm_rule_hashes_match);

    // Primary slot chunks live in Fighter4Resource + Fighter3Resource (empty in
    // 2-fighter Training); Tier-1 optional chunks opportunistically harvest
    // spare MEM2 heaps (PokemonResource when off, FighterTechqniq tail,
    // ItemExtraResource, and StockResource 0x3D tail with runtime name check).
    struct Range {
        u32 addr;
        u32 len;
    };

    // Match state in the DOL's data (RSBE01 rev 2 symbols) and P+'s areas.
    // All but the task id counter are ranges of Brawl Online's rollback
    // lists (gp-v*.json, dolphin/Data/Sys/Rollback), same length (the
    // AreaManager's shorter here). Pad, controller, OS, sound, GX and file
    // IO state are left out on purpose.
    static const u32 kFixedAddr[] = {
        0x805A00B8, // g_mtRand
        0x805A0420, // second mtRand
        0x8059FF58, // libc rand state
        0x804977B4, // g_mtPrngLogManager
        0x8059C668, // task id counters (gfTask ctor + updateId: 0x8059C668..0x8059C66F)
        addrs::pplus::kTrissCodeWord, // a Project+ variable in sora_melee .text
        0x80494E00, // scene/model render records
        0x804953B0, // s_gfSlowManager
        0x805A0080, // gfSlowManager s_needsUpdate
        0x8059C690, // gfSlowManager s_maxSlowRate
        0x8049DEDC, // camera subject list head
        0x8049E020,
        0x8049E570, // ground collision list heads
        0x8049EDD8, // nw4r::ef EffectSystem
        0x804A3DE0,
        0x804A3E70, // nw4r::ef resource list
        0x804A3EC0,
        0x804A3F20,
        0x804A3F60,
        0x804A3FE0,
        0x804A4580,
        0x804A4680,
        0x804A56C0,
        0x804A5700,
        0x804A5740,
        0x804A7F40,
        0x804A9A80,
        0x804AA640,
        0x804AA6E0,
        0x804AA740,
        0x804ADB20,
        0x804ADC80,
        0x804AFA80,
        0x805A0000, // .sbss main-thread globals
        0x805A0100,
        0x805A0280,
        0x805A0340,
        0x805A03C0,
        0x8059C480, // .sdata main-thread globals
        0x8059E900,
        0x805B8A00, // gfTaskScheduler
        0x805B6D20, // gfCameraManager
        0x805B69E0, // camera quake controller
        0x805B6200, // AreaManager
        addrs::pplus::kHoldStartScratch, // Project+ hold-to-pause / scratch / per-port records
        addrs::pplus::kIdleAudioScratch,
        addrs::pplus::kLaRegion
    };
    static const u16 kFixedLen[] = {
        0x8, 0x8, 0x4, 0xC, 0x8, 0x4, 0x3C0, 0x20, 0x8, 0x8, 0xC, 0x40, 0x30, 0x5068,
        0x60, 0x20, 0x40, 0x20, 0x20, 0x20, 0x40, 0x20, 0x20, 0x20, 0x20, 0x40, 0xB20,
        0x40, 0x40, 0x2E0, 0x140, 0x100, 0x20, 0x40, 0x80, 0x80, 0x40, 0x40, 0x40, 0x40,
        0x140, 0x740, 0x280, 0x80, 0x20, 0x2000, 0x2000
    };
    enum { kFixedCount = sizeof(kFixedAddr) / sizeof(kFixedAddr[0]) };
    TM_STATIC_ASSERT(kFixedCount == sizeof(kFixedLen) / sizeof(kFixedLen[0]), tm_fixed_lens_match);

    // Inside the ranges above but never copied: the four ranges the newest
    // of Brawl Online's lists (gp-v29.json) excludes, plus Project+ 3.2.1's
    // SD stream / soundbank / SDHC state inside 0x805A7400..0x805A9400
    // (FilePatchCode.asm:21,221-649,721-732,801-807;
    // ReplacementSoundbankEngine.asm:26-33,79-81,245-350,447-489).
    static const Range kExcluded[] = {
        {0x80611F40, 0x20},  // GX FIFO ring tail
        {0x805B7660, 0x20},  // a thread stack's bottom
        {0x804A3E90, 0x578}, // nw4r::ef draw strategies
        {0x805B5034, 0x20},  // frame buffer slot bookkeeping
        {addrs::pplus::kFpcRsbeExclude, 0x900}, // P+ STREAM_FILES, SDStream*/THP* code, FPC_PATH, RSBE soundbank state
        {addrs::pplus::kSdhcFlagExclude, 0x4}    // P+ SDHC/SDXC/SDUC extension flag
    };
    TM_STATIC_ASSERT(sizeof(kExcluded) / sizeof(kExcluded[0]) <= kMaxExcluded, tm_excluded_fit);

    // RSBE01 rev 2 Revolution OS scheduler lock: hardware ISRs (AI/AX audio
    // DMA, VI, SI, IOS IPC) still fire during 64 KiB IRQ yields, while no
    // OSThread (such as gfPadSystem) can preempt and touch half-copied heaps.
    static s32 (*const kOSDisableScheduler)() = reinterpret_cast<s32 (*)()>(addrs::os::kOSDisableScheduler);
    static s32 (*const kOSEnableScheduler)() = reinterpret_cast<s32 (*)()>(addrs::os::kOSEnableScheduler);

    struct Chunk {
        u32 addr;
        u32 len;
        u8 heapId;
        bool exclusiveHeap;
        u8 exclSlot;
    };

    struct DataSlice {
        u32 modId;
        u32 addr;
        u32 len;
        u32 bufOff;
        u32 checksum;
    };

    // Up to 4 quick slots + slot 4 (recording) share the harvested chunks:
    // each lies in [lo[c], hi[c]) of chunk c in chunk order.
    struct Slot {
        bool valid;
        bool usesDataBase;
        u32 baseGen;
        u32 lo[kMaxChunks];
        u32 hi[kMaxChunks];
        u32 tailChunk; // first record of the atomic kFixed tail
        u32 tailPos;
        u32 checksum;
        u32 layout;   // heaps and modules where they were
        u32 archives; // the resource heaps' loaded files
        u8 setup[kPlayers * 3 + 2];
        SavedSndArc sndArcs[kMaxSavedSndArcs];
        u8 sndArcCount;
        u8 dynSndGroupCount;
        bool sndArcOverflow;
        bool hasSndSnapshot;
    };

    struct SnapshotNet {
        Slot slot[kSlotCount];
        SlotInfo info[kSlotCount];
        DataSlice dataBase[kMaxDataSlices];
    };

    static Chunk s_chunks[kMaxChunks];
    static u32 s_chunkCount = 0;
    static SnapshotNet* s_net = NULL;
    static SlotInfo s_emptyInfo;
    static Range s_own[kMaxOwnExclusions]; // buffers of ours inside heaps of the set
    static u8 s_droppedMask = 0;

    static bool ensureNet()
    {
        if (s_net != NULL)
        {
            return true;
        }
        void* p = game::allocNetworkZero(static_cast<u32>(sizeof(SnapshotNet)));
        if (p == NULL)
        {
            return false;
        }
        s_net = static_cast<SnapshotNet*>(p);
        return true;
    }
    static u32 s_dataBaseCount = 0;
    static u32 s_baseEndPos = 0;
    static u32 s_dataBaseGen = 0;
    static u32 s_dataBaseChecksum = 0;
    static u32 s_maxObservedSlotBytes = 0;
    // Dynamically resolved P+ scratch/code addresses (0 = absent in custom build).
    static u32 s_trissAddr = addrs::pplus::kTrissCodeWord;
    static u32 s_holdStartAddr = addrs::pplus::kHoldStartScratch;
    static u32 s_laRegionAddr = addrs::pplus::kLaRegion;

    static u32 resolvedFixedAddr(u32 addr)
    {
        if (addr == addrs::pplus::kTrissCodeWord)
        {
            return s_trissAddr;
        }
        if (addr == addrs::pplus::kHoldStartScratch)
        {
            return s_holdStartAddr;
        }
        if (addr == addrs::pplus::kLaRegion)
        {
            return s_laRegionAddr;
        }
        return addr;
    }

    static u32 fnv1aStr(const char* s)
    {
        u32 h = 0x811C9DC5u;
        while (*s != '\0')
        {
            h = (h ^ static_cast<u8>(*s++)) * 0x01000193u;
        }
        return h;
    }

    static inline void yieldIrq(BOOL& level, u32& irqStart, u32& maxIrqOff)
    {
#ifdef TM_PERF
        u32 delta = OSGetTick() - irqStart;
        if (delta > maxIrqOff)
        {
            maxIrqOff = delta;
        }
#else
        (void)irqStart;
        (void)maxIrqOff;
#endif
        OSRestoreInterrupts(level);
        level = OSDisableInterrupts();
#ifdef TM_PERF
        irqStart = OSGetTick();
#endif
    }

    static u32 field(u32 address, u32 offset)
    {
        return *reinterpret_cast<const u32*>(address + offset);
    }

    static u32 poolOf(u32 id)
    {
        u32 pool = reinterpret_cast<u32>(g_HeapInfos[id].m_memoryPool);
        return game::isRam(reinterpret_cast<void*>(pool)) ? pool : 0;
    }

    static bool chunkHeap(u32 id)
    {
        for (u32 i = 0; i < s_chunkCount; i++)
        {
            if (s_chunks[i].exclusiveHeap && id == s_chunks[i].heapId)
            {
                return true;
            }
        }
        return false;
    }

    // Copies `blocks` 128-byte chunks between 8-byte-aligned buffers using
    // volatile 64-bit FPRs (f0-f7). PowerPC lfd/stfd transfer raw 64-bit
    // patterns without altering FPSCR; MSR[FP] stays enabled on Brawl's main
    // thread while interrupts are disabled.
    static asm void copy128(register void* dst, register const void* src, register u32 blocks)
    {
        nofralloc
        mtctr   r5
    loop:
        lfd     f0, 0(r4)
        lfd     f1, 8(r4)
        lfd     f2, 16(r4)
        lfd     f3, 24(r4)
        lfd     f4, 32(r4)
        lfd     f5, 40(r4)
        lfd     f6, 48(r4)
        lfd     f7, 56(r4)
        stfd    f0, 0(r3)
        stfd    f1, 8(r3)
        stfd    f2, 16(r3)
        stfd    f3, 24(r3)
        stfd    f4, 32(r3)
        stfd    f5, 40(r3)
        stfd    f6, 48(r3)
        stfd    f7, 56(r3)
        lfd     f0, 64(r4)
        lfd     f1, 72(r4)
        lfd     f2, 80(r4)
        lfd     f3, 88(r4)
        lfd     f4, 96(r4)
        lfd     f5, 104(r4)
        lfd     f6, 112(r4)
        lfd     f7, 120(r4)
        stfd    f0, 64(r3)
        stfd    f1, 72(r3)
        stfd    f2, 80(r3)
        stfd    f3, 88(r3)
        stfd    f4, 96(r3)
        stfd    f5, 104(r3)
        stfd    f6, 112(r3)
        stfd    f7, 120(r3)
        addi    r4, r4, 128
        addi    r3, r3, 128
        bdnz+   loop
        blr
    }

    // Writes modified cache lines back to main RAM for GPU visibility (dcbst,
    // keeping lines warm in L1), unrolled 8 lines (256 bytes) per loop.
    // Caller issues one barrier (DCFlushRange) after all ranges finish.
    static asm void storeCacheRangeNoSync(register u32 addr, register u32 len)
    {
        nofralloc
        cmplwi  r4, 0
        blelr-
        clrlwi  r5, r3, 27
        add     r4, r4, r5
        addi    r4, r4, 31
        srwi    r4, r4, 5
        srwi.   r5, r4, 3
        beq-    tail
        mtctr   r5
        li      r6, 32
        li      r7, 64
        li      r8, 96
        li      r9, 128
        li      r10, 160
        li      r11, 192
        li      r12, 224
    loop8:
        dcbst   0, r3
        dcbst   r6, r3
        dcbst   r7, r3
        dcbst   r8, r3
        dcbst   r9, r3
        dcbst   r10, r3
        dcbst   r11, r3
        dcbst   r12, r3
        addi    r3, r3, 256
        bdnz+   loop8
    tail:
        clrlwi. r4, r4, 29
        beqlr-
        mtctr   r4
    loop1:
        dcbst   0, r3
        addi    r3, r3, 32
        bdnz+   loop1
        blr
    }

    // The DOL's memcpy (0x80004338) copies bytes; nearly every segment is
    // 8-byte aligned (slots pad records to 8 bytes), so 64-bit FPR loads and
    // stores cut the memory instructions in half vs 32-bit GPR copies.
    static void copy(void* dst, const void* src, u32 n)
    {
        u32 d = reinterpret_cast<u32>(dst);
        u32 s = reinterpret_cast<u32>(src);
        if (((d | s | n) & 3) != 0)
        {
            memcpy(dst, src, n);
            return;
        }
#ifdef TM_PERF
        if (!TM_PERF_LEGACY())
#endif
        {
            if (n >= 128 && ((d ^ s) & 7) == 0)
            {
                if ((d & 7) != 0)
                {
                    *reinterpret_cast<u32*>(d) = *reinterpret_cast<const u32*>(s);
                    d += 4;
                    s += 4;
                    n -= 4;
                }
                u32 blocks = n >> 7;
                if (blocks != 0)
                {
                    copy128(reinterpret_cast<void*>(d), reinterpret_cast<const void*>(s), blocks);
                    u32 done = blocks << 7;
                    d += done;
                    s += done;
                    n -= done;
                }
            }
            if (n >= 8 && ((d | s) & 7) == 0)
            {
                double* to64 = reinterpret_cast<double*>(d);
                const double* from64 = reinterpret_cast<const double*>(s);
                u32 dwords = n >> 3;
                for (; dwords > 0; dwords--)
                {
                    *to64++ = *from64++;
                }
                d = reinterpret_cast<u32>(to64);
                s = reinterpret_cast<u32>(from64);
                n &= 7u;
            }
        }
        u32* to = reinterpret_cast<u32*>(d);
        const u32* from = reinterpret_cast<const u32*>(s);
        u32 words = n >> 2;
        for (; words >= 8; words -= 8, to += 8, from += 8)
        {
            u32 a = from[0], b = from[1], c = from[2], e = from[3];
            u32 f = from[4], g = from[5], h = from[6], i = from[7];
            to[0] = a;
            to[1] = b;
            to[2] = c;
            to[3] = e;
            to[4] = f;
            to[5] = g;
            to[6] = h;
            to[7] = i;
        }
        for (; words > 0; words--)
        {
            *to++ = *from++;
        }
    }

    static u32 mix(u32 h, u32 v)
    {
        return (h ^ v) * 16777619u;
    }

    // The slot's check: every record's address and length, and one data
    // word in kSampleWords. The headers are what the load trusts to write
    // memory with interrupts off; a stray write over the data is caught
    // when it spans a sampled word. A full pass cost more than the copy
    // itself (9 ms of a 15 ms load, Mario and Fox on Final Destination).
    enum { kSampleWords = 64 };

    static inline u32 hashPayload(u32 h, u32 bytes, const u32* data)
    {
        u32 words = (bytes + 3u) >> 2;
        u32 i = 0;
        for (; i + 3 * kSampleWords < words; i += 4 * kSampleWords)
        {
            h = ((h << 1) | (h >> 31)) + data[i];
            h = ((h << 1) | (h >> 31)) + data[i + kSampleWords];
            h = ((h << 1) | (h >> 31)) + data[i + 2 * kSampleWords];
            h = ((h << 1) | (h >> 31)) + data[i + 3 * kSampleWords];
        }
        for (; i < words; i += kSampleWords)
        {
            h = ((h << 1) | (h >> 31)) + data[i];
        }
        if (words > 0u)
        {
            h = ((h << 1) | (h >> 31)) + data[words - 1u];
        }
        return h;
    }

    static inline u32 hashRecord(u32 h, const RecordHeader& head, const u32* data)
    {
        h = ((h << 1) | (h >> 31)) + head.addr;
        h = ((h << 1) | (h >> 31)) + head.rawLen;
        h = ((h << 1) | (h >> 31)) + head.storedLen;
        h = ((h << 1) | (h >> 31)) + head.flags;
        return hashPayload(h, head.storedLen, data);
    }

    static bool overlapsExcluded(u32 lo, u32 hi)
    {
        u32 fixed = sizeof(kExcluded) / sizeof(kExcluded[0]);
        for (u32 i = 0; i < fixed + kMaxOwnExclusions; i++)
        {
            const Range& e = i < fixed ? kExcluded[i] : s_own[i - fixed];
            if (e.len != 0 && e.addr < hi && e.addr + e.len > lo)
            {
                return true;
            }
        }
        return false;
    }

    // ---- the slot writer ----------------------------------------------------

    struct Writer {
        Slot* slot;      // whose lo/hi the writer fills (NULL when measuring)
        u32 limitChunk;  // never writes at or past (limitChunk, limitPos)
        u32 limitPos;
        u32 chunk;
        u32 pos;
        u32 pendingLo;
        u32 pendingHi;
        bool overflow;
        bool measureOnly; // count bytes, copy nothing
        bool needV3Walk;  // fallback if an excluded range or 512+ free blocks hit a fighter heap
        bool legacy;
        bool usesDataBase;
        u32 bytes;
        u32 storedBytes;
        u32 segments;
        u32 checksum;
        u32 fighterFreeBytes;
        BOOL irqLevel;
        bool yieldEnabled;
        u32 sinceYield;
        u32 irqStart;
        u32 maxIrqOffTicks;
    };

    static void writerYieldCallback(void* ctx)
    {
        Writer* w = static_cast<Writer*>(ctx);
        yieldIrq(w->irqLevel, w->irqStart, w->maxIrqOffTicks);
    }

    static void copyYielded(Writer& w, void* dst, const void* src, u32 n)
    {
        if (!w.yieldEnabled)
        {
            copy(dst, src, n);
            return;
        }
        u32 done = 0;
        while (done < n)
        {
            u32 step = n - done;
            u32 budget = w.sinceYield < kIrqYieldBytes ? (kIrqYieldBytes - w.sinceYield) : kIrqYieldBytes;
            if (step > budget)
            {
                step = budget;
            }
            if (done + step < n)
            {
                step &= ~7u;
                if (step == 0)
                {
                    yieldIrq(w.irqLevel, w.irqStart, w.maxIrqOffTicks);
                    w.sinceYield = 0;
                    continue;
                }
            }
            copy(static_cast<u8*>(dst) + done, static_cast<const u8*>(src) + done, step);
            done += step;
            w.sinceYield += step;
            if (w.sinceYield >= kIrqYieldBytes)
            {
                yieldIrq(w.irqLevel, w.irqStart, w.maxIrqOffTicks);
                w.sinceYield = 0;
            }
        }
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void emitRange(Writer& w, u32 addr, u32 len, const u32* base, u8 baseIdx)
    {
        if (w.measureOnly)
        {
            w.bytes += len;
            return;
        }
        while (len > 0 && !w.overflow)
        {
            if (w.chunk >= s_chunkCount || w.chunk > w.limitChunk)
            {
                w.overflow = true;
                return;
            }
            const Chunk& c = s_chunks[w.chunk];
            u32 end = w.chunk == w.limitChunk ? w.limitPos : c.len;
            u32 room = end > w.pos ? end - w.pos : 0;
            if (room < kMinRoom)
            {
                w.slot->hi[w.chunk] = w.pos;
                w.chunk++;
                w.pos = 0;
                continue;
            }
            u32 availBytes = (room - kRecordHeader) & ~7u;
            u32 availWords = availBytes >> 2;
            RecordHeader* head = reinterpret_cast<RecordHeader*>(c.addr + w.pos);
            u32* payload = reinterpret_cast<u32*>(c.addr + w.pos + kRecordHeader);
            u32 rawBytes = 0;
            u32 storedBytes = 0;
            RecordEncoding mode = kEncRaw;
            u8 recBaseIdx = 0;

            bool canCompress = !w.legacy && ((addr | len) & 3u) == 0u && len >= 16u && availWords >= 2u;
            if (canCompress)
            {
                u32 totalWords = len >> 2;
                u32 capWords = totalWords <= availWords ? (totalWords - 1u) : availWords;
                if (capWords >= 1u)
                {
                    RleEncodeResult res = encodeWordRleBounded(
                        reinterpret_cast<const u32*>(addr), base, totalWords, payload, capWords,
                        w.yieldEnabled ? writerYieldCallback : NULL, &w, &w.sinceYield, kIrqYieldBytes);
                    if ((res.complete && res.outWords < totalWords)
                        || (!res.complete && res.inWords > 0u && res.outWords < res.inWords))
                    {
                        rawBytes = res.inWords << 2;
                        storedBytes = res.outWords << 2;
                        mode = base != NULL ? kEncDataDiffRle : kEncWordRle;
                        recBaseIdx = base != NULL ? baseIdx : 0u;
                        if (mode == kEncDataDiffRle)
                        {
                            w.usesDataBase = true;
                        }
                    }
                }
            }
            if (mode == kEncRaw)
            {
                rawBytes = len < availBytes ? len : availBytes;
                storedBytes = rawBytes;
                copyYielded(w, payload, reinterpret_cast<const void*>(addr), rawBytes);
            }

            head->addr = addr;
            head->rawLen = rawBytes;
            head->storedLen = storedBytes;
            head->flags = kRecFlagsMagic | (static_cast<u32>(recBaseIdx) << kRecBaseShift)
                          | static_cast<u32>(mode);

            u32 padded = (storedBytes + 7u) & ~7u;
            if (padded > storedBytes)
            {
                u8* tail = reinterpret_cast<u8*>(payload) + storedBytes;
                for (u32 z = 0; z < padded - storedBytes; z++)
                {
                    tail[z] = 0;
                }
            }
            w.checksum = hashRecord(w.checksum, *head, payload);
            u32 recBytes = kRecordHeader + padded;
            w.pos += recBytes;
            w.bytes += rawBytes;
            w.storedBytes += recBytes;
            w.segments++;
            addr += rawBytes;
            len -= rawBytes;
            if (base != NULL)
            {
                base += (rawBytes >> 2);
            }
        }
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static inline void emit(Writer& w, u32 addr, u32 len)
    {
        emitRange(w, addr, len, NULL, 0u);
    }

    // [lo, hi) minus the excluded ranges.
    static void emitExcluding(Writer& w, u32 lo, u32 hi)
    {
        u32 cur = lo;
        u32 fixed = sizeof(kExcluded) / sizeof(kExcluded[0]);
        while (cur < hi)
        {
            u32 next = hi;
            bool skipped = false;
            for (u32 i = 0; i < fixed + kMaxOwnExclusions; i++)
            {
                const Range& e = i < fixed ? kExcluded[i] : s_own[i - fixed];
                u32 elo = e.addr;
                u32 ehi = elo + e.len;
                if (e.len == 0)
                {
                    continue;
                }
                if (elo <= cur && cur < ehi)
                {
                    cur = ehi;
                    skipped = true;
                    break;
                }
                if (elo > cur && elo < next)
                {
                    next = elo;
                }
            }
            if (!skipped)
            {
                emit(w, cur, next - cur);
                cur = next;
            }
        }
    }

    static void flush(Writer& w)
    {
        if (w.pendingHi > w.pendingLo)
        {
            emitExcluding(w, w.pendingLo, w.pendingHi);
        }
        w.pendingLo = w.pendingHi = 0;
    }

    // Adds [addr, addr+len), joined with the previous range when they touch.
    static void add(Writer& w, u32 addr, u32 len)
    {
        if (len == 0)
        {
            return;
        }
        if (addr == w.pendingHi)
        {
            w.pendingHi += len;
            return;
        }
        flush(w);
        w.pendingLo = addr;
        w.pendingHi = addr + len;
    }

    // ---- heaps and modules ----------------------------------------------------

    // Walks one heap's blocks; with `w` adds them by its class, else only
    // checks the chain. Archive blocks of resource heaps go into *archives.
    static bool walkHeap(Writer* w, u32 id, u32 cls, u32* archives)
    {
        u32 pool = poolOf(id);
        if (pool == 0 || chunkHeap(id))
        {
            return true;
        }
        u32 start = field(pool, kPoolStart);
        u32 end = field(pool, kPoolEnd);
        if (start != pool || end <= start + kPoolObject)
        {
            return false;
        }
        game::HeapUsage usage;
#if TM_TEST_TELEMETRY
        if (cls == kClassFighterInstance && !g_probe.rulesV3 && game::heapUsage(id, usage) && usage.allocated != 0)
#else
        if (cls == kClassFighterInstance && game::heapUsage(id, usage) && usage.allocated != 0)
#endif
        {
            if (w != NULL)
            {
                add(*w, start, end - start);
                if (!overlapsExcluded(start, end) && usage.freeBlocks < 512)
                {
                    w->fighterFreeBytes += usage.freeBytes;
                }
                else
                {
                    w->needV3Walk = true;
                }
            }
            return true;
        }
        if (w != NULL)
        {
            add(*w, pool, kPoolObject);
        }
        u32 nextFree = field(field(pool, kPoolSentinel), kBlockNext);
        u32 b = start + kPoolObject;
        while (b < end)
        {
            u32 size = field(b, kBlockSize);
            if (size < kBlockHeader || (size & 0x1F) != 0 || size > end - b)
            {
                return false;
            }
            if (b == nextFree)
            {
                if (w != NULL)
                {
                    add(*w, b, kBlockHeader);
                }
                nextFree = field(b, kBlockNext);
            }
            else if (cls == kClassResource && field(b, kBlockHeader) == kArchiveMagic)
            {
                if (archives != NULL)
                {
                    *archives = mix(mix(mix(*archives, b), size), field(b, kBlockHeader + 4));
                }
            }
            else if (w != NULL)
            {
                add(*w, b, size);
            }
            b += size;
        }
        return true;
    }

    static bool sectionHolds(OSModuleInfo* m, u32 address)
    {
        OSSectionInfo* secs = reinterpret_cast<OSSectionInfo*>(m->sectionInfoOffset);
        for (u32 i = 0; i < m->numSections && i < 32; i++)
        {
            u32 lo = secs[i].offset & ~OS_SECTIONINFO_EXEC;
            if (lo != 0 && address >= lo && address < lo + secs[i].size)
            {
                return true;
            }
        }
        return false;
    }

    // Our own modules: the stub, the module this code is in, and the extra
    // module loaded next to it (ids follow the stub's: match, menu, extra;
    // the Makefile's *_ID).
    static bool ours(OSModuleInfo* m)
    {
        return (m->id >= TM_STUB_MODULE_ID && m->id <= TM_STUB_MODULE_ID + 3)
               || sectionHolds(m, reinterpret_cast<u32>(&s_net));
    }

    static int findDataSlice(u32 modId, u32 addr, u32 len)
    {
        for (u32 i = 0; i < s_dataBaseCount; i++)
        {
            if (s_net->dataBase[i].modId == modId && s_net->dataBase[i].addr == addr && s_net->dataBase[i].len == len)
            {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static bool validRamSpan(u32 addr, u32 bytes)
    {
        return game::isRamSpan(addr, bytes);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // The data sections (.data and .bss: sections 5 and 6) of every loaded
    // module but ours; `layout` collects where they are.
    static void walkModules(Writer* w, u32* layout)
    {
        OSModuleInfo* m = *kModuleHead;
        for (u32 count = 0; game::isRam(m) && count < 64; count++)
        {
            if (!ours(m) && game::isRam(reinterpret_cast<void*>(m->sectionInfoOffset)))
            {
                OSSectionInfo* secs = reinterpret_cast<OSSectionInfo*>(m->sectionInfoOffset);
                for (u32 i = 5; i <= 6 && i < m->numSections; i++)
                {
                    u32 off = secs[i].offset;
                    if ((off & OS_SECTIONINFO_EXEC) == 0 && secs[i].size != 0 &&
                        validRamSpan(off, secs[i].size))
                    {
                        if (w != NULL)
                        {
                            int si = (i == 5 && !w->measureOnly && !w->legacy && s_dataBaseCount > 0)
                                         ? findDataSlice(m->id, off, secs[i].size)
                                         : -1;
                            if (si >= 0 && !overlapsExcluded(off, off + secs[i].size))
                            {
                                flush(*w);
                                const u32* base = reinterpret_cast<const u32*>(s_chunks[0].addr + s_net->dataBase[si].bufOff);
                                emitRange(*w, off, secs[i].size, base, static_cast<u8>(si));
                            }
                            else
                            {
                                add(*w, off, secs[i].size);
                            }
                        }
                        if (layout != NULL)
                        {
                            *layout = mix(mix(mix(*layout, m->id), off), secs[i].size);
                        }
                    }
                }
            }
            m = m->link.next;
        }
    }

    // Shared heap/module/exclusion walk used by both fingerprint() and walkAll().
    static bool walkHeapsAndModules(Writer* w, u32* layout, u32* archives)
    {
        if (layout != NULL)
        {
            *layout = 2166136261u;
        }
        if (archives != NULL)
        {
            *archives = 2166136261u;
        }
        for (u32 r = 0; r < kRuleCount; r++)
        {
            u32 id = kRules[r].id;
            u32 cls = kRules[r].cls;
            if (layout != NULL)
            {
                u32 pool = poolOf(id);
                if (pool != 0 && !chunkHeap(id))
                {
                    *layout = mix(mix(mix(*layout, id), pool), field(pool, kPoolEnd));
                }
            }
            if (!walkHeap(w, id, cls, cls == kClassResource ? archives : NULL))
            {
                return false;
            }
        }
        walkModules(w, layout);
        // Our own buffers inside heaps of the set (slot 1: extra in
        // PokemonResource) must match across save/load. Slot 0 lives in
        // FighterTechqniq (not in kRules) so lazy Recording alloc/free
        // never invalidates existing quick savestates.
        if (layout != NULL)
        {
            for (u32 i = 1; i < kMaxOwnExclusions; i++)
            {
                *layout = mix(mix(*layout, s_own[i].addr), s_own[i].len);
            }
        }
        return true;
    }

    // Where the set's heaps and modules are, and the resource heaps' files.
    static bool fingerprint(u32& layout, u32& archives)
    {
        return walkHeapsAndModules(NULL, &layout, &archives);
    }

    static bool walkAll(Writer& w, u32* layout, u32* archives)
    {
        if (!walkHeapsAndModules(&w, layout, archives))
        {
            return false;
        }
        // Finish Tier 1 bulk heaps/modules, then enter the short atomic kFixed tail.
        flush(w);
        if (!w.measureOnly)
        {
            if (w.yieldEnabled && w.sinceYield > 0)
            {
                yieldIrq(w.irqLevel, w.irqStart, w.maxIrqOffTicks);
                w.sinceYield = 0;
            }
            w.yieldEnabled = false;
            if (w.slot != NULL)
            {
                w.slot->tailChunk = w.chunk;
                w.slot->tailPos = w.pos;
            }
        }
        for (u32 i = 0; i < kFixedCount; i++)
        {
            u32 addr = resolvedFixedAddr(kFixedAddr[i]);
            if (addr != 0u)
            {
                add(w, addr, kFixedLen[i]);
            }
        }
        flush(w);
        return true;
    }

    // ---- match identity ------------------------------------------------------

    // Stage kind and each player's character, state (human, CPU, none) and
    // costume, as the menus handed them to the match.
    static bool readSetup(u8* out)
    {
        GameGlobal* global = g_GameGlobal;
        if (!game::isRam(global) || !game::isRam(global->m_modeMelee))
        {
            return false;
        }
        u32 mode = reinterpret_cast<u32>(global->m_modeMelee);
        out[0] = *reinterpret_cast<const u8*>(mode + kModeStage);
        out[1] = *reinterpret_cast<const u8*>(mode + kModeStage + 1);
        for (u32 i = 0; i < kPlayers; i++)
        {
            const u8* p = reinterpret_cast<const u8*>(mode + kModePlayers + kModePlayerSize * i);
            out[2 + 3 * i] = p[0];
            out[3 + 3 * i] = p[1];
            out[4 + 3 * i] = p[5];
        }
        return true;
    }

    static bool sameSetup(const u8* a, const u8* b)
    {
        for (u32 i = 0; i < static_cast<u32>(kPlayers * 3 + 2); i++)
        {
            if (a[i] != b[i])
            {
                return false;
            }
        }
        return true;
    }

    // ---- the copy ------------------------------------------------------------

    // Waits for the GPU to finish what it may still read; sleeps on the
    // draw-done interrupt. The game's frame-buffer copy (fn_80023AE4) also
    // passes 0x80023D90 to GXSetDrawDoneCallback (0x80023BA8) when its
    // object's +0x74 flag is set; the callback variable (r13 -0x3B5C) read
    // 0 (measured; point in the frame not recorded).
    static void waitGpuIdle()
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
    static void ensureDataBaseline(bool legacy)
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
            if (!ours(m) && game::isRam(reinterpret_cast<void*>(m->sectionInfoOffset)))
            {
                OSSectionInfo* secs = reinterpret_cast<OSSectionInfo*>(m->sectionInfoOffset);
                if (5 < m->numSections)
                {
                    u32 off = secs[5].offset;
                    u32 sz = secs[5].size;
                    if ((off & OS_SECTIONINFO_EXEC) == 0 && sz >= kMinDataBaseSliceBytes && ((off | sz) & 3u) == 0u
                        && validRamSpan(off, sz) && !overlapsExcluded(off, off + sz))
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
    static bool checkSlot(const Slot& slot, u32& sum)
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
                    || !validRamSpan(head->addr, rawLen))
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
    static u32 checksumSlot(const Slot& slot)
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
            if (poolOf(heapId) == 0 || !game::isRam(g_HeapInfos[heapId].m_name)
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

    static bool hasChunkHeap(u8 heapId)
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
    static bool takeBuffers()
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
    static bool firstOf(const Slot& slot, u32& chunk, u32& pos)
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
    static bool write(Slot& slot, u32 chunk, u32 pos, u32 limitChunk, u32 limitPos, bool legacy, Writer& w,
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
        u32 dstC = 0;
        u32 dstPos = s_baseEndPos;
        for (u32 idx = 0; idx < count; idx++)
        {
            Slot& slot = s_net->slot[order[idx]];
            u32 newLo[kMaxChunks];
            u32 newHi[kMaxChunks];
            for (u32 c = 0; c < kMaxChunks; c++)
            {
                newLo[c] = 0;
                newHi[c] = 0;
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
                    dstPos += recTotal;
                    newHi[dstC] = dstPos;
                    srcPos += recTotal;
                }
            }
            for (u32 c = 0; c < kMaxChunks; c++)
            {
                slot.lo[c] = newLo[c];
                slot.hi[c] = newHi[c];
            }
            slot.tailChunk = newTailChunk;
            slot.tailPos = newTailPos;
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

    static bool placeAndWrite(int which, bool legacy, bool allowEvict, Writer& w, bool& walked, u32* layout,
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
                if (anyValidSlot())
                {
                    compactSlots(tc, tp);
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

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static const SndGroupEntry* liveSndEntries()
    {
        const void* sys = *reinterpret_cast<const void* const*>(addrs::dol::kSndSystemPtr);
        if (!game::isRam(sys))
        {
            return NULL;
        }
        const SndGroupEntry* entries = reinterpret_cast<const SndGroupEntry*>(game::wordAt(sys, 0x2D0));
        return game::isRam(entries) ? entries : NULL;
    }

    static void captureSoundState(Slot& slot)
    {
        slot.sndArcCount = 0;
        slot.dynSndGroupCount = 0;
        slot.sndArcOverflow = false;
        slot.hasSndSnapshot = false;
        const SndGroupEntry* entries = liveSndEntries();
        if (entries == NULL)
        {
            return;
        }
        slot.dynSndGroupCount = countDynSndGroups(entries);
        itManager* mgr = itManager::getInstance();
        if (game::isRam(mgr))
        {
            soArrayListUnit<itArchive*, s8>* units = mgr->m_itArchiveArrayList.getUnits();
            if (game::isRam(units))
            {
                for (u32 i = 0; i < 128u; i++)
                {
                    if (!units[i].m_inUse)
                    {
                        continue;
                    }
                    itArchive* arc = units[i].m_element;
                    if (!game::isRam(arc))
                    {
                        continue;
                    }
                    u32 arcAddr = reinterpret_cast<u32>(arc);
                    u32 sg = field(arcAddr, 0x1Cu);
                    if (sg == 0xFFFFFFFFu)
                    {
                        continue;
                    }
                    s32 h = static_cast<s32>(field(arcAddr, 0x20u));
                    if (slot.sndArcCount >= kMaxSavedSndArcs)
                    {
                        slot.sndArcOverflow = true;
                        break;
                    }
                    SavedSndArc& out = slot.sndArcs[slot.sndArcCount++];
                    out.arcAddr = arcAddr;
                    out.sndGroup = sg;
                    out.handle = h;
                }
            }
        }
        slot.hasSndSnapshot = true;
    }

    // Patches restored owner itArchive::m_32 (+0x20) handles in place before
    // the final DCFlushRange sync barrier; returns bitmask of patched entries.
    static u32 applySoundHandlePatches(const Slot& slot, const s32* resolvedHandles, bool legacyFlush)
    {
        if (!slot.hasSndSnapshot)
        {
            return 0u;
        }
        u32 patchedMask = 0u;
        for (u8 k = 0; k < slot.sndArcCount; k++)
        {
            const SavedSndArc& a = slot.sndArcs[k];
            if (a.handle < 0 || resolvedHandles[k] == a.handle)
            {
                continue;
            }
            if (!game::isRam(reinterpret_cast<void*>(a.arcAddr)))
            {
                continue;
            }
            if (field(a.arcAddr, 0x1Cu) != a.sndGroup || static_cast<s32>(field(a.arcAddr, 0x20u)) != a.handle)
            {
                continue;
            }
            *reinterpret_cast<s32*>(a.arcAddr + 0x20u) = resolvedHandles[k];
            if (legacyFlush)
            {
                DCFlushRange(reinterpret_cast<void*>((a.arcAddr + 0x20u) & ~0x1Fu), 0x20);
            }
            else
            {
                storeCacheRangeNoSync(a.arcAddr + 0x20u, 4u);
            }
            patchedMask |= (1u << k);
        }
        return patchedMask;
    }

    static void logSoundHandlePatches(const Slot& slot, const s32* resolvedHandles, u32 patchedMask)
    {
        for (u8 k = 0; k < slot.sndArcCount; k++)
        {
            if ((patchedMask & (1u << k)) != 0u)
            {
                TM_LOG("savestate: reconciled itArchive %08x sndGroup %u handle %08x -> %08x\n",
                       slot.sndArcs[k].arcAddr, slot.sndArcs[k].sndGroup,
                       static_cast<u32>(slot.sndArcs[k].handle), static_cast<u32>(resolvedHandles[k]));
            }
        }
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // Places slot `which` into the largest free gap (compacting if fragmented);
    // recording capture may evict quick slots if room is tight, while quick
    // captures never evict recording or other user-saved quick slots.
    Result capture(int which, u32 loopPass, bool allowEvict)
    {
        TM_PERF_SCOPE(kSaveCapture);
        if (which < 0 || which >= kSlotCount)
        {
            return kErrWalk;
        }
        if (!takeBuffers())
        {
            return kErrNoRoom;
        }
        Slot& slot = s_net->slot[which];
        SlotInfo& info = s_net->info[which];
        s_droppedMask = 0;
        slot.valid = false;
        info.valid = false;
        u8 setup[sizeof(slot.setup)];
        u32 layout = 0, archives = 0;
        if (!readSetup(setup))
        {
            return kErrWalk;
        }
        bool legacy = TM_PERF_LEGACY();
        if (legacy)
        {
            bool fpOk;
            {
                TM_PERF_SCOPE(kSaveFingerprint);
                fpOk = fingerprint(layout, archives);
            }
            if (!fpOk)
            {
                return kErrWalk;
            }
        }
        {
            TM_PERF_SCOPE(kSaveWaitGpu);
            waitGpuIdle();
        }
        ensureDataBaseline(legacy);
        captureSoundState(slot);
        Writer w;
        bool walked = true;
        bool ok = false;
        u32 t0 = OSGetTick();
        {
            TM_PERF_SCOPE(kSaveWrite);
            ok = placeAndWrite(which, legacy, allowEvict, w, walked, &layout, &archives);
        }
        u32 t1 = OSGetTick();
        if (!walked)
        {
            return kErrWalk;
        }
        if (!ok)
        {
            return kErrTooBig;
        }
        if (legacy)
        {
            TM_PERF_SCOPE(kSaveCheck);
#ifdef TM_PERF
            slot.checksum = checksumSlot(slot);
#else
            checkSlot(slot, slot.checksum);
#endif
        }
        else
        {
            slot.checksum = w.checksum;
        }
        slot.layout = layout;
        slot.archives = archives;
        for (u32 i = 0; i < sizeof(setup); i++)
        {
            slot.setup[i] = setup[i];
        }
        slot.valid = true;
        if (w.storedBytes > s_maxObservedSlotBytes)
        {
            s_maxObservedSlotBytes = w.storedBytes;
        }
        u32 setBytesV3 = w.bytes - w.fighterFreeBytes;
        if (legacy || w.needV3Walk)
        {
            // Fallback or legacy measurement walk for setBytesV3.
            Writer m = {NULL, 0, 0, 0, 0, 0, 0, false, true, false, false, false, 0, 0, 0, 0, 0, 0, false, 0, 0, 0};
            {
                TM_PERF_SCOPE(kSaveMeasureV3);
                for (u32 r = 0; r < kRuleCount; r++)
                {
                    walkHeap(&m, kRules[r].id,
                             kRules[r].cls == kClassFighterInstance ? kClassGameplay : kRules[r].cls, NULL);
                }
                walkModules(&m, NULL);
                for (u32 i = 0; i < kFixedCount; i++)
                {
                    u32 addr = resolvedFixedAddr(kFixedAddr[i]);
                    if (addr != 0u)
                    {
                        add(m, addr, kFixedLen[i]);
                    }
                }
                flush(m);
            }
            setBytesV3 = m.bytes;
        }
        info.valid = true;
        info.frame = *kGameFrame;
        info.loopPass = loopPass;
        info.bytes = w.bytes;
        info.storedBytes = w.storedBytes;
        info.segments = w.segments;
        info.setBytesV3 = setBytesV3;
        info.saveTicks = t1 - t0;
#ifdef TM_PERF
        info.saveMaxIrqOffTicks = w.maxIrqOffTicks;
        perf::add(perf::kSaveMaxIrqOff, w.maxIrqOffTicks);
#endif
        return kOk;
    }

    struct RestoreCtx {
        BOOL level;
        bool legacyFlush;
        bool inAtomicTail;
        u32 irqStart;
        u32 maxIrqOff;
        u32 sinceYield;
#ifdef TM_PERF
        u32 copyTicks;
        u32 flushTicks;
        u32 yieldTicks;
#endif
    };

    static void restoreTileCallback(void* ctx, u32* tileDst, u32 tileWords, bool dirty)
    {
        RestoreCtx* r = static_cast<RestoreCtx*>(ctx);
        u32 tileBytes = tileWords << 2;
        if (dirty)
        {
#ifdef TM_PERF
            u32 st0 = OSGetTick();
#endif
            if (r->legacyFlush)
            {
                DCFlushRange(tileDst, tileBytes);
            }
            else
            {
                storeCacheRangeNoSync(reinterpret_cast<u32>(tileDst), tileBytes);
            }
#ifdef TM_PERF
            r->flushTicks += OSGetTick() - st0;
#endif
        }
        if (!r->inAtomicTail)
        {
            r->sinceYield += tileBytes;
            if (r->sinceYield >= kIrqYieldBytes)
            {
#ifdef TM_PERF
                u32 yt0 = OSGetTick();
#endif
                yieldIrq(r->level, r->irqStart, r->maxIrqOff);
#ifdef TM_PERF
                r->yieldTicks += OSGetTick() - yt0;
#endif
                r->sinceYield = 0;
            }
        }
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void restoreRecord(const RecordHeader& head, const u32* payload, RestoreCtx& r)
    {
        u32 mode = head.flags & kRecModeMask;
        u32 addr = head.addr;
        u32 n = head.rawLen;
        if (mode == kEncWordRle || mode == kEncDataDiffRle)
        {
            const u32* base = NULL;
            if (mode == kEncDataDiffRle)
            {
                u32 baseIdx = (head.flags & kRecBaseMask) >> kRecBaseShift;
                const DataSlice& sl = s_net->dataBase[baseIdx];
                base = reinterpret_cast<const u32*>(s_chunks[0].addr + sl.bufOff + (addr - sl.addr));
            }
#ifdef TM_PERF
            u32 d0 = OSGetTick();
            u32 f0 = r.flushTicks;
            u32 y0 = r.yieldTicks;
#endif
            decodeWordRleTiled(payload, head.storedLen >> 2, reinterpret_cast<u32*>(addr), base, n >> 2,
                               kRestoreTileBytes >> 2, restoreTileCallback, &r, copy);
#ifdef TM_PERF
            u32 elapsed = OSGetTick() - d0;
            u32 nonCopy = (r.flushTicks - f0) + (r.yieldTicks - y0);
            r.copyTicks += elapsed > nonCopy ? (elapsed - nonCopy) : 0u;
#endif
            return;
        }
        const u8* src = reinterpret_cast<const u8*>(payload);
        if (r.legacyFlush)
        {
#ifdef TM_PERF
            u32 st0 = OSGetTick();
#endif
            copy(reinterpret_cast<void*>(addr), src, n);
#ifdef TM_PERF
            u32 st1 = OSGetTick();
#endif
            DCFlushRange(reinterpret_cast<void*>(addr), n);
#ifdef TM_PERF
            u32 st2 = OSGetTick();
            r.copyTicks += st1 - st0;
            r.flushTicks += st2 - st1;
#endif
            return;
        }
        // Tile bulk Tier 1 segments into 16 KiB L1-hot copy+dcbst
        // chunks and yield IRQs every 64 KiB; hold interrupts off
        // uninterrupted only across the short kFixed atomic tail.
        u32 done = 0;
        while (done < n)
        {
            u32 tile = n - done;
            if (!r.inAtomicTail && tile > kRestoreTileBytes)
            {
                tile = kRestoreTileBytes;
            }
            if (done + tile < n && (tile & 7u) != 0u)
            {
                tile &= ~7u;
                if (tile == 0)
                {
                    tile = n - done;
                }
            }
            u32 tileAddr = addr + done;
#ifdef TM_PERF
            u32 st0 = OSGetTick();
#endif
            copy(reinterpret_cast<void*>(tileAddr), src + done, tile);
#ifdef TM_PERF
            u32 st1 = OSGetTick();
#endif
            storeCacheRangeNoSync(tileAddr, tile);
#ifdef TM_PERF
            u32 st2 = OSGetTick();
            r.copyTicks += st1 - st0;
            r.flushTicks += st2 - st1;
#endif
            done += tile;
            if (!r.inAtomicTail)
            {
                r.sinceYield += tile;
                if (r.sinceYield >= kIrqYieldBytes)
                {
                    yieldIrq(r.level, r.irqStart, r.maxIrqOff);
                    r.sinceYield = 0;
                }
            }
        }
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    Result restore(int which, void (*beforeCopy)())
    {
        TM_PERF_SCOPE(kLoadRestore);
        if (s_net == NULL || which < 0 || which >= kSlotCount)
        {
            return kErrEmpty;
        }
        Slot& slot = s_net->slot[which];
        SlotInfo& info = s_net->info[which];
        if (!slot.valid)
        {
            return kErrEmpty;
        }
        u8 setup[sizeof(slot.setup)];
        if (!readSetup(setup) || !sameSetup(setup, slot.setup))
        {
            return kErrMatch;
        }
        u32 layout, archives;
        bool fpOk;
        {
            TM_PERF_SCOPE(kLoadFingerprint);
            fpOk = fingerprint(layout, archives);
        }
        if (!fpOk)
        {
            return kErrWalk;
        }
        if (layout != slot.layout)
        {
            return kErrLayout;
        }
        if (archives != slot.archives)
        {
            return kErrResources;
        }
        s32 resolvedHandles[kMaxSavedSndArcs];
        if (slot.hasSndSnapshot)
        {
            const SndGroupEntry* entries = liveSndEntries();
            if (!resolveSndArcHandles(entries, slot.dynSndGroupCount, slot.sndArcs, slot.sndArcCount,
                                      slot.sndArcOverflow, resolvedHandles))
            {
                return kErrResources;
            }
        }
        u32 c0 = OSGetTick();
        u32 sum = 0;
        bool whole;
        {
            TM_PERF_SCOPE(kLoadCheck);
            whole = checkSlot(slot, sum);
#ifdef TM_PERF
            if (TM_PERF_LEGACY())
            {
                sum = checksumSlot(slot);
                whole = true;
            }
#endif
        }
        info.checkTicks = OSGetTick() - c0;
        if (!whole || sum != slot.checksum)
        {
            invalidate(which);
            return kErrChecksum;
        }
        {
            TM_PERF_SCOPE(kLoadWaitGpu);
            waitGpuIdle();
        }
        if (beforeCopy != NULL)
        {
            beforeCopy();
        }
        kOSDisableScheduler();
        RestoreCtx r;
        r.level = OSDisableInterrupts();
        r.legacyFlush = TM_PERF_LEGACY();
        r.inAtomicTail = r.legacyFlush;
        r.irqStart = 0;
        r.maxIrqOff = 0;
        r.sinceYield = 0;
#ifdef TM_PERF
        r.copyTicks = 0;
        r.flushTicks = 0;
        r.yieldTicks = 0;
        r.irqStart = OSGetTick();
#endif
        u32 t0 = OSGetTick();
        for (u32 c = 0; c < s_chunkCount; c++)
        {
            u32 pos = slot.lo[c];
            while (pos + kRecordHeader <= slot.hi[c])
            {
                if (!r.inAtomicTail && (c > slot.tailChunk || (c == slot.tailChunk && pos >= slot.tailPos)))
                {
                    if (r.sinceYield > 0)
                    {
                        yieldIrq(r.level, r.irqStart, r.maxIrqOff);
                        r.sinceYield = 0;
                    }
                    r.inAtomicTail = true;
                }
                const RecordHeader* head = reinterpret_cast<const RecordHeader*>(s_chunks[c].addr + pos);
                const u32* payload = reinterpret_cast<const u32*>(s_chunks[c].addr + pos + kRecordHeader);
                restoreRecord(*head, payload, r);
                pos += kRecordHeader + ((head->storedLen + 7u) & ~7u);
            }
        }
        u32 sndPatchedMask = applySoundHandlePatches(slot, resolvedHandles, r.legacyFlush);
        if (!r.legacyFlush)
        {
#ifdef TM_PERF
            u32 st0 = OSGetTick();
#endif
            // One Revolution OS cache sync barrier (dcbf + sc) after all dcbst ranges.
            u32 syncAddr = s_trissAddr != 0u ? s_trissAddr : kFixedAddr[0];
            DCFlushRange(reinterpret_cast<void*>(syncAddr & ~0x1Fu), 0x20);
#ifdef TM_PERF
            r.flushTicks += OSGetTick() - st0;
#endif
        }
        if (s_trissAddr != 0u)
        {
            ICInvalidateRange(reinterpret_cast<void*>(s_trissAddr & ~0x1Fu), 0x20);
        }
        u32 t1 = OSGetTick();
#ifdef TM_PERF
        u32 tailDelta = t1 - r.irqStart;
        if (tailDelta > r.maxIrqOff)
        {
            r.maxIrqOff = tailDelta;
        }
#endif
        OSRestoreInterrupts(r.level);
        kOSEnableScheduler();
        if (sndPatchedMask != 0u)
        {
            logSoundHandlePatches(slot, resolvedHandles, sndPatchedMask);
        }
#ifdef TM_PERF
        info.loadMaxIrqOffTicks = r.maxIrqOff;
        perf::add(perf::kLoadCopy, r.copyTicks);
        perf::add(perf::kLoadFlush, r.flushTicks);
        perf::add(perf::kLoadMaxIrqOff, r.maxIrqOff);
#endif
        // Vertex and texture caches may hold what the GPU read before.
        GXInvalidateVtxCache();
        GXInvalidateTexAll();
        info.loadTicks = t1 - t0;
        return kOk;
    }

    void release()
    {
        for (u32 i = 0; i < s_chunkCount; i++)
        {
            if (s_chunks[i].exclSlot < kMaxOwnExclusions)
            {
                setOwnExclusionAt(s_chunks[i].exclSlot, 0, 0);
            }
            gfHeapManager::free(reinterpret_cast<void*>(s_chunks[i].addr));
            s_chunks[i].addr = 0;
            s_chunks[i].len = 0;
            s_chunks[i].heapId = 0;
            s_chunks[i].exclusiveHeap = false;
            s_chunks[i].exclSlot = kNoExclSlot;
        }
        s_chunkCount = 0;
        s_dataBaseCount = 0;
        s_baseEndPos = 0;
        s_dataBaseChecksum = 0;
        s_dataBaseGen++;
        s_maxObservedSlotBytes = 0;
        s_droppedMask = 0;
        if (s_net != NULL)
        {
            gfHeapManager::free(s_net);
            s_net = NULL;
        }
    }

    bool holdingBuffers()
    {
        return s_chunkCount != 0;
    }

    bool holdingFighter3Chunks()
    {
        return hasChunkHeap(static_cast<u8>(Heaps::Fighter3Resource))
               || hasChunkHeap(static_cast<u8>(Heaps::Fighter3Resource2));
    }

    const SlotInfo& slotInfo(int which)
    {
        return (s_net != NULL && which >= 0 && which < kSlotCount) ? s_net->info[which] : s_emptyInfo;
    }

    const char* resultText(Result r)
    {
        static const char kText[] =
            "ok\0no free heap for the state\0state too large\0heap walk failed\0no state saved\0"
            "saved in another match\0memory layout changed\0files loaded since the save\0"
            "state memory overwritten\0";
        if (r >= kResultCount)
        {
            return "?";
        }
        const char* p = kText;
        for (int i = 0; i < r; i++)
        {
            while (*p++ != '\0') {}
        }
        return p;
    }

#if TM_TEST_TELEMETRY
    u32 usageHash()
    {
        u32 h = 2166136261u;
        for (u32 r = 0; r < kRuleCount; r++)
        {
            game::HeapUsage usage;
            if (!chunkHeap(kRules[r].id) && game::heapUsage(kRules[r].id, usage))
            {
                h = mix(mix(h, usage.allocated), usage.used);
            }
        }
        return h;
    }

    u32 fighterHeapHash()
    {
        u32 h = 2166136261u;
        for (u32 r = 0; r < kRuleCount; r++)
        {
            game::HeapUsage usage;
            if (kRules[r].cls == kClassFighterInstance && game::heapUsage(kRules[r].id, usage) && usage.allocated != 0)
            {
                const u32* p = reinterpret_cast<const u32*>(usage.start);
                const u32* e = reinterpret_cast<const u32*>(usage.end);
                for (; p < e; p++)
                {
                    h = mix(h, *p);
                }
            }
        }
        return h;
    }
#endif

#ifdef TM_PERF
    // A counted loop of one instruction (bdnz) per pass.
    static asm void spin(register u32 n)
    {
        nofralloc
        mtctr r3
    loop:
        bdnz loop
        blr
    }

    void perfDamageSlot(u32 how)
    {
        if (s_net == NULL)
        {
            TM_LOG("perf: damage: no quick state\n");
            return;
        }
        const Slot& slot = s_net->slot[kSlotQuick];
        u32 c = 0;
        u32 pos = 0;
        if (!slot.valid || !firstOf(slot, c, pos))
        {
            TM_LOG("perf: damage: no quick state\n");
            return;
        }
        u32* head = reinterpret_cast<u32*>(s_chunks[c].addr + pos);
        if (how == 1)
        {
            head[2] = 0x7FFFFFF0;
        }
        else if (head[2] >= 4u)
        {
            head[4] ^= 1;
        }
        else
        {
            head[3] ^= 1;
        }
        TM_LOG("perf: damage: quick state's slot, kind %u, at %08x\n", how, head);
    }

    void perfCalibrate()
    {
        if (s_chunkCount == 0 || s_chunks[0].len < 0x400000)
        {
            TM_LOG("perf: calibrate: no slot buffers (save a state first)\n");
            return;
        }
        u8* p = reinterpret_cast<u8*>(s_chunks[0].addr);
        u32 t[10];
        u32 t0 = OSGetTick();
        spin(1000000);
        t[0] = OSGetTick() - t0;
        static const u32 kSizes[3] = {0x4000, 0x100000, 0x400000};
        for (u32 i = 0; i < 3; i++)
        {
            t0 = OSGetTick();
            copy(p, p, kSizes[i]);
            t[1 + i] = OSGetTick() - t0;
        }
        t0 = OSGetTick();
        memcpy(p, p, 0x100000);
        t[4] = OSGetTick() - t0;
        Slot probe;
        probe.lo[0] = 0;
        probe.hi[0] = 0x100000;
        for (u32 c = 1; c < kMaxChunks; c++)
        {
            probe.lo[c] = 0;
            probe.hi[c] = 0;
        }
        t0 = OSGetTick();
        u32 sum = checksumSlot(probe);
        t[5] = OSGetTick() - t0;
        t0 = OSGetTick();
        if (TM_PERF_LEGACY())
        {
            DCFlushRange(p, 0x100000);
        }
        else
        {
            storeCacheRangeNoSync(reinterpret_cast<u32>(p), 0x100000);
            DCFlushRange(p, 0x20);
        }
        t[6] = OSGetTick() - t0;
        t0 = OSGetTick();
        TM_LOG("perf: calibrate: a log line of %u characters\n", 40);
        t[7] = OSGetTick() - t0;
        t0 = OSGetTick();
        TM_LOG("perf: calibrate: a formatted line %d %u %08x %.2f\n", -5, 123456u, sum, 1.5f);
        t[8] = OSGetTick() - t0;
        TM_LOG("perf: calibrate ticks: spin1M=%u copy16K=%u copy1M=%u copy4M=%u memcpy1M=%u checksum1M=%u "
               "flush1M=%u log=%u logfmt=%u bus=%u\n",
               t[0], t[1], t[2], t[3], t[4], t[5], t[6], t[7], t[8], OS_BUS_CLOCK_SPEED);
    }
#endif

    bool layoutKnown()
    {
        bool hasFpc = game::code_probe::hasFpcRsbe();
        s_laRegionAddr = game::code_probe::resolveLaRegion();
        bool hasAis = s_laRegionAddr != 0u;
        if (!hasFpc || !hasAis)
        {
            TM_LOG("savestate: core P+ codeset signatures missing (fpc=%d ais=%d); savestates off\n",
                   hasFpc ? 1 : 0, hasAis ? 1 : 0);
            return false;
        }
        s_trissAddr = game::code_probe::resolveTrissCodeWord();
        s_holdStartAddr = game::code_probe::resolveHoldStartScratch();
        if (s_trissAddr == 0u || s_holdStartAddr == 0u)
        {
            TM_LOG("savestate: optional hooks absent (triss=%08x holdStart=%08x); omitting those ranges\n",
                   s_trissAddr, s_holdStartAddr);
        }
        for (u32 r = 0; r < kRuleCount; r++)
        {
            u32 id = kRules[r].id;
            if (poolOf(id) != 0 && (!game::isRam(g_HeapInfos[id].m_name)
                                    || fnv1aStr(g_HeapInfos[id].m_name) != kRuleNameHashes[r]))
            {
                TM_LOG("savestate: heap %u name mismatch (%08x); savestates off\n", id, kRuleNameHashes[r]);
                return false;
            }
        }
        return true;
    }
}
}
