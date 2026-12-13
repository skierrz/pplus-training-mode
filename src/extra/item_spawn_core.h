#pragma once

#include <string.h>
#include <types.h>

// Portable C++03 universal item spawn, ItemEx 0x4B archive gating, explosive
// fuse keep-alive, and 4-item FIFO tracking core for Project+ 3.2.1b.
// Zero Brawl headers; compiles identically on PowerPC (MWCC 4.2) and PC host.
namespace tm {
namespace extra {

    // Canonical item list shared by General Lab (Stage & Cast > Items) and Item Training.
    enum ItemChoice {
        kItemAuto = 0,
        kItemBanana = 1,
        kItemPeachTurnip = 2,
        kItemLinkBomb = 3,
        kItemSnakeGrenade = 4,
        kItemBobOmb = 5,
        kItemMrSaturn = 6,
        kItemCapsule = 7,
        kItemBat = 8,
        kItemChoiceCount = 9
    };

    enum ItemFuseMode {
        kItemFuseNormal = 0,
        kItemFuseInfinite = 1,
        kItemFuseModeCount = 2
    };

    // Verified Brawl / P+ 3.2.1b itKind IDs (it/it_create.h) and ftKind IDs (ft/ft_entry.h).
    enum {
        kItemKindNone = -1,
        kItemKindBananaPeel = 0x02,
        kItemKindBobOmb = 0x06,
        kItemKindCapsule = 0x09,
        kItemKindMrSaturn = 0x13,
        kItemKindHomeRunBat = 0x21,
        kItemKindItemEx = 0x4B,
        kItemKindLinkBomb = 0x55,
        kItemKindPeachTurnip = 0x56,
        kItemKindRobGyro = 0x57,
        kItemKindSnakeGrenade = 0x59,
        kItemKindToonLinkBomb = 0x5B,

        kItemFtLink = 0x02,
        kItemFtPeach = 0x0C,
        kItemFtDiddy = 0x1B,
        kItemFtRob = 0x23,
        kItemFtToonLink = 0x29,
        kItemFtSnake = 0x2E,

        // Verified P+ 3.2.1b explosive item work vars and fuse durations.
        kItemWorkFuseCounter = 0x1000000B, // LA-Basic[11]
        kItemWorkBobOmbWalkFlag = 0x12000000,
        kItemFuseSnakeGrenadeFrames = 90,
        kItemFuseBombFrames = 300,
        kItemFuseBobOmbWalkFrames = 240,
        kItemFuseBobOmbIdleFrames = 480,

        kItemNoInstanceId = -1,
        kItemFifoCapacity = 4
    };

    // Returns the native signature item kind for item-pulling fighters, or kItemKindNone.
    static inline s16 nativeSignatureItemKind(int ftKind)
    {
        static const u8 kPairs[12] = {
            kItemFtPeach,    kItemKindPeachTurnip,
            kItemFtDiddy,    kItemKindBananaPeel,
            kItemFtLink,     kItemKindLinkBomb,
            kItemFtToonLink, kItemKindToonLinkBomb,
            kItemFtRob,      kItemKindRobGyro,
            kItemFtSnake,    kItemKindSnakeGrenade
        };
        for (int i = 0; i < 12; i += 2)
        {
            if (ftKind == static_cast<int>(kPairs[i]))
            {
                return static_cast<s16>(kPairs[i + 1]);
            }
        }
        return kItemKindNone;
    }

    // Maps canonical ItemChoice -> Brawl/P+ itKind. When `choice == kItemAuto`,
    // picks the fighter's signature item if resident, else Banana Peel (or Home-Run Bat
    // when `preferBatForAuto` is true for Z-Juggling).
    static inline s16 resolveUniversalItemKind(u8 choice, int p1FtKind, bool preferBatForAuto)
    {
        u8 c = choice < kItemChoiceCount ? choice : static_cast<u8>(kItemAuto);
        if (c == kItemAuto)
        {
            s16 nat = nativeSignatureItemKind(p1FtKind);
            if (nat != kItemKindNone)
            {
                return nat;
            }
            return preferBatForAuto ? kItemKindHomeRunBat : kItemKindBananaPeel;
        }
        static const u8 kMap[kItemChoiceCount] = {
            kItemKindBananaPeel,
            kItemKindBananaPeel,
            kItemKindPeachTurnip,
            kItemKindLinkBomb,
            kItemKindSnakeGrenade,
            kItemKindBobOmb,
            kItemKindMrSaturn,
            kItemKindCapsule,
            kItemKindHomeRunBat
        };
        return static_cast<s16>(kMap[c]);
    }

    // Raw 0x55 var 0 is Double Cherry in P+ 3.2.1b; real Link Bomb (0x55) and
    // Toon Link Bomb (0x5B) live in fighter-owned ItemEx 0x4B archives.
    static inline bool itemKindUsesItemEx4B(s16 kind)
    {
        return kind == kItemKindLinkBomb || kind == kItemKindToonLinkBomb;
    }

    // Returns the required resident fighter ftKind for fighter-packed item archives,
    // or -1 for universal ItmCommon items safe on all 45 fighters.
    static inline int itemKindRequiredResidentFighter(s16 kind)
    {
        if (kind == kItemKindLinkBomb) return kItemFtLink;
        if (kind == kItemKindToonLinkBomb) return kItemFtToonLink;
        if (kind == kItemKindRobGyro) return kItemFtRob;
        return -1;
    }

    // True when `arcKind / arcVariation` is a valid P+ ItemEx 0x4B fighter archive
    // matching `targetBaseKind` (0x55 Link Bomb or 0x5B Toon Link Bomb).
    static inline bool itemArchiveMatchesItemEx(s32 arcKind, u32 arcVariation, s16 targetBaseKind)
    {
        return arcKind == kItemKindItemEx && arcVariation > 0xFFFFu
               && (arcVariation & 0xFFu) == static_cast<u32>(targetBaseKind);
    }

    // Returns minimum LA-Basic[11] fuse frames to maintain under Item Fuse: Infinite,
    // or 0 if the item is not a timed explosive. Never matches raw 0x55 var 0 (Double Cherry).
    static inline s32 itemFuseMinFrames(s32 itKind, u32 variation, bool bobOmbWalkFlag)
    {
        if (itKind == kItemKindSnakeGrenade)
        {
            return kItemFuseSnakeGrenadeFrames;
        }
        if (itKind == kItemKindBobOmb)
        {
            return bobOmbWalkFlag ? kItemFuseBobOmbWalkFrames : kItemFuseBobOmbIdleFrames;
        }
        if (itKind == kItemKindItemEx && variation > 0xFFFFu)
        {
            u32 base = variation & 0xFFu;
            if (base == static_cast<u32>(kItemKindLinkBomb) || base == static_cast<u32>(kItemKindToonLinkBomb))
            {
                return kItemFuseBombFrames;
            }
        }
        else if ((itKind == kItemKindLinkBomb || itKind == kItemKindToonLinkBomb) && variation > 0xFFFFu)
        {
            return kItemFuseBombFrames;
        }
        return 0;
    }

    // Clamps LA-Basic[11] upward ONLY while live (status not 0/6/7) and strictly > 0,
    // so already-detonating items finish cleanly without stuck VFX.
    static inline bool itemFuseShouldClamp(s32 curCounter, s32 statusKind, s32 minCounter)
    {
        if (minCounter <= 0 || curCounter <= 0 || curCounter >= minCounter)
        {
            return false;
        }
        return statusKind != 0 && statusKind != 6 && statusKind != 7;
    }

    // Fixed 4-slot FIFO ring tracking mod-spawned item instance IDs (never native articles).
    struct ItemFifoRing {
        s32 ids[kItemFifoCapacity];
        u8 count;
    };

    static inline void itemFifoReset(ItemFifoRing& r)
    {
        for (int i = 0; i < kItemFifoCapacity; i++)
        {
            r.ids[i] = kItemNoInstanceId;
        }
        r.count = 0u;
    }

    static inline void itemFifoCompactAlive(ItemFifoRing& r, u8 aliveMask)
    {
        u8 dst = 0u;
        for (u8 i = 0u; i < r.count && i < kItemFifoCapacity; i++)
        {
            if (((aliveMask >> i) & 1u) != 0u && r.ids[i] != kItemNoInstanceId)
            {
                r.ids[dst++] = r.ids[i];
            }
        }
        for (u8 i = dst; i < kItemFifoCapacity; i++)
        {
            r.ids[i] = kItemNoInstanceId;
        }
        r.count = dst;
    }

    static inline bool itemFifoRemoveId(ItemFifoRing& r, s32 id)
    {
        for (u8 i = 0u; i < r.count && i < kItemFifoCapacity; i++)
        {
            if (r.ids[i] == id)
            {
                for (u8 j = i; j + 1u < r.count; j++)
                {
                    r.ids[j] = r.ids[j + 1u];
                }
                r.count--;
                r.ids[r.count] = kItemNoInstanceId;
                return true;
            }
        }
        return false;
    }

    // Appends `newId`. When full (4 live items), evicts oldest (`ids[0]`) into `outEvictId`.
    static inline void itemFifoPush(ItemFifoRing& r, s32 newId, s32& outEvictId)
    {
        outEvictId = kItemNoInstanceId;
        if (newId == kItemNoInstanceId)
        {
            return;
        }
        itemFifoRemoveId(r, newId);
        if (r.count >= kItemFifoCapacity)
        {
            outEvictId = r.ids[0];
            for (u8 i = 0u; i + 1u < kItemFifoCapacity; i++)
            {
                r.ids[i] = r.ids[i + 1u];
            }
            r.ids[kItemFifoCapacity - 1] = newId;
            r.count = kItemFifoCapacity;
        }
        else
        {
            r.ids[r.count++] = newId;
        }
    }

    // Computes a stage-safe ground spawn point slightly in front of P1 when P1's hand is full.
    static inline void computeLabItemGroundPos(float p1X, float p1Y, float p1Lr, bool hasGeom,
                                               float stageLeftX, float stageRightX,
                                               float& outX, float& outY)
    {
        float lr = p1Lr < 0.0f ? -1.0f : 1.0f;
        float x = p1X + lr * 10.0f;
        if (hasGeom && stageRightX - stageLeftX > 12.0f)
        {
            float lo = stageLeftX + 4.0f;
            float hi = stageRightX - 4.0f;
            if (x < lo) x = lo;
            if (x > hi) x = hi;
        }
        outX = x;
        outY = p1Y + 2.0f;
    }

} // namespace extra
} // namespace tm
