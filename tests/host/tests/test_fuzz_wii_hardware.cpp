// Adversarial Nintendo Wii hardware-domain host fuzzing suite.
//
// Targets real-Wii Broadway/MMU/DSP-LLE/IOS/SDHC/WPAD/GX failure modes:
//   1. MMU BAT & Starlet IOS MEM2 ceiling (0x93600000) boundary sweeps
//   2. DSP LLE / sndHeapSys bipartite handle reconciliation & NULL guards
//   3. PowerPC inline_stub trampolines & code_probe C2/OSModuleInfo fuzzing
//   4. Structure-aware TMPK v2 / OSModuleHeader loader mutator
//   5. Broadway 60.75 MHz 32-bit OSGetTick() wraparound & FF step planner
//   6. FAT32 512-byte sector-tear A/B recovery, readSDFile fault matrix, .tms
//   7. 8-port GC + Classic/Nunchuk/Sideways slow-mo & disconnect chaos
//   8. GX 3D launch-arrow & hitbox heatmap IEEE-754 NaN/Inf/subnormal torture
//
// Scales cleanly via TM_FUZZ_ITERS and TM_FUZZ_SEED; matched automatically by
// `host_tests --fuzz` (`make fuzz-host` / `make fuzz-deep` / `make fuzz-godmode`).
#include <OS/OSCache.h>
#include <OS/OSLink.h>
#include <gf/gf_application.h>
#include <gf/gf_pad_status.h>
#include <limits.h>
#include <math.h>
#include <string.h>

#include "extra/hitbox_colors_core.h"
#include "extra/hitbox_heatmap_core.h"
#include "host/card.h"
#include "host/fakes.h"
#include "host/log.h"
#include "host/mem.h"
#include "host/prop.h"
#include "host/test.h"
#include "main/display/display.h"
#include "main/game/pad_inmatch.h"
#include "main/game/replay_takeover_core.h"
#include "main/savestate/snd_reconcile.h"
#include "main/savestate/tms_format.h"
#include "main/settings.h"
#include "main/storage/areas.h"
#include "main/storage/file_io.h"
#include "main/storage/format.h"
#include "main/storage/settings_file.h"
#include "main/storage/storage.h"
#include "shared/game/code_probe.h"
#include "shared/game/mem.h"
#include "shared/game/pad_bits.h"
#include "shared/game/pad_map.h"
#include "shared/interface.h"
#include "shared/math_util.h"
#include "shared/pplus_addrs.h"
#include "stub/inline_stub.h"
#include "stub/packed_file.h"
#include "stub/ppc.h"

using namespace tm;
using namespace host::prop;

namespace {
    struct WiiRng : Rng {
        explicit WiiRng(u32 seed) : Rng(seed) {}
        u32 below(u32 n) { return n != 0u ? (next() % n) : 0u; }
        u8 byte() { return static_cast<u8>(next() & 0xFFu); }
    };

    u32 floatBits(float f)
    {
        u32 bits = 0u;
        memcpy(&bits, &f, sizeof(bits));
        return bits;
    }

    float fromBits(u32 bits)
    {
        float f = 0.0f;
        memcpy(&f, &bits, sizeof(f));
        return f;
    }

    float hostileFloat(WiiRng& rng)
    {
        static const u32 kSpecials[] = {
            0x00000000u, // +0.0
            0x80000000u, // -0.0
            0x00000001u, // smallest +subnormal
            0x80000001u, // smallest -subnormal
            0x007FFFFFu, // largest +subnormal
            0x7F7FFFFFu, // FLT_MAX
            0xFF7FFFFFu, // -FLT_MAX
            0x7F800000u, // +Inf
            0xFF800000u, // -Inf
            0x7FC00000u, // +qNaN
            0xFFC00000u, // -qNaN
            0x7FA00001u, // +sNaN
            0xFFA00001u, // -sNaN
            0x60000000u, // huge finite (~3.6e19)
            0xE0000000u, // huge negative finite
            0x47C35000u, // +100000.0
            0xC7C35000u  // -100000.0
        };
        u32 r = rng.next();
        if ((r & 3u) != 0u)
        {
            return fromBits(kSpecials[(r >> 2) % (sizeof(kSpecials) / sizeof(kSpecials[0]))]);
        }
        return static_cast<float>(static_cast<s32>(rng.next() % 4001u) - 2000) * 0.25f;
    }

    // Independent mathematical oracle for real-Wii Broadway RAM ranges
    // (excluding host test arena addresses): MEM1 [0x80000000, 0x81800000),
    // Broadway-safe MEM2 [0x90000000, 0x93600000).
    bool wiiRamAddrOracle(u32 addr)
    {
        return (addr >= 0x80000000u && addr < 0x81800000u)
               || (addr >= 0x90000000u && addr < 0x93600000u);
    }

    bool wiiRamSpanOracle(u32 addr, u32 bytes)
    {
        if (bytes == 0u)
        {
            return false;
        }
        u64 lo = static_cast<u64>(addr);
        u64 hi = lo + static_cast<u64>(bytes);
        if (hi > 0x100000000ULL)
        {
            return false;
        }
        return (lo >= 0x80000000ULL && hi <= 0x81800000ULL)
               || (lo >= 0x90000000ULL && hi <= 0x93600000ULL);
    }

    u32 encodePpcBranch(u32 from, u32 to, bool link)
    {
        return (link ? 0x48000001u : 0x48000000u) | ((to - from) & 0x03FFFFFCu);
    }

    // Builds a valid minimal REL image at `buf` (size `relSize >= 0x100`).
    void buildCleanRel(u8* buf, u32 relSize, u32 modId, u32 fixSize, u32 bssSize)
    {
        memset(buf, 0, relSize);
        const u32 secOff = 0x50u;
        const u32 textOff = 0x80u;
        const u32 textSz = 0x20u;
        const u32 dataOff = 0xA0u;
        const u32 dataSz = 0x10u;
        const u32 impOff = 0xB0u;
        const u32 impSz = 2u * static_cast<u32>(sizeof(OSImportInfo));
        const u32 keptRelOff = 0xC0u;
        const u32 dropRelOff = fixSize;

        OSModuleHeader* h = reinterpret_cast<OSModuleHeader*>(buf);
        h->info.id = modId;
        h->info.numSections = 4u;
        h->info.sectionInfoOffset = secOff;
        h->info.version = 3u;
        h->bssSize = bssSize;
        h->relOffset = keptRelOff;
        h->impOffset = impOff;
        h->impSize = impSz;
        h->prologSection = 1u;
        h->epilogSection = 1u;
        h->prolog = 0u;
        h->epilog = 4u;
        h->align = 32u;
        h->bssAlign = 32u;
        h->fixSize = fixSize;

        OSSectionInfo* secs = reinterpret_cast<OSSectionInfo*>(buf + secOff);
        secs[1].offset = textOff | OS_SECTIONINFO_EXEC;
        secs[1].size = textSz;
        secs[2].offset = dataOff;
        secs[2].size = dataSz;
        secs[3].offset = 0u;
        secs[3].size = bssSize;

        OSImportInfo* imps = reinterpret_cast<OSImportInfo*>(buf + impOff);
        imps[0].id = 27u; // kept external import (< fixSize)
        imps[0].offset = keptRelOff;
        imps[1].id = 0u;  // dropped DOL import (>= fixSize)
        imps[1].offset = dropRelOff;
    }

    u32 buildSettingsBytes(const main::Settings& s, u32 seq, u8* out, u32 cap)
    {
        memset(out, 0, cap);
        storage::FileHeader* h = reinterpret_cast<storage::FileHeader*>(out);
        storage::SettingsHead* sh = reinterpret_cast<storage::SettingsHead*>(out + sizeof(storage::FileHeader));
        u32 tableOff = sizeof(storage::FileHeader) + sizeof(storage::SettingsHead);
        u16 areaCount = 0u;
        u32 written = storage::writeAreas(out + tableOff, cap - tableOff, tableOff,
                                          reinterpret_cast<const u8*>(&s), storage::kAllAreas, areaCount);
        if (written == 0u)
        {
            return 0u;
        }
        sh->areaCount = areaCount;
        sh->layout = main::kSettingsVersion;
        sh->reserved = 0u;
        u32 total = tableOff + written;
        h->magic = storage::kSettingsMagic;
        h->format = storage::kSettingsFormat;
        h->headerSize = sizeof(storage::FileHeader);
        h->size = total;
        h->sequence = seq;
        h->checksum = storage::checksum(out + storage::kChecksumFrom, total - storage::kChecksumFrom);
        return total;
    }

    void resetCardAndStorage()
    {
        host::card::setDelay(0);
        host::card::setLocked(false);
        host::card::setPreflightInserted(true);
        host::card::setPreflightLocked(false);
        host::card::setFull(false);
        host::card::setShortRead(0);
        host::card::setReadStatus(0, 0, false);
        storage::detach();
        CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
        CHECK_EQ(0, host::fakes::heapBlocks(Heaps::MenuInstance));
    }
}

// ---- 1. Real-Wii MMU BAT & Starlet IOS MEM2 ceiling boundary sweep ---------

TEST(wii_hw_fuzz, mmu_isram_span_and_ios_boundary)
{
    static const u32 kEdges[] = {
        0x00000000u, // NULL / Wii exception vectors
        0x7FFFFFFFu, // just below MEM1
        0x80000000u, // MEM1 start
        0x817FFFFFu, // MEM1 last byte
        0x81800000u, // MEM1 24 MiB ceiling (unmapped on retail Wii!)
        0x8FFFFF00u, // unmapped gap before MEM2
        0x90000000u, // MEM2 start
        0x935FFFFFu, // Broadway MEM2 last safe byte
        0x93600000u, // Starlet/IOS protected top MEM2 start (MUST REJECT!)
        0x93800000u, // Starlet ceiling (MUST REJECT!)
        0x93FFFFFFu, // MEM2 physical end (IOS)
        0x94000000u, // past MEM2
        0xC0000000u, // uncached MEM1 alias
        0xCC000000u, // Wii GX/VI/PI/MI/DI/SI/EXI/AI MMIO registers
        0xCD000000u, // Hollywood Starlet IPC registers
        0xE0000000u, // L2 locked cache / GX FIFO
        0xFFFFFFFFu  // 32-bit wraparound ceiling
    };
    static const u32 kLens[] = {0u, 1u, 2u, 3u, 4u, 8u, 16u, 32u, 64u, 256u, 0x01800000u, 0x03600000u, 0xFFFFFFFFu};

    for (u32 e = 0u; e < sizeof(kEdges) / sizeof(kEdges[0]); e++)
    {
        for (s32 d = -64; d <= 64; d += (d >= -8 && d <= 8 ? 1 : 16))
        {
            u32 addr = kEdges[e] + static_cast<u32>(d);
            if (host::mem::inArena(addr))
            {
                continue;
            }
            CHECK_EQ(wiiRamAddrOracle(addr), game::isRam(reinterpret_cast<const void*>(addr)));
            for (u32 li = 0u; li < sizeof(kLens) / sizeof(kLens[0]); li++)
            {
                u32 len = kLens[li];
                bool want = wiiRamSpanOracle(addr, len);
                CHECK_EQ(want, game::isRamSpan(addr, len));
                CHECK_EQ(want, game::code_probe::validDataRam(addr, len));
                bool wantCode = (addr & 3u) == 0u && len <= 0x01800000u
                                && addr >= 0x80000000u && addr <= 0x81800000u - len;
                CHECK_EQ(wantCode, game::code_probe::inMem1Code(addr, len));
            }
        }
    }

    // Randomized span & isRamWord fuzzing against independent 64-bit oracle.
    const int iters = envFuzzIters(2500);
    WiiRng rng(0x7711A001u);
    for (int it = 0; it < iters; it++)
    {
        u32 base = (it & 1) ? (kEdges[rng.below(sizeof(kEdges) / sizeof(kEdges[0]))] + (rng.next() & 0x1FFu) - 0x100u)
                            : rng.next();
        u32 len = (rng.next() & 3u) == 0u ? rng.next() : rng.below(0x4000u);
        if (!host::mem::inArena(base))
        {
            CHECK_EQ(wiiRamSpanOracle(base, len), game::isRamSpan(base, len));
        }

        u32 off = (rng.next() & 3u) == 0u ? rng.next() : rng.below(0x2000u);
        u64 sum64 = static_cast<u64>(base) + static_cast<u64>(off);
        if (!host::mem::inArena(base) && (sum64 >= 0x100000000ULL || !host::mem::inArena(static_cast<u32>(sum64))))
        {
            u32 a = base + off;
            bool sameMem1 = (base >= 0x80000000u && base < 0x81800000u && sum64 < 0x81800000ULL);
            bool sameMem2 = (base >= 0x90000000u && base < 0x93600000u && sum64 < 0x93600000ULL);
            bool wantWord = (sum64 < 0x100000000ULL) && ((a & 3u) == 0u) && (sameMem1 || sameMem2);
            CHECK_EQ(wantWord, game::isRamWord(reinterpret_cast<const void*>(base), off));
        }
    }
}

// ---- 2. DSP LLE / sndHeapSys bipartite handle reconciliation fuzzer --------

TEST(wii_hw_fuzz, snd_reconcile_dsp_lle_bipartite)
{
    using namespace savestate;

    // Explicit NULL / overflow / boundary safety guards (including arcCount > 0 with NULL arcs/out).
    SndGroupEntry zeroEntries[kMaxSndEntries];
    memset(zeroEntries, 0, sizeof(zeroEntries));
    SavedSndArc dummyArcs[2];
    memset(dummyArcs, 0, sizeof(dummyArcs));
    s32 dummyOut[kMaxSavedSndArcs];
    memset(dummyOut, 0, sizeof(dummyOut));

    CHECK(!resolveSndArcHandles(NULL, 0u, dummyArcs, 0u, false, dummyOut));
    CHECK(!resolveSndArcHandles(zeroEntries, 0u, dummyArcs, 0u, true, dummyOut));
    CHECK(!resolveSndArcHandles(zeroEntries, 0u, dummyArcs, kMaxSavedSndArcs + 1u, false, dummyOut));
    CHECK(!resolveSndArcHandles(zeroEntries, 0u, NULL, 1u, false, dummyOut));
    CHECK(!resolveSndArcHandles(zeroEntries, 0u, dummyArcs, 1u, false, NULL));
    CHECK(resolveSndArcHandles(zeroEntries, 0u, NULL, 0u, false, NULL));
    CHECK_EQ(0u, static_cast<u32>(countDynSndGroups(NULL)));

    const int iters = envFuzzIters(3000);
    WiiRng rng(0x7711B002u);
    int okCount = 0;
    int rejectCount = 0;

    for (int it = 0; it < iters; it++)
    {
        SndGroupEntry entries[kMaxSndEntries];
        memset(entries, 0, sizeof(entries));
        u8 dynCount = 0u;
        for (u32 i = 0u; i < kMaxSndEntries; i++)
        {
            entries[i].inUse = static_cast<u8>(rng.below(3u) == 0u ? 1u : 0u);
            entries[i].heapIdx = rng.below(14u); // includes invalid >= kMaxSndHeaps (12..13)
            entries[i].sndGroupId = 0x100u + rng.below(8u); // dense collisions to stress matching!
            entries[i].handle = static_cast<s32>((rng.below(16u) << 16) | ((entries[i].heapIdx & 0xFu) << 8)
                                                 | rng.below(8u));
            entries[i].byteSize = 0x1000u * (1u + rng.below(16u));
            entries[i].tag = static_cast<u8>(i);
            if (entries[i].inUse != 0u && isDynamicSndHeap(entries[i].heapIdx))
            {
                dynCount++;
            }
        }
        CHECK_EQ(static_cast<u32>(dynCount), static_cast<u32>(countDynSndGroups(entries)));

        u8 arcCount = static_cast<u8>(rng.below(kMaxSavedSndArcs + 1u));
        SavedSndArc arcs[kMaxSavedSndArcs];
        for (u8 k = 0u; k < arcCount; k++)
        {
            arcs[k].arcAddr = 0x81000000u + static_cast<u32>(k) * 0x40u;
            u32 srcIdx = rng.below(kMaxSndEntries);
            arcs[k].sndGroup = (rng.next() & 7u) == 0u ? (0x200u + rng.below(4u)) : entries[srcIdx].sndGroupId;
            u32 mode = rng.below(4u);
            if (mode == 0u)
            {
                arcs[k].handle = -1; // non-owner reference
            }
            else if (mode == 1u)
            {
                arcs[k].handle = entries[srcIdx].handle; // exact handle match candidate
            }
            else
            {
                arcs[k].handle = static_cast<s32>(0x00420000u + rng.below(64u)); // moved owner
            }
        }
        u8 queryDyn = (rng.below(6u) == 0u) ? static_cast<u8>(dynCount ^ 1u) : dynCount;

        s32 resolved[kMaxSavedSndArcs];
        for (u32 k = 0u; k < kMaxSavedSndArcs; k++)
        {
            resolved[k] = -7777;
        }
        bool ok = resolveSndArcHandles(entries, queryDyn, arcs, arcCount, false, resolved);
        if (!ok)
        {
            rejectCount++;
            continue;
        }
        okCount++;
        CHECK_EQ(static_cast<u32>(dynCount), static_cast<u32>(queryDyn));

        // Verify bipartite soundness: every owner claims a distinct active entry with matching group,
        // and every non-owner maps to -1 with at least one active matching group.
        u32 usedMask = 0u;
        for (u8 k = 0u; k < arcCount; k++)
        {
            if (arcs[k].handle < 0)
            {
                CHECK_EQ(-1, resolved[k]);
                bool found = false;
                for (u32 i = 0u; i < kMaxSndEntries; i++)
                {
                    if (entries[i].inUse != 0u && entries[i].heapIdx < kMaxSndHeaps
                        && entries[i].sndGroupId == arcs[k].sndGroup)
                    {
                        found = true;
                        break;
                    }
                }
                CHECK(found);
            }
            else
            {
                int matchedIdx = -1;
                for (u32 i = 0u; i < kMaxSndEntries; i++)
                {
                    if ((usedMask & (1u << i)) == 0u && entries[i].inUse != 0u
                        && entries[i].heapIdx < kMaxSndHeaps && entries[i].sndGroupId == arcs[k].sndGroup
                        && entries[i].handle == resolved[k])
                    {
                        matchedIdx = static_cast<int>(i);
                        break;
                    }
                }
                CHECK(matchedIdx >= 0);
                if (matchedIdx >= 0)
                {
                    usedMask |= (1u << static_cast<u32>(matchedIdx));
                }
            }
        }

        // Verify permutation invariance: shuffling entries[0..29] must still succeed!
        SndGroupEntry shuffled[kMaxSndEntries];
        memcpy(shuffled, entries, sizeof(entries));
        for (u32 i = kMaxSndEntries - 1u; i > 0u; i--)
        {
            u32 j = rng.below(i + 1u);
            SndGroupEntry tmp = shuffled[i];
            shuffled[i] = shuffled[j];
            shuffled[j] = tmp;
        }
        s32 resolvedShuf[kMaxSavedSndArcs];
        CHECK(resolveSndArcHandles(shuffled, queryDyn, arcs, arcCount, false, resolvedShuf));
    }
    CHECK(okCount > 0 && rejectCount > 0);
}

// ---- 3. PPC inline_stub trampolines & code_probe C2/OSModuleInfo fuzzer ----

TEST(wii_hw_fuzz, ppc_inline_stub_and_code_probe_trampolines)
{
    // 3a. NULL safety on inline_stub::belongsTo / checkAndFix.
    CHECK(!inline_stub::belongsTo(NULL, 0x8002A274u, 0x60000000u));
    CHECK_EQ(static_cast<int>(inline_stub::kUnknown),
             static_cast<int>(inline_stub::checkAndFix(NULL, 0x8002A274u)));

    const int iters = envFuzzIters(2000);
    WiiRng rng(0x7711C003u);
    const u32 siteAddr = 0x8002A274u;
    const u32 stubBase = 0x81060F40u;
    int fixedHits = 0;
    int structHits = 0;

    for (int it = 0; it < iters; it++)
    {
        u32* stub = reinterpret_cast<u32*>(stubBase);
        u32 orig = 0x3B9F0644u;
        u32 mode = static_cast<u32>(it) % 5u;

        if (mode == 0u)
        {
            // Valid 3.2.1 swapped stub -> must repair and flush D+I cache.
            stub[0] = orig;
            stub[1] = 0x9421FF70u;
            stub[2] = 0x90010008u;
            stub[3] = 0xBC61000Cu;
            stub[4] = 0x7C0802A6u;
            stub[5] = 0x90010094u;
            stub[6] = encodePpcBranch(stubBase + 24u, 0x817C0100u, true);
            stub[7] = 0x80010008u; // swapped
            stub[8] = 0x7C0803A6u;
            stub[9] = 0x80010094u; // swapped
            stub[10] = 0xB861000Cu;
            stub[11] = 0x38210090u;
            stub[12] = encodePpcBranch(stubBase + 48u, siteAddr + 4u, false);
            CHECK(inline_stub::belongsTo(stub, siteAddr, orig));
            host::fakes::clearCacheOps();
            inline_stub::Result r = inline_stub::checkAndFix(stub, siteAddr);
            CHECK_EQ(static_cast<int>(inline_stub::kFixed), static_cast<int>(r));
            CHECK_EQ(0x80010094u, stub[7]);
            CHECK_EQ(0x80010008u, stub[9]);
            CHECK(host::fakes::cacheOpCount() >= 2);
            // Calling again must now report kCorrect.
            CHECK_EQ(static_cast<int>(inline_stub::kCorrect),
                     static_cast<int>(inline_stub::checkAndFix(stub, siteAddr)));
            fixedHits++;
        }
        else if (mode == 1u)
        {
            // Structural > 0.6.0 stub with variable 8-byte-aligned stack frame.
            int frame = 0x40 + static_cast<int>(rng.below(16u)) * 16;
            for (int w = 0; w < 20; w++)
            {
                stub[w] = 0x60000000u; // nop filler
            }
            stub[0] = orig;
            stub[1] = 0x94210000u | (static_cast<u32>(-frame) & 0xFFFFu);
            stub[5] = encodePpcBranch(stubBase + 20u, 0x817C0200u, true);
            stub[9] = 0x7C0803A6u; // mtlr r0
            stub[14] = 0x38210000u | (static_cast<u32>(frame) & 0xFFFFu);
            stub[15] = encodePpcBranch(stubBase + 60u, siteAddr + 4u, false);
            CHECK(inline_stub::belongsTo(stub, siteAddr, orig));
            CHECK_EQ(static_cast<int>(inline_stub::kCorrect),
                     static_cast<int>(inline_stub::checkAndFix(stub, siteAddr)));
            structHits++;
        }
        else
        {
            // Hostile random 20-word trampoline stream: must never crash or corrupt unrelated memory.
            for (int w = 0; w < 20; w++)
            {
                stub[w] = (rng.below(8u) == 0u) ? 0u : rng.next();
            }
            (void)inline_stub::belongsTo(stub, siteAddr, rng.next());
            (void)inline_stub::checkAndFix(stub, siteAddr);
        }
    }
    CHECK(fixedHits > 0 && structHits > 0);

    // 3b. code_probe::relAddr overflow/underflow & cyclic OSModuleInfo linked list.
    const u32 modListAddr = 0x81050000u;
    const u32 secTabAddr = 0x81050400u;
    u32 savedHead = host::mem::word(addrs::os::kModuleHead);

    // Self-loop cycle in OSModuleInfo list must terminate cleanly and return fallback.
    host::mem::setWord(addrs::os::kModuleHead, modListAddr);
    host::mem::setWord(modListAddr + 0x00u, 99u);
    host::mem::setWord(modListAddr + 0x04u, modListAddr); // cycle to self!
    CHECK_EQ(0x80550000u, game::code_probe::moduleTextBase(27u, 0x80550000u));

    // 2-node cycle (A -> B -> A) must terminate within 64 steps and return fallback.
    const u32 modNodeB = modListAddr + 0x40u;
    host::mem::setWord(modListAddr + 0x04u, modNodeB);
    host::mem::setWord(modNodeB + 0x00u, 98u);
    host::mem::setWord(modNodeB + 0x04u, modListAddr);
    CHECK_EQ(0x80550000u, game::code_probe::moduleTextBase(27u, 0x80550000u));

    // Valid module 27 with high base: relAddr must guard underflow AND u32 wraparound.
    host::mem::setWord(modListAddr + 0x00u, 27u);
    host::mem::setWord(modListAddr + 0x04u, 0u);
    host::mem::setWord(modListAddr + 0x0Cu, 4u);
    host::mem::setWord(modListAddr + 0x10u, secTabAddr);
    host::mem::setWord(secTabAddr + 0x08u, 0x93500001u); // .text in MEM2 + EXEC bit
    CHECK_EQ(0x93500000u, game::code_probe::moduleTextBase(27u, 0x80700000u));
    CHECK_EQ(0u, game::code_probe::relAddr(27u, 0x80700100u, 0x80700000u)); // defaultAddr < defaultBase
    CHECK_EQ(0u, game::code_probe::relAddr(27u, 0x00000000u, 0x70000000u)); // base + delta wraps u32!
    CHECK_EQ(0x93500120u, game::code_probe::relAddr(27u, 0x80700000u, 0x80700120u));

    // Fuzz decodeLisLow16 + followC2 on hostile instruction words.
    for (int it = 0; it < iters; it++)
    {
        u32 reg = rng.below(32u);
        u32 hi16 = rng.below(65536u);
        u32 lo16 = rng.below(65536u);
        u32 hiInsn = 0x3C000000u | (reg << 21) | hi16;
        // ori rD, rS=reg, lo16
        u32 oriInsn = (24u << 26) | (reg << 21) | (reg << 16) | lo16;
        u32 outAddr = 0u;
        CHECK(game::code_probe::decodeLisLow16(hiInsn, oriInsn, outAddr));
        CHECK_EQ((hi16 << 16) | lo16, outAddr);

        // lwz rT, lo16(reg) -> signed displacement addition
        u32 lwzInsn = (32u << 26) | (rng.below(32u) << 21) | (reg << 16) | lo16;
        CHECK(game::code_probe::decodeLisLow16(hiInsn, lwzInsn, outAddr));
        u32 loExt = (lo16 & 0x8000u) != 0u ? (lo16 | 0xFFFF0000u) : lo16;
        CHECK_EQ((hi16 << 16) + loExt, outAddr);

        // Random site branch followC2 must always return 0 or an aligned MEM1 address.
        u32 site = 0x81051000u + (rng.below(64u) * 4u);
        host::mem::setWord(site, rng.next());
        u32 tgt = game::code_probe::followC2(site);
        CHECK(tgt == 0u || game::code_probe::inMem1Code(tgt, 4u));
    }
    host::mem::setWord(addrs::os::kModuleHead, savedHead);
}

// ---- 4. Structure-aware TMPK v2 / OSModuleHeader loader mutator ------------

TEST(wii_hw_fuzz, packed_rel_structure_aware_mutator)
{
    u8 buf[0x200];
    const u32 modSz = 0x100u;
    const u32 fileSz = modSz + packed::kEntrySize + packed::kTrailerSize; // 0x140 (32-aligned)

    // Targeted deterministic regression tests for new Step 1 real-Wii REL checks:
    // (a) Kept import placed AFTER a dropped import must be rejected ("bad tables").
    {
        buildCleanRel(buf, modSz, 21584u, 0xD0u, 0x400u);
        OSModuleHeader* h = reinterpret_cast<OSModuleHeader*>(buf);
        h->impSize = 3u * static_cast<u32>(sizeof(OSImportInfo));
        h->relOffset = 0xC8u;
        h->fixSize = 0xD8u;
        OSImportInfo* imps = reinterpret_cast<OSImportInfo*>(buf + h->impOffset);
        imps[0].id = 0u;      // dropped
        imps[0].offset = 0xE0u;
        imps[1].id = 27u;     // kept AFTER dropped -> illegal for OSLinkFixed!
        imps[1].offset = 0xC8u;
        imps[2].id = 21584u;  // dropped
        imps[2].offset = 0xE8u;
        CHECK_STR("bad tables", packed::checkHeader(h, modSz, 21584u));
    }
    // (b) Non-executable prologSection (missing OS_SECTIONINFO_EXEC) must be rejected.
    {
        buildCleanRel(buf, modSz, 21584u, 0xD0u, 0x400u);
        OSModuleHeader* h = reinterpret_cast<OSModuleHeader*>(buf);
        h->prologSection = 2u; // .data section (no EXEC bit)
        CHECK_STR("no prolog or epilog", packed::checkHeader(h, modSz, 21584u));
    }
    // (c) Unaligned prolog / epilog (must be 4-byte aligned PPC instruction!) must be rejected.
    {
        buildCleanRel(buf, modSz, 21584u, 0xD0u, 0x400u);
        OSModuleHeader* h = reinterpret_cast<OSModuleHeader*>(buf);
        h->prolog = 2u;
        CHECK_STR("no prolog or epilog", packed::checkHeader(h, modSz, 21584u));
        h->prolog = 0u;
        h->epilog = 5u;
        CHECK_STR("no prolog or epilog", packed::checkHeader(h, modSz, 21584u));
    }
    // (d) BSS prologSection (offset == 0) must be rejected.
    {
        buildCleanRel(buf, modSz, 21584u, 0xD0u, 0x400u);
        OSModuleHeader* h = reinterpret_cast<OSModuleHeader*>(buf);
        h->prologSection = 3u;
        CHECK_STR("no prolog or epilog", packed::checkHeader(h, modSz, 21584u));
    }

    const int iters = envFuzzIters(3000);
    WiiRng rng(0x7711D004u);
    int validCount = 0;
    int rejectedCount = 0;

    for (int it = 0; it < iters; it++)
    {
        memset(buf, 0, sizeof(buf));
        buildCleanRel(buf, modSz, 21584u, 0xD0u, 0x400u);
        OSModuleHeader* h = reinterpret_cast<OSModuleHeader*>(buf);
        OSSectionInfo* secs = reinterpret_cast<OSSectionInfo*>(buf + h->info.sectionInfoOffset);
        OSImportInfo* imps = reinterpret_cast<OSImportInfo*>(buf + h->impOffset);

        u32 mut = rng.below(16u);
        if (mut == 1u)
        {
            // Swap kept/dropped import ordering.
            OSImportInfo tmp = imps[0];
            imps[0] = imps[1];
            imps[1] = tmp;
        }
        else if (mut == 2u)
        {
            // Clear EXEC bit on .text.
            secs[1].offset &= ~OS_SECTIONINFO_EXEC;
        }
        else if (mut == 3u)
        {
            h->prolog = (rng.next() & 3u) | 1u; // unaligned prolog
        }
        else if (mut == 4u)
        {
            h->epilog = secs[1].size + rng.below(8u); // OOB epilog
        }
        else if (mut == 5u)
        {
            h->align = rng.below(65u);
            h->bssAlign = rng.below(65u);
        }
        else if (mut == 6u)
        {
            h->info.sectionInfoOffset = 0x51u + rng.below(3u); // unaligned section table
        }
        else if (mut == 7u)
        {
            h->impOffset = 0xB1u + rng.below(3u); // unaligned import table
        }
        else if (mut == 8u)
        {
            h->impSize = 4u + rng.below(12u); // non-multiple of sizeof(OSImportInfo)
        }
        else if (mut == 9u)
        {
            secs[2].size = 0xFFFFFFF0u; // u32 wrap in inside(at, size, fix)
        }
        else if (mut == 10u)
        {
            // Random bit flips inside header/sections/imports.
            int flips = 1 + static_cast<int>(rng.below(4u));
            for (int f = 0; f < flips; f++)
            {
                buf[rng.below(modSz)] ^= static_cast<u8>(1u << rng.below(8u));
            }
        }

        const char* err = packed::checkHeader(h, modSz, 21584u);
        if (err == NULL)
        {
            validCount++;
            // Independently assert EVERY OSLinkFixed Wii hardware invariant!
            CHECK_EQ(21584u, h->info.id);
            CHECK_EQ(static_cast<u32>(OS_MODULE_VERSION), h->info.version);
            CHECK(h->fixSize >= sizeof(OSModuleHeader) && h->fixSize <= modSz);
            CHECK((h->info.sectionInfoOffset & 3u) == 0u);
            CHECK((h->impOffset & 3u) == 0u);
            CHECK((h->impSize % sizeof(OSImportInfo)) == 0u);
            CHECK(h->align >= 1u && h->align <= 32u && (h->align & (h->align - 1u)) == 0u);
            CHECK(h->bssSize <= 0x100000u);
            const OSSectionInfo* vs = reinterpret_cast<const OSSectionInfo*>(buf + h->info.sectionInfoOffset);
            CHECK(h->prologSection > 0u && h->prologSection < h->info.numSections);
            CHECK(h->epilogSection > 0u && h->epilogSection < h->info.numSections);
            CHECK((vs[h->prologSection].offset & OS_SECTIONINFO_EXEC) != 0u);
            CHECK((vs[h->epilogSection].offset & OS_SECTIONINFO_EXEC) != 0u);
            CHECK((h->prolog & 3u) == 0u && h->prolog < vs[h->prologSection].size);
            CHECK((h->epilog & 3u) == 0u && h->epilog < vs[h->epilogSection].size);
            const OSImportInfo* vi = reinterpret_cast<const OSImportInfo*>(buf + h->impOffset);
            u32 nImp = h->impSize / sizeof(OSImportInfo);
            bool sawDropped = false;
            for (u32 i = 0u; i < nImp; i++)
            {
                bool isDrop = (vi[i].id == 0u || vi[i].id == h->info.id);
                CHECK(!sawDropped || isDrop);
                if (isDrop)
                {
                    sawDropped = true;
                }
            }
        }
        else
        {
            rejectedCount++;
        }

        // Wrap in TMPK v2 container and run packed::inspect() (optionally mutating trailer/entry).
        packed::Entry* ent = reinterpret_cast<packed::Entry*>(buf + modSz);
        ent->id = 21584u;
        ent->kind = iface::kKindExtra;
        ent->offset = 0u;
        ent->size = modSz;
        ent->checksum = packed::checksum(buf, modSz);
        packed::Trailer* tr = reinterpret_cast<packed::Trailer*>(buf + modSz + packed::kEntrySize);
        tr->magic = packed::kTrailerMagic;
        tr->format = packed::kFormatVersion;
        tr->count = 1u;
        tr->tableOffset = modSz;
        if (mut >= 11u)
        {
            buf[modSz + rng.below(packed::kEntrySize + packed::kTrailerSize)] ^= static_cast<u8>(rng.next() | 1u);
        }
        packed::Image imgs[packed::kMaxModules];
        u32 imgCount = 0u;
        const char* ierr = packed::inspect(buf, fileSz, imgs, imgCount);
        if (ierr == NULL)
        {
            CHECK(imgCount >= 1u && imgCount <= packed::kMaxModules);
            if (imgs[0].rejected == NULL)
            {
                CHECK(imgs[0].offset + imgs[0].size <= fileSz);
                CHECK((imgs[0].offset & 31u) == 0u && (imgs[0].size & 31u) == 0u);
            }
        }
    }
    CHECK(validCount > 0 && rejectedCount > 0);
}

// ---- 5. Broadway 60.75 MHz 32-bit OSGetTick() wraparound timing fuzzer -----

TEST(wii_hw_fuzz, osgettick_32bit_wraparound_timing)
{
    // Broadway bus clock = 243 MHz -> timebase = 60.75 MHz (OS_TIMER_CLOCK).
    // 32-bit OSGetTick() wraps every 2^32 / 60,750,000 = 70.699 seconds, and
    // flips bit 31 (signed int sign bit) every 35.350 seconds!
    const u32 kTimerClockHz = 60750000u;
    const u32 kTicksPerMs = 60750u;
    const u32 kSixtySecTicks = 60u * kTimerClockHz; // 3,645,000,000 (> 0x80000000!)

    static const u32 kCriticalStarts[] = {
        0x00000000u,
        0x7FFFFFF0u, // crosses signed int wrap 0x7FFFFFFF -> 0x80000000
        0x7FFFFFFFu,
        0x80000000u,
        0xFFFFFF00u, // crosses unsigned u32 wrap 0xFFFFFFFF -> 0x00000000
        0xFFFFFFFFu,
        0xFFFFFFFFu - kTicksPerMs * 16u,   // wraps mid-frame (16.67 ms)
        0xFFFFFFFFu - kSixtySecTicks + 1u  // wraps mid-60s timeout
    };

    const int iters = envFuzzIters(3000);
    WiiRng rng(0x7711E005u);
    for (int it = 0; it < iters; it++)
    {
        u32 t0 = (it < static_cast<int>(sizeof(kCriticalStarts) / sizeof(kCriticalStarts[0])))
                     ? kCriticalStarts[it]
                     : ((rng.next() & 1u) ? (kCriticalStarts[rng.below(sizeof(kCriticalStarts) / sizeof(kCriticalStarts[0]))]
                                             + (rng.next() & 0xFFFFu))
                                          : rng.next());

        // Elapsed interval up to 60 seconds (including 0, 1 tick, 1 frame, 500 ms, 60 s).
        u32 elapsedTicks = 0u;
        u32 kind = rng.below(5u);
        if (kind == 0u) elapsedTicks = rng.below(1024u);
        else if (kind == 1u) elapsedTicks = rng.below(kTicksPerMs * 20u); // 0..20 ms
        else if (kind == 2u) elapsedTicks = kTicksPerMs + rng.below(kTicksPerMs * 100u);
        else if (kind == 3u) elapsedTicks = kSixtySecTicks - rng.below(1000u);
        else elapsedTicks = rng.below(0x80000000u);

        u32 t1 = t0 + elapsedTicks; // intentional modulo 2^32 wrap
        u32 measured = t1 - t0;
        CHECK_EQ(elapsedTicks, measured);

        // Verify 60s timeout predicate `OSGetTick() - t0 < kSixtySecTicks` behaves
        // identically across 0x7FFFFFFF and 0xFFFFFFFF wrap boundaries.
        CHECK_EQ(elapsedTicks < kSixtySecTicks, (t1 - t0) < kSixtySecTicks);

        // Convert sub-second frame ticks to microseconds using replay_takeover's
        // exact formula (ticks * 16u / 972u, matching 60.75 MHz) without overflow,
        // and verify replayComputeFastForwardSteps invariants.
        u32 frameTicks = elapsedTicks % (kTicksPerMs * 50u); // 0..50 ms (<= 3,037,500 ticks)
        u32 simUs = (frameTicks * 16u) / 972u;
        u8 desired = static_cast<u8>(1u << rng.below(4u)); // 1, 2, 4, 8
        u32 steps = game::replayComputeFastForwardSteps(desired, simUs);
        CHECK(steps >= 1u && steps <= desired && steps <= 8u);
        s32 budget = game::replayStepBudgetForSteps(steps);
        CHECK(budget == 1 || budget < 0);
        CHECK_EQ(1 - 60 * static_cast<s32>(steps - 1u), budget);
    }
}

// ---- 6. SDHC 512-byte sector-tear A/B recovery, readSDFile matrix, .tms ----

TEST(wii_hw_fuzz, sdhc_512b_sector_tear_and_read_status_matrix)
{
    const char kSlotA[] = "settings-a.bin";
    const char kSlotB[] = "settings-b.bin";
    u8 rawA[2048];
    u8 rawB[2048];

    // 6a. Full (status, freeBuf, delay, preflight) readSDFile fault-injection matrix.
    const int statuses[] = {0, 1, 2, 3, 4, 5, 7, 10};
    for (u32 si = 0u; si < sizeof(statuses) / sizeof(statuses[0]); si++)
    {
        for (int freeBuf = 0; freeBuf <= 1; freeBuf++)
        {
            for (int delay = 0; delay <= 2; delay += 2)
            {
                resetCardAndStorage();
                host::card::reset();
                u8* block = host::fakes::block();
                memset(block, 0, iface::kSettingsBlockSize);
                main::loadSettings(block);
                main::Settings sValid = main::settings();
                sValid.display.inputViewer = static_cast<u8>(1u + (si % 3u));
                sValid.general.comboCounter = 1u;
                sValid.osd.wavedash = 1u;
                u32 sz = buildSettingsBytes(sValid, 7u, rawA, sizeof(rawA));
                REQUIRE(sz > 0u);
                host::card::put(kSlotA, rawA, sz);

                host::card::setDelay(delay);
                if (statuses[si] != 0)
                {
                    host::card::setReadStatus(1, statuses[si], freeBuf != 0);
                }
                storage::attach(block);
                for (int f = 0; f < 16; f++)
                {
                    storage::onRender(host::fakes::match());
                }
                if (statuses[si] == 0)
                {
                    CHECK_EQ(static_cast<u32>(sValid.display.inputViewer),
                             static_cast<u32>(main::settings().display.inputViewer));
                    CHECK_EQ(1u, static_cast<u32>(main::settings().general.comboCounter));
                    CHECK_EQ(1u, static_cast<u32>(main::settings().osd.wavedash));
                }
                storage::detach();
                // Real Brawl readSDFile always frees the buffer on status == 2; for every
                // other status (with or without game-side free) and for (status==2, freeBuf==1),
                // zero blocks may remain allocated in Network or MenuInstance.
                if (statuses[si] != 2 || freeBuf != 0)
                {
                    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
                }
                CHECK_EQ(0, host::fakes::heapBlocks(Heaps::MenuInstance));
                host::mem::clearArena();
                host::fakes::reset();
            }
        }
    }

    // 6b. FAT32 512-byte sector-tear power-loss fuzz across A/B settings slots.
    const int tearIters = envFuzzIters(200);
    WiiRng rng(0x7711F006u);
    int recoveredOlder = 0;
    int recoveredBothCorrupt = 0;

    for (int it = 0; it < tearIters; it++)
    {
        resetCardAndStorage();
        host::mem::clearArena();
        host::fakes::reset();
        host::card::reset();
        u8* block = host::fakes::block();
        memset(block, 0, iface::kSettingsBlockSize);
        main::loadSettings(block);

        main::Settings sOld = main::settings();
        sOld.general.comboCounter = static_cast<u8>(rng.below(2u));
        sOld.osd.wavedash = 1u;
        sOld.display.inputViewer = static_cast<u8>(1u + rng.below(3u));
        main::Settings sNew = sOld;
        sNew.display.inputViewer = static_cast<u8>((sOld.display.inputViewer + 1u) % 4u);
        sNew.osd.wavedash = 0u;

        u32 seqOld = 10u + static_cast<u32>(it) * 2u;
        u32 seqNew = seqOld + 1u;
        bool newInB = (it & 1) != 0;
        u32 szOld = buildSettingsBytes(sOld, seqOld, rawA, sizeof(rawA));
        u32 szNew = buildSettingsBytes(sNew, seqNew, rawB, sizeof(rawB));
        REQUIRE(szOld > 0u && szNew > 0u);

        // Tear the newer slot across a 512-byte SDHC sector boundary or mid-sector!
        u32 tearMode = static_cast<u32>(it) % 4u;
        u32 tornLen = szNew;
        if (tearMode == 0u)
        {
            // Power cut after sector 0 (truncate at <= 512 B or mid-file).
            tornLen = szNew > 512u ? 512u : (1u + rng.below(szNew - 1u));
        }
        else if (tearMode == 1u)
        {
            // Zero tail past a 512-byte sector or checksum boundary (unflushed sector).
            u32 cut = szNew > 512u ? 512u : (storage::kChecksumFrom + rng.below(szNew - storage::kChecksumFrom));
            memset(rawB + cut, 0xFF, szNew - cut);
        }
        else if (tearMode == 2u)
        {
            // Bit rot inside torn payload (stale sector on SD flash).
            u32 pos = storage::kChecksumFrom + rng.below(szNew - storage::kChecksumFrom);
            rawB[pos] ^= static_cast<u8>(1u << rng.below(8u));
        }
        else
        {
            // Tear BOTH slots: must fall back cleanly to valid sanitized defaults.
            rawA[storage::kChecksumFrom + rng.below(szOld - storage::kChecksumFrom)] ^= 0xFFu;
            rawB[storage::kChecksumFrom + rng.below(szNew - storage::kChecksumFrom)] ^= 0xFFu;
        }

        host::card::put(newInB ? kSlotA : kSlotB, rawA, szOld);
        host::card::put(newInB ? kSlotB : kSlotA, rawB, tornLen);
        host::card::setDelay(static_cast<int>(rng.below(3u)));

        storage::attach(block);
        for (int f = 0; f < 16; f++)
        {
            storage::onRender(host::fakes::match());
        }
        if (tearMode < 3u)
        {
            CHECK_EQ(static_cast<u32>(sOld.general.comboCounter),
                     static_cast<u32>(main::settings().general.comboCounter));
            CHECK_EQ(static_cast<u32>(sOld.display.inputViewer),
                     static_cast<u32>(main::settings().display.inputViewer));
            CHECK_EQ(1u, static_cast<u32>(main::settings().osd.wavedash));
            recoveredOlder++;
        }
        else
        {
            CHECK(main::settings().display.inputViewer <= 3u);
            recoveredBothCorrupt++;
        }
        storage::detach();
        CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
        CHECK_EQ(0, host::fakes::heapBlocks(Heaps::MenuInstance));
    }
    if (tearIters >= 4)
    {
        CHECK(recoveredOlder > 0 && recoveredBothCorrupt > 0);
    }

    // 6c. Persistent .tms (tms_format.h) 512-byte sector-tear, multi-span streaming & filename torture.
    const int tmsIters = envFuzzIters(1000);
    for (int it = 0; it < tmsIters; it++)
    {
        savestate::TmsHeader hdr;
        memset(&hdr, 0, sizeof(hdr));
        hdr.magic = savestate::kTmsMagic;
        hdr.version = savestate::kTmsVersion;
        hdr.headerBytes = savestate::kTmsHeaderBytes;
        hdr.flags = rng.below(16u);
        hdr.layoutHash = rng.next();
        hdr.archivesHash = rng.next();
        hdr.sndArcsHash = rng.next();
        hdr.codesetSig = rng.next();
        hdr.stageId = static_cast<u16>(rng.below(64u));
        hdr.fighterCount = static_cast<u8>(2u + rng.below(3u)); // valid 2..4
        hdr.slotEncoding = static_cast<u8>(rng.below(3u));
        hdr.segmentCount = 1u + rng.below(16u);
        u32 payloadLen = (32u + rng.below(1024u)) & ~7u;
        u8 payload[1088];
        for (u32 i = 0u; i < payloadLen; i++)
        {
            payload[i] = rng.byte();
        }
        hdr.rawBytes = payloadLen;
        hdr.storedBytes = payloadLen;
        hdr.chunkCount = 1u;
        hdr.maxChunkBytes = payloadLen;
        hdr.payloadCrc = savestate::tmsCrc32(payload, payloadLen);

        u8 rawHdr[savestate::kTmsHeaderBytes];
        CHECK(savestate::tmsPackHeader(hdr, rawHdr));

        // Verify multi-span streaming CRC parity across 2 spans and arbitrary chunk step sizes.
        u32 split = 8u + rng.below(payloadLen - 8u);
        savestate::TmsSpan spans[2] = {{payload, split}, {payload + split, payloadLen - split}};
        savestate::TmsStreamPlan plan;
        CHECK(savestate::tmsStreamInit(plan, spans, 2u, payloadLen));
        u32 stepCap = 1u + rng.below(512u);
        u8* spPtr = NULL;
        u32 spBytes = 0u;
        u32 streamed = 0u;
        while (savestate::tmsStreamNextStep(plan, spans, 2u, stepCap, spPtr, spBytes))
        {
            CHECK(spPtr != NULL && spBytes > 0u && spBytes <= stepCap);
            savestate::tmsStreamCommitStep(plan, spPtr, spBytes);
            streamed += spBytes;
        }
        CHECK_EQ(payloadLen, streamed);
        CHECK_EQ(hdr.payloadCrc, savestate::tmsStreamFinishCrc(plan));

        // Inject sector tear / header mutation on 75% of trials.
        bool mutated = (rng.below(4u) != 0u);
        if (mutated)
        {
            rawHdr[rng.below(savestate::kTmsHeaderBytes)] ^= static_cast<u8>(1u << rng.below(8u));
        }
        savestate::TmsHeader dec;
        savestate::TmsResult r = savestate::tmsUnpackAndValidateHeader(rawHdr, sizeof(rawHdr), dec);
        if (!mutated)
        {
            CHECK_EQ(static_cast<int>(savestate::kTmsOk), static_cast<int>(r));
            CHECK_EQ(hdr.payloadCrc, dec.payloadCrc);
        }
        else
        {
            CHECK(r != savestate::kTmsOk);
        }

        // Hostile FAT32 filename validator: must never allow path traversal, leading dot, or illegal chars.
        char rawName[44];
        u32 nlen = rng.below(40u);
        for (u32 i = 0u; i < nlen; i++)
        {
            rawName[i] = static_cast<char>(rng.below(128u));
        }
        rawName[nlen] = '\0';
        if (savestate::tmsValidFileName(rawName))
        {
            CHECK(rawName[0] != '.' && rawName[0] != '\0');
            CHECK(strstr(rawName, "..") == NULL);
            CHECK(strchr(rawName, '/') == NULL);
            CHECK(strchr(rawName, '\\') == NULL);
            CHECK(strchr(rawName, ':') == NULL);
        }
    }
    resetCardAndStorage();
}

// ---- 7. 8-port WPAD + GCC slow-mo, hot-swap, and disconnect chaos ----------

TEST(wii_hw_fuzz, eight_port_wpad_slowmo_disconnect_chaos)
{
    static const gfPadType::PadType kTypes[4] = {
        gfPadType::GCC, gfPadType::WII_CLASSIC, gfPadType::WIIMOTE, gfPadType::NUNCHUK
    };
    static const u16 kRates[4] = {15u, 30u, 45u, 60u};

    gfPadStatus pads[iface::kPadCount];
    memset(pads, 0, sizeof(pads));
    display::attach();

    const int iters = envFuzzIters(1500);
    WiiRng rng(0x7711A007u);
    u32 latchedExpected[iface::kPadCount];
    u32 heldPrev[iface::kPadCount];
    u8 connPrev = 0u;
    memset(latchedExpected, 0, sizeof(latchedExpected));
    memset(heldPrev, 0, sizeof(heldPrev));

    for (int step = 0; step < iters; step++)
    {
        u16 rate = kRates[rng.below(4u)];
        *reinterpret_cast<u16*>(g_gfApplication->raw + 0xF8) = rate;
        bool allowLatch = (rng.below(5u) != 0u);
        bool slow = allowLatch && rate < 60u;

        for (int p = 0; p < iface::kPadCount; p++)
        {
            bool connected = (rng.below(4u) != 0u);
            pads[p].m_error = static_cast<s8>(connected ? gfPadError::NONE
                                                        : (rng.below(2u) ? gfPadError::NO_CONTROLLER
                                                                         : gfPadError::TRANSFER));
            gfPadType::PadType ty = p < 4 ? gfPadType::GCC : kTypes[1u + rng.below(3u)];
            pads[p].m_controllerType = ty;
            u32 pressed = connected && (rng.below(3u) == 0u) ? (rng.next() & 0x007FFFFFu) : 0u;
            u32 held = connected ? (pressed | (rng.next() & 0x00001FFFu)) : 0u;
            pads[p].m_buttonsCurrentFrame.bits = held;
            pads[p].m_buttonsPressedThisFrame.bits = pressed;
            pads[p].m_buttonsPressedThisFrame2.bits = pressed;
            pads[p].m_stickX = static_cast<char>(static_cast<int>(rng.below(255u)) - 127);
            pads[p].m_stickY = static_cast<char>(static_cast<int>(rng.below(255u)) - 127);
            pads[p].m_subStickX = static_cast<char>(static_cast<int>(rng.below(255u)) - 127);
            pads[p].m_subStickY = static_cast<char>(static_cast<int>(rng.below(255u)) - 127);
            pads[p].m_lTriggerAnalog = static_cast<char>(rng.below(256u));
            pads[p].m_rTriggerAnalog = static_cast<char>(rng.below(256u));

            // Controller-mapping invariants on every port & type:
            const game::PadMap& pm = game::padMap(static_cast<u32>(ty));
            // Code Menu chord (L+R+D-Down) must NEVER trigger CSS reopen!
            CHECK(!game::reopenPressed(pm, held | game::kPadDDown | game::kPadL | game::kPadR,
                                       game::kPadL | game::kPadR));
            if (ty == gfPadType::WIIMOTE)
            {
                // Bare Sideways B (kPadL | kPadWiiB without Minus) must NEVER trigger reopen or FA L!
                CHECK(!game::reopenPressed(pm, game::kPadL | game::kPadWiiB, game::kPadL | game::kPadWiiB));
                CHECK_EQ(0u, game::faButtonBits(game::kPadTypeWiimote, 0u, false) & game::kPadL);
                CHECK(!game::dpadModifierReady(game::kPadTypeWiimote, held & ~game::kPadWiiMinus, true));
                CHECK((game::hotkeyModifierBit(game::kPadTypeWiimote) & game::kPadL) == 0u);
            }
            if (ty == gfPadType::NUNCHUK || ty == gfPadType::WIIMOTE)
            {
                CHECK(!game::hasAnalogTriggers(static_cast<u32>(ty)));
                CHECK(!game::analogTriggerHeld(static_cast<u32>(ty), 255u));
            }
            else
            {
                CHECK(game::hasAnalogTriggers(static_cast<u32>(ty)));
                CHECK(game::analogTriggerHeld(static_cast<u32>(ty), game::analogTriggerThreshold(static_cast<u32>(ty))));
            }
            (void)game::inMatchPad(static_cast<u32>(ty));
            CHECK(game::pauseHint(static_cast<u32>(ty)) != NULL);
            (void)game::padHasLiveInput(static_cast<u32>(ty), held, static_cast<s8>(pads[p].m_stickX),
                                        static_cast<s8>(pads[p].m_stickY), static_cast<s8>(pads[p].m_subStickX),
                                        static_cast<s8>(pads[p].m_subStickY),
                                        static_cast<u8>(pads[p].m_lTriggerAnalog),
                                        static_cast<u8>(pads[p].m_rTriggerAnalog));
        }

        // Run slow-mo pass and check rising-edge latch, disconnect clear, and
        // phantom-reconnect suppression invariants across ALL 8 ports.
        u32 prePress[iface::kPadCount];
        for (int p = 0; p < iface::kPadCount; p++)
        {
            prePress[p] = pads[p].m_buttonsPressedThisFrame.bits;
        }
        display::systemPads(pads, allowLatch);
        for (int p = 0; p < iface::kPadCount; p++)
        {
            u8 bit = static_cast<u8>(1u << p);
            if (!game::padConnectedInMatch(p, pads[p]))
            {
                latchedExpected[p] = 0u;
                heldPrev[p] = 0u;
                connPrev &= static_cast<u8>(~bit);
                CHECK_EQ(prePress[p], pads[p].m_buttonsPressedThisFrame.bits);
                continue;
            }
            bool wasConn = (connPrev & bit) != 0u;
            u32 held = pads[p].m_buttonsCurrentFrame.bits;
            latchedExpected[p] = (slow && wasConn) ? (latchedExpected[p] | (held & ~heldPrev[p])) : 0u;
            heldPrev[p] = held;
            connPrev |= bit;
            CHECK_EQ(prePress[p] | latchedExpected[p], pads[p].m_buttonsPressedThisFrame.bits);
            CHECK_EQ(prePress[p] | latchedExpected[p], pads[p].m_buttonsPressedThisFrame2.bits);
        }

        if ((rng.below(3u) == 0u))
        {
            display::capturePads(pads);
            memset(latchedExpected, 0, sizeof(latchedExpected));
        }
    }
    display::detach();
}

// ---- 8. GX 3D hitbox launch-arrow & heatmap IEEE-754 NaN/Inf torture -------

TEST(wii_hw_fuzz, gx_hitbox_arrow_and_heatmap_nan_inf)
{
    const int iters = envFuzzIters(4000);
    WiiRng rng(0x7711B008u);

    // Deterministic regression for the exact Step 1 GX NaN/Inf arrow bug:
    // raw NaN/+Inf/-Inf cx/cy MUST NOT leak into tipX/tipY/b1X/b1Y/b2X/b2Y!
    const float kBadFloats[] = {
        fromBits(0x7FC00000u), fromBits(0xFFC00000u),
        fromBits(0x7F800000u), fromBits(0xFF800000u),
        fromBits(0x7F7FFFFFu), fromBits(0xFF7FFFFFu)
    };
    for (u32 bi = 0u; bi < sizeof(kBadFloats) / sizeof(kBadFloats[0]); bi++)
    {
        const s32 angles[] = {0, 45, 270, 361, 362, 365, -90, INT_MIN, INT_MAX};
        for (u32 ai = 0u; ai < sizeof(angles) / sizeof(angles[0]); ai++)
        {
            extra::HitboxArrowSpec sp =
                extra::computeHitboxLaunchArrow(angles[ai], kBadFloats[bi], kBadFloats[bi], kBadFloats[bi],
                                                kBadFloats[bi]);
            CHECK(math::inCoordRange(sp.cx) && math::inCoordRange(sp.cy));
            CHECK(math::inCoordRange(sp.tipX) && math::inCoordRange(sp.tipY));
            CHECK(math::inCoordRange(sp.b1X) && math::inCoordRange(sp.b1Y));
            CHECK(math::inCoordRange(sp.b2X) && math::inCoordRange(sp.b2Y));
            CHECK(math::isFinitef(sp.markHalf) && sp.markHalf >= 0.0f && sp.markHalf <= 20.0f);
        }
    }

    extra::HitboxBounds bounds;
    extra::boundsReset(bounds);
    extra::HeatmapRing ring;
    ring.clear();

    for (int it = 0; it < iters; it++)
    {
        s32 rawAngle = (rng.below(4u) == 0u) ? static_cast<s32>(rng.next()) : static_cast<s32>(rng.below(400u));
        float lrSign = hostileFloat(rng);
        float cx = hostileFloat(rng);
        float cy = hostileFloat(rng);
        float rad = hostileFloat(rng);

        extra::HitboxArrowSpec sp = extra::computeHitboxLaunchArrow(rawAngle, lrSign, cx, cy, rad);
        CHECK(math::inCoordRange(sp.cx) && math::inCoordRange(sp.cy));
        CHECK(math::inCoordRange(sp.tipX) && math::inCoordRange(sp.tipY));
        CHECK(math::inCoordRange(sp.b1X) && math::inCoordRange(sp.b1Y));
        CHECK(math::inCoordRange(sp.b2X) && math::inCoordRange(sp.b2Y));
        CHECK(math::isFinitef(sp.markHalf) && sp.markHalf >= 0.0f && sp.markHalf <= 20.0f);
        CHECK(floatBits(sp.tipX) != 0x7F800000u && floatBits(sp.tipY) != 0x7F800000u);

        // Hitbox color classifier under extreme power/flags/angle values.
        extra::HitboxPartProps props =
            extra::decodeAttackPartFlags(static_cast<s32>(rng.next()), rawAngle, rng.next());
        u8 mode = static_cast<u8>(rng.below(8u));
        (void)extra::hitboxColorForMode(mode, static_cast<int>(rng.below(32u)), props,
                                        static_cast<s32>(rng.next()), static_cast<s32>(rng.next()));

        // Heatmap bounds capsule accumulation with hostile NaN/Inf/subnormal positions & radii.
        float p1[3] = {hostileFloat(rng), hostileFloat(rng), hostileFloat(rng)};
        float p2[3] = {hostileFloat(rng), hostileFloat(rng), hostileFloat(rng)};
        float ox = hostileFloat(rng);
        float oy = hostileFloat(rng);
        if ((it & 63) == 0)
        {
            extra::boundsReset(bounds);
        }
        extra::boundsAccumulateCapsule(bounds, ox, oy, p1, p2, rad);
        if (bounds.valid)
        {
            CHECK(math::isFinitef(bounds.xmin) && math::isFinitef(bounds.xmax));
            CHECK(math::isFinitef(bounds.ymin) && math::isFinitef(bounds.ymax));
            CHECK(bounds.xmin <= bounds.xmax && bounds.ymin <= bounds.ymax);
        }

        // Heatmap ring push/tick wraparound safety.
        extra::HeatmapEntry e;
        memset(&e, 0, sizeof(e));
        e.active = 1u;
        e.life = static_cast<u8>(1u + rng.below(16u));
        e.playerSlot = static_cast<u8>(rng.below(8u));
        ring.push(e);
        if ((it & 7) == 0)
        {
            ring.tickAge();
        }
        CHECK(ring.count <= extra::kHeatmapRing);
    }
}
