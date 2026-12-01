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
    static const u32 kExpectedRgb[main::kOsdBgColorCount] = {
        0x0F242Cu, // 0: P+ Teal
        0x141A24u, // 1: Dark Slate
        0x101E3Au, // 2: Brawl Navy
        0x1A1A1Eu, // 3: Charcoal
        0x080A0Eu, // 4: Black
        0x281018u, // 5: Crimson
        0x1D122Cu  // 6: Violet
    };
    static const u8 kExpectedAlpha[main::kOsdAlphaMax + 1] = {
        0, 26, 51, 77, 102, 128, 153, 179, 204, 230, 255
    };

    // Every preset RGB and darkened track tint.
    for (u8 c = 0; c < main::kOsdBgColorCount; c++)
    {
        u32 rgb = osd::bgRgb(c);
        CHECK_EQ(kExpectedRgb[c], rgb);
        u32 dark = osd::darkenedRgb(rgb);
        CHECK(((dark >> 16) & 0xFFu) < ((rgb >> 16) & 0xFFu));
        CHECK(((dark >> 8) & 0xFFu) < ((rgb >> 8) & 0xFFu));
        CHECK((dark & 0xFFu) < (rgb & 0xFFu));

        osd::ThemeColors tDef = osd::resolveTheme(c, main::kDefaultOsdAlpha);
        CHECK_EQ((rgb << 8) | 204u, tDef.bodyColor);
        CHECK_EQ(dark, (tDef.trackColor >> 8) & 0xFFFFFFu);
        CHECK((tDef.trackColor & 0xFFu) >= 204u);
        CHECK_EQ(0x00000050u, tDef.shadowColor);
    }

    // All 11 opacity steps (0%..100%) and always-on 1px drop-shadow whenever < 100%.
    u8 prevTrackA = 0;
    u32 prevShadow = 0xFFu;
    for (u8 step = 0; step <= main::kOsdAlphaMax; step++)
    {
        CHECK_EQ(static_cast<int>(kExpectedAlpha[step]), static_cast<int>(osd::bodyAlphaByte(step)));
        osd::ThemeColors t = osd::resolveTheme(main::kOsdBgTeal, step);
        if (step == 0)
        {
            CHECK_EQ(0u, t.bodyColor);
            CHECK_EQ(0u, t.trackColor);
            CHECK_EQ(0x000000D0u, t.shadowColor);
            prevShadow = t.shadowColor;
        }
        else
        {
            CHECK_EQ((0x0F242Cu << 8) | kExpectedAlpha[step], t.bodyColor);
            u8 trackA = static_cast<u8>(t.trackColor & 0xFFu);
            CHECK(trackA >= kExpectedAlpha[step]);
            CHECK(trackA >= prevTrackA);
            prevTrackA = trackA;
            if (step < main::kOsdAlphaMax)
            {
                CHECK_EQ(static_cast<u32>(0xD0u - step * 0x10u), t.shadowColor);
                CHECK(t.shadowColor < prevShadow);
                prevShadow = t.shadowColor;
            }
            else
            {
                CHECK_EQ(0u, t.shadowColor);
            }
        }
    }
    CHECK_EQ(255, static_cast<int>(osd::resolveTheme(main::kOsdBgTeal, 10).trackColor & 0xFFu));

    // Out-of-range byte clamping.
    CHECK_EQ(static_cast<int>(main::kOsdBgViolet), static_cast<int>(osd::clampBgColor(7)));
    CHECK_EQ(static_cast<int>(main::kOsdBgViolet), static_cast<int>(osd::clampBgColor(255)));
    CHECK_EQ(static_cast<int>(main::kOsdAlphaMax), static_cast<int>(osd::clampBgAlpha(11)));
    CHECK_EQ(static_cast<int>(main::kOsdAlphaMax), static_cast<int>(osd::clampBgAlpha(255)));
    osd::ThemeColors clamped = osd::resolveTheme(200, 200);
    osd::ThemeColors maxTheme = osd::resolveTheme(main::kOsdBgViolet, main::kOsdAlphaMax);
    CHECK_EQ(maxTheme.bodyColor, clamped.bodyColor);
    CHECK_EQ(maxTheme.trackColor, clamped.trackColor);
    CHECK_EQ(0u, clamped.shadowColor);
}

TEST(osd_theme, display_theme_menu_navigation_and_descriptions)
{
    bootStorage();
    const ui::MenuDef& menu = ui::labMenu();
    const ui::Page& displayPage = *menu.pages[ui::pages::P_DISPLAY];
    const ui::Page& themePage = *menu.pages[ui::pages::P_THEME];

    // Progressive-disclosure Display places Theme at raw row 9 (visible row 7 at default).
    const u8 themeRow = 9;
    CHECK_STR("Theme", displayPage.options[themeRow].name);
    CHECK_EQ(static_cast<int>(ui::kKindMenu), static_cast<int>(displayPage.options[themeRow].kind));
    CHECK_EQ(static_cast<int>(ui::pages::P_THEME), static_cast<int>(displayPage.options[themeRow].max));

    // Theme page has 6 choice rows with expected defaults (Theme v2 + Colorblind Mode).
    CHECK_STR("Theme", themePage.title);
    CHECK_EQ(6, static_cast<int>(themePage.count));
    CHECK_STR("OSD Background", themePage.options[0].name);
    CHECK_STR("OSD Opacity", themePage.options[1].name);
    CHECK_STR("Menu Accent", themePage.options[2].name);
    CHECK_STR("Info Background", themePage.options[3].name);
    CHECK_STR("Info Opacity", themePage.options[4].name);
    CHECK_STR("Colorblind Mode", themePage.options[5].name);
    CHECK_EQ(static_cast<int>(main::kDefaultOsdBgColor), static_cast<int>(main::settings().osd.bgColor));
    CHECK_EQ(static_cast<int>(main::kDefaultOsdAlpha), static_cast<int>(main::settings().osd.bgAlpha));
    CHECK_EQ(static_cast<int>(main::kMenuAccentTeal), static_cast<int>(main::settings().osd.menuAccent));
    CHECK_EQ(static_cast<int>(main::kInfoBgDefault), static_cast<int>(main::settings().osd.infoBgColor));
    CHECK_EQ(static_cast<int>(main::kInfoAlphaDefault), static_cast<int>(main::settings().osd.infoBgAlpha));
    CHECK_EQ(static_cast<int>(main::kColorblindOff), static_cast<int>(main::settings().osd.colorblindMode));

    // Descriptions exist for Display > Theme and all 5 Theme rows.
    const char* displayThemeDesc = extra::optionDesc(ui::pages::P_DISPLAY, themeRow);
    REQUIRE(displayThemeDesc != NULL && displayThemeDesc[0] != '\0');
    for (u8 r = 0; r < themePage.count; r++)
    {
        const char* desc = extra::optionDesc(ui::pages::P_THEME, r);
        REQUIRE(desc != NULL && desc[0] != '\0');
    }

    // Navigate from Display into Theme, change rows, and back out with B.
    ui::MenuState state;
    ui::menuReset(menu, state);
    state.category = 4; // Display
    state.railFocus = false;
    state.depth = 0;
    state.stack[0] = ui::pages::P_DISPLAY;
    state.cursor[ui::pages::P_DISPLAY] = themeRow;

    CHECK(ui::menuStep(menu, state, makeInput(0, 0, 0, 0, true, false)));
    CHECK_EQ(static_cast<int>(ui::pages::P_THEME), ui::currentPage(state));
    CHECK_EQ(1, static_cast<int>(state.depth));
    CHECK_EQ(0, static_cast<int>(state.cursor[ui::pages::P_THEME]));

    // Step Right once on OSD Background: Dark Slate (1) -> Brawl Navy (2).
    CHECK(ui::menuStep(menu, state, makeInput(0, 0, 0, 1, false, false)));
    CHECK_EQ(static_cast<int>(main::kOsdBgBrawlNavy), static_cast<int>(main::settings().osd.bgColor));

    // Move Down to OSD Opacity and step Left 8 times: 80% (8) -> 0% (0).
    CHECK(ui::menuStep(menu, state, makeInput(0, 1, 0, 0, false, false)));
    CHECK_EQ(1, static_cast<int>(state.cursor[ui::pages::P_THEME]));
    for (int i = 0; i < main::kDefaultOsdAlpha; i++)
    {
        CHECK(ui::menuStep(menu, state, makeInput(0, 0, 1, 0, false, false)));
    }
    CHECK_EQ(0, static_cast<int>(main::settings().osd.bgAlpha));

    // Move Down to Menu Accent -> Brawl Navy (1) -> Subspace Violet (2).
    CHECK(ui::menuStep(menu, state, makeInput(0, 1, 0, 0, false, false)));
    CHECK_EQ(2, static_cast<int>(state.cursor[ui::pages::P_THEME]));
    CHECK(ui::menuStep(menu, state, makeInput(0, 0, 0, 1, false, false)));
    CHECK(ui::menuStep(menu, state, makeInput(0, 0, 0, 1, false, false)));
    CHECK_EQ(static_cast<int>(main::kMenuAccentViolet), static_cast<int>(main::settings().osd.menuAccent));

    // Move Down to Info Background -> P+ Teal (1).
    CHECK(ui::menuStep(menu, state, makeInput(0, 1, 0, 0, false, false)));
    CHECK_EQ(3, static_cast<int>(state.cursor[ui::pages::P_THEME]));
    CHECK(ui::menuStep(menu, state, makeInput(0, 0, 0, 1, false, false)));
    CHECK_EQ(static_cast<int>(main::kInfoBgTeal), static_cast<int>(main::settings().osd.infoBgColor));

    // Move Down to Info Opacity -> 0% (1) -> 20% (2).
    CHECK(ui::menuStep(menu, state, makeInput(0, 1, 0, 0, false, false)));
    CHECK_EQ(4, static_cast<int>(state.cursor[ui::pages::P_THEME]));
    CHECK(ui::menuStep(menu, state, makeInput(0, 0, 0, 1, false, false)));
    CHECK(ui::menuStep(menu, state, makeInput(0, 0, 0, 1, false, false)));
    CHECK_EQ(static_cast<int>(main::kInfoAlpha20), static_cast<int>(main::settings().osd.infoBgAlpha));

    // B returns cleanly to Display.
    CHECK(ui::menuStep(menu, state, makeInput(0, 0, 0, 0, false, true)));
    CHECK_EQ(static_cast<int>(ui::pages::P_DISPLAY), ui::currentPage(state));
    CHECK_EQ(0, static_cast<int>(state.depth));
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

    // Info Display Theme: (0, 0) equals style::kHudPlateAlphaBg (0x0C121B6C) and stays 0x6C across backgrounds.
    ui::InfoThemeColors def = ui::resolveInfoTheme(main::kInfoBgDefault, main::kInfoAlphaDefault);
    CHECK_EQ(ui::style::kHudPlateAlphaBg, def.fillColor);
    CHECK_EQ(0u, def.shadowColor);
    ui::InfoThemeColors defBlk = ui::resolveInfoTheme(main::kInfoBgBlack, main::kInfoAlphaDefault);
    CHECK_EQ(0x080A0E6Cu, defBlk.fillColor);

    // 0% opacity disables fill rect and enables strong drop shadow; 20% enables medium shadow.
    ui::InfoThemeColors a0 = ui::resolveInfoTheme(main::kInfoBgTeal, main::kInfoAlpha0);
    CHECK_EQ(0u, a0.fillColor);
    CHECK_EQ(0x000000D0u, a0.shadowColor);

    ui::InfoThemeColors a20 = ui::resolveInfoTheme(main::kInfoBgTeal, main::kInfoAlpha20);
    CHECK_EQ(0x0F242C33u, a20.fillColor);
    CHECK_EQ(0x00000088u, a20.shadowColor);

    ui::InfoThemeColors a40 = ui::resolveInfoTheme(main::kInfoBgNavy, main::kInfoAlpha40);
    CHECK_EQ(0x101E3A66u, a40.fillColor);
    CHECK_EQ(0u, a40.shadowColor);

    ui::InfoThemeColors a100 = ui::resolveInfoTheme(main::kInfoBgCrimson, main::kInfoAlpha100);
    CHECK_EQ(0x281018FFu, a100.fillColor);
    CHECK_EQ(0u, a100.shadowColor);

    // Out-of-range bytes clamp cleanly.
    ui::InfoThemeColors clamped = ui::resolveInfoTheme(250, 250);
    CHECK_EQ(a100.fillColor, clamped.fillColor);
    CHECK_EQ(0u, clamped.shadowColor);
}

TEST(osd_theme, sd_migration_from_22_byte_pre3_osd_area_and_round_trip)
{
    CHECK_EQ(2, static_cast<int>(main::kSettingsVersion));
    CHECK_EQ(32u, sizeof(main::OsdSettings));
    CHECK_EQ(704u, sizeof(Settings));
    CHECK_EQ(110u, offsetof(Settings, osd.bgColor));
    CHECK_EQ(111u, offsetof(Settings, osd.bgAlpha));
    CHECK_EQ(112u, offsetof(Settings, osd.menuAccent));
    CHECK_EQ(113u, offsetof(Settings, osd.infoBgColor));
    CHECK_EQ(114u, offsetof(Settings, osd.infoBgAlpha));
    CHECK_EQ(115u, offsetof(Settings, osd.timingMeter));
    CHECK_EQ(116u, offsetof(Settings, osd.preset));
    CHECK_EQ(117u, offsetof(Settings, osd.techSparkle));
    CHECK_EQ(118u, offsetof(Settings, osd.colorblindMode));
    CHECK_EQ(119u, offsetof(Settings, osd.suggestedOsds));
    CHECK_EQ(22u, offsetof(main::OsdSettings, bgColor));
    CHECK_EQ(31u, offsetof(main::OsdSettings, suggestedOsds));

    // Boot clean and verify defaults.
    bootStorage();
    CHECK_EQ(4, static_cast<int>(main::settings().osd.maxMessages));
    CHECK_EQ(static_cast<int>(main::kDefaultOsdBgColor), static_cast<int>(main::settings().osd.bgColor));
    CHECK_EQ(static_cast<int>(main::kDefaultOsdAlpha), static_cast<int>(main::settings().osd.bgAlpha));
    CHECK_EQ(static_cast<int>(main::kMenuAccentTeal), static_cast<int>(main::settings().osd.menuAccent));
    CHECK_EQ(static_cast<int>(main::kInfoBgDefault), static_cast<int>(main::settings().osd.infoBgColor));
    CHECK_EQ(static_cast<int>(main::kInfoAlphaDefault), static_cast<int>(main::settings().osd.infoBgAlpha));
    CHECK_EQ(static_cast<int>(main::kTimingMeterOff), static_cast<int>(main::settings().osd.timingMeter));
    CHECK_EQ(static_cast<int>(main::kTechSparkleOff), static_cast<int>(main::settings().osd.techSparkle));
    CHECK_EQ(static_cast<int>(main::kColorblindOff), static_cast<int>(main::settings().osd.colorblindMode));
    CHECK_EQ(1, static_cast<int>(main::settings().osd.suggestedOsds));

    // Save custom Theme v2 + timing meter + tech sparkle + colorblind mode + suggestedOsds + pre-existing OSD settings and verify round-trip.
    main::settings().osd.wavedash = 1;
    main::settings().osd.maxMessages = 3;
    main::settings().osd.bgColor = main::kOsdBgCrimson;
    main::settings().osd.bgAlpha = 2;
    main::settings().osd.menuAccent = main::kMenuAccentCrimson;
    main::settings().osd.infoBgColor = main::kInfoBgViolet;
    main::settings().osd.infoBgAlpha = main::kInfoAlpha20;
    main::settings().osd.timingMeter = main::kTimingMeterAll;
    main::settings().osd.techSparkle = main::kTechSparkleBoth;
    main::settings().osd.colorblindMode = main::kColorblindDeuteran;
    main::settings().osd.suggestedOsds = 0;
    saveStorage();
    storage::detach();

    REQUIRE(host::card::has(kFileA));
    storage::AreaEntry* osdArea = findAreaEntry(kFileA, storage::kAreaOsd);
    REQUIRE(osdArea != NULL);
    CHECK_EQ(32u, osdArea->used);

    bootStorage();
    CHECK_LOG("18 areas, 0 with new fields, 0 at defaults, 0 unknown");
    CHECK_EQ(1, static_cast<int>(main::settings().osd.wavedash));
    CHECK_EQ(3, static_cast<int>(main::settings().osd.maxMessages));
    CHECK_EQ(static_cast<int>(main::kOsdBgCrimson), static_cast<int>(main::settings().osd.bgColor));
    CHECK_EQ(2, static_cast<int>(main::settings().osd.bgAlpha));
    CHECK_EQ(static_cast<int>(main::kMenuAccentCrimson), static_cast<int>(main::settings().osd.menuAccent));
    CHECK_EQ(static_cast<int>(main::kInfoBgViolet), static_cast<int>(main::settings().osd.infoBgColor));
    CHECK_EQ(static_cast<int>(main::kInfoAlpha20), static_cast<int>(main::settings().osd.infoBgAlpha));
    CHECK_EQ(static_cast<int>(main::kTimingMeterAll), static_cast<int>(main::settings().osd.timingMeter));
    CHECK_EQ(static_cast<int>(main::kTechSparkleBoth), static_cast<int>(main::settings().osd.techSparkle));
    CHECK_EQ(static_cast<int>(main::kColorblindDeuteran), static_cast<int>(main::settings().osd.colorblindMode));
    CHECK_EQ(0, static_cast<int>(main::settings().osd.suggestedOsds));
    storage::detach();

    // Simulate pre-SuggestedOSDs v2 SD file where kAreaOsd had used == 31 and kAreaOsdPresets had used == 12/13:
    // upgrades silently with suggestedOsds defaulting to On (1), techSparkleStyle to Flash (0), missesOnly to All (0).
    osdArea = findAreaEntry(kFileA, storage::kAreaOsd);
    REQUIRE(osdArea != NULL);
    osdArea->used = 31;
    storage::AreaEntry* presetsArea = findAreaEntry(kFileA, storage::kAreaOsdPresets);
    REQUIRE(presetsArea != NULL);
    CHECK_EQ(14u, presetsArea->used);
    presetsArea->used = 13;
    resealFile(kFileA);
    storage::noticeClear();
    bootStorage();
    CHECK(!storage::noticeActive());
    CHECK_EQ(1, static_cast<int>(main::settings().osd.suggestedOsds));
    CHECK_EQ(0, static_cast<int>(main::settings().osdPresets.missesOnly));
    CHECK_EQ(static_cast<int>(main::kColorblindDeuteran), static_cast<int>(main::settings().osd.colorblindMode));
    storage::detach();
    presetsArea = findAreaEntry(kFileA, storage::kAreaOsdPresets);
    REQUIRE(presetsArea != NULL);
    presetsArea->used = 12;
    resealFile(kFileA);
    storage::noticeClear();
    bootStorage();
    CHECK(!storage::noticeActive());
    CHECK_EQ(static_cast<int>(main::kSparkleStyleFlash), static_cast<int>(main::settings().osdPresets.techSparkleStyle));
    CHECK_EQ(0, static_cast<int>(main::settings().osdPresets.missesOnly));
    storage::detach();
    presetsArea = findAreaEntry(kFileA, storage::kAreaOsdPresets);
    REQUIRE(presetsArea != NULL);
    presetsArea->used = 14;

    // Simulate Theme v1 SD file where kAreaOsd had used == 24 (ending after bgAlpha):
    // must preserve bgColor/bgAlpha and default Theme v2 + timingMeter + techSparkle fields.
    osdArea = findAreaEntry(kFileA, storage::kAreaOsd);
    REQUIRE(osdArea != NULL);
    osdArea->used = 24;
    resealFile(kFileA);

    bootStorage();
    CHECK_LOG("18 areas, 1 with new fields, 0 at defaults, 0 unknown");
    CHECK_EQ(static_cast<int>(main::kOsdBgCrimson), static_cast<int>(main::settings().osd.bgColor));
    CHECK_EQ(2, static_cast<int>(main::settings().osd.bgAlpha));
    CHECK_EQ(static_cast<int>(main::kMenuAccentTeal), static_cast<int>(main::settings().osd.menuAccent));
    CHECK_EQ(static_cast<int>(main::kInfoBgDefault), static_cast<int>(main::settings().osd.infoBgColor));
    CHECK_EQ(static_cast<int>(main::kInfoAlphaDefault), static_cast<int>(main::settings().osd.infoBgAlpha));
    CHECK_EQ(static_cast<int>(main::kTimingMeterOff), static_cast<int>(main::settings().osd.timingMeter));
    CHECK_EQ(static_cast<int>(main::kTechSparkleOff), static_cast<int>(main::settings().osd.techSparkle));
    storage::detach();

    // Simulate pre3 SD file where kAreaOsd had used == 22 (ending after maxMessages):
    // must migrate cleanly to (bgColor = P+ Teal [0], bgAlpha = 50% [5], Theme v2 = 0)
    // while preserving earlier OSD settings.
    osdArea = findAreaEntry(kFileA, storage::kAreaOsd);
    REQUIRE(osdArea != NULL);
    osdArea->used = 22;
    resealFile(kFileA);

    bootStorage();
    CHECK_LOG("18 areas, 1 with new fields, 0 at defaults, 0 unknown");
    CHECK_LOG("storage: notice: Lab settings from an older version: new ones at defaults");
    CHECK_EQ(1, static_cast<int>(main::settings().osd.wavedash));
    CHECK_EQ(3, static_cast<int>(main::settings().osd.maxMessages));
    CHECK_EQ(static_cast<int>(main::kDefaultOsdBgColor), static_cast<int>(main::settings().osd.bgColor));
    CHECK_EQ(static_cast<int>(main::kDefaultOsdAlpha), static_cast<int>(main::settings().osd.bgAlpha));
    CHECK_EQ(static_cast<int>(main::kMenuAccentTeal), static_cast<int>(main::settings().osd.menuAccent));
    CHECK_EQ(static_cast<int>(main::kInfoBgDefault), static_cast<int>(main::settings().osd.infoBgColor));
    CHECK_EQ(static_cast<int>(main::kInfoAlphaDefault), static_cast<int>(main::settings().osd.infoBgAlpha));
    CHECK_EQ(static_cast<int>(main::kTimingMeterOff), static_cast<int>(main::settings().osd.timingMeter));
    CHECK_EQ(1, static_cast<int>(main::settings().osd.suggestedOsds));
    storage::detach();

    // Corrupt / out-of-range theme bytes in kAreaOsd are clamped on load.
    osdArea = findAreaEntry(kFileA, storage::kAreaOsd);
    REQUIRE(osdArea != NULL);
    osdArea->used = 28;
    u8* raw = host::card::data(kFileA) + osdArea->offset;
    raw[offsetof(main::OsdSettings, bgColor)] = 0xFE;
    raw[offsetof(main::OsdSettings, bgAlpha)] = 0xFF;
    raw[offsetof(main::OsdSettings, menuAccent)] = 0xEE;
    raw[offsetof(main::OsdSettings, infoBgColor)] = 0xFD;
    raw[offsetof(main::OsdSettings, infoBgAlpha)] = 0xFC;
    raw[offsetof(main::OsdSettings, timingMeter)] = 0xFB;
    resealFile(kFileA);

    bootStorage();
    CHECK_EQ(static_cast<int>(main::kOsdBgViolet), static_cast<int>(main::settings().osd.bgColor));
    CHECK_EQ(static_cast<int>(main::kOsdAlphaMax), static_cast<int>(main::settings().osd.bgAlpha));
    CHECK_EQ(static_cast<int>(main::kMenuAccentCustom), static_cast<int>(main::settings().osd.menuAccent));
    CHECK_EQ(static_cast<int>(main::kInfoBgCrimson), static_cast<int>(main::settings().osd.infoBgColor));
    CHECK_EQ(static_cast<int>(main::kInfoAlpha100), static_cast<int>(main::settings().osd.infoBgAlpha));
    CHECK_EQ(static_cast<int>(main::kTimingMeterActOut), static_cast<int>(main::settings().osd.timingMeter));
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
    CHECK_EQ(0x4C505EFFu, ui::stateColor(ui::kStateColorLag, main::kColorblindOff));
    CHECK_EQ(0xF59824FFu, ui::stateColor(ui::kStateColorStun, main::kColorblindOff));
    CHECK_EQ(0xCC4CF5FFu, ui::stateColor(ui::kStateColorGrab, main::kColorblindOff));
    CHECK_EQ(0x6EF8F2FFu, ui::stateColor(ui::kStateColorGalint, main::kColorblindOff));
    // Off remaps to exact identity; Deuteran remaps green/red to cyan/magenta.
    CHECK_EQ(0x4ADE80FFu, ui::remapGradeColor(0x4ADE80FFu, main::kColorblindOff));
    CHECK_EQ(0x33C4FFFFu, ui::remapGradeColor(0x4ADE80FFu, main::kColorblindDeuteran));
    CHECK_EQ(0xE82A74FFu, ui::remapGradeColor(0xFF948AFFu, main::kColorblindDeuteran));
}

TEST(osd_theme, suggested_osds_mask_non_destructive_across_drills_and_scenarios)
{
    // Training Lab (neither drill nor scenario active) gets zero suggested OSDs.
    CHECK_EQ(0u, ui::suggestedOsdMask(drills::kDrillNone, ui::pages::kPresetOff));

    // Dedicated Skill Drills enable only their relevant OSDs.
    CHECK_EQ(static_cast<u32>(ui::kSugLedgedashInfo),
             ui::suggestedOsdMask(drills::kDrillLedgedash, ui::pages::kPresetOff));
    CHECK_EQ(static_cast<u32>(ui::kSugWavedash),
             ui::suggestedOsdMask(drills::kDrillWavedash, ui::pages::kPresetOff));
    CHECK_EQ(static_cast<u32>(ui::kSugLCancel),
             ui::suggestedOsdMask(drills::kDrillLCancel, ui::pages::kPresetOff));
    CHECK_EQ(static_cast<u32>(ui::kSugPowershield),
             ui::suggestedOsdMask(drills::kDrillPowershield, ui::pages::kPresetOff));
    CHECK_EQ(static_cast<u32>(ui::kSugBoostGrab),
             ui::suggestedOsdMask(drills::kDrillDacus, ui::pages::kPresetOff));
    CHECK_EQ(static_cast<u32>(ui::kSugSdi | ui::kSugActOoHitstun),
             ui::suggestedOsdMask(drills::kDrillFloorhug, ui::pages::kPresetOff));
    CHECK_EQ(0u, ui::suggestedOsdMask(drills::kDrillComboBreakRush, ui::pages::kPresetOff));
    CHECK_EQ(0u, ui::suggestedOsdMask(drills::kDrillSnakeRecovery, ui::pages::kPresetOff));

    // Dedicated Scenarios enable only their relevant OSDs.
    CHECK_EQ(0u, ui::suggestedOsdMask(drills::kDrillNone, ui::pages::kPresetComboLab));
    CHECK_EQ(static_cast<u32>(ui::kSugLockoutTimers),
             ui::suggestedOsdMask(drills::kDrillNone, ui::pages::kPresetTechchase));
    CHECK_EQ(0u, ui::suggestedOsdMask(drills::kDrillNone, ui::pages::kPresetEdgeguard));
    CHECK_EQ(static_cast<u32>(ui::kSugFrameAdvantage | ui::kSugActOos),
             ui::suggestedOsdMask(drills::kDrillNone, ui::pages::kPresetShieldPressure));
    CHECK_EQ(static_cast<u32>(ui::kSugActOos),
             ui::suggestedOsdMask(drills::kDrillNone, ui::pages::kPresetShieldDrop));
    CHECK_EQ(static_cast<u32>(ui::kSugSdi | ui::kSugLockoutTimers),
             ui::suggestedOsdMask(drills::kDrillNone, ui::pages::kPresetLedgetech));
    CHECK_EQ(static_cast<u32>(ui::kSugSdi | ui::kSugActOoHitstun),
             ui::suggestedOsdMask(drills::kDrillNone, ui::pages::kPresetSlideOff));
    CHECK_EQ(static_cast<u32>(ui::kSugGrabBreakout),
             ui::suggestedOsdMask(drills::kDrillNone, ui::pages::kPresetGrabEscape));
    CHECK_EQ(static_cast<u32>(ui::kSugSdi | ui::kSugActOoHitstun),
             ui::suggestedOsdMask(drills::kDrillNone, ui::pages::kPresetMultiHitSdi));

    // Active drill takes precedence over any stale scenario value.
    CHECK_EQ(static_cast<u32>(ui::kSugWavedash),
             ui::suggestedOsdMask(drills::kDrillWavedash, ui::pages::kPresetShieldPressure));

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
    CHECK_EQ(1024, static_cast<int>(block::kDrillSessionEnd));
    CHECK_EQ(1024, static_cast<int>(storage::kSettingsFileCap));
    CHECK_EQ(2, static_cast<int>(main::kSettingsVersion));

    CHECK_EQ(17, static_cast<int>(main::kDrillOsdDrillCount));
    CHECK_EQ(9, static_cast<int>(main::kDrillOsdScenarioCount));
    CHECK_EQ(28, static_cast<int>(main::kDrillOsdSlotCount));
    CHECK_EQ(8u, static_cast<u32>(sizeof(main::DrillOsdSlot)));
    CHECK_EQ(224u, static_cast<u32>(sizeof(main::DrillOsdSettings)));
    CHECK_EQ(480u, static_cast<u32>(offsetof(Settings, drillOsds)));
    CHECK_EQ(704u, static_cast<u32>(sizeof(Settings)));

    CHECK_EQ(18, static_cast<int>(storage::kAreaDrillOsds));
    CHECK_EQ(18, static_cast<int>(storage::kAreaLast));
    CHECK_EQ(0x7FFFEu, storage::kAllAreas);

    u16 off = 0;
    u16 sz = 0;
    REQUIRE(storage::areaBounds(storage::kAreaDrillOsds, off, sz));
    CHECK_EQ(480u, static_cast<u32>(off));
    CHECK_EQ(224u, static_cast<u32>(sz));
}

TEST(drill_osds, slot_mapping_covers_drills_scenarios_and_lab)
{
    CHECK_EQ(-1, ui::drillOsdSlot(drills::kDrillNone, ui::pages::kPresetOff));
    CHECK_EQ(26, ui::drillOsdSlot(drills::kDrillFootstoolAgt, ui::pages::kPresetOff));
    CHECK_EQ(-1, ui::drillOsdSlot(19, ui::pages::kPresetOff));
    CHECK_EQ(-1, ui::drillOsdSlot(0, 10));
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

    // Built-in presets and custom preset slot validation.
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
    CHECK_EQ(0u, ui::osdPresetMask(main::kOsdPresetCustom1, s.osdPresets, &valid));
    CHECK(!valid);
    CHECK_EQ(0u, ui::osdPresetMask(99, s.osdPresets, &valid));
    CHECK(!valid);

    const u32 c1 = ui::kSugPowershield | ui::kSugTechTracker;
    const u32 c2 = ui::kSugWavedash | ui::kSugSdi;
    s.osdPresets.customMask[0] = main::kOsdCustomSavedBit | c1;
    s.osdPresets.customMask[1] = main::kOsdCustomSavedBit | c2;
    s.osdPresets.customMask[2] = main::kOsdCustomSavedBit | 0x00000u; // saved empty mask
    CHECK_EQ(c1, ui::osdPresetMask(main::kOsdPresetCustom1, s.osdPresets, &valid));
    CHECK(valid);
    CHECK_EQ(c2, ui::osdPresetMask(main::kOsdPresetCustom2, s.osdPresets, &valid));
    CHECK(valid);
    CHECK_EQ(0u, ui::osdPresetMask(main::kOsdPresetCustom3, s.osdPresets, &valid));
    CHECK(valid);

    // Preset matching precedence: All Off / Essentials / Movement / Defense, then Custom 1..3, else Custom.
    CHECK_EQ(static_cast<int>(main::kOsdPresetAllOff), static_cast<int>(ui::matchOsdPresetForMask(0x00000u, s.osdPresets)));
    CHECK_EQ(static_cast<int>(main::kOsdPresetEssentials), static_cast<int>(ui::matchOsdPresetForMask(0x0003Fu, s.osdPresets)));
    CHECK_EQ(static_cast<int>(main::kOsdPresetMovement), static_cast<int>(ui::matchOsdPresetForMask(0x83B47u, s.osdPresets)));
    CHECK_EQ(static_cast<int>(main::kOsdPresetDefense), static_cast<int>(ui::matchOsdPresetForMask(0x2C498u, s.osdPresets)));
    CHECK_EQ(static_cast<int>(main::kOsdPresetCustom1), static_cast<int>(ui::matchOsdPresetForMask(c1, s.osdPresets)));
    CHECK_EQ(static_cast<int>(main::kOsdPresetCustom2), static_cast<int>(ui::matchOsdPresetForMask(c2, s.osdPresets)));
    CHECK_EQ(static_cast<int>(main::kOsdPresetCustom),
             static_cast<int>(ui::matchOsdPresetForMask(ui::kSugItemThrow, s.osdPresets)));
}

TEST(drill_osds, effective_mask_display_states_and_toggling)
{
    Settings s = freshDefaults();
    // Home Lab has L-Cancel (bit 1) On; Wavedash drill suggests Wavedash (bit 0).
    s.osd.lCancel = 1;
    CHECK_EQ(ui::kSugLCancel, ui::effectiveOsdMask(s, drills::kDrillNone, ui::pages::kPresetOff));
    CHECK_EQ(ui::kOsdDispOn, ui::osdDisplayState(s, drills::kDrillNone, ui::pages::kPresetOff, 1));
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, drills::kDrillNone, ui::pages::kPresetOff, 0));
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, drills::kDrillNone, ui::pages::kPresetOff, -1));
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, drills::kDrillNone, ui::pages::kPresetOff, 20));

    // In Wavedash drill: Wavedash is Auto, L-Cancel is On (from Home Lab), Fastfall (bit 12) is Off.
    const u8 wd = drills::kDrillWavedash;
    const u8 noSc = ui::pages::kPresetOff;
    CHECK_EQ(ui::kSugWavedash | ui::kSugLCancel, ui::effectiveOsdMask(s, wd, noSc));
    CHECK_EQ(ui::kOsdDispAuto, ui::osdDisplayState(s, wd, noSc, 0));
    CHECK_EQ(ui::kOsdDispOn, ui::osdDisplayState(s, wd, noSc, 1));
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, wd, noSc, 12));

    // 1. Toggle suggested Wavedash (Auto -> Off): sets mutedMask bit 0, leaves Home Lab untouched.
    ui::toggleOsdBit(s, wd, noSc, 0);
    CHECK_EQ(ui::kSugLCancel, ui::effectiveOsdMask(s, wd, noSc));
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, wd, noSc, 0));
    CHECK_EQ(0u, s.drillOsds.slots[0].addedMask);
    CHECK_EQ(ui::kSugWavedash, s.drillOsds.slots[1].mutedMask); // slot 1 == kDrillWavedash - 1
    CHECK_EQ(0, static_cast<int>(s.osd.wavedash));

    // Toggle Wavedash again (Off -> Auto): clears mutedMask cleanly back to zero delta.
    ui::toggleOsdBit(s, wd, noSc, 0);
    CHECK_EQ(ui::kOsdDispAuto, ui::osdDisplayState(s, wd, noSc, 0));
    CHECK_EQ(0u, s.drillOsds.slots[1].addedMask);
    CHECK_EQ(0u, s.drillOsds.slots[1].mutedMask);

    // 2. Toggle Home Lab L-Cancel off inside Wavedash drill: mutes in drill, keeps Home Lab On!
    ui::toggleOsdBit(s, wd, noSc, 1);
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, wd, noSc, 1));
    CHECK_EQ(ui::kSugWavedash, ui::effectiveOsdMask(s, wd, noSc));
    CHECK_EQ(1, static_cast<int>(s.osd.lCancel));
    CHECK_EQ(ui::kOsdDispOn, ui::osdDisplayState(s, drills::kDrillNone, noSc, 1));

    // 3. Toggle Fastfall (bit 12) on inside Wavedash drill: sets addedMask, keeps Home Lab Off!
    ui::toggleOsdBit(s, wd, noSc, 12);
    CHECK_EQ(ui::kOsdDispOn, ui::osdDisplayState(s, wd, noSc, 12));
    CHECK_EQ(ui::kSugWavedash | ui::kSugFastfall, ui::effectiveOsdMask(s, wd, noSc));
    CHECK_EQ(0, static_cast<int>(s.osd.fastfall));
    CHECK_EQ(ui::kSugFastfall, s.drillOsds.slots[1].addedMask);
    CHECK_EQ(ui::kSugLCancel, s.drillOsds.slots[1].mutedMask);
    CHECK_EQ(0u, s.drillOsds.slots[1].addedMask & s.drillOsds.slots[1].mutedMask);

    // 4. Turning suggestedOsds globally Off hides Auto suggested bits while preserving per-drill additions & mutes.
    s.osd.suggestedOsds = 0;
    CHECK_EQ(ui::kSugFastfall, ui::effectiveOsdMask(s, wd, noSc));
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, wd, noSc, 0));
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, wd, noSc, 1));
    CHECK_EQ(ui::kOsdDispOn, ui::osdDisplayState(s, wd, noSc, 12));
    s.osd.suggestedOsds = 1;

    // 5. Re-enabling a muted OSD in General Lab clears its muted bit across all drills!
    // First mute Wavedash in Wavedash drill and L-Cancel in Shield Pressure scenario.
    ui::toggleOsdBit(s, wd, noSc, 0); // mute Wavedash in drill 2
    const u8 sp = ui::pages::kPresetShieldPressure;
    ui::toggleOsdBit(s, drills::kDrillNone, sp, 4); // mute Shield Advantage in Shield Pressure
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, wd, noSc, 0));
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, drills::kDrillNone, sp, 4));

    // In General Lab, turn Wavedash (bit 0) ON -> sets preset Custom and unmutes Wavedash everywhere,
    // without disturbing Shield Pressure's mute on Shield Advantage (bit 4).
    s.osd.preset = main::kOsdPresetEssentials;
    ui::toggleOsdBit(s, drills::kDrillNone, noSc, 0);
    CHECK_EQ(1, static_cast<int>(s.osd.wavedash));
    CHECK_EQ(static_cast<int>(main::kOsdPresetCustom), static_cast<int>(s.osd.preset));
    CHECK_EQ(ui::kOsdDispOn, ui::osdDisplayState(s, wd, noSc, 0));
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, drills::kDrillNone, sp, 4));

    // Turning a bit OFF in General Lab must NOT unmute suggested bits muted inside drills,
    // while clearing dangling mutes on drills that do not suggest that bit.
    ui::toggleOsdBit(s, wd, noSc, 0); // mute Wavedash in Wavedash drill (suggested!)
    ui::toggleOsdBit(s, drills::kDrillNone, sp, 0); // mute Wavedash in Shield Pressure (not suggested)
    int spSlot = ui::drillOsdSlot(drills::kDrillNone, sp);
    CHECK((s.drillOsds.slots[spSlot].mutedMask & 1u) != 0u);
    ui::toggleOsdBit(s, drills::kDrillNone, noSc, 0); // turn Wavedash OFF in Lab
    CHECK_EQ(0, static_cast<int>(s.osd.wavedash));
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, wd, noSc, 0));
    CHECK_EQ(0u, s.drillOsds.slots[spSlot].mutedMask & 1u);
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
    CHECK_EQ(0x2C498u | ui::kSugLedgedashInfo, ui::effectiveOsdMask(s, drills::kDrillLedgedash, ui::pages::kPresetOff));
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

    // Switch to Wavedash drill (takes precedence over scenario): suggests Wavedash = 1 Active.
    ui::pages::practiceMenuState()->activeDrill = drills::kDrillWavedash;
    CHECK_EQ(ui::kSugWavedash, ui::activeEffectiveOsdMask(s, true));
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_OSD_INDIVIDUAL, buf, sizeof(buf)), "1 Active") == 0);

    // Mute Wavedash in Wavedash drill -> All Off!
    ui::toggleOsdBit(s, drills::kDrillWavedash, ui::pages::kPresetShieldPressure, 0);
    CHECK_EQ(0u, ui::activeEffectiveOsdMask(s, true));
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_OSD_INDIVIDUAL, buf, sizeof(buf)), "All Off") == 0);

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
    ui::toggleOsdBit(main::settings(), drills::kDrillWavedash, ui::pages::kPresetOff, 0);  // mute Wavedash
    ui::toggleOsdBit(main::settings(), drills::kDrillWavedash, ui::pages::kPresetOff, 14); // add SDI
    ui::applyOsdMaskToScope(main::settings(), drills::kDrillNone, ui::pages::kPresetGrabEscape,
                            ui::kSugGrabBreakout | ui::kSugTechTracker);
    closeAndFlush();
    REQUIRE(host::card::has(kFileA));
    storage::detach();

    // Cold reboot reloads Area 18 cleanly without notice.
    bootStorage();
    CHECK(!storage::noticeActive());
    CHECK_LOG("18 areas, 0 with new fields, 0 at defaults, 0 unknown");
    CHECK_EQ(1, static_cast<int>(main::settings().osd.lCancel));
    CHECK_EQ(ui::kSugLCancel | ui::kSugSdi,
             ui::effectiveOsdMask(main::settings(), drills::kDrillWavedash, ui::pages::kPresetOff));
    CHECK_EQ(ui::kSugGrabBreakout | ui::kSugTechTracker,
             ui::effectiveOsdMask(main::settings(), drills::kDrillNone, ui::pages::kPresetGrabEscape));

    // Corrupt bits >= 20 and overlapping added/muted bits are sanitized cleanly.
    main::settings().drillOsds.slots[5].addedMask = 0xFFF0000Fu;
    main::settings().drillOsds.slots[5].mutedMask = 0xFFF00003u;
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
    CHECK_LOG("17 areas, 0 with new fields, 1 at defaults, 0 unknown");
    for (int i = 0; i < main::kDrillOsdSlotCount; i++)
    {
        CHECK_EQ(0u, main::settings().drillOsds.slots[i].addedMask);
        CHECK_EQ(0u, main::settings().drillOsds.slots[i].mutedMask);
    }
    storage::detach();
}

TEST(osd_system, misses_only_filter_classifies_clean_tech_hits_vs_misses)
{
    game::Technique t;
    memset(&t, 0, sizeof(t));

    // L-Cancel: manual hit is suppressed; miss & ALC warning stay visible.
    t.kind = game::kTechLCancel;
    t.flag = game::kLCancelHit;
    CHECK(game::techniqueIsCleanSuccess(t));
    t.flag = game::kLCancelMissed;
    CHECK(!game::techniqueIsCleanSuccess(t));
    t.flag = game::kLCancelAuto;
    CHECK(!game::techniqueIsCleanSuccess(t));

    // Wavedash & Act OoS: frame 1 suppressed; frame >= 2 visible.
    t.kind = game::kTechWavedash;
    t.frame = 1;
    CHECK(game::techniqueIsCleanSuccess(t));
    t.frame = 3;
    CHECK(!game::techniqueIsCleanSuccess(t));

    t.kind = game::kTechActOos;
    t.frame = 1;
    CHECK(game::techniqueIsCleanSuccess(t));
    t.frame = 2;
    CHECK(!game::techniqueIsCleanSuccess(t));

    // GALINT: positive GALINT suppressed; 0/negative/grab-limit visible.
    t.kind = game::kTechGalint;
    t.flag = 0;
    t.frame = 8;
    CHECK(game::techniqueIsCleanSuccess(t));
    t.frame = 0;
    CHECK(!game::techniqueIsCleanSuccess(t));
    t.flag = 1;
    t.frame = 5;
    CHECK(!game::techniqueIsCleanSuccess(t));

    // Dashback: direct suppressed; slow & missed visible.
    t.kind = game::kTechDashback;
    t.flag = game::kDashbackDirect;
    CHECK(game::techniqueIsCleanSuccess(t));
    t.flag = game::kDashbackSlowTurn;
    CHECK(!game::techniqueIsCleanSuccess(t));
    t.flag = game::kDashbackFailed;
    CHECK(!game::techniqueIsCleanSuccess(t));

    // Powershield: done suppressed; early/buffered visible.
    t.kind = game::kTechPowershield;
    t.flag = game::kPowershieldDone;
    CHECK(game::techniqueIsCleanSuccess(t));
    t.flag = game::kPowershieldEarly;
    CHECK(!game::techniqueIsCleanSuccess(t));

    // Informational / warning OSDs are NEVER suppressed.
    t.kind = game::kTechCombo;
    t.frame = 1;
    t.flag = 1;
    CHECK(!game::techniqueIsCleanSuccess(t));
    t.kind = game::kTechSdi;
    CHECK(!game::techniqueIsCleanSuccess(t));
    t.kind = game::kTechTechLockout;
    CHECK(!game::techniqueIsCleanSuccess(t));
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

    // Name-only .ini has zero color keys and must not overwrite Obsidian Gold fallback.
    extra::ThemeIniResult nameOnly;
    static const char kNameOnly[] = "name = Empty Theme\n";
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
    CHECK_EQ(ui::menuPalette(main::kMenuAccentTeal).accentTop, ui::menuPalette(main::kMenuAccentTeal).accentTop);
    ui::resetCustomMenuPalette();
    CHECK_EQ(fallback.accentTop, ui::menuPalette(main::kMenuAccentCustom).accentTop);

    // Empty or garbage input returns false cleanly.
    extra::ThemeIniResult bad;
    CHECK(!extra::themeIniParse("", 0u, bad));
    static const char kGarbage[] = "# comment only\nno_equals_here\naccent = #ZZZZZZ\n";
    CHECK(!extra::themeIniParse(kGarbage, static_cast<u32>(strlen(kGarbage)), bad));
}

TEST(theme_ini, recovers_after_kbusy_detach_timeout_on_next_attach)
{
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
} // namespace drill_osds_unit
