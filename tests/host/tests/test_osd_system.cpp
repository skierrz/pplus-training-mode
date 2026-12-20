// OSD placement, theming, and per-drill OSD delta tests.
#include "extra/menu_descriptions.h"
#include "extra/menu_summaries.h"
#include "extra/theme_ini.h"
#include "extra/theme_ini_core.h"
#include "host/card.h"
#include "host/fakes.h"
#include "host/log.h"
#include "host/fixtures.h"
#include "host/test.h"
#include "main/settings.h"
#include "main/storage/areas.h"
#include "main/storage/block.h"
#include "main/storage/file_io.h"
#include "main/storage/format.h"
#include "main/storage/notice.h"
#include "main/storage/settings_file.h"
#include "main/storage/storage.h"
#include "main/ui/hud_layout.h"
#include "main/ui/lab_menu.h"
#include "main/ui/menu.h"
#include "main/ui/menu_theme_core.h"
#include "main/ui/osd.h"
#include "main/ui/osd_place.h"
#include "main/ui/osd_theme_core.h"
#include "main/ui/pages/pages.h"
#include "main/ui/pages/scenarios.h"
#include "main/ui/state_colors.h"
#include "main/ui/style.h"
#include "main/ui/suggested_osds.h"
#include "shared/block_layout.h"
#include "shared/drill_session.h"
#include "shared/interface.h"
#include <memory.h>
#include <stddef.h>
#include <string.h>

using namespace host::fix;

// ---- test_osd_place.cpp ----
namespace osd_place_unit {
using namespace tm;

TEST(osd_place, hud_and_sides_align_and_step_upward)
{
    const float xs[2] = {1.0f, 0.75f};
    for (int k = 0; k < 2; k++)
    {
        float ws = osd::widthScale(xs[k]);
        float half = osd::kBoxWidth * ws * 0.5f;
        float minX = ui::layout::kSafeMarginX + half;
        float maxX = 640.0f - ui::layout::kSafeMarginX - half;
        for (int p = 0; p < 4; p++)
        {
            osd::StackPlace h = osd::stackPlace(osd::kPositionHud, p, xs[k]);
            float right = xs[k] < 1.0f ? osd::kHudRight[p] : osd::kHudRight43[p];
            float hx = right - half;
            if (hx < minX) hx = minX;
            if (hx > maxX) hx = maxX;
            CHECK_NEAR(hx, h.x, 0.001f);
            CHECK_NEAR(osd::kDigitsTop - osd::kHudGap - osd::kBoxHeight * 0.5f, h.y, 0.001f);
            CHECK_EQ(0.0f, h.dx);
            CHECK_EQ(-osd::kPitch, h.dy);

            // 4-player Sides keeps the four evenly spaced columns.
            osd::StackPlace s4 = osd::stackPlace(osd::kPositionSides, p, xs[k], 0.0f, 0.0f, 4);
            float sx = osd::kSidesX[p];
            if (sx < minX) sx = minX;
            if (sx > maxX) sx = maxX;
            CHECK_NEAR(sx, s4.x, 0.001f);
            CHECK_EQ(osd::kSidesY, s4.y);
            CHECK_EQ(0.0f, s4.dx);
            CHECK_EQ(-osd::kPitch, s4.dy);
        }
        // 1v1 Sides anchors P1/P2 inside CRT-safe margins, pulled gently inward on 16:9.
        float marginX = xs[k] < 1.0f ? 46.0f : ui::layout::kSafeMarginX;
        osd::StackPlace s1 = osd::stackPlace(osd::kPositionSides, 0, xs[k], 0.0f, 0.0f, 2);
        osd::StackPlace s2 = osd::stackPlace(osd::kPositionSides, 1, xs[k], 0.0f, 0.0f, 2);
        osd::StackPlace h2 = osd::stackPlace(osd::kPositionHud, 1, xs[k], 0.0f, 0.0f, 2);
        CHECK_NEAR(marginX + half, s1.x, 0.001f);
        CHECK_NEAR(640.0f - marginX - half, s2.x, 0.001f);
        CHECK(s2.x - h2.x >= 250.0f);
    }
}

TEST(osd_place, top_left_rows_grow_right_inside_safe_area)
{
    const float rowPitch = osd::kBoxHeight + osd::kTopRowGap;
    for (int p = 0; p < 4; p++)
    {
        osd::StackPlace t = osd::stackPlace(osd::kPositionTopLeft, p, 1.0f);
        CHECK_NEAR(ui::layout::kSafeMarginX + osd::kBoxWidth * 0.5f, t.x, 0.001f);
        CHECK_NEAR(ui::layout::kSafeMarginY + osd::kBoxHeight * 0.5f + p * rowPitch, t.y, 0.001f);
        CHECK_NEAR(osd::kBoxWidth + osd::kTopColGap, t.dx, 0.001f);
        CHECK_EQ(0.0f, t.dy);
    }
    osd::StackPlace w = osd::stackPlace(osd::kPositionTopLeft, 0, 0.75f);
    float ws = osd::widthScale(0.75f);
    CHECK_NEAR(ui::layout::kSafeMarginX + osd::kBoxWidth * ws * 0.5f, w.x, 0.001f);
    CHECK_NEAR((osd::kBoxWidth + osd::kTopColGap) * ws, w.dx, 0.001f);
}

TEST(osd_place, top_right_mirrors_top_left)
{
    const float xs[2] = {1.0f, 0.75f};
    for (int k = 0; k < 2; k++)
    {
        for (int p = 0; p < 4; p++)
        {
            osd::StackPlace l = osd::stackPlace(osd::kPositionTopLeft, p, xs[k]);
            osd::StackPlace r = osd::stackPlace(osd::kPositionTopRight, p, xs[k]);
            CHECK_NEAR(640.0f - l.x, r.x, 0.001f);
            CHECK_EQ(l.y, r.y);
            CHECK_EQ(-l.dx, r.dx);
            CHECK_EQ(0.0f, r.dy);
        }
    }
}

TEST(osd_place, top_rows_are_on_screen_and_apart)
{
    const float xs[2] = {1.0f, 0.75f};
    const float halfH = osd::kBoxHeight * 0.5f;
    for (int k = 0; k < 2; k++)
    {
        float halfW = osd::kBoxWidth * xs[k] * 0.5f;
        for (int pos = osd::kPositionTopLeft; pos <= osd::kPositionTopRight; pos++)
        {
            for (int p = 0; p < 4; p++)
            {
                osd::StackPlace t = osd::stackPlace(pos, p, xs[k]);
                CHECK(t.x - halfW >= 0.0f && t.x + halfW <= 640.0f);
                CHECK(t.y - halfH >= 0.0f && t.y + halfH <= 480.0f);
                CHECK(t.dx * t.dx >= (2.0f * halfW) * (2.0f * halfW));
                if (p > 0)
                {
                    CHECK(t.y - osd::stackPlace(pos, p - 1, xs[k]).y >= osd::kBoxHeight);
                }
            }
        }
    }
}

TEST(osd_place, an_unknown_position_is_hud)
{
    osd::StackPlace h = osd::stackPlace(osd::kPositionHud, 1, 1.0f);
    osd::StackPlace u = osd::stackPlace(osd::kPositionCount, 1, 1.0f);
    CHECK_EQ(h.x, u.x);
    CHECK_EQ(h.y, u.y);
    CHECK_EQ(h.dy, u.dy);
}

TEST(osd_place, hud_43_aligns_with_damage_readouts_on_screen_and_apart)
{
    // Brawl's info_training.pac 4:3 Info SCN0 camera (pos z 136.5, fovy 20,
    // aspect 1.26894 -> 10.477495 px/unit), InfPos_TopN frame 4 pos01..pos04
    // X = {-21.5004, -7.5043, 6.4991, 20.4957}, InfDamage0_TopN pers glyph
    // right edge dx = +5.7360.
    const float pos43[4] = {-21.5004f, -7.5043f, 6.4991f, 20.4957f};
    const float pxPerUnit = 10.477495f;
    const float persDx = 5.7360f;
    const float half = osd::kBoxWidth * 0.5f;
    // 16:9 InfoWide SCN0 (aspect 1.73232 -> 7.674860 px/unit), InfPos_TopN
    // frame 14 pos01..pos04 X = {-28.5033, -9.5048, 9.4948, 27.4933}.
    const float pos16[4] = {-28.5033f, -9.5048f, 9.4948f, 27.4933f};
    const float pxPerUnit16 = 7.674860f;
    for (int p = 0; p < 4; p++)
    {
        osd::StackPlace h = osd::stackPlace(osd::kPositionHud, p, 1.0f);
        float expectedRight = 320.0f + (pos43[p] + persDx) * pxPerUnit;
        float right = h.x + half;
        float left = h.x - half;
        if (p == 0 && expectedRight - osd::kBoxWidth < ui::layout::kSafeMarginX)
        {
            CHECK_NEAR(ui::layout::kSafeMarginX, left, 0.001f);
        }
        else
        {
            CHECK_NEAR(expectedRight, right, 0.6f);
            CHECK_NEAR(osd::kHudRight43[p], right, 0.001f);
        }
        CHECK(left >= ui::layout::kSafeMarginX && right <= 640.0f - ui::layout::kSafeMarginX);
        if (p > 0)
        {
            osd::StackPlace prev = osd::stackPlace(osd::kPositionHud, p - 1, 1.0f);
            CHECK(left >= prev.x + half);
        }
        osd::StackPlace w = osd::stackPlace(osd::kPositionHud, p, 0.75f);
        float expectedRight16 = 320.0f + (pos16[p] + persDx) * pxPerUnit16;
        CHECK_NEAR(osd::kHudRight[p], w.x + osd::kBoxWidth * osd::widthScale(0.75f) * 0.5f, 0.001f);
        CHECK_NEAR(expectedRight16, osd::kHudRight[p], 1.5f);
    }
}

TEST(osd_place, all_positions_fit_on_screen_and_stay_apart_in_43_and_169)
{
    const float xs[2] = {1.0f, 0.75f};
    const float halfH = osd::kBoxHeight * 0.5f;
    for (int k = 0; k < 2; k++)
    {
        float halfW = osd::kBoxWidth * xs[k] * 0.5f;
        for (int pos = osd::kPositionHud; pos <= osd::kPositionSides; pos++)
        {
            for (int p = 0; p < 4; p++)
            {
                osd::StackPlace s = osd::stackPlace(pos, p, xs[k], 0.0f, 0.0f, 4);
                CHECK(s.x - halfW >= 0.0f && s.x + halfW <= 640.0f);
                CHECK(s.y - halfH >= 0.0f && s.y + halfH <= 480.0f);
                if (p > 0)
                {
                    osd::StackPlace prev = osd::stackPlace(pos, p - 1, xs[k], 0.0f, 0.0f, 4);
                    CHECK(s.x - prev.x >= 2.0f * halfW);
                }
            }
        }
        for (int pos = osd::kPositionTopLeft; pos <= osd::kPositionTopRight; pos++)
        {
            for (int p = 0; p < 4; p++)
            {
                osd::StackPlace t = osd::stackPlace(pos, p, xs[k]);
                for (int slot = 0; slot < 3; slot++)
                {
                    float cx = t.x + slot * t.dx;
                    CHECK(cx - halfW >= 0.0f && cx + halfW <= 640.0f);
                    CHECK(t.y - halfH >= 0.0f && t.y + halfH <= 480.0f);
                }
            }
        }
    }
}

TEST(osd_place, floor_lifts_lower_stacks_above_rec_bar_and_leaves_top_rows)
{
    const float floorY = ui::layout::recBarOsdFloor();
    const float barTop = ui::layout::kRecBarCentreY - ui::layout::kRecBarHeight * 0.5f;
    CHECK_NEAR(barTop - 6.0f, floorY, 0.001f);
    const float xs[2] = {1.0f, 0.75f};
    for (int k = 0; k < 2; k++)
    {
        for (int p = 0; p < 4; p++)
        {
            for (int pos = osd::kPositionHud; pos <= osd::kPositionSides; pos++)
            {
                osd::StackPlace base = osd::stackPlace(pos, p, xs[k]);
                osd::StackPlace lifted = osd::stackPlace(pos, p, xs[k], floorY);
                CHECK_EQ(base.x, lifted.x);
                CHECK_EQ(base.dx, lifted.dx);
                CHECK_EQ(base.dy, lifted.dy);
                CHECK(lifted.y < base.y);
                CHECK_NEAR(floorY, lifted.y + osd::kBoxHeight * 0.5f, 0.001f);
            }
            for (int pos = osd::kPositionTopLeft; pos <= osd::kPositionTopRight; pos++)
            {
                osd::StackPlace base = osd::stackPlace(pos, p, xs[k]);
                osd::StackPlace withFloor = osd::stackPlace(pos, p, xs[k], floorY);
                CHECK(base.y + osd::kBoxHeight * 0.5f < floorY);
                CHECK_EQ(base.x, withFloor.x);
                CHECK_EQ(base.y, withFloor.y);
            }
        }
    }
}

TEST(osd_place, vs_stock_floor_clears_stock_icons_during_glide_in)
{
    // Offline VS stock icons sit around y = 384..397; capping floorY at 374.0f
    // leaves >= 5px clearance even on frame-0 glide-in (+4.9px downward offset).
    const float vsFloorY = 374.0f;
    const float xs[2] = {1.0f, 0.75f};
    for (int k = 0; k < 2; k++)
    {
        for (int p = 0; p < 4; p++)
        {
            for (int pos = osd::kPositionHud; pos <= osd::kPositionSides; pos++)
            {
                osd::StackPlace s = osd::stackPlace(pos, p, xs[k], vsFloorY);
                float bottomWithGlide = s.y + osd::kBoxHeight * 0.5f + 4.9f;
                CHECK(bottomWithGlide < 384.0f);
            }
        }
    }
}
} // namespace osd_place_unit

// ---- test_osd_theme.cpp ----
namespace osd_theme_unit {
using namespace tm;
using main::Settings;

namespace {
    const char kFileA[] = "settings-a.bin";
    const char kFileB[] = "settings-b.bin";


    void saveStorage()
    {
        storage::settingsMenuClosed();
        for (int i = 0; i < 4; i++)
        {
            storage::onRender(host::fakes::match());
        }
    }




    ui::MenuInput makeInput(int up, int down, int left, int right, bool a, bool b)
    {
        ui::MenuInput in;
        memset(&in, 0, sizeof(in));
        in.up = up;
        in.down = down;
        in.left = left;
        in.right = right;
        in.a = a;
        in.b = b;
        return in;
    }
}

TEST(osd_theme, presets_opacity_track_darkening_and_drop_shadow)
{
    static const u8 kExpectedAlpha[main::kOsdStyleCount] = {0x00u, 0x8Cu, 0xE0u};

    // Monochrome neutral obsidian HUD card theme across Bare Text / Smoked / Solid styles.
    for (u8 st = 0; st < main::kOsdStyleCount; st++)
    {
        CHECK_EQ(static_cast<int>(kExpectedAlpha[st]), static_cast<int>(osd::bodyAlphaByte(st)));
        osd::ThemeColors t = osd::resolveTheme(0, st);
        if (st == main::kOsdStyleBare)
        {
            CHECK_EQ(0u, t.bodyColor);
            CHECK_EQ(0u, t.trackColor);
            CHECK_EQ(0x000000D8u, t.shadowColor);
        }
        else if (st == main::kOsdStyleSmoked)
        {
            CHECK_EQ(0x1010108Cu, t.bodyColor);
            CHECK_EQ(0x08080800u | osd::trackAlphaByte(st), t.trackColor);
            CHECK_EQ(0x00000090u, t.shadowColor);
        }
        else
        {
            CHECK_EQ(0x101010E0u, t.bodyColor);
            CHECK_EQ(0x08080800u | osd::trackAlphaByte(st), t.trackColor);
            CHECK_EQ(0x00000040u, t.shadowColor);
        }
    }
    // Legacy bgColor byte is ignored (all cards use neutral obsidian #101010); out-of-range style clamps to Smoked.
    CHECK_EQ(osd::resolveTheme(0, main::kOsdStyleSmoked).bodyColor,
             osd::resolveTheme(6, main::kOsdStyleSmoked).bodyColor);
    CHECK_EQ(static_cast<int>(main::kOsdStyleSmoked), static_cast<int>(osd::clampBgStyle(99)));
    osd::ThemeColors clamped = osd::resolveTheme(200, 200);
    osd::ThemeColors defTheme = osd::resolveTheme(0, main::kOsdStyleSmoked);
    CHECK_EQ(defTheme.bodyColor, clamped.bodyColor);
    CHECK_EQ(defTheme.trackColor, clamped.trackColor);
    CHECK_EQ(defTheme.shadowColor, clamped.shadowColor);
}

TEST(osd_theme, display_theme_menu_navigation_and_descriptions)
{
    bootStorage();
    const ui::MenuDef& menu = ui::labMenu();
    const ui::Page& displayPage = *menu.pages[ui::pages::P_DISPLAY];
    const ui::Page& osdPage = *menu.pages[ui::pages::P_OSD_MENU];
    const ui::Page& ctrlPage = *menu.pages[ui::pages::P_CONTROLS];

    // Colorblind Mode lives on Display row 11, OSD Style & Fade Over Fighters live on OSDs rows 8 & 10,
    // Menu Accent lives on Controls row 7.
    CHECK_STR("Colorblind Mode", displayPage.options[11].name);
    CHECK_STR("OSD Style", osdPage.options[8].name);
    CHECK_STR("Fade Over Fighters", osdPage.options[10].name);
    CHECK_STR("Menu Accent", ctrlPage.options[7].name);
    CHECK_EQ(static_cast<int>(main::kDefaultOsdAlpha), static_cast<int>(main::settings().osd.bgAlpha));
    CHECK_EQ(static_cast<int>(main::kMenuAccentTeal), static_cast<int>(main::settings().osd.menuAccent));
    CHECK_EQ(static_cast<int>(main::kColorblindOff), static_cast<int>(main::settings().osd.colorblindMode));

    // Descriptions exist for every row of Display, OSDs, and Controls.
    for (u8 r = 0; r < displayPage.count; r++)
    {
        const char* desc = extra::optionDesc(ui::pages::P_DISPLAY, r);
        REQUIRE(desc != NULL && desc[0] != '\0');
    }
    for (u8 r = 0; r < osdPage.count; r++)
    {
        const char* desc = extra::optionDesc(ui::pages::P_OSD_MENU, r);
        REQUIRE(desc != NULL && desc[0] != '\0');
    }
    for (u8 r = 0; r < ctrlPage.count; r++)
    {
        const char* desc = extra::optionDesc(ui::pages::P_CONTROLS, r);
        REQUIRE(desc != NULL && desc[0] != '\0');
    }

    // Edit Menu Accent on Controls row 7, Colorblind Mode on Display row 11, OSD Style on OSDs row 7.
    ui::MenuState state;
    ui::menuReset(menu, state);
    state.category = 6;
    state.railFocus = false;
    state.depth = 0;
    state.stack[0] = ui::pages::P_CONTROLS;
    state.cursor[ui::pages::P_CONTROLS] = 7;
    CHECK(ui::menuStep(menu, state, makeInput(0, 0, 0, 1, false, false)));
    CHECK(ui::menuStep(menu, state, makeInput(0, 0, 0, 1, false, false)));
    CHECK_EQ(static_cast<int>(main::kMenuAccentViolet), static_cast<int>(main::settings().osd.menuAccent));

    state.stack[0] = ui::pages::P_DISPLAY;
    state.cursor[ui::pages::P_DISPLAY] = 11;
    CHECK(ui::menuStep(menu, state, makeInput(0, 0, 0, 1, false, false)));
    CHECK_EQ(static_cast<int>(main::kColorblindDeuteran), static_cast<int>(main::settings().osd.colorblindMode));

    state.stack[0] = ui::pages::P_OSD_MENU;
    state.cursor[ui::pages::P_OSD_MENU] = 8;
    CHECK(ui::menuStep(menu, state, makeInput(0, 0, 1, 0, false, false)));
    CHECK_EQ(static_cast<int>(main::kOsdStyleBare), static_cast<int>(main::settings().osd.bgAlpha));
    storage::detach();
}

TEST(osd_theme, menu_accent_palettes_and_info_theme_v2)
{
    // Preset 0 (P+ Teal) matches baseline style.h constants byte-for-byte.
    const ui::MenuPalette& teal = ui::menuPalette(main::kMenuAccentTeal);
    CHECK_EQ(ui::style::kLabBevelLight, teal.bevelLight);
    CHECK_EQ(ui::style::kLabBevelDark, teal.bevelDark);
    CHECK_EQ(ui::style::kLabHeaderTop, teal.headerTop);
    CHECK_EQ(ui::style::kLabHeaderBot, teal.headerBot);
    CHECK_EQ(ui::style::kLabRailTop, teal.railTop);
    CHECK_EQ(ui::style::kLabRailBot, teal.railBot);
    CHECK_EQ(ui::style::kLabBaseTop, teal.baseTop);
    CHECK_EQ(ui::style::kLabBaseBot, teal.baseBot);
    CHECK_EQ(ui::style::kLabDescTopCol, teal.descTop);
    CHECK_EQ(ui::style::kLabDescBotCol, teal.descBot);
    CHECK_EQ(ui::style::kLabDivider, teal.divider);
    CHECK_EQ(ui::style::kLabTealTop, teal.accentTop);
    CHECK_EQ(ui::style::kLabTealBot, teal.accentBot);
    CHECK_EQ(ui::style::kLabTealSheen, teal.accentSheen);
    CHECK_EQ(ui::style::kLabTealEdge, teal.accentEdge);
    CHECK_EQ(ui::style::kLabActiveTabText, teal.activeTabText);
    CHECK_EQ(ui::style::kLabTabTop, teal.tabTop);
    CHECK_EQ(ui::style::kLabTabBot, teal.tabBot);
    CHECK_EQ(ui::style::kLabTabInactiveText, teal.tabInactiveText);
    CHECK_EQ(ui::style::kLabMutedText, teal.mutedText);
    CHECK_EQ(ui::style::kLabDescText, teal.descText);

    // Every Menu Accent preset has distinct header & active pill gradients and
    // preserves vertical gradient depth (top != bot).
    for (u8 i = 0; i < main::kMenuAccentCount; i++)
    {
        const ui::MenuPalette& p = ui::menuPalette(i);
        CHECK(p.headerTop != p.headerBot);
        CHECK(p.railTop != p.railBot);
        CHECK(p.baseTop != p.baseBot);
        CHECK(p.accentTop != p.accentBot);
        for (u8 j = 0; j < i; j++)
        {
            const ui::MenuPalette& q = ui::menuPalette(j);
            CHECK(p.headerTop != q.headerTop);
            CHECK(p.accentTop != q.accentTop);
        }
    }
    // Out-of-range Menu Accent clamps safely to default Teal.
    CHECK_EQ(teal.headerTop, ui::menuPalette(99).headerTop);

    // Info Display Theme: locked to neutral smoked obsidian 40% (#1010106C) regardless of legacy bytes.
    ui::InfoThemeColors def = ui::resolveInfoTheme(main::kInfoBgDefault, main::kInfoAlphaDefault);
    CHECK_EQ(0x1010106Cu, def.fillColor);
    CHECK_EQ(0u, def.shadowColor);
    ui::InfoThemeColors clamped = ui::resolveInfoTheme(250, 250);
    CHECK_EQ(0x1010106Cu, clamped.fillColor);
    CHECK_EQ(0u, clamped.shadowColor);
}

TEST(osd_theme, sd_migration_from_22_byte_pre3_osd_area_and_round_trip)
{
    CHECK_EQ(2, static_cast<int>(main::kSettingsVersion));
    CHECK_EQ(32u, sizeof(main::OsdSettings));
    CHECK_EQ(740u, sizeof(Settings));
    CHECK_EQ(110u, offsetof(Settings, osd.bgColor));
    CHECK_EQ(111u, offsetof(Settings, osd.bgAlpha));
    CHECK_EQ(112u, offsetof(Settings, osd.menuAccent));
    CHECK_EQ(113u, offsetof(Settings, osd.infoBgColor));
    CHECK_EQ(114u, offsetof(Settings, osd.infoBgAlpha));
    CHECK_EQ(115u, offsetof(Settings, osd.timingBar));
    CHECK_EQ(116u, offsetof(Settings, osd.preset));
    CHECK_EQ(117u, offsetof(Settings, osd.movementFx));
    CHECK_EQ(118u, offsetof(Settings, osd.colorblindMode));
    CHECK_EQ(119u, offsetof(Settings, osd.suggestedOsds));
    CHECK_EQ(22u, offsetof(main::OsdSettings, bgColor));
    CHECK_EQ(31u, offsetof(main::OsdSettings, suggestedOsds));

    // Boot clean and verify defaults.
    bootStorage();
    CHECK_EQ(3, static_cast<int>(main::settings().osd.maxMessages));
    CHECK_EQ(static_cast<int>(main::kDefaultOsdBgColor), static_cast<int>(main::settings().osd.bgColor));
    CHECK_EQ(static_cast<int>(main::kDefaultOsdAlpha), static_cast<int>(main::settings().osd.bgAlpha));
    CHECK_EQ(static_cast<int>(main::kMenuAccentTeal), static_cast<int>(main::settings().osd.menuAccent));
    CHECK_EQ(static_cast<int>(main::kInfoBgDefault), static_cast<int>(main::settings().osd.infoBgColor));
    CHECK_EQ(static_cast<int>(main::kInfoAlphaDefault), static_cast<int>(main::settings().osd.infoBgAlpha));
    CHECK_EQ(static_cast<int>(main::kTimingBarOff), static_cast<int>(main::settings().osd.timingBar));
    CHECK_EQ(static_cast<int>(main::kMovementFxOff), static_cast<int>(main::settings().osd.movementFx));
    CHECK_EQ(static_cast<int>(main::kColorblindOff), static_cast<int>(main::settings().osd.colorblindMode));
    CHECK_EQ(1, static_cast<int>(main::settings().osd.suggestedOsds));

    // Save custom Theme v2 + timing meter + tech sparkle + colorblind mode + suggestedOsds + pre-existing OSD settings and verify round-trip.
    main::settings().osd.wavedash = 1;
    main::settings().osd.maxMessages = 2;
    main::settings().osd.bgColor = main::kOsdBgCrimson;
    main::settings().osd.bgAlpha = main::kOsdStyleSolid;
    main::settings().osd.menuAccent = main::kMenuAccentCrimson;
    main::settings().osd.infoBgColor = main::kInfoBgViolet;
    main::settings().osd.infoBgAlpha = main::kInfoAlpha20;
    main::settings().osd.timingBar = main::kTimingBarWavedash;
    main::settings().osd.movementFx = main::kMovementFxBoth;
    main::settings().osd.colorblindMode = main::kColorblindDeuteran;
    main::settings().osd.suggestedOsds = 0;
    saveStorage();
    storage::detach();

    REQUIRE(host::card::has(kFileA));
    storage::AreaEntry* osdArea = findAreaEntry(kFileA, storage::kAreaOsd);
    REQUIRE(osdArea != NULL);
    CHECK_EQ(32u, osdArea->used);

    bootStorage();
    CHECK_LOG("21 areas, 0 with new fields, 0 at defaults, 0 unknown");
    CHECK_EQ(1, static_cast<int>(main::settings().osd.wavedash));
    CHECK_EQ(2, static_cast<int>(main::settings().osd.maxMessages));
    CHECK_EQ(static_cast<int>(main::kOsdBgCrimson), static_cast<int>(main::settings().osd.bgColor));
    CHECK_EQ(static_cast<int>(main::kOsdStyleSolid), static_cast<int>(main::settings().osd.bgAlpha));
    CHECK_EQ(static_cast<int>(main::kMenuAccentCrimson), static_cast<int>(main::settings().osd.menuAccent));
    CHECK_EQ(static_cast<int>(main::kInfoBgViolet), static_cast<int>(main::settings().osd.infoBgColor));
    CHECK_EQ(static_cast<int>(main::kInfoAlpha20), static_cast<int>(main::settings().osd.infoBgAlpha));
    CHECK_EQ(static_cast<int>(main::kTimingBarWavedash), static_cast<int>(main::settings().osd.timingBar));
    CHECK_EQ(static_cast<int>(main::kMovementFxBoth), static_cast<int>(main::settings().osd.movementFx));
    CHECK_EQ(static_cast<int>(main::kColorblindDeuteran), static_cast<int>(main::settings().osd.colorblindMode));
    CHECK_EQ(0, static_cast<int>(main::settings().osd.suggestedOsds));
    storage::detach();

    // Simulate pre-SuggestedOSDs v2 SD file where kAreaOsd had used == 31 and kAreaOsdPresets had used == 12:
    // upgrades silently with suggestedOsds defaulting to On (1) and movementFxStyle defaulting to Flash (0), zero notice.
    osdArea = findAreaEntry(kFileA, storage::kAreaOsd);
    REQUIRE(osdArea != NULL);
    osdArea->used = 31;
    storage::AreaEntry* presetsArea = findAreaEntry(kFileA, storage::kAreaOsdPresets);
    REQUIRE(presetsArea != NULL);
    CHECK_EQ(16u, presetsArea->used);
    presetsArea->used = 12;
    resealFile(kFileA);
    storage::noticeClear();
    bootStorage();
    CHECK(!storage::noticeActive());
    CHECK_EQ(1, static_cast<int>(main::settings().osd.suggestedOsds));
    CHECK_EQ(static_cast<int>(main::kMovementFxStyleFlash), static_cast<int>(main::settings().osdPresets.movementFxStyle));
    CHECK_EQ(0, static_cast<int>(main::settings().osdPresets.rarOsd));
    CHECK_EQ(0, static_cast<int>(main::settings().osdPresets.bReverseOsd));
    CHECK_EQ(static_cast<int>(main::kColorblindDeuteran), static_cast<int>(main::settings().osd.colorblindMode));
    storage::detach();
    presetsArea = findAreaEntry(kFileA, storage::kAreaOsdPresets);
    REQUIRE(presetsArea != NULL);
    presetsArea->used = 16;

    // Simulate Theme v1 SD file where kAreaOsd had used == 24 (ending after bgAlpha):
    // must preserve bgColor/bgAlpha and default Theme v2 + timingBar + movementFx fields.
    osdArea = findAreaEntry(kFileA, storage::kAreaOsd);
    REQUIRE(osdArea != NULL);
    osdArea->used = 24;
    resealFile(kFileA);

    bootStorage();
    CHECK_LOG("21 areas, 1 with new fields, 0 at defaults, 0 unknown");
    CHECK_EQ(static_cast<int>(main::kOsdBgCrimson), static_cast<int>(main::settings().osd.bgColor));
    CHECK_EQ(static_cast<int>(main::kOsdStyleSolid), static_cast<int>(main::settings().osd.bgAlpha));
    CHECK_EQ(static_cast<int>(main::kMenuAccentTeal), static_cast<int>(main::settings().osd.menuAccent));
    CHECK_EQ(static_cast<int>(main::kInfoBgDefault), static_cast<int>(main::settings().osd.infoBgColor));
    CHECK_EQ(static_cast<int>(main::kInfoAlphaDefault), static_cast<int>(main::settings().osd.infoBgAlpha));
    CHECK_EQ(static_cast<int>(main::kTimingBarOff), static_cast<int>(main::settings().osd.timingBar));
    CHECK_EQ(static_cast<int>(main::kMovementFxOff), static_cast<int>(main::settings().osd.movementFx));
    storage::detach();

    // Simulate pre3 SD file where kAreaOsd had used == 22 (ending after maxMessages):
    // must migrate cleanly to default OSD Style (Smoked) while preserving earlier OSD settings.
    osdArea = findAreaEntry(kFileA, storage::kAreaOsd);
    REQUIRE(osdArea != NULL);
    osdArea->used = 22;
    resealFile(kFileA);

    bootStorage();
    CHECK_LOG("21 areas, 1 with new fields, 0 at defaults, 0 unknown");
    CHECK_LOG("storage: notice: Lab settings from an older version: new ones at defaults");
    CHECK_EQ(1, static_cast<int>(main::settings().osd.wavedash));
    CHECK_EQ(2, static_cast<int>(main::settings().osd.maxMessages));
    CHECK_EQ(static_cast<int>(main::kDefaultOsdBgColor), static_cast<int>(main::settings().osd.bgColor));
    CHECK_EQ(static_cast<int>(main::kDefaultOsdAlpha), static_cast<int>(main::settings().osd.bgAlpha));
    CHECK_EQ(static_cast<int>(main::kMenuAccentTeal), static_cast<int>(main::settings().osd.menuAccent));
    CHECK_EQ(static_cast<int>(main::kInfoBgDefault), static_cast<int>(main::settings().osd.infoBgColor));
    CHECK_EQ(static_cast<int>(main::kInfoAlphaDefault), static_cast<int>(main::settings().osd.infoBgAlpha));
    CHECK_EQ(static_cast<int>(main::kTimingBarOff), static_cast<int>(main::settings().osd.timingBar));
    CHECK_EQ(1, static_cast<int>(main::settings().osd.suggestedOsds));
    storage::detach();

    // Corrupt / out-of-range theme bytes in kAreaOsd are clamped/migrated on load.
    osdArea = findAreaEntry(kFileA, storage::kAreaOsd);
    REQUIRE(osdArea != NULL);
    osdArea->used = 28;
    u8* raw = host::card::data(kFileA) + osdArea->offset;
    raw[offsetof(main::OsdSettings, bgColor)] = 0xFE;
    raw[offsetof(main::OsdSettings, bgAlpha)] = 0xFF;
    raw[offsetof(main::OsdSettings, menuAccent)] = 0xEE;
    raw[offsetof(main::OsdSettings, infoBgColor)] = 0xFD;
    raw[offsetof(main::OsdSettings, infoBgAlpha)] = 0xFC;
    raw[offsetof(main::OsdSettings, timingBar)] = 0xFB;
    resealFile(kFileA);

    bootStorage();
    CHECK_EQ(static_cast<int>(main::kOsdBgViolet), static_cast<int>(main::settings().osd.bgColor));
    CHECK_EQ(static_cast<int>(main::kOsdStyleSolid), static_cast<int>(main::settings().osd.bgAlpha));
    CHECK_EQ(static_cast<int>(main::kMenuAccentCustom), static_cast<int>(main::settings().osd.menuAccent));
    CHECK_EQ(static_cast<int>(main::kInfoBgCrimson), static_cast<int>(main::settings().osd.infoBgColor));
    CHECK_EQ(static_cast<int>(main::kInfoAlpha100), static_cast<int>(main::settings().osd.infoBgAlpha));
    // Out-of-range timingBar (0xFB) migrates safely to Off (0) BEFORE clamp!
    CHECK_EQ(static_cast<int>(main::kTimingBarOff), static_cast<int>(main::settings().osd.timingBar));
    storage::detach();

    // Verify Layer 1 & Layer 2 Colorblind Mode palettes are distinct across all 4 modes.
    for (u8 m = 0; m < main::kColorblindCount; m++)
    {
        gfx::Rgba gGood = ui::gradeColor(ui::kGradeGood, m);
        gfx::Rgba gOkay = ui::gradeColor(ui::kGradeOkay, m);
        gfx::Rgba gBad = ui::gradeColor(ui::kGradeBad, m);
        CHECK(gGood != gOkay && gOkay != gBad && gGood != gBad);

        gfx::Rgba sStrike = ui::stateColor(ui::kStateColorStrike, m);
        gfx::Rgba sGrab = ui::stateColor(ui::kStateColorGrab, m);
        gfx::Rgba sLag = ui::stateColor(ui::kStateColorLag, m);
        gfx::Rgba sStun = ui::stateColor(ui::kStateColorStun, m);
        gfx::Rgba sGalint = ui::stateColor(ui::kStateColorGalint, m);
        CHECK(sStrike != sGrab && sGrab != sLag && sStrike != sLag && sStun != sLag && sGalint != sLag);
    }
    CHECK_EQ(0x5B5F68FFu, ui::stateColor(ui::kStateColorLag, main::kColorblindOff));
    CHECK_EQ(0xF59824FFu, ui::stateColor(ui::kStateColorStun, main::kColorblindOff));
    CHECK_EQ(0xCC4CF5FFu, ui::stateColor(ui::kStateColorGrab, main::kColorblindOff));
    CHECK_EQ(0x6EF8F2FFu, ui::stateColor(ui::kStateColorGalint, main::kColorblindOff));
    // Off remaps to exact identity; Deuteran remaps both new bold and legacy green/red to sky/vermilion.
    CHECK_EQ(0x2CE872FFu, ui::remapGradeColor(0x2CE872FFu, main::kColorblindOff));
    CHECK_EQ(0x33C4FFFFu, ui::remapGradeColor(0x2CE872FFu, main::kColorblindDeuteran));
    CHECK_EQ(0xA82C00FFu, ui::remapGradeColor(0xFF4250FFu, main::kColorblindDeuteran));
    CHECK_EQ(0x33C4FFFFu, ui::remapGradeColor(0x4ADE80FFu, main::kColorblindDeuteran));
    CHECK_EQ(0xA82C00FFu, ui::remapGradeColor(0xFF948AFFu, main::kColorblindDeuteran));
}

TEST(osd_theme, suggested_osds_mask_non_destructive_across_drills_and_scenarios)
{
    // Training Lab (neither drill nor scenario active) gets zero suggested OSDs.
    CHECK_EQ(0u, ui::suggestedOsdMask(drills::kDrillNone, ui::pages::kPresetOff));

    // Dedicated Skill Drills with their own Timing Bar + Panel B suppress redundant auto-OSDs.
    CHECK_EQ(0u, ui::suggestedOsdMask(drills::kDrillLedgedash, ui::pages::kPresetOff));
    CHECK_EQ(0u, ui::suggestedOsdMask(drills::kDrillWavedash, ui::pages::kPresetOff));
    CHECK_EQ(0u, ui::suggestedOsdMask(drills::kDrillLCancel, ui::pages::kPresetOff));
    CHECK_EQ(0u, ui::suggestedOsdMask(drills::kDrillPowershield, ui::pages::kPresetOff));
    CHECK_EQ(0u, ui::suggestedOsdMask(drills::kDrillDacus, ui::pages::kPresetOff));
    CHECK_EQ(0u, ui::suggestedOsdMask(drills::kDrillCrouchCancel, ui::pages::kPresetOff));
    CHECK_EQ(0u, ui::suggestedOsdMask(drills::kDrillBreakTargets, ui::pages::kPresetOff));
    CHECK_EQ(0u, ui::suggestedOsdMask(drills::kDrillSnakeRecovery, ui::pages::kPresetOff));

    // Dedicated Scenarios enable only non-redundant relevant OSDs (Panel B already reports SDI).
    CHECK_EQ(0u, ui::suggestedOsdMask(drills::kDrillNone, ui::pages::kPresetComboLab));
    CHECK_EQ(static_cast<u32>(ui::kSugLockoutTimers),
             ui::suggestedOsdMask(drills::kDrillNone, ui::pages::kPresetTechchase));
    CHECK_EQ(0u, ui::suggestedOsdMask(drills::kDrillNone, ui::pages::kPresetEdgeguard));
    CHECK_EQ(static_cast<u32>(ui::kSugFrameAdvantage | ui::kSugActOos),
             ui::suggestedOsdMask(drills::kDrillNone, ui::pages::kPresetShieldPressure));
    CHECK_EQ(static_cast<u32>(ui::kSugActOos),
             ui::suggestedOsdMask(drills::kDrillNone, ui::pages::kPresetShieldDrop));
    CHECK_EQ(static_cast<u32>(ui::kSugLockoutTimers),
             ui::suggestedOsdMask(drills::kDrillNone, ui::pages::kPresetLedgetech));
    CHECK_EQ(static_cast<u32>(ui::kSugActOoHitstun),
             ui::suggestedOsdMask(drills::kDrillNone, ui::pages::kPresetSlideOff));
    CHECK_EQ(static_cast<u32>(ui::kSugGrabBreakout),
             ui::suggestedOsdMask(drills::kDrillNone, ui::pages::kPresetGrabDefense));
    CHECK_EQ(0u, ui::suggestedOsdMask(drills::kDrillNone, ui::pages::kPresetMultiHitSdi));
    CHECK_EQ(static_cast<u32>(ui::kSugActOoHitstun),
             ui::suggestedOsdMask(drills::kDrillNone, ui::pages::kPresetCrouchCancel));

    // Active drill takes precedence over any stale scenario value.
    CHECK_EQ(0u, ui::suggestedOsdMask(drills::kDrillWavedash, ui::pages::kPresetShieldPressure));

    // Menu row description exists and Suggested OSDs is enabled by default without enabling Lab OSDs.
    const char* desc = extra::optionDesc(ui::pages::P_OSD_MENU, 7);
    REQUIRE(desc != NULL);
    CHECK(desc[0] != '\0');
    main::resetSettings();
    CHECK_EQ(1, static_cast<int>(main::settings().osd.suggestedOsds));
    CHECK_EQ(static_cast<int>(main::kOsdPresetAllOff), static_cast<int>(main::settings().osd.preset));
    CHECK_EQ(0, static_cast<int>(main::settings().osd.wavedash));
    CHECK_EQ(0, static_cast<int>(main::settings().osd.lCancel));
}
} // namespace osd_theme_unit

// ---- test_drill_osds.cpp ----
namespace drill_osds_unit {
using namespace tm;
using main::Settings;

namespace {
    const char kFileA[] = "settings-a.bin";
    const char kFileB[] = "settings-b.bin";

    u8* bootStorage() { tm::storage::noticeClear(); memset(tm::ui::menuScratch(), 0, tm::ui::kScratchBytes); return host::fix::bootStorage(); }


    Settings freshDefaults()
    {
        u8* block = host::fakes::block();
        memset(block, 0, iface::kSettingsBlockSize);
        memset(ui::menuScratch(), 0, ui::kScratchBytes);
        main::loadSettings(block);
        return main::settings();
    }
}

TEST(drill_osds, block_layout_settings_abi_and_area18_bounds)
{
    CHECK_EQ(6, static_cast<int>(iface::kVersion));
    CHECK_EQ(1024, static_cast<int>(iface::kSettingsBlockSize));
    CHECK_EQ(0, static_cast<int>(block::kSettings));
    CHECK_EQ(768, static_cast<int>(block::kSettingsEnd));
    CHECK_EQ(768, static_cast<int>(block::kStorageState));
    CHECK_EQ(784, static_cast<int>(block::kStorageStateEnd));
    CHECK_EQ(784, static_cast<int>(block::kStorageHandoff));
    CHECK_EQ(832, static_cast<int>(block::kStorageHandoffEnd));
    CHECK_EQ(832, static_cast<int>(block::kDrillSession));
    CHECK_EQ(960, static_cast<int>(block::kDrillSessionEnd));
    CHECK_EQ(960, static_cast<int>(block::kReplayBridge));
    CHECK_EQ(1024, static_cast<int>(block::kReplayBridgeEnd));
    CHECK_EQ(1024, static_cast<int>(storage::kSettingsFileCap));
    CHECK_EQ(2, static_cast<int>(main::kSettingsVersion));

    CHECK_EQ(17, static_cast<int>(main::kDrillOsdDrillCount));
    CHECK_EQ(10, static_cast<int>(main::kDrillOsdScenarioCount));
    CHECK_EQ(28, static_cast<int>(main::kDrillOsdSlotCount));
    CHECK_EQ(8u, static_cast<u32>(sizeof(main::DrillOsdSlot)));
    CHECK_EQ(224u, static_cast<u32>(sizeof(main::DrillOsdSettings)));
    CHECK_EQ(480u, static_cast<u32>(offsetof(Settings, drillOsds)));
    CHECK_EQ(704u, static_cast<u32>(offsetof(Settings, inputViewerOpts)));
    CHECK_EQ(712u, static_cast<u32>(offsetof(Settings, fighterKits)));
    CHECK_EQ(728u, static_cast<u32>(offsetof(Settings, replayControls)));
    CHECK_EQ(740u, static_cast<u32>(sizeof(Settings)));

    CHECK_EQ(18, static_cast<int>(storage::kAreaDrillOsds));
    CHECK_EQ(19, static_cast<int>(storage::kAreaInputViewer));
    CHECK_EQ(20, static_cast<int>(storage::kAreaFighterKits));
    CHECK_EQ(21, static_cast<int>(storage::kAreaReplayControls));
    CHECK_EQ(21, static_cast<int>(storage::kAreaLast));
    CHECK_EQ(0x3FFFFEu, storage::kAllAreas);

    u16 off = 0;
    u16 sz = 0;
    REQUIRE(storage::areaBounds(storage::kAreaDrillOsds, off, sz));
    CHECK_EQ(480u, static_cast<u32>(off));
    CHECK_EQ(224u, static_cast<u32>(sz));
}

TEST(drill_osds, slot_mapping_covers_drills_scenarios_and_lab)
{
    CHECK_EQ(-1, ui::drillOsdSlot(drills::kDrillNone, ui::pages::kPresetOff));
    CHECK_EQ(27, ui::drillOsdSlot(drills::kDrillFootstool, ui::pages::kPresetOff));
    CHECK_EQ(15, ui::drillOsdSlot(drills::kDrillItemTraining, ui::pages::kPresetOff));
    CHECK_EQ(14, ui::drillOsdSlot(drills::kDrillCharTraining, ui::pages::kPresetOff));
    CHECK_EQ(-1, ui::drillOsdSlot(21, ui::pages::kPresetOff));
    CHECK_EQ(ui::kSugTechTracker, ui::suggestedOsdMask(drills::kDrillCharTraining, ui::pages::kPresetOff));
    CHECK_EQ(0u, ui::suggestedOsdMask(drills::kDrillFootstool, ui::pages::kPresetOff));
    CHECK_EQ(26, ui::drillOsdSlot(0, 10));
    CHECK_EQ(-1, ui::drillOsdSlot(0, 11));
    CHECK_EQ(-1, ui::drillOsdSlot(255, 255));

    for (u8 d = 1; d <= main::kDrillOsdDrillCount; d++)
    {
        CHECK_EQ(static_cast<int>(d - 1), ui::drillOsdSlot(d, ui::pages::kPresetOff));
        // Active drill takes precedence over any scenario preset.
        CHECK_EQ(static_cast<int>(d - 1), ui::drillOsdSlot(d, ui::pages::kPresetShieldPressure));
    }
    for (u8 sc = 1; sc <= main::kDrillOsdScenarioCount; sc++)
    {
        CHECK_EQ(static_cast<int>(main::kDrillOsdDrillCount + sc - 1), ui::drillOsdSlot(drills::kDrillNone, sc));
    }
    CHECK_EQ(25, ui::drillOsdSlot(drills::kDrillNone, ui::pages::kPresetMultiHitSdi));
}

TEST(drill_osds, home_lab_mask_offsets_and_preset_matching)
{
    Settings s = freshDefaults();
    CHECK_EQ(0u, ui::homeLabOsdMask(s));

    // Verify every single bit 0..19 round-trips through Settings and matches osdBitForOffset.
    for (int bit = 0; bit < ui::kOsdToggleCount; bit++)
    {
        u32 m = 1u << bit;
        ui::writeHomeLabOsdMask(s, m);
        CHECK_EQ(m, ui::homeLabOsdMask(s));
        CHECK_EQ(bit, ui::osdBitForOffset(ui::osdToggleOffsets()[bit]));
    }
    // Spot-check bit 0 (wavedash), bit 4 (frameAdvantage), and bit 19 (cpu.options.techTrackerOsd).
    ui::writeHomeLabOsdMask(s, ui::kSugWavedash | ui::kSugFrameAdvantage | ui::kSugTechTracker);
    CHECK_EQ(1, static_cast<int>(s.osd.wavedash));
    CHECK_EQ(1, static_cast<int>(s.osd.frameAdvantage));
    CHECK_EQ(1, static_cast<int>(s.cpu.options.techTrackerOsd));
    CHECK_EQ(0, static_cast<int>(s.osd.lCancel));
    CHECK_EQ(0, static_cast<int>(s.osd.itemThrow));
    CHECK_EQ(0, ui::osdBitForOffset(static_cast<u16>(offsetof(Settings, osd.wavedash))));
    CHECK_EQ(4, ui::osdBitForOffset(static_cast<u16>(offsetof(Settings, osd.frameAdvantage))));
    CHECK_EQ(19, ui::osdBitForOffset(static_cast<u16>(offsetof(Settings, cpu.options.techTrackerOsd))));

    // Non-OSD offsets return -1.
    CHECK_EQ(-1, ui::osdBitForOffset(0));
    CHECK_EQ(-1, ui::osdBitForOffset(static_cast<u16>(offsetof(Settings, general.ledgeHud))));
    CHECK_EQ(-1, ui::osdBitForOffset(static_cast<u16>(offsetof(Settings, osd.advantageTolerance))));
    CHECK_EQ(-1, ui::osdBitForOffset(static_cast<u16>(offsetof(Settings, osd.suggestedOsds))));
    CHECK_EQ(-1, ui::osdBitForOffset(0xFFFFu));

    // Built-in presets validation (Custom 1..3 slots retired).
    bool valid = false;
    CHECK_EQ(0x0003Fu, ui::osdPresetMask(main::kOsdPresetEssentials, s.osdPresets, &valid));
    CHECK(valid);
    CHECK_EQ(0x83B47u, ui::osdPresetMask(main::kOsdPresetMovement, s.osdPresets, &valid));
    CHECK(valid);
    CHECK_EQ(0x2C498u, ui::osdPresetMask(main::kOsdPresetDefense, s.osdPresets, &valid));
    CHECK(valid);
    CHECK_EQ(0x00000u, ui::osdPresetMask(main::kOsdPresetAllOff, s.osdPresets, &valid));
    CHECK(valid);
    CHECK_EQ(0u, ui::osdPresetMask(main::kOsdPresetCustom, s.osdPresets, &valid));
    CHECK(!valid);
    CHECK_EQ(0u, ui::osdPresetMask(99, s.osdPresets, &valid));
    CHECK(!valid);

    // Preset matching precedence: All Off / Essentials / Movement / Defense, else Custom.
    CHECK_EQ(static_cast<int>(main::kOsdPresetAllOff), static_cast<int>(ui::matchOsdPresetForMask(0x00000u, s.osdPresets)));
    CHECK_EQ(static_cast<int>(main::kOsdPresetEssentials), static_cast<int>(ui::matchOsdPresetForMask(0x0003Fu, s.osdPresets)));
    CHECK_EQ(static_cast<int>(main::kOsdPresetMovement), static_cast<int>(ui::matchOsdPresetForMask(0x83B47u, s.osdPresets)));
    CHECK_EQ(static_cast<int>(main::kOsdPresetDefense), static_cast<int>(ui::matchOsdPresetForMask(0x2C498u, s.osdPresets)));
    CHECK_EQ(static_cast<int>(main::kOsdPresetCustom),
             static_cast<int>(ui::matchOsdPresetForMask(ui::kSugItemThrow, s.osdPresets)));
}

TEST(drill_osds, effective_mask_display_states_and_toggling)
{
    Settings s = freshDefaults();
    // Home Lab has L-Cancel (bit 1) On; Shield Drop scenario suggests Act OoS (bit 3).
    s.osd.lCancel = 1;
    CHECK_EQ(ui::kSugLCancel, ui::effectiveOsdMask(s, drills::kDrillNone, ui::pages::kPresetOff));
    CHECK_EQ(ui::kOsdDispOn, ui::osdDisplayState(s, drills::kDrillNone, ui::pages::kPresetOff, 1));
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, drills::kDrillNone, ui::pages::kPresetOff, 3));
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, drills::kDrillNone, ui::pages::kPresetOff, -1));
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, drills::kDrillNone, ui::pages::kPresetOff, 20));

    // In Shield Drop scenario: Act OoS (bit 3) is Auto, L-Cancel (bit 1) is On (from Home Lab), Fastfall (bit 12) is Off.
    const u8 noDr = drills::kDrillNone;
    const u8 sd = ui::pages::kPresetShieldDrop;
    const int sdSlot = ui::drillOsdSlot(noDr, sd);
    REQUIRE(sdSlot == 21); // 17 + 5 - 1
    CHECK_EQ(ui::kSugActOos | ui::kSugLCancel, ui::effectiveOsdMask(s, noDr, sd));
    CHECK_EQ(ui::kOsdDispAuto, ui::osdDisplayState(s, noDr, sd, 3));
    CHECK_EQ(ui::kOsdDispOn, ui::osdDisplayState(s, noDr, sd, 1));
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, noDr, sd, 12));

    // 1. Toggle suggested Act OoS (Auto -> Off): sets mutedMask bit 3, leaves Home Lab untouched.
    ui::toggleOsdBit(s, noDr, sd, 3);
    CHECK_EQ(ui::kSugLCancel, ui::effectiveOsdMask(s, noDr, sd));
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, noDr, sd, 3));
    CHECK_EQ(0u, s.drillOsds.slots[sdSlot].addedMask);
    CHECK_EQ(ui::kSugActOos, s.drillOsds.slots[sdSlot].mutedMask);
    CHECK_EQ(0, static_cast<int>(s.osd.actOos));

    // Toggle Act OoS again (Off -> Auto): clears mutedMask cleanly back to zero delta.
    ui::toggleOsdBit(s, noDr, sd, 3);
    CHECK_EQ(ui::kOsdDispAuto, ui::osdDisplayState(s, noDr, sd, 3));
    CHECK_EQ(0u, s.drillOsds.slots[sdSlot].addedMask);
    CHECK_EQ(0u, s.drillOsds.slots[sdSlot].mutedMask);

    // 2. Toggle Home Lab L-Cancel off inside Shield Drop: mutes in scenario, keeps Home Lab On!
    ui::toggleOsdBit(s, noDr, sd, 1);
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, noDr, sd, 1));
    CHECK_EQ(ui::kSugActOos, ui::effectiveOsdMask(s, noDr, sd));
    CHECK_EQ(1, static_cast<int>(s.osd.lCancel));
    CHECK_EQ(ui::kOsdDispOn, ui::osdDisplayState(s, noDr, ui::pages::kPresetOff, 1));

    // 3. Toggle Fastfall (bit 12) on inside Shield Drop: sets addedMask, keeps Home Lab Off!
    ui::toggleOsdBit(s, noDr, sd, 12);
    CHECK_EQ(ui::kOsdDispOn, ui::osdDisplayState(s, noDr, sd, 12));
    CHECK_EQ(ui::kSugActOos | ui::kSugFastfall, ui::effectiveOsdMask(s, noDr, sd));
    CHECK_EQ(0, static_cast<int>(s.osd.fastfall));
    CHECK_EQ(ui::kSugFastfall, s.drillOsds.slots[sdSlot].addedMask);
    CHECK_EQ(ui::kSugLCancel, s.drillOsds.slots[sdSlot].mutedMask);
    CHECK_EQ(0u, s.drillOsds.slots[sdSlot].addedMask & s.drillOsds.slots[sdSlot].mutedMask);

    // 4. Turning suggestedOsds globally Off hides Auto suggested bits while preserving per-mode additions & mutes.
    s.osd.suggestedOsds = 0;
    CHECK_EQ(ui::kSugFastfall, ui::effectiveOsdMask(s, noDr, sd));
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, noDr, sd, 3));
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, noDr, sd, 1));
    CHECK_EQ(ui::kOsdDispOn, ui::osdDisplayState(s, noDr, sd, 12));
    s.osd.suggestedOsds = 1;

    // 5. Re-enabling a muted OSD in General Lab clears its muted bit across all modes!
    // First mute Act OoS in Shield Drop and Shield Advantage in Shield Pressure.
    ui::toggleOsdBit(s, noDr, sd, 3);
    const u8 sp = ui::pages::kPresetShieldPressure;
    ui::toggleOsdBit(s, noDr, sp, 4); // mute Shield Advantage in Shield Pressure
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, noDr, sd, 3));
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, noDr, sp, 4));

    // In General Lab, turn Act OoS (bit 3) ON -> sets preset Custom and unmutes Act OoS everywhere,
    // without disturbing Shield Pressure's mute on Shield Advantage (bit 4).
    s.osd.preset = main::kOsdPresetEssentials;
    ui::toggleOsdBit(s, noDr, ui::pages::kPresetOff, 3);
    CHECK_EQ(1, static_cast<int>(s.osd.actOos));
    CHECK_EQ(static_cast<int>(main::kOsdPresetCustom), static_cast<int>(s.osd.preset));
    CHECK_EQ(ui::kOsdDispOn, ui::osdDisplayState(s, noDr, sd, 3));
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, noDr, sp, 4));

    // Turning a bit OFF in General Lab must NOT unmute suggested bits muted inside modes,
    // while clearing dangling mutes on modes that do not suggest that bit.
    const u8 ge = ui::pages::kPresetGrabDefense; // does NOT suggest Act OoS (bit 3)
    ui::toggleOsdBit(s, noDr, sd, 3); // mute Act OoS in Shield Drop (suggested!)
    ui::toggleOsdBit(s, noDr, ge, 3); // mute Act OoS in Grab Escape (not suggested)
    int geSlot = ui::drillOsdSlot(noDr, ge);
    CHECK((s.drillOsds.slots[geSlot].mutedMask & ui::kSugActOos) != 0u);
    ui::toggleOsdBit(s, noDr, ui::pages::kPresetOff, 3); // turn Act OoS OFF in Lab
    CHECK_EQ(0, static_cast<int>(s.osd.actOos));
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, noDr, sd, 3));
    CHECK_EQ(0u, s.drillOsds.slots[geSlot].mutedMask & ui::kSugActOos);
}

TEST(drill_osds, apply_scope_mask_and_reset_helpers)
{
    Settings s = freshDefaults();
    // Home Lab has Essentials (0x0003Fu).
    ui::applyOsdMaskToScope(s, drills::kDrillNone, ui::pages::kPresetOff, 0x0003Fu);
    CHECK_EQ(0x0003Fu, ui::homeLabOsdMask(s));

    // Apply Movement (0x83B47u) inside Shield Pressure scenario (suggests Frame Adv | Act OoS = 0x18).
    const u8 sp = ui::pages::kPresetShieldPressure;
    const int spSlot = ui::drillOsdSlot(drills::kDrillNone, sp);
    REQUIRE(spSlot == 20); // 17 + 4 - 1
    ui::applyOsdMaskToScope(s, drills::kDrillNone, sp, 0x83B47u);
    CHECK_EQ(0x83B47u, ui::effectiveOsdMask(s, drills::kDrillNone, sp));
    // Home Lab is untouched (still Essentials).
    CHECK_EQ(0x0003Fu, ui::homeLabOsdMask(s));
    // Added and muted masks are disjoint and minimal.
    CHECK_EQ(0u, s.drillOsds.slots[spSlot].addedMask & s.drillOsds.slots[spSlot].mutedMask);
    CHECK_EQ(0x83B47u & ~0x0003Fu, s.drillOsds.slots[spSlot].addedMask);
    CHECK_EQ(0x0003Fu & ~0x83B47u, s.drillOsds.slots[spSlot].mutedMask);

    // Applying Defense (0x2C498u) in General Lab writes Home Lab and clears those bits from Shield Pressure's mutedMask.
    ui::applyOsdMaskToScope(s, drills::kDrillNone, ui::pages::kPresetOff, 0x2C498u);
    CHECK_EQ(0x2C498u, ui::homeLabOsdMask(s));
    CHECK_EQ(0u, s.drillOsds.slots[spSlot].mutedMask & 0x2C498u);

    // Apply All Off inside Ledgedash drill, then reset ONLY Ledgedash slot.
    ui::applyOsdMaskToScope(s, drills::kDrillLedgedash, ui::pages::kPresetOff, 0u);
    CHECK_EQ(0u, ui::effectiveOsdMask(s, drills::kDrillLedgedash, ui::pages::kPresetOff));
    ui::resetDrillOsdSlot(s, drills::kDrillNone, ui::pages::kPresetOff); // no-op in Lab
    CHECK_EQ(0u, ui::effectiveOsdMask(s, drills::kDrillLedgedash, ui::pages::kPresetOff));
    ui::resetDrillOsdSlot(s, drills::kDrillLedgedash, ui::pages::kPresetOff);
    CHECK_EQ(0x2C498u, ui::effectiveOsdMask(s, drills::kDrillLedgedash, ui::pages::kPresetOff));
    // Shield Pressure slot still has its own delta until resetAllDrillOsds.
    CHECK(s.drillOsds.slots[spSlot].addedMask != 0u);
    ui::resetAllDrillOsds(s);
    for (int i = 0; i < main::kDrillOsdSlotCount; i++)
    {
        CHECK_EQ(0u, s.drillOsds.slots[i].addedMask);
        CHECK_EQ(0u, s.drillOsds.slots[i].mutedMask);
    }
}

TEST(drill_osds, active_effective_mask_and_individual_osd_summary)
{
    bootStorage();
    Settings& s = main::settings();
    char buf[32];

    // General Lab default: All Off.
    CHECK_EQ(0u, ui::activeEffectiveOsdMask(s, true));
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_OSD_INDIVIDUAL, buf, sizeof(buf)), "All Off") == 0);

    // Enter Shield Pressure scenario (suggests Frame Adv + Act OoS = 2 Active).
    ui::pages::scenarioMenuState()->preset = ui::pages::kPresetShieldPressure;
    CHECK_EQ(ui::kSugFrameAdvantage | ui::kSugActOos, ui::activeEffectiveOsdMask(s, true));
    // When extra module is not loaded, falls back strictly to Home Lab mask.
    CHECK_EQ(0u, ui::activeEffectiveOsdMask(s, false));
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_OSD_INDIVIDUAL, buf, sizeof(buf)), "2 Active") == 0);

    // Mute Shield Advantage inside Shield Pressure -> 1 Active.
    ui::toggleOsdBit(s, drills::kDrillNone, ui::pages::kPresetShieldPressure, 4);
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_OSD_INDIVIDUAL, buf, sizeof(buf)), "1 Active") == 0);

    // Add Powershield + P+ Tech OSD inside Shield Pressure -> 3 Active.
    ui::toggleOsdBit(s, drills::kDrillNone, ui::pages::kPresetShieldPressure, 7);
    ui::toggleOsdBit(s, drills::kDrillNone, ui::pages::kPresetShieldPressure, 19);
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_OSD_INDIVIDUAL, buf, sizeof(buf)), "3 Active") == 0);

    // Switch to Wavedash drill (takes precedence over scenario; dedicated timing bar suppresses auto-OSDs): All Off.
    ui::pages::practiceMenuState()->activeDrill = drills::kDrillWavedash;
    CHECK_EQ(0u, ui::activeEffectiveOsdMask(s, true));
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_OSD_INDIVIDUAL, buf, sizeof(buf)), "All Off") == 0);

    // Manually add Wavedash OSD in Wavedash drill -> 1 Active!
    ui::toggleOsdBit(s, drills::kDrillWavedash, ui::pages::kPresetShieldPressure, 0);
    CHECK_EQ(ui::kSugWavedash, ui::activeEffectiveOsdMask(s, true));
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_OSD_INDIVIDUAL, buf, sizeof(buf)), "1 Active") == 0);

    // Return to General Lab -> Home Lab still All Off.
    ui::pages::practiceMenuState()->activeDrill = drills::kDrillNone;
    ui::pages::scenarioMenuState()->preset = ui::pages::kPresetOff;
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_OSD_INDIVIDUAL, buf, sizeof(buf)), "All Off") == 0);

    storage::detach();
}

TEST(drill_osds, storage_round_trip_sanitization_and_partial_reset)
{
    host::card::reset();
    bootStorage();

    // Populate drill and scenario deltas and persist to SD.
    main::settings().osd.lCancel = 1;
    ui::toggleOsdBit(main::settings(), drills::kDrillWavedash, ui::pages::kPresetOff, 1);  // mute Home L-Cancel in drill
    ui::toggleOsdBit(main::settings(), drills::kDrillWavedash, ui::pages::kPresetOff, 14); // add SDI in drill
    ui::applyOsdMaskToScope(main::settings(), drills::kDrillNone, ui::pages::kPresetGrabDefense,
                            ui::kSugGrabBreakout | ui::kSugTechTracker);
    closeAndFlush();
    REQUIRE(host::card::has(kFileA));
    storage::detach();

    // Cold reboot reloads Area 18 cleanly without notice.
    bootStorage();
    CHECK(!storage::noticeActive());
    CHECK_LOG("21 areas, 0 with new fields, 0 at defaults, 0 unknown");
    CHECK_EQ(1, static_cast<int>(main::settings().osd.lCancel));
    CHECK_EQ(ui::kSugSdi,
             ui::effectiveOsdMask(main::settings(), drills::kDrillWavedash, ui::pages::kPresetOff));
    CHECK_EQ(ui::kSugGrabBreakout | ui::kSugTechTracker,
             ui::effectiveOsdMask(main::settings(), drills::kDrillNone, ui::pages::kPresetGrabDefense));

    // Corrupt bits >= 22 and overlapping added/muted bits are sanitized cleanly.
    main::settings().drillOsds.slots[5].addedMask = 0xFFC0000Fu;
    main::settings().drillOsds.slots[5].mutedMask = 0xFFC00003u;
    main::sanitizeSettings(main::settings());
    CHECK_EQ(0x0000Cu, main::settings().drillOsds.slots[5].addedMask);
    CHECK_EQ(0x00003u, main::settings().drillOsds.slots[5].mutedMask);

    // Partial reset of kAreaDrillOsds clears all 28 drill slots while keeping Home Lab L-Cancel intact.
    CHECK(main::resetSettingsArea(storage::kAreaDrillOsds));
    CHECK_EQ(1, static_cast<int>(main::settings().osd.lCancel));
    for (int i = 0; i < main::kDrillOsdSlotCount; i++)
    {
        CHECK_EQ(0u, main::settings().drillOsds.slots[i].addedMask);
        CHECK_EQ(0u, main::settings().drillOsds.slots[i].mutedMask);
    }

    // Wrong generation on Area 18 triggers older-version notice (not treated as silent upgrade).
    storage::detach();
    u8* raw = host::card::data(kFileA);
    storage::SettingsHead* hd = reinterpret_cast<storage::SettingsHead*>(raw + sizeof(storage::FileHeader));
    storage::AreaEntry* tbl =
        reinterpret_cast<storage::AreaEntry*>(raw + sizeof(storage::FileHeader) + sizeof(storage::SettingsHead));
    bool bumped = false;
    for (u16 i = 0; i < hd->areaCount; i++)
    {
        if (tbl[i].id == storage::kAreaDrillOsds)
        {
            tbl[i].generation = 2;
            bumped = true;
            break;
        }
    }
    REQUIRE(bumped);
    storage::FileHeader* fh = reinterpret_cast<storage::FileHeader*>(raw);
    fh->checksum = storage::checksum(raw + storage::kChecksumFrom, fh->size - storage::kChecksumFrom);

    bootStorage();
    CHECK(storage::noticeActive());
    CHECK_LOG("20 areas, 0 with new fields, 1 at defaults, 0 unknown");
    for (int i = 0; i < main::kDrillOsdSlotCount; i++)
    {
        CHECK_EQ(0u, main::settings().drillOsds.slots[i].addedMask);
        CHECK_EQ(0u, main::settings().drillOsds.slots[i].mutedMask);
    }
    storage::detach();
}

TEST(drill_osds, misses_only_filter_classifies_clean_successes_and_persists_bit1)
{
    game::Technique t;
    memset(&t, 0, sizeof(t));

    // Clean frame-1 / hit / direct successes are suppressed by Misses Only.
    t.kind = game::kTechWavedash; t.frame = 1;
    CHECK(game::techniqueIsCleanSuccess(t));
    t.frame = 3;
    CHECK(!game::techniqueIsCleanSuccess(t));

    t.kind = game::kTechLCancel; t.flag = game::kLCancelHit;
    CHECK(game::techniqueIsCleanSuccess(t));
    t.flag = game::kLCancelMissed;
    CHECK(!game::techniqueIsCleanSuccess(t));

    t.kind = game::kTechPowershield; t.flag = game::kPowershieldDone;
    CHECK(game::techniqueIsCleanSuccess(t));
    t.flag = game::kPowershieldEarly;
    CHECK(!game::techniqueIsCleanSuccess(t));

    t.kind = game::kTechDashback; t.flag = game::kDashbackDirect;
    CHECK(game::techniqueIsCleanSuccess(t));
    t.flag = game::kDashbackFailed;
    CHECK(!game::techniqueIsCleanSuccess(t));

    t.kind = game::kTechGalint; t.flag = 0; t.frame = 8;
    CHECK(game::techniqueIsCleanSuccess(t));
    t.frame = 0;
    CHECK(!game::techniqueIsCleanSuccess(t));

    // SDI with >= 1 shift is a clean success; 0 shifts stays shown under Misses Only.
    t.kind = game::kTechSdi; t.frame = 1; t.a = 0; t.b = 3;
    CHECK(!game::techniqueIsCleanSuccess(t));
    t.a = 1;
    CHECK(game::techniqueIsCleanSuccess(t));
    t.kind = game::kTechCombo; t.frame = 1; t.flag = 1;
    CHECK(!game::techniqueIsCleanSuccess(t));
    t.kind = game::kTechTechLockout; t.frame = 1;
    CHECK(!game::techniqueIsCleanSuccess(t));

    // Default osdPresets.flags has all flags (Show CPU, Misses Only, Fade Over Fighters, Onboard count) cleared.
    Settings s = freshDefaults();
    CHECK_EQ(0u, static_cast<unsigned>(s.osdPresets.flags));
    CHECK_EQ(static_cast<unsigned>(main::kOsdFlagShowCpu | main::kOsdFlagMissesOnly
                                   | main::kOsdFlagFadeOverFighters | main::kOsdFlagOnboardMask
                                   | main::kOsdFlagRolling | main::kOsdFlagWdNoShGrace),
             static_cast<unsigned>(main::kOsdFlagsAll));
}

TEST(osd_theme, sd_custom_theme_ini_parser_and_palette_override)
{
    ui::resetCustomMenuPalette();
    // Fallback SD Custom preset is distinct from Teal/Navy/Violet/Crimson.
    const ui::MenuPalette fallback = ui::menuPalette(main::kMenuAccentCustom);
    CHECK(fallback.accentTop != ui::menuPalette(main::kMenuAccentTeal).accentTop);
    CHECK(fallback.accentTop != ui::menuPalette(main::kMenuAccentCrimson).accentTop);

    // Minimal .ini with accent= auto-derives bottom, sheen, and edge shades.
    static const char kMinimal[] =
        "; P+TMM Custom Theme\r\n"
        "[theme]\r\n"
        "name = Cyber Mint\r\n"
        "accent = #30E0A0 ; neon mint\r\n"
        "divider = 0x406050FF # inline comment\r\n"
        "bogus_key = #123456\r\n"
        "header_top = not_a_color\r\n";
    extra::ThemeIniResult r;
    REQUIRE(extra::themeIniParse(kMinimal, static_cast<u32>(strlen(kMinimal)), r));
    CHECK(strcmp(r.name, "Cyber Mint") == 0);
    CHECK_EQ(2u, r.keysApplied);
    CHECK_EQ(0x30E0A0FFu, r.palette.accentTop);
    CHECK(r.palette.accentBot != ui::menuPalette(main::kMenuAccentTeal).accentBot);
    CHECK(r.palette.accentSheen != ui::menuPalette(main::kMenuAccentTeal).accentSheen);
    CHECK_EQ(0x406050FFu, r.palette.divider);
    // Unspecified chrome inherits P+ Teal safely.
    CHECK_EQ(ui::menuPalette(main::kMenuAccentTeal).headerTop, r.palette.headerTop);

    // name= alone does not count as a valid color key.
    static const char kNameOnly[] = "name = EmptyTheme\n";
    extra::ThemeIniResult nameOnly;
    CHECK(!extra::themeIniParse(kNameOnly, static_cast<u32>(strlen(kNameOnly)), nameOnly));
    CHECK_EQ(0u, nameOnly.keysApplied);

    // themeIniDeriveColor clamps out-of-range alpha overrides instead of masking with & 0xFF.
    CHECK_EQ(0xFFu, extra::themeIniDeriveColor(0x80808040u, 256, 0, 300) & 0xFFu);
    CHECK_EQ(0xFFu, extra::themeIniDeriveColor(0x80808040u, 256, 0, 256) & 0xFFu);
    CHECK_EQ(0x00u, extra::themeIniDeriveColor(0x80808040u, 256, 0, 0) & 0xFFu);
    CHECK_EQ(0x40u, extra::themeIniDeriveColor(0x80808040u, 256, 0, -1) & 0xFFu);

    // Live palette override applies only to kMenuAccentCustom and resets cleanly.
    ui::setCustomMenuPalette(r.palette);
    CHECK_EQ(0x30E0A0FFu, ui::menuPalette(main::kMenuAccentCustom).accentTop);
    CHECK_EQ(ui::style::kLabTealTop, ui::menuPalette(main::kMenuAccentTeal).accentTop);
    ui::resetCustomMenuPalette();
    CHECK_EQ(fallback.accentTop, ui::menuPalette(main::kMenuAccentCustom).accentTop);

    // Empty or garbage input returns false cleanly.
    extra::ThemeIniResult bad;
    CHECK(!extra::themeIniParse("", 0u, bad));
    static const char kGarbage[] = "# comment only\nno_equals_here\naccent = #ZZZZZZ\n";
    CHECK(!extra::themeIniParse(kGarbage, static_cast<u32>(strlen(kGarbage)), bad));

    // UTF-8 BOM stripping, non-ASCII/control name sanitization, and minimum alpha floors.
    static const char kBomHostile[] =
        "\xEF\xBB\xBF"
        "name = \x01\x7F\xC3\xA9" "Clean\x07Name  \n"
        "accent = #10203000\n"
        "header_top = #11223300\n"
        "base_top = #00000000\n"
        "desc_text = #FFFFFF00\n"
        "divider = #44556600\n";
    extra::ThemeIniResult safe;
    REQUIRE(extra::themeIniParse(kBomHostile, static_cast<u32>(strlen(kBomHostile)), safe));
    CHECK(strcmp(safe.name, "CleanName") == 0);
    CHECK((safe.palette.accentTop & 0xFFu) >= 0xE0u);
    CHECK((safe.palette.accentBot & 0xFFu) >= 0xE0u);
    CHECK((safe.palette.headerTop & 0xFFu) >= 0xC8u);
    CHECK((safe.palette.baseTop & 0xFFu) >= 0xC8u);
    CHECK((safe.palette.descText & 0xFFu) >= 0xD0u);
    CHECK((safe.palette.divider & 0xFFu) >= 0x80u);

    // Control-only name falls back to "SD Custom".
    static const char kBadName[] = "name = \x01\x02\x80\xFF\naccent = #30C0F0\n";
    extra::ThemeIniResult fallbackName;
    REQUIRE(extra::themeIniParse(kBadName, static_cast<u32>(strlen(kBadName)), fallbackName));
    CHECK(strcmp(fallbackName.name, "SD Custom") == 0);

    // Float & DJC suggested OSDs mute Act OoAirborne so DJC timing is graded solely by the drill HUD.
    CHECK_EQ(ui::kSugActOoLag, ui::suggestedOsdMaskForDrill(drills::kDrillFloatDjc));
}

TEST(theme_ini, loads_fallback_and_recovers_after_kbusy_detach_timeout)
{
    // Fallback path /Project+/tm/theme.ini works when themes/custom.ini is absent.
    host::card::reset();
    static const char kFallbackTheme[] = "name = Emerald\naccent = #18D878\nheader_top = #103824F2\n";
    host::card::put("theme.ini", kFallbackTheme, static_cast<u32>(strlen(kFallbackTheme)));
    extra::themeIniAttach();
    for (int i = 0; i < 8; i++)
    {
        extra::themeIniStep();
    }
    CHECK_EQ(0x18D878FFu, ui::menuPalette(main::kMenuAccentCustom).accentTop);
    CHECK_EQ(0x103824F2u, ui::menuPalette(main::kMenuAccentCustom).headerTop);
    extra::themeIniDetach();

    // Invalid themes/custom.ini falls back cleanly to theme.ini.
    host::card::reset();
    static const char kBrokenPrimary[] = "# no valid color keys here\nname = Broken\n";
    host::card::put("themes/custom.ini", kBrokenPrimary, static_cast<u32>(strlen(kBrokenPrimary)));
    host::card::put("theme.ini", kFallbackTheme, static_cast<u32>(strlen(kFallbackTheme)));
    extra::themeIniAttach();
    for (int i = 0; i < 16; i++)
    {
        extra::themeIniStep();
    }
    CHECK_EQ(0x18D878FFu, ui::menuPalette(main::kMenuAccentCustom).accentTop);
    extra::themeIniDetach();

    // Primary path themes/custom.ini takes priority and recovers cleanly after a kBusy detach timeout.
    host::card::reset();
    static const char kTheme[] = "name = Neon\naccent = #22CCEE\n";
    host::card::put("themes/custom.ini", kTheme, static_cast<u32>(strlen(kTheme)));
    // Delay > 250 poll steps so themeIniDetach()'s 250ms wait times out with kBusy.
    host::card::setDelay(300);

    extra::themeIniAttach();
    extra::themeIniStep();
    // Detach times out while the async read is still in flight.
    extra::themeIniDetach();

    // Next match attaches while s_job is still draining; once it drains, it starts a fresh read and loads cleanly.
    extra::themeIniAttach();
    for (int i = 0; i < 700; i++)
    {
        extra::themeIniStep();
    }
    CHECK_EQ(0x22CCEEFFu, ui::menuPalette(main::kMenuAccentCustom).accentTop);

    extra::themeIniDetach();
    host::card::reset();
}

TEST(osd_custom_slots, save_recall_step_and_legacy_migration)
{
    host::card::reset();
    bootStorage();
    const ui::MenuDef& menu = ui::labMenu();
    const ui::Page& osdPage = ui::pages::kOsdMenu;
    ui::MenuState st;
    ui::menuReset(menu, st);
    const u8 osdPath[] = {ui::pages::P_OSD_MENU};
    REQUIRE(ui::menuJump(menu, st, osdPath, 1));

    // Built-in presets (Off..Defense) hide Save to Custom (row 1).
    CHECK_EQ(static_cast<int>(main::kOsdPresetOff), static_cast<int>(main::settings().osd.preset));
    CHECK(!osdPage.options[1].enabled());

    // Configure a custom 2-OSD set (Wavedash + SDI) via homeLabOsdMask.
    const u32 maskA = ui::kSugWavedash | ui::kSugSdi;
    ui::writeHomeLabOsdMask(main::settings(), maskA);
    main::settings().osd.preset = ui::matchOsdPresetForMask(maskA, main::settings().osdPresets);
    CHECK_EQ(static_cast<int>(main::kOsdPresetCustom), static_cast<int>(main::settings().osd.preset));
    CHECK(osdPage.options[1].enabled());
    CHECK_STR("Custom 1 (Empty)", static_cast<const char*>(osdPage.options[1].data));

    // Stepping Left/Right on Save to Custom moves across Custom 1..3 without wrap-around.
    const ui::MenuInput inLeft = {0, 0, 1, 0, false, false, false, false};
    const ui::MenuInput inRight = {0, 0, 0, 1, false, false, false, false};
    const ui::MenuInput inA = {0, 0, 0, 0, true, false, false, false};
    st.cursor[ui::pages::P_OSD_MENU] = 1;
    bool atMin = false, atMax = false;
    ui::pages::osdSaveCustomEdges(atMin, atMax);
    CHECK(atMin && !atMax);
    CHECK(ui::menuStep(menu, st, inLeft));   // consumed with wall-tap at Custom 1
    CHECK_STR("Custom 1 (Empty)", static_cast<const char*>(osdPage.options[1].data));
    CHECK(ui::menuStep(menu, st, inRight));  // -> Custom 2
    CHECK_STR("Custom 2 (Empty)", static_cast<const char*>(osdPage.options[1].data));
    ui::pages::osdSaveCustomEdges(atMin, atMax);
    CHECK(!atMin && !atMax);
    CHECK(ui::menuStep(menu, st, inRight));  // -> Custom 3
    CHECK_STR("Custom 3 (Empty)", static_cast<const char*>(osdPage.options[1].data));
    ui::pages::osdSaveCustomEdges(atMin, atMax);
    CHECK(!atMin && atMax);
    CHECK(ui::menuStep(menu, st, inRight));  // consumed with wall-tap at Custom 3
    CHECK_STR("Custom 3 (Empty)", static_cast<const char*>(osdPage.options[1].data));
    CHECK(ui::menuStep(menu, st, inLeft));   // -> Custom 2
    CHECK(ui::menuStep(menu, st, inLeft));   // -> Custom 1

    // Press A on Save to Custom saves active OSDs into Custom 1 and updates OSD Preset -> Custom 1.
    CHECK(ui::menuStep(menu, st, inA));
    CHECK_EQ(main::kOsdCustomSavedBit | maskA, main::settings().osdPresets.customMask[0]);
    CHECK_EQ(static_cast<int>(main::kOsdPresetCustom1), static_cast<int>(main::settings().osd.preset));
    CHECK_STR("Custom 1 (2)", static_cast<const char*>(osdPage.options[1].data));

    // Selecting an empty Custom 2 preset does NOT wipe active OSDs, and exposes Save to Custom -> Custom 2 (Empty).
    st.cursor[ui::pages::P_OSD_MENU] = 0;
    CHECK(ui::menuStep(menu, st, inRight));
    CHECK_EQ(static_cast<int>(main::kOsdPresetCustom2), static_cast<int>(main::settings().osd.preset));
    CHECK_EQ(maskA, ui::homeLabOsdMask(main::settings()));
    CHECK(osdPage.options[1].enabled());
    CHECK_STR("Custom 2 (Empty)", static_cast<const char*>(osdPage.options[1].data));

    // Stepping OSD Preset back to Off clears OSDs; stepping forward to Custom 1 restores maskA.
    main::settings().osd.preset = main::kOsdPresetOff;
    ui::pages::osdApplyPreset();
    CHECK_EQ(0u, ui::homeLabOsdMask(main::settings()));
    CHECK(!osdPage.options[1].enabled());

    main::settings().osd.preset = main::kOsdPresetCustom1;
    ui::pages::osdApplyPreset();
    CHECK_EQ(maskA, ui::homeLabOsdMask(main::settings()));
    CHECK(osdPage.options[1].enabled());

    // Saving a second distinct mask to Custom 2 and checking matchOsdPresetForMask precedence.
    const u32 maskB = ui::kSugLCancel | ui::kSugFastfall | ui::kSugTechTracker;
    ui::writeHomeLabOsdMask(main::settings(), maskB);
    main::settings().osd.preset = ui::matchOsdPresetForMask(maskB, main::settings().osdPresets);
    CHECK_EQ(static_cast<int>(main::kOsdPresetCustom), static_cast<int>(main::settings().osd.preset));
    CHECK(osdPage.options[1].enabled());
    CHECK_STR("Custom 2 (Empty)", static_cast<const char*>(osdPage.options[1].data)); // auto-targets first empty slot
    st.cursor[ui::pages::P_OSD_MENU] = 1;
    CHECK(ui::menuStep(menu, st, inA));
    CHECK_EQ(main::kOsdCustomSavedBit | maskB, main::settings().osdPresets.customMask[1]);
    CHECK_EQ(static_cast<int>(main::kOsdPresetCustom2), static_cast<int>(main::settings().osd.preset));
    CHECK_EQ(static_cast<int>(main::kOsdPresetCustom1),
             static_cast<int>(ui::matchOsdPresetForMask(maskA, main::settings().osdPresets)));
    CHECK_EQ(static_cast<int>(main::kOsdPresetCustom2),
             static_cast<int>(ui::matchOsdPresetForMask(maskB, main::settings().osdPresets)));

    // Legacy SD save compatibility: old preset == 4 (formerly Custom) with empty slot 0 remaps cleanly to Custom (7).
    main::resetSettings();
    main::Settings legacy = main::settings();
    ui::writeHomeLabOsdMask(legacy, maskA);
    legacy.osd.preset = 4; // legacy Custom value prior to Custom 1..3
    legacy.osdPresets.customMask[0] = 0;
    main::sanitizeSettings(legacy);
    CHECK_EQ(static_cast<int>(main::kOsdPresetCustom), static_cast<int>(legacy.osd.preset));

    storage::detach();
    host::card::reset();
}

TEST(drill_osds, rolling_mode_coalesces_galint_hang_and_shield_adv_actual)
{
    // Same ledgedash Hang -> GALINT coalesces in Rolling mode; next ledgedash Hang does not overwrite GALINT.
    CHECK(osd::rollingShouldCoalesce(osd::kIdGalint, 18, "Hang 2f", "Ledgedash\nGALINT +10f"));
    CHECK(!osd::rollingShouldCoalesce(osd::kIdGalint, 18, "GALINT +10f", "Ledgedash\nHang 4f"));
    CHECK(!osd::rollingShouldCoalesce(osd::kIdGalint, 120, "Hang 2f", "Ledgedash\nGALINT +10f"));

    // Shield Adv "Actual:" correction replaces prior prediction; new prediction pushes fresh Rolling card.
    CHECK(osd::rollingShouldCoalesce(osd::kIdFrameAdvantage, 24, "-3f", "Shield Adv.\nActual: -2f"));
    CHECK(!osd::rollingShouldCoalesce(osd::kIdFrameAdvantage, 24, "-3f", "Shield Adv.\n+1f"));
    CHECK(!osd::rollingShouldCoalesce(osd::kIdFrameAdvantage, 200, "-3f", "Shield Adv.\nActual: -2f"));

    // Existing Combo and <= 20f SDI coalescing preserved; other techs always roll.
    CHECK(osd::rollingShouldCoalesce(osd::kIdCombo, 100, "3 Hits", "Combo\n4 Hits"));
    CHECK(osd::rollingShouldCoalesce(osd::kIdSdi, 12, "1/2 Shifts", "SDI\n2/3 Shifts"));
    CHECK(!osd::rollingShouldCoalesce(osd::kIdSdi, 25, "1/2 Shifts", "SDI\n1/2 Shifts"));
    CHECK(!osd::rollingShouldCoalesce(osd::kIdLCancel, 5, "Missed", "L-Cancel\nFrame 3/7"));
}

TEST(osd_place, top_43_and_help_sidebar_4p_stack_never_clip_off_screen)
{
    // 4:3 TopLeft/TopRight cap horizontal slots to 4 (all inside [32..608]); 16:9 fits all 6.
    CHECK_EQ(4, osd::maxVisibleSlots(osd::kPositionTopLeft, 1.0f, 6));
    CHECK_EQ(4, osd::maxVisibleSlots(osd::kPositionTopRight, 1.0f, 6));
    CHECK_EQ(6, osd::maxVisibleSlots(osd::kPositionTopLeft, 0.75f, 6));
    CHECK_EQ(6, osd::maxVisibleSlots(osd::kPositionTopRight, 0.75f, 6));

    const float xs[2] = {1.0f, 0.75f};
    const float halfH = osd::kBoxHeight * 0.5f;
    for (int k = 0; k < 2; k++)
    {
        float halfW = osd::kBoxWidth * osd::widthScale(xs[k]) * 0.5f;
        int slots = osd::maxVisibleSlots(osd::kPositionTopLeft, xs[k], 6);
        for (int pos = osd::kPositionTopLeft; pos <= osd::kPositionTopRight; pos++)
        {
            // Help: ON sidebar pushes topY = 324; 4P stack must clamp strictly inside [24..456].
            for (int p = 0; p < 4; p++)
            {
                osd::StackPlace t = osd::stackPlace(pos, p, xs[k], 0.0f, 324.0f, 4);
                CHECK(t.y - halfH >= ui::layout::kSafeMarginY - 0.01f);
                CHECK(t.y + halfH <= 480.0f - ui::layout::kSafeMarginY + 0.01f);
                if (p > 0)
                {
                    osd::StackPlace prev = osd::stackPlace(pos, p - 1, xs[k], 0.0f, 324.0f, 4);
                    CHECK(t.y - prev.y >= osd::kBoxHeight);
                }
                for (int s = 0; s < slots; s++)
                {
                    float cx = t.x + s * t.dx;
                    CHECK(cx - halfW >= ui::layout::kSafeMarginX - 0.01f);
                    CHECK(cx + halfW <= 640.0f - ui::layout::kSafeMarginX + 0.01f);
                }
            }
        }
    }
}
} // namespace drill_osds_unit
