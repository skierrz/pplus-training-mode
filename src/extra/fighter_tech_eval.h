#pragma once

#include <string.h>
#include <types.h>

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
        kFteStLuigiMisfireLaunch = 0x118, kFteStSnakeCypherHang = 0x117, kFteStSnakeCypherCut = 0x118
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
                          | (1u << kFtEvalLucas) | (1u << kFtEvalDiddy) | (1u << kFtEvalCharizard)
                          | (1u << kFtEvalSquirtle) | (1u << kFtEvalIvysaur),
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
    // Olimar, Dedede, Giga Bowser, Wario-Man, and non-playable IDs.
    TM_FTE_FN bool fighterHasUniqueTech(int ftKind)
    {
        if (ftKind < 0 || ftKind > 0x31) return false;
        return (ftKind < 32) ? ((static_cast<u32>(kFtUniqueMaskLo) & (1u << ftKind)) != 0u)
                             : ((static_cast<u32>(kFtUniqueMaskHi) & (1u << (ftKind - 32))) != 0u);
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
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

    TM_FTE_FN u8 fteGrade3(int f, int perfMax, int goodMax)
    {
        return f <= perfMax ? static_cast<u8>(kFtTechGradeEmerald)
                            : (f <= goodMax ? static_cast<u8>(kFtTechGradeGold) : static_cast<u8>(kFtTechGradeRed));
    }

    TM_FTE_FN void fteEmit(FighterTechEvent& ev, u8 grade, const char* title, const char* detail)
    {
        ev.fired = true;
        ev.grade = grade;
        fteCopy(ev.title, 0, kFtTechTextLen, title);
        fteCopy(ev.detail, 0, kFtTechTextLen, detail);
    }

    TM_FTE_FN void fteEmitFrame(FighterTechEvent& ev, u8 grade, const char* title, int f, const char* suffix)
    {
        ev.fired = true;
        ev.grade = grade;
        fteCopy(ev.title, 0, kFtTechTextLen, title);
        int p = fteCopy(ev.detail, 0, kFtTechTextLen, "f");
        p = fteAppendInt(ev.detail, p, kFtTechTextLen, f);
        if (suffix != NULL && suffix[0] != '\0') { p = fteCopy(ev.detail, p, kFtTechTextLen, " "); fteCopy(ev.detail, p, kFtTechTextLen, suffix); }
    }

    TM_FTE_FN void fteEmitGraded(FighterTechEvent& ev, const char* title, int f, int perfMax, int goodMax,
                                 const char* perfWord = "Perfect")
    {
        const u8 g = fteGrade3(f, perfMax, goodMax);
        fteEmitFrame(ev, g, title, f, g == kFtTechGradeEmerald ? perfWord : (g == kFtTechGradeGold ? "Good" : "Late"));
    }

    TM_FTE_FN void fteEmitPct(FighterTechEvent& ev, u8 grade, const char* title, int pct, const char* suffix)
    {
        char d[kFtTechTextLen];
        int p = fteAppendInt(d, 0, kFtTechTextLen, pct);
        fteCopy(d, p, kFtTechTextLen, suffix);
        fteEmit(ev, grade, title, d);
    }

    TM_FTE_FN bool fteHasEv(const FighterTechEvalInput& in, s16 status)
    {
        const u8 n = in.eventCount < kFtTechMaxEvents ? in.eventCount : static_cast<u8>(kFtTechMaxEvents);
        for (u8 i = 0; i < n; i++) { if (in.events[i].status == status) return true; }
        return false;
    }

    TM_FTE_FN bool fteIsJump(s16 s) { return s == game::kStatusJumpSquat || s == game::kStatusJump || s == game::kStatusJumpAerial; }
    TM_FTE_FN bool fteIsAerialSub(s16 mk) { return mk >= kFtTechMotAirN && mk <= kFtTechMotAirLw; }
    TM_FTE_FN bool fteIsAttackStatus(s16 s)
    {
        return (s >= game::kStatusAttack && s <= game::kStatusAttackAir)
               || (s >= game::kStatusSpecialN && s <= game::kStatusSpecialLw);
    }
    TM_FTE_FN bool fteIsGrabStatus(s16 s)
    {
        return s == game::kStatusCatchPull || s == game::kStatusCatchDashPull
               || s == game::kStatusCatchWait || s == game::kStatusThrow;
    }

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
                int p = fteCopy(t, 0, kFtTechTextLen, "Multishine x");
                fteAppendInt(t, p, kFtTechTextLen, st.chainCount);
                fteEmitGraded(ev, t, jcF, 1, 3);
            } else {
                fteEmitGraded(ev, "JC Shine", jcF, 1, 3);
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
                    fteEmit(ev, kFtTechGradeRed, "Teleport", "28f Lag");
                }
                return;
            } else if (st.subPhase == 2) {
                const int lag = math::maxi(1, static_cast<int>(in.frame - st.auxFrame));
                const bool ec = (in.status == game::kStatusFall || in.status == game::kStatusJumpAerial
                                 || in.status == game::kStatusAttackAir || in.airborne != 0);
                if (ec && lag <= 10) fteEmit(ev, lag <= 4 ? kFtTechGradeEmerald : kFtTechGradeGold, "Teleport", lag <= 4 ? "Edge Cancel" : "Late EC");
                else if ((st.flags & 1u) == 0u && lag >= 20) fteEmit(ev, kFtTechGradeRed, "Teleport", "28f Lag");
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
                fteEmit(ev, kFtTechGradeEmerald, isMewtwo ? "Hover Cancel" : "Float Cancel", "4f Land");
                st.phase = 0;
            } else if (in.status == game::kStatusLandingAttackAir || fteHasEv(in, game::kStatusLandingAttackAir)) {
                fteEmit(ev, kFtTechGradeRed, isMewtwo ? "Hover Cancel" : "Float Cancel", isMewtwo ? "Missed HC" : "Missed FC");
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
            fteEmitGraded(ev, "DJC Aerial", math::maxi(1, static_cast<int>(in.frame - st.startFrame)), 2, 5, "Instant");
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
                    fteEmitFrame(ev, pf <= 6 ? kFtTechGradeEmerald : kFtTechGradeGold, "Yoshi Parry", pf, pf <= 6 ? "Parry" : "Shield");
                    st.subPhase = 0;
                }
            } else if (st.subPhase == 1 && (in.status == game::kStatusGuardDamage || in.status == game::kStatusGuardOff) && in.guardDamage != 0) {
                const int pf = math::maxi(1, static_cast<int>(in.frame - st.auxFrame));
                fteEmitFrame(ev, pf <= 6 ? kFtTechGradeEmerald : kFtTechGradeGold, "Yoshi Parry", pf, pf <= 6 ? "Parry" : "Shield");
                st.subPhase = 0;
            } else if (in.status == game::kStatusSpecialHi || in.status == kFteStYoshiEggLand) {
                if (st.subPhase != 2) { st.subPhase = 2; st.auxFrame = in.frame; }
            } else if (st.subPhase == 2) {
                const int cf = math::maxi(1, static_cast<int>(in.frame - st.auxFrame));
                if ((in.status == game::kStatusFall || in.status == game::kStatusJumpAerial || in.status == game::kStatusAttackAir) && cf <= 30) {
                    fteEmitFrame(ev, cf <= 18 ? kFtTechGradeEmerald : kFtTechGradeGold, "Egg Ledge-Cancel", cf, "Cancel");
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
                if (tf <= 4) fteEmitFrame(ev, kFtTechGradeEmerald, "PSI Magnet", tf, "B-Rev");
                else fteEmit(ev, kFtTechGradeGold, "PSI Magnet", "Turnaround");
                return;
            }
        } else if (st.subPhase == 3) {
            if (fteIsJump(in.status)) {
                const int cf = math::maxi(1, static_cast<int>(in.frame - st.auxFrame));
                fteEmitFrame(ev, cf <= 3 ? kFtTechGradeEmerald : kFtTechGradeGold, "PSI Magnet", cf, "JC");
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
                if (aligned && distSq <= reach * reach) fteEmit(ev, kFtTechGradeEmerald, "PKT2", "Sweetspot");
                else if (dot > 0.0f && distSq <= (reach + 14.0f) * (reach + 14.0f))
                    fteEmit(ev, kFtTechGradeGold, "PKT2", vy > ly ? "High Angle" : "Off-Angle");
                else fteEmit(ev, kFtTechGradeRed, "PKT2", dot <= 0.0f ? "Wrong Way" : "Short");
            } else {
                fteEmit(ev, in.vy > 0.0f ? kFtTechGradeEmerald : kFtTechGradeGold, "PKT2", in.vy > 0.0f ? "Sweet Angle" : "Low Angle");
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
                fteEmitGraded(ev, "Withdraw JC", math::maxi(1, static_cast<int>(in.frame - st.auxFrame)), 2, 4);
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
            if (in.status == game::kStatusJumpSquat) { st.phase = 2; st.auxCounter = static_cast<u8>(math::clampi(tf, 1, 255)); return; }
            if ((in.status >= game::kStatusAttackS3 && in.status <= game::kStatusAttackHi4)
                || in.status == game::kStatusCatch || in.status == game::kStatusCatchDash || in.status == game::kStatusCatchTurn) {
                if (avx >= 1.15f) {
                    const int pct = math::clampi(static_cast<int>((avx * 100.0f) / 1.45f + 0.5f), 0, 199);
                    fteEmitPct(ev, pct >= 95 ? kFtTechGradeEmerald : kFtTechGradeGold, "Hydroplane", pct, "% Speed");
                } else {
                    fteEmitGraded(ev, "Shellshift", tf, 2, 12);
                }
                st.phase = 0;
                return;
            }
            if (in.status == game::kStatusGuardOn || in.status == game::kStatusGuard
                || in.status == game::kStatusAttack || in.status == game::kStatusAttackDash) {
                fteEmitGraded(ev, "Shellshift", tf, 2, 12);
            }
            st.phase = 0;
        } else if (st.phase == 2) {
            if (in.status == game::kStatusJump || in.status == game::kStatusFall) {
                const int pct = math::clampi(static_cast<int>((math::absf(in.vx) * 100.0f) / 2.00f + 0.5f), 0, 150);
                const u8 g = pct >= 90 ? static_cast<u8>(kFtTechGradeEmerald)
                                       : (pct >= 75 ? static_cast<u8>(kFtTechGradeGold) : static_cast<u8>(kFtTechGradeRed));
                fteEmitPct(ev, g, "Slingjump", pct, "% Carry");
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
                fteEmit(ev, kFtTechGradeEmerald, "SWD", "f41/42 Perfect");
            }
            return;
        } else if (st.phase == 1) {
            if ((st.flags & 4u) == 0u) {
                if (math::absf(in.vx) >= 2.80f) fteEmit(ev, kFtTechGradeEmerald, "SWD", "f41/42 Perfect");
                else if ((st.flags & 2u) != 0u) fteEmit(ev, kFtTechGradeRed, "SWD", "Late Reversal");
                else if (st.dirSign != 0 && (st.flags & 1u) == 0u) fteEmit(ev, kFtTechGradeRed, "SWD", "Early / No Rev");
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
                fteEmit(ev, tipper ? kFtTechGradeEmerald : kFtTechGradeGold, "Zair", tipper ? "Tipper" : "Inner");
            }
        } else if (st.subPhase == 1) {
            if ((st.flags & 8u) == 0u && (in.status == game::kStatusLanding || in.status == game::kStatusLandingAttackAir)) {
                fteEmit(ev, kFtTechGradeRed, "Zair", "20f Lag");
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
                    fteEmit(ev, sweet ? kFtTechGradeEmerald : kFtTechGradeGold, "Solarbeam", sweet ? "Sweetspot" : "Sourspot");
                    st.prevWorkFloat = in.workFloat;
                    return;
                }
            } else if (st.subPhase == 1) {
                if ((st.flags & 1u) == 0u) fteEmit(ev, kFtTechGradeRed, "Solarbeam", "Whiff");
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
                const char* base = (in.ftKind == kFtEvalDiddy) ? "Banana AGT" : (in.ftKind == kFtEvalRob ? "Gyro AGT" : "Bomb AGT");
                char title[kFtTechTextLen];
                int p = fteCopy(title, 0, kFtTechTextLen, base);
                if (ch >= 2) { p = fteCopy(title, p, kFtTechTextLen, " x"); fteAppendInt(title, p, kFtTechTextLen, ch); }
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
                fteEmit(ev, kFtTechGradeEmerald, "Zair", "Hit");
                return;
            }
            if (in.status != game::kStatusAirLasso) st.flags &= ~2u;
            if (in.status == game::kStatusAirLassoHang) {
                if (st.phase != 2) { st.phase = 2; st.startFrame = in.frame; }
            } else if (in.status == game::kStatusAirLassoFailure && st.prevStatus != game::kStatusAirLassoFailure) {
                fteEmit(ev, kFtTechGradeRed, "Tether", "Failed");
                st.phase = 0;
            } else if (st.phase == 2) {
                const bool ok = (in.status == game::kStatusAirLassoRewind || in.status == game::kStatusCliffCatchMove
                                 || in.status == game::kStatusCliffCatch || in.status == game::kStatusJumpAerial
                                 || in.status == game::kStatusFall || in.status == game::kStatusAttackAir);
                if (ok) fteEmitGraded(ev, "Tether", math::maxi(1, static_cast<int>(in.frame - st.startFrame)), 4, 12, "Optimal");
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
                    fteEmitGraded(ev, "ASC", math::maxi(1, static_cast<int>(in.frame - st.startFrame)), 1, 3);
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
                if (fteIsJump(in.status)) fteEmitGraded(ev, "Quick Draw JC", math::maxi(1, static_cast<int>(in.frame - st.startFrame)), 2, 4);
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
                    fteEmit(ev, g, "Spinshot", g == kFtTechGradeEmerald ? "Optimal" : (g == kFtTechGradeGold ? "Good" : "Weak"));
                } else if (fteIsJump(in.status)) {
                    const int cf = math::maxi(1, static_cast<int>(in.frame - st.startFrame));
                    fteEmitFrame(ev, cf <= 2 ? kFtTechGradeEmerald : kFtTechGradeGold, "Spin Dash JC", cf, cf <= 2 ? "Perfect" : "Good");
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
                fteEmitGraded(ev, "Glide Cancel", math::maxi(1, static_cast<int>(in.frame - st.startFrame)), 2, 5);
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
                    fteEmitFrame(ev, wf <= 3 ? kFtTechGradeEmerald : kFtTechGradeGold, "Wall Climb", wf, wf <= 3 ? "Crisp" : "Climb");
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
                fteEmitGraded(ev, "Transform IASA", math::maxi(1, static_cast<int>(in.frame - st.auxFrame) + 1), 8, 10, "IASA");
            st.subPhase = 0;
            if (ev.fired) return;
        }
        if (!isSheik) return;
        if (in.status == game::kStatusSpecialN || in.status == kFteStSheikNeedleLoop) {
            if (st.phase != 1) { st.phase = 1; st.startFrame = in.frame; }
        } else if (st.phase == 1) {
            if (in.status == kFteStSheikNeedleCancel || in.status == game::kStatusEscapeF
                || in.status == game::kStatusEscapeB || fteIsJump(in.status) || in.status == game::kStatusEscapeAir) {
                fteEmitGraded(ev, "Needle Cancel", math::maxi(1, static_cast<int>(in.frame - st.startFrame)), 1, 3);
            } else if (in.status == kFteStSheikNeedleThrow) {
                fteEmit(ev, kFtTechGradeRed, "Needle Cancel", "Dropped Throw");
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
                fteEmit(ev, safe ? kFtTechGradeEmerald : kFtTechGradeRed, "Belay", safe ? "Linked" : "Out of Range");
            } else {
                fteEmit(ev, kFtTechGradeRed, "Belay", "Solo");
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
                if (hf <= 42) fteEmitFrame(ev, hf <= 24 ? kFtTechGradeEmerald : kFtTechGradeGold, "IC Handoff", hf, hf <= 24 ? "Tight" : "Valid");
            }
            st.subPhase = nextPhase;
            st.auxFrame = in.frame;
            if (ev.fired) return;
        } else if (!selfGrab && !partGrab && st.auxFrame != kFtTechNoFrame && (in.frame - st.auxFrame) > 42) {
            st.subPhase = 0;
        }
        if (in.status != in.partnerStatus) {
            if (st.auxCounter < 255) st.auxCounter++;
            if (st.auxCounter > 6 && (st.flags & 2u) == 0u) { st.flags |= 2u; fteEmit(ev, kFtTechGradeEmerald, "IC Desync", "Active"); }
        } else {
            st.auxCounter = 0;
            st.flags &= ~2u;
        }
    }

    // 10. Classic Cast Sweetspot / Signature Table: Marth, Roy, Falcon, Puff, Luigi, Snake, G&W.
    TM_FTE_FN void fteEvalClassicSignature(FighterTechEvalState& st, const FighterTechEvalInput& in, FighterTechEvent& ev)
    {
        switch (in.ftKind) {
            case kFtEvalMarth:
            case kFtEvalRoy:
                if (in.hitDealt != 0 && fteIsAttackStatus(in.status)) {
                    const bool isMarth = (in.ftKind == kFtEvalMarth);
                    const bool sweet = (in.hitSweetspot != 0) || (in.hitDamage >= (isMarth ? 13.0f : 12.0f));
                    fteEmit(ev, sweet ? kFtTechGradeEmerald : kFtTechGradeGold,
                            isMarth ? "Marth Tipper" : "Roy Sweetspot",
                            sweet ? (isMarth ? "Tipper" : "Sweetspot") : "Sour");
                }
                break;
            case kFtEvalFalcon:
                if (in.hitDealt != 0 && in.status == game::kStatusAttackAir && in.motionKind == kFtTechMotAirF) {
                    const bool sweet = (in.hitSweetspot != 0) || (in.hitDamage >= 15.0f);
                    fteEmit(ev, sweet ? kFtTechGradeEmerald : kFtTechGradeRed, "Sweet Knee", sweet ? "Sweetspot" : "Sour Knee");
                }
                break;
            case kFtEvalJigglypuff:
                if (in.status == game::kStatusSpecialLw) {
                    if (st.phase != 1) { st.phase = 1; st.flags &= ~1u; }
                    if (in.hitDealt != 0 && (st.flags & 1u) == 0u) { st.flags |= 1u; fteEmit(ev, kFtTechGradeEmerald, "Rest", "Hit"); }
                } else if (st.phase == 1) {
                    if ((st.flags & 1u) == 0u) fteEmit(ev, kFtTechGradeRed, "Rest", "Whiff");
                    st.phase = 0;
                    st.flags &= ~1u;
                }
                break;
            case kFtEvalLuigi:
                if (in.status == kFteStLuigiMisfireLaunch && st.prevStatus != kFteStLuigiMisfireLaunch
                    && (in.workInt >= 7 || in.workBit != 0 || in.hitDamage >= 25.0f)) {
                    fteEmit(ev, kFtTechGradeEmerald, "Misfire", "Triggered");
                    return;
                }
                if (in.status == game::kStatusSpecialHi && in.hitDealt != 0) {
                    const bool sweet = (in.hitSweetspot != 0) || (in.hitDamage >= 18.0f);
                    fteEmit(ev, sweet ? kFtTechGradeEmerald : kFtTechGradeRed, "Up-B Sweet", sweet ? "Sweetspot" : "Sour");
                }
                break;
            case kFtEvalSnake:
                if (in.status == game::kStatusSpecialHi || in.status == kFteStSnakeCypherHang) {
                    if (st.phase != 1) { st.phase = 1; st.startFrame = in.frame; }
                } else if (st.phase == 1) {
                    if (in.status == kFteStSnakeCypherCut || in.status == game::kStatusAttackAir
                        || in.status == game::kStatusEscapeAir || in.status == game::kStatusJumpAerial) {
                        const int cf = math::maxi(1, static_cast<int>(in.frame - st.startFrame));
                        fteEmitFrame(ev, cf <= 4 ? kFtTechGradeEmerald : kFtTechGradeGold, "Cypher Cancel", cf, "Cancel");
                    }
                    st.phase = 0;
                }
                break;
            case kFtEvalGameWatch:
                if (in.status == game::kStatusSpecialS) {
                    if (st.phase != 1) {
                        st.phase = 1;
                        st.flags &= ~1u;
                        if (in.workInt == 8) { st.flags |= 1u; fteEmit(ev, kFtTechGradeEmerald, "Judge 9", "9 Hammer"); }
                        else if (in.workInt == 0) { st.flags |= 1u; fteEmit(ev, kFtTechGradeRed, "Judge 1", "Self Hit"); }
                    } else if (in.hitDealt != 0 && (st.flags & 1u) == 0u && in.workInt >= 1 && in.workInt <= 7) {
                        st.flags |= 1u;
                        char d[kFtTechTextLen];
                        int p = fteCopy(d, 0, kFtTechTextLen, "Hit ");
                        fteAppendInt(d, p, kFtTechTextLen, static_cast<int>(in.workInt) + 1);
                        fteEmit(ev, kFtTechGradeGold, "Judge", d);
                    }
                } else { st.phase = 0; st.flags &= ~1u; }
                break;
            default:
                break;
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

        switch (in.ftKind) {
            case kFtEvalFox: case kFtEvalFalco: case kFtEvalWolf: fteEvalSpacie(st, in, ev); break;
            case kFtEvalPeach: case kFtEvalMewtwo: case kFtEvalGanondorf: fteEvalFloatHover(st, in, ev); break;
            case kFtEvalYoshi: case kFtEvalNess: case kFtEvalLucas: fteEvalDjcPsi(st, in, ev); break;
            case kFtEvalSquirtle: fteEvalSquirtle(st, in, ev); break;
            case kFtEvalSamus: fteEvalSamus(st, in, ev); break;
            case kFtEvalIvysaur: case kFtEvalZss: case kFtEvalLink:
            case kFtEvalToonLink: case kFtEvalDiddy: case kFtEvalRob: fteEvalTetherAgt(st, in, ev); break;
            case kFtEvalLucario: case kFtEvalIke: case kFtEvalSonic:
            case kFtEvalCharizard: case kFtEvalMetaKnight: case kFtEvalPit: case kFtEvalKnuckles:
                fteEvalCancelMobility(st, in, ev); break;
            case kFtEvalZelda: case kFtEvalSheik: fteEvalZeldaSheik(st, in, ev); break;
            case kFtEvalPopo: case kFtEvalNana: fteEvalIceClimbers(st, in, ev); break;
            default: fteEvalClassicSignature(st, in, ev); break;
        }
        st.prevStatus = in.status;
        return ev;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
#undef TM_FTE_FN
}
}
