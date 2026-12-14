#pragma once

#include <OS/OSLink.h>
#include <gf/gf_heap_manager.h>
#include <types.h>

#include "main/savestate/rle_codec.h"
#include "main/savestate/snapshot.h"
#include "main/savestate/snd_reconcile.h"
#include "shared/game/heap.h"
#include "shared/game/mem.h"
#include "shared/pplus_addrs.h"

namespace tm {
namespace savestate {
    enum {
        kHeapCount = 0x47,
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
        kHeapStockResource = 0x3D,
        kStockResourceHash = 0xF13B4205u,
        kStockReserve = game::kStockPackReserve,
        kMinCompactThreshold = 1572864u,
        kMaxDataSlices = 16,
        kMaxDataBaseBytes = 917504u,
        kMinDataBaseBankBytes = 6815744u,
        kMinDataBaseSliceBytes = 16384u,
        kRestoreTileBytes = 16384,
        kIrqYieldBytes = 65536,
        kPadPendingSamples = 0x30,
        kModeStage = 0x1A,
        kModePlayers = 0x98,
        kModePlayerSize = 0x5C,
        kPlayers = 4,
        kSampleWords = 64
    };

    struct Range {
        u32 addr;
        u32 len;
    };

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

    struct Slot {
        bool valid;
        bool usesDataBase;
        u32 baseGen;
        u32 lo[kMaxChunks];
        u32 hi[kMaxChunks];
        u32 tailChunk;
        u32 tailPos;
        u32 checksum;
        u32 layout;
        u32 archives;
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

    struct Writer {
        Slot* slot;
        u32 limitChunk;
        u32 limitPos;
        u32 chunk;
        u32 pos;
        u32 pendingLo;
        u32 pendingHi;
        bool overflow;
        bool measureOnly;
        bool needV3Walk;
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

    namespace snap_detail {
        extern Chunk s_chunks[kMaxChunks];
        extern u32 s_chunkCount;
        extern SnapshotNet* s_net;
        extern Range s_own[kMaxOwnExclusions];
        extern u8 s_droppedMask;
        extern u32 s_dataBaseCount;
        extern u32 s_baseEndPos;
        extern u32 s_dataBaseGen;
        extern u32 s_dataBaseChecksum;
        extern u32 s_maxObservedSlotBytes;

        static inline u32 field(u32 address, u32 offset)
        {
            return *reinterpret_cast<const u32*>(address + offset);
        }

        static inline u32 poolOf(u32 id)
        {
            u32 pool = reinterpret_cast<u32>(g_HeapInfos[id].m_memoryPool);
            return game::isRam(reinterpret_cast<void*>(pool)) ? pool : 0;
        }

        u32 hashPayload(u32 h, u32 bytes, const u32* data);
        u32 hashRecord(u32 h, const RecordHeader& head, const u32* data);

        bool ensureNet();
        u32 fnv1aStr(const char* s);
        void storeCacheRangeNoSync(u32 addr, u32 len);
        void copy(void* dst, const void* src, u32 n);
        bool overlapsExcluded(u32 lo, u32 hi);
        bool isAllowedRecordSpan(u32 addr, u32 len);
        void copyYielded(Writer& w, void* dst, const void* src, u32 n);
        const OSSectionInfo* foreignModuleSections(OSModuleInfo* m, u32& countOut);
        bool walkAll(Writer& w, u32* layout, u32* archives);
        bool readSetup(u8* out);
        bool fingerprint(u32& layout, u32& archives);
        u32 tmsCodesetSig();
        u32 firstFixedAddr();

        struct TmsBankView {
            SnapshotNet* net;
            const Chunk* chunks;
            u32 chunkCount;
            u32 baseEndPos;
            u32 dataBaseCount;
            u32 dataBaseChecksum;
            u32 dataBaseGen;
            u32* maxObservedSlotBytes;
            u32 fixed0;
            u32 bankCapacity;
            u8* droppedMask;
        };

        // Defined in snapshot_bank.cpp:
        void waitGpuIdle();
        void ensureDataBaseline(bool legacy);
        bool checkSlot(const Slot& slot, u32& sum);
        u32 checksumSlot(const Slot& slot);
        bool hasChunkHeap(u8 heapId);
        bool takeBuffers();
        bool firstOf(const Slot& slot, u32& chunk, u32& pos);
        bool lastOf(const Slot& slot, u32& chunk, u32& pos);
        bool compactSlots(u32& outChunk, u32& outPos);
        void tmsBankView(TmsBankView& out);
        bool write(Slot& slot, u32 chunk, u32 pos, u32 limitChunk, u32 limitPos, bool legacy, Writer& w, bool& walked,
                   u32* layout, u32* archives);
        bool placeAndWrite(int which, bool legacy, bool allowEvict, Writer& w, bool& walked, u32* layout,
                           u32* archives);

        // Defined in snapshot_sound.cpp:
        const SndGroupEntry* liveSndEntries();
        bool reconcileSoundHandles(const Slot& slot, s32* resolvedHandles);
        void captureSoundState(Slot& slot);
        u32 applySoundHandlePatches(const Slot& slot, const s32* resolvedHandles, bool legacyFlush);
        void logSoundHandlePatches(const Slot& slot, const s32* resolvedHandles, u32 patchedMask);
    }
}
}
