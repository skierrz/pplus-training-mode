#pragma once

#include <string.h>
#include <types.h>

#include "shared/game/status_ids.h"

// Pure portable C++03 policy FSM for "Start Holding Item" in Project+ 3.2.1b.
// Zero Brawl headers, zero settings.h dependency, zero GX/UI code, and zero
// mutable globals; compiles cleanly on both PowerPC (MWCC 4.2) and PC host.
//
// Supported item fighters and Brawl/P+ itKind IDs:
//   - Link (0x02)       -> Link Bomb (0x55)
//   - Diddy Kong (0x1B) -> Banana Peel (0x02)
//   - Peach (0x0C)      -> Peach Turnip (0x56), coordinating face override
//   - Snake (0x2E)      -> Snake Grenade (0x59)
//
// Tracks armed state across resetEdge / respawnEdge / swapEdge, suppresses
// spawns when already holding an item, outOfPlay, or in grab/hurt/special,
// bounds failed attempts via retry cap + cooldown frames, and exposes a clean
// itArchive::Temp release predicate so native Common/ItemEx archives are never
// touched and Temp archives never leak across swaps, disables, or detach.
namespace tm {
namespace extra {
    enum StartItemFighterKind {
        kStartItemFtLink = 0x02,
        kStartItemFtPeach = 0x0C,
        kStartItemFtDiddy = 0x1B,
        kStartItemFtSnake = 0x2E
    };

    enum StartItemKind {
        kStartItemKindNone = -1,
        kStartItemKindBanana = 0x02,
        kStartItemKindLinkBomb = 0x55,
        kStartItemKindPeachTurnip = 0x56,
        kStartItemKindSnakeGrenade = 0x59
    };

    // Mirrors CharacterRngSettings::peachTurnip (0 Default, 1..8 faces, 9 Mr. Saturn).
    enum StartItemTurnipChoice {
        kStartItemTurnipDefault = 0,
        kStartItemTurnipSmile = 1,
        kStartItemTurnipTEyes = 2,
        kStartItemTurnipLineEyes = 3,
        kStartItemTurnipCircleEyes = 4,
        kStartItemTurnipArchedEyes = 5,
        kStartItemTurnipWinky = 6,
        kStartItemTurnipDotEyes = 7,
        kStartItemTurnipStitchFace = 8,
        kStartItemTurnipMrSaturn = 9,
        kStartItemTurnipCount = 10
    };

    enum StartItemFsmState {
        kStartItemFsmIdle = 0,
        kStartItemFsmArmed = 1,
        kStartItemFsmCooldown = 2,
        kStartItemFsmExhausted = 3
    };

    enum StartItemSuppressReason {
        kStartItemSuppressNone = 0,
        kStartItemSuppressHolding = 1,
        kStartItemSuppressOutOfPlay = 2,
        kStartItemSuppressGrab = 3,
        kStartItemSuppressHurt = 4,
        kStartItemSuppressSpecial = 5,
        kStartItemSuppressCooldown = 6,
        kStartItemSuppressExhausted = 7
    };

    enum {
        kStartItemDefaultMaxRetries = 6,
        kStartItemDefaultCooldownFrames = 8
    };

    struct StartItemConfig {
        u8 enabled;             // 0 = Off, 1 = On
        u8 peachTurnipChoice;   // StartItemTurnipChoice (0 Default, 1..8 forced face)
        u8 maxRetries;          // 0 -> kStartItemDefaultMaxRetries
        u8 retryCooldownFrames; // 0 -> kStartItemDefaultCooldownFrames
    };

    struct StartItemFrameIn {
        s16 ftKind;
        s16 status;
        s16 hitstun;
        u8 outOfPlay;
        u8 holdingItem;
        u8 hurtOrGrabbed;
        u8 resetEdge;
        u8 respawnEdge;
        u8 swapEdge;
        u8 detaching;
        u8 pad;
    };

    struct StartItemState {
        u8 fsmState;          // StartItemFsmState
        u8 retryCount;
        u8 cooldownRemaining;
        u8 attemptPending;
        u8 trackedTempValid;  // 1 only when an explicit itArchive::Temp was preloaded
        u8 pad;
        s16 trackedTempKind;  // itKind of tracked Temp archive, or kStartItemKindNone
        s16 armedFtKind;      // ftKind when last armed, or -1
        u16 pad2;
        u32 totalSpawnRequests;
        u32 totalSpawnSuccesses;
        u32 totalSpawnFailures;
    };

    struct StartItemAction {
        u8 requestSpawn;       // 1 = preload/create spawnKind and hand to fighter
        u8 applyTurnipFace;    // 1 = set Peach Turnip face/power on spawned item
        s8 turnipFace;         // 0..7 when applyTurnipFace != 0, else -1
        s8 turnipPower;        // 2/6/12/22 when applyTurnipFace != 0, else 0
        s16 spawnKind;         // StartItemKind to spawn, or kStartItemKindNone
        u8 releaseTempArchive; // 1 = mark releaseTempKind itArchive::Temp for GC
        u8 suppressed;         // 1 = armed/exhausted/cooldown blocked spawn this frame
        s16 releaseTempKind;   // itKind of Temp archive to release, or kStartItemKindNone
        u8 suppressReason;     // StartItemSuppressReason
        u8 pad;
    };

    static inline s16 startItemKindForFighter(int ftKind)
    {
        switch (ftKind)
        {
            case kStartItemFtLink:
                return kStartItemKindLinkBomb;
            case kStartItemFtDiddy:
                return kStartItemKindBanana;
            case kStartItemFtPeach:
                return kStartItemKindPeachTurnip;
            case kStartItemFtSnake:
                return kStartItemKindSnakeGrenade;
            default:
                return kStartItemKindNone;
        }
    }

    static inline bool startItemFighterSupported(int ftKind)
    {
        return startItemKindForFighter(ftKind) != kStartItemKindNone;
    }

    // Maps CharacterRngSettings::peachTurnip (1..8) to P+ 3.2.1b turnip face (0..7)
    // and thrown damage (2/6/12/22). Default (0), Mr. Saturn (9), and out-of-range
    // values leave native turnip face selection untouched.
    static inline void startItemResolvePeachTurnip(u8 peachTurnipChoice, u8& outApply, s8& outFace, s8& outPower)
    {
        static const s8 kPowerByFace[8] = { 2, 2, 2, 2, 2, 6, 12, 22 };
        if (peachTurnipChoice >= kStartItemTurnipSmile && peachTurnipChoice <= kStartItemTurnipStitchFace)
        {
            const int face = static_cast<int>(peachTurnipChoice) - 1;
            outApply = 1;
            outFace = static_cast<s8>(face);
            outPower = kPowerByFace[face];
            return;
        }
        outApply = 0;
        outFace = -1;
        outPower = 0;
    }

    static inline bool startItemStatusIsOutOfPlay(s16 status)
    {
        if (status < 0)
        {
            return true;
        }
        if (status >= game::kStatusSwimDrown && status <= game::kStatusRebirth)
        {
            return true;
        }
        return status == game::kStatusStandby || status == game::kStatusEntry;
    }

    static inline bool startItemStatusIsGrab(s16 status)
    {
        if (status >= game::kStatusCatch && status <= game::kStatusThrow)
        {
            return true;
        }
        if (status >= game::kStatusCapturePulled && status <= game::kStatusCaptureThrown)
        {
            return true;
        }
        if (status >= game::kStatusAirLasso && status <= game::kStatusAirLassoFailure)
        {
            return true;
        }
        return status >= game::kStatusCapturePulledYoshi && status <= game::kStatusCaptureCutYoshi;
    }

    static inline bool startItemStatusIsHurt(s16 status)
    {
        if (status >= game::kStatusDamage && status <= game::kStatusBind)
        {
            return true;
        }
        if (status >= game::kStatusTreadDamage && status <= game::kStatusTreadFall)
        {
            return true;
        }
        if (status >= game::kStatusSlip && status <= game::kStatusSlipStandB)
        {
            return true;
        }
        return status >= game::kStatusBury && status <= game::kStatusIceJump;
    }

    static inline bool startItemStatusIsSpecial(s16 status)
    {
        return status >= game::kStatusSpecialN;
    }

    static inline void startItemActionClear(StartItemAction& act)
    {
        memset(&act, 0, sizeof(act));
        act.turnipFace = -1;
        act.spawnKind = kStartItemKindNone;
        act.releaseTempKind = kStartItemKindNone;
    }

    static inline void startItemCoreReset(StartItemState& st)
    {
        memset(&st, 0, sizeof(st));
        st.trackedTempKind = kStartItemKindNone;
        st.armedFtKind = -1;
    }

    static inline void startItemCoreArm(StartItemState& st, s16 ftKind,
                                        s16 resolvedKind = kStartItemKindNone)
    {
        const s16 wantKind = (resolvedKind != kStartItemKindNone)
                                 ? resolvedKind
                                 : startItemKindForFighter(ftKind);
        if (wantKind == kStartItemKindNone)
        {
            st.fsmState = kStartItemFsmIdle;
            st.armedFtKind = -1;
            return;
        }
        st.fsmState = kStartItemFsmArmed;
        st.retryCount = 0;
        st.cooldownRemaining = 0;
        st.attemptPending = 0;
        st.armedFtKind = ftKind;
    }

    // Pure predicate: true when an explicitly tracked itArchive::Temp should be
    // marked for GC (on detach, disable, or item/fighter change away from its kind).
    // Never returns true when no Temp archive is tracked (native Common/ItemEx).
    static inline bool startItemShouldReleaseTempArchive(const StartItemState& st, bool enabled,
                                                         int activeFtKind, bool detaching,
                                                         s16 resolvedKind = kStartItemKindNone)
    {
        if (st.trackedTempValid == 0 || st.trackedTempKind == kStartItemKindNone)
        {
            return false;
        }
        if (detaching || !enabled)
        {
            return true;
        }
        const s16 wantKind = (resolvedKind != kStartItemKindNone)
                                 ? resolvedKind
                                 : startItemKindForFighter(activeFtKind);
        return wantKind != st.trackedTempKind;
    }

    // Stricter predicate when caller wants to ensure zero live instances of the
    // Temp archive's kind remain (except during match detach / swap teardown).
    static inline bool startItemCanSafeReleaseTempNow(const StartItemState& st, bool enabled, int activeFtKind,
                                                      int liveInstancesOfKind, bool detaching,
                                                      s16 resolvedKind = kStartItemKindNone)
    {
        if (!startItemShouldReleaseTempArchive(st, enabled, activeFtKind, detaching, resolvedKind))
        {
            return false;
        }
        return detaching || liveInstancesOfKind <= 0;
    }

    static inline void startItemCoreNotifyTempReleased(StartItemState& st)
    {
        st.trackedTempValid = 0;
        st.trackedTempKind = kStartItemKindNone;
    }

    static inline void startItemCoreNotifySpawnOk(StartItemState& st, s16 spawnedKind, bool usedTempArchive)
    {
        st.fsmState = kStartItemFsmIdle;
        st.retryCount = 0;
        st.cooldownRemaining = 0;
        st.attemptPending = 0;
        st.totalSpawnSuccesses++;
        if (usedTempArchive && spawnedKind != kStartItemKindNone)
        {
            st.trackedTempValid = 1;
            st.trackedTempKind = spawnedKind;
        }
    }

    static inline void startItemCoreNotifySpawnFailed(StartItemState& st, const StartItemConfig& cfg,
                                                      s16 attemptedKind, bool usedTempArchive)
    {
        const u8 maxRetries = cfg.maxRetries != 0 ? cfg.maxRetries : static_cast<u8>(kStartItemDefaultMaxRetries);
        const u8 cdFrames = cfg.retryCooldownFrames != 0
                                ? cfg.retryCooldownFrames
                                : static_cast<u8>(kStartItemDefaultCooldownFrames);
        st.attemptPending = 0;
        st.totalSpawnFailures++;
        if (usedTempArchive && attemptedKind != kStartItemKindNone)
        {
            st.trackedTempValid = 1;
            st.trackedTempKind = attemptedKind;
        }
        if (st.retryCount < 255u)
        {
            st.retryCount++;
        }
        if (st.retryCount >= maxRetries)
        {
            st.fsmState = kStartItemFsmExhausted;
            st.cooldownRemaining = 0;
        }
        else
        {
            st.fsmState = kStartItemFsmCooldown;
            st.cooldownRemaining = cdFrames;
        }
    }

    static inline void startItemCoreStep(StartItemState& st, const StartItemConfig& cfg,
                                         const StartItemFrameIn& in, StartItemAction& act,
                                         s16 overrideKind = kStartItemKindNone)
    {
        startItemActionClear(act);
        const s16 wantKind = (overrideKind != kStartItemKindNone) ? overrideKind : startItemKindForFighter(in.ftKind);
        const bool anyEdge = (in.resetEdge != 0) || (in.respawnEdge != 0) || (in.swapEdge != 0);

        // Fallback resolution if caller did not explicitly notify after a prior requestSpawn.
        if (st.attemptPending != 0)
        {
            st.attemptPending = 0;
            if (!anyEdge && in.detaching == 0 && cfg.enabled != 0 && wantKind != kStartItemKindNone)
            {
                if (in.holdingItem != 0 && in.outOfPlay == 0)
                {
                    startItemCoreNotifySpawnOk(st, wantKind, false);
                }
                else
                {
                    startItemCoreNotifySpawnFailed(st, cfg, wantKind, false);
                }
            }
        }

        if (startItemShouldReleaseTempArchive(st, cfg.enabled != 0, in.ftKind, in.detaching != 0, wantKind))
        {
            act.releaseTempArchive = 1;
            act.releaseTempKind = st.trackedTempKind;
        }

        if (in.detaching != 0 || cfg.enabled == 0 || wantKind == kStartItemKindNone)
        {
            st.fsmState = kStartItemFsmIdle;
            st.retryCount = 0;
            st.cooldownRemaining = 0;
            st.attemptPending = 0;
            st.armedFtKind = -1;
            return;
        }

        if (st.armedFtKind >= 0 && st.armedFtKind != in.ftKind)
        {
            st.retryCount = 0;
            st.cooldownRemaining = 0;
            st.armedFtKind = in.ftKind;
        }

        if (anyEdge)
        {
            startItemCoreArm(st, in.ftKind, wantKind);
        }

        if (st.fsmState == kStartItemFsmIdle)
        {
            return;
        }

        if (st.fsmState == kStartItemFsmExhausted)
        {
            act.suppressed = 1;
            act.suppressReason = kStartItemSuppressExhausted;
            return;
        }

        if (st.fsmState == kStartItemFsmCooldown)
        {
            if (in.holdingItem != 0 && in.outOfPlay == 0 && !startItemStatusIsOutOfPlay(in.status))
            {
                st.fsmState = kStartItemFsmIdle;
                st.retryCount = 0;
                st.cooldownRemaining = 0;
                act.suppressed = 1;
                act.suppressReason = kStartItemSuppressHolding;
                return;
            }
            if (st.cooldownRemaining > 0)
            {
                st.cooldownRemaining--;
            }
            if (st.cooldownRemaining > 0)
            {
                act.suppressed = 1;
                act.suppressReason = kStartItemSuppressCooldown;
                return;
            }
            st.fsmState = kStartItemFsmArmed;
        }

        // kStartItemFsmArmed: verify safe spawn conditions.
        if (in.outOfPlay != 0 || startItemStatusIsOutOfPlay(in.status))
        {
            act.suppressed = 1;
            act.suppressReason = kStartItemSuppressOutOfPlay;
            return;
        }
        if (in.holdingItem != 0)
        {
            // Goal already satisfied (e.g. savestate held item or native pull); disarm cleanly.
            st.fsmState = kStartItemFsmIdle;
            st.retryCount = 0;
            st.cooldownRemaining = 0;
            act.suppressed = 1;
            act.suppressReason = kStartItemSuppressHolding;
            return;
        }
        if (startItemStatusIsGrab(in.status))
        {
            act.suppressed = 1;
            act.suppressReason = kStartItemSuppressGrab;
            return;
        }
        if (in.hurtOrGrabbed != 0 || in.hitstun > 0 || startItemStatusIsHurt(in.status))
        {
            act.suppressed = 1;
            act.suppressReason = kStartItemSuppressHurt;
            return;
        }
        if (startItemStatusIsSpecial(in.status))
        {
            act.suppressed = 1;
            act.suppressReason = kStartItemSuppressSpecial;
            return;
        }

        act.requestSpawn = 1;
        act.spawnKind = wantKind;
        if (wantKind == kStartItemKindPeachTurnip)
        {
            startItemResolvePeachTurnip(cfg.peachTurnipChoice, act.applyTurnipFace, act.turnipFace, act.turnipPower);
        }
        st.attemptPending = 1;
        st.totalSpawnRequests++;
    }
}
}
