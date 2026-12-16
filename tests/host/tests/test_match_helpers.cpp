// Match helper, training patch, names, and helper core tests.
#include "common/credits_modal.h"
#include "host/card.h"
#include "host/fakes.h"
#include "host/mem.h"
#include "host/test.h"
#include "main/cpu/nana_throw_core.h"
#include "main/game/ready_go_skip.h"
#include "main/game/status_ids.h"
#include "main/game/techniques.h"
#include "main/game/training_controller.h"
#include "main/game/training_damage.h"
#include "main/lab.h"
#include "main/record/start_state.h"
#include "main/settings.h"
#include "main/storage/areas.h"
#include "main/storage/file_io.h"
#include "main/storage/format.h"
#include "main/storage/settings_file.h"
#include "main/storage/storage.h"
#include "main/ui/info_display.h"
#include "main/ui/lab_menu.h"
#include "main/ui/pages/pages.h"
#include "main/ui/wall_info_core.h"
#include "menu/menu_strings.h"
#include "menu/names.h"
#include "shared/drill_session.h"
#include <if/if_mngr.h>
#include <stddef.h>
#include <string.h>

// ---- test_training_controller.cpp ----
namespace tr_ctrl_unit {
using namespace tm;

namespace {
    const u32 kSite = 0x80962D0Cu;
    const u32 kOrig = 0x8B1BFFFFu;
    const u32 kSkip = 0x48000170u;

    void setUp(bool training)
    {
        host::fakes::reset();
        host::fakes::match().training = training;
        host::mem::setWord(kSite, kOrig);
        game::trainingControllerRestore();
        host::fakes::clearCacheOps();
    }
}

TEST(training_controller, two_owners_share_patch_until_both_release)
{
    setUp(true);
    CHECK_EQ(0u, game::trainingControllerOwners());
    CHECK_EQ(kOrig, host::mem::word(kSite));

    game::trainingControllerSuppress(game::kControllerOwnerControlledBy, true);
    CHECK_EQ(kSkip, host::mem::word(kSite));
    CHECK_EQ(static_cast<u32>(game::kControllerOwnerControlledBy), game::trainingControllerOwners());
    CHECK_EQ(2, host::fakes::cacheOpCount());

    host::fakes::clearCacheOps();
    game::trainingControllerSuppress(game::kControllerOwnerRecord, true);
    CHECK_EQ(kSkip, host::mem::word(kSite));
    CHECK_EQ(static_cast<u32>(game::kControllerOwnerControlledBy | game::kControllerOwnerRecord),
             game::trainingControllerOwners());
    CHECK_EQ(0, host::fakes::cacheOpCount());

    // Dropping Controlled By while Record still owns keeps the patch intact with zero cache flushes.
    game::trainingControllerSuppress(game::kControllerOwnerControlledBy, false);
    CHECK_EQ(kSkip, host::mem::word(kSite));
    CHECK_EQ(static_cast<u32>(game::kControllerOwnerRecord), game::trainingControllerOwners());
    CHECK_EQ(0, host::fakes::cacheOpCount());

    // Dropping the last owner restores the original instruction.
    game::trainingControllerSuppress(game::kControllerOwnerRecord, false);
    CHECK_EQ(kOrig, host::mem::word(kSite));
    CHECK_EQ(0u, game::trainingControllerOwners());
    CHECK_EQ(2, host::fakes::cacheOpCount());
}

TEST(training_controller, restores_without_training_gate_and_on_detach)
{
    setUp(false);
    // Outside Training: never patches.
    game::trainingControllerSuppress(game::kControllerOwnerControlledBy, true);
    CHECK_EQ(kOrig, host::mem::word(kSite));
    game::trainingControllerRestore();

    // Patched in Training, then Training ends before unpatch: still restores.
    setUp(true);
    game::trainingControllerSuppress(game::kControllerOwnerRecord, true);
    CHECK_EQ(kSkip, host::mem::word(kSite));
    host::fakes::match().training = false;
    game::trainingControllerSuppress(game::kControllerOwnerRecord, false);
    CHECK_EQ(kOrig, host::mem::word(kSite));

    // Detach restore clears both owners and restores even outside Training.
    setUp(true);
    game::trainingControllerSuppress(game::kControllerOwnerControlledBy, true);
    game::trainingControllerSuppress(game::kControllerOwnerRecord, true);
    CHECK_EQ(kSkip, host::mem::word(kSite));
    host::fakes::match().training = false;
    game::trainingControllerRestore();
    CHECK_EQ(0u, game::trainingControllerOwners());
    CHECK_EQ(kOrig, host::mem::word(kSite));
}

TEST(training_controller, unknown_word_is_left_alone_on_patch_and_restore)
{
    setUp(true);
    host::mem::setWord(kSite, 0x60000000u);
    game::trainingControllerSuppress(game::kControllerOwnerControlledBy, true);
    CHECK_EQ(0x60000000u, host::mem::word(kSite));
    game::trainingControllerSuppress(game::kControllerOwnerControlledBy, false);
    CHECK_EQ(0x60000000u, host::mem::word(kSite));
    game::trainingControllerRestore();
    CHECK_EQ(0x60000000u, host::mem::word(kSite));
    // Re-checked on the next match after restore cleared the refusal.
    host::mem::setWord(kSite, kOrig);
    game::trainingControllerSuppress(game::kControllerOwnerRecord, true);
    CHECK_EQ(kSkip, host::mem::word(kSite));
    game::trainingControllerRestore();
    CHECK_EQ(kOrig, host::mem::word(kSite));
}
} // namespace tr_ctrl_unit

namespace ready_go_unit {
using namespace tm;
namespace {
    const u32 kS0 = 0x8095117Cu, kO0 = 0x3C60805Au, kP0 = 0x480000B4u;
    const u32 kS1 = 0x80951238u, kO1 = 0xC01F0000u, kP1 = 0x480000D8u;
    const u32 kS2 = 0x8095136Cu, kO2 = 0x807E0044u, kP2 = 0x48000068u;

    void setUp(bool training)
    {
        host::fakes::reset();
        host::fakes::match().training = training;
        host::mem::setWord(kS0, kO0);
        host::mem::setWord(kS1, kO1);
        host::mem::setWord(kS2, kO2);
        game::readyGoSkipRestore();
        host::fakes::clearCacheOps();
    }
}

TEST(ready_go_skip, policy_gates_default_off_training_and_timed_challenges)
{
    CHECK(!game::readyGoSkipAllowed(true, 0, 0));
    CHECK(!game::readyGoSkipAllowed(false, 1, 0));
    CHECK(game::readyGoSkipAllowed(true, 1, 0));
    CHECK(game::readyGoSkipAllowed(true, 1, drills::kDrillLedgedash));
    CHECK(game::readyGoSkipAllowed(true, 1, drills::kDrillPowershield));
    CHECK(!game::readyGoSkipAllowed(true, 1, drills::kDrillBreakTargets));
}

TEST(ready_go_skip, applies_verified_3_word_patch_and_restores_cleanly)
{
    setUp(true);
    CHECK(!game::readyGoSkipPatched());
    game::readyGoSkipApply(true);
    CHECK(game::readyGoSkipPatched());
    CHECK_EQ(kP0, host::mem::word(kS0));
    CHECK_EQ(kP1, host::mem::word(kS1));
    CHECK_EQ(kP2, host::mem::word(kS2));
    CHECK_EQ(6, host::fakes::cacheOpCount());

    host::fakes::clearCacheOps();
    game::readyGoSkipApply(true);
    CHECK_EQ(0, host::fakes::cacheOpCount());

    host::fakes::match().training = false;
    game::readyGoSkipRestore();
    CHECK(!game::readyGoSkipPatched());
    CHECK_EQ(kO0, host::mem::word(kS0));
    CHECK_EQ(kO1, host::mem::word(kS1));
    CHECK_EQ(kO2, host::mem::word(kS2));
    CHECK_EQ(6, host::fakes::cacheOpCount());
}

TEST(ready_go_skip, unknown_opcode_at_any_site_leaves_all_sites_untouched)
{
    setUp(true);
    host::mem::setWord(kS1, 0x60000000u);
    game::readyGoSkipApply(true);
    CHECK(!game::readyGoSkipPatched());
    CHECK_EQ(kO0, host::mem::word(kS0));
    CHECK_EQ(0x60000000u, host::mem::word(kS1));
    CHECK_EQ(kO2, host::mem::word(kS2));
    CHECK_EQ(0, host::fakes::cacheOpCount());
    game::readyGoSkipRestore();
}

TEST(ready_go_skip, non_training_mode_never_patches_and_settings_default_off)
{
    setUp(false);
    game::readyGoSkipApply(true);
    CHECK(!game::readyGoSkipPatched());
    CHECK_EQ(kO0, host::mem::word(kS0));
    CHECK_EQ(0, host::fakes::cacheOpCount());

    main::loadSettings(host::fakes::block());
    main::resetSettings();
    CHECK_EQ(0, main::settings().controls.skipReadyGo);
    main::settings().controls.skipReadyGo = 99;
    main::sanitizeSettings(main::settings());
    CHECK_EQ(1, main::settings().controls.skipReadyGo);
}
} // namespace ready_go_unit

// ---- test_training_damage.cpp ----
namespace tr_dmg_unit {
using namespace tm;

namespace {
    const u32 kSetDamage = 0x80962594u;
    const u32 kSetStartDamage = 0x809625BCu;
    const u32 kSetHud = 0x809625ECu;
    const u32 kBctrl = 0x4E800421u;
    const u32 kBlHud = 0x4B77EEB9u; // bl 0x800E14A4 at kSetHud (read in the game's code)
    const u32 kNop = 0x60000000u;

    struct TrainingMenu {
        u8 raw[0x40]; // +0x28 CPU Damage
    };

    TrainingMenu* s_menu = NULL;

    void setCpuDamage(u32 value)
    {
        memcpy(s_menu->raw + 0x28, &value, sizeof(value));
    }

    // The game's code as Project+ leaves it, and Training's menu at CPU
    // Damage `value`.
    void setUp(u32 value)
    {
        host::mem::setWord(kSetDamage, kBctrl);
        host::mem::setWord(kSetStartDamage, kBctrl);
        host::mem::setWord(kSetHud, kBlHud);
        g_IfMngr = host::mem::make<IfMngr>();
        s_menu = host::mem::make<TrainingMenu>();
        u32 menu = reinterpret_cast<u32>(s_menu);
        memcpy(g_IfMngr->raw + 0x78, &menu, sizeof(menu));
        setCpuDamage(value);
        game::trainingDamageRestore();
    }

    game::MatchState state(bool training, bool paused)
    {
        game::MatchState m = {training, training, paused};
        return m;
    }

    bool callsOut()
    {
        return host::mem::word(kSetDamage) == kNop && host::mem::word(kSetStartDamage) == kNop
               && host::mem::word(kSetHud) == kNop;
    }

    bool callsIn()
    {
        return host::mem::word(kSetDamage) == kBctrl && host::mem::word(kSetStartDamage) == kBctrl
               && host::mem::word(kSetHud) == kBlHud;
    }
}

TEST(training_damage, a_pause_closing_does_not_reset_the_cpus_damage)
{
    setUp(0);
    game::trainingDamageStep(state(true, false));
    CHECK(callsOut());
    // Paused, CPU Damage untouched (the lab menu was used, or nothing): the
    // calls stay out for the step on which the pause closes.
    game::trainingDamageStep(state(true, true));
    game::trainingDamageStep(state(true, true));
    CHECK(callsOut());
    game::trainingDamageStep(state(true, false));
    CHECK(callsOut());
    game::trainingDamageRestore();
}

TEST(training_damage, cpu_damage_changed_in_the_pause_still_applies)
{
    setUp(5);
    game::trainingDamageStep(state(true, false));
    game::trainingDamageStep(state(true, true));
    CHECK(callsOut());
    setCpuDamage(8);
    game::trainingDamageStep(state(true, true));
    CHECK(callsIn());
    // Changed back before closing: as if untouched.
    setCpuDamage(5);
    game::trainingDamageStep(state(true, true));
    CHECK(callsOut());
    setCpuDamage(8);
    game::trainingDamageStep(state(true, true));
    game::trainingDamageStep(state(true, false));
    // After the pause, 8 is the value to compare the next pause with.
    CHECK(callsOut());
    game::trainingDamageStep(state(true, true));
    CHECK(callsOut());
    game::trainingDamageRestore();
}

TEST(training_damage, the_calls_are_put_back_outside_training_and_at_detach)
{
    setUp(0);
    game::trainingDamageStep(state(true, false));
    CHECK(callsOut());
    game::trainingDamageStep(state(false, false));
    CHECK(callsIn());
    game::trainingDamageStep(state(true, false));
    CHECK(callsOut());
    game::trainingDamageRestore();
    CHECK(callsIn());
    // No Training menu to read: left as the game has it.
    game::trainingDamageStep(state(true, false));
    memset(g_IfMngr->raw + 0x78, 0, 4);
    game::trainingDamageStep(state(true, false));
    CHECK(callsIn());
    game::trainingDamageRestore();
}

TEST(training_damage, a_call_site_holding_other_code_is_left_alone)
{
    setUp(0);
    host::mem::setWord(kSetStartDamage, 0x48000001u); // something else's branch
    game::trainingDamageStep(state(true, false));
    CHECK_EQ(kBctrl, host::mem::word(kSetDamage));
    CHECK_EQ(0x48000001u, host::mem::word(kSetStartDamage));
    CHECK_EQ(kBlHud, host::mem::word(kSetHud));
    game::trainingDamageRestore();
    // Looked at again after the detach.
    host::mem::setWord(kSetStartDamage, kBctrl);
    game::trainingDamageStep(state(true, false));
    CHECK(callsOut());
    game::trainingDamageRestore();
}
} // namespace tr_dmg_unit

// ---- test_player_shields.cpp ----
namespace pshield_unit {
#define TM_MODULE_MAIN 1


namespace {
    using namespace tm;
}

TEST(player_shields, off_never_refills)
{
    bool hit = false;
    CHECK(!lab::stepPlayerShield(cpu::kShieldsOff, game::kStatusWait, hit));
    CHECK(!hit);
    CHECK(!lab::stepPlayerShield(cpu::kShieldsOff, game::kStatusGuardOn, hit));
    CHECK(!hit);
    CHECK(!lab::stepPlayerShield(cpu::kShieldsOff, game::kStatusGuard, hit));
    CHECK(!hit);
    CHECK(!lab::stepPlayerShield(cpu::kShieldsOff, game::kStatusGuardDamage, hit));
    CHECK(hit);
    CHECK(!lab::stepPlayerShield(cpu::kShieldsOff, game::kStatusGuardOff, hit));
    CHECK(!hit);
}

TEST(player_shields, until_hit_holds_passively_then_drains_on_hit_and_refills_on_drop)
{
    bool hit = false;
    // Standing and passive guard hold full shield.
    CHECK(lab::stepPlayerShield(cpu::kShieldsUntilHit, game::kStatusWait, hit));
    CHECK(!hit);
    CHECK(lab::stepPlayerShield(cpu::kShieldsUntilHit, game::kStatusGuardOn, hit));
    CHECK(!hit);
    CHECK(lab::stepPlayerShield(cpu::kShieldsUntilHit, game::kStatusGuard, hit));
    CHECK(!hit);

    // First hit latches before writing so shield damage applies immediately.
    CHECK(!lab::stepPlayerShield(cpu::kShieldsUntilHit, game::kStatusGuardDamage, hit));
    CHECK(hit);
    // Still holding shield after stun (or through follow-up hits): stays un-refilled.
    CHECK(!lab::stepPlayerShield(cpu::kShieldsUntilHit, game::kStatusGuard, hit));
    CHECK(hit);
    CHECK(!lab::stepPlayerShield(cpu::kShieldsUntilHit, game::kStatusGuardDamage, hit));
    CHECK(hit);

    // Dropping shield (GuardOff, jump, wait, etc.) clears the latch and refills.
    CHECK(lab::stepPlayerShield(cpu::kShieldsUntilHit, game::kStatusGuardOff, hit));
    CHECK(!hit);
    CHECK(lab::stepPlayerShield(cpu::kShieldsUntilHit, game::kStatusGuardOn, hit));
    CHECK(!hit);
}

TEST(player_shields, on_holds_even_through_guard_damage)
{
    bool hit = false;
    CHECK(lab::stepPlayerShield(cpu::kShieldsOn, game::kStatusGuardOn, hit));
    CHECK(lab::stepPlayerShield(cpu::kShieldsOn, game::kStatusGuard, hit));
    CHECK(lab::stepPlayerShield(cpu::kShieldsOn, game::kStatusGuardDamage, hit));
    CHECK(hit);
    CHECK(lab::stepPlayerShield(cpu::kShieldsOn, game::kStatusGuard, hit));
    CHECK(lab::stepPlayerShield(cpu::kShieldsOn, game::kStatusWait, hit));
    CHECK(!hit);
}

TEST(player_shields, partner_latch_is_independent)
{
    bool popoHit = false;
    bool nanaHit = false;
    CHECK(lab::stepPlayerShield(cpu::kShieldsUntilHit, game::kStatusGuard, popoHit));
    CHECK(lab::stepPlayerShield(cpu::kShieldsUntilHit, game::kStatusGuard, nanaHit));

    // Only Popo is hit; Nana keeps full shield while holding guard.
    CHECK(!lab::stepPlayerShield(cpu::kShieldsUntilHit, game::kStatusGuardDamage, popoHit));
    CHECK(lab::stepPlayerShield(cpu::kShieldsUntilHit, game::kStatusGuard, nanaHit));
    CHECK(popoHit);
    CHECK(!nanaHit);
}
} // namespace pshield_unit

// ---- test_start_state.cpp ----
namespace sstate_unit {
using namespace tm;

TEST(start_state, resolve_lite_restore_covers_all_four_quadrants)
{
    int status = -1;
    u32 correct = 0;
    s32 jumps = -1;

    // Quadrant 1: grounded -> grounded (attachGround succeeded).
    record::resolveLiteRestore(false, true, 0, status, correct, jumps);
    CHECK_EQ(static_cast<int>(game::kStatusWait), status);
    CHECK_EQ(static_cast<u32>(record::kLiteCorrectGroundCliffStop), correct);
    CHECK_EQ(0, jumps);

    // Quadrant 2: grounded -> mirrored over void (attachGround failed).
    record::resolveLiteRestore(false, false, 0, status, correct, jumps);
    CHECK_EQ(static_cast<int>(game::kStatusFall), status);
    CHECK_EQ(static_cast<u32>(record::kLiteCorrectAir), correct);
    CHECK_EQ(1, jumps);

    // Quadrant 3a: mid-air near floor (attachGround skipped even if floor is below).
    record::resolveLiteRestore(true, true, 2, status, correct, jumps);
    CHECK_EQ(static_cast<int>(game::kStatusFall), status);
    CHECK_EQ(static_cast<u32>(record::kLiteCorrectAir), correct);
    CHECK_EQ(2, jumps);

    // Quadrant 3b: mid-air with 0 saved jumps clamps to 1 airborne jump used.
    record::resolveLiteRestore(true, false, 0, status, correct, jumps);
    CHECK_EQ(static_cast<int>(game::kStatusFall), status);
    CHECK_EQ(static_cast<u32>(record::kLiteCorrectAir), correct);
    CHECK_EQ(1, jumps);

    // Quadrant 4: airborne/tumble -> grounded save (changeStatusForce Wait, jumps reset to 0).
    record::resolveLiteRestore(false, true, 2, status, correct, jumps);
    CHECK_EQ(static_cast<int>(game::kStatusWait), status);
    CHECK_EQ(static_cast<u32>(record::kLiteCorrectGroundCliffStop), correct);
    CHECK_EQ(0, jumps);
}
} // namespace sstate_unit

// ---- test_names.cpp ----
namespace names_unit {
using namespace tm;

TEST(names, project_plus_fighters_and_fallback)
{
    CHECK_STR("Dedede", menu::characterName(0x23));
    CHECK_STR("Giga Bowser", menu::characterName(0x2C));
    CHECK_STR("Wario-Man", menu::characterName(0x2D));
    CHECK_STR("Roy", menu::characterName(0x32));
    CHECK_STR("Mewtwo", menu::characterName(0x33));
    CHECK_STR("Knuckles", menu::characterName(0x35));

    // Non-CSS gap and out-of-range kinds use the numeric fallback.
    CHECK_STR("Fighter 46", menu::characterName(0x2E));
    CHECK_STR("Fighter 52", menu::characterName(0x34));
    CHECK_STR("Fighter 99", menu::characterName(99));
}

TEST(names, project_plus_stages_and_fallback)
{
    // Remapped Brawl slots (base stages in P+ 3.2.1).
    CHECK_STR("Delfino's Secret", menu::stageName(0x03));
    CHECK_STR("Metal Cavern", menu::stageName(0x05));
    CHECK_STR("Bowser's Castle", menu::stageName(0x06));
    CHECK_STR("Saffron City", menu::stageName(0x14));
    CHECK_STR("Wario Land", menu::stageName(0x1C));
    CHECK_STR("Fountain of Dreams", menu::stageName(0x1F));

    // Melee, training, builder and expansion slots.
    CHECK_STR("Yoshi's Story", menu::stageName(0x2A));
    CHECK_STR("Dream Land", menu::stageName(0x2D));
    CHECK_STR("Pokemon Stadium 2", menu::stageName(0x2E));
    CHECK_STR("Stage Builder", menu::stageName(0x35));
    CHECK_STR("Training Room", menu::stageName(0x37));
    CHECK_STR("Dracula's Castle", menu::stageName(0x40));
    CHECK_STR("Clock Town", menu::stageName(0x42));
    CHECK_STR("WarioWare, Inc.", menu::stageName(0x4D));
    CHECK_STR("Poke Floats", menu::stageName(0x50));
    CHECK_STR("Venom", menu::stageName(0x52));

    // Non-playable and unknown kinds use the numeric fallback.
    CHECK_STR("Stage 38", menu::stageName(0x26));
    CHECK_STR("Stage 255", menu::stageName(0xFF));
}

TEST(names, menu_strings_roundtrip_and_detached_safety)
{
    // Before attach (or on OOM), menuStr/menuStrNth return "" safely without crashing.
    menu::menuStringsDetach();
    CHECK(!menu::menuStringsReady());
    CHECK_STR("", menu::menuStr(menu::kMs_row_Lab));
    CHECK_STR("", menu::menuStrNth(menu::kMs_characters, 0));

    menu::menuStringsAttach();
    REQUIRE(menu::menuStringsReady());

    // Every character slot matches characterName() (or "" for non-CSS NULL gaps).
    for (u32 k = 0; k < menu::kMenuCharCount; k++)
    {
        const char* compressed = menu::menuStrNth(menu::kMs_characters, k);
        if (k == 0x2E || k == 0x2F || k == 0x30 || k == 0x31 || k == 0x34)
        {
            CHECK_STR("", compressed);
        }
        else
        {
            CHECK_STR(menu::characterName(k), compressed);
        }
    }

    // Every stage kind and compressed stage name matches stageName().
    for (u32 i = 0; i < menu::kMenuStageCount; i++)
    {
        CHECK_STR(menu::stageName(menu::kMenuStageKinds[i]), menu::menuStrNth(menu::kMs_stages, i));
    }

    // Spot-check mode_select rows, sections, tags, and quick_setup tables.
    CHECK_STR("Training Lab", menu::menuStr(menu::kMs_row_Lab));
    CHECK_STR("", menu::menuStrNth(menu::kMs_row_Lab, 6));
    CHECK_STR("Crouch Cancel", menu::menuStr(menu::kMs_row_CrouchCancel));
    CHECK_STR("2P Drill", menu::menuStrNth(menu::kMs_row_CrouchCancel, 4));
    CHECK_STR("Tech & Arcade", menu::menuStrNth(menu::kMs_sections, 2));
    CHECK_STR("TRAINING LAB", menu::menuStr(menu::kMs_scenTags));
    CHECK_STR("BREAK THE TARGETS!", menu::menuStrNth(menu::kMs_drillTags, 17));
    CHECK_STR("FOOTSTOOL", menu::menuStrNth(menu::kMs_drillTags, 18));
    CHECK_STR("ITEM TRAINING", menu::menuStrNth(menu::kMs_drillTags, 19));
    CHECK_STR("Off", menu::menuStrNth(menu::kMs_oq_presets, 0));
    CHECK_STR("Custom 1", menu::menuStrNth(menu::kMs_oq_presets, 4));
    CHECK_STR("Custom", menu::menuStrNth(menu::kMs_oq_presets, 7));
    CHECK_STR("Saves to SD on exit", menu::menuStr(menu::kMs_oq_statusNotes));
    CHECK_STR("Settings & Personal Bests reset.", menu::menuStrNth(menu::kMs_oq_statusNotes, 6));
    CHECK_STR("Max OSDs", menu::menuStrNth(menu::kMs_oq_subNames, 1));
    CHECK_STR("Still reading the card...", menu::menuStrNth(menu::kMs_browser, 0));
    CHECK_STR("No saved lab setups found on the SD card.", menu::menuStrNth(menu::kMs_browser, 8));
    CHECK_STR("%u %s  P1: %s  CPU: %s", menu::menuStrNth(menu::kMs_browser, 16));

    // Every compressed Credits string matches credits_modal.h verbatim.
    CHECK_STR(TM_CREDITS_TITLE, menu::menuStrNth(menu::kMs_credits, 0));
    CHECK_STR(TM_CREDITS_SUBTITLE, menu::menuStrNth(menu::kMs_credits, 1));
    CHECK_STR(TM_CREDITS_LICENSE, menu::menuStrNth(menu::kMs_credits, 2));
    const common::CreditsEntry* ce = common::creditsEntries();
    for (int i = 0; i < common::kCreditsEntryCount; i++)
    {
        u32 base = static_cast<u32>(3 + i * 3);
        CHECK_STR(ce[i].name, menu::menuStrNth(menu::kMs_credits, base));
        CHECK_STR(ce[i].role1, menu::menuStrNth(menu::kMs_credits, base + 1u));
        CHECK_STR(ce[i].role2 != NULL ? ce[i].role2 : "", menu::menuStrNth(menu::kMs_credits, base + 2u));
    }

    // Detach releases the Network heap buffer cleanly and restores safe "" fallback.
    menu::menuStringsDetach();
    CHECK(!menu::menuStringsReady());
    CHECK_STR("", menu::menuStr(menu::kMs_row_Lab));
}
} // namespace names_unit

// ---- test_stage5d.cpp ----
namespace s5d_unit {
namespace {
    using namespace tm;

    storage::FileHeader* header(const char* name)
    {
        return reinterpret_cast<storage::FileHeader*>(host::card::data(name));
    }

    storage::AreaEntry* areaEntry(const char* name, int id)
    {
        u8* file = host::card::data(name);
        storage::SettingsHead* head = reinterpret_cast<storage::SettingsHead*>(file + sizeof(storage::FileHeader));
        storage::AreaEntry* table =
            reinterpret_cast<storage::AreaEntry*>(file + sizeof(storage::FileHeader) + sizeof(storage::SettingsHead));
        for (int i = 0; i < head->areaCount; i++)
        {
            if (table[i].id == id)
            {
                return &table[i];
            }
        }
        return NULL;
    }

    void reseal(const char* name)
    {
        storage::FileHeader* h = header(name);
        h->checksum = storage::checksum(host::card::data(name) + storage::kChecksumFrom, h->size - storage::kChecksumFrom);
    }
}

TEST(stage5d, can_walljump_formatting)
{
    char buf[64];

    // Fighter without walljump (e.g. Mewtwo 0x26, Roy 0x27) always reads No.
    ui::formatCanWalljump(0, false, 0, 0, buf, sizeof(buf));
    CHECK(strcmp(buf, "Can Walljump: No") == 0);
    ui::formatCanWalljump(0, true, 1, 15, buf, sizeof(buf));
    CHECK(strcmp(buf, "Can Walljump: No") == 0);

    // Fighter with walljump (e.g. Mario, Sheik, Lucario, Knuckles): Yes when ready.
    ui::formatCanWalljump(1, false, 0, 0, buf, sizeof(buf));
    CHECK(strcmp(buf, "Can Walljump: Yes") == 0);
    ui::formatCanWalljump(1, true, 0, 0, buf, sizeof(buf));
    CHECK(strcmp(buf, "Can Walljump: Yes") == 0);
    // Grounded resets cooldown even if a stale value were passed.
    ui::formatCanWalljump(1, false, 1, 12, buf, sizeof(buf));
    CHECK(strcmp(buf, "Can Walljump: Yes") == 0);

    // Airborne during 20f walljump cooldown (LA-Basic[4] counting down 20..1).
    ui::formatCanWalljump(1, true, 1, 20, buf, sizeof(buf));
    CHECK(strcmp(buf, "Can Walljump: CD 20f") == 0);
    ui::formatCanWalljump(1, true, 2, 1, buf, sizeof(buf));
    CHECK(strcmp(buf, "Can Walljump: CD 1f") == 0);
}

TEST(stage5d, wall_cling_formatting)
{
    char buf[64];

    // Non-clinger (Mario 0x00, Mewtwo 0x26, Lucario 0x21 patched to 0 in P+).
    ui::formatWallCling(0, 0x00, false, 0, 0, buf, sizeof(buf));
    CHECK(strcmp(buf, "Wall Cling: No") == 0);
    ui::formatWallCling(0, 0x21, true, 0, 0, buf, sizeof(buf));
    CHECK(strcmp(buf, "Wall Cling: No") == 0);

    // Clingers (Sheik 0x0E, Diddy 0x1B, Squirtle 0x1E): Yes when unused, Used when airborne after 1 cling.
    ui::formatWallCling(1, 0x0E, false, 0, 0, buf, sizeof(buf));
    CHECK(strcmp(buf, "Wall Cling: Yes") == 0);
    ui::formatWallCling(1, 0x0E, true, 0, 0, buf, sizeof(buf));
    CHECK(strcmp(buf, "Wall Cling: Yes") == 0);
    ui::formatWallCling(1, 0x0E, true, 1, 0, buf, sizeof(buf));
    CHECK(strcmp(buf, "Wall Cling: Used") == 0);
    ui::formatWallCling(1, 0x1B, true, 0, 100, buf, sizeof(buf));
    CHECK(strcmp(buf, "Wall Cling: Used") == 0);
    // Grounded resets availability.
    ui::formatWallCling(1, 0x1E, false, 1, 100, buf, sizeof(buf));
    CHECK(strcmp(buf, "Wall Cling: Yes") == 0);

    // Knuckles (0x2D): custom WallClimb* actions, reports Climb even though ftInfo 23190 == 0.
    ui::formatWallCling(0, ui::kFtKindKnuckles, false, 0, 0, buf, sizeof(buf));
    CHECK(strcmp(buf, "Wall Cling: Climb") == 0);
    ui::formatWallCling(0, ui::kFtKindKnuckles, true, 1, 1, buf, sizeof(buf));
    CHECK(strcmp(buf, "Wall Cling: Climb") == 0);
}

TEST(stage5d, info_display_enum_and_labels)
{
    // Existing enum indices remain untouched; Wall Cling appended at the end.
    CHECK_EQ(24, static_cast<int>(ui::kInfoCanWalljump));
    CHECK_EQ(35, static_cast<int>(ui::kInfoActIn));
    CHECK_EQ(36, static_cast<int>(ui::kInfoWallCling));
    CHECK_EQ(37, static_cast<int>(ui::kInfoValueCount));

    CHECK(ui::infoValueAvailable(ui::kInfoCanWalljump));
    CHECK(strcmp(ui::infoValueLabel(ui::kInfoCanWalljump), "Can Walljump") == 0);
    CHECK(ui::infoValueAvailable(ui::kInfoWallCling));
    CHECK(strcmp(ui::infoValueLabel(ui::kInfoWallCling), "Wall Cling") == 0);
}

TEST(stage5d, nana_throw_override_directions_and_gating)
{
    cpu::Frame uthrow = {cpu::button::kFlickJump, 0.0f, 1.0f};
    cpu::Frame fthrow = {0, 1.0f, 0.0f};
    cpu::Frame pummel = {cpu::button::kAttack, 0.0f, 0.0f};
    cpu::Frame neutral = {cpu::button::kFlickJump, 0.1f, -0.2f};
    cpu::Frame out;

    // Default or out-of-range mode: no override.
    out = uthrow;
    CHECK(!cpu::applyNanaThrowOverride(main::kNanaThrowDefault, game::kStatusCatchWait, 1.0f, uthrow, out));
    CHECK(!cpu::applyNanaThrowOverride(main::kNanaThrowCount, game::kStatusCatchWait, 1.0f, uthrow, out));

    // Wrong status: no override.
    CHECK(!cpu::applyNanaThrowOverride(main::kNanaThrowDown, 0x00, 1.0f, uthrow, out));
    CHECK(!cpu::applyNanaThrowOverride(main::kNanaThrowDown, 0x34, 1.0f, uthrow, out));
    CHECK(!cpu::applyNanaThrowOverride(main::kNanaThrowDown, 0x3A, 1.0f, uthrow, out));

    // Neutral wait frame inside Catch_Wait: preserve natural 0x6100 wait timing.
    CHECK(!cpu::applyNanaThrowOverride(main::kNanaThrowForward, game::kStatusCatchWait, 1.0f, neutral, out));

    // Forward throw respects facing lr (+1 right, -1 left) and clears buttons.
    out = uthrow;
    CHECK(cpu::applyNanaThrowOverride(main::kNanaThrowForward, game::kStatusCatchWait, 1.0f, uthrow, out));
    CHECK_EQ(0u, out.buttons);
    CHECK_NEAR(1.0f, out.x, 0.001f);
    CHECK_NEAR(0.0f, out.y, 0.001f);

    out = uthrow;
    CHECK(cpu::applyNanaThrowOverride(main::kNanaThrowForward, game::kStatusCatchWait, -1.0f, uthrow, out));
    CHECK_EQ(0u, out.buttons);
    CHECK_NEAR(-1.0f, out.x, 0.001f);
    CHECK_NEAR(0.0f, out.y, 0.001f);

    // Back throw flips facing lr and suppresses attack button (no stray pummel).
    out = pummel;
    CHECK(cpu::applyNanaThrowOverride(main::kNanaThrowBack, game::kStatusCatchWait, 1.0f, pummel, out));
    CHECK_EQ(0u, out.buttons);
    CHECK_NEAR(-1.0f, out.x, 0.001f);
    CHECK_NEAR(0.0f, out.y, 0.001f);

    out = fthrow;
    CHECK(cpu::applyNanaThrowOverride(main::kNanaThrowBack, game::kStatusCatchWait, -1.0f, fthrow, out));
    CHECK_EQ(0u, out.buttons);
    CHECK_NEAR(1.0f, out.x, 0.001f);
    CHECK_NEAR(0.0f, out.y, 0.001f);

    // Up throw and Down throw are facing-independent.
    out = fthrow;
    CHECK(cpu::applyNanaThrowOverride(main::kNanaThrowUp, game::kStatusCatchWait, -1.0f, fthrow, out));
    CHECK_EQ(0u, out.buttons);
    CHECK_NEAR(0.0f, out.x, 0.001f);
    CHECK_NEAR(1.0f, out.y, 0.001f);

    out = uthrow;
    CHECK(cpu::applyNanaThrowOverride(main::kNanaThrowDown, game::kStatusCatchWait, 1.0f, uthrow, out));
    CHECK_EQ(0u, out.buttons);
    CHECK_NEAR(0.0f, out.x, 0.001f);
    CHECK_NEAR(-1.0f, out.y, 0.001f);
}

TEST(stage5d, nana_throw_menu_row_and_storage_compat)
{
    CHECK_EQ(454u, offsetof(main::Settings, fighterMechanics.nanaThrow));
    CHECK_EQ(32u, sizeof(main::FighterMechanicsSettings));
    CHECK_EQ(740u, sizeof(main::Settings));

    // Nana Throw is at index 36 (after Ganon Float at 35); Kirby Copy Hat at 47, Olimar submenu at 48.
    const ui::Page* page = ui::labMenu().pages[ui::pages::P_STAGE_CAST];
    REQUIRE(page != NULL);
    CHECK_EQ(49, page->count);
    CHECK(strcmp(page->options[35].name, "Ganon Float") == 0);
    CHECK(strcmp(page->options[36].name, "Nana Throw") == 0);
    CHECK(strcmp(page->options[47].name, "Kirby Copy Hat") == 0);
    CHECK(strcmp(page->options[48].name, "Olimar") == 0);
    CHECK_EQ(main::kNanaThrowCount - 1, static_cast<int>(page->options[36].max));
    CHECK_EQ(main::kKirbyCopyCount - 1, static_cast<int>(page->options[47].max));
    CHECK_EQ(static_cast<int>(ui::kKindMenu), static_cast<int>(page->options[48].kind));
    CHECK_EQ(static_cast<int>(ui::pages::P_OLIMAR), static_cast<int>(page->options[48].max));

    // Storage round-trip and backwards compatibility with pre-nanaThrow area length (22 bytes).
    storage::detach();
    host::card::reset();
    u8* block = host::fakes::block();
    memset(block, 0, iface::kSettingsBlockSize);
    main::loadSettings(block);
    storage::attach(block);

    // FighterMechanics is session-only (never persists across cold boot), while
    // Respawn Auto-Drop persists; truncated legacy 22-byte kAreaFighterMechanics still loads cleanly.
    main::settings().recording.respawnAutoDrop = 1;
    main::settings().fighterMechanics.ganonFloat = main::kMechAlways;
    main::settings().fighterMechanics.nanaThrow = main::kNanaThrowDown;
    storage::settingsMenuClosed();
    for (int i = 0; i < 4; i++)
    {
        storage::onRender(host::fakes::match());
    }
    storage::detach();

    memset(block, 0, iface::kSettingsBlockSize);
    main::loadSettings(block);
    storage::attach(block);
    CHECK_EQ(1, static_cast<int>(main::settings().recording.respawnAutoDrop));
    CHECK_EQ(main::kMechDefault, main::settings().fighterMechanics.ganonFloat);
    CHECK_EQ(main::kNanaThrowDefault, main::settings().fighterMechanics.nanaThrow);
    storage::detach();

    // Truncate kAreaFighterMechanics to 22 bytes (before nanaThrow): loads cleanly at defaults.
    storage::AreaEntry* area = areaEntry("settings-a.bin", storage::kAreaFighterMechanics);
    REQUIRE(area != NULL);
    CHECK_EQ(32u, area->used);
    area->used = offsetof(main::FighterMechanicsSettings, nanaThrow);
    CHECK_EQ(22u, area->used);
    reseal("settings-a.bin");

    memset(block, 0, iface::kSettingsBlockSize);
    main::loadSettings(block);
    storage::attach(block);
    CHECK_EQ(main::kMechDefault, main::settings().fighterMechanics.ganonFloat);
    CHECK_EQ(main::kNanaThrowDefault, main::settings().fighterMechanics.nanaThrow);
    storage::detach();

    // Ledgedash struct carries grabCount cleanly.
    game::Ledgedash l;
    memset(&l, 0, sizeof(l));
    l.grabCount = 6;
    CHECK_EQ(6, static_cast<int>(l.grabCount));
}
} // namespace s5d_unit
