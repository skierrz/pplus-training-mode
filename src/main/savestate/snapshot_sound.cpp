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
#include "main/savestate/snapshot_internal.h"

namespace tm {
namespace savestate {
    using namespace snap_detail;

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    const SndGroupEntry* snap_detail::liveSndEntries()
    {
        const void* sys = *reinterpret_cast<const void* const*>(addrs::dol::kSndSystemPtr);
        if (!game::isRamWord(sys, 0x2D0u))
        {
            return NULL;
        }
        u32 entriesAddr = game::wordAt(sys, 0x2D0u);
        return game::isRamSpan(entriesAddr, kMaxSndEntries * sizeof(SndGroupEntry))
                   ? reinterpret_cast<const SndGroupEntry*>(entriesAddr)
                   : NULL;
    }

    void snap_detail::captureSoundState(Slot& slot)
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
            if (game::isRamSpan(reinterpret_cast<u32>(units), 128u * sizeof(*units)))
            {
                for (u32 i = 0; i < 128u; i++)
                {
                    if (!units[i].m_inUse)
                    {
                        continue;
                    }
                    itArchive* arc = units[i].m_element;
                    if (!game::isRamWord(arc, 0x20u))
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
    u32 snap_detail::applySoundHandlePatches(const Slot& slot, const s32* resolvedHandles, bool legacyFlush)
    {
        if (!slot.hasSndSnapshot)
        {
            return 0u;
        }
        u32 patchedMask = 0u;
        for (u8 k = 0; k < slot.sndArcCount; k++)
        {
            const SavedSndArc& a = slot.sndArcs[k];
            if (a.handle < 0)
            {
                continue;
            }
            if (!game::isRamWord(reinterpret_cast<void*>(a.arcAddr), 0x20u))
            {
                continue;
            }
            if (field(a.arcAddr, 0x1Cu) != a.sndGroup)
            {
                continue;
            }
            s32 curHandle = static_cast<s32>(field(a.arcAddr, 0x20u));
            if (curHandle == resolvedHandles[k])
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

    void snap_detail::logSoundHandlePatches(const Slot& slot, const s32* resolvedHandles, u32 patchedMask)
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

    bool snap_detail::reconcileSoundHandles(const Slot& slot, s32* resolvedHandles)
    {
        if (!slot.hasSndSnapshot)
        {
            return true;
        }
        return resolveSndArcHandles(liveSndEntries(), slot.dynSndGroupCount, slot.sndArcs, slot.sndArcCount,
                                    slot.sndArcOverflow, resolvedHandles);
    }

    // Places slot `which` into the largest free gap (compacting if fragmented);
    // recording capture may evict quick slots if room is tight, while quick
}
}
