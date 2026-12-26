#pragma once

#include <string.h>
#include <types.h>

#ifdef TM_MODULE_EXTRA
#include "extra/menu_descriptions.h"
#endif
#include "extra/fighter_tech_eval.h"
#include "extra/wolf_flash_core.h"
#include "shared/game/status_ids.h"
#include "shared/math_util.h"

// Pure host-testable Fighter-Specific Tech visual overlay core
// covering all 45 playable Project+ 3.2.1b fighters across 5 shared GX
// primitives (P1 3D Ray, P2 3D Reach/Link, P3 3D Blast/Contact Ring,
// P4 Monochrome Crown Bar/Pips/Olimar Lineup, P5 Peripheral Window/Armor Ring).
// Zero Brawl headers; compiles identically on MWCC 4.2 (Wii) and host tests.
namespace tm {
namespace extra {
    enum TechOverlayColorKind {
        kFtoColBeam = 0, // Primary guide cyan/ice-aqua (CVD via kStateColorGalint)
        kFtoColGood = 1, // Ready / sweetspot / in-range (CVD via kGradeGood)
        kFtoColOkay = 2, // Arming / warning / mid / armor (CVD via kGradeOkay)
        kFtoColBad = 3,  // Self-danger / out-of-range / whiff (CVD via kGradeBad)
        kFtoColGrab = 4, // Tether / grab reach (CVD via kStateColorGrab)
        kFtoColStun = 5  // Stamina / fuel / charge (CVD via kStateColorStun)
    };

    enum TechCrownKind {
        kFtoCrownNone = 0,
        kFtoCrownDrain = 1,
        kFtoCrownPips = 2,
        kFtoCrownOlimar = 3
    };

    enum TechReachKind {
        kFtoReachNone = 0,
        kFtoReachArc = 1,
        kFtoReachFloorTicks = 2,
        kFtoReachLink = 3,
        kFtoReachBox = 4
    };

    // Verified P+ 3.2.1b geometry & window constants (Fit*.pac / FT_*.REL).
    static const float kFtoIcSyncRange = 30.0f;
    static const float kFtoIcBelayRange = 70.0f;    // ft_iceclimber.rel sec[1]+0x14080, FitPopo.pac @0x34644
    static const float kFtoLinkTetherRange = 28.0f;
    static const float kFtoTLinkTetherRange = 24.0f;
    static const float kFtoSamusZairRange = 26.0f;
    static const float kFtoPuffRestRadius = 1.95f;
    static const float kFtoPuffSingRadius = 15.0f;
    static const float kFtoSnakeC4Radius = 14.0f;   // FitSnake.pac wnSnakeC4 SubMain 5 Explosion
    static const float kFtoLinkBombRadius = 7.2f;   // ItmLink00Param.pac SubMain 4 Born
    static const float kFtoTLinkBombRadius = 8.2f;  // ItmToonLink00Param.pac SubMain 4 Born
    static const float kFtoBombFuseMax = 300.0f;    // LA-Basic[11] Int_Counter max (flashes < 96)
    static const float kFtoZeldaMineRadius = 9.1f;  // FitZelda.pac wnZeldaDein @0x2CB94 Size=9.1
    static const float kFtoFoxSideBGnd = 58.87f;    // FitFoxMotionEtc TransN.Z * 1.045 (3 lengths)
    static const float kFtoFoxSideBAir = 87.67f;    // +28.80u SpecialAirSEnd slide (4 lengths)
    static const float kFtoFalcoSideBGnd = 52.71f;  // FitFalcoMotionEtc TransN.Z * 1.05 (3 lengths)
    static const float kFtoFalcoSideBAir = 81.51f;  // +28.80u SpecialAirSEnd slide (4 lengths)
    static const float kFtoMewtwoTpDist = 55.0f;    // FitMewtwo.pac 5.0 u/f * 11f SpecialHiMove
    static const float kFtoZeldaTpDist = 84.0f;     // FT_ZELDA.REL 0xE5D0: (2.0 + 2.2) u/f * 20f IC-Basic[24004]
    static const float kFtoSheikTpDist = 42.5f;     // FitSheik.pac (0.625 + 1.5) u/f * 20f IC-Basic[24006]
    static const float kFtoMkCapeDist = 44.0f;
    static const float kFtoPikaZipDist = 49.5f;     // ft_pikachu.rel 0xEE90: (5.9 + 4.0) u/f * 5f IC-Basic[24003]
    static const float kFtoPkt2RayLen = 46.0f;

    struct TechRayGuide {
        bool active;
        u8 colKind;
        u8 tickCount;
        u8 hasLip;
        u8 arcCount; // 0 = straight line (ox,oy)->(ex,ey); >=2 = curved polyline arcX/Y[0..arcCount-1]
        float ox, oy, ex, ey, endR;
        float tickFrac[4];
        float lipX0, lipX1, lipY;
        float arcX[9];
        float arcY[9];
    };

    struct TechReachGuide {
        u8 kind, colKind, colKind2, hasLink;
        float cx, cy, r1, r2, lrSign, angStartDeg, angSpanDeg;
        float linkX0, linkY0, linkX1, linkY1;
        u8 linkColKind;
        u8 hasPartnerTick;
        float partnerTickX;
    };

    struct TechBlastRing {
        bool active;
        u8 colKind, selfDanger, fadeAlpha255;
        float cx, cy, radius;
        u8 extraCount;
        float extraX[2];
        float extraY[2];
    };

    struct TechCrownBar {
        u8 kind, colKind, pipTotal, pipFilled;
        float ratio, seamLo, seamHi;
        u8 seamColKind;
        u8 oliColor[4];
        u8 oliMaturity[4];
    };

    struct TechPulseRing {
        bool active;
        u8 colKind, framesLeft, totalFrames;
        float cx, cy, startR, endR;
    };

    struct FighterTechOverlayFrame {
        bool hasWolf, wolfShowActive, wolfShowAim, hasOpp;
        float oppX, oppY;
        TechRayGuide ray;
        TechReachGuide reach;
        TechBlastRing ring;
        TechCrownBar crown;
        TechPulseRing pulse;
    };

    struct FighterTechOverlayInput {
        bool valid, outOfPlay, airborne, offstage, isSopo, hasArmor, hitDealt, shieldHit;
        bool wolfAlwaysLegacy, overlayOn, hasBodyCenter, hasFloor, partnerAirborne;
        int ftKind;
        s16 status, prevStatus, motionKind;
        float animFrame, x, y, bodyCx, bodyCy, vx, vy, lrSign, stickX, stickY, hitDamage;
        float floorLeftX, floorRightX;
        s32 workInt0, workInt1;
        float workFloat0, workFloat1;
        u8 workBit0, workBit1;
        bool hasOpp;
        float oppX, oppY;
        bool hasPartner;
        float partnerX, partnerY;
        bool hasArticle;
        u8 extraArtCount;
        float artX, artY, artTimer, artMaxTimer;
        float extraArtX[2], extraArtY[2];
        bool hasPlatform;
        float platX0, platX1, platY;
        u8 oliCount;
        u8 oliColor[4];
        u8 oliMaturity[4];
    };

    struct FighterTechOverlaySlot {
        s16 lastFtKind, lastStatus;
        u8 pulseFrames, pulseTotal, pulseColKind;
        u8 contactFrames, contactTotal, contactColKind;
        u8 wallClingFrames, ivyTethersLeft, prevWorkBit0, restHitLatched;
        float contactX, contactY, contactR;
        WolfFlashSlot wolf;
    };

#ifdef __MWERKS__
#define TM_FTO_FN static
#else
#define TM_FTO_FN static inline
#endif

#ifndef TM_MODULE_EXTRA
    // Compressed into kDescComp on Wii via scripts/gen_menu_descriptions.py (kExtraStrTechOverlay).
    static const char kTechOverlayDescs[] =
        "Show fighter-specific visual guides for your active character.\0"
        "Mario: Up-B wall-jump timing ring.\0"
        "DK: Heavy armor ring during armored moves.\0"
        "Link: Clawshot reach arc and Bomb blast ring.\0"
        "Samus: Super Wavedash f41-42 bar and Zair reach arc.\0"
        "Yoshi: Double-jump armor ring and f19 egg-release cue.\0"
        "Kirby: Cutter Dash and slide cancel window ring.\0"
        "Fox: Illusion path and shorten length ticks.\0"
        "Pikachu: Quick Attack zip ray and 7f cancel ring.\0"
        "Luigi: Cyclone lift bar and Misfire prime ring.\0"
        "Falcon: Gentleman window bar and sweetspot Knee ring.\0"
        "Ness: Live PK Thunder 2 launch angle ray.\0"
        "Bowser: Heavy armor ring during armored moves.\0"
        "Peach: Overhead 150f Float duration bar.\0"
        "Zelda: Farore teleport ray, edge lip, and Din's Mine rings.\0"
        "Sheik: Vanish teleport ray and platform edge-slide lip.\0"
        "Ice Climbers: 30u ledge throw ticks, sync rails, and Belay link.\0"
        "Marth: Tipper contact ring on sword hits.\0"
        "G&W: Up-B f30 window and Bucket Brake timing ring.\0"
        "Falco: Phantasm path and shorten length ticks.\0"
        "Ganondorf: Overhead 80f Dead Man's Float bar.\0"
        "Wario: Shoulder Bash and Dair bounce window rings.\0"
        "Meta Knight: Dimensional Cape ray and f6 IDC ring.\0"
        "Pit: Overhead 75f Glide fuel bar and Glide Cancel ring.\0"
        "ZSS: Zair, Side-B, and Up-B tether ledge-grab boxes.\0"
        "Olimar: 4-slot Pikmin lineup order and maturity markers.\0"
        "Lucas: Live PKT2 aim ray and Rope Snake tether box.\0"
        "Diddy Kong: Frame-9 Popgun cancel window ring.\0"
        "Charizard: Midair jump pips, Glide fuel bar, and cancel ring.\0"
        "Squirtle: Shellshift and Withdraw cancel window rings.\0"
        "Ivysaur: Vine Whip tether box and 2-pip tether budget.\0"
        "Dedede: Super Jump cancel and ledge pocket arc.\0"
        "Lucario: Aura pips plus ASC and Double Team cancel rings.\0"
        "Ike: Quick Draw f2 jump-cancel and full-charge rings.\0"
        "R.O.B.: Overhead 3-pip Air Boost meter.\0"
        "Jigglypuff: Rest sweetspot ring and Sing range ring.\0"
        "Mewtwo: 60f Hover bar, Teleport ray, and edge-slide lip.\0"
        "Roy: Hilt sweetspot ring and Double-Edge Dance link pulse.\0"
        "Toon Link: Hookshot reach arc and Bomb blast ring.\0"
        "Wolf: Flash angle beam, shorten ticks, sweetspot, and ghost.\0"
        "Knuckles: 180f Wall-Climb bar and Glide Cancel ring.\0"
        "Snake: Live C4 blast ring and 6-pip offstage Cypher bar.\0"
        "Sonic: Overhead Spinshot speed bar.\0"
        "Giga Bowser: Heavy armor ring during armored moves.\0"
        "Wario-Man: Shoulder Bash and Dair bounce window rings.\0"
        "Solo Popo: Sync and Belay guides require Nana.\0";
#endif

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    TM_FTO_FN void fighterTechOverlayResetSlot(FighterTechOverlaySlot& s)
    {
        memset(&s, 0, sizeof(s));
        s.lastFtKind = -1;
        s.lastStatus = -1;
        s.ivyTethersLeft = 3u;
        wolfFlashResetSlot(s.wolf);
    }

    TM_FTO_FN u8 fighterTechOverlayDescIdx(int ftKind, bool isSopo)
    {
        if (ftKind == kFtEvalPopo && isSopo) return 45u;
        static const u8 kIdx[50] = {
             1,  2,  3,  4,  5,  6,  7,  8,  9, 10,
            11, 12, 13, 14, 15, 16, 16, 17, 18, 19,
            20, 21, 22, 23, 24, 25, 26, 27,  0, 28,
            29, 30, 31, 32, 33, 34,  0, 35, 36, 37,
             0, 38,  0,  0, 39, 40, 41, 42, 43, 44
        };
        return (ftKind >= 0 && ftKind < 50) ? kIdx[ftKind] : 0u;
    }

    TM_FTO_FN const char* fighterTechOverlayDesc(int ftKind, bool isSopo)
    {
        u8 idx = fighterTechOverlayDescIdx(ftKind, isSopo);
#ifdef TM_MODULE_EXTRA
        return extraString(kExtraStrTechOverlay, idx);
#else
        const char* p = kTechOverlayDescs;
        for (u8 n = idx; n > 0u; n--) { while (*p++ != '\0') {} }
        return p;
#endif
    }

    TM_FTO_FN void ftoAimDir(float stickX, float stickY, float lrSign, float defX, float defY,
                             float& outDx, float& outDy)
    {
        float magSq = stickX * stickX + stickY * stickY;
        if (magSq >= 0.0625f)
        {
            float inv = 1.0f / wolfSqrtf(magSq);
            outDx = stickX * inv;
            outDy = stickY * inv;
            return;
        }
        outDx = defX * lrSign;
        outDy = defY;
    }

    TM_FTO_FN void ftoConsiderRayLip(TechRayGuide& ray, float leftX, float rightX, float platY, float& bestD2)
    {
        float dy = ray.ey - platY;
        if (dy < 0.0f) dy = -dy;
        if (dy > 6.0f || ray.ex < leftX - 4.0f || ray.ex > rightX + 4.0f) return;
        float cx = ray.ex < leftX ? leftX : (ray.ex > rightX ? rightX : ray.ex);
        float dx = ray.ex - cx;
        float d2 = dx * dx + dy * dy;
        if (d2 < bestD2)
        {
            bestD2 = d2;
            ray.hasLip = 1u;
            ray.lipX0 = leftX;
            ray.lipX1 = rightX;
            ray.lipY = platY;
        }
    }

    TM_FTO_FN void ftoSetPulse(FighterTechOverlaySlot& s, u8 colKind, u8 frames)
    {
        s.pulseColKind = colKind;
        s.pulseFrames = frames;
        s.pulseTotal = frames;
    }

    TM_FTO_FN void ftoSetContact(FighterTechOverlaySlot& s, float x, float y, float r, u8 colKind, u8 frames)
    {
        s.contactX = x;
        s.contactY = y;
        s.contactR = r;
        s.contactColKind = colKind;
        s.contactFrames = frames;
        s.contactTotal = frames;
    }

    TM_FTO_FN void ftoSetBox(TechReachGuide& r, float xA, float xB, float y0, float y1, u8 colKind)
    {
        r.kind = kFtoReachBox;
        r.colKind = colKind;
        r.r1 = xA < xB ? xA : xB;
        r.r2 = xA < xB ? xB : xA;
        r.angStartDeg = y0;
        r.angSpanDeg = y1;
    }

    TM_FTO_FN void ftoSetPips(TechCrownBar& c, u8 total, int filled, u8 colKind)
    {
        if (filled < 0) filled = 0;
        if (filled > static_cast<int>(total)) filled = static_cast<int>(total);
        c.kind = kFtoCrownPips;
        c.colKind = colKind;
        c.pipTotal = total;
        c.pipFilled = static_cast<u8>(filled);
    }

    TM_FTO_FN void ftoSetRay(TechRayGuide& r, float ox, float oy, float ex, float ey, float endR, u8 colKind)
    {
        r.active = true;
        r.colKind = colKind;
        r.ox = ox;
        r.oy = oy;
        r.ex = ex;
        r.ey = ey;
        r.endR = endR;
    }

    TM_FTO_FN void ftoSetRing(TechBlastRing& r, float cx, float cy, float rad, u8 colKind, u8 alpha)
    {
        r.active = true;
        r.cx = cx;
        r.cy = cy;
        r.radius = rad;
        r.colKind = colKind;
        r.fadeAlpha255 = alpha;
    }

    TM_FTO_FN void ftoSetDrain(TechCrownBar& c, float ratio, u8 colKind)
    {
        c.kind = kFtoCrownDrain;
        c.colKind = colKind;
        c.ratio = math::clampf(ratio, 0.0f, 1.0f);
    }

    TM_FTO_FN void ftoStepWolf(FighterTechOverlaySlot& s, const FighterTechOverlayInput& in,
                               FighterTechOverlayFrame& out)
    {
        WolfFlashFrameInput wi;
        memset(&wi, 0, sizeof(wi));
        wi.valid = in.valid;
        wi.outOfPlay = in.outOfPlay;
        wi.status = in.status;
        wi.phase = in.workInt0;
        wi.x = in.x;
        wi.y = in.y;
        wi.lrSign = in.lrSign;
        wi.stickY = in.stickY;
        wi.mulX = in.workFloat0;
        wi.mulY = in.workFloat1;
        wi.sweetHit = in.workBit0 != 0u;
        wi.hasOpp = in.hasOpp;
        wi.oppX = in.oppX;
        wi.oppY = in.oppY;
        stepWolfFlashSlot(s.wolf, wi);
        bool inFlash = in.status == kWolfFlashStatus;
        out.wolfShowActive = inFlash && s.wolf.lastPhase < 2;
        out.wolfShowAim = !inFlash && in.wolfAlwaysLegacy;
        out.hasWolf = s.wolf.ghost.active || out.wolfShowActive || out.wolfShowAim;
    }

    TM_FTO_FN void ftoEvalTables(FighterTechOverlaySlot& s, const FighterTechOverlayInput& in,
                                 FighterTechOverlayFrame& out, float chestX, float chestY, bool stChanged)
    {
        const int ft = in.ftKind;
        const s16 st = in.status;

        // Table 1: Teleport / Cape / Quick Attack aim rays (P1).
        {
            struct RaySpec { u8 ft, col, checkLip, defHoriz; s16 st0, st1; float dist, endR; };
            static const RaySpec kRays[5] = {
                {kFtEvalMewtwo,    kFtoColBeam, 1, 0, game::kStatusSpecialHi, kFteStMewtwoTpMove, kFtoMewtwoTpDist, 4.2f},
                {kFtEvalZelda,     kFtoColBeam, 1, 0, game::kStatusSpecialHi, 0x119,              kFtoZeldaTpDist,  4.2f},
                {kFtEvalSheik,     kFtoColBeam, 1, 0, game::kStatusSpecialHi, 0x11C,              kFtoSheikTpDist,  4.2f},
                {kFtEvalMetaKnight,kFtoColBeam, 1, 1, game::kStatusSpecialLw, -1,                 kFtoMkCapeDist,   4.2f},
                {kFtEvalPikachu,   kFtoColOkay, 0, 0, game::kStatusSpecialHi, 0x117,              kFtoPikaZipDist,  3.0f}
            };
            for (int i = 0; i < 5; i++)
            {
                const RaySpec& rs = kRays[i];
                if (ft == static_cast<int>(rs.ft) && (st == rs.st0 || (rs.st1 >= 0 && st == rs.st1)))
                {
                    float dx = 0.0f, dy = 1.0f;
                    ftoAimDir(in.stickX, in.stickY, in.lrSign, rs.defHoriz ? 1.0f : 0.0f, rs.defHoriz ? 0.0f : 1.0f, dx, dy);
                    ftoSetRay(out.ray, chestX, chestY, chestX + dx * rs.dist, chestY + dy * rs.dist, rs.endR, rs.col);
                    if (rs.checkLip != 0u)
                    {
                        if (in.hasPlatform)
                        {
                            float bestD2 = 1.0e12f;
                            ftoConsiderRayLip(out.ray, in.platX0, in.platX1, in.platY, bestD2);
                        }
                        else
                        {
                            out.ray.hasLip = 2u; // caller resolves closest stage platform to (ex, ey)
                        }
                    }
                    break;
                }
            }
        }

        // Table 2: Reach arcs (P2: Link, Toon Link, Samus, Puff Sing, Dedede).
        {
            struct ArcSpec { u8 ft, col1, col2, allowOffstage; s16 st0, st1, mot; float r1, r2, a0, span; };
            static const ArcSpec kArcs[5] = {
                {kFtEvalLink,       kFtoColGrab, 0,           1, game::kStatusAirLasso, game::kStatusAirLassoHang, -1, kFtoLinkTetherRange, 0.0f, -10.0f, 55.0f},
                {kFtEvalToonLink,   kFtoColGrab, 0,           1, game::kStatusAirLasso, game::kStatusAirLassoHang, -1, kFtoTLinkTetherRange, 0.0f, -10.0f, 55.0f},
                {kFtEvalSamus,      kFtoColBeam, 0,           0, game::kStatusAirLasso, -1, kFteStSamusSubAirCatch, kFtoSamusZairRange, 0.0f, -12.0f, 32.0f},
                {kFtEvalJigglypuff, kFtoColGrab, 0,           0, game::kStatusSpecialHi, -1, -1, kFtoPuffSingRadius, 0.0f, 0.0f, 360.0f},
                {kFtEvalDedede,     kFtoColBeam, 0,           0, kFteStDededeSuperJumpRise, kFteStDededeSuperJumpCancel, -1, 16.0f, 0.0f, -30.0f, 120.0f}
            };
            for (int i = 0; i < 5; i++)
            {
                const ArcSpec& a = kArcs[i];
                if (ft != static_cast<int>(a.ft)) continue;
                bool hit = (st == a.st0) || (a.st1 >= 0 && st == a.st1)
                           || (a.mot >= 0 && in.motionKind == a.mot)
                           || (a.allowOffstage != 0u && in.offstage && in.airborne);
                if (hit)
                {
                    out.reach.kind = kFtoReachArc;
                    out.reach.colKind = (ft == kFtEvalDedede && st == kFteStDededeSuperJumpCancel) ? kFtoColGood : a.col1;
                    out.reach.colKind2 = a.col2;
                    out.reach.cx = chestX;
                    out.reach.cy = chestY;
                    out.reach.r1 = a.r1;
                    out.reach.r2 = a.r2;
                    out.reach.lrSign = in.lrSign;
                    out.reach.angStartDeg = a.a0;
                    out.reach.angSpanDeg = a.span;
                }
                break;
            }
        }

        // Table 3: Crown drain bars (P4: Peach, Mewtwo, Pit, Knuckles, Charizard, Falcon, Luigi, Ganon).
        // mode: 0=i0/max, 1=f0/max, 2=1-anim/max, 3=1-i0/max, 4=(180-cling)/180
        {
            struct DrainSpec { u8 ft, col, mode, flags; s16 st0, st1; float invMax; };
            // flags: bit0=airOnly, bit1=needBit0, bit2=needPosInt0
            static const DrainSpec kDrains[8] = {
                {kFtEvalPeach,     kFtoColBeam, 0, 0, kFteStPeachFloat,        -1,                   1.0f / 150.0f},
                {kFtEvalMewtwo,    kFtoColBeam, 0, 4, kFteStMewtwoHover,       -1,                   1.0f / 60.0f},
                {kFtEvalPit,       kFtoColBeam, 1, 0, game::kStatusGlideStart, game::kStatusGlide,   1.0f / 75.0f},
                {kFtEvalKnuckles,  kFtoColStun, 4, 0, kFteStKnucklesWallCling, -1,                   1.0f / 180.0f},
                {kFtEvalCharizard, kFtoColStun, 2, 0, game::kStatusGlideStart, game::kStatusGlide,   1.0f / 180.0f},
                {kFtEvalFalcon,    kFtoColBeam, 0, 4, game::kStatusAttack,     -1,                   1.0f / 23.0f},
                {kFtEvalLuigi,     kFtoColGood, 2, 1, game::kStatusSpecialLw,  -1,                   1.0f / 42.0f},
                {kFtEvalGanondorf, kFtoColGrab, 3, 1, game::kStatusSpecialN,   -1,                   1.0f / 80.0f}
            };
            for (int i = 0; i < 8; i++)
            {
                const DrainSpec& d = kDrains[i];
                if (ft != static_cast<int>(d.ft)) continue;
                if (st != d.st0 && (d.st1 < 0 || st != d.st1)) continue;
                if ((d.flags & 1u) != 0u && !in.airborne) continue;
                if ((d.flags & 2u) != 0u && in.workBit0 == 0u) continue;
                if ((d.flags & 4u) != 0u && in.workInt0 <= 0) continue;
                float r = 0.0f;
                u8 col = d.col;
                if (d.mode == 0u) r = static_cast<float>(in.workInt0) * d.invMax;
                else if (d.mode == 1u) r = in.workFloat0 * d.invMax;
                else if (d.mode == 2u) r = 1.0f - in.animFrame * d.invMax;
                else if (d.mode == 3u) r = 1.0f - static_cast<float>(in.workInt0 > 0 ? in.workInt0 : 0) * d.invMax;
                else { float rem = static_cast<float>(180u - s.wallClingFrames); r = rem * d.invMax; if (rem <= 45.0f) col = kFtoColBad; }
                if (ft == kFtEvalLuigi && in.workBit1 != 0u) col = kFtoColOkay;
                else if (ft == kFtEvalFalcon && in.workInt0 >= 23) col = kFtoColGood;
                else if (ft == kFtEvalGanondorf && in.workInt0 >= 36) col = kFtoColOkay;
                ftoSetDrain(out.crown, r, col);
                break;
            }
        }

        // Table 4: Frame-window, bit-gated & edge-transition pulse cues (P5).
        {
            struct WinPulse { u8 ft, col, dur, kind; s16 id; u8 fLo, fHi; };
            // kind: 0=st+frame, 1=mot+frame, 2=st+bit0(idle), 3=st+bit1(idle),
            //       4=stChanged&&st==id, 5=stChanged&&prev==id&&(st==fLo||st==fHi)
            static const WinPulse kWin[28] = {
                {kFtEvalYoshi,      kFtoColGood, 6, 0, game::kStatusSpecialHi,     19, 20},
                {kFtEvalKirby,      kFtoColGood, 6, 0, kFteStKirbyCutterDash,      22, 25},
                {kFtEvalKirby,      kFtoColGood, 6, 1, kFteStKirbySubSlideHit,     20, 23},
                {kFtEvalDiddy,      kFtoColGood, 5, 0, kFteStDiddyPopgunAir,        9, 10},
                {kFtEvalIke,        kFtoColGood, 6, 0, kFteStIkeQdDash,             2,  3},
                {kFtEvalGameWatch,  kFtoColGood, 6, 0, game::kStatusSpecialHi,     29, 31},
                {kFtEvalRoy,        kFtoColOkay, 5, 0, game::kStatusSpecialS,       6,  8},
                {kFtEvalRoy,        kFtoColOkay, 5, 0, 0x11B,                      13, 17},
                {kFtEvalWario,      kFtoColGood, 7, 1, kFteStWarioSubDairBounce,   23, 25},
                {kFtEvalWarioMan,   kFtoColGood, 7, 1, kFteStWarioSubDairBounce,   11, 13},
                {kFtEvalMario,      kFtoColGood, 5, 2, game::kStatusSpecialHi,      0,  0},
                {kFtEvalPikachu,    kFtoColGood, 7, 2, kFteStPikachuQacEnd,         0,  0},
                {kFtEvalIke,        kFtoColOkay, 6, 3, kFteStIkeQdStart,            0,  0},
                {kFtEvalLucario,    kFtoColGood, 7, 4, kFteStLucarioAscCancel,      0,  0},
                {kFtEvalLucario,    kFtoColBad,  7, 4, kFteStLucarioChargeMax,      0,  0},
                {kFtEvalGameWatch,  kFtoColGood, 6, 4, kFteStGnwBucketBrake,        0,  0},
                {kFtEvalWario,      kFtoColGood, 7, 4, kFteStWarioShoulderBash,     0,  0},
                {kFtEvalWario,      kFtoColGood, 7, 4, kFteStWarioShoulderJc,       0,  0},
                {kFtEvalWarioMan,   kFtoColGood, 7, 4, kFteStWarioShoulderBash,     0,  0},
                {kFtEvalWarioMan,   kFtoColGood, 7, 4, kFteStWarioShoulderJc,       0,  0},
                {kFtEvalSquirtle,   kFtoColBeam, 5, 4, game::kStatusTurnRun,        0,  0},
                {kFtEvalSquirtle,   kFtoColGood, 6, 4, kFteStSquirtleWithdraw,      0,  0},
                {kFtEvalSquirtle,   kFtoColGood, 6, 5, kFteStSquirtleWithdraw,      game::kStatusJumpSquat, game::kStatusJump},
                {kFtEvalSquirtle,   kFtoColGood, 6, 5, kFteStSquirtleWithdraw,      game::kStatusJumpAerial, game::kStatusJumpAerial},
                {kFtEvalLucario,    kFtoColOkay, 6, 5, game::kStatusSpecialLw,      game::kStatusAttackAir, game::kStatusJumpSquat},
                {kFtEvalKnuckles,   kFtoColGood, 7, 4, kFteStKnucklesGlideCancelS,  0,  0},
                {kFtEvalKnuckles,   kFtoColGood, 7, 5, game::kStatusSpecialS,       game::kStatusAttackAir, game::kStatusJumpAerial},
                {kFtEvalKnuckles,   kFtoColGood, 7, 5, game::kStatusSpecialS,       game::kStatusWallJump, game::kStatusWallJump}
            };
            int af = static_cast<int>(in.animFrame + 0.5f);
            for (int i = 0; i < 28; i++)
            {
                const WinPulse& w = kWin[i];
                if (ft != static_cast<int>(w.ft)) continue;
                bool fire = false;
                if (w.kind == 0u) fire = (st == w.id && af >= static_cast<int>(w.fLo) && af <= static_cast<int>(w.fHi));
                else if (w.kind == 1u) fire = (in.motionKind == w.id && af >= static_cast<int>(w.fLo) && af <= static_cast<int>(w.fHi));
                else if (w.kind == 2u) fire = (st == w.id && in.workBit0 != 0u && s.pulseFrames == 0u);
                else if (w.kind == 3u) fire = (st == w.id && in.workBit1 != 0u && s.pulseFrames == 0u);
                else if (w.kind == 4u) fire = (stChanged && st == w.id);
                else fire = (stChanged && s.lastStatus == w.id
                             && (st == static_cast<s16>(w.fLo) || st == static_cast<s16>(w.fHi)));
                if (fire) ftoSetPulse(s, w.col, w.dur);
            }
            // Roy DED Hit 2 (FitRoy.pac @0xC4A0): status 0x11A with motionKind != 0x1B (SpecialNCrit), RA-Bit[17] f15..17.
            if (ft == kFtEvalRoy && st == 0x11A && in.motionKind != 0x1B && af >= 15 && af <= 17)
            {
                ftoSetPulse(s, kFtoColOkay, 5u);
            }
        }
    }

    TM_FTO_FN void stepFighterTechOverlay(FighterTechOverlaySlot& s, const FighterTechOverlayInput& in,
                                          FighterTechOverlayFrame& out)
    {
        memset(&out, 0, sizeof(out));
        out.hasOpp = in.hasOpp;
        out.oppX = in.oppX;
        out.oppY = in.oppY;

        if (!in.valid || in.outOfPlay || (!in.overlayOn && !in.wolfAlwaysLegacy))
        {
            if (s.lastFtKind != static_cast<s16>(in.ftKind) || in.outOfPlay) fighterTechOverlayResetSlot(s);
            return;
        }
        if (s.lastFtKind != static_cast<s16>(in.ftKind))
        {
            fighterTechOverlayResetSlot(s);
            s.lastFtKind = static_cast<s16>(in.ftKind);
        }
        if (s.pulseFrames > 0u) s.pulseFrames--;
        if (s.contactFrames > 0u) s.contactFrames--;

        const int ft = in.ftKind;
        const s16 st = in.status;
        const bool stChanged = (st != s.lastStatus);
        if (stChanged || st != game::kStatusSpecialLw)
        {
            s.restHitLatched = 0u;
        }
        const float chestX = in.hasBodyCenter ? in.bodyCx : in.x;
        const float chestY = in.hasBodyCenter ? in.bodyCy : (in.y + 6.5f);

        if (ft == kFtEvalWolf) { ftoStepWolf(s, in, out); s.lastStatus = st; return; }
        if (!in.overlayOn || (ft == kFtEvalPopo && in.isSopo)) { s.lastStatus = st; return; }

        if (ft == kFtEvalIvysaur)
        {
            int used = in.workInt0 < 0 ? 0 : (in.workInt0 > 3 ? 3 : in.workInt0);
            s.ivyTethersLeft = static_cast<u8>(3 - used);
        }
        if (ft == kFtEvalKnuckles || ft == kFtEvalSamus)
        {
            const bool active = (ft == kFtEvalKnuckles)
                                    ? (st == kFteStKnucklesWallCling)
                                    : (st == kFteStSamusBombGround
                                       || (s.wallClingFrames > 0u && st == kFteStSamusBombAir));
            const u8 cap = (ft == kFtEvalKnuckles) ? 180u : 60u;
            s.wallClingFrames = active ? static_cast<u8>(s.wallClingFrames < cap ? s.wallClingFrames + 1u : cap) : 0u;
        }

        ftoEvalTables(s, in, out, chestX, chestY, stChanged);

        // Armor ring (steady body-centered ring while armor is active; Yoshi leans forward in DJ).
        // Gate Bowser/Giga/DK out of idle & damage/hitstun so the ring strictly reflects live move armor.
        const bool inDmgState = (st >= game::kStatusDamage && st <= game::kStatusDamageFall)
                                || st == game::kStatusWait;
        if (((ft == kFtEvalBowser || ft == kFtEvalGigaBowser || ft == kFtEvalDonkeyKong)
             && in.hasArmor && !inDmgState)
            || (ft == kFtEvalYoshi && st == game::kStatusJumpAerial && in.hasArmor))
        {
            float baseR = (ft == kFtEvalYoshi) ? 8.8f : 10.0f;
            out.pulse.active = true;
            out.pulse.colKind = kFtoColOkay;
            out.pulse.framesLeft = 6u;
            out.pulse.totalFrames = 6u;
            out.pulse.cx = (ft == kFtEvalYoshi) ? (chestX + in.lrSign * 2.6f) : chestX;
            out.pulse.cy = chestY;
            out.pulse.startR = baseR;
            out.pulse.endR = baseR;
        }
        // Meta Knight Dimensional Cape f6 IDC unlock / emerge attack ring.
        if (ft == kFtEvalMetaKnight
            && ((st == game::kStatusSpecialLw && in.workInt0 == 6)
                || (stChanged && s.lastStatus == game::kStatusSpecialLw && st == 0x11B)))
        {
            ftoSetPulse(s, kFtoColGood, 7u);
        }
        // Multi-jump glide cancel (Fly 0x0D) for Pit & Charizard, plus Pit SpecialS glide & Knuckles WallCling.
        if (stChanged
            && (((ft == kFtEvalPit || ft == kFtEvalCharizard)
                 && (s.lastStatus == game::kStatusGlideStart || s.lastStatus == game::kStatusGlide
                     || (ft == kFtEvalPit && s.lastStatus == game::kStatusSpecialS))
                 && (st == game::kStatusFly || st == game::kStatusGlideEnd || st == game::kStatusGlideAttack
                     || (ft == kFtEvalPit && st == game::kStatusAttackAir)))
                || (ft == kFtEvalKnuckles && s.lastStatus == game::kStatusSpecialS && st == kFteStKnucklesWallCling)))
        {
            ftoSetPulse(s, kFtoColGood, 7u);
        }

        // Remaining bespoke fighter geometries (shortens, PKT2, ICs, Ivysaur, Bombs, Snake, Olimar, SWD, Sonic, etc.).
        if ((ft == kFtEvalFox || ft == kFtEvalFalco) && st == game::kStatusSpecialS)
        {
            const bool fox = (ft == kFtEvalFox);
            float dist = in.airborne ? (fox ? kFtoFoxSideBAir : kFtoFalcoSideBAir)
                                     : (fox ? kFtoFoxSideBGnd : kFtoFalcoSideBGnd);
            ftoSetRay(out.ray, chestX, chestY, chestX + in.lrSign * dist, chestY, 3.2f, kFtoColBeam);
            out.ray.tickCount = in.airborne ? 3u : 2u;
            out.ray.tickFrac[0] = in.airborne ? (fox ? 0.3285f : 0.3533f) : 0.3333f;
            out.ray.tickFrac[1] = in.airborne ? (fox ? 0.5524f : 0.5689f) : 0.6667f;
            out.ray.tickFrac[2] = fox ? 0.7762f : 0.7844f;
        }
        else if (ft == kFtEvalNess || ft == kFtEvalLucas)
        {
            if (st == kFteStPsiPktHold && in.hasArticle)
            {
                // Verified P+ 3.2.1b FT_NESS.REL 0x11950 / FT_LUCAS.REL 0x10F7C launch center (pos.y + 5.0f)
                // and exact 0x11C thrust + decel + gravity curve.
                const float origX = in.x;
                const float origY = in.y + 5.0f;
                float dx = origX - in.artX, dy = origY - in.artY;
                float d2 = dx * dx + dy * dy;
                if (d2 > 0.25f)
                {
                    const float inv = 1.0f / wolfSqrtf(d2);
                    const float ux = dx * inv;
                    const float uy = dy * inv;
                    const bool isLucas = (ft == kFtEvalLucas);
                    const float v0 = isLucas ? 3.70f : 4.10f;
                    const float decel = isLucas ? 0.080f : 0.072f;
                    const float grav = isLucas ? 0.125f : 0.090f;
                    const float maxFall = isLucas ? 2.30f : 1.83f;
                    const int gravStartF = isLucas ? 12 : 7;
                    const int maxF = isLucas ? 39 : 42;
                    float px = origX, py = origY, gVy = 0.0f;
                    out.ray.arcX[0] = px;
                    out.ray.arcY[0] = py;
                    u8 pts = 1u;
                    for (int f = 0; f < maxF; f++)
                    {
                        float spd = v0 - decel * static_cast<float>(f);
                        if (spd < 0.0f) spd = 0.0f;
                        if (f >= gravStartF)
                        {
                            gVy += grav;
                            if (gVy > maxFall) gVy = maxFall;
                        }
                        px += ux * spd;
                        py += uy * spd - gVy;
                        if (pts < 8u && ((f + 1) * 8) >= (static_cast<int>(pts) * maxF))
                        {
                            out.ray.arcX[pts] = px;
                            out.ray.arcY[pts] = py;
                            pts++;
                        }
                    }
                    out.ray.arcX[pts] = px;
                    out.ray.arcY[pts] = py;
                    pts++;
                    ftoSetRay(out.ray, origX, origY, px, py, 3.8f, kFtoColGood);
                    out.ray.arcCount = pts;
                }
            }
            if (ft == kFtEvalLucas && (st == game::kStatusAirLasso || st == game::kStatusAirLassoHang || (in.offstage && in.airborne)))
            {
                ftoSetBox(out.reach, in.x, in.x + in.lrSign * 35.0f, in.y - 10.0f, in.y + 25.0f, kFtoColGrab);
            }
        }
        else if ((ft == kFtEvalPopo || ft == kFtEvalNana) && in.hasPartner)
        {
            float dx = in.partnerX - in.x, dy = in.partnerY - in.y;
            float dist = wolfSqrtf(dx * dx + dy * dy);
            // ai_nana 0x6100 30.0u ledge-boundary floor ticks (deterministic ledge throw < 30u vs Up-Throw >= 30u).
            if (!in.airborne && in.hasFloor && in.x >= in.floorLeftX && in.x <= in.floorRightX
                && (in.floorRightX - in.floorLeftX) > (2.0f * kFtoIcSyncRange + 1.0f))
            {
                const float leftBound = in.floorLeftX + kFtoIcSyncRange;
                const float rightBound = in.floorRightX - kFtoIcSyncRange;
                const bool inEdgeZone = (in.x < leftBound || in.x > rightBound);
                ftoSetRay(out.ray, leftBound, in.y + 0.5f, rightBound, in.y + 0.5f, 0.0f,
                          inEdgeZone ? kFtoColGood : kFtoColBeam);
                out.ray.tickCount = 2u;
                out.ray.tickFrac[0] = 0.0f;
                out.ray.tickFrac[1] = 1.0f;
            }
            if (!in.airborne && dist >= 12.0f)
            {
                float leftX = in.x - kFtoIcSyncRange;
                float rightX = in.x + kFtoIcSyncRange;
                if (in.hasFloor && in.floorRightX > in.floorLeftX
                    && in.x >= in.floorLeftX && in.x <= in.floorRightX)
                {
                    if (leftX < in.floorLeftX) leftX = in.floorLeftX;
                    if (rightX > in.floorRightX) rightX = in.floorRightX;
                }
                out.reach.kind = kFtoReachFloorTicks;
                out.reach.colKind = dist <= kFtoIcSyncRange ? kFtoColGood : kFtoColOkay;
                out.reach.cx = in.x;
                out.reach.cy = in.y + 0.5f;
                out.reach.r1 = leftX;
                out.reach.r2 = rightX;
                if (!in.partnerAirborne)
                {
                    out.reach.hasPartnerTick = 1u;
                    out.reach.partnerTickX = in.partnerX;
                }
            }
            if (in.offstage || st == kFteStIcBelaySolo || st == kFteStIcBelayLinked || st == game::kStatusSpecialHi)
            {
                if (out.reach.kind == kFtoReachNone) out.reach.kind = kFtoReachLink;
                out.reach.hasLink = 1u;
                out.reach.linkX0 = chestX;
                out.reach.linkY0 = chestY;
                out.reach.linkX1 = in.partnerX;
                out.reach.linkY1 = in.partnerY + 6.5f;
                out.reach.linkColKind = dist <= kFtoIcBelayRange ? kFtoColGood : kFtoColBad;
            }
        }
        else if (ft == kFtEvalZss
                 && (st == game::kStatusSpecialHi || st == game::kStatusSpecialS || st == game::kStatusAirLasso
                     || st == game::kStatusAirLassoHang || (in.offstage && in.airborne)))
        {
            // FitSZerosuit.pac ledgegrab_list @0x17F1C: Up-B [3] X[-15..37], Y[10..67]; Side-B/Zair [2] X[0..57], Y[-10..38].
            if (st == game::kStatusSpecialHi)
            {
                ftoSetBox(out.reach, in.x - in.lrSign * 15.0f, in.x + in.lrSign * 37.0f, in.y + 10.0f, in.y + 67.0f,
                          kFtoColGrab);
            }
            else
            {
                ftoSetBox(out.reach, in.x, in.x + in.lrSign * 57.0f, in.y - 10.0f, in.y + 38.0f, kFtoColBeam);
            }
        }
        else if (ft == kFtEvalIvysaur && (st == game::kStatusSpecialHi || st == game::kStatusAirLasso || (in.offstage && in.airborne)))
        {
            // FitPokeFushigisou.pac ledgegrab[2] @0x17980: x=-10, y=-15, w=60, h=65 -> X[-10..+50], Y[-15..+50].
            u8 col = s.ivyTethersLeft > 0u ? kFtoColGood : kFtoColBad;
            ftoSetBox(out.reach, in.x - in.lrSign * 10.0f, in.x + in.lrSign * 50.0f, in.y - 15.0f, in.y + 50.0f, col);
            ftoSetPips(out.crown, 3u, static_cast<int>(s.ivyTethersLeft), col);
        }
        else if ((ft == kFtEvalLink || ft == kFtEvalToonLink) && in.hasArticle)
        {
            float blastR = (ft == kFtEvalLink) ? kFtoLinkBombRadius : kFtoTLinkBombRadius;
            bool critical = in.artTimer < 96.0f;
            ftoSetRing(out.ring, in.artX, in.artY, blastR, critical ? kFtoColBad : kFtoColOkay, critical ? 245u : 220u);
            out.ring.selfDanger = critical ? 1u : 0u;
        }
        else if (ft == kFtEvalSnake)
        {
            if (in.hasArticle)
            {
                float dx = chestX - in.artX, dy = chestY - in.artY;
                bool locked = (st == 0x11A || st == 0x11B || st == 0x11E)
                              || (st == 0x11D && in.animFrame < 14.0f)
                              || (st == 0x11C && in.animFrame < 34.0f)
                              || (st == kFteStSnakeStickyC4 && in.animFrame < 15.0f);
                bool selfDanger = (!locked && (dx * dx + dy * dy <= kFtoSnakeC4Radius * kFtoSnakeC4Radius));
                u8 c4Col = locked ? kFtoColOkay : (selfDanger ? kFtoColBad : kFtoColGood);
                ftoSetRing(out.ring, in.artX, in.artY, kFtoSnakeC4Radius, c4Col, 235u);
                out.ring.selfDanger = selfDanger ? 1u : 0u;
            }
            if (in.offstage || st == kFteStSnakeCypherHang || st == kFteStSnakeCypherCut)
            {
                int rem = 6 - static_cast<int>(in.workFloat0 + 0.5f);
                ftoSetPips(out.crown, 6u, rem, rem > 1 ? kFtoColBeam : kFtoColBad);
            }
        }
        else if (ft == kFtEvalZelda && in.hasArticle)
        {
            ftoSetRing(out.ring, in.artX, in.artY, kFtoZeldaMineRadius, kFtoColOkay, 224u);
            u8 ec = in.extraArtCount <= 2u ? in.extraArtCount : 2u;
            out.ring.extraCount = ec;
            for (u8 k = 0u; k < ec; k++)
            {
                out.ring.extraX[k] = in.extraArtX[k];
                out.ring.extraY[k] = in.extraArtY[k];
            }
        }
        else if (ft == kFtEvalOlimar && in.oliCount > 0u)
        {
            u8 cnt = in.oliCount <= 4u ? in.oliCount : 4u;
            out.crown.kind = kFtoCrownOlimar;
            out.crown.pipTotal = cnt;
            memcpy(out.crown.oliColor, in.oliColor, cnt);
            memcpy(out.crown.oliMaturity, in.oliMaturity, cnt);
        }
        else if (ft == kFtEvalSamus && (st == kFteStSamusBombGround || (s.wallClingFrames > 0u && st == kFteStSamusBombAir)))
        {
            float bf = static_cast<float>(s.wallClingFrames);
            if (st == kFteStSamusBombGround && in.animFrame > bf) bf = in.animFrame;
            if (bf >= 28.0f && bf <= 46.0f)
            {
                ftoSetDrain(out.crown, 1.0f - (bf - 28.0f) * (1.0f / 18.0f),
                            (bf >= 40.5f && bf <= 42.5f) ? kFtoColGood : kFtoColBeam);
                out.crown.seamLo = (46.0f - 42.5f) / 18.0f;
                out.crown.seamHi = (46.0f - 40.5f) / 18.0f;
                out.crown.seamColKind = kFtoColGood;
            }
        }
        else if (ft == kFtEvalRob && (in.airborne || st == kFteStRobBoostAir || st == game::kStatusSpecialHi))
        {
            ftoSetPips(out.crown, 3u, in.workInt0, in.workInt0 > 0 ? kFtoColBeam : kFtoColBad);
        }
        else if (ft == kFtEvalCharizard && in.offstage && in.airborne && out.crown.kind == kFtoCrownNone)
        {
            // FitPokeLizardon.pac JumpCount = 3 (1 ground + 2 midair jumps); LA-Basic[1] is 1..3.
            int remJumps = 3 - in.workInt0;
            ftoSetPips(out.crown, 2u, remJumps, remJumps > 0 ? kFtoColStun : kFtoColBad);
        }
        else if (ft == kFtEvalSonic && (st == kFteStSonicSpinS || st == kFteStSonicSpinRoll || st == kFteStSonicSpinTurn
                                        || st == kFteStSonicSpinJump || st == kFteStSonicSpinHold || st == kFteStSonicSpinDashAir))
        {
            float spd = in.vx >= 0.0f ? in.vx : -in.vx;
            ftoSetDrain(out.crown, spd * (1.0f / 4.2f), spd >= 2.8f ? kFtoColGood : kFtoColBeam);
        }
        else if (ft == kFtEvalFalcon && in.hitDealt && !in.shieldHit && st == game::kStatusAttackAir && in.motionKind == kFtTechMotAirF)
        {
            bool sweet = (in.hitDamage >= 16.0f) || (in.animFrame >= 13.0f && in.animFrame <= 17.5f);
            ftoSetPulse(s, sweet ? kFtoColGood : kFtoColOkay, 8u);
        }
        else if (ft == kFtEvalLuigi && ((in.workBit0 != 0u && s.prevWorkBit0 == 0u)
                                        || (stChanged && st == kFteStLuigiMisfireLaunch && in.motionKind == kFteStLuigiSubMisfire)))
        {
            ftoSetPulse(s, kFtoColGood, 9u);
        }
        else if ((ft == kFtEvalMarth || ft == kFtEvalRoy) && in.hitDealt && !in.shieldHit && in.hasOpp)
        {
            float minDmg = 0.0f;
            if (fteSwordSweetspotThreshold(ft == kFtEvalMarth, st, in.motionKind, minDmg))
            {
                bool sweet = in.hitDamage >= minDmg;
                ftoSetContact(s, in.oppX, in.oppY + 7.0f, sweet ? 6.2f : 4.2f, sweet ? kFtoColGood : kFtoColOkay, 9u);
            }
        }
        else if (ft == kFtEvalJigglypuff && st == game::kStatusSpecialLw && in.animFrame >= 1.0f && in.animFrame <= 4.0f)
        {
            if (in.hitDealt && !in.shieldHit)
            {
                s.restHitLatched = 1u;
            }
            ftoSetContact(s, chestX, chestY, kFtoPuffRestRadius,
                          s.restHitLatched != 0u ? kFtoColGood : kFtoColBad, 10u);
        }
        else if (ft == kFtEvalLucario
                 && (st == kFteStLucarioCharge || st == kFteStLucarioChargeMax || st == kFteStLucarioAscCancel
                     || st == game::kStatusSpecialLw || st == game::kStatusSpecialS))
        {
            int ch = in.workFloat0 >= 119.5f ? 2 : (in.workFloat0 >= 59.5f ? 1 : 0);
            ftoSetPips(out.crown, 2u, ch, ch > 0 ? kFtoColBeam : kFtoColOkay);
        }

        if (!out.pulse.active && s.pulseFrames > 0u)
        {
            out.pulse.active = true;
            out.pulse.colKind = s.pulseColKind;
            out.pulse.framesLeft = s.pulseFrames;
            out.pulse.totalFrames = s.pulseTotal;
            out.pulse.cx = chestX;
            out.pulse.cy = chestY;
            out.pulse.startR = 12.0f;
            out.pulse.endR = 5.0f;
        }
        if (!out.ring.active && s.contactFrames > 0u)
        {
            u32 tot = s.contactTotal > 0u ? s.contactTotal : 1u;
            ftoSetRing(out.ring, s.contactX, s.contactY, s.contactR, s.contactColKind,
                       static_cast<u8>((static_cast<u32>(s.contactFrames) * 240u) / tot));
        }

        s.prevWorkBit0 = in.workBit0;
        s.lastStatus = st;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
#undef TM_FTO_FN
}
}
