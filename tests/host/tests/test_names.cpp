// Fighter and stage display names for Project+ 3.2.1 (src/menu/names.cpp)
// and compressed menu string table round-trip (src/menu/menu_strings.cpp).
#include "common/credits_modal.h"
#include "host/test.h"
#include "menu/menu_strings.h"
#include "menu/names.h"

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

    // Spot-check drill_list rows, sections, tags, and osd_quick tables.
    CHECK_STR("Training Lab", menu::menuStr(menu::kMs_row_Lab));
    CHECK_STR("", menu::menuStrNth(menu::kMs_row_Lab, 6));
    CHECK_STR("Snake C4 Recovery", menu::menuStr(menu::kMs_row_SnakeRecovery));
    CHECK_STR("Snake Only", menu::menuStrNth(menu::kMs_row_SnakeRecovery, 4));
    CHECK_STR("Minigames & Tech", menu::menuStrNth(menu::kMs_sections, 3));
    CHECK_STR("TRAINING LAB", menu::menuStr(menu::kMs_scenTags));
    CHECK_STR("BREAK THE TARGETS!", menu::menuStrNth(menu::kMs_drillTags, 17));
    CHECK_STR("All Off", menu::menuStrNth(menu::kMs_oq_presets, 4));
    CHECK_STR("Saves to SD on exit", menu::menuStr(menu::kMs_oq_statusNotes));
    CHECK_STR("Settings & Personal Bests reset.", menu::menuStrNth(menu::kMs_oq_statusNotes, 7));
    CHECK_STR("Max OSDs", menu::menuStrNth(menu::kMs_oq_subNames, 21));
    CHECK_STR("Still reading the card...", menu::menuStrNth(menu::kMs_browser, 0));
    CHECK_STR("No recordings found on the SD card.", menu::menuStrNth(menu::kMs_browser, 8));
    CHECK_STR("Slots: P1 %s  CPU %s", menu::menuStrNth(menu::kMs_browser, 16));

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
