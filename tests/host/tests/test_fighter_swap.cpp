// Host unit tests for mid-session Fighter Swap core logic
// (src/extra/fighter_swap_core.h) and P_FIGHTER_SWAP baseline menu wiring.
#include <string.h>

#include "extra/fighter_swap_core.h"
#include "extra/mini_css_core.h"
#include "host/test.h"
#include "main/cpu/actions.h"
#include "main/extra.h"
#include "main/ui/pages/fighter_swap.h"
#include "main/ui/pages/pages.h"

using namespace tm;

TEST(fighter_swap, roster_is_complete_alphabetical_and_excludes_invalid_ids)
{
    const extra::FighterSwapEntry* roster = extra::fighterSwapRoster();
    CHECK_EQ(45, extra::kFighterSwapCount);

    bool seenKind[64];
    memset(seenKind, 0, sizeof(seenKind));

    for (int i = 0; i < extra::kFighterSwapCount; i++)
    {
        REQUIRE(roster[i].name != NULL);
        CHECK(roster[i].name[0] != '\0');
        CHECK(roster[i].gmKind < 64);
        CHECK(!seenKind[roster[i].gmKind]);
        seenKind[roster[i].gmKind] = true;
        CHECK_EQ(i, extra::fighterSwapIndexOfKind(roster[i].gmKind));
        CHECK_EQ(extra::fighterSwapSetGroup(roster[i].gmKind), roster[i].setGroup);
        if (i > 0)
        {
            CHECK(strcmp(roster[i - 1].name, roster[i].name) < 0);
        }
    }

    // Brawl Pokemon Trainer trio (0x1D, 0x1F, 0x21), solo Nana (0x12), and
    // Alloys (0x2E..0x31) must be omitted.
    CHECK_EQ(-1, extra::fighterSwapIndexOfKind(0x1D));
    CHECK_EQ(-1, extra::fighterSwapIndexOfKind(0x1F));
    CHECK_EQ(-1, extra::fighterSwapIndexOfKind(0x21));
    CHECK_EQ(-1, extra::fighterSwapIndexOfKind(0x12));
    CHECK_EQ(-1, extra::fighterSwapIndexOfKind(0x2E));
    CHECK_EQ(-1, extra::fighterSwapIndexOfKind(0x2F));
    CHECK_EQ(-1, extra::fighterSwapIndexOfKind(0x30));
    CHECK_EQ(-1, extra::fighterSwapIndexOfKind(0x31));

    // Verify key P+ 3.2.1 CSS icons (MuSelchkind) and Hold-L variants.
    const extra::FighterSwapEntry* zard = extra::fighterSwapAt(extra::fighterSwapIndexOfKind(0x1E));
    const extra::FighterSwapEntry* squirtle = extra::fighterSwapAt(extra::fighterSwapIndexOfKind(0x20));
    const extra::FighterSwapEntry* ivy = extra::fighterSwapAt(extra::fighterSwapIndexOfKind(0x22));
    const extra::FighterSwapEntry* roy = extra::fighterSwapAt(extra::fighterSwapIndexOfKind(0x32));
    const extra::FighterSwapEntry* mewtwo = extra::fighterSwapAt(extra::fighterSwapIndexOfKind(0x33));
    const extra::FighterSwapEntry* knuckles = extra::fighterSwapAt(extra::fighterSwapIndexOfKind(0x35));
    const extra::FighterSwapEntry* sopo = extra::fighterSwapAt(extra::fighterSwapIndexOfKind(0x11));
    const extra::FighterSwapEntry* giga = extra::fighterSwapAt(extra::fighterSwapIndexOfKind(0x2C));
    const extra::FighterSwapEntry* wman = extra::fighterSwapAt(extra::fighterSwapIndexOfKind(0x2D));
    REQUIRE(zard != NULL && squirtle != NULL && ivy != NULL);
    REQUIRE(roy != NULL && mewtwo != NULL && knuckles != NULL);
    REQUIRE(sopo != NULL && giga != NULL && wman != NULL);
    CHECK_EQ(0x2A, zard->cssIcon);
    CHECK_EQ(0x2B, squirtle->cssIcon);
    CHECK_EQ(0x2C, ivy->cssIcon);
    CHECK_EQ(0x2D, roy->cssIcon);
    CHECK_EQ(0x2E, mewtwo->cssIcon);
    CHECK_EQ(0x30, knuckles->cssIcon);
    CHECK_EQ(0x10, sopo->cssIcon);
    CHECK_EQ(0x0C, giga->cssIcon);
    CHECK_EQ(0x15, wman->cssIcon);
    CHECK(extra::fighterSwapAt(-1) == NULL);
    CHECK(extra::fighterSwapAt(extra::kFighterSwapCount) == NULL);
}

TEST(fighter_swap, set_budget_honors_shared_sets_and_extra_limit)
{
    // Shared pairs must collapse to one set.
    CHECK_EQ(extra::fighterSwapSetGroup(0x10), extra::fighterSwapSetGroup(0x11)); // ICs / Sopo
    CHECK_EQ(extra::fighterSwapSetGroup(0x0E), extra::fighterSwapSetGroup(0x0F)); // Zelda / Sheik
    CHECK_EQ(extra::fighterSwapSetGroup(0x03), extra::fighterSwapSetGroup(0x04)); // Samus / ZSS
    CHECK_EQ(extra::fighterSwapSetGroup(0x0C), extra::fighterSwapSetGroup(0x2C)); // Bowser / Giga Bowser
    CHECK_EQ(extra::fighterSwapSetGroup(0x17), extra::fighterSwapSetGroup(0x2D)); // Wario / Wario-Man

    // Solo Pokemon use distinct sets in P+.
    CHECK(extra::fighterSwapSetGroup(0x1E) != extra::fighterSwapSetGroup(0x20));
    CHECK(extra::fighterSwapSetGroup(0x20) != extra::fighterSwapSetGroup(0x22));
    CHECK(extra::fighterSwapSetGroup(0x1E) != extra::fighterSwapSetGroup(0x22));

    // 4 players with 4 distinct sets: refused when extra holds set 3, allowed without.
    const u8 fourDistinct[4] = {0x00, 0x07, 0x09, 0x27}; // Mario, Fox, Luigi, Jigglypuff
    const bool allActive[4] = {true, true, true, true};
    CHECK_EQ(4, extra::fighterSwapDistinctSets(fourDistinct, allActive, 4));
    CHECK(!extra::fighterSwapFitsBudget(fourDistinct, allActive, 4, true));
    CHECK(extra::fighterSwapFitsBudget(fourDistinct, allActive, 4, false));

    // 4 players where 2 share a set (Zelda + Sheik, plus Mario + Fox) = 3 sets -> allowed!
    const u8 sharedZeldaSheik[4] = {0x00, 0x07, 0x0E, 0x0F};
    CHECK_EQ(3, extra::fighterSwapDistinctSets(sharedZeldaSheik, allActive, 4));
    CHECK(extra::fighterSwapFitsBudget(sharedZeldaSheik, allActive, 4, true));

    // 4 players where ICs + Sopo share a set, Samus + ZSS share a set = 2 sets -> allowed!
    const u8 twoSharedPairs[4] = {0x10, 0x11, 0x03, 0x04};
    CHECK_EQ(2, extra::fighterSwapDistinctSets(twoSharedPairs, allActive, 4));
    CHECK(extra::fighterSwapFitsBudget(twoSharedPairs, allActive, 4, true));

    // Inactive slots do not consume sets.
    const bool twoActive[4] = {true, true, false, false};
    CHECK_EQ(2, extra::fighterSwapDistinctSets(fourDistinct, twoActive, 4));
    CHECK(extra::fighterSwapFitsBudget(fourDistinct, twoActive, 4, true));
}

TEST(fighter_swap, costume_clamping_and_live_index_lookup)
{
    CHECK_EQ(0, extra::fighterSwapClampCostume(-1, 15));
    CHECK_EQ(0, extra::fighterSwapClampCostume(5, 0));
    CHECK_EQ(0, extra::fighterSwapClampCostume(5, 1));
    CHECK_EQ(4, extra::fighterSwapClampCostume(4, 15));
    CHECK_EQ(14, extra::fighterSwapClampCostume(20, 15));
    CHECK_EQ(49, static_cast<int>(extra::kFighterSwapMaxCostume));
    CHECK_EQ(49, extra::fighterSwapClampCostume(99, 50));
    CHECK_EQ(45, extra::fighterSwapClampCostume(45, 50));

    // Wario's P+ costume file table starts at file 6 (costume index 0).
    const u8 warioFiles[6] = {6, 7, 10, 8, 11, 9};
    CHECK_EQ(0, extra::fighterSwapFindCostumeIndex(6, 0, warioFiles, 6));
    CHECK_EQ(2, extra::fighterSwapFindCostumeIndex(10, 2, warioFiles, 6));
    // Fallback scan when colorNo does not match.
    CHECK_EQ(3, extra::fighterSwapFindCostumeIndex(8, 0, warioFiles, 6));
    // Unknown file falls back cleanly to 0.
    CHECK_EQ(0, extra::fighterSwapFindCostumeIndex(62, 0, warioFiles, 6));
    CHECK_EQ(0, extra::fighterSwapFindCostumeIndex(6, 0, NULL, 0));
}

TEST(fighter_swap, counter_ft_kind_matches_djc_and_float_fighters)
{
    // Verify DJC/Float counter compatibility mapping matches cpu/actions.cpp.
    const cpu::Action* djc = cpu::action(cpu::kListGround, 41);
    const cpu::Action* flt = cpu::action(cpu::kListGround, 46);
    REQUIRE(djc != NULL && (djc->flags & cpu::kForDjc) != 0);
    REQUIRE(flt != NULL && (flt->flags & cpu::kForFloat) != 0);

    CHECK(cpu::fitsKind(djc, extra::fighterSwapCounterFtKind(0x0B)));  // Ness
    CHECK(cpu::fitsKind(djc, extra::fighterSwapCounterFtKind(0x1B)));  // Lucas
    CHECK(cpu::fitsKind(djc, extra::fighterSwapCounterFtKind(0x33)));  // Mewtwo
    CHECK(!cpu::fitsKind(djc, extra::fighterSwapCounterFtKind(0x07))); // Fox

    CHECK(cpu::fitsKind(flt, extra::fighterSwapCounterFtKind(0x0D)));  // Peach
    CHECK(cpu::fitsKind(flt, extra::fighterSwapCounterFtKind(0x16)));  // Ganondorf
    CHECK(cpu::fitsKind(flt, extra::fighterSwapCounterFtKind(0x33)));  // Mewtwo
    CHECK(!cpu::fitsKind(flt, extra::fighterSwapCounterFtKind(0x07))); // Fox
}

TEST(fighter_swap, page_uses_disjoint_scratch_and_updates_dynamic_bounds)
{
    const ui::Page& page = ui::pages::kFighterSwap;
    CHECK_EQ(6, page.count);
    CHECK(strcmp(page.title, "Fighter Swap") == 0);
    CHECK(strcmp(page.options[0].name, "P1 Fighter") == 0);
    CHECK(strcmp(page.options[1].name, "P1 Costume") == 0);
    CHECK(strcmp(page.options[2].name, "CPU Fighter") == 0);
    CHECK(strcmp(page.options[3].name, "CPU Costume") == 0);
    CHECK(strcmp(page.options[4].name, "Apply Swap") == 0);
    CHECK_EQ(ui::kKindFunc, page.options[4].kind);
    CHECK(strcmp(page.options[5].name, "Random Opponent") == 0);
    CHECK_EQ(ui::kKindFunc, page.options[5].kind);
    CHECK((page.options[5].flags & ui::kFlagHideWhenDisabled) != 0);

    static const char* const kTestNames[3] = {"Alpha", "Beta", "Gamma"};
    main::setFighterSwapLabels(kTestNames, 2);
    main::setFighterSwapCostumeMax(0, 14);
    main::setFighterSwapCostumeMax(1, 17);
    CHECK_EQ(2, page.options[0].max);
    CHECK_EQ(14, page.options[1].max);
    CHECK_EQ(2, page.options[2].max);
    CHECK_EQ(17, page.options[3].max);

    // Detach restores safe 1-entry fallback.
    main::setFighterSwapLabels(NULL, 0);
    main::setFighterSwapCostumeMax(0, 0);
    main::setFighterSwapCostumeMax(1, 0);
    CHECK_EQ(0, page.options[0].max);
    CHECK_EQ(0, page.options[1].max);
    CHECK_EQ(0, page.options[2].max);
    CHECK_EQ(0, page.options[3].max);
}

TEST(fighter_swap, mini_css_8x6_grid_bijection_navigation_and_layout)
{
    CHECK_EQ(45, extra::kMiniCssCount);
    CHECK_EQ(48, extra::kMiniCssSlots);

    // 1. Exact 1-to-1 bijection between the 45 8x6 grid cells and fighterSwapRoster().
    bool seenRoster[extra::kFighterSwapCount];
    memset(seenRoster, 0, sizeof(seenRoster));
    for (int c = 0; c < extra::kMiniCssCount; c++)
    {
        int rIdx = extra::miniCssRosterIndex(c);
        REQUIRE(rIdx >= 0 && rIdx < extra::kFighterSwapCount);
        CHECK(!seenRoster[rIdx]);
        seenRoster[rIdx] = true;
        CHECK_EQ(c, static_cast<int>(extra::miniCssCellForRoster(static_cast<u8>(rIdx))));
    }
    for (int i = 0; i < extra::kFighterSwapCount; i++)
    {
        CHECK(seenRoster[i]);
    }

    // 2. Navigation wraps cleanly on full rows, partial row 5 (cells 40..44), vertical columns,
    //    negative modulo underflow, and simultaneous diagonal stepping.
    CHECK_EQ(7, static_cast<int>(extra::miniCssMove(0, -1, 0)));
    CHECK_EQ(0, static_cast<int>(extra::miniCssMove(7, 1, 0)));
    CHECK_EQ(40, static_cast<int>(extra::miniCssMove(44, 1, 0)));
    CHECK_EQ(44, static_cast<int>(extra::miniCssMove(40, -1, 0)));
    CHECK_EQ(5, static_cast<int>(extra::miniCssMove(37, 0, 1)));
    CHECK_EQ(37, static_cast<int>(extra::miniCssMove(5, 0, -1)));
    CHECK_EQ(44, static_cast<int>(extra::miniCssMove(36, 0, 1)));
    CHECK_EQ(4, static_cast<int>(extra::miniCssMove(44, 0, 1)));
    CHECK_EQ(4, static_cast<int>(extra::miniCssMove(0, -100, 0)));
    CHECK_EQ(43, static_cast<int>(extra::miniCssMove(40, -12, 0)));
    CHECK_EQ(9, static_cast<int>(extra::miniCssMove(0, 1, 1)));
    CHECK_EQ(0, static_cast<int>(extra::miniCssMove(9, -1, -1)));
    CHECK_EQ(5, static_cast<int>(extra::miniCssMove(36, 1, 1)));

    // 3. Layout fits cleanly inside Rail and Tabs panes with zero cell overlap.
    for (int m = 0; m < 2; m++)
    {
        extra::MiniCssLayout lo = extra::miniCssLayout(m == 0);
        CHECK(lo.panelL < lo.panelR);
        CHECK(lo.panelB <= 362.0f);
        CHECK(lo.panelT + lo.hdrH < lo.gridY);
        for (int c = 0; c < extra::kMiniCssCount; c++)
        {
            float x = 0.0f, y = 0.0f;
            extra::miniCssCellRect(lo, c, x, y);
            CHECK(x >= lo.panelL + 2.0f);
            CHECK(x + lo.cellW <= lo.panelR - 2.0f);
            CHECK(y >= lo.panelT + lo.hdrH + 2.0f);
            CHECK(y + lo.cellH <= lo.panelB - 2.0f);
        }
    }

    // 4. Costume cycling matches native Brawl CSS: X/Y on GCC/Classic (L/R ignored),
    //    A on Sideways Wiimote, and C/2 on Nunchuk.
    u8 cos = 0;
    CHECK(!extra::miniCssCostumeStep(game::kPadTypeGcc, game::kPadL, 5, cos));
    CHECK(!extra::miniCssCostumeStep(game::kPadTypeGcc, game::kPadR, 5, cos));
    CHECK(!extra::miniCssCostumeStep(game::kPadTypeClassic, game::kPadL, 5, cos));
    CHECK(!extra::miniCssCostumeStep(game::kPadTypeClassic, game::kPadR, 5, cos));
    CHECK_EQ(0, static_cast<int>(cos));
    CHECK(extra::miniCssCostumeStep(game::kPadTypeGcc, game::kPadY, 5, cos));
    CHECK_EQ(1, static_cast<int>(cos));
    CHECK(extra::miniCssCostumeStep(game::kPadTypeClassic, game::kPadX, 5, cos));
    CHECK_EQ(0, static_cast<int>(cos));
    CHECK(extra::miniCssCostumeStep(game::kPadTypeGcc, game::kPadX, 5, cos));
    CHECK_EQ(5, static_cast<int>(cos));
    CHECK(extra::miniCssCostumeStep(game::kPadTypeWiimote, game::kPadWiiA, 5, cos));
    CHECK_EQ(0, static_cast<int>(cos));
    CHECK(extra::miniCssCostumeStep(game::kPadTypeNunchuk, game::kPadWii2, 5, cos));
    CHECK_EQ(1, static_cast<int>(cos));
    CHECK(extra::miniCssCostumeStep(game::kPadTypeNunchuk, game::kPadNunchukC, 5, cos));
    CHECK_EQ(0, static_cast<int>(cos));
    CHECK(!extra::miniCssCostumeStep(game::kPadTypeGcc, game::kPadY, 0, cos));
}

namespace {
    static bool onlyFoxOrFalcoCpu(int slot, u8 gmKind)
    {
        return slot == 1 && (gmKind == 0x07u || gmKind == 0x15u);
    }
    static bool onlyFoxCpu(int slot, u8 gmKind)
    {
        return slot == 1 && gmKind == 0x07u;
    }
}

TEST(fighter_swap, random_opponent_picker_excludes_current_and_variants_and_honors_filter)
{
    u32 rng = 0x12345678u;
    bool seen[extra::kFighterSwapCount];
    memset(seen, 0, sizeof(seen));
    const u8 curFox = 0x07u;
    for (int i = 0; i < 400; i++)
    {
        int idx = extra::fighterSwapPickRandomCpuIndex(NULL, curFox, rng);
        REQUIRE(idx >= 0 && idx < extra::kFighterSwapCount);
        const extra::FighterSwapEntry* e = extra::fighterSwapAt(idx);
        REQUIRE(e != NULL);
        CHECK(e->gmKind != curFox);
        CHECK(e->gmKind != 0x2Cu); // excludes Giga Bowser
        CHECK(e->gmKind != 0x2Du); // excludes Wario-Man
        CHECK(e->gmKind != 0x11u); // excludes Sopo
        seen[idx] = true;
    }
    int distinct = 0;
    for (int i = 0; i < extra::kFighterSwapCount; i++)
    {
        if (seen[i]) distinct++;
    }
    CHECK(distinct >= 38); // uniform coverage across the 41 eligible fighters != Fox

    // Filter honoring: when only Fox (0x07) and Falco (0x15) are allowed and CPU is Fox, must pick Falco.
    int filtered = extra::fighterSwapPickRandomCpuIndex(onlyFoxOrFalcoCpu, 0x07u, rng);
    REQUIRE(filtered >= 0);
    CHECK_EQ(0x15u, static_cast<unsigned>(extra::fighterSwapAt(filtered)->gmKind));

    // When filter allows only current CPU, returns -1 cleanly.
    CHECK_EQ(-1, extra::fighterSwapPickRandomCpuIndex(onlyFoxCpu, 0x07u, rng));
    // Opposite swap: current Falco -> picks Fox.
    int backToFox = extra::fighterSwapPickRandomCpuIndex(onlyFoxOrFalcoCpu, 0x15u, rng);
    REQUIRE(backToFox >= 0);
    CHECK_EQ(0x07u, static_cast<unsigned>(extra::fighterSwapAt(backToFox)->gmKind));
}
