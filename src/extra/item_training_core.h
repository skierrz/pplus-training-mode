#pragma once

#include <string.h>
#include <types.h>

#include "extra/drill_footstool_agt_core.h"
#include "shared/game/status_ids.h"
#include "shared/math_util.h"

// Pure portable C++03 Item Training core for Project+ 3.2.1.
// Zero Brawl runtime headers, zero GX/UI dependencies; compiles on both
// PowerPC (MWCC 4.2) and PC host tests (`make check-host`).
//
// Shares `FaEvent` / `kFaMaxEvents` and P+ 3.2.1 status / LA-Basic[81]
// conventions with `drill_footstool_agt_core.h` without duplicating AGT /
// footstool machinery:
//   - Fighter-aware item roster resolution (`Auto (Fighter)` + Stage-0 verified items)
//   - 1-active-item cap + Auto-Refill (`On Empty` 20f delay, `Manual`, D-Pad Right)
//   - 5 focus detectors (Free Item Lab, AGT, Grounded Glide Toss,
//     Plat Z-Drop & Recatch, Z-Juggling)
//   - Unified read-only `ItemHudView` for GX Timing Strip & 2-row Panel B
namespace tm {
namespace extra {

    enum ItemTrainingFocus {
        kItemFocusFreeLab = 0,
        kItemFocusAgt = 1,
        kItemFocusGlideToss = 2,
        kItemFocusPlatZDrop = 3,
        kItemFocusZJuggle = 4,
        kItemFocusCount = 5
    };

    // Curated item choices verified 100% leak-free, model-valid, and crash-free
    // on non-owner fighters in Stage-0 strict-Wii MMU probing:
    //   - Passed: Banana (0x02), Home-Run Bat (0x21), Capsule (0x09),
    //             Mr. Saturn (0x13), Bob-omb (0x06), Peach Turnip (0x56),
    //             Link Bomb (0x55), Snake Grenade (0x59).
    //   - Excluded: R.O.B. Gyro (0x57, missing common BRRES, hangs on throw),
    //               Toon Link Bomb (0x5B, missing common BRRES/Param, hangs on spawn).
    enum ItemChoice {
        kItemAuto = 0,
        kItemBanana = 1,
        kItemBat = 2,
        kItemCapsule = 3,
        kItemMrSaturn = 4,
        kItemBobOmb = 5,
        kItemPeachTurnip = 6,
        kItemLinkBomb = 7,
        kItemSnakeGrenade = 8,
        kItemChoiceCount = 9
    };

    enum ItemRefillMode {
        kRefillOnEmpty = 0,
        kRefillManual = 1,
        kRefillModeCount = 2
    };

    enum ItemGrade {
        kItemGradeNone = 0,
        kItemGradeEmerald = 1, // f1 AGT/Glide Toss, <=15f Plat Z-Drop, 2+ Z-Juggle
        kItemGradeGold = 2,    // f2 AGT/Glide Toss, <=30f Plat Z-Drop, 1st Z-Juggle hit
        kItemGradeAmber = 3,   // f3 AGT/Glide Toss, <=45f Plat Z-Drop
        kItemGradeMiss = 4     // un-canceled airdodge, full roll, missed Z-Drop recatch
    };

    enum ItemTechKind {
        kItemTechNone = 0,
        kItemTechAgt = 1,
        kItemTechGlideToss = 2,
        kItemTechPlatZDrop = 3,
        kItemTechZJuggle = 4
    };

    // Verified Brawl / P+ 3.2.1 itKind IDs (it/it_create.h) and ftKind IDs (ft/ft_entry.h).
    enum {
        kItemKindNone = -1,
        kItemKindBananaPeel = 0x02,
        kItemKindBobOmb = 0x06,
        kItemKindCapsule = 0x09,
        kItemKindMrSaturn = 0x13,
        kItemKindHomeRunBat = 0x21,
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

        // BaseItem::Status::Kind (it/item.h)
        kBaseItemStatusHave = 2,
        kBaseItemStatusFall = 3,
        kBaseItemStatusLanding = 4,
        kBaseItemStatusThrow = 5,
        kBaseItemStatusLost = 6,

        kItemNoInstanceId = -1,
        kItemAutoRefillDelayFrames = 20,
        kItemAgtWindowFrames = 3,
        kItemAgtMissAfterFrames = 4, // frame 5+ of Escape_Air without Item_Throw -> Miss
        kItemZDropWindowFrames = 45,
        kItemZDropEmeraldFrames = 15,
        kItemZDropGoldFrames = 30,
        kItemJuggleAssistWindow = 45,
        kItemJuggleDropGrace = 15,
        kItemJuggleMaxGap = 120,
        kItemMaxOpponents = kFaMaxOpponents
    };

    struct ResolvedItem {
        s16 itKind;
        u8 nativeArticle; // 1 = respect fighter's native Down-B / Neutral-B article limit
        u8 choice;        // normalized ItemChoice
    };

    struct ItemOpponentInput {
        s8 slot;
        s16 status;
        s16 hitstun;
        u8 airborne;
        u8 actionable;
        u8 outOfPlay;
        u8 hitReceived;
        u8 shieldReceived;
        u8 hitByItem;
    };

    struct ItemTrainingFrameInput {
        s32 frame;
        u8 active;
        u8 focus;      // ItemTrainingFocus
        u8 itemChoice; // ItemChoice
        u8 refillMode; // ItemRefillMode

        s8 p1Slot;
        s16 p1FtKind;
        s16 p1Status;
        s16 p1Hitstun;
        u8 p1Airborne;
        u8 p1OutOfPlay;
        u8 p1HoldingItem;
        s16 p1HeldKind;
        s32 p1LaBasic81; // LA-Basic[81] consecutive mid-air AGT count
        u8 p1EventCount;
        FaEvent p1Events[kFaMaxEvents];

        u8 trackedItemAlive;
        u8 itemOnPlatform;
        s8 itemStatus; // BaseItem::Status::Kind or -1 if none
        u8 manualRefillRequested; // D-Pad Right edge
        u8 spawnedThisFrame;      // 1 if runtime handed a fresh item before this step

        u8 opponentCount;
        ItemOpponentInput opponents[kItemMaxOpponents];
    };

    struct ItemSpawnAction {
        u8 removeTrackedItem; // 1 = remove removeInstanceId before spawning
        u8 requestSpawn;      // 1 = preload/spawn spawnKind and hand to P1
        s16 spawnKind;        // Brawl itKind to spawn
        s32 removeInstanceId; // tracked instance ID to remove, or kItemNoInstanceId
    };

    // Per-focus metrics (24 bytes, 4-byte aligned).
    struct ItemFocusStats {
        u16 hits;
        u16 misses;
        u16 streak;
        u16 bestStreak;
        u16 chain;
        u16 bestChain;
        u16 bestMetric; // fastest Z-Drop frames, best AGT chain, or best Z-Juggle count
        u8 lastTech;    // ItemTechKind
        u8 lastGrade;   // ItemGrade
        u8 lastTiming;  // f1-3 for AGT/Glide Toss, 1..45 for Plat Z-Drop, hits for Z-Juggle
        u8 lastOnPlat;
        s32 lastEventFrame;
    };

    // Unified read-only HUD view for GX Timing Strip and 2-row Panel B (44 bytes).
    struct ItemHudView {
        u8 active;
        u8 focus;
        u8 itemChoice;
        u8 refillMode;
        s16 resolvedItKind;
        u8 nativeArticle;
        u8 itemAlive;
        u8 p1HoldingItem;
        u8 refillPending;
        u8 refillCountdown; // frames remaining in 20f On-Empty delay (0..20)
        u8 timingTargetMax; // 3 for AGT/Glide Toss, 45 for Plat Z-Drop, 0 for Z-Juggle
        u8 lastEventSeq;    // wraps 0..255 on every graded event
        u8 pad;
        u16 attempts;
        u16 recatchCount; // Z-Juggle recatches in current chain (or fastest Z-Drop frames)
        u16 pad2;
        ItemFocusStats stats; // focused metrics (or Free Lab passive aggregate)
    };

    struct ItemTrainingCoreState {
        s32 trackedInstanceId;
        s16 activeResolvedKind;
        u8 activeNativeArticle;
        u8 initialSpawnDone;
        u8 manualSpawnQueued;
        u8 emptyFrames;
        u8 prevHoldingItem;
        u8 prevAirborne;

        s32 dodgeStartFrame;
        s16 dodgeStatus;
        u8 dodgeHadItem;
        u8 dodgeMissReported;
        s16 currentAgtChain; // live LA-Basic[81]
        s16 prevLaBasic81;
        u16 agtChainResetCount;

        u8 zdropPending;
        u8 zdropSawPlatform;
        s32 zdropStartFrame;

        s32 lastItemReleaseFrame;
        u8 juggleActive;
        s8 juggleTargetSlot;
        u16 juggleHits;
        u16 juggleItemHits;
        u16 juggleRecatches;
        u16 juggleDropFrames;
        u16 juggleLastCount;
        u16 juggleLastRecatches;
        u16 juggleBestRecatches;
        u16 juggleChainsCompleted;
        s32 juggleLastHitFrame;

        ItemFocusStats stats[kItemFocusCount];
        u8 eventSeq;
        ItemHudView hud;
    };

    static inline bool itemIsDodgeStatus(s16 s)
    {
        return static_cast<u32>(s - game::kStatusEscapeF)
               <= static_cast<u32>(game::kStatusEscapeAir - game::kStatusEscapeF);
    }

    static inline s16 nativeArticleKindForFighter(int ftKind)
    {
        const u8 pairs[12] = {
            kItemFtPeach,    kItemKindPeachTurnip,
            kItemFtDiddy,    kItemKindBananaPeel,
            kItemFtLink,     kItemKindLinkBomb,
            kItemFtToonLink, kItemKindToonLinkBomb,
            kItemFtRob,      kItemKindRobGyro,
            kItemFtSnake,    kItemKindSnakeGrenade
        };
        for (int i = 0; i < 12; i += 2)
        {
            if (ftKind == static_cast<int>(pairs[i]))
            {
                return static_cast<s16>(pairs[i + 1]);
            }
        }
        return kItemKindNone;
    }

    static inline bool isNativeItemFighter(int ftKind)
    {
        return nativeArticleKindForFighter(ftKind) != kItemKindNone;
    }

    static inline u8 itemGradeThrowFrame(u8 throwFrame)
    {
        return throwFrame <= 1u ? kItemGradeEmerald : (throwFrame == 2u ? kItemGradeGold : kItemGradeAmber);
    }

    static inline u8 itemGradeZDropFrames(u8 recatchFrames)
    {
        if (recatchFrames <= kItemZDropEmeraldFrames)
        {
            return kItemGradeEmerald;
        }
        if (recatchFrames <= kItemZDropGoldFrames)
        {
            return kItemGradeGold;
        }
        return recatchFrames <= kItemZDropWindowFrames ? kItemGradeAmber : kItemGradeMiss;
    }

    static inline void itemQueueRemove(ItemTrainingCoreState& st, ItemSpawnAction& a)
    {
        if (st.trackedInstanceId != kItemNoInstanceId)
        {
            a.removeTrackedItem = 1;
            a.removeInstanceId = st.trackedInstanceId;
            st.trackedInstanceId = kItemNoInstanceId;
        }
    }

    static inline void itemClearDodge(ItemTrainingCoreState& st)
    {
        st.dodgeStartFrame = -1;
        st.dodgeStatus = -1;
        st.dodgeHadItem = 0;
        st.dodgeMissReported = 0;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    inline ResolvedItem resolveItemKind(u8 choice, int p1FtKind, u8 focus)
    {
        ResolvedItem r;
        r.choice = choice < kItemChoiceCount ? choice : static_cast<u8>(kItemAuto);
        r.nativeArticle = 0;
        if (r.choice == kItemAuto)
        {
            s16 nat = nativeArticleKindForFighter(p1FtKind);
            if (nat != kItemKindNone)
            {
                r.itKind = nat;
                r.nativeArticle = 1;
            }
            else
            {
                r.itKind = (focus == kItemFocusZJuggle) ? kItemKindHomeRunBat : kItemKindBananaPeel;
            }
            return r;
        }
        const u8 map[kItemChoiceCount] = {
            kItemKindBananaPeel,  kItemKindBananaPeel, kItemKindHomeRunBat,
            kItemKindCapsule,     kItemKindMrSaturn,   kItemKindBobOmb,
            kItemKindPeachTurnip, kItemKindLinkBomb,   kItemKindSnakeGrenade
        };
        r.itKind = static_cast<s16>(map[r.choice]);
        return r;
    }

    inline void itemTrainingCoreReset(ItemTrainingCoreState& st)
    {
        memset(&st, 0, sizeof(st));
        st.trackedInstanceId = kItemNoInstanceId;
        st.activeResolvedKind = kItemKindNone;
        st.dodgeStartFrame = -1;
        st.dodgeStatus = -1;
        st.zdropStartFrame = -1;
        st.lastItemReleaseFrame = -1;
        st.juggleTargetSlot = -1;
        st.juggleLastHitFrame = -1;
        for (int i = 0; i < kItemFocusCount; i++)
        {
            st.stats[i].lastEventFrame = -1;
        }
        st.hud.resolvedItKind = kItemKindNone;
        st.hud.stats.lastEventFrame = -1;
    }

    inline void itemTrainingCoreNotifySpawned(ItemTrainingCoreState& st, s32 instanceId, s16 itKind)
    {
        st.trackedInstanceId = instanceId;
        st.activeResolvedKind = itKind;
        st.activeNativeArticle = 0;
        st.initialSpawnDone = 1;
        st.manualSpawnQueued = 0;
        st.emptyFrames = 0;
        st.zdropPending = 0;
        st.zdropSawPlatform = 0;
    }

    inline void itemTrainingCoreNotifyRemoved(ItemTrainingCoreState& st)
    {
        st.trackedInstanceId = kItemNoInstanceId;
    }

    inline void itemRecordOutcome(ItemTrainingCoreState& st, u8 focusIdx, u8 tech, u8 grade, u8 timing,
                                  u16 chain, u8 onPlat, s32 frame)
    {
        for (int i = 0; i < 2; i++)
        {
            const u8 fi = (i == 0) ? focusIdx : static_cast<u8>(kItemFocusFreeLab);
            ItemFocusStats& fs = st.stats[fi];
            fs.lastTech = tech;
            fs.lastGrade = grade;
            fs.lastTiming = timing;
            fs.lastOnPlat = onPlat;
            fs.lastEventFrame = frame;
            if (grade == kItemGradeMiss)
            {
                fs.misses++;
                fs.streak = 0;
                fs.chain = 0;
            }
            else if (grade != kItemGradeNone)
            {
                fs.hits++;
                fs.streak = (fi == kItemFocusZJuggle) ? chain : static_cast<u16>(fs.streak + 1);
                if (fs.streak > fs.bestStreak)
                {
                    fs.bestStreak = fs.streak;
                }
                fs.chain = chain;
                if (chain > fs.bestChain)
                {
                    fs.bestChain = chain;
                }
                if (fi == kItemFocusPlatZDrop)
                {
                    if (timing > 0 && (fs.bestMetric == 0 || timing < fs.bestMetric))
                    {
                        fs.bestMetric = timing;
                    }
                }
                else
                {
                    fs.bestMetric = (fi == kItemFocusAgt || fi == kItemFocusZJuggle) ? fs.bestChain : fs.bestStreak;
                }
            }
        }
        st.eventSeq++;
    }

    inline void itemFinishJuggleChain(ItemTrainingCoreState& st)
    {
        if (!st.juggleActive)
        {
            return;
        }
        st.juggleLastCount = st.juggleHits;
        st.juggleLastRecatches = st.juggleRecatches;
        if (st.juggleRecatches > st.juggleBestRecatches)
        {
            st.juggleBestRecatches = st.juggleRecatches;
        }
        st.juggleChainsCompleted++;
        st.juggleActive = 0;
        st.juggleTargetSlot = -1;
        st.juggleHits = 0;
        st.juggleItemHits = 0;
        st.juggleRecatches = 0;
        st.juggleDropFrames = 0;
        st.stats[kItemFocusZJuggle].streak = 0;
        st.stats[kItemFocusZJuggle].chain = 0;
    }

    inline void itemSyncHudView(ItemTrainingCoreState& st, const ItemTrainingFrameInput& in,
                                const ResolvedItem& resolved)
    {
        ItemHudView& h = st.hud;
        const u8 focus = in.focus < kItemFocusCount ? in.focus : static_cast<u8>(kItemFocusFreeLab);
        const u8 refillMode = in.refillMode < kRefillModeCount ? in.refillMode : static_cast<u8>(kRefillOnEmpty);

        h.active = in.active ? 1 : 0;
        h.focus = focus;
        h.itemChoice = resolved.choice;
        h.refillMode = refillMode;
        h.resolvedItKind = resolved.itKind;
        h.nativeArticle = resolved.nativeArticle;
        h.itemAlive = (st.trackedInstanceId != kItemNoInstanceId && in.trackedItemAlive) ? 1 : 0;
        h.p1HoldingItem = in.p1HoldingItem ? 1 : 0;
        h.refillPending = 0;
        h.refillCountdown = 0;
        if (!resolved.nativeArticle)
        {
            if (st.manualSpawnQueued)
            {
                h.refillPending = 1;
            }
            else if (refillMode == kRefillOnEmpty && st.trackedInstanceId == kItemNoInstanceId
                     && !in.p1HoldingItem && !in.p1OutOfPlay)
            {
                h.refillPending = 1;
                if (st.initialSpawnDone && st.emptyFrames < kItemAutoRefillDelayFrames)
                {
                    h.refillCountdown = static_cast<u8>(kItemAutoRefillDelayFrames - st.emptyFrames);
                }
            }
        }

        memcpy(&h.stats, &st.stats[focus], sizeof(ItemFocusStats));
        if (focus != kItemFocusFreeLab)
        {
            h.stats.lastTech = focus;
        }
        if (focus == kItemFocusAgt)
        {
            h.stats.chain = static_cast<u16>(st.currentAgtChain > 0 ? st.currentAgtChain : 0);
        }
        else if (focus == kItemFocusZJuggle)
        {
            h.stats.hits = st.juggleActive ? st.juggleHits : st.juggleLastCount;
        }
        const u8 tech = h.stats.lastTech;
        h.timingTargetMax = (tech == kItemTechAgt || tech == kItemTechGlideToss)
                                ? kItemAgtWindowFrames
                                : (tech == kItemTechPlatZDrop ? kItemZDropWindowFrames : 0);
        h.lastEventSeq = st.eventSeq;
        h.attempts = (focus == kItemFocusZJuggle) ? st.juggleChainsCompleted
                                                  : static_cast<u16>(h.stats.hits + h.stats.misses);
        h.recatchCount = (focus == kItemFocusPlatZDrop)
                             ? h.stats.bestMetric
                             : (st.juggleActive ? st.juggleRecatches : st.juggleLastRecatches);
    }

    inline void itemTrainingCoreStep(ItemTrainingCoreState& st, const ItemTrainingFrameInput& in,
                                     ItemSpawnAction& action)
    {
        action.removeTrackedItem = 0;
        action.requestSpawn = 0;
        action.spawnKind = kItemKindNone;
        action.removeInstanceId = kItemNoInstanceId;

        const u8 focus = in.focus < kItemFocusCount ? in.focus : static_cast<u8>(kItemFocusFreeLab);
        const u8 refillMode = in.refillMode < kRefillModeCount ? in.refillMode : static_cast<u8>(kRefillOnEmpty);
        const ResolvedItem resolved = resolveItemKind(in.itemChoice, in.p1FtKind, focus);

        if (!in.active)
        {
            itemQueueRemove(st, action);
            st.manualSpawnQueued = 0;
            st.emptyFrames = 0;
            st.dodgeStartFrame = -1;
            st.dodgeStatus = -1;
            st.dodgeHadItem = 0;
            st.dodgeMissReported = 0;
            st.zdropPending = 0;
            st.zdropSawPlatform = 0;
            st.juggleActive = 0;
            st.juggleTargetSlot = -1;
            st.juggleHits = 0;
            st.juggleItemHits = 0;
            st.juggleRecatches = 0;
            st.juggleDropFrames = 0;
            st.prevHoldingItem = in.p1HoldingItem;
            st.prevAirborne = in.p1Airborne;
            itemSyncHudView(st, in, resolved);
            return;
        }

        // --- 1. 1-Active-Item Cap & Auto-Refill State Machine ---
        const bool kindChanged =
            (st.activeResolvedKind != kItemKindNone)
            && (resolved.itKind != st.activeResolvedKind || resolved.nativeArticle != st.activeNativeArticle);

        if (resolved.nativeArticle)
        {
            itemQueueRemove(st, action);
            st.activeResolvedKind = resolved.itKind;
            st.activeNativeArticle = 1;
            st.manualSpawnQueued = 0;
            st.emptyFrames = 0;
        }
        else
        {
            if (st.trackedInstanceId != kItemNoInstanceId && !in.trackedItemAlive)
            {
                st.trackedInstanceId = kItemNoInstanceId;
                st.emptyFrames = 0;
            }
            if (kindChanged || st.activeResolvedKind == kItemKindNone)
            {
                if (kindChanged)
                {
                    itemQueueRemove(st, action);
                    st.emptyFrames = 0;
                    st.initialSpawnDone = 0;
                }
                st.activeResolvedKind = resolved.itKind;
                st.activeNativeArticle = 0;
            }
            if (in.manualRefillRequested && !in.p1OutOfPlay)
            {
                if (in.trackedItemAlive)
                {
                    itemQueueRemove(st, action);
                }
                st.manualSpawnQueued = 1;
                st.emptyFrames = 0;
                st.zdropPending = 0;
            }

            if (in.p1OutOfPlay || (st.trackedInstanceId != kItemNoInstanceId && in.trackedItemAlive))
            {
                st.emptyFrames = 0;
            }
            else if (st.manualSpawnQueued)
            {
                action.requestSpawn = 1;
                action.spawnKind = resolved.itKind;
            }
            else if (refillMode == kRefillOnEmpty && !in.p1HoldingItem)
            {
                if (!st.initialSpawnDone
                    || (st.emptyFrames < kItemAutoRefillDelayFrames ? ++st.emptyFrames : st.emptyFrames)
                           >= kItemAutoRefillDelayFrames)
                {
                    action.requestSpawn = 1;
                    action.spawnKind = resolved.itKind;
                }
            }
            else
            {
                st.emptyFrames = 0;
            }
        }

        // --- 2. AGT & Grounded Glide Toss ---
        const s16 curLa81 = static_cast<s16>(in.p1LaBasic81 > 0 ? in.p1LaBasic81 : 0);
        if (st.prevLaBasic81 > 0 && curLa81 == 0)
        {
            st.agtChainResetCount++;
        }
        st.currentAgtChain = curLa81;
        st.prevLaBasic81 = curLa81;

        bool sawItemThrow = (in.p1Status == game::kStatusItemThrow);
        bool agtFired = false;
        const int evN = in.p1EventCount < kFaMaxEvents ? in.p1EventCount : kFaMaxEvents;
        if (in.p1OutOfPlay)
        {
            itemClearDodge(st);
        }
        else
        {
            for (int k = 0; k < evN; k++)
            {
                const s16 s = in.p1Events[k].status;
                const s16 prev = in.p1Events[k].prev;
                if (s == game::kStatusItemThrow)
                {
                    sawItemThrow = true;
                }
                if (itemIsDodgeStatus(s))
                {
                    st.dodgeStartFrame = in.frame;
                    st.dodgeStatus = s;
                    st.dodgeHadItem = (in.p1HoldingItem || st.prevHoldingItem) ? 1 : 0;
                    st.dodgeMissReported = 0;
                }
                else if (s == game::kStatusItemThrow && itemIsDodgeStatus(prev) && st.dodgeStartFrame >= 0)
                {
                    s32 tf = in.frame - st.dodgeStartFrame + 1;
                    u8 throwF = math::clampU8(tf < 1 ? 1 : tf);
                    u8 fi = (prev == game::kStatusEscapeAir) ? kItemFocusAgt : kItemFocusGlideToss;
                    u16 ch = (fi == kItemFocusAgt)
                                 ? static_cast<u16>(curLa81 > 0 ? curLa81 : 1)
                                 : static_cast<u16>(st.stats[kItemFocusGlideToss].streak + 1);
                    itemRecordOutcome(st, fi, fi, itemGradeThrowFrame(throwF), throwF, ch, 0, in.frame);
                    agtFired = true;
                    itemClearDodge(st);
                }
                else if (st.dodgeStartFrame >= 0)
                {
                    if (st.dodgeHadItem && !st.dodgeMissReported && in.p1Hitstun == 0)
                    {
                        u8 fi = (st.dodgeStatus == game::kStatusEscapeAir) ? kItemFocusAgt : kItemFocusGlideToss;
                        itemRecordOutcome(st, fi, fi, kItemGradeMiss, 0, 0, 0, in.frame);
                    }
                    itemClearDodge(st);
                }
            }
            if (!agtFired && st.dodgeStartFrame >= 0 && st.dodgeHadItem && !st.dodgeMissReported
                && st.dodgeStatus == game::kStatusEscapeAir && in.p1Hitstun == 0
                && (in.frame - st.dodgeStartFrame) >= kItemAgtMissAfterFrames)
            {
                st.dodgeMissReported = 1;
                itemRecordOutcome(st, kItemFocusAgt, kItemTechAgt, kItemGradeMiss, 0, 0, 0, in.frame);
            }
            if (in.p1Hitstun > 0)
            {
                st.dodgeHadItem = 0;
            }
        }

        // --- 3. Plat Z-Drop & Recatch ---
        const bool released = (st.prevHoldingItem != 0 && in.p1HoldingItem == 0 && !in.manualRefillRequested
                               && !in.p1OutOfPlay && in.p1Hitstun == 0);
        const bool recaught = (st.prevHoldingItem == 0 && in.p1HoldingItem != 0 && !in.spawnedThisFrame
                               && !in.manualRefillRequested && !in.p1OutOfPlay);

        if (released)
        {
            st.lastItemReleaseFrame = in.frame;
            if (!sawItemThrow && (in.p1Airborne || st.prevAirborne)
                && in.itemStatus != kBaseItemStatusThrow && in.itemStatus != kBaseItemStatusLost
                && (in.trackedItemAlive || resolved.nativeArticle || in.itemStatus == kBaseItemStatusFall
                    || in.itemStatus == kBaseItemStatusLanding))
            {
                st.zdropPending = 1;
                st.zdropStartFrame = in.frame;
                st.zdropSawPlatform = in.itemOnPlatform ? 1 : 0;
            }
        }
        else if (sawItemThrow)
        {
            st.lastItemReleaseFrame = in.frame;
        }

        if (st.zdropPending)
        {
            if (in.itemOnPlatform)
            {
                st.zdropSawPlatform = 1;
            }
            s32 elapsed = in.frame - st.zdropStartFrame;
            if (in.manualRefillRequested)
            {
                st.zdropPending = 0;
            }
            else if (recaught)
            {
                u8 recF = math::clampU8(elapsed < 1 ? 1 : elapsed);
                u8 grade = itemGradeZDropFrames(recF);
                u16 ns = (grade == kItemGradeMiss)
                             ? static_cast<u16>(0)
                             : static_cast<u16>(st.stats[kItemFocusPlatZDrop].streak + 1);
                itemRecordOutcome(st, kItemFocusPlatZDrop, kItemTechPlatZDrop, grade, recF, ns,
                                  st.zdropSawPlatform, in.frame);
                st.zdropPending = 0;
            }
            else if (elapsed > kItemZDropWindowFrames || in.p1OutOfPlay || in.itemStatus == kBaseItemStatusLost
                     || (!resolved.nativeArticle && !in.trackedItemAlive
                         && in.itemStatus != kBaseItemStatusFall && in.itemStatus != kBaseItemStatusLanding))
            {
                itemRecordOutcome(st, kItemFocusPlatZDrop, kItemTechPlatZDrop, kItemGradeMiss,
                                  math::clampU8(elapsed > 0 ? elapsed : 0), 0, st.zdropSawPlatform, in.frame);
                st.zdropPending = 0;
            }
        }

        // --- 4. Z-Juggling ---
        const int oppN = in.opponentCount < kItemMaxOpponents ? in.opponentCount : kItemMaxOpponents;
        const bool assistActive =
            (!in.p1HoldingItem && (in.trackedItemAlive || resolved.nativeArticle))
            || (st.lastItemReleaseFrame >= 0 && (in.frame - st.lastItemReleaseFrame) <= kItemJuggleAssistWindow);

        if (st.juggleActive && recaught && ++st.juggleRecatches > st.juggleBestRecatches)
        {
            st.juggleBestRecatches = st.juggleRecatches;
        }

        bool hitThisFrame = false;
        const ItemOpponentInput* tgt = NULL;
        for (int i = 0; i < oppN; i++)
        {
            const ItemOpponentInput& opp = in.opponents[i];
            if (st.juggleActive && opp.slot == st.juggleTargetSlot)
            {
                tgt = &opp;
            }
            if (hitThisFrame || opp.outOfPlay || !opp.hitReceived || opp.shieldReceived)
            {
                continue;
            }
            if ((st.juggleActive && opp.slot == st.juggleTargetSlot)
                || (!st.juggleActive && (opp.hitByItem || assistActive)))
            {
                st.juggleActive = 1;
                st.juggleTargetSlot = opp.slot;
                st.juggleHits++;
                if (opp.hitByItem)
                {
                    st.juggleItemHits++;
                }
                st.juggleDropFrames = 0;
                st.juggleLastHitFrame = in.frame;
                u8 jg = (st.juggleHits >= 2u || st.juggleRecatches > 0u) ? kItemGradeEmerald : kItemGradeGold;
                itemRecordOutcome(st, kItemFocusZJuggle, kItemTechZJuggle, jg, math::clampU8(st.juggleHits),
                                  st.juggleHits, 0, in.frame);
                hitThisFrame = true;
            }
        }

        if (st.juggleActive && !hitThisFrame)
        {
            if (tgt == NULL || tgt->outOfPlay || tgt->shieldReceived
                || (in.frame - st.juggleLastHitFrame) > kItemJuggleMaxGap)
            {
                itemFinishJuggleChain(st);
            }
            else
            {
                const bool inCombo =
                    (tgt->hitstun > 0)
                    || static_cast<u32>(tgt->status - game::kStatusDamage)
                           <= static_cast<u32>(game::kStatusDamageFall - game::kStatusDamage)
                    || static_cast<u32>(tgt->status - game::kStatusDown)
                           <= static_cast<u32>(game::kStatusDownReflectLr - game::kStatusDown);
                if (inCombo)
                {
                    st.juggleDropFrames = 0;
                }
                else if ((tgt->actionable && !tgt->airborne) || ++st.juggleDropFrames >= kItemJuggleDropGrace)
                {
                    itemFinishJuggleChain(st);
                }
            }
        }

        st.prevHoldingItem = in.p1HoldingItem;
        st.prevAirborne = in.p1Airborne;
        itemSyncHudView(st, in, resolved);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

} // namespace extra
} // namespace tm
