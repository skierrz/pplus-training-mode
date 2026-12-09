// Full 4-controller hardware and Brawl/P+ custom nametag remap test matrix:
// - All 4 controller types: GameCube (0), Wii Classic (1), Sideways Wiimote (2), Nunchuk (3)
// - P+ 3.2.1b analog trigger thresholds: GCC 45/150 vs Classic 57/190 (0.30f parity)
//   and unsigned byte high-range (128..255) safety
// - Frame Advance chords (all 5 Advance + 5 Decrement buttons, Start-Hold, Code Menu L+R+D-Down)
// - D-Pad suppression across remaps (Taunt/Footstool, savestate, drill L+D-Up, Sideways bare movement)
// - Mid-match controller hot-unplug, reconnect, and Wii attachment hot-swap (lab, input_display, display)
// - Multi-controller Input Viewer (Live + Actions Mode across Tap Jump Off, L/R Jump, Z Shield,
//   X/Y Special/Grab/Taunt, C-Stick Tilt/Special/Grab/Jump/Shield/Smash, Classic light-shield)
// - DI Display C-Stick ipPadConfig parsing, Info Display port resolution + P+ LA-Float[36..37],
//   and training controller dual-owner suppression.
#define TM_MODULE_MAIN 1

#include <cstdio>
#include <ft/ft_entry_manager.h>
#include <ft/ft_manager.h>
#include <gf/gf_application.h>
#include <gf/gf_pad_status.h>
#include <gf/gf_pad_system.h>
#include <ip/ip_padconfig.h>
#include <math.h>
#include <so/controller/so_controller_impl.h>
#include <so/so_module_accesser.h>
#include <string.h>

#include "extra/di_cstick_core.h"
#include "extra/input_viewer_core.h"
#include "host/canvas.h"
#include "host/fakes.h"
#include "host/log.h"
#include "host/mem.h"
#include "host/test.h"
#include "main/cpu/fighter_input.h"
#include "main/cpu/options.h"
#include "main/cpu/view.h"
#include "main/display/display.h"
#include "main/display/input_display.h"
#include "main/extra.h"
#include "main/game/advantage.h"
#include "main/game/code_menu.h"
#include "main/game/fighters.h"
#include "main/game/freeze.h"
#include "main/game/match.h"
#include "main/game/overlays.h"
#include "main/game/pad_inmatch.h"
#include "main/game/techniques.h"
#include "main/game/tracker.h"
#include "main/game/training_controller.h"
#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/record/record.h"
#include "main/record/start_input.h"
#include "main/savestate/savestate.h"
#include "main/savestate/settings.h"
#include "main/settings.h"
#include "main/storage/notice.h"
#include "main/storage/settings_file.h"
#include "main/ui/debug_overlay.h"
#include "main/ui/hud_layout.h"
#include "main/ui/info_display.h"
#include "main/ui/lab_menu.h"
#include "main/ui/ledgedash_hud.h"
#include "main/ui/match_hud.h"
#include "main/ui/menu.h"
#include "main/ui/osd.h"
#include "main/ui/pages/pages.h"
#include "main/ui/style.h"
#include "main/ui/watermark.h"
#include "shared/game/mem.h"
#include "shared/game/menu_sound.h"
#include "shared/game/pad_bits.h"
#include "shared/game/pad_map.h"
#include "shared/interface.h"
#include "shared/log.h"
#include "shared/perf.h"

namespace tm {
namespace game {
    void advantageSetTolerance(int) {}
}
namespace osd {
    void setPosition(int) {}
}
}

#define lab lab_crm_uut
#include "main/lab.cpp"
#include "main/lab_menu_driver.cpp"
#include "main/lab_osd.cpp"
#undef lab

namespace tm {
namespace disp_crm_uut {
    using display::kPortPads;
    using display::PortPad;
    using display::ViewerPad;
}
}
#define display disp_crm_uut
#include "main/display/input_display.cpp"
#undef display

using namespace tm;

namespace {
    static u32 s_crmDrillFlags = 0u;
    static u32 crmDrillHook(u32, gfPadStatus*) { return s_crmDrillFlags; }
    static bool crmFalse() { return false; }
    static void crmVoid() {}
    static void crmVoidMatch(const game::MatchState&) {}
    static void crmVoidBool(bool) {}
    static int crmActIn(Fighter*, int*) { return -1; }
    static bool crmAdv(const game::Advantage&) { return false; }
    static bool crmRng(int) { return false; }

    void initPads(gfPadStatus pads[iface::kPadCount], u32 connectedMask,
                  u32 wiiType = static_cast<u32>(gfPadType::WII_CLASSIC))
    {
        memset(pads, 0, sizeof(gfPadStatus) * iface::kPadCount);
        for (int i = 0; i < iface::kPadCount; i++)
        {
            bool on = (connectedMask & (1u << i)) != 0u;
            u32 type = i < 4 ? static_cast<u32>(gfPadType::GCC) : wiiType;
            pads[i].m_error = static_cast<s8>(on ? gfPadError::NONE : gfPadError::NO_CONTROLLER);
            pads[i].m_controllerType = static_cast<gfPadType::PadType>(type);
        }
    }

    void setPadState(gfPadStatus& p, u32 bits, s8 sx = 0, s8 sy = 0, s8 cx = 0, s8 cy = 0,
                     u8 lTrig = 0, u8 rTrig = 0)
    {
        p.m_buttonsCurrentFrame.bits = bits;
        p.m_buttonsCurrentFrame2.bits = bits;
        p.m_buttonsHeld.bits = bits;
        p.m_buttonsPressedThisFrame.bits = bits;
        p.m_buttonsPressedThisFrame2.bits = bits;
        p.m_stickX = sx;
        p.m_stickY = sy;
        p.m_subStickX = cx;
        p.m_subStickY = cy;
        p.m_lTriggerAnalog = static_cast<char>(lTrig);
        p.m_rTriggerAnalog = static_cast<char>(rTrig);
    }

    void stepLab(gfPadStatus pads[iface::kPadCount])
    {
        gfPadStatus gamePads[iface::kPadCount];
        memcpy(gamePads, pads, sizeof(gamePads));
        lab_crm_uut::onPads(iface::kPadsSystem, pads);
        lab_crm_uut::onPads(iface::kPadsGame, gamePads);
    }

    void setupCrmLab()
    {
        s_crmDrillFlags = 0u;
        g_ftEntryManager = NULL;
        g_ftManager = NULL;
        main::loadSettings(host::fakes::block());
        main::resetSettings();
        static main::ExtraHooks hooks;
        main::initExtraHooks(hooks);
        hooks.alterRow = crmFalse;
        hooks.alterEdited = crmVoid;
        hooks.diDraw = crmVoidMatch;
        hooks.diReset = crmVoid;
        hooks.diHideDrawDi = crmVoidBool;
        hooks.actIn = crmActIn;
        hooks.frameData = crmVoid;
        hooks.advantageMeasured = crmAdv;
        hooks.characterRng = crmRng;
        hooks.drillHook = crmDrillHook;
        hooks.labMenuStep = lab_crm_uut::detail::stepMenuHook;
        main::setExtraHooks(&hooks);
        host::fakes::match().running = true;
        host::fakes::match().training = true;
        host::fakes::match().paused = false;
        lab_crm_uut::attach();
    }

    void teardownCrmLab()
    {
        lab_crm_uut::detach();
        main::setExtraHooks(NULL);
        s_crmDrillFlags = 0u;
    }

    bool canvasHasSub(const char* sub)
    {
        for (int i = 0; i < host::canvas::runs(); i++)
        {
            if (strstr(host::canvas::run(i).text, sub) != NULL)
            {
                return true;
            }
        }
        return false;
    }

    bool nearF(float a, float b, float tol)
    {
        float d = a - b;
        return d <= tol && d >= -tol;
    }
}

TEST(controller_remap, four_controller_pad_tables_and_connection_matrix)
{
    // Verify inMatchPad mappings for all 4 controller types + out-of-range fallback.
    const game::InMatchPad& gcc = game::inMatchPad(game::kPadTypeGcc);
    const game::InMatchPad& cc = game::inMatchPad(game::kPadTypeClassic);
    const game::InMatchPad& wii = game::inMatchPad(game::kPadTypeWiimote);
    const game::InMatchPad& nun = game::inMatchPad(game::kPadTypeNunchuk);
    const game::InMatchPad& oob = game::inMatchPad(99u);

    CHECK_EQ(static_cast<u32>(game::kPadStart), gcc.start);
    CHECK_EQ(static_cast<u32>(game::kPadZ), gcc.pauseLab);
    CHECK_EQ(static_cast<u32>(game::kPadL), gcc.prevCat);
    CHECK_EQ(static_cast<u32>(game::kPadR), gcc.nextCat);

    CHECK_EQ(static_cast<u32>(game::kPadStart | game::kPadClassicPlus), cc.start);
    CHECK_EQ(static_cast<u32>(game::kPadZ | game::kPadClassicZL | game::kPadClassicZR), cc.pauseLab);
    CHECK_EQ(static_cast<u32>(game::kPadL), cc.prevCat);
    CHECK_EQ(static_cast<u32>(game::kPadR), cc.nextCat);

    CHECK_EQ(static_cast<u32>(game::kPadStart), wii.start);
    CHECK_EQ(static_cast<u32>(game::kPadWiiMinus), wii.pauseLab);
    CHECK_EQ(static_cast<u32>(game::kPadWiiB), wii.fastRepeat);
    CHECK_EQ(0u, wii.prevCat);
    CHECK_EQ(static_cast<u32>(game::kPadWiiA), wii.nextCat);

    CHECK_EQ(static_cast<u32>(game::kPadStart), nun.start);
    CHECK_EQ(static_cast<u32>(game::kPadZ), nun.pauseLab);
    CHECK_EQ(static_cast<u32>(game::kPadWii1), nun.fastRepeat);
    CHECK_EQ(static_cast<u32>(game::kPadNunchukC), nun.prevCat);
    CHECK_EQ(static_cast<u32>(game::kPadWii2), nun.nextCat);

    CHECK_EQ(gcc.start, oob.start);
    CHECK_EQ(gcc.pauseLab, oob.pauseLab);

    // Pause hints per controller.
    CHECK(strcmp(game::pauseHint(game::kPadTypeGcc), "Z: Lab Menu") == 0);
    CHECK(strcmp(game::pauseHint(game::kPadTypeClassic), "ZL/ZR: Lab Menu") == 0);
    CHECK(strcmp(game::pauseHint(game::kPadTypeWiimote), "-: Lab Menu") == 0);
    CHECK(strcmp(game::pauseHint(game::kPadTypeNunchuk), "Z: Lab Menu") == 0);

    // Exhaustive Frame Advance (5) and Decrement (6) button matrix across all 4 controllers.
    static const u32 kAdvExpected[4][main::kAdvanceButtonCount] = {
        {game::kPadL, game::kPadZ, game::kPadX, game::kPadY, game::kPadR},
        {game::kPadL, game::kPadZ | game::kPadClassicZL | game::kPadClassicZR, game::kPadX, game::kPadY, game::kPadR},
        {game::kPadWiiMinus, game::kPadWiiA, game::kPadWiiA, game::kPadWiiMinus, game::kPadWiiB | game::kPadL},
        {game::kPadWii1, game::kPadZ, game::kPadX | game::kPadNunchukC, game::kPadWiiMinus, game::kPadWii2}
    };
    static const u8 kDecToAdv[main::kDecrementButtonCount] = {0xFF, 1, 0, 4, 2, 3};
    for (u32 ct = 0; ct < 4u; ct++)
    {
        for (u8 b = 0; b < main::kAdvanceButtonCount; b++)
        {
            CHECK_EQ(kAdvExpected[ct][b], game::faButtonBits(ct, b, false));
        }
        CHECK_EQ(0u, game::faButtonBits(ct, 0, true)); // Decrement None
        for (u8 d = 1; d < main::kDecrementButtonCount; d++)
        {
            CHECK_EQ(kAdvExpected[ct][kDecToAdv[d]], game::faButtonBits(ct, d, true));
        }
        // Out-of-range button indices clamp safely.
        CHECK_EQ(kAdvExpected[ct][0], game::faButtonBits(ct, 99, false));
        CHECK_EQ(0u, game::faButtonBits(ct, 99, true));
    }

    // Connection detection across all 8 ports, error codes, and Wii unidentified type 0.
    gfPadStatus p;
    memset(&p, 0, sizeof(p));
    for (int port = 0; port < 4; port++)
    {
        p.m_error = static_cast<s8>(gfPadError::NONE);
        p.m_controllerType = gfPadType::GCC;
        CHECK(game::padConnectedInMatch(port, p));
        CHECK(game::padConnected(port, p));
        p.m_error = static_cast<s8>(gfPadError::NO_CONTROLLER);
        CHECK(!game::padConnectedInMatch(port, p));
        CHECK(!game::padConnected(port, p));
        p.m_error = static_cast<s8>(gfPadError::NOT_READY);
        CHECK(!game::padConnectedInMatch(port, p));
        p.m_error = static_cast<s8>(gfPadError::TRANSFER);
        CHECK(!game::padConnectedInMatch(port, p));
    }
    for (int port = 4; port < 8; port++)
    {
        p.m_error = static_cast<s8>(gfPadError::NONE);
        // Unidentified Wii controller (type 0 == GCC enum value) must be rejected on Wii ports.
        p.m_controllerType = gfPadType::GCC;
        CHECK(!game::padConnectedInMatch(port, p));
        CHECK(!game::padConnected(port, p));
        // Valid Wii controller types (1..3).
        for (int t = 1; t <= 3; t++)
        {
            p.m_controllerType = static_cast<gfPadType::PadType>(t);
            CHECK(game::padConnectedInMatch(port, p));
            CHECK(game::padConnected(port, p));
        }
        // Invalid Wii error state.
        p.m_error = static_cast<s8>(gfPadError::NO_CONTROLLER);
        CHECK(!game::padConnectedInMatch(port, p));
        CHECK(!game::padConnected(port, p));
    }
    CHECK(!game::padConnected(-1, p));
    CHECK(!game::padConnected(8, p));
}

TEST(controller_remap, analog_trigger_thresholds_gc_45_vs_classic_57_and_live_input)
{
    // P+ 3.2.1b exact thresholds: GCC 45/150 (0.30f) vs Classic 57/190 (0.30f).
    CHECK(game::hasAnalogTriggers(game::kPadTypeGcc));
    CHECK(game::hasAnalogTriggers(game::kPadTypeClassic));
    CHECK(!game::hasAnalogTriggers(game::kPadTypeWiimote));
    CHECK(!game::hasAnalogTriggers(game::kPadTypeNunchuk));

    CHECK_EQ(45u, game::analogTriggerThreshold(game::kPadTypeGcc));
    CHECK_EQ(57u, game::analogTriggerThreshold(game::kPadTypeClassic));
    CHECK_EQ(0u, game::analogTriggerThreshold(game::kPadTypeWiimote));
    CHECK_EQ(0u, game::analogTriggerThreshold(game::kPadTypeNunchuk));

    CHECK_EQ(150u, game::analogTriggerMax(game::kPadTypeGcc));
    CHECK_EQ(190u, game::analogTriggerMax(game::kPadTypeClassic));
    CHECK_EQ(0u, game::analogTriggerMax(game::kPadTypeWiimote));
    CHECK_EQ(0u, game::analogTriggerMax(game::kPadTypeNunchuk));

    // Exact boundary behavior for analogTriggerHeld.
    CHECK(!game::analogTriggerHeld(game::kPadTypeGcc, 0u));
    CHECK(!game::analogTriggerHeld(game::kPadTypeGcc, 44u));
    CHECK(game::analogTriggerHeld(game::kPadTypeGcc, 45u));
    CHECK(game::analogTriggerHeld(game::kPadTypeGcc, 128u));
    CHECK(game::analogTriggerHeld(game::kPadTypeGcc, 150u));
    CHECK(game::analogTriggerHeld(game::kPadTypeGcc, 255u));

    CHECK(!game::analogTriggerHeld(game::kPadTypeClassic, 0u));
    CHECK(!game::analogTriggerHeld(game::kPadTypeClassic, 45u));
    CHECK(!game::analogTriggerHeld(game::kPadTypeClassic, 56u));
    CHECK(game::analogTriggerHeld(game::kPadTypeClassic, 57u));
    CHECK(game::analogTriggerHeld(game::kPadTypeClassic, 128u));
    CHECK(game::analogTriggerHeld(game::kPadTypeClassic, 190u));
    CHECK(game::analogTriggerHeld(game::kPadTypeClassic, 255u));

    CHECK(!game::analogTriggerHeld(game::kPadTypeWiimote, 255u));
    CHECK(!game::analogTriggerHeld(game::kPadTypeNunchuk, 255u));

    // padHasLiveInput (Record "Start Paused" live input detection):
    // 1. GCC analog L and R exact thresholds + unsigned high-byte wrap regression (128..255).
    CHECK(!game::padHasLiveInput(game::kPadTypeGcc, 0u, 0, 0, 0, 0, 44u, 0u));
    CHECK(game::padHasLiveInput(game::kPadTypeGcc, 0u, 0, 0, 0, 0, 45u, 0u));
    CHECK(!game::padHasLiveInput(game::kPadTypeGcc, 0u, 0, 0, 0, 0, 0u, 44u));
    CHECK(game::padHasLiveInput(game::kPadTypeGcc, 0u, 0, 0, 0, 0, 0u, 45u));
    CHECK(game::padHasLiveInput(game::kPadTypeGcc, 0u, 0, 0, 0, 0, 128u, 0u));
    CHECK(game::padHasLiveInput(game::kPadTypeGcc, 0u, 0, 0, 0, 0, 0u, 200u));
    CHECK(game::padHasLiveInput(game::kPadTypeGcc, 0u, 0, 0, 0, 0, 255u, 0u));

    // 2. Classic analog L and R exact thresholds (56 false, 57 true, 128..255 true).
    CHECK(!game::padHasLiveInput(game::kPadTypeClassic, 0u, 0, 0, 0, 0, 45u, 0u));
    CHECK(!game::padHasLiveInput(game::kPadTypeClassic, 0u, 0, 0, 0, 0, 56u, 56u));
    CHECK(game::padHasLiveInput(game::kPadTypeClassic, 0u, 0, 0, 0, 0, 57u, 0u));
    CHECK(game::padHasLiveInput(game::kPadTypeClassic, 0u, 0, 0, 0, 0, 0u, 57u));
    CHECK(game::padHasLiveInput(game::kPadTypeClassic, 0u, 0, 0, 0, 0, 190u, 0u));
    CHECK(game::padHasLiveInput(game::kPadTypeClassic, 0u, 0, 0, 0, 0, 0u, 255u));

    // 3. Non-analog Wii controllers ignore analog bytes completely.
    CHECK(!game::padHasLiveInput(game::kPadTypeWiimote, 0u, 0, 0, 0, 0, 255u, 255u));
    CHECK(!game::padHasLiveInput(game::kPadTypeNunchuk, 0u, 0, 0, 0, 0, 255u, 255u));

    // 4. Controller-specific buttons: Nunchuk 1/2, Classic ZL/ZR, Sideways A, unbound/remapped D-Pad;
    //    while Start/+ and Sideways `-` stay idle.
    CHECK(game::padHasLiveInput(game::kPadTypeNunchuk, game::kPadWii1, 0, 0, 0, 0, 0u, 0u));
    CHECK(game::padHasLiveInput(game::kPadTypeNunchuk, game::kPadWii2, 0, 0, 0, 0, 0u, 0u));
    CHECK(game::padHasLiveInput(game::kPadTypeClassic, game::kPadClassicZL, 0, 0, 0, 0, 0u, 0u));
    CHECK(game::padHasLiveInput(game::kPadTypeClassic, game::kPadClassicZR, 0, 0, 0, 0, 0u, 0u));
    CHECK(game::padHasLiveInput(game::kPadTypeWiimote, game::kPadWiiA, 0, 0, 0, 0, 0u, 0u));
    CHECK(game::padHasLiveInput(game::kPadTypeGcc, game::kPadDLeft | game::kPadDRight, 0, 0, 0, 0, 0u, 0u));
    CHECK(!game::padHasLiveInput(game::kPadTypeWiimote, game::kPadWiiMinus, 0, 0, 0, 0, 0u, 0u));
    CHECK(!game::padHasLiveInput(game::kPadTypeGcc, game::kPadStart, 0, 0, 0, 0, 0u, 0u));
    CHECK(!game::padHasLiveInput(game::kPadTypeClassic, game::kPadStart | game::kPadClassicPlus, 0, 0, 0, 0, 0u, 0u));

    // 5. Stick deadzone (+/-23 false, +/-24 true, -128 true) on both Main Stick and C-Stick.
    CHECK(!game::padHasLiveInput(game::kPadTypeGcc, 0u, 23, -23, 23, -23, 0u, 0u));
    CHECK(game::padHasLiveInput(game::kPadTypeGcc, 0u, 24, 0, 0, 0, 0u, 0u));
    CHECK(game::padHasLiveInput(game::kPadTypeGcc, 0u, 0, -24, 0, 0, 0u, 0u));
    CHECK(game::padHasLiveInput(game::kPadTypeClassic, 0u, 0, 0, 24, 0, 0u, 0u));
    CHECK(game::padHasLiveInput(game::kPadTypeClassic, 0u, 0, 0, 0, -128, 0u, 0u));

    // 6. Verify start_input.h neutral check works identically on normalized 0..1 LA-Float[36..37]
    //    for both GCC (45/150 = 0.30f) and Classic (57/190 = 0.30f).
    record::Input rin;
    memset(&rin, 0, sizeof(rin));
    rin.l = 0.15f;
    CHECK(record::isNeutralInput(rin));
    rin.l = 45.0f / 150.0f;
    CHECK(!record::isNeutralInput(rin));
    rin.l = 0.0f;
    rin.r = 57.0f / 190.0f;
    CHECK(!record::isNeutralInput(rin));
}

TEST(controller_remap, lab_analog_fast_repeat_code_menu_chord_and_sideways_di_picker)
{
    setupCrmLab();
    gfPadStatus pads[iface::kPadCount];

    // Part A: Lab menu R-analog fast repeat threshold parity (GCC 45 vs Classic 57).
    // Use Top Tabs style so D-Down moves the page cursor directly (railFocus == false).
    // On GCC port 0: rAnalog = 44 does NOT fast-repeat at kRepeatFast frames; rAnalog = 45 DOES.
    main::settings().controls.menuStyle = main::kMenuStyleTabs;
    initPads(pads, (1u << 0) | (1u << 4), gfPadType::WII_CLASSIC);
    stepLab(pads);
    setPadState(pads[0], game::kPadStart);
    stepLab(pads);
    REQUIRE(lab_crm_uut::menuOpen());
    int page = ui::currentPage(lab_crm_uut::s_net->menu);
    setPadState(pads[0], 0u);
    stepLab(pads);
    u8 startCur = lab_crm_uut::s_net->menu.cursor[page];

    // Hold D-Down with rAnalog = 44 on GCC for (kRepeatFast + 1) frames: should advance only 1 row (initial press).
    for (int f = 0; f <= ui::style::kRepeatFast; f++)
    {
        setPadState(pads[0], game::kPadDDown, 0, 0, 0, 0, 0u, 44u);
        stepLab(pads);
    }
    CHECK_EQ(static_cast<int>(startCur + 1), static_cast<int>(lab_crm_uut::s_net->menu.cursor[page]));

    // Release, then hold D-Down with rAnalog = 45 on GCC for (kRepeatFast + 1) frames: advances 2 rows (press + fast).
    setPadState(pads[0], 0u);
    stepLab(pads);
    u8 midCur = lab_crm_uut::s_net->menu.cursor[page];
    for (int f = 0; f <= ui::style::kRepeatFast; f++)
    {
        setPadState(pads[0], game::kPadDDown, 0, 0, 0, 0, 0u, 45u);
        stepLab(pads);
    }
    CHECK_EQ(static_cast<int>(midCur + 2), static_cast<int>(lab_crm_uut::s_net->menu.cursor[page]));

    // Close GCC menu and open on Classic port 4.
    setPadState(pads[0], 0u);
    stepLab(pads);
    setPadState(pads[0], game::kPadStart);
    stepLab(pads);
    CHECK(!lab_crm_uut::menuOpen());
    setPadState(pads[0], 0u);
    stepLab(pads);

    setPadState(pads[4], game::kPadStart | game::kPadClassicPlus);
    stepLab(pads);
    REQUIRE(lab_crm_uut::menuOpen());
    setPadState(pads[4], 0u);
    stepLab(pads);
    page = ui::currentPage(lab_crm_uut::s_net->menu);
    u8 ccCur0 = lab_crm_uut::s_net->menu.cursor[page];

    // Classic rAnalog = 56 must NOT fast-repeat (strictly below Classic 57 threshold).
    for (int f = 0; f <= ui::style::kRepeatFast; f++)
    {
        setPadState(pads[4], game::kPadDDown, 0, 0, 0, 0, 0u, 56u);
        stepLab(pads);
    }
    CHECK_EQ(static_cast<int>(ccCur0 + 1), static_cast<int>(lab_crm_uut::s_net->menu.cursor[page]));

    // Classic rAnalog = 57 MUST fast-repeat (2 steps across kRepeatFast + 1 frames).
    setPadState(pads[4], 0u);
    stepLab(pads);
    u8 ccCur1 = lab_crm_uut::s_net->menu.cursor[page];
    for (int f = 0; f <= ui::style::kRepeatFast; f++)
    {
        setPadState(pads[4], game::kPadDDown, 0, 0, 0, 0, 0u, 57u);
        stepLab(pads);
    }
    CHECK_EQ(static_cast<int>(ccCur1 + 2), static_cast<int>(lab_crm_uut::s_net->menu.cursor[page]));

    // Classic high-byte rAnalog = 200 MUST also fast-repeat (no signed-char wrap).
    setPadState(pads[4], 0u);
    stepLab(pads);
    u8 ccCur2 = lab_crm_uut::s_net->menu.cursor[page];
    for (int f = 0; f <= ui::style::kRepeatFast; f++)
    {
        setPadState(pads[4], game::kPadDUp, 0, 0, 0, 0, 0u, 200u);
        stepLab(pads);
    }
    CHECK_EQ(static_cast<int>(ccCur2 - 2), static_cast<int>(lab_crm_uut::s_net->menu.cursor[page]));

    // Close Classic menu.
    setPadState(pads[4], 0u);
    stepLab(pads);
    setPadState(pads[4], game::kPadStart | game::kPadClassicPlus);
    stepLab(pads);
    CHECK(!lab_crm_uut::menuOpen());

    // Part B: P+ Code Menu L+R+D-Down chord protection on GCC and Classic.
    main::settings().controls.dpadDown = main::kDownFrameAdvance;
    main::settings().general.frameAdvance = 0;
    for (int which = 0; which < 2; which++)
    {
        int port = which == 0 ? 0 : 4;
        // 1. allowCodeMenu == 1: L+R+D-Down yields to Code Menu (does NOT toggle FA, does NOT strip D-Down).
        main::settings().controls.allowCodeMenu = 1;
        setPadState(pads[port], game::kPadL | game::kPadR);
        stepLab(pads);
        setPadState(pads[port], game::kPadL | game::kPadR | game::kPadDDown);
        gfPadStatus fighterPad = pads[port];
        lab_crm_uut::onFighterPad(static_cast<u32>(port), &fighterPad);
        stepLab(pads);
        CHECK_EQ(0, static_cast<int>(main::settings().general.frameAdvance));
        CHECK((fighterPad.m_buttonsCurrentFrame.bits & game::kPadDDown) != 0u);
        CHECK((pads[port].m_buttonsCurrentFrame.bits & game::kPadDDown) != 0u);

        // 2. allowCodeMenu == 0: L+R+D-Down is NOT protected -> toggles FA and strips D-Down.
        main::settings().controls.allowCodeMenu = 0;
        setPadState(pads[port], game::kPadL | game::kPadR);
        stepLab(pads);
        setPadState(pads[port], game::kPadL | game::kPadR | game::kPadDDown);
        fighterPad = pads[port];
        lab_crm_uut::onFighterPad(static_cast<u32>(port), &fighterPad);
        stepLab(pads);
        CHECK_EQ(1, static_cast<int>(main::settings().general.frameAdvance));
        CHECK_EQ(0u, fighterPad.m_buttonsCurrentFrame.bits & game::kPadDDown);
        main::settings().general.frameAdvance = 0;
        setPadState(pads[port], 0u);
        stepLab(pads);
    }

    // Part C: Sideways Wiimote D-Pad aiming in Custom DI Picker.
    initPads(pads, 1u << 4, gfPadType::WIIMOTE);
    stepLab(pads);
    setPadState(pads[4], game::kPadStart);
    stepLab(pads);
    REQUIRE(lab_crm_uut::menuOpen());
    // Enter Custom DI Picker directly via menu state on CPU page (inline DI).
    main::settings().cpu.options.control = cpu::kControlLab;
    main::settings().cpu.options.tdi = cpu::kTdiCustom;
    lab_crm_uut::s_net->menu.category = 2; // CPU category
    lab_crm_uut::s_net->menu.railFocus = false;
    lab_crm_uut::s_net->menu.depth = 0;
    lab_crm_uut::s_net->menu.stack[0] = ui::pages::P_CPU;
    lab_crm_uut::s_net->menu.cursor[ui::pages::P_CPU] = 5; // Pick DI Angle row
    main::settings().cpuTables.customDiX = 0;
    main::settings().cpuTables.customDiY = 0;
    lab_crm_uut::s_net->st.diPickActive = true;
    lab_crm_uut::s_net->st.diPickSavedX = 0;
    lab_crm_uut::s_net->st.diPickSavedY = 0;

    // Aim cardinal Right on Sideways D-Pad, then Up-Right diagonal, then confirm with Sideways 2.
    setPadState(pads[4], 0u);
    stepLab(pads);
    setPadState(pads[4], game::kPadDRight);
    stepLab(pads);
    CHECK_EQ(100, static_cast<int>(main::settings().cpuTables.customDiX));
    CHECK_EQ(0, static_cast<int>(main::settings().cpuTables.customDiY));

    setPadState(pads[4], game::kPadDRight | game::kPadDUp);
    stepLab(pads);
    CHECK(main::settings().cpuTables.customDiX >= 70 && main::settings().cpuTables.customDiX <= 71);
    CHECK(main::settings().cpuTables.customDiY >= 70 && main::settings().cpuTables.customDiY <= 71);

    setPadState(pads[4], game::kPadDRight | game::kPadDUp | game::kPadA | game::kPadWii2);
    stepLab(pads);
    CHECK(!lab_crm_uut::s_net->st.diPickActive);
    s8 confirmedX = main::settings().cpuTables.customDiX;
    s8 confirmedY = main::settings().cpuTables.customDiY;
    CHECK(confirmedX >= 70 && confirmedY >= 70);

    // Re-enter picker, aim Left, then cancel with Sideways 1 -> restores confirmed angle.
    lab_crm_uut::s_net->st.diPickActive = true;
    lab_crm_uut::s_net->st.diPickSavedX = confirmedX;
    lab_crm_uut::s_net->st.diPickSavedY = confirmedY;
    setPadState(pads[4], game::kPadDLeft);
    stepLab(pads);
    CHECK_EQ(-100, static_cast<int>(main::settings().cpuTables.customDiX));
    setPadState(pads[4], game::kPadDLeft | game::kPadB | game::kPadWii1);
    stepLab(pads);
    CHECK(!lab_crm_uut::s_net->st.diPickActive);
    CHECK_EQ(static_cast<int>(confirmedX), static_cast<int>(main::settings().cpuTables.customDiX));
    CHECK_EQ(static_cast<int>(confirmedY), static_cast<int>(main::settings().cpuTables.customDiY));

    // Part D: openTrainingMenu() with out-of-range owner does not enter kStartInject.
    lab_crm_uut::s_net->st.owner = -1;
    lab_crm_uut::s_net->st.openStart = true;
    lab_crm_uut::openTrainingMenu();
    CHECK_EQ(0, static_cast<int>(lab_crm_uut::s_net->st.startState));

    teardownCrmLab();
}

TEST(controller_remap, frame_advance_chords_and_custom_remaps_all_four_controllers)
{
    setupCrmLab();
    gfPadStatus pads[iface::kPadCount];
    main::settings().general.frameAdvance = 1;

    static const u32 kTypes[4] = {
        game::kPadTypeGcc, game::kPadTypeClassic, game::kPadTypeWiimote, game::kPadTypeNunchuk
    };
    static const int kPortOf[4] = {0, 4, 5, 6};

    // Sweep every controller x every Advance button (L, Z, X, Y, R) and Decrement button (Z, L, R, X, Y).
    for (int ci = 0; ci < 4; ci++)
    {
        u32 ct = kTypes[ci];
        int port = kPortOf[ci];
        initPads(pads, 1u << port, ct);
        stepLab(pads);

        for (u8 adv = 0; adv < main::kAdvanceButtonCount; adv++)
        {
            main::settings().controls.advanceButton = adv;
            main::settings().controls.decrementButton = 0; // None
            u32 faMask = game::faButtonBits(ct, adv, false);

            // Simulate custom-remapped fighter pressing FA button + A simultaneously (e.g., L=Jump, X=Special, Z=Shield)
            // plus pulled analog triggers on GC/Classic.
            gfPadStatus fp = pads[port];
            u32 combined = faMask | game::kPadA;
            setPadState(fp, combined, 0, 0, 0, 0, 120u, 140u);
            lab_crm_uut::onFighterPad(static_cast<u32>(port), &fp);

            // Bound FA button must be stripped before ipPadConfig::getPadInput so custom remaps never fire;
            // unrelated simultaneously held buttons (A) must survive intact!
            CHECK_EQ(0u, fp.m_buttonsCurrentFrame.bits & faMask);
            CHECK_EQ(0u, fp.m_buttonsPressedThisFrame.bits & faMask);
            CHECK((fp.m_buttonsCurrentFrame.bits & game::kPadA) != 0u);

            // On GCC and Classic, L/R bound to FA must ALSO zero analog trigger byte so P+ light-press
            // digital remaps (45/57) and light-shield never leak!
            if (game::hasAnalogTriggers(ct))
            {
                if ((faMask & game::kPadL) != 0u)
                {
                    CHECK_EQ(0u, static_cast<u8>(fp.m_lTriggerAnalog));
                    CHECK_EQ(140u, static_cast<u8>(fp.m_rTriggerAnalog));
                }
                else if ((faMask & game::kPadR) != 0u)
                {
                    CHECK_EQ(120u, static_cast<u8>(fp.m_lTriggerAnalog));
                    CHECK_EQ(0u, static_cast<u8>(fp.m_rTriggerAnalog));
                }
                else
                {
                    CHECK_EQ(120u, static_cast<u8>(fp.m_lTriggerAnalog));
                    CHECK_EQ(140u, static_cast<u8>(fp.m_rTriggerAnalog));
                }
            }
        }

        // Verify Start during Frame Advance opens Lab menu on port, Start -> pauseLab
        // stays inside General Lab (no accidental Brawl Training jump), and invoking the
        // Left-Rail Brawl Training action (openTrainingMenu()) enters kStartInject and
        // injects the controller-specific Start/+ bits cleanly onto both pad passes.
        main::settings().controls.advanceButton = 0;
        u32 startBits = game::inMatchPad(ct).start;
        u32 pauseLabBits = game::inMatchPad(ct).pauseLab;
        setPadState(pads[port], 0u);
        stepLab(pads);
        setPadState(pads[port], startBits);
        stepLab(pads);
        CHECK(lab_crm_uut::s_net->st.open);
        CHECK_EQ(static_cast<int>(port), static_cast<int>(lab_crm_uut::s_net->st.owner));
        // Release Start, press pauseLab: General Lab ignores Z when Start-opened.
        setPadState(pads[port], 0u);
        stepLab(pads);
        setPadState(pads[port], pauseLabBits);
        stepLab(pads);
        CHECK(lab_crm_uut::s_net->st.open);
        CHECK_EQ(0, static_cast<int>(lab_crm_uut::s_net->st.startState));
        // Release pauseLab, then trigger Brawl Training row -> kStartInject injects
        // Start/+ onto BOTH system and game pad passes on the next frame.
        setPadState(pads[port], 0u);
        stepLab(pads);
        lab_crm_uut::openTrainingMenu();
        CHECK(!lab_crm_uut::s_net->st.open);
        CHECK_EQ(static_cast<int>(port), static_cast<int>(lab_crm_uut::s_net->st.startPort));
        CHECK(lab_crm_uut::s_net->st.startState != 0);
        gfPadStatus sysCheck[iface::kPadCount];
        memcpy(sysCheck, pads, sizeof(sysCheck));
        lab_crm_uut::onPads(iface::kPadsSystem, sysCheck);
        CHECK_EQ(startBits, sysCheck[port].m_buttonsPressedThisFrame.bits & startBits);
        lab_crm_uut::onPads(iface::kPadsGame, pads);
        CHECK_EQ(startBits, pads[port].m_buttonsPressedThisFrame.bits & startBits);
        // Reset startState cleanly before next controller.
        host::fakes::match().paused = true;
        stepLab(pads);
        host::fakes::match().paused = false;
        setPadState(pads[port], 0u);
        stepLab(pads);
    }

    teardownCrmLab();
}

TEST(controller_remap, dpad_suppression_remaps_taunts_and_drill_dup_flag)
{
    setupCrmLab();
    gfPadStatus pads[iface::kPadCount];
    main::settings().controls.dpadUp = main::kUpNone;
    main::settings().controls.dpadDown = main::kDownFrameAdvance;
    main::settings().general.frameAdvance = 0;

    // 1. GCC / Classic / Nunchuk: bound D-Pad directions + drill flags (4=LR, 16=Down, 64=L+D-Up mode cycle)
    //    are stripped on fighterPad, while face buttons remapped to Taunt/Footstool (X, Y, Z) are preserved!
    s_crmDrillFlags = 4u | 16u | 64u;
    static const u32 kNonSideways[3] = {game::kPadTypeGcc, game::kPadTypeClassic, game::kPadTypeNunchuk};
    static const int kPortsNon[3] = {0, 4, 5};
    for (int i = 0; i < 3; i++)
    {
        int port = kPortsNon[i];
        initPads(pads, 1u << port, kNonSideways[i]);
        stepLab(pads);

        // Only drillFlags & 64u (with dpadUp = Taunt) should still suppress D-Up during L+D-Up drill cycle.
        main::settings().controls.dpadUp = main::kUpTaunt;
        gfPadStatus fp = pads[port];
        u32 held = game::kPadDUp | game::kPadDDown | game::kPadDLeft | game::kPadDRight
                   | game::kPadX | game::kPadY | game::kPadZ;
        setPadState(fp, held);
        lab_crm_uut::onFighterPad(static_cast<u32>(port), &fp);

        CHECK_EQ(0u, fp.m_buttonsCurrentFrame.bits & (game::kPadDUp | game::kPadDDown | game::kPadDLeft | game::kPadDRight));
        CHECK_EQ(static_cast<u32>(game::kPadX | game::kPadY | game::kPadZ),
                 fp.m_buttonsCurrentFrame.bits & (game::kPadX | game::kPadY | game::kPadZ));
    }

    // Without drillFlags & 64u and with dpadUp = Taunt, D-Up reaches the fighter cleanly.
    s_crmDrillFlags = 0u;
    main::settings().controls.dpadUp = main::kUpTaunt;
    initPads(pads, 1u << 0, game::kPadTypeGcc);
    stepLab(pads);
    {
        gfPadStatus fp = pads[0];
        setPadState(fp, game::kPadDUp);
        lab_crm_uut::onFighterPad(0u, &fp);
        CHECK((fp.m_buttonsCurrentFrame.bits & game::kPadDUp) != 0u);
    }

    // 2. Sideways Wiimote: bare D-Pad movement is NEVER stripped even when all D-Pad hotkeys + drill flags are active;
    //    holding `-` + D-Up (with drillFlags & 64u) strips BOTH D-Up and `-` on fighterPad!
    s_crmDrillFlags = 4u | 16u | 64u;
    main::settings().controls.dpadUp = main::kUpNone;
    initPads(pads, 1u << 4, game::kPadTypeWiimote);
    stepLab(pads);
    {
        gfPadStatus bare = pads[4];
        setPadState(bare, game::kPadDUp | game::kPadDLeft | game::kPadDDown | game::kPadDRight);
        lab_crm_uut::onFighterPad(4u, &bare);
        CHECK_EQ(static_cast<u32>(game::kPadDUp | game::kPadDLeft | game::kPadDDown | game::kPadDRight),
                 bare.m_buttonsCurrentFrame.bits & 0xFu);

        gfPadStatus chord = pads[4];
        setPadState(chord, game::kPadWiiMinus | game::kPadDUp);
        lab_crm_uut::onFighterPad(4u, &chord);
        CHECK_EQ(0u, chord.m_buttonsCurrentFrame.bits & game::kPadDUp);
        CHECK_EQ(0u, chord.m_buttonsCurrentFrame.bits & game::kPadWiiMinus);
    }

    // 3. Direct helper verification: shouldStripWiiAppeal only triggers on Sideways `-` with allowMinus.
    CHECK(game::shouldStripWiiAppeal(game::kPadTypeWiimote, game::kPadWiiMinus, true));
    CHECK(!game::shouldStripWiiAppeal(game::kPadTypeWiimote, game::kPadWiiMinus, false));
    CHECK(!game::shouldStripWiiAppeal(game::kPadTypeGcc, game::kPadWiiMinus, true));
    CHECK(!game::shouldStripWiiAppeal(game::kPadTypeClassic, game::kPadWiiMinus, true));
    CHECK(!game::shouldStripWiiAppeal(game::kPadTypeNunchuk, game::kPadWiiMinus, true));

    teardownCrmLab();
}

TEST(controller_remap, hot_unplug_reconnect_and_attachment_swap_matrix)
{
    setupCrmLab();
    gfPadStatus pads[iface::kPadCount];

    // Part A: Lab menu owner disconnects mid-R-hold (nextCatHold > 0) and mid-repeat ->
    //         reconnects -> NO phantom next-category tab switch and repeat cleanly reset!
    initPads(pads, 1u << 4, gfPadType::WII_CLASSIC);
    main::settings().controls.menuStyle = main::kMenuStyleTabs;
    stepLab(pads);
    setPadState(pads[4], game::kPadStart | game::kPadClassicPlus);
    stepLab(pads);
    REQUIRE(lab_crm_uut::menuOpen());
    u8 origCat = lab_crm_uut::s_net->menu.category;

    // Hold R (nextCat) for 2 frames without pressing any direction -> nextCatHold becomes 2.
    // Re-apply pad state each frame because stepLab hides buttons in-place while menu is open.
    setPadState(pads[4], 0u);
    stepLab(pads);
    setPadState(pads[4], game::kPadR);
    stepLab(pads);
    setPadState(pads[4], game::kPadR);
    stepLab(pads);
    CHECK(lab_crm_uut::s_net->st.nextCatHold >= 2);

    // Hot-unplug Classic controller mid-R-hold!
    pads[4].m_error = static_cast<s8>(gfPadError::NO_CONTROLLER);
    setPadState(pads[4], 0u);
    stepLab(pads);
    CHECK_EQ(0, static_cast<int>(lab_crm_uut::s_net->st.nextCatHold));
    CHECK_EQ(static_cast<int>(origCat), static_cast<int>(lab_crm_uut::s_net->menu.category));

    // Reconnect Classic controller with R already released -> must NOT fire deferred R-release tab switch!
    pads[4].m_error = static_cast<s8>(gfPadError::NONE);
    pads[4].m_controllerType = gfPadType::WII_CLASSIC;
    setPadState(pads[4], 0u);
    stepLab(pads);
    CHECK_EQ(static_cast<int>(origCat), static_cast<int>(lab_crm_uut::s_net->menu.category));

    // Hot-swap attachment Classic -> Nunchuk while holding C+Z: no phantom pressed edges on swap frame.
    pads[4].m_controllerType = gfPadType::NUNCHUK;
    setPadState(pads[4], game::kPadA | game::kPadNunchukC | game::kPadZ);
    stepLab(pads);
    CHECK_EQ(0u, lab_crm_uut::s_net->st.sys[4].pressed);
    CHECK_EQ(static_cast<int>(origCat), static_cast<int>(lab_crm_uut::s_net->menu.category));

    // Close menu and verify Frame Advance hot-unplug + reconnect with FA button already held.
    setPadState(pads[4], 0u);
    stepLab(pads);
    setPadState(pads[4], game::kPadStart);
    stepLab(pads);
    CHECK(!lab_crm_uut::menuOpen());

    main::settings().general.frameAdvance = 1;
    main::settings().controls.advanceButton = 0; // L -> Nunchuk 1
    setPadState(pads[4], 0u);
    stepLab(pads);
    setPadState(pads[4], game::kPadWii1);
    stepLab(pads);
    CHECK(lab_crm_uut::s_net->st.hold >= 1);

    // Unplug mid-FA hold -> hold drops to 0 immediately.
    pads[4].m_error = static_cast<s8>(gfPadError::NO_CONTROLLER);
    stepLab(pads);
    CHECK_EQ(0, static_cast<int>(lab_crm_uut::s_net->st.hold));

    // Reconnect with FA button STILL held -> pressed == 0 on reconnect frame (no phantom edge!).
    pads[4].m_error = static_cast<s8>(gfPadError::NONE);
    pads[4].m_controllerType = gfPadType::NUNCHUK;
    setPadState(pads[4], game::kPadWii1);
    stepLab(pads);
    CHECK_EQ(0u, lab_crm_uut::s_net->st.sys[4].pressed);
    CHECK_EQ(0u, lab_crm_uut::s_net->st.game[4].pressed);

    teardownCrmLab();

    // Part B: input_display.cpp hot-unplug clears stale buttons, sticks, triggers, and connected flag.
    initPads(pads, (1u << 0) | (1u << 4), gfPadType::WII_CLASSIC);
    setPadState(pads[0], game::kPadA | game::kPadR, 80, -60, 50, 70, 90u, 150u);
    setPadState(pads[4], game::kPadB | game::kPadClassicZL, -90, 40, -80, 30, 120u, 190u);
    disp_crm_uut::inputCapture(pads);

    display::ViewerPad vp0, vp4;
    CHECK(disp_crm_uut::inputViewerPad(0, vp0));
    CHECK_EQ(1, static_cast<int>(vp0.connected));
    CHECK_EQ(static_cast<u32>(game::kPadA | game::kPadR), vp0.buttons);
    CHECK_EQ(80, static_cast<int>(vp0.sx));
    CHECK_EQ(150u, static_cast<u32>(vp0.rTrig));

    CHECK(disp_crm_uut::inputViewerPad(4, vp4));
    CHECK_EQ(1, static_cast<int>(vp4.connected));
    CHECK_EQ(static_cast<u32>(game::kPadB | game::kPadClassicZL), vp4.buttons);
    CHECK_EQ(-90, static_cast<int>(vp4.sx));
    CHECK_EQ(190u, static_cast<u32>(vp4.rTrig));

    // Unplug port 0 (NO_CONTROLLER) and mark port 4 unidentified (m_error=NONE, m_controllerType=0).
    pads[0].m_error = static_cast<s8>(gfPadError::NO_CONTROLLER);
    pads[4].m_error = static_cast<s8>(gfPadError::NONE);
    pads[4].m_controllerType = gfPadType::GCC; // unidentified Wii port!
    disp_crm_uut::inputCapture(pads);

    CHECK(disp_crm_uut::inputViewerPad(0, vp0));
    CHECK_EQ(0, static_cast<int>(vp0.connected));
    CHECK_EQ(0u, vp0.buttons);
    CHECK_EQ(0, static_cast<int>(vp0.sx));
    CHECK_EQ(0, static_cast<int>(vp0.sy));
    CHECK_EQ(0, static_cast<int>(vp0.cx));
    CHECK_EQ(0, static_cast<int>(vp0.cy));
    CHECK_EQ(0u, static_cast<u32>(vp0.lTrig));
    CHECK_EQ(0u, static_cast<u32>(vp0.rTrig));

    CHECK(disp_crm_uut::inputViewerPad(4, vp4));
    CHECK_EQ(0, static_cast<int>(vp4.connected));
    CHECK_EQ(0u, vp4.buttons);
    CHECK_EQ(0, static_cast<int>(vp4.sx));
    CHECK_EQ(0u, static_cast<u32>(vp4.rTrig));

    s8 rawStick[4] = {1, 1, 1, 1};
    u8 rawType = 99;
    CHECK(disp_crm_uut::inputStickWithType(4, rawStick, &rawType));
    CHECK_EQ(0, static_cast<int>(rawStick[0]));
    CHECK_EQ(0, static_cast<int>(rawStick[1]));
    CHECK_EQ(0, static_cast<int>(rawStick[2]));
    CHECK_EQ(0, static_cast<int>(rawStick[3]));

    // Part C: display.cpp slow-mo latch suppresses phantom pressed edge on hot-reconnect.
    initPads(pads, 1u << 4, gfPadType::WII_CLASSIC);
    *reinterpret_cast<u16*>(g_gfApplication->raw + 0xF8) = 30; // slow-mo (< 60 fps)
    display::attach();
    display::systemPads(pads); // pass 1: connected neutral

    // Disconnect port 4.
    pads[4].m_error = static_cast<s8>(gfPadError::NO_CONTROLLER);
    display::systemPads(pads);

    // Reconnect port 4 with A already held (m_buttonsPressedThisFrame == 0): must NOT synthesize phantom A press!
    pads[4].m_error = static_cast<s8>(gfPadError::NONE);
    pads[4].m_controllerType = gfPadType::WII_CLASSIC;
    pads[4].m_buttonsCurrentFrame.bits = game::kPadA;
    pads[4].m_buttonsPressedThisFrame.bits = 0u;
    display::systemPads(pads);
    CHECK_EQ(0u, pads[4].m_buttonsPressedThisFrame.bits & game::kPadA);

    // Next frame: release A, then press B cleanly -> B IS latched on slow-mo!
    pads[4].m_buttonsCurrentFrame.bits = 0u;
    pads[4].m_buttonsPressedThisFrame.bits = 0u;
    display::systemPads(pads);
    pads[4].m_buttonsCurrentFrame.bits = game::kPadB;
    pads[4].m_buttonsPressedThisFrame.bits = 0u;
    display::systemPads(pads);
    CHECK_EQ(static_cast<u32>(game::kPadB), pads[4].m_buttonsPressedThisFrame.bits & game::kPadB);

    display::detach();
    *reinterpret_cast<u16*>(g_gfApplication->raw + 0xF8) = 60;
}

TEST(controller_remap, input_viewer_all_controllers_and_all_nametag_remaps)
{
    using namespace extra;

    // 1. Trigger fill parity: GCC /150 vs Classic /190.
    CHECK(nearF(0.0f, viewerTriggerFill(0u, false, kViewerGcc), 0.001f));
    CHECK(nearF(0.30f, viewerTriggerFill(45u, false, kViewerGcc), 0.005f));
    CHECK(nearF(1.0f, viewerTriggerFill(150u, false, kViewerGcc), 0.001f));
    CHECK(nearF(1.0f, viewerTriggerFill(255u, false, kViewerGcc), 0.001f));
    CHECK(nearF(1.0f, viewerTriggerFill(0u, true, kViewerGcc), 0.001f));

    CHECK(nearF(0.0f, viewerTriggerFill(0u, false, kViewerClassic), 0.001f));
    CHECK(nearF(45.0f / 190.0f, viewerTriggerFill(45u, false, kViewerClassic), 0.005f));
    CHECK(nearF(0.30f, viewerTriggerFill(57u, false, kViewerClassic), 0.005f));
    CHECK(nearF(1.0f, viewerTriggerFill(190u, false, kViewerClassic), 0.001f));
    CHECK(nearF(1.0f, viewerTriggerFill(255u, false, kViewerClassic), 0.001f));

    // 2. Classic -> canonical GCC analog normalization.
    CHECK_EQ(0u, static_cast<u32>(viewerNormalizeAnalogToGcc(0u, kViewerClassic)));
    CHECK_EQ(45u, static_cast<u32>(viewerNormalizeAnalogToGcc(57u, kViewerClassic)));
    CHECK_EQ(75u, static_cast<u32>(viewerNormalizeAnalogToGcc(95u, kViewerClassic)));
    CHECK_EQ(150u, static_cast<u32>(viewerNormalizeAnalogToGcc(190u, kViewerClassic)));
    CHECK_EQ(150u, static_cast<u32>(viewerNormalizeAnalogToGcc(255u, kViewerClassic)));
    CHECK_EQ(45u, static_cast<u32>(viewerNormalizeAnalogToGcc(45u, kViewerGcc)));
    CHECK_EQ(150u, static_cast<u32>(viewerNormalizeAnalogToGcc(200u, kViewerGcc)));
    CHECK_EQ(0u, static_cast<u32>(viewerNormalizeAnalogToGcc(255u, kViewerWiimote)));
    CHECK_EQ(0u, static_cast<u32>(viewerNormalizeAnalogToGcc(255u, kViewerNunchuk)));

    display::ViewerPad raw, out;
    enum {
        kActAttack = 0x0001u,
        kActSpecial = 0x0002u,
        kActJump = 0x0004u,
        kActGuard = 0x0008u,
        kActGrab = 0x0009u,
        kActCStick = 0x0100u,
        kActAppealHi = 0x0400u,
        kActAppealS = 0x0800u,
        kActAppealLw = 0x1000u,
        kActFlickJump = 0x8000u
    };

    // 3. GCC + Tap Jump Off vs Tap Jump On: stick up (with or without FlickJump 0x8000) shows
    //    stickY=+100 without falsely lighting Jump (X/Y).
    memset(&raw, 0, sizeof(raw));
    raw.controllerType = kViewerGcc;
    raw.connected = 1;
    raw.sy = 100;
    viewerActionInputToPad(0u, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, &raw, out);
    CHECK_EQ(100, static_cast<int>(out.sy));
    CHECK_EQ(0u, out.buttons & (game::kPadX | game::kPadY));
    viewerActionInputToPad(kActFlickJump, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, &raw, out);
    CHECK_EQ(100, static_cast<int>(out.sy));
    CHECK_EQ(0u, out.buttons & (game::kPadX | game::kPadY));

    // 4. GCC + L=Jump / Z=Shield + resting finger on L (lTrig=60, lr=0 because P+ zeros LA-Float[36]
    //    for non-shield L): Z Shield lights canonical digital Shield (kPadL + lTrig=150) cleanly, and
    //    resting finger on remapped L does NOT leak a spurious partial analog bar when released!
    memset(&raw, 0, sizeof(raw));
    raw.controllerType = kViewerGcc;
    raw.connected = 1;
    raw.buttons = game::kPadZ;
    raw.lTrig = 60u; // resting finger on remapped L=Jump
    viewerActionInputToPad(kActGuard, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &raw, out);
    CHECK_EQ(150u, static_cast<u32>(out.lTrig));
    CHECK_EQ(0u, static_cast<u32>(out.rTrig));
    CHECK((out.buttons & game::kPadL) != 0u);
    CHECK_EQ(0u, out.buttons & game::kPadR);
    // Resting finger on remapped L with NO Guard active: must stay 0 (no false light-shield!).
    raw.buttons = 0u;
    viewerActionInputToPad(0u, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &raw, out);
    CHECK_EQ(0u, static_cast<u32>(out.lTrig));
    CHECK_EQ(0u, out.buttons);

    // 5. GCC + L=Jump pressed digitally (lTrig=180, lr=0, act=Jump): lights canonical Y Jump, zero L trigger!
    memset(&raw, 0, sizeof(raw));
    raw.controllerType = kViewerGcc;
    raw.connected = 1;
    raw.buttons = game::kPadL;
    raw.lTrig = 180u;
    viewerActionInputToPad(kActJump, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &raw, out);
    CHECK((out.buttons & game::kPadY) != 0u);
    CHECK_EQ(0u, out.buttons & (game::kPadL | game::kPadR));
    CHECK_EQ(0u, static_cast<u32>(out.lTrig));

    // 6. GCC + X=Special, Y=Grab, Z=Taunt remaps in Actions Mode.
    memset(&raw, 0, sizeof(raw));
    raw.controllerType = kViewerGcc;
    raw.connected = 1;
    raw.buttons = game::kPadX;
    viewerActionInputToPad(kActSpecial, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &raw, out);
    CHECK_EQ(static_cast<u32>(game::kPadB), out.buttons);

    raw.buttons = game::kPadY;
    viewerActionInputToPad(kActGrab, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &raw, out);
    CHECK_EQ(static_cast<u32>(game::kPadZ), out.buttons);

    raw.buttons = game::kPadZ;
    viewerActionInputToPad(kActAppealHi, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &raw, out);
    CHECK_EQ(static_cast<u32>(game::kPadDUp), out.buttons);

    // 7. GCC + C-Stick Tilt/Special/Grab/Jump: raw C-Stick preserved, synthetic face button stripped
    //    when no physical face button is held; physical A + C-Stick keeps A lit!
    memset(&raw, 0, sizeof(raw));
    raw.controllerType = kViewerGcc;
    raw.connected = 1;
    raw.cx = 90;
    viewerActionInputToPad(kActCStick | kActAttack, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &raw, out);
    CHECK_EQ(90, static_cast<int>(out.cx));
    CHECK_EQ(0u, out.buttons & game::kPadA);

    viewerActionInputToPad(kActCStick | kActSpecial, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &raw, out);
    CHECK_EQ(90, static_cast<int>(out.cx));
    CHECK_EQ(0u, out.buttons & game::kPadB);

    viewerActionInputToPad(kActCStick | kActGrab, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &raw, out);
    CHECK_EQ(90, static_cast<int>(out.cx));
    CHECK_EQ(0u, out.buttons & game::kPadZ);

    viewerActionInputToPad(kActCStick | kActJump, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &raw, out);
    CHECK_EQ(90, static_cast<int>(out.cx));
    CHECK_EQ(0u, out.buttons & (game::kPadX | game::kPadY));

    raw.buttons = game::kPadA;
    viewerActionInputToPad(kActCStick | kActAttack, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &raw, out);
    CHECK_EQ(90, static_cast<int>(out.cx));
    CHECK((out.buttons & game::kPadA) != 0u);

    // 8. Classic Controller in Actions Mode:
    //    8a. Soft light-shield at 57 (lr=0.30f) -> normalized lTrig = 45, no digital click.
    memset(&raw, 0, sizeof(raw));
    raw.controllerType = kViewerClassic;
    raw.connected = 1;
    raw.lTrig = 57u;
    viewerActionInputToPad(kActGuard, 57.0f / 190.0f, 0.0f, 0.0f, 0.0f, 0.0f, &raw, out);
    CHECK_EQ(45u, static_cast<u32>(out.lTrig));
    CHECK_EQ(0u, static_cast<u32>(out.rTrig));
    CHECK_EQ(0u, out.buttons & (game::kPadL | game::kPadR));

    //    8b. Classic R+A Shield-Grab (raw.buttons = kPadR | kPadA, act = Attack | Guard) -> keeps R + A, not Z!
    memset(&raw, 0, sizeof(raw));
    raw.controllerType = kViewerClassic;
    raw.connected = 1;
    raw.buttons = game::kPadR | game::kPadA;
    raw.rTrig = 190u;
    viewerActionInputToPad(kActAttack | kActGuard, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &raw, out);
    CHECK((out.buttons & game::kPadR) != 0u);
    CHECK((out.buttons & game::kPadA) != 0u);
    CHECK_EQ(0u, out.buttons & game::kPadZ);
    CHECK_EQ(150u, static_cast<u32>(out.rTrig));

    //    8c. Classic C-Stick preserved and Classic X jump preserved.
    memset(&raw, 0, sizeof(raw));
    raw.controllerType = kViewerClassic;
    raw.connected = 1;
    raw.cx = -85;
    raw.cy = 40;
    raw.buttons = game::kPadX;
    viewerActionInputToPad(kActJump, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &raw, out);
    CHECK_EQ(-85, static_cast<int>(out.cx));
    CHECK_EQ(40, static_cast<int>(out.cy));
    CHECK((out.buttons & game::kPadX) != 0u);
    CHECK_EQ(0u, out.buttons & game::kPadY);

    //    8d. Classic ZL remapped to Shield (digital only, lr=0, lTrig=0, rTrig=0) -> lights canonical L + lTrig=150.
    memset(&raw, 0, sizeof(raw));
    raw.controllerType = kViewerClassic;
    raw.connected = 1;
    raw.buttons = game::kPadZ | game::kPadClassicZL;
    viewerActionInputToPad(kActGuard, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &raw, out);
    CHECK((out.buttons & game::kPadL) != 0u);
    CHECK_EQ(150u, static_cast<u32>(out.lTrig));

    // 9. Nunchuk and Sideways Wiimote in Actions Mode: engine stick & actions map to canonical GCC layout,
    //    and non-analog raw trigger bytes never leak.
    memset(&raw, 0, sizeof(raw));
    raw.controllerType = kViewerWiimote;
    raw.connected = 1;
    raw.lTrig = 255u;
    raw.rTrig = 255u;
    viewerActionInputToPad(kActAttack | kActGuard, 0.0f, -0.75f, 0.50f, 0.0f, 0.0f, &raw, out);
    CHECK_EQ(kViewerGcc, out.controllerType);
    CHECK_EQ(-60, static_cast<int>(out.sx));
    CHECK_EQ(40, static_cast<int>(out.sy));
    CHECK((out.buttons & game::kPadZ) != 0u); // Attack + Guard without physical A+L/R -> canonical Grab (Z)
    CHECK_EQ(0u, static_cast<u32>(out.lTrig));
    CHECK_EQ(0u, static_cast<u32>(out.rTrig));

    viewerActionInputToPad(kActGuard, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &raw, out);
    CHECK((out.buttons & game::kPadL) != 0u);
    CHECK_EQ(150u, static_cast<u32>(out.lTrig));
    CHECK_EQ(0u, static_cast<u32>(out.rTrig));

    memset(&raw, 0, sizeof(raw));
    raw.controllerType = kViewerNunchuk;
    raw.connected = 1;
    viewerActionInputToPad(kActSpecial | kActJump | kActAppealS | kActAppealLw, 0.0f, 0.0f, -1.0f, 0.0f, 0.0f,
                           &raw, out);
    CHECK_EQ(0, static_cast<int>(out.sx));
    CHECK_EQ(-80, static_cast<int>(out.sy));
    CHECK((out.buttons & game::kPadB) != 0u);
    CHECK((out.buttons & game::kPadY) != 0u);
    CHECK((out.buttons & game::kPadDRight) != 0u);
    CHECK((out.buttons & game::kPadDDown) != 0u);
}

TEST(controller_remap, cstick_config_info_display_ports_and_training_controller)
{
    using namespace extra;

    // Part A: di_cstick_core.h ipPadConfig parsing across all Brawl/P+ C-Stick nametag modes on GCC & Classic.
    u8 cfg[0x1C0];
    memset(cfg, 0, sizeof(cfg));
    struct ModeCase {
        u8 rawCode;
        u8 expected;
    };
    static const ModeCase kModes[] = {
        {0x00, kCStickAttack},      // Attack
        {0x01, kCStickSpecial},     // Special
        {0x02, kCStickJump},        // Jump
        {0x03, kCStickShield},      // Shield
        {0x04, kCStickGrab},        // Grab
        {0x05, kCStickSmash},       // Smash
        {0x0A, kCStickTaunt},       // Taunt
        {0x0B, kCStickSmashCharge}, // P+ Smash Charge
        {0x0C, kCStickTilt}         // P+ Tilt
    };
    for (int i = 0; i < static_cast<int>(sizeof(kModes) / sizeof(kModes[0])); i++)
    {
        // GCC port 2 -> offset 2 * 0x0C + 0x08 = 0x20.
        cfg[2 * 0x0C + 0x08] = kModes[i].rawCode;
        CHECK_EQ(static_cast<int>(kModes[i].expected),
                 static_cast<int>(cstickModeFromConfig(cfg, 2, kPadGcc)));

        // Classic port 6 (wii idx 2) -> offset 0x4D + 2 * 0x21 = 0x8F.
        cfg[0x4D + 2 * 0x21] = kModes[i].rawCode;
        CHECK_EQ(static_cast<int>(kModes[i].expected),
                 static_cast<int>(cstickModeFromConfig(cfg, 6, kPadClassic)));
    }
    // Sideways Wiimote and Nunchuk have no C-Stick.
    CHECK_EQ(static_cast<int>(kCStickNone), static_cast<int>(cstickModeFromConfig(cfg, 4, kPadWiimote)));
    CHECK_EQ(static_cast<int>(kCStickNone), static_cast<int>(cstickModeFromConfig(cfg, 4, kPadNunchuk)));

    // cstickWasActiveFromConfig checks state[3] for Smash and (state[0] & 1) for Tilt/Attack/Special/etc.
    cfg[0x15A + 6 * 6 + 3] = 1;
    CHECK(cstickWasActiveFromConfig(cfg, 6, kCStickSmash));
    cfg[0x15A + 6 * 6 + 3] = 0;
    CHECK(!cstickWasActiveFromConfig(cfg, 6, kCStickSmash));
    cfg[0x15A + 6 * 6 + 0] = 1;
    CHECK(cstickWasActiveFromConfig(cfg, 6, kCStickTilt));
    cfg[0x15A + 6 * 6 + 0] = 0;
    CHECK(!cstickWasActiveFromConfig(cfg, 6, kCStickTilt));

    // Part B: info_display.cpp port resolution (GCC port 2, Wii Classic port 4, disconnected port)
    //         and P+ LA-Float[36..37] reading in kInfoEngineTrigger.
    host::fakes::reset();
    main::loadSettings(host::fakes::block());
    main::resetSettings();
    host::fakes::setInfoFindFighters(true);
    memset(g_gfPadSystem, 0, sizeof(gfPadSystem));

    host::fakes::FakeFighter& p1 = host::fakes::addFighter();
    p1.isCpu = false;
    p1.tracked->playerNo = 0;
    p1.controller->m_lr = 0.0f; // Brawl IpHuman never populates m_lr!
    p1.work->setFloat(57.0f / 190.0f, 0x11000024u); // P+ LA-Float[36] = 0.300f (Classic 57/190)
    p1.work->setFloat(0.0f, 0x11000025u);

    main::InfoSettings& info = main::settings().info[main::kSideHuman];
    info.rows[0] = ui::kInfoSystemLStick;
    info.rows[1] = ui::kInfoSystemCStick;
    info.rows[2] = ui::kInfoSystemTrigger;
    info.rows[3] = ui::kInfoEngineTrigger;
    for (int r = 4; r < main::kInfoRows; r++)
    {
        info.rows[r] = ui::kInfoNone;
    }

    // 1. P1 on GCC port 2 (not port 0!): port 0 has zeros, port 2 has real sticks/triggers.
    host::fakes::setPlayerPort(0, 2);
    g_gfPadSystem->m_gameGcnPads[2].m_error = static_cast<s8>(gfPadError::NONE);
    g_gfPadSystem->m_gameGcnPads[2].m_controllerType = gfPadType::GCC;
    g_gfPadSystem->m_gameGcnPads[2].m_stickX = 100;
    g_gfPadSystem->m_gameGcnPads[2].m_stickY = 0;
    g_gfPadSystem->m_gameGcnPads[2].m_subStickX = 0;
    g_gfPadSystem->m_gameGcnPads[2].m_subStickY = 85;
    g_gfPadSystem->m_gameGcnPads[2].m_lTriggerAnalog = static_cast<char>(150u);
    g_gfPadSystem->m_gameGcnPads[2].m_rTriggerAnalog = static_cast<char>(0u);

    gfx::setWidescreen(false);
    gfx::forgetWidths();
    host::canvas::clear();
    ui::drawInfo();
    CHECK(canvasHasSub("Stick (Raw): (+1.0000,+0.0000)"));
    CHECK(canvasHasSub("C-Stick (Raw): (+0.0000,+1.0000)"));
    CHECK(canvasHasSub("Trig (Raw): (+0.59,+0.00)"));
    CHECK(canvasHasSub("Trig (Game): (+0.300)"));

    // 2. P1 on Wii Classic port 4 -> reads m_gameWiiPads[0]!
    host::fakes::setPlayerPort(0, 4);
    g_gfPadSystem->m_gameWiiPads[0].m_error = static_cast<s8>(gfPadError::NONE);
    g_gfPadSystem->m_gameWiiPads[0].m_controllerType = gfPadType::WII_CLASSIC;
    g_gfPadSystem->m_gameWiiPads[0].m_stickX = -100;
    g_gfPadSystem->m_gameWiiPads[0].m_stickY = 0;
    g_gfPadSystem->m_gameWiiPads[0].m_rTriggerAnalog = static_cast<char>(190u);
    p1.work->setFloat(0.0f, 0x11000024u);
    p1.work->setFloat(1.0f, 0x11000025u); // R full press -> 1.000f

    host::canvas::clear();
    ui::drawInfo();
    CHECK(canvasHasSub("Stick (Raw): (-1.0000,+0.0000)"));
    CHECK(canvasHasSub("Trig (Raw): (+0.00,+0.75)"));
    CHECK(canvasHasSub("Trig (Game): (+1.000)"));

    // 3. Hot-unplugged Wii port 4 -> raw pad rows draw blank (no stale values!), Trig (Game) draws +0.000.
    g_gfPadSystem->m_gameWiiPads[0].m_error = static_cast<s8>(gfPadError::NO_CONTROLLER);
    p1.work->setFloat(0.0f, 0x11000025u); // Remapped L/R away from shield -> 0.000f
    host::canvas::clear();
    ui::drawInfo();
    CHECK(!canvasHasSub("Stick (Raw):"));
    CHECK(!canvasHasSub("Trig (Raw):"));
    CHECK(canvasHasSub("Trig (Game): (+0.000)"));

    // Reset fakes cleanly.
    host::fakes::setPlayerPort(0, 0);
    memset(g_gfPadSystem, 0, sizeof(gfPadSystem));
    host::fakes::setInfoFindFighters(false);

    // Part C: training_controller.cpp dual-owner suppression refcount (Controlled By + Record).
    game::trainingControllerRestore();
    CHECK_EQ(0u, game::trainingControllerOwners());
    game::trainingControllerSuppress(game::kControllerOwnerControlledBy, true);
    CHECK_EQ(static_cast<u32>(game::kControllerOwnerControlledBy), game::trainingControllerOwners());
    game::trainingControllerSuppress(game::kControllerOwnerRecord, true);
    CHECK_EQ(static_cast<u32>(game::kControllerOwnerControlledBy | game::kControllerOwnerRecord),
             game::trainingControllerOwners());
    game::trainingControllerSuppress(game::kControllerOwnerControlledBy, false);
    CHECK_EQ(static_cast<u32>(game::kControllerOwnerRecord), game::trainingControllerOwners());
    game::trainingControllerRestore();
    CHECK_EQ(0u, game::trainingControllerOwners());
}
