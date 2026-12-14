// Host unit tests for Wolf Flash (SpecialS, status 0x113) 3D trajectory,
// discrete P+ +/-0.73 Stick-Y angle selection, RA-Flt[981]/[983] lock,
// shorten checkpoints, sweetspot overlap, post-flash result ghost, and
// Stage & Cast menu / SD storage persistence.
#include <math.h>
#include <stddef.h>
#include <string.h>

#include "extra/fighter_mechanics_logic.h"
#include "extra/fighter_tech_overlay_core.h"
#include "extra/wolf_flash_core.h"
#include "host/test.h"
#include "main/settings.h"
#include "main/ui/pages/pages.h"

using namespace tm;

namespace {
    bool nearF(float a, float b, float eps = 0.05f)
    {
        return fabsf(a - b) <= eps;
    }

    extra::WolfFlashFrameInput mkWolfIn(s16 status, s32 phase, float x, float y, float lr, float stickY)
    {
        extra::WolfFlashFrameInput in;
        memset(&in, 0, sizeof(in));
        in.valid = true;
        in.status = status;
        in.phase = phase;
        in.x = x;
        in.y = y;
        in.lrSign = lr;
        in.stickY = stickY;
        return in;
    }
}

TEST(wolf_flash, discrete_stick_angles_rays_shorten_ticks_and_sweetspot_overlap)
{
    // Exact P+ 3.2.1 Constants.asm +/-0.73 Stick-Y thresholds.
    CHECK_EQ(static_cast<u8>(extra::kWolfAngleUp), extra::wolfFlashSelectAngle(0.73f));
    CHECK_EQ(static_cast<u8>(extra::kWolfAngleUp), extra::wolfFlashSelectAngle(1.0f));
    CHECK_EQ(static_cast<u8>(extra::kWolfAngleNeutral), extra::wolfFlashSelectAngle(0.72f));
    CHECK_EQ(static_cast<u8>(extra::kWolfAngleNeutral), extra::wolfFlashSelectAngle(0.0f));
    CHECK_EQ(static_cast<u8>(extra::kWolfAngleNeutral), extra::wolfFlashSelectAngle(-0.72f));
    CHECK_EQ(static_cast<u8>(extra::kWolfAngleDown), extra::wolfFlashSelectAngle(-0.73f));
    CHECK_EQ(static_cast<u8>(extra::kWolfAngleDown), extra::wolfFlashSelectAngle(-1.0f));

    // RA-Flt[981]/[983] locked multiplier decoding.
    CHECK_EQ(static_cast<u8>(extra::kWolfAngleUp),
             extra::wolfFlashAngleFromMul(0.7195f, 1.2849f, extra::kWolfAngleNeutral));
    CHECK_EQ(static_cast<u8>(extra::kWolfAngleNeutral),
             extra::wolfFlashAngleFromMul(1.0000f, 1.0000f, extra::kWolfAngleUp));
    CHECK_EQ(static_cast<u8>(extra::kWolfAngleDown),
             extra::wolfFlashAngleFromMul(1.5180f, 0.6956f, extra::kWolfAngleNeutral));
    CHECK_EQ(static_cast<u8>(extra::kWolfAngleUp),
             extra::wolfFlashAngleFromMul(0.0f, 0.0f, extra::kWolfAngleUp));

    // Geometry: Up < Neutral < Down horizontally; Up > Neutral > Down vertically.
    extra::WolfFlashRay rUp, rMid, rDn, rLeft;
    extra::computeWolfFlashRay(0.0f, 0.0f, 1.0f, extra::kWolfAngleUp, rUp);
    extra::computeWolfFlashRay(0.0f, 0.0f, 1.0f, extra::kWolfAngleNeutral, rMid);
    extra::computeWolfFlashRay(0.0f, 0.0f, 1.0f, extra::kWolfAngleDown, rDn);
    extra::computeWolfFlashRay(0.0f, 0.0f, -1.0f, extra::kWolfAngleNeutral, rLeft);

    CHECK(rUp.endX < rMid.endX && rMid.endX < rDn.endX);
    CHECK(rUp.endY > rMid.endY && rMid.endY > rDn.endY);
    CHECK(nearF(rUp.endX, 44.16f) && nearF(rUp.endY, 28.25f));
    CHECK(nearF(rMid.endX, 47.76f) && nearF(rMid.endY, 21.98f));
    CHECK(nearF(rDn.endX, 50.44f) && nearF(rDn.endY, 15.29f));
    CHECK(nearF(rLeft.endX, -rMid.endX));
    CHECK(nearF(rLeft.endY, rMid.endY));
    CHECK(nearF(rLeft.sweetX, -rMid.sweetX));
    CHECK(rMid.tick1X > rMid.originX && rMid.tick1X < rMid.tick2X && rMid.tick2X < rMid.sweetX);

    // Sweetspot overlap turns green when opponent hurtbox center sits inside reach.
    CHECK(extra::wolfFlashOverlapsTarget(rMid, rMid.sweetX, rMid.sweetY - extra::kWolfOppBodyHalfH));
    CHECK(!extra::wolfFlashOverlapsTarget(rMid, rMid.sweetX + 40.0f, rMid.sweetY - extra::kWolfOppBodyHalfH));
}

TEST(wolf_flash, state_machine_captures_miss_delta_sweetspot_hit_and_ghost_fade)
{
    extra::WolfFlashSlot slot;
    extra::wolfFlashResetSlot(slot);

    // 1. Whiff near opponent: locks Dash angle from RA-Flt, captures 45f ghost + miss delta.
    CHECK(!extra::stepWolfFlashSlot(slot, mkWolfIn(extra::kWolfFlashStatus, 0, -20.0f, 0.0f, 1.0f, 0.0f)));
    CHECK(slot.inFlash && !slot.dashStarted);
    CHECK_EQ(static_cast<u8>(extra::kWolfAngleNeutral), slot.angle);

    extra::WolfFlashFrameInput dashIn = mkWolfIn(extra::kWolfFlashStatus, 1, -20.0f, 0.0f, 1.0f, 0.0f);
    dashIn.mulX = 0.7195f;
    dashIn.mulY = 1.2849f;
    CHECK(!extra::stepWolfFlashSlot(slot, dashIn));
    CHECK(slot.dashStarted);
    CHECK_EQ(static_cast<u8>(extra::kWolfAngleUp), slot.angle);

    extra::WolfFlashFrameInput endIn = mkWolfIn(extra::kWolfFlashStatus, 2, 14.37f, 28.25f, 1.0f, 0.0f);
    endIn.hasOpp = true;
    endIn.oppX = 24.0f;
    endIn.oppY = 25.0f;
    CHECK(extra::stepWolfFlashSlot(slot, endIn));
    CHECK(slot.ghost.active);
    CHECK(!slot.ghost.hitConnected);
    CHECK(slot.ghost.hasOppDelta);
    CHECK_EQ(static_cast<u8>(extra::kWolfGhostFrames), slot.ghost.framesLeft);
    CHECK(nearF(slot.lastDx, 34.37f));
    CHECK(nearF(slot.lastDy, 28.25f));

    // Ghost decays cleanly to inactive after 45 frames.
    for (int f = 0; f < extra::kWolfGhostFrames; f++)
    {
        extra::stepWolfFlashSlot(slot, mkWolfIn(0, 0, 14.37f, 28.25f, 1.0f, 0.0f));
    }
    CHECK(!slot.ghost.active);

    // 2. Sweetspot hit (RA-Bit[28] fires on End f1): ghost upgrades to hitConnected and clears miss delta.
    extra::wolfFlashResetSlot(slot);
    extra::stepWolfFlashSlot(slot, mkWolfIn(extra::kWolfFlashStatus, 0, 0.0f, 0.0f, 1.0f, -0.9f));
    extra::stepWolfFlashSlot(slot, mkWolfIn(extra::kWolfFlashStatus, 1, 0.0f, 0.0f, 1.0f, -0.9f));
    extra::WolfFlashFrameInput hitEnd0 = mkWolfIn(extra::kWolfFlashStatus, 2, 72.5f, 15.3f, 1.0f, 0.0f);
    hitEnd0.hasOpp = true;
    hitEnd0.oppX = 75.0f;
    hitEnd0.oppY = 14.0f;
    CHECK(extra::stepWolfFlashSlot(slot, hitEnd0));
    CHECK(!slot.ghost.hitConnected);
    extra::WolfFlashFrameInput hitEnd1 = hitEnd0;
    hitEnd1.sweetHit = true;
    CHECK(!extra::stepWolfFlashSlot(slot, hitEnd1));
    CHECK(slot.ghost.hitConnected);
    CHECK(!slot.ghost.hasOppDelta);
}

TEST(wolf_flash, overlays_row_absorbs_wolf_guide_and_covers_all_45_fighters)
{
    CHECK_EQ(404u, offsetof(main::Settings, stageOptions.wolfFlashGuide));
    CHECK_EQ(708u, offsetof(main::Settings, inputViewerOpts.fighterTechOverlay));

    // Legacy Stage & Cast one-off "Wolf Flash Guide" row is retired cleanly.
    const ui::Page& cast = ui::pages::kStageCast;
    for (int i = 0; i < cast.count; i++)
    {
        CHECK(strcmp(cast.options[i].name, "Wolf Flash Guide") != 0);
    }

    // Exact owner-locked row lives at Display > Overlays & Bars Row 8 (Off / On, default Off).
    const ui::Page& ov = ui::pages::kHudOverlays;
    REQUIRE(ov.count >= 9);
    CHECK(strcmp(ov.options[8].name, "Fighter-Specific Tech") == 0);
    CHECK_EQ(static_cast<u16>(offsetof(main::Settings, inputViewerOpts.fighterTechOverlay)), ov.options[8].offset);
    CHECK_EQ(0, static_cast<int>(ov.options[8].def));
    CHECK_EQ(1, static_cast<int>(ov.options[8].max));

    // All 44 distinct playable ftKinds (+ Nana + Sopo = 45 playable CSS entries) have unique descriptions.
    int playableCount = 0;
    for (int k = 0; k <= 0x31; k++)
    {
        if (!extra::fighterHasUniqueTech(k))
        {
            continue;
        }
        if (k != extra::kFtEvalNana)
        {
            playableCount++;
        }
        const char* d = extra::fighterTechOverlayDesc(k, false);
        REQUIRE(d != NULL);
        CHECK(d[0] != '\0');
        CHECK(strcmp(d, extra::fighterTechOverlayDesc(-1, false)) != 0);
    }
    CHECK_EQ(44, playableCount);
    CHECK(strstr(extra::fighterTechOverlayDesc(extra::kFtEvalPopo, true), "Solo Popo") != NULL);

    // P1..P5 primitives, neutral zero-clutter invariant, and Sopo 0-pixel no-op.
    extra::FighterTechOverlaySlot slot;
    extra::FighterTechOverlayFrame fr;
    extra::FighterTechOverlayInput in;

    // 1. Neutral idle frame for Fox draws 0 pixels; Side-B draws exact P+ 3.2.1b shorten ray.
    extra::fighterTechOverlayResetSlot(slot);
    memset(&in, 0, sizeof(in));
    in.valid = true;
    in.overlayOn = true;
    in.ftKind = extra::kFtEvalFox;
    in.status = game::kStatusWait;
    in.lrSign = 1.0f;
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK(!fr.ray.active && fr.reach.kind == extra::kFtoReachNone && !fr.ring.active
          && fr.crown.kind == extra::kFtoCrownNone && !fr.pulse.active);

    in.status = game::kStatusSpecialS;
    in.airborne = true;
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK(fr.ray.active);
    CHECK_EQ(3u, static_cast<unsigned>(fr.ray.tickCount));
    CHECK(nearF(fr.ray.ex - fr.ray.ox, extra::kFtoFoxSideBAir));

    // 2. Ice Climbers: Sopo is a strict 0-pixel no-op; Duo offstage draws link line + 30u floor ticks.
    extra::fighterTechOverlayResetSlot(slot);
    memset(&in, 0, sizeof(in));
    in.valid = true;
    in.overlayOn = true;
    in.ftKind = extra::kFtEvalPopo;
    in.isSopo = true;
    in.hasPartner = true;
    in.partnerX = 24.0f;
    in.offstage = true;
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK(fr.reach.kind == extra::kFtoReachNone && fr.reach.hasLink == 0u);

    in.isSopo = false;
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK(fr.reach.kind == extra::kFtoReachFloorTicks);
    CHECK(fr.reach.hasLink != 0u);
    CHECK_EQ(static_cast<u8>(extra::kFtoColGood), fr.reach.linkColKind);

    // 3. Snake C4: 14.0u blast ring armed outside plant lock + Crimson selfDanger inside 14.0u + 6-pip Cypher.
    extra::fighterTechOverlayResetSlot(slot);
    memset(&in, 0, sizeof(in));
    in.valid = true;
    in.overlayOn = true;
    in.ftKind = extra::kFtEvalSnake;
    in.status = game::kStatusWait;
    in.offstage = true;
    in.hasArticle = true;
    in.artX = 4.0f;
    in.artY = 6.5f;
    in.workFloat0 = 2.0f; // 2 used -> 4 remaining
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK(fr.ring.active);
    CHECK(nearF(fr.ring.radius, 14.0f));
    CHECK_EQ(static_cast<u8>(extra::kFtoColBad), fr.ring.colKind);
    CHECK_EQ(1u, static_cast<unsigned>(fr.ring.selfDanger));
    CHECK_EQ(static_cast<u8>(extra::kFtoCrownPips), fr.crown.kind);
    CHECK_EQ(6u, static_cast<unsigned>(fr.crown.pipTotal));
    CHECK_EQ(4u, static_cast<unsigned>(fr.crown.pipFilled));
    // Snake outside 14.0u blast zone: Emerald safe ring, selfDanger == 0.
    in.artX = 25.0f;
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK_EQ(static_cast<u8>(extra::kFtoColGood), fr.ring.colKind);
    CHECK_EQ(0u, static_cast<unsigned>(fr.ring.selfDanger));

    // 4. Olimar 4-slot Pikmin petals & Samus SWD f41-42 snap seam bar.
    extra::fighterTechOverlayResetSlot(slot);
    memset(&in, 0, sizeof(in));
    in.valid = true;
    in.overlayOn = true;
    in.ftKind = extra::kFtEvalOlimar;
    in.oliCount = 4u;
    in.oliColor[0] = 4u;
    in.oliMaturity[0] = 2u;
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK_EQ(static_cast<u8>(extra::kFtoCrownOlimar), fr.crown.kind);
    CHECK_EQ(4u, static_cast<unsigned>(fr.crown.pipTotal));
    CHECK_EQ(4u, static_cast<unsigned>(fr.crown.oliColor[0]));
    CHECK_EQ(2u, static_cast<unsigned>(fr.crown.oliMaturity[0]));

    // Samus grounded Morph Ball SWD sequence (0x11D start -> 0x11E hop -> 0x11D land) draws f28..46 bar;
    // pure midair 0x11E bomb without grounded 0x11D entry stays quiet.
    extra::fighterTechOverlayResetSlot(slot);
    memset(&in, 0, sizeof(in));
    in.valid = true;
    in.overlayOn = true;
    in.ftKind = extra::kFtEvalSamus;
    in.status = extra::kFteStSamusBombAir;
    for (int f = 1; f <= 36; f++)
    {
        extra::stepFighterTechOverlay(slot, in, fr);
    }
    CHECK_EQ(static_cast<u8>(extra::kFtoCrownNone), fr.crown.kind);
    extra::fighterTechOverlayResetSlot(slot);
    for (int f = 1; f <= 41; f++)
    {
        in.status = (f >= 2 && f <= 33) ? static_cast<s16>(extra::kFteStSamusBombAir)
                                        : static_cast<s16>(extra::kFteStSamusBombGround);
        extra::stepFighterTechOverlay(slot, in, fr);
        if (f == 36)
        {
            CHECK_EQ(static_cast<u8>(extra::kFtoCrownDrain), fr.crown.kind);
            CHECK_EQ(static_cast<u8>(extra::kFtoColBeam), fr.crown.colKind);
            CHECK(fr.crown.seamHi > fr.crown.seamLo);
        }
    }
    CHECK_EQ(static_cast<u8>(extra::kFtoCrownDrain), fr.crown.kind);
    CHECK_EQ(static_cast<u8>(extra::kFtoColGood), fr.crown.colKind);
    CHECK(fr.crown.seamHi > fr.crown.seamLo);

    // 5. Hardening regression checks across P+ 3.2.1b binary-verified fighters:
    // Mewtwo 60f Hover bar (RA-Int[2], no dead LA-Bit[97] gate).
    extra::fighterTechOverlayResetSlot(slot);
    memset(&in, 0, sizeof(in));
    in.valid = true;
    in.overlayOn = true;
    in.ftKind = extra::kFtEvalMewtwo;
    in.status = extra::kFteStMewtwoHover;
    in.workInt0 = 45;
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK_EQ(static_cast<u8>(extra::kFtoCrownDrain), fr.crown.kind);
    CHECK(nearF(fr.crown.ratio, 0.75f));

    // Falcon Gentleman bar fills upward and turns Good only at >= 23.
    extra::fighterTechOverlayResetSlot(slot);
    memset(&in, 0, sizeof(in));
    in.valid = true;
    in.overlayOn = true;
    in.ftKind = extra::kFtEvalFalcon;
    in.status = game::kStatusAttack;
    in.workInt0 = 10;
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK_EQ(static_cast<u8>(extra::kFtoCrownDrain), fr.crown.kind);
    CHECK_EQ(static_cast<u8>(extra::kFtoColBeam), fr.crown.colKind);
    CHECK(nearF(fr.crown.ratio, 10.0f / 23.0f));
    in.workInt0 = 23;
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK_EQ(static_cast<u8>(extra::kFtoColGood), fr.crown.colKind);
    CHECK(nearF(fr.crown.ratio, 1.0f));

    // Yoshi f19 Egg Toss (0x114) fires cue; Yoshi Bomb land (0x11F) does not; DJ Armor uses hasArmor only.
    extra::fighterTechOverlayResetSlot(slot);
    memset(&in, 0, sizeof(in));
    in.valid = true;
    in.overlayOn = true;
    in.ftKind = extra::kFtEvalYoshi;
    in.status = extra::kFteStYoshiEggLand;
    in.animFrame = 19.0f;
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK(!fr.pulse.active);
    in.status = game::kStatusSpecialHi;
    in.animFrame = 19.0f;
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK(fr.pulse.active);
    CHECK_EQ(static_cast<u8>(extra::kFtoColGood), fr.pulse.colKind);
    extra::fighterTechOverlayResetSlot(slot);
    memset(&in, 0, sizeof(in));
    in.valid = true;
    in.overlayOn = true;
    in.ftKind = extra::kFtEvalYoshi;
    in.status = game::kStatusJumpAerial;
    in.workBit1 = 1u;
    in.hasArmor = false;
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK(!fr.pulse.active);
    in.hasArmor = true;
    in.hasBodyCenter = true;
    in.bodyCx = 12.5f;
    in.bodyCy = 22.0f;
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK(fr.pulse.active);
    CHECK(nearF(fr.pulse.cx, 12.5f));
    CHECK(nearF(fr.pulse.cy, 22.0f));

    // Meta Knight: Drill Rush (0x119) draws NO ray; Cape (0x115) draws ray and f6 IDC pulses.
    extra::fighterTechOverlayResetSlot(slot);
    memset(&in, 0, sizeof(in));
    in.valid = true;
    in.overlayOn = true;
    in.ftKind = extra::kFtEvalMetaKnight;
    in.status = 0x119;
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK(!fr.ray.active);
    in.status = game::kStatusSpecialLw;
    in.workInt0 = 6;
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK(fr.ray.active);
    CHECK(fr.pulse.active);
    CHECK_EQ(static_cast<u8>(extra::kFtoColGood), fr.pulse.colKind);

    // Charizard: 2 midair jump pips + Glide -> GlideEnd / Fly cancel pulse.
    extra::fighterTechOverlayResetSlot(slot);
    memset(&in, 0, sizeof(in));
    in.valid = true;
    in.overlayOn = true;
    in.ftKind = extra::kFtEvalCharizard;
    in.offstage = true;
    in.airborne = true;
    in.status = game::kStatusFall;
    in.workInt0 = 1; // 2 midair jumps left
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK_EQ(static_cast<u8>(extra::kFtoCrownPips), fr.crown.kind);
    CHECK_EQ(2u, static_cast<unsigned>(fr.crown.pipTotal));
    CHECK_EQ(2u, static_cast<unsigned>(fr.crown.pipFilled));
    in.status = game::kStatusGlide;
    extra::stepFighterTechOverlay(slot, in, fr);
    in.status = game::kStatusGlideEnd;
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK(fr.pulse.active);

    // Marth sword contact ring uses fteSwordSweetspotThreshold (no false ring on Jab, true tipper on Fair 11%).
    extra::fighterTechOverlayResetSlot(slot);
    memset(&in, 0, sizeof(in));
    in.valid = true;
    in.overlayOn = true;
    in.ftKind = extra::kFtEvalMarth;
    in.status = game::kStatusAttack;
    in.motionKind = 0x22;
    in.hitDealt = true;
    in.hitDamage = 6.0f;
    in.hasOpp = true;
    in.oppX = 20.0f;
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK(!fr.ring.active);
    in.status = game::kStatusAttackAir;
    in.motionKind = extra::kFtTechMotAirF;
    in.hitDamage = 12.5f;
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK(fr.ring.active);
    CHECK_EQ(static_cast<u8>(extra::kFtoColGood), fr.ring.colKind);

    // Ganondorf 80f Dead Man's Float bar + Zelda multi-mine (up to 3 Din's Mines) + ICs floor clamp.
    extra::fighterTechOverlayResetSlot(slot);
    memset(&in, 0, sizeof(in));
    in.valid = true;
    in.overlayOn = true;
    in.ftKind = extra::kFtEvalGanondorf;
    in.status = game::kStatusSpecialN;
    in.airborne = true;
    in.workInt0 = 40;
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK_EQ(static_cast<u8>(extra::kFtoCrownDrain), fr.crown.kind);
    CHECK(nearF(fr.crown.ratio, 0.5f));
    CHECK_EQ(static_cast<u8>(extra::kFtoColOkay), fr.crown.colKind);

    extra::fighterTechOverlayResetSlot(slot);
    memset(&in, 0, sizeof(in));
    in.valid = true;
    in.overlayOn = true;
    in.ftKind = extra::kFtEvalZelda;
    in.hasArticle = true;
    in.artX = 10.0f;
    in.artY = 5.0f;
    in.extraArtCount = 2u;
    in.extraArtX[0] = -15.0f;
    in.extraArtY[0] = 8.0f;
    in.extraArtX[1] = 30.0f;
    in.extraArtY[1] = 12.0f;
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK(fr.ring.active);
    CHECK(nearF(fr.ring.radius, extra::kFtoZeldaMineRadius));
    CHECK_EQ(2u, static_cast<unsigned>(fr.ring.extraCount));
    CHECK(nearF(fr.ring.extraX[1], 30.0f));

    // ICs floor sync rails clamp inside stage floor [floorLeftX, floorRightX].
    extra::fighterTechOverlayResetSlot(slot);
    memset(&in, 0, sizeof(in));
    in.valid = true;
    in.overlayOn = true;
    in.ftKind = extra::kFtEvalPopo;
    in.x = -70.0f;
    in.hasFloor = true;
    in.floorLeftX = -85.0f;
    in.floorRightX = 85.0f;
    in.hasPartner = true;
    in.partnerX = -52.0f;
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK_EQ(static_cast<u8>(extra::kFtoReachFloorTicks), fr.reach.kind);
    CHECK(nearF(fr.reach.r1, -85.0f));
    CHECK(nearF(fr.reach.r2, -40.0f));

    // ICs on an offstage moving platform do not clamp against main stage floor (never inverted).
    in.x = -110.0f;
    in.partnerX = -92.0f;
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK_EQ(static_cast<u8>(extra::kFtoReachFloorTicks), fr.reach.kind);
    CHECK(fr.reach.r1 < fr.reach.r2);
    CHECK(nearF(fr.reach.r1, -140.0f));
    CHECK(nearF(fr.reach.r2, -80.0f));

    // Roy DED: Flare Blade (0x117..0x119) and SpecialNCrit (0x11A mk=0x1B) never fire;
    // real DED1 (0x113 f6), DED2 (0x11A mk=0x1D7 f15), and DED3 (0x11B f15) fire cleanly.
    extra::fighterTechOverlayResetSlot(slot);
    memset(&in, 0, sizeof(in));
    in.valid = true;
    in.overlayOn = true;
    in.ftKind = extra::kFtEvalRoy;
    in.animFrame = 8.0f;
    for (s16 fb = 0x117; fb <= 0x119; fb++)
    {
        in.status = fb;
        extra::stepFighterTechOverlay(slot, in, fr);
        CHECK(!fr.pulse.active);
    }
    in.status = 0x11A;
    in.motionKind = 0x1B;
    in.animFrame = 15.0f;
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK(!fr.pulse.active);
    in.status = game::kStatusSpecialS;
    in.motionKind = 0x1D6;
    in.animFrame = 6.0f;
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK(fr.pulse.active);
    extra::fighterTechOverlayResetSlot(slot);
    in.status = 0x11A;
    in.motionKind = 0x1D7;
    in.animFrame = 15.0f;
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK(fr.pulse.active);
    extra::fighterTechOverlayResetSlot(slot);
    in.status = 0x11B;
    in.motionKind = 0x1D9;
    in.animFrame = 15.0f;
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK(fr.pulse.active);

    // Pit direct Glide -> AttackAir cancel fires pulse cleanly.
    extra::fighterTechOverlayResetSlot(slot);
    memset(&in, 0, sizeof(in));
    in.valid = true;
    in.overlayOn = true;
    in.ftKind = extra::kFtEvalPit;
    in.status = game::kStatusGlide;
    extra::stepFighterTechOverlay(slot, in, fr);
    in.status = game::kStatusAttackAir;
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK(fr.pulse.active);

    // P+ 3.2.1b binary-verified constants: IC Belay 70u radius, ZSS Side-B/Up-B boxes, Ivysaur X[-10..+50].
    extra::fighterTechOverlayResetSlot(slot);
    memset(&in, 0, sizeof(in));
    in.valid = true;
    in.overlayOn = true;
    in.ftKind = extra::kFtEvalPopo;
    in.offstage = true;
    in.airborne = true;
    in.hasPartner = true;
    in.x = 100.0f;
    in.partnerX = 165.0f; // 65u <= 70u Belay range -> Good
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK_EQ(static_cast<u8>(extra::kFtoColGood), fr.reach.linkColKind);
    in.partnerX = 175.0f; // 75u > 70u -> Bad
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK_EQ(static_cast<u8>(extra::kFtoColBad), fr.reach.linkColKind);

    extra::fighterTechOverlayResetSlot(slot);
    memset(&in, 0, sizeof(in));
    in.valid = true;
    in.overlayOn = true;
    in.ftKind = extra::kFtEvalZss;
    in.lrSign = 1.0f;
    in.status = game::kStatusSpecialS;
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK_EQ(static_cast<u8>(extra::kFtoReachBox), fr.reach.kind);
    CHECK(nearF(fr.reach.r1, 0.0f) && nearF(fr.reach.r2, 57.0f));
    CHECK(nearF(fr.reach.angStartDeg, -10.0f) && nearF(fr.reach.angSpanDeg, 38.0f));
    in.status = game::kStatusSpecialHi;
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK_EQ(static_cast<u8>(extra::kFtoReachBox), fr.reach.kind);
    CHECK(nearF(fr.reach.r1, -15.0f) && nearF(fr.reach.r2, 37.0f));
    CHECK(nearF(fr.reach.angStartDeg, 10.0f) && nearF(fr.reach.angSpanDeg, 67.0f));

    extra::fighterTechOverlayResetSlot(slot);
    memset(&in, 0, sizeof(in));
    in.valid = true;
    in.overlayOn = true;
    in.ftKind = extra::kFtEvalIvysaur;
    in.lrSign = 1.0f;
    in.status = game::kStatusSpecialHi;
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK_EQ(static_cast<u8>(extra::kFtoReachBox), fr.reach.kind);
    CHECK(nearF(fr.reach.r1, -10.0f) && nearF(fr.reach.r2, 50.0f));
    CHECK(nearF(fr.reach.angStartDeg, -15.0f) && nearF(fr.reach.angSpanDeg, 50.0f));

    // Jigglypuff Rest contact ring latches Green on hit across active frames 2-4.
    extra::fighterTechOverlayResetSlot(slot);
    memset(&in, 0, sizeof(in));
    in.valid = true;
    in.overlayOn = true;
    in.ftKind = extra::kFtEvalJigglypuff;
    in.status = game::kStatusSpecialLw;
    in.animFrame = 1.0f;
    in.hitDealt = true;
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK(fr.ring.active);
    CHECK_EQ(static_cast<u8>(extra::kFtoColGood), fr.ring.colKind);
    in.hitDealt = false;
    for (int f = 2; f <= 4; f++)
    {
        in.animFrame = static_cast<float>(f);
        extra::stepFighterTechOverlay(slot, in, fr);
        CHECK(fr.ring.active);
        CHECK_EQ(static_cast<u8>(extra::kFtoColGood), fr.ring.colKind);
    }

    // Symmetric teleport platform selection chooses by destination (destX, destY), not Y alone.
    extra::fighterTechOverlayResetSlot(slot);
    memset(&in, 0, sizeof(in));
    in.valid = true;
    in.overlayOn = true;
    in.ftKind = extra::kFtEvalMewtwo;
    in.status = game::kStatusSpecialHi;
    in.x = 0.0f;
    in.y = 0.0f;
    in.lrSign = 1.0f;
    in.stickX = 0.9f;
    in.stickY = 0.4f;
    extra::stepFighterTechOverlay(slot, in, fr);
    CHECK(fr.ray.active);
    CHECK_EQ(2u, static_cast<unsigned>(fr.ray.hasLip));
    fr.ray.hasLip = 0u;
    float bestD2 = 1.0e12f;
    extra::ftoConsiderRayLip(fr.ray, -57.6f, -20.0f, 27.2f, bestD2);
    extra::ftoConsiderRayLip(fr.ray, 20.0f, 57.6f, 27.2f, bestD2);
    CHECK_EQ(1u, static_cast<unsigned>(fr.ray.hasLip));
    CHECK(nearF(fr.ray.lipX0, 20.0f) && nearF(fr.ray.lipX1, 57.6f));
}
