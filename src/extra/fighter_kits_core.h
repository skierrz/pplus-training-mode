#pragma once

#include <string.h>
#include <types.h>

#include "shared/game/status_ids.h"
#include "shared/math_util.h"

// Pure portable C++03 fighter-kit training planner for Project+ 3.2.1b.
// Zero Brawl headers, zero settings.h dependency, zero GX/UI code, and zero
// mutable globals; compiles cleanly on both PowerPC (MWCC 4.2) and PC host.
//
// Covers:
//   - 9 single-knob fighter overrides:
//       Kirby (0x05) Copy Hat, Bowser (0x0B) Fireball, Wario-Man (0x31) Waft,
//       Zero Suit Samus (0x18) Flip Jump, Ike (0x22) Quick Draw Charge (with
//       0x11A auto-launch guard), Knuckles (0x2D) Glide, Meta Knight (0x16)
//       Glide, Pit (0x17) Glide, Charizard (0x1D) Glide.
//   - 5 flagship multi-knob fighter kits:
//       Olimar (0x19) deterministic 4-Pikmin shuffle, Ice Climbers (0x0F/0x10)
//       Nana state/offset/Hold Spot AI, Luigi (0x08) expanded Misfire & Cyclone,
//       Mr. Game & Watch (0x12) expanded Judge & Bucket Power, Snake (0x2E)
//       expanded Cypher decay/unlimited.
namespace tm {
namespace extra {
    // Active fighter kinds (ftKind in ft/ft_entry.h and P+ 3.2.1b CloneEngine.asm).
    enum KitFighterKind {
        kKitFtKirby = 0x05,
        kKitFtLuigi = 0x08,
        kKitFtBowser = 0x0B,
        kKitFtPopo = 0x0F,
        kKitFtNana = 0x10,
        kKitFtGameWatch = 0x12,
        kKitFtMetaKnight = 0x16,
        kKitFtPit = 0x17,
        kKitFtZss = 0x18,
        kKitFtOlimar = 0x19,
        kKitFtCharizard = 0x1D,
        kKitFtIke = 0x22,
        kKitFtKnuckles = 0x2D,
        kKitFtSnake = 0x2E,
        kKitFtWarioMan = 0x31
    };

    // Verified P+ 3.2.1b work-variable IDs (soWorkManageModule) and statuses.
    enum KitWorkVarAndStatus {
        // Bowser (FitBowser.pac): Fire Breath charge float (exact 50.0f ready) & ready bit.
        kKitVarBowserFireball = 0x11000013,      // LA-Float[19]
        kKitVarBowserFireballReady = 0x12000077, // LA-Bit[119]

        // Wario-Man (FitWarioMan.pac): Waft frames (0 / 60 / 120 ONLY).
        kKitVarWarioManWaft = 0x10000041, // LA-Basic[65]

        // Zero Suit Samus (FitSZerosuit.pac): Flip Jump airborne-used flag.
        kKitVarZssFlipJumpUsed = 0x12000071, // LA-Bit[113]

        // Ike (FitIke.pac): Quick Draw charge & full-charge flag (statuses 0x11A / 0x11B).
        kKitStatusIkeQdHold = 0x11A,
        kKitStatusIkeQdDash = 0x11B,
        kKitVarIkeQdStep = 0x20000002,     // RA-Basic[2]
        kKitVarIkeQdCharge = 0x2000000B,   // RA-Basic[11]
        kKitVarIkeQdFullFlag = 0x22000022, // RA-Bit[34]

        // Knuckles (FitKnuckles.pac): Glide count & used flag.
        kKitVarKnucklesGlideCount = 0x10000059, // LA-Basic[89]
        kKitVarKnucklesGlideUsed = 0x12000046,  // LA-Bit[70]

        // Meta Knight (FitMetaKnight.pac): Glide used flag.
        kKitVarMkGlideUsed = 0x12000073, // LA-Bit[115]

        // Pit (FitPit.pac): Glide fuel float & used flag.
        kKitVarPitGlideFuel = 0x11000035, // LA-Float[53]
        kKitVarPitGlideUsed = 0x12000071, // LA-Bit[113]

        // Charizard (FitPokeLizardon.pac @ 0x17FBC): common Flag_No_Glide & fighter glide bit.
        kKitVarCommonNoGlide = 0x12000016,     // LA-Bit[22] (Flag_No_Glide)
        kKitVarCharizardGlideUsed = 0x12000071, // LA-Bit[113]

        // Ice Climbers (ButtonPresses.asm:260-304, FitPopo.pac): Nana 5-frame delayed
        // C-stick/LR link bit and co-op special status range (Squall Hammer / Belay).
        kKitVarIcNanaLinkBit = 0x12000071, // LA-Bit[113] on Nana
        kKitStatusIcCoopFirst = 0x117,
        kKitStatusIcCoopLast = 0x11F,

        // Luigi (FitLuigi.pac): Wait reroll guard, Misfire counter, damage power, stored flag, Cyclone flags.
        kKitVarLuigiWaitInit = 0x10000035,        // LA-Basic[53] (Wait rerolls LA-Basic[91] while 0)
        kKitVarLuigiMisfireCount = 0x1000005B,    // LA-Basic[91] (0..7; >=7 misfires)
        kKitVarLuigiMisfirePower = 0x1000005C,    // LA-Basic[92] (27/24/21/18/15)
        kKitVarLuigiMisfireStored = 0x12000071,   // LA-Bit[113]
        kKitVarLuigiCycloneFlagA = 0x1200003D,    // LA-Bit[61]
        kKitVarLuigiCycloneFlagB = 0x12000073,    // LA-Bit[115]

        // Mr. Game & Watch (ft_gamewatch.rel / FitGameWatch.pac): Judge history & Bucket power.
        kKitVarGnwJudgeNext = 0x10000043,    // LA-Basic[67] (0..8 for Judge 1..9)
        kKitVarGnwJudgeBefore = 0x10000044,  // LA-Basic[68] (0..8 previous Judge)
        kKitVarGnwBucketDamage = 0x11000014, // LA-Float[20]

        // Snake (FitSnake.pac): Cypher decay count (0.0..6.0) & used flag.
        kKitVarSnakeCypherUses = 0x11000034, // LA-Float[52]
        kKitVarSnakeCypherUsed = 0x1200003D  // LA-Bit[61]
    };

    // Generic Default / Enabled toggle used by 1-liners and Luigi Cyclone.
    enum KitToggle {
        kKitToggleDefault = 0,
        kKitToggleOn = 1,
        kKitToggleCount = 2
    };

    enum KitBowserFireball {
        kBowserFireDefault = 0,
        kBowserFireEmpty = 1,
        kBowserFireAlwaysReady = 2,
        kBowserFireCount = 3
    };

    enum KitWarioManWaft {
        kWarioManWaftDefault = 0,
        kWarioManWaftEmpty = 1,
        kWarioManWaftHalf = 2,
        kWarioManWaftFull = 3,
        kWarioManWaftCount = 4
    };

    enum KitIkeQdCharge {
        kIkeQdDefault = 0,
        kIkeQdHoldableFull = 1,
        kIkeQdInstantFull = 2,
        kIkeQdCount = 3
    };

    enum KitOlimarMaturity {
        kKitOliMatDefault = 0,
        kKitOliMatLeaf = 1,
        kKitOliMatBud = 2,
        kKitOliMatFlower = 3,
        kKitOliMatRandom = 4,
        kKitOliMatCount = 5
    };

    enum KitIcNanaState {
        kIcNanaDefault = 0,
        kIcNanaAutoRevive = 1,
        kIcNanaSoloPopo = 2,
        kIcNanaStateCount = 3
    };

    enum KitIcNanaOffset {
        kIcOffsetDefault = 0,
        kIcOffsetDesyncClose = 1, // 14u behind Popo
        kIcOffsetSplitMid = 2,    // 32u behind Popo
        kIcOffsetSplitEdge = 3,   // near opposite / stage edge side
        kIcOffsetCount = 4
    };

    enum KitIcNanaAi {
        kIcAiMatch = 0,
        kIcAiHoldSpot = 1,
        kIcAiCount = 2
    };

    enum KitLuigiMisfire {
        kKitLuigiMisfireDefault = 0,
        kKitLuigiMisfireAlways = 1,
        kKitLuigiMisfireNever = 2,
        kKitLuigiMisfireStoredReady = 3,
        kKitLuigiMisfireRandom4To7 = 4,
        kKitLuigiMisfireCount = 5
    };

    enum KitLuigiMisfirePower {
        kKitLuigiPowerDefault = 0,
        kKitLuigiPower27 = 1,
        kKitLuigiPower24 = 2,
        kKitLuigiPower21 = 3,
        kKitLuigiPower18 = 4,
        kKitLuigiPower15 = 5,
        kKitLuigiPowerCount = 6
    };

    enum KitGnwJudge {
        kKitGnwJudgeDefault = 0,
        kKitGnwJudge1 = 1,
        kKitGnwJudge2 = 2,
        kKitGnwJudge3 = 3,
        kKitGnwJudge4 = 4,
        kKitGnwJudge5 = 5,
        kKitGnwJudge6 = 6,
        kKitGnwJudge7 = 7,
        kKitGnwJudge8 = 8,
        kKitGnwJudge9 = 9,
        kKitGnwJudgeRandomOdd = 10,
        kKitGnwJudgeRandomEven = 11,
        kKitGnwJudgeRandomFresh = 12,
        kKitGnwJudgeCount = 13
    };

    enum KitGnwBucketPower {
        kKitGnwPowerDefault = 0,
        kKitGnwPowerLow12 = 1,
        kKitGnwPowerMid24 = 2,
        kKitGnwPowerHeavy36 = 3,
        kKitGnwPowerMax60 = 4,
        kKitGnwPowerCount = 5
    };

    enum KitSnakeCypher {
        kKitSnakeCypherDefault = 0,
        kKitSnakeCypherUnlimited = 1,
        kKitSnakeCypherDecay1 = 2,
        kKitSnakeCypherDecay2 = 3,
        kKitSnakeCypherDecay3 = 4,
        kKitSnakeCypherDecay4 = 5,
        kKitSnakeCypherDecay5 = 6,
        kKitSnakeCypherDecay6 = 7,
        kKitSnakeCypherCount = 8
    };

    enum VarWriteKind {
        kVarLaBasic = 0,
        kVarLaFloat = 1,
        kVarLaBit = 2,
        kVarRaBasic = 3,
        kVarRaFloat = 4,
        kVarRaBit = 5
    };

    enum VarWriteTarget {
        kVarTargetSelf = 0,
        kVarTargetPartner = 1
    };

    enum {
        kKitOlimarColorCount = 5,
        kKitOlimarPullPoolAll = 0x1F,
        kKitMaxWrites = 8,
        kKitLuigiMisfireAt = 7
    };

    // Compact POD configuration across all 8 single-knob overrides and 5 flagship kits.
    // All-zero state means Default / untouched for every fighter.
    struct FighterKitsConfig {
        // 8 P+ 3.2.1b single-knob overrides
        u8 bowserFireball; // KitBowserFireball
        u8 warioManWaft;   // KitWarioManWaft
        u8 zssFlipJump;    // KitToggle
        u8 ikeQdCharge;    // KitIkeQdCharge
        u8 knucklesGlide;  // KitToggle
        u8 mkGlide;        // KitToggle
        u8 pitGlide;       // KitToggle
        u8 charizardGlide; // KitToggle

        // Flagship 1: Olimar (0x19)
        u8 olimarRandomizeOnReset; // 0 = Off, 1 = Shuffle 4-Pikmin lineup on resetEdge
        u8 olimarPullPoolMask;     // 5-bit R/Y/B/W/P mask (0 falls back to all-5 0x1F)
        u8 olimarGlobalMaturity;   // KitOlimarMaturity (0 Default, 1 Leaf, 2 Bud, 3 Flower, 4 Random)
        u16 olimarColorMaturity;   // bits 0..9: 5x 2-bit per-color maturity (0 inherit global)

        // Flagship 2: Ice Climbers (0x0F / 0x10)
        u8 icNanaState;  // KitIcNanaState
        u8 icNanaOffset; // KitIcNanaOffset
        u8 icNanaAi;     // KitIcNanaAi

        // Flagship 3: Luigi (0x08)
        u8 luigiMisfire;       // KitLuigiMisfire
        u8 luigiMisfirePower;  // KitLuigiMisfirePower
        u8 luigiCycloneCharge; // KitToggle

        // Flagship 4: Mr. Game & Watch (0x12)
        u8 gnwJudge;       // KitGnwJudge
        u8 gnwBucketPower; // KitGnwBucketPower

        // Flagship 5: Snake (0x2E)
        u8 snakeCypher; // KitSnakeCypher
        u8 pad[2];
    };

    // Per-frame fighter snapshot supplied by the runtime integration layer.
    struct FighterKitFrameIn {
        s16 ftKind;
        s16 status;
        s16 subaction;
        s16 partnerStatus; // IC Nana status (0 = Wait; kStatusDead=0xBD / -1 = absent)
        u8 airborne;
        u8 outOfPlay;
        u8 resetEdge;
        u8 hurtOrGrabbed;
        u8 partnerOutOfPlay;
        u8 partnerHurtOrGrabbed;
        u8 pad[2];
        float popoX;
        float popoY;
        float popoLr; // +1.0f facing right, -1.0f facing left
        float stageLeftX;
        float stageRightX;
        float floorY;
        u32 rngSeed;
    };

    // Caller-owned persistent per-fighter state (zero globals, 8 bytes POD).
    struct FighterKitState {
        u32 prngStep;
        u8 gnwLastJudge;   // 0 = none, 1..9 = immediate previous rolled Judge
        u8 gnwActiveJudge; // 0 = none, 1..9 = active latched Judge
        u8 gnwLastMode;    // last KitGnwJudge mode seen
        u8 luigiLastRoll;  // 0 = none, 4..7 = last rolled misfire count
    };

    struct VarWrite {
        u8 kind;    // VarWriteKind (LA/RA Basic/Float/Bit)
        u8 target;  // VarWriteTarget (0 self, 1 partner)
        u8 boolVal; // 0/1 for Bit writes
        u8 pad;
        u32 id;     // full soWorkManageModule work-variable ID
        s32 intVal;
        float floatVal;
    };

    // Bounded declarative per-frame action plan returned by fighterKitPlanStep().
    struct FighterKitPlan {
        VarWrite writes[kKitMaxWrites];
        u8 writeCount;

        // Ice Climbers partner control
        u8 revivePartner;       // 1 = auto-revive Nana when dead/absent
        u8 despawnPartner;      // 1 = despawn Nana for Solo Popo
        u8 warpPartner;         // 1 = warp Nana to (partnerX, partnerY) on resetEdge
        u8 freezePartnerAi;     // 1 = hold Nana in place (yields on hurt/grab/coop/oop)
        u8 clearPartnerLinkBit; // 1 = clear Nana LA-Bit[113] (0x12000071)

        // Olimar 4-Pikmin reset shuffle
        u8 triggerOlimarShuffle; // 1 = apply olimarLineup[4] & olimarMaturity[4]
        u8 olimarLineup[4];      // 0..4 (Red, Yellow, Blue, White, Purple)
        s8 olimarMaturity[4];    // -1 = Default, 0 = Leaf, 1 = Bud, 2 = Flower

        // Observability for G&W / Luigi rolled targets
        u8 gnwActiveJudge;   // 0 = none, 1..9 = active Judge target
        u8 luigiRolledCount; // 0 = none, 4..7 = rolled count emitted on this resetEdge
        u8 pad[3];

        float partnerX;
        float partnerY;
    };

    static inline u8 kitClampChoice(u8 raw, int count)
    {
        return raw < static_cast<u8>(count) ? raw : static_cast<u8>(0);
    }

    // Deterministic 32-bit SplitMix/Murmur3 finalizer (zero UB, high avalanche).
    static inline u32 kitMix32(u32 x)
    {
        x ^= x >> 16;
        x *= 0x7FEB352Du;
        x ^= x >> 15;
        x *= 0x846CA68Bu;
        x ^= x >> 16;
        return x;
    }

    static inline u32 kitPrngNext(u32& state)
    {
        state += 0x9E3779B9u;
        return kitMix32(state);
    }

    static inline void fighterKitStateReset(FighterKitState& st)
    {
        memset(&st, 0, sizeof(st));
    }

    static inline void fighterKitPlanClear(FighterKitPlan& plan)
    {
        memset(&plan, 0, sizeof(plan));
        for (int i = 0; i < 4; i++)
        {
            plan.olimarMaturity[i] = -1;
        }
    }

    static inline bool fighterHasKitSupport(int ftKind)
    {
        switch (ftKind)
        {
            case kKitFtKirby:
            case kKitFtLuigi:
            case kKitFtBowser:
            case kKitFtPopo:
            case kKitFtNana:
            case kKitFtGameWatch:
            case kKitFtMetaKnight:
            case kKitFtPit:
            case kKitFtZss:
            case kKitFtOlimar:
            case kKitFtCharizard:
            case kKitFtIke:
            case kKitFtKnuckles:
            case kKitFtSnake:
            case kKitFtWarioMan:
                return true;
            default:
                return false;
        }
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static inline void fighterKitAddWrite(FighterKitPlan& plan, u8 kind, u8 target, u32 id, s32 iv, float fv, bool bv)
    {
        if (plan.writeCount >= kKitMaxWrites)
        {
            return;
        }
        VarWrite& w = plan.writes[plan.writeCount++];
        w.kind = kind;
        w.target = target;
        w.boolVal = bv ? static_cast<u8>(1) : static_cast<u8>(0);
        w.pad = 0;
        w.id = id;
        w.intVal = iv;
        w.floatVal = fv;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static inline void fighterKitAddLaBasic(FighterKitPlan& plan, u32 id, s32 v, u8 target = kVarTargetSelf)
    {
        fighterKitAddWrite(plan, kVarLaBasic, target, id, v, 0.0f, false);
    }

    static inline void fighterKitAddLaFloat(FighterKitPlan& plan, u32 id, float v, u8 target = kVarTargetSelf)
    {
        fighterKitAddWrite(plan, kVarLaFloat, target, id, 0, v, false);
    }

    static inline void fighterKitAddLaBit(FighterKitPlan& plan, u32 id, bool v, u8 target = kVarTargetSelf)
    {
        fighterKitAddWrite(plan, kVarLaBit, target, id, 0, 0.0f, v);
    }

    static inline void fighterKitAddRaBasic(FighterKitPlan& plan, u32 id, s32 v, u8 target = kVarTargetSelf)
    {
        fighterKitAddWrite(plan, kVarRaBasic, target, id, v, 0.0f, false);
    }

    static inline void fighterKitAddRaBit(FighterKitPlan& plan, u32 id, bool v, u8 target = kVarTargetSelf)
    {
        fighterKitAddWrite(plan, kVarRaBit, target, id, 0, 0.0f, v);
    }

    // Resolves fixed per-color maturity (0 Leaf, 1 Bud, 2 Flower, or -1 Default/Random)
    // using 5x 2-bit per-color overrides with fallback to globalMaturity.
    static inline s8 kitOlimarResolveMaturity(u8 globalMaturity, u16 colorMaturityBits, u8 color)
    {
        if (color >= kKitOlimarColorCount)
        {
            return -1;
        }
        const u8 per = static_cast<u8>((colorMaturityBits >> (color * 2)) & 0x3u);
        if (per != 0u)
        {
            return static_cast<s8>(per - 1u);
        }
        const u8 glob = kitClampChoice(globalMaturity, kKitOliMatCount);
        return (glob == kKitOliMatDefault || glob == kKitOliMatRandom) ? static_cast<s8>(-1)
                                                                       : static_cast<s8>(glob - 1u);
    }

    // Deterministic PRNG 4-Pikmin lineup shuffler honoring 5-bit pullPoolMask
    // (bit 0..4 = Red/Yellow/Blue/White/Purple; 0 falls back to all-5 0x1F)
    // and resolving global + per-color maturity (rolling independent Leaf/Bud/Flower
    // per slot when globalMaturity == kKitOliMatRandom).
#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static inline void olimarShuffleLineup(u8 pullPoolMask, u8 globalMaturity, u16 colorMaturityBits, u32 seed,
                                           u8 outLineup[4], s8 outMaturity[4])
    {
        u8 effMask = static_cast<u8>(pullPoolMask & kKitOlimarPullPoolAll);
        if (effMask == 0u)
        {
            effMask = kKitOlimarPullPoolAll;
        }
        u8 pool[kKitOlimarColorCount];
        int poolCount = 0;
        for (int c = 0; c < kKitOlimarColorCount; c++)
        {
            if (((effMask >> c) & 1u) != 0u)
            {
                pool[poolCount++] = static_cast<u8>(c);
            }
        }
        const u8 glob = kitClampChoice(globalMaturity, kKitOliMatCount);
        u32 prng = seed;
        for (int i = 0; i < 4; i++)
        {
            const u32 r = kitPrngNext(prng);
            const u8 color = pool[static_cast<int>(r % static_cast<u32>(poolCount))];
            outLineup[i] = color;
            s8 mat = kitOlimarResolveMaturity(glob, colorMaturityBits, color);
            if (mat < 0 && glob == kKitOliMatRandom)
            {
                mat = static_cast<s8>(kitPrngNext(prng) % 3u);
            }
            outMaturity[i] = mat;
        }
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // True for Ice Climbers co-op special statuses (Squall Hammer 0x113 / Belay 0x114 & 0x117..0x11F).
    static inline bool icStatusIsCoopSpecial(s16 status)
    {
        return status == game::kStatusSpecialS || status == game::kStatusSpecialHi
               || (status >= kKitStatusIcCoopFirst && status <= kKitStatusIcCoopLast);
    }

    // True when Nana must yield Hold Spot AI freeze so throws, grabs, hitstun,
    // slips, command grabs, out-of-play transitions, Belay, and Squall never lock up.
    static inline bool icStatusYieldsHoldSpot(s16 status)
    {
        if (status < 0)
        {
            return true;
        }
        if (status >= game::kStatusCatch && status <= game::kStatusThrow)
        {
            return true;
        }
        if (status >= game::kStatusCapturePulled && status <= game::kStatusCaptureThrown)
        {
            return true;
        }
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
        if (status >= game::kStatusSwimDrown && status <= game::kStatusRebirth)
        {
            return true;
        }
        if (status >= game::kStatusBury && status <= game::kStatusIceJump)
        {
            return true;
        }
        if (status >= game::kStatusCapturePulledYoshi && status <= game::kStatusCaptureCutYoshi)
        {
            return true;
        }
        if (status >= 0xCC && status <= 0xFF)
        {
            return true;
        }
        if (status == game::kStatusStandby || status == game::kStatusEntry)
        {
            return true;
        }
        if (icStatusIsCoopSpecial(status))
        {
            return true;
        }
        return false;
    }

    static inline bool icPartnerIsAbsentOrDead(s16 partnerStatus, u8 partnerOutOfPlay)
    {
        return partnerOutOfPlay != 0 || partnerStatus < 0 || partnerStatus == game::kStatusDead
               || partnerStatus == game::kStatusStandby;
    }

    static inline bool icPartnerNeedsRevive(s16 partnerStatus, u8 partnerOutOfPlay)
    {
        if (partnerStatus == game::kStatusRebirth || partnerStatus == game::kStatusEntry)
        {
            return false;
        }
        return icPartnerIsAbsentOrDead(partnerStatus, partnerOutOfPlay);
    }

    // Computes Nana's safe warped X coordinate clamped inside [stageLeftX + 6, stageRightX - 6].
    static inline float icComputeSafePartnerX(u8 offsetMode, float popoX, float popoLr,
                                              float stageLeftX, float stageRightX)
    {
        const float left = math::isFinitef(stageLeftX) ? stageLeftX : -60.0f;
        const float right = math::isFinitef(stageRightX) ? stageRightX : 60.0f;
        const float px = math::isFinitef(popoX) ? popoX : 0.0f;
        const float dir = (math::isFinitef(popoLr) && popoLr < 0.0f) ? -1.0f : 1.0f;
        const float lo = left + 6.0f;
        const float hi = right - 6.0f;
        const float mid = 0.5f * (left + right);
        if (lo > hi)
        {
            return mid;
        }
        float rawX = px;
        if (offsetMode == kIcOffsetDesyncClose)
        {
            rawX = px - dir * 14.0f;
        }
        else if (offsetMode == kIcOffsetSplitMid)
        {
            rawX = px - dir * 32.0f;
        }
        else if (offsetMode == kIcOffsetSplitEdge)
        {
            if (px > mid)
            {
                rawX = lo;
            }
            else if (px < mid)
            {
                rawX = hi;
            }
            else
            {
                rawX = (dir > 0.0f) ? lo : hi;
            }
        }
        return math::clampf(rawX, lo, hi);
    }

    // Builds the declarative per-frame FighterKitPlan for one fighter.
    static inline void fighterKitPlanStep(const FighterKitsConfig& cfg, const FighterKitFrameIn& in,
                                          FighterKitState& st, FighterKitPlan& plan)
    {
        fighterKitPlanClear(plan);
        if (in.outOfPlay != 0)
        {
            return;
        }

        switch (in.ftKind)
        {
            // --- 8 verified P+ 3.2.1b single-knob overrides ---
            case kKitFtBowser:
            {
                const u8 mode = kitClampChoice(cfg.bowserFireball, kBowserFireCount);
                if (mode == kBowserFireAlwaysReady)
                {
                    // FitBowser.pac tests exact equality against 50.0f.
                    fighterKitAddLaFloat(plan, kKitVarBowserFireball, 50.0f);
                }
                else if (mode == kBowserFireEmpty)
                {
                    fighterKitAddLaFloat(plan, kKitVarBowserFireball, 37.0f);
                    fighterKitAddLaBit(plan, kKitVarBowserFireballReady, false);
                }
                break;
            }

            case kKitFtWarioMan:
            {
                // Wario-Man uses LA-Basic[65] (0/60/120) ONLY; never LA-Basic[66] or LA-Bit[63].
                const u8 mode = kitClampChoice(cfg.warioManWaft, kWarioManWaftCount);
                if (mode != kWarioManWaftDefault)
                {
                    static const s32 kWaftVals[3] = { 0, 60, 120 };
                    fighterKitAddLaBasic(plan, kKitVarWarioManWaft, kWaftVals[mode - 1]);
                }
                break;
            }

            case kKitFtZss:
            {
                if (kitClampChoice(cfg.zssFlipJump, kKitToggleCount) == kKitToggleOn)
                {
                    fighterKitAddLaBit(plan, kKitVarZssFlipJumpUsed, false);
                }
                break;
            }

            case kKitFtIke:
            {
                const u8 mode = kitClampChoice(cfg.ikeQdCharge, kIkeQdCount);
                if (mode == kIkeQdHoldableFull)
                {
                    // Holdable Full avoids the 0x11A auto-launch trap by capping RA-Basic[11]
                    // at 148 during startup/hold (0x113 / 0x11A); fighter_kits.cpp promotes on the
                    // exact B-release frame before FitIke.pac enters 0x11B, with 0x11B as backstop.
                    if (in.status == game::kStatusSpecialS || in.status == kKitStatusIkeQdHold)
                    {
                        fighterKitAddRaBasic(plan, kKitVarIkeQdCharge, 148);
                        fighterKitAddRaBasic(plan, kKitVarIkeQdStep, 40);
                        fighterKitAddRaBit(plan, kKitVarIkeQdFullFlag, false);
                    }
                    else if (in.status == kKitStatusIkeQdDash)
                    {
                        fighterKitAddRaBasic(plan, kKitVarIkeQdCharge, 150);
                        fighterKitAddRaBasic(plan, kKitVarIkeQdStep, 40);
                        fighterKitAddRaBit(plan, kKitVarIkeQdFullFlag, true);
                    }
                }
                else if (mode == kIkeQdInstantFull)
                {
                    if (in.status == game::kStatusSpecialS || in.status == kKitStatusIkeQdHold
                        || in.status == kKitStatusIkeQdDash)
                    {
                        fighterKitAddRaBasic(plan, kKitVarIkeQdCharge, 150);
                        fighterKitAddRaBasic(plan, kKitVarIkeQdStep, 40);
                        fighterKitAddRaBit(plan, kKitVarIkeQdFullFlag, true);
                    }
                }
                break;
            }

            case kKitFtKnuckles:
            {
                if (kitClampChoice(cfg.knucklesGlide, kKitToggleCount) == kKitToggleOn)
                {
                    fighterKitAddLaBasic(plan, kKitVarKnucklesGlideCount, 0);
                    fighterKitAddLaBit(plan, kKitVarKnucklesGlideUsed, false);
                }
                break;
            }

            case kKitFtMetaKnight:
            {
                if (kitClampChoice(cfg.mkGlide, kKitToggleCount) == kKitToggleOn)
                {
                    fighterKitAddLaBit(plan, kKitVarCommonNoGlide, false);
                    fighterKitAddLaBit(plan, kKitVarMkGlideUsed, false);
                }
                break;
            }

            case kKitFtPit:
            {
                if (kitClampChoice(cfg.pitGlide, kKitToggleCount) == kKitToggleOn)
                {
                    fighterKitAddLaFloat(plan, kKitVarPitGlideFuel, 75.0f);
                    fighterKitAddLaBit(plan, kKitVarCommonNoGlide, false);
                    fighterKitAddLaBit(plan, kKitVarPitGlideUsed, false);
                }
                break;
            }

            case kKitFtCharizard:
            {
                if (kitClampChoice(cfg.charizardGlide, kKitToggleCount) == kKitToggleOn)
                {
                    fighterKitAddLaBit(plan, kKitVarCommonNoGlide, false);
                    fighterKitAddLaBit(plan, kKitVarCharizardGlideUsed, false);
                }
                break;
            }

            // --- Flagship 1: Olimar (0x19) ---
            case kKitFtOlimar:
            {
                if (cfg.olimarRandomizeOnReset != 0 && in.resetEdge != 0)
                {
                    st.prngStep++;
                    const u32 seed = kitMix32(in.rngSeed ^ (st.prngStep * 0x9E3779B9u));
                    olimarShuffleLineup(cfg.olimarPullPoolMask, cfg.olimarGlobalMaturity, cfg.olimarColorMaturity,
                                        seed, plan.olimarLineup, plan.olimarMaturity);
                    plan.triggerOlimarShuffle = 1;
                }
                break;
            }

            // --- Flagship 2: Ice Climbers (0x0F Popo / 0x10 Nana) ---
            case kKitFtPopo:
            {
                const u8 nanaState = kitClampChoice(cfg.icNanaState, kIcNanaStateCount);
                const u8 nanaOffset = kitClampChoice(cfg.icNanaOffset, kIcOffsetCount);
                const u8 nanaAi = kitClampChoice(cfg.icNanaAi, kIcAiCount);
                const bool partnerAbsent = icPartnerIsAbsentOrDead(in.partnerStatus, in.partnerOutOfPlay);

                if (nanaState == kIcNanaSoloPopo)
                {
                    if (!partnerAbsent)
                    {
                        plan.despawnPartner = 1;
                    }
                    break;
                }
                if (nanaState == kIcNanaAutoRevive && icPartnerNeedsRevive(in.partnerStatus, in.partnerOutOfPlay))
                {
                    plan.revivePartner = 1;
                }
                if (nanaOffset != kIcOffsetDefault && in.resetEdge != 0
                    && (!partnerAbsent || plan.revivePartner != 0))
                {
                    plan.warpPartner = 1;
                    plan.partnerX = icComputeSafePartnerX(nanaOffset, in.popoX, in.popoLr,
                                                          in.stageLeftX, in.stageRightX);
                    plan.partnerY = math::isFinitef(in.floorY) ? in.floorY : 0.0f;
                }
                if (nanaAi == kIcAiHoldSpot)
                {
                    const bool popoInCoop = icStatusIsCoopSpecial(in.status);
                    const bool partnerYields = (in.partnerOutOfPlay != 0) || (in.partnerHurtOrGrabbed != 0)
                                               || icStatusYieldsHoldSpot(in.partnerStatus);
                    if (!popoInCoop && !partnerYields)
                    {
                        plan.freezePartnerAi = 1;
                        plan.clearPartnerLinkBit = 1;
                        fighterKitAddLaBit(plan, kKitVarIcNanaLinkBit, false, kVarTargetPartner);
                    }
                }
                break;
            }

            case kKitFtNana:
            {
                const u8 nanaState = kitClampChoice(cfg.icNanaState, kIcNanaStateCount);
                const u8 nanaAi = kitClampChoice(cfg.icNanaAi, kIcAiCount);
                if (nanaState == kIcNanaSoloPopo)
                {
                    if (in.status != game::kStatusDead && in.status != game::kStatusStandby)
                    {
                        plan.despawnPartner = 1;
                    }
                    break;
                }
                if (nanaAi == kIcAiHoldSpot && in.hurtOrGrabbed == 0 && !icStatusYieldsHoldSpot(in.status))
                {
                    plan.freezePartnerAi = 1;
                    plan.clearPartnerLinkBit = 1;
                    fighterKitAddLaBit(plan, kKitVarIcNanaLinkBit, false, kVarTargetSelf);
                }
                break;
            }

            // --- Flagship 3: Luigi (0x08) ---
            case kKitFtLuigi:
            {
                const u8 mis = kitClampChoice(cfg.luigiMisfire, kKitLuigiMisfireCount);
                if (mis == kKitLuigiMisfireAlways)
                {
                    fighterKitAddLaBasic(plan, kKitVarLuigiMisfireCount, kKitLuigiMisfireAt);
                }
                else if (mis == kKitLuigiMisfireNever)
                {
                    fighterKitAddLaBasic(plan, kKitVarLuigiMisfireCount, kKitLuigiMisfireAt - 1);
                }
                else if (mis == kKitLuigiMisfireStoredReady)
                {
                    fighterKitAddLaBasic(plan, kKitVarLuigiMisfireCount, kKitLuigiMisfireAt);
                    fighterKitAddLaBit(plan, kKitVarLuigiMisfireStored, false);
                }
                else if (mis == kKitLuigiMisfireRandom4To7 && in.resetEdge != 0)
                {
                    st.prngStep++;
                    u32 prng = kitMix32(in.rngSeed ^ (st.prngStep * 0x9E3779B9u));
                    const s32 rolled = 4 + static_cast<s32>(kitPrngNext(prng) % 4u);
                    st.luigiLastRoll = static_cast<u8>(rolled);
                    plan.luigiRolledCount = static_cast<u8>(rolled);
                    fighterKitAddLaBasic(plan, kKitVarLuigiWaitInit, 1);
                    fighterKitAddLaBasic(plan, kKitVarLuigiMisfireCount, rolled);
                    fighterKitAddLaBit(plan, kKitVarLuigiMisfireStored, false);
                }

                const u8 pwr = kitClampChoice(cfg.luigiMisfirePower, kKitLuigiPowerCount);
                if (pwr != kKitLuigiPowerDefault)
                {
                    static const s32 kPowerVals[5] = { 27, 24, 21, 18, 15 };
                    fighterKitAddLaBasic(plan, kKitVarLuigiMisfirePower, kPowerVals[pwr - 1]);
                }

                if (kitClampChoice(cfg.luigiCycloneCharge, kKitToggleCount) == kKitToggleOn)
                {
                    fighterKitAddLaBit(plan, kKitVarLuigiCycloneFlagA, false);
                    fighterKitAddLaBit(plan, kKitVarLuigiCycloneFlagB, false);
                }
                break;
            }

            // --- Flagship 4: Mr. Game & Watch (0x12) ---
            case kKitFtGameWatch:
            {
                const u8 judgeMode = kitClampChoice(cfg.gnwJudge, kKitGnwJudgeCount);
                if (judgeMode == kKitGnwJudgeDefault)
                {
                    st.gnwActiveJudge = 0;
                    st.gnwLastMode = kKitGnwJudgeDefault;
                }
                else if (judgeMode <= kKitGnwJudge9)
                {
                    st.gnwActiveJudge = judgeMode;
                    st.gnwLastMode = judgeMode;
                }
                else
                {
                    if (st.gnwLastMode != judgeMode)
                    {
                        st.gnwActiveJudge = 0;
                        st.gnwLastMode = judgeMode;
                    }
                    if (in.resetEdge != 0)
                    {
                        st.prngStep++;
                        u32 prng = kitMix32(in.rngSeed ^ (st.prngStep * 0x9E3779B9u));
                        const u32 r = kitPrngNext(prng);
                        u8 rolled = 1;
                        if (judgeMode == kKitGnwJudgeRandomOdd)
                        {
                            static const u8 kOdds[5] = { 1, 3, 5, 7, 9 };
                            rolled = kOdds[r % 5u];
                        }
                        else if (judgeMode == kKitGnwJudgeRandomEven)
                        {
                            static const u8 kEvens[4] = { 2, 4, 6, 8 };
                            rolled = kEvens[r % 4u];
                        }
                        else
                        {
                            // Random Fresh: uniform 1..9 without repeating immediate previous value.
                            if (st.gnwLastJudge >= 1u && st.gnwLastJudge <= 9u)
                            {
                                u8 cand = static_cast<u8>((r % 8u) + 1u);
                                if (cand >= st.gnwLastJudge)
                                {
                                    cand++;
                                }
                                rolled = cand;
                            }
                            else
                            {
                                rolled = static_cast<u8>((r % 9u) + 1u);
                            }
                        }
                        st.gnwLastJudge = rolled;
                        st.gnwActiveJudge = rolled;
                    }
                }

                if (st.gnwActiveJudge >= 1u && st.gnwActiveJudge <= 9u)
                {
                    plan.gnwActiveJudge = st.gnwActiveJudge;
                    fighterKitAddLaBasic(plan, kKitVarGnwJudgeNext, static_cast<s32>(st.gnwActiveJudge) - 1);
                    // Preserve LA-Basic[68] during status 0x113 (SpecialS) so wnGameWatchPanel's
                    // visible sign digit matches the active Judge hitbox.
                    if (in.status != game::kStatusSpecialS)
                    {
                        fighterKitAddLaBasic(plan, kKitVarGnwJudgeBefore, static_cast<s32>(st.gnwActiveJudge % 9u));
                    }
                }

                const u8 bp = kitClampChoice(cfg.gnwBucketPower, kKitGnwPowerCount);
                if (bp != kKitGnwPowerDefault)
                {
                    static const float kBucketPowerVals[4] = { 12.0f, 24.0f, 36.0f, 60.0f };
                    fighterKitAddLaFloat(plan, kKitVarGnwBucketDamage, kBucketPowerVals[bp - 1]);
                }
                break;
            }

            // --- Flagship 5: Snake (0x2E) ---
            case kKitFtSnake:
            {
                const u8 cyph = kitClampChoice(cfg.snakeCypher, kKitSnakeCypherCount);
                if (cyph == kKitSnakeCypherUnlimited)
                {
                    fighterKitAddLaFloat(plan, kKitVarSnakeCypherUses, 0.0f);
                    fighterKitAddLaBit(plan, kKitVarSnakeCypherUsed, false);
                }
                else if (cyph >= kKitSnakeCypherDecay1)
                {
                    fighterKitAddLaFloat(plan, kKitVarSnakeCypherUses, static_cast<float>(cyph - 1));
                }
                break;
            }

            default:
                break;
        }
    }

    // Verified P+ 3.2.1b FT_KIRBY.REL work variables, ability-module offset, and
    // special status range for Kirby Copy Hat (Stage & Cast > Kirby Copy Hat).
    enum KirbyCopyConst {
        kKirbyVarCopyKind = 0x10000048,    // LA-Basic[72]: active copied ftKind (-1 none)
        kKirbyVarCopyOppSlot = 0x10000049, // LA-Basic[73]: opponent ftEntry::m_slotIndex (-1 none)
        kKirbyVarHasCopy = 0x12000042,     // LA-Bit[66]: 1 when a copy ability is active
        kKirbyAbilityKindOff = 0x1C28C,    // ftKirby + 0x1B72C (ftKirbyCopyAbilityModule) + 0xB60
        kKirbyStatusSpecFirst = 0x117,     // Inhale/Swallow/Spit/Stone/Copy-Specials start
        kKirbyStatusSpecLast = 0x1BF,      // Copy-Specials end
        kKirbyFtKindCount = 0x37           // Fighter_Count
    };

    enum KitKirbyCopyHat {
        kKitKirbyCopyDefault = 0,
        kKitKirbyCopyOpponent = 1,
        kKitKirbyCopyCount = 2
    };

    enum KirbyCopyActionKind {
        kKirbyActNone = 0,
        kKirbyActSetup = 1,
        kKirbyActCancel = 2,
        kKirbyActCancelAndSetup = 3
    };

    struct KirbyCopyCandidate {
        s16 playerNo;
        s16 ftKind;
        s16 slotNo; // ftEntry::m_slotIndex passed as oppSlotNo to ftKirby::setupCopy
        u8 cpu;
        u8 outOfPlay;
    };

    struct KirbyCopyFrameIn {
        s16 status;
        s16 wantCopyKind;    // -1 when no copyable opponent exists
        s16 wantOppSlotNo;   // -1 when none
        s16 liveCopyKind;    // LA-Basic[72] (-1 none)
        s16 liveOppSlotNo;   // LA-Basic[73] (-1 none)
        s16 liveAbilityKind; // *(s32*)(kirby + 0x1C28C) (-1 none)
        u8 mode;             // KitKirbyCopyHat (0 Default, 1 Opponent)
        u8 liveHasCopy;      // LA-Bit[66] (0 or 1)
        u8 resourceReady;    // ftManager::isReadyKirbyCopyResource(...) == 1
        u8 outOfPlay;
        u8 hurtOrGrabbed;
        u8 pad[3];
    };

    struct KirbyCopyState {
        u8 lastMode;
        u8 pendingCancel;
        u8 primed;
        u8 pad;
    };

    struct KirbyCopyAction {
        u8 kind;      // KirbyCopyActionKind
        u8 pad;
        s16 copyKind; // valid on kKirbyActSetup / kKirbyActCancelAndSetup
        s16 oppSlotNo;
        s16 pad2;
    };

    static inline void kirbyCopyStateReset(KirbyCopyState& st)
    {
        memset(&st, 0, sizeof(st));
    }

    // Verified against P+ 3.2.1b FT_KIRBY.REL sec[4]+0xD0 copy ability table
    // (0x330 sentinel entries and self-copy Kirby/Alloys/unused slots rejected).
    static inline bool kirbyCopyKindAllowed(int ftKind)
    {
        if (ftKind < 0 || ftKind >= kKirbyFtKindCount)
        {
            return false;
        }
        switch (ftKind)
        {
            case kKitFtKirby:
            case 0x1C: // Pokemon Trainer (background)
            case 0x28: // DrMario (unused)
            case 0x2A: // ToonZelda (unused)
            case 0x2B: // ToonSheik (unused)
            case 0x32: // Alloy Red
            case 0x33: // Alloy Blue
            case 0x34: // Alloy Yellow
            case 0x35: // Alloy Green
                return false;
            default:
                return true;
        }
    }

    // The 6 fighters whose FT_KIRBY.REL copy ability replaces Kirby's full-body ScnMdl
    // and swaps soMotionModule's AnimObjCacheModule (sec[4]+0xD0 column 3 == 1).
    static inline bool kirbyCopyUsesFullBodySwap(int ftKind)
    {
        return ftKind == 0x01 || ftKind == 0x12 || ftKind == 0x13
               || ftKind == 0x19 || ftKind == 0x25 || ftKind == 0x2E;
    }

    // Statuses where mutating Kirby's copy hat or full-body model is unsafe:
    // out-of-play/entry, taunts, capture/damage knockback, and all special/copy statuses.
    static inline bool kirbyStatusBlocksCopyChange(s16 status)
    {
        if (status < 0)
        {
            return true;
        }
        if (status >= game::kStatusCapturePulled && status <= game::kStatusDamageFall)
        {
            return true;
        }
        if (status >= game::kStatusCapturePulledYoshi && status <= game::kStatusCaptureCutYoshi)
        {
            return true;
        }
        if (status == game::kStatusDead || status == game::kStatusRebirth || status == game::kStatusStandby
            || status == game::kStatusEntry || status == game::kStatusAppeal || status == game::kStatusSmashAppeal)
        {
            return true;
        }
        if (status >= game::kStatusSpecialN && status <= kKirbyStatusSpecLast)
        {
            return true;
        }
        return false;
    }

    // Picks the copyable opponent for a Kirby slot across 2P-4P matches.
    // Prefers the lowest-playerNo copyable fighter on the opposite human/CPU side
    // (falling back to any other copyable fighter in mixed 4P matches).
    static inline bool kirbyCopyPickOpponent(int selfPlayerNo, u8 selfCpu, const KirbyCopyCandidate* cands,
                                             int candCount, s16& outKind, s16& outSlotNo)
    {
        outKind = -1;
        outSlotNo = -1;
        if (cands == NULL || candCount <= 0)
        {
            return false;
        }
        for (int pass = 0; pass < 2; pass++)
        {
            int bestIdx = -1;
            for (int i = 0; i < candCount; i++)
            {
                const KirbyCopyCandidate& c = cands[i];
                if (c.playerNo == selfPlayerNo || c.slotNo < 0 || !kirbyCopyKindAllowed(c.ftKind))
                {
                    continue;
                }
                if (pass == 0 && c.cpu == selfCpu)
                {
                    continue;
                }
                if (bestIdx < 0 || c.playerNo < cands[bestIdx].playerNo)
                {
                    bestIdx = i;
                }
            }
            if (bestIdx >= 0)
            {
                outKind = cands[bestIdx].ftKind;
                outSlotNo = cands[bestIdx].slotNo;
                return true;
            }
        }
        return false;
    }

    // Pure per-frame Kirby Copy Hat action planner.
    // Guarantees:
    //  - Default leaves vanilla/manually-inhaled hats untouched.
    //  - Switching Opponent -> Default silently cancels once outside blocked statuses.
    //  - Opponent never calls setupCopy over an existing hat without cancelCopy first.
    //  - Unready copy resources (e.g. mid-transform or Fighter Swap) defer cleanly
    //    without tearing down an existing hat prematurely.
    static inline void kirbyCopyPlanStep(const KirbyCopyFrameIn& in, KirbyCopyState& st, KirbyCopyAction& act)
    {
        memset(&act, 0, sizeof(act));
        act.copyKind = -1;
        act.oppSlotNo = -1;

        const u8 mode = kitClampChoice(in.mode, kKitKirbyCopyCount);
        const bool hasLiveCopy = (in.liveHasCopy != 0) || (in.liveAbilityKind >= 0);

        if (st.primed == 0)
        {
            st.primed = 1;
            st.lastMode = mode;
            st.pendingCancel = 0;
        }
        else if (mode == kKitKirbyCopyDefault && st.lastMode == kKitKirbyCopyOpponent)
        {
            st.pendingCancel = 1;
            st.lastMode = kKitKirbyCopyDefault;
        }
        else
        {
            st.lastMode = mode;
            if (mode == kKitKirbyCopyOpponent)
            {
                st.pendingCancel = 0;
            }
        }

        if (mode == kKitKirbyCopyDefault)
        {
            if (st.pendingCancel == 0)
            {
                return;
            }
            if (!hasLiveCopy)
            {
                st.pendingCancel = 0;
                return;
            }
            if (in.outOfPlay != 0 || in.hurtOrGrabbed != 0 || kirbyStatusBlocksCopyChange(in.status))
            {
                return;
            }
            st.pendingCancel = 0;
            act.kind = kKirbyActCancel;
            return;
        }

        if (!kirbyCopyKindAllowed(in.wantCopyKind) || in.wantOppSlotNo < 0)
        {
            return;
        }
        if (in.liveHasCopy != 0 && in.liveCopyKind == in.wantCopyKind && in.liveAbilityKind == in.wantCopyKind
            && in.liveOppSlotNo == in.wantOppSlotNo)
        {
            return;
        }
        if (in.outOfPlay != 0 || in.hurtOrGrabbed != 0 || kirbyStatusBlocksCopyChange(in.status))
        {
            return;
        }
        if (in.resourceReady == 0)
        {
            return;
        }
        act.kind = hasLiveCopy ? static_cast<u8>(kKirbyActCancelAndSetup) : static_cast<u8>(kKirbyActSetup);
        act.copyKind = in.wantCopyKind;
        act.oppSlotNo = in.wantOppSlotNo;
    }
}
}
