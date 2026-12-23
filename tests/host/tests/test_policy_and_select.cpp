// Offline VS load policy and CSS select rules tests.
#include "extra/menu_descriptions.h"
#include "host/card.h"
#include "host/fakes.h"
#include "host/log.h"
#include "host/mem.h"
#include "host/fixtures.h"
#include "host/test.h"
#include "main/settings.h"
#include "main/storage/areas.h"
#include "main/storage/file_io.h"
#include "main/storage/format.h"
#include "main/storage/notice.h"
#include "main/storage/settings_file.h"
#include "main/storage/storage.h"
#include "main/ui/pages/pages.h"
#include "menu/game/css_port_takeover.h"
#include "menu/names.h"
#include "shared/block_layout.h"
#include "shared/drill_session.h"
#include "shared/game/heap.h"
#include "shared/select_rules.h"
#include "stub/dispatch.h"
#include "stub/load_policy_core.h"
#include <sr/sr_common.h>
#include <string.h>

using namespace host::fix;

extern "C" {
    void tmDrillGuardBody(const u8* loader, u8* player);
}

// ---- test_stage6b_vs.cpp ----
namespace s6b_unit {
using namespace tm;
using main::Settings;

namespace {
    const char kFileA[] = "settings-a.bin";
    const char kFileB[] = "settings-b.bin";

    policy::SceneGateInput localOfflineVs(u32 activePlayers, bool optIn, bool assistTrophies = false,
                                          bool pokeBalls = false)
    {
        policy::SceneGateInput in;
        in.sceneIsMelee = true;
        in.trainingMode = false;
        in.isSqVsMelee = true;
        in.gameMode = policy::kMeleeGameMode;
        in.isNetplayGct = false;
        in.isNetplayVsync = false;
        in.isReplayFlag = false;
        in.optInEnabled = optIn;
        in.assistTrophiesEnabled = assistTrophies;
        in.pokeBallsEnabled = pokeBalls;
        in.activePlayers = activePlayers;
        return in;
    }
}

TEST(stage6b_vs, opt_in_default_off_loads_zero_modules_in_versus)
{
    CHECK_EQ(static_cast<int>(policy::kPlanNone), static_cast<int>(policy::decideMeleeLoad(localOfflineVs(2, false))));
    CHECK_EQ(static_cast<int>(policy::kPlanNone), static_cast<int>(policy::decideMeleeLoad(localOfflineVs(3, false))));
    CHECK_EQ(static_cast<int>(policy::kPlanNone), static_cast<int>(policy::decideMeleeLoad(localOfflineVs(4, false))));

    // Resident block opt-in helper: NULL, zeroed, wrong magic, and initialized-off all return false.
    CHECK(!policy::offlineVersusOptIn(NULL));
    u8* block = host::fakes::block();
    memset(block, 0, iface::kSettingsBlockSize);
    CHECK(!policy::offlineVersusOptIn(block));
    block[block::kOfflineVersusOffset] = 1;
    CHECK(!policy::offlineVersusOptIn(block));

    main::loadSettings(block);
    CHECK_EQ(0u, main::settings().general.offlineVersus);
    CHECK(!policy::offlineVersusOptIn(block));

    main::settings().general.offlineVersus = 1;
    CHECK(policy::offlineVersusOptIn(block));

    // Wrong Settings version or size must reject opt-in even if magic and toggle byte match.
    u16 origVer = main::settings().version;
    u16 origSize = main::settings().size;
    main::settings().version = static_cast<u16>(origVer + 1u);
    CHECK(!policy::offlineVersusOptIn(block));
    main::settings().version = origVer;
    main::settings().size = static_cast<u16>(origSize - 4u);
    CHECK(!policy::offlineVersusOptIn(block));
    main::settings().size = origSize;
    CHECK(policy::offlineVersusOptIn(block));
}

TEST(stage6b_vs, hard_blocks_netplay_replays_and_non_vs_modes_even_when_opted_in)
{
    // Primary Netplay GCT signature ("NETBOOST.GCT" at *0x80550000).
    {
        policy::SceneGateInput in = localOfflineVs(2, true);
        in.isNetplayGct = true;
        CHECK_EQ(static_cast<int>(policy::kPlanNone), static_cast<int>(policy::decideMeleeLoad(in)));
    }
    // Defense-in-depth Netplay vsync nop (0x80023B88 == 0x60000000).
    {
        policy::SceneGateInput in = localOfflineVs(2, true);
        in.isNetplayVsync = true;
        CHECK_EQ(static_cast<int>(policy::kPlanNone), static_cast<int>(policy::decideMeleeLoad(in)));
    }
    // Defense-in-depth Replay flag (0x805BBFC0 == 1).
    {
        policy::SceneGateInput in = localOfflineVs(2, true);
        in.isReplayFlag = true;
        CHECK_EQ(static_cast<int>(policy::kPlanNone), static_cast<int>(policy::decideMeleeLoad(in)));
    }
    // Non-VS sequences (sqReplay, sqNetFriendMelee, sqNetAnyOkiraku, sqEvent, sqSimple, sqAllStar, sqAdventure).
    {
        policy::SceneGateInput in = localOfflineVs(2, true);
        in.isSqVsMelee = false;
        CHECK_EQ(static_cast<int>(policy::kPlanNone), static_cast<int>(policy::decideMeleeLoad(in)));
    }
    // Sequence matcher accepts Standard VS, Special VS / All-Star VS, Rotation, and Tourney only.
    {
        CHECK(policy::isOfflineVsSequence("sqVsMelee"));
        CHECK(policy::isOfflineVsSequence("sqSpMelee"));
        CHECK(policy::isOfflineVsSequence("sqQuMelee"));
        CHECK(policy::isOfflineVsSequence("sqToMelee"));
        CHECK(!policy::isOfflineVsSequence(NULL));
        CHECK(!policy::isOfflineVsSequence(""));
        CHECK(!policy::isOfflineVsSequence("sq"));
        CHECK(!policy::isOfflineVsSequence("sqV"));
        CHECK(!policy::isOfflineVsSequence("sqVsMele"));
        CHECK(!policy::isOfflineVsSequence("sqVsMelee2"));
        CHECK(!policy::isOfflineVsSequence("sqTraining"));
        CHECK(!policy::isOfflineVsSequence("sqReplay"));
        CHECK(!policy::isOfflineVsSequence("sqEvent"));
        CHECK(!policy::isOfflineVsSequence("sqSimple"));
        CHECK(!policy::isOfflineVsSequence("sqAllStar"));
        CHECK(!policy::isOfflineVsSequence("sqAdventure"));
        CHECK(!policy::isOfflineVsSequence("sqNetFriendMelee"));
    }
    // Tourney gameMode (Game_Mode_Tournament = 1) is allowed alongside standard Melee (0).
    {
        policy::SceneGateInput in = localOfflineVs(2, true);
        in.gameMode = policy::kSpecialMeleeGameMode;
        CHECK_EQ(static_cast<int>(policy::kPlanMatchAndExtra), static_cast<int>(policy::decideMeleeLoad(in)));
    }
    // Non-VS gameMode values (Events, Classic, All-Star 1P, Subspace, Netplay) stay hard-blocked.
    static const int kBlockedModes[] = {-1, 2, 3, 4, 6, 7, 8, 9, 0xA, 0x10};
    for (u32 i = 0; i < sizeof(kBlockedModes) / sizeof(kBlockedModes[0]); i++)
    {
        policy::SceneGateInput in = localOfflineVs(2, true);
        in.gameMode = kBlockedModes[i];
        CHECK_EQ(static_cast<int>(policy::kPlanNone), static_cast<int>(policy::decideMeleeLoad(in)));
    }
    // Non-scMelee scene.
    {
        policy::SceneGateInput in = localOfflineVs(2, true);
        in.sceneIsMelee = false;
        CHECK_EQ(static_cast<int>(policy::kPlanNone), static_cast<int>(policy::decideMeleeLoad(in)));
    }
    // Netplay and Replay hard-block Training mode as well (zero desync risk).
    {
        policy::SceneGateInput in = localOfflineVs(2, false);
        in.trainingMode = true;
        in.gameMode = policy::kTrainingGameMode;
        in.isSqVsMelee = false;
        CHECK_EQ(static_cast<int>(policy::kPlanMatchExtraAndExtra2), static_cast<int>(policy::decideMeleeLoad(in)));
        in.isNetplayGct = true;
        CHECK_EQ(static_cast<int>(policy::kPlanNone), static_cast<int>(policy::decideMeleeLoad(in)));
        CHECK_EQ(static_cast<int>(policy::kExtraHeapNone), static_cast<int>(policy::decideExtraHeap(in)));
        in.isNetplayGct = false;
        in.isNetplayVsync = true;
        CHECK_EQ(static_cast<int>(policy::kPlanNone), static_cast<int>(policy::decideMeleeLoad(in)));
        in.isNetplayVsync = false;
        in.isReplayFlag = true;
        CHECK_EQ(static_cast<int>(policy::kPlanNone), static_cast<int>(policy::decideMeleeLoad(in)));
    }
}

TEST(stage6b_vs, allowed_offline_versus_respects_assist_and_4p_safety)
{
    // Poke Balls OFF (standard competitive VS, with or without Assist Trophies):
    // 2P, 3P, and 4P load match + extra into PokemonResource (1,024 KiB MEM2),
    // keeping AssistFigureResource and OverlayFighter1..4 untouched.
    for (u32 players = 2; players <= 4; players++)
    {
        policy::SceneGateInput in = localOfflineVs(players, true, false, false);
        CHECK_EQ(static_cast<int>(policy::kPlanMatchAndExtra), static_cast<int>(policy::decideMeleeLoad(in)));
        CHECK_EQ(static_cast<int>(policy::kExtraHeapPokemon), static_cast<int>(policy::decideExtraHeap(in)));

        policy::SceneGateInput assistOnly = localOfflineVs(players, true, true, false);
        CHECK_EQ(static_cast<int>(policy::kPlanMatchAndExtra), static_cast<int>(policy::decideMeleeLoad(assistOnly)));
        CHECK_EQ(static_cast<int>(policy::kExtraHeapPokemon), static_cast<int>(policy::decideExtraHeap(assistOnly)));
    }

    // Poke Balls ON + Assist Trophies OFF: falls back to AssistFigureResource.
    for (u32 players = 2; players <= 4; players++)
    {
        policy::SceneGateInput pokeOnly = localOfflineVs(players, true, false, true);
        CHECK_EQ(static_cast<int>(policy::kPlanMatchAndExtra), static_cast<int>(policy::decideMeleeLoad(pokeOnly)));
        CHECK_EQ(static_cast<int>(policy::kExtraHeapAssist), static_cast<int>(policy::decideExtraHeap(pokeOnly)));
    }

    // Both Assist Trophies ON and Poke Balls ON: load match ONLY so Brawl keeps
    // both item resource heaps free.
    for (u32 players = 2; players <= 4; players++)
    {
        policy::SceneGateInput bothOn = localOfflineVs(players, true, true, true);
        CHECK_EQ(static_cast<int>(policy::kPlanMatchOnly), static_cast<int>(policy::decideMeleeLoad(bothOn)));
        CHECK_EQ(static_cast<int>(policy::kExtraHeapNone), static_cast<int>(policy::decideExtraHeap(bothOn)));
    }
}

TEST(stage6b_vs, training_mode_policy_unchanged)
{
    policy::SceneGateInput in;
    in.sceneIsMelee = true;
    in.trainingMode = true;
    in.isSqVsMelee = false;
    in.gameMode = 0xD;
    in.isNetplayGct = false;
    in.isNetplayVsync = false;
    in.isReplayFlag = false;
    in.optInEnabled = false;
    in.assistTrophiesEnabled = true;
    in.pokeBallsEnabled = true;
    in.activePlayers = 4;
    CHECK_EQ(static_cast<int>(policy::kPlanMatchExtraAndExtra2), static_cast<int>(policy::decideMeleeLoad(in)));
    CHECK_EQ(static_cast<int>(policy::kExtraHeapPokemon), static_cast<int>(policy::decideExtraHeap(in)));
}

TEST(stage6b_vs, hud_overlays_page_appends_offline_vs_row_and_description)
{
    const ui::Page& gen = ui::pages::kGeneral;
    REQUIRE(gen.count == 15);
    CHECK(strcmp(gen.options[8].name, "Respawn Auto-Drop") == 0);
    CHECK(strcmp(gen.options[9].name, "Share Setup Code") == 0);
    CHECK(strcmp(gen.options[10].name, "Warm-Up Playlist") == 0);
    CHECK(strcmp(gen.options[11].name, "Tech Guide") == 0);
    CHECK(strcmp(gen.options[13].name, "Credits") == 0);
    CHECK(strcmp(gen.options[14].name, "Return to Mode Select") == 0);

    const ui::Page& ctrls = ui::pages::kControls;
    REQUIRE(ctrls.count == 18);
    CHECK(strcmp(ctrls.options[15].name, "Offline VS Displays") == 0);
    CHECK_EQ(static_cast<int>(ui::kKindToggle), static_cast<int>(ctrls.options[15].kind));
    CHECK_EQ(0, static_cast<int>(ctrls.options[15].def));
    CHECK_EQ(static_cast<u16>(offsetof(Settings, general.offlineVersus)), ctrls.options[15].offset);
    CHECK((ctrls.options[15].flags & ui::kFlagTabsOnly) == 0);

    const char* desc = extra::optionDesc(ui::pages::P_CONTROLS, 15);
    REQUIRE(desc != NULL);
    CHECK(desc[0] != '\0');
}

TEST(offline_vs, storage_migrates_legacy_general_area_and_roundtrips_offline_vs)
{
    bootStorage();
    CHECK_EQ(0u, main::settings().general.offlineVersus);

    // Save with offlineVersus = 1 and confirm it round-trips across reboot.
    main::settings().general.offlineVersus = 1;
    closeAndFlush();
    storage::detach();

    bootStorage();
    CHECK_EQ(1u, main::settings().general.offlineVersus);
    CHECK(policy::offlineVersusOptIn(host::fakes::block()));
    storage::detach();

    // Truncate kAreaGeneral.used to 13 bytes (legacy pre-pre4 layout ending right after
    // playerInfiniteShields): loading must migrate cleanly with offlineVersus = 0.
    const char* newest = newestSettingsFile();
    storage::AreaEntry* area = findAreaEntry(newest, storage::kAreaGeneral);
    REQUIRE(area != NULL);
    CHECK_EQ(16u, area->used);
    CHECK_EQ(sizeof(main::GeneralSettings), area->used);
    area->used = offsetof(main::GeneralSettings, offlineVersus);
    CHECK_EQ(13u, area->used);
    resealFile(newest);

    bootStorage();
    CHECK_LOG("21 areas, 1 with new fields, 0 at defaults, 0 unknown");
    CHECK_LOG("storage: notice: Lab settings from an older version: new ones at defaults");
    CHECK_EQ(0u, main::settings().general.offlineVersus);
    CHECK(!policy::offlineVersusOptIn(host::fakes::block()));

    // Round-trip back to 1, then back to 0.
    main::settings().general.offlineVersus = 1;
    closeAndFlush();
    storage::detach();
    bootStorage();
    CHECK_EQ(1u, main::settings().general.offlineVersus);

    main::settings().general.offlineVersus = 0;
    closeAndFlush();
    storage::detach();
    bootStorage();
    CHECK_EQ(0u, main::settings().general.offlineVersus);
    CHECK(!policy::offlineVersusOptIn(host::fakes::block()));
    storage::detach();
}

TEST(offline_vs, cold_boot_settings_file_probe_handles_dual_slot_corruption_and_versions)
{
    // Verify GeneralSettings offset invariant used by stub cold-boot parser.
    CHECK_EQ(8u, static_cast<u32>(offsetof(Settings, general)));
    CHECK_EQ(13u, static_cast<u32>(offsetof(main::GeneralSettings, offlineVersus)));
    CHECK_EQ(static_cast<u32>(block::kOfflineVersusOffset),
             static_cast<u32>(offsetof(Settings, general.offlineVersus)));

    // Missing/empty buffers return false.
    CHECK(!policy::probeOfflineVsFromBuffers(NULL, 0u, 0u, NULL, 0u, 0u));

    // Save #1 (slot A): offlineVersus = 1.
    bootStorage();
    main::settings().general.offlineVersus = 1;
    closeAndFlush();
    storage::detach();

    REQUIRE(host::card::has(kFileA));
    CHECK(policy::probeOfflineVsFromBuffers(host::card::data(kFileA), host::card::size(kFileA),
                                            host::card::size(kFileA), host::card::data(kFileB),
                                            host::card::size(kFileB), host::card::size(kFileB)));

    // Save #2 (slot B): offlineVersus = 0 -> newer sequence wins and disables opt-in.
    bootStorage();
    main::settings().general.offlineVersus = 0;
    closeAndFlush();
    storage::detach();

    REQUIRE(host::card::has(kFileA) && host::card::has(kFileB));
    CHECK(!policy::probeOfflineVsFromBuffers(host::card::data(kFileA), host::card::size(kFileA),
                                             host::card::size(kFileA), host::card::data(kFileB),
                                             host::card::size(kFileB), host::card::size(kFileB)));

    // Corrupting the newer slot B falls back to valid older slot A (offlineVersus = 1).
    u8* dataB = host::card::data(kFileB);
    REQUIRE(dataB != NULL);
    dataB[storage::kChecksumFrom] ^= 0xFFu;
    CHECK(policy::probeOfflineVsFromBuffers(host::card::data(kFileA), host::card::size(kFileA),
                                            host::card::size(kFileA), dataB, host::card::size(kFileB),
                                            host::card::size(kFileB)));
    dataB[storage::kChecksumFrom] ^= 0xFFu;

    // A newer format (> 1) in slot B with higher sequence disables opt-in rather
    // than falling back to older slot A.
    storage::FileHeader* hdrB = reinterpret_cast<storage::FileHeader*>(dataB);
    hdrB->format = storage::kSettingsFormat + 1u;
    resealFile(kFileB);
    CHECK(!policy::probeOfflineVsFromBuffers(host::card::data(kFileA), host::card::size(kFileA),
                                             host::card::size(kFileA), dataB, host::card::size(kFileB),
                                             host::card::size(kFileB)));

    // Restoring format = 1 and downgrading slot B layout to v1 also disables opt-in.
    hdrB->format = storage::kSettingsFormat;
    storage::SettingsHead* headB = reinterpret_cast<storage::SettingsHead*>(dataB + sizeof(storage::FileHeader));
    headB->layout = 1u;
    resealFile(kFileB);
    CHECK(!policy::probeOfflineVsFromBuffers(host::card::data(kFileA), host::card::size(kFileA),
                                             host::card::size(kFileA), dataB, host::card::size(kFileB),
                                             host::card::size(kFileB)));

    // Legacy General area truncated before offlineVersus (used == 13) yields false.
    headB->layout = main::kSettingsVersion;
    storage::AreaEntry* areaB = findAreaEntry(kFileB, storage::kAreaGeneral);
    REQUIRE(areaB != NULL);
    areaB->used = 13u;
    resealFile(kFileB);
    CHECK(!policy::probeOfflineVsFromBuffers(NULL, 0u, 0u, dataB, host::card::size(kFileB),
                                             host::card::size(kFileB)));
}

namespace {
    u8* stage6bSettingsBlock()
    {
        return host::fakes::block();
    }
}

TEST(stage6b_vs, set_guard_is_inert_outside_training_mode)
{
    u32 globalAddr = 0x805A1000u;
    u32 modeAddr = 0x805A2000u;
    host::mem::setWord(0x805A00E0u, globalAddr);
    host::mem::setWord(globalAddr + 8, modeAddr);
    u8* players = reinterpret_cast<u8*>(modeAddr + 0x98u);
    memset(players, 0, 4 * 0x5C);
    u8* loader = static_cast<u8*>(host::mem::alloc(0x80, 8));
    dispatch::table().services.settings = stage6bSettingsBlock;

    u8* block = host::fakes::block();
    memset(block, 0, iface::kSettingsBlockSize);
    drills::Session* s = reinterpret_cast<drills::Session*>(block + drills::kSessionOffset);
    s->magic = drills::kSessionMagic;
    s->version = drills::kSessionVersion;
    s->drill = 1;
    s->drillRan = 1;

    loader[0x5A] = 0x00; // Mario
    loader[0x5B] = 3;
    players[0] = 0x15; // Falco (changed)
    players[1] = 0;    // active
    players[5] = 0;
    players[6] = 2;

    // Outside Training (Versus): tmDrillGuardBody must immediately return
    // without touching or swapping any fighter entry.
    host::fakes::match().training = false;
    tmDrillGuardBody(loader, players);
    CHECK_EQ(0x15u, players[0]);
    CHECK_EQ(0u, players[5]);
    CHECK_EQ(2u, players[6]);
}
} // namespace s6b_unit

// ---- test_select_rules.cpp ----
namespace sel_unit {
using namespace tm;

namespace {
    int countIcons(const u8* set)
    {
        int n = 0;
        while (n < drills::kSetSize && set[n] != drills::kIconEnd)
        {
            n++;
        }
        return n;
    }
}

TEST(select_rules, kind_of_icon_matches_source_verified_ids_and_names)
{
    struct Mapping {
        int icon;
        int kind;
        const char* name;
    };
    static const Mapping kExpected[] = {
        {drills::kIconYoshi, 5, "Yoshi"},
        {drills::kIconFox, 7, "Fox"},
        {drills::kIconNess, 11, "Ness"},
        {drills::kIconPeach, 13, "Peach"},
        {drills::kIconSheik, 15, "Sheik"},
        {drills::kIconMarth, 19, "Marth"},
        {drills::kIconFalco, 21, "Falco"},
        {drills::kIconLucas, 27, "Lucas"},
        {drills::kIconLucario, 36, "Lucario"},
        {drills::kIconWolf, 41, "Wolf"},
        {drills::kIconSnake, 42, "Snake"},
        {drills::kIconMewtwo, 51, "Mewtwo"}
    };

    // Exact source-verified hex constants (mu/menu.h, CSS.ASM, CloneEngine.asm:216).
    CHECK_EQ(0x05, static_cast<int>(drills::kIconYoshi));
    CHECK_EQ(0x07, static_cast<int>(drills::kIconFox));
    CHECK_EQ(0x0B, static_cast<int>(drills::kIconNess));
    CHECK_EQ(0x0D, static_cast<int>(drills::kIconPeach));
    CHECK_EQ(0x0F, static_cast<int>(drills::kIconSheik));
    CHECK_EQ(0x11, static_cast<int>(drills::kIconMarth));
    CHECK_EQ(0x13, static_cast<int>(drills::kIconFalco));
    CHECK_EQ(0x19, static_cast<int>(drills::kIconLucas));
    CHECK_EQ(0x20, static_cast<int>(drills::kIconLucario));
    CHECK_EQ(0x25, static_cast<int>(drills::kIconWolf));
    CHECK_EQ(0x26, static_cast<int>(drills::kIconSnake));
    CHECK_EQ(0x2E, static_cast<int>(drills::kIconMewtwo));

    for (u32 i = 0; i < sizeof(kExpected) / sizeof(kExpected[0]); i++)
    {
        int kind = drills::kindOfIcon(kExpected[i].icon);
        CHECK_EQ(kExpected[i].kind, kind);
        CHECK(strcmp(menu::characterName(static_cast<u32>(kind)), kExpected[i].name) == 0);
        // Every mapped icon fits in select.cpp's 64-bit allowed/grid bitmasks.
        CHECK(kExpected[i].icon >= 0 && kExpected[i].icon < 64);
    }

    // Unmapped / sentinel / out-of-range icons return -1.
    CHECK_EQ(-1, drills::kindOfIcon(drills::kIconEnd));
    CHECK_EQ(-1, drills::kindOfIcon(0x01)); // Donkey Kong (unmapped, not preset)
    CHECK_EQ(-1, drills::kindOfIcon(0x28)); // SelectNone
    CHECK_EQ(-1, drills::kindOfIcon(0x29)); // Random
    CHECK_EQ(-1, drills::kindOfIcon(-1));
    CHECK_EQ(-1, drills::kindOfIcon(64));
}

TEST(select_rules, set_helpers_handle_any_single_multi_and_full_7_icon_sets)
{
    u8 anySet[drills::kSetSize] = {drills::kIconEnd};
    CHECK(drills::anyIcon(anySet));
    CHECK_EQ(static_cast<int>(drills::kIconEnd), drills::onlyIcon(anySet));
    CHECK(drills::setHas(anySet, 0x00));
    CHECK(drills::setHas(anySet, drills::kIconMewtwo));
    CHECK(drills::setHas(anySet, 0x29));

    u8 singleSet[drills::kSetSize] = {drills::kIconSnake, drills::kIconEnd};
    CHECK(!drills::anyIcon(singleSet));
    CHECK_EQ(static_cast<int>(drills::kIconSnake), drills::onlyIcon(singleSet));
    CHECK(drills::setHas(singleSet, drills::kIconSnake));
    CHECK(!drills::setHas(singleSet, drills::kIconFox));

    u8 sevenSet[drills::kSetSize] = {
        drills::kIconFox, drills::kIconFalco, drills::kIconWolf, drills::kIconNess,
        drills::kIconLucas, drills::kIconLucario, drills::kIconMewtwo, drills::kIconEnd
    };
    CHECK(!drills::anyIcon(sevenSet));
    CHECK_EQ(static_cast<int>(drills::kIconEnd), drills::onlyIcon(sevenSet));
    CHECK_EQ(7, countIcons(sevenSet));
    CHECK(drills::setHas(sevenSet, drills::kIconFox));
    CHECK(drills::setHas(sevenSet, drills::kIconMewtwo));
    CHECK(!drills::setHas(sevenSet, drills::kIconPeach));
    CHECK(!drills::setHas(sevenSet, drills::kIconSnake));
    CHECK(!drills::setHas(sevenSet, 0x29)); // Random
}

TEST(select_rules, hover_float_is_solo_with_6_filtered_p1_icons_including_ganondorf)
{
    const drills::SelectRule* r = drills::selectRuleOf(drills::kDrillFloatDjc);
    REQUIRE(r != NULL);
    CHECK_EQ(static_cast<int>(drills::kDrillFloatDjc), static_cast<int>(r->drill));
    // Solo CSS view trims P1 to the 6 hover/float/DJC fighters while addCpu spawns Target CPU.
    CHECK_EQ(1, static_cast<int>(r->solo));
    CHECK(!drills::anyIcon(r->player));
    CHECK(drills::anyIcon(r->cpu));
    CHECK_EQ(static_cast<int>(drills::kIconEnd), drills::onlyIcon(r->player));
    CHECK_EQ(6, countIcons(r->player));
    CHECK_EQ(static_cast<int>(drills::kIconPeach), static_cast<int>(r->player[0]));

    CHECK(drills::setHas(r->player, drills::kIconPeach));
    CHECK(drills::setHas(r->player, drills::kIconMewtwo));
    CHECK(drills::setHas(r->player, drills::kIconGanondorf));
    CHECK(drills::setHas(r->player, drills::kIconYoshi));
    CHECK(drills::setHas(r->player, drills::kIconNess));
    CHECK(drills::setHas(r->player, drills::kIconLucas));
    CHECK_EQ(22, drills::kindOfIcon(drills::kIconGanondorf));

    // Non-float/DJC fighters and Random are rejected for P1, allowed for CPU.
    static const int kRejected[] = {0x00, drills::kIconFox, drills::kIconFalco, drills::kIconWolf,
                                    drills::kIconLucario, drills::kIconSnake, 0x28, 0x29};
    for (u32 i = 0; i < sizeof(kRejected) / sizeof(kRejected[0]); i++)
    {
        CHECK(!drills::setHas(r->player, kRejected[i]));
        CHECK(drills::setHas(r->cpu, kRejected[i]));
    }
    // Preset P1 icon (player[0]) must have a valid gmCharacterKind.
    CHECK(drills::kindOfIcon(r->player[0]) >= 0);
}

TEST(select_rules, shelved_drill_rules_return_null)
{
    CHECK(drills::selectRuleOf(drills::kDrillCancelSprint) == NULL);
    CHECK(drills::selectRuleOf(drills::kDrillSnakeRecovery) == NULL);
    CHECK(drills::selectRuleOf(drills::kDrillFlowCourse) == NULL);
    CHECK(drills::selectRuleOf(drills::kDrillRecoverySweetspot) == NULL);
}

TEST(select_rules, strictly_solo_and_2p_drill_classification_is_complete)
{
    static const int kSoloAny[] = {
        drills::kDrillLedgedash,
        drills::kDrillWavedash,
        drills::kDrillLCancel,
        drills::kDrillBreakTargets
    };
    for (u32 i = 0; i < sizeof(kSoloAny) / sizeof(kSoloAny[0]); i++)
    {
        const drills::SelectRule* r = drills::selectRuleOf(kSoloAny[i]);
        REQUIRE(r != NULL);
        CHECK_EQ(kSoloAny[i], static_cast<int>(r->drill));
        CHECK_EQ(1, static_cast<int>(r->solo));
        CHECK(drills::anyIcon(r->player));
        CHECK(drills::anyIcon(r->cpu));
        CHECK_EQ(static_cast<int>(drills::kIconEnd), drills::onlyIcon(r->player));
        // Pointer identity stays stable for select::needsRebuild().
        CHECK(r == drills::selectRuleOf(kSoloAny[i]));
    }

    // 2P unrestricted modes return NULL.
    static const int kTwoPlayer[] = {
        drills::kDrillNone,
        drills::kDrillPowershield,
        drills::kDrillRar,
        drills::kDrillDacus,
        drills::kDrillBReverse,
        drills::kDrillReactionLab,
        drills::kDrillTechchaseEscape,
        drills::kDrillCrouchCancel,
        drills::kDrillFootstool,
        16, // reserved kTechBestSlot
        -1,
        drills::kDrillIdCount,
        255
    };
    for (u32 i = 0; i < sizeof(kTwoPlayer) / sizeof(kTwoPlayer[0]); i++)
    {
        CHECK(drills::selectRuleOf(kTwoPlayer[i]) == NULL);
    }

    // Soft default CPU preselection for Powershield (Falco) without locking CSS picks.
    CHECK_EQ(static_cast<int>(drills::kIconFalco), static_cast<int>(drills::drillDefaultCpuIcon(drills::kDrillPowershield)));
    CHECK_EQ(static_cast<int>(drills::kIconEnd), static_cast<int>(drills::drillDefaultCpuIcon(drills::kDrillWavedash)));
    CHECK_EQ(static_cast<int>(drills::kIconEnd), static_cast<int>(drills::drillDefaultCpuIcon(drills::kDrillFootstool)));
    CHECK_EQ(static_cast<int>(drills::kIconFalco),
             static_cast<int>(drills::defaultSoftCpuIcon(drills::kDrillPowershield, 0u)));
    CHECK_EQ(static_cast<int>(drills::kIconEnd),
             static_cast<int>(drills::defaultSoftCpuIcon(drills::kDrillNone, 0u)));

    // Character Training highlights all eligible fighters with 2P CSS enabled.
    {
        const drills::SelectRule* r = drills::selectRuleOf(drills::kDrillCharTraining);
        REQUIRE(r != NULL);
        CHECK_EQ(static_cast<int>(drills::kDrillCharTraining), static_cast<int>(r->drill));
        CHECK_EQ(0, static_cast<int>(r->solo));
        CHECK_EQ(21, countIcons(r->player));
        CHECK(drills::setHas(r->player, drills::kIconPikachu));
        CHECK_EQ(8, drills::kindOfIcon(drills::kIconPikachu));
        CHECK(drills::anyIcon(r->cpu));
        CHECK(r == drills::selectRuleOf(drills::kDrillCharTraining));
    }

    // Every restricted rule's icons must all be mapped in kindOfIcon() and < 64.
    for (int d = 0; d < drills::kDrillIdCount; d++)
    {
        const drills::SelectRule* r = drills::selectRuleOf(d);
        if (r == NULL || drills::anyIcon(r->player))
        {
            continue;
        }
        int n = countIcons(r->player);
        CHECK(n > 0 && n < drills::kSetSize);
        CHECK_EQ(static_cast<int>(drills::kIconEnd), static_cast<int>(r->player[n]));
        for (int k = 0; k < n; k++)
        {
            CHECK(r->player[k] < 64);
            CHECK(drills::kindOfIcon(r->player[k]) >= 0);
        }
    }
}

TEST(select_rules, css_network_alloc_survives_post_vs_result_buffer_and_menu_desc_backing)
{
    // Post-VS Training CSS: P+ retains ~971 KiB scVsResult buffer in Network,
    // leaving ~353 KiB free (< kCostumeReserve 384 KiB). allocCssNetwork uses
    // kCssNetworkReserve (64 KiB) and succeeds where allocNetworkReserve fails.
    host::fakes::setHeapRoom(Heaps::Network, 353u * 1024u);
    void* blocked = game::allocNetworkReserve(16u * 1024u, game::kCostumeReserve, true);
    CHECK(blocked == NULL);
    void* cssBuf = game::allocCssNetwork(16u * 1024u, true);
    REQUIRE(cssBuf != NULL);
    free(cssBuf);

    // Below 64 KiB CSS reserve, allocCssNetwork still refuses safely.
    host::fakes::setHeapRoom(Heaps::Network, 64u * 1024u);
    CHECK(game::allocCssNetwork(16u * 1024u, true) == NULL);

    // extra2 .bss backing for menu descriptions resolves strings cleanly without
    // allocating from StockResource or Heaps::Network.
    static u8 s_testBacking[48 * 1024];
    host::fakes::setHeapRoom(Heaps::Network, 0u);
    extra::menuDescBindBacking(s_testBacking, sizeof(s_testBacking));
    const char* desc = extra::optionDesc(ui::pages::P_CONTROLS, 11);
    REQUIRE(desc != NULL);
    CHECK(desc[0] != '\0');
    extra::menuDescUnbindBacking();
}

TEST(select_rules, css_any_port_takeover_rules_gc_and_wii)
{
    tm::menu::CssPortInput pads[8];
    memset(pads, 0, sizeof(pads));

    // Guard invalid inputs.
    CHECK_EQ(-1, tm::menu::pickCssTakeoverPort(0, NULL, 8, 48));
    CHECK_EQ(-1, tm::menu::pickCssTakeoverPort(0, pads, 0, 48));

    // Port 1 connected and idle, Port 4 connected and idle -> no takeover.
    pads[0].connected = true;
    pads[3].connected = true;
    CHECK_EQ(-1, tm::menu::pickCssTakeoverPort(0, pads, 8, 48));

    // Port 1 idle, Port 4 presses A -> Port 4 takes over immediately.
    pads[3].held = 0x100u;
    pads[3].pressed = 0x100u;
    CHECK_EQ(3, tm::menu::pickCssTakeoverPort(0, pads, 8, 48));

    // Port 1 actively holding a button or deflecting stick -> refuses takeover.
    pads[0].held = 0x100u;
    CHECK_EQ(-1, tm::menu::pickCssTakeoverPort(0, pads, 8, 48));
    pads[0].held = 0u;
    pads[0].stickY = 60;
    CHECK_EQ(-1, tm::menu::pickCssTakeoverPort(0, pads, 8, 48));
    pads[0].stickY = 0;

    // Port 2 drifting off-center while still waiting for neutral (waitRelease=true)
    // and no fresh press -> ignored; Port 4 stick deflection after neutral wins.
    pads[3].held = 0u;
    pads[3].pressed = 0u;
    pads[1].connected = true;
    pads[1].stickX = 80;
    pads[1].waitRelease = true;
    CHECK_EQ(-1, tm::menu::pickCssTakeoverPort(0, pads, 8, 48));
    pads[3].stickY = 90;
    pads[3].waitRelease = false;
    CHECK_EQ(3, tm::menu::pickCssTakeoverPort(0, pads, 8, 48));

    // Wii port 5 (index 4) takes over when current GC owner is disconnected or idle.
    pads[3].stickY = 0;
    pads[0].connected = false;
    pads[4].connected = true;
    pads[4].held = 0x100u;
    pads[4].pressed = 0x100u;
    CHECK_EQ(4, tm::menu::pickCssTakeoverPort(0, pads, 8, 48));

    // Already owned by port 4 -> does not re-trigger on same port.
    pads[4].pressed = 0u;
    CHECK_EQ(-1, tm::menu::pickCssTakeoverPort(4, pads, 8, 48));
}
} // namespace sel_unit
