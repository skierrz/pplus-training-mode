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
#include "shared/version.h"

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

    namespace snap_detail {
        Chunk s_chunks[kMaxChunks];
        u32 s_chunkCount = 0;
        SnapshotNet* s_net = NULL;
        Range s_own[kMaxOwnExclusions];
        u8 s_droppedMask = 0;
        u32 s_dataBaseCount = 0;
        u32 s_baseEndPos = 0;
        u32 s_dataBaseGen = 0;
        u32 s_dataBaseChecksum = 0;
        u32 s_maxObservedSlotBytes = 0;
    }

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
        0x140, 0x740, 0x280, 0x80, 0x20, 0x20, 0x2200
    };
    enum { kFixedCount = sizeof(kFixedAddr) / sizeof(kFixedAddr[0]) };
    TM_STATIC_ASSERT(kFixedCount == sizeof(kFixedLen) / sizeof(kFixedLen[0]), tm_fixed_lens_match);

    // Inside the ranges above but never copied: the four ranges the newest
    // of Brawl Online's lists (gp-v29.json) excludes. kIdleAudioScratch is
    // capped at 0x20 B (IdleAudioFade.asm uses 0x805A7400..0x805A7414 only),
    // leaving 0x805A7420..0x805A9400 (FPC/RSBE/SDHC/community scratch) untouched.
    static const Range kExcluded[] = {
        {addrs::dol::kGxFifoTail, 0x20},        // GX FIFO ring tail
        {addrs::dol::kThreadStackBottom, 0x20}, // a thread stack's bottom
        {addrs::dol::kNw4rEfStrategies, 0x578}, // nw4r::ef draw strategies
        {addrs::dol::kFbSlotBookkeeping, 0x20}  // frame buffer slot bookkeeping
    };
    TM_STATIC_ASSERT(sizeof(kExcluded) / sizeof(kExcluded[0]) <= kMaxExcluded, tm_excluded_fit);

    // RSBE01 rev 2 Revolution OS scheduler lock: hardware ISRs (AI/AX audio
    // DMA, VI, SI, IOS IPC) still fire during 64 KiB IRQ yields, while no
    // OSThread (such as gfPadSystem) can preempt and touch half-copied heaps.
    static s32 (*const kOSDisableScheduler)() = reinterpret_cast<s32 (*)()>(addrs::os::kOSDisableScheduler);
    static s32 (*const kOSEnableScheduler)() = reinterpret_cast<s32 (*)()>(addrs::os::kOSEnableScheduler);


    static SlotInfo s_emptyInfo;
    bool snap_detail::ensureNet()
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

    u32 snap_detail::fnv1aStr(const char* s)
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
    asm void snap_detail::storeCacheRangeNoSync(register u32 addr, register u32 len)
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
    void snap_detail::copy(void* dst, const void* src, u32 n)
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

    u32 snap_detail::hashPayload(u32 h, u32 bytes, const u32* data)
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

    u32 snap_detail::hashRecord(u32 h, const RecordHeader& head, const u32* data)
    {
        h = ((h << 1) | (h >> 31)) + head.addr;
        h = ((h << 1) | (h >> 31)) + head.rawLen;
        h = ((h << 1) | (h >> 31)) + head.storedLen;
        h = ((h << 1) | (h >> 31)) + head.flags;
        return hashPayload(h, head.storedLen, data);
    }


    bool snap_detail::overlapsExcluded(u32 lo, u32 hi)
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


    static void writerYieldCallback(void* ctx)
    {
        Writer* w = static_cast<Writer*>(ctx);
        yieldIrq(w->irqLevel, w->irqStart, w->maxIrqOffTicks);
    }

    void snap_detail::copyYielded(Writer& w, void* dst, const void* src, u32 n)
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
        if (start != pool || end <= start + kPoolObject || !game::isRamSpan(start, end - start))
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
        u32 sentinel = field(pool, kPoolSentinel);
        if (!game::isRamSpan(sentinel, kBlockNext + 4u))
        {
            return false;
        }
        u32 nextFree = field(sentinel, kBlockNext);
        u32 b = start + kPoolObject;
        while (b < end)
        {
            u32 size = field(b, kBlockSize);
            if (size < kBlockHeader || (size & 0x1F) != 0 || size > end - b)
            {
                // Some community modpacks (e.g. Project REX's expanded SFX
                // table in Heaps::System) slightly overrun a permanent boot
                // allocation into an adjacent never-freed header. For gameplay
                // heaps (<= 1 MiB tail), fall back to copying [b, end) whole;
                // resource heaps still fail closed so archive hashes stay exact.
                if (cls == kClassGameplay && end - b <= 0x100000u)
                {
                    if (w != NULL)
                    {
                        add(*w, b, end - b);
                    }
                    return true;
                }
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
            else if (cls == kClassResource && size >= kBlockHeader + 8u && field(b, kBlockHeader) == kArchiveMagic)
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
    // Returns validated section table of a non-TM module (NULL for our own
    // modules: stub/match/menu/extra/slot-2 IDs or any module containing &s_net).
    const OSSectionInfo* snap_detail::foreignModuleSections(OSModuleInfo* m, u32& countOut)
    {
        countOut = 0u;
        if (m->id >= TM_STUB_MODULE_ID && m->id <= TM_STUB_MODULE_ID + 8)
        {
            return NULL;
        }
        u32 count = m->numSections < 32u ? m->numSections : 32u;
        if (count == 0u || (m->sectionInfoOffset & 3u) != 0u
            || !game::isRamSpan(m->sectionInfoOffset, count * sizeof(OSSectionInfo)))
        {
            return NULL;
        }
        const OSSectionInfo* secs = reinterpret_cast<const OSSectionInfo*>(m->sectionInfoOffset);
        u32 netAddr = reinterpret_cast<u32>(&s_net);
        for (u32 i = 0; i < count; i++)
        {
            u32 lo = secs[i].offset & ~OS_SECTIONINFO_EXEC;
            if (lo != 0 && secs[i].size != 0 && netAddr >= lo && netAddr - lo < secs[i].size)
            {
                return NULL;
            }
        }
        countOut = count;
        return secs;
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
            u32 secCount = 0u;
            const OSSectionInfo* secs = foreignModuleSections(m, secCount);
            if (secs != NULL)
            {
                for (u32 i = 5; i <= 6 && i < secCount; i++)
                {
                    u32 off = secs[i].offset;
                    if ((off & OS_SECTIONINFO_EXEC) == 0 && secs[i].size != 0 &&
                        game::isRamSpan(off, secs[i].size))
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
        // Fold each fighter entry's active instance index and fighter kind into
        // `archives` so cross-form restores (e.g., Zelda slot while Sheik, or
        // Samus slot while ZSS) always fail closed with kErrResources even if a
        // custom modpack kept identical archive addresses.
        if (archives != NULL && game::isRam(g_ftManager) && game::isRam(g_ftEntryManager))
        {
            int count = g_ftManager->getEntryCount();
            if (count > 8)
            {
                count = 8;
            }
            for (int i = 0; i < count; i++)
            {
                int eid = g_ftManager->getEntryIdFromIndex(i);
                ftEntry* e = g_ftEntryManager->getEntity(eid);
                if (!game::isRam(e) || e->m_entryId != eid)
                {
                    continue;
                }
                int active = e->m_activeInstanceIndex;
                u32 kind = (active >= 0 && active < 4) ? static_cast<u32>(e->m_instances[active].m_kind) : 0xFFu;
                *archives = mix(mix(*archives, static_cast<u32>(active & 0xFF)), kind);
            }
        }
        return true;
    }

    // Where the set's heaps and modules are, and the resource heaps' files.
#ifdef __MWERKS__
#pragma force_active on
#endif
    bool snap_detail::fingerprint(u32& layout, u32& archives)
    {
        return walkHeapsAndModules(NULL, &layout, &archives);
    }

    u32 snap_detail::tmsCodesetSig()
    {
        u32 h = mix(mix(mix(2166136261u, s_trissAddr), s_holdStartAddr), s_laRegionAddr);
        return mix(h, fnv1aStr(TM_VERSION));
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif

    u32 snap_detail::firstFixedAddr()
    {
        return kFixedAddr[0];
    }

    // Verifies that every byte of [addr, addr + len) lies inside a known match
    // heap pool, foreign REL .data/.bss section, or fixed DOL/P+ range and
    // never overlaps any excluded span.
    bool snap_detail::isAllowedRecordSpan(u32 addr, u32 len)
    {
        if (len == 0u || addr > 0xFFFFFFFFu - len || !game::isRamSpan(addr, len))
        {
            return false;
        }
        u32 end = addr + len;
        if (overlapsExcluded(addr, end))
        {
            return false;
        }
        u32 cur = addr;
        for (int iter = 0; cur < end && iter < 64; iter++)
        {
            u32 bestHi = cur;
            for (u32 r = 0; r < kRuleCount; r++)
            {
                u32 id = kRules[r].id;
                u32 pool = poolOf(id);
                if (pool == 0 || chunkHeap(id))
                {
                    continue;
                }
                u32 lo = field(pool, kPoolStart);
                u32 hi = field(pool, kPoolEnd);
                if (cur >= lo && cur < hi && hi > bestHi)
                {
                    bestHi = hi;
                }
            }
            for (u32 i = 0; i < kFixedCount; i++)
            {
                u32 lo = resolvedFixedAddr(kFixedAddr[i]);
                if (lo == 0u)
                {
                    continue;
                }
                u32 hi = lo + kFixedLen[i];
                if (cur >= lo && cur < hi && hi > bestHi)
                {
                    bestHi = hi;
                }
            }
            OSModuleInfo* m = *kModuleHead;
            for (u32 count = 0; game::isRam(m) && count < 64; count++)
            {
                u32 secCount = 0u;
                const OSSectionInfo* secs = foreignModuleSections(m, secCount);
                if (secs != NULL)
                {
                    for (u32 i = 5; i <= 6 && i < secCount; i++)
                    {
                        u32 lo = secs[i].offset;
                        u32 sz = secs[i].size;
                        if ((lo & OS_SECTIONINFO_EXEC) == 0 && sz != 0 && cur >= lo && cur - lo < sz)
                        {
                            u32 hi = lo + sz;
                            if (hi > bestHi)
                            {
                                bestHi = hi;
                            }
                        }
                    }
                }
                m = m->link.next;
            }
            if (bestHi <= cur)
            {
                return false;
            }
            cur = bestHi;
        }
        return cur >= end;
    }

    bool snap_detail::walkAll(Writer& w, u32* layout, u32* archives)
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
#ifdef __MWERKS__
#pragma force_active on
#endif
    bool snap_detail::readSetup(u8* out)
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
#ifdef __MWERKS__
#pragma force_active reset
#endif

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
        // Always write back restored tiles on Broadway: Brawl may have zeroed a
        // GPU-read buffer in write-back L1/L2 earlier this frame without flushing
        // to RAM, so skipping dcbst on already-zero words could leave RAM stale.
        (void)dirty;
        if (tileBytes > 0u)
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
        if (!reconcileSoundHandles(slot, resolvedHandles))
        {
            return kErrResources;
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
        if (!reconcileSoundHandles(slot, resolvedHandles))
        {
            OSRestoreInterrupts(r.level);
            kOSEnableScheduler();
            return kErrResources;
        }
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

    void release(bool freeNet)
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
            if (freeNet)
            {
                game::freeNetworkSlot(reinterpret_cast<void**>(&s_net));
            }
            else
            {
                memset(s_net, 0, sizeof(SnapshotNet));
            }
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
