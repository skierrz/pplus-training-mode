// In-match Wii controller support in src/main/lab.cpp:
// - Lab menu open/nav/fast-repeat/close on Classic, Nunchuk, Sideways
// - Pause-menu open (ZL/ZR, Z, -) and per-controller pause hint text
// - Frame Advance default L: Sideways B (0x400040) must not hijack L; - advances
// - D-pad Down (Frame Advance toggle & Place CPU) on Classic/Nunchuk vs Sideways
//   - + D-pad chord, with bare D-pad movement preserved and FA chord gating
// - Disconnect and attachment hot-swap clear pressed edges and release masks.
#define TM_MODULE_MAIN 1

#include <cstdio>
#include <ft/ft_entry_manager.h>
#include <ft/ft_manager.h>
#include <gf/gf_pad_status.h>
#include <ip/ip_padconfig.h>
#include <string.h>

#include "extra/stage_geom_math.h"
#include "extra/tech_osd_bridge.h"
#include "host/canvas.h"
#include "host/fakes.h"
#include "host/log.h"
#include "host/mem.h"
#include "host/test.h"
#include "main/cpu/driver.h"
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
#include "main/game/techniques.h"
#include "main/game/tracker.h"
#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/record/record.h"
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
#include "shared/game/pad_map.h"
#include "shared/interface.h"
#include "shared/log.h"
#include "shared/perf.h"

namespace {
    struct LabStubs {
        bool frozen;
        bool gameplayPaused;
        bool cameraPaused;
        int trainingCursor;
        int rewindCalls;
        bool rewindEdge;
        int hideAnalogL;
        int hideAnalogR;
        bool ownerValid;
        tm::cpu::Owner owner;
    };
    static LabStubs s_labStubs;

    static int s_fakeDrillFlags = 0;
    static bool s_fakeSwapBusy = false;
    static u32 fakeDrillHook(u32, gfPadStatus* pads) { return pads == NULL ? static_cast<u32>(s_fakeDrillFlags) : 0u; }
    static bool fakeSwapBusy() { return s_fakeSwapBusy; }

    static void resetLabStubs()
    {
        memset(&s_labStubs, 0, sizeof(s_labStubs));
        s_labStubs.trainingCursor = 0;
        s_fakeDrillFlags = 0;
        s_fakeSwapBusy = false;
    }

    static bool fakeFalse() { return false; }
    static void fakeVoid() {}
    static void fakeVoidMatch(const tm::game::MatchState&) {}
    static void fakeVoidBool(bool) {}
    static int fakeActIn(Fighter*, int*) { return -1; }
    static bool fakeAdv(const tm::game::Advantage&) { return false; }
    static bool fakeRng(int) { return false; }
}

namespace tm {
namespace game {
    void advantageSetTolerance(u8) {}
    void advantageReset(void (*)(const Advantage&)) {}
    void advantageFrame() {}
    void techniquesAttach() {}
    void techniquesDetach() {}
    void techniquesReset(void (*)(const Technique&)) {}
    void techniquesFrame() {}
    int comboDisplayCount(int) { return 0; }
    void resetComboDisplay() {}
    void setComboStringMode(bool) {}
    void overlaysApply(bool, const OverlayConfig&) {}
    void overlaysClear() {}
    bool overlayShowsCollision(const Fighter*) { return false; }
    u32 otherStopBits() { return 0; }
    bool heldByOthers() { return false; }
    bool categoriesPaused() { return false; }
    void setFrozen(bool on) { s_labStubs.frozen = on; }
    void setGameplayPaused(bool on) { s_labStubs.gameplayPaused = on; }
    void setCameraPaused(bool on) { s_labStubs.cameraPaused = on; }
    void reapplyFrozen() {}
    EndResult endTrainingMatch() { return kEndByWait; }
    bool trainingEnding() { return false; }
    int trainingMenuCursor() { return s_labStubs.trainingCursor; }
    bool widescreen() { return false; }
    float damage(const FighterRef&) { return 0.0f; }
    float partnerDamage(const FighterRef&) { return -1.0f; }
    void setDamage(const FighterRef&, float) {}
    bool cpuPlayer(int playerNo, bool) { return playerNo != 0; }
bool humanPlayer(int playerNo) { return playerNo == 0; }
}
namespace display {
    void inputFighterPad(u32, const gfPadStatus*) {}
}
namespace cpu {
    bool findOwner(const void*, int, Owner& out)
    {
        if (!s_labStubs.ownerValid)
        {
            return false;
        }
        out = s_labStubs.owner;
        return true;
    }
    Fighter* fighterOf(int, bool) { return NULL; }
    void setShieldHealth(Fighter*, float) {}
    void hideAnalogTrigger(Fighter*, bool right)
    {
        if (right)
        {
            s_labStubs.hideAnalogR++;
        }
        else
        {
            s_labStubs.hideAnalogL++;
        }
    }
}
namespace record {
    int rewindStep() { return kRewindIdle; }
    void onFrameAdvanceChange(bool) {}
    bool rewindRequest(bool edge)
    {
        s_labStubs.rewindCalls++;
        s_labStubs.rewindEdge = edge;
        return true;
    }
}
namespace osd {
    void reset() {}
    void setPosition(u8) {}
    bool visible() { return false; }
    void draw() {}
    void lineColor(Message*, int, gfx::Rgba) {}
}
}

#define lab lab_uut
#include "main/lab.cpp"
#include "main/lab_menu_driver.cpp"
#include "main/lab_osd.cpp"
#undef lab

using namespace tm;

namespace {
    void initLabPads(gfPadStatus pads[iface::kPadCount], u32 connectedMask,
                     u32 wiiType = static_cast<u32>(gfPadType::WIIMOTE))
    {
        memset(pads, 0, sizeof(gfPadStatus) * iface::kPadCount);
        for (int i = 0; i < iface::kPadCount; i++)
        {
            bool on = (connectedMask & (1u << i)) != 0;
            u32 type = i < 4 ? static_cast<u32>(gfPadType::GCC) : wiiType;
            pads[i].m_error = static_cast<s8>(on ? gfPadError::NONE : gfPadError::NO_CONTROLLER);
            pads[i].m_controllerType = static_cast<gfPadType::PadType>(type);
        }
    }

    void setPad(gfPadStatus& p, u32 bits, s8 sx = 0, s8 sy = 0, u8 rAnalog = 0)
    {
        p.m_buttonsCurrentFrame.bits = bits;
        p.m_buttonsCurrentFrame2.bits = bits;
        p.m_buttonsHeld.bits = bits;
        p.m_buttonsPressedThisFrame.bits = bits;
        p.m_buttonsPressedThisFrame2.bits = bits;
        p.m_stickX = sx;
        p.m_stickY = sy;
        p.m_rTriggerAnalog = static_cast<char>(rAnalog);
    }

    void stepBoth(gfPadStatus pads[iface::kPadCount])
    {
        gfPadStatus gamePads[iface::kPadCount];
        memcpy(gamePads, pads, sizeof(gamePads));
        lab_uut::onPads(iface::kPadsSystem, pads);
        lab_uut::onPads(iface::kPadsGame, gamePads);
    }

    static void setupLab()
    {
        resetLabStubs();
        g_ftEntryManager = NULL;
        g_ftManager = NULL;
        main::loadSettings(host::fakes::block());
        main::resetSettings();
        static main::ExtraHooks hooks;
        main::initExtraHooks(hooks);
        hooks.alterRow = fakeFalse;
        hooks.alterEdited = fakeVoid;
        hooks.diDraw = fakeVoidMatch;
        hooks.diReset = fakeVoid;
        hooks.diHideDrawDi = fakeVoidBool;
        hooks.actIn = fakeActIn;
        hooks.frameData = fakeVoid;
        hooks.advantageMeasured = fakeAdv;
        hooks.characterLab = fakeRng;
        hooks.drillHook = fakeDrillHook;
        hooks.fighterSwapBusy = fakeSwapBusy;
        hooks.labMenuStep = lab_uut::detail::stepMenuHook;
        main::setExtraHooks(&hooks);
        host::fakes::match().running = true;
        host::fakes::match().training = true;
        host::fakes::match().paused = false;
        lab_uut::attach();
    }

    static void teardownLab()
    {
        lab_uut::detach();
        main::setExtraHooks(NULL);
    }

    bool canvasDrew(const char* text)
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

    bool canvasDrewInFooter(const char* text)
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
}

TEST(wii_lab, classic_nunchuk_sideways_open_nav_close_and_pause_hints)
{
    setupLab();
    gfPadStatus pads[iface::kPadCount];

    // Classic Controller on port 5 (index 4): + opens, A enters General, + closes.
    initLabPads(pads, 1u << 4, gfPadType::WII_CLASSIC);
    host::fakes::setPlayerPort(0, 4);
    stepBoth(pads); // neutral frame establishes connection
    setPad(pads[4], game::kPadStart | game::kPadClassicPlus);
    stepBoth(pads);
    CHECK(lab_uut::menuOpen());
    CHECK_EQ(0u, pads[4].m_buttonsCurrentFrame.bits); // hidden while open

    // Fresh open lands on Left Rail in default Sidebar layout; Classic L/R MUST NOT jump categories behind the rail.
    CHECK(lab_uut::s_menu.railFocus);
    setPad(pads[4], 0);
    stepBoth(pads);
    setPad(pads[4], game::kPadL);
    stepBoth(pads);
    CHECK_EQ(0, static_cast<int>(lab_uut::s_menu.depth));
    CHECK_EQ(ui::pages::P_GENERAL, ui::currentPage(lab_uut::s_menu));
    setPad(pads[4], 0);
    stepBoth(pads);
    setPad(pads[4], game::kPadR);
    stepBoth(pads);
    setPad(pads[4], 0);
    stepBoth(pads);
    CHECK_EQ(ui::pages::P_GENERAL, ui::currentPage(lab_uut::s_menu));

    setPad(pads[4], 0);
    stepBoth(pads);
    setPad(pads[4], game::kPadStart | game::kPadClassicPlus);
    stepBoth(pads);
    CHECK(!lab_uut::menuOpen());
    // Held Classic + must stay hidden (both common and extended bits) until released.
    CHECK_EQ(0u, pads[4].m_buttonsCurrentFrame.bits);

    // Pause hint & Z-in-Pause on Classic (ZL/ZR -> "ZL/ZR: Lab Menu").
    host::fakes::match().paused = true;
    setPad(pads[4], 0);
    stepBoth(pads);
    host::canvas::clear();
    lab_uut::onRender(0, host::fakes::match());
    CHECK(canvasDrew("ZL/ZR: Lab Menu"));

    setPad(pads[4], game::kPadZ | game::kPadClassicZL);
    stepBoth(pads);
    CHECK(lab_uut::menuOpen());
    // Close with B (1st B leaves Controls -> Lab, 2nd B focuses rail, 3rd B closes Z-in-Pause menu).
    for (int i = 0; i < 3; i++)
    {
        setPad(pads[4], 0);
        stepBoth(pads);
        setPad(pads[4], game::kPadB);
        stepBoth(pads);
    }
    CHECK(!lab_uut::menuOpen());

    // Hot-swap port 5 to Sideways Wii Remote while paused: hint updates to "-: Lab Menu"
    // and '-' opens the lab menu in pause (reopens on rail, so one 1/B closes).
    pads[4].m_controllerType = gfPadType::WIIMOTE;
    setPad(pads[4], 0);
    stepBoth(pads);
    host::canvas::clear();
    lab_uut::onRender(0, host::fakes::match());
    CHECK(canvasDrew("-: Lab Menu"));
    CHECK(!canvasDrew("ZL/ZR: Lab Menu"));

    setPad(pads[4], game::kPadWiiMinus);
    stepBoth(pads);
    CHECK(lab_uut::menuOpen());

    // Close with Sideways 1 (kPadB | kPadWii1): reopen restored Lab pane focus, so 1st B focuses rail, 2nd B closes.
    for (int i = 0; i < 2; i++)
    {
        setPad(pads[4], 0);
        stepBoth(pads);
        setPad(pads[4], game::kPadB | game::kPadWii1);
        stepBoth(pads);
    }
    CHECK(!lab_uut::menuOpen());

    // Hot-swap to Nunchuk: hint is "Z: Lab Menu", Z opens in Lab pane, B->rail then B closes.
    pads[4].m_controllerType = gfPadType::NUNCHUK;
    setPad(pads[4], 0);
    stepBoth(pads);
    host::canvas::clear();
    lab_uut::onRender(0, host::fakes::match());
    CHECK(canvasDrew("Z: Lab Menu"));

    setPad(pads[4], game::kPadZ);
    stepBoth(pads);
    CHECK(lab_uut::menuOpen());
    for (int i = 0; i < 2; i++)
    {
        setPad(pads[4], 0);
        stepBoth(pads);
        setPad(pads[4], game::kPadB);
        stepBoth(pads);
    }
    CHECK(!lab_uut::menuOpen());

    // Classic L/R tab switching (Top Tabs layout) & R tap-vs-hold fast-repeat protection.
    main::settings().controls.menuStyle = main::kMenuStyleTabs;
    pads[4].m_controllerType = gfPadType::WII_CLASSIC;
    setPad(pads[4], 0);
    stepBoth(pads);
    setPad(pads[4], game::kPadZ | game::kPadClassicZL);
    stepBoth(pads);
    CHECK(lab_uut::menuOpen());
    CHECK_EQ(0, static_cast<int>(lab_uut::s_menu.category));
    // Short R tap with neutral stick switches category 0 (Lab) -> 1 (CPU) on release in Top Tabs.
    setPad(pads[4], 0);
    stepBoth(pads);
    setPad(pads[4], game::kPadR);
    stepBoth(pads);
    stepBoth(pads);
    setPad(pads[4], 0);
    stepBoth(pads);
    CHECK_EQ(1, static_cast<int>(lab_uut::s_menu.category));
    // L switches back 1 (CPU) -> 0 (Lab) immediately on press.
    setPad(pads[4], game::kPadL);
    stepBoth(pads);
    CHECK_EQ(0, static_cast<int>(lab_uut::s_menu.category));
    // In Sidebar mode, L/R MUST NOT switch categories (keeps Hold R pure +/-10).
    main::settings().controls.menuStyle = main::kMenuStyleRail;
    setPad(pads[4], 0);
    stepBoth(pads);
    setPad(pads[4], game::kPadR);
    stepBoth(pads);
    setPad(pads[4], 0);
    stepBoth(pads);
    CHECK_EQ(0, static_cast<int>(lab_uut::s_menu.category));
    setPad(pads[4], game::kPadL);
    stepBoth(pads);
    CHECK_EQ(0, static_cast<int>(lab_uut::s_menu.category));
    main::settings().controls.menuStyle = main::kMenuStyleTabs;
    // R held with Right direction fast-repeats P1 Damage (row 0) and MUST NOT switch category on release.
    setPad(pads[4], 0);
    stepBoth(pads);
    CHECK_EQ(0, static_cast<int>(lab_uut::s_menu.cursor[ui::pages::P_GENERAL]));
    for (int f = 0; f < 6; f++)
    {
        setPad(pads[4], game::kPadR, 80, 0);
        stepBoth(pads);
    }
    setPad(pads[4], 0);
    stepBoth(pads);
    CHECK_EQ(0, static_cast<int>(lab_uut::s_menu.category));
    CHECK(main::settings().general.playerPercent > 0);
    teardownLab();
}

TEST(wii_lab, sideways_b_never_hijacks_frame_advance_l_and_minus_advances)
{
    setupLab();
    main::settings().general.frameAdvance = 1;
    main::settings().controls.advanceButton = main::kAdvanceL;

    gfPadStatus pads[iface::kPadCount];
    initLabPads(pads, 1u << 4, gfPadType::WIIMOTE);
    host::fakes::setPlayerPort(0, 4);
    stepBoth(pads);
    CHECK(s_labStubs.frozen);

    // Sideways B sets kPadWiiB | kPadL (0x400040): must NOT advance or be hidden!
    u32 bBits = game::kPadWiiB | game::kPadL;
    setPad(pads[4], bBits);
    stepBoth(pads);
    CHECK(s_labStubs.frozen);
    CHECK_EQ(bBits, pads[4].m_buttonsCurrentFrame.bits);

    // Sideways '-' (kPadWiiMinus) advances 1 frame and is hidden from the game.
    setPad(pads[4], game::kPadWiiMinus);
    stepBoth(pads);
    CHECK(!s_labStubs.frozen);
    CHECK_EQ(0u, pads[4].m_buttonsCurrentFrame.bits);

    // Nunchuk: 1 (kPadWii1) advances 1 frame for L.
    pads[4].m_controllerType = gfPadType::NUNCHUK;
    setPad(pads[4], 0);
    stepBoth(pads);
    CHECK(s_labStubs.frozen);
    setPad(pads[4], game::kPadWii1);
    stepBoth(pads);
    CHECK(!s_labStubs.frozen);
    CHECK_EQ(0u, pads[4].m_buttonsCurrentFrame.bits);

    // Classic: L (kPadL) advances 1 frame for L.
    pads[4].m_controllerType = gfPadType::WII_CLASSIC;
    setPad(pads[4], 0);
    stepBoth(pads);
    CHECK(s_labStubs.frozen);
    setPad(pads[4], game::kPadL);
    stepBoth(pads);
    CHECK(!s_labStubs.frozen);
    CHECK_EQ(0u, pads[4].m_buttonsCurrentFrame.bits);
    teardownLab();
}

TEST(wii_lab, sideways_bare_dpad_untouched_minus_chord_toggles_fa_and_fa_gates_chord)
{
    setupLab();
    main::settings().controls.dpadDown = main::kDownFrameAdvance;

    gfPadStatus pads[iface::kPadCount];
    initLabPads(pads, 1u << 4, gfPadType::WIIMOTE);
    host::fakes::setPlayerPort(0, 4);
    stepBoth(pads);

    // Bare D-pad Down on Sideways Wii Remote: MUST NOT hide or toggle Frame Advance.
    for (int f = 0; f < 4; f++)
    {
        setPad(pads[4], game::kPadDDown);
        stepBoth(pads);
        CHECK_EQ(static_cast<u32>(game::kPadDDown), pads[4].m_buttonsCurrentFrame.bits);
    }
    CHECK_EQ(0, static_cast<int>(main::settings().general.frameAdvance));

    // - + D-pad Down: hides D-pad Down (never '-' itself) and toggles Frame Advance on.
    main::settings().controls.advanceButton = main::kAdvanceX;
    setPad(pads[4], 0);
    stepBoth(pads);
    setPad(pads[4], game::kPadWiiMinus | game::kPadDDown);
    stepBoth(pads);
    CHECK_EQ(static_cast<u32>(game::kPadWiiMinus), pads[4].m_buttonsCurrentFrame.bits);
    CHECK_EQ(1, static_cast<int>(main::settings().general.frameAdvance));

    // Frame Advance active with '-' bound (advanceButton == L): - + D-pad Down must NOT toggle FA!
    main::settings().controls.dpadDown = main::kDownFrameAdvance;
    main::settings().controls.advanceButton = main::kAdvanceL;
    main::settings().general.frameAdvance = 1;
    setPad(pads[4], 0);
    stepBoth(pads);
    setPad(pads[4], game::kPadWiiMinus | game::kPadDDown);
    stepBoth(pads);
    CHECK_EQ(1, static_cast<int>(main::settings().general.frameAdvance));
    // D-pad Down stays visible while '-' advances (only '-' is hidden).
    CHECK_EQ(static_cast<u32>(game::kPadDDown), pads[4].m_buttonsCurrentFrame.bits);

    // Classic Controller on port 5: raw D-pad Down is cleared in onFighterPad
    // before ipPadConfig mapping, so onFighterInput leaves post-mapping kTauntDown
    // intact (preserving face buttons remapped to Taunt/Footstool).
    main::settings().general.frameAdvance = 0;
    main::settings().controls.dpadDown = main::kDownFrameAdvance;
    pads[4].m_controllerType = gfPadType::WII_CLASSIC;
    setPad(pads[4], 0);
    stepBoth(pads);
    gfPadStatus fpad = pads[4];
    setPad(fpad, game::kPadDDown | game::kPadA);
    lab_uut::onFighterPad(4, &fpad);
    CHECK_EQ(static_cast<u32>(game::kPadA), fpad.m_buttonsCurrentFrame.bits);
    CHECK_EQ(static_cast<u32>(game::kPadA), fpad.m_buttonsCurrentFrame2.bits);
    s_labStubs.ownerValid = true;
    s_labStubs.owner.playerNo = 0;
    s_labStubs.owner.cpu = false;
    s_labStubs.owner.sub = 0;
    u32 fakeInput[8] = {0, 0, 0, 0x1000u, 0, 0, 0, 0}; // +0xC = kTauntDown
    iface::FighterInput call = {fakeInput, 0};
    lab_uut::onFighterInput(&call);
    CHECK_EQ(0x1000u, fakeInput[3]);

    // Disconnect clears releaseMask and hot-swap suppresses phantom pressed edge.
    pads[4].m_controllerType = gfPadType::WII_CLASSIC;
    setPad(pads[4], 0);
    stepBoth(pads);
    setPad(pads[4], game::kPadStart | game::kPadClassicPlus);
    stepBoth(pads);
    CHECK(lab_uut::menuOpen());
    setPad(pads[4], 0);
    stepBoth(pads);
    setPad(pads[4], game::kPadStart | game::kPadClassicPlus);
    stepBoth(pads);
    CHECK(!lab_uut::menuOpen());
    CHECK_EQ(0u, pads[4].m_buttonsCurrentFrame.bits); // held close button masked
    // Disconnect port 5 for 1 frame, then reconnect holding the same button: mask cleared.
    pads[4].m_error = gfPadError::NO_CONTROLLER;
    setPad(pads[4], game::kPadStart | game::kPadClassicPlus);
    stepBoth(pads);
    pads[4].m_error = gfPadError::NONE;
    setPad(pads[4], game::kPadStart | game::kPadClassicPlus);
    stepBoth(pads);
    CHECK(!lab_uut::menuOpen()); // no phantom open edge on reconnect
    CHECK_EQ(static_cast<u32>(game::kPadStart | game::kPadClassicPlus), pads[4].m_buttonsCurrentFrame.bits);
    teardownLab();
}

TEST(wii_lab, z_in_pause_owner_disconnect_recovers_via_other_connected_port)
{
    setupLab();
    host::fakes::match().paused = true;

    // Port 5 (Classic) and port 1 (GCC) are both connected.
    gfPadStatus pads[iface::kPadCount];
    initLabPads(pads, (1u << 0) | (1u << 4), gfPadType::WII_CLASSIC);
    host::fakes::setPlayerPort(0, 4);
    stepBoth(pads);

    // Port 5 opens the Lab Menu in Z-in-Pause mode.
    setPad(pads[4], game::kPadZ | game::kPadClassicZL);
    stepBoth(pads);
    CHECK(lab_uut::menuOpen());

    // Port 5 disconnects: 1-frame transient disconnect must NOT auto-close.
    setPad(pads[4], 0);
    pads[4].m_error = gfPadError::NO_CONTROLLER;
    stepBoth(pads);
    CHECK(lab_uut::menuOpen());

    // Another connected port (GC port 1) closes the menu with B (or Z/Start).
    setPad(pads[0], game::kPadB);
    stepBoth(pads);
    CHECK(!lab_uut::menuOpen());

    // Reopen on port 5 (Sideways '-'), disconnect port 5, then recover via
    // takeover on GC port 1 (press A -> takes ownership, then B closes).
    pads[4].m_error = gfPadError::NONE;
    pads[4].m_controllerType = gfPadType::WIIMOTE;
    setPad(pads[0], 0);
    setPad(pads[4], 0);
    stepBoth(pads);
    setPad(pads[4], game::kPadWiiMinus);
    stepBoth(pads);
    CHECK(lab_uut::menuOpen());

    setPad(pads[4], 0);
    pads[4].m_error = gfPadError::NO_CONTROLLER;
    stepBoth(pads);
    CHECK(lab_uut::menuOpen());

    // Fresh non-close press hands ownership to port 1 without closing yet;
    // Master-Detail starts inside Lab pane, so 1st B backs out to rail and 2nd B closes Z-in-Pause menu.
    setPad(pads[0], game::kPadDDown);
    stepBoth(pads);
    CHECK(lab_uut::menuOpen());
    for (int i = 0; i < 2; i++)
    {
        setPad(pads[0], 0);
        stepBoth(pads);
        setPad(pads[0], game::kPadB);
        stepBoth(pads);
    }
    CHECK(!lab_uut::menuOpen());
    teardownLab();
}

TEST(wii_lab, sideways_a_cycles_tabs_and_draws_badges)
{
    setupLab();
    main::settings().controls.menuStyle = main::kMenuStyleTabs;

    gfPadStatus pads[iface::kPadCount];
    initLabPads(pads, 1u << 4, gfPadType::WIIMOTE);
    host::fakes::setPlayerPort(0, 4);
    stepBoth(pads);

    // Open Top Tabs with Sideways '+'.
    setPad(pads[4], game::kPadStart);
    stepBoth(pads);
    CHECK(lab_uut::menuOpen());
    CHECK_EQ(0, static_cast<int>(lab_uut::s_menu.category));

    // Top Tabs Start mode at depth 0 draws [A] Tab, [+] Close, omits [Z] Brawl Training
    // (Brawl Training lives as an explicit row), omits the no-op [1] Back pill, and suppresses watermark.
    host::canvas::clear();
    lab_uut::onRender(0, host::fakes::match());
    CHECK(canvasDrew("A"));
    CHECK(canvasDrew("Tab"));
    CHECK(canvasDrew("2"));
    CHECK(canvasDrew("+"));
    CHECK(!canvasDrewInFooter("Brawl Training"));
    CHECK(!canvasDrew("1"));
    bool sawBottomWatermark = false;
    for (int i = 0; i < host::canvas::runs(); i++)
    {
        if (strcmp(host::canvas::run(i).text, TM_VERSION_MARK) == 0 && host::canvas::run(i).y >= 435.0f)
        {
            sawBottomWatermark = true;
        }
    }
    CHECK(!sawBottomWatermark);

    // Sideways A (kPadWiiA) cycles through all 7 tabs and wraps back to Lab without
    // toggling Frame Advance (row 0).
    u8 catCount = ui::labMenu().categoryCount;
    CHECK_EQ(7, static_cast<int>(catCount));
    for (int step = 1; step <= catCount; step++)
    {
        setPad(pads[4], 0);
        stepBoth(pads);
        setPad(pads[4], game::kPadWiiA);
        stepBoth(pads);
        CHECK_EQ(step % catCount, static_cast<int>(lab_uut::s_menu.category));
    }
    CHECK_EQ(0, static_cast<int>(main::settings().general.frameAdvance));

    // Sideways 2 (kPadA | kPadWii2) confirms and toggles Frame Advance on row 4.
    lab_uut::s_menu.cursor[ui::pages::P_GENERAL] = 4;
    setPad(pads[4], 0);
    stepBoth(pads);
    setPad(pads[4], game::kPadA | game::kPadWii2);
    stepBoth(pads);
    CHECK_EQ(1, static_cast<int>(main::settings().general.frameAdvance));

    // Switch to Sidebar (Rail): Tab badge is omitted from the footer while [1] Categories
    // is shown and Sideways A no longer jumps categories behind the rail's back.
    main::settings().controls.menuStyle = main::kMenuStyleRail;
    host::canvas::clear();
    lab_uut::onRender(0, host::fakes::match());
    CHECK(!canvasDrew("Category"));
    CHECK(canvasDrew("1"));
    CHECK(canvasDrew("Categories"));
    setPad(pads[4], 0);
    stepBoth(pads);
    setPad(pads[4], game::kPadWiiA);
    stepBoth(pads);
    CHECK_EQ(0, static_cast<int>(lab_uut::s_menu.category));

    // In Top Tabs Z-in-Pause mode, footer omits dead [+] Close and duplicate [-] Close,
    // showing only [1] Close, and Sideways 1 closes directly (no rail focus step).
    setPad(pads[4], 0);
    stepBoth(pads);
    setPad(pads[4], game::kPadStart);
    stepBoth(pads);
    CHECK(!lab_uut::menuOpen());
    main::settings().controls.menuStyle = main::kMenuStyleTabs;
    host::fakes::match().paused = true;
    setPad(pads[4], 0);
    stepBoth(pads);
    setPad(pads[4], game::kPadWiiMinus);
    stepBoth(pads);
    CHECK(lab_uut::menuOpen());
    host::canvas::clear();
    lab_uut::onRender(0, host::fakes::match());
    CHECK(!canvasDrew("+"));
    CHECK(!canvasDrewInFooter("Brawl Training"));
    CHECK(!canvasDrew("-"));
    CHECK(canvasDrew("1"));
    CHECK(canvasDrew("Close"));
    setPad(pads[4], 0);
    stepBoth(pads);
    setPad(pads[4], game::kPadB | game::kPadWii1);
    stepBoth(pads);
    CHECK(!lab_uut::menuOpen());

    // Pre-holding R on Classic before opening menu and releasing within kRepeatStart
    // must NOT fire a phantom category switch.
    pads[4].m_controllerType = gfPadType::WII_CLASSIC;
    setPad(pads[4], game::kPadR);
    stepBoth(pads);
    setPad(pads[4], game::kPadR | game::kPadZ | game::kPadClassicZL);
    stepBoth(pads);
    CHECK(lab_uut::menuOpen());
    u8 catBefore = lab_uut::s_menu.category;
    setPad(pads[4], game::kPadR);
    stepBoth(pads);
    setPad(pads[4], 0);
    stepBoth(pads);
    CHECK_EQ(static_cast<int>(catBefore), static_cast<int>(lab_uut::s_menu.category));
    teardownLab();
}

TEST(wii_lab, fighter_pad_dpad_suppression_across_controllers_and_all_off)
{
    setupLab();
    main::settings().controls.dpadLeft = savestate::kLeftLoadState;
    main::settings().controls.dpadRight = savestate::kRightSaveState;
    main::settings().controls.dpadUp = main::kUpTaunt;
    main::settings().controls.dpadDown = main::kDownNone;

    const u32 kTypes[3] = {
        static_cast<u32>(gfPadType::GCC),
        static_cast<u32>(gfPadType::WII_CLASSIC),
        static_cast<u32>(gfPadType::NUNCHUK)
    };
    const u32 kPortsForType[3] = {0u, 4u, 4u};

    // 1. GCC, Classic, and Nunchuk strip savestate D-pad Left/Right from all 6 button words
    //    on fighterPad before ipPadConfig mapping, while leaving other buttons intact.
    for (int t = 0; t < 3; t++)
    {
        gfPadStatus pad;
        memset(&pad, 0, sizeof(pad));
        pad.m_error = gfPadError::NONE;
        pad.m_controllerType = static_cast<gfPadType::PadType>(kTypes[t]);
        u32 bits = game::kPadDLeft | game::kPadDRight | game::kPadA;
        setPad(pad, bits);
        pad.m_buttonsReleasedThisFrame.bits = bits;
        lab_uut::onFighterPad(kPortsForType[t], &pad);
        CHECK_EQ(static_cast<u32>(game::kPadA), pad.m_buttonsCurrentFrame.bits);
        CHECK_EQ(static_cast<u32>(game::kPadA), pad.m_buttonsCurrentFrame2.bits);
        CHECK_EQ(static_cast<u32>(game::kPadA), pad.m_buttonsHeld.bits);
        CHECK_EQ(static_cast<u32>(game::kPadA), pad.m_buttonsPressedThisFrame.bits);
        CHECK_EQ(static_cast<u32>(game::kPadA), pad.m_buttonsPressedThisFrame2.bits);
        CHECK_EQ(static_cast<u32>(game::kPadA), pad.m_buttonsReleasedThisFrame.bits);
    }

    // 2. Sideways Wii Remote: bare D-pad Left/Right stays intact (movement);
    //    chording '-' + D-pad Left clears both D-pad Left AND '-' on fighterPad;
    //    standalone '-' without a bound D-pad press stays intact.
    {
        gfPadStatus pad;
        memset(&pad, 0, sizeof(pad));
        pad.m_error = gfPadError::NONE;
        pad.m_controllerType = gfPadType::WIIMOTE;

        setPad(pad, game::kPadDLeft | game::kPadDRight);
        lab_uut::onFighterPad(4u, &pad);
        CHECK_EQ(static_cast<u32>(game::kPadDLeft | game::kPadDRight), pad.m_buttonsCurrentFrame2.bits);

        setPad(pad, game::kPadWiiMinus | game::kPadDLeft);
        lab_uut::onFighterPad(4u, &pad);
        CHECK_EQ(0u, pad.m_buttonsCurrentFrame.bits);
        CHECK_EQ(0u, pad.m_buttonsCurrentFrame2.bits);

        setPad(pad, game::kPadWiiMinus);
        lab_uut::onFighterPad(4u, &pad);
        CHECK_EQ(static_cast<u32>(game::kPadWiiMinus), pad.m_buttonsCurrentFrame2.bits);
    }

    // 3. Skill Drill D-pad bits (4u = Left/Right, 16u = Down) are suppressed on fighterPad
    //    even when user D-pad bindings are all OFF.
    main::settings().controls.dpadLeft = savestate::kLeftNone;
    main::settings().controls.dpadRight = savestate::kRightNone;
    main::settings().controls.dpadUp = main::kUpTaunt;
    main::settings().controls.dpadDown = main::kDownNone;
    {
        s_fakeDrillFlags = 4 | 16;
        gfPadStatus pad;
        memset(&pad, 0, sizeof(pad));
        pad.m_error = gfPadError::NONE;
        pad.m_controllerType = gfPadType::GCC;
        setPad(pad, game::kPadDLeft | game::kPadDRight | game::kPadDDown | game::kPadDUp);
        lab_uut::onFighterPad(0u, &pad);
        CHECK_EQ(static_cast<u32>(game::kPadDUp), pad.m_buttonsCurrentFrame2.bits);
        s_fakeDrillFlags = 0;
    }

    // 4. All Lab/savestate/drill D-pad bindings OFF: every controller passes all 4 D-pad bits cleanly.
    const u32 kAllTypes[4] = {
        static_cast<u32>(gfPadType::GCC),
        static_cast<u32>(gfPadType::WII_CLASSIC),
        static_cast<u32>(gfPadType::NUNCHUK),
        static_cast<u32>(gfPadType::WIIMOTE)
    };
    const u32 kAllPorts[4] = {0u, 4u, 4u, 4u};
    const u32 kAllDpad = game::kPadDLeft | game::kPadDRight | game::kPadDDown | game::kPadDUp;
    for (int t = 0; t < 4; t++)
    {
        gfPadStatus pad;
        memset(&pad, 0, sizeof(pad));
        pad.m_error = gfPadError::NONE;
        pad.m_controllerType = static_cast<gfPadType::PadType>(kAllTypes[t]);
        u32 bits = kAllDpad | (kAllTypes[t] == static_cast<u32>(gfPadType::WIIMOTE) ? game::kPadWiiMinus : 0u);
        setPad(pad, bits);
        lab_uut::onFighterPad(kAllPorts[t], &pad);
        CHECK_EQ(bits, pad.m_buttonsCurrentFrame.bits);
        CHECK_EQ(bits, pad.m_buttonsCurrentFrame2.bits);
    }

    teardownLab();
}

TEST(wii_lab, shared_four_controller_pad_policy_helpers)
{
    using namespace tm::game;

    // 1. dpadModifierReady: GCC, Classic, Nunchuk are always ready; Sideways requires '-' + allowMinus.
    CHECK(dpadModifierReady(kPadTypeGcc, 0u, false));
    CHECK(dpadModifierReady(kPadTypeClassic, 0u, false));
    CHECK(dpadModifierReady(kPadTypeNunchuk, 0u, false));
    CHECK(!dpadModifierReady(kPadTypeWiimote, 0u, true));
    CHECK(!dpadModifierReady(kPadTypeWiimote, kPadWiiMinus, false));
    CHECK(dpadModifierReady(kPadTypeWiimote, kPadWiiMinus, true));

    // 2. hotkeyModifierBit: never raw kPadL on Sideways Wiimote (where B aliases kPadL).
    CHECK_EQ(static_cast<u32>(kPadL), hotkeyModifierBit(kPadTypeGcc));
    CHECK_EQ(static_cast<u32>(kPadL), hotkeyModifierBit(kPadTypeClassic));
    CHECK_EQ(static_cast<u32>(kPadWiiMinus), hotkeyModifierBit(kPadTypeWiimote));
    CHECK_EQ(static_cast<u32>(kPadNunchukC), hotkeyModifierBit(kPadTypeNunchuk));

    // 3. bareDpadBlockedByModifier: GCC/Classic/Sideways block on L/R; Nunchuk blocks on C/Z.
    CHECK(bareDpadBlockedByModifier(kPadTypeGcc, kPadL));
    CHECK(bareDpadBlockedByModifier(kPadTypeClassic, kPadR));
    CHECK(!bareDpadBlockedByModifier(kPadTypeGcc, kPadZ));
    CHECK(bareDpadBlockedByModifier(kPadTypeNunchuk, kPadNunchukC));
    CHECK(bareDpadBlockedByModifier(kPadTypeNunchuk, kPadZ));
    CHECK(!bareDpadBlockedByModifier(kPadTypeNunchuk, kPadWii1));

    // 4. codeMenuChordHeld: analog-trigger pads only (GCC / Classic), never Sideways B or Nunchuk.
    CHECK(codeMenuChordHeld(kPadTypeGcc, kPadL | kPadR));
    CHECK(codeMenuChordHeld(kPadTypeClassic, kPadL | kPadR));
    CHECK(!codeMenuChordHeld(kPadTypeGcc, kPadL));
    CHECK(!codeMenuChordHeld(kPadTypeWiimote, kPadL | kPadR));
    CHECK(!codeMenuChordHeld(kPadTypeNunchuk, kPadL | kPadR));

    // 5. dpadHideMask + shouldStripWiiAppeal.
    CHECK_EQ(static_cast<u32>(kPadDDown), dpadHideMask(kPadTypeGcc, kPadDDown, kPadDDown, false, true));
    CHECK_EQ(0u, dpadHideMask(kPadTypeWiimote, kPadDDown, kPadDDown, true, true));
    CHECK_EQ(static_cast<u32>(kPadDDown), dpadHideMask(kPadTypeWiimote, kPadWiiMinus | kPadDDown, kPadDDown, true, false));
    CHECK_EQ(static_cast<u32>(kPadDDown | kPadWiiMinus),
             dpadHideMask(kPadTypeWiimote, kPadWiiMinus | kPadDDown, kPadDDown, true, true));
    CHECK_EQ(static_cast<u32>(kPadDDown), dpadHideMask(kPadTypeWiimote, kPadWiiMinus, kPadDDown, true, true));
    CHECK(shouldStripWiiAppeal(kPadTypeWiimote, kPadWiiMinus, true));
    CHECK(!shouldStripWiiAppeal(kPadTypeWiimote, kPadWiiMinus, false));
    CHECK(!shouldStripWiiAppeal(kPadTypeGcc, kPadWiiMinus, true));
}

TEST(wii_lab, sanitize_settings_clamps_hitbox_di_and_accent_enums)
{
    main::loadSettings(host::fakes::block());
    main::resetSettings();
    main::Settings& s = main::settings();
    s.display.hitboxColorMode = 99;
    s.display.diVectorMode = 99;
    s.osd.menuAccent = 99;
    s.comboTrainer.meterNumbers = 99;
    s.inputViewerOpts.moveFrameData = 99;
    s.inputViewerOpts.hitboxArrows = 99;
    main::sanitizeSettings(s);
    CHECK_EQ(main::kHitboxColorModeCount - 1, static_cast<int>(s.display.hitboxColorMode));
    CHECK_EQ(main::kDiGuideModeCount - 1, static_cast<int>(s.display.diVectorMode));
    CHECK_EQ(main::kMenuAccentCount - 1, static_cast<int>(s.osd.menuAccent));
    CHECK_EQ(main::kStudyModeCount - 1, static_cast<int>(s.comboTrainer.meterNumbers));
    CHECK_EQ(main::kStudyModeCount - 1, static_cast<int>(s.inputViewerOpts.moveFrameData));
    CHECK_EQ(main::kStudyModeCount - 1, static_cast<int>(s.inputViewerOpts.hitboxArrows));
}

namespace {
    static int s_placeCpuCalls = 0;
    static int s_giveItemCalls = 0;
    static int s_randCpuCalls = 0;
    static void countPlaceCpuCall(int call)
    {
        if (call == main::kScenarioComboReposition)
        {
            s_placeCpuCalls++;
        }
        else if (call == main::kScenarioLabGiveItem)
        {
            s_giveItemCalls++;
        }
    }
    static u32 countSwapGridCall(u32 which, u32 arg, const void*)
    {
        if (which == 16u && arg == main::kSwapGridRandomCpu)
        {
            s_randCpuCalls++;
            return 1u;
        }
        return 0u;
    }
}

TEST(wii_lab, dpad_down_place_cpu_diagonal_reject_rebind_and_nana_targets)
{
    setupLab();
    s_placeCpuCalls = 0;
    s_giveItemCalls = 0;
    s_randCpuCalls = 0;
    main::ExtraHooks hooks;
    main::initExtraHooks(hooks);
    hooks.scenarioCall = countPlaceCpuCall;
    hooks.backendHook = countSwapGridCall;
    main::setExtraHooks(&hooks);

    gfPadStatus pads[iface::kPadCount];
    initLabPads(pads, 1u << 0, gfPadType::GCC);
    host::fakes::setPlayerPort(0, 0);
    stepBoth(pads);

    // 1. Default D-Pad Down == Place CPU: clean tap fires kScenarioComboReposition immediately.
    CHECK_EQ(static_cast<int>(main::kDownPlaceCpu), static_cast<int>(main::settings().controls.dpadDown));
    setPad(pads[0], game::kPadDDown);
    stepBoth(pads);
    CHECK_EQ(1, s_placeCpuCalls);
    CHECK_EQ(0u, pads[0].m_buttonsCurrentFrame.bits & game::kPadDDown); // hidden from fighter down-taunt

    // 2. Strict diagonal reject: same-frame D-Down+D-Left and rocking from held D-Right into D-Down both rejected.
    setPad(pads[0], 0);
    stepBoth(pads);
    setPad(pads[0], game::kPadDDown | game::kPadDLeft);
    stepBoth(pads);
    CHECK_EQ(1, s_placeCpuCalls);

    setPad(pads[0], game::kPadDRight);
    stepBoth(pads);
    setPad(pads[0], game::kPadDRight | game::kPadDDown);
    stepBoth(pads);
    CHECK_EQ(1, s_placeCpuCalls);

    // 3. Rebind to Frame Advance: toggles FA, never calls Place CPU.
    setPad(pads[0], 0);
    stepBoth(pads);
    main::settings().controls.dpadDown = main::kDownFrameAdvance;
    setPad(pads[0], game::kPadDDown);
    stepBoth(pads);
    CHECK_EQ(1, s_placeCpuCalls);
    CHECK_EQ(1, static_cast<int>(main::settings().general.frameAdvance));

    // 4. Rebind to None: neither toggles FA nor calls Place CPU, and leaves D-Down unhidden for down-taunt.
    setPad(pads[0], 0);
    stepBoth(pads);
    main::settings().controls.dpadDown = main::kDownNone;
    setPad(pads[0], game::kPadDDown);
    stepBoth(pads);
    CHECK_EQ(1, s_placeCpuCalls);
    CHECK_EQ(1, static_cast<int>(main::settings().general.frameAdvance));
    CHECK((pads[0].m_buttonsCurrentFrame.bits & game::kPadDDown) != 0u);

    // 4b. Solo Standby (dpadDown == Place CPU, extraCpuInStandby == true) and FA-blocked mode
    //     (dpadDown == Frame Advance, blockDpadDownFa == true) must BOTH suppress kPadDDown on
    //     onFighterPad (silent no-op, zero Down Taunt leak) without triggering Place CPU or FA.
    setPad(pads[0], 0);
    stepBoth(pads);
    main::settings().general.frameAdvance = 0;
    main::settings().controls.dpadDown = main::kDownPlaceCpu;
    hooks.drillHook = fakeDrillHook;
    s_fakeDrillFlags = 32; // Solo Standby (e.g. Wavedash / Ledgedash / solo L-Cancel / BTT)
    setPad(pads[0], game::kPadDDown);
    gfPadStatus fpad = pads[0];
    stepBoth(pads);
    lab_uut::onFighterPad(0u, &fpad);
    CHECK_EQ(1, s_placeCpuCalls);
    CHECK_EQ(0u, pads[0].m_buttonsCurrentFrame.bits & game::kPadDDown);
    CHECK_EQ(0u, fpad.m_buttonsCurrentFrame.bits & game::kPadDDown);
    CHECK_EQ(0u, fpad.m_buttonsCurrentFrame2.bits & game::kPadDDown);
    s_fakeDrillFlags = 0;

    setPad(pads[0], 0);
    stepBoth(pads);
    main::settings().controls.dpadDown = main::kDownFrameAdvance;
    main::settings().general.frameAdvance = 0;
    ui::MenuScope faBlockedScope;
    memset(&faBlockedScope, 0, sizeof(faBlockedScope));
    faBlockedScope.blockDpadDownFa = true;
    ui::setMenuScope(&faBlockedScope);
    setPad(pads[0], game::kPadDDown);
    fpad = pads[0];
    stepBoth(pads);
    lab_uut::onFighterPad(0u, &fpad);
    CHECK_EQ(0, static_cast<int>(main::settings().general.frameAdvance));
    CHECK_EQ(0u, pads[0].m_buttonsCurrentFrame.bits & game::kPadDDown);
    CHECK_EQ(0u, fpad.m_buttonsCurrentFrame.bits & game::kPadDDown);
    CHECK_EQ(0u, fpad.m_buttonsCurrentFrame2.bits & game::kPadDDown);
    ui::setMenuScope(NULL);

    // 4c. Rebind D-Pad Up and D-Pad Down to Give Item: clean taps fire kScenarioLabGiveItem,
    //     diagonal chords reject cleanly, and taunt bits stay hidden from the fighter pad.
    setPad(pads[0], 0);
    stepBoth(pads);
    main::settings().controls.dpadUp = main::kUpGiveItem;
    main::settings().controls.dpadDown = main::kDownNone;
    setPad(pads[0], game::kPadDUp);
    fpad = pads[0];
    stepBoth(pads);
    lab_uut::onFighterPad(0u, &fpad);
    CHECK_EQ(1, s_giveItemCalls);
    CHECK_EQ(0u, pads[0].m_buttonsCurrentFrame.bits & game::kPadDUp);
    CHECK_EQ(0u, fpad.m_buttonsCurrentFrame.bits & game::kPadDUp);

    setPad(pads[0], 0);
    stepBoth(pads);
    setPad(pads[0], game::kPadDUp | game::kPadDRight);
    stepBoth(pads);
    CHECK_EQ(1, s_giveItemCalls); // diagonal rejected

    setPad(pads[0], 0);
    stepBoth(pads);
    main::settings().controls.dpadUp = main::kUpTaunt;
    main::settings().controls.dpadDown = main::kDownGiveItem;
    setPad(pads[0], game::kPadDDown);
    fpad = pads[0];
    stepBoth(pads);
    lab_uut::onFighterPad(0u, &fpad);
    CHECK_EQ(2, s_giveItemCalls);
    CHECK_EQ(0u, pads[0].m_buttonsCurrentFrame.bits & game::kPadDDown);
    CHECK_EQ(0u, fpad.m_buttonsCurrentFrame.bits & game::kPadDDown);

    setPad(pads[0], 0);
    stepBoth(pads);
    setPad(pads[0], game::kPadDDown | game::kPadDLeft);
    stepBoth(pads);
    CHECK_EQ(2, s_giveItemCalls); // diagonal rejected

    // 4d. Rebind D-Pad Up and D-Pad Down to Random CPU: clean taps fire kSwapGridRandomCpu,
    //     diagonal chords reject cleanly, and taunt bits stay hidden from the fighter pad.
    setPad(pads[0], 0);
    stepBoth(pads);
    main::settings().controls.dpadUp = main::kUpRandomCpu;
    main::settings().controls.dpadDown = main::kDownNone;
    setPad(pads[0], game::kPadDUp);
    fpad = pads[0];
    stepBoth(pads);
    lab_uut::onFighterPad(0u, &fpad);
    CHECK_EQ(1, s_randCpuCalls);
    CHECK_EQ(0u, fpad.m_buttonsCurrentFrame.bits & game::kPadDUp);

    setPad(pads[0], 0);
    stepBoth(pads);
    main::settings().controls.dpadUp = main::kUpTaunt;
    main::settings().controls.dpadDown = main::kDownRandomCpu;
    setPad(pads[0], game::kPadDDown);
    fpad = pads[0];
    stepBoth(pads);
    lab_uut::onFighterPad(0u, &fpad);
    CHECK_EQ(2, s_randCpuCalls);
    CHECK_EQ(0u, fpad.m_buttonsCurrentFrame.bits & game::kPadDDown);
    main::settings().controls.dpadDown = main::kDownPlaceCpu;

    // 5. Pure placement geometry + Nana partner offset & ledge inward-flip.
    extra::StageGeometry g;
    memset(&g, 0, sizeof(g));
    g.floor.leftX = -68.0f;
    g.floor.rightX = 68.0f;
    g.floor.centerY = 0.0f;
    g.floor.valid = true;
    g.platformCount = 1;
    g.platforms[0].leftX = -35.0f;
    g.platforms[0].rightX = -15.0f;
    g.platforms[0].y = 27.0f;
    g.platforms[0].valid = true;

    float tx = 0.0f, ty = 0.0f, cpuLr = 0.0f, nanaX = 0.0f;
    // Center stage facing right -> Popo at +13 facing left, Nana 6 units behind Popo at +19.
    extra::computePlaceCpuTargets(0.0f, 0.0f, 1.0f, false, g, tx, ty, cpuLr, nanaX);
    CHECK_NEAR(13.0f, tx, 0.05f);
    CHECK_NEAR(0.0f, ty, 0.05f);
    CHECK_NEAR(-1.0f, cpuLr, 0.01f);
    CHECK_NEAR(19.0f, nanaX, 0.05f);

    // Right ledge facing offstage -> flips inward to +48 facing right, Nana behind at +42 (both safely on stage).
    extra::computePlaceCpuTargets(61.0f, 0.0f, 1.0f, false, g, tx, ty, cpuLr, nanaX);
    CHECK_NEAR(48.0f, tx, 0.05f);
    CHECK_NEAR(1.0f, cpuLr, 0.01f);
    CHECK_NEAR(42.0f, nanaX, 0.05f);
    CHECK(nanaX >= g.floor.leftX + 6.0f && nanaX <= g.floor.rightX - 6.0f);

    // Grounded on BF left platform -> both Popo and Nana stay clamped on that platform at y = 27.
    extra::computePlaceCpuTargets(-30.0f, 27.0f, 1.0f, false, g, tx, ty, cpuLr, nanaX);
    CHECK_NEAR(27.0f, ty, 0.05f);
    CHECK(tx >= -33.0f && tx <= -17.0f);
    CHECK(nanaX >= -33.0f && nanaX <= -17.0f);

    main::setExtraHooks(NULL);
    teardownLab();
}

static int s_zActionFired = 0;
static void onTestZAction() { s_zActionFired++; }

TEST(wii_lab, minimal_alt_press_z_action_swallow_and_cstick_custom_di_gate)
{
    setupLab();
    gfPadStatus pads[iface::kPadCount];
    initLabPads(pads, 1u << 0, gfPadType::GCC);
    host::fakes::setPlayerPort(0, 0);
    stepBoth(pads);

    // 1. General Lab Start-opened menu: Z is unbound (does NOT jump to Brawl Training or close menu).
    setPad(pads[0], game::kPadStart);
    stepBoth(pads);
    CHECK(lab_uut::menuOpen());
    setPad(pads[0], 0);
    stepBoth(pads);
    setPad(pads[0], game::kPadZ);
    stepBoth(pads);
    CHECK(lab_uut::menuOpen());

    // 2. Curated scope with onZAction: Start -> Z fires onZAction(), plays kSoundConfirm once, closes menu.
    s_zActionFired = 0;
    ui::MenuScope sc;
    memset(&sc, 0, sizeof(sc));
    sc.zActionLabel = "Reset Rep";
    sc.onZAction = onTestZAction;
    ui::setMenuScope(&sc);
    setPad(pads[0], 0);
    stepBoth(pads);

    // When Fighter Swap Mini-CSS Grid is open, Z MUST be swallowed (no menu close, no onZAction).
    lab_uut::s_menu.railFocus = false;
    lab_uut::s_menu.depth = 0;
    lab_uut::s_menu.stack[0] = ui::pages::P_FIGHTER_SWAP;
    ui::pages::fighterSwapMenuState()->gridOpen = 1;
    setPad(pads[0], game::kPadZ);
    stepBoth(pads);
    CHECK(lab_uut::menuOpen());
    CHECK_EQ(0, s_zActionFired);
    ui::pages::fighterSwapMenuState()->gridOpen = 0;

    // Outside the grid, Z closes menu, fires onZAction, and plays kSoundConfirm.
    setPad(pads[0], 0);
    stepBoth(pads);
    host::log::clear();
    setPad(pads[0], game::kPadZ);
    stepBoth(pads);
    CHECK(!lab_uut::menuOpen());
    CHECK_EQ(1, s_zActionFired);
    CHECK(host::log::contains("ui: sound 1"));
    ui::setMenuScope(NULL);

    // 3. C-Stick Custom DI aiming is strictly gated to the Pick DI Angle row (row 5 on P_CPU):
    //    on row 0 (CPU Damage), C-Stick Down scrolls 5 rows WITHOUT overwriting customDiX/Y!
    setPad(pads[0], 0);
    stepBoth(pads);
    setPad(pads[0], game::kPadStart);
    stepBoth(pads);
    CHECK(lab_uut::menuOpen());
    main::settings().cpu.options.control = cpu::kControlLab;
    main::settings().cpu.options.tdi = cpu::kTdiCustom;
    main::settings().cpuTables.customDiX = 100;
    main::settings().cpuTables.customDiY = 0;
    lab_uut::s_menu.railFocus = false;
    lab_uut::s_menu.category = 1;
    lab_uut::s_menu.depth = 0;
    lab_uut::s_menu.stack[0] = ui::pages::P_CPU;
    lab_uut::s_menu.cursor[ui::pages::P_CPU] = 0;
    setPad(pads[0], 0);
    stepBoth(pads);
    pads[0].m_subStickX = 0;
    pads[0].m_subStickY = -80;
    stepBoth(pads);
    CHECK_EQ(100, static_cast<int>(main::settings().cpuTables.customDiX));
    CHECK_EQ(0, static_cast<int>(main::settings().cpuTables.customDiY));
    CHECK(lab_uut::s_menu.cursor[ui::pages::P_CPU] > 0);

    // Highlight Pick DI Angle (row 5): now C-Stick aims customDiX/Y live without scrolling away.
    lab_uut::s_menu.cursor[ui::pages::P_CPU] = 5;
    pads[0].m_subStickX = 0;
    pads[0].m_subStickY = 0;
    stepBoth(pads);
    pads[0].m_subStickX = 0;
    pads[0].m_subStickY = -80;
    stepBoth(pads);
    CHECK_EQ(5, static_cast<int>(lab_uut::s_menu.cursor[ui::pages::P_CPU]));
    CHECK(main::settings().cpuTables.customDiY < -50);

    teardownLab();
}

TEST(wii_lab, stick_and_cstick_release_waits_survive_apply_hiding)
{
    setupLab();
    gfPadStatus pads[iface::kPadCount];
    initLabPads(pads, 1u << 0, gfPadType::GCC);
    host::fakes::setPlayerPort(0, 0);
    setPad(pads[0], 0);
    stepBoth(pads);

    // 1. Open menu, hold stick right, then close menu with Start:
    //    stickWaitMask MUST stay armed across frames while stick stays deflected (C2 fix),
    //    and clear only once stick actually returns to neutral!
    setPad(pads[0], game::kPadStart);
    stepBoth(pads);
    CHECK(lab_uut::menuOpen());
    setPad(pads[0], 0);
    stepBoth(pads);
    setPad(pads[0], game::kPadStart, 80, 0);
    stepBoth(pads);
    CHECK(!lab_uut::menuOpen());
    for (int f = 0; f < 3; f++)
    {
        setPad(pads[0], 0, 80, 0);
        lab_uut::onPads(iface::kPadsSystem, pads);
        CHECK_EQ(0, static_cast<int>(pads[0].m_stickX)); // still hidden while deflected
        setPad(pads[0], 0, 80, 0);
        lab_uut::onPads(iface::kPadsGame, pads);
        CHECK_EQ(0, static_cast<int>(pads[0].m_stickX)); // still hidden in game phase too
    }
    // Return stick to neutral -> wait clears; next deflection passes through cleanly.
    pads[0].m_stickX = 0;
    stepBoth(pads);
    pads[0].m_stickX = 80;
    lab_uut::onPads(iface::kPadsSystem, pads);
    CHECK_EQ(80, static_cast<int>(pads[0].m_stickX));

    // 2. latchResetActionGuard with deflected C-stick keeps C-stick suppressed until neutral.
    pads[0].m_stickX = 0;
    pads[0].m_subStickY = -90;
    stepBoth(pads);
    lab_uut::latchResetActionGuard(0);
    for (int f = 0; f < 3; f++)
    {
        pads[0].m_subStickY = -90;
        lab_uut::onPads(iface::kPadsSystem, pads);
        CHECK_EQ(0, static_cast<int>(pads[0].m_subStickY));
        pads[0].m_subStickY = -90;
        lab_uut::onPads(iface::kPadsGame, pads);
        CHECK_EQ(0, static_cast<int>(pads[0].m_subStickY));
    }
    pads[0].m_subStickY = 0;
    stepBoth(pads);
    pads[0].m_subStickY = -90;
    lab_uut::onPads(iface::kPadsSystem, pads);
    CHECK_EQ(-90, static_cast<int>(pads[0].m_subStickY));

    // 3. Grounded reset guard (includeMoveAndShield=true) also suppresses carried-over
    //    L/R Shield (digital + analog) and Main Stick until neutral release.
    setPad(pads[0], game::kPadL, 80, 0);
    pads[0].m_lTriggerAnalog = 120;
    stepBoth(pads);
    lab_uut::latchResetActionGuard(0, true);
    for (int f = 0; f < 3; f++)
    {
        setPad(pads[0], game::kPadL, 80, 0);
        pads[0].m_lTriggerAnalog = 120;
        lab_uut::onPads(iface::kPadsSystem, pads);
        CHECK_EQ(0u, pads[0].m_buttonsCurrentFrame.bits & game::kPadL);
        CHECK_EQ(0, static_cast<int>(pads[0].m_lTriggerAnalog));
        CHECK_EQ(0, static_cast<int>(pads[0].m_stickX));
    }
    // Releasing L and returning stick to neutral clears both guards immediately.
    setPad(pads[0], 0, 0, 0);
    pads[0].m_lTriggerAnalog = 0;
    stepBoth(pads);
    setPad(pads[0], game::kPadL, 80, 0);
    pads[0].m_lTriggerAnalog = 120;
    lab_uut::onPads(iface::kPadsSystem, pads);
    CHECK((pads[0].m_buttonsCurrentFrame.bits & game::kPadL) != 0u);
    CHECK_EQ(80, static_cast<int>(pads[0].m_stickX));

    // 4. clearResetStickGuard(0) releases main stick and C-stick guards immediately
    //    even while sticks stay deflected (so Throw DI / SDI is never swallowed).
    setPad(pads[0], 0, -90, 0);
    pads[0].m_subStickX = 90;
    stepBoth(pads);
    lab_uut::latchResetActionGuard(0, true);
    lab_uut::clearResetStickGuard(0);
    setPad(pads[0], 0, -90, 0);
    pads[0].m_subStickX = 90;
    lab_uut::onPads(iface::kPadsSystem, pads);
    CHECK_EQ(-90, static_cast<int>(pads[0].m_stickX));
    CHECK_EQ(90, static_cast<int>(pads[0].m_subStickX));

    // 5. Held C-stick across rep reset expires after brief kCStickWaitMax (10f)
    //    debounce rather than locking out C-stick tilts for 60f.
    setPad(pads[0], 0, 0, 0);
    pads[0].m_subStickX = 90;
    stepBoth(pads);
    lab_uut::latchResetActionGuard(0, true);
    for (int f = 0; f < lab_uut::kCStickWaitMax; f++)
    {
        setPad(pads[0], 0, 0, 0);
        pads[0].m_subStickX = 90;
        lab_uut::onPads(iface::kPadsSystem, pads);
        CHECK_EQ(0, static_cast<int>(pads[0].m_subStickX));
        setPad(pads[0], 0, 0, 0);
        pads[0].m_subStickX = 90;
        lab_uut::onPads(iface::kPadsGame, pads);
        CHECK_EQ(0, static_cast<int>(pads[0].m_subStickX));
    }
    setPad(pads[0], 0, 0, 0);
    pads[0].m_subStickX = 90;
    lab_uut::onPads(iface::kPadsSystem, pads);
    CHECK_EQ(90, static_cast<int>(pads[0].m_subStickX));

    // 6. Holding Main Stick across a grounded reset must NOT swallow a fresh
    //    C-stick tilt (e.g. Techchase tilt-stick cover while positioning).
    setPad(pads[0], 0, 80, 0);
    pads[0].m_subStickX = 0;
    pads[0].m_subStickY = 0;
    stepBoth(pads);
    lab_uut::latchResetActionGuard(0, true);
    setPad(pads[0], 0, 80, 0);
    pads[0].m_subStickX = -90;
    lab_uut::onPads(iface::kPadsSystem, pads);
    CHECK_EQ(0, static_cast<int>(pads[0].m_stickX));
    CHECK_EQ(-90, static_cast<int>(pads[0].m_subStickX));
    setPad(pads[0], 0, 0, 0);
    pads[0].m_subStickX = 0;
    stepBoth(pads);

    teardownLab();
}

TEST(wii_lab, snapback_filter_respawn_auto_drop_and_alc_miss_flash)
{
    // 1. OEM Snapback Filter core: suppresses 1-2f opposite bounce, passes full-rim opposite
    //    dashback with 0 frames of lag, releases sustained gentle opposite tilt after 2f.
    game::SnapbackAxis ax;
    memset(&ax, 0, sizeof(ax));
    CHECK_EQ(80, static_cast<int>(game::snapbackStepAxis(ax, 80)));
    CHECK_EQ(0, static_cast<int>(game::snapbackStepAxis(ax, -36)));  // 1f bounce clamped
    CHECK_EQ(0, static_cast<int>(game::snapbackStepAxis(ax, -22)));  // 2f bounce clamped
    CHECK_EQ(-22, static_cast<int>(game::snapbackStepAxis(ax, -22))); // sustained opposite tilt released

    memset(&ax, 0, sizeof(ax));
    CHECK_EQ(80, static_cast<int>(game::snapbackStepAxis(ax, 80)));
    CHECK_EQ(-78, static_cast<int>(game::snapbackStepAxis(ax, -78))); // full-rim dashback: 0f lag!
    CHECK_EQ(0, static_cast<int>(game::snapbackStepAxis(ax, 30)));    // bounce back right clamped

    // Live lab::onFighterPad integration (P+ 3.2.1b reads m_systemPads via onFighterPad):
    // strictly inactive when Off (default), active on GCC when On.
    setupLab();
    CHECK_EQ(0, static_cast<int>(main::settings().controls.snapbackFilter));
    gfPadStatus pads[iface::kPadCount];
    initLabPads(pads, 1u << 0, gfPadType::GCC);
    host::fakes::setPlayerPort(0, 0);
    setPad(pads[0], 0, 80, 0);
    stepBoth(pads);
    lab_uut::onFighterPad(0, &pads[0]);
    setPad(pads[0], 0, -34, 0);
    stepBoth(pads);
    lab_uut::onFighterPad(0, &pads[0]);
    CHECK_EQ(-34, static_cast<int>(pads[0].m_stickX)); // Off -> bit-exact passthrough!

    main::settings().controls.snapbackFilter = 1;
    setPad(pads[0], 0, 80, 0);
    stepBoth(pads);
    lab_uut::onFighterPad(0, &pads[0]);
    setPad(pads[0], 0, -34, 0);
    stepBoth(pads);
    lab_uut::onFighterPad(0, &pads[0]);
    CHECK_EQ(0, static_cast<int>(pads[0].m_stickX)); // On -> OEM bounce clamped to neutral!
    setPad(pads[0], 0, 80, 0);
    stepBoth(pads);
    lab_uut::onFighterPad(0, &pads[0]);
    setPad(pads[0], 0, -76, 0);
    stepBoth(pads);
    lab_uut::onFighterPad(0, &pads[0]);
    CHECK_EQ(-76, static_cast<int>(pads[0].m_stickX)); // On -> full-rim dashback passes with 0f lag!
    teardownLab();

    // 2. Respawn Platform Auto-Drop: inert when Off or non-Rebirth or any player input;
    //    alternates -1.0f / 0.0f on Rebirth when neutral (even with tap-jump flag set).
    cpu::Frame prod = {cpu::button::kFlickJump, 0.0f, 0.0f};
    cpu::Frame out = {0u, 0.0f, 0.0f};
    CHECK(!cpu::applyHumanRespawnDrop(false, game::kStatusRebirth, 1u, prod, out));
    CHECK(!cpu::applyHumanRespawnDrop(true, game::kStatusWait, 1u, prod, out));
    CHECK(cpu::applyHumanRespawnDrop(true, game::kStatusRebirth, 1u, prod, out));
    CHECK(out.y < -0.9f);
    CHECK(cpu::applyHumanRespawnDrop(true, game::kStatusRebirth, 2u, prod, out));
    CHECK(out.y == 0.0f);
    prod.buttons = cpu::button::kJump;
    CHECK(!cpu::applyHumanRespawnDrop(true, game::kStatusRebirth, 1u, prod, out));
    prod.buttons = 0u;
    prod.x = 0.5f;
    CHECK(!cpu::applyHumanRespawnDrop(true, game::kStatusRebirth, 1u, prod, out));

    // 3. Auto-L-Cancel miss flash bridge: kLcSuccessAuto sets missedOverlayOut = true and
    //    preserves earlyFrames (7 + early) while kLcSuccessManual keeps missedOverlayOut = false.
    extra::LcResult r;
    memset(&r, 0, sizeof(r));
    r.outcome = extra::kLcSuccessAuto;
    r.earlyFrames = 3;
    s16 hits = 0, lands = 0;
    bool missedOv = false;
    game::Technique tech;
    CHECK(extra::lcCoreToOsd(r, true, 0, 0, hits, lands, missedOv, tech));
    CHECK(missedOv);
    CHECK_EQ(static_cast<int>(game::kLCancelAuto), static_cast<int>(tech.flag));
    CHECK_EQ(10, static_cast<int>(tech.frame));
    CHECK(!game::techniqueIsCleanSuccess(tech));

    memset(&r, 0, sizeof(r));
    r.outcome = extra::kLcSuccessManual;
    r.pressFrame = 4;
    CHECK(extra::lcCoreToOsd(r, true, 0, 0, hits, lands, missedOv, tech));
    CHECK(!missedOv);
    CHECK_EQ(static_cast<int>(game::kLCancelHit), static_cast<int>(tech.flag));
    CHECK(game::techniqueIsCleanSuccess(tech));
}

TEST(wii_lab, quick_exit_chord_all_controllers_and_training_paths)
{
    // 1. Per-controller quickExitChordHeld & rising-edge quickExitChordTriggered.
    const u32 gccChord = game::kPadL | game::kPadR | game::kPadA | game::kPadStart;
    const u32 clsChord = game::kPadL | game::kPadR | game::kPadA | game::kPadClassicPlus;
    const u32 nunChord = game::kPadNunchukC | game::kPadZ | game::kPadA | game::kPadStart;
    const u32 wiiChord = game::kPadWiiB | game::kPadWii1 | game::kPadWii2 | game::kPadStart;

    CHECK(game::quickExitChordHeld(gfPadType::GCC, gccChord));
    CHECK(!game::quickExitChordHeld(gfPadType::GCC, game::kPadL | game::kPadR | game::kPadA));
    CHECK(game::quickExitChordHeld(gfPadType::WII_CLASSIC, clsChord));
    CHECK(game::quickExitChordHeld(gfPadType::WII_CLASSIC, gccChord));
    CHECK(game::quickExitChordHeld(gfPadType::NUNCHUK, nunChord));
    CHECK(!game::quickExitChordHeld(gfPadType::NUNCHUK, game::kPadNunchukC | game::kPadZ | game::kPadA));
    CHECK(game::quickExitChordHeld(gfPadType::WIIMOTE, wiiChord));
    CHECK(!game::quickExitChordHeld(gfPadType::WIIMOTE, game::kPadWiiB | game::kPadWii1 | game::kPadStart));

    // Simultaneous, staggered completion, sustained hold (no refire), and frame-0 held (pressed=0 -> no fire).
    CHECK(game::quickExitChordTriggered(gfPadType::GCC, gccChord, gccChord));
    CHECK(game::quickExitChordTriggered(gfPadType::GCC, gccChord, game::kPadStart));
    CHECK(game::quickExitChordTriggered(gfPadType::GCC, gccChord, game::kPadA));
    CHECK(!game::quickExitChordTriggered(gfPadType::GCC, gccChord, 0u));
    CHECK(!game::quickExitChordTriggered(gfPadType::GCC, gccChord | game::kPadB, game::kPadB));

    // 2. Live Training play: L+R+A+Start triggers lab::exitMatch() cleanly on rising edge.
    setupLab();
    gfPadStatus pads[iface::kPadCount];
    initLabPads(pads, 1u << 0, gfPadType::GCC);
    host::fakes::setPlayerPort(0, 0);
    // Frame 0 already holding chord must NOT fire on attach (fresh frame).
    setPad(pads[0], gccChord);
    stepBoth(pads);
    CHECK(!host::log::contains("lab: quick exit chord"));
    // Release Start then press Start while holding L+R+A -> triggers exit!
    setPad(pads[0], game::kPadL | game::kPadR | game::kPadA);
    stepBoth(pads);
    host::log::clear();
    setPad(pads[0], gccChord);
    lab_uut::onPads(iface::kPadsSystem, pads);
    CHECK(host::log::contains("lab: quick exit chord on port 1"));
    CHECK(host::log::contains("lab: exit:"));
    CHECK_EQ(0u, pads[0].m_buttonsCurrentFrame.bits); // hidden after exit
    teardownLab();

    // 3. With Pause Menu open (st.open == true): L+R+A+Start closes menu and exits match.
    setupLab();
    initLabPads(pads, 1u << 0, gfPadType::GCC);
    stepBoth(pads);
    setPad(pads[0], game::kPadStart);
    stepBoth(pads);
    CHECK(lab_uut::menuOpen());
    setPad(pads[0], 0u);
    stepBoth(pads);
    host::log::clear();
    setPad(pads[0], gccChord);
    lab_uut::onPads(iface::kPadsSystem, pads);
    CHECK(!lab_uut::menuOpen());
    CHECK(host::log::contains("lab: quick exit chord on port 1"));
    CHECK(host::log::contains("lab: exit:"));
    teardownLab();

    // 4. Offline Versus read-only mode ignores Training quick exit (leaves Brawl's own No-Contest untouched).
    setupLab();
    lab_uut::detail::s_net->vsReadOnly = true;
    initLabPads(pads, 1u << 0, gfPadType::GCC);
    stepBoth(pads);
    host::log::clear();
    setPad(pads[0], gccChord);
    lab_uut::onPads(iface::kPadsSystem, pads);
    CHECK(!host::log::contains("lab: quick exit chord"));
    teardownLab();
}

TEST(wii_lab, snapback_filters_fighter_pad_once_per_step)
{
    setupLab();
    main::settings().controls.snapbackFilter = 1;
    gfPadStatus pads[iface::kPadCount];
    initLabPads(pads, 1u << 0, gfPadType::GCC);
    host::fakes::setPlayerPort(0, 0);

    // Frame 1: full right stick deflection arms the release guard on fighter pad.
    pads[0].m_stickX = 80;
    pads[0].m_stickY = 0;
    stepBoth(pads);
    gfPadStatus fpad = pads[0];
    lab_uut::onFighterPad(0, &fpad);
    CHECK_EQ(80, static_cast<int>(fpad.m_stickX));

    // Frame 2: snapback overshoot to -30 is clamped to 0 on fighter pad, and a
    // second onFighterPad call for the same port in the same game step reuses
    // the cached output without double-stepping the clamp counter.
    pads[0].m_stickX = -30;
    stepBoth(pads);
    fpad = pads[0];
    lab_uut::onFighterPad(0, &fpad);
    CHECK_EQ(0, static_cast<int>(fpad.m_stickX));
    gfPadStatus fpadDup = pads[0];
    lab_uut::onFighterPad(0, &fpadDup);
    CHECK_EQ(0, static_cast<int>(fpadDup.m_stickX));

    // Frame 3: second consecutive bounce frame is still clamped (max 2f).
    pads[0].m_stickX = -25;
    stepBoth(pads);
    fpad = pads[0];
    lab_uut::onFighterPad(0, &fpad);
    CHECK_EQ(0, static_cast<int>(fpad.m_stickX));

    // Frame 4: third consecutive opposite frame passes through (capped at 2f).
    pads[0].m_stickX = -25;
    stepBoth(pads);
    fpad = pads[0];
    lab_uut::onFighterPad(0, &fpad);
    CHECK_EQ(-25, static_cast<int>(fpad.m_stickX));

    // Read-only Offline VS never mutates fighter pads even when snapbackFilter is enabled.
    lab_uut::detail::s_net->vsReadOnly = true;
    pads[0].m_stickX = 80;
    stepBoth(pads);
    fpad = pads[0];
    lab_uut::onFighterPad(0, &fpad);
    pads[0].m_stickX = -30;
    stepBoth(pads);
    fpad = pads[0];
    lab_uut::onFighterPad(0, &fpad);
    CHECK_EQ(-30, static_cast<int>(fpad.m_stickX));
    teardownLab();
}

TEST(wii_lab, reset_all_clears_move_and_freeze_cpu_tools)
{
    setupLab();
    cpu::moveCpuToggle();
    cpu::freezeCpuToggle();
    CHECK(cpu::moveCpuActive());
    CHECK(cpu::freezeCpuActive());
    lab_uut::resetLabSettings();
    CHECK(!cpu::moveCpuActive());
    CHECK(!cpu::freezeCpuActive());
    teardownLab();
}

TEST(wii_lab, rapid_pause_during_fighter_swap_masks_start_and_preserves_curated_scope)
{
    setupLab();
    gfPadStatus pads[iface::kPadCount];
    initLabPads(pads, 1u << 0, gfPadType::GCC);
    host::fakes::setPlayerPort(0, 0);
    setPad(pads[0], 0);
    stepBoth(pads);

    // 1. Entering a fighter swap closes any open menu immediately and blocks rapid Start/D-Pad mashing.
    setPad(pads[0], game::kPadStart);
    stepBoth(pads);
    CHECK(lab_uut::menuOpen());
    s_fakeSwapBusy = true;
    setPad(pads[0], 0);
    stepBoth(pads);
    CHECK(!lab_uut::menuOpen());

    host::log::clear();
    for (int f = 0; f < 6; f++)
    {
        setPad(pads[0], (f & 1) == 0 ? (game::kPadStart | game::kPadDLeft) : 0u);
        lab_uut::onPads(iface::kPadsSystem, pads);
        CHECK(!lab_uut::menuOpen());
        CHECK_EQ(0u, pads[0].m_buttonsCurrentFrame.bits & game::kPadStart);
        CHECK_EQ(0u, pads[0].m_buttonsCurrentFrame.bits & game::kPadDLeft);
        setPad(pads[0], (f & 1) == 0 ? (game::kPadStart | game::kPadDLeft) : 0u);
        lab_uut::onPads(iface::kPadsGame, pads);
        CHECK_EQ(0u, pads[0].m_buttonsCurrentFrame.bits & game::kPadStart);
    }
    // Quick exit chord is also ignored while swap is in progress.
    setPad(pads[0], game::kPadL | game::kPadR | game::kPadA | game::kPadStart);
    lab_uut::onPads(iface::kPadsSystem, pads);
    CHECK(!host::log::contains("lab: quick exit chord"));

    // 2. Holding Start across swap completion keeps Start masked until release (never leaks Brawl pause).
    setPad(pads[0], game::kPadStart);
    stepBoth(pads);
    s_fakeSwapBusy = false;
    setPad(pads[0], game::kPadStart);
    lab_uut::onPads(iface::kPadsSystem, pads);
    CHECK(!lab_uut::menuOpen());
    CHECK_EQ(0u, pads[0].m_buttonsCurrentFrame.bits & game::kPadStart);
    setPad(pads[0], 0);
    stepBoth(pads);

    // 3. Curated scope hiding P_GENERAL (Training Lab) must NEVER be overridden to P_GENERAL by stopRow.
    ui::MenuScope curScope;
    memset(&curScope, 0, sizeof(curScope));
    curScope.hiddenPagesLo = (1u << ui::pages::P_GENERAL);
    ui::setMenuScope(&curScope);
    u8 curCats[1] = {ui::pages::P_SCENARIOS};
    const char* curLabels[1] = {"SDI"};
    ui::setLabMenuLayout(1, curCats, curLabels, 0, NULL);
    cpu::moveCpuToggle(); // arms syncStopEscapeRow() == true
    lab_uut::s_menu.stack[0] = ui::pages::P_GENERAL;
    lab_uut::detail::s_net->menuFresh = false;
    setPad(pads[0], game::kPadStart);
    stepBoth(pads);
    CHECK(lab_uut::menuOpen());
    CHECK_EQ(static_cast<int>(ui::pages::P_SCENARIOS), ui::currentPage(lab_uut::s_menu));
    CHECK(ui::currentPage(lab_uut::s_menu) != ui::pages::P_GENERAL);

    // Clean up layout and scope.
    cpu::moveCpuToggle();
    ui::setMenuScope(NULL);
    ui::resetLabMenuLayout();
    teardownLab();
}
