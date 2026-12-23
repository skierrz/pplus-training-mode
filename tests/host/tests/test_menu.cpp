// The menu's option logic (src/main/ui/menu.cpp) and the lab menu's own
// tables (src/main/ui/pages/, every page compiled as it is).
//
// Every setting the mod has is a row of these tables: a byte offset into
// main::Settings, a range and a default. A row added with a wrong offset,
// a default outside its range, or a field the card does not keep works on
// screen and is wrong where nobody looks: these tests look at every row.
#include <gf/gf_pad_status.h>

#include "extra/curated_menu.h"
#include "extra/curated_isolation_core.h"
#include "extra/menu_descriptions.h"
#include "extra/menu_summaries.h"
#include "extra/olimar_pikmin_logic.h"
#include "extra/scenario_presets_core.h"
#include "host/canvas.h"
#include "host/card.h"
#include "host/fakes.h"
#include "host/log.h"
#include "host/test.h"
#include "main/cpu/lab_data.h"
#include "main/cpu/options.h"
#include "main/cpu/tech_logic.h"
#include "main/display/display.h"
#include "main/extra.h"
#include "main/game/overlays.h"
#include "main/gfx/text.h"
#include "main/lab.h"
#include "main/settings.h"
#include "main/storage/storage.h"
#include "main/storage/settings_file.h"
#include "main/ui/hud_layout.h"
#include "main/ui/lab_menu.h"
#include "main/ui/menu.h"
#include "main/ui/menu_internal.h"
#include "main/ui/menu_theme_core.h"
#include "main/ui/osd.h"
#include "main/ui/pages/cpu_rows.h"
#include "main/ui/pages/fighter_swap.h"
#include "main/ui/pages/pages.h"
#include "main/ui/pages/scenarios.h"
#include "main/ui/style.h"
#include "main/ui/suggested_osds.h"
#include "shared/game/menu_sound.h"

using namespace tm;
using main::Settings;

namespace {
    bool stored(const ui::Option& o)
    {
        return ui::hasValue(o) && (o.flags & (ui::kFlagUnavailable | ui::kFlagScratch)) == 0;
    }

    int low(const ui::Option& o)
    {
        return o.kind == ui::kKindInt ? o.min : 0;
    }

    int high(const ui::Option& o)
    {
        return o.kind == ui::kKindToggle ? 1 : o.max;
    }

    const char* nameOf(const ui::Option& o)
    {
        return o.name != NULL ? o.name : "(no name)";
    }

    void bootLab()
    {
        if (cpu::moveCpuActive())
        {
            cpu::moveCpuToggle();
        }
        if (cpu::freezeCpuActive())
        {
            cpu::freezeCpuToggle();
        }
        ui::syncStopEscapeRow();
        storage::detach();
        u8* block = host::fakes::block();
        memset(block, 0, iface::kSettingsBlockSize);
        main::loadSettings(block);
        storage::attach(block);
    }

    // The sounds asked for since the log was last cleared, by id.
    int sounds(int id)
    {
        char line[32];
        snprintf(line, sizeof(line), "ui: sound %d ", id);
        return host::log::count(line);
    }
}

// ---- the lab menu's tables --------------------------------------------------

TEST(lab_menu, every_row_is_well_formed)
{
    bootLab();
    const ui::MenuDef& menu = ui::labMenu();
    CHECK_EQ(ui::pages::P_COUNT, menu.pageCount);
    int rows = 0;
    for (int p = 0; p < menu.pageCount; p++)
    {
        const ui::Page& page = *menu.pages[p];
        REQUIRE(page.title != NULL);
        for (int i = 0; i < page.count; i++)
        {
            const ui::Option& o = page.options[i];
            const char* problem = NULL;
            int width = (o.flags & ui::kFlagHalf) ? 2 : 1;
            if (o.kind > ui::kKindInfo)
            {
                problem = "an unknown kind";
            }
            else if (o.name == NULL && (o.flags & ui::kFlagHidden) == 0)
            {
                problem = "no name, and not a hidden row";
            }
            else if (o.kind == ui::kKindMenu && (o.max < 0 || o.max >= menu.pageCount))
            {
                problem = "opens a page that does not exist";
            }
            else if (ui::hasValue(o) && (o.def < low(o) || o.def > high(o)))
            {
                problem = "its default is outside its range";
            }
            else if (ui::hasValue(o) && low(o) > high(o))
            {
                problem = "an empty range";
            }
            else if (o.kind == ui::kKindChoice && o.data == NULL)
            {
                problem = "a choice without labels";
            }
            else if (stored(o) && (o.offset < offsetof(Settings, general) || o.offset + width > sizeof(Settings)))
            {
                problem = "its value lies outside the settings' fields";
            }
            else if (stored(o) && width == 2 && (o.offset & 1) != 0)
            {
                problem = "a 16-bit value at an odd offset";
            }
            else if ((o.flags & ui::kFlagScratch) != 0 && o.offset + width > ui::kScratchBytes)
            {
                problem = "its value lies outside the menu's scratch bytes";
            }
            else if (stored(o) && width == 1 && (low(o) < -128 || high(o) > ((o.flags & ui::kFlagSigned) ? 127 : 255)))
            {
                problem = "a range a byte cannot hold";
            }
            else if (stored(o) && low(o) < 0 && (o.flags & ui::kFlagSigned) == 0)
            {
                problem = "a negative range on an unsigned value";
            }
            else if ((o.flags & ui::kFlagBit) != 0
                     && ((o.kind != ui::kKindToggle && !(o.kind == ui::kKindChoice && o.max == 1))
                         || (o.flags & (ui::kFlagHalf | ui::kFlagSigned)) != 0
                         || o.min < 1 || o.min > 0xFF || (o.min & (o.min - 1)) != 0))
            {
                problem = "a bit flag row must be an unsigned byte toggle or 2-choice row with a single-bit mask";
            }
            if (problem == NULL && o.kind == ui::kKindChoice)
            {
                const char* const* labels = static_cast<const char* const*>(o.data);
                for (int v = 0; v <= o.max && problem == NULL; v++)
                {
                    problem = labels[v] == NULL ? "a choice value without a label" : NULL;
                }
            }
            if (problem == NULL && o.desc != NULL)
            {
                problem = "match-module Option::desc must stay NULL (descriptions live in extra)";
            }
            if (problem != NULL)
            {
                host::test::fail(__FILE__, __LINE__, "page \"%s\" row %d \"%s\": %s", page.title, i, nameOf(o), problem);
            }
            rows++;
        }
    }
    NOTE("%d rows on %d pages", rows, menu.pageCount);
    storage::detach();
}

TEST(lab_menu, defaults_are_the_rows_defaults_and_clamping_keeps_them)
{
    bootLab();
    const ui::MenuDef& menu = ui::labMenu();
    Settings defaults = main::settings();
    for (int p = 0; p < menu.pageCount; p++)
    {
        const ui::Page& page = *menu.pages[p];
        for (int i = 0; i < page.count; i++)
        {
            const ui::Option& o = page.options[i];
            if (stored(o) && ui::optionValue(menu, o) != o.def)
            {
                // Two rows on one field must agree on its default.
                host::test::fail(__FILE__, __LINE__, "page \"%s\" row \"%s\": after a reset its value is %d, its default %d",
                                 page.title, nameOf(o), ui::optionValue(menu, o), o.def);
            }
        }
    }
    ui::clampSettings();
    CHECK(memcmp(&defaults, &main::settings(), sizeof(Settings)) == 0);
    storage::detach();
}

// The card must keep what a row sets, or the row is one of those kept for
// the session only on purpose (src/main/storage/settings_file.cpp lists
// them and says why). Each row in turn: set to another value, saved, the
// console switched off and on.
TEST(lab_menu, every_rows_setting_survives_a_save_and_a_boot_unless_it_is_for_the_session_only)
{
    static const char* const kSessionOnly[] = {
        "general.playerPercent..ledgeHud",  "general.cameraMode..moveStaling", "general.playerInfiniteShields",
        "display.debugOverlay..grabViz",    "display.psaInspector",            "info[0..1]",
        "cpu.percent..control",             "cpu.options.intangible",          "comboTrainer.enabled",
        "recording (randomPercent..ext)",   "techInvis",                       "characterRng",
        "stageOptions",                     "fighterMechanics",                "inputViewerOpts.threatRange",
        "inputViewerOpts.threatTrigger",    "fighterKits",
    };
    struct Range {
        u32 from, to;
    };
#define FIELD(f) {offsetof(Settings, f), offsetof(Settings, f) + sizeof(((Settings*)0)->f)}
    static const Range kRanges[] = {
        {offsetof(Settings, general.playerPercent), offsetof(Settings, general.ledgeMaxFrames)},
        {offsetof(Settings, general.cameraMode), offsetof(Settings, general.diDisplay)},
        FIELD(general.playerInfiniteShields),
        {offsetof(Settings, display.debugOverlay), offsetof(Settings, display.inputViewer)},
        FIELD(display.psaInspector),
        FIELD(info),
        {offsetof(Settings, cpu.percent), offsetof(Settings, cpu.options.behavior)},
        FIELD(cpu.options.intangible),
        FIELD(comboTrainer.enabled),
        {offsetof(Settings, recording.randomPercent), offsetof(Settings, recording.respawnAutoDrop)},
        FIELD(techInvis),
        FIELD(characterRng),
        FIELD(stageOptions),
        FIELD(fighterMechanics),
        FIELD(inputViewerOpts.threatRange),
        FIELD(inputViewerOpts.threatTrigger),
        FIELD(fighterKits),
    };
#undef FIELD
    CHECK_EQ(sizeof(kSessionOnly) / sizeof(kSessionOnly[0]), sizeof(kRanges) / sizeof(kRanges[0]));

    bootLab();
    const ui::MenuDef& menu = ui::labMenu();
    int kept = 0, session = 0;
    for (int p = 0; p < menu.pageCount; p++)
    {
        const ui::Page& page = *menu.pages[p];
        for (int i = 0; i < page.count; i++)
        {
            const ui::Option& o = page.options[i];
            if (!stored(o) || low(o) == high(o))
            {
                continue;
            }
            bool sessionOnly = false;
            for (u32 r = 0; r < sizeof(kRanges) / sizeof(kRanges[0]); r++)
            {
                sessionOnly = sessionOnly || (o.offset >= kRanges[r].from && o.offset < kRanges[r].to);
            }
            host::card::reset();
            bootLab();
            int other = o.def < high(o) ? o.def + 1 : o.def - 1;
            ui::setOptionValue(menu, o, other);
            if (o.offset == offsetof(Settings, osd.preset) && o.onChange != NULL)
            {
                // OSD Preset is derived on load from the 22 saved OSD toggle bytes.
                o.onChange();
            }
            storage::settingsMenuClosed();
            for (int f = 0; f < 4; f++)
            {
                storage::settingsUpdate();
            }
            bootLab();
            int found = ui::optionValue(menu, o);
            if (!sessionOnly && found != other)
            {
                host::test::fail(__FILE__, __LINE__,
                                 "page \"%s\" row \"%s\" (offset %d of main::Settings): set to %d and saved, it is %d "
                                 "after a boot. Its field is not in a stored area (src/main/storage/areas.cpp), or lies "
                                 "in an area's reserved bytes.",
                                 page.title, nameOf(o), o.offset, other, found);
            }
            if (sessionOnly && found != o.def)
            {
                host::test::fail(__FILE__, __LINE__,
                                 "page \"%s\" row \"%s\": a session-only setting came back from the card as %d", page.title,
                                 nameOf(o), found);
            }
            kept += sessionOnly ? 0 : 1;
            session += sessionOnly ? 1 : 0;
        }
    }
    CHECK(kept > 100);
    NOTE("%d rows kept by the card, %d for the session only", kept, session);
    storage::detach();
}

// ---- stepping through a menu ------------------------------------------------

namespace {
    // A small menu over eight bytes: every kind of row.
    u8 s_values[8];
    int s_funcCalls = 0;
    int s_changes = 0;
    bool s_gate = false;

    u8* values()
    {
        return s_values;
    }
    void func()
    {
        s_funcCalls++;
    }
    void changed()
    {
        s_changes++;
    }
    bool gate()
    {
        return s_gate;
    }

    const char* const kSpeeds[] = {"Slow", TM_UNAVAILABLE_LABEL "Medium", TM_UNAVAILABLE_LABEL "Fast", "Full"};
    const char* const kEnds[] = {TM_UNAVAILABLE_LABEL "None", "One", TM_UNAVAILABLE_LABEL "Two"};

    enum { kRowInt, kRowHalf, kRowChoice, kRowEnds, kRowToggle, kRowFunc, kRowGated, kRowHidden, kRowNa, kRowSub };
    const ui::Option kTop[] = {
        {ui::kKindInt, ui::kFlagSigned, 0, -3, 3, 0, 0, "Signed", "", "%d", changed, NULL},
        {ui::kKindInt, ui::kFlagHalf, 2, 0, 999, 500, 0, "Percent", "", "%d", changed, NULL},
        {ui::kKindChoice, 0, 4, 0, 3, 0, 0, "Speed", "", kSpeeds, changed, NULL},
        {ui::kKindChoice, 0, 5, 0, 2, 1, 0, "Ends", "", kEnds, changed, NULL},
        {ui::kKindToggle, 0, 6, 0, 1, 0, 0, "Toggle", "", NULL, changed, NULL},
        {ui::kKindFunc, 0, 0, 0, 0, 0, 0, "Run", "", NULL, func, NULL},
        {ui::kKindToggle, 0, 7, 0, 1, 0, 0, "Gated", "", NULL, changed, gate},
        {ui::kKindInfo, ui::kFlagHidden, 0, 0, 0, 0, 0, NULL, "", NULL, NULL, NULL},
        {ui::kKindToggle, ui::kFlagUnavailable, 0, 0, 1, 1, 0, "Not built", "", NULL, NULL, NULL},
        {ui::kKindMenu, 0, 0, 0, 1, 0, 0, "More", "", NULL, NULL, NULL},
    };
    const ui::Option kLong[] = {
        {ui::kKindInfo, 0, 0, 0, 0, 0, 0, "r0", "", NULL, NULL, NULL},  {ui::kKindInfo, 0, 0, 0, 0, 0, 0, "r1", "", NULL, NULL, NULL},
        {ui::kKindInfo, 0, 0, 0, 0, 0, 0, "r2", "", NULL, NULL, NULL},  {ui::kKindInfo, 0, 0, 0, 0, 0, 0, "r3", "", NULL, NULL, NULL},
        {ui::kKindInfo, 0, 0, 0, 0, 0, 0, "r4", "", NULL, NULL, NULL},  {ui::kKindInfo, 0, 0, 0, 0, 0, 0, "r5", "", NULL, NULL, NULL},
        {ui::kKindInfo, 0, 0, 0, 0, 0, 0, "r6", "", NULL, NULL, NULL},  {ui::kKindInfo, 0, 0, 0, 0, 0, 0, "r7", "", NULL, NULL, NULL},
        {ui::kKindInfo, 0, 0, 0, 0, 0, 0, "r8", "", NULL, NULL, NULL},  {ui::kKindInfo, 0, 0, 0, 0, 0, 0, "r9", "", NULL, NULL, NULL},
        {ui::kKindInfo, 0, 0, 0, 0, 0, 0, "r10", "", NULL, NULL, NULL}, {ui::kKindInfo, 0, 0, 0, 0, 0, 0, "r11", "", NULL, NULL, NULL},
        {ui::kKindInfo, 0, 0, 0, 0, 0, 0, "r12", "", NULL, NULL, NULL}, {ui::kKindInfo, 0, 0, 0, 0, 0, 0, "r13", "", NULL, NULL, NULL},
        {ui::kKindMenu, 0, 0, 0, 1, 0, 0, "Again", "", NULL, NULL, NULL},
    };
    const ui::Page kTopPage = {"Top", kTop, sizeof(kTop) / sizeof(kTop[0]), {0, 0, 0}};
    const ui::Page kLongPage = {"Long", kLong, sizeof(kLong) / sizeof(kLong[0]), {0, 0, 0}};
    const ui::Page* const kSmallPages[] = {&kTopPage, &kLongPage};
    const ui::MenuDef kSmall = {kSmallPages, 2, values};

    ui::MenuState s_state;

    void open()
    {
        memset(s_values, 0, sizeof(s_values));
        s_funcCalls = s_changes = 0;
        s_gate = false;
        ui::g_menuQuiet = false;
        ui::defaultAll(kSmall);
        ui::menuReset(kSmall, s_state);
        host::log::clear();
    }

    bool press(int up, int down, int left, int right, bool a, bool b)
    {
        ui::MenuInput in = {up, down, left, right, a, b};
        return ui::menuStep(kSmall, s_state, in);
    }
    void down(int times = 1)
    {
        for (int i = 0; i < times; i++)
        {
            press(0, 1, 0, 0, false, false);
        }
    }
    void right(int times = 1)
    {
        for (int i = 0; i < times; i++)
        {
            press(0, 0, 0, 1, false, false);
        }
    }
    void left(int times = 1)
    {
        for (int i = 0; i < times; i++)
        {
            press(0, 0, 1, 0, false, false);
        }
    }
    int cursor()
    {
        return s_state.cursor[ui::currentPage(s_state)];
    }
    int value(int row)
    {
        return ui::optionValue(kSmall, kTop[row]);
    }
}

TEST(menu, values_change_within_their_range_and_sound_only_when_they_change)
{
    open();
    CHECK_EQ(0, value(kRowInt));
    CHECK_EQ(500, value(kRowHalf));
    CHECK_EQ(1, value(kRowEnds));
    CHECK_EQ(1, value(kRowNa)); // a row not built shows its default

    // A signed value down to its minimum, and no further.
    left(5);
    CHECK_EQ(-3, value(kRowInt));
    CHECK_EQ(static_cast<s8>(-3), static_cast<s8>(s_values[0]));
    CHECK_EQ(3, s_changes);
    CHECK_EQ(3, sounds(game::kSoundMove));
    right(9);
    CHECK_EQ(3, value(kRowInt));

    // A 16-bit value: two bytes, the others untouched.
    down();
    CHECK_EQ(kRowHalf, cursor());
    right(2);
    CHECK_EQ(502, value(kRowHalf));
    CHECK_EQ(0, s_values[4]);
    left(600);
    CHECK_EQ(0, value(kRowHalf));
    ui::setOptionValue(kSmall, kTop[kRowHalf], 999);
    right();
    CHECK_EQ(999, value(kRowHalf));
}

// Values listed but not built yet are stepped over, or the row stays.
TEST(menu, a_choice_steps_over_values_not_built_yet)
{
    open();
    down(2);
    CHECK_EQ(kRowChoice, cursor());
    right();
    CHECK_EQ(3, value(kRowChoice)); // Slow to Full, past Medium and Fast
    right();
    CHECK_EQ(3, value(kRowChoice));
    left();
    CHECK_EQ(0, value(kRowChoice));
    CHECK_EQ(2, s_changes);

    // Nothing built on either side: the value stays, silently.
    down();
    host::log::clear();
    right();
    left();
    CHECK_EQ(1, value(kRowEnds));
    CHECK_EQ(2, s_changes);
    CHECK_EQ(0, sounds(game::kSoundMove));
}

TEST(menu, the_cursor_skips_rows_that_are_disabled_or_hidden)
{
    open();
    down(4);
    CHECK_EQ(kRowToggle, cursor());
    press(0, 0, 0, 0, true, false); // A flips a toggle Off -> On
    CHECK_EQ(1, value(kRowToggle));
    right(); // Right on already-On toggle hits directional wall-tap (no wrap)
    CHECK_EQ(1, value(kRowToggle));
    left(); // Left flips toggle On -> Off
    CHECK_EQ(0, value(kRowToggle));
    down();
    CHECK_EQ(kRowFunc, cursor());
    host::log::clear();
    press(0, 0, 0, 0, true, false);
    CHECK_EQ(1, s_funcCalls);
    CHECK_EQ(kRowFunc, ui::activeRow());
    CHECK_EQ(1, sounds(game::kSoundConfirm));

    // The gated row is closed, the next is hidden and the one after is not
    // built yet: down skips all three disabled/hidden rows.
    down();
    CHECK_EQ(kRowSub, cursor());
    CHECK_EQ(1, value(kRowNa));
    press(1, 0, 0, 0, false, false);
    CHECK_EQ(kRowFunc, cursor());

    // The gate opens: the row can be reached. It closes under the cursor:
    // the cursor leaves it at the next step.
    s_gate = true;
    down();
    CHECK_EQ(kRowGated, cursor());
    s_gate = false;
    press(0, 0, 0, 1, false, false);
    CHECK_EQ(0, value(kRowGated));
    CHECK(cursor() != kRowGated);

    // Up at the top and down at the bottom stay.
    ui::menuReset(kSmall, s_state);
    press(1, 0, 0, 0, false, false);
    CHECK_EQ(0, cursor());
    down(30);
    CHECK_EQ(kRowSub, cursor());
}

TEST(menu, pages_open_and_close_and_the_depth_is_bounded)
{
    open();
    down(30);
    press(0, 0, 0, 0, true, false);
    CHECK_EQ(1, ui::currentPage(s_state));
    CHECK_EQ(1, s_state.depth);
    CHECK_EQ(1, sounds(game::kSoundConfirm));

    // The window follows the cursor: it stays kScrollMargin rows from the
    // window's edges except at the page's ends.
    for (int i = 0; i < 14; i++)
    {
        int cur = cursor();
        int top = s_state.scroll[1];
        CHECK(cur >= top && cur < top + ui::style::kLabVisibleRows);
        CHECK(top + ui::style::kLabVisibleRows <= kLongPage.count);
        if (cur >= ui::style::kScrollMargin && cur < kLongPage.count - ui::style::kScrollMargin)
        {
            CHECK(cur - top >= ui::style::kScrollMargin
                  && cur - top <= ui::style::kLabVisibleRows - 1 - ui::style::kScrollMargin);
        }
        down();
    }
    CHECK_EQ(14, cursor());
    CHECK_EQ(kLongPage.count - ui::style::kLabVisibleRows, s_state.scroll[1]);

    // The page opens itself again and again: never deeper than the state
    // has room for.
    for (int i = 0; i < 10; i++)
    {
        down(30);
        press(0, 0, 0, 0, true, false);
        CHECK(s_state.depth < ui::kMaxDepth);
    }
    CHECK_EQ(ui::kMaxDepth - 1, s_state.depth);

    // B goes back a page at a time; the page left starts at its top next
    // time; on the top page B is the caller's to handle.
    host::log::clear();
    int steps = 0;
    while (s_state.depth > 0 && steps < 20)
    {
        CHECK(press(0, 0, 0, 0, false, true));
        steps++;
    }
    CHECK_EQ(ui::kMaxDepth - 1, steps);
    // Internal subpage returns use stock Brawl navigation tick (kSoundMove), not heavy exit SFX.
    CHECK_EQ(steps, sounds(game::kSoundMove));
    CHECK_EQ(0, sounds(game::kSoundBack));
    CHECK_EQ(0, s_state.cursor[1]);
    CHECK_EQ(kRowSub, cursor());
    CHECK(!press(0, 0, 0, 0, false, true));

    // Quiet (the lab replays frames on its own): no sound is asked for.
    ui::g_menuQuiet = true;
    host::log::clear();
    press(1, 0, 0, 0, false, false);
    CHECK_EQ(0, host::log::count("ui: sound"));
    ui::g_menuQuiet = false;
}

TEST(lab_menu, seven_top_level_categories_and_subpage_placement)
{
    bootLab();
    const ui::MenuDef& menu = ui::labMenu();
    CHECK_EQ(ui::pages::kCategoryCount, static_cast<int>(menu.categoryCount));
    static const u8 kExpectedCats[ui::pages::kCategoryCount] = {
        ui::pages::P_GENERAL, ui::pages::P_CPU, ui::pages::P_RECORDING,
        ui::pages::P_DISPLAY, ui::pages::P_OSD_MENU, ui::pages::P_STAGE_CAST,
        ui::pages::P_CONTROLS
    };
    for (int c = 0; c < ui::pages::kCategoryCount; c++)
    {
        CHECK_EQ(static_cast<int>(kExpectedCats[c]), static_cast<int>(menu.categoryPages[c]));
    }
    CHECK_EQ(3, static_cast<int>(menu.utilityCount));

    const ui::Page& lab = ui::pages::kGeneral;
    for (int i = 0; i < lab.count; i++)
    {
        CHECK(!(lab.options[i].kind == ui::kKindMenu && lab.options[i].max == ui::pages::P_OSD_MENU));
        CHECK(!(lab.options[i].name != NULL && strcmp(lab.options[i].name, "OSD Menu") == 0));
    }
    REQUIRE(lab.count == 15);
    CHECK(strcmp(lab.options[0].name, "P1 Damage") == 0);
    CHECK(strcmp(lab.options[2].name, "Savestates") == 0);
    CHECK_EQ(static_cast<int>(ui::kKindMenu), static_cast<int>(lab.options[2].kind));
    CHECK_EQ(static_cast<int>(ui::pages::P_SAVESTATES), static_cast<int>(lab.options[2].max));
    CHECK(strcmp(lab.options[4].name, "Frame Advance") == 0);
    const ui::Page& ssPage = ui::pages::kSavestates;
    REQUIRE(ssPage.count == 7);
    CHECK(strcmp(ssPage.options[0].name, "Savestate Slot") == 0);
    CHECK(strcmp(ssPage.options[1].name, "Save State") == 0);
    CHECK(strcmp(ssPage.options[2].name, "Load State") == 0);
    CHECK(strcmp(ssPage.options[3].name, "Save Slot to SD") == 0);
    CHECK(strcmp(ssPage.options[4].name, "Load Slot from SD") == 0);
    CHECK(strcmp(ssPage.options[5].name, "Savestate RNG") == 0);
    CHECK_EQ(static_cast<u16>(offsetof(main::Settings, recording.savestateRng)), ssPage.options[5].offset);
    CHECK(strcmp(ssPage.options[6].name, "Random % on State Load") == 0);
    CHECK_EQ(static_cast<u16>(offsetof(main::Settings, recording.randomPercent[0])), ssPage.options[6].offset);
    CHECK(strcmp(lab.options[6].name, "Move Staling") == 0);
    CHECK(strcmp(lab.options[7].name, "Camera") == 0);
    CHECK((lab.options[7].flags & ui::kFlagTabsOnly) == 0);
    CHECK(strcmp(lab.options[8].name, "Respawn Auto-Drop") == 0);
    CHECK((lab.options[8].flags & ui::kFlagTabsOnly) == 0);
    CHECK(strcmp(lab.options[9].name, "Share Setup Code") == 0);
    CHECK(strcmp(lab.options[10].name, "Warm-Up Playlist") == 0);
    CHECK(strcmp(lab.options[11].name, "Tech Guide") == 0);
    CHECK((lab.options[9].flags & ui::kFlagHideWhenDisabled) != 0);
    CHECK((lab.options[10].flags & ui::kFlagHideWhenDisabled) != 0);
    CHECK((lab.options[11].flags & ui::kFlagHideWhenDisabled) != 0);
    CHECK((lab.options[12].flags & ui::kFlagTabsOnly) != 0);
    CHECK((lab.options[13].flags & ui::kFlagTabsOnly) != 0);
    CHECK((lab.options[14].flags & ui::kFlagTabsOnly) != 0);

    const ui::Page& ctrls = ui::pages::kControls;
    CHECK(strcmp(ctrls.options[0].name, "Frame Advance Button") == 0);
    CHECK(strcmp(ctrls.options[1].name, "Frame Rewind Button") == 0);
    CHECK(strcmp(ctrls.options[3].name, "D-Pad Down") == 0);
    CHECK_EQ(static_cast<int>(main::kDownPlaceCpu), static_cast<int>(ctrls.options[3].def));
    CHECK(strcmp(ctrls.options[6].name, "Menu Style") == 0);
    CHECK(strcmp(ctrls.options[7].name, "Menu Accent") == 0);
    CHECK(strcmp(ctrls.options[8].name, "Drill Success Sound") == 0);
    CHECK_EQ(static_cast<int>(game::kDrillSfxSuccessConfirm), static_cast<int>(ctrls.options[8].def));
    CHECK(strcmp(ctrls.options[9].name, "Drill Miss Sound") == 0);
    CHECK_EQ(static_cast<int>(game::kDrillSfxMissBeep), static_cast<int>(ctrls.options[9].def));
    CHECK(strcmp(ctrls.options[10].name, "Skip Ready... Go!") == 0);
    CHECK_EQ(0, static_cast<int>(ctrls.options[10].def));
    CHECK(strcmp(ctrls.options[11].name, "Replay Takeover") == 0);
    CHECK_EQ(1, static_cast<int>(ctrls.options[11].def));
    CHECK(strcmp(ctrls.options[12].name, "Takeover Controls") == 0);
    CHECK_EQ(0, static_cast<int>(ctrls.options[12].def));
    CHECK(strcmp(ctrls.options[13].name, "Hide Short Replays") == 0);
    CHECK_EQ(1, static_cast<int>(ctrls.options[13].def));
    CHECK(strcmp(ctrls.options[14].name, "Snapback Filter") == 0);
    CHECK_EQ(0, static_cast<int>(ctrls.options[14].def));
    CHECK(strcmp(ctrls.options[15].name, "Offline VS Displays") == 0);
    CHECK_EQ(0, static_cast<int>(ctrls.options[15].def));
    CHECK(strcmp(ctrls.options[16].name, "Allow P+ Code Menu") == 0);
    CHECK_EQ(0, static_cast<int>(ctrls.options[16].def));
    CHECK_EQ(18, static_cast<int>(ctrls.count));
    CHECK(strcmp(ctrls.options[17].name, "Reset Data") == 0);
    CHECK_EQ(ui::pages::P_RESET_DATA, ctrls.options[17].max);
    const ui::Page& resetData = ui::pages::kResetData;
    CHECK_EQ(3, static_cast<int>(resetData.count));
    CHECK(strcmp(resetData.options[0].name, "Reset Settings") == 0);
    CHECK(strcmp(resetData.options[1].name, "Reset Personal Bests") == 0);
    CHECK(strcmp(resetData.options[2].name, "Reset All P+TMM Data") == 0);

    const ui::Page& disp = ui::pages::kDisplayOptions;
    REQUIRE(disp.count == 15);
    CHECK(strcmp(disp.options[0].name, "Hitboxes") == 0);
    CHECK(strcmp(disp.options[1].name, "Hitbox Colors") == 0);
    CHECK((disp.options[1].flags & ui::kFlagHideWhenDisabled) != 0);
    CHECK(strcmp(disp.options[2].name, "DI Display") == 0);
    CHECK(strcmp(disp.options[3].name, "Overlays & Cues") == 0);
    CHECK_EQ(ui::pages::P_HUD_OVERLAYS, disp.options[3].max);
    CHECK(strcmp(disp.options[4].name, "Combo Counter") == 0);
    CHECK_EQ(ui::kKindChoice, static_cast<int>(disp.options[4].kind));
    CHECK_EQ(static_cast<int>(main::kComboCounterModeCount - 1), disp.options[4].max);
    CHECK_EQ(0, static_cast<int>(disp.options[4].def));
    CHECK(strcmp(disp.options[5].name, "Input Viewer") == 0);
    CHECK(strcmp(disp.options[6].name, "Input History") == 0);
    CHECK_EQ(0, static_cast<int>(disp.options[6].def));
    CHECK(strcmp(disp.options[7].name, "Background") == 0);
    CHECK((disp.options[7].flags & ui::kFlagHideWhenDisabled) != 0);
    CHECK_EQ(ui::kKindToggle, static_cast<int>(disp.options[7].kind));
    CHECK_EQ(1, static_cast<int>(disp.options[7].def));
    CHECK(strcmp(disp.options[8].name, "Remapped Buttons") == 0);
    CHECK((disp.options[8].flags & ui::kFlagHideWhenDisabled) != 0);
    CHECK_EQ(0, static_cast<int>(disp.options[8].def));
    CHECK(strcmp(disp.options[9].name, "Button Labels") == 0);
    CHECK((disp.options[9].flags & ui::kFlagHideWhenDisabled) != 0);
    CHECK_EQ(ui::kKindToggle, static_cast<int>(disp.options[9].kind));
    CHECK_EQ(1, static_cast<int>(disp.options[9].def));
    CHECK(strcmp(disp.options[10].name, "Frame Meter") == 0);
    CHECK(strcmp(disp.options[11].name, "Move Frame Data") == 0);
    CHECK((disp.options[11].flags & ui::kFlagHideWhenDisabled) != 0);
    CHECK(strcmp(disp.options[12].name, "Match HUD") == 0);
    CHECK(strcmp(disp.options[13].name, "Colorblind Mode") == 0);
    CHECK(strcmp(disp.options[14].name, "Debug & Collision") == 0);
    CHECK_EQ(ui::pages::P_DEBUG, disp.options[14].max);

    const ui::Page& ovl = ui::pages::kHudOverlays;
    REQUIRE(ovl.count == 10);
    CHECK(strcmp(ovl.options[0].name, "Player Color Overlays") == 0);
    CHECK(strcmp(ovl.options[1].name, "CPU Color Overlays") == 0);
    CHECK(strcmp(ovl.options[2].name, "Input Timing Bar") == 0);
    CHECK(strcmp(ovl.options[3].name, "Movement FX") == 0);
    CHECK(strcmp(ovl.options[5].name, "Overhead Indicators") == 0);
    CHECK(strcmp(ovl.options[6].name, "Ledgedash HUD") == 0);
    CHECK(strcmp(ovl.options[8].name, "Fighter-Specific Tech") == 0);
    CHECK(strcmp(ovl.options[9].name, "Threat Range") == 0);

    const ui::Page& bars = ui::pages::kComboMeters;
    REQUIRE(bars.count == 5);
    CHECK(strcmp(bars.options[0].name, "Stun & Hitlag") == 0);
    CHECK(strcmp(bars.options[4].name, "Frame Numbers") == 0);

    const ui::Page& dbg = ui::pages::kDebug;
    REQUIRE(dbg.count == 15);
    CHECK(strcmp(dbg.options[0].name, "Launch-Angle Arrows") == 0);
    CHECK(strcmp(dbg.options[1].name, "Hitbox Heatmap") == 0);
    CHECK(strcmp(dbg.options[3].name, "Grab / Tether Boxes") == 0);
    CHECK(strcmp(dbg.options[4].name, "Ledge-Grab Box") == 0);
    CHECK(strcmp(dbg.options[5].name, "Stage Collision") == 0);
    CHECK(strcmp(dbg.options[6].name, "Fighter Models") == 0);
    CHECK(strcmp(dbg.options[7].name, "Stage Model") == 0);
    CHECK(strcmp(dbg.options[8].name, "Effects") == 0);
    CHECK(strcmp(dbg.options[9].name, "Move Script (PSA)") == 0);
    CHECK(strcmp(dbg.options[10].name, "P1 Info Display") == 0);
    CHECK_EQ(ui::pages::P_P1_INFO, dbg.options[10].max);
    CHECK(strcmp(dbg.options[11].name, "CPU Info Display") == 0);
    CHECK_EQ(ui::pages::P_CPU_INFO, dbg.options[11].max);
    CHECK(strcmp(dbg.options[12].name, "Move & Kill % Lab") == 0);
    CHECK(strcmp(dbg.options[13].name, "Attack Stat Editor") == 0);
    CHECK(strcmp(dbg.options[14].name, "Debug Overlay") == 0);

    const ui::Page& cpuP = ui::pages::kCpuOptions;
    REQUIRE(cpuP.count == 25);
    CHECK(strcmp(cpuP.options[2].name, "Random % on State Load") == 0);
    CHECK_EQ(static_cast<u16>(offsetof(main::Settings, recording.randomPercent[1])), cpuP.options[2].offset);
    CHECK(strcmp(cpuP.options[3].name, "CPU Behavior") == 0);
    CHECK(strcmp(cpuP.options[4].name, "DI") == 0);
    CHECK_EQ(ui::pages::P_CPU_COUNTERS, cpuP.options[10].max);
    CHECK_EQ(ui::pages::P_TECH, cpuP.options[11].max);
    CHECK(strcmp(cpuP.options[17].name, "Mash Out") == 0);
    CHECK(strcmp(cpuP.options[18].name, "Grab Release") == 0);
    CHECK(strcmp(cpuP.options[19].name, "Proximity Trigger") == 0);
    CHECK(strcmp(cpuP.options[21].name, "Move CPU") == 0);
    CHECK(strcmp(cpuP.options[22].name, "Freeze CPU") == 0);
    CHECK(strcmp(cpuP.options[23].name, "CPU AI") == 0);
    CHECK(strcmp(cpuP.options[24].name, "Human Controls CPU") == 0);

    const ui::Page& osdP = ui::pages::kOsdMenu;
    REQUIRE(osdP.count == 12);
    CHECK(strcmp(osdP.options[0].name, "OSD Preset") == 0);
    CHECK(strcmp(osdP.options[1].name, "Save to Custom") == 0);
    CHECK(strcmp(osdP.options[2].name, "Individual OSDs") == 0);
    CHECK_EQ(ui::pages::P_OSD_INDIVIDUAL, osdP.options[2].max);
    CHECK(strcmp(osdP.options[3].name, "Timing OSDs") == 0);
    CHECK(strcmp(osdP.options[4].name, "Show CPU OSDs") == 0);
    CHECK(strcmp(osdP.options[5].name, "Drill Auto OSDs") == 0);
    CHECK(strcmp(osdP.options[6].name, "OSD Stacking") == 0);
    CHECK(strcmp(osdP.options[8].name, "OSD Style") == 0);
    CHECK(strcmp(osdP.options[10].name, "Fade Over Fighters") == 0);
    CHECK(strcmp(osdP.options[11].name, "Fade Aids on Streak") == 0);

    const ui::Page& osdInd = ui::pages::kOsdIndividual;
    REQUIRE(osdInd.count == 21);
    CHECK(strcmp(osdInd.options[2].name, "Fastfall") == 0);
    CHECK(strcmp(osdInd.options[3].name, "Ledgedash") == 0);
    CHECK(strcmp(osdInd.options[4].name, "Fighter Tech") == 0);
    CHECK(strcmp(osdInd.options[6].name, "Shield Advantage") == 0);
    CHECK(strcmp(osdInd.options[14].name, "Mash Out") == 0);
    CHECK(strcmp(osdInd.options[16].name, "RAR") == 0);
    CHECK(strcmp(osdInd.options[17].name, "B-Reverse & Wavebounce") == 0);
    CHECK(strcmp(osdInd.options[20].name, "Glide Toss & Items") == 0);

    const ui::Page& scen = ui::pages::kScenarios;
    REQUIRE(scen.count == 58);
    CHECK(strcmp(scen.options[3].name, "Random Spacing") == 0);
    CHECK(strcmp(scen.options[44].name, "Reset Scenario Settings") == 0);
    CHECK(strcmp(scen.options[45].name, "Attack Mode") == 0);
    CHECK(strcmp(scen.options[48].name, "Ledge Side") == 0);
    CHECK(strcmp(scen.options[54].name, "Randomize Position") == 0);
    CHECK(strcmp(scen.options[55].name, "Randomize Damage") == 0);
    CHECK(strcmp(scen.options[56].name, "Reset Drill Settings") == 0);
    CHECK(strcmp(scen.options[57].name, "Exit Drill") == 0);

    const ui::Page& sc = ui::pages::kStageCast;
    REQUIRE(sc.count == 48);
    CHECK(strcmp(sc.options[0].name, "Fighter Swap") == 0);
    CHECK_EQ(ui::pages::P_FIGHTER_SWAP, sc.options[0].max);
    CHECK(strcmp(sc.options[1].name, "Hazards") == 0);
    CHECK(strcmp(sc.options[5].name, "Items") == 0);
    CHECK_EQ(ui::pages::P_LAB_ITEMS, sc.options[5].max);
    CHECK(strcmp(sc.options[36].name, "Nana State") == 0);
    CHECK(strcmp(sc.options[46].name, "Kirby Copy Hat") == 0);
    CHECK(strcmp(sc.options[47].name, "Olimar") == 0);
    CHECK_EQ(ui::pages::P_OLIMAR, sc.options[47].max);

    const ui::Page& li = ui::pages::kLabItems;
    REQUIRE(li.count == 5);
    CHECK(strcmp(li.options[0].name, "Item") == 0);
    CHECK(strcmp(li.options[1].name, "Give Item") == 0);
    CHECK(strcmp(li.options[2].name, "Item Fuse") == 0);
    CHECK(strcmp(li.options[3].name, "Start Holding Item") == 0);
    CHECK(strcmp(li.options[4].name, "Clear Items") == 0);
    storage::detach();
}

namespace {
    // The extra module's hooks, doing nothing: with them registered the
    // rows that need the extra module are open.
    void nothing()
    {
    }
    bool yes()
    {
        return true;
    }
    bool no()
    {
        return false;
    }
    void noMatch(const game::MatchState&)
    {
    }
    void noFlag(bool)
    {
    }
    int noActIn(Fighter*, int*)
    {
        return -1;
    }
    bool noAdvantage(const game::Advantage&)
    {
        return false;
    }
    // The Character RNG page: a Peach is in the match.
    bool yesCall(int)
    {
        return true;
    }
    bool yesNoContextualCall(int call)
    {
        return call != main::kCharLabFloatDjcP1;
    }

    bool noRecovery(const cpu::Owner&, const cpu::View&, Fighter*, cpu::Frame&, u32)
    {
        return false;
    }
    void noSlot(int)
    {
    }
    int noAdaptiveBias(int, int, bool, float, bool)
    {
        return -1;
    }
    void noSettings(main::Settings&)
    {
    }
    bool noShieldHold(int, int, const cpu::View&, bool)
    {
        return false;
    }
    main::ExtraHooks makeNoHooks()
    {
        main::ExtraHooks h;
        main::initExtraHooks(h);
        h.alterRow = yes;
        h.alterEdited = nothing;
        h.diDraw = noMatch;
        h.diReset = nothing;
        h.diHideDrawDi = noFlag;
        h.actIn = noActIn;
        h.frameData = nothing;
        h.advantageMeasured = noAdvantage;
        h.shieldHoldFullMove = noShieldHold;
        h.characterLab = yesCall;
        h.stageOptions = yesCall;
        h.pplusRecovery = noRecovery;
        h.pplusRecoveryReset = noSlot;
        h.comboDraw = noMatch;
        h.comboReset = nothing;
        h.heatmapDraw = noMatch;
        h.heatmapReset = nothing;
        h.adaptiveBias = noAdaptiveBias;
        h.adaptiveReset = nothing;
        h.scenarioCall = noSlot;
        h.scenarioCpuStep = noRecovery;
        h.scenarioSavedView = noSettings;
        h.grabVizDraw = noMatch;
        h.fighterSwapRow = yes;
        h.fighterSwapChanged = nothing;
        h.fighterSwapApply = nothing;
        h.fighterSwapBusy = no;
        h.optionDesc = extra::optionDesc;
        return h;
    }
    const main::ExtraHooks kNoHooks = makeNoHooks();
}

// Random presses on the real lab menu, every row's own code running, with
// every row that depends on the match open: 2,000 presses starting on each
// page a row leads to. The state stays inside its bounds and every value
// in its range.
TEST(lab_menu, random_presses_never_leave_the_tables)
{
    bootLab();
    const ui::MenuDef& menu = ui::labMenu();
    host::fakes::recording().positions = true;
    host::fakes::recording().rows = true;
    main::setExtraHooks(&kNoHooks);

    // The way to every page: seeded from all 7 top-level categories.
    int parent[ui::kMaxPages];
    for (int p = 0; p < ui::kMaxPages; p++)
    {
        parent[p] = -1;
    }
    int queue[ui::kMaxPages];
    int head = 0, tail = 0;
    for (int c = 0; c < menu.categoryCount; c++)
    {
        int pg = menu.categoryPages[c];
        queue[tail++] = pg;
        parent[pg] = pg;
    }
    while (head < tail)
    {
        int from = queue[head++];
        const ui::Page& page = *menu.pages[from];
        for (int i = 0; i < page.count; i++)
        {
            const ui::Option& o = page.options[i];
            if (o.kind == ui::kKindMenu && (o.flags & ui::kFlagUnavailable) == 0 && o.max >= 0 && o.max < menu.pageCount
                && parent[o.max] < 0)
            {
                parent[o.max] = from;
                queue[tail++] = o.max;
            }
        }
    }

    u32 seed = 12345;
    int visited = 0;
    char missed[200] = "";
    for (int target = 0; target < menu.pageCount && !host::test::failing(); target++)
    {
        ui::MenuState state;
        ui::menuReset(menu, state);
        u8 path[ui::kMaxDepth];
        int length = 0;
        bool reached = parent[target] >= 0;
        for (int p = target; reached; p = parent[p])
        {
            reached = length < ui::kMaxDepth;
            if (reached)
            {
                path[length++] = static_cast<u8>(p);
            }
            if (parent[p] == p)
            {
                break;
            }
        }
        for (int i = 0; i < length / 2; i++)
        {
            u8 swap = path[i];
            path[i] = path[length - 1 - i];
            path[length - 1 - i] = swap;
        }
        if (!reached || !ui::menuJump(menu, state, path, length))
        {
            // No row leads there (a page not built yet), or its row is closed.
            if (strlen(missed) + strlen(menu.pages[target]->title) + 3 < sizeof(missed))
            {
                strcat(missed, missed[0] != '\0' ? ", " : "");
                strcat(missed, menu.pages[target]->title);
            }
            continue;
        }
        CHECK_EQ(target, ui::currentPage(state));
        visited++;
        for (int step = 0; step < 2000 && !host::test::failing(); step++)
        {
            seed = seed * 1664525u + 1013904223u;
            u32 pick = (seed >> 8) % 22;
            ui::MenuInput in = {0, 0, 0, 0, false, false, false, false};
            in.up = pick < 4 ? 1 : 0;
            in.down = pick >= 4 && pick < 10 ? 1 : 0;
            in.left = pick == 10 || pick == 11 ? 1 : 0;
            in.right = pick >= 12 && pick < 15 ? 1 : 0;
            in.a = pick >= 15 && pick < 19;
            in.b = pick == 19;
            in.prevCat = pick == 20;
            in.nextCat = pick == 21;
            ui::menuStep(menu, state, in);
            host::log::clear();
            REQUIRE(state.depth < ui::kMaxDepth);
            int id = ui::currentPage(state);
            REQUIRE(id >= 0 && id < menu.pageCount);
            const ui::Page& page = *menu.pages[id];
            REQUIRE(page.count == 0 || state.cursor[id] < page.count);
            REQUIRE(state.scroll[id] <= state.cursor[id]);
            const ui::Option* o = ui::currentOption(menu, state);
            if (o != NULL && stored(*o))
            {
                int v = ui::optionValue(menu, *o);
                if (v < low(*o) || v > high(*o))
                {
                    host::test::fail(__FILE__, __LINE__, "from page \"%s\", step %d: page \"%s\" row \"%s\" holds %d, outside "
                                                         "%d..%d",
                                     menu.pages[target]->title, step, page.title, nameOf(*o), v, low(*o), high(*o));
                }
            }
        }
    }
    // Whatever was pressed, clamping finds nothing to change.
    Settings after = main::settings();
    ui::clampSettings();
    CHECK(memcmp(&after, &main::settings(), sizeof(Settings)) == 0);
    main::setExtraHooks(NULL);
    CHECK(visited >= 20);
    NOTE("%d of %d pages%s%s", visited, menu.pageCount, missed[0] != '\0' ? "; no open row leads to: " : "", missed);
    storage::detach();
}

TEST(menu, bit_flag_toggles_default_and_preserve_sibling_bits)
{
    // Standalone bit-flag rows with mixed defaults leave unmapped bits alone.
    static u8 bitBuf[2];
    struct BitVals {
        static u8* ptr() { return bitBuf; }
    };
    static const ui::Option kBitRows[] = {
        {ui::kKindToggle, ui::kFlagBit, 0, 0x01, 1, 1, 0, "B0", NULL, NULL, NULL, NULL},
        {ui::kKindToggle, ui::kFlagBit, 0, 0x02, 1, 0, 0, "B1", NULL, NULL, NULL, NULL},
        {ui::kKindToggle, ui::kFlagBit, 0, 0x08, 1, 1, 0, "B3", NULL, NULL, NULL, NULL},
    };
    static const ui::Page kBitPage = {"Bits", kBitRows, 3, {0, 0, 0}};
    static const ui::Page* const kBitPages[] = {&kBitPage};
    static const ui::MenuDef kBitMenu = {kBitPages, 1, BitVals::ptr};

    bitBuf[0] = 0x00;
    bitBuf[1] = 0x5A;
    ui::defaultAll(kBitMenu);
    CHECK_EQ(0x09, static_cast<int>(bitBuf[0]));
    CHECK_EQ(0x5A, static_cast<int>(bitBuf[1]));
    CHECK_EQ(1, ui::optionValue(kBitMenu, kBitRows[0]));
    CHECK_EQ(0, ui::optionValue(kBitMenu, kBitRows[1]));
    CHECK_EQ(1, ui::optionValue(kBitMenu, kBitRows[2]));

    bitBuf[0] = 0xFF;
    ui::defaultAll(kBitMenu);
    CHECK_EQ(0xFD, static_cast<int>(bitBuf[0])); // B1 cleared, B0/B3 set, unmapped bits preserved

    // Fighter Bars live inside Display > Overlays & Bars > Fighter Bars (P_COMBO_METERS rows 0..3).
    bootLab();
    const ui::MenuDef& menu = ui::labMenu();
    const ui::Page& bars = ui::pages::kComboMeters;
    REQUIRE(bars.count == 5);
    CHECK_EQ(static_cast<int>(main::kComboResetBoth), static_cast<int>(main::settings().comboTrainer.resetTarget));
    CHECK_EQ(static_cast<int>(main::kComboDmgCpu), static_cast<int>(main::settings().comboTrainer.fixedDamageMode));
    CHECK_EQ(0, static_cast<int>(main::settings().comboTrainer.enabledMeters));

    // Verify defaultAll clears the 4 unified meter bits and every bit reads back normalized as 0.
    main::settings().comboTrainer.enabledMeters =
        static_cast<u8>(main::kMeterHitstun | main::kMeterIasa | main::kMeterIntang | main::kMeterDi);
    ui::defaultAll(menu);
    CHECK_EQ(0, static_cast<int>(main::settings().comboTrainer.enabledMeters));
    for (int i = 0; i < 4; i++)
    {
        CHECK((bars.options[i].flags & ui::kFlagBit) != 0);
        CHECK_EQ(0, ui::optionValue(menu, bars.options[i]));
    }

    // Toggling any single bit leaves the other 3 bits intact, and clampAll preserves partial masks.
    static const u8 kExpectedBits[4] = {
        main::kMeterHitstun, main::kMeterIasa, main::kMeterIntang, main::kMeterDi
    };
    const u8 allUnified = static_cast<u8>(main::kMeterHitstun | main::kMeterIasa | main::kMeterIntang | main::kMeterDi);
    main::settings().comboTrainer.enabledMeters = allUnified;
    for (int i = 0; i < 4; i++)
    {
        const ui::Option& o = bars.options[i];
        CHECK_EQ(static_cast<int>(kExpectedBits[i]), static_cast<int>(o.min));
        ui::setOptionValue(menu, o, 0);
        CHECK_EQ(0, ui::optionValue(menu, o));
        CHECK_EQ(static_cast<int>(allUnified & ~kExpectedBits[i]),
                 static_cast<int>(main::settings().comboTrainer.enabledMeters));
        ui::clampAll(menu);
        CHECK_EQ(static_cast<int>(allUnified & ~kExpectedBits[i]),
                 static_cast<int>(main::settings().comboTrainer.enabledMeters));
        for (int j = 0; j < 4; j++)
        {
            CHECK_EQ(j == i ? 0 : 1, ui::optionValue(menu, bars.options[j]));
        }
        ui::setOptionValue(menu, o, 1);
        CHECK_EQ(static_cast<int>(allUnified), static_cast<int>(main::settings().comboTrainer.enabledMeters));
    }
    // Row 4: Frame Numbers is a 3-choice StudyDisplayMode (Off / Frame Adv / Always), default Off.
    const ui::Option& numOpt = bars.options[4];
    CHECK_EQ(static_cast<int>(ui::kKindChoice), static_cast<int>(numOpt.kind));
    CHECK_EQ(static_cast<int>(main::kStudyModeCount - 1), static_cast<int>(numOpt.max));
    CHECK_EQ(static_cast<int>(main::kStudyOff), ui::optionValue(menu, numOpt));
    ui::setOptionValue(menu, numOpt, main::kStudyFrameAdv);
    CHECK_EQ(static_cast<int>(main::kStudyFrameAdv), static_cast<int>(main::settings().comboTrainer.meterNumbers));
    ui::setOptionValue(menu, numOpt, main::kStudyOff);

    // Fighter Bars are accessible from Display > Overlays & Bars > Fighter Bars even with Combo Trainer Off;
    // toggling Stun & Hitlag syncs hitlag + hitstun + shieldstun bits atomically.
    main::settings().comboTrainer.enabled = 0;
    main::settings().comboTrainer.enabledMeters = main::kMeterAll;
    main::setExtraHooks(&kNoHooks);
    ui::MenuState st;
    ui::menuReset(menu, st);
    const u8 dispMeterPath[] = {ui::pages::P_DISPLAY, ui::pages::P_HUD_OVERLAYS, ui::pages::P_COMBO_METERS};
    REQUIRE(ui::menuJump(menu, st, dispMeterPath, 3));
    CHECK_EQ(ui::pages::P_COMBO_METERS, ui::currentPage(st));
    st.cursor[ui::pages::P_COMBO_METERS] = 0; // Stun & Hitlag

    ui::MenuInput pressA = {0, 0, 0, 0, true, false};
    ui::MenuInput pressDown = {0, 1, 0, 0, false, false};
    ui::MenuInput pressRight = {0, 0, 0, 1, false, false};
    const u8 stunGroup = static_cast<u8>(main::kMeterHitlag | main::kMeterHitstun | main::kMeterShieldstun);
    ui::menuStep(menu, st, pressA); // Stun & Hitlag Off -> clears hitlag + hitstun + shieldstun
    CHECK_EQ(static_cast<int>(main::kMeterAll & ~stunGroup),
             static_cast<int>(main::settings().comboTrainer.enabledMeters));
    ui::menuStep(menu, st, pressDown);
    ui::menuStep(menu, st, pressDown);
    ui::menuStep(menu, st, pressDown); // DI Stick Ring (row 3)
    ui::MenuInput pressLeft = {0, 0, 1, 0, false, false};
    ui::menuStep(menu, st, pressLeft); // DI Ring Off (Left = Off)
    CHECK_EQ(static_cast<int>(main::kMeterAll & ~(stunGroup | main::kMeterDi)),
             static_cast<int>(main::settings().comboTrainer.enabledMeters));
    ui::menuStep(menu, st, pressRight); // DI Ring back On (Right = On)
    CHECK_EQ(static_cast<int>(main::kMeterAll & ~stunGroup),
             static_cast<int>(main::settings().comboTrainer.enabledMeters));
    main::setExtraHooks(NULL);
    storage::detach();
}

// ---- kFlagHideWhenDisabled compaction, Category Rail & Top Tabs ergonomics -

namespace {
    bool s_rowOn[16];
    u8 s_compactVals[16];
    u8* compactVals()
    {
        return s_compactVals;
    }
    bool row1On() { return s_rowOn[1]; }
    bool row2On() { return s_rowOn[2]; }
    bool row3On() { return s_rowOn[3]; }
    bool row4On() { return s_rowOn[4]; }
    bool row5On() { return s_rowOn[5]; }
    bool row6On() { return s_rowOn[6]; }
    bool row7On() { return s_rowOn[7]; }
    bool row8On() { return s_rowOn[8]; }
    bool row9On() { return s_rowOn[9]; }
    bool row10On() { return s_rowOn[10]; }
    bool row11On() { return s_rowOn[11]; }
    bool row12On() { return s_rowOn[12]; }
    bool row13On() { return s_rowOn[13]; }
    bool row14On() { return s_rowOn[14]; }
    bool row15On() { return s_rowOn[15]; }

#define COMPACT_ROW(i, name, fn) \
    {ui::kKindToggle, ui::kFlagHideWhenDisabled, i, 0, 1, 0, 0, name, NULL, NULL, NULL, fn}
    const ui::Option kCompactRows[16] = {
        {ui::kKindToggle, 0, 0, 0, 1, 0, 0, "Always0", NULL, NULL, NULL, NULL},
        COMPACT_ROW(1, "Dyn1", row1On),   COMPACT_ROW(2, "Dyn2", row2On),   COMPACT_ROW(3, "Dyn3", row3On),
        COMPACT_ROW(4, "Dyn4", row4On),   COMPACT_ROW(5, "Dyn5", row5On),   COMPACT_ROW(6, "Dyn6", row6On),
        COMPACT_ROW(7, "Dyn7", row7On),   COMPACT_ROW(8, "Dyn8", row8On),   COMPACT_ROW(9, "Dyn9", row9On),
        COMPACT_ROW(10, "Dyn10", row10On), COMPACT_ROW(11, "Dyn11", row11On), COMPACT_ROW(12, "Dyn12", row12On),
        COMPACT_ROW(13, "Dyn13", row13On), COMPACT_ROW(14, "Dyn14", row14On), COMPACT_ROW(15, "Dyn15", row15On),
    };
#undef COMPACT_ROW
    const ui::Page kCompactPage = {"Compact", kCompactRows, 16, {0, 0, 0}};
    const ui::Page* const kCompactPages[] = {&kCompactPage};
    const ui::MenuDef kCompactMenu = {kCompactPages, 1, compactVals};

    // Mock Smashville Peach vs Fox hooks for Stage & Cast compaction check.
    bool smashvilleStage(int call)
    {
        return call == main::kStagePage || call == main::kStagePlatformsRow;
    }
    bool peachOnlyRng(int call)
    {
        return call == main::kCharLabAny || call == main::kCharLabPeach;
    }
    main::ExtraHooks makeSmashvillePeachHooks()
    {
        main::ExtraHooks h = makeNoHooks();
        h.characterLab = peachOnlyRng;
        h.stageOptions = smashvilleStage;
        return h;
    }
    const main::ExtraHooks kSmashvillePeachHooks = makeSmashvillePeachHooks();
}

TEST(menu, hide_when_disabled_compacts_rows_clamps_scroll_and_snaps_cursor)
{
    memset(s_rowOn, 0, sizeof(s_rowOn));
    memset(s_compactVals, 0, sizeof(s_compactVals));
    s_rowOn[5] = true;
    s_rowOn[14] = true;

    ui::MenuState st;
    ui::menuReset(kCompactMenu, st);
    CHECK(!ui::g_showInactiveRows);
    CHECK_EQ(0, static_cast<int>(st.cursor[0]));
    CHECK_EQ(0, static_cast<int>(st.scroll[0]));

    // Only rows 0, 5, and 14 are visible (3 rows <= 11): scroll stays 0 even at raw index 14!
    ui::MenuInput down = {0, 1, 0, 0, false, false, false, false};
    ui::MenuInput noop = {0, 0, 0, 0, false, false, false, false};
    ui::menuStep(kCompactMenu, st, down);
    CHECK_EQ(5, static_cast<int>(st.cursor[0]));
    CHECK_EQ(0, static_cast<int>(st.scroll[0]));
    ui::menuStep(kCompactMenu, st, down);
    CHECK_EQ(14, static_cast<int>(st.cursor[0]));
    CHECK_EQ(0, static_cast<int>(st.scroll[0]));

    // Disable row 14 while highlighted: cursor snaps cleanly to nearest selectable (row 5).
    s_rowOn[14] = false;
    ui::menuStep(kCompactMenu, st, noop);
    CHECK_EQ(5, static_cast<int>(st.cursor[0]));
    CHECK_EQ(0, static_cast<int>(st.scroll[0]));

    // Show Inactive expands all 16 rows even while rows 1..15 remain disabled,
    // allowing full scrolling to inspect descriptions while refusing edits.
    ui::g_showInactiveRows = true;
    for (int i = 0; i < 16; i++)
    {
        ui::menuStep(kCompactMenu, st, down);
    }
    CHECK_EQ(15, static_cast<int>(st.cursor[0]));
    CHECK_EQ(16 - ui::style::kLabVisibleRows, static_cast<int>(st.scroll[0]));
    // Disabled revealed row 15 cannot be mutated by Right or A (A plays error sound).
    ui::MenuInput inRight = {0, 0, 0, 1, false, false, false, false};
    ui::MenuInput inA = {0, 0, 0, 0, true, false, false, false};
    ui::menuStep(kCompactMenu, st, inRight);
    CHECK_EQ(0, static_cast<int>(s_compactVals[15]));
    host::log::clear();
    ui::menuStep(kCompactMenu, st, inA);
    CHECK_EQ(0, static_cast<int>(s_compactVals[15]));
    CHECK_EQ(1, sounds(game::kSoundError));

    // defaultAll() resets g_showInactiveRows so Reset Settings never leaves inactive rows expanded.
    ui::defaultAll(kCompactMenu);
    CHECK(!ui::g_showInactiveRows);
    ui::menuStep(kCompactMenu, st, noop);
    CHECK_EQ(5, static_cast<int>(st.cursor[0]));
    CHECK_EQ(0, static_cast<int>(st.scroll[0]));
}

TEST(lab_menu, rail_and_tabs_navigation_and_stage_cast_compaction)
{
    bootLab();
    main::setExtraHooks(&kSmashvillePeachHooks);
    const ui::MenuDef& menu = ui::labMenu();
    ui::MenuState st;
    ui::menuReset(menu, st);

    // Default Sidebar (Rail) opens consistently on Left Rail at Category 0.
    CHECK_EQ(static_cast<int>(main::kMenuStyleRail), static_cast<int>(main::settings().controls.menuStyle));
    CHECK_EQ(ui::pages::P_GENERAL, ui::currentPage(st));
    CHECK(st.railFocus);
    CHECK_EQ(0, static_cast<int>(st.railCursor));
    CHECK_EQ(0, static_cast<int>(st.committedCategory));

    // B on rail at committedCategory returns false (closes menu) and keeps Left Rail ready for next open;
    // A enters category pane; Right is strictly blocked on Left Rail.
    ui::MenuInput inB = {0, 0, 0, 0, false, true, false, false};
    ui::MenuInput inA = {0, 0, 0, 0, true, false, false, false};
    ui::MenuInput inDown = {0, 1, 0, 0, false, false, false, false};
    ui::MenuInput inNext = {0, 0, 0, 0, false, false, false, true};
    ui::MenuInput inPrev = {0, 0, 0, 0, false, false, true, false};
    CHECK(!ui::menuStep(menu, st, inB));
    CHECK(st.railFocus);
    CHECK(ui::menuStep(menu, st, inA));
    CHECK(!st.railFocus);
    CHECK(ui::menuStep(menu, st, inB));
    CHECK(st.railFocus);
    CHECK_EQ(0, static_cast<int>(st.railCursor));

    // Scroll Sidebar down to Stage & Cast (index 5 of 7); Right stays blocked on rail, A commits and enters pane.
    ui::MenuInput inRightRail = {0, 0, 0, 1, false, false, false, false};
    for (int i = 0; i < 5; i++)
    {
        CHECK(ui::menuStep(menu, st, inDown));
    }
    CHECK_EQ(5, static_cast<int>(st.railCursor));
    CHECK_EQ(ui::pages::P_STAGE_CAST, ui::currentPage(st));
    CHECK_EQ(0, static_cast<int>(st.committedCategory));
    CHECK(ui::menuStep(menu, st, inRightRail));
    CHECK(st.railFocus);
    CHECK_EQ(0, static_cast<int>(st.committedCategory));
    CHECK(ui::menuStep(menu, st, inA));
    CHECK(!st.railFocus);
    CHECK_EQ(5, static_cast<int>(st.committedCategory));

    // Smashville Peach vs Fox with inactive rows compacted: exactly 6 active rows!
    // (0 Fighter Swap, 2 Platforms, 5 Items, 6 Peach Turnip, 7 Peach F-Smash, 8 Peach Float)
    const int kExpectedRows[6] = {0, 2, 5, 6, 7, 8};
    CHECK_EQ(0, static_cast<int>(st.cursor[ui::pages::P_STAGE_CAST]));
    for (int k = 1; k < 6; k++)
    {
        ui::menuStep(menu, st, inDown);
        CHECK_EQ(kExpectedRows[k], static_cast<int>(st.cursor[ui::pages::P_STAGE_CAST]));
    }
    ui::menuStep(menu, st, inDown);
    CHECK_EQ(8, static_cast<int>(st.cursor[ui::pages::P_STAGE_CAST])); // bottom of compacted list
    CHECK_EQ(0, static_cast<int>(st.scroll[ui::pages::P_STAGE_CAST]));

    // L / R category switching is strictly disabled in Sidebar mode (active in Top Tabs only).
    ui::menuStep(menu, st, inNext);
    CHECK_EQ(5, static_cast<int>(st.category));
    CHECK_EQ(ui::pages::P_STAGE_CAST, ui::currentPage(st));
    ui::menuStep(menu, st, inPrev);
    CHECK_EQ(5, static_cast<int>(st.category));
    CHECK_EQ(ui::pages::P_STAGE_CAST, ui::currentPage(st));

    // Live switch to Top Tabs: L / R wraps across all 7 categories and B at depth 0 returns false directly.
    main::settings().controls.menuStyle = main::kMenuStyleTabs;
    ui::menuStep(menu, st, inNext);
    CHECK_EQ(6, static_cast<int>(st.category));
    CHECK_EQ(ui::pages::P_CONTROLS, ui::currentPage(st));
    ui::menuStep(menu, st, inNext);
    CHECK_EQ(0, static_cast<int>(st.category));
    CHECK_EQ(ui::pages::P_GENERAL, ui::currentPage(st));
    ui::menuStep(menu, st, inPrev);
    CHECK_EQ(6, static_cast<int>(st.category));
    CHECK_EQ(ui::pages::P_CONTROLS, ui::currentPage(st));
    CHECK(!ui::menuStep(menu, st, inB));
    CHECK(!st.railFocus);
    ui::menuStep(menu, st, inNext);
    CHECK_EQ(0, static_cast<int>(st.category));

    main::setExtraHooks(NULL);
    storage::detach();
}

TEST(lab_menu, show_inactive_fighters_scoped_to_stage_cast_only)
{
    bootLab();
    main::setExtraHooks(&kSmashvillePeachHooks);
    const ui::MenuDef& menu = ui::labMenu();
    ui::MenuState st;
    ui::menuReset(menu, st);

    ui::MenuInput inDown = {0, 1, 0, 0, false, false, false, false};
    ui::MenuInput inA = {0, 0, 0, 0, true, false, false, false};
    ui::MenuInput inRight = {0, 0, 0, 1, false, false, false, false};

    // Jump to Stage & Cast (Show All Stage & Cast row cut) and set g_showInactiveRows directly.
    const u8 scPath[] = {ui::pages::P_STAGE_CAST};
    REQUIRE(ui::menuJump(menu, st, scPath, 1));
    ui::g_showInactiveRows = true;

    // Stage & Cast now reveals inactive rows (stepping past row 7 reaches row 8+).
    for (int i = 0; i < 10; i++)
    {
        ui::menuStep(menu, st, inDown);
    }
    CHECK(static_cast<int>(st.cursor[ui::pages::P_STAGE_CAST]) > 7);

    // Internal backing page P_SCENARIOS MUST still compact hidden preset/drill rows
    // (only Preset [0] visible when preset == Off).
    st.railFocus = false;
    st.depth = 0;
    st.stack[0] = ui::pages::P_SCENARIOS;
    st.cursor[ui::pages::P_SCENARIOS] = 0;
    CHECK_EQ(0, static_cast<int>(st.cursor[ui::pages::P_SCENARIOS]));
    ui::menuStep(menu, st, inDown);
    CHECK_EQ(0, static_cast<int>(st.cursor[ui::pages::P_SCENARIOS]));

    // Active drill rows (Ledgedash: Ledge Side [48], Ledge Auto-Reset [49],
    // Ledgegrab Limit [50]) plus Reset Drill Settings [56] and Exit Drill [57] remain compact.
    ui::pages::practiceMenuState()->activeDrill = 1;
    st.cursor[ui::pages::P_SCENARIOS] = 48;
    CHECK_EQ(48, static_cast<int>(st.cursor[ui::pages::P_SCENARIOS]));
    ui::menuStep(menu, st, inDown);
    CHECK_EQ(49, static_cast<int>(st.cursor[ui::pages::P_SCENARIOS]));
    ui::menuStep(menu, st, inDown);
    CHECK_EQ(50, static_cast<int>(st.cursor[ui::pages::P_SCENARIOS]));
    ui::menuStep(menu, st, inDown);
    CHECK_EQ(56, static_cast<int>(st.cursor[ui::pages::P_SCENARIOS]));
    ui::menuStep(menu, st, inDown);
    CHECK_EQ(57, static_cast<int>(st.cursor[ui::pages::P_SCENARIOS]));
    ui::menuStep(menu, st, inDown);
    CHECK_EQ(57, static_cast<int>(st.cursor[ui::pages::P_SCENARIOS]));
    ui::pages::practiceMenuState()->activeDrill = 0;

    // CPU > Counters & Reversals: Counter Mode starts at Single Action (1), keeping Ground/Air/Shield
    // visible while hiding Custom Pools, Per-Hit, and Adaptive even while g_showInactiveRows is On!
    const u8 ctrPath[] = {ui::pages::P_CPU, ui::pages::P_CPU_COUNTERS};
    REQUIRE(ui::menuJump(menu, st, ctrPath, 2));
    CHECK_EQ(0, static_cast<int>(st.cursor[ui::pages::P_CPU_COUNTERS]));
    CHECK_EQ(1, ui::optionValue(menu, ui::pages::kCpuCounters.options[0]));
    // Switch Counter Mode right to Custom Pool (2): hides redundant single-counter rows (1..3) and jumps to Shield Timing (4), Counter Delay (5), Custom Pools (6).
    ui::menuStep(menu, st, inRight);
    CHECK_EQ(2, ui::optionValue(menu, ui::pages::kCpuCounters.options[0]));
    ui::menuStep(menu, st, inDown);
    CHECK_EQ(4, static_cast<int>(st.cursor[ui::pages::P_CPU_COUNTERS])); // Shield Timing
    ui::menuStep(menu, st, inDown);
    CHECK_EQ(5, static_cast<int>(st.cursor[ui::pages::P_CPU_COUNTERS])); // Counter Delay
    ui::menuStep(menu, st, inDown);
    CHECK_EQ(6, static_cast<int>(st.cursor[ui::pages::P_CPU_COUNTERS])); // Custom Pools

    // Enter Custom Pools: Category=Ground MUST still compact Air/Shield rows (and non-matching DJC/Float)
    // even while g_showInactiveRows is On!
    ui::menuStep(menu, st, inA);
    CHECK_EQ(ui::pages::P_COUNTER_POOL, ui::currentPage(st));
    for (int i = 0; i < 65; i++)
    {
        ui::menuStep(menu, st, inDown);
    }
    // 3 head rows (0..2) + Ground pool rows (10 DJC/Float gated off + 12 empty Slot 1..12 pruned)
    // => bottom clamps at row 38 (last non-slot Ground move), never reaches empty Slots or Air (61+).
    CHECK_EQ(38, static_cast<int>(st.cursor[ui::pages::P_COUNTER_POOL]));
    ui::g_showInactiveRows = false;

    main::setExtraHooks(NULL);
    storage::detach();
}

TEST(lab_menu, counter_mode_clears_per_hit_overrides_when_switching_away)
{
    bootLab();
    main::setExtraHooks(&kSmashvillePeachHooks);
    const ui::MenuDef& menu = ui::labMenu();
    ui::MenuState st;
    ui::menuReset(menu, st);

    ui::MenuInput inLeft = {0, 0, 1, 0, false, false, false, false};
    ui::MenuInput inRight = {0, 0, 0, 1, false, false, false, false};
    ui::MenuInput noop = {0, 0, 0, 0, false, false, false, false};

    // Arm a Per-Hit Custom override (and a Disable override on hit 2): Counter Mode derives Per-Hit (3).
    main::settings().cpuTables.hits[0].logic = cpu::kLogicCustom;
    main::settings().cpuTables.hits[1].logic = cpu::kLogicDisable;
    main::settings().cpu.options.advLogic = cpu::kLogicCustom;
    main::settings().cpu.options.multiReversal = 0;

    const u8 ctrPath[] = {ui::pages::P_CPU, ui::pages::P_CPU_COUNTERS};
    REQUIRE(ui::menuJump(menu, st, ctrPath, 2));
    CHECK_EQ(0, static_cast<int>(st.cursor[ui::pages::P_CPU_COUNTERS]));
    CHECK_EQ(3, ui::optionValue(menu, ui::pages::kCpuCounters.options[0]));

    // Step left from Per-Hit (3) -> Custom Pool (2) -> Single Action (1):
    // Per-Hit rules are PAUSED via multiReversal=1 instead of wiped destructively!
    ui::menuStep(menu, st, inLeft);
    ui::menuStep(menu, st, inLeft);
    CHECK_EQ(1, ui::optionValue(menu, ui::pages::kCpuCounters.options[0]));
    CHECK_EQ(1, static_cast<int>(main::settings().cpu.options.multiReversal));
    CHECK_EQ(static_cast<int>(cpu::kLogicCustom), static_cast<int>(main::settings().cpuTables.hits[0].logic));
    CHECK_EQ(static_cast<int>(cpu::kLogicDisable), static_cast<int>(main::settings().cpuTables.hits[1].logic));
    // Subsequent step stays cleanly on Single Action (1), never snapping back to Per-Hit while paused.
    ui::menuStep(menu, st, noop);
    CHECK_EQ(1, ui::optionValue(menu, ui::pages::kCpuCounters.options[0]));

    // Step right back to Per-Hit (3): un-pauses multiReversal=0 and restores saved Per-Hit rules intact!
    ui::menuStep(menu, st, inRight); // 2 = Custom Pool
    ui::menuStep(menu, st, inRight); // 3 = Per-Hit
    CHECK_EQ(3, ui::optionValue(menu, ui::pages::kCpuCounters.options[0]));
    CHECK_EQ(0, static_cast<int>(main::settings().cpu.options.multiReversal));
    CHECK_EQ(static_cast<int>(cpu::kLogicCustom), static_cast<int>(main::settings().cpuTables.hits[0].logic));

    // Switching right to Adaptive (4) pauses Per-Hit without erasing rules.
    ui::menuStep(menu, st, inRight); // 4 = Adaptive
    CHECK_EQ(4, ui::optionValue(menu, ui::pages::kCpuCounters.options[0]));
    CHECK_EQ(1, static_cast<int>(main::settings().cpu.options.multiReversal));
    CHECK_EQ(static_cast<int>(cpu::kLogicCustom), static_cast<int>(main::settings().cpuTables.hits[0].logic));

    main::setExtraHooks(NULL);
    storage::detach();
}

namespace {
    u8 s_allOffVals[4];
    bool s_allOffEnabled = true;
    u8* allOffValues()
    {
        return s_allOffVals;
    }
    bool allOffRowEnabled()
    {
        return s_allOffEnabled;
    }
    void disableAllRows()
    {
        s_allOffEnabled = false;
    }
    const ui::Option kAllOffOpts[] = {
        {ui::kKindToggle, 0, 0, 0, 1, 0, 0, "Row 0", "", NULL, NULL, allOffRowEnabled},
        {ui::kKindToggle, 0, 1, 0, 1, 0, 0, "Row 1", "", NULL, NULL, allOffRowEnabled},
        {ui::kKindFunc, 0, 0, 0, 0, 0, 0, "Apply", "", NULL, disableAllRows, allOffRowEnabled},
    };
    const ui::Page kAllOffPage = {"All Off", kAllOffOpts, 3, {0, 0, 0}};
    const ui::Page* const kAllOffPages[] = {&kAllOffPage};
    const ui::MenuDef kAllOffMenu = {kAllOffPages, 1, allOffValues};
}

TEST(menu, all_disabled_page_preserves_cursor_across_transient_lockout)
{
    memset(s_allOffVals, 0, sizeof(s_allOffVals));
    s_allOffEnabled = true;
    ui::MenuState st;
    ui::menuReset(kAllOffMenu, st);

    ui::MenuInput inDown = {0, 1, 0, 0, false, false, false, false};
    ui::MenuInput inA = {0, 0, 0, 0, true, false, false, false};
    ui::menuStep(kAllOffMenu, st, inDown);
    ui::menuStep(kAllOffMenu, st, inDown);
    CHECK_EQ(2, static_cast<int>(st.cursor[0]));

    // Mirror Fighter Swap > Apply Swap: onChange temporarily disables every row on the page.
    // nearestSelectable must keep cursor at row 2 rather than clobbering it to 0.
    ui::menuStep(kAllOffMenu, st, inA);
    CHECK(!s_allOffEnabled);
    CHECK_EQ(2, static_cast<int>(st.cursor[0]));
}

namespace {
    bool menuCanvasDrew(const char* text)
    {
        for (int i = 0; i < host::canvas::runs(); i++)
        {
            if (strcmp(host::canvas::run(i).text, text) == 0)
            {
                return true;
            }
        }
        return false;
    }

    bool menuCanvasDrewInFooter(const char* text)
    {
        for (int i = 0; i < host::canvas::runs(); i++)
        {
            const host::canvas::Run& r = host::canvas::run(i);
            if (r.y >= ui::style::kLabFooterTop && strcmp(r.text, text) == 0)
            {
                return true;
            }
        }
        return false;
    }

    int s_overlayCalls = 0;
    u8 s_lastOverlayPage = 0xFF;
    bool s_lastOverlayRail = false;
    void recordPageOverlay(u8 pageId, bool railMode)
    {
        s_overlayCalls++;
        s_lastOverlayPage = pageId;
        s_lastOverlayRail = railMode;
    }
}

TEST(lab_menu, rail_hides_tabs_only_utilities_and_clamps_on_live_style_switch)
{
    bootLab();
    const ui::MenuDef& menu = ui::labMenu();
    ui::MenuState st;
    ui::menuReset(menu, st);

    ui::MenuInput inUp = {1, 0, 0, 0, false, false, false, false};
    ui::MenuInput inDown = {0, 1, 0, 0, false, false, false, false};
    ui::MenuInput noop = {0, 0, 0, 0, false, false, false, false};

    // Sidebar (Rail): Lab has 9 visible rows (0..8); rows 9..11 (kFlagTabsOnly) are omitted.
    main::settings().controls.menuStyle = main::kMenuStyleRail;
    st.railFocus = false;
    for (int i = 0; i < 15; i++)
    {
        ui::menuStep(menu, st, inDown);
    }
    CHECK_EQ(8, static_cast<int>(st.cursor[ui::pages::P_GENERAL]));
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(!menuCanvasDrew("Offline VS Displays"));
    CHECK(menuCanvasDrew("Move Staling"));
    CHECK_EQ(8, static_cast<int>(st.cursor[ui::pages::P_GENERAL]));

    // Live switch to Top Tabs: Brawl Training / Return to Mode Select appear (Share/Credits hidden w/o hook).
    main::settings().controls.menuStyle = main::kMenuStyleTabs;
    for (int i = 0; i < 5; i++)
    {
        ui::menuStep(menu, st, inDown);
    }
    CHECK_EQ(14, static_cast<int>(st.cursor[ui::pages::P_GENERAL]));
    for (int f = 0; f < 8; f++)
    {
        host::canvas::clear();
        ui::menuDraw(menu, st);
    }
    CHECK(menuCanvasDrew("Brawl Training"));
    CHECK(menuCanvasDrew("Return to Mode Select"));

    // Live switch back to Sidebar while row 14 is highlighted: cursor clamps cleanly to row 8.
    main::settings().controls.menuStyle = main::kMenuStyleRail;
    ui::menuStep(menu, st, noop);
    CHECK_EQ(8, static_cast<int>(st.cursor[ui::pages::P_GENERAL]));
    (void)inUp;
    storage::detach();
}

TEST(lab_menu, footer_hides_confirm_badge_on_disabled_row_and_invokes_page_overlay)
{
    bootLab();
    main::ExtraHooks hooks = kSmashvillePeachHooks;
    hooks.drawPageOverlay = recordPageOverlay;
    main::setExtraHooks(&hooks);
    s_overlayCalls = 0;

    const ui::MenuDef& menu = ui::labMenu();
    ui::MenuState st;
    ui::menuReset(menu, st);
    const u8 path[] = {ui::pages::P_STAGE_CAST};
    REQUIRE(ui::menuJump(menu, st, path, 1));

    // Active row 0 (Fighter Swap): footer shows [A] Open and extraDrawPageOverlay runs.
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(menuCanvasDrew("A"));
    CHECK(menuCanvasDrew("Open"));
    CHECK_EQ(1, s_overlayCalls);
    CHECK_EQ(static_cast<int>(ui::pages::P_STAGE_CAST), static_cast<int>(s_lastOverlayPage));
    CHECK(s_lastOverlayRail);

    // Reveal inactive rows and highlight row 1 (Hazards, disabled on Smashville): [A] is hidden.
    ui::g_showInactiveRows = true;
    st.cursor[ui::pages::P_STAGE_CAST] = 1;
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(!menuCanvasDrew("A"));
    CHECK(!menuCanvasDrew("Select"));
    CHECK(!menuCanvasDrew("Toggle"));
    CHECK(!menuCanvasDrew("Open"));
    CHECK(menuCanvasDrew("B"));
    CHECK(menuCanvasDrew("Categories"));
    CHECK(menuCanvasDrew("START"));

    ui::g_showInactiveRows = false;
    main::setExtraHooks(NULL);
    storage::detach();
}

TEST(menu, display_font_cmapped_and_fallback_characters)
{
    CHECK(gfx::displayFontLoaded());
    CHECK(gfx::displayHasChar('A'));
    CHECK(gfx::displayHasChar('z'));
    CHECK(gfx::displayHasChar('0'));
    CHECK(gfx::displayHasChar('&'));
    CHECK(gfx::displayHasChar('+'));
    CHECK(gfx::displayHasChar('/'));
    CHECK(!gfx::displayHasChar('('));
    CHECK(!gfx::displayHasChar(')'));
    CHECK(!gfx::displayHasChar('>'));
    CHECK(!gfx::displayHasChar('<'));

    gfx::setXScale(1.0f);
    const char* sample = "Scenarios > Combo (1)";
    float scale = ui::style::displayScaleForCap(10.0f);
    float measured = gfx::displayTextWidth(sample, scale);
    CHECK(measured > 0.0f);

    host::canvas::clear();
    float endX = gfx::displayText(50.0f, ui::style::displayYForCap(40.0f, scale), sample, 0xFFFFFFFF, scale);
    CHECK_NEAR(measured, endX - 50.0f, 0.05);

    int dispRuns = 0;
    int fallbackRuns = 0;
    for (int i = 0; i < host::canvas::runs(); i++)
    {
        const host::canvas::Run& r = host::canvas::run(i);
        CHECK_EQ(0, r.unknown);
        if (r.displayFont)
        {
            dispRuns++;
        }
        else
        {
            fallbackRuns++;
        }
    }
    CHECK(dispRuns >= 3);
    CHECK(fallbackRuns >= 3);
}

TEST(menu, compressed_option_descriptions_decode_all_pages_and_bounds)
{
    const ui::MenuDef& menu = ui::labMenu();
    for (int p = 0; p < menu.pageCount; p++)
    {
        const ui::Page& page = *menu.pages[p];
        for (int r = 0; r < page.count; r++)
        {
            const char* d = extra::optionDesc(static_cast<u8>(p), static_cast<u8>(r));
            REQUIRE(d != NULL);
            size_t len = strlen(d);
            CHECK(len > 10 && len < 120);
            CHECK_EQ('.', d[len - 1]);
            for (size_t i = 0; i < len; i++)
            {
                u8 ch = static_cast<u8>(d[i]);
                CHECK(ch >= 0x20 && ch <= 0x7E);
            }
        }
        CHECK(extra::optionDesc(static_cast<u8>(p), static_cast<u8>(page.count)) == NULL);
    }
    // Category rail entries (pageId == P_COUNT, 11 entries 0..10 including reserved idx 7) and out-of-range bounds.
    for (int rc = 0; rc < 11; rc++)
    {
        const char* d = extra::optionDesc(static_cast<u8>(ui::pages::P_COUNT), static_cast<u8>(rc));
        REQUIRE(d != NULL);
        CHECK(strlen(d) > 10);
    }
    CHECK(extra::optionDesc(static_cast<u8>(ui::pages::P_COUNT), 11u) == NULL);
    // Curated descriptions table lives at pageId == P_COUNT + 1 (84 entries); P_COUNT + 2 is out of bounds.
    for (int cd = 0; cd < 84; cd++)
    {
        const char* d = extra::optionDesc(static_cast<u8>(ui::pages::P_COUNT + 1), static_cast<u8>(cd));
        REQUIRE(d != NULL);
        CHECK(strlen(d) > 10);
    }
    CHECK(extra::optionDesc(static_cast<u8>(ui::pages::P_COUNT + 1), 84) == NULL);
    CHECK(extra::optionDesc(static_cast<u8>(ui::pages::P_COUNT + 2), 0) == NULL);

    // Exact verbatim spot checks across shared and unique strings.
    CHECK(strcmp(extra::optionDesc(ui::pages::P_GENERAL, 0),
                 "Set P1 damage (Left/Right) or press A to reset to 0%.") == 0);
    CHECK(strcmp(extra::optionDesc(ui::pages::P_GENERAL, 4),
                 "Step frame-by-frame (rebind advance button in Controls).") == 0);
    CHECK(strcmp(extra::optionDesc(ui::pages::P_GENERAL, 9),
                 "Encode or import compact Lab Setup Share Codes via SD or keypad.") == 0);
    CHECK(strcmp(extra::optionDesc(ui::pages::P_GENERAL, 12),
                 "Switch directly to Brawl's built-in Training pause menu.") == 0);
    CHECK(strcmp(extra::optionDesc(ui::pages::P_STAGE_CAST, 46),
                 "Start Kirby with the opponent's copy hat and neutral special.") == 0);
    CHECK(strcmp(extra::optionDesc(ui::pages::P_STAGE_CAST, 47),
                 "Configure Olimar Pull colors, maturity, lineup, shuffle, and presets.") == 0);
    CHECK(strcmp(extra::optionDesc(ui::pages::P_HUD_OVERLAYS, 8),
                 "Show fighter-specific visual guides for your active character.") == 0);
    CHECK(strcmp(extra::optionDesc(ui::pages::P_COUNT, 9),
                 "End this session and return to Mode Select and CSS.") == 0);
    CHECK(strcmp(extra::optionDesc(ui::pages::P_COUNT, 10),
                 "View project credits and open-source licenses.") == 0);
}

TEST(lab_menu, progressive_disclosure_hides_child_rows_until_parent_enabled)
{
    bootLab();
    main::setExtraHooks(&kNoHooks);
    const ui::MenuDef& menu = ui::labMenu();
    ui::MenuInput inDown = {0, 1, 0, 0, false, false, false, false};

    // 1. Display: Move Frame Data, Remapped Buttons, Button Labels, Hitbox Colors stay hidden until parent enabled;
    // Debug & Collision hides Heatmap Bounds until Heatmap enabled.
    ui::MenuState st;
    ui::menuReset(menu, st);
    const u8 dispPath[] = {ui::pages::P_DISPLAY};
    REQUIRE(ui::menuJump(menu, st, dispPath, 1));
    main::settings().general.frameMeter = 0;
    main::settings().display.inputViewer = 0;
    main::settings().inputHistory.mode = main::kInputHistOff;
    main::settings().display.hitboxes = 0;
    main::settings().display.heatmap = 0;
    main::settings().general.diDisplay = 0;
    // 0 Hitboxes -> 2 DI Display -> 3 Overlays & Cues -> 4 Combo Counter -> 5 Input Viewer
    // -> 6 Input History -> 10 Frame Meter -> 12 Match HUD -> 13 Colorblind Mode -> 14 Debug & Collision
    static const int kDispCompact[] = {0, 2, 3, 4, 5, 6, 10, 12, 13, 14};
    CHECK_EQ(0, static_cast<int>(st.cursor[ui::pages::P_DISPLAY]));
    for (int i = 1; i < 10; i++)
    {
        ui::menuStep(menu, st, inDown);
        CHECK_EQ(kDispCompact[i], static_cast<int>(st.cursor[ui::pages::P_DISPLAY]));
    }
    // Enable Hitboxes -> row 1 (Hitbox Colors) becomes reachable right under Hitboxes!
    main::settings().display.hitboxes = 1;
    st.cursor[ui::pages::P_DISPLAY] = 0;
    ui::menuStep(menu, st, inDown);
    CHECK_EQ(1, static_cast<int>(st.cursor[ui::pages::P_DISPLAY]));
    main::settings().display.hitboxes = 0;
    // Enable Input Viewer -> row 6 (Input History), row 8 (Remapped Buttons), row 9 (Button Labels) become reachable!
    main::settings().display.inputViewer = 1;
    st.cursor[ui::pages::P_DISPLAY] = 5;
    ui::menuStep(menu, st, inDown);
    CHECK_EQ(6, static_cast<int>(st.cursor[ui::pages::P_DISPLAY]));
    ui::menuStep(menu, st, inDown);
    CHECK_EQ(8, static_cast<int>(st.cursor[ui::pages::P_DISPLAY]));
    ui::menuStep(menu, st, inDown);
    CHECK_EQ(9, static_cast<int>(st.cursor[ui::pages::P_DISPLAY]));
    main::settings().display.inputViewer = 0;
    // Enable Input History -> row 7 (Background), row 8 (Remapped Buttons), row 9 (Button Labels) become reachable!
    main::settings().inputHistory.mode = main::kInputHistLeft;
    st.cursor[ui::pages::P_DISPLAY] = 6;
    ui::menuStep(menu, st, inDown);
    CHECK_EQ(7, static_cast<int>(st.cursor[ui::pages::P_DISPLAY]));
    ui::menuStep(menu, st, inDown);
    CHECK_EQ(8, static_cast<int>(st.cursor[ui::pages::P_DISPLAY]));
    ui::menuStep(menu, st, inDown);
    CHECK_EQ(9, static_cast<int>(st.cursor[ui::pages::P_DISPLAY]));
    main::settings().inputHistory.mode = main::kInputHistOff;
    // Enable Frame Meter -> row 11 (Move Frame Data) becomes reachable!
    main::settings().general.frameMeter = 1;
    st.cursor[ui::pages::P_DISPLAY] = 10;
    ui::menuStep(menu, st, inDown);
    CHECK_EQ(11, static_cast<int>(st.cursor[ui::pages::P_DISPLAY]));

    const u8 dbgPath[] = {ui::pages::P_DISPLAY, ui::pages::P_DEBUG};
    REQUIRE(ui::menuJump(menu, st, dbgPath, 2));
    CHECK_EQ(0, static_cast<int>(st.cursor[ui::pages::P_DEBUG])); // Launch-Angle Arrows
    ui::menuStep(menu, st, inDown);
    CHECK_EQ(1, static_cast<int>(st.cursor[ui::pages::P_DEBUG])); // Hitbox Heatmap
    ui::menuStep(menu, st, inDown);
    CHECK_EQ(3, static_cast<int>(st.cursor[ui::pages::P_DEBUG])); // skips Heatmap Bounds
    main::settings().display.heatmap = 1;
    st.cursor[ui::pages::P_DEBUG] = 1;
    ui::menuStep(menu, st, inDown);
    CHECK_EQ(2, static_cast<int>(st.cursor[ui::pages::P_DEBUG]));

    // 2. CPU (inline DI/SDI): Pick DI Angle (row 5) hidden unless tdi==Custom; SDI rows (7..8) hidden while sdiAmount==0.
    const u8 diPath[] = {ui::pages::P_CPU};
    REQUIRE(ui::menuJump(menu, st, diPath, 1));
    main::settings().cpu.options.tdi = cpu::kTdiRandom;
    main::settings().cpu.options.sdiAmount = 0;
    st.cursor[ui::pages::P_CPU] = 4; // DI
    ui::menuStep(menu, st, inDown);
    CHECK_EQ(6, static_cast<int>(st.cursor[ui::pages::P_CPU])); // jumped past row 5 to SDI Inputs
    ui::menuStep(menu, st, inDown);
    CHECK_EQ(9, static_cast<int>(st.cursor[ui::pages::P_CPU])); // jumped past rows 7 & 8 to ASDI Direction
    main::settings().cpu.options.sdiAmount = 2;
    st.cursor[ui::pages::P_CPU] = 6;
    ui::menuStep(menu, st, inDown);
    CHECK_EQ(7, static_cast<int>(st.cursor[ui::pages::P_CPU]));

    // 3. Recording (Zero-Lockout): before positions saved, 4 base rows stay open
    //    (Save Positions, P1 Mode, CPU Mode, Record on First Input) while P1/CPU Slot
    //    appear once their modes are active and post-save rows stay hidden.
    host::fakes::recording().positions = false;
    host::fakes::recording().rows = false;
    const u8 recPath[] = {ui::pages::P_RECORDING};
    REQUIRE(ui::menuJump(menu, st, recPath, 1));
    CHECK_EQ(0, static_cast<int>(st.cursor[ui::pages::P_RECORDING]));
    ui::menuStep(menu, st, inDown);
    CHECK_EQ(1, static_cast<int>(st.cursor[ui::pages::P_RECORDING])); // P1 Mode live pre-save
    ui::menuStep(menu, st, inDown);
    CHECK_EQ(3, static_cast<int>(st.cursor[ui::pages::P_RECORDING])); // P1 Slot hidden while P1 Mode == Off
    ui::menuStep(menu, st, inDown);
    CHECK_EQ(10, static_cast<int>(st.cursor[ui::pages::P_RECORDING])); // CPU Slot hidden while CPU Mode == Off
    ui::menuStep(menu, st, inDown);
    CHECK_EQ(10, static_cast<int>(st.cursor[ui::pages::P_RECORDING])); // post-save rows 11..16 stay hidden

    // 4. Individual OSDs: Advantage Tolerance cut (silent 1f); row 5 Hit Advantage steps directly to row 6 Fighter Tech.
    const u8 osdIndivPath[] = {ui::pages::P_OSD_MENU, ui::pages::P_OSD_INDIVIDUAL};
    REQUIRE(ui::menuJump(menu, st, osdIndivPath, 2));
    st.cursor[ui::pages::P_OSD_INDIVIDUAL] = 5; // Hit Advantage
    ui::menuStep(menu, st, inDown);
    CHECK_EQ(6, static_cast<int>(st.cursor[ui::pages::P_OSD_INDIVIDUAL])); // Fighter Tech
    CHECK_EQ(1, static_cast<int>(main::settings().osd.advantageTolerance));

    main::setExtraHooks(NULL);
    storage::detach();
}

TEST(lab_menu, ux9_osd_presets_reversal_slot1_and_random_percent_mirrors)
{
    bootLab();
    main::setExtraHooks(&kNoHooks);
    const ui::MenuDef& menu = ui::labMenu();
    ui::MenuState st;
    ui::menuReset(menu, st);
    ui::MenuInput pressRight = {0, 0, 0, 1, false, false};

    // 1. OSD Preset: defaults to All Off (all 21 Lab OSDs Off, Drill Auto OSDs On, Max OSDs 3) and resets to Custom on manual edit.
    const u8 osdPath[] = {ui::pages::P_OSD_MENU};
    const u8 osdIndivPath[] = {ui::pages::P_OSD_MENU, ui::pages::P_OSD_INDIVIDUAL};
    REQUIRE(ui::menuJump(menu, st, osdIndivPath, 2));
    CHECK_EQ(static_cast<int>(main::kOsdPresetAllOff), static_cast<int>(main::settings().osd.preset));
    CHECK_EQ(3, static_cast<int>(main::settings().osd.maxMessages));
    CHECK_EQ(1, static_cast<int>(main::settings().osd.suggestedOsds));
    CHECK_EQ(0, static_cast<int>(main::settings().osd.wavedash));
    CHECK_EQ(0, static_cast<int>(main::settings().osd.lCancel));
    CHECK_EQ(0, static_cast<int>(main::settings().osd.ledgedashInfo));
    CHECK_EQ(0, static_cast<int>(main::settings().osd.actOos));
    CHECK_EQ(0, static_cast<int>(main::settings().osd.frameAdvantage));
    CHECK_EQ(0, static_cast<int>(main::settings().osd.frameAdvantageOnHit));
    CHECK_EQ(0, static_cast<int>(main::settings().osd.fastfall));

    // Manually toggling Wavedash (P_OSD_INDIVIDUAL row 0) resets preset back to Custom.
    st.cursor[ui::pages::P_OSD_INDIVIDUAL] = 0;
    ui::menuStep(menu, st, pressRight);
    CHECK_EQ(1, static_cast<int>(main::settings().osd.wavedash));
    CHECK_EQ(static_cast<int>(main::kOsdPresetCustom), static_cast<int>(main::settings().osd.preset));

    // Stepping OSD Preset Left from Custom (4) -> Defense (3); A wraps to Off (0); Right -> Essentials (1).
    REQUIRE(ui::menuJump(menu, st, osdPath, 1));
    st.cursor[ui::pages::P_OSD_MENU] = 0;
    ui::MenuInput pressAOsd = {0, 0, 0, 0, true, false};
    ui::menuStep(menu, st, pressRight); // Custom is max edge -> wall-tap, stays Custom
    CHECK_EQ(static_cast<int>(main::kOsdPresetCustom), static_cast<int>(main::settings().osd.preset));
    ui::menuStep(menu, st, pressAOsd); // A wraps Custom -> Off
    CHECK_EQ(static_cast<int>(main::kOsdPresetOff), static_cast<int>(main::settings().osd.preset));
    ui::menuStep(menu, st, pressRight); // Off -> Essentials
    CHECK_EQ(static_cast<int>(main::kOsdPresetEssentials), static_cast<int>(main::settings().osd.preset));
    CHECK_EQ(1, static_cast<int>(main::settings().osd.wavedash));

    // Movement and Defense presets turn on their targeted OSD groups.
    ui::setOptionValue(menu, ui::pages::kOsdMenu.options[0], main::kOsdPresetMovement);
    ui::pages::kOsdMenu.options[0].onChange();
    CHECK_EQ(1, static_cast<int>(main::settings().osd.actOoLag));
    CHECK_EQ(1, static_cast<int>(main::settings().osd.fastfall));
    CHECK_EQ(0, static_cast<int>(main::settings().osd.powershield));

    ui::setOptionValue(menu, ui::pages::kOsdMenu.options[0], main::kOsdPresetDefense);
    ui::pages::kOsdMenu.options[0].onChange();
    CHECK_EQ(1, static_cast<int>(main::settings().osd.powershield));
    CHECK_EQ(1, static_cast<int>(main::settings().osd.sdi));
    CHECK_EQ(0, static_cast<int>(main::settings().osd.wavedash));

    // All Off clears every individual OSD toggle.
    st.cursor[ui::pages::P_OSD_MENU] = 0;
    ui::setOptionValue(menu, ui::pages::kOsdMenu.options[0], main::kOsdPresetAllOff);
    ui::pages::kOsdMenu.options[0].onChange();
    CHECK_EQ(0, static_cast<int>(main::settings().osd.lCancel));
    CHECK_EQ(0, static_cast<int>(main::settings().osd.frameAdvantage));
    CHECK_EQ(0, static_cast<int>(main::settings().osd.powershield));
    CHECK_EQ(0, static_cast<int>(main::settings().osd.lockoutTimers));

    // 2. Switching Counter Mode away from Per-Hit pauses hits via multiReversal without wiping hits[].
    main::settings().cpu.options.control = cpu::kControlLab;
    main::settings().cpuTables.hits[0].logic = cpu::kLogicCustom;
    main::settings().cpuTables.hits[0].action[0] = 3;
    main::settings().cpu.options.multiReversal = 0;
    const u8 ctrPath[] = {ui::pages::P_CPU, ui::pages::P_CPU_COUNTERS};
    REQUIRE(ui::menuJump(menu, st, ctrPath, 2));
    st.cursor[ui::pages::P_CPU_COUNTERS] = 0; // Counter Mode (Per-Hit -> Single via Left x2)
    ui::MenuInput pressLeft = {0, 0, 1, 0, false, false};
    ui::menuStep(menu, st, pressLeft);
    ui::menuStep(menu, st, pressLeft);
    CHECK_EQ(1, static_cast<int>(main::settings().cpu.options.multiReversal));
    CHECK_EQ(static_cast<int>(cpu::kLogicCustom), static_cast<int>(main::settings().cpuTables.hits[0].logic));
    CHECK_EQ(3, static_cast<int>(main::settings().cpuTables.hits[0].action[0]));

    // 3. P1 / CPU Load Random % mirrors recording.randomPercent[0..1] directly.
    ui::setOptionValue(menu, ui::pages::kSavestates.options[6], 15);
    ui::setOptionValue(menu, ui::pages::kCpuOptions.options[2], 25);
    CHECK_EQ(15, static_cast<int>(main::settings().recording.randomPercent[0]));
    CHECK_EQ(25, static_cast<int>(main::settings().recording.randomPercent[1]));

    main::setExtraHooks(NULL);
    storage::detach();
}

TEST(lab_menu, rail_focus_suppresses_competing_category_highlight_and_uses_move_sfx)
{
    bootLab();
    const ui::MenuDef& menu = ui::labMenu();
    main::settings().controls.menuStyle = main::kMenuStyleRail;
    ui::MenuState st;
    memset(&st, 0, sizeof(st));
    st.stack[0] = menu.categoryPages[0];

    // Move focus from right pane back to left rail with B -> uses kSoundMove (0 kSoundBack).
    host::log::clear();
    ui::MenuInput pressB;
    memset(&pressB, 0, sizeof(pressB));
    pressB.b = true;
    CHECK(ui::menuStep(menu, st, pressB));
    CHECK(st.railFocus);
    CHECK_EQ(1, sounds(game::kSoundMove));
    CHECK_EQ(0, sounds(game::kSoundBack));

    // Move rail cursor down onto a utility row (Return to CSS) while category == 0.
    st.category = 0;
    st.railFocus = true;
    st.railCursor = menu.categoryCount;
    gfx::setXScale(1.0f);
    host::canvas::clear();
    ui::menuDraw(menu, st);

    // Count bevel rectangles drawn in the category 0 slot y-band:
    // category 0 must draw NO teal accent bevel bar while railFocus == true.
    float cat0Top = ui::style::kRailItemTop;
    float cat0Bot = cat0Top + ui::style::kRailItemH;
    int cat0BevelRects = 0;
    for (int i = 0; i < host::canvas::rects(); i++)
    {
        const host::canvas::Rect& r = host::canvas::rect(i);
        if (r.x < ui::style::kRailRight && r.y >= cat0Top - 1.0f && r.y + r.height <= cat0Bot + 1.0f
            && r.width > 100.0f)
        {
            cat0BevelRects++;
        }
    }
    CHECK_EQ(0, cat0BevelRects);

    // When focus returns to the right pane (railFocus == false), category 0 draws its active accent bevel bar.
    st.railFocus = false;
    host::canvas::clear();
    ui::menuDraw(menu, st);
    int activeBevelRects = 0;
    for (int i = 0; i < host::canvas::rects(); i++)
    {
        const host::canvas::Rect& r = host::canvas::rect(i);
        if (r.x < ui::style::kRailRight && r.y >= cat0Top - 1.0f && r.y + r.height <= cat0Bot + 1.0f
            && r.width > 100.0f)
        {
            activeBevelRects++;
        }
    }
    CHECK(activeBevelRects >= 1);
    storage::detach();
}

TEST(menu, tech_practice_lab_rows_gate_by_active_drill)
{
    main::loadSettings(host::fakes::block());
    main::ExtraHooks hooks;
    main::initExtraHooks(hooks);
    main::setExtraHooks(&hooks);
    ui::pages::PracticeMenuState* pm = ui::pages::practiceMenuState();
    memset(pm, 0, sizeof(*pm));
    const ui::Page& scen = ui::pages::kScenarios;
    // Rows 45..53 are the 9 conditional Tech Practice rows.
    for (int r = 45; r <= 53; r++)
    {
        CHECK((scen.options[r].flags & (ui::kFlagScratch | ui::kFlagHideWhenDisabled))
              == (ui::kFlagScratch | ui::kFlagHideWhenDisabled));
        CHECK(!scen.options[r].enabled());
    }
    // Powershield (5): Attack Mode (45), Shot Height (46, proj only), Cadence (47).
    pm->activeDrill = 5;
    pm->psAttackMode = 0;
    CHECK(scen.options[45].enabled() && scen.options[46].enabled() && scen.options[47].enabled()
          && !scen.options[48].enabled());
    pm->psAttackMode = 1;
    CHECK(scen.options[45].enabled() && !scen.options[46].enabled() && scen.options[47].enabled());
    // Ledgedash (1): Ledge Side (48), Ledge Auto-Reset (49), Ledgegrab Limit (50).
    pm->activeDrill = 1;
    CHECK(!scen.options[45].enabled() && scen.options[48].enabled()
          && scen.options[49].enabled() && scen.options[50].enabled() && !scen.options[51].enabled());
    // L-Cancel (3) -> row 51; Float/Hover (4) -> row 52; Wavedash (2) -> row 53.
    pm->activeDrill = 3;
    CHECK(scen.options[51].enabled() && !scen.options[52].enabled());
    pm->activeDrill = 4;
    CHECK(!scen.options[51].enabled() && scen.options[52].enabled());
    pm->activeDrill = 2;
    CHECK(scen.options[53].enabled() && !scen.options[51].enabled());
    memset(pm, 0, sizeof(*pm));
    main::setExtraHooks(NULL);
}

TEST(lab_menu, stream1_damage_sync_and_one_tap_a_zero_reset)
{
    bootLab();
    const ui::MenuDef& menu = ui::labMenu();
    ui::MenuState st;
    ui::menuReset(menu, st);

    // Unlocked damage syncs live match % only in free Training (never when a
    // reset-owning mode like Combo Lab, Scenario preset, or Skill Drill is active).
    CHECK(lab::shouldSyncUnlockedPercentsOnOpen(0, ui::pages::kPresetOff, 0));
    CHECK(!lab::shouldSyncUnlockedPercentsOnOpen(1, ui::pages::kPresetOff, 0));
    CHECK(!lab::shouldSyncUnlockedPercentsOnOpen(0, ui::pages::kPresetComboLab, 0));
    CHECK(!lab::shouldSyncUnlockedPercentsOnOpen(0, ui::pages::kPresetTechchase, 0));
    CHECK(!lab::shouldSyncUnlockedPercentsOnOpen(0, ui::pages::kPresetOff, 1));
    CHECK(!lab::shouldSyncUnlockedPercentsOnOpen(1, ui::pages::kPresetComboLab, 1));

    // Unlocked damage syncs live match % into menu setting without mutating locked sides.
    u16 p1Pct = 10;
    u16 cpuPct = 20;
    CHECK(lab::syncUnlockedPercentValue(p1Pct, false, 67.8f));
    CHECK_EQ(67, static_cast<int>(p1Pct));
    CHECK(!lab::syncUnlockedPercentValue(cpuPct, true, 140.0f));
    CHECK_EQ(20, static_cast<int>(cpuPct));
    CHECK(lab::syncUnlockedPercentValue(p1Pct, false, -5.0f));
    CHECK_EQ(0, static_cast<int>(p1Pct));
    CHECK(lab::syncUnlockedPercentValue(p1Pct, false, 1250.0f));
    CHECK_EQ(999, static_cast<int>(p1Pct));

    // 1-tap A on Lab > P1 Damage (row 0) resets playerPercent to 0 and plays confirm sound.
    main::settings().general.playerPercent = 84;
    st.depth = 0;
    st.stack[0] = ui::pages::P_GENERAL;
    st.railFocus = false;
    st.cursor[ui::pages::P_GENERAL] = 0; // P1 Damage
    host::log::clear();
    ui::MenuInput inA = {0, 0, 0, 0, true, false, false, false};
    CHECK(ui::menuStep(menu, st, inA));
    CHECK_EQ(0, static_cast<int>(main::settings().general.playerPercent));
    CHECK_EQ(1, sounds(game::kSoundConfirm));

    // 1-tap A on CPU > CPU Damage resets cpu.percent to 0 and plays confirm sound.
    main::settings().cpu.percent = 112;
    const u8 cpuPath[] = {ui::pages::P_CPU};
    REQUIRE(ui::menuJump(menu, st, cpuPath, 1));
    CHECK_EQ(0, static_cast<int>(st.cursor[ui::pages::P_CPU]));
    host::log::clear();
    CHECK(ui::menuStep(menu, st, inA));
    CHECK_EQ(0, static_cast<int>(main::settings().cpu.percent));
    CHECK_EQ(1, sounds(game::kSoundConfirm));

    // Unrelated kKindInt row (Savestates > Random % on State Load, row 6) must NOT reset on A.
    main::settings().recording.randomPercent[0] = 35;
    const u8 ssPath[] = {ui::pages::P_GENERAL, ui::pages::P_SAVESTATES};
    REQUIRE(ui::menuJump(menu, st, ssPath, 2));
    st.cursor[ui::pages::P_SAVESTATES] = 6; // Random % on State Load
    host::log::clear();
    CHECK(ui::menuStep(menu, st, inA));
    CHECK_EQ(35, static_cast<int>(main::settings().recording.randomPercent[0]));
    CHECK_EQ(0, sounds(game::kSoundConfirm));
    storage::detach();
}

TEST(lab_menu, stream1_cstick_live_di_aiming_and_display_lab_debug_structure)
{
    bootLab();
    main::setExtraHooks(&kNoHooks);
    (void)ui::labMenu();

    // Non-modal C-Stick live DI aiming: tilts map to [-100, +100] on the unit circle,
    // while releasing to neutral (allowNeutral=false) preserves the aimed angle.
    s8 dx = 100, dy = 0;
    CHECK(lab::stickToCustomDi(0.78f, 0.62f, false, dx, dy));
    CHECK_EQ(78, static_cast<int>(dx));
    CHECK_EQ(62, static_cast<int>(dy));
    CHECK(!lab::stickToCustomDi(0.05f, -0.05f, false, dx, dy));
    CHECK_EQ(78, static_cast<int>(dx));
    CHECK_EQ(62, static_cast<int>(dy));
    // Over-unit diagonal clamps cleanly to unit circle (1, 1) -> (~71, ~71).
    CHECK(lab::stickToCustomDi(1.0f, 1.0f, false, dx, dy));
    CHECK_EQ(71, static_cast<int>(dx));
    CHECK_EQ(71, static_cast<int>(dy));
    // Control-Stick modal fallback (allowNeutral=true) allows locking neutral (0, 0).
    CHECK(lab::stickToCustomDi(0.0f, 0.0f, true, dx, dy));
    CHECK_EQ(0, static_cast<int>(dx));
    CHECK_EQ(0, static_cast<int>(dy));

    // CPU inline DI/SDI has no redundant Custom DI X / Y rows.
    const ui::Page& cpuP2 = ui::pages::kCpuOptions;
    REQUIRE(cpuP2.count == 25);
    for (int i = 0; i < cpuP2.count; i++)
    {
        CHECK(strcmp(cpuP2.options[i].name, "Custom DI X") != 0);
        CHECK(strcmp(cpuP2.options[i].name, "Custom DI Y") != 0);
    }

    // Display default visible list is exact 9-row Track-1 progressive-disclosure order.
    main::settings().general.frameMeter = 0;
    main::settings().display.inputViewer = 0;
    main::settings().inputHistory.mode = main::kInputHistOff;
    main::settings().display.hitboxes = 0;
    main::settings().display.heatmap = 0;
    main::settings().general.diDisplay = 0;
    static const char* const kExpectedDisp[10] = {
        "Hitboxes", "DI Display", "Overlays & Cues", "Combo Counter",
        "Input Viewer", "Input History", "Frame Meter", "Match HUD", "Colorblind Mode", "Debug & Collision"
    };
    const ui::Page& disp = ui::pages::kDisplayOptions;
    int vis = 0;
    for (int i = 0; i < disp.count; i++)
    {
        bool hidden = (disp.options[i].flags & ui::kFlagHideWhenDisabled) != 0
                      && disp.options[i].enabled != NULL && !disp.options[i].enabled();
        if (!hidden)
        {
            REQUIRE(vis < 10);
            CHECK(strcmp(disp.options[i].name, kExpectedDisp[vis]) == 0);
            vis++;
        }
    }
    CHECK_EQ(10, vis);

    // Display > Overlays & Cues is a calm 7-row visible Track-1 menu (Movement FX / Ledgedash children stay hidden).
    static const char* const kExpectedOvl[7] = {
        "Player Color Overlays", "CPU Color Overlays", "Input Timing Bar",
        "Movement FX", "Overhead Indicators", "Ledgedash HUD", "Fighter-Specific Tech"
    };
    const ui::Page& ovl = ui::pages::kHudOverlays;
    REQUIRE(ovl.count == 10);
    int ovlVis = 0;
    for (int i = 0; i < ovl.count; i++)
    {
        bool hidden = (ovl.options[i].flags & ui::kFlagHideWhenDisabled) != 0
                      && ovl.options[i].enabled != NULL && !ovl.options[i].enabled();
        if (!hidden)
        {
            REQUIRE(ovlVis < 7);
            CHECK(strcmp(ovl.options[i].name, kExpectedOvl[ovlVis]) == 0);
            ovlVis++;
        }
    }
    CHECK_EQ(7, ovlVis);

    // Display > Overlays & Bars > Fighter Bars exposes 4 unified bar toggles + Frame Numbers.
    const ui::Page& bars = ui::pages::kComboMeters;
    REQUIRE(bars.count == 5);
    CHECK(strcmp(bars.options[0].name, "Stun & Hitlag") == 0);
    CHECK(strcmp(bars.options[4].name, "Frame Numbers") == 0);

    // Display > Debug & Collision merges collision, visibility, and debug into 11 default visible Track-2 rows.
    static const char* const kExpectedDbg[11] = {
        "Launch-Angle Arrows", "Hitbox Heatmap", "Grab / Tether Boxes", "Ledge-Grab Box",
        "Stage Collision", "Fighter Models", "Stage Model", "Effects",
        "Move Script (PSA)", "P1 Info Display", "CPU Info Display"
    };
    const ui::Page& dbg = ui::pages::kDebug;
    REQUIRE(dbg.count == 15);
    int dbgVis = 0;
    for (int i = 0; i < dbg.count; i++)
    {
        bool hidden = (dbg.options[i].flags & ui::kFlagHideWhenDisabled) != 0
                      && dbg.options[i].enabled != NULL && !dbg.options[i].enabled();
        if (!hidden && i < 14) // Rows 12-13 Study modals gated to extra_lab; Row 14 Debug Overlay is telemetry-gated
        {
            REQUIRE(dbgVis < 11);
            CHECK(strcmp(dbg.options[i].name, kExpectedDbg[dbgVis]) == 0);
            dbgVis++;
        }
    }
    CHECK_EQ(11, dbgVis);

    main::setExtraHooks(NULL);
    storage::detach();
}

TEST(lab_menu, stream1_combo_lab_inline_rows_on_scenarios)
{
    bootLab();
    main::ExtraHooks noCtxHooks = kNoHooks;
    noCtxHooks.characterLab = yesNoContextualCall;
    main::setExtraHooks(&noCtxHooks);
    const ui::MenuDef& menu = ui::labMenu();
    ui::MenuState st;
    ui::menuReset(menu, st);

    ui::pages::ScenarioMenuState* sm = ui::pages::scenarioMenuState();
    memset(static_cast<void*>(sm), 0, sizeof(*sm));
    sm->preset = ui::pages::kPresetComboLab;
    sm->autoReset = 1;
    main::settings().cpu.options.control = cpu::kControlLab;

    const ui::Page& scen = ui::pages::kScenarios;
    static const char* const kExpectedComboLab[13] = {
        "Preset", "Auto-Reset", "Side", "Random Spacing",
        "Combo Escape", "Reset Delay", "DI", "Tech Option", "Combo Reset",
        "Reset Rep", "Reset Scenario Settings", "Randomize Position", "Randomize Damage"
    };
    int vis = 0;
    for (int i = 0; i < scen.count; i++)
    {
        bool hidden = (scen.options[i].flags & ui::kFlagHideWhenDisabled) != 0
                      && scen.options[i].enabled != NULL && !scen.options[i].enabled();
        if (!hidden)
        {
            REQUIRE(vis < 13);
            CHECK(strcmp(scen.options[i].name, kExpectedComboLab[vis]) == 0);
            vis++;
        }
    }
    CHECK_EQ(13, vis);

    // Editing inline Combo Escape and Combo Reset mutates main::settings().comboTrainer directly.
    st.railFocus = false;
    st.depth = 0;
    st.stack[0] = ui::pages::P_SCENARIOS;
    ui::MenuInput inRight = {0, 0, 0, 1, false, false, false, false};
    st.cursor[ui::pages::P_SCENARIOS] = 4; // Combo Escape
    main::settings().comboTrainer.postHitstunEscape = main::kComboEscapeDodge;
    CHECK(ui::menuStep(menu, st, inRight));
    CHECK_EQ(static_cast<int>(main::kComboEscapeJump),
             static_cast<int>(main::settings().comboTrainer.postHitstunEscape));
    CHECK_EQ(static_cast<int>(cpu::kGroundShortHop),
             static_cast<int>(main::settings().cpu.options.counterGround));
    CHECK_EQ(static_cast<int>(cpu::kAirJumpAway),
             static_cast<int>(main::settings().cpu.options.counterAir));

    st.cursor[ui::pages::P_SCENARIOS] = 9; // Reset Target
    main::settings().comboTrainer.resetTarget = main::kComboResetBoth;
    CHECK(ui::menuStep(menu, st, inRight));
    CHECK_EQ(static_cast<int>(main::kComboResetCpuOnly),
             static_cast<int>(main::settings().comboTrainer.resetTarget));
    CHECK(ui::menuStep(menu, st, inRight));
    CHECK_EQ(static_cast<int>(main::kComboResetSavestate),
             static_cast<int>(main::settings().comboTrainer.resetTarget));

    sm->preset = ui::pages::kPresetOff;
    main::setExtraHooks(NULL);
    storage::detach();
}

TEST(lab_menu, minimal_alt_press_footer_and_curated_damage_reset_a)
{
    bootLab();
    main::setExtraHooks(&kNoHooks);
    const ui::MenuDef& menu = ui::labMenu();
    ui::MenuState st;
    ui::menuReset(menu, st);

    // 1. General Lab Start-opened menu omits X: Reset, Y: Reset Page, and Z: Brawl Training from footer
    //    even when values are mutated (all resets live as explicit confirmed rows).
    st.openStart = true;
    st.railFocus = false;
    st.controllerType = gfPadType::GCC;
    main::settings().general.playerPercent = 42;
    st.cursor[ui::pages::P_GENERAL] = 0; // P1 Damage
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(menuCanvasDrewInFooter("Reset 0%"));
    CHECK(!menuCanvasDrewInFooter("Reset"));
    CHECK(!menuCanvasDrewInFooter("Reset Page"));
    CHECK(!menuCanvasDrewInFooter("Brawl Training"));
    CHECK(menuCanvasDrew("Brawl Training")); // Still accessible as a Left Rail utility row

    // 2. Curated Damage rows (Combo Lab CPU Damage, Edgeguard CPU Damage, SDI P1 Damage) support [A] Reset 0%.
    ui::MenuInput inA = {0, 0, 0, 0, true, false, false, false};
    CHECK(extra::curatedMenuInstall(extra::kCurModeComboLab, NULL));
    const ui::MenuDef& curMenu = ui::labMenu();
    ui::menuReset(curMenu, st);
    st.openStart = true;
    st.railFocus = false;
    st.stack[0] = extra::kCurPageMain;
    st.cursor[extra::kCurPageMain] = 0; // Combo Lab CPU Damage
    main::settings().cpu.percent = 77;
    host::canvas::clear();
    ui::menuDraw(curMenu, st);
    CHECK(menuCanvasDrew("Reset 0%"));
    CHECK(menuCanvasDrew("Reset Rep"));
    CHECK(!menuCanvasDrew("Reset"));
    CHECK(!menuCanvasDrew("Reset Page"));
    CHECK(ui::menuStep(curMenu, st, inA));
    CHECK_EQ(0, static_cast<int>(main::settings().cpu.percent));

    CHECK(extra::curatedMenuInstall(extra::kCurModeSdi, NULL));
    ui::menuReset(curMenu, st);
    st.openStart = true;
    st.railFocus = false;
    st.depth = 0;
    st.stack[0] = extra::kCurPageMain;
    st.cursor[extra::kCurPageMain] = 2; // SDI Tab 0: P1 Damage
    main::settings().general.playerPercent = 65;
    host::canvas::clear();
    ui::menuDraw(curMenu, st);
    CHECK(menuCanvasDrew("Reset 0%"));
    CHECK(ui::menuStep(curMenu, st, inA));
    CHECK_EQ(0, static_cast<int>(main::settings().general.playerPercent));

    CHECK(extra::curatedMenuUninstall());
    main::setExtraHooks(NULL);
    storage::detach();
}

TEST(menu, a_cycles_and_wraps_choices_skipping_unavailable_and_dropped_while_lr_clamps)
{
    open();
    down(2);
    CHECK_EQ(kRowChoice, cursor());
    CHECK_EQ(0, value(kRowChoice));

    // A steps forward past unavailable choices (Medium, Fast) and wraps back to 0.
    host::log::clear();
    press(0, 0, 0, 0, true, false);
    CHECK_EQ(3, value(kRowChoice)); // Slow -> Full
    CHECK_EQ(1, s_changes);
    CHECK_EQ(1, sounds(game::kSoundMove));

    press(0, 0, 0, 0, true, false);
    CHECK_EQ(0, value(kRowChoice)); // Full -> Slow (wraps)
    CHECK_EQ(2, s_changes);
    CHECK_EQ(2, sounds(game::kSoundMove));

    // Left/Right still clamp without wrapping.
    left();
    CHECK_EQ(0, value(kRowChoice));
    right();
    CHECK_EQ(3, value(kRowChoice));
    right();
    CHECK_EQ(3, value(kRowChoice));
    CHECK_EQ(3, s_changes);

    // Choice where every other value is unavailable: A is a silent no-op.
    down();
    CHECK_EQ(kRowEnds, cursor());
    host::log::clear();
    int beforeChanges = s_changes;
    press(0, 0, 0, 0, true, false);
    CHECK_EQ(1, value(kRowEnds));
    CHECK_EQ(beforeChanges, s_changes);
    CHECK_EQ(0, sounds(game::kSoundMove));

    // Unavailable choices: A skips unavailable entries and wraps back to 0 while Right clamps.
    static u8 s_skipValues[2];
    struct SkipVals {
        static u8* ptr() { return s_skipValues; }
    };
    static const char* const kSkipLabels[] = {"A", TM_UNAVAILABLE_LABEL "B", "C", TM_UNAVAILABLE_LABEL "D"};
    static const ui::Option kSkipRows[] = {
        {ui::kKindChoice, 0, 0, 0, 3, 2, 0, "Skip", "", kSkipLabels, NULL, NULL},
    };
    static const ui::Page kSkipPage = {"Skip", kSkipRows, 1, {0, 0, 0}};
    static const ui::Page* const kSkipPages[] = {&kSkipPage};
    static const ui::MenuDef kSkipDef = {kSkipPages, 1, SkipVals::ptr};

    ui::MenuState dState;
    ui::g_menuQuiet = false;
    s_skipValues[0] = 0;
    ui::menuReset(kSkipDef, dState);
    ui::MenuInput inA = {0, 0, 0, 0, true, false};
    ui::MenuInput inRight = {0, 0, 0, 1, false, false};
    host::log::clear();
    ui::menuStep(kSkipDef, dState, inA);
    CHECK_EQ(2, static_cast<int>(s_skipValues[0])); // A -> C, skipping unavailable B
    ui::menuStep(kSkipDef, dState, inA);
    CHECK_EQ(0, static_cast<int>(s_skipValues[0])); // C -> A, skipping unavailable D and wrapping
    CHECK_EQ(2, sounds(game::kSoundMove));
    ui::menuStep(kSkipDef, dState, inRight);
    CHECK_EQ(2, static_cast<int>(s_skipValues[0]));
    ui::menuStep(kSkipDef, dState, inRight);
    CHECK_EQ(2, static_cast<int>(s_skipValues[0])); // Right clamps at C
}

TEST(lab_menu, footer_honesty_for_rail_close_choice_cycle_and_noop_rows)
{
    bootLab();
    main::setExtraHooks(&kNoHooks);
    const ui::MenuDef& menu = ui::labMenu();
    ui::MenuState st;
    ui::menuReset(menu, st);
    main::settings().controls.menuStyle = main::kMenuStyleRail;
    st.openStart = true;

    // 1. Left-rail B shows "Close" even in Start-open mode (matching lab.cpp close rule).
    st.railFocus = true;
    st.railCursor = 0;
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(menuCanvasDrew("B"));
    CHECK(menuCanvasDrew("Close"));

    // 2. kKindChoice (Game Speed on Lab) advertises [A] Cycle.
    st.railFocus = false;
    st.stack[0] = ui::pages::P_GENERAL;
    st.cursor[ui::pages::P_GENERAL] = 5; // Game Speed (kKindChoice)
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(menuCanvasDrew("A"));
    CHECK(menuCanvasDrew("Cycle"));
    CHECK(!menuCanvasDrew("Select"));

    // 3. Non-damage kKindInt (Savestates > Random % on State Load, row 6) hides [A].
    const u8 ssPath[] = {ui::pages::P_GENERAL, ui::pages::P_SAVESTATES};
    REQUIRE(ui::menuJump(menu, st, ssPath, 2));
    st.cursor[ui::pages::P_SAVESTATES] = 6; // Random % on State Load (kKindInt, non-damage)
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(!menuCanvasDrew("A"));
    CHECK(!menuCanvasDrew("Select"));
    CHECK(!menuCanvasDrew("Cycle"));

    // 4. Damage kKindInt (P1 Damage, row 0) advertises [A] Reset 0%.
    const u8 genPath[] = {ui::pages::P_GENERAL};
    REQUIRE(ui::menuJump(menu, st, genPath, 1));
    st.cursor[ui::pages::P_GENERAL] = 0; // P1 Damage
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(menuCanvasDrew("A"));
    CHECK(menuCanvasDrew("Reset 0%"));

    main::setExtraHooks(NULL);
    storage::detach();
}

namespace {
    bool rowPillIsGreen(int visRow, bool subpage = false)
    {
        float yTop = (subpage ? ui::style::kRailSubRowTop : ui::style::kRailRowTop) + visRow * ui::style::kLabRowPitch;
        for (int i = 0; i < host::canvas::rects(); i++)
        {
            const host::canvas::Rect& r = host::canvas::rect(i);
            if (r.color == ui::style::kLabPillOnTop && r.x >= ui::style::kRailPillLeft - 2.0f
                && r.y >= yTop && r.y <= yTop + ui::style::kLabRowH)
            {
                return true;
            }
        }
        return false;
    }

    bool hasOverrideDotAt(float x43, float cy)
    {
        for (int i = 0; i < host::canvas::rects(); i++)
        {
            const host::canvas::Rect& r = host::canvas::rect(i);
            if (r.width >= 3.5f && r.width <= 5.5f && r.height >= 3.5f && r.height <= 5.5f)
            {
                float rcx = r.x + r.width * 0.5f;
                float rcy = r.y + r.height * 0.5f;
                if (rcx >= x43 - 1.0f && rcx <= x43 + 1.0f && rcy >= cy - 1.0f && rcy <= cy + 1.0f)
                {
                    return true;
                }
            }
        }
        return false;
    }
}

TEST(lab_menu, active_override_highlights_x_reset_gating_and_parent_override_dots)
{
    bootLab();
    main::setExtraHooks(&kNoHooks);
    const ui::MenuDef& menu = ui::labMenu();
    ui::MenuState st;
    ui::menuReset(menu, st);
    main::settings().controls.menuStyle = main::kMenuStyleRail;

    // 1. Lab page (P_GENERAL):
    //    - P1 Infinite Shield (row 3): default Until Hit -> highlighted active aid; Off -> neutral.
    //    - Game Speed (row 5): 1x -> neutral; != 1x -> highlighted.
    //    - Move Staling (row 6): vanilla On -> neutral; Off -> highlighted.
    st.railFocus = false;
    st.stack[0] = ui::pages::P_GENERAL;
    st.cursor[ui::pages::P_GENERAL] = 0;
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(rowPillIsGreen(3));  // P1 Infinite Shield = Until Hit (active aid default)
    CHECK(!rowPillIsGreen(5)); // Game Speed = 1x (vanilla)
    CHECK(!rowPillIsGreen(6)); // Move Staling = On (vanilla)

    main::settings().general.playerInfiniteShields = cpu::kShieldsOff;
    main::settings().general.gameSpeed = 2;
    main::settings().general.moveStaling = 0;
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(!rowPillIsGreen(3)); // P1 Infinite Shield = Off (neutral)
    CHECK(rowPillIsGreen(5));  // Game Speed != 1x (highlighted)
    CHECK(rowPillIsGreen(6));  // Move Staling = Off (deviation from vanilla)

    // 2. X: Reset hotkey is removed from footer even when val != o.def.
    st.cursor[ui::pages::P_GENERAL] = 5; // Game Speed = 2 (!= def 0)
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(!menuCanvasDrewInFooter("Reset"));

    main::settings().general.gameSpeed = 0;
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(!menuCanvasDrewInFooter("Reset"));

    // 3. OSDs page: pure popup controls stay neutral at default; Max OSDs (row 8) highlights when mutated.
    const u8 osdPath[] = {ui::pages::P_OSD_MENU};
    REQUIRE(ui::menuJump(menu, st, osdPath, 1));
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(!rowPillIsGreen(2)); // Timing OSDs = All (default neutral)
    CHECK(!rowPillIsGreen(3)); // Show CPU OSDs = Off (default neutral)
    CHECK(rowPillIsGreen(4));  // Drill Auto OSDs = On (active aid highlighted)
    main::settings().osd.suggestedOsds = 0;
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(!rowPillIsGreen(4)); // Drill Auto OSDs = Off (neutral)
    main::settings().osd.suggestedOsds = 1;
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(!rowPillIsGreen(5)); // OSD Stacking = Pinned (default neutral)
    CHECK(!rowPillIsGreen(6)); // OSD Position = Sides (default)
    CHECK(!rowPillIsGreen(7)); // OSD Style = Smoked (default)
    CHECK(!rowPillIsGreen(8)); // Max OSDs = 3 (default)

    main::settings().osd.wavedash = 0;
    main::settings().osd.lCancel = 1;
    main::settings().osd.maxMessages = 6;
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(rowPillIsGreen(8));  // Max OSDs = 6 (!= def 3)

    const u8 osdIndivPath[] = {ui::pages::P_OSD_MENU, ui::pages::P_OSD_INDIVIDUAL};
    REQUIRE(ui::menuJump(menu, st, osdIndivPath, 2));
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(!rowPillIsGreen(0, true)); // Wavedash = Off (neutral)
    CHECK(rowPillIsGreen(1, true));  // L-Cancel = On (active)

    // 4. Zero override dots on Category Rail, Top Tabs, or kKindMenu submenu rows
    //    (submenu state is communicated via summaries and emerald option pills, not dots).
    main::resetSettings();
    const u8 dispPath[] = {ui::pages::P_DISPLAY};
    REQUIRE(ui::menuJump(menu, st, dispPath, 1));
    host::canvas::clear();
    ui::menuDraw(menu, st);
    float dispRailY = ui::style::kRailItemTop + 4 * ui::style::kRailItemPitch + ui::style::kRailItemH * 0.5f;
    float recRailY = ui::style::kRailItemTop + 3 * ui::style::kRailItemPitch + ui::style::kRailItemH * 0.5f;
    float p1OvRowY = ui::style::kRailRowTop + 5 * ui::style::kLabRowPitch + ui::style::kLabRowH * 0.5f;
    CHECK(!hasOverrideDotAt(166.0f, dispRailY));
    CHECK(!hasOverrideDotAt(166.0f, recRailY));
    CHECK(!hasOverrideDotAt(ui::style::kRailHlRight - 26.0f, p1OvRowY));

    main::settings().overlay[main::kSideHuman].groups[0] = 2; // Actionable = Green
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(!hasOverrideDotAt(166.0f, dispRailY));
    CHECK(!hasOverrideDotAt(ui::style::kRailHlRight - 26.0f, p1OvRowY));

    main::settings().controls.menuStyle = main::kMenuStyleTabs;
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(!hasOverrideDotAt(409.5f, 41.0f));

    // 5. Fighter Swap (P_FIGHTER_SWAP) never triggers a false Stage & Cast override dot or green pills.
    static const char* const kSwapRoster[2] = {"Mario", "Fox"};
    main::setFighterSwapLabels(kSwapRoster, 1);
    main::setFighterSwapCostumeMax(0, 5);
    main::settings().controls.menuStyle = main::kMenuStyleRail;
    ui::menuReset(menu, st);
    ui::pages::FighterSwapMenuState* fsw = ui::pages::fighterSwapMenuState();
    fsw->p1Fighter = 1;
    fsw->p1Costume = 2;
    fsw->cpuFighter = 1;
    host::canvas::clear();
    ui::menuDraw(menu, st);
    float stageRailY = ui::style::kRailItemTop + 6 * ui::style::kRailItemPitch + ui::style::kRailItemH * 0.5f;
    CHECK(!hasOverrideDotAt(166.0f, stageRailY));
    const u8 swapPath[] = {ui::pages::P_FIGHTER_SWAP};
    st.stack[0] = ui::pages::P_STAGE_CAST;
    st.category = 6;
    st.stack[1] = swapPath[0];
    st.depth = 1;
    st.cursor[ui::pages::P_FIGHTER_SWAP] = 0;
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(!rowPillIsGreen(0, true));
    CHECK(!rowPillIsGreen(1, true));
    main::setFighterSwapLabels(NULL, -1);

    // 6. Custom Pools (P_COUNTER_POOL) highlights active On toggles uniformly (not Off toggles).
    main::settings().cpu.options.counterGround = cpu::kGroundCustomPool;
    main::settings().cpu.options.counterAir = cpu::kAirCustomPool;
    main::settings().cpu.options.counterShield = cpu::kShieldCustomPool;
    const u8 poolPath[] = {ui::pages::P_CPU, ui::pages::P_CPU_COUNTERS, ui::pages::P_COUNTER_POOL};
    REQUIRE(ui::menuJump(menu, st, poolPath, 3));
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(!rowPillIsGreen(3, true)); // Do Nothing = Off (row 3)
    CHECK(rowPillIsGreen(4, true));  // Spotdodge = On (row 4, default 1)
    CHECK(!rowPillIsGreen(7, true)); // Up B = Off (row 7, default 0)

    // 7. Movement FX (vis row 3) and Ledgedash HUD (vis row 5 when Movement FX Off) inside Overlays & Bars.
    main::resetSettings();
    st.stack[0] = ui::pages::P_DISPLAY;
    st.category = 3;
    st.stack[1] = ui::pages::P_HUD_OVERLAYS;
    st.depth = 1;
    st.cursor[ui::pages::P_HUD_OVERLAYS] = 6;
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(!rowPillIsGreen(3, true)); // Movement FX = Off (default)
    CHECK(!rowPillIsGreen(5, true)); // Ledgedash HUD = Off (vis row 5 when Effect Style hidden)
    main::settings().osd.movementFx = main::kMovementFxWavedash;
    main::settings().general.ledgeHud = 1;
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(rowPillIsGreen(3, true)); // Movement FX = Perfect Wavedash (active aid)
    CHECK(rowPillIsGreen(6, true)); // Ledgedash HUD = On (vis row 6 when Effect Style shown)
    CHECK(rowPillIsGreen(7, true)); // Show Summary = On
    main::settings().osd.movementFx = main::kMovementFxOff;
    main::settings().general.ledgeHud = 0;
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(!hasOverrideDotAt(166.0f, dispRailY));

    // 7b. Unified Display > DI Display stays neutral on Off and highlights on Live DI / opt-in guides.
    main::resetSettings();
    main::settings().general.diDisplay = 0;
    REQUIRE(ui::menuJump(menu, st, dispPath, 1));
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(!rowPillIsGreen(1)); // DI Display = Off (vis row 1 right under Hitboxes when Hitboxes Off)
    main::settings().general.diDisplay = 1;
    main::settings().display.diVectorMode = main::kDiGuideOff;
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(rowPillIsGreen(1)); // DI Display = Live DI

    // 8. CPU Trajectory DI (inline row 4 on P_CPU): active DI (Random/In) highlights; None is neutral; no X: Reset footer badge.
    main::resetSettings();
    st.stack[0] = ui::pages::P_CPU;
    st.category = 2;
    st.depth = 0;
    st.cursor[ui::pages::P_CPU] = 4;
    st.controllerType = gfPadType::GCC;
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(rowPillIsGreen(4)); // DI = Random (active DI)
    CHECK(!menuCanvasDrewInFooter("Reset"));

    main::settings().cpu.options.tdi = tm::cpu::kTdiNone;
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(!rowPillIsGreen(4)); // DI = None (no DI)
    CHECK(!menuCanvasDrewInFooter("Reset"));

    main::settings().cpu.options.tdi = tm::cpu::kTdiInwards;
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(rowPillIsGreen(4)); // DI = In (active DI)
    CHECK(!menuCanvasDrewInFooter("Reset"));

    main::setExtraHooks(NULL);
    storage::detach();
}

TEST(lab_menu, scissor_highlight_lens_instant_edit_snap_and_smooth_scroll)
{
    bootLab();
    main::setExtraHooks(&kNoHooks);
    const ui::MenuDef& menu = ui::labMenu();
    ui::MenuState st;
    ui::menuReset(menu, st);
    main::settings().controls.menuStyle = main::kMenuStyleRail;
    st.railFocus = false;

    // 1. Settled rest parity: 0 scissor pushes, balanced depth 0.
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK_EQ(0, host::canvas::scissorPushes());
    CHECK_EQ(0, host::canvas::scissorDepth());

    // 2. Vertical cursor move enters hardware scissor highlight lens mid-glide, then settles cleanly.
    ui::MenuInput inDown = {0, 1, 0, 0, false, false, false, false};
    ui::MenuInput inRight = {0, 0, 0, 1, false, false, false, false};
    ui::menuStep(menu, st, inDown);
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(host::canvas::scissorPushes() >= 1);
    CHECK_EQ(0, host::canvas::scissorDepth());
    for (int f = 0; f < 10; f++)
    {
        host::canvas::clear();
        ui::menuDraw(menu, st);
    }
    CHECK_EQ(0, host::canvas::scissorPushes());
    CHECK_EQ(0, host::canvas::scissorDepth());

    // 3. Instant-edit snap: pressing Right mid-glide snaps barY immediately (0 scissor pushes).
    ui::menuStep(menu, st, inDown); // row 2 (Savestates)
    ui::menuStep(menu, st, inDown); // row 3 (P1 Infinite Shield)
    ui::menuStep(menu, st, inRight); // adjust mid-glide -> snap
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK_EQ(0, host::canvas::scissorPushes());
    CHECK_EQ(0, host::canvas::scissorDepth());

    // 4. Left rail vertical glide uses scissor highlight lens and restores scissor depth cleanly.
    st.railFocus = true;
    st.railCursor = 0;
    host::canvas::clear();
    ui::menuDraw(menu, st); // settle on rail item 0
    CHECK_EQ(0, host::canvas::scissorPushes());
    ui::menuStep(menu, st, inDown); // rail 0 -> 1
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(host::canvas::scissorPushes() >= 1);
    CHECK_EQ(0, host::canvas::scissorDepth());

    // 5. Smooth 60fps list scroll on scrollable subpage (Individual OSDs, 21 rows, 9 visible): nested list + lens scissors.
    const u8 osdIndivPath[] = {ui::pages::P_OSD_MENU, ui::pages::P_OSD_INDIVIDUAL};
    REQUIRE(ui::menuJump(menu, st, osdIndivPath, 2));
    for (int i = 0; i < 7; i++)
    {
        ui::menuStep(menu, st, inDown);
    }
    for (int f = 0; f < 10; f++)
    {
        host::canvas::clear();
        ui::menuDraw(menu, st);
    }
    CHECK_EQ(0, static_cast<int>(st.scroll[ui::pages::P_OSD_INDIVIDUAL]));
    CHECK_EQ(0, host::canvas::scissorPushes());
    ui::menuStep(menu, st, inDown); // crosses kScrollMargin -> scroll 0 -> 1
    CHECK_EQ(1, static_cast<int>(st.scroll[ui::pages::P_OSD_INDIVIDUAL]));
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(host::canvas::scissorPushes() >= 2);
    CHECK_EQ(0, host::canvas::scissorDepth());
    for (int f = 0; f < 10; f++)
    {
        host::canvas::clear();
        ui::menuDraw(menu, st);
    }
    CHECK_EQ(0, host::canvas::scissorPushes());

    main::setExtraHooks(NULL);
    storage::detach();
}

namespace {
    int s_streamBScenarioCalls = 0;
    int s_streamBLastScenarioCall = -1;
    void recordScenarioCall(int call)
    {
        s_streamBScenarioCalls++;
        s_streamBLastScenarioCall = call;
    }

    const char* testSummaryHook(u8 pageId, char* buf, u32 cap)
    {
        if (buf == NULL || cap == 0u)
        {
            return NULL;
        }
        buf[0] = '\0';
        if (pageId == ui::pages::P_HUD_OVERLAYS)
        {
            snprintf(buf, cap, "TEST-SUM");
            return buf;
        }
        return NULL;
    }
}

TEST(lab_menu, stream_b_custom_osd_slots_contextual_drills_depth2_and_summary_hook)
{
    bootLab();
    main::ExtraHooks hooks = kNoHooks;
    hooks.scenarioCall = recordScenarioCall;
    main::setExtraHooks(&hooks);
    const ui::MenuDef& menu = ui::labMenu();
    ui::MenuState st;
    ui::menuReset(menu, st);

    // 1. OSD Style & Timing OSDs on P_OSD_MENU (OSD Style = row 8, Timing OSDs = row 3 kKindChoice|kFlagBit).
    const u8 osdPath[] = {ui::pages::P_OSD_MENU};
    REQUIRE(ui::menuJump(menu, st, osdPath, 1));
    ui::MenuInput inA = {0, 0, 0, 0, true, false, false, false};
    ui::MenuInput inRight = {0, 0, 0, 1, false, false, false, false};
    ui::MenuInput inLeft = {0, 0, 1, 0, false, false, false, false};
    st.cursor[ui::pages::P_OSD_MENU] = 8; // OSD Style (default Smoked = 1)
    CHECK_EQ(static_cast<int>(main::kOsdStyleSmoked), static_cast<int>(main::settings().osd.bgAlpha));
    CHECK(ui::menuStep(menu, st, inLeft));
    CHECK_EQ(static_cast<int>(main::kOsdStyleBare), static_cast<int>(main::settings().osd.bgAlpha));
    CHECK(ui::menuStep(menu, st, inRight));
    CHECK(ui::menuStep(menu, st, inRight));
    CHECK_EQ(static_cast<int>(main::kOsdStyleSolid), static_cast<int>(main::settings().osd.bgAlpha));
    // Timing OSDs (row 3, kKindChoice | kFlagBit with min == kOsdFlagMissesOnly) toggles bit 0x02 cleanly.
    st.cursor[ui::pages::P_OSD_MENU] = 3;
    CHECK_EQ(0, static_cast<int>(main::settings().osdPresets.flags & main::kOsdFlagMissesOnly));
    CHECK(ui::menuStep(menu, st, inRight));
    CHECK_EQ(static_cast<int>(main::kOsdFlagMissesOnly),
             static_cast<int>(main::settings().osdPresets.flags & main::kOsdFlagMissesOnly));
    CHECK(ui::menuStep(menu, st, inLeft));
    CHECK_EQ(0, static_cast<int>(main::settings().osdPresets.flags & main::kOsdFlagMissesOnly));
    // OSD Stacking (row 6, kKindChoice | kFlagBit with min == kOsdFlagRolling) toggles Pinned <-> Rolling cleanly.
    st.cursor[ui::pages::P_OSD_MENU] = 6;
    CHECK_EQ(0, static_cast<int>(main::settings().osdPresets.flags & main::kOsdFlagRolling));
    CHECK(ui::menuStep(menu, st, inRight));
    CHECK_EQ(static_cast<int>(main::kOsdFlagRolling),
             static_cast<int>(main::settings().osdPresets.flags & main::kOsdFlagRolling));
    CHECK(ui::menuStep(menu, st, inLeft));
    CHECK_EQ(0, static_cast<int>(main::settings().osdPresets.flags & main::kOsdFlagRolling));

    // 2. Depth <= 2 check across every reachable page from the 7 top-level categories.
    for (int cat = 0; cat < menu.categoryCount; cat++)
    {
        const ui::Page& top = *menu.pages[menu.categoryPages[cat]];
        for (int r = 0; r < top.count; r++)
        {
            if (top.options[r].kind != ui::kKindMenu) continue;
            const ui::Page& d1 = *menu.pages[top.options[r].max];
            for (int r1 = 0; r1 < d1.count; r1++)
            {
                if (d1.options[r1].kind != ui::kKindMenu) continue;
                const ui::Page& d2 = *menu.pages[d1.options[r1].max];
                for (int r2 = 0; r2 < d2.count; r2++)
                {
                    CHECK(d2.options[r2].kind != ui::kKindMenu);
                }
            }
        }
    }

    // 3. Reset / Exit hooks on internal backing page P_SCENARIOS (Float/DJC shortcut removed).
    s_streamBScenarioCalls = 0;
    s_streamBLastScenarioCall = -1;
    st.railFocus = false;
    st.depth = 0;
    st.stack[0] = ui::pages::P_SCENARIOS;
    ui::pages::scenarioMenuState()->preset = ui::pages::kPresetShieldPressure;
    st.cursor[ui::pages::P_SCENARIOS] = 44;
    CHECK(ui::menuStep(menu, st, inA));
    CHECK_EQ(static_cast<int>(main::kScenarioResetScenarioSettings), s_streamBLastScenarioCall);
    ui::pages::scenarioMenuState()->preset = ui::pages::kPresetOff;
    ui::pages::practiceMenuState()->activeDrill = 1;
    st.cursor[ui::pages::P_SCENARIOS] = 56;
    CHECK(ui::menuStep(menu, st, inA));
    CHECK_EQ(static_cast<int>(main::kScenarioResetDrillSettings), s_streamBLastScenarioCall);
    st.cursor[ui::pages::P_SCENARIOS] = 57;
    CHECK(ui::menuStep(menu, st, inA));
    CHECK_EQ(static_cast<int>(main::kScenarioStopDrill), s_streamBLastScenarioCall);
    ui::pages::practiceMenuState()->activeDrill = 0;

    // 4. Live right-aligned submenuSummary hook renders text when present, and never fails when left aligned/blank.
    main::ExtraHooks sumHooks = hooks;
    sumHooks.submenuSummary = testSummaryHook;
    main::setExtraHooks(&sumHooks);
    const u8 dispPath[] = {ui::pages::P_DISPLAY};
    REQUIRE(ui::menuJump(menu, st, dispPath, 1));
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(menuCanvasDrew("TEST-SUM"));

    main::setExtraHooks(NULL);
    storage::detach();
}

TEST(menu_summaries, real_extra_submenu_summaries_fit_and_track_state)
{
    bootLab();
    char buf[20];
    CHECK(extra::menuSubmenuSummary(ui::pages::P_CONTROLS, NULL, sizeof(buf)) == NULL);
    CHECK(extra::menuSubmenuSummary(ui::pages::P_CONTROLS, buf, 0u) == NULL);

    // Default state summaries.
    const u8 defaultPages[] = {
        ui::pages::P_CONTROLS,         ui::pages::P_COMBO_METERS,   ui::pages::P_HUD_OVERLAYS,
        ui::pages::P_DEBUG,            ui::pages::P_OSD_INDIVIDUAL, ui::pages::P_CPU_COUNTERS,
        ui::pages::P_TECH,             ui::pages::P_TECH_WEIGHTS,   ui::pages::P_COUNTER_POOL,
        ui::pages::P_ADVANCED_COUNTER, ui::pages::P_SLOTS,          ui::pages::P_OLIMAR,
        ui::pages::P_LAB_ITEMS
    };
    for (u32 i = 0; i < sizeof(defaultPages) / sizeof(defaultPages[0]); i++)
    {
        const char* s = extra::menuSubmenuSummary(defaultPages[i], buf, sizeof(buf));
        REQUIRE(s != NULL);
        CHECK(s[0] != '\0');
        CHECK(strlen(s) <= 15u);
    }
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_DEBUG, buf, sizeof(buf)), "Off") == 0);
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_TECH_WEIGHTS, buf, sizeof(buf)), "Default") == 0);
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_COMBO_METERS, buf, sizeof(buf)), "All Off") == 0);
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_OLIMAR, buf, sizeof(buf)), "Default") == 0);
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_LAB_ITEMS, buf, sizeof(buf)), "Default") == 0);

    // P_COUNTER_POOL: multi-category Lab shows "N Active" / "None"; single-category primed mixes show "N Moves" / "1 Move" / "None".
    ui::pages::clearPoolCategoryPrime(0xFFu);
    memset(main::settings().cpuTables.poolBits, 0, sizeof(main::settings().cpuTables.poolBits));
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_COUNTER_POOL, buf, sizeof(buf)), "None") == 0);
    main::settings().cpuTables.poolBits[cpu::kListGround][0] = 0x03u; // 2 ground
    main::settings().cpuTables.poolBits[cpu::kListAir][0] = 0x01u;    // 1 air
    main::settings().cpuTables.poolBits[cpu::kListShield][0] = 0x1Fu; // 5 shield
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_COUNTER_POOL, buf, sizeof(buf)), "8 Active") == 0);
    ui::pages::primePoolCategory(cpu::kListShield);
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_COUNTER_POOL, buf, sizeof(buf)), "5 Moves") == 0);
    main::settings().cpuTables.poolBits[cpu::kListShield][0] = 0x01u;
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_COUNTER_POOL, buf, sizeof(buf)), "1 Move") == 0);
    main::settings().cpuTables.poolBits[cpu::kListShield][0] = 0x00u;
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_COUNTER_POOL, buf, sizeof(buf)), "None") == 0);
    ui::pages::clearPoolCategoryPrime(0xFFu);
    extra::menuDescAttach();
    CHECK(strcmp(extra::optionDesc(ui::pages::P_CPU_COUNTERS, 6), "Edit moves for Ground, Air, and Shield mixes.") == 0);
    extra::menuDescDetach();

    // P_LAB_ITEMS tracks explicit item choice, infinite fuse, and Start Holding Item cleanly.
    main::settings().stageOptions.labItemChoice = main::kLabItemSnakeGrenade;
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_LAB_ITEMS, buf, sizeof(buf)), "Snake Grenade") == 0);
    main::settings().stageOptions.labItemChoice = main::kLabItemAuto;
    main::settings().stageOptions.labItemFuse = main::kLabItemFuseInfinite;
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_LAB_ITEMS, buf, sizeof(buf)), "Infinite Fuse") == 0);
    main::settings().stageOptions.labItemFuse = main::kLabItemFuseNormal;
    main::settings().fighterKits.startHoldingItem = 1;
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_LAB_ITEMS, buf, sizeof(buf)), "Start Hold") == 0);
    main::settings().fighterKits.startHoldingItem = 0;

    // P_DEBUG tracks hidden models/stage/FX cleanly alongside hitbox/collision tools.
    main::settings().display.stageModel = 0;
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_DEBUG, buf, sizeof(buf)), "Active") == 0);
    main::settings().display.stageModel = 1;

    // P_OLIMAR detects Pull Pool / Maturity / Start Lineup overrides when D-Pad mode is Off.
    main::settings().fighterMechanics.olimarPullAndWhistle = 0x1E;
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_OLIMAR, buf, sizeof(buf)), "Custom") == 0);
    main::settings().fighterMechanics.olimarPullAndWhistle = main::kOlimarPullPoolAll;
    main::settings().fighterMechanics.olimarMaturity = main::kPikminFlower;
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_OLIMAR, buf, sizeof(buf)), "Custom") == 0);
    main::settings().fighterMechanics.olimarMaturity = 0;
    main::settings().fighterMechanics.olimarStartLineup = 1;
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_OLIMAR, buf, sizeof(buf)), "Custom") == 0);
    main::settings().fighterMechanics.olimarStartLineup = 0;
    extra::olimarSetSlotMaturityRaw(main::settings().fighterMechanics, 0, main::kPikminFlower);
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_OLIMAR, buf, sizeof(buf)), "Custom") == 0);
    extra::olimarSetSlotMaturityRaw(main::settings().fighterMechanics, 0, main::kPikminMaturityDefault);
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_OLIMAR, buf, sizeof(buf)), "Default") == 0);

    // Overrides reflect live state accurately.
    main::settings().controls.menuStyle = main::kMenuStyleTabs;
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_CONTROLS, buf, sizeof(buf)), "Top Tabs") == 0);
    // Parent Display fields (hitboxes / diVectorMode) must NOT affect P_DEBUG (Debug & Collision).
    main::settings().display.hitboxes = 3;
    main::settings().display.diVectorMode = main::kDiGuideSurvival;
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_DEBUG, buf, sizeof(buf)), "Off") == 0);
    main::settings().display.hitboxes = 0;
    main::settings().display.diVectorMode = main::kDiGuideOff;
    main::settings().display.heatmap = 1;
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_DEBUG, buf, sizeof(buf)), "Heatmap") == 0);
    main::settings().display.grabVisualizer = 1;
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_DEBUG, buf, sizeof(buf)), "2 Active") == 0);
    main::settings().display.heatmap = 0;
    main::settings().display.grabVisualizer = 0;
    // Info display belongs to P_DEBUG, not P_HUD_OVERLAYS.
    main::settings().general.ledgeHud = 0;
    main::settings().info[0].rows[0] = 1;
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_HUD_OVERLAYS, buf, sizeof(buf)), "All Off") == 0);
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_DEBUG, buf, sizeof(buf)), "Info HUD") == 0);
    main::settings().info[0].rows[0] = 0;
    main::settings().general.ledgeHud = 1;
    // P_TECH_WEIGHTS tracks missTechWait; P_TECH maps index 4 to "Miss" and tracks sub-options.
    main::settings().cpu.options.missTechWait = 20;
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_TECH_WEIGHTS, buf, sizeof(buf)), "Custom") == 0);
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_TECH, buf, sizeof(buf)), "Custom") == 0);
    main::settings().cpu.options.missTechWait = 0;
    main::settings().cpu.options.tech = cpu::kTechNone;
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_TECH, buf, sizeof(buf)), "Miss") == 0);
    main::settings().cpu.options.tech = cpu::kTechRandom;
    main::settings().techInvis.mode = 1;
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_TECH, buf, sizeof(buf)), "Invis") == 0);
    main::settings().techInvis.mode = 0;
    main::settings().cpu.options.techChance[0] = 50;
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_TECH_WEIGHTS, buf, sizeof(buf)), "Custom") == 0);
    main::settings().cpu.options.techChance[0] = 25;
    main::settings().display.heatmap = 0;
    main::settings().controls.menuStyle = main::kMenuStyleRail;
    storage::detach();
}

TEST(lab_menu, commit5_ux_flow_slide_recording_preview_and_drill_rail)
{
    bootLab();
    main::setExtraHooks(&kNoHooks);
    const ui::MenuDef& menu = ui::labMenu();
    ui::MenuState st;
    ui::menuReset(menu, st);

    // 1. Fresh open starts on Left Rail; A -> Lab pane -> B -> rail -> A back keeps already-visible rows settled (no replay).
    CHECK(st.railFocus);
    ui::MenuInput inA = {0, 0, 0, 0, true, false, false, false};
    ui::MenuInput inB = {0, 0, 0, 0, false, true, false, false};
    ui::menuStep(menu, st, inA); // rail -> Lab
    CHECK(!st.railFocus);
    ui::menuStep(menu, st, inB); // Lab -> rail
    CHECK(st.railFocus);
    ui::menuStep(menu, st, inA); // rail -> Lab (focus handoff without pane entrance replay)
    CHECK(!st.railFocus);
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK_EQ(0, host::canvas::scissorPushes());
    CHECK_EQ(0, host::canvas::scissorDepth());

    // Enter Controls > Reset Data -> depth 1, 7f slide; exit via B -> depth 0, 5f slide -> settles at rest.
    const u8 ctrlTopPath[] = {ui::pages::P_CONTROLS};
    REQUIRE(ui::menuJump(menu, st, ctrlTopPath, 1));
    st.cursor[ui::pages::P_CONTROLS] = 17; // Reset Data
    ui::menuStep(menu, st, inA);
    CHECK_EQ(1, static_cast<int>(st.depth));
    CHECK_EQ(ui::pages::P_RESET_DATA, ui::currentPage(st));
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(host::canvas::scissorPushes() >= 1);
    CHECK_EQ(0, host::canvas::scissorDepth());
    ui::menuStep(menu, st, inB);
    CHECK_EQ(0, static_cast<int>(st.depth));
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(host::canvas::scissorPushes() >= 1);
    for (int f = 0; f < 6; f++)
    {
        host::canvas::clear();
        ui::menuDraw(menu, st);
    }
    CHECK_EQ(0, host::canvas::scissorPushes());

    // 2. Recording before Save Positions: Zero-Lockout shows 4 base rows upfront
    //    (P1/CPU Slot appear once their mode is active); post-save rows stay hidden.
    host::fakes::recording().positions = false;
    host::fakes::recording().rows = false;
    const u8 recPath[] = {ui::pages::P_RECORDING};
    REQUIRE(ui::menuJump(menu, st, recPath, 1));
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(menuCanvasDrew("Save Positions"));
    CHECK(menuCanvasDrew("P1 Mode"));
    CHECK(!menuCanvasDrew("P1 Slot"));
    CHECK(menuCanvasDrew("CPU Mode"));
    CHECK(!menuCanvasDrew("CPU Slot"));
    CHECK(menuCanvasDrew("Record on First Input"));
    CHECK(!menuCanvasDrew("After Playback"));
    CHECK(!menuCanvasDrew("Slots"));
    main::settings().recording.hmnMode = 1; // Record -> P1 Slot appears
    main::settings().recording.cpuMode = 1; // Control -> CPU Slot stays hidden
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(menuCanvasDrew("P1 Slot"));
    CHECK(!menuCanvasDrew("CPU Slot"));
    main::settings().recording.cpuMode = 2; // Record -> CPU Slot appears
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(menuCanvasDrew("CPU Slot"));
    main::settings().recording.hmnMode = 0;
    main::settings().recording.cpuMode = 0;
    CHECK(strstr(extra::optionDesc(ui::pages::P_RECORDING, 0), "Save starting positions") != NULL);

    // 3. Internal backing page P_SCENARIOS hides Preset [0] when a drill is active.
    st.railFocus = false;
    st.depth = 0;
    st.stack[0] = ui::pages::P_SCENARIOS;
    st.cursor[ui::pages::P_SCENARIOS] = 0;
    ui::pages::practiceMenuState()->activeDrill = 17; // kDrillBreakTargets
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(!menuCanvasDrew("Preset"));
    CHECK(menuCanvasDrew("Reset Drill Settings"));

    ui::pages::practiceMenuState()->activeDrill = 5; // kDrillPowershield
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(!menuCanvasDrew("Preset"));
    CHECK(menuCanvasDrew("Attack Mode"));
    CHECK(menuCanvasDrew("Reset Drill Settings"));
    ui::pages::practiceMenuState()->activeDrill = 0;

    main::setExtraHooks(NULL);
    storage::detach();
}

TEST(lab_menu, scoped_drill_osds_auto_label_preset_and_reset)
{
    bootLab();
    main::ExtraHooks hooks;
    main::initExtraHooks(hooks);
    main::setExtraHooks(&hooks);

    const ui::MenuDef& menu = ui::labMenu();
    ui::MenuState st;
    ui::menuReset(menu, st);
    memset(ui::pages::practiceMenuState(), 0, sizeof(ui::pages::PracticeMenuState));
    memset(static_cast<void*>(ui::pages::scenarioMenuState()), 0, sizeof(ui::pages::ScenarioMenuState));

    // Home Lab starts with Wavedash = On only; Preset = Custom.
    main::settings().osd.wavedash = 1;
    main::settings().osd.preset = main::kOsdPresetCustom;
    main::settings().osd.suggestedOsds = 1;

    // Enter Shield Pressure scenario (suggests Shield Advantage + Act OoS).
    ui::pages::scenarioMenuState()->preset = ui::pages::kPresetShieldPressure;
    const u8 indPath[] = {ui::pages::P_OSD_MENU, ui::pages::P_OSD_INDIVIDUAL};
    REQUIRE(ui::menuJump(menu, st, indPath, 2));
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(menuCanvasDrew("Auto"));
    CHECK(menuCanvasDrew("Scenario OSDs - Lab unchanged"));

    // Toggling Act OoS (row 5) again restores it back to Auto while keeping L-Cancel On.
    ui::MenuInput inA = {0, 0, 0, 0, true, false, false, false};
    st.cursor[ui::pages::P_OSD_INDIVIDUAL] = 5;
    CHECK(ui::menuStep(menu, st, inA));
    CHECK_EQ(0, static_cast<int>(main::settings().osd.actOos));
    CHECK_EQ(static_cast<int>(ui::kOsdDispOff),
             static_cast<int>(ui::osdDisplayState(main::settings(), 0, ui::pages::kPresetShieldPressure, 3)));
    CHECK_EQ(static_cast<int>(ui::kOsdDispAuto),
             static_cast<int>(ui::osdDisplayState(main::settings(), 0, ui::pages::kPresetShieldPressure, 4)));

    // Toggle L-Cancel (row 1 -> bit 1, currently Off) -> adds it in Shield Pressure without touching Home Lab.
    st.cursor[ui::pages::P_OSD_INDIVIDUAL] = 1;
    CHECK(ui::menuStep(menu, st, inA));
    CHECK_EQ(0, static_cast<int>(main::settings().osd.lCancel));
    CHECK_EQ(static_cast<int>(ui::kOsdDispOn),
             static_cast<int>(ui::osdDisplayState(main::settings(), 0, ui::pages::kPresetShieldPressure, 1)));

    // Re-toggling Act OoS (row 5) restores ONLY Act OoS back to Auto while keeping L-Cancel On.
    st.cursor[ui::pages::P_OSD_INDIVIDUAL] = 5;
    CHECK(ui::menuStep(menu, st, inA));
    CHECK_EQ(static_cast<int>(ui::kOsdDispAuto),
             static_cast<int>(ui::osdDisplayState(main::settings(), 0, ui::pages::kPresetShieldPressure, 3)));
    CHECK_EQ(static_cast<int>(ui::kOsdDispOn),
             static_cast<int>(ui::osdDisplayState(main::settings(), 0, ui::pages::kPresetShieldPressure, 1)));

    // Cycling OSD Preset on P_OSD_MENU inside Shield Pressure leaves Home Lab completely untouched.
    const u8 osdPath[] = {ui::pages::P_OSD_MENU};
    REQUIRE(ui::menuJump(menu, st, osdPath, 1));
    st.cursor[ui::pages::P_OSD_MENU] = 0;
    ui::MenuInput inRight = {0, 0, 0, 1, false, false, false, false};
    CHECK(ui::menuStep(menu, st, inA)); // Custom (4) -> Off (0) via A wrap inside Shield Pressure only
    CHECK(ui::menuStep(menu, st, inRight)); // Off (0) -> Essentials (1) inside Shield Pressure only
    CHECK_EQ(static_cast<int>(main::kOsdPresetCustom), static_cast<int>(main::settings().osd.preset));
    CHECK_EQ(0, static_cast<int>(main::settings().osd.lCancel));
    CHECK_EQ(0x0003Fu, ui::effectiveOsdMask(main::settings(), 0, ui::pages::kPresetShieldPressure));

    // Resetting the Shield Pressure OSD slot clears its delta while preserving Home Lab Wavedash = On.
    ui::resetDrillOsdSlot(main::settings(), 0, ui::pages::kPresetShieldPressure);
    REQUIRE(ui::menuJump(menu, st, indPath, 2));
    CHECK_EQ(1, static_cast<int>(main::settings().osd.wavedash));
    CHECK_EQ(static_cast<int>(ui::kOsdDispAuto),
             static_cast<int>(ui::osdDisplayState(main::settings(), 0, ui::pages::kPresetShieldPressure, 3)));
    CHECK_EQ(static_cast<int>(ui::kOsdDispOff),
             static_cast<int>(ui::osdDisplayState(main::settings(), 0, ui::pages::kPresetShieldPressure, 1)));

    // Switch to Ledgedash drill -> subtitle switches cleanly to "Drill OSDs - Lab unchanged".
    ui::pages::scenarioMenuState()->preset = ui::pages::kPresetOff;
    ui::pages::practiceMenuState()->activeDrill = drills::kDrillLedgedash;
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(menuCanvasDrew("Drill OSDs - Lab unchanged"));

    ui::pages::practiceMenuState()->activeDrill = 0;
    main::setExtraHooks(NULL);
    storage::detach();
}

namespace {
    static bool testHideComboCounter(u8 pageId, const ui::Option& o)
    {
        return pageId == ui::pages::P_DISPLAY
               && o.offset == static_cast<u16>(offsetof(main::Settings, general.comboCounter));
    }

    static void testDummyAction() {}
}

TEST(lab_menu, menu_scope_filters_categories_rows_solo_p1_values_and_tab_widths)
{
    bootLab();
    main::ExtraHooks hooks;
    main::initExtraHooks(hooks);
    main::setExtraHooks(&hooks);

    // Standard 7-tab widths stay exact (sum 458 + 6*5 gaps = 488).
    float w7[8];
    ui::computeTabWidths(ui::labMenu(), w7);
    CHECK_EQ(44, static_cast<int>(w7[0]));
    CHECK_EQ(96, static_cast<int>(w7[5]));
    CHECK_EQ(74, static_cast<int>(w7[6]));

    // Install a filtered 4-category layout landing on P_SCENARIOS as Tab 0.
    static const u8 kCats[4] = {
        ui::pages::P_SCENARIOS, ui::pages::P_DISPLAY, ui::pages::P_OSD_MENU, ui::pages::P_STAGE_CAST
    };
    static const char* const kTabs[4] = {"Targets", "Display", "OSDs", "Stage/Cast"};
    static const ui::MenuAction kUtils[1] = {{"Return to CSS", NULL, testDummyAction}};
    ui::setLabMenuLayout(4, kCats, kTabs, 1, kUtils);

    float w4[7];
    ui::computeTabWidths(ui::labMenu(), w4);
    float sum4 = w4[0] + w4[1] + w4[2] + w4[3] + 3.0f * ui::style::kFibTight;
    CHECK(sum4 > 487.5f && sum4 < 488.5f);
    CHECK(w4[0] > 80.0f && w4[1] > 80.0f && w4[2] > 60.0f && w4[3] > 80.0f);

    ui::MenuScope scope;
    memset(&scope, 0, sizeof(scope));
    ui::menuScopeHidePage(scope, ui::pages::P_CPU_OVERLAYS);
    ui::menuScopeHidePage(scope, ui::pages::P_CPU_INFO);
    scope.hideOption = testHideComboCounter;
    scope.soloP1Values = true;
    scope.hideBrawlTraining = true;
    scope.hideCredits = true;
    ui::setMenuScope(&scope);

    const ui::MenuDef& menu = ui::labMenu();
    ui::MenuState st;
    ui::menuReset(menu, st);
    // Landing page is category 0 (P_SCENARIOS), NOT P_GENERAL.
    CHECK_EQ(static_cast<int>(ui::pages::P_SCENARIOS), static_cast<int>(ui::currentPage(st)));

    // L/R is ignored in Sidebar mode; in Top Tabs it cycles across the 4 filtered categories only.
    ui::MenuInput inNext = {0, 0, 0, 0, false, false, false, true};
    CHECK(ui::menuStep(menu, st, inNext));
    CHECK_EQ(static_cast<int>(ui::pages::P_SCENARIOS), static_cast<int>(ui::currentPage(st)));
    main::settings().controls.menuStyle = main::kMenuStyleTabs;
    CHECK(ui::menuStep(menu, st, inNext));
    CHECK_EQ(static_cast<int>(ui::pages::P_DISPLAY), static_cast<int>(ui::currentPage(st)));
    main::settings().controls.menuStyle = main::kMenuStyleRail;

    // Hidden row (Combo Counter) and hidden submenu (P_CPU_OVERLAYS) are skipped / unreachable.
    const u8 cpuOvPath[] = {ui::pages::P_DISPLAY, ui::pages::P_HUD_OVERLAYS, ui::pages::P_CPU_OVERLAYS};
    CHECK(!ui::menuJump(menu, st, cpuOvPath, 3));
    const u8 hmnOvPath[] = {ui::pages::P_DISPLAY, ui::pages::P_HUD_OVERLAYS, ui::pages::P_P1_OVERLAYS};
    CHECK(ui::menuJump(menu, st, hmnOvPath, 3));

    // Solo P1 value adapter: Input Viewer stored as CPU-only (2) appears Off and hides children,
    // toggling flips bit 0 -> Both (3) preserving CPU bit 1, and Left turns back Off -> CPU (2).
    main::settings().display.inputViewer = display::kWhoCpu;
    main::settings().display.models = display::kWhoBoth; // Default = 3 (P1 On)
    const u8 dispPath[] = {ui::pages::P_DISPLAY};
    REQUIRE(ui::menuJump(menu, st, dispPath, 1));
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(!menuCanvasDrew("Brawl Training"));
    CHECK(!menuCanvasDrew("Combo Counter"));
    CHECK(!menuCanvasDrew("Input Mapping"));

    ui::MenuInput inRight = {0, 0, 0, 1, false, false, false, false};
    ui::MenuInput inLeftSolo = {0, 0, 1, 0, false, false, false, false};
    st.cursor[ui::pages::P_DISPLAY] = 5; // Input Viewer
    CHECK(ui::menuStep(menu, st, inRight));
    CHECK_EQ(static_cast<int>(display::kWhoBoth), static_cast<int>(main::settings().display.inputViewer));
    CHECK(ui::menuStep(menu, st, inLeftSolo));
    CHECK_EQ(static_cast<int>(display::kWhoCpu), static_cast<int>(main::settings().display.inputViewer));

    // Models (default 3 = Both, on P_DEBUG row 6): toggling in solo mode clears/restores bit 0 preserving CPU bit.
    const u8 dbgPath[] = {ui::pages::P_DISPLAY, ui::pages::P_DEBUG};
    REQUIRE(ui::menuJump(menu, st, dbgPath, 2));
    st.cursor[ui::pages::P_DEBUG] = 6; // Fighter Models
    CHECK(ui::menuStep(menu, st, inLeftSolo)); // Left turns On -> Off for P1 (bit 0 cleared, CPU bit preserved)
    CHECK_EQ(static_cast<int>(display::kWhoCpu), static_cast<int>(main::settings().display.models));
    CHECK(ui::menuStep(menu, st, inRight)); // Right turns Off -> On for P1
    CHECK_EQ(static_cast<int>(display::kWhoBoth), static_cast<int>(main::settings().display.models));

    // Top Tabs draw with filtered 4-tab layout renders cleanly without crashing or overflowing.
    main::settings().controls.menuStyle = main::kMenuStyleTabs;
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(menuCanvasDrew("Targets"));

    ui::setMenuScope(NULL);
    ui::resetLabMenuLayout();
    main::setExtraHooks(NULL);
    storage::detach();
}

static u32 s_sidebarCreditsFlag = 0u;
static u32 sidebarMockCredits(u32 cmd, const main::MenuPad*)
{
    if (cmd == main::kCreditsAvailable)
    {
        return 1u;
    }
    s_sidebarCreditsFlag = cmd;
    return 1u;
}

TEST(lab_menu, sidebar_wrap_detent_ab_only_and_hide_brawl_training)
{
    bootLab();
    main::ExtraHooks hooks;
    main::initExtraHooks(hooks);
    hooks.creditsHook = sidebarMockCredits;
    main::setExtraHooks(&hooks);
    s_sidebarCreditsFlag = 0u;

    const ui::MenuDef& menu = ui::labMenu();
    ui::MenuState st;
    ui::MenuInput inB = {0, 0, 0, 0, false, true, false, false};
    ui::MenuInput inRight = {0, 0, 0, 1, false, false, false, false};
    ui::MenuInput inA = {0, 0, 0, 0, true, false, false, false};
    ui::menuReset(menu, st);
    CHECK(st.railFocus);
    CHECK_EQ(0, static_cast<int>(st.railCursor));

    // 1. Right on Sidebar is blocked (A-only rail entry); A enters pane, B returns to rail.
    ui::MenuInput upTap = {1, 0, 0, 0, false, false, false, false};
    CHECK(ui::menuStep(menu, st, inRight));
    CHECK(st.railFocus);
    CHECK(ui::menuStep(menu, st, inA));
    CHECK(!st.railFocus);
    CHECK(ui::menuStep(menu, st, inB));
    CHECK(st.railFocus);

    // 2. Discrete Up from row 0 wraps immediately to bottom-most Return to Mode Select (index 9: 7 cats + 3 utils - 1).
    CHECK(ui::menuStep(menu, st, upTap));
    CHECK_EQ(9, static_cast<int>(st.railCursor));
    CHECK(ui::menuStep(menu, st, inRight)); // Right on utility row ignored
    CHECK(st.railFocus);
    CHECK_EQ(9, static_cast<int>(st.railCursor));

    // 3. Discrete Down from bottom-most item wraps immediately back to row 0 (Lab).
    ui::MenuInput downTap = {0, 1, 0, 0, false, false, false, false};
    CHECK(ui::menuStep(menu, st, downTap));
    CHECK_EQ(0, static_cast<int>(st.railCursor));

    // 4. Held Up wrap engages a 24-frame detent on Return to Mode Select; releasing clears it immediately.
    ui::MenuInput upHold = {1, 0, 0, 0, false, false, false, false, true, false};
    CHECK(ui::menuStep(menu, st, upHold));
    CHECK_EQ(9, static_cast<int>(st.railCursor));
    for (int f = 0; f < 24; f++)
    {
        CHECK(ui::menuStep(menu, st, upHold));
        CHECK_EQ(9, static_cast<int>(st.railCursor));
    }
    // Frame 25 while still held: detent expires and steps up to Credits (index 8).
    CHECK(ui::menuStep(menu, st, upHold));
    CHECK_EQ(8, static_cast<int>(st.railCursor));

    // Wrap again while held, then release for 1 frame -> next tap steps immediately with zero delay.
    ui::menuReset(menu, st);
    CHECK(st.railFocus);
    CHECK(ui::menuStep(menu, st, upHold));
    CHECK_EQ(9, static_cast<int>(st.railCursor));
    ui::MenuInput neutral = {0, 0, 0, 0, false, false, false, false};
    CHECK(ui::menuStep(menu, st, neutral));
    CHECK(ui::menuStep(menu, st, upHold));
    CHECK_EQ(8, static_cast<int>(st.railCursor));

    // 5. MenuScope::hideBrawlTraining omits Brawl Training on Sidebar AND Top Tabs while keeping
    //    Return to Mode Select bottom-most (index 8: 7 cats + Credits[7] + Exit[8]).
    ui::MenuScope bttScope;
    memset(&bttScope, 0, sizeof(bttScope));
    bttScope.hideBrawlTraining = true;
    ui::setMenuScope(&bttScope);
    ui::menuReset(menu, st);
    CHECK(st.railFocus);
    CHECK(ui::menuStep(menu, st, upTap));
    CHECK_EQ(8, static_cast<int>(st.railCursor));
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(!menuCanvasDrew("Brawl Training"));
    CHECK(menuCanvasDrew("Credits"));
    CHECK(menuCanvasDrew("Return to Mode Select"));

    // Top Tabs parity: Brawl Training Menu is hidden, Credits & Return to Mode Select remain visible.
    main::settings().controls.menuStyle = main::kMenuStyleTabs;
    st.railFocus = false;
    st.depth = 0;
    st.stack[0] = ui::pages::P_GENERAL;
    st.cursor[ui::pages::P_GENERAL] = 14;
    CHECK(ui::menuStep(menu, st, neutral));
    for (int f = 0; f < 8; f++)
    {
        host::canvas::clear();
        ui::menuDraw(menu, st);
    }
    CHECK(!menuCanvasDrew("Brawl Training Menu"));
    CHECK(menuCanvasDrew("Credits"));
    CHECK(menuCanvasDrew("Return to Mode Select"));

    ui::setMenuScope(NULL);
    main::setExtraHooks(NULL);
    storage::detach();
}

namespace {
    static u8 s_bttCbMode = 0;
    static u8 s_bttCbCam = 0;
    static int s_bttCbRestarts = 0;
    static int s_bttCbResets = 0;

    void bttTestMode(u8 m) { s_bttCbMode = m; }
    void bttTestCam(u8 c) { s_bttCbCam = c; }
    void bttTestRestart() { s_bttCbRestarts++; }
    void bttTestReset() { s_bttCbResets++; }
    bool bttYesCall(int) { return true; }
}

TEST(lab_menu, btt_draft1_curated_menu_four_categories_presets_and_isolation)
{
    bootLab();
    main::ExtraHooks hooks;
    main::initExtraHooks(hooks);
    hooks.creditsHook = sidebarMockCredits;
    hooks.optionDesc = extra::optionDesc;
    hooks.submenuSummary = extra::menuSubmenuSummary;
    hooks.fighterSwapRow = yes;
    hooks.stageOptions = bttYesCall;
    hooks.characterLab = bttYesCall;
    main::setExtraHooks(&hooks);
    extra::menuDescAttach();

    s_bttCbMode = 0;
    s_bttCbCam = 0;
    s_bttCbRestarts = 0;
    s_bttCbResets = 0;
    static const extra::BttMenuCallbacks kCbs = {bttTestMode, bttTestCam, bttTestRestart, bttTestReset};

    // Simulate active BTT in Infinite mode (3) with Targets camera (0).
    ui::pages::practiceMenuState()->activeDrill = static_cast<u8>(drills::kDrillBreakTargets);
    CHECK(extra::bttMenuInstall(&kCbs, 3, 0));
    CHECK(extra::bttMenuInstalled());

    const ui::MenuDef& menu = ui::labMenu();
    CHECK_EQ(4, static_cast<int>(menu.categoryCount));
    CHECK_EQ(static_cast<int>(extra::kCurPageCount), static_cast<int>(menu.pageCount));
    CHECK_EQ(static_cast<int>(extra::kCurPageMain), static_cast<int>(menu.categoryPages[0]));
    CHECK_EQ(static_cast<int>(extra::kCurPageVisuals), static_cast<int>(menu.categoryPages[1]));
    CHECK_EQ(static_cast<int>(ui::pages::P_OSD_MENU), static_cast<int>(menu.categoryPages[2]));
    CHECK_EQ(static_cast<int>(extra::kCurPagePrefs), static_cast<int>(menu.categoryPages[3]));

    ui::MenuState st;
    ui::menuReset(menu, st);
    CHECK_EQ(static_cast<int>(extra::kCurPageMain), static_cast<int>(ui::currentPage(st)));

    // Sidebar draws 4 tight categories + scoped utilities + [Z] Restart (no empty Stage & Cast tab, no Brawl Training).
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(menuCanvasDrew("Break the Targets"));
    CHECK(menuCanvasDrew("Visuals"));
    CHECK(menuCanvasDrew("OSDs"));
    CHECK(menuCanvasDrew("Preferences"));
    CHECK(menuCanvasDrew("Fighter Swap"));
    CHECK(menuCanvasDrew("Speed & Stage"));
    CHECK(!menuCanvasDrew("Hazards"));
    CHECK(menuCanvasDrew("Reset BTT Settings"));
    CHECK(menuCanvasDrew("Return to Mode Select"));
    CHECK(menuCanvasDrew("Restart Run"));
    CHECK(!menuCanvasDrew("Stage & Cast"));
    CHECK(!menuCanvasDrew("Brawl Training"));
    CHECK(!menuCanvasDrew("Scenarios"));
    CHECK(!menuCanvasDrew("Recording"));

    // Infinite unlocks Game Speed & Frame Advance inside More Setup (rows 4..5); Timed 30s keeps them visible
    // (greyed out) while hiding Preferences' Frame Advance Button (row 4).
    CHECK(menu.pages[extra::kCurPageSub]->options[4].enabled());
    CHECK(menu.pages[extra::kCurPageSub]->options[5].enabled());
    extra::bttMenuSyncState(1, 0); // Timed 30s
    CHECK(!menu.pages[extra::kCurPageSub]->options[4].enabled());
    CHECK(!menu.pages[extra::kCurPageSub]->options[5].enabled());
    CHECK((menu.pages[extra::kCurPageSub]->options[4].flags & ui::kFlagHideWhenDisabled) == 0);
    CHECK((menu.pages[extra::kCurPagePrefs]->options[6].flags & ui::kFlagHideWhenDisabled) != 0);
    extra::bttMenuSyncState(3, 0); // Back to Infinite

    // Sidebar starts on Left Rail; press A to enter Tab 0's options pane, then Mode, Camera, Restart Run fire cleanly!
    ui::MenuInput inA = {0, 0, 0, 0, true, false, false, false};
    ui::MenuInput inDown = {0, 1, 0, 0, false, false, false, false};
    ui::MenuInput inLeft = {0, 0, 1, 0, false, false, false, false};
    ui::MenuInput inRight = {0, 0, 0, 1, false, false, false, false};
    CHECK(st.railFocus);
    CHECK(ui::menuStep(menu, st, inA));
    CHECK(!st.railFocus);
    CHECK(ui::menuStep(menu, st, inLeft)); // Mode Infinite -> Timed 60s (2)
    CHECK_EQ(2, static_cast<int>(s_bttCbMode));
    CHECK(ui::menuStep(menu, st, inDown)); // Camera
    CHECK(ui::menuStep(menu, st, inRight)); // Targets -> Follow P1 (1)
    CHECK_EQ(1, static_cast<int>(s_bttCbCam));
    CHECK(ui::menuStep(menu, st, inDown)); // Restart Run
    CHECK(ui::menuStep(menu, st, inA));
    CHECK_EQ(1, s_bttCbRestarts);
    // Start -> Z action invokes onRestartRun callback directly.
    REQUIRE(ui::menuScope() != NULL && ui::menuScope()->onZAction != NULL);
    ui::menuScope()->onZAction();
    CHECK_EQ(2, s_bttCbRestarts);

    // P_FIGHTER_SWAP opens directly from Tab 0 and shows warm-gold run-reset warning.
    const u8 fsPath[] = {extra::kCurPageMain, ui::pages::P_FIGHTER_SWAP};
    REQUIRE(ui::menuJump(menu, st, fsPath, 2));
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(menuCanvasDrew("Warning: Swapping characters resets your current BTT run."));

    // Tab 1 Visuals: direct Frame Meter, Input Viewer, Hitboxes, Overlays & Bars, Match HUD, Colorblind Mode, Debug (zero Display Preset bloat).
    const u8 visPath[] = {extra::kCurPageVisuals};
    REQUIRE(ui::menuJump(menu, st, visPath, 1));
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(!menuCanvasDrew("Display Preset"));
    CHECK(menuCanvasDrew("Frame Meter"));
    CHECK(menuCanvasDrew("Hitboxes"));
    CHECK(menuCanvasDrew("Match HUD"));

    // P1 Overlays hides Hitstun & Shieldstun (Preset + 14 solo groups = 15); Debug hides Grab/Tether (row 3).
    int visOvl = 0;
    const ui::Page& hmnOvl = *menu.pages[ui::pages::P_P1_OVERLAYS];
    for (int i = 0; i < hmnOvl.count; i++)
    {
        if (!ui::menuScope()->hideOption(ui::pages::P_P1_OVERLAYS, hmnOvl.options[i]))
        {
            visOvl++;
        }
    }
    CHECK_EQ(15, visOvl);
    CHECK(ui::menuScope()->hideOption(ui::pages::P_DEBUG, menu.pages[ui::pages::P_DEBUG]->options[3]));

    // Tab 2 OSDs: scoped solo OSDs (Individual OSDs, OSD Position, OSD Style, Max OSDs, Fade Over Fighters);
    // BTT edits its own drill OSD slot cleanly without leaking into Home Lab!
    main::settings().osd.wavedash = 1;
    main::settings().osd.frameAdvantage = 1; // Opponent OSD saved in Home Lab
    u32 eff = ui::activeEffectiveOsdMask(main::settings(), true);
    CHECK((eff & ui::kSugWavedash) != 0u);
    CHECK((eff & ui::kSugFrameAdvantage) == 0u);
    CHECK_EQ(1, static_cast<int>(main::settings().osd.frameAdvantage)); // Home Lab bit untouched!
    const u8 osdPath[] = {ui::pages::P_OSD_MENU};
    REQUIRE(ui::menuJump(menu, st, osdPath, 1));
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(menuCanvasDrew("Individual OSDs"));
    CHECK(menuCanvasDrew("OSD Position"));
    CHECK(menuCanvasDrew("OSD Style"));
    CHECK(menuCanvasDrew("Max OSDs"));
    CHECK(!menuCanvasDrew("Input Timing Bar"));
    CHECK(!menuCanvasDrew("Movement FX"));
    CHECK(!menuCanvasDrew("OSD Preset"));
    CHECK(!menuCanvasDrew("Drill Auto OSDs"));

    const u8 osdIndPath[] = {ui::pages::P_OSD_MENU, ui::pages::P_OSD_INDIVIDUAL};
    REQUIRE(ui::menuJump(menu, st, osdIndPath, 2));
    int visOsds = 0;
    const ui::Page& osdInd = *menu.pages[ui::pages::P_OSD_INDIVIDUAL];
    for (int i = 0; i < osdInd.count; i++)
    {
        if (!ui::menuScope()->hideOption(ui::pages::P_OSD_INDIVIDUAL, osdInd.options[i]))
        {
            visOsds++;
        }
    }
    CHECK_EQ(12, visOsds);

    // Tab 3 Preferences in Top Tabs shows 4 wide tabs + scoped utilities (Reset BTT Settings 2-tap confirm, Credits, Exit).
    main::settings().controls.menuStyle = main::kMenuStyleTabs;
    const u8 prefPath[] = {extra::kCurPagePrefs};
    REQUIRE(ui::menuJump(menu, st, prefPath, 1));
    st.cursor[extra::kCurPagePrefs] = 7; // Reset BTT Settings
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(menuCanvasDrew("Setup"));
    CHECK(menuCanvasDrew("Visuals"));
    CHECK(menuCanvasDrew("OSDs"));
    CHECK(menuCanvasDrew("Preferences"));
    CHECK(menuCanvasDrew("Reset BTT Settings"));
    CHECK(menuCanvasDrew("Return to Mode Select"));
    CHECK(ui::menuStep(menu, st, inA)); // 1st tap arms confirm
    CHECK_EQ(0, s_bttCbResets);
    CHECK(ui::menuStep(menu, st, inA)); // 2nd tap fires scoped BTT reset
    CHECK_EQ(1, s_bttCbResets);

    // Uninstall restores standard 7-category Home Lab cleanly.
    CHECK(extra::bttMenuUninstall());
    CHECK(!extra::bttMenuInstalled());
    CHECK(ui::menuScope() == NULL);
    CHECK_EQ(static_cast<int>(ui::pages::kCategoryCount), static_cast<int>(ui::labMenu().categoryCount));
    CHECK_EQ(static_cast<int>(ui::pages::P_COUNT), static_cast<int>(ui::labMenu().pageCount));

    ui::pages::practiceMenuState()->activeDrill = 0;
    extra::menuDescDetach();
    main::setExtraHooks(NULL);
    storage::detach();
}

TEST(lab_menu, phase2a_scoped_page_reset_preserves_hidden_inactive_rows)
{
    bootLab();
    main::ExtraHooks hooks;
    main::initExtraHooks(hooks);
    hooks.creditsHook = sidebarMockCredits;
    hooks.optionDesc = extra::optionDesc;
    hooks.submenuSummary = extra::menuSubmenuSummary;
    hooks.fighterSwapRow = yes;
    hooks.stageOptions = bttYesCall;
    hooks.characterLab = NULL;
    main::setExtraHooks(&hooks);
    extra::menuDescAttach();

    (void)ui::labMenu();

    // Y: Reset Page on P_STAGE_CAST under a curated scope skips hidden inactive fighter rows (e.g., Peach Turnip).
    REQUIRE(extra::curatedMenuInstall(extra::kCurModeComboLab, NULL));
    main::settings().characterRng.peachTurnip = 3u;
    main::settings().stageOptions.hazards = 1;
    CHECK(ui::defaultPage(ui::labMenu(), ui::pages::P_STAGE_CAST));
    // Inactive Peach row is hidden (kFlagHideWhenDisabled + !enabled) -> preserved!
    CHECK_EQ(3, static_cast<int>(main::settings().characterRng.peachTurnip));
    CHECK(extra::curatedMenuUninstall());

    extra::menuDescDetach();
    main::setExtraHooks(NULL);
    storage::detach();
}

TEST(lab_menu, curated_menu_all_nine_flagships_4_tabs_dynamic_solo_and_adv_tolerance)
{
    bootLab();
    main::ExtraHooks hooks;
    main::initExtraHooks(hooks);
    hooks.optionDesc = extra::optionDesc;
    hooks.submenuSummary = extra::menuSubmenuSummary;
    main::setExtraHooks(&hooks);
    extra::menuDescAttach();
    ui::resetLabMenuLayout();
    ui::setMenuScope(NULL);

    static const char* const kExpectedTitles[extra::kCurModeCount] = {
        NULL, "Break the Targets", "Ledgedash", "Wavedash", "L-Cancel",
        "Float & DJC", "Powershield", "Combo Lab", "Techchase", "Edgeguard",
        "SDI Training", "Ledgetech", "Slide-Off", "Crouch Cancel", "Shield Drop",
        "Shield Pressure", "Grab Defense", "Footstool", "Item Training",
        "Character"
    };
    CHECK_EQ(static_cast<int>(extra::kCurModeFootstool),
             static_cast<int>(extra::curatedModeForDrill(drills::kDrillFootstool)));
    CHECK_EQ(static_cast<int>(extra::kCurModeItemTraining),
             static_cast<int>(extra::curatedModeForDrill(drills::kDrillItemTraining)));
    CHECK_EQ(static_cast<int>(extra::kCurModeCharTraining),
             static_cast<int>(extra::curatedModeForDrill(drills::kDrillCharTraining)));
    for (u8 m = extra::kCurModeBtt; m < extra::kCurModeCount; m++)
    {
        CHECK(extra::curatedMenuInstall(m, NULL));
        CHECK_EQ(static_cast<int>(m), static_cast<int>(extra::curatedMenuActiveMode()));
        const ui::MenuDef& menu = ui::labMenu();
        CHECK_EQ(4, static_cast<int>(menu.categoryCount));
        CHECK(strcmp(menu.tabLabels[0], "Setup") == 0);
        CHECK(strcmp(menu.pages[extra::kCurPageMain]->title, kExpectedTitles[m]) == 0);
        CHECK(strcmp(menu.tabLabels[1], "Visuals") == 0);
        CHECK(strcmp(menu.tabLabels[2], "OSDs") == 0);
        CHECK(strcmp(menu.tabLabels[3], "Preferences") == 0);

        const ui::MenuScope* sc = ui::menuScope();
        REQUIRE(sc != NULL);
        CHECK(sc->hideBrawlTraining);
        CHECK(sc->hideResetSettings);
        CHECK((sc->hiddenPagesLo & (1u << ui::pages::P_RESET_DATA)) != 0u);
    }

    // Dynamic Solo <-> 2P on L-Cancel & Float/DJC updates soloP1Values & allowedOsdMask live.
    ui::pages::PracticeMenuState* pm = ui::pages::practiceMenuState();
    pm->activeDrill = 3;
    pm->mode = 0; // Free Practice
    pm->lcancelTarget = 0; // Off (Solo)
    CHECK(extra::curatedMenuInstall(extra::kCurModeLCancel, NULL));
    CHECK(ui::menuScope()->soloP1Values);
    CHECK_EQ(static_cast<u32>(extra::kOsdMaskLCancelSolo), ui::menuScope()->allowedOsdMask);
    CHECK(!ui::menuScope()->blockDpadDownFa);

    pm->lcancelTarget = 1; // Stationary CPU (2P)
    extra::curatedMenuSyncDynamic();
    CHECK(!ui::menuScope()->soloP1Values);
    CHECK_EQ(static_cast<u32>(extra::kOsdMaskLCancel2p), ui::menuScope()->allowedOsdMask);
    CHECK(!ui::menuScope()->blockDpadDownFa);
    // Shield Advantage (row 4) allowed in 2P mode while Advantage Tolerance menu row is removed (silent 1f).
    const ui::Option& shAdv = ui::pages::kOsdIndividual.options[4];
    CHECK(!ui::menuScope()->hideOption(ui::pages::P_OSD_INDIVIDUAL, shAdv));

    // Break the Targets! keeps blockDpadDownFa active and gates Game Speed/FA to Infinite mode only.
    CHECK(extra::curatedMenuInstall(extra::kCurModeBtt, NULL));
    CHECK(ui::menuScope()->blockDpadDownFa);

    // Combo Lab installs 4-tab layout with CPU & Lab Setup subpage + allows all 21 OSDs + savestates unblocked.
    CHECK(extra::curatedMenuInstall(extra::kCurModeComboLab, NULL));
    CHECK_EQ(static_cast<u32>(extra::kCurOsdMaskAll), ui::menuScope()->allowedOsdMask);
    CHECK(!extra::curatedMenuBlocksSavestates(extra::kCurModeComboLab));
    CHECK(extra::curatedMenuBlocksSavestates(extra::kCurModeTechchase));
    CHECK(extra::curatedMenuBlocksSavestates(extra::kCurModeEdgeguard));
    CHECK((extra::curatedMenuIsolationAllow(extra::kCurModeEdgeguard, true) & extra::kCuratedAllowComboTrainer) != 0u);

    // Item Training curated 4-tab layout: 8 Tab-0 rows (incl. Item Fuse), focus-aware Glide Toss
    // OSD suppression, and dynamic Solo (dummy=Off) DI Display hiding.
    ui::pages::ItemMenuState* im = ui::pages::itemMenuState();
    memset(im, 0, sizeof(*im));
    CHECK(extra::curatedMenuInstall(extra::kCurModeItemTraining, NULL));
    CHECK_EQ(8, static_cast<int>(ui::labMenu().pages[extra::kCurPageMain]->count));
    CHECK(ui::menuScope()->soloP1Values);
    CHECK((ui::menuScope()->allowedOsdMask & ui::kSugItemThrow) != 0u);
    im->focus = 1; // AGT suppresses redundant Glide Toss / Items OSD
    extra::curatedMenuSyncDynamic();
    CHECK((ui::menuScope()->allowedOsdMask & ui::kSugItemThrow) == 0u);
    im->focus = 2; // Grounded Glide Toss also suppresses redundant OSD
    extra::curatedMenuSyncDynamic();
    CHECK((ui::menuScope()->allowedOsdMask & ui::kSugItemThrow) == 0u);
    im->focus = 0; // Free Item Lab restores Glide Toss / Items OSD
    im->dummyMode = 1; // Stand dummy exits Solo
    extra::curatedMenuSyncDynamic();
    CHECK(!ui::menuScope()->soloP1Values);
    CHECK((ui::menuScope()->allowedOsdMask & ui::kSugItemThrow) != 0u);

    CHECK(extra::curatedMenuUninstall());
    CHECK_EQ(static_cast<int>(extra::kCurModeNone), static_cast<int>(extra::curatedMenuActiveMode()));
    CHECK(ui::menuScope() == NULL);
    CHECK_EQ(7, static_cast<int>(ui::labMenu().categoryCount));

    pm->activeDrill = 0;
    pm->mode = 0;
    extra::menuDescDetach();
    main::setExtraHooks(NULL);
    storage::detach();
}

static bool s_testCpuMatched = false;
static bool testIsCanonicalCpuLoaded() { return s_testCpuMatched; }

TEST(lab_menu, curated_menu_sdi_and_ledgetech_4_tabs_and_canonical_cpu_swap)
{
    bootLab();
    main::ExtraHooks hooks;
    main::initExtraHooks(hooks);
    hooks.optionDesc = extra::optionDesc;
    hooks.submenuSummary = extra::menuSubmenuSummary;
    main::setExtraHooks(&hooks);
    extra::menuDescAttach();
    ui::resetLabMenuLayout();
    ui::setMenuScope(NULL);

    CHECK_EQ(static_cast<int>(extra::kCurModeSdi), static_cast<int>(extra::curatedModeForScenario(9)));
    CHECK_EQ(static_cast<int>(extra::kCurModeLedgetech), static_cast<int>(extra::curatedModeForScenario(6)));

    extra::CuratedModeCallbacks cbs;
    memset(&cbs, 0, sizeof(cbs));
    cbs.isCanonicalCpuLoaded = testIsCanonicalCpuLoaded;

    // 1. SDI Training 4-tab menu: loaded-CPU Routine + Matchup Preset subpage (no dead Load Preset CPU row).
    ui::pages::ScenarioMenuState* sm = ui::pages::scenarioMenuState();
    ui::pages::ScenarioExtMenuState* ext = ui::pages::scenarioExtMenuState();
    ui::pages::ScenarioAuxMenuState* aux = ui::pages::scenarioAuxMenuState();
    memset(static_cast<void*>(sm), 0, sizeof(*sm));
    memset(static_cast<void*>(ext), 0, sizeof(*ext));
    memset(static_cast<void*>(aux), 0, sizeof(*aux));
    sm->preset = 9;
    ext->leniency = ui::pages::kLeniencyNormal;
    aux->sdiMatchupPreset = 0xFFu;
    CHECK(extra::curatedMenuInstall(extra::kCurModeSdi, &cbs));

    const ui::MenuDef& menu = ui::labMenu();
    const ui::Page& sdiMain = *menu.pages[extra::kCurPageMain];
    const ui::Page& sdiAux = *menu.pages[extra::kCurPageAux];
    const ui::MenuScope* sc = ui::menuScope();
    REQUIRE(sc != NULL);
    CHECK(strcmp(sdiMain.title, "SDI Training") == 0);
    CHECK_EQ(9, static_cast<int>(sdiMain.count));
    CHECK(strcmp(sdiMain.options[0].name, "CPU Attack") == 0);
    CHECK(strcmp(sdiMain.options[1].name, "Matchup Presets") == 0);
    CHECK(strcmp(sdiMain.options[2].name, "P1 Damage") == 0);
    CHECK(strcmp(sdiMain.options[3].name, "Difficulty") == 0);
    CHECK_EQ(ui::kKindMenu, sdiMain.options[1].kind);
    CHECK_EQ(extra::kCurPageAux, sdiMain.options[1].max);
    CHECK_EQ(extra::kSdiMatchupPresetCount, static_cast<int>(sdiAux.count));
    for (u8 r = 0; r < sdiMain.count; r++)
    {
        CHECK(strcmp(sdiMain.options[r].name, "Load Preset CPU") != 0);
    }

    // Dynamic CPU Attack sync filters strictly to the currently loaded CPU fighter and marks active preset.
    extra::curatedMenuSyncSdiForFighter(0x06); // Fox
    CHECK_EQ(2, sdiMain.options[0].max);
    {
        const char* const* lbls = static_cast<const char* const*>(sdiMain.options[0].data);
        REQUIRE(lbls != NULL);
        CHECK(strcmp(lbls[0], "U-Throw -> U-Air") == 0);
        CHECK(strcmp(lbls[1], "Drill -> Shine") == 0);
        CHECK(sdiAux.options[0].data != NULL && strcmp(static_cast<const char*>(sdiAux.options[0].data), "Active") == 0);
        CHECK(sdiAux.options[1].data == NULL);
    }
    extra::curatedMenuSyncSdiForFighter(0x1A); // Lucas
    CHECK_EQ(2, sdiMain.options[0].max);
    {
        const char* const* lbls = static_cast<const char* const*>(sdiMain.options[0].data);
        REQUIRE(lbls != NULL);
        CHECK(strcmp(lbls[0], "Offense Up U-Sm") == 0);
        CHECK(strcmp(lbls[1], "D-Air -> U-Smash") == 0);
    }
    extra::curatedMenuSyncSdiForFighter(0x11); // Marth (universal fallback, never shows Fox/Lucas)
    CHECK(sdiMain.options[0].max >= 1);
    {
        const char* const* lbls = static_cast<const char* const*>(sdiMain.options[0].data);
        REQUIRE(lbls != NULL);
        CHECK(strcmp(lbls[0], "N-Air") == 0);
        CHECK(sdiAux.options[0].data == NULL);
    }

    // Every SDI Tab 0, Stage & Rules, and Matchup Preset row has a non-empty description.
    for (u8 r = 0; r < sdiMain.count; r++)
    {
        const char* d = sc->optionDesc(extra::kCurPageMain, r, &sdiMain.options[r]);
        CHECK(d != NULL && d[0] != '\0');
    }
    for (u8 r = 0; r < sdiAux.count; r++)
    {
        const char* d = sc->optionDesc(extra::kCurPageAux, r, &sdiAux.options[r]);
        CHECK(d != NULL && d[0] != '\0');
    }

    // 2. Ledgetech 4-tab menu: loaded-CPU-driven CPU Attack row (7 attacks), no hardcoded character presets.
    sm->preset = 6;
    sm->ledgetechAttack = extra::kLtAtkFsmash;
    sm->ledgetechTiming = extra::kLtTimeHoldActive;
    CHECK(extra::curatedMenuInstall(extra::kCurModeLedgetech, &cbs));
    const ui::Page& ltMain = *menu.pages[extra::kCurPageMain];
    sc = ui::menuScope();
    REQUIRE(sc != NULL);
    CHECK(strcmp(ltMain.title, "Ledgetech") == 0);
    CHECK_EQ(9, static_cast<int>(ltMain.count));
    CHECK(strcmp(ltMain.options[0].name, "CPU Attack") == 0);
    CHECK_EQ(extra::kLtAtkCount - 1, ltMain.options[0].max);
    // Row 3 = Difficulty: hidden in Always Active + grounded attack, visible in Offstage D-Air or Timed.
    CHECK(ltMain.options[3].enabled != NULL && !ltMain.options[3].enabled());
    sm->ledgetechAttack = extra::kLtAtkOffDair;
    CHECK(ltMain.options[3].enabled());

    for (u8 r = 0; r < ltMain.count; r++)
    {
        const char* d = sc->optionDesc(extra::kCurPageMain, r, &ltMain.options[r]);
        CHECK(d != NULL && d[0] != '\0');
    }

    CHECK(extra::curatedMenuUninstall());
    sm->preset = 0;
    extra::menuDescDetach();
    main::setExtraHooks(NULL);
    storage::detach();
}

TEST(lab_menu, curated_menu_all_sixteen_modes_4_tabs_and_m4_scenario_scopes)
{
    bootLab();
    main::ExtraHooks hooks;
    main::initExtraHooks(hooks);
    hooks.optionDesc = extra::optionDesc;
    hooks.submenuSummary = extra::menuSubmenuSummary;
    main::setExtraHooks(&hooks);
    extra::menuDescAttach();
    ui::resetLabMenuLayout();
    ui::setMenuScope(NULL);

    // Every Scenario ID 1..10 maps cleanly to a curated 4-tab mode (16/16 total curated modes).
    static const u8 kWantScenModes[10] = {
        extra::kCurModeComboLab,   extra::kCurModeTechchase, extra::kCurModeEdgeguard,
        extra::kCurModeShieldPressure, extra::kCurModeShieldDrop, extra::kCurModeLedgetech,
        extra::kCurModeSlideOff,   extra::kCurModeGrabDefense, extra::kCurModeSdi, extra::kCurModeCc
    };
    for (u8 s = 1u; s <= 10u; s++)
    {
        CHECK_EQ(static_cast<int>(kWantScenModes[s - 1]), static_cast<int>(extra::curatedModeForScenario(s)));
    }
    CHECK_EQ(static_cast<int>(extra::kCurModeNone), static_cast<int>(extra::curatedModeForScenario(0)));
    CHECK_EQ(static_cast<int>(extra::kCurModeNone), static_cast<int>(extra::curatedModeForScenario(11)));

    extra::CuratedModeCallbacks cbs;
    memset(&cbs, 0, sizeof(cbs));
    cbs.isCanonicalCpuLoaded = testIsCanonicalCpuLoaded;
    s_testCpuMatched = false;

    ui::pages::ScenarioMenuState* sm = ui::pages::scenarioMenuState();
    ui::pages::ScenarioExtMenuState* ext = ui::pages::scenarioExtMenuState();
    memset(static_cast<void*>(sm), 0, sizeof(*sm));
    memset(static_cast<void*>(ext), 0, sizeof(*ext));

    // Verify all 5 M4 modes (Slide-Off, CC / ASDI, Shield Drop, Shield / OoS, Grab / DI):
    // 4 tabs, Tab 0 visible rows <= 10, every Tab 0 and More Setup row has non-empty description.
    static const u8 kM4Modes[5] = {
        extra::kCurModeSlideOff, extra::kCurModeCc, extra::kCurModeShieldDrop,
        extra::kCurModeShieldPressure, extra::kCurModeGrabDefense
    };
    static const u8 kM4Presets[5] = {7, 10, 5, 4, 8};
    for (int i = 0; i < 5; i++)
    {
        sm->preset = kM4Presets[i];
        CHECK(extra::curatedMenuInstall(kM4Modes[i], &cbs));
        const ui::MenuDef& menu = ui::labMenu();
        const ui::MenuScope* sc = ui::menuScope();
        REQUIRE(sc != NULL);
        CHECK_EQ(4, static_cast<int>(menu.categoryCount));
        const ui::Page& mainPg = *menu.pages[extra::kCurPageMain];
        int visible = 0;
        for (u8 r = 0; r < mainPg.count; r++)
        {
            const ui::Option& o = mainPg.options[r];
            bool hidden = sc->hideOption(extra::kCurPageMain, o)
                          || ((o.flags & ui::kFlagHideWhenDisabled) != 0 && o.enabled != NULL && !o.enabled());
            if (!hidden) visible++;
            const char* desc = sc->optionDesc(extra::kCurPageMain, r, &o);
            CHECK(desc != NULL && desc[0] != '\0');
        }
        CHECK(visible >= 4 && visible <= 10);
        const ui::Page& subPg = *menu.pages[extra::kCurPageSub];
        for (u8 r = 0; r < subPg.count; r++)
        {
            const char* desc = sc->optionDesc(extra::kCurPageSub, r, &subPg.options[r]);
            CHECK(desc != NULL && desc[0] != '\0');
        }
    }

    // Wolf Flash Guide is exposed ONLY in Edgeguard & Combo Lab More Setup (pruned from the other 15 modes),
    // and every curated mode has its own mode-specific Reset label (never generic "Reset Mode Settings").
    static const u8 kSubCheckModes[7] = {
        extra::kCurModeSdi, extra::kCurModeLedgetech, extra::kCurModeSlideOff,
        extra::kCurModeCc, extra::kCurModeShieldDrop, extra::kCurModeShieldPressure,
        extra::kCurModeGrabDefense
    };
    for (int i = 0; i < 7; i++)
    {
        CHECK(extra::curatedMenuInstall(kSubCheckModes[i], &cbs));
        const ui::MenuDef& menu = ui::labMenu();
        const ui::Page& subPg = *menu.pages[extra::kCurPageSub];
        bool sawWolf = false;
        for (u8 r = 0; r < subPg.count; r++)
        {
            if (subPg.options[r].offset == TM_FIELD(stageOptions.wolfFlashGuide))
            {
                sawWolf = true;
            }
        }
        CHECK(!sawWolf);
        CHECK(strcmp(menu.utilities[0].name, "Reset Mode Settings") != 0);
    }
    // Fighter-Specific Tech now lives universally in Display > Overlays & Cues (Row 8),
    // so Edgeguard's Speed & Stage subpage no longer duplicates a one-off Wolf Flash Guide row.
    // Edgeguard promotes Auto-Reset & Random Spacing onto Tab 0 (Setup); Speed & Stage keeps CPU Damage Offense-only and P1 Damage Defense-only.
    ext->edgeguardRole = extra::kEgRoleOffense;
    CHECK(extra::curatedMenuInstall(extra::kCurModeEdgeguard, &cbs));
    {
        const ui::Page& mainPg = *ui::labMenu().pages[extra::kCurPageMain];
        bool sawAutoResetMain = false;
        bool sawRandSpacingMain = false;
        for (u8 r = 0; r < mainPg.count; r++)
        {
            const ui::Option& o = mainPg.options[r];
            bool visible = (o.enabled == NULL || o.enabled());
            if (strcmp(o.name, "Auto-Reset") == 0 && visible) sawAutoResetMain = true;
            if (strcmp(o.name, "Random Spacing") == 0 && visible) sawRandSpacingMain = true;
        }
        CHECK(sawAutoResetMain);
        CHECK(sawRandSpacingMain);

        const ui::Page& subPg = *ui::labMenu().pages[extra::kCurPageSub];
        bool sawWolf = false;
        bool sawAutoResetSub = false;
        bool sawCpuDmg = false;
        bool sawP1DmgHidden = false;
        for (u8 r = 0; r < subPg.count; r++)
        {
            const ui::Option& o = subPg.options[r];
            bool visible = (o.enabled == NULL || o.enabled());
            if (o.offset == TM_FIELD(stageOptions.wolfFlashGuide))
            {
                sawWolf = true;
            }
            else if (strcmp(o.name, "Auto-Reset") == 0)
            {
                sawAutoResetSub = true;
            }
            else if (strcmp(o.name, "CPU Damage") == 0 && visible)
            {
                sawCpuDmg = true;
            }
            else if (strcmp(o.name, "P1 Damage") == 0 && !visible)
            {
                sawP1DmgHidden = true;
            }
        }
        CHECK(!sawWolf);
        CHECK(!sawAutoResetSub);
        CHECK(sawCpuDmg);
        CHECK(sawP1DmgHidden);
    }

    // Explicit Reset BTT Settings utility row requires 2-tap A: Confirm (no Y: Reset Page hotkey).
    {
        extra::BttMenuCallbacks bttCb;
        memset(&bttCb, 0, sizeof(bttCb));
        bttCb.onResetSettings = bttTestReset;
        s_bttCbResets = 0;
        CHECK(extra::bttMenuInstall(&bttCb, 3u, 1u)); // Infinite + Follow P1
        ui::MenuState st;
        ui::menuReset(ui::labMenu(), st);
        st.railFocus = true;
        st.railCursor = 4; // Reset BTT Settings utility row
        ui::MenuInput inA;
        memset(&inA, 0, sizeof(inA));
        inA.a = true;
        CHECK(ui::menuStep(ui::labMenu(), st, inA));
        CHECK_EQ(0, s_bttCbResets);
        CHECK(ui::menuStep(ui::labMenu(), st, inA));
        CHECK_EQ(1, s_bttCbResets);
        CHECK(extra::bttMenuUninstall());
    }

    // Grab Defense MUST allow Mash Out OSD (kOsdMaskGrabDefense), and Throw mode discloses DI Goal + Throw Mixup.
    sm->preset = 8;
    sm->grabAction = extra::kGrabActHold;
    extra::curatedMenuInstall(extra::kCurModeGrabDefense, &cbs);
    CHECK_EQ(static_cast<int>(extra::kCurModeGrabDefense), static_cast<int>(extra::curatedMenuActiveMode()));
    CHECK_EQ(static_cast<u32>(extra::kOsdMaskGrabDefense), ui::menuScope()->allowedOsdMask);
    const ui::Page& grabPg = *ui::labMenu().pages[extra::kCurPageMain];
    CHECK(!grabPg.options[1].enabled()); // DI Goal hidden in Hold mode
    CHECK(!grabPg.options[2].enabled()); // Throw Mixup hidden in Hold mode
    sm->grabAction = extra::kGrabActFThrow;
    CHECK(grabPg.options[1].enabled());
    CHECK(grabPg.options[2].enabled());

    // Slide-Off hides Attack row unless Custom preset, shows canonical Marth -> Roy CPU label (row 2),
    // and exposes toggleable Open-Sky Timing Cue (row 4, default On).
    sm->preset = 7;
    ext->slideOffPreset = extra::kSlidePresetMarth;
    CHECK(extra::curatedMenuInstall(extra::kCurModeSlideOff, &cbs));
    const ui::Page& slidePg = *ui::labMenu().pages[extra::kCurPageMain];
    CHECK_EQ(10, static_cast<int>(slidePg.count));
    CHECK(ui::menuScope()->hideOption(extra::kCurPageMain, slidePg.options[1]));
    CHECK(slidePg.options[2].enabled());
    CHECK(strcmp(static_cast<const char*>(slidePg.options[2].data), "Marth") == 0);
    CHECK(strcmp(slidePg.options[4].name, "Timing Cue") == 0);
    CHECK_EQ(1, static_cast<int>(slidePg.options[4].def));
    ext->slideOffPreset = extra::kSlidePresetCustom;
    extra::curatedMenuSyncDynamic();
    CHECK(!ui::menuScope()->hideOption(extra::kCurPageMain, slidePg.options[1]));
    CHECK(!slidePg.options[2].enabled());

    CHECK(extra::curatedMenuUninstall());
    sm->preset = 0;
    extra::menuDescDetach();
    main::setExtraHooks(NULL);
    storage::detach();
}

TEST(lab_menu, master_detail_focus_preview_revert_commit_and_reopen)
{
    bootLab();
    main::setExtraHooks(&kNoHooks);
    const ui::MenuDef& menu = ui::labMenu();
    ui::MenuState st;
    ui::menuReset(menu, st);

    ui::MenuInput inA = {0, 0, 0, 0, true, false, false, false};
    ui::MenuInput inB = {0, 0, 0, 0, false, true, false, false};
    ui::MenuInput inDown = {0, 1, 0, 0, false, false, false, false};
    ui::MenuInput inUp = {1, 0, 0, 0, false, false, false, false};
    ui::MenuInput inRight = {0, 0, 0, 1, false, false, false, false};

    // 1. Fresh open starts consistently on Left Rail at Category 0; A enters Category 0's options pane.
    CHECK(st.railFocus);
    CHECK_EQ(0, static_cast<int>(st.category));
    CHECK_EQ(0, static_cast<int>(st.committedCategory));
    CHECK_EQ(ui::pages::P_GENERAL, ui::currentPage(st));
    CHECK(ui::menuStep(menu, st, inA));
    CHECK(!st.railFocus);

    // Move down inside Lab pane to row 3, then press B to back out to left rail (cursor preserved!).
    for (int i = 0; i < 3; i++) CHECK(ui::menuStep(menu, st, inDown));
    u8 savedLabRow = st.cursor[ui::pages::P_GENERAL];
    CHECK(savedLabRow > 0);
    CHECK(ui::menuStep(menu, st, inB));
    CHECK(st.railFocus);
    CHECK_EQ(0, static_cast<int>(st.railCursor));
    CHECK_EQ(static_cast<int>(savedLabRow), static_cast<int>(st.cursor[ui::pages::P_GENERAL]));

    // 2. Rail Down live-previews Cat 1 (CPU) WITHOUT changing committedCategory or wiping Lab cursor.
    CHECK(ui::menuStep(menu, st, inDown));
    CHECK(st.railFocus);
    CHECK_EQ(1, static_cast<int>(st.railCursor));
    CHECK_EQ(ui::pages::P_CPU, ui::currentPage(st));
    CHECK_EQ(0, static_cast<int>(st.committedCategory));
    CHECK_EQ(static_cast<int>(savedLabRow), static_cast<int>(st.cursor[ui::pages::P_GENERAL]));

    // 3. Pressing B while hovering an uncommitted rail category reverts preview back to committed Cat 0 on rail!
    CHECK(ui::menuStep(menu, st, inB));
    CHECK(st.railFocus);
    CHECK_EQ(0, static_cast<int>(st.railCursor));
    CHECK_EQ(ui::pages::P_GENERAL, ui::currentPage(st));
    CHECK_EQ(static_cast<int>(savedLabRow), static_cast<int>(st.cursor[ui::pages::P_GENERAL]));

    // 4. Hover Cat 2 (Recording) and simulate closing with Start (menuEnsurePaneFocus) without confirming:
    //    reopen MUST revert preview to committed Cat 0 on Left Rail with saved cursor!
    CHECK(ui::menuStep(menu, st, inDown));
    CHECK(ui::menuStep(menu, st, inDown));
    CHECK_EQ(2, static_cast<int>(st.railCursor));
    ui::menuEnsurePaneFocus(menu, st);
    CHECK(st.railFocus);
    CHECK_EQ(0, static_cast<int>(st.railCursor));
    CHECK_EQ(0, static_cast<int>(st.category));
    CHECK_EQ(ui::pages::P_GENERAL, ui::currentPage(st));
    CHECK_EQ(static_cast<int>(savedLabRow), static_cast<int>(st.cursor[ui::pages::P_GENERAL]));

    // 5. Commit Cat 1 (CPU) via Down -> A (Right blocked on rail), explore inside CPU, close & reopen ->
    //    lands on Left Rail at committed Cat 1 with saved CPU cursor ready for 1-tap A!
    CHECK(ui::menuStep(menu, st, inDown));
    CHECK(ui::menuStep(menu, st, inRight)); // Right blocked on rail
    CHECK(st.railFocus);
    CHECK(ui::menuStep(menu, st, inA));
    CHECK(!st.railFocus);
    CHECK_EQ(1, static_cast<int>(st.category));
    CHECK_EQ(1, static_cast<int>(st.committedCategory));
    CHECK_EQ(ui::pages::P_CPU, ui::currentPage(st));
    CHECK(ui::menuStep(menu, st, inDown));
    u8 savedCpuRow = st.cursor[ui::pages::P_CPU];
    ui::menuEnsurePaneFocus(menu, st);
    CHECK(st.railFocus);
    CHECK_EQ(1, static_cast<int>(st.railCursor));
    CHECK_EQ(1, static_cast<int>(st.category));
    CHECK_EQ(static_cast<int>(savedCpuRow), static_cast<int>(st.cursor[ui::pages::P_CPU]));

    // 6. Hover a utility row (Up wraps to bottom utility), Right ignored,
    //    close without confirming -> reopen reverts to committed Cat 1 (CPU) on Left Rail, NEVER stranded on utility row!
    CHECK(ui::menuStep(menu, st, inUp));
    CHECK(ui::menuStep(menu, st, inUp)); // wraps to utility row
    CHECK(st.railCursor >= menu.categoryCount);
    CHECK(ui::menuStep(menu, st, inRight)); // Right on utility row is a no-op
    CHECK(st.railFocus);
    ui::menuEnsurePaneFocus(menu, st);
    CHECK(st.railFocus);
    CHECK_EQ(1, static_cast<int>(st.railCursor));
    CHECK_EQ(1, static_cast<int>(st.category));
    CHECK_EQ(ui::pages::P_CPU, ui::currentPage(st));
    CHECK_EQ(static_cast<int>(savedCpuRow), static_cast<int>(st.cursor[ui::pages::P_CPU]));

    // 7. B on rail at committedCategory closes and keeps Left Rail ready for next open.
    CHECK(!ui::menuStep(menu, st, inB));
    CHECK(st.railFocus);
    CHECK_EQ(1, static_cast<int>(st.category));
    CHECK_EQ(ui::pages::P_CPU, ui::currentPage(st));

    // 8. Subpage depth preserved across Start close/reopen: reopens parked on Left Rail, A resumes in 1 tap!
    ui::menuReset(menu, st);
    const u8 ctrlSubPath[] = {ui::pages::P_CONTROLS};
    REQUIRE(ui::menuJump(menu, st, ctrlSubPath, 1));
    st.cursor[ui::pages::P_CONTROLS] = 17; // Reset Data
    CHECK(ui::menuStep(menu, st, inA));
    CHECK_EQ(1, static_cast<int>(st.depth));
    CHECK_EQ(ui::pages::P_RESET_DATA, ui::currentPage(st));
    ui::menuEnsurePaneFocus(menu, st);
    CHECK(st.railFocus);
    CHECK_EQ(1, static_cast<int>(st.depth));
    CHECK_EQ(ui::pages::P_RESET_DATA, ui::currentPage(st));
    CHECK(ui::menuStep(menu, st, inA)); // 1-tap A resumes parked submenu directly
    CHECK(!st.railFocus);
    CHECK_EQ(1, static_cast<int>(st.depth));
    CHECK_EQ(ui::pages::P_RESET_DATA, ui::currentPage(st));

    main::setExtraHooks(NULL);
}

TEST(extra_hooks, set_extra_hooks_enforces_abi_handshake)
{
    main::ExtraHooks good;
    main::initExtraHooks(good);
    good.alterRow = yes;

    // Valid handshake registers hooks and exposes them to main.
    CHECK(main::setExtraHooks(&good));
    CHECK(main::extraLoaded());
    CHECK(main::extraAlterRow());

    // Wrong magic is rejected and clears active hooks so stale pointers cannot run.
    main::ExtraHooks badMagic = good;
    badMagic.abiMagic ^= 1u;
    CHECK(!main::setExtraHooks(&badMagic));
    CHECK(!main::extraLoaded());
    CHECK(!main::extraAlterRow());

    // Wrong version is rejected.
    CHECK(main::setExtraHooks(&good));
    main::ExtraHooks badVer = good;
    badVer.abiVersion = static_cast<u16>(main::kExtraHooksVersion + 1u);
    CHECK(!main::setExtraHooks(&badVer));
    CHECK(!main::extraLoaded());

    // Wrong struct size (e.g. mismatched main/extra build) is rejected.
    CHECK(main::setExtraHooks(&good));
    main::ExtraHooks badSize = good;
    badSize.abiSize = static_cast<u16>(sizeof(main::ExtraHooks) - 4u);
    CHECK(!main::setExtraHooks(&badSize));
    CHECK(!main::extraLoaded());

    // Zero-initialized (untagged) struct is rejected.
    main::ExtraHooks untagged;
    memset(&untagged, 0, sizeof(untagged));
    untagged.alterRow = yes;
    CHECK(!main::setExtraHooks(&untagged));
    CHECK(!main::extraLoaded());

    // NULL detach succeeds cleanly.
    CHECK(main::setExtraHooks(NULL));
    CHECK(!main::extraLoaded());
}

static const char* s_mockFighterTechLabel = NULL;
static const char* mockFighterTechName() { return s_mockFighterTechLabel; }
static void dummyDiDraw(const tm::game::MatchState&) {}

TEST(lab_menu, phase4_general_lab_reorg_and_audit_contracts)
{
    bootLab();
    main::ExtraHooks hooks;
    main::initExtraHooks(hooks);
    hooks.diDraw = dummyDiDraw;
    hooks.fighterTechName = mockFighterTechName;
    main::setExtraHooks(&hooks);

    const ui::MenuDef& menu = ui::labMenu();
    ui::MenuState st;
    ui::menuReset(menu, st);
    ui::MenuInput inRight = {0, 0, 0, 1, false, false, false, false};
    ui::MenuInput inLeft = {0, 0, 1, 0, false, false, false, false};

    // 1. Unified Display > DI Display (row 2) maps Off/Live DI/Survival Guide/... cleanly into general.diDisplay + display.diVectorMode.
    const u8 dispPath[] = {ui::pages::P_DISPLAY};
    REQUIRE(ui::menuJump(menu, st, dispPath, 1));
    st.cursor[ui::pages::P_DISPLAY] = 2; // DI Display
    CHECK_EQ(0, static_cast<int>(main::settings().general.diDisplay));
    CHECK(ui::menuStep(menu, st, inRight)); // Off -> Live DI
    CHECK_EQ(1, static_cast<int>(main::settings().general.diDisplay));
    CHECK_EQ(static_cast<int>(main::kDiGuideOff), static_cast<int>(main::settings().display.diVectorMode));
    CHECK(ui::menuStep(menu, st, inRight)); // Live DI -> Survival Guide
    CHECK_EQ(1, static_cast<int>(main::settings().general.diDisplay));
    CHECK_EQ(static_cast<int>(main::kDiGuideSurvival), static_cast<int>(main::settings().display.diVectorMode));
    // Left steps cleanly back down to Off.
    CHECK(ui::menuStep(menu, st, inLeft));
    CHECK(ui::menuStep(menu, st, inLeft));
    CHECK_EQ(0, static_cast<int>(main::settings().general.diDisplay));
    CHECK_EQ(0, static_cast<int>(main::settings().display.diVectorMode));

    // 3. Controls default guardrails: Allow P+ Code Menu & Skip Ready... Go! default Off; Replay Takeover defaults On.
    CHECK_EQ(0, static_cast<int>(main::settings().controls.allowCodeMenu));
    CHECK_EQ(0, static_cast<int>(main::settings().controls.skipReadyGo));
    CHECK_EQ(1, static_cast<int>(main::settings().controls.replayTakeover));

    // 4. Show CPU OSDs defaults Off (0 = P1 Only) and toggles cleanly via P_OSD_MENU row 4.
    CHECK_EQ(0, static_cast<int>(main::settings().osdPresets.flags & main::kOsdFlagShowCpu));
    const u8 osdPath[] = {ui::pages::P_OSD_MENU};
    REQUIRE(ui::menuJump(menu, st, osdPath, 1));
    st.cursor[ui::pages::P_OSD_MENU] = 4; // Show CPU OSDs
    CHECK(ui::menuStep(menu, st, inRight));
    CHECK_EQ(static_cast<int>(main::kOsdFlagShowCpu), static_cast<int>(main::settings().osdPresets.flags & main::kOsdFlagShowCpu));
    CHECK(ui::menuStep(menu, st, inLeft));
    CHECK_EQ(0, static_cast<int>(main::settings().osdPresets.flags & main::kOsdFlagShowCpu));

    // 5. Character-aware Fighter Tech OSD row (promoted to row 4) renames dynamically for active fighter signature tech.
    s_mockFighterTechLabel = "JC Shine";
    CHECK(ui::pages::kOsdIndividual.options[4].enabled());
    CHECK(strcmp(ui::pages::kOsdIndividual.options[4].name, "Fighter: JC Shine") == 0);
    s_mockFighterTechLabel = "";
    CHECK(!ui::pages::kOsdIndividual.options[4].enabled());
    CHECK(strcmp(ui::pages::kOsdIndividual.options[4].name, "Fighter Tech: N/A") == 0);
    s_mockFighterTechLabel = NULL;
    CHECK(ui::pages::kOsdIndividual.options[4].enabled());
    CHECK(strcmp(ui::pages::kOsdIndividual.options[4].name, "Fighter Tech") == 0);

    // 6. Adaptive CPU skips Off (row 8 on P_CPU_COUNTERS).
    const u8 ctrPath[] = {ui::pages::P_CPU, ui::pages::P_CPU_COUNTERS};
    REQUIRE(ui::menuJump(menu, st, ctrPath, 2));
    main::settings().cpu.options.adaptiveMode = cpu::kAdaptiveTrack;
    st.cursor[ui::pages::P_CPU_COUNTERS] = 8; // Adaptive CPU
    ui::MenuInput inA = {0, 0, 0, 0, true, false, false, false};
    CHECK(ui::menuStep(menu, st, inLeft)); // Left from Track skips unavailable Off and stays on Track
    CHECK_EQ(static_cast<int>(cpu::kAdaptiveTrack), static_cast<int>(main::settings().cpu.options.adaptiveMode));
    CHECK(ui::menuStep(menu, st, inRight));
    CHECK_EQ(static_cast<int>(cpu::kAdaptiveActive), static_cast<int>(main::settings().cpu.options.adaptiveMode));
    CHECK(ui::menuStep(menu, st, inA)); // A wraps past unavailable Off straight to Track
    CHECK_EQ(static_cast<int>(cpu::kAdaptiveTrack), static_cast<int>(main::settings().cpu.options.adaptiveMode));

    // 7. Unified Depth-1 Random Slot Odds (P_SLOT_ODDS): Row 0 Player + 12 slots + Row 13 Equalize Odds!
    CHECK_EQ(14, static_cast<int>(ui::pages::kSlotOdds.count));
    main::settings().recording.manageSide = main::kSideHuman;
    ui::pages::syncSlotOddsSide();
    CHECK_EQ(static_cast<u16>(offsetof(main::Settings, recording.hmnChance[0])), ui::pages::kSlotOdds.options[1].offset);
    main::settings().recording.manageSide = main::kSideCpu;
    ui::pages::syncSlotOddsSide();
    CHECK_EQ(static_cast<u16>(offsetof(main::Settings, recording.cpuChance[0])), ui::pages::kSlotOdds.options[1].offset);
    main::settings().recording.manageSide = main::kSideHuman;
    ui::pages::syncSlotOddsSide();

    // 9. Curated Mode Contracts: Ledgedash Ledge Side/Restart Drill + Overlays & Bars > Ledgedash HUD,
    //    Crouch Cancelling dynamic CPU Move labels, and Spacing & % Jitter across all 10 curated scenarios.
    CHECK(extra::curatedMenuInstall(extra::kCurModeLedgedash, NULL));
    CHECK_EQ(7, static_cast<int>(ui::labMenu().pages[extra::kCurPageMain]->count));
    CHECK(strcmp(ui::labMenu().pages[extra::kCurPageMain]->options[0].name, "Start") == 0);
    {
        const char* const* startLbls = static_cast<const char* const*>(
            ui::labMenu().pages[extra::kCurPageMain]->options[0].data);
        REQUIRE(startLbls != NULL);
        CHECK(strcmp(startLbls[0], "Drop to Ledge") == 0);
        CHECK(strcmp(startLbls[1], "On Ledge") == 0);
        const char* startDesc = ui::menuScope()->optionDesc(extra::kCurPageMain, 0, NULL);
        REQUIRE(startDesc != NULL && startDesc[0] != '\0');
    }
    CHECK(strcmp(ui::labMenu().pages[extra::kCurPageMain]->options[1].name, "Ledge Side") == 0);
    CHECK(strcmp(ui::labMenu().pages[extra::kCurPageMain]->options[4].name, "Restart Drill") == 0);
    CHECK(!ui::menuScope()->hideOption(ui::pages::P_HUD_OVERLAYS, ui::pages::kHudOverlays.options[6])); // Ledgedash HUD visible
    CHECK(ui::menuScope()->hideOption(ui::pages::P_HUD_OVERLAYS, ui::pages::kHudOverlays.options[1]));  // CPU Action Overlays hidden in Solo

    CHECK(extra::curatedMenuInstall(extra::kCurModeCc, NULL));
    CHECK(strcmp(ui::labMenu().pages[extra::kCurPageMain]->options[0].name, "Situation") == 0);
    {
        const char* const* sitLbls = static_cast<const char* const*>(
            ui::labMenu().pages[extra::kCurPageMain]->options[0].data);
        REQUIRE(sitLbls != NULL);
        CHECK(strcmp(sitLbls[0], "Close Pressure") == 0);
        CHECK(strcmp(sitLbls[1], "CPU Dash-In") == 0);
        CHECK(strcmp(sitLbls[2], "Attack vs Grab") == 0);
        CHECK(strcmp(sitLbls[3], "CC Cutoff %") == 0);
    }
    CHECK(strcmp(ui::labMenu().pages[extra::kCurPageMain]->options[1].name, "CPU Attacks") == 0);
    CHECK(strcmp(ui::labMenu().pages[extra::kCurPageMain]->options[2].name, "P1 Damage") == 0);
    ui::pages::scenarioExtMenuState()->ccPreset = extra::kCcSitStanding;
    CHECK(ui::labMenu().pages[extra::kCurPageMain]->options[1].enabled == NULL);
    CHECK(ui::labMenu().pages[extra::kCurPageMain]->options[2].enabled != NULL);
    CHECK(ui::labMenu().pages[extra::kCurPageMain]->options[2].enabled());  // P1 Damage visible outside Cutoff Read
    ui::pages::scenarioExtMenuState()->ccPreset = extra::kCcSitCutoffRead;
    CHECK(!ui::labMenu().pages[extra::kCurPageMain]->options[2].enabled()); // P1 Damage hidden in Cutoff Read
    {
        const ui::Page* ccSub = ui::labMenu().pages[extra::kCurPageSub];
        bool hasRandDelay = false;
        int randPctIdx = -1;
        for (int r = 0; r < ccSub->count; r++)
        {
            if (strcmp(ccSub->options[r].name, "Random Delay") == 0) hasRandDelay = true;
            if (strcmp(ccSub->options[r].name, "Random %") == 0) randPctIdx = r;
        }
        CHECK(hasRandDelay);
        REQUIRE(randPctIdx >= 0);
        REQUIRE(ccSub->options[randPctIdx].enabled != NULL);
        CHECK(!ccSub->options[randPctIdx].enabled()); // hidden during Cutoff Read
        ui::pages::scenarioExtMenuState()->ccPreset = extra::kCcSitStanding;
        CHECK(ccSub->options[randPctIdx].enabled());  // visible outside Cutoff Read
    }

    for (u8 sc = 1u; sc <= 10u; sc++)
    {
        u8 mode = extra::curatedModeForScenario(sc);
        REQUIRE(extra::curatedMenuInstall(mode, NULL));
        const ui::Page* mainPg = ui::labMenu().pages[extra::kCurPageMain];
        const ui::Page* sub = ui::labMenu().pages[extra::kCurPageSub];
        bool hasAutoResetMain = false;
        bool hasJitterMain = false;
        for (int r = 0; r < mainPg->count; r++)
        {
            if (strcmp(mainPg->options[r].name, "Auto-Reset") == 0) hasAutoResetMain = true;
            if (strcmp(mainPg->options[r].name, "Random Spacing") == 0) hasJitterMain = true;
        }
        CHECK(hasAutoResetMain);
        CHECK(hasJitterMain);
        for (int r = 0; r < sub->count; r++)
        {
            CHECK(strcmp(sub->options[r].name, "Auto-Reset") != 0);
            CHECK(strcmp(sub->options[r].name, "Random Spacing") != 0);
        }
    }
    CHECK(extra::curatedMenuUninstall());

    main::setExtraHooks(NULL);
    storage::detach();
}

TEST(menu, stream_c_lab_cpu_menu_craft_and_guards)
{
    bootLab();

    // 1. Stage-relative tech / getup direction helpers (To Center / To Ledge).
    CHECK_EQ(1.0f, cpu::stageRelativeDir(-25.0f, 0.0f, true, 1.0f));
    CHECK_EQ(-1.0f, cpu::stageRelativeDir(-25.0f, 0.0f, false, 1.0f));
    CHECK_EQ(-1.0f, cpu::stageRelativeDir(25.0f, 0.0f, true, 1.0f));
    CHECK_EQ(1.0f, cpu::stageRelativeDir(25.0f, 0.0f, false, 1.0f));
    CHECK(cpu::techRollStickXStage(cpu::kTechToCenter, 1.0f, -30.0f, 0.0f, 0, true, 0, true, 0.2f, 0.75f) > 0.0f);
    CHECK(cpu::techRollStickXStage(cpu::kTechToLedge, 1.0f, -30.0f, 0.0f, 0, true, 0, true, 0.2f, 0.75f) < 0.0f);
    CHECK(cpu::techRollStickXStage(cpu::kTechToCenter, 1.0f, 30.0f, 0.0f, 0, true, 0, true, 0.2f, 0.75f) < 0.0f);
    CHECK(cpu::techRollStickXStage(cpu::kTechToLedge, 1.0f, 30.0f, 0.0f, 0, true, 0, true, 0.2f, 0.75f) > 0.0f);
    CHECK_EQ(7, static_cast<int>(cpu::kTechCount));
    CHECK_EQ(7, static_cast<int>(cpu::kGetupCount));

    // 2. Frame Advance / Frame Rewind conflict detection + sanitizeSettings cleanup.
    CHECK(main::frameAdvRewindConflict(main::kAdvanceL, main::kRewindL));
    CHECK(main::frameAdvRewindConflict(main::kAdvanceZ, main::kRewindZ));
    CHECK(!main::frameAdvRewindConflict(main::kAdvanceL, main::kRewindZ));
    CHECK(!main::frameAdvRewindConflict(main::kAdvanceL, main::kRewindNone));
    Settings& s = main::settings();
    s.controls.advanceButton = main::kAdvanceR;
    s.controls.rewindButton = main::kRewindR;
    s.display.hud = 99;
    main::sanitizeSettings(s);
    CHECK_EQ(static_cast<int>(main::kRewindNone), static_cast<int>(s.controls.rewindButton));
    CHECK_EQ(static_cast<int>(main::kMatchHudOff), static_cast<int>(s.display.hud));
    s.display.hud = main::kMatchHudOn;
    main::sanitizeSettings(s);
    CHECK_EQ(static_cast<int>(main::kMatchHudOn), static_cast<int>(s.display.hud));

    // 3. Plain-English odds formatter for percentage footer hints.
    char odds[24];
    ui::formatPlainOdds(0, odds, sizeof(odds));
    CHECK_STR("never", odds);
    ui::formatPlainOdds(100, odds, sizeof(odds));
    CHECK_STR("always", odds);
    ui::formatPlainOdds(5, odds, sizeof(odds));
    CHECK_STR("~1 in 20", odds);
    ui::formatPlainOdds(25, odds, sizeof(odds));
    CHECK_STR("1 in 4", odds);
    ui::formatPlainOdds(50, odds, sizeof(odds));
    CHECK_STR("1 in 2", odds);
    ui::formatPlainOdds(33, odds, sizeof(odds));
    CHECK_STR("~1 in 3", odds);
    ui::formatPlainOdds(75, odds, sizeof(odds));
    CHECK_STR("3 in 4", odds);

    // 4. P+TMM Crisp Wall-Tap on clamped kKindInt bounds (logs walltap, keeps sound 0 count unchanged).
    ui::MenuState st;
    ui::menuReset(ui::labMenu(), st);
    st.depth = 0;
    st.railFocus = false;
    st.stack[0] = ui::pages::P_GENERAL;
    st.cursor[ui::pages::P_GENERAL] = 0; // P1 Damage (0..999)
    s.general.playerPercent = 0;
    host::log::clear();
    ui::MenuInput leftIn = {0, 0, 1, 0, false, false, false, false};
    ui::menuStep(ui::labMenu(), st, leftIn);
    CHECK_EQ(5, static_cast<int>(ui::menu_detail::g_menuCore.anim.wallTapTick));
    CHECK_EQ(-1, static_cast<int>(ui::menu_detail::g_menuCore.anim.wallDir));
    CHECK_EQ(7, static_cast<int>(ui::menu_detail::g_menuCore.anim.wallFlashTick));
    CHECK_EQ(1, host::log::count("ui: walltap "));
    CHECK_EQ(0, sounds(game::kSoundMove));

    // 5. Dynamic Row-0 "Stop Move CPU" / "Stop Freeze CPU" escape hatch without shifting idle indices.
    CHECK(!ui::syncStopEscapeRow());
    CHECK(!ui::hasStopEscapeRow());
    CHECK_STR("P1 Damage", ui::labMenu().pages[ui::pages::P_GENERAL]->options[0].name);
    cpu::moveCpuToggle();
    CHECK(ui::syncStopEscapeRow());
    CHECK(ui::hasStopEscapeRow());
    CHECK_STR("Stop Move CPU", ui::labMenu().pages[ui::pages::P_GENERAL]->options[0].name);
    CHECK_STR("P1 Damage", ui::labMenu().pages[ui::pages::P_GENERAL]->options[1].name);
    st.cursor[ui::pages::P_GENERAL] = 0;
    ui::MenuInput aIn = {0, 0, 0, 0, true, false, false, false};
    ui::menuStep(ui::labMenu(), st, aIn);
    CHECK(!cpu::moveCpuActive());
    CHECK(!ui::hasStopEscapeRow());
    CHECK_STR("P1 Damage", ui::labMenu().pages[ui::pages::P_GENERAL]->options[0].name);

    // 6. Fade Over Fighters pure occlusion geometry + Tabular fixed-cell digit widths.
    const float fx[2] = {100.0f, 500.0f};
    const float fy[2] = {100.0f, 200.0f};
    CHECK_EQ(1.0f, ui::layout::fighterOcclusionScale(false, 80.0f, 80.0f, 150.0f, 130.0f, fx, fy, 2, 36.0f, 36.0f));
    CHECK_EQ(0.32f, ui::layout::fighterOcclusionScale(true, 80.0f, 80.0f, 150.0f, 130.0f, fx, fy, 2, 36.0f, 36.0f));
    CHECK_EQ(1.0f, ui::layout::fighterOcclusionScale(true, 260.0f, 260.0f, 320.0f, 300.0f, fx, fy, 2, 36.0f, 36.0f));

    host::canvas::clear();
    float w111 = gfx::textTabularWidth("111", 0.7f);
    float w888 = gfx::textTabularWidth("888", 0.7f);
    CHECK(w111 > 0.0f);
    CHECK_EQ(w111, w888);
    float wPctTab = gfx::textTabularWidth("95%", 0.7f);
    float wPctRaw = gfx::textWidth("95%", 0.7f);
    CHECK(wPctTab > 0.0f && wPctRaw > 0.0f);

    storage::detach();
}

TEST(lab_menu, menu_consolidation_empty_slot_skip_and_overlay_reset)
{
    bootLab();
    main::resetSettings();
    memset(ui::menuScratch(), 0, ui::kScratchBytes);

    const ui::MenuDef& menu = ui::labMenu();
    ui::MenuState st;
    ui::menuReset(menu, st);
    ui::MenuInput inRight = {0, 0, 0, 1, false, false, false, false};
    ui::MenuInput inLeft = {0, 0, 1, 0, false, false, false, false};

    // 1. Consolidated page & row counts match Lab Savestates + Lab Items subpage additions.
    CHECK_EQ(29, static_cast<int>(ui::pages::P_COUNT));
    CHECK_EQ(9, static_cast<int>(ui::pages::kFrameEditor.count));
    CHECK_EQ(3, static_cast<int>(menu.utilityCount)); // Reset Settings removed from rail

    // 2. Ground Counter wheel dynamically skips empty Slot 1..6 + Random Slot (25..31) when no slots recorded.
    const u8 ctrPath[] = {ui::pages::P_CPU, ui::pages::P_CPU_COUNTERS};
    REQUIRE(ui::menuJump(menu, st, ctrPath, 2));
    st.cursor[ui::pages::P_CPU_COUNTERS] = 1; // Ground Counter
    main::settings().cpu.options.counterGround = 24; // Dash Through (just before Slot 1 = 25)
    CHECK(ui::menuStep(menu, st, inRight));
    CHECK_EQ(32, static_cast<int>(main::settings().cpu.options.counterGround)); // jumped cleanly over 25..31 to Side B Away (32)
    // Also skips cut "Random Custom" (39) when stepping right from SH Dair (38).
    main::settings().cpu.options.counterGround = 38;
    CHECK(ui::menuStep(menu, st, inRight));
    CHECK_EQ(40, static_cast<int>(main::settings().cpu.options.counterGround)); // Random (40), skipped Random Custom (39)

    // 3. Action Overlays: 5-choice Preset (0=Off, 1=Actionable, 2=Audio Cues, 3=Movement, 4=Custom).
    const u8 ovPath[] = {ui::pages::P_DISPLAY, ui::pages::P_HUD_OVERLAYS, ui::pages::P_P1_OVERLAYS};
    REQUIRE(ui::menuJump(menu, st, ovPath, 3));
    st.cursor[ui::pages::P_P1_OVERLAYS] = 0; // Preset
    main::settings().overlay[0].preset = 0;
    CHECK(ui::menuStep(menu, st, inRight)); // Off -> Actionable (1)
    CHECK_EQ(1, static_cast<int>(main::settings().overlay[0].preset));
    CHECK_EQ(static_cast<int>(game::kOverlayGreen), static_cast<int>(main::settings().overlay[0].groups[game::kGroupActionable]));
    CHECK_EQ(static_cast<int>(game::kOverlayCyan), static_cast<int>(main::settings().overlay[0].groups[game::kGroupIasa]));
    CHECK_EQ(static_cast<int>(game::kOverlayRed), static_cast<int>(main::settings().overlay[0].groups[game::kGroupHitstun]));
    CHECK_EQ(static_cast<int>(game::kOverlayOrange), static_cast<int>(main::settings().overlay[0].groups[game::kGroupShieldStun]));
    CHECK_EQ(static_cast<int>(game::kOverlayRed), static_cast<int>(main::settings().overlay[0].groups[game::kGroupMissedLCancel]));
    CHECK(ui::menuStep(menu, st, inRight)); // Actionable -> Audio Cues (2)
    CHECK_EQ(2, static_cast<int>(main::settings().overlay[0].preset));
    CHECK_EQ(static_cast<int>(game::kOverlayNone), static_cast<int>(main::settings().overlay[0].groups[game::kGroupActionable]));
    CHECK_EQ(static_cast<int>(game::kOverlaySound), static_cast<int>(main::settings().overlay[0].groups[game::kGroupIasa]));
    CHECK_EQ(static_cast<int>(game::kOverlaySound), static_cast<int>(main::settings().overlay[0].groups[game::kGroupCanFastfall]));
    CHECK_EQ(static_cast<int>(game::kOverlaySound), static_cast<int>(main::settings().overlay[0].groups[game::kGroupMissedLCancel]));
    CHECK_EQ(static_cast<int>(game::kOverlaySound), static_cast<int>(main::settings().overlay[0].groups[game::kGroupLedgeActionable]));
    CHECK(ui::menuStep(menu, st, inRight)); // Audio Cues -> Movement (3)
    CHECK_EQ(3, static_cast<int>(main::settings().overlay[0].preset));
    CHECK_EQ(static_cast<int>(game::kOverlayGreen), static_cast<int>(main::settings().overlay[0].groups[game::kGroupWait]));
    CHECK_EQ(static_cast<int>(game::kOverlayCyan), static_cast<int>(main::settings().overlay[0].groups[game::kGroupDash]));
    CHECK_EQ(static_cast<int>(game::kOverlayBlue), static_cast<int>(main::settings().overlay[0].groups[game::kGroupRun]));
    CHECK_EQ(static_cast<int>(game::kOverlayOrange), static_cast<int>(main::settings().overlay[0].groups[game::kGroupIasa]));
    // Step back to Off (0) clears all 16 groups cleanly.
    CHECK(ui::menuStep(menu, st, inLeft));
    CHECK(ui::menuStep(menu, st, inLeft));
    CHECK(ui::menuStep(menu, st, inLeft));
    CHECK_EQ(0, static_cast<int>(main::settings().overlay[0].preset));
    for (int g = 0; g < main::kOverlayGroups; g++)
    {
        CHECK_EQ(static_cast<int>(game::kOverlayNone), static_cast<int>(main::settings().overlay[0].groups[g]));
    }
    CHECK_EQ(1, static_cast<int>(game::kOverlaySound));

    // 4. Unified Depth-1 Random Slot Odds (P_SLOT_ODDS) follows Player (HMN vs CPU) on rows 1..12.
    main::settings().recording.hmnChance[0] = 60;
    main::settings().recording.cpuChance[0] = 25;
    main::settings().recording.manageSide = 0; // HMN
    ui::pages::syncSlotOddsSide();
    CHECK_EQ(60, ui::optionValue(menu, ui::pages::kSlotOdds.options[1]));
    main::settings().recording.manageSide = 1; // CPU
    ui::pages::syncSlotOddsSide();
    CHECK_EQ(25, ui::optionValue(menu, ui::pages::kSlotOdds.options[1]));

    // 5. Curated and General Lab menu gates:
    //    (a) Combo Lab: switching Combo Escape -> Counter seeds non-zero default counters when all 3 were 0.
    main::setExtraHooks(&kNoHooks);
    ui::pages::ScenarioMenuState* sm = ui::pages::scenarioMenuState();
    memset(static_cast<void*>(sm), 0, sizeof(*sm));
    sm->preset = ui::pages::kPresetComboLab;
    main::settings().cpu.options.counterGround = 0;
    main::settings().cpu.options.counterAir = 0;
    main::settings().cpu.options.counterShield = 0;
    main::settings().comboTrainer.postHitstunEscape = main::kComboEscapeJump;
    st.railFocus = false;
    st.depth = 0;
    st.stack[0] = ui::pages::P_SCENARIOS;
    st.cursor[ui::pages::P_SCENARIOS] = 4; // Combo Escape
    CHECK(ui::menuStep(menu, st, inRight)); // Jump Out -> Counter
    CHECK_EQ(static_cast<int>(main::kComboEscapeCounter), static_cast<int>(main::settings().comboTrainer.postHitstunEscape));
    CHECK(main::settings().cpu.options.counterGround != 0);
    CHECK(main::settings().cpu.options.counterAir != 0);
    CHECK(main::settings().cpu.options.counterShield != 0);

    //    (b) Shield Drop: On Plat Pressure (4) hides both CPU Spacing (36) and CPU Facing (37); Off (7) hides CPU Facing only.
    sm->preset = ui::pages::kPresetShieldDrop;
    sm->shieldDropAttack = 0; // Full Hop U-Air
    CHECK(ui::pages::kScenarios.options[36].enabled());
    CHECK(ui::pages::kScenarios.options[37].enabled());
    sm->shieldDropAttack = 4; // On Plat Pressure
    CHECK(!ui::pages::kScenarios.options[36].enabled());
    CHECK(!ui::pages::kScenarios.options[37].enabled());
    sm->shieldDropAttack = 7; // Off
    CHECK(ui::pages::kScenarios.options[36].enabled());
    CHECK(!ui::pages::kScenarios.options[37].enabled());

    //    (c) Grab Defense: Stand (P1 Grabs) hides P1 Damage (41).
    sm->preset = ui::pages::kPresetGrabDefense;
    sm->grabAction = 1; // Random Throw
    CHECK(ui::pages::kScenarios.options[41].enabled());
    sm->grabAction = 6; // Stand (P1 Grabs)
    CHECK(!ui::pages::kScenarios.options[41].enabled());

    //    (d) Ledgetech: Difficulty hides in grounded Always Active, shows in Timed or Offstage D-Air.
    sm->preset = ui::pages::kPresetLedgetech;
    sm->ledgetechTiming = 0; // Always Active
    sm->ledgetechAttack = extra::kLtAtkFsmash;
    CHECK(extra::curatedMenuInstall(extra::kCurModeLedgetech, NULL));
    const ui::Page* ltMain = ui::labMenu().pages[extra::kCurPageMain];
    REQUIRE(ltMain != NULL);
    int diffRow = -1;
    for (int r = 0; r < ltMain->count; r++)
    {
        if (ltMain->options[r].name != NULL && strcmp(ltMain->options[r].name, "Difficulty") == 0) diffRow = r;
    }
    REQUIRE(diffRow >= 0 && ltMain->options[diffRow].enabled != NULL);
    CHECK(!ltMain->options[diffRow].enabled()); // Grounded + Always Active -> hidden!
    sm->ledgetechTiming = 1; // Timed
    CHECK(ltMain->options[diffRow].enabled());
    sm->ledgetechTiming = 0;
    sm->ledgetechAttack = extra::kLtAtkOffDair; // Offstage D-Air
    CHECK(ltMain->options[diffRow].enabled());
    CHECK(extra::curatedMenuUninstall());

    sm->preset = ui::pages::kPresetOff;
    main::setExtraHooks(NULL);
    storage::detach();
}

TEST(menu, fast_step_page_jump_and_curated_z_reset_parity)
{
    // 1. Coarse +/-10 stepping on wide kKindInt (max - min >= 30) and +/-1 on narrow kKindInt.
    static u16 vals[2] = {0, 0};
    struct FastVals {
        static u8* ptr() { return reinterpret_cast<u8*>(vals); }
    };
    static const ui::Option kRows[] = {
        {ui::kKindInt, ui::kFlagHalf, 0, 0, 999, 0, 0, "Damage", "%d%%", NULL, NULL, NULL},
        {ui::kKindInt, ui::kFlagHalf, 2, 0, 20, 0, 0, "Narrow", "%d", NULL, NULL, NULL},
        {ui::kKindInt, ui::kFlagHalf, 2, 0, 20, 0, 0, "Row 2", "%d", NULL, NULL, NULL},
        {ui::kKindInt, ui::kFlagHalf, 2, 0, 20, 0, 0, "Row 3", "%d", NULL, NULL, NULL},
        {ui::kKindInt, ui::kFlagHalf, 2, 0, 20, 0, 0, "Row 4", "%d", NULL, NULL, NULL},
        {ui::kKindInt, ui::kFlagHalf, 2, 0, 20, 0, 0, "Row 5", "%d", NULL, NULL, NULL},
        {ui::kKindInt, ui::kFlagHalf, 2, 0, 20, 0, 0, "Row 6", "%d", NULL, NULL, NULL},
        {ui::kKindInt, ui::kFlagHalf, 2, 0, 20, 0, 0, "Row 7", "%d", NULL, NULL, NULL},
    };
    static const ui::Page kPage = {"Fast", kRows, 8, {0, 0, 0}};
    static const ui::Page* const kPages[] = {&kPage};
    static const ui::MenuDef kDef = {kPages, 1, FastVals::ptr};

    ui::MenuState st;
    ui::menuReset(kDef, st);
    vals[0] = 3;
    vals[1] = 5;

    ui::MenuInput inFastRight;
    memset(&inFastRight, 0, sizeof(inFastRight));
    inFastRight.right = 1;
    inFastRight.fastStep = true;
    ui::MenuInput inFastLeft;
    memset(&inFastLeft, 0, sizeof(inFastLeft));
    inFastLeft.left = 1;
    inFastLeft.fastStep = true;
    // Wide row (span 999 >= 30): 3 -> 10 -> 20, and 995 -> 999 clamp, and 20 -> 10 -> 0.
    CHECK(ui::menuStep(kDef, st, inFastRight));
    CHECK_EQ(10, static_cast<int>(vals[0]));
    CHECK(ui::menuStep(kDef, st, inFastRight));
    CHECK_EQ(20, static_cast<int>(vals[0]));
    vals[0] = 995;
    CHECK(ui::menuStep(kDef, st, inFastRight));
    CHECK_EQ(999, static_cast<int>(vals[0]));
    CHECK(ui::menuStep(kDef, st, inFastLeft));
    CHECK_EQ(990, static_cast<int>(vals[0]));

    // Narrow row (span 20 < 30): fastStep stays +/-1.
    st.cursor[0] = 1;
    CHECK(ui::menuStep(kDef, st, inFastRight));
    CHECK_EQ(6, static_cast<int>(vals[1]));
    CHECK(ui::menuStep(kDef, st, inFastLeft));
    CHECK_EQ(5, static_cast<int>(vals[1]));

    // 2. C-Stick 5-row page jump clamps at bounds and fires wall-tap sound at edges.
    st.cursor[0] = 0;
    ui::MenuInput inPageDown;
    memset(&inPageDown, 0, sizeof(inPageDown));
    inPageDown.pageStep = 1;
    ui::MenuInput inPageUp;
    memset(&inPageUp, 0, sizeof(inPageUp));
    inPageUp.pageStep = -1;
    CHECK(ui::menuStep(kDef, st, inPageDown));
    CHECK_EQ(5, static_cast<int>(st.cursor[0]));
    CHECK(ui::menuStep(kDef, st, inPageDown));
    CHECK_EQ(7, static_cast<int>(st.cursor[0]));
    CHECK(ui::menuStep(kDef, st, inPageDown)); // At bottom edge: menu stays open, no wrap, stays at 7
    CHECK_EQ(7, static_cast<int>(st.cursor[0]));
    CHECK(ui::menuStep(kDef, st, inPageUp));
    CHECK_EQ(2, static_cast<int>(st.cursor[0]));
    CHECK(ui::menuStep(kDef, st, inPageUp));
    CHECK_EQ(0, static_cast<int>(st.cursor[0]));
    CHECK(ui::menuStep(kDef, st, inPageUp)); // At top edge: menu stays open, no wrap, stays at 0
    CHECK_EQ(0, static_cast<int>(st.cursor[0]));

    // 3. All 18 Curated Modes wire Start -> Z cleanly ("Restart Run", "Restart Drill", or "Reset Rep").
    bootLab();
    for (u8 mode = extra::kCurModeBtt; mode < extra::kCurModeCount; mode++)
    {
        CHECK(extra::curatedMenuInstall(mode, NULL));
        const ui::MenuScope* sc = ui::menuScope();
        REQUIRE(sc != NULL);
        CHECK(sc->onZAction != NULL);
        const char* wantZ = (mode == extra::kCurModeBtt)
                                ? "Restart Run"
                                : (((mode >= extra::kCurModeComboLab && mode <= extra::kCurModeGrabDefense)
                                    || mode == extra::kCurModeCharTraining)
                                       ? "Reset Rep"
                                       : "Restart Drill");
        CHECK(sc->zActionLabel != NULL && strcmp(sc->zActionLabel, wantZ) == 0);
        if (mode == extra::kCurModeTechchase)
        {
            const ui::Page* sub = ui::labMenu().pages[extra::kCurPageSub];
            REQUIRE(sub != NULL && sub->count == 17);
            CHECK(strcmp(sub->options[1].name, "Move CPU") == 0);
            CHECK(strcmp(sub->options[2].name, "Move Player") == 0);
        }
    }
    CHECK(extra::curatedMenuUninstall());
    storage::detach();
}

TEST(lab_menu, pass_c_directional_walltap_leftmost_defaults_and_curated_copy_contract)
{
    bootLab();
    main::setExtraHooks(&kNoHooks);
    const ui::MenuDef& menu = ui::labMenu();
    ui::MenuState st;
    ui::menuReset(menu, st);

    ui::MenuInput inA = {0, 0, 0, 0, true, false, false, false};
    ui::MenuInput inLeft = {0, 0, 1, 0, false, false, false, false};
    ui::MenuInput inRight = {0, 0, 0, 1, false, false, false, false};

    // 1. Directional Left/Right + Crisp Wall-Tap on Toggle and Choice; A wraps/toggles.
    const u8 dispPath[] = {ui::pages::P_DISPLAY};
    REQUIRE(ui::menuJump(menu, st, dispPath, 1));
    st.cursor[ui::pages::P_DISPLAY] = 12; // Match HUD (leftmost default On = 0)
    CHECK_EQ(static_cast<int>(main::kMatchHudOn), static_cast<int>(main::settings().display.hud));
    host::log::clear();
    CHECK(ui::menuStep(menu, st, inLeft)); // Left at leftmost (On = 0) -> wall-tap, no wrap
    CHECK_EQ(static_cast<int>(main::kMatchHudOn), static_cast<int>(main::settings().display.hud));
    CHECK(host::log::contains("ui: walltap"));
    CHECK(ui::menuStep(menu, st, inRight)); // On -> Timer Only (1)
    CHECK_EQ(static_cast<int>(main::kMatchHudTimerOnly), static_cast<int>(main::settings().display.hud));
    CHECK(ui::menuStep(menu, st, inRight)); // Timer Only -> Off (2)
    CHECK_EQ(static_cast<int>(main::kMatchHudOff), static_cast<int>(main::settings().display.hud));
    host::log::clear();
    CHECK(ui::menuStep(menu, st, inRight)); // Right at rightmost (Off = 2) -> wall-tap, no wrap
    CHECK_EQ(static_cast<int>(main::kMatchHudOff), static_cast<int>(main::settings().display.hud));
    CHECK(host::log::contains("ui: walltap"));
    CHECK(ui::menuStep(menu, st, inA)); // A wraps Off (2) -> On (0)
    CHECK_EQ(static_cast<int>(main::kMatchHudOn), static_cast<int>(main::settings().display.hud));

    // Toggle directionality on Move Staling (P_GENERAL row 6, default On = 1).
    const u8 genPath[] = {ui::pages::P_GENERAL};
    REQUIRE(ui::menuJump(menu, st, genPath, 1));
    st.cursor[ui::pages::P_GENERAL] = 6;
    CHECK_EQ(1, static_cast<int>(main::settings().general.moveStaling));
    host::log::clear();
    CHECK(ui::menuStep(menu, st, inRight)); // Right on On -> wall-tap
    CHECK_EQ(1, static_cast<int>(main::settings().general.moveStaling));
    CHECK(host::log::contains("ui: walltap"));
    CHECK(ui::menuStep(menu, st, inLeft)); // Left -> Off (0)
    CHECK_EQ(0, static_cast<int>(main::settings().general.moveStaling));
    host::log::clear();
    CHECK(ui::menuStep(menu, st, inLeft)); // Left on Off -> wall-tap
    CHECK_EQ(0, static_cast<int>(main::settings().general.moveStaling));
    CHECK(host::log::contains("ui: walltap"));
    CHECK(ui::menuStep(menu, st, inA)); // A toggles Off -> On
    CHECK_EQ(1, static_cast<int>(main::settings().general.moveStaling));

    // 2. Curated modes: zero slashes in mode titles, full Preferences tab, Stage & Speed vs Stage & Rules,
    //    no Random % on Shield Pressure / Shield Drop, Defense Random Delay present on Shield Pressure,
    //    and honest grounded/NoDi footers.
    for (u8 m = extra::kCurModeBtt; m < extra::kCurModeCount; m++)
    {
        REQUIRE(extra::curatedMenuInstall(m, NULL));
        const ui::MenuDef& cm = ui::labMenu();
        CHECK(strchr(cm.tabLabels[0], '/') == NULL);
        CHECK(strchr(cm.pages[extra::kCurPageMain]->title, '/') == NULL);
        CHECK_STR("Preferences", cm.tabLabels[3]);
        const ui::MenuScope* sc = ui::menuScope();
        REQUIRE(sc != NULL && sc->optionDesc != NULL);
        const ui::Page* sub = cm.pages[extra::kCurPageSub];
        REQUIRE(sub != NULL);
        bool hasRandPct = false;
        bool hasPlats = false;
        for (int r = 0; r < sub->count; r++)
        {
            if (strcmp(sub->options[r].name, "Random %") == 0) hasRandPct = true;
            if (strcmp(sub->options[r].name, "Platforms") == 0) hasPlats = true;
        }
        if (m == extra::kCurModeShieldPressure || m == extra::kCurModeShieldDrop)
        {
            CHECK(!hasRandPct);
        }
        else if (m >= extra::kCurModeComboLab && m <= extra::kCurModeGrabDefense)
        {
            CHECK(hasRandPct);
        }
        // Grounded modes must never mention "platforms" in their subpage description.
        const ui::Page* mainP = cm.pages[extra::kCurPageMain];
        for (int r = 0; r < mainP->count; r++)
        {
            if (mainP->options[r].kind == ui::kKindMenu && mainP->options[r].max == extra::kCurPageSub)
            {
                const char* subDesc = sc->optionDesc(extra::kCurPageMain, static_cast<u8>(r), &mainP->options[r]);
                REQUIRE(subDesc != NULL);
                if (!hasPlats) CHECK(strstr(subDesc, "platform") == NULL);
            }
        }
        // kCurVisNoDi modes must never mention "DI Display" on Visuals rail description.
        bool hasDiRow = false;
        const ui::Page* visP = cm.pages[extra::kCurPageVisuals];
        for (int r = 0; r < visP->count; r++)
        {
            if (strcmp(visP->options[r].name, "DI Display") == 0) hasDiRow = true;
        }
        const char* visDesc = sc->optionDesc(0xFFu, 1u, NULL);
        REQUIRE(visDesc != NULL);
        if (!hasDiRow) CHECK(strstr(visDesc, "DI Display") == NULL);
    }

    // Shield Pressure Tab 0 has Random Delay visible only when Role == Defense.
    REQUIRE(extra::curatedMenuInstall(extra::kCurModeShieldPressure, NULL));
    const ui::Page* spMain = ui::labMenu().pages[extra::kCurPageMain];
    int rdIdx = -1;
    for (int r = 0; r < spMain->count; r++)
    {
        if (strcmp(spMain->options[r].name, "Random Delay") == 0) rdIdx = r;
    }
    REQUIRE(rdIdx >= 0);
    ui::pages::scenarioMenuState()->shieldRole = 0; // Offense
    CHECK(!spMain->options[rdIdx].enabled());
    ui::pages::scenarioMenuState()->shieldRole = 1; // Defense
    CHECK(spMain->options[rdIdx].enabled());

    CHECK(extra::curatedMenuUninstall());
    main::setExtraHooks(NULL);
    storage::detach();
}

TEST(lab_menu, playtest_polish_rail_entry_parked_resume_and_dynamic_footers)
{
    bootLab();
    main::setExtraHooks(&kNoHooks);
    const ui::MenuDef& menu = ui::labMenu();
    ui::MenuState st;
    ui::menuReset(menu, st);
    ui::MenuInput inA = {0, 0, 0, 0, true, false, false, false};
    ui::MenuInput inDown = {0, 1, 0, 0, false, false, false, false};
    ui::MenuInput inRight = {0, 0, 0, 1, false, false, false, false};

    // 1. Consistent Left-Rail entry + Right blocked on Left Rail.
    CHECK(st.railFocus);
    CHECK(ui::menuStep(menu, st, inRight));
    CHECK(st.railFocus);

    // 2. Depth-2 parked submenu preservation: enter Display > Overlays & Bars > Fighter Bars,
    //    close via menuEnsurePaneFocus -> lands on Left Rail with anchored "Training Lab" header,
    //    honest [A] Open + [B] Close footer (no lying [B] Back or redundant [START] Close),
    //    and ZERO competing highlight bar on the inactive right pane; A opens depth 2 in 1 tap;
    //    moving to another category on Left Rail keeps "Training Lab" anchored and clears parked depth to 0.
    const u8 d2Path[] = {ui::pages::P_DISPLAY, ui::pages::P_HUD_OVERLAYS, ui::pages::P_COMBO_METERS};
    REQUIRE(ui::menuJump(menu, st, d2Path, 3));
    st.cursor[ui::pages::P_COMBO_METERS] = 2; // Invincibility
    ui::menuEnsurePaneFocus(menu, st);
    CHECK(st.railFocus);
    CHECK_EQ(2, static_cast<int>(st.depth));
    CHECK_EQ(ui::pages::P_COMBO_METERS, ui::currentPage(st));

    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(menuCanvasDrew("Training Lab"));
    CHECK(menuCanvasDrew("Open"));
    CHECK(menuCanvasDrew("Close"));
    CHECK(!menuCanvasDrew("Resume"));
    CHECK(!menuCanvasDrew("Back"));
    CHECK(!menuCanvasDrew("START"));
    CHECK(menuCanvasDrew("Return to Overhead Indicators."));
    CHECK(menuCanvasDrew("Display"));
    CHECK(menuCanvasDrew("Overlays & Cues"));
    CHECK(menuCanvasDrew("Overhead Indicators"));
    CHECK(menuCanvasDrew(">"));
    // Flush pane-width subpage header rule draws at depth > 0 across kRailPaneLeft..kLabInnerRight.
    bool sawSubHdrRule = false;
    int rightPaneHighlightBars = 0;
    const gfx::Rgba subHdrRuleCol = ui::menuPalette(main::kMenuAccentTeal).divider;
    for (int i = 0; i < host::canvas::rects(); i++)
    {
        const host::canvas::Rect& r = host::canvas::rect(i);
        if (r.color == subHdrRuleCol && r.y >= ui::style::kRailSubHdrBottom - 0.5f
            && r.y <= ui::style::kRailSubHdrBottom + 0.5f
            && r.height >= ui::style::kFibHair - 0.5f && r.height <= ui::style::kFibHair + 0.5f)
        {
            sawSubHdrRule = true;
        }
        if (r.x >= ui::style::kRailPaneLeft && r.width > 120.0f && r.height >= 18.0f && r.height <= 30.0f
            && (r.color == ui::style::kLabFocusGold || r.color == ui::style::kLabPillFocusTop))
        {
            rightPaneHighlightBars++;
        }
    }
    CHECK(sawSubHdrRule);
    CHECK_EQ(0, rightPaneHighlightBars);
    CHECK_EQ(0x1B8338FFu, ui::style::kLabPillOnTop);
    CHECK_EQ(0x115B25FFu, ui::style::kLabPillOnBot);

    // 1-tap A resumes parked depth-2 submenu at exact saved cursor; inside subpage footer switches to [B] Back + [START] Close.
    CHECK(ui::menuStep(menu, st, inA));
    CHECK(!st.railFocus);
    CHECK_EQ(2, static_cast<int>(st.depth));
    CHECK_EQ(ui::pages::P_COMBO_METERS, ui::currentPage(st));
    CHECK_EQ(2, static_cast<int>(st.cursor[ui::pages::P_COMBO_METERS]));
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(menuCanvasDrew("Training Lab"));
    CHECK(menuCanvasDrew("Overhead Indicators"));
    CHECK(menuCanvasDrew("Back"));
    CHECK(menuCanvasDrew("START"));

    // Close again, then move down off Display on Left Rail -> parked depth clears cleanly to 0,
    // cyan header stays permanently anchored to "Training Lab", flush subpage header disappears,
    // and footer shows [B] Back (returns to Display).
    ui::menuEnsurePaneFocus(menu, st);
    CHECK(st.railFocus);
    CHECK_EQ(2, static_cast<int>(st.depth));
    CHECK(ui::menuStep(menu, st, inDown));
    CHECK_EQ(0, static_cast<int>(st.depth));
    CHECK_EQ(ui::pages::P_OSD_MENU, ui::currentPage(st));
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(menuCanvasDrew("Training Lab"));
    CHECK(menuCanvasDrew("Back"));
    CHECK(menuCanvasDrew("START"));
    bool sawDepth0SubRule = false;
    for (int i = 0; i < host::canvas::rects(); i++)
    {
        const host::canvas::Rect& r = host::canvas::rect(i);
        if (r.color == subHdrRuleCol && r.y >= ui::style::kRailSubHdrBottom - 0.5f
            && r.y <= ui::style::kRailSubHdrBottom + 0.5f
            && r.height >= ui::style::kFibHair - 0.5f && r.height <= ui::style::kFibHair + 0.5f)
        {
            sawDepth0SubRule = true;
        }
    }
    CHECK(!sawDepth0SubRule);

    // Curated mode (Edgeguard): scrolling Left Rail to Visuals / OSDs / Preferences / utility keeps cyan header anchored to "Edgeguard".
    REQUIRE(extra::curatedMenuInstall(extra::kCurModeEdgeguard, NULL));
    {
        ui::MenuState egSt;
        ui::menuReset(ui::labMenu(), egSt);
        CHECK(egSt.railFocus);
        for (u8 rc = 0; rc < 5; rc++)
        {
            egSt.railCursor = rc;
            host::canvas::clear();
            ui::menuDraw(ui::labMenu(), egSt);
            bool headerAnchored = false;
            for (int i = 0; i < host::canvas::runs(); i++)
            {
                const host::canvas::Run& tr = host::canvas::run(i);
                if (tr.y < ui::style::kRailHeaderBottom && strstr(tr.text, "Edgeguard") != NULL)
                {
                    headerAnchored = true;
                }
            }
            CHECK(headerAnchored);
        }
    }
    CHECK(extra::curatedMenuUninstall());

    // 3. Dynamic live-key footer descriptions for Lab > Frame Advance and CPU > Move CPU.
    const u8 genPath[] = {ui::pages::P_GENERAL};
    REQUIRE(ui::menuJump(menu, st, genPath, 1));
    st.cursor[ui::pages::P_GENERAL] = 4; // Frame Advance
    main::settings().controls.advanceButton = main::kAdvanceZ;
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(menuCanvasDrew("Step frame-by-frame (Z to advance; rebind in Controls)."));
    main::settings().controls.advanceButton = main::kAdvanceL;
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(menuCanvasDrew("Step frame-by-frame (L to advance; rebind in Controls)."));

    const u8 cpuPath[] = {ui::pages::P_CPU};
    REQUIRE(ui::menuJump(menu, st, cpuPath, 1));
    st.cursor[ui::pages::P_CPU] = 21; // Move CPU
    main::settings().controls.dpadDown = main::kDownPlaceCpu;
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(menuCanvasDrew("Position CPU freely (or tap D-Pad Down to Place CPU in front)."));
    // Sideways Wiimote adapts dynamic Frame Advance, Place CPU, and pill labels cleanly.
    st.controllerType = 2u; // gfPadType::WIIMOTE
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(menuCanvasDrew("Position CPU freely (or hold - + D-Pad Down to Place CPU)."));
    st.controllerType = 0u;
    main::settings().controls.dpadDown = main::kDownFrameAdvance;
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(menuCanvasDrew("Reposition the CPU fighter directly on stage with your stick."));

    main::setExtraHooks(NULL);
    storage::detach();
}

TEST(lab_menu, same_frame_ab_does_not_double_act_and_reset_data_disarms_on_horizontal)
{
    bootLab();
    const ui::MenuDef& menu = ui::labMenu();
    ui::MenuState st;
    ui::menuReset(menu, st);
    main::settings().controls.menuStyle = main::kMenuStyleRail;

    // Rail focus: pressing A+B on the same frame enters Lab category without closing the menu.
    st.railFocus = true;
    st.railCursor = 0;
    ui::MenuInput inAB = {0, 0, 0, 0, true, true, false, false};
    CHECK(ui::menuStep(menu, st, inAB));
    CHECK(!st.railFocus);

    // Pane focus: pressing A+B on a submenu row enters submenu without immediately backing out.
    const u8 ctrlPath[] = {ui::pages::P_CONTROLS};
    REQUIRE(ui::menuJump(menu, st, ctrlPath, 1));
    int resetRow = -1;
    const ui::Page* ctrlPg = menu.pages[ui::pages::P_CONTROLS];
    for (int i = 0; i < ctrlPg->count; i++)
    {
        if (ctrlPg->options[i].kind == ui::kKindMenu && ctrlPg->options[i].max == ui::pages::P_RESET_DATA)
        {
            resetRow = i;
            break;
        }
    }
    REQUIRE(resetRow >= 0);
    st.cursor[ui::pages::P_CONTROLS] = static_cast<u8>(resetRow);
    CHECK(ui::menuStep(menu, st, inAB));
    CHECK_EQ(ui::pages::P_RESET_DATA, ui::currentPage(st));

    // P_RESET_DATA: arming row 0 with A, then pressing Right disarms confirm so next A re-arms instead of firing.
    ui::MenuInput inA = {0, 0, 0, 0, true, false, false, false};
    ui::MenuInput inRight = {0, 0, 0, 1, false, false, false, false};
    st.cursor[ui::pages::P_RESET_DATA] = 0;
    main::settings().general.playerPercent = 42;
    CHECK(ui::menuStep(menu, st, inA)); // arms confirm
    CHECK_EQ(42, static_cast<int>(main::settings().general.playerPercent));
    CHECK(ui::menuStep(menu, st, inRight)); // must disarm
    CHECK(ui::menuStep(menu, st, inA)); // re-arms, must NOT wipe playerPercent!
    CHECK_EQ(42, static_cast<int>(main::settings().general.playerPercent));

    ui::pages::clearResetDataConfirm();
    storage::detach();
}

TEST(lab_menu, savestates_subpage_navigation_slot_stepper_rng_and_curated_hide)
{
    bootLab();
    const ui::MenuDef& menu = ui::labMenu();
    ui::MenuState st;
    ui::menuReset(menu, st);
    savestate::selectSlot(0);

    // 1. Navigate Lab -> Savestates (row 2) -> Depth 1 P_SAVESTATES (7 rows).
    const u8 ssPath[] = {ui::pages::P_GENERAL, ui::pages::P_SAVESTATES};
    REQUIRE(ui::menuJump(menu, st, ssPath, 2));
    CHECK_EQ(ui::pages::P_SAVESTATES, ui::currentPage(st));
    const ui::Page& ss = *menu.pages[ui::pages::P_SAVESTATES];
    REQUIRE(ss.count == 7);
    for (u8 r = 0; r < ss.count; r++)
    {
        const char* d = extra::optionDesc(ui::pages::P_SAVESTATES, r);
        REQUIRE(d != NULL && d[0] != '\0');
    }

    // 2. Savestate Slot (row 0) steps Left/Right with edges, wraps on A, and shows Saved/Empty.
    ui::MenuInput inLeft = {0, 0, 1, 0, false, false, false, false};
    ui::MenuInput inRight = {0, 0, 0, 1, false, false, false, false};
    ui::MenuInput inA = {0, 0, 0, 0, true, false, false, false};
    st.cursor[ui::pages::P_SAVESTATES] = 0;
    CHECK(ss.options[0].enabled());
    CHECK_STR("Slot 1 (Saved)", static_cast<const char*>(ss.options[0].data));
    bool atMin = false, atMax = false;
    ui::pages::savestateSlotEdges(atMin, atMax);
    CHECK(atMin && !atMax);
    CHECK(ui::menuStep(menu, st, inRight));
    CHECK_EQ(1, savestate::selectedSlot());
    CHECK_STR("Slot 2 (Empty)", static_cast<const char*>(ss.options[0].data));
    // Empty slot disables Load State (row 2) and Save Slot to SD (row 3).
    CHECK(!ss.options[2].enabled());
    CHECK(!ss.options[3].enabled());
    // Step to last slot (slot 3 = Slot 4) and wrap to Slot 1 via A.
    CHECK(ui::menuStep(menu, st, inRight));
    CHECK(ui::menuStep(menu, st, inRight));
    CHECK_EQ(3, savestate::selectedSlot());
    ui::pages::savestateSlotEdges(atMin, atMax);
    CHECK(!atMin && atMax);
    CHECK(ui::menuStep(menu, st, inA));
    CHECK_EQ(0, savestate::selectedSlot());
    CHECK(ss.options[2].enabled());

    // 3. Savestate RNG (row 5) defaults Exact (0) and toggles to Fresh (1).
    CHECK_EQ(static_cast<int>(main::kSavestateRngExact), static_cast<int>(main::settings().recording.savestateRng));
    st.cursor[ui::pages::P_SAVESTATES] = 5;
    CHECK(ui::menuStep(menu, st, inRight));
    CHECK_EQ(static_cast<int>(main::kSavestateRngFresh), static_cast<int>(main::settings().recording.savestateRng));
    CHECK(ui::menuStep(menu, st, inLeft));
    CHECK_EQ(static_cast<int>(main::kSavestateRngExact), static_cast<int>(main::settings().recording.savestateRng));

    // 4. Submenu summary reports active slot status concisely (<= 15 chars).
    char sumBuf[32];
    const char* sum = extra::menuSubmenuSummary(ui::pages::P_SAVESTATES, sumBuf, sizeof(sumBuf));
    REQUIRE(sum != NULL);
    CHECK_STR("Slot 1 (Saved)", sum);

    storage::detach();
}

static bool alwaysFalseGate() { return false; }

TEST(lab_menu, signed_min_fast_step_and_confirm_and_highlights)
{
    bootLab();
    main::setExtraHooks(&kNoHooks);
    const ui::MenuDef& menu = ui::labMenu();
    ui::MenuState st;
    ui::menuReset(menu, st);
    st.railFocus = false;

    // 1. Signed u8 min (-80 stored as 176 on Wii) must sign-extend so span is 160 >= 30
    //    for both Hold R +/-10 stepping and the [R] Hold +/-10 footer badge.
    static s16 signedVal = 0;
    static const ui::Option kSignedOpt = {
        ui::kKindInt, ui::kFlagHalf | ui::kFlagSigned, 0,
        static_cast<u8>(-80), 80, 0, 0, "Stick X", NULL, "%d", NULL, NULL
    };
    CHECK_EQ(-80, ui::menu_detail::intOptionMin(kSignedOpt));
    CHECK(ui::menu_detail::isWideIntOption(kSignedOpt));

    static const ui::Page kSignedPage = {"Signed", &kSignedOpt, 1, {0, 0, 0}};
    static const ui::Page* const kSignedPages[1] = {&kSignedPage};
    struct LocalVals {
        static u8* ptr() { return reinterpret_cast<u8*>(&signedVal); }
    };
    ui::MenuDef signedDef = {kSignedPages, 1, LocalVals::ptr, 0, NULL, NULL, 0, NULL};
    ui::MenuState signedSt;
    ui::menuReset(signedDef, signedSt);
    signedSt.railFocus = false;
    signedVal = -3;
    ui::MenuInput inFastRight = {0, 0, 0, 1, false, false, false, false, false, false, true, 0};
    ui::MenuInput inFastLeft = {0, 0, 1, 0, false, false, false, false, false, false, true, 0};
    CHECK(ui::menuStep(signedDef, signedSt, inFastRight));
    CHECK_EQ(0, static_cast<int>(signedVal));
    CHECK(ui::menuStep(signedDef, signedSt, inFastLeft));
    CHECK_EQ(-10, static_cast<int>(signedVal));
    host::canvas::clear();
    ui::menuDraw(signedDef, signedSt);
    CHECK(menuCanvasDrewInFooter("Hold +/-10"));

    // Real Frame Editor Stick X/Y & C-Stick X/Y rows (1..4) must also qualify as wide ints.
    const ui::Page& fe = *menu.pages[ui::pages::P_FRAME_EDITOR];
    for (int r = 1; r <= 4; r++)
    {
        CHECK(ui::menu_detail::isWideIntOption(fe.options[r]));
    }

    // 2. Edit Counter Mix: Reset Mix and Clear Mix require 2-tap A: Confirm and disarm on move.
    main::settings().cpu.options.counterGround = static_cast<u8>(cpu::customPoolIndex(cpu::kListGround));
    main::settings().cpu.options.counterAir = static_cast<u8>(cpu::customPoolIndex(cpu::kListAir));
    main::settings().cpu.options.counterShield = static_cast<u8>(cpu::customPoolIndex(cpu::kListShield));
    const u8 poolPath[] = {ui::pages::P_CPU, ui::pages::P_CPU_COUNTERS, ui::pages::P_COUNTER_POOL};
    REQUIRE(ui::menuJump(menu, st, poolPath, 3));
    const ui::Page& pool = *menu.pages[ui::pages::P_COUNTER_POOL];
    u8 savedBits[8];
    memcpy(savedBits, main::settings().cpuTables.poolBits[0], 8);
    main::settings().cpuTables.poolBits[0][0] = 0x55u;
    st.cursor[ui::pages::P_COUNTER_POOL] = 2; // Clear Mix
    ui::MenuInput inA = {0, 0, 0, 0, true, false, false, false};
    ui::MenuInput inUp = {1, 0, 0, 0, false, false, false, false};
    ui::MenuInput inDown = {0, 1, 0, 0, false, false, false, false};
    CHECK(ui::menuStep(menu, st, inA));
    CHECK_EQ(0x55u, static_cast<unsigned>(main::settings().cpuTables.poolBits[0][0])); // 1st tap arms only
    CHECK_STR("A: Confirm", static_cast<const char*>(pool.options[2].data));
    CHECK(ui::menuStep(menu, st, inUp)); // move disarms
    CHECK_STR("", static_cast<const char*>(pool.options[2].data));
    CHECK(ui::menuStep(menu, st, inDown));
    CHECK(ui::menuStep(menu, st, inA)); // arm Clear Mix
    CHECK(ui::menuStep(menu, st, inA)); // 2nd tap clears
    CHECK_EQ(0u, static_cast<unsigned>(main::settings().cpuTables.poolBits[0][0]));
    CHECK_STR("", static_cast<const char*>(pool.options[2].data));
    CHECK(ui::menuStep(menu, st, inUp)); // Reset Mix (row 1)
    CHECK(ui::menuStep(menu, st, inA)); // 1st tap arms Reset Mix
    CHECK_EQ(0u, static_cast<unsigned>(main::settings().cpuTables.poolBits[0][0]));
    CHECK_STR("A: Confirm", static_cast<const char*>(pool.options[1].data));
    CHECK(ui::menuStep(menu, st, inA)); // 2nd tap restores defaults
    CHECK(memcmp(main::settings().cpuTables.poolBits[0], savedBits, 8) == 0);

    // 3. Selector rows never highlight green; vanilla/Off values stay neutral while active aids highlight green.
    ui::menuScratch()[ui::kPoolCatScratchOffset] = 2; // Shield category
    CHECK(!ui::menu_detail::optionHighlighted(menu, ui::pages::P_COUNTER_POOL, pool.options[0]));
    main::settings().cpu.options.advHit = 4;
    CHECK(!ui::menu_detail::optionHighlighted(menu, ui::pages::P_ADVANCED_COUNTER,
                                              menu.pages[ui::pages::P_ADVANCED_COUNTER]->options[0]));
    ui::menuScratch()[ui::kRecHmnSlotScratchOffset] = 5;
    ui::menuScratch()[ui::kRecCpuSlotScratchOffset] = 6;
    CHECK(!ui::menu_detail::optionHighlighted(menu, ui::pages::P_RECORDING,
                                              menu.pages[ui::pages::P_RECORDING]->options[2]));
    CHECK(!ui::menu_detail::optionHighlighted(menu, ui::pages::P_RECORDING,
                                              menu.pages[ui::pages::P_RECORDING]->options[4]));
    main::settings().recording.manageSide = 1;
    main::settings().recording.manageSlot = 3;
    main::settings().recording.manageCopyTo = 4;
    for (int r = 0; r < 3; r++)
    {
        CHECK(!ui::menu_detail::optionHighlighted(menu, ui::pages::P_SLOTS,
                                                  menu.pages[ui::pages::P_SLOTS]->options[r]));
    }
    CHECK(!ui::menu_detail::optionHighlighted(menu, ui::pages::P_SLOT_ODDS,
                                              menu.pages[ui::pages::P_SLOT_ODDS]->options[0]));
    ui::menuScratch()[0] = 10;
    CHECK(!ui::menu_detail::optionHighlighted(menu, ui::pages::P_FRAME_EDITOR, fe.options[0]));

    // Active-aid highlights: vanilla/Off -> neutral; active -> green (sync scratch gates for reordered rows).
    const ui::Page& cpuPg = *menu.pages[ui::pages::P_CPU];
    const ui::Page& ctrPg = *menu.pages[ui::pages::P_CPU_COUNTERS];
    const ui::Page& osdPg = *menu.pages[ui::pages::P_OSD_MENU];
    const ui::Page& ctrlPg = *menu.pages[ui::pages::P_CONTROLS];
    const ui::Page& recPg = *menu.pages[ui::pages::P_RECORDING];
    CHECK_EQ(0, static_cast<int>(osdPg.options[7].def));   // OSD Position: Sides = 0
    CHECK_EQ(0, static_cast<int>(cpuPg.options[15].def));  // Recovery: P+ AI = 0
    CHECK_EQ(0, static_cast<int>(cpuPg.options[23].def));  // CPU AI: Lab = 0
    CHECK_EQ(0, static_cast<int>(ctrPg.options[4].def));   // OoS Counter Timing: Full Move = 0
    // Verify leftmost UI order <-> stored SD enum round-trip for all 4 reordered choices.
    main::settings().osd.position = osd::kPositionSides;
    CHECK(osdPg.options[7].enabled());
    CHECK_EQ(0, ui::optionValue(menu, osdPg.options[7]));
    CHECK(!ui::menu_detail::optionHighlighted(menu, ui::pages::P_OSD_MENU, osdPg.options[7]));
    ui::menuScratch()[ui::kOsdPosScratchOffset] = 1; // HUD
    osdPg.options[7].onChange();
    CHECK_EQ(static_cast<int>(osd::kPositionHud), static_cast<int>(main::settings().osd.position));
    CHECK(ui::menu_detail::optionHighlighted(menu, ui::pages::P_OSD_MENU, osdPg.options[7]));
    CHECK(ui::defaultOption(menu, osdPg.options[7]));
    CHECK_EQ(static_cast<int>(osd::kPositionSides), static_cast<int>(main::settings().osd.position));

    main::settings().cpu.options.shieldTiming = cpu::kShieldTimingFullMove;
    (void)ctrPg.options[4].enabled();
    CHECK_EQ(0, ui::optionValue(menu, ctrPg.options[4]));
    CHECK(!ui::menu_detail::optionHighlighted(menu, ui::pages::P_CPU_COUNTERS, ctrPg.options[4]));
    ui::menuScratch()[ui::kCpuShieldTimingScratchOffset] = 1; // First Gap
    ctrPg.options[4].onChange();
    CHECK_EQ(static_cast<int>(cpu::kShieldTimingFirstGap), static_cast<int>(main::settings().cpu.options.shieldTiming));
    CHECK(ui::menu_detail::optionHighlighted(menu, ui::pages::P_CPU_COUNTERS, ctrPg.options[4]));
    CHECK(ui::defaultOption(menu, ctrPg.options[4]));
    CHECK_EQ(static_cast<int>(cpu::kShieldTimingFullMove), static_cast<int>(main::settings().cpu.options.shieldTiming));

    main::settings().cpu.options.control = cpu::kControlTraining;
    CHECK(cpuPg.options[23].enabled());
    CHECK_EQ(1, ui::optionValue(menu, cpuPg.options[23]));
    CHECK(!ui::menu_detail::optionHighlighted(menu, ui::pages::P_CPU, cpuPg.options[23]));
    main::settings().cpu.options.control = cpu::kControlLab;
    CHECK(cpuPg.options[23].enabled());
    CHECK_EQ(0, ui::optionValue(menu, cpuPg.options[23]));
    CHECK(ui::menu_detail::optionHighlighted(menu, ui::pages::P_CPU, cpuPg.options[23]));
    main::settings().cpu.options.recovery = cpu::kRecoveryGame;
    CHECK(cpuPg.options[15].enabled());
    CHECK_EQ(1, ui::optionValue(menu, cpuPg.options[15]));
    CHECK(!ui::menu_detail::optionHighlighted(menu, ui::pages::P_CPU, cpuPg.options[15]));
    main::settings().cpu.options.recovery = cpu::kRecoveryPPlusAi;
    CHECK(cpuPg.options[15].enabled());
    CHECK_EQ(0, ui::optionValue(menu, cpuPg.options[15]));
    CHECK(ui::menu_detail::optionHighlighted(menu, ui::pages::P_CPU, cpuPg.options[15]));
    // Even when disabled under CPU AI == Vanilla, Recovery still syncs scratch so disabled render is never stale.
    main::settings().cpu.options.control = cpu::kControlTraining;
    main::settings().cpu.options.recovery = cpu::kRecoveryGame;
    CHECK(!cpuPg.options[15].enabled());
    CHECK_EQ(1, ui::optionValue(menu, cpuPg.options[15]));
    CHECK(!ui::menu_detail::optionHighlighted(menu, ui::pages::P_CPU, cpuPg.options[15]));
    main::settings().cpu.options.control = cpu::kControlLab;
    main::settings().cpu.options.recovery = cpu::kRecoveryPPlusAi;
    CHECK(cpuPg.options[15].enabled());
    main::settings().controls.drillSuccessSound = 0;
    main::settings().controls.drillMissSound = 0;
    main::settings().controls.replayTakeover = 0;
    main::settings().controls.hideShortReplays = 0;
    CHECK(!ui::menu_detail::optionHighlighted(menu, ui::pages::P_CONTROLS, ctrlPg.options[8]));
    CHECK(!ui::menu_detail::optionHighlighted(menu, ui::pages::P_CONTROLS, ctrlPg.options[9]));
    CHECK(!ui::menu_detail::optionHighlighted(menu, ui::pages::P_CONTROLS, ctrlPg.options[11]));
    CHECK(!ui::menu_detail::optionHighlighted(menu, ui::pages::P_CONTROLS, ctrlPg.options[13]));
    main::settings().controls.drillSuccessSound = 1;
    main::settings().controls.drillMissSound = 1;
    main::settings().controls.replayTakeover = 1;
    main::settings().controls.hideShortReplays = 1;
    CHECK(ui::menu_detail::optionHighlighted(menu, ui::pages::P_CONTROLS, ctrlPg.options[8]));
    CHECK(ui::menu_detail::optionHighlighted(menu, ui::pages::P_CONTROLS, ctrlPg.options[9]));
    CHECK(ui::menu_detail::optionHighlighted(menu, ui::pages::P_CONTROLS, ctrlPg.options[11]));
    CHECK(ui::menu_detail::optionHighlighted(menu, ui::pages::P_CONTROLS, ctrlPg.options[13]));
    main::settings().recording.startOnFirstInput = 0;
    main::settings().recording.cpuCounter = 0;
    ui::menuScratch()[ui::kRecTakeoverScratchOffset] = 0;
    CHECK(!ui::menu_detail::optionHighlighted(menu, ui::pages::P_RECORDING, recPg.options[10]));
    CHECK(!ui::menu_detail::optionHighlighted(menu, ui::pages::P_RECORDING, recPg.options[7]));
    CHECK(!ui::menu_detail::optionHighlighted(menu, ui::pages::P_RECORDING, recPg.options[9]));
    main::settings().recording.startOnFirstInput = 1;
    main::settings().recording.cpuCounter = 1;
    ui::menuScratch()[ui::kRecTakeoverScratchOffset] = 1;
    CHECK(ui::menu_detail::optionHighlighted(menu, ui::pages::P_RECORDING, recPg.options[10]));
    CHECK(ui::menu_detail::optionHighlighted(menu, ui::pages::P_RECORDING, recPg.options[7]));
    CHECK(ui::menu_detail::optionHighlighted(menu, ui::pages::P_RECORDING, recPg.options[9]));

    // 4. Color Overlays: manual cycling skips Custom (4), and summaries recognize Audio Cues & Movement.
    const u8 ovPath[] = {ui::pages::P_DISPLAY, ui::pages::P_HUD_OVERLAYS, ui::pages::P_P1_OVERLAYS};
    REQUIRE(ui::menuJump(menu, st, ovPath, 3));
    st.cursor[ui::pages::P_P1_OVERLAYS] = 0;
    ui::MenuInput inRight = {0, 0, 0, 1, false, false, false, false};
    ui::MenuInput inLeft = {0, 0, 1, 0, false, false, false, false};
    main::settings().overlay[0].preset = 0;
    CHECK(ui::menuStep(menu, st, inRight)); // 1: Actionable
    CHECK(ui::menuStep(menu, st, inRight)); // 2: Audio Cues
    char sumBuf[32];
    CHECK_STR("Audio Cues", extra::menuSubmenuSummary(ui::pages::P_P1_OVERLAYS, sumBuf, sizeof(sumBuf)));
    CHECK(ui::menuStep(menu, st, inRight)); // 3: Movement
    CHECK_STR("Movement", extra::menuSubmenuSummary(ui::pages::P_P1_OVERLAYS, sumBuf, sizeof(sumBuf)));
    CHECK(ui::menuStep(menu, st, inRight)); // wall-tap: skips Custom (4)
    CHECK_EQ(3, static_cast<int>(main::settings().overlay[0].preset));
    CHECK(ui::menuStep(menu, st, inA)); // A wraps 3 -> 0 (Off), skipping Custom
    CHECK_EQ(0, static_cast<int>(main::settings().overlay[0].preset));

    // 5. Z-in-Pause footer never renders both [B] Close and [Z] Close.
    main::settings().controls.menuStyle = main::kMenuStyleTabs;
    ui::menuReset(menu, st);
    st.openStart = false;
    st.railFocus = false;
    host::canvas::clear();
    ui::menuDraw(menu, st);
    int closeHits = 0;
    for (int i = 0; i < host::canvas::runs(); i++)
    {
        const host::canvas::Run& t = host::canvas::run(i);
        if (t.y >= ui::style::kLabFooterTop && strcmp(t.text, "Close") == 0)
        {
            closeHits++;
        }
    }
    CHECK_EQ(1, closeHits);

    // 6. All-hidden page does not leak hidden row 0's description.
    static const ui::Option kHiddenOpt = {
        ui::kKindToggle, ui::kFlagHideWhenDisabled, 0, 0, 1, 0, 0,
        "Hidden Row", "SECRET_HIDDEN_DESC", NULL, NULL, alwaysFalseGate
    };
    static const ui::Page kHiddenPage = {"Empty", &kHiddenOpt, 1, {0, 0, 0}};
    static const ui::Page* const kHiddenPages[1] = {&kHiddenPage};
    ui::MenuDef hiddenDef = {kHiddenPages, 1, LocalVals::ptr, 0, NULL, NULL, 0, NULL};
    ui::MenuState hiddenSt;
    ui::menuReset(hiddenDef, hiddenSt);
    hiddenSt.railFocus = false;
    host::canvas::clear();
    ui::menuDraw(hiddenDef, hiddenSt);
    CHECK(!menuCanvasDrew("SECRET_HIDDEN_DESC"));

    main::setExtraHooks(NULL);
    storage::detach();
}

TEST(lab_menu, visibility_gates_solo_summaries_and_curated_dpad_scoping)
{
    bootLab();
    main::setExtraHooks(&kNoHooks);
    const ui::MenuDef& menu = ui::labMenu();
    ui::MenuState st;
    ui::menuReset(menu, st);
    char sumBuf[32];

    // 1. Fighter Bars summary counts grouped rows (Stun & Hitlag = 1 Active, not 3 Active).
    main::settings().comboTrainer.enabledMeters =
        static_cast<u8>(main::kMeterHitstun | main::kMeterHitlag | main::kMeterShieldstun);
    CHECK_STR("1 Active", extra::menuSubmenuSummary(ui::pages::P_COMBO_METERS, sumBuf, sizeof(sumBuf)));
    main::settings().comboTrainer.enabledMeters |= static_cast<u8>(main::kMeterIntang | main::kMeterLedgeIntang);
    CHECK_STR("2 Active", extra::menuSubmenuSummary(ui::pages::P_COMBO_METERS, sumBuf, sizeof(sumBuf)));

    // 2. Solo scope hides hidden 2P fields from Fighter Bars, Overlays & Bars, P1 Overlays, and Debug summaries,
    //    and hides Move Frame Data when Frame Meter == kFrameMeterCpu (2).
    CHECK(extra::curatedMenuInstall(extra::kCurModeWavedash, NULL));
    CHECK(ui::menuScope()->soloP1Values);
    CHECK_STR("All Off", extra::menuSubmenuSummary(ui::pages::P_COMBO_METERS, sumBuf, sizeof(sumBuf)));
    main::settings().overlay[0].preset = 4;
    main::settings().overlay[0].groups[game::kGroupHitstun] = 2;
    main::settings().overlay[1].groups[game::kGroupActionable] = 2;
    main::settings().general.ledgeHud = 1; // hidden on Wavedash (no kCmAllowLedgeHud)
    main::settings().inputViewerOpts.threatRange = 1; // hidden in curated modes
    CHECK_STR("Off", extra::menuSubmenuSummary(ui::pages::P_P1_OVERLAYS, sumBuf, sizeof(sumBuf)));
    CHECK_STR("All Off", extra::menuSubmenuSummary(ui::pages::P_HUD_OVERLAYS, sumBuf, sizeof(sumBuf)));
    main::settings().display.grabVisualizer = 1;
    main::settings().inputViewerOpts.hitboxArrows = main::kStudyAlways;
    main::settings().display.psaInspector = main::kPsaCpu;
    main::settings().display.models = display::kWhoHuman; // P1 visible -> On in Solo
    main::settings().info[1].rows[0] = 1;
    CHECK_STR("Off", extra::menuSubmenuSummary(ui::pages::P_DEBUG, sumBuf, sizeof(sumBuf)));

    main::settings().general.frameMeter = main::kFrameMeterCpu;
    CHECK(!menu.pages[ui::pages::P_DISPLAY]->options[11].enabled()); // Move Frame Data hidden in Solo when CPU-only
    main::settings().general.frameMeter = main::kFrameMeterOn;
    CHECK(menu.pages[ui::pages::P_DISPLAY]->options[11].enabled());

    // 3. Curated Preferences D-Pad Down / D-Pad Up choice filtering:
    //    Solo hides Place CPU and Give Item while keeping Home Lab's Place CPU stored untouched.
    main::settings().controls.dpadDown = main::kDownPlaceCpu;
    main::settings().controls.dpadUp = main::kUpGiveItem;
    const ui::Option& dpUp = ui::pages::kControls.options[2];
    const ui::Option& dpDown = ui::pages::kControls.options[3];
    CHECK_EQ(static_cast<int>(main::kUpNone), ui::menu_detail::scopedChoiceValue(menu, dpUp, main::kUpGiveItem));
    CHECK_EQ(static_cast<int>(main::kDownNone), ui::menu_detail::scopedChoiceValue(menu, dpDown, main::kDownPlaceCpu));
    bool atMin = false, atMax = false;
    ui::menu_detail::optionAtEdges(menu, dpDown, atMin, atMax);
    CHECK(!atMin && atMax); // Left -> Frame Advance, Right -> wall-tap (Give Item hidden)

    // Footstool caps CPU Behavior to Stand / Shield / Crouch / Jump (max = 3).
    CHECK(extra::curatedMenuInstall(extra::kCurModeFootstool, NULL));
    CHECK_EQ(3, static_cast<int>(ui::labMenu().pages[extra::kCurPageMain]->options[0].max));

    // Techchase drops D-Pad Down from Preferences, blocks blockDpadDownFa, and keeps cpuLabControl on Mixup Weights.
    CHECK(extra::curatedMenuInstall(extra::kCurModeTechchase, NULL));
    CHECK(ui::menuScope()->blockDpadDownFa);
    ui::pages::techchaseDefMenuState()->role = 0; // Offense
    main::settings().cpu.options.control = cpu::kControlTraining;
    CHECK(!ui::labMenu().pages[extra::kCurPageSub]->options[9].enabled()); // Mixup Weights gated on cpuLabControl
    main::settings().cpu.options.control = cpu::kControlLab;
    CHECK(ui::labMenu().pages[extra::kCurPageSub]->options[9].enabled());
    CHECK(extra::curatedMenuUninstall());

    // 4. Lab page child gates: Stage & Cast, Tech & Getup, CPU Counters, Recording After Playback.
    main::resetSettings();
    const ui::Page& sc = *menu.pages[ui::pages::P_STAGE_CAST];
    const ui::Page& items = *menu.pages[ui::pages::P_LAB_ITEMS];
    main::settings().stageOptions.labItemChoice = main::kLabItemBanana;
    CHECK(!items.options[2].enabled()); // Item Fuse hidden for Banana Peel
    main::settings().stageOptions.labItemChoice = main::kLabItemSnakeGrenade;
    CHECK(items.options[2].enabled());  // Item Fuse visible for Snake Grenade
    main::settings().characterRng.luigiMisfire = main::kMisfireNever;
    CHECK(!sc.options[10].enabled()); // Luigi Misfire Power hidden when Never
    main::settings().fighterMechanics.gnwBucket = main::kBucketEmpty;
    CHECK(!sc.options[14].enabled()); // G&W Bucket Power hidden when Empty
    main::settings().fighterKits.icNanaState = main::kIcNanaSoloPopo;
    CHECK(!sc.options[37].enabled()); // Nana Start Offset hidden when Solo Popo
    CHECK(!sc.options[38].enabled()); // Nana AI hidden when Solo Popo

    const ui::Page& tech = *menu.pages[ui::pages::P_TECH];
    const ui::Page& tw = *menu.pages[ui::pages::P_TECH_WEIGHTS];
    main::settings().cpu.options.control = cpu::kControlTraining;
    main::settings().techInvis.mode = main::kTechInvisCpu;
    CHECK(!tech.options[2].enabled()); // Tech Invisibility gated on cpuLabControl
    CHECK(!tech.options[3].enabled()); // Invisibility Delay gated on cpuLabControl
    main::settings().cpu.options.control = cpu::kControlLab;
    main::settings().cpu.options.tech = cpu::kTechInPlace;
    CHECK(!tw.options[8].enabled()); // Knockdown Wait % hidden when CPU never misses tech
    main::settings().cpu.options.tech = cpu::kTechRandom;
    main::settings().cpu.options.techChance[3] = 0;
    CHECK(!tw.options[8].enabled());
    main::settings().cpu.options.techChance[3] = 25;
    CHECK(tw.options[8].enabled());

    const ui::Page& ctrs = *menu.pages[ui::pages::P_CPU_COUNTERS];
    main::settings().cpu.options.counterGround = cpu::kGroundSpotdodge;
    main::settings().cpu.options.counterShield = 0; // None
    CHECK(!ctrs.options[4].enabled()); // OoS Counter Timing hidden in Single Action when Shield Counter == None
    main::settings().cpu.options.counterShield = cpu::kShieldGrab;
    CHECK(ctrs.options[4].enabled());

    host::fakes::recording().positions = true;
    host::fakes::recording().rows = true;
    main::settings().recording.hmnMode = 0;
    main::settings().recording.cpuMode = 0;
    CHECK(!menu.pages[ui::pages::P_RECORDING]->options[5].enabled()); // After Playback hidden when both modes Off
    main::settings().recording.hmnMode = 2; // Playback
    CHECK(menu.pages[ui::pages::P_RECORDING]->options[5].enabled());

    main::setExtraHooks(NULL);
    storage::detach();
}

TEST(lab_menu, factual_menu_descriptions_match_live_options_and_scope)
{
    bootLab();
    main::setExtraHooks(&kNoHooks);

    // 1. Skill drill Tab-0 descriptions omit removed Practice mode; Footstool mentions CPU behavior.
    const u8 kDrills[6] = {
        extra::kCurModeLedgedash, extra::kCurModeWavedash, extra::kCurModeLCancel,
        extra::kCurModeFloatDjc, extra::kCurModePowershield, extra::kCurModeFootstool
    };
    for (int i = 0; i < 6; i++)
    {
        CHECK(extra::curatedMenuInstall(kDrills[i], NULL));
        const char* d = ui::menuScope()->optionDesc(0xFFu, 0, NULL);
        REQUIRE(d != NULL);
        CHECK(strstr(d, "Practice mode") == NULL);
        if (kDrills[i] == extra::kCurModeFootstool)
        {
            CHECK(strstr(d, "CPU behavior") != NULL);
        }
    }

    // 2. Visuals & Debug descriptions stay accurate in Solo without promising CPU targets,
    //    and D-Pad Up/Down descriptions qualify Lab/2P-only options honestly.
    CHECK(extra::curatedMenuInstall(extra::kCurModeWavedash, NULL));
    CHECK(ui::menuScope()->soloP1Values);
    const char* soloHb = ui::menuScope()->optionDesc(extra::kCurPageVisuals, 0, NULL);
    const char* soloFm = ui::menuScope()->optionDesc(extra::kCurPageVisuals, 6, NULL);
    const char* soloMod = extra::optionDesc(ui::pages::P_DEBUG, 6);
    const char* dpUp = extra::optionDesc(ui::pages::P_CONTROLS, 2);
    const char* dpDown = extra::optionDesc(ui::pages::P_CONTROLS, 3);
    REQUIRE(soloHb != NULL && soloFm != NULL && soloMod != NULL && dpUp != NULL && dpDown != NULL);
    CHECK(strstr(soloHb, "CPU") == NULL);
    CHECK(strstr(soloFm, "CPU") == NULL);
    CHECK(strstr(soloMod, "CPU") == NULL);
    CHECK(strstr(dpUp, "(Lab)") != NULL);
    CHECK(strstr(dpDown, "(2P)") != NULL && strstr(dpDown, "(Lab)") != NULL);

    // 3. Techchase Defense Speed & Stage omits hidden Random Spacing / Random %.
    CHECK(extra::curatedMenuInstall(extra::kCurModeTechchase, NULL));
    ui::pages::techchaseDefMenuState()->role = 1; // Defense
    const char* tcSub = ui::menuScope()->optionDesc(extra::kCurPageMain, 9, NULL);
    REQUIRE(tcSub != NULL);
    CHECK(strstr(tcSub, "Random Spacing") == NULL && strstr(tcSub, "Random %") == NULL);

    // 4. Character Training fallback desc no longer points at Item Training.
    CHECK(extra::curatedMenuInstall(extra::kCurModeCharTraining, NULL));
    const char* charDesc = ui::menuScope()->optionDesc(0xFFu, 0, NULL);
    REQUIRE(charDesc != NULL);
    CHECK(strstr(charDesc, "fuse timer") == NULL);
    CHECK(extra::curatedMenuUninstall());

    // 5. Direct page descriptions match actual choice labels.
    CHECK(strstr(extra::optionDesc(ui::pages::P_SCENARIOS, 11), "Custom") != NULL);
    const char* tcEsc = extra::optionDesc(ui::pages::P_SCENARIOS, 12);
    CHECK(strstr(tcEsc, "Spotdodge") != NULL && strstr(tcEsc, "Jab") != NULL && strstr(tcEsc, "Attack") == NULL);
    CHECK(strstr(extra::optionDesc(ui::pages::P_SCENARIOS, 41), "Current P1 %") == NULL);
    const char* shSz = extra::optionDesc(ui::pages::P_CPU, 13);
    CHECK(strstr(shSz, "25%") != NULL && strstr(shSz, "Small") == NULL);
    const char* dpL = extra::optionDesc(ui::pages::P_CONTROLS, 4);
    const char* dpR = extra::optionDesc(ui::pages::P_CONTROLS, 5);
    CHECK(strstr(dpL, "None") != NULL && strstr(dpL, "Off") == NULL);
    CHECK(strstr(dpR, "None") != NULL && strstr(dpR, "Off") == NULL);

    main::setExtraHooks(NULL);
    storage::detach();
}

TEST(lab_menu, shield_drop_edit_attack_mix_subpage_and_summary)
{
    storage::detach();
    memset(&main::settings(), 0, sizeof(main::settings()));
    ui::pages::ScenarioMenuState* sm = ui::pages::scenarioMenuState();
    ui::pages::ScenarioAuxMenuState* aux = ui::pages::scenarioAuxMenuState();
    memset(sm, 0, sizeof(*sm));
    memset(aux, 0, sizeof(*aux));
    aux->shieldDropMixMask = extra::kSdMixAllMask;

    CHECK(extra::curatedMenuInstall(extra::kCurModeShieldDrop, NULL));
    const ui::Page* mainPg = ui::labMenu().pages[extra::kCurPageMain];
    const ui::Page* auxPg = ui::labMenu().pages[extra::kCurPageAux];
    REQUIRE(mainPg != NULL && auxPg != NULL);
    CHECK_EQ(10, static_cast<int>(mainPg->count));
    CHECK_EQ(6, static_cast<int>(auxPg->count));

    // Edit Attack Mix row (idx 2) hides unless CPU Attack == Custom Mix (6).
    sm->shieldDropAttack = extra::kSdAtkFullHopUair;
    CHECK(mainPg->options[2].enabled != NULL && !mainPg->options[2].enabled());
    sm->shieldDropAttack = extra::kSdAtkCustomMix;
    CHECK(mainPg->options[2].enabled());

    // Exact move names (no double-hyphenated "Under-" prefixes).
    static const char* const kExpected[6] = {
        "Below U-Air", "Below SHFFL", "Below U-Tilt", "Below U-Smash", "On Plat D-Air", "On Plat F-Tilt"
    };
    for (int i = 0; i < 6; i++)
    {
        CHECK(strcmp(auxPg->options[i].name, kExpected[i]) == 0);
        CHECK(strstr(auxPg->options[i].name, "Under-") == NULL);
    }

    // Summary formatting: None / 1 Move / N Moves.
    char buf[24];
    aux->shieldDropMixMask = 0u;
    CHECK(strcmp(extra::menuSubmenuSummary(extra::kCurPageAux, buf, sizeof(buf)), "None") == 0);
    aux->shieldDropMixMask = extra::kSdMixBelowUtilt;
    CHECK(strcmp(extra::menuSubmenuSummary(extra::kCurPageAux, buf, sizeof(buf)), "1 Move") == 0);
    aux->shieldDropMixMask = extra::kSdMixBelowUtilt | extra::kSdMixBelowUsmash | extra::kSdMixOnPlatFtilt;
    CHECK(strcmp(extra::menuSubmenuSummary(extra::kCurPageAux, buf, sizeof(buf)), "3 Moves") == 0);
    aux->shieldDropMixMask = extra::kSdMixAllMask;
    CHECK(strcmp(extra::menuSubmenuSummary(extra::kCurPageAux, buf, sizeof(buf)), "6 Moves") == 0);

    CHECK(extra::curatedMenuUninstall());
    main::setExtraHooks(NULL);
    storage::detach();
}

TEST(menu, combo_lab_escape_delay_and_random_delay_rows_and_gating)
{
    host::fakes::reset();
    main::loadSettings(host::fakes::block());
    main::resetSettings();
    ui::pages::ScenarioAuxMenuState* aux = ui::pages::scenarioAuxMenuState();
    memset(aux, 0, sizeof(*aux));
    main::settings().comboTrainer.postHitstunEscape = main::kComboEscapeDodge;

    REQUIRE(extra::curatedMenuInstall(extra::kCurModeComboLab, NULL));
    const ui::MenuDef& cur = ui::labMenu();
    const ui::Page* mainPg = cur.pages[extra::kCurPageMain];
    REQUIRE(mainPg != NULL);
    REQUIRE(mainPg->count == 16);

    // Row 3 = Escape Delay (0f..15f, default 0f), Row 4 = Random Delay (Off / +-1f..+-5f, default Off).
    const ui::Option& escDelay = mainPg->options[3];
    const ui::Option& randDelay = mainPg->options[4];
    CHECK(strcmp(escDelay.name, "Escape Delay") == 0);
    CHECK_EQ(static_cast<int>(ui::kKindInt), static_cast<int>(escDelay.kind));
    CHECK_EQ(0, static_cast<int>(escDelay.min));
    CHECK_EQ(15, static_cast<int>(escDelay.max));
    CHECK_EQ(0, static_cast<int>(escDelay.def));
    CHECK((escDelay.flags & ui::kFlagHideWhenDisabled) != 0);

    CHECK(strcmp(randDelay.name, "Random Delay") == 0);
    CHECK_EQ(static_cast<int>(ui::kKindChoice), static_cast<int>(randDelay.kind));
    CHECK_EQ(4, static_cast<int>(randDelay.max));
    CHECK_EQ(0, static_cast<int>(randDelay.def));
    CHECK((randDelay.flags & ui::kFlagHideWhenDisabled) != 0);

    // Visible across Dodge, Jump Out, Custom Mix, and Counter; hidden when Combo Escape == None.
    REQUIRE(escDelay.enabled != NULL && randDelay.enabled != NULL);
    CHECK(escDelay.enabled() && randDelay.enabled());
    main::settings().comboTrainer.postHitstunEscape = main::kComboEscapeJump;
    CHECK(escDelay.enabled() && randDelay.enabled());
    main::settings().comboTrainer.postHitstunEscape = main::kComboEscapeCustomPool;
    CHECK(escDelay.enabled() && randDelay.enabled());
    main::settings().comboTrainer.postHitstunEscape = main::kComboEscapeCounter;
    CHECK(escDelay.enabled() && randDelay.enabled());
    main::settings().comboTrainer.postHitstunEscape = main::kComboEscapeNone;
    CHECK(!escDelay.enabled() && !randDelay.enabled());

    // Footer descriptions exist and are non-empty.
    REQUIRE(ui::menuScope() != NULL && ui::menuScope()->optionDesc != NULL);
    const char* dEsc = ui::menuScope()->optionDesc(extra::kCurPageMain, 3, &escDelay);
    const char* dRnd = ui::menuScope()->optionDesc(extra::kCurPageMain, 4, &randDelay);
    CHECK(dEsc != NULL && dEsc[0] != '\0');
    CHECK(dRnd != NULL && dRnd[0] != '\0');

    CHECK(extra::curatedMenuUninstall());
    storage::detach();
}

TEST(menu, combo_lab_counter_sync_shield_behavior_upgrade_and_independent_tech_weights)
{
    bootLab();
    main::setExtraHooks(&kNoHooks);
    const ui::MenuDef& menu = ui::labMenu();
    ui::MenuState st;
    ui::menuReset(menu, st);
    ui::MenuInput inLeft = {0, 0, 1, 0, false, false, false, false};
    ui::MenuInput inRight = {0, 0, 0, 1, false, false, false, false};

    // 1. Combo Lab: Counter Mode <-> postHitstunEscape stay honestly synced.
    main::settings().comboTrainer.enabled = 1;
    main::settings().comboTrainer.recoveryTrainer = 0;
    main::settings().comboTrainer.postHitstunEscape = main::kComboEscapeDodge;
    main::settings().cpu.options.counterGround = cpu::kGroundSpotdodge;
    main::settings().cpu.options.counterAir = cpu::kAirAirdodge;
    main::settings().cpu.options.counterShield = 0;

    const u8 ctrPath[] = {ui::pages::P_CPU, ui::pages::P_CPU_COUNTERS};
    REQUIRE(ui::menuJump(menu, st, ctrPath, 2));
    CHECK_EQ(1, ui::optionValue(menu, ui::pages::kCpuCounters.options[0])); // Single Action (not Off)

    // Turning Counter Mode -> Off clears counters AND sets postHitstunEscape = None.
    CHECK(ui::menuStep(menu, st, inLeft));
    CHECK_EQ(0, ui::optionValue(menu, ui::pages::kCpuCounters.options[0]));
    CHECK_EQ(0, static_cast<int>(main::settings().cpu.options.counterGround));
    CHECK_EQ(0, static_cast<int>(main::settings().cpu.options.counterAir));
    CHECK_EQ(0, static_cast<int>(main::settings().cpu.options.counterShield));
    CHECK_EQ(static_cast<int>(main::kComboEscapeNone),
             static_cast<int>(main::settings().comboTrainer.postHitstunEscape));

    // Stepping Counter Mode -> Single Action switches Combo Escape to Counter; -> Custom Mix to CustomPool.
    CHECK(ui::menuStep(menu, st, inRight));
    CHECK_EQ(static_cast<int>(main::kComboEscapeCounter),
             static_cast<int>(main::settings().comboTrainer.postHitstunEscape));
    CHECK(ui::menuStep(menu, st, inRight));
    CHECK_EQ(static_cast<int>(main::kComboEscapeCustomPool),
             static_cast<int>(main::settings().comboTrainer.postHitstunEscape));
    CHECK(ui::menuStep(menu, st, inLeft)); // Back to Single Action

    // Zeroing all single counters manually in Combo Lab clears postHitstunEscape to None.
    main::settings().cpu.options.counterGround = cpu::kGroundSpotdodge;
    main::settings().cpu.options.counterAir = 0;
    main::settings().cpu.options.counterShield = 0;
    st.cursor[ui::pages::P_CPU_COUNTERS] = 1; // Ground Counter
    CHECK(ui::menuStep(menu, st, inLeft));    // Spotdodge -> None
    CHECK_EQ(0, static_cast<int>(main::settings().cpu.options.counterGround));
    CHECK_EQ(static_cast<int>(main::kComboEscapeNone),
             static_cast<int>(main::settings().comboTrainer.postHitstunEscape));
    CHECK_EQ(0, ui::optionValue(menu, ui::pages::kCpuCounters.options[0]));

    // Setting postHitstunEscape = None directly causes Counter Mode to derive Off.
    main::settings().cpu.options.counterGround = cpu::kGroundSpotdodge;
    main::settings().comboTrainer.postHitstunEscape = main::kComboEscapeNone;
    CHECK(ui::pages::kCpuCounters.options[0].enabled());
    CHECK_EQ(0, ui::optionValue(menu, ui::pages::kCpuCounters.options[0]));

    // Round-trip: Counter Mode = Off zeroes counters, then switching Combo Lab's Combo Escape
    // back to Custom Mix / Jump Out / Dodge repopulates counters and re-derives active Counter Mode.
    main::settings().cpu.options.counterGround = 0;
    main::settings().cpu.options.counterAir = 0;
    main::settings().cpu.options.counterShield = 0;
    main::settings().comboTrainer.postHitstunEscape = main::kComboEscapeNone;
    ui::pages::ScenarioMenuState* sm = ui::pages::scenarioMenuState();
    memset(static_cast<void*>(sm), 0, sizeof(*sm));
    sm->preset = ui::pages::kPresetComboLab;
    st.railFocus = false;
    st.depth = 0;
    st.stack[0] = ui::pages::P_SCENARIOS;
    st.cursor[ui::pages::P_SCENARIOS] = 4; // Combo Escape (starts at None = 4)

    CHECK(ui::menuStep(menu, st, inLeft)); // None -> Custom Mix (3)
    CHECK_EQ(static_cast<int>(main::kComboEscapeCustomPool),
             static_cast<int>(main::settings().comboTrainer.postHitstunEscape));
    CHECK_EQ(static_cast<int>(cpu::kGroundCustomPool), static_cast<int>(main::settings().cpu.options.counterGround));
    CHECK_EQ(static_cast<int>(cpu::kAirCustomPool), static_cast<int>(main::settings().cpu.options.counterAir));
    CHECK(ui::pages::kCpuCounters.options[0].enabled());
    CHECK_EQ(2, ui::optionValue(menu, ui::pages::kCpuCounters.options[0])); // Custom Mix (2)
    CHECK(ui::pages::kCpuCounters.options[5].enabled()); // Counter Delay visible
    CHECK(ui::pages::kCpuCounters.options[6].enabled()); // Edit Counter Mix visible

    CHECK(ui::menuStep(menu, st, inLeft)); // Custom Mix -> Counter (2)
    CHECK(ui::menuStep(menu, st, inLeft)); // Counter -> Jump Out (1)
    CHECK_EQ(static_cast<int>(cpu::kGroundShortHop), static_cast<int>(main::settings().cpu.options.counterGround));
    CHECK_EQ(static_cast<int>(cpu::kAirJumpAway), static_cast<int>(main::settings().cpu.options.counterAir));
    CHECK(ui::pages::kCpuCounters.options[0].enabled());
    CHECK_EQ(1, ui::optionValue(menu, ui::pages::kCpuCounters.options[0])); // Single Action (1)
    CHECK(ui::pages::kCpuCounters.options[5].enabled()); // Counter Delay visible

    CHECK(ui::menuStep(menu, st, inLeft)); // Jump Out -> Dodge (0)
    CHECK_EQ(static_cast<int>(cpu::kGroundSpotdodge), static_cast<int>(main::settings().cpu.options.counterGround));
    CHECK_EQ(static_cast<int>(cpu::kAirAirdodge), static_cast<int>(main::settings().cpu.options.counterAir));
    CHECK(ui::pages::kCpuCounters.options[0].enabled());
    CHECK_EQ(1, ui::optionValue(menu, ui::pages::kCpuCounters.options[0])); // Single Action (1)

    // Even if counters were still zeroed directly, deriveCounterMode still maps Dodge/Jump/CustomMix cleanly.
    main::settings().cpu.options.counterGround = 0;
    main::settings().cpu.options.counterAir = 0;
    main::settings().cpu.options.counterShield = 0;
    CHECK(ui::pages::kCpuCounters.options[0].enabled());
    CHECK_EQ(1, ui::optionValue(menu, ui::pages::kCpuCounters.options[0]));
    main::settings().comboTrainer.postHitstunEscape = main::kComboEscapeCustomPool;
    CHECK(ui::pages::kCpuCounters.options[0].enabled());
    CHECK_EQ(2, ui::optionValue(menu, ui::pages::kCpuCounters.options[0]));
    sm->preset = ui::pages::kPresetOff;
    REQUIRE(ui::menuJump(menu, st, ctrPath, 2));

    // Outside Combo Lab, changing Counter Mode leaves postHitstunEscape untouched.
    main::settings().comboTrainer.enabled = 0;
    main::settings().cpu.options.counterGround = 0;
    main::settings().cpu.options.counterAir = 0;
    main::settings().cpu.options.counterShield = 0;
    main::settings().comboTrainer.postHitstunEscape = main::kComboEscapeDodge;
    st.cursor[ui::pages::P_CPU_COUNTERS] = 0;
    CHECK(ui::menuStep(menu, st, inRight)); // Off -> Single
    CHECK(ui::menuStep(menu, st, inLeft));  // Single -> Off
    CHECK_EQ(static_cast<int>(main::kComboEscapeDodge),
             static_cast<int>(main::settings().comboTrainer.postHitstunEscape));

    // 2. CPU Behavior -> Shield auto-upgrades Infinite Shield from Until Hit to On,
    //    while preserving an explicit Infinite Shield: Off.
    const u8 cpuPath[] = {ui::pages::P_CPU};
    REQUIRE(ui::menuJump(menu, st, cpuPath, 1));
    st.cursor[ui::pages::P_CPU] = 3; // CPU Behavior
    main::settings().cpu.options.behavior = cpu::kBehaviorStand;
    main::settings().cpu.options.infiniteShields = cpu::kShieldsUntilHit;
    CHECK(ui::menuStep(menu, st, inRight)); // Stand -> Shield
    CHECK_EQ(static_cast<int>(cpu::kBehaviorShield), static_cast<int>(main::settings().cpu.options.behavior));
    CHECK_EQ(static_cast<int>(cpu::kShieldsOn), static_cast<int>(main::settings().cpu.options.infiniteShields));

    main::settings().cpu.options.behavior = cpu::kBehaviorStand;
    main::settings().cpu.options.infiniteShields = cpu::kShieldsOff;
    CHECK(ui::menuStep(menu, st, inRight)); // Stand -> Shield with explicit Off
    CHECK_EQ(static_cast<int>(cpu::kBehaviorShield), static_cast<int>(main::settings().cpu.options.behavior));
    CHECK_EQ(static_cast<int>(cpu::kShieldsOff), static_cast<int>(main::settings().cpu.options.infiniteShields));

    // 3. Mixup Weights (P_TECH_WEIGHTS): independent weights never mutate siblings,
    //    and menuDraw renders live normalized percentages and odds.
    const u8 twPath[] = {ui::pages::P_CPU, ui::pages::P_TECH, ui::pages::P_TECH_WEIGHTS};
    REQUIRE(ui::menuJump(menu, st, twPath, 3));
    main::settings().cpu.options.tech = cpu::kTechRandom;
    main::settings().cpu.options.getup = cpu::kGetupRandom;
    for (int i = 0; i < 4; i++)
    {
        main::settings().cpu.options.techChance[i] = 25;
        main::settings().cpu.options.getupChance[i] = 25;
    }
    st.cursor[ui::pages::P_TECH_WEIGHTS] = 0; // Tech In Place %
    CHECK(ui::menuStep(menu, st, inRight));
    CHECK_EQ(26, static_cast<int>(main::settings().cpu.options.techChance[0]));
    CHECK_EQ(25, static_cast<int>(main::settings().cpu.options.techChance[1]));
    CHECK_EQ(25, static_cast<int>(main::settings().cpu.options.techChance[2]));
    CHECK_EQ(25, static_cast<int>(main::settings().cpu.options.techChance[3]));

    st.cursor[ui::pages::P_TECH_WEIGHTS] = 4; // Stand %
    CHECK(ui::menuStep(menu, st, inLeft));
    CHECK_EQ(24, static_cast<int>(main::settings().cpu.options.getupChance[0]));
    CHECK_EQ(25, static_cast<int>(main::settings().cpu.options.getupChance[1]));
    CHECK_EQ(25, static_cast<int>(main::settings().cpu.options.getupChance[2]));
    CHECK_EQ(25, static_cast<int>(main::settings().cpu.options.getupChance[3]));

    // Non-100 sum {25, 25, 25, 0} draws "25 (33%)", "0 (0%)", and normalized footer odds "(~1 in 3)".
    main::settings().cpu.options.techChance[0] = 25;
    main::settings().cpu.options.techChance[1] = 25;
    main::settings().cpu.options.techChance[2] = 25;
    main::settings().cpu.options.techChance[3] = 0;
    st.cursor[ui::pages::P_TECH_WEIGHTS] = 0;
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(menuCanvasDrew("25 (33%)"));
    CHECK(menuCanvasDrew("0 (0%)"));
    bool sawNormalizedOdds = false;
    for (int r = 0; r < host::canvas::runs(); r++)
    {
        if (strstr(host::canvas::run(r).text, "(~1 in 3)") != NULL)
        {
            sawNormalizedOdds = true;
            break;
        }
    }
    CHECK(sawNormalizedOdds);

    // All-zero weights fall back to uniform 25% each and keep Knockdown Wait % enabled.
    for (int i = 0; i < 4; i++) main::settings().cpu.options.techChance[i] = 0;
    CHECK(ui::pages::kTechWeights.options[8].enabled());
    host::canvas::clear();
    ui::menuDraw(menu, st);
    CHECK(menuCanvasDrew("0 (25%)"));

    main::setExtraHooks(NULL);
    storage::detach();
}

namespace {
    bool s_curatedTestOlimarPresent = false;
    bool curatedTestOlimarRng(int call)
    {
        return (call == main::kCharLabOlimar || call == main::kCharLabOlimarP1) ? s_curatedTestOlimarPresent : false;
    }
}

TEST(lab_menu, olimar_curated_mode_exposure_and_zero_clutter_for_other_fighters)
{
    bootLab();

    main::ExtraHooks hooks = makeNoHooks();
    hooks.characterLab = curatedTestOlimarRng;
    main::setExtraHooks(&hooks);

    static const u8 kOlimarModes[8] = {
        extra::kCurModeBtt, extra::kCurModeComboLab, extra::kCurModeTechchase, extra::kCurModeEdgeguard,
        extra::kCurModeSlideOff, extra::kCurModeCc, extra::kCurModeShieldPressure, extra::kCurModeFootstool
    };
    static const u8 kNonOlimarModes[11] = {
        extra::kCurModeLedgedash, extra::kCurModeWavedash, extra::kCurModeLCancel, extra::kCurModeFloatDjc,
        extra::kCurModePowershield, extra::kCurModeSdi, extra::kCurModeLedgetech, extra::kCurModeShieldDrop,
        extra::kCurModeGrabDefense, extra::kCurModeItemTraining, extra::kCurModeCharTraining
    };

    for (int i = 0; i < 8; i++)
    {
        u8 m = kOlimarModes[i];
        CHECK(extra::curatedMenuAllowsOlimar(m));
        REQUIRE(extra::curatedMenuInstall(m, NULL));
        const ui::MenuDef& cm = ui::labMenu();
        const ui::MenuScope* sc = ui::menuScope();
        REQUIRE(sc != NULL);
        CHECK_EQ(0u, sc->hiddenPagesLo & (1u << ui::pages::P_OLIMAR));

        // Combo Lab exposes Olimar > on Tab 0 (Main); the other 7 expose it in Speed & Stage (Sub).
        u8 expectedPage = (m == extra::kCurModeComboLab) ? extra::kCurPageMain : extra::kCurPageSub;
        const ui::Page* pg = cm.pages[expectedPage];
        REQUIRE(pg != NULL);
        int oliRow = -1;
        for (int r = 0; r < pg->count; r++)
        {
            if (pg->options[r].kind == ui::kKindMenu && pg->options[r].max == ui::pages::P_OLIMAR)
            {
                oliRow = r;
                break;
            }
        }
        REQUIRE(oliRow >= 0);
        CHECK_STR("Olimar", pg->options[oliRow].name);
        CHECK((pg->options[oliRow].flags & ui::kFlagHideWhenDisabled) != 0);
        REQUIRE(pg->options[oliRow].enabled != NULL);
        // Zero clutter for the other 44 fighters; visible when Olimar is in the match.
        s_curatedTestOlimarPresent = false;
        CHECK(!pg->options[oliRow].enabled());
        s_curatedTestOlimarPresent = true;
        CHECK(pg->options[oliRow].enabled());
        const char* desc = sc->optionDesc(expectedPage, static_cast<u8>(oliRow), &pg->options[oliRow]);
        CHECK(desc != NULL && desc[0] != '\0');
    }

    for (int i = 0; i < 11; i++)
    {
        u8 m = kNonOlimarModes[i];
        CHECK(!extra::curatedMenuAllowsOlimar(m));
        REQUIRE(extra::curatedMenuInstall(m, NULL));
        const ui::MenuDef& cm = ui::labMenu();
        for (int p = 0; p < 2; p++)
        {
            const ui::Page* pg = cm.pages[p == 0 ? extra::kCurPageMain : extra::kCurPageSub];
            if (pg == NULL) continue;
            for (int r = 0; r < pg->count; r++)
            {
                CHECK(!(pg->options[r].kind == ui::kKindMenu && pg->options[r].max == ui::pages::P_OLIMAR));
            }
        }
    }

    CHECK(extra::curatedMenuUninstall());
    main::setExtraHooks(NULL);
    storage::detach();
}

TEST(curated_menu, edgeguard_cpu_di_and_pick_angle_visibility)
{
    bootLab();
    main::ExtraHooks hooks = makeNoHooks();
    main::setExtraHooks(&hooks);
    ui::pages::ScenarioExtMenuState* ext = ui::pages::scenarioExtMenuState();
    memset(static_cast<void*>(ext), 0, sizeof(*ext));
    ext->edgeguardRole = extra::kEgRoleOffense;
    main::settings().cpu.options.control = cpu::kControlLab;
    main::settings().cpu.options.tdi = cpu::kTdiSurvival;

    REQUIRE(extra::curatedMenuInstall(extra::kCurModeEdgeguard, NULL));
    const ui::MenuDef& cm = ui::labMenu();
    const ui::Page* pg = cm.pages[extra::kCurPageMain];
    REQUIRE(pg != NULL);

    int diRow = -1;
    int pickRow = -1;
    for (int r = 0; r < pg->count; r++)
    {
        if (strcmp(pg->options[r].name, "DI") == 0) diRow = r;
        else if (strcmp(pg->options[r].name, "Pick DI Angle") == 0) pickRow = r;
    }
    REQUIRE(diRow >= 0);
    REQUIRE(pickRow == diRow + 1);
    REQUIRE(pg->options[diRow].enabled != NULL);
    REQUIRE(pg->options[pickRow].enabled != NULL);

    // Offense role with Survival DI: DI is visible, Pick DI Angle is hidden until Custom.
    CHECK(pg->options[diRow].enabled());
    CHECK(!pg->options[pickRow].enabled());
    CHECK((pg->options[diRow].flags & ui::kFlagHideWhenDisabled) != 0);
    CHECK((pg->options[pickRow].flags & ui::kFlagHideWhenDisabled) != 0);

    // Selecting Custom DI reveals Pick DI Angle cleanly.
    main::settings().cpu.options.tdi = cpu::kTdiCustom;
    CHECK(pg->options[diRow].enabled());
    CHECK(pg->options[pickRow].enabled());

    // Footer descriptions resolve for both DI and Pick DI Angle.
    const ui::MenuScope* sc = ui::menuScope();
    REQUIRE(sc != NULL && sc->optionDesc != NULL);
    const char* dDi = sc->optionDesc(extra::kCurPageMain, static_cast<u8>(diRow), &pg->options[diRow]);
    const char* dPick = sc->optionDesc(extra::kCurPageMain, static_cast<u8>(pickRow), &pg->options[pickRow]);
    CHECK(dDi != NULL && dDi[0] != '\0');
    CHECK(dPick != NULL && dPick[0] != '\0');

    // Editing DI via menuStep updates main::settings().cpu.options.tdi directly.
    ui::MenuState st;
    ui::menuReset(cm, st);
    st.railFocus = false;
    st.depth = 0;
    st.stack[0] = extra::kCurPageMain;
    st.cursor[extra::kCurPageMain] = static_cast<u8>(diRow);
    main::settings().cpu.options.tdi = cpu::kTdiSurvival;
    ui::MenuInput inRight = {0, 0, 0, 1, false, false, false, false};
    CHECK(ui::menuStep(cm, st, inRight));
    CHECK_EQ(static_cast<int>(cpu::kTdiNone), static_cast<int>(main::settings().cpu.options.tdi));
    CHECK(ui::menuStep(cm, st, inRight));
    CHECK_EQ(static_cast<int>(cpu::kTdiCombo), static_cast<int>(main::settings().cpu.options.tdi));

    // Switching to Defense role hides BOTH DI and Pick DI Angle (even when tdi == Custom).
    main::settings().cpu.options.tdi = cpu::kTdiCustom;
    ext->edgeguardRole = extra::kEgRoleDefense;
    CHECK(!pg->options[diRow].enabled());
    CHECK(!pg->options[pickRow].enabled());

    CHECK(extra::curatedMenuUninstall());
    main::setExtraHooks(NULL);
    storage::detach();
}
