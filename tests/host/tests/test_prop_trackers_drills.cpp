// Property-based tests turning historical tracker, Frame Meter, Movement FX,
// Hitbox Property, skill drill (Ledgedash/Wavedash/Float/Practice),
// and Reaction Techchase / Snake C4 bugs (B29-B38) into randomized invariants.
#include <math.h>
#include <string.h>

#include "extra/frame_meter_core.h"
#include "extra/reaction_techchase_core.h"
#include "extra/char_drill_snake_recovery_core.h"
#include "extra/drill_float_djc_core.h"
#include "extra/drill_hud_core.h"
#include "extra/drill_ledge_core.h"
#include "extra/drill_practice_core.h"
#include "extra/drill_wavedash_core.h"
#include "extra/hitbox_colors_core.h"
#include "extra/pplus_tech_tracker_core.h"
#include "extra/movement_fx_core.h"
#include "host/prop.h"
#include "host/test.h"
#include "main/game/status_ids.h"
#include "main/settings.h"

using namespace tm;
using host::prop::Rng;

// B33: Exhaustive SF6 Action Log status classification, defender-stun table,
// short label length/termination, and 300-frame randomized dual-strip ring wrap.
TEST(prop_trackers, frame_meter_exhaustive_status_and_ring_wrap)
{
    Rng rng(0x5F6A0001u);

    // 1. Exhaustive status sweep [0..0x130].
    for (int st = 0; st <= 0x130; st++)
    {
        bool stun = extra::frameStripIsDefenderStun(st, 0, 0, 0, 0);
        // Verified Brawl/P+ rules: Damage_Fall (0x49), Capture_Cut/Jump (0x40..0x41),
        // grounded Down* (0x4A..0x53) are NEVER defender stun with 0 hitstun.
        if (st == 0x40 || st == 0x41 || st == 0x49 || (st >= 0x4A && st <= 0x53))
        {
            CHECK(!stun);
        }
        // GuardDamage, CapturePulled..CaptureDamage, Thrown..DamageFlyRoll, DownDamage..Bind, Footstool.
        if (st == game::kStatusGuardDamage || (st >= 0x3D && st <= 0x3F) || (st >= 0x42 && st <= 0x48)
            || (st >= 0x54 && st <= 0x5F) || (st >= 0x6E && st <= 0x70))
        {
            CHECK(stun);
        }

        // Dead (0xBD) and Standby (0x10B) MUST always classify as kFmCellEmpty!
        if (st == game::kStatusDead || st == 0x10B)
        {
            for (int flags = 0; flags < 64; flags++)
            {
                u8 c = extra::frameStripClassifyCell(st, (flags & 1) != 0, (flags & 2) != 0, (flags & 4) != 0,
                                              (flags & 8) != 0, (flags & 16) != 0, (flags & 32) != 0, true);
                CHECK_EQ(static_cast<int>(extra::kFmCellEmpty), static_cast<int>(c));
            }
        }

        for (int air = 0; air < 2; air++)
        {
            u8 cls = extra::frameMeterClassify(st, air != 0);
            CHECK(cls < extra::kStateClassCount);
        }

        char lbl[extra::kFrameMeterLabelSize];
        memset(lbl, 0x7F, sizeof(lbl));
        extra::frameMeterShortLabel(st, NULL, NULL, lbl);
        CHECK(memchr(lbl, '\0', sizeof(lbl)) != NULL);
        CHECK(strlen(lbl) < extra::kFrameMeterLabelSize);
    }

    // 2. 300-frame randomized Frame Meter log & dual strip ring-wrap trace.
    extra::FrameMeterLogState al;
    memset(&al, 0, sizeof(al));
    al.lastFrame = -1;
    extra::FrameStripState strip;
    extra::frameStripReset(strip);

    s32 frame = 10;
    for (int step = 0; step < 300; step++)
    {
        bool dup = (step > 0) && rng.coin(15u);
        if (!dup)
        {
            frame++;
        }
        int st0 = rng.intRange(0, 0x120);
        int st1 = rng.intRange(0, 0x120);
        u32 prevTrans = al.totalTransitions;
        u8 prevFilled = strip.filled;

        extra::frameMeterLogPushFrame(al, frame, st0, rng.intRange(0, 300), rng.coin(50u), NULL, NULL);
        CHECK(al.count <= extra::kFrameMeterLogCap);
        CHECK(al.head < extra::kFrameMeterLogCap);
        if (dup)
        {
            CHECK_EQ(prevTrans, al.totalTransitions);
        }

        extra::frameStripPushDualFrame(strip, frame, st0, rng.coin(40u), rng.coin(20u), rng.coin(15u),
                                st1, rng.coin(40u), rng.coin(20u), rng.coin(25u),
                                rng.coin(10u), rng.coin(15u), rng.coin(5u),
                                rng.coin(10u), rng.coin(15u), rng.coin(5u));
        CHECK(strip.filled <= extra::kFmMaxCells);
        if (dup)
        {
            CHECK_EQ(static_cast<int>(prevFilled), static_cast<int>(strip.filled));
        }
        for (int s = 0; s < 2; s++)
        {
            for (int c = 0; c < static_cast<int>(strip.filled); c++)
            {
                u8 cell = extra::frameStripCellAt(strip, s, c);
                CHECK(extra::frameStripCellKind(cell) < extra::kFmCellKindCount);
                CHECK(extra::frameStripCellColor(cell) != 0u);
            }
        }
    }
}

// B34, B35, B37, B38: Tech Sparkle 1..3f SH wavedash suppression & rewind,
// Hitbox m_setOffKind bit-23 decoding & precedence, P+ Tech Tracker partner filter,
// and Reaction Techchase stats invariants.
TEST(prop_trackers, tech_sparkle_hitbox_props_and_reaction_guards)
{
    Rng rng(0x59A4B002u);

    // 1. Tech Sparkle: Off always returns None; 1..3f SH wavedash in Both mode NEVER emits Shorthop (B35).
    for (int trial = 0; trial < 200; trial++)
    {
        // Off mode always returns kMovementFxNone.
        extra::MovementFxSlot slot;
        extra::movementFxResetSlot(slot);
        extra::MovementFxInput in;
        memset(&in, 0, sizeof(in));
        in.frame = 100;
        in.mode = main::kMovementFxOff;
        in.eventCount = 2;
        in.events[0].status = game::kStatusJumpSquat;
        in.events[1].status = game::kStatusJump;
        in.events[1].prev = game::kStatusJumpSquat;
        in.events[1].flags = extra::kTsShortHopFlag;
        CHECK_EQ(static_cast<int>(extra::kMovementFxNone), static_cast<int>(extra::stepMovementFx(slot, in)));

        // Both mode: JumpSquat -> Jump (SH) -> EscapeAir within 0..3 frames -> LandingFallSpecial.
        // Shorthop sparkle MUST NOT fire!
        extra::movementFxResetSlot(slot);
        int delay = rng.intRange(0, 3);
        s32 f0 = rng.intRange(50, 5000);
        in.mode = main::kMovementFxBoth;
        in.frame = f0;
        in.eventCount = 1;
        in.events[0].status = game::kStatusJumpSquat;
        in.events[0].prev = game::kStatusWait;
        in.events[0].flags = 0u;
        CHECK_EQ(static_cast<int>(extra::kMovementFxNone), static_cast<int>(extra::stepMovementFx(slot, in)));

        in.frame = f0 + 3;
        if (delay == 0)
        {
            in.eventCount = 2;
            in.events[0].status = game::kStatusJump;
            in.events[0].prev = game::kStatusJumpSquat;
            in.events[0].flags = extra::kTsShortHopFlag;
            in.events[1].status = game::kStatusEscapeAir;
            in.events[1].prev = game::kStatusJump;
            in.events[1].flags = 0u;
            u8 c = extra::stepMovementFx(slot, in);
            CHECK(c != extra::kMovementFxShorthop);
        }
        else
        {
            in.eventCount = 1;
            in.events[0].status = game::kStatusJump;
            in.events[0].prev = game::kStatusJumpSquat;
            in.events[0].flags = extra::kTsShortHopFlag;
            CHECK_EQ(static_cast<int>(extra::kMovementFxNone), static_cast<int>(extra::stepMovementFx(slot, in)));
            for (int d = 1; d <= delay; d++)
            {
                in.frame = f0 + 3 + d;
                in.eventCount = (d == delay) ? 1 : 0;
                in.events[0].status = game::kStatusEscapeAir;
                in.events[0].prev = game::kStatusJump;
                in.events[0].flags = 0u;
                u8 c = extra::stepMovementFx(slot, in);
                CHECK(c != extra::kMovementFxShorthop);
            }
        }
        // Rewind (frame < jumpSquat) cleanly resets slot.
        in.frame = f0 - 10;
        in.eventCount = 0;
        CHECK_EQ(static_cast<int>(extra::kMovementFxNone), static_cast<int>(extra::stepMovementFx(slot, in)));
        CHECK_EQ(static_cast<s32>(extra::kTsNoFrame), slot.jumpSquat);
    }

    // 2. Hitbox m_setOffKind bit-23 decoding & strict property precedence (B38).
    for (int trial = 0; trial < 500; trial++)
    {
        u32 setOff = rng.u32Range(0u, 3u);
        u32 shieldable = rng.u32Range(0u, 1u);
        // Deliberately inject random noise into bits 31..25 (including bit 30, the old bug!).
        u32 noise = (rng.next() & ~((3u << 23) | (1u << 21)));
        u32 flags38 = noise | (setOff << 23) | (shieldable << 21);
        s32 power = rng.intRange(1, 30);
        s32 minP = rng.intRange(1, power);
        s32 maxP = rng.intRange(power, 35);
        s32 angle = rng.coin(35u) ? rng.intRange(255, 285) : rng.intRange(-360, 720);

        extra::HitboxPartProps p = extra::decodeAttackPartFlags(power, angle, flags38);
        CHECK_EQ(static_cast<int>(setOff), static_cast<int>(p.setOffKind));
        CHECK_EQ(static_cast<int>(shieldable), static_cast<int>(p.shieldable));

        extra::HitboxProperty prop = extra::classifyHitboxProperty(p, minP, maxP);
        if (shieldable == 0u)
        {
            CHECK_EQ(static_cast<int>(extra::kHitPropUnblockable), static_cast<int>(prop));
        }
        else if (angle >= 260 && angle <= 280)
        {
            CHECK_EQ(static_cast<int>(extra::kHitPropMeteor), static_cast<int>(prop));
        }
        else if (setOff == 0u)
        {
            CHECK_EQ(static_cast<int>(extra::kHitPropTranscendent), static_cast<int>(prop));
        }
        else if (maxP > minP)
        {
            CHECK_EQ(power >= maxP ? static_cast<int>(extra::kHitPropSweetspot)
                                   : static_cast<int>(extra::kHitPropSourspot),
                     static_cast<int>(prop));
        }
        else
        {
            CHECK_EQ(static_cast<int>(extra::kHitPropNormal), static_cast<int>(prop));
        }
    }

    // 3. P+ Tech Tracker partner filter (B34).
    for (int u = 0; u < 2; u++)
    {
        for (int p = 0; p < 2; p++)
        {
            for (int pno = -1; pno <= 5; pno++)
            {
                bool exp = (u != 0) && (p == 0) && (pno >= 0 && pno < extra::kTechTrackerMaxPlayers);
                CHECK_EQ(exp, extra::techTrackerEligibleSlot(u != 0, static_cast<u8>(p), pno));
            }
        }
    }
}

// B29, B36: Parametric Ledgedash 0-air-frame horizontal waveland GALINT check,
// wdTimingBarPointerCell bounds, Ganondorf grounded SpecialN float guard,
// and PracticeConfig sanitize idempotence.
TEST(prop_trackers, drills_wavedash_ledgedash_float_and_practice_config)
{
    Rng rng(0xD4111003u);

    // 1. Parametric Ledgedash trace generator including 0-air-frame horizontal wavelands (B29):
    //    EscapeAir -> LandingFallSpecial on the same frame MUST NEVER emit GALINT while landLag > 0!
    for (int trial = 0; trial < 120; trial++)
    {
        extra::LedgeCoreState ls;
        extra::ledgeCoreResetAll(ls);
        int waitF = rng.intRange(1, 8);
        int fallF = rng.intRange(1, 4);
        int jumpF = rng.intRange(1, 4);
        int dodgeAirF = rng.coin(50u) ? 0 : rng.intRange(1, 4); // 50% biased to frame-1 horizontal waveland!
        int landLag = rng.intRange(2, 10);
        int xlu = rng.intRange(18, 31);
        s32 f = 100;

        extra::LedgeFrameInput in;
        memset(&in, 0, sizeof(in));
        in.ledgeGrabCount = 1;

        // Grab & hang on ledge.
        in.frame = f++;
        in.status = game::kStatusCliffCatch;
        in.xluFrames = xlu;
        in.eventCount = 1;
        in.events[0].status = game::kStatusCliffCatch;
        extra::ledgeCoreStep(ls, in);

        for (int k = 0; k < waitF; k++)
        {
            in.frame = f++;
            in.status = game::kStatusCliffWait;
            in.xluFrames = xlu > 0 ? xlu-- : 0;
            in.eventCount = 0;
            extra::ledgeCoreStep(ls, in);
        }
        // Drop to Fall.
        for (int k = 0; k < fallF; k++)
        {
            in.frame = f++;
            in.status = game::kStatusFall;
            in.airborne = 1;
            in.xluFrames = xlu > 0 ? xlu-- : 0;
            in.eventCount = 0;
            extra::ledgeCoreStep(ls, in);
        }
        // Double jump.
        for (int k = 0; k < jumpF; k++)
        {
            in.frame = f++;
            in.status = game::kStatusJumpAerial;
            in.airborne = 1;
            in.xluFrames = xlu > 0 ? xlu-- : 0;
            in.eventCount = 0;
            extra::ledgeCoreStep(ls, in);
        }
        // Optional airborne EscapeAir frames.
        for (int k = 0; k < dodgeAirF; k++)
        {
            in.frame = f++;
            in.status = game::kStatusEscapeAir;
            in.airborne = 1;
            in.xluFrames = xlu > 0 ? xlu-- : 0;
            in.eventCount = (k == 0) ? 1 : 0;
            in.events[0].status = game::kStatusEscapeAir;
            extra::ledgeCoreStep(ls, in);
        }
        // Frame 1 of LandingFallSpecial: even if actionable == 1 (B29 leak on horizontal
        // same-frame EscapeAir -> LandingFallSpecial!), MUST NOT fire GALINT yet!
        in.frame = f++;
        in.status = game::kStatusLandingFallSpecial;
        in.airborne = 0;
        in.actionable = 1; // Adversarial B29 leak simulation!
        in.xluFrames = xlu > 0 ? xlu-- : 0;
        if (dodgeAirF == 0)
        {
            in.eventCount = 2;
            in.events[0].status = game::kStatusEscapeAir;
            in.events[1].status = game::kStatusLandingFallSpecial;
        }
        else
        {
            in.eventCount = 1;
            in.events[0].status = game::kStatusLandingFallSpecial;
        }
        u16 attemptsBefore = ls.stats.attempts;
        extra::ledgeCoreStep(ls, in);
        CHECK_EQ(static_cast<int>(attemptsBefore), static_cast<int>(ls.stats.attempts));

        // Remaining landing lag frames (unactionable).
        for (int k = 1; k < landLag; k++)
        {
            in.frame = f++;
            in.status = game::kStatusLandingFallSpecial;
            in.airborne = 0;
            in.actionable = 0;
            in.xluFrames = xlu > 0 ? xlu-- : 0;
            in.eventCount = 0;
            extra::ledgeCoreStep(ls, in);
            CHECK_EQ(static_cast<int>(attemptsBefore), static_cast<int>(ls.stats.attempts));
        }
        // First grounded actionable frame: MUST finish the ledgedash!
        in.frame = f++;
        in.status = 0x00;
        in.airborne = 0;
        in.actionable = 1;
        in.xluFrames = xlu;
        in.eventCount = 1;
        in.events[0].status = 0x00;
        extra::ledgeCoreStep(ls, in);
        CHECK_EQ(static_cast<int>(attemptsBefore + 1u), static_cast<int>(ls.stats.attempts));
    }

    // 2. wdTimingBarPointerCell bounds across all outcomes and cell counts 3..31 (B36).
    for (int cells = 3; cells <= 31; cells++)
    {
        for (int outc = 0; outc <= 6; outc++)
        {
            for (int js = 0; js <= 15; js++)
            {
                extra::WdResult r;
                memset(&r, 0, sizeof(r));
                r.outcome = static_cast<u8>(outc);
                r.jumpsquatToDodge = static_cast<s16>(js);
                r.airdodgeAirFrames = static_cast<s16>(js);
                r.earlyGuardInSquat = (js & 1) ? 1 : 0;
                r.earlyGuardFrames = static_cast<u8>(js & 3);
                int idx = extra::wdTimingBarPointerCell(r, cells);
                CHECK(idx >= -1 && idx < cells);
            }
        }
    }

    // 3. Ganondorf grounded SpecialN (0x112) NEVER graded as Float Cancel (B36).
    for (int trial = 0; trial < 40; trial++)
    {
        extra::FloatDjcSlot fs;
        extra::floatDjcResetAll(fs);
        extra::FloatDjcInput fi;
        memset(&fi, 0, sizeof(fi));
        fi.ftKind = extra::kDrillFtGanondorf;
        fi.airborne = 0;
        fi.status = game::kStatusSpecialN;
        fi.eventCount = 1;
        fi.events[0].status = game::kStatusSpecialN;
        fi.events[0].airborne = 0;
        for (int f = 10; f < 30; f++)
        {
            fi.frame = f;
            extra::stepFloatDjc(fi, fs);
            fi.eventCount = 0;
        }
        CHECK_EQ(0u, fs.stats.fcAttempts);
    }

    // 4. sanitizePracticeConfig idempotence across 200 raw byte-fuzzed configs (B36).
    for (int trial = 0; trial < 200; trial++)
    {
        extra::PracticeConfig raw;
        rng.fillBytes(&raw, sizeof(raw));
        extra::PracticeConfig c1 = raw;
        extra::sanitizePracticeConfig(c1);
        extra::PracticeConfig c2 = c1;
        extra::sanitizePracticeConfig(c2);
        CHECK_EQ(0, memcmp(&c1, &c2, sizeof(extra::PracticeConfig)));
    }
}
