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
// (Mewtwo 0x26, Roy 0x27, Knuckles 0x2D). Status IDs & work vars verified against
// P+ 3.2.1b Fit*.pac and Source/.
namespace tm {
namespace extra {
    enum FighterTechConst {
        kFtTechMaxEvents = 8, kFtTechTextLen = 24, kFtTechNoFrame = -1,
        kFtTechMotAirN = 0x62, kFtTechMotAirF = 0x63, kFtTechMotAirLw = 0x66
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
        kFteStPeachFloat = 0x11E, kFteStMewtwoTpMove = 0x11B, kFteStMewtwoTpEnd = 0x11C,
        kFteStMewtwoHover = 0x120, kFteStYoshiEggLand = 0x11F, kFteStPsiPktHold = 0x11A,
        kFteStPsiPktRocket = 0x11C, kFteStNessMagHold = 0x11E, kFteStNessMagHit = 0x11F,
        kFteStNessMagEnd = 0x120, kFteStLucasMagHold = 0x11F, kFteStLucasMagHit = 0x120,
        kFteStLucasMagEnd = 0x121, kFteStSamusBombGround = 0x120, kFteStSamusSubAirCatch = 0xEA,
        kFteStSquirtleWithdraw = 0x119, kFteStIvySubBeamG = 0x3D, kFteStIvySubBeamA = 0x3E,
        kFteStIvySubBeamA2 = 0x3A, kFteStLucarioCharge = 0x117, kFteStLucarioChargeMax = 0x118,
        kFteStLucarioAscCancel = 0x11E, kFteStIkeQdStart = 0x11A, kFteStIkeQdDash = 0x11B,
        kFteStIkeQdEnd = 0x11C, kFteStSonicSpinRoll = 0x11E, kFteStSonicSpinTurn = 0x120,
        kFteStSonicSpinJump = 0x122, kFteStSonicSpinHold = 0x124, kFteStKnucklesWall1 = 0x117,
        kFteStKnucklesWall2 = 0x11C, kFteStZeldaEmerge = 0x11B, kFteStSheikNeedleLoop = 0x117,
        kFteStSheikNeedleThrow = 0x118, kFteStSheikNeedleCancel = 0x119, kFteStSheikEmerge = 0x11E,
        kFteStLuigiMisfireLaunch = 0x118, kFteStSnakeCypherHang = 0x117, kFteStSnakeCypherCut = 0x118,
        kFteStOlimarPluckStart = 0x1CE, kFteStOlimarAirPluck = 0x1D0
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
        u8 workBit;      // Peach LA-Bit[62], Mewtwo LA-Bit[97], DJC RA-Bit[33], Luigi LA-Bit[113]
        s32 workInt;     // AGT LA-Basic[81], Sheik LA-Basic[64], G&W LA-Basic[68], Luigi LA-Basic[91]
        float workFloat; // Ivysaur Solarbeam LA-Float[27] (0..26)
        float x, y, vx, vy, lr, stickX, stickY, hitDamage;
        u8 hasOpp;
        float oppX, oppY;
        u8 hasPartner;
        s16 partnerStatus;
        u8 partnerGrabbed;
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
        u8 phase, subPhase, flags, chainCount, auxCounter;
        s8 dirSign;
        s32 startFrame, auxFrame;
        float prevWorkFloat, peakVx;
    };

    // Bitmasks over ftKind 0x00..0x31 for fighters with a real unique detector.
    // Namespace-scope enum avoids MWCC STB_WEAK @LOCAL@ symbols in inline funcs.
    enum {
        kFtUniqueMaskLo = (1u << kFtEvalLink) | (1u << kFtEvalSamus) | (1u << kFtEvalYoshi) | (1u << kFtEvalFox)
                          | (1u << kFtEvalLuigi) | (1u << kFtEvalFalcon) | (1u << kFtEvalNess)
                          | (1u << kFtEvalPeach) | (1u << kFtEvalZelda) | (1u << kFtEvalSheik)
                          | (1u << kFtEvalPopo) | (1u << kFtEvalNana) | (1u << kFtEvalMarth)
                          | (1u << kFtEvalGameWatch) | (1u << kFtEvalFalco) | (1u << kFtEvalGanondorf)
                          | (1u << kFtEvalMetaKnight) | (1u << kFtEvalPit) | (1u << kFtEvalZss)
                          | (1u << kFtEvalOlimar) | (1u << kFtEvalLucas) | (1u << kFtEvalDiddy)
                          | (1u << kFtEvalCharizard) | (1u << kFtEvalSquirtle) | (1u << kFtEvalIvysaur),
        kFtUniqueMaskHi = (1u << (kFtEvalLucario - 32)) | (1u << (kFtEvalIke - 32)) | (1u << (kFtEvalRob - 32))
                          | (1u << (kFtEvalJigglypuff - 32)) | (1u << (kFtEvalMewtwo - 32))
                          | (1u << (kFtEvalRoy - 32)) | (1u << (kFtEvalToonLink - 32))
                          | (1u << (kFtEvalWolf - 32)) | (1u << (kFtEvalKnuckles - 32))
                          | (1u << (kFtEvalSnake - 32)) | (1u << (kFtEvalSonic - 32))
    };

#ifdef __MWERKS__
#define TM_FTE_FN static
#else
#define TM_FTE_FN inline
#endif

    // Returns true ONLY for fighters with a real character-specific detector.
    // Returns false honestly for Mario, DK, Kirby, Pikachu, Bowser, Wario,
    // Dedede, Giga Bowser, Wario-Man, and non-playable IDs.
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
    static inline bool fteIsJump(s16 s) { return s == game::kStatusJumpSquat || s == game::kStatusJump || s == game::kStatusJumpAerial; }
    static inline bool fteIsAerialSub(s16 mk) { return mk >= kFtTechMotAirN && mk <= kFtTechMotAirLw; }
    static inline bool fteIsAttackStatus(s16 s)
    {
        return (s >= game::kStatusAttack && s <= game::kStatusAttackAir)
               || (s >= game::kStatusSpecialN && s <= game::kStatusSpecialLw);
    }
    static inline bool fteIsGrabStatus(s16 s)
    {
        return s == game::kStatusCatchPull || s == game::kStatusCatchDashPull
               || s == game::kStatusCatchWait || s == game::kStatusThrow;
    }

    // Compact string table for all 45-fighter tech titles & details (compressed in kDescComp on Wii).
    enum FteStrId {
        kFsSpace = 0, kFsMulX, kFsPctCarry, kFsPctSpeed, kFs20fLag, kFs28fLag, kFs4fLand, kFs9Hammer,
        kFsAsc, kFsActive, kFsBRev, kFsBananaAgt, kFsBelay, kFsBombAgt, kFsCancel, kFsClimb,
        kFsCrisp, kFsCypherCancel, kFsDjcAerial, kFsDroppedThrow, kFsEarlyNoRev, kFsEdgeCancel, kFsEggLedgeCancel, kFsFailed,
        kFsFloatCancel, kFsGlideCancel, kFsGood, kFsGyroAgt, kFsHighAngle, kFsHit, kFsHitSp, kFsHoverCancel,
        kFsHydroplane, kFsIasa, kFsIcDesync, kFsIcHandoff, kFsInner, kFsInstant, kFsJc, kFsJcShine,
        kFsJudge, kFsJudge1, kFsJudge9, kFsLate, kFsLateEc, kFsLateReversal, kFsLinked, kFsLowAngle,
        kFsMarthTipper, kFsMisfire, kFsMissedFc, kFsMissedHc, kFsMultishineX, kFsNeedleCancel, kFsOffAngle, kFsOptimal,
        kFsOutOfRange, kFsPkt2, kFsPsiMagnet, kFsParry, kFsPerfect, kFsQuickDrawJc, kFsRest, kFsRoySweetspot,
        kFsSwd, kFsSelfHit, kFsShellshift, kFsShield, kFsShort, kFsSlingjump, kFsSolarbeam, kFsSolo,
        kFsSour, kFsSourKnee, kFsSourspot, kFsSpinDashJc, kFsSpinshot, kFsSweetAngle, kFsSweetKnee, kFsSweetspot,
        kFsTeleport, kFsTether, kFsTight, kFsTipper, kFsTransformIasa, kFsTriggered, kFsTurnaround, kFsUpBSweet,
        kFsValid, kFsWallClimb, kFsWeak, kFsWhiff, kFsWithdrawJc, kFsWrongWay, kFsYoshiParry, kFsZair,
        kFsF, kFsSwdPerf, kFs0fLand, kFs4fLag, kFsPluckCancel, kFsPluckNil, kFsWhistleIasa
    };

#ifndef TM_MODULE_EXTRA
    static const char kFteStr[] =
        " \0 x\0% Carry\0% Speed\0" "20f Lag\0" "28f Lag\0" "4f Land\0" "9 Hammer\0"
        "ASC\0Active\0B-Rev\0Banana AGT\0Belay\0Bomb AGT\0Cancel\0Climb\0"
        "Crisp\0Cypher Cancel\0DJC Aerial\0Dropped Throw\0Early / No Rev\0Edge Cancel\0Egg Ledge-Cancel\0Failed\0"
        "Float Cancel\0Glide Cancel\0Good\0Gyro AGT\0High Angle\0Hit\0Hit \0Hover Cancel\0"
        "Hydroplane\0IASA\0IC Desync\0IC Handoff\0Inner\0Instant\0JC\0JC Shine\0"
        "Judge\0Judge 1\0Judge 9\0Late\0Late EC\0Late Reversal\0Linked\0Low Angle\0"
        "Marth Tipper\0Misfire\0Missed FC\0Missed HC\0Multishine x\0Needle Cancel\0Off-Angle\0Optimal\0"
        "Out of Range\0PKT2\0PSI Magnet\0Parry\0Perfect\0Quick Draw JC\0Rest\0Roy Sweetspot\0"
        "SWD\0Self Hit\0Shellshift\0Shield\0Short\0Slingjump\0Solarbeam\0Solo\0"
        "Sour\0Sour Knee\0Sourspot\0Spin Dash JC\0Spinshot\0Sweet Angle\0Sweet Knee\0Sweetspot\0"
        "Teleport\0Tether\0Tight\0Tipper\0Transform IASA\0Triggered\0Turnaround\0Up-B Sweet\0"
        "Valid\0Wall Climb\0Weak\0Whiff\0Withdraw JC\0Wrong Way\0Yoshi Parry\0Zair\0"
        "f\0f41/42 Perfect\0" "0f Land\0" "4f Lag\0Pluck Cancel\0Pluck NIL\0Whistle IASA";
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

    TM_FTE_FN void fteEmitFrame(FighterTechEvent& ev, u8 grade, const char* title, int f, const char* suffix)
    {
        ev.fired = true;
        ev.grade = grade;
        fteCopy(ev.title, 0, kFtTechTextLen, title);
        int p = fteCopy(ev.detail, 0, kFtTechTextLen, fteStr(kFsF));
        p = fteAppendInt(ev.detail, p, kFtTechTextLen, f);
        if (suffix != NULL && suffix[0] != '\0') { p = fteCopy(ev.detail, p, kFtTechTextLen, fteStr(kFsSpace)); fteCopy(ev.detail, p, kFtTechTextLen, suffix); }
    }

    TM_FTE_FN void fteEmitFrameI(FighterTechEvent& ev, u8 grade, u8 titleIdx, int f, u8 suffixIdx)
    {
        fteEmitFrame(ev, grade, fteStr(titleIdx), f, fteStr(suffixIdx));
    }

    TM_FTE_FN void fteEmitGraded(FighterTechEvent& ev, const char* title, int f, int perfMax, int goodMax,
                                 u8 perfIdx = kFsPerfect)
    {
        const u8 g = fteGrade3(f, perfMax, goodMax);
        fteEmitFrame(ev, g, title, f, fteStr(g == kFtTechGradeEmerald ? perfIdx : (g == kFtTechGradeGold ? static_cast<u8>(kFsGood) : static_cast<u8>(kFsLate))));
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
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // 1. Spacies (Fox 0x06, Falco 0x13, Wolf 0x2C): JC Shine & Multishine xN.
    TM_FTE_FN void fteEvalSpacie(FighterTechEvalState& st, const FighterTechEvalInput& in, FighterTechEvent& ev)
    {
        const bool isFalco = (in.ftKind == kFtEvalFalco);
        const bool inShine = (in.status == game::kStatusSpecialLw)
                             || (!isFalco && (in.status == kFteStSpacieShineLoop || in.status == kFteStSpacieShineHit))
                             || (isFalco && in.status == kFteStFalcoShineHit);
        if (inShine) {
            if (st.phase == 0) { st.phase = 1; st.startFrame = in.frame; st.subPhase = 0; }
            if (st.subPhase == 0) {
                const s32 age = in.frame - st.startFrame;
                if ((!isFalco && (in.status == kFteStSpacieShineLoop || age >= 3)) || (isFalco && age >= 3)) {
                    st.subPhase = 1;
                    st.startFrame = in.frame;
                }
            }
            return;
        }
        if (st.phase != 0 && (fteIsJump(in.status) || fteHasEv(in, game::kStatusJumpSquat)
                              || fteHasEv(in, game::kStatusJump) || fteHasEv(in, game::kStatusJumpAerial))) {
            const int jcF = (st.subPhase != 0) ? math::maxi(1, static_cast<int>(in.frame - st.startFrame))
                                               : math::maxi(1, static_cast<int>(in.frame - st.startFrame) - 2);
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
    }

    // 2. Float / Hover & Teleport (Peach 0x0C, Mewtwo 0x26, Ganondorf 0x14).
    TM_FTE_FN void fteEvalFloatHover(FighterTechEvalState& st, const FighterTechEvalInput& in, FighterTechEvent& ev)
    {
        const bool isMewtwo = (in.ftKind == kFtEvalMewtwo);
        const bool isGanon = (in.ftKind == kFtEvalGanondorf);

        if (isMewtwo) {
            if (in.status == kFteStMewtwoTpEnd) {
                if (st.subPhase != 2) { st.subPhase = 2; st.auxFrame = in.frame; }
                else if ((in.frame - st.auxFrame) >= 27 && (st.flags & 1u) == 0u) {
                    st.flags |= 1u;
                    fteEmitI(ev, kFtTechGradeRed, kFsTeleport, kFs28fLag);
                }
                return;
            } else if (st.subPhase == 2) {
                const int lag = math::maxi(1, static_cast<int>(in.frame - st.auxFrame));
                const bool ec = (in.status == game::kStatusFall || in.status == game::kStatusJumpAerial
                                 || in.status == game::kStatusAttackAir || in.airborne != 0);
                if (ec && lag <= 10) fteEmitI(ev, lag <= 4 ? kFtTechGradeEmerald : kFtTechGradeGold, kFsTeleport, lag <= 4 ? kFsEdgeCancel : kFsLateEc);
                else if ((st.flags & 1u) == 0u && lag >= 20) fteEmitI(ev, kFtTechGradeRed, kFsTeleport, kFs28fLag);
                st.subPhase = 0;
                st.flags &= ~1u;
                if (ev.fired) return;
            }
        }

        const bool inFloat = (in.ftKind == kFtEvalPeach && (in.status == kFteStPeachFloat || in.workBit != 0))
                             || (isMewtwo && (in.status == kFteStMewtwoHover || in.workBit != 0))
                             || (isGanon && in.status == game::kStatusSpecialN && in.airborne != 0);
        if (inFloat) { st.phase = static_cast<u8>((fteIsAerialSub(in.motionKind) || in.status == game::kStatusAttackAir) ? 2 : 1); return; }
        if (isGanon && st.phase == 1 && in.status == game::kStatusAttackAir) { st.phase = 2; return; }
        if (st.phase == 2) {
            if (in.status == game::kStatusLanding || in.status == game::kStatusLandingLight || fteHasEv(in, game::kStatusLanding)) {
                fteEmitI(ev, kFtTechGradeEmerald, isMewtwo ? kFsHoverCancel : kFsFloatCancel, kFs4fLand);
                st.phase = 0;
            } else if (in.status == game::kStatusLandingAttackAir || fteHasEv(in, game::kStatusLandingAttackAir)) {
                fteEmitI(ev, kFtTechGradeRed, isMewtwo ? kFsHoverCancel : kFsFloatCancel, isMewtwo ? kFsMissedHc : kFsMissedFc);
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

        if (in.status == game::kStatusJumpAerial) {
            if (st.phase != 1) { st.phase = 1; st.startFrame = in.frame; }
        } else if (st.phase == 1 && (in.status == game::kStatusAttackAir || fteHasEv(in, game::kStatusAttackAir))) {
            fteEmitGradedI(ev, kFsDjcAerial, math::maxi(1, static_cast<int>(in.frame - st.startFrame)), 2, 5, kFsInstant);
            st.phase = 0;
            return;
        } else if (st.phase == 1) {
            st.phase = 0;
        }

        if (isYoshi) {
            if (in.status == game::kStatusGuardOn) {
                if (st.subPhase != 1) { st.subPhase = 1; st.auxFrame = in.frame; }
                const int pf = math::maxi(1, static_cast<int>(in.frame - st.auxFrame) + 1);
                if (in.guardDamage != 0 || fteHasEv(in, game::kStatusGuardDamage)) {
                    fteEmitFrameI(ev, pf <= 6 ? kFtTechGradeEmerald : kFtTechGradeGold, kFsYoshiParry, pf, pf <= 6 ? kFsParry : kFsShield);
                    st.subPhase = 0;
                }
            } else if (st.subPhase == 1 && (in.status == game::kStatusGuardDamage || in.status == game::kStatusGuardOff) && in.guardDamage != 0) {
                const int pf = math::maxi(1, static_cast<int>(in.frame - st.auxFrame));
                fteEmitFrameI(ev, pf <= 6 ? kFtTechGradeEmerald : kFtTechGradeGold, kFsYoshiParry, pf, pf <= 6 ? kFsParry : kFsShield);
                st.subPhase = 0;
            } else if (in.status == game::kStatusSpecialHi || in.status == kFteStYoshiEggLand) {
                if (st.subPhase != 2) { st.subPhase = 2; st.auxFrame = in.frame; }
            } else if (st.subPhase == 2) {
                const int cf = math::maxi(1, static_cast<int>(in.frame - st.auxFrame));
                if ((in.status == game::kStatusFall || in.status == game::kStatusJumpAerial || in.status == game::kStatusAttackAir) && cf <= 30) {
                    fteEmitFrameI(ev, cf <= 18 ? kFtTechGradeEmerald : kFtTechGradeGold, kFsEggLedgeCancel, cf, kFsCancel);
                }
                st.subPhase = 0;
            } else {
                st.subPhase = 0;
            }
            return;
        }

        const bool inMag = (in.status == game::kStatusSpecialLw)
                           || (isNess && (in.status == kFteStNessMagHold || in.status == kFteStNessMagHit || in.status == kFteStNessMagEnd))
                           || (isLucas && (in.status == kFteStLucasMagHold || in.status == kFteStLucasMagHit || in.status == kFteStLucasMagEnd));
        if (inMag) {
            if (st.subPhase != 3) { st.subPhase = 3; st.auxFrame = in.frame; st.dirSign = static_cast<s8>((in.lr < 0.0f) ? -1 : 1); st.flags &= ~1u; }
            if ((st.flags & 1u) == 0u && ((in.lr < 0.0f) ? -1 : 1) != st.dirSign) {
                st.flags |= 1u;
                const int tf = math::maxi(1, static_cast<int>(in.frame - st.auxFrame) + 1);
                if (tf <= 4) fteEmitFrameI(ev, kFtTechGradeEmerald, kFsPsiMagnet, tf, kFsBRev);
                else fteEmitI(ev, kFtTechGradeGold, kFsPsiMagnet, kFsTurnaround);
                return;
            }
        } else if (st.subPhase == 3) {
            if (fteIsJump(in.status)) {
                const int cf = math::maxi(1, static_cast<int>(in.frame - st.auxFrame));
                fteEmitFrameI(ev, cf <= 3 ? kFtTechGradeEmerald : kFtTechGradeGold, kFsPsiMagnet, cf, kFsJc);
            }
            st.subPhase = 0;
            st.flags &= ~1u;
            if (ev.fired) return;
        }

        if (in.status == kFteStPsiPktRocket && st.prevStatus != kFteStPsiPktRocket) {
            if (in.hasLedge != 0) {
                const float lx = in.ledgeX - in.x;
                const float ly = in.ledgeY - (in.y + 7.0f);
                const float vx = (in.hasPkt != 0) ? (in.x - in.pktX) : in.vx;
                const float vy = (in.hasPkt != 0) ? ((in.y + 7.0f) - in.pktY) : in.vy;
                const float reach = isLucas ? 82.0f : 78.0f;
                const float distSq = lx * lx + ly * ly;
                const float dot = lx * vx + ly * vy;
                const float cross = math::absf(lx * vy - ly * vx);
                const float vSq = vx * vx + vy * vy;
                const bool aligned = (dot > 0.0f) && (vSq > 0.001f) && (cross * cross <= distSq * vSq * 0.0625f);
                if (aligned && distSq <= reach * reach) fteEmitI(ev, kFtTechGradeEmerald, kFsPkt2, kFsSweetspot);
                else if (dot > 0.0f && distSq <= (reach + 14.0f) * (reach + 14.0f))
                    fteEmitI(ev, kFtTechGradeGold, kFsPkt2, vy > ly ? kFsHighAngle : kFsOffAngle);
                else fteEmitI(ev, kFtTechGradeRed, kFsPkt2, dot <= 0.0f ? kFsWrongWay : kFsShort);
            } else {
                fteEmitI(ev, in.vy > 0.0f ? kFtTechGradeEmerald : kFtTechGradeGold, kFsPkt2, in.vy > 0.0f ? kFsSweetAngle : kFsLowAngle);
            }
        }
    }

    // 4. Squirtle (0x1E): Shellshift, Slingjump, Hydroplane, Withdraw JC.
    TM_FTE_FN void fteEvalSquirtle(FighterTechEvalState& st, const FighterTechEvalInput& in, FighterTechEvent& ev)
    {
        if (in.status == game::kStatusSpecialS || in.status == kFteStSquirtleWithdraw) {
            if (st.subPhase != 2) { st.subPhase = 2; st.auxFrame = in.frame; }
            return;
        } else if (st.subPhase == 2) {
            st.subPhase = 0;
            if (fteIsJump(in.status)) {
                fteEmitGradedI(ev, kFsWithdrawJc, math::maxi(1, static_cast<int>(in.frame - st.auxFrame)), 2, 4);
                return;
            }
        }
        if (in.status == game::kStatusTurnRun) {
            if (st.phase != 1) { st.phase = 1; st.startFrame = in.frame; st.peakVx = math::absf(in.vx); }
            else if (math::absf(in.vx) > st.peakVx) st.peakVx = math::absf(in.vx);
            return;
        }
        if (st.phase == 1) {
            const int tf = math::maxi(1, static_cast<int>(in.frame - st.startFrame));
            const float avx = math::absf(in.vx);
            const s16 s = in.status;
            if (s == game::kStatusJumpSquat) { st.phase = 2; st.auxCounter = static_cast<u8>(math::clampi(tf, 1, 255)); return; }
            const bool isHydro = (s >= game::kStatusAttackS3 && s <= game::kStatusAttackHi4)
                                 || (s >= game::kStatusCatch && s <= game::kStatusCatchTurn && ((s & 1) == 0));
            if (isHydro) {
                if (avx >= 1.15f) {
                    const int pct = math::clampi(static_cast<int>((avx * 100.0f) / 1.45f + 0.5f), 0, 199);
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
            if (in.status == game::kStatusJump || in.status == game::kStatusFall) {
                const int pct = math::clampi(static_cast<int>((math::absf(in.vx) * 100.0f) / 2.00f + 0.5f), 0, 150);
                const u8 g = pct >= 90 ? static_cast<u8>(kFtTechGradeEmerald)
                                       : (pct >= 75 ? static_cast<u8>(kFtTechGradeGold) : static_cast<u8>(kFtTechGradeRed));
                fteEmitPctI(ev, g, kFsSlingjump, pct, kFsPctCarry);
                st.phase = 0;
            } else if (in.status != game::kStatusJumpSquat) {
                st.phase = 0;
            }
        }
    }

    // 5. Samus (0x03): Super Wavedash (SWD f41/42) & Zair (Tipper/Inner/20f Lag).
    TM_FTE_FN void fteEvalSamus(FighterTechEvalState& st, const FighterTechEvalInput& in, FighterTechEvent& ev)
    {
        if (in.status == kFteStSamusBombGround) {
            if (st.phase != 1) { st.phase = 1; st.startFrame = in.frame; st.dirSign = 0; st.flags = 0; }
            const int bf = static_cast<int>(in.frame - st.startFrame) + 1;
            const s8 sx = static_cast<s8>((in.stickX >= 0.25f) ? 1 : (in.stickX <= -0.25f ? -1 : 0));
            if (bf >= 32 && bf <= 40 && sx != 0) st.dirSign = sx;
            else if (bf >= 41 && bf <= 42 && st.dirSign != 0 && sx == -st.dirSign) st.flags |= 1u;
            else if (bf >= 43 && bf <= 46 && st.dirSign != 0 && sx == -st.dirSign && (st.flags & 1u) == 0u) st.flags |= 2u;
            if ((st.flags & 4u) == 0u && math::absf(in.vx) >= 2.80f && bf >= 41) {
                st.flags |= 4u;
                fteEmitI(ev, kFtTechGradeEmerald, kFsSwd, kFsSwdPerf);
            }
            return;
        } else if (st.phase == 1) {
            if ((st.flags & 4u) == 0u) {
                if (math::absf(in.vx) >= 2.80f) fteEmitI(ev, kFtTechGradeEmerald, kFsSwd, kFsSwdPerf);
                else if ((st.flags & 2u) != 0u) fteEmitI(ev, kFtTechGradeRed, kFsSwd, kFsLateReversal);
                else if (st.dirSign != 0 && (st.flags & 1u) == 0u) fteEmitI(ev, kFtTechGradeRed, kFsSwd, kFsEarlyNoRev);
            }
            st.phase = 0;
            st.flags = 0;
            if (ev.fired) return;
        }

        if (in.status == game::kStatusAirLasso || in.motionKind == kFteStSamusSubAirCatch) {
            if (st.subPhase != 1) { st.subPhase = 1; st.auxFrame = in.frame; st.flags &= ~8u; }
            if (in.hitDealt != 0 && (st.flags & 8u) == 0u) {
                st.flags |= 8u;
                const int zf = static_cast<int>(in.frame - st.auxFrame) + 1;
                bool tipper = (zf >= 15 && zf <= 19) || (in.hitSweetspot != 0);
                if (in.hasOpp != 0) {
                    const float dx = in.oppX - in.x, dy = in.oppY - in.y;
                    const float dSq = dx * dx + dy * dy;
                    tipper = (dSq >= 26.0f * 26.0f && dSq <= 38.0f * 38.0f);
                }
                fteEmitI(ev, tipper ? kFtTechGradeEmerald : kFtTechGradeGold, kFsZair, tipper ? kFsTipper : kFsInner);
            }
        } else if (st.subPhase == 1) {
            if ((st.flags & 8u) == 0u && (in.status == game::kStatusLanding || in.status == game::kStatusLandingAttackAir)) {
                fteEmitI(ev, kFtTechGradeRed, kFsZair, kFs20fLag);
            }
            st.subPhase = 0;
            st.flags &= ~8u;
        }
    }

    // 6. Tether / Solarbeam / AGT (Ivysaur 0x1F, ZSS 0x18, Link 0x02, Toon Link 0x29, Diddy 0x1B, R.O.B. 0x23).
    TM_FTE_FN void fteEvalTetherAgt(FighterTechEvalState& st, const FighterTechEvalInput& in, FighterTechEvent& ev)
    {
        const bool isIvy = (in.ftKind == kFtEvalIvysaur);
        const bool isAgt = (in.ftKind == kFtEvalLink || in.ftKind == kFtEvalToonLink
                            || in.ftKind == kFtEvalDiddy || in.ftKind == kFtEvalRob);
        const bool isTether = (isIvy || in.ftKind == kFtEvalZss || in.ftKind == kFtEvalLink || in.ftKind == kFtEvalToonLink);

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
                    fteEmitI(ev, sweet ? kFtTechGradeEmerald : kFtTechGradeGold, kFsSolarbeam, sweet ? kFsSweetspot : kFsSourspot);
                    st.prevWorkFloat = in.workFloat;
                    return;
                }
            } else if (st.subPhase == 1) {
                if ((st.flags & 1u) == 0u) fteEmitI(ev, kFtTechGradeRed, kFsSolarbeam, kFsWhiff);
                st.subPhase = 0;
                st.flags &= ~1u;
                st.prevWorkFloat = in.workFloat;
                if (ev.fired) return;
            }
            st.prevWorkFloat = in.workFloat;
        }

        if (isAgt) {
            if (in.airborne == 0) st.chainCount = 0;
            if (in.status == game::kStatusEscapeAir || in.status == game::kStatusEscapeF || in.status == game::kStatusEscapeB) {
                if (st.phase != 1) { st.phase = 1; st.startFrame = in.frame; }
            } else if (st.phase == 1 && (in.status == game::kStatusItemThrow || fteHasEv(in, game::kStatusItemThrow))) {
                const int af = math::maxi(1, static_cast<int>(in.frame - st.startFrame));
                const int ch = (in.workInt > 0) ? static_cast<int>(in.workInt) : static_cast<int>(++st.chainCount);
                const u8 baseIdx = (in.ftKind == kFtEvalDiddy) ? static_cast<u8>(kFsBananaAgt)
                                                               : (in.ftKind == kFtEvalRob ? static_cast<u8>(kFsGyroAgt) : static_cast<u8>(kFsBombAgt));
                char title[kFtTechTextLen];
                int p = fteCopy(title, 0, kFtTechTextLen, fteStr(baseIdx));
                if (ch >= 2) { p = fteCopy(title, p, kFtTechTextLen, fteStr(kFsMulX)); fteAppendInt(title, p, kFtTechTextLen, ch); }
                fteEmitGraded(ev, title, af, 1, 3);
                st.phase = 0;
                return;
            } else if (st.phase == 1) {
                st.phase = 0;
            }
        }

        if (isTether) {
            if (in.status == game::kStatusAirLasso && in.hitDealt != 0 && (st.flags & 2u) == 0u) {
                st.flags |= 2u;
                fteEmitI(ev, kFtTechGradeEmerald, kFsZair, kFsHit);
                return;
            }
            if (in.status != game::kStatusAirLasso) st.flags &= ~2u;
            if (in.status == game::kStatusAirLassoHang) {
                if (st.phase != 2) { st.phase = 2; st.startFrame = in.frame; }
            } else if (in.status == game::kStatusAirLassoFailure && st.prevStatus != game::kStatusAirLassoFailure) {
                fteEmitI(ev, kFtTechGradeRed, kFsTether, kFsFailed);
                st.phase = 0;
            } else if (st.phase == 2) {
                const bool ok = (in.status == game::kStatusAirLassoRewind || in.status == game::kStatusCliffCatchMove
                                 || in.status == game::kStatusCliffCatch || in.status == game::kStatusJumpAerial
                                 || in.status == game::kStatusFall || in.status == game::kStatusAttackAir);
                if (ok) fteEmitGradedI(ev, kFsTether, math::maxi(1, static_cast<int>(in.frame - st.startFrame)), 4, 12, kFsOptimal);
                st.phase = 0;
            }
        }
    }

    // 7. Lucario (0x21), Ike (0x22), Sonic (0x2F), Glide Cast (0x16/0x17/0x1D/0x2D).
    TM_FTE_FN void fteEvalCancelMobility(FighterTechEvalState& st, const FighterTechEvalInput& in, FighterTechEvent& ev)
    {
        if (in.ftKind == kFtEvalLucario) {
            if (in.status == kFteStLucarioCharge || in.status == kFteStLucarioChargeMax) {
                if (st.phase != 1) { st.phase = 1; st.startFrame = in.frame; }
            } else if (st.phase == 1) {
                if (in.status == kFteStLucarioAscCancel || in.status == game::kStatusEscapeF
                    || in.status == game::kStatusEscapeB || fteHasEv(in, kFteStLucarioAscCancel)) {
                    fteEmitGradedI(ev, kFsAsc, math::maxi(1, static_cast<int>(in.frame - st.startFrame)), 1, 3);
                }
                st.phase = 0;
            }
            return;
        }
        if (in.ftKind == kFtEvalIke) {
            const bool inQd = (in.status == game::kStatusSpecialS || in.status == kFteStIkeQdStart
                               || in.status == kFteStIkeQdDash || in.status == kFteStIkeQdEnd);
            if (inQd) { if (st.phase != 1) { st.phase = 1; st.startFrame = in.frame; } }
            else if (st.phase == 1) {
                if (fteIsJump(in.status)) fteEmitGradedI(ev, kFsQuickDrawJc, math::maxi(1, static_cast<int>(in.frame - st.startFrame)), 2, 4);
                st.phase = 0;
            }
            return;
        }
        if (in.ftKind == kFtEvalSonic) {
            const bool inSpin = (in.status == game::kStatusSpecialS || in.status == game::kStatusSpecialLw
                                 || in.status == kFteStSonicSpinRoll || in.status == kFteStSonicSpinTurn || in.status == kFteStSonicSpinHold);
            if (inSpin) { if (st.phase != 1) { st.phase = 1; st.startFrame = in.frame; } }
            else if (st.phase == 1) {
                if (in.status == kFteStSonicSpinJump) {
                    const float avx = math::absf(in.vx);
                    const u8 g = avx >= 3.2f ? static_cast<u8>(kFtTechGradeEmerald) : (avx >= 2.4f ? static_cast<u8>(kFtTechGradeGold) : static_cast<u8>(kFtTechGradeRed));
                    fteEmitI(ev, g, kFsSpinshot, g == kFtTechGradeEmerald ? kFsOptimal : (g == kFtTechGradeGold ? kFsGood : kFsWeak));
                } else if (fteIsJump(in.status)) {
                    const int cf = math::maxi(1, static_cast<int>(in.frame - st.startFrame));
                    fteEmitFrameI(ev, cf <= 2 ? kFtTechGradeEmerald : kFtTechGradeGold, kFsSpinDashJc, cf, cf <= 2 ? kFsPerfect : kFsGood);
                }
                st.phase = 0;
            }
            return;
        }

        if (in.status == game::kStatusGlideStart || in.status == game::kStatusGlide) {
            if (st.phase != 1) { st.phase = 1; st.startFrame = in.frame; }
            return;
        } else if (st.phase == 1) {
            if (in.status == game::kStatusAttackAir || in.status == game::kStatusJumpAerial
                || in.status == game::kStatusLanding || in.status == game::kStatusGlideAttack) {
                fteEmitGradedI(ev, kFsGlideCancel, math::maxi(1, static_cast<int>(in.frame - st.startFrame)), 2, 5);
            }
            st.phase = 0;
            if (ev.fired) return;
        }
        if (in.ftKind == kFtEvalKnuckles) {
            const bool onWall = (in.status == game::kStatusAttachWall || in.status == game::kStatusAttachWallWait
                                 || in.status == kFteStKnucklesWall1 || in.status == kFteStKnucklesWall2);
            if (onWall) { if (st.subPhase != 1) { st.subPhase = 1; st.auxFrame = in.frame; } }
            else if (st.subPhase == 1) {
                if (in.status == game::kStatusWallJump || in.status == game::kStatusCliffCatch || in.status == game::kStatusJumpAerial) {
                    const int wf = math::maxi(1, static_cast<int>(in.frame - st.auxFrame));
                    fteEmitFrameI(ev, wf <= 3 ? kFtTechGradeEmerald : kFtTechGradeGold, kFsWallClimb, wf, wf <= 3 ? kFsCrisp : kFsClimb);
                }
                st.subPhase = 0;
            }
        }
    }

    // 8. Zelda / Sheik (0x0D / 0x0E): Needle Cancel & Transform IASA (f8).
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
        if (!isSheik) return;
        if (in.status == game::kStatusSpecialN || in.status == kFteStSheikNeedleLoop) {
            if (st.phase != 1) { st.phase = 1; st.startFrame = in.frame; }
        } else if (st.phase == 1) {
            if (in.status == kFteStSheikNeedleCancel || in.status == game::kStatusEscapeF
                || in.status == game::kStatusEscapeB || fteIsJump(in.status) || in.status == game::kStatusEscapeAir) {
                fteEmitGradedI(ev, kFsNeedleCancel, math::maxi(1, static_cast<int>(in.frame - st.startFrame)), 1, 3);
            } else if (in.status == kFteStSheikNeedleThrow) {
                fteEmitI(ev, kFtTechGradeRed, kFsNeedleCancel, kFsDroppedThrow);
            }
            st.phase = 0;
        }
    }

    // 9. Ice Climbers (Popo 0x0F, Nana 0x10): Desync, Handoff, Belay.
    TM_FTE_FN void fteEvalIceClimbers(FighterTechEvalState& st, const FighterTechEvalInput& in, FighterTechEvent& ev)
    {
        if (in.status == game::kStatusSpecialHi && st.prevStatus != game::kStatusSpecialHi) {
            if (in.hasPartner != 0) {
                const float dx = in.partnerX - in.x, dy = in.partnerY - in.y;
                const bool safe = (dx * dx + dy * dy) <= (45.0f * 45.0f);
                fteEmitI(ev, safe ? kFtTechGradeEmerald : kFtTechGradeRed, kFsBelay, safe ? kFsLinked : kFsOutOfRange);
            } else {
                fteEmitI(ev, kFtTechGradeRed, kFsBelay, kFsSolo);
            }
            return;
        }
        if (in.hasPartner == 0) { st.auxCounter = 0; st.flags &= ~2u; return; }
        const bool selfGrab = fteIsGrabStatus(in.status);
        const bool partGrab = (in.partnerGrabbed != 0) || fteIsGrabStatus(in.partnerStatus);
        if ((selfGrab && st.subPhase != 1) || (partGrab && st.subPhase != 2)) {
            const u8 nextPhase = static_cast<u8>(selfGrab ? 1 : 2), prevPhase = static_cast<u8>(selfGrab ? 2 : 1);
            if (st.subPhase == prevPhase && st.auxFrame != kFtTechNoFrame) {
                const int hf = math::maxi(1, static_cast<int>(in.frame - st.auxFrame));
                if (hf <= 42) fteEmitFrameI(ev, hf <= 24 ? kFtTechGradeEmerald : kFtTechGradeGold, kFsIcHandoff, hf, hf <= 24 ? kFsTight : kFsValid);
            }
            st.subPhase = nextPhase;
            st.auxFrame = in.frame;
            if (ev.fired) return;
        } else if (!selfGrab && !partGrab && st.auxFrame != kFtTechNoFrame && (in.frame - st.auxFrame) > 42) {
            st.subPhase = 0;
        }
        if (in.status != in.partnerStatus) {
            if (st.auxCounter < 255) st.auxCounter++;
            if (st.auxCounter > 6 && (st.flags & 2u) == 0u) { st.flags |= 2u; fteEmitI(ev, kFtTechGradeEmerald, kFsIcDesync, kFsActive); }
        } else {
            st.auxCounter = 0;
            st.flags &= ~2u;
        }
    }

    // 10. Classic Cast Sweetspot / Signature Table: Marth, Roy, Falcon, Puff, Luigi, Snake, G&W.
    // Dense classicIdx (0..5 from kArch) avoids a 188 B .data jump table over sparse ftKind IDs.
    TM_FTE_FN void fteEvalClassicSignature(FighterTechEvalState& st, const FighterTechEvalInput& in, FighterTechEvent& ev,
                                           u8 classicIdx)
    {
        if (classicIdx == 0u) {
            if (in.hitDealt != 0 && fteIsAttackStatus(in.status)) {
                const bool isMarth = (in.ftKind == kFtEvalMarth);
                const bool sweet = (in.hitSweetspot != 0) || (in.hitDamage >= (isMarth ? 13.0f : 12.0f));
                fteEmitI(ev, sweet ? kFtTechGradeEmerald : kFtTechGradeGold,
                         isMarth ? kFsMarthTipper : kFsRoySweetspot,
                         sweet ? (isMarth ? kFsTipper : kFsSweetspot) : kFsSour);
            }
            return;
        }
        if (classicIdx == 1u) {
            if (in.hitDealt != 0 && in.status == game::kStatusAttackAir && in.motionKind == kFtTechMotAirF) {
                const bool sweet = (in.hitSweetspot != 0) || (in.hitDamage >= 15.0f);
                fteEmitI(ev, sweet ? kFtTechGradeEmerald : kFtTechGradeRed, kFsSweetKnee, sweet ? kFsSweetspot : kFsSourKnee);
            }
            return;
        }
        if (classicIdx == 2u) {
            if (in.status == game::kStatusSpecialLw) {
                if (st.phase != 1) { st.phase = 1; st.flags &= ~1u; }
                if (in.hitDealt != 0 && (st.flags & 1u) == 0u) { st.flags |= 1u; fteEmitI(ev, kFtTechGradeEmerald, kFsRest, kFsHit); }
            } else if (st.phase == 1) {
                if ((st.flags & 1u) == 0u) fteEmitI(ev, kFtTechGradeRed, kFsRest, kFsWhiff);
                st.phase = 0;
                st.flags &= ~1u;
            }
            return;
        }
        if (classicIdx == 3u) {
            if (in.status == kFteStLuigiMisfireLaunch && st.prevStatus != kFteStLuigiMisfireLaunch
                && (in.workInt >= 7 || in.workBit != 0 || in.hitDamage >= 25.0f)) {
                fteEmitI(ev, kFtTechGradeEmerald, kFsMisfire, kFsTriggered);
                return;
            }
            if (in.status == game::kStatusSpecialHi && in.hitDealt != 0) {
                const bool sweet = (in.hitSweetspot != 0) || (in.hitDamage >= 18.0f);
                fteEmitI(ev, sweet ? kFtTechGradeEmerald : kFtTechGradeRed, kFsUpBSweet, sweet ? kFsSweetspot : kFsSour);
            }
            return;
        }
        if (classicIdx == 4u) {
            if (in.status == game::kStatusSpecialHi || in.status == kFteStSnakeCypherHang) {
                if (st.phase != 1) { st.phase = 1; st.startFrame = in.frame; }
            } else if (st.phase == 1) {
                if (in.status == kFteStSnakeCypherCut || in.status == game::kStatusAttackAir
                    || in.status == game::kStatusEscapeAir || in.status == game::kStatusJumpAerial) {
                    const int cf = math::maxi(1, static_cast<int>(in.frame - st.startFrame));
                    fteEmitFrameI(ev, cf <= 4 ? kFtTechGradeEmerald : kFtTechGradeGold, kFsCypherCancel, cf, kFsCancel);
                }
                st.phase = 0;
            }
            return;
        }
        if (classicIdx == 5u) {
            if (in.status == game::kStatusSpecialS) {
                if (st.phase != 1) {
                    st.phase = 1;
                    st.flags &= ~1u;
                    if (in.workInt == 8) { st.flags |= 1u; fteEmitI(ev, kFtTechGradeEmerald, kFsJudge9, kFs9Hammer); }
                    else if (in.workInt == 0) { st.flags |= 1u; fteEmitI(ev, kFtTechGradeRed, kFsJudge1, kFsSelfHit); }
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
    // Verified against P+ 3.2.1b FitPikmin.pac, FitPikminMotionEtc.pac, ft_pikmin.rel, and MoveDef/Misc.asm.
    TM_FTE_FN void fteEvalOlimar(FighterTechEvalState& st, const FighterTechEvalInput& in, FighterTechEvent& ev)
    {
        if (st.phase == 1u && in.status != game::kStatusSpecialN) {
            if ((in.status == game::kStatusWait || fteHasEv(in, game::kStatusWait)) && in.airborne == 0) {
                fteEmitI(ev, kFtTechGradeEmerald, kFsPluckNil, kFs0fLand);
            } else if (in.status == game::kStatusLanding || in.status == game::kStatusLandingLight
                       || fteHasEv(in, game::kStatusLanding)) {
                fteEmitI(ev, kFtTechGradeRed, kFsPluckNil, kFs4fLag);
            }
            st.phase = 0u;
        } else if (st.phase == 2u && in.status != game::kStatusSpecialN) {
            const int dt = static_cast<int>(in.frame - st.startFrame);
            if ((in.status == game::kStatusFall || fteHasEv(in, game::kStatusFall) || in.airborne != 0)
                && dt >= 1 && dt <= 9) {
                fteEmitI(ev, kFtTechGradeEmerald, kFsPluckCancel, kFsEdgeCancel);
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

    // Main per-frame step evaluator. Returns a structured 2-line OSD event.
    // Never emits universal techs (Wavedash, RAR, DACUS, B-Reverse) or "Count:".
    TM_FTE_FN FighterTechEvent fighterTechEvalStep(FighterTechEvalState& st, const FighterTechEvalInput& in)
    {
        FighterTechEvent ev;
        memset(&ev, 0, sizeof(ev));
        if (!fighterHasUniqueTech(in.ftKind) || in.outOfPlay != 0 || in.status == game::kStatusDead || in.hitstun > 0) {
            if (st.lastFtKind != static_cast<s16>(in.ftKind) || in.outOfPlay != 0 || in.status == game::kStatusDead) {
                fighterTechEvalReset(st);
                st.lastFtKind = static_cast<s16>(in.ftKind);
            } else {
                st.phase = 0;
                st.subPhase = 0;
            }
            st.prevStatus = in.status;
            return ev;
        }
        if (st.lastFtKind != static_cast<s16>(in.ftKind)) { fighterTechEvalReset(st); st.lastFtKind = static_cast<s16>(in.ftKind); }

        // Compact 50-byte archetype table (1..9, 16 archetypes, 10..15 classic signatures) avoids sparse jump tables.
        static const u8 kArch[50] = {
            0,  0,  6,  5,  3,  0,  1,  0,  13, 11, // 0x00..0x09 (Link=6, Samus=5, Yoshi=3, Fox=1, Luigi=13, Falcon=11)
            3,  0,  2,  8,  8,  9,  9,  10, 15, 1,  // 0x0A..0x13 (Ness=3, Peach=2, Zelda/Sheik=8, ICs=9, Marth=10, G&W=15, Falco=1)
            2,  0,  7,  7,  6,  16, 3,  6,  0,  7,  // 0x14..0x1D (Ganon=2, MK/Pit=7, ZSS=6, Olimar=16, Lucas=3, Diddy=6, Charizard=7)
            4,  6,  0,  7,  7,  6,  0,  12, 2,  10, // 0x1E..0x27 (Squirtle=4, Ivy=6, Lucario/Ike=7, ROB=6, Puff=12, Mewtwo=2, Roy=10)
            0,  6,  0,  0,  1,  7,  14, 7,  0,  0   // 0x28..0x31 (TL=6, Wolf=1, Knux=7, Snake=14, Sonic=7)
        };
        const u8 arch = (in.ftKind >= 0 && in.ftKind < 50) ? kArch[in.ftKind] : 0u;
        if (arch == 1u) fteEvalSpacie(st, in, ev);
        else if (arch == 2u) fteEvalFloatHover(st, in, ev);
        else if (arch == 3u) fteEvalDjcPsi(st, in, ev);
        else if (arch == 4u) fteEvalSquirtle(st, in, ev);
        else if (arch == 5u) fteEvalSamus(st, in, ev);
        else if (arch == 6u) fteEvalTetherAgt(st, in, ev);
        else if (arch == 7u) fteEvalCancelMobility(st, in, ev);
        else if (arch == 8u) fteEvalZeldaSheik(st, in, ev);
        else if (arch == 9u) fteEvalIceClimbers(st, in, ev);
        else if (arch == 16u) fteEvalOlimar(st, in, ev);
        else if (arch >= 10u) fteEvalClassicSignature(st, in, ev, static_cast<u8>(arch - 10u));
        st.prevStatus = in.status;
        return ev;
    }
#undef TM_FTE_FN
}
}
