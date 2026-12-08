// Colour overlays: which group applies and when Play Sound sounds
// (game::overlayGroup and game::overlaySoundDue, src/main/game/overlays.h).
// Not covered: the groups' own tests on the fighter and the colours (make
// test-osds), Show Collision's drawing and the sound itself (make test-display).
#include <string.h>

#include "host/test.h"
#include "main/game/overlays.h"
#include "main/game/tech_frames.h"

using namespace tm;
using namespace tm::game;

namespace {
    u8 s_groups[kOverlayGroupCount];

    void clearGroups()
    {
        memset(s_groups, kOverlayNone, sizeof(s_groups));
    }

    u32 bit(int g)
    {
        return 1u << g;
    }

    // One step: the group that applies with `active`, and whether Play Sound
    // sounds, given what applied before (`group`, updated).
    bool step(int& group, u32 active)
    {
        int now = overlayGroup(s_groups, active);
        bool due = overlaySoundDue(group, now, s_groups);
        group = now;
        return due;
    }
}

TEST(overlay_pick, the_last_active_group_with_a_choice_applies)
{
    clearGroups();
    CHECK_EQ(-1, overlayGroup(s_groups, 0xFFFFFFFFu));
    s_groups[kGroupActionable] = kOverlayRed;
    s_groups[kGroupWait] = kOverlayBlue;
    s_groups[kGroupIasa] = kOverlayNone;
    CHECK_EQ((int)kGroupWait, overlayGroup(s_groups, bit(kGroupActionable) | bit(kGroupWait) | bit(kGroupIasa)));
    CHECK_EQ((int)kGroupActionable, overlayGroup(s_groups, bit(kGroupActionable) | bit(kGroupIasa)));
    CHECK_EQ(-1, overlayGroup(s_groups, bit(kGroupIasa)));
    // Play Sound (index 1) wins like any other non-None value.
    s_groups[kGroupShieldStun] = kOverlaySound;
    CHECK_EQ((int)kGroupShieldStun, overlayGroup(s_groups, bit(kGroupWait) | bit(kGroupShieldStun)));
    // A value past the table is ignored.
    s_groups[kGroupShieldStun] = kOverlayChoiceCount;
    CHECK_EQ((int)kGroupWait, overlayGroup(s_groups, bit(kGroupWait) | bit(kGroupShieldStun)));
}

TEST(overlay_pick, play_sound_sounds_once_per_entry)
{
    clearGroups();
    s_groups[kGroupWait] = kOverlaySound;
    s_groups[kGroupDash] = kOverlayRed;
    int group = -1;
    CHECK(!step(group, 0));
    CHECK(step(group, bit(kGroupWait)));  // enters Wait
    CHECK(!step(group, bit(kGroupWait))); // stays
    CHECK(!step(group, bit(kGroupWait)));
    CHECK(!step(group, 0));               // leaves
    CHECK(step(group, bit(kGroupWait)));  // enters again
    CHECK(!step(group, bit(kGroupDash))); // another group applies
    CHECK(step(group, bit(kGroupWait)));  // back: one-shot compares the winning group
}

TEST(overlay_pick, a_more_specific_sound_group_sounds_again_and_so_does_returning)
{
    clearGroups();
    s_groups[kGroupActionable] = kOverlaySound;
    s_groups[kGroupIasa] = kOverlaySound;
    int group = -1;
    CHECK(step(group, bit(kGroupActionable)));
    CHECK(step(group, bit(kGroupActionable) | bit(kGroupIasa)));
    CHECK(!step(group, bit(kGroupActionable) | bit(kGroupIasa)));
    CHECK(step(group, bit(kGroupActionable)));
}

TEST(overlay_pick, a_sound_group_under_a_more_specific_one_is_silent)
{
    clearGroups();
    s_groups[kGroupActionable] = kOverlaySound;
    s_groups[kGroupWait] = kOverlayGreen;
    int group = -1;
    CHECK(!step(group, bit(kGroupActionable) | bit(kGroupWait)));
    CHECK(step(group, bit(kGroupActionable)));
}

TEST(overlay_pick, per_group_rising_edge_sound_three_pitch_and_color_coexistence)
{
    clearGroups();
    // Simultaneous visual color tint + Play Sound groups must NEVER clobber each other.
    s_groups[kGroupActionable] = kOverlayGreen;
    s_groups[kGroupCanFastfall] = kOverlaySound;
    s_groups[kGroupIasa] = kOverlaySound;
    s_groups[kGroupMissedLCancel] = kOverlaySound;
    s_groups[kGroupLedgeActionable] = kOverlaySound;

    // Color picker skips Play Sound groups so Actionable Green stays lit during Can Fastfall sound.
    u32 act = bit(kGroupActionable) | bit(kGroupCanFastfall);
    CHECK_EQ(static_cast<int>(kGroupActionable), overlayColorGroup(s_groups, act));

    // Per-group rising-edge audio mask: fires only on 0 -> 1 transitions per group.
    u32 prev = 0u;
    u32 cur = overlaySoundMask(s_groups, act);
    CHECK_EQ(bit(kGroupCanFastfall), overlaySoundDueMask(prev, s_groups, act));
    prev = cur;

    // Staying in Can Fastfall while entering IASA fires ONLY IASA (not Can Fastfall again).
    u32 act2 = act | bit(kGroupIasa);
    CHECK_EQ(bit(kGroupIasa), overlaySoundDueMask(prev, s_groups, act2));
    prev = overlaySoundMask(s_groups, act2);

    // Exiting Can Fastfall while IASA stays active must NOT falsely re-trigger IASA!
    u32 act3 = bit(kGroupActionable) | bit(kGroupIasa);
    CHECK_EQ(0u, overlaySoundDueMask(prev, s_groups, act3));
    prev = overlaySoundMask(s_groups, act3);

    // Re-entering Can Fastfall later fires cleanly again.
    CHECK_EQ(bit(kGroupCanFastfall), overlaySoundDueMask(prev, s_groups, act2));

    // Distinct 3-pitch dry Brawl SE mapping (kSoundBack=2, kSoundConfirm=1, kSoundMove=0).
    CHECK_EQ(2, overlaySoundForGroup(kGroupMissedLCancel));
    CHECK_EQ(1, overlaySoundForGroup(kGroupIasa));
    CHECK_EQ(1, overlaySoundForGroup(kGroupLedgeActionable));
    CHECK_EQ(1, overlaySoundForGroup(kGroupAutocancel));
    CHECK_EQ(1, overlaySoundForGroup(kGroupInvincible));
    CHECK_EQ(0, overlaySoundForGroup(kGroupCanFastfall));
    CHECK_EQ(0, overlaySoundForGroup(kGroupActionable));
    CHECK_EQ(0, overlaySoundForGroup(kGroupWait));
}

TEST(tech_frames, distinguishable_table_and_bounds)
{
    CHECK_EQ(8, techDistinguishable(0x00));  // Mario
    CHECK_EQ(4, techDistinguishable(0x06));  // Fox
    CHECK_EQ(10, techDistinguishable(0x09)); // Captain Falcon
    CHECK_EQ(3, techDistinguishable(0x0D));  // Zelda
    CHECK_EQ(4, techDistinguishable(0x0E));  // Sheik
    CHECK_EQ(8, techDistinguishable(0x0F));  // Popo
    CHECK_EQ(8, techDistinguishable(0x10));  // Nana
    CHECK_EQ(2, techDistinguishable(0x1E));  // Squirtle
    CHECK_EQ(kTechDistinguishableMissing, techDistinguishable(0x1C)); // Pokemon Trainer
    CHECK_EQ(8, techDistinguishable(0x31));                           // Wario-Man (shares Wario's tech anims)
    CHECK_EQ(kTechDistinguishableMissing, techDistinguishable(0x28)); // unused Dr. Mario slot
    CHECK_EQ(kTechDistinguishableMissing, techDistinguishable(-1));
    CHECK_EQ(kTechDistinguishableMissing, techDistinguishable(kTechDistinguishableCount));
}

TEST(tech_frames, invisibility_and_sound_rules)
{
    // Fox (dist 4), delay 0: visible 1..4, invisible 5..20, visible again at 21.
    for (int f = 1; f <= 25; f++)
    {
        CHECK_EQ(f >= 5 && f <= 20, techInvisFrame(f, 4, 0));
        CHECK_EQ(f == 4, techSoundFrame(f, 4));
    }
    // Fox (dist 4), delay 3: visible 1..7, invisible 8..20, visible again at 21.
    for (int f = 1; f <= 25; f++)
    {
        CHECK_EQ(f >= 8 && f <= 20, techInvisFrame(f, 4, 3));
    }
    // Mario (dist 8), delay 0 and delay 3; delay 15 pushes past frame 21 (never hidden).
    for (int f = 1; f <= 25; f++)
    {
        CHECK_EQ(f >= 9 && f <= 20, techInvisFrame(f, 8, 0));
        CHECK_EQ(f >= 12 && f <= 20, techInvisFrame(f, 8, 3));
        CHECK(!techInvisFrame(f, 8, 15));
        CHECK_EQ(f == 8, techSoundFrame(f, 8));
    }
    // Missing entry (-1): neither invisibility nor Tech Sound applies.
    for (int f = 1; f <= 25; f++)
    {
        CHECK(!techInvisFrame(f, kTechDistinguishableMissing, 0));
        CHECK(!techSoundFrame(f, kTechDistinguishableMissing));
    }
    // ProjectPunch get-ups (0-indexed subactionFrame): hidden for 5 + delay < subactionFrame < 20.
    for (int f = 0; f <= 25; f++)
    {
        CHECK_EQ(f >= 6 && f <= 19, getupInvisFrame(f, 0));
        CHECK_EQ(f >= 9 && f <= 19, getupInvisFrame(f, 3));
        CHECK(!getupInvisFrame(f, 15));
    }
}

TEST(tech_frames, flash_mode_hides_tumble_and_flashes_only_on_tell_frame)
{
    // Tumble (Damage_Fly..Damage_Fall) and knockdown (Down..Lay_Down) stay hidden.
    CHECK(techFlashHidden(0x45, 0x00, 1, 0, 4, 0));
    CHECK(techFlashHidden(0x49, 0x00, 1, 0, 4, 0));
    CHECK(techFlashHidden(0x4A, 0x00, 1, 0, 4, 0));
    CHECK(techFlashHidden(0x4D, 0x00, 1, 0, 4, 0));
    // Neutral Wait is visible.
    CHECK(!techFlashHidden(0x00, 0x00, 1, 0, 4, 0));

    // Fox Passive tech (motion 0xBE, dist 4), delay 0: flashes visible ONLY at frame 4, then visible >= 21.
    for (int f = 1; f <= 25; f++)
    {
        bool expectHidden = (f < 21) && (f != 4);
        CHECK_EQ(expectHidden, techFlashHidden(0x60, 0xBE, f, f - 1, 4, 0));
    }
    // Delay 3 shifts the flash frame to 4 + 3 = 7.
    for (int f = 1; f <= 25; f++)
    {
        bool expectHidden = (f < 21) && (f != 7);
        CHECK_EQ(expectHidden, techFlashHidden(0x61, 0xBF, f, f - 1, 4, 3));
    }
    // Getup animation (motion 0xAF): flashes visible ONLY at 0-indexed frame 5 + delay, then visible >= 20.
    for (int f = 0; f <= 25; f++)
    {
        bool expectHidden = (f < 20) && (f != 5);
        CHECK_EQ(expectHidden, techFlashHidden(0x51, 0xAF, f + 1, f, kTechDistinguishableMissing, 0));
    }
    // Missing dist on passive motion never hides indefinitely.
    CHECK(!techFlashHidden(0x60, 0xBE, 5, 4, kTechDistinguishableMissing, 0));
}

TEST(overlay_pick, iasa_ignores_frame1_entry_actionable_and_tracks_real_iasa)
{
    FighterFrame f;
    memset(&f, 0, sizeof(f));

    // Frame 1 of grounded attacks and specials entered from an actionable state:
    // tracker marks actionable=1 (entersActionable), while groups and cancel are 0.
    static const s16 kGroundAttacks[] = {
        kStatusAttack, kStatusAttackDash, kStatusAttackS3, kStatusAttackHi3, kStatusAttackLw3,
        kStatusAttackS4Start, kStatusAttackLw4Start, kStatusAttackHi4Start,
        kStatusSpecialN, kStatusSpecialS, kStatusSpecialHi, kStatusSpecialLw
    };
    for (unsigned i = 0; i < sizeof(kGroundAttacks) / sizeof(kGroundAttacks[0]); i++)
    {
        memset(&f, 0, sizeof(f));
        f.status = kGroundAttacks[i];
        f.actionable = 1;
        f.statusChanges = 1;
        CHECK(!overlayIasaActive(f));
    }

    // Frame 1 of an aerial with AirLanding/AirCliff open (0x00200 / 0x00600)
    // and actionable=1 from Jump/Fall -> AttackAir must NOT trigger IASA.
    memset(&f, 0, sizeof(f));
    f.status = kStatusAttackAirFirst;
    f.airborne = 1;
    f.actionable = 1;
    f.statusChanges = 1;
    f.groups = (1u << kGroupAirLanding) | (1u << kGroupAirCliff);
    CHECK(!overlayIasaActive(f));

    // Real grounded IASA (Allow Interrupt: groups 0x001fe, cancel=1).
    memset(&f, 0, sizeof(f));
    f.status = kStatusAttackLw3;
    f.actionable = 1;
    f.groups = 0x001feu;
    f.cancel = 1;
    CHECK(overlayIasaActive(f));

    // Real airborne IASA (Allow Interrupt: groups 0x7ce00, cancel=1).
    memset(&f, 0, sizeof(f));
    f.status = kStatusAttackAirFirst;
    f.airborne = 1;
    f.actionable = 1;
    f.groups = 0x7ce00u;
    f.cancel = 1;
    CHECK(overlayIasaActive(f));

    // Early/group-only interrupt (e.g. Enable Interrupt Group without Allow Interrupt).
    memset(&f, 0, sizeof(f));
    f.status = kStatusSpecialLw;
    f.groups = 1u << kGroupGroundJump;
    CHECK(overlayIasaActive(f));

    memset(&f, 0, sizeof(f));
    f.status = kStatusAttackAirFirst;
    f.airborne = 1;
    f.groups = 1u << kGroupAirJumpAerial;
    CHECK(overlayIasaActive(f));

    // Cancel-flag-only IASA.
    memset(&f, 0, sizeof(f));
    f.status = kStatusAttackS3;
    f.cancel = 1;
    CHECK(overlayIasaActive(f));

    // Wrong-situation groups do not trigger IASA when cancel is 0.
    memset(&f, 0, sizeof(f));
    f.status = kStatusAttackAirFirst;
    f.airborne = 1;
    f.groups = kGroundActionGroups;
    CHECK(!overlayIasaActive(f));

    memset(&f, 0, sizeof(f));
    f.status = kStatusAttackS3;
    f.airborne = 0;
    f.groups = kAirActionGroups;
    CHECK(!overlayIasaActive(f));

    // Hitlag or hitstun suppresses IASA even when groups and cancel are set.
    memset(&f, 0, sizeof(f));
    f.status = kStatusAttackLw3;
    f.groups = 0x001feu;
    f.cancel = 1;
    f.hitlag = 3;
    CHECK(!overlayIasaActive(f));
    f.hitlag = 0;
    f.hitstun = 5;
    CHECK(!overlayIasaActive(f));

    // Non-attack statuses (Wait, Landing, LandingAttackAir, EscapeAir, Catch,
    // Final Smash) never activate kGroupIasa even with groups and cancel set.
    static const s16 kNonAttack[] = {
        kStatusWait, kStatusLanding, kStatusLandingAttackAir, kStatusEscapeAir, kStatusCatch, kStatusFinal
    };
    for (unsigned i = 0; i < sizeof(kNonAttack) / sizeof(kNonAttack[0]); i++)
    {
        memset(&f, 0, sizeof(f));
        f.status = kNonAttack[i];
        f.groups = 0x001feu;
        f.cancel = 1;
        f.actionable = 1;
        CHECK(!overlayIasaActive(f));
    }
}

TEST(overlay_pick, actionable_follows_end_of_frame_state_not_frame1_entry)
{
    FighterFrame f;

    // 1. Free idle / movement / guard statuses are actionable outside stun.
    static const s16 kFree[] = {
        kStatusWait, kStatusWalk, kStatusWalkBrake, kStatusDash, kStatusRun,
        kStatusTurn, kStatusTurnDash, kStatusTurnRun, kStatusSquat, kStatusSquatWait,
        kStatusFall, kStatusFallAerial, kStatusGuardOn, kStatusGuard
    };
    for (unsigned i = 0; i < sizeof(kFree) / sizeof(kFree[0]); i++)
    {
        memset(&f, 0, sizeof(f));
        f.status = kFree[i];
        CHECK(overlayActionableActive(f));
        // Hitlag or hitstun suppresses even a free status.
        f.hitlag = 2;
        CHECK(!overlayActionableActive(f));
        f.hitlag = 0;
        f.hitstun = 4;
        CHECK(!overlayActionableActive(f));
    }

    // 2. Frame-1 move entry (tracker sets actionable=1 via entersActionable,
    // while end-of-frame groups and cancel are closed) must NOT light Actionable.
    static const s16 kFrame1Moves[] = {
        kStatusAttack, kStatusAttackDash, kStatusAttackS3, kStatusAttackLw3,
        kStatusAttackHi4Start, kStatusCatch, kStatusEscape, kStatusEscapeF,
        kStatusEscapeAir, kStatusSpecialN, kStatusSpecialLw
    };
    for (unsigned i = 0; i < sizeof(kFrame1Moves) / sizeof(kFrame1Moves[0]); i++)
    {
        memset(&f, 0, sizeof(f));
        f.status = kFrame1Moves[i];
        f.actionable = 1;
        f.statusChanges = 1;
        CHECK(!overlayActionableActive(f));
    }

    // Frame-1 aerial with only AirLanding / AirCliff open stays non-actionable.
    memset(&f, 0, sizeof(f));
    f.status = kStatusAttackAirFirst;
    f.airborne = 1;
    f.actionable = 1;
    f.groups = (1u << kGroupAirLanding) | (1u << kGroupAirCliff);
    CHECK(!overlayActionableActive(f));

    // 3. JumpSquat is never actionable, even with actionable=1 and JC groups open.
    memset(&f, 0, sizeof(f));
    f.status = kStatusJumpSquat;
    f.actionable = 1;
    f.groups = (1u << kGroupGroundCatch) | (1u << kGroupGroundSpecial);
    CHECK(!overlayActionableActive(f));

    // 4. GuardOff shield-drop lag enables jump early, so only GroundAttack / cancel opens it.
    memset(&f, 0, sizeof(f));
    f.status = kStatusGuardOff;
    f.actionable = 1;
    f.groups = 1u << kGroupGroundJump;
    CHECK(!overlayActionableActive(f));
    f.groups |= 1u << kGroupGroundAttack;
    CHECK(overlayActionableActive(f));
    f.groups = 0;
    f.cancel = 1;
    CHECK(overlayActionableActive(f));

    // 5. Same-frame hit (Wait -> GuardOn -> GuardDamage) never lights Actionable.
    memset(&f, 0, sizeof(f));
    f.status = kStatusGuardDamage;
    f.actionable = 1;
    f.shieldStun = 6;
    CHECK(!overlayActionableActive(f));

    // 6. Airborne Jump with air action groups, interruptible Landing, and real move IASA ARE actionable.
    memset(&f, 0, sizeof(f));
    f.status = kStatusJump;
    f.airborne = 1;
    f.groups = kAirActionGroups;
    CHECK(overlayActionableActive(f));

    memset(&f, 0, sizeof(f));
    f.status = kStatusLanding;
    f.groups = 0u;
    CHECK(!overlayActionableActive(f));
    f.groups = 0x001feu;
    CHECK(overlayActionableActive(f));

    memset(&f, 0, sizeof(f));
    f.status = kStatusAttackLw3;
    f.groups = 0x001feu;
    f.cancel = 1;
    CHECK(overlayActionableActive(f));
}
