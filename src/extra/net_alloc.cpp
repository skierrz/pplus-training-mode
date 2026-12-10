#define TM_EXTRA_OUTOFLINE_IMPL 1
#include "extra/net_alloc.h"

#include <cstdarg>
#include <cstdio>
#include <ft/ft_common_data_accesser.h>
#include <ft/ft_entry_manager.h>
#include <gf/gf_heap_manager.h>
#include <gf/gf_memory_pool.h>
#include <memory.h>
#include <so/so_module_accesser.h>
#include <so/so_value_accesser.h>
#include <st/st_utility.h>
#include <st/stage.h>
#include <string.h>

#include "main/services.h"
#include "shared/game/code_probe.h"
#include "shared/game/heap.h"
#include "shared/game/mem.h"
#include "shared/game/stick.h"
#include "shared/log.h"
#include "shared/math_util.h"
#include "shared/version.h"
#ifdef TM_PERF
#include "shared/perf.h"
#endif

namespace tm {
namespace extra {
    namespace {
        // Single contiguous Heaps::Network slab for all resident extra buffers
        // (eliminates ~20 separate pool headers and prevents fragmenting
        // Heaps::Network against P+'s 0x10BA20 costume decompression buffer).
        // Sized per mode via setArenaHint() (60-68 KiB Training/Replay, 56-60 KiB VS).
        enum {
#if TM_TEST_TELEMETRY
            kArenaDefault = 72 * 1024,
#else
            kArenaDefault = 64 * 1024,
#endif
            kArenaMax = 144 * 1024,
            kCostumeReserve = game::kCostumeReserve
        };

        u8* s_arena = NULL;
        u32 s_arenaUsed = 0;
        u32 s_arenaCap = 0;
        u32 s_arenaHint = kArenaDefault;
        u32 s_arenaRefs = 0;
        bool s_arenaFailed = false;
        char* s_logBuf = NULL;
    }

    void setArenaHint(u32 bytes)
    {
        u32 cap = (bytes + 31u) & ~31u;
        if (cap == 0u)
        {
            cap = kArenaDefault;
        }
        else if (cap > kArenaMax)
        {
            cap = kArenaMax;
        }
        s_arenaHint = cap;
        if (s_arena == NULL)
        {
            s_arenaFailed = false;
        }
    }

    void logf(const char* fmt, ...)
    {
#ifdef TM_PERF
        perf::add(perf::kCountLogs, 1);
#endif
        char fallback[160];
        char* buf = s_logBuf;
        u32 cap = 256u;
        if (buf == NULL)
        {
            if (s_arena != NULL && s_arenaCap - s_arenaUsed >= 256u)
            {
                s_logBuf = reinterpret_cast<char*>(s_arena + s_arenaUsed);
                s_arenaUsed += 256u;
                buf = s_logBuf;
            }
            else
            {
                buf = fallback;
                cap = sizeof(fallback);
            }
        }
        va_list args;
        va_start(args, fmt);
        int n = vsnprintf(buf, cap, fmt, args);
        va_end(args);
        buf[cap - 1u] = '\0';
        // Preserve trailing newline on truncation so OSReport always flushes the line.
        if ((n < 0 || static_cast<u32>(n) >= cap) && cap >= 2u && fmt != NULL)
        {
            u32 flen = static_cast<u32>(strlen(fmt));
            if (flen > 0u && fmt[flen - 1u] == '\n')
            {
                buf[cap - 2u] = '\n';
            }
        }
        main::services().log("[" TM_PLUGIN_NAME "] %s", buf);
    }

    static Heaps::HeapType selectExtraNetHeap(u32& outReserve)
    {
        if (game::isRam(gfHeapManager::getHeap(Heaps::Network)))
        {
            outReserve = static_cast<u32>(kCostumeReserve);
            return Heaps::Network;
        }
        outReserve = static_cast<u32>(game::kTechqniqFallbackReserve);
        return Heaps::FighterTechqniq;
    }

    void* allocNetTransientZero(u32 bytes)
    {
        u32 need = (bytes + 31u) & ~31u;
        if (need == 0)
        {
            return NULL;
        }
        u32 reserve = static_cast<u32>(kCostumeReserve);
        Heaps::HeapType target = selectExtraNetHeap(reserve);
        game::HeapUsage u;
        u.largest = 0;
        static const u32 kBlockHeader = 0x20u;
        if (!game::heapUsage(target, u) || u.largest < reserve + kBlockHeader
            || u.largest - reserve - kBlockHeader < need)
        {
            TM_LOG("extra: net_alloc refused %u B (largest %x, reserve %x)\n", need, u.largest, reserve);
            return NULL;
        }
        void* p = gfMemoryPool::alloc(gfHeapManager::getHeap(target), need, 32);
        if (!game::isRam(p))
        {
            TM_LOG("extra: net_alloc failed %u B\n", need);
            return NULL;
        }
        memset(p, 0, need);
        return p;
    }

    void* allocNetZero(u32 bytes)
    {
        u32 need = (bytes + 31u) & ~31u;
        if (need == 0)
        {
            return NULL;
        }
        if (s_arena == NULL && !s_arenaFailed && need <= s_arenaHint)
        {
            u32 reserve = static_cast<u32>(kCostumeReserve);
            Heaps::HeapType target = selectExtraNetHeap(reserve);
            game::HeapUsage u;
            u.largest = 0;
            u32 cap = s_arenaHint;
            if (game::heapUsage(target, u) && u.largest >= cap + reserve + 0x20u)
            {
                void* slab = gfMemoryPool::alloc(gfHeapManager::getHeap(target), cap, 32);
                if (game::isRam(slab))
                {
                    s_arena = static_cast<u8*>(slab);
                    s_arenaUsed = 0;
                    s_arenaCap = cap;
                    s_arenaRefs = 0;
                }
                else
                {
                    s_arenaFailed = true;
                }
            }
            else
            {
                s_arenaFailed = true;
            }
        }
        if (s_arena != NULL && need <= s_arenaCap - s_arenaUsed)
        {
            void* p = s_arena + s_arenaUsed;
            s_arenaUsed += need;
            s_arenaRefs++;
            memset(p, 0, need);
            return p;
        }
        return allocNetTransientZero(need);
    }

    void* allocStockOrNetZero(u32 bytes)
    {
        u32 need = (bytes + 31u) & ~31u;
        const u32 kStockFloor = game::kStockPackReserve + game::kPoolBlockHeader;
        game::HeapUsage u;
        if (need != 0 && game::code_probe::resolve50ccStockHandle() != 0u && game::heapUsage(0x3Du, u)
            && u.largest >= kStockFloor && u.largest - kStockFloor >= need)
        {
            const char* hn = game::heapName(0x3Du);
            if (strcmp(hn, "StockResource") == 0)
            {
                void* p = gfMemoryPool::alloc(gfHeapManager::getHeap(static_cast<Heaps::HeapType>(0x3Du)), need, 32);
                if (game::isRam(p))
                {
                    memset(p, 0, need);
                    return p;
                }
            }
        }
        // Standalone Network block on fallback so large buffers (e.g. MenuDescNet
        // 42.9 KiB on non-50CC or huge HD stock packs) never overflow s_arena.
        return allocNetTransientZero(need);
    }

    void freeNetRaw(void* ptr)
    {
        if (s_arena != NULL)
        {
            u32 a = reinterpret_cast<u32>(ptr);
            u32 lo = reinterpret_cast<u32>(s_arena);
            if (a >= lo && a < lo + s_arenaCap)
            {
                if (s_arenaRefs > 0)
                {
                    s_arenaRefs--;
                }
                if (s_arenaRefs == 0)
                {
                    free(s_arena);
                    s_arena = NULL;
                    s_arenaUsed = 0;
                    s_arenaCap = 0;
                    s_arenaFailed = false;
                    s_logBuf = NULL;
                }
                return;
            }
        }
        if (game::isRam(ptr))
        {
            free(ptr);
        }
    }

    void* freeNetNull(void* ptr)
    {
        if (ptr != NULL)
        {
            freeNetRaw(ptr);
        }
        return NULL;
    }

    void freeNetSlot(void** slot)
    {
        if (slot != NULL && *slot != NULL)
        {
            freeNetRaw(*slot);
            *slot = NULL;
        }
    }

#ifdef __MWERKS__
#pragma force_active on
#endif
    Stage* extraStage()
    {
        return g_Stage;
    }

    ftEntryManager* extraEntryManager()
    {
        return g_ftEntryManager;
    }

    ftEntry* extraEntry(int entryId)
    {
        ftEntryManager* entries = g_ftEntryManager;
        return game::isRam(entries) ? entries->getEntity(entryId) : NULL;
    }

    const void* extraFtCommonData(int ftKind)
    {
        return g_ftCommonDataAccesser.getData(static_cast< ::ftKind>(ftKind));
    }

    float extraConstFloat(soModuleAccesser* acc, u32 id)
    {
        return soValueAccesser::getConstantFloat(acc, id, 0);
    }

    s32 extraConstInt(soModuleAccesser* acc, u32 id)
    {
        return soValueAccesser::getConstantInt(acc, id, 0);
    }

    bool extraRayCheck(Vec3f* pos, Vec3f* dir, Vec3f* hit, Vec3f* normal, bool passThrough, grCollision* col,
                       bool b2, u8 mask)
    {
        return stRayCheck(pos, dir, hit, normal, passThrough, col, b2, mask);
    }

    float i2f(s32 v) { return static_cast<float>(v); }
    float u2f(u32 v) { return static_cast<float>(v); }
    s32 f2i(float v) { return static_cast<s32>(v); }
    float i2fScale(s32 v, float s) { return static_cast<float>(v) * s; }
    float minf(float a, float b) { return math::minf(a, b); }
    float maxf(float a, float b) { return math::maxf(a, b); }
    float clampf(float v, float lo, float hi) { return math::clampf(v, lo, hi); }
    float floatAt(const void* base, u32 offset)
    {
        return *reinterpret_cast<const float*>(reinterpret_cast<u32>(base) + offset);
    }

    const void* workBank(const soModuleEnumeration* m, u32 which)
    {
        if (m == NULL || !game::isRam(m->m_workManageModule))
        {
            return NULL;
        }
        const void* w = reinterpret_cast<const void*>(game::wordAt(m->m_workManageModule, which));
        return game::isRam(w) ? w : NULL;
    }

    s32 workInt(const soModuleEnumeration* m, u32 which, u32 index)
    {
        const void* w = workBank(m, which);
        if (w == NULL || index >= game::wordAt(w, 0x10))
        {
            return 0;
        }
        const s32* ints = reinterpret_cast<const s32*>(game::wordAt(w, 0x0C));
        return game::isRam(ints) ? ints[index] : 0;
    }

    float workFloat(const soModuleEnumeration* m, u32 which, u32 index)
    {
        const void* w = workBank(m, which);
        if (w == NULL || index >= game::wordAt(w, 0x18))
        {
            return 0.0f;
        }
        const float* flts = reinterpret_cast<const float*>(game::wordAt(w, 0x14));
        return game::isRam(flts) ? flts[index] : 0.0f;
    }

    bool workBit(const soModuleEnumeration* m, u32 which, u32 index)
    {
        const void* w = workBank(m, which);
        u32 wordIdx = index >> 5;
        if (w == NULL || wordIdx >= game::wordAt(w, 0x20))
        {
            return false;
        }
        const u32* words = reinterpret_cast<const u32*>(game::wordAt(w, 0x1C));
        return game::isRam(words) && ((words[wordIdx] >> (index & 31u)) & 1u) != 0u;
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif
}
}
