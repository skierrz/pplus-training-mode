#pragma once

#include <types.h>

// Pure C++03 sound-group handle reconciliation for savestate capture/restore.
// Verifies that dynamic sound groups (Assist heapIdx 2, Pokemon/Enemy heapIdx
// 3..6) in Brawl's sndHeapSys table (g_sndSystem + 0x2D0, 30 x 20-byte entries)
// match the saved count and still hold every saved itArchive's m_soundGroup,
// resolving updated handles so restored itArchive->m_32 (+0x20) never leaks
// sndHeapSys quota or triggers an invalid SoundHeap::LoadState pop on despawn.
namespace tm {
namespace savestate {
    enum {
        kMaxSavedSndArcs = 16,
        kMaxSndEntries = 30,
        kMaxSndHeaps = 12
    };

    // Exact 20-byte sndHeapSys entry layout (RSBE01 rev 2 fn_8007A5EC / fn_8007A79C).
    struct SndGroupEntry {
        u32 heapIdx;    // +0x00: SoundHeap index 0..11 (2 = Assist, 3..6 = Pokemon/Enemy)
        u32 sndGroupId; // +0x04: SndGroupID checked by isSoundGroupLoaded
        s32 handle;     // +0x08: (tag << 16) | (heapIdx << 8) | saveLevel (= itArchive::m_32)
        u32 byteSize;   // +0x0C: bytes charged to m_heapCurrSizeArr[heapIdx]
        u8 inUse;       // +0x10: 1 = active, 0 = free
        u8 tag;         // +0x11: tag byte embedded in handle[23:16]
        u16 pad;        // +0x12
    };

    struct SavedSndArc {
        u32 arcAddr;  // itArchive* address in ItemInstance / System
        u32 sndGroup; // itArchive::m_soundGroup (+0x1C)
        s32 handle;   // itArchive::m_32 (+0x20): >= 0 if owner, -1 if non-owner
    };

    inline bool isDynamicSndHeap(u32 heapIdx)
    {
        return heapIdx == 2u || (heapIdx >= 3u && heapIdx <= 6u);
    }

    inline u8 countDynSndGroups(const SndGroupEntry* entries)
    {
        if (entries == NULL)
        {
            return 0u;
        }
        u8 count = 0u;
        for (u32 i = 0; i < kMaxSndEntries; i++)
        {
            if (entries[i].inUse != 0u && isDynamicSndHeap(entries[i].heapIdx))
            {
                count++;
            }
        }
        return count;
    }

    // Pre-restore verification and owner handle resolution (read-only on game RAM).
    // Returns true iff live dynamic group count matches `savedDynCount` and every
    // saved itArchive's sound group is still active, writing resolved itArchive::m_32
    // handles to `resolvedOut[0..arcCount-1]` with zero duplicate owner claims.
    inline bool resolveSndArcHandles(const SndGroupEntry* entries, u8 savedDynCount,
                                     const SavedSndArc* arcs, u8 arcCount, bool overflowed,
                                     s32* resolvedOut)
    {
        if (entries == NULL || overflowed || arcCount > kMaxSavedSndArcs)
        {
            return false;
        }
        if (countDynSndGroups(entries) != savedDynCount)
        {
            return false;
        }
        u32 claimedMask = 0u;
        u32 resolvedMask = 0u;
        // Pass 1: verify non-owner references and lock exact handle matches so
        // an earlier moved owner never steals another owner's exact live handle.
        for (u8 k = 0; k < arcCount; k++)
        {
            const SavedSndArc& a = arcs[k];
            if (a.handle < 0)
            {
                bool present = false;
                for (u32 i = 0; i < kMaxSndEntries; i++)
                {
                    if (entries[i].inUse != 0u && entries[i].heapIdx < kMaxSndHeaps
                        && entries[i].sndGroupId == a.sndGroup)
                    {
                        present = true;
                        break;
                    }
                }
                if (!present)
                {
                    return false;
                }
                resolvedOut[k] = -1;
                resolvedMask |= (1u << k);
                continue;
            }
            for (u32 i = 0; i < kMaxSndEntries; i++)
            {
                if ((claimedMask & (1u << i)) != 0u)
                {
                    continue;
                }
                if (entries[i].inUse != 0u && entries[i].heapIdx < kMaxSndHeaps
                    && entries[i].sndGroupId == a.sndGroup && entries[i].handle == a.handle)
                {
                    claimedMask |= (1u << i);
                    resolvedOut[k] = entries[i].handle;
                    resolvedMask |= (1u << k);
                    break;
                }
            }
        }
        // Pass 2: rebind remaining moved owners to unclaimed matching group handles.
        for (u8 k = 0; k < arcCount; k++)
        {
            if ((resolvedMask & (1u << k)) != 0u)
            {
                continue;
            }
            const SavedSndArc& a = arcs[k];
            int pick = -1;
            for (u32 i = 0; i < kMaxSndEntries; i++)
            {
                if ((claimedMask & (1u << i)) != 0u)
                {
                    continue;
                }
                if (entries[i].inUse != 0u && entries[i].heapIdx < kMaxSndHeaps
                    && entries[i].sndGroupId == a.sndGroup)
                {
                    pick = static_cast<int>(i);
                    break;
                }
            }
            if (pick < 0)
            {
                return false;
            }
            claimedMask |= (1u << static_cast<u32>(pick));
            resolvedOut[k] = entries[pick].handle;
        }
        return true;
    }
}
}
