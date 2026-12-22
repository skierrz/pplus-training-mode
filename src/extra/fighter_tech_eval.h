#pragma once

#include <string.h>
#include <types.h>

#ifdef TM_MODULE_EXTRA
#include "extra/menu_descriptions.h"
#endif
#include "shared/game/status_ids.h"
#include "shared/math_util.h"

// Compact C++03 45-fighter character-specific tech detector & quality grader
// for Project+ 3.2.1b (zero UI/GX, zero heap, zero libm, zero universal techs).
//
// Verified P+ 3.2.1b ftKind IDs: BrawlHeaders ft/ft_entry.h + CloneEngine.asm:43-64
// (Mewtwo 0x26, Roy 0x27, Knuckles 0x2D). Status IDs, subactions, frame windows,
// and work vars verified directly against P+ 3.2.1b Fit*.pac, FT_*.REL, & Source/.
namespace tm {
namespace extra {
    enum FighterTechConst {
        kFtTechMaxEvents = 8, kFtTechTextLen = 24, kFtTechNoFrame = -1,
        kFtTechMotAirN = 0x62, kFtTechMotAirF = 0x63, kFtTechMotAirB = 0x64,
        kFtTechMotAirHi = 0x65, kFtTechMotAirLw = 0x66
    };

    enum FighterTechGrade {
        kFtTechGradeRed = 0,     // Red / Late / Missed / Sour
        kFtTechGradeGold = 1,    // Gold / Good
        kFtTechGradeEmerald = 2  // Emerald / Perfect / Sweetspot
    };

    // Verified P+ 3.2.1b ftKind IDs (ft_entry.h + CloneEngine.asm).
    enum FtEvalKind {
        kFtEvalMario = 0x00, kFtEvalDonkeyKong = 0x01, kFtEvalLink = 0x02, kFtEvalSamus = 0x03,
        kFtEvalYoshi = 0x04, kFtEvalKirby = 0x05, kFtEvalFox = 0x06, kFtEvalPikachu = 0x07,
        kFtEvalLuigi = 0x08, kFtEvalFalcon = 0x09, kFtEvalNess = 0x0A, kFtEvalBowser = 0x0B,
        kFtEvalPeach = 0x0C, kFtEvalZelda = 0x0D, kFtEvalSheik = 0x0E, kFtEvalPopo = 0x0F,
        kFtEvalNana = 0x10, kFtEvalMarth = 0x11, kFtEvalGameWatch = 0x12, kFtEvalFalco = 0x13,
        kFtEvalGanondorf = 0x14, kFtEvalWario = 0x15, kFtEvalMetaKnight = 0x16, kFtEvalPit = 0x17,
        kFtEvalZss = 0x18, kFtEvalOlimar = 0x19, kFtEvalLucas = 0x1A, kFtEvalDiddy = 0x1B,
        kFtEvalCharizard = 0x1D, kFtEvalSquirtle = 0x1E, kFtEvalIvysaur = 0x1F, kFtEvalDedede = 0x20,
        kFtEvalLucario = 0x21, kFtEvalIke = 0x22, kFtEvalRob = 0x23, kFtEvalJigglypuff = 0x25,
        kFtEvalMewtwo = 0x26, kFtEvalRoy = 0x27, kFtEvalToonLink = 0x29, kFtEvalWolf = 0x2C,
        kFtEvalKnuckles = 0x2D, kFtEvalSnake = 0x2E, kFtEvalSonic = 0x2F, kFtEvalGigaBowser = 0x30,
        kFtEvalWarioMan = 0x31
    };

    // Verified P+ 3.2.1b fighter-specific status & subaction IDs (Fit*.pac).
    enum FtEvalStatusId {
        kFteStFalcoShineHit = 0x118, kFteStSpacieShineLoop = 0x11A, kFteStSpacieShineHit = 0x11B,
        kFteStPeachFloat = 0x11E,
        kFteStMewtwoTpMove = 0x11B, kFteStMewtwoTpEnd = 0x11C, kFteStMewtwoHover = 0x120,
        kFteStMewtwoSubTpGnd = 0x1DC, kFteStMewtwoSubTpAir = 0x1DD, kFteStMewtwoSubTpStale = 0x3B,
        kFteStGanonWizFootEnd = 0x11E, kFteStGanonChokeGrab = 0x11B, kFteStGanonChokeAir = 0x11C,
        kFteStYoshiEggLand = 0x11F,
        kFteStPsiPktHold = 0x11A, kFteStPsiPktRocket = 0x11C, kFteStPsiPktBonk = 0x11D,
        kFteStNessMagHold = 0x11E, kFteStNessMagHit = 0x11F, kFteStNessMagEnd = 0x120,
        kFteStLucasMagHold = 0x11F, kFteStLucasMagHit = 0x120, kFteStLucasMagEnd = 0x121,
        kFteStSamusBombGround = 0x11D, kFteStSamusBombAir = 0x11E, kFteStSamusSubAirCatch = 0xEA,
        kFteStSquirtleWithdraw = 0x119,
        kFteStIvySubBeamG = 0x3D, kFteStIvySubBeamA = 0x3E, kFteStIvySubBeamA2 = 0x3A,
        kFteStZssDivekick = 0x11B, kFteStZssFootstool = 0x11C,
        kFteStDiddyPopgunAir = 0x118, kFteStRobBoostAir = 0x118,
        kFteStLucarioCharge = 0x117, kFteStLucarioChargeMax = 0x118, kFteStLucarioAscCancel = 0x11E,
        kFteStIkeQdStart = 0x11A, kFteStIkeQdDash = 0x11B, kFteStIkeQdEnd = 0x11C,
        kFteStIkeSubQdHit = 0x2E, kFteStIkeSubQdCrit = 0x2F,
        kFteStSonicHomingStart = 0x118, kFteStSonicSpinDashAir = 0x11A, kFteStSonicHomingBounce = 0x11C,
        kFteStSonicSpinS = 0x11D, kFteStSonicSpinRoll = 0x11E, kFteStSonicSpinTurn = 0x120,
        kFteStSonicSpinJump = 0x122, kFteStSonicSpinHold = 0x124,
        kFteStCharizardSubGlideTurn = 0x59,
        kFteStKnucklesWallCling = 0x117, kFteStKnucklesGlideCancelS = 0x118,
        kFteStKnucklesSubGlideLoop = 0x3D, kFteStKnucklesSubGlideTurn = 0x1B, kFteStKnucklesSubGlideEnd = 0x1C,
        kFteStKnucklesSpinHold = 0x11D, kFteStKnucklesSpinDash = 0x11E,
        kFteStKnucklesSpinTurn = 0x120, kFteStKnucklesSpinJump = 0x122,
        kFteStZeldaFaroreEnd = 0x11A, kFteStZeldaEmerge = 0x11B,
        kFteStZeldaSubFaroreHi = 0x3C, kFteStZeldaSubFaroreS = 0x3D, kFteStZeldaSubFaroreLw = 0x3E,
        kFteStSheikNeedleLoop = 0x117, kFteStSheikNeedleThrow = 0x118,
        kFteStSheikNeedleCancel = 0x119, kFteStSheikEmerge = 0x11E,
        kFteStIcBelaySolo = 0x118, kFteStIcBelayLinked = 0x119,
        kFteStLuigiMisfireLaunch = 0x118, kFteStLuigiSubMisfire = 0x1D3,
        kFteStSnakeCypherHang = 0x117, kFteStSnakeCypherCut = 0x118, kFteStSnakeStickyC4 = 0x12F,
        kFteStGnwBucketBrake = 0x119,
        kFteStOlimarPluckStart = 0x1CE, kFteStOlimarAirPluck = 0x1D0,
        kFteStDkGiantPunch = 0x130, kFteStDkSubAirSlap = 0x3A,
        kFteStDkSubGpFullG = 0x1E8, kFteStDkSubGpFullA = 0x1ED,
        kFteStDkSubGpPartG = 0x1E7, kFteStDkSubGpPartA = 0x1EC,
        kFteStKirbyCutterDash = 0x129, kFteStKirbySubCdGnd = 0x3A, kFteStKirbySubCdAir = 0x51,
        kFteStKirbySubSlideHit = 0x1A,
        kFteStPikachuQacEnd = 0x118,
        kFteStBowserFortressGnd = 0x117, kFteStBowserFortressAir = 0x118,
        kFteStBowserKlawStart = 0x11C, kFteStBowserKlawGrab = 0x11E, kFteStBowserKlawThrow = 0x121,
        kFteStBowserSubAirHop = 0x1B,
        kFteStWarioShoulderBash = 0x12C, kFteStWarioShoulderJc = 0x126, kFteStWarioManSquatCancel = 0x123,
        kFteStWarioSubDairBounce = 0x1E5,
        kFteStDededeWaddleToss = 0x129, kFteStDededeSuperJumpRise = 0x12A, kFteStDededeSuperJumpCancel = 0x12E
    };

    struct FighterTechStatusEv { s16 status; s16 prev; s16 motionKind; };

    struct FighterTechEvent {
        bool fired;
        u8 grade; // 0=Red/Late, 1=Gold/Good, 2=Emerald/Perfect
        char title[kFtTechTextLen];
        char detail[kFtTechTextLen];
    };

    struct FighterTechEvalInput {
        s32 frame;
        int ftKind;
        s16 status, motionKind, hitlag, hitstun;
        u8 airborne, actionable, outOfPlay, hitDealt, hitSweetspot, guardDamage;
        u8 lCancel;       // > 0 on landing (LA-Basic[90])
        u8 isSopo;        // 1 if Popo started intentionally solo (gmKind 0x11)
        u8 jumpGroupOpen; // 1 if ground/air jump interrupt group is enabled
        u8 workBit;       // Primary bit (Mario LA-117, Kirby LA-119, Pikachu RA-28, Luigi LA-113, DJC RA-33)
        u8 workBit2;      // Secondary bit (Mario LA-113, Yoshi RA-17, Ike RA-34, Snake LA-61)
        s32 workInt;      // Primary int (AGT LA-81, Sheik LA-64, G&W LA-68, Luigi LA-91)
        s32 workInt2;     // Secondary int (Falcon LA-67, Mewtwo LA-98, Ike RA-13, Ness/Lucas LA-55)
        float workFloat;  // Ivysaur Solarbeam LA-Float[27] (0..26)
        float animFrame;  // 1-indexed motion frame (motionFrame + 1; 0.0f if unavailable)
        float selfDamageDelta; // Damage taken by self this frame (Yoshi DJ Armor Counter)
        float x, y, vx, vy, lr, stickX, stickY, hitDamage;
        u8 hasOpp;
        float oppX, oppY;
        u8 hasPartner;
        s16 partnerStatus;
        u8 partnerGrabbed;
        u8 partnerHurt;
        float partnerX, partnerY;
        u8 hasLedge;
        float ledgeX, ledgeY;
        u8 hasPkt;
        float pktX, pktY;
        u8 eventCount;
        FighterTechStatusEv events[kFtTechMaxEvents];
    };

    struct FighterTechEvalState {
        s16 lastFtKind, prevStatus;
        u8 phase, subPhase, flags, chainCount, auxCounter, prevWorkBit2;
        s8 dirSign;
        s32 startFrame, auxFrame;
        float prevWorkFloat, peakVx;
    };

    // Bitmasks over ftKind 0x00..0x31: 45/45 playable P+ 3.2.1b fighters (46 ftKinds incl. Nana 0x10).
    // Non-playable slots (0x1C, 0x24, 0x28, 0x2A, 0x2B) remain strictly false.
    enum {
        kFtUniqueMaskLo = (1u << kFtEvalMario) | (1u << kFtEvalDonkeyKong) | (1u << kFtEvalLink)
                          | (1u << kFtEvalSamus) | (1u << kFtEvalYoshi) | (1u << kFtEvalKirby)
                          | (1u << kFtEvalFox) | (1u << kFtEvalPikachu) | (1u << kFtEvalLuigi)
                          | (1u << kFtEvalFalcon) | (1u << kFtEvalNess) | (1u << kFtEvalBowser)
                          | (1u << kFtEvalPeach) | (1u << kFtEvalZelda) | (1u << kFtEvalSheik)
                          | (1u << kFtEvalPopo) | (1u << kFtEvalNana) | (1u << kFtEvalMarth)
                          | (1u << kFtEvalGameWatch) | (1u << kFtEvalFalco) | (1u << kFtEvalGanondorf)
                          | (1u << kFtEvalWario) | (1u << kFtEvalMetaKnight) | (1u << kFtEvalPit)
                          | (1u << kFtEvalZss) | (1u << kFtEvalOlimar) | (1u << kFtEvalLucas)
                          | (1u << kFtEvalDiddy) | (1u << kFtEvalCharizard) | (1u << kFtEvalSquirtle)
                          | (1u << kFtEvalIvysaur),
        kFtUniqueMaskHi = (1u << (kFtEvalDedede - 32)) | (1u << (kFtEvalLucario - 32))
                          | (1u << (kFtEvalIke - 32)) | (1u << (kFtEvalRob - 32))
                          | (1u << (kFtEvalJigglypuff - 32)) | (1u << (kFtEvalMewtwo - 32))
                          | (1u << (kFtEvalRoy - 32)) | (1u << (kFtEvalToonLink - 32))
                          | (1u << (kFtEvalWolf - 32)) | (1u << (kFtEvalKnuckles - 32))
                          | (1u << (kFtEvalSnake - 32)) | (1u << (kFtEvalSonic - 32))
                          | (1u << (kFtEvalGigaBowser - 32)) | (1u << (kFtEvalWarioMan - 32))
    };

#ifdef __MWERKS__
#define TM_FTE_FN static
#else
#define TM_FTE_FN inline
#endif

    // Returns true for all 45 playable P+ 3.2.1b fighters (+ Nana 0x10),
    // and false for non-playable/invalid IDs.
    TM_FTE_FN bool fighterHasUniqueTech(int ftKind)
    {
        if (ftKind < 0 || ftKind > 0x31) return false;
        return (ftKind < 32) ? ((static_cast<u32>(kFtUniqueMaskLo) & (1u << ftKind)) != 0u)
                             : ((static_cast<u32>(kFtUniqueMaskHi) & (1u << (ftKind - 32))) != 0u);
    }

    // Tiny inline predicates (defined before dont_inline so MWCC avoids call overhead).
    static inline u8 fteGrade3(int f, int perfMax, int goodMax)
    {
        return f <= perfMax ? static_cast<u8>(kFtTechGradeEmerald)
                            : (f <= goodMax ? static_cast<u8>(kFtTechGradeGold) : static_cast<u8>(kFtTechGradeRed));
    }
    static inline bool fteIsJump(s16 s)
    {
        return static_cast<u32>(static_cast<int>(s) - static_cast<int>(game::kStatusJumpSquat)) <= 2u;
    }
    static inline bool fteIsRoll(s16 s)
    {
        return static_cast<u32>(static_cast<int>(s) - static_cast<int>(game::kStatusEscapeF)) <= 1u;
    }
    static inline bool fteIsAerialSub(s16 mk) { return mk >= kFtTechMotAirN && mk <= kFtTechMotAirLw; }
    static inline bool fteIsGrabStatus(s16 s)
    {
        return s == game::kStatusCatchPull || s == game::kStatusCatchDashPull
               || s == game::kStatusCatchWait || s == game::kStatusThrow;
    }
    static inline bool fteIsIdleMovement(s16 s)
    {
        return (s >= game::kStatusWait && s <= game::kStatusTurnRunBrake)
               || (s >= game::kStatusSquat && s <= game::kStatusLandingLight)
               || s == game::kStatusFall || s == game::kStatusFallAerial;
    }

    // Compact string table for all 45-fighter tech titles & details (compressed in kDescComp on Wii).
    enum FteStrId {
        kFsSpace = 0, kFsMulX, kFsPctCarry, kFsPctSpeed, kFs0fLand, kFs20fLag, kFs24fLag, kFs28fLag,
        kFs4fLag, kFs4fLand, kFs9Hammer, kFsActive, kFsAerial, kFsAirBrake, kFsAirHop, kFsAsc,
        kFsBRev, kFsBananaAgt, kFsBelay, kFsBombAgt, kFsBoostAerial, kFsBucket, kFsCancel, kFsClean,
        kFsClimb, kFsCounter, kFsCrisp, kFsCritical, kFsCutterDash, kFsCypher, kFsCypherCancel, kFsDairBounce,
        kFsDivekick, kFsDjArmor, kFsDjcAerial, kFsDroppedThrow, kFsDunk, kFsEarlyNoRev, kFsEdgeCancel, kFsEggLedgeCancel,
        kFsExPkFire,
        kFsF, kFsFailed, kFsFair, kFsFalconKick, kFsFarore, kFsFaroreCancel, kFsFastBounce, kFsFireDair, kFsFlameChoke,
        kFsFlipJump, kFsFloatAerial, kFsFloatCancel, kFsFootstool, kFsFortressHog, kFsFullCharge, kFsGentleman, kFsGiantPunch,
        kFsGlideCancel, kFsGlideToss, kFsGlideTurn, kFsGood, kFsGrab, kFsGyroAgt, kFsHandSlap, kFsHelpless,
        kFsHighAngle, kFsHit, kFsHitSp, kFsHoming, kFsHoverCancel, kFsHydroplane, kFsIasa, kFsIcDesync,
        kFsIcHandoff, kFsInner, kFsInstant, kFsJc, kFsJcShine, kFsJudge, kFsJudge1, kFsJudge9,
        kFsKoopaKlaw, kFsLCanceled, kFsLandLag, kFsLate, kFsLateEc, kFsLateReversal, kFsLedgeHop, kFsLedgeSnap,
        kFsLightningKick, kFsLinked, kFsLowAngle, kFsMarthTipper, kFsMeteor, kFsMid, kFsMisfire, kFsMissile,
        kFsMissedFc, kFsMissedHc, kFsMissedLc, kFsMultishineX, kFsNeedleCancel, kFsOffAngle, kFsOptimal, kFsOutOfRange,
        kFsPartial, kFsPerfect, kFsPkt2, kFsPlasmaWhip, kFsPluckCancel, kFsPluckNil, kFsPopgun, kFsPsiMagnet,
        kFsQac, kFsQdCritical, kFsQdHit, kFsQdWalljump, kFsQuickDrawJc, kFsRaptorBoost, kFsRascal, kFsRefreshed, kFsRest,
        kFsRoySweetspot, kFsSelfHit, kFsShellshift, kFsShort, kFsShoulderBash, kFsSing, kFsSlash, kFsSlideKick,
        kFsSlingjump, kFsSolarbeam, kFsSolo, kFsSour, kFsSourKnee, kFsSourspot, kFsSpinDash, kFsSpinDashJc,
        kFsSpinJump, kFsSpinshot, kFsSquatCancel, kFsStaleFall, kFsStickyC4, kFsStored, kFsStuck, kFsSuperJump,
        kFsSwd, kFsSwdPerf, kFsSweetAngle, kFsSweetKnee, kFsSweetspot, kFsTanked, kFsTeleAerial, kFsTeleport,
        kFsTether, kFsTight, kFsTipper, kFsTooEarly, kFsTransformIasa, kFsTriggered, kFsTurnaround, kFsTurnipAgt,
        kFsTurnipPull, kFsUpBAerial, kFsUpBSweet, kFsUpBWallJump, kFsUpSmash, kFsValid, kFsVineWhip, kFsWaddleDash,
        kFsWallBonk, kFsWallClimb, kFsWeak, kFsWhiff, kFsWhistleIasa, kFsWithdrawJc, kFsWizardsFoot, kFsWrongWay,
        kFsZair
    };

#ifndef TM_MODULE_EXTRA
    static const char kFteStr[] =
        " \0 x\0% Carry\0% Speed\0" "0f Land\0" "20f Lag\0" "24f Lag\0" "28f Lag\0"
        "4f Lag\0" "4f Land\0" "9 Hammer\0Active\0Aerial\0Air Brake\0Air Hop\0ASC\0"
        "B-Rev\0Banana AGT\0Belay\0Bomb AGT\0Boost Aerial\0Bucket\0Cancel\0Clean\0"
        "Climb\0Counter\0Crisp\0Critical\0Cutter Dash\0Cypher\0Cypher Cancel\0Dair Bounce\0"
        "Divekick\0DJ Armor\0DJC Aerial\0Dropped Throw\0Dunk\0Early No Rev\0Edge Cancel\0Egg Ledge-Cancel\0"
        "EX PK Fire\0"
        "f\0Failed\0Fair\0Falcon Kick\0Farore\0Farore Cancel\0Fast Bounce\0Fire Dair\0Flame Choke\0"
        "Flip Jump\0Float Aerial\0Float Cancel\0Footstool\0Fortress Hog\0Full Charge\0Gentleman\0Giant Punch\0"
        "Glide Cancel\0Glide Toss\0Glide Turn\0Good\0Grab\0Gyro AGT\0Hand Slap\0Helpless\0"
        "High Angle\0Hit\0Hit \0Homing\0Hover Cancel\0Hydroplane\0IASA\0IC Desync\0"
        "IC Handoff\0Inner\0Instant\0JC\0JC Shine\0Judge\0Judge 1\0Judge 9\0"
        "Koopa Klaw\0L-Canceled\0Land Lag\0Late\0Late EC\0Late Reversal\0Ledge Hop\0Ledge Snap\0"
        "Lightning Kick\0Linked\0Low Angle\0Marth Tipper\0Meteor\0Mid\0Misfire\0Missile\0"
        "Missed FC\0Missed HC\0Missed LC\0Multishine x\0Needle Cancel\0Off-Angle\0Optimal\0Out of Range\0"
        "Partial\0Perfect\0PKT2\0Plasma Whip\0Pluck Cancel\0Pluck NIL\0Popgun\0PSI Magnet\0"
        "QAC\0QD Critical\0QD Hit\0QD Walljump\0Quick Draw JC\0Raptor Boost\0RASCAL\0Refreshed\0Rest\0"
        "Roy Sweetspot\0Self Hit\0Shellshift\0Short\0Shoulder Bash\0Sing\0Slash\0Slide Kick\0"
        "Slingjump\0Solarbeam\0Solo\0Sour\0Sour Knee\0Sourspot\0Spin Dash\0Spin Dash JC\0"
        "Spin Jump\0Spinshot\0Squat Cancel\0Stale Fall\0Sticky C4\0Stored\0Stuck\0Super Jump\0"
        "SWD\0f41-42 Perfect\0Sweet Angle\0Sweet Knee\0Sweetspot\0Tanked\0Tele-Aerial\0Teleport\0"
        "Tether\0Tight\0Tipper\0Too Early\0Transform IASA\0Triggered\0Turnaround\0Turnip AGT\0"
        "Turnip Pull\0Up-B Aerial\0Up-B Sweet\0Up-B Wall Jump\0Up-Smash\0Valid\0Vine Whip\0Waddle Dash\0"
        "Wall Bonk\0Wall Climb\0Weak\0Whiff\0Whistle IASA\0Withdraw JC\0Wizard's Foot\0Wrong Way\0"
        "Zair";
#endif

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    TM_FTE_FN const char* fteStr(u8 idx)
    {
#ifdef TM_MODULE_EXTRA
        return extraString(kExtraStrFighterTech, idx);
#else
        const char* p = kFteStr;
        for (u8 n = idx; n > 0u; n--)
        {
            while (*p++ != '\0') {}
        }
        return p;
#endif
    }

    TM_FTE_FN void fighterTechEvalReset(FighterTechEvalState& st)
    {
        memset(&st, 0, sizeof(st));
        st.lastFtKind = -1;
        st.prevStatus = -1;
        st.startFrame = kFtTechNoFrame;
        st.auxFrame = kFtTechNoFrame;
    }

    TM_FTE_FN int fteCopy(char* dst, int pos, int cap, const char* src)
    {
        int i = 0;
        while (src[i] != '\0' && pos < cap - 1) dst[pos++] = src[i++];
        dst[pos] = '\0';
        return pos;
    }

    TM_FTE_FN int fteAppendInt(char* dst, int pos, int cap, int v)
    {
        if (v < 0 && pos < cap - 1) { dst[pos++] = '-'; v = -v; }
        char tmp[12];
        int n = 0;
        do { tmp[n++] = static_cast<char>('0' + (v % 10)); v /= 10; } while (v > 0 && n < 10);
        while (n > 0 && pos < cap - 1) dst[pos++] = tmp[--n];
        dst[pos] = '\0';
        return pos;
    }

    TM_FTE_FN void fteEmit(FighterTechEvent& ev, u8 grade, const char* title, const char* detail)
    {
        ev.fired = true;
        ev.grade = grade;
        fteCopy(ev.title, 0, kFtTechTextLen, title);
        fteCopy(ev.detail, 0, kFtTechTextLen, detail);
    }

    TM_FTE_FN void fteEmitI(FighterTechEvent& ev, u8 grade, u8 titleIdx, u8 detailIdx)
    {
        fteEmit(ev, grade, fteStr(titleIdx), fteStr(detailIdx));
    }

    TM_FTE_FN void fteEmitGreen(FighterTechEvent& ev, u8 titleIdx, u8 detailIdx)
    {
        fteEmitI(ev, kFtTechGradeEmerald, titleIdx, detailIdx);
    }

    TM_FTE_FN void fteEmitRed(FighterTechEvent& ev, u8 titleIdx, u8 detailIdx)
    {
        fteEmitI(ev, kFtTechGradeRed, titleIdx, detailIdx);
    }

    TM_FTE_FN void fteEmitBoolI(FighterTechEvent& ev, bool ok, u8 titleIdx, u8 okDet, u8 failDet,
                                u8 failGrade = kFtTechGradeGold)
    {
        fteEmitI(ev, ok ? static_cast<u8>(kFtTechGradeEmerald) : failGrade, titleIdx, ok ? okDet : failDet);
    }

    TM_FTE_FN int fteFrames(s32 now, s32 start)
    {
        int d = static_cast<int>(now - start);
        return d > 1 ? d : 1;
    }

    TM_FTE_FN int fteSpeedPct(float avx, float denom, int hi)
    {
        return math::clampi(static_cast<int>((avx * 100.0f) / denom + 0.5f), 0, hi);
    }

    TM_FTE_FN void fteEmitFrame(FighterTechEvent& ev, u8 grade, const char* title, int f, u8 suffixIdx)
    {
        ev.fired = true;
        ev.grade = grade;
        fteCopy(ev.title, 0, kFtTechTextLen, title);
        int p = fteCopy(ev.detail, 0, kFtTechTextLen, fteStr(kFsF));
        p = fteAppendInt(ev.detail, p, kFtTechTextLen, f);
        const char* suffix = fteStr(suffixIdx);
        if (suffix[0] != '\0') { p = fteCopy(ev.detail, p, kFtTechTextLen, fteStr(kFsSpace)); fteCopy(ev.detail, p, kFtTechTextLen, suffix); }
    }

    TM_FTE_FN void fteEmitFrameI(FighterTechEvent& ev, u8 grade, u8 titleIdx, int f, u8 suffixIdx)
    {
        fteEmitFrame(ev, grade, fteStr(titleIdx), f, suffixIdx);
    }

    TM_FTE_FN void fteEmitGraded(FighterTechEvent& ev, const char* title, int f, int perfMax, int goodMax,
                                 u8 perfIdx = kFsPerfect)
    {
        const u8 g = fteGrade3(f, perfMax, goodMax);
        fteEmitFrame(ev, g, title, f, g == kFtTechGradeEmerald ? perfIdx : (g == kFtTechGradeGold ? static_cast<u8>(kFsGood) : static_cast<u8>(kFsLate)));
    }

    TM_FTE_FN void fteEmitGradedI(FighterTechEvent& ev, u8 titleIdx, int f, int perfMax, int goodMax,
                                  u8 perfIdx = kFsPerfect)
    {
        fteEmitGraded(ev, fteStr(titleIdx), f, perfMax, goodMax, perfIdx);
    }

    TM_FTE_FN void fteEmitPctI(FighterTechEvent& ev, u8 grade, u8 titleIdx, int pct, u8 suffixIdx)
    {
        char d[kFtTechTextLen];
        int p = fteAppendInt(d, 0, kFtTechTextLen, pct);
        fteCopy(d, p, kFtTechTextLen, fteStr(suffixIdx));
        fteEmit(ev, grade, fteStr(titleIdx), d);
    }

    TM_FTE_FN bool fteHasEv(const FighterTechEvalInput& in, s16 status)
    {
        const u8 n = in.eventCount < kFtTechMaxEvents ? in.eventCount : static_cast<u8>(kFtTechMaxEvents);
        for (u8 i = 0; i < n; i++) { if (in.events[i].status == status) return true; }
        return false;
    }

    TM_FTE_FN bool fteAt(const FighterTechEvalInput& in, s16 status)
    {
        return in.status == status || fteHasEv(in, status);
    }

    TM_FTE_FN bool fteIsLanding(const FighterTechEvalInput& in)
    {
        return in.status == game::kStatusLanding || in.status == game::kStatusLandingLight
               || fteHasEv(in, game::kStatusLanding);
    }

    TM_FTE_FN bool fteIsJumpOrEv(const FighterTechEvalInput& in)
    {
        return fteIsJump(in.status) || fteHasEv(in, game::kStatusJumpSquat)
               || fteHasEv(in, game::kStatusJump) || fteHasEv(in, game::kStatusJumpAerial);
    }

    TM_FTE_FN bool fteIsEdgeCancelFall(const FighterTechEvalInput& in)
    {
        return in.airborne != 0 && fteAt(in, game::kStatusFall);
    }

    TM_FTE_FN void fteFinishEdgeCancel(FighterTechEvent& ev, const FighterTechEvalInput& in, u8& slot, u8 titleIdx)
    {
        if (fteIsEdgeCancelFall(in))
        {
            fteEmitGreen(ev, titleIdx, kFsEdgeCancel);
        }
        slot = 0;
    }

    TM_FTE_FN bool fteIsItemThrowNow(const FighterTechEvalInput& in)
    {
        return fteAt(in, game::kStatusItemThrow);
    }

    TM_FTE_FN bool fteNessFireSpawned(const FighterTechEvalInput& in, float prevWf)
    {
        const bool fin = ((in.workFloat - in.workFloat) == 0.0f) && ((prevWf - prevWf) == 0.0f);
        if (fin && in.workFloat != prevWf) return true;
        return prevWf == 0.0f && in.workFloat == 0.0f && in.animFrame >= 21.0f;
    }

    // Per-move unstaled/stale-tolerant sweetspot damage midpoint for Marth & Roy true
    // tipper/hilt moves only (excludes Jab, Nair, Dancing Blade, DED, Shield Breaker,
    // Counter, and Roy U-Smash 0x5D which has no hilt/tipper split).
    TM_FTE_FN bool fteSwordSweetspotThreshold(bool isMarth, s16 status, s16 mk, float& outMinDmg)
    {
        struct SwordSweetRow { u16 status; u16 mk; u8 marthD10; u8 royD10; };
        static const SwordSweetRow kRows[17] = {
            {game::kStatusAttackDash, 0x004Eu, 114u, 115u},
            {game::kStatusAttackS3,   0x004Fu, 108u, 115u},
            {game::kStatusAttackS3,   0x0050u, 108u, 105u},
            {game::kStatusAttackS3,   0x0053u, 108u,  95u},
            {game::kStatusAttackHi3,  0x0054u, 106u, 102u},
            {game::kStatusAttackLw3,  0x0055u,  94u, 108u},
            {game::kStatusAttackS4,   0x0057u, 160u, 155u},
            {game::kStatusAttackS4,   0x0058u, 160u, 155u},
            {game::kStatusAttackS4,   0x005Au, 160u, 155u},
            {game::kStatusAttackHi4,  0x005Du, 162u,   0u},
            {game::kStatusAttackLw4,  0x0060u, 130u, 125u},
            {game::kStatusAttackAir,  kFtTechMotAirF,  110u, 102u},
            {game::kStatusAttackAir,  kFtTechMotAirB,  110u, 130u},
            {game::kStatusAttackAir,  kFtTechMotAirHi, 110u,  98u},
            {game::kStatusAttackAir,  kFtTechMotAirLw, 110u, 140u},
            {game::kStatusSpecialHi,  0x01E8u, 112u,   0u},
            {game::kStatusSpecialHi,  0x01E9u, 112u,   0u}
        };
        for (int i = 0; i < 17; i++) {
            if (static_cast<s16>(kRows[i].status) == status && static_cast<s16>(kRows[i].mk) == mk) {
                const u8 d10 = isMarth ? kRows[i].marthD10 : kRows[i].royD10;
                if (d10 == 0u) return false;
                outMinDmg = static_cast<float>(d10) * 0.1f;
                return true;
            }
        }
        return false;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // 1. Spacies (Fox 0x06, Falco 0x13, Wolf 0x2C): hitlag-safe JC Shine & Multishine xN.
    TM_FTE_FN void fteEvalSpacie(FighterTechEvalState& st, const FighterTechEvalInput& in, FighterTechEvent& ev)
    {
        const bool isFalco = (in.ftKind == kFtEvalFalco);
        const bool inShine = (in.status == game::kStatusSpecialLw)
                             || (!isFalco && (in.status == kFteStSpacieShineLoop || in.status == kFteStSpacieShineHit))
                             || (isFalco && st.phase != 0 && in.status == kFteStFalcoShineHit);
        if (inShine) {
            const bool windowOpen = (in.jumpGroupOpen != 0)
                                    || (!isFalco && in.status == kFteStSpacieShineLoop);
            if (st.phase == 0) {
                st.phase = 1;
                st.subPhase = windowOpen ? 1 : 0;
                st.startFrame = in.frame;
                st.auxCounter = 0;
                return;
            }
            if (st.subPhase == 0) {
                if (windowOpen) {
                    st.subPhase = 1;
                    st.auxCounter = 0;
                } else if (in.hitlag <= 0) {
                    const s32 step = (in.frame > st.startFrame) ? (in.frame - st.startFrame) : 1;
                    const int next = static_cast<int>(st.auxCounter) + static_cast<int>(step);
                    st.auxCounter = static_cast<u8>(next > 255 ? 255 : next);
                    if (st.auxCounter >= 3) {
                        st.subPhase = 1;
                        st.auxCounter = 0;
                    }
                }
            } else if (in.hitlag <= 0) {
                const s32 step = (in.frame > st.startFrame) ? (in.frame - st.startFrame) : 1;
                const int next = static_cast<int>(st.auxCounter) + static_cast<int>(step);
                st.auxCounter = static_cast<u8>(next > 255 ? 255 : next);
            }
            st.startFrame = in.frame;
            return;
        }
        if (st.phase != 0 && fteIsJumpOrEv(in)) {
            const int step = (in.hitlag <= 0 && in.frame > st.startFrame) ? static_cast<int>(in.frame - st.startFrame) : 1;
            const int jcF = (st.subPhase != 0) ? math::maxi(1, static_cast<int>(st.auxCounter) + step)
                                               : math::maxi(1, static_cast<int>(st.auxCounter) + step - 2);
            if (st.auxFrame != kFtTechNoFrame && (in.frame - st.auxFrame) <= 18) {
                if (st.chainCount < 99) st.chainCount++;
            } else {
                st.chainCount = 1;
            }
            st.auxFrame = in.frame;
            if (st.chainCount >= 2) {
                char t[kFtTechTextLen];
                int p = fteCopy(t, 0, kFtTechTextLen, fteStr(kFsMultishineX));
                fteAppendInt(t, p, kFtTechTextLen, st.chainCount);
                fteEmitGraded(ev, t, jcF, 1, 3);
            } else {
                fteEmitGradedI(ev, kFsJcShine, jcF, 1, 3);
            }
        }
        st.phase = 0;
        st.subPhase = 0;
        st.auxCounter = 0;
    }

    // 2. Float / Hover & Teleport (Peach 0x0C, Mewtwo 0x26, Ganondorf 0x14).
    TM_FTE_FN void fteEvalFloatHover(FighterTechEvalState& st, const FighterTechEvalInput& in, FighterTechEvent& ev)
    {
        const bool isPeach = (in.ftKind == kFtEvalPeach);
        const bool isMewtwo = (in.ftKind == kFtEvalMewtwo);
        const bool isGanon = (in.ftKind == kFtEvalGanondorf);

        if (isPeach) {
            // Turnip Pull Edge-Cancel (grounded 0x115 -> 0x0E Fall airborne).
            if (in.status == game::kStatusSpecialLw) {
                st.subPhase = (in.airborne == 0) ? 4u : 0u;
            } else if (st.subPhase == 4) {
                fteFinishEdgeCancel(ev, in, st.subPhase, kFsTurnipPull);
                if (ev.fired) return;
            }
            // Turnip AGT (EscapeAir -> ItemThrow airborne; 1-indexed to match kTechItemThrow).
            if (in.status == game::kStatusEscapeAir) {
                if (st.subPhase != 5) { st.subPhase = 5; st.auxFrame = in.frame; }
            } else if (st.subPhase == 5 || (fteIsItemThrowNow(in) && fteHasEv(in, game::kStatusEscapeAir))) {
                if (fteIsItemThrowNow(in)) {
                    const int af = (st.subPhase == 5) ? math::maxi(1, static_cast<int>(in.frame - st.auxFrame) + 1) : 1;
                    fteEmitGradedI(ev, kFsTurnipAgt, af, 1, 3);
                }
                st.subPhase = 0;
                if (ev.fired) return;
            }
        } else if (isMewtwo) {
            if (in.status == kFteStMewtwoTpEnd) {
                if (st.subPhase != 2) {
                    st.subPhase = 2;
                    st.auxFrame = in.frame;
                    st.flags &= ~3u;
                    if (in.motionKind == kFteStMewtwoSubTpAir) st.flags |= 2u;
                    if (in.motionKind == kFteStMewtwoSubTpStale || in.workInt2 > 1) {
                        st.flags |= 1u;
                        fteEmitRed(ev, kFsTeleport, kFsStaleFall);
                        return;
                    }
                } else if ((st.flags & 2u) == 0u && (in.frame - st.auxFrame) >= 27 && (st.flags & 1u) == 0u) {
                    st.flags |= 1u;
                    fteEmitRed(ev, kFsTeleport, kFs28fLag);
                }
                return;
            } else if (st.subPhase == 2) {
                const int lag = fteFrames(in.frame, st.auxFrame);
                const bool isAirTp = ((st.flags & 2u) != 0u);
                if ((st.flags & 1u) == 0u) {
                    if (isAirTp) {
                        if (in.status == game::kStatusAttackAir || in.status == game::kStatusJumpAerial
                            || in.status == game::kStatusEscapeAir || in.status == game::kStatusFall) {
                            fteEmitGradedI(ev, kFsTeleAerial, lag, 7, 10);
                        }
                    } else {
                        const bool ec = (in.status == game::kStatusFall || in.status == game::kStatusJumpAerial
                                         || in.status == game::kStatusAttackAir || in.airborne != 0);
                        if (ec && lag <= 10) fteEmitBoolI(ev, lag <= 4, kFsTeleport, kFsEdgeCancel, kFsLateEc);
                        else if (lag >= 20) fteEmitRed(ev, kFsTeleport, kFs28fLag);
                    }
                }
                st.subPhase = 0;
                st.flags &= ~3u;
                if (ev.fired) return;
            }
        } else {
            // Ganondorf: Wizard's Foot Edge-Cancel (grounded 0x115 / 0x11E -> 0x0E airborne).
            if (in.status == game::kStatusSpecialLw || in.status == kFteStGanonWizFootEnd) {
                st.subPhase = (in.airborne == 0) ? 6u : 0u;
            } else if (st.subPhase == 6) {
                fteFinishEdgeCancel(ev, in, st.subPhase, kFsWizardsFoot);
                if (ev.fired) return;
            }
            // Flame Choke grab connect.
            if ((in.status == kFteStGanonChokeGrab || in.status == kFteStGanonChokeAir)
                && st.prevStatus != in.status) {
                fteEmitGreen(ev, kFsFlameChoke, kFsHit);
                return;
            }
        }

        // Strict active status checks (never rely on sticky Peach LA-Bit[62] after dropping float).
        const bool inFloat = (isPeach && in.status == kFteStPeachFloat)
                             || (isMewtwo && in.status == kFteStMewtwoHover)
                             || (isGanon && in.status == game::kStatusSpecialN && in.airborne != 0);
        if (inFloat) { st.phase = static_cast<u8>((fteIsAerialSub(in.motionKind) || in.status == game::kStatusAttackAir) ? 2 : 1); return; }
        if (isGanon && st.phase == 1 && in.status == game::kStatusAttackAir) { st.phase = 2; return; }
        if (st.phase == 2) {
            if (fteIsLanding(in)) {
                fteEmitGreen(ev, isMewtwo ? kFsHoverCancel : (isGanon ? kFsFloatAerial : kFsFloatCancel), kFs4fLand);
                st.phase = 0;
            } else if (fteAt(in, game::kStatusLandingAttackAir)) {
                if (isGanon) {
                    fteEmitBoolI(ev, in.lCancel != 0, kFsFloatAerial, kFsLCanceled, kFsMissedLc, kFtTechGradeRed);
                } else {
                    fteEmitRed(ev, isMewtwo ? kFsHoverCancel : kFsFloatCancel, isMewtwo ? kFsMissedHc : kFsMissedFc);
                }
                st.phase = 0;
            } else if (in.status != game::kStatusAttackAir) {
                st.phase = 0;
            }
        } else if (in.airborne == 0) {
            st.phase = 0;
        }
    }

    // 3. DJC & PSI (Yoshi 0x04, Ness 0x0A, Lucas 0x1A).
    TM_FTE_FN void fteEvalDjcPsi(FighterTechEvalState& st, const FighterTechEvalInput& in, FighterTechEvent& ev)
    {
        const bool isYoshi = (in.ftKind == kFtEvalYoshi);
        const bool isNess = (in.ftKind == kFtEvalNess);
        const bool isLucas = (in.ftKind == kFtEvalLucas);

        if (isYoshi) {
            // Double-Jump Subtractive Armor Counter (P+ 3.2.1b Act 0x0C Armor State=4; no Melee shieldless parry).
            if (in.status == game::kStatusJumpAerial) {
                if (st.phase != 1) { st.phase = 1; st.startFrame = in.frame; st.flags &= ~2u; }
                if (in.selfDamageDelta > 0.0f && in.hitstun == 0 && (st.flags & 2u) == 0u) {
                    st.flags |= 2u;
                    fteEmitGreen(ev, kFsDjArmor, kFsTanked);
                    return;
                }
            } else if (st.phase == 1 && fteAt(in, game::kStatusAttackAir)) {
                if ((st.flags & 2u) != 0u) {
                    fteEmitGreen(ev, kFsDjArmor, kFsCounter);
                } else {
                    fteEmitGradedI(ev, kFsDjcAerial, fteFrames(in.frame, st.startFrame), 2, 5, kFsInstant);
                }
                st.phase = 0;
                st.flags &= ~2u;
                return;
            } else if (st.phase == 1) {
                st.phase = 0;
                st.flags &= ~2u;
            }

            // Egg Ledge-Cancel (0x114 spawns egg at f19; <19f deletes egg -> Red Too Early)
            // vs Yoshi Bomb Ledge-Cancel (0x11F <=18f Emerald). Latch RA-Bit[17] (workBit2)
            // while inside 0x114 since Brawl clears RA-Bits on status exit.
            if (in.status == game::kStatusSpecialHi || in.status == kFteStYoshiEggLand) {
                const u8 wantSub = static_cast<u8>(in.status == game::kStatusSpecialHi ? 2 : 4);
                if (st.subPhase != wantSub) { st.subPhase = wantSub; st.auxFrame = in.frame; st.flags &= ~8u; }
                if (wantSub == 2 && in.workBit2 != 0) { st.flags |= 8u; }
            } else if (st.subPhase == 2 || st.subPhase == 4) {
                const int cf = fteFrames(in.frame, st.auxFrame);
                const bool exitedAir = (in.status == game::kStatusFall || in.status == game::kStatusJumpAerial
                                        || in.status == game::kStatusAttackAir);
                if (exitedAir && cf <= 34) {
                    if (st.subPhase == 2) {
                        const bool spawned = ((st.flags & 8u) != 0u) || (in.workBit2 != 0) || (cf >= 19);
                        if (spawned) fteEmitFrameI(ev, cf <= 24 ? kFtTechGradeEmerald : kFtTechGradeGold, kFsEggLedgeCancel, cf, kFsCancel);
                        else fteEmitRed(ev, kFsEggLedgeCancel, kFsTooEarly);
                    } else {
                        fteEmitFrameI(ev, cf <= 18 ? kFtTechGradeEmerald : kFtTechGradeGold, kFsEggLedgeCancel, cf, kFsCancel);
                    }
                }
                st.subPhase = 0;
                st.flags &= ~8u;
            }
            return;
        }

        // Ness & Lucas DJC Aerial.
        if (in.status == game::kStatusJumpAerial) {
            if (st.phase != 1) { st.phase = 1; st.startFrame = in.frame; }
        } else if (st.phase == 1 && fteAt(in, game::kStatusAttackAir)) {
            fteEmitGradedI(ev, kFsDjcAerial, fteFrames(in.frame, st.startFrame), 2, 5, kFsInstant);
            st.phase = 0;
            return;
        } else if (st.phase == 1) {
            st.phase = 0;
        }

        // Lucas Rope Snake Tether (0x83 Failed / 0x7A Ledge Hop) vs Ness EX PK Fire (Act 0x113 Sub 0x1D7 -> 0x19).
        if (isLucas) {
            if (in.status == game::kStatusAirLassoFailure && st.prevStatus != game::kStatusAirLassoFailure) {
                fteEmitRed(ev, kFsTether, kFsFailed);
                return;
            }
            if (in.status == game::kStatusCliffJump2 && st.prevStatus != game::kStatusCliffJump2) {
                fteEmitI(ev, kFtTechGradeGold, kFsTether, kFsLedgeHop);
                return;
            }
        } else {
            if (in.status == game::kStatusSpecialS && in.airborne != 0) {
                if (st.subPhase != 5) {
                    st.subPhase = 5;
                    st.prevWorkFloat = in.workFloat;
                    st.flags &= ~8u;
                    st.auxCounter = 1u;
                } else {
                    if (st.auxCounter < 255u) st.auxCounter++;
                    if ((st.flags & 8u) == 0u && fteNessFireSpawned(in, st.prevWorkFloat)) {
                        st.flags |= 8u;
                        st.auxFrame = in.frame;
                    }
                }
            } else if (st.subPhase == 5) {
                if (fteAt(in, game::kStatusLandingFallSpecial)) {
                    if ((st.flags & 8u) != 0u) {
                        const int lf = fteFrames(in.frame, st.auxFrame);
                        if (lf <= 5) fteEmitFrameI(ev, lf <= 2 ? kFtTechGradeGold : kFtTechGradeRed, kFsExPkFire, lf, kFsLate);
                    } else if (fteNessFireSpawned(in, st.prevWorkFloat)) {
                        fteEmitGreen(ev, kFsExPkFire, kFs0fLand);
                    } else if (st.auxCounter >= 11u) {
                        fteEmitRed(ev, kFsExPkFire, kFsTooEarly);
                    }
                }
                st.subPhase = 0;
                st.flags &= ~8u;
                st.auxCounter = 0u;
                if (ev.fired) return;
            }
        }

        // PSI Magnet B-Rev (Frame-5 LA-Basic[55] window) & Magnet JC (anchored strictly on Hold status).
        const s16 holdSt = isNess ? static_cast<s16>(kFteStNessMagHold) : static_cast<s16>(kFteStLucasMagHold);
        const bool inMagStart = (in.status == game::kStatusSpecialLw);
        const bool inMagHold = (in.status >= holdSt && in.status <= holdSt + 2);
        if (inMagStart || inMagHold) {
            if (st.subPhase != 3 && st.subPhase != 4) {
                st.subPhase = 3;
                st.auxFrame = in.frame;
                st.dirSign = static_cast<s8>((in.lr < 0.0f) ? -1 : 1);
                st.flags &= ~1u;
            }
            if (inMagHold && st.subPhase == 3) {
                st.subPhase = 4;
                st.auxFrame = in.frame + (isNess ? 2 : 1); // Ness 0x11E+2f, Lucas 0x11F+1f JC open
            }
            if ((st.flags & 1u) == 0u && ((in.lr < 0.0f) ? -1 : 1) != st.dirSign) {
                st.flags |= 1u;
                const int tf = (st.subPhase == 3) ? math::maxi(1, static_cast<int>(in.frame - st.auxFrame) + 1) : 5;
                if (tf <= 5 || in.workInt2 > 0) fteEmitFrameI(ev, kFtTechGradeEmerald, kFsPsiMagnet, tf, kFsBRev);
                else fteEmitI(ev, kFtTechGradeGold, kFsPsiMagnet, kFsTurnaround);
                return;
            }
        } else if (st.subPhase == 3 || st.subPhase == 4) {
            if (fteIsJump(in.status)) {
                fteEmitGradedI(ev, kFsPsiMagnet, fteFrames(in.frame, st.auxFrame), 2, 4, kFsJc);
            }
            st.subPhase = 0;
            st.flags &= ~1u;
            if (ev.fired) return;
        }

        // PKT2 Launch Angle & Reach: wait past Frame 1 of 0x11C so post-launch vx/vy
        // are settled (Ness ~92u reach, Lucas ~72u reach).
        if (in.status == kFteStPsiPktRocket) {
            if (st.prevStatus != kFteStPsiPktRocket) {
                st.flags &= ~4u;
            } else if ((st.flags & 4u) == 0u) {
                const float vx = (in.hasPkt != 0) ? (in.x - in.pktX) : in.vx;
                const float vy = (in.hasPkt != 0) ? ((in.y + 7.0f) - in.pktY) : in.vy;
                const float vSq = vx * vx + vy * vy;
                if (vSq > 0.25f || in.animFrame >= 4.0f) {
                    st.flags |= 4u;
                    if (in.hasLedge != 0) {
                        const float lx = in.ledgeX - in.x;
                        const float ly = in.ledgeY - (in.y + 7.0f);
                        const float reach = isLucas ? 72.0f : 92.0f;
                        const float distSq = lx * lx + ly * ly;
                        const float dot = lx * vx + ly * vy;
                        const float signedCross = lx * vy - ly * vx;
                        const bool aligned = (dot > 0.0f) && (vSq > 0.001f)
                                             && (signedCross * signedCross <= distSq * vSq * 0.0625f);
                        const bool highAngle = (lx >= 0.0f ? signedCross : -signedCross) > 0.0f;
                        if (aligned && distSq <= reach * reach) fteEmitGreen(ev, kFsPkt2, kFsSweetspot);
                        else if (dot > 0.0f && distSq <= (reach + 14.0f) * (reach + 14.0f))
                            fteEmitI(ev, kFtTechGradeGold, kFsPkt2, highAngle ? kFsHighAngle : kFsOffAngle);
                        else fteEmitRed(ev, kFsPkt2, dot <= 0.0f ? kFsWrongWay : kFsShort);
                    } else {
                        fteEmitBoolI(ev, vy > 0.0f, kFsPkt2, kFsSweetAngle, kFsLowAngle);
                    }
                }
            }
        } else {
            st.flags &= ~4u;
        }
    }

    // 4. Squirtle (0x1E): Shellshift, Slingjump (reversed facing), Hydroplane (incl. JC U-Smash/Grab), Withdraw JC.
    TM_FTE_FN void fteEvalSquirtle(FighterTechEvalState& st, const FighterTechEvalInput& in, FighterTechEvent& ev)
    {
        if (in.status == game::kStatusSpecialS || in.status == kFteStSquirtleWithdraw) {
            if (st.subPhase != 2 || (in.status == kFteStSquirtleWithdraw && st.prevStatus != kFteStSquirtleWithdraw)) {
                st.subPhase = 2;
                st.auxFrame = in.frame;
            }
            return;
        } else if (st.subPhase == 2) {
            st.subPhase = 0;
            if (fteIsJump(in.status)) {
                fteEmitGradedI(ev, kFsWithdrawJc, fteFrames(in.frame, st.auxFrame), 2, 4);
                return;
            }
        }
        if (in.status == game::kStatusTurnRun) {
            if (st.phase != 1) { st.phase = 1; st.startFrame = in.frame; st.peakVx = math::absf(in.vx); }
            else if (math::absf(in.vx) > st.peakVx) st.peakVx = math::absf(in.vx);
            return;
        }
        if (st.phase == 1) {
            const int tf = fteFrames(in.frame, st.startFrame);
            const float avx = math::absf(in.vx);
            const s16 s = in.status;
            if (s == game::kStatusJumpSquat) {
                st.phase = 2;
                st.auxCounter = static_cast<u8>(math::clampi(tf, 1, 255));
                st.dirSign = static_cast<s8>((in.lr < 0.0f) ? -1 : 1);
                return;
            }
            const bool isHydro = (s >= game::kStatusAttackS3 && s <= game::kStatusAttackHi4)
                                 || (s >= game::kStatusCatch && s <= game::kStatusCatchTurn && ((s & 1) == 0));
            if (isHydro) {
                if (avx >= 1.15f) {
                    const int pct = fteSpeedPct(avx, 1.45f, 199);
                    fteEmitPctI(ev, pct >= 95 ? kFtTechGradeEmerald : kFtTechGradeGold, kFsHydroplane, pct, kFsPctSpeed);
                } else {
                    fteEmitGradedI(ev, kFsShellshift, tf, 2, 12);
                }
                st.phase = 0;
                return;
            }
            const bool isShift = (s == game::kStatusGuardOn) || (s == game::kStatusGuard)
                                 || (s == game::kStatusAttack) || (s == game::kStatusAttackDash);
            if (isShift) {
                fteEmitGradedI(ev, kFsShellshift, tf, 2, 12);
            }
            st.phase = 0;
        } else if (st.phase == 2) {
            const s16 s = in.status;
            if ((s >= game::kStatusAttackHi4Start && s <= game::kStatusAttackHi4) || s == game::kStatusCatch) {
                const int pct = fteSpeedPct(math::maxf(math::absf(in.vx), st.peakVx), 1.45f, 199);
                fteEmitPctI(ev, pct >= 95 ? kFtTechGradeEmerald : kFtTechGradeGold, kFsHydroplane, pct, kFsPctSpeed);
                st.phase = 0;
            } else if (s == game::kStatusJump || s == game::kStatusFall) {
                const bool revFacing = (in.vx * in.lr) < -0.1f;
                if (revFacing) {
                    const int pct = fteSpeedPct(math::absf(in.vx), 2.00f, 150);
                    const u8 g = pct >= 90 ? static_cast<u8>(kFtTechGradeEmerald)
                                           : (pct >= 75 ? static_cast<u8>(kFtTechGradeGold) : static_cast<u8>(kFtTechGradeRed));
                    fteEmitPctI(ev, g, kFsSlingjump, pct, kFsPctCarry);
                }
                st.phase = 0;
            } else if (s != game::kStatusJumpSquat) {
                st.phase = 0;
            }
        }
    }

    // 5. Samus (0x03): Super Wavedash (SWD f41-42), Missile Cancel, & Zair (Tipper/Inner/20f Lag).
    TM_FTE_FN void fteEvalSamus(FighterTechEvalState& st, const FighterTechEvalInput& in, FighterTechEvent& ev)
    {
        if (in.status == kFteStSamusBombGround || (st.phase == 1 && in.status == kFteStSamusBombAir)) {
            if (st.phase != 1) { st.phase = 1; st.startFrame = in.frame; st.dirSign = 0; st.flags &= ~7u; }
            const int bf = static_cast<int>(in.frame - st.startFrame) + 1;
            const s8 sx = static_cast<s8>((in.stickX >= 0.25f) ? 1 : (in.stickX <= -0.25f ? -1 : 0));
            if (bf >= 32 && bf <= 40 && sx != 0) st.dirSign = sx;
            else if (bf >= 41 && bf <= 42 && st.dirSign != 0 && sx == -st.dirSign) st.flags |= 1u;
            else if (bf >= 43 && bf <= 46 && st.dirSign != 0 && sx == -st.dirSign && (st.flags & 1u) == 0u) st.flags |= 2u;
            if ((st.flags & 4u) == 0u && math::absf(in.vx) >= 2.80f && bf >= 41) {
                st.flags |= 4u;
                fteEmitGreen(ev, kFsSwd, kFsSwdPerf);
            }
            return;
        } else if (st.phase == 1) {
            if ((st.flags & 4u) == 0u) {
                if (math::absf(in.vx) >= 2.80f) fteEmitGreen(ev, kFsSwd, kFsSwdPerf);
                else if ((st.flags & 2u) != 0u) fteEmitRed(ev, kFsSwd, kFsLateReversal);
                else if (st.dirSign != 0 && (st.flags & 1u) == 0u) fteEmitRed(ev, kFsSwd, kFsEarlyNoRev);
            }
            st.phase = 0;
            st.flags &= ~7u;
            if (ev.fired) return;
        }

        // Missile Cancel (aerial SpecialS -> Landing/LandingLight).
        if (in.status == game::kStatusSpecialS && in.airborne != 0) {
            st.phase = 2;
        } else if (st.phase == 2) {
            if (fteIsLanding(in)) {
                fteEmitGreen(ev, kFsMissile, kFsCancel);
            }
            st.phase = 0;
            if (ev.fired) return;
        }

        if (in.status == game::kStatusAirLasso || in.motionKind == kFteStSamusSubAirCatch) {
            if (st.subPhase != 1) { st.subPhase = 1; st.auxFrame = in.frame; st.flags &= ~8u; }
            if (in.hitDealt != 0 && (st.flags & 8u) == 0u) {
                st.flags |= 8u;
                const int zf = (in.animFrame > 0.0f) ? static_cast<int>(in.animFrame)
                                                     : (static_cast<int>(in.frame - st.auxFrame) + 1);
                bool tipper = (zf >= 15 && zf <= 19) || (in.hitSweetspot != 0) || (in.hitDamage >= 6.5f);
                if (in.hasOpp != 0 && in.hitDamage < 6.5f) {
                    const float dx = in.oppX - in.x, dy = in.oppY - in.y;
                    const float dSq = dx * dx + dy * dy;
                    tipper = (dSq >= 26.0f * 26.0f && dSq <= 38.0f * 38.0f);
                }
                fteEmitBoolI(ev, tipper, kFsZair, kFsTipper, kFsInner);
            }
        } else if (st.subPhase == 1) {
            if ((st.flags & 8u) == 0u && (in.status == game::kStatusLanding || in.status == game::kStatusLandingAttackAir)) {
                fteEmitRed(ev, kFsZair, kFs20fLag);
            }
            st.subPhase = 0;
            st.flags &= ~8u;
        }
    }

    // 6. Tether / Solarbeam / AGT / ZSS / ROB / Diddy / Link / Toon Link.
    TM_FTE_FN void fteEvalTetherAgt(FighterTechEvalState& st, const FighterTechEvalInput& in, FighterTechEvent& ev)
    {
        const bool isIvy = (in.ftKind == kFtEvalIvysaur);
        const bool isZss = (in.ftKind == kFtEvalZss);
        const bool isLink = (in.ftKind == kFtEvalLink);
        const bool isToonLink = (in.ftKind == kFtEvalToonLink);
        const bool isDiddy = (in.ftKind == kFtEvalDiddy);
        const bool isRob = (in.ftKind == kFtEvalRob);
        const bool isAgt = (isLink || isToonLink || isDiddy || isRob);
        const bool isTether = (isIvy || isZss || isLink || isToonLink);

        if (isIvy) {
            const bool isBeamSub = (in.motionKind == kFteStIvySubBeamG || in.motionKind == kFteStIvySubBeamA || in.motionKind == kFteStIvySubBeamA2);
            const bool beamTrig = (in.status == game::kStatusSpecialN)
                                  && (isBeamSub || (st.subPhase == 0 && st.prevWorkFloat >= 26.0f && in.workFloat < 26.0f));
            if (beamTrig || (st.subPhase == 1 && in.status == game::kStatusSpecialN)) {
                if (st.subPhase == 0) { st.subPhase = 1; st.auxFrame = in.frame; st.flags &= ~1u; }
                const int bf = static_cast<int>(in.frame - st.auxFrame) + 1;
                if (in.hitDealt != 0 && (st.flags & 1u) == 0u) {
                    st.flags |= 1u;
                    const bool sweet = (in.hitSweetspot != 0) || (bf >= 20 && bf <= 28) || (in.hitDamage >= 21.0f);
                    fteEmitBoolI(ev, sweet, kFsSolarbeam, kFsSweetspot, kFsSourspot);
                    st.prevWorkFloat = in.workFloat;
                    return;
                }
            } else if (st.subPhase == 1) {
                if ((st.flags & 1u) == 0u) fteEmitRed(ev, kFsSolarbeam, kFsWhiff);
                st.subPhase = 0;
                st.flags &= ~1u;
                st.prevWorkFloat = in.workFloat;
                if (ev.fired) return;
            }
            st.prevWorkFloat = in.workFloat;
            // Vine Whip Tipper (0x114: 15% tip vs 11% sour).
            if (in.status == game::kStatusSpecialHi && in.hitDealt != 0 && (st.flags & 4u) == 0u) {
                st.flags |= 4u;
                fteEmitBoolI(ev, (in.hitSweetspot != 0) || (in.hitDamage >= 12.5f), kFsVineWhip, kFsTipper, kFsSourspot);
                return;
            }
            if (in.status != game::kStatusSpecialHi) st.flags &= ~4u;
        } else if (isZss) {
            if (in.status == kFteStZssFootstool && st.prevStatus != kFteStZssFootstool) {
                fteEmitGreen(ev, kFsFlipJump, kFsFootstool);
                return;
            }
            if (in.status == kFteStZssDivekick && in.hitDealt != 0 && (st.flags & 4u) == 0u) {
                st.flags |= 4u;
                const bool sweet = (in.hitSweetspot != 0)
                                   || (in.animFrame > 0.0f ? (in.animFrame <= 45.0f) : (in.hitDamage >= 11.0f));
                fteEmitBoolI(ev, sweet, kFsDivekick, kFsSweetspot, kFsSourspot);
                return;
            }
            if (in.status != kFteStZssDivekick) st.flags &= ~4u;
            if (in.status == game::kStatusSpecialS && in.hitDealt != 0 && (st.flags & 8u) == 0u) {
                const bool tip = (in.hitSweetspot != 0)
                                 || (in.animFrame >= 30.0f) || (in.hitDamage >= 6.0f);
                if (tip) {
                    st.flags |= 8u;
                    fteEmitGreen(ev, kFsPlasmaWhip, kFsTipper);
                    return;
                }
            }
            if (in.status != game::kStatusSpecialS) st.flags &= ~8u;
        } else if (isRob) {
            if (in.status == game::kStatusSpecialS || in.status == kFteStRobBoostAir) {
                if (st.subPhase != 2) { st.subPhase = 2; st.auxFrame = in.frame; }
            } else if (st.subPhase == 2) {
                const int dt = static_cast<int>(in.frame - st.auxFrame);
                if (in.status == game::kStatusAttackAir && dt >= 4) {
                    fteEmitGradedI(ev, kFsBoostAerial, math::maxi(1, dt - 4), 2, 5);
                }
                st.subPhase = 0;
                if (ev.fired) return;
            }
        } else if (isDiddy) {
            if (in.status == kFteStDiddyPopgunAir) {
                if (st.subPhase != 3) { st.subPhase = 3; st.auxFrame = in.frame; }
            } else if (st.subPhase == 3) {
                const int dt = static_cast<int>(in.frame - st.auxFrame);
                if (in.status == game::kStatusEscapeAir && dt >= 8) {
                    fteEmitGradedI(ev, kFsPopgun, math::maxi(1, dt - 8), 2, 4, kFsCancel);
                }
                st.subPhase = 0;
                if (ev.fired) return;
            }
        } else if (isToonLink) {
            if (in.status == game::kStatusAttackAir && in.motionKind == kFtTechMotAirLw
                && in.hitDealt != 0 && (st.flags & 4u) == 0u) {
                st.flags |= 4u;
                const bool met = (in.hitSweetspot != 0)
                                 || (in.animFrame > 0.0f ? (in.animFrame <= 17.0f) : (in.hitDamage >= 12.5f));
                if (met) { fteEmitGreen(ev, kFsFireDair, kFsMeteor); return; }
            }
            if (in.status != game::kStatusAttackAir) st.flags &= ~4u;
        }

        if (isAgt) {
            if (in.airborne == 0) st.chainCount = 0;
            if (in.status == game::kStatusEscapeAir) {
                if (st.phase != 1) { st.phase = 1; st.startFrame = in.frame; }
            } else if (fteIsRoll(in.status)) {
                if (st.phase != 3) { st.phase = 3; st.startFrame = in.frame; }
            } else if (fteIsItemThrowNow(in)) {
                u8 mode = st.phase;
                if (mode == 0) {
                    if (fteHasEv(in, game::kStatusEscapeAir)) mode = 2;
                    else if (fteHasEv(in, game::kStatusEscapeF) || fteHasEv(in, game::kStatusEscapeB)) mode = 4;
                }
                if (mode != 0) {
                    const int af = (mode == 1 || mode == 3)
                                       ? math::maxi(1, static_cast<int>(in.frame - st.startFrame) + 1)
                                       : 1;
                    if (mode >= 3) {
                        fteEmitGradedI(ev, kFsGlideToss, af, 2, 5);
                    } else {
                        const int ch = (in.workInt > 0) ? static_cast<int>(in.workInt) : static_cast<int>(++st.chainCount);
                        const u8 baseIdx = isDiddy ? static_cast<u8>(kFsBananaAgt)
                                                   : (isRob ? static_cast<u8>(kFsGyroAgt) : static_cast<u8>(kFsBombAgt));
                        char title[kFtTechTextLen];
                        int p = fteCopy(title, 0, kFtTechTextLen, fteStr(baseIdx));
                        if (ch >= 2) { p = fteCopy(title, p, kFtTechTextLen, fteStr(kFsMulX)); fteAppendInt(title, p, kFtTechTextLen, ch); }
                        fteEmitGraded(ev, title, af, 1, 3);
                    }
                    st.phase = 0;
                    return;
                }
                st.phase = 0;
            } else if (st.phase == 1 || st.phase == 3) {
                st.phase = 0;
            }
        }

        if (isTether) {
            if ((isLink || isToonLink) && in.status == game::kStatusAirLasso && in.hitDealt != 0 && (st.flags & 2u) == 0u) {
                st.flags |= 2u;
                const bool retractTip = isLink && (in.hitDamage >= 7.5f || in.hitSweetspot != 0);
                fteEmitGreen(ev, kFsZair, retractTip ? kFsTipper : kFsHit);
                return;
            }
            if (in.status != game::kStatusAirLasso) st.flags &= ~2u;
            if (in.status == game::kStatusAirLassoFailure && st.prevStatus != game::kStatusAirLassoFailure) {
                fteEmitRed(ev, kFsTether, kFsFailed);
                return;
            }
            // Occupied-edge Tether Hop (0x7A CliffJump2 via Tethers.asm; no PM 3.02 tether-cancel).
            if (in.status == game::kStatusCliffJump2 && st.prevStatus != game::kStatusCliffJump2) {
                fteEmitI(ev, kFtTechGradeGold, kFsTether, kFsLedgeHop);
            }
        }
    }

    // 7. Lucario (0x21), Ike (0x22), Sonic (0x2F), Glide Cast (0x16/0x17/0x1D/0x2D).
    TM_FTE_FN void fteEvalCancelMobility(FighterTechEvalState& st, const FighterTechEvalInput& in, FighterTechEvent& ev)
    {
        const s16 s = in.status;
        if (in.ftKind == kFtEvalLucario) {
            if (s == kFteStLucarioCharge || s == kFteStLucarioChargeMax) {
                if (st.phase != 1) { st.phase = 1; st.startFrame = in.frame; }
            } else if (st.phase == 1) {
                if (fteIsRoll(s) || fteAt(in, kFteStLucarioAscCancel)) {
                    fteEmitGradedI(ev, kFsAsc, fteFrames(in.frame, st.startFrame), 1, 3);
                }
                st.phase = 0;
            }
            return;
        }
        if (in.ftKind == kFtEvalIke) {
            // Anchor strictly on 0x11B Quick Draw Dash (f2 ground jump open, f1 when Full Charge RA-Bit[34]).
            if (s == kFteStIkeQdDash) {
                if (st.phase != 1) {
                    st.phase = 1;
                    st.startFrame = in.frame + ((in.workBit2 != 0 || in.jumpGroupOpen != 0) ? 0 : 1);
                }
                return;
            } else if (st.phase == 1) {
                if (fteAt(in, game::kStatusWallJump)) {
                    fteEmitGreen(ev, kFsQdWalljump, kFsPerfect);
                } else if (fteIsJump(s) || fteHasEv(in, game::kStatusJumpSquat)) {
                    fteEmitGradedI(ev, kFsQuickDrawJc, fteFrames(in.frame, st.startFrame), 2, 4);
                }
                st.phase = 0;
                if (ev.fired) return;
            }
            if (s == kFteStIkeQdEnd) {
                if (in.motionKind == kFteStIkeSubQdCrit && (st.flags & 1u) == 0u) {
                    st.flags |= 1u;
                    fteEmitGreen(ev, kFsQdCritical, kFsCritical);
                } else if ((in.motionKind == kFteStIkeSubQdHit || in.workInt2 == kFteStIkeSubQdHit) && (st.flags & 2u) == 0u) {
                    st.flags |= 2u;
                    fteEmitGreen(ev, kFsQdHit, kFsHit);
                }
            } else {
                st.flags &= ~3u;
            }
            return;
        }
        if (in.ftKind == kFtEvalSonic) {
            // RASCAL (FitSonic.pac + FT_SONIC.REL +0xF144): aerial 0x124 -> 0x11E (Sub 0x1D9, != 0x1E4) -> 0x0C.
            if (st.flags != 0u && fteAt(in, game::kStatusJumpAerial)
                && ((st.flags & 2u) != 0u || fteHasEv(in, kFteStSonicSpinRoll))) {
                const bool hit = ((st.flags & 4u) != 0u || in.hitDealt != 0 || in.hitlag > 0);
                const int rf = (in.hitlag > 0 || (st.flags & 2u) == 0u) ? 1 : fteFrames(in.frame, st.auxFrame);
                if (hit) {
                    if (rf <= 12) fteEmitGradedI(ev, kFsRascal, rf, 2, 4);
                } else if (rf <= 6) {
                    fteEmitFrameI(ev, rf <= 2 ? kFtTechGradeEmerald : kFtTechGradeGold, kFsRascal, rf, kFsJc);
                }
                st.flags = 0u;
                st.phase = 0;
                st.subPhase = 0;
                return;
            }
            if (in.airborne != 0 && s == kFteStSonicSpinHold) {
                st.flags = 1u;
            } else if (in.airborne != 0 && s == kFteStSonicSpinRoll && in.motionKind != 0x1E4) {
                if ((st.flags & 2u) == 0u
                    && ((st.flags & 1u) != 0u || st.prevStatus == kFteStSonicSpinHold || fteHasEv(in, kFteStSonicSpinHold))) {
                    st.flags = 2u;
                    st.auxFrame = in.frame;
                }
                if ((st.flags & 6u) == 2u && (in.hitDealt != 0 || in.hitlag > 0)) {
                    st.flags |= 4u;
                    st.auxFrame = in.frame;
                }
            } else {
                st.flags = 0u;
            }

            if (s == kFteStSonicHomingStart) {
                st.subPhase = 1;
            } else if (st.subPhase == 1) {
                if (s == kFteStSonicHomingBounce) fteEmitGreen(ev, kFsHoming, kFsFastBounce);
                st.subPhase = 0;
                if (ev.fired) return;
            }
            const bool inSpin = (s == game::kStatusSpecialS || s == game::kStatusSpecialLw
                                 || s == kFteStSonicSpinS || s == kFteStSonicSpinRoll
                                 || s == kFteStSonicSpinTurn || s == kFteStSonicSpinHold);
            if (inSpin || s == kFteStSonicSpinDashAir) {
                st.subPhase = (in.airborne == 0) ? 2u : 0u;
            } else if (st.subPhase == 2) {
                fteFinishEdgeCancel(ev, in, st.subPhase, kFsSpinDash);
                if (ev.fired) return;
            }
            if (inSpin) { if (st.phase != 1) { st.phase = 1; st.startFrame = in.frame; } }
            else if (st.phase == 1) {
                if (s == kFteStSonicSpinJump) {
                    const float avx = math::absf(in.vx);
                    const u8 g = avx >= 3.2f ? static_cast<u8>(kFtTechGradeEmerald) : (avx >= 2.4f ? static_cast<u8>(kFtTechGradeGold) : static_cast<u8>(kFtTechGradeRed));
                    fteEmitI(ev, g, kFsSpinshot, g == kFtTechGradeEmerald ? kFsOptimal : (g == kFtTechGradeGold ? kFsGood : kFsWeak));
                } else if (fteIsJump(s)) {
                    const int cf = fteFrames(in.frame, st.startFrame);
                    fteEmitFrameI(ev, cf <= 2 ? kFtTechGradeEmerald : kFtTechGradeGold, kFsSpinDashJc, cf, cf <= 2 ? kFsPerfect : kFsGood);
                }
                st.phase = 0;
            }
            return;
        }

        if (in.ftKind == kFtEvalKnuckles) {
            // Knuckles Glide runs inside Act 0x113 sub {0x3D, 0x1B, 0x1C} (never 0x84/0x85; 0x3E is landing lag).
            const bool inGlide = (in.status == game::kStatusSpecialS)
                                 && (in.motionKind == kFteStKnucklesSubGlideLoop
                                     || in.motionKind == kFteStKnucklesSubGlideTurn
                                     || in.motionKind == kFteStKnucklesSubGlideEnd);
            if (inGlide) {
                if (st.phase != 1) { st.phase = 1; st.startFrame = in.frame; }
                return;
            } else if (st.phase == 1) {
                if (in.status == game::kStatusAttackAir || in.status == game::kStatusJumpAerial
                    || in.status == game::kStatusWallJump || in.status == kFteStKnucklesWallCling
                    || in.status == kFteStKnucklesGlideCancelS) {
                    fteEmitGradedI(ev, kFsGlideCancel, fteFrames(in.frame, st.startFrame), 2, 5);
                }
                st.phase = 0;
                if (ev.fired) return;
            }
            // Wall Cling is Act 0x117 ONLY (common 0x68/0x69 disabled in CloneEngine.asm:63).
            if (in.status == kFteStKnucklesWallCling) {
                if (st.subPhase != 1) { st.subPhase = 1; st.auxFrame = in.frame; }
            } else if (st.subPhase == 1) {
                if (in.status == game::kStatusWallJump || in.status == game::kStatusCliffCatchMove
                    || in.status == game::kStatusCliffCatch || in.status == game::kStatusAttackAir
                    || in.status == 0x6A) {
                    const int wf = fteFrames(in.frame, st.auxFrame);
                    fteEmitFrameI(ev, wf <= 3 ? kFtTechGradeEmerald : kFtTechGradeGold, kFsWallClimb, wf, wf <= 3 ? kFsCrisp : kFsClimb);
                }
                st.subPhase = 0;
                if (ev.fired) return;
            }
            // Down-B Spin Jump (0x11D/0x11E/0x120 -> 0x122).
            const bool inSpin = (in.status == kFteStKnucklesSpinHold || in.status == kFteStKnucklesSpinDash
                                 || in.status == kFteStKnucklesSpinTurn);
            if (inSpin) {
                if (st.subPhase != 2) { st.subPhase = 2; st.auxFrame = in.frame; }
            } else if (st.subPhase == 2) {
                if (in.status == kFteStKnucklesSpinJump) {
                    fteEmitGradedI(ev, kFsSpinJump, fteFrames(in.frame, st.auxFrame), 2, 5);
                }
                st.subPhase = 0;
            }
            return;
        }

        if (in.ftKind == kFtEvalCharizard) {
            // Charizard Glide: start on 0x85 (no 0x0D Fly exit), accept 0x88/0x87; 0x88 + sub 0x59 = Glide Turn.
            if (in.status == game::kStatusGlideEnd && in.motionKind == kFteStCharizardSubGlideTurn && (st.flags & 1u) == 0u) {
                st.flags |= 1u;
                st.phase = 0;
                fteEmitGreen(ev, kFsGlideTurn, kFsPerfect);
                return;
            }
            if (in.status != game::kStatusGlideEnd) st.flags &= ~1u;
            if (in.status == game::kStatusGlide) {
                if (st.phase != 1) { st.phase = 1; st.startFrame = in.frame; }
            } else if (st.phase == 1) {
                if (in.status == game::kStatusGlideEnd || in.status == game::kStatusGlideAttack) {
                    fteEmitGradedI(ev, kFsGlideCancel, fteFrames(in.frame, st.startFrame), 2, 5);
                }
                st.phase = 0;
            }
            return;
        }

        if (in.ftKind == kFtEvalPit) {
            // Pit: air 0x84 opens at 14 ticks (f15); ground 0x113 opens at 16 ticks (f17 due to FSM 1.1112).
            if (in.status == game::kStatusGlideStart || in.status == game::kStatusSpecialS || in.status == game::kStatusGlide) {
                if (st.phase != 1) {
                    st.phase = 1;
                    const int startup = (in.status == game::kStatusGlideStart) ? 14
                                        : (in.status == game::kStatusSpecialS ? 16 : 0);
                    st.startFrame = in.frame + startup;
                }
            } else if (st.phase == 1) {
                if (in.status == game::kStatusAttackAir || in.status == game::kStatusFly
                    || in.status == game::kStatusGlideEnd || in.status == game::kStatusGlideAttack) {
                    fteEmitGradedI(ev, kFsGlideCancel, fteFrames(in.frame, st.startFrame), 2, 5);
                }
                st.phase = 0;
            }
            return;
        }

        // Meta Knight (0x16) Glide Cancel.
        if (in.status == game::kStatusGlideStart || in.status == game::kStatusGlide) {
            if (st.phase != 1) { st.phase = 1; st.startFrame = in.frame; }
        } else if (st.phase == 1) {
            if (in.status == game::kStatusAttackAir || in.status == game::kStatusJumpAerial
                || in.status == game::kStatusLanding || in.status == game::kStatusGlideAttack
                || in.status == game::kStatusGlideEnd) {
                fteEmitGradedI(ev, kFsGlideCancel, fteFrames(in.frame, st.startFrame), 2, 5);
            }
            st.phase = 0;
        }
    }

    // 8. Zelda (0x0D) & Sheik (0x0E): Farore Cancel/Teledash, Lightning Kick, Needle Cancel (max 5), Transform IASA.
    TM_FTE_FN void fteEvalZeldaSheik(FighterTechEvalState& st, const FighterTechEvalInput& in, FighterTechEvent& ev)
    {
        const bool isSheik = (in.ftKind == kFtEvalSheik);
        const s16 emergeSt = isSheik ? static_cast<s16>(kFteStSheikEmerge) : static_cast<s16>(kFteStZeldaEmerge);
        if (in.status == emergeSt) { if (st.subPhase != 1) { st.subPhase = 1; st.auxFrame = in.frame; } return; }
        else if (st.subPhase == 1) {
            if (in.status != game::kStatusDead && in.hitstun <= 0)
                fteEmitGradedI(ev, kFsTransformIasa, math::maxi(1, static_cast<int>(in.frame - st.auxFrame) + 1), 8, 10, kFsIasa);
            st.subPhase = 0;
            if (ev.fired) return;
        }

        if (!isSheik) {
            // Zelda Farore Cancel (0x11A subs 0x3C..0x3E) & Edge-Cancel (0x11A -> 0x0E airborne).
            if (in.status == kFteStZeldaFaroreEnd) {
                const bool isCancelSub = (in.motionKind >= kFteStZeldaSubFaroreHi && in.motionKind <= kFteStZeldaSubFaroreLw);
                if (st.phase != 1) {
                    st.phase = 1;
                    st.flags &= ~1u;
                }
                if (isCancelSub && (st.flags & 1u) == 0u) {
                    st.flags |= 1u;
                    fteEmitGreen(ev, kFsFaroreCancel, kFsPerfect);
                    return;
                }
            } else if (st.phase == 1) {
                if ((st.flags & 1u) == 0u && fteIsEdgeCancelFall(in)) {
                    fteEmitGreen(ev, kFsFarore, kFsEdgeCancel);
                }
                st.phase = 0;
                st.flags &= ~1u;
                if (ev.fired) return;
            }
            // Zelda Lightning Kick (Fair 0x63: 19/16 vs 8; Bair 0x64: 18/15 vs 8).
            if (in.status == game::kStatusAttackAir && (in.motionKind == kFtTechMotAirF || in.motionKind == kFtTechMotAirB)
                && in.hitDealt != 0 && (st.flags & 2u) == 0u) {
                st.flags |= 2u;
                fteEmitBoolI(ev, (in.hitSweetspot != 0) || (in.hitDamage >= 11.5f), kFsLightningKick, kFsSweetspot, kFsSourspot);
            } else if (in.status != game::kStatusAttackAir) {
                st.flags &= ~2u;
            }
            return;
        }

        // Sheik Needle Cancel: P+ 3.2.1b max needles LA-Basic[64] == 5; preserving exits ONLY {0x119, 0x1F, 0x20}.
        if (in.status == game::kStatusSpecialN || in.status == kFteStSheikNeedleLoop) {
            if (st.phase != 1) { st.phase = 1; st.startFrame = in.frame; st.auxFrame = kFtTechNoFrame; }
            if (in.workInt >= 5 && st.auxFrame == kFtTechNoFrame) {
                st.auxFrame = in.frame;
            }
        } else if (st.phase == 1) {
            if (in.status == kFteStSheikNeedleCancel || fteIsRoll(in.status)) {
                if (st.auxFrame != kFtTechNoFrame) {
                    fteEmitGradedI(ev, kFsNeedleCancel, fteFrames(in.frame, st.auxFrame), 2, 5);
                } else {
                    fteEmitGreen(ev, kFsNeedleCancel, kFsStored);
                }
            } else if (in.status == kFteStSheikNeedleThrow) {
                fteEmitRed(ev, kFsNeedleCancel, kFsDroppedThrow);
            }
            st.phase = 0;
            st.auxFrame = kFtTechNoFrame;
        }
    }

    // 9. Ice Climbers (Popo 0x0F, Nana 0x10): Desync, Handoff, Belay (Sopo-safe).
    TM_FTE_FN void fteEvalIceClimbers(FighterTechEvalState& st, const FighterTechEvalInput& in, FighterTechEvent& ev)
    {
        if (in.hasPartner != 0) st.flags |= 4u; // remember true partner presence vs intentional Sopo

        // Belay outcome: fire strictly once on the actual 0x119 Linked vs 0x118 Solo branch
        // (never double-fire on 0x114 startup + resolution; silent for intentional Sopo / Solo Nana).
        if (in.status == kFteStIcBelayLinked && st.prevStatus != kFteStIcBelayLinked) {
            fteEmitGreen(ev, kFsBelay, kFsLinked);
            return;
        }
        if (in.status == kFteStIcBelaySolo && st.prevStatus != kFteStIcBelaySolo) {
            if (in.isSopo == 0) {
                fteEmitRed(ev, kFsBelay, in.hasPartner != 0 ? kFsOutOfRange : kFsSolo);
            }
            return;
        }
        if (in.hasPartner == 0) { st.auxCounter = 0; st.flags &= ~2u; return; }
        const bool selfGrab = fteIsGrabStatus(in.status);
        const bool partGrab = (in.partnerGrabbed != 0) || fteIsGrabStatus(in.partnerStatus);
        if ((selfGrab && st.subPhase != 1) || (partGrab && st.subPhase != 2)) {
            const u8 nextPhase = static_cast<u8>(selfGrab ? 1 : 2), prevPhase = static_cast<u8>(selfGrab ? 2 : 1);
            if (st.subPhase == prevPhase && st.auxFrame != kFtTechNoFrame) {
                const int hf = fteFrames(in.frame, st.auxFrame);
                if (hf <= 42) fteEmitFrameI(ev, hf <= 24 ? kFtTechGradeEmerald : kFtTechGradeGold, kFsIcHandoff, hf, hf <= 24 ? kFsTight : kFsValid);
            }
            st.subPhase = nextPhase;
            st.auxFrame = in.frame;
            if (ev.fired) return;
        } else if (!selfGrab && !partGrab && st.auxFrame != kFtTechNoFrame && (in.frame - st.auxFrame) > 42) {
            st.subPhase = 0;
        }
        // Gate Desync on active action divergence (never fire on idle walk/stand drift or while Nana is hurt).
        const bool realDesync = (in.status != in.partnerStatus) && (in.partnerHurt == 0)
                                && !(fteIsIdleMovement(in.status) && fteIsIdleMovement(in.partnerStatus));
        if (realDesync) {
            if (st.auxCounter < 255) st.auxCounter++;
            if (st.auxCounter > 6 && (st.flags & 2u) == 0u) { st.flags |= 2u; fteEmitGreen(ev, kFsIcDesync, kFsActive); }
        } else {
            st.auxCounter = 0;
            st.flags &= ~2u;
        }
    }

    // 10. Classic Cast Sweetspot / Signature Table: Marth, Roy, Falcon, Puff, Luigi, Snake, G&W.
    TM_FTE_FN void fteEvalClassicSignature(FighterTechEvalState& st, const FighterTechEvalInput& in, FighterTechEvent& ev,
                                           u8 classicIdx)
    {
        if (classicIdx == 0u) {
            if (in.hitDealt != 0) {
                const bool isMarth = (in.ftKind == kFtEvalMarth);
                float minDmg = 0.0f;
                if (fteSwordSweetspotThreshold(isMarth, in.status, in.motionKind, minDmg)) {
                    fteEmitBoolI(ev, (in.hitSweetspot != 0) || (in.hitDamage >= minDmg),
                                 isMarth ? kFsMarthTipper : kFsRoySweetspot,
                                 isMarth ? kFsTipper : kFsSweetspot, kFsSour);
                }
            }
            return;
        }
        if (classicIdx == 1u) {
            // Captain Falcon: staling-proof Sweet Knee (animFrame 13..16), Gentleman (LA-Basic[67] >= 23), Raptor/Kick EC.
            if (in.hitDealt != 0 && in.status == game::kStatusAttackAir && in.motionKind == kFtTechMotAirF) {
                const bool sweet = (in.hitSweetspot != 0)
                                   || (in.animFrame > 0.0f ? (in.animFrame >= 13.0f && in.animFrame <= 17.0f) : (in.hitDamage >= 15.0f));
                fteEmitBoolI(ev, sweet, kFsSweetKnee, kFsSweetspot, kFsSourKnee, kFtTechGradeRed);
                return;
            }
            if (in.status == game::kStatusAttack && in.motionKind == 0x4A && in.workInt2 >= 23 && (st.flags & 1u) == 0u) {
                st.flags |= 1u;
                fteEmitGreen(ev, kFsGentleman, kFsClean);
                return;
            }
            if (in.status != game::kStatusAttack) st.flags &= ~1u;
            if (in.status == game::kStatusSpecialS || in.status == game::kStatusSpecialLw) {
                st.phase = (in.airborne == 0) ? static_cast<u8>(in.status == game::kStatusSpecialS ? 1 : 2) : 0u;
            } else if (st.phase == 1 || st.phase == 2) {
                fteFinishEdgeCancel(ev, in, st.phase, st.phase == 1 ? kFsRaptorBoost : kFsFalconKick);
            }
            return;
        }
        if (classicIdx == 2u) {
            // Jigglypuff: Rest Whiff on Frame 3 (not f250!) + Ledge-Cancel Sing.
            if (in.status == game::kStatusSpecialLw) {
                if (st.phase != 1) { st.phase = 1; st.startFrame = in.frame; st.flags &= ~3u; }
                if (in.hitDealt != 0 && (st.flags & 1u) == 0u) {
                    st.flags |= 1u;
                    fteEmitGreen(ev, kFsRest, kFsHit);
                } else if ((st.flags & 3u) == 0u && (in.frame - st.startFrame) >= 3) {
                    st.flags |= 2u;
                    fteEmitRed(ev, kFsRest, kFsWhiff);
                }
                return;
            } else if (st.phase == 1) {
                if ((st.flags & 3u) == 0u) fteEmitRed(ev, kFsRest, kFsWhiff);
                st.phase = 0;
                st.flags &= ~3u;
                if (ev.fired) return;
            }
            if (in.status == game::kStatusSpecialHi) {
                st.subPhase = (in.airborne == 0) ? 1u : 0u;
            } else if (st.subPhase == 1) {
                fteFinishEdgeCancel(ev, in, st.subPhase, kFsSing);
            }
            return;
        }
        if (classicIdx == 3u) {
            // Luigi: fix inverted LA-Bit[113] (workBit==1 means Stored, NOT Triggered!).
            if (in.status == kFteStLuigiMisfireLaunch && st.prevStatus != kFteStLuigiMisfireLaunch) {
                if (in.workBit != 0) {
                    fteEmitGreen(ev, kFsMisfire, kFsStored);
                    return;
                }
                if (in.motionKind == kFteStLuigiSubMisfire || in.workInt >= 7 || in.hitDamage >= 25.0f) {
                    fteEmitGreen(ev, kFsMisfire, kFsTriggered);
                    return;
                }
            }
            if (in.status == game::kStatusSpecialHi && in.hitDealt != 0) {
                fteEmitBoolI(ev, (in.hitSweetspot != 0) || (in.hitDamage >= 15.0f),
                             kFsUpBSweet, kFsSweetspot, kFsSour, kFtTechGradeRed);
            }
            return;
        }
        if (classicIdx == 4u) {
            // Snake: Cypher Cancel anchored on 0x117 f5 (+4 ticks, valid exits {0x118,0x33,0x112,0x115,0x113}, NO 0x21!),
            // Sticky C4 (0x12F), and Cypher Refresh (LA-Bit[61] 1 -> 0 while airborne).
            if (in.status == kFteStSnakeStickyC4 && st.prevStatus != kFteStSnakeStickyC4) {
                fteEmitGreen(ev, kFsStickyC4, kFsStuck);
                return;
            }
            if (st.prevWorkBit2 != 0 && in.workBit2 == 0 && in.airborne != 0) {
                fteEmitGreen(ev, kFsCypher, kFsRefreshed);
                return;
            }
            if (in.status == kFteStSnakeCypherHang) {
                if (st.phase != 1) { st.phase = 1; st.startFrame = in.frame + 4; }
            } else if (st.phase == 1) {
                if (in.status == kFteStSnakeCypherCut || in.status == game::kStatusAttackAir
                    || in.status == game::kStatusSpecialN || in.status == game::kStatusSpecialLw
                    || in.status == game::kStatusSpecialS) {
                    const int cf = fteFrames(in.frame, st.startFrame);
                    fteEmitGradedI(ev, kFsCypherCancel, cf, 2, 5, kFsCancel);
                }
                st.phase = 0;
            }
            return;
        }
        if (classicIdx == 5u) {
            // Mr. Game & Watch: Judge, Up-B Parachute Aerial (f30 IASA), & Bucket Air Brake (0x119).
            if (in.status == kFteStGnwBucketBrake && st.prevStatus != kFteStGnwBucketBrake
                && in.airborne != 0 && math::absf(in.vx) >= 1.2f) {
                fteEmitGreen(ev, kFsBucket, kFsAirBrake);
                return;
            }
            if (in.status == game::kStatusSpecialHi) {
                if (st.subPhase != 1) { st.subPhase = 1; st.auxFrame = in.frame; }
            } else if (st.subPhase == 1) {
                const int dt = static_cast<int>(in.frame - st.auxFrame);
                if (in.status == game::kStatusAttackAir && dt >= 28) {
                    fteEmitGradedI(ev, kFsUpBAerial, math::maxi(1, dt - 29), 2, 5);
                }
                st.subPhase = 0;
                if (ev.fired) return;
            }
            if (in.status == game::kStatusSpecialS) {
                if (st.phase != 1) {
                    st.phase = 1;
                    st.flags &= ~1u;
                    if (in.workInt == 8) { st.flags |= 1u; fteEmitGreen(ev, kFsJudge9, kFs9Hammer); }
                    else if (in.workInt == 0) { st.flags |= 1u; fteEmitRed(ev, kFsJudge1, kFsSelfHit); }
                } else if (in.hitDealt != 0 && (st.flags & 1u) == 0u && in.workInt >= 1 && in.workInt <= 7) {
                    st.flags |= 1u;
                    char d[kFtTechTextLen];
                    int p = fteCopy(d, 0, kFtTechTextLen, fteStr(kFsHitSp));
                    fteAppendInt(d, p, kFtTechTextLen, static_cast<int>(in.workInt) + 1);
                    fteEmit(ev, kFtTechGradeGold, fteStr(kFsJudge), d);
                }
            } else { st.phase = 0; st.flags &= ~1u; }
        }
    }

    // 11. Olimar (0x19): Air Pluck NIL (0x1D0), Ground Pluck Edge-Cancel (0x1CE), and Whistle IASA (0x115 f12).
    TM_FTE_FN void fteEvalOlimar(FighterTechEvalState& st, const FighterTechEvalInput& in, FighterTechEvent& ev)
    {
        if (st.phase == 1u && in.status != game::kStatusSpecialN) {
            if (fteAt(in, game::kStatusWait) && in.airborne == 0) {
                fteEmitGreen(ev, kFsPluckNil, kFs0fLand);
            } else if (fteIsLanding(in)) {
                fteEmitRed(ev, kFsPluckNil, kFs4fLag);
            }
            st.phase = 0u;
        } else if (st.phase == 2u && in.status != game::kStatusSpecialN) {
            const int dt = static_cast<int>(in.frame - st.startFrame);
            if ((fteAt(in, game::kStatusFall) || in.airborne != 0) && dt >= 1 && dt <= 9) {
                fteEmitGreen(ev, kFsPluckCancel, kFsEdgeCancel);
            }
            st.phase = 0u;
        } else if (st.phase == 3u && in.status != game::kStatusSpecialLw) {
            const int dt = static_cast<int>(in.frame - st.startFrame);
            const bool passive = (in.status == game::kStatusWait || in.status == game::kStatusFall
                                  || in.status == game::kStatusCliffCatch || in.status == game::kStatusCliffCatchMove);
            if (!passive && dt >= 11 && dt <= 18) {
                fteEmitGradedI(ev, kFsWhistleIasa, dt + 1, 12, 14, kFsIasa);
            }
            st.phase = 0u;
        }

        if (in.status == game::kStatusSpecialN) {
            if (in.motionKind == kFteStOlimarAirPluck || (in.motionKind < 0 && in.airborne != 0)) {
                if (st.phase != 1u) { st.phase = 1u; st.startFrame = in.frame; }
            } else if (in.motionKind == kFteStOlimarPluckStart) {
                if (st.phase != 2u) { st.phase = 2u; st.startFrame = in.frame; }
            } else {
                st.phase = 0u;
            }
        } else if (in.status == game::kStatusSpecialLw) {
            if (st.phase != 3u) { st.phase = 3u; st.startFrame = in.frame; }
        }
    }

    // 12. Newly Promoted Roster Group A: Mario (0x00), DK (0x01), Kirby (0x05), Pikachu (0x07).
    TM_FTE_FN void fteEvalPromotedA(FighterTechEvalState& st, const FighterTechEvalInput& in, FighterTechEvent& ev)
    {
        if (in.ftKind == kFtEvalMario) {
            // Up-B Wall Jump: 0x114 armed via LA-Bit[117] (f17-20, 4f window) -> 0x67 vs 0x10 helpless.
            if (in.status == game::kStatusSpecialHi) {
                if (st.phase != 1) { st.phase = 1; st.startFrame = in.frame; st.flags &= ~1u; }
                if (in.workBit != 0) st.flags |= 1u;
                return;
            } else if (st.phase == 1) {
                const int dt = fteFrames(in.frame, st.startFrame);
                if (fteAt(in, game::kStatusWallJump)) {
                    fteEmitFrameI(ev, kFtTechGradeEmerald, kFsUpBWallJump, dt + 1, kFsPerfect);
                } else if ((st.flags & 1u) != 0u && (in.status == game::kStatusFallSpecial || in.status == game::kStatusLandingFallSpecial)) {
                    fteEmitRed(ev, kFsUpBWallJump, kFsHelpless);
                }
                st.phase = 0;
                st.flags &= ~1u;
                if (ev.fired) return;
            }
            // Fair (0x63): early f16-17 (17%/16% ang 60) vs meteor dunk f18-22 (15% ang 280).
            if (in.status == game::kStatusAttackAir && in.motionKind == kFtTechMotAirF && in.hitDealt != 0 && (st.flags & 2u) == 0u) {
                st.flags |= 2u;
                const bool dunk = (in.animFrame > 0.0f) ? (in.animFrame >= 18.0f) : (in.hitDamage <= 15.4f);
                fteEmitGreen(ev, kFsFair, dunk ? kFsDunk : kFsSweetspot);
            } else if (in.status != game::kStatusAttackAir) {
                st.flags &= ~2u;
            }
            return;
        }

        if (in.ftKind == kFtEvalDonkeyKong) {
            // Air Hand Slap (0x115 / sub 0x3A: 12% sweet vs 5% late vs LandingHeavy ~9-10f lag).
            if (in.status == game::kStatusSpecialLw && (in.airborne != 0 || in.motionKind == kFteStDkSubAirSlap)) {
                if (st.phase != 1) { st.phase = 1; st.flags &= ~1u; }
                if (in.hitDealt != 0 && (st.flags & 1u) == 0u) {
                    st.flags |= 1u;
                    fteEmitBoolI(ev, (in.hitSweetspot != 0) || (in.hitDamage >= 8.5f), kFsHandSlap, kFsSweetspot, kFsLate);
                    return;
                }
            } else if (st.phase == 1) {
                if ((st.flags & 1u) == 0u && fteAt(in, game::kStatusLanding)) {
                    fteEmitRed(ev, kFsHandSlap, kFsLandLag);
                }
                st.phase = 0;
                st.flags &= ~1u;
                if (ev.fired) return;
            }
            // Giant Punch (0x130: full 0x1E8/0x1ED vs partial 0x1E7/0x1EC vs whiff).
            if (in.status == kFteStDkGiantPunch) {
                if (st.subPhase != 1) {
                    st.subPhase = 1;
                    st.flags &= ~6u;
                    if (in.motionKind == kFteStDkSubGpFullG || in.motionKind == kFteStDkSubGpFullA) st.flags |= 2u;
                }
                if (in.hitDealt != 0 && (st.flags & 4u) == 0u) {
                    st.flags |= 4u;
                    fteEmitBoolI(ev, ((st.flags & 2u) != 0u) || (in.hitDamage >= 20.0f), kFsGiantPunch, kFsFullCharge, kFsPartial);
                }
            } else if (st.subPhase == 1) {
                if ((st.flags & 4u) == 0u) fteEmitRed(ev, kFsGiantPunch, kFsWhiff);
                st.subPhase = 0;
                st.flags &= ~6u;
            }
            return;
        }

        if (in.ftKind == kFtEvalKirby) {
            // Cutter Dash (0x114 -> 0x129 with LA-Bit[119] / sub 0x3A or 0x51; f24 landing/NIL cancel).
            if (in.status == kFteStKirbyCutterDash
                && (in.workBit != 0 || in.motionKind == kFteStKirbySubCdGnd || in.motionKind == kFteStKirbySubCdAir)) {
                if (st.phase != 1) { st.phase = 1; st.startFrame = in.frame; }
                return;
            } else if (st.phase == 1) {
                const int dt = fteFrames(in.frame, st.startFrame);
                if (in.status == game::kStatusLanding || in.status == game::kStatusFall || fteAt(in, game::kStatusWait)) {
                    fteEmitGradedI(ev, kFsCutterDash, math::maxi(1, dt - 22), 2, 6, kFsCancel);
                }
                st.phase = 0;
                if (ev.fired) return;
            }
            // Slide Kick Bounce (0x115 sub 0x1A -> f22 IASA).
            if (in.status == game::kStatusSpecialLw && in.motionKind == kFteStKirbySubSlideHit) {
                if (st.subPhase != 1) { st.subPhase = 1; st.auxFrame = in.frame; }
            } else if (st.subPhase == 1) {
                const int dt = static_cast<int>(in.frame - st.auxFrame);
                if (dt >= 20 && dt <= 30 && in.status != game::kStatusFall && in.status != game::kStatusWait) {
                    fteEmitGradedI(ev, kFsSlideKick, dt + 1, 22, 24, kFsIasa);
                }
                st.subPhase = 0;
            }
            return;
        }

        // Pikachu (0x07): QAC (0x118 w/ RA-Bit[28] f1-7 cancel vs 24f lag) + 2-Zip Edge Cancel + Up-Smash (18/13/7%).
        if (in.status == kFteStPikachuQacEnd) {
            if (st.phase != 1) {
                st.phase = 1;
                st.startFrame = in.frame;
                st.flags = (in.workBit != 0) ? 1u : 0u;
            } else if (in.workBit != 0) {
                st.flags |= 1u;
            }
            return;
        } else if (st.phase == 1) {
            const int dt = fteFrames(in.frame, st.startFrame);
            const bool isQac = ((st.flags & 1u) != 0u);
            if (isQac) {
                if (in.status == game::kStatusLandingFallSpecial || in.status == game::kStatusFallSpecial) {
                    fteEmitRed(ev, kFsQac, kFs24fLag);
                } else if (dt <= 12) {
                    fteEmitGradedI(ev, kFsQac, dt, 2, 5, kFsCancel);
                }
            } else if (in.status == game::kStatusFall && in.airborne != 0) {
                fteEmitGreen(ev, kFsQac, kFsEdgeCancel);
            }
            st.phase = 0;
            st.flags = 0;
            if (ev.fired) return;
        }
        if (in.status == game::kStatusAttackHi4 && in.hitDealt != 0 && (st.flags & 2u) == 0u) {
            st.flags |= 2u;
            const bool sweet = (in.hitSweetspot != 0) || (in.hitDamage >= 15.0f);
            const bool mid = !sweet && (in.hitDamage >= 10.0f);
            fteEmitI(ev, sweet ? kFtTechGradeEmerald : (mid ? kFtTechGradeGold : kFtTechGradeRed),
                     kFsUpSmash, sweet ? kFsSweetspot : (mid ? kFsMid : kFsSourspot));
        } else if (in.status != game::kStatusAttackHi4) {
            st.flags &= ~2u;
        }
    }

    // 13. Newly Promoted Roster Group B: Bowser/Giga Bowser (0x0B/0x30), Wario/Wario-Man (0x15/0x31), Dedede (0x20).
    TM_FTE_FN void fteEvalPromotedB(FighterTechEvalState& st, const FighterTechEvalInput& in, FighterTechEvent& ev)
    {
        if (in.ftKind == kFtEvalBowser || in.ftKind == kFtEvalGigaBowser) {
            const bool isGiga = (in.ftKind == kFtEvalGigaBowser);
            // Fortress Hog: 0x117 -> 0x118 -> 0x73/0x74 ledge snap.
            if (in.status == kFteStBowserFortressGnd) {
                st.phase = 1;
            } else if (in.status == kFteStBowserFortressAir && st.phase == 1) {
                st.phase = 2;
            } else if (st.phase == 2) {
                if (in.status == game::kStatusCliffCatch || fteAt(in, game::kStatusCliffCatchMove)) {
                    fteEmitGreen(ev, kFsFortressHog, kFsLedgeSnap);
                }
                st.phase = 0;
                if (ev.fired) return;
            } else {
                st.phase = 0;
            }
            // Koopa Klaw: 0x11C -> 0x11E grab, 0x11C slash hit, and Bowser-only 0x121 sub 0x1B Air Hop.
            if (in.status == kFteStBowserKlawGrab && st.prevStatus != kFteStBowserKlawGrab) {
                fteEmitGreen(ev, kFsKoopaKlaw, kFsGrab);
                return;
            }
            if (in.status == kFteStBowserKlawStart && in.hitDealt != 0 && (st.flags & 1u) == 0u) {
                st.flags |= 1u;
                fteEmitI(ev, kFtTechGradeGold, kFsKoopaKlaw, kFsSlash);
                return;
            }
            if (in.status != kFteStBowserKlawStart) st.flags &= ~1u;
            if (!isGiga && in.status == kFteStBowserKlawThrow && in.motionKind == kFteStBowserSubAirHop
                && in.vy >= 1.5f && (st.flags & 2u) == 0u) {
                st.flags |= 2u;
                fteEmitGreen(ev, kFsKoopaKlaw, kFsAirHop);
            } else if (in.status != kFteStBowserKlawThrow) {
                st.flags &= ~2u;
            }
            return;
        }

        if (in.ftKind == kFtEvalWario || in.ftKind == kFtEvalWarioMan) {
            const bool isMan = (in.ftKind == kFtEvalWarioMan);
            // Shoulder Bash: 0x12C -> 0x126 JC, Wario-Man 0x12C -> 0x123 Squat Cancel, & hit sweetspot.
            if (in.status == kFteStWarioShoulderBash) {
                if (st.phase != 1) { st.phase = 1; st.startFrame = in.frame; st.flags &= ~1u; }
                if (in.hitDealt != 0 && (st.flags & 1u) == 0u) {
                    st.flags |= 1u;
                    fteEmitBoolI(ev, (in.hitSweetspot != 0) || (in.hitDamage >= (isMan ? 22.0f : 16.0f)),
                                 kFsShoulderBash, kFsSweetspot, kFsHit);
                    return;
                }
            } else if (st.phase == 1) {
                const int dt = fteFrames(in.frame, st.startFrame);
                if (in.status == kFteStWarioShoulderJc) {
                    fteEmitGradedI(ev, kFsShoulderBash, dt, 8, 14, kFsJc);
                } else if (isMan && in.status == kFteStWarioManSquatCancel) {
                    fteEmitGreen(ev, kFsShoulderBash, kFsSquatCancel);
                }
                st.phase = 0;
                st.flags &= ~1u;
                if (ev.fired) return;
            }
            // Dair Bounce: sub 0x1E5 -> f23 IASA (Wario) / f11 IASA (Wario-Man).
            if (in.status == game::kStatusAttackAir && in.motionKind == kFteStWarioSubDairBounce) {
                if (st.subPhase != 1) { st.subPhase = 1; st.auxFrame = in.frame; }
            } else if (st.subPhase == 1) {
                const int dt = static_cast<int>(in.frame - st.auxFrame);
                const int iasa = isMan ? 11 : 23;
                if (dt >= iasa - 2 && dt <= iasa + 6 && in.status != game::kStatusFall && in.status != game::kStatusWait) {
                    fteEmitGradedI(ev, kFsDairBounce, dt + 1, iasa, iasa + 2, kFsIasa);
                }
                st.subPhase = 0;
            }
            return;
        }

        // King Dedede (0x20): Waddle Dash (0x21 -> 0x129 + |vx| speed carry) & Super Jump Cancel (0x12A -> 0x12E -> ledge).
        if (in.status == game::kStatusEscapeAir) {
            if (st.phase != 1) { st.phase = 1; st.startFrame = in.frame; }
        } else if (st.phase == 1) {
            if (fteAt(in, kFteStDededeWaddleToss)) {
                const float avx = math::absf(in.vx);
                const int pct = fteSpeedPct(avx, 2.20f, 199);
                fteEmitPctI(ev, avx >= 1.8f ? kFtTechGradeEmerald : kFtTechGradeGold, kFsWaddleDash, pct, kFsPctSpeed);
            }
            st.phase = 0;
            if (ev.fired) return;
        }
        if (in.status == kFteStDededeSuperJumpRise) {
            st.subPhase = 1;
        } else if (in.status == kFteStDededeSuperJumpCancel && st.subPhase == 1) {
            st.subPhase = 2;
        } else if (st.subPhase == 2) {
            if (in.status == game::kStatusCliffCatch || fteAt(in, game::kStatusCliffCatchMove)) {
                fteEmitGreen(ev, kFsSuperJump, kFsLedgeSnap);
            }
            st.subPhase = 0;
        } else {
            st.subPhase = 0;
        }
    }

    // Main per-frame step evaluator. Returns a structured 2-line OSD event.
    // Never emits universal techs (Wavedash, RAR, DACUS, B-Reverse) or "Count:".
    TM_FTE_FN FighterTechEvent fighterTechEvalStep(FighterTechEvalState& st, const FighterTechEvalInput& in)
    {
        FighterTechEvent ev;
        memset(&ev, 0, sizeof(ev));
        if (!fighterHasUniqueTech(in.ftKind) || in.outOfPlay != 0 || in.status == game::kStatusDead || in.hitstun > 0) {
            if (in.ftKind == kFtEvalSnake && in.outOfPlay == 0 && in.status != game::kStatusDead
                && st.prevWorkBit2 != 0 && in.workBit2 == 0 && in.airborne != 0) {
                fteEmitGreen(ev, kFsCypher, kFsRefreshed);
            }
            if (st.lastFtKind != static_cast<s16>(in.ftKind) || in.outOfPlay != 0 || in.status == game::kStatusDead) {
                fighterTechEvalReset(st);
                st.lastFtKind = static_cast<s16>(in.ftKind);
            } else {
                st.phase = 0;
                st.subPhase = 0;
            }
            st.prevStatus = in.status;
            st.prevWorkBit2 = in.workBit2;
            return ev;
        }
        if (st.lastFtKind != static_cast<s16>(in.ftKind)) { fighterTechEvalReset(st); st.lastFtKind = static_cast<s16>(in.ftKind); }

        // Compact 50-byte archetype table covering all 45/45 playable P+ 3.2.1b fighters.
        // 1..12 index kEvalFn[arch - 1]; 13..18 call fteEvalClassicSignature(arch - 13).
        static const u8 kArch[50] = {
            11, 11,  6,  5,  3, 11,  1, 11, 16, 14, // 0x00..0x09 (Mario/DK/Kirby/Pika=11, Link=6, Samus=5, Yoshi=3, Fox=1, Luigi=16, Falcon=14)
             3, 12,  2,  8,  8,  9,  9, 13, 18,  1, // 0x0A..0x13 (Ness=3, Bowser=12, Peach=2, Zelda/Sheik=8, ICs=9, Marth=13, G&W=18, Falco=1)
             2, 12,  7,  7,  6, 10,  3,  6,  0,  7, // 0x14..0x1D (Ganon=2, Wario=12, MK/Pit=7, ZSS=6, Olimar=10, Lucas=3, Diddy=6, Charizard=7)
             4,  6, 12,  7,  7,  6,  0, 15,  2, 13, // 0x1E..0x27 (Squirtle=4, Ivy=6, Dedede=12, Lucario/Ike=7, ROB=6, Puff=15, Mewtwo=2, Roy=13)
             0,  6,  0,  0,  1,  7, 17,  7, 12, 12  // 0x28..0x31 (TL=6, Wolf=1, Knux=7, Snake=17, Sonic=7, GigaBowser/WarioMan=12)
        };
        typedef void (*FteEvalFn)(FighterTechEvalState&, const FighterTechEvalInput&, FighterTechEvent&);
        static const FteEvalFn kEvalFn[12] = {
            fteEvalSpacie, fteEvalFloatHover, fteEvalDjcPsi, fteEvalSquirtle,
            fteEvalSamus, fteEvalTetherAgt, fteEvalCancelMobility, fteEvalZeldaSheik,
            fteEvalIceClimbers, fteEvalOlimar, fteEvalPromotedA, fteEvalPromotedB
        };
        const u8 arch = (in.ftKind >= 0 && in.ftKind < 50) ? kArch[in.ftKind] : 0u;
        if (arch >= 1u && arch <= 12u) kEvalFn[arch - 1u](st, in, ev);
        else if (arch >= 13u) fteEvalClassicSignature(st, in, ev, static_cast<u8>(arch - 13u));
        st.prevStatus = in.status;
        st.prevWorkBit2 = in.workBit2;
        return ev;
    }
#undef TM_FTE_FN
}
}
