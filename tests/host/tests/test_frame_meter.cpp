#include <string.h>

#include "extra/frame_meter_core.h"
#include "host/test.h"
#include "main/game/status_ids.h"
#include "main/settings.h"
#include "main/storage/areas.h"

TEST(frame_meter, ring_buffer_accumulates_durations_and_wraps_at_eight)
{
    using namespace tm::extra;
    using namespace tm::game;
    FrameMeterLogState st;
    frameMeterLogReset(st);
    CHECK_EQ(0, static_cast<int>(st.count));

    // Dash 12f -> JumpSq 3f -> Fair 24f -> Land 7f.
    s32 f = 100;
    for (int i = 0; i < 12; i++)
    {
        frameMeterLogPushFrame(st, f++, kStatusDash, 3, false, "Dash", "Dash");
    }
    for (int i = 0; i < 3; i++)
    {
        frameMeterLogPushFrame(st, f++, kStatusJumpSquat, 10, false, "JumpSquat", "JumpSquat");
    }
    for (int i = 0; i < 24; i++)
    {
        frameMeterLogPushFrame(st, f++, kStatusAttackAirFirst, 50, true, "AttackAir", "AttackAirF");
    }
    for (int i = 0; i < 7; i++)
    {
        frameMeterLogPushFrame(st, f++, kStatusLandingAttackAir, 24, false, "LandingAttackAir", "LandingAirF");
    }
    // Duplicate frame number is ignored cleanly.
    frameMeterLogPushFrame(st, f - 1, kStatusLandingAttackAir, 24, false, "LandingAttackAir", "LandingAirF");

    REQUIRE(st.count == 4);
    CHECK_EQ(4u, st.totalTransitions);

    const FrameMeterLogEntry* e0 = frameMeterLogAt(st, 0);
    const FrameMeterLogEntry* e1 = frameMeterLogAt(st, 1);
    const FrameMeterLogEntry* e2 = frameMeterLogAt(st, 2);
    const FrameMeterLogEntry* e3 = frameMeterLogAt(st, 3);
    REQUIRE(e0 != NULL && e1 != NULL && e2 != NULL && e3 != NULL);
    CHECK(strcmp(e0->label, "Dash") == 0);
    CHECK_EQ(12, static_cast<int>(e0->frames));
    CHECK_EQ(static_cast<int>(kStateNeutral), static_cast<int>(e0->stateClass));

    CHECK(strcmp(e1->label, "Jump") == 0);
    CHECK_EQ(3, static_cast<int>(e1->frames));
    CHECK_EQ(static_cast<int>(kStateLedgeAir), static_cast<int>(e1->stateClass));

    CHECK(strcmp(e2->label, "Fair") == 0);
    CHECK_EQ(24, static_cast<int>(e2->frames));
    CHECK_EQ(static_cast<int>(kStateAttack), static_cast<int>(e2->stateClass));

    CHECK(strcmp(e3->label, "LandA") == 0);
    CHECK_EQ(7, static_cast<int>(e3->frames));

    char pill[20];
    frameMeterFormatPill(*e2, pill, sizeof(pill));
    CHECK(strcmp(pill, "Fair 24f") == 0);

    // Push 6 more transitions to verify 8-entry ring wrap keeps the 8 newest.
    static const int kExtra[6] = {
        kStatusWait, kStatusGuard, kStatusEscapeAir, 0x49, 0x76, kStatusSpecialN
    };
    for (int i = 0; i < 6; i++)
    {
        frameMeterLogPushFrame(st, f++, kExtra[i], i, false, NULL, NULL);
    }
    REQUIRE(st.count == kFrameMeterLogCap);
    CHECK_EQ(10u, st.totalTransitions);
    CHECK(strcmp(frameMeterLogAt(st, 0)->label, "Fair") == 0);
    CHECK(strcmp(frameMeterLogAt(st, 3)->label, "Shield") == 0);
    CHECK_EQ(static_cast<int>(kStateDefense), static_cast<int>(frameMeterLogAt(st, 3)->stateClass));
    CHECK(strcmp(frameMeterLogAt(st, 5)->label, "Tumbl") == 0);
    CHECK_EQ(static_cast<int>(kStateHitstun), static_cast<int>(frameMeterLogAt(st, 5)->stateClass));
    CHECK(strcmp(frameMeterLogAt(st, 6)->label, "Ledge") == 0);
    CHECK_EQ(static_cast<int>(kStateLedgeAir), static_cast<int>(frameMeterLogAt(st, 6)->stateClass));
    CHECK(strcmp(frameMeterLogAt(st, 7)->label, "Neut-B") == 0);
    CHECK_EQ(static_cast<int>(kStateAttack), static_cast<int>(frameMeterLogAt(st, 7)->stateClass));
}

TEST(frame_meter, verified_brawl_status_labels_and_classes)
{
    using namespace tm::extra;
    char out[kFrameMeterLabelSize];

    // Down Smash (0x2D..0x2F) vs Up Smash (0x30..0x32).
    frameMeterShortLabel(0x2F, NULL, NULL, out);
    CHECK(strcmp(out, "D-Smsh") == 0);
    CHECK_EQ(static_cast<int>(kStateAttack), static_cast<int>(frameMeterClassify(0x2F, false)));

    frameMeterShortLabel(0x32, NULL, NULL, out);
    CHECK(strcmp(out, "U-Smsh") == 0);
    CHECK_EQ(static_cast<int>(kStateAttack), static_cast<int>(frameMeterClassify(0x32, false)));

    // Platform drop (Pass 0x72), Ledge grab (Cliff_Catch_Move 0x73, Cliff_Catch 0x74).
    frameMeterShortLabel(0x72, NULL, NULL, out);
    CHECK(strcmp(out, "Pass") == 0);
    CHECK_EQ(static_cast<int>(kStateLedgeAir), static_cast<int>(frameMeterClassify(0x72, false)));

    frameMeterShortLabel(0x73, NULL, NULL, out);
    CHECK(strcmp(out, "Ledge") == 0);
    CHECK_EQ(static_cast<int>(kStateLedgeAir), static_cast<int>(frameMeterClassify(0x73, true)));

    frameMeterShortLabel(0x74, NULL, NULL, out);
    CHECK(strcmp(out, "Ledge") == 0);
    CHECK_EQ(static_cast<int>(kStateLedgeAir), static_cast<int>(frameMeterClassify(0x74, true)));

    // Wall jump/cling (0x67..0x6C) and Footstool jump (0x6D) are Ledge/Air; Tread_Damage (0x6E..0x70) is Hitstun.
    CHECK_EQ(static_cast<int>(kStateLedgeAir), static_cast<int>(frameMeterClassify(0x6D, true)));
    CHECK_EQ(static_cast<int>(kStateHitstun), static_cast<int>(frameMeterClassify(0x6E, true)));

    // Grabs (0x34..0x3B), Throw (0x3C), Being Grabbed (Capture_Wait 0x3E).
    frameMeterShortLabel(0x34, NULL, NULL, out);
    CHECK(strcmp(out, "Grab") == 0);
    CHECK_EQ(static_cast<int>(kStateAttack), static_cast<int>(frameMeterClassify(0x34, false)));

    frameMeterShortLabel(0x3C, NULL, NULL, out);
    CHECK(strcmp(out, "Throw") == 0);
    CHECK_EQ(static_cast<int>(kStateAttack), static_cast<int>(frameMeterClassify(0x3C, false)));

    frameMeterShortLabel(0x3E, NULL, NULL, out);
    CHECK(strcmp(out, "Grabd") == 0);
    CHECK_EQ(static_cast<int>(kStateHitstun), static_cast<int>(frameMeterClassify(0x3E, false)));

    // Damage_Fall (0x49) and Down (0x4A..0x55).
    frameMeterShortLabel(0x49, NULL, NULL, out);
    CHECK(strcmp(out, "Tumbl") == 0);
    CHECK_EQ(static_cast<int>(kStateHitstun), static_cast<int>(frameMeterClassify(0x49, true)));

    frameMeterShortLabel(0x4A, NULL, NULL, out);
    CHECK(strcmp(out, "Down") == 0);
    CHECK_EQ(static_cast<int>(kStateHitstun), static_cast<int>(frameMeterClassify(0x4A, false)));

    // Stop_Wall (0x65) is wall bonk, NOT Tech / Defense (Passive ends at 0x64).
    frameMeterShortLabel(0x64, NULL, NULL, out);
    CHECK(strcmp(out, "Tech") == 0);
    CHECK_EQ(static_cast<int>(kStateDefense), static_cast<int>(frameMeterClassify(0x64, false)));

    frameMeterShortLabel(0x65, "StopWall", NULL, out);
    CHECK(strcmp(out, "Tech") != 0);
    CHECK(frameMeterClassify(0x65, false) != kStateDefense);

    // LandingFallSpecial (0x19) is distinct from LandingAttackAir (0x18).
    frameMeterShortLabel(0x18, NULL, NULL, out);
    CHECK(strcmp(out, "LandA") == 0);
    frameMeterShortLabel(0x19, NULL, NULL, out);
    CHECK(strcmp(out, "LandS") == 0);
    CHECK_EQ(static_cast<int>(kStateLedgeAir), static_cast<int>(frameMeterClassify(0x19, false)));
}

TEST(frame_meter, aerial_subactions_and_settings_layout_round_trip)
{
    using namespace tm::extra;
    char out[kFrameMeterLabelSize];
    frameMeterShortLabel(tm::game::kStatusAttackAirFirst, "AttackAir", "AttackAirN", out);
    CHECK(strcmp(out, "Nair") == 0);
    frameMeterShortLabel(tm::game::kStatusAttackAirFirst, "AttackAir", "AttackAirB", out);
    CHECK(strcmp(out, "Bair") == 0);
    frameMeterShortLabel(tm::game::kStatusAttackAirFirst, "AttackAir", "AttackAirHi", out);
    CHECK(strcmp(out, "Uair") == 0);
    frameMeterShortLabel(tm::game::kStatusAttackAirFirst, "AttackAir", "AttackAirLw", out);
    CHECK(strcmp(out, "Dair") == 0);

    // Settings layout invariant + sanitize clamp.
    CHECK_EQ(740u, static_cast<u32>(sizeof(tm::main::Settings)));
    CHECK_EQ(22u, static_cast<u32>(offsetof(tm::main::Settings, general.frameMeter)));

    tm::main::Settings s;
    memset(&s, 0, sizeof(s));
    s.general.frameMeter = 99;
    tm::main::sanitizeSettings(s);
    CHECK_EQ(static_cast<int>(tm::main::kFrameMeterOn), static_cast<int>(s.general.frameMeter));
}

TEST(frame_meter, sf6_dual_strip_phase_classification_advantage_and_ring_wrap)
{
    using namespace tm::extra;
    using namespace tm::game;
    FrameStripState sf;
    frameStripReset(sf);

    // P1 throws an aerial (2f startup, 2f active hitbox, 3f recovery);
    // CPU blocks on frame 102 and takes 7f shieldstun -> P1 is +2f advantage!
    s32 f = 100;
    // f=100..101: P1 startup, CPU actionable.
    frameStripPushDualFrame(sf, f++, kStatusAttackAirFirst, false, false, false, kStatusGuard, true, false, false);
    frameStripPushDualFrame(sf, f++, kStatusAttackAirFirst, false, false, false, kStatusGuard, true, false, false);
    // f=102..103: P1 active hitbox, CPU enters shieldstun.
    frameStripPushDualFrame(sf, f++, kStatusAttackAirFirst, false, true, false, kStatusGuardDamage, false, false, true);
    frameStripPushDualFrame(sf, f++, kStatusAttackAirFirst, false, true, false, kStatusGuardDamage, false, false, true);
    // f=104..106: P1 recovery, CPU still in shieldstun.
    frameStripPushDualFrame(sf, f++, kStatusAttackAirFirst, false, false, false, kStatusGuardDamage, false, false, true);
    frameStripPushDualFrame(sf, f++, kStatusAttackAirFirst, false, false, false, kStatusGuardDamage, false, false, true);
    frameStripPushDualFrame(sf, f++, kStatusAttackAirFirst, false, false, false, kStatusGuardDamage, false, false, true);
    // f=107..108: P1 actionable (gap!), CPU still in shieldstun (2f advantage).
    frameStripPushDualFrame(sf, f++, kStatusWait, true, false, false, kStatusGuardDamage, false, false, true);
    frameStripPushDualFrame(sf, f++, kStatusWait, true, false, false, kStatusGuardDamage, false, false, true);
    // f=109: Both actionable -> exchange settles at +2f.
    frameStripPushDualFrame(sf, f++, kStatusWait, true, false, false, kStatusWait, true, false, false);

    CHECK_EQ(10, static_cast<int>(sf.filled));
    CHECK_EQ(static_cast<int>(kFmCellStartup), static_cast<int>(frameStripCellAt(sf, 0, 0)));
    CHECK_EQ(static_cast<int>(kFmCellStartup), static_cast<int>(frameStripCellAt(sf, 0, 1)));
    CHECK_EQ(static_cast<int>(kFmCellActive), static_cast<int>(frameStripCellAt(sf, 0, 2)));
    CHECK_EQ(static_cast<int>(kFmCellActive), static_cast<int>(frameStripCellAt(sf, 0, 3)));
    CHECK_EQ(static_cast<int>(kFmCellRecovery), static_cast<int>(frameStripCellAt(sf, 0, 4)));
    CHECK_EQ(static_cast<int>(kFmCellGap), static_cast<int>(frameStripCellAt(sf, 0, 7)));
    CHECK_EQ(static_cast<int>(kFmCellStun), static_cast<int>(frameStripCellAt(sf, 1, 2)));
    CHECK_EQ(static_cast<int>(kFmCellStun), static_cast<int>(frameStripCellAt(sf, 1, 8)));
    CHECK_EQ(1, static_cast<int>(sf.hasAdvantage));
    CHECK_EQ(2, static_cast<int>(sf.advantage));

    // Push 30 more frames to verify 32-cell ring wrap keeps newest 32 cells.
    for (int i = 0; i < 30; i++)
    {
        frameStripPushDualFrame(sf, f++, kStatusWait, true, false, false, kStatusWait, true, false, false);
    }
    CHECK_EQ(kFmMaxCells, static_cast<int>(sf.filled));
    CHECK_EQ(static_cast<int>(kFmCellEmpty), static_cast<int>(frameStripCellAt(sf, 0, kFmMaxCells - 1)));

    // 4P attacker-hitlag exclusion: P1 hitting P3/P4 incurs attacker hitlag only
    // (hitstun == 0, shieldStun == 0, hitReceived == 0, shieldReceived == 0).
    // frameStripIsDefenderStun must return false so idle P2 never triggers a bogus exchange.
    CHECK(!frameStripIsDefenderStun(kStatusAttackAirFirst, 0, 0, 0, 0));
    CHECK(frameStripIsDefenderStun(kStatusGuardDamage, 0, 0, 0, 0));
    CHECK(frameStripIsDefenderStun(kStatusWait, 5, 0, 0, 0));
    CHECK(frameStripIsDefenderStun(kStatusWait, 0, 4, 0, 0));
    CHECK(frameStripIsDefenderStun(kStatusWait, 0, 0, 1, 0));
    CHECK(frameStripIsDefenderStun(kStatusWait, 0, 0, 0, 1));

    FrameStripState sf4p;
    frameStripReset(sf4p);
    s32 f4 = 500;
    for (int i = 0; i < 6; i++)
    {
        bool stun0 = frameStripIsDefenderStun(kStatusAttackAirFirst, 0, 0, 0, 0);
        bool stun1 = frameStripIsDefenderStun(kStatusWait, 0, 0, 0, 0);
        frameStripPushDualFrame(sf4p, f4++, kStatusAttackAirFirst, false, i == 2, stun0, kStatusWait, true, false, stun1);
    }
    frameStripPushDualFrame(sf4p, f4++, kStatusWait, true, false, false, kStatusWait, true, false, false);
    CHECK_EQ(0, static_cast<int>(sf4p.hasAdvantage));
    CHECK_EQ(0, static_cast<int>(sf4p.activeExchange));

    // Actionable Damage_Fall (0x49), Capture_Jump (0x41), and grounded Down*
    // (0x4A..0x53) with hitstun == 0 must NEVER register as defender stun or
    // emit a bogus 0f advantage or gold stun cells; Down_Damage (0x54) and
    // Down_Reflect_Lr (0x55) ARE defender stun even when hitstun == 0.
    CHECK(!frameStripIsDefenderStun(0x40, 0, 0, 0, 0)); // Capture_Cut (grounded grab release)
    CHECK(!frameStripIsDefenderStun(0x41, 0, 0, 0, 0)); // Capture_Jump (aerial grab release)
    CHECK(!frameStripIsDefenderStun(0x49, 0, 0, 0, 0));
    CHECK(!frameStripIsDefenderStun(0x4D, 0, 0, 0, 0));
    CHECK(!frameStripIsDefenderStun(0x4F, 0, 0, 0, 0));
    CHECK(!frameStripIsDefenderStun(0x53, 0, 0, 0, 0)); // Down_Stand_Attack
    CHECK(frameStripIsDefenderStun(0x54, 0, 0, 0, 0));  // Down_Damage (jab lock)
    CHECK(frameStripIsDefenderStun(0x55, 0, 0, 0, 0));  // Down_Reflect_Lr
    CHECK(frameStripIsDefenderStun(0x49, 12, 0, 0, 0)); // genuine hitstun still counts
    CHECK(frameStripIsDefenderStun(0x43, 0, 0, 0, 0));  // Damage..Damage_Fly still count
    CHECK(frameStripIsDefenderStun(0x3E, 0, 0, 0, 0));  // Capture_Wait (grabbed) still counts
    CHECK_EQ(static_cast<int>(kFmCellRecovery), static_cast<int>(frameStripClassifyCell(0x4F, false, false, false, false)));

    FrameStripState sfTc;
    frameStripReset(sfTc);
    s32 ft = 700;
    for (int i = 0; i < 8; i++)
    {
        bool stun1 = frameStripIsDefenderStun(0x49, 0, 0, 0, 0);
        frameStripPushDualFrame(sfTc, ft++, kStatusWait, true, false, false, 0x49, true, false, stun1);
    }
    for (int i = 0; i < 6; i++)
    {
        bool stun1 = frameStripIsDefenderStun(0x4D, 0, 0, 0, 0);
        frameStripPushDualFrame(sfTc, ft++, kStatusWait, true, false, false, 0x4D, false, false, stun1);
    }
    frameStripPushDualFrame(sfTc, ft++, kStatusWait, true, false, false, kStatusWait, true, false, false);
    CHECK_EQ(0, static_cast<int>(sfTc.hasAdvantage));
    CHECK_EQ(0, static_cast<int>(sfTc.activeExchange));
    for (int i = 0; i < static_cast<int>(sfTc.filled); i++)
    {
        CHECK(frameStripCellAt(sfTc, 1, i) != kFmCellStun);
    }

    // Grab active-frame detection + dead matte whiff endlag:
    // Catch (0x34): startup -> active grab (kFmCellGrab, Magenta-Purple) -> vulnerable lag (kFmCellRecovery, Dead Ash).
    FrameStripState sfGrab;
    frameStripReset(sfGrab);
    s32 fg = 900;
    frameStripPushDualFrame(sfGrab, fg++, 0x34, false, false, false, kStatusWait, true, false, false, false, false, false);
    frameStripPushDualFrame(sfGrab, fg++, 0x34, false, false, false, kStatusWait, true, false, false, false, false, false);
    frameStripPushDualFrame(sfGrab, fg++, 0x34, false, false, false, kStatusWait, true, false, false, true, false, false);
    frameStripPushDualFrame(sfGrab, fg++, 0x34, false, false, false, kStatusWait, true, false, false, true, false, false);
    frameStripPushDualFrame(sfGrab, fg++, 0x34, false, false, false, kStatusWait, true, false, false, false, false, false);
    CHECK_EQ(static_cast<int>(kFmCellStartup), static_cast<int>(frameStripCellKind(frameStripCellAt(sfGrab, 0, 0))));
    CHECK_EQ(static_cast<int>(kFmCellGrab), static_cast<int>(frameStripCellKind(frameStripCellAt(sfGrab, 0, 2))));
    CHECK_EQ(static_cast<int>(kFmCellGrab), static_cast<int>(frameStripCellKind(frameStripCellAt(sfGrab, 0, 3))));
    CHECK_EQ(static_cast<int>(kFmCellRecovery), static_cast<int>(frameStripCellKind(frameStripCellAt(sfGrab, 0, 4))));
    CHECK_EQ(0xCC4CF5FFu, frameStripCellColor(frameStripCellAt(sfGrab, 0, 2)));
    CHECK_EQ(0x5B5F68FFu, frameStripCellColor(frameStripCellAt(sfGrab, 0, 4)));

    // Ledgedash XLU sync: Ledge (XLU) -> Drop (XLU) -> Jump (XLU) -> Airdodge (XLU) -> Land (XLU) -> GALINT -> Idle.
    FrameStripState sfLedge;
    frameStripReset(sfLedge);
    s32 fl = 1000;
    frameStripPushDualFrame(sfLedge, fl++, kStatusCliffWait, false, false, false, kStatusWait, true, false, false, false, true, false);
    frameStripPushDualFrame(sfLedge, fl++, kStatusFall, false, false, false, kStatusWait, true, false, false, false, true, false);
    frameStripPushDualFrame(sfLedge, fl++, kStatusJumpAerial, false, false, false, kStatusWait, true, false, false, false, true, false);
    frameStripPushDualFrame(sfLedge, fl++, kStatusEscapeAir, false, false, false, kStatusWait, true, false, false, false, true, false);
    frameStripPushDualFrame(sfLedge, fl++, kStatusLandingFallSpecial, false, false, false, kStatusWait, true, false, false, false, true, false);
    frameStripPushDualFrame(sfLedge, fl++, kStatusWait, true, false, false, kStatusWait, true, false, false, false, true, false);
    frameStripPushDualFrame(sfLedge, fl++, kStatusWait, true, false, false, kStatusWait, true, false, false, false, false, false);
    CHECK_EQ(static_cast<int>(kFmCellLedge), static_cast<int>(frameStripCellKind(frameStripCellAt(sfLedge, 0, 0))));
    CHECK(frameStripCellHasXlu(frameStripCellAt(sfLedge, 0, 0)));
    CHECK_EQ(static_cast<int>(kFmCellLedgeDrop), static_cast<int>(frameStripCellKind(frameStripCellAt(sfLedge, 0, 1))));
    CHECK(frameStripCellHasXlu(frameStripCellAt(sfLedge, 0, 1)));
    CHECK_EQ(static_cast<int>(kFmCellJump), static_cast<int>(frameStripCellKind(frameStripCellAt(sfLedge, 0, 2))));
    CHECK_EQ(static_cast<int>(kFmCellDodge), static_cast<int>(frameStripCellKind(frameStripCellAt(sfLedge, 0, 3))));
    CHECK_EQ(static_cast<int>(kFmCellRecovery), static_cast<int>(frameStripCellKind(frameStripCellAt(sfLedge, 0, 4))));
    CHECK(frameStripCellHasXlu(frameStripCellAt(sfLedge, 0, 4)));
    CHECK_EQ(static_cast<int>(kFmCellGalint), static_cast<int>(frameStripCellKind(frameStripCellAt(sfLedge, 0, 5))));
    CHECK_EQ(static_cast<int>(kFmCellEmpty), static_cast<int>(frameStripCellKind(frameStripCellAt(sfLedge, 0, 6))));

    // Out-of-play fighters (Standby / Dead) stay matte empty even with global XLU active.
    CHECK_EQ(static_cast<int>(kFmCellEmpty),
             static_cast<int>(frameStripClassifyCell(kStatusStandby, true, false, false, false, false, true, false)));
    CHECK_EQ(static_cast<int>(kFmCellEmpty),
             static_cast<int>(frameStripClassifyCell(kStatusDead, false, false, false, false, false, true, false)));

    // J9: Rewound frame (frame < lastFrame) is ignored cleanly without corrupting strip/log.
    u8 filledBefore = sfLedge.filled;
    frameStripPushDualFrame(sfLedge, fl - 5, kStatusAttackAirFirst, false, true, false, kStatusDamage, false, false, true);
    CHECK_EQ(static_cast<int>(filledBefore), static_cast<int>(sfLedge.filled));
    FrameMeterLogState al;
    frameMeterLogReset(al);
    frameMeterLogPushFrame(al, 100, kStatusWait, 0, false, "Wait", "");
    CHECK_EQ(1, static_cast<int>(al.count));
    frameMeterLogPushFrame(al, 95, kStatusDash, 0, false, "Dash", "");
    CHECK_EQ(1, static_cast<int>(al.count));
}

TEST(frame_meter, sf6_frame1_attack_classifies_startup_while_preserving_advantage_and_iasa)
{
    using namespace tm::extra;
    using namespace tm::game;

    // Frame 1 of grounded attacks, grabs, specials, and aerials entered from an
    // actionable status has intra-frame actionable=true (entersActionable), but
    // no action interrupt group or cancel open -> cell actionability MUST be false.
    static const int kMoveEntries[] = {
        kStatusAttack, kStatusAttackDash, kStatusAttackS3, kStatusAttackHi3, kStatusAttackLw3,
        kStatusAttackS4Start, kStatusAttackHi4Start, kStatusAttackLw4Start,
        kStatusCatch, kStatusCatch + 1, kStatusCatch + 2,
        kStatusSpecialN, kStatusSpecialS, kStatusSpecialHi, kStatusSpecialLw
    };
    for (unsigned i = 0; i < sizeof(kMoveEntries) / sizeof(kMoveEntries[0]); i++)
    {
        CHECK(!frameStripCellActionable(kMoveEntries[i], false, 0u, 0u, 0, 0, true));
    }
    // Frame 1 of an aerial with only AirLanding/AirCliff enabled is still Startup.
    CHECK(!frameStripCellActionable(kStatusAttackAirFirst, true,
                             (1u << kGroupAirLanding) | (1u << kGroupAirCliff), 0u, 0, 0, true));

    // Real end-of-move IASA (action groups or cancel open, outside hitlag/hitstun) IS actionable.
    CHECK(frameStripCellActionable(kStatusAttackLw3, false, kGroundActionGroups, 0u, 0, 0, true));
    CHECK(frameStripCellActionable(kStatusAttackS3, false, 0u, 1u, 0, 0, true));
    CHECK(frameStripCellActionable(kStatusAttackAirFirst, true, kAirActionGroups, 0u, 0, 0, true));
    // Hitlag/hitstun suppresses IASA cell actionability.
    CHECK(!frameStripCellActionable(kStatusAttackLw3, false, kGroundActionGroups, 1u, 3, 0, true));
    CHECK(!frameStripCellActionable(kStatusAttackLw3, false, kGroundActionGroups, 1u, 0, 4, true));
    // Non-move statuses pass through intra-frame actionability unchanged.
    CHECK(frameStripCellActionable(kStatusWait, false, 0u, 0u, 0, 0, true));
    CHECK(!frameStripCellActionable(kStatusLandingAttackAir, false, 0u, 0u, 0, 0, false));

    // End-to-end strip test: frame-1 tilt entry classifies as Startup (not Empty),
    // real IASA classifies as Empty, and a frame-1 reversal attack out of shieldstun
    // still records exact Frame Advantage while displaying Startup on frame 1.
    FrameStripState sf;
    frameStripReset(sf);
    s32 f = 200;
    // f=200: P1 Wait -> D-Tilt frame 1 (intra act=true, cellAct=false).
    bool ca0 = frameStripCellActionable(kStatusAttackLw3, false, 0u, 0u, 0, 0, true);
    frameStripPushDualFrame(sf, f++, kStatusAttackLw3, true, false, false,
                     kStatusGuard, true, false, false,
                     false, false, false, false, false, false, ca0 ? 1 : 0, 1);
    // f=201: D-Tilt active hitbox hits CPU shield.
    frameStripPushDualFrame(sf, f++, kStatusAttackLw3, false, true, false,
                     kStatusGuardDamage, false, false, true,
                     false, false, false, false, false, false, 0, 0);
    // f=202: D-Tilt recovery, CPU in shieldstun.
    frameStripPushDualFrame(sf, f++, kStatusAttackLw3, false, false, false,
                     kStatusGuardDamage, false, false, true,
                     false, false, false, false, false, false, 0, 0);
    // f=203: D-Tilt enters real IASA (ground action groups + cancel), CPU still in shieldstun (+1f gap).
    bool iasaAct = frameStripCellActionable(kStatusAttackLw3, false, kGroundActionGroups, 1u, 0, 0, true);
    frameStripPushDualFrame(sf, f++, kStatusAttackLw3, true, false, false,
                     kStatusGuardDamage, false, false, true,
                     false, false, false, false, false, false, iasaAct ? 1 : 0, 0);
    // f=204: CPU exits shieldstun directly into frame-1 Shield Grab (intra act1=true, cellAct1=false!).
    bool grabF1Cell = frameStripCellActionable(kStatusCatch, false, 0u, 0u, 0, 0, true);
    frameStripPushDualFrame(sf, f++, kStatusWait, true, false, false,
                     kStatusCatch, true, false, false,
                     false, false, false, false, false, false, 1, grabF1Cell ? 1 : 0);

    CHECK_EQ(static_cast<int>(kFmCellStartup), static_cast<int>(frameStripCellKind(frameStripCellAt(sf, 0, 0))));
    CHECK_EQ(static_cast<int>(kFmCellActive), static_cast<int>(frameStripCellKind(frameStripCellAt(sf, 0, 1))));
    CHECK_EQ(static_cast<int>(kFmCellRecovery), static_cast<int>(frameStripCellKind(frameStripCellAt(sf, 0, 2))));
    CHECK_EQ(static_cast<int>(kFmCellGap), static_cast<int>(frameStripCellKind(frameStripCellAt(sf, 0, 3))));
    // CPU's frame-1 reversal Catch renders Startup (not Empty) AND settles exchange at +1f!
    CHECK_EQ(static_cast<int>(kFmCellStartup), static_cast<int>(frameStripCellKind(frameStripCellAt(sf, 1, 4))));
    CHECK_EQ(1, static_cast<int>(sf.hasAdvantage));
    CHECK_EQ(1, static_cast<int>(sf.advantage));
}

TEST(frame_meter, live_move_frame_data_card_latches_and_formats)
{
    using namespace tm::extra;
    using namespace tm::game;
    MoveFrameCard card;
    memset(&card, 0, sizeof(card));
    char buf[56];
    formatMoveFrameCard(card, buf, sizeof(buf));
    CHECK_STR("", buf);

    // Idle Wait with no hit/body windows does not latch.
    CHECK(!moveFrameCardLatch(card, kStatusWait, 0, "Wait1", 60, 0, NULL, NULL, NULL, 0, NULL, NULL, -1.0f));
    CHECK_EQ(0, static_cast<int>(card.valid));

    // F-Tilt with Hit 5-7, IASA 26, Total 32 latches and formats cleanly.
    const float hOn[1] = {4.0f};
    const float hOff[1] = {7.0f};
    const u8 hKind[1] = {0u};
    CHECK(moveFrameCardLatch(card, kStatusAttackS3, 40, "AttackS3S", 32, 1, hOn, hOff, hKind, 0, NULL, NULL, 25.0f));
    CHECK_EQ(1, static_cast<int>(card.valid));
    CHECK_EQ(5, static_cast<int>(card.startup));
    CHECK_EQ(7, static_cast<int>(card.activeEnd));
    CHECK_EQ(26, static_cast<int>(card.iasa));
    CHECK_EQ(32, static_cast<int>(card.total));
    formatMoveFrameCard(card, buf, sizeof(buf));
    CHECK_STR("F-Tilt  Hit 5-7  IASA 26  Tot 32", buf);

    // Duplicate frame of same move is a no-op; returning to Wait preserves latched card.
    CHECK(!moveFrameCardLatch(card, kStatusAttackS3, 40, "AttackS3S", 32, 1, hOn, hOff, hKind, 0, NULL, NULL, 25.0f));
    CHECK(!moveFrameCardLatch(card, kStatusWait, 0, "Wait1", 60, 0, NULL, NULL, NULL, 0, NULL, NULL, -1.0f));
    CHECK_EQ(1, static_cast<int>(card.valid));

    // Grab with XLU frames formats Grab + XLU + Tot cleanly.
    const float gOn[1] = {6.0f};
    const float gOff[1] = {8.0f};
    const u8 gKind[1] = {1u};
    const float bOn[1] = {0.0f};
    const float bOff[1] = {4.0f};
    CHECK(moveFrameCardLatch(card, kStatusCatch, 55, "Catch", 30, 1, gOn, gOff, gKind, 1, bOn, bOff, -1.0f));
    formatMoveFrameCard(card, buf, sizeof(buf));
    CHECK_STR("Grab  Grab 7-8  XLU 1-4  Tot 30", buf);
}

TEST(frame_meter, sf6_exchange_timeout_closes_gap_on_long_unactionable_opponent)
{
    using namespace tm::extra;
    using namespace tm::game;
    FrameStripState sf;
    frameStripReset(sf);
    s32 f = 100;
    // Frame 100: P1 strikes CPU into hitstun (exchange begins).
    frameStripPushDualFrame(sf, f++, kStatusAttackS3, false, true, false, kStatusDamage, false, false, true);
    CHECK_EQ(1, static_cast<int>(sf.activeExchange));
    // Frame 101: P1 returns to neutral Wait while CPU remains unactionable (e.g., KO/Dead).
    for (int i = 0; i < 65; i++)
    {
        frameStripPushDualFrame(sf, f++, kStatusWait, true, false, false, kStatusDead, false, false, false);
    }
    // Exchange must close once diff >= 60 (no eternal emerald green neutral gap!).
    CHECK_EQ(0, static_cast<int>(sf.activeExchange));
    u8 latestP0 = frameStripCellKind(frameStripCellAt(sf, 0, static_cast<int>(sf.filled) - 1));
    CHECK_EQ(static_cast<int>(kFmCellEmpty), static_cast<int>(latestP0));
}
