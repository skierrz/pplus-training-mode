// Host unit tests for Wolf Flash (SpecialS, status 0x113) 3D trajectory,
// discrete P+ +/-0.73 Stick-Y angle selection, RA-Flt[981]/[983] lock,
// shorten checkpoints, sweetspot overlap, post-flash result ghost, and
// Stage & Cast menu / SD storage persistence.
#include <math.h>
#include <stddef.h>
#include <string.h>

#include "extra/fighter_mechanics_logic.h"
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

TEST(wolf_flash, stage_cast_row_and_fighter_presence_gate)
{
    CHECK(extra::fighterHasMechanicsRow(extra::kFtWolf));
    CHECK_EQ(404u, offsetof(main::Settings, stageOptions.wolfFlashGuide));

    const ui::Page& cast = ui::pages::kStageCast;
    bool found = false;
    for (int i = 0; i < cast.count; i++)
    {
        if (strcmp(cast.options[i].name, "Wolf Flash Guide") == 0)
        {
            found = true;
            CHECK_EQ(static_cast<u16>(offsetof(main::Settings, stageOptions.wolfFlashGuide)), cast.options[i].offset);
            CHECK_EQ(static_cast<int>(main::kWolfFlashOff), static_cast<int>(cast.options[i].def));
            CHECK_EQ(static_cast<int>(main::kWolfFlashCount - 1), static_cast<int>(cast.options[i].max));
            CHECK((cast.options[i].flags & ui::kFlagHideWhenDisabled) != 0);
            break;
        }
    }
    CHECK(found);
}
